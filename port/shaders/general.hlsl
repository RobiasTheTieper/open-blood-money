#include "clipdistance.hlsli"

struct VSInput
{
    [[vk::location(0)]] float4 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    [[vk::location(2)]] float4 Color : TEXCOORD2;
};

struct VSOutput
{
    precise float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    float4 Color : TEXCOORD1;
    float Fog : TEXCOORD2;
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
    // The PS2 angle blend's distance fade (StripsAngleBlendFade in
    // zoldviewsdl.cpp): Material[0] = near scale, near offset, far scale, far
    // offset; Material[1] = the eye in object space and the opacity (w 0: off).
    float4 Material[2];
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> Diffuse : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState DiffuseSampler : register(s0, space2);

[[vk::binding(0, 3)]]
cbuffer FragmentUniforms : register(b0, space3)
{
    float4 AlphaTest;
    float4 FogColor;
    float4 Modulate;
    // Per-pixel character lighting (PSBonePixel): the bone draw's three
    // directional lights in object space, their colours and the ambient, in
    // the 0 to 255 units of the per-vertex lighting.
    float4 BoneDirection[3];
    float4 BoneColor[3];
    float4 BoneAmbient;
#ifdef WORLD_REFLECTIONS
    // SFragmentUniformsSDL::Material (worldsurfaces.cpp).
    float4 ProbeLow;    // the room's box, w: 1 / the probe's mean brightness
    float4 ProbeHigh;   // w: 1 with a box, 0 for the outside
    float4 ProbeCentre; // w: the blurriest level, or 0 without a probe
#endif
};

static const float GS_COLOR_SCALE = 255.0 / 128.0;

VSOutput VSMain(VSInput Input)
{
    VSOutput Output;
    Output.Position = mul(Input.Position, ObjectToClip);
    Output.UV = Input.UV + UVOffset.xy;
    Output.Color = saturate(Input.Color * ColorScale);
    if (Material[1].w > 0.0) {
        float fDistance = length(Material[1].xyz - Input.Position.xyz);
        Output.Color.a *= saturate(fDistance * Material[0].x + Material[0].y) * saturate(fDistance * Material[0].z + Material[0].w) * Material[1].w;
    }
    float fFogDist = FogDepth.w > 0.5 ? length(Material[1].xyz - Input.Position.xyz) : Output.Position.w;
    Output.Fog = saturate(fFogDist * FogDepth.x + FogDepth.y);
    WRITE_CLIP_DISTANCE(Output, dot(Output.Position, ClipPlane));
    return Output;
}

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

// The PC fonts' enlarged letters (pcletters.h): their edges, a font texel wide
// in the picture, steepened to about a pixel at the size the text is drawn.
// Modulate.yz is the picture's size in font texels.
float LetterCoverage(float Field, float2 UV)
{
    float2 TexelsPerPixel = fwidth(UV) * Modulate.yz;
    float Steepness = max(1.0, 1.6 / max(TexelsPerPixel.x + TexelsPerPixel.y, 1e-4));
    return saturate((Field - 0.5) * Steepness + 0.5);
}

float4 Shade(VSOutput Input, float4 Texel)
{
    float4 Untextured = float4(Input.Color.rgb, Input.Color.a * GS_COLOR_SCALE);
    float4 Textured = float4(Texel.rgb * Input.Color.rgb * GS_COLOR_SCALE, Texel.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE);
    float4 Color = saturate(lerp(Untextured, Textured, Modulate.x));
    if (!AlphaPasses(Color.a))
        discard;
    Color.rgb = lerp(Color.rgb, FogColor.rgb, Input.Fog * FogColor.a);
    return Color;
}

float4 PSMain(VSOutput Input) : SV_Target0
{
    float4 Texel = Diffuse.Sample(DiffuseSampler, Input.UV);
    if (Modulate.y > 0.0)
        Texel = float4(1.0, 1.0, 1.0, LetterCoverage(Texel.r, Input.UV));
    return Shade(Input, Texel);
}

// A small picture of the HUD or a menu (the health cross, an arrow) drawn larger
// than its texels. Plain filtering smears its edges over a whole texel. Here the
// picture is enlarged smoothly and each edge steepened to about a pixel, between
// the darkest and the lightest texel around it. A gradient keeps its slope: its
// middle value is its own. Neither do faint differences change, which are noise.
// Opacity counts as a colour and weighs the others, as an edge's outer texels have
// no colour of their own. A line one texel wide would become a heavy bar, so a shape
// that fills little of its surroundings is cut a little closer, by the same share in
// every colour: separate shares give a coloured rim.
static const float PICTURE_NOISE = 0.08;
static const float PICTURE_EDGE = 0.3;
static const float PICTURE_SLIM = 0.8;

float4 CatmullRom(float T)
{
    float T2 = T * T;
    float T3 = T2 * T;
    return float4(-0.5 * T3 + T2 - 0.5 * T, 1.5 * T3 - 2.5 * T2 + 1.0, -1.5 * T3 + 2.0 * T2 + 0.5 * T, 0.5 * T3 - 0.5 * T2);
}

float4 PictureTexel(float2 UV)
{
    uint Width, Height;
    Diffuse.GetDimensions(Width, Height);
    float2 Size = float2(Width, Height);
    float2 TexelsPerPixel = fwidth(UV) * Size;
    float4 Plain = Diffuse.Sample(DiffuseSampler, UV);
    float Steepness = 1.4 / max(TexelsPerPixel.x + TexelsPerPixel.y, 1e-4);
    if (Steepness <= 1.0)
        return Plain;
    float2 Place = UV * Size - 0.5;
    float2 First = floor(Place);
    float2 Part = Place - First;
    float4 Columns = CatmullRom(Part.x);
    float4 Rows = CatmullRom(Part.y);
    // The average of the 3 x 3 texels around a place, as the limits below.
    float4 MeanColumns = float4(1.0 - Part.x, 1.0, 1.0, Part.x) / 3.0;
    float4 MeanRows = float4(1.0 - Part.y, 1.0, 1.0, Part.y) / 3.0;
    float4 Smooth = 0.0;
    float4 Mean = 0.0;
    // The darkest and lightest of the 3 x 3 texels around each of the nearest four.
    float4 Low[4] = { (float4)8.0, (float4)8.0, (float4)8.0, (float4)8.0 };
    float4 High[4] = { (float4)0.0, (float4)0.0, (float4)0.0, (float4)0.0 };
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            float2 Texel = clamp(First + float2(x - 1, y - 1), 0.0, Size - 1.0);
            float4 Value = Diffuse.SampleLevel(DiffuseSampler, (Texel + 0.5) / Size, 0.0);
            Value.a *= GS_COLOR_SCALE;
            Value.rgb *= Value.a;
            Smooth += Value * Columns[x] * Rows[y];
            Mean += Value * MeanColumns[x] * MeanRows[y];
            for (int i = 0; i < 4; i++) {
                int2 Near = int2(x, y) - int2(i & 1, i >> 1);
                if (all(Near >= 0) && all(Near <= 2)) {
                    Low[i] = min(Low[i], Value);
                    High[i] = max(High[i], Value);
                }
            }
        }
    }
    float4 Dark = lerp(lerp(Low[0], Low[1], Part.x), lerp(Low[2], Low[3], Part.x), Part.y);
    float4 Light = lerp(lerp(High[0], High[1], Part.x), lerp(High[2], High[3], Part.x), Part.y);
    float4 Middle = 0.5 * (Dark + Light);
    float4 Range = Light - Dark;
    float Slim = PICTURE_SLIM * dot(Middle - Mean, (float4)1.0) / max(dot(Range, (float4)1.0), 1e-4);
    float4 Steeper = (Steepness - 1.0) * smoothstep(PICTURE_NOISE, PICTURE_EDGE, Range);
    float4 Sharp = clamp(Smooth + (Smooth - Middle - Slim * Range) * Steeper, Dark, Light);
    return float4(Sharp.a > 1e-3 ? Sharp.rgb / Sharp.a : Plain.rgb, Sharp.a / GS_COLOR_SCALE);
}

