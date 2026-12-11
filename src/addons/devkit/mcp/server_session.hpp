/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <atomic>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include <Windows.h>

#include <include/reshade.hpp>

#include "../../../utils/build_info.hpp"
#include "../../../utils/mcp/server.hpp"

namespace renodx::addons::devkit::mcp::server_session {

struct Session {
  std::mutex start_mutex;
  bool start_failed = false;
  // Set while Stop joins the connection threads, so a tool call polling on one of them ends its wait.
  std::atomic_bool stop_requested = false;
  renodx::utils::mcp::Server server;
};

inline Session Create(std::wstring_view pipe_prefix) {
  return Session{
      .server = renodx::utils::mcp::Server({
          .pipe_name = std::format(L"{}-{}", pipe_prefix, GetCurrentProcessId()),
          .server_name = "renodx-devkit",
          .server_title = "RenoDX DevKit",
          .server_version = std::string(renodx::build_info::kBuildVersion),
      }),
  };
}

inline void EnsureStarted(
    Session& session,
    const std::function<void(renodx::utils::mcp::Server&)>& register_tools,
    const std::function<std::string()>& get_pipe_name) {
  if (session.server.IsRunning()) return;
  // The listener can stop on its own (a failed CreateNamedPipeW) while a connection thread still runs a tool call, which
  // may be waiting for the next present. Start would join that thread here, on the presenting thread, stalling the game
  // until the call times out; the restart waits for a later present instead.
  if (session.server.IsConnected()) return;

  std::scoped_lock lock(session.start_mutex);
  if (session.server.IsRunning() || session.start_failed) return;

  register_tools(session.server);
  if (session.server.Start()) {
    reshade::log::message(
        reshade::log::level::info,
        std::format("devkit::mcp(Listening on {})", get_pipe_name()).c_str());
    return;
  }

  session.start_failed = true;
  reshade::log::message(reshade::log::level::warning, "devkit::mcp(Failed to start MCP server)");
}

inline void Stop(Session& session) {
  session.start_failed = false;
  session.stop_requested = true;
  session.server.Stop();
  session.stop_requested = false;
}

}  // namespace renodx::addons::devkit::mcp::server_session
