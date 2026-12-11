#include <windows.h>

#include <d3d9.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <include/reshade.hpp>

#include "src/utils/exr.hpp"
#include "src/utils/float16.hpp"
#include "src/utils/format.hpp"
#include "src/addons/devkit/mcp/anomaly_monitor.hpp"
#include "src/addons/devkit/mcp/constant_diff.hpp"
#include "src/addons/devkit/mcp/draw_summary.hpp"
#include "src/addons/devkit/mcp/mod_scaffold.hpp"
#include "src/addons/devkit/mcp/resource_analysis.hpp"
#include "src/addons/devkit/mcp/resource_chain.hpp"
#include "src/addons/devkit/mcp/resource_handle.hpp"
#include "src/addons/devkit/mcp/shader_hash.hpp"
#include "src/addons/devkit/mcp/shader_inspection.hpp"
#include "src/addons/devkit/mcp/shader_similarity.hpp"
#include "src/addons/devkit/mcp/snapshot_tools.hpp"
#include "src/addons/devkit/mcp/test_patterns.hpp"
#include "src/addons/devkit/mcp/tonemap_compare.hpp"
#include "src/addons/devkit/mcp/ui_audit.hpp"
#include "src/addons/devkit/mcp/upgrade_suggest.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "devkit_mcp_tests";

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) {
  return true;
}

extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

namespace {

using renodx::utils::mcp::json;

int g_failures = 0;

void Check(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++g_failures;
  }
}

template <typename Fn>
void CheckThrows(Fn&& fn, std::string_view message) {
  bool threw = false;
  try {
    fn();
  } catch (const std::exception&) {
    threw = true;
  }
  Check(threw, message);
}

void TestResourceHandleAndShaderHash() {
  namespace resource_handle = renodx::addons::devkit::mcp::resource_handle;
  namespace shader_hash = renodx::addons::devkit::mcp::shader_hash;

  const auto missing = resource_handle::GetOptional(json::object(), "resourceHandle");
  Check(!missing.has_value(), "resource_handle::GetOptional returns nullopt when missing");

  const auto hex_prefixed = resource_handle::GetOptional(json{{"resourceHandle", "0x1234"}}, "resourceHandle");
  Check(hex_prefixed == 0x1234ull, "resource_handle::GetOptional parses 0x1234");

  const auto hex_unprefixed = resource_handle::GetOptional(json{{"resourceHandle", "1234"}}, "resourceHandle");
  Check(hex_unprefixed == 0x1234ull, "resource_handle::GetOptional parses unprefixed hex string 1234");

  const auto integer_handle = resource_handle::GetRequired(json{{"resourceHandle", 4660u}}, "resourceHandle");
  Check(integer_handle == 4660ull, "resource_handle::GetRequired parses unsigned integer");

  CheckThrows(
      []() { (void)resource_handle::GetRequired(json::object(), "resourceHandle"); },
      "resource_handle::GetRequired throws when key is missing");
  CheckThrows(
      []() { (void)resource_handle::GetOptional(json{{"resourceHandle", "0xZZZ"}}, "resourceHandle"); },
      "resource_handle::GetOptional throws on invalid hex");
  CheckThrows(
      []() { (void)resource_handle::GetOptional(json{{"resourceHandle", -1}}, "resourceHandle"); },
      "resource_handle::GetOptional throws on negative integer");

  const auto hash_hex = shader_hash::GetRequired(json{{"shaderHash", "0xABCD1234"}}, "shaderHash");
  Check(hash_hex == 0xABCD1234u, "shader_hash::GetRequired parses hex string");
  const auto hash_dec = shader_hash::GetRequired(json{{"shaderHash", "1234"}}, "shaderHash");
  Check(hash_dec == 1234u, "shader_hash::GetRequired parses decimal string");
  const auto hash_int = shader_hash::GetRequired(json{{"shaderHash", 5678u}}, "shaderHash");
  Check(hash_int == 5678u, "shader_hash::GetRequired parses integer");
  CheckThrows(
      []() { (void)shader_hash::GetRequired(json{{"shaderHash", "not_a_hash"}}, "shaderHash"); },
      "shader_hash::GetRequired throws on invalid string");
}

