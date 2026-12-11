/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../../../utils/path.hpp"
#include "../formatting.hpp"
#include "frame_overview.hpp"
#include "resource_chain.hpp"
#include "shader_similarity.hpp"
#include "upgrade_suggest.hpp"

namespace renodx::addons::devkit::mcp::mod_scaffold {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

struct ScaffoldUpgradeRule {
  std::uint64_t resource_handle = 0u;
  std::string format_name;
  std::string size;
  upgrade_suggest::SuggestionResult suggestion;
};

struct ScaffoldTonemapCandidate {
  std::uint32_t shader_hash = 0u;
  std::size_t draw_index = 0u;
  std::vector<shader_similarity::SimilarShaderMatch> similar_shaders;
};

struct ScaffoldUiCandidate {
  std::uint32_t shader_hash = 0u;
  std::size_t draw_index = 0u;
};

struct ScaffoldInput {
  std::string game_slug;
  std::string game_name;
  std::string author = "RenoDX";
  std::string architecture = "x64";
  std::string graphics_api;
  std::vector<ScaffoldUpgradeRule> upgrade_rules;
  std::vector<ScaffoldTonemapCandidate> tonemap_candidates;
  std::vector<ScaffoldUiCandidate> ui_candidates;
};

struct ScaffoldFiles {
  std::string shared_h;
  std::string addon_cpp;
  std::string metadata_json;
};

[[nodiscard]] inline ScaffoldFiles GenerateGameModFiles(const ScaffoldInput& input) {
  std::string upper_slug;
  upper_slug.reserve(input.game_slug.size());
  for (const char ch : input.game_slug) {
    if (ch == '-') {
      upper_slug.push_back('_');
    } else {
      upper_slug.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
    }
  }
  const std::string guard_name = std::format("SRC_{}_SHARED_H_", upper_slug);

  std::string shared_h;
  shared_h += std::format("#ifndef {}\n", guard_name);
  shared_h += std::format("#define {}\n\n", guard_name);
  shared_h += "// Must be 32bit aligned\n";
  shared_h += "// Should be 4x32\n";
  shared_h += "struct ShaderInjectData {\n";
  shared_h += "  float tone_map_type;\n";
  shared_h += "  float tone_map_peak_nits;\n";
  shared_h += "  float tone_map_game_nits;\n";
  shared_h += "  float tone_map_ui_nits;\n";
  shared_h += "  float tone_map_gamma_correction;\n";
  shared_h += "  float tone_map_exposure;\n";
  shared_h += "  float tone_map_highlights;\n";
  shared_h += "  float tone_map_shadows;\n";
  shared_h += "  float tone_map_contrast;\n";
  shared_h += "  float tone_map_saturation;\n";
  shared_h += "  float tone_map_blowout;\n";
  shared_h += "  float tone_map_flare;\n";
  shared_h += "};\n\n";
  shared_h += "#define RENODX_TONE_MAP_TYPE        shader_injection.tone_map_type\n";
  shared_h += "#define RENODX_PEAK_WHITE_NITS      shader_injection.tone_map_peak_nits\n";
  shared_h += "#define RENODX_DIFFUSE_WHITE_NITS   shader_injection.tone_map_game_nits\n";
  shared_h += "#define RENODX_GRAPHICS_WHITE_NITS  shader_injection.tone_map_ui_nits\n";
  shared_h += "#define RENODX_GAMMA_CORRECTION     shader_injection.tone_map_gamma_correction\n";
  shared_h += "#define RENODX_TONE_MAP_EXPOSURE    shader_injection.tone_map_exposure\n";
  shared_h += "#define RENODX_TONE_MAP_HIGHLIGHTS  shader_injection.tone_map_highlights\n";
  shared_h += "#define RENODX_TONE_MAP_SHADOWS     shader_injection.tone_map_shadows\n";
  shared_h += "#define RENODX_TONE_MAP_CONTRAST    shader_injection.tone_map_contrast\n";
  shared_h += "#define RENODX_TONE_MAP_SATURATION  shader_injection.tone_map_saturation\n";
  shared_h += "#define RENODX_TONE_MAP_BLOWOUT     shader_injection.tone_map_blowout\n";
  shared_h += "#define RENODX_TONE_MAP_FLARE       shader_injection.tone_map_flare\n\n";
  shared_h += "#ifndef __cplusplus\n";
  shared_h += "#if ((__SHADER_TARGET_MAJOR == 5 && __SHADER_TARGET_MINOR >= 1) || __SHADER_TARGET_MAJOR >= 6)\n";
  shared_h += "cbuffer injectedBuffer : register(b13, space0) {\n";
  shared_h += "#elif (__SHADER_TARGET_MAJOR < 5) || ((__SHADER_TARGET_MAJOR == 5) && (__SHADER_TARGET_MINOR < 1))\n";
  shared_h += "cbuffer injectedBuffer : register(b13) {\n";
  shared_h += "#endif\n";
  shared_h += "  ShaderInjectData shader_injection : packoffset(c0);\n";
  shared_h += "}\n\n";
  shared_h += "#if (__SHADER_TARGET_MAJOR >= 6)\n";
  shared_h += "#pragma dxc diagnostic ignored \"-Wparentheses-equality\"\n";
  shared_h += "#endif\n\n";
  shared_h += "#include \"../../shaders/renodx.hlsl\"\n";
  shared_h += "#endif\n\n";
  shared_h += std::format("#endif  // {}\n", guard_name);

  const auto escape_cpp_string = [](std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char ch : text) {
      if (ch == '\\' || ch == '"') {
        escaped.push_back('\\');
      }
      escaped.push_back(ch);
    }
    return escaped;
  };

