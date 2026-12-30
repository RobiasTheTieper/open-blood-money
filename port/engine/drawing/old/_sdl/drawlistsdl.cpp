#include <stddef.h>
#include "engine/drawing/old/_sdl/drawlistsdl.h"
#include "engine/drawing/old/_sdl/shaderssdl.h"
#include "engine/drawing/old/_sdl/enhancesdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/drawing/old/_sdl/pipelineseedsdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/debug/_sdl/tracesdl.h"

#if defined(OB_TILE_METAL)
#include "engine/drawing/old/_sdl/tilemetal.h"
#endif

static const float GS_ALPHA_ONE = 128.0f;
static const uint32 WHITE_PIXEL = 0xffffffff;

static SDL_GPUBuffer *CreateBuffer(SDL_GPUDevice *pDevice, SDL_GPUBufferUsageFlags Usage, uint32 lSize)
{
    SDL_GPUBufferCreateInfo Info;
    SDL_zero(Info);
    Info.usage = Usage;
    Info.size = lSize;
    return SDL_CreateGPUBuffer(pDevice, &Info);
}

static SDL_GPUSamplerAddressMode GpuAddressMode(uint32 lMode)
{
    if (lMode == DRAW_ADDR_CLAMP)
        return SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    if (lMode == DRAW_ADDR_MIRROR)
        return SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT;
    return SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
}

static SDL_GPUSampler *CreateSampler(SDL_GPUDevice *pDevice, bool bLinear, uint32 lAddrU, uint32 lAddrV)
{
    SDL_GPUSamplerCreateInfo Info;
    GpuSamplerInfo(&Info, bLinear, GpuAddressMode(lAddrU));
    // Generated mip chains blend between levels (trilinear); the PS2's own
    // chains pick the nearest level, as the GS does with MMIN 4.
    Info.mipmap_mode = Settings().bMipmaps ? SDL_GPU_SAMPLERMIPMAPMODE_LINEAR : SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    Info.address_mode_v = GpuAddressMode(lAddrV);
    Info.max_lod = 16.0f;
    // The launcher's anisotropic filtering applies to the linear samplers; the
    // GS has none, so 1 (the default) keeps the PS2's look.
    if (bLinear && Settings().lAnisotropy > 1) {
        Info.enable_anisotropy = true;
        Info.max_anisotropy = static_cast<float>(Settings().lAnisotropy);
    }
    return SDL_CreateGPUSampler(pDevice, &Info);
}

static SDL_GPUTexture *CreateWhiteTexture(SDL_GPUDevice *pDevice)
{
    SDL_GPUTexture *pTexture = GpuCreateTexture2D(pDevice, 1, 1, 1);
    SDL_GPUTransferBuffer *pTransfer = pTexture ? GpuCreateUploadBuffer(pDevice, &WHITE_PIXEL, sizeof(WHITE_PIXEL)) : 0;
    if (!pTransfer)
        return pTexture;
    SDL_GPUCommandBuffer *pCommands = SDL_AcquireGPUCommandBuffer(pDevice);
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCommands);
    GpuUploadTextureLevel(pCopy, pTransfer, 0, pTexture, 0, 0, 1, 1);
    SDL_EndGPUCopyPass(pCopy);
    SDL_SubmitGPUCommandBuffer(pCommands);
    SDL_ReleaseGPUTransferBuffer(pDevice, pTransfer);
    return pTexture;
}

// The vertex and index storage for lMaxVertices and lMaxIndices.
static bool AllocateGeometry(SDrawListSDL *pList)
{
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    pList->pVertices = static_cast<SDrawVertexSDL *>(SDL_malloc(pList->lMaxVertices * sizeof(SDrawVertexSDL)));
    pList->pIndices = static_cast<uint32 *>(SDL_malloc(pList->lMaxIndices * sizeof(uint32)));
    pList->pVertexBuffer = CreateBuffer(pDevice, SDL_GPU_BUFFERUSAGE_VERTEX, pList->lMaxVertices * sizeof(SDrawVertexSDL));
    pList->pIndexBuffer = CreateBuffer(pDevice, SDL_GPU_BUFFERUSAGE_INDEX, pList->lMaxIndices * sizeof(uint32));
    SDL_GPUTransferBufferCreateInfo TransferInfo;
    SDL_zero(TransferInfo);
    TransferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    TransferInfo.size = pList->lMaxVertices * sizeof(SDrawVertexSDL) + pList->lMaxIndices * sizeof(uint32);
    pList->pTransfer = SDL_CreateGPUTransferBuffer(pDevice, &TransferInfo);
    return pList->pVertices && pList->pIndices && pList->pVertexBuffer && pList->pIndexBuffer && pList->pTransfer;
}

static void ReleaseGeometry(SDrawListSDL *pList)
{
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    if (pList->pVertexBuffer)
        SDL_ReleaseGPUBuffer(pDevice, pList->pVertexBuffer);
    if (pList->pIndexBuffer)
        SDL_ReleaseGPUBuffer(pDevice, pList->pIndexBuffer);
    if (pList->pTransfer)
        SDL_ReleaseGPUTransferBuffer(pDevice, pList->pTransfer);
    SDL_free(pList->pVertices);
    SDL_free(pList->pIndices);
    pList->pVertexBuffer = 0;
    pList->pIndexBuffer = 0;
    pList->pTransfer = 0;
    pList->pVertices = 0;
    pList->pIndices = 0;
}

// A frame that ran out of vertices or indices dropped its later draws; the
// next frame gets twice the room. The disc's frames stay within the first size.
static void GrowGeometry(SDrawListSDL *pList)
{
    if (pList->lMaxVertices >= DRAWLIST_MAX_VERTICES * DRAWLIST_GROWTH)
        return;
    // Drain in-flight frames so the old buffers and any deferred Vulkan
    // destroys are reclaimed before allocating doubled geometry buffers.
    SDL_WaitForGPUIdle(pList->pGpu->pDevice);
    ReleaseGeometry(pList);
    pList->lMaxVertices *= 2;
    pList->lMaxIndices *= 2;
    SDL_Log("draw list: out of room; now %u vertices and %u indices a frame", pList->lMaxVertices, pList->lMaxIndices);
    if (!AllocateGeometry(pList)) {
        SDL_Log("draw list: %s; back to %u vertices", SDL_GetError(), static_cast<uint32>(DRAWLIST_MAX_VERTICES));
        ReleaseGeometry(pList);
        pList->lMaxVertices = DRAWLIST_MAX_VERTICES;
        pList->lMaxIndices = DRAWLIST_MAX_INDICES;
        AllocateGeometry(pList);
    }
}

static void PrewarmPipelines(SDrawListSDL *pList);

static bool CreateMsaaPipelines(SDrawListSDL *list)
{
    SGpuSDL *gpu = list->pGpu;
    SDL_GPUColorTargetDescription color = {};
    color.format = gpu->ColorFormat;
    SDL_GPUGraphicsPipelineCreateInfo seed = {};
    const uint8 colorShader = ShaderIndexSDL("msaacolor");
    const uint8 depthShader = ShaderIndexSDL("msaadepth");
    if (!list->apVertexShaders[colorShader] || !list->apFragmentShaders[colorShader] ||
        !list->apVertexShaders[depthShader] || !list->apFragmentShaders[depthShader])
        return false;
    seed.vertex_shader = list->apVertexShaders[colorShader];
    seed.fragment_shader = list->apFragmentShaders[colorShader];
    seed.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    seed.multisample_state.sample_count = gpu->Samples;
    seed.target_info.num_color_targets = 1;
    seed.target_info.color_target_descriptions = &color;
    list->pSeedColor = GpuCreateGraphicsPipeline(gpu->pDevice, &seed);

    SDL_GPUGraphicsPipelineCreateInfo resolve = {};
    resolve.vertex_shader = list->apVertexShaders[depthShader];
    resolve.fragment_shader = list->apFragmentShaders[depthShader];
    resolve.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    resolve.target_info.has_depth_stencil_target = true;
    resolve.target_info.depth_stencil_format = gpu->DepthFormat;
    resolve.depth_stencil_state.enable_depth_test = true;
    resolve.depth_stencil_state.enable_depth_write = true;
    resolve.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    list->pResolveDepth = GpuCreateGraphicsPipeline(gpu->pDevice, &resolve);
    return list->pSeedColor && list->pResolveDepth;
}

bool DrawListOpen(SDrawListSDL *pList, SGpuSDL *pGpu)
{
    SDL_zerop(pList);
    pList->pGpu = pGpu;
    SDL_GPUDevice *pDevice = pGpu->pDevice;
    pList->lMaxVertices = DRAWLIST_MAX_VERTICES;
    pList->lMaxIndices = DRAWLIST_MAX_INDICES;
    AllocateGeometry(pList);
    pList->pCalls = static_cast<SDrawCallSDL *>(SDL_malloc(DRAWLIST_MAX_CALLS * sizeof(SDrawCallSDL)));
    pList->pUniforms = static_cast<SDrawUniformsSDL *>(SDL_malloc(DRAWLIST_MAX_UNIFORMS * sizeof(SDrawUniformsSDL)));
    pList->pFragmentUniforms = static_cast<SFragmentUniformsSDL *>(SDL_malloc(DRAWLIST_MAX_UNIFORMS * sizeof(SFragmentUniformsSDL)));
    pList->pTextureUploads = static_cast<STextureUploadsSDL *>(SDL_calloc(1, sizeof(STextureUploadsSDL)));
    pList->pBufferUploads = static_cast<SBufferUploadsSDL *>(SDL_calloc(1, sizeof(SBufferUploadsSDL)));
    MeshRetireInto(pList->pBufferUploads);
    for (uint32 i = 0; i != g_lNrShaderBlobs && i != SDL_arraysize(pList->apVertexShaders); i++) {
        const SShaderBlobSDL *pBlob = &g_aShaderBlobs[i];
        const bool msaa = SDL_strcmp(pBlob->pszName, "msaacolor") == 0 || SDL_strcmp(pBlob->pszName, "msaadepth") == 0;
        if (msaa && !pGpu->pMsaaColor)
            continue;
        pList->apVertexShaders[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_VERTEX);
        pList->apFragmentShaders[i] = ShaderCreateSDL(pDevice, pBlob, SDL_GPU_SHADERSTAGE_FRAGMENT);
        pList->apNoAlphaTestShaders[i] = ShaderCreateFragmentVariantSDL(pDevice, pBlob, "NO_ALPHA_TEST");
        if (!msaa && (!pList->apVertexShaders[i] || !pList->apFragmentShaders[i])) {
            SDL_Log("shader %s: %s", pBlob->pszName, SDL_GetError());
            return false;
        }
    }
    if (const SShaderBlobSDL *pMaterial = ShaderBlobSDL("pcmaterial")) {
        pList->pBumpSpecular = ShaderCreateFragmentVariantSDL(pDevice, pMaterial, "BUMP_SPECULAR");
        pList->pBumpSpecularReflection = ShaderCreateFragmentVariantSDL(pDevice, pMaterial, "BUMP_SPECULAR_REFLECTION");
    }
#if defined(OB_TILE_METAL)
    if (!pGpu->pMsaaColor && (SDL_GetGPUShaderFormats(pDevice) & SDL_GPU_SHADERFORMAT_MSL)) {
        const char *const apNames[] = { "shadow", "shadowmerge", "water", "general", "pcmaterial" };
        pList->bTileSupported = true;
        for (const char *pszName : apNames) {
            const uint8 lShader = ShaderIndexSDL(pszName);
            SShaderBlobSDL Variant = g_aShaderBlobs[lShader];
            Variant.pszFragmentMSL = s_szTilesMetal;
            pList->apTileShaders[lShader] = ShaderCreateSDL(pDevice, &Variant, SDL_GPU_SHADERSTAGE_FRAGMENT);
            if (!pList->apTileShaders[lShader]) {
                pList->bTileSupported = false;
                SDL_Log("Metal tile shader %s unavailable: %s", pszName, SDL_GetError());
                break;
            }
        }
    }
#endif
    if (pGpu->pMsaaColor && !CreateMsaaPipelines(pList)) {
        SDL_Log("MSAA pipelines unavailable, anti-aliasing off: %s", SDL_GetError());
        SDL_ReleaseGPUTexture(pDevice, pGpu->pMsaaColor);
        SDL_ReleaseGPUTexture(pDevice, pGpu->pMsaaDepth);
        pGpu->pMsaaColor = pGpu->pMsaaDepth = 0;
        pGpu->Samples = SDL_GPU_SAMPLECOUNT_1;
    }
    pList->pWhiteTexture = CreateWhiteTexture(pDevice);
    for (uint32 lAddrU = 0; lAddrU != DRAW_ADDR_COUNT; lAddrU++) {
        for (uint32 lAddrV = 0; lAddrV != DRAW_ADDR_COUNT; lAddrV++) {
            for (uint32 lLinear = 0; lLinear != 2; lLinear++) {
                pList->apSamplers[DrawSamplerMode(lLinear != 0, lAddrU, lAddrV)] = CreateSampler(pDevice, lLinear != 0, lAddrU, lAddrV);
            }
        }
    }
    DrawListReset(pList);
    PrewarmPipelines(pList);
    return pList->pVertexBuffer && pList->pIndexBuffer && pList->pTransfer;
}

