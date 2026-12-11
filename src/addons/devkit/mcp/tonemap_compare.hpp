/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <shared_mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../../../utils/path.hpp"
#include "../../../utils/settings.hpp"
#include "mod_settings.hpp"
#include "resource_analysis.hpp"
#include "resource_handle.hpp"

namespace renodx::addons::devkit::mcp::tonemap_compare {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

// Converts linear BT.709 RGB (1.0 = SDR diffuse white) to Björn Ottosson's OKLab (L, a, b).
// Uses std::cbrtf so out-of-gamut negative LMS values remain finite without NaNs.
[[nodiscard]] inline std::array<float, 3> LinearBt709ToOklab(float r, float g, float b) {
  const float l = (0.4122214708f * r) + (0.5363325363f * g) + (0.0514459929f * b);
  const float m = (0.2119034982f * r) + (0.6806995451f * g) + (0.1073969566f * b);
  const float s = (0.0883024619f * r) + (0.2817188376f * g) + (0.6299787005f * b);

  const float l_cbrt = std::cbrtf(l);
  const float m_cbrt = std::cbrtf(m);
  const float s_cbrt = std::cbrtf(s);

  return {
      (0.2104542553f * l_cbrt) + (0.7936177850f * m_cbrt) - (0.0040720468f * s_cbrt),
      (1.9779984951f * l_cbrt) - (2.4285922050f * m_cbrt) + (0.4505937099f * s_cbrt),
      (0.0259040371f * l_cbrt) + (0.7827717662f * m_cbrt) - (0.8086757660f * s_cbrt),
  };
}

struct CandidateMetrics {
  std::string label;
  std::uint64_t total_pixels = 0u;
  double sdr_median_abs_luma_delta = 0.0;
  double sdr_mean_oklab_delta_e = 0.0;
  double shadow_p1_luma_delta = 0.0;
  double highlight_mean_hue_shift_deg = 0.0;
  double highlight_p95_hue_shift_deg = 0.0;
  double mid_highlight_chroma_ratio = 1.0;
  double bright_highlight_chroma_ratio = 1.0;
  double p99_luminance = 0.0;
  double p99_9_luminance = 0.0;
  double peak_luminance = 0.0;
  double hdr_pixel_percent = 0.0;
  double peak_clipped_percent = 0.0;
  std::uint64_t nan_inf_count = 0u;
  std::uint64_t negative_rgb_count = 0u;
  std::vector<std::string> notes;
};

[[nodiscard]] inline CandidateMetrics EvaluateTonemapCandidate(
    std::string_view label,
    std::uint32_t width,
    std::uint32_t height,
    std::span<const float> rgba_baseline,
    std::span<const float> rgba_candidate,
    resource_analysis::Signal signal,
    double peak_nits_target) {
  CandidateMetrics metrics = {
      .label = std::string(label),
  };
  if (width == 0u || height == 0u) {
    return metrics;
  }

  const auto total_pixels = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
  if (total_pixels > (std::numeric_limits<std::size_t>::max)() / 4u) {
    throw std::invalid_argument("Tonemap comparison dimensions exceed addressable buffer size.");
  }
  const auto required_floats = static_cast<std::size_t>(total_pixels) * 4u;
  if (rgba_baseline.size() < required_floats || rgba_candidate.size() < required_floats) {
    throw std::invalid_argument("Tonemap comparison input buffers are smaller than width * height * 4.");
  }

  metrics.total_pixels = total_pixels;
  const double sdr_white = (signal == resource_analysis::Signal::RAW) ? 1.0 : 80.0;
  constexpr double CHROMA_THRESHOLD = 0.04;
  constexpr double RADIANS_TO_DEGREES = 180.0 / std::numbers::pi;

  struct DecodedPixel {
    std::array<float, 3> linear_bt709_sdr = {};
    double luminance = 0.0;
  };
  const auto decode_pixel = [signal](const float rgba[4]) -> DecodedPixel {
    if (signal == resource_analysis::Signal::RAW) {
      const double luma = (0.2126 * rgba[0]) + (0.7152 * rgba[1]) + (0.0722 * rgba[2]);
      return {
          .linear_bt709_sdr = {rgba[0], rgba[1], rgba[2]},
          .luminance = luma,
      };
    }
    const auto light = resource_analysis::internal::DecodeDisplayLight(signal, rgba);
    if (signal == resource_analysis::Signal::SCRGB) {
      return {
          .linear_bt709_sdr = {rgba[0], rgba[1], rgba[2]},
          .luminance = light.luminance,
      };
    }
    // PQ decodes to BT.2020 display light; convert to BT.709 normalized to 80 nits = 1.0 for OKLab.
    const double r2020 = light.nits[0] / 80.0;
    const double g2020 = light.nits[1] / 80.0;
    const double b2020 = light.nits[2] / 80.0;
    return {
        .linear_bt709_sdr = {
            static_cast<float>((1.6604910021 * r2020) - (0.5876411388 * g2020) - (0.0728498633 * b2020)),
            static_cast<float>((-0.1245504745 * r2020) + (1.1328998971 * g2020) - (0.0083494226 * b2020)),
            static_cast<float>((-0.0181507634 * r2020) - (0.1005788980 * g2020) + (1.1187296614 * b2020)),
        },
        .luminance = light.luminance,
    };
  };

  std::vector<double> base_lumas;
  std::vector<double> cand_lumas;
  base_lumas.reserve(static_cast<std::size_t>(total_pixels));
  cand_lumas.reserve(static_cast<std::size_t>(total_pixels));

  std::vector<double> sdr_abs_luma_deltas;
  std::vector<double> highlight_hue_shifts_deg;
  std::vector<double> mid_highlight_chroma_ratios;
  std::vector<double> bright_highlight_chroma_ratios;

  double sdr_delta_e_sum = 0.0;
  std::uint64_t sdr_pixel_count = 0u;
  double highlight_hue_shift_sum = 0.0;
  std::uint64_t hdr_pixel_count = 0u;
  std::uint64_t peak_clipped_count = 0u;
  double peak_luminance = -std::numeric_limits<double>::infinity();

  for (std::size_t i = 0u; i < static_cast<std::size_t>(total_pixels); ++i) {
    const std::size_t base_offset = i * 4u;
    const float* base_px = rgba_baseline.data() + base_offset;
    const float* cand_px = rgba_candidate.data() + base_offset;

    const bool base_finite = std::isfinite(base_px[0]) && std::isfinite(base_px[1]) && std::isfinite(base_px[2]);
    const bool cand_finite = std::isfinite(cand_px[0]) && std::isfinite(cand_px[1]) && std::isfinite(cand_px[2]);

    DecodedPixel base_decoded = {};
    if (base_finite) {
      base_decoded = decode_pixel(base_px);
      base_lumas.push_back(base_decoded.luminance);
    }

    if (!cand_finite) {
      ++metrics.nan_inf_count;
      continue;
    }

    if (cand_px[0] < 0.f || cand_px[1] < 0.f || cand_px[2] < 0.f) {
      ++metrics.negative_rgb_count;
    }

    const DecodedPixel cand_decoded = decode_pixel(cand_px);
    cand_lumas.push_back(cand_decoded.luminance);
    peak_luminance = std::max(peak_luminance, cand_decoded.luminance);
    if (cand_decoded.luminance > sdr_white) {
      ++hdr_pixel_count;
    }
    if (peak_nits_target > 0.0 && cand_decoded.luminance >= (0.99 * peak_nits_target)) {
      ++peak_clipped_count;
    }

    if (!base_finite) {
      continue;
    }

    const auto base_lab = LinearBt709ToOklab(
        base_decoded.linear_bt709_sdr[0],
        base_decoded.linear_bt709_sdr[1],
        base_decoded.linear_bt709_sdr[2]);
    const auto cand_lab = LinearBt709ToOklab(
        cand_decoded.linear_bt709_sdr[0],
        cand_decoded.linear_bt709_sdr[1],
        cand_decoded.linear_bt709_sdr[2]);

    if (base_decoded.luminance <= sdr_white) {
      sdr_abs_luma_deltas.push_back(std::abs(cand_decoded.luminance - base_decoded.luminance));
      const double d_l = static_cast<double>(cand_lab[0]) - static_cast<double>(base_lab[0]);
      const double d_a = static_cast<double>(cand_lab[1]) - static_cast<double>(base_lab[1]);
      const double d_b = static_cast<double>(cand_lab[2]) - static_cast<double>(base_lab[2]);
      sdr_delta_e_sum += std::sqrt((d_l * d_l) + (d_a * d_a) + (d_b * d_b)) * 100.0;
      ++sdr_pixel_count;
    }

    const double base_chroma = std::hypot(static_cast<double>(base_lab[1]), static_cast<double>(base_lab[2]));
    const double cand_chroma = std::hypot(static_cast<double>(cand_lab[1]), static_cast<double>(cand_lab[2]));

    if (cand_decoded.luminance > sdr_white && base_chroma > CHROMA_THRESHOLD && cand_chroma > CHROMA_THRESHOLD) {
      const double h_base = std::atan2(static_cast<double>(base_lab[2]), static_cast<double>(base_lab[1]));
      const double h_cand = std::atan2(static_cast<double>(cand_lab[2]), static_cast<double>(cand_lab[1]));
      double diff_rad = std::abs(h_cand - h_base);
      if (diff_rad > std::numbers::pi) {
        diff_rad = (2.0 * std::numbers::pi) - diff_rad;
      }
      const double diff_deg = diff_rad * RADIANS_TO_DEGREES;
      highlight_hue_shifts_deg.push_back(diff_deg);
      highlight_hue_shift_sum += diff_deg;
    }

    if (base_chroma > CHROMA_THRESHOLD) {
      const double mid_low = 1.25 * sdr_white;
      const double mid_high = 5.0 * sdr_white;
      if (cand_decoded.luminance >= mid_low && cand_decoded.luminance <= mid_high) {
        mid_highlight_chroma_ratios.push_back(cand_chroma / base_chroma);
      } else if (cand_decoded.luminance > mid_high) {
        bright_highlight_chroma_ratios.push_back(cand_chroma / base_chroma);
      }
    }
  }

  const auto compute_percentile = [](std::vector<double>* values, double fraction) -> double {
    if (values->empty()) return 0.0;
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(values->size() - 1u));
    auto nth = values->begin() + static_cast<std::ptrdiff_t>(index);
    std::nth_element(values->begin(), nth, values->end());
    return *nth;
  };
  const auto compute_median = [](std::vector<double>* values, double fallback) -> double {
    if (values->empty()) return fallback;
    const std::size_t mid = values->size() / 2u;
    std::nth_element(values->begin(), values->begin() + static_cast<std::ptrdiff_t>(mid), values->end());
    const double upper = (*values)[mid];
    if ((values->size() % 2u) != 0u) {
      return upper;
    }
    const auto lower_max = std::max_element(values->begin(), values->begin() + static_cast<std::ptrdiff_t>(mid));
    return 0.5 * (*lower_max + upper);
  };

