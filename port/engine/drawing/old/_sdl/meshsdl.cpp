#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/litmeshsdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/drawing/old/_sdl/ptrtablesdl.h"
#include "engine/drawing/old/_sdl/rendersdl.h"
#include "engine/drawing/old/_sdl/shadowmeshsdl.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/drawing/old/_sdl/drawtracesdl.h"
#include "engine/mods/_sdl/modglb.h"
#include "engine/system/_sdl/pcdata/pcdata.h"

static const uint32 MESH_CACHE_INITIAL = 4096;

static SMeshBufferPoolSDL s_vertices(SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(SDrawVertexSDL));
static SMeshBufferPoolSDL s_indices(SDL_GPU_BUFFERUSAGE_INDEX, sizeof(uint16));
static SMeshSDL *s_pMeshes;
static uint32 s_lMeshCapacity;
static uint32 s_lMeshCount;
static uint32 s_lMeshGeneration;
// The draw list's uploads, whose retired list MeshRetireBuffer adds to.
static SBufferUploadsSDL *s_pRetireUploads;

static SMeshSDL *MeshSlot(const SPrims *pPrim)
{
    return PtrTableSlotSDL(s_pMeshes, s_lMeshCapacity, &SMeshSDL::pPrim, pPrim);
}

static void ReleaseMesh(SDL_GPUDevice *pDevice, SMeshSDL *pMesh)
{
    pMesh->vertices.retire(pDevice);
    pMesh->indices.retire(pDevice);
    SDL_free(pMesh->pSubMeshes);
    SDL_zerop(pMesh);
}

void MeshCacheClear(SDL_GPUDevice *pDevice)
{
    for (uint32 i = 0; i != s_lMeshCapacity; i++) {
        if (s_pMeshes[i].pPrim)
            ReleaseMesh(pDevice, &s_pMeshes[i]);
    }
    s_vertices.clear(pDevice);
    s_indices.clear(pDevice);
    s_lMeshCount = 0;
    s_lMeshGeneration++;
}

uint32 MeshCacheGeneration()
{
    return s_lMeshGeneration;
}

uint32 MeshCacheCount()
{
    return s_lMeshCount;
}

static bool GrowUploads(SBufferUploadsSDL *pUploads)
{
    uint32 lCapacity = pUploads->lCapacity ? pUploads->lCapacity * 2 : MESH_UPLOADS_INITIAL;
    SBufferUploadSDL *pPending = static_cast<SBufferUploadSDL *>(SDL_realloc(pUploads->pPending, lCapacity * sizeof(SBufferUploadSDL)));
    if (!pPending)
        return false;
    pUploads->pPending = pPending;
    pUploads->lCapacity = lCapacity;
    return true;
}

static const uint32 MESH_STAGING_INITIAL = 262144;

static bool GrowStaging(SBufferUploadsSDL *pUploads, uint32 lNeeded)
{
    uint32 lCapacity = pUploads->lStagingCapacity ? pUploads->lStagingCapacity : MESH_STAGING_INITIAL;
    while (lCapacity < lNeeded)
        lCapacity *= 2;
    uint8 *pStaging = static_cast<uint8 *>(SDL_realloc(pUploads->pStaging, lCapacity));
    if (!pStaging)
        return false;
    pUploads->pStaging = pStaging;
    pUploads->lStagingCapacity = lCapacity;
    return true;
}

void MeshUploadsFree(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads)
{
    MeshReleaseRetired(pDevice, pUploads);
    if (pUploads == s_pRetireUploads)
        s_pRetireUploads = 0;
    if (pUploads->pTransfer && pDevice)
        SDL_ReleaseGPUTransferBuffer(pDevice, pUploads->pTransfer);
    SDL_free(pUploads->pStaging);
    SDL_free(pUploads->pPending);
    SDL_zerop(pUploads);
}

