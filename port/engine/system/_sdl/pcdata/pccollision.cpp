#include "engine/system/_sdl/pcdata/pccollision.h"
#include "engine/system/_sdl/pcdata/pcprims.h"
#include "engine/system/_sdl/pcdata/pcprimsmap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The .OCT layout is docs/internals/formats/oct.md: a 16-byte header, the
// bound-tree blocks of the static ZTreeGroups (five slots each), the
// collision tree records up to a 0xffffffff word, then the sub-strip table
// (8 bytes per entry) to the end of the file. A compiled tree is a 0x14-byte
// header (object offset, origin, scale), 6-byte nodes, 0xcd padding to 16
// and 16-byte objects (id, min and max as u16 octree coordinates).

namespace {

enum {
    OCT_HEADER_SIZE = 0x10,
    SLOT_HEADER_SIZE = 0x20,
    EMPTY_SLOT_SIZE = 0x10,
    GT_SIZE = 5,
    COLI_RECORD_HEADER = 0x20,
    END_MARKER = 0xffffffffu,
    SUBSTRIP_SIZE = 8,
    TREE_HEADER_SIZE = 0x14,
    NODE_SIZE = 6,
    OBJECT_SIZE = 16,
    NODE_LASTSIBLING = 0x8000,
    NODE_OBJECTS_SHIFT = 3,
    NODE_OBJECTS_MASK = 0xfff,
    MAX_DEPTH = 15,
    WINDOW_VERTICES = 16,           // GetStripsFromPrim's windows; the line test stops at 18
    MAX_COLLISION_CHUNKS = 127,     // seven chunk bits in lIdLo; GetStripsFromPrim gives up above
    DEBUG_FILL = 0xcd
};

inline uint32 R32(const uint8 *p)
{
    uint32 v;
    memcpy(&v, p, 4);
    return v;
}

inline uint16 R16(const uint8 *p)
{
    uint16 v;
    memcpy(&v, p, 2);
    return v;
}

inline float RF(const uint8 *p)
{
    float v;
    memcpy(&v, p, 4);
    return v;
}

inline void W32(uint8 *p, uint32 v) { memcpy(p, &v, 4); }

inline uint32 Align16(uint32 v) { return (v + 15) & ~15u; }

void SetError(SPcCollisionReport *pReport, const char *pszText)
{
    if (pReport && !pReport->szError[0]) {
        strncpy(pReport->szError, pszText, sizeof(pReport->szError) - 1);
        pReport->szError[sizeof(pReport->szError) - 1] = 0;
    }
}

// Growable arrays (the port builds with -nostdinc++). An all-zero one is empty.
template <class T> struct TList {
    T *p;
    uint32 n;
    uint32 cap;

    TList() : p(0), n(0), cap(0) {}
    ~TList() { free(p); }

    bool Push(const T &v)
    {
        if (n == cap) {
            uint32 lNew = cap ? cap * 2 : 64;
            T *pNew = static_cast<T *>(realloc(p, static_cast<size_t>(lNew) * sizeof(T)));
            if (!pNew)
                return false;
            p = pNew;
            cap = lNew;
        }
        p[n++] = v;
        return true;
    }

    bool PutBytes(const void *pData, uint32 lSize)
    {
        for (uint32 i = 0; i != lSize; i++) {
            if (!Push(static_cast<const T *>(pData)[i]))
                return false;
        }
        return true;
    }

    T &operator[](uint32 i) { return p[i]; }
    const T &operator[](uint32 i) const { return p[i]; }

private:
    TList(const TList &);
    TList &operator=(const TList &);
};

typedef TList<uint8> TBytes;

bool PutWord(TBytes &Out, uint32 v)
{
    uint8 a[4];
    W32(a, v);
    return Out.PutBytes(a, 4);
}

// The converted prim buffer.
struct SPrims {
    const uint8 *pData;
    size_t lSize;
    uint32 lNumHandles;
    const uint8 *pTable;

