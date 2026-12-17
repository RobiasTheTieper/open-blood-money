#include "engine/pathfinder4/_sdl/doordata.h"

using namespace PF4RunTime;

// Fill the queue completely, then consume the heap while retaining every
// predecessor for reconstruction. The closed set must never overwrite the tail.
static bool CheckQueue(ZOpenNodeList &queue, ZNodeData *nodes, int count) {
    queue.SetNodeData(nodes, count);
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = count - 1; i >= 0; --i) {
            if (nodes[i].iOpenNode != -1)
                return false;
            queue.DecreaseKey(i - 1, i, 0, 0, 0, float(i + count), float(i));
        }
        queue.DecreaseKey(-1, 0, 0, 0, 0, 0, 0);
        const int take = pass == 1 ? count / 2 : count;
        for (int i = 0; i < take; ++i) {
            if (queue.ExtractMin() != i || queue.GetParent(i) != i - 1)
                return false;
            queue.SetVisited(i, true);
        }
        if (take == count && queue.ExtractMin() != -1)
            return false;
        for (int i = 0; i < count; ++i)
            if (queue.GetVisited(i) != (i < take) || queue.GetCost(i) != float(i))
                return false;
        queue.ResetUsedNodeData();
    }
    return true;
}

// The final route can cross several doors in a different order from
// their records. Half-open segments must not double an action at a bend.
static bool CheckDoors() {
    ZNode nodes[4] = {};
    ZLink links[3] = {};
    links[0].m_Type = eExit;
    for (int i = 0; i < 2; ++i) {
        float z = i ? -100.0f : 100.0f;
        nodes[i * 2].m_kPos = ZVector2f(0, z);
        nodes[i * 2 + 1].m_kPos = ZVector2f(80, z);
        links[i + 1].m_Type = eDoorSpan;
        links[i + 1].m_iAction = PF4::PWA_DOOR;
        links[i + 1].m_iNode = i * 2;
        links[i + 1].m_rDoorController = i + 1;
    }
    PF4::ZDataRef refs[8];
    for (int direction = -1; direction <= 1; direction += 2) {
        PF4::ZPath path(refs, 8);
        float a[] = { 50, 0, -200.0f * direction };
        float b[] = { 50, 0, 200.0f * direction };
        path.AddVertex(a);
        path.AddVertex(b);
        if (!InsertDoorActions(path, nodes, 4, links, 3) || path.GetSize() != 6 || path.GetCost() != 400)
            return false;
        for (int i = 0; i < 2; ++i) {
            const PF4::ZDataRef &before = refs[1 + 2 * i], &action = refs[2 + 2 * i];
            int link = direction > 0 ? 2 - i : 1 + i;
            if (before.Type() != PF4::eNode || before.Id() != links[link].m_iNode || action.Type() != PF4::eLink || action.Id() != link || action.m_Pos[0] != 50 || action.m_Pos[1] != nodes[before.Id()].m_kPos.y)
                return false;
        }
    }
    PF4::ZPath path(refs, 8);
    float start[] = { 0, 0, 0 }, bend[] = { 0, 0, 100 }, end[] = { 30, 0, 200 };
    path.AddVertex(start);
    path.AddVertex(bend);
    path.AddVertex(end);
    if (!InsertDoorActions(path, nodes, 4, links, 3) || path.GetSize() != 5)
        return false;
    // Outside the jamb, directly upstairs, and parallel to the panel.
    float misses[][6] = { { 90, 0, 0, 90, 0, 200 }, { 0, 350, 0, 0, 350, 200 }, { -80, 0, 90, 80, 0, 90 } };
    for (int i = 0; i < 3; ++i) {
        path.Clear();
        path.AddVertex(misses[i]);
        path.AddVertex(misses[i] + 3);
        if (!InsertDoorActions(path, nodes, 4, links, 3) || path.GetSize() != 2)
            return false;
    }
    PF4::ZPath small(refs, 3);
    small.AddVertex(start);
    small.AddVertex(end);
    return !InsertDoorActions(small, nodes, 4, links, 3) && small.GetSize() == 2;
}

int main() {
    if (!CheckDoors())
        return 2;
    ZOpenNodeList queue;
    static ZNodeData nodes[32767];
    const int sizes[] = { 1, 2, 999, 1000, 1001, 8192, 32767, 25 };
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i)
        if (!CheckQueue(queue, nodes, sizes[i]))
            return 1;
    return 0;
}
