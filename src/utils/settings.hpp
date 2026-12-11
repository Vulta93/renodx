#pragma once

#define ImTextureID ImU64

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <deps/imgui/imgui.h>
#include <frozen/map.h>
#include <include/reshade.hpp>

#include "./bitwise.hpp"
#include "./cross_addon.hpp"
#include "./icons.hpp"
#include "./mutex.hpp"
#include "./settings/segmentedbuttons.hpp"

namespace renodx::utils::settings {

extern "C" __declspec(dllexport) const char* const NAME;

template <typename T = float>
using SettingChangeCallback = std::conditional_t<
    std::is_same_v<std::remove_cv_t<std::remove_reference_t<T>>, std::string>
        || std::is_same_v<std::remove_cv_t<std::remove_reference_t<T>>, std::string_view>
        || std::is_same_v<std::remove_cv_t<std::remove_reference_t<T>>, const char*>,
    std::function<void(std::string_view previous, std::string_view current)>,
    std::function<void(T previous, T current)>>;

enum class SettingStyle : uint8_t {
  DEFAULT = 0,
  SEGMENTED = 1 << 0,
  MULTILINE = 1 << 1,
};

constexpr SettingStyle operator|(SettingStyle lhs, SettingStyle rhs) {
  return static_cast<SettingStyle>(
      static_cast<uint8_t>(lhs) | static_cast<uint8_t>(rhs));
}

constexpr SettingStyle operator&(SettingStyle lhs, SettingStyle rhs) {
  return static_cast<SettingStyle>(
      static_cast<uint8_t>(lhs) & static_cast<uint8_t>(rhs));
}

static bool use_presets = true;
static SettingStyle preset_style = SettingStyle::DEFAULT;
static bool open_sections_by_default = true;
static std::vector<std::string> default_open_sections;
static std::string overlay_title = NAME;
static std::string global_name = "renodx";
static int preset_index = 1;
static std::vector<std::string> preset_strings = {
    "Off",
    "Preset #1",
    "Preset #2",
    "Preset #3",
};
static const std::vector<std::string> BOOLEAN_STRINGS = {
    "Off",
    "On",
};

static std::vector<std::function<void()>> on_preset_off_callbacks;
static std::vector<std::function<void()>> on_preset_changed_callbacks;

static ImVec4 ImVec4FromHex(uint32_t hex) {
  return {
      static_cast<float>((hex >> (8 * 2)) & 0xFF) / 255.f,
      static_cast<float>((hex >> (8 * 1)) & 0xFF) / 255.f,
      static_cast<float>((hex >> (8 * 0)) & 0xFF) / 255.f,
      1.f,
  };
};

enum class SettingValueType : uint8_t {
  FLOAT = 0,
  INTEGER = 1,
  BOOLEAN = 2,
  BUTTON = 3,
  LABEL = 4,
  BULLET = 5,
  TEXT = 6,
  TEXT_NOWRAP = 7,
  CUSTOM = 8,
  INPUT_TEXT = 9,
};

struct Setting {
  std::string key;
  float* binding = nullptr;
  char* text_binding = nullptr;
  size_t text_binding_size = 0;
  SettingValueType value_type = SettingValueType::FLOAT;
  float default_value = 0.f;
  std::string default_text;
  std::vector<uint32_t> packed_values;
  bool can_reset = true;
  std::string label = key;
  std::string section;
  std::string group;
  std::string tooltip;
  std::string placeholder;
  std::vector<std::string> labels;
  SettingStyle style = SettingStyle::DEFAULT;
  std::optional<uint32_t> tint;  // HEX notation
  float min = 0.f;
  float max = 100.f;
  std::string format = "%.0f";
  ImGuiInputTextFlags input_text_flags = ImGuiInputTextFlags_None;

  std::function<bool()> is_enabled = [] {
    return true;
  };

  std::function<float(float value)> parse = [](float value) {
    return value;
  };

  std::function<void()> on_change = [] {};

  SettingChangeCallback<> on_change_value = [](float previous, float current) {};
  SettingChangeCallback<std::string_view> on_change_text = [](std::string_view previous, std::string_view current) {};

  // Return true to save settings
  std::function<bool()> on_click = [] { return true; };

  // Return true if value is changed
  std::function<bool()> on_draw = [] { return false; };

  bool is_global = false;

  std::function<bool()> is_visible = [] {
    return true;
  };

  bool is_sticky = false;

  bool is_logarithmic = false;

  float value = default_value;
  int value_as_int = static_cast<int>(default_value);
  std::string value_as_string;

  [[nodiscard]]
  bool HasTextBinding() const {
    return this->text_binding != nullptr && this->text_binding_size > 0;
  }

  [[nodiscard]]
  bool HasNumericValue() const {
    switch (this->value_type) {
      case SettingValueType::FLOAT:
      case SettingValueType::INTEGER:
      case SettingValueType::BOOLEAN:
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]]
  bool SupportsReset() const {
    switch (this->value_type) {
      case SettingValueType::FLOAT:
      case SettingValueType::INTEGER:
      case SettingValueType::BOOLEAN:
      case SettingValueType::INPUT_TEXT:
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]]
  std::string GetTextValue() const {
    if (this->HasTextBinding()) {
      return std::string(this->text_binding);
    }
    return this->value_as_string;
  }

  [[nodiscard]]
  bool IsUsingDefault() const {
    if (this->value_type == SettingValueType::INPUT_TEXT) {
      return this->GetTextValue() == this->default_text;
    }
    return this->GetValue() == this->default_value;
  }

