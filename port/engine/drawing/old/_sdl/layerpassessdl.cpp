#include "engine/drawing/old/_sdl/layerpassessdl.h"
#include "engine/drawing/old/_sdl/characterlightssdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/old/_sdl/rendermathsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/drawing/old/ztexturebase.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/system/_sdl/pcdata/pcmaterialfx.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zmath.h"

enum {
    LAYER_MAX_MESHES = 2048,
    LAYER_MAX_ADDED = 4096,
    // The fragment sampler slots a lamp takes over, less one (pcmaterial.hlsl).
    LAMP_SLOT_PROJECTOR = 3,
    LAMP_SLOT_ATLAS = 4
};

// pcmaterial.hlsl's projectors (LampColor.w).
enum ELampProjector {
    LAMP_WHITE = 0,
    LAMP_CONE = 1,
    LAMP_SQUARE = 2,
    LAMP_TEXTURE = 3
};

// PC 0x491150: an environment light shines from this far behind the caster.
static const float DIRECTIONAL_DISTANCE = 5000.0f;
// The PC's two projector pictures: bright within the first share of the cone,
// for a hot spot below half of it, or the second.
static const float HOTSPOT_NARROW = 0.25f;
static const float HOTSPOT_WIDE = 0.75f;
// GetShadowMapPS's taps are three times as far apart as its table.
static const float LAMP_TAP_SCALE = 3.0f;
// The bone draw's vertex alpha, which a copy of the normals does not hold.
static const float BONE_ALPHA = 64.0f / 255.0f;

namespace {

struct SAddedCall {
    ELayerAdded eGroup;
    uint32 lCall;
    const void *pCamera;
};

// A lamp's terms, in root space.
struct SLampTerms {
    float vPosition[3];
    float vColor[3];
    // 1 + n^2 k and the square root of k, k = 1 / (f^2 - n^2), for the range
    // n to f.
    float fRange;
    float fRangeScale;
    ELampProjector lProjector;
    float fHotSpot;
    // Column vectors: the cone's u and v over the third's depth.
    float Project[3][4];
    SDL_GPUTexture *pProjector;
};

} // namespace

static SLayerMeshSDL s_aMeshes[LAYER_MAX_MESHES];
static uint32 s_lNrMeshes;
static SAddedCall s_aAdded[LAYER_MAX_ADDED];
static uint32 s_lNrAdded;
static const SDrawListSDL *s_pList;
static uint32 s_lGeneration;

static void NewFrame(const SDrawListSDL *pList)
{
    if (pList == s_pList && pList->lGeneration == s_lGeneration)
        return;
    s_pList = pList;
    s_lGeneration = pList->lGeneration;
    s_lNrMeshes = 0;
    s_lNrAdded = 0;
}

bool LayerIsCloth(const SPcMaterialExtension *pExt)
{
    return pExt && (pExt->lFlags & PCMATFX_RIM_LIGHT) && !(pExt->lFlags & PCMATFX_SUB_SURFACE);
}

bool LayerTakesLamps(const SDrawStateSDL &State)
{
    return (State.lColorMask & DRAW_COLOR_MASK_RGB) && !DrawStateOnlyDarkens(&State);
}

void LayerRecordCharacter(SDrawListSDL *pList, const SLayerMeshSDL &Mesh)
{
    NewFrame(pList);
    if (s_lNrMeshes == LAYER_MAX_MESHES || !LayerTakesLamps(pList->pCalls[Mesh.lCall].State))
        return;
    s_aMeshes[s_lNrMeshes++] = Mesh;
}

bool LayerAddedRoom(SDrawListSDL *pList, uint32 lCalls)
{
    NewFrame(pList);
    return s_lNrAdded + lCalls <= LAYER_MAX_ADDED;
}

void LayerRecordAdded(SDrawListSDL *pList, uint32 lFirstCall, const void *pCamera, ELayerAdded eGroup)
{
    NewFrame(pList);
    for (uint32 i = lFirstCall; i < pList->lNrCalls && s_lNrAdded != LAYER_MAX_ADDED; i++) {
        s_aAdded[s_lNrAdded].lCall = i;
        s_aAdded[s_lNrAdded].eGroup = eGroup;
        s_aAdded[s_lNrAdded++].pCamera = pCamera;
    }
}

