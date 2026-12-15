#ifndef OPENBLOOD_PORT_DOORDATA_H
#define OPENBLOOD_PORT_DOORDATA_H

#include "engine/pathfinder4/pf4runtime.h"

namespace PF4RunTime {
// Custom link type written by the GLB navigation exporter.
enum { eDoorSpan = 0x82 };
bool InsertDoorActions(PF4::ZPath &path, const ZNode *nodes, int nodeCount, const ZLink *links, int linkCount);
}

#endif
