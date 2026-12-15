#ifndef OPENBLOOD_INCLUDE_ENGINE_BOIDS_BOIDSYSTEM_BOIDSYSTEM_H
#define OPENBLOOD_INCLUDE_ENGINE_BOIDS_BOIDSYSTEM_BOIDSYSTEM_H

#include "openblood/layout.h"

#include "engine/boids/boid.h"
#include "hitman3/gui/hm3savebase.h"

namespace PF4 { class ZInterface; }

class ZBoidSystem {
public:
    ZBoidSystem(PF4::ZInterface *pPathFinder);
    void AddBoid(ZBoid *boid);
    void FrameUpdate();
    int NewBoidID() { return m_NextBoidID++; }

private:
    ZBoidList m_pkBoids;
    PF4::ZInterface *m_Pathfinder;
    int m_NextBoidID;
};

OBM_LAYOUT_CHECK(check_zboidsystem_size, sizeof(ZBoidSystem) == 0x14);

#endif