  [[nodiscard]]
  float GetMax() const {
    switch (this->value_type) {
      case SettingValueType::BOOLEAN:
        return 1.f;
      case SettingValueType::INTEGER:
        return this->labels.empty()
                   ? this->max
                   : (this->labels.size() - 1);
      case SettingValueType::FLOAT:
      default:
        return this->max;
    }
  }

  [[nodiscard]]
  float GetValue() const {
    switch (this->value_type) {
      default:
      case SettingValueType::FLOAT:
        return this->value;
        break;
      case SettingValueType::INTEGER:
        return static_cast<float>(this->value_as_int);
        break;
      case SettingValueType::BOOLEAN:
        return ((this->value_as_int == 0) ? 0.f : 1.f);
        break;
      case SettingValueType::INPUT_TEXT:
      case SettingValueType::BUTTON:
      case SettingValueType::LABEL:
      case SettingValueType::BULLET:
      case SettingValueType::TEXT:
      case SettingValueType::TEXT_NOWRAP:
      case SettingValueType::CUSTOM:
        return 0.f;
        break;
    }
  }

  Setting* Set(float value) {
    this->value = value;
    this->value_as_int = static_cast<int>(value);
    return this;
  }

  Setting* Set(const std::string& value) {
    this->value_as_string = value;
    return this;
  }

  Setting* ReadFromConfig(const std::string& config_section) {
    switch (this->value_type) {
      case SettingValueType::FLOAT:
        if (!reshade::get_config_value(nullptr, config_section.c_str(), this->key.c_str(), this->value)) {
          this->value = this->default_value;
        }
        if (this->value > this->GetMax()) {
          this->value = this->GetMax();
        } else if (this->value < this->min) {
          this->value = this->min;
        }
        break;
      case SettingValueType::BOOLEAN:
      case SettingValueType::INTEGER:
        if (!reshade::get_config_value(nullptr, config_section.c_str(), this->key.c_str(), this->value_as_int)) {
          this->value_as_int = static_cast<int>(this->default_value);
        }
        if (this->value_as_int > this->GetMax()) {
          this->value_as_int = this->GetMax();
        } else if (this->value_as_int < static_cast<int>(this->min)) {
          this->value_as_int = static_cast<int>(this->min);
        }
        break;
      case SettingValueType::INPUT_TEXT: {
        size_t size = 0;
        if (!reshade::get_config_value(nullptr, config_section.c_str(), this->key.c_str(), nullptr, &size)
            || size == 0) {
          this->value_as_string = this->default_text;
          break;
        }

        std::vector<char> temp(size + 1, '\0');
        if (!reshade::get_config_value(nullptr, config_section.c_str(), this->key.c_str(), temp.data(), &size)) {
          this->value_as_string = this->default_text;
          break;
        }
        temp.back() = '\0';
        this->value_as_string = temp.data();
        break;
      }
      default:
        break;
    }
    return this;
  }

  Setting* WriteToConfig(const std::string& config_section) {
    switch (this->value_type) {
      case SettingValueType::FLOAT:
        reshade::set_config_value(nullptr, config_section.c_str(), this->key.c_str(), this->value);
        break;
      case SettingValueType::INTEGER:
      case SettingValueType::BOOLEAN:
        reshade::set_config_value(nullptr, config_section.c_str(), this->key.c_str(), this->value_as_int);
        break;
      case SettingValueType::INPUT_TEXT:
        reshade::set_config_value(nullptr, config_section.c_str(), this->key.c_str(), this->GetTextValue().c_str());
        break;
      default:
        break;
    }
    return this;
  }

