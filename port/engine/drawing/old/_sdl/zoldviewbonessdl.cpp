#include "engine/drawing/old/_sdl/zoldviewsdl.h"
#include "engine/drawing/old/_sdl/rendersdl.h"
#include "engine/drawing/old/_sdl/gsstatesdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/drawing/old/_sdl/skinmeshsdl.h"
#include "engine/mods/_sdl/modglb.h"
#include "engine/drawing/old/_sdl/lightssdl.h"
#include "engine/drawing/old/_sdl/drawtracesdl.h"
#include "engine/drawing/old/_sdl/modelstracesdl.h"
#include "engine/drawing/old/_ps2/zolddrawps2.h"
#include "engine/drawing/_ps2/zprimcontrolps2.h"
#include "engine/drawing/old/zolddrawbase.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/geomsbase/zroom.h"
#include "engine/zstdlib/zmath.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/blobshadowsdl.h"
#include "engine/drawing/old/_sdl/highlightsdl.h"
#include "engine/drawing/old/_sdl/shadowmapsdl.h"
#include "engine/geomsextend/zlnkobj.h"
#include "engine/system/sysinterface.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/system/_sdl/pcdata/pcmaterialfx.h"
#include "engine/drawing/old/_sdl/staticprojectionsdl.h"

enum {
    BONE_PRIM_TYPE_STATIC_STRIPS = 0,
    BONE_PRIM_TYPE_STRIPS = 1,
    BONE_PRIM_TYPE_VARIANT = 5,
    BONE_LOD_SECOND_SET = 0x80,
    BONE_MAX_INFLUENCES = 4,
    BONE_MATRIX_FLOATS = 12,
    BONE_COPY_OFFSET_PER_BONE = 16,
    BONE_PRIMINST_CONTROL_ARRAY = 0x40,
    BONE_DRAWMODE_HIDDEN = 0x800000,
    BONE_PACK_RIGID = 8,
    LIT_ALPHA = 0x7f,
    BONE_NO_NORMALS = 0xffffffff
};

static const float BONE_WEIGHT_SCALE = 1.0f / 255.0f;
static const float BONE_NORMAL_SCALE = 63.0f;
static const float BONE_LIGHT_DIRECTION_SCALE = 1.0f / 64.0f;
static const float BONE_DIFFUSE_SCALE = 1.0f / 128.0f;
static const float BONE_COLOR_MAX = 255.0f;
static const float BONE_BIAS_RANGE = 10.0f;
static const float BONE_BIAS_PERCENT = 0.3f;
static const float BONE_GS_SCREEN_CENTER = 2048.0f;
static const float LIT_COLOR_SCALE = 1.0f / 32768.0f;
static const float LIT_BIAS_MAX = 10.0f;
static const float LIT_BIAS_MODE_SCALE = 8.0f;
static const float LIT_MIRROR_BIAS_FAR = 100000.0f;
static const float IDENTITY_BONE[BONE_MATRIX_FLOATS] = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f };

extern float g_mirrorbiaslimit;
extern float g_mirrorbiaspercent;
extern float g_zbiaspercent;

struct SBoneLightingSDL {
    float Directions[BONE_DIRECT_LIGHT_COUNT][3];
    float Colors[BONE_DIRECT_LIGHT_COUNT][3];
    float Ambient[3];
    // Raw light colours and ambient before v4DiffuseColor (PC Standard20.fx / Skin20.fx
    // apply v4DiffuseColor only to diffuse, not specular, rim, subsurface or reflection).
    float RawColors[BONE_DIRECT_LIGHT_COUNT][3];
    float RawAmbient[3];
    float Diffuse[3];
    const uint32 *pPretty;
    uint8 lAlpha;
};

struct SBoneDrawSDL {
    const SSkinMeshSDL *pMesh;
    const float *pBones;
    uint32 lNrBones;
    const float *pRigidBone;
    uint32 lDiffuse;
    SBoneLightingSDL Lighting;
    SDrawStateSDL State;
    SDL_GPUTexture *pTexture;
    uint32 lSampler;
    uint32 lUniforms;
    uint32 lFixAlpha;
    bool bDebugColor;
    uint8 DebugColor[4];
    // The uniforms BoneDrawSetup added, kept to add again with the lights
    // for per-pixel lighting.
    SDrawUniformsSDL Vertex;
    SFragmentUniformsSDL Fragment;
    bool bPixelLit;
    // The PC material's maps (pc_shading; pcmaterialsdl.h), 0 when not used.
    uint32 lNrExtraTextures;
    SDL_GPUTexture *apExtraTextures[PCMAT_EXTRA_TEXTURES];
    uint32 alExtraSamplers[PCMAT_EXTRA_TEXTURES];
    // The PC's projected static shadows (staticprojectionsdl.cpp) need the
    // mesh's normals: a mesh lit per vertex writes them into a second copy
    // of its vertices (the per-pixel lighting's encoding).
    bool bNormalCopy;
};

static bool BoneDebugColors()
{
    static int s_lDebug = -1;
    if (s_lDebug < 0)
        s_lDebug = SDL_getenv("OPENBLOOD_DEBUG_COLORS") ? 1 : 0;
    return s_lDebug != 0;
}

static void BoneDebugColor(uint8 *pColor, const void *pKey)
{
    uint32 lHash = static_cast<uint32>(reinterpret_cast<uintptr>(pKey) >> 4) * 2654435761u;
    pColor[0] = static_cast<uint8>(0x40 | (lHash >> 24 & 0x7f));
    pColor[1] = static_cast<uint8>(0x40 | (lHash >> 16 & 0x7f));
    pColor[2] = static_cast<uint8>(0x40 | (lHash >> 8 & 0x7f));
    pColor[3] = 0x40;
}

static void BoneScreenToClip(float *pScreenToClip)
{
    GpuScreenToClip(pScreenToClip, BONE_GS_SCREEN_CENTER - GPU_TARGET_WIDTH / 2, BONE_GS_SCREEN_CENTER - GPU_TARGET_HEIGHT / 2);
}