  const auto indent_lines = [](std::string_view block, std::string_view prefix) {
    std::string result;
    std::size_t pos = 0u;
    while (pos < block.size()) {
      const auto newline = block.find('\n', pos);
      const auto line = (newline == std::string_view::npos)
                            ? block.substr(pos)
                            : block.substr(pos, newline - pos);
      result += prefix;
      result += line;
      result.push_back('\n');
      if (newline == std::string_view::npos) break;
      pos = newline + 1u;
    }
    return result;
  };

  std::string addon_cpp;
  addon_cpp += "/*\n";
  addon_cpp += " * Copyright (C) 2026 Carlos Lopez\n";
  addon_cpp += " * SPDX-License-Identifier: MIT\n";
  addon_cpp += " */\n\n";
  addon_cpp += "#define ImTextureID ImU64\n\n";
  addon_cpp += "#define DEBUG_LEVEL_0\n\n";
  addon_cpp += "#include <deps/imgui/imgui.h>\n";
  addon_cpp += "#include <include/reshade.hpp>\n\n";
  addon_cpp += "// #include <embed/shaders.h>\n\n";
  addon_cpp += "#include \"../../mods/shader.hpp\"\n";
  addon_cpp += "#include \"../../mods/swapchain.hpp\"\n";
  addon_cpp += "#include \"../../utils/date.hpp\"\n";
  addon_cpp += "#include \"../../utils/settings.hpp\"\n";
  addon_cpp += "#include \"./shared.h\"\n\n";
  addon_cpp += "namespace {\n\n";
  addon_cpp += "ShaderInjectData shader_injection = {};\n\n";
  addon_cpp += "// Replace with {__ALL_CUSTOM_SHADERS} once HLSL files are added.\n";
  addon_cpp += "renodx::mods::shader::CustomShaders custom_shaders = {\n";
  if (!input.tonemap_candidates.empty()) {
    addon_cpp += "    // Discovered tonemap candidates from snapshot:\n";
    for (const auto& candidate : input.tonemap_candidates) {
      addon_cpp += std::format(
          "    // CustomShaderEntry({}),  // tonemap candidate (draw #{})\n",
          formatting::FormatShaderHash(candidate.shader_hash),
          candidate.draw_index);
      for (const auto& sibling : candidate.similar_shaders) {
        std::string reasons_text;
        for (std::size_t i = 0u; i < sibling.reasons.size(); ++i) {
          if (i > 0u) reasons_text += ", ";
          reasons_text += sibling.reasons[i];
        }
        addon_cpp += std::format(
            "    //   CustomShaderEntry({}),  // sibling permutation (score {:.2f}{})\n",
            formatting::FormatShaderHash(sibling.shader_hash),
            sibling.score,
            reasons_text.empty() ? "" : std::format(": {}", reasons_text));
      }
    }
  } else {
    addon_cpp += "    // No tonemap candidate shaders discovered in snapshot.\n";
  }
  if (!input.ui_candidates.empty()) {
    addon_cpp += "    // Discovered UI overlay pass shader hashes:\n";
    for (const auto& ui : input.ui_candidates) {
      addon_cpp += std::format(
          "    // CustomShaderEntry({}),  // UI overlay pass (draw #{})\n",
          formatting::FormatShaderHash(ui.shader_hash),
          ui.draw_index);
    }
  }
  addon_cpp += "};\n\n";

