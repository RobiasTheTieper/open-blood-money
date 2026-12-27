// Port versions of ZOldDrawBase functions (docs/development/port/overrides.md).

#include "engine/drawing/old/_sdl/zolddrawsdl.h"
#include "engine/drawing/old/_sdl/zoldviewsdl.h"
#include "engine/drawing/old/_sdl/characterlightssdl.h"
#include "engine/drawing/old/_sdl/lightssdl.h"
#include "engine/drawing/old/_sdl/shadowmapsdl.h"
#include "engine/drawing/shadowlist.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/listuser.h"
#include "engine/geomsbase/zlight.h"
#include "engine/geomsextend/zlnkobj.h"
#include "engine/geomsextend/zplayer.h"
#include "engine/system/debugbreak.h"
#include "engine/system/minmax.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/ccom.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zmath.h"
#include "engine/drawing/_sdl/pclightingsdl.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/settingssdl.h"
#include "openblood/crt.h"

namespace {

enum {
    // Twice the PS2's: the port's list holds 64-bit pointers. The receivers
    // and casters of the light at hand follow it (shadowlist.cpp in
    // engine-drawing.patch), 0x80 of each.
    SHADOW_LIST_BUFFER_SIZE = 0x2000,
    SHADOW_LIST_STORAGE_SIZE = 0x2800,
    UNINITIALIZED_MEMORY_FILL = 0xcccccccc,
    // SPrimLight::lLightControl bit the PC data sets on lights that cast no
    // character drop shadow (below).
    PRIMLIGHT_PC_NO_DROP_SHADOW = 0x4
};

// The PC's shadow-buffer pass (PC 0x4b42d0, the test at 0x4b4477) passes a light to
// ZShadowListBuild::ProcessLight only when its record's light control has
// neither 0x4 nor, at shader quality 2 or more, 0x2 (a light with 0x2 casts
// its own shadow map in the PC's Lighting pass, PC 0x4b5a70, which the port
// does not draw, so those keep their drop shadows). The PS2 has no such test,
// and the disc's lights do not set 0x4. With the PC data, M02's
// Yellow_Fill02_PC (0x4, a fill spot about 150 units above the bridge) cast
// the guests' shadows across the bridge floor as large dark blots the PC does
// not draw.
bool CastsDropShadow(const ZBaseGeom *pLightBaseGeom)
{
    if (!PcDataActive())
        return true;
    const SPrimLight *pPrim = static_cast<const SPrimLight *>(ResolvePrim(pLightBaseGeom->GetPrimHandle()));
    return !pPrim || !(pPrim->lLightControl & PRIMLIGHT_PC_NO_DROP_SHADOW);
}

alignas(16) uint8 s_ShadowList[SHADOW_LIST_STORAGE_SIZE];

// How strongly a light casts a character's shadow, 0 to 1 (PC 0x4b2c10): its
// range and cone, as ZOldDrawBase::CalculateShadowIntensity has them, but for
// the caster's middle and less his radius, where that takes his feet. Light
// from the side casts as strongly as light from above, except in the scenes
// that ask for the PS2's weakening (PC_XBOX_EnableDotFadeDropShadows).
float PcShadowIntensity(const ZBaseGeom *pLight, const ZBaseGeom *pCaster, bool bDotFade)
{
    const SPrimLightSpotSquare *pPrimLight = static_cast<const SPrimLightSpotSquare *>(ResolvePrim(pLight->GetPrimHandle()));
    if (pPrimLight->lLightType == LIGHTTYPE_ENVIRONMENT || pPrimLight->lLightType == LIGHTTYPE_ENVIRONMENT_DIRECTIONAL)
        return 1.0f;
    if (pPrimLight->lLightType > LIGHTTYPE_ENVIRONMENT)
        return 0.0f;
    V3 pos;
    v3copy(pos, pCaster->Cen());
    V3 norm = { 0.0f, 1.0f, 0.0f };
    pCaster->GetRootPoint(pos);
    pLight->GetLocalPointVect(pos, norm);
    V3 direction = { 0.0f, 1.0f, 0.0f };
    const float fDistance = ZMax(vnorm(direction, pos) - pCaster->Radius(), 0.0f);
    float result = ZMin(ZMax((pPrimLight->fFarRange - fDistance) / (pPrimLight->fFarRange - pPrimLight->fNearRange), 0.0f), 1.0f);
    if (bDotFade)
        result *= ZMax(-vdot(direction, norm), 0.0f);
    if (pPrimLight->lLightType != LIGHTTYPE_OMNI && pPrimLight->lLightType != LIGHTTYPE_SPOTSQUARE)
        return result;
    if (pos[2] <= 0.0f)
        return 0.0f;
    float t;
    if (pPrimLight->lLightType == LIGHTTYPE_OMNI) {
        t = (direction[2] - pPrimLight->fCosFallOff) / (pPrimLight->fCosHotSpot - pPrimLight->fCosFallOff);
        t = ZMin(ZMax(t, 0.0f), 1.0f);
    } else {
        const float fTanFallOff = tanf(pPrimLight->fFallOff);
        const float fHalfX = fTanFallOff * sqrtf(pPrimLight->fAspect);
        const float fHalfY = fHalfX / pPrimLight->fAspect;
        const float fEdge = 1.0f - tanf(pPrimLight->fHotSpot) / fTanFallOff;
        const float tx = (ZAbs(pos[0] / (fHalfX * pos[2])) - 1.0f) / fEdge;
        const float ty = (ZAbs(pos[1] / (fHalfY * pos[2])) - 1.0f) / fEdge;
        t = ZMin(ZMax(tx, -1.0f), 0.0f) * ZMin(ZMax(ty, -1.0f), 0.0f);
    }
    return result * t * t * (3.0f - 2.0f * t);
}

enum {
    SHADOW_PAIRS_MAX = 16
};

// A caster and light pair HandleShadows draws, and what it is ranked by.
struct SShadowPair {
    const ZBaseGeom *pCaster;
    const ZBaseGeom *pLight;
    const ZBaseGeom **ppReceivers;
    int32 lNumReceivers;
    float fIntensity;
    float fStrength;
    bool playerPair;
};

// This frame's pairs, best first (ZOldDrawSDL::ChooseShadowPairs).
SShadowPair s_aPairs[SHADOW_PAIRS_MAX];
int32 s_lNrPairs;
uint64 s_lPairsFrame = ~0ull;

// The scenery they fall on: an open-addressed table of the geoms with a bit for
// each pair, used while its slots' frame is s_lReceiversFrame.
struct SReceiver {
    const ZBaseGeom *pGeom;
    uint32 lPairs;
    uint32 lFrame;
};

enum {
    // The list holds at most 16 pairs of 128.
    RECEIVER_SLOTS = 8192
};

SReceiver s_aReceivers[RECEIVER_SLOTS];
uint32 s_lReceiversFrame;
bool s_bReceivers;

SReceiver *ReceiverSlot(const ZBaseGeom *pGeom)
{
    uint32 lSlot = static_cast<uint32>((reinterpret_cast<uintptr>(pGeom) >> 4) * 2654435761u) % RECEIVER_SLOTS;
    while (s_aReceivers[lSlot].lFrame == s_lReceiversFrame && s_aReceivers[lSlot].pGeom != pGeom)
        lSlot = (lSlot + 1) % RECEIVER_SLOTS;
    return &s_aReceivers[lSlot];
}

// The PC lights a character by a lamp of its own only this near to the camera.
const float LAMP_DISTANCE = 1300.0f;

// Whether characters are lit by the PC's rules this frame, and what the lamps'
// own shadows need is there (shadowmapsdl.cpp).
bool CharacterLampsWanted(SDrawListSDL *pList)
{
    return LightsPcEnvironment() && Settings().bPcShading && pList && pList->pGpu && ShadowMapReady(pList);
}

// A light that follows another one of the pairs' lights gives nobody a lamp.
bool MasterInPairs(const ZBaseGeom *pLight)
{
    const REF rMaster = static_cast<ZLIGHT *>(pLight->GetGeom())->GetMasterLight();
    ZGEOM *pMaster = rMaster ? ZGEOM::RefToPtr(rMaster) : 0;
    for (int32 i = 0; pMaster && i != s_lNrPairs; i++) {
        if (s_aPairs[i].pLight == pMaster->BaseGeom())
            return true;
    }
    return false;
}

} // namespace