    bool Open(const uint8 *p, size_t l)
    {
        pData = p;
        lSize = l;
        if (l < 16)
            return false;
        uint32 lTable = R32(p);
        lNumHandles = R32(p + 4);
        if (lTable > l || static_cast<uint64>(lNumHandles) * 16 > l - lTable)
            return false;
        pTable = p + lTable;
        return true;
    }

    const uint8 *Get(uint32 h, uint32 lMin, uint32 *plSize = 0) const
    {
        h &= 0x7fffffff;
        if (!h || h >= lNumHandles || !R32(pTable + 16 * h + 8))
            return 0;
        uint32 lOffset = R32(pTable + 16 * h), lBlock = R32(pTable + 16 * h + 4);
        if (lBlock < lMin || lOffset > lSize || lBlock > lSize - lOffset)
            return 0;
        if (plSize)
            *plSize = lBlock;
        return pData + lOffset;
    }

    uint8 *Mutable(uint32 h, uint32 lMin) const { return const_cast<uint8 *>(Get(h, lMin)); }
};

// ---------------------------------------------------------------------------
// The compiled tree builder (oct.md "How the tool built the trees").

struct SObject {
    uint32 lId;
    uint16 aMin[3];
    uint16 aMax[3];
};

struct SBuildNode {
    int32 aChild[8];
    uint32 lFirstObject;    // linked list of objects through Next, most recent first
    uint32 lNrObjects;
    uint32 lIndex;          // output node index
    int32 lParent;
    uint8 lOctant;
};

// Bounds the way the PC tool quantised them: (v - origin) * scale + 32768 in
// double precision, truncated, max + 1, clamped to 0..0xffff.
void Quantise(const float *pOrigin, float fScale, const float *pMin, const float *pMax, SObject *pObj)
{
    for (uint32 a = 0; a != 3; a++) {
        double q0 = (static_cast<double>(pMin[a]) - pOrigin[a]) * fScale + 32768.0;
        double q1 = (static_cast<double>(pMax[a]) - pOrigin[a]) * fScale + 32768.0;
        int64 l0 = static_cast<int64>(q0);
        int64 l1 = static_cast<int64>(q1) + 1;
        if (l0 < 0)
            l0 = 0;
        if (l0 > 0xffff)
            l0 = 0xffff;
        if (l1 < 0)
            l1 = 0;
        if (l1 > 0xffff)
            l1 = 0xffff;
        pObj->aMin[a] = static_cast<uint16>(l0);
        pObj->aMax[a] = static_cast<uint16>(l1);
    }
}

uint32 ObjectDepth(const SObject &Obj)
{
    uint32 lExtent = 0;
    for (uint32 a = 0; a != 3; a++) {
        uint32 e = static_cast<uint32>(Obj.aMax[a] - Obj.aMin[a]);
        if (e > lExtent)
            lExtent = e;
    }
    lExtent += 1;
    uint32 lDepth = 0;
    while (lDepth < MAX_DEPTH && lExtent < (0x10000u >> (lDepth + 1)))
        lDepth++;
    return lDepth;
}

struct STreeBuilder {
    TList<SBuildNode> Nodes;
    TList<uint32> Next;     // per object
    TList<uint32> Order;    // build node per output index
    uint32 lOutNodes;

    int32 NewNode(uint8 lOctant, int32 lParent)
    {
        SBuildNode N;
        N.lParent = lParent;
        for (uint32 i = 0; i != 8; i++)
            N.aChild[i] = -1;
        N.lFirstObject = END_MARKER;
        N.lNrObjects = 0;
        N.lIndex = 0;
        N.lOctant = lOctant;
        if (!Nodes.Push(N))
            return -1;
        return static_cast<int32>(Nodes.n - 1);
    }

