float4 VSFull(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2D<float4> Color : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
Texture2DMS<float> Depth : register(t0, space2);
[[vk::combinedImageSampler]] [[vk::binding(0, 2)]]
SamplerState PointSampler : register(s0, space2);

float4 PSColor(float4 position : SV_Position) : SV_Target0
{
    return Color.Load(int3(position.xy, 0));
}

float PSDepth(float4 position : SV_Position) : SV_Depth
{
    int2 pixel = int2(position.xy);
    uint width, height, samples;
    Depth.GetDimensions(width, height, samples);
    float depth = Depth.Load(pixel, 0);
    for (uint i = 1; i < samples; ++i)
        depth = max(depth, Depth.Load(pixel, i));
    return depth;
}
