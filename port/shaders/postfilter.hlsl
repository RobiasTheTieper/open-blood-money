struct VSInput
{
    [[vk::location(0)]] float2 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    [[vk::location(2)]] float4 Color : TEXCOORD2;
};

struct VSOutput
{
    precise float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    float4 Color : TEXCOORD1;
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> Source : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState SourceSampler : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D<float4> Second : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState SecondSampler : register(s1, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
Texture2D<float4> Third : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
SamplerState ThirdSampler : register(s2, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
Texture2D<float4> Lut : register(t3, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
SamplerState LutSampler : register(s3, space2);

[[vk::binding(0, 3)]]
cbuffer PostUniforms : register(b0, space3)
{
    float4 Pass;
    float4 Step;
    float4 Tint;
};

static const float GS_COLOR_SCALE = 255.0 / 128.0;
static const float MODE_COPY = 0.0;
static const float MODE_BLUR = 1.0;
static const float MODE_CURVES = 2.0;
static const float MODE_DEPTH_KEY = 3.0;
static const float MODE_LUMA_KEY = 4.0;
static const float MODE_FINISH = 5.0;
static const float MODE_BLUR_PC = 7.0;
static const float MODE_BLOOM_CURVES = 8.0;
static const float MODE_FINISH_INPUT = 9.0;
static const float MODE_SHADOW_KEY = 10.0;
static const float Z24_MAX = 16777215.0;
static const float Z24_PALETTE_RANGE = 65535.0;

VSOutput VSMain(VSInput Input)
{
    VSOutput Output;
    Output.Position = float4(Input.Position.x * 2.0 - 1.0, 1.0 - Input.Position.y * 2.0, 0.0, 1.0);
    Output.UV = Input.UV;
    Output.Color = Input.Color;
    return Output;
}

uint ToByte(float Value)
{
    return (uint)(saturate(Value) * 255.0 + 0.5);
}

float4 LutEntry(uint Index, float Row)
{
    return Lut.Load(int3(Index, (int)Row, 0));
}

float4 Blur(float2 UV)
{
    float Scale = -0.5 / (Pass.w * Pass.w);
    int Taps = (int)Pass.z;
    float4 Sum = Source.SampleLevel(SourceSampler, UV, 0);
    float Total = 1.0;
    for (int i = 1; i <= Taps; i += 2) {
        float WeightA = exp(float(i * i) * Scale);
        float WeightB = exp(float((i + 1) * (i + 1)) * Scale);
        float Weight = WeightA + WeightB;
        float Offset = (float(i) * WeightA + float(i + 1) * WeightB) / Weight;
        float2 Delta = Step.xy * Offset;
        Sum += (Source.SampleLevel(SourceSampler, UV + Delta, 0) + Source.SampleLevel(SourceSampler, UV - Delta, 0)) * Weight;
        Total += 2.0 * Weight;
    }
    return Sum / Total;
}

// The PC's blur pass (ZPostFilterWintelD3D, PC 0x4a6c40): four taps at
// (+-Step.x, +-Step.y), each weighed by Step.z, into an 8-bit target.
float4 BlurPc(float2 UV)
{
    float4 Sum = Source.SampleLevel(SourceSampler, UV + float2(-Step.x, -Step.y), 0) + Source.SampleLevel(SourceSampler, UV + float2(Step.x, -Step.y), 0) +
        Source.SampleLevel(SourceSampler, UV + float2(-Step.x, Step.y), 0) + Source.SampleLevel(SourceSampler, UV + float2(Step.x, Step.y), 0);
    // The first pass of a packed key blur reads alpha into a red-only target.
    return saturate((Step.w != 0.0 ? Sum.aaaa : Sum) * Step.z);
}

float4 Curves(float4 Color)
{
    float3 Sum = LutEntry(ToByte(Color.r), Pass.y).rgb + LutEntry(ToByte(Color.g), Pass.y + 1.0).rgb + LutEntry(ToByte(Color.b), Pass.y + 2.0).rgb;
    return float4(saturate(Sum), Color.a);
}

float DepthKey(float Depth)
{
    float Z = floor(Depth * Z24_MAX + 0.5);
    float Index = Z <= Z24_PALETTE_RANGE ? floor(Z / 256.0) : 255.0;
    return LutEntry((uint)Index, Pass.y).a * GS_COLOR_SCALE;
}

// The PC's key (the pass PostFilterZPass, its fog from 0 to half the camera's
// far distance; pixel shader PC 0x4a6134): the depth palette looked up by the
// distance to the eye, filtered. Nothing drawn is as far as can be.
float DepthKeyPc(float2 UV, float Depth)
{
    float2 Ndc = float2(UV.x * 2.0 - 1.0, 1.0 - UV.y * 2.0);
    float W = Tint.y / max(Depth - Tint.x, 1e-9);
    float Distance = W * length(float3((Ndc - Step.zw) * Step.xy, 1.0));
    float Index = clamp(saturate(Distance * Pass.z) * 256.0 - 0.5, 0.0, 255.0);
    float First = floor(Index);
    return lerp(LutEntry((uint)First, Pass.y).a, LutEntry(min((uint)First + 1u, 255u), Pass.y).a, Index - First);
}

// Pass.z 1: the PC's key (ZPostFilterWintelD3D, PC 0x4a94c0): the luminance
// is the pixel shader's dp3 of the colour with itself, saturated.
float4 LumaKey(float4 Color, float Row)
{
    uint Luma = ((ToByte(Color.r) * 38) >> 7) + ((ToByte(Color.g) * 75) >> 7) + ((ToByte(Color.b) * 15) >> 7);
    if (Pass.z > 0.5)
        Luma = ToByte(dot(Color.rgb, Color.rgb));
    return LutEntry(min(Luma, 255u), Row).rrrr;
}

float4 PSMain(VSOutput Input) : SV_Target0
{
    int3 Pixel = int3(Input.Position.xy, 0);
    float4 Color = Input.Color * Tint;
    // Specialize common full-screen passes at compile time so
    // the blur loop and unrelated texture reads do not occupy registers.
#if defined(POST_FINISH_GRAIN)
    const float4 Options = float4(MODE_FINISH, 0.0, 1.0, 1.0);
#elif defined(POST_BLOOM_CURVES)
    float4 Options = float4(MODE_BLOOM_CURVES, Pass.yzw);
#elif defined(POST_FINISH_INPUT)
    float4 Options = float4(MODE_FINISH_INPUT, Pass.yzw);
#elif defined(POST_BLUR_PC)
    float4 Options = float4(MODE_BLUR_PC, Pass.yzw);
#elif defined(POST_COPY)
    float4 Options = float4(MODE_COPY, Pass.yzw);
#else
    float4 Options = Pass;
#endif
    if (Options.x == MODE_BLUR)
        return saturate(Blur(Input.UV) * Color * GS_COLOR_SCALE);
    if (Options.x == MODE_BLUR_PC)
        return BlurPc(Input.UV);
    if (Options.x == MODE_CURVES)
        return Curves(Source.Load(Pixel));
    if (Options.x == MODE_BLOOM_CURVES) {
        // The separate additive draw writes only RGB to an 8-bit target.
        // Curves indexes by rounded byte, so it can do that conversion here.
        float4 Frame = Source.Load(Pixel);
        Frame.rgb += Second.SampleLevel(SecondSampler, Input.UV, 0).rgb;
        return Curves(Frame);
    }
    if (Options.x == MODE_DEPTH_KEY) {
        float Depth = Source.Load(Pixel).r;
        // Options.w: only what lies nearer than this depth.
        if (Depth < Options.w)
            discard;
        return float4(0.0, 0.0, 0.0, Options.z != 0.0 ? DepthKeyPc(Input.UV, Depth) : saturate(DepthKey(Depth)));
    }
    if (Options.x == MODE_SHADOW_KEY) {
        // The blue of the PC's shadow buffer, from the port's two halves of it:
        // the scenery's shadows, and what the characters' add over them.
        float Static = Options.y != 0.0 ? Source.Load(Pixel).b : 0.0;
        float Added = Options.z != 0.0 ? Second.Load(Pixel).b : 0.0;
        return float4(0.0, 0.0, 0.0, 1.0 - (1.0 - Static) * (1.0 - Added));
    }
    if (Options.x == MODE_LUMA_KEY)
        return LumaKey(Source.Load(Pixel), Options.y);
    if (Options.x == MODE_FINISH_INPUT) {
        // Match the intermediate UNORM8 downsample. The colour correction
        // and the unblurred key both read it, so write them together.
        float4 Frame = round(saturate(Source.SampleLevel(SourceSampler, Input.UV, 0) * Color * GS_COLOR_SCALE) * 255.0) / 255.0;
        return float4(Curves(Frame).rgb, LumaKey(Frame, Options.w).r);
    }
    if (Options.x == MODE_FINISH) {
        float4 Frame = Source.Load(Pixel);
        float2 FrameUV = Options.w != 0.0 ? Input.Position.xy * Step.xy : Input.UV;
        float3 Curved = Second.SampleLevel(SecondSampler, FrameUV, 0).rgb;
        // The GS takes the key's 0x80 as 1.0; the PC writes half the key into
        // the frame's alpha (mov_d2) and blends by it.
        float4 Blurred = Third.SampleLevel(ThirdSampler, FrameUV, 0);
        float Key = (Options.y != 0.0 ? Blurred.a : Blurred.r) * (Options.z > 0.5 ? 0.5 : GS_COLOR_SCALE);
        float3 Result = saturate(Frame.rgb + (Curved - Frame.rgb) * Key);
        if (Options.w != 0.0) {
            // The input vertices are the grain mesh. Slot 3 is free here
            // because this pass never samples a colour palette.
            float4 Grain = Lut.SampleLevel(LutSampler, Input.UV, 0);
            // The PC blends towards the plain colour by the grain (mul_sat
            // r0.a, t0.a, v0.a; lrp r0, r0.a, v0, t1), the PS2 towards the
            // colour times the grain.
            float3 RGB = saturate((Options.z > 0.5 ? float3(1.0, 1.0, 1.0) : Grain.rgb) * Color.rgb * GS_COLOR_SCALE);
            float A = saturate(Grain.a * Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE);
            Result = lerp(round(Result * 255.0) / 255.0, RGB, A);
        }
        return float4(Result, Frame.a);
    }
    float4 Texel = Source.SampleLevel(SourceSampler, Input.UV, 0);
    if (Options.x == MODE_COPY)
        return saturate(Texel * Color * GS_COLOR_SCALE);
    if (Options.z > 0.5)
        Texel.rgb = float3(1.0, 1.0, 1.0);
    return saturate(float4(Texel.rgb * Color.rgb * GS_COLOR_SCALE, Texel.a * Color.a * GS_COLOR_SCALE * GS_COLOR_SCALE));
}
