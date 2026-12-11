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
#include <cstdint>
#include <format>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../../utils/mcp/arguments.hpp"
#include "../../../utils/mcp/types.hpp"
#include "../formatting.hpp"
#include "shader_hash.hpp"

namespace renodx::addons::devkit::mcp::shader_similarity {

using json = renodx::utils::mcp::json;
using ToolResult = renodx::utils::mcp::ToolResult;
namespace mcp_arguments = renodx::utils::mcp::arguments;

inline constexpr std::uint32_t DEFAULT_LIMIT = 20u;
inline constexpr std::uint32_t MAX_LIMIT = 100u;
inline constexpr double DEFAULT_MIN_SCORE = 0.25;
inline constexpr double WEIGHT_RESOURCE_BINDS = 0.45;
inline constexpr double WEIGHT_CBUFFER_SIZES = 0.20;
inline constexpr double WEIGHT_RT_RESOLUTION = 0.15;
inline constexpr double WEIGHT_FEATURES = 0.20;

struct ShaderFingerprint {
  std::uint32_t shader_hash = 0u;
  std::string shader_type;
  std::vector<std::string> resource_binds;
  std::vector<std::uint32_t> cbuffer_sizes;
  std::uint32_t draw_count = 0u;
  bool is_replaced = false;
  std::uint32_t primary_rt_width = 0u;
  std::uint32_t primary_rt_height = 0u;
  bool uses_3d_lut = false;
  bool has_luma_weights = false;
  bool has_tonemap_ops = false;
};

struct SimilarShaderMatch {
  std::uint32_t shader_hash = 0u;
  std::string shader_type;
  double score = 0.0;
  std::uint32_t draw_count = 0u;
  bool is_replaced = false;
  std::uint32_t primary_rt_width = 0u;
  std::uint32_t primary_rt_height = 0u;
  std::vector<std::string> reasons;
};

struct FingerprintCollection {
  ShaderFingerprint target;
  std::vector<ShaderFingerprint> candidates;
};

struct ToolContext {
  std::function<std::uint32_t(const json& arguments)> resolve_device_index;
  std::function<FingerprintCollection(std::uint32_t device_index, std::uint32_t target_shader_hash)> collect_fingerprints;
};

inline void AnalyzeShaderTextFeatures(std::string_view text, ShaderFingerprint* fingerprint) {
  if (text.empty() || fingerprint == nullptr) return;

  auto contains_icase = [](std::string_view haystack, std::string_view needle) -> bool {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (std::size_t i = 0u; i + needle.size() <= haystack.size(); ++i) {
      bool matched = true;
      for (std::size_t j = 0u; j < needle.size(); ++j) {
        if (std::tolower(static_cast<unsigned char>(haystack[i + j])) != std::tolower(static_cast<unsigned char>(needle[j]))) {
          matched = false;
          break;
        }
      }
      if (matched) return true;
    }
    return false;
  };

  auto contains_token_icase = [](std::string_view haystack, std::string_view token) -> bool {
    if (token.empty() || haystack.size() < token.size()) return false;
    const auto is_word_char = [](unsigned char ch) {
      return std::isalnum(ch) != 0 || ch == '_';
    };
    for (std::size_t i = 0u; i + token.size() <= haystack.size(); ++i) {
      bool matched = true;
      for (std::size_t j = 0u; j < token.size(); ++j) {
        if (std::tolower(static_cast<unsigned char>(haystack[i + j])) != std::tolower(static_cast<unsigned char>(token[j]))) {
          matched = false;
          break;
        }
      }
      if (!matched) continue;
      const bool left_ok = (i == 0u || !is_word_char(static_cast<unsigned char>(haystack[i - 1u])));
      const std::size_t end = i + token.size();
      const bool right_ok = (end == haystack.size() || !is_word_char(static_cast<unsigned char>(haystack[end])));
      if (left_ok && right_ok) return true;
    }
    return false;
  };

  if (!fingerprint->uses_3d_lut) {
    constexpr std::array<std::string_view, 5> LUT_PATTERNS = {
        "dcl_resource_texture3d",
        "texture3d",
        "sampler3d",
        "dim 3d",
        "tex3d",
    };
    for (const auto pattern : LUT_PATTERNS) {
      if (contains_icase(text, pattern)) {
        fingerprint->uses_3d_lut = true;
        break;
      }
    }
  }

  if (!fingerprint->has_luma_weights) {
    constexpr std::array<std::string_view, 6> LUMA_PATTERNS = {
        "0.2126",
        "0.7152",
        "0.0722",
        "0.299",
        "0.587",
        "0.114",
    };
    for (const auto pattern : LUMA_PATTERNS) {
      if (text.find(pattern) != std::string_view::npos) {
        fingerprint->has_luma_weights = true;
        break;
      }
    }
  }

  if (!fingerprint->has_tonemap_ops) {
    constexpr std::array<std::string_view, 6> CURVE_TOKENS = {
        "pow",
        "exp2",
        "log2",
        "rcp",
        "exp",
        "log",
    };
    bool has_curve_op = false;
    for (const auto token : CURVE_TOKENS) {
      if (contains_token_icase(text, token)) {
        has_curve_op = true;
        break;
      }
    }
    if (has_curve_op) {
      bool has_clamp_or_luma = fingerprint->has_luma_weights
                               || contains_token_icase(text, "clamp")
                               || contains_token_icase(text, "saturate")
                               || contains_token_icase(text, "fclamp")
                               || contains_icase(text, "_sat");
      if (has_clamp_or_luma) {
        fingerprint->has_tonemap_ops = true;
      }
    }
  }
}

[[nodiscard]] inline std::vector<SimilarShaderMatch> RankSimilarShaders(
    const ShaderFingerprint& target,
    const std::vector<ShaderFingerprint>& candidates,
    std::uint32_t limit) {
  if (limit == 0u || candidates.empty()) return {};

  auto make_sorted_unique_binds = [](const std::vector<std::string>& binds) {
    std::vector<std::string_view> sorted;
    sorted.reserve(binds.size());
    for (const auto& bind : binds) {
      if (!bind.empty()) {
        sorted.emplace_back(bind);
      }
    }
    std::ranges::sort(sorted);
    sorted.erase(std::ranges::unique(sorted).begin(), sorted.end());
    return sorted;
  };

  auto make_sorted_cbuffers = [](const std::vector<std::uint32_t>& sizes) {
    auto sorted = sizes;
    std::ranges::sort(sorted);
    return sorted;
  };

  const auto target_binds = make_sorted_unique_binds(target.resource_binds);
  const auto target_cbuffers = make_sorted_cbuffers(target.cbuffer_sizes);

  std::vector<SimilarShaderMatch> matches;
  matches.reserve(candidates.size());

  for (const auto& candidate : candidates) {
    if (candidate.shader_hash == target.shader_hash) continue;
    if (!target.shader_type.empty()
        && !candidate.shader_type.empty()
        && candidate.shader_type != target.shader_type) {
      continue;
    }

    double score = 0.0;
    std::vector<std::string> reasons;

    // 1. Resource binding Jaccard similarity (weight 0.45)
    const auto candidate_binds = make_sorted_unique_binds(candidate.resource_binds);
    std::size_t shared_binds = 0u;
    std::size_t target_idx = 0u;
    std::size_t candidate_idx = 0u;
    while (target_idx < target_binds.size() && candidate_idx < candidate_binds.size()) {
      if (target_binds[target_idx] == candidate_binds[candidate_idx]) {
        ++shared_binds;
        ++target_idx;
        ++candidate_idx;
      } else if (target_binds[target_idx] < candidate_binds[candidate_idx]) {
        ++target_idx;
      } else {
        ++candidate_idx;
      }
    }
    const std::size_t union_binds = target_binds.size() + candidate_binds.size() - shared_binds;
    if (union_binds > 0u) {
      score += WEIGHT_RESOURCE_BINDS * (static_cast<double>(shared_binds) / static_cast<double>(union_binds));
      if (shared_binds > 0u) {
        reasons.push_back(std::format("shared {}/{} resource bindings", shared_binds, union_binds));
      }
    }

    // 2. Constant buffer slot/size multiset Jaccard overlap (weight 0.20)
    const auto candidate_cbuffers = make_sorted_cbuffers(candidate.cbuffer_sizes);
    std::size_t shared_cbuffers = 0u;
    target_idx = 0u;
    candidate_idx = 0u;
    while (target_idx < target_cbuffers.size() && candidate_idx < candidate_cbuffers.size()) {
      if (target_cbuffers[target_idx] == candidate_cbuffers[candidate_idx]) {
        ++shared_cbuffers;
        ++target_idx;
        ++candidate_idx;
      } else if (target_cbuffers[target_idx] < candidate_cbuffers[candidate_idx]) {
        ++target_idx;
      } else {
        ++candidate_idx;
      }
    }
    const std::size_t union_cbuffers = target_cbuffers.size() + candidate_cbuffers.size() - shared_cbuffers;
    if (union_cbuffers > 0u) {
      score += WEIGHT_CBUFFER_SIZES * (static_cast<double>(shared_cbuffers) / static_cast<double>(union_cbuffers));
      if (shared_cbuffers > 0u) {
        reasons.push_back(std::format("shared {}/{} constant buffer slots/sizes", shared_cbuffers, union_cbuffers));
      }
    }

    // 3. Render-target resolution match (weight 0.15)
    if (target.primary_rt_width > 0u
        && target.primary_rt_height > 0u
        && candidate.primary_rt_width == target.primary_rt_width
        && candidate.primary_rt_height == target.primary_rt_height) {
      score += WEIGHT_RT_RESOLUTION;
      reasons.push_back(std::format("same RT size {}x{}", candidate.primary_rt_width, candidate.primary_rt_height));
    }

    // 4. Feature-tag match (weight 0.20)
    const std::array<std::pair<bool, bool>, 3> feature_pairs = {{
        {target.uses_3d_lut, candidate.uses_3d_lut},
        {target.has_luma_weights, candidate.has_luma_weights},
        {target.has_tonemap_ops, candidate.has_tonemap_ops},
    }};
    std::size_t feature_union = 0u;
    std::size_t feature_intersection = 0u;
    for (const auto& [target_has, candidate_has] : feature_pairs) {
      if (target_has || candidate_has) {
        ++feature_union;
      }
      if (target_has && candidate_has) {
        ++feature_intersection;
      }
    }
    if (feature_union > 0u) {
      score += WEIGHT_FEATURES * (static_cast<double>(feature_intersection) / static_cast<double>(feature_union));
      if (target.uses_3d_lut && candidate.uses_3d_lut) {
        reasons.emplace_back("both sample 3D LUT");
      }
      if (target.has_luma_weights && candidate.has_luma_weights) {
        reasons.emplace_back("both use luma weights");
      }
      if (target.has_tonemap_ops && candidate.has_tonemap_ops) {
        reasons.emplace_back("both have tonemap ops");
      }
    }

    matches.push_back(SimilarShaderMatch{
        .shader_hash = candidate.shader_hash,
        .shader_type = candidate.shader_type,
        .score = std::clamp(score, 0.0, 1.0),
        .draw_count = candidate.draw_count,
        .is_replaced = candidate.is_replaced,
        .primary_rt_width = candidate.primary_rt_width,
        .primary_rt_height = candidate.primary_rt_height,
        .reasons = std::move(reasons),
    });
  }

  std::ranges::sort(matches, [](const SimilarShaderMatch& lhs, const SimilarShaderMatch& rhs) {
    if (lhs.score != rhs.score) return lhs.score > rhs.score;
    if (lhs.draw_count != rhs.draw_count) return lhs.draw_count > rhs.draw_count;
    return lhs.shader_hash < rhs.shader_hash;
  });

  if (matches.size() > limit) {
    matches.resize(limit);
  }
  return matches;
}

[[nodiscard]] inline ToolResult HandleFindSimilarShadersTool(const json& arguments, const ToolContext& context) {
  if (!context.resolve_device_index || !context.collect_fingerprints) {
    throw std::runtime_error("The shader similarity tool context is not configured.");
  }

  const auto device_index = context.resolve_device_index(arguments);
  const auto target_shader_hash = shader_hash::GetRequired(arguments, "shaderHash");
  const auto limit = mcp_arguments::ValidateRange(
      "limit",
      mcp_arguments::GetOptional<std::uint32_t>(arguments, "limit").value_or(DEFAULT_LIMIT),
      1u,
      MAX_LIMIT);

  double min_score = DEFAULT_MIN_SCORE;
  if (const auto* min_score_val = mcp_arguments::FindValue(arguments, "minScore");
      min_score_val != nullptr && !min_score_val->is_null()) {
    if (!min_score_val->is_number()) {
      throw std::runtime_error("minScore must be a number.");
    }
    min_score = min_score_val->get<double>();
    if (!std::isfinite(min_score) || min_score < 0.0 || min_score > 1.0) {
      throw std::runtime_error("minScore must be between 0 and 1.");
    }
  }

  const bool include_replaced = mcp_arguments::GetOptional<bool>(arguments, "includeReplaced").value_or(true);

  const auto collection = context.collect_fingerprints(device_index, target_shader_hash);

  std::vector<ShaderFingerprint> filtered_candidates;
  filtered_candidates.reserve(collection.candidates.size());
  for (const auto& candidate : collection.candidates) {
    if (!include_replaced && candidate.is_replaced) continue;
    filtered_candidates.push_back(candidate);
  }

  auto ranked = RankSimilarShaders(
      collection.target,
      filtered_candidates,
      static_cast<std::uint32_t>(filtered_candidates.size()));

  std::erase_if(ranked, [min_score](const SimilarShaderMatch& match) {
    return match.score < min_score;
  });
  if (ranked.size() > limit) {
    ranked.resize(limit);
  }

  json matches_json = json::array();
  for (const auto& match : ranked) {
    matches_json.push_back(json{
        {"shaderHash", formatting::FormatShaderHash(match.shader_hash)},
        {"hashValue", match.shader_hash},
        {"shaderType", match.shader_type},
        {"score", std::round(match.score * 10000.0) / 10000.0},
        {"drawCount", match.draw_count},
        {"isReplaced", match.is_replaced},
        {"primaryRtWidth", match.primary_rt_width},
        {"primaryRtHeight", match.primary_rt_height},
        {"reasons", match.reasons},
    });
  }

  const auto target_hash_str = formatting::FormatShaderHash(collection.target.shader_hash);
  return ToolResult{
      .text = std::format(
          "Found {} shader(s) similar to {} on device #{} (evaluated {} candidate(s), minScore {:.2f}).",
          ranked.size(),
          target_hash_str,
          device_index,
          filtered_candidates.size(),
          min_score),
      .structured_content = json{
          {"deviceIndex", device_index},
          {"targetShaderHash", target_hash_str},
          {"target",
           json{
               {"shaderHash", target_hash_str},
               {"hashValue", collection.target.shader_hash},
               {"shaderType", collection.target.shader_type},
               {"drawCount", collection.target.draw_count},
               {"isReplaced", collection.target.is_replaced},
               {"resourceBinds", collection.target.resource_binds},
               {"cbufferSizes", collection.target.cbuffer_sizes},
               {"primaryRtWidth", collection.target.primary_rt_width},
               {"primaryRtHeight", collection.target.primary_rt_height},
               {"uses3dLut", collection.target.uses_3d_lut},
               {"hasLumaWeights", collection.target.has_luma_weights},
               {"hasTonemapOps", collection.target.has_tonemap_ops},
           }},
          {"candidateCount", filtered_candidates.size()},
          {"matchCount", ranked.size()},
          {"limit", limit},
          {"minScore", min_score},
          {"includeReplaced", include_replaced},
          {"matches", std::move(matches_json)},
      },
  };
}

}  // namespace renodx::addons::devkit::mcp::shader_similarity