  Setting* Write() {
    if (this->value_type == SettingValueType::INPUT_TEXT) {
      if (this->HasTextBinding()) {
        size_t copy_size = std::min(this->value_as_string.size(), this->text_binding_size - 1);
        std::memcpy(this->text_binding, this->value_as_string.data(), copy_size);
        this->text_binding[copy_size] = '\0';
      }
      return this;
    }

    if (this->binding != nullptr) {
      if (!this->packed_values.empty()) {
        float packed_binding = *this->binding;
        uint32_t clear_mask = 0u;
        uint32_t selected_value = this->packed_values[this->default_value];
        const int len = static_cast<int>(this->packed_values.size());

        for (int i = 0; i < len; ++i) {
          if (i == this->value_as_int) {
            selected_value = this->packed_values[i];
          } else {
            clear_mask |= this->packed_values[i];
          }
        }

        packed_binding = renodx::utils::bitwise::UnsetFlag(packed_binding, clear_mask);
        packed_binding = renodx::utils::bitwise::SetFlag(packed_binding, selected_value);
        *this->binding = packed_binding;
      } else {
        *this->binding = this->parse(this->GetValue());
      }
    }
    return this;
  }
};

using Settings = std::vector<Setting*>;
static Settings* settings = nullptr;

#define RENODX_JOIN_MACRO(x, y) x##y

#define AddDebugSetting(injection, name)                  \
  new renodx::utils::settings::Setting {                  \
    .key = "debug" #name,                                 \
    .binding = &RENODX_JOIN_MACRO(injection.debug, name), \
    .default_value = 1.f,                                 \
    .label = "Debug" #name,                               \
    .section = "Debug",                                   \
    .max = 2.f,                                           \
    .format = "%.2f",                                     \
  }

static Setting* FindSetting(const std::string& key) {
  for (auto* setting : *settings) {
    if (setting->key == key) {
      return setting;
    }
  }
  return nullptr;
}

static bool UpdateSetting(const std::string& key, float value) {
  auto* setting = FindSetting(key);
  if (setting == nullptr) return false;
  if (!setting->HasNumericValue()) return false;
  const std::unique_lock lock(renodx::utils::mutex::global_mutex);
  setting->Set(value)->Write();
  return true;
}

static bool UpdateSetting(const std::string& key, const std::string& value) {
  auto* setting = FindSetting(key);
  if (setting == nullptr) return false;
  if (setting->value_type != SettingValueType::INPUT_TEXT) return false;
  const std::unique_lock lock(renodx::utils::mutex::global_mutex);
  setting->Set(value)->Write();
  return true;
}

static void ResetSettings(bool reset_global = false) {
  const std::unique_lock lock(renodx::utils::mutex::global_mutex);
  for (auto* setting : *settings) {
    if (setting->key.empty()) continue;
    if (setting->is_global && !reset_global) continue;
    if (!setting->can_reset) continue;
    if (setting->value_type == SettingValueType::INPUT_TEXT) {
      setting->Set(setting->default_text)->Write();
    } else {
      setting->Set(setting->default_value)->Write();
    }
  }
}

static bool UpdateSettings(const std::vector<std::pair<std::string, float>>& pairs) {
  bool missing_key = false;
  const std::unique_lock lock(renodx::utils::mutex::global_mutex);
  for (const auto& [key, value] : pairs) {
    auto* setting = FindSetting(key);
    if (setting == nullptr) {
      missing_key = true;
    } else {
      setting->Set(value)->Write();
    }
  }
  return !missing_key;
}

[[deprecated("Use Setting::ReadFromConfig directly")]]
static void LoadSetting(const std::string& config_section, Setting* setting) {
  setting->ReadFromConfig(config_section);
}

static void LoadSettings(const std::string& config_section) {
  for (auto* setting : *settings) {
    if (setting->is_global) continue;
    const std::unique_lock lock(renodx::utils::mutex::global_mutex);
    setting->ReadFromConfig(config_section)->Write();
  }
}

static void LoadGlobalSettings() {
  for (auto* setting : *settings) {
    if (!setting->is_global) continue;
    const std::unique_lock lock(renodx::utils::mutex::global_mutex);
    setting->ReadFromConfig(global_name)->Write();
  }
}

static std::string GetCurrentPresetName() {
  switch (preset_index) {
    case 1:
      return global_name + "-preset1";
      break;
    case 2:
      return global_name + "-preset2";
      break;
    case 3:
      return global_name + "-preset3";
      break;
  }
  return "";
}

static void SaveSettings(const std::string& config_section = GetCurrentPresetName()) {
  for (auto* setting : *settings) {
    if (setting->key.empty()) continue;
    if (setting->is_global) continue;
    setting->WriteToConfig(config_section);
  }
}

static void SaveGlobalSettings() {
  for (auto* setting : *settings) {
    if (setting->key.empty()) continue;
    if (!setting->is_global) continue;
    setting->WriteToConfig(global_name);
  }
}

static std::string ReadGlobalString(const std::string& key) {
  char temp[256] = "";
  size_t size = 256;
  if (reshade::get_config_value(nullptr, global_name.c_str(), key.c_str(), temp, &size)) {
    std::string temp_string = std::string(temp);
    auto pos = temp_string.find_last_not_of("\t\n\v\f\r ");
    if (pos != std::string_view::npos) {
      temp_string = {temp_string.data(), temp_string.data() + pos + 1};
    }
    return temp_string;
  }
  return "";
}

static void WriteGlobalString(const std::string& key, const std::string& value) {
  reshade::set_config_value(nullptr, global_name.c_str(), key.c_str(), value.c_str());
}

static bool IsPresetOff() {
  return use_presets && preset_index == 0;
}

// Runs first
// https://pthom.github.io/imgui_manual_online/manual/imgui_manual.html
static void OnRegisterOverlay(reshade::api::effect_runtime* runtime) {
  bool changed_preset = false;
  bool has_drawn_presets = !use_presets;

  auto draw_presets = [&]() {
    if (use_presets) {
      if ((preset_style & SettingStyle::SEGMENTED)
          == SettingStyle::SEGMENTED) {
        changed_preset = SegmentedButtons(
            "Preset",
            &preset_index,
            preset_strings,
            (preset_style & SettingStyle::MULTILINE)
                == SettingStyle::MULTILINE);
      } else {
        changed_preset = ImGui::SliderInt(
            "Preset",
            &preset_index,
            0,
            preset_strings.size() - 1,
            preset_strings[preset_index].c_str(),
            ImGuiSliderFlags_NoInput);
      }
    }

    if (changed_preset) {
      switch (preset_index) {
        case 0:
          for (auto& callback : on_preset_off_callbacks) {
            callback();
          }
          break;
        case 1:
          LoadSettings(global_name + "-preset1");
          break;
        case 2:
          LoadSettings(global_name + "-preset2");
          break;
        case 3:
          LoadSettings(global_name + "-preset3");
          break;
      }
      for (auto& callback : on_preset_changed_callbacks) {
        callback();
      }
    }
    has_drawn_presets = true;
  };

  bool any_change = false;
  std::string last_section;
  std::string last_group;
  bool open_section = true;
  bool open_node = false;
  bool has_indent = false;
  for (auto* setting : *settings) {
    if (setting->is_visible != nullptr && !setting->is_visible()) continue;

    if (!setting->is_sticky) {
      if (!has_drawn_presets) {
        draw_presets();
      }
    }

    int styles_pushed = 0;
    if (setting->tint.has_value()) {
      auto target_rgb = ImVec4FromHex(setting->tint.value());
      float target_hsv[3] = {};
      ImGui::ColorConvertRGBtoHSV(target_rgb.x, target_rgb.y, target_rgb.z, target_hsv[0], target_hsv[1], target_hsv[2]);

      static const auto COMMON_STYLES =
          {
              ImGuiCol_FrameBg,
              ImGuiCol_FrameBgHovered,
              ImGuiCol_FrameBgActive,
              ImGuiCol_SliderGrab,
              ImGuiCol_SliderGrabActive,
              ImGuiCol_Button,
              ImGuiCol_ButtonActive,
              ImGuiCol_ButtonHovered,
              ImGuiCol_TextSelectedBg,
              ImGuiCol_Header,
              ImGuiCol_HeaderHovered,
              ImGuiCol_HeaderActive,
          };

      static const auto TEXT_STYLES = {
          ImGuiCol_Text,
          ImGuiCol_TextDisabled,
      };
      if (setting->value_type == SettingValueType::TEXT
          || setting->value_type == SettingValueType::TEXT_NOWRAP) {
        for (const auto style : TEXT_STYLES) {
          auto style_rgb = ImGui::GetStyleColorVec4(style);
          style_rgb.x = target_rgb.x;
          style_rgb.y = target_rgb.y;
          style_rgb.z = target_rgb.z;
          ImGui::PushStyleColor(style, style_rgb);
        }
        styles_pushed = TEXT_STYLES.size();
      } else {
        for (const auto style : COMMON_STYLES) {
          auto style_rgb = ImGui::GetStyleColorVec4(style);
          float style_hsv[3] = {};
          ImGui::ColorConvertRGBtoHSV(style_rgb.x, style_rgb.y, style_rgb.z, style_hsv[0], style_hsv[1], style_hsv[2]);

          ImGui::ColorConvertHSVtoRGB(target_hsv[0], style_hsv[1], style_hsv[2], style_rgb.x, style_rgb.y, style_rgb.z);
          ImGui::PushStyleColor(style, style_rgb);
        }
        styles_pushed = COMMON_STYLES.size();
      }
    }

    if (last_section != setting->section) {
      last_section.assign(setting->section);

      if (open_node) {
        // TreePop will call unindent
        ImGui::Indent();
        ImGui::TreePop();
      }
      open_node = ImGui::TreeNodeEx(
          setting->section.c_str(),
          ImGuiTreeNodeFlags_SpanFullWidth
              | (open_sections_by_default
                         || std::ranges::find(
                                default_open_sections,
                                setting->section)
                                != default_open_sections.end()
                     ? ImGuiTreeNodeFlags_DefaultOpen
                     : ImGuiTreeNodeFlags_None));
      if (open_node) {
        ImGui::Unindent();
      }

      open_section = open_node;
    }

    if (open_section) {
      if (!last_group.empty() && !setting->group.empty() && last_group == setting->group) {
        ImGui::SameLine();
      }

      last_group = setting->group;

      const bool is_disabled = preset_index == 0
                               || (setting->is_enabled != nullptr
                                   && !setting->is_enabled());
      if (is_disabled) {
        ImGui::BeginDisabled();
      }
      bool changed = false;
      float previous_value = setting->HasNumericValue()
                                 ? setting->GetValue()
                                 : 0.f;
      std::string previous_text = setting->value_type == SettingValueType::INPUT_TEXT
                                      ? setting->GetTextValue()
                                      : std::string();
      const auto identifier = (setting->key.empty() ? setting->label : setting->key);
      ImGui::PushID(("##Key" + identifier).c_str());
      ImGuiSliderFlags slider_flags = ImGuiSliderFlags_None;
      if (setting->is_logarithmic) {
        slider_flags |= ImGuiSliderFlags_Logarithmic;
      }
      const bool is_multiline = renodx::utils::bitwise::HasFlag(
          setting->style,
          SettingStyle::MULTILINE);
      switch (setting->value_type) {
        case SettingValueType::FLOAT:
          changed |= ImGui::SliderFloat(
              setting->label.c_str(),
              &setting->value,
              setting->min,
              setting->max,
              setting->format.c_str(),
              slider_flags);
          break;
        case SettingValueType::INTEGER:
          if (renodx::utils::bitwise::HasFlag(
                  setting->style,
                  SettingStyle::SEGMENTED)
              && !setting->labels.empty()) {
            changed |= SegmentedButtons(
                setting->label.c_str(),
                &setting->value_as_int,
                setting->labels,
                is_multiline);
          } else {
            changed |= ImGui::SliderInt(
                setting->label.c_str(),
                &setting->value_as_int,
                setting->min,
                setting->GetMax(),
                setting->labels.empty()
                    ? setting->format.c_str()
                    : setting->labels.at(setting->value_as_int).c_str(),
                slider_flags | ImGuiSliderFlags_NoInput);
          }
          break;
        case SettingValueType::BOOLEAN:
          if (renodx::utils::bitwise::HasFlag(
                  setting->style,
                  SettingStyle::SEGMENTED)) {
            IM_ASSERT(setting->labels.empty() || setting->labels.size() >= 2);
            if (setting->labels.size() < 2) {
              changed |= SegmentedButtons(
                  setting->label.c_str(),
                  &setting->value_as_int,
                  BOOLEAN_STRINGS,
                  is_multiline);
            } else {
              changed |= SegmentedButtons(
                  setting->label.c_str(),
                  &setting->value_as_int,
                  std::span<const std::string>(setting->labels).first(2),
                  is_multiline);
            }
          } else {
            changed |= ImGui::SliderInt(
                setting->label.c_str(),
                &setting->value_as_int,
                0,
                1,
                setting->labels.empty()
                    ? ((setting->value_as_int == 0) ? "Off" : "On")  // NOLINT(readability-avoid-nested-conditional-operator)
                    : setting->labels.at(setting->value_as_int).c_str(),
                slider_flags | ImGuiSliderFlags_NoInput);
          }
          break;
        case SettingValueType::BUTTON:
          if (ImGui::Button(setting->label.c_str())) {
            changed = setting->on_click();
          }
          break;
        case SettingValueType::LABEL:
          ImGui::LabelText(setting->label.c_str(), "%s", setting->labels[0].c_str());
          break;
        case SettingValueType::BULLET:
          ImGui::BulletText(setting->label.c_str(), "");
          break;
        case SettingValueType::TEXT:
          ImGui::TextWrapped("%s", setting->label.c_str());
          break;
        case SettingValueType::TEXT_NOWRAP:
          ImGui::Text(setting->label.c_str(), "");
          break;
        case SettingValueType::CUSTOM:
          changed |= setting->on_draw();
          break;
        case SettingValueType::INPUT_TEXT:
          if (setting->HasTextBinding()) {
            changed |= ImGui::InputTextWithHint(
                setting->label.c_str(),
                setting->placeholder.c_str(),
                setting->text_binding,
                setting->text_binding_size,
                setting->input_text_flags);
            if (changed) {
              setting->value_as_string = setting->GetTextValue();
            }
          } else {
            changed |= ImGui::InputTextWithHint(
                setting->label.c_str(),
                setting->placeholder.c_str(),
                setting->value_as_string.data(),
                setting->value_as_string.capacity() + 1,
                setting->input_text_flags | ImGuiInputTextFlags_CallbackResize,
                [](ImGuiInputTextCallbackData* data) {
                  if (data->EventFlag != ImGuiInputTextFlags_CallbackResize) return 0;
                  auto* value = static_cast<std::string*>(data->UserData);
                  value->resize(static_cast<size_t>(data->BufTextLen));
                  data->Buf = value->data();
                  return 0;
                },
                &setting->value_as_string);
          }
          break;
      }
      ImGui::PopID();
      if (changed) {
        setting->on_change();
      }
      if (!setting->tooltip.empty()) {
        ImGui::SetItemTooltip("%s", setting->tooltip.c_str());
      }

      if (preset_index != 0
          && setting->can_reset
          && setting->SupportsReset()) {
        ImGui::SameLine();
        const bool is_using_default = setting->IsUsingDefault();
        ImGui::BeginDisabled(is_using_default);
        if (is_using_default) {
          ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(ImColor::HSV(0, 0, 0.6f)));
          ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(ImColor::HSV(0, 0, 0.7f)));
          ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(ImColor::HSV(0, 0, 0.8f)));
        }
        const auto previous_font_size = ImGui::GetFontSize();
        // Keep the host-owned font immutable; size belongs to the scoped font stack.
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.75f);
        const auto current_font_size = ImGui::GetFontSize();

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, current_font_size * 2);

        ImVec2 cursor_pos = ImGui::GetCursorPos();
        cursor_pos.y += (previous_font_size - current_font_size) * 0.5f;
        ImGui::SetCursorPos(cursor_pos);

        ImGui::PushID(("##Reset" + identifier).c_str());
        if (ImGui::Button(renodx::utils::icons::View(renodx::utils::icons::UNDO))) {
          if (setting->value_type == SettingValueType::INPUT_TEXT) {
            setting->Set(setting->default_text);
          } else {
            setting->Set(setting->default_value);
          }
          changed = true;
        }
        ImGui::PopID();

        if (is_using_default) {
          ImGui::PopStyleColor(3);
        }
        ImGui::PopStyleVar();
        ImGui::PopFont();
        ImGui::EndDisabled();
      }

      if (changed) {
        const std::unique_lock lock(renodx::utils::mutex::global_mutex);
        setting->Write();
        any_change = true;
        if (setting->HasNumericValue()) {
          setting->on_change_value(previous_value, setting->GetValue());
        } else if (setting->value_type == SettingValueType::INPUT_TEXT) {
          setting->on_change_text(previous_text, setting->GetTextValue());
        }
      }
      if (is_disabled) {
        ImGui::EndDisabled();
      }
    }
    ImGui::PopStyleColor(styles_pushed);
  }
  if (open_node) {
    ImGui::Indent();
    ImGui::TreePop();
  }

  if (!has_drawn_presets) {
    draw_presets();
  }
  if (!changed_preset && any_change) {
    switch (preset_index) {
      case 1:
        SaveSettings(global_name + "-preset1");
        break;
      case 2:
        SaveSettings(global_name + "-preset2");
        break;
      case 3:
        SaveSettings(global_name + "-preset3");
        break;
    }
    SaveGlobalSettings();
  }
}