  metrics.sdr_median_abs_luma_delta = compute_median(&sdr_abs_luma_deltas, 0.0);
  metrics.sdr_mean_oklab_delta_e = (sdr_pixel_count == 0u) ? 0.0 : (sdr_delta_e_sum / static_cast<double>(sdr_pixel_count));

  if (!cand_lumas.empty() && !base_lumas.empty()) {
    const double cand_p1 = compute_percentile(&cand_lumas, 0.01);
    const double base_p1 = compute_percentile(&base_lumas, 0.01);
    metrics.shadow_p1_luma_delta = cand_p1 - base_p1;
  }

  if (!highlight_hue_shifts_deg.empty()) {
    metrics.highlight_mean_hue_shift_deg = highlight_hue_shift_sum / static_cast<double>(highlight_hue_shifts_deg.size());
    metrics.highlight_p95_hue_shift_deg = compute_percentile(&highlight_hue_shifts_deg, 0.95);
  }

  metrics.mid_highlight_chroma_ratio = compute_median(&mid_highlight_chroma_ratios, 1.0);
  metrics.bright_highlight_chroma_ratio = compute_median(&bright_highlight_chroma_ratios, 1.0);

  if (!cand_lumas.empty()) {
    metrics.p99_luminance = compute_percentile(&cand_lumas, 0.99);
    metrics.p99_9_luminance = compute_percentile(&cand_lumas, 0.999);
    metrics.peak_luminance = peak_luminance;
  }

