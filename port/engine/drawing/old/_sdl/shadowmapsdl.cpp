// Character shadows, as the PS2 version draws them (ZOldDrawPS2::DrawShadow:
// each caster rendered from its light into a 256 x 256 silhouette, projected
// onto the receivers) and as the PC version's options extend them (soft or
// hard edges, self-shadowing).
//
// Each caster goes into a tile of a float atlas. A MIN blend stores the nearest and negated farthest depths
// along the light, relative to the caster centre, in red and green. A
// screen pass per caster rebuilds each pixel's root position from the depth
// buffer, projects it into the light and shades it when it lies behind the
// whole caster (the drop shadow) or, with self-shadows on, behind the
// caster's own front surface. The passes take the largest value per pixel
// into a mask, and one pass multiplies the picture by it, as the PS2 merges
// its shadows through destination alpha.
//
// With the PC's lighting rules and materials the receivers are drawn again
// into the mask instead (DrawReceivers), as the PC does: only what the game
// lists as a receiver takes a shadow, also just in front of the caster, and
// the light's range fades it from one vertex to the next.
//
// A flush draws all its casters in one render pass on the atlas and all their
// shadows in one on the mask (MIN and MAX blends, so the order does not
// matter), and each shadow covers only the part of the picture its light's
// frustum through the caster reaches (ShadowScreenRect): the pass would leave
// every other pixel as it is.

#include "engine/drawing/old/_sdl/shadowmapsdl.h"
#include "engine/drawing/old/_sdl/characterlightssdl.h"
#include "engine/drawing/old/_sdl/layerpassessdl.h"
#include "engine/drawing/old/_sdl/lightssdl.h"
#include "engine/drawing/old/_sdl/rendermathsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/staticprojectionsdl.h"
#include "engine/drawing/_sdl/pclightingsdl.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/drawing/zbonemodifybase.h"
#include "engine/geomsextend/zlnkobj.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/zstdlib/zmath.h"

enum EShadowProgramSDL {
    SHADOW_CASTER = 0,
    SHADOW_MASK = 1,
    SHADOW_APPLY = 2,
    SHADOW_SOFTEN = 3,
    SHADOW_RECEIVER = 4,
    SHADOW_PROGRAM_COUNT = 5
};

enum {
    // ZOldDrawBase::HandleShadows draws at most eight pairs on PS2 (fifteen
    // while every position is forced) and up to sixteen with PC lighting.
    SHADOW_TILES_X = 4,
    SHADOW_TILES_Y = 4,
    SHADOW_TILES = SHADOW_TILES_X * SHADOW_TILES_Y,
    SHADOW_TILE_SIZE = 512,
    // The atlas texels a softened tile's texel covers, each way (PSSoften): the
    // PC's silhouettes are 256 texels wide, half the atlas's, and it softens
    // them at a quarter of that.
    SHADOW_SOFTEN_SIZE = 8,
    // The empty border kept around a caster in his tile, in texels: the soft
    // edge reaches sixteen texels past the silhouette.
    SHADOW_TILE_BORDER = 18,
    SHADOW_MAX_MESHES = 2048,
    SHADOW_MAX_RECEIVERS = 2048,
    SHADOW_VERTEX_FORMATS = DRAW_VERTEX_WORLD + 1,
    // ShadowScreenRect's rows: at most this many, at least this tall.
    SHADOW_MAX_BANDS = 8,
    SHADOW_BAND_MIN_HEIGHT = 48,
    COLOR_WRITE_RGB = 0x7,
    COLOR_WRITE_ALL = 0xf
};

static const char *const s_apszPrograms[SHADOW_PROGRAM_COUNT] = { "shadowcaster", "shadowmask", "shadowapply", "shadowsoften",
    "shadowreceiver" };

// Atlas texels with no caster: above EMPTY_DEPTH in shadowmap.hlsl.
static const float EMPTY_NEAR = 60000.0f;
static const float EMPTY_FAR = -60000.0f;
// An environment light is directional: the PS2 puts it 100000 units behind
// the caster; nearer keeps the float depths precise and is as parallel.
static const float DIRECTIONAL_DISTANCE = 3000.0f;
// The PC's (0x4b4d01).
static const float PC_DIRECTIONAL_DISTANCE = 5000.0f;
// Root units (Hitman is about 190 tall).
static const float MIN_CASTER_RADIUS = 60.0f;
// What lies nearer to the light than this casts nothing. Both versions put
// their near plane at the caster's near side, but no nearer than this (PC
// 0x4b4d9e; ZOldDrawPS2::GenerateCasterTexture): a lamp closer than the
// caster's radius still casts his shadow.
static const float CASTER_NEAR = 5.0f;
// A lamp nearer than this many radii gets the cone of one that far: the
// bounding sphere's own opens to a half space at one radius.
static const float CASTER_CONE_RADII = 1.1f;
static const float DEPTH_BIAS = 2.0f;
// How far above a caster's lowest point the ground at his soles can be.
static const float SOLE_HEIGHT = 12.0f;
static const float SHADOW_LENGTH = 600.0f;
static const float DROP_STRENGTH = 0.5f;
static const float SELF_STRENGTH = 0.35f;
// The soft self-shadows' tap rings (PSMask), in texels of a tile that holds the
// caster's whole bounding sphere.
static const float SOFT_RADIUS_TEXELS = 2.5f;
// A caster's tile reaches at most this many times its bounding sphere's cone.
static const float FRAME_MAX = 2.0f;
// ShadowScreenRect's depth range along the light is widened by this, and by
// RANGE_MARGIN_SCALE of the distance, for the atlas's 16-bit float depths.
static const float RANGE_MARGIN = 8.0f;
static const float RANGE_MARGIN_SCALE = 0.01f;
static const float DEPTH_NONE = 1e30f;
// How far before a caster's centre his shadow begins (PC 0x4b4ebb;
// shadowmap.hlsl).
static const float PC_SHADOW_START = 25.0f;
// HandleShadows' distance fade: 700..1000 on PS2, 1700..2000 on PC (PC 0x4b465b).
static const float FADE_START = 700.0f;
static const float FADE_END = 1000.0f;
static const float PC_FADE_START = 1700.0f;
static const float PC_FADE_END = 2000.0f;
// The PC leaves the silhouette of a caster past this unsoftened (PC 0x4b551d,
// 0x7652d4).
static const float PC_CRISP_DISTANCE = 700.0f;

// Matches cbuffer CasterUniforms in shadowmap.hlsl.
struct SCasterUniformsSDL {
    float ObjectToLight[16];
    float CasterDepth[4];
};

// Matches cbuffer MaskUniforms in shadowmap.hlsl.
struct SMaskUniformsSDL {
    float ClipToRoot[16];
    float RootToLight[16];
    float Target[4];
    float Tile[4];
    float Light[4];
    float LightAxis[4];
    float Shadow[4];
    float Fade[4];
    float Camera[4];
    float AtlasSize[4];
    float Color[4];
    float Soft[4];
};

// Matches cbuffer ReceiverUniforms in shadowmap.hlsl.
struct SReceiverUniformsSDL {
    float ObjectToClip[16];
    float ObjectToRoot[16];
    float RootToLight[16];
    float Light[4];
    float Cone[4];
    float Fog[4];
    float Eye[4];
    float Terms[4];
};

// A mesh ShadowMapRecordReceiver keeps: its call's.
struct SReceiverMeshSDL {
    uint32 lPairs;
    float ObjectToRoot[16];
    SDL_GPUBuffer *pVertexBuffer;
    SDL_GPUBuffer *pIndexBuffer;
    bool bIndexed;
    bool bIndex16;
    uint8 lVertexFormat;
    uint32 lFirstVertex;
    uint32 lFirstIndex;
    uint32 lCount;
    uint32 lUniforms;
};

struct SShadowPassSDL {
    SDrawListSDL *pList;
    const ZBaseGeom *pLight;
    const ZBaseGeom *pCaster;
    uint32 lTile;
    uint32 lFirstMesh;
    uint32 lNrMeshes;
    float RootToLight[16];
    float fCasterDepth;
    // The part of the tile's width and height the PC's own tile would be.
    float vShare[2];
    // The target pixels the shadow can reach, within the view: their bounds,
    // and the rows of them its mask pass draws; none for a tile that only a
    // lamp reads.
    SDL_Rect MaskRect;
    SDL_Rect aBands[SHADOW_MAX_BANDS];
    uint32 lNrBands;
    SMaskUniformsSDL Mask;
    // The pair's receivers (SReceiverMeshSDL::lPairs), or 0 for whatever the
    // depth buffer has behind the caster. Light, Cone and Terms are what
    // DrawReceivers gives them.
    uint32 lReceivers;
    float Light[4];
    float Cone[4];
    float fRangeScale;
};

// One flush's pairs, s_aPasses[lFirst] to [lEnd - 1], drawn by one RunTiles
// and one RunMask.
struct SShadowBatchSDL {
    uint32 lFirst;
    uint32 lEnd;
};

// A caster and light pair HandleShadows chose, waiting for the characters
// to be drawn.
struct SShadowRequestSDL {
    const ZBaseGeom *pLight;
    const ZBaseGeom *pCaster;
    const void *pKey;
    float fAlpha;
    uint32 lReceivers;
};

struct SShadowGpuSDL {
    SGpuSDL *pGpu;
    SDL_GPUShader *apVertex[SHADOW_PROGRAM_COUNT];
    SDL_GPUShader *apFragment[SHADOW_PROGRAM_COUNT];
    SDL_GPUGraphicsPipeline *apPipelines[SHADOW_PROGRAM_COUNT];
    SDL_GPUTexture *pAtlas;
    SDL_GPUTexture *pAtlasRow;
    // The softened tiles of each.
    SDL_GPUTexture *pSoft;
    SDL_GPUTexture *pSoftRow;
    SDL_GPUGraphicsPipeline *pDirect;
    // The casters among the PC materials' vertices.
    SDL_GPUGraphicsPipeline *pCarried;
    // By EDrawVertexFormatSDL.
    SDL_GPUGraphicsPipeline *apReceivers[SHADOW_VERTEX_FORMATS];
    SDL_GPUTexture *pMask;
    // The PC static shadow buffer (ShadowMapStaticTarget).
    SDL_GPUTexture *pStatic;
    SDL_GPUSampler *pPointSampler;
    SDL_GPUSampler *pLinearSampler;
    uint32 lViewWidth;
    uint32 lViewHeight;
    bool bOpen;
    bool bFailed;
};

