/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../../../utils/settings.hpp"

namespace renodx::addons::devkit::mcp::mod_settings {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

namespace internal {

[[nodiscard]] inline std::string ToLowerAscii(std::string_view value) {
  std::string lowered;
  lowered.reserve(value.size());
  for (const auto character : value) {
    lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
  }
  return lowered;
}

[[nodiscard]] inline bool EqualsInsensitive(std::string_view left, std::string_view right) {
  return ToLowerAscii(left) == ToLowerAscii(right);
}

[[nodiscard]] inline bool ContainsInsensitive(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) return true;
  return ToLowerAscii(haystack).find(ToLowerAscii(needle)) != std::string::npos;
}

[[nodiscard]] inline renodx::utils::settings::internal::SharedRegistry* GetSharedRegistry() {
  static std::mutex open_mutex;
  const std::scoped_lock open_lock(open_mutex);
  if (renodx::utils::settings::internal::shared_registry.data == nullptr) {
    renodx::utils::settings::internal::shared_registry.RegisterModule();
  }
  return renodx::utils::settings::internal::shared_registry.data;
}

[[nodiscard]] inline std::string_view SettingValueTypeToString(int value_type) {
  using SettingValueType = renodx::utils::settings::SettingValueType;
  switch (static_cast<SettingValueType>(value_type)) {
    case SettingValueType::FLOAT:
      return "float";
    case SettingValueType::INTEGER:
      return "integer";
    case SettingValueType::BOOLEAN:
      return "boolean";
    case SettingValueType::BUTTON:
      return "button";
    case SettingValueType::LABEL:
      return "label";
    case SettingValueType::BULLET:
      return "bullet";
    case SettingValueType::TEXT:
      return "text";
    case SettingValueType::TEXT_NOWRAP:
      return "text_nowrap";
    case SettingValueType::CUSTOM:
      return "custom";
    case SettingValueType::INPUT_TEXT:
      return "input_text";
    default:
      return "unknown";
  }
}

[[nodiscard]] inline bool IsReadOnlySettingType(int value_type) {
  using SettingValueType = renodx::utils::settings::SettingValueType;
  switch (static_cast<SettingValueType>(value_type)) {
    case SettingValueType::LABEL:
    case SettingValueType::BULLET:
    case SettingValueType::TEXT:
    case SettingValueType::TEXT_NOWRAP:
    case SettingValueType::CUSTOM:
      return true;
    default:
      return false;
  }
}

struct CopiedModInfo {
  int preset_index = 0;
  bool use_presets = true;
  std::vector<std::string> preset_names;
  std::string global_name;
  std::string overlay_title;
};

struct CopiedSetting {
  std::string key;
  std::string label;
  std::string section;
  std::string group;
  std::string tooltip;
  std::string format;
  std::string value_as_string;
  std::string default_text;
  std::vector<std::string> labels;
  int value_type = 0;
  float value = 0.f;
  float default_value = 0.f;
  float min = 0.f;
  float max = 0.f;
  bool can_reset = false;
  bool is_global = false;
  bool is_enabled = true;
  bool is_visible = true;
};

struct ModSnapshot {
  CopiedModInfo info;
  std::vector<CopiedSetting> settings;
};

[[nodiscard]] inline std::string SafeString(const char* text) {
  return text != nullptr ? std::string(text) : std::string();
}

[[nodiscard]] inline ModSnapshot CollectModSnapshot(
    const renodx::utils::settings::internal::RegisteredMod& mod) {
  if (mod.list_settings == nullptr) {
    throw std::runtime_error("Registered mod does not expose a settings listing callback.");
  }

  ModSnapshot snapshot;
  const auto visit_mod_info = [](const renodx::utils::settings::internal::ModPresetInfoC* info, void* user_data) {
    if (info == nullptr || user_data == nullptr) return;
    auto* target = static_cast<ModSnapshot*>(user_data);
    target->info.preset_index = info->preset_index;
    target->info.use_presets = info->use_presets;
    target->info.global_name = SafeString(info->global_name);
    target->info.overlay_title = SafeString(info->overlay_title);
    target->info.preset_names.clear();
    if (info->preset_names != nullptr) {
      target->info.preset_names.reserve(info->preset_names_count);
      for (size_t i = 0u; i < info->preset_names_count; ++i) {
        target->info.preset_names.push_back(SafeString(info->preset_names[i]));
      }
    }
  };
  const auto visit_setting = [](const renodx::utils::settings::internal::SettingDescriptorC* desc, void* user_data) {
    if (desc == nullptr || user_data == nullptr) return;
    auto* target = static_cast<ModSnapshot*>(user_data);
    CopiedSetting setting = {
        .key = SafeString(desc->key),
        .label = SafeString(desc->label),
        .section = SafeString(desc->section),
        .group = SafeString(desc->group),
        .tooltip = SafeString(desc->tooltip),
        .format = SafeString(desc->format),
        .value_as_string = SafeString(desc->value_as_string),
        .default_text = SafeString(desc->default_text),
        .labels = {},
        .value_type = desc->value_type,
        .value = desc->value,
        .default_value = desc->default_value,
        .min = desc->min,
        .max = desc->max,
        .can_reset = desc->can_reset,
        .is_global = desc->is_global,
        .is_enabled = desc->is_enabled,
        .is_visible = desc->is_visible,
    };
    if (desc->labels != nullptr) {
      setting.labels.reserve(desc->labels_count);
      for (size_t i = 0u; i < desc->labels_count; ++i) {
        setting.labels.push_back(SafeString(desc->labels[i]));
      }
    }
    target->settings.push_back(std::move(setting));
  };

  if (!mod.list_settings(mod.ctx, visit_mod_info, visit_setting, &snapshot)) {
    throw std::runtime_error(std::format("Failed to read settings from mod '{}'.", std::string(mod.name)));
  }
  return snapshot;
}

[[nodiscard]] inline std::optional<std::string> GetPresetName(const CopiedModInfo& info, int index) {
  if (index < 0 || static_cast<size_t>(index) >= info.preset_names.size()) {
    return std::nullopt;
  }
  return info.preset_names[static_cast<size_t>(index)];
}

[[nodiscard]] inline json SettingToJson(const CopiedSetting& setting) {
  using SettingValueType = renodx::utils::settings::SettingValueType;
  const auto value_type = static_cast<SettingValueType>(setting.value_type);

  json entry = {
      {"key", setting.key},
      {"label", setting.label},
      {"section", setting.section},
      {"group", setting.group},
      {"type", SettingValueTypeToString(setting.value_type)},
      {"canReset", setting.can_reset},
      {"isGlobal", setting.is_global},
      {"isEnabled", setting.is_enabled},
      {"isVisible", setting.is_visible},
  };

  if (!setting.tooltip.empty()) {
    entry["tooltip"] = setting.tooltip;
  }
  if (!setting.labels.empty()) {
    entry["labels"] = setting.labels;
  }

  switch (value_type) {
    case SettingValueType::FLOAT:
      entry["value"] = setting.value;
      entry["defaultValue"] = setting.default_value;
      entry["min"] = setting.min;
      entry["max"] = setting.max;
      entry["format"] = setting.format;
      break;
    case SettingValueType::INTEGER: {
      const int int_value = static_cast<int>(setting.value);
      entry["value"] = int_value;
      entry["defaultValue"] = static_cast<int>(setting.default_value);
      entry["min"] = static_cast<int>(setting.min);
      entry["max"] = static_cast<int>(setting.max);
      if (int_value >= 0 && static_cast<size_t>(int_value) < setting.labels.size()) {
        entry["valueLabel"] = setting.labels[static_cast<size_t>(int_value)];
      }
      break;
    }
    case SettingValueType::BOOLEAN: {
      const int bool_int = (setting.value != 0.f) ? 1 : 0;
      entry["value"] = bool_int;
      entry["defaultValue"] = (setting.default_value != 0.f) ? 1 : 0;
      entry["min"] = 0;
      entry["max"] = 1;
      if (static_cast<size_t>(bool_int) < setting.labels.size()) {
        entry["valueLabel"] = setting.labels[static_cast<size_t>(bool_int)];
      } else {
        entry["valueLabel"] = (bool_int == 0) ? "Off" : "On";
      }
      break;
    }
    case SettingValueType::INPUT_TEXT:
      entry["textValue"] = setting.value_as_string;
      entry["defaultText"] = setting.default_text;
      break;
    default:
      break;
  }
  return entry;
}

[[nodiscard]] inline std::string FormatAvailableMods(
    const renodx::utils::cross_addon::vector<renodx::utils::settings::internal::RegisteredMod>& mods) {
  std::string result;
  for (size_t i = 0u; i < mods.size(); ++i) {
    if (i > 0u) {
      result += ", ";
    }
    result += std::format("'{}' ({})", std::string_view(mods[i].name), std::string_view(mods[i].overlay_title));
  }
  return result;
}

[[nodiscard]] inline size_t FindTargetModIndex(
    const renodx::utils::cross_addon::vector<renodx::utils::settings::internal::RegisteredMod>& mods,
    const std::optional<std::string>& mod_filter) {
  if (mods.empty()) {
    throw std::runtime_error("No RenoDX mods with settings are currently registered.");
  }

  if (!mod_filter.has_value() || mod_filter->empty()) {
    if (mods.size() == 1u) return 0u;
    throw std::runtime_error(std::format(
        "Multiple mods are registered ({}); pass 'mod' to select one.",
        FormatAvailableMods(mods)));
  }

  std::vector<size_t> exact_matches;
  std::vector<size_t> substring_matches;
  for (size_t i = 0u; i < mods.size(); ++i) {
    const std::string_view name(mods[i].name);
    const std::string_view overlay_title(mods[i].overlay_title);
    if (EqualsInsensitive(name, *mod_filter) || EqualsInsensitive(overlay_title, *mod_filter)) {
      exact_matches.push_back(i);
    } else if (ContainsInsensitive(name, *mod_filter) || ContainsInsensitive(overlay_title, *mod_filter)) {
      substring_matches.push_back(i);
    }
  }

  const auto& matches = !exact_matches.empty() ? exact_matches : substring_matches;
  if (matches.empty()) {
    throw std::runtime_error(std::format(
        "No registered mod matched '{}'. Available mods: {}.",
        *mod_filter,
        FormatAvailableMods(mods)));
  }
  if (matches.size() > 1u) {
    throw std::runtime_error(std::format(
        "Mod filter '{}' matched multiple registered mods. Available mods: {}.",
        *mod_filter,
        FormatAvailableMods(mods)));
  }
  return matches.front();
}

[[nodiscard]] inline const CopiedSetting* FindSettingByKey(const ModSnapshot& snapshot, std::string_view key) {
  for (const auto& setting : snapshot.settings) {
    if (setting.key == key) return &setting;
  }
  return nullptr;
}

}  // namespace internal

