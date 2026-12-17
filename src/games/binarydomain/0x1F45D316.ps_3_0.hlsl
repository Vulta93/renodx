// Binary Domain HUD font (ps_3_0 0x1F45D316, ps_font_l8.pso).
// Clamps output to [0, 1] as the original 8-bit HUD buffer did, and triggers pre-HUD scene capture if drawn before 0x707C2DA8.
sampler2D s0 : register(s0);

float4 main(float4 color : COLOR0, float2 uv : TEXCOORD0) : COLOR {
  const float4 texel = tex2D(s0, uv);
  return saturate(float4(color.rgb, texel.g * color.a));
}