void DrawListClose(SDrawListSDL *pList)
{
    SDL_GPUDevice *pDevice = pList->pGpu ? pList->pGpu->pDevice : 0;
    if (!pDevice)
        return;
    for (uint32 i = 0; i != pList->lNrPipelines; i++) {
        if (pList->apPipelines[i])
            SDL_ReleaseGPUGraphicsPipeline(pDevice, pList->apPipelines[i]);
    }
    for (uint32 i = 0; i != SDL_arraysize(pList->apVertexShaders); i++) {
        if (pList->apVertexShaders[i])
            SDL_ReleaseGPUShader(pDevice, pList->apVertexShaders[i]);
        if (pList->apFragmentShaders[i])
            SDL_ReleaseGPUShader(pDevice, pList->apFragmentShaders[i]);
        if (pList->apTileShaders[i])
            SDL_ReleaseGPUShader(pDevice, pList->apTileShaders[i]);
        if (pList->apNoAlphaTestShaders[i])
            SDL_ReleaseGPUShader(pDevice, pList->apNoAlphaTestShaders[i]);
    }
    if (pList->pSeedColor)
        SDL_ReleaseGPUGraphicsPipeline(pDevice, pList->pSeedColor);
    if (pList->pResolveDepth)
        SDL_ReleaseGPUGraphicsPipeline(pDevice, pList->pResolveDepth);
    if (pList->pBumpSpecular)
        SDL_ReleaseGPUShader(pDevice, pList->pBumpSpecular);
    if (pList->pBumpSpecularReflection)
        SDL_ReleaseGPUShader(pDevice, pList->pBumpSpecularReflection);
    for (uint32 i = 0; i != DRAW_SAMPLER_COUNT; i++)
        SDL_ReleaseGPUSampler(pDevice, pList->apSamplers[i]);
    SDL_ReleaseGPUTexture(pDevice, pList->pWhiteTexture);
    ReleaseGeometry(pList);
    SDL_free(pList->pCalls);
    SDL_free(pList->pUniforms);
    SDL_free(pList->pFragmentUniforms);
    if (pList->pTextureUploads)
        TextureUploadsFree(pDevice, pList->pTextureUploads);
    SDL_free(pList->pTextureUploads);
    MeshUploadsFree(pDevice, pList->pBufferUploads);
    SDL_free(pList->pBufferUploads);
    SDL_zerop(pList);
}

void DrawListReset(SDrawListSDL *pList)
{
    pList->lGeneration++;
    if (pList->pBufferUploads && !pList->pBufferUploads->lNrPending)
        MeshReleaseRetired(pList->pGpu->pDevice, pList->pBufferUploads);
    if (pList->bVertexOverflow) {
        pList->bVertexOverflow = false;
        GrowGeometry(pList);
    }
    pList->lNrVertices = 0;
    pList->lNrIndices = 0;
    pList->lNrCalls = 0;
    pList->lNrUniforms = 0;
    pList->lNrPasses = 0;
    pList->lColorMaskOverride = 0;
    SDL_zero(pList->Override);
    pList->bKeepColor = false;
    pList->bOverflow = false;
    pList->pTarget = 0;
    DrawListSetScissor(pList, 0, 0, GPU_TARGET_WIDTH, GPU_TARGET_HEIGHT);
}

void DrawListSetScissor(SDrawListSDL *pList, int32 lLeft, int32 lTop, int32 lRight, int32 lBottom)
{
    pList->Scissor[0] = SDL_max(lLeft, 0);
    pList->Scissor[1] = SDL_max(lTop, 0);
    pList->Scissor[2] = SDL_min(lRight, static_cast<int32>(GPU_TARGET_WIDTH));
    pList->Scissor[3] = SDL_min(lBottom, static_cast<int32>(GPU_TARGET_HEIGHT));
    pList->Scissor[4] = 0;
}

void DrawListSetScissorExact(SDrawListSDL *pList, int32 lLeft, int32 lTop, int32 lRight, int32 lBottom)
{
    // The loading artwork and map surround can extend beyond the 4:3
    // screen. GpuScissorRect clips these bounds to the actual picture.
    pList->Scissor[0] = lLeft;
    pList->Scissor[1] = lTop;
    pList->Scissor[2] = lRight;
    pList->Scissor[3] = lBottom;
    pList->Scissor[4] = 1;
}

void DrawListSetShadowTarget(SDrawListSDL *pList, SDL_GPUTexture *pTarget)
{
    pList->pTarget = pTarget;
    // Each shadow mask starts black even if every mesh is culled. Use
    // the attachment clear to avoid loading and then covering the old mask.
    if (!pTarget)
        return;
    if (pList->lNrCalls == DRAWLIST_MAX_CALLS) {
        pList->bOverflow = true;
        return;
    }
    SDrawCallSDL *pCall = &pList->pCalls[pList->lNrCalls++];
    SDL_zerop(pCall);
    pCall->pTarget = pTarget;
    pCall->bClearTarget = true;
}

// A reflected view's clip plane (SDrawOverrideSDL::ClipPlane), which the
// shaders write as a clip distance, on a device without clip distances.
static bool ObliqueClipActive(const SDrawListSDL *pList)
{
    const float *pPlane = pList->Override.ClipPlane;
    return !GpuFeatures().bClipDistance && (pPlane[0] != 0.0f || pPlane[1] != 0.0f || pPlane[2] != 0.0f || pPlane[3] != 0.0f);
}

// The clip plane (clip space, kept where its dot product d is positive) made
// the near plane of an oblique projection (Lengyel, "Oblique View Frustum
// Depth Projection and Clipping"). Depth is reversed, near at z = w, so z
// becomes w - d / dMax: the near plane is the clip plane, and dMax, the
// largest d in the view's frustum (|x|, |y| <= w, 0 <= z <= w), keeps all of
// the frustum in front of it past the far plane, z = 0. Only depth changes,
// so fog (from w) and the picture keep; the reflected view stays consistent
// as every draw of it is made here, and its depth is cleared before it and
// restored after (MIRROR_STEP_CLEAR_DEPTH, MIRROR_STEP_RESTORE). Its
// pipelines clip depth (DRAW_CULL_DEPTH_CLIP), as clamping would keep what
// lies behind the plane. pObjectToClip is row-major, a row vector times it.
// A depth that does not follow the position, the sky's far plane at infinity
// (SkyPackDepth in zoldviewsdl.cpp), is kept: nothing at infinity lies behind
// the plane, and the sky must stay behind the reflected scenery.
static void ObliqueClip(float *pObjectToClip, const float *pPlane)
{
    if (pObjectToClip[2] == 0.0f && pObjectToClip[6] == 0.0f && pObjectToClip[10] == 0.0f)
        return;
    const float fMax = SDL_fabsf(pPlane[0]) + SDL_fabsf(pPlane[1]) + SDL_max(pPlane[2], 0.0f) + pPlane[3];
    for (uint32 r = 0; r != 4; r++) {
        float *pRow = pObjectToClip + r * 4;
        const float fDistance = pRow[0] * pPlane[0] + pRow[1] * pPlane[1] + pRow[2] * pPlane[2] + pRow[3] * pPlane[3];
        // The plane keeps none of the frustum: z = -w, past the far plane.
        pRow[2] = fMax > 0.0f ? pRow[3] - fDistance / fMax : -pRow[3];
    }
}

uint32 DrawListAddUniforms(SDrawListSDL *pList, const SDrawUniformsSDL *pVertex, const SFragmentUniformsSDL *pFragment)
{
    if (pList->lNrUniforms == DRAWLIST_MAX_UNIFORMS) {
        pList->bOverflow = true;
        return DRAWLIST_MAX_UNIFORMS - 1;
    }
    pList->pUniforms[pList->lNrUniforms] = *pVertex;
    pList->pFragmentUniforms[pList->lNrUniforms] = *pFragment;
    const SDrawOverrideSDL *pOverride = &pList->Override;
    SDL_memcpy(pList->pUniforms[pList->lNrUniforms].ClipPlane, pOverride->ClipPlane, sizeof(pOverride->ClipPlane));
    if (ObliqueClipActive(pList))
        ObliqueClip(pList->pUniforms[pList->lNrUniforms].ObjectToClip, pOverride->ClipPlane);
    if (pOverride->bFogColor)
        SDL_memcpy(pList->pFragmentUniforms[pList->lNrUniforms].FogColor, pOverride->FogColor, sizeof(pOverride->FogColor));
    return pList->lNrUniforms++;
}

static bool SameCall(const SDrawCallSDL *pCall, const SDrawStateSDL *pState, SDL_GPUTexture *pTexture, uint32 lSampler, uint32 lUniforms,
    uint32 lFixAlpha, const int32 *pScissor, SDL_GPUTexture *pTarget)
{
    return !pCall->pPass && !pCall->bIndexed && !pCall->pVertexBuffer && !pCall->lNrExtraTextures && pCall->pTarget == pTarget && pCall->pTexture == pTexture &&
        pCall->lSampler == lSampler &&
        pCall->lUniforms == lUniforms && pCall->lFixAlpha == lFixAlpha && SDL_memcmp(&pCall->State, pState, sizeof(*pState)) == 0 &&
        SDL_memcmp(pCall->Scissor, pScissor, sizeof(pCall->Scissor)) == 0;
}

static SDrawCallSDL *NewCall(SDrawListSDL *pList, const SDrawStateSDL *pState, SDL_GPUTexture *pTexture, uint32 lSampler, uint32 lUniforms, uint32 lFixAlpha)
{
    if (pList->lNrCalls == DRAWLIST_MAX_CALLS) {
        pList->bOverflow = true;
        return 0;
    }
    SDrawCallSDL *pCall = &pList->pCalls[pList->lNrCalls++];
    SDL_zerop(pCall);
    pCall->State = *pState;
    pCall->pTexture = pTexture ? pTexture : pList->pWhiteTexture;
    pCall->lSampler = lSampler;
    pCall->lUniforms = lUniforms;
    pCall->lFixAlpha = lFixAlpha;
    SDL_memcpy(pCall->Scissor, pList->Scissor, sizeof(pCall->Scissor));
    pCall->pTarget = pList->pTarget;
    return pCall;
}

static SDrawStateSDL MaskedState(const SDrawListSDL *pList, const SDrawStateSDL *pState)
{
    SDrawStateSDL State = *pState;
    if (pList->lColorMaskOverride)
        State.lColorMask = pList->lColorMaskOverride;
    if (pList->Override.lStencil)
        State.lStencil = pList->Override.lStencil;
    if (pList->Override.bOpaqueDestAlpha && State.bBlend && State.lBlendC == GS_BLEND_DEST_ALPHA)
        State.bBlend = 0;
    if (pList->Override.bFlipCull) {
        if (State.lCull == DRAW_CULL_BACK)
            State.lCull = DRAW_CULL_FRONT;
        else if (State.lCull == DRAW_CULL_FRONT)
            State.lCull = DRAW_CULL_BACK;
    }
    if (ObliqueClipActive(pList))
        State.lCull |= DRAW_CULL_DEPTH_CLIP;
    return State;
}

