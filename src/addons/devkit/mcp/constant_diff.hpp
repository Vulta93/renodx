/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "shader_hash.hpp"

namespace renodx::addons::devkit::mcp::constant_diff {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr float DEFAULT_EPSILON = 1e-5f;
inline constexpr std::uint32_t DEFAULT_MAX_CHANGES = 128u;
inline constexpr std::uint32_t MAX_ALLOWED_CHANGES = 512u;

struct ReflectedVariable {
  std::string name;
  std::uint32_t offset = 0u;
  std::uint32_t size = 0u;
};

struct CapturedConstantBuffer {
  std::uint32_t slot = 0u;
  std::uint32_t space = 0u;
  std::vector<std::uint8_t> bytes;
  std::vector<ReflectedVariable> variables;
};

struct CapturedPushConstants {
  std::uint32_t layout_index = 0u;
  std::uint32_t offset_dwords = 0u;
  std::vector<std::uint32_t> values;
  std::vector<ReflectedVariable> variables = {};
};

struct CapturedDrawConstants {
  std::uint32_t device_index = 0u;
  std::size_t draw_index = 0u;
  std::vector<std::uint32_t> shader_hashes;
  std::string values_source;
  std::vector<CapturedConstantBuffer> constant_buffers;
  std::vector<CapturedPushConstants> push_constants;
};

[[nodiscard]] inline json DiffConstants(
    const CapturedDrawConstants& before,
    const CapturedDrawConstants& after,
    float epsilon,
    std::uint32_t max_changes) {
  const auto find_variable_name = [](
                                      const std::vector<ReflectedVariable>& primary,
                                      const std::vector<ReflectedVariable>& fallback,
                                      std::uint32_t byte_offset) -> std::optional<std::string_view> {
    const auto search = [byte_offset](const std::vector<ReflectedVariable>& variables) -> std::optional<std::string_view> {
      for (const auto& variable : variables) {
        if (byte_offset < variable.offset) continue;
        if (variable.size == (std::numeric_limits<std::uint32_t>::max)()) {
          return std::string_view(variable.name);
        }
        const std::uint64_t end_offset = static_cast<std::uint64_t>(variable.offset) + variable.size;
        if (static_cast<std::uint64_t>(byte_offset) < end_offset) {
          return std::string_view(variable.name);
        }
      }
      return std::nullopt;
    };
    if (const auto match = search(primary); match.has_value()) return match;
    return search(fallback);
  };

  const auto is_changed_dword = [epsilon](std::uint32_t before_bits, std::uint32_t after_bits) -> bool {
    if (before_bits == after_bits) return false;
    const float before_float = std::bit_cast<float>(before_bits);
    const float after_float = std::bit_cast<float>(after_bits);
    if (std::isfinite(before_float) && std::isfinite(after_float)
        && std::fabs(before_float - after_float) <= epsilon) {
      return false;
    }
    return true;
  };

  std::size_t total_changed_dwords = 0u;
  std::uint32_t emitted_changes = 0u;
  bool truncated = false;

  json constant_buffer_changes = json::array();
  for (const auto& cb_before : before.constant_buffers) {
    const auto cb_after_it = std::ranges::find_if(
        after.constant_buffers,
        [&cb_before](const CapturedConstantBuffer& candidate) {
          return candidate.slot == cb_before.slot && candidate.space == cb_before.space;
        });
    if (cb_after_it == after.constant_buffers.end()) continue;

    const auto& cb_after = *cb_after_it;
    const std::size_t dword_count = std::min(cb_before.bytes.size(), cb_after.bytes.size()) / sizeof(std::uint32_t);
    json changes = json::array();
    for (std::size_t dword_index = 0u; dword_index < dword_count; ++dword_index) {
      const std::size_t byte_offset_size = dword_index * sizeof(std::uint32_t);
      std::uint32_t before_bits = 0u;
      std::uint32_t after_bits = 0u;
      std::memcpy(&before_bits, cb_before.bytes.data() + byte_offset_size, sizeof(std::uint32_t));
      std::memcpy(&after_bits, cb_after.bytes.data() + byte_offset_size, sizeof(std::uint32_t));
      if (!is_changed_dword(before_bits, after_bits)) continue;

      ++total_changed_dwords;
      if (emitted_changes >= max_changes) {
        truncated = true;
        continue;
      }

      const std::uint32_t byte_offset = static_cast<std::uint32_t>(byte_offset_size);
      const float before_float = std::bit_cast<float>(before_bits);
      const float after_float = std::bit_cast<float>(after_bits);
      json entry = {
          {"dwordIndex", dword_index},
          {"byteOffset", byte_offset},
          {"beforeFloat", std::isfinite(before_float) ? json(before_float) : json(nullptr)},
          {"afterFloat", std::isfinite(after_float) ? json(after_float) : json(nullptr)},
          {"beforeUint", before_bits},
          {"afterUint", after_bits},
      };
      if (const auto variable_name = find_variable_name(cb_after.variables, cb_before.variables, byte_offset);
          variable_name.has_value()) {
        entry["variableName"] = std::string(*variable_name);
      }
      changes.push_back(std::move(entry));
      ++emitted_changes;
    }

    if (!changes.empty()) {
      constant_buffer_changes.push_back({
          {"slot", cb_before.slot},
          {"space", cb_before.space},
          {"changes", std::move(changes)},
      });
    }
  }

  json push_constant_changes = json::array();
  std::vector<bool> matched_after_push(after.push_constants.size(), false);
  for (const auto& pc_before : before.push_constants) {
    std::optional<std::size_t> match_index = std::nullopt;
    for (std::size_t idx = 0u; idx < after.push_constants.size(); ++idx) {
      if (matched_after_push[idx]) continue;
      if (after.push_constants[idx].layout_index == pc_before.layout_index
          && after.push_constants[idx].offset_dwords == pc_before.offset_dwords) {
        match_index = idx;
        matched_after_push[idx] = true;
        break;
      }
    }
    if (!match_index.has_value()) continue;

    const auto& pc_after = after.push_constants[*match_index];
    const std::size_t dword_count = std::min(pc_before.values.size(), pc_after.values.size());
    json changes = json::array();
    for (std::size_t rel_index = 0u; rel_index < dword_count; ++rel_index) {
      const std::uint32_t before_bits = pc_before.values[rel_index];
      const std::uint32_t after_bits = pc_after.values[rel_index];
      if (!is_changed_dword(before_bits, after_bits)) continue;

      ++total_changed_dwords;
      if (emitted_changes >= max_changes) {
        truncated = true;
        continue;
      }

      const std::uint32_t abs_dword = pc_before.offset_dwords + static_cast<std::uint32_t>(rel_index);
      const std::uint32_t byte_offset = abs_dword * static_cast<std::uint32_t>(sizeof(std::uint32_t));
      const float before_float = std::bit_cast<float>(before_bits);
      const float after_float = std::bit_cast<float>(after_bits);
      json entry = {
          {"dwordIndex", abs_dword},
          {"relativeDwordIndex", rel_index},
          {"byteOffset", byte_offset},
          {"beforeFloat", std::isfinite(before_float) ? json(before_float) : json(nullptr)},
          {"afterFloat", std::isfinite(after_float) ? json(after_float) : json(nullptr)},
          {"beforeUint", before_bits},
          {"afterUint", after_bits},
      };
      if (const auto variable_name = find_variable_name(pc_after.variables, pc_before.variables, byte_offset);
          variable_name.has_value()) {
        entry["variableName"] = std::string(*variable_name);
      }
      changes.push_back(std::move(entry));
      ++emitted_changes;
    }

    if (!changes.empty()) {
      push_constant_changes.push_back({
          {"layoutIndex", pc_before.layout_index},
          {"offsetDwords", pc_before.offset_dwords},
          {"changes", std::move(changes)},
      });
    }
  }

  return json{
      {"beforeDrawIndex", before.draw_index},
      {"afterDrawIndex", after.draw_index},
      {"valuesSourceBefore", before.values_source},
      {"valuesSourceAfter", after.values_source},
      {"totalChangedDwords", total_changed_dwords},
      {"truncated", truncated},
      {"constantBufferChanges", std::move(constant_buffer_changes)},
      {"pushConstantChanges", std::move(push_constant_changes)},
  };
}

struct BaselineEntrySummary {
  std::uint32_t device_index = 0u;
  std::string label;
  std::size_t draw_index = 0u;
  std::vector<std::uint32_t> shader_hashes;
  std::string values_source;
  std::size_t constant_buffer_count = 0u;
  std::size_t push_constant_count = 0u;
};

struct BaselineStore {
  std::shared_mutex mutex;
  std::unordered_map<std::string, CapturedDrawConstants> baselines;

