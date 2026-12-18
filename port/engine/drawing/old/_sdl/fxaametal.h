#ifndef OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_FXAAMETAL_H
#define OPENBLOOD_PORT_ENGINE_DRAWING_OLD__SDL_FXAAMETAL_H

// Metal version of enhance.hlsl's PSFxaa. Each group of four adjacent
// fragments shares its neighbourhood before any divergent edge tests.
static const char s_szQuadFxaa[] = R"metal(
#include <metal_stdlib>
using namespace metal;

struct FxaaUniforms {
    float4x4 ClipToCamera;
    float4x4 CameraToClip;
    float4 Target;
};

inline half luma(half3 c)
{
    return dot(c, half3(0.299h, 0.587h, 0.114h));
}

fragment half4 PSFxaa(float4 p [[position]], uint lane [[thread_index_in_quadgroup]],
                       constant FxaaUniforms &u [[buffer(0)]], texture2d<half> image [[texture(0)]], sampler s [[sampler(0)]])
{
    float2 pixel = u.Target.zw;
    float2 uv = p.xy * pixel;
    bool right = (lane & 1u) != 0;
    bool bottom = (lane & 2u) != 0;
    float2 outward = pixel * float2(right ? 1 : -1, bottom ? 1 : -1);
    half4 center = image.sample(s, uv, level(0.0f));
    half l = luma(center.rgb);
    half x = luma(image.sample(s, uv + float2(outward.x, 0), level(0.0f)).rgb);
    half y = luma(image.sample(s, uv + float2(0, outward.y), level(0.0f)).rgb);
    half xy = luma(image.sample(s, uv + outward, level(0.0f)).rgb);

    // Inward neighbours are the other lanes' centres or outer taps.
    half2 across = quad_shuffle_xor(half2(l, y), 1);
    half2 down = quad_shuffle_xor(half2(l, x), 2);
    half diagonal = quad_shuffle_xor(l, 3);
    half n = bottom ? down.x : y;
    half e = right ? x : across.x;
    half w = right ? across.x : x;
    half south = bottom ? y : down.x;
    half hi = max(max(max(n, south), max(e, w)), l);
    half lo = min(min(min(n, south), min(e, w)), l);
    half contrast = hi - lo;
    if (contrast < max(0.0312h, hi * 0.125h))
        return center;

    half2 outer = right ? half2(across.y, xy) : half2(xy, across.y);
    half2 inner = right ? half2(diagonal, down.y) : half2(down.y, diagonal);
    half2 top = bottom ? inner : outer;
    half2 base = bottom ? outer : inner;
    half average = (2 * (n + south + e + w) + top.y + top.x + base.y + base.x) / 12;
    half sub = smoothstep(0.0h, 1.0h, abs(average - l) / contrast);
    sub = sub * sub * 0.75h;

    half horizontal = abs(n + south - 2*l) * 2 + abs(top.y + base.y - 2*e) + abs(top.x + base.x - 2*w);
    half vertical = abs(e + w - 2*l) * 2 + abs(top.y + top.x - 2*n) + abs(base.y + base.x - 2*south);
    bool alongX = horizontal >= vertical;
    half2 sides = alongX ? half2(south, n) : half2(e, w);
    half2 gradients = abs(sides - l);
    bool negative = gradients.y > gradients.x;
    float2 normal = (alongX ? float2(0, pixel.y) : float2(pixel.x, 0)) * (negative ? -1 : 1);
    float2 tangent = alongX ? float2(pixel.x, 0) : float2(0, pixel.y);
    float2 edge = uv + 0.5f * normal;
    half mid = (l + (negative ? sides.y : sides.x)) * 0.5h;
    half threshold = max(gradients.x, gradients.y) * 0.25h;
    // The first two search points lie halfway between texels in
    // the 3x3 neighbourhood we already have.
    half2 adjacent = alongX ? (negative ? top : base) :
        (negative ? half2(top.x, base.x) : half2(top.y, base.y));
    half2 ends = ((alongX ? half2(w, e) : half2(n, south)) + adjacent) * 0.5h - mid;
    // Equal distances give zero edge blend. With one endpoint fixed
    // at distance 1 it is always closest, so its sign decides whether
    // a longer search can contribute at all.
    bool2 use0 = abs(ends) < threshold;
    float blend = 0;
    if (any(use0) && all(use0 | ((ends < 0) != bool2(l < mid)))) {
        // Evaluate taps on both sides in parallel, then use the first
        // contrast crossing along the edge in each direction.
        half2 distance = half2(1);
        half2 tap0 = half2(
            luma(image.sample(s, edge - tangent * 2.5f, level(0.0f)).rgb),
            luma(image.sample(s, edge + tangent * 2.5f, level(0.0f)).rgb)) - mid;
        half2 tap1 = half2(
            luma(image.sample(s, edge - tangent * 4.5f, level(0.0f)).rgb),
            luma(image.sample(s, edge + tangent * 4.5f, level(0.0f)).rgb)) - mid;
        half2 tap2 = half2(
            luma(image.sample(s, edge - tangent * 8.5f, level(0.0f)).rgb),
            luma(image.sample(s, edge + tangent * 8.5f, level(0.0f)).rgb)) - mid;
        half2 tap3 = half2(
            luma(image.sample(s, edge - tangent * 20.5f, level(0.0f)).rgb),
            luma(image.sample(s, edge + tangent * 20.5f, level(0.0f)).rgb)) - mid;
        distance = select(distance, half2(2.5f), use0);
        ends = select(ends, tap0, use0);
        bool2 use1 = abs(ends) < threshold;
        distance = select(distance, half2(4.5f), use1);
        ends = select(ends, tap1, use1);
        bool2 use2 = abs(ends) < threshold;
        distance = select(distance, half2(8.5f), use2);
        ends = select(ends, tap2, use2);
        bool2 use3 = abs(ends) < threshold;
        distance = select(distance, half2(20.5f), use3);
        ends = select(ends, tap3, use3);
        float end = distance.y <= distance.x ? ends.y : ends.x;
        blend = (end < 0) != (l < mid) ? 0.5f - min(distance.x, distance.y) / (distance.x + distance.y) : 0;
    }
    float2 finalUV = uv + normal * max(blend, float(sub));
    return half4(image.sample(s, finalUV, level(0.0f)).rgb, center.a);
}
)metal";

#endif