SDrawVertexSDL *DrawListAddVertices(SDrawListSDL *pList, const SDrawStateSDL *pState, SDL_GPUTexture *pTexture, uint32 lSampler,
    uint32 lUniforms, uint32 lFixAlpha, uint32 lNrVertices)
{
    if (pList->lNrVertices + lNrVertices > pList->lMaxVertices) {
        pList->bOverflow = true;
        pList->bVertexOverflow = true;
        return 0;
    }
    SDrawStateSDL State = MaskedState(pList, pState);
    SDL_GPUTexture *pBound = pTexture ? pTexture : pList->pWhiteTexture;
    SDrawCallSDL *pCall = pList->lNrCalls ? &pList->pCalls[pList->lNrCalls - 1] : 0;
    if (!pCall || !SameCall(pCall, &State, pBound, lSampler, lUniforms, lFixAlpha, pList->Scissor, pList->pTarget) ||
        pCall->lFirstVertex + pCall->lCount != pList->lNrVertices) {
        pCall = NewCall(pList, &State, pTexture, lSampler, lUniforms, lFixAlpha);
        if (!pCall)
            return 0;
        pCall->lFirstVertex = pList->lNrVertices;
    }
    pCall->lCount += lNrVertices;
    SDrawVertexSDL *pVertices = &pList->pVertices[pList->lNrVertices];
    pList->lNrVertices += lNrVertices;
    return pVertices;
}

SDrawVertexSDL *DrawListAddIndexed(SDrawListSDL *pList, const SDrawStateSDL *pState, SDL_GPUTexture *pTexture, uint32 lSampler,
    uint32 lUniforms, uint32 lFixAlpha, uint32 lNrVertices, uint32 lNrIndices, uint32 **ppIndices)
{
    if (pList->lNrVertices + lNrVertices > pList->lMaxVertices || pList->lNrIndices + lNrIndices > pList->lMaxIndices) {
        pList->bOverflow = true;
        pList->bVertexOverflow = true;
        return 0;
    }
    SDrawStateSDL State = MaskedState(pList, pState);
    SDrawCallSDL *pCall = NewCall(pList, &State, pTexture, lSampler, lUniforms, lFixAlpha);
    if (!pCall)
        return 0;
    pCall->bIndexed = true;
    pCall->lFirstIndex = pList->lNrIndices;
    pCall->lCount = lNrIndices;
    pCall->lFirstVertex = pList->lNrVertices;
    *ppIndices = &pList->pIndices[pList->lNrIndices];
    pList->lNrIndices += lNrIndices;
    SDrawVertexSDL *pVertices = &pList->pVertices[pList->lNrVertices];
    pList->lNrVertices += lNrVertices;
    return pVertices;
}

SDrawVertexSDL *DrawListReserveVertices(SDrawListSDL *pList, uint32 lNrVertices, uint32 *pFirst)
{
    if (pList->lNrVertices + lNrVertices > pList->lMaxVertices) {
        pList->bOverflow = true;
        pList->bVertexOverflow = true;
        return 0;
    }
    *pFirst = pList->lNrVertices;
    SDrawVertexSDL *pVertices = &pList->pVertices[pList->lNrVertices];
    pList->lNrVertices += lNrVertices;
    return pVertices;
}

bool DrawListAddMesh(SDrawListSDL *pList, const SDrawStateSDL *pState, SDL_GPUTexture *pTexture, uint32 lSampler, uint32 lUniforms,
    uint32 lFixAlpha, SDL_GPUBuffer *pVertexBuffer, SDL_GPUBuffer *pIndexBuffer, bool bIndex16,
    uint32 lFirstIndex, uint32 lNrIndices, uint32 lBaseVertex)
{
    SDrawStateSDL State = MaskedState(pList, pState);
    SDrawCallSDL *pCall = NewCall(pList, &State, pTexture, lSampler, lUniforms, lFixAlpha);
    if (!pCall)
        return false;
    pCall->pVertexBuffer = pVertexBuffer;
    pCall->pIndexBuffer = pIndexBuffer;
    pCall->bIndexed = true;
    pCall->bIndex16 = bIndex16;
    pCall->lFirstIndex = lFirstIndex;
    pCall->lCount = lNrIndices;
    pCall->lFirstVertex = lBaseVertex;
    return true;
}

void DrawListSetExtraTextures(SDrawListSDL *pList, uint32 lNrTextures, SDL_GPUTexture *const *ppTextures, const uint32 *pSamplers)
{
    if (!pList->lNrCalls || pList->pCalls[pList->lNrCalls - 1].pPass)
        return;
    SDrawCallSDL *pCall = &pList->pCalls[pList->lNrCalls - 1];
    if (lNrTextures > DRAW_MAX_EXTRA_TEXTURES)
        lNrTextures = DRAW_MAX_EXTRA_TEXTURES;
    pCall->lNrExtraTextures = static_cast<uint8>(lNrTextures);
    for (uint32 i = 0; i != lNrTextures; i++) {
        pCall->apExtraTextures[i] = ppTextures[i] ? ppTextures[i] : pList->pWhiteTexture;
        pCall->aExtraSamplers[i] = static_cast<uint8>(pSamplers[i]);
    }
}

void DrawListAddPass(SDrawListSDL *pList, void (*pRun)(void *pData, SDL_GPUCommandBuffer *pCommands), void *pData,
    SDL_GPUTexture *pColorTarget, bool bClearColor, bool bReadsDepth)
{
    if (pList->lNrPasses == DRAWLIST_MAX_PASSES || pList->lNrCalls == DRAWLIST_MAX_CALLS) {
        pList->bOverflow = true;
        return;
    }
    SDrawPassSDL *pPass = &pList->aPasses[pList->lNrPasses++];
    pPass->pRun = pRun;
    pPass->pData = pData;
    // A full-screen filter may exchange the picture and its scratch texture
    // during submission. Resolve the main target when the pass runs.
    pPass->pColorTarget = pColorTarget == pList->pGpu->pColorTarget ? 0 : pColorTarget;
    pPass->bClearColor = bClearColor;
    pPass->pDepthTarget = 0;
    pPass->bClearDepth = false;
    pPass->bSkipCalls = false;
    pPass->bReadsDepth = bReadsDepth;
    pPass->bFirst = false;
    SDrawCallSDL *pCall = &pList->pCalls[pList->lNrCalls++];
    SDL_zerop(pCall);
    pCall->pPass = pPass;
}

void DrawListAddTargetPass(SDrawListSDL *pList, SDL_GPUTexture *pColorTarget, bool bClearColor, SDL_GPUTexture *pDepthTarget, bool bClearDepth)
{
    uint32 lPass = pList->lNrPasses;
    DrawListAddPass(pList, 0, 0, pColorTarget, bClearColor);
    if (pList->lNrPasses == lPass)
        return;
    pList->aPasses[lPass].pDepthTarget = pDepthTarget;
    pList->aPasses[lPass].bClearDepth = bClearDepth;
}

void DrawListMarkCharacter(SDrawListSDL *pList, uint32 lFirstCall)
{
    for (uint32 i = lFirstCall; i < pList->lNrCalls; i++)
        pList->pCalls[i].bCharacter = true;
}

void DrawListRunFirst(SDrawListSDL *pList)
{
    if (pList->lNrCalls && pList->pCalls[pList->lNrCalls - 1].pPass)
        pList->pCalls[pList->lNrCalls - 1].pPass->bFirst = true;
}

SDrawCallSDL *DrawListCopyCall(SDrawListSDL *pList, uint32 lCall)
{
    if (lCall >= pList->lNrCalls)
        return 0;
    if (pList->lNrCalls == DRAWLIST_MAX_CALLS) {
        pList->bOverflow = true;
        return 0;
    }
    SDrawCallSDL *pCall = &pList->pCalls[pList->lNrCalls++];
    *pCall = pList->pCalls[lCall];
    pCall->bCharacter = false;
    pCall->bAfterShadows = false;
    return pCall;
}

// Room for lCount calls on their way to a new order; 0 without memory.
static SDrawCallSDL *CallScratch(uint32 lCount)
{
    static SDrawCallSDL *s_pScratch;
    static uint32 s_lScratch;
    if (lCount > s_lScratch) {
        SDrawCallSDL *pScratch = static_cast<SDrawCallSDL *>(SDL_realloc(s_pScratch, lCount * sizeof(SDrawCallSDL)));
        if (!pScratch)
            return 0;
        s_pScratch = pScratch;
        s_lScratch = lCount;
    }
    return s_pScratch;
}

void DrawListMoveCalls(SDrawListSDL *pList, uint32 lFrom, uint32 lCount, uint32 lTo)
{
    SDrawCallSDL *pScratch = !lCount || lTo >= lFrom ? 0 : CallScratch(lCount);
    if (!pScratch)
        return;
    SDL_memcpy(pScratch, &pList->pCalls[lFrom], lCount * sizeof(SDrawCallSDL));
    SDL_memmove(&pList->pCalls[lTo + lCount], &pList->pCalls[lTo], (lFrom - lTo) * sizeof(SDrawCallSDL));
    SDL_memcpy(&pList->pCalls[lTo], pScratch, lCount * sizeof(SDrawCallSDL));
}

uint32 DrawListPlaceShadows(SDrawListSDL *pList, uint32 lBlended, uint32 lLate, uint32 lStage, uint32 lStageEnd)
{
    uint32 lTo = SDL_min(lBlended, lLate);
    for (uint32 i = lLate; i != lStage; i++) {
        const SDrawStateSDL &State = pList->pCalls[i].State;
        if (State.bDepthWrite || DrawStateOnlyDarkens(&State))
            DrawListMoveCalls(pList, i, 1, lTo++);
    }
    DrawListMoveCalls(pList, lStage, lStageEnd - lStage, lTo);
    uint32 lMarks = 0;
    for (uint32 i = 0; i != lTo; i++)
        lMarks += pList->pCalls[i].bAfterShadows;
    const uint32 lAfter = lTo + lStageEnd - lStage;
    SDrawCallSDL *pScratch = lMarks ? CallScratch(lMarks) : 0;
    if (!pScratch)
        return lAfter;
    uint32 lKept = 0;
    lMarks = 0;
    for (uint32 i = 0; i != lAfter; i++) {
        const SDrawCallSDL &Call = pList->pCalls[i];
        if (Call.bAfterShadows)
            pScratch[lMarks++] = Call;
        else if (i == lKept)
            lKept++;
        else
            pList->pCalls[lKept++] = Call;
    }
    SDL_memcpy(&pList->pCalls[lKept], pScratch, lMarks * sizeof(SDrawCallSDL));
    return lAfter;
}

static bool WritesFrameDepth(const SDrawCallSDL *pCall)
{
    return !pCall->pPass && pCall->State.bDepthWrite && pCall->State.lDepthTest != DRAW_DEPTH_ALWAYS && pCall->pTarget == 0;
}

void DrawListHoistDepthWriters(SDrawListSDL *pList, uint32 lFirst, uint32 lSplit)
{
    const uint32 lEnd = pList->lNrCalls;
    if (pList->bOverflow || lFirst >= lSplit || lSplit >= lEnd)
        return;
    uint32 lLimit = lFirst;
    while (lLimit != lSplit && !pList->pCalls[lLimit].pPass)
        lLimit++;
    const uint32 lCount = lEnd - lFirst;
    SDrawCallSDL *pScratch = CallScratch(lCount);
    if (!pScratch)
        return;
    uint32 n = 0;
    for (uint32 i = lFirst; i != lLimit; i++) {
        if (WritesFrameDepth(&pList->pCalls[i]))
            pScratch[n++] = pList->pCalls[i];
    }
    for (uint32 i = lSplit; i != lEnd; i++)
        pScratch[n++] = pList->pCalls[i];
    for (uint32 i = lFirst; i != lLimit; i++) {
        if (!WritesFrameDepth(&pList->pCalls[i]))
            pScratch[n++] = pList->pCalls[i];
    }
    for (uint32 i = lLimit; i != lSplit; i++)
        pScratch[n++] = pList->pCalls[i];
    SDL_memcpy(&pList->pCalls[lFirst], pScratch, lCount * sizeof(SDrawCallSDL));
}

void DrawListCancelPasses(SDrawListSDL *pList, void *pData)
{
    for (uint32 i = 0; i != pList->lNrPasses; i++) {
        SDrawPassSDL *pPass = &pList->aPasses[i];
        if (pPass->pData != pData)
            continue;
        pPass->bSkipCalls = pPass->pColorTarget != 0;
        pPass->pRun = 0;
        pPass->pData = 0;
        pPass->pColorTarget = 0;
    }
}

