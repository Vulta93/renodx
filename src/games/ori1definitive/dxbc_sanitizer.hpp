#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ori_dxbc {

namespace internal {

inline uint32_t ReadU32(const uint8_t* p) {
  uint32_t v = 0;
  std::memcpy(&v, p, sizeof(v));
  return v;
}

inline void WriteU32(uint8_t* p, uint32_t v) {
  std::memcpy(p, &v, sizeof(v));
}

inline uint32_t RotL(uint32_t x, uint32_t n) {
  return (x << n) | (x >> (32u - n));
}

inline void Md5Block(uint32_t state[4], const uint32_t m[16]) {
  static constexpr uint32_t MD5_SHIFT[64] = {
      7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
      5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
      4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
      6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
  };
  static constexpr uint32_t MD5_SIN[64] = {
      0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
      0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
      0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
      0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
      0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
      0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
      0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
      0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
      0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
      0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
      0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
      0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
      0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
      0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
      0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
      0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u,
  };

  uint32_t a = state[0];
  uint32_t b = state[1];
  uint32_t c = state[2];
  uint32_t d = state[3];

  for (uint32_t i = 0; i < 64; ++i) {
    uint32_t f = 0;
    uint32_t g = 0;
    if (i < 16) {
      f = (b & c) | ((~b) & d);
      g = i;
    } else if (i < 32) {
      f = (d & b) | ((~d) & c);
      g = (5u * i + 1u) & 15u;
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (3u * i + 5u) & 15u;
    } else {
      f = c ^ (b | (~d));
      g = (7u * i) & 15u;
    }
    uint32_t tmp = d;
    d = c;
    c = b;
    b = b + RotL(a + f + MD5_SIN[i] + m[g], MD5_SHIFT[i]);
    a = tmp;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
}

// Microsoft's custom DXBC MD5 checksum over bytes [20 .. size).
inline void ComputeDxbcChecksum(uint8_t* dxbc, size_t size) {
  const uint8_t* data = dxbc + 20;
  const size_t len = size - 20;

  uint32_t state[4] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};

  size_t full_blocks = len / 64;
  for (size_t i = 0; i < full_blocks; ++i) {
    uint32_t block[16];
    std::memcpy(block, data + i * 64, 64);
    Md5Block(state, block);
  }

  const size_t rem = len % 64;
  uint8_t tail[64] = {};
  uint32_t block[16] = {};
  if (rem >= 56) {
    std::memcpy(tail, data + full_blocks * 64, rem);
    tail[rem] = 0x80;
    std::memcpy(block, tail, 64);
    Md5Block(state, block);
    std::memset(block, 0, sizeof(block));
    block[0] = static_cast<uint32_t>(len * 8);
    block[15] = static_cast<uint32_t>((len * 2) | 1u);
    Md5Block(state, block);
  } else {
    WriteU32(tail, static_cast<uint32_t>(len * 8));
    if (rem > 0) {
      std::memcpy(tail + 4, data + full_blocks * 64, rem);
    }
    tail[4 + rem] = 0x80;
    WriteU32(tail + 60, static_cast<uint32_t>((len * 2) | 1u));
    std::memcpy(block, tail, 64);
    Md5Block(state, block);
  }

  std::memcpy(dxbc + 4, state, 16);
}

inline bool IsDeclarationOpcode(uint32_t op) {
  // D3D10/11 declaration opcodes: 0x58..0x6A, 0x6C..0x6F, plus SM5 dcl opcodes 0x8E..0xA0.
  return (op >= 0x58u && op <= 0x6Fu && op != 0x6Bu) || (op >= 0x8Eu && op <= 0xA0u);
}

inline bool OpcodeHasSingleDst(uint32_t op) {
  // Opcodes with NO destination operand (from d3d10tokenizedprogramformat.hpp):
  // 0x02 break, 0x03 breakc, 0x04 call, 0x05 callc, 0x06 case, 0x07 continue,
  // 0x08 continuec, 0x09 cut, 0x0A default, 0x0D discard, 0x12 else, 0x13 emit,
  // 0x14 emitThenCut, 0x15 endif, 0x16 endloop, 0x17 endswitch, 0x1F if,
  // 0x30 loop, 0x3A nop, 0x3E ret, 0x3F retc, 0x4A switch, 0x6B customdata.
  switch (op) {
    case 0x02u:
    case 0x03u:
    case 0x04u:
    case 0x05u:
    case 0x06u:
    case 0x07u:
    case 0x08u:
    case 0x09u:
    case 0x0Au:
    case 0x0Du:
    case 0x12u:
    case 0x13u:
    case 0x14u:
    case 0x15u:
    case 0x16u:
    case 0x17u:
    case 0x1Fu:
    case 0x30u:
    case 0x3Au:
    case 0x3Eu:
    case 0x3Fu:
    case 0x4Au:
    case 0x6Bu:
      return false;
    default:
      return !IsDeclarationOpcode(op);
  }
}

inline bool OpcodeHasTwoDsts(uint32_t op) {
  // sincos (0x44), udiv (0x4E), imul (0x2B), umul (0x53), swapc (0x8D)
  return op == 0x44u || op == 0x4Eu || op == 0x2Bu || op == 0x53u || op == 0x8Du;
}

// Advance past one SM4.0 operand starting at tokens[pos]; returns new pos (0 on error).
inline size_t SkipOperand(const uint32_t* tokens, size_t count, size_t pos) {
  if (pos >= count) return 0;
  uint32_t op0 = tokens[pos++];
  uint32_t ext = (op0 >> 31) & 1u;
  while (ext) {
    if (pos >= count) return 0;
    ext = (tokens[pos++] >> 31) & 1u;
  }
  uint32_t op_type = (op0 >> 12) & 0xFFu;
  uint32_t num_comp = op0 & 0x3u;
  if (op_type == 4u) {  // IMMEDIATE32
    size_t n = (num_comp == 2u) ? 4u : 1u;
    return (pos + n <= count) ? (pos + n) : 0;
  }
  if (op_type == 5u) {  // IMMEDIATE64
    size_t n = (num_comp == 2u) ? 8u : 2u;
    return (pos + n <= count) ? (pos + n) : 0;
  }
  uint32_t dim = (op0 >> 20) & 0x3u;
  for (uint32_t d = 0; d < dim; ++d) {
    uint32_t rep = (op0 >> (22u + d * 3u)) & 0x7u;
    if (rep == 0u) {  // IMMEDIATE32
      if (pos + 1 > count) return 0;
      pos += 1;
    } else if (rep == 1u) {  // IMMEDIATE64
      if (pos + 2 > count) return 0;
      pos += 2;
    } else if (rep == 2u) {  // RELATIVE
      pos = SkipOperand(tokens, count, pos);
      if (pos == 0) return 0;
    } else if (rep == 3u) {  // IMMEDIATE32_PLUS_RELATIVE
      if (pos + 1 > count) return 0;
      pos += 1;
      pos = SkipOperand(tokens, count, pos);
      if (pos == 0) return 0;
    } else if (rep == 4u) {  // IMMEDIATE64_PLUS_RELATIVE
      if (pos + 2 > count) return 0;
      pos += 2;
      pos = SkipOperand(tokens, count, pos);
      if (pos == 0) return 0;
    }
  }
  return pos;
}

// If tokens[pos] is an OUTPUT operand writing to o0, redirect it in-place to TEMP r[temp_idx].
inline bool TryRedirectO0Operand(uint32_t* tokens, size_t count, size_t pos, uint32_t temp_idx, bool* redirected) {
  if (redirected == nullptr) return false;
  *redirected = false;
  if (pos >= count) return false;
  uint32_t op0 = tokens[pos];
  uint32_t op_type = (op0 >> 12) & 0xFFu;
  if (op_type != 2u) return true;  // Not OUTPUT
  // Check extended token & 1D immediate32 index
  size_t idx_pos = pos + 1;
  uint32_t ext = (op0 >> 31) & 1u;
  while (ext) {
    if (idx_pos >= count) return false;
    ext = (tokens[idx_pos++] >> 31) & 1u;
  }
  uint32_t dim = (op0 >> 20) & 0x3u;
  uint32_t rep0 = (op0 >> 22) & 0x7u;
  if (dim != 1u || rep0 != 0u || idx_pos >= count) return false;
  if (tokens[idx_pos] == 0u) {
    // Change operand_type from OUTPUT (2) to TEMP (0)
    tokens[pos] = (op0 & ~(0xFFu << 12)) | (0u << 12);
    tokens[idx_pos] = temp_idx;
    *redirected = true;
  }
  return true;
}

}  // namespace internal

