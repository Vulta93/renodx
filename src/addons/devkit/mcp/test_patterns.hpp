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
#include <filesystem>
#include <format>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "../../../utils/exr.hpp"
#include "../../../utils/float16.hpp"
#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../../../utils/path.hpp"

namespace renodx::addons::devkit::mcp::test_patterns {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr std::uint32_t MIN_DIMENSION = 64u;
inline constexpr std::uint32_t MAX_DIMENSION = 4096u;
inline constexpr std::uint32_t DEFAULT_DIMENSION = 512u;
inline constexpr double MIN_MAX_LINEAR = 1.0;
inline constexpr double MAX_MAX_LINEAR = 1000.0;
inline constexpr double DEFAULT_MAX_LINEAR = 64.0;

// Generates deterministic pixel-interleaved RGBA16F (IEEE 754 binary16) HDR test patterns.
[[nodiscard]] inline std::vector<std::uint16_t> GeneratePatternRgba16f(
    std::string_view pattern,
    std::uint32_t width,
    std::uint32_t height,
    float max_linear) {
  if (width == 0u || height == 0u) {
    throw std::invalid_argument("Pattern width and height must be greater than 0.");
  }
  if (!std::isfinite(max_linear) || max_linear < 1.0f) {
    throw std::invalid_argument("maxLinear must be a finite number >= 1.0.");
  }

  const auto pixel_count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  if (pixel_count > (std::numeric_limits<std::size_t>::max)() / 4u) {
    throw std::invalid_argument("Pattern dimensions exceed addressable buffer size.");
  }

  enum class PatternKind : std::uint8_t {
    HDR_STRESS,
    GRAY_RAMP,
    HUE_SWEEP,
    SMPTE_HDR,
  };

  PatternKind kind = PatternKind::HDR_STRESS;
  if (pattern == "hdr_stress") {
    kind = PatternKind::HDR_STRESS;
  } else if (pattern == "gray_ramp") {
    kind = PatternKind::GRAY_RAMP;
  } else if (pattern == "hue_sweep") {
    kind = PatternKind::HUE_SWEEP;
  } else if (pattern == "smpte_hdr") {
    kind = PatternKind::SMPTE_HDR;
  } else {
    throw std::invalid_argument(std::format(
        "Unknown pattern '{}'. Expected 'hdr_stress', 'gray_ramp', 'hue_sweep' or 'smpte_hdr'.",
        pattern));
  }

  std::vector<std::uint16_t> rgba16f(pixel_count * 4u);
  const std::uint16_t one_half = renodx::utils::float16::Encode(1.0f);

  const std::uint32_t top_end = std::max<std::uint32_t>(1u, (height * 35u) / 100u);
  const std::uint32_t mid_end = std::max<std::uint32_t>(top_end + 1u, (height * 85u) / 100u);
  const std::array<float, 5> stress_exposures = {0.18f, 1.0f, 4.0f, 16.0f, max_linear};
  const std::array<float, 5> reference_patches = {0.0f, 0.005f, 0.18f, 1.0f, max_linear};
  const std::array<std::array<float, 3>, 6> rgbcmy_colors = {{
      {1.0f, 0.0f, 0.0f},
      {0.0f, 1.0f, 0.0f},
      {0.0f, 0.0f, 1.0f},
      {0.0f, 1.0f, 1.0f},
      {1.0f, 0.0f, 1.0f},
      {1.0f, 1.0f, 0.0f},
  }};
  const std::array<std::array<float, 3>, 7> smpte_bars = {{
      {1.0f, 1.0f, 1.0f},
      {1.0f, 1.0f, 0.0f},
      {0.0f, 1.0f, 1.0f},
      {0.0f, 1.0f, 0.0f},
      {1.0f, 0.0f, 1.0f},
      {1.0f, 0.0f, 0.0f},
      {0.0f, 0.0f, 1.0f},
  }};

  const auto hsv_to_rgb = [](double hue_deg) -> std::array<float, 3> {
    const double h = std::fmod(hue_deg, 360.0) / 60.0;
    const int sector = static_cast<int>(std::floor(h));
    const double f = h - static_cast<double>(sector);
    const auto q = static_cast<float>(1.0 - f);
    const auto t = static_cast<float>(f);
    switch (sector % 6) {
      case 0:  return {1.0f, t, 0.0f};
      case 1:  return {q, 1.0f, 0.0f};
      case 2:  return {0.0f, 1.0f, t};
      case 3:  return {0.0f, q, 1.0f};
      case 4:  return {t, 0.0f, 1.0f};
      default: return {1.0f, 0.0f, q};
    }
  };

  for (std::uint32_t y = 0u; y < height; ++y) {
    const double v = (height > 1u) ? (static_cast<double>(y) / static_cast<double>(height - 1u)) : 0.0;
    for (std::uint32_t x = 0u; x < width; ++x) {
      const double u = (width > 1u) ? (static_cast<double>(x) / static_cast<double>(width - 1u)) : 0.0;
      std::array<float, 3> rgb = {0.0f, 0.0f, 0.0f};

      switch (kind) {
        case PatternKind::HDR_STRESS:
          if (y < top_end) {
            constexpr double MIN_LUMA = 0.001;
            const auto val = static_cast<float>(MIN_LUMA * std::pow(static_cast<double>(max_linear) / MIN_LUMA, u));
            rgb = {val, val, val};
          } else if (y < mid_end) {
            const std::uint32_t mid_height = mid_end - top_end;
            const std::size_t row = std::min<std::size_t>(
                (static_cast<std::size_t>(y - top_end) * rgbcmy_colors.size()) / mid_height,
                rgbcmy_colors.size() - 1u);
            const std::size_t col = std::min<std::size_t>(
                (static_cast<std::size_t>(x) * stress_exposures.size()) / width,
                stress_exposures.size() - 1u);
            const float exposure = stress_exposures[col];
            const auto& base = rgbcmy_colors[row];
            rgb = {base[0] * exposure, base[1] * exposure, base[2] * exposure};
          } else {
            const std::size_t col = std::min<std::size_t>(
                (static_cast<std::size_t>(x) * reference_patches.size()) / width,
                reference_patches.size() - 1u);
            const float val = reference_patches[col];
            rgb = {val, val, val};
          }
          break;
        case PatternKind::GRAY_RAMP: {
          constexpr double MIN_LUMA = 0.0005;
          const auto val = static_cast<float>(MIN_LUMA * std::pow(static_cast<double>(max_linear) / MIN_LUMA, u));
          rgb = {val, val, val};
          break;
        }
        case PatternKind::HUE_SWEEP: {
          constexpr double MIN_LUMA = 0.05;
          const auto luma = static_cast<float>(MIN_LUMA * std::pow(static_cast<double>(max_linear) / MIN_LUMA, v));
          const auto hue_rgb = hsv_to_rgb(360.0 * u);
          rgb = {hue_rgb[0] * luma, hue_rgb[1] * luma, hue_rgb[2] * luma};
          break;
        }
        case PatternKind::SMPTE_HDR: {
          const std::size_t bar_idx = std::min<std::size_t>(
              (static_cast<std::size_t>(x) * smpte_bars.size()) / width,
              smpte_bars.size() - 1u);
          const auto& base = smpte_bars[bar_idx];
          float scale = 1.0f;
          if (y >= (height / 2u)) {
            if (y < ((height * 3u) / 4u)) {
              scale = std::min(4.0f, max_linear);
            } else {
              scale = std::min(16.0f, max_linear);
            }
          }
          rgb = {base[0] * scale, base[1] * scale, base[2] * scale};
          break;
        }
      }

      const std::size_t offset = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width))
                                  + static_cast<std::size_t>(x))
                                 * 4u;
      rgba16f[offset + 0u] = renodx::utils::float16::Encode(rgb[0]);
      rgba16f[offset + 1u] = renodx::utils::float16::Encode(rgb[1]);
      rgba16f[offset + 2u] = renodx::utils::float16::Encode(rgb[2]);
      rgba16f[offset + 3u] = one_half;
    }
  }

  return rgba16f;
}