  metrics.hdr_pixel_percent = 100.0 * static_cast<double>(hdr_pixel_count) / static_cast<double>(total_pixels);
  metrics.peak_clipped_percent = (peak_nits_target > 0.0)
                                     ? (100.0 * static_cast<double>(peak_clipped_count) / static_cast<double>(total_pixels))
                                     : 0.0;

  if (metrics.nan_inf_count > 0u) {
    metrics.notes.push_back(std::format("Warning: {} NaN/Inf pixel(s) detected.", metrics.nan_inf_count));
  }
  if (metrics.negative_rgb_count > 0u) {
    metrics.notes.push_back(std::format("Contains {} negative-RGB pixel(s).", metrics.negative_rgb_count));
  }
  if (peak_nits_target > 0.0 && metrics.peak_clipped_percent >= 5.0) {
    metrics.notes.push_back(std::format(
        "{:.2f}% of pixels are >= 99% of target peak ({:.0f} nits).",
        metrics.peak_clipped_percent,
        peak_nits_target));
  }
  if (sdr_pixel_count > 0u) {
    if (metrics.sdr_mean_oklab_delta_e >= 2.0) {
      metrics.notes.push_back(std::format("Noticeable SDR drift (mean OKLab dE*100 = {:.2f}).", metrics.sdr_mean_oklab_delta_e));
    } else if (metrics.sdr_mean_oklab_delta_e <= 0.5) {
      metrics.notes.push_back("High SDR fidelity.");
    }
  }
  if (!highlight_hue_shifts_deg.empty()) {
    if (metrics.highlight_p95_hue_shift_deg >= 15.0 || metrics.highlight_mean_hue_shift_deg >= 8.0) {
      metrics.notes.push_back(std::format(
          "High highlight hue twist (mean {:.1f} deg, P95 {:.1f} deg).",
          metrics.highlight_mean_hue_shift_deg,
          metrics.highlight_p95_hue_shift_deg));
    } else if (metrics.highlight_p95_hue_shift_deg < 5.0) {
      metrics.notes.push_back(std::format(
          "Low highlight hue twist (mean {:.1f} deg, P95 {:.1f} deg).",
          metrics.highlight_mean_hue_shift_deg,
          metrics.highlight_p95_hue_shift_deg));
    }
  }
  if (!bright_highlight_chroma_ratios.empty()) {
    if (metrics.bright_highlight_chroma_ratio < 0.5) {
      metrics.notes.push_back(std::format("Strong bright-highlight desaturation ({:.2f}x).", metrics.bright_highlight_chroma_ratio));
    } else if (metrics.bright_highlight_chroma_ratio > 1.35) {
      metrics.notes.push_back(std::format("Bright-highlight chroma boost ({:.2f}x).", metrics.bright_highlight_chroma_ratio));
    }
  }

  return metrics;
}

struct CapturedFrame {
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::string format;
  std::string resolved_handle;
  bool used_clone = false;
  std::vector<float> rgba;
};

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<CapturedFrame(
      std::uint32_t device_index,
      std::uint64_t resource_view_handle,
      bool prefer_clone,
      std::string_view measure_point,
      const std::optional<reshade::api::subresource_box>& region,
      std::uint32_t settle_frames)>
      capture_float4;
};

namespace internal {

struct CandidateSpec {
  std::string label;
  std::optional<float> value = std::nullopt;
  std::optional<int> preset_index = std::nullopt;
  std::vector<std::pair<std::string, float>> settings;
};

class ModSettingsGuard {
 public:
  ModSettingsGuard() = default;

  ModSettingsGuard(const ModSettingsGuard&) = delete;
  ModSettingsGuard& operator=(const ModSettingsGuard&) = delete;
  ModSettingsGuard(ModSettingsGuard&&) = delete;
  ModSettingsGuard& operator=(ModSettingsGuard&&) = delete;

  ~ModSettingsGuard() noexcept {
    try {
      Restore();
    } catch (...) {
      // Destructor must never throw across stack unwinding.
    }
  }

