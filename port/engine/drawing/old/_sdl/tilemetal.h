#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TILEMETAL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_TILEMETAL_H

// The PC static shadow and refraction passes can use Metal's current-pixel
// reads. Keep the shadow target for later dynamic shadows and the refraction
// texture for the water/glass shaders, which also read neighbouring pixels.
static const char s_szTilesMetal[] = R"metal(
#include <metal_stdlib>
using namespace metal;

struct ShadowInput {
    float3 projection [[user(locn0)]];
    float4 color [[user(locn1)]];
};
struct ShadowUniforms {
    float4 cull;
    float4 channel;
    float4 textured;
};
struct ShadowOutput {
    float4 value [[color(1)]];
};
struct RefractionOutput {
    float4 value [[color(2)]];
};

fragment ShadowOutput PSShadow(ShadowInput in [[stage_in]], constant ShadowUniforms &u [[buffer(0)]],
                               texture2d<float> image [[texture(0)]], sampler s [[sampler(0)]])
{
    float4 color = in.color;
    if (u.textured.x != 0.0f)
        color.rgb *= image.sample(s, in.projection.xy / in.projection.z).rgb;
    return {color};
}

fragment float4 PSShadowMerge(float4 mask [[color(1)]])
{
    return float4(mask.rgb * (255.0f / 256.0f), 0.0f);
}

fragment RefractionOutput PSWater(float4 scene [[color(0)]])
{
    return {float4(scene.rgb, 1.0f)};
}

// BeginRefractionMask copies the scene with zero alpha, then marks each
// depth-tested glass surface with an alpha-only draw.
fragment RefractionOutput PSMain(float4 scene [[color(0)]])
{
    return {float4(scene.rgb, 0.0f)};
}

fragment RefractionOutput PSPcMaterial()
{
    return {float4(0.0f, 0.0f, 0.0f, 1.0f)};
}
)metal";

#endif
