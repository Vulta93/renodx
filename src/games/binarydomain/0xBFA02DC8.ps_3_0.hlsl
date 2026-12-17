#include "./tonemap_common.hlsli"

// Binary Domain tone map and composite without bloom (ps_3_0 0xBFA02DC8, ps_tonemap.pso).

float4 c_location[3] : register(c64);  // c65 = (1 / size, half texel), c66.x = exposure
float4 c_ps_user : register(c192);     // c192.x = layer sampling offset scale
sampler2D scene_texture : register(s0);
sampler2D layer_texture : register(s1);

float4 main(float2 vpos : VPOS) : COLOR {
  const float4 c65 = c_location[1];
  const float2 uv = vpos * c65.xy + c65.zw;
  const float3 scene = max(0.f, tex2D(scene_texture, uv).rgb * c_location[2].x);
  const float4 layer = tex2D(layer_texture, c65.xy * vpos + c65.zw * c_ps_user.x);

  const float3 encoded = ToneMapSceneEncoded(scene) * saturate(layer.a) + layer.rgb;
  return FinalizeToneMapComposite(encoded);
}