static bool attached = false;

namespace internal {

struct SettingDescriptorC {
  const char* key = nullptr;
  const char* label = nullptr;
  const char* section = nullptr;
  const char* group = nullptr;
  const char* tooltip = nullptr;
  const char* format = nullptr;
  const char* value_as_string = nullptr;
  const char* default_text = nullptr;
  const char* const* labels = nullptr;
  size_t labels_count = 0u;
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

struct ModPresetInfoC {
  int preset_index = 0;
  bool use_presets = true;
  const char* const* preset_names = nullptr;
  size_t preset_names_count = 0u;
  const char* global_name = nullptr;
  const char* overlay_title = nullptr;
};

using VisitModInfoCallback = void (*)(const ModPresetInfoC* info, void* user_data);
using VisitSettingCallback = void (*)(const SettingDescriptorC* setting, void* user_data);
using ListSettingsFn = bool (*)(
    void* ctx,
    VisitModInfoCallback visit_mod_info,
    VisitSettingCallback visit_setting,
    void* user_data);
using SetNumericFn = bool (*)(
    void* ctx,
    const char* key,
    float value,
    bool save_ini,
    char* err,
    size_t err_size);
using SetTextFn = bool (*)(
    void* ctx,
    const char* key,
    const char* value,
    bool save_ini,
    char* err,
    size_t err_size);
using TriggerButtonFn = bool (*)(
    void* ctx,
    const char* key,
    char* err,
    size_t err_size);
using SetPresetFn = bool (*)(
    void* ctx,
    int preset_index,
    char* err,
    size_t err_size);
using ResetSettingsFn = bool (*)(
    void* ctx,
    bool reset_global,
    bool save_ini,
    char* err,
    size_t err_size);

struct RegisteredMod {
  uint64_t token = 0u;
  cross_addon::string name;
  cross_addon::string overlay_title;
  void* ctx = nullptr;
  ListSettingsFn list_settings = nullptr;
  SetNumericFn set_numeric = nullptr;
  SetTextFn set_text = nullptr;
  TriggerButtonFn trigger_button = nullptr;
  SetPresetFn set_preset = nullptr;
  ResetSettingsFn reset_settings = nullptr;
};

struct __declspec(uuid("a6c1b9e4-7d32-4f8a-9c51-3e2d8b4a1f60")) SharedRegistry {
  std::shared_mutex mutex;
  cross_addon::vector<RegisteredMod> mods;
};

static cross_addon::Shared<SharedRegistry> shared_registry;

static void WriteBridgeError(char* err, size_t err_size, std::string_view message) {
  if (err == nullptr || err_size == 0u) return;
  const size_t copy_len = std::min(message.size(), err_size - 1u);
  std::memcpy(err, message.data(), copy_len);
  err[copy_len] = '\0';
}

static void SaveBridgeConfig(bool save_preset, bool save_global) {
  if (save_preset) {
    if (const auto preset_section = GetCurrentPresetName(); !preset_section.empty()) {
      SaveSettings(preset_section);
    }
  }
  if (save_global) {
    SaveGlobalSettings();
  }
}

static bool BridgeListSettings(
    void* /*ctx*/,
    VisitModInfoCallback visit_mod_info,
    VisitSettingCallback visit_setting,
    void* user_data) {
  try {
    if (settings == nullptr) return false;
    const std::shared_lock lock(renodx::utils::mutex::global_mutex);
    if (visit_mod_info != nullptr) {
      std::vector<const char*> preset_name_ptrs;
      preset_name_ptrs.reserve(preset_strings.size());
      for (const auto& preset_name : preset_strings) {
        preset_name_ptrs.push_back(preset_name.c_str());
      }
      const ModPresetInfoC info = {
          .preset_index = preset_index,
          .use_presets = use_presets,
          .preset_names = preset_name_ptrs.data(),
          .preset_names_count = preset_name_ptrs.size(),
          .global_name = global_name.c_str(),
          .overlay_title = overlay_title.c_str(),
      };
      visit_mod_info(&info, user_data);
    }
    if (visit_setting != nullptr) {
      for (const auto* setting : *settings) {
        if (setting == nullptr) continue;
        std::vector<const char*> label_ptrs;
        label_ptrs.reserve(setting->labels.size());
        for (const auto& label : setting->labels) {
          label_ptrs.push_back(label.c_str());
        }
        const std::string text_value = (setting->value_type == SettingValueType::INPUT_TEXT)
                                           ? setting->GetTextValue()
                                           : std::string();
        const bool enabled = (setting->is_enabled != nullptr) ? setting->is_enabled() : true;
        const bool visible = (setting->is_visible != nullptr) ? setting->is_visible() : true;
        const SettingDescriptorC desc = {
            .key = setting->key.c_str(),
            .label = setting->label.c_str(),
            .section = setting->section.c_str(),
            .group = setting->group.c_str(),
            .tooltip = setting->tooltip.c_str(),
            .format = setting->format.c_str(),
            .value_as_string = text_value.c_str(),
            .default_text = setting->default_text.c_str(),
            .labels = label_ptrs.data(),
            .labels_count = label_ptrs.size(),
            .value_type = static_cast<int>(setting->value_type),
            .value = setting->GetValue(),
            .default_value = setting->default_value,
            .min = setting->min,
            .max = setting->GetMax(),
            .can_reset = setting->can_reset,
            .is_global = setting->is_global,
            .is_enabled = enabled,
            .is_visible = visible,
        };
        visit_setting(&desc, user_data);
      }
    }
    return true;
  } catch (const std::exception&) {
    return false;
  } catch (...) {
    return false;
  }
}

static bool BridgeSetNumeric(
    void* /*ctx*/,
    const char* key,
    float value,
    bool save_ini,
    char* err,
    size_t err_size) {
  try {
    if (settings == nullptr) {
      WriteBridgeError(err, err_size, "Settings are not initialized.");
      return false;
    }
    if (key == nullptr || key[0] == '\0') {
      WriteBridgeError(err, err_size, "Setting key is required.");
      return false;
    }
    if (!std::isfinite(value)) {
      WriteBridgeError(err, err_size, "Numeric value must be finite.");
      return false;
    }
    auto* setting = FindSetting(key);
    if (setting == nullptr) {
      WriteBridgeError(err, err_size, "Setting key was not found.");
      return false;
    }
    if (!setting->HasNumericValue()) {
      WriteBridgeError(err, err_size, "Setting does not hold a numeric value.");
      return false;
    }

    float target_value = value;
    const float max_value = setting->GetMax();
    if (setting->value_type == SettingValueType::BOOLEAN) {
      target_value = (target_value == 0.f) ? 0.f : 1.f;
    } else {
      if (setting->min <= max_value) {
        target_value = std::clamp(target_value, setting->min, max_value);
      }
      if (setting->value_type == SettingValueType::INTEGER) {
        target_value = std::clamp(target_value, -2147483648.0f, 2147483520.0f);
        target_value = static_cast<float>(static_cast<int>(std::lround(target_value)));
      }
    }

    {
      const std::unique_lock lock(renodx::utils::mutex::global_mutex);
      const float previous_value = setting->GetValue();
      setting->Set(target_value)->Write();
      if (setting->on_change_value != nullptr) {
        setting->on_change_value(previous_value, setting->GetValue());
      }
    }
    if (setting->on_change != nullptr) {
      setting->on_change();
    }
    if (save_ini) {
      SaveBridgeConfig(!setting->is_global, setting->is_global);
    }
    return true;
  } catch (const std::exception& e) {
    WriteBridgeError(err, err_size, e.what());
    return false;
  } catch (...) {
    WriteBridgeError(err, err_size, "Unknown exception in mod settings callback.");
    return false;
  }
}

static bool BridgeSetText(
    void* /*ctx*/,
    const char* key,
    const char* value,
    bool save_ini,
    char* err,
    size_t err_size) {
  try {
    if (settings == nullptr) {
      WriteBridgeError(err, err_size, "Settings are not initialized.");
      return false;
    }
    if (key == nullptr || key[0] == '\0') {
      WriteBridgeError(err, err_size, "Setting key is required.");
      return false;
    }
    if (value == nullptr) {
      WriteBridgeError(err, err_size, "Text value is required.");
      return false;
    }
    auto* setting = FindSetting(key);
    if (setting == nullptr) {
      WriteBridgeError(err, err_size, "Setting key was not found.");
      return false;
    }
    if (setting->value_type != SettingValueType::INPUT_TEXT) {
      WriteBridgeError(err, err_size, "Setting does not hold text.");
      return false;
    }

    {
      const std::unique_lock lock(renodx::utils::mutex::global_mutex);
      const std::string previous_text = setting->GetTextValue();
      setting->Set(std::string(value))->Write();
      if (setting->on_change_text != nullptr) {
        setting->on_change_text(previous_text, setting->GetTextValue());
      }
    }
    if (setting->on_change != nullptr) {
      setting->on_change();
    }
    if (save_ini) {
      SaveBridgeConfig(!setting->is_global, setting->is_global);
    }
    return true;
  } catch (const std::exception& e) {
    WriteBridgeError(err, err_size, e.what());
    return false;
  } catch (...) {
    WriteBridgeError(err, err_size, "Unknown exception in mod settings callback.");
    return false;
  }
}

static bool BridgeTriggerButton(
    void* /*ctx*/,
    const char* key,
    char* err,
    size_t err_size) {
  try {
    if (settings == nullptr) {
      WriteBridgeError(err, err_size, "Settings are not initialized.");
      return false;
    }
    if (key == nullptr || key[0] == '\0') {
      WriteBridgeError(err, err_size, "Setting key is required.");
      return false;
    }
    auto* setting = FindSetting(key);
    if (setting == nullptr) {
      WriteBridgeError(err, err_size, "Setting key was not found.");
      return false;
    }
    if (setting->value_type != SettingValueType::BUTTON) {
      WriteBridgeError(err, err_size, "Setting is not a button.");
      return false;
    }

    bool changed = false;
    if (setting->on_click != nullptr) {
      changed = setting->on_click();
    }
    if (changed) {
      if (setting->on_change != nullptr) {
        setting->on_change();
      }
      const std::unique_lock lock(renodx::utils::mutex::global_mutex);
      setting->Write();
    }
    return true;
  } catch (const std::exception& e) {
    WriteBridgeError(err, err_size, e.what());
    return false;
  } catch (...) {
    WriteBridgeError(err, err_size, "Unknown exception in mod settings callback.");
    return false;
  }
}

static bool BridgeSetPreset(
    void* /*ctx*/,
    int new_preset_index,
    char* err,
    size_t err_size) {
  try {
    if (settings == nullptr) {
      WriteBridgeError(err, err_size, "Settings are not initialized.");
      return false;
    }
    if (!use_presets) {
      WriteBridgeError(err, err_size, "Presets are disabled for this mod.");
      return false;
    }
    if (new_preset_index < 0 || static_cast<size_t>(new_preset_index) >= preset_strings.size()) {
      WriteBridgeError(err, err_size, "Preset index is out of range.");
      return false;
    }

    preset_index = new_preset_index;
    switch (preset_index) {
      case 0:
        for (auto& callback : on_preset_off_callbacks) {
          if (callback != nullptr) {
            callback();
          }
        }
        break;
      case 1:
        LoadSettings(global_name + "-preset1");
        break;
      case 2:
        LoadSettings(global_name + "-preset2");
        break;
      case 3:
        LoadSettings(global_name + "-preset3");
        break;
      default:
        break;
    }
    for (auto& callback : on_preset_changed_callbacks) {
      if (callback != nullptr) {
        callback();
      }
    }
    return true;
  } catch (const std::exception& e) {
    WriteBridgeError(err, err_size, e.what());
    return false;
  } catch (...) {
    WriteBridgeError(err, err_size, "Unknown exception in mod settings callback.");
    return false;
  }
}

static bool BridgeResetSettings(
    void* /*ctx*/,
    bool reset_global,
    bool save_ini,
    char* err,
    size_t err_size) {
  try {
    if (settings == nullptr) {
      WriteBridgeError(err, err_size, "Settings are not initialized.");
      return false;
    }

    std::vector<Setting*> changed_settings;
    {
      const std::unique_lock lock(renodx::utils::mutex::global_mutex);
      for (auto* setting : *settings) {
        if (setting == nullptr || setting->key.empty()) continue;
        if (setting->is_global && !reset_global) continue;
        if (!setting->can_reset || !setting->SupportsReset()) continue;
        if (setting->value_type == SettingValueType::INPUT_TEXT) {
          const std::string previous_text = setting->GetTextValue();
          setting->Set(setting->default_text)->Write();
          const std::string current_text = setting->GetTextValue();
          if (current_text != previous_text) {
            if (setting->on_change_text != nullptr) {
              setting->on_change_text(previous_text, current_text);
            }
            changed_settings.push_back(setting);
          }
        } else {
          const float previous_value = setting->GetValue();
          setting->Set(setting->default_value)->Write();
          const float current_value = setting->GetValue();
          if (current_value != previous_value) {
            if (setting->on_change_value != nullptr) {
              setting->on_change_value(previous_value, current_value);
            }
            changed_settings.push_back(setting);
          }
        }
      }
    }
    for (auto* setting : changed_settings) {
      if (setting->on_change != nullptr) {
        setting->on_change();
      }
    }
    if (save_ini) {
      SaveBridgeConfig(true, reset_global);
    }
    return true;
  } catch (const std::exception& e) {
    WriteBridgeError(err, err_size, e.what());
    return false;
  } catch (...) {
    WriteBridgeError(err, err_size, "Unknown exception in mod settings callback.");
    return false;
  }
}

}  // namespace internal

static void Use(
    DWORD fdw_reason,
    Settings* new_settings,
    void (*new_on_preset_off)() = nullptr,
    void (*new_on_preset_changed)() = nullptr) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      if (attached) return;
      attached = true;