  [[nodiscard]] static std::string MakeKey(std::uint32_t device_index, std::string_view label) {
    return std::format("{}:{}", device_index, label);
  }

  void Save(std::string_view label, const CapturedDrawConstants& snapshot) {
    const std::string key = MakeKey(snapshot.device_index, label);
    const std::unique_lock lock(mutex);
    baselines.insert_or_assign(key, snapshot);
  }

  [[nodiscard]] std::optional<CapturedDrawConstants> Find(std::uint32_t device_index, std::string_view label) {
    const std::string key = MakeKey(device_index, label);
    const std::shared_lock lock(mutex);
    const auto it = baselines.find(key);
    if (it == baselines.end()) return std::nullopt;
    return it->second;
  }

  [[nodiscard]] bool Remove(std::uint32_t device_index, std::string_view label, std::size_t* remaining_out) {
    const std::string key = MakeKey(device_index, label);
    const std::unique_lock lock(mutex);
    const bool removed = baselines.erase(key) > 0u;
    if (remaining_out != nullptr) {
      *remaining_out = baselines.size();
    }
    return removed;
  }

  [[nodiscard]] std::vector<BaselineEntrySummary> List(std::optional<std::uint32_t> device_filter) {
    std::vector<BaselineEntrySummary> result;
    const std::shared_lock lock(mutex);
    result.reserve(baselines.size());
    for (const auto& [key, entry] : baselines) {
      if (device_filter.has_value() && entry.device_index != *device_filter) continue;
      const auto colon_pos = key.find(':');
      const std::string label = (colon_pos == std::string::npos) ? key : key.substr(colon_pos + 1u);
      result.push_back(BaselineEntrySummary{
          .device_index = entry.device_index,
          .label = label,
          .draw_index = entry.draw_index,
          .shader_hashes = entry.shader_hashes,
          .values_source = entry.values_source,
          .constant_buffer_count = entry.constant_buffers.size(),
          .push_constant_count = entry.push_constants.size(),
      });
    }
    std::ranges::sort(result, [](const BaselineEntrySummary& lhs, const BaselineEntrySummary& rhs) {
      if (lhs.device_index != rhs.device_index) return lhs.device_index < rhs.device_index;
      return lhs.label < rhs.label;
    });
    return result;
  }
};

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<CapturedDrawConstants(
      std::uint32_t device_index,
      std::optional<std::size_t> draw_index,
      std::optional<std::uint32_t> shader_hash)>
      capture_draw_constants;
  BaselineStore* baseline_store = nullptr;
};

