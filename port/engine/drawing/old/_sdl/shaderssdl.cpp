#include "engine/drawing/old/_sdl/shaderssdl.h"

const SShaderBlobSDL *ShaderBlobSDL(const char *pszName)
{
    for (uint32 i = 0; i != g_lNrShaderBlobs; i++) {
        if (SDL_strcmp(g_aShaderBlobs[i].pszName, pszName) == 0)
            return &g_aShaderBlobs[i];
    }
    return 0;
}

uint8 ShaderIndexSDL(const char *pszName)
{
    const SShaderBlobSDL *pBlob = ShaderBlobSDL(pszName);
    return pBlob ? static_cast<uint8>(pBlob - g_aShaderBlobs) : 0;
}

SDL_GPUShader *ShaderCreateSDL(SDL_GPUDevice *pDevice, const SShaderBlobSDL *pBlob, SDL_GPUShaderStage Stage)
{
    const bool bVertex = Stage == SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShaderCreateInfo Info;
    SDL_zero(Info);
    Info.code_size = bVertex ? pBlob->lVertexSize : pBlob->lFragmentSize;
    Info.code = bVertex ? pBlob->pVertexCode : pBlob->pFragmentCode;
    Info.entrypoint = bVertex ? pBlob->pszVertexEntry : pBlob->pszFragmentEntry;
    Info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    const SDL_GPUShaderFormat Formats = SDL_GetGPUShaderFormats(pDevice);
    if (Formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        // Vulkan.
    } else if (Formats & SDL_GPU_SHADERFORMAT_DXIL) {
        // Direct3D 12.
        Info.code_size = bVertex ? pBlob->lVertexDXILSize : pBlob->lFragmentDXILSize;
        Info.code = bVertex ? pBlob->pVertexDXIL : pBlob->pFragmentDXIL;
        Info.format = SDL_GPU_SHADERFORMAT_DXIL;
    } else {
        // Metal.
        const char *pszMSL = bVertex ? pBlob->pszVertexMSL : pBlob->pszFragmentMSL;
        Info.code_size = SDL_strlen(pszMSL);
        Info.code = reinterpret_cast<const Uint8 *>(pszMSL);
        Info.format = SDL_GPU_SHADERFORMAT_MSL;
    }
    Info.stage = Stage;
    Info.num_samplers = bVertex ? pBlob->lVertexSamplers : pBlob->lFragmentSamplers;
    Info.num_storage_textures = bVertex ? pBlob->lVertexStorageTextures : pBlob->lFragmentStorageTextures;
    Info.num_storage_buffers = bVertex ? pBlob->lVertexStorageBuffers : pBlob->lFragmentStorageBuffers;
    Info.num_uniform_buffers = bVertex ? pBlob->lVertexUniformBuffers : pBlob->lFragmentUniformBuffers;
    return SDL_CreateGPUShader(pDevice, &Info);
}