  void Initialize(
      const std::optional<std::string>& mod_filter,
      const std::optional<std::string>& setting_key,
      const std::vector<CandidateSpec>& candidates) {
    auto* registry = mod_settings::internal::GetSharedRegistry();
    if (registry == nullptr) {
      throw std::runtime_error("Cross-addon settings registry is unavailable.");
    }

    const std::shared_lock lock(registry->mutex);
    const std::size_t mod_index = mod_settings::internal::FindTargetModIndex(registry->mods, mod_filter);
    const auto& mod = registry->mods[mod_index];
    mod_token_ = mod.token;
    mod_name_ = std::string(mod.name);
    original_snapshot_ = mod_settings::internal::CollectModSnapshot(mod);
    initialized_ = true;

    const auto validate_numeric_key = [this](std::string_view key) {
      const auto* found = mod_settings::internal::FindSettingByKey(original_snapshot_, key);
      if (found == nullptr) {
        throw std::runtime_error(std::format("Setting '{}' was not found in mod '{}'.", key, mod_name_));
      }
      const auto type = static_cast<renodx::utils::settings::SettingValueType>(found->value_type);
      if (type != renodx::utils::settings::SettingValueType::FLOAT
          && type != renodx::utils::settings::SettingValueType::INTEGER
          && type != renodx::utils::settings::SettingValueType::BOOLEAN) {
        throw std::runtime_error(std::format("Setting '{}' in mod '{}' does not hold a numeric value.", key, mod_name_));
      }
    };

    if (setting_key.has_value() && !setting_key->empty()) {
      validate_numeric_key(*setting_key);
    }

    for (const auto& candidate : candidates) {
      if (candidate.preset_index.has_value()) {
        if (!original_snapshot_.info.use_presets || mod.set_preset == nullptr) {
          throw std::runtime_error(std::format("Mod '{}' does not support preset switching.", mod_name_));
        }
        if (*candidate.preset_index < 0
            || static_cast<std::size_t>(*candidate.preset_index) >= original_snapshot_.info.preset_names.size()) {
          throw std::runtime_error(std::format(
              "Candidate '{}' presetIndex {} is out of range (0..{}).",
              candidate.label,
              *candidate.preset_index,
              original_snapshot_.info.preset_names.empty() ? 0u : (original_snapshot_.info.preset_names.size() - 1u)));
        }
      }
      for (const auto& [key, unused_value] : candidate.settings) {
        (void)unused_value;
        validate_numeric_key(key);
      }
    }
  }

  void ApplyCandidate(
      const std::optional<std::string>& setting_key,
      const CandidateSpec& candidate) {
    if (!initialized_) return;

    auto* registry = mod_settings::internal::GetSharedRegistry();
    if (registry == nullptr) {
      throw std::runtime_error("Cross-addon settings registry is unavailable.");
    }

    const std::shared_lock lock(registry->mutex);
    const auto* mod = FindRegisteredMod(registry);
    if (mod == nullptr) {
      throw std::runtime_error(std::format("Registered mod '{}' is no longer available.", mod_name_));
    }

    // Reset any state left over from a previous candidate before applying this candidate.
    RestoreUnderLock(*mod);

    std::array<char, 512> error_buffer = {};
    if (candidate.preset_index.has_value()) {
      if (mod->set_preset == nullptr) {
        throw std::runtime_error(std::format("Mod '{}' does not support preset switching.", mod_name_));
      }
      if (!mod->set_preset(mod->ctx, *candidate.preset_index, error_buffer.data(), error_buffer.size())) {
        throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to switch preset.");
      }
      preset_modified_ = true;
    }

    const auto set_numeric = [&](const std::string& key, float value) {
      if (mod->set_numeric == nullptr) {
        throw std::runtime_error(std::format("Mod '{}' does not support numeric setting updates.", mod_name_));
      }
      if (!mod->set_numeric(mod->ctx, key.c_str(), value, false, error_buffer.data(), error_buffer.size())) {
        throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : std::format("Failed to update setting '{}'.", key));
      }
      modified_keys_.insert(key);
    };

    if (candidate.value.has_value()) {
      if (!setting_key.has_value() || setting_key->empty()) {
        throw std::runtime_error("settingKey is required when a candidate specifies 'value'.");
      }
      set_numeric(*setting_key, *candidate.value);
    }

    for (const auto& [key, value] : candidate.settings) {
      set_numeric(key, value);
    }
  }

  void Restore() {
    if (!initialized_) return;
    if (!preset_modified_ && modified_keys_.empty()) return;

    auto* registry = mod_settings::internal::GetSharedRegistry();
    if (registry == nullptr) return;

    const std::shared_lock lock(registry->mutex);
    const auto* mod = FindRegisteredMod(registry);
    if (mod == nullptr) return;

    RestoreUnderLock(*mod);
  }

 private:
  [[nodiscard]] const renodx::utils::settings::internal::RegisteredMod* FindRegisteredMod(
      const renodx::utils::settings::internal::SharedRegistry* registry) const {
    for (const auto& mod : registry->mods) {
      if (mod.token == mod_token_) {
        return &mod;
      }
    }
    return nullptr;
  }

