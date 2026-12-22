#define WORLD_REFLECTIONS
#include "surface.hlsl"

// glTF world meshes use linear factors and lighting. The game's render target
// and its PNG samplers use display-space values, like the PC material pass.
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
Texture2D<float4> NormalMap : register(t1, space2);
[[vk::combinedImageSampler]] [[vk::binding(1, 2)]]
SamplerState NormalSampler : register(s1, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
Texture2D<float4> MetalRough : register(t2, space2);
[[vk::combinedImageSampler]] [[vk::binding(2, 2)]]
SamplerState MetalSampler : register(s2, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
Texture2D<float4> Lightmap : register(t3, space2);
[[vk::combinedImageSampler]] [[vk::binding(3, 2)]]
SamplerState LightSampler : register(s3, space2);
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]]
Texture2D<float4> Probe : register(t4, space2);
[[vk::combinedImageSampler]] [[vk::binding(4, 2)]]
SamplerState ProbeSampler : register(s4, space2);

struct WorldVaryings
{
    precise float4 Position : SV_Position;
    float2 UV : TEXCOORD0;
    float3 Light : TEXCOORD1;
    float Fog : TEXCOORD2;
    float3 World : TEXCOORD3;
    float3 Normal : TEXCOORD4;
    float2 LightUV : TEXCOORD5;
    CLIP_DISTANCE_OUTPUT
};

WorldVaryings VSWorld(VSInput Input, [[vk::location(3)]] float4 Normal : TEXCOORD3,
                      [[vk::location(4)]] float2 LightUV : TEXCOORD4)
{
    VSOutput Base = VSMain(Input);
    WorldVaryings Output;
    Output.Position = Base.Position;
    Output.UV = Base.UV;
    Output.Light = Input.Color.rgb;
    Output.LightUV = LightUV;
    Output.Fog = Base.Fog;
    Output.World = mul(Input.Position, ObjectToWorld).xyz;
    Output.Normal = mul(float4(Normal.xyz * 2 - 1, 0), ObjectToWorld).xyz;
    WRITE_CLIP_DISTANCE(Output, Base.Clip);
    return Output;
}

// GGX distribution with Schlick Fresnel and correlated Smith visibility.
float3 Specular(float3 n, float3 v, float3 l, float3 f0, float rough)
{
    float3 h = SafeNormalize(v + l);
    float nv = saturate(dot(n,v)), nl = saturate(dot(n,l)), nh = saturate(dot(n,h));
    float a = rough * rough, a2 = a*a;
    float d = nh*nh*(a2-1)+1;
    float vis = nl*sqrt(nv*nv*(1-a2)+a2) + nv*sqrt(nl*nl*(1-a2)+a2);
    float3 fresnel = f0 + (1-f0)*pow(1-saturate(dot(h,v)),5);
    return fresnel * (a2 * nl / max(0.000001, 6.2831853 * d*d * vis));
}

// What a room looks like in a direction, blurred for a roughness. The map is an
// octahedron unfolded round its top, in glTF axes. A border of 1/32 repeats the
// texels across the fold, so that no level needs special care at the edges.
static const float PROBE_SMOOTH = .12, PROBE_ROUGH = .75;
float3 Surroundings(float3 at, float3 r, float rough, float finest)
{
    if (ProbeHigh.w > 0) {
        // Aim from the probe at the spot on the room's walls that the ray meets.
        at = clamp(at, ProbeLow.xyz, ProbeHigh.xyz);
        r += .0002 * (1 - step(.0001, abs(r)));
        float3 far = max((ProbeLow.xyz - at) / r, (ProbeHigh.xyz - at) / r);
        r = at + r * min(far.x, min(far.y, far.z)) - ProbeCentre.xyz;
    }
    r.z = -r.z;
    r /= max(.0001, abs(r.x) + abs(r.y) + abs(r.z));
    float2 side = float2(r.x < 0 ? -1 : 1, r.z < 0 ? -1 : 1);
    float2 uv = .5 + 15. / 32 * (r.y < 0 ? (1 - abs(r.zx)) * side : r.xz);
    float level = clamp(max((rough - PROBE_SMOOTH) / (PROBE_ROUGH - PROBE_SMOOTH) * ProbeCentre.w, finest), 0, ProbeCentre.w);
    // The sampler only blends between levels with the mipmap setting on.
    float below = floor(level);
    float4 a = Probe.SampleLevel(ProbeSampler, uv, below), b = Probe.SampleLevel(ProbeSampler, uv, below + 1);
    // The lightmap's encoding. Alpha extends it from 4 to 64 for lamps.
    return lerp(a.rgb * a.rgb * (64 - 60 * a.a), b.rgb * b.rgb * (64 - 60 * b.a), level - below);
}