// The shadows of the frame, chosen when the first of them is needed: by
// HandleShadows at the shadow break, or before it by the first thing a
// character carries, which is drawn without his lamps' light (CharacterLights).
void ZOldDrawSDL::ChooseShadowPairs()
{
    SDrawListSDL *pList = m_Views.Count() ? static_cast<ZOldViewSDL *>(m_Views[0])->DrawList() : 0;
    const uint64 lFrame = g_pSysInterface->m_lFrameCount | static_cast<uint64>(pList ? pList->lGeneration : 0) << 32;
    if (lFrame == s_lPairsFrame)
        return;
    s_lPairsFrame = lFrame;
    s_lNrPairs = 0;
    s_bReceivers = false;
    CharacterLampsBegin();
    CListUser *pListUser = g_pEngineData->m_pListUser;
    if (!g_pSysInterface->m_lShadowDetail || !pListUser)
        return;
    ZShadowListBuild tShadowList(this);
    tShadowList.Init(s_ShadowList, SHADOW_LIST_BUFFER_SIZE);
    ZOldDrawList<ZLightDrawEntry *, ZArrayBlock>::iterator it;
    for (it = m_Lights.begin(); it != m_Lights.end(); ++it) {
        ZLightDrawEntry *pLightDrawEntry = *it;
        ZBaseGeom *pLightBaseGeom = pLightDrawEntry->m_pBaseGeom;
        // Port: with the PC data, the lights the PC gives no drop shadow.
        if (!CastsDropShadow(pLightBaseGeom))
            continue;
        tShadowList.ProcessLight(pListUser, pLightBaseGeom);
    }
    tShadowList.ProcessEnvironment();
    tShadowList.Compile();
    ZShadowListUser tShadowListCompiled;
    tShadowListCompiled.Init(s_ShadowList);
    int lNumSets = tShadowListCompiled.GetNumSets();
    const bool bPcShadows = PcLightingActive();
    CCom *pSceneCom = g_pEngineData->GetSceneCom();
    const bool bDotFade = bPcShadows && pSceneCom && static_cast<int32>(CComRead(pSceneCom, "PC_XBOX_EnableDotFadeDropShadows")) != 0;
    int32 max_shadows = bPcShadows ? SHADOW_PAIRS_MAX : 15;
    if (!bPcShadows && !m_bForceUpdateAllPositions) {
        max_shadows = 8;
    }
    for (int iLight = 0; iLight < lNumSets; iLight++) {
        SetHeader *pSetHeader = tShadowListCompiled.GetSetHeader();
        const ZBaseGeom *pLight = pSetHeader->pLight;
        const SPrimLight *pLightPrim = bPcShadows ? static_cast<const SPrimLight *>(ResolvePrim(pLight->GetPrimHandle())) : 0;
        float fColorWeight = 1.0f;
        if (bPcShadows && pLightPrim) {
            const uint32 lColor = pLightPrim->lStaticShadowColor;
            const float fR = 1.0f - static_cast<float>((lColor >> 16) & 0xff) / 255.0f;
            const float fG = 1.0f - static_cast<float>((lColor >> 8) & 0xff) / 255.0f;
            const float fB = 1.0f - static_cast<float>(lColor & 0xff) / 255.0f;
            fColorWeight = (fR + fG + fB) * (1.0f / 3.0f);
        }
        for (int iCaster = 0; iCaster < pSetHeader->lNumCasters; iCaster++) {
            CasterHeader *pCasterHeader = tShadowListCompiled.GetCasterHeader();
            const ZBaseGeom **ppReceivers = tShadowListCompiled.GetReceiverBase(pCasterHeader->lNumReceivers);
            m_lNrShadowCasters++;
            m_lNrShadowRecievers += pCasterHeader->lNumReceivers;
            const ZBaseGeom *pCaster = pCasterHeader->pCaster;
            if (reinterpret_cast<uintptr>(pCaster) == UNINITIALIZED_MEMORY_FILL) {
                ZDebugBreak();
            }
            const float fDist = static_cast<ZLNKOBJ *>(pCaster->m_pExtraGeom)->GetBoneModifier()->GetDistanceFromCamera();
            float fCalculatedDistIntensity;
            if (bPcShadows) {
                // PC shadow-buffer pass (PC 0x4b465b): 2000-unit cutoff, 1700..2000 fade,
                // weighted by (1 - d * 0.0005 * 0.3) and mean(1 - staticShadowColor).
                fCalculatedDistIntensity = (2000.0f - fDist) * 0.21333334f;
                if (fCalculatedDistIntensity <= 0.0f) {
                    continue;
                }
                fCalculatedDistIntensity = ZMin(fCalculatedDistIntensity, 64.0f) * (1.0f - fDist * 0.0005f * 0.3f);
            } else {
                fCalculatedDistIntensity = (1000.0f - fDist) * 0.21333333f;
                if (fCalculatedDistIntensity <= 0.0f) {
                    continue;
                }
                fCalculatedDistIntensity = ZMin(fCalculatedDistIntensity, 64.0f);
            }
            float fShadowInts = (pLightPrim ? PcShadowIntensity(pLight, pCaster, bDotFade) : CalculateShadowIntensity(pLight, pCaster)) * fCalculatedDistIntensity;
            // The PC ranks a pair by its strength times the colour's weight, and
            // draws it by the strength alone (its records' +0x10 and +0x14).
            const float fStrength = fShadowInts;
            bool playerPair = false;
            if (bPcShadows) {
                fShadowInts *= fColorWeight;
                if (!(fShadowInts > 0.0f))
                    continue;
                playerPair = IsGeomType<ZPlayer>(pCaster);
            }
            int j = s_lNrPairs - 1;
            while (j >= 0 && ((playerPair && !s_aPairs[j].playerPair) || (playerPair == s_aPairs[j].playerPair && s_aPairs[j].fIntensity < fShadowInts))) {
                j--;
            }
            j++;
            if (j == max_shadows)
                continue;
            if (s_lNrPairs < max_shadows)
                ++s_lNrPairs;
            for (int32 k = s_lNrPairs - 1; k > j; --k)
                s_aPairs[k] = s_aPairs[k - 1];
            s_aPairs[j] = { pCaster, pLight, ppReceivers, pCasterHeader->lNumReceivers, fShadowInts, fStrength, playerPair };
        }
    }
    if (!CharacterLampsWanted(pList))
        return;
    s_bReceivers = true;
    s_lReceiversFrame++;
    for (int32 k = 0; k != s_lNrPairs; k++) {
        for (int32 i = 0; i != s_aPairs[k].lNumReceivers; i++) {
            SReceiver *pSlot = ReceiverSlot(s_aPairs[k].ppReceivers[i]);
            if (pSlot->lFrame != s_lReceiversFrame) {
                pSlot->pGeom = s_aPairs[k].ppReceivers[i];
                pSlot->lPairs = 0;
                pSlot->lFrame = s_lReceiversFrame;
            }
            pSlot->lPairs |= 1u << k;
        }
    }
    for (int32 k = 0; k != s_lNrPairs; k++) {
        const ZBaseGeom *pCaster = s_aPairs[k].pCaster;
        if (!pCaster->m_lDrawId || MasterInPairs(s_aPairs[k].pLight) ||
            static_cast<ZLNKOBJ *>(pCaster->m_pExtraGeom)->GetBoneModifier()->GetDistanceFromCamera() > LAMP_DISTANCE)
            continue;
        CharacterLampsAdd(s_aPairs[k].pLight, pCaster, static_cast<ZGeomDrawEntry *>(GetDrawEntry(pCaster->m_lDrawId)));
    }
}

