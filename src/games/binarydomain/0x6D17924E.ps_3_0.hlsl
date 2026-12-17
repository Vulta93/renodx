#include "./shared.h"

// Binary Domain damage vignette (ps_3_0 0x6D17924E, fx_damage.fxo).
float4 c_ps_user : register(c192);
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);

float4 main(
    float4 v0 : TEXCOORD0,
    float3 v1 : TEXCOORD1,
    float2 v2 : TEXCOORD2,
    float3 v3 : TEXCOORD3,
    float4 v4 : TEXCOORD4) : COLOR {
  const float radial = length(v2);
  const float mask = saturate((radial * v3.y * 1.41421354f + v3.z) * tex2D(s1, v0.zw).x);
  const float3 s_center = tex2D(s0, v0.xy).rgb;
  const float3 s_sum = (tex2D(s0, v4.xy).rgb + s_center + tex2D(s0, v4.zw).rgb) * v1 * mask;
  const float luma = dot(float3(0.298999995f, 0.587000012f, 0.114f), s_center);
  const float denom = max(max(0.00392156886f, luma), c_ps_user.x);
  float3 out_color = s_sum / denom + s_center;
  out_color = (RENODX_TONE_MAP_TYPE == renodx::draw::TONE_MAP_TYPE_VANILLA) ? saturate(out_color) : max(0.f, out_color);
  return float4(out_color, 1.f);
}
