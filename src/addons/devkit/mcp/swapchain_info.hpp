/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <dxgi.h>
#include <dxgi1_6.h>
#include <unknwn.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>

#include <include/reshade.hpp>

#include "../../../utils/format.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../../../utils/path.hpp"
#include "../formatting.hpp"

namespace renodx::addons::devkit::mcp::swapchain_info {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;

namespace internal {

[[nodiscard]] inline std::string FormatDxgiColorSpace(DXGI_COLOR_SPACE_TYPE color_space) {
  switch (color_space) {
    case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709:           return "DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709:           return "DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P709:         return "DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P2020:        return "DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P2020";
    case DXGI_COLOR_SPACE_RESERVED:                         return "DXGI_COLOR_SPACE_RESERVED";
    case DXGI_COLOR_SPACE_YCBCR_FULL_G22_NONE_P709_X601:    return "DXGI_COLOR_SPACE_YCBCR_FULL_G22_NONE_P709_X601";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601:       return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601";
    case DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601:         return "DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709:       return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709";
    case DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709:         return "DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020:      return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020";
    case DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020:        return "DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020";
    case DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020:        return "DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020:    return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020";
    case DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020:      return "DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_TOPLEFT_P2020:   return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_TOPLEFT_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_TOPLEFT_P2020: return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_TOPLEFT_P2020";
    case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020:          return "DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_GHLG_TOPLEFT_P2020:  return "DXGI_COLOR_SPACE_YCBCR_STUDIO_GHLG_TOPLEFT_P2020";
    case DXGI_COLOR_SPACE_YCBCR_FULL_GHLG_TOPLEFT_P2020:    return "DXGI_COLOR_SPACE_YCBCR_FULL_GHLG_TOPLEFT_P2020";
    case DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P709:         return "DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P709";
    case DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P2020:        return "DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_LEFT_P709:       return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_LEFT_P709";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_LEFT_P2020:      return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_LEFT_P2020";
    case DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_TOPLEFT_P2020:   return "DXGI_COLOR_SPACE_YCBCR_STUDIO_G24_TOPLEFT_P2020";
    case DXGI_COLOR_SPACE_CUSTOM:                           return "DXGI_COLOR_SPACE_CUSTOM";
    default:
      return std::format("DXGI_COLOR_SPACE_{}", static_cast<std::uint32_t>(color_space));
  }
}

[[nodiscard]] inline std::string FormatDxgiSwapEffect(DXGI_SWAP_EFFECT swap_effect) {
  switch (swap_effect) {
    case DXGI_SWAP_EFFECT_DISCARD:         return "DXGI_SWAP_EFFECT_DISCARD";
    case DXGI_SWAP_EFFECT_SEQUENTIAL:      return "DXGI_SWAP_EFFECT_SEQUENTIAL";
    case DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL: return "DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL";
    case DXGI_SWAP_EFFECT_FLIP_DISCARD:    return "DXGI_SWAP_EFFECT_FLIP_DISCARD";
    default:
      return std::format("DXGI_SWAP_EFFECT_{}", static_cast<std::uint32_t>(swap_effect));
  }
}

[[nodiscard]] inline std::optional<DXGI_COLOR_SPACE_TYPE> MapReshadeToDxgiColorSpace(
    reshade::api::color_space color_space) {
  switch (color_space) {
    case reshade::api::color_space::srgb_nonlinear:       return DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    case reshade::api::color_space::extended_srgb_linear: return DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
    case reshade::api::color_space::hdr10_st2084:         return DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    case reshade::api::color_space::hdr10_hlg:            return DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020;
    case reshade::api::color_space::unknown:
    default:
      return std::nullopt;
  }
}

}  // namespace internal

struct DisplayHdrInfo {
  std::string device_name;
  std::uint32_t bits_per_color = 0u;
  std::uint32_t color_space_value = 0u;
  std::string color_space;
  bool is_hdr_enabled = false;
  float min_luminance_nits = 0.0f;
  float max_luminance_nits = 0.0f;
  float max_full_frame_luminance_nits = 0.0f;
  std::array<float, 2> red_primary = {};
  std::array<float, 2> green_primary = {};
  std::array<float, 2> blue_primary = {};
  std::array<float, 2> white_point = {};
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const DisplayHdrInfo& value) {
  j = {
      {"deviceName", value.device_name},
      {"bitsPerColor", value.bits_per_color},
      {"colorSpace", value.color_space},
      {"colorSpaceValue", value.color_space_value},
      {"isHdrEnabled", value.is_hdr_enabled},
      {"minLuminanceNits", value.min_luminance_nits},
      {"maxLuminanceNits", value.max_luminance_nits},
      {"maxFullFrameLuminanceNits", value.max_full_frame_luminance_nits},
      {"redPrimary", value.red_primary},
      {"greenPrimary", value.green_primary},
      {"bluePrimary", value.blue_primary},
      {"whitePoint", value.white_point},
  };
}

[[nodiscard]] inline DisplayHdrInfo FromDxgiOutputDesc1(const DXGI_OUTPUT_DESC1& desc) {
  return DisplayHdrInfo{
      .device_name = renodx::utils::path::ToUtf8(std::filesystem::path(desc.DeviceName)),
      .bits_per_color = desc.BitsPerColor,
      .color_space_value = static_cast<std::uint32_t>(desc.ColorSpace),
      .color_space = internal::FormatDxgiColorSpace(desc.ColorSpace),
      .is_hdr_enabled = (desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020),
      .min_luminance_nits = desc.MinLuminance,
      .max_luminance_nits = desc.MaxLuminance,
      .max_full_frame_luminance_nits = desc.MaxFullFrameLuminance,
      .red_primary = {desc.RedPrimary[0], desc.RedPrimary[1]},
      .green_primary = {desc.GreenPrimary[0], desc.GreenPrimary[1]},
      .blue_primary = {desc.BluePrimary[0], desc.BluePrimary[1]},
      .white_point = {desc.WhitePoint[0], desc.WhitePoint[1]},
  };
}

[[nodiscard]] inline std::optional<DisplayHdrInfo> QueryDxgiSwapchainOutputDesc1(IDXGISwapChain* native_swapchain) {
  if (native_swapchain == nullptr) return std::nullopt;
  Microsoft::WRL::ComPtr<IDXGIOutput> output;
  if (FAILED(native_swapchain->GetContainingOutput(&output)) || output == nullptr) {
    return std::nullopt;
  }
  Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
  if (FAILED(output.As(&output6)) || output6 == nullptr) {
    return std::nullopt;
  }
  DXGI_OUTPUT_DESC1 desc = {};
  if (FAILED(output6->GetDesc1(&desc))) {
    return std::nullopt;
  }
  return FromDxgiOutputDesc1(desc);
}

[[nodiscard]] inline std::optional<DisplayHdrInfo> QueryDisplayHdrInfoForHwnd(HWND hwnd) {
  if (hwnd == nullptr || IsWindow(hwnd) == FALSE) return std::nullopt;
  HMONITOR target_monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (target_monitor == nullptr) return std::nullopt;

  HMODULE dxgi_module = GetModuleHandleW(L"dxgi.dll");
  bool loaded_here = false;
  if (dxgi_module == nullptr) {
    dxgi_module = LoadLibraryW(L"dxgi.dll");
    loaded_here = (dxgi_module != nullptr);
  }
  if (dxgi_module == nullptr) return std::nullopt;

  std::optional<DisplayHdrInfo> result = std::nullopt;
  {
    using CreateDxgiFactory1Fn = decltype(&CreateDXGIFactory1);
    auto* create_factory1 = reinterpret_cast<CreateDxgiFactory1Fn>(GetProcAddress(dxgi_module, "CreateDXGIFactory1"));
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory4;
    if (create_factory1 != nullptr && SUCCEEDED(create_factory1(IID_PPV_ARGS(&factory4))) && factory4 != nullptr) {
      for (UINT adapter_idx = 0u;; ++adapter_idx) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory4->EnumAdapters1(adapter_idx, &adapter) == DXGI_ERROR_NOT_FOUND) break;
        if (adapter == nullptr) continue;

        for (UINT output_idx = 0u;; ++output_idx) {
          Microsoft::WRL::ComPtr<IDXGIOutput> output;
          if (adapter->EnumOutputs(output_idx, &output) == DXGI_ERROR_NOT_FOUND) break;
          if (output == nullptr) continue;

          Microsoft::WRL::ComPtr<IDXGIOutput6> output6;
          if (FAILED(output.As(&output6)) || output6 == nullptr) continue;

          DXGI_OUTPUT_DESC1 desc = {};
          if (SUCCEEDED(output6->GetDesc1(&desc)) && desc.Monitor == target_monitor) {
            result = FromDxgiOutputDesc1(desc);
            break;
          }
        }
        if (result.has_value()) break;
      }
    }
  }
  if (loaded_here) {
    FreeLibrary(dxgi_module);
  }
  return result;
}

