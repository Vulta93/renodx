#include "./tonemap_common.hlsli"

// Binary Domain tone map and composite (ps_3_0 0xD46EFAB6, ps_tonemap_bloom.pso, drawn twice per frame: once with the
// full resolution particle layer, once with the half resolution one, with a constant write 0x76589376 between them).
// Vanilla: scene (R16G16B16A16F, linear, tiny units) * c66.x (CPU auto exposure) -> sqrt(1 - exp(-x)) (gamma 2 encoded,
// per channel, no LUT) -> (curve + bloom) * layer.a + layer.rgb, with bloom and layer already gamma 2 encoded, written to
// an 8-bit target. The display decodes that with its own EOTF (~2.2), so the light on screen is the encoded value ^ 2.2.
// This replacement works in that display-linear domain. Tone Mapper None / Roll-off: below a knee it reproduces vanilla
// exactly, above it the curve continues linearly instead of closing at white. Tone Mapper PsychoV: PsychoV17 anchored to
// the vanilla curve (midgray). The result stays in the game's 2.2 encoding, which is the vanilla encoded value in the SDR
// range, so the fog sprites and the AA pass that follow blend as they always did. Grading, the Game / UI brightness split
// and the roll-off (Roll-off and PsychoV tone mappers) happen later, in 0x19BC57FB, on the finished scene.

float4 c_location[3] : register(c64);  // c65 = (1 / size, half texel), c66.x = exposure
float4 c_ps_user : register(c192);     // c192.x = layer sampling offset scale
sampler2D scene_texture : register(s0);
sampler2D layer_texture : register(s1);
sampler2D bloom_texture : register(s2);

float4 main(float2 vpos : VPOS) : COLOR {
  const float4 c65 = c_location[1];
  const float2 uv = vpos * c65.xy + c65.zw;
  const float3 scene = max(0.f, tex2D(scene_texture, uv).rgb * c_location[2].x);
  const float3 bloom = tex2D(bloom_texture, uv).rgb;
  const float4 layer = tex2D(layer_texture, c65.xy * vpos + c65.zw * c_ps_user.x);

  // Vanilla blends bloom and the particle layer in the encoded domain (what the 8-bit target held; its alpha was clamped).
  const float3 encoded = (ToneMapSceneEncoded(scene) + bloom) * saturate(layer.a) + layer.rgb;
  return FinalizeToneMapComposite(encoded);
}
