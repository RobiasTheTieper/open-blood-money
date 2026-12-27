#include "clipdistance.hlsli"

// The PC materials (PC-data mode with pc_shading): Standard20.fx as the PC
// release draws a static or rigid Standard mesh, its "Ambient", "Reflection"
// and "Illuminate" passes in one program, and the other classes' effect files
// selected by Technique (Glow20.fx, Glass.fx, GlassSurface.fx, Mirror.fx,
// Anisotropic20.fx; docs/internals/formats/mat.md, "Standard materials" and
// "Other classes"; port/engine/drawing/old/_sdl/zoldviewpcmaterialsdl.cpp).
//
// The vertex carries the object-space tangent frame and the PC's per-vertex
// light streams (Standard20.fx a2vStandardHQ: COLOR0 light colour, COLOR1
// light direction, COLOR2 ambient), which the port computes from the PS2
// engine's lights. Colours are in the PS2 units the PC's D3DCOLOR streams
// share: 0.5 (byte 128) is 1.0 after the shader's final doubling.

struct VSInput
{
    [[vk::location(0)]] float4 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    [[vk::location(2)]] float4 Color : TEXCOORD2;
    [[vk::location(3)]] float3 Tangent : TEXCOORD3;
    [[vk::location(4)]] float3 Binormal : TEXCOORD4;
    [[vk::location(5)]] float3 Normal : TEXCOORD5;
    [[vk::location(6)]] float3 LightDir : TEXCOORD6;
    [[vk::location(7)]] float4 Ambient : TEXCOORD7;
    [[vk::location(8)]] float4 LightColor : TEXCOORD8;
};

struct VSOutput
{
    precise float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    float4 Color : TEXCOORD1;
    float4 ReflectionFog : TEXCOORD2;   // rgb: the reflection's light, w: the fog
    float3 Tangent : TEXCOORD3;
    float3 Binormal : TEXCOORD4;
    float3 Normal : TEXCOORD5;
    float3 LightDir : TEXCOORD6;
    float3 EyeDir : TEXCOORD7;
    float3 Ambient : TEXCOORD8;
    float3 LightColor : TEXCOORD9;
    float4 RawColor : TEXCOORD10;
    float4 HalfFade : TEXCOORD11;       // xyz: the half vector, w: the alpha fade
    float4 MatColor : TEXCOORD12;
    float3 EyeUnit : TEXCOORD13;
    CLIP_DISTANCE_OUTPUT
};

[[vk::binding(0, 1)]]
cbuffer VertexUniforms : register(b0, space1)
{
    row_major float4x4 ObjectToClip;
    float4 FogDepth;
    float4 ColorScale;
    float4 UVOffset;
    float4 ClipPlane;
    // SDrawUniformsSDL::Material: the object-to-root matrix (mload44, row
    // vectors), the eye in root and object space, and Common.fx's wobble
    // (fWobbleWaveLength, fWobbleUSpeed, fWobbleVSpeed, fWobblePosAmplitude;
    // fWobbleNorAmplitude and vEngineTime).
    row_major float4x4 ObjectToRoot;
    float4 EyeRoot;
    float4 EyeObject;
    float4 Wobble;
    float4 Wobble2;
    float4 FadeDist;            // gm_vAlphaFadeDistScaleOffset
    float4 FadeAngle;           // gm_vAlphaFadeAngleScaleOffset
    float4 TechniqueVS;         // x: Technique, y: 1 with the alpha fade, zw: the texture scroll
    float4 ReflectionTint;      // v4ReflectionColor rgb
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> Diffuse : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState DiffuseSampler : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D<float4> NormalMap : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState NormalMapSampler : register(s1, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
Texture2D<float4> SpecularMask : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
SamplerState SpecularMaskSampler : register(s2, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
TextureCube<float4> Environment : register(t3, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
SamplerState EnvironmentSampler : register(s3, space2);
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]]
Texture2D<float4> ReflectionMask : register(t4, space2);
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]]
SamplerState ReflectionMaskSampler : register(s4, space2);
[[vk::combinedImageSampler]] [[vk::binding(5, 2)]]
Texture2D<float4> ReflectionFallOff : register(t5, space2);
[[vk::combinedImageSampler]] [[vk::binding(5, 2)]]
SamplerState ReflectionFallOffSampler : register(s5, space2);
// Slot 6: the illumination map for static meshes, the translucency map
// (mapTranslucency) for skinned SkinCloth ones.
[[vk::combinedImageSampler]] [[vk::binding(6, 2)]]
Texture2D<float4> Illumination : register(t6, space2);
[[vk::combinedImageSampler]] [[vk::binding(6, 2)]]
SamplerState IlluminationSampler : register(s6, space2);
#define Translucent Illumination
#define TranslucentSampler IlluminationSampler
[[vk::combinedImageSampler]] [[vk::binding(7, 2)]]
Texture2D<float4> Parallax : register(t7, space2);
[[vk::combinedImageSampler]] [[vk::binding(7, 2)]]
SamplerState ParallaxSampler : register(s7, space2);
[[vk::combinedImageSampler]] [[vk::binding(8, 2)]]
Texture2D<float4> NormalDetail : register(t8, space2);
[[vk::combinedImageSampler]] [[vk::binding(8, 2)]]
SamplerState NormalDetailSampler : register(s8, space2);

[[vk::binding(0, 3)]]
cbuffer FragmentUniforms : register(b0, space3)
{
    float4 AlphaTest;
    float4 FogColor;
    float4 Modulate;
    float4 BoneDirection[3];
    float4 BoneColor[3];
    float4 BoneAmbient;
    // SFragmentUniformsSDL::Material (zoldviewpcmaterialsdl.cpp, EPcMaterialUniform).
    float4 SpecularColor;       // rgb, w: v4SpecularPower x
    float4 ReflectionColor;     // rgb, w: vReflectionLevel
    float4 IlluminationColor;   // rgba
    float4 BumpScale;           // xy: v4BumpScale, zw: v4BumpDetailScale
    float4 ParallaxTerms;       // xy: vBumpDetailTileFactor, z: vParallaxScale, w: vParallaxBias
    float4 Switches;            // x bump, y specular, z reflection, w illumination
    float4 Switches2;           // x parallax, y bump detail, z blend, w vSpecularLevel
    float4 Terms;               // x: the parallax texture-coordinate scale, y: opacity, z: fRimLightStrength, w: skin switches (1 rim, 2 translucency)
    float4 RimLight;            // v4RimLightColor rgb, w: fRimLightPower
    float4 SubSurface;          // v4SubSurfaceColor rgb, w: fSubSurfaceTransparency
    float4 TechniquePS;         // x: Technique, y: the blend (1 One/InvSrcAlpha, 2 Zero/InvSrcColor), zw: 1 / target width, height
    float4 Refraction;          // gm_vRefraction2DColor rgb, w: gm_vRefraction2DScale (0: no refraction pass)
    float4 Fresnel;             // gm_vFresnelMin, gm_vFresnelMax, gm_vFresnelPow, w: 1 with the refraction pass
    float4 MirrorTerms;         // x MirrorEnabled, y MirrorMaskEnabled, zw gm_vMirrorBumpScale
    float4 Aniso;               // v4AnisoColor rgb, w: 1 with an anisoMap
    float4 SkinTerms;           // x: v4BonesLights[6].a for skinned reflections, yzw: v4DiffuseColor rgb for skinned diffuse
};

