#ifndef OPENBLOOD_INCLUDE_ENGINE_SHARED_DYNAMICS1D_PARTICLE1D_H
#define OPENBLOOD_INCLUDE_ENGINE_SHARED_DYNAMICS1D_PARTICLE1D_H

#include "openblood/layout.h"

class ISerializerStream;

struct CParticle1D {
    CParticle1D();
    virtual void LoadSave(ISerializerStream &stream, const bool bSaving);
    void SetParamsHeavyCar();
    void InitGroundPos(float fMinPos);
    void InitPos(float fPos);
    void SetGroundAndHorSpeed(float fMinPos, float fHorSpd);
    void VerletG(float fDeltaTime);
    bool AtMinPos();
    void SetMass(float fMass);
    float GetMass();
    float GetGroundPos();

    float m_fPos;                                   // 0x04
    float m_fPrePos;                                // 0x08
    float m_fForce;                                 // 0x0c
    float m_fMinPos;                                // 0x10
    float m_fInvMass;                               // 0x14
};

typedef char check_cparticle1d_size[(sizeof(void *) != 4 || (sizeof(CParticle1D) == 0x18)) ? 1 : -1];
typedef char check_cparticle1d_align[(sizeof(void *) != 4 || (__alignof__(CParticle1D) == 4)) ? 1 : -1];

#define OPENBLOOD_PARTICLE1D_OFFSET(type, member) ((unsigned int)&(((type *)0)->member))
struct CParticle1DLayoutCheck {
    OBM_LAYOUT_CHECK(check_ground_pos_offset, (OPENBLOOD_PARTICLE1D_OFFSET(CParticle1D, m_fMinPos) == 0x10));
};
#undef OPENBLOOD_PARTICLE1D_OFFSET

typedef float (CParticle1D::*CParticle1DGetGroundPosMethod)();

#endif
