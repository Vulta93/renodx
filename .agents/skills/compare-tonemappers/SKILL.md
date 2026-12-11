---
name: compare-tonemappers
description: "Compare candidate HDR tonemappers, presets, or shader modes (Vanilla+, Extended Vanilla, RenoDRT, PsychoV, ACES, Neutwo) using DevKit MCP sweeps, OKLab highlight hue-twist metrics, SDR fidelity vs vanilla, headroom utilization, synthetic HDR stress-pattern injection, and dark-theme comparison charts."
argument-hint: "[game/mod name, candidate tonemappers or setting key, and target view]"
---

# Compare Tonemappers

Use this skill when you have two or more working HDR tonemapper candidates (or presets/settings) that look similar in normal gameplay and you need objective, repeatable evidence to choose the best default and tune its parameters.

## Boundaries and handoffs

- Requires a proven tonemap/output pass and a working mod or live shader setup:
  - Hand off to [swapchain-resource-analysis](../swapchain-resource-analysis/SKILL.md) if the output pass, swapchain format, or 8-bit bottlenecks are not proven yet (use `devkit_trace_resource_chain`).
  - Hand off to [handle-sdr-tonemap-lut](../handle-sdr-tonemap-lut/SKILL.md) for implementing or modifying the actual tonemap/LUT/bridge shader math.
  - Hand off to [hdr-test-pattern-generation](../hdr-test-pattern-generation/SKILL.md) to generate synthetic EXR/HDR sweep textures for stress testing.
  - Hand off to [analysis-graphing](../analysis-graphing/SKILL.md) to render dark-theme tone-curve and hue-sweep comparison plots from the measured JSON data.

Default RenoDX behavior is **neutral**: prefer the candidate that preserves vanilla's SDR shadows, midtones, and hue while extending headroom cleanly into HDR without hue twist, blowout, or clipping artifacts.

---

## Step 1: Live-Scene Quantitative Sweep (`devkit_compare_tonemappers`)

Pick 2–3 representative scenes (a bright outdoor sky/sun scene, a dark interior with bright speculars/fire/neon, and a neutral midtone scene) and pause or steady the camera.

1. Confirm the mod is registered and find the tonemap setting key or preset indices:
   - Call `devkit_list_mod_settings` (filter with `query: "ToneMap"` if needed).
2. Identify the final output `resourceViewHandle` (use `devkit_status` for a Display Proxy's `backBufferViews`, or `devkit_frame_overview` / `devkit_trace_resource_chain` for native HDR output).
3. Run `devkit_compare_tonemappers` with Vanilla / Preset Off as `baselineIndex: 0` and your candidates (e.g. `Vanilla+`, `RenoDRT`, `PsychoV`), passing `outputDir` if you want heatmap and diff PNGs to inspect visually:
   - Example: `settingKey: "ToneMapType"`, `candidates: [{label: "Vanilla", value: 0}, {label: "RenoDRT", value: 2}, {label: "PsychoV", value: 3}]`, `signal: "scrgb"` (or `"pq"`), `peakNitsTarget: 1000`, `settleFrames: 3`.
   - `devkit_compare_tonemappers` automatically restores all modified settings when the sweep finishes.

### How to read the scorecard

| Metric | What it reveals | Healthy target |
|---|---|---|
| `sdrMeanOklabDeltaE` & `sdrMedianAbsLumaDelta` | Whether the candidate alters the game's vanilla SDR art direction (`<= 80 nits`). | Lowest vs Vanilla (`< 1.0` ΔE ideal for neutral default). |
| `shadowP1LumaDelta` | Crushed blacks (negative) or lifted black floor (positive). | Near `0`. |
| `highlightP95HueShiftDeg` | Per-channel hue twist on bright saturated colors (fire turning yellow, blue neon turning purple). | `< 5°` ideal; `> 12°` indicates visible hue twist. |
| `midHighlightChromaRatio` / `brightHighlightChromaRatio` | Highlight saturation behavior (`100–400 nits` and `> 400 nits`). | `0.7–1.1` natural; `< 0.45` = washed-out blowout; `> 1.3` = radioactive oversaturation. |
| `p99_9Luminance` / `peakLuminance` / `peakClippedPercent` | Whether headroom is used smoothly without flat clipping at `peakNitsTarget`. | Approaches target peak smoothly with `< 0.5%` hard-clipped. |
| `nanInfCount` / `negativeRgbCount` | Shader math hazards (`pow` on negative, division by zero, unguarded gamut math). | `0` NaN/Inf; minimal negatives. |

---

## Step 2: Synthetic HDR Stress-Test Injection (When Scenes Lack Extreme Colors)

Normal gameplay rarely exercises `0.001` shadow detail, `30x` specular white, and pure saturated RGBCMY highlights at the same time.

1. Use [hdr-test-pattern-generation](../hdr-test-pattern-generation/SKILL.md) to generate a deterministic float EXR/HDR sweep containing:
   - A log luminance ramp (`0.001` to `64.0`), and
   - Saturated RGBCMY hue bars at `0.18`, `1.0`, `4.0`, `16.0`, and `64.0`.
2. Inject the pattern into the tonemap pass's input SRV with `devkit_replace_resource_with_file`.
3. Re-run `devkit_compare_tonemappers` (or `devkit_measure_tone_curve` per candidate) on the post-tonemap / post-LUT target.
4. Hand the saved JSON results to [analysis-graphing](../analysis-graphing/SKILL.md) to plot the candidate transfer curves and hue-twist sweeps on a single dark-theme chart.

---

## Step 3: Decision Matrix

- **Pick Extended Vanilla / Vanilla+** when the game already has an analytical filmic curve (ACES, Hejl-Dawson, Uncharted2), no baked-in SDR LUT clip, and `devkit_compare_tonemappers` shows near-zero `sdrMeanOklabDeltaE` and acceptable `highlightP95HueShiftDeg`.
- **Pick RenoDRT** when the game relies on stylized 3D LUT grading or a harsh vanilla clip, and you need neutral SDR fidelity plus explicit highlight hue/blowout control.
- **Pick PsychoV** when scenes span very wide dynamic range (`20x–100x` sun/speculars) and RenoDRT looks either too flat or too saturated; measure the real scene top first (`devkit_analyze_resource` on the pre-tonemap input) so White Clip / limiter start are grounded in measured data.
- **Post-tonemap additive bloom/particles:** If `devkit_trace_resource_chain` shows bloom or particles added *after* tonemapping, verify with `devkit_compare_tonemappers` at `measurePoint: "frame_end"` that highlights do not overshoot or clip harshly (e.g., lower PsychoV limiter start or clamp scratch copies where vanilla relied on 8-bit saturation).