static bool MeshQueueUpdate(SDrawListSDL *pList, SDL_GPUBuffer *pBuffer, const void *pData, uint32 lSize, bool bCycle, uint32 destination = 0)
{
    if (!pBuffer || !pData || !lSize)
        return false;
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (pUploads->lNrPending == pUploads->lCapacity && !GrowUploads(pUploads)) {
        DrawTraceReason("mesh: upload queue full");
        return false;
    }
    // Bound a retry queue during sustained GPU memory pressure and leave
    // room for rounding the transfer buffer up to a power of two.
    if (static_cast<uint64>(pUploads->lStagingUsed) + 15 + lSize > (1u << 30))
        return false;
    const uint32 lOffset = (pUploads->lStagingUsed + 15u) & ~15u;
    if (lOffset + lSize > pUploads->lStagingCapacity && !GrowStaging(pUploads, lOffset + lSize)) {
        DrawTraceReason("mesh: staging full");
        return false;
    }
    SDL_memcpy(pUploads->pStaging + lOffset, pData, lSize);
    pUploads->lStagingUsed = lOffset + lSize;
    SBufferUploadSDL *pUpload = &pUploads->pPending[pUploads->lNrPending++];
    pUpload->pBuffer = pBuffer;
    pUpload->lOffset = lOffset;
    pUpload->lSize = lSize;
    pUpload->destination = destination;
    pUpload->bCycle = bCycle;
    return true;
}

bool MeshQueueUpload(SDrawListSDL *pList, SDL_GPUBufferUsageFlags Usage, const void *pData, uint32 lSize, SDL_GPUBuffer **ppBuffer)
{
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    SDL_GPUBufferCreateInfo BufferInfo;
    SDL_zero(BufferInfo);
    BufferInfo.usage = Usage;
    BufferInfo.size = lSize;
    SDL_GPUBuffer *pBuffer = SDL_CreateGPUBuffer(pDevice, &BufferInfo);
    if (!pBuffer)
        return false;
    if (!MeshQueueUpdate(pList, pBuffer, pData, lSize, false)) {
        SDL_ReleaseGPUBuffer(pDevice, pBuffer);
        return false;
    }
    *ppBuffer = pBuffer;
    return true;
}

// A buffer referenced by an earlier draw in the same list must stay alive
// until the list has been submitted, even if its prim has since changed.
struct SRetiredMeshBufferSDL {
    SRetiredMeshBufferSDL *pNext;
    SDL_GPUBuffer *pBuffer;
};

void MeshRetireInto(SBufferUploadsSDL *pUploads)
{
    s_pRetireUploads = pUploads;
}

void MeshRetireBuffer(SDL_GPUDevice *pDevice, SDL_GPUBuffer *pBuffer)
{
    if (!pBuffer)
        return;
    SRetiredMeshBufferSDL *pRetired = s_pRetireUploads ? static_cast<SRetiredMeshBufferSDL *>(SDL_malloc(sizeof(*pRetired))) : 0;
    if (!pRetired) {
        if (pDevice)
            SDL_ReleaseGPUBuffer(pDevice, pBuffer);
        return;
    }
    pRetired->pBuffer = pBuffer;
    pRetired->pNext = s_pRetireUploads->pRetired;
    s_pRetireUploads->pRetired = pRetired;
}

void MeshReleaseRetired(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads)
{
    while (pUploads && pUploads->pRetired) {
        SRetiredMeshBufferSDL *p = pUploads->pRetired;
        pUploads->pRetired = p->pNext;
        SDL_ReleaseGPUBuffer(pDevice, p->pBuffer);
        SDL_free(p);
    }
}

static bool MeshUploadData(SDrawListSDL *pList, SDL_GPUBufferUsageFlags Usage, const void *pData, uint32 lSize,
    SDL_GPUBuffer **ppBuffer, uint32 *plCapacity, bool bDrawnThisFrame)
{
    if (*ppBuffer && !bDrawnThisFrame && *plCapacity >= lSize)
        return MeshQueueUpdate(pList, *ppBuffer, pData, lSize, true);
    SRetiredMeshBufferSDL *pOld = 0;
    if (*ppBuffer) {
        pOld = static_cast<SRetiredMeshBufferSDL *>(SDL_malloc(sizeof(*pOld)));
        if (!pOld)
            return false;
        pOld->pBuffer = *ppBuffer;
    }
    SDL_GPUBuffer *pReplacement = 0;
    if (!MeshQueueUpload(pList, Usage, pData, lSize, &pReplacement)) {
        SDL_free(pOld);
        return false;
    }
    if (pOld) {
        pOld->pNext = pList->pBufferUploads->pRetired;
        pList->pBufferUploads->pRetired = pOld;
    }
    *ppBuffer = pReplacement;
    *plCapacity = lSize;
    return true;
}

void SMeshBufferSDL::retire(SDL_GPUDevice *device) const
{
    if (device && buffer && !shared)
        MeshRetireBuffer(device, buffer);
}