void TestResourceChain() {
  namespace resource_chain = renodx::addons::devkit::mcp::resource_chain;
  namespace frame_overview = renodx::addons::devkit::mcp::frame_overview;

  Check(resource_chain::IsSdrClampFormat(reshade::api::format::r8g8b8a8_unorm), "r8g8b8a8_unorm is SDR clamp format");
  Check(resource_chain::IsSdrClampFormat(reshade::api::format::r10g10b10a2_unorm), "r10g10b10a2_unorm is SDR clamp format");
  Check(!resource_chain::IsSdrClampFormat(reshade::api::format::r16g16b16a16_float), "r16g16b16a16_float is not SDR clamp format");

  const frame_overview::TextureInfo scene_rt = {
      .resource_handle = 0x100u,
      .view_handle = 0x101u,
      .type = reshade::api::resource_type::texture_2d,
      .format = reshade::api::format::r16g16b16a16_float,
      .original_format = reshade::api::format::r16g16b16a16_float,
      .width = 1920u,
      .height = 1080u,
      .depth_or_layers = 1u,
  };
  const frame_overview::TextureInfo tonemap_rt = {
      .resource_handle = 0x200u,
      .view_handle = 0x201u,
      .type = reshade::api::resource_type::texture_2d,
      .format = reshade::api::format::r8g8b8a8_unorm,
      .original_format = reshade::api::format::r8g8b8a8_unorm,
      .width = 1920u,
      .height = 1080u,
      .depth_or_layers = 1u,
  };
  const frame_overview::TextureInfo swapchain_rt = {
      .resource_handle = 0x300u,
      .view_handle = 0x301u,
      .type = reshade::api::resource_type::texture_2d,
      .format = reshade::api::format::r8g8b8a8_unorm,
      .original_format = reshade::api::format::r8g8b8a8_unorm,
      .width = 1920u,
      .height = 1080u,
      .depth_or_layers = 1u,
      .is_swapchain = true,
  };

  frame_overview::SnapshotData snapshot = {
      .snapshot_id = 1u,
      .swapchain_back_buffer = reshade::api::resource_desc(
          1920u,
          1080u,
          1u,
          1u,
          reshade::api::format::r8g8b8a8_unorm,
          1u,
          reshade::api::memory_heap::gpu_only,
          reshade::api::resource_usage::render_target),
      .commands = {
          frame_overview::Command{
              .draw_index = 10u,
              .kind = frame_overview::CommandKind::DRAW,
              .targets = {scene_rt},
              .blend_known = true,
              .blend_enabled = false,
              .shader_hash = 0x11111111u,
          },
          frame_overview::Command{
              .draw_index = 20u,
              .kind = frame_overview::CommandKind::DRAW,
              .targets = {tonemap_rt},
              .inputs = {scene_rt},
              .blend_known = true,
              .blend_enabled = false,
              .shader_hash = 0x22222222u,
          },
          frame_overview::Command{
              .draw_index = 30u,
              .kind = frame_overview::CommandKind::DRAW,
              .targets = {swapchain_rt},
              .inputs = {tonemap_rt},
              .blend_known = true,
              .blend_enabled = true,
              .shader_hash = 0x33333333u,
          },
      },
  };

  const auto trace = resource_chain::TraceBackward(snapshot, 0u, 16u, 64u);
  Check(trace.nodes.size() == 3u, "TraceBackward returns 3 nodes");
  if (trace.nodes.size() == 3u) {
    Check(trace.nodes[0].draw_index == 10u && trace.nodes[0].depth == 2u, "Node 0 is chronological scene pass at depth 2");
    Check(trace.nodes[1].draw_index == 20u && trace.nodes[1].depth == 1u, "Node 1 is chronological tonemap pass at depth 1");
    Check(trace.nodes[2].draw_index == 30u && trace.nodes[2].depth == 0u, "Node 2 is chronological UI/swapchain pass at depth 0");

    Check(!trace.nodes[0].targets[0].is_bottleneck, "Float scene target is not a bottleneck");
    Check(trace.nodes[1].targets[0].is_bottleneck, "8-bit UNORM tonemap target is a bottleneck");
    Check(trace.nodes[2].targets[0].is_bottleneck, "8-bit UNORM swapchain target is a bottleneck");

    const auto has_hint = [](const resource_chain::ChainNode& node, std::string_view hint) {
      return std::ranges::find(node.role_hints, hint) != node.role_hints.end();
    };
    Check(has_hint(trace.nodes[1], "tonemap_candidate"), "Node 1 has tonemap_candidate hint");
    Check(has_hint(trace.nodes[2], "swapchain_output"), "Node 2 has swapchain_output hint");
    Check(has_hint(trace.nodes[2], "ui_overlay"), "Node 2 has ui_overlay hint");
  }
  Check(trace.bottlenecks.size() == 2u, "TraceBackward records 2 SDR bottlenecks");
}

void TestConstantDiff() {
  namespace constant_diff = renodx::addons::devkit::mcp::constant_diff;

  auto pack_floats = [](std::initializer_list<float> values) {
    std::vector<std::uint8_t> bytes(values.size() * sizeof(std::uint32_t));
    std::size_t offset = 0u;
    for (float value : values) {
      const auto bits = std::bit_cast<std::uint32_t>(value);
      std::memcpy(bytes.data() + offset, &bits, sizeof(std::uint32_t));
      offset += sizeof(std::uint32_t);
    }
    return bytes;
  };

  auto before_bytes = pack_floats({1.0f, 2.0f, 0.0f});
  auto after_bytes = pack_floats({1.5f, 2.000001f, 0.0f});
  // Overwrite dword 2 with distinct uint32 bit patterns whose float difference exceeds epsilon.
  const std::uint32_t uint_before = 0x40000000u;
  const std::uint32_t uint_after = 0x41000000u;
  std::memcpy(before_bytes.data() + 8u, &uint_before, sizeof(std::uint32_t));
  std::memcpy(after_bytes.data() + 8u, &uint_after, sizeof(std::uint32_t));

  const constant_diff::CapturedDrawConstants before = {
      .draw_index = 1u,
      .values_source = "cpu_cache",
      .constant_buffers = {
          constant_diff::CapturedConstantBuffer{
              .slot = 0u,
              .space = 0u,
              .bytes = before_bytes,
              .variables = {
                  {.name = "exposure", .offset = 0u, .size = 4u},
                  {.name = "ignoredEpsilon", .offset = 4u, .size = 4u},
                  {.name = "flags", .offset = 8u, .size = 4u},
              },
          },
      },
      .push_constants = {
          constant_diff::CapturedPushConstants{
              .layout_index = 1u,
              .offset_dwords = 0u,
              .values = {std::bit_cast<std::uint32_t>(0.5f)},
              .variables = {{.name = "pushGain", .offset = 0u, .size = 4u}},
          },
      },
  };

  const constant_diff::CapturedDrawConstants after = {
      .draw_index = 2u,
      .values_source = "cpu_cache",
      .constant_buffers = {
          constant_diff::CapturedConstantBuffer{
              .slot = 0u,
              .space = 0u,
              .bytes = after_bytes,
              .variables = before.constant_buffers[0].variables,
          },
      },
      .push_constants = {
          constant_diff::CapturedPushConstants{
              .layout_index = 1u,
              .offset_dwords = 0u,
              .values = {std::bit_cast<std::uint32_t>(0.75f)},
              .variables = before.push_constants[0].variables,
          },
      },
  };

  const auto diff = constant_diff::DiffConstants(before, after, 1e-5f, 128u);
  Check(diff["totalChangedDwords"].get<std::size_t>() == 3u, "DiffConstants finds 2 CB changes + 1 push constant change");
  const auto& cb_changes = diff["constantBufferChanges"][0]["changes"];
  Check(cb_changes.size() == 2u, "CB change below epsilon is filtered out");
  Check(cb_changes[0]["variableName"] == "exposure", "CB dword 0 resolves variableName");
  Check(cb_changes[1]["variableName"] == "flags" && cb_changes[1]["afterUint"] == uint_after, "CB dword 2 tracks uint32 change");
  const auto& pc_changes = diff["pushConstantChanges"][0]["changes"];
  Check(pc_changes.size() == 1u && pc_changes[0]["variableName"] == "pushGain", "Push constant change resolves variableName");
}

