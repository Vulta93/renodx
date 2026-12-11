/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "resource_analysis.hpp"
#include "resource_handle.hpp"

namespace renodx::addons::devkit::mcp::ui_audit {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr double DEFAULT_EXPECTED_UI_NITS = 203.0;
inline constexpr double DEFAULT_THRESHOLD = 0.01;

struct UiAuditMetrics {
  std::uint64_t total_pixels = 0u;
  std::uint64_t ui_pixel_count = 0u;
  double ui_pixel_percent = 0.0;
  double median_ui_nits = 0.0;
  double p95_ui_nits = 0.0;
  double peak_ui_nits = 0.0;
  double expected_ui_nits = DEFAULT_EXPECTED_UI_NITS;
  double ratio_to_expected = 0.0;
  std::uint64_t nan_inf_count = 0u;
  std::uint64_t negative_rgb_count = 0u;
  double clipped_above_expected_percent = 0.0;
  bool likely_double_gamma = false;
  std::string status = "no_ui_detected";
  std::vector<std::string> notes;
};

[[nodiscard]] inline UiAuditMetrics EvaluateUiSeparation(
    std::uint32_t width,
    std::uint32_t height,
    std::span<const float> rgba_before,
    std::span<const float> rgba_after,
    resource_analysis::Signal signal,
    double expected_ui_nits,
    double threshold) {
  if (!std::isfinite(expected_ui_nits) || expected_ui_nits <= 0.0) {
    throw std::invalid_argument("expectedUiNits must be a finite number greater than 0.");
  }
  if (!std::isfinite(threshold) || threshold < 0.0) {
    throw std::invalid_argument("threshold must be a finite non-negative number.");
  }

  UiAuditMetrics metrics = {
      .expected_ui_nits = expected_ui_nits,
  };
  if (width == 0u || height == 0u) {
    metrics.notes.emplace_back("Empty image dimensions.");
    return metrics;
  }

  const auto total_pixels = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
  if (total_pixels > (std::numeric_limits<std::size_t>::max)() / 4u) {
    throw std::invalid_argument("UI audit dimensions exceed addressable buffer size.");
  }
  const auto required_floats = static_cast<std::size_t>(total_pixels) * 4u;
  if (rgba_before.size() < required_floats || rgba_after.size() < required_floats) {
    throw std::invalid_argument("UI audit input buffers are smaller than width * height * 4.");
  }

  metrics.total_pixels = total_pixels;
  std::vector<double> ui_nits_samples;
  std::uint64_t clipped_above_expected_count = 0u;
  double peak_ui_nits = 0.0;
  bool has_finite_ui_sample = false;

  for (std::size_t i = 0u; i < static_cast<std::size_t>(total_pixels); ++i) {
    const std::size_t offset = i * 4u;
    const float* before = rgba_before.data() + offset;
    const float* after = rgba_after.data() + offset;

    const bool before_finite = std::isfinite(before[0]) && std::isfinite(before[1]) && std::isfinite(before[2]);
    const bool after_finite = std::isfinite(after[0]) && std::isfinite(after[1]) && std::isfinite(after[2]);
    if (!after_finite) {
      if (before_finite) {
        ++metrics.ui_pixel_count;
        ++metrics.nan_inf_count;
      }
      continue;
    }
    if (!before_finite) {
      continue;
    }

    const double delta_r = std::abs(static_cast<double>(after[0]) - static_cast<double>(before[0]));
    const double delta_g = std::abs(static_cast<double>(after[1]) - static_cast<double>(before[1]));
    const double delta_b = std::abs(static_cast<double>(after[2]) - static_cast<double>(before[2]));
    const double max_delta = std::max({delta_r, delta_g, delta_b});
    if (max_delta <= threshold) {
      continue;
    }

    ++metrics.ui_pixel_count;
    if (after[0] < 0.f || after[1] < 0.f || after[2] < 0.f) {
      ++metrics.negative_rgb_count;
    }

    double nits = 0.0;
    if (signal == resource_analysis::Signal::RAW) {
      const double luma = (0.2126 * static_cast<double>(after[0]))
                          + (0.7152 * static_cast<double>(after[1]))
                          + (0.0722 * static_cast<double>(after[2]));
      nits = luma * 80.0;
    } else {
      nits = resource_analysis::internal::DecodeDisplayLight(signal, after).luminance;
    }

    ui_nits_samples.push_back(nits);
    if (!has_finite_ui_sample) {
      peak_ui_nits = nits;
      has_finite_ui_sample = true;
    } else {
      peak_ui_nits = std::max(peak_ui_nits, nits);
    }

    // Allow 5% headroom for 10-bit PQ quantization / rounding around expectedUiNits.
    if (nits > (expected_ui_nits * 1.05)) {
      ++clipped_above_expected_count;
    }
  }

  metrics.ui_pixel_percent = (100.0 * static_cast<double>(metrics.ui_pixel_count))
                             / static_cast<double>(metrics.total_pixels);
  if (metrics.ui_pixel_count == 0u) {
    metrics.status = "no_ui_detected";
    metrics.notes.push_back(std::format(
        "No pixels differed between before and after views beyond threshold ({:.4g}).",
        threshold));
    return metrics;
  }

  const auto compute_percentile = [](std::vector<double>* values, double fraction) -> double {
    if (values->empty()) return 0.0;
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(values->size() - 1u));
    auto nth = values->begin() + static_cast<std::ptrdiff_t>(index);
    std::nth_element(values->begin(), nth, values->end());
    return *nth;
  };