void DrawListSetColorMaskOverride(SDrawListSDL *pList, uint8 lColorMask)
{
    pList->lColorMaskOverride = lColorMask;
}

void DrawListSetOverride(SDrawListSDL *pList, const SDrawOverrideSDL *pOverride)
{
    pList->Override = *pOverride;
}

void DrawListClearOverride(SDrawListSDL *pList)
{
    SDL_zero(pList->Override);
}

void DrawListKeepColor(SDrawListSDL *pList)
{
    pList->bKeepColor = true;
}

void DrawStateOpaque(SDrawStateSDL *pState)
{
    SDL_zerop(pState);
    pState->lBlendA = GS_BLEND_SOURCE;
    pState->lBlendB = GS_BLEND_DEST;
    pState->lBlendC = GS_BLEND_SOURCE_ALPHA;
    pState->lBlendD = GS_BLEND_DEST;
    pState->lDepthTest = DRAW_DEPTH_GEQUAL;
    pState->bDepthWrite = 1;
    pState->lColorMask = 0xf;
    pState->lPrimitive = DRAW_TRIANGLES;
}

void DrawVertexAttributes(SDL_GPUVertexAttribute *pAttributes)
{
    GpuVertexAttribute(&pAttributes[0], 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(SDrawVertexSDL, Position));
    GpuVertexAttribute(&pAttributes[1], 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(SDrawVertexSDL, UV));
    GpuVertexAttribute(&pAttributes[2], 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SDrawVertexSDL, Color));
}

uint32 DrawSampler(bool bLinear, bool bClampU, bool bClampV)
{
    if (bClampU && bClampV)
        return bLinear ? DRAW_SAMPLER_LINEAR_CLAMP : DRAW_SAMPLER_POINT_CLAMP;
    if (bClampU)
        return bLinear ? DRAW_SAMPLER_LINEAR_CLAMP_U : DRAW_SAMPLER_POINT_CLAMP_U;
    if (bClampV)
        return bLinear ? DRAW_SAMPLER_LINEAR_CLAMP_V : DRAW_SAMPLER_POINT_CLAMP_V;
    return bLinear ? DRAW_SAMPLER_LINEAR_REPEAT : DRAW_SAMPLER_POINT_REPEAT;
}

uint32 DrawSamplerMode(bool bLinear, uint32 lAddrU, uint32 lAddrV)
{
    if (lAddrU < DRAW_ADDR_MIRROR && lAddrV < DRAW_ADDR_MIRROR)
        return DrawSampler(bLinear, lAddrU == DRAW_ADDR_CLAMP, lAddrV == DRAW_ADDR_CLAMP);
    // 5 mirrored pairs: (M,R)=0, (M,C)=1, (R,M)=2, (C,M)=3, (M,M)=4 -> indices 8..17.
    uint32 lPair = 4;
    if (lAddrU == DRAW_ADDR_MIRROR && lAddrV != DRAW_ADDR_MIRROR)
        lPair = lAddrV;
    else if (lAddrU != DRAW_ADDR_MIRROR && lAddrV == DRAW_ADDR_MIRROR)
        lPair = 2 + lAddrU;
    return 8 + lPair * 2 + (bLinear ? 1u : 0u);
}

void DrawPixelToClip(float *pScreenToClip, float fWidth, float fHeight)
{
    SDL_memset(pScreenToClip, 0, 16 * sizeof(float));
    pScreenToClip[0] = 2.0f / fWidth;
    pScreenToClip[5] = -2.0f / fHeight;
    pScreenToClip[10] = 1.0f;
    pScreenToClip[12] = -1.0f;
    pScreenToClip[13] = 1.0f;
    pScreenToClip[15] = 1.0f;
}

uint8 DrawSurfaceLightShader()
{
    static const uint8 s_lProgram = ShaderIndexSDL("surfacelight");
    return s_lProgram;
}

void DrawUniformsDefault(SDrawUniformsSDL *pUniforms)
{
    SDL_zerop(pUniforms);
    for (uint32 i = 0; i != 4; i++)
        pUniforms->ColorScale[i] = 1.0f;
}

void DrawListFillRect(SDrawListSDL *pList, float fLeft, float fTop, float fRight, float fBottom, uint32 lColor, bool bColor, bool bDepth, uint8 lAlpha)
{
    if (TraceLevelSDL(TRACE_DRAW))
        SDL_Log("fill: %.0f,%.0f to %.0f,%.0f col %06x coloron %d", fLeft, fTop, fRight, fBottom, lColor & 0xffffff,
            bColor ? 1 : 0);
    SDrawUniformsSDL Vertex;
    DrawUniformsDefault(&Vertex);
    // Fills are in the game's screen pixels; one reaching a border of the 4:3
    // picture (a camera clear, a letterbox bar) reaches the widescreen border.
    GpuScreenToClip(Vertex.ObjectToClip, 0.0f, 0.0f);
    GpuWidenScreenEdges(&fLeft, &fRight);
    SFragmentUniformsSDL Fragment;
    SDL_zero(Fragment);
    uint32 lUniforms = DrawListAddUniforms(pList, &Vertex, &Fragment);
    SDrawStateSDL State;
    DrawStateOpaque(&State);
    State.lDepthTest = DRAW_DEPTH_ALWAYS;
    State.bDepthWrite = bDepth;
    State.lColorMask = bColor ? 0xf : 0;
    SDrawVertexSDL *pVertices = DrawListAddVertices(pList, &State, 0, DRAW_SAMPLER_POINT_CLAMP, lUniforms, 0, 6);
    if (!pVertices)
        return;
    const float Corners[6][2] = { { fLeft, fTop }, { fRight, fTop }, { fLeft, fBottom }, { fRight, fTop }, { fRight, fBottom }, { fLeft, fBottom } };
    for (uint32 i = 0; i != 6; i++) {
        pVertices[i].Position[0] = Corners[i][0];
        pVertices[i].Position[1] = Corners[i][1];
        pVertices[i].Position[2] = 0.0f;
        pVertices[i].Position[3] = 1.0f;
        pVertices[i].UV[0] = 0.0f;
        pVertices[i].UV[1] = 0.0f;
        pVertices[i].Color[0] = static_cast<uint8>(lColor >> 16);
        pVertices[i].Color[1] = static_cast<uint8>(lColor >> 8);
        pVertices[i].Color[2] = static_cast<uint8>(lColor);
        pVertices[i].Color[3] = lAlpha;
    }
}

static void BlendFactor(int32 lCoefficient, uint8 lAlpha, SDL_GPUBlendFactor *pFactor)
{
    const SDL_GPUBlendFactor Factors[3] = { SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_DST_ALPHA, SDL_GPU_BLENDFACTOR_CONSTANT_COLOR };
    const SDL_GPUBlendFactor Inverse[3] = { SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA,
        SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR };
    if (lCoefficient == 0)
        *pFactor = SDL_GPU_BLENDFACTOR_ZERO;
    else if (lCoefficient == 1 || lCoefficient == 3)
        *pFactor = Factors[lAlpha];
    else if (lCoefficient == 2)
        *pFactor = SDL_GPU_BLENDFACTOR_ONE;
    else
        *pFactor = Inverse[lAlpha];
}

static int32 BlendCoefficient(const SDrawStateSDL *pState, uint8 lInput, bool *pNegative)
{
    int32 lScaled = (pState->lBlendA == lInput ? 1 : 0) - (pState->lBlendB == lInput ? 1 : 0);
    bool bConstant = pState->lBlendD == lInput;
    *pNegative = lScaled < 0 && !bConstant;
    if (lScaled == 0)
        return bConstant ? 2 : 0;
    if (lScaled > 0)
        return bConstant ? 2 : 1;
    return bConstant ? 4 : 3;
}

bool DrawStateOnlyDarkens(const SDrawStateSDL *pState)
{
    if (!pState->bBlend)
        return false;
    if (pState->lBlendFactors == DRAW_BLEND_INVERSE_COLOR || pState->lBlendFactors == DRAW_BLEND_MODULATE)
        return true;
    if (pState->lBlendFactors != DRAW_BLEND_GS)
        return false;
    // No source term, or only a subtracted one.
    bool bNegative = false;
    const int32 lSource = BlendCoefficient(pState, GS_BLEND_SOURCE, &bNegative);
    return lSource == 0 || lSource == 3;
}

static void FillBlendState(const SDrawStateSDL *pState, SDL_GPUColorTargetBlendState *pBlend)
{
    SDL_zerop(pBlend);
    pBlend->color_write_mask = pState->lColorMask;
    pBlend->enable_color_write_mask = true;
    if (!pState->bBlend)
        return;
    bool bSourceNegative = false;
    bool bDestNegative = false;
    int32 lSource = BlendCoefficient(pState, GS_BLEND_SOURCE, &bSourceNegative);
    int32 lDest = BlendCoefficient(pState, GS_BLEND_DEST, &bDestNegative);
    pBlend->enable_blend = true;
    pBlend->src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    pBlend->dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    pBlend->alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    pBlend->color_blend_op = SDL_GPU_BLENDOP_ADD;
    if (pState->lBlendFactors == DRAW_BLEND_PREMULTIPLIED) {
        pBlend->src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        pBlend->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        return;
    }
    if (pState->lBlendFactors == DRAW_BLEND_INVERSE_COLOR) {
        pBlend->src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        pBlend->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
        return;
    }
    if (pState->lBlendFactors == DRAW_BLEND_MODULATE) {
        pBlend->src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        pBlend->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
        return;
    }
    if (pState->lBlendFactors == DRAW_BLEND_MAX) {
        pBlend->src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        pBlend->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        pBlend->color_blend_op = SDL_GPU_BLENDOP_MAX;
        return;
    }
    BlendFactor(lSource, pState->lBlendC, &pBlend->src_color_blendfactor);
    BlendFactor(lDest, pState->lBlendC, &pBlend->dst_color_blendfactor);
    if (bSourceNegative)
        pBlend->color_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
    else if (bDestNegative)
        pBlend->color_blend_op = SDL_GPU_BLENDOP_SUBTRACT;
}

static SDL_GPUCompareOp DepthCompare(uint8 lDepthTest)
{
    switch (lDepthTest) {
    case DRAW_DEPTH_NEVER:
        return SDL_GPU_COMPAREOP_NEVER;
    case DRAW_DEPTH_GEQUAL:
        return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    case DRAW_DEPTH_GREATER:
        return SDL_GPU_COMPAREOP_GREATER;
    case DRAW_DEPTH_LESS:
        return SDL_GPU_COMPAREOP_LESS;
    default:
        return SDL_GPU_COMPAREOP_ALWAYS;
    }
}

static void FillStencilState(const SDrawStateSDL *pState, SDL_GPUDepthStencilState *pDepthStencil)
{
    SDL_GPUStencilOpState Op;
    SDL_zero(Op);
    Op.fail_op = SDL_GPU_STENCILOP_KEEP;
    Op.depth_fail_op = SDL_GPU_STENCILOP_KEEP;
    Op.pass_op = SDL_GPU_STENCILOP_KEEP;
    Op.compare_op = SDL_GPU_COMPAREOP_EQUAL;
    if (pState->lStencil == DRAW_STENCIL_WRITE) {
        Op.pass_op = SDL_GPU_STENCILOP_REPLACE;
        Op.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
    } else if (pState->lStencil == DRAW_STENCIL_CLEAR) {
        Op.pass_op = SDL_GPU_STENCILOP_ZERO;
    }
    pDepthStencil->enable_stencil_test = true;
    pDepthStencil->front_stencil_state = Op;
    pDepthStencil->back_stencil_state = Op;
    pDepthStencil->compare_mask = 0xff;
    pDepthStencil->write_mask = 0xff;
}

static void AlphaFailState(const SDrawStateSDL *pState, SDrawStateSDL *pFail)
{
    *pFail = *pState;
    pFail->lAlphaFail = DRAW_ALPHA_FAIL_NONE;
    if (pState->lAlphaFail == DRAW_ALPHA_FAIL_DEPTH) {
        pFail->lColorMask = 0;
        return;
    }
    pFail->bDepthWrite = 0;
    if (pState->lAlphaFail == DRAW_ALPHA_FAIL_RGB)
        pFail->lColorMask &= DRAW_COLOR_MASK_RGB;
}