void TestShaderSimilarity() {
  namespace shader_similarity = renodx::addons::devkit::mcp::shader_similarity;

  shader_similarity::ShaderFingerprint target = {
      .shader_hash = 0x1000u,
      .shader_type = "pixel",
      .resource_binds = {"t0", "t1", "b0"},
      .cbuffer_sizes = {64u},
      .primary_rt_width = 1920u,
      .primary_rt_height = 1080u,
  };
  shader_similarity::AnalyzeShaderTextFeatures(
      "dcl_resource_texture3d t1\n"
      "dp3 r0.x, r0.xyzx, l(0.2126, 0.7152, 0.0722, 0.0)\n"
      "pow r0.x, r0.x, l(2.2)\n"
      "clamp r0.x, r0.x, l(0.0), l(1.0)\n",
      &target);
  Check(target.uses_3d_lut, "AnalyzeShaderTextFeatures detects 3D LUT");
  Check(target.has_luma_weights, "AnalyzeShaderTextFeatures detects Rec.709 luma weights");
  Check(target.has_tonemap_ops, "AnalyzeShaderTextFeatures detects tonemap curve ops");

  shader_similarity::ShaderFingerprint similar = {
      .shader_hash = 0x2000u,
      .shader_type = "pixel",
      .resource_binds = {"t0", "t1", "b0"},
      .cbuffer_sizes = {64u},
      .primary_rt_width = 1920u,
      .primary_rt_height = 1080u,
      .uses_3d_lut = true,
      .has_luma_weights = true,
      .has_tonemap_ops = true,
  };
  shader_similarity::ShaderFingerprint unrelated = {
      .shader_hash = 0x3000u,
      .shader_type = "pixel",
      .resource_binds = {"t9"},
      .cbuffer_sizes = {256u},
      .primary_rt_width = 512u,
      .primary_rt_height = 512u,
  };

  const auto ranked = shader_similarity::RankSimilarShaders(target, {unrelated, similar}, 10u);
  Check(ranked.size() == 2u, "RankSimilarShaders returns both pixel candidates");
  if (ranked.size() == 2u) {
    Check(ranked[0].shader_hash == 0x2000u && ranked[0].score > ranked[1].score, "Similar shader ranks above unrelated shader");
  }
}

void TestCompilerDiagnostics() {
  namespace draw_summary = renodx::addons::devkit::mcp::draw_summary;

  const std::string_view log_text =
      "C:\\shaders\\fxc_test.hlsl(12,5): error X3004: undeclared identifier 'foo'\n"
      "dxc_test.hlsl:18:9: warning: implicit truncation of vector type\n"
      "pass.slang(25,1-4): error 30004: undefined identifier\n"
      "ERROR: C:\\shaders\\frag.glsl:42: 'bar' : undeclared identifier\n";

  const auto diags = draw_summary::ParseShaderCompilerDiagnostics(log_text);
  Check(diags.size() == 4u, "ParseShaderCompilerDiagnostics parses all 4 compiler formats");
  if (diags.size() == 4u) {
    Check(diags[0].file == "C:\\shaders\\fxc_test.hlsl" && diags[0].line == 12u && diags[0].column == 5u && diags[0].severity == "error",
          "FXC diagnostic parsed correctly");
    Check(diags[1].file == "dxc_test.hlsl" && diags[1].line == 18u && diags[1].column == 9u && diags[1].severity == "warning",
          "DXC colon diagnostic parsed correctly");
    Check(diags[2].file == "pass.slang" && diags[2].line == 25u && diags[2].column == 1u && diags[2].severity == "error",
          "slangc paren range diagnostic parsed correctly");
    Check(diags[3].file == "C:\\shaders\\frag.glsl" && diags[3].line == 42u && diags[3].severity == "error",
          "glslang diagnostic parsed correctly");
  }
}

void TestResourceAnalysisHeatmapAndSpatialDiff() {
  namespace resource_analysis = renodx::addons::devkit::mcp::resource_analysis;

  const float nan_val = std::numeric_limits<float>::quiet_NaN();
  const auto px_nan = resource_analysis::EncodeHeatmapPixel(nan_val, 0.f, 0.f, 0.f, false);
  Check((px_nan == std::array<std::uint8_t, 4>{255u, 0u, 0u, 255u}), "Heatmap NaN encodes to red");

  const auto px_neg = resource_analysis::EncodeHeatmapPixel(-0.5f, 0.2f, 0.2f, 0.f, false);
  Check((px_neg == std::array<std::uint8_t, 4>{32u, 96u, 255u, 255u}), "Heatmap negative encodes to blue");

  const auto px_sdr = resource_analysis::EncodeHeatmapPixel(0.5f, 0.5f, 0.5f, 0.f, false);
  Check(px_sdr[0] == px_sdr[1] && px_sdr[1] == px_sdr[2] && px_sdr[3] == 255u, "Heatmap SDR encodes to grayscale");

  const auto px_cyan = resource_analysis::EncodeHeatmapPixel(2.0f, 2.0f, 2.0f, 0.f, false);
  Check((px_cyan == std::array<std::uint8_t, 4>{0u, 220u, 255u, 255u}), "Heatmap 1-5x encodes to cyan");

  const auto px_yellow = resource_analysis::EncodeHeatmapPixel(8.0f, 8.0f, 8.0f, 0.f, false);
  Check((px_yellow == std::array<std::uint8_t, 4>{255u, 235u, 0u, 255u}), "Heatmap 5-12.5x encodes to yellow");

  const auto px_orange = resource_analysis::EncodeHeatmapPixel(20.0f, 20.0f, 20.0f, 0.f, false);
  Check((px_orange == std::array<std::uint8_t, 4>{255u, 128u, 0u, 255u}), "Heatmap 12.5-50x encodes to orange");

  const auto px_magenta = resource_analysis::EncodeHeatmapPixel(60.0f, 60.0f, 60.0f, 0.f, false);
  Check((px_magenta == std::array<std::uint8_t, 4>{255u, 0u, 255u, 255u}), "Heatmap >50x encodes to magenta");

  // 3x3 RGBA buffers: (0,0) unchanged; (1,1) -> HDR (+headroom); (2,1) -> negative; (2,2) -> NaN.
  const std::vector<float> buf_a = {
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
  };
  const std::vector<float> buf_b = {
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  2.0f, 2.0f, 2.0f, 1.0f, -0.2f, 0.2f, 0.2f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,  nan_val, 0.5f, 0.5f, 1.0f,
  };
  std::vector<std::uint8_t> diff_rgba;
  const auto diff = resource_analysis::ComputeSpatialDiff(
      3u,
      3u,
      buf_a,
      buf_b,
      resource_analysis::Signal::RAW,
      1e-4,
      &diff_rgba);

  Check(diff.total_pixels == 9u, "Spatial diff total_pixels == 9");
  Check(diff.changed_pixels == 3u, "Spatial diff changed_pixels == 3");
  Check(diff.has_changed_bbox && diff.bbox_x == 1u && diff.bbox_y == 1u && diff.bbox_width == 2u && diff.bbox_height == 2u,
        "Spatial diff bbox matches (1,1)-(2,2)");
  Check(diff.nan_inf_delta == 1, "Spatial diff nan_inf_delta == 1");
  Check(diff.negative_delta == 1, "Spatial diff negative_delta == 1");
  Check(diff.headroom_pixels_delta == 1, "Spatial diff headroom_pixels_delta == 1");
  Check(diff_rgba.size() == 3u * 3u * 4u, "Spatial diff emits non-empty RGBA8 diff image");
}