static SShadowGpuSDL s_Gpu;
static SShadowMeshSDL s_aMeshes[SHADOW_MAX_MESHES];
static uint32 s_lNrMeshes;
static SReceiverMeshSDL s_aReceivers[SHADOW_MAX_RECEIVERS];
static uint32 s_lNrReceivers;
static SShadowPassSDL s_aPasses[SHADOW_TILES];
static uint32 s_lNrPasses;
static SShadowBatchSDL s_aBatches[SHADOW_TILES];
static uint32 s_lNrBatches;
static SShadowRequestSDL s_aRequests[SHADOW_TILES];
static uint32 s_lNrRequests;
static uint32 s_lFrame = 0xffffffff;
static bool s_bHaveCamera;
static float s_RootToClip[16];
static float s_StaticRootToClip[16];
static uint32 s_lStaticFrame = 0xffffffff;
static float s_CameraPosition[3];
static uint32 s_Viewport[4];
// The view's area the apply pass covers (ShadowMapFlush's).
static uint32 s_ApplyViewport[4];
// The part of the target the frame's shadows went into: the union of the
// pairs' MaskRect, or the whole view once projected static shadows did.
static SDL_Rect s_ApplyRect;
static bool s_bApplyWholeView;
static bool s_bRecordingSuspended;
// Only the first batch contributing to the shared mask clears it.
static bool s_bMaskCleared;
// The post filter reads the mask after it was applied (ShadowMapKeySources).
static bool s_bKeepMask;
static uint32 s_lMaskFrame = 0xffffffff;
static float s_MaskRootToClip[16];

static void NewFrame(SDrawListSDL *pList)
{
    const uint32 lFrame = pList->pGpu->lFrame;
    if (lFrame == s_lFrame)
        return;
    s_lFrame = lFrame;
    s_lNrMeshes = 0;
    s_lNrReceivers = 0;
    s_lNrPasses = 0;
    s_lNrBatches = 0;
    s_lNrRequests = 0;
    s_bHaveCamera = false;
}

static SDL_GPUGraphicsPipeline *CreatePipeline(SDL_GPUDevice *pDevice, uint32 lProgram, SDL_GPUTextureFormat Format, bool bDirect = false,
    uint32 lVertexFormat = DRAW_VERTEX_DEFAULT)
{
    SDL_GPUColorTargetDescription Target;
    SDL_zero(Target);
    Target.format = Format;
    Target.blend_state.enable_blend = true;
    Target.blend_state.enable_color_write_mask = true;
    Target.blend_state.color_write_mask = lProgram == SHADOW_APPLY || bDirect ? COLOR_WRITE_RGB : COLOR_WRITE_ALL;
    if (lProgram == SHADOW_CASTER) {
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_MIN;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_MIN;
    } else if ((lProgram == SHADOW_MASK && !bDirect) || lProgram == SHADOW_RECEIVER) {
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_MAX;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_MAX;
    } else if (lProgram == SHADOW_SOFTEN) {
        Target.blend_state.enable_blend = false;
    } else {
        // Multiply by the transmittance or by one minus the raw mask.
        Target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        Target.blend_state.dst_color_blendfactor = bDirect ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR : SDL_GPU_BLENDFACTOR_SRC_COLOR;
        Target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        Target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        Target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        Target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUVertexBufferDescription Buffer;
    SDL_GPUVertexAttribute Attributes[DRAW_VERTEX_ATTRIBUTES];
    DrawVertexAttributes(Attributes);
    uint32 lPitch = sizeof(SDrawVertexSDL);
    if (lVertexFormat == DRAW_VERTEX_PC_MATERIAL) {
        lPitch = sizeof(SDrawPcMaterialVertexSDL);
        // The receivers' normal in place of the colour.
        if (lProgram == SHADOW_RECEIVER)
            GpuVertexAttribute(&Attributes[2], 2, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(SDrawPcMaterialVertexSDL, Normal));
    } else if (lVertexFormat == DRAW_VERTEX_WORLD) {
        lPitch = sizeof(SDrawWorldVertexSDL);
        GpuVertexAttribute(&Attributes[2], 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SDrawWorldVertexSDL, normal));
    }
    SDL_GPUGraphicsPipelineCreateInfo Info;
    SDL_zero(Info);
    Info.vertex_shader = s_Gpu.apVertex[lProgram];
    Info.fragment_shader = s_Gpu.apFragment[lProgram];
    if (lProgram == SHADOW_CASTER || lProgram == SHADOW_RECEIVER)
        GpuSetVertexInput(&Info, &Buffer, lPitch, Attributes, DRAW_VERTEX_ATTRIBUTES);
    Info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    Info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    // Clipped at CASTER_NEAR, not clamped to it.
    Info.rasterizer_state.enable_depth_clip = lProgram == SHADOW_CASTER;
    Info.target_info.color_target_descriptions = &Target;
    Info.target_info.num_color_targets = 1;
    return GpuCreateGraphicsPipeline(pDevice, &Info);
}

static SDL_GPUTexture *CreateTexture(SDL_GPUDevice *pDevice, SDL_GPUTextureFormat Format, uint32 lWidth, uint32 lHeight)
{
    SDL_GPUTextureCreateInfo Info;
    SDL_zero(Info);
    Info.type = SDL_GPU_TEXTURETYPE_2D;
    Info.format = Format;
    Info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    Info.width = lWidth;
    Info.height = lHeight;
    Info.layer_count_or_depth = 1;
    Info.num_levels = 1;
    return SDL_CreateGPUTexture(pDevice, &Info);
}

void ShadowMapClose(SDL_GPUDevice *pDevice)
{
    if (!pDevice)
        return;
    for (uint32 i = 0; i != SHADOW_PROGRAM_COUNT; i++) {
        if (s_Gpu.apPipelines[i])
            SDL_ReleaseGPUGraphicsPipeline(pDevice, s_Gpu.apPipelines[i]);
        if (s_Gpu.apVertex[i])
            SDL_ReleaseGPUShader(pDevice, s_Gpu.apVertex[i]);
        if (s_Gpu.apFragment[i])
            SDL_ReleaseGPUShader(pDevice, s_Gpu.apFragment[i]);
    }
    if (s_Gpu.pDirect)
        SDL_ReleaseGPUGraphicsPipeline(pDevice, s_Gpu.pDirect);
    if (s_Gpu.pCarried)
        SDL_ReleaseGPUGraphicsPipeline(pDevice, s_Gpu.pCarried);
    for (uint32 i = 0; i != SHADOW_VERTEX_FORMATS; i++) {
        // The first is apPipelines'.
        if (i && s_Gpu.apReceivers[i])
            SDL_ReleaseGPUGraphicsPipeline(pDevice, s_Gpu.apReceivers[i]);
    }
    if (s_Gpu.pAtlas)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pAtlas);
    if (s_Gpu.pAtlasRow)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pAtlasRow);
    if (s_Gpu.pSoft)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pSoft);
    if (s_Gpu.pSoftRow)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pSoftRow);
    if (s_Gpu.pMask)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pMask);
    if (s_Gpu.pStatic)
        SDL_ReleaseGPUTexture(pDevice, s_Gpu.pStatic);
    if (s_Gpu.pPointSampler)
        SDL_ReleaseGPUSampler(pDevice, s_Gpu.pPointSampler);
    if (s_Gpu.pLinearSampler)
        SDL_ReleaseGPUSampler(pDevice, s_Gpu.pLinearSampler);
    SDL_zero(s_Gpu);
    // The next session counts its frames from 0 again (highlightsdl.cpp's
    // HighlightClose): this frame's casters and passes are not its.
    s_lFrame = 0xffffffff;
    s_lStaticFrame = 0xffffffff;
    s_lMaskFrame = 0xffffffff;
    s_lNrMeshes = 0;
    s_lNrReceivers = 0;
    s_lNrPasses = 0;
    s_lNrBatches = 0;
    s_lNrRequests = 0;
    s_bHaveCamera = false;
}

static bool ShadowViewTextures(SGpuSDL *pGpu)
{
    const SGpuViewSDL &View = GpuView();
    s_Gpu.pMask = CreateTexture(pGpu->pDevice, pGpu->ColorFormat, View.lWidth, View.lHeight);
    s_Gpu.pStatic = CreateTexture(pGpu->pDevice, pGpu->ColorFormat, View.lWidth, View.lHeight);
    s_Gpu.lViewWidth = View.lWidth;
    s_Gpu.lViewHeight = View.lHeight;
    s_lStaticFrame = 0xffffffff;
    s_lMaskFrame = 0xffffffff;
    return s_Gpu.pMask && s_Gpu.pStatic;
}

// The mask and static copy follow the picture's size. A size whose textures
// could not be created turns the shadows off until the picture changes size again.
static bool ShadowFollowView()
{
    if (s_Gpu.lViewWidth == GpuView().lWidth && s_Gpu.lViewHeight == GpuView().lHeight)
        return s_Gpu.pMask && s_Gpu.pStatic;
    if (s_Gpu.pMask)
        SDL_ReleaseGPUTexture(s_Gpu.pGpu->pDevice, s_Gpu.pMask);
    if (s_Gpu.pStatic)
        SDL_ReleaseGPUTexture(s_Gpu.pGpu->pDevice, s_Gpu.pStatic);
    return ShadowViewTextures(s_Gpu.pGpu);
}

