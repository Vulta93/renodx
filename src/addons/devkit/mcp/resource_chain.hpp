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
#include <iterator>
#include <optional>
#include <queue>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "frame_overview.hpp"
#include "resource_handle.hpp"

namespace renodx::addons::devkit::mcp::resource_chain {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr std::uint32_t DEFAULT_MAX_DEPTH = 16u;
inline constexpr std::uint32_t MAX_ALLOWED_DEPTH = 64u;
inline constexpr std::uint32_t DEFAULT_MAX_NODES = 64u;
inline constexpr std::uint32_t MAX_ALLOWED_NODES = 256u;

// Non-float 8-bit/10-bit SDR UNORM/SNORM/sRGB formats that clamp HDR values to [0, 1] (or [-1, 1]).
[[nodiscard]] inline bool IsSdrClampFormat(reshade::api::format format) {
  switch (reshade::api::format_to_default_typed(format)) {
    case reshade::api::format::r8g8b8_unorm:
    case reshade::api::format::r8g8b8_unorm_srgb:
    case reshade::api::format::r8g8b8_snorm:
    case reshade::api::format::b8g8r8_unorm:
    case reshade::api::format::b8g8r8_unorm_srgb:
    case reshade::api::format::r8g8b8a8_unorm:
    case reshade::api::format::r8g8b8a8_unorm_srgb:
    case reshade::api::format::r8g8b8a8_snorm:
    case reshade::api::format::r8g8b8x8_unorm:
    case reshade::api::format::r8g8b8x8_unorm_srgb:
    case reshade::api::format::b8g8r8a8_unorm:
    case reshade::api::format::b8g8r8a8_unorm_srgb:
    case reshade::api::format::b8g8r8x8_unorm:
    case reshade::api::format::b8g8r8x8_unorm_srgb:
    case reshade::api::format::r10g10b10a2_unorm:
    case reshade::api::format::b10g10r10a2_unorm:
      return true;
    default:
      return false;
  }
}

namespace internal {

[[nodiscard]] inline std::string FormatTextureSize(
    reshade::api::resource_type type,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t depth_or_layers) {
  if (type == reshade::api::resource_type::texture_3d) {
    return std::format("{}x{}x{}", width, height, depth_or_layers);
  }
  return std::format("{}x{}", width, height);
}

[[nodiscard]] inline reshade::api::format EffectiveFormat(const frame_overview::TextureInfo& texture) {
  if (texture.clone_active && texture.clone_format.has_value()) {
    return texture.clone_format.value();
  }
  return texture.format;
}

[[nodiscard]] inline bool IsLutShaped(const frame_overview::TextureInfo& texture) {
  if (texture.type == reshade::api::resource_type::texture_3d) {
    return texture.width == texture.height
           && texture.height == texture.depth_or_layers
           && texture.width >= 16u
           && texture.width <= 65u;
  }
  if (texture.type != reshade::api::resource_type::texture_2d) return false;
  switch (texture.height) {
    case 16u:
    case 32u:
    case 33u:
    case 48u:
    case 64u:
      return texture.width == texture.height * texture.height;
    default:
      return false;
  }
}

}  // namespace internal

struct ShaderNodeInfo {
  std::uint32_t hash = 0u;
  bool replaced = false;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const ShaderNodeInfo& value) {
  j = {
      {"hash", formatting::FormatShaderHash(value.hash)},
      {"replaced", value.replaced},
  };
}

struct TargetNodeInfo {
  std::uint64_t resource_handle = 0u;
  std::uint64_t view_handle = 0u;
  reshade::api::format format = reshade::api::format::unknown;
  reshade::api::format original_format = reshade::api::format::unknown;
  reshade::api::resource_type type = reshade::api::resource_type::unknown;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t depth_or_layers = 0u;
  bool is_swapchain = false;
  bool is_upgraded = false;
  bool clone_active = false;
  bool is_bottleneck = false;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const TargetNodeInfo& value) {
  j = {
      {"resourceHandle", formatting::FormatHandle(value.resource_handle)},
      {"viewHandle", formatting::FormatHandle(value.view_handle)},
      {"format", formatting::StreamToString(value.format)},
      {"originalFormat", formatting::StreamToString(value.original_format)},
      {"size", internal::FormatTextureSize(value.type, value.width, value.height, value.depth_or_layers)},
      {"isSwapchain", value.is_swapchain},
      {"isUpgraded", value.is_upgraded},
      {"cloneActive", value.clone_active},
      {"isBottleneck", value.is_bottleneck},
  };
}

struct InputNodeInfo {
  std::uint64_t resource_handle = 0u;
  reshade::api::format format = reshade::api::format::unknown;
  reshade::api::resource_type type = reshade::api::resource_type::unknown;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t depth_or_layers = 0u;
  std::optional<std::size_t> source_draw_index = std::nullopt;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const InputNodeInfo& value) {
  j = {
      {"resourceHandle", formatting::FormatHandle(value.resource_handle)},
      {"format", formatting::StreamToString(value.format)},
      {"size", internal::FormatTextureSize(value.type, value.width, value.height, value.depth_or_layers)},
      {"sourceDrawIndex", value.source_draw_index.has_value() ? json(value.source_draw_index.value()) : json(nullptr)},
  };
}

struct ChainNode {
  std::size_t draw_index = 0u;
  std::uint32_t depth = 0u;
  frame_overview::CommandKind kind = frame_overview::CommandKind::DRAW;
  std::vector<ShaderNodeInfo> shaders;
  std::vector<TargetNodeInfo> targets;
  std::vector<InputNodeInfo> inputs;
  std::vector<std::string> role_hints;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const ChainNode& value) {
  std::string kind_name = "unknown";
  switch (value.kind) {
    case frame_overview::CommandKind::DRAW:
      kind_name = "draw";
      break;
    case frame_overview::CommandKind::DISPATCH:
      kind_name = "dispatch";
      break;
    case frame_overview::CommandKind::COPY:
      kind_name = "copy";
      break;
    case frame_overview::CommandKind::RESOLVE:
      kind_name = "resolve";
      break;
  }
  j = {
      {"drawIndex", value.draw_index},
      {"depth", value.depth},
      {"kind", std::move(kind_name)},
      {"shaders", value.shaders},
      {"targets", value.targets},
      {"inputs", value.inputs},
      {"roleHints", value.role_hints},
  };
}

struct BottleneckInfo {
  std::uint64_t resource_handle = 0u;
  std::size_t draw_index = 0u;
  reshade::api::format format = reshade::api::format::unknown;
  reshade::api::format original_format = reshade::api::format::unknown;
  reshade::api::resource_type type = reshade::api::resource_type::unknown;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t depth_or_layers = 0u;
  bool is_swapchain = false;
  bool is_upgraded = false;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const BottleneckInfo& value) {
  j = {
      {"resourceHandle", formatting::FormatHandle(value.resource_handle)},
      {"drawIndex", value.draw_index},
      {"format", formatting::StreamToString(value.format)},
      {"originalFormat", formatting::StreamToString(value.original_format)},
      {"size", internal::FormatTextureSize(value.type, value.width, value.height, value.depth_or_layers)},
      {"isSwapchain", value.is_swapchain},
      {"isUpgraded", value.is_upgraded},
  };
}

struct TraceResult {
  std::uint64_t snapshot_id = 0u;
  bool snapshot_pending = false;
  std::uint64_t target_resource_handle = 0u;
  std::size_t target_draw_index = 0u;
  std::uint32_t max_depth = 0u;
  std::uint32_t max_nodes = 0u;
  bool truncated = false;
  std::vector<ChainNode> nodes;
  std::vector<BottleneckInfo> bottlenecks;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const TraceResult& value) {
  j = {
      {"snapshotId", value.snapshot_id},
      {"snapshotPending", value.snapshot_pending},
      {"targetResourceHandle", formatting::FormatHandle(value.target_resource_handle)},
      {"targetDrawIndex", value.target_draw_index},
      {"nodeCount", value.nodes.size()},
      {"maxDepth", value.max_depth},
      {"maxNodes", value.max_nodes},
      {"truncated", value.truncated},
      {"bottlenecks", value.bottlenecks},
      {"nodes", value.nodes},
  };
}

[[nodiscard]] inline TraceResult TraceBackward(
    const frame_overview::SnapshotData& snapshot,
    std::uint64_t target_resource_handle,
    std::uint32_t max_depth,
    std::uint32_t max_nodes) {
  if (snapshot.commands.empty()) {
    if (snapshot.snapshot_pending) {
      throw std::runtime_error(
          "A snapshot is currently pending; wait for it to finish before tracing, or queue one with devkit_queue_snapshot.");
    }
    throw std::runtime_error(
        "The current snapshot has no captured commands. Take a snapshot with devkit_queue_snapshot first.");
  }

  std::unordered_map<std::uint64_t, std::vector<std::size_t>> writers_by_resource;
  for (std::size_t cmd_idx = 0u; cmd_idx < snapshot.commands.size(); ++cmd_idx) {
    const auto& command = snapshot.commands[cmd_idx];
    for (const auto& target : command.targets) {
      if (target.resource_handle == 0u) continue;
      auto& writers = writers_by_resource[target.resource_handle];
      if (writers.empty() || writers.back() != cmd_idx) {
        writers.push_back(cmd_idx);
      }
    }
  }

  std::uint64_t resolved_target_handle = target_resource_handle;
  std::optional<std::size_t> start_cmd_idx = std::nullopt;
  if (resolved_target_handle == 0u) {
    for (std::size_t cmd_idx = snapshot.commands.size(); cmd_idx-- > 0u;) {
      const auto& command = snapshot.commands[cmd_idx];
      if (command.order_unknown) continue;
      for (const auto& target : command.targets) {
        if (target.is_swapchain && target.resource_handle != 0u) {
          resolved_target_handle = target.resource_handle;
          start_cmd_idx = cmd_idx;
          break;
        }
      }
      if (start_cmd_idx.has_value()) break;
    }
    if (!start_cmd_idx.has_value()) {
      for (std::size_t cmd_idx = snapshot.commands.size(); cmd_idx-- > 0u;) {
        const auto& command = snapshot.commands[cmd_idx];
        for (const auto& target : command.targets) {
          if (target.is_swapchain && target.resource_handle != 0u) {
            resolved_target_handle = target.resource_handle;
            start_cmd_idx = cmd_idx;
            break;
          }
        }
        if (start_cmd_idx.has_value()) break;
      }
    }
    if (!start_cmd_idx.has_value()) {
      throw std::runtime_error(
          "No swapchain write was found in the current snapshot. Take a snapshot with devkit_queue_snapshot or pass resourceHandle explicitly.");
    }
  } else {
    const auto writers_it = writers_by_resource.find(resolved_target_handle);
    if (writers_it == writers_by_resource.end() || writers_it->second.empty()) {
      throw std::runtime_error(std::format(
          "Resource {} was not written by any command in the current snapshot.",
          formatting::FormatHandle(resolved_target_handle)));
    }
    start_cmd_idx = writers_it->second.back();
  }

  const auto find_prior_writer = [&writers_by_resource](std::uint64_t resource_handle, std::size_t cmd_idx) -> std::optional<std::size_t> {
    if (resource_handle == 0u) return std::nullopt;
    const auto writers_it = writers_by_resource.find(resource_handle);
    if (writers_it == writers_by_resource.end()) return std::nullopt;
    const auto& writers = writers_it->second;
    const auto bound = std::lower_bound(writers.begin(), writers.end(), cmd_idx);
    if (bound == writers.begin()) return std::nullopt;
    return *std::prev(bound);
  };

  std::unordered_map<std::size_t, std::uint32_t> discovered_depth;
  std::queue<std::pair<std::size_t, std::uint32_t>> bfs_queue;
  discovered_depth[*start_cmd_idx] = 0u;
  bfs_queue.emplace(*start_cmd_idx, 0u);
  bool truncated = false;

  while (!bfs_queue.empty()) {
    const auto [current_idx, depth] = bfs_queue.front();
    bfs_queue.pop();
    if (depth >= max_depth) continue;

    const auto& command = snapshot.commands[current_idx];
    for (const auto& input : command.inputs) {
      const auto prior_writer = find_prior_writer(input.resource_handle, current_idx);
      if (!prior_writer.has_value()) continue;
      if (discovered_depth.contains(*prior_writer)) continue;
      if (discovered_depth.size() >= max_nodes) {
        truncated = true;
        continue;
      }
      discovered_depth[*prior_writer] = depth + 1u;
      bfs_queue.emplace(*prior_writer, depth + 1u);
    }
  }

  std::vector<std::size_t> ordered_cmd_indices;
  ordered_cmd_indices.reserve(discovered_depth.size());
  for (const auto& [cmd_idx, depth] : discovered_depth) {
    (void)depth;
    ordered_cmd_indices.push_back(cmd_idx);
  }
  std::ranges::sort(ordered_cmd_indices, [&snapshot](std::size_t lhs, std::size_t rhs) {
    return snapshot.commands[lhs].draw_index < snapshot.commands[rhs].draw_index;
  });

  // Screen reference size for tonemap/UI/LUT-consumer heuristics (matching frame_overview).
  std::uint32_t screen_width = 0u;
  std::uint32_t screen_height = 0u;
  if (snapshot.swapchain_back_buffer.has_value()) {
    screen_width = snapshot.swapchain_back_buffer->texture.width;
    screen_height = snapshot.swapchain_back_buffer->texture.height;
  } else {
    for (const auto& command : snapshot.commands) {
      for (const auto& target : command.targets) {
        if (static_cast<std::uint64_t>(target.width) * target.height
            > static_cast<std::uint64_t>(screen_width) * screen_height) {
          screen_width = target.width;
          screen_height = target.height;
        }
      }
    }
  }
  const std::uint64_t screen_area = static_cast<std::uint64_t>(screen_width) * screen_height;
  const auto is_large = [screen_area](const frame_overview::TextureInfo& texture) {
    return screen_area != 0u
           && static_cast<std::uint64_t>(texture.width) * texture.height * 4u >= screen_area;
  };

  const auto is_tonemap_candidate = [&](const frame_overview::Command& command) -> bool {
    if (command.kind == frame_overview::CommandKind::COPY
        || command.kind == frame_overview::CommandKind::RESOLVE
        || command.targets.empty()) return false;
    if (command.blend_known && command.blend_enabled) return false;
    const auto& target = command.targets.front();
    if (!is_large(target)) return false;

    const bool has_matching_float_input = std::ranges::any_of(
        command.inputs,
        [&target](const frame_overview::TextureInfo& input) {
          return frame_overview::IsFloatFormat(internal::EffectiveFormat(input))
                 && input.width == target.width
                 && input.height == target.height;
        });
    if (!has_matching_float_input) return false;

    const auto target_effective = internal::EffectiveFormat(target);
    return IsSdrClampFormat(target_effective)
           || IsSdrClampFormat(target.original_format)
           || (target.is_swapchain && frame_overview::IsFloatFormat(target_effective));
  };

  std::optional<std::size_t> earliest_tonemap_draw = std::nullopt;
  for (const auto cmd_idx : ordered_cmd_indices) {
    if (is_tonemap_candidate(snapshot.commands[cmd_idx])) {
      earliest_tonemap_draw = snapshot.commands[cmd_idx].draw_index;
      break;
    }
  }

  TraceResult result = {
      .snapshot_id = snapshot.snapshot_id,
      .snapshot_pending = snapshot.snapshot_pending,
      .target_resource_handle = resolved_target_handle,
      .target_draw_index = snapshot.commands[*start_cmd_idx].draw_index,
      .max_depth = max_depth,
      .max_nodes = max_nodes,
      .truncated = truncated,
  };
  result.nodes.reserve(ordered_cmd_indices.size());

  std::unordered_set<std::uint64_t> seen_bottlenecks;

  for (const auto cmd_idx : ordered_cmd_indices) {
    const auto& command = snapshot.commands[cmd_idx];
    ChainNode node = {
        .draw_index = command.draw_index,
        .depth = discovered_depth.at(cmd_idx),
        .kind = command.kind,
    };

    if (!command.shaders.empty()) {
      node.shaders.reserve(command.shaders.size());
      for (const auto& shader : command.shaders) {
        if (shader.hash == 0u) continue;
        node.shaders.push_back(ShaderNodeInfo{
            .hash = shader.hash,
            .replaced = shader.replaced,
        });
      }
    } else if (command.shader_hash != 0u) {
      node.shaders.push_back(ShaderNodeInfo{
          .hash = command.shader_hash,
          .replaced = command.shader_replaced,
      });
    }

    bool writes_swapchain = false;
    bool writes_lut = false;
    node.targets.reserve(command.targets.size());
    for (const auto& target : command.targets) {
      const auto effective_format = internal::EffectiveFormat(target);
      const auto original_format = (target.original_format == reshade::api::format::unknown)
                                         ? target.format
                                         : target.original_format;
      const bool is_bottleneck = IsSdrClampFormat(effective_format);
      if (target.is_swapchain) {
        writes_swapchain = true;
      }
      if (internal::IsLutShaped(target)) {
        writes_lut = true;
      }

      node.targets.push_back(TargetNodeInfo{
          .resource_handle = target.resource_handle,
          .view_handle = target.view_handle,
          .format = effective_format,
          .original_format = original_format,
          .type = target.type,
          .width = target.width,
          .height = target.height,
          .depth_or_layers = target.depth_or_layers,
          .is_swapchain = target.is_swapchain,
          .is_upgraded = target.is_upgraded,
          .clone_active = target.clone_active,
          .is_bottleneck = is_bottleneck,
      });

      if (is_bottleneck && target.resource_handle != 0u && seen_bottlenecks.insert(target.resource_handle).second) {
        result.bottlenecks.push_back(BottleneckInfo{
            .resource_handle = target.resource_handle,
            .draw_index = command.draw_index,
            .format = effective_format,
            .original_format = original_format,
            .type = target.type,
            .width = target.width,
            .height = target.height,
            .depth_or_layers = target.depth_or_layers,
            .is_swapchain = target.is_swapchain,
            .is_upgraded = target.is_upgraded,
        });
      }
    }

    bool reads_lut = false;
    std::unordered_set<std::uint64_t> seen_inputs;
    node.inputs.reserve(command.inputs.size());
    for (const auto& input : command.inputs) {
      if (input.resource_handle == 0u || !seen_inputs.insert(input.resource_handle).second) continue;
      if (internal::IsLutShaped(input)) {
        reads_lut = true;
      }
      const auto prior_writer = find_prior_writer(input.resource_handle, cmd_idx);
      node.inputs.push_back(InputNodeInfo{
          .resource_handle = input.resource_handle,
          .format = internal::EffectiveFormat(input),
          .type = input.type,
          .width = input.width,
          .height = input.height,
          .depth_or_layers = input.depth_or_layers,
          .source_draw_index = (prior_writer.has_value()
                                    ? std::optional<std::size_t>(snapshot.commands[*prior_writer].draw_index)
                                    : std::nullopt),
      });
    }

    if (command.kind == frame_overview::CommandKind::COPY) {
      node.role_hints.emplace_back("copy");
    } else if (command.kind == frame_overview::CommandKind::RESOLVE) {
      node.role_hints.emplace_back("msaa_resolve");
    } else if (command.kind == frame_overview::CommandKind::DISPATCH) {
      node.role_hints.emplace_back("compute");
    }
    if (writes_swapchain) {
      node.role_hints.emplace_back("swapchain_output");
    }
    if (command.kind != frame_overview::CommandKind::COPY
        && command.kind != frame_overview::CommandKind::RESOLVE
        && !command.targets.empty()) {
      const auto& primary_target = command.targets.front();
      if (writes_lut) {
        node.role_hints.emplace_back("lut_builder");
      }
      const bool square_target = snapshot.swapchain_back_buffer.has_value()
                                 && screen_width != screen_height
                                 && std::abs(static_cast<double>(primary_target.width) - primary_target.height)
                                        <= primary_target.height * 0.05;
      if (reads_lut && is_large(primary_target) && !square_target) {
        node.role_hints.emplace_back("lut_consumer");
      }
      if (is_tonemap_candidate(command)) {
        node.role_hints.emplace_back("tonemap_candidate");
      }
      if (command.kind == frame_overview::CommandKind::DRAW
          && command.blend_known
          && command.blend_enabled
          && is_large(primary_target)
          && (primary_target.is_swapchain || IsSdrClampFormat(primary_target.original_format))
          && (primary_target.is_swapchain
              || (earliest_tonemap_draw.has_value() && command.draw_index > earliest_tonemap_draw.value()))) {
        node.role_hints.emplace_back("ui_overlay");
      }
    }

    result.nodes.push_back(std::move(node));
  }

  return result;
}

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<frame_overview::Input(std::uint32_t device_index)> collect_frame_overview;
};

