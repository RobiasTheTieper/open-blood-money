#ifndef OPENBLOOD_INCLUDE_HITMAN3_BACKGROUND_FIREWORK_H
#define OPENBLOOD_INCLUDE_HITMAN3_BACKGROUND_FIREWORK_H

#include "openblood/layout.h"

class ISerializerStream;
class ZGEOM;

#include "openblood/engine_types.h"
#include "engine/geomsbase/cbaseevent.h"
#include "engine/serializerlib/ext_zmsg.h"
class ZGROUP;

#include "engine/geomsbase/zpropertyinfo.h"

namespace RTP { struct ZPropertyInfo; }
class CFireworkGroupController : public CBaseEvent<ZGROUP> {
    friend struct cProperties;
    friend struct CFireworkGroupControllerLayoutCheck;

public:
    CFireworkGroupController();
    virtual ~CFireworkGroupController();
    const ZPropertyInfo &GetProperties() const;
    static ZPropertyInfo Info;
    static ZMessageResolver m_msgActivateGroup;
    void CopyData(ZEventBase *pSource);
    bool PostLoad(ISerializerStream &stream);
    void FrameUpdate();
    void Init();
    void ActivateGroup();

private:
    float m_fActivationPeriod;      // 0x30
    bool m_bRunAtStartup;           // 0x34
    bool m_bFirstRun;               // 0x35
    unsigned char unknown_036[2];   // 0x36 alignment
    float m_fLastActivationTime;    // 0x38
};

struct CFireworkGroupControllerLayoutCheck {
    OBM_LAYOUT_CHECK(check_activationperiod_offset, ((unsigned int)&(((CFireworkGroupController *)0)->m_fActivationPeriod) == 0x30));
    OBM_LAYOUT_CHECK(check_runatstartup_offset, ((unsigned int)&(((CFireworkGroupController *)0)->m_bRunAtStartup) == 0x34));
    OBM_LAYOUT_CHECK(check_firstrun_offset, ((unsigned int)&(((CFireworkGroupController *)0)->m_bFirstRun) == 0x35));
    OBM_LAYOUT_CHECK(check_lastactivationtime_offset, ((unsigned int)&(((CFireworkGroupController *)0)->m_fLastActivationTime) == 0x38));
};

OBM_LAYOUT_CHECK(check_cfireworkgroupcontroller_size, (sizeof(CFireworkGroupController) == 0x3c));
OBM_LAYOUT_CHECK(check_cfireworkgroupcontroller_align, (__alignof__(CFireworkGroupController) == 4));

class CFireworkBox : public CBaseEvent<ZGEOM> {
    friend struct cProperties;
    friend struct CFireworkBoxLayoutCheck;

public:
    CFireworkBox();
    virtual ~CFireworkBox();
    const ZPropertyInfo &GetProperties() const;
    static ZPropertyInfo Info;
    static ZMessageResolver m_msgActivateGroup;
    static ZMessageResolver m_msgActivate;
    void CopyData(ZEventBase *pSource);
    bool PostLoad(ISerializerStream &stream);
    int32 Command(ZMSG Msg, void *pData);
    void FrameUpdate();
    void Init();
    void ActivateFirework();
    void CalculateRandomCone(float *m0);

private:
    REF m_rVisibilityBox;              // 0x30 serialized visibility box reference
    REF m_rFireWorkEffectGroup;        // 0x34 serialized effect group reference
    float m_fActivationPeriod;         // 0x38
    int m_nNumbeOfShots;               // 0x3c recovered spelling
    float m_fConeAngle;                // 0x40
    float m_fRandomHeight;             // 0x44
    bool m_bShootAtActivation;         // 0x48
    unsigned char unknown_049[3];      // 0x49 alignment before the counter
    int m_nShotCounter;                // 0x4c
    float m_fLastActivationTime;       // 0x50
};

struct CFireworkBoxLayoutCheck {
    OBM_LAYOUT_CHECK(check_visibilitybox_offset, ((unsigned int)&(((CFireworkBox *)0)->m_rVisibilityBox) == 0x30));
    OBM_LAYOUT_CHECK(check_fireworkeffectgroup_offset, ((unsigned int)&(((CFireworkBox *)0)->m_rFireWorkEffectGroup) == 0x34));
    OBM_LAYOUT_CHECK(check_boxactivationperiod_offset, ((unsigned int)&(((CFireworkBox *)0)->m_fActivationPeriod) == 0x38));
    OBM_LAYOUT_CHECK(check_numbeofshots_offset, ((unsigned int)&(((CFireworkBox *)0)->m_nNumbeOfShots) == 0x3c));
    OBM_LAYOUT_CHECK(check_coneangle_offset, ((unsigned int)&(((CFireworkBox *)0)->m_fConeAngle) == 0x40));
    OBM_LAYOUT_CHECK(check_randomheight_offset, ((unsigned int)&(((CFireworkBox *)0)->m_fRandomHeight) == 0x44));
    OBM_LAYOUT_CHECK(check_shootatactivation_offset, ((unsigned int)&(((CFireworkBox *)0)->m_bShootAtActivation) == 0x48));
    OBM_LAYOUT_CHECK(check_shotcounter_offset, ((unsigned int)&(((CFireworkBox *)0)->m_nShotCounter) == 0x4c));
    OBM_LAYOUT_CHECK(check_boxlastactivationtime_offset, ((unsigned int)&(((CFireworkBox *)0)->m_fLastActivationTime) == 0x50));
};

typedef char check_cfireworkbox_size[(sizeof(void *) != 4 || (sizeof(CFireworkBox) == 0x54)) ? 1 : -1];
typedef char check_cfireworkbox_align[(sizeof(void *) != 4 || (__alignof__(CFireworkBox) == 4)) ? 1 : -1];

#endif