  if (!ui_nits_samples.empty()) {
    metrics.median_ui_nits = compute_percentile(&ui_nits_samples, 0.50);
    metrics.p95_ui_nits = compute_percentile(&ui_nits_samples, 0.95);
    metrics.peak_ui_nits = peak_ui_nits;
    metrics.ratio_to_expected = metrics.p95_ui_nits / expected_ui_nits;
  }
  metrics.clipped_above_expected_percent = (100.0 * static_cast<double>(clipped_above_expected_count))
                                           / static_cast<double>(metrics.ui_pixel_count);

  if (expected_ui_nits > 0.0
      && !ui_nits_samples.empty()
      && (metrics.ratio_to_expected < 0.6 || metrics.ratio_to_expected > 1.8)) {
    metrics.likely_double_gamma = true;
    if (metrics.ratio_to_expected < 0.6) {
      metrics.notes.push_back(std::format(
          "UI P95 luminance ({:.1f} nits) is much dimmer than expected ({:.1f} nits, ratio {:.2f}x): possible double-gamma darkening or unscaled SDR UI.",
          metrics.p95_ui_nits,
          expected_ui_nits,
          metrics.ratio_to_expected));
    } else {
      metrics.notes.push_back(std::format(
          "UI P95 luminance ({:.1f} nits) significantly exceeds expected ({:.1f} nits, ratio {:.2f}x): possible double-gamma / missing inverse-gamma or unscaled HDR UI.",
          metrics.p95_ui_nits,
          expected_ui_nits,
          metrics.ratio_to_expected));
    }
  }

  if (metrics.nan_inf_count > 0u) {
    metrics.notes.push_back(std::format(
        "{} UI pixel(s) contain NaN or Inf values.",
        metrics.nan_inf_count));
  }
  if (metrics.negative_rgb_count > 0u) {
    metrics.notes.push_back(std::format(
        "{} UI pixel(s) contain negative RGB channels.",
        metrics.negative_rgb_count));
  }
  if (metrics.clipped_above_expected_percent > 1.0) {
    metrics.notes.push_back(std::format(
        "{:.2f}% of UI pixels exceed expectedUiNits ({:.1f} nits) by more than 5%.",
        metrics.clipped_above_expected_percent,
        expected_ui_nits));
  }