  addon_cpp += "renodx::utils::settings::Settings settings = {\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ToneMapType\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_TYPE,\n";
  addon_cpp += "        .value_type = renodx::utils::settings::SettingValueType::INTEGER,\n";
  addon_cpp += "        .default_value = 1.f,\n";
  addon_cpp += "        .can_reset = true,\n";
  addon_cpp += "        .label = \"Tone Mapper\",\n";
  addon_cpp += "        .section = \"Tone Mapping\",\n";
  addon_cpp += "        .tooltip = \"Sets the tone mapper type\",\n";
  addon_cpp += "        .labels = {\"Vanilla\", \"RenoDRT\", \"PsychoV\"},\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ToneMapPeakNits\",\n";
  addon_cpp += "        .binding = &RENODX_PEAK_WHITE_NITS,\n";
  addon_cpp += "        .default_value = 1000.f,\n";
  addon_cpp += "        .can_reset = false,\n";
  addon_cpp += "        .label = \"Peak Brightness\",\n";
  addon_cpp += "        .section = \"Tone Mapping\",\n";
  addon_cpp += "        .tooltip = \"Sets the value of peak white in nits\",\n";
  addon_cpp += "        .min = 48.f,\n";
  addon_cpp += "        .max = 4000.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ToneMapGameNits\",\n";
  addon_cpp += "        .binding = &RENODX_DIFFUSE_WHITE_NITS,\n";
  addon_cpp += "        .default_value = 203.f,\n";
  addon_cpp += "        .label = \"Game Brightness\",\n";
  addon_cpp += "        .section = \"Tone Mapping\",\n";
  addon_cpp += "        .tooltip = \"Sets the value of 100% white in nits\",\n";
  addon_cpp += "        .min = 48.f,\n";
  addon_cpp += "        .max = 500.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ToneMapUINits\",\n";
  addon_cpp += "        .binding = &RENODX_GRAPHICS_WHITE_NITS,\n";
  addon_cpp += "        .default_value = 203.f,\n";
  addon_cpp += "        .label = \"UI Brightness\",\n";
  addon_cpp += "        .section = \"Tone Mapping\",\n";
  addon_cpp += "        .tooltip = \"Sets the brightness of UI and HUD elements in nits\",\n";
  addon_cpp += "        .min = 48.f,\n";
  addon_cpp += "        .max = 500.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"GammaCorrection\",\n";
  addon_cpp += "        .binding = &RENODX_GAMMA_CORRECTION,\n";
  addon_cpp += "        .value_type = renodx::utils::settings::SettingValueType::INTEGER,\n";
  addon_cpp += "        .default_value = 1.f,\n";
  addon_cpp += "        .label = \"Gamma Correction\",\n";
  addon_cpp += "        .section = \"Tone Mapping\",\n";
  addon_cpp += "        .tooltip = \"Emulates output decoding used on SDR displays.\",\n";
  addon_cpp += "        .labels = {\"None\", \"2.2\", \"BT.1886\"},\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeExposure\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_EXPOSURE,\n";
  addon_cpp += "        .default_value = 1.f,\n";
  addon_cpp += "        .label = \"Exposure\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 2.f,\n";
  addon_cpp += "        .format = \"%.2f\",\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeHighlights\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_HIGHLIGHTS,\n";
  addon_cpp += "        .default_value = 50.f,\n";
  addon_cpp += "        .label = \"Highlights\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.02f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeShadows\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_SHADOWS,\n";
  addon_cpp += "        .default_value = 50.f,\n";
  addon_cpp += "        .label = \"Shadows\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.02f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeContrast\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_CONTRAST,\n";
  addon_cpp += "        .default_value = 50.f,\n";
  addon_cpp += "        .label = \"Contrast\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.02f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeSaturation\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_SATURATION,\n";
  addon_cpp += "        .default_value = 50.f,\n";
  addon_cpp += "        .label = \"Saturation\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.02f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeBlowout\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_BLOWOUT,\n";
  addon_cpp += "        .default_value = 0.f,\n";
  addon_cpp += "        .label = \"Blowout\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.01f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .key = \"ColorGradeFlare\",\n";
  addon_cpp += "        .binding = &RENODX_TONE_MAP_FLARE,\n";
  addon_cpp += "        .default_value = 0.f,\n";
  addon_cpp += "        .label = \"Flare\",\n";
  addon_cpp += "        .section = \"Color Grading\",\n";
  addon_cpp += "        .max = 100.f,\n";
  addon_cpp += "        .is_enabled = []() { return RENODX_TONE_MAP_TYPE != 0.f; },\n";
  addon_cpp += "        .parse = [](float value) { return value * 0.02f; },\n";
  addon_cpp += "    },\n";
  addon_cpp += "    new renodx::utils::settings::Setting{\n";
  addon_cpp += "        .value_type = renodx::utils::settings::SettingValueType::TEXT,\n";
  addon_cpp += "        .label = std::string(\"Build: \") + renodx::utils::date::ISO_DATE_TIME,\n";
  addon_cpp += "        .section = \"About\",\n";
  addon_cpp += "    },\n";
  addon_cpp += "};\n\n";