// The effect file (EPcMatFxTechnique, pcmaterialfx.h).
static const float TECH_STANDARD = 0.0;
static const float TECH_GLOW = 1.0;
static const float TECH_GLASS = 2.0;
static const float TECH_GLASS_SURFACE = 3.0;
static const float TECH_MIRROR = 4.0;
static const float TECH_ANISOTROPIC = 5.0;
static const float TECH_REFRACTION_MASK = 16.0;     // zoldviewpcmaterialsdl.cpp PCMAT_TECH_REFRACTION_MASK

// Slots the classes share: the illumination map's for Glass's
// gm_mapRefraction2DMask, Mirror's mapMirrorMask and Anisotropic's anisoMap;
// the parallax map's for the frame copy (Glass) and mapMirrorColor (Mirror).
#define TechniqueMap Illumination
#define TechniqueMapSampler IlluminationSampler
#define FrameCopy Parallax
#define FrameCopySampler ParallaxSampler

static const float GS_COLOR_SCALE = 255.0 / 128.0;
static const float NORMAL_SCALE = 255.0 / 127.0;
static const float NORMAL_BIAS = 128.0 / 127.0;

// pow() for a base that can be 0. DXC emits GLSL.std.450 Pow, whose result
// SPIR-V leaves undefined for some bases, and on the Vulkan driver the port
// was measured on pow(saturate(x), y) with x <= 0 and y > 0 gave NaN, which
// left single white pixels on characters' seams and edges
// (docs/development/port/pc-data.md "Seams and white dots"). A zero base
// gives 0, the power's limit for a positive exponent.
float SafePow(float Base, float Exponent)
{
    return Base > 0.0 ? pow(Base, Exponent) : 0.0;
}

// normalize() that gives 0 for a zero vector (an unlit vertex's light
// direction, an unused bone light) instead of NaN, which a later multiply by
// zero would spread over the pixel.
float3 SafeNormalize(float3 v)
{
    return v * rsqrt(max(dot(v, v), 1e-12));
}

// Common.fx CalculateTangentSpace: v along the three axes.
float3 ToTangent(float3 v, float3 Tangent, float3 Binormal, float3 Normal)
{
    return float3(dot(Tangent, v), dot(Binormal, v), dot(Normal, v));
}

// The PC meshes' tangents are unit vectors; a plain strips record has none.
bool HasTangent(float3 Tangent)
{
    return dot(Tangent, Tangent) >= 1e-8;
}

VSOutput VSPcMaterial(VSInput Input)
{
    VSOutput Output;
    float3 Position = Input.Position.xyz;
    float3 Normal = Input.Normal;
    // Standard20.fx AmbientHQ_VS20 with WOBBLEENABLED: a wave along the
    // normal, cos(length * (time - u * uspeed - v * vspeed)). No shipped
    // material enables it.
    if (Wobble.x != 0.0) {
        float fWobble = cos(Wobble.x * (Wobble2.y - Input.UV.x * Wobble.y - Input.UV.y * Wobble.z));
        Position += Wobble.w * Normal * fWobble;
        Normal.x += Wobble2.x * fWobble;
    }
    Output.Position = mul(float4(Position, 1.0), ObjectToClip);
    // Common.fx CalcTextureCoords: gm_vScrollPosition added to the UVs.
    Output.UV = Input.UV + UVOffset.xy + TechniqueVS.zw;
    // The colour is the PC's byte, 255 for 1.0; the pixel shader reads the
    // PS2's 128. The alpha is in the PS2's units already.
    float4 VertexColor = float4(Input.Color.rgb / GS_COLOR_SCALE, Input.Color.a);
    Output.Color = saturate(VertexColor * ColorScale);
    Output.RawColor = VertexColor;
    Output.MatColor = ColorScale;
    WRITE_CLIP_DISTANCE(Output, dot(Output.Position, ClipPlane));
    float3x3 Rotation = (float3x3)ObjectToRoot;
    // Root space is the PC's cube space (m34ObjToCubeSpace, PC 0x00491ea0:
    // the object's world rotation), so the reflection vector indexes the
    // cube map as it is.
    Output.Tangent = mul(Input.Tangent, Rotation);
    Output.Binormal = mul(Input.Binormal, Rotation);
    Output.Normal = mul(Normal, Rotation);
    float3 WorldPosition = mul(float4(Position, 1.0), ObjectToRoot).xyz;
    Output.EyeDir = EyeRoot.xyz - WorldPosition;
    // AmbientHQ_VS20 turns the light, the eye and the half vector into
    // tangent space here and lets the rasteriser blend them, so a lamp close
    // to a large polygon lights it by its corners. A mesh without tangents
    // keeps them in root space for the pixel's own frame (ShadePcMaterial).
    Output.LightDir = mul(Input.LightDir, Rotation);
    Output.EyeUnit = Output.EyeDir;
    if (HasTangent(Input.Tangent)) {
        Output.LightDir = ToTangent(Output.LightDir, Output.Tangent, Output.Binormal, Output.Normal);
        Output.EyeUnit = ToTangent(Output.EyeUnit, Output.Tangent, Output.Binormal, Output.Normal);
    }
    Output.EyeUnit = SafeNormalize(Output.EyeUnit);
    Output.HalfFade.xyz = SafeNormalize(Output.LightDir + Output.EyeUnit);
    // Common.fx:714 uses radial Euclidean eye distance when FogDepth.w > 0.5 (PC mode).
    float fFogDist = FogDepth.w > 0.5 ? length(Output.EyeDir) : Output.Position.w;
    Output.ReflectionFog.w = saturate(fFogDist * FogDepth.x + FogDepth.y);
    // The PC's two light streams, with the vertex colour but not
    // v4DiffuseColor (LightsStreamByte, lightssdl.cpp).
    Output.Ambient = Input.Ambient.rgb;
    Output.LightColor = Input.LightColor.rgb;
    // Reflection_VS20: the vertex light without the bump, in a colour
    // register, which holds 0 to 1.
    Output.ReflectionFog.rgb = saturate(ReflectionTint.rgb * (max(dot(Normal, Input.LightDir), 0.0) * Output.LightColor + Output.Ambient));
    // Common.fx CalculateAlphaFade, per vertex: the distance fade (two
    // ramps) times the angle fade between Alpha2 and Alpha1. Lengths and
    // angles are the same in root space as in object space.
    Output.HalfFade.w = 1.0;
    if (TechniqueVS.y != 0.0) {
        float3 EyeToVertex = Output.EyeDir;
        float fLength = max(length(EyeToVertex), 1e-6);
        float2 Distance = saturate(fLength * FadeDist.xy + FadeDist.zw);
        float fCosAngle = saturate(dot(EyeToVertex, Output.Normal) / fLength);
        float fAngle = saturate(fCosAngle * FadeAngle.x + FadeAngle.y);
        Output.HalfFade.w = Distance.x * Distance.y * lerp(FadeAngle.w, FadeAngle.z, fAngle);
    }
    return Output;
}

