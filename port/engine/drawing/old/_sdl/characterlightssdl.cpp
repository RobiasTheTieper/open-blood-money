#include "engine/drawing/old/_sdl/characterlightssdl.h"
#include "engine/drawing/old/_sdl/lightssdl.h"
#include "engine/drawing/old/_sdl/rendermathsdl.h"
#include "engine/drawing/old/zolddrawbase.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/listuser.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zmath.h"
#include <SDL3/SDL_stdinc.h>

// SLightInfo's colours: 128 is the PC's 0.5, which its shaders double.
static const float COLOR_UNIT = 128.0f / 255.0f;
// The alpha the bone draws give their vertices, as CalcBoneLightSources sets it.
static const float LIGHTS_ALPHA = 64.0f;
static const float INTENSITY_MIN = 0.0001220703125f;
// PC 0x491150: a character in the darkest static shadow keeps this share.
static const float SHADOW_SHARE_MIN = 0.15f;

enum {
    MUL_COLOR_NONE = 0xff,
    LIGHTS_SKIP = BASEGEOM_NoDraw | BASEGEOM_Inactive
};

namespace {

// The PC's list of directional lights: a fourth is merged into the others as
// soon as it comes in.
struct SLightSum {
    float vDirection[BONE_DIRECT_LIGHT_COUNT + 1][3];
    float vColor[BONE_DIRECT_LIGHT_COUNT + 1][3];
    float fWeight[BONE_DIRECT_LIGHT_COUNT + 1];
    uint32 lCount;
};

struct SCharacterLamp {
    const ZBaseGeom *pLight;
    const ZBaseGeom *pCaster;
    ZGeomDrawEntry *pEntry;
};

struct SCharacterRest {
    const ZGeomDrawEntry *pEntry;
    SLightInfo Lights;
    float fTotal;
};

} // namespace

static SCharacterLamp s_aLamps[CHARACTER_LAMPS_MAX];
static uint32 s_lNrLamps;
static SCharacterRest s_aRest[CHARACTER_LAMPS_MAX];
static uint32 s_lNrRest;

// PC 0x4af190: past three, the weakest light joins the one whose direction is
// nearest its own.
static void AddLight(SLightSum *pSum, const float *vDirection, const float *vColor)
{
    const uint32 lNew = pSum->lCount++;
    for (uint32 c = 0; c != 3; c++) {
        pSum->vDirection[lNew][c] = vDirection[c];
        pSum->vColor[lNew][c] = vColor[c];
    }
    pSum->fWeight[lNew] = vColor[0] + vColor[1] + vColor[2];
    if (pSum->lCount <= BONE_DIRECT_LIGHT_COUNT)
        return;
    uint32 lWeakest = 0;
    for (uint32 k = 1; k != pSum->lCount; k++) {
        if (pSum->fWeight[k] < pSum->fWeight[lWeakest])
            lWeakest = k;
    }
    uint32 lNearest = 0;
    float fNearest = 0.0f;
    for (uint32 k = 0; k != pSum->lCount; k++) {
        if (k == lWeakest)
            continue;
        const float fDot = RenderDot3(pSum->vDirection[k], pSum->vDirection[lWeakest]);
        if (fDot > fNearest) {
            fNearest = fDot;
            lNearest = k;
        }
    }
    for (uint32 c = 0; c != 3; c++) {
        pSum->vColor[lNearest][c] += pSum->vColor[lWeakest][c];
        pSum->vDirection[lNearest][c] =
            pSum->vDirection[lWeakest][c] * pSum->fWeight[lWeakest] + pSum->vDirection[lNearest][c] * pSum->fWeight[lNearest];
    }
    RenderNormalize3(pSum->vDirection[lNearest]);
    pSum->fWeight[lNearest] += pSum->fWeight[lWeakest];
    pSum->lCount = BONE_DIRECT_LIGHT_COUNT;
    if (lWeakest == BONE_DIRECT_LIGHT_COUNT)
        return;
    v3copy(pSum->vDirection[lWeakest], pSum->vDirection[BONE_DIRECT_LIGHT_COUNT]);
    v3copy(pSum->vColor[lWeakest], pSum->vColor[BONE_DIRECT_LIGHT_COUNT]);
    pSum->fWeight[lWeakest] = pSum->fWeight[BONE_DIRECT_LIGHT_COUNT];
}