// Patches a D3D11 SM4.0/SM5.0 pixel shader DXBC blob so that:
//   o0.rgb = min(max(o0.rgb, 0.0), max_rgb)   (kills NaN, -Inf, <0, +Inf while preserving HDR)
//   o0.a   = saturate(o0.a)                   (kills alpha > 1 / < 0 / NaN / Inf)
// Returns true and fills `out_dxbc` on success; returns false if the shader cannot be safely patched.
inline bool SanitizePixelShaderO0(const uint8_t* dxbc, size_t dxbc_size, std::vector<uint8_t>* out_dxbc, float max_rgb = 16.0f) {
  if (dxbc == nullptr || out_dxbc == nullptr || dxbc_size < 32) return false;
  if (std::memcmp(dxbc, "DXBC", 4) != 0) return false;

  const uint32_t total_size = internal::ReadU32(dxbc + 24);
  const uint32_t chunk_count = internal::ReadU32(dxbc + 28);
  if (total_size > dxbc_size || chunk_count == 0 || 32u + chunk_count * 4u > total_size) return false;

  // Locate SHDR or SHEX chunk
  uint32_t shdr_idx = UINT32_MAX;
  uint32_t shdr_off = 0;
  uint32_t shdr_size = 0;
  for (uint32_t i = 0; i < chunk_count; ++i) {
    uint32_t off = internal::ReadU32(dxbc + 32 + i * 4);
    if (off + 8 > total_size) return false;
    if (std::memcmp(dxbc + off, "SHDR", 4) == 0 || std::memcmp(dxbc + off, "SHEX", 4) == 0) {
      shdr_idx = i;
      shdr_off = off;
      shdr_size = internal::ReadU32(dxbc + off + 4);
      break;
    }
  }
  if (shdr_idx == UINT32_MAX || shdr_size < 8 || (shdr_size % 4) != 0 || shdr_off + 8 + shdr_size > total_size) {
    return false;
  }

  const size_t token_count = shdr_size / 4;
  std::vector<uint32_t> tokens(token_count);
  std::memcpy(tokens.data(), dxbc + shdr_off + 8, shdr_size);

  // Verify Pixel Shader (program_type == 0 in upper 16 bits of tokens[0])
  if (((tokens[0] >> 16) & 0xFFFFu) != 0u) return false;
  if (tokens[1] != token_count) return false;

  // Pass 1: inspect declarations (dcl_temps, dcl_output o0.<mask>), find end of decls, check for retc
  size_t dcl_temps_pos = SIZE_MAX;
  uint32_t num_temps = 0;
  uint32_t o0_mask = 0;
  size_t last_dcl_end = 2;
  bool seen_non_dcl = false;
  size_t ret_count = 0;

  for (size_t pos = 2; pos < token_count;) {
    uint32_t tok = tokens[pos];
    uint32_t op = tok & 0x7FFu;
    uint32_t inst_len = (op == 0x6Bu) ? ((pos + 1 < token_count) ? tokens[pos + 1] : 0u) : ((tok >> 24) & 0x7Fu);
    if (inst_len == 0 || pos + inst_len > token_count) return false;

    if (op == 0x3Fu || op == 0x2Eu || op == 0x04u || op == 0x05u) {  // retc, label, call, callc: bail safely
      return false;
    }
    if (op == 0x3Eu) {  // ret
      ret_count++;
    }

    if (internal::IsDeclarationOpcode(op) || op == 0x6Bu) {
      if (!seen_non_dcl) {
        last_dcl_end = pos + inst_len;
      }
      if (op == 0x68u && inst_len == 2) {  // dcl_temps
        dcl_temps_pos = pos;
        num_temps = tokens[pos + 1];
      } else if (op == 0x65u && inst_len >= 3) {  // dcl_output
        uint32_t dst_op = tokens[pos + 1];
        uint32_t dst_type = (dst_op >> 12) & 0xFFu;
        uint32_t dst_dim = (dst_op >> 20) & 0x3u;
        if (dst_type == 2u && dst_dim == 1u && tokens[pos + 2] == 0u) {
          o0_mask = (dst_op >> 4) & 0xFu;
        }
      }
    } else {
      seen_non_dcl = true;
    }
    pos += inst_len;
  }

  if (o0_mask == 0 || ret_count == 0 || num_temps >= 4095u) return false;

  const uint32_t temp_idx = num_temps;
  const uint32_t rgb_mask = o0_mask & 0x7u;
  const bool has_alpha = (o0_mask & 0x8u) != 0;

  uint32_t max_rgb_bits = 0;
  std::memcpy(&max_rgb_bits, &max_rgb, sizeof(max_rgb_bits));

  // Build new token stream
  std::vector<uint32_t> new_tokens;
  new_tokens.reserve(token_count + 32 + ret_count * 26);
  new_tokens.push_back(tokens[0]);
  new_tokens.push_back(0);  // placeholder for new length

  // Copy declarations up to last_dcl_end, incrementing dcl_temps if present
  for (size_t pos = 2; pos < last_dcl_end;) {
    uint32_t tok = tokens[pos];
    uint32_t op = tok & 0x7FFu;
    uint32_t inst_len = (op == 0x6Bu) ? tokens[pos + 1] : ((tok >> 24) & 0x7Fu);
    if (pos == dcl_temps_pos) {
      new_tokens.push_back(tokens[pos]);
      new_tokens.push_back(num_temps + 1u);
    } else {
      new_tokens.insert(new_tokens.end(), tokens.begin() + pos, tokens.begin() + pos + inst_len);
    }
    pos += inst_len;
  }

  // If no dcl_temps existed, insert `dcl_temps 1`
  if (dcl_temps_pos == SIZE_MAX) {
    new_tokens.push_back((2u << 24) | 0x68u);
    new_tokens.push_back(1u);
  }

  // Emit `mov r[temp_idx].xyzw, l(0.0, 0.0, 0.0, 0.0)` so rN is always initialized
  new_tokens.push_back((8u << 24) | 0x36u);
  new_tokens.push_back(0x001000F2u);  // rN.xyzw
  new_tokens.push_back(temp_idx);
  new_tokens.push_back(0x00004002u);  // l(0,0,0,0)
  new_tokens.push_back(0u);
  new_tokens.push_back(0u);
  new_tokens.push_back(0u);
  new_tokens.push_back(0u);

  // Copy body instructions, redirecting any o0 dst operand to r[temp_idx], and emitting sanitize tail before every `ret`
  bool any_o0_redirected = false;
  for (size_t pos = last_dcl_end; pos < token_count;) {
    uint32_t tok = tokens[pos];
    uint32_t op = tok & 0x7FFu;
    uint32_t inst_len = (op == 0x6Bu) ? tokens[pos + 1] : ((tok >> 24) & 0x7Fu);

    if (op == 0x3Eu) {  // ret: emit sanitize tail right before ret
      if (rgb_mask != 0) {
        // max r[temp_idx].<rgb>, r[temp_idx].xyzx, l(0,0,0,0)
        new_tokens.push_back((10u << 24) | 0x34u);
        new_tokens.push_back(0x00100002u | (rgb_mask << 4));
        new_tokens.push_back(temp_idx);
        new_tokens.push_back(0x00100246u);  // rN.xyzx
        new_tokens.push_back(temp_idx);
        new_tokens.push_back(0x00004002u);
        new_tokens.push_back(0u);
        new_tokens.push_back(0u);
        new_tokens.push_back(0u);
        new_tokens.push_back(0u);

        // min o0.<rgb>, r[temp_idx].xyzx, l(max_rgb, max_rgb, max_rgb, 0)
        new_tokens.push_back((10u << 24) | 0x33u);
        new_tokens.push_back(0x00102002u | (rgb_mask << 4));  // o0.<rgb>
        new_tokens.push_back(0u);
        new_tokens.push_back(0x00100246u);  // rN.xyzx
        new_tokens.push_back(temp_idx);
        new_tokens.push_back(0x00004002u);
        new_tokens.push_back(max_rgb_bits);
        new_tokens.push_back(max_rgb_bits);
        new_tokens.push_back(max_rgb_bits);
        new_tokens.push_back(0u);
      }
      if (has_alpha) {
        // mov_sat o0.w, r[temp_idx].wwww
        new_tokens.push_back((5u << 24) | 0x2036u);
        new_tokens.push_back(0x00102082u);  // o0.w
        new_tokens.push_back(0u);
        new_tokens.push_back(0x00100FF6u);  // rN.wwww
        new_tokens.push_back(temp_idx);
      }
      new_tokens.insert(new_tokens.end(), tokens.begin() + pos, tokens.begin() + pos + inst_len);
      pos += inst_len;
      continue;
    }

    size_t dst_start = new_tokens.size();
    new_tokens.insert(new_tokens.end(), tokens.begin() + pos, tokens.begin() + pos + inst_len);

    if (internal::OpcodeHasSingleDst(op) || internal::OpcodeHasTwoDsts(op)) {
      // Skip opcode token + any extended opcode tokens
      size_t op_pos = dst_start + 1;
      uint32_t ext = (new_tokens[dst_start] >> 31) & 1u;
      while (ext) {
        if (op_pos >= new_tokens.size()) return false;
        ext = (new_tokens[op_pos++] >> 31) & 1u;
      }
      bool redir1 = false;
      if (!internal::TryRedirectO0Operand(new_tokens.data(), new_tokens.size(), op_pos, temp_idx, &redir1)) {
        return false;
      }
      if (redir1) {
        any_o0_redirected = true;
      }

      if (internal::OpcodeHasTwoDsts(op)) {
        size_t op2_pos = internal::SkipOperand(new_tokens.data(), new_tokens.size(), op_pos);
        if (op2_pos == 0) return false;
        bool redir2 = false;
        if (!internal::TryRedirectO0Operand(new_tokens.data(), new_tokens.size(), op2_pos, temp_idx, &redir2)) {
          return false;
        }
        if (redir2) {
          any_o0_redirected = true;
        }
      }
    }

    pos += inst_len;
  }

  if (!any_o0_redirected) return false;

  new_tokens[1] = static_cast<uint32_t>(new_tokens.size());
  const uint32_t new_shdr_size = static_cast<uint32_t>(new_tokens.size() * 4);
  const uint32_t delta = new_shdr_size - shdr_size;
  const uint32_t new_total_size = total_size + delta;

  // Rebuild DXBC container
  out_dxbc->resize(new_total_size);
  // Copy everything up to SHDR/SHEX payload
  std::memcpy(out_dxbc->data(), dxbc, shdr_off + 8);
  // Write new SHDR/SHEX size & payload
  internal::WriteU32(out_dxbc->data() + shdr_off + 4, new_shdr_size);
  std::memcpy(out_dxbc->data() + shdr_off + 8, new_tokens.data(), new_shdr_size);
  // Copy everything after old SHDR/SHEX chunk
  const uint32_t after_old = shdr_off + 8 + shdr_size;
  if (after_old < total_size) {
    std::memcpy(out_dxbc->data() + shdr_off + 8 + new_shdr_size, dxbc + after_old, total_size - after_old);
  }
  // Update TotalSize and shift ChunkOffsets for every chunk located after shdr_off
  internal::WriteU32(out_dxbc->data() + 24, new_total_size);
  for (uint32_t i = 0; i < chunk_count; ++i) {
    uint32_t off = internal::ReadU32(out_dxbc->data() + 32 + i * 4);
    if (off > shdr_off) {
      internal::WriteU32(out_dxbc->data() + 32 + i * 4, off + delta);
    }
  }

  // Recompute DXBC custom MD5 checksum
  internal::ComputeDxbcChecksum(out_dxbc->data(), new_total_size);
  return true;
}

}  // namespace ori_dxbc
