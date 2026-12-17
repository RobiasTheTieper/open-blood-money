#include "engine/pathfinder4/_sdl/doordata.h"
#include "engine/system/_sdl/portoverride.h"
#include "engine/zstdlib/zmath.h"
#include "engine/fysix/fysix_vector.h"

extern int g_lBoidsInfo;

OBM_PRIVATE_MEMBER(PathSize, PF4::ZPath, int, m_Size);
OBM_PRIVATE_MEMBER(PathCapacity, PF4::ZPath, int, m_iMaxSize);

// End the approach on the threshold, then start the next walk from
// the door action at the same point. The route length is unchanged.
static bool InsertDoor(PF4::ZPath &path, int index, int node, int link, float x, float z)
{
    // Match the limit used by PF4::ZPath::AddRef.
    enum { MAX_PATH_NODES = 199 };
    int &size = path.*OBM_PRIVATE(PathSize);
    if (size + 2 > path.*OBM_PRIVATE(PathCapacity) || size + 2 > MAX_PATH_NODES)
        return false;
    PF4::ZDataRef *refs = path.GetBuffer();
    for (int i = size - 1; i >= index; --i)
        refs[i + 2] = refs[i];
    refs[index].SetNode(node, x, z);
    refs[index + 1].SetLink(link, x, z);
    size += 2;
    return true;
}

// Custom levels have a continuous walk mesh. Test the final segments
// against the door spans appended by mods/_sdl/world/navigation.cpp, including
// straight paths that cross several doors without passing a graph exit.
bool PF4RunTime::InsertDoorActions(PF4::ZPath &path, const ZNode *nodes, int nodeCount, const ZLink *links, int linkCount)
{
    int first = linkCount;
    while (first > 0 && links[first - 1].m_Type == eDoorSpan)
        --first;
    if (first == linkCount)
        return true;
    for (int i = 1; i < path.GetSize(); ++i) {
        V3 a, b;
        path.GetPosition(i - 1, a);
        path.GetPosition(i, b);
        // Use (start,end] so a waypoint on the plane only triggers once.
        float previous = 0.0f;
        for (;;) {
            float nearest = 2.0f;
            int hit = -1;
            for (int j = first; j < linkCount; ++j) {
                const ZLink &link = links[j];
                int id = link.m_iNode;
                if (!link.m_rDoorController || id < 0 || id + 1 >= nodeCount)
                    continue;
                const ZNode &centre = nodes[id];
                const ZNode &jamb = nodes[id + 1];
                float x = centre.m_kPos.x, z = centre.m_kPos.y;
                float dx = jamb.m_kPos.x - x, dz = jamb.m_kPos.y - z;
                float sideA = (a[0] - x) * dz - (a[2] - z) * dx;
                float sideB = (b[0] - x) * dz - (b[2] - z) * dx;
                if (sideA == sideB)
                    continue;
                float t = sideA / (sideA - sideB);
                if (t <= previous || t > 1.0f || t >= nearest)
                    continue;
                float height = a[1] + t * (b[1] - a[1]) - centre.m_fHeight;
                float along = (a[0] + t * (b[0] - a[0]) - x) * dx + (a[2] + t * (b[2] - a[2]) - z) * dz;
                float radiusSq = dx * dx + dz * dz;
                if (height < -50.0f || height > 50.0f || along < -radiusSq || along > radiusSq)
                    continue;
                nearest = t;
                hit = j;
            }
            if (hit < 0)
                break;
            if (!InsertDoor(path, i, links[hit].m_iNode, hit,
                    a[0] + nearest * (b[0] - a[0]), a[2] + nearest * (b[2] - a[2])))
                return false;
            i += 2;
            previous = nearest;
        }
    }
    return true;
}