[[nodiscard]] inline ToolResult HandleListModSettingsTool(const json& arguments) {
  const auto mod_filter = mcp_arguments::GetOptional<std::string>(arguments, "mod");
  const auto section_filter = mcp_arguments::GetOptional<std::string>(arguments, "section");
  const auto query_filter = mcp_arguments::GetOptional<std::string>(arguments, "query");
  const bool include_read_only = mcp_arguments::GetOptional<bool>(arguments, "includeReadOnly").value_or(false);

  auto* registry = internal::GetSharedRegistry();
  if (registry == nullptr) {
    throw std::runtime_error("Cross-addon settings registry is unavailable.");
  }

  json mods_json = json::array();
  std::size_t total_matched_settings = 0u;

  {
    const std::shared_lock lock(registry->mutex);
    for (const auto& mod : registry->mods) {
      const std::string mod_name(mod.name);
      const std::string mod_overlay_title(mod.overlay_title);
      if (mod_filter.has_value() && !mod_filter->empty()) {
        if (!internal::ContainsInsensitive(mod_name, *mod_filter)
            && !internal::ContainsInsensitive(mod_overlay_title, *mod_filter)) {
          continue;
        }
      }

      const auto snapshot = internal::CollectModSnapshot(mod);
      json settings_json = json::array();
      for (const auto& setting : snapshot.settings) {
        if (!include_read_only && internal::IsReadOnlySettingType(setting.value_type)) {
          continue;
        }
        if (section_filter.has_value() && !internal::EqualsInsensitive(setting.section, *section_filter)) {
          continue;
        }
        if (query_filter.has_value() && !query_filter->empty()) {
          if (!internal::ContainsInsensitive(setting.key, *query_filter)
              && !internal::ContainsInsensitive(setting.label, *query_filter)) {
            continue;
          }
        }
        settings_json.push_back(internal::SettingToJson(setting));
      }

      total_matched_settings += settings_json.size();

      json mod_entry = {
          {"name", mod_name},
          {"overlayTitle", snapshot.info.overlay_title.empty() ? mod_overlay_title : snapshot.info.overlay_title},
          {"globalName", snapshot.info.global_name},
          {"usePresets", snapshot.info.use_presets},
          {"presetIndex", snapshot.info.preset_index},
          {"presetNames", snapshot.info.preset_names},
          {"totalSettings", snapshot.settings.size()},
          {"matchedSettings", settings_json.size()},
          {"settings", std::move(settings_json)},
      };
      if (const auto preset_name = internal::GetPresetName(snapshot.info, snapshot.info.preset_index); preset_name.has_value()) {
        mod_entry["presetName"] = *preset_name;
      }
      mods_json.push_back(std::move(mod_entry));
    }
  }

  if (mods_json.empty()) {
    const std::string text = mod_filter.has_value() && !mod_filter->empty()
                                 ? std::format("No registered RenoDX mods matched '{}'.", *mod_filter)
                                 : "No RenoDX mods with settings are currently registered.";
    return ToolResult{
        .text = text,
        .structured_content = json{
            {"modCount", 0},
            {"mods", std::move(mods_json)},
        },
    };
  }

  return ToolResult{
      .text = std::format(
          "Listed {} setting(s) across {} registered RenoDX mod(s).",
          total_matched_settings,
          mods_json.size()),
      .structured_content = json{
          {"modCount", mods_json.size()},
          {"mods", std::move(mods_json)},
      },
  };
}