void TestCompactAndFieldsProjections() {
  namespace snapshot_tools = renodx::addons::devkit::mcp::snapshot_tools;
  namespace draw_summary = renodx::addons::devkit::mcp::draw_summary;
  namespace shader_inspection = renodx::addons::devkit::mcp::shader_inspection;
  namespace shader_summary = renodx::addons::devkit::mcp::shader_summary;

  draw_summary::DrawSummary sample_draw = {
      .index = 7u,
      .method = "DrawIndexed",
      .timestamp_ms = 12345,
      .srv_count = 1u,
      .render_target_count = 1u,
      .shader_hashes = {"0xAAAAAAAA"},
      .constant_buffers = std::vector<draw_summary::ConstantBufferSummary>{
          draw_summary::ConstantBufferSummary{
              .slot = 0u,
              .buffer_handle = "0x1",
              .values_source = "cpu_cache",
              .float_values = std::vector<float>{1.0f, 2.0f},
              .uint_values = std::vector<std::uint32_t>{0x3f800000u, 0x40000000u},
          },
      },
      .push_constants = std::vector<draw_summary::PushConstantSummary>{
          draw_summary::PushConstantSummary{
              .layout_handle = "0x2",
              .stages = "pixel_shader",
              .float_values = {0.5f},
              .uint_values = {0x3f000000u},
          },
      },
      .blend_state = draw_summary::BlendStateSummary{},
      .d3d9_state = draw_summary::D3D9StateSummary{.srgb_write_enable = true},
  };

  const snapshot_tools::ToolContext snap_ctx = {
      .get_device_count = []() { return std::size_t{1u}; },
      .get_selected_device_index = []() { return 0u; },
      .list_draws = [&](std::uint32_t) { return std::vector<draw_summary::DrawSummary>{sample_draw}; },
      .get_draw = [&](std::uint32_t, std::uint32_t, bool) { return sample_draw; },
  };

  const auto compact_list = snapshot_tools::HandleListDrawsTool(json{{"compact", true}}, snap_ctx);
  const auto& listed = compact_list.structured_content["draws"][0];
  Check(listed.contains("index") && listed.contains("method") && listed.contains("shaderHashes")
            && !listed.contains("timestampMs") && !listed.contains("srvCount"),
        "devkit_list_draws compact omits non-essential summary fields");

  const auto compact_draw = snapshot_tools::HandleGetDrawTool(json{{"drawIndex", 7u}, {"compact", true}}, snap_ctx);
  const auto& compact_sc = compact_draw.structured_content;
  Check(!compact_sc.contains("blendState") && !compact_sc.contains("d3d9State")
            && compact_sc.contains("pushConstants")
            && !compact_sc["constantBuffers"][0].contains("floatValues")
            && !compact_sc["constantBuffers"][0].contains("uintValues"),
        "devkit_get_draw compact omits bulky state and raw constant buffer value arrays");

  const auto projected_draw = snapshot_tools::HandleGetDrawTool(
      json{{"drawIndex", 7u}, {"fields", {"shaderHashes"}}},
      snap_ctx);
  const auto& proj_draw_sc = projected_draw.structured_content;
  Check(proj_draw_sc.contains("deviceIndex") && proj_draw_sc.contains("index")
            && proj_draw_sc.contains("shaderHashes") && !proj_draw_sc.contains("method"),
        "devkit_get_draw fields projects keys while preserving deviceIndex and index");

  const shader_inspection::ToolContext shader_ctx = {
      .resolve_device_index = [](const json&) { return 0u; },
      .get_shader_summary = [](std::uint32_t, std::uint32_t) {
        return shader_summary::TrackedShaderSummary{
            .hash = "0xAAAAAAAA",
            .hash_value = 0xAAAAAAAAu,
            .stage = "pixel",
            .source = "game",
        };
      },
  };
  const auto projected_shader = shader_inspection::HandleGetShaderTool(
      json{{"shaderHash", "0xAAAAAAAA"}, {"fields", {"shader"}}},
      shader_ctx);
  const auto& proj_shader_sc = projected_shader.structured_content;
  Check(proj_shader_sc.contains("shader") && !proj_shader_sc.contains("view") && !proj_shader_sc.contains("deviceIndex"),
        "devkit_get_shader fields projects structured_content keys");
}