static ZCameraViewEntrySDL *BoneEntryCamera(const ZSortEntry *pEntry)
{
    ZGeomViewEntry *pGeomViewEntry = pEntry->m_pPrimInstViewEntry ? pEntry->m_pPrimInstViewEntry->m_pGeomViewEntry : 0;
    return pGeomViewEntry ? static_cast<ZCameraViewEntrySDL *>(pGeomViewEntry->m_pCameraViewEntry) : 0;
}

static uint32 BoneRoomFogColor()
{
    return GsRoomFogColor();
}

static float LitBiasToScale(uint8 lBias, uint32 lDrawMode)
{
    float fScale = static_cast<float>(lBias);
    if (lDrawMode & 0x2000)
        fScale = LIT_BIAS_MODE_SCALE;
    fScale = fScale < LIT_BIAS_MAX ? fScale : LIT_BIAS_MAX;
    fScale = LIT_BIAS_MAX - fScale;
    fScale = g_zbiaspercent * fScale / 255.0f + 1.0f;
    if ((lDrawMode & 0x10000) && !lBias) {
        fScale = g_mirrorbiaspercent * (LIT_BIAS_MAX - g_mirrorbiaslimit) / 255.0f + 1.0f;
        if (lDrawMode & 0x2000000)
            fScale = LIT_MIRROR_BIAS_FAR;
    }
    return fScale;
}

static float BoneBiasToScale(uint8 lBias)
{
    float fBias = static_cast<float>(lBias);
    if (fBias > BONE_BIAS_RANGE)
        fBias = BONE_BIAS_RANGE;
    fBias = BONE_BIAS_RANGE - fBias;
    return fBias * BONE_BIAS_PERCENT / 255.0f + 1.0f;
}

static const SPrimBoneStripsPS2 *BoneMeshRecord(const SPrimDrawSetup *pPrim)
{
    if (pPrim->lType == BONE_PRIM_TYPE_VARIANT)
        pPrim = static_cast<const SPrimDrawSetup *>(ResolvePrim(static_cast<const SPrimBoneStripVariant *>(pPrim)->lPrim));
    if (!pPrim || pPrim->lType != BONE_PRIM_TYPE_STRIPS)
        return 0;
    return static_cast<const SPrimBoneStripsPS2 *>(static_cast<const SPrimStripsPS2 *>(pPrim));
}

static bool BonesPending(ZGeomDrawEntry *pGeomDraw)
{
    return pGeomDraw->DirectLights()->aLights[0].lUpdateMarker == BONE_LIGHTS_NEED_UPDATE;
}

static void ObjectLightDirection(float *pOut, const float *pDirection, const ZMatrix *pObject)
{
    const float *pAxes[3] = { pObject->m0[2], pObject->m0[1], pObject->m0[0] };
    for (uint32 c = 0; c != 3; c++)
        pOut[c] = (pDirection[0] * pAxes[c][0] + pDirection[1] * pAxes[c][1] + pDirection[2] * pAxes[c][2]) * BONE_LIGHT_DIRECTION_SCALE;
}

static void BoneLighting(SBoneLightingSDL *pLighting, const SLightInfo *pLights, const ZMatrix *pObject, uint32 lDiffuse)
{
    float *Diffuse = pLighting->Diffuse;
    pLighting->pPretty = 0;
    for (uint32 c = 0; c != 3; c++)
        Diffuse[c] = static_cast<float>((lDiffuse >> (1 + c * 8)) & 0x7f) * BONE_DIFFUSE_SCALE;
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        const SBoneDirectionalLight &light = pLights->aLights[k];
        ObjectLightDirection(pLighting->Directions[k], light.vDirection, pObject);
        for (uint32 c = 0; c != 3; c++) {
            pLighting->RawColors[k][c] = light.vColor[c];
            pLighting->Colors[k][c] = light.vColor[c] * Diffuse[c];
        }
    }
    const float *pAmbient = pLights->vAmbient;
    for (uint32 c = 0; c != 3; c++) {
        pLighting->RawAmbient[c] = pAmbient[c];
        pLighting->Ambient[c] = pAmbient[c] * Diffuse[c];
    }
    pLighting->lAlpha = static_cast<uint8>(static_cast<int32>(pLights->vAmbient[3]));
}

static void StaticLighting(SBoneLightingSDL *pLighting, const SLightInfo *pLights, const ZMatrix *pObject)
{
    pLighting->pPretty = 0;
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        const SBoneDirectionalLight &light = pLights->aLights[k];
        ObjectLightDirection(pLighting->Directions[k], light.vDirection, pObject);
        for (uint32 c = 0; c != 3; c++)
            pLighting->Colors[k][c] = light.vColor[c];
    }
    const float *pAmbient = pLights->vAmbient;
    for (uint32 c = 0; c != 3; c++)
        pLighting->Ambient[c] = pAmbient[c];
    float fAlpha = pLights->vAmbient[3] < BONE_COLOR_MAX ? pLights->vAmbient[3] : BONE_COLOR_MAX;
    pLighting->lAlpha = static_cast<uint8>(fAlpha > 0.0f ? static_cast<int32>(fAlpha) : 0);
}

static void RigidVertex(float *pPosition, float *pNormal, const SPrimDecodeVertex *pVertex, const float *pBone)
{
    for (uint32 c = 0; c != 3; c++) {
        pPosition[c] = pBone[9 + c] + pBone[c] * pVertex->vPosition[0] + pBone[3 + c] * pVertex->vPosition[1] + pBone[6 + c] * pVertex->vPosition[2];
        pNormal[c] = (pBone[c] * pVertex->vNormal[0] + pBone[3 + c] * pVertex->vNormal[1] + pBone[6 + c] * pVertex->vNormal[2]) * BONE_NORMAL_SCALE;
    }
}

