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
#include <limits>
#include <optional>
#include <shared_mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "resource_analysis.hpp"
#include "resource_handle.hpp"

namespace renodx::addons::devkit::mcp::anomaly_monitor {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr std::size_t MAX_EVENTS = 200u;
inline constexpr std::uint32_t MIN_SAMPLE_INTERVAL = 1u;
inline constexpr std::uint32_t MAX_SAMPLE_INTERVAL = 600u;
inline constexpr std::uint32_t DEFAULT_SAMPLE_INTERVAL = 30u;

enum class AnomalyKind : std::uint8_t {
  NEW_UNREPLACED_SHADER = 0,
  SWAPCHAIN_CHANGED = 1,
  NAN_INF_SPIKE = 2,
  SDR_CLAMP_DROP = 3,
  LIFTED_BLACK_FLOOR = 4,
};

[[nodiscard]] constexpr std::string_view AnomalyKindName(AnomalyKind kind) {
  switch (kind) {
    case AnomalyKind::NEW_UNREPLACED_SHADER: return "new_unreplaced_shader";
    case AnomalyKind::SWAPCHAIN_CHANGED:     return "swapchain_changed";
    case AnomalyKind::NAN_INF_SPIKE:         return "nan_inf_spike";
    case AnomalyKind::SDR_CLAMP_DROP:        return "sdr_clamp_drop";
    case AnomalyKind::LIFTED_BLACK_FLOOR:    return "lifted_black_floor";
  }
  return "unknown";
}

struct AnomalyEvent {
  std::uint64_t frame_index = 0u;
  AnomalyKind kind = AnomalyKind::NEW_UNREPLACED_SHADER;
  std::string message;
  json details = json::object();
};

// NOLINTNEXTLINE(readability-identifier-naming)
inline void to_json(json& j, const AnomalyEvent& event) {
  j = {
      {"frameIndex", event.frame_index},
      {"kind", std::string(AnomalyKindName(event.kind))},
      {"message", event.message},
      {"details", event.details},
  };
}

struct MonitorState {
  std::shared_mutex mutex;
  bool active = false;
  std::uint64_t frames_observed = 0u;
  std::uint32_t sample_every_n_frames = DEFAULT_SAMPLE_INTERVAL;
  std::uint64_t watch_view_handle = 0u;
  resource_analysis::Signal signal = resource_analysis::Signal::SCRGB;
  bool prefer_clone = true;
  bool saw_hdr_frame = false;
  std::unordered_set<std::uint32_t> baseline_shader_hashes;
  std::unordered_set<std::uint32_t> reported_shader_hashes;
  std::unordered_set<std::uint32_t> pending_shader_hashes;
  reshade::api::format last_swapchain_format = reshade::api::format::unknown;
  std::uint32_t last_swapchain_width = 0u;
  std::uint32_t last_swapchain_height = 0u;
  std::vector<AnomalyEvent> events;
};

namespace internal {

inline void AppendEvent(MonitorState* state, AnomalyEvent event) {
  if (state == nullptr) return;
  if (state->events.size() >= MAX_EVENTS) {
    state->events.erase(state->events.begin());
  }
  state->events.push_back(std::move(event));
}

[[nodiscard]] inline resource_analysis::Signal ParseSignal(std::string_view value) {
  if (value == "raw") return resource_analysis::Signal::RAW;
  if (value == "pq") return resource_analysis::Signal::PQ;
  if (value == "scrgb") return resource_analysis::Signal::SCRGB;
  throw std::runtime_error(std::format("Invalid signal '{}'. Expected 'raw', 'pq', or 'scrgb'.", value));
}

[[nodiscard]] inline std::string_view SignalName(resource_analysis::Signal signal) {
  switch (signal) {
    case resource_analysis::Signal::RAW:   return "raw";
    case resource_analysis::Signal::PQ:    return "pq";
    case resource_analysis::Signal::SCRGB: return "scrgb";
  }
  return "scrgb";
}

[[nodiscard]] inline json BuildStatusPayload(std::uint32_t device_index, const MonitorState& state) {
  json events_json = json::array();
  for (const auto& event : state.events) {
    events_json.push_back(event);
  }
  return json{
      {"deviceIndex", device_index},
      {"active", state.active},
      {"framesObserved", state.frames_observed},
      {"sampleEveryNFrames", state.sample_every_n_frames},
      {"resourceViewHandle", state.watch_view_handle == 0u ? json(nullptr) : json(formatting::FormatHandle(state.watch_view_handle))},
      {"signal", std::string(SignalName(state.signal))},
      {"preferClone", state.prefer_clone},
      {"sawHdrFrame", state.saw_hdr_frame},
      {"baselineShaderCount", state.baseline_shader_hashes.size()},
      {"reportedShaderCount", state.reported_shader_hashes.size()},
      {"swapchain",
       {
           {"format", formatting::StreamToString(state.last_swapchain_format)},
           {"width", state.last_swapchain_width},
           {"height", state.last_swapchain_height},
       }},
      {"eventCount", state.events.size()},
      {"events", std::move(events_json)},
  };
}

}  // namespace internal

inline void EvaluateSampledFrame(
    MonitorState* state,
    std::uint64_t frame_index,
    std::uint64_t nan_inf_count,
    double p1_luma,
    double p99_luma,
    double peak_luma,
    double sdr_white) {
  if (state == nullptr || sdr_white <= 0.0) return;

  if (nan_inf_count > 0u) {
    internal::AppendEvent(
        state,
        AnomalyEvent{
            .frame_index = frame_index,
            .kind = AnomalyKind::NAN_INF_SPIKE,
            .message = std::format("Frame {}: detected {} NaN/Inf pixel(s).", frame_index, nan_inf_count),
            .details = json{
                {"nanInfCount", nan_inf_count},
                {"peakLuma", peak_luma},
                {"sdrWhite", sdr_white},
            },
        });
  }

  if (peak_luma > sdr_white * 1.5) {
    state->saw_hdr_frame = true;
  }
  if (state->saw_hdr_frame && peak_luma > sdr_white * 0.2 && peak_luma <= sdr_white * 1.05) {
    internal::AppendEvent(
        state,
        AnomalyEvent{
            .frame_index = frame_index,
            .kind = AnomalyKind::SDR_CLAMP_DROP,
            .message = std::format(
                "Frame {}: peak luminance dropped to {:.3f} (<= {:.3f} SDR ceiling) after HDR frames were observed.",
                frame_index,
                peak_luma,
                sdr_white * 1.05),
            .details = json{
                {"peakLuma", peak_luma},
                {"p99Luma", p99_luma},
                {"sdrWhite", sdr_white},
            },
        });
  }

  if (p99_luma < sdr_white * 0.05 && p1_luma > sdr_white * 0.005) {
    internal::AppendEvent(
        state,
        AnomalyEvent{
            .frame_index = frame_index,
            .kind = AnomalyKind::LIFTED_BLACK_FLOOR,
            .message = std::format(
                "Frame {}: dark frame has lifted black floor (p1={:.4f}, p99={:.4f}, sdrWhite={:.2f}).",
                frame_index,
                p1_luma,
                p99_luma,
                sdr_white),
            .details = json{
                {"p1Luma", p1_luma},
                {"p99Luma", p99_luma},
                {"peakLuma", peak_luma},
                {"sdrWhite", sdr_white},
            },
        });
  }
}

inline void OnPresent(
    MonitorState* state,
    reshade::api::device* device,
    reshade::api::command_queue* queue,
    reshade::api::swapchain* swapchain,
    const resource_analysis::ProcessingContext& analysis_context,
    const std::function<bool(std::uint32_t)>& is_shader_replaced,
    const std::function<bool(reshade::api::resource_view)>& has_active_clone) {
  if (state == nullptr || device == nullptr) return;

  std::uint64_t frame_index = 0u;
  std::vector<std::uint32_t> candidate_shaders;
  bool should_sample = false;
  std::uint64_t watch_view_handle = 0u;
  auto signal = resource_analysis::Signal::SCRGB;
  bool prefer_clone = true;

  {
    std::unique_lock lock(state->mutex);
    if (!state->active) return;

    frame_index = ++state->frames_observed;

    if (swapchain != nullptr) {
      const auto back_buffer = swapchain->get_current_back_buffer();
      if (back_buffer.handle != 0u) {
        const auto desc = device->get_resource_desc(back_buffer);
        const auto format = desc.texture.format;
        const auto width = desc.texture.width;
        const auto height = desc.texture.height;
        if (state->last_swapchain_format == reshade::api::format::unknown
            && state->last_swapchain_width == 0u
            && state->last_swapchain_height == 0u) {
          state->last_swapchain_format = format;
          state->last_swapchain_width = width;
          state->last_swapchain_height = height;
        } else if (format != state->last_swapchain_format
                   || width != state->last_swapchain_width
                   || height != state->last_swapchain_height) {
          internal::AppendEvent(
              state,
              AnomalyEvent{
                  .frame_index = frame_index,
                  .kind = AnomalyKind::SWAPCHAIN_CHANGED,
                  .message = std::format(
                      "Frame {}: swapchain changed from {} {}x{} to {} {}x{}.",
                      frame_index,
                      formatting::StreamToString(state->last_swapchain_format),
                      state->last_swapchain_width,
                      state->last_swapchain_height,
                      formatting::StreamToString(format),
                      width,
                      height),
                  .details = json{
                      {"previousFormat", formatting::StreamToString(state->last_swapchain_format)},
                      {"previousWidth", state->last_swapchain_width},
                      {"previousHeight", state->last_swapchain_height},
                      {"format", formatting::StreamToString(format)},
                      {"width", width},
                      {"height", height},
                  },
              });
          state->last_swapchain_format = format;
          state->last_swapchain_width = width;
          state->last_swapchain_height = height;
        }
      }
    }

    if (!state->pending_shader_hashes.empty()) {
      candidate_shaders.assign(state->pending_shader_hashes.begin(), state->pending_shader_hashes.end());
      state->pending_shader_hashes.clear();
    }

    should_sample = (state->watch_view_handle != 0u
                     && state->sample_every_n_frames > 0u
                     && (frame_index % state->sample_every_n_frames) == 0u);
    watch_view_handle = state->watch_view_handle;
    signal = state->signal;
    prefer_clone = state->prefer_clone;
  }

  if (!candidate_shaders.empty()) {
    std::ranges::sort(candidate_shaders);
    std::vector<std::uint32_t> newly_replaced;
    std::vector<std::uint32_t> newly_unreplaced;
    for (const auto shader_hash : candidate_shaders) {
      if (is_shader_replaced && is_shader_replaced(shader_hash)) {
        newly_replaced.push_back(shader_hash);
      } else {
        newly_unreplaced.push_back(shader_hash);
      }
    }
    std::unique_lock lock(state->mutex);
    if (state->active) {
      for (const auto shader_hash : newly_replaced) {
        state->baseline_shader_hashes.insert(shader_hash);
      }
      for (const auto shader_hash : newly_unreplaced) {
        if (state->baseline_shader_hashes.contains(shader_hash)) continue;
        if (!state->reported_shader_hashes.insert(shader_hash).second) continue;
        internal::AppendEvent(
            state,
            AnomalyEvent{
                .frame_index = frame_index,
                .kind = AnomalyKind::NEW_UNREPLACED_SHADER,
                .message = std::format(
                    "Frame {}: new unreplaced shader {} drew.",
                    frame_index,
                    formatting::FormatShaderHash(shader_hash)),
                .details = json{
                    {"shaderHash", formatting::FormatShaderHash(shader_hash)},
                },
            });
      }
    }
  }

  if (!should_sample || watch_view_handle == 0u || queue == nullptr) return;

  const reshade::api::resource_view view{watch_view_handle};
  const bool effective_prefer_clone = prefer_clone && has_active_clone && has_active_clone(view);
  resource_analysis::internal::DecodedResourceReadback readback = {};
  if (const auto error = resource_analysis::internal::ReadbackResourceToFloat4(
          analysis_context,
          device,
          queue,
          view,
          effective_prefer_clone,
          std::nullopt,
          signal,
          {0u},
          &readback);
      error.has_value()) {
    return;
  }

  const auto pixel_count = static_cast<std::size_t>(readback.width) * static_cast<std::size_t>(readback.height);
  if (pixel_count == 0u || readback.rgba.size() < pixel_count * 4u) return;

  const double sdr_white = (signal == resource_analysis::Signal::RAW) ? 1.0 : 80.0;
  std::uint64_t nan_inf_count = 0u;
  double peak_luma = 0.0;
  std::vector<double> lumas;
  lumas.reserve(pixel_count);

  for (std::size_t i = 0u; i < pixel_count; ++i) {
    const float* px = readback.rgba.data() + (i * 4u);
    if (!std::isfinite(px[0]) || !std::isfinite(px[1]) || !std::isfinite(px[2])) {
      ++nan_inf_count;
      continue;
    }
    double luma = 0.0;
    if (signal == resource_analysis::Signal::RAW) {
      luma = (0.2126 * px[0]) + (0.7152 * px[1]) + (0.0722 * px[2]);
    } else {
      luma = resource_analysis::internal::DecodeDisplayLight(signal, px).luminance;
    }
    lumas.push_back(luma);
    peak_luma = std::max(peak_luma, luma);
  }

  double p1_luma = 0.0;
  double p99_luma = 0.0;
  if (!lumas.empty()) {
    const auto compute_percentile = [&lumas](double fraction) -> double {
      const auto index = static_cast<std::size_t>(fraction * static_cast<double>(lumas.size() - 1u));
      auto nth = lumas.begin() + static_cast<std::ptrdiff_t>(index);
      std::nth_element(lumas.begin(), nth, lumas.end());
      return *nth;
    };
    p1_luma = compute_percentile(0.01);
    p99_luma = compute_percentile(0.99);
  }

  std::unique_lock lock(state->mutex);
  if (!state->active) return;
  EvaluateSampledFrame(state, frame_index, nan_inf_count, p1_luma, p99_luma, peak_luma, sdr_white);
}

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<json(
      std::uint32_t device_index,
      std::uint64_t watch_view_handle,
      resource_analysis::Signal signal,
      std::uint32_t sample_every_n_frames,
      bool prefer_clone)>
      start;
  std::function<json(std::uint32_t device_index)> stop;
  std::function<json(std::uint32_t device_index)> clear;
  std::function<json(std::uint32_t device_index)> status;
};