// What the program adds, over the surface that is there.
static void AddingState(SDrawStateSDL *pState, uint8 lShader)
{
    pState->lShader = lShader;
    pState->bBlend = 1;
    pState->lBlendA = GS_BLEND_SOURCE;
    pState->lBlendB = GS_BLEND_DEST;
    pState->lBlendC = GS_BLEND_SOURCE_ALPHA;
    pState->lBlendD = GS_BLEND_DEST;
    // The programs' alpha is 0.
    pState->lBlendFactors = DRAW_BLEND_PREMULTIPLIED;
    pState->lDepthTest = DRAW_DEPTH_GEQUAL;
    pState->bDepthWrite = 0;
    pState->lColorMask = DRAW_COLOR_MASK_RGB;
    pState->lAlphaFail = DRAW_ALPHA_FAIL_NONE;
}

void LayerDrawAdded(SDrawListSDL *pList, const void *pCamera, ELayerAdded eGroup)
{
    static const uint8 s_lSkin = ShaderIndexSDL("pcskinadded");
    static const uint8 s_lMaterial = ShaderIndexSDL("pcmaterialadded");
    NewFrame(pList);
    uint32 lLeft = 0;
    for (uint32 i = 0; i != s_lNrAdded; i++) {
        if (s_aAdded[i].pCamera != pCamera || s_aAdded[i].eGroup != eGroup) {
            s_aAdded[lLeft++] = s_aAdded[i];
            continue;
        }
        if (SDrawCallSDL *pCall = DrawListCopyCall(pList, s_aAdded[i].lCall))
            AddingState(&pCall->State, pCall->State.lVertexFormat == DRAW_VERTEX_PC_MATERIAL ? s_lMaterial : s_lSkin);
    }
    s_lNrAdded = lLeft;
}

static void SetRow(float *pRow, float x, float y, float z, float w)
{
    pRow[0] = x;
    pRow[1] = y;
    pRow[2] = z;
    pRow[3] = w;
}

// A light's axis over a scale, as a row that gives a root point's place on it.
static void AxisRow(float *pRow, const float *pAxis, const float *pOrigin, float fScale)
{
    for (uint32 c = 0; c != 3; c++)
        pRow[c] = pAxis[c] * fScale;
    pRow[3] = -RenderDot3(pAxis, pOrigin) * fScale;
}

static bool LampTerms(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, ZGeomDrawEntry *pEntry, SLampTerms *pTerms)
{
    const SPrimLight *pPrim = static_cast<const SPrimLight *>(ResolvePrim(pLight->GetPrimHandle()));
    if (!pPrim || !(pPrim->fMultiplier > 0.0f))
        return false;
    SDL_zerop(pTerms);
    float mLight[9];
    pLight->GetRootTM(mLight, pTerms->vPosition);
    const float fShare = pPrim->fMultiplier * CharacterLightShare(pEntry, pPrim);
    for (uint32 c = 0; c != 3; c++)
        pTerms->vColor[c] = static_cast<float>((pPrim->lDiffuseColor >> (16 - c * 8)) & 0xff) / 255.0f * fShare;
    const uint32 lType = pPrim->lLightType;
    if (lType != LIGHTTYPE_OMNI && lType != LIGHTTYPE_SPOT && lType != LIGHTTYPE_SPOTSQUARE) {
        float m0[9];
        float vCentre[3];
        pCaster->GetRootTM(m0, vCentre);
        const float *pCen = pCaster->Cen();
        for (uint32 c = 0; c != 3; c++) {
            vCentre[c] += pCen[0] * m0[6 + c] + pCen[1] * m0[3 + c] + pCen[2] * m0[c];
            pTerms->vPosition[c] = vCentre[c] - DIRECTIONAL_DISTANCE * mLight[c];
        }
        pTerms->fRange = 1.0f;
        return true;
    }
    const SPrimLightOmni *pRanged = static_cast<const SPrimLightOmni *>(pPrim);
    const float fNear2 = pRanged->fNearRange * pRanged->fNearRange;
    const float fSpan = SDL_max(pRanged->fFarRange * pRanged->fFarRange - fNear2, 1.0f);
    pTerms->fRange = 1.0f + fNear2 / fSpan;
    pTerms->fRangeScale = 1.0f / SDL_sqrtf(fSpan);
    if (lType == LIGHTTYPE_SPOT)
        return true;
    const SPrimLightSpot *pCone = static_cast<const SPrimLightSpot *>(pPrim);
    const float fAspect = lType == LIGHTTYPE_SPOTSQUARE ? SDL_sqrtf(static_cast<const SPrimLightSpotSquare *>(pPrim)->fAspect) : 1.0f;
    const float fTan = SDL_tanf(pCone->fFallOff);
    if (!(fTan > 0.0f) || !(fAspect > 0.0f))
        return true;
    AxisRow(pTerms->Project[0], mLight + 6, pTerms->vPosition, 1.0f / (fTan * fAspect));
    AxisRow(pTerms->Project[1], mLight + 3, pTerms->vPosition, fAspect / fTan);
    AxisRow(pTerms->Project[2], mLight, pTerms->vPosition, 1.0f);
    pTerms->lProjector = lType == LIGHTTYPE_SPOTSQUARE ? LAMP_SQUARE : LAMP_CONE;
    pTerms->fHotSpot = pCone->fHotSpot / pCone->fFallOff < 0.5f ? HOTSPOT_NARROW : HOTSPOT_WIDE;
    bool bLinear = true;
    ZTextureBase *pTexture = pPrim->lProjectorMap && g_pRenderDll ? g_pRenderDll->GetTexture(pPrim->lProjectorMap) : 0;
    pTerms->pProjector = pTexture ? TextureForDraw(pList, pTexture, &bLinear) : 0;
    if (pTerms->pProjector)
        pTerms->lProjector = LAMP_TEXTURE;
    return true;
}