// Port copy of 0x001705cc: PF4RunTime::ZData::FindPath (1416 bytes) (src/engine/pathfinder4/pf4runtime.cpp)
bool PF4RunTime::ZData::FindPath(PF4::ZPathRequest *request)
{
    ZPathLink aLinks[200];
    int iLength = 0;
    FreePath(request->m_Path);
    request->m_Path->Clear();
    PF4::ZLocation endLocation = *request->m_Dest;
    PF4::ZDataRef pathIdx[200];
    PF4::ZPath tmpPath(pathIdx, 200);
    if (request->m_StoppingDistance != 0.0f) {
        V3 endPos;
        if (!FindPath(*request->m_Source, endLocation, tmpPath, aLinks, iLength, request->m_GoOutside,
                request->m_ActorKeymask)) {
            tmpPath.SetBuffer(0);
            return false;
        }
        if (request->m_StoppingDistance > 0.0f)
            tmpPath.CutAtDistance(request->m_StoppingDistance);
        else
            tmpPath.CutAtDistance(tmpPath.GetCost() + request->m_StoppingDistance);
        tmpPath.GetEndPosition(endPos);
        MapLocation(endPos, endLocation);
    }
    if (!request->m_IgnoreReservation && request->m_Reservation) {
        ZResult hits[20];
        int resId = request->m_Reservation->m_Type;
        int cnt = FindNodes(endLocation, hits, 10, 70.0f, resId);
        if (cnt > 0 && (cnt != 1 || hits[0].pNode != request->m_Reservation)) {
            int cnt = FindNodes(endLocation, hits, 20, 250.0f, resId);
            V3 tp;
            bool foundOne = false;
            int v;
            for (v = 0; v < 6; v++) {
                V3 hitLine[2];
                V3 evadePoint;
                V2 p;
                float dx = fast_cos(v * 1.0471975f);
                float dz = fast_sin(v * 1.0471975f);
                p[0] = endLocation.m_vPos[0] + dx * 400.0f;
                p[1] = endLocation.m_vPos[2] + dz * 400.0f;
                bool hitWall;
                float dist = FindWallIntersection(endLocation, p, 400.0f, hitLine, evadePoint, hitWall, 0, false, false);
                int d;
                for (d = 1; d < 5; d++) {
                    if (hitWall && dist < d * 50.0f)
                        break;
                    tp[0] = endLocation.m_vPos[0] + dx * d * 50.0f;
                    tp[2] = endLocation.m_vPos[2] + dz * d * 50.0f;
                    int c;
                    for (c = 0; c < cnt; c++) {
                        if (hits[c].pNode != request->m_Reservation && vdist2d(hits[c].pNode->GetPosition(), tp) < 70.0f) {
                            if (g_lBoidsInfo >= 3) {
                                V3 endPos;
                                V3 p1;
                                V3 p2;
                                v3copy(endPos, endLocation.m_vPos);
                                v3copy(p1, tp);
                                p1[1] = endPos[1];
                                v3copy(p2, hits[c].pNode->GetPosition());
                                p2[1] = endPos[1];
                            }
                            break;
                        }
                    }
                    if (c == cnt) {
                        foundOne = true;
                        if (g_lBoidsInfo >= 3) {
                            V3 endPos;
                            V3 p1;
                            v3copy(endPos, endLocation.m_vPos);
                            v3copy(p1, tp);
                            p1[1] = endPos[1];
                        }
                        break;
                    }
                }
                if (foundOne)
                    break;
            }
            if (foundOne) {
                tp[1] = endLocation.m_vPos[1];
                MapLocation(tp, endLocation);
            } else {
                request->m_Path->Clear();
                return false;
            }
        }
    }
    if (tmpPath.GetSize() > 0) {
        V3 pathEndPos;
        V3 requestEndPos;
        tmpPath.GetEndPosition(pathEndPos);
        v3copy(requestEndPos, endLocation.m_vPos);
        if (!vIsEqual(pathEndPos, requestEndPos))
            tmpPath.Clear();
    }
    if (tmpPath.GetSize() <= 0) {
        if (!FindPath(*request->m_Source, endLocation, tmpPath, aLinks, iLength, request->m_GoOutside,
                request->m_ActorKeymask)) {
            tmpPath.SetBuffer(0);
            return false;
        }
    }
    // Port: Add the door actions before allocating the final path buffer.
    if (request->m_Reservation && !InsertDoorActions(tmpPath, m_pNodes, m_iNodeCount, m_pLinks, m_iLinkCount)) {
        tmpPath.SetBuffer(0);
        return false;
    }
    if (AllocateBufferPath(tmpPath, request->m_Path) && request->m_Reservation) {
        RemoveNode(request->m_Reservation);
        AddNode(request->m_Reservation, endLocation);
    }
    tmpPath.SetBuffer(0);
    return true;
}

// Port copy of 0x001740dc: PF4RunTime::ZData::RemapDoorRefs (100 bytes) (src/engine/pathfinder4/pf4runtime.cpp)
void PF4RunTime::ZData::RemapDoorRefs(unsigned int *pRemaps, unsigned int lNrPackedGeoms)
{
    for (int i = 0; i < m_iLinkCount; i++) {
        // Port: A link with no door controller has no one-based index to remap.
        if (!m_pLinks[i].m_rDoorController)
            continue;
        if (m_pLinks[i].m_rDoorController < lNrPackedGeoms)
            m_pLinks[i].m_rDoorController = pRemaps[m_pLinks[i].m_rDoorController - 1];
    }
}