void TestTonemapCompare() {
  namespace tonemap_compare = renodx::addons::devkit::mcp::tonemap_compare;
  namespace resource_analysis = renodx::addons::devkit::mcp::resource_analysis;

  const auto white_lab = tonemap_compare::LinearBt709ToOklab(1.0f, 1.0f, 1.0f);
  Check(std::abs(white_lab[0] - 1.0f) < 1e-4f && std::abs(white_lab[1]) < 1e-4f && std::abs(white_lab[2]) < 1e-4f,
        "LinearBt709ToOklab maps (1,1,1) to L~1, a~0, b~0");

  const auto neg_lab = tonemap_compare::LinearBt709ToOklab(-0.25f, 0.5f, 0.1f);
  Check(std::isfinite(neg_lab[0]) && std::isfinite(neg_lab[1]) && std::isfinite(neg_lab[2]),
        "LinearBt709ToOklab remains finite for negative out-of-gamut RGB");

  const auto red_lab = tonemap_compare::LinearBt709ToOklab(1.0f, 0.0f, 0.0f);
  Check(red_lab[1] > 0.2f, "LinearBt709ToOklab maps red to positive OKLab a");

  // 2x4 = 8 pixels in scRGB (1.0 = 80 nits):
  // 0-3: SDR pixels (<= 80 nits)
  // 4-5: Mid-highlight saturated reds (1.25x-5x SDR white: ~160 nits)
  // 6:   Bright-highlight saturated red (>5x SDR white: ~600 nits)
  // 7:   Peak-target pixel (1000 nits = 12.5 scRGB)
  const std::vector<float> baseline = {
      0.01f, 0.01f, 0.01f, 1.0f,
      0.20f, 0.20f, 0.20f, 1.0f,
      0.50f, 0.50f, 0.50f, 1.0f,
      0.80f, 0.80f, 0.80f, 1.0f,
      6.00f, 0.90f, 0.50f, 1.0f,
      6.00f, 0.90f, 0.50f, 1.0f,
      20.0f, 4.00f, 2.00f, 1.0f,
      12.5f, 12.5f, 12.5f, 1.0f,
  };

  // Candidate A: exact SDR match, hue twist (red -> yellow) in mid-highlights,
  // desaturation in bright highlight, plus NaN/negative tested separately.
  std::vector<float> cand_twisted = baseline;
  // Pixel 4 & 5: shift red toward yellow while staying > 80 nits (~220 nits)
  cand_twisted[4 * 4 + 0] = 3.5f;
  cand_twisted[4 * 4 + 1] = 2.8f;
  cand_twisted[4 * 4 + 2] = 0.2f;
  cand_twisted[5 * 4 + 0] = 3.5f;
  cand_twisted[5 * 4 + 1] = 2.8f;
  cand_twisted[5 * 4 + 2] = 0.2f;
  // Pixel 6: bright highlight desaturated near neutral gray (~580 nits)
  cand_twisted[6 * 4 + 0] = 7.6f;
  cand_twisted[6 * 4 + 1] = 7.2f;
  cand_twisted[6 * 4 + 2] = 7.0f;

  const auto m_twisted = tonemap_compare::EvaluateTonemapCandidate(
      "Twisted",
      4u,
      2u,
      baseline,
      cand_twisted,
      resource_analysis::Signal::SCRGB,
      1000.0);

  Check(m_twisted.total_pixels == 8u, "EvaluateTonemapCandidate counts 8 pixels");
  Check(m_twisted.sdr_median_abs_luma_delta < 1e-6 && m_twisted.sdr_mean_oklab_delta_e < 1e-4,
        "EvaluateTonemapCandidate confirms exact SDR fidelity when SDR pixels match");
  Check(m_twisted.highlight_mean_hue_shift_deg > 15.0 && m_twisted.highlight_p95_hue_shift_deg > 15.0,
        "EvaluateTonemapCandidate detects red->yellow highlight hue twist");
  Check(m_twisted.bright_highlight_chroma_ratio < 0.3,
        "EvaluateTonemapCandidate detects bright-highlight desaturation");
  Check(m_twisted.peak_clipped_percent > 10.0,
        "EvaluateTonemapCandidate detects pixels at >= 99% of peak target");
  Check(m_twisted.hdr_pixel_percent == 50.0,
        "EvaluateTonemapCandidate computes 50% HDR pixels");

  // Candidate B: SDR drift + NaN + negative RGB.
  std::vector<float> cand_broken = baseline;
  cand_broken[0 * 4 + 0] = -0.1f;  // negative RGB in shadow
  cand_broken[1 * 4 + 0] = 0.4f;
  cand_broken[1 * 4 + 1] = 0.4f;
  cand_broken[1 * 4 + 2] = 0.4f;
  cand_broken[2 * 4 + 0] = 0.7f;
  cand_broken[2 * 4 + 1] = 0.7f;
  cand_broken[2 * 4 + 2] = 0.7f;
  cand_broken[7 * 4 + 0] = std::numeric_limits<float>::quiet_NaN();

  const auto m_broken = tonemap_compare::EvaluateTonemapCandidate(
      "Broken",
      4u,
      2u,
      baseline,
      cand_broken,
      resource_analysis::Signal::SCRGB,
      1000.0);

  Check(m_broken.sdr_mean_oklab_delta_e > 2.0,
        "EvaluateTonemapCandidate reports SDR drift on shifted SDR pixels");
  Check(m_broken.nan_inf_count == 1u, "EvaluateTonemapCandidate counts NaN/Inf pixels");
  Check(m_broken.negative_rgb_count == 1u, "EvaluateTonemapCandidate counts negative-RGB pixels");
  Check(!m_broken.notes.empty(), "EvaluateTonemapCandidate emits factual notes");
}