// PcMaterialOpaqueVariant selects these only for textured Standard draws
// without alpha testing, parallax, detail, blending, rim or illumination.
#if defined(BUMP_SPECULAR) || defined(BUMP_SPECULAR_REFLECTION)
#define NO_ALPHA_TEST
#define FIXED_BUMP_SPECULAR
#endif

bool AlphaPasses(float Alpha)
{
#ifdef NO_ALPHA_TEST
    return true;
#else
    float Reference = AlphaTest.y;
    if (AlphaTest.x == 2.0)
        return Alpha < Reference;
    if (AlphaTest.x == 3.0)
        return Alpha <= Reference;
    if (AlphaTest.x == 4.0)
        return abs(Alpha - Reference) < 0.5 / 255.0;
    if (AlphaTest.x == 5.0)
        return Alpha >= Reference;
    if (AlphaTest.x == 6.0)
        return Alpha > Reference;
    if (AlphaTest.x == 7.0)
        return abs(Alpha - Reference) >= 0.5 / 255.0;
    return true;
#endif
}

// Common.fx CalculateBumpNormalPS: x and y of the normal map (the port
// decodes the PC's .ag to .rg) times v4BumpScale, plus the detail map's, and
// z rebuilt.
float3 BumpNormal(float2 UV, bool bBump, bool bDetail)
{
    if (!bBump)
        return float3(0.0, 0.0, 1.0);
    float2 Bump = (NormalMap.Sample(NormalMapSampler, UV).rg * NORMAL_SCALE - NORMAL_BIAS) * BumpScale.xy;
    if (bDetail)
        Bump += (NormalDetail.Sample(NormalDetailSampler, UV * ParallaxTerms.xy).rg * NORMAL_SCALE - NORMAL_BIAS) * BumpScale.zw;
    return float3(Bump, sqrt(saturate(1.0 - dot(Bump, Bump))));
}

// Common.fx CalculateFresnelTerm.
float FresnelTerm(float fCosAngle)
{
    return lerp(Fresnel.x, Fresnel.y, SafePow(saturate(1.0 - fCosAngle), Fresnel.z));
}

// Glass.fx and GlassSurface.fx: the frame behind (mapRefraction2D, a copy of
// the frame made before the glass is drawn) at the pixel less the bump
// offset, or undistorted where the offset sample is not on a refracting
// surface (the RefractionMask technique's alpha in the copy).
float3 RefractedFrame(float2 Coords, float3 Bump)
{
    float4 Distorted = FrameCopy.Sample(FrameCopySampler, Coords - Bump.xy * Refraction.w);
    if (Fresnel.w != 0.0 && Distorted.a > 0.9)
        return Distorted.rgb;
    return FrameCopy.Sample(FrameCopySampler, Coords).rgb;
}

// The blend factors the PS2 equation lacks: One, InvSrcAlpha
// (TRANSADD_ON_OPAQUE, TechniquePS.y == 1), Zero, InvSrcColor (SHADOW, 2),
// and premultiplied PCBLEND_TRANS (One, InvSrcAlpha with Color * Alpha + Added,
// TechniquePS.y == 3) so additive Reflection/Illuminate passes match PC's
// separate One/One pass at any opacity without clamping.
float4 Finish(float3 Color, float3 Added, float Alpha, float FogAmount, bool bBlended)
{
    Color = lerp(Color, FogColor.rgb, FogAmount);
    Added *= 1.0 - FogAmount;
    if (TechniquePS.y == 2.0)
        return float4(saturate(Color), Alpha);
    if (TechniquePS.y == 3.0)
        return float4(saturate(Color * Alpha + Added), Alpha);
    if (bBlended && TechniquePS.y == 0.0)
        Added /= max(Alpha, 1.0 / 255.0);
    return float4(saturate(Color + Added), Alpha);
}

// A tangent frame from the derivatives of the position and the texture
// coordinates, T along dP/du and B along dP/dv, as the PC meshes' are.
void DerivativeFrame(float3 dPdx, float3 dPdy, float2 UV, float3 N, out float3 Tangent, out float3 Binormal)
{
    float2 dUVdx = ddx(UV);
    float2 dUVdy = ddy(UV);
    float3 PerpY = cross(dPdy, N);
    float3 PerpX = cross(N, dPdx);
    Tangent = PerpY * dUVdx.x + PerpX * dUVdy.x;
    Binormal = PerpY * dUVdx.y + PerpX * dUVdy.y;
    float fMax2 = max(dot(Tangent, Tangent), dot(Binormal, Binormal));
    if (fMax2 > 1e-20 && fMax2 < 1e30) {
        float fScale = rsqrt(fMax2);
        Tangent *= fScale;
        Binormal *= fScale;
    } else {
        Tangent = float3(0.0, 0.0, 0.0);
        Binormal = float3(0.0, 0.0, 0.0);
    }
}

