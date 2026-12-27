// Character shadows (docs/guide/enhancements.md): the PS2 version's projected
// character shadows ("drop shadows" on the PC) and the PC version's self
// shadows. Each caster is drawn from its light into a tile of a depth atlas
// (nearest and farthest depth per texel, relative to the caster's centre);
// a full-screen pass per shadow projects the scene's depth into the light and
// writes the shadow into a mask; one pass multiplies the picture by the mask.
// The PC version's shadows fall on the meshes the game lists as each one's
// receivers instead, drawn again into the mask (VSReceiver, PSReceiver).

struct CasterInput
{
    [[vk::location(0)]] float4 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    [[vk::location(2)]] float4 Color : TEXCOORD2;
};

struct CasterOutput
{
    float4 Position : SV_Position;
    float Depth : TEXCOORD0;
    float3 Clip : TEXCOORD1;    // UV, and 1 for a mesh cut out by its texture
};

struct FullOutput
{
    float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
};

[[vk::binding(0, 1)]]
cbuffer CasterUniforms : register(b0, space1)
{
    // Object to the light's clip space; w is the distance along the light.
    row_major float4x4 ObjectToLight;
    // x: the caster centre's distance along the light, y: CasterOutput::Clip.z,
    // zw: the texture's scroll.
    float4 CasterDepth;
};

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> SceneDepth : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState SceneDepthSampler : register(s0, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D<float4> Atlas : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState AtlasSampler : register(s1, space2);
// The PC data's static shadows the frame was multiplied by already
// (ZOldViewSDL::DrawPcStaticShadows), when Color.w is 1.
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
Texture2D<float4> StaticShadows : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
SamplerState StaticShadowsSampler : register(s2, space2);
// PSSoften's tiles, laid out as the atlas's.
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
Texture2D<float4> SoftAtlas : register(t3, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
SamplerState SoftAtlasSampler : register(s3, space2);

[[vk::binding(0, 3)]]
cbuffer MaskUniforms : register(b0, space3)
{
    // The view's clip space (x, y, depth, 1) to root space.
    row_major float4x4 ClipToRoot;
    // Root space to the light's clip space, as ObjectToLight.
    row_major float4x4 RootToLight;
    // Width, height, 1 / width, 1 / height of the target in pixels.
    float4 Target;
    // The caster's tile in the atlas: u, v, width, height.
    float4 Tile;
    // The light's position, and 1 for a directional (environment) light
    // (PSReceiver: the depth tolerance).
    float4 Light;
    // The light's axis towards the caster (PSReceiver: x is 1 for a mesh
    // without normals, y with a multisampled scene), and the caster centre's
    // distance.
    float4 LightAxis;
    // Strength, depth bias, soft edges (0 or 1), self-shadow strength.
    float4 Shadow;
    // Light near and far range (0 for no falloff), shadow length, caster radius.
    float4 Fade;
    // The camera position.
    float4 Camera;
    // 1 / atlas width, 1 / atlas height, light-space near and far bounds (0 for unbounded).
    float4 AtlasSize;
    // The share of each channel the shadow takes: 1 for the PS2's grey
    // shadows; with pc_lighting, one minus the light's static shadow colour
    // (the PC's g_vDropShadowColor, ShadowDrop_VS20 in Standard20.fx).
    // w: 1 when StaticShadows holds the static shadows of this view.
    float4 Color;
    // The self-shadows' filter radius on each axis of the atlas, 1 for a
    // caster so far that the PC does not soften his silhouette, and the height
    // his soles reach.
    float4 Soft;
};

static const float EMPTY_DEPTH = 30000.0;
static const float FAR_DEPTH = 0.000001;

CasterOutput VSCaster(CasterInput Input)
{
    CasterOutput Output;
    Output.Position = mul(Input.Position, ObjectToLight);
    Output.Depth = Output.Position.w - CasterDepth.x;
    Output.Clip = float3(Input.UV + CasterDepth.zw, CasterDepth.y);
    return Output;
}

// A MIN blend on (depth, -depth) keeps the nearest and negated
// farthest depths in two half-float channels. The PC leaves out what is less
// than half opaque of a character's blended meshes (hair, veils). Slot 0 is
// the mesh's texture here.
float4 PSCaster(CasterOutput Input) : SV_Target0
{
    float Alpha = SceneDepth.Sample(SceneDepthSampler, Input.Clip.xy).a;
    if (Input.Clip.z > 0.5 && Alpha < 0.5)
        discard;
    return float4(Input.Depth, -Input.Depth, 0.0, 0.0);
}

FullOutput VSFull(uint Id : SV_VertexID)
{
    FullOutput Output;
    float2 UV = float2((Id << 1) & 2, Id & 2);
    Output.Position = float4(UV.x * 2.0 - 1.0, 1.0 - UV.y * 2.0, 0.0, 1.0);
    Output.UV = UV;
    return Output;
}

// SHADOW_SOFTEN_SIZE (shadowmapsdl.cpp).
static const int SOFTEN_SIZE = 8;

// The PC softens a caster's 256 x 256 silhouette by two 2 x 2 box reductions
// and one pass of four filtered taps on the way back up. This is the first
// half, for one texel of its quarter-size tile: R the share of its 8 x 8 atlas
// texels the caster covers, G their farthest depths times that share, so that
// both filter linearly and G / R is the mean depth of what is covered. Slot 0
// is the atlas here.
float4 PSSoften(FullOutput Input) : SV_Target0
{
    int2 First = int2(Input.Position.xy) * SOFTEN_SIZE;
    float2 Sum = float2(0.0, 0.0);
    [loop] for (int y = 0; y != SOFTEN_SIZE; y++) {
        [loop] for (int x = 0; x != SOFTEN_SIZE; x++) {
            float2 Stored = SceneDepth.Load(int3(First + int2(x, y), 0)).rg;
            if (Stored.r <= EMPTY_DEPTH)
                Sum += float2(1.0, -Stored.g);
        }
    }
    return float4(Sum / float(SOFTEN_SIZE * SOFTEN_SIZE), 0.0, 0.0);
}

// The shadow of a filtered silhouette (PSSoften's R and G). It starts behind
// the caster at this very texel, as ShadowTap's, so that it cannot fall on
// himself; only beside the silhouette behind the mean of what is near. The
// silhouette is of a simpler model than the one in view, which stands out of
// it by up to two units: hence the margin, narrower for the ground at his
// soles (Low), where a wide one leaves a lit rim.
float FilteredDrop(float2 Silhouette, float2 UV, float Depth, bool Low)
{
    if (Silhouette.r < 1.0 / 512.0)
        return 0.0;
    float Bias = Shadow.y;
    float2 Stored = Atlas.SampleLevel(AtlasSampler, UV, 0.0).rg;
    bool Covered = Stored.r <= EMPTY_DEPTH;
    float Behind = Depth - (Covered ? -Stored.g : Silhouette.g / Silhouette.r);
    float Margin = Covered && Low ? 0.25 * Bias : 0.5 * Bias;
    float Length = Fade.z > 0.0 ? saturate(1.0 - Behind / Fade.z) : 1.0;
    return Silhouette.r * saturate((Behind - Margin) / Margin) * Length;
}

// The second half: four filtered taps, a quarter-size texel apart.
float2 SoftSilhouette(float2 UV)
{
    float2 Step = AtlasSize.xy * (0.5 * float(SOFTEN_SIZE));
    float2 Lowest = Tile.xy + Step;
    float2 Highest = Tile.xy + Tile.zw - Step;
    float2 Sum = SoftAtlas.SampleLevel(SoftAtlasSampler, clamp(UV + float2(-Step.x, -Step.y), Lowest, Highest), 0.0).rg;
    Sum += SoftAtlas.SampleLevel(SoftAtlasSampler, clamp(UV + float2(Step.x, -Step.y), Lowest, Highest), 0.0).rg;
    Sum += SoftAtlas.SampleLevel(SoftAtlasSampler, clamp(UV + float2(-Step.x, Step.y), Lowest, Highest), 0.0).rg;
    Sum += SoftAtlas.SampleLevel(SoftAtlasSampler, clamp(UV + float2(Step.x, Step.y), Lowest, Highest), 0.0).rg;
    return Sum * 0.25;
}

// Past 700 units the PC stops at the first, half-size copy of the silhouette,
// one texel of each 2 x 2, and filters that as it draws.
float2 CrispSilhouette(float2 UV)
{
    float Size = 0.5 * float(SOFTEN_SIZE);
    float2 Place = UV / (Size * AtlasSize.xy) - 0.5;
    float2 Cell = floor(Place);
    float2 Part = Place - Cell;
    float2 Sum = float2(0.0, 0.0);
    [unroll]
    for (int i = 0; i < 4; i++) {
        float2 Offset = float2(i & 1, i >> 1);
        float2 Stored = Atlas.SampleLevel(AtlasSampler, ((Cell + Offset + 0.5) * Size + 0.5) * AtlasSize.xy, 0.0).rg;
        float2 Weight = lerp(1.0 - Part, Part, Offset);
        if (Stored.r <= EMPTY_DEPTH)
            Sum += Weight.x * Weight.y * float2(1.0, -Stored.g);
    }
    return Sum;
}

// The self-shadow alone at one atlas texel (inside the caster's depth range).
float SelfTap(float2 UV, float Depth)
{
    float2 Stored = Atlas.SampleLevel(AtlasSampler, UV, 0.0).rg;
    float Bias = Shadow.y;
    return Stored.r <= EMPTY_DEPTH && Depth <= -Stored.g + Bias && Depth > Stored.r + Bias * 3.0 ? Shadow.w : 0.0;
}

// The shadow at one atlas texel: 1 behind the whole caster (its drop shadow),
// the self-shadow strength inside its depth range, 0 in front or off it.
float ShadowTap(float2 UV, float Depth)
{
    float2 Stored = Atlas.SampleLevel(AtlasSampler, UV, 0.0).rg;
    float Farthest = -Stored.g;
    if (Stored.r > EMPTY_DEPTH)
        return 0.0;
    float Bias = Shadow.y;
    if (Depth > Farthest + Bias)
        return Fade.z > 0.0 ? saturate(1.0 - (Depth - Farthest) / Fade.z) : 1.0;
    if (Shadow.w > 0.0 && Depth > Stored.r + Bias * 3.0)
        return Shadow.w;
    return 0.0;
}

// The root position of the scene at a pixel's centre (reversed depth: the
// clear value 0 is the far plane).
float3 RootAt(int2 Pixel, float D)
{
    float2 Centre = float2(Pixel) + 0.5;
    float2 Ndc = float2(Centre.x * Target.z * 2.0 - 1.0, 1.0 - Centre.y * Target.w * 2.0);
    float4 Root = mul(float4(Ndc, D, 1.0), ClipToRoot);
    return Root.xyz / Root.w;
}

// The step to the neighbour at Offset, or a very long one when it is the far
// plane or off the target, so that the other side is taken.
float3 NeighbourStep(int2 Pixel, int2 Offset, float3 Position)
{
    int2 Other = clamp(Pixel + Offset, int2(0, 0), int2(Target.xy) - 1);
    float D = SceneDepth.Load(int3(Other, 0)).r;
    if (D <= FAR_DEPTH || all(Other == Pixel))
        return float3(1e6, 1e6, 1e6);
    return (RootAt(Other, D) - Position) * float(Offset.x + Offset.y);
}

// The surface normal from the depth. The neighbour on each axis nearer to
// the pixel gives the slope, so a pixel beside a depth jump (a character's
// outline, a kerb, a stair edge) keeps its own surface's normal; ddx and ddy
// take the other pixel of the 2 x 2 quad, which may lie on the far side of
// the jump, and the garbage normal faded the shadow off every other pixel
// there (a dashed bright line along the edges inside a character shadow).
float3 SurfaceNormal(int2 Pixel, float3 Position)
{
    float3 Right = NeighbourStep(Pixel, int2(1, 0), Position);
    float3 Left = NeighbourStep(Pixel, int2(-1, 0), Position);
    float3 Down = NeighbourStep(Pixel, int2(0, 1), Position);
    float3 Up = NeighbourStep(Pixel, int2(0, -1), Position);
    float3 X = dot(Right, Right) < dot(Left, Left) ? Right : Left;
    float3 Y = dot(Down, Down) < dot(Up, Up) ? Down : Up;
    float3 Cross = cross(X, Y);
    return Cross * rsqrt(max(dot(Cross, Cross), 1e-12));
}

// A shadow of this strength in the light's own colours.
float4 MaskOver(int2 Pixel, float Mask)
{
    float3 Mask3 = Mask * Color.rgb;
    // The PC draws the static shadows and the drop shadows into one shadow
    // buffer with the blend MAX, so a drop shadow inside a darker static
    // shadow adds nothing. The port multiplied the frame by the static
    // shadows S already: the drop shadow takes what MAX would add on top.
    if (Color.w > 0.5) {
        float3 Static = StaticShadows.Load(int3(Pixel, 0)).rgb;
        Mask3 = saturate((max(Static, Mask3) - Static) / max(1.0 - Static, 1.0 / 255.0));
    }
    return float4(Mask3, Mask);
}

float4 PSMask(FullOutput Input) : SV_Target0
{
    int2 Pixel = int2(Input.Position.xy);
    float D = SceneDepth.Load(int3(Pixel, 0)).r;
    if (D <= FAR_DEPTH)
        return float4(0.0, 0.0, 0.0, 0.0);
    float3 Position = RootAt(Pixel, D);
    float4 Projected = mul(float4(Position, 1.0), RootToLight);
    // A receiver in front of every caster vertex (or beyond the end of
    // its shadow) cannot contribute any taps, even inside the scissor.
    if (Projected.w <= max(1.0, AtlasSize.z) || (AtlasSize.w > 0.0 && Projected.w > AtlasSize.w))
        return float4(0.0, 0.0, 0.0, 0.0);
    float2 Clip = Projected.xy / Projected.w;
    if (abs(Clip.x) >= 1.0 || abs(Clip.y) >= 1.0)
        return float4(0.0, 0.0, 0.0, 0.0);
    float2 UV = Tile.xy + float2(Clip.x * 0.5 + 0.5, 0.5 - Clip.y * 0.5) * Tile.zw;
    float Depth = Projected.w - LightAxis.w;
    // Hard: four taps half a texel apart. Soft: the softened silhouette, and
    // twelve taps on two rings for the self-shadows.
    float Amount = 0.0;
    float2 Texel = AtlasSize.xy;
    if (Shadow.z <= 0.5) {
        Amount += ShadowTap(UV + float2(-0.5, -0.5) * Texel, Depth);
        Amount += ShadowTap(UV + float2(0.5, -0.5) * Texel, Depth);
        Amount += ShadowTap(UV + float2(-0.5, 0.5) * Texel, Depth);
        Amount += ShadowTap(UV + float2(0.5, 0.5) * Texel, Depth);
        Amount /= 4.0;
    } else {
        bool Low = Position.y < Soft.w;
        Amount = FilteredDrop(Soft.z > 0.5 ? CrispSilhouette(UV) : SoftSilhouette(UV), UV, Depth, Low);
        if (Shadow.w > 0.0) {
            // Fold the fixed ring angles at compile time.
            float Self = 0.0;
            float2 Lowest = Tile.xy + 0.5 * Texel;
            float2 Highest = Tile.xy + Tile.zw - 0.5 * Texel;
            [unroll]
            for (int i = 0; i < 12; i++) {
                float Angle = float(i) * 0.5235988 + (i >= 6 ? 0.2617994 : 0.0);
                float2 Radius = Soft.xy * (i >= 6 ? 1.0 : 0.5);
                Self += SelfTap(clamp(UV + float2(cos(Angle), sin(Angle)) * Radius, Lowest, Highest), Depth);
            }
            Amount = saturate(Amount + Self / 12.0);
        }
    }
    if (Amount <= 0.0)
        return float4(0.0, 0.0, 0.0, 0.0);
    // Surfaces facing away from the light are dark already (the PC version's
    // clamp(8 N.L) fade); the normal comes from the depth.
    float3 Normal = SurfaceNormal(Pixel, Position);
    if (dot(Normal, Camera.xyz - Position) < 0.0)
        Normal = -Normal;
    float3 LightDelta = Light.xyz - Position;
    float3 ToLight = Light.w > 0.5 ? -LightAxis.xyz : LightDelta * rsqrt(max(dot(LightDelta, LightDelta), 1e-12));
    float Facing = saturate(8.0 * dot(Normal, ToLight));
    // A point or spot light's own range fades its shadows, as its light.
    float Range = 1.0;
    if (Fade.y > Fade.x) {
        float Distance = length(Light.xyz - Position);
        Range = saturate((Fade.y - Distance) / (Fade.y - Fade.x));
    }
    return MaskOver(Pixel, Shadow.x * Amount * Facing * Range);
}

struct ReceiverInput
{
    [[vk::location(0)]] float4 Position : TEXCOORD0;
    [[vk::location(1)]] float2 UV : TEXCOORD1;
    // A PC material vertex's normal, a level's own encoded one (n * 0.5 + 0.5),
    // or a colour (Terms.z).
    [[vk::location(2)]] float4 Normal : TEXCOORD2;
};

struct ReceiverOutput
{
    float4 Position : SV_Position;
    float3 Root : TEXCOORD0;
    // The light's clip space: x, y and the distance along the light.
    float3 Projected : TEXCOORD1;
    // The light at the vertex, less the fog; the distance in front of a cone.
    float2 Lit : TEXCOORD2;
};

[[vk::binding(0, 1)]]
cbuffer ReceiverUniforms : register(b0, space1)
{
    // The transform the mesh was drawn with (its depth bias included).
    row_major float4x4 ReceiverToClip;
    row_major float4x4 ReceiverToRoot;
    row_major float4x4 ReceiverRootToLight;
    // The light's position; w: 1 + n^2 k with its near and far range n and f,
    // k = 1 / (f^2 - n^2), or 1 without a range.
    float4 ReceiverLight;
    // A cone's axis with minus its light's place on it, or 0, 0, 0, 1.
    float4 ReceiverCone;
    // The fog's scale and offset, and the camera; w: 1 when the fog goes by the
    // distance from it (general.hlsl).
    float4 ReceiverFog;
    float4 ReceiverEye;
    // x: k; y: what the normal is: 0 none, 1 a vector, 2 encoded.
    float4 ReceiverTerms;
};

// ShadowDrop_VS20 (Standard20.fx): the PC takes the range and the angle at the
// vertices only, so that a shadow on a large wall fades across it as its
// corners have it.
ReceiverOutput VSReceiver(ReceiverInput Input)
{
    ReceiverOutput Output;
    Output.Position = mul(Input.Position, ReceiverToClip);
    float4 Root = mul(Input.Position, ReceiverToRoot);
    Output.Root = Root.xyz;
    float4 Projected = mul(Root, ReceiverRootToLight);
    Output.Projected = Projected.xyw;
    float3 LightDelta = ReceiverLight.xyz - Root.xyz;
    float Squared = dot(LightDelta, LightDelta);
    float Lit = saturate(ReceiverLight.w - Squared * ReceiverTerms.x);
    if (ReceiverTerms.y > 0.5) {
        float3 Normal = ReceiverTerms.y > 1.5 ? Input.Normal.xyz * 2.0 - 1.0 : Input.Normal.xyz;
        Normal = mul(float4(Normal, 0.0), ReceiverToRoot).xyz;
        Lit *= saturate(8.0 * dot(Normal, LightDelta) * rsqrt(max(Squared * dot(Normal, Normal), 1e-12)));
    }
    float FogDistance = ReceiverEye.w > 0.5 ? length(ReceiverEye.xyz - Root.xyz) : Output.Position.w;
    Lit *= 1.0 - saturate(FogDistance * ReceiverFog.x + ReceiverFog.y);
    Output.Lit = float2(Lit, dot(Root, ReceiverCone));
    return Output;
}

// How far before the caster's centre his shadow begins on the PC, along the
// light (PC 0x4b4ebb): it also falls on what is that close in front of him.
static const float PC_SHADOW_START = 25.0;

// ShadowDrop_PS20. Nothing keeps it off the surfaces beside the caster, as his
// own meshes are never receivers.
float4 PSReceiver(ReceiverOutput Input) : SV_Target0
{
    int2 Pixel = int2(Input.Position.xy);
    float3 Across = ddx(Input.Root);
    float3 Along = ddy(Input.Root);
    float Slope = (abs(ddx(Input.Position.z)) + abs(ddy(Input.Position.z))) * LightAxis.y;
    // Only what the picture shows of it (SceneDepth is reversed). A
    // multisampled depth is taken beside the pixel's centre.
    float Scene = SceneDepth.Load(int3(Pixel, 0)).r;
    if (Input.Position.z + Slope < Scene * (1.0 - Light.w))
        discard;
    float Depth = Input.Projected.z - LightAxis.w;
    if (Input.Projected.z <= 1.0 || Depth <= -PC_SHADOW_START)
        discard;
    float2 Clip = Input.Projected.xy / Input.Projected.z;
    if (abs(Clip.x) >= 1.0 || abs(Clip.y) >= 1.0)
        discard;
    float2 UV = Tile.xy + float2(Clip.x * 0.5 + 0.5, 0.5 - Clip.y * 0.5) * Tile.zw;
    float Amount = 0.0;
    if (Shadow.z <= 0.5) {
        [unroll]
        for (int i = 0; i < 4; i++) {
            float2 Offset = (float2(i & 1, i >> 1) - 0.5) * AtlasSize.xy;
            Amount += Atlas.SampleLevel(AtlasSampler, UV + Offset, 0.0).r <= EMPTY_DEPTH ? 0.25 : 0.0;
        }
    } else {
        Amount = (Soft.z > 0.5 ? CrispSilhouette(UV) : SoftSilhouette(UV)).r;
    }
    // A mesh without normals is flat: its light's angle is the same all over.
    float Facing = 1.0;
    if (LightAxis.x > 0.5) {
        float3 Normal = cross(Across, Along);
        Normal *= rsqrt(max(dot(Normal, Normal), 1e-12));
        if (dot(Normal, Camera.xyz - Input.Root) < 0.0)
            Normal = -Normal;
        float3 LightDelta = Light.xyz - Input.Root;
        Facing = saturate(8.0 * dot(Normal, LightDelta) * rsqrt(max(dot(LightDelta, LightDelta), 1e-12)));
    }
    return MaskOver(Pixel, Shadow.x * Amount * Input.Lit.x * saturate(Input.Lit.y) * Facing);
}

// Multiplies the picture (the pipeline blends destination times source).
// Slot 0 holds the mask here. The character shadows write the same value to
// every channel; the PC's projected static shadows (staticprojection.hlsl) a
// colour, as the PC's shadow buffer holds one.
float4 PSApply(FullOutput Input) : SV_Target0
{
    float3 Mask = SceneDepth.Load(int3(int2(Input.Position.xy), 0)).rgb;
    return float4(1.0 - Mask, 1.0);
}