static void SkinVertex(float *pPosition, float *pNormal, const SPrimDecodeVertex *pVertex, const float *pBones, uint32 lNrBones)
{
    float vNormal[3];
    for (uint32 c = 0; c != 3; c++) {
        pPosition[c] = 0.0f;
        pNormal[c] = 0.0f;
        vNormal[c] = pVertex->vNormal[c] * BONE_NORMAL_SCALE;
    }
    for (uint32 i = 0; i != BONE_MAX_INFLUENCES; i++) {
        uint32 lWeight = pVertex->aBoneWeight[i];
        uint32 lBone = pVertex->aBoneIndex[i];
        if (!lWeight || lBone >= lNrBones)
            continue;
        const float *pBone = pBones + lBone * BONE_MATRIX_FLOATS;
        float fWeight = static_cast<float>(lWeight) * BONE_WEIGHT_SCALE;
        for (uint32 c = 0; c != 3; c++) {
            float fPosition = pBone[9 + c] + pBone[c] * pVertex->vPosition[0] + pBone[3 + c] * pVertex->vPosition[1] + pBone[6 + c] * pVertex->vPosition[2];
            float fNormal = pBone[c] * vNormal[0] + pBone[3 + c] * vNormal[1] + pBone[6 + c] * vNormal[2];
            pPosition[c] += fWeight * fPosition;
            pNormal[c] += fWeight * fNormal;
        }
    }
}

static void LightVertex(uint8 *pColor, const float *pNormal, const SBoneLightingSDL *pLighting)
{
    float Dots[BONE_DIRECT_LIGHT_COUNT];
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        const float *pDirection = pLighting->Directions[k];
        float fDot = pDirection[0] * pNormal[0] + pDirection[1] * pNormal[1] + pDirection[2] * pNormal[2];
        Dots[k] = fDot > 0.0f ? fDot : 0.0f;
    }
    for (uint32 c = 0; c != 3; c++) {
        float fColor = pLighting->Ambient[c];
        for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++)
            fColor += pLighting->Colors[k][c] * Dots[k];
        fColor = fColor < BONE_COLOR_MAX ? fColor : BONE_COLOR_MAX;
        pColor[c] = static_cast<uint8>(fColor > 0.0f ? static_cast<int32>(fColor) : 0);
    }
    pColor[3] = pLighting->lAlpha;
}

static void PrettyVertex(uint8 *pColor, const float *pPosition, const float *pNormal, const SBoneLightingSDL *pLighting)
{
    float Light[3];
    LightsPrettyVertex(pLighting->pPretty, pPosition, pNormal, Light);
    for (uint32 c = 0; c != 3; c++) {
        float fColor = Light[c] > 0.0f ? Light[c] * pLighting->Diffuse[c] : 0.0f;
        fColor = fColor < BONE_COLOR_MAX ? fColor : BONE_COLOR_MAX;
        pColor[c] = static_cast<uint8>(static_cast<int32>(fColor));
    }
    pColor[3] = pLighting->lAlpha;
}

static uint8 LitChannel(float fLight, uint8 lColor, uint32 lDiffuse)
{
    float fValue = fLight * static_cast<float>(lColor) * static_cast<float>(lDiffuse) * LIT_COLOR_SCALE;
    fValue = fValue < BONE_COLOR_MAX ? fValue : BONE_COLOR_MAX;
    return static_cast<uint8>(fValue > 0.0f ? static_cast<int32>(fValue) : 0);
}

static void LightStaticVertex(uint8 *pColor, const float *pNormal, const uint8 *pVertexColor, uint32 lDiffuse, const SBoneLightingSDL *pLighting)
{
    uint8 Light[4];
    LightVertex(Light, pNormal, pLighting);
    for (uint32 c = 0; c != 3; c++)
        pColor[c] = LitChannel(Light[c], pVertexColor[c], (lDiffuse >> (c * 8)) & 0xff);
    pColor[3] = LitChannel(LIT_ALPHA, pVertexColor[3], lDiffuse >> 24);
}

static void EncodeNormal(uint8 *pColor, const float *pNormal)
{
    float fLength = SDL_sqrtf(pNormal[0] * pNormal[0] + pNormal[1] * pNormal[1] + pNormal[2] * pNormal[2]);
    float fScale = fLength > 0.0f ? 127.5f / fLength : 0.0f;
    for (uint32 c = 0; c != 3; c++)
        pColor[c] = static_cast<uint8>(SDL_clamp(pNormal[c] * fScale + 127.5f, 0.0f, 255.0f));
}