// An opaque Standard surface's reflection and illumination come after the
// shadows (the PC's layers; layerpassessdl.cpp): Switches.z and w are 2 then,
// this program leaves them out and draws them alone with bAddedOnly.
float4 ShadePcMaterial(VSOutput Input, const bool bAddedOnly)
{
#ifdef NO_ALPHA_TEST
    // DrawListSubmit selects this variant only for opaque Standard
    // materials. Keep the glass, glow and mirror paths out of that pipeline.
    const float fTechnique = TECH_STANDARD;
#else
    float fTechnique = bAddedOnly ? TECH_STANDARD : TechniquePS.x;
    // Glass.fx and GlassSurface.fx RefractionMask: alpha 1 in the frame copy
    // where a refracting surface is (only alpha is written).
    if (fTechnique >= TECH_REFRACTION_MASK)
        return float4(0.0, 0.0, 0.0, 1.0);
    // Glow without reflection never needs the tangent frame, normal map,
    // or specular calculation.
    if (fTechnique == TECH_GLOW && Switches.z == 0.0) {
        float4 Base = Modulate.x != 0.0 ? Diffuse.Sample(DiffuseSampler, Input.UV) : float4(1.0, 1.0, 1.0, 1.0);
        float Opacity = Modulate.x != 0.0 ? Base.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE : Input.Color.a * GS_COLOR_SCALE;
        Opacity = saturate(Opacity) * Input.HalfFade.w;
        if (!AlphaPasses(Opacity))
            discard;
        return Finish(Input.Color.rgb * GS_COLOR_SCALE * Base.rgb, float3(0.0, 0.0, 0.0), Opacity, Input.ReflectionFog.w * FogColor.a, Switches2.z != 0.0);
    }
#endif
#ifdef FIXED_BUMP_SPECULAR
#ifdef BUMP_SPECULAR_REFLECTION
    const float4 Features = float4(1, 1, 1, 0);
#else
    const float4 Features = float4(1, 1, 0, 0);
#endif
    const float3 Extras = float3(0, 0, 0);
    const bool bTextured = true;
    const bool bRim = false;
#else
    float4 Features = Switches;
    float3 Extras = Switches2.xyz;
    bool bTextured = Modulate.x != 0.0;
    bool bRim = fmod(Terms.w, 2.0) != 0.0;
#endif
    float3 Tangent = Input.Tangent;
    float3 Binormal = Input.Binormal;
    float3 Normal = Input.Normal;
    // In tangent space, blended from the vertices' (VSPcMaterial).
    float3 LightTangent = Input.LightDir;
    float3 EyeTangent = Input.EyeUnit;
    float3 HalfTangent = Input.HalfFade.xyz;
    // A plain strips record has no tangent stream: the frame is rebuilt from
    // the derivatives, as the PC meshes' tangents are dP/du and dP/dv.
    if (!HasTangent(Tangent)) {
        // The eye position is constant, so position derivatives come from
        // the negative of the interpolated eye vector.
        DerivativeFrame(-ddx(Input.EyeDir), -ddy(Input.EyeDir), Input.UV, SafeNormalize(Normal), Tangent, Binormal);
        LightTangent = ToTangent(LightTangent, Tangent, Binormal, Normal);
        EyeTangent = ToTangent(EyeTangent, Tangent, Binormal, Normal);
        HalfTangent = ToTangent(HalfTangent, Tangent, Binormal, Normal);
    }
    float2 UV = Input.UV;
    // CalculateTexCoordsPS: the parallax offset, eye.xy times the height
    // scaled and biased, times the vertex's 4 / vParallax.
    if (Extras.x != 0.0 && fTechnique == TECH_STANDARD)
        UV += SafeNormalize(EyeTangent).xy * (Parallax.Sample(ParallaxSampler, UV).r * ParallaxTerms.z - ParallaxTerms.w) * Terms.x;
    float4 Texel = Diffuse.Sample(DiffuseSampler, UV);
    if (!bTextured)
        Texel = float4(1.0, 1.0, 1.0, 1.0);
    float Alpha = Texel.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE;
    if (!bTextured)
        Alpha = Input.Color.a * GS_COLOR_SCALE;
    Alpha = saturate(Alpha);
    // The Standard pass and its inverse depth-write pass need the same
    // diffuse alpha. Reject the other half before fetching material maps.
    if (fTechnique == TECH_STANDARD && !AlphaPasses(Alpha * Input.HalfFade.w))
        discard;
    float3 Bump = BumpNormal(UV, Features.x != 0.0, Extras.y != 0.0);
    // The cube space of the reflection is root space.
    float3 BumpWorld = Tangent * Bump.x + Binormal * Bump.y + Normal * Bump.z;
    float3 VertexColor = Input.RawColor.rgb * GS_COLOR_SCALE;
    float3 DiffuseColor = Input.MatColor.rgb;
    // The light streams after the shader's doubling.
    float3 StreamAmbient = Input.Ambient * 2.0;
    float3 StreamLight = Input.LightColor * 2.0;
    float3 Ambient = StreamAmbient * DiffuseColor;
    float3 LightColor = StreamLight * DiffuseColor;
    float FogAmount = Input.ReflectionFog.w * FogColor.a;
    bool bBlended = Extras.z != 0.0;
    float2 ScreenCoords = Input.Position.xy * TechniquePS.zw;
    float3 LightUnit = SafeNormalize(LightTangent);
    // Glass.fx builds the half vector at the pixel, the others at the vertex.
    float3 Half = SafeNormalize(fTechnique == TECH_GLASS || fTechnique == TECH_GLASS_SURFACE ? LightUnit + SafeNormalize(EyeTangent) : HalfTangent);
    float3 SpecMask = float3(0.0, 0.0, 0.0);
    float fSpecular = 0.0;
    if (Features.y != 0.0) {
        SpecMask = SpecularMask.Sample(SpecularMaskSampler, UV).rgb;
        fSpecular = SafePow(saturate(dot(Bump, Half)), SpecularColor.w) * Switches2.w;
    }

    // Glow20.fx: unlit, the vertex colour times v4DiffuseColor times the
    // texture, its alpha faded (Ambient_PS10); its Reflection pass adds the
    // cube map times the mask, the vertex colour and the fall-off.
    if (fTechnique == TECH_GLOW) {
        Alpha *= Input.HalfFade.w;
        if (!AlphaPasses(Alpha))
            discard;
        float3 Added = float3(0.0, 0.0, 0.0);
        if (Features.z != 0.0) {
            float3 Cube = Environment.Sample(EnvironmentSampler, reflect(-Input.EyeDir, BumpWorld)).rgb;
            float3 Mask = ReflectionMask.Sample(ReflectionMaskSampler, UV).rgb;
            float FallOffU = 1.0 - saturate(EyeTangent.z);
            float3 FallOff = ReflectionFallOff.Sample(ReflectionFallOffSampler, float2(FallOffU, FallOffU)).rgb;
            Added = Mask * Cube * saturate(VertexColor * Input.HalfFade.w) * FallOff;
        }
        return Finish(Input.Color.rgb * GS_COLOR_SCALE * Texel.rgb, Added, Alpha, FogAmount, bBlended);
    }

    // Glass.fx AmbientHQ_PS20 (the Refraction layer): the lit diffuse without
    // the ambient, over the refracted frame by the texture's alpha, plus the
    // specular; opaque. The Reflection layer is Standard's.
    if (fTechnique == TECH_GLASS || fTechnique == TECH_GLASS_SURFACE) {
        float3 Color = float3(0.0, 0.0, 0.0);
        if (fTechnique == TECH_GLASS) {
            float3 Lit = saturate(dot(LightUnit, Bump)) * StreamLight * DiffuseColor * Texel.rgb;
            if (Features.y != 0.0)
                Color += fSpecular * StreamLight * SpecularColor.rgb * SpecMask;
            if (Fresnel.w != 0.0) {
                float3 RefractMask = TechniqueMap.Sample(TechniqueMapSampler, UV).rgb;
                Color += lerp(RefractedFrame(ScreenCoords, Bump) * Refraction.rgb * RefractMask, Lit, Texel.a);
            }
        } else {
            // GlassSurface.fx: the specular in v4SpecularColor alone (no light
            // colour), plus the refracted frame (Reflection2D, the planar
            // reflection, is not drawn: no shipped GlassSurface enables it).
            if (Features.y != 0.0)
                Color += 2.0 * fSpecular * SpecularColor.rgb * SpecMask;
            if (Fresnel.w != 0.0)
                Color += RefractedFrame(ScreenCoords, Bump) * Refraction.rgb;
        }
        float3 Added = float3(0.0, 0.0, 0.0);
        if (Features.z != 0.0) {
            float3 Cube = Environment.Sample(EnvironmentSampler, reflect(-Input.EyeDir, BumpWorld)).rgb;
            float3 Mask = ReflectionMask.Sample(ReflectionMaskSampler, UV).rgb;
            float FallOffU = 1.0 - saturate(EyeTangent.z);
            float3 FallOff = ReflectionFallOff.Sample(ReflectionFallOffSampler, float2(FallOffU, FallOffU)).rgb;
            Added = Mask * Cube * Input.ReflectionFog.rgb * FallOff * ReflectionColor.w;
        }
        return Finish(Color, Added, 1.0, FogAmount, false);
    }

    // Mirror.fx ReflectionHQ_PS20 over the planar reflection the PS2 mirror
    // drew into the frame (the PC's mapReflection2D at this pixel): written
    // premultiplied (One, InvSrcAlpha), so the frame is the reflection.
    if (fTechnique == TECH_MIRROR) {
        float3 Lit = (StreamAmbient + saturate(dot(LightTangent, Bump)) * StreamLight) * DiffuseColor;
        float3 Source;
        float fKeep;
        // PC textures decode alpha directly into 0..255 (0.0..1.0), unlike PS2 0x80 = 1.0.
        float4 MirrorColor = FrameCopy.Sample(FrameCopySampler, UV);
        float4 MirrorMask = TechniqueMap.Sample(TechniqueMapSampler, UV);
        float fTexelAlpha = Texel.a;
        if (MirrorTerms.x != 0.0 && MirrorTerms.y != 0.0) {
            // lerp(lerp(mirror * lit, reflection, mask.a), colour * lit, colour.a)
            Source = Texel.rgb * Lit * (1.0 - MirrorMask.a) * (1.0 - MirrorColor.a) + MirrorColor.rgb * Lit * MirrorColor.a;
            fKeep = MirrorMask.a * (1.0 - MirrorColor.a);
        } else if (MirrorTerms.x != 0.0) {
            // lerp(reflection, mirror * lit, mirror.a)
            Source = Texel.rgb * Lit * fTexelAlpha;
            fKeep = 1.0 - fTexelAlpha;
        } else if (MirrorTerms.y != 0.0) {
            // lerp(colour * lit, reflection, mask.a)
            Source = MirrorColor.rgb * Lit * (1.0 - MirrorMask.a);
            fKeep = MirrorMask.a;
        } else {
            Source = float3(0.0, 0.0, 0.0);
            fKeep = 1.0;
        }
        if (Features.y != 0.0)
            Source += fSpecular * StreamLight * SpecularColor.rgb * SpecMask;
        // The fog over the whole mix: the reflection keeps fKeep of the
        // frame less the fog's share.
        Source = Source * (1.0 - FogAmount) + FogColor.rgb * FogAmount;
        // A Mirror surface the PS2 mirror cannot draw (its bound is not flat:
        // M09's water mirror) has no reflection behind it: black.
        if (Refraction.w != 0.0)
            return float4(saturate(Source), 1.0);
        return float4(saturate(Source), 1.0 - fKeep * (1.0 - FogAmount));
    }

    // Anisotropic20.fx AmbientHQ_PS20: the ambient times the texel, plus the
    // anisoMap looked up at (N.L, N.H): its colour times the light and the
    // texel, its alpha times v4AnisoColor and the light.
    if (fTechnique == TECH_ANISOTROPIC) {
        float2 Lookup = float2(saturate(dot(Bump, LightTangent)), saturate(dot(Bump, Half)));
        float4 Ani = Aniso.w != 0.0 ? TechniqueMap.Sample(TechniqueMapSampler, Lookup) : float4(1.0, 1.0, 1.0, 1.0);
        float3 Color = (StreamAmbient + Ani.rgb * StreamLight) * DiffuseColor * Texel.rgb + Ani.a * StreamLight * Aniso.rgb;
        if (!AlphaPasses(Alpha))
            discard;
        return Finish(Color, float3(0.0, 0.0, 0.0), Alpha, FogAmount, bBlended);
    }

    // AmbientHQ_PS20: (ambient + saturate(L . N) light) times the texel, plus
    // the specular term (OUT.Specular = v4LightCol * v4SpecularColor, without
    // v4DiffuseColor), doubled (the doubling is in the units).
    float3 Color = (Ambient + saturate(dot(LightTangent, Bump)) * LightColor) * Texel.rgb;
    if (Features.y != 0.0)
        Color += fSpecular * StreamLight * SpecularColor.rgb * SpecMask;
    // Cloth20.fx AmbientHQ_PS20: view/light dependent rim lighting for static
    // and rigid SkinCloth meshes (doubled to match Color's post-*2 units).
    if (bRim) {
        float3 EyeUnit = SafeNormalize(EyeTangent);
        float fCosViewNormal = dot(Bump, EyeUnit);
        float fSinViewNormal = saturate(1.0 - fCosViewNormal * fCosViewNormal);
        float fBackLightStrength = SafePow(fSinViewNormal, RimLight.w);
        Color += saturate(dot(-EyeUnit, LightTangent)) * fBackLightStrength * RimLight.rgb * Terms.z * 2.0;
    }
    // Standard20.fx's Ambient alpha carries CalculateAlphaFade too.
    Alpha *= Input.HalfFade.w;

    // Reflection_PS20, added (One, One; black fog): the cube map in the
    // direction reflect(-eye, bump normal), times the mask, the fall-off at
    // 1 - eye.z, the level and the vertices' light in v4ReflectionColor
    // (VSPcMaterial), without the Ambient pass's doubling.
    float3 Added = float3(0.0, 0.0, 0.0);
    if (bAddedOnly ? Features.z != 0.0 : Features.z == 1.0) {
        float3 Reflected = reflect(-Input.EyeDir, BumpWorld);
        float3 Cube = Environment.Sample(EnvironmentSampler, Reflected).rgb;
        float3 Mask = ReflectionMask.Sample(ReflectionMaskSampler, UV).rgb;
        float FallOffU = 1.0 - saturate(EyeTangent.z);
        float3 FallOff = ReflectionFallOff.Sample(ReflectionFallOffSampler, float2(FallOffU, FallOffU)).rgb;
        Added += Mask * Cube * Input.ReflectionFog.rgb * FallOff * ReflectionColor.w;
    }
    // Illuminate_PS20, added (SrcAlpha, One; black fog): the texel times the
    // illumination map, vertex colour and v4IlluminationColor, with alpha
    // cBase.a * cIllum.a * IN.vVertexCol.a * v4Opacity.a (Alpha carries
    // cBase.a * IN.vVertexCol.a * v4Opacity.a and the alpha fade).
    if (bAddedOnly ? Features.w != 0.0 : Features.w == 1.0) {
        float4 Glow = Illumination.Sample(IlluminationSampler, UV);
        float GlowAlpha = Alpha * Glow.a;
        Added += Texel.rgb * Glow.rgb * VertexColor * IlluminationColor.rgb * GlowAlpha;
    }
    if (bAddedOnly)
        return float4(saturate(Added * (1.0 - FogAmount)), 0.0);
    return Finish(Color, Added, Alpha, FogAmount, bBlended);
}