  if (metrics.likely_double_gamma
      || metrics.nan_inf_count > 0u
      || metrics.negative_rgb_count > 0u
      || metrics.clipped_above_expected_percent > 1.0) {
    metrics.status = "warning";
  } else {
    metrics.status = "ok";
    metrics.notes.push_back(std::format(
        "UI P95 ({:.1f} nits) aligns with expected paper-white ({:.1f} nits, ratio {:.2f}x).",
        metrics.p95_ui_nits,
        expected_ui_nits,
        metrics.ratio_to_expected));
  }

  return metrics;
}

struct UiViews {
  std::uint64_t before_view_handle = 0u;
  std::uint64_t after_view_handle = 0u;
  std::optional<std::size_t> ui_draw_index = std::nullopt;
  std::vector<std::uint32_t> ui_shader_hashes;
};

struct CapturedPair {
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::string before_format;
  std::string after_format;
  std::string before_handle;
  std::string after_handle;
  bool before_used_clone = false;
  bool after_used_clone = false;
  std::vector<float> rgba_before;
  std::vector<float> rgba_after;
};

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<UiViews(std::uint32_t device_index)> resolve_ui_views;
  std::function<CapturedPair(
      std::uint32_t device_index,
      std::uint64_t before_view_handle,
      std::uint64_t after_view_handle,
      bool prefer_clone,
      std::string_view measure_point,
      const std::optional<reshade::api::subresource_box>& region)> capture_pair;
};

