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
#include <format>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../../utils/bitwise.hpp"
#include "../../../utils/format.hpp"
#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "resource_handle.hpp"

namespace renodx::addons::devkit::mcp::upgrade_suggest {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr std::size_t MAX_COLLIDING_RESOURCES = 10u;
inline constexpr float DEFAULT_ASPECT_RATIO_TOLERANCE = 0.0001f;

struct TrackedResourceEntry {
  std::uint64_t handle = 0u;
  reshade::api::format format = reshade::api::format::unknown;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t depth_or_layers = 1u;
  std::uint16_t samples = 1u;
  reshade::api::resource_usage usage = reshade::api::resource_usage::undefined;
  bool is_swapchain = false;
  bool is_upgraded = false;
  bool clone_active = false;
  std::string format_name;
};

namespace internal {

struct UsageFlagEntry {
  reshade::api::resource_usage flag;
  std::string_view name;
};

inline constexpr std::array<UsageFlagEntry, 13> USAGE_FLAG_NAMES = {{
    {reshade::api::resource_usage::render_target, "render_target"},
    {reshade::api::resource_usage::unordered_access, "unordered_access"},
    {reshade::api::resource_usage::shader_resource, "shader_resource"},
    {reshade::api::resource_usage::depth_stencil, "depth_stencil"},
    {reshade::api::resource_usage::copy_dest, "copy_dest"},
    {reshade::api::resource_usage::copy_source, "copy_source"},
    {reshade::api::resource_usage::resolve_dest, "resolve_dest"},
    {reshade::api::resource_usage::resolve_source, "resolve_source"},
    {reshade::api::resource_usage::index_buffer, "index_buffer"},
    {reshade::api::resource_usage::vertex_buffer, "vertex_buffer"},
    {reshade::api::resource_usage::constant_buffer, "constant_buffer"},
    {reshade::api::resource_usage::stream_output, "stream_output"},
    {reshade::api::resource_usage::indirect_argument, "indirect_argument"},
}};

[[nodiscard]] inline std::string FormatUsageFlags(reshade::api::resource_usage usage) {
  if (usage == reshade::api::resource_usage::undefined) {
    return "undefined";
  }
  std::string result;
  for (const auto& entry : USAGE_FLAG_NAMES) {
    if (!renodx::utils::bitwise::HasAnyFlag(usage, entry.flag)) continue;
    if (!result.empty()) {
      result += " | ";
    }
    result += entry.name;
  }
  if (result.empty()) {
    return std::format("0x{:X}", static_cast<std::uint32_t>(usage));
  }
  return result;
}

[[nodiscard]] inline std::string FormatNameOrLookup(
    reshade::api::format format,
    std::string_view format_name) {
  if (!format_name.empty()) {
    return std::string(format_name);
  }
  return formatting::StreamToString(format);
}

[[nodiscard]] inline reshade::api::format RecommendNewFormat(reshade::api::format old_format) {
  switch (old_format) {
    case reshade::api::format::r8g8b8a8_typeless:
    case reshade::api::format::r10g10b10a2_typeless:
    case reshade::api::format::r16g16b16a16_typeless:
      return reshade::api::format::r16g16b16a16_typeless;
    default:
      return reshade::api::format::r16g16b16a16_float;
  }
}

[[nodiscard]] inline std::string UsageIncludeCppLiteral(reshade::api::resource_usage usage) {
  for (const auto& entry : USAGE_FLAG_NAMES) {
    if (usage == entry.flag) {
      return std::format("reshade::api::resource_usage::{}", entry.name);
    }
  }
  return std::format("static_cast<reshade::api::resource_usage>(0x{:X})", static_cast<std::uint32_t>(usage));
}

}  // namespace internal

struct CollidingResourceInfo {
  std::uint64_t handle = 0u;
  std::string format_name;
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::uint32_t depth_or_layers = 1u;
  std::uint16_t samples = 1u;
  std::string usage;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const CollidingResourceInfo& value) {
  j = {
      {"resourceHandle", formatting::FormatHandle(value.handle)},
      {"format", value.format_name},
      {"width", value.width},
      {"height", value.height},
      {"depthOrLayers", value.depth_or_layers},
      {"samples", value.samples},
      {"usage", value.usage},
  };
}

struct CandidateEvaluation {
  std::string tier;
  std::size_t matching_count = 0u;
  std::size_t collision_count = 0u;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const CandidateEvaluation& value) {
  j = {
      {"tier", value.tier},
      {"matchingCount", value.matching_count},
      {"collisionCount", value.collision_count},
  };
}

struct SuggestionResult {
  std::uint64_t target_handle = 0u;
  std::string target_format;
  std::uint32_t target_width = 0u;
  std::uint32_t target_height = 0u;
  std::uint32_t target_depth_or_layers = 1u;
  std::uint16_t target_samples = 1u;
  std::string target_usage;
  std::string new_format;
  std::string selected_tier;
  std::size_t matching_resource_count = 0u;
  std::vector<CollidingResourceInfo> colliding_resources;
  std::vector<CandidateEvaluation> evaluations;
  std::string cpp_snippet;
  std::optional<std::string> note = std::nullopt;
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const SuggestionResult& value) {
  j = {
      {"resourceHandle", formatting::FormatHandle(value.target_handle)},
      {"target", {
                     {"format", value.target_format},
                     {"width", value.target_width},
                     {"height", value.target_height},
                     {"depthOrLayers", value.target_depth_or_layers},
                     {"samples", value.target_samples},
                     {"usage", value.target_usage},
                 }},
      {"newFormat", value.new_format},
      {"selectedTier", value.selected_tier},
      {"matchingResourceCount", value.matching_resource_count},
      {"collidingResources", value.colliding_resources},
      {"evaluations", value.evaluations},
      {"cppSnippet", value.cpp_snippet},
  };
  if (value.note.has_value()) {
    j["note"] = value.note.value();
  }
}

[[nodiscard]] inline SuggestionResult SuggestUpgradeRule(
    std::uint64_t target_handle,
    const std::vector<TrackedResourceEntry>& all_resources,
    std::uint32_t swapchain_width,
    std::uint32_t swapchain_height) {
  const auto target_it = std::ranges::find_if(
      all_resources,
      [target_handle](const TrackedResourceEntry& entry) { return entry.handle == target_handle; });
  if (target_it == all_resources.end()) {
    throw std::runtime_error(std::format(
        "Resource {} is not in the tracked resource list.",
        formatting::FormatHandle(target_handle)));
  }

  const auto& target = *target_it;
  if (target.is_swapchain) {
    throw std::runtime_error("Swapchain back buffers are upgraded by swapchain settings, not ResourceUpgradeInfo.");
  }
  if (renodx::utils::bitwise::HasFlag(target.usage, reshade::api::resource_usage::depth_stencil)) {
    throw std::runtime_error("Depth-stencil resources cannot be upgraded with ResourceUpgradeInfo.");
  }

  const auto old_format_name = internal::FormatNameOrLookup(target.format, target.format_name);
  const auto new_format = internal::RecommendNewFormat(target.format);
  const auto new_format_name = formatting::StreamToString(new_format);

  // Pick the most discriminating single usage flag present on the target.
  reshade::api::resource_usage best_usage_include = reshade::api::resource_usage::undefined;
  {
    constexpr std::array PREFERRED_USAGE_FLAGS = {
        reshade::api::resource_usage::render_target,
        reshade::api::resource_usage::unordered_access,
        reshade::api::resource_usage::shader_resource,
    };
    std::size_t best_usage_matches = (std::numeric_limits<std::size_t>::max)();
    for (const auto candidate_flag : PREFERRED_USAGE_FLAGS) {
      if (!renodx::utils::bitwise::HasAnyFlag(target.usage, candidate_flag)) continue;
      std::size_t matches = 0u;
      for (const auto& entry : all_resources) {
        if (entry.is_swapchain) continue;
        if (entry.format == target.format && renodx::utils::bitwise::HasAnyFlag(entry.usage, candidate_flag)) {
          ++matches;
        }
      }
      if (matches < best_usage_matches) {
        best_usage_matches = matches;
        best_usage_include = candidate_flag;
      }
    }
    if (best_usage_include == reshade::api::resource_usage::undefined
        && target.usage != reshade::api::resource_usage::undefined) {
      for (const auto& entry : internal::USAGE_FLAG_NAMES) {
        if (renodx::utils::bitwise::HasAnyFlag(target.usage, entry.flag)) {
          best_usage_include = entry.flag;
          break;
        }
      }
    }
  }

  const bool has_dimensions = (target.width > 0u && target.height > 0u);
  const bool has_swapchain_dimensions = (swapchain_width > 0u && swapchain_height > 0u);
  const float target_aspect_ratio = (has_dimensions
                                         ? static_cast<float>(target.width) / static_cast<float>(target.height)
                                         : 0.0f);
  const bool matches_back_buffer_aspect =
      has_dimensions && has_swapchain_dimensions
      && std::abs(target_aspect_ratio - (static_cast<float>(swapchain_width) / static_cast<float>(swapchain_height)))
             <= DEFAULT_ASPECT_RATIO_TOLERANCE;
  const bool matches_back_buffer_dims =
      has_dimensions && has_swapchain_dimensions
      && target.width == swapchain_width
      && target.height == swapchain_height
      && target.depth_or_layers <= 1u;

  enum class RuleTier : std::uint8_t {
    OLD_FORMAT_ONLY,
    OLD_FORMAT_AND_USAGE,
    OLD_FORMAT_USAGE_AND_ASPECT_RATIO,
    OLD_FORMAT_USAGE_AND_DIMENSIONS,
  };

  struct CandidateTier {
    RuleTier kind = RuleTier::OLD_FORMAT_ONLY;
    std::string name;
    bool use_usage_include = false;
    std::vector<const TrackedResourceEntry*> matches;
  };

  const auto evaluate_tier = [&](RuleTier kind, std::string name, bool use_usage_include, const auto& predicate) {
    CandidateTier candidate = {
        .kind = kind,
        .name = std::move(name),
        .use_usage_include = use_usage_include,
    };
    for (const auto& entry : all_resources) {
      if (entry.is_swapchain) continue;
      if (entry.format != target.format) continue;
      if (use_usage_include
          && best_usage_include != reshade::api::resource_usage::undefined
          && !renodx::utils::bitwise::HasAnyFlag(entry.usage, best_usage_include)) {
        continue;
      }
      if (predicate(entry)) {
        candidate.matches.push_back(&entry);
      }
    }
    return candidate;
  };

  std::vector<CandidateTier> candidates;
  candidates.push_back(evaluate_tier(
      RuleTier::OLD_FORMAT_ONLY,
      "old_format",
      false,
      [](const TrackedResourceEntry&) { return true; }));

  const bool has_usage_filter = (best_usage_include != reshade::api::resource_usage::undefined);
  if (has_usage_filter) {
    candidates.push_back(evaluate_tier(
        RuleTier::OLD_FORMAT_AND_USAGE,
        "old_format+usage_include",
        true,
        [](const TrackedResourceEntry&) { return true; }));
  }

  if (has_dimensions) {
    const float reference_ratio = (matches_back_buffer_aspect
                                       ? (static_cast<float>(swapchain_width) / static_cast<float>(swapchain_height))
                                       : target_aspect_ratio);
    candidates.push_back(evaluate_tier(
        RuleTier::OLD_FORMAT_USAGE_AND_ASPECT_RATIO,
        (has_usage_filter ? "old_format+usage_include+aspect_ratio" : "old_format+aspect_ratio"),
        has_usage_filter,
        [reference_ratio](const TrackedResourceEntry& entry) {
          if (entry.width == 0u || entry.height == 0u) return false;
          const float entry_ratio = static_cast<float>(entry.width) / static_cast<float>(entry.height);
          return std::abs(entry_ratio - reference_ratio) <= DEFAULT_ASPECT_RATIO_TOLERANCE;
        }));
  }

  candidates.push_back(evaluate_tier(
      RuleTier::OLD_FORMAT_USAGE_AND_DIMENSIONS,
      (has_usage_filter ? "old_format+usage_include+dimensions" : "old_format+dimensions"),
      has_usage_filter,
      [&target](const TrackedResourceEntry& entry) {
        if (entry.width != target.width || entry.height != target.height) return false;
        if (target.depth_or_layers > 1u && entry.depth_or_layers != target.depth_or_layers) return false;
        return true;
      }));

  std::size_t min_matches = (std::numeric_limits<std::size_t>::max)();
  for (const auto& candidate : candidates) {
    min_matches = std::min(min_matches, candidate.matches.size());
  }

  const auto selected_it = std::ranges::find_if(
      candidates,
      [min_matches](const CandidateTier& candidate) { return candidate.matches.size() == min_matches; });
  const auto& selected = *selected_it;

  std::vector<CandidateEvaluation> evaluations;
  evaluations.reserve(candidates.size());
  for (const auto& candidate : candidates) {
    evaluations.push_back(CandidateEvaluation{
        .tier = candidate.name,
        .matching_count = candidate.matches.size(),
        .collision_count = (candidate.matches.size() > 0u ? candidate.matches.size() - 1u : 0u),
    });
  }

  std::vector<CollidingResourceInfo> colliding;
  for (const auto* match : selected.matches) {
    if (match->handle == target.handle) continue;
    if (colliding.size() >= MAX_COLLIDING_RESOURCES) break;
    colliding.push_back(CollidingResourceInfo{
        .handle = match->handle,
        .format_name = internal::FormatNameOrLookup(match->format, match->format_name),
        .width = match->width,
        .height = match->height,
        .depth_or_layers = match->depth_or_layers,
        .samples = match->samples,
        .usage = internal::FormatUsageFlags(match->usage),
    });
  }

  // Emit designated initializers in ResourceUpgradeInfo declaration order.
  std::string snippet = "renodx::mods::swapchain::resource_upgrade_infos.push_back({\n";
  snippet += std::format("    .old_format = reshade::api::format::{},\n", old_format_name);
  snippet += std::format("    .new_format = reshade::api::format::{},\n", new_format_name);
  switch (selected.kind) {
    case RuleTier::OLD_FORMAT_ONLY:
    case RuleTier::OLD_FORMAT_AND_USAGE:
      snippet += "    .ignore_size = true,\n";
      break;
    case RuleTier::OLD_FORMAT_USAGE_AND_ASPECT_RATIO:
      if (matches_back_buffer_aspect) {
        snippet += "    .aspect_ratio = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER,\n";
      } else {
        snippet += std::format("    .aspect_ratio = {}.f / {}.f,\n", target.width, target.height);
      }
      break;
    case RuleTier::OLD_FORMAT_USAGE_AND_DIMENSIONS:
      if (matches_back_buffer_dims) {
        snippet += "    .dimensions = {.width = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER, "
                   ".height = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER},\n";
      } else if (target.depth_or_layers > 1u) {
        snippet += std::format(
            "    .dimensions = {{.width = {}, .height = {}, .depth = {}}},\n",
            target.width,
            target.height,
            target.depth_or_layers);
      } else {
        snippet += std::format(
            "    .dimensions = {{.width = {}, .height = {}}},\n",
            target.width,
            target.height);
      }
      break;
  }
  if (selected.use_usage_include && best_usage_include != reshade::api::resource_usage::undefined) {
    snippet += std::format("    .usage_include = {},\n", internal::UsageIncludeCppLiteral(best_usage_include));
  }
  snippet += "});";

  std::string note;
  if (target.is_upgraded) {
    note += "Target resource is already upgraded; rule uses its original pre-upgrade format. ";
  }
  if (target.samples > 1u) {
    note += std::format(
        "Target is multisampled ({}x MSAA); ensure matching resolve targets are also upgraded or compatible. ",
        target.samples);
  }
  if (selected.matches.size() > 1u) {
    note += std::format(
        "Matches {} live resources (e.g. ping-pong or identical-purpose buffers); add .index = N if only a specific creation index should be upgraded.",
        selected.matches.size());
  }

  return SuggestionResult{
      .target_handle = target.handle,
      .target_format = old_format_name,
      .target_width = target.width,
      .target_height = target.height,
      .target_depth_or_layers = target.depth_or_layers,
      .target_samples = target.samples,
      .target_usage = internal::FormatUsageFlags(target.usage),
      .new_format = new_format_name,
      .selected_tier = selected.name,
      .matching_resource_count = selected.matches.size(),
      .colliding_resources = std::move(colliding),
      .evaluations = std::move(evaluations),
      .cpp_snippet = std::move(snippet),
      .note = (note.empty() ? std::nullopt : std::optional<std::string>(std::move(note))),
  };
}

struct ResourceSnapshot {
  std::uint32_t swapchain_width = 0u;
  std::uint32_t swapchain_height = 0u;
  std::vector<TrackedResourceEntry> resources;
};

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<std::uint64_t(std::uint32_t device_index, std::uint64_t resource_view_handle)> resolve_resource_from_view;
  std::function<ResourceSnapshot(std::uint32_t device_index)> collect_resources;
};