void TestGeneratePatterns() {
  namespace test_patterns = renodx::addons::devkit::mcp::test_patterns;

  for (const std::string_view pattern : {"hdr_stress", "gray_ramp", "hue_sweep", "smpte_hdr"}) {
    const auto halfs = test_patterns::GeneratePatternRgba16f(pattern, 64u, 64u, 64.0f);
    Check(halfs.size() == 64u * 64u * 4u, "GeneratePatternRgba16f produces width * height * 4 half values");
    bool all_finite = true;
    for (const auto h : halfs) {
      if (!std::isfinite(renodx::utils::float16::Decode(h))) {
        all_finite = false;
        break;
      }
    }
    Check(all_finite, "GeneratePatternRgba16f outputs finite binary16 pixels");
  }

  const auto gray = test_patterns::GeneratePatternRgba16f("gray_ramp", 64u, 64u, 64.0f);
  const float left = renodx::utils::float16::Decode(gray[0]);
  const float right = renodx::utils::float16::Decode(gray[(63u * 4u)]);
  Check(left > 0.0f && left < 0.01f && std::abs(right - 64.0f) < 0.5f,
        "gray_ramp spans 0.0005 to max_linear");

  CheckThrows(
      []() { (void)test_patterns::GeneratePatternRgba16f("unknown_pattern", 64u, 64u, 64.0f); },
      "GeneratePatternRgba16f throws on unknown pattern");
}

void TestUiAudit() {
  namespace ui_audit = renodx::addons::devkit::mcp::ui_audit;
  namespace resource_analysis = renodx::addons::devkit::mcp::resource_analysis;

  // 2x2 scRGB (1.0 = 80 nits): 203 nits = 2.5375
  const float ui_203 = 203.0f / 80.0f;
  const std::vector<float> before = {
      0.2f, 0.2f, 0.2f, 1.0f,  0.2f, 0.2f, 0.2f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
  };
  const std::vector<float> after_ok = {
      0.2f, 0.2f, 0.2f, 1.0f,      ui_203, ui_203, ui_203, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,      ui_203, ui_203, ui_203, 1.0f,
  };
  const auto m_ok = ui_audit::EvaluateUiSeparation(
      2u, 2u, before, after_ok, resource_analysis::Signal::SCRGB, 203.0, 0.01);
  Check(m_ok.ui_pixel_count == 2u, "EvaluateUiSeparation isolates 2 UI pixels");
  Check(std::abs(m_ok.p95_ui_nits - 203.0) < 0.5, "EvaluateUiSeparation measures 203 nits");
  Check(!m_ok.likely_double_gamma && m_ok.status == "ok", "EvaluateUiSeparation reports ok for 203 nit UI");

  // Double-gamma dimmed UI (~2.5375 -> 2.5375^(1/2.2)? Or 80 nits * 0.2 -> 16 nits)
  const std::vector<float> after_dim = {
      0.2f, 0.2f, 0.2f, 1.0f,  0.5f, 0.5f, 0.5f, 1.0f,
      0.5f, 0.5f, 0.5f, 1.0f,  0.8f, 0.8f, 0.8f, 1.0f,
  };
  const auto m_dim = ui_audit::EvaluateUiSeparation(
      2u, 2u, before, after_dim, resource_analysis::Signal::SCRGB, 203.0, 0.01);
  Check(m_dim.likely_double_gamma && m_dim.status == "warning",
        "EvaluateUiSeparation flags dim UI as likelyDoubleGamma");

  const auto m_none = ui_audit::EvaluateUiSeparation(
      2u, 2u, before, before, resource_analysis::Signal::SCRGB, 203.0, 0.01);
  Check(m_none.ui_pixel_count == 0u && m_none.status == "no_ui_detected",
        "EvaluateUiSeparation reports no_ui_detected when frames match");
}

void TestModScaffold() {
  namespace mod_scaffold = renodx::addons::devkit::mcp::mod_scaffold;
  namespace upgrade_suggest = renodx::addons::devkit::mcp::upgrade_suggest;

  const mod_scaffold::ScaffoldInput input = {
      .game_slug = "test_game",
      .game_name = "Test Game",
      .author = "RenoDX",
      .architecture = "x64",
      .graphics_api = "d3d11",
      .upgrade_rules = {
          mod_scaffold::ScaffoldUpgradeRule{
              .resource_handle = 0x200u,
              .format_name = "r8g8b8a8_unorm",
              .size = "1920x1080",
              .suggestion = upgrade_suggest::SuggestionResult{
                  .new_format = "r16g16b16a16_float",
                  .selected_tier = "old_format+usage_include+dimensions",
                  .cpp_snippet = "renodx::mods::swapchain::resource_upgrade_infos.push_back({\n    .old_format = reshade::api::format::r8g8b8a8_unorm,\n});",
              },
          },
      },
      .tonemap_candidates = {
          mod_scaffold::ScaffoldTonemapCandidate{
              .shader_hash = 0x12345678u,
              .draw_index = 42u,
          },
      },
      .ui_candidates = {
          mod_scaffold::ScaffoldUiCandidate{
              .shader_hash = 0xAABBCCDDu,
              .draw_index = 99u,
          },
      },
  };

  const auto files = mod_scaffold::GenerateGameModFiles(input);
  Check(files.shared_h.find("SRC_TEST_GAME_SHARED_H_") != std::string::npos, "shared.h has expected guard");
  Check(files.shared_h.find("RENODX_PEAK_WHITE_NITS") != std::string::npos, "shared.h defines RENODX_PEAK_WHITE_NITS");
  Check(files.addon_cpp.find("0x12345678") != std::string::npos, "addon.cpp includes tonemap candidate hash");
  Check(files.addon_cpp.find("0xAABBCCDD") != std::string::npos, "addon.cpp includes UI shader hash");
  Check(files.addon_cpp.find("resource_upgrade_infos.push_back") != std::string::npos, "addon.cpp includes upgrade rule");
  const auto meta = json::parse(files.metadata_json);
  Check(meta["id"] == "test_game" && meta["title"] == "Test Game" && meta["architecture"] == "x64",
        "metadata.json contains id, title, architecture");
}

