#include "engine/geomsextend/zfactoryproducer.h"
#include "engine/geomsbase/zboneparticle.h"
#include "engine/enginedata/geombuffer.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/zstdlib/ccom.h"
#include "engine/drawing/old/zdrawbuffer.h"
#include "engine/zstdlib/zmath.h"
#include "engine/system/debugbreak.h"
#include "engine/system/sysinterface.h"
#include "openblood/crt.h"

// 0x001765b4: ZBoneParticle::ZBoneParticle (48 bytes)
ZBoneParticle::ZBoneParticle(const char *Name, ZBaseGeom *pBaseGeom) : ZSTDOBJ(Name, pBaseGeom) {
}

TypeID ZBloodSpray::m_Id = 0;
TypeID ZBloodSpray::m_Mask = 0;
ZFactoryProducer<ZBloodSpray> ZBloodSpray_Producer(0x2000ed,
    ZGEOMCLASSINFO("ZBloodSpray", sizeof(ZBloodSpray), 0, 0x2000ed, 0, "ZSTDOBJ",
        ZGeomValidator<ZBloodSpray>::SetTypeIDAndMask, &ZBloodSpray::m_Id, &ZBloodSpray::m_Mask));
ZGEOMCLASSINFO &ZBloodSpray::m_OldClassInfo = ZBloodSpray_Producer.m_Data;
TypeID ZMotionBlur::m_Id = 0;
TypeID ZMotionBlur::m_Mask = 0;
ZFactoryProducer<ZMotionBlur> ZMotionBlur_Producer(0x2000f4,
    ZGEOMCLASSINFO("ZMotionBlur", sizeof(ZMotionBlur), 0, 0x2000f4, 0, "ZSTDOBJ",
        ZGeomValidator<ZMotionBlur>::SetTypeIDAndMask, &ZMotionBlur::m_Id, &ZMotionBlur::m_Mask));
ZGEOMCLASSINFO &ZMotionBlur::m_OldClassInfo = ZMotionBlur_Producer.m_Data;

// 0x001765e4: ZBoneParticle::~ZBoneParticle (36 bytes)
ZBoneParticle::~ZBoneParticle() {}

// 0x00176608: ZBoneParticle::~ZBoneParticle (36 bytes)

// 0x0017662c: ZBoneParticle::~ZBoneParticle (52 bytes)

// 0x00176660: ZBoneParticle::ClassInit (8 bytes)
void ZBoneParticle::ClassInit() {}

// 0x00176668: ZBoneParticle::FindParticles (132 bytes)
int ZBoneParticle::FindParticles(ZBaseGeom *pOwner, uint32 BoneId) {
    REF rOwner = ZGeomBuffer::m_Instance->GeomPtrToRef(pOwner);
    for (uint32 iParticle = 0; iParticle < m_iNumParticles; iParticle++) {
        Particle *pParticle = m_pParticles[iParticle];
        if (rOwner == pParticle->m_rOwner && BoneId == pParticle->m_iBoneId)
            return iParticle;
    }
    return -1;
}

// 0x001766ec: ZBoneParticle::DrawBufferViewUpdate (172 bytes)
bool ZBoneParticle::DrawBufferViewUpdate(ZDrawBuffer *pDrawBuffer, ZBaseGeom *pOwnerBaseGeom, uint32 lBoneId) {
    int ID = FindParticles(pOwnerBaseGeom, lBoneId);
    if (ID != -1) {
        Particle *b = m_pParticles[ID];
        if (b->m_pSprites.lNumSprites) {
            M33 m2;
            V3 p2;
            mreset(m2);
            vreset(p2);
            pDrawBuffer->DrawSpriteArray(m_Prim, &b->m_pSprites, m2, p2, 8, false, 0);
        }
    }
    return false;
}

// 0x00176798: ZBoneParticle::CorrectOwnerDrawMatrix (132 bytes)
void ZBoneParticle::CorrectOwnerDrawMatrix(float *m0, float *p0, ZBaseGeom *pOwnerBaseGeom, uint32 lBoneId) {
    int iParticle = FindParticles(pOwnerBaseGeom, lBoneId);
    if (iParticle != -1)
        RenderParticleGroup(iParticle, pOwnerBaseGeom, 0, 0, m0, p0);
}