struct SBoundResourcesSDL {
    SDL_GPUBuffer *pVertexBuffer;
    SDL_GPUBuffer *pIndexBuffer;
    SDL_GPUIndexElementSize IndexSize;
    uint32 lNrSamplers;
    SDL_GPUTextureSamplerBinding aSamplers[1 + DRAW_MAX_EXTRA_TEXTURES];

    void Reset()
    {
        pVertexBuffer = 0;
        pIndexBuffer = 0;
        IndexSize = SDL_GPU_INDEXELEMENTSIZE_16BIT;
        lNrSamplers = 0;
    }
};

static void DrawCallPrimitives(SDL_GPURenderPass *pPass, const SDrawCallSDL *pCall)
{
    if (pCall->bIndexed)
        SDL_DrawGPUIndexedPrimitives(pPass, pCall->lCount, 1, pCall->lFirstIndex, static_cast<Sint32>(pCall->lFirstVertex), 0);
    else
        SDL_DrawGPUPrimitives(pPass, pCall->lCount, 1, pCall->lFirstVertex, 0);
}

static float InvertedAlphaTest(float fMethod)
{
    static const uint8 Inverse[8] = { 1, 0, 5, 6, 7, 2, 3, 4 };
    return static_cast<float>(Inverse[static_cast<uint32>(fMethod) & 7]);
}

static uint32 PipelineHash(const SDrawStateSDL *pState)
{
    const uint8 *pBytes = reinterpret_cast<const uint8 *>(pState);
    uint32 lHash = 2166136261u;
    for (uint32 i = 0; i != sizeof(*pState); i++)
        lHash = (lHash ^ pBytes[i]) * 16777619u;
    return lHash & (DRAWLIST_PIPELINE_HASH - 1);
}

// The draw states pipelines were made for, kept in the user's cache folder
// (pipelines.txt) and made again when the draw list opens, before a level is
// loaded: a graphics driver compiles a pipeline when it is created, which
// takes several milliseconds even on a fast PC the first time it meets it (a
// new install, a driver update), so one first made in play misses frames.
// A line is the program's name and the state's bytes in hex, its program
// byte zero: the name survives programs being added to the manifest. The
// header names the state's size and the file's version; a file with another
// header is started again. s_apPipelineSeed (pipelineseedsdl.h) holds the states
// a play through every mission made, for players who have not yet met them.
static const char PIPELINE_FILE[] = "pipelines.txt";
static const uint32 PIPELINE_FILE_VERSION = 1;
static bool s_bPrewarming;
static bool s_bPipelineFileChecked;

static void PipelineFileHeader(char *pszHeader, size_t lSize)
{
    SDL_snprintf(pszHeader, lSize, "openblood pipelines %u %u", PIPELINE_FILE_VERSION, static_cast<uint32>(sizeof(SDrawStateSDL)));
}

static void FormatPipelineState(const SDrawStateSDL *pState, char *pszLine, size_t lSize)
{
    SDrawStateSDL State = *pState;
    State.lShader = 0;
    const uint8 *pBytes = reinterpret_cast<const uint8 *>(&State);
    int lUsed = SDL_snprintf(pszLine, lSize, "%s ", g_aShaderBlobs[pState->lShader].pszName);
    for (uint32 i = 0; i != sizeof(State) && lUsed > 0 && static_cast<size_t>(lUsed) + 3 < lSize; i++)
        lUsed += SDL_snprintf(pszLine + lUsed, lSize - lUsed, "%02x", pBytes[i]);
}

static bool ParsePipelineState(const char *pszLine, SDrawStateSDL *pState)
{
    const char *pszSpace = SDL_strchr(pszLine, ' ');
    if (!pszSpace)
        return false;
    const size_t lNameLength = static_cast<size_t>(pszSpace - pszLine);
    uint32 lShader = g_lNrShaderBlobs;
    for (uint32 i = 0; i != g_lNrShaderBlobs; i++) {
        if (SDL_strlen(g_aShaderBlobs[i].pszName) == lNameLength && SDL_strncmp(g_aShaderBlobs[i].pszName, pszLine, lNameLength) == 0) {
            lShader = i;
            break;
        }
    }
    if (lShader == g_lNrShaderBlobs || lShader > 255)
        return false;
    uint8 *pBytes = reinterpret_cast<uint8 *>(pState);
    const char *pszHex = pszSpace + 1;
    for (uint32 i = 0; i != sizeof(*pState); i++) {
        const char szByte[3] = { pszHex[0], pszHex[0] ? pszHex[1] : '\0', '\0' };
        char *pszEnd = 0;
        const unsigned long lByte = SDL_strtoul(szByte, &pszEnd, 16);
        if (pszEnd != szByte + 2)
            return false;
        pBytes[i] = static_cast<uint8>(lByte);
        pszHex += 2;
    }
    pState->lShader = static_cast<uint8>(lShader);
    return true;
}

static SDL_GPUGraphicsPipeline *FindPipeline(SDrawListSDL *pList, const SDrawStateSDL *pState);

static void PrewarmLine(SDrawListSDL *pList, const char *pszLine, uint32 *plCount)
{
    SDrawStateSDL State;
    if (!ParsePipelineState(pszLine, &State) || State.lShader >= SDL_arraysize(pList->apVertexShaders) || !pList->apVertexShaders[State.lShader])
        return;
    if ((State.lCull & DRAW_TILE_SCENE) && !pList->bTileSupported)
        return;
    const uint32 lBefore = pList->lNrPipelines;
    auto Warm = [&](const SDrawStateSDL &Key) {
        FindPipeline(pList, &Key);
        if (!pList->bTileSupported || (Key.lCull & DRAW_TILE_SCENE))
            return;
        SDrawStateSDL Tile = Key;
        Tile.lCull |= DRAW_TILE_SCENE;
        FindPipeline(pList, &Tile);
    };
    Warm(State);
    // Warm the attachment reads/writes too. They have their own fragment
    // stages, independent of the regular material variants.
    if (pList->bTileSupported && !(State.lCull & DRAW_TILE_SCENE) && pList->apTileShaders[State.lShader] &&
        (State.lBlendFactors == DRAW_BLEND_MAX || State.lBlendFactors == DRAW_BLEND_INVERSE_COLOR ||
            (!State.bBlend && !State.bDepthWrite && (State.lDepthTest == DRAW_DEPTH_ALWAYS || State.lColorMask == SDL_GPU_COLORCOMPONENT_A || State.lShader == ShaderIndexSDL("water"))))) {
        SDrawStateSDL Tile = State;
        Tile.lCull |= DRAW_TILE_SPECIAL;
        FindPipeline(pList, &Tile);
    }
    // The seed has no uniform data. Warm both paths so the first
    // draw with the alpha test disabled doesn't compile a new pipeline.
    if (pList->apNoAlphaTestShaders[State.lShader] && State.lAlphaFail == DRAW_ALPHA_FAIL_NONE &&
        (State.lCull & DRAW_TILE_SPECIAL) != DRAW_TILE_SPECIAL) {
        State.lAlphaFail = DRAW_ALPHA_NO_TEST;
        Warm(State);
        if (State.lVertexFormat == DRAW_VERTEX_PC_MATERIAL && !State.bBlend) {
            if (pList->pBumpSpecular) {
                State.lAlphaFail = DRAW_BUMP_SPECULAR;
                Warm(State);
            }
            if (pList->pBumpSpecularReflection) {
                State.lAlphaFail = DRAW_BUMP_SPECULAR_REFLECTION;
                Warm(State);
            }
        }
    }
    *plCount += pList->lNrPipelines - lBefore;
}

// The seed's and the file's states, made now. A file from another version
// is replaced by one with only the header.
static void PrewarmPipelines(SDrawListSDL *pList)
{
    const uint64 lStart = SDL_GetTicksNS();
    uint32 lCount = 0;
    s_bPrewarming = true;
    for (uint32 i = 0; i != SDL_arraysize(s_apPipelineSeed); i++)
        PrewarmLine(pList, s_apPipelineSeed[i], &lCount);
    const uint32 lSeeded = lCount;
    char szPath[USER_FILE_MAX_PATH];
    UserCachePath(PIPELINE_FILE, szPath);
    char szHeader[64];
    PipelineFileHeader(szHeader, sizeof(szHeader));
    size_t lSize = 0;
    char *pText = static_cast<char *>(SDL_LoadFile(szPath, &lSize));
    bool bCurrent = false;
    if (pText) {
        char *pLine = pText;
        bool bFirst = true;
        while (pLine && *pLine) {
            char *pNext = SDL_strchr(pLine, '\n');
            if (pNext)
                *pNext++ = 0;
            const size_t lLength = SDL_strlen(pLine);
            if (lLength && pLine[lLength - 1] == '\r')
                pLine[lLength - 1] = 0;
            if (bFirst) {
                bCurrent = SDL_strcmp(pLine, szHeader) == 0;
                bFirst = false;
                if (!bCurrent)
                    break;
            } else {
                PrewarmLine(pList, pLine, &lCount);
            }
            pLine = pNext;
        }
        SDL_free(pText);
    }
    s_bPrewarming = false;
    s_bPipelineFileChecked = bCurrent;
    SDL_Log("pipelines: made %u ahead in %.1f ms (%u from the seed, %u from %s)", lCount,
        static_cast<double>(SDL_GetTicksNS() - lStart) / SDL_NS_PER_MS, lSeeded, lCount - lSeeded, bCurrent ? szPath : "no file");
}

// A state first met in play, for PrewarmPipelines next time.
static void RememberPipeline(const SDrawStateSDL *pState)
{
    char szPath[USER_FILE_MAX_PATH];
    UserCachePath(PIPELINE_FILE, szPath);
    SDL_IOStream *pFile = 0;
    if (!s_bPipelineFileChecked) {
        // No file, or one from another version: start it again.
        if (!UserFileMakeParent(szPath))
            return;
        pFile = SDL_IOFromFile(szPath, "w");
        if (pFile) {
            char szHeader[64];
            PipelineFileHeader(szHeader, sizeof(szHeader));
            SDL_IOprintf(pFile, "%s\n", szHeader);
        }
        s_bPipelineFileChecked = true;
    } else {
        pFile = SDL_IOFromFile(szPath, "a");
    }
    if (!pFile)
        return;
    char szLine[128];
    FormatPipelineState(pState, szLine, sizeof(szLine));
    SDL_IOprintf(pFile, "%s\n", szLine);
    SDL_CloseIO(pFile);
}

static bool UsesSkinFrame(uint8 lShader)
{
    static const uint8 skin = ShaderIndexSDL("pcskin");
    static const uint8 added = ShaderIndexSDL("pcskinadded");
    static const uint8 lamp = ShaderIndexSDL("pcskinlamp");
    return lShader == skin || lShader == added || lShader == lamp;
}

