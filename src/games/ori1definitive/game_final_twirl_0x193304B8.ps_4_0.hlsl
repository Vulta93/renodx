#include "./common.hlsl"

Texture2D<float4> t2 : register(t2);

Texture2D<float4> t1 : register(t1);

Texture2D<float4> t0 : register(t0);

SamplerState s2_s : register(s2);

SamplerState s1_s : register(s1);

SamplerState s0_s : register(s0);

cbuffer cb0 : register(b0) {
  float4 cb0[24];
}

void main(
    float4 v0: SV_POSITION0,
    float2 v1: TEXCOORD0,
    float2 w1: TEXCOORD1,
    float2 v2: TEXCOORD2,
    out float4 o0: SV_Target0) {
  float4 r0, r1, r2, r3, r4, r5, r6, r7, r8;

  float2 d = v1.xy - 0.5f;
  float r = length(d);
  float edge_t = saturate(2.f * max(abs(d.x), abs(d.y)));
  edge_t = edge_t * edge_t * (3.f - 2.f * edge_t);
  float blend_t = min(r * 2.f, edge_t);
  float s_twirl, c_twirl;
  sincos(cb0[23].x, s_twirl, c_twirl);
  float2 rel = v1.xy - cb0[22].xy;
  float2 rot = float2(rel.x * c_twirl - rel.y * s_twirl, rel.y * c_twirl + rel.x * s_twirl);
  float2 twirled_uv = lerp(rot, rel, blend_t) + cb0[22].xy;
  float2 twirl_delta = twirled_uv - v1.xy;

  r0.xy = -cb0[16].xy + v1.xy;
  r0.x = dot(r0.xy, r0.xy);
  r0.x = saturate(cb0[16].w * r0.x);
  r0.yz = -cb0[17].xy + v1.xy;
  r0.y = dot(r0.yz, r0.yz);
  r0.y = saturate(cb0[17].w * r0.y);
  r0.x = r0.x * r0.y;
  r0.yz = -cb0[18].xy + v1.xy;
  r0.y = dot(r0.yz, r0.yz);
  r0.y = saturate(cb0[18].w * r0.y);
  r0.x = r0.x * r0.y;
  r0.yz = twirled_uv * float2(2, 2) + float2(-1, -1);
  r0.y = dot(r0.yz, r0.yz);
  r0.z = 2.5 * r0.y;
  r0.yz = min(float2(1, 1), r0.yz);
  r0.y = r0.y * cb0[8].x + 0.142849997;
  r0.x = r0.x * r0.z;
  r0.xz = cb0[20].xy * r0.xx;

  r1.xyzw = t0.Sample(s2_s, v2.xy).xyzw;
  r1.xy = (r1.xy + float2(-0.498039216, -0.498039216)) * float2(0.100000001, 0.100000001) + twirl_delta;
  r1.zw = r1.xy + v1.xy;
  r1.xy = r1.xy + v2.xy;
  r2.xyzw = t2.Sample(s1_s, r1.xy).xyzw;  // blur
  r2.xyzw = saturate(-r2.xyzw * cb0[19].xxxx + float4(1, 1, 1, 1));

  r3.xyzw = t1.Sample(s0_s, r1.zw).xyzw;  // game render

  r0.w = saturate(r3.w) * 0.5 + 1;
  r1.xy = r0.xz * r0.ww + r1.zw;
  r4.xyzw = t1.Sample(s0_s, r1.xy).xyzw;
  r3.xyzw = r4.xyzw + r3.xyzw;
  r1.xy = -r0.xz * r0.ww + r1.zw;
  r0.xz = r0.xz * r0.ww;
  r4.xyzw = t1.Sample(s0_s, r1.xy).xyzw;
  r3.xyzw = r4.xyzw + r3.xyzw;
  r1.xy = r0.xz * float2(2, 2) + r1.zw;
  r4.xyzw = t1.Sample(s0_s, r1.xy).xyzw;
  r3.xyzw = r4.xyzw + r3.xyzw;
  r1.xy = -r0.xz * float2(2, 2) + r1.zw;
  r4.xyzw = t1.Sample(s0_s, r1.xy).xyzw;
  r3.xyzw = r4.xyzw + r3.xyzw;
  r1.xy = r0.xz * float2(3, 3) + r1.zw;
  r0.xz = -r0.xz * float2(3, 3) + r1.zw;
  r4.xyzw = t1.Sample(s0_s, r0.xz).xyzw;
  r1.xyzw = t1.Sample(s0_s, r1.xy).xyzw;
  r1.xyzw = r3.xyzw + r1.xyzw;
  r1.xyzw = r1.xyzw + r4.xyzw;
  r0.xyzw = r1.xyzw * r0.yyyy;
  r1.xyz = (cb0[15].xyz * r0.xyz);

  float3 color_hdr = 0.f, color_sdr = 0.f;
  r1.rgb = max(0.f, r1.rgb);
  if (RENODX_TONE_MAP_TYPE) {
    color_hdr = renodx::math::SignPow(r1.rgb, 2.2f);
    color_sdr = renoDRTSmoothClamp(color_hdr);
    r1.rgb = renodx::math::SignPow((color_sdr), 1.f / 2.2f);
  }

  r1.rgb = saturate(r1.rgb);

  r3.xyz = r1.xyz * r1.xyz;
  r4.xyz = r3.xyz * r1.xyz;
  r5.w = r4.x;
  r6.xyz = float3(1, 1, 1) + -r1.xyz;
  r7.xyz = r6.xyz * r6.xyz;
  r8.xyz = r7.yxz * r6.yxz;
  r3.xyz = r6.xyz * r3.xyz;
  r1.xyz = r7.xzy * r1.xzy;
  r5.x = r8.y;
  r5.y = r1.x;
  r5.z = r3.x;
  r5.x = dot(r5.xyzw, cb0[12].xyzw);
  r1.x = r8.z;
  r8.y = r1.z;
  r8.z = r3.y;
  r1.z = r3.z;
  r8.w = r4.y;
  r1.w = r4.z;
  r5.z = dot(r1.xyzw, cb0[14].xyzw);
  r5.y = dot(r8.xyzw, cb0[13].xyzw);
  r0.xyz = r5.xyz * cb0[9].xxx;

  float3 color_pre_offset = r0.rgb;

  r0.rgb += cb0[9].y;  // offset

  float3 color_post_offset = r0.rgb;

  r0.rgb = CorrectBlack(color_pre_offset, color_post_offset, cb0[9].y);

  r1.x = saturate(dot(r0.xyz, float3(0.219999999, 0.707000017, 0.0710000023)));
  r1.xyzw = r1.xxxx + -r0.xyzw;
  r0.xyzw = cb0[10].xxxx * r1.xyzw + r0.xyzw;
  r0.xyzw = float4(1, 1, 1, 1) + -r0.xyzw;
  o0.xyzw = -r2.xyzw * r0.xyzw + float4(1, 1, 1, 1);

  o0.rgb = ApplyToneMap(o0.rgb, color_hdr, color_sdr);
  o0.a = saturate(o0.a);

  return;
}