// 0x0017681c: ZBloodSpray::ZBloodSpray (88 bytes)
ZBloodSpray::ZBloodSpray(const char *pName, ZBaseGeom *pBaseGeom) : ZBoneParticle(pName, pBaseGeom), m_fAccumTime(0) {
}

// 0x00176874: ZBloodSpray::~ZBloodSpray (36 bytes)
ZBloodSpray::~ZBloodSpray() {}

// 0x00176898: ZBloodSpray::~ZBloodSpray (52 bytes)

// 0x001768cc: ZBloodSpray::ClassInit (220 bytes)
void ZBloodSpray::ClassInit() {
    g_pEngineData->GetSceneCom()->SetVal("rBloodSpray", ZGeomBuffer::m_Instance->GeomPtrToRef(m_pBaseGeom), CCOM_TYPE_GEOMREF);
    m_pParticles = m_pBloodSprayers;
    for (uint32 i = 0; i < 4; i++) {
        Particle *bloodspray = &m_bloodSprayers[i];
        m_pParticles[i] = bloodspray;
        bloodspray->m_pSprites.lNumSprites = 0;
        bloodspray->m_pSprites.pSprites = &SpriteElements[i][0];
        bloodspray->m_pData = &data[i][0];
    }
    m_fAccumTime = 0;
}

// 0x001769a8: ZBloodSpray::RenderParticleGroup (1748 bytes)
void ZBloodSpray::RenderParticleGroup(uint32 ID, ZBaseGeom *pOwner, ZRender *pDrawBuffer, ZCAMERA *pCamera, const float *m0, const float *p0) {
    V3 pos = { 15.0f, 0.0f, 4.0f };
    M33 mat;
    mreset(mat);
    vmmul(pos, m0);
    vadd(pos, p0);
    v3copy(mat, m0);
    Particle *b = m_pParticles[ID];
    while (b->m_iAddParticles) {
        b->m_iAddParticles--;
        if (b->m_pSprites.lNumSprites < 7) {
            uint32 startParticle;
            if (vlen(m_directionVectors[ID][b->m_iAddParticles]) > 2.0f)
                ZDebugBreak();
            vscalar(m_directionVectors[ID][b->m_iAddParticles], 32.0f);
            startParticle = b->m_pSprites.lNumSprites;
            b->m_fFirstTime = 0;
            b->m_pSprites.lNumSprites += 6;
            b->m_fStartTime = g_pSysInterface->FrameTime;
            for (uint32 i = startParticle; i < startParticle + 6; i++) {
                v3copy(b->m_pData[i].m_LastPos, pos);
                b->m_pData[i].frames = 0;
                b->m_pSprites.pSprites[i].fAngle = 0;
                b->m_pSprites.pSprites[i].fScale = g_pSysInterface->FRand(0, 0) * 4.0f + 12.0f;
                zmath::vset(b->m_pSprites.pSprites[i].p, 0.0f, 0.0f, 0.0f);
                b->m_pData[i].value = BoneVolume[ID] * 15.0f;
                if (m_bNoMoreBlood[ID])
                    b->m_pData[i].value *= 0.5f;
                if (b->m_pData[i].value < 4.0f)
                    b->m_pData[i].value = 4.0f;
                b->m_pData[i].ss = g_pSysInterface->FRand(0, 0) * 0.5f + 3.0f;
                b->m_pData[i].ss *= BoneVolume[ID];
                float *spd = b->m_pData[i].speed;
                zmath::vset(spd,
                    (g_pSysInterface->FRand(0, 0) * 2.0f - 1.0f) * 2.0f,
                    (g_pSysInterface->FRand(0, 0) * 2.0f - 1.0f) * 2.0f,
                    (g_pSysInterface->FRand(0, 0) * 2.0f - 1.0f) * 2.0f);
                vadd(spd, m_directionVectors[ID][b->m_iAddParticles]);
                if (i < startParticle + 2) {
                    spd[0] *= -0.5f;
                    spd[1] *= -0.5f;
                    spd[2] *= -0.5f;
                }
                v3copy(b->m_pData[i].position, pos);
            }
        }
    }
    if (b->m_pSprites.lNumSprites) {
        float fDeltaTime = g_pSysInterface->DeltaFrameTime * 30.0f + m_fAccumTime;
        m_fAccumTime = fDeltaTime - static_cast<int32>(fDeltaTime);
        for (uint32 i = 0; i < b->m_pSprites.lNumSprites; i++) {
            if (b->m_pData[i].value <= 0.0f) {
                b->m_pSprites.lNumSprites--;
                memcpy(&b->m_pSprites.pSprites[i], &b->m_pSprites.pSprites[b->m_pSprites.lNumSprites], sizeof(SSpriteArrayElement));
                memcpy(&b->m_pData[i], &b->m_pData[b->m_pSprites.lNumSprites], sizeof(BloodParticleData));
                i--;
                continue;
            }
            const uint32 value = static_cast<int32>(b->m_pData[i].value);
            b->m_pSprites.pSprites[i].fScale += b->m_pData[i].ss * fDeltaTime;
            b->m_pSprites.pSprites[i].lColor = (value << 28) | 0xffffff;
            for (int a = 0; a < static_cast<int32>(fDeltaTime); a++) {
                b->m_pData[i].position[0] += b->m_pData[i].speed[0];
                b->m_pData[i].speed[0] *= 0.85f;
                b->m_pData[i].position[1] += b->m_pData[i].speed[1];
                b->m_pData[i].speed[1] *= 0.85f;
                b->m_pData[i].position[2] += b->m_pData[i].speed[2];
                b->m_pData[i].speed[2] *= 0.85f;
            }
            v3copy(b->m_pSprites.pSprites[i].p, b->m_pData[i].position);
            b->m_pData[i].value -= fDeltaTime;
        }
    }
}

