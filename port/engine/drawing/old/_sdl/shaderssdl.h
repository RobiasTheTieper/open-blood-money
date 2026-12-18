#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_SHADERSSDL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_SHADERSSDL_H

#include "openblood/engine_types.h"
#include <SDL3/SDL.h>

struct SShaderBlobSDL {
    const char *pszName;
    const char *pszVertexEntry;
    const uint8 *pVertexCode;
    uint32 lVertexSize;
    const char *pszVertexMSL;
    const uint8 *pVertexDXIL;
    uint32 lVertexDXILSize;
    uint32 lVertexSamplers;
    uint32 lVertexStorageTextures;
    uint32 lVertexStorageBuffers;
    uint32 lVertexUniformBuffers;
    const char *pszFragmentEntry;
    const uint8 *pFragmentCode;
    uint32 lFragmentSize;
    const char *pszFragmentMSL;
    const uint8 *pFragmentDXIL;
    uint32 lFragmentDXILSize;
    uint32 lFragmentSamplers;
    uint32 lFragmentStorageTextures;
    uint32 lFragmentStorageBuffers;
    uint32 lFragmentUniformBuffers;
    // The SPIR-V again without the clip distance (clipdistance.hlsli), for a
    // Vulkan device without shaderClipDistance; 0 when the stage writes none.
    const uint8 *pVertexCodeNoClip;
    uint32 lVertexSizeNoClip;
    const uint8 *pFragmentCodeNoClip;
    uint32 lFragmentSizeNoClip;
    // Specialized programs follow the manifest entries in both generated
    // tables. Each uses the original vertex stage and the define as its name.
    const SShaderBlobSDL *pFragmentVariants = 0;
    uint32 lNrFragmentVariants = 0;
};

extern const SShaderBlobSDL g_aShaderBlobs[];
extern const uint32 g_lNrShaderBlobs;

struct SShaderWgslSDL {
    const char *pszVertex;
    const char *pszFragment;
};

extern const SShaderWgslSDL g_aShaderWgsl[];

// The program named pszName in port/shaders/shaders.json, or 0.
const SShaderBlobSDL *ShaderBlobSDL(const char *pszName);
// Its position in the manifest, which numbers the draw list's programs
// (SDrawStateSDL::lShader); 0, the general program, when there is none.
uint8 ShaderIndexSDL(const char *pszName);
// The program's vertex or fragment stage, as SPIR-V, DXIL or MSL for the device,
// with the resource counts the manifest gives.
SDL_GPUShader *ShaderCreateSDL(SDL_GPUDevice *pDevice, const SShaderBlobSDL *pBlob, SDL_GPUShaderStage Stage);

// Optional specialized fragment shader. Fall back to the default on failure.
SDL_GPUShader *ShaderCreateFragmentVariantSDL(SDL_GPUDevice *pDevice, const SShaderBlobSDL *pBlob, const char *pszDefine);

#endif