// Returns the first vertex whose colour holds the normal (the mesh's own when
// it is lit per pixel, else the copy bNormalCopy asked for), or
// BONE_NO_NORMALS.
static uint32 EmitSkinnedMesh(SDrawListSDL *pList, const SBoneDrawSDL *pDraw)
{
    const SPrimDecodeSubMesh *pSubMesh = &pDraw->pMesh->SubMesh;
    uint32 *pIndices;
    SDrawVertexSDL *pVertices = DrawListAddIndexed(pList, &pDraw->State, pDraw->pTexture, pDraw->lSampler, pDraw->lUniforms, pDraw->lFixAlpha,
        pSubMesh->lNrVertices, pSubMesh->lNrIndices, &pIndices);
    if (!pVertices)
        return BONE_NO_NORMALS;
    uint32 lNormals = pDraw->bPixelLit && !pDraw->bDebugColor ? pList->pCalls[pList->lNrCalls - 1].lFirstVertex : BONE_NO_NORMALS;
    if (pDraw->lNrExtraTextures)
        DrawListSetExtraTextures(pList, pDraw->lNrExtraTextures, pDraw->apExtraTextures, pDraw->alExtraSamplers);
    SDrawVertexSDL *pCopy = 0;
    if (pDraw->bNormalCopy && lNormals == BONE_NO_NORMALS) {
        pCopy = DrawListReserveVertices(pList, pSubMesh->lNrVertices, &lNormals);
        if (!pCopy)
            lNormals = BONE_NO_NORMALS;
    }
    const SPrimDecodeVertex *pSource = pDraw->pMesh->pVertices;
    for (uint32 v = 0; v != pSubMesh->lNrVertices; v++) {
        float vNormal[3];
        SDrawVertexSDL *pVertex = &pVertices[v];
        if (pDraw->pRigidBone)
            RigidVertex(pVertex->Position, vNormal, &pSource[v], pDraw->pRigidBone);
        else
            SkinVertex(pVertex->Position, vNormal, &pSource[v], pDraw->pBones, pDraw->lNrBones);
        pVertex->Position[3] = 1.0f;
        pVertex->UV[0] = pSource[v].vUV[0];
        pVertex->UV[1] = pSource[v].vUV[1];
        if (pCopy) {
            SDL_memcpy(pCopy[v].Position, pVertex->Position, sizeof(pCopy[v].Position));
            pCopy[v].UV[0] = pVertex->UV[0];
            pCopy[v].UV[1] = pVertex->UV[1];
            EncodeNormal(pCopy[v].Color, vNormal);
            pCopy[v].Color[3] = 0xff;
        }
        if (pDraw->bDebugColor) {
            SDL_memcpy(pVertex->Color, pDraw->DebugColor, 4);
        } else if (pDraw->bPixelLit) {
            EncodeNormal(pVertex->Color, vNormal);
            pVertex->Color[3] = pDraw->Lighting.lAlpha;
        } else if (pDraw->pRigidBone) {
            LightStaticVertex(pVertex->Color, vNormal, pSource[v].aColor, pDraw->lDiffuse, &pDraw->Lighting);
        } else if (pDraw->Lighting.pPretty) {
            PrettyVertex(pVertex->Color, pVertex->Position, vNormal, &pDraw->Lighting);
        } else {
            LightVertex(pVertex->Color, vNormal, &pDraw->Lighting);
        }
    }
    const uint16 *pSourceIndices = pDraw->pMesh->pIndices;
    for (uint32 i = 0; i != pSubMesh->lNrIndices; i++)
        pIndices[i] = pSourceIndices[i];
    return lNormals;
}

static bool BoneDrawSetup(SBoneDrawSDL *pDraw, SDrawListSDL *pList, const ZSortEntry *pEntry, const SPrimDrawSetup *pPrim,
    const SPrimStripsPS2 *pMesh, float fScale, const ZMatrix *pObject, const float *pToScreen, const float *pCameraToScreen)
{
    ZPrimInstViewEntry *pPrimInst = pEntry->m_pPrimInstViewEntry;
    ZCameraViewEntrySDL *pCamera = BoneEntryCamera(pEntry);
    pDraw->pMesh = SkinMeshForDraw(pMesh);
    pDraw->pRigidBone = 0;
    pDraw->lDiffuse = pPrim->lDiffuseColor;
    if (!pDraw->pMesh || !pCamera) {
        DrawTraceReason(!pDraw->pMesh ? "bones: no skin mesh" : "bones: no camera");
        return false;
    }
    SGsStateSDL Gs;
    GsCalcMaterialState(&Gs, BoneRoomFogColor(), pPrim->lDrawMode, pPrim->lType, pPrim->lTextureId, pMesh->lAlphaCutoff, true);
    ZTextureDrawEntry *pTextureDrawEntry = pPrimInst->DrawEntry()->TextureDrawEntry();
    bool bLinear = true;
    pDraw->pTexture = 0;
    pDraw->bDebugColor = BoneDebugColors();
    if (pTextureDrawEntry && Gs.bTextured && !pDraw->bDebugColor)
        pDraw->pTexture = TextureForDraw(pList, pTextureDrawEntry->m_pTexture, &bLinear);
    if (!pDraw->bDebugColor && ModModelsHasOverride(pPrim)) {
        SDL_GPUTexture *pGlbTex = ModModelsTextureForPrim(pList->pGpu->pDevice, pPrim);
        if (pGlbTex) {
            pDraw->pTexture = pGlbTex;
            Gs.bTextured = true;
        }
    }
    pDraw->lSampler = GsSampler(&Gs, bLinear);
    if (pDraw->bDebugColor) {
        Gs.bTextured = false;
        BoneDebugColor(pDraw->DebugColor, pPrim);
    }
    float ObjectToRoot[16];
    mload44(ObjectToRoot, pObject);
    float fDepthConstant = pCameraToScreen[14];
    float BiasedToScreen[16];
    for (uint32 i = 0; i != 16; i++)
        BiasedToScreen[i] = pToScreen[i] * fScale;
    BiasedToScreen[14] = fDepthConstant + fScale * (pToScreen[14] - fDepthConstant);
    float ObjectToScreen[16];
    mmmul44(ObjectToScreen, ObjectToRoot, BiasedToScreen);
    float ScreenToClip[16];
    BoneScreenToClip(ScreenToClip);
    SDrawUniformsSDL Vertex;
    DrawUniformsDefault(&Vertex);
    mmmul44(Vertex.ObjectToClip, ObjectToScreen, ScreenToClip);
    Vertex.FogDepth[0] = pCamera->m_fFogScale;
    Vertex.FogDepth[1] = pCamera->m_fFogAdd;
    if (Settings().lVersion == GAME_VERSION_PC && !pPrimInst->m_pGeomViewEntry->IsLocal()) {
        float Delta[3];
        for (uint32 c = 0; c != 3; c++)
            Delta[c] = pCamera->m_CameraToRoot.p0[c] - pObject->p0[c];
        float Eye[3];
        vmtmul(Eye, Delta, pObject->m0[0]);
        Vertex.Material[1][0] = Eye[0];
        Vertex.Material[1][1] = Eye[1];
        Vertex.Material[1][2] = Eye[2];
        Vertex.FogDepth[3] = 1.0f;
    }
    SFragmentUniformsSDL Fragment;
    SDL_zero(Fragment);
    GsToDrawState(&Gs, &pDraw->State, &Fragment, &pDraw->lFixAlpha);
    pDraw->lUniforms = DrawListAddUniforms(pList, &Vertex, &Fragment);
    pDraw->Vertex = Vertex;
    pDraw->Fragment = Fragment;
    pDraw->bPixelLit = false;
    pDraw->lNrExtraTextures = 0;
    pDraw->bNormalCopy = false;
    return true;
}