[[nodiscard]] inline ToolResult HandleDiffDrawConstantsTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.capture_draw_constants || context.baseline_store == nullptr) {
    throw std::runtime_error("The constant diff tool context is not configured.");
  }

  const std::string action = mcp_arguments::GetOptional<std::string>(arguments, "action").value_or("diff");
  const std::string label = mcp_arguments::GetOptional<std::string>(arguments, "label").value_or("default");
  if (label.empty()) {
    throw std::runtime_error("label must not be empty.");
  }

  const auto format_hashes = [](const std::vector<std::uint32_t>& hashes) {
    json arr = json::array();
    for (const auto hash : hashes) {
      arr.push_back(formatting::FormatShaderHash(hash));
    }
    return arr;
  };

  if (action == "list") {
    std::optional<std::uint32_t> device_filter = std::nullopt;
    if (const auto* dev_val = mcp_arguments::FindValue(arguments, "deviceIndex");
        dev_val != nullptr && !dev_val->is_null()) {
      device_filter = context.resolve_device_index(arguments);
    }
    const auto entries = context.baseline_store->List(device_filter);
    json baselines_json = json::array();
    for (const auto& entry : entries) {
      baselines_json.push_back({
          {"deviceIndex", entry.device_index},
          {"label", entry.label},
          {"drawIndex", entry.draw_index},
          {"shaderHashes", format_hashes(entry.shader_hashes)},
          {"valuesSource", entry.values_source},
          {"constantBufferCount", entry.constant_buffer_count},
          {"pushConstantCount", entry.push_constant_count},
      });
    }
    return ToolResult{
        .text = std::format("Found {} saved constant baseline(s).", entries.size()),
        .structured_content = json{
            {"action", "list"},
            {"count", entries.size()},
            {"baselines", std::move(baselines_json)},
        },
    };
  }

  if (action == "clear") {
    const auto device_index = context.resolve_device_index(arguments);
    std::size_t remaining = 0u;
    const bool removed = context.baseline_store->Remove(device_index, label, &remaining);
    return ToolResult{
        .text = removed
                    ? std::format("Cleared constant baseline '{}' for device #{}.", label, device_index)
                    : std::format("No constant baseline '{}' was present for device #{}.", label, device_index),
        .structured_content = json{
            {"deviceIndex", device_index},
            {"action", "clear"},
            {"label", label},
            {"removed", removed},
            {"remainingCount", remaining},
        },
    };
  }

  const auto draw_index = mcp_arguments::GetOptional<std::size_t>(arguments, "drawIndex");
  const auto parsed_shader_hash = shader_hash::GetOptional(arguments, "shaderHash");
  const auto other_draw_index = mcp_arguments::GetOptional<std::size_t>(arguments, "otherDrawIndex");

  if (action == "capture") {
    if (other_draw_index.has_value()) {
      throw std::runtime_error("otherDrawIndex is only valid with action \"diff\".");
    }
    if (!draw_index.has_value() && !parsed_shader_hash.has_value()) {
      throw std::runtime_error("Specify drawIndex or shaderHash when capturing a baseline.");
    }
    const auto device_index = context.resolve_device_index(arguments);
    const auto captured = context.capture_draw_constants(device_index, draw_index, parsed_shader_hash);
    context.baseline_store->Save(label, captured);

    return ToolResult{
        .text = std::format(
            "Captured baseline '{}' from draw #{} on device #{} ({} constant buffer(s), {} push constant range(s), source {}).",
            label,
            captured.draw_index,
            device_index,
            captured.constant_buffers.size(),
            captured.push_constants.size(),
            captured.values_source),
        .structured_content = json{
            {"deviceIndex", device_index},
            {"action", "capture"},
            {"label", label},
            {"drawIndex", captured.draw_index},
            {"shaderHashes", format_hashes(captured.shader_hashes)},
            {"valuesSource", captured.values_source},
            {"constantBufferCount", captured.constant_buffers.size()},
            {"pushConstantCount", captured.push_constants.size()},
        },
    };
  }

  if (action != "diff") {
    throw std::runtime_error(std::format("Unknown action '{}'. Expected one of: diff, capture, list, clear.", action));
  }

  float epsilon = DEFAULT_EPSILON;
  if (const auto* eps_val = mcp_arguments::FindValue(arguments, "epsilon");
      eps_val != nullptr && !eps_val->is_null()) {
    if (!eps_val->is_number()) {
      throw std::runtime_error("epsilon must be a number.");
    }
    const double parsed = eps_val->get<double>();
    if (!std::isfinite(parsed) || parsed < 0.0) {
      throw std::runtime_error("epsilon must be a finite non-negative number.");
    }
    epsilon = static_cast<float>(parsed);
  }
  const auto max_changes = mcp_arguments::ValidateRange(
      "maxChanges",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "maxChanges").value_or(DEFAULT_MAX_CHANGES),
      1u,
      MAX_ALLOWED_CHANGES);

  const auto device_index = context.resolve_device_index(arguments);

  CapturedDrawConstants before;
  CapturedDrawConstants after;
  bool used_baseline = false;

  if (other_draw_index.has_value()) {
    if (!draw_index.has_value() && !parsed_shader_hash.has_value()) {
      throw std::runtime_error("Specify drawIndex or shaderHash along with otherDrawIndex.");
    }
    before = context.capture_draw_constants(device_index, draw_index, parsed_shader_hash);
    after = context.capture_draw_constants(device_index, other_draw_index, std::nullopt);
  } else {
    const auto saved = context.baseline_store->Find(device_index, label);
    if (!saved.has_value()) {
      throw std::runtime_error(std::format(
          "No baseline '{}' is saved for device #{}. Capture one first with action \"capture\" or pass otherDrawIndex.",
          label,
          device_index));
    }
    before = *saved;
    used_baseline = true;

    if (draw_index.has_value() || parsed_shader_hash.has_value()) {
      after = context.capture_draw_constants(device_index, draw_index, parsed_shader_hash);
    } else if (!before.shader_hashes.empty()) {
      after = context.capture_draw_constants(device_index, std::nullopt, before.shader_hashes.front());
    } else {
      throw std::runtime_error("Specify drawIndex or shaderHash to select the draw to diff against the baseline.");
    }
  }

  json diff = DiffConstants(before, after, epsilon, max_changes);
  diff["deviceIndex"] = device_index;
  diff["action"] = "diff";
  if (used_baseline) {
    diff["label"] = label;
  }
  diff["epsilon"] = epsilon;
  diff["maxChanges"] = max_changes;
  diff["beforeShaderHashes"] = format_hashes(before.shader_hashes);
  diff["afterShaderHashes"] = format_hashes(after.shader_hashes);

  const auto total_changed = diff["totalChangedDwords"].get<std::size_t>();
  const bool truncated = diff["truncated"].get<bool>();
  return ToolResult{
      .text = std::format(
          "Diffed draw #{} vs #{} on device #{}: {} changed dword(s){}.",
          before.draw_index,
          after.draw_index,
          device_index,
          total_changed,
          truncated ? " (truncated)" : ""),
      .structured_content = std::move(diff),
  };
}

}  // namespace renodx::addons::devkit::mcp::constant_diff