float4 PSPcMaterial(VSOutput Input) : SV_Target0
{
    return ShadePcMaterial(Input, false);
}

float4 PSPcMaterialAdded(VSOutput Input) : SV_Target0
{
    return ShadePcMaterial(Input, true);
}

// ---------------------------------------------------------------------------
// Skinned objects (PC-data mode with pc_shading): the PC's skinned Standard
// and SkinCloth techniques (Standard20.fx AmbientHQ_MPS_PS20, Skin20.fx
// AmbientHQ_MPS_PS20 and the DiffuseBumpSpecularTransRimLight Lighting pass)
// lit by the bone draw's three directional lights and ambient, the PC's own
// v4BonesLights model. The vertex is the bone draw's (zoldviewbonessdl.cpp):
// the skinned object-space position, and the skinned normal in the colour as
// the per-pixel character lighting passes it. The tangent frame is rebuilt
// per pixel from the position and texture-coordinate derivatives: the PC
// meshes' tangents and binormals are dP/du and dP/dv (measured on M05_main:
// 28,013 and 28,406 of 29,397 skinned triangles within 60 degrees).

struct VSSkinOutput
{
    precise float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    float4 Color : TEXCOORD1;
    float Fog : TEXCOORD2;
    float3 ObjectPosition : TEXCOORD3;
    // The object's rotation into root (cube) space, for the reflection.
    float3 Rotation0 : TEXCOORD4;
    float3 Rotation1 : TEXCOORD5;
    float3 Rotation2 : TEXCOORD6;
    float3 EyeDir : TEXCOORD7;
    CLIP_DISTANCE_OUTPUT
};