// Split-sum factors for f0 and for white (Karis's fit for mobile hardware).
float2 EnvironmentScale(float rough, float nv)
{
    float4 r = rough * float4(-1, -.0275, -.572, .022) + float4(1, .0425, 1.04, -.04);
    float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    return float2(-1.04, 1.04) * a + r.zw;
}

float4 PSWorld(WorldVaryings Input) : SV_Target0
{
    // Reuse general.hlsl's fragment block. World surfaces have no bone lights.
    float3 eye = BoneDirection[0].xyz;
    float4 finish = BoneDirection[1]; // metal, rough, coat, coat roughness
    float4 maps = BoneDirection[2];   // normal scale, height in cm, baked vertices, GI atlas width
    float4 base = Diffuse.Sample(DiffuseSampler, Input.UV);
    float3 texel = base.rgb;
    float cover = base.a * BoneColor[0].a, cutoff = BoneColor[1].a; // cut out above 0, see-through below
#ifndef NO_ALPHA_TEST
    clip(cover - cutoff);
#endif
    float3 albedo = texel * texel * BoneColor[0].rgb;
    float2 mr = MetalRough.Sample(MetalSampler, Input.UV).bg;
    float metal = saturate(mr.x * finish.x);
    float rough = clamp(mr.y * finish.y, 0.12, 1);
    float3 n = SafeNormalize(Input.Normal);
    float3 v = SafeNormalize(eye - Input.World);
    if (dot(n,v)<0) n = -n;
    float3 dx = ddx(Input.World), dy = ddy(Input.World);
    float3 tx = cross(dy,n), ty = cross(n,dx);
    float2 du = ddx(Input.UV), dv = ddy(Input.UV);
    float3 t = tx*du.x + ty*dv.x, b = tx*du.y + ty*dv.y;
    float det = dot(dx,tx);
    float signDet = det < 0 ? -1 : 1;
    float3 tangent = NormalMap.Sample(NormalSampler, Input.UV).xyz*2-1;
    if (tangent.z == -1) // BC5 has no blue
        tangent.z = sqrt(saturate(1-dot(tangent.xy,tangent.xy)));
    if (maps.x != 0)
        n = SafeNormalize(n*tangent.z + maps.x*signDet*(SafeNormalize(t)*tangent.x + SafeNormalize(b)*tangent.y));
    float height = dot(texel, float3(.2126,.7152,.0722))*maps.y;
    if (maps.y != 0)
        n = SafeNormalize(n - signDet*(tx*ddx(height) + ty*ddy(height))/max(abs(det),.00001));

    float3 sun = SafeNormalize(float3(-.48,.8,-.36));
    float3 baked = Input.Light * Input.Light;
    float3 light = baked * lerp(.35 + .65*saturate(dot(sun,n)), 1, maps.z);
    if (maps.w > 0) {
        // The UV islands have a gutter. Limit the mip footprint to keep
        // unrelated rooms out of each other's lighting at a distance.
        float2 sx = ddx(Input.LightUV) * maps.w, sy = ddy(Input.LightUV) * maps.w;
        float lod = .5 * log2(clamp(max(dot(sx,sx), dot(sy,sy)), 1, 16));
        float3 encoded = 2 * Lightmap.SampleLevel(LightSampler, Input.LightUV, lod).rgb;
        light = encoded * encoded;
    }
    float3 f0 = lerp(.04,albedo,metal);
    float3 color, shine;
    if (ProbeCentre.w > 0) {
        float3 r = reflect(-v, n);
        // Curved and bumpy surfaces cover several texels with a pixel.
        float3 rx = ddx(r), ry = ddy(r);
        float finest = .5 * log2(max(1e-9, max(dot(rx,rx), dot(ry,ry)))) + 2.25 + ProbeCentre.w;
        // A spot darker than the room is sheltered from what the probe sees.
        // Rough finishes gather from all sides, like the baked light itself.
        float share = cutoff < 0 ? 1 : saturate(dot(light, float3(.2126,.7152,.0722)) * ProbeLow.w * lerp(6, 1.5, saturate(rough * 1.5)));
        float nv = saturate(dot(n,v)), blur = smoothstep(.55, PROBE_ROUGH, rough);
        float3 room = light;
        [branch] if (blur < 1)
            room = lerp(Surroundings(Input.World, r, rough, finest) * share, light, blur);
        float2 scale = EnvironmentScale(rough, nv);
        float3 mirror = f0 * scale.x + scale.y;
        color = light * albedo * (1 - metal) * (1 - mirror);
        shine = room * mirror;
        [branch] if (finish.z > 0) {
            float varnish = max(.12, finish.w);
            scale = EnvironmentScale(varnish, nv);
            float coat = finish.z * (.04 * scale.x + scale.y);
            color *= 1 - coat;
            shine = shine * (1 - coat) + coat * share * Surroundings(Input.World, r, varnish, finest);
        }
    } else {
        color = light * albedo * (1 - .52*metal);
        // Broad ground/sky reflection, softened on rough finishes. Baked
        // occlusion attenuates the environment and key light indoors.
        float horizon = reflect(-v,n).y;
        float3 sky = lerp(float3(.14,.11,.08),float3(.64,.74,.91),
                          smoothstep(-.18-.6*rough,.18+.6*rough,horizon));
        float3 fresnel = f0+(1-f0)*pow(1-saturate(dot(n,v)),5);
        float reflection = lerp(.42,1,metal) * (1-.85*rough);
        shine = light*(sky*fresnel*reflection
            + .42*Specular(n,v,sun,f0,rough)
            + finish.z*.35*Specular(n,v,sun,.04,max(.12,finish.w)));
    }
    for (int i=0;i<LightCount.x;i++) {
        SurfaceLight lamp = Lamps[i];
        float3 delta = lamp.PositionRadius.xyz-Input.World;
        float dist = dot(delta,delta);
        float range = saturate(1-dist*lamp.PositionRadius.w);
        float3 l = delta*rsqrt(max(.0001,dist));
        float cone = lamp.DirectionCone.w;
        float spot = cone < -1 ? 1 : smoothstep(cone,lerp(cone,1,.25),dot(-l,lamp.DirectionCone.xyz));
        float3 beam = lamp.Radiance.rgb*range*range*spot;
        color += beam*albedo*(1-metal)*saturate(dot(n,l));
        shine += beam*(Specular(n,v,l,f0,rough) + finish.z*Specular(n,v,l,.04,max(.12,finish.w)));
    }
    float alpha = 1;
    if (cutoff < 0) {
        // Reflections stay visible on clear glass.
        alpha = saturate(cover + dot(shine, float3(.2126,.7152,.0722)));
        color *= cover / max(alpha,.001);
        shine /= max(alpha,.001);
    }
    color += shine + BoneColor[1].rgb * texel * texel;
    if (maps.w > 0 || ProbeCentre.w > 0) {
        float3 highlight = max(0, color - .75);
        color = min(color, .75) + highlight / (1 + 4 * highlight);
    }
    color = saturate(sqrt(max(color,0))*BoneColor[2].rgb);
    return float4(lerp(color,FogColor.rgb,Input.Fog*FogColor.a),alpha);
}