float CharacterLightShare(ZGeomDrawEntry *pEntry, const SPrimLight *pLight)
{
    if ((pLight->lLightControl & PRIMLIGHT_IGNORE_SHADOW_MULT) || pEntry->m_MulColor == MUL_COLOR_NONE)
        return 1.0f;
    return SDL_min(pEntry->GetStaticShadowMultiplier() * (1.0f - SHADOW_SHARE_MIN) + SHADOW_SHARE_MIN, 1.0f);
}

static void LightColor(float *pOut, uint32 lColor, float fScale)
{
    for (uint32 c = 0; c != 3; c++)
        pOut[c] = static_cast<float>((lColor >> (16 - c * 8)) & 0xff) * COLOR_UNIT * fScale;
}

// A light's strength at the character's middle, 0 to 1, and the unit vector
// from there to the light.
static float LightReach(const SPrimLight *pPrim, const ZMatrix *pLightToRoot, const float *vMiddle, float *vToLight)
{
    vsub(vToLight, pLightToRoot->p0, vMiddle);
    const float fDistance = SDL_sqrtf(RenderDot3(vToLight, vToLight));
    if (!(fDistance > 0.0f))
        return 0.0f;
    for (uint32 c = 0; c != 3; c++)
        vToLight[c] /= fDistance;
    if (pPrim->lLightType == LIGHTTYPE_SPOT) {
        const SPrimLightOmni *pRound = static_cast<const SPrimLightOmni *>(pPrim);
        if (!(fDistance < pRound->fFarRange))
            return 0.0f;
        return fDistance > pRound->fNearRange ? (pRound->fFarRange - fDistance) * pRound->fInverseFarMinusNear : 1.0f;
    }
    if (pPrim->lLightType != LIGHTTYPE_OMNI && pPrim->lLightType != LIGHTTYPE_SPOTSQUARE)
        return 0.0f;
    const SPrimLightSpot *pCone = static_cast<const SPrimLightSpot *>(pPrim);
    const float fRange = SDL_clamp((pCone->fFarRange - fDistance) * pCone->fInverseFarMinusNear, 0.0f, 1.0f);
    const float fCos = -RenderDot3(vToLight, pLightToRoot->m0[0]);
    return fRange * SDL_clamp((fCos - pCone->fCosFallOff) / (pCone->fCosHotSpot - pCone->fCosFallOff), 0.0f, 1.0f);
}

void CharacterLightsCompute(ZOldDrawBase *pDraw, ZGeomDrawEntry *pEntry, bool bWithoutLamps, SLightInfo *pOut, float *pfTotal)
{
    ZBaseGeom *pBaseGeom = pEntry->m_pBaseGeom;
    SLightSum Sum;
    SDL_zero(Sum);
    float vAmbient[3] = { 0.0f, 0.0f, 0.0f };
    float fTotal = 0.0f;
    auto Leave = [&](const ZBaseGeom *pLight) {
        return bWithoutLamps && (pLight->m_lControl & BASEGEOM_CastShadow) && CharacterLampListed(pLight, pBaseGeom);
    };
    ZBaseGeom *pEnvironment = pDraw->CalcBoneEnvironment(pBaseGeom);
    const SPrimLightEnvironment *pSky = pEnvironment && static_cast<int32>(pEnvironment->GetPrimHandle()) > 0
        ? static_cast<const SPrimLightEnvironment *>(ResolvePrim(pEnvironment->GetPrimHandle()))
        : 0;
    if (pSky) {
        ZMatrix LightToRoot;
        pEnvironment->GetRootTM(LightToRoot.m0[0], LightToRoot.p0);
        float vDirection[3];
        vneg(vDirection, LightToRoot.m0[0]);
        float vColor[3];
        LightColor(vColor, pSky->lDiffuseColor, pSky->fMultiplier * CharacterLightShare(pEntry, pSky));
        LightColor(vAmbient, pSky->lDiffuseColorBack, pSky->fMultiplier);
        for (uint32 c = 0; c != 3; c++)
            fTotal += vColor[c] + vAmbient[c];
        if (!Leave(pEnvironment))
            AddLight(&Sum, vDirection, vColor);
    }
    uint32 lNrLights = 0;
    ZBaseGeom **ppLights = 0;
    if (CListUser *pListUser = g_pEngineData->GetListUser())
        ppLights = reinterpret_cast<ZBaseGeom **>(pListUser->UnfoldList(&lNrLights, pBaseGeom->m_uListID));
    float vMiddle[3];
    vmmul(vMiddle, pBaseGeom->Cen(), pEntry->m_RootMatrix.m0[0]);
    vadd(vMiddle, pEntry->m_RootMatrix.p0);
    for (uint32 i = 0; i != lNrLights; i++) {
        ZBaseGeom *pLight = ppLights[i];
        if ((pLight->m_lControl & LIGHTS_SKIP) || !pLight->m_lDrawId || LightsMasterListed(pLight, ppLights, lNrLights))
            continue;
        const SPrimLight *pPrim = static_cast<const SPrimLight *>(ResolvePrim(pLight->GetPrimHandle()));
        if (!pPrim)
            continue;
        float vToLight[3];
        const ZMatrix *pLightToRoot = &static_cast<ZLightDrawEntry *>(pDraw->GetDrawEntry(pLight->m_lDrawId))->m_RootMatrix;
        const float fIntensity = LightReach(pPrim, pLightToRoot, vMiddle, vToLight) * pPrim->fMultiplier * CharacterLightShare(pEntry, pPrim);
        if (!(fIntensity > INTENSITY_MIN))
            continue;
        float vColor[3];
        LightColor(vColor, pPrim->lDiffuseColor, fIntensity);
        fTotal += vColor[0] + vColor[1] + vColor[2];
        if (!Leave(pLight))
            AddLight(&Sum, vToLight, vColor);
    }
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        SBoneDirectionalLight *pLight = &pOut->aLights[k];
        if (k < Sum.lCount) {
            v3copy(pLight->vDirection, Sum.vDirection[k]);
        } else {
            vreset(pLight->vDirection);
            pLight->vDirection[1] = 1.0f;
        }
        v3copy(pLight->vColor, Sum.vColor[k]);
    }
    pOut->aLights[0].lUpdateMarker = 0;
    v3copy(pOut->vAmbient, vAmbient);
    pOut->vAmbient[3] = LIGHTS_ALPHA;
    if (pfTotal)
        *pfTotal = fTotal;
}