struct VSSkinInput
{
    [[vk::location(0)]] float4 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    [[vk::location(2)]] float4 Color : TEXCOORD2;
};

static const float BONE_NORMAL_SCALE = 63.0;
static const float BONE_COLOR_MAX = 255.0;

VSSkinOutput VSPcSkin(VSSkinInput Input)
{
    VSSkinOutput Output;
    Output.Position = mul(Input.Position, ObjectToClip);
    Output.UV = Input.UV + UVOffset.xy;
    Output.Color = Input.Color;
    Output.EyeDir = EyeObject.xyz - Input.Position.xyz;
    float fFogDist = FogDepth.w > 0.5 ? length(Output.EyeDir) : Output.Position.w;
    Output.Fog = saturate(fFogDist * FogDepth.x + FogDepth.y);
    WRITE_CLIP_DISTANCE(Output, dot(Output.Position, ClipPlane));
    Output.ObjectPosition = Input.Position.xyz;
    Output.Rotation0 = ObjectToRoot[0].xyz;
    Output.Rotation1 = ObjectToRoot[1].xyz;
    Output.Rotation2 = ObjectToRoot[2].xyz;
    return Output;
}

float4 ShadePcSkin(VSSkinOutput Input, const bool bAddedOnly)
{
    float3 Normal = SafeNormalize(Input.Color.rgb * 2.0 - 1.0);
    float3 Position = Input.ObjectPosition;
    float2 UV = Input.UV;
    // The cotangent frame: T along dP/du, B along dP/dv.
    float3 Tangent;
    float3 Binormal;
    DerivativeFrame(ddx(Position), ddy(Position), UV, Normal, Tangent, Binormal);
    float3 Bump = BumpNormal(UV, Switches.x != 0.0, Switches2.y != 0.0);
    float3 BumpRaw = Tangent * Bump.x + Binormal * Bump.y + Normal * Bump.z;
    float3 BumpObject = dot(BumpRaw, BumpRaw) > 1e-12 ? SafeNormalize(BumpRaw) : Normal;
    float3 Eye = SafeNormalize(Input.EyeDir);

    float4 Texel = Diffuse.Sample(DiffuseSampler, UV);
    if (Modulate.x == 0.0)
        Texel = float4(1.0, 1.0, 1.0, 1.0);
    // AmbientHQ_MPS_PS20: the three bone lights per pixel on the bump normal
    // plus the ambient, then the specular of each light.
    float3 Light = BoneAmbient.rgb;
    float3 Specular = float3(0.0, 0.0, 0.0);
    float3 Rim = float3(0.0, 0.0, 0.0);
    float3 Mask = SpecularMask.Sample(SpecularMaskSampler, UV).rgb;
    float fCosViewNormal = saturate(dot(BumpObject, Eye));
    float fRim = SafePow(1.0 - fCosViewNormal * fCosViewNormal, RimLight.w) * Terms.z;
    float3 Translucency = Translucent.Sample(TranslucentSampler, UV).rgb;
    float fTranslucency = abs(dot(Translucency, -Eye)) * SubSurface.w;
    for (uint k = 0; k != 3; k++) {
        float3 Direction = BoneDirection[k].xyz;
        float3 LightColor = BoneColor[k].rgb;
        Light += LightColor * max(0.0, dot(Direction, BumpObject * BONE_NORMAL_SCALE));
        // Safe normalisations: an unused bone light has no direction.
        float3 LightUnit = Direction * rsqrt(max(dot(Direction, Direction), 1e-12));
        float3 HalfVector = LightUnit + Eye;
        if (Switches.y != 0.0)
            Specular += LightColor * SafePow(saturate(dot(BumpObject, HalfVector * rsqrt(max(dot(HalfVector, HalfVector), 1e-12)))), SpecularColor.w);
        // DiffuseBumpSpecularTransRimLight_PS20: the back light, strongest
        // where the light is behind the surface as the eye sees it, at
        // grazing angles, and the translucency through it.
        float fBehind = saturate(dot(-Eye, LightUnit));
        if (Terms.w != 0.0)
            Rim += LightColor * fBehind * ((fmod(Terms.w, 2.0) != 0.0 ? fRim * RimLight.rgb : float3(0.0, 0.0, 0.0)) +
                                            (Terms.w >= 2.0 ? SubSurface.rgb * fTranslucency : float3(0.0, 0.0, 0.0)));
    }
    // PC Standard20.fx/Skin20.fx: v4DiffuseColor (SkinTerms.yzw) multiplies only
    // diffuse Light; Specular, Rim, SubSurface and Reflection use unmultiplied lights.
    float3 Lit = min(Light * SkinTerms.yzw, BONE_COLOR_MAX) / BONE_COLOR_MAX;
    float3 Color = Texel.rgb * Lit * GS_COLOR_SCALE;
    float3 Added = Specular / BONE_COLOR_MAX * GS_COLOR_SCALE * Mask * SpecularColor.rgb * Switches2.w;
    Added += Rim / BONE_COLOR_MAX * GS_COLOR_SCALE;
    float Alpha = saturate(Texel.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE);
    if (Modulate.x == 0.0)
        Alpha = saturate(Input.Color.a * GS_COLOR_SCALE);
    // Glass.fx AmbientMPS: the lit texel over the refracted frame by the
    // texel's alpha. Every skinned Glass material (spectacles) has a
    // refraction scale of 0, so the refracted frame is the frame itself and
    // the record's alpha blend gives the PC's mix.
    if (TechniquePS.x == TECH_GLASS)
        Alpha = Texel.a;
    if (!AlphaPasses(Alpha))
        discard;
    // ReflectionMPS (Standard20.fx Reflection_PS20 with ReflectionMPS_VS20):
    // the cube map in reflect(-eye, bump normal) in cube (root) space, times
    // the mask, the fall-off, v4ReflectionColor, v4BonesLights[6].a and the
    // level.
    float3 Reflection = float3(0.0, 0.0, 0.0);
    if (Switches.z > 0.5 && (bAddedOnly || Switches.z < 1.5)) {
        float3 Reflected = reflect(-Eye, BumpObject);
        float3 RootReflected = Reflected.x * Input.Rotation0 + Reflected.y * Input.Rotation1 + Reflected.z * Input.Rotation2;
        float3 Cube = Environment.Sample(EnvironmentSampler, RootReflected).rgb;
        float3 RefMask = ReflectionMask.Sample(ReflectionMaskSampler, UV).rgb;
        float3 TangentEye = float3(dot(Tangent, Eye), dot(Binormal, Eye), dot(Normal, Eye));
        float FallOffU = 1.0 - saturate(TangentEye.z);
        float3 FallOff = ReflectionFallOff.Sample(ReflectionFallOffSampler, float2(FallOffU, FallOffU)).rgb;
        Reflection = RefMask * Cube * ReflectionColor.rgb * SkinTerms.x * FallOff * ReflectionColor.w;
    }
    float FogAmount = Input.Fog * FogColor.a;
    if (bAddedOnly)
        return float4(saturate(Reflection * (1.0 - FogAmount)), 0.0);
    Added += Reflection;
    Color = lerp(saturate(Color), FogColor.rgb, FogAmount);
    Added *= 1.0 - FogAmount;
    if (TechniquePS.y == 3.0)
        return float4(saturate(Color * Alpha + clamp(Added, 0.0, 4.0)), Alpha);
    if (Switches2.z != 0.0 || TechniquePS.x == TECH_GLASS)
        Added /= max(Alpha, 1.0 / 255.0);
    return float4(saturate(Color + clamp(Added, 0.0, 4.0)), Alpha);
}

