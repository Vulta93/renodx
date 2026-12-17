#ifndef SRC_GAMES_BINARYDOMAIN_TONEMAP_COMMON_HLSLI_
#define SRC_GAMES_BINARYDOMAIN_TONEMAP_COMMON_HLSLI_

#include "./shared.h"

static const float TONE_MAP_TYPE_PSYCHOV = 5.f;  // addon-only value (renodx::draw uses 0-3, Roll-off is 4)

// Vanilla display light (1 - exp(-x)) ^ 1.1 is kept up to x = 1.7 (0.801, 0.904 encoded), then continues with the slope
// it has there (0.1969 per unit of exposed scene), so highlights keep their gradient instead of closing at white.
static const float KNEE_SCENE = 1.7f;
static const float KNEE_LIGHT = 0.800994f;
static const float KNEE_SLOPE = 0.196939f;

// PsychoV anchors on the vanilla curve (output midgray, analytic slope): the vanilla display light (1 - e^-x)^1.1 reaches
// midgray 0.18 at an exposed scene value of 0.236185, where cone = x * V'(x) / V(x) = 0.97521.
static const float PSYCHOV_ANCHOR_IN = 0.236185f;
static const float PSYCHOV_ANCHOR_OUT = 0.18f;
static const float PSYCHOV_CONE_RESPONSE = 0.97521f;

float3 ToneMapSceneEncoded(float3 exposed_scene) {
  const float3 vanilla_light = pow(1.f - exp2(-1.44269502f * exposed_scene), 1.1f);
  float3 light = vanilla_light;
  [branch]
  if (RENODX_TONE_MAP_TYPE == TONE_MAP_TYPE_PSYCHOV) {
    // Arguments follow the declaration of psychotm_test17 (src/shaders/tonemap/psychov/test17.hlsl). Exposure, highlights,
    // shadows, contrast and purity stay neutral because the grading sliders run later on the finished scene. Bleaching is
    // off (an observer effect that desaturates bright colors, so not neutral); the unused clip point, adaptation contrast
    // and white curve mode keep the function defaults. Negative lobes are clamped like the 8-bit target did.
    light = max(0.f, renodx::tonemap::psychov::psychotm_test17(
                         exposed_scene,
                         RENODX_PEAK_WHITE_NITS / RENODX_DIFFUSE_WHITE_NITS,
                         1.f,
                         1.f,
                         1.f,
                         1.f,
                         1.f,
                         0.f,
                         100.f,
                         1.f,
                         1.f,
                         0,
                         PSYCHOV_CONE_RESPONSE,
                         PSYCHOV_ANCHOR_IN.xxx,
                         PSYCHOV_ANCHOR_OUT.xxx,
                         1.f,
                         1));
  } else if (RENODX_TONE_MAP_TYPE != renodx::draw::TONE_MAP_TYPE_VANILLA) {
    light = lerp(vanilla_light, KNEE_LIGHT + KNEE_SLOPE * (exposed_scene - KNEE_SCENE), step(KNEE_SCENE, exposed_scene));
  }

  return renodx::color::gamma::EncodeSafe(light, 2.2f);
}

float4 FinalizeToneMapComposite(float3 encoded) {
  [branch]
  if (RENODX_TONE_MAP_TYPE == renodx::draw::TONE_MAP_TYPE_VANILLA) {
    encoded = saturate(encoded);
  }
  return float4(encoded, 1.f);
}

#endif  // SRC_GAMES_BINARYDOMAIN_TONEMAP_COMMON_HLSLI_