  addon_cpp += "void OnPresetOff() {\n";
  addon_cpp += "  renodx::utils::settings::UpdateSettings({\n";
  addon_cpp += "      {\"ToneMapType\", 0.f},\n";
  addon_cpp += "      {\"ToneMapPeakNits\", 203.f},\n";
  addon_cpp += "      {\"ToneMapGameNits\", 203.f},\n";
  addon_cpp += "      {\"ToneMapUINits\", 203.f},\n";
  addon_cpp += "      {\"GammaCorrection\", 0.f},\n";
  addon_cpp += "      {\"ColorGradeExposure\", 1.f},\n";
  addon_cpp += "      {\"ColorGradeHighlights\", 50.f},\n";
  addon_cpp += "      {\"ColorGradeShadows\", 50.f},\n";
  addon_cpp += "      {\"ColorGradeContrast\", 50.f},\n";
  addon_cpp += "      {\"ColorGradeSaturation\", 50.f},\n";
  addon_cpp += "      {\"ColorGradeBlowout\", 0.f},\n";
  addon_cpp += "      {\"ColorGradeFlare\", 0.f},\n";
  addon_cpp += "  });\n";
  addon_cpp += "}\n\n";

  addon_cpp += "bool fired_on_init_swapchain = false;\n\n";
  addon_cpp += "void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {\n";
  addon_cpp += "  (void)resize;\n";
  addon_cpp += "  if (fired_on_init_swapchain) return;\n";
  addon_cpp += "  fired_on_init_swapchain = true;\n";
  addon_cpp += "  auto peak = renodx::utils::swapchain::GetPeakNits(swapchain);\n";
  addon_cpp += "  if (peak.has_value()) {\n";
  addon_cpp += "    settings[1]->default_value = peak.value();\n";
  addon_cpp += "    settings[1]->can_reset = true;\n";
  addon_cpp += "  }\n";
  addon_cpp += "}\n\n";
  addon_cpp += "}  // namespace\n\n";

  addon_cpp += "extern \"C\" __declspec(dllexport) constexpr const char* NAME = \"RenoDX\";\n";
  addon_cpp += std::format(
      "extern \"C\" __declspec(dllexport) constexpr const char* DESCRIPTION = \"RenoDX for {}\";\n\n",
      escape_cpp_string(input.game_name));

  addon_cpp += "BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {\n";
  addon_cpp += "  (void)lpv_reserved;\n";
  addon_cpp += "  switch (fdw_reason) {\n";
  addon_cpp += "    case DLL_PROCESS_ATTACH:\n";
  addon_cpp += "      if (!reshade::register_addon(h_module)) return FALSE;\n\n";
  addon_cpp += "      renodx::utils::settings::preset_strings = {\"Off\", \"Preset 1\"};\n";
  addon_cpp += "      renodx::mods::swapchain::use_resource_cloning = true;\n";
  addon_cpp += "      renodx::mods::shader::expected_constant_buffer_index = 13;\n";
  if (!input.graphics_api.empty()) {
    addon_cpp += std::format("      // Detected graphics API: {}\n", input.graphics_api);
  }
  addon_cpp += "\n";