float4 PSPcSkin(VSSkinOutput Input) : SV_Target0
{
    return ShadePcSkin(Input, false);
}

float4 PSPcSkinAdded(VSSkinOutput Input) : SV_Target0
{
    return ShadePcSkin(Input, true);
}

// ---------------------------------------------------------------------------
// The PC's Lighting pass for one lamp on a character (layerpassessdl.cpp):
// Standard20.fx Lighting_PS20, Skin20.fx and Cloth20.fx
// DiffuseBumpSpecular(Trans)RimLight_PS20, added to the picture before the
// shadows are multiplied into it. The lamp's rows take the place of the bone
// lights and of the reflection's: positions, normals and the rows that project
// them are in object space for a skinned mesh, in root space for the others.

#define LampAtlasU BoneDirection[0]         // the caster's tile: u and v over w, w the distance along the light
#define LampAtlasV BoneDirection[1]
#define LampAtlasW BoneDirection[2]
#define LampPosition BoneColor[0]           // w: the caster centre's distance
#define LampColor BoneColor[1]              // w: the projector (LAMP_*)
#define LampRange BoneColor[2]              // 1 + n^2 k, sqrt(k), the projector's hot spot, 1 with a tile
#define LampTile BoneAmbient                // the tile's lowest and highest u, v
#define LampTap ReflectionColor             // the shadow's taps' scale in u and v
#define LampProjectU IlluminationColor      // the lamp's cone: u and v over w, w the depth in it
#define LampProjectV Refraction
#define LampProjectW Fresnel
#define LampEye MirrorTerms                 // the eye in root space; w: the alpha the vertices' stands for
#define LampSquareSpecular Aniso.x          // 1: SkinCloth's Cloth class, whose specular colour counts twice
#define LampCoverage Aniso.y            // 1: a blended surface, which takes its alpha's share of the light
#define LampProjector ReflectionMask
#define LampProjectorSampler ReflectionMaskSampler
#define LampAtlas ReflectionFallOff
#define LampAtlasSampler ReflectionFallOffSampler

static const float LAMP_CONE = 1.0;
static const float LAMP_SQUARE = 2.0;
static const float LAMP_TEXTURE = 3.0;

// GetShadowMapPS's sixteen taps.
static const float2 LAMP_TAPS[16] = {
    float2(-0.000692, -0.000868), float2(-0.002347, 0.000450), float2(0.000773, -0.002042), float2(-0.001592, 0.001880),
    float2(-0.001208, -0.001198), float2(-0.000425, -0.000915), float2(-0.000050, 0.000105), float2(-0.000753, 0.001719),
    float2(-0.001855, -0.000004), float2(0.001140, -0.001212), float2(0.000684, 0.000273), float2(0.000177, 0.000647),
    float2(-0.001448, 0.002095), float2(0.000811, 0.000421), float2(0.000542, 0.001491), float2(0.000537, 0.002367)
};

// Common.fx GetShadowMapVS and PS: how much of the lamp the character himself
// lets through, from the depths of his tile.
float LampShadow(float3 Position, float3 Normal, float3 ToLight)
{
    float4 Moved = float4(Position + Normal * ((1.0 - max(0.0, dot(ToLight, Normal))) * 0.5) + ToLight * 1.25, 1.0);
    float Along = max(dot(LampAtlasW, Moved), 1e-3);
    float2 UV = float2(dot(LampAtlasU, Moved), dot(LampAtlasV, Moved)) / Along;
    float Depth = Along - LampPosition.w;
    float Lit = 0.0;
    [unroll]
    for (int i = 0; i < 16; i++)
        Lit += LampAtlas.SampleLevel(LampAtlasSampler, clamp(UV + LAMP_TAPS[i] * LampTap.xy, LampTile.xy, LampTile.zw), 0.0).r > Depth ? 1.0 : 0.0;
    return LampRange.w != 0.0 ? Lit / 16.0 : 1.0;
}