[[nodiscard]] inline ToolResult HandleGenerateTestPatternTool(const json& arguments) {
  const auto output_path_raw = mcp_arguments::GetRequired<std::string>(arguments, "outputPath");
  if (output_path_raw.empty()) {
    throw std::runtime_error("outputPath must not be empty.");
  }

  auto output_path = renodx::utils::path::FromUtf8(output_path_raw);
  if (!output_path.is_absolute()) {
    throw std::runtime_error("outputPath must be an absolute path.");
  }
  if (!output_path.has_extension()) {
    output_path.replace_extension(L".exr");
  } else if (output_path.extension() != L".exr" && output_path.extension() != L".EXR") {
    throw std::runtime_error("outputPath must end in '.exr'.");
  }
  output_path = output_path.lexically_normal();

  const auto pattern = mcp_arguments::GetOptional<std::string>(arguments, "pattern").value_or("hdr_stress");
  const auto width = mcp_arguments::ValidateRange(
      "width",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "width").value_or(DEFAULT_DIMENSION),
      MIN_DIMENSION,
      MAX_DIMENSION);
  const auto height = mcp_arguments::ValidateRange(
      "height",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "height").value_or(DEFAULT_DIMENSION),
      MIN_DIMENSION,
      MAX_DIMENSION);

  double max_linear = DEFAULT_MAX_LINEAR;
  if (const auto* max_linear_val = mcp_arguments::FindValue(arguments, "maxLinear");
      max_linear_val != nullptr && !max_linear_val->is_null()) {
    if (!max_linear_val->is_number()) {
      throw std::runtime_error("maxLinear must be a number.");
    }
    max_linear = max_linear_val->get<double>();
    if (!std::isfinite(max_linear) || max_linear < MIN_MAX_LINEAR || max_linear > MAX_MAX_LINEAR) {
      throw std::runtime_error("maxLinear must be between 1.0 and 1000.0.");
    }
  }

  const auto pixels = GeneratePatternRgba16f(pattern, width, height, static_cast<float>(max_linear));

  if (output_path.has_parent_path() && !output_path.parent_path().empty()) {
    std::error_code filesystem_error;
    std::filesystem::create_directories(output_path.parent_path(), filesystem_error);
    if (filesystem_error) {
      throw std::runtime_error(std::format(
          "Failed to create parent directory for '{}': {}",
          renodx::utils::path::ToUtf8(output_path),
          filesystem_error.message()));
    }
  }

  renodx::utils::exr::WriteRgba16f<std::uint16_t>(
      output_path,
      width,
      height,
      std::span<const std::uint16_t>(pixels));

  const auto output_path_utf8 = renodx::utils::path::ToUtf8(output_path);
  const std::string hint =
      "Written as uncompressed RGBA16F OpenEXR. Can be injected directly with devkit_replace_resource_with_file into a tracked texture clone of matching dimensions (convert to PNG if targeting an 8-bit SDR clone).";

  return ToolResult{
      .text = std::format(
          "Generated '{}' RGBA16F EXR test pattern ({}x{}, maxLinear={:.2f}) at '{}'.",
          pattern,
          width,
          height,
          max_linear,
          output_path_utf8),
      .structured_content = json{
          {"outputPath", output_path_utf8},
          {"pattern", pattern},
          {"width", width},
          {"height", height},
          {"maxLinear", max_linear},
          {"hint", hint},
      },
  };
}

}  // namespace renodx::addons::devkit::mcp::test_patterns