    void Layout(int32 lNode)
    {
        for (uint32 o = 0; o != 8; o++) {
            int32 c = Nodes[lNode].aChild[o];
            if (c >= 0) {
                Nodes[c].lIndex = lOutNodes++;
                Order[Nodes[c].lIndex] = static_cast<uint32>(c);
            }
        }
        for (uint32 o = 0; o != 8; o++) {
            int32 c = Nodes[lNode].aChild[o];
            if (c >= 0)
                Layout(c);
        }
    }
};

// Writes a ZOctreeCompiled image of the objects in the frame.
bool BuildTree(const float *pOrigin, float fScale, const TList<SObject> &Objects, TBytes &Out, SPcCollisionReport *pReport)
{
    STreeBuilder B;
    B.lOutNodes = 0;
    if (B.NewNode(0, -1) < 0)
        return false;
    for (uint32 i = 0; i != Objects.n; i++) {
        if (!B.Next.Push(END_MARKER))
            return false;
    }
    for (uint32 i = 0; i != Objects.n; i++) {
        const SObject &Obj = Objects[i];
        uint32 lDepth = ObjectDepth(Obj);
        int32 lNode = 0;
        for (uint32 d = 1; d <= lDepth; d++) {
            uint32 lOctant = 0;
            for (uint32 a = 0; a != 3; a++) {
                uint32 lCentre = (static_cast<uint32>(Obj.aMin[a]) + Obj.aMax[a] + 1) >> 1;
                if ((lCentre >> (16 - d)) & 1)
                    lOctant |= 1u << a;
            }
            int32 lChild = B.Nodes[lNode].aChild[lOctant];
            if (lChild < 0) {
                lChild = B.NewNode(static_cast<uint8>(lOctant), lNode);
                if (lChild < 0)
                    return false;
                B.Nodes[lNode].aChild[lOctant] = lChild;
            }
            lNode = lChild;
        }
        // Prepend: a node lists its objects in reverse insertion order.
        B.Next[i] = B.Nodes[lNode].lFirstObject;
        B.Nodes[lNode].lFirstObject = i;
        B.Nodes[lNode].lNrObjects++;
    }
    if (B.Nodes.n > 0xffff || Objects.n > 0xffff) {
        SetError(pReport, "a collision tree needs more than 65535 nodes or objects");
        return false;
    }
    for (uint32 i = 0; i != B.Nodes.n; i++) {
        if (!B.Order.Push(0))
            return false;
    }
    B.Nodes[0].lIndex = 0;
    B.Order[0] = 0;
    B.lOutNodes = 1;
    B.Layout(0);
    // Objects in depth-first order of the output numbering.
    TList<uint32> FirstObject;
    TList<uint32> ObjectOrder;
    for (uint32 i = 0; i != B.lOutNodes; i++) {
        if (!FirstObject.Push(0))
            return false;
    }
    TList<uint32> Stack;
    Stack.Push(0);
    while (Stack.n) {
        uint32 lOut = Stack[--Stack.n];
        const SBuildNode &N = B.Nodes[B.Order[lOut]];
        if (N.lNrObjects > NODE_OBJECTS_MASK) {
            SetError(pReport, "a collision tree node holds more than 4095 objects");
            return false;
        }
        if (N.lNrObjects > pReport->lMaxNodeObjects)
            pReport->lMaxNodeObjects = N.lNrObjects;
        FirstObject[lOut] = ObjectOrder.n;
        for (uint32 o = N.lFirstObject; o != END_MARKER; o = B.Next[o])
            ObjectOrder.Push(o);
        // Children in reverse so the first child is visited first.
        for (int32 o = 7; o >= 0; o--) {
            int32 c = N.aChild[o];
            if (c >= 0)
                Stack.Push(B.Nodes[c].lIndex);
        }
    }
    if (Objects.n > pReport->lMaxTreeObjects)
        pReport->lMaxTreeObjects = Objects.n;
    uint32 lObjectOffset = Align16(TREE_HEADER_SIZE + NODE_SIZE * B.lOutNodes);
    uint32 lStart = Out.n;
    PutWord(Out, lObjectOffset);
    for (uint32 a = 0; a != 3; a++) {
        uint32 w;
        memcpy(&w, &pOrigin[a], 4);
        PutWord(Out, w);
    }
    uint32 lScale;
    memcpy(&lScale, &fScale, 4);
    PutWord(Out, lScale);
    for (uint32 i = 0; i != B.lOutNodes; i++) {
        const SBuildNode &N = B.Nodes[B.Order[i]];
        uint32 lFirstChild = 0;
        bool bAny = false;
        for (uint32 o = 0; o != 8; o++) {
            int32 c = N.aChild[o];
            if (c < 0)
                continue;
            if (!bAny)
                lFirstChild = B.Nodes[c].lIndex;
            bAny = true;
        }
        // The last child of its parent: no sibling with a higher octant.
        bool bLast = false;
        if (N.lParent >= 0) {
            const SBuildNode &Parent = B.Nodes[N.lParent];
            bLast = true;
            for (uint32 o = static_cast<uint32>(N.lOctant) + 1; o < 8; o++) {
                if (Parent.aChild[o] >= 0)
                    bLast = false;
            }
        }
        uint16 aNode[3];
        aNode[0] = static_cast<uint16>((N.lOctant & 7) | (N.lNrObjects << NODE_OBJECTS_SHIFT) | (bLast ? NODE_LASTSIBLING : 0));
        aNode[1] = static_cast<uint16>(bAny ? lFirstChild : 0);
        aNode[2] = static_cast<uint16>(N.lNrObjects ? FirstObject[i] : 0);
        Out.PutBytes(aNode, 6);
    }
    while (Out.n - lStart < lObjectOffset)
        Out.Push(DEBUG_FILL);
    for (uint32 i = 0; i != ObjectOrder.n; i++) {
        const SObject &Obj = Objects[ObjectOrder[i]];
        PutWord(Out, Obj.lId);
        Out.PutBytes(Obj.aMin, 6);
        Out.PutBytes(Obj.aMax, 6);
    }
    return true;
}

// ---------------------------------------------------------------------------
// Windows of the converted strips

struct SWindowContext {
    const SPrims *pPrims;
    TList<uint32> *pTable;          // sub-strip table words (lo, hi)
    TList<SObject> *pObjects;
    const float *pOrigin;
    float fScale;
    SPcCollisionReport *pReport;
};

// Adds every window of a converted strips sub-prim. Returns false on a
// malformed record (the caller skips it).
bool AddWindows(SWindowContext &Ctx, uint32 lSubPrim)
{
    const uint8 *pRec = Ctx.pPrims->Get(lSubPrim, 0x48);
    if (!pRec)
        return false;
    uint16 lType = R16(pRec + 2);
    if (lType != 0 && lType != 6)
        return false;                       // bone strips and shadows have no collision windows
    uint32 lChunks = pRec[0x43];
    if (lChunks > MAX_COLLISION_CHUNKS)
        return false;
    uint32 lVerticesSize = 0;
    const uint8 *pChunks = Ctx.pPrims->Get(R32(pRec + 0x3c), lChunks * 0x1c);
    const uint8 *pVertices = Ctx.pPrims->Get(R32(pRec + 0x20), 0, &lVerticesSize);
    if (!lChunks)
        return true;
    if (!pChunks || !pVertices)
        return false;
    Ctx.pReport->lSubPrims++;
    uint32 lPacket = 0;
    float aPos[256 * 3];
    for (uint32 c = 0; c != lChunks; c++) {
        const uint8 *pChunk = pChunks + 0x1c * c;
        uint32 lQwords = pChunk[0], lStrips = pChunk[2], lElems = pChunk[3];
        float fScale = RF(pChunk + 8);
        const uint8 *pLengths = Ctx.pPrims->Get(R32(pChunk + 4), lStrips);
        if (lPacket + lQwords * 16 > lVerticesSize || lQwords * 16 < 32 || !pLengths)
            return false;
        const uint8 *pPacket = pVertices + lPacket;
        bool b8 = (R32(pPacket + 0x1c) >> 24) == 0x6e;
        uint32 lStep = b8 ? 4 : 8;
        if (32 + lElems * lStep > lQwords * 16)
            return false;
        int32 aRun[3] = { static_cast<int32>(R32(pPacket)), static_cast<int32>(R32(pPacket + 4)), static_cast<int32>(R32(pPacket + 8)) };
        for (uint32 e = 0; e != lElems; e++) {
            const uint8 *pDelta = pPacket + 32 + e * lStep;
            for (uint32 a = 0; a != 3; a++) {
                int32 d = b8 ? static_cast<int8>(pDelta[a]) : static_cast<int16>(R16(pDelta + 2 * a));
                aRun[a] += d;
                aPos[3 * e + a] = static_cast<float>(aRun[a]) * fScale;
            }
        }
        uint32 lFirst = 0;
        for (uint32 s = 0; s != lStrips; s++) {
            uint32 lLength = pLengths[s];
            if (lFirst + lLength > lElems)
                return false;
            for (uint32 lStart = 0; lStart + 2 < lLength;) {
                uint32 lCount = lLength - lStart;
                if (lCount > WINDOW_VERTICES)
                    lCount = WINDOW_VERTICES;
                uint32 lLeaf = Ctx.pTable->n / 2 * SUBSTRIP_SIZE;
                uint32 lLo = ((lStart & 1) << 31) | (c << 24) | ((lFirst + lStart) << 16) | lCount;
                Ctx.pTable->Push(lLo);
                Ctx.pTable->Push(lSubPrim);
                float aMin[3], aMax[3];
                for (uint32 a = 0; a != 3; a++)
                    aMin[a] = aMax[a] = aPos[3 * (lFirst + lStart) + a];
                for (uint32 v = 1; v != lCount; v++) {
                    for (uint32 a = 0; a != 3; a++) {
                        float f = aPos[3 * (lFirst + lStart + v) + a];
                        if (f < aMin[a])
                            aMin[a] = f;
                        if (f > aMax[a])
                            aMax[a] = f;
                    }
                }
                SObject Obj;
                Obj.lId = lLeaf;
                Quantise(Ctx.pOrigin, Ctx.fScale, aMin, aMax, &Obj);
                Ctx.pObjects->Push(Obj);
                Ctx.pReport->lWindows++;
                Ctx.pReport->lTriangles += lCount - 2;
                lStart += lCount - 2;
            }
            lFirst += lLength;
        }
        lPacket += lQwords * 16;
    }
    return true;
}

// ---------------------------------------------------------------------------
// The PC .OCT

struct SRecord {
    uint32 lOffset;     // PC record offset
    uint32 lSize;
    uint32 lNewOffset;
};

bool LooksLikeColiRecord(const uint8 *pOct, size_t lSize, uint32 lOffset)
{
    if (lOffset + 0x20 > lSize || R32(pOct + lOffset) == 0)
        return false;
    for (uint32 i = 0x14; i != 0x20; i++) {
        if (pOct[lOffset + i])
            return true;
    }
    return false;
}

// The leaf ids of a compiled tree (byte offsets into the sub-strip table).
bool TreeLeaves(const uint8 *pTree, uint32 lTreeSize, TList<uint32> &Leaves)
{
    if (lTreeSize < TREE_HEADER_SIZE + NODE_SIZE)
        return false;
    uint32 lObjectOffset = R32(pTree);
    if (lObjectOffset > lTreeSize || (lTreeSize - lObjectOffset) % OBJECT_SIZE)
        return false;
    uint32 lObjects = (lTreeSize - lObjectOffset) / OBJECT_SIZE;
    for (uint32 i = 0; i != lObjects; i++)
        Leaves.Push(R32(pTree + lObjectOffset + OBJECT_SIZE * i));
    return true;
}

int CompareU32(const void *a, const void *b)
{
    uint32 x = *static_cast<const uint32 *>(a), y = *static_cast<const uint32 *>(b);
    return x < y ? -1 : (x > y ? 1 : 0);
}

} // namespace