      settings = new_settings;
      if (new_on_preset_off != nullptr) {
        on_preset_off_callbacks.emplace_back(new_on_preset_off);
      }
      if (new_on_preset_changed != nullptr) {
        on_preset_changed_callbacks.emplace_back(new_on_preset_changed);
      }
      LoadGlobalSettings();
      LoadSettings(global_name + "-preset1");
      reshade::register_overlay(overlay_title.c_str(), OnRegisterOverlay);

      internal::shared_registry.RegisterModule([](internal::SharedRegistry& registry) {
        const uint64_t token = reinterpret_cast<uint64_t>(&attached);
        const std::unique_lock lock(registry.mutex);
        std::erase_if(registry.mods, [token](const internal::RegisteredMod& mod) {
          return mod.token == token;
        });
        registry.mods.push_back(internal::RegisteredMod{
            .token = token,
            .name = cross_addon::string(NAME != nullptr ? NAME : ""),
            .overlay_title = cross_addon::string(overlay_title),
            .ctx = nullptr,
            .list_settings = internal::BridgeListSettings,
            .set_numeric = internal::BridgeSetNumeric,
            .set_text = internal::BridgeSetText,
            .trigger_button = internal::BridgeTriggerButton,
            .set_preset = internal::BridgeSetPreset,
            .reset_settings = internal::BridgeResetSettings,
        });
      });

      break;
    case DLL_PROCESS_DETACH:
      if (!attached) return;
      attached = false;
      reshade::unregister_overlay(overlay_title.c_str(), OnRegisterOverlay);
      if (internal::shared_registry.data != nullptr) {
        const uint64_t token = reinterpret_cast<uint64_t>(&attached);
        const std::unique_lock lock(internal::shared_registry.data->mutex);
        std::erase_if(internal::shared_registry.data->mods, [token](const internal::RegisteredMod& mod) {
          return mod.token == token;
        });
      }
      internal::shared_registry.UnregisterModule();
      on_preset_off_callbacks.clear();
      on_preset_changed_callbacks.clear();
      settings = nullptr;
      break;
  }
}

}  // namespace renodx::utils::settings