  std::unordered_set<std::string> emitted_snippets;
  if (!input.upgrade_rules.empty()) {
    addon_cpp += "      // Pre-populated upgrade_targets for SDR bottlenecks found by TraceBackward:\n";
    for (const auto& rule : input.upgrade_rules) {
      if (rule.suggestion.cpp_snippet.empty()) continue;
      const bool inserted = emitted_snippets.insert(rule.suggestion.cpp_snippet).second;
      addon_cpp += std::format(
          "      // Bottleneck {} ({}, {}, tier '{}'){}\n",
          formatting::FormatHandle(rule.resource_handle),
          rule.format_name,
          rule.size,
          rule.suggestion.selected_tier,
          inserted ? "" : " [covered by identical rule above]");
      if (inserted) {
        addon_cpp += indent_lines(rule.suggestion.cpp_snippet, "      ");
      }
    }
    addon_cpp += "\n";
  } else {
    addon_cpp += "      // No non-swapchain 8/10-bit SDR bottlenecks found in the snapshot trace.\n\n";
  }

  addon_cpp += "      reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);\n";
  addon_cpp += "      break;\n";
  addon_cpp += "    case DLL_PROCESS_DETACH:\n";
  addon_cpp += "      reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);\n";
  addon_cpp += "      reshade::unregister_addon(h_module);\n";
  addon_cpp += "      break;\n";
  addon_cpp += "  }\n\n";
  addon_cpp += "  renodx::utils::settings::Use(fdw_reason, &settings, &OnPresetOff);\n";
  addon_cpp += "  renodx::mods::swapchain::Use(fdw_reason, &shader_injection);\n";
  addon_cpp += "  renodx::mods::shader::Use(fdw_reason, custom_shaders, &shader_injection);\n\n";
  addon_cpp += "  return TRUE;\n";
  addon_cpp += "}\n";

  const json metadata = {
      {"$schema", "https://cdn.jsdelivr.net/gh/clshortfuse/renodx/renodx-metadata-schema.json"},
      {"id", input.game_slug},
      {"title", input.game_name},
      {"author", input.author},
      {"architecture", input.architecture},
      {"maintainers", json::array({input.author})},
      {"status", "wip"},
      {"deploy", {{"architecture", json::array({input.architecture})}}},
  };

  return ScaffoldFiles{
      .shared_h = std::move(shared_h),
      .addon_cpp = std::move(addon_cpp),
      .metadata_json = metadata.dump(2) + "\n",
  };
}

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<frame_overview::Input(std::uint32_t device_index)> collect_frame_overview;
  std::function<upgrade_suggest::ResourceSnapshot(std::uint32_t device_index)> collect_resources;
  std::function<shader_similarity::FingerprintCollection(std::uint32_t device_index, std::uint32_t target_shader_hash)> collect_fingerprints;
  std::function<std::string(std::uint32_t device_index)> get_device_api;
  std::string architecture = (sizeof(void*) == 4u ? "x86" : "x64");
};