static uint8 BonePixelShader()
{
    static const uint8 s_lShader = ShaderIndexSDL("bonepixel");
    return s_lShader;
}

// The launcher's per-pixel character lighting: skinned meshes lit by the bone
// lights (not the cut sequences' Prettylights or rigid parts) pass their
// normals to PSBonePixel, which applies the same lights per pixel.
static void BoneUsePixelLighting(SBoneDrawSDL *pDraw, SDrawListSDL *pList)
{
    if (!Settings().bPixelLighting || pDraw->pRigidBone || pDraw->Lighting.pPretty || pDraw->bDebugColor || !BonePixelShader())
        return;
    SFragmentUniformsSDL Fragment = pDraw->Fragment;
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        for (uint32 c = 0; c != 3; c++) {
            Fragment.BoneDirection[k][c] = pDraw->Lighting.Directions[k][c];
            Fragment.BoneColor[k][c] = pDraw->Lighting.Colors[k][c];
        }
    }
    for (uint32 c = 0; c != 3; c++)
        Fragment.BoneAmbient[c] = pDraw->Lighting.Ambient[c];
    pDraw->State.lShader = BonePixelShader();
    pDraw->lUniforms = DrawListAddUniforms(pList, &pDraw->Vertex, &Fragment);
    pDraw->bPixelLit = true;
}

// PC-data mode with pc_shading: a skinned mesh whose bone record carries the
// PC material terms (pcmaterialfx.h) draws with the pcskin program, the
// bone lights per pixel on its normal map (zoldviewpcmaterialsdl.cpp). The
// cut sequences' Prettylights stay per vertex.
static void BoneUsePcMaterial(SBoneDrawSDL *pDraw, SDrawListSDL *pList, const SPrimBoneStripsPS2 *pMesh, const ZMatrix *pObject,
    const ZCameraViewEntrySDL *pCamera)
{
    if (pDraw->pRigidBone || pDraw->Lighting.pPretty || pDraw->bDebugColor)
        return;
    SDrawUniformsSDL Vertex = pDraw->Vertex;
    SFragmentUniformsSDL Fragment = pDraw->Fragment;
    SDrawStateSDL State = pDraw->State;
    if (!PcSkinMaterialSetup(pList, static_cast<const SPrims *>(static_cast<const void *>(pMesh)), pObject, pCamera->m_CameraToRoot.p0, &Vertex,
            &Fragment, &State, pDraw->apExtraTextures, pDraw->alExtraSamplers))
        return;
    float fTotalLight = 0.0f;
    for (uint32 k = 0; k != BONE_DIRECT_LIGHT_COUNT; k++) {
        for (uint32 c = 0; c != 3; c++) {
            Fragment.BoneDirection[k][c] = pDraw->Lighting.Directions[k][c];
            Fragment.BoneColor[k][c] = pDraw->Lighting.RawColors[k][c];
            fTotalLight += pDraw->Lighting.RawColors[k][c];
        }
    }
    for (uint32 c = 0; c != 3; c++) {
        Fragment.BoneAmbient[c] = pDraw->Lighting.RawAmbient[c];
        fTotalLight += pDraw->Lighting.RawAmbient[c];
    }
    // PC v4BonesLights[6].a (ReflectionMPS_VS20): min(1.0, 0.6667 * totalLight)
    // in normalized 0..1 units (BoneLighting channels are 0..128 = 0..1).
    // SkinTerms.yzw carries v4DiffuseColor (0..1) so PSPcSkin multiplies only diffuse.
    Fragment.Material[15][0] = SDL_clamp(fTotalLight * (0.6667f / (3.0f * 128.0f)), 0.0f, 1.0f);
    for (uint32 c = 0; c != 3; c++)
        Fragment.Material[15][1 + c] = static_cast<float>((pDraw->lDiffuse >> (c * 8)) & 0xff) / 255.0f;
    const SPcMaterialExtension *pExt = PcMaterialExtension(static_cast<const SPrims *>(static_cast<const void *>(pMesh)));
    if (pExt && pExt->lTexAddress) {
        const bool bLinear = (pDraw->lSampler & 1) != 0;
        pDraw->lSampler = DrawSamplerMode(bLinear, pExt->lTexAddress & 3u, (pExt->lTexAddress >> 2) & 3u);
    }
    pDraw->State = State;
    pDraw->lUniforms = DrawListAddUniforms(pList, &Vertex, &Fragment);
    pDraw->bPixelLit = true;
    pDraw->lNrExtraTextures = PCMAT_EXTRA_TEXTURES;
}

static void RecordProjected(SDrawListSDL *pList, const ZGeomDrawEntry *pEntry, const ZGeomDrawEntry *pOwner, const SBoneDrawSDL *pDraw,
    const float *pObjectToRoot, const SDrawCallSDL *pCall, uint32 lNormals, bool bSkinned, const ZCameraViewEntrySDL *pCamera, const uint32 *pViewport)
{
    SStaticProjectionMeshSDL Mesh;
    SDL_zero(Mesh);
    Mesh.pObjectToClip = pDraw->Vertex.ObjectToClip;
    Mesh.pObjectToRoot44 = pObjectToRoot;
    Mesh.lVertices = STATIC_PROJECTION_DRAW_LIST;
    Mesh.lFirstIndex = pCall->lFirstIndex;
    Mesh.lCount = pCall->lCount;
    Mesh.lFirstVertex = lNormals;
    Mesh.bSkinned = bSkinned;
    StaticProjectionRecordMesh(pList, pEntry, pOwner, &Mesh, pCamera->m_RootToClip, pViewport, pCamera->m_fFogScale, pCamera->m_fFogAdd);
}