bool PcRebuildCollision(const uint8 *pOct, size_t lOctSize, uint8 *pPrimsData, size_t lPrimsSize, const SPcPrimsObjectMap *pMap,
    uint8 **ppOut, size_t *plOut, bool bPatchPrims, SPcCollisionReport *pReport)
{
    SPcCollisionReport LocalReport;
    if (!pReport)
        pReport = &LocalReport;
    memset(pReport, 0, sizeof(*pReport));
    *ppOut = 0;
    *plOut = 0;
    SPrims Prims;
    if (!pOct || lOctSize < OCT_HEADER_SIZE + 4 || lOctSize > 0x7fffffff || !Prims.Open(pPrimsData, lPrimsSize) || !pMap) {
        SetError(pReport, "collision member or converted prims malformed");
        return false;
    }
    // Bound-tree blocks: kept byte for byte.
    uint32 lOffset = OCT_HEADER_SIZE;
    for (;;) {
        if (lOffset + 4 > lOctSize) {
            SetError(pReport, "no end marker after the bound-tree blocks");
            return false;
        }
        if (R32(pOct + lOffset) == END_MARKER || LooksLikeColiRecord(pOct, lOctSize, lOffset))
            break;
        for (uint32 s = 0; s != GT_SIZE; s++) {
            if (lOffset + EMPTY_SLOT_SIZE > lOctSize) {
                SetError(pReport, "bound-tree slot out of range");
                return false;
            }
            uint32 lSize = R32(pOct + lOffset);
            lOffset += lSize ? SLOT_HEADER_SIZE + Align16(lSize) : EMPTY_SLOT_SIZE;
            if (lSize > lOctSize || lOffset > lOctSize) {
                SetError(pReport, "bound tree out of range");
                return false;
            }
        }
        pReport->lBoundBlocks++;
    }
    uint32 lBoundEnd = lOffset;
    TList<SRecord> Records;
    for (;;) {
        if (lOffset + 4 > lOctSize) {
            SetError(pReport, "no end marker after the collision trees");
            return false;
        }
        uint32 lSize = R32(pOct + lOffset);
        if (lSize == END_MARKER)
            break;
        if (lSize < COLI_RECORD_HEADER + TREE_HEADER_SIZE || lSize > lOctSize - lOffset) {
            SetError(pReport, "collision tree record out of range");
            return false;
        }
        SRecord R = { lOffset, lSize, 0 };
        Records.Push(R);
        lOffset += lSize;
    }
    uint32 lTableStart = lOffset + 4;
    uint32 lPcEntries = static_cast<uint32>((lOctSize - lTableStart) / SUBSTRIP_SIZE);
    pReport->lTrees = Records.n;
    pReport->lPcEntries = lPcEntries;
    const uint8 *pPcTable = pOct + lTableStart;

    TBytes Out;
    Out.PutBytes(pOct, lBoundEnd);
    TList<uint32> Table;
    TList<uint8> Covered;           // per PC handle, for the report
    for (uint32 i = 0; i != pMap->lNumPcHandles; i++)
        Covered.Push(0);
    for (uint32 r = 0; r != Records.n; r++) {
        SRecord &R = Records[r];
        const uint8 *pRecord = pOct + R.lOffset;
        const uint8 *pTree = pRecord + COLI_RECORD_HEADER;
        uint32 lTreeSize = R.lSize - COLI_RECORD_HEADER;
        TList<uint32> Leaves;
        if (!TreeLeaves(pTree, lTreeSize, Leaves)) {
            SetError(pReport, "collision tree malformed");
            return false;
        }
        // The PC objects this tree covers, in sub-strip table order.
        TList<uint32> PcObjects;
        if (Leaves.n)
            qsort(Leaves.p, Leaves.n, 4, CompareU32);
        for (uint32 i = 0; i != Leaves.n; i++) {
            uint32 lEntry = Leaves[i] / SUBSTRIP_SIZE;
            if (Leaves[i] % SUBSTRIP_SIZE || lEntry >= lPcEntries)
                continue;
            uint32 lObject = R32(pPcTable + SUBSTRIP_SIZE * lEntry + 4);
            bool bSeen = false;
            for (uint32 j = 0; j != PcObjects.n && !bSeen; j++)
                bSeen = PcObjects[j] == lObject;
            if (!bSeen)
                PcObjects.Push(lObject);
        }
        float aOrigin[3] = { RF(pTree + 4), RF(pTree + 8), RF(pTree + 12) };
        float fScale = RF(pTree + 16);
        TList<SObject> Objects;
        SWindowContext Ctx = { &Prims, &Table, &Objects, aOrigin, fScale, pReport };
        for (uint32 j = 0; j != PcObjects.n; j++) {
            uint32 o = PcObjects[j];
            if (o >= pMap->lNumPcHandles || !pMap->pCount[o]) {
                pReport->lObjectsMissing++;
                continue;
            }
            if (!Covered[o]) {
                Covered[o] = 1;
                pReport->lPcObjects++;
            }
            for (uint32 k = 0; k != pMap->pCount[o]; k++)
                AddWindows(Ctx, pMap->pHandles[pMap->pFirst[o] + k]);
        }
        R.lNewOffset = Out.n;
        uint32 lSizeAt = Out.n;
        PutWord(Out, 0);
        Out.PutBytes(pRecord + 4, COLI_RECORD_HEADER - 4);     // the tool's stale ZOctreeCompiled, same frame
        if (!BuildTree(aOrigin, fScale, Objects, Out, pReport))
            return false;
        W32(Out.p + lSizeAt, Out.n - lSizeAt);
        if (Out.n > 0x7fff0000u) {
            SetError(pReport, "collision trees too large");
            return false;
        }
    }
    PutWord(Out, END_MARKER);
    for (uint32 i = 0; i != Table.n; i++)
        PutWord(Out, Table[i]);
    // Roots: the lColiId of a strips, bone strips or dot3 root names its
    // record's new offset (+ 4, odd).
    if (bPatchPrims) {
        for (uint32 i = 0; i != pMap->lNumHeaders; i++) {
            uint8 *pRoot = Prims.Mutable(pMap->pHeaders[i], 0x34);
            if (!pRoot)
                continue;
            uint16 lType = R16(pRoot + 2);
            if (lType != 0 && lType != 1 && lType != 6)
                continue;
            uint32 lColiId = R32(pRoot + 0x30);
            if (!lColiId)
                continue;
            uint32 lNew = 0;
            if (lColiId & 1) {
                uint32 lOld = (lColiId & ~1u) - 4;
                for (uint32 r = 0; r != Records.n; r++) {
                    if (Records[r].lOffset == lOld) {
                        lNew = (Records[r].lNewOffset + 4) | 1;
                        break;
                    }
                }
            }
            W32(pRoot + 0x30, lNew);
            if (lNew)
                pReport->lRootsPatched++;
            else
                pReport->lRootsCleared++;
        }
    }
    *ppOut = Out.p;
    *plOut = Out.n;
    pReport->lBytesOut = Out.n;
    Out.p = 0;
    Out.n = Out.cap = 0;
    return true;
}