uint32 ZOldDrawSDL::ReceivedPairs(const ZBaseGeom *pGeom) const
{
    if (!s_bReceivers)
        return 0;
    const SReceiver *pSlot = ReceiverSlot(pGeom);
    return pSlot->lFrame == s_lReceiversFrame ? pSlot->lPairs : 0;
}

// Port copy of 0x00277924: ZOldDrawBase::HandleShadows (1096 bytes) (src/engine/drawing/old/zolddrawbase.cpp).
void ZOldDrawBase::HandleShadows()
{
    if (!g_pSysInterface->m_lShadowDetail) {
        return;
    }
    static_cast<ZOldDrawSDL *>(this)->ChooseShadowPairs();
    BeginShadows();
    const bool bPcShadows = PcLightingActive();
    for (int k = s_lNrPairs - 1; k >= 0; k--) {
        m_lNrShadowCastersDrawn++;
        m_lNrShadowRecieversDrawn += s_aPairs[k].lNumReceivers;
        // PC draw command 7 packs the pair's strength into its alpha,
        // min(4.24 x strength, 255) (PC 0x4b564d). 47's pairs always rank first,
        // but are drawn at their own strength like everyone's.
        const float fAlpha = bPcShadows ? ZMin(s_aPairs[k].fStrength * (4.24f / 255.0f), 1.0f) : 1.0f;
        static_cast<ZOldDrawSDL *>(this)->QueueShadow(s_aPairs[k].pLight, s_aPairs[k].pCaster, fAlpha, s_bReceivers ? 1u << k : 0);
    }
    EndShadows();
}