struct DeviceProxyStatus {
  bool active = false;
  bool is_proxy_device = false;
  std::optional<std::string> target_format = std::nullopt;
  std::optional<std::string> target_color_space = std::nullopt;
  std::optional<std::string> intermediate_format = std::nullopt;
  std::optional<std::uint32_t> proxy_device_index = std::nullopt;
  std::optional<std::string> proxy_back_buffer_format = std::nullopt;
  std::optional<std::string> proxy_color_space = std::nullopt;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const DeviceProxyStatus& value) {
  j = {
      {"active", value.active},
      {"isProxyDevice", value.is_proxy_device},
  };
  if (value.target_format.has_value()) {
    j["targetFormat"] = value.target_format.value();
  }
  if (value.target_color_space.has_value()) {
    j["targetColorSpace"] = value.target_color_space.value();
  }
  if (value.intermediate_format.has_value()) {
    j["intermediateFormat"] = value.intermediate_format.value();
  }
  if (value.proxy_device_index.has_value()) {
    j["proxyDeviceIndex"] = value.proxy_device_index.value();
  }
  if (value.proxy_back_buffer_format.has_value()) {
    j["proxyBackBufferFormat"] = value.proxy_back_buffer_format.value();
  }
  if (value.proxy_color_space.has_value()) {
    j["proxyColorSpace"] = value.proxy_color_space.value();
  }
}

