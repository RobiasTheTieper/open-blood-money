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
    float3 color = light * albedo * (1 - .52*metal);
    // Broad ground/sky reflection, softened on rough finishes. Baked
    // occlusion attenuates the environment and key light indoors.
    float horizon = reflect(-v,n).y;
    float3 sky = lerp(float3(.14,.11,.08),float3(.64,.74,.91),
                      smoothstep(-.18-.6*rough,.18+.6*rough,horizon));
    float3 fresnel = f0+(1-f0)*pow(1-saturate(dot(n,v)),5);
    float reflection = lerp(.42,1,metal) * (1-.85*rough);
    float3 shine = light*(sky*fresnel*reflection
        + .42*Specular(n,v,sun,f0,rough)
        + finish.z*.35*Specular(n,v,sun,.04,max(.12,finish.w)));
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
    if (maps.w > 0) {
        float3 highlight = max(0, color - .75);
        color = min(color, .75) + highlight / (1 + 4 * highlight);
    }
    color = saturate(sqrt(max(color,0))*BoneColor[2].rgb);
    return float4(lerp(color,FogColor.rgb,Input.Fog*FogColor.a),alpha);
}