// Project the mark onto the current skinned triangles. The impact is stored in
// bind pose and follows the struck bone through animation and ragdoll motion.
static void DrawBoneMarks(SDrawListSDL *list, const SBoneDrawSDL &draw, uint32 firstVertex,
    ZLNKOBJ *actor, const ZDecalMarkControllerBase &decals)
{
    if (!actor->GetBoneModifier())
        return;
    const auto *mark = decals.BoneDecals(actor->GetBoneModifier()->DecalLookup());
    const SPrimDecodeSubMesh &mesh = draw.pMesh->SubMesh;
    for (; mark; mark = mark->m_pNextSameLookup) {
        if (mark->m_pLnkObj != actor || mark->ownerRef != actor->GetRef())
            continue;
        const int index = actor->GetBoneNrFromId(mark->m_lBoneId);
        if (index < 0 || static_cast<uint32>(index) >= draw.lNrBones)
            continue;
        const auto *source = static_cast<const SPrimStripsPS2 *>(ResolvePrim(mark->m_lSourcePrim));
        if (!source || (source->lType != PRIMTYPE_BONE_STRIPS && source->lType != PRIMTYPE_STRIPS))
            continue;
        const float *bone = draw.pBones + index * BONE_MATRIX_FLOATS;
        SDecalWorkIn setup = {};
        setup.fRadiusX = setup.fRadiusY = mark->m_fRadius;
        vmmul(setup.vColiPoint, mark->m_vPosition, bone);
        vadd(setup.vColiPoint, bone + 9);
        vmmul(setup.vColiVect, mark->m_vDirection, bone);
        vnorm(setup.vShootDir, setup.vColiVect);
        setup.vGlobalUp[1] = 1;
        ZDecalMark projection = {};
        projection.m_fRotation = mark->m_fRandomAngle;
        SDecalWorkOut output = {};
        float positions[32 * 9], uv[32 * 6], normals[32 * 9];
        output.pTriangleVertices = positions;
        output.pTriangleUVCds = uv;
        output.pTriangleNormals = normals;
        const uint16 *indices = draw.pMesh->pIndices;
        const SDrawVertexSDL *vertices = list->pVertices + firstVertex;
        for (uint32 i = 0; i + 2 < mesh.lNrIndices && output.lNrTrisInMark < 32; i += 3) {
            const float *a = vertices[indices[i]].Position;
            const float *b = vertices[indices[i + 1]].Position;
            const float *c = vertices[indices[i + 2]].Position;
            bool nearby = true;
            for (int axis = 0; axis < 3; ++axis) {
                float low = SDL_min(a[axis], SDL_min(b[axis], c[axis])) - mark->m_fRadius;
                float high = SDL_max(a[axis], SDL_max(b[axis], c[axis])) + mark->m_fRadius;
                if (setup.vColiPoint[axis] < low || setup.vColiPoint[axis] > high) {
                    nearby = false;
                    break;
                }
            }
            if (nearby) {
                vcopy(output.FaceVerts, a);
                vcopy(output.FaceVerts + 3, c);
                vcopy(output.FaceVerts + 6, b);
                AddSingleDecal(&projection, &setup, &output);
            }
        }
        if (!output.lNrTrisInMark)
            continue;
        bool linear = true;
        ZTextureBase *texture = g_pRenderDll->GetTexture(source->lTextureId);
        SDL_GPUTexture *gpuTexture = texture ? TextureForDraw(list, texture, &linear) : 0;
        if (!gpuTexture)
            continue;
        SGsStateSDL gs;
        GsCalcMaterialState(&gs, BoneRoomFogColor(), source->lDrawMode, source->lType, source->lTextureId, source->lAlphaCutoff, true);
        SDrawStateSDL state;
        SFragmentUniformsSDL fragment = {};
        uint32 fixAlpha;
        GsToDrawState(&gs, &state, &fragment, &fixAlpha);
        state.bDepthWrite = false;
        state.lDepthTest = DRAW_DEPTH_GEQUAL;
        state.lCull = DRAW_CULL_NONE;
        SDrawUniformsSDL vertex;
        DrawUniformsDefault(&vertex);
        SDL_memcpy(vertex.ObjectToClip, draw.Vertex.ObjectToClip, sizeof(vertex.ObjectToClip));
        SDL_memcpy(vertex.FogDepth, draw.Vertex.FogDepth, 2 * sizeof(float));
        uint32 count = output.lNrTrisInMark * 3;
        SDrawVertexSDL *out = DrawListAddVertices(list, &state, gpuTexture, DrawSampler(linear, true, true),
            DrawListAddUniforms(list, &vertex, &fragment), fixAlpha, count);
        if (!out)
            return;
        for (uint32 i = 0; i < count; ++i) {
            vaddscalar(out[i].Position, positions + i * 3, normals + i * 3, 0.05f);
            out[i].Position[3] = 1;
            v2copy(out[i].UV, uv + i * 2);
            SDL_memset(out[i].Color, 0x80, sizeof(out[i].Color));
        }
    }
}