struct SwapchainTelemetry {
  std::uint32_t device_index = 0u;
  std::string api;
  bool is_display_proxy = false;
  bool has_swapchain = false;
  std::optional<std::string> swapchain_handle = std::nullopt;
  std::optional<std::string> window_handle = std::nullopt;
  std::string format;
  std::optional<std::string> dxgi_format = std::nullopt;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t buffer_count = 0u;
  std::optional<std::string> swap_effect = std::nullopt;
  std::uint32_t swap_effect_value = 0u;
  std::uint32_t flags = 0u;
  bool is_flip = false;
  std::string reshade_color_space;
  std::optional<std::string> tracked_set_color_space = std::nullopt;
  std::string dxgi_color_space;
  std::optional<DisplayHdrInfo> display = std::nullopt;
  DeviceProxyStatus device_proxy;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const SwapchainTelemetry& value) {
  j = {
      {"deviceIndex", value.device_index},
      {"api", value.api},
      {"isProxy", value.is_display_proxy},
      {"hasSwapchain", value.has_swapchain},
      {"format", value.format},
      {"width", value.width},
      {"height", value.height},
      {"bufferCount", value.buffer_count},
      {"swapEffectValue", value.swap_effect_value},
      {"flags", value.flags},
      {"isFlip", value.is_flip},
      {"reshadeColorSpace", value.reshade_color_space},
      {"dxgiColorSpace", value.dxgi_color_space},
      {"deviceProxy", value.device_proxy},
  };
  if (value.swapchain_handle.has_value()) {
    j["swapchainHandle"] = value.swapchain_handle.value();
  }
  if (value.window_handle.has_value()) {
    j["windowHandle"] = value.window_handle.value();
  }
  if (value.dxgi_format.has_value()) {
    j["dxgiFormat"] = value.dxgi_format.value();
  }
  if (value.swap_effect.has_value()) {
    j["swapEffect"] = value.swap_effect.value();
  }
  if (value.tracked_set_color_space.has_value()) {
    j["trackedSetColorSpace"] = value.tracked_set_color_space.value();
  }
  if (value.display.has_value()) {
    j["display"] = value.display.value();
  } else {
    j["display"] = nullptr;
  }
}

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<SwapchainTelemetry(std::uint32_t device_index)> collect_swapchain_telemetry;
};

[[nodiscard]] inline ToolResult HandleSwapchainInfoTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.collect_swapchain_telemetry) {
    throw std::runtime_error("The swapchain info tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto telemetry = context.collect_swapchain_telemetry(device_index);

  std::string display_summary = "display unavailable";
  if (telemetry.display.has_value()) {
    display_summary = std::format(
        "display {} ({}, HDR {}, {:.0f} nits)",
        telemetry.display->device_name,
        telemetry.display->color_space,
        telemetry.display->is_hdr_enabled ? "on" : "off",
        telemetry.display->max_luminance_nits);
  }

  auto text = (telemetry.has_swapchain
                   ? std::format(
                         "Device #{} ({}) swapchain {}x{} {} ({} buffers, color space {}, {}).",
                         device_index,
                         telemetry.api,
                         telemetry.width,
                         telemetry.height,
                         telemetry.format,
                         telemetry.buffer_count,
                         telemetry.dxgi_color_space,
                         display_summary)
                   : std::format(
                         "Device #{} ({}) has no active swapchain ({}).",
                         device_index,
                         telemetry.api,
                         display_summary));

  return ToolResult{
      .text = std::move(text),
      .structured_content = json(telemetry),
  };
}

}  // namespace renodx::addons::devkit::mcp::swapchain_info
