#ifndef OPENBLOOD_INCLUDE_ENGINE_GEOMSBASE__PS2_ZPARTICLEBOX_ASMPS2_H
#define OPENBLOOD_INCLUDE_ENGINE_GEOMSBASE__PS2_ZPARTICLEBOX_ASMPS2_H

#include "openblood/engine_types.h"

struct ZParticleSubBox;

// Scratchpad layout of the particle box visibility test: the sub boxes are
// DMA'd to the low bank, the indices of the visible ones are written above it.
enum EParticleBoxScratchpad {
    SPR_PARTICLE_BOXES = 0x70000900,
    SPR_VISIBLE_BOX_INDICES = 0x70001200
};

// Quadwords of sub boxes the visibility test transfers in one DMA.
enum EParticleBoxTransfer {
    PARTICLE_BOX_TRANSFER_QUADWORDS = 0x90
};

extern "C" {
uint32 ZParticleBox_CalcVisi(const ZParticleSubBox *pBoxes, const float *pClipPlanes, uint32 lNrBoxes);
}

#endif