void CharacterLampsBegin()
{
    s_lNrLamps = 0;
    s_lNrRest = 0;
}

void CharacterLampsAdd(const ZBaseGeom *pLight, const ZBaseGeom *pCaster, ZGeomDrawEntry *pEntry)
{
    if (s_lNrLamps == CHARACTER_LAMPS_MAX || CharacterLampListed(pLight, pCaster))
        return;
    SCharacterLamp *pLamp = &s_aLamps[s_lNrLamps++];
    pLamp->pLight = pLight;
    pLamp->pCaster = pCaster;
    pLamp->pEntry = pEntry;
}

bool CharacterLampListed(const ZBaseGeom *pLight, const ZBaseGeom *pCaster)
{
    for (uint32 i = 0; i != s_lNrLamps; i++) {
        if (s_aLamps[i].pLight == pLight && s_aLamps[i].pCaster == pCaster)
            return true;
    }
    return false;
}

bool CharacterHasLamps(const ZGeomDrawEntry *pEntry)
{
    for (uint32 i = 0; i != s_lNrLamps; i++) {
        if (s_aLamps[i].pEntry == pEntry)
            return true;
    }
    return false;
}

bool CharacterLamp(uint32 lLamp, const ZBaseGeom **ppLight, const ZBaseGeom **ppCaster, ZGeomDrawEntry **ppEntry)
{
    if (lLamp >= s_lNrLamps)
        return false;
    *ppLight = s_aLamps[lLamp].pLight;
    *ppCaster = s_aLamps[lLamp].pCaster;
    *ppEntry = s_aLamps[lLamp].pEntry;
    return true;
}

float CharacterLightsTotal(const SLightInfo *pLights)
{
    float fTotal = 0.0f;
    for (uint32 c = 0; c != 3; c++) {
        fTotal += pLights->vAmbient[c];
        for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++)
            fTotal += pLights->aLights[k].vColor[c];
    }
    return fTotal;
}

const SLightInfo *CharacterLights(ZOldDrawBase *pDraw, ZGeomDrawEntry *pEntry, bool bLamps, float *pfTotal)
{
    if (!bLamps || !CharacterHasLamps(pEntry)) {
        // Merging lights keeps their sum.
        *pfTotal = CharacterLightsTotal(pEntry->DirectLights());
        return pEntry->DirectLights();
    }
    SCharacterRest *pRest = 0;
    for (uint32 i = 0; i != s_lNrRest; i++) {
        if (s_aRest[i].pEntry == pEntry)
            pRest = &s_aRest[i];
    }
    if (!pRest) {
        pRest = &s_aRest[s_lNrRest++];
        pRest->pEntry = pEntry;
        CharacterLightsCompute(pDraw, pEntry, true, &pRest->Lights, &pRest->fTotal);
    }
    *pfTotal = pRest->fTotal;
    return &pRest->Lights;
}