static bool ShadowOpen(SGpuSDL *pGpu)
{
    if (s_Gpu.bOpen)
        return ShadowFollowView();
    if (s_Gpu.bFailed)
        return false;
    s_Gpu.bFailed = true;
    if (!pGpu || !pGpu->pDevice || !pGpu->bDepthSampler)
        return false;
    SDL_GPUDevice *pDevice = pGpu->pDevice;
    s_Gpu.pGpu = pGpu;
    SDL_GPUTextureFormat AtlasFormat = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
    if (!SDL_GPUTextureSupportsFormat(pDevice, AtlasFormat, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET))
        AtlasFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    bool bReady = SDL_GPUTextureSupportsFormat(pDevice, AtlasFormat, SDL_GPU_TEXTURETYPE_2D,
        SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    for (uint32 i = 0; bReady && i != SHADOW_PROGRAM_COUNT; i++) {
        const SShaderBlobSDL *pBlob = ShaderBlobSDL(s_apszPrograms[i]);
        if (!pBlob) {
            bReady = false;
            break;
        }
        s_Gpu.apVertex[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_VERTEX);
        s_Gpu.apFragment[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_FRAGMENT);
        bReady = s_Gpu.apVertex[i] && s_Gpu.apFragment[i];
        if (bReady) {
            s_Gpu.apPipelines[i] = CreatePipeline(pDevice, i, i == SHADOW_CASTER || i == SHADOW_SOFTEN ? AtlasFormat : pGpu->ColorFormat);
            bReady = s_Gpu.apPipelines[i] != 0;
        }
    }
    if (bReady) {
        s_Gpu.pAtlas = CreateTexture(pDevice, AtlasFormat, SHADOW_TILES_X * SHADOW_TILE_SIZE, SHADOW_TILES_Y * SHADOW_TILE_SIZE);
        const uint32 lSoftSize = SHADOW_TILE_SIZE / SHADOW_SOFTEN_SIZE;
        s_Gpu.pSoft = CreateTexture(pDevice, AtlasFormat, SHADOW_TILES_X * lSoftSize, SHADOW_TILES_Y * lSoftSize);
        bReady = ShadowViewTextures(pGpu) && s_Gpu.pAtlas && s_Gpu.pSoft;
        if (bReady) {
            s_Gpu.pSoftRow = CreateTexture(pDevice, AtlasFormat, SHADOW_TILES_X * lSoftSize, lSoftSize);
            s_Gpu.pAtlasRow = CreateTexture(pDevice, AtlasFormat, SHADOW_TILES_X * SHADOW_TILE_SIZE, SHADOW_TILE_SIZE);
            s_Gpu.pDirect = CreatePipeline(pDevice, SHADOW_MASK, pGpu->ColorFormat, true);
            s_Gpu.pCarried = CreatePipeline(pDevice, SHADOW_CASTER, AtlasFormat, false, DRAW_VERTEX_PC_MATERIAL);
            s_Gpu.apReceivers[DRAW_VERTEX_DEFAULT] = s_Gpu.apPipelines[SHADOW_RECEIVER];
            for (uint32 i = DRAW_VERTEX_DEFAULT + 1; i != SHADOW_VERTEX_FORMATS; i++)
                s_Gpu.apReceivers[i] = CreatePipeline(pDevice, SHADOW_RECEIVER, pGpu->ColorFormat, false, i);
        }
    }
    if (bReady) {
        SDL_GPUSamplerCreateInfo Info;
        GpuSamplerInfo(&Info, false, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
        s_Gpu.pPointSampler = SDL_CreateGPUSampler(pDevice, &Info);
        GpuSamplerInfo(&Info, true, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
        s_Gpu.pLinearSampler = SDL_CreateGPUSampler(pDevice, &Info);
        bReady = s_Gpu.pPointSampler && s_Gpu.pLinearSampler;
    }
    if (!bReady) {
        SDL_Log("character shadows: %s", SDL_GetError());
        ShadowMapClose(pDevice);
        s_Gpu.bFailed = true;
        return false;
    }
    s_Gpu.bOpen = true;
    return true;
}

bool ShadowMapReady(SDrawListSDL *pList)
{
    return Settings().lShadowDetail != SHADOW_DETAIL_NONE && ShadowOpen(pList->pGpu);
}

bool ShadowMapClaimCamera(SDrawListSDL *pList, const float *pRootToClip, const float *pCameraPosition, const uint32 *pViewport)
{
    if (Settings().lShadowDetail == SHADOW_DETAIL_NONE || s_bRecordingSuspended)
        return false;
    NewFrame(pList);
    // Another view's camera (the picture-in-picture): its characters cast
    // no shadows there.
    if (s_bHaveCamera)
        return SDL_memcmp(s_RootToClip, pRootToClip, sizeof(s_RootToClip)) == 0;
    s_bHaveCamera = true;
    SDL_memcpy(s_RootToClip, pRootToClip, sizeof(s_RootToClip));
    SDL_memcpy(s_CameraPosition, pCameraPosition, sizeof(s_CameraPosition));
    SDL_memcpy(s_Viewport, pViewport, sizeof(s_Viewport));
    return true;
}

void ShadowMapRecordMesh(SDrawListSDL *pList, const SShadowMeshSDL &Mesh, const float *pRootToClip, const float *pCameraPosition,
    const uint32 *pViewport)
{
    if (!Mesh.pKey || !Mesh.lCount || !ShadowMapClaimCamera(pList, pRootToClip, pCameraPosition, pViewport) || s_lNrMeshes == SHADOW_MAX_MESHES)
        return;
    s_aMeshes[s_lNrMeshes++] = Mesh;
}

void ShadowMapRecordReceiver(SDrawListSDL *pList, uint32 lFirstCall, const float *pObjectToRoot, uint32 lPairs)
{
    NewFrame(pList);
    for (uint32 i = lFirstCall; i < pList->lNrCalls && s_lNrReceivers != SHADOW_MAX_RECEIVERS; i++) {
        const SDrawCallSDL *pCall = &pList->pCalls[i];
        if (pCall->State.bBlend || !pCall->State.bDepthWrite || pCall->State.lPrimitive != DRAW_TRIANGLES || !pCall->lCount ||
            pCall->State.lVertexFormat >= SHADOW_VERTEX_FORMATS)
            continue;
        SReceiverMeshSDL *pMesh = &s_aReceivers[s_lNrReceivers++];
        pMesh->lPairs = lPairs;
        SDL_memcpy(pMesh->ObjectToRoot, pObjectToRoot, sizeof(pMesh->ObjectToRoot));
        pMesh->pVertexBuffer = pCall->pVertexBuffer;
        pMesh->pIndexBuffer = pCall->pIndexBuffer;
        pMesh->bIndexed = pCall->bIndexed;
        pMesh->bIndex16 = pCall->bIndex16;
        pMesh->lVertexFormat = pCall->State.lVertexFormat;
        pMesh->lFirstVertex = pCall->lFirstVertex;
        pMesh->lFirstIndex = pCall->lFirstIndex;
        pMesh->lCount = pCall->lCount;
        pMesh->lUniforms = pCall->lUniforms;
    }
}

SDL_GPUTexture *ShadowMapStaticTarget(SDrawListSDL *pList, const float *pRootToClip, bool bKeep)
{
    if (!pRootToClip || (Settings().lShadowDetail == SHADOW_DETAIL_NONE && !bKeep) || !PcLightingActive() || !ShadowOpen(pList->pGpu))
        return pList->pGpu->pTempTarget;
    s_lStaticFrame = pList->pGpu->lFrame;
    SDL_memcpy(s_StaticRootToClip, pRootToClip, sizeof(s_StaticRootToClip));
    return s_Gpu.pStatic;
}

void ShadowMapSuspendRecording(bool bSuspend)
{
    s_bRecordingSuspended = bSuspend;
}

bool ShadowMapRecordingSuspended()
{
    return s_bRecordingSuspended;
}

// A small first batch only occupies the first row. Keep the 512 x 512 tiles,
// but avoid clearing and storing the other three rows.
static bool OneRow(const SShadowBatchSDL *pBatch)
{
    return s_Gpu.pAtlasRow && s_Gpu.pSoftRow && pBatch->lEnd <= SHADOW_TILES_X;
}

// The setting may change between the recording and the passes, which know.
static bool SoftBatch(const SShadowBatchSDL *pBatch)
{
    return s_aPasses[pBatch->lFirst].Mask.Shadow[2] > 0.0f;
}

// The batch's tiles, softened into their quarter-size ones.
static void SoftenTiles(SDL_GPUCommandBuffer *pCommands, const SShadowBatchSDL *pBatch, SDL_GPUTexture *pAtlas, SDL_GPUTexture *pSoft)
{
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = pSoft;
    // The mask pass samples only the batch's own tiles.
    Color.load_op = SDL_GPU_LOADOP_DONT_CARE;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    SDL_BindGPUGraphicsPipeline(pRenderPass, s_Gpu.apPipelines[SHADOW_SOFTEN]);
    SDL_GPUTextureSamplerBinding Sampler;
    Sampler.texture = pAtlas;
    Sampler.sampler = s_Gpu.pPointSampler;
    SDL_BindGPUFragmentSamplers(pRenderPass, 0, &Sampler, 1);
    for (uint32 p = pBatch->lFirst; p != pBatch->lEnd; p++) {
        const int lSize = SHADOW_TILE_SIZE / SHADOW_SOFTEN_SIZE;
        const SDL_Rect Scissor = { static_cast<int>(s_aPasses[p].lTile % SHADOW_TILES_X) * lSize,
            static_cast<int>(s_aPasses[p].lTile / SHADOW_TILES_X) * lSize, lSize, lSize };
        SDL_SetGPUScissor(pRenderPass, &Scissor);
        SDL_DrawGPUPrimitives(pRenderPass, 3, 1, 0, 0);
    }
    SDL_EndGPURenderPass(pRenderPass);
}

// One flush's pairs: every caster into its tile.
static void RunTiles(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    const SShadowBatchSDL *pBatch = static_cast<const SShadowBatchSDL *>(pData);
    SDrawListSDL *pList = s_aPasses[pBatch->lFirst].pList;
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    SDL_GPUTexture *pAtlas = OneRow(pBatch) ? s_Gpu.pAtlasRow : s_Gpu.pAtlas;
    Color.texture = pAtlas;
    // Each batch's tiles are read before the next one's are drawn. Only the
    // mask needs to survive across batches.
    Color.load_op = SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    Color.clear_color.r = EMPTY_NEAR;
    Color.clear_color.g = -EMPTY_FAR;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    // The draw list's buffers and the uncut program, or a carried mesh's.
    SDL_GPUBuffer *pBoundVertices = 0;
    SDL_GPUTexture *pBoundTexture = 0;
    for (uint32 p = pBatch->lFirst; p != pBatch->lEnd; p++) {
        const SShadowPassSDL *pPass = &s_aPasses[p];
        // The caster's tile.
        SDL_GPUViewport Viewport;
        SDL_zero(Viewport);
        Viewport.x = static_cast<float>((pPass->lTile % SHADOW_TILES_X) * SHADOW_TILE_SIZE);
        Viewport.y = static_cast<float>((pPass->lTile / SHADOW_TILES_X) * SHADOW_TILE_SIZE);
        Viewport.w = static_cast<float>(SHADOW_TILE_SIZE);
        Viewport.h = static_cast<float>(SHADOW_TILE_SIZE);
        Viewport.max_depth = 1.0f;
        SDL_SetGPUViewport(pRenderPass, &Viewport);
        SDL_Rect Scissor;
        Scissor.x = static_cast<int>(Viewport.x);
        Scissor.y = static_cast<int>(Viewport.y);
        Scissor.w = SHADOW_TILE_SIZE;
        Scissor.h = SHADOW_TILE_SIZE;
        SDL_SetGPUScissor(pRenderPass, &Scissor);
        for (uint32 m = 0; m != pPass->lNrMeshes; m++) {
            const SShadowMeshSDL *pMesh = &s_aMeshes[pPass->lFirstMesh + m];
            if (pMesh->pVertexBuffer && !s_Gpu.pCarried)
                continue;
            SDL_GPUBufferBinding Vertices;
            Vertices.buffer = pMesh->pVertexBuffer ? pMesh->pVertexBuffer : pList->pVertexBuffer;
            Vertices.offset = 0;
            if (Vertices.buffer != pBoundVertices) {
                pBoundVertices = Vertices.buffer;
                SDL_BindGPUGraphicsPipeline(pRenderPass, pMesh->pVertexBuffer ? s_Gpu.pCarried : s_Gpu.apPipelines[SHADOW_CASTER]);
                SDL_BindGPUVertexBuffers(pRenderPass, 0, &Vertices, 1);
                pBoundTexture = 0;
            }
            SDL_GPUBufferBinding Indices;
            Indices.buffer = pMesh->pVertexBuffer ? pMesh->pIndexBuffer : pList->pIndexBuffer;
            Indices.offset = 0;
            SDL_BindGPUIndexBuffer(pRenderPass, &Indices, pMesh->pVertexBuffer ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_GPUTextureSamplerBinding Cut;
            Cut.texture = pMesh->pTexture ? pMesh->pTexture : pList->pWhiteTexture;
            Cut.sampler = pMesh->pTexture ? pMesh->pSampler : s_Gpu.pPointSampler;
            if (Cut.texture != pBoundTexture) {
                pBoundTexture = Cut.texture;
                SDL_BindGPUFragmentSamplers(pRenderPass, 0, &Cut, 1);
            }
            SCasterUniformsSDL Uniforms;
            SDL_zero(Uniforms);
            mmmul44(Uniforms.ObjectToLight, pMesh->ObjectToRoot, pPass->RootToLight);
            Uniforms.CasterDepth[0] = pPass->fCasterDepth;
            Uniforms.CasterDepth[1] = pMesh->pTexture ? 1.0f : 0.0f;
            Uniforms.CasterDepth[2] = pMesh->vScroll[0];
            Uniforms.CasterDepth[3] = pMesh->vScroll[1];
            SDL_PushGPUVertexUniformData(pCommands, 0, &Uniforms, sizeof(Uniforms));
            SDL_DrawGPUIndexedPrimitives(pRenderPass, pMesh->lCount, 1, pMesh->lFirstIndex, static_cast<Sint32>(pMesh->lFirstVertex), 0);
        }
    }
    SDL_EndGPURenderPass(pRenderPass);
    if (SoftBatch(pBatch))
        SoftenTiles(pCommands, pBatch, pAtlas, OneRow(pBatch) ? s_Gpu.pSoftRow : s_Gpu.pSoft);
}

// A pair's shadow on each of its receivers.
static void DrawReceivers(SDL_GPURenderPass *pRenderPass, SDL_GPUCommandBuffer *pCommands, const SShadowPassSDL *pPass, SMaskUniformsSDL *pMask)
{
    const SDrawListSDL *pList = pPass->pList;
    SReceiverUniformsSDL Uniforms;
    SDL_zero(Uniforms);
    SDL_memcpy(Uniforms.RootToLight, pPass->RootToLight, sizeof(Uniforms.RootToLight));
    SDL_memcpy(Uniforms.Light, pPass->Light, sizeof(Uniforms.Light));
    SDL_memcpy(Uniforms.Cone, pPass->Cone, sizeof(Uniforms.Cone));
    SDL_memcpy(Uniforms.Eye, pMask->Camera, 3 * sizeof(float));
    Uniforms.Terms[0] = pPass->fRangeScale;
    pMask->Light[3] = DRAW_DEPTH_TOLERANCE;
    pMask->LightAxis[1] = pList->pGpu->pMsaaDepth ? 1.0f : 0.0f;
    SDL_SetGPUScissor(pRenderPass, &pPass->MaskRect);
    uint32 lFormat = SHADOW_VERTEX_FORMATS;
    SDL_GPUBuffer *pVertices = 0;
    for (uint32 i = 0; i != s_lNrReceivers; i++) {
        const SReceiverMeshSDL *pMesh = &s_aReceivers[i];
        if (!(pMesh->lPairs & pPass->lReceivers))
            continue;
        SDL_GPUGraphicsPipeline *pPipeline = s_Gpu.apReceivers[pMesh->lVertexFormat];
        if (!pPipeline)
            continue;
        const bool bNewFormat = pMesh->lVertexFormat != lFormat;
        if (bNewFormat) {
            lFormat = pMesh->lVertexFormat;
            SDL_BindGPUGraphicsPipeline(pRenderPass, pPipeline);
            Uniforms.Terms[1] = lFormat == DRAW_VERTEX_PC_MATERIAL ? 1.0f : (lFormat == DRAW_VERTEX_WORLD ? 2.0f : 0.0f);
            pMask->LightAxis[0] = lFormat == DRAW_VERTEX_DEFAULT ? 1.0f : 0.0f;
            SDL_PushGPUFragmentUniformData(pCommands, 0, pMask, sizeof(*pMask));
        }
        SDL_GPUBufferBinding Binding;
        Binding.offset = 0;
        Binding.buffer = pMesh->pVertexBuffer ? pMesh->pVertexBuffer : pList->pVertexBuffer;
        if (bNewFormat || Binding.buffer != pVertices) {
            pVertices = Binding.buffer;
            SDL_BindGPUVertexBuffers(pRenderPass, 0, &Binding, 1);
        }
        const SDrawUniformsSDL &Drawn = pList->pUniforms[pMesh->lUniforms];
        SDL_memcpy(Uniforms.ObjectToClip, Drawn.ObjectToClip, sizeof(Uniforms.ObjectToClip));
        SDL_memcpy(Uniforms.ObjectToRoot, pMesh->ObjectToRoot, sizeof(Uniforms.ObjectToRoot));
        // A material without fog keeps its shadow whole.
        const float fFog = pList->pFragmentUniforms[pMesh->lUniforms].FogColor[3];
        Uniforms.Fog[0] = Drawn.FogDepth[0] * fFog;
        Uniforms.Fog[1] = Drawn.FogDepth[1] * fFog;
        Uniforms.Eye[3] = Drawn.FogDepth[3];
        SDL_PushGPUVertexUniformData(pCommands, 0, &Uniforms, sizeof(Uniforms));
        if (pMesh->bIndexed) {
            Binding.buffer = pMesh->pIndexBuffer ? pMesh->pIndexBuffer : pList->pIndexBuffer;
            SDL_BindGPUIndexBuffer(pRenderPass, &Binding, pMesh->bIndex16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_DrawGPUIndexedPrimitives(pRenderPass, pMesh->lCount, 1, pMesh->lFirstIndex, static_cast<Sint32>(pMesh->lFirstVertex), 0);
        } else {
            SDL_DrawGPUPrimitives(pRenderPass, pMesh->lCount, 1, pMesh->lFirstVertex, 0);
        }
    }
}

// Every shadow of a flush into the mask.
static void RunMask(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    const SShadowBatchSDL *pBatch = static_cast<const SShadowBatchSDL *>(pData);
    uint32 lNrBands = 0;
    for (uint32 p = pBatch->lFirst; p != pBatch->lEnd; p++)
        lNrBands += s_aPasses[p].lNrBands;
    if (!lNrBands)
        return;
    const bool bOneRow = OneRow(pBatch);
    SDL_GPUTexture *pAtlas = bOneRow ? s_Gpu.pAtlasRow : s_Gpu.pAtlas;
    SDL_GPUTexture *pSoft = bOneRow ? s_Gpu.pSoftRow : s_Gpu.pSoft;
    const bool bSoft = SoftBatch(pBatch);
    // A single shadow with no projected or earlier shadows has no MAX
    // blend to do. Apply it directly in its scissor bands. RunApply skips
    // an empty mask, and overlapping casters still share the normal mask.
    const bool bReceivers = s_aPasses[pBatch->lFirst].lReceivers != 0;
    const bool bDirect = s_Gpu.pDirect && !bReceivers && s_lNrPasses == 1 && !s_bApplyWholeView && !s_bMaskCleared && !s_bKeepMask &&
        SDL_memcmp(s_Viewport, s_ApplyViewport, sizeof(s_Viewport)) == 0;
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = bDirect ? s_Gpu.pGpu->pColorTarget : s_Gpu.pMask;
    Color.load_op = bDirect || s_bMaskCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    if (!bDirect)
        s_bMaskCleared = true;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    if (!bReceivers)
        SDL_BindGPUGraphicsPipeline(pRenderPass, bDirect ? s_Gpu.pDirect : s_Gpu.apPipelines[SHADOW_MASK]);
    SDL_GPUTextureSamplerBinding Samplers[4];
    Samplers[0].texture = s_Gpu.pGpu->pDepthTarget;
    Samplers[0].sampler = s_Gpu.pPointSampler;
    Samplers[1].texture = pAtlas;
    Samplers[1].sampler = s_Gpu.pPointSampler;
    Samplers[2].texture = s_Gpu.pStatic;
    Samplers[2].sampler = s_Gpu.pPointSampler;
    // Hard shadows do not read it.
    Samplers[3].texture = bSoft ? pSoft : pAtlas;
    Samplers[3].sampler = bSoft ? s_Gpu.pLinearSampler : s_Gpu.pPointSampler;
    SDL_BindGPUFragmentSamplers(pRenderPass, 0, Samplers, 4);
    for (uint32 p = pBatch->lFirst; p != pBatch->lEnd; p++) {
        const SShadowPassSDL *pPass = &s_aPasses[p];
        SMaskUniformsSDL Mask = pPass->Mask;
        if (bOneRow) {
            Mask.Tile[3] = 1.0f;
            Mask.AtlasSize[1] = 1.0f / SHADOW_TILE_SIZE;
            Mask.Soft[1] *= SHADOW_TILES_Y;
        }
        if (bReceivers) {
            if (pPass->lNrBands)
                DrawReceivers(pRenderPass, pCommands, pPass, &Mask);
            continue;
        }
        SDL_PushGPUFragmentUniformData(pCommands, 0, &Mask, sizeof(Mask));
        for (uint32 b = 0; b != pPass->lNrBands; b++) {
            SDL_SetGPUScissor(pRenderPass, &pPass->aBands[b]);
            SDL_DrawGPUPrimitives(pRenderPass, 3, 1, 0, 0);
        }
    }
    SDL_EndGPURenderPass(pRenderPass);
}

// What a caster's meshes take up, seen from his light.
struct SCasterBoundsSDL {
    // Left, bottom, right and top of his own meshes, and of everything he
    // carries with them.
    float Own[4];
    float All[4];
    // Their depths along the light, from the caster centre's.
    float fNearest;
    float fFarthest;
    // His lowest point's height.
    float fLowest;
    bool bClipped;
};

static void GrowBounds(float *pBounds, float x, float y)
{
    pBounds[0] = SDL_min(pBounds[0], x);
    pBounds[1] = SDL_min(pBounds[1], y);
    pBounds[2] = SDL_max(pBounds[2], x);
    pBounds[3] = SDL_max(pBounds[3], y);
}

// The bounds of the caster's projected vertices with the caster shader's
// transform. Beside a light, where the near plane cuts the caster, they are
// the whole picture. False if no vertex is in front of the light: the caster
// then keeps its bounding sphere's cone.
static bool CasterBounds(const SDrawListSDL *pList, uint32 lFirstMesh, uint32 lNrMeshes, const float *pRootToLight, float fCasterDepth,
    SCasterBoundsSDL *pBounds)
{
    pBounds->fNearest = DEPTH_NONE;
    pBounds->fFarthest = -DEPTH_NONE;
    pBounds->fLowest = DEPTH_NONE;
    pBounds->bClipped = false;
    for (uint32 c = 0; c != 4; c++)
        pBounds->Own[c] = pBounds->All[c] = c < 2 ? DEPTH_NONE : -DEPTH_NONE;
    for (uint32 m = 0; m != lNrMeshes; m++) {
        const SShadowMeshSDL *pMesh = &s_aMeshes[lFirstMesh + m];
        // The vertices, or the corners of a box around them.
        SDrawVertexSDL aCorners[8];
        const SDrawVertexSDL *pVertex = aCorners;
        uint32 lNrVertices = 8;
        if (!pMesh->pVertexBuffer) {
            if (pMesh->lFirstVertex + pMesh->lNrVertices > pList->lNrVertices)
                return false;
            pVertex = pList->pVertices + pMesh->lFirstVertex;
            lNrVertices = pMesh->lNrVertices;
        }
        for (uint32 v = 0; pMesh->pVertexBuffer && v != 8; v++) {
            for (uint32 c = 0; c != 3; c++)
                aCorners[v].Position[c] = ((v >> c) & 1) ? pMesh->vHigh[c] : pMesh->vLow[c];
            aCorners[v].Position[3] = 1.0f;
        }
        float M[16];
        mmmul44(M, pMesh->ObjectToRoot, pRootToLight);
        const float *O = pMesh->ObjectToRoot;
        // Kept apart while they grow.
        float Bounds[4] = { DEPTH_NONE, DEPTH_NONE, -DEPTH_NONE, -DEPTH_NONE };
        float fNearest = DEPTH_NONE;
        float fFarthest = -DEPTH_NONE;
        float fLowest = DEPTH_NONE;
        for (uint32 v = 0; v != lNrVertices; v++, pVertex++) {
            const float *p = pVertex->Position;
            fLowest = SDL_min(fLowest, p[0] * O[1] + p[1] * O[5] + p[2] * O[9] + p[3] * O[13]);
            const float w = p[0] * M[3] + p[1] * M[7] + p[2] * M[11] + p[3] * M[15];
            if (!(w > CASTER_NEAR)) {
                pBounds->bClipped = true;
                continue;
            }
            GrowBounds(Bounds, (p[0] * M[0] + p[1] * M[4] + p[2] * M[8] + p[3] * M[12]) / w,
                (p[0] * M[1] + p[1] * M[5] + p[2] * M[9] + p[3] * M[13]) / w);
            fNearest = SDL_min(fNearest, w - fCasterDepth);
            fFarthest = SDL_max(fFarthest, w - fCasterDepth);
        }
        pBounds->fNearest = SDL_min(pBounds->fNearest, fNearest);
        pBounds->fFarthest = SDL_max(pBounds->fFarthest, fFarthest);
        if (fNearest > fFarthest)
            continue;
        GrowBounds(pBounds->All, Bounds[0], Bounds[1]);
        GrowBounds(pBounds->All, Bounds[2], Bounds[3]);
        if (pMesh->bCarried)
            continue;
        GrowBounds(pBounds->Own, Bounds[0], Bounds[1]);
        GrowBounds(pBounds->Own, Bounds[2], Bounds[3]);
        pBounds->fLowest = SDL_min(pBounds->fLowest, fLowest);
    }
    if (pBounds->bClipped) {
        // The triangles the near plane cuts can reach any way from the light.
        for (uint32 c = 0; c != 4; c++)
            pBounds->Own[c] = pBounds->All[c] = c < 2 ? -FRAME_MAX : FRAME_MAX;
        pBounds->fNearest = SDL_min(pBounds->fNearest, CASTER_NEAR - fCasterDepth);
    }
    return pBounds->fNearest <= pBounds->fFarthest && pBounds->Own[0] <= pBounds->Own[2];
}

// One component of a root point in the light's clip space.
static float LightClip(const float *pRoot, const float *pRootToLight, uint32 lComponent)
{
    return pRoot[0] * pRootToLight[lComponent] + pRoot[1] * pRootToLight[4 + lComponent] + pRoot[2] * pRootToLight[8 + lComponent] +
        pRootToLight[12 + lComponent];
}

// The boxes of ten of the caster's bones, as the light sees them: what the PC
// frames the silhouette with (PC 0x46fc80, called at 0x4b4e42; the PS2's
// ZBoneModifyBase::CalcShadowProjectPlane reads the same ten). They stand well
// clear of the skin, so the tile is wider than the meshes and its soft edge as
// wide as the PC's. pBounds grows by them, and by the middle of the picture.
static void AddBoneBounds(ZLNKOBJ *pLnkObj, const float *mCaster, const float *pCaster, const float *pRootToLight, float *pBounds)
{
    static const uint8 s_aBoneIds[] = { HEAD, LEFT_TOE, RIGHT_TOE, LEFT_FOOT, RIGHT_FOOT, PELVIS, RIGHT_HAND, LEFT_HAND, RIGHT_UPPER_ARM,
        LEFT_UPPER_ARM };
    const ZBoneModifyBase *pBoneModify = pLnkObj->GetBoneModifier();
    const ZBone *pBones = pBoneModify->GetBones(pLnkObj);
    const SBoneDefinition *pDefinitions = pLnkObj->GetBoneDefinitions();
    if (!pBones || !pDefinitions)
        return;
    for (uint32 c = 0; c != 2; c++) {
        pBounds[c] = SDL_min(pBounds[c], 0.0f);
        pBounds[2 + c] = SDL_max(pBounds[2 + c], 0.0f);
    }
    for (uint32 i = 0; i != SDL_arraysize(s_aBoneIds); i++) {
        const int32 lBone = pLnkObj->GetBoneNrFromId(s_aBoneIds[i]);
        if (lBone < 0 || static_cast<uint32>(lBone) >= pBoneModify->NumActiveBones())
            continue;
        const ZBone *pBone = pBones + lBone;
        const SBoneDefinition *pDefinition = pDefinitions + lBone;
        for (uint32 lCorner = 0; lCorner != 8; lCorner++) {
            float vBone[3];
            for (uint32 c = 0; c != 3; c++)
                vBone[c] = pDefinition->Center[c] + ((lCorner >> c) & 1 ? pDefinition->Size[c] : -pDefinition->Size[c]);
            float vObject[3];
            for (uint32 c = 0; c != 3; c++)
                vObject[c] = pBone->_Pos[c] + vBone[0] * pBone->_Mat[6 + c] + vBone[1] * pBone->_Mat[3 + c] + vBone[2] * pBone->_Mat[c];
            float vRoot[3];
            for (uint32 c = 0; c != 3; c++)
                vRoot[c] = pCaster[c] + vObject[0] * mCaster[6 + c] + vObject[1] * mCaster[3 + c] + vObject[2] * mCaster[c];
            const float w = LightClip(vRoot, pRootToLight, 3);
            if (!(w > 1.0f))
                continue;
            for (uint32 c = 0; c != 2; c++) {
                const float f = LightClip(vRoot, pRootToLight, c) / w;
                pBounds[c] = SDL_min(pBounds[c], f);
                pBounds[2 + c] = SDL_max(pBounds[2 + c], f);
            }
        }
    }
}

// Narrows the caster's clip space to the tile that holds pFrame on each axis,
// and the meshes' bounds with the border their soft edge needs. pMeshes goes
// out with that border: the part of the tile a shadow can cover. pHalf gets
// the tile's half widths, pShare the part of each that pFrame takes.
static void FitTile(float *pRootToLight, const float *pFrame, float *pMeshes, float *pHalf, float *pShare)
{
    for (uint32 c = 0; c != 2; c++) {
        float fLow = SDL_max(pFrame[c], -FRAME_MAX);
        float fHigh = SDL_min(pFrame[2 + c], FRAME_MAX);
        // The border of the widest tile this can come to.
        const float fBorder = SDL_max(fHigh - fLow, 0.02f) * SHADOW_TILE_BORDER / (SHADOW_TILE_SIZE - 2 * SHADOW_TILE_BORDER);
        pMeshes[c] = SDL_max(pMeshes[c], fLow) - fBorder;
        pMeshes[2 + c] = SDL_min(pMeshes[2 + c], fHigh) + fBorder;
        const float fFrame = fHigh - fLow;
        fLow = SDL_min(fLow, pMeshes[c]);
        fHigh = SDL_max(fHigh, pMeshes[2 + c]);
        const float fCentre = 0.5f * (fLow + fHigh);
        pHalf[c] = 0.5f * (fHigh - fLow);
        pShare[c] = fFrame / (fHigh - fLow);
        for (uint32 r = 0; r != 4; r++)
            pRootToLight[r * 4 + c] = (pRootToLight[r * 4 + c] - fCentre * pRootToLight[r * 4 + 3]) / pHalf[c];
    }
}

// A homogeneous root point (w 0 for a direction) in the camera's clip space.
static void RootToClip(double *pClip, const double *pRoot)
{
    for (uint32 c = 0; c != 4; c++) {
        pClip[c] = 0.0;
        for (uint32 r = 0; r != 4; r++)
            pClip[c] += pRoot[r] * static_cast<double>(s_RootToClip[r * 4 + c]);
    }
}

// A point of the projected frustum, kept homogeneous (x, y and w of the clip
// space, w above 0) so that points just in front of the camera, far outside
// the target, keep their precision.
struct SClipPoint2SDL {
    double x;
    double y;
    double w;
};

// The sign of the turn a, b, c in the picture (positive anticlockwise, y up).
static double Turn(const SClipPoint2SDL &a, const SClipPoint2SDL &b, const SClipPoint2SDL &c)
{
    return a.x * (b.y * c.w - b.w * c.y) - a.y * (b.x * c.w - b.w * c.x) + a.w * (b.x * c.y - b.y * c.x);
}

static bool PointBefore(const SClipPoint2SDL &a, const SClipPoint2SDL &b)
{
    const double dX = a.x * b.w - b.x * a.w;
    return dX < 0.0 || (dX == 0.0 && a.y * b.w < b.y * a.w);
}

// The convex hull of the points (monotone chain), anticlockwise; returns its
// size.
static uint32 ConvexHull(SClipPoint2SDL *pPoints, uint32 lCount, SClipPoint2SDL *pHull)
{
    for (uint32 i = 1; i < lCount; i++) {
        const SClipPoint2SDL Point = pPoints[i];
        uint32 j = i;
        for (; j && PointBefore(Point, pPoints[j - 1]); j--)
            pPoints[j] = pPoints[j - 1];
        pPoints[j] = Point;
    }
    if (lCount < 3) {
        for (uint32 i = 0; i != lCount; i++)
            pHull[i] = pPoints[i];
        return lCount;
    }
    uint32 lSize = 0;
    for (uint32 i = 0; i != lCount; i++) {
        while (lSize >= 2 && Turn(pHull[lSize - 2], pHull[lSize - 1], pPoints[i]) <= 0.0)
            lSize--;
        pHull[lSize++] = pPoints[i];
    }
    const uint32 lLower = lSize + 1;
    for (uint32 i = lCount - 1; i-- != 0;) {
        while (lSize >= lLower && Turn(pHull[lSize - 2], pHull[lSize - 1], pPoints[i]) <= 0.0)
            lSize--;
        pHull[lSize++] = pPoints[i];
    }
    return lSize - 1;
}

// The target pixels PSMask can shade for a pair: the light's frustum through
// the caster's tile (|x|, |y| < w in the light's clip space) between the
// distances dNear and dFar along the light (dFar 0: no end), clipped in front
// of the camera and projected. A pixel whose root position lies outside
// returns 0, which the MAX blend leaves as it was. pRect bounds it; the bands
// split pRect into rows, each as wide as the projection is within it (a
// long shadow crosses the picture diagonally). False when the frustum is out
// of sight.
static bool ShadowScreenRect(const float *vLight, const float *vAxis, const float *vSide, const float *vUp, float fTan, double dNear,
    double dFar, const float *pBounds, const SDL_Rect *pView, SDL_Rect *pRect, SDL_Rect *pBands, uint32 *pNrBands)
{
    // Corners 0-3 at dNear, 4-7 at dFar (or the edges' directions).
    double aCorners[8][4];
    for (uint32 i = 0; i != 4; i++) {
        const double dX = pBounds[(i & 1) ? 2 : 0] * fTan;
        const double dY = pBounds[(i & 2) ? 3 : 1] * fTan;
        double Root[4];
        double Direction[3];
        for (uint32 c = 0; c != 3; c++)
            Direction[c] = vAxis[c] + dX * vSide[c] + dY * vUp[c];
        for (uint32 c = 0; c != 3; c++)
            Root[c] = vLight[c] + dNear * Direction[c];
        Root[3] = 1.0;
        RootToClip(aCorners[i], Root);
        for (uint32 c = 0; c != 3; c++)
            Root[c] = dFar > 0.0 ? vLight[c] + dFar * Direction[c] : Direction[c];
        Root[3] = dFar > 0.0 ? 1.0 : 0.0;
        RootToClip(aCorners[4 + i], Root);
    }
    static const uint8 s_aEdges[12][2] = { { 0, 1 }, { 1, 3 }, { 3, 2 }, { 2, 0 }, { 4, 5 }, { 5, 7 }, { 7, 6 }, { 6, 4 }, { 0, 4 }, { 1, 5 },
        { 2, 6 }, { 3, 7 } };
    // Clip space w above this is in front of the camera; nearer than its near
    // plane projects outside the target and is clamped.
    const double MIN_W = 1e-3;
    // The clipped frustum's corners: those in front, and where its edges
    // cross MIN_W.
    SClipPoint2SDL aPoints[8 + 12];
    uint32 lNrPoints = 0;
    for (uint32 i = 0; i != 8; i++) {
        if (aCorners[i][3] >= MIN_W) {
            SClipPoint2SDL Point = { aCorners[i][0], aCorners[i][1], aCorners[i][3] };
            aPoints[lNrPoints++] = Point;
        }
    }
    for (uint32 e = 0; e != 12; e++) {
        const double *a = aCorners[s_aEdges[e][0]];
        const double *b = aCorners[s_aEdges[e][1]];
        const double dA = a[3] - MIN_W;
        const double dB = b[3] - MIN_W;
        if ((dA < 0.0) == (dB < 0.0))
            continue;
        const double t = dA / (dA - dB);
        SClipPoint2SDL Point = { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, MIN_W };
        aPoints[lNrPoints++] = Point;
    }
    if (!lNrPoints)
        return false;
    // RootAt in shadowmap.hlsl, the other way: pixel x = (ndc x + 1) / 2 x
    // width, y = (1 - ndc y) / 2 x height.
    const double dWidth = static_cast<double>(GpuView().lWidth);
    const double dHeight = static_cast<double>(GpuView().lHeight);
    auto PixelX = [&](double dX, double dW) { return SDL_clamp((dX / dW + 1.0) * 0.5 * dWidth, -1.0, dWidth + 1.0); };
    auto PixelY = [&](double dY, double dW) { return SDL_clamp((1.0 - dY / dW) * 0.5 * dHeight, -1.0, dHeight + 1.0); };
    double dLeft = DEPTH_NONE;
    double dTop = DEPTH_NONE;
    double dRight = -DEPTH_NONE;
    double dBottom = -DEPTH_NONE;
    for (uint32 i = 0; i != lNrPoints; i++) {
        const double dX = PixelX(aPoints[i].x, aPoints[i].w);
        const double dY = PixelY(aPoints[i].y, aPoints[i].w);
        dLeft = SDL_min(dLeft, dX);
        dRight = SDL_max(dRight, dX);
        dTop = SDL_min(dTop, dY);
        dBottom = SDL_max(dBottom, dY);
    }
    // Whole pixels around it, and a margin for rounding.
    const int32 lMargin = 2;
    const int32 lLeft = SDL_max(static_cast<int32>(SDL_floor(dLeft)) - lMargin, pView->x);
    const int32 lTop = SDL_max(static_cast<int32>(SDL_floor(dTop)) - lMargin, pView->y);
    const int32 lRight = SDL_min(static_cast<int32>(SDL_ceil(dRight)) + lMargin, pView->x + pView->w);
    const int32 lBottom = SDL_min(static_cast<int32>(SDL_ceil(dBottom)) + lMargin, pView->y + pView->h);
    if (lRight <= lLeft || lBottom <= lTop)
        return false;
    pRect->x = lLeft;
    pRect->y = lTop;
    pRect->w = lRight - lLeft;
    pRect->h = lBottom - lTop;
    // The bands: for each, the projection's x range between the band's top
    // and bottom edges (its corners within, and where its outline crosses
    // them).
    SClipPoint2SDL aHull[8 + 12 + 1];
    const uint32 lNrHull = ConvexHull(aPoints, lNrPoints, aHull);
    const uint32 lNrBands = SDL_clamp(static_cast<uint32>(pRect->h) / SHADOW_BAND_MIN_HEIGHT, 1u, static_cast<uint32>(SHADOW_MAX_BANDS));
    const int32 lBandHeight = (pRect->h + static_cast<int32>(lNrBands) - 1) / static_cast<int32>(lNrBands);
    *pNrBands = 0;
    for (int32 lY0 = pRect->y; lY0 < pRect->y + pRect->h; lY0 += lBandHeight) {
        const int32 lY1 = SDL_min(lY0 + lBandHeight, pRect->y + pRect->h);
        // The band's edges in the clip space's y (up).
        const double dYTop = 1.0 - 2.0 * static_cast<double>(lY0) / dHeight;
        const double dYBottom = 1.0 - 2.0 * static_cast<double>(lY1) / dHeight;
        double dMin = DEPTH_NONE;
        double dMax = -DEPTH_NONE;
        for (uint32 i = 0; i != lNrHull; i++) {
            const SClipPoint2SDL &a = aHull[i];
            if (a.y <= dYTop * a.w && a.y >= dYBottom * a.w) {
                dMin = SDL_min(dMin, PixelX(a.x, a.w));
                dMax = SDL_max(dMax, PixelX(a.x, a.w));
            }
            if (lNrHull < 2)
                continue;
            const SClipPoint2SDL &b = aHull[(i + 1) % lNrHull];
            const double adLines[2] = { dYTop, dYBottom };
            for (uint32 k = 0; k != 2; k++) {
                const double dA = a.y - adLines[k] * a.w;
                const double dB = b.y - adLines[k] * b.w;
                if ((dA < 0.0) == (dB < 0.0))
                    continue;
                const double t = dA / (dA - dB);
                const double dX = PixelX(a.x + (b.x - a.x) * t, a.w + (b.w - a.w) * t);
                dMin = SDL_min(dMin, dX);
                dMax = SDL_max(dMax, dX);
            }
        }
        if (dMin > dMax)
            continue;
        const int32 lX0 = SDL_max(static_cast<int32>(SDL_floor(dMin)) - lMargin, pRect->x);
        const int32 lX1 = SDL_min(static_cast<int32>(SDL_ceil(dMax)) + lMargin, pRect->x + pRect->w);
        if (lX1 <= lX0)
            continue;
        SDL_Rect *pBand = &pBands[(*pNrBands)++];
        pBand->x = lX0;
        pBand->y = lY0;
        pBand->w = lX1 - lX0;
        pBand->h = lY1 - lY0;
    }
    return *pNrBands != 0;
}

static void UniteRect(SDL_Rect *pUnion, const SDL_Rect *pRect)
{
    if (pUnion->w <= 0 || pUnion->h <= 0) {
        *pUnion = *pRect;
        return;
    }
    const int32 lRight = SDL_max(pUnion->x + pUnion->w, pRect->x + pRect->w);
    const int32 lBottom = SDL_max(pUnion->y + pUnion->h, pRect->y + pRect->h);
    pUnion->x = SDL_min(pUnion->x, pRect->x);
    pUnion->y = SDL_min(pUnion->y, pRect->y);
    pUnion->w = lRight - pUnion->x;
    pUnion->h = lBottom - pUnion->y;
}

void ShadowMapDraw(SDrawListSDL *pList, const ZBaseGeom *pLight, const ZBaseGeom *pCaster, const void *pCasterKey, float fAlpha, uint32 lReceivers)
{
    if (Settings().lShadowDetail == SHADOW_DETAIL_NONE || !pLight || !pCaster || !pCasterKey)
        return;
    NewFrame(pList);
    if (s_lNrRequests == SHADOW_TILES)
        return;
    SShadowRequestSDL *pRequest = &s_aRequests[s_lNrRequests++];
    pRequest->pLight = pLight;
    pRequest->pCaster = pCaster;
    pRequest->pKey = pCasterKey;
    pRequest->fAlpha = fAlpha;
    pRequest->lReceivers = lReceivers;
}

// One pair: the caster's tile and its shadow in the mask.
static void DrawPair(SDrawListSDL *pList, const SShadowRequestSDL &Request, uint32 lRecordedMeshes)
{
    const ZBaseGeom *pLight = Request.pLight;
    const ZBaseGeom *pCaster = Request.pCaster;
    if (s_lNrPasses == SHADOW_TILES || !s_bHaveCamera)
        return;
    // The caster's meshes this frame, gathered into one run.
    uint32 lFirst = s_lNrMeshes;
    uint32 lCount = 0;
    for (uint32 i = 0; i != lRecordedMeshes && s_lNrMeshes + lCount < SHADOW_MAX_MESHES; i++) {
        if (s_aMeshes[i].pKey != Request.pKey)
            continue;
        s_aMeshes[lFirst + lCount] = s_aMeshes[i];
        lCount++;
    }
    if (!lCount)
        return;
    // Fade with the caster's distance from the camera, as HandleShadows ranks
    // the pairs.
    const bool bPcLighting = PcLightingActive();
    ZLNKOBJ *pLnkObj = static_cast<ZLNKOBJ *>(pCaster->GetGeom());
    float fCameraFade = 1.0f;
    bool bCrisp = false;
    if (pLnkObj && pLnkObj->GetBoneModifier()) {
        const float fDistance = pLnkObj->GetBoneModifier()->GetDistanceFromCamera();
        const float fStart = bPcLighting ? PC_FADE_START : FADE_START;
        const float fEnd = bPcLighting ? PC_FADE_END : FADE_END;
        fCameraFade = SDL_clamp((fEnd - fDistance) / (fEnd - fStart), 0.0f, 1.0f);
        bCrisp = bPcLighting && fDistance > PC_CRISP_DISTANCE;
    }
    if (fCameraFade <= 0.0f)
        return;
    // The caster's bounds and the light.
    float m0[9];
    float p0[3];
    pCaster->GetRootTM(m0, p0);
    float vCentre[3];
    const float *pCen = pCaster->Cen();
    for (uint32 c = 0; c != 3; c++)
        vCentre[c] = p0[c] + pCen[0] * m0[6 + c] + pCen[1] * m0[3 + c] + pCen[2] * m0[c];
    const float *pSize = pCaster->Size();
    float fRadius = SDL_sqrtf(pSize[0] * pSize[0] + pSize[1] * pSize[1] + pSize[2] * pSize[2]);
    fRadius = fRadius > MIN_CASTER_RADIUS ? fRadius : MIN_CASTER_RADIUS;
    float mLight[9];
    float vLight[3];
    pLight->GetRootTM(mLight, vLight);
    const SPrimLightOmni *pPrimLight = static_cast<const SPrimLightOmni *>(ResolvePrim(pLight->GetPrimHandle()));
    if (!pPrimLight)
        return;
    const uint32 lType = pPrimLight->lLightType;
    const bool bDirectional = lType == LIGHTTYPE_ENVIRONMENT || lType == LIGHTTYPE_ENVIRONMENT_DIRECTIONAL;
    if (bDirectional) {
        for (uint32 c = 0; c != 3; c++)
            vLight[c] = vCentre[c] - (bPcLighting ? PC_DIRECTIONAL_DISTANCE : DIRECTIONAL_DISTANCE) * mLight[c];
    }
    float vAxis[3] = { vCentre[0] - vLight[0], vCentre[1] - vLight[1], vCentre[2] - vLight[2] };
    const float fDistance = SDL_sqrtf(RenderDot3(vAxis, vAxis));
    if (fDistance < 1.0f)
        return;
    RenderNormalize3(vAxis);
    float vUp[3] = { 0.0f, 1.0f, 0.0f };
    if (SDL_fabsf(vAxis[1]) > 0.99f) {
        vUp[0] = 1.0f;
        vUp[1] = 0.0f;
    }
    float vSide[3];
    RenderCross3(vSide, vAxis, vUp);
    RenderNormalize3(vSide);
    float vUp2[3];
    RenderCross3(vUp2, vSide, vAxis);
    const float fReach = SDL_max(fDistance, fRadius * CASTER_CONE_RADII);
    const float fTan = fRadius / SDL_sqrtf(fReach * fReach - fRadius * fRadius);
    SShadowPassSDL *pPass = &s_aPasses[s_lNrPasses];
    SDL_zerop(pPass);
    pPass->pList = pList;
    pPass->pLight = pLight;
    pPass->pCaster = pCaster;
    pPass->lTile = s_lNrPasses;
    pPass->lFirstMesh = lFirst;
    pPass->lNrMeshes = lCount;
    pPass->fCasterDepth = fDistance;
    // Root to the light's clip space: x and y over the caster's cone (FitTile
    // narrows it), z half the distance past CASTER_NEAR (inside the depth
    // range), w the distance along the axis.
    float *M = pPass->RootToLight;
    for (uint32 r = 0; r != 3; r++) {
        M[r * 4 + 0] = vSide[r] / fTan;
        M[r * 4 + 1] = vUp2[r] / fTan;
        M[r * 4 + 2] = 0.5f * vAxis[r];
        M[r * 4 + 3] = vAxis[r];
    }
    M[12] = -RenderDot3(vLight, vSide) / fTan;
    M[13] = -RenderDot3(vLight, vUp2) / fTan;
    M[14] = -0.5f * (RenderDot3(vLight, vAxis) + CASTER_NEAR);
    M[15] = -RenderDot3(vLight, vAxis);
    SMaskUniformsSDL *pMask = &pPass->Mask;
    if (!RenderInvert44(pMask->ClipToRoot, s_RootToClip))
        return;
    const SGpuViewSDL &View = GpuView();
    pMask->Target[0] = static_cast<float>(View.lWidth);
    pMask->Target[1] = static_cast<float>(View.lHeight);
    pMask->Target[2] = 1.0f / static_cast<float>(View.lWidth);
    pMask->Target[3] = 1.0f / static_cast<float>(View.lHeight);
    const float fAtlasWidth = static_cast<float>(SHADOW_TILES_X * SHADOW_TILE_SIZE);
    const float fAtlasHeight = static_cast<float>(SHADOW_TILES_Y * SHADOW_TILE_SIZE);
    pMask->Tile[0] = static_cast<float>((pPass->lTile % SHADOW_TILES_X) * SHADOW_TILE_SIZE) / fAtlasWidth;
    pMask->Tile[1] = static_cast<float>((pPass->lTile / SHADOW_TILES_X) * SHADOW_TILE_SIZE) / fAtlasHeight;
    pMask->Tile[2] = static_cast<float>(SHADOW_TILE_SIZE) / fAtlasWidth;
    pMask->Tile[3] = static_cast<float>(SHADOW_TILE_SIZE) / fAtlasHeight;
    for (uint32 c = 0; c != 3; c++) {
        pMask->Light[c] = vLight[c];
        pMask->LightAxis[c] = vAxis[c];
        pMask->Camera[c] = s_CameraPosition[c];
    }
    pMask->Light[3] = bDirectional ? 1.0f : 0.0f;
    pMask->LightAxis[3] = fDistance;
    // With pc_lighting the PC's drop shadow: the light record's static shadow
    // colour is the light left in the shadow (PC 0x4b5672 packs it as
    // g_vDropShadowColor with the alpha min(4.24 x strength, 255), which is
    // 255 for a strong pair; ShadowDrop_VS20 in Standard20.fx takes
    // (1 - colour) x alpha), where the PS2's shadows are a grey half.
    float fStrength = DROP_STRENGTH;
    pMask->Color[0] = 1.0f;
    pMask->Color[1] = 1.0f;
    pMask->Color[2] = 1.0f;
    pMask->Color[3] = 0.0f;
    if (PcLightingActive()) {
        pMask->Color[3] = s_lStaticFrame == pList->pGpu->lFrame && SDL_memcmp(s_StaticRootToClip, s_RootToClip, sizeof(s_RootToClip)) == 0 ? 1.0f : 0.0f;
        const uint32 lColor = pPrimLight->lStaticShadowColor;
        fStrength = 1.0f;
        pMask->Color[0] = 1.0f - static_cast<float>((lColor >> 16) & 0xff) / 255.0f;
        pMask->Color[1] = 1.0f - static_cast<float>((lColor >> 8) & 0xff) / 255.0f;
        pMask->Color[2] = 1.0f - static_cast<float>(lColor & 0xff) / 255.0f;
    }
    pMask->Shadow[0] = fStrength * (bPcLighting ? Request.fAlpha : fCameraFade);
    pMask->Shadow[1] = DEPTH_BIAS;
    pMask->Shadow[2] = Settings().bSoftShadows ? 1.0f : 0.0f;
    // The PC's characters shade themselves in their lamps' own passes.
    pMask->Shadow[3] = Settings().bSelfShadows && !LightsPcEnvironment() ? SELF_STRENGTH / fStrength : 0.0f;
    if (!bDirectional && lType < LIGHTTYPE_ENVIRONMENT && pPrimLight->fFarRange > pPrimLight->fNearRange) {
        pMask->Fade[0] = pPrimLight->fNearRange;
        pMask->Fade[1] = pPrimLight->fFarRange;
    }
    pPass->lReceivers = Request.lReceivers;
    if (Request.lReceivers) {
        // v4LightAttributes, and what m44WorldLightClipProj puts in w: the
        // distance in front of a cone's or a square lamp's own plane.
        SDL_memcpy(pPass->Light, vLight, sizeof(vLight));
        pPass->Light[3] = 1.0f;
        pPass->Cone[3] = 1.0f;
        if (!bDirectional) {
            const float fNear2 = pPrimLight->fNearRange * pPrimLight->fNearRange;
            pPass->fRangeScale = 1.0f / SDL_max(pPrimLight->fFarRange * pPrimLight->fFarRange - fNear2, 1.0f);
            pPass->Light[3] = 1.0f + fNear2 * pPass->fRangeScale;
            if (lType != LIGHTTYPE_SPOT) {
                SDL_memcpy(pPass->Cone, mLight, 3 * sizeof(float));
                pPass->Cone[3] = -RenderDot3(mLight, vLight);
            }
        }
    }
    // PC's ShadowDrop_VS20 does not fade drop shadows by distance behind the
    // caster (only by the light's NearRange..FarRange above).
    pMask->Fade[2] = bPcLighting ? 0.0f : SHADOW_LENGTH;
    pMask->Fade[3] = fRadius;
    pMask->AtlasSize[0] = 1.0f / fAtlasWidth;
    pMask->AtlasSize[1] = 1.0f / fAtlasHeight;
    // Where the shadow can fall: from the caster's nearest depth (PSMask
    // shades nothing in front of it) to the PS2's shadow length past its
    // farthest, or the light's range, or without end.
    SDL_Rect ViewRect;
    GpuScissorRect(static_cast<int32>(s_Viewport[0]), static_cast<int32>(s_Viewport[1]), static_cast<int32>(s_Viewport[2]),
        static_cast<int32>(s_Viewport[3]), true, &ViewRect);
    SCasterBoundsSDL Bounds;
    const bool bBounds = CasterBounds(pList, lFirst, lCount, M, fDistance, &Bounds);
    float aHalf[2] = { 1.0f, 1.0f };
    pPass->vShare[0] = pPass->vShare[1] = 1.0f;
    if (bBounds) {
        if (bPcLighting && pLnkObj && pLnkObj->GetBoneModifier())
            AddBoneBounds(pLnkObj, m0, p0, M, Bounds.Own);
        FitTile(M, Bounds.Own, Bounds.All, aHalf, pPass->vShare);
    }
    SDL_memcpy(pMask->RootToLight, M, sizeof(pMask->RootToLight));
    // The rings keep their size on the caster whatever his tile's.
    for (uint32 c = 0; c != 2; c++)
        pMask->Soft[c] = SOFT_RADIUS_TEXELS / (static_cast<float>(SHADOW_TILE_SIZE) * aHalf[c]) * pMask->Tile[2 + c];
    pMask->Soft[2] = bCrisp ? 1.0f : 0.0f;
    pMask->Soft[3] = bBounds ? Bounds.fLowest + SOLE_HEIGHT : -DEPTH_NONE;
    bool bInSight = true;
    if (bBounds) {
        double dNear = SDL_max(fDistance + Bounds.fNearest - RANGE_MARGIN - RANGE_MARGIN_SCALE * (fDistance + SDL_fabsf(Bounds.fNearest)), 1.0f);
        if (Request.lReceivers)
            dNear = SDL_max(fDistance - PC_SHADOW_START, 1.0f);
        double dFar = 0.0;
        if (pMask->Fade[2] > 0.0f)
            dFar = fDistance + Bounds.fFarthest + pMask->Fade[2];
        // A receiver's vertices take the range past its end between them.
        if (pMask->Fade[1] > pMask->Fade[0] && !Request.lReceivers)
            dFar = dFar > 0.0 ? SDL_min(dFar, static_cast<double>(pMask->Fade[1])) : pMask->Fade[1];
        if (dFar > 0.0)
            dFar += RANGE_MARGIN + RANGE_MARGIN_SCALE * dFar;
        pMask->AtlasSize[2] = static_cast<float>(dNear);
        pMask->AtlasSize[3] = static_cast<float>(dFar);
        bInSight = (dFar <= 0.0 || dFar > dNear) &&
            ShadowScreenRect(vLight, vAxis, vSide, vUp2, fTan, dNear, dFar, Bounds.All, &ViewRect, &pPass->MaskRect, pPass->aBands, &pPass->lNrBands);
    } else {
        pPass->MaskRect = ViewRect;
        pPass->aBands[0] = ViewRect;
        pPass->lNrBands = 1;
    }
    if (!bInSight || pPass->MaskRect.w <= 0 || pPass->MaskRect.h <= 0) {
        // The lamp still lights him, with his shadow on himself.
        if (!CharacterLampListed(pLight, pCaster))
            return;
        pPass->lNrBands = 0;
    } else {
        UniteRect(&s_ApplyRect, &pPass->MaskRect);
    }
    s_lNrMeshes += lCount;
    s_lNrPasses++;
}

// The lamps of the characters among a flush's pairs, each with its tile.
static void DrawLamps(SDrawListSDL *pList, const SShadowBatchSDL *pBatch)
{
    const ZBaseGeom *pLight;
    const ZBaseGeom *pCaster;
    ZGeomDrawEntry *pEntry;
    for (uint32 l = 0; CharacterLamp(l, &pLight, &pCaster, &pEntry); l++) {
        const SShadowPassSDL *pPass = 0;
        for (uint32 p = pBatch ? pBatch->lFirst : 0; pBatch && p != pBatch->lEnd; p++) {
            if (s_aPasses[p].pLight == pLight && s_aPasses[p].pCaster == pCaster)
                pPass = &s_aPasses[p];
        }
        if (!pPass) {
            LayerDrawLamp(pList, pLight, pCaster, pEntry, 0);
            continue;
        }
        const bool bOneRow = OneRow(pBatch);
        float Tile[4];
        SDL_memcpy(Tile, pPass->Mask.Tile, sizeof(Tile));
        if (bOneRow)
            Tile[3] = 1.0f;
        SLampTileSDL Lamp;
        Lamp.pAtlas = bOneRow ? s_Gpu.pAtlasRow : s_Gpu.pAtlas;
        Lamp.fCasterDepth = pPass->fCasterDepth;
        const float *M = pPass->RootToLight;
        for (uint32 r = 0; r != 4; r++) {
            Lamp.RootToTile[0][r] = (Tile[0] + 0.5f * Tile[2]) * M[r * 4 + 3] + 0.5f * Tile[2] * M[r * 4 + 0];
            Lamp.RootToTile[1][r] = (Tile[1] + 0.5f * Tile[3]) * M[r * 4 + 3] - 0.5f * Tile[3] * M[r * 4 + 1];
            Lamp.RootToTile[2][r] = M[r * 4 + 3];
        }
        const float vHalfTexel[2] = { 0.5f / static_cast<float>(SHADOW_TILES_X * SHADOW_TILE_SIZE),
            0.5f / static_cast<float>((bOneRow ? 1 : SHADOW_TILES_Y) * SHADOW_TILE_SIZE) };
        for (uint32 c = 0; c != 2; c++) {
            Lamp.vTile[c] = Tile[c] + vHalfTexel[c];
            Lamp.vTile[2 + c] = Tile[c] + Tile[2 + c] - vHalfTexel[c];
            Lamp.vPcTile[c] = pPass->vShare[c] * Tile[2 + c];
        }
        LayerDrawLamp(pList, pLight, pCaster, pEntry, &Lamp);
    }
}

static void RunApply(void *pData, SDL_GPUCommandBuffer *pCommands)
{
    (void)pData;
    if (!s_bMaskCleared)
        return;
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = s_Gpu.pGpu->pColorTarget;
    Color.load_op = SDL_GPU_LOADOP_LOAD;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_Rect Scissor;
    GpuScissorRect(static_cast<int32>(s_ApplyViewport[0]), static_cast<int32>(s_ApplyViewport[1]), static_cast<int32>(s_ApplyViewport[2]),
        static_cast<int32>(s_ApplyViewport[3]), true, &Scissor);
    // The mask is 0, and the picture multiplied by 1, outside what the
    // shadows went into.
    if (!s_bApplyWholeView) {
        SDL_Rect Shadows;
        if (!SDL_GetRectIntersection(&Scissor, &s_ApplyRect, &Shadows))
            return;
        Scissor = Shadows;
    }
    if (Scissor.w <= 0 || Scissor.h <= 0)
        return;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return;
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    SDL_BindGPUGraphicsPipeline(pRenderPass, s_Gpu.apPipelines[SHADOW_APPLY]);
    SDL_GPUTextureSamplerBinding Sampler;
    Sampler.texture = s_Gpu.pMask;
    Sampler.sampler = s_Gpu.pPointSampler;
    SDL_BindGPUFragmentSamplers(pRenderPass, 0, &Sampler, 1);
    SDL_DrawGPUPrimitives(pRenderPass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pRenderPass);
}

SDL_GPURenderPass *ShadowMapBeginMask(SDL_GPUCommandBuffer *pCommands, const uint32 *pViewport)
{
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = s_Gpu.pMask;
    Color.load_op = s_bMaskCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    s_bMaskCleared = true;
    SDL_GPURenderPass *pRenderPass = SDL_BeginGPURenderPass(pCommands, &Color, 1, 0);
    if (!pRenderPass)
        return 0;
    SDL_Rect Scissor;
    GpuScissorRect(static_cast<int32>(pViewport[0]), static_cast<int32>(pViewport[1]), static_cast<int32>(pViewport[2]),
        static_cast<int32>(pViewport[3]), true, &Scissor);
    SDL_SetGPUScissor(pRenderPass, &Scissor);
    return pRenderPass;
}

void ShadowMapKeySources(SDrawListSDL *pList, const float *pRootToClip, SDL_GPUTexture **ppStatic, SDL_GPUTexture **ppMask)
{
    const uint32 lFrame = pList->pGpu->lFrame;
    const bool bStatic = s_lStaticFrame == lFrame && SDL_memcmp(s_StaticRootToClip, pRootToClip, sizeof(s_StaticRootToClip)) == 0;
    const bool bMask = s_lMaskFrame == lFrame && SDL_memcmp(s_MaskRootToClip, pRootToClip, sizeof(s_MaskRootToClip)) == 0;
    *ppStatic = bStatic ? s_Gpu.pStatic : 0;
    *ppMask = bMask ? s_Gpu.pMask : 0;
}

bool ShadowMapMaskDrawn()
{
    return s_bMaskCleared;
}

void ShadowMapFlush(SDrawListSDL *pList, const float *pRootToClip, const uint32 *pViewport, bool bKeepMask)
{
    const bool bCamera = s_lFrame == pList->pGpu->lFrame && s_bHaveCamera && SDL_memcmp(pRootToClip, s_RootToClip, sizeof(s_RootToClip)) == 0;
    const bool bPairs = bCamera && s_lNrRequests;
    // The PC's projected static shadows on characters go into the same mask
    // (staticprojectionsdl.cpp), as the PC draws them into its shadow buffer.
    const bool bProjections = StaticProjectionPending(pList, pRootToClip);
    if (!bPairs && !bProjections) {
        if (bCamera)
            DrawLamps(pList, 0);
        return;
    }
    if (!ShadowOpen(pList->pGpu))
        return;
    NewFrame(pList);
    if (s_lNrPasses == 0) {
        s_bMaskCleared = false;
        SDL_zero(s_ApplyRect);
        s_bApplyWholeView = false;
        s_bKeepMask = false;
    }
    s_bKeepMask = s_bKeepMask || bKeepMask;
    SShadowBatchSDL *pBatch = 0;
    if (bPairs) {
        const uint32 lRecordedMeshes = s_lNrMeshes;
        const uint32 lFirst = s_lNrPasses;
        for (uint32 i = 0; i != s_lNrRequests; i++)
            DrawPair(pList, s_aRequests[i], lRecordedMeshes);
        if (s_lNrPasses != lFirst && s_lNrBatches != SHADOW_TILES) {
            pBatch = &s_aBatches[s_lNrBatches++];
            pBatch->lFirst = lFirst;
            pBatch->lEnd = s_lNrPasses;
            DrawListAddPass(pList, RunTiles, pBatch, pList->pGpu->pColorTarget, false, false);
            // A later batch waits until the first one's tiles are read.
            if (pBatch == s_aBatches)
                DrawListRunFirst(pList);
        }
    }
    s_lNrRequests = 0;
    // The PC adds the lamps' light before it multiplies the shadows in.
    if (bCamera)
        DrawLamps(pList, pBatch);
    if (pBatch)
        DrawListAddPass(pList, RunMask, pBatch, pList->pGpu->pColorTarget, false);
    const bool bProjected = bProjections && StaticProjectionFlush(pList, pRootToClip);
    s_bApplyWholeView = s_bApplyWholeView || bProjected;
    SDL_memcpy(s_ApplyViewport, pViewport, sizeof(s_ApplyViewport));
    if (pBatch || bProjected) {
        s_lMaskFrame = pList->pGpu->lFrame;
        SDL_memcpy(s_MaskRootToClip, pRootToClip, sizeof(s_MaskRootToClip));
        DrawListAddPass(pList, RunApply, 0, pList->pGpu->pColorTarget, false);
    }
}
