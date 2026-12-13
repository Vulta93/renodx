Texture2D<float4> t0 : register(t0);

SamplerState s0_s : register(s0);

cbuffer cb0 : register(b0) {
  float4 cb0[25];
}

void main(
    float4 v0: SV_POSITION0,
    float2 v1: TEXCOORD0,
    float2 w1: TEXCOORD1,
    float2 v2: TEXCOORD2,
    out float4 o0: SV_Target0) {
  float4 r0;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xyzw = t0.Sample(s0_s, v1.xy).xyzw;
  float3 sdr_part = min(r0.xyz, 1.f);
  float3 hdr_excess = max(0.f, r0.xyz - 1.f);
  float fade_scale = saturate(cb0[24].x) * saturate(1.f + min(0.f, cb0[24].y));
  o0.xyz = max(0.f, sdr_part * cb0[24].xxx + cb0[24].yyy) + hdr_excess * fade_scale;
  o0.w = saturate(r0.w);
  return;
}