static SDL_GPUGraphicsPipeline *FindPipeline(SDrawListSDL *pList, const SDrawStateSDL *pState)
{
    uint32 lSlot = PipelineHash(pState);
    for (; pList->aPipelineHash[lSlot]; lSlot = (lSlot + 1) & (DRAWLIST_PIPELINE_HASH - 1)) {
        const uint32 lIndex = pList->aPipelineHash[lSlot] - 1u;
        if (SDL_memcmp(&pList->aPipelineStates[lIndex], pState, sizeof(*pState)) == 0)
            return pList->apPipelines[lIndex];
    }
    if (pList->lNrPipelines == DRAWLIST_MAX_PIPELINES)
        return 0;
    uint32 lPitch = sizeof(SDrawVertexSDL);
    SDL_GPUVertexAttribute Attributes[9];
    DrawVertexAttributes(Attributes);
    uint32 lNrAttributes = DRAW_VERTEX_ATTRIBUTES;
    if (pState->lVertexFormat == DRAW_VERTEX_WORLD) {
        lPitch = sizeof(SDrawWorldVertexSDL);
        GpuVertexAttribute(&Attributes[3], 3, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SDrawWorldVertexSDL, normal));
        GpuVertexAttribute(&Attributes[4], 4, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(SDrawWorldVertexSDL, lightUV));
        lNrAttributes = 5;
    } else if (pState->lVertexFormat == DRAW_VERTEX_PC_MATERIAL) {
        static const struct {
            SDL_GPUVertexElementFormat Format;
            uint32 lOffset;
        } s_aPcMaterial[] = {
            { SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(SDrawPcMaterialVertexSDL, Tangent) },
            { SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(SDrawPcMaterialVertexSDL, Binormal) },
            { SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(SDrawPcMaterialVertexSDL, Normal) },
            { SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(SDrawPcMaterialVertexSDL, LightDir) },
            { SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SDrawPcMaterialVertexSDL, Ambient) },
            { SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(SDrawPcMaterialVertexSDL, LightColor) },
        };
        lPitch = sizeof(SDrawPcMaterialVertexSDL);
        for (uint32 i = 0; i != SDL_arraysize(s_aPcMaterial); i++, lNrAttributes++)
            GpuVertexAttribute(&Attributes[lNrAttributes], lNrAttributes, s_aPcMaterial[i].Format, s_aPcMaterial[i].lOffset);
    }
    SDL_GPUColorTargetDescription Target;
    SDL_zero(Target);
    Target.format = pList->pGpu->ColorFormat;
    FillBlendState(pState, &Target.blend_state);
    SDL_GPUGraphicsPipelineCreateInfo Info;
    SDL_zero(Info);
    Info.vertex_shader = pList->apVertexShaders[pState->lShader];
    Info.fragment_shader = pList->apFragmentShaders[pState->lShader];
    if (pState->lAlphaFail == DRAW_ALPHA_NO_TEST && pList->apNoAlphaTestShaders[pState->lShader])
        Info.fragment_shader = pList->apNoAlphaTestShaders[pState->lShader];
    else if (pState->lVertexFormat == DRAW_VERTEX_PC_MATERIAL) {
        if (pState->lAlphaFail == DRAW_BUMP_SPECULAR && pList->pBumpSpecular)
            Info.fragment_shader = pList->pBumpSpecular;
        else if (pState->lAlphaFail == DRAW_BUMP_SPECULAR_REFLECTION && pList->pBumpSpecularReflection)
            Info.fragment_shader = pList->pBumpSpecularReflection;
    }
    SDL_GPUVertexBufferDescription Buffers[2];
    GpuSetVertexInput(&Info, Buffers, lPitch, Attributes, lNrAttributes);
    if (UsesSkinFrame(pState->lShader)) {
        Buffers[1] = Buffers[0];
        Buffers[1].slot = 1;
        Buffers[1].pitch = sizeof(SDrawSkinFrameSDL);
        GpuVertexAttribute(&Attributes[3], 3, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(SDrawSkinFrameSDL, Tangent));
        GpuVertexAttribute(&Attributes[4], 4, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(SDrawSkinFrameSDL, Binormal));
        Attributes[3].buffer_slot = Attributes[4].buffer_slot = 1;
        Info.vertex_input_state.num_vertex_buffers = 2;
        Info.vertex_input_state.num_vertex_attributes = 5;
    }
    Info.primitive_type = pState->lPrimitive == DRAW_LINES ? SDL_GPU_PRIMITIVETYPE_LINELIST : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    Info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    // The GS screen's y runs down (GsScreenToClip flips it), so a triangle
    // whose decoded winding agrees with its normals is clockwise in clip space:
    // the back of the model is the pipeline's counter-clockwise front face.
    // A reflected camera reverses triangle winding, so DRAW_CULL_FRONT culls
    // the opposite (back) face of the pipeline.
    const uint32 lCull = pState->lCull & DRAW_CULL_MASK;
    if (lCull == DRAW_CULL_BACK)
        Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_FRONT;
    else if (lCull == DRAW_CULL_FRONT)
        Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_BACK;
    else
        Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    Info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    // Depth clamping (enable_depth_clip false) where the device has it (SDL
    // clips on one without, GpuFeatures).
    // OPENBLOOD_DEPTH_CLIP=1 clips at the far plane instead, as GPUs without
    // clamping do (the Retroid Pocket's Adreno drew M02's sky in pieces).
    static int s_lDepthClip = -1;
    if (s_lDepthClip < 0)
        s_lDepthClip = SDL_getenv("OPENBLOOD_DEPTH_CLIP") ? 1 : 0;
    Info.rasterizer_state.enable_depth_clip = s_lDepthClip != 0 || (pState->lCull & DRAW_CULL_DEPTH_CLIP) != 0;
    Info.multisample_state.sample_count = pList->pGpu->Samples;
    Info.depth_stencil_state.compare_op = DepthCompare(pState->lDepthTest);
    Info.depth_stencil_state.enable_depth_test = true;
    Info.depth_stencil_state.enable_depth_write = pState->bDepthWrite != 0;
    if (pState->lStencil && pList->pGpu->bStencil)
        FillStencilState(pState, &Info.depth_stencil_state);
    Info.target_info.color_target_descriptions = &Target;
    Info.target_info.num_color_targets = 1;
    Info.target_info.depth_stencil_format = pList->pGpu->DepthFormat;
    Info.target_info.has_depth_stencil_target = true;
    const bool bTile = (pState->lCull & DRAW_TILE_SCENE) != 0;
    SDL_GPUColorTargetDescription Targets[3] = {};
    if (bTile) {
        if (!pList->bTileSupported)
            return 0;
        uint32 lOutput = 0;
        if ((pState->lCull & DRAW_TILE_SPECIAL) == DRAW_TILE_SPECIAL) {
            Info.fragment_shader = pList->apTileShaders[pState->lShader];
            if (!Info.fragment_shader)
                return 0;
            if (pState->lShader == ShaderIndexSDL("shadow")) {
                lOutput = 1;
                // PSShadow discards the front faces of these meshes.
                Info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_FRONT;
            } else if (pState->lShader != ShaderIndexSDL("shadowmerge")) {
                lOutput = 2;
            }
        }
        for (auto &Attachment : Targets) {
            Attachment.format = Target.format;
            Attachment.blend_state.enable_color_write_mask = true;
        }
        Targets[lOutput] = Target;
        Info.target_info.num_color_targets = SDL_arraysize(Targets);
        Info.target_info.color_target_descriptions = Targets;
    }
    SDL_GPUGraphicsPipeline *pPipeline = GpuCreateGraphicsPipeline(pList->pGpu->pDevice, &Info);
    if (!pPipeline && !bTile && Info.fragment_shader != pList->apFragmentShaders[pState->lShader]) {
        Info.fragment_shader = pList->apFragmentShaders[pState->lShader];
        pPipeline = GpuCreateGraphicsPipeline(pList->pGpu->pDevice, &Info);
    }
    if (!pPipeline)
        SDL_Log("pipeline %s: %s", g_aShaderBlobs[pState->lShader].pszName, SDL_GetError());
    if (pPipeline && !s_bPrewarming) {
        RememberPipeline(pState);
        if (TraceLevelSDL(TRACE_PIPELINES))
            SDL_Log("pipeline %u at frame %u: %s", pList->lNrPipelines, DebugStatsFrame(), g_aShaderBlobs[pState->lShader].pszName);
    }
    // Cache failed states too. Retrying an invalid shader or pipeline for
    // every draw can spend the entire frame in the graphics driver.
    pList->aPipelineStates[pList->lNrPipelines] = *pState;
    pList->apPipelines[pList->lNrPipelines++] = pPipeline;
    pList->aPipelineHash[lSlot] = static_cast<uint16>(pList->lNrPipelines);
    return pPipeline;
}

static bool Upload(SDrawListSDL *pList, SDL_GPUCommandBuffer *pCommands)
{
    TextureStreamCollect(pList);
    if (!pList->lNrVertices && !pList->lNrIndices && !pList->pTextureUploads->lNrPending && !pList->pBufferUploads->lNrPending)
        return true;
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    uint32 lVertexBytes = pList->lNrVertices * sizeof(SDrawVertexSDL);
    uint32 lIndexBytes = pList->lNrIndices * sizeof(uint32);
    if (lVertexBytes || lIndexBytes) {
        uint8 *pMapped = static_cast<uint8 *>(SDL_MapGPUTransferBuffer(pDevice, pList->pTransfer, true));
        if (pMapped) {
            if (lVertexBytes)
                SDL_memcpy(pMapped, pList->pVertices, lVertexBytes);
            if (lIndexBytes)
                SDL_memcpy(pMapped + lVertexBytes, pList->pIndices, lIndexBytes);
            SDL_UnmapGPUTransferBuffer(pDevice, pList->pTransfer);
        } else {
            return false;
        }
    }
    g_DebugPresent.lTextureUploads = pList->pTextureUploads->lNrPending;
    g_DebugPresent.lMeshUploads = pList->pBufferUploads->lNrPending;
    uint64 lT0 = SDL_GetPerformanceCounter();
    if (!MeshPreparePending(pList) || !TexturePrepareUploads(pList))
        return false;
    SDL_GPUCopyPass *pCopy = SDL_BeginGPUCopyPass(pCommands);
    if (!pCopy)
        return false;
    TextureUploadPending(pList, pCopy);
    uint64 lT1 = SDL_GetPerformanceCounter();
    MeshUploadPending(pList, pCopy);
    g_DebugPresent.lTextureUpload = lT1 - lT0;
    g_DebugPresent.lMeshUpload = SDL_GetPerformanceCounter() - lT1;
    SDL_GPUTransferBufferLocation Source;
    SDL_GPUBufferRegion Destination;
    if (lVertexBytes) {
        Source.transfer_buffer = pList->pTransfer;
        Source.offset = 0;
        Destination.buffer = pList->pVertexBuffer;
        Destination.offset = 0;
        Destination.size = lVertexBytes;
        SDL_UploadToGPUBuffer(pCopy, &Source, &Destination, true);
    }
    if (lIndexBytes) {
        Source.transfer_buffer = pList->pTransfer;
        Source.offset = lVertexBytes;
        Destination.buffer = pList->pIndexBuffer;
        Destination.offset = 0;
        Destination.size = lIndexBytes;
        SDL_UploadToGPUBuffer(pCopy, &Source, &Destination, true);
    }
    SDL_EndGPUCopyPass(pCopy);
    return true;
}

// On Apple GPUs the scene can stay in tile memory through the PC static
// shadows and first refraction mask. The glass/water itself needs a separate
// pass since it samples the copy at displaced coordinates.
struct STilePassSDL {
    SDL_GPUTexture *pShadow;
    uint32 lClear;
    uint32 lMerge;
    uint32 lRefraction;
    uint32 lEnd;

    bool Skip(uint32 i) const { return i == lClear || i == lRefraction; }
    bool Special(uint32 i) const { return (i > lClear && i <= lMerge) || i > lRefraction; }
};

static SDrawStateSDL PipelineState(const SDrawListSDL *pList, const SDrawCallSDL *pCall)
{
    SDrawStateSDL Key = pCall->State;
    Key.lAlphaFail = DRAW_ALPHA_FAIL_NONE;
    // Let GPUs remove hidden surfaces before running the material
    // shader. Masked draws and their inverse passes still need discard.
    if (!pCall->State.lAlphaFail && pList->apNoAlphaTestShaders[Key.lShader]) {
        const SFragmentUniformsSDL &Fragment = pList->pFragmentUniforms[pCall->lUniforms];
        if (Fragment.AlphaTest[0] == 0.0f)
            Key.lAlphaFail = Key.lVertexFormat == DRAW_VERTEX_PC_MATERIAL ? PcMaterialOpaqueVariant(Fragment) : DRAW_ALPHA_NO_TEST;
    }
    return Key;
}

#if defined(OB_TILE_METAL)
static bool TileBoundary(const SDrawPassSDL *pPass, SDL_GPUTexture *pColor)
{
    return pPass && !pPass->pRun && !pPass->bSkipCalls && !pPass->pDepthTarget && !pPass->bClearDepth &&
        pPass->pColorTarget == pColor && pPass->bClearColor == (pColor != 0);
}