[[nodiscard]] inline ToolResult HandleSuggestUpgradeRuleTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.collect_resources) {
    throw std::runtime_error("The upgrade suggest tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto resource_handle = resource_handle::GetOptional(arguments, "resourceHandle");
  const auto resource_view_handle = resource_handle::GetOptional(arguments, "resourceViewHandle");

  if (!resource_handle.has_value() && !resource_view_handle.has_value()) {
    throw std::runtime_error("Either resourceHandle or resourceViewHandle is required.");
  }

  std::uint64_t target_handle = 0u;
  if (resource_handle.has_value()) {
    target_handle = resource_handle.value();
  } else {
    if (!context.resolve_resource_from_view) {
      throw std::runtime_error("The upgrade suggest tool context cannot resolve resourceViewHandle.");
    }
    target_handle = context.resolve_resource_from_view(device_index, resource_view_handle.value());
  }

  const auto snapshot = context.collect_resources(device_index);
  const auto suggestion = SuggestUpgradeRule(
      target_handle,
      snapshot.resources,
      snapshot.swapchain_width,
      snapshot.swapchain_height);

  json structured = suggestion;
  structured["deviceIndex"] = device_index;
  if (resource_view_handle.has_value()) {
    structured["resourceViewHandle"] = formatting::FormatHandle(resource_view_handle.value());
  }

  auto text = std::format(
      "Suggested '{}' upgrade rule ({} -> {}) for resource {} on device #{} (matches {} live resource{}).",
      suggestion.selected_tier,
      suggestion.target_format,
      suggestion.new_format,
      formatting::FormatHandle(suggestion.target_handle),
      device_index,
      suggestion.matching_resource_count,
      (suggestion.matching_resource_count == 1u ? "" : "s"));

  return ToolResult{
      .text = std::move(text),
      .structured_content = std::move(structured),
  };
}

}  // namespace renodx::addons::devkit::mcp::upgrade_suggest