[[nodiscard]] inline ToolResult HandleSetModSettingTool(const json& arguments) {
  const auto mod_filter = mcp_arguments::GetOptional<std::string>(arguments, "mod");
  const bool save = mcp_arguments::GetOptional<bool>(arguments, "save").value_or(false);
  const auto preset_index = mcp_arguments::GetOptional<int>(arguments, "presetIndex");
  const auto reset = mcp_arguments::GetOptional<bool>(arguments, "reset");
  const bool reset_global = mcp_arguments::GetOptional<bool>(arguments, "resetGlobal").value_or(false);
  const auto key = mcp_arguments::GetOptional<std::string>(arguments, "key");
  const auto text_value = mcp_arguments::GetOptional<std::string>(arguments, "textValue");
  const auto trigger = mcp_arguments::GetOptional<bool>(arguments, "trigger");

  std::optional<float> numeric_value = std::nullopt;
  if (const auto* value_arg = mcp_arguments::FindValue(arguments, "value");
      value_arg != nullptr && !value_arg->is_null()) {
    if (!value_arg->is_number()) {
      throw std::runtime_error("value must be a number.");
    }
    const double parsed = value_arg->get<double>();
    if (!std::isfinite(parsed)) {
      throw std::runtime_error("value must be finite.");
    }
    numeric_value = static_cast<float>(parsed);
  }

  if (reset.has_value() && !reset.value()) {
    throw std::runtime_error("reset must be true when resetting settings.");
  }
  if (trigger.has_value() && !trigger.value()) {
    throw std::runtime_error("trigger must be true when triggering a button setting.");
  }

  const int operation_count = static_cast<int>(preset_index.has_value())
                              + static_cast<int>(reset.has_value())
                              + static_cast<int>(key.has_value());
  if (operation_count == 0) {
    throw std::runtime_error("Specify one of presetIndex, reset: true, or key.");
  }
  if (operation_count > 1) {
    throw std::runtime_error("presetIndex, reset, and key cannot be combined in one call.");
  }

  if (key.has_value()) {
    if (key->empty()) {
      throw std::runtime_error("key must not be empty.");
    }
    const int payload_count = static_cast<int>(numeric_value.has_value())
                              + static_cast<int>(text_value.has_value())
                              + static_cast<int>(trigger.has_value());
    if (payload_count != 1) {
      throw std::runtime_error("When key is provided, specify exactly one of value, textValue, or trigger: true.");
    }
  }

  auto* registry = internal::GetSharedRegistry();
  if (registry == nullptr) {
    throw std::runtime_error("Cross-addon settings registry is unavailable.");
  }

  const std::shared_lock lock(registry->mutex);
  const size_t mod_index = internal::FindTargetModIndex(registry->mods, mod_filter);
  const auto& mod = registry->mods[mod_index];
  const std::string mod_name(mod.name);
  const std::string mod_overlay_title(mod.overlay_title);
  const auto before = internal::CollectModSnapshot(mod);
  const std::string effective_overlay_title =
      before.info.overlay_title.empty() ? mod_overlay_title : before.info.overlay_title;

  std::array<char, 512> error_buffer = {};

  if (preset_index.has_value()) {
    if (mod.set_preset == nullptr) {
      throw std::runtime_error(std::format("Mod '{}' does not support preset switching.", mod_name));
    }
    if (!mod.set_preset(mod.ctx, *preset_index, error_buffer.data(), error_buffer.size())) {
      throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to switch preset.");
    }
    const auto after = internal::CollectModSnapshot(mod);
    json structured = {
        {"mod", mod_name},
        {"overlayTitle", effective_overlay_title},
        {"action", "set_preset"},
        {"previousPresetIndex", before.info.preset_index},
        {"presetIndex", after.info.preset_index},
    };
    if (const auto preset_name = internal::GetPresetName(after.info, after.info.preset_index); preset_name.has_value()) {
      structured["presetName"] = *preset_name;
    }
    return ToolResult{
        .text = std::format(
            "Switched '{}' preset from {} to {}.",
            mod_name,
            before.info.preset_index,
            after.info.preset_index),
        .structured_content = std::move(structured),
    };
  }

  if (reset.has_value()) {
    if (mod.reset_settings == nullptr) {
      throw std::runtime_error(std::format("Mod '{}' does not support resetting settings.", mod_name));
    }
    if (!mod.reset_settings(mod.ctx, reset_global, save, error_buffer.data(), error_buffer.size())) {
      throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to reset settings.");
    }
    const auto after = internal::CollectModSnapshot(mod);
    return ToolResult{
        .text = std::format("Reset settings for '{}' (resetGlobal: {}, saved: {}).", mod_name, reset_global, save),
        .structured_content = json{
            {"mod", mod_name},
            {"overlayTitle", effective_overlay_title},
            {"action", "reset"},
            {"resetGlobal", reset_global},
            {"saved", save},
            {"presetIndex", after.info.preset_index},
        },
    };
  }

  const auto* before_setting = internal::FindSettingByKey(before, *key);
  if (before_setting == nullptr) {
    throw std::runtime_error(std::format("Setting '{}' was not found in mod '{}'.", *key, mod_name));
  }

  if (numeric_value.has_value()) {
    if (mod.set_numeric == nullptr) {
      throw std::runtime_error(std::format("Mod '{}' does not support numeric setting updates.", mod_name));
    }
    if (!mod.set_numeric(mod.ctx, key->c_str(), *numeric_value, save, error_buffer.data(), error_buffer.size())) {
      throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to update numeric setting.");
    }
    const auto after = internal::CollectModSnapshot(mod);
    const auto* after_setting = internal::FindSettingByKey(after, *key);
    if (after_setting == nullptr) {
      throw std::runtime_error(std::format("Setting '{}' disappeared after update.", *key));
    }
    json structured = internal::SettingToJson(*after_setting);
    structured["mod"] = mod_name;
    structured["overlayTitle"] = effective_overlay_title;
    structured["action"] = "set_value";
    structured["saved"] = save;
    structured["previousValue"] = internal::SettingToJson(*before_setting).at("value");
    return ToolResult{
        .text = std::format("Updated '{}' on '{}' (saved: {}).", *key, mod_name, save),
        .structured_content = std::move(structured),
    };
  }

  if (text_value.has_value()) {
    if (mod.set_text == nullptr) {
      throw std::runtime_error(std::format("Mod '{}' does not support text setting updates.", mod_name));
    }
    if (!mod.set_text(mod.ctx, key->c_str(), text_value->c_str(), save, error_buffer.data(), error_buffer.size())) {
      throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to update text setting.");
    }
    const auto after = internal::CollectModSnapshot(mod);
    const auto* after_setting = internal::FindSettingByKey(after, *key);
    if (after_setting == nullptr) {
      throw std::runtime_error(std::format("Setting '{}' disappeared after update.", *key));
    }
    json structured = internal::SettingToJson(*after_setting);
    structured["mod"] = mod_name;
    structured["overlayTitle"] = effective_overlay_title;
    structured["action"] = "set_text";
    structured["saved"] = save;
    structured["previousTextValue"] = before_setting->value_as_string;
    return ToolResult{
        .text = std::format("Updated text setting '{}' on '{}' (saved: {}).", *key, mod_name, save),
        .structured_content = std::move(structured),
    };
  }

  if (mod.trigger_button == nullptr) {
    throw std::runtime_error(std::format("Mod '{}' does not support triggering buttons.", mod_name));
  }
  if (!mod.trigger_button(mod.ctx, key->c_str(), error_buffer.data(), error_buffer.size())) {
    throw std::runtime_error(error_buffer[0] != '\0' ? error_buffer.data() : "Failed to trigger button setting.");
  }
  return ToolResult{
      .text = std::format("Triggered button '{}' on '{}'.", *key, mod_name),
      .structured_content = json{
          {"mod", mod_name},
          {"overlayTitle", effective_overlay_title},
          {"action", "trigger_button"},
          {"key", *key},
          {"type", "button"},
          {"triggered", true},
      },
  };
}

}  // namespace renodx::addons::devkit::mcp::mod_settings