// 0x0017707c: ZMotionBlur::ZMotionBlur (136 bytes)
ZMotionBlur::ZMotionBlur(const char *Name, ZBaseGeom *pBaseGeom) : ZSTDOBJ(Name, pBaseGeom), m_fAccumTime(0) {
    m_lNrObjectsActive = 0;
    for (int i = 0; i < 16; i++)
        m_pObjectQueue[i] = &m_ObjectQueue[i];
}

// 0x00177104: ZMotionBlur::~ZMotionBlur (36 bytes)
ZMotionBlur::~ZMotionBlur() {}

// 0x00177128: ZMotionBlur::~ZMotionBlur (52 bytes)

// 0x0017715c: ZMotionBlur::ClassInit (28 bytes)
void ZMotionBlur::ClassInit() {
    m_pBaseGeom->SetOwnerDraw(true);
}

// 0x00177178: ZMotionBlur::Draw (384 bytes)
void ZMotionBlur::Draw(ZRender *pDrawBuffer, ZCAMERA *pCamera, const float *m0, const float *p0) {
    if (!pCamera)
        return;
    Data *obj = GetObject(m_pBaseGeom, 0);
    if (!obj)
        return;
    if (!obj->m_bFirstTime) {
        float dist = vdist(p0, obj->pos);
        uint32 numSteps = static_cast<int32>(dist * 0.25f + 1.0f);
        float fStepVal = 1.0f / static_cast<float>(numSteps);
        if (numSteps > 16)
            numSteps = 16;
        float p = 1.0f;
        for (uint32 i = 0; i < numSteps; i++) {
            V3 pos;
            vpul(pos, obj->pos, p0, p);
            M33 mat;
            mpul(mat, obj->mat, m0, p);
            p -= fStepVal;
        }
    }
    obj->m_bFirstTime = false;
    mcpy(obj->mat, m0);
    v3copy(obj->pos, p0);
}

// 0x001772f8: ZMotionBlur::GetObject (316 bytes)
ZMotionBlur::Data *ZMotionBlur::GetObject(ZBaseGeom *pOwner, uint32 BoneId) {
    const TIMETYPE fPreFrameTime = g_pSysInterface->PreFrameTime;
    Data *obj;
    uint32 i;
    for (i = 0; i < m_lNrObjectsActive;) {
        obj = m_pObjectQueue[i];
        if (obj->pOwner == pOwner && obj->BoneId == BoneId)
            goto found;
        if (fPreFrameTime - obj->fFrameTime > 0.25f) {
            m_lNrObjectsActive--;
            if (i != m_lNrObjectsActive) {
                uintptr *mpo = reinterpret_cast<uintptr *>(m_pObjectQueue);
                mpo[i] ^= mpo[m_lNrObjectsActive];
                mpo[m_lNrObjectsActive] ^= mpo[i];
                mpo[i] ^= mpo[m_lNrObjectsActive];
            }
        } else {
            i++;
        }
    }
    if (m_lNrObjectsActive == 16)
        return 0;
    obj = m_pObjectQueue[m_lNrObjectsActive++];
    obj->pOwner = pOwner;
    obj->BoneId = BoneId;
    obj->m_bFirstTime = true;
found:
    obj->fFrameTime = g_pSysInterface->FrameTime;
    return obj;
}