static STilePassSDL PlanTiles(SDrawListSDL *pList, SDL_GPUTexture *pRecordedPicture)
{
    if (!pList->bTileSupported || pList->bOverflow)
        return {};
    static const uint8 lShadow = ShaderIndexSDL("shadow");
    static const uint8 lMerge = ShaderIndexSDL("shadowmerge");
    static const uint8 lWater = ShaderIndexSDL("water");
    static const uint8 lGeneral = ShaderIndexSDL("general");
    static const uint8 lMaterial = ShaderIndexSDL("pcmaterial");
    const SDrawCallSDL *pCalls = pList->pCalls;
    const uint32 n = pList->lNrCalls;
    uint32 i = 0;
    while (i < n && !pCalls[i].pPass && !pCalls[i].pTarget)
        ++i;
    if (i == n || !pCalls[i].bClearTarget || !pCalls[i].pTarget)
        return {};
    STilePassSDL Plan = {};
    Plan.pShadow = pCalls[i].pTarget;
    Plan.lClear = i++;
    // Only the PC's MAX shadow meshes and single RGB merge, not a GS mask.
    while (i < n && pCalls[i].pTarget == Plan.pShadow && pCalls[i].State.lShader == lShadow &&
        pCalls[i].State.lBlendFactors == DRAW_BLEND_MAX && pList->pFragmentUniforms[pCalls[i].lUniforms].AlphaTest[0] < 0.0f)
        ++i;
    if (i == n || pCalls[i].State.lShader != lMerge || pCalls[i].pTexture != Plan.pShadow || pCalls[i].pTarget ||
        pCalls[i].State.lBlendFactors != DRAW_BLEND_INVERSE_COLOR || pList->pFragmentUniforms[pCalls[i].lUniforms].FogColor[3] == 0.0f)
        return {};
    Plan.lMerge = i++;
    while (i < n && !pCalls[i].pPass && !pCalls[i].pTarget)
        ++i;
    SDL_GPUTexture *pCopy = pList->pGpu->pCopyTarget;
    if (i + 1 >= n || !pCopy || Plan.pShadow == pCopy || !TileBoundary(pCalls[i].pPass, pCopy))
        return {};
    Plan.lRefraction = i++;
    if (pCalls[i].State.lShader == lWater) {
        while (i < n && pCalls[i].State.lShader == lWater && pCalls[i].pTexture == pRecordedPicture &&
            pList->pFragmentUniforms[pCalls[i].lUniforms].Modulate[0] == 0.0f)
            ++i;
    } else {
        if (pCalls[i].State.lShader != lGeneral || pCalls[i].pTexture != pRecordedPicture || pCalls[i].lCount != 3 ||
            pCalls[i].State.lDepthTest != DRAW_DEPTH_ALWAYS || pCalls[i].State.bDepthWrite || pCalls[i].State.bBlend ||
            pCalls[i].lSampler != DRAW_SAMPLER_POINT_CLAMP)
            return {};
        ++i;
        while (i < n && pCalls[i].State.lShader == lMaterial && pCalls[i].State.lColorMask == SDL_GPU_COLORCOMPONENT_A &&
            !pCalls[i].State.bBlend && !pCalls[i].State.bDepthWrite &&
            PcMaterialRefractionMask(pList->pFragmentUniforms[pCalls[i].lUniforms]))
            ++i;
    }
    if (i == n || i == Plan.lRefraction + 1 || !TileBoundary(pCalls[i].pPass, 0))
        return {};
    Plan.lEnd = i;

    // Check the whole batch before opening the encoder. Any unsupported
    // pipeline or ordinary sampler reading an attachment needs the old path.
    for (uint32 j = 0; j < Plan.lEnd; ++j) {
        if (Plan.Skip(j))
            continue;
        SDrawCallSDL *pCall = &pList->pCalls[j];
        if (pCall->pPass || pCall->bClearTarget || (j > Plan.lRefraction && pCall->pTarget))
            return {};
        const bool bSpecial = Plan.Special(j);
        if (!bSpecial || j < Plan.lMerge) {
            if (pCall->pTexture == Plan.pShadow || pCall->pTexture == pCopy || pCall->pTexture == pRecordedPicture || pCall->pTexture == pList->pGpu->pColorTarget)
                return {};
            for (uint32 t = 0; t < pCall->lNrExtraTextures; ++t) {
                if (pCall->apExtraTextures[t] == Plan.pShadow || pCall->apExtraTextures[t] == pCopy ||
                    pCall->apExtraTextures[t] == pList->pGpu->pColorTarget)
                    return {};
            }
        }
        SDrawStateSDL Key = PipelineState(pList, pCall);
        Key.lCull |= bSpecial ? DRAW_TILE_SPECIAL : DRAW_TILE_SCENE;
        pCall->pTilePipeline = FindPipeline(pList, &Key);
        if (!pCall->pTilePipeline) {
            pList->bTileSupported = false;
            return {};
        }
        if (pCall->State.lAlphaFail) {
            if (bSpecial)
                return {};
            AlphaFailState(&pCall->State, &Key);
            Key.lCull |= DRAW_TILE_SCENE;
            pCall->pTileFail = FindPipeline(pList, &Key);
            if (!pCall->pTileFail) {
                pList->bTileSupported = false;
                return {};
            }
        }
    }
    return Plan;
}
#endif

static void CopyMsaaAttachment(SDrawListSDL *list, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *source, bool depth)
{
    SDL_GPUColorTargetInfo color = {};
    color.texture = list->pGpu->pMsaaColor;
    color.load_op = SDL_GPU_LOADOP_DONT_CARE;
    color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo target = {};
    target.texture = list->pGpu->pDepthTarget;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;
    target.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, depth ? 0 : &color, depth ? 0 : 1, depth ? &target : 0);
    if (!pass)
        return;
    SDL_BindGPUGraphicsPipeline(pass, depth ? list->pResolveDepth : list->pSeedColor);
    SDL_GPUTextureSamplerBinding binding = { source, list->apSamplers[DRAW_SAMPLER_POINT_CLAMP] };
    SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
}

static SDL_GPURenderPass *BeginTarget(SDrawListSDL *pList, SDL_GPUCommandBuffer *pCommands, SDL_GPUTexture *pColorTarget, bool bClearColor,
    bool bClearDepth, SDL_GPUTexture *pDepthTarget = 0, SDL_GPUTexture *pShadow = 0, bool bStoreDepth = true)
{
    SDL_GPUColorTargetInfo Color;
    SDL_zero(Color);
    Color.texture = pColorTarget;
    Color.load_op = bClearColor ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    Color.store_op = SDL_GPU_STOREOP_STORE;
    // Refraction uses the copy target's alpha as its visibility mask.
    Color.clear_color.a = pColorTarget == pList->pGpu->pCopyTarget ? 0.0f : 1.0f;
    SDL_GPUDepthStencilTargetInfo Depth;
    SDL_zero(Depth);
    SGpuSDL *gpu = pList->pGpu;
    Depth.texture = pDepthTarget ? pDepthTarget : gpu->pDepthTarget;
    if (gpu->pMsaaColor) {
        if (!bClearColor)
            CopyMsaaAttachment(pList, pCommands, pColorTarget, false);
        Color.texture = gpu->pMsaaColor;
        Color.resolve_texture = pColorTarget;
        Color.store_op = SDL_GPU_STOREOP_RESOLVE;
        if (!pDepthTarget)
            Depth.texture = gpu->pMsaaDepth;
    }
    Depth.clear_depth = 0.0f;
    Depth.load_op = bClearDepth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    Depth.store_op = bStoreDepth ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
    Depth.stencil_load_op = bClearDepth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    Depth.stencil_store_op = Depth.store_op;
    SDL_GPUColorTargetInfo Colors[3] = { Color, {}, {} };
    if (pShadow) {
        Colors[1].texture = pShadow;
        Colors[1].clear_color.a = 1.0f;
        Colors[2].texture = pList->pGpu->pCopyTarget;
        for (uint32 t = 1; t != 3; ++t) {
            Colors[t].load_op = SDL_GPU_LOADOP_CLEAR;
            Colors[t].store_op = SDL_GPU_STOREOP_STORE;
        }
    }
    SDL_GPURenderPass *pPass = SDL_BeginGPURenderPass(pCommands, Colors, pShadow ? 3 : 1, &Depth);
    if (pPass && pList->pGpu->bStencil)
        SDL_SetGPUStencilReference(pPass, 1);
    return pPass;
}

