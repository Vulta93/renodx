#include "./shared.h"

Texture2D<float4> t0 : register(t0);

SamplerState s0_s : register(s0);

cbuffer cb0 : register(b0) {
  float4 cb0[8];
}

void main(
    float4 v0: SV_Position0,
    float2 v1: TEXCOORD0,
    out float4 o0: SV_Target0) {
  float2 r0 = (v1.xy - 0.5f) * 2.f;
  float vignette = max(0.f, 1.f - dot(r0, r0) * cb0[7].x);
  float4 r1 = t0.Sample(s0_s, v1.xy) - cb0[6].xxxx;
  r1 = (RENODX_TONE_MAP_TYPE != 0.f) ? max(0.f, r1) : saturate(r1);
  o0 = vignette * r1;
  return;
}