bool PcConvertCollision(const uint8 *pOct, size_t lOctSize, const uint8 *pPrm, size_t lPrmSize, const uint8 *pMat, size_t lMatSize,
    const uint8 *pPrp, size_t lPrpSize, uint8 **ppOut, size_t *plOut, SPcCollisionReport *pReport)
{
    SPcCollisionReport LocalReport;
    if (!pReport)
        pReport = &LocalReport;
    memset(pReport, 0, sizeof(*pReport));
    *ppOut = 0;
    *plOut = 0;
    SPcPrimsReport PrimsReport;
    SPcPrimsObjectMap Map;
    uint8 *pPrims = 0;
    size_t lPrims = 0;
    if (!PcConvertPrimsMapped(pPrm, lPrmSize, pMat, lMatSize, pPrp, lPrpSize, &pPrims, &lPrims, &PrimsReport, &Map)) {
        char szError[160];
        snprintf(szError, sizeof(szError), "prims: %s", PrimsReport.szError);
        SetError(pReport, szError);
        return false;
    }
    bool bOk = PcRebuildCollision(pOct, lOctSize, pPrims, lPrims, &Map, ppOut, plOut, false, pReport);
    free(pPrims);
    PcFreePrimsObjectMap(&Map);
    return bOk;
}

bool PcConvertCollision(const uint8 *pOct, size_t lOctSize, const uint8 *pPrm, size_t lPrmSize, const uint8 *pMat, size_t lMatSize,
    uint8 **ppOut, size_t *plOut, SPcCollisionReport *pReport)
{
    return PcConvertCollision(pOct, lOctSize, pPrm, lPrmSize, pMat, lMatSize, 0, 0, ppOut, plOut, pReport);
}
