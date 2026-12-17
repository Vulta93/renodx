#ifndef SRC_GAMES_BINARYDOMAIN_CCR_COMMON_HLSLI_
#define SRC_GAMES_BINARYDOMAIN_CCR_COMMON_HLSLI_

#include "./shared.h"

float4 ApplyCcr(
    float4 v_color,
    float2 uv,
    sampler2D s0,
    float4 c_ps_user[16],
    const bool enable_sc,
    const bool enable_gm,
    const bool enable_gi,
    const bool enable_of) {
  float3 color = tex2D(s0, uv).rgb;
  const float avg = saturate(dot(color, (1.f / 3.f).xxx));
  const float inv = 1.f - avg;
  const float3 w = saturate(float3(
      inv * inv,
      (1.f - inv * inv) - avg * avg,
      avg * avg));
  const bool is_vanilla = (RENODX_TONE_MAP_TYPE == renodx::draw::TONE_MAP_TYPE_VANILLA);

  if (enable_sc) {
    const float sat = dot(c_ps_user[4].xyz, w) + c_ps_user[0].z;
    const float con = dot(c_ps_user[8].xyz, w) + c_ps_user[0].w;
    const float raw_denom = 1.f - 2.f * con;
    const float denom = (abs(raw_denom) < 1e-6f) ? ((raw_denom < 0.f) ? -1e-6f : 1e-6f) : raw_denom;
    const float y = (dot(float3(0.298999995f, 0.587000012f, 0.114f), color) + c_ps_user[0].y) / denom - con;
    const float u = dot(float3(-0.168740004f, -0.331259996f, 0.5f), color) * (sat + 1.f);
    const float v = dot(float3(0.5f, -0.418689996f, -0.0813099965f), color) * (sat + 1.f);
    color = float3(
        y + 1.40199995f * v,
        y - 0.344139993f * u - 0.714139998f * v,
        y + 1.77199996f * u);
    color = is_vanilla ? saturate(color) : max(0.f, color);
  }

  if (enable_gm) {
    const float3 gm = float3(
                          dot(c_ps_user[5].xyz, w),
                          dot(c_ps_user[9].xyz, w),
                          dot(c_ps_user[13].xyz, w))
                      + c_ps_user[1].xyz;
    const float3 exponent = gm * 0.454545468f;
    const float3 base = max(0.f, color);
    // pow(x, e) pivots around 1.0: for HDR highlights (x > 1), e > 1 would explode highlights
    // and e < 1 would crush them. Preserve x > 1 continuously while matching vanilla on [0, 1].
    color = (base > 1.f) ? base : ((base > 0.f) ? exp2(log2(max(base, 1e-10f)) * exponent) : 0.f);
    if (is_vanilla) {
      color = saturate(color);
    }
  }

  if (enable_gi) {
    const float3 g0 = (1.f - c_ps_user[6].xyz * w.x) * c_ps_user[2].xyz;
    const float3 g1 = 1.f - c_ps_user[10].xyz * w.y;
    const float3 g2 = 1.f - c_ps_user[14].xyz * w.z;
    color = color * (g0 * g1 * g2);
    color = is_vanilla ? saturate(color) : max(0.f, color);
  }

  if (enable_of) {
    const float3 offset = c_ps_user[7].xyz * w.x + c_ps_user[11].xyz * w.y + c_ps_user[15].xyz * w.z + c_ps_user[3].xyz;
    color = color + offset;
    color = is_vanilla ? saturate(color) : max(0.f, color);
  }

  return float4(color, v_color.a);
}

#endif  // SRC_GAMES_BINARYDOMAIN_CCR_COMMON_HLSLI_