void TestAnomalyMonitor() {
  namespace anomaly_monitor = renodx::addons::devkit::mcp::anomaly_monitor;

  anomaly_monitor::MonitorState state = {};
  constexpr double SDR_WHITE = 80.0;

  // Frame 1: healthy HDR frame -> sets saw_hdr_frame = true, no anomalies.
  anomaly_monitor::EvaluateSampledFrame(&state, 1u, 0u, 0.0, 200.0, 450.0, SDR_WHITE);
  Check(state.saw_hdr_frame, "EvaluateSampledFrame marks saw_hdr_frame on peak > 1.5x SDR white");
  Check(state.events.empty(), "EvaluateSampledFrame emits no events on healthy HDR frame");

  // Frame 2: NaN/Inf spike.
  anomaly_monitor::EvaluateSampledFrame(&state, 2u, 3u, 0.0, 200.0, 450.0, SDR_WHITE);
  Check(state.events.size() == 1u && state.events.back().kind == anomaly_monitor::AnomalyKind::NAN_INF_SPIKE,
        "EvaluateSampledFrame flags NAN_INF_SPIKE when nan_inf_count > 0");

  // Frame 3: SDR clamp drop after HDR frame was observed.
  anomaly_monitor::EvaluateSampledFrame(&state, 3u, 0u, 0.0, 70.0, 80.0, SDR_WHITE);
  Check(state.events.size() == 2u && state.events.back().kind == anomaly_monitor::AnomalyKind::SDR_CLAMP_DROP,
        "EvaluateSampledFrame flags SDR_CLAMP_DROP when peak drops to SDR ceiling after HDR");

  // Frame 4: dark/fade frame reaching true black -> no SDR_CLAMP_DROP and no LIFTED_BLACK_FLOOR.
  anomaly_monitor::EvaluateSampledFrame(&state, 4u, 0u, 0.0, 1.0, 4.0, SDR_WHITE);
  Check(state.events.size() == 2u,
        "EvaluateSampledFrame does not flag dark fade frame reaching black");

  // Frame 5: dark/fade frame with lifted black floor.
  anomaly_monitor::EvaluateSampledFrame(&state, 5u, 0u, 0.8, 2.0, 3.0, SDR_WHITE);
  Check(state.events.size() == 3u && state.events.back().kind == anomaly_monitor::AnomalyKind::LIFTED_BLACK_FLOOR,
        "EvaluateSampledFrame flags LIFTED_BLACK_FLOOR on dark frame with elevated P1 luma");

  // Cap test: > 200 events keeps vector capped at MAX_EVENTS (200).
  for (std::uint64_t f = 6u; f <= 250u; ++f) {
    anomaly_monitor::EvaluateSampledFrame(&state, f, 1u, 0.0, 200.0, 450.0, SDR_WHITE);
  }
  Check(state.events.size() == anomaly_monitor::MAX_EVENTS,
        "EvaluateSampledFrame caps stored events at 200");
}

void TestExrReadRgba16fRoundTrip() {
  namespace test_patterns = renodx::addons::devkit::mcp::test_patterns;
  namespace exr = renodx::utils::exr;

  constexpr std::uint32_t WIDTH = 64u;
  constexpr std::uint32_t HEIGHT = 64u;
  const auto generated = test_patterns::GeneratePatternRgba16f("hdr_stress", WIDTH, HEIGHT, 64.0f);

  const auto temp_path = std::filesystem::temp_directory_path()
                         / std::format("renodx_devkit_mcp_test_roundtrip_{}.exr", GetCurrentProcessId());
  std::error_code ec;
  std::filesystem::remove(temp_path, ec);

  exr::WriteRgba16f<std::uint16_t>(temp_path, WIDTH, HEIGHT, generated);

  std::uint32_t read_width = 0u;
  std::uint32_t read_height = 0u;
  std::vector<std::uint16_t> read_pixels;
  exr::ReadRgba16f(temp_path, &read_width, &read_height, &read_pixels);

  std::filesystem::remove(temp_path, ec);

  Check(read_width == WIDTH && read_height == HEIGHT,
        "exr::ReadRgba16f preserves pattern dimensions");
  Check(read_pixels == generated,
        "exr::ReadRgba16f round-trips GeneratePatternRgba16f binary16 pixels bit-for-bit");

  CheckThrows(
      []() {
        std::uint32_t w = 0u;
        std::uint32_t h = 0u;
        std::vector<std::uint16_t> px;
        exr::ReadRgba16f(std::filesystem::temp_directory_path() / "nonexistent_renodx_test.exr", &w, &h, &px);
      },
      "exr::ReadRgba16f throws on missing file");
}