[[nodiscard]] inline ToolResult HandleAuditUiTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.capture_pair) {
    throw std::runtime_error("The UI audit tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);

  std::optional<std::uint64_t> before_view_handle = resource_handle::GetOptional(arguments, "beforeViewHandle");
  std::optional<std::uint64_t> after_view_handle = resource_handle::GetOptional(arguments, "afterViewHandle");
  std::optional<std::size_t> ui_draw_index = std::nullopt;
  std::vector<std::uint32_t> ui_shader_hashes;

  if (!before_view_handle.has_value() || !after_view_handle.has_value()) {
    if (!context.resolve_ui_views) {
      throw std::runtime_error(
          "beforeViewHandle and afterViewHandle are required when automatic UI view discovery is unavailable.");
    }
    const auto discovered = context.resolve_ui_views(device_index);
    if (!before_view_handle.has_value()) {
      before_view_handle = discovered.before_view_handle;
    }
    if (!after_view_handle.has_value()) {
      after_view_handle = discovered.after_view_handle;
    }
    ui_draw_index = discovered.ui_draw_index;
    ui_shader_hashes = discovered.ui_shader_hashes;
  }

  if (before_view_handle.value_or(0u) == 0u || after_view_handle.value_or(0u) == 0u) {
    throw std::runtime_error("Could not resolve valid beforeViewHandle and afterViewHandle.");
  }

  const auto signal = resource_analysis::internal::ParseSignal(
      mcp_arguments::GetOptional<std::string>(arguments, "signal").value_or("scrgb"));

  double expected_ui_nits = DEFAULT_EXPECTED_UI_NITS;
  if (const auto* expected_val = mcp_arguments::FindValue(arguments, "expectedUiNits");
      expected_val != nullptr && !expected_val->is_null()) {
    if (!expected_val->is_number()) {
      throw std::runtime_error("expectedUiNits must be a number.");
    }
    expected_ui_nits = expected_val->get<double>();
    if (!std::isfinite(expected_ui_nits) || expected_ui_nits <= 0.0) {
      throw std::runtime_error("expectedUiNits must be a finite number greater than 0.");
    }
  }

  double threshold = DEFAULT_THRESHOLD;
  if (const auto* threshold_val = mcp_arguments::FindValue(arguments, "threshold");
      threshold_val != nullptr && !threshold_val->is_null()) {
    if (!threshold_val->is_number()) {
      throw std::runtime_error("threshold must be a number.");
    }
    threshold = threshold_val->get<double>();
    if (!std::isfinite(threshold) || threshold < 0.0) {
      throw std::runtime_error("threshold must be a finite non-negative number.");
    }
  }

  const bool prefer_clone = mcp_arguments::GetOptional<bool>(arguments, "preferClone").value_or(true);
  const auto measure_point = mcp_arguments::GetOptional<std::string>(arguments, "measurePoint").value_or("present");
  if (measure_point != "present" && measure_point != "frame_end") {
    throw std::runtime_error("measurePoint must be 'present' or 'frame_end'.");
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

  const auto pair = context.capture_pair(
      device_index,
      *before_view_handle,
      *after_view_handle,
      prefer_clone,
      measure_point,
      region);

  if (pair.width == 0u || pair.height == 0u) {
    throw std::runtime_error("Captured UI audit frames are empty.");
  }

  const auto metrics = EvaluateUiSeparation(
      pair.width,
      pair.height,
      pair.rgba_before,
      pair.rgba_after,
      signal,
      expected_ui_nits,
      threshold);

  json ui_shaders_json = json::array();
  for (const auto hash : ui_shader_hashes) {
    ui_shaders_json.push_back(formatting::FormatShaderHash(hash));
  }

  json structured = {
      {"deviceIndex", device_index},
      {"beforeViewHandle", pair.before_handle.empty() ? formatting::FormatHandle(*before_view_handle) : pair.before_handle},
      {"afterViewHandle", pair.after_handle.empty() ? formatting::FormatHandle(*after_view_handle) : pair.after_handle},
      {"beforeFormat", pair.before_format},
      {"afterFormat", pair.after_format},
      {"beforeUsedClone", pair.before_used_clone},
      {"afterUsedClone", pair.after_used_clone},
      {"signal", std::string(resource_analysis::internal::GetSignalName(signal))},
      {"measurePoint", measure_point},
      {"threshold", threshold},
      {"width", pair.width},
      {"height", pair.height},
      {"totalPixels", metrics.total_pixels},
      {"uiPixelCount", metrics.ui_pixel_count},
      {"uiPixelPercent", metrics.ui_pixel_percent},
      {"medianUiNits", metrics.median_ui_nits},
      {"p95UiNits", metrics.p95_ui_nits},
      {"peakUiNits", metrics.peak_ui_nits},
      {"expectedUiNits", metrics.expected_ui_nits},
      {"ratioToExpected", metrics.ratio_to_expected},
      {"nanInfCount", metrics.nan_inf_count},
      {"negativeRgbCount", metrics.negative_rgb_count},
      {"clippedAboveExpectedPercent", metrics.clipped_above_expected_percent},
      {"likelyDoubleGamma", metrics.likely_double_gamma},
      {"status", metrics.status},
      {"notes", metrics.notes},
  };
  if (ui_draw_index.has_value()) {
    structured["discoveredUiDrawIndex"] = *ui_draw_index;
  }
  if (!ui_shaders_json.empty()) {
    structured["discoveredUiShaderHashes"] = std::move(ui_shaders_json);
  }
  if (region.has_value()) {
    structured["region"] = {
        {"x", region->left},
        {"y", region->top},
        {"width", region->width()},
        {"height", region->height()},
    };
  }

  return ToolResult{
      .text = std::format(
          "UI audit on device #{} ({}x{}, signal '{}'): status '{}', {} UI pixel(s) ({:.2f}%), median {:.1f} nits, P95 {:.1f} nits, peak {:.1f} nits (expected {:.1f} nits, ratio {:.2f}x).",
          device_index,
          pair.width,
          pair.height,
          resource_analysis::internal::GetSignalName(signal),
          metrics.status,
          metrics.ui_pixel_count,
          metrics.ui_pixel_percent,
          metrics.median_ui_nits,
          metrics.p95_ui_nits,
          metrics.peak_ui_nits,
          metrics.expected_ui_nits,
          metrics.ratio_to_expected),
      .structured_content = std::move(structured),
  };
}

}  // namespace renodx::addons::devkit::mcp::ui_audit