void ZOldViewSDL::DrawBoneStrips(const ZSortEntry *pEntry)
{
    ZPrimInstViewEntry *pPrimInst = pEntry->m_pPrimInstViewEntry;
    if (pPrimInst->m_lControl & BONE_PRIMINST_CONTROL_ARRAY) {
        DrawBoneArrays(pEntry);
        return;
    }
    ZPrimInstDrawEntry *pPrimInstDraw = pPrimInst->DrawEntry();
    if (!pPrimInstDraw || !pPrimInstDraw->m_pPrimDrawEntry)
        return;
    const SPrimDrawSetup *pPrim = static_cast<const SPrimDrawSetup *>(pPrimInstDraw->m_pPrimDrawEntry->m_pPrim);
    if (!pPrim || (pPrim->lDrawMode & BONE_DRAWMODE_HIDDEN))
        return;
    const SPrimBoneStripsPS2 *pMesh = BoneMeshRecord(pPrim);
    ZGeomViewEntry *pGeomViewEntry = pPrimInst->m_pGeomViewEntry;
    ZGeomDrawEntry *pGeomDraw = pGeomViewEntry ? pGeomViewEntry->DrawEntry() : 0;
    ZCameraViewEntrySDL *pCamera = BoneEntryCamera(pEntry);
    if (!pMesh || !pGeomDraw || !pCamera || !pGeomDraw->m_lNumAllocatedBones || !pGeomDraw->m_pBoneData || BonesPending(pGeomDraw)) {
        DrawTraceReason(!pMesh ? "bones: no mesh record" : (!pGeomDraw || !pCamera ? "bones: no geom or camera" : (BonesPending(pGeomDraw) ? "bones: pending" : "bones: no bone data")));
        return;
    }
    ZMatrix *pDeform = pGeomDraw->DeformBones();
    if (pMesh->lLODControl == BONE_LOD_SECOND_SET && (pGeomDraw->m_lGeomControl & ZGeomDrawEntry::GEOMCONTROL_DEFORMBONES))
        pDeform = pGeomDraw->DeformBones2();
    ZGeomDrawEntry *pLightOwner = pGeomDraw->Owner() ? pGeomDraw->Owner() : pGeomDraw;
    ZMatrix *pObject = pGeomDraw->m_pOverrideMatrix ? pGeomDraw->m_pOverrideMatrix : &pGeomDraw->m_RootMatrix;
    if (!pGeomViewEntry->IsLocal() && pGeomDraw->m_pBaseGeom && IsGeomType<ZLNKOBJ>(pGeomDraw->m_pBaseGeom))
        BlobShadowRecord(g_pSysInterface->m_lFrameCount, pCamera, pObject->p0);
    SBoneDrawSDL Draw;
    if (!BoneDrawSetup(&Draw, DrawList(), pEntry, pPrim, pMesh, BoneBiasToScale(pPrim->lBias), pObject,
            pGeomViewEntry->IsLocal() ? pCamera->m_CameraToScreen : pCamera->m_RootToScreen, pCamera->m_CameraToScreen))
        return;
    Draw.pBones = pDeform->m0[0];
    Draw.lNrBones = pGeomDraw->m_lNumAllocatedBones;
    BoneLighting(&Draw.Lighting, pLightOwner->DirectLights(), pObject, pPrim->lDiffuseColor);
    Draw.Lighting.pPretty = pGeomDraw->HQLights();
    BoneUsePixelLighting(&Draw, DrawList());
    BoneUsePcMaterial(&Draw, DrawList(), pMesh, pObject, pCamera);
    SDrawListSDL *pList = DrawList();
    const uint32 lCalls = pList->lNrCalls;
    // The PC's projected static shadows on the character (pc_lighting).
    ZGeomDrawEntry *pOwnerEntry = pGeomDraw->Owner() ? pGeomDraw->Owner() : pGeomDraw;
    const bool bProjected = !pGeomViewEntry->IsLocal() && StaticProjectionWanted(pGeomDraw, pOwnerEntry);
    Draw.bNormalCopy = bProjected;
    const uint32 lNormals = EmitSkinnedMesh(pList, &Draw);
    if (!pGeomViewEntry->IsLocal())
        ModelsTraceDraw(pGeomDraw->Owner() ? pGeomDraw->Owner() : pGeomDraw, pGeomViewEntry, pCamera, pCamera->m_CameraToRoot.p0,
            Draw.pMesh->SubMesh.lNrIndices / 3);
    // Character shadows draw the mesh again from the light (shadowmapsdl.cpp);
    // attached geoms count as their owner's.
    if (pList->lNrCalls == lCalls + 1 && !pGeomViewEntry->IsLocal()) {
        const SDrawCallSDL *pCall = &pList->pCalls[lCalls];
        float ObjectToRoot[16];
        mload44(ObjectToRoot, pObject);
        uint32 aViewport[4];
        CameraViewport(pCamera, aViewport);
        ZGeomDrawEntry *pOwner = pGeomDraw->Owner() ? pGeomDraw->Owner() : pGeomDraw;
        ShadowMapRecordMesh(pList, pOwner, ObjectToRoot, pCall->lFirstIndex, pCall->lCount, pCall->lFirstVertex, Draw.pMesh->SubMesh.lNrVertices,
            pCamera->m_RootToClip, pCamera->m_CameraToRoot.p0, aViewport);
        // Instinct mode's highlights draw it again too (highlightsdl.cpp).
        HighlightRecordMesh(pList, pOwner->m_pBaseGeom, Draw.Vertex.ObjectToClip, pCall->lFirstIndex, pCall->lCount, pCall->lFirstVertex,
            pCamera->m_RootToClip);
        // So do the projected static shadows, with the normals.
        if (bProjected && lNormals != BONE_NO_NORMALS)
            RecordProjected(pList, pGeomDraw, pOwnerEntry, &Draw, ObjectToRoot, pCall, lNormals, true, pCamera, aViewport);
        ZBaseGeom *base = pGeomDraw->m_pBaseGeom;
        if (base && (base->m_lControl & ZDecalMarkControllerBase::BoneDecalControl) && IsGeomType<ZLNKOBJ>(base))
            DrawBoneMarks(pList, Draw, pCall->lFirstVertex, static_cast<ZLNKOBJ *>(base->m_pExtraGeom), m_pDrawBase->m_GeometryDecal);
    }
}