// A row for root points as one for a mesh's object-space points.
static void RowToObject(float *pOut, const float *pRow, const float *pObjectToRoot)
{
    for (uint32 r = 0; r != 4; r++) {
        pOut[r] = pRow[0] * pObjectToRoot[r * 4] + pRow[1] * pObjectToRoot[r * 4 + 1] + pRow[2] * pObjectToRoot[r * 4 + 2];
        if (r == 3)
            pOut[r] += pRow[3];
    }
}

// A root point in object space; the object's rotation is orthonormal.
static void PointToObject(float *pOut, const float *pPoint, const float *pObjectToRoot)
{
    float vDelta[3];
    for (uint32 c = 0; c != 3; c++)
        vDelta[c] = pPoint[c] - pObjectToRoot[12 + c];
    for (uint32 r = 0; r != 3; r++)
        pOut[r] = RenderDot3(vDelta, pObjectToRoot + r * 4);
}

static void DrawLampMesh(SDrawListSDL *pList, const SLayerMeshSDL &Mesh, const SLampTerms &Terms, const SLampTileSDL *pTile)
{
    static const uint8 s_lSkin = ShaderIndexSDL("pcskinlamp");
    static const uint8 s_lMaterial = ShaderIndexSDL("pcmateriallamp");
    const SDrawCallSDL *pSource = &pList->pCalls[Mesh.lCall];
    const bool bMaterial = pSource->State.lVertexFormat == DRAW_VERTEX_PC_MATERIAL;
    SDrawUniformsSDL Vertex = pList->pUniforms[pSource->lUniforms];
    SFragmentUniformsSDL Fragment = pList->pFragmentUniforms[pSource->lUniforms];
    float (*pM)[4] = Fragment.Material;
    if (!bMaterial) {
        float vEye[3];
        SDL_memcpy(Vertex.Material[PCMAT_V_OBJECT_TO_ROOT], Mesh.ObjectToRoot, sizeof(Mesh.ObjectToRoot));
        SetRow(Vertex.Material[PCMAT_V_EYE_ROOT], Mesh.vEyeRoot[0], Mesh.vEyeRoot[1], Mesh.vEyeRoot[2], 1.0f);
        PointToObject(vEye, Mesh.vEyeRoot, Mesh.ObjectToRoot);
        SetRow(Vertex.Material[PCMAT_V_EYE_OBJECT], vEye[0], vEye[1], vEye[2], 1.0f);
        if (!Mesh.bTerms) {
            SDL_zeroa(Fragment.Material);
            SetRow(pM[PCMAT_U_BUMP_SCALE], 1.0f, 1.0f, 0.0f, 0.0f);
        }
        SetRow(pM[PCMAT_U_SKIN], 0.0f, Mesh.vDiffuse[0], Mesh.vDiffuse[1], Mesh.vDiffuse[2]);
        pM[PCMAT_U_TERMS][3] = Mesh.fSkinTerms;
    }
    auto Row = [&](float *pOut, const float *pRow) {
        if (bMaterial)
            SDL_memcpy(pOut, pRow, 4 * sizeof(float));
        else
            RowToObject(pOut, pRow, Mesh.ObjectToRoot);
    };
    float vPosition[3];
    if (bMaterial)
        SDL_memcpy(vPosition, Terms.vPosition, sizeof(vPosition));
    else
        PointToObject(vPosition, Terms.vPosition, Mesh.ObjectToRoot);
    // The rows' names in the shader are at pcmaterial.hlsl's Lamp* defines.
    for (uint32 k = 0; k != 3; k++) {
        if (pTile)
            Row(Fragment.BoneDirection[k], pTile->RootToTile[k]);
        else
            SetRow(Fragment.BoneDirection[k], 0.0f, 0.0f, 0.0f, 0.0f);
    }
    SetRow(Fragment.BoneColor[0], vPosition[0], vPosition[1], vPosition[2], pTile ? pTile->fCasterDepth : 0.0f);
    SetRow(Fragment.BoneColor[1], Terms.vColor[0], Terms.vColor[1], Terms.vColor[2], static_cast<float>(Terms.lProjector));
    SetRow(Fragment.BoneColor[2], Terms.fRange, Terms.fRangeScale, Terms.fHotSpot, pTile ? 1.0f : 0.0f);
    SetRow(Fragment.BoneAmbient, 0.0f, 0.0f, 0.0f, 0.0f);
    SetRow(pM[PCMAT_U_REFLECTION], 0.0f, 0.0f, 0.0f, 0.0f);
    if (pTile) {
        SDL_memcpy(Fragment.BoneAmbient, pTile->vTile, sizeof(pTile->vTile));
        SetRow(pM[PCMAT_U_REFLECTION], pTile->vPcTile[0] * LAMP_TAP_SCALE, pTile->vPcTile[1] * LAMP_TAP_SCALE, 0.0f, 0.0f);
    }
    Row(pM[PCMAT_U_ILLUMINATION], Terms.Project[0]);
    Row(pM[PCMAT_U_REFRACTION], Terms.Project[1]);
    Row(pM[PCMAT_U_FRESNEL], Terms.Project[2]);
    SetRow(pM[PCMAT_U_MIRROR], Mesh.vEyeRoot[0], Mesh.vEyeRoot[1], Mesh.vEyeRoot[2], Mesh.bNormalCopy ? BONE_ALPHA : 0.0f);
    SetRow(pM[PCMAT_U_ANISO], Mesh.bCloth ? 1.0f : 0.0f, pSource->State.bBlend ? 1.0f : 0.0f, 0.0f, 0.0f);
    const uint32 lUniforms = DrawListAddUniforms(pList, &Vertex, &Fragment);
    SDrawCallSDL *pCall = DrawListCopyCall(pList, Mesh.lCall);
    if (!pCall)
        return;
    AddingState(&pCall->State, bMaterial ? s_lMaterial : s_lSkin);
    pCall->lUniforms = lUniforms;
    if (Mesh.bNormalCopy)
        pCall->lFirstVertex = Mesh.lNormals;
    if (!Mesh.bTerms) {
        for (uint32 i = 0; i != DRAW_MAX_EXTRA_TEXTURES; i++) {
            pCall->apExtraTextures[i] = pList->pWhiteTexture;
            pCall->aExtraSamplers[i] = DRAW_SAMPLER_LINEAR_CLAMP;
        }
        pCall->apExtraTextures[2] = PcMaterialWhiteCube(pList->pGpu->pDevice);
        pCall->lNrExtraTextures = DRAW_MAX_EXTRA_TEXTURES;
    }
    pCall->apExtraTextures[LAMP_SLOT_PROJECTOR] = Terms.pProjector ? Terms.pProjector : pList->pWhiteTexture;
    pCall->aExtraSamplers[LAMP_SLOT_PROJECTOR] = DRAW_SAMPLER_LINEAR_CLAMP;
    pCall->apExtraTextures[LAMP_SLOT_ATLAS] = pTile ? pTile->pAtlas : pList->pWhiteTexture;
    pCall->aExtraSamplers[LAMP_SLOT_ATLAS] = DRAW_SAMPLER_POINT_CLAMP;
}

void LayerDrawLamp(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, ZGeomDrawEntry *pEntry, const SLampTileSDL *pTile)
{
    NewFrame(pList);
    SLampTerms Terms;
    bool bTerms = false;
    for (uint32 i = 0; i != s_lNrMeshes; i++) {
        if (s_aMeshes[i].pKey != pEntry)
            continue;
        if (!bTerms && !LampTerms(pList, pLight, pCaster, pEntry, &Terms))
            return;
        bTerms = true;
        DrawLampMesh(pList, s_aMeshes[i], Terms, pTile);
    }
}
