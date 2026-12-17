#include "./shared.h"

// Binary Domain near-dead damage vignette (ps_3_0 0x396C9CEE, fx_damage_neardead.fxo).
float4 c_ps_user : register(c192);
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);

float4 main(
    float4 v0 : TEXCOORD0,
    float3 v1 : TEXCOORD1,
    float4 v2 : TEXCOORD2,
    float3 v3 : TEXCOORD3,
    float4 v4 : TEXCOORD4) : COLOR {
  const bool is_vanilla = (RENODX_TONE_MAP_TYPE == renodx::draw::TONE_MAP_TYPE_VANILLA);
  const float radial = length(v2.xy);
  const float mask = saturate((radial * v3.y * 1.41421354f + v3.z) * tex2D(s1, v0.zw).x);
  const float3 s_center = tex2D(s0, v0.xy).rgb;
  const float3 s_sum = (tex2D(s0, v4.xy).rgb + s_center + tex2D(s0, v4.zw).rgb) * v1 * mask;
  const float y = dot(float3(0.298999995f, 0.587000012f, 0.114f), s_center) + v2.w;
  const float u = dot(float3(-0.168740004f, -0.331259996f, 0.5f), s_center) * v2.z;
  const float v = dot(float3(0.5f, -0.418689996f, -0.0813099965f), s_center) * v2.z;
  float3 desat = float3(
      y + 1.40199995f * v,
      y - 0.344139993f * u - 0.714139998f * v,
      y + 1.77199996f * u);
  desat = is_vanilla ? saturate(desat) : max(0.f, desat);
  const float luma = dot(float3(0.298999995f, 0.587000012f, 0.114f), desat);
  const float denom = max(max(0.00392156886f, luma), c_ps_user.x);
  float3 out_color = s_sum / denom + desat;
  out_color = is_vanilla ? saturate(out_color) : max(0.f, out_color);
  return float4(out_color, 1.f);
}