[[nodiscard]] inline ToolResult HandleWatchAnomaliesTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.start || !context.stop || !context.clear || !context.status) {
    throw std::runtime_error("The anomaly monitor tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto action = mcp_arguments::GetOptional<std::string>(arguments, "action").value_or("status");

  if (action == "start") {
    const auto watch_view_handle = resource_handle::GetOptional(arguments, "resourceViewHandle").value_or(0u);
    const auto signal_name = mcp_arguments::GetOptional<std::string>(arguments, "signal").value_or("scrgb");
    const auto signal = internal::ParseSignal(signal_name);
    auto sample_every_n_frames = mcp_arguments::GetOptional<std::uint32_t>(arguments, "sampleEveryNFrames").value_or(DEFAULT_SAMPLE_INTERVAL);
    sample_every_n_frames = mcp_arguments::ValidateRange<std::uint32_t>(
        "sampleEveryNFrames",
        sample_every_n_frames,
        MIN_SAMPLE_INTERVAL,
        MAX_SAMPLE_INTERVAL);
    const auto prefer_clone = mcp_arguments::GetOptional<bool>(arguments, "preferClone").value_or(true);

    auto payload = context.start(device_index, watch_view_handle, signal, sample_every_n_frames, prefer_clone);
    return ToolResult{
        .text = std::format(
            "Started passive anomaly monitor on device #{} ({} baseline shaders, sampling {} every {} frame(s)).",
            device_index,
            payload.value("baselineShaderCount", std::size_t{0}),
            watch_view_handle == 0u ? "swapchain/shaders only" : formatting::FormatHandle(watch_view_handle),
            sample_every_n_frames),
        .structured_content = std::move(payload),
    };
  }

  if (action == "stop") {
    auto payload = context.stop(device_index);
    return ToolResult{
        .text = std::format(
            "Stopped anomaly monitor on device #{} ({} frame(s) observed, {} event(s) recorded).",
            device_index,
            payload.value("framesObserved", std::uint64_t{0}),
            payload.value("eventCount", std::size_t{0})),
        .structured_content = std::move(payload),
    };
  }

  if (action == "clear") {
    auto payload = context.clear(device_index);
    return ToolResult{
        .text = std::format("Cleared anomaly monitor events on device #{}.", device_index),
        .structured_content = std::move(payload),
    };
  }

  if (action == "status") {
    auto payload = context.status(device_index);
    return ToolResult{
        .text = std::format(
            "Anomaly monitor on device #{} is {} ({} frame(s) observed, {} event(s)).",
            device_index,
            payload.value("active", false) ? "active" : "inactive",
            payload.value("framesObserved", std::uint64_t{0}),
            payload.value("eventCount", std::size_t{0})),
        .structured_content = std::move(payload),
    };
  }

  throw std::runtime_error(std::format("Unknown action '{}'. Expected 'status', 'start', 'stop', or 'clear'.", action));
}

}  // namespace renodx::addons::devkit::mcp::anomaly_monitor