// Common.fx CalculateLightIntensity: the lamp's projected picture times its
// range.
float3 LampIntensity(float3 Position, float3 Delta)
{
    float4 Point = float4(Position, 1.0);
    float Depth = dot(LampProjectW, Point);
    float2 Place = float2(dot(LampProjectU, Point), dot(LampProjectV, Point)) / max(Depth, 1e-3);
    float3 Picture = float3(1.0, 1.0, 1.0);
    if (LampColor.w == LAMP_CONE) {
        float Share = saturate((length(Place) - LampRange.z) / (1.0 - LampRange.z));
        float Kept = 1.0 - Share;
        Picture = (Kept * Kept * (3.0 - 2.0 * Kept)).xxx;
    } else if (LampColor.w == LAMP_SQUARE) {
        float2 Share = saturate((abs(Place) - LampRange.z) / (1.0 - LampRange.z));
        float Kept = (1.0 - Share.x) * (1.0 - Share.y);
        Picture = (Kept * Kept * (3.0 - 2.0 * Kept)).xxx;
    } else if (LampColor.w == LAMP_TEXTURE) {
        Picture = LampProjector.Sample(LampProjectorSampler, float2(0.5 + 0.5 * Place.x, 0.5 - 0.5 * Place.y)).rgb;
    }
    if (LampColor.w != 0.0 && Depth <= 0.0)
        Picture = float3(0.0, 0.0, 0.0);
    float3 Scaled = Delta * LampRange.y;
    return Picture * saturate(LampRange.x - dot(Scaled, Scaled));
}

float4 ShadeLamp(float3 Position, float3 Normal, float3 Bump, float3 Eye, float3 Texel, float2 UV, float3 DiffuseColor, float FogAmount)
{
    float3 Delta = LampPosition.xyz - Position;
    float3 ToLight = SafeNormalize(Delta);
    float3 Color = saturate(dot(Bump, ToLight)) * Texel;
    float Behind = saturate(dot(-Eye, ToLight));
    if (fmod(Terms.w, 2.0) != 0.0) {
        float CosView = saturate(dot(Bump, Eye));
        Color += Behind * SafePow(1.0 - CosView * CosView, RimLight.w) * RimLight.rgb * Terms.z;
    }
    float3 Translucency = Translucent.Sample(TranslucentSampler, UV).rgb;
    if (Terms.w >= 2.0)
        Color += Behind * SubSurface.rgb * SubSurface.w * abs(dot(Translucency, Eye));
    Color *= DiffuseColor;
    float3 Mask = SpecularMask.Sample(SpecularMaskSampler, UV).rgb;
    if (Switches.y != 0.0) {
        float3 Tint = LampSquareSpecular != 0.0 ? SpecularColor.rgb * SpecularColor.rgb : SpecularColor.rgb;
        Color += SafePow(saturate(dot(Bump, SafeNormalize(ToLight + Eye))), SpecularColor.w) * Switches2.w * Tint * Mask;
    }
    Color *= LampColor.rgb * LampIntensity(Position, Delta) * LampShadow(Position, Normal, ToLight);
    return float4(saturate(Color * (1.0 - FogAmount)), 0.0);
}

float4 PSPcSkinLamp(VSSkinOutput Input) : SV_Target0
{
    float3 Normal = SafeNormalize(Input.Color.rgb * 2.0 - 1.0);
    float2 UV = Input.UV;
    float3 Tangent;
    float3 Binormal;
    DerivativeFrame(ddx(Input.ObjectPosition), ddy(Input.ObjectPosition), UV, Normal, Tangent, Binormal);
    float3 Bump = BumpNormal(UV, Switches.x != 0.0, Switches2.y != 0.0);
    float3 BumpRaw = Tangent * Bump.x + Binormal * Bump.y + Normal * Bump.z;
    float3 BumpObject = dot(BumpRaw, BumpRaw) > 1e-12 ? SafeNormalize(BumpRaw) : Normal;
    float4 Texel = Diffuse.Sample(DiffuseSampler, UV);
    if (Modulate.x == 0.0)
        Texel = float4(1.0, 1.0, 1.0, 1.0);
    float VertexAlpha = LampEye.w != 0.0 ? LampEye.w : Input.Color.a;
    float Alpha = saturate(Modulate.x != 0.0 ? Texel.a * VertexAlpha * GS_COLOR_SCALE * GS_COLOR_SCALE : VertexAlpha * GS_COLOR_SCALE);
    float4 Lit = ShadeLamp(Input.ObjectPosition, Normal, BumpObject, SafeNormalize(Input.EyeDir), Texel.rgb, UV, SkinTerms.yzw, Input.Fog * FogColor.a);
    if (!AlphaPasses(Alpha))
        discard;
    return float4(Lit.rgb * (LampCoverage != 0.0 ? Alpha : 1.0), Lit.a);
}

float4 PSPcMaterialLamp(VSOutput Input) : SV_Target0
{
    float3 Tangent = Input.Tangent;
    float3 Binormal = Input.Binormal;
    float3 Normal = SafeNormalize(Input.Normal);
    if (!HasTangent(Tangent))
        DerivativeFrame(-ddx(Input.EyeDir), -ddy(Input.EyeDir), Input.UV, Normal, Tangent, Binormal);
    float3 EyeTangent = SafeNormalize(ToTangent(Input.EyeDir, Tangent, Binormal, Input.Normal));
    float2 UV = Input.UV;
    if (Switches2.x != 0.0)
        UV += EyeTangent.xy * (Parallax.Sample(ParallaxSampler, UV).r * ParallaxTerms.z - ParallaxTerms.w) * Terms.x;
    float4 Texel = Diffuse.Sample(DiffuseSampler, UV);
    float Alpha = Texel.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE;
    if (Modulate.x == 0.0) {
        Texel = float4(1.0, 1.0, 1.0, 1.0);
        Alpha = Input.Color.a * GS_COLOR_SCALE;
    }
    float3 Bump = BumpNormal(UV, Switches.x != 0.0, Switches2.y != 0.0);
    float3 BumpRaw = Tangent * Bump.x + Binormal * Bump.y + Input.Normal * Bump.z;
    float3 BumpWorld = dot(BumpRaw, BumpRaw) > 1e-12 ? SafeNormalize(BumpRaw) : Normal;
    float4 Lit = ShadeLamp(LampEye.xyz - Input.EyeDir, Normal, BumpWorld, SafeNormalize(Input.EyeDir), Texel.rgb, UV, Input.Color.rgb * GS_COLOR_SCALE,
        Input.ReflectionFog.w * FogColor.a);
    Alpha = saturate(Alpha) * Input.HalfFade.w;
    if (!AlphaPasses(Alpha))
        discard;
    return float4(Lit.rgb * (LampCoverage != 0.0 ? Alpha : 1.0), Lit.a);
}