void TestUpgradeSuggest() {
  namespace upgrade_suggest = renodx::addons::devkit::mcp::upgrade_suggest;
  using format = reshade::api::format;
  using usage = reshade::api::resource_usage;

  const std::vector<upgrade_suggest::TrackedResourceEntry> resources = {
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x100u,
          .format = format::r8g8b8a8_unorm,
          .width = 1920u,
          .height = 1080u,
          .usage = usage::render_target | usage::shader_resource,
          .format_name = "r8g8b8a8_unorm",
      },
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x101u,
          .format = format::r8g8b8a8_unorm,
          .width = 512u,
          .height = 512u,
          .usage = usage::shader_resource,
          .format_name = "r8g8b8a8_unorm",
      },
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x102u,
          .format = format::r8g8b8a8_unorm,
          .width = 1024u,
          .height = 1024u,
          .usage = usage::render_target | usage::shader_resource,
          .format_name = "r8g8b8a8_unorm",
      },
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x103u,
          .format = format::r8g8b8a8_unorm,
          .width = 960u,
          .height = 540u,
          .usage = usage::render_target | usage::shader_resource,
          .format_name = "r8g8b8a8_unorm",
      },
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x104u,
          .format = format::r8g8b8a8_unorm,
          .width = 1920u,
          .height = 1080u,
          .usage = usage::render_target,
          .is_swapchain = true,
          .format_name = "r8g8b8a8_unorm",
      },
      upgrade_suggest::TrackedResourceEntry{
          .handle = 0x105u,
          .format = format::d24_unorm_s8_uint,
          .width = 1920u,
          .height = 1080u,
          .usage = usage::depth_stencil,
          .format_name = "d24_unorm_s8_uint",
      },
  };

  // 1. Progressive collision reduction across all four tiers + BACK_BUFFER dimensions detection.
  const auto full_res = upgrade_suggest::SuggestUpgradeRule(0x100u, resources, 1920u, 1080u);
  Check(full_res.evaluations.size() == 4u, "SuggestUpgradeRule evaluates 4 tiers when usage and dims exist");
  Check(full_res.evaluations[0].tier == "old_format" && full_res.evaluations[0].collision_count == 3u,
        "old_format tier sees 3 colliding resources (excluding swapchain)");
  Check(full_res.evaluations[1].tier == "old_format+usage_include" && full_res.evaluations[1].collision_count == 2u,
        "old_format+usage_include drops shader_resource-only collision");
  Check(full_res.evaluations[2].tier == "old_format+usage_include+aspect_ratio" && full_res.evaluations[2].collision_count == 1u,
        "old_format+usage_include+aspect_ratio drops 1:1 target collision");
  Check(full_res.evaluations[3].tier == "old_format+usage_include+dimensions" && full_res.evaluations[3].collision_count == 0u,
        "old_format+usage_include+dimensions eliminates half-res collision");
  Check(full_res.selected_tier == "old_format+usage_include+dimensions",
        "SuggestUpgradeRule selects narrowest non-colliding dimensions tier");
  Check(full_res.new_format == "r16g16b16a16_float",
        "SuggestUpgradeRule recommends r16g16b16a16_float for r8g8b8a8_unorm");
  Check(full_res.cpp_snippet.find(".dimensions = {.width = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER, "
                                  ".height = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER}") != std::string::npos,
        "SuggestUpgradeRule emits BACK_BUFFER dimensions when matching swapchain");
  Check(full_res.cpp_snippet.find(".usage_include = reshade::api::resource_usage::render_target") != std::string::npos,
        "SuggestUpgradeRule emits render_target usage_include");

  // 2. Half-res target emits explicit pixel dimensions instead of BACK_BUFFER.
  const auto half_res = upgrade_suggest::SuggestUpgradeRule(0x103u, resources, 1920u, 1080u);
  Check(half_res.selected_tier == "old_format+usage_include+dimensions",
        "SuggestUpgradeRule isolates half-res target by dimensions");
  Check(half_res.cpp_snippet.find(".dimensions = {.width = 960, .height = 540}") != std::string::npos,
        "SuggestUpgradeRule emits explicit dimensions for non-backbuffer size");

  // 3. When aspect_ratio already yields zero collisions, selects aspect_ratio with BACK_BUFFER.
  const std::vector<upgrade_suggest::TrackedResourceEntry> no_half_res = {resources[0], resources[1], resources[2]};
  const auto aspect_only = upgrade_suggest::SuggestUpgradeRule(0x100u, no_half_res, 1920u, 1080u);
  Check(aspect_only.selected_tier == "old_format+usage_include+aspect_ratio",
        "SuggestUpgradeRule prefers aspect_ratio over dimensions when collision count ties");
  Check(aspect_only.cpp_snippet.find(".aspect_ratio = renodx::mods::swapchain::ResourceUpgradeInfo::BACK_BUFFER") != std::string::npos,
        "SuggestUpgradeRule emits BACK_BUFFER aspect_ratio");

  // 4. When usage_include already yields zero collisions, selects old_format+usage_include with .ignore_size = true.
  const std::vector<upgrade_suggest::TrackedResourceEntry> unique_usage = {resources[0], resources[1]};
  const auto usage_only = upgrade_suggest::SuggestUpgradeRule(0x100u, unique_usage, 1920u, 1080u);
  Check(usage_only.selected_tier == "old_format+usage_include",
        "SuggestUpgradeRule stops at old_format+usage_include when unique");
  Check(usage_only.cpp_snippet.find(".ignore_size = true") != std::string::npos,
        "SuggestUpgradeRule emits ignore_size for usage-only tier");

  // 5. When format alone is unique, selects old_format.
  const std::vector<upgrade_suggest::TrackedResourceEntry> unique_format = {resources[0]};
  const auto format_only = upgrade_suggest::SuggestUpgradeRule(0x100u, unique_format, 1920u, 1080u);
  Check(format_only.selected_tier == "old_format",
        "SuggestUpgradeRule selects old_format when unique");
  Check(format_only.cpp_snippet.find(".usage_include") == std::string::npos
            && format_only.cpp_snippet.find(".ignore_size = true") != std::string::npos,
        "old_format tier omits usage_include and emits ignore_size");

  // 6. Refuses swapchain back buffers, depth-stencil resources, and unknown handles.
  CheckThrows([&]() { (void)upgrade_suggest::SuggestUpgradeRule(0x104u, resources, 1920u, 1080u); },
              "SuggestUpgradeRule throws for swapchain resource");
  CheckThrows([&]() { (void)upgrade_suggest::SuggestUpgradeRule(0x105u, resources, 1920u, 1080u); },
              "SuggestUpgradeRule throws for depth_stencil resource");
  CheckThrows([&]() { (void)upgrade_suggest::SuggestUpgradeRule(0xDEADu, resources, 1920u, 1080u); },
              "SuggestUpgradeRule throws for untracked resource");
}

}  // namespace

int main() {
  TestResourceHandleAndShaderHash();
  TestResourceChain();
  TestConstantDiff();
  TestShaderSimilarity();
  TestCompilerDiagnostics();
  TestResourceAnalysisHeatmapAndSpatialDiff();
  TestCompactAndFieldsProjections();
  TestTonemapCompare();
  TestGeneratePatterns();
  TestUiAudit();
  TestModScaffold();
  TestAnomalyMonitor();
  TestExrReadRgba16fRoundTrip();
  TestUpgradeSuggest();

  if (g_failures == 0) {
    std::cout << "PASS: all devkit_mcp_tests passed.\n";
    return 0;
  }
  std::cerr << "FAIL: " << g_failures << " check(s) failed.\n";
  return 1;
}
