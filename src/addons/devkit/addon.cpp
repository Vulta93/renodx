/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#define ImTextureID ImU64

#include <d3d11.h>
#include <d3d12.h>
#include <d3d9.h>
#include <Windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <cctype>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <deps/imgui/imgui.h>
#include <embed/shaders.h>
#include <include/reshade.hpp>

#include "../../utils/bitwise.hpp"
#include "../../utils/constants.hpp"
#include "../../utils/data.hpp"
#include "../../utils/date.hpp"
#include "../../utils/descriptor.hpp"
#include "../../utils/detour.hpp"
#include "../../utils/device.hpp"
#include "../../utils/device_proxy.hpp"
#include "../../utils/device_upgrade.hpp"
#include "../../utils/exr.hpp"
#include "../../utils/float16.hpp"
#include "../../utils/format.hpp"
#include "../../utils/gpu_fence.hpp"
#include "../../utils/icons.hpp"
#include "../../utils/mcp/server.hpp"
#include "../../utils/path.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/pipeline_layout.hpp"
#include "../../utils/png.hpp"
#include "../../utils/resource_replace.hpp"
#include "../../utils/resource_upgrade.hpp"
#include "../../utils/shader.hpp"
#include "../../utils/shader_compiler_directx.hpp"
#include "../../utils/shader_compiler_vulkan.hpp"
#include "../../utils/shader_compiler_watcher.hpp"
#include "../../utils/shader_decompiler_dxc.hpp"
#include "../../utils/shader_dump.hpp"
#include "../../utils/state.hpp"
#include "../../utils/string_view.hpp"
#include "../../utils/swapchain.hpp"
#include "../../utils/trace.hpp"
#include "./formatting.hpp"
#include "./mcp/anomaly_monitor.hpp"
#include "./mcp/constant_diff.hpp"
#include "./mcp/device_selection.hpp"
#include "./mcp/device_summary.hpp"
#include "./mcp/draw_summary.hpp"
#include "./mcp/gpu_timing.hpp"
#include "./mcp/live_shaders.hpp"
#include "./mcp/mod_scaffold.hpp"
#include "./mcp/mod_settings.hpp"
#include "./mcp/resource_analysis.hpp"
#include "./mcp/resource_chain.hpp"
#include "./mcp/resource_clone.hpp"
#include "./mcp/resource_view_summary.hpp"
#include "./mcp/runtime.hpp"
#include "./mcp/server_session.hpp"
#include "./mcp/shader_inspection.hpp"
#include "./mcp/shader_similarity.hpp"
#include "./mcp/shader_summary.hpp"
#include "./mcp/snapshot_tools.hpp"
#include "./mcp/split_screen.hpp"
#include "./mcp/swapchain_info.hpp"
#include "./mcp/texture_replace.hpp"
#include "./mcp/tonemap_compare.hpp"
#include "./mcp/ui_audit.hpp"
#include "./mcp/upgrade_suggest.hpp"
#include "./mcp/watch_region.hpp"
#include "./mcp/watch_region_opengl.hpp"
#include "./tools_path.hpp"

namespace {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;

namespace devkit_resource_analysis = renodx::addons::devkit::mcp::resource_analysis;
namespace devkit_resource_chain = renodx::addons::devkit::mcp::resource_chain;
namespace devkit_resource_clone = renodx::addons::devkit::mcp::resource_clone;
namespace devkit_resource_view_summary = renodx::addons::devkit::mcp::resource_view_summary;
namespace devkit_texture_replace = renodx::addons::devkit::mcp::texture_replace;
namespace devkit_watch_region = renodx::addons::devkit::mcp::watch_region;
namespace devkit_gpu_timing = renodx::addons::devkit::mcp::gpu_timing;
namespace devkit_constant_diff = renodx::addons::devkit::mcp::constant_diff;
namespace devkit_device_selection = renodx::addons::devkit::mcp::device_selection;
namespace devkit_device_summary = renodx::addons::devkit::mcp::device_summary;
namespace devkit_draw_summary = renodx::addons::devkit::mcp::draw_summary;
namespace devkit_frame_overview = renodx::addons::devkit::mcp::frame_overview;
namespace devkit_shader_inspection = renodx::addons::devkit::mcp::shader_inspection;
namespace devkit_shader_similarity = renodx::addons::devkit::mcp::shader_similarity;
namespace devkit_shader_summary = renodx::addons::devkit::mcp::shader_summary;
namespace devkit_live_shaders = renodx::addons::devkit::mcp::live_shaders;
namespace devkit_mcp_runtime = renodx::addons::devkit::mcp::runtime;
namespace devkit_mcp_server_session = renodx::addons::devkit::mcp::server_session;
namespace devkit_mod_scaffold = renodx::addons::devkit::mcp::mod_scaffold;
namespace devkit_snapshot_tools = renodx::addons::devkit::mcp::snapshot_tools;
namespace devkit_anomaly_monitor = renodx::addons::devkit::mcp::anomaly_monitor;
namespace devkit_split_screen = renodx::addons::devkit::mcp::split_screen;
namespace devkit_swapchain_info = renodx::addons::devkit::mcp::swapchain_info;
namespace devkit_tonemap_compare = renodx::addons::devkit::mcp::tonemap_compare;
namespace devkit_ui_audit = renodx::addons::devkit::mcp::ui_audit;
namespace devkit_upgrade_suggest = renodx::addons::devkit::mcp::upgrade_suggest;
namespace devkit_tools_path = renodx::addons::devkit::tools_path;

using renodx::addons::devkit::formatting::FormatHandle;
using renodx::addons::devkit::formatting::FormatPointer;
using renodx::addons::devkit::formatting::FormatShaderHash;
using renodx::addons::devkit::formatting::NarrowAscii;
using renodx::addons::devkit::formatting::StreamToString;

void RegisterDevkitMcpTools(renodx::utils::mcp::Server& server);

inline constexpr std::wstring_view DEVKIT_MCP_PIPE_PREFIX = L"renodx-devkit-mcp";

std::atomic<reshade::api::device*> snapshot_device = nullptr;
std::atomic<reshade::api::device*> snapshot_queued_device = nullptr;
std::atomic<uint32_t> snapshot_submission_counter = 0u;
// Numbers each command list recording (reset) and each snapshot started, so that a key or id names one of them only:
// D3D12/Vulkan lists can be reset and re-recorded within one frame, restarting their command numbers.
std::atomic<uint64_t> command_list_recordings = 0u;
std::atomic<uint64_t> snapshots_started = 0u;
// Never destroyed: on process termination the CRT would run its destructor, whose Stop touches locks and threads the
// terminated process left in any state. AddonUninit and DllMain stop it explicitly instead.
auto& devkit_mcp_session = *new devkit_mcp_server_session::Session(devkit_mcp_server_session::Create(DEVKIT_MCP_PIPE_PREFIX));
std::atomic<uint32_t> devkit_primary_device_api = 0u;

std::atomic_bool snapshot_trace_with_snapshot = false;
std::atomic_bool snapshot_pane_show_vertex_shaders = false;
std::atomic_bool snapshot_pane_show_pixel_shaders = true;
std::atomic_bool snapshot_pane_show_compute_shaders = true;
std::atomic_bool snapshot_pane_show_blends = true;
std::atomic_bool snapshot_pane_expand_all_nodes = true;
std::atomic_bool snapshot_pane_filter_resources_by_shader_use = true;
std::atomic_bool snapshot_pane_show_non_executed_command_lists = false;
std::atomic_bool shaders_pane_show_vertex_shaders = false;
std::atomic_bool shaders_pane_show_pixel_shaders = true;
std::atomic_bool shaders_pane_show_compute_shaders = true;
// On by default (no GPU cost measured at 0.1 ms resolution: one spot, DOOM 2016, RTX 5070 Ti; side effects in
// docs/DEVKIT_MCP.md): adds copy-source usage to the game's Vulkan images at creation, so devkit_watch_region can copy
// them.
std::atomic_bool watch_region_copy_source_usage = true;
// On by default (Gaetano, 2026-10-28; GPU cost not measured yet): adds copy-source usage to the game's Vulkan uniform
// buffers at creation, so snapshots can copy their values for devkit_get_draw.
std::atomic_bool constant_buffer_copy_source_usage = true;

// MCP waitForKey: the virtual key the one waiting tool call waits for (0 when none), and the presses OnReShadePresent saw
// for it.
struct CaptureKeyState {
  std::shared_mutex mutex;
  uint32_t armed_key = 0u;
  uint32_t presses = 0u;
};
CaptureKeyState capture_key_state;

std::atomic_uint32_t skip_draw_count = 0;

[[nodiscard]] bool SupportsSnapshotSubmissionOrder(reshade::api::device_api api) {
  return api == reshade::api::device_api::d3d12
         || api == reshade::api::device_api::vulkan;
}

void QueueSnapshotCapture(reshade::api::device* device) {
  snapshot_queued_device = device;
  if (snapshot_trace_with_snapshot.load()) {
    renodx::utils::trace::trace_scheduled_device = device;
  }
}
std::atomic_uint32_t device_data_index = 0;

struct ResourceBind {
  enum class BindType : std::uint8_t {
    SRV = 0,
    UAV = 1,
    CBV = 2,
  } type = BindType::SRV;
  uint32_t slot = 0;
  uint32_t space = 0;
};

// A named constant from the shader's own reflection (its disassembly, or the linked GL program's active uniforms): a
// DXBC or DXIL cbuffer member (words from the buffer start), an SM2/3 constant table entry (float and int register N
// at word 4 * N, bool register N at word N), a SPIR-V push constant block member (word = byte Offset / 4, as
// vkCmdPushConstants addresses it) or an OpenGL program uniform (word = 4 * location, where ReShade puts glUniform*
// values).
struct ConstantVariable {
  enum class RegisterSet : std::uint8_t {
    CONSTANT_BUFFER = 0,
    FLOAT4 = 1,
    INT4 = 2,
    BOOL = 3,
    PUSH_CONSTANT = 4,
    UNIFORM_LOCATION = 5,
  } register_set = RegisterSet::CONSTANT_BUFFER;
  uint32_t slot = 0;
  uint32_t space = 0;
  uint32_t first_word = 0;
  uint32_t word_count = 0;
  std::string name;
};

// The reflected constants that name a range of pushed values: their register set and, for D3D12 root constants, the
// constant buffer register and space the root parameter maps to.
struct ConstantVariableSource {
  ConstantVariable::RegisterSet register_set = ConstantVariable::RegisterSet::CONSTANT_BUFFER;
  uint32_t slot = 0;
  uint32_t space = 0;
};

using ShaderTextResult = std::variant<std::nullopt_t, std::exception, std::string>;

struct ShaderDetails {
  uint32_t shader_hash;
  std::vector<uint8_t> shader_data;
  ShaderTextResult disassembly = std::nullopt;
  ShaderTextResult decompilation = std::nullopt;
  std::optional<renodx::utils::shader::compiler::directx::DxilProgramVersion> program_version = std::nullopt;
  std::span<const uint8_t> addon_shader;
  std::optional<renodx::utils::shader::compiler::watcher::CustomShader> disk_shader = std::nullopt;
  reshade::api::pipeline_stage shader_type = static_cast<reshade::api::pipeline_stage>(0);
  std::optional<std::vector<ResourceBind>> resource_binds = std::nullopt;
  // Parsed with resource_binds and shared with every recorded draw of the shader; empty when the reflection was stripped.
  std::shared_ptr<const std::vector<ConstantVariable>> constant_variables;
  std::string entrypoint;

  bool bypass_draw = false;

  enum class ShaderSource : std::uint8_t {
    ORIGINAL_SHADER = 0,
    ADDON_SHADER = 1,
    DISK_SHADER = 2,
  } shader_source = ShaderSource::ORIGINAL_SHADER;

  constexpr static const char* SHADER_SOURCE_NAMES[] = {
      "Original",
      "Add-on",
      "File",
  };
  // The names devkit_set_shader_source takes and the MCP tools report.
  constexpr static const char* SHADER_SOURCE_MCP_NAMES[] = {
      "original",
      "addon",
      "file",
  };

  [[nodiscard]] bool HasCompiledDiskShader() const {
    return disk_shader.has_value() && !disk_shader->removed && disk_shader->IsCompilationOK();
  }

  [[nodiscard]] static std::optional<ShaderSource> ParseShaderSourceMcpName(std::string_view name) {
    for (size_t index = 0u; index < std::size(SHADER_SOURCE_MCP_NAMES); ++index) {
      if (name == SHADER_SOURCE_MCP_NAMES[index]) return static_cast<ShaderSource>(index);
    }
    return std::nullopt;
  }
};

struct PendingLiveShaderRequest {
  enum class Operation : std::uint8_t {
    LOAD = 0,
    UNLOAD = 1,
    SET_SOURCE = 2,
    SET_BYPASS = 3,
  } operation = Operation::LOAD;
  // LOAD.
  bool dry_run = false;
  // SET_SOURCE and SET_BYPASS.
  uint32_t shader_hash = 0u;
  // SET_SOURCE.
  ShaderDetails::ShaderSource source = ShaderDetails::ShaderSource::ORIGINAL_SHADER;
  // SET_BYPASS.
  bool bypass_draw = false;
  std::mutex mutex;
  std::condition_variable cv;
  bool started = false;
  bool canceled = false;
  bool completed = false;
  std::optional<ToolResult> result = std::nullopt;
};

struct ResourceViewDetails {
  reshade::api::resource_view resource_view = {0};
  reshade::api::resource_view_desc resource_view_desc;
  reshade::api::resource resource = {0};
  reshade::api::resource_desc resource_desc;
  reshade::api::resource_view clone_view = {0};
  reshade::api::resource_view_desc clone_view_desc;
  reshade::api::resource clone_resource = {0};
  reshade::api::resource_desc clone_resource_desc;
  std::string resource_reflection;
  std::string resource_view_reflection;
  std::optional<renodx::utils::resource::ResourceUploadSignature> initial_upload = std::nullopt;
  std::optional<renodx::utils::resource::ResourceUploadSignature> latest_upload = std::nullopt;
  bool is_swapchain = false;
  bool is_rtv_upgraded = false;
  bool is_res_upgraded = false;
  bool is_rtv_cloned = false;
  bool is_res_cloned = false;
  // The format the game created the resource with, before a RenoDX upgrade changed it in place.
  reshade::api::format original_format = reshade::api::format::unknown;
};

struct PipelineBindDetails {
  reshade::api::pipeline pipeline;
  reshade::api::pipeline_stage pipeline_stage;
  std::vector<uint32_t> shader_hashes;
  // Original hashes whose replacement was in effect when the draw was recorded: the pipeline was created with it, or
  // its bind-time replacement pipeline was built for that stage.
  std::vector<uint32_t> replaced_shader_hashes;
};

// 32-bit values pushed for one layout parameter and stage set (D3D12 root constants, Vulkan push constants, D3D9 shader
// constants, OpenGL uniforms). In command list state, values is indexed by value offset and first_written is the lowest
// offset written; in a recorded draw, values holds the captured words starting at offset first_written.
struct PushConstantValues {
  uint32_t first_written = UINT32_MAX;
  std::vector<uint32_t> values;
  // One flag per word of values: whether a push wrote it (gaps between writes are zero-filled).
  std::vector<bool> written;
  // Recorded draws only: values and written were cut at MAX_CAPTURED_PUSH_CONSTANT_VALUES words.
  bool values_truncated = false;
  // Recorded draws only: the reflected constants that name these values, std::nullopt when nothing does.
  std::optional<ConstantVariableSource> named_by = std::nullopt;
  // Recorded D3D9 draws only: float registers read from the device at the draw (Get*ShaderConstantF), not from pushes.
  bool read_from_device = false;
};

// Layout handle, layout parameter, stages and, on OpenGL, the program current when the glUniform* call was made (uniform
// values are program state, but ReShade reports them all through one context-wide layout); 0 on other APIs.
using PushConstantKey = std::tuple<uint64_t, uint32_t, reshade::api::shader_stage, uint32_t>;

// One D3D9 fixed-function texture stage, D3DTSS_* values as the device held them at the draw.
struct D3D9TextureStage {
  uint32_t stage = 0u;
  DWORD color_op = 0u;
  DWORD color_arg0 = 0u;
  DWORD color_arg1 = 0u;
  DWORD color_arg2 = 0u;
  DWORD alpha_op = 0u;
  DWORD alpha_arg0 = 0u;
  DWORD alpha_arg1 = 0u;
  DWORD alpha_arg2 = 0u;
  DWORD result_arg = 0u;
  // D3DTSS_CONSTANT, the value a D3DTA_CONSTANT argument reads (D3DCOLOR).
  DWORD constant = 0u;
  // D3DTSS_BUMPENVLSCALE and D3DTSS_BUMPENVLOFFSET, which D3DTOP_BUMPENVMAPLUMINANCE applies.
  float bump_luminance_scale = 0.f;
  float bump_luminance_offset = 0.f;
};

struct D3D9FixedFunction {
  // Stages up to the first whose COLOROP is D3DTOP_DISABLE.
  std::vector<D3D9TextureStage> stages;
  DWORD texture_factor = 0u;
  bool specular_enable = false;
  // The device had a pixel shader bound although the game bound none: an add-on drew this draw with its own shader.
  bool device_pixel_shader_bound = false;
};

// D3D9 state a port of the draw has to reproduce, as the device held it at the draw; default values are left out.
struct D3D9DrawState {
  DWORD fvf = 0u;
  // The vertex declaration's elements, without the D3DDECL_END terminator.
  std::vector<D3DVERTEXELEMENT9> vertex_elements;
  // D3DRS_ALPHAFUNC and D3DRS_ALPHAREF while D3DRS_ALPHATESTENABLE is set.
  std::optional<std::pair<DWORD, DWORD>> alpha_test = std::nullopt;
  struct TextureCoordinateIndex {
    uint32_t stage = 0u;
    DWORD value = 0u;
  };
  // Stages whose D3DTSS_TEXCOORDINDEX is not their own stage number (the default); fixed-function vertex processing only.
  std::vector<TextureCoordinateIndex> texture_coordinate_indexes;
  struct TextureTransform {
    uint32_t stage = 0u;
    DWORD flags = 0u;
    // D3DTS_TEXTUREn, which only fixed-function vertex processing applies (no vertex shader bound).
    std::optional<D3DMATRIX> matrix = std::nullopt;
  };
  std::vector<TextureTransform> texture_transforms;
  struct BumpEnvironment {
    uint32_t stage = 0u;
    std::array<float, 4> matrix = {};
    DWORD address_u = 0u;
  };
  std::vector<BumpEnvironment> bump_environments;
  struct SamplerFilter {
    uint32_t sampler = 0u;
    DWORD mag_filter = 0u;
    DWORD min_filter = 0u;
    bool srgb_texture = false;
  };
  // D3DRS_SRGBWRITEENABLE; std::nullopt when the read failed.
  std::optional<bool> srgb_write_enable = std::nullopt;
  std::vector<SamplerFilter> sampler_filters;
};

constexpr uint64_t MAX_CAPTURED_CONSTANT_BUFFER_BYTES = 4096u;
// The readback buffer for one snapshot's Vulkan uniform buffer copies; ranges past it are not copied.
constexpr uint64_t MAX_CONSTANT_BUFFER_COPY_BYTES = 32u * 1024u * 1024u;
constexpr size_t MAX_CAPTURED_PUSH_CONSTANT_VALUES = 1024u;

struct DrawDetails {
  enum class DrawMethods : std::uint8_t {
    PRESENT,
    DRAW,
    DRAW_INDEXED,
    DISPATCH,
    COPY,
    RESOLVE
  } draw_method;

  std::chrono::time_point<std::chrono::system_clock> timestamp;
  uint64_t cmd_list_handle = 0u;
  uint32_t cmd_list_draw_index = 0u;
  uint64_t cmd_list_recording = 0u;
  uint32_t submission_order = 0u;
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> srv_binds;
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> uav_binds;
  std::map<std::pair<uint32_t, uint32_t>, reshade::api::buffer_range> constants;
  enum class ConstantBufferValuesSource : std::uint8_t {
    UNSUPPORTED_API,
    CPU_CACHE,
    CPU_MAPPED,
    GPU_COPY,
  };
  ConstantBufferValuesSource constant_buffer_values_source = ConstantBufferValuesSource::UNSUPPORTED_API;
  // Copied while the draw is recorded, since games rewrite the same constant buffer between draws. std::nullopt is a
  // buffer the constants tracker does not know (CPU_CACHE: Trace Constant Buffers off at startup) or one that was not
  // read (CPU_MAPPED: untracked or released, not a buffer, GPU-only or reserved, empty, or Map failed). GPU_COPY
  // (Vulkan) entries start as std::nullopt and get their bytes from the copy read back after the snapshot frame.
  std::map<std::pair<uint32_t, uint32_t>, std::optional<std::vector<uint8_t>>> constant_buffer_bytes;
  std::map<PushConstantKey, PushConstantValues> push_constants;
  std::map<uint32_t, ResourceViewDetails> render_targets;
  std::vector<PipelineBindDetails> pipeline_binds;
  std::optional<reshade::api::blend_desc> blend_desc = std::nullopt;
  std::optional<reshade::api::rasterizer_desc> rasterizer_desc = std::nullopt;
  // D3D9 draws the game issued without a pixel shader.
  std::optional<D3D9FixedFunction> d3d9_fixed_function = std::nullopt;
  // Every D3D9 draw (not on a pure device).
  std::optional<D3D9DrawState> d3d9_state = std::nullopt;
  std::optional<std::vector<ResourceBind>> resource_binds = std::nullopt;
  std::shared_ptr<const std::vector<ConstantVariable>> constant_variables;
  // D3D9: the vertex shader's constant table, which names its float constants.
  std::shared_ptr<const std::vector<ConstantVariable>> vertex_constant_variables;

  reshade::api::resource copy_source = {0u};
  reshade::api::resource copy_destination = {0u};

  [[nodiscard]] bool IsDraw() const {
    switch (draw_method) {
      case DrawMethods::DRAW:         return true;
      case DrawMethods::DRAW_INDEXED: return true;
      default:                        return false;
    }
  };

  [[nodiscard]] bool IsDispatch() const {
    return draw_method == DrawMethods::DISPATCH;
  };

  [[nodiscard]] bool HasUnknownSubmissionOrder() const {
    return submission_order == 0u;
  }

  [[nodiscard]] std::string DrawMethodString() const {
    switch (draw_method) {
      case DrawMethods::PRESENT:      return "Present";
      case DrawMethods::DRAW:         return "Draw";
      case DrawMethods::DRAW_INDEXED: return "DrawIndexed";
      case DrawMethods::DISPATCH:     return "Dispatch";
      case DrawMethods::COPY:         return "Copy";
      case DrawMethods::RESOLVE:      return "Resolve";
      default:                        return "Unknown";
    }
  }
};

struct SnapshotResourceUsage {
  int first_snapshot_index = -1;
  bool seen_srv = false;
  bool seen_uav = false;
  bool seen_rtv = false;
};

struct SnapshotRow {
  enum class Kind : std::uint8_t {
    DRAW,
    CONSTANT_BUFFER,
    SHADER,
    SRV,
    SRV_RESOURCE,
    SRV_DIMENSIONS,
    UAV,
    UAV_RESOURCE,
    UAV_DIMENSIONS,
    RTV,
    RTV_RESOURCE,
    RTV_DIMENSIONS,
    RTV_BLEND,
    RTV_WRITE_MASK,
    COPY_SOURCE,
    COPY_DESTINATION,
  } kind = Kind::DRAW;

  std::uint8_t depth = 0;
  int parent_row_index = -1;
  int draw_index = -1;
  int id_seed = 0;
  bool is_tree = false;
  bool default_open = false;
  bool cached_open = false;
  uint32_t slot = 0;
  uint32_t space = 0;
  uint32_t rtv_index = 0;
  uint32_t shader_hash = 0;
  const DrawDetails* draw_details = nullptr;
  const reshade::api::buffer_range* buffer_range = nullptr;
  const PipelineBindDetails* pipeline_bind = nullptr;
  const ResourceViewDetails* resource_view_details = nullptr;
  reshade::api::resource resource = {0u};
};

struct __declspec(uuid("3224946b-5c5f-478a-8691-83fbb9f88f1b")) CommandListData {
  // State
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> pixel_srv_binds;
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> pixel_uav_binds;
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> compute_srv_binds;
  std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails> compute_uav_binds;
  std::map<std::pair<uint32_t, uint32_t>, reshade::api::buffer_range> pixel_constants;
  std::map<std::pair<uint32_t, uint32_t>, reshade::api::buffer_range> compute_constants;
  std::map<PushConstantKey, PushConstantValues> push_constants;
  // The value of snapshots_started when push_constants was last emptied.
  uint64_t push_constants_snapshot_id = 0u;
  std::map<uint32_t, ResourceViewDetails> render_targets;
  std::optional<reshade::api::blend_desc> blend_desc = std::nullopt;
  std::optional<reshade::api::rasterizer_desc> rasterizer_desc = std::nullopt;
  uint32_t draw_counter = 0u;
  // Which recording of the command list this is (see command_list_recordings).
  uint64_t recording = 0u;

  // std::vector<PipelineBindDetails> pipeline_binds;
};

ResourceViewDetails GetResourceViewDetails(reshade::api::resource_view resource_view, reshade::api::device* device) {
  ResourceViewDetails details = {
      .resource_view = resource_view,
      // .resource_view_desc = device->get_resource_view_desc(resource_view),
      // .resource = device->get_resource_from_view(resource_view),
  };
  reshade::api::resource original_resource = {0u};
  bool resource_view_destroyed = false;
  const auto found_resource_view_info = renodx::utils::resource::GetResourceViewInfo(resource_view, [&](const renodx::utils::resource::ResourceViewInfo& resource_view_info) {
    details.resource_view_desc = resource_view_info.desc;
    details.clone_view = resource_view_info.clone;
    details.clone_view_desc = resource_view_info.clone_desc;
    details.is_rtv_upgraded = resource_view_info.upgraded;
    details.is_rtv_cloned = resource_view_info.clone.handle != 0u;
    original_resource = resource_view_info.original_resource;
    resource_view_destroyed = resource_view_info.destroyed;
  });
  if (!found_resource_view_info) return details;
  auto device_api = device->get_api();

  if (!resource_view_destroyed) {
    auto resource_view_reflection = renodx::utils::trace::GetDebugName(device_api, resource_view);
    if (resource_view_reflection.has_value()) {
      details.resource_view_reflection = resource_view_reflection.value();
    }
  }

  bool resource_destroyed = false;
  const auto found_resource_info = renodx::utils::resource::GetResourceInfo(original_resource, [&](const renodx::utils::resource::ResourceInfo& resource_info) {
    details.resource = resource_info.resource;
    details.resource_desc = resource_info.desc;
    details.clone_resource = resource_info.clone;
    details.clone_resource_desc = resource_info.clone_desc;
    details.is_res_upgraded = resource_info.upgraded;
    details.is_res_cloned = resource_info.clone_enabled;
    details.original_format = (resource_info.upgraded ? resource_info.fallback_desc.texture.format : resource_info.desc.texture.format);
    details.is_swapchain = resource_info.is_swap_chain;
    details.initial_upload = resource_info.initial_upload;
    details.latest_upload = resource_info.latest_upload;
    resource_destroyed = resource_info.destroyed;
  });
  if (!found_resource_info) {
    details.is_swapchain = false;
    details.is_res_upgraded = false;
    details.is_res_cloned = false;
  } else if (!resource_destroyed) {
    auto resource_reflection = renodx::utils::trace::GetDebugName(device_api, details.resource);
    if (resource_reflection.has_value()) {
      details.resource_reflection = resource_reflection.value();
    }
  }

  return details;
}

// devkit_shader_coverage: which replaced shaders (a game mod's or a live file) drew while a recording ran.
struct ShaderCoverageEntry {
  uint64_t draws = 0u;
  uint64_t frames_seen = 0u;
  uint64_t first_frame = 0u;
  uint64_t last_frame = 0u;
};

struct ShaderCoverage {
  std::shared_mutex mutex;
  uint64_t frame = 0u;
  std::chrono::steady_clock::time_point started;
  std::chrono::steady_clock::time_point stopped;
  // Replaced hashes at start, with where the replacement comes from ("addon", "file" or both).
  std::unordered_map<uint32_t, std::string> watched;
  std::unordered_map<uint32_t, ShaderCoverageEntry> entries;
};

struct __declspec(uuid("0190ec1a-2e19-74a6-ad41-4df0d4d8caed")) DeviceData {
  reshade::api::device* device;
  // The latest snapshot started on this device (see snapshots_started).
  uint64_t snapshot_id = 0u;
  // The latest snapshot whose end-of-frame processing (sorting, usage maps) finished on this device.
  uint64_t completed_snapshot_id = 0u;
  std::unordered_map<uint32_t, ShaderDetails> shader_details;
  // std::vector<CommandListData> command_list_data;
  std::vector<DrawDetails> draw_details_list;
  std::unordered_map<uint64_t, std::vector<size_t>> draw_detail_indexes_by_cmd_list;
  std::unordered_set<uint64_t> live_pipelines;
  std::unordered_map<uint64_t, std::unordered_map<reshade::api::format, reshade::api::resource_view>> preview_srvs;
  std::shared_mutex mutex;
  std::unordered_map<uint64_t, reshade::api::blend_desc> pipeline_blends;
  // OpenGL uniform names per program, read once per snapshot (program names can be reused between snapshots).
  std::unordered_map<uint32_t, std::shared_ptr<const std::vector<ConstantVariable>>> gl_program_uniforms;
  // D3D12 constant buffer ranges read during the running snapshot, keyed by buffer, offset, captured size and command list
  // recording (unique across command lists): the draws of one recording sharing a range (per-view or per-pass buffers)
  // read its upload memory, slow to read from the CPU, only once. They all execute after the recording, so they normally
  // read the same bytes; another recording can run after the game rewrote the range. Only successful reads are kept.
  std::map<std::tuple<uint64_t, uint64_t, uint64_t, uint64_t>, std::vector<uint8_t>> snapshot_mapped_constant_buffer_bytes;

  reshade::api::effect_runtime* runtime = nullptr;
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> pending_resource_analysis_requests;
  // measurePoint 'frame_end' requests, processed in reshade_present.
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> pending_frame_end_resource_analysis_requests;
  // Vulkan frame_end requests whose back-buffer copy was recorded in reshade_present, analyzed in finish_present.
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> pending_vulkan_frame_end_analyses;
  std::deque<std::shared_ptr<PendingLiveShaderRequest>> pending_live_shader_requests;

  std::unordered_map<uint32_t, std::set<uint32_t>> shader_draw_indexes;
  std::unordered_map<uint64_t, SnapshotResourceUsage> resource_usage_by_handle;
  std::vector<SnapshotRow> snapshot_rows;
  uint32_t snapshot_row_layout_key = 0u;
  uint32_t snapshot_rows_generation = 0u;
  bool snapshot_rows_valid = false;
  std::unordered_map<reshade::api::swapchain*, reshade::api::swapchain_desc> swapchain_descs;
  std::unordered_map<reshade::api::swapchain*, HWND> swapchain_windows;
  reshade::api::swapchain* primary_swapchain = nullptr;
  std::optional<reshade::api::swapchain_desc> primary_swapchain_desc = std::nullopt;
  HWND primary_swapchain_hwnd = nullptr;
  bool primary_swapchain_is_flip = false;

  struct SwapchainNativeState {
    uint64_t swapchain_handle = 0u;
    HWND hwnd = nullptr;
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t buffer_count = 0u;
    reshade::api::format format = reshade::api::format::unknown;
    std::optional<DXGI_FORMAT> dxgi_format = std::nullopt;
    std::optional<DXGI_SWAP_EFFECT> dxgi_swap_effect = std::nullopt;
    uint32_t flags = 0u;
    bool is_flip = false;
    reshade::api::color_space reshade_color_space = reshade::api::color_space::unknown;
    std::optional<DXGI_COLOR_SPACE_TYPE> tracked_set_color_space = std::nullopt;
    std::optional<devkit_swapchain_info::DisplayHdrInfo> cached_display = std::nullopt;
    uint64_t last_output_refresh_present = 0u;
  };
  std::unordered_map<reshade::api::swapchain*, SwapchainNativeState> swapchain_native_states;
  reshade::api::swapchain* primary_telemetry_swapchain = nullptr;
  uint64_t present_count = 0u;
  bool is_d3d9_ex = false;
  // D3DCREATE_PUREDEVICE, reported by devkit_status: Direct3D documents no Get* state calls for it, but in Prince of
  // Persia: The Sands of Time (GOG, Windows 11) the runtime answered them correctly, so the snapshot reads its state too.
  bool is_d3d9_pure_device = false;
  // The D3D11 device a RenoDX Display Proxy presents the game's frames on. It is listed only for the measuring tools
  // (devkit_analyze_resource, devkit_watch_region): no snapshots, shader tracking, live shaders or clones.
  bool is_display_proxy = false;
  // Views the Devkit creates on the Display Proxy's back buffers. The proxy draws through the ReShade API, which raises
  // no init_resource_view, so without these the back buffers have no tracked view for the measuring tools. The back
  // buffer and its desc are kept for devkit_status, which runs on the MCP thread and must not call the proxy's
  // single-threaded D3D11 device.
  struct DisplayProxyBackBufferView {
    reshade::api::resource_view view = {0u};
    reshade::api::resource back_buffer = {0u};
    reshade::api::resource_desc back_buffer_desc;
  };
  std::unordered_map<reshade::api::swapchain*, std::vector<DisplayProxyBackBufferView>> display_proxy_back_buffer_views;
  bool has_synced_addon_shaders = false;
  devkit_watch_region::Watcher watch_region_watcher;
  devkit_gpu_timing::Timer gpu_timing_timer;

  ShaderDetails* GetShaderDetails(uint32_t shader_hash) {
    // assert(shader_hash != 0u);
    if (auto pair = shader_details.find(shader_hash);
        pair != shader_details.end()) {
      return &pair->second;
    }

    auto [iterator, is_new] = shader_details.emplace(shader_hash, shader_hash);
    return &iterator->second;
  }

  // Read on every draw; the recording itself is guarded by shader_coverage.mutex. watched only changes while this is false.
  std::atomic_bool shader_coverage_active = false;
  ShaderCoverage shader_coverage;

  // Read on every draw; state is guarded by anomaly_monitor.mutex.
  std::atomic_bool anomaly_monitor_active = false;
  devkit_anomaly_monitor::MonitorState anomaly_monitor;

  struct SplitScreenState {
    std::shared_mutex mutex;
    bool enabled = false;
    float position = 0.5f;
    bool capture_requested = false;
    bool clear_requested = false;
    reshade::api::resource baseline_texture = {0u};
    uint32_t baseline_width = 0u;
    uint32_t baseline_height = 0u;
    reshade::api::format baseline_format = reshade::api::format::unknown;
  };
  SplitScreenState split_screen;

  // Vulkan snapshot constant values: the uniform buffer ranges copied at the snapshot frame's present, read back in
  // finish_present (FinishConstantBufferReadback). Keyed by the bound range (buffer, offset, size as bound): the offset
  // in readback_buffer and the bytes copied.
  struct ConstantBufferReadback {
    uint64_t snapshot_id = 0u;
    reshade::api::resource readback_buffer = {0u};
    // The effect runtime's queue the copies were recorded on, and the queue that presented the snapshot frame, whose
    // finish_present reads them back.
    reshade::api::command_queue* copy_queue = nullptr;
    reshade::api::command_queue* present_queue = nullptr;
    std::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::pair<uint64_t, uint64_t>> copied_ranges;
  };
  std::optional<ConstantBufferReadback> constant_buffer_readback = std::nullopt;
};

[[nodiscard]] std::vector<uint8_t> LoadShaderDataForShaderHash(reshade::api::device* device, uint32_t shader_hash) {
  reshade::api::pipeline pipeline = {0};

  renodx::utils::shader::GetShaderPipelineHandles(
      device, shader_hash, [&](const auto& pipeline_handles) {
        if (pipeline_handles.empty()) return;
        pipeline = {*pipeline_handles.begin()};
      });
  if (pipeline.handle == 0u) {
    throw std::runtime_error("Shader data not found.");
  }

  auto shader_data = renodx::utils::shader::GetShaderData(pipeline, shader_hash);
  if (!shader_data.has_value()) throw std::runtime_error("Invalid shader selection");
  return shader_data.value();
}

void EnsureShaderDataForShaderDetails(reshade::api::device* device, ShaderDetails* shader_details) {
  if (!shader_details->shader_data.empty()) return;

  shader_details->shader_data = LoadShaderDataForShaderHash(device, shader_details->shader_hash);
}

[[nodiscard]] ShaderTextResult BuildDisassemblyForShaderData(
    reshade::api::device* device,
    std::vector<uint8_t>& shader_data) {
  try {
    if (renodx::utils::device::IsDirectX(device)) {
      return renodx::utils::shader::compiler::directx::DisassembleShader(shader_data);
    }
    if (device->get_api() == reshade::api::device_api::opengl) {
      return std::string(shader_data.data(), shader_data.data() + shader_data.size());
    }
    if (device->get_api() == reshade::api::device_api::vulkan) {
      return renodx::utils::shader::compiler::vulkan::DisassembleSpirv(shader_data);
    }
    throw std::runtime_error("Unsupported device API.");
  } catch (const std::exception& e) {
    return e;
  }
}

struct ShaderTextSections {
  ShaderTextResult disassembly = std::nullopt;
  ShaderTextResult decompilation = std::nullopt;
};

void RunCmdDecompiler(const std::filesystem::path& cmd_decompiler_path,
                      const std::filesystem::path& input_path,
                      const std::filesystem::path& working_directory) {
  auto command_line = std::format(
      L"\"{}\" -D \"{}\"",
      cmd_decompiler_path.wstring(),
      input_path.wstring());

  STARTUPINFOW startup_info = {};
  startup_info.cb = sizeof(startup_info);
  PROCESS_INFORMATION process_info = {};

  if (CreateProcessW(
          cmd_decompiler_path.c_str(),
          command_line.data(),
          nullptr,
          nullptr,
          FALSE,
          CREATE_NO_WINDOW,
          nullptr,
          working_directory.c_str(),
          &startup_info,
          &process_info)
      == 0) {
    throw std::runtime_error(std::format("Failed to start cmd_Decompiler.exe: {}", GetLastError()));
  }

  const auto close_process_handles = [&process_info]() {
    CloseHandle(process_info.hThread);
    CloseHandle(process_info.hProcess);
  };

  if (WaitForSingleObject(process_info.hProcess, INFINITE) == WAIT_FAILED) {
    const auto error = GetLastError();
    close_process_handles();
    throw std::runtime_error(std::format("Failed to wait for cmd_Decompiler.exe: {}", error));
  }

  DWORD exit_code = 0;
  if (GetExitCodeProcess(process_info.hProcess, &exit_code) == 0) {
    const auto error = GetLastError();
    close_process_handles();
    throw std::runtime_error(std::format("Failed to read cmd_Decompiler.exe exit code: {}", error));
  }

  close_process_handles();

  if (exit_code != 0) {
    throw std::runtime_error(std::format("cmd_Decompiler.exe failed with exit code {}", exit_code));
  }
}

[[nodiscard]] std::string DecompileDxbcWithCmdDecompiler(std::vector<uint8_t>& shader_data) {
  const auto tools_path = renodx::utils::shader::compiler::directx::GetToolsPath();
  if (tools_path.empty()) {
    throw std::runtime_error("No DevKit tools directory is configured. Use devkit_set_tools_path first.");
  }

  const auto cmd_decompiler_path = tools_path / "cmd_Decompiler.exe";
  if (!renodx::utils::path::CheckExistsFile(cmd_decompiler_path)) {
    throw std::runtime_error(std::format("cmd_Decompiler.exe was not found in '{}'.", tools_path.string()));
  }

  auto output_directory = renodx::utils::path::GetOutputSubdirectory("decompile");
  std::filesystem::create_directories(output_directory);

  static std::atomic_uint32_t decompile_index = 0;
  auto input_path = output_directory / std::format(
                                        "shader_{}_{}.cso",
                                        GetCurrentProcessId(),
                                        decompile_index.fetch_add(1, std::memory_order_relaxed));
  renodx::utils::path::WriteBinaryFile(input_path, std::span(shader_data.data(), shader_data.size()));

  RunCmdDecompiler(cmd_decompiler_path, input_path, tools_path);

  auto replaced_extension_path = input_path;
  replaced_extension_path.replace_extension(".hlsl");
  auto appended_extension_path = input_path;
  appended_extension_path += ".hlsl";

  std::error_code ignored;
  for (const auto* candidate_path : {&replaced_extension_path, &appended_extension_path}) {
    if (!renodx::utils::path::CheckExistsFile(*candidate_path)) continue;
    auto output = renodx::utils::path::ReadTextFile(*candidate_path);
    std::filesystem::remove(input_path, ignored);
    std::filesystem::remove(*candidate_path, ignored);
    return output;
  }

  std::filesystem::remove(input_path, ignored);
  throw std::runtime_error("cmd_Decompiler.exe finished without producing an HLSL file.");
}

[[nodiscard]] ShaderTextSections BuildDecompilationForShaderData(
    reshade::api::device* device,
    std::vector<uint8_t>& shader_data) {
  ShaderTextSections sections = {};

  try {
    if (renodx::utils::device::IsDirectX(device)) {
      auto disassembly_string = renodx::utils::shader::compiler::directx::DisassembleShader(shader_data);
      sections.disassembly = disassembly_string;
      if (renodx::utils::shader::compiler::directx::DecodeShaderVersion(shader_data).GetMajor() < 6) {
        sections.decompilation = DecompileDxbcWithCmdDecompiler(shader_data);
        return sections;
      }
      // A shader the decompiler cannot handle keeps its disassembly. use_do_while is not a fallback: on a UE LUT builder's
      // short-circuit branch it emitted code that compiles but runs the shared continuation twice.
      try {
        sections.decompilation = renodx::utils::shader::decompiler::dxc::Decompiler().Decompile(
            disassembly_string,
            {
                .flatten = true,
            });
      } catch (const std::exception& e) {
        sections.decompilation = e;
      }
      return sections;
    }
    if (device->get_api() == reshade::api::device_api::opengl) {
      auto source = std::string(shader_data.data(), shader_data.data() + shader_data.size());
      sections.disassembly = source;
      sections.decompilation = source;
      return sections;
    }
    if (device->get_api() == reshade::api::device_api::vulkan) {
      sections.disassembly = renodx::utils::shader::compiler::vulkan::DisassembleSpirv(shader_data);
      sections.decompilation = renodx::utils::shader::compiler::vulkan::DecompileSpirvToGlsl(shader_data);
      return sections;
    }
    throw std::runtime_error("Unsupported device API.");
  } catch (const std::exception& e) {
    sections.disassembly = e;
    sections.decompilation = e;
    return sections;
  }
}

bool ComputeDisassemblyForShaderDetails(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  (void)data;
  if (std::holds_alternative<std::nullopt_t>(shader_details->disassembly)) {
    try {
      // Never disassembled
      EnsureShaderDataForShaderDetails(device, shader_details);
      shader_details->disassembly = BuildDisassemblyForShaderData(device, shader_details->shader_data);
    } catch (const std::exception& e) {
      shader_details->disassembly = e;
    }
  }

  return std::holds_alternative<std::string>(shader_details->disassembly);
}

bool ComputeDecompilationForShaderDetails(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  (void)data;
  if (std::holds_alternative<std::nullopt_t>(shader_details->decompilation)) {
    try {
      EnsureShaderDataForShaderDetails(device, shader_details);

      auto sections = BuildDecompilationForShaderData(device, shader_details->shader_data);
      if (std::holds_alternative<std::nullopt_t>(shader_details->disassembly)) {
        shader_details->disassembly = sections.disassembly;
      }
      shader_details->decompilation = sections.decompilation;
    } catch (const std::exception& e) {
      if (std::holds_alternative<std::nullopt_t>(shader_details->disassembly)) {
        shader_details->disassembly = e;
      }
      shader_details->decompilation = e;
    }
  }

  return std::holds_alternative<std::string>(shader_details->decompilation);
}

std::optional<std::vector<ResourceBind>> GetResourceBindsForShaderDetails(
    reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  if (shader_details->resource_binds.has_value()) {
    return shader_details->resource_binds;
  }

  bool ok = ComputeDisassemblyForShaderDetails(device, data, shader_details);
  if (!ok) {
    return shader_details->resource_binds;
  }

  if (device->get_api() == reshade::api::device_api::vulkan) {
    struct SpirvVariable {
      std::string type_id;
      std::string storage_class;
      std::optional<uint32_t> set = std::nullopt;
      std::optional<uint32_t> binding = std::nullopt;
    };

    auto disassembly = std::get<std::string>(shader_details->disassembly);
    auto source_lines = StringViewSplitAll(disassembly, '\n');
    shader_details->resource_binds = std::vector<ResourceBind>();
    std::map<std::string, std::string> pointer_pointee_ids;
    std::map<std::string, std::string> sampled_image_type_ids;
    std::map<std::string, uint32_t> image_sampled_operands;
    std::map<std::string, std::string> type_block_decorations;
    std::map<std::string, SpirvVariable> variables;
    std::map<std::string, uint32_t> descriptor_sets;
    std::map<std::string, uint32_t> descriptor_bindings;
    // Push constant block layout: member names and byte offsets per struct type, plus what sizes the members.
    std::map<std::string, std::map<uint32_t, std::string>> member_names;
    std::map<std::string, std::map<uint32_t, uint32_t>> member_offsets;
    std::map<std::string, std::map<uint32_t, uint32_t>> member_matrix_strides;
    std::map<std::string, std::set<uint32_t>> row_major_members;
    std::map<std::string, std::vector<std::string>> struct_member_type_ids;
    std::map<std::string, uint32_t> array_strides;
    std::map<std::string, uint32_t> scalar_bytes;
    struct CompositeType {
      std::string element_type_id;  // vector: component type; matrix: column vector type
      uint32_t element_count = 0u;
    };
    std::map<std::string, CompositeType> composite_types;
    struct ArrayType {
      std::string element_type_id;
      std::string length_constant_id;
    };
    std::map<std::string, ArrayType> array_types;
    std::map<std::string, uint32_t> constant_values;

    auto next_token = [](std::string_view& text) -> std::string_view {
      text = StringViewTrimStart(text);
      if (text.empty()) return {};

      const auto token_end = text.find_first_of("\t\n\v\f\r ");
      if (token_end == std::string_view::npos) {
        auto token = text;
        text = {};
        return token;
      }

      auto token = text.substr(0, token_end);
      text.remove_prefix(token_end + 1u);
      return token;
    };

    for (auto line : source_lines) {
      if (const auto comment_pos = line.find(';'); comment_pos != std::string_view::npos) {
        line = line.substr(0, comment_pos);
      }

      auto rest = line;
      auto first_token = next_token(rest);
      if (first_token.empty()) continue;

      if (first_token == "OpDecorate") {
        auto id = next_token(rest);
        auto decoration = next_token(rest);
        auto value_token = next_token(rest);
        if (id.empty() || decoration.empty()) continue;

        if (decoration == "DescriptorSet") {
          uint32_t value = 0u;
          FromStringView(value_token, value);
          descriptor_sets[std::string(id)] = value;
          continue;
        }
        if (decoration == "Binding") {
          uint32_t value = 0u;
          FromStringView(value_token, value);
          descriptor_bindings[std::string(id)] = value;
          continue;
        }
        if (decoration == "Block" || decoration == "BufferBlock") {
          type_block_decorations[std::string(id)] = std::string(decoration);
          continue;
        }
        if (decoration == "ArrayStride") {
          FromStringView(value_token, array_strides[std::string(id)]);
          continue;
        }
        continue;
      }

      if (first_token == "OpMemberName" || first_token == "OpMemberDecorate") {
        auto type_id = next_token(rest);
        auto member_token = next_token(rest);
        auto value_token = next_token(rest);
        if (type_id.empty() || member_token.empty() || value_token.empty()) continue;
        uint32_t member = 0u;
        FromStringView(member_token, member);

        if (first_token == "OpMemberName") {
          if (value_token.size() > 2u && value_token.front() == '"' && value_token.back() == '"') {
            member_names[std::string(type_id)][member] = std::string(value_token.substr(1u, value_token.size() - 2u));
          }
          continue;
        }
        if (value_token == "Offset") {
          FromStringView(next_token(rest), member_offsets[std::string(type_id)][member]);
        } else if (value_token == "MatrixStride") {
          FromStringView(next_token(rest), member_matrix_strides[std::string(type_id)][member]);
        } else if (value_token == "RowMajor") {
          row_major_members[std::string(type_id)].insert(member);
        }
        continue;
      }

      auto equals_token = next_token(rest);
      if (equals_token != "=") continue;

      auto opcode = next_token(rest);
      if (opcode == "OpVariable") {
        auto type_id = next_token(rest);
        auto storage_class = next_token(rest);
        if (type_id.empty() || storage_class.empty()) continue;

        variables[std::string(first_token)] = SpirvVariable{
            .type_id = std::string(type_id),
            .storage_class = std::string(storage_class),
        };
        continue;
      }
      if (opcode == "OpTypeFloat" || opcode == "OpTypeInt") {
        uint32_t width = 0u;
        FromStringView(next_token(rest), width);
        scalar_bytes[std::string(first_token)] = width / 8u;
        continue;
      }
      if (opcode == "OpTypeVector" || opcode == "OpTypeMatrix") {
        auto element_type_id = next_token(rest);
        uint32_t element_count = 0u;
        FromStringView(next_token(rest), element_count);
        composite_types[std::string(first_token)] = {
            .element_type_id = std::string(element_type_id),
            .element_count = element_count,
        };
        continue;
      }
      if (opcode == "OpTypeArray") {
        auto element_type_id = next_token(rest);
        auto length_id = next_token(rest);
        array_types[std::string(first_token)] = {
            .element_type_id = std::string(element_type_id),
            .length_constant_id = std::string(length_id),
        };
        continue;
      }
      if (opcode == "OpTypeStruct") {
        auto& member_type_ids = struct_member_type_ids[std::string(first_token)];
        for (auto member_type_id = next_token(rest); !member_type_id.empty(); member_type_id = next_token(rest)) {
          member_type_ids.emplace_back(member_type_id);
        }
        continue;
      }
      if (opcode == "OpConstant") {
        next_token(rest);  // result type
        FromStringView(next_token(rest), constant_values[std::string(first_token)]);
        continue;
      }
      if (opcode == "OpTypePointer") {
        next_token(rest);  // storage class
        auto pointee_id = next_token(rest);
        if (pointee_id.empty()) continue;

        pointer_pointee_ids[std::string(first_token)] = std::string(pointee_id);
        continue;
      }
      if (opcode == "OpTypeSampledImage") {
        auto image_type_id = next_token(rest);
        if (image_type_id.empty()) continue;

        sampled_image_type_ids[std::string(first_token)] = std::string(image_type_id);
        continue;
      }
      if (opcode == "OpTypeImage") {
        next_token(rest);  // sampled type
        next_token(rest);  // dim
        next_token(rest);  // depth
        next_token(rest);  // arrayed
        next_token(rest);  // ms
        auto sampled = next_token(rest);
        if (sampled.empty()) continue;

        uint32_t value = 0u;
        FromStringView(sampled, value);
        image_sampled_operands[std::string(first_token)] = value;
      }
    }

    for (auto& [id, variable] : variables) {
      if (auto pair = descriptor_sets.find(id); pair != descriptor_sets.end()) {
        variable.set = pair->second;
      }
      if (auto pair = descriptor_bindings.find(id); pair != descriptor_bindings.end()) {
        variable.binding = pair->second;
      }
      if (!variable.set.has_value() || !variable.binding.has_value()) continue;

      ResourceBind resource_bind = {};
      resource_bind.slot = variable.binding.value();
      resource_bind.space = variable.set.value();

      if (variable.storage_class == "StorageBuffer") {
        resource_bind.type = ResourceBind::BindType::UAV;
      } else if (variable.storage_class == "Uniform") {
        auto pointee_id = variable.type_id;
        if (auto pair = pointer_pointee_ids.find(pointee_id); pair != pointer_pointee_ids.end()) {
          pointee_id = pair->second;
        }
        const auto block_decoration_pair = type_block_decorations.find(pointee_id);
        resource_bind.type = (block_decoration_pair != type_block_decorations.end() && block_decoration_pair->second == "BufferBlock")
                                 ? ResourceBind::BindType::UAV
                                 : ResourceBind::BindType::CBV;
      } else if (variable.storage_class == "UniformConstant") {
        auto pointee_id = variable.type_id;
        if (auto pair = pointer_pointee_ids.find(pointee_id); pair != pointer_pointee_ids.end()) {
          pointee_id = pair->second;
        }
        if (auto pair = sampled_image_type_ids.find(pointee_id); pair != sampled_image_type_ids.end()) {
          pointee_id = pair->second;
        }
        const auto sampled_pair = image_sampled_operands.find(pointee_id);
        resource_bind.type = (sampled_pair != image_sampled_operands.end() && sampled_pair->second == 2u)
                                 ? ResourceBind::BindType::UAV
                                 : ResourceBind::BindType::SRV;
      } else {
        continue;
      }

      shader_details->resource_binds->push_back(resource_bind);
    }

    // The push constant block: members at their byte offsets. A scalar, vector, matrix (MatrixStride per column, or per
    // row when RowMajor) or array (ArrayStride per element) is sized from its type; the next member's offset caps that
    // size, since stride padding can overlap it, and bounds members of other types; the last of those runs to the end
    // of the captured words. Stripped modules (spirv-remap) keep the offsets but have no member names.
    std::vector<ConstantVariable> constant_variables;
    for (const auto& [variable_id, variable] : variables) {
      if (variable.storage_class != "PushConstant") continue;
      auto block_type_id = variable.type_id;
      if (auto pair = pointer_pointee_ids.find(block_type_id); pair != pointer_pointee_ids.end()) {
        block_type_id = pair->second;
      }
      const auto offsets_pair = member_offsets.find(block_type_id);
      const auto names_pair = member_names.find(block_type_id);
      if (offsets_pair == member_offsets.end() || names_pair == member_names.end()) continue;
      const auto& offsets = offsets_pair->second;
      const auto& member_type_ids = struct_member_type_ids[block_type_id];
      const auto& matrix_strides = member_matrix_strides[block_type_id];
      const auto& row_majors = row_major_members[block_type_id];
      for (const auto& [member, name] : names_pair->second) {
        const auto offset_pair = offsets.find(member);
        if (offset_pair == offsets.end()) continue;
        const uint32_t first_byte = offset_pair->second;

        uint32_t byte_size = UINT32_MAX;
        if (member < member_type_ids.size()) {
          const auto& type_id = member_type_ids[member];
          if (auto scalar_pair = scalar_bytes.find(type_id); scalar_pair != scalar_bytes.end()) {
            byte_size = scalar_pair->second;
          } else if (auto array_pair = array_types.find(type_id); array_pair != array_types.end()) {
            const auto stride_pair = array_strides.find(type_id);
            const auto length_pair = constant_values.find(array_pair->second.length_constant_id);
            if (stride_pair != array_strides.end() && length_pair != constant_values.end()) {
              byte_size = stride_pair->second * length_pair->second;
            }
          } else if (auto composite_pair = composite_types.find(type_id); composite_pair != composite_types.end()) {
            const auto& [element_type_id, element_count] = composite_pair->second;
            const auto column_pair = composite_types.find(element_type_id);
            const auto stride_pair = matrix_strides.find(member);
            if (column_pair != composite_types.end() && stride_pair != matrix_strides.end()) {
              const uint32_t stride_count =
                  (row_majors.contains(member) ? column_pair->second.element_count : element_count);
              byte_size = stride_pair->second * stride_count;
            } else if (auto component_pair = scalar_bytes.find(element_type_id); component_pair != scalar_bytes.end()) {
              byte_size = component_pair->second * element_count;
            }
          }
        }
        for (const auto other_first_byte : offsets | std::views::values) {
          if (other_first_byte > first_byte) {
            byte_size = std::min(byte_size, other_first_byte - first_byte);
          }
        }
        constant_variables.push_back(ConstantVariable{
            .register_set = ConstantVariable::RegisterSet::PUSH_CONSTANT,
            .first_word = first_byte / 4u,
            .word_count = (byte_size == UINT32_MAX ? UINT32_MAX : (byte_size + 3u) / 4u),
            .name = name,
        });
      }
    }
    shader_details->constant_variables =
        std::make_shared<const std::vector<ConstantVariable>>(std::move(constant_variables));

    return shader_details->resource_binds;
  }

  // DXBC (SM4/5, "//" comments) and DXIL (";" comments) disassembly: "Buffer Definitions" list each cbuffer's members
  // with absolute byte offsets (struct members too; the struct name is on its closing line); "Resource Bindings",
  // printed after them, maps the cbuffer name to its register and space. Structured buffer layouts ("Resource bind info
  // for") are not constant buffers.
  const auto parse_buffer_definitions = [](std::span<const std::string_view> source_lines) {
    std::vector<std::pair<std::string_view, ConstantVariable>> buffer_variables;
    std::vector<size_t> open_struct_starts;
    std::map<std::string_view, std::pair<uint32_t, uint32_t>> buffer_registers;
    std::string_view current_buffer;
    for (auto line : source_lines) {
      if (!line.starts_with("//") && !line.starts_with(";")) continue;
      static const auto BUFFER_REGEX = std::regex(R"(^(?://|;)\s+(cbuffer|tbuffer)\s+([\w$]+)\s*$)");
      static const auto BIND_INFO_REGEX = std::regex(R"(^(?://|;)\s+Resource bind info for .*$)");
      static const auto STRUCT_OPEN_REGEX = std::regex(R"(^(?://|;)\s+struct(?:\s+[\w.$]+)?\s*$)");
      static const auto STRUCT_CLOSE_REGEX = std::regex(R"(^(?://|;)\s+\}\s*([\w$]+)(?:\[\d+\])?;+\s*(?://|;)\s*Offset:.*$)");
      static const auto MEMBER_REGEX = std::regex(R"(^(?://|;)\s+(?:(row_major)\s+|column_major\s+)?(\w+)\s+(\w+)(?:\[(\d+)\])?;\s*(?://|;)\s*Offset:\s*(\d+)(?:\s+Size:\s*(\d+))?.*$)");
      // SM5.1 and DXIL add an ID column before the register; anchor on the register and count at the end of the row.
      static const auto BINDING_REGEX = std::regex(R"(^(?://|;)\s+([\w$]+)\s+cbuffer\s+.*\s(?:cb|CB)(\d+)(?:,\s*space(\d+))?\s+\d+\s*$)");

      if (auto [buffer_kind, buffer_name] = StringViewMatch<2>(line, BUFFER_REGEX); !buffer_kind.empty()) {
        current_buffer = (buffer_kind == "cbuffer" ? buffer_name : std::string_view());
        open_struct_starts.clear();
        continue;
      }
      if (std::regex_match(line.begin(), line.end(), BIND_INFO_REGEX)) {
        current_buffer = {};
        open_struct_starts.clear();
        continue;
      }
      if (auto [binding_name, binding_slot, binding_space] = StringViewMatch<3>(line, BINDING_REGEX);
          !binding_name.empty()) {
        auto& [slot, space] = buffer_registers[binding_name];
        FromStringView(binding_slot, slot);
        if (!binding_space.empty()) {
          FromStringView(binding_space, space);
        }
        continue;
      }
      if (current_buffer.empty()) continue;
      if (std::regex_match(line.begin(), line.end(), STRUCT_OPEN_REGEX)) {
        open_struct_starts.push_back(buffer_variables.size());
        continue;
      }
      if (auto [struct_name] = StringViewMatch<1>(line, STRUCT_CLOSE_REGEX); !struct_name.empty()) {
        if (open_struct_starts.empty()) continue;
        // DXIL wraps each cbuffer's members in a struct named after the cbuffer: that one adds no prefix. A DXBC struct
        // member may share the cbuffer's name (ConstantBuffer<T> on SM5.1) and keeps it.
        if (!line.starts_with(";") || open_struct_starts.size() != 1u || struct_name != current_buffer) {
          for (auto index = open_struct_starts.back(); index < buffer_variables.size(); ++index) {
            auto& variable = buffer_variables[index].second;
            variable.name = std::format("{}.{}", struct_name, variable.name);
          }
        }
        open_struct_starts.pop_back();
        continue;
      }
      auto [row_major, type, name, array_count, offset, size] = StringViewMatch<6>(line, MEMBER_REGEX);
      if (name.empty()) continue;
      uint32_t first_byte = 0;
      FromStringView(offset, first_byte);
      uint32_t byte_size = 0;
      if (size.empty()) {
        // Members inside a struct carry no size: derive it from the type with HLSL packing (column_major default),
        // array elements starting on 16-byte boundaries.
        static const auto TYPE_REGEX = std::regex(R"(^[a-z_0-9]*?([a-z]+)([1-4])?(?:x([1-4]))?$)");
        auto [scalar, rows, columns] = StringViewMatch<3>(type, TYPE_REGEX);
        uint32_t row_count = 1u;
        uint32_t column_count = 0u;
        if (!rows.empty()) {
          FromStringView(rows, row_count);
        }
        if (!columns.empty()) {
          FromStringView(columns, column_count);
        }
        const uint32_t scalar_bytes = ((scalar == "double" || type.find("64_t") != std::string_view::npos) ? 8u : 4u);
        if (column_count == 0u) {
          byte_size = row_count * scalar_bytes;
        } else if (row_major.empty()) {
          byte_size = (16u * (column_count - 1u)) + (row_count * scalar_bytes);
        } else {
          byte_size = (16u * (row_count - 1u)) + (column_count * scalar_bytes);
        }
        if (!array_count.empty()) {
          uint32_t element_count = 1u;
          FromStringView(array_count, element_count);
          const uint32_t element_stride = (byte_size + 15u) & ~15u;
          byte_size += element_stride * (element_count - 1u);
        }
      } else {
        FromStringView(size, byte_size);
      }
      buffer_variables.emplace_back(
          current_buffer,
          ConstantVariable{
              .register_set = ConstantVariable::RegisterSet::CONSTANT_BUFFER,
              .first_word = first_byte / 4u,
              .word_count = (byte_size + 3u) / 4u,
              .name = std::string(name),
          });
    }
    std::vector<ConstantVariable> constant_variables;
    for (auto& [buffer_name, variable] : buffer_variables) {
      auto pair = buffer_registers.find(buffer_name);
      if (pair == buffer_registers.end()) continue;
      std::tie(variable.slot, variable.space) = pair->second;
      constant_variables.push_back(std::move(variable));
    }
    return std::make_shared<const std::vector<ConstantVariable>>(std::move(constant_variables));
  };

  // Read texture declarations from SM5 disassembly
  if (shader_details->program_version.has_value()) {
    shader_details->resource_binds = std::vector<ResourceBind>();

    if (shader_details->program_version->GetMajor() <= 3) {
      auto disassembly = std::get<std::string>(shader_details->disassembly);
      auto source_lines = StringViewSplitAll(disassembly, '\n');

      for (auto line : source_lines) {
        static const auto REGEX = std::regex(R"(^.*texldl?\s+[^,]+,\s*[^,]+,\s*s(\d+)$)");
        auto [slot] = StringViewMatch<1>(line, REGEX);
        if (slot.empty()) continue;
        ResourceBind resource_bind = {};
        FromStringView(slot, resource_bind.slot);
        shader_details->resource_binds->push_back(resource_bind);
      }

      // Constant table rows under "Registers": "//   name   c12   2", sizes in registers.
      std::vector<ConstantVariable> constant_variables;
      for (auto line : source_lines) {
        if (!line.starts_with("//")) continue;
        static const auto REGEX = std::regex(R"(^//\s+(\S+)\s+([cib])(\d+)\s+(\d+)\s*$)");
        auto [name, register_type, first_register, register_count] = StringViewMatch<4>(line, REGEX);
        if (name.empty()) continue;
        ConstantVariable constant_variable = {.name = std::string(name)};
        uint32_t words_per_register = 4u;
        switch (register_type[0]) {
          case 'i':
            constant_variable.register_set = ConstantVariable::RegisterSet::INT4;
            break;
          case 'b':
            constant_variable.register_set = ConstantVariable::RegisterSet::BOOL;
            words_per_register = 1u;
            break;
          default:
            constant_variable.register_set = ConstantVariable::RegisterSet::FLOAT4;
            break;
        }
        FromStringView(first_register, constant_variable.first_word);
        FromStringView(register_count, constant_variable.word_count);
        constant_variable.first_word *= words_per_register;
        constant_variable.word_count *= words_per_register;
        constant_variables.push_back(std::move(constant_variable));
      }
      shader_details->constant_variables =
          std::make_shared<const std::vector<ConstantVariable>>(std::move(constant_variables));
    } else if (shader_details->program_version->GetMajor() <= 5) {
      auto disassembly = std::get<std::string>(shader_details->disassembly);
      auto source_lines = StringViewSplitAll(disassembly, '\n');

      for (auto line : source_lines) {
        static const auto REGEX = std::regex(R"(^.*dcl_(?:resource_\S+|uav_\S+|constantbuffer) (?:\([^)]+\) )?(T|t|U|u|cb|CB)(\d+)(?:\.x?y?z?w?)?(?:\[[^[]+\])?(?:, \d+)?(?:, space=(\d+))?.*$)");
        auto [type, slot, space] = StringViewMatch<3>(line, REGEX);
        if (type.empty()) continue;
        assert(!slot.empty());
        ResourceBind resource_bind = {};
        if (type == "T" || type == "t") {
          resource_bind.type = ResourceBind::BindType::SRV;
        } else if (type == "U" || type == "u") {
          resource_bind.type = ResourceBind::BindType::UAV;
        } else if (type == "cb" || type == "CB") {
          resource_bind.type = ResourceBind::BindType::CBV;
        } else {
          assert(false);
          continue;
        }
        FromStringView(slot, resource_bind.slot);
        if (!space.empty()) {
          FromStringView(space, resource_bind.space);
        }
        shader_details->resource_binds->push_back(resource_bind);
      }

      shader_details->constant_variables = parse_buffer_definitions(source_lines);
    } else {
      auto disassembly = std::get<std::string>(shader_details->disassembly);
      auto source_lines = StringViewSplitAll(disassembly, '\n');
      shader_details->resource_binds = std::vector<ResourceBind>();
      std::map<std::string_view, std::vector<std::string_view>> metadata_map;

      for (auto line : source_lines) {
        if (!line.starts_with("!")) continue;
        static auto regex = std::regex{R"(^(\S+) = !\{(.*)\}$)"};
        static auto values_regex = std::regex(R"(\s*([^,"]+(("[^"]*")[^,]*|)),?)");

        auto [variable_name, values_packed] = StringViewMatch<2>(line, regex);
        auto values = StringViewSplitAll(values_packed, values_regex, 1);
        auto len = values.size();
        for (int i = 0; i < len; ++i) {
          values[i] = StringViewTrim(values[i]);
        }
        metadata_map[variable_name] = values;
      }
      shader_details->constant_variables = parse_buffer_definitions(source_lines);

      auto resource_list_metadata = metadata_map["!dx.resources"];

      if (!resource_list_metadata.empty()) {
        auto resource_list_reference = resource_list_metadata[0];
        auto resource_list_key = resource_list_reference;
        auto resource_list = metadata_map[resource_list_key];

        auto srv_list_key = resource_list[0];
        auto uav_list_key = resource_list[1];
        auto cbv_list_key = resource_list[2];
        // auto sampler_list_key = resource_list[3];

        if (srv_list_key != "null") {
          auto srv_list = metadata_map[srv_list_key];
          for (const auto srv_key : srv_list) {
            auto metadata = metadata_map[srv_key];
            ResourceBind resource_bind = {
                .type = ResourceBind::BindType::SRV,
            };

            FromStringView(
                renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[3])[1],
                resource_bind.space);
            FromStringView(
                renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[4])[1],
                resource_bind.slot);
            shader_details->resource_binds->push_back(resource_bind);
          }
        }

        if (uav_list_key != "null") {
          auto uav_list = metadata_map[uav_list_key];
          for (const auto uav_key : uav_list) {
            auto metadata = metadata_map[uav_key];
            ResourceBind resource_bind = {
                .type = ResourceBind::BindType::UAV,
            };

            FromStringView(renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[3])[1], resource_bind.space);
            FromStringView(renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[4])[1], resource_bind.slot);
            shader_details->resource_binds->push_back(resource_bind);
          }
        }

        if (cbv_list_key != "null") {
          auto cbv_list = metadata_map[cbv_list_key];
          for (const auto cbv_key : cbv_list) {
            auto metadata = metadata_map[cbv_key];
            ResourceBind resource_bind = {
                .type = ResourceBind::BindType::CBV,
            };

            FromStringView(renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[3])[1], resource_bind.space);
            FromStringView(renodx::utils::shader::decompiler::dxc::Metadata::ParseKeyValue(metadata[4])[1], resource_bind.slot);
            shader_details->resource_binds->push_back(resource_bind);
          }
        }
      }
    }
  }
  return shader_details->resource_binds;
}

std::string GetEntryPointForShaderDetails(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  if (!shader_details->entrypoint.empty()) {
    return shader_details->entrypoint;
  }

  bool ok = ComputeDisassemblyForShaderDetails(device, data, shader_details);
  if (!ok) {
    return shader_details->entrypoint;
  }

  if (device->get_api() == reshade::api::device_api::vulkan) {
    auto disassembly = std::get<std::string>(shader_details->disassembly);
    auto source_lines = StringViewSplitAll(disassembly, '\n');

    for (auto line : source_lines) {
      line = StringViewTrimStart(line);
      if (!line.starts_with("OpEntryPoint")) continue;

      const auto name_start = line.find('"');
      if (name_start != std::string_view::npos) {
        const auto name_end = line.find('"', name_start + 1u);
        if (name_end == std::string_view::npos) break;
        shader_details->entrypoint = line.substr(name_start + 1u, name_end - name_start - 1u);
        return shader_details->entrypoint;
      }
    }

    shader_details->entrypoint = "main";
    return shader_details->entrypoint;
  }

  if (shader_details->program_version.has_value()) {
    if (shader_details->program_version->GetMajor() <= 5) return "main";

    auto disassembly = std::get<std::string>(shader_details->disassembly);
    auto source_lines = StringViewSplitAll(disassembly, '\n');
    std::map<std::string_view, std::vector<std::string_view>> metadata_map;

    for (auto line : source_lines) {
      if (!line.starts_with("!")) continue;
      static auto regex = std::regex{R"(^(\S+) = !\{(.*)\}$)"};
      static auto values_regex = std::regex(R"(\s*([^,"]+(("[^"]*")[^,]*|)),?)");

      auto [variable_name, values_packed] = StringViewMatch<2>(line, regex);
      auto values = StringViewSplitAll(values_packed, values_regex, 1);
      auto len = values.size();
      for (int i = 0; i < len; ++i) {
        values[i] = StringViewTrim(values[i]);
      }
      metadata_map[variable_name] = values;
    }

    if (auto pair = metadata_map.find("!dx.entryPoints");
        pair != metadata_map.end() && !pair->second.empty()) {
      auto entry_points_reference = pair->second.at(0);
      auto entry_points_key = entry_points_reference;
      auto entry_points = metadata_map[entry_points_key];

      auto name = entry_points[1];
      static auto regex = std::regex{R"(^!\"?([^"]*)\"?$)"};
      auto [parsed_name] = StringViewMatch<1>(name, regex);
      if (!parsed_name.empty()) {
        shader_details->entrypoint = parsed_name;
      } else {
        shader_details->entrypoint = "main";
      }
    }
  }
  return shader_details->entrypoint;
}

// Settings
std::atomic_bool is_tracing_pipelines = false;

const uint32_t SETTING_NAV_RAIL_SIZE = 48;
const std::vector<std::pair<const char*, const char*>> SETTING_NAV_TITLES = {
    {"Snapshot", renodx::utils::icons::View(renodx::utils::icons::SEARCH)},
    {"Shaders", renodx::utils::icons::View(renodx::utils::icons::FLOPPY)},
    {"Resources", renodx::utils::icons::View(renodx::utils::icons::FILE_IMAGE)},
    {"Defines", renodx::utils::icons::View(renodx::utils::icons::PLUS)},
    {"Settings", renodx::utils::icons::View(renodx::utils::icons::COG)},
    {"Info", renodx::utils::icons::View(renodx::utils::icons::INFO_CIRCLE)},
};

// Read by present and devkit_auto_dump; the overlay and present (for devkit_auto_dump) write it and save it to ReShade.ini.
std::atomic_bool setting_auto_dump = false;
// devkit_auto_dump changed the setting; present saves it, since ReShade's ini cache is flushed on that thread.
std::atomic_bool auto_dump_save_requested = false;
// The overlay's Dump Shaders item; present runs the dump, outside the overlay's device lock.
std::atomic_bool dump_shaders_requested = false;
// Shaders dumped as the game first created them (Auto Dump or Dump Shaders), oldest first, for devkit_auto_dump.
struct DumpedShaderRecord {
  uint32_t shader_hash = 0u;
  std::string file_name;
  // A game mod's replacement or a loaded live file existed for the hash when it was dumped.
  bool replaced = false;
};
std::shared_mutex dumped_shader_records_mutex;
std::vector<DumpedShaderRecord> dumped_shader_records;

// Resource upgrade rules, [renodx-dev] UpgradeRule0..7 in ReShade.ini, applied as the game creates its resources (the
// same create-time upgrade a mod's resource_upgrade_infos gets). A launch reads them once: ResourceInfo::upgrade_target
// points into the applied list, so devkit_upgrade_rules only edits the ini, for the next launch.
constexpr std::size_t MAX_UPGRADE_RULES = 8u;
// A launch with rules that presented this many frames started cleanly; its crash-guard marker is removed.
constexpr std::uint32_t UPGRADE_RULES_STABLE_PRESENTS = 600u;

enum class UpgradeRulesLaunchState : std::uint8_t {
  OFF,
  APPLIED,
  // A loaded RenoDX mod owns the shared resource upgrade handlers (and their per-device rule list).
  MOD_OWNS_UPGRADES,
  // The previous launch with rules did not present long enough: rules were switched off.
  CRASH_GUARD,
};

// The ini's rules as devkit_upgrade_rules edits them.
struct UpgradeRulesIniState {
  std::shared_mutex mutex;
  std::vector<std::string> rules;
  bool enabled = false;
};
UpgradeRulesIniState upgrade_rules_ini;
// Present saves upgrade_rules_ini, since ReShade's ini cache is flushed on that thread.
std::atomic_bool upgrade_rules_save_requested = false;
// Fixed when the Devkit loads.
std::vector<renodx::utils::resource::ResourceUpgradeInfo> launch_upgrade_rules;
std::vector<std::string> launch_upgrade_rule_texts;
// Set at load; OnInitDevice lowers APPLIED to MOD_OWNS_UPGRADES when a mod took the upgrade handlers afterwards.
std::atomic<UpgradeRulesLaunchState> upgrade_rules_launch_state = UpgradeRulesLaunchState::OFF;
std::atomic_uint32_t upgrade_rules_presents = 0u;
// Each applied rule's matching creations since the last swap chain creation or resize, copied on present.
std::array<std::atomic_uint32_t, MAX_UPGRADE_RULES> launch_upgrade_counts = {};

// One marker per executable: a launcher sharing this ReShade folder (and its rules) must not overwrite the game's.
[[nodiscard]] std::filesystem::path GetUpgradeRulesLaunchMarkerPath() {
  auto executable_path = std::wstring(32768, L'\0');
  SetLastError(ERROR_SUCCESS);
  const auto executable_path_size = GetModuleFileNameW(
      nullptr,
      executable_path.data(),
      static_cast<DWORD>(executable_path.size()));
  std::wstring executable_name = L"unknown";
  if (executable_path_size > 0 && GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
    executable_path.resize(executable_path_size);
    executable_name = std::filesystem::path(executable_path).filename().wstring();
  }
  return renodx::utils::path::GetOutputPath() / std::format(L"upgrade_rules_launch.{}.pending", executable_name);
}

// The format VIEW_UPGRADES_RGBA16F gives this format's views (typeless stays typeless), unknown when it has none.
[[nodiscard]] reshade::api::format GetUpgradeRuleNewFormat(reshade::api::format old_format) {
  const auto view_upgrade = renodx::utils::resource::VIEW_UPGRADES_RGBA16F.find(
      {reshade::api::resource_usage::shader_resource, old_format});
  if (view_upgrade == renodx::utils::resource::VIEW_UPGRADES_RGBA16F.end()) return reshade::api::format::unknown;
  return view_upgrade->second;
}

// One rule is space-separated field=value pairs named after ResourceUpgradeInfo, all required so that no field falls
// back to the struct's back-buffer or any-size defaults:
// "old_format=r8g8b8a8_unorm new_format=r16g16b16a16_float width=1920 height=1080 depth=1 usage=0x... state=0x... index=-1".
// state=0x0 matches any initial state; index counts matching creations from 0 (-1: every match).
[[nodiscard]] std::optional<renodx::utils::resource::ResourceUpgradeInfo> ParseUpgradeRule(
    std::string_view text, std::size_t slot, std::string* error) {
  renodx::utils::resource::ResourceUpgradeInfo rule = {
      .name = std::format("devkit_upgrade_rule_{}", slot).c_str(),
  };
  std::set<std::string_view> fields_seen;
  for (const auto field_range : std::views::split(text, ' ')) {
    const auto field = std::string_view(field_range.begin(), field_range.end());
    if (field.empty()) continue;
    const auto separator = field.find('=');
    if (separator == std::string_view::npos) {
      *error = std::format("'{}' is not field=value.", field);
      return std::nullopt;
    }
    const auto key = field.substr(0, separator);
    const auto value = field.substr(separator + 1);
    if (!fields_seen.insert(key).second) {
      *error = std::format("Field '{}' appears twice.", key);
      return std::nullopt;
    }
    if (key == "old_format" || key == "new_format") {
      auto format = reshade::api::format::unknown;
      for (const auto& [usage_and_format, upgraded_format] : renodx::utils::resource::VIEW_UPGRADES_RGBA16F) {
        const auto& [view_usage, view_format] = usage_and_format;
        if (StreamToString(view_format) == value) {
          format = view_format;
          break;
        }
      }
      if (format == reshade::api::format::unknown) {
        *error = std::format("{} '{}' is not a format VIEW_UPGRADES_RGBA16F upgrades.", key, value);
        return std::nullopt;
      }
      if (key == "old_format") {
        rule.old_format = format;
      } else {
        rule.new_format = format;
      }
      continue;
    }
    const bool is_hex = value.starts_with("0x");
    const auto digits = (is_hex ? value.substr(2) : value);
    std::int64_t number = 0;
    const auto [end, parse_error] = std::from_chars(digits.data(), digits.data() + digits.size(), number, is_hex ? 16 : 10);
    if (parse_error != std::errc() || end != digits.data() + digits.size()) {
      *error = std::format("{} '{}' is not a number.", key, value);
      return std::nullopt;
    }
    if (key == "width" || key == "height" || key == "depth") {
      if (number < 1 || number > std::numeric_limits<std::int16_t>::max()) {
        *error = std::format("{} {} is out of range (1 to 32767).", key, number);
        return std::nullopt;
      }
      auto* dimension = &rule.dimensions.width;
      if (key == "height") {
        dimension = &rule.dimensions.height;
      } else if (key == "depth") {
        dimension = &rule.dimensions.depth;
      }
      *dimension = static_cast<std::int16_t>(number);
    } else if (key == "usage" || key == "state") {
      if (number < 0 || number > std::numeric_limits<std::uint32_t>::max()) {
        *error = std::format("{} {} is out of range.", key, value);
        return std::nullopt;
      }
      const auto usage = static_cast<reshade::api::resource_usage>(static_cast<std::uint32_t>(number));
      if (key == "usage") {
        rule.usage = usage;
      } else {
        rule.state = usage;
      }
    } else if (key == "index") {
      if (number < -1 || number > std::numeric_limits<std::int32_t>::max()) {
        *error = std::format("index {} is out of range (-1 or more).", number);
        return std::nullopt;
      }
      rule.index = static_cast<std::int32_t>(number);
    } else {
      *error = std::format("Unknown field '{}'.", key);
      return std::nullopt;
    }
  }
  for (const auto required : {"old_format", "new_format", "width", "height", "depth", "usage", "state", "index"}) {
    if (!fields_seen.contains(required)) {
      *error = std::format("Field '{}' is missing.", required);
      return std::nullopt;
    }
  }
  if (rule.usage == reshade::api::resource_usage::undefined) {
    *error = "usage 0x0 would match any usage; a rule names the exact usage.";
    return std::nullopt;
  }
  if (rule.new_format != GetUpgradeRuleNewFormat(rule.old_format) || rule.new_format == rule.old_format) {
    *error = std::format(
        "{} upgrades only to {}, and not to itself.",
        StreamToString(rule.old_format),
        StreamToString(GetUpgradeRuleNewFormat(rule.old_format)));
    return std::nullopt;
  }
  return rule;
}

bool setting_live_reload = false;
uint32_t setting_nav_item = 0;
uint32_t setting_device_proxy_output_mode = 2;

enum class DeviceProxyHwndRoute : std::uint8_t {
  SAME_HWND,
  SEPARATE_HWND,
};

enum class DeviceProxyMode : std::uint8_t {
  NONE = 0u,
  CURRENT_WINDOW = 1u,
  NEW_WINDOW = 2u,
};

DeviceProxyMode setting_device_proxy_mode = DeviceProxyMode::NONE;
bool setting_device_proxy_force_dx9_ex = false;
bool setting_device_proxy_force_disable_flip = false;
bool setting_device_proxy_use_custom_shaders = false;
std::vector<std::uint8_t> setting_device_proxy_vertex_shader_blob = {};
std::vector<std::uint8_t> setting_device_proxy_pixel_shader_blob = {};
std::string setting_device_proxy_compile_error = {};
bool g_device_proxy_dx9ex_bootstrap_pending = false;
bool g_device_proxy_disable_flip_bootstrap_pending = false;

[[nodiscard]] bool IsDevkitDeviceProxyModeEnabled() {
  return setting_device_proxy_mode != DeviceProxyMode::NONE;
}

[[nodiscard]] bool IsSharedDeviceProxyActive() {
  return renodx::utils::device_proxy::shared.data != nullptr
         && renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)
         && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed);
}

// Tracks pending scroll-to-shader navigation in the snapshot pane.
struct SnapshotNavigation {
  int target_draw_index = -1;
  uint32_t target_shader_hash = 0;  // 0 = draw-level nav
  uint32_t source_snapshot_rows_generation = 0u;
  int source_model_row = -1;        // snapshot_rows index of the row that was clicked
  float source_scroll_y = 0.f;      // GetScrollY() at click time

  void Clear() {
    target_draw_index = -1;
    target_shader_hash = 0;
    source_snapshot_rows_generation = 0u;
    source_model_row = -1;
    source_scroll_y = 0.f;
  }

  [[nodiscard]] bool IsPending() const { return target_draw_index >= 0; }
  [[nodiscard]] bool HasShaderTarget() const { return target_shader_hash != 0; }

  void ScrollToRow(int target_model_row, float row_height, uint32_t snapshot_rows_generation) {
    if (source_model_row >= 0
        && target_model_row >= 0
        && source_snapshot_rows_generation == snapshot_rows_generation) {
      int row_delta = target_model_row - source_model_row;
      ImGui::SetScrollY(source_scroll_y + (static_cast<float>(row_delta) * row_height));
    } else {
      ImGui::SetScrollHereY(0.5f);
    }

    Clear();
  }
} snapshot_nav;

struct SettingSelection {
  uint32_t shader_hash = 0;
  uint64_t resource_handle = 0;
  uint64_t resource_view_handle = 0;
  uint64_t constant_buffer_handle = 0;
  int shader_view = 0;
  int resource_view = 0;
  int constant_view = 0;

  bool is_pinned = false;
  bool is_current = false;
  bool is_alive = true;

  [[nodiscard]] auto GetTreeNodeFlags() const {
    return is_current ? ImGuiTreeNodeFlags_Selected : 0;
  }

  [[nodiscard]] auto GetTabItemFlags() const {
    return is_current ? ImGuiTabItemFlags_SetSelected : 0;
  }
};

std::vector<SettingSelection> setting_open_tabs;

constexpr const char* DEVICE_PROXY_VERTEX_SHADER_FILENAME = "__devkit_device_proxy_vertex.hlsl";
constexpr const char* DEVICE_PROXY_PIXEL_SHADER_FILENAME = "__devkit_device_proxy_pixel.hlsl";

struct BootTextureReplacement {
  std::filesystem::path path = {};
  std::uint32_t width = 0u;
  std::uint32_t height = 0u;
  std::vector<std::uint8_t> rgba_pixels;
};

std::shared_mutex boot_texture_cache_mutex;
std::unordered_map<std::string, BootTextureReplacement> boot_texture_cache;

inline constexpr std::string_view SUPPORTED_PNG_FORMAT_NAMES[] = {
    "r8g8b8a8_typeless",
    "r8g8b8a8_unorm",
    "r8g8b8a8_unorm_srgb",
    "r8g8b8x8_unorm",
    "r8g8b8x8_unorm_srgb",
    "b8g8r8a8_typeless",
    "b8g8r8a8_unorm",
    "b8g8r8a8_unorm_srgb",
    "b8g8r8x8_typeless",
    "b8g8r8x8_unorm",
    "b8g8r8x8_unorm_srgb",
};

[[nodiscard]] bool IsDevkitLiveLeaf(const std::filesystem::path& path) {
  if (!path.has_filename()) return false;
  const auto filename = path.filename().string();
  return _stricmp(filename.c_str(), "live") == 0;
}

std::filesystem::path GetEffectiveDevkitRootDirectory(const std::string& live_path) {
  if (live_path.empty()) {
    return renodx::utils::path::GetOutputPath().lexically_normal();
  }

  auto configured = std::filesystem::path(live_path).lexically_normal();
  if (configured.empty()) {
    return renodx::utils::path::GetOutputPath().lexically_normal();
  }

  if (IsDevkitLiveLeaf(configured) && configured.has_parent_path()) {
    return configured.parent_path().lexically_normal();
  }

  return configured;
}

std::filesystem::path GetEffectiveLiveDirectory(const std::string& live_path) {
  if (live_path.empty()) {
    return renodx::utils::path::GetLiveOutputPath().lexically_normal();
  }

  return std::filesystem::path(live_path).lexically_normal();
}

std::filesystem::path GetEffectiveBootDirectory(const std::string& live_path) {
  auto directory = GetEffectiveDevkitRootDirectory(live_path);
  directory /= "boot";
  return directory.lexically_normal();
}

void EnsureDevkitOutputDirectories(const std::string& live_path) {
  std::error_code error = {};
  std::filesystem::create_directories(GetEffectiveDevkitRootDirectory(live_path), error);
  error.clear();
  std::filesystem::create_directories(GetEffectiveLiveDirectory(live_path), error);
  error.clear();
  std::filesystem::create_directories(GetEffectiveBootDirectory(live_path), error);
  error.clear();
  std::filesystem::create_directories(renodx::utils::path::GetDumpOutputPath(), error);
}

[[nodiscard]] std::string FormatTextureReplaceCrc32(std::uint32_t crc32) {
  return std::format("0x{:08X}", crc32);
}

[[nodiscard]] const char* FormatUploadSignatureLabel(renodx::utils::resource::ResourceUploadSource source) {
  switch (source) {
    case renodx::utils::resource::ResourceUploadSource::INITIAL_DATA:
      return "Init";
    case renodx::utils::resource::ResourceUploadSource::UPDATE_TEXTURE_REGION:
      return "Last";
    case renodx::utils::resource::ResourceUploadSource::UNKNOWN:
    default:
      return "Upload";
  }
}

[[nodiscard]] std::string FormatUploadSignatureSummary(const renodx::utils::resource::ResourceUploadSignature& signature) {
  return std::format("{} {}", FormatUploadSignatureLabel(signature.source), FormatTextureReplaceCrc32(signature.crc32));
}

void RenderUploadSignatureTooltip(
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& initial_upload,
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& latest_upload) {
  ImGui::BeginTooltip();

  auto draw_signature = [](const char* header, const renodx::utils::resource::ResourceUploadSignature& signature) {
    ImGui::SeparatorText(header);
    ImGui::Text("CRC32: %s", FormatTextureReplaceCrc32(signature.crc32).c_str());
    ImGui::Text("Source: %s", renodx::utils::resource::ResourceUploadSourceName(signature.source));
    ImGui::Text("Subresource: %u", signature.subresource);
    ImGui::Text("Size: %ux%u", signature.width, signature.height);
    ImGui::Text("Row Pitch: %u", signature.row_pitch);
    ImGui::Text("Slice Pitch: %u", signature.slice_pitch);
    ImGui::Text("Bytes: %llu", static_cast<unsigned long long>(signature.source_size));
    ImGui::Text("Full Update: %s", signature.full_update ? "true" : "false");
  };

  if (initial_upload.has_value()) {
    draw_signature("Initial Upload", initial_upload.value());
  }
  if (latest_upload.has_value()) {
    const bool duplicate_of_initial =
        initial_upload.has_value()
        && latest_upload->source == initial_upload->source
        && latest_upload->subresource == initial_upload->subresource
        && latest_upload->crc32 == initial_upload->crc32
        && latest_upload->width == initial_upload->width
        && latest_upload->height == initial_upload->height
        && latest_upload->row_pitch == initial_upload->row_pitch
        && latest_upload->slice_pitch == initial_upload->slice_pitch
        && latest_upload->source_size == initial_upload->source_size
        && latest_upload->full_update == initial_upload->full_update;
    if (!duplicate_of_initial) {
      draw_signature("Latest Upload", latest_upload.value());
    }
  }

  ImGui::EndTooltip();
}

void RenderUploadSignatureCell(
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& initial_upload,
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& latest_upload) {
  if (!initial_upload.has_value() && !latest_upload.has_value()) {
    ImGui::TextDisabled("-");
    return;
  }

  ImGui::BeginGroup();
  if (initial_upload.has_value()) {
    ImGui::TextUnformatted(FormatUploadSignatureSummary(initial_upload.value()).c_str());
  }
  if (latest_upload.has_value()) {
    const bool duplicate_of_initial =
        initial_upload.has_value()
        && latest_upload->source == initial_upload->source
        && latest_upload->subresource == initial_upload->subresource
        && latest_upload->crc32 == initial_upload->crc32
        && latest_upload->width == initial_upload->width
        && latest_upload->height == initial_upload->height
        && latest_upload->row_pitch == initial_upload->row_pitch
        && latest_upload->slice_pitch == initial_upload->slice_pitch
        && latest_upload->source_size == initial_upload->source_size
        && latest_upload->full_update == initial_upload->full_update;
    if (!duplicate_of_initial) {
      ImGui::TextUnformatted(FormatUploadSignatureSummary(latest_upload.value()).c_str());
    }
  }
  ImGui::EndGroup();

  if (ImGui::IsItemHovered()) {
    RenderUploadSignatureTooltip(initial_upload, latest_upload);
  }
}

void RenderResourceUploadSignatureSection(const renodx::utils::resource::ResourceInfo* info) {
  if (info == nullptr) return;
  if (!info->initial_upload.has_value() && !info->latest_upload.has_value()) return;

  ImGui::SeparatorText("Upload CRC32");
  RenderUploadSignatureCell(info->initial_upload, info->latest_upload);
}

[[nodiscard]] std::string ToLowerAscii(std::string value) {
  std::transform(
      value.begin(),
      value.end(),
      value.begin(),
      [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] std::string BuildTextureReplacementSuffixKey(
    std::string_view format_name,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t crc32) {
  return ToLowerAscii(std::format(
      "_{}_{}x{}_{}.png",
      format_name,
      width,
      height,
      FormatTextureReplaceCrc32(crc32)));
}

[[nodiscard]] std::string BuildTextureReplacementFileName(
    std::string_view format_name,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t crc32) {
  return std::format(
      "texture{}",
      BuildTextureReplacementSuffixKey(format_name, width, height, crc32));
}

[[nodiscard]] std::filesystem::path BuildTextureReplacementPath(
    const std::filesystem::path& directory,
    std::string_view format_name,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t crc32) {
  auto path = directory;
  path /= BuildTextureReplacementFileName(format_name, width, height, crc32);
  return path.lexically_normal();
}

[[nodiscard]] bool CanUsePngTextureReplacement(
    reshade::api::format format,
    std::uint32_t depth_or_layers) {
  return depth_or_layers == 1u
         && renodx::utils::resource::replace::IsSupportedPngFormat(format);
}

[[nodiscard]] const char* GetDefaultBootTextureReplacementBlockedReason(const reshade::api::resource_desc& desc) {
  if (desc.type != reshade::api::resource_type::texture_2d) {
    return "Only 2D textures are observed for boot/create replacement.";
  }
  if (desc.texture.width == 0u || desc.texture.height == 0u) {
    return "Texture dimensions are empty.";
  }
  if (!renodx::utils::resource::replace::IsSupportedPngFormat(desc.texture.format)) {
    return "Only RGBA8/BGRA8 PNG replacement formats are supported.";
  }
  if (desc.texture.depth_or_layers != 1u) {
    return "Only single-layer textures can be replaced from boot PNG files.";
  }
  if (desc.texture.samples != 1u) {
    return "Multisampled textures do not match the default boot/create rule.";
  }
  if (renodx::utils::bitwise::HasFlag(desc.flags, reshade::api::resource_flags::dynamic)) {
    return "Dynamic textures do not match the default boot/create rule.";
  }
  if (!renodx::utils::bitwise::HasFlag(desc.usage, reshade::api::resource_usage::shader_resource)) {
    return "The default boot/create rule requires shader-resource usage.";
  }
  if (renodx::utils::bitwise::HasFlag(desc.usage, reshade::api::resource_usage::render_target)) {
    return "The default boot/create rule skips render-target textures.";
  }
  if (renodx::utils::bitwise::HasFlag(desc.usage, reshade::api::resource_usage::depth_stencil)) {
    return "The default boot/create rule skips depth-stencil textures.";
  }
  return nullptr;
}

[[nodiscard]] bool CanUseBootTextureReplacementPath(
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& initial_upload) {
  return initial_upload.has_value()
         && CanUsePngTextureReplacement(initial_upload->format, initial_upload->depth_or_layers);
}

[[nodiscard]] std::filesystem::path BuildBootTextureReplacementPath(
    const renodx::utils::resource::ResourceUploadSignature& initial_upload) {
  return BuildTextureReplacementPath(
      GetEffectiveBootDirectory(renodx::utils::shader::compiler::watcher::GetLivePath()),
      StreamToString(initial_upload.format),
      initial_upload.width,
      initial_upload.height,
      initial_upload.crc32);
}

void RenderTextureReplaceabilityTooltip(
    const reshade::api::resource_desc& desc,
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& initial_upload) {
  ImGui::BeginTooltip();
  if (!initial_upload.has_value()) {
    ImGui::TextUnformatted("No create_resource initial_data was captured.");
    ImGui::TextWrapped("Boot/create replacement is unlikely for this texture unless it is recreated with initial_data later.");
    ImGui::EndTooltip();
    return;
  }

  const auto& upload = initial_upload.value();
  const auto* blocked_reason = GetDefaultBootTextureReplacementBlockedReason(desc);
  ImGui::TextUnformatted("create_resource initial_data was captured.");
  ImGui::Text("CRC32: %s", FormatTextureReplaceCrc32(upload.crc32).c_str());
  ImGui::Text("Size: %ux%u", upload.width, upload.height);
  ImGui::Text("Format: %s", StreamToString(upload.format).c_str());

  if (blocked_reason == nullptr) {
    ImGui::TextColored(ImVec4(0.35f, 1.f, 0.35f, 1.f), "Default boot PNG candidate.");
  } else {
    ImGui::TextColored(ImVec4(1.f, 0.75f, 0.25f, 1.f), "Has initial_data, but not a default boot PNG candidate.");
    ImGui::TextWrapped("Reason: %s", blocked_reason);
    ImGui::TextWrapped("Custom texture replacement rules may still opt into matching this resource if the provider can supply compatible data.");
  }

  if (CanUseBootTextureReplacementPath(initial_upload)) {
    const auto boot_path = BuildBootTextureReplacementPath(upload);
    ImGui::SeparatorText("Boot PNG");
    ImGui::TextUnformatted(boot_path.filename().string().c_str());
    ImGui::TextWrapped("%s", boot_path.string().c_str());
  }

  ImGui::Separator();
  ImGui::TextWrapped("Boot replacement uses files under boot/ and applies during create_resource, not live hotswap.");
  ImGui::EndTooltip();
}

void RenderTextureReplaceabilityCell(
    const reshade::api::resource_desc& desc,
    const std::optional<renodx::utils::resource::ResourceUploadSignature>& initial_upload) {
  if (!initial_upload.has_value()) {
    ImGui::TextDisabled("-");
    if (ImGui::IsItemHovered()) {
      RenderTextureReplaceabilityTooltip(desc, initial_upload);
    }
    return;
  }

  const auto* blocked_reason = GetDefaultBootTextureReplacementBlockedReason(desc);
  if (blocked_reason == nullptr) {
    ImGui::TextColored(ImVec4(0.35f, 1.f, 0.35f, 1.f), "Boot");
  } else {
    ImGui::TextColored(ImVec4(1.f, 0.75f, 0.25f, 1.f), "Init");
  }
  if (ImGui::IsItemHovered()) {
    RenderTextureReplaceabilityTooltip(desc, initial_upload);
  }
}

[[nodiscard]] bool TryParseUnsigned(std::string_view text, std::uint32_t& value) {
  if (text.empty()) return false;
  value = 0u;
  const auto* begin = text.data();
  const auto* end = text.data() + text.size();
  auto result = std::from_chars(begin, end, value, 10);
  return result.ec == std::errc() && result.ptr == end;
}

[[nodiscard]] bool TryParseCrc32(std::string_view text, std::uint32_t& value) {
  if (text.size() != 10u) return false;
  if (text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
  value = 0u;
  const auto* begin = text.data() + 2;
  const auto* end = text.data() + text.size();
  auto result = std::from_chars(begin, end, value, 16);
  return result.ec == std::errc() && result.ptr == end;
}

[[nodiscard]] bool TryParseBootTextureEntryKey(
    const std::filesystem::path& path,
    std::string& key,
    std::uint32_t& width,
    std::uint32_t& height) {
  const auto extension = path.extension().string();
  if (_stricmp(extension.c_str(), ".png") != 0) return false;

  const auto stem = path.stem().string();
  const auto crc_separator = stem.rfind('_');
  if (crc_separator == std::string::npos) return false;
  const auto dims_separator = stem.rfind('_', crc_separator - 1u);
  if (dims_separator == std::string::npos) return false;

  const auto crc_token = std::string_view(stem).substr(crc_separator + 1u);
  std::uint32_t crc32 = 0u;
  if (!TryParseCrc32(crc_token, crc32)) return false;

  const auto dims_token = std::string_view(stem).substr(
      dims_separator + 1u,
      crc_separator - dims_separator - 1u);
  const auto dims_x = dims_token.find('x');
  if (dims_x == std::string_view::npos) return false;
  if (!TryParseUnsigned(dims_token.substr(0u, dims_x), width)) return false;
  if (!TryParseUnsigned(dims_token.substr(dims_x + 1u), height)) return false;

  const auto prefix_and_format = std::string_view(stem).substr(0u, dims_separator);
  for (auto format_name : SUPPORTED_PNG_FORMAT_NAMES) {
    const auto expected_suffix = std::format("_{}", format_name);
    if (prefix_and_format.size() < expected_suffix.size()) continue;
    const auto candidate = prefix_and_format.substr(prefix_and_format.size() - expected_suffix.size());
    if (_stricmp(std::string(candidate).c_str(), expected_suffix.c_str()) == 0) {
      key = BuildTextureReplacementSuffixKey(format_name, width, height, crc32);
      return true;
    }
  }

  return false;
}

[[nodiscard]] std::size_t ReloadBootTextureCache(const std::string& live_path) {
  const auto boot_directory = GetEffectiveBootDirectory(live_path);
  std::unordered_map<std::string, BootTextureReplacement> cache = {};
  std::error_code error = {};
  if (!std::filesystem::exists(boot_directory, error) || error) {
    std::unique_lock lock(boot_texture_cache_mutex);
    boot_texture_cache.clear();
    return 0u;
  }

  for (const auto& entry : std::filesystem::directory_iterator(boot_directory, error)) {
    if (error) break;
    if (!entry.is_regular_file()) continue;

    std::string key = {};
    std::uint32_t expected_width = 0u;
    std::uint32_t expected_height = 0u;
    if (!TryParseBootTextureEntryKey(entry.path(), key, expected_width, expected_height)) continue;

    std::uint32_t png_width = 0u;
    std::uint32_t png_height = 0u;
    std::vector<std::uint8_t> rgba_pixels = {};
    if (!renodx::utils::png::ReadRgba8(entry.path(), png_width, png_height, rgba_pixels)) continue;
    if (png_width != expected_width || png_height != expected_height) continue;
    if (rgba_pixels.size() != static_cast<std::size_t>(png_width) * static_cast<std::size_t>(png_height) * 4u) continue;

    cache.insert_or_assign(
        key,
        BootTextureReplacement{
            .path = entry.path(),
            .width = png_width,
            .height = png_height,
            .rgba_pixels = std::move(rgba_pixels),
        });
  }

  std::unique_lock lock(boot_texture_cache_mutex);
  boot_texture_cache = std::move(cache);
  return boot_texture_cache.size();
}

[[nodiscard]] std::size_t GetBootTextureCacheEntryCount() {
  std::shared_lock lock(boot_texture_cache_mutex);
  return boot_texture_cache.size();
}

[[nodiscard]] bool BuildReplacementDataFromRgbaPixels(
    const reshade::api::resource_desc& destination_desc,
    std::uint32_t png_width,
    std::uint32_t png_height,
    std::span<const std::uint8_t> rgba_pixels,
    renodx::utils::resource::replace::ReplacementData& replacement_data) {
  if (png_width != destination_desc.texture.width || png_height != destination_desc.texture.height) return false;
  if (rgba_pixels.size() != static_cast<std::size_t>(png_width) * static_cast<std::size_t>(png_height) * 4u) {
    return false;
  }

  replacement_data.bytes.assign(rgba_pixels.begin(), rgba_pixels.end());
  if (renodx::utils::resource::replace::IsBgraFamily(destination_desc.texture.format)) {
    for (std::size_t i = 0u; i + 3u < replacement_data.bytes.size(); i += 4u) {
      std::swap(replacement_data.bytes[i + 0u], replacement_data.bytes[i + 2u]);
    }
  }
  replacement_data.row_pitch = png_width * 4u;
  replacement_data.slice_pitch = replacement_data.row_pitch * png_height;
  return true;
}

[[nodiscard]] bool LoadBootTextureReplacement(
    [[maybe_unused]] const renodx::utils::resource::replace::ResourceReplaceRule& rule,
    const renodx::utils::resource::replace::MatchContext& context,
    const reshade::api::resource_desc& destination_desc,
    const reshade::api::subresource_data& source_data,
    renodx::utils::resource::replace::ReplacementData& replacement_data) {
  // Boot texture replacement intentionally only services create_resource + initial_data.
  // Runtime/live hotswap stays with resource clone tools so create-time replacement is deterministic.
  if (context.upload_path != renodx::utils::resource::replace::UploadPath::CREATE_RESOURCE) return false;
  if (context.dest_subresource != 0u) return false;
  if (context.update_box != nullptr) {
    const auto width = static_cast<std::uint32_t>(context.update_box->right - context.update_box->left);
    const auto height = static_cast<std::uint32_t>(context.update_box->bottom - context.update_box->top);
    const auto depth = static_cast<std::uint32_t>(context.update_box->back - context.update_box->front);
    if (width != destination_desc.texture.width
        || height != destination_desc.texture.height
        || depth != destination_desc.texture.depth_or_layers) {
      return false;
    }
  }
  if (!renodx::utils::resource::replace::IsSupportedPngFormat(destination_desc.texture.format)) return false;
  if (destination_desc.texture.depth_or_layers != 1u) return false;
  if (source_data.data == nullptr) return false;

  const auto source_slice_pitch = renodx::utils::resource::replace::GetEffectiveSlicePitch(
      destination_desc,
      source_data,
      context.dest_subresource);
  if (source_slice_pitch == 0u) return false;
  if (!renodx::utils::resource::IsReadableMemory(source_data.data, source_slice_pitch)) return false;

  const auto crc32 = renodx::utils::hash::ComputeCRC32(
      static_cast<const std::uint8_t*>(source_data.data),
      source_slice_pitch);
  const auto format_name = StreamToString(destination_desc.texture.format);
  const auto boot_key = BuildTextureReplacementSuffixKey(
      format_name,
      destination_desc.texture.width,
      destination_desc.texture.height,
      crc32);

  std::shared_lock lock(boot_texture_cache_mutex);
  auto iterator = boot_texture_cache.find(boot_key);
  if (iterator == boot_texture_cache.end()) return false;
  return BuildReplacementDataFromRgbaPixels(
      destination_desc,
      iterator->second.width,
      iterator->second.height,
      iterator->second.rgba_pixels,
      replacement_data);
}

std::filesystem::path GetDeviceProxyShaderPath(bool vertex) {
  auto file_path = GetEffectiveLiveDirectory(renodx::utils::shader::compiler::watcher::GetLivePath());
  file_path /= vertex ? DEVICE_PROXY_VERTEX_SHADER_FILENAME : DEVICE_PROXY_PIXEL_SHADER_FILENAME;
  return file_path.lexically_normal();
}

bool CompileDeviceProxyShadersFromFiles(std::string* out_error = nullptr) {
  try {
    const auto vertex_path = GetDeviceProxyShaderPath(true);
    const auto pixel_path = GetDeviceProxyShaderPath(false);

    if (!std::filesystem::exists(vertex_path)) {
      throw std::runtime_error(
          std::string("Vertex shader file not found: ")
          + DEVICE_PROXY_VERTEX_SHADER_FILENAME
          + " (expected at "
          + vertex_path.string()
          + ")");
    }
    if (!std::filesystem::exists(pixel_path)) {
      throw std::runtime_error(
          std::string("Pixel shader file not found: ")
          + DEVICE_PROXY_PIXEL_SHADER_FILENAME
          + " (expected at "
          + pixel_path.string()
          + ")");
    }

    auto vertex_blob =
        renodx::utils::shader::compiler::directx::CompileShaderFromFile(vertex_path.c_str(), "vs_5_0");
    auto pixel_blob =
        renodx::utils::shader::compiler::directx::CompileShaderFromFile(pixel_path.c_str(), "ps_5_0");

    if (vertex_blob.empty()) {
      throw std::runtime_error("Vertex shader compilation returned empty bytecode.");
    }
    if (pixel_blob.empty()) {
      throw std::runtime_error("Pixel shader compilation returned empty bytecode.");
    }

    setting_device_proxy_vertex_shader_blob = std::move(vertex_blob);
    setting_device_proxy_pixel_shader_blob = std::move(pixel_blob);
    setting_device_proxy_compile_error.clear();

    std::stringstream s;
    s << "devkit::CompileDeviceProxyShadersFromFiles(success, vs_bytes="
      << setting_device_proxy_vertex_shader_blob.size()
      << ", ps_bytes=" << setting_device_proxy_pixel_shader_blob.size()
      << ")";
    reshade::log::message(reshade::log::level::info, s.str().c_str());
    return true;
  } catch (const std::exception& e) {
    setting_device_proxy_compile_error = e.what();
    if (out_error != nullptr) {
      *out_error = setting_device_proxy_compile_error;
    }
    std::stringstream s;
    s << "devkit::CompileDeviceProxyShadersFromFiles(failed: " << setting_device_proxy_compile_error << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
    return false;
  }
}

struct DeviceProxyOutputModeConfig {
  reshade::api::format target_format = reshade::api::format::r16g16b16a16_float;
  reshade::api::color_space target_color_space = reshade::api::color_space::extended_srgb_linear;
  reshade::api::format intermediate_format = reshade::api::format::r16g16b16a16_float;
  const char* output_mode_name = "scRGB";
};

[[nodiscard]] DeviceProxyOutputModeConfig ResolveDeviceProxyOutputModeConfig() {
  DeviceProxyOutputModeConfig config = {};
  switch (setting_device_proxy_output_mode) {
    case 0:
      config.target_format = reshade::api::format::r8g8b8a8_unorm;
      config.target_color_space = reshade::api::color_space::srgb_nonlinear;
      config.intermediate_format = reshade::api::format::r8g8b8a8_unorm;
      config.output_mode_name = "sRGB";
      break;
    case 1:
      config.target_format = reshade::api::format::r10g10b10a2_unorm;
      config.target_color_space = reshade::api::color_space::hdr10_st2084;
      config.intermediate_format = reshade::api::format::r16g16b16a16_float;
      config.output_mode_name = "HDR10";
      break;
    default:
      config.target_format = reshade::api::format::r16g16b16a16_float;
      config.target_color_space = reshade::api::color_space::extended_srgb_linear;
      config.intermediate_format = reshade::api::format::r16g16b16a16_float;
      config.output_mode_name = "scRGB";
      break;
  }

  return config;
}

void ApplyDeviceProxySettings() {
  if (!IsDevkitDeviceProxyModeEnabled()) return;

  auto mode_config = ResolveDeviceProxyOutputModeConfig();
  reshade::api::format target_format = mode_config.target_format;
  reshade::api::color_space target_color_space = mode_config.target_color_space;
  reshade::api::format intermediate_format = mode_config.intermediate_format;
  const char* output_mode_name = mode_config.output_mode_name;

  renodx::utils::device_proxy::SetTargetFormat(target_format);
  renodx::utils::device_proxy::SetTargetColorSpace(target_color_space);
  renodx::utils::device_proxy::SetIntermediateFormat(intermediate_format);

  std::span<const std::uint8_t> vertex_shader = __swap_chain_proxy_vertex_shader_dx11;
  std::span<const std::uint8_t> pixel_shader = __swap_chain_proxy_pixel_shader_dx11;
  const char* shader_source = "embedded_dx11";
  if (setting_device_proxy_use_custom_shaders) {
    if (!setting_device_proxy_vertex_shader_blob.empty()
        && !setting_device_proxy_pixel_shader_blob.empty()) {
      vertex_shader = std::span<const std::uint8_t>(
          setting_device_proxy_vertex_shader_blob.data(),
          setting_device_proxy_vertex_shader_blob.size());
      pixel_shader = std::span<const std::uint8_t>(
          setting_device_proxy_pixel_shader_blob.data(),
          setting_device_proxy_pixel_shader_blob.size());
      shader_source = "custom_fxc";
    } else {
      shader_source = "embedded_dx11_fallback";
      reshade::log::message(
          reshade::log::level::warning,
          "devkit::ApplyDeviceProxySettings(custom shaders enabled but bytecode is missing, using embedded shaders)");
    }
  }

  renodx::utils::draw::SwapchainProxyPass proxy_settings = {
      .vertex_shader = vertex_shader,
      .pixel_shader = pixel_shader,
      .expected_constant_buffer_index = -1,
      .expected_constant_buffer_space = 0,
      .revert_state = false,
      .use_compatibility_mode = false,
      .proxy_format = target_format,
      .shader_injection = nullptr,
      .shader_injection_size = 0u,
      .auto_device_flush = false,
  };
  renodx::utils::device_proxy::SetProxySettings(proxy_settings);

  std::stringstream s;
  s << "devkit::ApplyDeviceProxySettings(enabled="
    << (renodx::utils::device_proxy::use_device_proxy ? "true" : "false")
    << ", output_mode=" << output_mode_name
    << ", shader_source=" << shader_source
    << ", vs_bytes=" << proxy_settings.vertex_shader.size()
    << ", ps_bytes=" << proxy_settings.pixel_shader.size()
    << ", format=" << target_format
    << ", intermediate=" << intermediate_format
    << ", color_space=" << target_color_space
    << ")";
  reshade::log::message(reshade::log::level::info, s.str().c_str());
}

void MakeSelectionCurrent(SettingSelection selection) {
  bool marked_current = false;
  for (auto& item : setting_open_tabs) {
    if (selection.shader_hash != 0u) {
      marked_current |=
          item.is_current =
              (item.shader_hash == selection.shader_hash);
    } else if (selection.resource_handle != 0u) {
      marked_current |=
          item.is_current =
              (item.resource_handle == selection.resource_handle);
    } else if (selection.constant_buffer_handle != 0u) {
      marked_current |=
          item.is_current =
              (item.constant_buffer_handle == selection.constant_buffer_handle);
    } else if (selection.resource_view_handle != 0u) {
      marked_current |=
          item.is_current =
              (item.resource_view_handle == selection.resource_view_handle);
    }
  }
  if (marked_current) return;
  for (auto& item : setting_open_tabs) {
    if (item.is_pinned) continue;

    if (
        (selection.shader_hash != 0u && item.shader_hash != 0u)
        || (selection.resource_handle != 0u && item.resource_handle != 0u)
        || (selection.resource_view_handle != 0u && item.resource_view_handle != 0u)
        || (selection.constant_buffer_handle != 0u && item.constant_buffer_handle != 0u)) {
      item.shader_hash = selection.shader_hash;
      item.resource_handle = selection.resource_handle;
      item.resource_view_handle = selection.resource_view_handle;
      item.constant_buffer_handle = selection.constant_buffer_handle;
      item.is_current = true;
      return;
    }
  }
  selection.is_current = true;
  setting_open_tabs.push_back(selection);
}

SettingSelection& GetSelection(SettingSelection& selection) {
  for (auto& item : setting_open_tabs) {
    if (std::ranges::any_of(std::vector<std::pair<uint64_t, uint64_t>>({
                                {item.shader_hash, selection.shader_hash},
                                {item.resource_handle, selection.resource_handle},
                                {item.constant_buffer_handle, selection.constant_buffer_handle},
                                {item.resource_view_handle, selection.resource_view_handle},
                            }),
                            [](auto& pair) {
                              return (pair.second != 0u) && (pair.first == pair.second);
                            })) {
      return item;
    }
  }
  return selection;
}

std::optional<std::reference_wrapper<SettingSelection>> GetCurrentSelection() {
  for (auto& item : setting_open_tabs) {
    if (item.is_current) return item;
  }
  return std::nullopt;
}

void RemoveSelection(SettingSelection& selection) {
  auto iterator = setting_open_tabs.begin();
  while (iterator != setting_open_tabs.end()) {
    if (std::ranges::any_of(std::vector<std::pair<uint64_t, uint64_t>>({
                                {iterator->shader_hash, selection.shader_hash},
                                {iterator->resource_handle, selection.resource_handle},
                                {iterator->constant_buffer_handle, selection.constant_buffer_handle},
                                {iterator->resource_view_handle, selection.resource_view_handle},
                            }),
                            [](auto& pair) {
                              return (pair.second != 0u) && (pair.first == pair.second);
                            })) {
      setting_open_tabs.erase(iterator);
      return;
    }

    ++iterator;
  }
}

void RemoveDeadSelections() {
  auto len = setting_open_tabs.size();
  for (int i = len - 1; i >= 0; --i) {
    if (!setting_open_tabs[i].is_alive) {
      setting_open_tabs.erase(setting_open_tabs.begin() + i);
    }
  }
}

renodx::utils::resource::ResourceUpgradeInfo devkit_resource_clone_target = {
    .new_format = reshade::api::format::r16g16b16a16_float,
    .use_resource_view_hot_swap = true,
    .usage_set =
        static_cast<uint32_t>(reshade::api::resource_usage::shader_resource
                              | reshade::api::resource_usage::render_target),
    .view_upgrades = renodx::utils::resource::VIEW_UPGRADES_RGBA16F,
    .use_resource_view_cloning_and_upgrade = true,
};

renodx::utils::resource::ResourceUpgradeInfo devkit_texture_file_clone_target = {
    .new_format = reshade::api::format::r8g8b8a8_unorm,
    .use_resource_view_hot_swap = true,
    .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::shader_resource),
    .view_upgrades = renodx::utils::resource::VIEW_UPGRADES_RGBA8_UNORM,
    .use_resource_view_cloning_and_upgrade = true,
    .name = "devkit_texture_file_clone_target",
};

renodx::utils::resource::ResourceUpgradeInfo devkit_exr_file_clone_target = {
    .new_format = reshade::api::format::r16g16b16a16_float,
    .use_resource_view_hot_swap = true,
    .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::shader_resource),
    .view_upgrades = renodx::utils::resource::VIEW_UPGRADES_RGBA16F,
    .use_resource_view_cloning_and_upgrade = true,
    .name = "devkit_exr_file_clone_target",
};

[[nodiscard]] bool IsSupportedExrTargetFormat(reshade::api::format format) {
  switch (format) {
    case reshade::api::format::r16g16b16a16_typeless:
    case reshade::api::format::r16g16b16a16_float:
    case reshade::api::format::r32g32b32a32_typeless:
    case reshade::api::format::r32g32b32a32_float:
    case reshade::api::format::r11g11b10_float:
    case reshade::api::format::r10g10b10a2_typeless:
    case reshade::api::format::r10g10b10a2_unorm:
      return true;
    default:
      return renodx::utils::resource::replace::IsSupportedPngFormat(format);
  }
}

[[nodiscard]] renodx::utils::resource::ResourceInfo* TryGetTrackedResourceInfo(const reshade::api::resource& resource) {
  if (resource.handle == 0u) return nullptr;

  renodx::utils::resource::ResourceInfo* info = nullptr;
  renodx::utils::resource::UpdateResourceInfo(resource, [&info](renodx::utils::resource::ResourceInfo* resource_info) {
    info = resource_info;
  });
  return info;
}

[[nodiscard]] const char* GetResourceCloneToggleBlockedReason(
    reshade::api::device* device,
    const renodx::utils::resource::ResourceInfo* info,
    bool enabling,
    const renodx::utils::resource::ResourceUpgradeInfo* target = &devkit_resource_clone_target) {
  if (device == nullptr || info == nullptr) return "Resource is no longer tracked.";
  if (info->device != device) return "Resource belongs to a different device.";
  if (info->destroyed) return "Resource was destroyed.";
  if (target == nullptr) return "Clone target is not configured.";
  if (!enabling) {
    if (info->clone_target != target) {
      return "Resource is not managed by devkit clone hotswap.";
    }
    return nullptr;
  }
  if (info->is_clone) return "Resource is already a clone.";
  if (info->desc.type == reshade::api::resource_type::unknown
      || info->desc.type == reshade::api::resource_type::buffer) {
    return "Only texture resources can be clone-hotswapped.";
  }
  if (device->get_api() == reshade::api::device_api::d3d12) {
    return "DX12 per-resource clone hotswap is not supported in devkit yet.";
  }
  if (device->get_api() == reshade::api::device_api::vulkan) {
    return "Vulkan per-resource clone hotswap is not supported in devkit yet.";
  }
  if (enabling
      && info->clone_target != nullptr
      && info->clone_target != target) {
    return "Resource already uses a different clone target.";
  }
  if (target == &devkit_texture_file_clone_target || target == &devkit_exr_file_clone_target) {
    if (info->desc.type != reshade::api::resource_type::texture_2d
        && info->desc.type != reshade::api::resource_type::surface) {
      return "Only 2D textures are supported for file replacement.";
    }
    if (!renodx::utils::bitwise::HasFlag(info->desc.usage, reshade::api::resource_usage::shader_resource)) {
      return "Resource does not have shader-resource usage.";
    }
    if (info->desc.texture.samples != 1u) {
      return "Multisampled textures are not supported for file replacement.";
    }
    if (info->desc.texture.depth_or_layers != 1u) {
      return "Only single-layer textures are supported for file replacement.";
    }
    if (std::max<std::uint32_t>(info->desc.texture.levels, 1u) != 1u) {
      return "Only single-mip textures are supported for file replacement.";
    }
    if (target == &devkit_exr_file_clone_target) {
      if (!IsSupportedExrTargetFormat(info->desc.texture.format)) {
        return "Target texture format is not supported for EXR file replacement.";
      }
      return nullptr;
    }
    if (!renodx::utils::resource::replace::IsSupportedPngFormat(info->desc.texture.format)) {
      return "Only RGBA8/BGRA8 texture families are supported for file replacement.";
    }
    return nullptr;
  }
  if (!renodx::utils::bitwise::HasFlag(info->desc.usage, reshade::api::resource_usage::render_target)) {
    return "Resource does not have render-target usage.";
  }
  return nullptr;
}

[[nodiscard]] bool SetResourceCloneHotSwapState(
    reshade::api::device* device,
    const reshade::api::resource& resource,
    bool enabled,
    renodx::utils::resource::ResourceUpgradeInfo* target = &devkit_resource_clone_target) {
  bool found = false;
  bool blocked = false;
  std::string blocked_reason_text = {};
  bool changed = false;
  bool clone_enabled_before = false;
  bool clone_enabled_after = false;
  uint64_t clone_handle_before = 0u;
  uint64_t clone_handle_after = 0u;
  uintptr_t clone_target_before = 0u;
  uintptr_t clone_target_after = 0u;
  std::vector<uint64_t> resource_view_handles;

  renodx::utils::resource::UpdateResourceInfo(resource, [&](renodx::utils::resource::ResourceInfo* resource_info) {
    found = true;
    auto& info = *resource_info;
    clone_enabled_before = info.clone_enabled;
    clone_handle_before = info.clone.handle;
    clone_target_before = reinterpret_cast<uintptr_t>(info.clone_target);

    const auto* blocked_reason = GetResourceCloneToggleBlockedReason(device, &info, enabled, target);
    if (blocked_reason != nullptr) {
      blocked = true;
      blocked_reason_text = blocked_reason;
      clone_enabled_after = info.clone_enabled;
      clone_handle_after = info.clone.handle;
      clone_target_after = reinterpret_cast<uintptr_t>(info.clone_target);
      return;
    }

    if (enabled) {
      if (info.clone_target != target) {
        info.clone_target = target;
        changed = true;
      }
      const bool can_deactivate = target != nullptr && target->use_resource_view_hot_swap;
      if (!info.clone_enabled) {
        info.clone_enabled = true;
        info.clone_can_deactivate = can_deactivate;
        resource_view_handles.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
        changed = true;
      } else if (info.clone_can_deactivate != can_deactivate) {
        info.clone_can_deactivate = can_deactivate;
        resource_view_handles.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
        changed = true;
      }
    } else {
      if (info.clone_target != target) return;
      if (!info.clone_can_deactivate) return;
      if (info.clone_enabled) {
        info.clone_enabled = false;
        info.clone_can_deactivate = false;
        resource_view_handles.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
        changed = true;
      }
    }

    clone_enabled_after = info.clone_enabled;
    clone_handle_after = info.clone.handle;
    clone_target_after = reinterpret_cast<uintptr_t>(info.clone_target);
  });
  if (!resource_view_handles.empty()) {
    renodx::utils::resource::upgrade::UpdateResourceViewsCloneState(
        resource_view_handles,
        enabled,
        enabled && target != nullptr && target->use_resource_view_hot_swap);
  }

  std::stringstream s;
  s << "devkit::SetResourceCloneHotSwapState(";
  s << "target=" << (target == nullptr ? "null" : target->name.c_str());
  s << ", ";
  s << "request=" << (enabled ? "enable" : "disable");
  s << ", resource=" << PRINT_PTR(resource.handle);
  s << ", device_api=" << (device == nullptr ? -1 : static_cast<int>(device->get_api()));
  s << ", found=" << (found ? "true" : "false");
  s << ", blocked=" << (blocked ? "true" : "false");
  s << ", changed=" << (changed ? "true" : "false");
  if (found) {
    s << ", clone_target_before=" << PRINT_PTR(clone_target_before);
    s << ", clone_target_after=" << PRINT_PTR(clone_target_after);
    s << ", clone_enabled_before=" << (clone_enabled_before ? "true" : "false");
    s << ", clone_enabled_after=" << (clone_enabled_after ? "true" : "false");
    s << ", clone_handle_before=" << PRINT_PTR(clone_handle_before);
    s << ", clone_handle_after=" << PRINT_PTR(clone_handle_after);
  }
  if (blocked) {
    s << ", reason=\"" << blocked_reason_text << "\"";
  }
  s << ")";

  const auto level = [changed, blocked, found]() {
    if (changed) {
      return reshade::log::level::info;
    }
    if (blocked || !found) {
      return reshade::log::level::warning;
    }
    return reshade::log::level::debug;
  }();
  reshade::log::message(level, s.str().c_str());

  return changed;
}

[[nodiscard]] bool IsDevkitCloneManagedResource(const renodx::utils::resource::ResourceInfo* info) {
  return info != nullptr
         && !info->destroyed
         && !info->is_clone
         && info->clone_target == &devkit_resource_clone_target;
}

std::vector<std::pair<std::string, std::string>> setting_shader_defines;
bool setting_shader_defines_changed = false;
std::shared_mutex pending_created_swapchain_mutex;
std::unordered_map<HWND, reshade::api::swapchain_desc> pending_created_swapchain_descs;
thread_local std::optional<reshade::api::swapchain_desc> pending_created_swapchain_fallback_desc;

[[nodiscard]] bool IsFlipSwapchainPresentMode(uint32_t present_mode) {
  return present_mode == static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)
         || present_mode == static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_DISCARD);
}

[[nodiscard]] DeviceProxyMode DeviceProxyModeFromConfig(uint32_t value) {
  switch (value) {
    case 1u:
      return DeviceProxyMode::CURRENT_WINDOW;
    case 2u:
      return DeviceProxyMode::NEW_WINDOW;
    default:
      return DeviceProxyMode::NONE;
  }
}

[[nodiscard]] const char* GetDeviceProxyModeText(DeviceProxyMode mode) {
  switch (mode) {
    case DeviceProxyMode::CURRENT_WINDOW:
      return "Current Window";
    case DeviceProxyMode::NEW_WINDOW:
      return "New Window";
    case DeviceProxyMode::NONE:
    default:
      return "None";
  }
}

[[nodiscard]] bool IsDeviceProxySeparateHwndForced(DeviceData* data) {
  return data != nullptr && data->primary_swapchain_is_flip;
}

[[nodiscard]] DeviceProxyHwndRoute ResolveRequiredDeviceProxyHwndRoute(DeviceData* data) {
  if (IsDeviceProxySeparateHwndForced(data) || setting_device_proxy_mode != DeviceProxyMode::CURRENT_WINDOW) {
    return DeviceProxyHwndRoute::SEPARATE_HWND;
  }
  return DeviceProxyHwndRoute::SAME_HWND;
}

HWND g_device_proxy_output_window = nullptr;
DWORD g_device_proxy_output_window_thread_id = 0;
bool g_device_proxy_output_window_class_registered = false;
bool g_device_proxy_overlay_abort_requested = false;
bool g_device_proxy_reenable_pending = false;
std::optional<DeviceProxyHwndRoute> g_device_proxy_active_hwnd_route = std::nullopt;
constexpr const wchar_t* DEVICE_PROXY_OUTPUT_WINDOW_CLASS_NAME = L"RenoDXDevkitDeviceProxyOutputWindow";

LRESULT CALLBACK DeviceProxyOutputWindowProc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
  switch (message) {
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      if (hwnd == g_device_proxy_output_window) {
        g_device_proxy_output_window = nullptr;
        g_device_proxy_output_window_thread_id = 0;
      }
      return 0;
    default:
      return DefWindowProcW(hwnd, message, w_param, l_param);
  }
}

void DestroyDeviceProxyOutputWindow() {
  renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = 0u;
  if (g_device_proxy_output_window != nullptr) {
    if (IsWindow(g_device_proxy_output_window) == FALSE) {
      g_device_proxy_output_window = nullptr;
      g_device_proxy_output_window_thread_id = 0;
    } else {
      const DWORD current_thread_id = GetCurrentThreadId();
      DWORD window_thread_id = GetWindowThreadProcessId(g_device_proxy_output_window, nullptr);
      if (window_thread_id == 0) {
        window_thread_id = g_device_proxy_output_window_thread_id;
      }

      if (window_thread_id == current_thread_id || window_thread_id == 0) {
        if (DestroyWindow(g_device_proxy_output_window) == 0) {
          std::stringstream s;
          s << "devkit::DestroyDeviceProxyOutputWindow(DestroyWindow failed, error=0x"
            << std::hex << static_cast<uint32_t>(GetLastError()) << std::dec << ")";
          reshade::log::message(reshade::log::level::warning, s.str().c_str());
        } else {
          g_device_proxy_output_window = nullptr;
          g_device_proxy_output_window_thread_id = 0;
        }
      } else {
        if (PostMessageW(g_device_proxy_output_window, WM_CLOSE, 0, 0) == 0) {
          std::stringstream s;
          s << "devkit::DestroyDeviceProxyOutputWindow(PostMessage WM_CLOSE failed, error=0x"
            << std::hex << static_cast<uint32_t>(GetLastError()) << std::dec << ")";
          reshade::log::message(reshade::log::level::warning, s.str().c_str());
        }
      }
    }
  }
}

void PumpDeviceProxyOutputWindowMessages() {
  if (g_device_proxy_output_window == nullptr) return;
  if (IsWindow(g_device_proxy_output_window) == FALSE) {
    g_device_proxy_output_window = nullptr;
    g_device_proxy_output_window_thread_id = 0;
    return;
  }

  DWORD window_thread_id = GetWindowThreadProcessId(g_device_proxy_output_window, nullptr);
  if (window_thread_id == 0) {
    window_thread_id = g_device_proxy_output_window_thread_id;
  }
  if (window_thread_id != 0 && window_thread_id != GetCurrentThreadId()) return;

  MSG msg = {};
  while (PeekMessageW(&msg, g_device_proxy_output_window, 0u, 0u, PM_REMOVE) != 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

[[nodiscard]] bool EnsureDeviceProxyOutputWindow(DeviceData* data) {
  HWND source_hwnd = nullptr;
  uint32_t width = 1280u;
  uint32_t height = 720u;

  if (data != nullptr) {
    source_hwnd = data->primary_swapchain_hwnd;
    if (data->primary_swapchain_desc.has_value()) {
      const auto& desc = data->primary_swapchain_desc.value();
      width = std::max(1u, desc.back_buffer.texture.width);
      height = std::max(1u, desc.back_buffer.texture.height);
    }
  }

  if (source_hwnd != nullptr && (data == nullptr || !data->primary_swapchain_desc.has_value())) {
    RECT source_client_rect = {};
    if (GetClientRect(source_hwnd, &source_client_rect) != 0) {
      const LONG source_width = source_client_rect.right - source_client_rect.left;
      const LONG source_height = source_client_rect.bottom - source_client_rect.top;
      if (source_width > 0) width = static_cast<uint32_t>(source_width);
      if (source_height > 0) height = static_cast<uint32_t>(source_height);
    }
  }

  if (!g_device_proxy_output_window_class_registered) {
    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = DeviceProxyOutputWindowProc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = DEVICE_PROXY_OUTPUT_WINDOW_CLASS_NAME;

    const ATOM class_atom = RegisterClassExW(&window_class);
    if (class_atom == 0u && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      std::stringstream s;
      s << "devkit::EnsureDeviceProxyOutputWindow(RegisterClassExW failed, error=0x";
      s << std::hex << static_cast<uint32_t>(GetLastError()) << std::dec << ")";
      reshade::log::message(reshade::log::level::error, s.str().c_str());
      return false;
    }
    g_device_proxy_output_window_class_registered = true;
  }

  RECT host_rect = {
      100,
      100,
      100 + static_cast<LONG>(width),
      100 + static_cast<LONG>(height),
  };
  if (source_hwnd != nullptr) {
    (void)GetWindowRect(source_hwnd, &host_rect);
  }
  const int left = host_rect.left + 50;
  const int top = host_rect.top + 50;

  if (g_device_proxy_output_window != nullptr && IsWindow(g_device_proxy_output_window) == FALSE) {
    g_device_proxy_output_window = nullptr;
  }

  if (g_device_proxy_output_window == nullptr) {
    g_device_proxy_output_window = CreateWindowExW(
        WS_EX_APPWINDOW,
        DEVICE_PROXY_OUTPUT_WINDOW_CLASS_NAME,
        L"RenoDX Device Proxy Output",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        left,
        top,
        static_cast<int>(width),
        static_cast<int>(height),
        nullptr,
        nullptr,
        GetModuleHandleW(nullptr),
        nullptr);
    if (g_device_proxy_output_window == nullptr) {
      std::stringstream s;
      s << "devkit::EnsureDeviceProxyOutputWindow(CreateWindowExW failed, error=0x";
      s << std::hex << static_cast<uint32_t>(GetLastError()) << std::dec << ")";
      reshade::log::message(reshade::log::level::error, s.str().c_str());
      return false;
    }
    g_device_proxy_output_window_thread_id = GetWindowThreadProcessId(g_device_proxy_output_window, nullptr);
  }

  SetWindowPos(
      g_device_proxy_output_window,
      HWND_TOP,
      left,
      top,
      static_cast<int>(width),
      static_cast<int>(height),
      SWP_SHOWWINDOW);
  ShowWindow(g_device_proxy_output_window, SW_SHOW);
  UpdateWindow(g_device_proxy_output_window);

  return true;
}

[[nodiscard]] DeviceProxyHwndRoute ResolveEffectiveDeviceProxyHwndRoute(DeviceData* data) {
  if (IsDevkitDeviceProxyModeEnabled() && IsSharedDeviceProxyActive() && g_device_proxy_active_hwnd_route.has_value()) {
    return g_device_proxy_active_hwnd_route.value();
  }
  return ResolveRequiredDeviceProxyHwndRoute(data);
}

// With the Device Proxy presenting into the game's own window, ReShade still calls the system wglSwapBuffers after its
// present event, and that GL present would cover the proxy output. Dropping only the call that targets the proxy's window
// leaves the proxy's present intact. Installed lazily, and only when ReShade is loaded as opengl32.dll: other ReShade hook
// styles patch the same export, and the detour would then sit above ReShade's present event.
using WglSwapBuffersFunction = BOOL(WINAPI*)(HDC);
WglSwapBuffersFunction original_wgl_swap_buffers = nullptr;
std::atomic_bool wgl_swap_buffers_detour_attempted = false;

BOOL WINAPI OnWglSwapBuffers(HDC hdc) {
  if (renodx::utils::device_proxy::proxy_swap_chain != nullptr
      && reinterpret_cast<uintptr_t>(WindowFromDC(hdc)) == renodx::utils::device_proxy::proxy_swapchain_last_hwnd.load()) {
    return TRUE;
  }
  return original_wgl_swap_buffers(hdc);
}

std::vector<renodx::utils::detour::Export> wgl_swap_buffers_detours = {
    {"wglSwapBuffers", &original_wgl_swap_buffers, &OnWglSwapBuffers},
};

[[nodiscard]] bool PrepareDeviceProxyActivation(DeviceData* data) {
  const auto route = ResolveRequiredDeviceProxyHwndRoute(data);
  renodx::utils::device_proxy::SetSameHwndNonFlipBootstrap(route == DeviceProxyHwndRoute::SAME_HWND);

  if (route == DeviceProxyHwndRoute::SEPARATE_HWND) {
    if (!EnsureDeviceProxyOutputWindow(data)) {
      renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = 0u;
      reshade::log::message(
          reshade::log::level::error,
          "devkit::PrepareDeviceProxyActivation(failed: required separate output window could not be created)");
      g_device_proxy_active_hwnd_route.reset();
      return false;
    }
    renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = reinterpret_cast<uintptr_t>(g_device_proxy_output_window);
  } else {
    DestroyDeviceProxyOutputWindow();
    renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = 0u;

    if (data != nullptr && data->device != nullptr && data->device->get_api() == reshade::api::device_api::opengl
        && !wgl_swap_buffers_detour_attempted.exchange(true)) {
      std::array<wchar_t, MAX_PATH> reshade_path = {};
      GetModuleFileNameW(reshade::internal::get_reshade_module_handle(), reshade_path.data(), static_cast<DWORD>(reshade_path.size()));
      std::array<wchar_t, MAX_PATH> system_directory = {};
      GetSystemDirectoryW(system_directory.data(), static_cast<UINT>(system_directory.size()));
      HMODULE system_opengl = GetModuleHandleW((std::wstring(system_directory.data()) + L"\\opengl32.dll").c_str());
      if (_wcsicmp(std::filesystem::path(reshade_path.data()).filename().c_str(), L"opengl32.dll") != 0 || system_opengl == nullptr
          || !renodx::utils::detour::Install(system_opengl, wgl_swap_buffers_detours).Complete()) {
        reshade::log::message(
            reshade::log::level::warning,
            "devkit: wglSwapBuffers detour not installed (ReShade is not opengl32.dll or the hook failed), the game keeps presenting its GL frame");
      }
    }
  }

  g_device_proxy_active_hwnd_route = route;
  return true;
}

[[nodiscard]] bool UpdateDeviceProxyHwndOverride(DeviceData* data) {
  if (!IsDevkitDeviceProxyModeEnabled() || !IsSharedDeviceProxyActive()) {
    g_device_proxy_active_hwnd_route.reset();
    DestroyDeviceProxyOutputWindow();
    return false;
  }

  const auto route = ResolveEffectiveDeviceProxyHwndRoute(data);
  if (!g_device_proxy_active_hwnd_route.has_value()) {
    g_device_proxy_active_hwnd_route = route;
  }
  renodx::utils::device_proxy::SetSameHwndNonFlipBootstrap(route == DeviceProxyHwndRoute::SAME_HWND);
  if (route == DeviceProxyHwndRoute::SAME_HWND) {
    DestroyDeviceProxyOutputWindow();
    renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = 0u;
    return true;
  }

  if (!EnsureDeviceProxyOutputWindow(data)) {
    reshade::log::message(
        reshade::log::level::warning,
        "devkit::UpdateDeviceProxyHwndOverride(failed to ensure output window)");
    renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = 0u;
    return false;
  }

  renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override = reinterpret_cast<uintptr_t>(g_device_proxy_output_window);

  return true;
}

std::shared_mutex device_data_list_mutex;
std::vector<DeviceData*> device_data_list;

[[nodiscard]] DeviceData* GetSelectedDeviceData() {
  std::shared_lock lock(device_data_list_mutex);
  if (device_data_list.empty()) return nullptr;
  const uint32_t index = std::min<uint32_t>(
      device_data_index.load(std::memory_order_relaxed),
      static_cast<uint32_t>(device_data_list.size() - 1u));
  return device_data_list[index];
}

[[nodiscard]] devkit_device_summary::DeviceSummary BuildDeviceSummary(size_t index, DeviceData* device_data, bool is_selected) {
  std::shared_lock device_lock(device_data->mutex);
  auto* device = device_data->device;

  auto summary = devkit_device_summary::DeviceSummary{
      .index = index,
      .is_selected = is_selected,
      .device_handle = FormatPointer(device),
      .api = StreamToString(device->get_api()),
      .is_d3d9_ex = device_data->is_d3d9_ex,
      .is_d3d9_pure_device = device_data->is_d3d9_pure_device,
      .is_display_proxy = device_data->is_display_proxy,
      .tracked_shaders = device_data->shader_details.size(),
      .captured_draws = device_data->draw_details_list.size(),
      .live_pipelines = device_data->live_pipelines.size(),
      .swapchains = device_data->swapchain_descs.size() + device_data->display_proxy_back_buffer_views.size(),
      .snapshot_rows = device_data->snapshot_rows.size(),
      .snapshot_rows_valid = device_data->snapshot_rows_valid,
      .resource_usage_entries = device_data->resource_usage_by_handle.size(),
      .snapshot_queued = snapshot_queued_device == device,
      // A snapshot is still being finished until it completes (a Vulkan one after its constant buffer readback).
      .snapshot_active = (snapshot_device == device || device_data->completed_snapshot_id < device_data->snapshot_id),
  };

  if (device_data->primary_swapchain_desc.has_value()) {
    summary.primary_swapchain = devkit_device_summary::PrimarySwapchainSummary(
        *device_data->primary_swapchain_desc,
        device_data->primary_swapchain_is_flip,
        device_data->primary_swapchain_hwnd);
  }

  for (const auto& [swapchain, back_buffer_views] : device_data->display_proxy_back_buffer_views) {
    (void)swapchain;
    for (const auto& back_buffer_view : back_buffer_views) {
      summary.back_buffer_views.push_back(devkit_device_summary::BackBufferViewSummary{
          .resource_view_handle = FormatHandle(back_buffer_view.view.handle),
          .resource_handle = FormatHandle(back_buffer_view.back_buffer.handle),
          .width = back_buffer_view.back_buffer_desc.texture.width,
          .height = back_buffer_view.back_buffer_desc.texture.height,
          .format = StreamToString(back_buffer_view.back_buffer_desc.texture.format),
      });
    }
  }

  return summary;
}

[[nodiscard]] std::string ResourceBindTypeToString(ResourceBind::BindType bind_type) {
  switch (bind_type) {
    case ResourceBind::BindType::SRV: return "srv";
    case ResourceBind::BindType::UAV: return "uav";
    case ResourceBind::BindType::CBV: return "cbv";
    default:                          return "unknown";
  }
}

[[nodiscard]] bool IsResourceBindUsedByShader(
    const std::optional<std::vector<ResourceBind>>& resource_binds,
    ResourceBind::BindType bind_type,
    uint32_t slot,
    uint32_t space) {
  if (!resource_binds.has_value()) return false;
  return std::ranges::any_of(*resource_binds, [bind_type, slot, space](const ResourceBind& bind) {
    return bind.type == bind_type && bind.slot == slot && bind.space == space;
  });
}

[[nodiscard]] devkit_shader_summary::TrackedShaderSummary BuildTrackedShaderSummary(
    uint32_t shader_hash,
    const ShaderDetails& shader_details,
    bool include_resource_binds = false) {
  auto summary = devkit_shader_summary::TrackedShaderSummary{
      .hash = FormatShaderHash(shader_hash),
      .hash_value = shader_hash,
      .stage = StreamToString(shader_details.shader_type),
      .source = ShaderDetails::SHADER_SOURCE_NAMES[static_cast<size_t>(shader_details.shader_source)],
      .shader_data_size = shader_details.shader_data.size(),
      .has_addon_shader = !shader_details.addon_shader.empty(),
      .has_disk_shader = shader_details.disk_shader.has_value(),
      .bypass_draw = shader_details.bypass_draw,
      .entrypoint = shader_details.entrypoint,
  };

  if (shader_details.program_version.has_value()) {
    summary.program_version = std::format(
        "{}_{}_{}",
        shader_details.program_version->GetKindAbbr(),
        shader_details.program_version->GetMajor(),
        shader_details.program_version->GetMinor());
  }
  if (shader_details.resource_binds.has_value()) {
    summary.resource_bind_count = shader_details.resource_binds->size();
    if (include_resource_binds) {
      std::vector<devkit_draw_summary::ResourceBindSummary> resource_binds = {};
      resource_binds.reserve(shader_details.resource_binds->size());
      for (const auto& resource_bind : shader_details.resource_binds.value()) {
        resource_binds.push_back(devkit_draw_summary::ResourceBindSummary{
            .type = ResourceBindTypeToString(resource_bind.type),
            .slot = resource_bind.slot,
            .space = resource_bind.space,
        });
      }
      summary.resource_binds = std::move(resource_binds);
    }
  }
  if (shader_details.disk_shader.has_value()) {
    summary.disk_shader = devkit_shader_summary::DiskShaderSummary{
        .path = shader_details.disk_shader->file_path.string(),
        .compilation_ok = shader_details.disk_shader->IsCompilationOK(),
    };
  }

  return summary;
}

[[nodiscard]] devkit_resource_view_summary::ResourceViewSummary BuildResourceViewSummary(
    const ResourceViewDetails& resource_view_details) {
  auto summary = devkit_resource_view_summary::ResourceViewSummary{
      .resource_view_handle = FormatHandle(resource_view_details.resource_view.handle),
      .resource_view_reflection = resource_view_details.resource_view_reflection.empty()
                                      ? std::nullopt
                                      : std::optional<std::string>(resource_view_details.resource_view_reflection),
      .view = devkit_resource_view_summary::ViewSummary(resource_view_details.resource_view_desc),
      .resource_handle = resource_view_details.resource.handle == 0u
                             ? std::nullopt
                             : std::optional<std::string>(FormatHandle(resource_view_details.resource.handle)),
      .resource_reflection = resource_view_details.resource_reflection.empty()
                                 ? std::nullopt
                                 : std::optional<std::string>(resource_view_details.resource_reflection),
      .resource = devkit_resource_view_summary::ResourceSummary(resource_view_details.resource_desc),
      .mod = {
          .is_swapchain = resource_view_details.is_swapchain,
          .is_render_target_upgraded = resource_view_details.is_rtv_upgraded,
          .is_resource_upgraded = resource_view_details.is_res_upgraded,
          .is_render_target_cloned = resource_view_details.is_rtv_cloned,
          .is_resource_cloned = resource_view_details.is_res_cloned,
      },
  };

  if (resource_view_details.initial_upload.has_value() || resource_view_details.latest_upload.has_value()) {
    auto upload = devkit_resource_view_summary::UploadSummary{};
    auto make_upload_signature = [](const renodx::utils::resource::ResourceUploadSignature& signature) {
      return devkit_resource_view_summary::UploadSignatureSummary{
          .source = std::string(renodx::utils::resource::ResourceUploadSourceName(signature.source)),
          .label = FormatUploadSignatureSummary(signature),
          .subresource = signature.subresource,
          .crc32 = FormatTextureReplaceCrc32(signature.crc32),
          .crc32_value = signature.crc32,
          .format = StreamToString(signature.format),
          .format_value = static_cast<std::uint32_t>(signature.format),
          .width = signature.width,
          .height = signature.height,
          .depth_or_layers = signature.depth_or_layers,
          .row_pitch = signature.row_pitch,
          .slice_pitch = signature.slice_pitch,
          .source_size = signature.source_size,
          .full_update = signature.full_update,
      };
    };
    if (resource_view_details.initial_upload.has_value()) {
      upload.initial = make_upload_signature(resource_view_details.initial_upload.value());
    }
    if (resource_view_details.latest_upload.has_value()) {
      upload.latest = make_upload_signature(resource_view_details.latest_upload.value());
    }
    summary.upload = std::move(upload);
  }

  if (resource_view_details.resource.handle != 0u
      && resource_view_details.resource_desc.type == reshade::api::resource_type::texture_2d) {
    const bool has_initial_data = resource_view_details.initial_upload.has_value();
    const auto* blocked_reason = has_initial_data
                                     ? GetDefaultBootTextureReplacementBlockedReason(resource_view_details.resource_desc)
                                     : "No create_resource initial_data was captured.";
    auto texture_replace = devkit_resource_view_summary::TextureReplaceSummary{
        .has_initial_data = has_initial_data,
        .boot_compatible = CanUseBootTextureReplacementPath(resource_view_details.initial_upload),
        .default_rule_match = has_initial_data && blocked_reason == nullptr,
        .reason = blocked_reason == nullptr ? std::nullopt : std::optional<std::string>(blocked_reason),
    };
    if (resource_view_details.initial_upload.has_value() && texture_replace.boot_compatible) {
      const auto& initial_upload = resource_view_details.initial_upload.value();
      const auto boot_path = BuildBootTextureReplacementPath(initial_upload);
      texture_replace.boot_file_name = boot_path.filename().string();
      texture_replace.boot_path = boot_path.string();
    }
    summary.texture_replace = std::move(texture_replace);
  }

  if (resource_view_details.clone_view.handle != 0u || resource_view_details.clone_resource.handle != 0u) {
    summary.clone = devkit_resource_view_summary::CloneSummary{
        .resource_view_handle = resource_view_details.clone_view.handle == 0u
                                    ? std::nullopt
                                    : std::optional<std::string>(FormatHandle(resource_view_details.clone_view.handle)),
        .resource_handle = resource_view_details.clone_resource.handle == 0u
                               ? std::nullopt
                               : std::optional<std::string>(FormatHandle(resource_view_details.clone_resource.handle)),
        .view = devkit_resource_view_summary::ViewSummary(resource_view_details.clone_view_desc),
        .resource = devkit_resource_view_summary::ResourceSummary(resource_view_details.clone_resource_desc),
    };
  }

  return summary;
}

[[nodiscard]] devkit_draw_summary::DrawSummary BuildDrawSummary(
    size_t draw_index,
    const DrawDetails& draw_details,
    bool include_details,
    bool include_constant_values) {
  std::set<uint32_t> shader_hashes;
  for (const auto& pipeline_bind : draw_details.pipeline_binds) {
    shader_hashes.insert(pipeline_bind.shader_hashes.begin(), pipeline_bind.shader_hashes.end());
  }

  auto draw_summary = devkit_draw_summary::DrawSummary{
      .index = draw_index,
      .method = draw_details.DrawMethodString(),
      .timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(draw_details.timestamp.time_since_epoch()).count(),
      .srv_count = draw_details.srv_binds.size(),
      .uav_count = draw_details.uav_binds.size(),
      .constant_count = draw_details.constants.size(),
      .render_target_count = draw_details.render_targets.size(),
      .pipeline_count = draw_details.pipeline_binds.size(),
  };
  draw_summary.shader_hashes.reserve(shader_hashes.size());
  for (auto shader_hash : shader_hashes) {
    draw_summary.shader_hashes.push_back(FormatShaderHash(shader_hash));
  }
  if (draw_details.copy_source.handle != 0u) {
    draw_summary.copy_source_handle = FormatHandle(draw_details.copy_source.handle);
  }
  if (draw_details.copy_destination.handle != 0u) {
    draw_summary.copy_destination_handle = FormatHandle(draw_details.copy_destination.handle);
  }

  if (draw_details.IsDispatch()) {
    draw_summary.active_shader_stage = StreamToString(reshade::api::pipeline_stage::compute_shader);
  } else if (draw_details.IsDraw()) {
    draw_summary.active_shader_stage = StreamToString(reshade::api::pipeline_stage::pixel_shader);
  }

  if (!include_details) {
    return draw_summary;
  }

  std::vector<devkit_draw_summary::SlotResourceBindingSummary> srv_bindings = {};
  srv_bindings.reserve(draw_details.srv_binds.size());
  for (const auto& [slot_space, resource_view_details] : draw_details.srv_binds) {
    const auto slot = slot_space.first;
    const auto space = slot_space.second;
    srv_bindings.push_back(devkit_draw_summary::SlotResourceBindingSummary{
        .slot = slot,
        .space = space,
        .used_by_active_shader =
            IsResourceBindUsedByShader(draw_details.resource_binds, ResourceBind::BindType::SRV, slot, space),
        .resource_view = BuildResourceViewSummary(resource_view_details),
    });
  }

  std::vector<devkit_draw_summary::SlotResourceBindingSummary> uav_bindings = {};
  uav_bindings.reserve(draw_details.uav_binds.size());
  for (const auto& [slot_space, resource_view_details] : draw_details.uav_binds) {
    const auto slot = slot_space.first;
    const auto space = slot_space.second;
    uav_bindings.push_back(devkit_draw_summary::SlotResourceBindingSummary{
        .slot = slot,
        .space = space,
        .used_by_active_shader =
            IsResourceBindUsedByShader(draw_details.resource_binds, ResourceBind::BindType::UAV, slot, space),
        .resource_view = BuildResourceViewSummary(resource_view_details),
    });
  }

  const auto to_floats = [](std::span<const uint32_t> words) {
    std::vector<float> floats;
    floats.reserve(words.size());
    for (const auto word : words) {
      floats.push_back(std::bit_cast<float>(word));
    }
    return floats;
  };

  // Names from a shader's reflection (the active shader's, or the D3D9 vertex shader's) for the words
  // [first_word, first_word + word_count) of one register set, register and space; std::nullopt when it was not parsed.
  const auto name_values = [](
                               const std::shared_ptr<const std::vector<ConstantVariable>>& variables,
                               const ConstantVariableSource& source,
                               uint64_t first_word,
                               size_t word_count) -> std::optional<std::vector<devkit_draw_summary::ValueNameSummary>> {
    if (variables == nullptr) return std::nullopt;
    std::vector<devkit_draw_summary::ValueNameSummary> value_names;
    for (const auto& variable : *variables) {
      if (variable.register_set != source.register_set || variable.slot != source.slot || variable.space != source.space) {
        continue;
      }
      if (variable.first_word < first_word || variable.first_word >= first_word + word_count) continue;
      const auto index = static_cast<uint32_t>(variable.first_word - first_word);
      value_names.push_back(devkit_draw_summary::ValueNameSummary{
          .name = variable.name,
          .index = index,
          .count = std::min(variable.word_count, static_cast<uint32_t>(word_count - index)),
      });
    }
    return value_names;
  };

  std::vector<devkit_draw_summary::ConstantBufferSummary> constant_buffers = {};
  constant_buffers.reserve(draw_details.constants.size());
  for (const auto& [slot_space, buffer_range] : draw_details.constants) {
    const auto slot = slot_space.first;
    const auto space = slot_space.second;
    if (buffer_range.buffer.handle == 0u) continue;
    auto& constant_buffer = constant_buffers.emplace_back(devkit_draw_summary::ConstantBufferSummary{
        .slot = slot,
        .space = space,
        .buffer_handle = FormatHandle(buffer_range.buffer.handle),
        .offset = buffer_range.offset,
        .size = buffer_range.size == UINT64_MAX ? std::nullopt : std::optional<std::uint64_t>(buffer_range.size),
        .full_range = buffer_range.size == UINT64_MAX,
        .used_by_active_shader =
            IsResourceBindUsedByShader(draw_details.resource_binds, ResourceBind::BindType::CBV, slot, space),
    });
    if (!include_constant_values) continue;
    const auto captured_bytes = draw_details.constant_buffer_bytes.find(slot_space);
    const auto values_source = draw_details.constant_buffer_values_source;
    if (values_source == DrawDetails::ConstantBufferValuesSource::UNSUPPORTED_API) {
      constant_buffer.values_source = "unsupported_api";
    } else if (captured_bytes == draw_details.constant_buffer_bytes.end()) {
      constant_buffer.values_source = "not_read_by_shader";
    } else if (!captured_bytes->second.has_value()) {
      switch (values_source) {
        case DrawDetails::ConstantBufferValuesSource::CPU_MAPPED:
          constant_buffer.values_source = "not_cpu_readable";
          break;
        case DrawDetails::ConstantBufferValuesSource::GPU_COPY:
          constant_buffer.values_source = "not_copied";
          break;
        default:
          constant_buffer.values_source = "untracked";
          break;
      }
    } else {
      const auto& bytes = captured_bytes->second.value();
      std::vector<uint32_t> words(bytes.size() / sizeof(uint32_t));
      std::memcpy(words.data(), bytes.data(), words.size() * sizeof(uint32_t));
      switch (values_source) {
        case DrawDetails::ConstantBufferValuesSource::CPU_MAPPED:
          constant_buffer.values_source = "cpu_mapped";
          break;
        case DrawDetails::ConstantBufferValuesSource::GPU_COPY:
          constant_buffer.values_source = "gpu_copy";
          break;
        default:
          constant_buffer.values_source = "cpu_cache";
          break;
      }
      constant_buffer.values_truncated = bytes.size() == MAX_CAPTURED_CONSTANT_BUFFER_BYTES
                                         && buffer_range.size > MAX_CAPTURED_CONSTANT_BUFFER_BYTES;
      constant_buffer.float_values = to_floats(words);
      // The captured words start at the bound offset, where the cbuffer's offset 0 is.
      constant_buffer.value_names = name_values(
          draw_details.constant_variables,
          {.register_set = ConstantVariable::RegisterSet::CONSTANT_BUFFER, .slot = slot, .space = space},
          0u,
          words.size());
      constant_buffer.uint_values = std::move(words);
    }
  }

  if (include_constant_values) {
    std::vector<devkit_draw_summary::PushConstantSummary> push_constants = {};
    push_constants.reserve(draw_details.push_constants.size());
    for (const auto& [push_constant_key, pushed] : draw_details.push_constants) {
      const auto& [layout_handle, layout_param, stages, gl_program] = push_constant_key;
      std::optional<std::vector<devkit_draw_summary::ValueNameSummary>> value_names = std::nullopt;
      std::vector<devkit_draw_summary::ValueWordsSummary> names_without_values;
      if (pushed.named_by.has_value()) {
        const auto& source = pushed.named_by.value();
        const auto& variables = (stages == reshade::api::shader_stage::vertex ? draw_details.vertex_constant_variables
                                                                              : draw_details.constant_variables);
        value_names = name_values(variables, source, pushed.first_written, pushed.values.size());
        // Variables of the same register set with no word in the captured span: no recorded call set them, so only their
        // name and absolute word can be listed. Past the capture cap the game may have set them, so they are left out.
        if (variables != nullptr) {
          const uint64_t captured_end = static_cast<uint64_t>(pushed.first_written) + pushed.values.size();
          for (const auto& variable : *variables) {
            if (variable.register_set != source.register_set || variable.slot != source.slot
                || variable.space != source.space) {
              continue;
            }
            const uint64_t variable_end = (variable.word_count == UINT32_MAX
                                               ? UINT64_MAX
                                               : static_cast<uint64_t>(variable.first_word) + variable.word_count);
            const bool overlaps_capture = variable.first_word < captured_end && variable_end > pushed.first_written;
            if (overlaps_capture) continue;
            if (pushed.values_truncated && variable.first_word >= captured_end) continue;
            names_without_values.push_back(devkit_draw_summary::ValueWordsSummary{
                .name = variable.name,
                .word = variable.first_word,
                .count = (variable.word_count == UINT32_MAX
                              ? std::nullopt
                              : std::optional<uint32_t>(variable.word_count)),
            });
          }
        }
      }
      // Words inside the captured span that no push wrote read 0; list them so such a 0 is not taken for a written one.
      std::vector<devkit_draw_summary::ValueRangeSummary> unwritten_ranges;
      for (uint32_t index = 0u; index < pushed.written.size(); ++index) {
        if (pushed.written[index]) continue;
        if (!unwritten_ranges.empty()
            && unwritten_ranges.back().index + unwritten_ranges.back().count == index) {
          ++unwritten_ranges.back().count;
        } else {
          unwritten_ranges.push_back({.index = index, .count = 1u});
        }
      }
      push_constants.push_back(devkit_draw_summary::PushConstantSummary{
          .layout_handle = FormatHandle(layout_handle),
          .layout_param = layout_param,
          .stages = StreamToString(stages),
          .first_value = pushed.first_written,
          .float_values = to_floats(pushed.values),
          .uint_values = pushed.values,
          .value_names = std::move(value_names),
          .gl_program = (gl_program == 0u ? std::nullopt : std::optional<std::uint32_t>(gl_program)),
          .values_truncated = pushed.values_truncated,
          .unwritten_ranges = std::move(unwritten_ranges),
          .names_without_values = std::move(names_without_values),
          .values_source = (pushed.read_from_device ? std::optional<std::string>("device") : std::nullopt),
      });
    }
    draw_summary.push_constants = std::move(push_constants);
  }

  std::vector<devkit_draw_summary::RenderTargetSummary> render_targets = {};
  render_targets.reserve(draw_details.render_targets.size());
  for (const auto& [rtv_index, resource_view_details] : draw_details.render_targets) {
    render_targets.push_back(devkit_draw_summary::RenderTargetSummary{
        .rtv_index = rtv_index,
        .resource_view = BuildResourceViewSummary(resource_view_details),
        .blend = draw_details.blend_desc.has_value()
                     ? std::optional<devkit_draw_summary::BlendAttachmentSummary>(
                           devkit_draw_summary::BlendAttachmentSummary{
                               .rtv_index = rtv_index,
                               .blend_enable = draw_details.blend_desc->blend_enable[rtv_index],
                               .logic_op_enable = draw_details.blend_desc->logic_op_enable[rtv_index],
                               .source_color_blend_factor =
                                   StreamToString(draw_details.blend_desc->source_color_blend_factor[rtv_index]),
                               .dest_color_blend_factor =
                                   StreamToString(draw_details.blend_desc->dest_color_blend_factor[rtv_index]),
                               .color_blend_op = StreamToString(draw_details.blend_desc->color_blend_op[rtv_index]),
                               .source_alpha_blend_factor =
                                   StreamToString(draw_details.blend_desc->source_alpha_blend_factor[rtv_index]),
                               .dest_alpha_blend_factor =
                                   StreamToString(draw_details.blend_desc->dest_alpha_blend_factor[rtv_index]),
                               .alpha_blend_op = StreamToString(draw_details.blend_desc->alpha_blend_op[rtv_index]),
                               .logic_op = StreamToString(draw_details.blend_desc->logic_op[rtv_index]),
                               .render_target_write_mask =
                                   static_cast<uint32_t>(draw_details.blend_desc->render_target_write_mask[rtv_index]),
                               .render_target_write_mask_hex = std::format(
                                   "0x{:X}",
                                   static_cast<uint32_t>(draw_details.blend_desc->render_target_write_mask[rtv_index])),
                           })
                     : std::nullopt,
    });
  }

  std::vector<devkit_draw_summary::PipelineBindSummary> pipelines = {};
  pipelines.reserve(draw_details.pipeline_binds.size());
  for (const auto& pipeline_bind : draw_details.pipeline_binds) {
    std::vector<std::string> shader_hashes = {};
    shader_hashes.reserve(pipeline_bind.shader_hashes.size());
    for (auto shader_hash : pipeline_bind.shader_hashes) {
      shader_hashes.push_back(FormatShaderHash(shader_hash));
    }
    pipelines.push_back(devkit_draw_summary::PipelineBindSummary{
        .pipeline_handle = FormatHandle(pipeline_bind.pipeline.handle),
        .stage = StreamToString(pipeline_bind.pipeline_stage),
        .shader_hashes = std::move(shader_hashes),
    });
  }

  draw_summary.srv_bindings = std::move(srv_bindings);
  draw_summary.uav_bindings = std::move(uav_bindings);
  draw_summary.constant_buffers = std::move(constant_buffers);
  draw_summary.render_targets = std::move(render_targets);
  draw_summary.pipelines = std::move(pipelines);

  if (draw_details.resource_binds.has_value()) {
    std::vector<devkit_draw_summary::ResourceBindSummary> shader_resource_binds = {};
    shader_resource_binds.reserve(draw_details.resource_binds->size());
    for (const auto& resource_bind : draw_details.resource_binds.value()) {
      shader_resource_binds.push_back(devkit_draw_summary::ResourceBindSummary{
          .type = ResourceBindTypeToString(resource_bind.type),
          .slot = resource_bind.slot,
          .space = resource_bind.space,
      });
    }
    draw_summary.shader_resource_binds = std::move(shader_resource_binds);
  }

  if (draw_details.blend_desc.has_value()) {
    std::vector<devkit_draw_summary::BlendAttachmentSummary> attachments = {};
    attachments.reserve(draw_details.render_targets.size());
    for (const auto& [rtv_index, render_target] : draw_details.render_targets) {
      (void)render_target;
      attachments.push_back(devkit_draw_summary::BlendAttachmentSummary{
          .rtv_index = rtv_index,
          .blend_enable = draw_details.blend_desc->blend_enable[rtv_index],
          .logic_op_enable = draw_details.blend_desc->logic_op_enable[rtv_index],
          .source_color_blend_factor =
              StreamToString(draw_details.blend_desc->source_color_blend_factor[rtv_index]),
          .dest_color_blend_factor = StreamToString(draw_details.blend_desc->dest_color_blend_factor[rtv_index]),
          .color_blend_op = StreamToString(draw_details.blend_desc->color_blend_op[rtv_index]),
          .source_alpha_blend_factor =
              StreamToString(draw_details.blend_desc->source_alpha_blend_factor[rtv_index]),
          .dest_alpha_blend_factor = StreamToString(draw_details.blend_desc->dest_alpha_blend_factor[rtv_index]),
          .alpha_blend_op = StreamToString(draw_details.blend_desc->alpha_blend_op[rtv_index]),
          .logic_op = StreamToString(draw_details.blend_desc->logic_op[rtv_index]),
          .render_target_write_mask = static_cast<uint32_t>(draw_details.blend_desc->render_target_write_mask[rtv_index]),
          .render_target_write_mask_hex = std::format(
              "0x{:X}",
              static_cast<uint32_t>(draw_details.blend_desc->render_target_write_mask[rtv_index])),
      });
    }

    draw_summary.blend_state = devkit_draw_summary::BlendStateSummary{
        .alpha_to_coverage_enable = draw_details.blend_desc->alpha_to_coverage_enable,
        .blend_constant = {
            draw_details.blend_desc->blend_constant[0],
            draw_details.blend_desc->blend_constant[1],
            draw_details.blend_desc->blend_constant[2],
            draw_details.blend_desc->blend_constant[3],
        },
        .attachments = std::move(attachments),
    };
  }

  if (draw_details.d3d9_fixed_function.has_value()) {
    const auto op_name = [](DWORD op) -> std::string {
      switch (op) {
        case D3DTOP_DISABLE:                   return "disable";
        case D3DTOP_SELECTARG1:                return "select_arg1";
        case D3DTOP_SELECTARG2:                return "select_arg2";
        case D3DTOP_MODULATE:                  return "modulate";
        case D3DTOP_MODULATE2X:                return "modulate2x";
        case D3DTOP_MODULATE4X:                return "modulate4x";
        case D3DTOP_ADD:                       return "add";
        case D3DTOP_ADDSIGNED:                 return "add_signed";
        case D3DTOP_ADDSIGNED2X:               return "add_signed2x";
        case D3DTOP_SUBTRACT:                  return "subtract";
        case D3DTOP_ADDSMOOTH:                 return "add_smooth";
        case D3DTOP_BLENDDIFFUSEALPHA:         return "blend_diffuse_alpha";
        case D3DTOP_BLENDTEXTUREALPHA:         return "blend_texture_alpha";
        case D3DTOP_BLENDFACTORALPHA:          return "blend_factor_alpha";
        case D3DTOP_BLENDTEXTUREALPHAPM:       return "blend_texture_alpha_pm";
        case D3DTOP_BLENDCURRENTALPHA:         return "blend_current_alpha";
        case D3DTOP_PREMODULATE:               return "premodulate";
        case D3DTOP_MODULATEALPHA_ADDCOLOR:    return "modulate_alpha_add_color";
        case D3DTOP_MODULATECOLOR_ADDALPHA:    return "modulate_color_add_alpha";
        case D3DTOP_MODULATEINVALPHA_ADDCOLOR: return "modulate_inv_alpha_add_color";
        case D3DTOP_MODULATEINVCOLOR_ADDALPHA: return "modulate_inv_color_add_alpha";
        case D3DTOP_BUMPENVMAP:                return "bump_env_map";
        case D3DTOP_BUMPENVMAPLUMINANCE:       return "bump_env_map_luminance";
        case D3DTOP_DOTPRODUCT3:               return "dot_product3";
        case D3DTOP_MULTIPLYADD:               return "multiply_add";
        case D3DTOP_LERP:                      return "lerp";
        default:                               return std::format("unknown_{}", op);
      }
    };
    const auto argument = [](DWORD value) {
      std::string source;
      switch (value & D3DTA_SELECTMASK) {
        case D3DTA_DIFFUSE:  source = "diffuse"; break;
        case D3DTA_CURRENT:  source = "current"; break;
        case D3DTA_TEXTURE:  source = "texture"; break;
        case D3DTA_TFACTOR:  source = "texture_factor"; break;
        case D3DTA_SPECULAR: source = "specular"; break;
        case D3DTA_TEMP:     source = "temp"; break;
        case D3DTA_CONSTANT: source = "constant"; break;
        default:             source = std::format("unknown_{}", value & D3DTA_SELECTMASK); break;
      }
      return devkit_draw_summary::TextureStageArgumentSummary{
          .source = std::move(source),
          .complement = (value & D3DTA_COMPLEMENT) != 0u,
          .alpha_replicate = (value & D3DTA_ALPHAREPLICATE) != 0u,
      };
    };
    // ARG0 is an operand only of the three-operand ops; RESULTARG is listed only when it is not the default CURRENT.
    const auto uses_arg0 = [](DWORD op) { return op == D3DTOP_MULTIPLYADD || op == D3DTOP_LERP; };
    const auto& fixed_function = draw_details.d3d9_fixed_function.value();
    std::vector<devkit_draw_summary::TextureStageSummary> stages;
    stages.reserve(fixed_function.stages.size());
    for (const auto& stage : fixed_function.stages) {
      stages.push_back(devkit_draw_summary::TextureStageSummary{
          .stage = stage.stage,
          .color_op = op_name(stage.color_op),
          .color_arg0 = (uses_arg0(stage.color_op) ? std::optional(argument(stage.color_arg0)) : std::nullopt),
          .color_arg1 = argument(stage.color_arg1),
          .color_arg2 = argument(stage.color_arg2),
          .alpha_op = op_name(stage.alpha_op),
          .alpha_arg0 = (uses_arg0(stage.alpha_op) ? std::optional(argument(stage.alpha_arg0)) : std::nullopt),
          .alpha_arg1 = argument(stage.alpha_arg1),
          .alpha_arg2 = argument(stage.alpha_arg2),
          .result_arg = (stage.result_arg == D3DTA_CURRENT ? std::nullopt : std::optional(argument(stage.result_arg))),
      });
      if (std::ranges::any_of(
              std::array{stage.color_arg0, stage.color_arg1, stage.color_arg2, stage.alpha_arg0, stage.alpha_arg1, stage.alpha_arg2},
              [](DWORD arg) { return (arg & D3DTA_SELECTMASK) == D3DTA_CONSTANT; })) {
        stages.back().constant_hex = std::format("0x{:08X}", static_cast<uint32_t>(stage.constant));
      }
      if (stage.color_op == D3DTOP_BUMPENVMAPLUMINANCE || stage.alpha_op == D3DTOP_BUMPENVMAPLUMINANCE) {
        stages.back().bump_luminance_scale = stage.bump_luminance_scale;
        stages.back().bump_luminance_offset = stage.bump_luminance_offset;
      }
    }
    // D3DRS_TEXTUREFACTOR is a D3DCOLOR (ARGB, 8 bits per channel).
    draw_summary.fixed_function = devkit_draw_summary::FixedFunctionSummary{
        .stages = std::move(stages),
        .texture_factor_hex = std::format("0x{:08X}", static_cast<uint32_t>(fixed_function.texture_factor)),
        .texture_factor = {
            static_cast<float>((fixed_function.texture_factor >> 16u) & 0xFFu) / 255.f,
            static_cast<float>((fixed_function.texture_factor >> 8u) & 0xFFu) / 255.f,
            static_cast<float>(fixed_function.texture_factor & 0xFFu) / 255.f,
            static_cast<float>((fixed_function.texture_factor >> 24u) & 0xFFu) / 255.f,
        },
        .specular_enable = fixed_function.specular_enable,
        .device_pixel_shader_bound = fixed_function.device_pixel_shader_bound,
    };
  }

  if (draw_details.d3d9_state.has_value()) {
    const auto& state = draw_details.d3d9_state.value();
    const auto filter_name = [](DWORD filter) -> std::string {
      switch (filter) {
        case D3DTEXF_NONE:            return "none";
        case D3DTEXF_POINT:           return "point";
        case D3DTEXF_LINEAR:          return "linear";
        case D3DTEXF_ANISOTROPIC:     return "anisotropic";
        case D3DTEXF_PYRAMIDALQUAD:   return "pyramidal_quad";
        case D3DTEXF_GAUSSIANQUAD:    return "gaussian_quad";
        case D3DTEXF_CONVOLUTIONMONO: return "convolution_mono";
        default:                      return std::format("unknown_{}", filter);
      }
    };
    devkit_draw_summary::D3D9StateSummary state_summary = {
        .fvf_hex = (state.fvf == 0u ? std::nullopt : std::optional(std::format("0x{:X}", static_cast<uint32_t>(state.fvf)))),
    };
    for (const auto& element : state.vertex_elements) {
      std::string type;
      switch (element.Type) {
        case D3DDECLTYPE_FLOAT1:    type = "float1"; break;
        case D3DDECLTYPE_FLOAT2:    type = "float2"; break;
        case D3DDECLTYPE_FLOAT3:    type = "float3"; break;
        case D3DDECLTYPE_FLOAT4:    type = "float4"; break;
        case D3DDECLTYPE_D3DCOLOR:  type = "d3dcolor"; break;
        case D3DDECLTYPE_UBYTE4:    type = "ubyte4"; break;
        case D3DDECLTYPE_SHORT2:    type = "short2"; break;
        case D3DDECLTYPE_SHORT4:    type = "short4"; break;
        case D3DDECLTYPE_UBYTE4N:   type = "ubyte4n"; break;
        case D3DDECLTYPE_SHORT2N:   type = "short2n"; break;
        case D3DDECLTYPE_SHORT4N:   type = "short4n"; break;
        case D3DDECLTYPE_USHORT2N:  type = "ushort2n"; break;
        case D3DDECLTYPE_USHORT4N:  type = "ushort4n"; break;
        case D3DDECLTYPE_UDEC3:     type = "udec3"; break;
        case D3DDECLTYPE_DEC3N:     type = "dec3n"; break;
        case D3DDECLTYPE_FLOAT16_2: type = "float16_2"; break;
        case D3DDECLTYPE_FLOAT16_4: type = "float16_4"; break;
        case D3DDECLTYPE_UNUSED:    type = "unused"; break;
        default:                    type = std::format("unknown_{}", element.Type); break;
      }
      std::string usage;
      switch (element.Usage) {
        case D3DDECLUSAGE_POSITION:     usage = "position"; break;
        case D3DDECLUSAGE_BLENDWEIGHT:  usage = "blend_weight"; break;
        case D3DDECLUSAGE_BLENDINDICES: usage = "blend_indices"; break;
        case D3DDECLUSAGE_NORMAL:       usage = "normal"; break;
        case D3DDECLUSAGE_PSIZE:        usage = "psize"; break;
        case D3DDECLUSAGE_TEXCOORD:     usage = "texcoord"; break;
        case D3DDECLUSAGE_TANGENT:      usage = "tangent"; break;
        case D3DDECLUSAGE_BINORMAL:     usage = "binormal"; break;
        case D3DDECLUSAGE_TESSFACTOR:   usage = "tess_factor"; break;
        case D3DDECLUSAGE_POSITIONT:    usage = "positiont"; break;
        case D3DDECLUSAGE_COLOR:        usage = "color"; break;
        case D3DDECLUSAGE_FOG:          usage = "fog"; break;
        case D3DDECLUSAGE_DEPTH:        usage = "depth"; break;
        case D3DDECLUSAGE_SAMPLE:       usage = "sample"; break;
        default:                        usage = std::format("unknown_{}", element.Usage); break;
      }
      state_summary.vertex_elements.push_back(devkit_draw_summary::D3D9VertexElementSummary{
          .stream = element.Stream,
          .offset = element.Offset,
          .type = std::move(type),
          .method = element.Method,
          .usage = std::move(usage),
          .usage_index = element.UsageIndex,
      });
    }
    if (state.alpha_test.has_value()) {
      const auto [alpha_function, alpha_reference] = state.alpha_test.value();
      // D3DCMPFUNC 1-8: never, less, equal, less_equal, greater, not_equal, greater_equal, always.
      constexpr std::array<const char*, 8> COMPARISON_NAMES = {
          "never", "less", "equal", "less_equal", "greater", "not_equal", "greater_equal", "always"};
      state_summary.alpha_test = devkit_draw_summary::D3D9AlphaTestSummary{
          .function = (alpha_function >= D3DCMP_NEVER && alpha_function <= D3DCMP_ALWAYS
                           ? std::string(COMPARISON_NAMES[alpha_function - D3DCMP_NEVER])
                           : std::format("unknown_{}", alpha_function)),
          .reference = static_cast<uint32_t>(alpha_reference),
      };
    }
    for (const auto& index : state.texture_coordinate_indexes) {
      // The low word is the texture coordinate set; the high word a D3DTSS_TCI_* generation mode.
      state_summary.texture_coordinate_indexes.push_back(devkit_draw_summary::D3D9TextureCoordinateIndexSummary{
          .stage = index.stage,
          .coordinate_set = static_cast<uint32_t>(index.value & 0xFFFFu),
          .generation_hex = ((index.value & 0xFFFF0000u) == 0u
                                 ? std::nullopt
                                 : std::optional(std::format("0x{:X}", static_cast<uint32_t>(index.value & 0xFFFF0000u)))),
      });
    }
    for (const auto& transform : state.texture_transforms) {
      // D3DTTFF_COUNT1..4 in the low byte; D3DTTFF_PROJECTED divides by the last coordinate.
      devkit_draw_summary::D3D9TextureTransformSummary transform_summary = {
          .stage = transform.stage,
          .flags_hex = std::format("0x{:X}", static_cast<uint32_t>(transform.flags)),
          .count = static_cast<uint32_t>(transform.flags & 0xFFu),
          .projected = (transform.flags & D3DTTFF_PROJECTED) != 0u,
      };
      if (transform.matrix.has_value()) {
        transform_summary.matrix = std::bit_cast<std::array<float, 16>>(transform.matrix.value());
      }
      state_summary.texture_transforms.push_back(std::move(transform_summary));
    }
    for (const auto& bump_environment : state.bump_environments) {
      std::string address_u;
      switch (bump_environment.address_u) {
        case D3DTADDRESS_WRAP:       address_u = "wrap"; break;
        case D3DTADDRESS_MIRROR:     address_u = "mirror"; break;
        case D3DTADDRESS_CLAMP:      address_u = "clamp"; break;
        case D3DTADDRESS_BORDER:     address_u = "border"; break;
        case D3DTADDRESS_MIRRORONCE: address_u = "mirror_once"; break;
        default:                     address_u = std::format("unknown_{}", bump_environment.address_u); break;
      }
      state_summary.bump_environments.push_back(devkit_draw_summary::D3D9BumpEnvironmentSummary{
          .stage = bump_environment.stage,
          .matrix = bump_environment.matrix,
          .address_u = std::move(address_u),
      });
    }
    for (const auto& filter : state.sampler_filters) {
      state_summary.sampler_filters.push_back(devkit_draw_summary::D3D9SamplerFilterSummary{
          .sampler = filter.sampler,
          .mag_filter = filter_name(filter.mag_filter),
          .min_filter = filter_name(filter.min_filter),
          .srgb_texture = filter.srgb_texture,
      });
    }
    state_summary.srgb_write_enable = state.srgb_write_enable;
    // Left out when every value is the default; srgbWriteEnable is reported whenever it was read, including false.
    if (state_summary.fvf_hex.has_value() || !state_summary.vertex_elements.empty() || state_summary.alpha_test.has_value()
        || state_summary.srgb_write_enable.has_value()
        || !state_summary.texture_coordinate_indexes.empty() || !state_summary.texture_transforms.empty()
        || !state_summary.bump_environments.empty() || !state_summary.sampler_filters.empty()) {
      draw_summary.d3d9_state = std::move(state_summary);
    }
  }

  return draw_summary;
}

// Only the measuring tools accept the Display Proxy's device.
[[nodiscard]] auto BuildResolveDeviceIndexCallback(bool accepts_display_proxy) {
  return [accepts_display_proxy](const json& arguments) -> uint32_t {
    std::shared_lock list_lock(device_data_list_mutex);
    const auto device_count = device_data_list.size();
    const auto selected_index = device_count == 0u
                                    ? 0u
                                    : std::min<uint32_t>(
                                          device_data_index.load(std::memory_order_relaxed),
                                          static_cast<uint32_t>(device_count - 1u));
    const auto device_index = devkit_device_selection::ResolveRequestedDeviceIndex(arguments, device_count, selected_index);
    if (!accepts_display_proxy && device_data_list[device_index]->is_display_proxy) {
      throw std::runtime_error(std::format(
          "Device #{} is the Display Proxy's device, which only the read-back tools (devkit_analyze_resource, devkit_watch_region, devkit_dump_resource_with_hash, devkit_diff_resources) accept.",
          device_index));
    }
    return device_index;
  };
}

[[nodiscard]] bool EnqueuePendingResourceAnalysisRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_resource_analysis::PendingRequest>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return false;
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  if (request->at_frame_end) {
    device_data->pending_frame_end_resource_analysis_requests.push_back(request);
  } else {
    device_data->pending_resource_analysis_requests.push_back(request);
  }
  return true;
}

void DeactivateShader(reshade::api::device* device, uint32_t shader_hash) {
  renodx::utils::shader::RemoveRuntimeReplacements(device, {shader_hash});
}

void ActivateShader(reshade::api::device* device, uint32_t shader_hash, std::span<const uint8_t> shader_data) {
  renodx::utils::shader::AddRuntimeReplacement(device, shader_hash, shader_data);
}

// Makes the shader draw from the given source from its next bind and records the choice. Returns why a source this
// shader does not have is refused. The caller holds the device data's mutex.
[[nodiscard]] std::optional<std::string> SetShaderSource(
    reshade::api::device* device,
    ShaderDetails* details,
    ShaderDetails::ShaderSource source) {
  if (source == ShaderDetails::ShaderSource::ADDON_SHADER && details->addon_shader.empty()) {
    return "No add-on replaces this shader, or the Devkit has not seen the add-on's replacements on this device yet.";
  }
  if (source == ShaderDetails::ShaderSource::DISK_SHADER && !details->HasCompiledDiskShader()) {
    return "No live shader file for this shader compiled; load one with devkit_load_live_shaders first.";
  }

  DeactivateShader(device, details->shader_hash);
  switch (source) {
    case ShaderDetails::ShaderSource::ADDON_SHADER:
      ActivateShader(device, details->shader_hash, details->addon_shader);
      break;
    case ShaderDetails::ShaderSource::DISK_SHADER:
      ActivateShader(device, details->shader_hash, details->disk_shader->GetCompilationData());
      break;
    case ShaderDetails::ShaderSource::ORIGINAL_SHADER:
      // No-op: DeactivateShader above already restored the original.
      break;
  }
  details->shader_source = source;
  return std::nullopt;
}

[[nodiscard]] devkit_resource_analysis::ProcessingContext BuildResourceAnalysisProcessingContext() {
  return devkit_resource_analysis::ProcessingContext{
      .format_handle = [](uint64_t value) { return FormatHandle(value); },
      .format_format = [](reshade::api::format format) { return StreamToString(format); },
      .build_resource_view_summary = [](reshade::api::resource_view resource_view, reshade::api::device* device) { return BuildResourceViewSummary(GetResourceViewDetails(resource_view, device)); },
      .set_shader_source = [](reshade::api::device* device, uint32_t shader_hash, std::string_view source_name, bool restoring) {
        auto* data = renodx::utils::data::Get<DeviceData>(device);
        if (data == nullptr || data->is_display_proxy) {
          throw std::runtime_error("Shader A/B needs the game's device, not the Display Proxy's.");
        }
        // Live Reload loads changed files at every present and would switch the shader in the middle of the A/B. A
        // restore is never refused, so the shader cannot stay on one side.
        if (setting_live_reload && !restoring) {
          throw std::runtime_error("Turn the Devkit's Live Reload setting off for a shader A/B.");
        }
        const auto source = ShaderDetails::ParseShaderSourceMcpName(source_name);
        if (!source.has_value()) {
          throw std::runtime_error("The shader source must be 'original', 'addon' or 'file'.");
        }
        std::unique_lock device_lock(data->mutex);
        const auto shader_details = data->shader_details.find(shader_hash);
        if (shader_details == data->shader_details.end()) {
          throw std::runtime_error(std::format("Shader {} has not been seen on this device.", FormatShaderHash(shader_hash)));
        }
        const std::string previous_source = ShaderDetails::SHADER_SOURCE_MCP_NAMES[static_cast<int>(shader_details->second.shader_source)];
        if (const auto error = SetShaderSource(device, &shader_details->second, source.value()); error.has_value()) {
          throw std::runtime_error(error.value());
        }
        return previous_source;
      },
  };
}

void CancelPendingResourceAnalysisRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_resource_analysis::PendingRequest>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return;
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  std::erase(device_data->pending_resource_analysis_requests, request);
  std::erase(device_data->pending_frame_end_resource_analysis_requests, request);
}

[[nodiscard]] bool EnqueuePendingWatchRegionRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_watch_region::Request>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return false;
  }
  auto* device_data = device_data_list[device_index];

  const devkit_watch_region::WatcherLock watcher_lock(&device_data->watch_region_watcher, "EnqueuePendingWatchRegionRequest");
  device_data->watch_region_watcher.pending_requests.push_back(request);
  return true;
}

void CancelPendingWatchRegionRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_watch_region::Request>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return;
  }
  auto* device_data = device_data_list[device_index];
  devkit_watch_region::CancelRequest(&device_data->watch_region_watcher, request);
}

[[nodiscard]] std::optional<std::string> EnqueueGpuTimingRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_gpu_timing::Request>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return std::format("No device #{}.", device_index);
  }
  auto* device_data = device_data_list[device_index];
  return devkit_gpu_timing::Start(&device_data->gpu_timing_timer, device_data->device, request);
}

void CancelGpuTimingRequest(
    uint32_t device_index,
    const std::shared_ptr<devkit_gpu_timing::Request>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return;
  }
  devkit_gpu_timing::Cancel(&device_data_list[device_index]->gpu_timing_timer, request);
}

[[nodiscard]] bool EnqueuePendingLiveShaderRequest(
    uint32_t device_index,
    const std::shared_ptr<PendingLiveShaderRequest>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return false;
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  device_data->pending_live_shader_requests.push_back(request);
  return true;
}

void CancelPendingLiveShaderRequest(
    uint32_t device_index,
    const std::shared_ptr<PendingLiveShaderRequest>& request) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return;
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  std::erase(device_data->pending_live_shader_requests, request);
}

[[nodiscard]] devkit_shader_summary::TrackedShaderSummary BuildTrackedShaderSummaryForDevice(
    uint32_t device_index,
    uint32_t shader_hash) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  auto iterator = device_data->shader_details.find(shader_hash);
  if (iterator == device_data->shader_details.end()) {
    throw std::runtime_error(std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index));
  }

  auto* shader_details = &iterator->second;
  GetResourceBindsForShaderDetails(device_data->device, device_data, shader_details);
  GetEntryPointForShaderDetails(device_data->device, device_data, shader_details);

  return BuildTrackedShaderSummary(shader_hash, *shader_details, true);
}

[[nodiscard]] devkit_shader_inspection::TextSection BuildMcpShaderDisassemblySection(
    uint32_t device_index,
    uint32_t shader_hash) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::format("Device #{} is not available.", device_index),
    };
  }
  auto* device_data = device_data_list[device_index];

  std::vector<uint8_t> shader_data = {};
  {
    std::shared_lock device_lock(device_data->mutex);
    auto iterator = device_data->shader_details.find(shader_hash);
    if (iterator == device_data->shader_details.end()) {
      return devkit_shader_inspection::TextSection{
          .available = false,
          .error = std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index),
      };
    }

    auto& disassembly = iterator->second.disassembly;
    if (std::holds_alternative<std::string>(disassembly)) {
      return devkit_shader_inspection::TextSection{
          .available = true,
          .text = std::get<std::string>(disassembly),
      };
    }
    if (std::holds_alternative<std::exception>(disassembly)) {
      return devkit_shader_inspection::TextSection{
          .available = false,
          .error = std::get<std::exception>(disassembly).what(),
      };
    }

    shader_data = iterator->second.shader_data;
  }

  const auto computed_disassembly = [&]() -> ShaderTextResult {
    try {
      if (shader_data.empty()) {
        shader_data = LoadShaderDataForShaderHash(device_data->device, shader_hash);
      }
      return BuildDisassemblyForShaderData(device_data->device, shader_data);
    } catch (const std::exception& e) {
      return e;
    }
  }();

  std::unique_lock device_lock(device_data->mutex);
  auto iterator = device_data->shader_details.find(shader_hash);
  if (iterator == device_data->shader_details.end()) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index),
    };
  }

  auto* shader_details = &iterator->second;
  if (shader_details->shader_data.empty() && !shader_data.empty()) {
    shader_details->shader_data = shader_data;
  }
  if (std::holds_alternative<std::nullopt_t>(shader_details->disassembly)) {
    shader_details->disassembly = computed_disassembly;
  }
  if (std::holds_alternative<std::string>(shader_details->disassembly)) {
    return devkit_shader_inspection::TextSection{
        .available = true,
        .text = std::get<std::string>(shader_details->disassembly),
    };
  }
  if (std::holds_alternative<std::exception>(shader_details->disassembly)) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::get<std::exception>(shader_details->disassembly).what(),
    };
  }

  return devkit_shader_inspection::TextSection{
      .available = false,
      .error = "Disassembly is unavailable for this shader.",
  };
}

[[nodiscard]] devkit_shader_inspection::TextSection BuildMcpShaderDecompilationSection(
    uint32_t device_index,
    uint32_t shader_hash) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::format("Device #{} is not available.", device_index),
    };
  }
  auto* device_data = device_data_list[device_index];

  std::vector<uint8_t> shader_data = {};
  {
    std::shared_lock device_lock(device_data->mutex);
    auto iterator = device_data->shader_details.find(shader_hash);
    if (iterator == device_data->shader_details.end()) {
      return devkit_shader_inspection::TextSection{
          .available = false,
          .error = std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index),
      };
    }

    auto& decompilation = iterator->second.decompilation;
    if (std::holds_alternative<std::string>(decompilation)) {
      return devkit_shader_inspection::TextSection{
          .available = true,
          .text = std::get<std::string>(decompilation),
      };
    }
    // A cached failure is tried again: its cause (no tools path set, a missing decompiler DLL) may be fixed by now.
    shader_data = iterator->second.shader_data;
  }

  const auto computed_sections = [&]() -> ShaderTextSections {
    try {
      if (shader_data.empty()) {
        shader_data = LoadShaderDataForShaderHash(device_data->device, shader_hash);
      }
      return BuildDecompilationForShaderData(device_data->device, shader_data);
    } catch (const std::exception& e) {
      ShaderTextSections sections = {};
      sections.disassembly = e;
      sections.decompilation = e;
      return sections;
    }
  }();

  std::unique_lock device_lock(device_data->mutex);
  auto iterator = device_data->shader_details.find(shader_hash);
  if (iterator == device_data->shader_details.end()) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index),
    };
  }

  auto* shader_details = &iterator->second;
  if (shader_details->shader_data.empty() && !shader_data.empty()) {
    shader_details->shader_data = shader_data;
  }
  if (!std::holds_alternative<std::string>(shader_details->disassembly)) {
    shader_details->disassembly = computed_sections.disassembly;
  }
  if (!std::holds_alternative<std::string>(shader_details->decompilation)) {
    shader_details->decompilation = computed_sections.decompilation;
  }
  if (std::holds_alternative<std::string>(shader_details->decompilation)) {
    return devkit_shader_inspection::TextSection{
        .available = true,
        .text = std::get<std::string>(shader_details->decompilation),
    };
  }
  if (std::holds_alternative<std::exception>(shader_details->decompilation)) {
    return devkit_shader_inspection::TextSection{
        .available = false,
        .error = std::get<std::exception>(shader_details->decompilation).what(),
    };
  }

  return devkit_shader_inspection::TextSection{
      .available = false,
      .error = "Decompilation is unavailable for this shader.",
  };
}

struct LoadedDiskShaderResult {
  uint32_t shader_hash = 0u;
  std::filesystem::path file_path;
  bool removed = false;
  bool compilation_ok = false;
  std::string compilation_error;
  bool activated = false;
};

// Forward-declared so ProcessPendingLiveShaderRequests can call it while keeping its definition next to the overlay's RenderMenuBar caller.
std::vector<LoadedDiskShaderResult> LoadDiskShaders(reshade::api::device* device, DeviceData* data, bool activate);

[[nodiscard]] ToolResult BuildLoadLiveShadersResult(
    uint32_t device_index,
    const std::vector<LoadedDiskShaderResult>& results,
    bool dry_run = false) {
  json shader_results = json::array();
  size_t activated_count = 0u;
  size_t succeeded_count = 0u;
  size_t failed_count = 0u;
  for (const auto& result : results) {
    if (result.activated) {
      activated_count += 1u;
    }
    if (!result.removed && result.compilation_ok) {
      succeeded_count += 1u;
    }
    if (!result.removed && !result.compilation_ok) {
      failed_count += 1u;
    }
    std::vector<devkit_draw_summary::ShaderCompilerDiagnostic> diagnostics;
    if (!result.compilation_error.empty()) {
      diagnostics = devkit_draw_summary::ParseShaderCompilerDiagnostics(result.compilation_error);
    }
    shader_results.push_back(devkit_draw_summary::LoadedDiskShaderSummary{
        .hash = FormatShaderHash(result.shader_hash),
        .hash_value = result.shader_hash,
        .path = result.file_path.string(),
        .removed = result.removed,
        .compilation_ok = result.compilation_ok,
        .compilation_error = result.compilation_error,
        .diagnostics = std::move(diagnostics),
        .activated = result.activated,
    });
  }

  const auto effective_directory = GetEffectiveLiveDirectory(renodx::utils::shader::compiler::watcher::GetLivePath());
  std::string text;
  if (dry_run) {
    text = (results.empty()
                ? std::format("Dry run: no live shaders were found in '{}'.", effective_directory.string())
                : std::format(
                      "Dry run: compiled {} live shader file(s) from '{}' for device #{} ({} succeeded, {} failed to compile; no live pipelines modified).",
                      results.size(),
                      effective_directory.string(),
                      device_index,
                      succeeded_count,
                      failed_count));
  } else {
    text = (results.empty()
                ? std::format("No live shaders were loaded from '{}'.", effective_directory.string())
                : std::format(
                      "Loaded {} live shader file(s) from '{}' for device #{} ({} activated, {} failed to compile).",
                      results.size(),
                      effective_directory.string(),
                      device_index,
                      activated_count,
                      failed_count));
  }

  return ToolResult{
      .text = std::move(text),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"effectiveDirectory", effective_directory.string()},
          {"dryRun", dry_run},
          {"loadedCount", results.size()},
          {"activatedCount", activated_count},
          {"failedCount", failed_count},
          {"shaders", std::move(shader_results)},
      },
  };
}

[[nodiscard]] ToolResult BuildUnloadLiveShadersResult(uint32_t device_index, size_t reset_count) {
  return ToolResult{
      .text = std::format("Removed live shader replacements from device #{}.", device_index),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"resetSourceCount", reset_count},
      },
  };
}

[[nodiscard]] ToolResult DumpTrackedShaderForMcp(
    uint32_t device_index,
    uint32_t shader_hash,
    const std::optional<std::string>& output_path) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  auto iterator = device_data->shader_details.find(shader_hash);
  if (iterator == device_data->shader_details.end()) {
    const auto error =
        std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* shader_details = &iterator->second;

  std::filesystem::path dump_path = {};
  try {
    EnsureShaderDataForShaderDetails(device_data->device, shader_details);
    if (output_path.has_value() && !output_path->empty()) {
      dump_path = renodx::utils::path::FromUtf8(*output_path).lexically_normal();
      if (dump_path.has_parent_path()) {
        std::filesystem::create_directories(dump_path.parent_path());
      }
      renodx::utils::path::WriteBinaryFile(dump_path, shader_details->shader_data);
    } else {
      dump_path = renodx::utils::shader::dump::GetShaderDumpPath(
          shader_hash,
          shader_details->shader_data,
          shader_details->shader_type,
          "",
          device_data->device->get_api());
      renodx::utils::shader::dump::DumpShader(
          shader_hash,
          shader_details->shader_data,
          shader_details->shader_type,
          "",
          device_data->device->get_api());
    }
  } catch (const std::exception& exception) {
    const auto error = std::string(exception.what());
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  const auto dump_path_utf8 = renodx::utils::path::ToUtf8(dump_path);
  json shader_json = BuildTrackedShaderSummary(shader_hash, *shader_details, true);
  shader_json["dumpPath"] = dump_path_utf8;

  return ToolResult{
      .text = std::format(
          "Dumped shader {} from device #{} to '{}'.",
          FormatShaderHash(shader_hash),
          device_index,
          dump_path_utf8),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"shader", std::move(shader_json)},
          {"outputPath", dump_path_utf8},
      },
  };
}

[[nodiscard]] ToolResult SetLiveShaderPathForMcp(const std::optional<std::string>& live_path) {
  if (live_path.has_value()) {
    renodx::utils::shader::compiler::watcher::SetLivePath(*live_path);
  }

  const auto configured_path = renodx::utils::shader::compiler::watcher::GetLivePath();
  const auto effective_directory = GetEffectiveLiveDirectory(configured_path);
  const auto boot_directory = GetEffectiveBootDirectory(configured_path);
  const auto dump_directory = renodx::utils::path::GetDumpOutputPath();
  EnsureDevkitOutputDirectories(configured_path);
  const auto boot_cache_entry_count = ReloadBootTextureCache(configured_path);
  if (boot_cache_entry_count > 0u) {
    renodx::utils::resource::replace::SetEnabled(true);
  }

  return ToolResult{
      .text = live_path.has_value()
                  ? std::format("Set the live shader directory to '{}'.", effective_directory.string())
                  : std::format("The live shader directory is '{}'.", effective_directory.string()),
      .structured_content = json{
          {"configuredPath", configured_path},
          {"devkitRoot", GetEffectiveDevkitRootDirectory(configured_path).string()},
          {"effectiveDirectory", effective_directory.string()},
          {"textureReplaceMode", "boot_create"},
          {"bootDirectory", boot_directory.string()},
          {"dumpDirectory", dump_directory.string()},
          {"bootCacheEntryCount", boot_cache_entry_count},
      },
  };
}

// Live shader changes run on the present thread, which owns the device's pipelines; the MCP thread waits for them.
[[nodiscard]] ToolResult RunLiveShaderRequestForMcp(
    uint32_t device_index,
    const std::shared_ptr<PendingLiveShaderRequest>& request,
    std::string_view request_name) {
  const auto make_error = [](const std::string& error) {
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  };
  if (!EnqueuePendingLiveShaderRequest(device_index, request)) {
    return make_error(std::format("Device #{} is not available.", device_index));
  }

  enum class WaitOutcome : std::uint8_t {
    READY = 0,
    STOPPING = 1,
    TIMED_OUT = 2,
  };
  const auto wait_for_request = [&](std::unique_lock<std::mutex>* request_lock,
                                    std::chrono::steady_clock::duration timeout,
                                    auto&& predicate) -> WaitOutcome {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
      if (devkit_mcp_session.stop_requested.load()) {
        return WaitOutcome::STOPPING;
      }
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline) {
        return WaitOutcome::TIMED_OUT;
      }
      const auto slice = std::min<std::chrono::steady_clock::duration>(
          std::chrono::milliseconds(100),
          deadline - now);
      request->cv.wait_for(*request_lock, slice, predicate);
    }
    return WaitOutcome::READY;
  };

  {
    std::unique_lock request_lock(request->mutex);
    if (const auto outcome = wait_for_request(&request_lock, std::chrono::seconds(15), [&request]() { return request->completed || request->started; });
        outcome != WaitOutcome::READY) {
      request->canceled = true;
      request_lock.unlock();
      CancelPendingLiveShaderRequest(device_index, request);
      if (outcome == WaitOutcome::STOPPING) {
        return make_error(std::format("The Devkit is shutting down; the {} request was canceled.", request_name));
      }
      return make_error(std::format("Timed out waiting for the next present to process the {} request.", request_name));
    }

    if (const auto outcome = wait_for_request(&request_lock, std::chrono::seconds(60), [&request]() { return request->completed; });
        outcome != WaitOutcome::READY) {
      request->canceled = true;
      request_lock.unlock();
      CancelPendingLiveShaderRequest(device_index, request);
      if (outcome == WaitOutcome::STOPPING) {
        return make_error(std::format("The Devkit is shutting down; the {} request was canceled.", request_name));
      }
      return make_error(std::format("Timed out waiting for the {} request to complete.", request_name));
    }
  }

  if (!request->result.has_value()) {
    return make_error(std::format("The {} request completed without a result.", request_name));
  }
  return request->result.value();
}

[[nodiscard]] ToolResult LoadLiveShadersForMcp(uint32_t device_index, bool dry_run) {
  auto request = std::make_shared<PendingLiveShaderRequest>();
  request->operation = PendingLiveShaderRequest::Operation::LOAD;
  request->dry_run = dry_run;
  return RunLiveShaderRequestForMcp(device_index, request, dry_run ? "live shader dry run" : "live shader load");
}

[[nodiscard]] ToolResult UnloadLiveShadersForMcp(uint32_t device_index) {
  auto request = std::make_shared<PendingLiveShaderRequest>();
  request->operation = PendingLiveShaderRequest::Operation::UNLOAD;
  return RunLiveShaderRequestForMcp(device_index, request, "live shader unload");
}

[[nodiscard]] ToolResult SetShaderSourceForMcp(uint32_t device_index, uint32_t shader_hash, std::string_view source_name) {
  auto request = std::make_shared<PendingLiveShaderRequest>();
  request->operation = PendingLiveShaderRequest::Operation::SET_SOURCE;
  request->shader_hash = shader_hash;
  const auto source = ShaderDetails::ParseShaderSourceMcpName(source_name);
  if (!source.has_value()) {
    throw std::runtime_error("source must be 'original', 'addon' or 'file'.");
  }
  request->source = source.value();
  return RunLiveShaderRequestForMcp(device_index, request, "shader source");
}

[[nodiscard]] ToolResult SetDrawBypassForMcp(uint32_t device_index, uint32_t shader_hash, bool bypass_draw) {
  auto request = std::make_shared<PendingLiveShaderRequest>();
  request->operation = PendingLiveShaderRequest::Operation::SET_BYPASS;
  request->shader_hash = shader_hash;
  request->bypass_draw = bypass_draw;
  return RunLiveShaderRequestForMcp(device_index, request, "draw bypass");
}

[[nodiscard]] ToolResult AutoDumpForMcp(std::string_view action) {
  if (action != "status" && action != "enable" && action != "disable") {
    return ToolResult{
        .text = "action must be 'status', 'enable' or 'disable'.",
        .structured_content = json{{"error", "action must be 'status', 'enable' or 'disable'."}},
        .is_error = true,
    };
  }
  if (action != "status") {
    setting_auto_dump.store(action == "enable");
    auto_dump_save_requested.store(true);
  }
  const bool enabled = setting_auto_dump.load();
  // At most this many shaders are listed per group, newest first; the counts are complete.
  constexpr std::size_t MAX_LISTED = 64u;
  json unported = json::array();
  json dumped = json::array();
  std::size_t unported_count = 0u;
  std::shared_lock records_lock(dumped_shader_records_mutex);
  for (const auto& record : std::views::reverse(dumped_shader_records)) {
    const json entry = {
        {"shaderHash", FormatShaderHash(record.shader_hash)},
        {"file", record.file_name},
        {"replaced", record.replaced},
    };
    if (!record.replaced) {
      ++unported_count;
      if (unported.size() < MAX_LISTED) {
        unported.push_back(entry);
      }
    }
    if (dumped.size() < MAX_LISTED) {
      dumped.push_back(entry);
    }
  }
  const auto pending_count = renodx::utils::shader::dump::GetPendingDumpCount();
  return ToolResult{
      .text = std::format(
          "Auto Dump {}. {} shaders dumped this session, {} of them unported (no game mod replacement and no live file); {} "
          "waiting to be dumped. Folder: '{}'.",
          (enabled ? "on" : "off"),
          dumped_shader_records.size(),
          unported_count,
          pending_count,
          renodx::utils::path::ToUtf8(renodx::utils::path::GetDumpOutputPath())),
      .structured_content = json{
          {"enabled", enabled},
          {"dumpDirectory", renodx::utils::path::ToUtf8(renodx::utils::path::GetDumpOutputPath())},
          {"pendingCount", pending_count},
          {"dumpedCount", dumped_shader_records.size()},
          {"unportedCount", unported_count},
          {"unported", std::move(unported)},
          {"dumped", std::move(dumped)},
      },
  };
}

[[nodiscard]] ToolResult ShaderCoverageForMcp(uint32_t device_index, std::string_view action) {
  const auto make_error = [](const std::string& error) {
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  };
  if (action != "start" && action != "status" && action != "stop") {
    return make_error("action must be 'start', 'status' or 'stop'.");
  }
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    return make_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];
  if (device_data->is_display_proxy) {
    return make_error("Coverage needs the game's device, not the Display Proxy's.");
  }
  auto& coverage = device_data->shader_coverage;

  if (action == "start") {
    std::unordered_map<uint32_t, std::string> watched;
    {
      std::shared_lock device_lock(device_data->mutex);
      for (const auto& [shader_hash, details] : device_data->shader_details) {
        const bool addon = !details.addon_shader.empty();
        const bool file = details.HasCompiledDiskShader();
        if (!addon && !file) continue;
        watched.emplace(shader_hash, (addon && file ? "addon+file" : (addon ? "addon" : "file")));
      }
    }
    if (watched.empty()) {
      return make_error(std::format("No replaced shader is known on device #{} (no game mod replacement and no live file).", device_index));
    }
    const auto watched_count = watched.size();
    {
      // Checked and set under the lock, so two clients starting at once cannot reset each other's recording.
      std::unique_lock coverage_lock(coverage.mutex);
      if (device_data->shader_coverage_active.load(std::memory_order_relaxed)) {
        return make_error("A coverage recording is already running on this device: call with action 'stop' first.");
      }
      coverage.frame = 0u;
      coverage.started = std::chrono::steady_clock::now();
      coverage.watched = std::move(watched);
      coverage.entries.clear();
      device_data->shader_coverage_active.store(true, std::memory_order_relaxed);
    }
    return ToolResult{
        .text = std::format(
            "Recording which of the {} replaced shaders on device #{} draw. Play through what should be covered (menus, "
            "videos, fades, gameplay), then call with action 'stop'.",
            watched_count,
            device_index),
        .structured_content = json{{"deviceIndex", device_index}, {"recording", true}, {"watchedShaders", watched_count}},
    };
  }

  if (action == "stop") {
    std::unique_lock coverage_lock(coverage.mutex);
    if (device_data->shader_coverage_active.exchange(false, std::memory_order_relaxed)) {
      coverage.stopped = std::chrono::steady_clock::now();
    }
  }
  // At most this many shaders are listed per group; the counts are complete.
  constexpr std::size_t MAX_LISTED = 64u;
  std::shared_lock coverage_lock(coverage.mutex);
  if (coverage.watched.empty()) {
    return make_error("No coverage recording was started on this device.");
  }
  const bool recording = device_data->shader_coverage_active.load(std::memory_order_relaxed);
  const auto seconds =
      std::chrono::duration<double>((recording ? std::chrono::steady_clock::now() : coverage.stopped) - coverage.started).count();
  std::vector<uint32_t> hashes;
  hashes.reserve(coverage.watched.size());
  for (const auto& [shader_hash, source] : coverage.watched) {
    hashes.push_back(shader_hash);
  }
  std::ranges::sort(hashes);
  json never_drawn = json::array();
  json drawn = json::array();
  std::size_t never_drawn_count = 0u;
  for (const auto shader_hash : hashes) {
    const auto entry = coverage.entries.find(shader_hash);
    const auto& source = coverage.watched.at(shader_hash);
    if (entry == coverage.entries.end()) {
      ++never_drawn_count;
      if (never_drawn.size() < MAX_LISTED) {
        never_drawn.push_back(json{{"shaderHash", FormatShaderHash(shader_hash)}, {"source", source}});
      }
      continue;
    }
    if (drawn.size() < MAX_LISTED) {
      drawn.push_back(json{
          {"shaderHash", FormatShaderHash(shader_hash)},
          {"source", source},
          {"draws", entry->second.draws},
          {"framesSeen", entry->second.frames_seen},
          {"firstFrame", entry->second.first_frame},
          {"lastFrame", entry->second.last_frame},
      });
    }
  }
  return ToolResult{
      .text = std::format(
          "{} {} replaced shaders over {} frames ({:.0f} s): {} drew, {} never drew{}.",
          (recording ? "Recording:" : "Recorded:"),
          hashes.size(),
          coverage.frame,
          seconds,
          hashes.size() - never_drawn_count,
          never_drawn_count,
          (never_drawn_count == 0u ? "" : " (listed first: these replacements were not exercised)")),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"recording", recording},
          {"frames", coverage.frame},
          {"seconds", seconds},
          {"watchedShaders", hashes.size()},
          {"neverDrawnCount", never_drawn_count},
          {"neverDrawn", std::move(never_drawn)},
          {"drawn", std::move(drawn)},
      },
  };
}

[[nodiscard]] ToolResult WriteShaderStubForMcp(
    uint32_t device_index,
    uint32_t shader_hash,
    const std::optional<std::string>& output_directory) {
  const auto make_error = [](const std::string& error) {
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  };

  auto device_api = reshade::api::device_api::d3d11;
  auto shader_type = static_cast<reshade::api::pipeline_stage>(0);
  std::optional<renodx::utils::shader::compiler::directx::DxilProgramVersion> program_version;
  {
    // The list lock keeps device_data->device valid through the bytecode load below.
    std::shared_lock list_lock(device_data_list_mutex);
    if (device_index >= device_data_list.size()) {
      return make_error(std::format("Device #{} is not available.", device_index));
    }
    auto* device_data = device_data_list[device_index];
    device_api = device_data->device->get_api();
    std::vector<uint8_t> shader_data;
    {
      std::shared_lock device_lock(device_data->mutex);
      const auto iterator = device_data->shader_details.find(shader_hash);
      if (iterator == device_data->shader_details.end()) {
        return make_error(std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(shader_hash), device_index));
      }
      shader_type = iterator->second.shader_type;
      program_version = iterator->second.program_version;
      shader_data = iterator->second.shader_data;
    }
    // OnBindPipeline decodes the shader model only while a snapshot is captured; read it from the bytecode otherwise.
    if (!program_version.has_value() && renodx::utils::device::IsDirectX(device_api)) {
      try {
        if (shader_data.empty()) {
          shader_data = LoadShaderDataForShaderHash(device_data->device, shader_hash);
        }
        program_version = renodx::utils::shader::compiler::directx::DecodeShaderVersion(shader_data);
      } catch (const std::exception& exception) {
        return make_error(std::format(
            "The shader model of {} could not be read from its bytecode: {}",
            FormatShaderHash(shader_hash),
            exception.what()));
      }
    }
  }

  auto map_glsl_stage = [](reshade::api::pipeline_stage stage) -> std::string {
    switch (stage) {
      case reshade::api::pipeline_stage::vertex_shader:   return "vert";
      case reshade::api::pipeline_stage::pixel_shader:    return "frag";
      case reshade::api::pipeline_stage::compute_shader:  return "comp";
      case reshade::api::pipeline_stage::hull_shader:     return "tesc";
      case reshade::api::pipeline_stage::domain_shader:   return "tese";
      case reshade::api::pipeline_stage::geometry_shader: return "geom";
      default:                                            return "";
    }
  };

  std::string shader_target;
  std::string stub_filename;
  bool is_shader_model_5_1 = false;
  bool is_dxil = false;

  if (renodx::utils::device::IsDirectX(device_api)) {
    if (!program_version.has_value()) {
      return make_error(std::format("The shader model of {} could not be determined.", FormatShaderHash(shader_hash)));
    }
    if (program_version->GetMajor() < 4u) {
      return make_error(std::format(
          "Shader {} is shader model {}.{}; stubs are only supported for DXBC (SM 4/5) and DXIL (SM 6+) on DirectX, "
          "plus Vulkan and OpenGL. devkit_get_shader still shows its disassembly.",
          FormatShaderHash(shader_hash),
          program_version->GetMajor(),
          program_version->GetMinor()));
    }
    const std::string_view kind_abbr = program_version->GetKindAbbr();
    if (kind_abbr == "??") {
      return make_error(std::format(
          "Shader {} has an unsupported DirectX shader kind ({}).",
          FormatShaderHash(shader_hash),
          program_version->GetKind()));
    }
    shader_target = std::format(
        "{}_{}_{}",
        kind_abbr,
        program_version->GetMajor(),
        program_version->GetMinor());
    stub_filename = std::format("0x{:08X}.{}.hlsl", shader_hash, shader_target);
    is_shader_model_5_1 = (program_version->GetMajor() == 5u && program_version->GetMinor() == 1u);
    is_dxil = (program_version->GetMajor() >= 6u);
  } else if (device_api == reshade::api::device_api::vulkan) {
    shader_target = map_glsl_stage(shader_type);
    if (shader_target.empty()) {
      if (const auto disassembly = BuildMcpShaderDisassemblySection(device_index, shader_hash); disassembly.available) {
        if (disassembly.text.find("OpExecutionModel Vertex") != std::string::npos) {
          shader_target = "vert";
        } else if (disassembly.text.find("OpExecutionModel Fragment") != std::string::npos) {
          shader_target = "frag";
        } else if (disassembly.text.find("OpExecutionModel GLCompute") != std::string::npos) {
          shader_target = "comp";
        } else if (disassembly.text.find("OpExecutionModel TessellationControl") != std::string::npos) {
          shader_target = "tesc";
        } else if (disassembly.text.find("OpExecutionModel TessellationEvaluation") != std::string::npos) {
          shader_target = "tese";
        } else if (disassembly.text.find("OpExecutionModel Geometry") != std::string::npos) {
          shader_target = "geom";
        }
      }
    }
    if (shader_target.empty()) {
      return make_error(std::format(
          "Shader {} has an unknown Vulkan stage; draw with it once or inspect via devkit_get_shader.",
          FormatShaderHash(shader_hash)));
    }
    stub_filename = std::format("0x{:08X}.{}.vk.glsl", shader_hash, shader_target);
  } else if (device_api == reshade::api::device_api::opengl) {
    shader_target = map_glsl_stage(shader_type);
    if (shader_target.empty()) {
      stub_filename = std::format("0x{:08X}.glsl", shader_hash);
      shader_target = "glsl";
    } else {
      stub_filename = std::format("0x{:08X}.{}.glsl", shader_hash, shader_target);
    }
  } else {
    return make_error(std::format(
        "Device #{} API ({}) does not support shader stub generation.",
        device_index,
        StreamToString(device_api)));
  }

  const auto directory = (output_directory.has_value()
                              ? renodx::utils::path::FromUtf8(output_directory.value())
                              : renodx::utils::path::GetDumpOutputPath());
  const auto directory_utf8 = renodx::utils::path::ToUtf8(directory);
  if (!directory.is_absolute()) {
    return make_error(std::format("outputDirectory must be an absolute path: '{}'.", directory_utf8));
  }
  // The watcher scans the live folder recursively: a live path set to an ancestor of the dump folder would compile and
  // activate a default stub at once. An explicit outputDirectory inside the live folder is the caller's choice.
  if (!output_directory.has_value()) {
    const auto live_directory = GetEffectiveLiveDirectory(renodx::utils::shader::compiler::watcher::GetLivePath());
    const auto relative_to_live = directory.lexically_normal().lexically_relative(live_directory.lexically_normal());
    if (!relative_to_live.empty() && *relative_to_live.begin() != "..") {
      return make_error(std::format(
          "The dump folder '{}' is inside the live shader folder '{}', where a stub would be compiled and activated; "
          "pass outputDirectory.",
          directory_utf8,
          renodx::utils::path::ToUtf8(live_directory)));
    }
  }
  std::error_code directory_error;
  std::filesystem::create_directories(directory, directory_error);
  if (!std::filesystem::is_directory(directory)) {
    return make_error(std::format("Cannot create or use the folder '{}'.", directory_utf8));
  }

  // Any file named for this hash counts (mods name theirs <name>_0x<HASH>.<target>.hlsl): the loader would see two.
  const auto hash_marker = std::format("0X{:08X}.", shader_hash);
  for (const auto& entry : std::filesystem::directory_iterator(directory, directory_error)) {
    const auto entry_file_name = renodx::utils::path::ToUtf8(entry.path().filename());
    auto upper_file_name = entry_file_name;
    std::ranges::transform(upper_file_name, upper_file_name.begin(), [](unsigned char character) {
      return static_cast<char>(std::toupper(character));
    });
    if (upper_file_name.find(hash_marker) != std::string::npos) {
      return make_error(std::format(
          "'{}' already holds a file for {} ('{}'); nothing was overwritten.",
          directory_utf8,
          FormatShaderHash(shader_hash),
          entry_file_name));
    }
  }

  const auto file_path = directory / stub_filename;
  const auto file_path_utf8 = renodx::utils::path::ToUtf8(file_path);

  const auto decompilation = BuildMcpShaderDecompilationSection(device_index, shader_hash);
  if (!decompilation.available) {
    return make_error(std::format(
        "Shader {} could not be decompiled: {}",
        FormatShaderHash(shader_hash),
        decompilation.error.value_or("no decompilation")));
  }

  std::string stub_text = decompilation.text;
  if (device_api == reshade::api::device_api::opengl) {
    while (!stub_text.empty() && stub_text.back() == '\0') {
      stub_text.pop_back();
    }
  } else if (is_dxil) {
    stub_text = std::format(
        "// Decompiled from SM {}.{} DXIL via RenoDX DXC decompiler.\n"
        "// Verify entry point, signatures, and resource bindings before live compilation.\n\n{}",
        program_version->GetMajor(),
        program_version->GetMinor(),
        stub_text);
  }

  {
    // Binary, so line endings stay as the decompiler wrote them.
    std::ofstream stub_file(file_path, std::ios::binary);
    stub_file.write(stub_text.data(), static_cast<std::streamsize>(stub_text.size()));
    stub_file.close();
    if (!stub_file) {
      return make_error(std::format("Failed to write '{}'.", file_path_utf8));
    }
  }

  std::string note;
  if (is_shader_model_5_1) {
    note = " SM 5.1: check its register spaces and resource arrays against the disassembly before loading it.";
  } else if (is_dxil) {
    note = " SM 6+ DXIL: check entry point, signatures, and resource bindings before loading it.";
  }
  return ToolResult{
      .text = std::format(
          "Wrote the decompiled {} shader {} to '{}' ({} bytes). Edit it, put it in the live shader folder, then "
          "devkit_load_live_shaders and devkit_set_shader_source 'file' (or an A/B with abSourceB 'file').{}",
          shader_target,
          FormatShaderHash(shader_hash),
          file_path_utf8,
          stub_text.size(),
          note),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"shaderHash", FormatShaderHash(shader_hash)},
          {"api", StreamToString(device_api)},
          {"shaderTarget", shader_target},
          {"path", file_path_utf8},
          {"bytes", stub_text.size()},
      },
  };
}

[[nodiscard]] ToolResult SetResourceCloneForMcp(uint32_t device_index, std::uint64_t resource_handle, bool enabled) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  auto* device_data = device_data_list[device_index];

  const auto resource = reshade::api::resource{resource_handle};
  auto* info = TryGetTrackedResourceInfo(resource);
  if (info == nullptr) {
    const auto error = std::format("Resource {} is not tracked.", FormatHandle(resource_handle));
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  if (info->device != device_data->device) {
    const auto error = std::format("Resource {} belongs to a different device.", FormatHandle(resource_handle));
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto before = devkit_resource_clone::TrackedResourceSummary(*info);
  if (const auto* blocked_reason = GetResourceCloneToggleBlockedReason(device_data->device, info, enabled, &devkit_resource_clone_target); blocked_reason != nullptr) {
    return ToolResult{
        .text = blocked_reason,
        .structured_content = json{
            {"deviceIndex", device_index},
            {"requestedEnabled", enabled},
            {"before", before},
        },
        .is_error = true,
    };
  }

  const auto changed = SetResourceCloneHotSwapState(device_data->device, resource, enabled, &devkit_resource_clone_target);
  auto* updated_info = TryGetTrackedResourceInfo(resource);
  if (updated_info == nullptr) {
    const auto error = std::format("Resource {} is no longer tracked.", FormatHandle(resource_handle));
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto after = devkit_resource_clone::TrackedResourceSummary(*updated_info);
  const auto text = std::format(
      "Clone hotswap for resource {} is {} on device #{}.",
      FormatHandle(resource_handle),
      enabled ? "enabled" : "disabled",
      device_index);

  return ToolResult{
      .text = text,
      .structured_content = json{
          {"deviceIndex", device_index},
          {"requestedEnabled", enabled},
          {"changed", changed},
          {"before", before},
          {"after", after},
      },
  };
}

[[nodiscard]] ToolResult UpgradeRulesForMcp(
    std::uint32_t device_index,
    std::string_view action,
    const std::optional<std::uint64_t>& resource_handle,
    const std::optional<std::int64_t>& rule_slot,
    std::int32_t creation_index,
    bool allow_multiple) {
  const auto make_error = [](const std::string& error) {
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  };

  std::string action_text;
  if (action == "add") {
    if (!resource_handle.has_value()) return make_error("add needs resourceHandle.");
    std::shared_lock list_lock(device_data_list_mutex);
    if (device_index >= device_data_list.size()) return make_error(std::format("Device #{} is not available.", device_index));
    auto* device = device_data_list[device_index]->device;
    if (device_data_list[device_index]->is_display_proxy) return make_error("The Display Proxy device has no game resources.");

    // Copied under the tracking map's lock: the entry can change or go once the lock is released.
    renodx::utils::resource::ResourceInfo info;
    const bool tracked = renodx::utils::resource::GetResourceInfo(
        reshade::api::resource{resource_handle.value()},
        [&info](const renodx::utils::resource::ResourceInfo& tracked_info) {
          info = tracked_info;
        });
    if (!tracked) return make_error(std::format("Resource {} is not tracked.", FormatHandle(resource_handle.value())));
    if (info.device != device) return make_error(std::format("Resource {} belongs to a different device.", FormatHandle(resource_handle.value())));
    if (info.destroyed) return make_error("The resource was destroyed.");
    if (info.is_clone) return make_error("The resource is a clone; add the rule for the game's own resource.");
    if (info.is_swap_chain) return make_error("Swap chain buffers are upgraded by a mod's swap chain settings, not by rules.");
    if (info.upgraded) return make_error("The resource is already upgraded.");
    if (info.desc.type != reshade::api::resource_type::texture_2d
        && info.desc.type != reshade::api::resource_type::texture_3d
        && info.desc.type != reshade::api::resource_type::surface) {
      return make_error("Only 2D/3D textures and surfaces can be upgraded.");
    }
    if (renodx::utils::bitwise::HasAnyFlag(
            info.desc.flags,
            reshade::api::resource_flags::shared | reshade::api::resource_flags::shared_nt_handle)) {
      return make_error("Shared resources are not upgraded: another device or process reads them in their original format.");
    }
    if (renodx::utils::bitwise::HasFlag(info.desc.usage, reshade::api::resource_usage::depth_stencil)) {
      return make_error("Depth-stencil resources are not upgraded.");
    }

    // The tracked usage includes the copy_source the Devkit adds to Vulkan images; the upgrade's create_resource runs
    // after the Devkit's (registration order in DllMain), so it compares against the same usage.
    const auto rule_text = std::format(
        "old_format={} new_format={} width={} height={} depth={} usage=0x{:X} state=0x{:X} index={}",
        StreamToString(info.desc.texture.format),
        StreamToString(GetUpgradeRuleNewFormat(info.desc.texture.format)),
        info.desc.texture.width,
        info.desc.texture.height,
        info.desc.texture.depth_or_layers,
        static_cast<std::uint32_t>(info.desc.usage),
        static_cast<std::uint32_t>(info.initial_state),
        creation_index);
    std::string parse_error;
    const auto rule = ParseUpgradeRule(rule_text, 0u, &parse_error);
    if (!rule.has_value()) return make_error(std::format("This resource cannot become a rule: {}", parse_error));

    // Dry run on the live resources: what the rule would match if they were created again.
    constexpr std::size_t MAX_LISTED_MATCHES = 16u;
    std::size_t match_count = 0u;
    json matches = json::array();
    renodx::utils::resource::ForEachResourceInfo([&](const renodx::utils::resource::ResourceInfo& candidate) {
      if (candidate.device != device || candidate.destroyed || candidate.is_clone) return;
      if (candidate.is_swap_chain || candidate.upgraded) return;
      if (!rule->CheckResourceDesc(candidate.desc, {}, candidate.initial_state)) return;
      ++match_count;
      if (matches.size() < MAX_LISTED_MATCHES) {
        matches.push_back(FormatHandle(candidate.resource.handle));
      }
    });
    if (match_count > 1u && creation_index == -1 && !allow_multiple) {
      return ToolResult{
          .text = std::format(
              "Not added: the rule matches {} live resources, not only this one. The Devkit does not know their creation "
              "order: pass allowMultiple true to upgrade all of them, or try index values (counted from 0 among matching "
              "creations since the last swap chain creation or resize) and check which resource comes out RGBA16F.",
              match_count),
          .structured_content = json{
              {"error", "rule matches more than one resource"},
              {"rule", rule_text},
              {"matchCount", match_count},
              {"matches", std::move(matches)},
          },
          .is_error = true,
      };
    }

    const std::unique_lock lock(upgrade_rules_ini.mutex);
    if (std::ranges::find(upgrade_rules_ini.rules, rule_text) != upgrade_rules_ini.rules.end()) return make_error("The same rule is already saved.");
    if (upgrade_rules_ini.rules.size() >= MAX_UPGRADE_RULES) {
      return make_error(std::format("At most {} rules; remove one first.", MAX_UPGRADE_RULES));
    }
    upgrade_rules_ini.rules.push_back(rule_text);
    upgrade_rules_save_requested.store(true);
    action_text = std::format(
        "Rule {} saved: {} (matches {} live resource{} now). ",
        upgrade_rules_ini.rules.size() - 1u,
        rule_text,
        match_count,
        (match_count == 1u ? "" : "s"));
  } else if (action == "remove") {
    if (!rule_slot.has_value()) return make_error("remove needs rule.");
    const std::unique_lock lock(upgrade_rules_ini.mutex);
    if (rule_slot.value() < 0 || std::cmp_greater_equal(rule_slot.value(), upgrade_rules_ini.rules.size())) {
      return make_error(std::format("There is no saved rule {}.", rule_slot.value()));
    }
    upgrade_rules_ini.rules.erase(upgrade_rules_ini.rules.begin() + rule_slot.value());
    if (upgrade_rules_ini.rules.empty()) {
      upgrade_rules_ini.enabled = false;
    }
    upgrade_rules_save_requested.store(true);
    action_text = std::format("Rule {} removed; later rules moved up one. ", rule_slot.value());
  } else if (action == "clear") {
    const std::unique_lock lock(upgrade_rules_ini.mutex);
    upgrade_rules_ini.rules.clear();
    upgrade_rules_ini.enabled = false;
    upgrade_rules_save_requested.store(true);
    action_text = "All rules removed. ";
  } else if (action == "enable" || action == "disable") {
    const std::unique_lock lock(upgrade_rules_ini.mutex);
    if (action == "enable" && upgrade_rules_ini.rules.empty()) return make_error("There are no saved rules to enable.");
    upgrade_rules_ini.enabled = (action == "enable");
    upgrade_rules_save_requested.store(true);
    // Re-enabled after the guard tripped: the failed launch's marker would trip it again at the next launch.
    if (action == "enable" && upgrade_rules_launch_state == UpgradeRulesLaunchState::CRASH_GUARD) {
      std::error_code marker_error;
      std::filesystem::remove(GetUpgradeRulesLaunchMarkerPath(), marker_error);
    }
    action_text = std::format("Rules {}. ", (action == "enable" ? "enabled" : "disabled"));
  } else if (action != "status") {
    return make_error("action must be 'status', 'add', 'remove', 'clear', 'enable' or 'disable'.");
  }

  const auto launch_state = upgrade_rules_launch_state.load();
  const char* launch_state_name = "off";
  switch (launch_state) {
    case UpgradeRulesLaunchState::APPLIED:
      launch_state_name = "applied";
      break;
    case UpgradeRulesLaunchState::MOD_OWNS_UPGRADES:
      launch_state_name = "mod_owns_upgrades";
      break;
    case UpgradeRulesLaunchState::CRASH_GUARD:
      launch_state_name = "crash_guard";
      break;
    case UpgradeRulesLaunchState::OFF:
      break;
  }

  // Only rules this launch applies. upgradeCount counts matching creations since the last swap chain creation or resize
  // (upgrade::OnInitSwapchain resets it): the rule upgraded when it exceeds index (above 0 for index -1).
  json applied_rules = json::array();
  if (launch_state == UpgradeRulesLaunchState::APPLIED) {
    for (std::size_t slot = 0u; slot < launch_upgrade_rule_texts.size(); ++slot) {
      applied_rules.push_back({
          {"rule", slot},
          {"text", launch_upgrade_rule_texts[slot]},
          {"upgradeCount", launch_upgrade_counts[slot].load()},
      });
    }
  }

  json saved_rules = json::array();
  bool enabled_next_launch = false;
  {
    const std::shared_lock lock(upgrade_rules_ini.mutex);
    for (std::size_t slot = 0u; slot < upgrade_rules_ini.rules.size(); ++slot) {
      saved_rules.push_back({{"rule", slot}, {"text", upgrade_rules_ini.rules[slot]}});
    }
    enabled_next_launch = upgrade_rules_ini.enabled;
  }

  return ToolResult{
      .text = std::format(
          "{}This launch: {} ({} rule(s) applied). Next launch: {} saved rule(s), {}. Changes apply only after a restart.",
          action_text,
          launch_state_name,
          applied_rules.size(),
          saved_rules.size(),
          (enabled_next_launch ? "enabled" : "disabled")),
      .structured_content = json{
          {"launchState", launch_state_name},
          {"appliedRules", std::move(applied_rules)},
          {"enabledNextLaunch", enabled_next_launch},
          {"savedRules", std::move(saved_rules)},
      },
  };
}

[[nodiscard]] ToolResult SetTextureReplaceEnabledForMcp(bool enabled) {
  renodx::utils::resource::replace::SetEnabled(enabled);
  return ToolResult{
      .text = enabled
                  ? "Enabled devkit boot/create texture replacement interception."
                  : "Disabled devkit boot/create texture replacement interception.",
      .structured_content = json{
          {"enabled", renodx::utils::resource::replace::IsEnabled()},
          {"providerConfigured", renodx::utils::resource::replace::HasProvider()},
          {"textureReplaceMode", "boot_create"},
          {"liveDirectory", GetEffectiveLiveDirectory(renodx::utils::shader::compiler::watcher::GetLivePath()).string()},
          {"bootDirectory", GetEffectiveBootDirectory(renodx::utils::shader::compiler::watcher::GetLivePath()).string()},
          {"bootCacheEntryCount", GetBootTextureCacheEntryCount()},
      },
  };
}

[[nodiscard]] ToolResult ReloadBootTextureCacheForMcp() {
  const auto configured_path = renodx::utils::shader::compiler::watcher::GetLivePath();
  const auto boot_directory = GetEffectiveBootDirectory(configured_path);
  EnsureDevkitOutputDirectories(configured_path);
  const auto boot_cache_entry_count = ReloadBootTextureCache(configured_path);
  if (boot_cache_entry_count > 0u) {
    renodx::utils::resource::replace::SetEnabled(true);
  }

  return ToolResult{
      .text = std::format(
          "Reloaded {} boot/create texture replacement(s) from '{}'.",
          boot_cache_entry_count,
          boot_directory.string()),
      .structured_content = json{
          {"enabled", renodx::utils::resource::replace::IsEnabled()},
          {"providerConfigured", renodx::utils::resource::replace::HasProvider()},
          {"textureReplaceMode", "boot_create"},
          {"liveDirectory", GetEffectiveLiveDirectory(configured_path).string()},
          {"bootDirectory", boot_directory.string()},
          {"bootCacheEntryCount", boot_cache_entry_count},
      },
  };
}

[[nodiscard]] ToolResult ReplaceTrackedResourceWithFileForMcp(
    uint32_t device_index,
    const std::optional<std::uint64_t>& resource_view_handle,
    const std::optional<std::uint64_t>& resource_handle,
    const std::filesystem::path& path) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  renodx::utils::resource::ResourceInfo* info = nullptr;
  std::optional<std::uint64_t> resolved_resource_view_handle = std::nullopt;
  if (resource_view_handle.has_value()) {
    reshade::api::resource original_resource = {0u};
    bool destroyed = false;
    reshade::api::device* view_device = nullptr;
    const auto found_view_info = renodx::utils::resource::GetResourceViewInfo(reshade::api::resource_view{resource_view_handle.value()}, [&](const renodx::utils::resource::ResourceViewInfo& view_info) {
      original_resource = view_info.original_resource;
      destroyed = view_info.destroyed;
      view_device = view_info.device;
    });
    if (!found_view_info || destroyed) {
      const auto error = std::format("resourceViewHandle {} is not currently tracked.", FormatHandle(resource_view_handle.value()));
      return ToolResult{
          .text = error,
          .structured_content = json{{"error", error}},
          .is_error = true,
      };
    }
    if (view_device != device) {
      const auto* const error = "resourceViewHandle does not belong to the selected device.";
      return ToolResult{
          .text = error,
          .structured_content = json{{"error", error}},
          .is_error = true,
      };
    }
    info = TryGetTrackedResourceInfo(original_resource);
    resolved_resource_view_handle = resource_view_handle;
  } else if (resource_handle.has_value()) {
    info = TryGetTrackedResourceInfo(reshade::api::resource{resource_handle.value()});
  }

  if (info == nullptr) {
    const auto* const error = "The selected resource is not currently tracked.";
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  if (info->device != device) {
    const auto* const error = "The selected resource belongs to a different device.";
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  const auto make_error = [](const std::string& error) {
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  };

  auto extension_lower = path.extension().string();
  std::ranges::transform(extension_lower, extension_lower.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  const bool is_exr = (extension_lower == ".exr");

  const bool already_cloned = info->clone_enabled && info->clone.handle != 0u;
  renodx::utils::resource::ResourceUpgradeInfo* clone_target = info->clone_target;
  if (!already_cloned) {
    if (clone_target == nullptr) {
      if (is_exr && !renodx::utils::resource::replace::IsSupportedPngFormat(info->desc.texture.format)) {
        clone_target = &devkit_exr_file_clone_target;
      } else {
        clone_target = &devkit_texture_file_clone_target;
      }
    }
    const auto* blocked_reason = GetResourceCloneToggleBlockedReason(device, info, true, clone_target);
    if (blocked_reason != nullptr) {
      return make_error(blocked_reason);
    }
  } else {
    if (info->destroyed) {
      return make_error("Resource was destroyed.");
    }
    if (info->desc.type != reshade::api::resource_type::texture_2d
        && info->desc.type != reshade::api::resource_type::surface) {
      return make_error("Only 2D textures are supported for file replacement.");
    }
    if (info->desc.texture.samples != 1u
        || info->desc.texture.depth_or_layers != 1u
        || std::max<std::uint32_t>(info->desc.texture.levels, 1u) != 1u) {
      return make_error("Only single-sample, single-layer, single-mip textures are supported for file replacement.");
    }
  }

  std::uint32_t image_width = 0u;
  std::uint32_t image_height = 0u;
  std::vector<std::uint8_t> rgba8_pixels = {};
  std::vector<std::uint16_t> rgba16f_pixels = {};
  if (is_exr) {
    try {
      renodx::utils::exr::ReadRgba16f(path, &image_width, &image_height, &rgba16f_pixels);
    } catch (const std::exception& exception) {
      return make_error(std::format("Failed to read EXR '{}': {}", path.string(), exception.what()));
    }
  } else {
    if (!renodx::utils::png::ReadRgba8(path, image_width, image_height, rgba8_pixels)) {
      return make_error(std::format("Failed to read PNG '{}'.", path.string()));
    }
  }

  if (image_width != info->desc.texture.width || image_height != info->desc.texture.height) {
    return make_error(std::format(
        "{} dimensions {}x{} do not match resource dimensions {}x{}.",
        (is_exr ? "EXR" : "PNG"),
        image_width,
        image_height,
        info->desc.texture.width,
        info->desc.texture.height));
  }

  const auto before = devkit_resource_clone::TrackedResourceSummary(*info);
  if (!already_cloned) {
    (void)SetResourceCloneHotSwapState(device, info->resource, true, clone_target);
  }
  const auto clone = renodx::utils::resource::upgrade::GetResourceClone(info->resource);
  auto* updated_info = TryGetTrackedResourceInfo(info->resource);
  if (clone.handle == 0u || updated_info == nullptr || updated_info->clone.handle == 0u) {
    return make_error("Failed to create a clone resource for file replacement.");
  }

  const auto clone_desc = (updated_info->clone_desc.texture.format != reshade::api::format::unknown)
                              ? updated_info->clone_desc
                              : device->get_resource_desc(clone);
  const auto clone_format = reshade::api::format_to_default_typed(clone_desc.texture.format);

  if (is_exr) {
    if (clone_format == reshade::api::format::r16g16b16a16_float) {
      const reshade::api::subresource_data data = {
          .data = rgba16f_pixels.data(),
          .row_pitch = image_width * 4u * static_cast<uint32_t>(sizeof(std::uint16_t)),
          .slice_pitch = image_width * image_height * 4u * static_cast<uint32_t>(sizeof(std::uint16_t)),
      };
      device->update_texture_region(data, clone, 0u, nullptr);
    } else if (clone_format == reshade::api::format::r32g32b32a32_float) {
      std::vector<float> rgba32f_pixels(rgba16f_pixels.size());
      for (std::size_t i = 0u; i < rgba16f_pixels.size(); ++i) {
        rgba32f_pixels[i] = renodx::utils::float16::Decode(rgba16f_pixels[i]);
      }
      const reshade::api::subresource_data data = {
          .data = rgba32f_pixels.data(),
          .row_pitch = image_width * 4u * static_cast<uint32_t>(sizeof(float)),
          .slice_pitch = image_width * image_height * 4u * static_cast<uint32_t>(sizeof(float)),
      };
      device->update_texture_region(data, clone, 0u, nullptr);
    } else if (renodx::utils::resource::replace::IsSupportedPngFormat(clone_format)) {
      const bool is_bgra = renodx::utils::resource::replace::IsBgraFamily(clone_format);
      const bool is_srgb =
          clone_format == reshade::api::format::r8g8b8a8_unorm_srgb
          || clone_format == reshade::api::format::r8g8b8x8_unorm_srgb
          || clone_format == reshade::api::format::b8g8r8a8_unorm_srgb
          || clone_format == reshade::api::format::b8g8r8x8_unorm_srgb;
      const bool opaque_alpha =
          clone_format == reshade::api::format::r8g8b8x8_unorm
          || clone_format == reshade::api::format::r8g8b8x8_unorm_srgb
          || clone_format == reshade::api::format::b8g8r8x8_unorm
          || clone_format == reshade::api::format::b8g8r8x8_unorm_srgb;
      const auto pixel_count = static_cast<std::size_t>(image_width) * static_cast<std::size_t>(image_height);
      rgba8_pixels.resize(pixel_count * 4u);
      const auto encode_channel = [is_srgb](float linear_value, bool apply_srgb) -> std::uint8_t {
        if (!std::isfinite(linear_value)) return 0u;
        float clamped = std::clamp(linear_value, 0.0f, 1.0f);
        if (apply_srgb && is_srgb) {
          clamped = devkit_resource_analysis::internal::LinearToSrgb(clamped);
        }
        return static_cast<std::uint8_t>(std::lround(clamped * 255.0f));
      };
      for (std::size_t i = 0u; i < pixel_count; ++i) {
        const std::size_t offset = i * 4u;
        const auto r = encode_channel(renodx::utils::float16::Decode(rgba16f_pixels[offset + 0u]), true);
        const auto g = encode_channel(renodx::utils::float16::Decode(rgba16f_pixels[offset + 1u]), true);
        const auto b = encode_channel(renodx::utils::float16::Decode(rgba16f_pixels[offset + 2u]), true);
        const auto a = opaque_alpha ? std::uint8_t{255u} : encode_channel(renodx::utils::float16::Decode(rgba16f_pixels[offset + 3u]), false);
        rgba8_pixels[offset + 0u] = is_bgra ? b : r;
        rgba8_pixels[offset + 1u] = g;
        rgba8_pixels[offset + 2u] = is_bgra ? r : b;
        rgba8_pixels[offset + 3u] = a;
      }
      const reshade::api::subresource_data data = {
          .data = rgba8_pixels.data(),
          .row_pitch = image_width * 4u,
          .slice_pitch = image_width * image_height * 4u,
      };
      device->update_texture_region(data, clone, 0u, nullptr);
    } else {
      return make_error(std::format(
          "Clone format {} is not supported for EXR upload (expected r16g16b16a16_float, r32g32b32a32_float, or RGBA8/BGRA8).",
          StreamToString(clone_format)));
    }
  } else {
    if (!renodx::utils::resource::replace::IsSupportedPngFormat(clone_format)) {
      return make_error(std::format(
          "Clone format {} is not supported for PNG upload (expected RGBA8/BGRA8).",
          StreamToString(clone_format)));
    }
    if (renodx::utils::resource::replace::IsBgraFamily(clone_format)) {
      for (std::size_t i = 0u; i + 3u < rgba8_pixels.size(); i += 4u) {
        std::swap(rgba8_pixels[i + 0u], rgba8_pixels[i + 2u]);
      }
    }
    const reshade::api::subresource_data data = {
        .data = rgba8_pixels.data(),
        .row_pitch = image_width * 4u,
        .slice_pitch = image_width * image_height * 4u,
    };
    device->update_texture_region(data, clone, 0u, nullptr);
  }

  const auto after = devkit_resource_clone::TrackedResourceSummary(*updated_info);
  return ToolResult{
      .text = std::format(
          "Uploaded '{}' into clone {} for resource {} on device #{}.",
          path.string(),
          FormatHandle(clone.handle),
          FormatHandle(info->resource.handle),
          device_index),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"path", path.string()},
          {"resourceHandle", FormatHandle(info->resource.handle)},
          {"resourceViewHandle", resolved_resource_view_handle.has_value() ? json(FormatHandle(resolved_resource_view_handle.value())) : json(nullptr)},
          {"cloneHandle", FormatHandle(clone.handle)},
          {"before", before},
          {"after", after},
      },
  };
}

[[nodiscard]] ToolResult SetTextureReplaceRulesForMcp(
    uint32_t device_index,
    const std::vector<renodx::utils::resource::replace::ResourceReplaceRule>& rules) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  if (!renodx::utils::resource::replace::SetRules(device, std::span<const renodx::utils::resource::replace::ResourceReplaceRule>(rules))) {
    const auto error = std::format("Failed to update texture replace rules for device #{}.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }
  renodx::utils::resource::replace::ResetStats(device);
  return ToolResult{
      .text = std::format("Set {} texture replace rule(s) for device #{}.", rules.size(), device_index),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"ruleCount", rules.size()},
      },
  };
}

[[nodiscard]] ToolResult GetTextureReplaceStateForMcp(uint32_t device_index) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  const auto stats = renodx::utils::resource::replace::GetStats(device);
  const auto rules = renodx::utils::resource::replace::GetRules(device);
  const auto observations = renodx::utils::resource::replace::GetObservations(device);
  json rules_json = json::array();
  for (const auto& rule : rules) {
    rules_json.push_back(devkit_texture_replace::RuleToJson(rule));
  }

  return ToolResult{
      .text = std::format(
          "Boot/create texture replace is {} on device #{} ({} rule(s), {} observation(s), {} replacement(s) applied, {} cached boot image(s)).",
          renodx::utils::resource::replace::IsEnabled() ? "enabled" : "disabled",
          device_index,
          rules.size(),
          observations.size(),
          stats.replacements_applied,
          GetBootTextureCacheEntryCount()),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"enabled", renodx::utils::resource::replace::IsEnabled()},
          {"providerConfigured", renodx::utils::resource::replace::HasProvider()},
          {"textureReplaceMode", "boot_create"},
          {"liveDirectory", GetEffectiveLiveDirectory(renodx::utils::shader::compiler::watcher::GetLivePath()).string()},
          {"bootDirectory", GetEffectiveBootDirectory(renodx::utils::shader::compiler::watcher::GetLivePath()).string()},
          {"bootCacheEntryCount", GetBootTextureCacheEntryCount()},
          {"observationCount", observations.size()},
          {"rules", std::move(rules_json)},
          {"stats",
           {
               {"createHits", stats.create_hits},
               {"updateHits", stats.update_hits},
               {"copyTextureHits", stats.copy_texture_hits},
               {"copyBufferHits", stats.copy_buffer_hits},
               {"mapHits", stats.map_hits},
               {"replacementsApplied", stats.replacements_applied},
           }},
      },
  };
}

[[nodiscard]] ToolResult ListTextureReplaceObservationsForMcp(
    uint32_t device_index,
    std::uint32_t limit,
    std::uint32_t offset) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  const auto observations = renodx::utils::resource::replace::GetObservations(device);
  const auto safe_offset = std::min<std::size_t>(offset, observations.size());
  const auto safe_limit = std::max<std::size_t>(1u, limit);
  const auto end_index = std::min<std::size_t>(safe_offset + safe_limit, observations.size());
  const auto boot_directory = GetEffectiveBootDirectory(renodx::utils::shader::compiler::watcher::GetLivePath());

  json entries = json::array();
  for (std::size_t i = safe_offset; i < end_index; ++i) {
    const auto& item = observations[i];
    const bool can_use_boot_png = CanUsePngTextureReplacement(item.format, item.depth_or_layers);
    const auto boot_file_name = can_use_boot_png
                                    ? BuildTextureReplacementFileName(
                                          StreamToString(item.format),
                                          item.width,
                                          item.height,
                                          item.crc32)
                                    : std::string();
    const auto boot_path = can_use_boot_png
                               ? BuildTextureReplacementPath(
                                     boot_directory,
                                     StreamToString(item.format),
                                     item.width,
                                     item.height,
                                     item.crc32)
                               : std::filesystem::path();
    entries.push_back(json{
        {"index", i},
        {"uploadPath", std::string(renodx::utils::resource::replace::UploadPathName(item.upload_path))},
        {"subresource", item.subresource},
        {"crc32", std::format("0x{:08X}", item.crc32)},
        {"crc32Value", item.crc32},
        {"sourceHeap", item.has_source_heap ? json(std::string(renodx::utils::resource::replace::MemoryHeapName(item.source_heap))) : json()},
        {"sourceHeapValue", item.has_source_heap ? json(static_cast<std::uint32_t>(item.source_heap)) : json()},
        {"format", StreamToString(item.format)},
        {"formatValue", static_cast<std::uint32_t>(item.format)},
        {"width", item.width},
        {"height", item.height},
        {"depthOrLayers", item.depth_or_layers},
        {"rowPitch", item.row_pitch},
        {"slicePitch", item.slice_pitch},
        {"sourceSize", item.source_size},
        {"hitCount", item.hit_count},
        {"replacementCount", item.replacement_count},
        {"lastSourceHandle", FormatHandle(item.last_source_handle)},
        {"lastDestinationHandle", FormatHandle(item.last_destination_handle)},
        {"bootCompatible", can_use_boot_png},
        {"bootFileName", can_use_boot_png ? json(boot_file_name) : json()},
        {"bootPath", can_use_boot_png ? json(boot_path.string()) : json()},
        {"hasSample", item.has_sample},
    });
  }

  return ToolResult{
      .text = std::format(
          "Listed {} texture observation(s) for device #{} (offset {}, total {}).",
          entries.size(),
          device_index,
          safe_offset,
          observations.size()),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"total", observations.size()},
          {"offset", safe_offset},
          {"limit", safe_limit},
          {"items", std::move(entries)},
      },
  };
}

[[nodiscard]] ToolResult ClearTextureReplaceObservationsForMcp(uint32_t device_index) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  renodx::utils::resource::replace::ClearObservations(device);
  renodx::utils::resource::replace::ResetStats(device);
  return ToolResult{
      .text = std::format("Cleared texture replace observations for device #{}.", device_index),
      .structured_content = json{
          {"deviceIndex", device_index},
      },
  };
}

[[nodiscard]] ToolResult DumpTextureReplaceObservationForMcp(
    uint32_t device_index,
    std::uint32_t observation_index,
    const std::filesystem::path& output_path) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    const auto error = std::format("Device #{} is not available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  auto* device_data = device_data_list[device_index];
  auto* device = device_data->device;
  if (device == nullptr) {
    const auto error = std::format("Device #{} is no longer available.", device_index);
    return ToolResult{
        .text = error,
        .structured_content = json{{"error", error}},
        .is_error = true,
    };
  }

  std::string dump_error = {};
  auto target_path = output_path;
  std::error_code directory_error = {};
  if (!target_path.has_filename() || std::filesystem::is_directory(target_path, directory_error)) {
    const auto observations = renodx::utils::resource::replace::GetObservations(device);
    if (observation_index >= observations.size()) {
      const auto error = std::format("Observation index {} is out of range.", observation_index);
      return ToolResult{
          .text = error,
          .structured_content = json{{"error", error}},
          .is_error = true,
      };
    }
    const auto& observation = observations[observation_index];
    if (!CanUsePngTextureReplacement(observation.format, observation.depth_or_layers)) {
      const auto* const error = "This observation is not compatible with boot PNG texture replacement.";
      return ToolResult{
          .text = error,
          .structured_content = json{{"error", error}},
          .is_error = true,
      };
    }

    target_path = BuildTextureReplacementPath(
        target_path,
        StreamToString(observation.format),
        observation.width,
        observation.height,
        observation.crc32);
  }

  if (!renodx::utils::resource::replace::DumpObservationToFile(
          device,
          static_cast<std::size_t>(observation_index),
          target_path,
          &dump_error)) {
    return ToolResult{
        .text = dump_error.empty() ? "Failed to dump texture observation." : dump_error,
        .structured_content = json{{"error", dump_error.empty() ? "Failed to dump texture observation." : dump_error}},
        .is_error = true,
    };
  }

  return ToolResult{
      .text = std::format(
          "Dumped texture observation #{} from device #{} to '{}'.",
          observation_index,
          device_index,
          target_path.string()),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"observationIndex", observation_index},
          {"requestedOutputPath", output_path.string()},
          {"outputPath", target_path.string()},
      },
  };
}

void ProcessPendingLiveShaderRequests(
    const std::deque<std::shared_ptr<PendingLiveShaderRequest>>& requests,
    uint32_t device_index,
    DeviceData* device_data,
    reshade::api::command_queue* queue) {
  for (const auto& request : requests) {
    {
      std::scoped_lock request_lock(request->mutex);
      if (request->completed || request->canceled) {
        request->completed = true;
        request->cv.notify_all();
        continue;
      }
      request->started = true;
    }
    request->cv.notify_all();

    ToolResult result = {
        .text = "Unknown live shader request.",
        .structured_content = json{
            {"error", "Unknown live shader request."},
        },
        .is_error = true,
    };

    try {
      switch (request->operation) {
        case PendingLiveShaderRequest::Operation::LOAD: {
          std::vector<LoadedDiskShaderResult> load_results = {};
          if (request->dry_run) {
            renodx::utils::shader::compiler::watcher::SetDeviceApi(device_data->device->get_api());
            renodx::utils::shader::compiler::watcher::CompileSync();
            const auto custom_shaders = renodx::utils::shader::compiler::watcher::GetCompiledShaders();
            load_results.reserve(custom_shaders.size());
            for (const auto& [shader_hash, custom_shader] : custom_shaders) {
              auto entry = LoadedDiskShaderResult{
                  .shader_hash = shader_hash,
                  .file_path = custom_shader.file_path,
                  .removed = custom_shader.removed,
                  .compilation_ok = custom_shader.IsCompilationOK(),
                  .activated = false,
              };
              if (!custom_shader.removed && !custom_shader.IsCompilationOK()) {
                entry.compilation_error = custom_shader.GetCompilationException().what();
              }
              load_results.push_back(std::move(entry));
            }
          } else {
            setting_live_reload = false;
            {
              std::unique_lock device_lock(device_data->mutex);
              load_results = LoadDiskShaders(device_data->device, device_data, true);
            }
          }
          result = BuildLoadLiveShadersResult(device_index, load_results, request->dry_run);
          break;
        }
        case PendingLiveShaderRequest::Operation::UNLOAD: {
          size_t reset_count = 0u;
          {
            std::unique_lock device_lock(device_data->mutex);
            // Only the live files: a game mod's replacements share the same runtime map, so removing every entry
            // would switch the mod's shaders off too. A shader the mod replaces goes back to the mod's version.
            for (auto& [shader_hash, shader_details] : device_data->shader_details) {
              (void)shader_hash;
              if (shader_details.shader_source != ShaderDetails::ShaderSource::DISK_SHADER) continue;
              const auto fallback_source = (shader_details.addon_shader.empty()
                                                ? ShaderDetails::ShaderSource::ORIGINAL_SHADER
                                                : ShaderDetails::ShaderSource::ADDON_SHADER);
              (void)SetShaderSource(device_data->device, &shader_details, fallback_source);
              reset_count += 1u;
            }
          }
          setting_live_reload = false;
          (void)renodx::utils::shader::compiler::watcher::CompileSync();
          result = BuildUnloadLiveShadersResult(device_index, reset_count);
          break;
        }
        case PendingLiveShaderRequest::Operation::SET_SOURCE: {
          {
            std::shared_lock device_lock(device_data->mutex);
            if (!device_data->shader_details.contains(request->shader_hash)) {
              throw std::runtime_error(std::format(
                  "Shader {} has not been seen on device #{}.",
                  FormatShaderHash(request->shader_hash),
                  device_index));
            }
          }
          std::unique_lock device_lock(device_data->mutex);
          const auto shader_details = device_data->shader_details.find(request->shader_hash);
          if (shader_details == device_data->shader_details.end()) {
            throw std::runtime_error(std::format(
                "Shader {} has not been seen on device #{}.",
                FormatShaderHash(request->shader_hash),
                device_index));
          }
          auto& details = shader_details->second;
          const auto previous_source = details.shader_source;
          if (const auto error = SetShaderSource(device_data->device, &details, request->source); error.has_value()) {
            throw std::runtime_error(error.value());
          }
          const auto* previous_name = ShaderDetails::SHADER_SOURCE_MCP_NAMES[static_cast<int>(previous_source)];
          const auto* source_name = ShaderDetails::SHADER_SOURCE_MCP_NAMES[static_cast<int>(details.shader_source)];
          result = ToolResult{
              .text = std::format(
                  "Shader {} on device #{} now draws from '{}' (was '{}') from its next bind.",
                  FormatShaderHash(request->shader_hash),
                  device_index,
                  source_name,
                  previous_name),
              .structured_content = json{
                  {"deviceIndex", device_index},
                  {"shaderHash", FormatShaderHash(request->shader_hash)},
                  {"source", source_name},
                  {"previousSource", previous_name},
                  {"addonReplacesShader", !details.addon_shader.empty()},
                  {"hasLiveFile", details.HasCompiledDiskShader()},
              },
          };
          break;
        }
        case PendingLiveShaderRequest::Operation::SET_BYPASS: {
          std::unique_lock device_lock(device_data->mutex);
          const auto shader_details = device_data->shader_details.find(request->shader_hash);
          if (shader_details == device_data->shader_details.end()) {
            throw std::runtime_error(std::format(
                "Shader {} has not been seen on device #{}.",
                FormatShaderHash(request->shader_hash),
                device_index));
          }
          auto& details = shader_details->second;
          const auto previous_bypass_draw = details.bypass_draw;
          // The overlay's Draw button toggles and counts; change the count only when the value changes so both stay in step.
          if (previous_bypass_draw != request->bypass_draw) {
            details.bypass_draw = request->bypass_draw;
            if (details.bypass_draw) {
              skip_draw_count.fetch_add(1u, std::memory_order_relaxed);
            } else {
              skip_draw_count.fetch_sub(1u, std::memory_order_relaxed);
            }
          }
          json bypassed_shaders = json::array();
          for (const auto& [shader_hash, other_details] : device_data->shader_details) {
            if (other_details.bypass_draw) {
              bypassed_shaders.push_back(FormatShaderHash(shader_hash));
            }
          }
          result = ToolResult{
              .text = std::format(
                  "Draws with shader {} on device #{} are {} (was {}). Bypassed shaders: {}.",
                  FormatShaderHash(request->shader_hash),
                  device_index,
                  details.bypass_draw ? "skipped" : "drawn",
                  previous_bypass_draw ? "skipped" : "drawn",
                  bypassed_shaders.size()),
              .structured_content = json{
                  {"deviceIndex", device_index},
                  {"shaderHash", FormatShaderHash(request->shader_hash)},
                  {"bypassDraw", details.bypass_draw},
                  {"previousBypassDraw", previous_bypass_draw},
                  {"bypassedShaders", bypassed_shaders},
              },
          };
          break;
        }
        default:
          break;
      }
    } catch (const std::exception& exception) {
      result = ToolResult{
          .text = exception.what(),
          .structured_content = json{
              {"error", exception.what()},
          },
          .is_error = true,
      };
    } catch (...) {
      result = ToolResult{
          .text = "Unhandled live shader request failure.",
          .structured_content = json{
              {"error", "Unhandled live shader request failure."},
          },
          .is_error = true,
      };
    }

    {
      std::scoped_lock request_lock(request->mutex);
      request->result = std::move(result);
      request->completed = true;
    }
    request->cv.notify_all();
  }
}

// devkit_measure_tone_curve: the draw's first render target and the input it reads (inputSlot, or the first SRV of the
// same size as that target, preferring a float one), plus the later commands that write either texture again.
devkit_resource_analysis::DrawCurveViews ResolveDrawCurveViewsForMcp(
    uint32_t device_index,
    std::size_t draw_index,
    std::optional<uint32_t> input_slot) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];
  std::shared_lock device_lock(device_data->mutex);
  // A snapshot being recorded has cleared the list: its draws are a partial new frame, and so would be the later writers.
  if (snapshot_device == device_data->device || snapshot_queued_device == device_data->device) {
    throw std::runtime_error("A snapshot is queued or still capturing; measure once it has finished.");
  }
  const auto& draws = device_data->draw_details_list;
  if (draw_index >= draws.size()) {
    throw std::runtime_error(std::format("Draw #{} is not in the snapshot ({} commands); queue a snapshot first.", draw_index, draws.size()));
  }
  const auto& draw = draws[draw_index];
  if (!draw.IsDraw() || draw.render_targets.empty()) {
    throw std::runtime_error(std::format("Draw #{} is not a draw with a render target.", draw_index));
  }
  const auto& [output_slot, output] = *draw.render_targets.begin();
  const auto& output_texture = output.resource_desc.texture;

  const auto rendered_format = [](const ResourceViewDetails& details) {
    return (details.clone_resource.handle != 0u ? details.clone_resource_desc.texture.format : details.resource_desc.texture.format);
  };
  const ResourceViewDetails* input = nullptr;
  uint32_t found_slot = 0u;
  for (const auto& [slot_space, details] : draw.srv_binds) {
    const auto& [slot, space] = slot_space;
    if (input_slot.has_value()) {
      if (slot != input_slot.value()) continue;
    } else {
      // Depth buffers are read at the target's size too, but are not the colour the pass maps.
      const bool same_size_colour = details.resource_desc.type == reshade::api::resource_type::texture_2d
                                    && details.resource_desc.texture.width == output_texture.width
                                    && details.resource_desc.texture.height == output_texture.height
                                    && details.resource.handle != output.resource.handle
                                    && !renodx::utils::bitwise::HasAnyFlag(details.resource_desc.usage, reshade::api::resource_usage::depth_stencil);
      if (!same_size_colour) continue;
      // The first same-size input, replaced by the first float one.
      if (input != nullptr
          && (!devkit_frame_overview::IsFloatFormat(rendered_format(details))
              || devkit_frame_overview::IsFloatFormat(rendered_format(*input)))) continue;
    }
    input = &details;
    found_slot = slot;
    if (input_slot.has_value()) break;
  }
  if (input == nullptr) {
    throw std::runtime_error(
        input_slot.has_value()
            ? std::format("Draw #{} binds no shader resource at slot {}.", draw_index, input_slot.value())
            : std::format("Draw #{} reads no texture of its target's size ({}x{}); pass inputSlot.", draw_index, output_texture.width, output_texture.height));
  }

  devkit_resource_analysis::DrawCurveViews views = {
      .input_view = input->resource_view,
      .output_view = output.resource_view,
      .input_slot = found_slot,
  };
  const auto writes = [](const DrawDetails& later, reshade::api::resource resource) {
    if (later.copy_destination.handle == resource.handle) return true;
    const auto targets_resource = [&](const auto& binds) {
      return std::ranges::any_of(binds, [&](const auto& bind) {
        const auto& [bind_slot, bind_details] = bind;
        return bind_details.resource.handle == resource.handle;
      });
    };
    return targets_resource(later.render_targets) || targets_resource(later.uav_binds);
  };
  for (auto later_index = draw_index + 1u; later_index < draws.size(); ++later_index) {
    if (writes(draws[later_index], input->resource)) {
      views.later_input_writers.push_back(later_index);
    }
    if (writes(draws[later_index], output.resource)) {
      views.later_output_writers.push_back(later_index);
    }
  }
  return views;
}

devkit_frame_overview::Input CollectFrameOverview(uint32_t device_index) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];

  std::shared_lock device_lock(device_data->mutex);
  devkit_frame_overview::Input input = {
      .snapshot_pending = (snapshot_device == device_data->device || snapshot_queued_device == device_data->device
                           || device_data->completed_snapshot_id < device_data->snapshot_id),
      .snapshot_id = device_data->snapshot_id,
  };
  if (device_data->primary_swapchain_desc.has_value()) {
    input.swapchain_back_buffer = device_data->primary_swapchain_desc->back_buffer;
  }
  // Buffers and views without a tracked resource are left out: the overview follows textures from pass to pass.
  const auto is_texture = [](const ResourceViewDetails& details) {
    return details.resource.handle != 0u
           && details.resource_desc.type != reshade::api::resource_type::buffer
           && details.resource_desc.type != reshade::api::resource_type::unknown;
  };
  const auto add_textures = [&](const auto& binds, std::vector<devkit_frame_overview::TextureInfo>* textures) {
    for (const auto& [slot, details] : binds) {
      if (!is_texture(details)) continue;
      textures->push_back(devkit_frame_overview::TextureInfo{
          .resource_handle = details.resource.handle,
          .view_handle = details.resource_view.handle,
          .type = details.resource_desc.type,
          .format = details.resource_desc.texture.format,
          .original_format = details.original_format,
          .width = details.resource_desc.texture.width,
          .height = details.resource_desc.texture.height,
          .depth_or_layers = details.resource_desc.texture.depth_or_layers,
          .is_swapchain = details.is_swapchain,
          .is_upgraded = details.is_res_upgraded,
          .clone_active = details.is_res_cloned,
          .clone_format = (details.clone_resource.handle != 0u
                               ? std::optional<reshade::api::format>(details.clone_resource_desc.texture.format)
                               : std::nullopt),
      });
    }
  };
  // Copy rows only record resource handles; they are described after the locks are released.
  struct CopyRow {
    size_t command_index = 0u;
    reshade::api::resource source = {0u};
    reshade::api::resource destination = {0u};
  };
  std::vector<CopyRow> copy_rows;
  // Only D3D12/Vulkan record a submission order; on the other APIs the list is in issue order already.
  const auto records_submission_order = SupportsSnapshotSubmissionOrder(device_data->device->get_api());
  input.commands.reserve(device_data->draw_details_list.size());
  for (size_t draw_index = 0; draw_index < device_data->draw_details_list.size(); ++draw_index) {
    const auto& draw_details = device_data->draw_details_list[draw_index];
    devkit_frame_overview::Command command = {
        .draw_index = draw_index,
        .cmd_list_handle = draw_details.cmd_list_handle,
        .cmd_list_draw_index = draw_details.cmd_list_draw_index,
        .cmd_list_recording = draw_details.cmd_list_recording,
        .order_unknown = (records_submission_order && draw_details.HasUnknownSubmissionOrder()),
    };
    auto shader_stage = reshade::api::pipeline_stage::pixel_shader;
    if (draw_details.IsDraw()) {
      add_textures(draw_details.render_targets, &command.targets);
      add_textures(draw_details.srv_binds, &command.inputs);
      command.blend_known = draw_details.blend_desc.has_value();
      if (command.blend_known) {
        for (const auto& [rtv_index, details] : draw_details.render_targets) {
          if (rtv_index < 8u && is_texture(details) && draw_details.blend_desc->blend_enable[rtv_index]) {
            command.blend_enabled = true;
          }
        }
      }
    } else if (draw_details.IsDispatch()) {
      command.kind = devkit_frame_overview::CommandKind::DISPATCH;
      shader_stage = reshade::api::pipeline_stage::compute_shader;
      add_textures(draw_details.uav_binds, &command.targets);
      add_textures(draw_details.srv_binds, &command.inputs);
    } else if (draw_details.draw_method == DrawDetails::DrawMethods::COPY
               || draw_details.draw_method == DrawDetails::DrawMethods::RESOLVE) {
      command.kind = (draw_details.draw_method == DrawDetails::DrawMethods::RESOLVE
                          ? devkit_frame_overview::CommandKind::RESOLVE
                          : devkit_frame_overview::CommandKind::COPY);
      copy_rows.push_back(CopyRow{
          .command_index = input.commands.size(),
          .source = draw_details.copy_source,
          .destination = draw_details.copy_destination,
      });
    } else {
      continue;
    }
    // A pipeline bind records the first stage it was found at (a combined D3D12/Vulkan/OpenGL pipeline is recorded
    // as its vertex stage), so the stage of each hash comes from the tracked shader itself. Copies have no shaders.
    for (const auto& pipeline_bind : draw_details.pipeline_binds) {
      for (const uint32_t shader_hash : pipeline_bind.shader_hashes) {
        const bool is_replaced = std::ranges::find(pipeline_bind.replaced_shader_hashes, shader_hash)
                                 != pipeline_bind.replaced_shader_hashes.end();
        if (const auto existing = std::ranges::find_if(
                command.shaders,
                [shader_hash](const devkit_frame_overview::ShaderInfo& shader) {
                  return shader.hash == shader_hash;
                });
            existing != command.shaders.end()) {
          existing->replaced = existing->replaced || is_replaced;
        } else {
          command.shaders.push_back(devkit_frame_overview::ShaderInfo{
              .hash = shader_hash,
              .replaced = is_replaced,
          });
        }
      }
      if (command.shader_hash == 0u) {
        const auto stage_hash = std::ranges::find_if(pipeline_bind.shader_hashes, [&](uint32_t shader_hash) {
          const auto shader_details = device_data->shader_details.find(shader_hash);
          return shader_details != device_data->shader_details.end()
                 && renodx::utils::bitwise::HasAnyFlag(shader_details->second.shader_type, shader_stage);
        });
        if (stage_hash != pipeline_bind.shader_hashes.end()) {
          command.shader_hash = *stage_hash;
          command.shader_replaced = std::ranges::find(pipeline_bind.replaced_shader_hashes, *stage_hash)
                                    != pipeline_bind.replaced_shader_hashes.end();
        }
      }
    }
    input.commands.push_back(std::move(command));
  }
  device_lock.unlock();
  list_lock.unlock();

  // Described from the tracker's current entry for the handle: a texture destroyed since the snapshot is left out,
  // and a handle reused since then describes the new resource.
  const auto describe_resource = [](reshade::api::resource resource, std::vector<devkit_frame_overview::TextureInfo>* textures) {
    if (resource.handle == 0u) return;
    renodx::utils::resource::GetLiveResourceInfo(resource, [&](const renodx::utils::resource::ResourceInfo& resource_info) {
      if (resource_info.desc.type == reshade::api::resource_type::buffer
          || resource_info.desc.type == reshade::api::resource_type::unknown) return;
      textures->push_back(devkit_frame_overview::TextureInfo{
          .resource_handle = resource.handle,
          .type = resource_info.desc.type,
          .format = resource_info.desc.texture.format,
          .original_format = (resource_info.upgraded ? resource_info.fallback_desc.texture.format : resource_info.desc.texture.format),
          .width = resource_info.desc.texture.width,
          .height = resource_info.desc.texture.height,
          .depth_or_layers = resource_info.desc.texture.depth_or_layers,
          .is_swapchain = resource_info.is_swap_chain,
          .is_upgraded = resource_info.upgraded,
          .clone_active = resource_info.clone_enabled,
          .clone_format = (resource_info.clone.handle != 0u
                               ? std::optional<reshade::api::format>(resource_info.clone_desc.texture.format)
                               : std::nullopt),
      });
    });
  };
  for (const auto& copy_row : copy_rows) {
    auto& command = input.commands[copy_row.command_index];
    describe_resource(copy_row.destination, &command.targets);
    describe_resource(copy_row.source, &command.inputs);
  }
  return input;
}

devkit_constant_diff::BaselineStore constant_diff_baseline_store;

[[nodiscard]] devkit_constant_diff::CapturedDrawConstants CaptureDrawConstantsForMcp(
    uint32_t device_index,
    std::optional<size_t> draw_index,
    std::optional<uint32_t> shader_hash) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];

  std::shared_lock device_lock(device_data->mutex);
  if (device_data->draw_details_list.empty()) {
    throw std::runtime_error(std::format(
        "Device #{} has no captured draws in the current snapshot. Queue a snapshot with devkit_queue_snapshot first.",
        device_index));
  }

  size_t resolved_draw_index = 0u;
  if (draw_index.has_value()) {
    if (*draw_index >= device_data->draw_details_list.size()) {
      throw std::runtime_error(std::format("drawIndex {} is out of range.", *draw_index));
    }
    resolved_draw_index = *draw_index;
  } else if (shader_hash.has_value()) {
    bool found = false;
    for (size_t idx = 0u; idx < device_data->draw_details_list.size(); ++idx) {
      const auto& candidate = device_data->draw_details_list[idx];
      for (const auto& pipeline_bind : candidate.pipeline_binds) {
        if (std::ranges::find(pipeline_bind.shader_hashes, *shader_hash) != pipeline_bind.shader_hashes.end()) {
          resolved_draw_index = idx;
          found = true;
          break;
        }
      }
      if (found) break;
    }
    if (!found) {
      throw std::runtime_error(std::format(
          "No draw in device #{}'s current snapshot uses shader {}.",
          device_index,
          FormatShaderHash(*shader_hash)));
    }
  } else {
    throw std::runtime_error("Specify drawIndex or shaderHash to select a draw.");
  }

  const auto& draw_details = device_data->draw_details_list[resolved_draw_index];
  std::set<uint32_t> unique_shaders;
  for (const auto& pipeline_bind : draw_details.pipeline_binds) {
    unique_shaders.insert(pipeline_bind.shader_hashes.begin(), pipeline_bind.shader_hashes.end());
  }

  std::string values_source;
  switch (draw_details.constant_buffer_values_source) {
    case DrawDetails::ConstantBufferValuesSource::UNSUPPORTED_API:
      values_source = "unsupported_api";
      break;
    case DrawDetails::ConstantBufferValuesSource::CPU_MAPPED:
      values_source = "cpu_mapped";
      break;
    case DrawDetails::ConstantBufferValuesSource::GPU_COPY:
      values_source = "gpu_copy";
      break;
    case DrawDetails::ConstantBufferValuesSource::CPU_CACHE:
      values_source = "cpu_cache";
      break;
  }

  const auto collect_variables = [](
                                     const std::shared_ptr<const std::vector<ConstantVariable>>& variables,
                                     const ConstantVariableSource& source) {
    std::vector<devkit_constant_diff::ReflectedVariable> reflected;
    if (variables == nullptr) return reflected;
    for (const auto& variable : *variables) {
      if (variable.register_set != source.register_set
          || variable.slot != source.slot
          || variable.space != source.space) {
        continue;
      }
      const uint32_t size_bytes = (variable.word_count == UINT32_MAX || variable.word_count > (UINT32_MAX / 4u))
                                      ? UINT32_MAX
                                      : (variable.word_count * 4u);
      reflected.push_back(devkit_constant_diff::ReflectedVariable{
          .name = variable.name,
          .offset = variable.first_word * 4u,
          .size = size_bytes,
      });
    }
    return reflected;
  };

  devkit_constant_diff::CapturedDrawConstants captured = {
      .device_index = device_index,
      .draw_index = resolved_draw_index,
      .shader_hashes = std::vector<uint32_t>(unique_shaders.begin(), unique_shaders.end()),
      .values_source = std::move(values_source),
  };

  captured.constant_buffers.reserve(draw_details.constants.size());
  for (const auto& [slot_space, buffer_range] : draw_details.constants) {
    if (buffer_range.buffer.handle == 0u) continue;
    const auto& [slot, space] = slot_space;
    std::vector<uint8_t> bytes;
    if (const auto bytes_it = draw_details.constant_buffer_bytes.find(slot_space);
        bytes_it != draw_details.constant_buffer_bytes.end() && bytes_it->second.has_value()) {
      bytes = bytes_it->second.value();
    }
    captured.constant_buffers.push_back(devkit_constant_diff::CapturedConstantBuffer{
        .slot = slot,
        .space = space,
        .bytes = std::move(bytes),
        .variables = collect_variables(
            draw_details.constant_variables,
            {.register_set = ConstantVariable::RegisterSet::CONSTANT_BUFFER, .slot = slot, .space = space}),
    });
  }

  captured.push_constants.reserve(draw_details.push_constants.size());
  for (const auto& [push_constant_key, pushed] : draw_details.push_constants) {
    const auto& [layout_handle, layout_param, stages, gl_program] = push_constant_key;
    (void)layout_handle;
    (void)gl_program;
    std::vector<devkit_constant_diff::ReflectedVariable> variables;
    if (pushed.named_by.has_value()) {
      const auto& source_variables = (stages == reshade::api::shader_stage::vertex
                                          ? draw_details.vertex_constant_variables
                                          : draw_details.constant_variables);
      variables = collect_variables(source_variables, pushed.named_by.value());
    }
    captured.push_constants.push_back(devkit_constant_diff::CapturedPushConstants{
        .layout_index = layout_param,
        .offset_dwords = pushed.first_written,
        .values = pushed.values,
        .variables = std::move(variables),
    });
  }

  return captured;
}

[[nodiscard]] devkit_snapshot_tools::ToolContext BuildSnapshotToolsContext() {
  return devkit_snapshot_tools::ToolContext{
      .get_device_count = []() {
        std::shared_lock list_lock(device_data_list_mutex);
        return device_data_list.size(); },
      .get_selected_device_index = []() { return device_data_index.load(std::memory_order_relaxed); },
      // The selected device stays a game device: tools without deviceIndex, the overlay and the Device Proxy output window
      // follow it.
      .set_selected_device_index = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index < device_data_list.size() && device_data_list[device_index]->is_display_proxy) {
          throw std::runtime_error(std::format(
              "Device #{} is the Display Proxy's device and cannot be selected; pass deviceIndex to the measuring tools instead.",
              device_index));
        }
        device_data_index.store(device_index, std::memory_order_relaxed); },
      .get_pipe_name = []() { return NarrowAscii(devkit_mcp_session.server.GetPipeName()); },
      .is_connected = []() { return devkit_mcp_session.server.IsConnected(); },
      .has_active_snapshot = []() {
        if (snapshot_device != nullptr) return true;
        // A snapshot that has not completed yet (a Vulkan one until its constant buffer readback) is still being
        // finished, as each device reports.
        std::shared_lock list_lock(device_data_list_mutex);
        return std::ranges::any_of(device_data_list, [](DeviceData* device_data) {
          std::shared_lock device_lock(device_data->mutex);
          return device_data->completed_snapshot_id < device_data->snapshot_id;
        }); },
      .has_queued_snapshot = []() { return snapshot_queued_device != nullptr; },
      .is_snapshot_active = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) return false;
        return snapshot_device == device_data_list[device_index]->device; },
      .is_snapshot_queued = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) return false;
        return snapshot_queued_device == device_data_list[device_index]->device; },
      .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
      .get_snapshot_completion = [](uint32_t device_index) -> std::optional<devkit_snapshot_tools::SnapshotCompletion> {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) return std::nullopt;
        auto* device_data = device_data_list[device_index];
        std::shared_lock device_lock(device_data->mutex);
        return devkit_snapshot_tools::SnapshotCompletion{
            .device_handle = reinterpret_cast<std::uintptr_t>(device_data->device),
            .completed_snapshot_id = device_data->completed_snapshot_id,
            .snapshot_id = device_data->snapshot_id,
            .queued = snapshot_queued_device == device_data->device,
            .active = snapshot_device == device_data->device,
            .finishing = (snapshot_device != device_data->device && device_data->completed_snapshot_id < device_data->snapshot_id),
        }; },
      .build_device_summary = [](uint32_t device_index, bool is_selected) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) {
          throw std::runtime_error(std::format("Device #{} is not available.", device_index));
        }
        return BuildDeviceSummary(device_index, device_data_list[device_index], is_selected); },
      .list_shaders = [](uint32_t device_index, const std::optional<std::string>& stage_filter) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) return std::vector<devkit_shader_summary::TrackedShaderSummary>{};
        auto* device_data = device_data_list[device_index];

        std::shared_lock device_lock(device_data->mutex);
        struct ShaderSummaryEntry {
          uint32_t shader_hash = 0u;
          devkit_shader_summary::TrackedShaderSummary payload;
        };

        std::vector<ShaderSummaryEntry> entries = {};
        entries.reserve(device_data->shader_details.size());
        for (const auto& [shader_hash, shader_details] : device_data->shader_details) {
          const auto stage_name = StreamToString(shader_details.shader_type);
          if (stage_filter.has_value() && *stage_filter != stage_name) continue;

          entries.push_back(ShaderSummaryEntry{
              .shader_hash = shader_hash,
              .payload = BuildTrackedShaderSummary(shader_hash, shader_details),
          });
        }

        std::ranges::sort(entries, [](const ShaderSummaryEntry& lhs, const ShaderSummaryEntry& rhs) {
          return lhs.shader_hash < rhs.shader_hash;
        });

        std::vector<devkit_shader_summary::TrackedShaderSummary> result;
        result.reserve(entries.size());
        for (auto& entry : entries) {
          result.push_back(entry.payload);
        }
        return result; },
      .list_draws = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) return std::vector<devkit_draw_summary::DrawSummary>{};
        auto* device_data = device_data_list[device_index];

        std::shared_lock device_lock(device_data->mutex);
        std::vector<devkit_draw_summary::DrawSummary> draws;
        draws.reserve(device_data->draw_details_list.size());
        for (size_t index = 0; index < device_data->draw_details_list.size(); ++index) {
          draws.push_back(BuildDrawSummary(index, device_data->draw_details_list[index], false, false));
        }
        return draws; },
      .get_draw = [](uint32_t device_index, uint32_t draw_index, bool include_constant_values) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) {
          throw std::runtime_error(std::format("Device #{} is not available.", device_index));
        }
        auto* device_data = device_data_list[device_index];

        std::shared_lock device_lock(device_data->mutex);
        if (draw_index >= device_data->draw_details_list.size()) {
          throw std::runtime_error(std::format("drawIndex {} is out of range.", draw_index));
        }

        return BuildDrawSummary(draw_index, device_data->draw_details_list[draw_index], true, include_constant_values); },
      .build_snapshot_summary = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) {
          throw std::runtime_error(std::format("Device #{} is not available.", device_index));
        }
        auto* device_data = device_data_list[device_index];

        std::shared_lock device_lock(device_data->mutex);
        auto* device = device_data->device;
        return renodx::addons::devkit::mcp::snapshot_summary::SnapshotSummary{
            .device_index = device_index,
            .snapshot_queued = snapshot_queued_device == device,
            .snapshot_active = (snapshot_device == device || device_data->completed_snapshot_id < device_data->snapshot_id),
            .captured_draws = device_data->draw_details_list.size(),
            .tracked_shaders = device_data->shader_details.size(),
            .resource_usage_entries = device_data->resource_usage_by_handle.size(),
            .shader_usage_entries = device_data->shader_draw_indexes.size(),
            .snapshot_rows = device_data->snapshot_rows.size(),
            .snapshot_rows_valid = device_data->snapshot_rows_valid,
        }; },
      .queue_snapshot = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) {
          const auto error = std::format("Device #{} is not available.", device_index);
          return ToolResult{
              .text = error,
              .structured_content = json{{"error", error}},
              .is_error = true,
          };
        }
        auto* device_data = device_data_list[device_index];
        if (device_data->is_display_proxy) {
          const auto error = std::format("Device #{} is the Display Proxy's device, which takes no snapshots; snapshot the game's device.", device_index);
          return ToolResult{
              .text = error,
              .structured_content = json{{"error", error}},
              .is_error = true,
          };
        }

        auto* device = device_data->device;
        reshade::api::device* active_snapshot_device = snapshot_device;
        if (active_snapshot_device != nullptr && active_snapshot_device != device) {
          return ToolResult{
              .text = "Another device is currently capturing a snapshot.",
              .structured_content = json{
                  {"error", "Another device is currently capturing a snapshot."},
              },
              .is_error = true,
          };
        }
        if (active_snapshot_device == device) {
          return ToolResult{
              .text = std::format("A snapshot capture is already running for device #{}.", device_index),
              .structured_content = json{
                  {"deviceIndex", device_index},
                  {"queued", false},
                  {"active", true},
              },
          };
        }

        reshade::api::device* queued_snapshot_device = snapshot_queued_device;
        if (queued_snapshot_device == device) {
          return ToolResult{
              .text = std::format("A snapshot capture is already queued for device #{}.", device_index),
              .structured_content = json{
                  {"deviceIndex", device_index},
                  {"queued", true},
                  {"active", false},
              },
          };
        }
        if (queued_snapshot_device != nullptr && queued_snapshot_device != device) {
          return ToolResult{
              .text = "Another device already has a queued snapshot request.",
              .structured_content = json{
                  {"error", "Another device already has a queued snapshot request."},
              },
              .is_error = true,
          };
        }

        QueueSnapshotCapture(device);
        return ToolResult{
            .text = snapshot_trace_with_snapshot.load()
                        ? std::format("Queued a snapshot capture and trace for device #{}.", device_index)
                        : std::format("Queued a snapshot capture for device #{}.", device_index),
            .structured_content = json{
                {"deviceIndex", device_index},
                {"queued", true},
                {"active", false},
                {"traceQueued", snapshot_trace_with_snapshot.load()},
            },
        }; },
      .list_replacements = [](uint32_t device_index) {
        std::shared_lock list_lock(device_data_list_mutex);
        if (device_index >= device_data_list.size()) {
          throw std::runtime_error(std::format("Device #{} is not available.", device_index));
        }
        auto* device_data = device_data_list[device_index];

        // Ordered by hash so that repeated calls list the replacements in the same order.
        std::map<uint32_t, devkit_shader_summary::ReplacementSummary> replacements;
        renodx::utils::shader::ForEachCompileTimeReplacement(device_data->device, [&](uint32_t shader_hash, std::span<const uint8_t> /*bytecode*/) {
          replacements[shader_hash].compile_time = true;
        });
        renodx::utils::shader::ForEachRuntimeReplacement(device_data->device, [&](uint32_t shader_hash, std::span<const uint8_t> /*bytecode*/) {
          replacements[shader_hash].runtime = true;
        });

        std::shared_lock device_lock(device_data->mutex);
        devkit_shader_summary::ReplacementListSummary result = {
            .captured_draws = device_data->draw_details_list.size(),
            .snapshot_pending = (snapshot_device == device_data->device || snapshot_queued_device == device_data->device
                                 || device_data->completed_snapshot_id < device_data->snapshot_id),
        };
        for (const auto& draw_details : device_data->draw_details_list) {
          for (const auto& pipeline_bind : draw_details.pipeline_binds) {
            for (const auto shader_hash : pipeline_bind.shader_hashes) {
              const auto replacement_entry = replacements.find(shader_hash);
              if (replacement_entry == replacements.end()) continue;
              auto& replacement = replacement_entry->second;
              ++replacement.snapshot_draws;
              if (std::ranges::find(pipeline_bind.replaced_shader_hashes, shader_hash) != pipeline_bind.replaced_shader_hashes.end()) {
                ++replacement.snapshot_draws_replaced;
              }
            }
          }
        }

        result.replacements.reserve(replacements.size());
        for (auto& [shader_hash, replacement] : replacements) {
          replacement.hash = FormatShaderHash(shader_hash);
          replacement.hash_value = shader_hash;
          if (const auto shader_details = device_data->shader_details.find(shader_hash);
              shader_details != device_data->shader_details.end()) {
            replacement.stage = StreamToString(shader_details->second.shader_type);
          }
          result.replacements.push_back(std::move(replacement));
        }
        return result; },
      .collect_frame_overview = CollectFrameOverview,
  };
}

[[nodiscard]] devkit_shader_similarity::FingerprintCollection CollectShaderFingerprintsForMcp(
    uint32_t device_index,
    uint32_t target_shader_hash) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];

  std::unique_lock device_lock(device_data->mutex);
  const auto target_it = device_data->shader_details.find(target_shader_hash);
  if (target_it == device_data->shader_details.end()) {
    throw std::runtime_error(std::format("Shader {} is not tracked on device #{}.", FormatShaderHash(target_shader_hash), device_index));
  }

  // Ensure the target shader has reflection/disassembly populated even if it wasn't drawn in a snapshot.
  GetResourceBindsForShaderDetails(device_data->device, device_data, &target_it->second);

  auto stage_to_short_type = [](reshade::api::pipeline_stage stage) -> std::string {
    switch (stage) {
      case reshade::api::pipeline_stage::vertex_shader:        return "vertex";
      case reshade::api::pipeline_stage::pixel_shader:         return "pixel";
      case reshade::api::pipeline_stage::compute_shader:       return "compute";
      case reshade::api::pipeline_stage::hull_shader:          return "hull";
      case reshade::api::pipeline_stage::domain_shader:        return "domain";
      case reshade::api::pipeline_stage::geometry_shader:      return "geometry";
      case reshade::api::pipeline_stage::amplification_shader: return "amplification";
      case reshade::api::pipeline_stage::mesh_shader:          return "mesh";
      default:                                                 return "";
    }
  };

  auto resource_type_tag = [](reshade::api::resource_type type) -> std::string_view {
    switch (type) {
      case reshade::api::resource_type::texture_1d: return "tex1d";
      case reshade::api::resource_type::texture_2d: return "tex2d";
      case reshade::api::resource_type::texture_3d: return "tex3d";
      case reshade::api::resource_type::buffer:     return "buf";
      default:                                      return "";
    }
  };

  auto build_fingerprint = [&](uint32_t shader_hash, const ShaderDetails& details) -> devkit_shader_similarity::ShaderFingerprint {
    devkit_shader_similarity::ShaderFingerprint fp = {
        .shader_hash = shader_hash,
        .shader_type = stage_to_short_type(details.shader_type),
        .is_replaced = !details.addon_shader.empty() || details.HasCompiledDiskShader(),
    };

    std::map<std::pair<uint32_t, uint32_t>, std::string_view> srv_dim_by_slot;
    std::map<std::pair<uint32_t, uint32_t>, std::string_view> uav_dim_by_slot;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> draw_cbuffer_sizes;

    if (const auto draw_it = device_data->shader_draw_indexes.find(shader_hash);
        draw_it != device_data->shader_draw_indexes.end()) {
      fp.draw_count = static_cast<uint32_t>(draw_it->second.size());
      for (const uint32_t draw_index : draw_it->second) {
        if (draw_index >= device_data->draw_details_list.size()) continue;
        const auto& draw = device_data->draw_details_list[draw_index];

        if (fp.primary_rt_width == 0u && !draw.render_targets.empty()) {
          const auto& rt_desc = draw.render_targets.begin()->second.resource_desc;
          fp.primary_rt_width = rt_desc.texture.width;
          fp.primary_rt_height = rt_desc.texture.height;
        }

        for (const auto& [slot_space, view_details] : draw.srv_binds) {
          if (details.resource_binds.has_value()
              && !IsResourceBindUsedByShader(details.resource_binds, ResourceBind::BindType::SRV, slot_space.first, slot_space.second)) {
            continue;
          }
          if (view_details.resource_desc.type == reshade::api::resource_type::texture_3d) {
            fp.uses_3d_lut = true;
          }
          if (const auto tag = resource_type_tag(view_details.resource_desc.type); !tag.empty()) {
            srv_dim_by_slot.try_emplace(slot_space, tag);
          }
        }

        for (const auto& [slot_space, view_details] : draw.uav_binds) {
          if (details.resource_binds.has_value()
              && !IsResourceBindUsedByShader(details.resource_binds, ResourceBind::BindType::UAV, slot_space.first, slot_space.second)) {
            continue;
          }
          if (const auto tag = resource_type_tag(view_details.resource_desc.type); !tag.empty()) {
            uav_dim_by_slot.try_emplace(slot_space, tag);
          }
        }

        for (const auto& [slot_space, range] : draw.constants) {
          if (details.resource_binds.has_value()
              && !IsResourceBindUsedByShader(details.resource_binds, ResourceBind::BindType::CBV, slot_space.first, slot_space.second)) {
            continue;
          }
          if (range.size != UINT64_MAX && range.size > 0u) {
            const auto clamped_size = static_cast<uint32_t>(std::min<uint64_t>(range.size, UINT32_MAX));
            draw_cbuffer_sizes.try_emplace(slot_space, clamped_size);
          } else {
            draw_cbuffer_sizes.try_emplace(slot_space, 0u);
          }
        }
      }
    }

    auto format_slot = [](std::string_view prefix, uint32_t slot, uint32_t space, std::string_view dim_tag) -> std::string {
      std::string label = (space == 0u)
                              ? std::format("{}{}", prefix, slot)
                              : std::format("{}{}_s{}", prefix, slot, space);
      if (!dim_tag.empty()) {
        label.push_back(':');
        label.append(dim_tag);
      }
      return label;
    };

    if (details.resource_binds.has_value()) {
      for (const auto& bind : *details.resource_binds) {
        const auto key = std::make_pair(bind.slot, bind.space);
        switch (bind.type) {
          case ResourceBind::BindType::SRV: {
            const auto dim_it = srv_dim_by_slot.find(key);
            fp.resource_binds.push_back(format_slot("t", bind.slot, bind.space, dim_it != srv_dim_by_slot.end() ? dim_it->second : ""));
            break;
          }
          case ResourceBind::BindType::UAV: {
            const auto dim_it = uav_dim_by_slot.find(key);
            fp.resource_binds.push_back(format_slot("u", bind.slot, bind.space, dim_it != uav_dim_by_slot.end() ? dim_it->second : ""));
            break;
          }
          case ResourceBind::BindType::CBV: {
            fp.resource_binds.push_back(format_slot("cb", bind.slot, bind.space, ""));
            break;
          }
          default:
            break;
        }
      }
    } else {
      for (const auto& [slot_space, dim_tag] : srv_dim_by_slot) {
        fp.resource_binds.push_back(format_slot("t", slot_space.first, slot_space.second, dim_tag));
      }
      for (const auto& [slot_space, dim_tag] : uav_dim_by_slot) {
        fp.resource_binds.push_back(format_slot("u", slot_space.first, slot_space.second, dim_tag));
      }
      for (const auto& [slot_space, size] : draw_cbuffer_sizes) {
        (void)size;
        fp.resource_binds.push_back(format_slot("cb", slot_space.first, slot_space.second, ""));
      }
    }
    std::ranges::sort(fp.resource_binds);
    fp.resource_binds.erase(std::ranges::unique(fp.resource_binds).begin(), fp.resource_binds.end());

    if (details.constant_variables != nullptr && !details.constant_variables->empty()) {
      std::map<std::pair<uint32_t, uint32_t>, uint32_t> reflected_sizes;
      for (const auto& var : *details.constant_variables) {
        if (var.register_set != ConstantVariable::RegisterSet::CONSTANT_BUFFER) continue;
        const uint64_t end_bytes = (static_cast<uint64_t>(var.first_word) + var.word_count) * 4u;
        const auto clamped_bytes = static_cast<uint32_t>(std::min<uint64_t>(end_bytes, UINT32_MAX));
        const auto key = std::make_pair(var.slot, var.space);
        auto& max_bytes = reflected_sizes[key];
        if (clamped_bytes > max_bytes) {
          max_bytes = clamped_bytes;
        }
      }
      for (const auto& [slot_space, byte_size] : reflected_sizes) {
        (void)slot_space;
        fp.cbuffer_sizes.push_back(byte_size);
      }
    }
    if (fp.cbuffer_sizes.empty() && !draw_cbuffer_sizes.empty()) {
      for (const auto& [slot_space, byte_size] : draw_cbuffer_sizes) {
        fp.cbuffer_sizes.push_back(byte_size > 0u ? byte_size : slot_space.first);
      }
    }
    if (fp.cbuffer_sizes.empty() && details.resource_binds.has_value()) {
      for (const auto& bind : *details.resource_binds) {
        if (bind.type == ResourceBind::BindType::CBV) {
          fp.cbuffer_sizes.push_back(bind.slot);
        }
      }
    }

    if (std::holds_alternative<std::string>(details.disassembly)) {
      devkit_shader_similarity::AnalyzeShaderTextFeatures(std::get<std::string>(details.disassembly), &fp);
    }
    if (std::holds_alternative<std::string>(details.decompilation)) {
      devkit_shader_similarity::AnalyzeShaderTextFeatures(std::get<std::string>(details.decompilation), &fp);
    }

    return fp;
  };

  devkit_shader_similarity::FingerprintCollection collection = {
      .target = build_fingerprint(target_shader_hash, target_it->second),
  };
  collection.candidates.reserve(device_data->shader_details.size());
  for (const auto& [shader_hash, details] : device_data->shader_details) {
    if (shader_hash == target_shader_hash) continue;
    collection.candidates.push_back(build_fingerprint(shader_hash, details));
  }
  return collection;
}

[[nodiscard]] devkit_swapchain_info::SwapchainTelemetry BuildSwapchainTelemetryForMcp(uint32_t device_index) {
  std::string api;
  bool is_display_proxy = false;
  std::optional<DeviceData::SwapchainNativeState> native_state = std::nullopt;
  std::optional<reshade::api::swapchain_desc> fallback_desc = std::nullopt;
  HWND fallback_hwnd = nullptr;
  bool fallback_is_flip = false;

  devkit_swapchain_info::DeviceProxyStatus proxy_status = {
      .active = IsSharedDeviceProxyActive(),
  };

  {
    std::shared_lock list_lock(device_data_list_mutex);
    if (device_index >= device_data_list.size()) {
      throw std::runtime_error(std::format("Device #{} is not available.", device_index));
    }
    auto* device_data = device_data_list[device_index];
    {
      std::shared_lock device_lock(device_data->mutex);
      api = StreamToString(device_data->device->get_api());
      is_display_proxy = device_data->is_display_proxy;
      proxy_status.is_proxy_device = is_display_proxy;

      if (device_data->primary_telemetry_swapchain != nullptr) {
        if (const auto state_it = device_data->swapchain_native_states.find(device_data->primary_telemetry_swapchain);
            state_it != device_data->swapchain_native_states.end()) {
          native_state = state_it->second;
        }
      }
      if (!native_state.has_value() && !device_data->swapchain_native_states.empty()) {
        native_state = device_data->swapchain_native_states.begin()->second;
      }
      fallback_desc = device_data->primary_swapchain_desc;
      fallback_hwnd = device_data->primary_swapchain_hwnd;
      fallback_is_flip = device_data->primary_swapchain_is_flip;
    }

    // Collect Device Proxy device info while list_lock is held (device_data->mutex was already released).
    for (std::size_t idx = 0u; idx < device_data_list.size(); ++idx) {
      auto* candidate = device_data_list[idx];
      if (!candidate->is_display_proxy) continue;
      proxy_status.proxy_device_index = static_cast<std::uint32_t>(idx);
      std::shared_lock proxy_lock(candidate->mutex);
      const DeviceData::SwapchainNativeState* proxy_state = nullptr;
      if (candidate->primary_telemetry_swapchain != nullptr) {
        if (const auto it = candidate->swapchain_native_states.find(candidate->primary_telemetry_swapchain);
            it != candidate->swapchain_native_states.end()) {
          proxy_state = &it->second;
        }
      }
      if (proxy_state == nullptr && !candidate->swapchain_native_states.empty()) {
        proxy_state = &candidate->swapchain_native_states.begin()->second;
      }
      if (proxy_state != nullptr) {
        proxy_status.proxy_back_buffer_format = StreamToString(proxy_state->format);
        if (proxy_state->tracked_set_color_space.has_value()) {
          proxy_status.proxy_color_space = devkit_swapchain_info::internal::FormatDxgiColorSpace(
              proxy_state->tracked_set_color_space.value());
        } else if (const auto mapped = devkit_swapchain_info::internal::MapReshadeToDxgiColorSpace(proxy_state->reshade_color_space);
                   mapped.has_value()) {
          proxy_status.proxy_color_space = devkit_swapchain_info::internal::FormatDxgiColorSpace(mapped.value());
        } else {
          proxy_status.proxy_color_space = StreamToString(proxy_state->reshade_color_space);
        }
      } else if (!candidate->display_proxy_back_buffer_views.empty()) {
        const auto& views = candidate->display_proxy_back_buffer_views.begin()->second;
        if (!views.empty()) {
          proxy_status.proxy_back_buffer_format = StreamToString(views.front().back_buffer_desc.texture.format);
        }
      }
      break;
    }
  }

  std::optional<reshade::api::color_space> proxy_target_color_space = std::nullopt;
  if (const auto* shared_data = renodx::utils::device_proxy::shared.data;
      shared_data != nullptr && (proxy_status.active || is_display_proxy)) {
    const auto target_cs = shared_data->target_color_space.load(std::memory_order_relaxed);
    proxy_target_color_space = target_cs;
    proxy_status.target_format = StreamToString(shared_data->target_format.load(std::memory_order_relaxed));
    proxy_status.target_color_space = StreamToString(target_cs);
    proxy_status.intermediate_format = StreamToString(shared_data->target_intermediate_format.load(std::memory_order_relaxed));
  }

  devkit_swapchain_info::SwapchainTelemetry telemetry = {
      .device_index = device_index,
      .api = std::move(api),
      .is_display_proxy = is_display_proxy,
      .reshade_color_space = StreamToString(reshade::api::color_space::unknown),
      .dxgi_color_space = "unknown",
      .device_proxy = std::move(proxy_status),
  };

  HWND query_hwnd = nullptr;
  if (native_state.has_value()) {
    const auto& state = native_state.value();
    telemetry.has_swapchain = true;
    telemetry.swapchain_handle = FormatHandle(state.swapchain_handle);
    query_hwnd = state.hwnd;
    if (state.hwnd != nullptr) {
      telemetry.window_handle = FormatPointer(state.hwnd);
    }
    telemetry.format = StreamToString(state.format);
    if (state.dxgi_format.has_value()) {
      telemetry.dxgi_format = StreamToString(state.dxgi_format.value());
    }
    telemetry.width = state.width;
    telemetry.height = state.height;
    telemetry.buffer_count = state.buffer_count;
    telemetry.flags = state.flags;
    telemetry.is_flip = state.is_flip;
    if (state.dxgi_swap_effect.has_value()) {
      telemetry.swap_effect_value = static_cast<uint32_t>(state.dxgi_swap_effect.value());
      telemetry.swap_effect = devkit_swapchain_info::internal::FormatDxgiSwapEffect(state.dxgi_swap_effect.value());
    } else if (fallback_desc.has_value()) {
      telemetry.swap_effect_value = fallback_desc->present_mode;
      telemetry.flags = (telemetry.flags != 0u ? telemetry.flags : fallback_desc->present_flags);
    }

    telemetry.reshade_color_space = StreamToString(state.reshade_color_space);
    if (state.tracked_set_color_space.has_value()) {
      telemetry.tracked_set_color_space = devkit_swapchain_info::internal::FormatDxgiColorSpace(
          state.tracked_set_color_space.value());
    } else if (is_display_proxy && proxy_target_color_space.has_value()) {
      if (const auto mapped = devkit_swapchain_info::internal::MapReshadeToDxgiColorSpace(proxy_target_color_space.value());
          mapped.has_value()) {
        telemetry.tracked_set_color_space = devkit_swapchain_info::internal::FormatDxgiColorSpace(mapped.value());
      }
    }

    if (telemetry.tracked_set_color_space.has_value()) {
      telemetry.dxgi_color_space = telemetry.tracked_set_color_space.value();
    } else if (const auto mapped = devkit_swapchain_info::internal::MapReshadeToDxgiColorSpace(state.reshade_color_space);
               mapped.has_value()) {
      telemetry.dxgi_color_space = devkit_swapchain_info::internal::FormatDxgiColorSpace(mapped.value());
    }
    telemetry.display = state.cached_display;
  } else if (fallback_desc.has_value()) {
    telemetry.has_swapchain = true;
    query_hwnd = fallback_hwnd;
    if (fallback_hwnd != nullptr) {
      telemetry.window_handle = FormatPointer(fallback_hwnd);
    }
    telemetry.format = StreamToString(fallback_desc->back_buffer.texture.format);
    telemetry.width = fallback_desc->back_buffer.texture.width;
    telemetry.height = fallback_desc->back_buffer.texture.height;
    telemetry.buffer_count = fallback_desc->back_buffer_count;
    telemetry.swap_effect_value = fallback_desc->present_mode;
    telemetry.flags = fallback_desc->present_flags;
    telemetry.is_flip = fallback_is_flip;
  }

  // Live query via MonitorFromWindow -> IDXGIFactory4 -> IDXGIOutput6::GetDesc1 works across all APIs and reflects live HDR toggles.
  if (query_hwnd != nullptr) {
    if (auto live_display = devkit_swapchain_info::QueryDisplayHdrInfoForHwnd(query_hwnd); live_display.has_value()) {
      telemetry.display = std::move(live_display);
    }
  }
  return telemetry;
}

[[nodiscard]] uint64_t ResolveResourceFromViewForMcp(uint32_t device_index, uint64_t resource_view_handle) {
  reshade::api::device* target_device = nullptr;
  {
    std::shared_lock list_lock(device_data_list_mutex);
    if (device_index >= device_data_list.size()) {
      throw std::runtime_error(std::format("Device #{} is not available.", device_index));
    }
    target_device = device_data_list[device_index]->device;
  }

  reshade::api::resource original_resource = {0u};
  bool found_view = false;
  reshade::api::device* view_device = nullptr;
  renodx::utils::resource::GetResourceViewInfo(
      reshade::api::resource_view{resource_view_handle},
      [&](const renodx::utils::resource::ResourceViewInfo& view_info) {
        found_view = true;
        view_device = view_info.device;
        original_resource = view_info.original_resource;
      });
  if (!found_view || original_resource.handle == 0u) {
    throw std::runtime_error(std::format(
        "Resource view {} is not tracked or has no underlying resource.",
        FormatHandle(resource_view_handle)));
  }
  if (view_device != nullptr && view_device != target_device) {
    throw std::runtime_error(std::format(
        "Resource view {} belongs to a different device.",
        FormatHandle(resource_view_handle)));
  }
  return original_resource.handle;
}

[[nodiscard]] devkit_upgrade_suggest::ResourceSnapshot CollectResourcesForUpgradeSuggestForMcp(uint32_t device_index) {
  reshade::api::device* target_device = nullptr;
  uint32_t swapchain_width = 0u;
  uint32_t swapchain_height = 0u;
  {
    std::shared_lock list_lock(device_data_list_mutex);
    if (device_index >= device_data_list.size()) {
      throw std::runtime_error(std::format("Device #{} is not available.", device_index));
    }
    auto* device_data = device_data_list[device_index];
    std::shared_lock device_lock(device_data->mutex);
    target_device = device_data->device;
    if (device_data->primary_swapchain_desc.has_value()) {
      swapchain_width = device_data->primary_swapchain_desc->back_buffer.texture.width;
      swapchain_height = device_data->primary_swapchain_desc->back_buffer.texture.height;
    }
  }

  devkit_upgrade_suggest::ResourceSnapshot snapshot = {
      .swapchain_width = swapchain_width,
      .swapchain_height = swapchain_height,
  };
  renodx::utils::resource::ForEachResourceInfo([&](const renodx::utils::resource::ResourceInfo& info) {
    if (info.device != target_device || info.destroyed || info.is_clone) return;
    if (info.desc.type == reshade::api::resource_type::buffer
        || info.desc.type == reshade::api::resource_type::unknown) {
      return;
    }
    const auto effective_format = (info.upgraded ? info.fallback_desc.texture.format : info.desc.texture.format);
    snapshot.resources.push_back(devkit_upgrade_suggest::TrackedResourceEntry{
        .handle = info.resource.handle,
        .format = effective_format,
        .width = info.desc.texture.width,
        .height = info.desc.texture.height,
        .depth_or_layers = info.desc.texture.depth_or_layers,
        .samples = info.desc.texture.samples,
        .usage = info.desc.usage,
        .is_swapchain = info.is_swap_chain,
        .is_upgraded = info.upgraded,
        .clone_active = info.clone_enabled,
        .format_name = StreamToString(effective_format),
    });
  });
  return snapshot;
}

[[nodiscard]] devkit_ui_audit::UiViews ResolveUiViewsForMcp(uint32_t device_index) {
  const auto snapshot = CollectFrameOverview(device_index);
  const auto trace = devkit_resource_chain::TraceBackward(
      snapshot,
      0u,
      devkit_resource_chain::DEFAULT_MAX_DEPTH,
      devkit_resource_chain::MAX_ALLOWED_NODES);

  const devkit_resource_chain::ChainNode* ui_node = nullptr;
  for (const auto& node : trace.nodes) {
    if (std::ranges::find(node.role_hints, "ui_overlay") != node.role_hints.end()) {
      ui_node = &node;
      break;
    }
  }
  if (ui_node == nullptr) {
    throw std::runtime_error(
        "No ui_overlay pass was found in the current snapshot. Queue a snapshot with devkit_queue_snapshot or pass beforeViewHandle and afterViewHandle explicitly.");
  }

  const auto command_it = std::ranges::find_if(
      snapshot.commands,
      [ui_node](const devkit_frame_overview::Command& command) {
        return command.draw_index == ui_node->draw_index;
      });
  if (command_it == snapshot.commands.end() || command_it->targets.empty()) {
    throw std::runtime_error(std::format(
        "UI overlay draw #{} has no tracked render target in the snapshot.",
        ui_node->draw_index));
  }

  const auto& target = command_it->targets.front();
  if (target.view_handle == 0u) {
    throw std::runtime_error(std::format(
        "UI overlay draw #{} target {} has no tracked resource view handle; pass beforeViewHandle and afterViewHandle explicitly.",
        ui_node->draw_index,
        FormatHandle(target.resource_handle)));
  }

  uint64_t before_view_handle = 0u;
  for (const auto& input : command_it->inputs) {
    if (input.view_handle != 0u
        && input.resource_handle != target.resource_handle
        && input.width == target.width
        && input.height == target.height) {
      before_view_handle = input.view_handle;
      break;
    }
  }

  if (before_view_handle == 0u) {
    for (const auto& node : trace.nodes) {
      if (node.draw_index >= ui_node->draw_index) continue;
      const bool is_tonemap = std::ranges::find(node.role_hints, "tonemap_candidate") != node.role_hints.end();
      if (!is_tonemap) continue;
      for (const auto& node_target : node.targets) {
        if (node_target.view_handle != 0u
            && node_target.resource_handle != target.resource_handle
            && node_target.width == target.width
            && node_target.height == target.height) {
          before_view_handle = node_target.view_handle;
          break;
        }
      }
      if (before_view_handle != 0u) break;
    }
  }

  if (before_view_handle == 0u) {
    for (auto it = trace.nodes.rbegin(); it != trace.nodes.rend(); ++it) {
      if (it->draw_index >= ui_node->draw_index) continue;
      for (const auto& node_target : it->targets) {
        if (node_target.view_handle != 0u
            && node_target.resource_handle != target.resource_handle
            && node_target.width == target.width
            && node_target.height == target.height) {
          before_view_handle = node_target.view_handle;
          break;
        }
      }
      if (before_view_handle != 0u) break;
    }
  }

  if (before_view_handle == 0u) {
    for (const auto& input : command_it->inputs) {
      if (input.view_handle != 0u && input.resource_handle != target.resource_handle) {
        before_view_handle = input.view_handle;
        break;
      }
    }
  }

  if (before_view_handle == 0u) {
    throw std::runtime_error(std::format(
        "UI overlay draw #{} writes in-place to {} with no separate pre-UI scene view in the snapshot; pass beforeViewHandle and afterViewHandle explicitly.",
        ui_node->draw_index,
        FormatHandle(target.resource_handle)));
  }

  std::vector<uint32_t> ui_shader_hashes;
  for (const auto& shader : ui_node->shaders) {
    if (shader.hash != 0u) {
      ui_shader_hashes.push_back(shader.hash);
    }
  }

  return devkit_ui_audit::UiViews{
      .before_view_handle = before_view_handle,
      .after_view_handle = target.view_handle,
      .ui_draw_index = ui_node->draw_index,
      .ui_shader_hashes = std::move(ui_shader_hashes),
  };
}

[[nodiscard]] devkit_ui_audit::CapturedPair CaptureUiPairForMcp(
    uint32_t device_index,
    uint64_t before_view_handle,
    uint64_t after_view_handle,
    bool prefer_clone,
    std::string_view measure_point,
    const std::optional<reshade::api::subresource_box>& region) {
  const auto analysis_context = devkit_resource_analysis::ToolContext{
      .resolve_device_index = BuildResolveDeviceIndexCallback(true),
      .resolve_draw_curve_views = ResolveDrawCurveViewsForMcp,
      .enqueue_request = EnqueuePendingResourceAnalysisRequest,
      .cancel_request = CancelPendingResourceAnalysisRequest,
      .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
  };
  auto request = std::make_shared<devkit_resource_analysis::PendingRequest>();
  request->resource_view = reshade::api::resource_view{before_view_handle};
  request->diff_view_b = reshade::api::resource_view{after_view_handle};
  request->prefer_clone = prefer_clone;
  request->region = region;
  request->at_frame_end = (measure_point == "frame_end");
  request->diff_mode = true;

  if (!analysis_context.enqueue_request(device_index, request)) {
    throw std::runtime_error(std::format("Failed to queue UI pair readback for device #{}.", device_index));
  }

  {
    std::unique_lock request_lock(request->mutex);
    if (const auto outcome = devkit_resource_analysis::internal::WaitForPendingRequest(
            request.get(),
            &request_lock,
            analysis_context,
            std::chrono::seconds(15),
            [&request] { return request->completed || request->started; });
        outcome != devkit_resource_analysis::internal::WaitOutcome::READY) {
      request->canceled = true;
      request_lock.unlock();
      analysis_context.cancel_request(device_index, request);
      if (outcome == devkit_resource_analysis::internal::WaitOutcome::STOPPING) {
        throw std::runtime_error("The Devkit is shutting down; UI audit readback was canceled.");
      }
      throw std::runtime_error(
          request->at_frame_end
              ? "Timed out waiting for the next frame end (reshade_present) for UI audit readback."
              : "Timed out waiting for the next present for UI audit readback.");
    }
    if (const auto outcome = devkit_resource_analysis::internal::WaitForPendingRequest(
            request.get(),
            &request_lock,
            analysis_context,
            std::chrono::seconds(60),
            [&request] { return request->completed; });
        outcome != devkit_resource_analysis::internal::WaitOutcome::READY) {
      request->canceled = true;
      request_lock.unlock();
      analysis_context.cancel_request(device_index, request);
      if (outcome == devkit_resource_analysis::internal::WaitOutcome::STOPPING) {
        throw std::runtime_error("The Devkit is shutting down; UI audit readback was canceled.");
      }
      throw std::runtime_error("Timed out waiting for UI audit readback to complete.");
    }
  }

  if (!request->result.has_value()) {
    throw std::runtime_error("UI audit readback completed without a result.");
  }
  if (request->result->is_error) {
    throw std::runtime_error(request->result->text);
  }
  if (request->diff_width_a != request->diff_width_b || request->diff_height_a != request->diff_height_b) {
    throw std::runtime_error(std::format(
        "Before view ({}x{}) and after view ({}x{}) have different dimensions.",
        request->diff_width_a,
        request->diff_height_a,
        request->diff_width_b,
        request->diff_height_b));
  }

  return devkit_ui_audit::CapturedPair{
      .width = request->diff_width_a,
      .height = request->diff_height_a,
      .before_format = std::move(request->diff_format_a),
      .after_format = std::move(request->diff_format_b),
      .before_handle = std::move(request->diff_handle_a),
      .after_handle = std::move(request->diff_handle_b),
      .before_used_clone = request->diff_used_clone_a,
      .after_used_clone = request->diff_used_clone_b,
      .rgba_before = std::move(request->diff_rgba_a),
      .rgba_after = std::move(request->diff_rgba_b),
  };
}

[[nodiscard]] std::string GetDeviceApiForMcp(uint32_t device_index) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (device_index >= device_data_list.size()) {
    throw std::runtime_error(std::format("Device #{} is not available.", device_index));
  }
  auto* device_data = device_data_list[device_index];
  if (device_data->device == nullptr) {
    return "unknown";
  }
  return StreamToString(device_data->device->get_api());
}

void RegisterDevkitMcpTools(renodx::utils::mcp::Server& server) {
  const devkit_mcp_runtime::RegistrationContext context = {
      .build_snapshot_tools_context = BuildSnapshotToolsContext,
      .build_shader_inspection_tool_context = []() { return devkit_shader_inspection::ToolContext{
                                                         .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                         .get_shader_summary = BuildTrackedShaderSummaryForDevice,
                                                         .get_disassembly = BuildMcpShaderDisassemblySection,
                                                         .get_decompilation = BuildMcpShaderDecompilationSection,
                                                     }; },
      .build_live_shaders_tool_context = []() { return devkit_live_shaders::ToolContext{
                                                    .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                    .dump_shader = DumpTrackedShaderForMcp,
                                                    .set_live_shader_path = SetLiveShaderPathForMcp,
                                                    .load_live_shaders = LoadLiveShadersForMcp,
                                                    .unload_live_shaders = UnloadLiveShadersForMcp,
                                                    .set_shader_source = SetShaderSourceForMcp,
                                                    .set_draw_bypass = SetDrawBypassForMcp,
                                                    .write_shader_stub = WriteShaderStubForMcp,
                                                    .shader_coverage = ShaderCoverageForMcp,
                                                    .auto_dump = AutoDumpForMcp,
                                                }; },
      .build_analyze_resource_tool_context = []() { return devkit_resource_analysis::ToolContext{
                                                        .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                        .resolve_draw_curve_views = ResolveDrawCurveViewsForMcp,
                                                        .enqueue_request = EnqueuePendingResourceAnalysisRequest,
                                                        .cancel_request = CancelPendingResourceAnalysisRequest,
                                                        .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
                                                    }; },
      .build_watch_region_tool_context = []() { return devkit_watch_region::ToolContext{
                                                    .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                    .enqueue_request = EnqueuePendingWatchRegionRequest,
                                                    .cancel_request = CancelPendingWatchRegionRequest,
                                                    .collect_snapshot_commands = CollectFrameOverview,
                                                    .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
                                                }; },
      .build_gpu_timing_tool_context = []() { return devkit_gpu_timing::ToolContext{
                                                  .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                  .enqueue_request = EnqueueGpuTimingRequest,
                                                  .cancel_request = CancelGpuTimingRequest,
                                                  .collect_snapshot_commands = CollectFrameOverview,
                                                  .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
                                              }; },
      .build_resource_clone_tool_context = []() { return devkit_resource_clone::ToolContext{
                                                      .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                      .set_resource_clone = SetResourceCloneForMcp,
                                                      .replace_resource_with_file = ReplaceTrackedResourceWithFileForMcp,
                                                      .upgrade_rules = UpgradeRulesForMcp,
                                                  }; },
      .build_texture_replace_tool_context = []() { return devkit_texture_replace::ToolContext{
                                                       .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                       .set_enabled = SetTextureReplaceEnabledForMcp,
                                                       .reload_boot_cache = ReloadBootTextureCacheForMcp,
                                                       .set_rules = SetTextureReplaceRulesForMcp,
                                                       .get_state = GetTextureReplaceStateForMcp,
                                                       .list_observations = ListTextureReplaceObservationsForMcp,
                                                       .clear_observations = ClearTextureReplaceObservationsForMcp,
                                                       .dump_observation = DumpTextureReplaceObservationForMcp,
                                                   }; },
      .build_resource_chain_tool_context = []() { return devkit_resource_chain::ToolContext{
                                                      .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                      .collect_frame_overview = CollectFrameOverview,
                                                  }; },
      .build_constant_diff_tool_context = []() { return devkit_constant_diff::ToolContext{
                                                     .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                     .capture_draw_constants = CaptureDrawConstantsForMcp,
                                                     .baseline_store = &constant_diff_baseline_store,
                                                 }; },
      .build_shader_similarity_tool_context = []() { return devkit_shader_similarity::ToolContext{
                                                         .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                         .collect_fingerprints = CollectShaderFingerprintsForMcp,
                                                     }; },
      .build_tonemap_compare_tool_context = []() { return devkit_tonemap_compare::ToolContext{
                                                       .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                       .capture_float4 = [](
                                                                             uint32_t device_index,
                                                                             uint64_t resource_view_handle,
                                                                             bool prefer_clone,
                                                                             std::string_view measure_point,
                                                                             const std::optional<reshade::api::subresource_box>& region,
                                                                             uint32_t settle_frames) {
                                                         const auto analysis_context = devkit_resource_analysis::ToolContext{
                                                             .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                             .resolve_draw_curve_views = ResolveDrawCurveViewsForMcp,
                                                             .enqueue_request = EnqueuePendingResourceAnalysisRequest,
                                                             .cancel_request = CancelPendingResourceAnalysisRequest,
                                                             .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
                                                         };
                                                         auto request = std::make_shared<devkit_resource_analysis::PendingRequest>();
                                                         request->resource_view = reshade::api::resource_view{resource_view_handle};
                                                         request->prefer_clone = prefer_clone;
                                                         request->region = region;
                                                         request->at_frame_end = (measure_point == "frame_end");
                                                         request->raw_float4_mode = true;
                                                         request->settle_frames = std::max(1u, settle_frames);

                                                         if (!analysis_context.enqueue_request(device_index, request)) {
                                                           throw std::runtime_error(std::format("Failed to queue float4 readback for device #{}.", device_index));
                                                         }

                                                         {
                                                           std::unique_lock request_lock(request->mutex);
                                                           if (const auto outcome = devkit_resource_analysis::internal::WaitForPendingRequest(
                                                                   request.get(),
                                                                   &request_lock,
                                                                   analysis_context,
                                                                   std::chrono::seconds(15),
                                                                   [&request] { return request->completed || request->started; });
                                                               outcome != devkit_resource_analysis::internal::WaitOutcome::READY) {
                                                             request->canceled = true;
                                                             request_lock.unlock();
                                                             analysis_context.cancel_request(device_index, request);
                                                             if (outcome == devkit_resource_analysis::internal::WaitOutcome::STOPPING) {
                                                               throw std::runtime_error("The Devkit is shutting down; float4 readback was canceled.");
                                                             }
                                                             throw std::runtime_error(
                                                                 request->at_frame_end
                                                                     ? "Timed out waiting for the next frame end (reshade_present) for float4 readback."
                                                                     : "Timed out waiting for the next present for float4 readback.");
                                                           }
                                                           if (const auto outcome = devkit_resource_analysis::internal::WaitForPendingRequest(
                                                                   request.get(),
                                                                   &request_lock,
                                                                   analysis_context,
                                                                   std::chrono::seconds(60),
                                                                   [&request] { return request->completed; });
                                                               outcome != devkit_resource_analysis::internal::WaitOutcome::READY) {
                                                             request->canceled = true;
                                                             request_lock.unlock();
                                                             analysis_context.cancel_request(device_index, request);
                                                             if (outcome == devkit_resource_analysis::internal::WaitOutcome::STOPPING) {
                                                               throw std::runtime_error("The Devkit is shutting down; float4 readback was canceled.");
                                                             }
                                                             throw std::runtime_error("Timed out waiting for float4 readback to complete.");
                                                           }
                                                         }

                                                         if (!request->result.has_value()) {
                                                           throw std::runtime_error("Float4 readback completed without a result.");
                                                         }
                                                         if (request->result->is_error) {
                                                           throw std::runtime_error(request->result->text);
                                                         }
                                                         return devkit_tonemap_compare::CapturedFrame{
                                                             .width = request->diff_width_a,
                                                             .height = request->diff_height_a,
                                                             .format = std::move(request->diff_format_a),
                                                             .resolved_handle = std::move(request->diff_handle_a),
                                                             .used_clone = request->diff_used_clone_a,
                                                             .rgba = std::move(request->diff_rgba_a),
                                                         };
                                                       },
                                                   }; },
      .build_swapchain_info_tool_context = []() { return devkit_swapchain_info::ToolContext{
                                                      .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                      .collect_swapchain_telemetry = BuildSwapchainTelemetryForMcp,
                                                  }; },
      .build_upgrade_suggest_tool_context = []() { return devkit_upgrade_suggest::ToolContext{
                                                       .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                       .resolve_resource_from_view = ResolveResourceFromViewForMcp,
                                                       .collect_resources = CollectResourcesForUpgradeSuggestForMcp,
                                                   }; },
      .build_ui_audit_tool_context = []() { return devkit_ui_audit::ToolContext{
                                                .resolve_device_index = BuildResolveDeviceIndexCallback(true),
                                                .resolve_ui_views = ResolveUiViewsForMcp,
                                                .capture_pair = CaptureUiPairForMcp,
                                            }; },
      .build_mod_scaffold_tool_context = []() { return devkit_mod_scaffold::ToolContext{
                                                    .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                    .collect_frame_overview = CollectFrameOverview,
                                                    .collect_resources = CollectResourcesForUpgradeSuggestForMcp,
                                                    .collect_fingerprints = CollectShaderFingerprintsForMcp,
                                                    .get_device_api = GetDeviceApiForMcp,
                                                }; },
      .build_anomaly_monitor_tool_context = []() { return devkit_anomaly_monitor::ToolContext{
                                                       .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                       .start = [](
                                                                    uint32_t device_index,
                                                                    uint64_t watch_view_handle,
                                                                    devkit_resource_analysis::Signal signal,
                                                                    uint32_t sample_every_n_frames,
                                                                    bool prefer_clone) {
                                                         std::shared_lock list_lock(device_data_list_mutex);
                                                         if (device_index >= device_data_list.size()) {
                                                           throw std::runtime_error(std::format("Device #{} is not available.", device_index));
                                                         }
                                                         auto* device_data = device_data_list[device_index];
                                                         if (device_data->is_display_proxy) {
                                                           throw std::runtime_error("Anomaly monitoring needs the game's device, not the Display Proxy's.");
                                                         }

                                                         std::unordered_set<uint32_t> baseline_shaders;
                                                         {
                                                           std::shared_lock device_lock(device_data->mutex);
                                                           for (const auto& [shader_hash, details] : device_data->shader_details) {
                                                             (void)details;
                                                             baseline_shaders.insert(shader_hash);
                                                           }
                                                           for (const auto pipeline_handle : device_data->live_pipelines) {
                                                             renodx::utils::pipeline::GetPipelineInfo(
                                                                 reshade::api::pipeline{pipeline_handle},
                                                                 [&baseline_shaders](const auto& info) {
                                                                   for (const auto& identity : info.shader_details) {
                                                                     if (identity.shader_hash != 0u) {
                                                                       baseline_shaders.insert(identity.shader_hash);
                                                                     }
                                                                   }
                                                                 });
                                                           }
                                                         }

                                                         auto& monitor = device_data->anomaly_monitor;
                                                         std::unique_lock monitor_lock(monitor.mutex);
                                                         monitor.active = true;
                                                         monitor.frames_observed = 0u;
                                                         monitor.sample_every_n_frames = sample_every_n_frames;
                                                         monitor.watch_view_handle = watch_view_handle;
                                                         monitor.signal = signal;
                                                         monitor.prefer_clone = prefer_clone;
                                                         monitor.saw_hdr_frame = false;
                                                         monitor.baseline_shader_hashes = std::move(baseline_shaders);
                                                         monitor.reported_shader_hashes.clear();
                                                         monitor.pending_shader_hashes.clear();
                                                         monitor.last_swapchain_format = reshade::api::format::unknown;
                                                         monitor.last_swapchain_width = 0u;
                                                         monitor.last_swapchain_height = 0u;
                                                         monitor.events.clear();
                                                         device_data->anomaly_monitor_active.store(true, std::memory_order_relaxed);
                                                         return devkit_anomaly_monitor::internal::BuildStatusPayload(device_index, monitor);
                                                       },
                                                       .stop = [](uint32_t device_index) {
                                                         std::shared_lock list_lock(device_data_list_mutex);
                                                         if (device_index >= device_data_list.size()) {
                                                           throw std::runtime_error(std::format("Device #{} is not available.", device_index));
                                                         }
                                                         auto* device_data = device_data_list[device_index];
                                                         auto& monitor = device_data->anomaly_monitor;
                                                         std::unique_lock monitor_lock(monitor.mutex);
                                                         monitor.active = false;
                                                         device_data->anomaly_monitor_active.store(false, std::memory_order_relaxed);
                                                         return devkit_anomaly_monitor::internal::BuildStatusPayload(device_index, monitor);
                                                       },
                                                       .clear = [](uint32_t device_index) {
                                                         std::shared_lock list_lock(device_data_list_mutex);
                                                         if (device_index >= device_data_list.size()) {
                                                           throw std::runtime_error(std::format("Device #{} is not available.", device_index));
                                                         }
                                                         auto* device_data = device_data_list[device_index];
                                                         auto& monitor = device_data->anomaly_monitor;
                                                         std::unique_lock monitor_lock(monitor.mutex);
                                                         monitor.saw_hdr_frame = false;
                                                         monitor.reported_shader_hashes.clear();
                                                         monitor.pending_shader_hashes.clear();
                                                         monitor.events.clear();
                                                         return devkit_anomaly_monitor::internal::BuildStatusPayload(device_index, monitor);
                                                       },
                                                       .status = [](uint32_t device_index) {
                                                         std::shared_lock list_lock(device_data_list_mutex);
                                                         if (device_index >= device_data_list.size()) {
                                                           throw std::runtime_error(std::format("Device #{} is not available.", device_index));
                                                         }
                                                         auto* device_data = device_data_list[device_index];
                                                         auto& monitor = device_data->anomaly_monitor;
                                                         std::shared_lock monitor_lock(monitor.mutex);
                                                         return devkit_anomaly_monitor::internal::BuildStatusPayload(device_index, monitor);
                                                       },
                                                   }; },
      .build_split_screen_tool_context = []() { return devkit_split_screen::ToolContext{
                                                    .resolve_device_index = BuildResolveDeviceIndexCallback(false),
                                                    .update_split_screen = [](
                                                                               uint32_t device_index,
                                                                               std::optional<bool> enabled,
                                                                               std::optional<float> position,
                                                                               bool capture_baseline,
                                                                               bool clear_baseline) {
                                                      std::shared_lock list_lock(device_data_list_mutex);
                                                      if (device_index >= device_data_list.size()) {
                                                        throw std::runtime_error(std::format("Device #{} is not available.", device_index));
                                                      }
                                                      auto* device_data = device_data_list[device_index];
                                                      if (device_data->is_display_proxy) {
                                                        throw std::runtime_error("Split-screen wipe needs the game's device, not the Display Proxy's.");
                                                      }

                                                      auto& split = device_data->split_screen;
                                                      std::unique_lock split_lock(split.mutex);
                                                      if (clear_baseline) {
                                                        split.clear_requested = true;
                                                        split.capture_requested = false;
                                                        if (!enabled.has_value()) {
                                                          split.enabled = false;
                                                        }
                                                      }
                                                      if (capture_baseline) {
                                                        split.capture_requested = true;
                                                        split.clear_requested = false;
                                                      }
                                                      if (position.has_value()) {
                                                        split.position = std::clamp(position.value(), 0.0f, 1.0f);
                                                      }
                                                      if (enabled.has_value()) {
                                                        split.enabled = enabled.value();
                                                      }
                                                      return json{
                                                          {"deviceIndex", device_index},
                                                          {"enabled", split.enabled},
                                                          {"position", split.position},
                                                          {"captureRequested", split.capture_requested},
                                                          {"clearRequested", split.clear_requested},
                                                          {"hasBaseline", split.baseline_texture.handle != 0u},
                                                          {"baselineWidth", split.baseline_width},
                                                          {"baselineHeight", split.baseline_height},
                                                          {"baselineFormat", StreamToString(split.baseline_format)},
                                                      };
                                                    },
                                                }; },
      .set_tools_path = devkit_tools_path::SetToolsPath,
      .wait_for_capture_key = [](uint32_t virtual_key, std::chrono::seconds timeout) {
        uint32_t presses_before = 0u;
        {
          std::unique_lock key_lock(capture_key_state.mutex);
          // Up to four MCP connections can call at once; one armed key keeps a press from serving two captures.
          if (capture_key_state.armed_key != 0u) {
            throw std::runtime_error("Another Devkit tool call is already waiting for a key press; try again after it ends.");
          }
          capture_key_state.armed_key = virtual_key;
          presses_before = capture_key_state.presses;
        }
        // Polled on the MCP connection thread; OnReShadePresent counts presses of the armed key once per frame.
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        bool pressed = false;
        while (!pressed && std::chrono::steady_clock::now() < deadline && !devkit_mcp_session.stop_requested.load()) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
          std::shared_lock key_lock(capture_key_state.mutex);
          pressed = (capture_key_state.presses != presses_before);
        }
        std::unique_lock key_lock(capture_key_state.mutex);
        capture_key_state.armed_key = 0u;
        return pressed;
      },
      .is_stopping = []() { return devkit_mcp_session.stop_requested.load(); },
  };
  devkit_mcp_runtime::RegisterTools(server, context);
}

void EnsureDevkitMcpServerStarted() {
  devkit_mcp_server_session::EnsureStarted(
      devkit_mcp_session,
      RegisterDevkitMcpTools,
      []() { return NarrowAscii(devkit_mcp_session.server.GetPipeName()); });
}

// Starts recording a snapshot of the device's next frame. Called between two frames: by the device's present for a
// queued snapshot, and by a watch's frame end for withSnapshot.
uint64_t StartSnapshotFrame(DeviceData* device_data) {
  std::unique_lock lock(device_data->mutex);
  device_data->draw_details_list.clear();
  device_data->draw_detail_indexes_by_cmd_list.clear();
  device_data->resource_usage_by_handle.clear();
  device_data->snapshot_rows.clear();
  device_data->snapshot_row_layout_key = 0u;
  ++device_data->snapshot_rows_generation;
  device_data->snapshot_rows_valid = false;
  device_data->snapshot_id = ++snapshots_started;
  device_data->gl_program_uniforms.clear();
  device_data->snapshot_mapped_constant_buffer_bytes.clear();
  snapshot_submission_counter.store(0u, std::memory_order_relaxed);
  snapshot_device = device_data->device;
  return device_data->snapshot_id;
}

void OnInitDevice(reshade::api::device* device) {
  // The Display Proxy's D3D11 device (a RenoDX proxy mod or the Devkit's Device Proxy) is not a game device. It is listed
  // after the game's device as a measure-only device, so that the final HDR10 output it presents can be measured. Its
  // device is not yet known to IsProxyDevice while D3D11CreateDevice runs, hence IsCreatingProxyDevice.
  const bool is_display_proxy = renodx::utils::device_proxy::IsCreatingProxyDevice()
                                || renodx::utils::device_proxy::IsProxyDevice(device);

  const auto device_api = device->get_api();
  // Other devices a D3D9 game creates next to its own (video decoders, overlays) stay unlisted.
  if (!is_display_proxy) {
    if (devkit_primary_device_api.load(std::memory_order_acquire)
            == static_cast<uint32_t>(reshade::api::device_api::d3d9)
        && device_api != reshade::api::device_api::d3d9) {
      return;
    }
    if (device_api != reshade::api::device_api::d3d9) {
      std::shared_lock list_lock(device_data_list_mutex);
      for (auto* existing_device_data : device_data_list) {
        if (existing_device_data == nullptr || existing_device_data->device == nullptr) continue;
        if (existing_device_data->device->get_api() == reshade::api::device_api::d3d9) {
          return;
        }
      }
    }
  }

  auto* device_data = renodx::utils::data::Create<DeviceData>(device);
  std::unique_lock lock(device_data_list_mutex);
  device_data->device = device;
  device_data->is_display_proxy = is_display_proxy;
  device_data_list.emplace_back(device_data);
  if (is_display_proxy) return;

  if (upgrade_rules_launch_state == UpgradeRulesLaunchState::APPLIED) {
    if (renodx::utils::resource::upgrade::shared.IsEventHandler()) {
      if (!renodx::utils::resource::upgrade::SetUpgradeInfos(device, launch_upgrade_rules)) {
        reshade::log::message(
            reshade::log::level::error,
            "devkit: upgrade rules not applied: no resource upgrade data on this device.");
      }
    } else {
      // A mod loaded after the Devkit took the upgrade handlers; its device data and rule list are not ours to replace.
      upgrade_rules_launch_state = UpgradeRulesLaunchState::MOD_OWNS_UPGRADES;
      std::error_code marker_error;
      std::filesystem::remove(GetUpgradeRulesLaunchMarkerPath(), marker_error);
      reshade::log::message(
          reshade::log::level::warning,
          "devkit: upgrade rules not applied: a RenoDX mod loaded after the Devkit owns resource upgrades.");
    }
  }

  uint32_t unknown_api = 0u;
  devkit_primary_device_api.compare_exchange_strong(
      unknown_api,
      static_cast<uint32_t>(device_api),
      std::memory_order_acq_rel,
      std::memory_order_acquire);
  device_data->is_d3d9_ex = renodx::utils::device::IsD3D9ExDevice(device);
  if (device_api == reshade::api::device_api::d3d9) {
    D3DDEVICE_CREATION_PARAMETERS creation_parameters = {};
    if (SUCCEEDED(reinterpret_cast<IDirect3DDevice9*>(static_cast<uintptr_t>(device->get_native()))
                      ->GetCreationParameters(&creation_parameters))) {
      device_data->is_d3d9_pure_device = (creation_parameters.BehaviorFlags & D3DCREATE_PUREDEVICE) != 0u;
    }
    if (device_data->is_d3d9_pure_device) {
      reshade::log::message(
          reshade::log::level::warning,
          "devkit: D3D9 device created with D3DCREATE_PUREDEVICE: snapshots still read its state; a state read that fails leaves its field out.");
    }
  }
  device_data->watch_region_watcher.begin_linked_snapshot = [device_data]() -> std::optional<uint64_t> {
    if (snapshot_queued_device != nullptr) return std::nullopt;
    // The previous snapshot's Vulkan constant copies are read back in finish_present, after this call: starting now
    // would clear the draws they belong to.
    {
      std::shared_lock lock(device_data->mutex);
      if (device_data->constant_buffer_readback.has_value()) return std::nullopt;
    }
    // Claimed first, so a snapshot started meanwhile from the overlay or MCP cannot interleave with this one.
    reshade::api::device* no_snapshot = nullptr;
    if (!snapshot_device.compare_exchange_strong(no_snapshot, device_data->device)) return std::nullopt;
    return StartSnapshotFrame(device_data);
  };
  // The watch hooks run before the snapshot numbers the command, so the snapshot's next number is the command's.
  device_data->watch_region_watcher.peek_snapshot_command =
      [device](reshade::api::command_list* cmd_list) -> std::optional<devkit_watch_region::SnapshotCommandKey> {
    if (snapshot_device != device || cmd_list->get_device() != device) return std::nullopt;
    const auto* command_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
    if (command_list_data == nullptr) return std::nullopt;
    return devkit_watch_region::SnapshotCommandKey{
        .cmd_list_handle = reinterpret_cast<uint64_t>(cmd_list),
        .cmd_list_draw_index = command_list_data->draw_counter,
        .cmd_list_recording = command_list_data->recording,
    };
  };

  if (g_device_proxy_dx9ex_bootstrap_pending && device->get_api() == reshade::api::device_api::d3d9) {
    const bool shared_proxy_was_active = IsSharedDeviceProxyActive();
    const bool shared_proxy_was_requested =
        renodx::utils::device_proxy::shared.data != nullptr
        && renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed);
    const bool shared_proxy_remove_was_pending =
        renodx::utils::device_proxy::shared.data != nullptr
        && renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed);
    g_device_proxy_dx9ex_bootstrap_pending = false;

    if (IsDevkitDeviceProxyModeEnabled() && !shared_proxy_was_requested) {
      renodx::utils::device_proxy::SetProxyEnabled(false);
      renodx::utils::device_proxy::SetProxyRemovePending(false);
    } else if (shared_proxy_was_requested) {
      renodx::utils::device_proxy::SetProxyRemovePending(false);
      renodx::utils::device_proxy::SetProxyEnabled(true);
    }

    std::stringstream s;
    s << "devkit::OnInitDevice(Force DX9Ex bootstrap "
      << (device_data->is_d3d9_ex ? "succeeded" : "did not upgrade")
      << ", device=" << PRINT_PTR(reinterpret_cast<uintptr_t>(device))
      << ", shared_dx9ex_requested=" << (renodx::utils::device_upgrade::shared.data != nullptr && renodx::utils::device_upgrade::shared.data->dx9ex_upgrade_requested.load(std::memory_order_relaxed) ? "true" : "false")
      << ", shared_dx9ex_applied=" << (renodx::utils::device_upgrade::shared.data != nullptr && renodx::utils::device_upgrade::shared.data->dx9ex_upgrade_applied.load(std::memory_order_relaxed) ? "true" : "false")
      << ", shared_proxy_was_requested=" << (shared_proxy_was_requested ? "true" : "false")
      << ", shared_proxy_was_active=" << (shared_proxy_was_active ? "true" : "false")
      << ", shared_proxy_remove_was_pending=" << (shared_proxy_remove_was_pending ? "true" : "false")
      << ", shared_proxy_active=" << (IsSharedDeviceProxyActive() ? "true" : "false")
      << ", devkit_proxy_mode=" << GetDeviceProxyModeText(setting_device_proxy_mode)
      << ")";
    reshade::log::message(
        device_data->is_d3d9_ex ? reshade::log::level::info : reshade::log::level::warning,
        s.str().c_str());
  }
}

void OnDestroyDevice(reshade::api::device* device) {
  renodx::utils::shader::DrainDeferredReplacementPipelines(device, true);
  if (snapshot_device == device) {
    snapshot_device = nullptr;
  }
  if (snapshot_queued_device == device) {
    snapshot_queued_device = nullptr;
  }
  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;
  devkit_watch_region::Shutdown(&device_data->watch_region_watcher, device);
  devkit_gpu_timing::Shutdown(&device_data->gpu_timing_timer, device);
  device_data->anomaly_monitor_active.store(false, std::memory_order_relaxed);
  {
    std::unique_lock monitor_lock(device_data->anomaly_monitor.mutex);
    device_data->anomaly_monitor.active = false;
  }
  reshade::api::resource split_screen_baseline = {0u};
  {
    std::unique_lock split_lock(device_data->split_screen.mutex);
    split_screen_baseline = std::exchange(device_data->split_screen.baseline_texture, {0u});
    device_data->split_screen.baseline_width = 0u;
    device_data->split_screen.baseline_height = 0u;
    device_data->split_screen.baseline_format = reshade::api::format::unknown;
    device_data->split_screen.enabled = false;
    device_data->split_screen.capture_requested = false;
    device_data->split_screen.clear_requested = false;
  }
  if (split_screen_baseline.handle != 0u) {
    device->destroy_resource(split_screen_baseline);
  }
  std::optional<DeviceData::ConstantBufferReadback> pending_readback = std::nullopt;
  {
    std::unique_lock lock(device_data->mutex);
    pending_readback = std::exchange(device_data->constant_buffer_readback, std::nullopt);
  }
  if (pending_readback.has_value()) {
    device->destroy_resource(pending_readback->readback_buffer);
  }
  if (!device_data->is_display_proxy && GetSelectedDeviceData() == device_data) {
    DestroyDeviceProxyOutputWindow();
  }
  std::unique_lock list_lock(device_data_list_mutex);
  std::erase(device_data_list, device_data);
  if (device_data_list.empty()) {
    devkit_primary_device_api.store(0u, std::memory_order_release);
  }
  // Requests still waiting for a present of this device fail now rather than at their 15 s timeout, so the MCP server
  // stops promptly when ReShade unloads the add-ons after the last device (AddonUninit joins the connection threads).
  const auto fail_pending_requests = [](auto* requests) {
    for (const auto& request : *requests) {
      {
        std::scoped_lock request_lock(request->mutex);
        if (request->completed) continue;
        request->result = ToolResult{
            .text = "The device was destroyed before the request could be processed.",
            .structured_content = devkit_resource_analysis::json{{"error", "The device was destroyed before the request could be processed."}},
            .is_error = true,
        };
        request->completed = true;
      }
      request->cv.notify_all();
    }
    requests->clear();
  };
  // The lock ends before Delete frees device_data, which holds the mutex.
  {
    std::unique_lock device_lock(device_data->mutex);
    fail_pending_requests(&device_data->pending_resource_analysis_requests);
    fail_pending_requests(&device_data->pending_frame_end_resource_analysis_requests);
    // The device is idle when it is destroyed, so the Vulkan frame-end copies can be freed here.
    for (const auto& request : device_data->pending_vulkan_frame_end_analyses) {
      if (request->frame_end_copy.handle != 0u) {
        device->destroy_resource(request->frame_end_copy);
      }
      if (request->diff_frame_end_copy_b.handle != 0u) {
        device->destroy_resource(request->diff_frame_end_copy_b);
      }
    }
    fail_pending_requests(&device_data->pending_vulkan_frame_end_analyses);
    fail_pending_requests(&device_data->pending_live_shader_requests);
  }
  renodx::utils::data::Delete<DeviceData>(device);
}

#if RESHADE_API_VERSION >= 17
bool OnCreateSwapchain(reshade::api::device_api device_api, reshade::api::swapchain_desc& desc, void* hwnd) {
#else
bool OnCreateSwapchain(reshade::api::swapchain_desc& desc, void* hwnd) {
  reshade::api::device_api device_api = reshade::api::device_api::d3d11;
#endif
  bool changed = false;
  const bool is_proxy_internal_swapchain =
      renodx::utils::device_proxy::IsCreatingProxyDevice()
      || renodx::utils::device_proxy::IsCreatingProxySwapchain();

  if (g_device_proxy_disable_flip_bootstrap_pending
      && renodx::utils::device::IsDirectX(device_api)
      && !is_proxy_internal_swapchain) {
    const auto old_present_mode = desc.present_mode;
    const auto old_present_flags = desc.present_flags;
    switch (desc.present_mode) {
      case static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL):
        desc.present_mode = static_cast<uint32_t>(DXGI_SWAP_EFFECT_SEQUENTIAL);
        break;
      case static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_DISCARD):
        desc.present_mode = static_cast<uint32_t>(DXGI_SWAP_EFFECT_DISCARD);
        break;
      default:
        break;
    }

    // Non-flip swapchains cannot use ALLOW_TEARING.
    if (!IsFlipSwapchainPresentMode(desc.present_mode)) {
      desc.present_flags &= ~DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    // FRAME_LATENCY_WAITABLE_OBJECT is only valid with FLIP_SEQUENTIAL.
    if (desc.present_mode != static_cast<uint32_t>(DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)) {
      desc.present_flags &= ~DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    }

    if (old_present_mode != desc.present_mode || old_present_flags != desc.present_flags) {
      changed = true;
      std::stringstream s;
      s << "devkit::OnCreateSwapchain(Force Disable Flip applied";
      s << ", api=" << static_cast<uint32_t>(device_api);
      s << ", mode: 0x" << std::hex << old_present_mode << " => 0x" << desc.present_mode << std::dec;
      s << ", flags: 0x" << std::hex << old_present_flags << " => 0x" << desc.present_flags << std::dec;
      s << ")";
      reshade::log::message(reshade::log::level::info, s.str().c_str());
    }
  }

  if (is_proxy_internal_swapchain) return changed;

  auto* tracked_hwnd = static_cast<HWND>(hwnd);
  {
    const std::unique_lock<std::shared_mutex> lock(pending_created_swapchain_mutex);
    if (tracked_hwnd != nullptr) {
      pending_created_swapchain_descs[tracked_hwnd] = desc;
    } else {
      pending_created_swapchain_fallback_desc = desc;
    }
  }

  return changed;
}

void CaptureSwapchainNativeState(
    reshade::api::swapchain* swapchain,
    DeviceData* device_data,
    bool refresh_output) {
  if (swapchain == nullptr || device_data == nullptr) return;
  auto* device = swapchain->get_device();
  if (device == nullptr) return;

  DeviceData::SwapchainNativeState state = {
      .swapchain_handle = reinterpret_cast<uint64_t>(swapchain),
      .hwnd = static_cast<HWND>(swapchain->get_hwnd()),
      .buffer_count = swapchain->get_back_buffer_count(),
      .reshade_color_space = swapchain->get_color_space(),
  };

  if (const auto back_buffer = swapchain->get_current_back_buffer(); back_buffer.handle != 0u) {
    const auto back_buffer_desc = device->get_resource_desc(back_buffer);
    state.width = back_buffer_desc.texture.width;
    state.height = back_buffer_desc.texture.height;
    state.format = back_buffer_desc.texture.format;
  }

  if (renodx::utils::device::IsDXGI(device) && swapchain->get_native() != 0u) {
    auto* native_unknown = reinterpret_cast<IUnknown*>(swapchain->get_native());
    Microsoft::WRL::ComPtr<IDXGISwapChain1> dxgi_swapchain1;
    if (SUCCEEDED(native_unknown->QueryInterface(IID_PPV_ARGS(&dxgi_swapchain1))) && dxgi_swapchain1 != nullptr) {
      DXGI_SWAP_CHAIN_DESC1 desc1 = {};
      if (SUCCEEDED(dxgi_swapchain1->GetDesc1(&desc1))) {
        state.width = desc1.Width;
        state.height = desc1.Height;
        state.buffer_count = desc1.BufferCount;
        state.dxgi_format = desc1.Format;
        state.dxgi_swap_effect = desc1.SwapEffect;
        state.flags = desc1.Flags;
        state.is_flip = IsFlipSwapchainPresentMode(static_cast<uint32_t>(desc1.SwapEffect));
      }

      // SpecialK / renodx::utils::swapchain::ChangeColorSpace records SetColorSpace1 via this private data GUID.
      static constexpr GUID SKID_SWAP_CHAIN_COLOR_SPACE =
          {0x18b57e4, 0x1493, 0x4953, {0xad, 0xf2, 0xde, 0x6d, 0x99, 0xcc, 0x5, 0xe5}};
      DXGI_COLOR_SPACE_TYPE tracked_dxgi_color_space = DXGI_COLOR_SPACE_CUSTOM;
      UINT data_size = sizeof(tracked_dxgi_color_space);
      if (SUCCEEDED(dxgi_swapchain1->GetPrivateData(SKID_SWAP_CHAIN_COLOR_SPACE, &data_size, &tracked_dxgi_color_space))
          && data_size == sizeof(tracked_dxgi_color_space)) {
        state.tracked_set_color_space = tracked_dxgi_color_space;
      }

      if (refresh_output) {
        state.cached_display = devkit_swapchain_info::QueryDxgiSwapchainOutputDesc1(dxgi_swapchain1.Get());
      }
    }
  }

  if (refresh_output && !state.cached_display.has_value() && state.hwnd != nullptr) {
    state.cached_display = devkit_swapchain_info::QueryDisplayHdrInfoForHwnd(state.hwnd);
  }

  const std::unique_lock lock(device_data->mutex);
  if (!refresh_output) {
    if (const auto existing = device_data->swapchain_native_states.find(swapchain);
        existing != device_data->swapchain_native_states.end()) {
      state.cached_display = existing->second.cached_display;
      state.last_output_refresh_present = existing->second.last_output_refresh_present;
    }
  } else {
    state.last_output_refresh_present = device_data->present_count;
  }
  if (!state.dxgi_swap_effect.has_value()) {
    if (const auto desc_it = device_data->swapchain_descs.find(swapchain);
        desc_it != device_data->swapchain_descs.end()) {
      state.flags = desc_it->second.present_flags;
      state.is_flip = IsFlipSwapchainPresentMode(desc_it->second.present_mode);
    }
  }
  device_data->swapchain_native_states[swapchain] = std::move(state);
  if (device_data->primary_telemetry_swapchain == nullptr) {
    device_data->primary_telemetry_swapchain = swapchain;
  }
}

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {
  auto* device = swapchain->get_device();
  if (renodx::utils::device_proxy::IsCreatingProxyDevice()
      || renodx::utils::device_proxy::IsCreatingProxySwapchain()
      || renodx::utils::device_proxy::IsProxyDevice(device)) {
    auto* hwnd = static_cast<HWND>(swapchain->get_hwnd());
    {
      const std::unique_lock<std::shared_mutex> lock(pending_created_swapchain_mutex);
      if (hwnd != nullptr) {
        pending_created_swapchain_descs.erase(hwnd);
      } else {
        pending_created_swapchain_fallback_desc.reset();
      }
    }
    auto* proxy_device_data = renodx::utils::data::Get<DeviceData>(device);
    if (proxy_device_data == nullptr || !proxy_device_data->is_display_proxy) return;

    std::vector<DeviceData::DisplayProxyBackBufferView> back_buffer_views;
    for (uint32_t index = 0u; index < swapchain->get_back_buffer_count(); ++index) {
      const auto back_buffer = swapchain->get_back_buffer(index);
      const auto back_buffer_desc = device->get_resource_desc(back_buffer);
      const reshade::api::resource_view_desc view_desc(reshade::api::format_to_default_typed(back_buffer_desc.texture.format));
      reshade::api::resource_view view = {0u};
      if (!device->create_resource_view(back_buffer, reshade::api::resource_usage::render_target, view_desc, &view)) {
        reshade::log::message(reshade::log::level::warning, "devkit::OnInitSwapchain(failed to create a view on a Display Proxy back buffer)");
        continue;
      }
      renodx::utils::resource::OnInitResourceView(device, back_buffer, reshade::api::resource_usage::render_target, view_desc, view);
      back_buffer_views.push_back({
          .view = view,
          .back_buffer = back_buffer,
          .back_buffer_desc = back_buffer_desc,
      });
    }
    {
      const std::unique_lock lock(proxy_device_data->mutex);
      proxy_device_data->display_proxy_back_buffer_views[swapchain] = std::move(back_buffer_views);
    }
    CaptureSwapchainNativeState(swapchain, proxy_device_data, true);
    return;
  }

  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;

  auto* hwnd = static_cast<HWND>(swapchain->get_hwnd());
  reshade::api::swapchain_desc tracked_desc = {};
  bool used_create_desc = false;
  {
    const std::unique_lock<std::shared_mutex> lock(pending_created_swapchain_mutex);
    if (hwnd != nullptr) {
      if (auto pair = pending_created_swapchain_descs.find(hwnd); pair != pending_created_swapchain_descs.end()) {
        tracked_desc = pair->second;
        pending_created_swapchain_descs.erase(pair);
        used_create_desc = true;
      }
    }
    if (!used_create_desc && pending_created_swapchain_fallback_desc.has_value()) {
      tracked_desc = pending_created_swapchain_fallback_desc.value();
      pending_created_swapchain_fallback_desc.reset();
      used_create_desc = true;
    }
  }

  if (!used_create_desc) {
    tracked_desc.back_buffer = device->get_resource_desc(swapchain->get_current_back_buffer());
    tracked_desc.back_buffer_count = swapchain->get_back_buffer_count();
  } else {
    // LOCAL (wolfensteintno): OpenGL can hand over a stale create desc from a helper window; trust the real back buffer size.
    const auto back_buffer_desc = device->get_resource_desc(swapchain->get_current_back_buffer());
    if (back_buffer_desc.texture.width != 0u && back_buffer_desc.texture.height != 0u) {
      tracked_desc.back_buffer.texture.width = back_buffer_desc.texture.width;
      tracked_desc.back_buffer.texture.height = back_buffer_desc.texture.height;
    }
  }

  const bool is_flip = IsFlipSwapchainPresentMode(tracked_desc.present_mode);
  {
    const std::unique_lock lock(device_data->mutex);
    device_data->swapchain_descs[swapchain] = tracked_desc;
    device_data->swapchain_windows[swapchain] = hwnd;
    if (!resize || device_data->primary_swapchain == nullptr || device_data->primary_swapchain == swapchain) {
      device_data->primary_swapchain = swapchain;
      device_data->primary_swapchain_desc = tracked_desc;
      device_data->primary_swapchain_hwnd = hwnd;
      device_data->primary_swapchain_is_flip = is_flip;
    }
  }
  CaptureSwapchainNativeState(swapchain, device_data, true);

  if (renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)
      && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed)
      && GetSelectedDeviceData() == device_data) {
    (void)UpdateDeviceProxyHwndOverride(device_data);
  }
}

void OnDestroySwapchain(reshade::api::swapchain* swapchain, bool resize) {
  auto* device = swapchain->get_device();
  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;

  if (device_data->is_display_proxy) {
    // Released before a resize too: DXGI ResizeBuffers fails while a view still references a back buffer.
    std::vector<DeviceData::DisplayProxyBackBufferView> back_buffer_views;
    {
      const std::unique_lock lock(device_data->mutex);
      if (auto pair = device_data->display_proxy_back_buffer_views.find(swapchain);
          pair != device_data->display_proxy_back_buffer_views.end()) {
        back_buffer_views = std::move(pair->second);
        device_data->display_proxy_back_buffer_views.erase(pair);
      }
      device_data->swapchain_native_states.erase(swapchain);
      if (!resize && device_data->primary_telemetry_swapchain == swapchain) {
        device_data->primary_telemetry_swapchain = nullptr;
      }
    }
    for (const auto& back_buffer_view : back_buffer_views) {
      renodx::utils::resource::OnDestroyResourceView(device, back_buffer_view.view);
      device->destroy_resource_view(back_buffer_view.view);
    }
    return;
  }
  if (renodx::utils::device_proxy::IsProxyDevice(device)) return;

  {
    const std::unique_lock<std::shared_mutex> lock(device_data->mutex);
    device_data->swapchain_descs.erase(swapchain);
    device_data->swapchain_windows.erase(swapchain);
    device_data->swapchain_native_states.erase(swapchain);
    if (!resize && device_data->primary_swapchain == swapchain) {
      device_data->primary_swapchain = nullptr;
      device_data->primary_swapchain_desc.reset();
      device_data->primary_swapchain_hwnd = nullptr;
      device_data->primary_swapchain_is_flip = false;
    }
    if (!resize && device_data->primary_telemetry_swapchain == swapchain) {
      device_data->primary_telemetry_swapchain = nullptr;
    }
  }

  if (renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)
      && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed)
      && GetSelectedDeviceData() == device_data) {
    (void)UpdateDeviceProxyHwndOverride(device_data);
  }
}

void OnInitCommandList(reshade::api::command_list* cmd_list) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnCommandListReset(&device_data->watch_region_watcher, cmd_list, false);
  devkit_gpu_timing::OnCommandListReset(&device_data->gpu_timing_timer, cmd_list, false);
  if (device_data->is_display_proxy) return;
  renodx::utils::data::Create<CommandListData>(cmd_list)->recording = ++command_list_recordings;
}

void OnDestroyCommandList(reshade::api::command_list* cmd_list) {
  auto* device = cmd_list->get_device();
  if (auto* device_data = renodx::utils::data::Get<DeviceData>(device); device_data != nullptr) {
    devkit_watch_region::OnCommandListReset(&device_data->watch_region_watcher, cmd_list, true);
    devkit_gpu_timing::OnCommandListReset(&device_data->gpu_timing_timer, cmd_list, true);
  }
  if (SupportsSnapshotSubmissionOrder(device->get_api())) {
    if (auto* device_data = renodx::utils::data::Get<DeviceData>(device);
        device_data != nullptr) {
      const std::unique_lock lock(device_data->mutex);
      device_data->draw_detail_indexes_by_cmd_list.erase(reinterpret_cast<uint64_t>(cmd_list));
    }
  }

  renodx::utils::data::Delete<CommandListData>(cmd_list);
}

void OnResetCommandList(reshade::api::command_list* cmd_list) {
  auto* device = cmd_list->get_device();
  if (auto* device_data = renodx::utils::data::Get<DeviceData>(device); device_data != nullptr) {
    devkit_watch_region::OnCommandListReset(&device_data->watch_region_watcher, cmd_list, false);
    devkit_gpu_timing::OnCommandListReset(&device_data->gpu_timing_timer, cmd_list, false);
  }
  if (SupportsSnapshotSubmissionOrder(device->get_api())) {
    if (auto* device_data = renodx::utils::data::Get<DeviceData>(device);
        device_data != nullptr) {
      const std::unique_lock lock(device_data->mutex);
      device_data->draw_detail_indexes_by_cmd_list.erase(reinterpret_cast<uint64_t>(cmd_list));
    }
  }

  auto* data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (data == nullptr) return;
  renodx::utils::data::Delete<CommandListData>(cmd_list);
  renodx::utils::data::Create<CommandListData>(cmd_list)->recording = ++command_list_recordings;
}

void OnInitPipelineTrackAddons(
    reshade::api::device* device,
    reshade::api::pipeline_layout layout,
    uint32_t subobject_count,
    const reshade::api::pipeline_subobject* subobjects,
    reshade::api::pipeline pipeline) {
  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr || data->is_display_proxy) return;
  if (data->has_synced_addon_shaders) return;
  // The present thread reassigns disk shaders and switches sources under this lock.
  const std::unique_lock lock(data->mutex);

  bool found_replacement = false;
  renodx::utils::shader::ForEachRuntimeReplacement(device, [&](uint32_t shader_hash, std::span<const uint8_t> bytecode) {
        auto* shader_details = data->GetShaderDetails(shader_hash);
        // The Devkit's own live files share the runtime map; they are not an add-on's replacement.
        if (shader_details->HasCompiledDiskShader()
            && shader_details->disk_shader->GetCompilationData().data() == bytecode.data()) return;
        found_replacement = true;
        shader_details->addon_shader = bytecode;
        if (shader_details->shader_source != ShaderDetails::ShaderSource::DISK_SHADER) {
          shader_details->shader_source = ShaderDetails::ShaderSource::ADDON_SHADER;
        }
      });
  if (found_replacement) {
    data->has_synced_addon_shaders = true;
  }
}

void OnInitPipeline(
    reshade::api::device* device,
    reshade::api::pipeline_layout layout,
    uint32_t subobject_count,
    const reshade::api::pipeline_subobject* subobjects,
    reshade::api::pipeline pipeline) {
  if (pipeline.handle == 0u) return;

  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr || data->is_display_proxy) return;
  const std::unique_lock lock(data->mutex);

  // Blend states are recorded whatever the layout: D3D12 pipeline states whose root signature is embedded in the shader
  // are created with a null layout. OnDestroyPipeline erases the entry either way.
  for (const auto& subobject : std::span<const reshade::api::pipeline_subobject>(subobjects, subobject_count)) {
    if (subobject.type == reshade::api::pipeline_subobject_type::blend_state) {
      const auto* blend_desc = reinterpret_cast<const reshade::api::blend_desc*>(subobject.data);
      data->pipeline_blends[pipeline.handle] = *blend_desc;
    }
  }

  // Live-pipeline tracking still skips null-layout pipelines, as it did before blend states were recorded for them.
  if (layout.handle == 0u) return;
  data->live_pipelines.emplace(pipeline.handle);
}

void OnDestroyPipeline(
    reshade::api::device* device,
    reshade::api::pipeline pipeline) {
  if (pipeline.handle == 0u) return;
  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;
  const std::unique_lock lock(data->mutex);
  data->live_pipelines.erase(pipeline.handle);
  data->pipeline_blends.erase(pipeline.handle);
}

void OnBindPipeline(
    reshade::api::command_list* cmd_list,
    reshade::api::pipeline_stage stage,
    reshade::api::pipeline pipeline) {
  if (cmd_list->get_device() != snapshot_device) return;

  auto* cmd_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (cmd_list_data == nullptr) return;
  // auto& details = cmd_list_data->GetCurrentDrawDetails();

  // PipelineBindDetails bind_details = {
  //     .pipeline = pipeline,
  //     .pipeline_stage = stage,
  // };

  auto* device = cmd_list->get_device();

  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;

  std::vector<renodx::utils::pipeline::PipelineShaderHashEntry> shader_details;
  renodx::utils::pipeline::GetPipelineInfo(pipeline, [&](const auto& info) {
    shader_details.assign(info.shader_details.begin(), info.shader_details.end());
  });
  std::unique_lock lock(device_data->mutex);

  std::set<uint32_t> added_shaders;
  for (const auto& identity : shader_details) {
    if (!renodx::utils::bitwise::HasFlag(stage, identity.stage)) continue;

    const auto shader_hash = identity.shader_hash;
    if (shader_hash == 0u) continue;

    auto [it, inserted] = added_shaders.emplace(shader_hash);
    if (!inserted) continue;

    auto* shader_details = device_data->GetShaderDetails(shader_hash);
    if (static_cast<uint32_t>(shader_details->shader_type) != 0u) continue;
    if (!shader_details->program_version.has_value()) {
      if (shader_details->shader_data.empty()) {
        try {
          auto shader_data = renodx::utils::shader::GetShaderData(pipeline, shader_hash);
          if (!shader_data.has_value()) {
            throw std::runtime_error("Failed to get shader data");
          }
          shader_details->shader_data = shader_data.value();
        } catch (const std::exception& e) {
          reshade::log::message(reshade::log::level::error, e.what());
        }
      }
      if (renodx::utils::device::IsDirectX(device)) {
        try {
          shader_details->program_version = renodx::utils::shader::compiler::directx::DecodeShaderVersion(shader_details->shader_data);
        } catch (const std::exception& e) {
          reshade::log::message(reshade::log::level::error, e.what());
        }
      } else if (device->get_api() == reshade::api::device_api::opengl) {
        // noop
      }
    }

    if (shader_details->program_version.has_value()) {
      shader_details->shader_type = identity.stage;
      switch (shader_details->program_version->GetKind()) {
        case D3D11_SHVER_VERTEX_SHADER:
          shader_details->shader_type = reshade::api::pipeline_stage::vertex_shader;
          break;
        case D3D11_SHVER_PIXEL_SHADER:
          shader_details->shader_type = reshade::api::pipeline_stage::pixel_shader;
          break;
        case D3D11_SHVER_COMPUTE_SHADER:
          shader_details->shader_type = reshade::api::pipeline_stage::compute_shader;
          break;
        default:
          break;
      }
    } else {
      shader_details->shader_type = identity.stage;
    }
  }

  auto pair = device_data->pipeline_blends.find(pipeline.handle);
  if (pair != device_data->pipeline_blends.end()) {
    auto& blend_desc = pair->second;
    cmd_list_data->blend_desc = blend_desc;
  } else if (renodx::utils::bitwise::HasFlag(stage, reshade::api::pipeline_stage::output_merger)) {
    if (pipeline.handle == 0u) {
      // D3D10/11 OMSetBlendState(nullptr) and ClearState (bound as stage 'all') restore the default state, in which
      // blending is off; keeping the previous state would report the next draws as blended.
      cmd_list_data->blend_desc = reshade::api::blend_desc{};
    } else {
      // A pipeline whose blend state was never recorded (created before the Devkit loaded, or without a blend
      // subobject): its state is unknown, not the previous pipeline's.
      cmd_list_data->blend_desc = std::nullopt;
    }
  }
}

void NotifyWatchRegionWrite(
    reshade::api::command_list* cmd_list,
    devkit_watch_region::WriterKind kind,
    const devkit_watch_region::WrittenTarget& target) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnResourceWrite(&device_data->watch_region_watcher, cmd_list, kind, target);
}

void RecordSnapshotCopyOrResolve(
    reshade::api::command_list* cmd_list,
    DrawDetails::DrawMethods draw_method,
    reshade::api::resource source,
    reshade::api::resource dest,
    const char* foreign_message) {
  reshade::api::device* active_snapshot_device = snapshot_device;
  if (active_snapshot_device == nullptr) return;

  auto* device = cmd_list->get_device();

  if (device == active_snapshot_device) {
    DrawDetails draw_details = {
        .draw_method = draw_method,
        .timestamp = std::chrono::system_clock::now(),
        .cmd_list_handle = reinterpret_cast<uint64_t>(cmd_list),
        .copy_source = source,
        .copy_destination = dest,
    };
    if (auto* command_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
        command_list_data != nullptr) {
      draw_details.cmd_list_draw_index = command_list_data->draw_counter++;
      draw_details.cmd_list_recording = command_list_data->recording;
    }

    auto* device_data = renodx::utils::data::Get<DeviceData>(device);
    if (device_data == nullptr) return;
    std::unique_lock lock(device_data->mutex);
    if (snapshot_trace_with_snapshot) {
      reshade::log::message(reshade::log::level::debug, std::format("Snapshot #{}", device_data->draw_details_list.size()).c_str());
    }
    const auto draw_index = device_data->draw_details_list.size();
    device_data->draw_details_list.push_back(std::move(draw_details));
    if (SupportsSnapshotSubmissionOrder(device->get_api()) && device_data->draw_details_list.back().cmd_list_handle != 0u) {
      device_data->draw_detail_indexes_by_cmd_list[device_data->draw_details_list.back().cmd_list_handle].push_back(draw_index);
    }
    device_data->snapshot_rows_valid = false;
  } else {
    reshade::log::message(reshade::log::level::debug, foreign_message);
  }
}

bool OnCopyResource(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    reshade::api::resource dest) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::COPY, {.resource = dest});
  RecordSnapshotCopyOrResolve(cmd_list, DrawDetails::DrawMethods::COPY, source, dest, "Foreign Copy.");
  return false;
}

bool OnCopyTextureRegion(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint32_t source_subresource,
    const reshade::api::subresource_box* source_box,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    const reshade::api::subresource_box* dest_box,
    reshade::api::filter_mode filter) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::COPY, {.resource = dest, .subresource = dest_subresource});
  RecordSnapshotCopyOrResolve(cmd_list, DrawDetails::DrawMethods::COPY, source, dest, "Foreign Copy.");
  return false;
}

// OpenGL texture uploads from a bound pixel unpack buffer (glTexSubImage* with a buffer bound), reported as updates like the
// same upload without a buffer. Only OpenGL is forwarded: D3D12 and Vulkan buffer-to-texture copies are not measured by the
// watch (the snapshot draw list does not record them either).
bool OnCopyBufferToTexture(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint64_t source_offset,
    uint32_t row_length,
    uint32_t slice_height,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    const reshade::api::subresource_box* dest_box) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::opengl) {
    NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::UPDATE, {.resource = dest, .subresource = dest_subresource});
  }
  return false;
}

bool OnResolveTextureRegion(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint32_t source_subresource,
    const reshade::api::subresource_box* source_box,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    uint32_t dest_x,
    uint32_t dest_y,
    uint32_t dest_z,
    reshade::api::format format) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::RESOLVE, {.resource = dest, .subresource = dest_subresource});
  RecordSnapshotCopyOrResolve(cmd_list, DrawDetails::DrawMethods::RESOLVE, source, dest, "Foreign Resolve.");
  return false;
}

// On D3D11, UpdateSubresource on the immediate context raises the device-level event, not update_texture_region_command.
bool OnUpdateTextureRegion(
    reshade::api::device* device,
    const reshade::api::subresource_data& data,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    const reshade::api::subresource_box* dest_box) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return false;
  devkit_watch_region::OnResourceWrite(&device_data->watch_region_watcher, nullptr, devkit_watch_region::WriterKind::UPDATE, {.resource = dest, .subresource = dest_subresource});
  return false;
}

bool OnClearRenderTargetView(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view rtv,
    const float color[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::CLEAR, {.view = rtv, .state = reshade::api::resource_usage::render_target});
  return false;
}

bool OnClearUnorderedAccessViewUint(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view uav,
    const uint32_t values[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::CLEAR, {.view = uav, .state = reshade::api::resource_usage::unordered_access});
  return false;
}

bool OnClearUnorderedAccessViewFloat(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view uav,
    const float values[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  NotifyWatchRegionWrite(cmd_list, devkit_watch_region::WriterKind::CLEAR, {.view = uav, .state = reshade::api::resource_usage::unordered_access});
  return false;
}

void OnDestroyResource(reshade::api::device* device, reshade::api::resource resource) {
  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;
  devkit_watch_region::OnResourceDestroyed(&data->watch_region_watcher, resource);
  const std::unique_lock lock(data->mutex);
  // A D3D12 resource handle is its address, which a new buffer can reuse during the snapshot (in a later recording, unless
  // the game releases a buffer a recorded list still uses).
  auto& mapped_bytes = data->snapshot_mapped_constant_buffer_bytes;
  mapped_bytes.erase(
      mapped_bytes.lower_bound({resource.handle, 0u, 0u, 0u}),
      mapped_bytes.lower_bound({resource.handle + 1u, 0u, 0u, 0u}));
  auto pair = data->preview_srvs.find(resource.handle);
  if (pair == data->preview_srvs.end()) return;
  auto srvs = pair->second;
  for (const auto& [format, srv] : srvs) {
    if (srv.handle != 0u) {
      device->destroy_resource_view(srv);
    }
  }
  data->preview_srvs.erase(pair);
}

void OnBeginRenderPass(
    reshade::api::command_list* cmd_list,
    uint32_t count,
    const reshade::api::render_pass_render_target_desc* rts,
    const reshade::api::render_pass_depth_stencil_desc* ds) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnBeginRenderPass(&device_data->watch_region_watcher, cmd_list, {rts, count});
  devkit_gpu_timing::OnBeginRenderPass(&device_data->gpu_timing_timer, cmd_list, {rts, count});
}

void OnEndRenderPass(reshade::api::command_list* cmd_list) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnEndRenderPass(&device_data->watch_region_watcher, cmd_list);
  devkit_gpu_timing::OnEndRenderPass(&device_data->gpu_timing_timer, cmd_list);
}

void OnBarrier(
    reshade::api::command_list* cmd_list,
    uint32_t count,
    const reshade::api::resource* resources,
    const reshade::api::resource_usage* old_states,
    const reshade::api::resource_usage* new_states) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnBarrier(&device_data->watch_region_watcher, cmd_list, {resources, count}, {new_states, count});
}

void OnExecuteSecondaryCommandList(reshade::api::command_list* cmd_list, reshade::api::command_list* secondary_cmd_list) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnExecuteSecondaryCommandList(&device_data->watch_region_watcher, cmd_list, secondary_cmd_list);
  devkit_gpu_timing::OnExecuteSecondaryCommandList(&device_data->gpu_timing_timer, cmd_list, secondary_cmd_list);
}

// Pushes are only recorded while a snapshot runs, so values kept from an earlier snapshot may have changed unseen.
void DropPushConstantsOfEarlierSnapshots(CommandListData* data) {
  const auto latest_snapshot_id = snapshots_started.load();
  if (data->push_constants_snapshot_id == latest_snapshot_id) return;
  data->push_constants.clear();
  data->push_constants_snapshot_id = latest_snapshot_id;
}

void OnPushConstants(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t layout_param,
    uint32_t first,
    uint32_t count,
    const void* values) {
  if (cmd_list->get_device() != snapshot_device) return;
  auto* data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (data == nullptr) return;
  DropPushConstantsOfEarlierSnapshots(data);

  // OpenGL addresses uniforms by location * 4, so a stray large location must not allocate without bound.
  constexpr uint64_t MAX_PUSH_CONSTANT_VALUES = 65536u;
  if (count == 0u || static_cast<uint64_t>(first) + count > MAX_PUSH_CONSTANT_VALUES) return;

  // The hook runs on the thread that made the glUniform* call, after it, with that context current.
  int gl_program = 0;
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::opengl) {
    namespace gl_enum = renodx::addons::devkit::mcp::watch_region::gl_enum;
    const auto* gl = renodx::addons::devkit::mcp::watch_region::GetOpenGLFunctions();
    if (gl != nullptr && gl->get_current_context() != nullptr) {
      gl->get_integerv(gl_enum::CURRENT_PROGRAM, &gl_program);
    }
  }
  auto& pushed = data->push_constants[{layout.handle, layout_param, stages, static_cast<uint32_t>(gl_program)}];
  if (pushed.values.size() < first + count) {
    pushed.values.resize(first + count, 0u);
    pushed.written.resize(first + count, false);
  }
  std::copy_n(static_cast<const uint32_t*>(values), count, pushed.values.begin() + first);
  std::fill_n(pushed.written.begin() + first, count, true);
  pushed.first_written = std::min(pushed.first_written, first);
}

void OnPushDescriptors(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t layout_param,
    const reshade::api::descriptor_table_update& update) {
  if (cmd_list->get_device() != snapshot_device) return;
  auto* data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (data == nullptr) return;

  auto* device = cmd_list->get_device();
  const auto resolve_directx_slot = [=](reshade::api::descriptor_type type,
                                        uint32_t binding,
                                        uint32_t* dx_register_index,
                                        uint32_t* dx_register_space) {
    bool resolved = false;
    const bool found_layout =
        renodx::utils::pipeline_layout::GetPipelineLayoutData(
            layout,
            [&](const auto* layout_data) {
              if (layout_param >= layout_data->params.size()) return;
              const auto register_info = renodx::utils::pipeline_layout::FindDescriptorLocation(
                  layout_data->params[layout_param], device->get_api(),
                  {.binding = binding, .type = type}, 0u);
              if (register_info) {
                *dx_register_index = register_info->register_slot;
                *dx_register_space = register_info->register_space;
                resolved = true;
              }
            });
    if (!found_layout) {
      reshade::log::message(
          reshade::log::level::error,
          "Could not find pushed-descriptor pipeline layout.");
    }
    return resolved;
  };

  bool is_uav = false;
  switch (update.type) {
    case reshade::api::descriptor_type::sampler:
      return;
    case reshade::api::descriptor_type::unordered_access_view:
    case reshade::api::descriptor_type::buffer_unordered_access_view:
      is_uav = true;
      [[fallthrough]];
    case reshade::api::descriptor_type::shader_resource_view:
    case reshade::api::descriptor_type::buffer_shader_resource_view:
    case reshade::api::descriptor_type::sampler_with_resource_view:  {
      std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails>* destination = nullptr;

      if (renodx::utils::bitwise::HasFlag(stages, reshade::api::shader_stage::pixel)) {
        destination = (is_uav ? &data->pixel_uav_binds : &data->pixel_srv_binds);
      } else if (renodx::utils::bitwise::HasFlag(stages, reshade::api::shader_stage::compute)) {
        destination = (is_uav ? &data->compute_uav_binds : &data->compute_srv_binds);
      } else {
        return;
      }

      for (uint32_t i = 0; i < update.count; i++) {
        reshade::api::resource_view view = {0u};
        if (update.type == reshade::api::descriptor_type::sampler_with_resource_view) {
          view = static_cast<const reshade::api::sampler_with_resource_view*>(update.descriptors)[i].view;
        } else {
          view = static_cast<const reshade::api::resource_view*>(update.descriptors)[i];
        }

        uint32_t pair_a = 0;
        uint32_t pair_b = 0;
        switch (device->get_api()) {
          case reshade::api::device_api::d3d9:
          case reshade::api::device_api::d3d10:
          case reshade::api::device_api::d3d11:
          case reshade::api::device_api::d3d12:
            if (!resolve_directx_slot(
                    update.type,
                    update.binding + i,
                    &pair_a,
                    &pair_b)) {
              return;
            }
            break;
          case reshade::api::device_api::opengl:
          case reshade::api::device_api::vulkan:
            pair_a = update.binding;
            pair_b = update.array_offset + i;
            break;
          default:
            assert(false);
            return;
        }

        auto slot = std::pair<uint32_t, uint32_t>(pair_a, pair_b);

        // OpenGL view handles are (target << 40) | name and keep the target when a unit is unbound (name 0), for example
        // after glBindMultiTextureEXT(unit, GL_TEXTURE_2D, 0) or glBindTextures with null names.
        const bool unbound = (view.handle == 0u
                              || (device->get_api() == reshade::api::device_api::opengl && (view.handle & 0xFFFFFFFFu) == 0u));
        if (unbound) {
          destination->erase(slot);
        } else {
          auto detail_item = GetResourceViewDetails(view, device);
          (*destination)[slot] = detail_item;
        }
      }
      return;
    }

    case reshade::api::descriptor_type::constant_buffer: {
      // Constant buffers are kept per pixel and compute stage: D3D11 binds every stage's buffers through the same layout
      // parameter, so one map would let a vertex or compute bind overwrite the pixel shader's slot. A bind visible to
      // both (OpenGL binds uniform buffers for all stages) goes into both.
      const bool binds_pixel = renodx::utils::bitwise::HasFlag(stages, reshade::api::shader_stage::pixel);
      const bool binds_compute = renodx::utils::bitwise::HasFlag(stages, reshade::api::shader_stage::compute);
      if (!binds_pixel && !binds_compute) return;
      for (uint32_t i = 0; i < update.count; i++) {
        uint32_t pair_a = 0u;
        uint32_t pair_b = 0u;
        switch (device->get_api()) {
          case reshade::api::device_api::d3d9:
          case reshade::api::device_api::d3d10:
          case reshade::api::device_api::d3d11:
          case reshade::api::device_api::d3d12:
            if (!resolve_directx_slot(
                    update.type,
                    update.binding + i,
                    &pair_a,
                    &pair_b)) {
              return;
            }
            break;
          case reshade::api::device_api::opengl:
            pair_a = update.binding;
            pair_b = update.array_offset + i;
            break;
          case reshade::api::device_api::vulkan: {
            bool resolved = false;
            renodx::utils::pipeline_layout::GetPipelineLayoutData(layout, [&](const auto* layout_data) {
              if (layout_param >= layout_data->params.size()) return;
              if (const auto location = renodx::utils::pipeline_layout::FindDescriptorLocation(
                      layout_data->params[layout_param], device->get_api(), update, i);
                  location.has_value()) {
                pair_a = location->binding + location->array_offset;
                pair_b = layout_param;
                resolved = true;
              }
            });
            if (!resolved) return;
            break;
          }
          default:
            return;
        }
        const auto buffer_range =
            static_cast<const reshade::api::buffer_range*>(update.descriptors)[i];
        if (binds_pixel) {
          data->pixel_constants[{pair_a, pair_b}] = buffer_range;
        }
        if (binds_compute) {
          data->compute_constants[{pair_a, pair_b}] = buffer_range;
        }
      }
      return;
    }

    default:
      return;
  }
}

bool OnDraw(reshade::api::command_list* cmd_list, DrawDetails::DrawMethods draw_method) {
  bool bypass_draw = false;

  auto* device = cmd_list->get_device();

  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return false;

  // First, so that the stamp is as close to the draw as possible.
  devkit_gpu_timing::OnDrawOrDispatch(&device_data->gpu_timing_timer, cmd_list, draw_method == DrawDetails::DrawMethods::DISPATCH);
  devkit_watch_region::OnDrawOrDispatch(
      &device_data->watch_region_watcher,
      cmd_list,
      draw_method == DrawDetails::DrawMethods::DISPATCH);
  if (device_data->is_display_proxy) return false;

  struct BoundShader {
    reshade::api::pipeline_stage stage;
    uint32_t shader_hash;
  };
  struct BoundShaders {
    std::vector<BoundShader> shaders;
    std::vector<PipelineBindDetails> pipelines;
  };
  std::optional<BoundShaders> bound_shaders;
  const auto& get_bound_shaders = [&]() -> const BoundShaders& {
    if (bound_shaders.has_value()) return *bound_shaders;

    bound_shaders.emplace();
    renodx::utils::state::CommandListStateCache state_cache = std::nullopt;
    std::unordered_map<uint64_t, const renodx::utils::pipeline::PipelineInfo*> pipeline_infos;
    for (const auto stage : renodx::utils::pipeline::SHADER_STAGES) {
      if (draw_method == DrawDetails::DrawMethods::DISPATCH) {
        if (stage != reshade::api::pipeline_stage::compute_shader) continue;
      } else if (stage == reshade::api::pipeline_stage::compute_shader) {
        continue;
      }

      const auto pipeline = renodx::utils::state::GetBoundShaderPipeline(cmd_list, stage, &state_cache);
      if (pipeline.handle == 0u) {
#ifndef NDEBUG
        if (device == snapshot_device
            && (stage == reshade::api::pipeline_stage::vertex_shader
                || stage == reshade::api::pipeline_stage::pixel_shader)) {
          switch (device->get_api()) {
            case reshade::api::device_api::opengl:
              // sometimes opengl can call glEnd without having drawn anything
              break;
            case reshade::api::device_api::d3d9:
              // Pixel shaders on DX9 don't need Vertex shaders because of FVF
              if (stage == reshade::api::pipeline_stage::vertex_shader) continue;
            default:
              // Must have pixel shader
              assert(stage == reshade::api::pipeline_stage::pixel_shader);
              break;
          }
        }
#endif
        continue;
      }

      const auto [it, inserted] = pipeline_infos.try_emplace(pipeline.handle, nullptr);
      if (inserted) {
        renodx::utils::pipeline::GetPipelineInfo(pipeline, [&](const auto& info) {
          it->second = &info;
        });
      }
      const auto* info = it->second;
      if (info == nullptr) continue;

      uint32_t shader_hash = 0u;
      const auto index = renodx::utils::pipeline::GetShaderStageIndex(stage);
      if (info->shader_detail_index_ready) {
        if (const auto& detail_index = info->shader_detail_by_stage[index]; detail_index.has_value()) {
          shader_hash = info->shader_details[*detail_index].shader_hash;
        }
      } else {
        for (const auto& identity : info->shader_details) {
          if (identity.stage == stage) shader_hash = identity.shader_hash;
        }
      }
      if (shader_hash == 0u) continue;

      bound_shaders->shaders.push_back({.stage = stage, .shader_hash = shader_hash});
      if (std::ranges::any_of(bound_shaders->pipelines, [&](const auto& bind) { return bind.pipeline == pipeline; })) continue;

      auto& bind = bound_shaders->pipelines.emplace_back(PipelineBindDetails{
          .pipeline = pipeline,
          .pipeline_stage = stage,
      });
      for (const auto& identity : info->shader_details) {
        if (identity.shader_hash == 0u) continue;
        if (std::ranges::find(bind.shader_hashes, identity.shader_hash) == bind.shader_hashes.end()) {
          bind.shader_hashes.push_back(identity.shader_hash);
        }
        const bool replaced_on_create = std::ranges::find(info->replaced_shader_subobject_indexes, identity.subobject_index)
                                        != info->replaced_shader_subobject_indexes.end();
        const bool replaced_on_bind = info->details.initialized_replacement
                                      && info->details.replacement_pipeline.handle != 0u
                                      && renodx::utils::bitwise::HasFlag(info->details.replacement_stages, identity.stage);
        if ((replaced_on_create || replaced_on_bind)
            && std::ranges::find(bind.replaced_shader_hashes, identity.shader_hash) == bind.replaced_shader_hashes.end()) {
          bind.replaced_shader_hashes.push_back(identity.shader_hash);
        }
      }
    }
    return *bound_shaders;
  };

  if (device_data->shader_coverage_active.load(std::memory_order_relaxed)) {
    const auto& coverage_shaders = get_bound_shaders();
    auto& coverage = device_data->shader_coverage;
    // Most draws use no replaced shader: find that under the shared lock so recording threads do not serialize.
    const bool watched_shader_bound = [&] {
      std::shared_lock watched_lock(coverage.mutex);
      return std::ranges::any_of(coverage_shaders.shaders, [&](const auto& bound) {
        return coverage.watched.contains(bound.shader_hash);
      });
    }();
    if (watched_shader_bound) {
      std::unique_lock coverage_lock(coverage.mutex);
      for (const auto& [stage, shader_hash] : coverage_shaders.shaders) {
        if (!coverage.watched.contains(shader_hash)) continue;
        auto& entry = coverage.entries[shader_hash];
        if (entry.draws == 0u) {
          entry.first_frame = coverage.frame;
        }
        if (entry.draws == 0u || entry.last_frame != coverage.frame) {
          ++entry.frames_seen;
        }
        entry.last_frame = coverage.frame;
        ++entry.draws;
      }
    }
  }

  if (device_data->anomaly_monitor_active.load(std::memory_order_relaxed)) {
    const auto& monitor_shaders = get_bound_shaders();
    auto& monitor = device_data->anomaly_monitor;
    const bool has_unseen_shader = [&] {
      std::shared_lock monitor_lock(monitor.mutex);
      return std::ranges::any_of(monitor_shaders.shaders, [&](const auto& bound) {
        return !monitor.baseline_shader_hashes.contains(bound.shader_hash)
               && !monitor.reported_shader_hashes.contains(bound.shader_hash)
               && !monitor.pending_shader_hashes.contains(bound.shader_hash);
      });
    }();
    if (has_unseen_shader) {
      std::unique_lock monitor_lock(monitor.mutex);
      if (monitor.active) {
        for (const auto& [stage, shader_hash] : monitor_shaders.shaders) {
          (void)stage;
          if (!monitor.baseline_shader_hashes.contains(shader_hash)
              && !monitor.reported_shader_hashes.contains(shader_hash)) {
            monitor.pending_shader_hashes.insert(shader_hash);
          }
        }
      }
    }
  }

  if (device == snapshot_device) {

    auto* command_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
    if (command_list_data == nullptr) return false;
    DropPushConstantsOfEarlierSnapshots(command_list_data);
    DrawDetails draw_details = {};
    draw_details.timestamp = std::chrono::system_clock::now();
    draw_details.draw_method = draw_method;
    draw_details.cmd_list_handle = reinterpret_cast<uint64_t>(cmd_list);
    draw_details.cmd_list_draw_index = command_list_data->draw_counter++;
    draw_details.cmd_list_recording = command_list_data->recording;
    // draw_details.pipeline_binds = command_list_data->pipeline_binds;
    if (draw_method == DrawDetails::DrawMethods::DISPATCH) {
      draw_details.constants = command_list_data->compute_constants;
      draw_details.srv_binds = command_list_data->compute_srv_binds;
      draw_details.uav_binds = command_list_data->compute_uav_binds;
    } else {
      draw_details.constants = command_list_data->pixel_constants;
      draw_details.srv_binds = command_list_data->pixel_srv_binds;
      draw_details.uav_binds = command_list_data->pixel_uav_binds;
    }
    if (device->get_api() == reshade::api::device_api::opengl) {
      // A GL texture can be bound before it has storage (its details were taken at the bind), or get its storage without
      // a ReShade event (glCopyTexImage2D, entry points ReShade does not hook), so the tracker has nothing for it. Retry
      // the tracker, then ask ReShade's GL device, which queries the texture on this thread's current context. Such a
      // texture has no upgrade, clone or upload info; one without storage (width 0) stays unknown.
      namespace gl_enum = renodx::addons::devkit::mcp::watch_region::gl_enum;
      const auto* gl = renodx::addons::devkit::mcp::watch_region::GetOpenGLFunctions();
      const auto resolve_untracked = [&](std::map<std::pair<uint32_t, uint32_t>, ResourceViewDetails>* binds) {
        for (auto& [slot, details] : *binds) {
          if (details.resource.handle != 0u) continue;
          details = GetResourceViewDetails(details.resource_view, device);
          if (details.resource.handle != 0u) continue;
          // ReShade's queries raise GL errors the game would see for a name that is no texture any more (deleted after
          // the bind) and for buffer textures without a buffer; a GL_TEXTURE (0x1702) target, from glBindTextures or
          // glBindTextureUnit without GL 4.5, hides the real target they would need.
          const auto view_target = static_cast<unsigned int>(details.resource_view.handle >> 40u);
          const auto texture_name = static_cast<unsigned int>(details.resource_view.handle & 0xFFFFFFFFu);
          if (gl == nullptr || gl->get_current_context() == nullptr || view_target == gl_enum::TEXTURE
              || view_target == gl_enum::TEXTURE_BUFFER || gl->is_texture(texture_name) == 0u) {
            continue;
          }
          const auto resource = renodx::utils::resource::GetResourceFromView(device, details.resource_view);
          const auto resource_desc = renodx::utils::resource::GetResourceDesc(device, resource);
          if (resource.handle == 0u || resource_desc.type == reshade::api::resource_type::unknown || resource_desc.texture.width == 0u) {
            continue;
          }
          details.resource = resource;
          details.resource_desc = resource_desc;
          details.original_format = resource_desc.texture.format;
          details.resource_view_desc = renodx::utils::resource::GetResourceViewDesc(device, details.resource_view);
          // Tracked texture, untracked view: the tracker still knows its upgrade and clone.
          renodx::utils::resource::GetResourceInfo(resource, [&](const renodx::utils::resource::ResourceInfo& resource_info) {
            details.clone_resource = resource_info.clone;
            details.clone_resource_desc = resource_info.clone_desc;
            details.is_res_upgraded = resource_info.upgraded;
            details.is_res_cloned = resource_info.clone_enabled;
            details.original_format = (resource_info.upgraded ? resource_info.fallback_desc.texture.format : resource_info.desc.texture.format);
            details.is_swapchain = resource_info.is_swap_chain;
          });
        }
      };
      resolve_untracked(&draw_details.srv_binds);
      resolve_untracked(&draw_details.uav_binds);
    }
    if (device->get_api() == reshade::api::device_api::d3d9) {
      // D3D9 blending is render state, not part of a pipeline, and state blocks (Apply) and Reset change it without a
      // ReShade event, so read it from the device at each recorded draw. A failed read or a factor without a ReShade
      // equivalent leaves it unknown. Factor and op values follow reshade::d3d9::convert_blend_factor/convert_blend_op.
      auto* native_device = reinterpret_cast<IDirect3DDevice9*>(static_cast<uintptr_t>(cmd_list->get_native()));
      bool render_states_known = true;
      const auto read_render_state = [&](D3DRENDERSTATETYPE state) -> DWORD {
        DWORD value = 0u;
        if (FAILED(native_device->GetRenderState(state, &value))) {
          render_states_known = false;
        }
        return value;
      };
      const auto to_blend_factor = [&](DWORD value) -> reshade::api::blend_factor {
        switch (value) {
          case D3DBLEND_ZERO:           return reshade::api::blend_factor::zero;
          case D3DBLEND_ONE:            return reshade::api::blend_factor::one;
          case D3DBLEND_SRCCOLOR:       return reshade::api::blend_factor::source_color;
          case D3DBLEND_INVSRCCOLOR:    return reshade::api::blend_factor::one_minus_source_color;
          case D3DBLEND_DESTCOLOR:      return reshade::api::blend_factor::dest_color;
          case D3DBLEND_INVDESTCOLOR:   return reshade::api::blend_factor::one_minus_dest_color;
          case D3DBLEND_SRCALPHA:       return reshade::api::blend_factor::source_alpha;
          case D3DBLEND_INVSRCALPHA:    return reshade::api::blend_factor::one_minus_source_alpha;
          case D3DBLEND_DESTALPHA:      return reshade::api::blend_factor::dest_alpha;
          case D3DBLEND_INVDESTALPHA:   return reshade::api::blend_factor::one_minus_dest_alpha;
          case D3DBLEND_BLENDFACTOR:    return reshade::api::blend_factor::constant_color;
          case D3DBLEND_INVBLENDFACTOR: return reshade::api::blend_factor::one_minus_constant_color;
          case D3DBLEND_SRCALPHASAT:    return reshade::api::blend_factor::source_alpha_saturate;
          case D3DBLEND_SRCCOLOR2:      return reshade::api::blend_factor::source1_color;
          case D3DBLEND_INVSRCCOLOR2:   return reshade::api::blend_factor::one_minus_source1_color;
          default:
            // D3DBLEND_BOTHSRCALPHA / BOTHINVSRCALPHA (obsolete, set source and destination at once) and invalid values.
            render_states_known = false;
            return reshade::api::blend_factor::zero;
        }
      };
      const auto to_blend_op = [&](DWORD value) -> reshade::api::blend_op {
        if (value < D3DBLENDOP_ADD || value > D3DBLENDOP_MAX) {
          render_states_known = false;
          return reshade::api::blend_op::add;
        }
        return static_cast<reshade::api::blend_op>(value - D3DBLENDOP_ADD);
      };

      const bool blend_enable = read_render_state(D3DRS_ALPHABLENDENABLE) != FALSE;
      const auto source_color_blend_factor = to_blend_factor(read_render_state(D3DRS_SRCBLEND));
      const auto dest_color_blend_factor = to_blend_factor(read_render_state(D3DRS_DESTBLEND));
      const auto color_blend_op = to_blend_op(read_render_state(D3DRS_BLENDOP));
      // Without separate alpha blending, alpha uses the color factors and op.
      auto source_alpha_blend_factor = source_color_blend_factor;
      auto dest_alpha_blend_factor = dest_color_blend_factor;
      auto alpha_blend_op = color_blend_op;
      if (read_render_state(D3DRS_SEPARATEALPHABLENDENABLE) != FALSE) {
        source_alpha_blend_factor = to_blend_factor(read_render_state(D3DRS_SRCBLENDALPHA));
        dest_alpha_blend_factor = to_blend_factor(read_render_state(D3DRS_DESTBLENDALPHA));
        alpha_blend_op = to_blend_op(read_render_state(D3DRS_BLENDOPALPHA));
      }
      const DWORD blend_factor_argb = read_render_state(D3DRS_BLENDFACTOR);
      const std::array<DWORD, 4> render_target_write_masks = {
          read_render_state(D3DRS_COLORWRITEENABLE),
          read_render_state(D3DRS_COLORWRITEENABLE1),
          read_render_state(D3DRS_COLORWRITEENABLE2),
          read_render_state(D3DRS_COLORWRITEENABLE3),
      };

      if (render_states_known) {
        reshade::api::blend_desc blend_desc = {};
        // D3DRS_BLENDFACTOR is a D3DCOLOR (ARGB, 8 bits per channel).
        blend_desc.blend_constant[0] = static_cast<float>((blend_factor_argb >> 16u) & 0xFFu) / 255.f;
        blend_desc.blend_constant[1] = static_cast<float>((blend_factor_argb >> 8u) & 0xFFu) / 255.f;
        blend_desc.blend_constant[2] = static_cast<float>(blend_factor_argb & 0xFFu) / 255.f;
        blend_desc.blend_constant[3] = static_cast<float>((blend_factor_argb >> 24u) & 0xFFu) / 255.f;
        // One blend state for every render target; D3D9 has four.
        for (std::size_t rtv_index = 0u; rtv_index < render_target_write_masks.size(); ++rtv_index) {
          blend_desc.blend_enable[rtv_index] = blend_enable;
          blend_desc.source_color_blend_factor[rtv_index] = source_color_blend_factor;
          blend_desc.dest_color_blend_factor[rtv_index] = dest_color_blend_factor;
          blend_desc.color_blend_op[rtv_index] = color_blend_op;
          blend_desc.source_alpha_blend_factor[rtv_index] = source_alpha_blend_factor;
          blend_desc.dest_alpha_blend_factor[rtv_index] = dest_alpha_blend_factor;
          blend_desc.alpha_blend_op[rtv_index] = alpha_blend_op;
          blend_desc.render_target_write_mask[rtv_index] = static_cast<uint8_t>(render_target_write_masks[rtv_index] & 0xFu);
        }
        draw_details.blend_desc = blend_desc;
      }

      // Fixed-function texture stages, for draws the game issued without a pixel shader. An add-on that draws one with its
      // own shader binds it without a ReShade event, so the game's binding decides and the device's is only flagged.
      const bool game_pixel_shader_bound = std::ranges::any_of(get_bound_shaders().shaders, [](const auto& bound) {
        return bound.stage == reshade::api::pipeline_stage::pixel_shader;
      });
      // Every read below checks its result: a failed read leaves its field (or the whole fixedFunction) out instead of
      // reporting the zero it left behind.
      if (!game_pixel_shader_bound) {
        bool fixed_function_known = true;
        const auto read_stage_state = [&](DWORD stage, D3DTEXTURESTAGESTATETYPE state) -> DWORD {
          DWORD value = 0u;
          if (FAILED(native_device->GetTextureStageState(stage, state, &value))) {
            fixed_function_known = false;
          }
          return value;
        };
        D3D9FixedFunction fixed_function = {};
        // D3D9 has at most eight texture blending stages.
        for (DWORD stage = 0u; stage < 8u && fixed_function_known; ++stage) {
          const DWORD color_op = read_stage_state(stage, D3DTSS_COLOROP);
          if (!fixed_function_known || color_op == D3DTOP_DISABLE) break;
          fixed_function.stages.push_back(D3D9TextureStage{
              .stage = stage,
              .color_op = color_op,
              .color_arg0 = read_stage_state(stage, D3DTSS_COLORARG0),
              .color_arg1 = read_stage_state(stage, D3DTSS_COLORARG1),
              .color_arg2 = read_stage_state(stage, D3DTSS_COLORARG2),
              .alpha_op = read_stage_state(stage, D3DTSS_ALPHAOP),
              .alpha_arg0 = read_stage_state(stage, D3DTSS_ALPHAARG0),
              .alpha_arg1 = read_stage_state(stage, D3DTSS_ALPHAARG1),
              .alpha_arg2 = read_stage_state(stage, D3DTSS_ALPHAARG2),
              .result_arg = read_stage_state(stage, D3DTSS_RESULTARG),
              .constant = read_stage_state(stage, D3DTSS_CONSTANT),
              .bump_luminance_scale = std::bit_cast<float>(read_stage_state(stage, D3DTSS_BUMPENVLSCALE)),
              .bump_luminance_offset = std::bit_cast<float>(read_stage_state(stage, D3DTSS_BUMPENVLOFFSET)),
          });
        }
        DWORD specular_enable = FALSE;
        if (FAILED(native_device->GetRenderState(D3DRS_TEXTUREFACTOR, &fixed_function.texture_factor))
            || FAILED(native_device->GetRenderState(D3DRS_SPECULARENABLE, &specular_enable))) {
          fixed_function_known = false;
        }
        fixed_function.specular_enable = specular_enable != FALSE;
        Microsoft::WRL::ComPtr<IDirect3DPixelShader9> device_pixel_shader;
        if (SUCCEEDED(native_device->GetPixelShader(&device_pixel_shader))) {
          fixed_function.device_pixel_shader_bound = (device_pixel_shader != nullptr);
        } else {
          fixed_function_known = false;
        }
        if (fixed_function_known) {
          draw_details.d3d9_fixed_function = std::move(fixed_function);
        }
      }

      // What a port of the draw has to reproduce beyond its shaders. The runtime can report an FVF derived from a
      // declaration and a declaration generated from an FVF, so both are kept as the device reports them.
      {
        D3D9DrawState state = {};
        if (FAILED(native_device->GetFVF(&state.fvf))) {
          state.fvf = 0u;
        }
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> vertex_declaration;
        if (SUCCEEDED(native_device->GetVertexDeclaration(&vertex_declaration)) && vertex_declaration != nullptr) {
          std::array<D3DVERTEXELEMENT9, MAXD3DDECLLENGTH + 1> elements = {};
          UINT element_count = static_cast<UINT>(elements.size());
          if (SUCCEEDED(vertex_declaration->GetDeclaration(elements.data(), &element_count))) {
            for (UINT index = 0u; index < element_count && elements[index].Stream != 0xFFu; ++index) {
              state.vertex_elements.push_back(elements[index]);
            }
          }
        }
        DWORD alpha_test_enable = FALSE;
        if (SUCCEEDED(native_device->GetRenderState(D3DRS_ALPHATESTENABLE, &alpha_test_enable)) && alpha_test_enable != FALSE) {
          DWORD alpha_function = D3DCMP_ALWAYS;
          DWORD alpha_reference = 0u;
          if (SUCCEEDED(native_device->GetRenderState(D3DRS_ALPHAFUNC, &alpha_function))
              && SUCCEEDED(native_device->GetRenderState(D3DRS_ALPHAREF, &alpha_reference))) {
            state.alpha_test = std::pair(alpha_function, alpha_reference);
          }
        }
        constexpr std::array<D3DTEXTURESTAGESTATETYPE, 4> BUMP_MATRIX_STATES = {
            D3DTSS_BUMPENVMAT00, D3DTSS_BUMPENVMAT01, D3DTSS_BUMPENVMAT10, D3DTSS_BUMPENVMAT11};
        // A vertex shader ignores D3DTSS_TEXCOORDINDEX and the texture matrices; D3DTTFF_PROJECTED still applies to ps_1_x.
        // The device's binding decides, since any vertex shader (an add-on's, or one the snapshot did not identify) does;
        // when that read fails, the vertex shader the snapshot recorded for the draw.
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> device_vertex_shader;
        bool vertex_shader_bound = false;
        if (SUCCEEDED(native_device->GetVertexShader(&device_vertex_shader))) {
          vertex_shader_bound = (device_vertex_shader != nullptr);
        } else {
          vertex_shader_bound = std::ranges::any_of(get_bound_shaders().shaders, [](const auto& bound) {
            return bound.stage == reshade::api::pipeline_stage::vertex_shader;
          });
        }
        for (DWORD stage = 0u; stage < 8u; ++stage) {
          if (!vertex_shader_bound) {
            DWORD texture_coordinate_index = stage;
            if (SUCCEEDED(native_device->GetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, &texture_coordinate_index))
                && texture_coordinate_index != stage) {
              state.texture_coordinate_indexes.push_back({.stage = stage, .value = texture_coordinate_index});
            }
          }
          DWORD transform_flags = D3DTTFF_DISABLE;
          if (SUCCEEDED(native_device->GetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, &transform_flags))
              && transform_flags != D3DTTFF_DISABLE) {
            D3D9DrawState::TextureTransform transform = {.stage = stage, .flags = transform_flags};
            D3DMATRIX matrix = {};
            if (vertex_shader_bound) {
              state.texture_transforms.push_back(transform);
            } else if (SUCCEEDED(native_device->GetTransform(static_cast<D3DTRANSFORMSTATETYPE>(D3DTS_TEXTURE0 + stage), &matrix))) {
              transform.matrix = matrix;
              state.texture_transforms.push_back(transform);
            }
          }
          std::array<DWORD, BUMP_MATRIX_STATES.size()> bump_matrix = {};
          bool bump_matrix_known = true;
          for (std::size_t index = 0u; index < BUMP_MATRIX_STATES.size(); ++index) {
            if (FAILED(native_device->GetTextureStageState(stage, BUMP_MATRIX_STATES[index], &bump_matrix[index]))) {
              bump_matrix_known = false;
            }
          }
          D3D9DrawState::BumpEnvironment bump_environment = {.stage = stage};
          if (bump_matrix_known && std::ranges::any_of(bump_matrix, [](DWORD entry) { return entry != 0u; })
              && SUCCEEDED(native_device->GetSamplerState(stage, D3DSAMP_ADDRESSU, &bump_environment.address_u))) {
            std::ranges::transform(bump_matrix, bump_environment.matrix.begin(), [](DWORD entry) {
              return std::bit_cast<float>(entry);
            });
            state.bump_environments.push_back(bump_environment);
          }
        }
        DWORD srgb_write_enable = FALSE;
        if (SUCCEEDED(native_device->GetRenderState(D3DRS_SRGBWRITEENABLE, &srgb_write_enable))) {
          state.srgb_write_enable = (srgb_write_enable != FALSE);
        }
        // Filters and sRGB decode of the pixel shader samplers that have a texture bound, unless both filters are
        // D3DTEXF_POINT (the default) and D3DSAMP_SRGBTEXTURE is off (the default).
        for (DWORD sampler = 0u; sampler < 16u; ++sampler) {
          Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> texture;
          if (FAILED(native_device->GetTexture(sampler, &texture)) || texture == nullptr) continue;
          D3D9DrawState::SamplerFilter filter = {.sampler = sampler, .mag_filter = D3DTEXF_POINT, .min_filter = D3DTEXF_POINT};
          DWORD srgb_texture = FALSE;
          if (FAILED(native_device->GetSamplerState(sampler, D3DSAMP_MAGFILTER, &filter.mag_filter))
              || FAILED(native_device->GetSamplerState(sampler, D3DSAMP_MINFILTER, &filter.min_filter))
              || FAILED(native_device->GetSamplerState(sampler, D3DSAMP_SRGBTEXTURE, &srgb_texture))) {
            continue;
          }
          filter.srgb_texture = (srgb_texture != FALSE);
          if (filter.mag_filter == D3DTEXF_POINT && filter.min_filter == D3DTEXF_POINT && !filter.srgb_texture) continue;
          state.sampler_filters.push_back(filter);
        }
        draw_details.d3d9_state = std::move(state);
      }
    } else if (device->get_api() == reshade::api::device_api::opengl && draw_method != DrawDetails::DrawMethods::DISPATCH) {
      // OpenGL blending is context state, not part of a pipeline, so read it from the current context at each recorded
      // draw (the draw event runs on the thread that issued the draw, with its context current). Without a current context
      // or the entry points it stays unknown. Factor, op and logic-op values follow
      // reshade::opengl::convert_blend_factor/convert_blend_op/convert_logic_op.
      namespace gl_enum = renodx::addons::devkit::mcp::watch_region::gl_enum;
      const auto* gl = renodx::addons::devkit::mcp::watch_region::GetOpenGLFunctions();
      int max_draw_buffers = 0;
      if (gl != nullptr && gl->get_current_context() != nullptr) {
        gl->get_integerv(gl_enum::MAX_DRAW_BUFFERS, &max_draw_buffers);
      }
      if (max_draw_buffers > 0) {
        bool blend_state_known = true;
        const auto read_indexed = [&](unsigned int name, unsigned int index) -> unsigned int {
          int value = 0;
          gl->get_integeri_v(name, index, &value);
          return static_cast<unsigned int>(value);
        };
        const auto to_blend_factor = [&](unsigned int value) -> reshade::api::blend_factor {
          switch (value) {
            case gl_enum::ZERO:                     return reshade::api::blend_factor::zero;
            case gl_enum::ONE:                      return reshade::api::blend_factor::one;
            case gl_enum::SRC_COLOR:                return reshade::api::blend_factor::source_color;
            case gl_enum::ONE_MINUS_SRC_COLOR:      return reshade::api::blend_factor::one_minus_source_color;
            case gl_enum::DST_COLOR:                return reshade::api::blend_factor::dest_color;
            case gl_enum::ONE_MINUS_DST_COLOR:      return reshade::api::blend_factor::one_minus_dest_color;
            case gl_enum::SRC_ALPHA:                return reshade::api::blend_factor::source_alpha;
            case gl_enum::ONE_MINUS_SRC_ALPHA:      return reshade::api::blend_factor::one_minus_source_alpha;
            case gl_enum::DST_ALPHA:                return reshade::api::blend_factor::dest_alpha;
            case gl_enum::ONE_MINUS_DST_ALPHA:      return reshade::api::blend_factor::one_minus_dest_alpha;
            case gl_enum::CONSTANT_COLOR:           return reshade::api::blend_factor::constant_color;
            case gl_enum::ONE_MINUS_CONSTANT_COLOR: return reshade::api::blend_factor::one_minus_constant_color;
            case gl_enum::CONSTANT_ALPHA:           return reshade::api::blend_factor::constant_alpha;
            case gl_enum::ONE_MINUS_CONSTANT_ALPHA: return reshade::api::blend_factor::one_minus_constant_alpha;
            case gl_enum::SRC_ALPHA_SATURATE:       return reshade::api::blend_factor::source_alpha_saturate;
            case gl_enum::SRC1_COLOR:               return reshade::api::blend_factor::source1_color;
            case gl_enum::ONE_MINUS_SRC1_COLOR:     return reshade::api::blend_factor::one_minus_source1_color;
            case gl_enum::SRC1_ALPHA:               return reshade::api::blend_factor::source1_alpha;
            case gl_enum::ONE_MINUS_SRC1_ALPHA:     return reshade::api::blend_factor::one_minus_source1_alpha;
            default:
              blend_state_known = false;
              return reshade::api::blend_factor::zero;
          }
        };
        const auto to_blend_op = [&](unsigned int value) -> reshade::api::blend_op {
          switch (value) {
            case gl_enum::FUNC_ADD:              return reshade::api::blend_op::add;
            case gl_enum::FUNC_SUBTRACT:         return reshade::api::blend_op::subtract;
            case gl_enum::FUNC_REVERSE_SUBTRACT: return reshade::api::blend_op::reverse_subtract;
            case gl_enum::MIN:                   return reshade::api::blend_op::min;
            case gl_enum::MAX:                   return reshade::api::blend_op::max;
            default:
              blend_state_known = false;
              return reshade::api::blend_op::add;
          }
        };

        reshade::api::blend_desc blend_desc = {};
        blend_desc.alpha_to_coverage_enable = gl->is_enabled(gl_enum::SAMPLE_ALPHA_TO_COVERAGE) != 0u;
        gl->get_floatv(gl_enum::BLEND_COLOR, blend_desc.blend_constant);
        // The logic op is one context-wide setting.
        const bool logic_op_enable = gl->is_enabled(gl_enum::COLOR_LOGIC_OP) != 0u;
        int logic_op_mode = 0;
        gl->get_integerv(gl_enum::LOGIC_OP_MODE, &logic_op_mode);
        if (logic_op_mode < static_cast<int>(gl_enum::CLEAR) || logic_op_mode > static_cast<int>(gl_enum::SET)) {
          blend_state_known = false;
        }
        const auto logic_op = static_cast<reshade::api::logic_op>(logic_op_mode - static_cast<int>(gl_enum::CLEAR));
        // GL indexes blend state by draw buffer slot (glDrawBuffers), while ReShade reports render targets by color
        // attachment, so each slot's state goes to the attachment it writes; the default framebuffer has only index 0.
        // Attachments no slot writes keep blending off and get an empty write mask. Two slots on one index are only possible
        // on a stereo default framebuffer; the last slot wins.
        std::ranges::fill(blend_desc.render_target_write_mask, uint8_t{0u});
        constexpr unsigned int MAX_RTV_COUNT = std::size(reshade::api::blend_desc{}.blend_enable);
        const auto draw_buffer_count = std::min<unsigned int>(MAX_RTV_COUNT, max_draw_buffers);
        for (unsigned int draw_buffer = 0u; draw_buffer < draw_buffer_count; ++draw_buffer) {
          int written_buffer = 0;
          gl->get_integerv(gl_enum::DRAW_BUFFER0 + draw_buffer, &written_buffer);
          const auto written = static_cast<unsigned int>(written_buffer);
          unsigned int rtv_index = 0u;
          if (written >= gl_enum::COLOR_ATTACHMENT0 && written < gl_enum::COLOR_ATTACHMENT0 + MAX_RTV_COUNT) {
            rtv_index = written - gl_enum::COLOR_ATTACHMENT0;
          } else if (written < gl_enum::FRONT_LEFT || written > gl_enum::FRONT_AND_BACK) {
            // GL_NONE, or an attachment beyond the eight ReShade reports.
            continue;
          }
          blend_desc.blend_enable[rtv_index] = gl->is_enabledi(gl_enum::BLEND, draw_buffer) != 0u;
          blend_desc.source_color_blend_factor[rtv_index] = to_blend_factor(read_indexed(gl_enum::BLEND_SRC_RGB, draw_buffer));
          blend_desc.dest_color_blend_factor[rtv_index] = to_blend_factor(read_indexed(gl_enum::BLEND_DST_RGB, draw_buffer));
          blend_desc.color_blend_op[rtv_index] = to_blend_op(read_indexed(gl_enum::BLEND_EQUATION_RGB, draw_buffer));
          blend_desc.source_alpha_blend_factor[rtv_index] = to_blend_factor(read_indexed(gl_enum::BLEND_SRC_ALPHA, draw_buffer));
          blend_desc.dest_alpha_blend_factor[rtv_index] = to_blend_factor(read_indexed(gl_enum::BLEND_DST_ALPHA, draw_buffer));
          blend_desc.alpha_blend_op[rtv_index] = to_blend_op(read_indexed(gl_enum::BLEND_EQUATION_ALPHA, draw_buffer));
          blend_desc.logic_op_enable[rtv_index] = logic_op_enable;
          blend_desc.logic_op[rtv_index] = logic_op;
          std::array<unsigned char, 4> write_mask = {};
          gl->get_booleani_v(gl_enum::COLOR_WRITEMASK, draw_buffer, write_mask.data());
          blend_desc.render_target_write_mask[rtv_index] = static_cast<uint8_t>(
              (write_mask[0] != 0u ? 0x1u : 0u) | (write_mask[1] != 0u ? 0x2u : 0u)
              | (write_mask[2] != 0u ? 0x4u : 0u) | (write_mask[3] != 0u ? 0x8u : 0u));
        }
        if (blend_state_known) {
          draw_details.blend_desc = blend_desc;
        }
      }
    } else {
      draw_details.blend_desc = command_list_data->blend_desc;
    }

    std::unique_lock lock(device_data->mutex);
    struct CachedResourceViewDetails {
      ResourceViewDetails details = {};
      bool is_empty = false;
      bool has_empty = false;
    };
    std::unordered_map<uint64_t, CachedResourceViewDetails> resource_view_details_cache;
    resource_view_details_cache.reserve(
        draw_details.srv_binds.size()
        + draw_details.uav_binds.size()
        + command_list_data->render_targets.size()
        + 32u);
    const auto get_cached_resource_view_details = [&](reshade::api::resource_view resource_view)
        -> CachedResourceViewDetails& {
      auto [pair, inserted] = resource_view_details_cache.try_emplace(resource_view.handle);
      if (inserted) {
        pair->second.details = GetResourceViewDetails(resource_view, device);
      }
      return pair->second;
    };
    const auto is_cached_resource_view_empty = [&](CachedResourceViewDetails& cached,
                                                   reshade::api::resource_view resource_view) {
      if (!cached.has_empty) {
        cached.is_empty = renodx::utils::resource::IsResourceViewEmpty(device, resource_view);
        cached.has_empty = true;
      }
      return cached.is_empty;
    };

    const auto& active_shaders = get_bound_shaders();
    for (const auto& [stage, shader_hash] : active_shaders.shaders) {
      ShaderDetails* shader_details = nullptr;

      if (skip_draw_count.load(std::memory_order_relaxed) != 0u) {
        if (auto pair = device_data->shader_details.find(shader_hash);
            pair != device_data->shader_details.end()) {
          shader_details = &pair->second;
          if (shader_details->bypass_draw) {
            bypass_draw = true;
          }
        }
      }

      if ((draw_method == DrawDetails::DrawMethods::DISPATCH && stage == reshade::api::pipeline_stage::compute_shader)
          || (draw_details.draw_method != DrawDetails::DrawMethods::DISPATCH && stage == reshade::api::pipeline_stage::pixel_shader)) {
        if (shader_details == nullptr) {
          shader_details = device_data->GetShaderDetails(shader_hash);
        }
        if (shader_details != nullptr) {
          if (!shader_details->resource_binds.has_value()) {
            GetResourceBindsForShaderDetails(device, device_data, shader_details);
          }
          draw_details.resource_binds = shader_details->resource_binds;
          draw_details.constant_variables = shader_details->constant_variables;
        }
      }

      // D3D9 float constants as the device holds them at the draw, whoever set them and whenever: pushes only cover calls
      // made during snapshot frames, and none of a vertex shader's. They replace the pushed float registers (the int and
      // bool ones stay pushed) over the shader's constant table, or its shader model's registers without one, and every
      // register the game pushed. Words follow the push layout: register cN at word 4 * N.
      if (device->get_api() == reshade::api::device_api::d3d9
          && (stage == reshade::api::pipeline_stage::pixel_shader || stage == reshade::api::pipeline_stage::vertex_shader)) {
        if (shader_details == nullptr) {
          shader_details = device_data->GetShaderDetails(shader_hash);
        }
        // A shader bound before the snapshot frame never went through the snapshot's bind path, which decodes the
        // version that the constant table parse and the register range need.
        if (!shader_details->program_version.has_value()) {
          try {
            EnsureShaderDataForShaderDetails(device, shader_details);
            shader_details->program_version =
                renodx::utils::shader::compiler::directx::DecodeShaderVersion(shader_details->shader_data);
          } catch (const std::exception&) {
            // Bytecode not loadable or not decodable: left unknown, the largest register range applies.
          }
        }
        if (!shader_details->resource_binds.has_value()) {
          GetResourceBindsForShaderDetails(device, device_data, shader_details);
        }
        const bool is_pixel_shader = (stage == reshade::api::pipeline_stage::pixel_shader);
        if (is_pixel_shader) {
          draw_details.resource_binds = shader_details->resource_binds;
          draw_details.constant_variables = shader_details->constant_variables;
        } else {
          draw_details.vertex_constant_variables = shader_details->constant_variables;
        }
        // ReShade's D3D9 layout pushes vertex shader float/int/bool registers at parameters 2/3/4, pixel at 5/6/7.
        const uint32_t float_layout_param = (is_pixel_shader ? 5u : 2u);
        const auto shader_stage = (is_pixel_shader ? reshade::api::shader_stage::pixel : reshade::api::shader_stage::vertex);
        uint64_t register_count = 0u;
        bool has_constant_table = false;
        if (shader_details->constant_variables != nullptr) {
          for (const auto& variable : *shader_details->constant_variables) {
            if (variable.register_set != ConstantVariable::RegisterSet::FLOAT4) continue;
            has_constant_table = true;
            register_count = std::max<uint64_t>(register_count, (static_cast<uint64_t>(variable.first_word) + variable.word_count + 3u) / 4u);
          }
        }
        // Float registers per shader model: ps_1_x 8, ps_2_x 32, ps_3_0 224; vs_1_1 96, vs_2_x and vs_3_0 256. An
        // unknown version takes the largest.
        uint64_t model_register_count = (is_pixel_shader ? 224u : 256u);
        if (shader_details->program_version.has_value()) {
          const auto major = shader_details->program_version->GetMajor();
          if (is_pixel_shader) {
            model_register_count = (major <= 1u ? 8u : (major == 2u ? 32u : 224u));
          } else {
            model_register_count = (major <= 1u ? 96u : 256u);
          }
        }
        // A replacement (a game mod's or a live file) can read registers the original's table does not list, such as
        // constants an add-on injects with its own Set*ShaderConstantF calls, which raise no push event.
        if (!has_constant_table || !shader_details->addon_shader.empty() || shader_details->HasCompiledDiskShader()) {
          register_count = std::max(register_count, model_register_count);
        }
        // Every D3D9 push goes to ReShade's one global layout, so any pushed key names it; 0 until the game pushes.
        uint64_t layout_handle = 0u;
        for (const auto& [push_constant_key, pushed] : command_list_data->push_constants) {
          const auto& [pushed_layout_handle, pushed_layout_param, pushed_stages, pushed_gl_program] = push_constant_key;
          layout_handle = pushed_layout_handle;
          if (pushed_layout_param == float_layout_param && pushed_stages == shader_stage) {
            register_count = std::max<uint64_t>(register_count, (pushed.values.size() + 3u) / 4u);
          }
        }
        const uint64_t max_registers = MAX_CAPTURED_PUSH_CONSTANT_VALUES / 4u;
        const bool values_truncated = register_count > max_registers;
        register_count = std::min(register_count, max_registers);
        if (register_count != 0u) {
          auto* native_device = reinterpret_cast<IDirect3DDevice9*>(static_cast<uintptr_t>(cmd_list->get_native()));
          std::vector<float> registers(register_count * 4u);
          HRESULT result = E_FAIL;
          if (is_pixel_shader) {
            result = native_device->GetPixelShaderConstantF(0u, registers.data(), static_cast<UINT>(register_count));
          } else {
            result = native_device->GetVertexShaderConstantF(0u, registers.data(), static_cast<UINT>(register_count));
          }
          if (SUCCEEDED(result)) {
            std::vector<uint32_t> values(registers.size());
            std::ranges::transform(registers, values.begin(), [](float value) { return std::bit_cast<uint32_t>(value); });
            // Inserted before the pushed values are copied, whose emplace then keeps it for the same key.
            draw_details.push_constants[{layout_handle, float_layout_param, shader_stage, 0u}] = PushConstantValues{
                .first_written = 0u,
                .values = std::move(values),
                .written = std::vector<bool>(registers.size(), true),
                .values_truncated = values_truncated,
                .named_by = ConstantVariableSource{.register_set = ConstantVariable::RegisterSet::FLOAT4},
                .read_from_device = true,
            };
          }
        }
      }
    }
    for (const auto& pipeline_details : active_shaders.pipelines) {
      draw_details.pipeline_binds.push_back(pipeline_details);
    }

    const auto bound_pipeline = renodx::utils::state::GetBoundShaderPipeline(
        cmd_list,
        draw_method == DrawDetails::DrawMethods::DISPATCH
            ? reshade::api::pipeline_stage::compute_shader
            : reshade::api::pipeline_stage::pixel_shader);
    const auto device_api = device->get_api();
    // The root signature / pipeline layout bound for this draw's bind point (D3D12 and Vulkan), used below to drop root
    // and push constants pushed for another layout.
    std::optional<uint64_t> bound_layout_handle = std::nullopt;
    if (bound_pipeline.handle != 0u) {
      auto* pipeline_shader_details = renodx::utils::shader::GetPipelineShaderDetails(bound_pipeline);
      if (pipeline_shader_details != nullptr) {
        const auto descriptor_table_state = renodx::utils::state::CopyBoundDescriptorTables(
            cmd_list,
            draw_method == DrawDetails::DrawMethods::DISPATCH
                ? renodx::utils::state::PipelineBindPoint::COMPUTE
                : renodx::utils::state::PipelineBindPoint::GRAPHICS);
        if (!descriptor_table_state.has_value()) return false;
        const auto& bound_pipeline_layout = descriptor_table_state->layout;
        const auto& bound_descriptor_tables = descriptor_table_state->tables;
        // utils::state only knows this layout once descriptor tables were bound with it (0 after a root signature change
        // without tables); then no layout filter is applied.
        if ((device_api == reshade::api::device_api::d3d12 || device_api == reshade::api::device_api::vulkan)
            && bound_pipeline_layout.handle != 0u) {
          bound_layout_handle = bound_pipeline_layout.handle;
        }
        if (bound_pipeline_layout == pipeline_shader_details->layout) {
          const bool has_reflected_resource_binds = draw_details.resource_binds.has_value() && !draw_details.resource_binds->empty();
          auto* descriptor_data = renodx::utils::data::Get<renodx::utils::descriptor::DeviceData>(device);
          if (descriptor_data == nullptr) return false;

          renodx::utils::pipeline_layout::GetPipelineLayoutData(pipeline_shader_details->layout, [&](const auto& local_layout_data) {
            const auto& info = *local_layout_data;
            auto param_count = info.params.size();

            for (auto param_index = 0; param_index < param_count; ++param_index) {
              if (param_index >= bound_descriptor_tables.size()) continue;

              const auto& param = info.params.at(param_index);
              const auto& table = bound_descriptor_tables[param_index];

              uint32_t descriptor_table_count;
              const reshade::api::descriptor_range* descriptor_table_ranges;
              switch (param.type) {
                case reshade::api::pipeline_layout_param_type::descriptor_table:
                  if (table.handle == 0u) continue;
                  descriptor_table_count = param.descriptor_table.count;
                  descriptor_table_ranges = param.descriptor_table.ranges;
                  break;
                case reshade::api::pipeline_layout_param_type::descriptor_table_with_static_samplers:
                  if (table.handle == 0u) continue;
                  descriptor_table_count = param.descriptor_table_with_static_samplers.count;
                  descriptor_table_ranges = param.descriptor_table_with_static_samplers.ranges;
                  break;
                case reshade::api::pipeline_layout_param_type::push_constants:
                case reshade::api::pipeline_layout_param_type::push_descriptors:
                case reshade::api::pipeline_layout_param_type::push_descriptors_with_ranges:
                case reshade::api::pipeline_layout_param_type::push_descriptors_with_static_samplers:
                  continue;
              }

              for (uint32_t j = 0; j < descriptor_table_count; ++j) {
                const auto& range = descriptor_table_ranges[j];

                // Skip empty ranges. Unbounded ranges can still be resolved from reflected shader binds.
                if (range.count == 0u) continue;

                switch (range.type) {
                  case reshade::api::descriptor_type::shader_resource_view:
                  case reshade::api::descriptor_type::sampler_with_resource_view:
                  case reshade::api::descriptor_type::buffer_shader_resource_view:
                  case reshade::api::descriptor_type::unordered_access_view:
                  case reshade::api::descriptor_type::buffer_unordered_access_view:
                  case reshade::api::descriptor_type::constant_buffer:
                    break;
                  default:
                    continue;
                }

                if (draw_method == DrawDetails::DrawMethods::DISPATCH
                    && !renodx::utils::bitwise::HasFlag(range.visibility, reshade::api::shader_stage::compute)) {
                  continue;
                }
                if (draw_method != DrawDetails::DrawMethods::DISPATCH
                    && !renodx::utils::bitwise::HasFlag(range.visibility, reshade::api::shader_stage::pixel)) {
                  continue;
                }

                uint32_t base_offset = 0;
                reshade::api::descriptor_heap heap = {0};
                device->get_descriptor_heap_offset(table, range.binding, 0, &heap, &base_offset);
                const std::shared_lock descriptor_lock(descriptor_data->mutex);
                auto heap_pair = descriptor_data->heaps.find(heap.handle);
                if (heap_pair == descriptor_data->heaps.end()) {
                  // Unknown heap?
                  continue;
                }
                const auto& heap_data = heap_pair->second;
                if (base_offset >= heap_data.size()) {
                  // Invalid location (may be oversized bind)
                  continue;
                }
                const auto available_descriptor_count = static_cast<uint32_t>(heap_data.size() - base_offset);
                const auto descriptor_count = range.count == UINT32_MAX
                                                  ? available_descriptor_count
                                                  : std::min<uint32_t>(range.count, available_descriptor_count);
                if (descriptor_count == 0u) continue;
                ResourceBind::BindType range_bind_type;
                switch (range.type) {
                  case reshade::api::descriptor_type::unordered_access_view:
                  case reshade::api::descriptor_type::buffer_unordered_access_view:
                    range_bind_type = ResourceBind::BindType::UAV;
                    break;
                  case reshade::api::descriptor_type::constant_buffer:
                    range_bind_type = ResourceBind::BindType::CBV;
                    break;
                  case reshade::api::descriptor_type::shader_resource_view:
                  case reshade::api::descriptor_type::sampler_with_resource_view:
                  case reshade::api::descriptor_type::buffer_shader_resource_view:
                    range_bind_type = ResourceBind::BindType::SRV;
                    break;
                  default:
                    continue;
                }

                struct CandidateDescriptorSlot {
                  uint32_t slot = 0u;
                  uint32_t space = 0u;
                  uint32_t index = 0u;
                };
                std::vector<CandidateDescriptorSlot> candidate_slots;
                const bool is_vulkan = device->get_api() == reshade::api::device_api::vulkan;
                const uint32_t range_slot = is_vulkan ? range.binding : range.dx_register_index;
                const uint32_t range_space = is_vulkan ? param_index : range.dx_register_space;
                if (has_reflected_resource_binds) {
                  candidate_slots.reserve(draw_details.resource_binds->size());
                  for (const auto& bind : *draw_details.resource_binds) {
                    if (bind.type != range_bind_type) continue;
                    if (bind.space != range_space) continue;
                    if (bind.slot < range_slot) continue;

                    const auto k = bind.slot - range_slot;
                    if (k >= descriptor_count) continue;

                    candidate_slots.push_back({
                        .slot = bind.slot,
                        .space = bind.space,
                        .index = k,
                    });
                  }
                } else {
                  static const uint32_t SNAPSHOT_DESCRIPTOR_RANGE_FALLBACK_MAX = 256u;
                  const auto fallback_count = std::min<uint32_t>(descriptor_count, SNAPSHOT_DESCRIPTOR_RANGE_FALLBACK_MAX);
                  candidate_slots.reserve(fallback_count);
                  for (uint32_t k = 0; k < fallback_count; ++k) {
                    candidate_slots.push_back({
                        .slot = range_slot + k,
                        .space = range_space,
                        .index = k,
                    });
                  }
                }

                const bool use_uav = range_bind_type == ResourceBind::BindType::UAV;

                for (const auto& candidate : candidate_slots) {
                  const auto offset = base_offset + candidate.index;
                  const auto& descriptor = heap_data[offset];
                  const auto slot = std::pair<uint32_t, uint32_t>(candidate.slot, candidate.space);

                  if (range_bind_type == ResourceBind::BindType::CBV) {
                    if (descriptor.type != reshade::api::descriptor_type::constant_buffer
                        || descriptor.buffer_range.buffer.handle == 0u) {
                      draw_details.constants.erase(slot);
                    } else {
                      draw_details.constants[slot] = descriptor.buffer_range;
                    }
                    continue;
                  }

                  if (!descriptor.HasResourceView()) {
                    if (use_uav) {
                      draw_details.uav_binds.erase(slot);
                    } else {
                      draw_details.srv_binds.erase(slot);
                    }
                    continue;
                  }

                  const auto resource_view = descriptor.resource_view;
                  if (resource_view.handle != 0u) {
                    auto& cached = get_cached_resource_view_details(resource_view);
                    if (cached.details.resource.handle != 0u || !is_cached_resource_view_empty(cached, resource_view)) {
                      if (use_uav) {
                        draw_details.uav_binds[slot] = cached.details;
                      } else {
                        draw_details.srv_binds[slot] = cached.details;
                      }
                      continue;
                    }
                  }

                  if (use_uav) {
                    draw_details.uav_binds.erase(slot);
                  } else {
                    draw_details.srv_binds.erase(slot);
                  }
                }
              }
            }
          });
        }
      }
    }

    // Constant values, after the descriptor-table walk above has added the constant buffers bound through tables. They are
    // kept only for what the active shader reads (every bound buffer when its bindings are not reflected), with caps so
    // that a snapshot of thousands of draws stays small.
    const bool has_reflected_shader_binds = draw_details.resource_binds.has_value() && !draw_details.resource_binds->empty();
    // D3D12 and Vulkan games write constant buffers through persistent maps or copies, which the CPU-side cache never
    // sees, so D3D12 buffers are mapped and read by the Devkit while the draw is recorded (OnDraw runs at record time), when games
    // usually have written its constants already; after execution a ring allocator may have reused them. Vulkan memory
    // the game already mapped cannot be mapped again, and copies are not allowed inside the render passes draws are
    // recorded in, so Vulkan ranges are only noted here and copied once the snapshot frame ends (OnPresent).
    switch (device_api) {
      case reshade::api::device_api::d3d12:
        draw_details.constant_buffer_values_source = DrawDetails::ConstantBufferValuesSource::CPU_MAPPED;
        break;
      case reshade::api::device_api::vulkan:
        draw_details.constant_buffer_values_source = DrawDetails::ConstantBufferValuesSource::GPU_COPY;
        break;
      default:
        draw_details.constant_buffer_values_source = DrawDetails::ConstantBufferValuesSource::CPU_CACHE;
        break;
    }
    for (const auto& [slot_space, buffer_range] : draw_details.constants) {
      if (buffer_range.buffer.handle == 0u) continue;
      const auto& [slot, space] = slot_space;
      if (has_reflected_shader_binds
          && !IsResourceBindUsedByShader(draw_details.resource_binds, ResourceBind::BindType::CBV, slot, space)) {
        continue;
      }
      const auto captured_size = std::min(buffer_range.size, MAX_CAPTURED_CONSTANT_BUFFER_BYTES);
      if (draw_details.constant_buffer_values_source == DrawDetails::ConstantBufferValuesSource::CPU_CACHE) {
        draw_details.constant_buffer_bytes[slot_space] = renodx::utils::constants::GetResourceCacheRange(
            buffer_range.buffer,
            buffer_range.offset,
            captured_size);
        continue;
      }
      if (draw_details.constant_buffer_values_source == DrawDetails::ConstantBufferValuesSource::GPU_COPY) {
        draw_details.constant_buffer_bytes.emplace(slot_space, std::nullopt);
        continue;
      }
      // The entry starts as std::nullopt (not CPU readable) and gets bytes only after a successful read.
      auto& captured_bytes = draw_details.constant_buffer_bytes[slot_space];
      const auto snapshot_bytes_key = std::make_tuple(
          buffer_range.buffer.handle, buffer_range.offset, captured_size, draw_details.cmd_list_recording);
      if (const auto snapshot_bytes = device_data->snapshot_mapped_constant_buffer_bytes.find(snapshot_bytes_key);
          snapshot_bytes != device_data->snapshot_mapped_constant_buffer_bytes.end()) {
        const auto& [range_key, range_bytes] = *snapshot_bytes;
        captured_bytes = range_bytes;
        continue;
      }
      // Cached descriptor heaps can still hold views of released resources, so only a tracked, live buffer is touched.
      // Map on a default heap or a reserved resource (heap unknown) fails and is a debug-layer error, so it is not tried
      // (a custom heap without CPU access still is). A release on another thread between this check and Map is not
      // guarded; the window is short and only open during snapshots.
      std::optional<reshade::api::resource_desc> buffer_desc = std::nullopt;
      renodx::utils::resource::GetResourceInfo(
          buffer_range.buffer,
          [&buffer_desc](const renodx::utils::resource::ResourceInfo& resource_info) {
            if (resource_info.destroyed) return;
            buffer_desc = resource_info.desc;
          });
      if (!buffer_desc.has_value() || buffer_desc->type != reshade::api::resource_type::buffer) continue;
      if (buffer_desc->heap == reshade::api::memory_heap::gpu_only
          || buffer_desc->heap == reshade::api::memory_heap::unknown) {
        continue;
      }
      const auto buffer_size = buffer_desc->buffer.size;
      if (buffer_range.offset >= buffer_size) continue;
      // Root constant buffer views arrive with size UINT64_MAX: the read stops at the end of the buffer.
      const auto read_size = std::min(captured_size, buffer_size - buffer_range.offset);
      if (read_size == 0u) continue;
      // D3D12 Map is reference-counted, so mapping a buffer the game keeps mapped is legal. ReShade's own map call reaches
      // the unhooked Map, so no map events fire.
      void* mapped_data = nullptr;
      if (!device->map_buffer_region(
              buffer_range.buffer, buffer_range.offset, read_size, reshade::api::map_access::read_only, &mapped_data)) {
        continue;
      }
      if (renodx::utils::resource::IsReadableMemory(mapped_data, static_cast<size_t>(read_size))) {
        const auto* mapped_bytes = static_cast<const uint8_t*>(mapped_data);
        captured_bytes = std::vector<uint8_t>(mapped_bytes, mapped_bytes + static_cast<size_t>(read_size));
        device_data->snapshot_mapped_constant_buffer_bytes.emplace(snapshot_bytes_key, captured_bytes.value());
      }
      device->unmap_buffer_region(buffer_range.buffer);
    }

    const auto active_stage = (draw_method == DrawDetails::DrawMethods::DISPATCH
                                   ? reshade::api::shader_stage::compute
                                   : reshade::api::shader_stage::pixel);
    // OpenGL uniform values are program state, kept per program current at each glUniform* call: only the draw's
    // program's values apply, and that program's active uniforms name them. glProgramUniform* never reaches the Devkit.
    int gl_program = 0;
    if (device_api == reshade::api::device_api::opengl) {
      namespace gl_enum = renodx::addons::devkit::mcp::watch_region::gl_enum;
      const auto* gl = renodx::addons::devkit::mcp::watch_region::GetOpenGLFunctions();
      if (gl != nullptr && gl->get_current_context() != nullptr) {
        gl->get_integerv(gl_enum::CURRENT_PROGRAM, &gl_program);
      }
      if (gl_program != 0) {
        const auto program = static_cast<uint32_t>(gl_program);
        auto& program_uniforms = device_data->gl_program_uniforms[program];
        if (program_uniforms == nullptr) {
          // A program whose last link failed can stay current with its old executable, but glGetUniformLocation would
          // raise GL_INVALID_OPERATION in the game's context: no names then.
          int link_status = 0;
          int uniform_count = 0;
          int max_name_length = 0;
          gl->get_programiv(program, gl_enum::LINK_STATUS, &link_status);
          if (link_status != 0) {
            gl->get_programiv(program, gl_enum::ACTIVE_UNIFORMS, &uniform_count);
          }
          gl->get_programiv(program, gl_enum::ACTIVE_UNIFORM_MAX_LENGTH, &max_name_length);
          std::string name_buffer(std::max(max_name_length, 1), '\0');
          std::vector<ConstantVariable> constant_variables;
          for (int uniform_index = 0; uniform_index < uniform_count; ++uniform_index) {
            int name_length = 0;
            int array_size = 0;
            unsigned int type = 0u;
            gl->get_active_uniform(
                program, static_cast<unsigned int>(uniform_index), static_cast<int>(name_buffer.size()),
                &name_length, &array_size, &type, name_buffer.data());
            if (name_length <= 0) continue;
            std::string name(name_buffer.data(), static_cast<size_t>(name_length));
            // Uniform block members and built-ins have no location; glUniform* never sets them.
            const int location = gl->get_uniform_location(program, name.c_str());
            if (location < 0) continue;
            // ReShade packs each call's values from word 4 * location: components times array elements.
            uint32_t component_count = 1u;
            switch (type) {
              case gl_enum::FLOAT_VEC2:
              case gl_enum::INT_VEC2:
              case gl_enum::BOOL_VEC2:
              case gl_enum::UNSIGNED_INT_VEC2:
                component_count = 2u;
                break;
              case gl_enum::FLOAT_VEC3:
              case gl_enum::INT_VEC3:
              case gl_enum::BOOL_VEC3:
              case gl_enum::UNSIGNED_INT_VEC3:
                component_count = 3u;
                break;
              case gl_enum::FLOAT_VEC4:
              case gl_enum::INT_VEC4:
              case gl_enum::BOOL_VEC4:
              case gl_enum::UNSIGNED_INT_VEC4:
              case gl_enum::FLOAT_MAT2:
                component_count = 4u;
                break;
              case gl_enum::FLOAT_MAT2X3:
              case gl_enum::FLOAT_MAT3X2:
                component_count = 6u;
                break;
              case gl_enum::FLOAT_MAT2X4:
              case gl_enum::FLOAT_MAT4X2:
                component_count = 8u;
                break;
              case gl_enum::FLOAT_MAT3:
                component_count = 9u;
                break;
              case gl_enum::FLOAT_MAT3X4:
              case gl_enum::FLOAT_MAT4X3:
                component_count = 12u;
                break;
              case gl_enum::FLOAT_MAT4:
                component_count = 16u;
                break;
              default:
                break;
            }
            constant_variables.push_back(ConstantVariable{
                .register_set = ConstantVariable::RegisterSet::UNIFORM_LOCATION,
                .first_word = static_cast<uint32_t>(location) * 4u,
                .word_count = component_count * static_cast<uint32_t>(std::max(array_size, 1)),
                .name = std::move(name),
            });
          }
          program_uniforms = std::make_shared<const std::vector<ConstantVariable>>(std::move(constant_variables));
        }
        draw_details.constant_variables = program_uniforms;
      }
    }

    // D3D12 root arguments and Vulkan push constants belong to the bound layout; values pushed for an earlier one are stale.
    // D3D9 and OpenGL push into one global layout.
    for (const auto& [push_constant_key, pushed] : command_list_data->push_constants) {
      const auto& [layout_handle, layout_param, stages, pushed_gl_program] = push_constant_key;
      if (!renodx::utils::bitwise::HasAnyFlag(stages, active_stage)) continue;
      if (bound_layout_handle.has_value() && layout_handle != bound_layout_handle.value()) continue;
      if (pushed_gl_program != static_cast<uint32_t>(gl_program)) continue;
      const auto captured_end = std::min<size_t>(pushed.values.size(), pushed.first_written + MAX_CAPTURED_PUSH_CONSTANT_VALUES);
      // D3D9 pixel shader constants arrive at layout parameters 5/6/7 for the float/int/bool registers; D3D12 root
      // constants at their root parameter, which the root signature maps to a cbuffer register and space (word = the
      // 32-bit value offset, as SetGraphicsRoot32BitConstants addresses it).
      std::optional<ConstantVariableSource> named_by = std::nullopt;
      switch (device_api) {
        case reshade::api::device_api::d3d9:
          if (stages == reshade::api::shader_stage::pixel && layout_param >= 5u && layout_param <= 7u) {
            named_by = ConstantVariableSource{.register_set = static_cast<ConstantVariable::RegisterSet>(layout_param - 4u)};
          }
          break;
        case reshade::api::device_api::vulkan:
          named_by = ConstantVariableSource{.register_set = ConstantVariable::RegisterSet::PUSH_CONSTANT};
          break;
        case reshade::api::device_api::opengl:
          named_by = ConstantVariableSource{.register_set = ConstantVariable::RegisterSet::UNIFORM_LOCATION};
          break;
        case reshade::api::device_api::d3d12:
          renodx::utils::pipeline_layout::GetPipelineLayoutData({layout_handle}, [&](const auto* layout_data) {
            if (layout_param >= layout_data->params.size()) return;
            const auto& param = layout_data->params[layout_param];
            if (param.type != reshade::api::pipeline_layout_param_type::push_constants) return;
            named_by = ConstantVariableSource{
                .register_set = ConstantVariable::RegisterSet::CONSTANT_BUFFER,
                .slot = param.push_constants.dx_register_index,
                .space = param.push_constants.dx_register_space,
            };
          });
          break;
        default:
          break;
      }
      // emplace: a D3D9 float entry read from the device for this key stays.
      draw_details.push_constants.emplace(
          push_constant_key,
          PushConstantValues{
              .first_written = pushed.first_written,
              .values = {pushed.values.begin() + pushed.first_written, pushed.values.begin() + captured_end},
              .written = {pushed.written.begin() + pushed.first_written, pushed.written.begin() + captured_end},
              .values_truncated = pushed.values.size() > captured_end,
              .named_by = named_by,
          });
    }

    draw_details.render_targets.clear();

    if (draw_method != DrawDetails::DrawMethods::DISPATCH) {
      uint32_t rtv_index = 0u;
      for (auto render_target : renodx::utils::swapchain::GetRenderTargets(cmd_list)) {
        if (render_target.handle != 0u) {
          draw_details.render_targets[rtv_index] = get_cached_resource_view_details(render_target).details;
        }
        ++rtv_index;
      }
      if (draw_details.render_targets.empty()) {
        reshade::log::message(reshade::log::level::warning, "Draw with no RTVs");
      }
    }

    // device_data->command_list_data.push_back(*command_list_data);
    if (snapshot_trace_with_snapshot) {
      reshade::log::message(reshade::log::level::debug, std::format("Snapshot #{}", device_data->draw_details_list.size()).c_str());
    }
    const auto draw_index = device_data->draw_details_list.size();
    const auto cmd_list_handle = draw_details.cmd_list_handle;
    device_data->draw_details_list.push_back(std::move(draw_details));
    if (SupportsSnapshotSubmissionOrder(device->get_api()) && cmd_list_handle != 0u) {
      device_data->draw_detail_indexes_by_cmd_list[cmd_list_handle].push_back(draw_index);
    }
    device_data->snapshot_rows_valid = false;
    // command_list_data->draw_details.clear();
  } else if (snapshot_device != nullptr) {
    reshade::log::message(reshade::log::level::debug, "Foreign Draw.");
  } else if (skip_draw_count.load(std::memory_order_relaxed) != 0u) {
    std::shared_lock lock(device_data->mutex);
    for (const auto& shader : get_bound_shaders().shaders) {
      const auto shader_hash = shader.shader_hash;
      if (auto pair = device_data->shader_details.find(shader_hash);
          pair != device_data->shader_details.end()) {
        auto* shader_details = &pair->second;
        if (shader_details->bypass_draw) {
          bypass_draw = true;
        }
      }
    }
  }

  if (!bypass_draw && renodx::utils::shader::GetReplaceOnBindPolicy() == false) {
    for (const auto& [stage, shader_hash] : get_bound_shaders().shaders) {
      bool use_file_replacement = false;
      {
        std::shared_lock lock(device_data->mutex);
        if (auto pair = device_data->shader_details.find(shader_hash);
            pair != device_data->shader_details.end()) {
          const auto& shader_details = pair->second;
          use_file_replacement = shader_details.shader_source == ShaderDetails::ShaderSource::DISK_SHADER
                                 && shader_details.addon_shader.empty();
        }
      }

      if (use_file_replacement) {
        renodx::utils::shader::ApplyBoundReplacement(cmd_list, stage);
      }
    }
  }

  return bypass_draw;
}

bool OnDraw(
    reshade::api::command_list* cmd_list,
    uint32_t vertex_count,
    uint32_t instance_count,
    uint32_t first_vertex,
    uint32_t first_instance) {
  return OnDraw(cmd_list, DrawDetails::DrawMethods::DRAW);
}

bool OnDispatch(reshade::api::command_list* cmd_list, uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z) {
  return OnDraw(cmd_list, DrawDetails::DrawMethods::DISPATCH);
}

bool OnDrawIndexed(
    reshade::api::command_list* cmd_list,
    uint32_t index_count,
    uint32_t instance_count,
    uint32_t first_index,
    int32_t vertex_offset,
    uint32_t first_instance) {
  return OnDraw(cmd_list, DrawDetails::DrawMethods::DRAW_INDEXED);
}

bool OnDrawOrDispatchIndirect(
    reshade::api::command_list* cmd_list,
    reshade::api::indirect_command type,
    reshade::api::resource buffer,
    uint64_t offset,
    uint32_t draw_count,
    uint32_t stride) {
  bool is_dispatch = false;
  switch (type) {
    case reshade::api::indirect_command::unknown: {
      is_dispatch = renodx::utils::state::GetCurrentShaderHash(
                        cmd_list, reshade::api::pipeline_stage::compute_shader) != 0u;
      break;
    }
    case reshade::api::indirect_command::dispatch:
    case reshade::api::indirect_command::dispatch_mesh:
    case reshade::api::indirect_command::dispatch_rays:
      is_dispatch = true;
      break;
    default:
      break;
  }

  return OnDraw(cmd_list, is_dispatch ? DrawDetails::DrawMethods::DISPATCH
                                      : DrawDetails::DrawMethods::DRAW_INDEXED);
}

std::vector<LoadedDiskShaderResult> LoadDiskShaders(reshade::api::device* device, DeviceData* data, bool activate) {
  std::vector<LoadedDiskShaderResult> results = {};
  std::unordered_map<uint32_t, renodx::utils::shader::compiler::watcher::CustomShader> custom_shaders;
  renodx::utils::shader::compiler::watcher::SetDeviceApi(device->get_api());
  if (setting_live_reload) {
    if (!renodx::utils::shader::compiler::watcher::HasChanged()) return results;
    custom_shaders = renodx::utils::shader::compiler::watcher::FlushCompiledShaders();
  } else {
    renodx::utils::shader::compiler::watcher::CompileSync();
    custom_shaders = renodx::utils::shader::compiler::watcher::GetCompiledShaders();
    (void)renodx::utils::shader::compiler::watcher::FlushCompiledShaders();
  }
  results.reserve(custom_shaders.size());
  for (const auto& [shader_hash, custom_shader] : custom_shaders) {
    reshade::log::message(reshade::log::level::debug, "new shaders");
    auto* details = data->GetShaderDetails(shader_hash);
    details->disk_shader = custom_shader;

    auto result = LoadedDiskShaderResult{
        .shader_hash = shader_hash,
        .file_path = custom_shader.file_path,
        .removed = custom_shader.removed,
        .compilation_ok = custom_shader.IsCompilationOK(),
        .activated = false,
    };
    if (!custom_shader.removed && !custom_shader.IsCompilationOK()) {
      result.compilation_error = custom_shader.GetCompilationException().what();
    }

    if (activate) {
      details->shader_source = ShaderDetails::ShaderSource::DISK_SHADER;
      DeactivateShader(device, shader_hash);

      if (!custom_shader.removed && custom_shader.IsCompilationOK()) {
        const auto& shader_data = details->disk_shader->GetCompilationData();
        ActivateShader(device, shader_hash, shader_data);
        result.activated = true;
      }
    }

    results.push_back(std::move(result));
  }

  return results;
}

bool RenderFileAlias(std::optional<renodx::utils::shader::compiler::watcher::CustomShader>& disk_shader) {
  if (!disk_shader.has_value()) return false;
  // Has custom shader file
  std::string file_alias = disk_shader->GetFileAlias();
  if (disk_shader->IsCompilationOK()) {
    if (file_alias.empty()) {
      ImGui::TextColored(ImVec4(0, 255, 0, 128), "Custom");
    } else {
      ImGui::TextColored(ImVec4(0, 255, 0, 255), "%s", file_alias.c_str());
    }
  } else {
    if (file_alias.empty()) {
      ImGui::TextColored(ImVec4(255, 0, 0, 128), "Custom");
    } else {
      ImGui::TextColored(ImVec4(255, 0, 0, 255), "%s", file_alias.c_str());
    }
  }
  return true;
}

void RenderSplitScreenControls(DeviceData* data) {
  if (data == nullptr) return;
  std::unique_lock split_lock(data->split_screen.mutex);
  ImGui::Checkbox("Enable", &data->split_screen.enabled);
  ImGui::SliderFloat("Position", &data->split_screen.position, 0.0f, 1.0f, "%.2f");
  if (ImGui::Button("Capture Baseline")) {
    data->split_screen.capture_requested = true;
    data->split_screen.clear_requested = false;
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear")) {
    data->split_screen.clear_requested = true;
    data->split_screen.capture_requested = false;
    data->split_screen.enabled = false;
  }
  if (data->split_screen.baseline_texture.handle != 0u) {
    ImGui::Text(
        "Baseline: %ux%u (%s)",
        data->split_screen.baseline_width,
        data->split_screen.baseline_height,
        StreamToString(data->split_screen.baseline_format).c_str());
  } else {
    ImGui::TextUnformatted("Baseline: none captured");
  }
}

void RenderMenuBar(reshade::api::device* device, DeviceData* data) {
  if (ImGui::BeginMenuBar()) {
    ImGui::PushID("##SnapshotButton");
    ImGui::BeginDisabled(snapshot_device != nullptr);
    if (ImGui::MenuItem("Snapshot")) {
      QueueSnapshotCapture(device);
    }
    ImGui::EndDisabled();
    ImGui::PopID();

    ImGui::PushID("##menu_shaders_auto_dump");
    bool auto_dump = setting_auto_dump.load();
    if (ImGui::MenuItem("Auto Dump", "", &auto_dump)) {
      setting_auto_dump.store(auto_dump);
      reshade::set_config_value(nullptr, "renodx-dev", "AutoDump", auto_dump);
    }
    ImGui::PopID();

    ImGui::PushID("##menu_shaders_dump");
    if (ImGui::MenuItem(std::format("Dump Shaders ({})", renodx::utils::shader::dump::GetPendingDumpCount()).c_str(), "", false, !auto_dump)) {
      dump_shaders_requested.store(true);
    }
    ImGui::PopID();

    ImGui::PushID("##menu_shaders_auto_load");
    ImGui::MenuItem("Live Shaders", "", &setting_live_reload);
    ImGui::PopID();

    ImGui::PushID("##menu_shaders_load");
    if (ImGui::MenuItem(std::format("Load Shaders ({})", renodx::utils::shader::compiler::watcher::custom_shaders_count.load()).c_str())) {
      setting_live_reload = false;
      LoadDiskShaders(device, data, true);
    }
    ImGui::PopID();

    ImGui::PushID("##menu_shaders_auto_load");
    if (ImGui::MenuItem(std::format("Unload Shaders", renodx::utils::shader::runtime_replacement_count.load()).c_str())) {
      setting_live_reload = false;
      renodx::utils::shader::RemoveRuntimeReplacements(device);
      renodx::utils::shader::compiler::watcher::CompileSync();
    }
    ImGui::PopID();

    ImGui::PushID("##TraceButton");
    if (ImGui::MenuItem("Trace")) {
      renodx::utils::trace::trace_scheduled_device = device;
    }
    ImGui::PopID();

    if (ImGui::BeginMenu("Split-Screen")) {
      RenderSplitScreenControls(data);
      ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
  }
}

void RenderNavRail(reshade::api::device* device, DeviceData* data) {
  if (ImGui::BeginChild("##NavRail", ImVec2(SETTING_NAV_RAIL_SIZE, 0))) {
    for (auto i = 0; i < SETTING_NAV_TITLES.size(); ++i) {
      auto* font = ImGui::GetFont();
      auto old_scale = font->Scale;
      auto previous_font_size = ImGui::GetFontSize();
      font->Scale *= SETTING_NAV_RAIL_SIZE / previous_font_size;
      ImGui::PushFont(font);
      auto current_font_size = ImGui::GetFontSize();

      bool selected = setting_nav_item == i;
      if (!selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
      }
      ImGui::PushID(std::format("##nav_rail_{}", i).c_str());
      if (ImGui::Button(
              SETTING_NAV_TITLES[i].second,
              ImVec2(SETTING_NAV_RAIL_SIZE, SETTING_NAV_RAIL_SIZE))) {
        setting_nav_item = i;
      }
      ImGui::PopID();
      if (!selected) {
        ImGui::PopStyleColor();
      }

      font->Scale = old_scale;
      ImGui::PopFont();

      ImGui::SetItemTooltip("%s", SETTING_NAV_TITLES[i].first);
    }
  }
  ImGui::EndChild();
}

enum CapturePaneColumns : uint8_t {
  CAPTURE_PANE_COLUMN_TYPE,
  CAPTURE_PANE_COLUMN_REF,
  CAPTURE_PANE_COLUMN_INFO,
  CAPTURE_PANE_COLUMN_REFLECTION,
  //
  CAPTURE_PANE_COLUMN_COUNT
};

void RenderCapturePane(reshade::api::device* device, DeviceData* data) {
  static ImGuiTreeNodeFlags tree_node_flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_SpanFullWidth;
  if (ImGui::BeginTable(
          "##SnapshotTree",
          CAPTURE_PANE_COLUMN_COUNT,
          ImGuiTableFlags_BordersV | ImGuiTableFlags_BordersOuterH | ImGuiTableFlags_Resizable | ImGuiTableFlags_Hideable
              | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_ScrollY,
          ImVec2(-4, -4))) {
    const auto char_width = ImGui::CalcTextSize("0").x;
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_WidthFixed, char_width * 16.0f);
    ImGui::TableSetupColumn("Ref", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthFixed, char_width * 18.0f);
    ImGui::TableSetupColumn("Info", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthFixed, char_width * 24.0f);
    ImGui::TableSetupColumn("Reflection", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthStretch, -1.f);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    // Row height must include CellPadding.y on both sides. Using the wrong
    // value causes the ImGuiListClipper to underreport total content height,
    // clipping the bottom rows and miscalculating scroll-to-row offsets.
    const float snapshot_row_height = ImGui::GetFrameHeight() + (ImGui::GetStyle().CellPadding.y * 2.0f);
    const uint32_t snapshot_row_layout_key =
        (snapshot_pane_show_vertex_shaders ? 1u << 0u : 0u)
        | (snapshot_pane_show_pixel_shaders ? 1u << 1u : 0u)
        | (snapshot_pane_show_compute_shaders ? 1u << 2u : 0u)
        | (snapshot_pane_filter_resources_by_shader_use ? 1u << 3u : 0u)
        | (snapshot_pane_expand_all_nodes ? 1u << 4u : 0u)
        | (snapshot_pane_show_non_executed_command_lists ? 1u << 5u : 0u);

    int current_model_row = -1;

    // Called from render_draw_row after the tree node. For draw-level nav,
    // scrolls here. For shader-level nav, defers to focus_pending_shader.
    const auto focus_pending_draw = [&](int draw_index) {
      if (draw_index == snapshot_nav.target_draw_index) {
        if (snapshot_nav.HasShaderTarget()) return;

        ImGui::SetItemDefaultFocus();
        snapshot_nav.ScrollToRow(current_model_row, snapshot_row_height, data->snapshot_rows_generation);
      }
    };

    // Called from render_shader_row. Matches on draw index + shader hash
    // to scroll to the exact shader row, not just the parent draw.
    const auto focus_pending_shader = [&](const SnapshotRow& row) {
      if (snapshot_nav.HasShaderTarget()
          && row.draw_index == snapshot_nav.target_draw_index
          && row.shader_hash == snapshot_nav.target_shader_hash) {
        snapshot_nav.ScrollToRow(current_model_row, snapshot_row_height, data->snapshot_rows_generation);
      }
    };

    const auto render_draw_row = [&](const SnapshotRow& row, bool& next_tree_open) {
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto flags = tree_node_flags;
        if (row.default_open) {
          flags |= ImGuiTreeNodeFlags_DefaultOpen;
        }
        ImGui::PushID(row.id_seed);
        next_tree_open = ImGui::TreeNodeEx("", flags, "%s", row.draw_details->DrawMethodString().c_str());
        focus_pending_draw(row.draw_index);
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("%03d", row.draw_index);
      }
    };

    const auto render_constant_buffer_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.constant_buffer_handle = row.buffer_range->buffer.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, (row.space == 0u) ? "CB%d" : "CB%d,space%d", row.slot, row.space);
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
          selection.is_pinned = true;
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.buffer_range->buffer.handle);
      }

      if ((ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION))) {
        // auto tag = renodx::utils::trace::GetDebugName(device->get_api(), buffer_range.buffer.handle);
        // if (tag.has_value()) {
        //   ImGui::TextUnformatted(tag->c_str());
        // }
      }
    };

    const auto render_shader_row = [&](const SnapshotRow& row) {
      auto* shader_details = data->GetShaderDetails(row.shader_hash);
      std::optional<std::string> pipeline_tag;
      renodx::utils::shader::UpdatePipelineShaderDetails(row.pipeline_bind->pipeline, [&](auto& pipeline_details) {
        if (!pipeline_details.tag.has_value()) {
          pipeline_details.tag.emplace();
          if (data->live_pipelines.contains(row.pipeline_bind->pipeline.handle)) {
            auto result = renodx::utils::trace::GetDebugName(device->get_api(), row.pipeline_bind->pipeline);
            if (result.has_value()) {
              pipeline_details.tag.emplace(result->begin(), result->end());
            }
          }
        }
        if (pipeline_details.tag.has_value() && !pipeline_details.tag->empty()) {
          pipeline_tag.emplace(pipeline_details.tag->begin(), pipeline_details.tag->end());
        }
  });

      SettingSelection search = {.shader_hash = row.shader_hash};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::AlignTextToFramePadding();
        ImGui::Text("0x%08X", row.shader_hash);
        auto set_pair = data->shader_draw_indexes.find(row.shader_hash);
        if (set_pair != data->shader_draw_indexes.end()) {
          const auto& set = set_pair->second;
          auto it = set.find(static_cast<uint32_t>(row.draw_index));
          if (it != set.end() && set.size() > 1) {
            const auto& style = ImGui::GetStyle();
            const float text_baseline_offset = style.FramePadding.y;
            int new_index = -1;

            auto prev_it = it;
            const bool has_prev = it != set.begin();
            if (has_prev) {
              --prev_it;
            }

            auto next_it = it;
            ++next_it;
            const bool has_next = next_it != set.end();

            const auto render_nav_button = [&](const char* id, bool disabled, int target_index) {
              ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
              ImGui::BeginDisabled(disabled);
              const float original_cursor_y = ImGui::GetCursorPosY();
              const float text_line_height = ImGui::GetTextLineHeight();
              const float nav_button_size = text_line_height;
              const ImVec2 nav_button_dimensions(nav_button_size, nav_button_size);
              const float icon_box_size = nav_button_size * 0.5f;
              const float target_icon_size = std::max(1.0f, icon_box_size - 2.0f);
              const float icon_button_padding = std::max(0.0f, (nav_button_size - icon_box_size) * 0.5f);
              const float icon_text_align_y = std::min(1.0f, 0.5f + (2.0f / nav_button_size));
              auto* font = ImGui::GetFont();
              const float current_scaled_font_size = ImGui::GetFontSize();
              const float current_base_font_size = style.FontSizeBase;
              const float target_icon_base_size =
                  (current_scaled_font_size > 0.0f)
                      ? (current_base_font_size * target_icon_size) / current_scaled_font_size
                      : current_base_font_size;
              const float button_cursor_y = original_cursor_y + text_baseline_offset + ((text_line_height - nav_button_size) * 0.5f);
              ImGui::PushFont(font, target_icon_base_size);
              ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(icon_button_padding, icon_button_padding));
              ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, nav_button_size * 0.5f);
              ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, icon_text_align_y));
              ImGui::SetCursorPosY(button_cursor_y);
              const char* label = std::string_view(id) == "##prev"
                                      ? renodx::utils::icons::View(renodx::utils::icons::CHEVRON_LEFT)
                                      : renodx::utils::icons::View(renodx::utils::icons::CHEVRON_RIGHT);
              if (ImGui::Button(label, nav_button_dimensions)) {
                new_index = target_index;
              }
              ImGui::SetCursorPosY(original_cursor_y);
              ImGui::PopStyleVar(3);
              ImGui::PopFont();
              ImGui::EndDisabled();
            };

            ImGui::PushID(row.id_seed);
            render_nav_button("##prev", !has_prev, has_prev ? *prev_it : -1);
            render_nav_button("##next", !has_next, has_next ? *next_it : -1);
            ImGui::PopID();

            if (new_index != -1) {
              snapshot_nav.target_draw_index = new_index;
              snapshot_nav.target_shader_hash = row.shader_hash;
              snapshot_nav.source_snapshot_rows_generation = data->snapshot_rows_generation;
              snapshot_nav.source_model_row = current_model_row;
              snapshot_nav.source_scroll_y = ImGui::GetScrollY();

              MakeSelectionCurrent(selection);
            }
          }
        }
      }

      auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                          | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                          | selection.GetTreeNodeFlags();

      // Fallback to subobject
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        ImGui::PushID(row.id_seed);
        if (shader_details->program_version.has_value()) {
          ImGui::TreeNodeEx("", bullet_flags, "%s_%d_%d",
                            shader_details->program_version->GetKindAbbr(),
                            shader_details->program_version->GetMajor(),
                            shader_details->program_version->GetMinor());
        } else {
          std::stringstream s;
          s << shader_details->shader_type;
          ImGui::TreeNodeEx("", bullet_flags, "%s", s.str().c_str());
        }
        ImGui::PopID();
        if (!snapshot_nav.IsPending()) {
          if (ImGui::IsItemClicked()) {
            MakeSelectionCurrent(selection);
            ImGui::SetItemDefaultFocus();
          }
          if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            selection.is_pinned = true;
          }
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        RenderFileAlias(shader_details->disk_shader);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)) {
        auto entrypoint = GetEntryPointForShaderDetails(device, data, shader_details);
        if (!entrypoint.empty() && entrypoint != "main") {
          ImGui::TextUnformatted(entrypoint.c_str());
        } else if (pipeline_tag.has_value()) {
          ImGui::TextUnformatted(pipeline_tag->c_str());
        }
      }

      focus_pending_shader(row);
    };

    const auto render_srv_row = [&](const SnapshotRow& row, bool& next_tree_open) {
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        ImGui::PushID(row.id_seed);
        next_tree_open = ImGui::TreeNodeEx(
            "",
            tree_node_flags | ImGuiTreeNodeFlags_DefaultOpen,
            (row.space == 0u) ? "T%d" : "T%d,space%d", row.slot, row.space);
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource_view.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;
        s << row.resource_view_details->resource_view_desc.format;
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_view_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_view_reflection.c_str());
      }
    };

    const auto render_srv_resource_row = [&](const SnapshotRow& row) {
      SettingSelection search = {
          .resource_handle = row.resource_view_details->resource.handle,
          .resource_view_handle = row.resource_view_details->resource_view.handle,
      };
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Resource");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;

        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::buffer) {
          s << "Buffer (" << row.resource_view_details->resource_desc.buffer.size << " bytes)";
        } else {
          s << row.resource_view_details->resource_desc.texture.format;
        }
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_reflection.c_str());
      }
    };

    const auto render_srv_dimensions_row = [&](const SnapshotRow& row) {
      SettingSelection search = {
          .resource_handle = row.resource_view_details->resource.handle,
          .resource_view_handle = row.resource_view_details->resource_view.handle,
      };
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Dimensions");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::texture_3d) {
          ImGui::Text("%dx%dx%d", row.resource_view_details->resource_desc.texture.width, row.resource_view_details->resource_desc.texture.height, row.resource_view_details->resource_desc.texture.depth_or_layers);
        } else {
          ImGui::Text("%dx%d", row.resource_view_details->resource_desc.texture.width, row.resource_view_details->resource_desc.texture.height);
        }
      }
    };

    const auto render_uav_row = [&](const SnapshotRow& row, bool& next_tree_open) {
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        ImGui::PushID(row.id_seed);
        next_tree_open = ImGui::TreeNodeEx(
            "",
            tree_node_flags | ImGuiTreeNodeFlags_DefaultOpen,
            (row.space == 0u) ? "UAV%d" : "UAV%d,space%d", row.slot, row.space);
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource_view.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;
        s << row.resource_view_details->resource_view_desc.format;
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_view_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_view_reflection.c_str());
      }
    };

    const auto render_uav_resource_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Resource");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;
        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::buffer) {
          s << "Buffer (" << row.resource_view_details->resource_desc.buffer.size << " bytes)";
        } else {
          s << row.resource_view_details->resource_desc.texture.format;
        }
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_reflection.c_str());
      }
    };

    const auto render_uav_dimensions_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Dimensions");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::texture_3d) {
          ImGui::Text(
              "%dx%dx%d",
              row.resource_view_details->resource_desc.texture.width,
              row.resource_view_details->resource_desc.texture.height,
              row.resource_view_details->resource_desc.texture.depth_or_layers);
        } else {
          ImGui::Text(
              "%dx%d",
              row.resource_view_details->resource_desc.texture.width,
              row.resource_view_details->resource_desc.texture.height);
        }
      }
    };

    const auto render_rtv_row = [&](const SnapshotRow& row, bool& next_tree_open) {
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        ImGui::PushID(row.id_seed);
        next_tree_open = ImGui::TreeNodeEx(
            "",
            tree_node_flags | ImGuiTreeNodeFlags_DefaultOpen,
            "RTV%d",
            row.rtv_index);
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource_view.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;
        s << row.resource_view_details->resource_view_desc.format;
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_rtv_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_view_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_view_reflection.c_str());
      }
    };

    const auto render_rtv_resource_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Resource");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::stringstream s;
        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::buffer) {
          s << "Buffer (" << row.resource_view_details->resource_desc.buffer.size << " bytes)";
        } else {
          s << row.resource_view_details->resource_desc.texture.format;
        }
        if (row.resource_view_details->is_swapchain) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_upgraded) {
          ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
        } else if (row.resource_view_details->is_res_cloned) {
          ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REFLECTION)
          && !row.resource_view_details->resource_reflection.empty()) {
        ImGui::TextUnformatted(row.resource_view_details->resource_reflection.c_str());
      }
    };

    const auto render_rtv_dimensions_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Dimensions");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource_view_details->resource.handle);
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        if (row.resource_view_details->resource_desc.type == reshade::api::resource_type::texture_3d) {
          ImGui::Text("%dx%dx%d",
                      row.resource_view_details->resource_desc.texture.width,
                      row.resource_view_details->resource_desc.texture.height,
                      row.resource_view_details->resource_desc.texture.depth_or_layers);
        } else {
          ImGui::Text("%dx%d",
                      row.resource_view_details->resource_desc.texture.width,
                      row.resource_view_details->resource_desc.texture.height);
        }
      }
    };

    const auto render_rtv_blend_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);

      const auto& blend_desc = row.draw_details->blend_desc.value();

      const auto& alpha_to_coverage_enable = blend_desc.alpha_to_coverage_enable;
      const auto& blend_enable = blend_desc.blend_enable[row.rtv_index];
      const auto& logic_op_enable = blend_desc.logic_op_enable[row.rtv_index];
      const auto& source_color_blend_factor = blend_desc.source_color_blend_factor[row.rtv_index];
      const auto& dest_color_blend_factor = blend_desc.dest_color_blend_factor[row.rtv_index];
      const auto& color_blend_op = blend_desc.color_blend_op[row.rtv_index];
      const auto& source_alpha_blend_factor = blend_desc.source_alpha_blend_factor[row.rtv_index];
      const auto& dest_alpha_blend_factor = blend_desc.dest_alpha_blend_factor[row.rtv_index];
      const auto& alpha_blend_op = blend_desc.alpha_blend_op[row.rtv_index];
      const auto& blend_constant = blend_desc.blend_constant;
      const auto& logic_op = blend_desc.logic_op[row.rtv_index];
      const auto& render_target_write_mask = blend_desc.render_target_write_mask[row.rtv_index];

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Blend");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      static const std::vector<std::pair<std::string, reshade::api::blend_desc>> KNOWN_BLENDS = {
          // Porter-Duff Modes: https://graphics.pixar.com/library/Compositing/paper.pdf
          // https://developer.android.com/reference/android/graphics/PorterDuff.Mode
          {"CLEAR", reshade::api::blend_desc{
                        .source_color_blend_factor = {reshade::api::blend_factor::zero},
                        .dest_color_blend_factor = {reshade::api::blend_factor::zero},
                        .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                        .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                    }},
          {"SRC", reshade::api::blend_desc{
                      .source_color_blend_factor = {reshade::api::blend_factor::one},
                      .dest_color_blend_factor = {reshade::api::blend_factor::zero},
                      .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                      .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                  }},
          {"DST", reshade::api::blend_desc{
                      .source_color_blend_factor = {reshade::api::blend_factor::zero},
                      .dest_color_blend_factor = {reshade::api::blend_factor::one},
                      .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                      .dest_alpha_blend_factor = {reshade::api::blend_factor::one},
                  }},
          {"SRC_OVER", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                       }},
          {"DST_OVER", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one},
                       }},
          {"SRC_IN", reshade::api::blend_desc{
                         .source_color_blend_factor = {reshade::api::blend_factor::dest_alpha},
                         .dest_color_blend_factor = {reshade::api::blend_factor::zero},
                         .source_alpha_blend_factor = {reshade::api::blend_factor::dest_alpha},
                         .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                     }},
          {"DEST_IN", reshade::api::blend_desc{
                          .source_color_blend_factor = {reshade::api::blend_factor::zero},
                          .dest_color_blend_factor = {reshade::api::blend_factor::source_alpha},
                          .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                          .dest_alpha_blend_factor = {reshade::api::blend_factor::source_alpha},
                      }},
          {"SRC_OUT", reshade::api::blend_desc{
                          .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                          .dest_color_blend_factor = {reshade::api::blend_factor::zero},
                          .source_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                          .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                      }},
          {"DEST_OUT", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                       }},
          {"SRC_ATOP", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::dest_alpha},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                       }},

          {"SRC_ATOP", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::source_alpha},
                       }},

          {"DST_ATOP", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::source_alpha},
                       }},

          {"XOR", reshade::api::blend_desc{
                      .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                      .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                      .source_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                      .dest_alpha_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                  }},

          {"PLUS", reshade::api::blend_desc{
                       .source_color_blend_factor = {reshade::api::blend_factor::one},
                       .dest_color_blend_factor = {reshade::api::blend_factor::one},
                       .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                       .dest_alpha_blend_factor = {reshade::api::blend_factor::one},
                   }},
          // Alternate
          {"SRC_ATOP", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one},
                       }},

          // Alternate
          {"DST_ATOP", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                           .dest_color_blend_factor = {reshade::api::blend_factor::source_alpha},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                       }},

          // Custom
          {"SRC_ADD", reshade::api::blend_desc{
                          .source_color_blend_factor = {reshade::api::blend_factor::one},
                          .dest_color_blend_factor = {reshade::api::blend_factor::one},
                          .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                          .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                      }},
          {"SRC_ADD_SAT", reshade::api::blend_desc{
                              .source_color_blend_factor = {reshade::api::blend_factor::one},
                              .dest_color_blend_factor = {reshade::api::blend_factor::one},
                              .source_alpha_blend_factor = {reshade::api::blend_factor::source_alpha_saturate},
                              .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                          }},
          {"DEST_ADD", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::one},
                           .dest_color_blend_factor = {reshade::api::blend_factor::one},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::one},
                       }},
          {"SRC_ADD_SAT", reshade::api::blend_desc{
                              .source_color_blend_factor = {reshade::api::blend_factor::one},
                              .dest_color_blend_factor = {reshade::api::blend_factor::one},
                              .source_alpha_blend_factor = {reshade::api::blend_factor::source_alpha_saturate},
                              .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                          }},
          {"MULTIPLY", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::dest_color},
                           .dest_color_blend_factor = {reshade::api::blend_factor::zero},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::dest_alpha},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::zero},
                       }},

          {"MULTIPLY", reshade::api::blend_desc{
                           .source_color_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_color_blend_factor = {reshade::api::blend_factor::source_color},
                           .source_alpha_blend_factor = {reshade::api::blend_factor::zero},
                           .dest_alpha_blend_factor = {reshade::api::blend_factor::dest_alpha},
                       }},

          {"SCREEN", reshade::api::blend_desc{
                         .source_color_blend_factor = {reshade::api::blend_factor::one},
                         .dest_color_blend_factor = {reshade::api::blend_factor::one_minus_source_color},
                         .source_alpha_blend_factor = {reshade::api::blend_factor::one},
                         .dest_alpha_blend_factor = {reshade::api::blend_factor::one_minus_dest_alpha},
                     }},
      };

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::string details = "Unknown";
        for (const auto& [name, known_blend] : KNOWN_BLENDS) {
          if (known_blend.color_blend_op[0] == color_blend_op
              && known_blend.alpha_blend_op[0] == alpha_blend_op
              && known_blend.source_color_blend_factor[0] == source_color_blend_factor
              && known_blend.dest_color_blend_factor[0] == dest_color_blend_factor
              && known_blend.source_alpha_blend_factor[0] == source_alpha_blend_factor
              && known_blend.dest_alpha_blend_factor[0] == dest_alpha_blend_factor) {
            details = name;
            break;
          }
        }

        // Unknown?
        // (sc * 0) + (1 - sc)* dc = dc - sc * dc;
        // (sa * 0) + (1 - sa)* da = d - s * d;

        if (alpha_to_coverage_enable) {
          details += " | Alpha to Coverage";
        }
        if (logic_op_enable) {
          details += " | Logic Op";
        }
        ImGui::TextUnformatted(details.c_str());
        if (ImGui::IsItemHovered()) {
          std::stringstream tooltip;
          tooltip << "Matched Label: " << details << "\n";
          tooltip << "BlendEnable: " << (blend_enable ? "true" : "false") << "\n";
          tooltip << "ColorOp: " << color_blend_op << "\n";
          tooltip << "SrcColor: " << source_color_blend_factor << "\n";
          tooltip << "DstColor: " << dest_color_blend_factor << "\n";
          tooltip << "AlphaOp: " << alpha_blend_op << "\n";
          tooltip << "SrcAlpha: " << source_alpha_blend_factor << "\n";
          tooltip << "DstAlpha: " << dest_alpha_blend_factor << "\n";
          tooltip << "WriteMask: 0x" << std::hex << static_cast<uint32_t>(render_target_write_mask) << std::dec << "\n";
          tooltip << "AlphaToCoverage: " << (alpha_to_coverage_enable ? "true" : "false") << "\n";
          tooltip << "LogicOpEnable: " << (logic_op_enable ? "true" : "false") << "\n";
          tooltip << "LogicOp: " << logic_op << "\n";
          tooltip << "BlendConst: ("
                  << blend_constant[0] << ", "
                  << blend_constant[1] << ", "
                  << blend_constant[2] << ", "
                  << blend_constant[3] << ")";
          ImGui::SetItemTooltip("%s", tooltip.str().c_str());
        }
      }
    };

    const auto render_rtv_write_mask_row = [&](const SnapshotRow& row) {
      const auto& blend_desc = row.draw_details->blend_desc.value();
      SettingSelection search = {.resource_handle = row.resource_view_details->resource.handle};
      auto& selection = GetSelection(search);
      const auto& render_target_write_mask = blend_desc.render_target_write_mask[row.rtv_index];

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Write Mask");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        std::string details;
        if ((render_target_write_mask & 0x1) != 0) {
          details += "R";
        }
        if ((render_target_write_mask & 0x2) != 0) {
          details += "G";
        }
        if ((render_target_write_mask & 0x4) != 0) {
          details += "B";
        }
        if ((render_target_write_mask & 0x8) != 0) {
          details += "A";
        }

        if (details.empty()) {
          details = "(none)";
        }

        ImGui::TextUnformatted(details.c_str());
      }
    };

    const auto render_copy_source_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Source");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource.handle);
      }
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        reshade::api::resource_desc desc = {};
        bool is_swap_chain = false;
        bool upgraded = false;
        bool has_clone = false;
        const auto found_info = renodx::utils::resource::GetResourceInfo(row.resource, [&](const renodx::utils::resource::ResourceInfo& info) {
          desc = info.desc;
          is_swap_chain = info.is_swap_chain;
          upgraded = info.upgraded;
          has_clone = info.clone.handle != 0u;
        });
        if (found_info) {
          std::stringstream s;
          if (desc.type == reshade::api::resource_type::buffer) {
            s << "Buffer (" << desc.buffer.size << " bytes)";
          } else {
            s << desc.texture.format;
          }
          if (is_swap_chain) {
            ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
          } else if (upgraded) {
            ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
          } else if (has_clone) {
            ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
          } else {
            ImGui::TextUnformatted(s.str().c_str());
          }
        }
      }
    };

    const auto render_copy_destination_row = [&](const SnapshotRow& row) {
      SettingSelection search = {.resource_handle = row.resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_TYPE)) {
        auto bullet_flags = tree_node_flags | ImGuiTreeNodeFlags_Leaf
                            | ImGuiTreeNodeFlags_Bullet | ImGuiTreeNodeFlags_NoTreePushOnOpen
                            | selection.GetTreeNodeFlags();
        ImGui::PushID(row.id_seed);
        ImGui::TreeNodeEx("", bullet_flags, "Destination");
        ImGui::PopID();
        if (ImGui::IsItemClicked()) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
      }
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_REF)) {
        ImGui::Text("0x%016llX", row.resource.handle);
      }
      if (ImGui::TableSetColumnIndex(CAPTURE_PANE_COLUMN_INFO)) {
        reshade::api::resource_desc desc = {};
        bool is_swap_chain = false;
        bool upgraded = false;
        bool has_clone = false;
        const auto found_info = renodx::utils::resource::GetResourceInfo(row.resource, [&](const renodx::utils::resource::ResourceInfo& info) {
          desc = info.desc;
          is_swap_chain = info.is_swap_chain;
          upgraded = info.upgraded;
          has_clone = info.clone.handle != 0u;
        });
        if (found_info) {
          std::stringstream s;
          if (desc.type == reshade::api::resource_type::buffer) {
            s << "Buffer (" << desc.buffer.size << " bytes)";
          } else {
            s << desc.texture.format;
          }
          if (is_swap_chain) {
            ImGui::TextColored(ImVec4(0.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
          } else if (upgraded) {
            ImGui::TextColored(ImVec4(0.f, 1.f, 1.f, 1.f), "%s", s.str().c_str());
          } else if (has_clone) {
            ImGui::TextColored(ImVec4(1.f, 1.f, 0.f, 1.f), "%s", s.str().c_str());
          } else {
            ImGui::TextUnformatted(s.str().c_str());
          }
        }
      }
    };

    bool snapshot_layout_dirty = false;
    std::vector<int> collapsed_tree_rows;
    const auto render_capture_pane_rows = [&](int display_start, int display_end) -> int {
      int rendered_row_count = 0;
      std::vector<int> current_tree_stack;
      std::vector<bool> current_tree_stack_manual;

      const auto pop_snapshot_tree = [&](bool manual_push) {
        if (manual_push) {
          ImGui::Unindent();
          ImGui::PopID();
        } else {
          ImGui::TreePop();
        }
      };

      const auto push_snapshot_tree = [&](const SnapshotRow& row) {
        ImGui::PushID(row.id_seed);
        ImGui::Indent();
      };

      const auto get_ancestor_chain = [&](int row_model_index) {
        std::vector<int> chain;
        int parent_row_index = data->snapshot_rows[static_cast<size_t>(row_model_index)].parent_row_index;
        while (parent_row_index >= 0) {
          chain.push_back(parent_row_index);
          parent_row_index = data->snapshot_rows[static_cast<size_t>(parent_row_index)].parent_row_index;
        }
        std::reverse(chain.begin(), chain.end());
        return chain;
      };

      const auto has_collapsed_ancestor = [&](const std::vector<int>& chain) {
        for (const auto ancestor_row_index : chain) {
          if (std::ranges::find(collapsed_tree_rows, ancestor_row_index) != collapsed_tree_rows.end()) {
            return true;
          }
        }
        return false;
      };

      const auto sync_snapshot_tree_stack = [&](const std::vector<int>& target_chain) {
        size_t common_prefix = 0u;
        while (common_prefix < current_tree_stack.size()
               && common_prefix < target_chain.size()
               && current_tree_stack[common_prefix] == target_chain[common_prefix]) {
          ++common_prefix;
        }
        while (current_tree_stack.size() > common_prefix) {
          pop_snapshot_tree(current_tree_stack_manual.back());
          current_tree_stack.pop_back();
          current_tree_stack_manual.pop_back();
        }
        for (size_t i = common_prefix; i < target_chain.size(); ++i) {
          const auto& ancestor_row = data->snapshot_rows[static_cast<size_t>(target_chain[i])];
          push_snapshot_tree(ancestor_row);
          current_tree_stack.push_back(target_chain[i]);
          current_tree_stack_manual.push_back(true);
        }
      };

      for (int row_model_index = display_start; row_model_index < display_end; ++row_model_index) {
        const auto& row = data->snapshot_rows[static_cast<size_t>(row_model_index)];
        const auto ancestor_chain = get_ancestor_chain(row_model_index);
        if (has_collapsed_ancestor(ancestor_chain)) {
          continue;
        }

        sync_snapshot_tree_stack(ancestor_chain);
        ImGui::TableNextRow(ImGuiTableRowFlags_None, snapshot_row_height);
        ++rendered_row_count;
        current_model_row = row_model_index;

        bool next_tree_open = false;

        switch (row.kind) {
          case SnapshotRow::Kind::DRAW: {
            render_draw_row(row, next_tree_open);
            break;
          }
          case SnapshotRow::Kind::CONSTANT_BUFFER: {
            render_constant_buffer_row(row);
            break;
          }
          case SnapshotRow::Kind::SHADER: {
            render_shader_row(row);
            break;
          }
          case SnapshotRow::Kind::SRV: {
            render_srv_row(row, next_tree_open);
            break;
          }
          case SnapshotRow::Kind::SRV_RESOURCE: {
            render_srv_resource_row(row);
            break;
          }
          case SnapshotRow::Kind::SRV_DIMENSIONS: {
            render_srv_dimensions_row(row);
            break;
          }
          case SnapshotRow::Kind::UAV: {
            render_uav_row(row, next_tree_open);
            break;
          }
          case SnapshotRow::Kind::UAV_RESOURCE: {
            render_uav_resource_row(row);
            break;
          }
          case SnapshotRow::Kind::UAV_DIMENSIONS: {
            render_uav_dimensions_row(row);
            break;
          }
          case SnapshotRow::Kind::RTV: {
            render_rtv_row(row, next_tree_open);
            break;
          }
          case SnapshotRow::Kind::RTV_RESOURCE: {
            render_rtv_resource_row(row);
            break;
          }
          case SnapshotRow::Kind::RTV_DIMENSIONS: {
            render_rtv_dimensions_row(row);
            break;
          }
          case SnapshotRow::Kind::RTV_BLEND: {
            render_rtv_blend_row(row);
            break;
          }

          case SnapshotRow::Kind::RTV_WRITE_MASK: {
            render_rtv_write_mask_row(row);
            break;
          }
          case SnapshotRow::Kind::COPY_SOURCE: {
            render_copy_source_row(row);
            break;
          }
          case SnapshotRow::Kind::COPY_DESTINATION: {
            render_copy_destination_row(row);
            break;
          }
        }

        if (row.is_tree) {
          if (next_tree_open != row.cached_open) {
            snapshot_layout_dirty = true;
            if (!next_tree_open) {
              collapsed_tree_rows.push_back(row_model_index);
            }
          }
          if (next_tree_open) {
            current_tree_stack.push_back(row_model_index);
            current_tree_stack_manual.push_back(false);
          }
        }
      }

      while (!current_tree_stack.empty()) {
        pop_snapshot_tree(current_tree_stack_manual.back());
        current_tree_stack.pop_back();
        current_tree_stack_manual.pop_back();
      }

      return rendered_row_count;
    };
    const auto rebuild_snapshot_rows = [&]() {
      const auto get_tree_node_open_state = [&](int id_seed, bool default_open) {
        ImGui::PushID(id_seed);
        const ImGuiID state_id = ImGui::GetID("");
        ImGui::PopID();
        return ImGui::GetStateStorage()->GetInt(state_id, default_open ? 1 : 0) != 0;
      };

      data->snapshot_rows.clear();
      data->snapshot_rows.reserve(data->draw_details_list.size() * 8u);

      int row_index = 0x2000;
      const auto append_row = [&](SnapshotRow row) {
        data->snapshot_rows.push_back(row);
        return static_cast<int>(data->snapshot_rows.size()) - 1;
      };
      const auto append_shader_rows = [&](const DrawDetails& draw_details, int draw_index, int draw_row_index, int& row_index) {
        for (const auto& pipeline_bind : draw_details.pipeline_binds) {
          for (const auto& shader_hash : pipeline_bind.shader_hashes) {
            auto* shader_details = data->GetShaderDetails(shader_hash);
            switch (shader_details->shader_type) {
              case reshade::api::pipeline_stage::vertex_shader:
                if (!snapshot_pane_show_vertex_shaders) continue;
                break;
              case reshade::api::pipeline_stage::pixel_shader:
                if (!snapshot_pane_show_pixel_shaders) continue;
                break;
              case reshade::api::pipeline_stage::compute_shader:
                if (!snapshot_pane_show_compute_shaders) continue;
                break;
              default:
                break;
            }

            ++row_index;
            append_row({
                .kind = SnapshotRow::Kind::SHADER,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = row_index,
                .shader_hash = shader_hash,
                .draw_details = &draw_details,
                .pipeline_bind = &pipeline_bind,
            });
          }
        }
      };

      for (int draw_index = 0; draw_index < static_cast<int>(data->draw_details_list.size()); ++draw_index) {
        const auto& draw_details = data->draw_details_list[static_cast<size_t>(draw_index)];
        if (SupportsSnapshotSubmissionOrder(device->get_api())
            && !snapshot_pane_show_non_executed_command_lists
            && draw_details.HasUnknownSubmissionOrder()) {
          continue;
        }
        const bool draw_node_open = get_tree_node_open_state(draw_index, snapshot_pane_expand_all_nodes);
        const int draw_row_index = append_row({
            .kind = SnapshotRow::Kind::DRAW,
            .depth = 0,
            .parent_row_index = -1,
            .draw_index = draw_index,
            .id_seed = draw_index,
            .is_tree = true,
            .default_open = snapshot_pane_expand_all_nodes,
            .cached_open = draw_node_open,
            .draw_details = &draw_details,
        });

        if (draw_node_open) {
          for (const auto& [slot_space, buffer_range] : draw_details.constants) {
            const auto& slot = slot_space.first;
            const auto& space = slot_space.second;
            if (buffer_range.buffer.handle == 0u) continue;
            if (snapshot_pane_filter_resources_by_shader_use && draw_details.resource_binds.has_value()) {
              if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
                    return bind.type == ResourceBind::BindType::CBV && bind.slot == slot && bind.space == space;
                  })) {
                continue;
              }
            }
            ++row_index;
            append_row({
                .kind = SnapshotRow::Kind::CONSTANT_BUFFER,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = row_index,
                .slot = slot,
                .space = space,
                .draw_details = &draw_details,
                .buffer_range = &buffer_range,
            });
          }

          append_shader_rows(draw_details, draw_index, draw_row_index, row_index);

          for (const auto& [slot_space, resource_view_details] : draw_details.srv_binds) {
            const auto& slot = slot_space.first;
            const auto& space = slot_space.second;
            if (snapshot_pane_filter_resources_by_shader_use && draw_details.resource_binds.has_value()) {
              if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
                    return bind.type == ResourceBind::BindType::SRV && bind.slot == slot && bind.space == space;
                  })) {
                continue;
              }
            }

            ++row_index;
            const int srv_id_seed = row_index;
            const bool srv_node_open = get_tree_node_open_state(srv_id_seed, true);
            const int srv_row_index = append_row({
                .kind = SnapshotRow::Kind::SRV,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = srv_id_seed,
                .is_tree = true,
                .default_open = true,
                .cached_open = srv_node_open,
                .slot = slot,
                .space = space,
                .draw_details = &draw_details,
                .resource_view_details = &resource_view_details,
            });

            ++row_index;
            if (srv_node_open) {
              append_row({
                  .kind = SnapshotRow::Kind::SRV_RESOURCE,
                  .depth = 2,
                  .parent_row_index = srv_row_index,
                  .draw_index = draw_index,
                  .id_seed = row_index,
                  .draw_details = &draw_details,
                  .resource_view_details = &resource_view_details,
              });

              if (resource_view_details.resource_desc.texture.format != reshade::api::format::unknown) {
                ++row_index;
                append_row({
                    .kind = SnapshotRow::Kind::SRV_DIMENSIONS,
                    .depth = 2,
                    .parent_row_index = srv_row_index,
                    .draw_index = draw_index,
                    .id_seed = row_index,
                    .draw_details = &draw_details,
                    .resource_view_details = &resource_view_details,
                });
              }
            }
          }

          for (const auto& [slot_space, resource_view_details] : draw_details.uav_binds) {
            const auto& slot = slot_space.first;
            const auto& space = slot_space.second;
            if (snapshot_pane_filter_resources_by_shader_use && draw_details.resource_binds.has_value()) {
              if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
                    return bind.type == ResourceBind::BindType::UAV && bind.slot == slot && bind.space == space;
                  })) {
                continue;
              }
            }

            ++row_index;
            const int uav_id_seed = row_index;
            const bool uav_node_open = get_tree_node_open_state(uav_id_seed, true);
            const int uav_row_index = append_row({
                .kind = SnapshotRow::Kind::UAV,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = uav_id_seed,
                .is_tree = true,
                .default_open = true,
                .cached_open = uav_node_open,
                .slot = slot,
                .space = space,
                .draw_details = &draw_details,
                .resource_view_details = &resource_view_details,
            });

            ++row_index;
            if (uav_node_open) {
              append_row({
                  .kind = SnapshotRow::Kind::UAV_RESOURCE,
                  .depth = 2,
                  .parent_row_index = uav_row_index,
                  .draw_index = draw_index,
                  .id_seed = row_index,
                  .draw_details = &draw_details,
                  .resource_view_details = &resource_view_details,
              });

              if (resource_view_details.resource_desc.texture.format != reshade::api::format::unknown) {
                ++row_index;
                append_row({
                    .kind = SnapshotRow::Kind::UAV_DIMENSIONS,
                    .depth = 2,
                    .parent_row_index = uav_row_index,
                    .draw_index = draw_index,
                    .id_seed = row_index,
                    .draw_details = &draw_details,
                    .resource_view_details = &resource_view_details,
                });
              }
            }
          }
          for (const auto& [rtv_index, render_target] : draw_details.render_targets) {
            ++row_index;
            const int rtv_id_seed = row_index;
            const bool rtv_node_open = get_tree_node_open_state(rtv_id_seed, true);
            const int rtv_row_index = append_row({
                .kind = SnapshotRow::Kind::RTV,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = rtv_id_seed,
                .is_tree = true,
                .default_open = true,
                .cached_open = rtv_node_open,
                .rtv_index = rtv_index,
                .draw_details = &draw_details,
                .resource_view_details = &render_target,
            });

            ++row_index;
            if (rtv_node_open) {
              append_row({
                  .kind = SnapshotRow::Kind::RTV_RESOURCE,
                  .depth = 2,
                  .parent_row_index = rtv_row_index,
                  .draw_index = draw_index,
                  .id_seed = row_index,
                  .rtv_index = rtv_index,
                  .draw_details = &draw_details,
                  .resource_view_details = &render_target,
              });

              if (render_target.resource_desc.texture.format != reshade::api::format::unknown) {
                ++row_index;
                append_row({
                    .kind = SnapshotRow::Kind::RTV_DIMENSIONS,
                    .depth = 2,
                    .parent_row_index = rtv_row_index,
                    .draw_index = draw_index,
                    .id_seed = row_index,
                    .rtv_index = rtv_index,
                    .draw_details = &draw_details,
                    .resource_view_details = &render_target,
                });
              }

              if (draw_details.blend_desc.has_value()) {
                const auto& blend_desc = draw_details.blend_desc.value();
                if (blend_desc.blend_enable[rtv_index]) {
                  ++row_index;
                  append_row({
                      .kind = SnapshotRow::Kind::RTV_BLEND,
                      .depth = 2,
                      .parent_row_index = rtv_row_index,
                      .draw_index = draw_index,
                      .id_seed = row_index,
                      .rtv_index = rtv_index,
                      .draw_details = &draw_details,
                      .resource_view_details = &render_target,
                  });
                }

                if (blend_desc.render_target_write_mask[rtv_index] != 0xF) {
                  ++row_index;
                  append_row({
                      .kind = SnapshotRow::Kind::RTV_WRITE_MASK,
                      .depth = 2,
                      .parent_row_index = rtv_row_index,
                      .draw_index = draw_index,
                      .id_seed = row_index,
                      .rtv_index = rtv_index,
                      .draw_details = &draw_details,
                      .resource_view_details = &render_target,
                  });
                }
              }
            }
          }

          if (draw_details.copy_source.handle != 0u) {
            ++row_index;
            append_row({
                .kind = SnapshotRow::Kind::COPY_SOURCE,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = row_index,
                .draw_details = &draw_details,
                .resource = draw_details.copy_source,
            });
          }

          if (draw_details.copy_destination.handle != 0u) {
            ++row_index;
            append_row({
                .kind = SnapshotRow::Kind::COPY_DESTINATION,
                .depth = 1,
                .parent_row_index = draw_row_index,
                .draw_index = draw_index,
                .id_seed = row_index,
                .draw_details = &draw_details,
                .resource = draw_details.copy_destination,
            });
          }
        }

        ++row_index;
      }

      data->snapshot_row_layout_key = snapshot_row_layout_key;
      ++data->snapshot_rows_generation;
      data->snapshot_rows_valid = true;
    };

    // Shader rows only exist in the model when their parent draw's tree is
    // open. Force the target draw open so rebuild_snapshot_rows includes the
    // shader children we need to scroll to.
    if (snapshot_nav.IsPending() && snapshot_nav.HasShaderTarget()) {
      const int draw_count = static_cast<int>(data->draw_details_list.size());
      if (snapshot_nav.target_draw_index >= 0 && snapshot_nav.target_draw_index < draw_count) {
        ImGui::PushID(snapshot_nav.target_draw_index);
        ImGui::GetStateStorage()->SetInt(ImGui::GetID(""), 1);
        ImGui::PopID();
        data->snapshot_rows_valid = false;
      } else {
        snapshot_nav.Clear();
      }
    }
    if (!data->snapshot_rows_valid || data->snapshot_row_layout_key != snapshot_row_layout_key) {
      rebuild_snapshot_rows();
    }
    int rendered_row_count = 0;
    {
      ImGuiListClipper clipper;
      clipper.Begin(static_cast<int>(data->snapshot_rows.size()), snapshot_row_height);
      if (snapshot_nav.IsPending()) {
        int draw_row_idx = -1;
        int shader_row_idx = -1;

        for (int i = 0; i < static_cast<int>(data->snapshot_rows.size()); ++i) {
          const auto& r = data->snapshot_rows[static_cast<size_t>(i)];

          if (draw_row_idx < 0
              && r.kind == SnapshotRow::Kind::DRAW
              && r.draw_index == snapshot_nav.target_draw_index) {
            draw_row_idx = i;
          }

          if (snapshot_nav.HasShaderTarget()
              && r.kind == SnapshotRow::Kind::SHADER
              && r.draw_index == snapshot_nav.target_draw_index
              && r.shader_hash == snapshot_nav.target_shader_hash) {
            shader_row_idx = i;
          }

          if (draw_row_idx >= 0 && (snapshot_nav.target_shader_hash == 0 || shader_row_idx >= 0)) break;
        }

        if (draw_row_idx < 0) {
          snapshot_nav = {};
        } else {
          // If we searched and the shader row doesn't exist, fall back to
          // draw-level scroll.
          if (snapshot_nav.HasShaderTarget() && shader_row_idx < 0) {
            snapshot_nav.target_shader_hash = 0;
          }

          clipper.IncludeItemByIndex(draw_row_idx);
          if (shader_row_idx >= 0) clipper.IncludeItemByIndex(shader_row_idx);
        }
      }
      while (clipper.Step()) {
        rendered_row_count += render_capture_pane_rows(
            clipper.DisplayStart,
            clipper.DisplayEnd);
      }
    }

    if (rendered_row_count == 0 && !data->snapshot_rows.empty()) {
      rendered_row_count = render_capture_pane_rows(
          0,
          static_cast<int>(data->snapshot_rows.size()));
    }

    if (snapshot_layout_dirty) {
      data->snapshot_rows_valid = false;
    }

    ImGui::EndTable();
  }  // namespace
}

// Creates a selectable with the given label that jumps to the specified snapshot index
inline void CreateDrawIndexLink(const std::string& label, int draw_index, const ImVec4* color = nullptr) {
  if (color != nullptr) {
    ImGui::PushStyleColor(ImGuiCol_Text, *color);
  }
  if (ImGui::TextLink(label.c_str())) {
    setting_nav_item = 0;
    snapshot_nav.Clear();
    snapshot_nav.target_draw_index = draw_index;
  }
  if (color != nullptr) {
    ImGui::PopStyleColor();
  }
}

enum ShaderPaneColumns : uint8_t {
  SHADER_PANE_COLUMN_HASH,
  SHADER_PANE_COLUMN_TYPE,
  SHADER_PANE_COLUMN_ALIAS,
  SHADER_PANE_COLUMN_SOURCE,
  SHADER_PANE_COLUMN_SNAPSHOT,
  SHADER_PANE_COLUMN_OPTIONS,
  //
  SHADER_PANE_COLUMN_COUNT
};

void RenderShadersPane(reshade::api::device* device, DeviceData* data) {
  static ImGuiTreeNodeFlags tree_node_flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_SpanFullWidth;

  if (ImGui::BeginTable(
          "##ShadersPaneTable",
          SHADER_PANE_COLUMN_COUNT,
          ImGuiTableFlags_BordersInner | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY
              | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortMulti | ImGuiTableFlags_Hideable,
          ImVec2(0, 0))) {
    const auto char_width = ImGui::CalcTextSize("0").x;
    ImGui::TableSetupColumn("Hash", ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_WidthFixed, char_width * 10.f);
    ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthFixed, char_width * 6.0f);
    ImGui::TableSetupColumn("Alias", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthStretch, -1.f);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_WidthFixed, (char_width * 8.f) + 20.f);
    ImGui::TableSetupColumn("Snapshot", ImGuiTableColumnFlags_None | ImGuiTableColumnFlags_WidthFixed, char_width * 3.f);
    ImGui::TableSetupColumn("Options", ImGuiTableColumnFlags_NoHide | ImGuiTableColumnFlags_WidthFixed, 2.f * ((char_width * 4.f) + (ImGui::GetStyle().FramePadding.x * 2) + 8.f));
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    int cell_index_id = 0x10000;
    int current_snapshot_index = 0;

    std::unordered_set<uint32_t> drawn_hashes;

    auto draw_row = [&](ShaderDetails* shader_details, int snapshot_index = -1) {
      if (drawn_hashes.contains(shader_details->shader_hash)) return;
      switch (shader_details->shader_type) {
        case reshade::api::pipeline_stage::vertex_shader:
          if (!shaders_pane_show_vertex_shaders) return;
          break;
        case reshade::api::pipeline_stage::pixel_shader:
          if (!shaders_pane_show_pixel_shaders) return;
          break;
        case reshade::api::pipeline_stage::compute_shader:
          if (!shaders_pane_show_compute_shaders) return;
          break;
        default:
          break;
      }
      SettingSelection search = {.shader_hash = shader_details->shader_hash};
      auto& selection = GetSelection(search);

      // Undocumented ImGui Combo height
      const auto combo_height = ImGui::GetTextLineHeightWithSpacing();
      ImGui::TableNextRow(ImGuiTableRowFlags_None, combo_height);
      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_HASH)) {
        ImGui::PushID(cell_index_id++);

        // ImGui full size (0,0) applies to text not row
        // ImGui borders are always present, just transparent
        const auto row_border_size = 1;
        const auto selectable_height = combo_height + (2 * row_border_size);

        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0, 0.5f));
        if (ImGui::Selectable(
                std::format("0x{:08x}", shader_details->shader_hash).c_str(),
                selection.is_current,
                ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                ImVec2(0, selectable_height))) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
        ImGui::PopStyleVar();
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_ALIAS)) {
        ImGui::PushID(cell_index_id++);
        ImGui::AlignTextToFramePadding();
        if (!RenderFileAlias(shader_details->disk_shader)) {
          auto entrypoint = GetEntryPointForShaderDetails(device, data, shader_details);
          if (!entrypoint.empty() && entrypoint != "main") {
            ImGui::TextUnformatted(entrypoint.c_str());
          }
        }
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_TYPE)) {
        ImGui::PushID(cell_index_id++);
        if (shader_details->program_version.has_value()) {
          ImGui::Text("%s_%d_%d",
                      shader_details->program_version->GetKindAbbr(),
                      shader_details->program_version->GetMajor(),
                      shader_details->program_version->GetMinor());
        } else {
          bool drawn = false;
          switch (device->get_api()) {
            case reshade::api::device_api::opengl:
            case reshade::api::device_api::vulkan:
              switch (shader_details->shader_type) {
                case reshade::api::pipeline_stage::pixel_shader:
                  ImGui::Text("frag");
                  drawn = true;
                  break;
                case reshade::api::pipeline_stage::vertex_shader:
                  ImGui::Text("vert");
                  drawn = true;
                  break;
                case reshade::api::pipeline_stage::compute_shader:
                  ImGui::Text("comp");
                  drawn = true;
                  break;
                default:
                  break;
              }
              break;
            default:
              break;
          }
          if (!drawn) {
            std::stringstream s;
            s << shader_details->shader_type;
            ImGui::TextUnformatted(s.str().c_str());
          }
        }
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_SOURCE)) {  // Source
        ImGui::PushID(cell_index_id++);
        ImGui::SetNextItemWidth(ImGui::GetColumnWidth(2));
        if (shader_details->shader_source == ShaderDetails::ShaderSource::ORIGINAL_SHADER
            && shader_details->addon_shader.empty() && !shader_details->disk_shader.has_value()) {
          ImGui::TextDisabled("%s", ShaderDetails::SHADER_SOURCE_NAMES[0]);
        } else {
          if (ImGui::BeginCombo(
                  "",
                  ShaderDetails::SHADER_SOURCE_NAMES[static_cast<int>(shader_details->shader_source)],
                  ImGuiComboFlags_None)) {
            for (int i = 0; i < IM_ARRAYSIZE(ShaderDetails::SHADER_SOURCE_NAMES); ++i) {
              const bool is_selected = (i == static_cast<int>(shader_details->shader_source));

              ImGui::BeginDisabled(
                  (i == 1 && shader_details->addon_shader.empty())
                  || (i == 2 && !shader_details->HasCompiledDiskShader()));
              if (ImGui::Selectable(ShaderDetails::SHADER_SOURCE_NAMES[i], is_selected)) {
                // The disabled entries are the sources SetShaderSource refuses; the overlay holds the device data's lock.
                (void)SetShaderSource(device, shader_details, static_cast<ShaderDetails::ShaderSource>(i));
              }
              if (is_selected) {
                ImGui::SetItemDefaultFocus();
              }
              ImGui::EndDisabled();
            }
            ImGui::EndCombo();
          };
        }

        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_SNAPSHOT)) {  // Snapshot
        ImGui::PushID(cell_index_id++);
        if (snapshot_index != -1) {
          CreateDrawIndexLink(std::format("{:03}", snapshot_index), snapshot_index);
        }
        ImGui::PopID();
      }

      if (ImGui::TableSetColumnIndex(SHADER_PANE_COLUMN_OPTIONS)) {  // Options
        ImGui::PushID(cell_index_id++);

        auto color_vec4 = ImGui::GetStyleColorVec4(ImGuiCol_Button);
        if (shader_details->bypass_draw) {
          color_vec4 = {.5, .5, .5, color_vec4.w};
        }
        ImGui::PushStyleColor(ImGuiCol_Button, color_vec4);

        float text_size = std::max({
                              ImGui::CalcTextSize("Draw").x,
                              ImGui::CalcTextSize("More").x,
                          })
                          + (ImGui::GetStyle().FramePadding.x * 2);
        if (ImGui::Button("Draw", {text_size, 0})) {
          shader_details->bypass_draw = !shader_details->bypass_draw;
          if (shader_details->bypass_draw) {
            skip_draw_count.fetch_add(1u, std::memory_order_relaxed);
          } else {
            skip_draw_count.fetch_sub(1u, std::memory_order_relaxed);
          }
        }
        ImGui::PopStyleColor();

        ImGui::SameLine();

        if (ImGui::Button("More", {text_size, 0})) {
          ImGui::OpenPopup("###ShaderDetailsPopup");
        }
        if (ImGui::BeginPopup("###ShaderDetailsPopup")) {
          if (ImGui::Selectable("Copy Hash")) {
            ImGui::SetClipboardText(std::format("0x{:08X}", shader_details->shader_hash).c_str());
          }

          if (ImGui::Selectable("Dump Binary")) {
            renodx::utils::shader::dump::DumpShader(
                shader_details->shader_hash,
                shader_details->shader_data,
                shader_details->shader_type,
                "",
                device->get_api());
          }

          if (ImGui::Selectable("Locate Binary")) {
            auto dump_path = renodx::utils::shader::dump::GetShaderDumpPath(
                shader_details->shader_hash,
                shader_details->shader_data,
                shader_details->shader_type,
                "",
                device->get_api());
            renodx::utils::platform::OpenExplorerToFile(dump_path);
          }

          ImGui::BeginDisabled(!shader_details->disk_shader.has_value() || shader_details->disk_shader->file_path.empty());
          if (ImGui::Selectable("Edit Source")) {
            ShellExecute(nullptr, "open", shader_details->disk_shader->file_path.string().c_str(), nullptr, nullptr, SW_SHOW);
          }
          if (ImGui::Selectable("Locate Source")) {
            renodx::utils::platform::OpenExplorerToFile(shader_details->disk_shader->file_path);
          }
          ImGui::EndDisabled();

          ImGui::EndPopup();
        }

        ImGui::PopID();
      }
      drawn_hashes.emplace(shader_details->shader_hash);
    };

    for (auto& draw_details : data->draw_details_list) {
      for (const auto& pipeline_bind : draw_details.pipeline_binds) {
        for (const auto& shader_hash : pipeline_bind.shader_hashes) {
          if (shader_hash == 0u) continue;
          auto* shader_details = data->GetShaderDetails(shader_hash);
          draw_row(shader_details, current_snapshot_index);
        }
      }
      current_snapshot_index++;
    }

    for (auto& [shader_hash, shader_details] : data->shader_details) {
      draw_row(&shader_details);
    }

    ImGui::EndTable();
  }  // ShadersPaneTable
}

enum TexturePaneColumns : uint8_t {
  TEXTURE_PANE_COLUMN_HASH,
  TEXTURE_PANE_COLUMN_TYPE,
  TEXTURE_PANE_COLUMN_ALIAS,
  TEXTURE_PANE_COLUMN_SOURCE,
  TEXTURE_PANE_COLUMN_SNAPSHOT,
  TEXTURE_PANE_COLUMN_OPTIONS,
  //
  TEXTURE_PANE_COLUMN_COUNT
};

void RenderResourcesPane(reshade::api::device* device, DeviceData* data) {
  if (device == nullptr) return;
  const std::unordered_map<uint64_t, SnapshotResourceUsage>* usage_by_resource = nullptr;
  if (data != nullptr) {
    usage_by_resource = &data->resource_usage_by_handle;
  }

  const bool api_blocked =
      device->get_api() == reshade::api::device_api::d3d12
      || device->get_api() == reshade::api::device_api::vulkan;
  if (api_blocked) {
    ImGui::TextDisabled("Enable/Disable is blocked for this API (DX12/Vulkan).");
  }

  struct ResourceRow {
    reshade::api::resource resource = {0u};
    reshade::api::resource_desc desc;
    bool enabled = false;
    bool has_clone = false;
    bool is_swapchain = false;
    bool upgraded = false;
    int snapshot_index = -1;
    bool seen_srv = false;
    bool seen_uav = false;
    bool seen_rtv = false;
    bool can_enable = false;
    std::string blocked_reason;
    std::string reflection;
    std::optional<renodx::utils::resource::ResourceUploadSignature> initial_upload = std::nullopt;
    std::optional<renodx::utils::resource::ResourceUploadSignature> latest_upload = std::nullopt;
  };

  std::vector<ResourceRow> rows;
  renodx::utils::resource::ForEachResourceInfo([&](const auto& info) {
    if (info.device != device) return;
    if (info.destroyed || info.is_clone) return;
    if (info.desc.type == reshade::api::resource_type::unknown
        || info.desc.type == reshade::api::resource_type::buffer) {
      return;
    }

    const bool managed = IsDevkitCloneManagedResource(&info);
    const bool enabled = managed && info.clone_enabled;
    const bool has_clone = info.clone.handle != 0u;
    const SnapshotResourceUsage* usage = nullptr;
    if (usage_by_resource != nullptr) {
      if (const auto usage_it = usage_by_resource->find(info.resource.handle);
          usage_it != usage_by_resource->end()) {
        usage = &usage_it->second;
      }
    }
    const bool seen_srv = usage != nullptr && usage->seen_srv;
    const bool seen_uav = usage != nullptr && usage->seen_uav;
    const bool seen_rtv = usage != nullptr && usage->seen_rtv;
    const int snapshot_index = usage != nullptr ? usage->first_snapshot_index : -1;
    const bool is_snapshot_resource = seen_srv || seen_uav || seen_rtv;
    const bool is_cloned_resource = has_clone || enabled;

    // Only show resources that are part of the captured snapshot activity,
    // or resources that are currently cloned/clone-enabled.
    if (!is_snapshot_resource && !is_cloned_resource) return;

    ResourceRow row = {
        .resource = info.resource,
        .desc = info.desc,
        .enabled = enabled,
        .has_clone = has_clone,
        .is_swapchain = info.is_swap_chain,
        .upgraded = info.upgraded,
        .snapshot_index = snapshot_index,
        .seen_srv = seen_srv,
        .seen_uav = seen_uav,
        .seen_rtv = seen_rtv,
    };

    if (auto reflection = renodx::utils::trace::GetDebugName(device->get_api(), info.resource);
        reflection.has_value()) {
      row.reflection = reflection.value();
    }

    if (const auto* reason = GetResourceCloneToggleBlockedReason(device, &info, true);
        reason == nullptr) {
      row.can_enable = true;
    } else {
      row.can_enable = false;
      row.blocked_reason = reason;
    }

    row.initial_upload = info.initial_upload;
    row.latest_upload = info.latest_upload;

    rows.push_back(std::move(row));
  });

  std::ranges::sort(rows, [](const auto& lhs, const auto& rhs) {
    const bool lhs_has_snapshot = lhs.snapshot_index >= 0;
    const bool rhs_has_snapshot = rhs.snapshot_index >= 0;
    if (lhs_has_snapshot != rhs_has_snapshot) return lhs_has_snapshot > rhs_has_snapshot;
    if (lhs.snapshot_index != rhs.snapshot_index) return lhs.snapshot_index < rhs.snapshot_index;
    return lhs.resource.handle < rhs.resource.handle;
  });

  const auto active_count = std::ranges::count_if(rows, [](const auto& row) {
    return row.enabled;
  });

  ImGui::Text(
      "Active: %zu  Visible: %zu",
      active_count,
      rows.size());

  if (rows.empty()) {
    ImGui::TextDisabled("No snapshot or cloned resources.");
    return;
  }

  if (!ImGui::BeginTable(
          "##ResourceHotSwapTable",
          9,
          ImGuiTableFlags_BordersInner | ImGuiTableFlags_BordersV | ImGuiTableFlags_BordersOuterH
              | ImGuiTableFlags_Resizable | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_ScrollY
              | ImGuiTableFlags_Hideable,
          ImVec2(-4, -4))) {
    return;
  }

  const auto char_width = ImGui::CalcTextSize("0").x;
  ImGui::TableSetupColumn("Resource", ImGuiTableColumnFlags_WidthFixed, char_width * 18.f);
  ImGui::TableSetupColumn("Info", ImGuiTableColumnFlags_WidthFixed, char_width * 18.f);
  ImGui::TableSetupColumn("Dimensions", ImGuiTableColumnFlags_WidthFixed, char_width * 16.f);
  ImGui::TableSetupColumn("Upload", ImGuiTableColumnFlags_WidthFixed, char_width * 18.f);
  ImGui::TableSetupColumn("Replace", ImGuiTableColumnFlags_WidthFixed, char_width * 8.f);
  ImGui::TableSetupColumn("Seen", ImGuiTableColumnFlags_WidthFixed, char_width * 10.f);
  ImGui::TableSetupColumn("Snapshot", ImGuiTableColumnFlags_WidthFixed, char_width * 8.f);
  ImGui::TableSetupColumn("Reflection", ImGuiTableColumnFlags_WidthStretch, -1.f);
  ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, char_width * 20.f);
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableHeadersRow();

  ImGuiListClipper clipper;
  clipper.Begin(static_cast<int>(rows.size()));
  while (clipper.Step()) {
    for (int row_index = clipper.DisplayStart; row_index < clipper.DisplayEnd; ++row_index) {
      const auto& row = rows[static_cast<size_t>(row_index)];
      ImGui::PushID(static_cast<int>(row.resource.handle));
      ImGui::TableNextRow();
      SettingSelection search = {.resource_handle = row.resource.handle};
      auto& selection = GetSelection(search);

      if (ImGui::TableSetColumnIndex(0)) {
        const auto selectable_height = ImGui::GetTextLineHeightWithSpacing() + 2.f;
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.f, 0.5f));
        if (ImGui::Selectable(
                std::format("0x{:016X}", row.resource.handle).c_str(),
                selection.is_current,
                ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                ImVec2(0.f, selectable_height))) {
          MakeSelectionCurrent(selection);
          ImGui::SetItemDefaultFocus();
        }
        ImGui::PopStyleVar();
      }
      if (ImGui::TableSetColumnIndex(1)) {
        std::stringstream s;
        s << row.desc.texture.format;
        const ImVec4 swapchain_color = ImVec4(0.f, 1.f, 0.f, 1.f);
        const ImVec4 upgraded_color = ImVec4(0.f, 1.f, 1.f, 1.f);
        const ImVec4 cloned_color = ImVec4(1.f, 1.f, 0.f, 1.f);
        if (row.is_swapchain) {
          ImGui::TextColored(swapchain_color, "%s", s.str().c_str());
        } else if (row.upgraded) {
          ImGui::TextColored(upgraded_color, "%s", s.str().c_str());
        } else if (row.enabled) {
          ImGui::TextColored(cloned_color, "%s", s.str().c_str());
        } else {
          ImGui::TextUnformatted(s.str().c_str());
        }
      }
      if (ImGui::TableSetColumnIndex(2)) {
        if (row.desc.type == reshade::api::resource_type::texture_3d) {
          ImGui::Text("%dx%dx%d",
                      row.desc.texture.width,
                      row.desc.texture.height,
                      row.desc.texture.depth_or_layers);
        } else {
          ImGui::Text("%dx%d", row.desc.texture.width, row.desc.texture.height);
        }
      }
      if (ImGui::TableSetColumnIndex(3)) {
        RenderUploadSignatureCell(row.initial_upload, row.latest_upload);
      }
      if (ImGui::TableSetColumnIndex(4)) {
        RenderTextureReplaceabilityCell(row.desc, row.initial_upload);
      }
      if (ImGui::TableSetColumnIndex(5)) {
        std::stringstream seen;
        if (row.seen_rtv) seen << "RTV ";
        if (row.seen_srv) seen << "SRV ";
        if (row.seen_uav) seen << "UAV";
        if (seen.str().empty()) {
          ImGui::TextDisabled("-");
        } else {
          ImGui::TextUnformatted(seen.str().c_str());
        }
      }
      if (ImGui::TableSetColumnIndex(6)) {
        if (row.snapshot_index >= 0) {
          const ImVec4 swapchain_color = ImVec4(0.f, 1.f, 0.f, 1.f);
          const ImVec4 upgraded_color = ImVec4(0.f, 1.f, 1.f, 1.f);
          const ImVec4 cloned_color = ImVec4(1.f, 1.f, 0.f, 1.f);
          const ImVec4* link_color = nullptr;
          if (row.is_swapchain) {
            link_color = &swapchain_color;
          } else if (row.upgraded) {
            link_color = &upgraded_color;
          } else if (row.enabled) {
            link_color = &cloned_color;
          }
          CreateDrawIndexLink(std::format("{:03}", row.snapshot_index), row.snapshot_index, link_color);
        } else {
          ImGui::TextDisabled("-");
        }
      }
      if (ImGui::TableSetColumnIndex(7)) {
        if (!row.reflection.empty()) {
          ImGui::TextUnformatted(row.reflection.c_str());
        }
      }
      if (ImGui::TableSetColumnIndex(8)) {
        const bool can_toggle_clone = row.enabled || (!api_blocked && row.can_enable);
        auto color_vec4 = ImGui::GetStyleColorVec4(ImGuiCol_Button);
        if (!row.enabled) {
          color_vec4 = {0.5f, 0.5f, 0.5f, color_vec4.w};
        }
        ImGui::BeginDisabled(!can_toggle_clone);
        ImGui::PushStyleColor(ImGuiCol_Button, color_vec4);
        if (ImGui::Button("Clone")) {
          (void)SetResourceCloneHotSwapState(device, row.resource, !row.enabled);
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (!can_toggle_clone && ImGui::IsItemHovered()) {
          if (api_blocked) {
            ImGui::SetItemTooltip("Enable/Disable is blocked for this API (DX12/Vulkan).");
          } else if (!row.blocked_reason.empty()) {
            ImGui::SetItemTooltip("%s", row.blocked_reason.c_str());
          }
        }
      }

      ImGui::PopID();
    }
  }

  ImGui::EndTable();
}

void RenderShaderDefinesPane(reshade::api::device* device, DeviceData* data) {
  static ImGuiTreeNodeFlags tree_node_flags = ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_SpanFullWidth;
  if (ImGui::BeginTable(
          "##ShaderDefinesTable",
          3,
          ImGuiTableFlags_BordersInner | ImGuiTableFlags_BordersV | ImGuiTableFlags_BordersOuterH
              | ImGuiTableFlags_Resizable
              | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_ScrollY,
          ImVec2(-4, -4))) {
    ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_NoHide);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_NoHide);
    ImGui::TableSetupColumn("Options", ImGuiTableColumnFlags_NoHide);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    int row_index = 0;
    int cell_index_id = 0x8000;
    static std::vector<size_t> shader_define_remove_indexes;

    for (auto& [key, value] : setting_shader_defines) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::PushID(cell_index_id++);
      char temp_key[128] = "";
      key.copy(temp_key, 128);
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputText("", temp_key, 128, ImGuiInputTextFlags_CharsNoBlank)) {
        key.assign(temp_key);
        setting_shader_defines_changed = true;
      }
      ImGui::PopID();

      ImGui::TableNextColumn();
      ImGui::PushID(cell_index_id++);
      char temp_value[128] = "";
      value.copy(temp_value, 128);
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::InputText("", temp_value, 128, ImGuiInputTextFlags_CharsNoBlank)) {
        value.assign(temp_value);
        setting_shader_defines_changed = true;
      }
      ImGui::PopID();

      ImGui::TableNextColumn();
      ImGui::PushID(cell_index_id++);
      if (ImGui::Button("Remove")) {
        setting_shader_defines_changed = true;
        shader_define_remove_indexes.push_back(row_index);
      }
      ImGui::PopID();
      row_index++;
    }
    while (shader_define_remove_indexes.size() != 0) {
      auto remove_index = shader_define_remove_indexes.rbegin()[0];
      setting_shader_defines.erase(setting_shader_defines.begin() + remove_index);
      shader_define_remove_indexes.pop_back();
    }

    ImGui::TableNextRow();
    ImGui::BeginDisabled();
    ImGui::TableNextColumn();
    ImGui::PushID(cell_index_id++);
    ImGui::SetNextItemWidth(-FLT_MIN);
    char temp_key[128] = "";
    ImGui::InputText("", temp_key, 128, ImGuiInputTextFlags_CharsNoBlank);
    ImGui::PopID();

    ImGui::TableNextColumn();
    ImGui::PushID(cell_index_id++);
    char temp_value[128] = "";
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("", temp_value, 128, ImGuiInputTextFlags_CharsNoBlank);
    ImGui::PopID();
    ImGui::EndDisabled();

    ImGui::TableNextColumn();
    ImGui::PushID(cell_index_id++);
    if (ImGui::Button("Add")) {
      setting_shader_defines.emplace_back();
    }
    ImGui::PopID();

    ImGui::EndTable();
  }  // ShaderDefinesTable
}

template <typename T = bool>
void DrawSettingBoolCheckbox(const char* label, const char* key, T* value) {
  bool temp = *value;
  ImGui::PushID(key);
  if (ImGui::Checkbox(label, &temp)) {
    *value = temp;
    reshade::set_config_value(nullptr, "renodx-dev", key, temp);
  }
  ImGui::PopID();
}

template <typename T = uint32_t>
void DrawSettingUint32Textbox(const char* label, const char* key, T* value) {
  char temp[32] = "";
  uint32_t temp_value = *value;
  std::format("{}", temp_value).copy(temp, 32);

  ImGui::PushID(key);
  if (ImGui::InputText(label, temp, 32, ImGuiInputTextFlags_CharsDecimal)) {
    std::string temp_string = temp;
    auto pos = temp_string.find_last_not_of("\t\n\v\f\r ");
    if (pos != std::string_view::npos) {
      temp_string = {temp_string.data(), temp_string.data() + pos + 1};
    }

    if (temp_string.empty()) {
      temp_value = 0;
    } else {
      std::from_chars(temp_string.data(), temp_string.data() + temp_string.size(), temp_value);
    }
    *value = temp_value;
    reshade::set_config_value(nullptr, "renodx-dev", key, temp_value);
  }
  ImGui::PopID();
}

template <typename T = float>
void DrawSettingDecimalTextbox(const char* label, const char* key, T* value) {
  char temp[32] = "";
  T temp_value = *value;
  std::format("{}", temp_value).copy(temp, 32);

  ImGui::PushID(key);
  if (ImGui::InputText(label, temp, 32, ImGuiInputTextFlags_CharsDecimal)) {
    std::string temp_string = temp;
    auto pos = temp_string.find_last_not_of("\t\n\v\f\r ");
    if (pos != std::string_view::npos) {
      temp_string = {temp_string.data(), temp_string.data() + pos + 1};
    }

    if (temp_string.empty()) {
      temp_value = 0;
    } else {
      std::from_chars(temp_string.data(), temp_string.data() + temp_string.size(), temp_value);
    }
    *value = temp_value;
    reshade::set_config_value(nullptr, "renodx-dev", key, temp_value);
  }
  ImGui::PopID();
}

[[nodiscard]] bool BeginSettingsSection(const char* label, bool default_open = true) {
  ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth;
  if (default_open) {
    flags |= ImGuiTreeNodeFlags_DefaultOpen;
  }

  const bool open = ImGui::TreeNodeEx(label, flags);
  if (open) {
    ImGui::Unindent();
  }
  return open;
}

void EndSettingsSection() {
  ImGui::Indent();
  ImGui::TreePop();
}

struct SettingsDeviceOption {
  uint32_t index = 0u;
  DeviceData* device_data = nullptr;
  std::string label;
};

[[nodiscard]] DeviceData* RenderSettingsPane(
    reshade::api::device* device,
    DeviceData* data,
    const std::vector<SettingsDeviceOption>& device_options,
    uint32_t selected_device_index) {
  DeviceData* pending_selected_device_data = nullptr;
  if (BeginSettingsSection("Snapshot")) {
    DrawSettingBoolCheckbox("Trace With Snapshot", "SnapshotTraceWithSnapshot", &snapshot_trace_with_snapshot);
    DrawSettingBoolCheckbox("Show Vertex Shaders", "SnapshotPaneShowVertexShaders", &snapshot_pane_show_vertex_shaders);
    DrawSettingBoolCheckbox("Show Pixel Shaders", "SnapshotPaneShowPixelShaders", &snapshot_pane_show_pixel_shaders);
    DrawSettingBoolCheckbox("Show Compute Shaders", "SnapshotPaneShowComputeShaders", &snapshot_pane_show_compute_shaders);
    DrawSettingBoolCheckbox("Show Non-Executed Command Lists", "SnapshotPaneShowNonExecutedCommandLists", &snapshot_pane_show_non_executed_command_lists);
    DrawSettingBoolCheckbox("Expand All Nodes", "SnapshotPaneExpandAllNodes", &snapshot_pane_expand_all_nodes);
    DrawSettingBoolCheckbox("Filter Resources by Shader Use", "SnapshotPaneFilterResourcesByShaderUse", &snapshot_pane_filter_resources_by_shader_use);
    DrawSettingBoolCheckbox("Show Blends", "SnapshotPaneShowBlends", &snapshot_pane_show_blends);
    static std::string current_item;
    bool found_current_item = false;
    for (const auto& option : device_options) {
      if (selected_device_index == option.index) {
        current_item = option.label;
        found_current_item = true;
        break;
      }
    }
    if (!found_current_item) {
      current_item.clear();
    }

    if (!current_item.empty() && ImGui::BeginCombo("Select Device", current_item.c_str())) {
      for (const auto& option : device_options) {
        bool is_selected = (current_item == option.label);
        if (ImGui::Selectable(option.label.c_str(), is_selected)) {
          current_item = option.label;
          device_data_index = option.index;
          pending_selected_device_data = option.device_data;
        }
        if (is_selected) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }

    EndSettingsSection();
  }

  if (BeginSettingsSection("Shaders")) {
    auto tools_path_status = devkit_tools_path::GetStatus();
    char tools_temp[256] = "";
    std::snprintf(tools_temp, sizeof(tools_temp), "%s", tools_path_status.configured_path.string().c_str());

    if (ImGui::InputText("Tools Path", tools_temp, 256)) {
      auto temp_string = devkit_tools_path::TrimTrailingWhitespace(tools_temp);
      renodx::utils::shader::compiler::directx::SetToolsPath(temp_string);
      renodx::utils::shader::compiler::vulkan::SetToolsPath(temp_string);
      reshade::set_config_value(nullptr, "renodx-dev", "ToolsPath", temp_string.c_str());
      tools_path_status = devkit_tools_path::GetStatus();
    }

    char temp[256] = "";
    std::snprintf(temp, sizeof(temp), "%s", renodx::utils::shader::compiler::watcher::GetLivePath().c_str());

    if (ImGui::InputText("Live Path", temp, 256)) {
      auto temp_string = devkit_tools_path::TrimTrailingWhitespace(temp);
      renodx::utils::shader::compiler::watcher::SetLivePath(temp_string);
      reshade::set_config_value(nullptr, "renodx-dev", "LivePath", temp_string.c_str());
      EnsureDevkitOutputDirectories(temp_string);
      const auto boot_cache_entry_count = ReloadBootTextureCache(temp_string);
      if (boot_cache_entry_count > 0u) {
        renodx::utils::resource::replace::SetEnabled(true);
      }
    }

    const auto configured_live_path = renodx::utils::shader::compiler::watcher::GetLivePath();
    const auto boot_directory = GetEffectiveBootDirectory(configured_live_path);
    ImGui::Text("Boot Texture Cache: %llu", static_cast<unsigned long long>(GetBootTextureCacheEntryCount()));
    if (ImGui::IsItemHovered()) {
      ImGui::BeginTooltip();
      ImGui::TextUnformatted("Create-time texture replacements are loaded from:");
      ImGui::TextUnformatted(boot_directory.string().c_str());
      ImGui::EndTooltip();
    }
    if (ImGui::Button("Reload Boot Texture Cache")) {
      EnsureDevkitOutputDirectories(configured_live_path);
      const auto boot_cache_entry_count = ReloadBootTextureCache(configured_live_path);
      if (boot_cache_entry_count > 0u) {
        renodx::utils::resource::replace::SetEnabled(true);
      }
    }

    DrawSettingBoolCheckbox("Show Vertex Shaders", "ShadersPaneShowVertexShaders", &shaders_pane_show_vertex_shaders);
    DrawSettingBoolCheckbox("Show Pixel Shaders", "ShadersPaneShowPixelShaders", &shaders_pane_show_pixel_shaders);
    DrawSettingBoolCheckbox("Show Compute Shaders", "ShadersPaneShowComputeShaders", &shaders_pane_show_compute_shaders);

    EndSettingsSection();
  }

  if (BeginSettingsSection("Trace")) {
    DrawSettingBoolCheckbox("Trace All", "TraceAll", &renodx::utils::trace::trace_all);
    DrawSettingBoolCheckbox("Trace Pipeline Creation", "TracePipelineCreation", &renodx::utils::trace::trace_pipeline_creation);
    DrawSettingBoolCheckbox("Trace Descriptor Tables", "TraceDescriptorTables", &renodx::utils::descriptor::trace_descriptor_tables);
    DrawSettingBoolCheckbox("Trace Constant Buffers", "TraceConstantBuffers", &renodx::utils::constants::capture_constant_buffers);
    DrawSettingUint32Textbox("Trace Initial Frame Count", "TraceInitialFrameCount", &renodx::utils::trace::trace_initial_frame_count);

    EndSettingsSection();
  }

  if (BeginSettingsSection("Other")) {
    DrawSettingDecimalTextbox("FPS Limit", "FPSLimit", &renodx::utils::swapchain::fps_limit);
    DrawSettingBoolCheckbox("Watch Region: Copyable Vulkan Images (restart)", "WatchRegionCopySourceUsage", &watch_region_copy_source_usage);
    ImGui::SetItemTooltip("Adds copy-source usage to the game's Vulkan images so devkit_watch_region can measure them. Only images created after it is enabled: restart the game.");
    DrawSettingBoolCheckbox("Snapshot: Copyable Vulkan Uniform Buffers (restart)", "ConstantBufferCopySourceUsage", &constant_buffer_copy_source_usage);
    ImGui::SetItemTooltip("Adds copy-source usage to the game's Vulkan uniform buffers so snapshots can copy their values for devkit_get_draw. Only buffers created after it is enabled: restart the game.");

    EndSettingsSection();
  }

  if (BeginSettingsSection("Split-Screen Wipe")) {
    RenderSplitScreenControls(data);
    EndSettingsSection();
  }

  if (BeginSettingsSection("Device Proxy")) {
    bool changed = false;
    const bool is_d3d9_device = device != nullptr && device->get_api() == reshade::api::device_api::d3d9;
    const bool is_d3d9_ex = !is_d3d9_device || (data != nullptr && data->is_d3d9_ex);
    const bool dx9_proxy_controls_blocked = is_d3d9_device && !is_d3d9_ex;

    ImGui::SeparatorText("Compatibility");
    {
      bool force_dx9_ex = setting_device_proxy_force_dx9_ex;
      if (ImGui::Checkbox("Force DX9Ex (boot)", &force_dx9_ex)) {
        setting_device_proxy_force_dx9_ex = force_dx9_ex;
        reshade::set_config_value(
            nullptr,
            "renodx-dev",
            "SwapChainDeviceProxyForceDX9Ex",
            setting_device_proxy_force_dx9_ex);
        if (setting_device_proxy_force_dx9_ex) {
          reshade::log::message(
              reshade::log::level::info,
              "devkit::RenderDeviceProxySettings(Force DX9Ex enabled; restart required)");
        }
      }
      bool force_disable_flip = setting_device_proxy_force_disable_flip;
      if (ImGui::Checkbox("Force Disable Flip (boot)", &force_disable_flip)) {
        setting_device_proxy_force_disable_flip = force_disable_flip;
        reshade::set_config_value(
            nullptr,
            "renodx-dev",
            "SwapChainDeviceProxyForceDisableFlip",
            setting_device_proxy_force_disable_flip);
        reshade::log::message(
            reshade::log::level::info,
            setting_device_proxy_force_disable_flip
                ? "devkit::RenderDeviceProxySettings(Force Disable Flip enabled; restart required)"
                : "devkit::RenderDeviceProxySettings(Force Disable Flip disabled; restart required)");
      }
      if (is_d3d9_device) {
        ImGui::Text("D3D9Ex: %s", is_d3d9_ex ? "Yes" : "No");
        if (!is_d3d9_ex) {
          ImGui::TextColored(
              ImVec4(1.f, 0.45f, 0.25f, 1.f),
              "Device Proxy controls are unavailable on D3D9 (non-Ex).");
          ImGui::TextUnformatted("Enable Force DX9Ex and restart the game.");
        }
      }
    }

    if (dx9_proxy_controls_blocked) {
      ImGui::BeginDisabled();
    }
    const auto end_proxy_section = [&]() {
      if (dx9_proxy_controls_blocked) {
        ImGui::EndDisabled();
      }
      EndSettingsSection();
    };

    ImGui::SeparatorText("Mode");
    {
      const bool shared_proxy_active = IsSharedDeviceProxyActive();
      const bool is_enabled = IsDevkitDeviceProxyModeEnabled() && shared_proxy_active;
      const bool route_forced = IsDeviceProxySeparateHwndForced(data);
      const auto active_route = ResolveEffectiveDeviceProxyHwndRoute(data);
      const bool lock_mode_dropdown =
          is_enabled
          && active_route == DeviceProxyHwndRoute::SAME_HWND;

      DeviceProxyMode ui_mode = setting_device_proxy_mode;

      if (lock_mode_dropdown) {
        ImGui::BeginDisabled();
      }

      int mode_index = static_cast<int>(ui_mode);
      if (ImGui::BeginCombo("Proxy Mode", GetDeviceProxyModeText(ui_mode))) {
        if (ImGui::Selectable(
                GetDeviceProxyModeText(DeviceProxyMode::NONE),
                mode_index == static_cast<int>(DeviceProxyMode::NONE))) {
          mode_index = static_cast<int>(DeviceProxyMode::NONE);
        }

        if (route_forced) {
          ImGui::BeginDisabled();
        }
        if (ImGui::Selectable(
                GetDeviceProxyModeText(DeviceProxyMode::CURRENT_WINDOW),
                mode_index == static_cast<int>(DeviceProxyMode::CURRENT_WINDOW))) {
          mode_index = static_cast<int>(DeviceProxyMode::CURRENT_WINDOW);
        }
        if (route_forced && ImGui::IsItemHovered()) {
          ImGui::SetItemTooltip("Unavailable on flip swapchains.");
        }
        if (route_forced) {
          ImGui::EndDisabled();
        }

        if (ImGui::Selectable(
                GetDeviceProxyModeText(DeviceProxyMode::NEW_WINDOW),
                mode_index == static_cast<int>(DeviceProxyMode::NEW_WINDOW))) {
          mode_index = static_cast<int>(DeviceProxyMode::NEW_WINDOW);
        }

        ImGui::EndCombo();
      }

      if (shared_proxy_active && !IsDevkitDeviceProxyModeEnabled()) {
        ImGui::TextUnformatted("External device proxy is active.");
      }

      if (lock_mode_dropdown) {
        if (ImGui::IsItemHovered()) {
          ImGui::SetItemTooltip("Current Window is locked this session.");
        }
        ImGui::EndDisabled();
      }

      const auto selected_mode =
          static_cast<DeviceProxyMode>(std::clamp(mode_index, 0, 2));

      if (selected_mode != ui_mode) {
        setting_device_proxy_mode = selected_mode;

        if (selected_mode == DeviceProxyMode::NONE) {
          if (is_enabled) {
            renodx::utils::device_proxy::SetProxyRemovePending(true);
            g_device_proxy_reenable_pending = false;
            g_device_proxy_overlay_abort_requested = true;
            reshade::log::message(
                reshade::log::level::info,
                "devkit::RenderDeviceProxySettings(queued proxy teardown: reason=mode changed to None)");
            end_proxy_section();
            return pending_selected_device_data;
          }
          changed = true;
        } else {
          if (selected_mode == DeviceProxyMode::CURRENT_WINDOW && route_forced) {
            reshade::log::message(
                reshade::log::level::warning,
                "devkit::RenderDeviceProxySettings(rejected Current Window mode: host swapchain is flip)");
            setting_device_proxy_mode = DeviceProxyMode::NEW_WINDOW;
            changed = true;
            end_proxy_section();
            return pending_selected_device_data;
          }

          if (is_enabled) {
            renodx::utils::device_proxy::SetProxyRemovePending(true);
            g_device_proxy_reenable_pending = true;
            g_device_proxy_overlay_abort_requested = true;
            std::stringstream s;
            s << "devkit::RenderDeviceProxySettings(queued proxy teardown: reason=mode route change";
            s << ", new_mode=" << GetDeviceProxyModeText(selected_mode);
            s << ", reenable_pending=true)";
            reshade::log::message(reshade::log::level::info, s.str().c_str());
            end_proxy_section();
            return pending_selected_device_data;
          }

          if (renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed)) {
            g_device_proxy_reenable_pending = true;
            reshade::log::message(
                reshade::log::level::info,
                "devkit::RenderDeviceProxySettings(enable requested while teardown pending; deferring re-enable)");
            changed = true;
            end_proxy_section();
            return pending_selected_device_data;
          }

          if (!PrepareDeviceProxyActivation(data)) {
            renodx::utils::device_proxy::SetProxyRemovePending(false);
            renodx::utils::device_proxy::SetProxyEnabled(false);
            g_device_proxy_reenable_pending = false;
            g_device_proxy_active_hwnd_route.reset();
            changed = true;
            end_proxy_section();
            return pending_selected_device_data;
          }

          if (device != nullptr
              && device->get_api() == reshade::api::device_api::d3d9
              && data != nullptr
              && data->runtime != nullptr) {
            (void)data->runtime->open_overlay(false, reshade::api::input_source::none);
          }

          renodx::utils::device_proxy::SetProxyRemovePending(false);
          renodx::utils::device_proxy::SetProxyEnabled(true);
          g_device_proxy_reenable_pending = false;
          changed = true;
        }
      }
    }
    {
      bool wait_idle = renodx::utils::device_proxy::device_proxy_wait_idle_destination;
      if (ImGui::Checkbox("Proxy Wait Idle", &wait_idle)) {
        renodx::utils::device_proxy::device_proxy_wait_idle_destination = wait_idle;
        reshade::set_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyProxyWaitIdle", wait_idle);
        changed = true;
      }
    }

    ImGui::SeparatorText("Output");
    {
      int index = static_cast<int>(setting_device_proxy_output_mode);
      const char* labels[] = {"sRGB", "HDR10", "scRGB"};
      if (ImGui::Combo("Output Mode", &index, labels, IM_ARRAYSIZE(labels))) {
        const bool was_active = IsDevkitDeviceProxyModeEnabled() && IsSharedDeviceProxyActive();
        setting_device_proxy_output_mode = static_cast<uint32_t>(std::clamp(index, 0, 2));
        reshade::set_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyOutputMode", setting_device_proxy_output_mode);
        if (was_active) {
          renodx::utils::device_proxy::SetProxyRemovePending(true);
          g_device_proxy_reenable_pending = true;
          const auto mode = ResolveDeviceProxyOutputModeConfig();
          std::stringstream s;
          s << "devkit::RenderDeviceProxySettings(queued proxy teardown: reason=output mode change";
          s << ", new_mode=" << mode.output_mode_name;
          s << ", reenable_pending=true)";
          reshade::log::message(reshade::log::level::info, s.str().c_str());
        }
        changed = true;
      }
    }

    ImGui::SeparatorText("Shaders");
    {
      bool use_custom = setting_device_proxy_use_custom_shaders;
      if (ImGui::Checkbox("Use Custom FXC Shaders", &use_custom)) {
        setting_device_proxy_use_custom_shaders = use_custom;
        reshade::set_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyUseCustomShaders", use_custom);
        changed = true;
      }
    }
    {
      ImGui::TextUnformatted("Custom proxy shaders load from Live Path when present:");
      ImGui::BulletText("%s", DEVICE_PROXY_VERTEX_SHADER_FILENAME);
      ImGui::BulletText("%s", DEVICE_PROXY_PIXEL_SHADER_FILENAME);
    }
    if (ImGui::Button("Compile FXC Shaders")) {
      if (CompileDeviceProxyShadersFromFiles() && setting_device_proxy_use_custom_shaders) {
        changed = true;
      }
    }
    ImGui::SameLine();
    if (ImGui::Button("Compile + Apply")) {
      if (CompileDeviceProxyShadersFromFiles()) {
        changed = true;
      }
    }
    if (setting_device_proxy_use_custom_shaders && !setting_device_proxy_compile_error.empty()) {
      ImGui::TextColored(
          ImVec4(1.f, 0.25f, 0.25f, 1.f),
          "Compile Error: %s",
          setting_device_proxy_compile_error.c_str());
    } else if (setting_device_proxy_use_custom_shaders
               && !setting_device_proxy_vertex_shader_blob.empty()
               && !setting_device_proxy_pixel_shader_blob.empty()) {
      ImGui::Text(
          "Custom shader bytecode ready (vs=%zu, ps=%zu)",
          setting_device_proxy_vertex_shader_blob.size(),
          setting_device_proxy_pixel_shader_blob.size());
    } else {
      ImGui::TextUnformatted("Using embedded proxy shaders.");
    }

    if (changed) {
      ApplyDeviceProxySettings();
    }

    end_proxy_section();
  }

  if (g_device_proxy_overlay_abort_requested) return pending_selected_device_data;

  return pending_selected_device_data;
}

void RenderInfoPane(reshade::api::device* device, DeviceData* data) {
  if (BeginSettingsSection("Overview")) {
    std::size_t tracked_descriptor_heap_count = 0u;
    std::size_t tracked_descriptor_slot_count = 0u;
    std::size_t tracked_descriptor_capacity = 0u;
    std::size_t tracked_descriptor_ram_bytes = 0u;
    if (device != nullptr) {
      if (auto* descriptor_data = renodx::utils::data::Get<renodx::utils::descriptor::DeviceData>(device);
          descriptor_data != nullptr) {
        const std::shared_lock descriptor_lock(descriptor_data->mutex);
        tracked_descriptor_heap_count = descriptor_data->heaps.size();
        for (const auto& [heap_handle, heap_data] : descriptor_data->heaps) {
          (void)heap_handle;
          tracked_descriptor_slot_count += heap_data.size();
          tracked_descriptor_capacity += heap_data.capacity();
        }
        tracked_descriptor_ram_bytes =
            tracked_descriptor_capacity * sizeof(renodx::utils::descriptor::DescriptorHeapSlot);
      }
    }

    if (device != nullptr) {
      ImGui::Text(
          "Device: %p (%d)",
          device,
          static_cast<int>(device->get_api()));
    } else {
      ImGui::TextUnformatted("Device: not selected");
    }

    if (data != nullptr) {
      ImGui::Text("Captured Draws: %zu", data->draw_details_list.size());
      ImGui::Text("Tracked Shaders: %zu", data->shader_details.size());
      ImGui::Text("Tracked Pipelines: %zu", data->live_pipelines.size());
    }
    ImGui::Text(
        "Tracked Descriptor Heaps: %zu heaps, %zu slots, ~%.2f MiB",
        tracked_descriptor_heap_count,
        tracked_descriptor_slot_count,
        static_cast<double>(tracked_descriptor_ram_bytes) / (1024.0 * 1024.0));

    ImGui::Text("%s", (std::string("Build: ") + __DATE__ + " " + renodx::utils::date::ISO_DATE_TIME).c_str());
    EndSettingsSection();
  }

  if (BeginSettingsSection("MCP")) {
    const auto pipe_name = NarrowAscii(devkit_mcp_session.server.GetPipeName());
    const reshade::api::device* active_snapshot_device = snapshot_device;
    const reshade::api::device* queued_snapshot_device = snapshot_queued_device;

    ImGui::Text("Server: %s", devkit_mcp_session.server.IsRunning() ? "Running" : "Stopped");
    ImGui::Text("Client: %s", devkit_mcp_session.server.IsConnected() ? "Connected" : "Waiting");
    ImGui::Text("Pipe: %s", pipe_name.empty() ? "<unset>" : pipe_name.c_str());
    ImGui::Text("Registered Tools: %zu", devkit_mcp_session.server.GetToolCount());

    if (device != nullptr) {
      ImGui::Text("Selected Device: %p", device);
    } else {
      ImGui::TextUnformatted("Selected Device: not selected");
    }

    ImGui::Text(
        "Snapshot State: %s%s",
        active_snapshot_device == nullptr ? "Idle" : "Capturing",
        queued_snapshot_device == nullptr ? "" : " (queued)");

    EndSettingsSection();
  }

  if (BeginSettingsSection("Swapchain Proxy")) {
    const bool proxy_enabled =
        renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)
        && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed);
    const bool proxy_teardown_pending =
        renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed);
    const auto output_mode = ResolveDeviceProxyOutputModeConfig();
    const char* proxy_state = "Disabled";
    if (proxy_teardown_pending) {
      proxy_state = "Tearing Down";
    } else if (proxy_enabled) {
      proxy_state = "Enabled";
    }
    const bool dx9ex_upgrade_applied =
        renodx::utils::device_upgrade::shared.data->dx9ex_upgrade_applied.load(std::memory_order_relaxed);
    const bool dx9ex_upgrade_requested =
        renodx::utils::device_upgrade::shared.data->dx9ex_upgrade_requested.load(std::memory_order_relaxed);
    const char* dx9ex_upgrade_state = "Inactive";
    if (dx9ex_upgrade_applied) {
      dx9ex_upgrade_state = "Applied";
    } else if (dx9ex_upgrade_requested) {
      dx9ex_upgrade_state = "Requested";
    }

    ImGui::Text("State: %s", proxy_state);
    ImGui::Text("DX9Ex Upgrade: %s", dx9ex_upgrade_state);
    ImGui::Text("Output: %s", output_mode.output_mode_name);

    if (data != nullptr && data->primary_swapchain_desc.has_value()) {
      const auto& primary_desc = data->primary_swapchain_desc.value();
      ImGui::Text(
          "Primary Swapchain: mode=0x%X (%s), size=%ux%u, hwnd=%p",
          primary_desc.present_mode,
          data->primary_swapchain_is_flip ? "flip" : "non-flip/unknown",
          primary_desc.back_buffer.texture.width,
          primary_desc.back_buffer.texture.height,
          data->primary_swapchain_hwnd);
    } else {
      ImGui::TextUnformatted("Primary Swapchain: not tracked yet");
    }

    ImGui::Text(
        "Proxy Device: %s",
        renodx::utils::device_proxy::proxy_device_reshade == nullptr ? "Not created" : "Ready");
    ImGui::Text(
        "Proxy Swapchain: %s",
        renodx::utils::device_proxy::proxy_swap_chain == nullptr ? "Not created" : "Ready");
    ImGui::Text(
        "Proxy HWND Override: %s",
        FormatHandle(renodx::utils::device_proxy::local_proxy_swapchain_hwnd_override).c_str());
    ImGui::Text(
        "Proxy Output Window: %p",
        g_device_proxy_output_window);

    EndSettingsSection();
  }
}

void RenderShaderViewDisassembly(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  std::string disassembly_string;
  bool ok = ComputeDisassemblyForShaderDetails(device, data, shader_details);

  if (ok) {
    disassembly_string.assign(std::get<std::string>(shader_details->disassembly));
  } else {
    disassembly_string.assign(std::get<std::exception>(shader_details->disassembly).what());
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(192, 0, 0, 255));
  }

  ImGui::InputTextMultiline(
      "##disassemblyCode",
      const_cast<char*>(disassembly_string.c_str()),
      disassembly_string.length(),
      ImVec2(-4, -4),
      ImGuiInputTextFlags_ReadOnly);
  if (!ok) {
    ImGui::PopStyleColor();
  }
}

void RenderShaderViewLive(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  std::string live_string;
  bool failed = false;
  if (shader_details->disk_shader.has_value()) {
    if (!shader_details->disk_shader->IsCompilationOK()) {
      live_string = shader_details->disk_shader->GetCompilationException().what();
    } else if (shader_details->disk_shader->is_hlsl
               || shader_details->disk_shader->is_glsl
               || shader_details->disk_shader->is_slang) {
      try {
        live_string = renodx::utils::path::ReadTextFile(shader_details->disk_shader->file_path);
      } catch (std::exception& e) {
        live_string = e.what();
        failed = true;
      }
    }
  }
  if (failed) {
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(192, 0, 0, 255));
  }
  ImGui::InputTextMultiline(
      std::format("##shader_view_live_0x{:08x}", shader_details->shader_hash).c_str(),
      const_cast<char*>(live_string.c_str()),
      live_string.length() + 1,
      ImVec2(-4, -4),
      ImGuiInputTextFlags_ReadOnly);
  if (failed) {
    ImGui::PopStyleColor();
  }
}

void RenderShaderViewDecompilation(reshade::api::device* device, DeviceData* data, ShaderDetails* shader_details) {
  std::string decompilation_string;
  bool failed = !ComputeDecompilationForShaderDetails(device, data, shader_details);

  if (std::holds_alternative<std::exception>(shader_details->decompilation)) {
    decompilation_string.assign(std::get<std::exception>(shader_details->decompilation).what());
    failed = true;
  } else if (std::holds_alternative<std::string>(shader_details->decompilation)) {
    decompilation_string.assign(std::get<std::string>(shader_details->decompilation));
  }

  if (failed) {
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(192, 0, 0, 255));
  }
  ImGui::InputTextMultiline(
      "##decompilationCode",
      const_cast<char*>(decompilation_string.c_str()),
      decompilation_string.length() + 1,
      ImVec2(-4, -4),
      ImGuiInputTextFlags_ReadOnly);
  if (failed) {
    ImGui::PopStyleColor();
  }
}

// Returns false selection is to be removed
void RenderShaderView(reshade::api::device* device, DeviceData* data, SettingSelection& selection) {
  ImGui::PushID(std::format("##shader_view_tab_0x{:08x}", selection.shader_hash).c_str());
  auto style = ImGui::GetStyleColorVec4(ImGuiCol_Text);
  if (!selection.is_pinned) {
    style.w *= 0.5f;
  } else if (selection.is_current) {
  }
  ImGui::PushStyleColor(ImGuiCol_Text, style);
  bool open = ImGui::BeginTabItem(
      std::format("0x{:08x}", selection.shader_hash).c_str(),
      &selection.is_alive,
      selection.GetTabItemFlags());

  ImGui::PopStyleColor();
  ImGui::PopID();

  if (ImGui::IsItemClicked()) {
    MakeSelectionCurrent(selection);
  }
  if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    selection.is_pinned = true;
  }

  if (open) {
    if (ImGui::BeginChild(
            std::format("##shader_view_tab_child_0x{:08x}", selection.shader_hash).c_str(),
            ImVec2(0, 0))) {
      auto* shader_details = data->GetShaderDetails(selection.shader_hash);

      switch (selection.shader_view) {
        case 0:
          RenderShaderViewDisassembly(device, data, shader_details);
          break;
        case 1:
          RenderShaderViewLive(device, data, shader_details);
          break;
        case 2:
          RenderShaderViewDecompilation(device, data, shader_details);
        default:
          break;
      }
    }
    ImGui::EndChild();
    ImGui::EndTabItem();
  }
}
void RenderResourceViewHistory(reshade::api::device* device, DeviceData* data, reshade::api::resource resource) {
  auto current_snapshot_index = 0;
  for (auto& draw_details : data->draw_details_list) {
    for (auto& [slot_space, resource_view_details] : draw_details.srv_binds) {
      const auto& slot = slot_space.first;
      const auto& space = slot_space.second;
      if (resource_view_details.resource.handle != resource.handle) continue;
      if (draw_details.resource_binds.has_value()) {
        if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
              return bind.type == ResourceBind::BindType::SRV && bind.slot == slot && bind.space == space;
            })) {
          continue;
        }
      }
      if (space == 0) {
        CreateDrawIndexLink(
            std::format("Snapshot {:03d}", current_snapshot_index),
            current_snapshot_index);
        ImGui::SameLine();
        ImGui::Text(": T%d", slot);
      } else {
        CreateDrawIndexLink(
            std::format("Snapshot {:03d}", current_snapshot_index),
            current_snapshot_index);
        ImGui::SameLine();
        ImGui::Text(": T%d,space%d", slot, space);
      }
    }
    for (const auto& [slot_space, resource_view_details] : draw_details.uav_binds) {
      const auto& slot = slot_space.first;
      const auto& space = slot_space.second;
      if (resource_view_details.resource.handle != resource.handle) continue;
      if (draw_details.resource_binds.has_value()) {
        if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
              return bind.type == ResourceBind::BindType::UAV && bind.slot == slot && bind.space == space;
            })) {
          continue;
        }
      }
      if (space == 0) {
        CreateDrawIndexLink(
            std::format("Snapshot {:03d}", current_snapshot_index),
            current_snapshot_index);
        ImGui::SameLine();
        ImGui::Text(": U%d", slot);
      } else {
        CreateDrawIndexLink(
            std::format("Snapshot {:03d}", current_snapshot_index, slot, space),
            current_snapshot_index);
        ImGui::SameLine();
        ImGui::Text(": U%d,space%d", slot, space);
      }
    }
    for (const auto& [slot, resource_view_details] : draw_details.render_targets) {
      if (resource_view_details.resource.handle != resource.handle) continue;
      CreateDrawIndexLink(
          std::format("Snapshot {:03d}", current_snapshot_index, slot),
          current_snapshot_index);
      ImGui::SameLine();
      ImGui::Text(": RTV%d", slot);
    }
    if (draw_details.copy_source == resource.handle) {
      CreateDrawIndexLink(
          std::format("Snapshot {:03d}", current_snapshot_index),
          current_snapshot_index);
      ImGui::SameLine();
      ImGui::Text(": Copy Source");
    }
    if (draw_details.copy_destination == resource.handle) {
      CreateDrawIndexLink(
          std::format("Snapshot {:03d}", current_snapshot_index),
          current_snapshot_index);
      ImGui::SameLine();
      ImGui::Text(": Copy Destination");
    }

    current_snapshot_index++;
  }
}

void RenderResourceViewPreview(reshade::api::device* device, DeviceData* data, reshade::api::resource resource) {
  reshade::api::resource clone = {0u};
  reshade::api::resource_desc desc = {};
  bool destroyed = false;
  const auto found_info = renodx::utils::resource::GetResourceInfo(resource, [&](const renodx::utils::resource::ResourceInfo& info) {
    clone = info.clone;
    desc = info.desc;
    destroyed = info.destroyed;
  });
  if (!found_info || destroyed) return;
  if (desc.type == reshade::api::resource_type::buffer) return;

  if (clone.handle != 0u) {
    RenderResourceViewPreview(device, data, clone);
    return;
  }

  reshade::api::format format = reshade::api::format_to_default_typed(desc.texture.format);
  switch (desc.texture.format) {
    case reshade::api::format::b10g10r10a2_typeless:
      format = reshade::api::format::b10g10r10a2_unorm;
      break;
    case reshade::api::format::r8g8b8a8_typeless:
      format = reshade::api::format::r8g8b8a8_unorm;
      break;
    case reshade::api::format::r16g16b16a16_typeless:
      format = reshade::api::format::r16g16b16a16_float;
      break;
    default:
      break;
  }
  if (format == reshade::api::format::unknown) {
    return;
  }
  bool is_valid = (desc.type == reshade::api::resource_type::texture_2d
                   || desc.type == reshade::api::resource_type::surface);
  if (!is_valid) return;

  auto srvs = data->preview_srvs[resource.handle];

  reshade::api::resource_view srv = {0};
  auto pair = srvs.find(format);
  if (pair == srvs.end()) {
    device->create_resource_view(
        resource,
        reshade::api::resource_usage::shader_resource,
        reshade::api::resource_view_desc(format),
        &srv);
    if (srv.handle != 0) {
      srvs[format] = srv;
    } else {
      assert(false);
      return;
    }
  } else {
    if (destroyed) {
      device->destroy_resource_view(srv);
      srvs.erase(pair);
      return;
    }
    srv = pair->second;
  }

  auto available_size = ImGui::GetContentRegionAvail();
  auto output_size = ImVec2(
      static_cast<float>(desc.texture.width),
      static_cast<float>(desc.texture.height));
  auto x_overage = output_size.x - available_size.x;
  auto y_overage = output_size.y - available_size.y;
  auto scale = 1.f;
  if (x_overage > y_overage) {
    if (x_overage > 0) {
      scale = available_size.x / output_size.x;
    }
  } else if (y_overage > 0) {
    scale = available_size.y / output_size.y;
  }

  output_size.x *= scale;
  output_size.y *= scale;

  ImGui::Image(srv.handle, output_size, ImVec2(0, 0), ImVec2(1, 1));
}

void RenderResourceCloneHotSwapControls(reshade::api::device* device, const reshade::api::resource& resource) {
  auto* info = TryGetTrackedResourceInfo(resource);
  const auto* blocked_enable_reason = GetResourceCloneToggleBlockedReason(device, info, true);
  const bool is_managed = IsDevkitCloneManagedResource(info);
  const bool is_enabled = is_managed && info->clone_enabled;

  if (is_enabled) {
    ImGui::Text("Clone HotSwap: Enabled");
  } else if (is_managed) {
    ImGui::Text("Clone HotSwap: Disabled");
  } else {
    ImGui::Text("Clone HotSwap: Not Enabled");
  }

  if (is_enabled) {
    if (ImGui::Button("Disable Clone HotSwap")) {
      (void)SetResourceCloneHotSwapState(device, resource, false);
    }
  } else {
    ImGui::BeginDisabled(blocked_enable_reason != nullptr);
    if (ImGui::Button("Enable Clone HotSwap")) {
      (void)SetResourceCloneHotSwapState(device, resource, true);
    }
    ImGui::EndDisabled();
  }

  if (blocked_enable_reason != nullptr && !is_enabled) {
    ImGui::TextDisabled("%s", blocked_enable_reason);
  }
}

// Returns false selection is to be removed
void RenderResourceView(reshade::api::device* device, DeviceData* data, SettingSelection& selection) {
  ImGui::PushID(std::format("##resource_view_view_tab_0x{:08x}", selection.resource_view_handle).c_str());
  auto style = ImGui::GetStyleColorVec4(ImGuiCol_Text);
  if (!selection.is_pinned) {
    style.w *= 0.5f;
  } else if (selection.is_current) {
  }
  ImGui::PushStyleColor(ImGuiCol_Text, style);
  bool open = ImGui::BeginTabItem(
      std::format("0x{:08x}", selection.resource_handle).c_str(),
      &selection.is_alive,
      selection.GetTabItemFlags());

  ImGui::PopStyleColor();
  ImGui::PopID();

  if (ImGui::IsItemClicked()) {
    MakeSelectionCurrent(selection);
  }
  if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    selection.is_pinned = true;
  }

  if (open) {
    if (ImGui::BeginChild(
            std::format("##resource_view_tab_child_0x{:08x}", selection.resource_handle).c_str(),
            ImVec2(0, 0))) {
      reshade::api::resource resource = {selection.resource_handle};
      auto* info = TryGetTrackedResourceInfo(resource);
      RenderResourceCloneHotSwapControls(device, resource);
      RenderResourceUploadSignatureSection(info);
      ImGui::Separator();
      switch (selection.resource_view) {
        case 0:
          RenderResourceViewHistory(device, data, resource);
          break;
        case 1:
          RenderResourceViewPreview(device, data, resource);
        default:
          break;
      }
    }
    ImGui::EndChild();
    ImGui::EndTabItem();
  }
}

void RenderConstantBufferViewPreview(reshade::api::device* device, DeviceData* data, uint64_t constant_buffer_handle) {
  auto details = device->get_resource_desc({constant_buffer_handle});

  if (details.type == reshade::api::resource_type::buffer) {
    auto data = renodx::utils::constants::GetResourceCache(device, {constant_buffer_handle});
    if (data.empty()) {
      data = renodx::utils::constants::GetResourceHistory(device, {constant_buffer_handle});
    }

    auto len = data.size() / sizeof(float);
    std::span<float> float_view = {
        reinterpret_cast<float*>(data.data()),
        reinterpret_cast<float*>(data.data()) + len};
    std::span<uint32_t> uint32_view = {
        reinterpret_cast<uint32_t*>(data.data()),
        reinterpret_cast<uint32_t*>(data.data()) + len};
    std::span<int32_t> int32_view = {
        reinterpret_cast<int32_t*>(data.data()),
        reinterpret_cast<int32_t*>(data.data()) + len};

    if (ImGui::BeginTable(
            std::format("##constant_buffer_view_tab_child_table_0x{:08x}", constant_buffer_handle).c_str(),
            5,
            ImGuiTableFlags_BordersInner | ImGuiTableFlags_BordersV | ImGuiTableFlags_BordersOuterH
                | ImGuiTableFlags_Resizable
                | ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_ScrollY,
            ImVec2(-4, -4))) {
      ImGui::TableSetupColumn("Position", ImGuiTableColumnFlags_NoHide);
      ImGui::TableSetupColumn("float", ImGuiTableColumnFlags_NoHide);
      ImGui::TableSetupColumn("uint32", ImGuiTableColumnFlags_NoHide);
      ImGui::TableSetupColumn("int32", ImGuiTableColumnFlags_NoHide);
      ImGui::TableSetupColumn("Offset", ImGuiTableColumnFlags_NoHide);
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableHeadersRow();

      int row_index = 0;
      int cell_index_id = 0x6000;

      for (auto i = 0; i < len; ++i) {
        ImGui::TableNextRow();

        if (ImGui::TableNextColumn()) {
          ImGui::PushID(cell_index_id++);
          ImGui::TextUnformatted(std::format("[{}].{}", i / 4u, "xyzw"[i % 4]).c_str());
          ImGui::PopID();
        }

        if (ImGui::TableNextColumn()) {
          ImGui::TextUnformatted(std::format("{}", float_view[i]).c_str());
          ImGui::PushID(cell_index_id++);
          ImGui::PopID();
        }

        if (ImGui::TableNextColumn()) {
          ImGui::TextUnformatted(std::format("{}", uint32_view[i]).c_str());
          ImGui::PushID(cell_index_id++);
          ImGui::PopID();
        }

        if (ImGui::TableNextColumn()) {
          ImGui::PushID(cell_index_id++);
          ImGui::TextUnformatted(std::format("{}", int32_view[i]).c_str());
          ImGui::PopID();
        }

        if (ImGui::TableNextColumn()) {
          ImGui::PushID(cell_index_id++);
          ImGui::TextUnformatted(std::format("{}", i).c_str());
          ImGui::PopID();
        }

        row_index++;
      }

      ImGui::EndTable();
    }
  }
}

void RenderConstantBufferViewHistory(reshade::api::device* device, DeviceData* data, uint64_t constant_buffer_handle) {
  auto current_snapshot_index = 0;
  for (auto& draw_details : data->draw_details_list) {
    for (const auto& [slot_space, buffer_range] : draw_details.constants) {
      const auto& slot = slot_space.first;
      const auto& space = slot_space.second;
      if (buffer_range.buffer.handle != constant_buffer_handle) continue;
      if (draw_details.resource_binds.has_value()) {
        if (std::ranges::none_of(*draw_details.resource_binds, [&slot, &space](const ResourceBind& bind) {
              return bind.type == ResourceBind::BindType::CBV && bind.slot == slot && bind.space == space;
            })) {
          continue;
        }
      }
      if (space == 0) {
        ImGui::Text("Snapshot %03d: C%d", current_snapshot_index, slot);
      } else {
        ImGui::Text("Snapshot %03d: C%d,space%d", current_snapshot_index, slot, space);
      }
    }
    if (draw_details.copy_source == constant_buffer_handle) {
      ImGui::Text("Snapshot %03d: Copy Source", current_snapshot_index);
    }
    if (draw_details.copy_destination == constant_buffer_handle) {
      ImGui::Text("Snapshot %03d: Copy Destination", current_snapshot_index);
    }
    current_snapshot_index++;
  }
}

void RenderConstantBufferView(reshade::api::device* device, DeviceData* data, SettingSelection& selection) {
  ImGui::PushID(std::format("##constant_buffer_view_tab_0x{:08x}", selection.constant_buffer_handle).c_str());
  auto style = ImGui::GetStyleColorVec4(ImGuiCol_Text);
  if (!selection.is_pinned) {
    style.w *= 0.5f;
  } else if (selection.is_current) {
  }
  ImGui::PushStyleColor(ImGuiCol_Text, style);
  bool open = ImGui::BeginTabItem(
      std::format("0x{:08x}", selection.constant_buffer_handle).c_str(),
      &selection.is_alive,
      selection.GetTabItemFlags());

  ImGui::PopStyleColor();
  ImGui::PopID();

  if (ImGui::IsItemClicked()) {
    MakeSelectionCurrent(selection);
  }
  if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    selection.is_pinned = true;
  }

  if (open) {
    if (ImGui::BeginChild(
            std::format("##constant_buffer_view_tab_child_0x{:08x}", selection.constant_buffer_handle).c_str(),
            ImVec2(0, 0))) {
      switch (selection.constant_view) {
        case 0:
          RenderConstantBufferViewHistory(device, data, selection.constant_buffer_handle);
          break;
        case 1:
          RenderConstantBufferViewPreview(device, data, selection.constant_buffer_handle);
        default:
          break;
      }
    }
    ImGui::EndChild();
    ImGui::EndTabItem();
  }
}

void InitializeUserSettings() {
  {
    char temp[256] = "";
    size_t size = 256;
    if (reshade::get_config_value(nullptr, "renodx-dev", "ToolsPath", temp, &size)) {
      const auto tools_path = devkit_tools_path::TrimTrailingWhitespace(std::string(temp));
      renodx::utils::shader::compiler::directx::SetToolsPath(tools_path);
      renodx::utils::shader::compiler::vulkan::SetToolsPath(tools_path);
    }
  }
  {
    bool auto_dump = false;
    reshade::get_config_value(nullptr, "renodx-dev", "AutoDump", auto_dump);
    setting_auto_dump.store(auto_dump);
  }
  {
    bool enabled = false;
    reshade::get_config_value(nullptr, "renodx-dev", "UpgradeRulesEnabled", enabled);
    std::vector<std::string> rules;
    for (std::size_t slot = 0u; slot < MAX_UPGRADE_RULES; ++slot) {
      char temp[512] = "";
      size_t size = sizeof(temp);
      if (!reshade::get_config_value(nullptr, "renodx-dev", std::format("UpgradeRule{}", slot).c_str(), temp, &size)) continue;
      auto rule_text = devkit_tools_path::TrimTrailingWhitespace(std::string(temp));
      if (rule_text.empty()) continue;
      rules.push_back(std::move(rule_text));
    }
    if (enabled) {
      for (const auto& rule_text : rules) {
        std::string error;
        auto rule = ParseUpgradeRule(rule_text, launch_upgrade_rules.size(), &error);
        if (!rule.has_value()) {
          // One unreadable rule disables all: a partial set is not the experiment that was asked for.
          reshade::log::message(
              reshade::log::level::error,
              std::format("devkit: upgrade rules not applied: rule '{}': {}", rule_text, error).c_str());
          launch_upgrade_rules.clear();
          launch_upgrade_rule_texts.clear();
          break;
        }
        launch_upgrade_rules.push_back(std::move(rule.value()));
        launch_upgrade_rule_texts.push_back(rule_text);
      }
    }
    const std::unique_lock lock(upgrade_rules_ini.mutex);
    upgrade_rules_ini.rules = std::move(rules);
    upgrade_rules_ini.enabled = enabled;
  }
  {
    char temp[256] = "";
    size_t size = 256;
    if (reshade::get_config_value(nullptr, "renodx-dev", "LivePath", temp, &size)) {
      auto temp_string = devkit_tools_path::TrimTrailingWhitespace(std::string(temp));
      renodx::utils::shader::compiler::watcher::SetLivePath(temp_string);
    }
  }
  EnsureDevkitOutputDirectories(renodx::utils::shader::compiler::watcher::GetLivePath());
  const auto boot_cache_entry_count = ReloadBootTextureCache(renodx::utils::shader::compiler::watcher::GetLivePath());
  if (boot_cache_entry_count > 0u) {
    reshade::log::message(
        reshade::log::level::info,
        std::format(
            "devkit::InitializeUserSettings(Loaded {} boot texture replacement(s))",
            boot_cache_entry_count)
            .c_str());
  }

  for (const auto& [key, value] : std::vector<std::pair<const char*, std::atomic_bool*>>({
           {"TraceAll", &renodx::utils::trace::trace_all},
           {"TracePipelineCreation", &renodx::utils::trace::trace_pipeline_creation},
           {"TraceDescriptorTables", &renodx::utils::descriptor::trace_descriptor_tables},
           {"TraceConstantBuffers", &renodx::utils::constants::capture_constant_buffers},
           {"SnapshotTraceWithSnapshot", &snapshot_trace_with_snapshot},
           {"WatchRegionCopySourceUsage", &watch_region_copy_source_usage},
           {"ConstantBufferCopySourceUsage", &constant_buffer_copy_source_usage},
           {"SnapshotPaneShowVertexShaders", &snapshot_pane_show_vertex_shaders},
           {"SnapshotPaneShowPixelShaders", &snapshot_pane_show_pixel_shaders},
           {"SnapshotPaneShowComputeShaders", &snapshot_pane_show_compute_shaders},
           {"SnapshotPaneShowBlends", &snapshot_pane_show_blends},
           {"SnapshotPaneExpandAllNodes", &snapshot_pane_expand_all_nodes},
           {"SnapshotPaneFilterResourcesByShaderUse", &snapshot_pane_filter_resources_by_shader_use},
           {"SnapshotPaneShowNonExecutedCommandLists", &snapshot_pane_show_non_executed_command_lists},
           {"ShadersPaneShowVertexShaders", &shaders_pane_show_vertex_shaders},
           {"ShadersPaneShowPixelShaders", &shaders_pane_show_pixel_shaders},
           {"ShadersPaneShowComputeShaders", &shaders_pane_show_compute_shaders},
       })) {
    bool temp = *value;
    if (reshade::get_config_value(nullptr, "renodx-dev", key, temp)) {
      *value = temp;
    }
  }
  {
    bool temp = renodx::utils::device_proxy::device_proxy_wait_idle_destination;
    if (reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyProxyWaitIdle", temp)) {
      renodx::utils::device_proxy::device_proxy_wait_idle_destination = temp;
    }
  }
  for (const auto& [key, value] : std::vector<std::pair<const char*, bool*>>({
           {"SwapChainDeviceProxyForceDX9Ex", &setting_device_proxy_force_dx9_ex},
           {"SwapChainDeviceProxyForceDisableFlip", &setting_device_proxy_force_disable_flip},
           {"SwapChainDeviceProxyUseCustomShaders", &setting_device_proxy_use_custom_shaders},
       })) {
    bool temp = *value;
    if (reshade::get_config_value(nullptr, "renodx-dev", key, temp)) {
      *value = temp;
    }
  }
  for (const auto& [key, value] : std::vector<std::pair<const char*, std::atomic_uint32_t*>>({
           {"TraceInitialFrameCount", &renodx::utils::trace::trace_initial_frame_count},
       })) {
    uint32_t temp = *value;
    if (reshade::get_config_value(nullptr, "renodx-dev", key, temp)) {
      *value = temp;
    }
  }
  {
    bool reset_persisted_mode = false;
    uint32_t temp = 0u;
    if (reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyMode", temp)
        && DeviceProxyModeFromConfig(temp) != DeviceProxyMode::NONE) {
      reshade::set_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyMode", 0u);
      reset_persisted_mode = true;
    }

    bool legacy_use_separate_hwnd = false;
    if (reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyUseSeparateHwnd", legacy_use_separate_hwnd)
        && legacy_use_separate_hwnd) {
      reshade::set_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyUseSeparateHwnd", false);
      reset_persisted_mode = true;
    }

    setting_device_proxy_mode = DeviceProxyMode::NONE;
    if (reset_persisted_mode) {
      reshade::log::message(
          reshade::log::level::info,
          "devkit::InitializeUserSettings(Device Proxy mode reset to None for this launch)");
    }
  }
  {
    uint32_t temp = setting_device_proxy_output_mode;
    bool has_mode = reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyOutputMode", temp);
    if (has_mode) {
      setting_device_proxy_output_mode = (temp > 2u) ? 2u : temp;
    } else {
      uint32_t legacy_format = 0u;
      uint32_t legacy_color_space = 0u;
      const bool has_legacy_format =
          reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyTargetFormat", legacy_format);
      const bool has_legacy_color_space =
          reshade::get_config_value(nullptr, "renodx-dev", "SwapChainDeviceProxyTargetColorSpace", legacy_color_space);
      if (has_legacy_format || has_legacy_color_space) {
        if (legacy_format == 1u || legacy_color_space == 1u) {
          setting_device_proxy_output_mode = 1u;  // HDR10
        } else {
          setting_device_proxy_output_mode = 2u;  // scRGB
        }
        reshade::set_config_value(
            nullptr,
            "renodx-dev",
            "SwapChainDeviceProxyOutputMode",
            setting_device_proxy_output_mode);
      }
    }
  }
  if (setting_device_proxy_use_custom_shaders) {
    (void)CompileDeviceProxyShadersFromFiles();
  }
  if (setting_device_proxy_force_dx9_ex) {
    renodx::utils::device_upgrade::use_dx9ex_upgrade = true;
    g_device_proxy_dx9ex_bootstrap_pending = true;
    reshade::log::message(
        reshade::log::level::info,
        "devkit::InitializeUserSettings(Force DX9Ex bootstrap armed for this launch)");
  }
  if (setting_device_proxy_force_disable_flip) {
    g_device_proxy_disable_flip_bootstrap_pending = true;
    reshade::log::message(
        reshade::log::level::info,
        "devkit::InitializeUserSettings(Force Disable Flip bootstrap armed for this launch)");
  }
  ApplyDeviceProxySettings();
}

// @see https://pthom.github.io/imgui_manual_online/manual/imgui_manual.html
void OnRegisterOverlay(reshade::api::effect_runtime* runtime) {
  DeviceData* data = nullptr;
  std::vector<SettingsDeviceOption> device_options = {};
  std::unique_lock<std::shared_mutex> data_lock;
  uint32_t selected_device_index = 0u;
  {
    std::shared_lock list_lock(device_data_list_mutex);
    const auto size = device_data_list.size();
    selected_device_index = size == 0
                                ? 0u
                                : std::min<uint32_t>(
                                      device_data_index.load(std::memory_order_relaxed),
                                      static_cast<uint32_t>(size - 1u));
    device_options.reserve(size);

    for (auto i = 0; i < size; ++i) {
      auto* device_data = device_data_list.at(i);
      if (device_data->device == nullptr) {
        assert(device_data->device != nullptr);
        continue;
      }
      // The overlay's panes work on game devices; the Display Proxy's device is for the MCP measuring tools only.
      if (device_data->is_display_proxy) continue;
      std::stringstream s;
      s << PRINT_PTR(reinterpret_cast<uint64_t>(device_data->device));
      s << " (" << device_data->device->get_api() << ")";
      device_options.push_back(SettingsDeviceOption{
          .index = static_cast<uint32_t>(i),
          .device_data = device_data,
          .label = s.str(),
      });
      if (i == selected_device_index) {
        data = device_data;
      }
    }
    // A stale selection can point at the Display Proxy's device (devkit_select_device refuses it); show the first game device.
    if (data == nullptr && !device_options.empty()) {
      data = device_options.front().device_data;
      selected_device_index = device_options.front().index;
    }

    if (data != nullptr) {
      data_lock = std::unique_lock(data->mutex);
    }
  }
  // auto* data = renodx::utils::data::Get<DeviceData>(device);

  // Runtime may be on a separate device
  if (data == nullptr) return;

  auto* device = data->device;

  if (data->runtime == nullptr) {
    data->runtime = runtime;
  }

  {
    std::shared_lock split_lock(data->split_screen.mutex);
    if (data->split_screen.enabled) {
      const float display_width = ImGui::GetIO().DisplaySize.x;
      const float display_height = ImGui::GetIO().DisplaySize.y;
      const float x = std::clamp(data->split_screen.position, 0.0f, 1.0f) * display_width;
      if (auto* draw_list = ImGui::GetBackgroundDrawList();
          draw_list != nullptr && display_width > 0.0f && display_height > 0.0f) {
        draw_list->AddLine(ImVec2(x, 0.0f), ImVec2(x, display_height), IM_COL32(255, 255, 255, 220), 2.0f);
      }
    }
  }

  static auto setting_side_sheet_width = 96.f;

  const auto x_height = ImGui::CalcTextSize("x").y;

  ImGui::SetNextWindowSizeConstraints(
      {SETTING_NAV_RAIL_SIZE + 128 + 128 + 96,
       (2 * x_height) + (SETTING_NAV_RAIL_SIZE * static_cast<float>(SETTING_NAV_TITLES.size()))},
      {FLT_MAX, FLT_MAX});

  if (ImGui::BeginChild("DevKit", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_MenuBar)) {
    RenderMenuBar(device, data);

    RenderNavRail(device, data);

    ImGui::SameLine();
    DeviceData* pending_proxy_device_data = nullptr;

    auto size_remaining = ImGui::GetContentRegionAvail().x;

    ImGui::SetNextWindowSizeConstraints({128.f, 0}, {size_remaining - 8 - 128 - setting_side_sheet_width, FLT_MAX});
    if (ImGui::BeginChild("##LayoutList", ImVec2(0, 0), ImGuiChildFlags_ResizeX)) {
      switch (setting_nav_item) {
        case 0:
          RenderCapturePane(device, data);
          break;
        case 1:
          RenderShadersPane(device, data);
          break;
        case 2:
          RenderResourcesPane(device, data);
          break;
        case 3:
          RenderShaderDefinesPane(device, data);
          break;
        case 4:
          pending_proxy_device_data = RenderSettingsPane(device, data, device_options, selected_device_index);
          break;
        case 5:
          RenderInfoPane(device, data);
          break;
        default:
          break;
      }
    }
    ImGui::EndChild();

    if (g_device_proxy_overlay_abort_requested) {
      g_device_proxy_overlay_abort_requested = false;
      ImGui::EndChild();
      return;
    }

    ImGui::SameLine();

    size_remaining = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextWindowSizeConstraints({size_remaining - 4 - setting_side_sheet_width, 0}, {size_remaining - 96, FLT_MAX});
    if (ImGui::BeginChild("##Details", {0, 0}, ImGuiChildFlags_ResizeX)) {
      if (!setting_open_tabs.empty()) {
        if (ImGui::BeginTabBar("##SelectedTabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll)) {
          for (auto& selection : setting_open_tabs) {
            if (selection.shader_hash != 0u) {
              RenderShaderView(device, data, selection);
            } else if (selection.resource_handle != 0u) {
              RenderResourceView(device, data, selection);
            } else if (selection.constant_buffer_handle != 0u) {
              RenderConstantBufferView(device, data, selection);
            }
          }
          RemoveDeadSelections();
          ImGui::EndTabBar();
        }
      }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    size_remaining = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextWindowSizeConstraints({96, 0}, {FLT_MAX, FLT_MAX});
    if (ImGui::BeginChild("##SideSheet", {0, 0}, ImGuiChildFlags_AutoResizeX)) {
      auto selection = GetCurrentSelection();
      if (selection.has_value()) {
        if (selection->get().shader_hash != 0u) {
          ImGui::RadioButton("Disassembly", &selection->get().shader_view, 0);
          ImGui::RadioButton("Live Shader", &selection->get().shader_view, 1);
          ImGui::RadioButton("Decompilation", &selection->get().shader_view, 2);
        } else if (selection->get().resource_handle != 0u) {
          ImGui::RadioButton("History", &selection->get().resource_view, 0);
          ImGui::RadioButton("Preview", &selection->get().resource_view, 1);
        } else if (selection->get().constant_buffer_handle != 0u) {
          ImGui::RadioButton("History", &selection->get().constant_view, 0);
          ImGui::RadioButton("Preview", &selection->get().constant_view, 1);
        }
      }
      setting_side_sheet_width = ImGui::CalcItemWidth();
    }
    ImGui::EndChild();

    if (pending_proxy_device_data != nullptr
        && renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)
        && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed)) {
      data_lock.unlock();
      std::unique_lock pending_data_lock(pending_proxy_device_data->mutex);
      (void)UpdateDeviceProxyHwndOverride(pending_proxy_device_data);
    }
  }
  ImGui::EndChild();
}

void OnExecuteCommandList(
    reshade::api::command_queue* queue,
    reshade::api::command_list* cmd_list) {
  if (auto* watch_device_data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device()); watch_device_data != nullptr) {
    devkit_watch_region::OnExecuteCommandList(&watch_device_data->watch_region_watcher, queue, cmd_list);
    devkit_gpu_timing::OnExecuteCommandList(&watch_device_data->gpu_timing_timer, queue, cmd_list);
  }
  if (snapshot_device == nullptr) return;

  auto* device = cmd_list->get_device();
  if (device != snapshot_device) return;
  if (!SupportsSnapshotSubmissionOrder(device->get_api())) return;

  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;

  const uint32_t order = snapshot_submission_counter.fetch_add(1u, std::memory_order_relaxed) + 1u;
  const uint64_t cmd_handle = reinterpret_cast<uint64_t>(cmd_list);

  std::unique_lock lock(device_data->mutex);
  const auto index_pair = device_data->draw_detail_indexes_by_cmd_list.find(cmd_handle);
  if (index_pair == device_data->draw_detail_indexes_by_cmd_list.end()) return;

  for (const auto draw_index : index_pair->second) {
    if (draw_index >= device_data->draw_details_list.size()) continue;
    auto& draw = device_data->draw_details_list[draw_index];
    if (draw.submission_order == 0u) {
      draw.submission_order = order;
    }
  }
  device_data->draw_detail_indexes_by_cmd_list.erase(index_pair);
}

// The index tools use for the device (its position in device_data_list); 0 when it is not listed.
[[nodiscard]] uint32_t GetDeviceIndex(const DeviceData* device_data) {
  std::shared_lock list_lock(device_data_list_mutex);
  if (const auto iterator = std::ranges::find(device_data_list, device_data); iterator != device_data_list.end()) {
    return static_cast<uint32_t>(std::distance(device_data_list.begin(), iterator));
  }
  return 0u;
}

// The watch's end-of-frame work runs here rather than in OnPresent: ReShade raises reshade_present after every add-on's
// present handler, so writes made by other add-ons during present are included whatever the add-on load order.
void OnReShadePresent(reshade::api::effect_runtime* runtime) {
  // Checked before the device lookup: with a display proxy the runtime that receives input is the proxy's. The shared
  // lock keeps the common case (no key armed) cheap on the presenting thread.
  bool armed_key_pressed = false;
  {
    std::shared_lock key_lock(capture_key_state.mutex);
    armed_key_pressed = capture_key_state.armed_key != 0u && runtime->is_key_pressed(capture_key_state.armed_key);
  }
  if (armed_key_pressed) {
    std::unique_lock key_lock(capture_key_state.mutex);
    ++capture_key_state.presses;
  }

  auto* device = runtime->get_device();
  auto* device_data = renodx::utils::data::Get<DeviceData>(device);
  if (device_data == nullptr) return;

  const auto device_index = GetDeviceIndex(device_data);

  // measurePoint 'frame_end' analyses run before the watch records its frame-end reductions, so that their flush and
  // wait for the queue do not split the watch's work.
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> pending_frame_end_requests;
  {
    std::unique_lock device_lock(device_data->mutex);
    pending_frame_end_requests.swap(device_data->pending_frame_end_resource_analysis_requests);
  }
  // As for the watch, a back buffer of another swap chain is read at that swap chain's own frame end.
  std::vector<uint64_t> own_back_buffer_handles;
  for (uint32_t index = 0u; index < runtime->get_back_buffer_count(); ++index) {
    own_back_buffer_handles.push_back(runtime->get_back_buffer(index).handle);
  }
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> other_swap_chain_requests;
  const auto is_view_other_back_buffer = [&](reshade::api::resource_view view) {
    if (view.handle == 0u || !renodx::utils::resource::IsKnownResourceView(view)) return false;
    const auto resource = renodx::utils::resource::GetResourceFromView(device, view);
    return renodx::utils::swapchain::IsBackBuffer(resource)
           && std::ranges::find(own_back_buffer_handles, resource.handle) == own_back_buffer_handles.end();
  };
  std::erase_if(pending_frame_end_requests, [&](const std::shared_ptr<devkit_resource_analysis::PendingRequest>& request) {
    // A view destroyed since the request (a Display Proxy view released by a resize) is not asked for its resource: the
    // analysis reports it as untracked.
    const bool is_other_back_buffer =
        is_view_other_back_buffer(request->resource_view)
        || (request->diff_view_b.has_value() && is_view_other_back_buffer(request->diff_view_b.value()));
    if (is_other_back_buffer) {
      other_swap_chain_requests.push_back(request);
    }
    return is_other_back_buffer;
  });
  if (device->get_api() == reshade::api::device_api::vulkan) {
    // Flushing ReShade's immediate command list here would submit ReShade's effect commands without the present's wait
    // semaphores. The back buffer is copied on that list instead, which ReShade submits with the semaphores at present,
    // and OnFinishPresent analyzes the copies on this runtime's queue (a game can present from another queue). Other
    // textures are read there as they are, like measurePoint 'present'.
    auto* runtime_queue = runtime->get_command_queue();
    auto* cmd_list = runtime_queue->get_immediate_command_list();
    const auto prepare_back_buffer_copy = [&](reshade::api::resource_view view, reshade::api::resource* out_copy, reshade::api::resource* out_source) {
      *out_copy = {0u};
      *out_source = {0u};
      if (view.handle == 0u || !renodx::utils::resource::IsKnownResourceView(view)) return true;
      const auto resource = renodx::utils::resource::GetResourceFromView(device, view);
      if (std::ranges::find(own_back_buffer_handles, resource.handle) == own_back_buffer_handles.end()) return true;
      const auto back_buffer_desc = device->get_resource_desc(resource);
      // An image without TRANSFER_SRC is left uncopied; the analysis refuses it before any copy.
      if (!renodx::utils::bitwise::HasAnyFlag(back_buffer_desc.usage, reshade::api::resource_usage::copy_source)) return true;
      reshade::api::resource copy_resource = {0u};
      if (!device->create_resource(
              reshade::api::resource_desc(
                  back_buffer_desc.texture.width,
                  back_buffer_desc.texture.height,
                  1,
                  1,
                  back_buffer_desc.texture.format,
                  1,
                  reshade::api::memory_heap::gpu_only,
                  reshade::api::resource_usage::copy_dest | reshade::api::resource_usage::copy_source),
              nullptr,
              // Any other initial state makes ReShade record the transition on the immediate command list and flush it
              // at once (vulkan_impl_device.cpp create_resource), without the semaphores; the transition is recorded below.
              reshade::api::resource_usage::undefined,
              &copy_resource)) {
        return false;
      }
      *out_copy = copy_resource;
      *out_source = resource;
      return true;
    };
    const auto record_back_buffer_copy = [&](reshade::api::resource source, reshade::api::resource copy_resource) {
      if (copy_resource.handle == 0u || source.handle == 0u) return;
      // At reshade_present ReShade has returned the back buffer to its present state (runtime.cpp on_present).
      cmd_list->barrier(copy_resource, reshade::api::resource_usage::undefined, reshade::api::resource_usage::copy_dest);
      cmd_list->barrier(source, reshade::api::resource_usage::present, reshade::api::resource_usage::copy_source);
      cmd_list->copy_texture_region(source, 0u, nullptr, copy_resource, 0u, nullptr);
      cmd_list->barrier(source, reshade::api::resource_usage::copy_source, reshade::api::resource_usage::present);
      cmd_list->barrier(copy_resource, reshade::api::resource_usage::copy_dest, reshade::api::resource_usage::copy_source);
    };
    for (const auto& request : pending_frame_end_requests) {
      request->frame_end_queue = runtime_queue;
      request->frame_end_copy = {0u};
      request->diff_frame_end_copy_b = {0u};
      if (request->raw_float4_mode && (request->presents_seen + 1u) < request->settle_frames) {
        continue;
      }
      reshade::api::resource copy_a = {0u};
      reshade::api::resource source_a = {0u};
      reshade::api::resource copy_b = {0u};
      reshade::api::resource source_b = {0u};
      const bool ok_a = prepare_back_buffer_copy(request->resource_view, &copy_a, &source_a);
      const bool ok_b = ok_a && (!request->diff_view_b.has_value() || prepare_back_buffer_copy(request->diff_view_b.value(), &copy_b, &source_b));
      if (!ok_a || !ok_b) {
        if (copy_a.handle != 0u) device->destroy_resource(copy_a);
        if (copy_b.handle != 0u) device->destroy_resource(copy_b);
        const std::string error = "Failed to create the texture to copy the back buffer into at the frame end.";
        {
          std::scoped_lock request_lock(request->mutex);
          request->result = devkit_resource_analysis::ToolResult{
              .text = error,
              .structured_content = devkit_resource_analysis::json{{"error", error}},
              .is_error = true,
          };
          request->completed = true;
        }
        request->cv.notify_all();
        continue;
      }
      record_back_buffer_copy(source_a, copy_a);
      record_back_buffer_copy(source_b, copy_b);
      request->frame_end_copy = copy_a;
      request->diff_frame_end_copy_b = copy_b;
    }
    std::erase_if(pending_frame_end_requests, [](const std::shared_ptr<devkit_resource_analysis::PendingRequest>& request) {
      std::scoped_lock request_lock(request->mutex);
      return request->completed;
    });
    std::unique_lock device_lock(device_data->mutex);
    device_data->pending_vulkan_frame_end_analyses.insert(
        device_data->pending_vulkan_frame_end_analyses.end(),
        pending_frame_end_requests.begin(),
        pending_frame_end_requests.end());
  } else {
    auto unfinished_requests = devkit_resource_analysis::ProcessPendingRequests(
        pending_frame_end_requests,
        device_index,
        device,
        runtime->get_command_queue(),
        BuildResourceAnalysisProcessingContext());
    if (!unfinished_requests.empty()) {
      std::unique_lock device_lock(device_data->mutex);
      device_data->pending_frame_end_resource_analysis_requests.insert(
          device_data->pending_frame_end_resource_analysis_requests.begin(),
          unfinished_requests.begin(),
          unfinished_requests.end());
    }
  }
  if (!other_swap_chain_requests.empty()) {
    std::unique_lock device_lock(device_data->mutex);
    device_data->pending_frame_end_resource_analysis_requests.insert(
        device_data->pending_frame_end_resource_analysis_requests.begin(),
        other_swap_chain_requests.begin(),
        other_swap_chain_requests.end());
  }

  std::span<const uint8_t> reduce_shader = __watch_region_reduce_dx11;
  switch (device->get_api()) {
    case reshade::api::device_api::d3d9:
      reduce_shader = __watch_region_reduce_dx9;
      break;
    case reshade::api::device_api::d3d12:
      reduce_shader = __watch_region_reduce_dx12;
      break;
    case reshade::api::device_api::vulkan:
      reduce_shader = __watch_region_reduce;
      break;
    case reshade::api::device_api::opengl:
      reduce_shader = __watch_region_reduce_gl;
      break;
    default:
      break;
  }
  devkit_watch_region::ProcessAtFrameEnd(&device_data->watch_region_watcher, device_index, runtime, reduce_shader, __watch_region_quad_dx9);

  if (!device_data->is_display_proxy) {
    bool split_enabled = false;
    float split_position = 0.5f;
    bool capture_requested = false;
    bool clear_requested = false;
    reshade::api::resource baseline_texture = {0u};
    uint32_t baseline_width = 0u;
    uint32_t baseline_height = 0u;
    reshade::api::format baseline_format = reshade::api::format::unknown;
    {
      std::unique_lock split_lock(device_data->split_screen.mutex);
      split_enabled = device_data->split_screen.enabled;
      split_position = device_data->split_screen.position;
      capture_requested = std::exchange(device_data->split_screen.capture_requested, false);
      clear_requested = std::exchange(device_data->split_screen.clear_requested, false);
      baseline_texture = device_data->split_screen.baseline_texture;
      baseline_width = device_data->split_screen.baseline_width;
      baseline_height = device_data->split_screen.baseline_height;
      baseline_format = device_data->split_screen.baseline_format;
      if (clear_requested) {
        device_data->split_screen.baseline_texture = {0u};
        device_data->split_screen.baseline_width = 0u;
        device_data->split_screen.baseline_height = 0u;
        device_data->split_screen.baseline_format = reshade::api::format::unknown;
      }
    }

    if (clear_requested || capture_requested || (split_enabled && baseline_texture.handle != 0u)) {
      const auto api = device->get_api();
      const bool is_explicit_api = (api == reshade::api::device_api::d3d12 || api == reshade::api::device_api::vulkan);
      auto* runtime_queue = runtime->get_command_queue();
      auto* cmd_list = (runtime_queue != nullptr ? runtime_queue->get_immediate_command_list() : nullptr);

      if (clear_requested) {
        if (baseline_texture.handle != 0u) {
          if (is_explicit_api && runtime_queue != nullptr) {
            runtime_queue->wait_idle();
          }
          device->destroy_resource(baseline_texture);
          baseline_texture = {0u};
        }
        baseline_width = 0u;
        baseline_height = 0u;
        baseline_format = reshade::api::format::unknown;
      }

      if (capture_requested && cmd_list != nullptr) {
        const auto back_buffer = runtime->get_current_back_buffer();
        if (back_buffer.handle != 0u) {
          const auto back_buffer_desc = device->get_resource_desc(back_buffer);
          const bool can_copy_source =
              api != reshade::api::device_api::vulkan
              || renodx::utils::bitwise::HasAnyFlag(back_buffer_desc.usage, reshade::api::resource_usage::copy_source);
          if (can_copy_source
              && back_buffer_desc.texture.samples == 1u
              && back_buffer_desc.texture.width > 0u
              && back_buffer_desc.texture.height > 0u) {
            const bool dimensions_match =
                baseline_texture.handle != 0u
                && baseline_width == back_buffer_desc.texture.width
                && baseline_height == back_buffer_desc.texture.height
                && baseline_format == back_buffer_desc.texture.format;
            bool newly_created = false;
            if (!dimensions_match) {
              if (baseline_texture.handle != 0u) {
                if (is_explicit_api && runtime_queue != nullptr) {
                  runtime_queue->wait_idle();
                }
                device->destroy_resource(baseline_texture);
                baseline_texture = {0u};
              }
              const auto initial_state = (api == reshade::api::device_api::vulkan)
                                             ? reshade::api::resource_usage::undefined
                                             : reshade::api::resource_usage::copy_dest;
              if (device->create_resource(
                      reshade::api::resource_desc(
                          back_buffer_desc.texture.width,
                          back_buffer_desc.texture.height,
                          back_buffer_desc.texture.depth_or_layers,
                          back_buffer_desc.texture.levels,
                          back_buffer_desc.texture.format,
                          back_buffer_desc.texture.samples,
                          reshade::api::memory_heap::gpu_only,
                          reshade::api::resource_usage::copy_dest | reshade::api::resource_usage::copy_source),
                      nullptr,
                      initial_state,
                      &baseline_texture)) {
                baseline_width = back_buffer_desc.texture.width;
                baseline_height = back_buffer_desc.texture.height;
                baseline_format = back_buffer_desc.texture.format;
                newly_created = true;
              } else {
                baseline_texture = {0u};
                baseline_width = 0u;
                baseline_height = 0u;
                baseline_format = reshade::api::format::unknown;
              }
            }

            if (baseline_texture.handle != 0u) {
              if (is_explicit_api) {
                if (newly_created) {
                  if (api == reshade::api::device_api::vulkan) {
                    cmd_list->barrier(
                        baseline_texture,
                        reshade::api::resource_usage::undefined,
                        reshade::api::resource_usage::copy_dest);
                  }
                } else {
                  cmd_list->barrier(
                      baseline_texture,
                      reshade::api::resource_usage::copy_source,
                      reshade::api::resource_usage::copy_dest);
                }
                cmd_list->barrier(
                    back_buffer,
                    reshade::api::resource_usage::present,
                    reshade::api::resource_usage::copy_source);
              }
              cmd_list->copy_resource(back_buffer, baseline_texture);
              if (is_explicit_api) {
                cmd_list->barrier(
                    back_buffer,
                    reshade::api::resource_usage::copy_source,
                    reshade::api::resource_usage::present);
                cmd_list->barrier(
                    baseline_texture,
                    reshade::api::resource_usage::copy_dest,
                    reshade::api::resource_usage::copy_source);
              }
            }
            std::unique_lock split_lock(device_data->split_screen.mutex);
            device_data->split_screen.baseline_texture = baseline_texture;
            device_data->split_screen.baseline_width = baseline_width;
            device_data->split_screen.baseline_height = baseline_height;
            device_data->split_screen.baseline_format = baseline_format;
          }
        }
      }

      if (split_enabled && baseline_texture.handle != 0u && cmd_list != nullptr) {
        const auto back_buffer = runtime->get_current_back_buffer();
        if (back_buffer.handle != 0u) {
          const auto back_buffer_desc = device->get_resource_desc(back_buffer);
          const bool can_copy_dest =
              api != reshade::api::device_api::vulkan
              || renodx::utils::bitwise::HasAnyFlag(back_buffer_desc.usage, reshade::api::resource_usage::copy_dest);
          if (can_copy_dest
              && back_buffer_desc.texture.samples == 1u
              && back_buffer_desc.texture.width == baseline_width
              && back_buffer_desc.texture.height == baseline_height
              && back_buffer_desc.texture.format == baseline_format) {
            const auto clamped_pos = std::clamp(split_position, 0.0f, 1.0f);
            const auto split_x = static_cast<uint32_t>(std::clamp(
                std::lround(static_cast<double>(clamped_pos) * static_cast<double>(baseline_width)),
                0l,
                static_cast<long>(baseline_width)));
            if (split_x > 0u) {
              const reshade::api::subresource_box region = {
                  .left = 0u,
                  .top = 0u,
                  .front = 0u,
                  .right = split_x,
                  .bottom = baseline_height,
                  .back = 1u,
              };
              if (is_explicit_api) {
                cmd_list->barrier(
                    back_buffer,
                    reshade::api::resource_usage::present,
                    reshade::api::resource_usage::copy_dest);
              }
              cmd_list->copy_texture_region(baseline_texture, 0u, &region, back_buffer, 0u, &region);
              if (is_explicit_api) {
                cmd_list->barrier(
                    back_buffer,
                    reshade::api::resource_usage::copy_dest,
                    reshade::api::resource_usage::present);
              }
            }
          }
        }
      }
    }
  }
}

// Reads back the Vulkan uniform buffer copies OnPresent recorded at the end of a snapshot frame (ReShade submitted them
// with the immediate command list at that present), fills in the draws' constant values and completes the snapshot.
// It runs inside the present call of the queue that presented the snapshot frame, like the frame_end analyses that wait
// on the effect runtime's queue there. The wait and the driver calls run without the device lock, which the game's
// render threads take on every pipeline bind. Draws are only filled while the readback's snapshot is still the current
// one (a new snapshot clears them).
void FinishConstantBufferReadback(DeviceData* device_data, reshade::api::command_queue* present_queue) {
  // Called on every present: the shared lock keeps the common case from blocking the game's pipeline binds.
  {
    std::shared_lock shared_lock(device_data->mutex);
    if (!device_data->constant_buffer_readback.has_value()) return;
  }
  std::unique_lock lock(device_data->mutex);
  if (!device_data->constant_buffer_readback.has_value()
      || device_data->constant_buffer_readback->present_queue != present_queue) {
    return;
  }
  auto readback = std::move(device_data->constant_buffer_readback.value());
  device_data->constant_buffer_readback.reset();
  lock.unlock();
  auto* device = device_data->device;
  readback.copy_queue->wait_idle();
  void* mapped_data = nullptr;
  const bool mapped = device->map_buffer_region(
      readback.readback_buffer, 0u, UINT64_MAX, reshade::api::map_access::read_only, &mapped_data);
  lock.lock();
  if (mapped && device_data->snapshot_id == readback.snapshot_id) {
    const auto* readback_bytes = static_cast<const uint8_t*>(mapped_data);
    for (auto& draw_details : device_data->draw_details_list) {
      if (draw_details.constant_buffer_values_source != DrawDetails::ConstantBufferValuesSource::GPU_COPY) continue;
      for (auto& [slot_space, captured_bytes] : draw_details.constant_buffer_bytes) {
        const auto bound_range = draw_details.constants.find(slot_space);
        if (bound_range == draw_details.constants.end()) continue;
        const auto& buffer_range = bound_range->second;
        const auto copied_range = readback.copied_ranges.find({buffer_range.buffer.handle, buffer_range.offset, buffer_range.size});
        if (copied_range == readback.copied_ranges.end()) continue;
        const auto& [readback_offset, byte_count] = copied_range->second;
        const auto* first_byte = readback_bytes + readback_offset;
        captured_bytes = std::vector<uint8_t>(first_byte, first_byte + byte_count);
      }
    }
  }
  device_data->completed_snapshot_id = std::max(device_data->completed_snapshot_id, readback.snapshot_id);
  lock.unlock();
  if (mapped) {
    device->unmap_buffer_region(readback.readback_buffer);
  }
  device->destroy_resource(readback.readback_buffer);
}

void OnFinishPresent(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(swapchain->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnFinishPresent(&device_data->watch_region_watcher, queue);
  FinishConstantBufferReadback(device_data, queue);

  // Vulkan measurePoint 'frame_end': ReShade submitted the immediate command lists with the back-buffer copies at
  // present, so the analysis can flush and wait now. Each request is analyzed on the effect runtime's queue its copy
  // was recorded on, where the analysis's own copy follows it in queue order; the presenting queue can be another one.
  std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> frame_end_analyses;
  {
    std::unique_lock device_lock(device_data->mutex);
    frame_end_analyses.swap(device_data->pending_vulkan_frame_end_analyses);
  }
  const auto device_index = GetDeviceIndex(device_data);
  while (!frame_end_analyses.empty()) {
    auto* analysis_queue = frame_end_analyses.front()->frame_end_queue;
    std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> queue_analyses;
    std::erase_if(frame_end_analyses, [&](const std::shared_ptr<devkit_resource_analysis::PendingRequest>& request) {
      if (request->frame_end_queue != analysis_queue) return false;
      queue_analyses.push_back(request);
      return true;
    });
    auto unfinished_requests = devkit_resource_analysis::ProcessPendingRequests(
        queue_analyses,
        device_index,
        device_data->device,
        analysis_queue,
        BuildResourceAnalysisProcessingContext());
    if (!unfinished_requests.empty()) {
      std::unique_lock device_lock(device_data->mutex);
      device_data->pending_frame_end_resource_analysis_requests.insert(
          device_data->pending_frame_end_resource_analysis_requests.begin(),
          unfinished_requests.begin(),
          unfinished_requests.end());
    }
    // An analysis that failed before its own wait (a region that does not fit, a canceled request) leaves the copy
    // possibly still in flight: wait once before the copies are destroyed.
    analysis_queue->wait_idle();
    for (const auto& request : queue_analyses) {
      if (request->frame_end_copy.handle != 0u) {
        device_data->device->destroy_resource(request->frame_end_copy);
      }
      if (request->diff_frame_end_copy_b.handle != 0u) {
        device_data->device->destroy_resource(request->diff_frame_end_copy_b);
      }
    }
  }
}

void OnDestroyCommandQueue(reshade::api::command_queue* queue) {
  auto* device_data = renodx::utils::data::Get<DeviceData>(queue->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnCommandQueueDestroyed(&device_data->watch_region_watcher, queue);
  // The constant buffer copies were never read back: the snapshot completes without their values.
  std::unique_lock lock(device_data->mutex);
  if (!device_data->constant_buffer_readback.has_value()
      || (device_data->constant_buffer_readback->copy_queue != queue
          && device_data->constant_buffer_readback->present_queue != queue)) {
    return;
  }
  const auto readback = std::exchange(device_data->constant_buffer_readback, std::nullopt).value();
  device_data->completed_snapshot_id = std::max(device_data->completed_snapshot_id, readback.snapshot_id);
  lock.unlock();
  device_data->device->destroy_resource(readback.readback_buffer);
}

void OnDestroyEffectRuntime(reshade::api::effect_runtime* runtime) {
  {
    // The overlay stores its runtime on the device it shows, which need not be the runtime's own device.
    std::shared_lock list_lock(device_data_list_mutex);
    for (auto* listed_device_data : device_data_list) {
      std::unique_lock lock(listed_device_data->mutex);
      if (listed_device_data->runtime == runtime) {
        listed_device_data->runtime = nullptr;
      }
    }
  }
  auto* device_data = renodx::utils::data::Get<DeviceData>(runtime->get_device());
  if (device_data == nullptr) return;
  devkit_watch_region::OnEffectRuntimeDestroyed(&device_data->watch_region_watcher, runtime);
}

// Vulkan images and buffers can only be copied with the TRANSFER_SRC usage bit. devkit_watch_region measures images by
// copying them, and snapshots copy uniform buffers for devkit_get_draw's constant values. With each setting (both on by
// default) the flag is added to every image, or every buffer with uniform usage, the game creates from then on. Same rules
// as the Vulkan clone targets in utils/resource_upgrade.hpp OnCreateResource: shared and sparse resources, and image
// formats without copy support, are left alone. ReShade hands the same desc to every add-on's handler and RenoDX resource
// upgrades only add usage bits, so the flag survives whatever the handler order. It must run before the upgrade handler
// for devkit_upgrade_rules, whose rules carry the tracked usage with this flag (DllMain registers it first).
bool OnCreateResource(
    reshade::api::device* device,
    reshade::api::resource_desc& desc,
    reshade::api::subresource_data* /*initial_data*/,
    reshade::api::resource_usage /*initial_state*/) {
  if (device->get_api() != reshade::api::device_api::vulkan) return false;
  if (desc.type == reshade::api::resource_type::unknown) return false;
  constexpr auto SPECIAL_FLAGS = reshade::api::resource_flags::shared
                                 | reshade::api::resource_flags::shared_nt_handle
                                 | reshade::api::resource_flags::sparse_binding;
  if (renodx::utils::bitwise::HasAnyFlag(desc.flags, SPECIAL_FLAGS)
      || renodx::utils::bitwise::HasAnyFlag(desc.usage, reshade::api::resource_usage::copy_source)) {
    return false;
  }
  if (desc.type == reshade::api::resource_type::buffer) {
    // ReShade rebuilds the VkBufferCreateInfo usage from the changed desc: storage, stream-output and acceleration
    // structure usage would come back with bits the game never asked for (SHADER_DEVICE_ADDRESS needs memory allocated
    // for it), so only buffers whose usage survives that round trip unchanged get the flag.
    // A shader binding table arrives as shader_resource_non_pixel alone and comes back the same way.
    constexpr auto INEXACT_ROUND_TRIP_USAGE = reshade::api::resource_usage::unordered_access
                                              | reshade::api::resource_usage::stream_output
                                              | reshade::api::resource_usage::acceleration_structure;
    if (!constant_buffer_copy_source_usage.load(std::memory_order_relaxed)
        || !renodx::utils::bitwise::HasAnyFlag(desc.usage, reshade::api::resource_usage::constant_buffer)
        || renodx::utils::bitwise::HasAnyFlag(desc.usage, INEXACT_ROUND_TRIP_USAGE)
        || (desc.usage & reshade::api::resource_usage::shader_resource) == reshade::api::resource_usage::shader_resource_non_pixel) {
      return false;
    }
  } else if (!watch_region_copy_source_usage.load(std::memory_order_relaxed)
             || !device->check_format_support(desc.texture.format, reshade::api::resource_usage::copy_source)) {
    return false;
  }
  desc.usage = renodx::utils::bitwise::SetFlag(desc.usage, reshade::api::resource_usage::copy_source);
  return true;
}

void OnPresent(
    reshade::api::command_queue* queue,
    reshade::api::swapchain* swapchain,
    const reshade::api::rect* source_rect,
    const reshade::api::rect* dest_rect,
    uint32_t dirty_rect_count,
    const reshade::api::rect* dirty_rects) {
  auto* device = swapchain->get_device();
  DeviceData* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;
  renodx::utils::shader::DrainDeferredReplacementPipelines(device, false);
  {
    const auto current_color_space = swapchain->get_color_space();
    bool needs_refresh = false;
    bool needs_output_refresh = false;
    {
      std::unique_lock device_lock(data->mutex);
      ++data->present_count;
      if (const auto state_it = data->swapchain_native_states.find(swapchain);
          state_it == data->swapchain_native_states.end()) {
        needs_refresh = true;
        needs_output_refresh = true;
      } else {
        if (state_it->second.reshade_color_space != current_color_space) {
          needs_refresh = true;
        }
        if (data->present_count - state_it->second.last_output_refresh_present >= 30u) {
          needs_refresh = true;
          needs_output_refresh = true;
        }
      }
    }
    if (needs_refresh) {
      CaptureSwapchainNativeState(swapchain, data, needs_output_refresh);
    }
  }
  const auto get_data = [&]() -> DeviceData* {
    return data;
  };

  // First, before any Devkit work of this present is recorded; a mod's present-time work (it loads before the Devkit) is
  // already in the queue and falls in the frame's last interval.
  devkit_gpu_timing::OnPresent(&data->gpu_timing_timer, queue, swapchain);
  if (!data->is_display_proxy) {
    EnsureDevkitMcpServerStarted();
    PumpDeviceProxyOutputWindowMessages();
  }
  if (data->shader_coverage_active.load(std::memory_order_relaxed)) {
    std::unique_lock coverage_lock(data->shader_coverage.mutex);
    ++data->shader_coverage.frame;
  }

  if (auto* device_data = get_data(); device_data != nullptr) {
    const auto device_index = GetDeviceIndex(device_data);
    std::deque<std::shared_ptr<devkit_resource_analysis::PendingRequest>> pending_requests;
    {
      std::unique_lock device_lock(device_data->mutex);
      pending_requests.swap(device_data->pending_resource_analysis_requests);
    }
    auto unfinished_requests = devkit_resource_analysis::ProcessPendingRequests(
        pending_requests,
        device_index,
        device_data->device,
        queue,
        BuildResourceAnalysisProcessingContext());
    if (!unfinished_requests.empty()) {
      std::unique_lock device_lock(device_data->mutex);
      device_data->pending_resource_analysis_requests.insert(
          device_data->pending_resource_analysis_requests.begin(),
          unfinished_requests.begin(),
          unfinished_requests.end());
    }
    // The Display Proxy's device serves only the measuring tools.
    if (device_data->is_display_proxy) return;

    std::deque<std::shared_ptr<PendingLiveShaderRequest>> pending_live_shader_requests;
    {
      std::unique_lock device_lock(device_data->mutex);
      pending_live_shader_requests.swap(device_data->pending_live_shader_requests);
    }
    ProcessPendingLiveShaderRequests(
        pending_live_shader_requests,
        device_index,
        device_data,
        queue);

    if (device_data->anomaly_monitor_active.load(std::memory_order_relaxed)) {
      std::optional<std::unordered_set<uint32_t>> cached_replaced_hashes;
      const auto is_shader_replaced = [&](uint32_t shader_hash) {
        {
          std::shared_lock device_lock(device_data->mutex);
          if (const auto it = device_data->shader_details.find(shader_hash);
              it != device_data->shader_details.end()) {
            if (!it->second.addon_shader.empty() || it->second.HasCompiledDiskShader()) {
              return true;
            }
          }
        }
        if (!cached_replaced_hashes.has_value()) {
          cached_replaced_hashes.emplace();
          renodx::utils::shader::ForEachCompileTimeReplacement(device_data->device, [&](uint32_t replaced_hash, std::span<const uint8_t> /*bytecode*/) {
            cached_replaced_hashes->insert(replaced_hash);
          });
          renodx::utils::shader::ForEachRuntimeReplacement(device_data->device, [&](uint32_t replaced_hash, std::span<const uint8_t> /*bytecode*/) {
            cached_replaced_hashes->insert(replaced_hash);
          });
        }
        return cached_replaced_hashes->contains(shader_hash);
      };
      const auto has_active_clone = [](reshade::api::resource_view view) {
        const auto view_info = devkit_resource_analysis::internal::FindTrackedResourceViewInfo(view);
        if (!view_info.has_value() || view_info->clone.handle == 0u) return false;
        bool clone_active = false;
        renodx::utils::resource::GetResourceInfo(view_info->original_resource, [&](const renodx::utils::resource::ResourceInfo& info) {
          clone_active = info.clone_enabled && info.clone.handle != 0u;
        });
        return clone_active;
      };
      devkit_anomaly_monitor::OnPresent(
          &device_data->anomaly_monitor,
          device_data->device,
          queue,
          swapchain,
          BuildResourceAnalysisProcessingContext(),
          is_shader_replaced,
          has_active_clone);
    }
  }

  const bool has_stale_proxy_ui_state =
      g_device_proxy_active_hwnd_route.has_value()
      || g_device_proxy_output_window != nullptr;
  if ((!IsDevkitDeviceProxyModeEnabled() || !IsSharedDeviceProxyActive()) && has_stale_proxy_ui_state) {
    g_device_proxy_active_hwnd_route.reset();
    DestroyDeviceProxyOutputWindow();
  }

  if (setting_shader_defines_changed) {
    renodx::utils::shader::compiler::watcher::SetShaderDefines(setting_shader_defines);
    renodx::utils::shader::compiler::watcher::RequestCompile();
    setting_shader_defines_changed = false;
  }

  if (g_device_proxy_reenable_pending
      && !renodx::utils::device_proxy::shared.data->remove_device_proxy.load(std::memory_order_relaxed)
      && !renodx::utils::device_proxy::shared.data->use_device_proxy.load(std::memory_order_relaxed)) {
    if (PrepareDeviceProxyActivation(get_data())) {
      renodx::utils::device_proxy::SetProxyRemovePending(false);
      renodx::utils::device_proxy::SetProxyEnabled(true);
    } else {
      reshade::log::message(
          reshade::log::level::error,
          "devkit::OnPresent(failed to re-enable device proxy after output mode change)");
    }
    g_device_proxy_reenable_pending = false;
  }

  if (setting_live_reload) {
    if (!renodx::utils::shader::compiler::watcher::IsEnabled()) {
      renodx::utils::shader::compiler::watcher::Start();
    }
    auto* device_data = get_data();
    if (device_data == nullptr) return;
    std::unique_lock lock(device_data->mutex);
    LoadDiskShaders(device, device_data, true);
  } else {
    if (renodx::utils::shader::compiler::watcher::IsEnabled()) {
      renodx::utils::shader::compiler::watcher::Stop();
    }
  }

  if (auto_dump_save_requested.exchange(false)) {
    reshade::set_config_value(nullptr, "renodx-dev", "AutoDump", setting_auto_dump.load());
  }
  if (upgrade_rules_save_requested.exchange(false)) {
    std::vector<std::string> rules_to_save;
    bool enabled_to_save = false;
    {
      const std::shared_lock lock(upgrade_rules_ini.mutex);
      rules_to_save = upgrade_rules_ini.rules;
      enabled_to_save = upgrade_rules_ini.enabled;
    }
    reshade::set_config_value(nullptr, "renodx-dev", "UpgradeRulesEnabled", enabled_to_save);
    for (std::size_t slot = 0u; slot < MAX_UPGRADE_RULES; ++slot) {
      // ReShade cannot delete a key; an empty value is no rule.
      const auto* rule_text = (slot < rules_to_save.size() ? rules_to_save[slot].c_str() : "");
      reshade::set_config_value(nullptr, "renodx-dev", std::format("UpgradeRule{}", slot).c_str(), rule_text);
    }
  }
  // APPLIED: the launch ran cleanly. CRASH_GUARD: ReShade has long flushed the saved UpgradeRulesEnabled=0.
  // Display Proxy presents returned above, so only the game's swap chain counts.
  if (const auto launch_state = upgrade_rules_launch_state.load();
      (launch_state == UpgradeRulesLaunchState::APPLIED || launch_state == UpgradeRulesLaunchState::CRASH_GUARD)
      && upgrade_rules_presents.fetch_add(1u) + 1u == UPGRADE_RULES_STABLE_PRESENTS) {
    std::error_code marker_error;
    std::filesystem::remove(GetUpgradeRulesLaunchMarkerPath(), marker_error);
    reshade::log::message(reshade::log::level::info, "devkit: upgrade rules crash guard cleared.");
  }
  // Copied here, where the device is alive, for devkit_upgrade_rules: the upgrade frees its device data on destroy_device
  // before the Devkit's own handler runs.
  if (upgrade_rules_launch_state == UpgradeRulesLaunchState::APPLIED
      && renodx::utils::resource::upgrade::shared.IsEventHandler()) {
    if (auto* upgrade_data = renodx::utils::data::Get<renodx::utils::resource::upgrade::DeviceData>(device);
        upgrade_data != nullptr) {
      const std::shared_lock upgrade_lock(upgrade_data->mutex);
      // A device whose SetUpgradeInfos failed has no counts for these rules.
      if (upgrade_data->upgrade_counts.size() == launch_upgrade_rules.size()) {
        for (std::size_t slot = 0u; slot < launch_upgrade_rules.size(); ++slot) {
          launch_upgrade_counts[slot].store(upgrade_data->upgrade_counts[slot].load());
        }
      }
    }
  }
  // Nothing to walk on the frames where the game created no new shader.
  if ((dump_shaders_requested.exchange(false) || setting_auto_dump.load())
      && renodx::utils::shader::dump::GetPendingDumpCount() != 0u) {
    // Each dumped shader is logged, with a warning for those nothing replaces (unported), so a long playtest leaves a
    // list in ReShade.log. No Devkit device lock is held here.
    if (const auto dumped = renodx::utils::shader::dump::DumpAllPending(); !dumped.empty()) {
      std::set<uint32_t> replaced_hashes;
      {
        std::shared_lock list_lock(device_data_list_mutex);
        for (auto* device_data : device_data_list) {
          if (device_data->is_display_proxy) continue;
          renodx::utils::shader::ForEachCompileTimeReplacement(device_data->device, [&](uint32_t shader_hash, std::span<const uint8_t> /*bytecode*/) {
            replaced_hashes.insert(shader_hash);
          });
          renodx::utils::shader::ForEachRuntimeReplacement(device_data->device, [&](uint32_t shader_hash, std::span<const uint8_t> /*bytecode*/) {
            replaced_hashes.insert(shader_hash);
          });
          std::shared_lock device_lock(device_data->mutex);
          for (const auto& [shader_hash, details] : device_data->shader_details) {
            if (details.HasCompiledDiskShader()) {
              replaced_hashes.insert(shader_hash);
            }
          }
        }
      }
      std::unique_lock records_lock(dumped_shader_records_mutex);
      for (const auto& [shader_hash, path] : dumped) {
        const bool replaced = replaced_hashes.contains(shader_hash);
        auto file_name = renodx::utils::path::ToUtf8(path.filename());
        reshade::log::message(
            (replaced ? reshade::log::level::info : reshade::log::level::warning),
            std::format("devkit: new shader {} dumped as {}{}", FormatShaderHash(shader_hash), file_name, (replaced ? "" : " (unported)")).c_str());
        dumped_shader_records.push_back({.shader_hash = shader_hash, .file_name = std::move(file_name), .replaced = replaced});
      }
    }
  }

  // A constant buffer readback finish_present did not collect (the present failed) is collected on the next present
  // from the same queue; its copies were already submitted with the failed present.
  FinishConstantBufferReadback(get_data(), queue);
  reshade::api::device* active_snapshot_device = snapshot_device;
  if (active_snapshot_device == nullptr) {
    if (snapshot_queued_device == device) {
      StartSnapshotFrame(get_data());
      snapshot_queued_device = nullptr;
    }
  } else if (device == active_snapshot_device) {
    snapshot_device = nullptr;
    auto* device_data = get_data();
    std::unique_lock lock(device_data->mutex);
    std::ranges::sort(device_data->draw_details_list, [](const DrawDetails& a, const DrawDetails& b) {
      const bool a_unknown_submission = a.submission_order == 0u;
      const bool b_unknown_submission = b.submission_order == 0u;
      if (a_unknown_submission != b_unknown_submission) return !a_unknown_submission;
      if (!a_unknown_submission && a.submission_order != b.submission_order) return a.submission_order < b.submission_order;
      if (a.cmd_list_handle == b.cmd_list_handle) return a.cmd_list_draw_index < b.cmd_list_draw_index;
      return a.timestamp < b.timestamp;
    });

    device_data->draw_detail_indexes_by_cmd_list.clear();
    device_data->shader_draw_indexes.clear();
    device_data->resource_usage_by_handle.clear();
    for (auto i = 0; i < device_data->draw_details_list.size(); ++i) {
      const auto& draw_details = device_data->draw_details_list[i];
      const auto update_resource_usage = [&](reshade::api::resource resource, bool SnapshotResourceUsage::* usage_flag) {
        if (resource.handle == 0u) return;
        auto& usage = device_data->resource_usage_by_handle[resource.handle];
        usage.*usage_flag = true;
        if (usage.first_snapshot_index == -1) {
          usage.first_snapshot_index = i;
        }
      };
      for (const auto& pipeline_bind : draw_details.pipeline_binds) {
        for (const auto& shader_hash : pipeline_bind.shader_hashes) {
          device_data->shader_draw_indexes[shader_hash].insert(i);
        }
      }
      for (const auto& [slot_space, resource_view_details] : draw_details.srv_binds) {
        (void)slot_space;
        update_resource_usage(resource_view_details.resource, &SnapshotResourceUsage::seen_srv);
      }
      for (const auto& [slot_space, resource_view_details] : draw_details.uav_binds) {
        (void)slot_space;
        update_resource_usage(resource_view_details.resource, &SnapshotResourceUsage::seen_uav);
      }
      for (const auto& [slot, resource_view_details] : draw_details.render_targets) {
        (void)slot;
        update_resource_usage(resource_view_details.resource, &SnapshotResourceUsage::seen_rtv);
      }
    }
    device_data->snapshot_rows.clear();
    device_data->snapshot_row_layout_key = 0u;
    device_data->snapshot_rows_valid = false;
    device_data->snapshot_mapped_constant_buffer_bytes.clear();

    // Vulkan constant values (DrawDetails::ConstantBufferValuesSource::GPU_COPY): each bound range a snapshot draw reads
    // is copied once, after the frame, on the effect runtime's queue's immediate command list (a game can present from
    // another queue; ReShade has no immediate list on a queue without graphics), which ReShade submits at this present
    // behind the game's work, waiting on the present's semaphores; the barriers order the copies after every earlier
    // command on that queue. Ring allocators usually do not reuse a frame's ranges before that frame's fence, so the
    // copies hold what the draws read; a range the game rewrote on the GPU later in the frame holds its last value. Only
    // uniform buffers created with copy-source usage (constant_buffer_copy_source_usage) can be copied. The driver calls
    // run without the device lock; FinishConstantBufferReadback reads the copies back in finish_present and then
    // completes the snapshot.
    // Only the overlay stores the runtime, and it is cleared when ReShade resets it (resize, fullscreen switch): until
    // the overlay is opened again, or while another device's runtime draws it (Display Proxy), the presenting queue
    // is used.
    const bool has_own_runtime = (device_data->runtime != nullptr && device_data->runtime->get_device() == device);
    auto* copy_queue = (has_own_runtime ? device_data->runtime->get_command_queue() : queue);
    auto* copy_list = (device->get_api() == reshade::api::device_api::vulkan ? copy_queue->get_immediate_command_list()
                                                                             : nullptr);
    DeviceData::ConstantBufferReadback readback = {
        .snapshot_id = device_data->snapshot_id,
        .copy_queue = copy_queue,
        .present_queue = queue,
    };
    uint64_t readback_size = 0u;
    if (copy_list != nullptr) {
      std::unordered_map<uint64_t, std::optional<uint64_t>> copyable_buffer_sizes;
      for (const auto& draw_details : device_data->draw_details_list) {
        if (draw_details.constant_buffer_values_source != DrawDetails::ConstantBufferValuesSource::GPU_COPY) continue;
        for (const auto& [slot_space, captured_bytes] : draw_details.constant_buffer_bytes) {
          const auto bound_range = draw_details.constants.find(slot_space);
          if (bound_range == draw_details.constants.end()) continue;
          const auto& buffer_range = bound_range->second;
          const auto range_key = std::make_tuple(buffer_range.buffer.handle, buffer_range.offset, buffer_range.size);
          if (readback.copied_ranges.contains(range_key)) continue;
          auto [buffer_size, buffer_seen_first] = copyable_buffer_sizes.try_emplace(buffer_range.buffer.handle, std::nullopt);
          if (buffer_seen_first) {
            renodx::utils::resource::GetResourceInfo(
                buffer_range.buffer,
                [&](const renodx::utils::resource::ResourceInfo& resource_info) {
                  if (resource_info.destroyed || resource_info.desc.type != reshade::api::resource_type::buffer
                      || !renodx::utils::bitwise::HasAnyFlag(resource_info.desc.usage, reshade::api::resource_usage::copy_source)) {
                    return;
                  }
                  buffer_size->second = resource_info.desc.buffer.size;
                });
          }
          if (!buffer_size->second.has_value() || buffer_range.offset >= buffer_size->second.value()) continue;
          const auto byte_count = std::min({
              buffer_range.size,
              MAX_CAPTURED_CONSTANT_BUFFER_BYTES,
              buffer_size->second.value() - buffer_range.offset,
          });
          if (readback_size + byte_count > MAX_CONSTANT_BUFFER_COPY_BYTES) continue;
          readback.copied_ranges.emplace(range_key, std::make_pair(readback_size, byte_count));
          readback_size += byte_count;
        }
      }
    }
    // A readback still pending from an earlier snapshot (its present queue never presented again) belongs to draws a
    // later snapshot cleared: it is dropped, and its buffer released before this snapshot's copies are recorded (the
    // wait flushes the immediate command list, which must not submit them without the present's semaphores).
    auto dropped_readback = std::exchange(device_data->constant_buffer_readback, std::nullopt);
    if (dropped_readback.has_value()) {
      device_data->completed_snapshot_id = std::max(device_data->completed_snapshot_id, dropped_readback->snapshot_id);
    }
    lock.unlock();
    if (dropped_readback.has_value()) {
      // Waiting is only safe on the queue this present records on (as FinishConstantBufferReadback does); on another
      // one the GPU may still write the buffer, so it is left allocated instead.
      if (dropped_readback->copy_queue == copy_queue) {
        copy_queue->wait_idle();
        device->destroy_resource(dropped_readback->readback_buffer);
      } else {
        reshade::log::message(
            reshade::log::level::warning,
            "devkit: a Vulkan constant buffer readback from another queue was never collected; its buffer is leaked.");
      }
    }
    const bool copies_recorded = readback_size != 0u
                                 && device->create_resource(
                                     reshade::api::resource_desc(
                                         readback_size, reshade::api::memory_heap::gpu_to_cpu, reshade::api::resource_usage::copy_dest),
                                     nullptr,
                                     reshade::api::resource_usage::copy_dest,
                                     &readback.readback_buffer);
    if (copies_recorded) {
      // copied_ranges is ordered by buffer handle first, so each source buffer's copies are consecutive.
      uint64_t barrier_buffer_handle = 0u;
      const auto restore_source_buffer = [&]() {
        if (barrier_buffer_handle == 0u) return;
        copy_list->barrier(
            {barrier_buffer_handle}, reshade::api::resource_usage::copy_source, reshade::api::resource_usage::general);
      };
      for (const auto& [range_key, copy] : readback.copied_ranges) {
        const auto& [buffer_handle, buffer_offset, bound_size] = range_key;
        const auto& [readback_offset, byte_count] = copy;
        if (buffer_handle != barrier_buffer_handle) {
          restore_source_buffer();
          barrier_buffer_handle = buffer_handle;
          // Makes the game's GPU writes (transfers, shader stores) visible to the copy; CPU writes are visible
          // through the submission.
          copy_list->barrier(
              {buffer_handle},
              reshade::api::resource_usage::copy_dest | reshade::api::resource_usage::unordered_access,
              reshade::api::resource_usage::copy_source);
        }
        copy_list->copy_buffer_region({buffer_handle}, buffer_offset, readback.readback_buffer, readback_offset, byte_count);
      }
      restore_source_buffer();
      copy_list->barrier(
          readback.readback_buffer, reshade::api::resource_usage::copy_dest, reshade::api::resource_usage::cpu_access);
    }
    lock.lock();
    if (copies_recorded) {
      device_data->constant_buffer_readback = std::move(readback);
    } else {
      // A snapshot another thread started while the lock was released is not this one.
      device_data->completed_snapshot_id = std::max(device_data->completed_snapshot_id, readback.snapshot_id);
    }
  }
}

bool initialized = false;

}  // namespace

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX DevKit";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX DevKit Module";

// ReShade unloads add-ons with FreeLibrary when the last device is destroyed (reshade::unload_addons), with the MCP
// threads still running. Joining them in DllMain would wait for the loader lock the exiting threads need, so the server
// stops here, which ReShade calls before FreeLibrary and outside the loader lock.
extern "C" __declspec(dllexport) void AddonUninit(HMODULE /*addon_module*/, HMODULE /*reshade_module*/) {
  devkit_mcp_server_session::Stop(devkit_mcp_session);
}

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      if (!reshade::register_addon(h_module)) return FALSE;
      renodx::utils::cross_addon::low_priority_handler = true;

      // while (IsDebuggerPresent() == 0) Sleep(100);

      if (!initialized) {
        renodx::utils::shader::use_replace_async = true;
        InitializeUserSettings();
        initialized = true;
      }

      renodx::utils::shader::use_shader_cache = true;
      renodx::utils::trace::Use(fdw_reason);
      renodx::utils::constants::Use(fdw_reason);
      renodx::utils::descriptor::Use(fdw_reason);
      renodx::utils::state::use_pipeline_tracking = true;
      renodx::utils::state::use_descriptor_tables = true;
      renodx::utils::state::Use(fdw_reason);
      renodx::utils::pipeline_layout::Use(fdw_reason);
      renodx::utils::shader::Use(fdw_reason);
      renodx::utils::shader::dump::Use(fdw_reason);
      renodx::utils::swapchain::Use(fdw_reason);
      renodx::utils::device_upgrade::Use(fdw_reason);
      renodx::utils::device_proxy::Use(fdw_reason);
      // devkit_watch_region's D3D9 readback fence: gpu_fence finds a D3D9Ex device's GPU handles when the device starts.
      renodx::utils::gpu_fence::Use(fdw_reason);
      renodx::utils::resource::replace::Use(fdw_reason);
      renodx::utils::resource::replace::SetEnabled(true);
      renodx::utils::resource::replace::SetProvider(LoadBootTextureReplacement);
      renodx::utils::resource::Use(fdw_reason);
      renodx::utils::settings::internal::shared_registry.RegisterModule();

      // Before the upgrade's create_resource: the upgrade then sees the copy_source usage the Devkit adds to Vulkan
      // images, as the tracked desc that devkit_upgrade_rules builds rules from does.
      reshade::register_event<reshade::addon_event::create_resource>(OnCreateResource);

      // Without rules the resource upgrade handlers stay unregistered, as before rules existed.
      {
        std::error_code marker_error;
        const auto marker_path = GetUpgradeRulesLaunchMarkerPath();
        // The marker holds the process id of the launch that wrote it. The same id is this launch's add-on reload
        // (ReShade unloads add-ons when a game releases its last device), not a failed launch. A reused process id
        // could hide a failed launch; that is accepted.
        bool previous_launch_failed = false;
        if (std::ifstream marker_file(marker_path); marker_file.is_open()) {
          DWORD marker_process_id = 0u;
          marker_file >> marker_process_id;
          previous_launch_failed = marker_process_id != GetCurrentProcessId();
        }
        if (launch_upgrade_rules.empty()) {
          // Rules switched off since that launch: its marker would trip the guard when they are enabled again.
          if (previous_launch_failed) {
            std::filesystem::remove(marker_path, marker_error);
          }
        } else if (previous_launch_failed) {
          // The marker stays until present has saved UpgradeRulesEnabled=0, so a launch that never gets that far trips
          // the guard again.
          upgrade_rules_launch_state = UpgradeRulesLaunchState::CRASH_GUARD;
          {
            const std::unique_lock lock(upgrade_rules_ini.mutex);
            upgrade_rules_ini.enabled = false;
          }
          upgrade_rules_save_requested.store(true);
          reshade::log::message(
              reshade::log::level::warning,
              "devkit: upgrade rules switched off: the previous launch with rules ended before 600 presents "
              "(crash guard). Re-enable them with devkit_upgrade_rules.");
        } else {
          // Registered before the Devkit's init_device below, so the upgrade device data exists when it runs.
          renodx::utils::resource::upgrade::Use(fdw_reason);
          if (renodx::utils::resource::upgrade::shared.IsEventHandler()) {
            upgrade_rules_launch_state = UpgradeRulesLaunchState::APPLIED;
            std::filesystem::create_directories(marker_path.parent_path(), marker_error);
            std::ofstream marker_file(marker_path);
            marker_file << GetCurrentProcessId() << "\n";
            if (!marker_file) {
              reshade::log::message(
                  reshade::log::level::warning,
                  "devkit: could not write the upgrade rules crash marker; the crash guard is off for this launch.");
            }
            reshade::log::message(
                reshade::log::level::info,
                std::format(
                    "devkit: {} upgrade rule(s) will apply as the game creates resources.",
                    launch_upgrade_rules.size())
                    .c_str());
          } else {
            // Staying registered is harmless: the upgrade callbacks return early in a module that is not the handler.
            upgrade_rules_launch_state = UpgradeRulesLaunchState::MOD_OWNS_UPGRADES;
            reshade::log::message(
                reshade::log::level::warning,
                "devkit: upgrade rules not applied: a loaded RenoDX mod owns resource upgrades. Disable the mod to test "
                "rules.");
          }
        }
      }

      reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
      reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
      reshade::register_event<reshade::addon_event::init_command_list>(OnInitCommandList);
      reshade::register_event<reshade::addon_event::destroy_command_list>(OnDestroyCommandList);
      reshade::register_event<reshade::addon_event::reset_command_list>(OnResetCommandList);
      reshade::register_event<reshade::addon_event::init_pipeline>(OnInitPipelineTrackAddons);
      reshade::register_event<reshade::addon_event::init_pipeline>(OnInitPipeline);
      reshade::register_event<reshade::addon_event::bind_pipeline>(OnBindPipeline);
      reshade::register_event<reshade::addon_event::destroy_pipeline>(OnDestroyPipeline);
      reshade::register_event<reshade::addon_event::copy_resource>(OnCopyResource);
      reshade::register_event<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);
      reshade::register_event<reshade::addon_event::copy_buffer_to_texture>(OnCopyBufferToTexture);
      reshade::register_event<reshade::addon_event::resolve_texture_region>(OnResolveTextureRegion);
      reshade::register_event<reshade::addon_event::update_texture_region>(OnUpdateTextureRegion);
      reshade::register_event<reshade::addon_event::clear_unordered_access_view_uint>(OnClearUnorderedAccessViewUint);
      reshade::register_event<reshade::addon_event::clear_unordered_access_view_float>(OnClearUnorderedAccessViewFloat);
      reshade::register_event<reshade::addon_event::clear_render_target_view>(OnClearRenderTargetView);
      reshade::register_event<reshade::addon_event::destroy_resource>(OnDestroyResource);

      reshade::register_event<reshade::addon_event::push_constants>(OnPushConstants);
      reshade::register_event<reshade::addon_event::push_descriptors>(OnPushDescriptors);
      reshade::register_event<reshade::addon_event::draw>(OnDraw);
      reshade::register_event<reshade::addon_event::draw_indexed>(OnDrawIndexed);
      reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(OnDrawOrDispatchIndirect);
      reshade::register_event<reshade::addon_event::dispatch>(OnDispatch);
      reshade::register_event<reshade::addon_event::present>(OnPresent);
      reshade::register_event<reshade::addon_event::execute_command_list>(OnExecuteCommandList);
      reshade::register_event<reshade::addon_event::execute_secondary_command_list>(OnExecuteSecondaryCommandList);
      reshade::register_event<reshade::addon_event::begin_render_pass>(OnBeginRenderPass);
      reshade::register_event<reshade::addon_event::end_render_pass>(OnEndRenderPass);
      reshade::register_event<reshade::addon_event::barrier>(OnBarrier);
      reshade::register_event<reshade::addon_event::reshade_present>(OnReShadePresent);
      reshade::register_event<reshade::addon_event::finish_present>(OnFinishPresent);
      reshade::register_event<reshade::addon_event::destroy_command_queue>(OnDestroyCommandQueue);
      reshade::register_event<reshade::addon_event::destroy_effect_runtime>(OnDestroyEffectRuntime);
      reshade::register_event<reshade::addon_event::create_swapchain>(OnCreateSwapchain);
      reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
      reshade::register_event<reshade::addon_event::destroy_swapchain>(OnDestroySwapchain);

      reshade::register_overlay("RenoDX DevKit", OnRegisterOverlay);

      break;
    case DLL_PROCESS_DETACH:
      // On process termination (lpv_reserved set) the other threads are already gone, possibly holding the server's
      // locks, so nothing is stopped. Otherwise AddonUninit normally stopped the server and this is a no-op: every
      // ReShade unload path that reaches a started server calls AddonUninit before FreeLibrary.
      if (lpv_reserved == nullptr) {
        devkit_mcp_server_session::Stop(devkit_mcp_session);
      }
      if (original_wgl_swap_buffers != nullptr) {
        // Never let an exception leave DllMain.
        try {
          renodx::utils::detour::Uninstall(wgl_swap_buffers_detours);
        } catch (const std::exception&) {
          reshade::log::message(reshade::log::level::warning, "devkit: wglSwapBuffers detour removal failed");
        }
      }

      renodx::utils::trace::Use(fdw_reason);
      renodx::utils::constants::Use(fdw_reason);
      renodx::utils::descriptor::Use(fdw_reason);
      renodx::utils::state::Use(fdw_reason);
      renodx::utils::pipeline_layout::Use(fdw_reason);
      renodx::utils::shader::Use(fdw_reason);
      renodx::utils::shader::dump::Use(fdw_reason);
      renodx::utils::swapchain::Use(fdw_reason);
      renodx::utils::device_upgrade::Use(fdw_reason);
      renodx::utils::device_proxy::Use(fdw_reason);
      renodx::utils::gpu_fence::Use(fdw_reason);
      renodx::utils::resource::replace::Use(fdw_reason);
      renodx::utils::resource::replace::SetProvider({});
      // CRASH_GUARD never registered the handlers; MOD_OWNS_UPGRADES did, and may have been APPLIED at load.
      if (upgrade_rules_launch_state == UpgradeRulesLaunchState::APPLIED
          || upgrade_rules_launch_state == UpgradeRulesLaunchState::MOD_OWNS_UPGRADES) {
        // The crash marker stays: a failed launch (device removed, error shown) can still unload add-ons cleanly.
        renodx::utils::resource::upgrade::Use(fdw_reason);
      }
      renodx::utils::resource::Use(fdw_reason);
      renodx::utils::settings::internal::shared_registry.UnregisterModule();

      reshade::unregister_event<reshade::addon_event::init_device>(OnInitDevice);
      reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
      reshade::unregister_event<reshade::addon_event::present>(OnPresent);
      reshade::unregister_event<reshade::addon_event::init_command_list>(OnInitCommandList);
      reshade::unregister_event<reshade::addon_event::destroy_command_list>(OnDestroyCommandList);
      reshade::unregister_event<reshade::addon_event::reset_command_list>(OnResetCommandList);
      reshade::unregister_event<reshade::addon_event::init_pipeline>(OnInitPipelineTrackAddons);
      reshade::unregister_event<reshade::addon_event::init_pipeline>(OnInitPipeline);
      reshade::unregister_event<reshade::addon_event::bind_pipeline>(OnBindPipeline);
      reshade::unregister_event<reshade::addon_event::destroy_pipeline>(OnDestroyPipeline);
      reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyResource);
      reshade::unregister_event<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);
      reshade::unregister_event<reshade::addon_event::copy_buffer_to_texture>(OnCopyBufferToTexture);
      reshade::unregister_event<reshade::addon_event::resolve_texture_region>(OnResolveTextureRegion);
      reshade::unregister_event<reshade::addon_event::update_texture_region>(OnUpdateTextureRegion);
      reshade::unregister_event<reshade::addon_event::clear_unordered_access_view_uint>(OnClearUnorderedAccessViewUint);
      reshade::unregister_event<reshade::addon_event::clear_unordered_access_view_float>(OnClearUnorderedAccessViewFloat);
      reshade::unregister_event<reshade::addon_event::clear_render_target_view>(OnClearRenderTargetView);
      reshade::unregister_event<reshade::addon_event::destroy_resource>(OnDestroyResource);
      reshade::unregister_event<reshade::addon_event::create_swapchain>(OnCreateSwapchain);
      reshade::unregister_event<reshade::addon_event::dispatch>(OnDispatch);
      reshade::unregister_event<reshade::addon_event::execute_command_list>(OnExecuteCommandList);
      reshade::unregister_event<reshade::addon_event::execute_secondary_command_list>(OnExecuteSecondaryCommandList);
      reshade::unregister_event<reshade::addon_event::begin_render_pass>(OnBeginRenderPass);
      reshade::unregister_event<reshade::addon_event::end_render_pass>(OnEndRenderPass);
      reshade::unregister_event<reshade::addon_event::barrier>(OnBarrier);
      reshade::unregister_event<reshade::addon_event::reshade_present>(OnReShadePresent);
      reshade::unregister_event<reshade::addon_event::finish_present>(OnFinishPresent);
      reshade::unregister_event<reshade::addon_event::destroy_command_queue>(OnDestroyCommandQueue);
      reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(OnDestroyEffectRuntime);
      reshade::unregister_event<reshade::addon_event::create_resource>(OnCreateResource);
      reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
      reshade::unregister_event<reshade::addon_event::destroy_swapchain>(OnDestroySwapchain);
      reshade::unregister_event<reshade::addon_event::push_constants>(OnPushConstants);
      reshade::unregister_event<reshade::addon_event::push_descriptors>(OnPushDescriptors);
      reshade::unregister_event<reshade::addon_event::draw>(OnDraw);
      reshade::unregister_event<reshade::addon_event::draw_indexed>(OnDrawIndexed);
      reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(OnDrawOrDispatchIndirect);
      reshade::unregister_overlay("RenoDX DevKit", OnRegisterOverlay);

      break;
  }

  // renodx::utils::resource::Use(fdw_reason);

  // ResourceWatcher::Use(fdwReason);

  if (fdw_reason == DLL_PROCESS_DETACH) {
    reshade::unregister_addon(h_module);
  }

  return TRUE;
}