float4 PSPicture(VSOutput Input) : SV_Target0
{
    return Shade(Input, PictureTexel(Input.UV));
}

static const float BONE_NORMAL_SCALE = 63.0;
static const float BONE_COLOR_MAX = 255.0;

// normalize() that returns 0 for a zero vector instead of NaN (opposite vertex
// normals interpolated across a silhouette triangle can cross zero).
float3 SafeNormalize(float3 v)
{
    return v * rsqrt(max(dot(v, v), 1e-12));
}

// The launcher's per-pixel character lighting. The vertex colour carries the
// skinned normal (RGB, biased into 0..1) and the lighting alpha; the light is
// the per-vertex formula of the bone draw, evaluated for every pixel.
float4 PSBonePixel(VSOutput Input) : SV_Target0
{
    float3 Normal = SafeNormalize(Input.Color.rgb * 2.0 - 1.0) * BONE_NORMAL_SCALE;
    float3 Light = BoneAmbient.rgb;
    for (uint k = 0; k != 3; k++)
        Light += BoneColor[k].rgb * max(0.0, dot(BoneDirection[k].xyz, Normal));
    float3 Lit = min(Light, BONE_COLOR_MAX) / BONE_COLOR_MAX;
    float4 Texel = Diffuse.Sample(DiffuseSampler, Input.UV);
    float4 Untextured = float4(Lit, Input.Color.a * GS_COLOR_SCALE);
    float4 Textured = float4(Texel.rgb * Lit * GS_COLOR_SCALE, Texel.a * Input.Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE);
    float4 Color = saturate(lerp(Untextured, Textured, Modulate.x));
    if (!AlphaPasses(Color.a))
        discard;
    Color.rgb = lerp(Color.rgb, FogColor.rgb, Input.Fog * FogColor.a);
    return Color;
}
