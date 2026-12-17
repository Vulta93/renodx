#include "./ccr_common.hlsli"

// Binary Domain color correction (ps_3_0 0x9D5C6916, ps_ccr___________gi___).
float4 c_ps_user[16] : register(c192);
sampler2D s0 : register(s0);

float4 main(float4 v_color : COLOR0, float2 uv : TEXCOORD0) : COLOR {
  return ApplyCcr(v_color, uv, s0, c_ps_user, false, false, true, false);
}