uint32 SMeshBufferPoolSDL::pageBytes() const
{
    return usage == SDL_GPU_BUFFERUSAGE_VERTEX ? 1024 * 1024 : 256 * 1024;
}

// Every range starts on a multiple of this, so a draw can address it by
// element. Leave room for a different small mesh to reuse a draw entry.
uint32 SMeshBufferPoolSDL::alignment() const
{
    return usage == SDL_GPU_BUFFERUSAGE_VERTEX ? stride * 16 : 4;
}

template <class T>
static bool GrowArray(T **ppItems, uint32 *plCapacity, uint32 lWanted)
{
    if (lWanted <= *plCapacity)
        return true;
    const uint32 lCapacity = SDL_max(lWanted, *plCapacity ? *plCapacity * 2 : 64u);
    T *pItems = static_cast<T *>(SDL_realloc(*ppItems, lCapacity * sizeof(T)));
    if (!pItems)
        return false;
    *ppItems = pItems;
    *plCapacity = lCapacity;
    return true;
}

// The smallest free range that holds the mesh, or a new page.
bool SMeshBufferPoolSDL::allocate(SDL_GPUDevice *device, uint32 bytes, SMeshBufferSDL &out)
{
    const uint32 page = pageBytes();
    const uint32 align = alignment();
    if (!bytes || bytes > page)
        return false;
    const uint32 size = (bytes + align - 1) / align * align;
    if (size > page)
        return false;
    uint32 best = rangeCount;
    for (uint32 i = 0; i != rangeCount; ++i) {
        if (ranges[i].size >= size && (best == rangeCount || ranges[i].size < ranges[best].size)) {
            best = i;
            if (ranges[i].size == size)
                break;
        }
    }
    if (best == rangeCount) {
        if (count == SDL_arraysize(pages)) {
            if (!reportedFull) {
                SDL_Log("mesh pool: %u pages of %u KB full; meshes that do not fit get buffers of their own", count, page / 1024);
                reportedFull = true;
            }
            return false;
        }
        if (!GrowArray(&ranges, &rangeCapacity, rangeCount + 1))
            return false;
        SDL_GPUBufferCreateInfo info = {};
        info.usage = usage;
        info.size = page;
        pages[count] = SDL_CreateGPUBuffer(device, &info);
        if (!pages[count])
            return false;
        // A new page has the highest index, so its range sorts last.
        ranges[rangeCount++] = { count++, 0, page / align * align };
    }
    SMeshPoolRangeSDL &range = ranges[best];
    out = { pages[range.page], size, range.offset / stride, true };
    range.offset += size;
    range.size -= size;
    if (!range.size) {
        SDL_memmove(&ranges[best], &ranges[best + 1], (rangeCount - best - 1) * sizeof(*ranges));
        --rangeCount;
    }
    return true;
}

bool SMeshBufferPoolSDL::rangeOf(const SMeshBufferSDL &slot, SMeshPoolRangeSDL &range) const
{
    if (!slot.buffer || !slot.shared)
        return false;
    for (uint32 i = 0; i != count; ++i) {
        if (pages[i] == slot.buffer) {
            range = { i, slot.first * stride, slot.capacity };
            return true;
        }
    }
    return false;
}

void SMeshBufferPoolSDL::addFree(const SMeshPoolRangeSDL &range)
{
    uint32 lo = 0;
    uint32 hi = rangeCount;
    while (lo < hi) {
        const uint32 mid = (lo + hi) / 2;
        if (ranges[mid].page < range.page || (ranges[mid].page == range.page && ranges[mid].offset < range.offset))
            lo = mid + 1;
        else
            hi = mid;
    }
    const bool joinPrevious = lo > 0 && ranges[lo - 1].page == range.page && ranges[lo - 1].offset + ranges[lo - 1].size == range.offset;
    const bool joinNext = lo < rangeCount && ranges[lo].page == range.page && range.offset + range.size == ranges[lo].offset;
    if (joinPrevious && joinNext) {
        ranges[lo - 1].size += range.size + ranges[lo].size;
        SDL_memmove(&ranges[lo], &ranges[lo + 1], (rangeCount - lo - 1) * sizeof(*ranges));
        --rangeCount;
    } else if (joinPrevious) {
        ranges[lo - 1].size += range.size;
    } else if (joinNext) {
        ranges[lo].offset = range.offset;
        ranges[lo].size += range.size;
    } else if (GrowArray(&ranges, &rangeCapacity, rangeCount + 1)) {
        SDL_memmove(&ranges[lo + 1], &ranges[lo], (rangeCount - lo) * sizeof(*ranges));
        ranges[lo] = range;
        ++rangeCount;
    }
    // Without memory for the list the range stays unused until the scene ends.
}

