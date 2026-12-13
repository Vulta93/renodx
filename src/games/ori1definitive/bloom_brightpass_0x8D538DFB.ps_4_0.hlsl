#include "./shared.h"

Texture2D<float4> t0 : register(t0);

SamplerState s0_s : register(s0);

cbuffer cb0 : register(b0) {
  float4 cb0[7];
}

void main(
    float4 v0: SV_Position0,
    float2 v1: TEXCOORD0,
    out float4 o0: SV_Target0) {
  float4 r0 = t0.Sample(s0_s, v1.xy) - cb0[6].xxxx;
  o0 = (RENODX_TONE_MAP_TYPE != 0.f) ? max(0.f, r0) : saturate(r0);
  return;
}
