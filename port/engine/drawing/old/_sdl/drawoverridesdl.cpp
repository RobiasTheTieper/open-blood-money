// Port versions of ZOldDrawBase functions (docs/development/port/overrides.md).

#include "engine/drawing/old/zolddrawbase.h"
#include "engine/drawing/shadowlist.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/listuser.h"
#include "engine/geomsextend/zlnkobj.h"
#include "engine/system/debugbreak.h"
#include "engine/system/minmax.h"
#include "engine/system/scratchpad.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/drawing/_sdl/pclightingsdl.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "openblood/crt.h"

extern ZSysInterface *g_pSysInterface;

namespace {

enum {
    SHADOW_LIST_BUFFER_SIZE = 0x1000,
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

} // namespace

// Port copy of 0x00277924: ZOldDrawBase::HandleShadows (1096 bytes) (src/engine/drawing/old/zolddrawbase.cpp).
void ZOldDrawBase::HandleShadows()
{
    if (!g_pSysInterface->m_lShadowDetail) {
        return;
    }
    CListUser *pListUser = g_pEngineData->m_pListUser;
    if (!pListUser) {
        return;
    }
    ZShadowListBuild tShadowList(this);
    tShadowList.Init(reinterpret_cast<void *>(g_Scratchpad), SHADOW_LIST_BUFFER_SIZE);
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
    BeginShadows();
    ZShadowListUser tShadowListCompiled;
    tShadowListCompiled.Init(reinterpret_cast<void *>(g_Scratchpad));
    int lNumSets = tShadowListCompiled.GetNumSets();
    struct tmp_shadow {
        tmp_shadow() {}
        tmp_shadow(const ZBaseGeom *pCaster, const ZBaseGeom *pLight, const ZBaseGeom **pBaseReceivers, const int32 lNumRec, const float fIntensity)
            : pCaster(pCaster), pLight(pLight), pBaseReceivers(pBaseReceivers), lNumReceivers(lNumRec), fIntensity(fIntensity) {}

        const ZBaseGeom *pCaster;
        const ZBaseGeom *pLight;
        const ZBaseGeom **pBaseReceivers;
        int32 lNumReceivers;
        float fIntensity;
    };
    int32 num_shadows = 0;
    const bool bPcShadows = PcLightingActive();
    int32 max_shadows = bPcShadows ? 16 : 15;
    tmp_shadow pArray[16];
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
            const ZBaseGeom **pBaseReceivers = tShadowListCompiled.GetReceiverBase(pCasterHeader->lNumReceivers);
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
            float fShadowInts = CalculateShadowIntensity(pLight, pCaster) * fCalculatedDistIntensity;
            if (bPcShadows) {
                fShadowInts *= fColorWeight;
                const char *pszName = pCaster->Name();
                if (pszName && strcasecmp(pszName, "Hitman") == 0) {
                    fShadowInts = 64.0f;
                } else if (fShadowInts <= 0.0f) {
                    continue;
                }
            }
            int j = num_shadows - 1;
            while (j >= 0 && pArray[j].fIntensity < fShadowInts) {
                j--;
            }
            j++;
            if (j == num_shadows) {
                if (num_shadows < max_shadows) {
                    pArray[num_shadows++] = tmp_shadow(pCaster, pLight, pBaseReceivers, pCasterHeader->lNumReceivers, fShadowInts);
                }
            } else {
                if (num_shadows >= max_shadows - 1) {
                    num_shadows = max_shadows - 1;
                }
                for (int32 k = num_shadows; k > j; k--) {
                    pArray[k] = pArray[k - 1];
                }
                pArray[j] = tmp_shadow(pCaster, pLight, pBaseReceivers, pCasterHeader->lNumReceivers, fShadowInts);
                num_shadows++;
            }
        }
    }
    for (int k = num_shadows - 1; k >= 0; k--) {
        m_lNrShadowCastersDrawn++;
        m_lNrShadowRecieversDrawn += pArray[k].lNumReceivers;
        DrawShadow(pArray[k].pLight, pArray[k].pCaster, pArray[k].pBaseReceivers, pArray[k].lNumReceivers);
    }
    EndShadows();
}