  void RestoreUnderLock(const renodx::utils::settings::internal::RegisteredMod& mod) {
    if (!preset_modified_ && modified_keys_.empty()) return;

    std::array<char, 512> error_buffer = {};
    std::optional<mod_settings::internal::ModSnapshot> after_preset_snapshot = std::nullopt;
    if (preset_modified_ && mod.set_preset != nullptr && original_snapshot_.info.use_presets) {
      (void)mod.set_preset(mod.ctx, original_snapshot_.info.preset_index, error_buffer.data(), error_buffer.size());
      if (mod.list_settings != nullptr) {
        after_preset_snapshot = mod_settings::internal::CollectModSnapshot(mod);
      }
    }

    if (mod.set_numeric != nullptr) {
      if (preset_modified_) {
        // Restore any numeric settings that differ from the original snapshot (preserves unsaved pre-sweep tweaks).
        for (const auto& original_setting : original_snapshot_.settings) {
          const auto type = static_cast<renodx::utils::settings::SettingValueType>(original_setting.value_type);
          if (type != renodx::utils::settings::SettingValueType::FLOAT
              && type != renodx::utils::settings::SettingValueType::INTEGER
              && type != renodx::utils::settings::SettingValueType::BOOLEAN) {
            continue;
          }
          const bool was_modified = modified_keys_.contains(original_setting.key);
          bool differs_after_preset = was_modified;
          if (after_preset_snapshot.has_value()) {
            const auto* current_setting = mod_settings::internal::FindSettingByKey(*after_preset_snapshot, original_setting.key);
            differs_after_preset = (current_setting != nullptr && current_setting->value != original_setting.value);
          }
          if (differs_after_preset) {
            (void)mod.set_numeric(mod.ctx, original_setting.key.c_str(), original_setting.value, false, error_buffer.data(), error_buffer.size());
          }
        }
      } else {
        for (const auto& key : modified_keys_) {
          const auto* original_setting = mod_settings::internal::FindSettingByKey(original_snapshot_, key);
          if (original_setting != nullptr) {
            (void)mod.set_numeric(mod.ctx, key.c_str(), original_setting->value, false, error_buffer.data(), error_buffer.size());
          }
        }
      }
    }

    preset_modified_ = false;
    modified_keys_.clear();
  }

  bool initialized_ = false;
  std::uint64_t mod_token_ = 0u;
  std::string mod_name_;
  mod_settings::internal::ModSnapshot original_snapshot_ = {};
  bool preset_modified_ = false;
  std::unordered_set<std::string> modified_keys_;
};

}  // namespace internal