void SMeshBufferPoolSDL::release(const SMeshBufferSDL &slot, uint32 frame)
{
    SMeshPoolRangeSDL range;
    if (!rangeOf(slot, range) || !GrowArray(&pending, &pendingCapacity, pendingCount + 1))
        return;
    pending[pendingCount++] = { frame, range };
}

// The frame that gave the ranges up has been submitted: this frame's
// uploads go after its draws on the GPU command queue.
void SMeshBufferPoolSDL::releasePending(uint32 frame)
{
    if (frame == releasedFrame)
        return;
    releasedFrame = frame;
    uint32 kept = 0;
    for (uint32 i = 0; i != pendingCount; ++i) {
        if (pending[i].frame == frame)
            pending[kept++] = pending[i];
        else
            addFree(pending[i].range);
    }
    pendingCount = kept;
}

void SMeshBufferPoolSDL::forget(SMeshBufferSDL &slot)
{
    if (slot.shared)
        release(slot, RenderGpuFrameSDL());
    else
        slot.retire(RenderDeviceSDL());
    slot = {};
}

void SMeshBufferPoolSDL::clear(SDL_GPUDevice *device)
{
    if (device) {
        for (uint32 i = 0; i < count; ++i)
            MeshRetireBuffer(device, pages[i]);
    }
    count = 0;
    rangeCount = 0;
    pendingCount = 0;
    reportedFull = false;
}

bool SMeshBufferPoolSDL::upload(SDrawListSDL *list, SMeshBufferSDL &slot,
    const void *data, uint32 bytes, bool drawn)
{
    SDL_GPUDevice *device = list->pGpu->pDevice;
    // Vulkan: a buffer per mesh, updated in place by cycling.
    if (!slot.shared && SDL_strcmp(SDL_GetGPUDeviceDriver(device), "direct3d12"))
        return MeshUploadData(list, usage, data, bytes, &slot.buffer, &slot.capacity, drawn);
    const uint32 frame = list->pGpu->lFrame;
    releasePending(frame);
    // Multiple versions in one draw list need separate storage.
    const bool move = !slot.buffer || bytes > slot.capacity || drawn;
    // A recycled draw entry keeps its slot for whatever it draws next; give
    // most of the room back when that is much smaller.
    const bool shrink = !move && slot.shared && bytes <= slot.capacity / 2;
    if (!move && !shrink) {
        if (!slot.shared)
            return MeshUploadData(list, usage, data, bytes, &slot.buffer, &slot.capacity, drawn);
        // Cycling a page would discard the other meshes. Prior frames' reads
        // are ordered before this upload on the GPU command queue.
        return MeshQueueUpdate(list, slot.buffer, data, bytes, false, slot.first * stride);
    }
    // A mesh with a buffer of its own (the pool was full) comes back when
    // it needs new storage anyway. Its buffer lives until the list is
    // submitted, as earlier draws in it may use the buffer.
    SRetiredMeshBufferSDL *pOld = 0;
    if (slot.buffer && !slot.shared) {
        pOld = static_cast<SRetiredMeshBufferSDL *>(SDL_malloc(sizeof(*pOld)));
        if (!pOld)
            return false;
        pOld->pBuffer = slot.buffer;
    }
    SMeshBufferSDL next;
    if (allocate(device, bytes, next)) {
        if (!MeshQueueUpdate(list, next.buffer, data, bytes, false, next.first * stride)) {
            SMeshPoolRangeSDL unused;
            if (rangeOf(next, unused))
                addFree(unused);
            SDL_free(pOld);
            return false;
        }
        if (pOld) {
            pOld->pNext = list->pBufferUploads->pRetired;
            list->pBufferUploads->pRetired = pOld;
        } else {
            release(slot, frame);
        }
        slot = next;
        return true;
    }
    SDL_free(pOld);
    if (shrink)
        return MeshQueueUpdate(list, slot.buffer, data, bytes, false, slot.first * stride);
    // The pool is full or the mesh is larger than a page.
    if (slot.buffer && !slot.shared)
        return MeshUploadData(list, usage, data, bytes, &slot.buffer, &slot.capacity, drawn);
    SDL_GPUBuffer *replacement = nullptr;
    if (!MeshQueueUpload(list, usage, data, bytes, &replacement))
        return false;
    release(slot, frame);
    slot = { replacement, bytes, 0, false };
    return true;
}