void ZOldViewSDL::DrawBoneArrays(const ZSortEntry *pEntry)
{
    ZPrimInstViewEntry *pPrimInst = pEntry->m_pPrimInstViewEntry;
    const SBonesArray *pBonesArray = pPrimInst->m_pBonesArray;
    ZPrimInstDrawEntry *pPrimInstDraw = pPrimInst->DrawEntry();
    ZCameraViewEntrySDL *pCamera = BoneEntryCamera(pEntry);
    if (!pBonesArray || !pPrimInstDraw || !pPrimInstDraw->m_pPrimDrawEntry || !pCamera) {
        DrawTraceReason("bone array: missing entry");
        return;
    }
    const SPrimDrawSetup *pPrim = static_cast<const SPrimDrawSetup *>(pPrimInstDraw->m_pPrimDrawEntry->m_pPrim);
    const SPrimBoneStripsPS2 *pMesh = pPrim ? BoneMeshRecord(pPrim) : 0;
    if (!pMesh || !pMesh->lNrCopyBones) {
        DrawTraceReason("bone array: no copy bones");
        return;
    }
    const uint32 *pCopyBones = static_cast<const uint32 *>(static_cast<const void *>(ResolvePrim(pMesh->lCopyBones)));
    uint32 lNrBones = 0;
    for (uint32 i = 0; i != pMesh->lNrCopyBones; i++) {
        const uint32 lEnd = pCopyBones[i * 2 + 1] / BONE_COPY_OFFSET_PER_BONE + pCopyBones[i * 2] / 4;
        if (lEnd > lNrBones)
            lNrBones = lEnd;
    }
    const SBonesArray::SInstance *pInstances = pBonesArray->pInstances;
    for (uint32 b = 0; b != pBonesArray->lNumInstances; b++) {
        const SBonesArray::SInstance *pInstance = &pInstances[b];
        SBoneDrawSDL Draw;
        if (!pInstance->pBones || !pInstance->pLightInfo)
            continue;
        if (!BlobShadowIsIgnoredBones(pInstance->pBones))
            BlobShadowRecord(g_pSysInterface->m_lFrameCount, pCamera, pInstance->ObjectToWorldMatrix.p0);
        if (!BoneDrawSetup(&Draw, DrawList(), pEntry, pPrim, pMesh, BoneBiasToScale(pPrim->lBias), &pInstance->ObjectToWorldMatrix, pCamera->m_RootToScreen,
                pCamera->m_CameraToScreen))
            return;
        Draw.pBones = pInstance->pBones;
        Draw.lNrBones = lNrBones;
        BoneLighting(&Draw.Lighting, pInstance->pLightInfo, &pInstance->ObjectToWorldMatrix, pPrim->lDiffuseColor);
        BoneUsePixelLighting(&Draw, DrawList());
        BoneUsePcMaterial(&Draw, DrawList(), pMesh, &pInstance->ObjectToWorldMatrix, pCamera);
        EmitSkinnedMesh(DrawList(), &Draw);
    }
}

bool ZOldViewSDL::DrawLitStrips(const ZSortEntry *pEntry)
{
    ZPrimInstViewEntry *pPrimInst = pEntry->m_pPrimInstViewEntry;
    ZPrimInstDrawEntry *pPrimInstDraw = pPrimInst->DrawEntry();
    if (!pPrimInstDraw || !pPrimInstDraw->m_pPrimDrawEntry)
        return false;
    const SPrimDrawSetup *pPrim = static_cast<const SPrimDrawSetup *>(pPrimInstDraw->m_pPrimDrawEntry->m_pPrim);
    ZGeomViewEntry *pGeomViewEntry = pPrimInst->m_pGeomViewEntry;
    ZGeomDrawEntry *pGeomDraw = pGeomViewEntry ? pGeomViewEntry->DrawEntry() : 0;
    if (!pPrim || pPrim->lType != BONE_PRIM_TYPE_STATIC_STRIPS || !pGeomDraw)
        return false;
    bool bRigid = pPrim->lPackType == BONE_PACK_RIGID;
    ZGeomDrawEntry *pLightOwner = pGeomDraw->Owner();
    if (!pLightOwner && !bRigid)
        return false;
    if (!pLightOwner)
        pLightOwner = pGeomDraw;
    if (!pLightOwner->m_lNumAllocatedBones || !pLightOwner->m_pBoneData)
        return false;
    ZCameraViewEntrySDL *pCamera = BoneEntryCamera(pEntry);
    if ((pPrim->lDrawMode & BONE_DRAWMODE_HIDDEN) || !pCamera || BonesPending(pLightOwner)) {
        DrawTraceReason("owned strips: hidden, no camera or bones pending");
        return true;
    }
    const SPrimStripsPS2 *pStrips = static_cast<const SPrimStripsPS2 *>(pPrim);
    const float *pRigidBone = IDENTITY_BONE;
    if (bRigid && pGeomDraw->m_lNumAllocatedBones && pGeomDraw->m_pBoneData && pStrips->lRigidBoneId < pGeomDraw->m_lNumAllocatedBones) {
        if (BonesPending(pGeomDraw)) {
            DrawTraceReason("owned strips: rigid bones pending");
            return true;
        }
        pRigidBone = pGeomDraw->DeformBones()[pStrips->lRigidBoneId].m0[0];
    }
    ZMatrix *pObject = pGeomDraw->m_pOverrideMatrix ? pGeomDraw->m_pOverrideMatrix : &pGeomDraw->m_RootMatrix;
    SBoneDrawSDL Draw;
    if (!BoneDrawSetup(&Draw, DrawList(), pEntry, pPrim, pStrips, LitBiasToScale(pPrim->lBias, pPrim->lDrawMode), pObject,
            pGeomViewEntry->IsLocal() ? pCamera->m_CameraToScreen : pCamera->m_RootToScreen, pCamera->m_CameraToScreen))
        return true;
    Draw.pRigidBone = pRigidBone;
    Draw.pBones = 0;
    Draw.lNrBones = 0;
    StaticLighting(&Draw.Lighting, pLightOwner->DirectLights(), pObject);
    // Attached geoms take their owner's projected static shadows (the PC
    // copies them, PC 0x473a40, and draws an entry's attached geoms with it,
    // PC 0x4b4110).
    SDrawListSDL *pList = DrawList();
    const uint32 lCalls = pList->lNrCalls;
    const bool bProjected = !pGeomViewEntry->IsLocal() && StaticProjectionWanted(pGeomDraw, pLightOwner);
    Draw.bNormalCopy = bProjected;
    const uint32 lNormals = EmitSkinnedMesh(pList, &Draw);
    if (bProjected && lNormals != BONE_NO_NORMALS && pList->lNrCalls == lCalls + 1) {
        float ObjectToRoot[16];
        mload44(ObjectToRoot, pObject);
        uint32 aViewport[4];
        CameraViewport(pCamera, aViewport);
        RecordProjected(pList, pGeomDraw, pLightOwner, &Draw, ObjectToRoot, &pList->pCalls[lCalls], lNormals, false, pCamera, aViewport);
    }
    return true;
}