[[nodiscard]] inline ToolResult HandleCompareTonemappersTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.capture_float4) {
    throw std::runtime_error("TonemapCompareToolContext is not initialized.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto resource_view_handle = resource_handle::GetRequired(arguments, "resourceViewHandle");
  const auto mod_filter = mcp_arguments::GetOptional<std::string>(arguments, "mod");
  const auto setting_key = mcp_arguments::GetOptional<std::string>(arguments, "settingKey");
  if (setting_key.has_value() && setting_key->empty()) {
    throw std::runtime_error("settingKey must not be empty.");
  }

  const auto* candidates_json = mcp_arguments::FindValue(arguments, "candidates");
  if (candidates_json == nullptr || !candidates_json->is_array()) {
    throw std::runtime_error("candidates must be an array of 2 to 8 candidate objects.");
  }
  if (candidates_json->size() < 2u || candidates_json->size() > 8u) {
    throw std::runtime_error("candidates must contain between 2 and 8 entries.");
  }

  std::vector<internal::CandidateSpec> candidate_specs;
  candidate_specs.reserve(candidates_json->size());
  bool modifies_mod_settings = mod_filter.has_value() || setting_key.has_value();

  for (std::size_t index = 0u; index < candidates_json->size(); ++index) {
    const auto& entry = (*candidates_json)[index];
    if (!entry.is_object()) {
      throw std::runtime_error(std::format("candidates[{}] must be an object.", index));
    }

    internal::CandidateSpec spec = {};
    if (const auto label_opt = mcp_arguments::GetOptional<std::string>(entry, "label");
        label_opt.has_value() && !label_opt->empty()) {
      spec.label = *label_opt;
    }

    if (const auto* value_arg = mcp_arguments::FindValue(entry, "value");
        value_arg != nullptr && !value_arg->is_null()) {
      if (!value_arg->is_number()) {
        throw std::runtime_error(std::format("candidates[{}].value must be a number.", index));
      }
      const double parsed = value_arg->get<double>();
      if (!std::isfinite(parsed)) {
        throw std::runtime_error(std::format("candidates[{}].value must be finite.", index));
      }
      if (!setting_key.has_value()) {
        throw std::runtime_error(std::format("candidates[{}] specifies 'value' without 'settingKey'.", index));
      }
      spec.value = static_cast<float>(parsed);
      modifies_mod_settings = true;
    }

    if (const auto preset_opt = mcp_arguments::GetOptional<int>(entry, "presetIndex"); preset_opt.has_value()) {
      if (*preset_opt < 0) {
        throw std::runtime_error(std::format("candidates[{}].presetIndex must be >= 0.", index));
      }
      spec.preset_index = *preset_opt;
      modifies_mod_settings = true;
    }

    if (const auto* settings_arg = mcp_arguments::FindValue(entry, "settings");
        settings_arg != nullptr && !settings_arg->is_null()) {
      if (!settings_arg->is_object()) {
        throw std::runtime_error(std::format("candidates[{}].settings must be an object of key -> number.", index));
      }
      for (const auto& [key, val] : settings_arg->items()) {
        if (key.empty()) {
          throw std::runtime_error(std::format("candidates[{}].settings contains an empty key.", index));
        }
        if (!val.is_number()) {
          throw std::runtime_error(std::format("candidates[{}].settings['{}'] must be a number.", index, key));
        }
        const double parsed = val.get<double>();
        if (!std::isfinite(parsed)) {
          throw std::runtime_error(std::format("candidates[{}].settings['{}'] must be finite.", index, key));
        }
        spec.settings.emplace_back(key, static_cast<float>(parsed));
        modifies_mod_settings = true;
      }
    }

    if (spec.label.empty()) {
      if (spec.preset_index.has_value()) {
        spec.label = std::format("preset_{}", *spec.preset_index);
      } else if (spec.value.has_value() && setting_key.has_value()) {
        spec.label = std::format("{}={:g}", *setting_key, *spec.value);
      } else {
        spec.label = std::format("candidate_{}", index);
      }
    }

    candidate_specs.push_back(std::move(spec));
  }

  const auto baseline_index_signed = mcp_arguments::GetOptional<std::int64_t>(arguments, "baselineIndex").value_or(0);
  if (baseline_index_signed < 0 || static_cast<std::size_t>(baseline_index_signed) >= candidate_specs.size()) {
    throw std::runtime_error(std::format(
        "baselineIndex must be between 0 and {}.",
        candidate_specs.size() - 1u));
  }
  const auto baseline_index = static_cast<std::size_t>(baseline_index_signed);

  const auto signal = resource_analysis::internal::ParseSignal(
      mcp_arguments::GetOptional<std::string>(arguments, "signal").value_or("scrgb"));

  double peak_nits_target = (signal == resource_analysis::Signal::RAW) ? 0.0 : 1000.0;
  if (const auto* peak_val = mcp_arguments::FindValue(arguments, "peakNitsTarget");
      peak_val != nullptr && !peak_val->is_null()) {
    if (!peak_val->is_number()) {
      throw std::runtime_error("peakNitsTarget must be a number.");
    }
    peak_nits_target = peak_val->get<double>();
    if (!std::isfinite(peak_nits_target) || peak_nits_target < 0.0) {
      throw std::runtime_error("peakNitsTarget must be a non-negative finite number.");
    }
  }

  std::optional<reshade::api::subresource_box> region = std::nullopt;
  if (const auto* region_arg = mcp_arguments::FindValue(arguments, "region");
      region_arg != nullptr && !region_arg->is_null()) {
    if (arguments.contains("regionX") || arguments.contains("regionY")
        || arguments.contains("regionWidth") || arguments.contains("regionHeight")) {
      throw std::runtime_error("Pass either region or regionX/regionY/regionWidth/regionHeight, not both.");
    }
    if (!region_arg->is_object()) {
      throw std::runtime_error("region must be an object with x, y, width and height.");
    }
    const auto x = mcp_arguments::GetRequired<std::uint32_t>(*region_arg, "x");
    const auto y = mcp_arguments::GetRequired<std::uint32_t>(*region_arg, "y");
    const auto w = mcp_arguments::GetRequired<std::uint32_t>(*region_arg, "width");
    const auto h = mcp_arguments::GetRequired<std::uint32_t>(*region_arg, "height");
    if (w == 0u || h == 0u) {
      throw std::runtime_error("region width and height must be greater than 0.");
    }
    if (w > (std::numeric_limits<std::uint32_t>::max)() - x
        || h > (std::numeric_limits<std::uint32_t>::max)() - y) {
      throw std::runtime_error("The region is out of range.");
    }
    region = reshade::api::subresource_box{
        .left = x,
        .top = y,
        .front = 0u,
        .right = x + w,
        .bottom = y + h,
        .back = 1u,
    };
  } else {
    region = resource_analysis::internal::ParseRegion(arguments);
  }

  const bool prefer_clone = mcp_arguments::GetOptional<bool>(arguments, "preferClone").value_or(true);
  const auto measure_point = mcp_arguments::GetOptional<std::string>(arguments, "measurePoint").value_or("present");
  if (measure_point != "present" && measure_point != "frame_end") {
    throw std::runtime_error("measurePoint must be 'present' or 'frame_end'.");
  }
  const auto settle_frames = mcp_arguments::ValidateRange<std::uint32_t>(
      "settleFrames",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "settleFrames").value_or(2u),
      1u,
      10u);

  std::optional<std::filesystem::path> output_dir = std::nullopt;
  if (const auto output_dir_value = mcp_arguments::GetOptional<std::string>(arguments, "outputDir").value_or("");
      !output_dir_value.empty()) {
    auto requested_dir = renodx::utils::path::FromUtf8(output_dir_value);
    if (!requested_dir.is_absolute()) {
      throw std::runtime_error("outputDir must be an absolute path.");
    }
    output_dir = requested_dir.lexically_normal();
    std::error_code filesystem_error;
    std::filesystem::create_directories(*output_dir, filesystem_error);
    if (filesystem_error) {
      throw std::runtime_error(std::format(
          "Failed to create outputDir '{}': {}",
          renodx::utils::path::ToUtf8(*output_dir),
          filesystem_error.message()));
    }
  }

  internal::ModSettingsGuard mod_guard;
  if (modifies_mod_settings) {
    mod_guard.Initialize(mod_filter, setting_key, candidate_specs);
  }

  // Capture frames; buffer pre-baseline candidates only until baseline is captured so peak memory stays bounded.
  std::vector<CapturedFrame> pre_baseline_frames;
  CapturedFrame baseline_frame = {};
  std::vector<CandidateMetrics> candidate_metrics(candidate_specs.size());
  std::vector<resource_analysis::SpatialDiffMetrics> candidate_diffs(candidate_specs.size());
  std::vector<std::optional<std::string>> heatmap_paths(candidate_specs.size());
  std::vector<std::optional<std::string>> diff_paths(candidate_specs.size());
  std::vector<std::string> candidate_formats(candidate_specs.size());
  std::vector<std::string> candidate_handles(candidate_specs.size());
  std::vector<bool> candidate_used_clones(candidate_specs.size(), false);

  constexpr double DIFF_THRESHOLD = 1e-3;

  const auto evaluate_and_write_candidate = [&](std::size_t index, const CapturedFrame& frame) {
    if (frame.width == 0u || frame.height == 0u) {
      throw std::runtime_error(std::format("Candidate {} ('{}') captured an empty frame.", index, candidate_specs[index].label));
    }
    if (frame.width != baseline_frame.width || frame.height != baseline_frame.height) {
      throw std::runtime_error(std::format(
          "Candidate {} ('{}') dimensions ({}x{}) do not match baseline ({}x{}).",
          index,
          candidate_specs[index].label,
          frame.width,
          frame.height,
          baseline_frame.width,
          baseline_frame.height));
    }

    candidate_formats[index] = frame.format;
    candidate_handles[index] = frame.resolved_handle;
    candidate_used_clones[index] = frame.used_clone;

    candidate_metrics[index] = EvaluateTonemapCandidate(
        candidate_specs[index].label,
        frame.width,
        frame.height,
        baseline_frame.rgba,
        frame.rgba,
        signal,
        peak_nits_target);

    std::vector<std::uint8_t> diff_png;
    candidate_diffs[index] = resource_analysis::ComputeSpatialDiff(
        frame.width,
        frame.height,
        baseline_frame.rgba,
        frame.rgba,
        signal,
        DIFF_THRESHOLD,
        output_dir.has_value() ? &diff_png : nullptr);

    if (output_dir.has_value()) {
      const auto sanitized = resource_analysis::internal::SanitizeFileStem(candidate_specs[index].label);
      const auto stem = std::format("{}_{}", index, sanitized);
      const auto heatmap_path = (*output_dir / std::format("{}_heatmap.png", stem)).lexically_normal();
      const auto diff_path = (*output_dir / std::format("{}_diff.png", stem)).lexically_normal();

      const auto total_pixels = static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height);
      std::vector<std::uint8_t> heatmap_png(total_pixels * 4u);
      const bool is_nits = (signal != resource_analysis::Signal::RAW);
      for (std::size_t p = 0u; p < total_pixels; ++p) {
        const std::size_t offset = p * 4u;
        const float* rgba = frame.rgba.data() + offset;
        float heatmap_value = 0.f;
        if (is_nits && std::isfinite(rgba[0]) && std::isfinite(rgba[1]) && std::isfinite(rgba[2])) {
          heatmap_value = static_cast<float>(resource_analysis::internal::DecodeDisplayLight(signal, rgba).luminance);
        }
        const auto encoded = resource_analysis::EncodeHeatmapPixel(rgba[0], rgba[1], rgba[2], heatmap_value, is_nits);
        std::ranges::copy(encoded, heatmap_png.data() + offset);
      }

      if (!resource_analysis::internal::WritePngPreview(heatmap_path, frame.width, frame.height, heatmap_png)) {
        throw std::runtime_error(std::format(
            "Failed to write heatmap PNG to '{}'.",
            renodx::utils::path::ToUtf8(heatmap_path)));
      }
      if (!resource_analysis::internal::WritePngPreview(diff_path, frame.width, frame.height, diff_png)) {
        throw std::runtime_error(std::format(
            "Failed to write diff PNG to '{}'.",
            renodx::utils::path::ToUtf8(diff_path)));
      }
      heatmap_paths[index] = renodx::utils::path::ToUtf8(heatmap_path);
      diff_paths[index] = renodx::utils::path::ToUtf8(diff_path);
    }
  };

  for (std::size_t index = 0u; index < candidate_specs.size(); ++index) {
    if (modifies_mod_settings) {
      mod_guard.ApplyCandidate(setting_key, candidate_specs[index]);
    }
    CapturedFrame captured = context.capture_float4(
        device_index,
        resource_view_handle,
        prefer_clone,
        measure_point,
        region,
        settle_frames);

    if (index < baseline_index) {
      pre_baseline_frames.push_back(std::move(captured));
    } else if (index == baseline_index) {
      baseline_frame = std::move(captured);
      for (std::size_t pre = 0u; pre < pre_baseline_frames.size(); ++pre) {
        evaluate_and_write_candidate(pre, pre_baseline_frames[pre]);
        std::vector<float>().swap(pre_baseline_frames[pre].rgba);
      }
      pre_baseline_frames.clear();
      evaluate_and_write_candidate(baseline_index, baseline_frame);
    } else {
      evaluate_and_write_candidate(index, captured);
    }
  }

  // Explicitly restore mod state before constructing output JSON.
  mod_guard.Restore();
  std::vector<float>().swap(baseline_frame.rgba);

  std::size_t best_sdr_index = (baseline_index == 0u ? 1u : 0u);
  std::size_t lowest_hue_index = best_sdr_index;
  for (std::size_t i = 0u; i < candidate_metrics.size(); ++i) {
    if (i == baseline_index) continue;
    const auto& cur = candidate_metrics[i];
    const auto& best_sdr = candidate_metrics[best_sdr_index];
    const bool cur_clean = (cur.nan_inf_count == 0u);
    const bool best_sdr_clean = (best_sdr.nan_inf_count == 0u);
    if ((cur_clean && !best_sdr_clean)
        || (cur_clean == best_sdr_clean
            && (cur.sdr_mean_oklab_delta_e < best_sdr.sdr_mean_oklab_delta_e
                || (cur.sdr_mean_oklab_delta_e == best_sdr.sdr_mean_oklab_delta_e
                    && cur.sdr_median_abs_luma_delta < best_sdr.sdr_median_abs_luma_delta)))) {
      best_sdr_index = i;
    }

    const auto& lowest_hue = candidate_metrics[lowest_hue_index];
    const bool lowest_hue_clean = (lowest_hue.nan_inf_count == 0u);
    if ((cur_clean && !lowest_hue_clean)
        || (cur_clean == lowest_hue_clean
            && (cur.highlight_p95_hue_shift_deg < lowest_hue.highlight_p95_hue_shift_deg
                || (cur.highlight_p95_hue_shift_deg == lowest_hue.highlight_p95_hue_shift_deg
                    && cur.highlight_mean_hue_shift_deg < lowest_hue.highlight_mean_hue_shift_deg)))) {
      lowest_hue_index = i;
    }
  }

  json candidates_array = json::array();
  for (std::size_t i = 0u; i < candidate_metrics.size(); ++i) {
    const auto& m = candidate_metrics[i];
    const auto& d = candidate_diffs[i];
    json item = {
        {"index", i},
        {"label", m.label},
        {"isBaseline", i == baseline_index},
        {"format", candidate_formats[i]},
        {"resourceViewHandle", candidate_handles[i]},
        {"usedClone", candidate_used_clones[i]},
        {"totalPixels", m.total_pixels},
        {"sdrMedianAbsLumaDelta", m.sdr_median_abs_luma_delta},
        {"sdrMeanOklabDeltaE", m.sdr_mean_oklab_delta_e},
        {"shadowP1LumaDelta", m.shadow_p1_luma_delta},
        {"highlightMeanHueShiftDeg", m.highlight_mean_hue_shift_deg},
        {"highlightP95HueShiftDeg", m.highlight_p95_hue_shift_deg},
        {"midHighlightChromaRatio", m.mid_highlight_chroma_ratio},
        {"brightHighlightChromaRatio", m.bright_highlight_chroma_ratio},
        {"p99Luminance", m.p99_luminance},
        {"p99_9Luminance", m.p99_9_luminance},
        {"peakLuminance", m.peak_luminance},
        {"hdrPixelPercent", m.hdr_pixel_percent},
        {"peakClippedPercent", m.peak_clipped_percent},
        {"nanInfCount", m.nan_inf_count},
        {"negativeRgbCount", m.negative_rgb_count},
        {"notes", m.notes},
        {"diffVsBaseline",
         {
             {"changedPixels", d.changed_pixels},
             {"changedPixelPercent", d.changed_pixel_percent},
             {"maxAbsDelta", d.max_abs_delta},
             {"meanAbsDelta", d.mean_abs_delta},
             {"maxLuminanceDelta", d.max_luminance_delta},
             {"nanInfDelta", d.nan_inf_delta},
             {"negativeDelta", d.negative_delta},
             {"headroomPixelsDelta", d.headroom_pixels_delta},
         }},
    };
    if (heatmap_paths[i].has_value()) {
      item["heatmapPath"] = *heatmap_paths[i];
    }
    if (diff_paths[i].has_value()) {
      item["diffPath"] = *diff_paths[i];
    }
    candidates_array.push_back(std::move(item));
  }

  const auto summary_text = std::format(
      "Best SDR fidelity vs '{}': '{}' (mean OKLab dE*100 = {:.2f}). Lowest highlight hue twist: '{}' (P95 = {:.1f} deg, mean = {:.1f} deg).",
      candidate_metrics[baseline_index].label,
      candidate_metrics[best_sdr_index].label,
      candidate_metrics[best_sdr_index].sdr_mean_oklab_delta_e,
      candidate_metrics[lowest_hue_index].label,
      candidate_metrics[lowest_hue_index].highlight_p95_hue_shift_deg,
      candidate_metrics[lowest_hue_index].highlight_mean_hue_shift_deg);

  json structured = {
      {"deviceIndex", device_index},
      {"measurePoint", measure_point},
      {"settleFrames", settle_frames},
      {"baselineIndex", baseline_index},
      {"baselineLabel", candidate_metrics[baseline_index].label},
      {"signal", std::string(resource_analysis::internal::GetSignalName(signal))},
      {"peakNitsTarget", peak_nits_target},
      {"width", baseline_frame.width},
      {"height", baseline_frame.height},
      {"candidates", std::move(candidates_array)},
      {"comparisonSummary",
       {
           {"bestSdrFidelityCandidate", candidate_metrics[best_sdr_index].label},
           {"bestSdrFidelityIndex", best_sdr_index},
           {"bestSdrFidelityOklabDeltaE", candidate_metrics[best_sdr_index].sdr_mean_oklab_delta_e},
           {"lowestHighlightHueTwistCandidate", candidate_metrics[lowest_hue_index].label},
           {"lowestHighlightHueTwistIndex", lowest_hue_index},
           {"lowestHighlightP95HueShiftDeg", candidate_metrics[lowest_hue_index].highlight_p95_hue_shift_deg},
           {"summary", summary_text},
       }},
  };
  if (region.has_value()) {
    structured["region"] = {
        {"x", region->left},
        {"y", region->top},
        {"width", region->width()},
        {"height", region->height()},
    };
  }
  if (output_dir.has_value()) {
    structured["outputDir"] = renodx::utils::path::ToUtf8(*output_dir);
  }

  return ToolResult{
      .text = std::format(
          "Compared {} tonemap candidate(s) ({}x{}, signal '{}', baseline '{}') on device #{}. {}",
          candidate_metrics.size(),
          baseline_frame.width,
          baseline_frame.height,
          resource_analysis::internal::GetSignalName(signal),
          candidate_metrics[baseline_index].label,
          device_index,
          summary_text),
      .structured_content = std::move(structured),
  };
}

}  // namespace renodx::addons::devkit::mcp::tonemap_compare