// 0x00177434: __static_initialization_and_destruction_0 (608 bytes)

// 0x00177694: global constructors keyed to ZBoneParticle::ZBoneParticle(char const*, ZBaseGeom*) (28 bytes)

// 0x001776b0: global destructors keyed to ZBoneParticle::ZBoneParticle(char const*, ZBaseGeom*) (28 bytes)

// 0x0043fdb0: ZSTDOBJ::GetProperties (12 bytes)
const ZPropertyInfo &ZSTDOBJ::GetProperties() const {
    return Info;
}

// 0x0043fdbc: ZSTDOBJ::GetObjectId (12 bytes)
TypeID ZSTDOBJ::GetObjectId() const {
    return m_Id;
}

// 0x0043fdc8: ZSTDOBJ::GetObjectIdAndMask (28 bytes)
void ZSTDOBJ::GetObjectIdAndMask(TypeID &id, TypeID &mask) const {
    id = m_Id;
    mask = m_Mask;
}

// 0x0043fde4: ZSTDOBJ::GetOldClassInfo (12 bytes)
ZGEOMCLASSINFO *ZSTDOBJ::GetOldClassInfo() const {
    return &m_OldClassInfo;
}

// 0x0043fdf0: ZBoneParticle::WantDrawBufferControl (8 bytes)
bool ZBoneParticle::WantDrawBufferControl() { return true; }

// 0x0043fdf8: ZBloodSpray::GetProperties (12 bytes)
const ZPropertyInfo &ZBloodSpray::GetProperties() const {
    return Info;
}

// 0x0043fe04: ZBloodSpray::GetObjectId (12 bytes)
TypeID ZBloodSpray::GetObjectId() const {
    return m_Id;
}

// 0x0043fe10: ZBloodSpray::GetObjectIdAndMask (28 bytes)
void ZBloodSpray::GetObjectIdAndMask(TypeID &id, TypeID &mask) const {
    id = m_Id;
    mask = m_Mask;
}

// 0x0043fe2c: ZBloodSpray::GetOldClassInfo (12 bytes)
ZGEOMCLASSINFO *ZBloodSpray::GetOldClassInfo() const {
    return &m_OldClassInfo;
}

// 0x0043fe38: ZMotionBlur::GetProperties (12 bytes)
const ZPropertyInfo &ZMotionBlur::GetProperties() const {
    return Info;
}

// 0x0043fe44: ZMotionBlur::GetObjectId (12 bytes)
TypeID ZMotionBlur::GetObjectId() const {
    return m_Id;
}

// 0x0043fe50: ZMotionBlur::GetObjectIdAndMask (28 bytes)
void ZMotionBlur::GetObjectIdAndMask(TypeID &id, TypeID &mask) const {
    id = m_Id;
    mask = m_Mask;
}

// 0x0043fe6c: ZMotionBlur::GetOldClassInfo (12 bytes)
ZGEOMCLASSINFO *ZMotionBlur::GetOldClassInfo() const {
    return &m_OldClassInfo;
}

template void ZGeomValidator<ZBloodSpray>::SetTypeIDAndMask(TypeID, TypeID);

template void ZGeomValidator<ZMotionBlur>::SetTypeIDAndMask(TypeID, TypeID);

// 0x0043fea0: ZFactory<ZGEOM>::Add (100 bytes)

// 0x0043ff04: ZFactory<ZGEOM>::Find (52 bytes)

// 0x0043ff38: ZFactoryProducer<ZBloodSpray>::Create (72 bytes)
template ZGEOM *ZFactoryProducer<ZBloodSpray>::Create(ZGEOMCLASSINFO &);

// 0x0043ff80: ZFactoryProducer<ZMotionBlur>::Create (72 bytes)
template ZGEOM *ZFactoryProducer<ZMotionBlur>::Create(ZGEOMCLASSINFO &);

template ZBloodSpray *znew_placement<ZBloodSpray, const char *, ZBaseGeom *>(void *, const char *, ZBaseGeom *);

template ZMotionBlur *znew_placement<ZMotionBlur, const char *, ZBaseGeom *>(void *, const char *, ZBaseGeom *);