bool SMeshSDL::upload(SDrawListSDL *list, const SDrawVertexSDL *vertexData, uint32 vertexCount, const uint16 *indexData, uint32 indexCount)
{
    const bool drawn = lLastDrawFrame == list->pGpu->lFrame;
    return s_vertices.upload(list, vertices, vertexData, vertexCount * sizeof(SDrawVertexSDL), drawn) &&
        s_indices.upload(list, indices, indexData, indexCount * sizeof(uint16), drawn);
}

uint8 MeshColorsOf(const SPrimDecodeSubMesh *pSubMesh)
{
    // An untextured record keeps its colours in the PS2's units.
    if (!PcDataActive() || (pSubMesh->lFlags & (PRIMDECODE_COLORS | PRIMDECODE_PC_COLORS)) == PRIMDECODE_COLORS)
        return MESH_COLORS_PS2;
    return pSubMesh->lFlags & PRIMDECODE_SOURCE_ALPHA ? MESH_COLORS_PC_SOURCE_ALPHA : MESH_COLORS_PC;
}

static void ConvertVertex(SDrawVertexSDL *pOut, const SPrimDecodeVertex *pIn, uint8 lColors)
{
    pOut->Position[0] = pIn->vPosition[0];
    pOut->Position[1] = pIn->vPosition[1];
    pOut->Position[2] = pIn->vPosition[2];
    pOut->Position[3] = 1.0f;
    pOut->UV[0] = pIn->vUV[0];
    pOut->UV[1] = pIn->vUV[1];
    SDL_memcpy(pOut->Color, pIn->aColor, 4);
    if (lColors != MESH_COLORS_PS2)
        SDL_memcpy(pOut->Color, pIn->aPcColor, lColors == MESH_COLORS_PC_SOURCE_ALPHA ? 4 : 3);
}

static bool BuildMesh(SDrawListSDL *pList, SMeshSDL *pMesh)
{
    if (pMesh->pPrim->lType == SHADOWDECODE_PRIM_TYPE)
        return ShadowMeshBuild(pList, pMesh);
    const SPrimStripsPS2 *pStrips = reinterpret_cast<const SPrimStripsPS2 *>(pMesh->pPrim);
    SPrimDecodeSizes Sizes;
    if (!PrimDecodeQueryStrips(pStrips, &Sizes) || !Sizes.lNrVertices || !Sizes.lNrIndices) {
        DrawTraceReason("mesh: query failed or empty");
        return false;
    }
    SPrimDecodeMesh Decoded;
    bool bDecoded = PrimDecodeStripsAlloc(pStrips, &Sizes, &Decoded);
    if (!bDecoded)
        DrawTraceReason("mesh: decode failed");
    pMesh->lColors = MESH_COLORS_PS2;
    if (bDecoded && Decoded.Used.lNrSubMeshes > 0) {
        pMesh->lColors = MeshColorsOf(&Decoded.pSubMeshes[0]);
        SPrimDecodeMesh Custom;
        if (ModModelsTryOverride(pList->pGpu->pDevice, pMesh->pPrim, &Decoded.pSubMeshes[0], &Custom)) {
            pMesh->lColors = MESH_COLORS_PS2;
            PrimDecodeFreeMesh(&Decoded);
            Decoded = Custom;
        }
    }
    SDrawVertexSDL *pVertices = 0;
    bool bUploaded = false;
    if (bDecoded) {
        pVertices = static_cast<SDrawVertexSDL *>(SDL_malloc(Decoded.Used.lNrVertices * sizeof(SDrawVertexSDL)));
        for (uint32 i = 0; i != Decoded.Used.lNrVertices; i++)
            ConvertVertex(&pVertices[i], &Decoded.pVertices[i], pMesh->lColors);
        bUploaded = pMesh->upload(pList, pVertices, Decoded.Used.lNrVertices, Decoded.pIndices, Decoded.Used.lNrIndices);
    }
    if (bUploaded) {
        SDL_free(pMesh->pSubMeshes);
        pMesh->pSubMeshes = Decoded.pSubMeshes;
        pMesh->lNrSubMeshes = Decoded.Used.lNrSubMeshes;
        Decoded.pSubMeshes = 0;
    }
    SDL_free(pVertices);
    PrimDecodeFreeMesh(&Decoded);
    return bUploaded;
}

