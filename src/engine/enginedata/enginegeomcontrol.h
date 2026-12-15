#ifndef OPENBLOOD_INCLUDE_ENGINE_ENGINEDATA_ENGINEGEOMCONTROL_H
#define OPENBLOOD_INCLUDE_ENGINE_ENGINEDATA_ENGINEGEOMCONTROL_H

#include "openblood/layout.h"

#include "openblood/engine_types.h"

class ZBaseGeom;

struct ZEngineGeomControlLayoutCheck;

class ZEngineGeomControl {
    friend struct ZEngineGeomControlLayoutCheck;

public:
    ZEngineGeomControl();
    virtual void GeomMoved(ZBaseGeom *pBaseGeom);
    virtual void UpdateMovedGeoms();
    virtual void Clear();
    void SetChangeDetection(bool bChangeDetection) { m_bChangeDetection = bChangeDetection; }
    bool GetChangeDetection() const { return m_bChangeDetection; }

protected:
    virtual void JonsLights();
    virtual void UpdateChangedLights(ZBaseGeom **pBaseGeomList, uint32 lNrLights);

private:
    REF m_MovedGeoms[128];            // 0x004 geometry references
    uint32 m_lNrMovedGeoms;           // 0x204
    bool m_bChangeDetection;          // 0x208
    unsigned char unknown_209[0x3];
};

typedef char check_zenginegeomcontrol_size[(sizeof(void *) != 4 || (sizeof(ZEngineGeomControl) == 0x20c)) ? 1 : -1];
typedef char check_zenginegeomcontrol_align[(sizeof(void *) != 4 || (__alignof__(ZEngineGeomControl) == 4)) ? 1 : -1];

struct ZEngineGeomControlLayoutCheck {
    OBM_LAYOUT_CHECK(check_movedgeoms_offset, ((unsigned int)&(((ZEngineGeomControl *)0)->m_MovedGeoms) == 0x004));
    OBM_LAYOUT_CHECK(check_nrmovedgeoms_offset, ((unsigned int)&(((ZEngineGeomControl *)0)->m_lNrMovedGeoms) == 0x204));
    OBM_LAYOUT_CHECK(check_changedetection_offset, ((unsigned int)&(((ZEngineGeomControl *)0)->m_bChangeDetection) == 0x208));
};

extern ZEngineGeomControl EngineGeomControl;

#endif
