/*
 * Copyright (C) 2026 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>

#include "../../../utils/mcp/types.hpp"

namespace renodx::addons::devkit::mcp::tool_catalog {
inline constexpr std::uint32_t MAX_CAPTURE_DELAY_SECONDS = 30u;
inline constexpr std::uint32_t MAX_CAPTURE_KEY_WAIT_SECONDS = 60u;
// A snapshot frame took 30-60 s in Sleeping Dogs (about 4400 draws); twice that leaves room for heavier frames.
inline constexpr std::uint32_t MAX_SNAPSHOT_COMPLETION_WAIT_SECONDS = 120u;

inline renodx::utils::mcp::InputSchemaProperty MakeFlexibleHandleProperty() {
  return renodx::utils::mcp::InputSchemaProperty{
      .types = {"string"},
  };
}

inline renodx::utils::mcp::InputSchemaProperty MakeFlexibleUploadPathsProperty() {
  return renodx::utils::mcp::InputSchemaProperty{
      .types = {"array"},
      .item_types = {"string"},
      .item_enum_values = {
          "create_resource",
          "update_texture_region",
          "copy_buffer_to_texture",
      },
  };
}

inline renodx::utils::mcp::InputSchemaProperty MakeTextureReplaceRulesProperty() {
  using InputSchemaProperty = renodx::utils::mcp::InputSchemaProperty;

  return InputSchemaProperty{
      .types = {"array"},
      .item_types = {"object"},
      .item_properties = {
          {"name", {.types = {"string"}}},
          {"enabled", {.types = {"boolean"}}},
          {"uploadPaths",
           {
               MakeFlexibleUploadPathsProperty(),
           }},
          {"subresource", {.types = {"integer"}, .minimum = 0}},
          {"requireFullUpdate", {.types = {"boolean"}}},
          {"requireUploadHeapSource", {.types = {"boolean"}}},
          {"format", {.types = {"integer"}, .minimum = 0}},
          {"usageInclude", {.types = {"integer"}, .minimum = 0}},
          {"usageExclude", {.types = {"integer"}, .minimum = 0}},
          {"width", {.types = {"integer"}}},
          {"height", {.types = {"integer"}}},
          {"depthOrLayers", {.types = {"integer"}}},
          {"allowDynamic", {.types = {"boolean"}}},
          {"allowMultisampled", {.types = {"boolean"}}},
      },
  };
}

inline const renodx::utils::mcp::ToolCatalog METADATA = {
    {
        "devkit_status",
        {
            .title = "Devkit Status",
            .description = "Summarize tracked devices, the selected device and snapshot activity. serverInfo.modulePath and moduleLastWriteUtc name the loaded Devkit file and its last write time, to tell which build is installed. isD3D9PureDevice (only when true) marks a D3D9 device created with D3DCREATE_PUREDEVICE; devkit_get_draw still reads its state. A RenoDX Display Proxy's D3D11 device (DX9 or OpenGL proxy mods, or the Devkit's Device Proxy) is listed after the game's device with isProxy true and backBufferViews: it is measure-only, for devkit_analyze_resource (measurePoint frame_end), devkit_watch_region (end-of-frame numbers) and devkit_dump_resource_with_hash; every other device tool refuses it. Full reference: docs/DEVKIT_MCP.md, 'Choosing the right device'.",
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_select_device",
        {
            .title = "Select Device",
            .description = "Change the currently selected devkit device by index.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
                .required = {"deviceIndex"},
            },
        },
    },
    {
        "devkit_list_shaders",
        {
            .title = "List Shaders",
            .description = "List tracked shaders for a device, optionally filtered by stage.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"stage", {.types = {"string"}}},
                    {"limit", {.types = {"integer"}, .minimum = 1, .maximum = 5000}},
                    {"offset", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_get_shader",
        {
            .title = "Get Shader",
            .description = "Return metadata for a tracked shader and optionally include disassembly or decompilation text via a named view or a views array. DXBC uses configured cmd_Decompiler.exe; DXIL uses the internal DXC decompiler. Optional fields projects the response object to only the requested keys.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"view", {.types = {"string"}, .enum_values = {"summary", "disassembly", "decompilation", "all"}}},
                    {"views", {.types = {"array"}, .item_types = {"string"}, .item_enum_values = {"disassembly", "decompilation"}}},
                    {"maxTextLength", {.types = {"integer"}, .minimum = 1}},
                    {"fields", {.types = {"array"}, .item_types = {"string"}}},
                },
                .required = {"shaderHash"},
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_dump_shader",
        {
            .title = "Dump Shader",
            .description = "Write a tracked shader's original bytecode to disk for external decompilers or archiving.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"outputPath", {.types = {"string"}}},
                },
                .required = {"shaderHash"},
            },
        },
    },
    {
        "devkit_set_tools_path",
        {
            .title = "Set Tools Path",
            .description = "Query or change the directory used for DirectX and Vulkan shader tools from the repo bin directory.",
            .input_schema = {
                .properties = {
                    {"path", {.types = {"string"}}},
                },
            },
        },
    },
    {
        "devkit_set_live_shader_path",
        {
            .title = "Set Live Shader Path",
            .description = "Query or change the directory used by the devkit live shader compiler.",
            .input_schema = {
                .properties = {
                    {"path", {.types = {"string"}}},
                },
            },
        },
    },
    {
        "devkit_load_live_shaders",
        {
            .title = "Load Live Shaders",
            .description = "Compile and activate shader replacements from the configured live shader directory for the selected device (or compile-only check when dryRun is true, returning results and structured compiler diagnostics without mutating live pipelines or disk_shader state). Each file that failed to compile lists compilationError and structured diagnostics (file, line, column, severity, message); when dryRun is false, failed shaders are left with no replacement so the game's original shader runs (devkit_unload_live_shaders restores mod replacements).",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"dryRun", {.types = {"boolean"}}},
                },
            },
        },
    },
    {
        "devkit_unload_live_shaders",
        {
            .title = "Unload Live Shaders",
            .description = "Remove the live shader file replacements from the selected device. Only shaders whose source is a live file are reset; a shader a game mod also replaces goes back to the mod's version, so the mod keeps running. (The overlay's Unload Shaders menu item still removes every runtime replacement, the mod's included.)",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
            },
        },
    },
    {
        "devkit_set_shader_source",
        {
            .title = "Set Shader Source",
            .description = "Choose what one shader hash draws with from its next bind: 'original' (the game's shader), 'addon' (the game mod's replacement; refused when no add-on replaces the hash or the Devkit has not synced replacements yet) or 'file' (the compiled live shader file; refused without one). Same as the overlay's Original/Add-on/File choice: use it to find which replaced shader causes an artifact, then switch back. Only that hash changes: the mod's resource upgrades, clones and swap-chain proxy stay, so 'original' is not a vanilla view of the game. On D3D12/Vulkan the switch destroys a pipeline that command lists in flight may still use, so a crash or device loss is possible there. Returns previousSource, source, addonReplacesShader and hasLiveFile. Full reference: docs/DEVKIT_MCP.md.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"source", {.types = {"string"}, .enum_values = {"original", "addon", "file"}}},
                },
                .required = {"shaderHash", "source"},
            },
        },
    },
    {
        "devkit_set_draw_bypass",
        {
            .title = "Set Draw Bypass",
            .description = "Skip (bypass true) or draw again (bypass false) the draws and dispatches that have this shader hash bound in any stage, like the overlay's per-shader Draw button: use it to find which shader produces an artifact. Applied at the next present (the call times out after 15 s when the game is not presenting), in every pass the shader draws in, until set back or the game restarts. Not mesh or ray dispatches; D3D12 bundles and command lists recorded once and executed again keep their draws. Refused for a hash the device has not seen. Returns bypassedShaders; devkit_list_shaders shows bypassDraw per shader. Full reference: docs/DEVKIT_MCP.md.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"bypass", {.types = {"boolean"}}},
                },
                .required = {"shaderHash", "bypass"},
            },
        },
    },
    {
        "devkit_auto_dump",
        {
            .title = "Auto Dump",
            .description = "Dump every shader the game creates to the Devkit's dump folder as it first appears, for long playtests (any API). action 'enable' or 'disable' switches the overlay's Auto Dump setting, saved in ReShade.ini as [renodx-dev] AutoDump so it stays on across launches; 'status' (default) only reports. Each dump writes a ReShade.log line, marked '(unported)' when no game mod replacement and no loaded live file covers the shader. The report gives enabled, dumpDirectory, pendingCount, dumpedCount and unportedCount, then the newest 64 unported and dumped shaders. Full reference: docs/DEVKIT_MCP.md, 'Auto Dump'.",
            .input_schema = {
                .properties = {
                    {"action", {.types = {"string"}, .enum_values = {"status", "enable", "disable"}}},
                },
            },
        },
    },
    {
        "devkit_shader_coverage",
        {
            .title = "Shader Coverage",
            .description = "Record which replaced shaders (a game mod's replacements and the live shader files the Devkit knows on this device) actually draw while the person plays. action 'start' takes the current set of replaced shaders and starts counting, 'status' reports without stopping, 'stop' ends the recording and reports: neverDrawn first (replacements the session did not exercise: test those scenes), then drawn with draws, framesSeen and first/lastFrame; at most 64 per group, the counts are complete. start is refused while a recording runs. A recording ends with its device. Not on a Display Proxy device. Full reference: docs/DEVKIT_MCP.md, 'Shader coverage'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"action", {.types = {"string"}, .enum_values = {"start", "status", "stop"}}},
                },
                .required = {"action"},
            },
        },
    },
    {
        "devkit_write_shader_stub",
        {
            .title = "Write Shader Stub",
            .description = "Write a tracked shader's decompiled source to a file named the way the live-shader loader expects: 0x<HASH>.<kind>_<major>_<minor>.hlsl for DirectX DXBC (SM 4/5) and DXIL (SM 6+), 0x<HASH>.<stage>.vk.glsl for Vulkan SPIR-V (spirv-cross GLSL), and 0x<HASH>.<stage>.glsl for OpenGL GLSL. outputDirectory (absolute; created if missing) defaults to the Devkit's dump folder; refused when the folder already holds a 0x<HASH>.* file so nothing is overwritten. Full reference: docs/DEVKIT_MCP.md.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"outputDirectory", {.types = {"string"}}},
                },
                .required = {"shaderHash"},
            },
        },
    },
    {
        "devkit_list_draws",
        {
            .title = "List Draws",
            .description = "List draw records from the selected device's current snapshot cache, with optional filters for method, shader hash, stage, and binding/render-target counts. compact keeps only concise per-draw fields (index, method, shaderHashes, renderTargetCount, copy handles).",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"method", {.types = {"string"}}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"activeShaderStage", {.types = {"string"}}},
                    {"minSrvCount", {.types = {"integer"}, .minimum = 0}},
                    {"minUavCount", {.types = {"integer"}, .minimum = 0}},
                    {"minConstantCount", {.types = {"integer"}, .minimum = 0}},
                    {"minRenderTargetCount", {.types = {"integer"}, .minimum = 0}},
                    {"minPipelineCount", {.types = {"integer"}, .minimum = 0}},
                    {"compact", {.types = {"boolean"}}},
                    {"limit", {.types = {"integer"}, .minimum = 1, .maximum = 1000}},
                    {"offset", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_list_replacements",
        {
            .title = "List Replacements",
            .description = "List every shader hash an add-on registered a replacement for on the device (compileTime: replaced when the game creates a pipeline; runtime: replaced when a pipeline is bound), with how the current snapshot's draws used it: snapshotDraws (draws whose pipeline uses the original hash) and snapshotDrawsReplaced (of those, draws with the replacement in effect). snapshotDraws 0 means the hash did not draw in the snapshot frame; snapshotDraws above snapshotDrawsReplaced means the original shader still drew. Counts need a finished snapshot (devkit_queue_snapshot); snapshotPending is true while one is queued or capturing. Paged (limit, default 100; offset), in hash order; drawnOnly keeps only hashes the snapshot drew. Full reference: docs/DEVKIT_MCP.md, 'Replacement status'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"drawnOnly", {.types = {"boolean"}}},
                    {"limit", {.types = {"integer"}, .minimum = 1, .maximum = 5000}},
                    {"offset", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_frame_overview",
        {
            .title = "Frame Overview",
            .description = "Summarize the current snapshot in one call: commands grouped into passes (draw range for devkit_get_draw, targets with format, size, swap chain, upgrade and clone state, blend, shader hashes), writtenTextures with the passes that write each texture and the draws that read it, and candidate hints, each with the rule that matched: tonemap, video, LUT textures with builder and reader passes, UI, output (the last pass writing a swap-chain back buffer) and sharedShaders (a candidate's shader that also draws in a pass of another role, so a replacement of that hash changes all of them). Hints are candidates, not proof: confirm with devkit_get_draw, the shader and devkit_watch_region. Passes an add-on draws through the ReShade API, such as a mod's swap-chain proxy pass, are never in a snapshot. maxPasses (default 40) goes to candidates first, then the latest passes; maxResources (default 32) caps writtenTextures. saveBaseline (absolute path ending in .json, overwritten) writes every pass's structure to a file, which survives a game restart; compareWith (such a file) adds comparison: passes aligned in frame order, then the format, shader, command-count and hint changes per pass. Use it before/after a resource upgrade or mod change, on the same spot. Needs a finished snapshot (devkit_queue_snapshot). Full reference: docs/DEVKIT_MCP.md, 'Frame overview'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"maxPasses", {.types = {"integer"}, .minimum = 1, .maximum = 2000}},
                    {"maxResources", {.types = {"integer"}, .minimum = 0, .maximum = 2000}},
                    {"saveBaseline", {.types = {"string"}}},
                    {"compareWith", {.types = {"string"}}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_get_draw",
        {
            .title = "Get Draw",
            .description = "Return full details for a single captured draw of the current snapshot, including shaders, bindings, render targets and blend state. includeConstantValues adds the constant values the draw saw: per bound constant buffer floatValues and uintValues (32-bit words, at most 4096 bytes from the bound offset) with valuesSource saying how they were read (cpu_cache: D3D10/11/OpenGL; cpu_mapped: D3D12; gpu_copy: Vulkan) or why not (untracked: the Devkit setting 'Trace Constant Buffers' was off when the game started; not_cpu_readable; not_copied; not_read_by_shader), plus pushConstants (D3D12 root constants, Vulkan push constants, D3D9 shader constants with register N at word 4*N, the float ones read from the device at the draw, OpenGL glUniform* values at word 4*location; at most 1024 words each) and valueNames (the active shader's own variable names: name, index into the values, count in words; empty when the game stripped the reflection). Apart from the D3D9 float constants, pushed values come only from calls the game makes during snapshot frames. Every D3D9 draw also adds d3d9State (vertex format, alpha test, texture transforms, sRGB write and sampler state), and a D3D9 draw without a pixel shader adds fixedFunction (the texture stages). Optional compact omits bulky fields (blendState, d3d9State, fixedFunction, pipelines, shaderResourceBinds, and raw constant buffer value arrays), and optional fields projects the returned object to only the requested keys (plus deviceIndex and index). Full reference: docs/DEVKIT_MCP.md, 'Constant values', 'D3D9 fixed-function stages' and 'D3D9 porting state'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"drawIndex", {.types = {"integer"}, .minimum = 0}},
                    {"includeConstantValues", {.types = {"boolean"}}},
                    {"compact", {.types = {"boolean"}}},
                    {"fields", {.types = {"array"}, .item_types = {"string"}}},
                },
                .required = {"drawIndex"},
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_analyze_resource",
        {
            .title = "Analyze Resource",
            .description = "Copy a tracked resource view (or its instantiated clone with preferClone) into a readback texture at the next present and summarize its contents; every analysis has signalHints and pixelsAnyChannelExactly1. Options: a pixel region (regionX/regionY/regionWidth/regionHeight, all four together); signal 'pq' (HDR10 ST 2084 BT.2020) or 'scrgb' (linear, 1.0 = 80 nits, BT.709) for nits with percentiles, shares above 203/400/1000/4000 nits and saturation/hue statistics; outputPath for a PNG preview, an RGBA16F EXR dump or (ending in .json) the finished result itself; banding true for gradient step statistics (use a region on a smooth gradient); frames (1-32) for that many consecutive frames with per-frame numbers and their summary; abShaderHash for an A/B of that shader between abSourceA and abSourceB ('original', 'addon' or 'file'), frames per side, alternating (D3D9, D3D10, D3D11 and OpenGL only; refused while the Devkit's Live Reload is on; run A against A first for the noise floor). measurePoint 'present' (default) reads before ReShade's effects and overlay; 'frame_end' reads after every add-on's present handler and after ReShade's visible effects and overlay. frames above 1 and an A/B need 'present' and no image outputPath. With a RenoDX Display Proxy, pass the proxy device's deviceIndex and one of its backBufferViews, with 'frame_end'. Multisampled textures are resolved first on D3D9/D3D10/D3D11/OpenGL and refused on D3D12/Vulkan. The game stalls while each frame is analyzed, and other Devkit tool calls wait. waitForKey (F1 to F12) first waits, at most 60 s, until the person presses that key in the game; delaySeconds (0-30) then delays the capture, so it can land on gameplay after the game is unpaused. Full reference: docs/DEVKIT_MCP.md, section 10.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"outputPath", {.types = {"string"}}},
                    {"previewMode", {.types = {"string"}, .enum_values = {"clamped", "neutwo", "heatmap"}}},
                    {"preferClone", {.types = {"boolean"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                    {"measurePoint", {.types = {"string"}, .enum_values = {"present", "frame_end"}}},
                    {"frames", {.types = {"integer"}, .minimum = 1, .maximum = 32}},
                    {"banding", {.types = {"boolean"}}},
                    {"abShaderHash", MakeFlexibleHandleProperty()},
                    {"abSourceA", {.types = {"string"}, .enum_values = {"original", "addon", "file"}}},
                    {"abSourceB", {.types = {"string"}, .enum_values = {"original", "addon", "file"}}},
                },
                .required = {"resourceViewHandle"},
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_watch_region",
        {
            .title = "Watch Region",
            .description = "Measure a pixel region of a texture on the GPU before every command that writes it (draws, dispatches, copies, clears, resolves, updates; a D3D12/Vulkan render pass counts as one writer listing its draws) and once at the end of every frame, then report which writers changed the region and how: the first tool for where HDR gets clamped and which draw applies the grade. frames=1 returns a per-writer trace in command order (commandIndex is offset from devkit_list_draws indexes: match by shader hash and order, or pass withSnapshot, which gives each traced command its snapshotDraw index, targets and inputs and can take up to two minutes longer); frames>1 aggregates per writer: executions, how often the region changed, the peak before and after, how often the peak was lowered or values went from above 1.0 to at most 1.0, the most repeated after-peak (a ceiling) and alpha (maxAlpha, raisedAlphaAboveOneExecutions). Writers that could not be measured are counted per reason, never dropped. The region (all four values together) defaults to the whole texture; signal 'pq' or 'scrgb' reports nits; shaderHash limits measuring to writers using that shader; includeUnchanged also lists writers that changed nothing (frames=1); verify cross-checks one measurement on the CPU; scratchBudgetMB (default 512) caps the VRAM used for region copies. D3D11, D3D12, Vulkan, OpenGL (GL 4.3 compute; no multisampled, depth or three-channel formats) and D3D9 only as D3D9Ex. On the back buffer the end-of-frame numbers include ReShade's visible effects and overlay; on a Display Proxy device only the end-of-frame numbers count. Blocks until the watch completes. waitForKey and delaySeconds as in devkit_analyze_resource. Full reference: docs/DEVKIT_MCP.md, 'Watching a region over time'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"preferClone", {.types = {"boolean"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"frames", {.types = {"integer"}, .minimum = 1, .maximum = 3600}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"includeUnchanged", {.types = {"boolean"}}},
                    {"withSnapshot", {.types = {"boolean"}}},
                    {"verify", {.types = {"boolean"}}},
                    {"scratchBudgetMB", {.types = {"integer"}, .minimum = 1, .maximum = 8192}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
                .required = {"resourceViewHandle"},
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_gpu_timing",
        {
            .title = "GPU Timing",
            .description = "GPU time per pass and per shader of normally running frames, from timestamp queries (D3D11, D3D12, Vulkan, OpenGL). A run lasts a few dozen presents while the game keeps rendering; phases alternate between instrumented frames (a stamp per draw) and plain frames, and frame.instrumentedMinusPlainMs/Fraction shows how much the stamps changed the frame GPU time (contaminated above 10%). It reports the heaviest passes (medianMs and minMs over the frames that have the pass, shaderHashes, targets) and shaders, never single draws; passes are matched to the latest devkit_queue_snapshot when the layout agrees (snapshotLink, snapshotFirstDraw/snapshotLastDraw). frame.cpuBound means the GPU waits for the CPU and per-pass times include that idle time. Clears, copies, D3D12 bundles, D3D11 deferred contexts and other queues are not stamped (see untimed). Numbers are for relative comparison (mod against vanilla, same scene and camera, Release builds). stablePowerState (D3D12 only, needs Windows Developer Mode) pins the GPU clock. One run per device at a time; the call fails after 15 s if the game presents nothing. Not on a Display Proxy device. Full reference: docs/DEVKIT_MCP.md, 'GPU time per pass and shader'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"frames", {.types = {"integer"}, .minimum = 1, .maximum = 32}},
                    {"maxListed", {.types = {"integer"}, .minimum = 1, .maximum = 500}},
                    {"maxStamps", {.types = {"integer"}, .minimum = 1024, .maximum = 524288}},
                    {"stablePowerState", {.types = {"boolean"}}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_dump_resource_with_hash",
        {
            .title = "Dump Resource With Hash",
            .description = "Read back a tracked resource view, compute a raw-byte CRC32, prefer a matching tracked upload CRC when available, and dump a hash-named PNG for replacement workflows. Multisampled textures are resolved first, as in devkit_analyze_resource.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"outputDirectory", {.types = {"string"}}},
                    {"namePrefix", {.types = {"string"}}},
                    {"preferClone", {.types = {"boolean"}}},
                },
                .required = {"resourceViewHandle", "outputDirectory"},
            },
        },
    },
    {
        "devkit_analyze_lut",
        {
            .title = "Analyze LUT",
            .description = "Read a texture as a colour lookup table, at the Devkit's next present, and summarize it without dumping images. layout: '3d' (an N x N x N 3D texture), 'strip_x' (a 2D N*N x N strip), 'strip_y' (N x N*N) or 'auto' (default, picked from the shape); flipY when the image is stored bottom-up. Returns size, format, corners (a primary at the wrong corner means the layout or flipY is wrong), neutralAxis and its monotonicity, identityDeviation and isIdentity, outputRange, valuesAboveOne, nonFiniteValues and allZero (usually the LUT is built later in the frame or its texture is reused: read it from a pass that samples it). The numbers are in the LUT's own encoding, not display light. outputPath (absolute .csv) writes every lattice point for N up to 65. preferClone reads a mod's active clone. 3D LUTs are refused on Vulkan; a D3D9 volume needs a lockable pool. Full reference: docs/DEVKIT_MCP.md, 'LUTs'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"layout", {.types = {"string"}, .enum_values = {"auto", "3d", "strip_x", "strip_y"}}},
                    {"flipY", {.types = {"boolean"}}},
                    {"outputPath", {.types = {"string"}}},
                    {"preferClone", {.types = {"boolean"}}},
                },
                .required = {"resourceViewHandle"},
            },
        },
    },
    {
        "devkit_set_resource_clone",
        {
            .title = "Set Resource Clone",
            .description = "Enable or disable devkit clone hotswap on a tracked texture resource for live comparison.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceHandle", MakeFlexibleHandleProperty()},
                    {"enabled", {.types = {"boolean"}}},
                },
                .required = {"resourceHandle", "enabled"},
            },
        },
    },
    {
        "devkit_replace_resource_with_file",
        {
            .title = "Replace Resource With File",
            .description = "Enable clone hotswap for a tracked resource or view, create a clone if needed, and upload a PNG or uncompressed RGBA16F EXR into that clone for immediate live replacement.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"resourceHandle", MakeFlexibleHandleProperty()},
                    {"path", {.types = {"string"}}},
                },
                .required = {"path"},
            },
        },
    },
    {
        "devkit_upgrade_rules",
        {
            .title = "Upgrade Rules",
            .description = "Resource upgrade rules tried without building a mod: saved in ReShade.ini as [renodx-dev] UpgradeRule0..7 plus UpgradeRulesEnabled (off by default) and applied at the NEXT launch as the game creates its resources; nothing changes in the running game. action: 'status' (default; launchState applied, off, mod_owns_upgrades or crash_guard, appliedRules and savedRules), 'add' (resourceHandle becomes the narrowest rule; refused when it matches more than this one resource unless allowMultiple or an index is passed; does not enable), 'enable', 'disable', 'remove' (rule slot) and 'clear'. Refused while a loaded RenoDX mod owns resource upgrades. Full reference: docs/DEVKIT_MCP.md, 'Upgrade rules for the next launch'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"action", {.types = {"string"}, .enum_values = {"status", "add", "remove", "clear", "enable", "disable"}}},
                    {"resourceHandle", MakeFlexibleHandleProperty()},
                    {"rule", {.types = {"integer"}, .minimum = 0, .maximum = 7}},
                    {"index", {.types = {"integer"}, .minimum = -1}},
                    {"allowMultiple", {.types = {"boolean"}}},
                },
            },
        },
    },
    {
        "devkit_set_texture_replace_enabled",
        {
            .title = "Set Texture Replace Enabled",
            .description = "Enable or disable devkit boot/create texture replacement interception globally.",
            .input_schema = {
                .properties = {
                    {"enabled", {.types = {"boolean"}}},
                },
                .required = {"enabled"},
            },
        },
    },
    {
        "devkit_reload_texture_replace_boot_cache",
        {
            .title = "Reload Texture Replace Boot Cache",
            .description = "Reload pre-decoded PNG replacements from the devkit boot directory for future create_resource initial-data replacements.",
        },
    },
    {
        "devkit_set_texture_replace_rules",
        {
            .title = "Set Texture Replace Rules",
            .description = "Replace the texture-replacement rule list for a device. Rule fields are descriptor/path filters used before any replacement provider is invoked.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"rules", MakeTextureReplaceRulesProperty()},
                },
                .required = {"rules"},
            },
        },
    },
    {
        "devkit_get_texture_replace_state",
        {
            .title = "Get Texture Replace State",
            .description = "Return boot/create texture-replacement enable state, provider state, active rules, observation count, and observed upload stats for a device.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_list_texture_replace_observations",
        {
            .title = "List Texture Replace Observations",
            .description = "List identified texture upload observations with CRC, format, dimensions, upload path, and hit counters.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"limit", {.types = {"integer"}, .minimum = 1, .maximum = 5000}},
                    {"offset", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_clear_texture_replace_observations",
        {
            .title = "Clear Texture Replace Observations",
            .description = "Clear captured texture upload observations for a device and reset observation hit counters.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
            },
        },
    },
    {
        "devkit_dump_texture_replace_observation",
        {
            .title = "Dump Texture Replace Observation",
            .description = "Dump captured bytes for an identified texture observation to disk for offline editing. Use .png for RGBA8/BGRA8 families, .bin for raw bytes, or pass the boot directory to use the canonical boot/create replacement filename.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"observationIndex", {.types = {"integer"}, .minimum = 0}},
                    {"outputPath", {.types = {"string"}}},
                },
                .required = {"observationIndex", "outputPath"},
            },
        },
    },
    {
        "devkit_snapshot_summary",
        {
            .title = "Snapshot Summary",
            .description = "Summarize cached snapshot counts for a device.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_queue_snapshot",
        {
            .title = "Queue Snapshot",
            .description = "Queue a new snapshot capture for a device on the next present. waitForKey (F1 to F12) first waits, at most 60 s, until the person presses that key in the game (the call fails without capturing if they do not); delaySeconds (0-30) then waits that long before queueing, so the snapshot can land on gameplay after the game is unpaused. waitForCompletion also waits, at most 120 s, until the captured frame and its processing are finished and returns that device's snapshot summary, so no polling is needed; it fails when the device is destroyed meanwhile, and at the limit. Other Devkit tool calls wait until this call returns.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                    {"waitForCompletion", {.types = {"boolean"}}},
                },
            },
        },
    },
    {
        "devkit_measure_tone_curve",
        {
            .title = "Measure Tone Curve",
            .description = "Measure the effective transfer of one pass from the current snapshot: the input and the first render target of drawIndex (e.g. the tonemap candidate of devkit_frame_overview) are read at the same present and paired pixel by pixel (same size required; a region applies to both). inputSlot picks the input (default: the first shader resource of the target's size, preferring a float one). Input luminance (inputSignal raw, scrgb or pq) is split into log-spaced bins (bins 4-128, default 24), each with its median input and median output (outputSignal). Also midGray with its log-log slope, peakOutputP99_9, highestMedianOutput and shoulderInput. Refused when the snapshot shows a later command writing either texture again, unless allowLaterWriters (use a region away from what they touch), and while a snapshot is queued or capturing. It is the pass's overall mapping, grading and local effects included, not a formula. The textures are read live, so take the snapshot on the same scene. waitForKey/delaySeconds as in devkit_analyze_resource. Full reference: docs/DEVKIT_MCP.md, 'Tone curve of a pass'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"drawIndex", {.types = {"integer"}, .minimum = 0}},
                    {"inputSlot", {.types = {"integer"}, .minimum = 0}},
                    {"inputSignal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"outputSignal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"bins", {.types = {"integer"}, .minimum = 4, .maximum = 128}},
                    {"allowLaterWriters", {.types = {"boolean"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
                .required = {"drawIndex"},
            },
        },
    },
    {
        "devkit_list_mod_settings",
        {
            .title = "List Mod Settings",
            .description = "List live settings and preset state from loaded RenoDX game mods via the cross-addon settings registry. Optional filters: mod (substring on name or overlayTitle), section, query (substring on key or label), and includeReadOnly (default false, excluding labels, bullets, text, and custom rows).",
            .input_schema = {
                .properties = {
                    {"mod", {.types = {"string"}}},
                    {"section", {.types = {"string"}}},
                    {"query", {.types = {"string"}}},
                    {"includeReadOnly", {.types = {"boolean"}}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_set_mod_setting",
        {
            .title = "Set Mod Setting",
            .description = "Modify a loaded RenoDX game mod's preset or settings via the cross-addon settings registry. Pass mod when more than one mod is registered, optional save (default false) to persist to ReShade.ini, and one action: presetIndex (0 = Off, 1..N = presets), reset: true (with optional resetGlobal), or key with value (number), textValue (string), or trigger: true (button).",
            .input_schema = {
                .properties = {
                    {"mod", {.types = {"string"}}},
                    {"presetIndex", {.types = {"integer"}, .minimum = 0}},
                    {"reset", {.types = {"boolean"}}},
                    {"resetGlobal", {.types = {"boolean"}}},
                    {"key", {.types = {"string"}}},
                    {"value", {.types = {"number"}}},
                    {"textValue", {.types = {"string"}}},
                    {"trigger", {.types = {"boolean"}}},
                    {"save", {.types = {"boolean"}}},
                },
            },
        },
    },
    {
        "devkit_trace_resource_chain",
        {
            .title = "Trace Resource Chain",
            .description = "Walk backwards through the current snapshot's command graph from a target resource (default: the last swapchain write) to trace upstream producers, formats, upgrades/clones, shaders, role hints, and non-float 8-bit/10-bit SDR clamp bottlenecks.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceHandle", MakeFlexibleHandleProperty()},
                    {"maxDepth", {.types = {"integer"}, .minimum = 1, .maximum = 64}},
                    {"maxNodes", {.types = {"integer"}, .minimum = 1, .maximum = 256}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_diff_draw_constants",
        {
            .title = "Diff Draw Constants",
            .description = "Capture and diff constant buffers and push constants across draws or snapshots, interpreting changed 32-bit words as float and uint32 with shader reflection variable names. action: 'diff' (default, against saved baseline or otherDrawIndex), 'capture' (save baseline under label), 'list', or 'clear'.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"action", {.types = {"string"}, .enum_values = {"diff", "capture", "list", "clear"}}},
                    {"label", {.types = {"string"}}},
                    {"drawIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"otherDrawIndex", {.types = {"integer"}, .minimum = 0}},
                    {"epsilon", {.types = {"number"}, .minimum = 0}},
                    {"maxChanges", {.types = {"integer"}, .minimum = 1, .maximum = 512}},
                },
            },
        },
    },
    {
        "devkit_diff_resources",
        {
            .title = "Diff Resources",
            .description = "Spatially compare two resource views on the same frame (resourceViewHandleA + resourceViewHandleB) or compare one resource view before/after switching a shader (resourceViewHandleA + shaderHash + sourceA + sourceB). Returns pixel change counts, max/mean delta, luminance delta, changed bounding box, NaN/Inf/negative/headroom deltas, and optionally writes a false-color diff PNG to outputPath.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandleA", MakeFlexibleHandleProperty()},
                    {"resourceViewHandleB", MakeFlexibleHandleProperty()},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"sourceA", {.types = {"string"}, .enum_values = {"original", "addon", "file"}}},
                    {"sourceB", {.types = {"string"}, .enum_values = {"original", "addon", "file"}}},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"region", {.types = {"object"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"preferClone", {.types = {"boolean"}}},
                    {"measurePoint", {.types = {"string"}, .enum_values = {"present", "frame_end"}}},
                    {"threshold", {.types = {"number"}, .minimum = 0}},
                    {"outputPath", {.types = {"string"}}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
                .required = {"resourceViewHandleA"},
            },
        },
    },
    {
        "devkit_find_similar_shaders",
        {
            .title = "Find Similar Shaders",
            .description = "Rank tracked shaders on the selected device by structural similarity to a target shader hash (clustering shader permutations via resource bindings, constant buffer sizes/slots, render-target resolution, and LUT/luma/tonemap features).",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"shaderHash", MakeFlexibleHandleProperty()},
                    {"limit", {.types = {"integer"}, .minimum = 1, .maximum = 100}},
                    {"minScore", {.types = {"number"}, .minimum = 0, .maximum = 1}},
                    {"includeReplaced", {.types = {"boolean"}}},
                },
                .required = {"shaderHash"},
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_compare_tonemappers",
        {
            .title = "Compare Tonemappers",
            .description = "Sweep 2 to 8 tonemapper/mod setting or preset candidates on a live resource view (waiting settleFrames presents per candidate, then restoring all modified mod settings and preset state via an RAII guard with save=false). Evaluates OKLab SDR fidelity, shadow P1 luma delta, highlight hue twist, mid/bright highlight chroma preservation, luminance percentiles, peak clipping, and NaN/Inf/negative counts against baselineIndex, optionally writing per-candidate heatmap and spatial diff PNGs to outputDir.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"mod", {.types = {"string"}}},
                    {"settingKey", {.types = {"string"}}},
                    {"candidates",
                     {
                         .types = {"array"},
                         .item_types = {"object"},
                         .item_properties = {
                             {"label", {.types = {"string"}}},
                             {"value", {.types = {"number"}}},
                             {"presetIndex", {.types = {"integer"}, .minimum = 0}},
                             {"settings", {.types = {"object"}}},
                         },
                     }},
                    {"baselineIndex", {.types = {"integer"}, .minimum = 0}},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"peakNitsTarget", {.types = {"number"}, .minimum = 0}},
                    {"region", {.types = {"object"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"preferClone", {.types = {"boolean"}}},
                    {"measurePoint", {.types = {"string"}, .enum_values = {"present", "frame_end"}}},
                    {"settleFrames", {.types = {"integer"}, .minimum = 1, .maximum = 10}},
                    {"outputDir", {.types = {"string"}}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
                .required = {"resourceViewHandle", "candidates"},
            },
        },
    },
    {
        "devkit_swapchain_info",
        {
            .title = "Swapchain Info",
            .description = "Report swapchain format, size, buffer count, swap effect, flags, ReShade/DXGI color spaces, Windows display HDR telemetry (DXGI_OUTPUT_DESC1: luminance nits, primaries, bits per color, HDR state across D3D9/OpenGL/Vulkan/D3D11/D3D12), and RenoDX Display Proxy status.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_suggest_upgrade_rule",
        {
            .title = "Suggest Upgrade Rule",
            .description = "Evaluate tracked resources on the selected device and suggest the simplest non-colliding renodx::mods::swapchain::ResourceUpgradeInfo rule (progressively testing old_format, usage_include, aspect_ratio, and exact/BACK_BUFFER dimensions) with collision counts and a ready-to-paste C++ snippet.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"resourceHandle", MakeFlexibleHandleProperty()},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_generate_test_pattern",
        {
            .title = "Generate Test Pattern",
            .description = "Generate a deterministic uncompressed RGBA16F OpenEXR HDR test pattern ('hdr_stress', 'gray_ramp', 'hue_sweep', or 'smpte_hdr') to an absolute .exr path for injection or shader calibration.",
            .input_schema = {
                .properties = {
                    {"outputPath", {.types = {"string"}}},
                    {"pattern", {.types = {"string"}, .enum_values = {"hdr_stress", "gray_ramp", "hue_sweep", "smpte_hdr"}}},
                    {"width", {.types = {"integer"}, .minimum = 64, .maximum = 4096}},
                    {"height", {.types = {"integer"}, .minimum = 64, .maximum = 4096}},
                    {"maxLinear", {.types = {"number"}, .minimum = 1, .maximum = 1000}},
                },
                .required = {"outputPath"},
            },
        },
    },
    {
        "devkit_audit_ui",
        {
            .title = "Audit UI Separation",
            .description = "Compare a pre-UI scene view and post-UI output view in linear display nits to verify UI paper-white scaling, detect double-gamma or unscaled HDR UI, and count NaN/Inf, negative RGB, and over-bright UI pixels. If beforeViewHandle or afterViewHandle is omitted, auto-discovers from the current snapshot's first ui_overlay pass.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"beforeViewHandle", MakeFlexibleHandleProperty()},
                    {"afterViewHandle", MakeFlexibleHandleProperty()},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"expectedUiNits", {.types = {"number"}, .minimum = 1}},
                    {"threshold", {.types = {"number"}, .minimum = 0}},
                    {"preferClone", {.types = {"boolean"}}},
                    {"measurePoint", {.types = {"string"}, .enum_values = {"present", "frame_end"}}},
                    {"region", {.types = {"object"}}},
                    {"regionX", {.types = {"integer"}, .minimum = 0}},
                    {"regionY", {.types = {"integer"}, .minimum = 0}},
                    {"regionWidth", {.types = {"integer"}, .minimum = 1}},
                    {"regionHeight", {.types = {"integer"}, .minimum = 1}},
                    {"delaySeconds", {.types = {"integer"}, .minimum = 0, .maximum = MAX_CAPTURE_DELAY_SECONDS}},
                    {"waitForKey", {.types = {"string"}, .enum_values = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"}}},
                },
            },
            .annotations = {
                .read_only_hint = true,
            },
        },
    },
    {
        "devkit_scaffold_game_mod",
        {
            .title = "Scaffold Game Mod",
            .description = "Generate a starter RenoDX game mod directory (shared.h, addon.cpp, metadata.json) from the current snapshot, pre-populated with ResourceUpgradeInfo rules from TraceBackward 8/10-bit bottlenecks, discovered tonemap candidate hashes + sibling permutations, UI overlay shader hashes, and standard neutral settings.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"gameSlug", {.types = {"string"}}},
                    {"gameName", {.types = {"string"}}},
                    {"outputDir", {.types = {"string"}}},
                    {"overwrite", {.types = {"boolean"}}},
                    {"maxDepth", {.types = {"integer"}, .minimum = 1, .maximum = 64}},
                },
                .required = {"gameSlug", "gameName", "outputDir"},
            },
        },
    },
    {
        "devkit_watch_anomalies",
        {
            .title = "Watch Anomalies",
            .description = "Passive playtest anomaly monitor watching for newly drawn unreplaced shaders, swapchain format/size changes, and (when resourceViewHandle is provided) periodic NaN/Inf spikes, HDR-to-SDR clamp drops, and lifted black floors.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"action", {.types = {"string"}, .enum_values = {"status", "start", "stop", "clear"}}},
                    {"resourceViewHandle", MakeFlexibleHandleProperty()},
                    {"signal", {.types = {"string"}, .enum_values = {"raw", "pq", "scrgb"}}},
                    {"sampleEveryNFrames", {.types = {"integer"}, .minimum = 1, .maximum = 600}},
                    {"preferClone", {.types = {"boolean"}}},
                },
            },
        },
    },
    {
        "devkit_set_split_screen",
        {
            .title = "Set Split Screen",
            .description = "Control the live split-screen wipe comparing a captured baseline frame on the left against the live back buffer on the right.",
            .input_schema = {
                .properties = {
                    {"deviceIndex", {.types = {"integer"}, .minimum = 0}},
                    {"enabled", {.types = {"boolean"}}},
                    {"position", {.types = {"number"}, .minimum = 0, .maximum = 1}},
                    {"captureBaseline", {.types = {"boolean"}}},
                    {"clearBaseline", {.types = {"boolean"}}},
                },
            },
        },
    },
};

}  // namespace renodx::addons::devkit::mcp::tool_catalog