void DrawListSubmit(SDrawListSDL *pList, SDL_GPUCommandBuffer *pCommands)
{
    const bool bTraceDraw = TraceLevelSDL(TRACE_DRAW) != 0;
    const bool bTraceDrawList = TraceLevelSDL(TRACE_DRAWLIST) != 0;
    if (g_lCaptureBurst > 0 && bTraceDraw) {
        SDL_Log("draw: frame %u calls %u vertices %u indices %u passes %u overflow %d", pList->pGpu->lFrame, pList->lNrCalls,
            pList->lNrVertices, pList->lNrIndices, pList->lNrPasses, pList->bOverflow ? 1 : 0);
        for (uint32 i = 0; i != pList->lNrCalls; i++) {
            const SDrawCallSDL *pCall = &pList->pCalls[i];
            const SDrawVertexSDL *pVertex = pList->pVertices + pCall->lFirstVertex;
            SDL_Log("draw:  call %u scissor %d,%d,%d,%d count %u tex %d target %u v0 %.0f,%.0f col %02x%02x%02x%02x",
                i, pCall->Scissor[0], pCall->Scissor[1], pCall->Scissor[2], pCall->Scissor[3], pCall->lCount,
                pCall->pTexture != 0, pCall->pTarget != 0, pVertex->Position[0], pVertex->Position[1], pVertex->Color[0],
                pVertex->Color[1], pVertex->Color[2], pVertex->Color[3]);
        }
    }
    if (bTraceDrawList && pList->pGpu->lFrame % 50 == 0)
        SDL_Log("frame %u: %u calls, %u vertices, %u uniforms, %u passes%s", pList->pGpu->lFrame, pList->lNrCalls, pList->lNrVertices,
            pList->lNrUniforms, pList->lNrPasses, pList->bOverflow ? ", overflow" : "");
    const uint64 lUploadStart = SDL_GetPerformanceCounter();
    g_DebugPresent.lTextureUpload = 0;
    g_DebugPresent.lMeshUpload = 0;
    g_DebugPresent.lTextureUploads = 0;
    g_DebugPresent.lMeshUploads = 0;
    g_DebugPresent.lPassRuns = 0;
    // Cached handles may still be awaiting their first upload. Retain the
    // CPU payloads for retry and never submit draws using stale buffer data.
    if (!Upload(pList, pCommands))
        return;
    const uint64 lCallsStart = SDL_GetPerformanceCounter();
    g_DebugPresent.lUpload = lCallsStart - lUploadStart;
    SDL_GPUTexture *const pRecordedPicture = pList->pGpu->pColorTarget;
    EnhanceResolveFxaa(pList->pGpu, !pList->bKeepColor);
    SDL_GPUTexture *pMainTarget = pList->pGpu->pColorTarget;
    SDL_GPUTexture *pOpenTarget = pMainTarget;
    SDL_GPUTexture *pMainDepth = 0;
    // A render pass begins at the first call that draws into it. One between
    // two pass callbacks with nothing to draw (the shadow and post-filter
    // passes follow each other) is begun only to clear, so it costs neither an
    // encoder nor, on tiled GPUs, a load and store of the whole frame.
    SDL_GPURenderPass *pPass = 0;
    bool bPendingClearColor = !pList->bKeepColor;
    bool bPendingClearDepth = true;
    SDL_GPUGraphicsPipeline *pBoundPipeline = 0;
    uint32 lBoundUniforms = 0xffffffff;
    bool bHaveVertexUniform = false;
    bool bHaveFragmentUniform = false;
    SDrawUniformsSDL BoundVertexUniform;
    SFragmentUniformsSDL BoundFragmentUniform;
    uint32 lBoundFix = 0xffffffff;
    bool bLightsBound = false;
    const uint8 lSurfaceShader = DrawSurfaceLightShader();
    int32 BoundScissor[DRAW_SCISSOR_WORDS] = { -1, -1, -1, -1, -1 };
    // Bind only what changes within the pass. Even a repeated bind can
    // trigger resource tracking or an encoder call in the driver.
    SBoundResourcesSDL Bound;
    Bound.Reset();
    bool depthDirty = false;
    auto ClosePass = [&]() {
        if (!pPass && (bPendingClearColor || bPendingClearDepth))
            pPass = BeginTarget(pList, pCommands, pOpenTarget, bPendingClearColor, bPendingClearDepth, pMainDepth);
        if (pPass) {
            SDL_EndGPURenderPass(pPass);
            if (!pMainDepth && pList->pGpu->pMsaaDepth)
                depthDirty = true;
        }
        pPass = 0;
        bPendingClearColor = false;
        bPendingClearDepth = false;
    };
#if defined(OB_TILE_METAL)
    const STilePassSDL Tile = PlanTiles(pList, pRecordedPicture);
#else
    const STilePassSDL Tile = {};
#endif
    // Discard the frame depth only in the final uninterrupted run of
    // draws. Mirrors, shadow callbacks, depth effects and custom shaders
    // can all consume depth, whereas the final colour grade and FXAA cannot.
    uint32 lLastBatch = pList->lNrCalls;
    while (lLastBatch && pList->pCalls[lLastBatch - 1].pPass && !pList->pCalls[lLastBatch - 1].pPass->bReadsDepth)
        --lLastBatch;
    while (lLastBatch && !pList->pCalls[lLastBatch - 1].pPass && !pList->pCalls[lLastBatch - 1].pTarget && !pList->pCalls[lLastBatch - 1].bClearTarget)
        --lLastBatch;
    for (uint32 i = 0; i != pList->lNrPasses; i++) {
        if (!pList->aPasses[i].bFirst || !pList->aPasses[i].pRun)
            continue;
        const uint64 lRunStart = SDL_GetPerformanceCounter();
        pList->aPasses[i].pRun(pList->aPasses[i].pData, pCommands);
        g_DebugPresent.lPassRuns += SDL_GetPerformanceCounter() - lRunStart;
    }
    bool bSkipping = false;
    for (uint32 i = 0; i != pList->lNrCalls; i++) {
        const SDrawCallSDL *pCall = &pList->pCalls[i];
        if (pCall->pPass && pCall->pPass->bFirst)
            continue;
        const bool bTile = i < Tile.lEnd;
        if (bTile && Tile.Skip(i))
            continue;
        if (pCall->pPass && pCall->pPass->bSkipCalls) {
            bSkipping = true;
            continue;
        }
        if (pCall->pPass) {
            bSkipping = false;
            ClosePass();
            if (pCall->pPass->pRun) {
                if (depthDirty && pCall->pPass->bReadsDepth) {
                    CopyMsaaAttachment(pList, pCommands, pList->pGpu->pMsaaDepth, true);
                    depthDirty = false;
                }
                const uint64 lRunStart = SDL_GetPerformanceCounter();
                pCall->pPass->pRun(pCall->pPass->pData, pCommands);
                g_DebugPresent.lPassRuns += SDL_GetPerformanceCounter() - lRunStart;
            }
            pMainTarget = pCall->pPass->pColorTarget ? pCall->pPass->pColorTarget : pList->pGpu->pColorTarget;
            pMainDepth = pCall->pPass->pDepthTarget;
            pOpenTarget = pMainTarget;
            bPendingClearColor = pCall->pPass->bClearColor;
            bPendingClearDepth = pCall->pPass->bClearDepth;
            pBoundPipeline = 0;
            bLightsBound = false;
            lBoundUniforms = 0xffffffff;
            bHaveVertexUniform = false;
            bHaveFragmentUniform = false;
            lBoundFix = 0xffffffff;
            SDL_memset(BoundScissor, 0xff, sizeof(BoundScissor));
            Bound.Reset();
            continue;
        }
        if (bSkipping)
            continue;
        if (pCall->bClearTarget) {
            ClosePass();
            pOpenTarget = pCall->pTarget;
            bPendingClearColor = true;
            bLightsBound = false;
            lBoundUniforms = 0xffffffff;
            continue;
        }
        SDL_GPUGraphicsPipeline *pPipeline;
#if defined(OB_TILE_METAL)
        if (bTile)
            pPipeline = pCall->pTilePipeline;
        else
#endif
        {
            const SDrawStateSDL Key = PipelineState(pList, pCall);
            pPipeline = FindPipeline(pList, &Key);
        }
        if (!pPipeline || !pCall->lCount)
            continue;
        SDL_GPUTexture *pTarget = !bTile && pCall->pTarget ? pCall->pTarget : pMainTarget;
        if (pTarget != pOpenTarget) {
            ClosePass();
            pOpenTarget = pTarget;
            bLightsBound = false;
            lBoundUniforms = 0xffffffff;
        }
        if (!pPass) {
            pPass = BeginTarget(pList, pCommands, pOpenTarget, bPendingClearColor, bPendingClearDepth, pMainDepth, bTile ? Tile.pShadow : 0, pMainDepth || i < lLastBatch);
            bPendingClearColor = false;
            bPendingClearDepth = false;
            if (!pPass)
                continue;
            pBoundPipeline = 0;
            lBoundFix = 0xffffffff;
            SDL_memset(BoundScissor, 0xff, sizeof(BoundScissor));
            Bound.Reset();
        }
        if (pPipeline != pBoundPipeline) {
            SDL_BindGPUGraphicsPipeline(pPass, pPipeline);
            pBoundPipeline = pPipeline;
        }
        if (SDL_memcmp(BoundScissor, pCall->Scissor, sizeof(BoundScissor)) != 0) {
            SDL_Rect Rect;
            GpuScissorRect(pCall->Scissor[0], pCall->Scissor[1], pCall->Scissor[2], pCall->Scissor[3], pCall->Scissor[4] == 0, &Rect);
            SDL_SetGPUScissor(pPass, &Rect);
            SDL_memcpy(BoundScissor, pCall->Scissor, sizeof(BoundScissor));
        }
        if (pCall->lFixAlpha != lBoundFix) {
            SDL_FColor Constant;
            float fFix = SDL_min(static_cast<float>(pCall->lFixAlpha) / GS_ALPHA_ONE, 1.0f);
            Constant.r = fFix;
            Constant.g = fFix;
            Constant.b = fFix;
            Constant.a = fFix;
            SDL_SetGPUBlendConstants(pPass, Constant);
            lBoundFix = pCall->lFixAlpha;
        }
        if (pCall->lUniforms != lBoundUniforms) {
            const SDrawUniformsSDL &Vertex = pList->pUniforms[pCall->lUniforms];
            const size_t lVertexUniformSize = offsetof(SDrawUniformsSDL, ObjectToWorld);
            if (!bHaveVertexUniform || SDL_memcmp(&BoundVertexUniform, &Vertex, lVertexUniformSize) != 0) {
                SDL_PushGPUVertexUniformData(pCommands, 0, &Vertex, lVertexUniformSize);
                SDL_memcpy(&BoundVertexUniform, &Vertex, lVertexUniformSize);
                bHaveVertexUniform = true;
            }
            if ((lSurfaceShader && pCall->State.lShader == lSurfaceShader) || pCall->State.lVertexFormat == DRAW_VERTEX_WORLD) {
                SDL_PushGPUVertexUniformData(pCommands, 1, Vertex.ObjectToWorld, sizeof(Vertex.ObjectToWorld));
                if (!bLightsBound) {
                    SModSurfaceLights Lights;
                    PortModReadSurfaceLights(&Lights);
                    SDL_PushGPUFragmentUniformData(pCommands, 1, &Lights, sizeof(Lights));
                    bLightsBound = true;
                }
            }
            const SFragmentUniformsSDL &Fragment = pList->pFragmentUniforms[pCall->lUniforms];
            if (!bHaveFragmentUniform || SDL_memcmp(&BoundFragmentUniform, &Fragment, sizeof(Fragment)) != 0) {
                SDL_PushGPUFragmentUniformData(pCommands, 0, &Fragment, sizeof(Fragment));
                BoundFragmentUniform = Fragment;
                bHaveFragmentUniform = true;
            }
            lBoundUniforms = pCall->lUniforms;
        }
        SDL_GPUTextureSamplerBinding Samplers[1 + DRAW_MAX_EXTRA_TEXTURES];
        // The merge and refraction shaders read the colour attachments
        // locally. Do not bind an active render target as a texture.
        const bool bLocalRead = bTile && (i == Tile.lMerge || i > Tile.lRefraction);
        const uint32 lNrSamplers = bLocalRead ? 0 : 1 + pCall->lNrExtraTextures;
        // FXAA may have exchanged the picture and scratch target since
        // a refraction pass recorded the frame texture.
        Samplers[0].texture = pCall->pTexture == pRecordedPicture ? pList->pGpu->pColorTarget : pCall->pTexture;
        Samplers[0].sampler = pList->apSamplers[pCall->lSampler];
        for (uint32 t = 0; t + 1 < lNrSamplers; t++) {
            Samplers[1 + t].texture = pCall->apExtraTextures[t];
            Samplers[1 + t].sampler = pList->apSamplers[pCall->aExtraSamplers[t]];
        }
        // Slots past this call's last stay bound from an earlier call; its
        // program does not read them.
        uint32 lFirstChanged = 0;
        while (lFirstChanged != lNrSamplers && lFirstChanged < Bound.lNrSamplers &&
            Bound.aSamplers[lFirstChanged].texture == Samplers[lFirstChanged].texture &&
            Bound.aSamplers[lFirstChanged].sampler == Samplers[lFirstChanged].sampler)
            lFirstChanged++;
        if (lFirstChanged != lNrSamplers) {
            SDL_BindGPUFragmentSamplers(pPass, lFirstChanged, Samplers + lFirstChanged, lNrSamplers - lFirstChanged);
            SDL_memcpy(Bound.aSamplers + lFirstChanged, Samplers + lFirstChanged, (lNrSamplers - lFirstChanged) * sizeof(Samplers[0]));
            Bound.lNrSamplers = SDL_max(Bound.lNrSamplers, lNrSamplers);
        }
        SDL_GPUBuffer *pVertexBuffer = pCall->pVertexBuffer ? pCall->pVertexBuffer : pList->pVertexBuffer;
        if (UsesSkinFrame(pCall->State.lShader)) {
            // Both streams share the upload. A lamp on a plain mesh also
            // uses this pipeline, with bump mapping off and offset zero.
            SDL_GPUBufferBinding Frame = { pVertexBuffer, pCall->lSkinFrameOffset };
            SDL_BindGPUVertexBuffers(pPass, 1, &Frame, 1);
        }
        if (pVertexBuffer != Bound.pVertexBuffer) {
            SDL_GPUBufferBinding Vertices;
            Vertices.buffer = pVertexBuffer;
            Vertices.offset = 0;
            SDL_BindGPUVertexBuffers(pPass, 0, &Vertices, 1);
            Bound.pVertexBuffer = pVertexBuffer;
        }
        if (pCall->bIndexed) {
            SDL_GPUBuffer *pIndexBuffer = pCall->pIndexBuffer ? pCall->pIndexBuffer : pList->pIndexBuffer;
            const SDL_GPUIndexElementSize IndexSize = pCall->bIndex16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT;
            if (pIndexBuffer != Bound.pIndexBuffer || IndexSize != Bound.IndexSize) {
                SDL_GPUBufferBinding Indices;
                Indices.buffer = pIndexBuffer;
                Indices.offset = 0;
                SDL_BindGPUIndexBuffer(pPass, &Indices, IndexSize);
                Bound.pIndexBuffer = pIndexBuffer;
                Bound.IndexSize = IndexSize;
            }
        }
        DrawCallPrimitives(pPass, pCall);
        if (!pCall->State.lAlphaFail)
            continue;
        SDL_GPUGraphicsPipeline *pFailPipeline;
#if defined(OB_TILE_METAL)
        if (bTile)
            pFailPipeline = pCall->pTileFail;
        else
#endif
        {
            SDrawStateSDL FailState;
            AlphaFailState(&pCall->State, &FailState);
            pFailPipeline = FindPipeline(pList, &FailState);
        }
        if (!pFailPipeline)
            continue;
        SFragmentUniformsSDL Fragment = pList->pFragmentUniforms[pCall->lUniforms];
        Fragment.AlphaTest[0] = InvertedAlphaTest(Fragment.AlphaTest[0]);
        SDL_BindGPUGraphicsPipeline(pPass, pFailPipeline);
        pBoundPipeline = pFailPipeline;
        SDL_PushGPUFragmentUniformData(pCommands, 0, &Fragment, sizeof(Fragment));
        BoundFragmentUniform = Fragment;
        bHaveFragmentUniform = true;
        lBoundUniforms = 0xffffffff;
        DrawCallPrimitives(pPass, pCall);
    }
    ClosePass();
    g_DebugPresent.lCalls = SDL_GetPerformanceCounter() - lCallsStart - g_DebugPresent.lPassRuns;
}
