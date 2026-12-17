#include "./shared.h"

// Binary Domain distortion filter (ps_3_0 0x97ECD785, fx_distortion_filter.fxo).
float4 c_ps_user : register(c192);
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);
sampler2D s2 : register(s2);
sampler2D s3 : register(s3);

float4 main(
    float2 v0 : TEXCOORD0,
    float2 v1 : TEXCOORD1,
    float2 v2 : TEXCOORD2,
    float2 v3 : TEXCOORD3) : COLOR {
  const float weight = saturate(2.f - tex2D(s2, v2).x - tex2D(s3, v3).x);
  const float2 uv = v0 - saturate(weight * c_ps_user.xy);
  float3 out_color = tex2D(s0, uv).rgb + tex2D(s1, v1).x * c_ps_user.z;
  out_color = (RENODX_TONE_MAP_TYPE == renodx::draw::TONE_MAP_TYPE_VANILLA) ? saturate(out_color) : max(0.f, out_color);
  return float4(out_color, 1.f);
}
