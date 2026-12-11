/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"

namespace renodx::addons::devkit::mcp::split_screen {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<json(
      std::uint32_t device_index,
      std::optional<bool> enabled,
      std::optional<float> position,
      bool capture_baseline,
      bool clear_baseline)>
      update_split_screen;
};

[[nodiscard]] inline ToolResult HandleSetSplitScreenTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.update_split_screen) {
    throw std::runtime_error("The split-screen tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto enabled = mcp_arguments::GetOptional<bool>(arguments, "enabled");
  std::optional<float> position = std::nullopt;
  if (const auto* position_val = mcp_arguments::FindValue(arguments, "position");
      position_val != nullptr && !position_val->is_null()) {
    if (!position_val->is_number()) {
      throw std::runtime_error("position must be a number.");
    }
    const double raw_position = position_val->get<double>();
    if (!std::isfinite(raw_position) || raw_position < 0.0 || raw_position > 1.0) {
      throw std::runtime_error("position must be between 0 and 1.");
    }
    position = static_cast<float>(raw_position);
  }
  const bool capture_baseline = mcp_arguments::GetOptional<bool>(arguments, "captureBaseline").value_or(false);
  const bool clear_baseline = mcp_arguments::GetOptional<bool>(arguments, "clearBaseline").value_or(false);

  auto payload = context.update_split_screen(device_index, enabled, position, capture_baseline, clear_baseline);
  return ToolResult{
      .text = std::format(
          "Split-screen wipe on device #{}: {} (position={:.2f}, hasBaseline={}).",
          device_index,
          payload.value("enabled", false) ? "enabled" : "disabled",
          payload.value("position", 0.5),
          payload.value("hasBaseline", false) ? "true" : "false"),
      .structured_content = std::move(payload),
  };
}

}  // namespace renodx::addons::devkit::mcp::split_screen