void MeshChanged(const SPrims *pPrim)
{
    if (pPrim && s_lMeshCapacity) {
        SMeshSDL *pMesh = MeshSlot(pPrim);
        if (pMesh->pPrim)
            pMesh->lState = MESH_STATE_EMPTY;
    }
    LitMeshChanged(pPrim);
    PcMaterialMeshChanged(pPrim);
}

const SMeshSDL *MeshForDraw(SDrawListSDL *pList, const SPrims *pPrim)
{
    if (!pPrim)
        return 0;
    if (!PtrTableReserveSDL(&s_pMeshes, &s_lMeshCapacity, s_lMeshCount, MESH_CACHE_INITIAL, &SMeshSDL::pPrim))
        return 0;
    SMeshSDL *pMesh = MeshSlot(pPrim);
    if (!pMesh->pPrim) {
        pMesh->pPrim = pPrim;
        s_lMeshCount++;
    }
    if (pMesh->lState == MESH_STATE_EMPTY) {
        const uint64 lStart = SDL_GetPerformanceCounter();
        pMesh->lState = BuildMesh(pList, pMesh) ? MESH_STATE_READY : MESH_STATE_FAILED;
        DebugStatsAddFirstUse(DEBUG_FIRST_USE_MESH, lStart, pMesh->vertices.capacity + pMesh->indices.capacity);
    }
    if (pMesh->lState == MESH_STATE_READY)
        pMesh->lLastDrawFrame = pList->pGpu->lFrame;
    else
        DrawTraceReason("mesh: decode or upload failed");
    return pMesh->lState == MESH_STATE_READY ? pMesh : 0;
}

bool MeshPreparePending(SDrawListSDL *pList)
{
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (!pUploads->lNrPending || !pUploads->lStagingUsed)
        return true;
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    if (!pUploads->pTransfer || pUploads->lTransferCapacity < pUploads->lStagingUsed) {
        if (pUploads->pTransfer) {
            SDL_ReleaseGPUTransferBuffer(pDevice, pUploads->pTransfer);
            pUploads->pTransfer = 0;
            pUploads->lTransferCapacity = 0;
        }
        uint32 lCapacity = MESH_STAGING_INITIAL;
        while (lCapacity < pUploads->lStagingUsed)
            lCapacity *= 2;
        SDL_GPUTransferBufferCreateInfo TransferInfo;
        SDL_zero(TransferInfo);
        TransferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        TransferInfo.size = lCapacity;
        pUploads->pTransfer = SDL_CreateGPUTransferBuffer(pDevice, &TransferInfo);
        if (!pUploads->pTransfer) {
            SDL_Log("mesh: transfer buffer (%u bytes): %s", lCapacity, SDL_GetError());
            return false;
        }
        pUploads->lTransferCapacity = lCapacity;
    }
    void *pMapped = SDL_MapGPUTransferBuffer(pDevice, pUploads->pTransfer, true);
    if (!pMapped)
        return false;
    SDL_memcpy(pMapped, pUploads->pStaging, pUploads->lStagingUsed);
    SDL_UnmapGPUTransferBuffer(pDevice, pUploads->pTransfer);
    return true;
}

void MeshUploadPending(SDrawListSDL *pList, SDL_GPUCopyPass *pCopy)
{
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (!pUploads->lNrPending || !pUploads->pTransfer) {
        pUploads->lNrPending = 0;
        pUploads->lStagingUsed = 0;
        return;
    }
    for (uint32 i = 0; i != pUploads->lNrPending; i++) {
        SBufferUploadSDL *pUpload = &pUploads->pPending[i];
        SDL_GPUTransferBufferLocation Source;
        Source.transfer_buffer = pUploads->pTransfer;
        Source.offset = pUpload->lOffset;
        SDL_GPUBufferRegion Destination;
        Destination.buffer = pUpload->pBuffer;
        Destination.offset = pUpload->destination;
        Destination.size = pUpload->lSize;
        SDL_UploadToGPUBuffer(pCopy, &Source, &Destination, pUpload->bCycle);
    }
    pUploads->lNrPending = 0;
    pUploads->lStagingUsed = 0;
}