[[nodiscard]] inline ToolResult HandleTraceResourceChainTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.collect_frame_overview) {
    throw std::runtime_error("The resource chain tool context is not configured.");
  }

  const auto max_depth = mcp_arguments::ValidateRange(
      "maxDepth",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "maxDepth").value_or(DEFAULT_MAX_DEPTH),
      1u,
      MAX_ALLOWED_DEPTH);
  const auto max_nodes = mcp_arguments::ValidateRange(
      "maxNodes",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "maxNodes").value_or(DEFAULT_MAX_NODES),
      1u,
      MAX_ALLOWED_NODES);
  const auto target_handle = resource_handle::GetOptional(arguments, "resourceHandle").value_or(0u);
  const auto device_index = context.resolve_device_index(arguments);

  const auto snapshot = context.collect_frame_overview(device_index);
  const auto trace = TraceBackward(snapshot, target_handle, max_depth, max_nodes);

  json structured = trace;
  structured["deviceIndex"] = device_index;

  auto text = std::format(
      "Traced {} node(s) backwards to resource {} (draw #{}) on device #{}; found {} SDR clamp bottleneck(s){}.",
      trace.nodes.size(),
      formatting::FormatHandle(trace.target_resource_handle),
      trace.target_draw_index,
      device_index,
      trace.bottlenecks.size(),
      trace.truncated ? " (truncated)" : "");
  return ToolResult{
      .text = std::move(text),
      .structured_content = std::move(structured),
  };
}

}  // namespace renodx::addons::devkit::mcp::resource_chain
