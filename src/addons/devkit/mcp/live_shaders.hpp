/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "../../../utils/mcp/types.hpp"
#include "../../../utils/mcp/arguments.hpp"
#include "./shader_hash.hpp"

namespace renodx::addons::devkit::mcp::live_shaders {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<ToolResult(std::uint32_t device_index, std::uint32_t shader_hash, const std::optional<std::string>& output_path)> dump_shader;
  std::function<ToolResult(const std::optional<std::string>& live_path)> set_live_shader_path;
  std::function<ToolResult(std::uint32_t device_index, bool dry_run)> load_live_shaders;
  std::function<ToolResult(std::uint32_t device_index)> unload_live_shaders;
  std::function<ToolResult(std::uint32_t device_index, std::uint32_t shader_hash, std::string_view source)> set_shader_source;
  std::function<ToolResult(std::uint32_t device_index, std::uint32_t shader_hash, bool bypass_draw)> set_draw_bypass;
  std::function<ToolResult(std::uint32_t device_index, std::uint32_t shader_hash, const std::optional<std::string>& output_directory)> write_shader_stub;
  std::function<ToolResult(std::uint32_t device_index, std::string_view action)> shader_coverage;
  std::function<ToolResult(std::string_view action)> auto_dump;
};

inline ToolResult HandleDumpShaderTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.dump_shader) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto shader_hash = shader_hash::GetRequired(arguments, "shaderHash");
  const auto output_path = mcp_arguments::GetOptional<std::string>(arguments, "outputPath");
  return context.dump_shader(device_index, shader_hash, output_path);
}

inline ToolResult HandleSetLiveShaderPathTool(const json& arguments, const ToolContext& context) {
  if (!context.set_live_shader_path) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto live_path = mcp_arguments::GetOptional<std::string>(arguments, "path");
  return context.set_live_shader_path(live_path);
}

inline ToolResult HandleLoadLiveShadersTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.load_live_shaders) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto dry_run = mcp_arguments::GetOptional<bool>(arguments, "dryRun").value_or(false);
  return context.load_live_shaders(device_index, dry_run);
}

inline ToolResult HandleUnloadLiveShadersTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.unload_live_shaders) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  return context.unload_live_shaders(context.resolve_device_index(arguments));
}

inline ToolResult HandleSetShaderSourceTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.set_shader_source) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto shader_hash = shader_hash::GetRequired(arguments, "shaderHash");
  const auto source = mcp_arguments::GetRequired<std::string>(arguments, "source");
  return context.set_shader_source(context.resolve_device_index(arguments), shader_hash, source);
}

inline ToolResult HandleSetDrawBypassTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.set_draw_bypass) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto shader_hash = shader_hash::GetRequired(arguments, "shaderHash");
  const auto bypass_draw = mcp_arguments::GetRequired<bool>(arguments, "bypass");
  return context.set_draw_bypass(context.resolve_device_index(arguments), shader_hash, bypass_draw);
}

inline ToolResult HandleAutoDumpTool(const json& arguments, const ToolContext& context) {
  if (!context.auto_dump) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  return context.auto_dump(mcp_arguments::GetOptional<std::string>(arguments, "action").value_or("status"));
}

inline ToolResult HandleShaderCoverageTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.shader_coverage) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto action = mcp_arguments::GetRequired<std::string>(arguments, "action");
  return context.shader_coverage(context.resolve_device_index(arguments), action);
}

inline ToolResult HandleWriteShaderStubTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.write_shader_stub) {
    throw std::runtime_error("The live shader tool context is not configured.");
  }

  const auto shader_hash = shader_hash::GetRequired(arguments, "shaderHash");
  const auto output_directory = mcp_arguments::GetOptional<std::string>(arguments, "outputDirectory");
  return context.write_shader_stub(context.resolve_device_index(arguments), shader_hash, output_directory);
}

}  // namespace renodx::addons::devkit::mcp::live_shaders