[[nodiscard]] inline ToolResult HandleScaffoldGameModTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.collect_frame_overview || !context.collect_resources) {
    throw std::runtime_error("The mod scaffold tool context is not configured.");
  }

  const auto game_slug = mcp_arguments::GetRequired<std::string>(arguments, "gameSlug");
  if (game_slug.empty()) {
    throw std::runtime_error("gameSlug must not be empty.");
  }
  for (const char ch : game_slug) {
    const bool valid = (ch >= 'a' && ch <= 'z')
                       || (ch >= '0' && ch <= '9')
                       || ch == '_'
                       || ch == '-';
    if (!valid) {
      throw std::runtime_error("gameSlug must contain only lowercase ASCII letters, digits, '_' or '-'.");
    }
  }

  const auto game_name = mcp_arguments::GetRequired<std::string>(arguments, "gameName");
  if (game_name.empty()) {
    throw std::runtime_error("gameName must not be empty.");
  }

  const auto output_dir_raw = mcp_arguments::GetRequired<std::string>(arguments, "outputDir");
  if (output_dir_raw.empty()) {
    throw std::runtime_error("outputDir must not be empty.");
  }
  auto output_dir = renodx::utils::path::FromUtf8(output_dir_raw);
  if (!output_dir.is_absolute()) {
    throw std::runtime_error("outputDir must be an absolute directory path.");
  }
  output_dir = output_dir.lexically_normal();

  const bool overwrite = mcp_arguments::GetOptional<bool>(arguments, "overwrite").value_or(false);
  const auto max_depth = mcp_arguments::ValidateRange(
      "maxDepth",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "maxDepth").value_or(resource_chain::DEFAULT_MAX_DEPTH),
      1u,
      resource_chain::MAX_ALLOWED_DEPTH);

  const auto shared_h_path = (output_dir / "shared.h").lexically_normal();
  const auto addon_cpp_path = (output_dir / "addon.cpp").lexically_normal();
  const auto metadata_json_path = (output_dir / "metadata.json").lexically_normal();

  if (!overwrite) {
    std::error_code ec;
    for (const auto& candidate_path : {shared_h_path, addon_cpp_path, metadata_json_path}) {
      if (std::filesystem::exists(candidate_path, ec)) {
        throw std::runtime_error(std::format(
            "Refusing to overwrite existing file '{}' (pass overwrite: true to replace).",
            renodx::utils::path::ToUtf8(candidate_path)));
      }
    }
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto snapshot = context.collect_frame_overview(device_index);
  const auto trace = resource_chain::TraceBackward(
      snapshot,
      0u,
      max_depth,
      resource_chain::MAX_ALLOWED_NODES);
  const auto resources = context.collect_resources(device_index);

  ScaffoldInput input = {
      .game_slug = game_slug,
      .game_name = game_name,
      .architecture = (context.architecture.empty() ? std::string("x64") : context.architecture),
      .graphics_api = (context.get_device_api ? context.get_device_api(device_index) : std::string{}),
  };

  json skipped_bottlenecks = json::array();
  for (const auto& bottleneck : trace.bottlenecks) {
    if (bottleneck.is_swapchain) continue;
    try {
      auto suggestion = upgrade_suggest::SuggestUpgradeRule(
          bottleneck.resource_handle,
          resources.resources,
          resources.swapchain_width,
          resources.swapchain_height);
      input.upgrade_rules.push_back(ScaffoldUpgradeRule{
          .resource_handle = bottleneck.resource_handle,
          .format_name = formatting::StreamToString(bottleneck.format),
          .size = resource_chain::internal::FormatTextureSize(
              bottleneck.type,
              bottleneck.width,
              bottleneck.height,
              bottleneck.depth_or_layers),
          .suggestion = std::move(suggestion),
      });
    } catch (const std::exception& exception) {
      skipped_bottlenecks.push_back(json{
          {"resourceHandle", formatting::FormatHandle(bottleneck.resource_handle)},
          {"reason", exception.what()},
      });
    }
  }

  std::unordered_set<std::uint32_t> seen_tonemap_hashes;
  std::unordered_set<std::uint32_t> seen_ui_hashes;
  for (const auto& node : trace.nodes) {
    const bool is_tonemap = std::ranges::find(node.role_hints, "tonemap_candidate") != node.role_hints.end();
    const bool is_ui = std::ranges::find(node.role_hints, "ui_overlay") != node.role_hints.end();
    if (!is_tonemap && !is_ui) continue;

    for (const auto& shader : node.shaders) {
      if (shader.hash == 0u) continue;
      if (is_tonemap && seen_tonemap_hashes.insert(shader.hash).second && input.tonemap_candidates.size() < 8u) {
        ScaffoldTonemapCandidate candidate = {
            .shader_hash = shader.hash,
            .draw_index = node.draw_index,
        };
        if (context.collect_fingerprints) {
          try {
            const auto fingerprints = context.collect_fingerprints(device_index, shader.hash);
            auto similar = shader_similarity::RankSimilarShaders(
                fingerprints.target,
                fingerprints.candidates,
                6u);
            std::erase_if(similar, [](const shader_similarity::SimilarShaderMatch& match) {
              return match.score < 0.35;
            });
            candidate.similar_shaders = std::move(similar);
          } catch (const std::exception&) {
            // Non-fatal: keep tonemap candidate without similarity matches.
          }
        }
        input.tonemap_candidates.push_back(std::move(candidate));
      }
      if (is_ui && seen_ui_hashes.insert(shader.hash).second && input.ui_candidates.size() < 16u) {
        input.ui_candidates.push_back(ScaffoldUiCandidate{
            .shader_hash = shader.hash,
            .draw_index = node.draw_index,
        });
      }
    }
  }

  const auto files = GenerateGameModFiles(input);

  std::error_code dir_error;
  std::filesystem::create_directories(output_dir, dir_error);
  if (dir_error) {
    throw std::runtime_error(std::format(
        "Failed to create outputDir '{}': {}",
        renodx::utils::path::ToUtf8(output_dir),
        dir_error.message()));
  }

  const auto write_text_file = [](const std::filesystem::path& file_path, std::string_view contents) {
    std::ofstream stream(file_path, std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) {
      throw std::runtime_error(std::format(
          "Failed to open '{}' for writing.",
          renodx::utils::path::ToUtf8(file_path)));
    }
    stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    stream.close();
    if (!stream.good()) {
      throw std::runtime_error(std::format(
          "Failed to write '{}'.",
          renodx::utils::path::ToUtf8(file_path)));
    }
  };

  write_text_file(shared_h_path, files.shared_h);
  write_text_file(addon_cpp_path, files.addon_cpp);
  write_text_file(metadata_json_path, files.metadata_json);

  json upgrade_rules_json = json::array();
  for (const auto& rule : input.upgrade_rules) {
    upgrade_rules_json.push_back(json{
        {"resourceHandle", formatting::FormatHandle(rule.resource_handle)},
        {"format", rule.format_name},
        {"newFormat", rule.suggestion.new_format},
        {"size", rule.size},
        {"selectedTier", rule.suggestion.selected_tier},
        {"matchingResourceCount", rule.suggestion.matching_resource_count},
    });
  }

  json tonemap_json = json::array();
  for (const auto& candidate : input.tonemap_candidates) {
    json siblings_json = json::array();
    for (const auto& sibling : candidate.similar_shaders) {
      siblings_json.push_back(json{
          {"shaderHash", formatting::FormatShaderHash(sibling.shader_hash)},
          {"score", sibling.score},
          {"reasons", sibling.reasons},
      });
    }
    tonemap_json.push_back(json{
        {"shaderHash", formatting::FormatShaderHash(candidate.shader_hash)},
        {"drawIndex", candidate.draw_index},
        {"similarShaders", std::move(siblings_json)},
    });
  }

  json ui_json = json::array();
  for (const auto& ui : input.ui_candidates) {
    ui_json.push_back(json{
        {"shaderHash", formatting::FormatShaderHash(ui.shader_hash)},
        {"drawIndex", ui.draw_index},
    });
  }

  return ToolResult{
      .text = std::format(
          "Scaffolded RenoDX mod '{}' ({}) in '{}' from device #{} snapshot: {} upgrade rule(s), {} tonemap candidate(s), {} UI shader(s).",
          input.game_name,
          input.game_slug,
          renodx::utils::path::ToUtf8(output_dir),
          device_index,
          input.upgrade_rules.size(),
          input.tonemap_candidates.size(),
          input.ui_candidates.size()),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"gameSlug", input.game_slug},
          {"gameName", input.game_name},
          {"architecture", input.architecture},
          {"graphicsApi", input.graphics_api},
          {"outputDir", renodx::utils::path::ToUtf8(output_dir)},
          {"files",
           {
               {"sharedH", renodx::utils::path::ToUtf8(shared_h_path)},
               {"addonCpp", renodx::utils::path::ToUtf8(addon_cpp_path)},
               {"metadataJson", renodx::utils::path::ToUtf8(metadata_json_path)},
           }},
          {"upgradeRulesCount", input.upgrade_rules.size()},
          {"upgradeRules", std::move(upgrade_rules_json)},
          {"skippedBottlenecks", std::move(skipped_bottlenecks)},
          {"tonemapCandidates", std::move(tonemap_json)},
          {"uiShaders", std::move(ui_json)},
      },
  };
}

}  // namespace renodx::addons::devkit::mcp::mod_scaffold
