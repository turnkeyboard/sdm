// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Byte order helpers for target memory images (1..8 byte integers).

#ifndef SDM_UTIL_BYTEORDER_H
#define SDM_UTIL_BYTEORDER_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace util {

enum class Endian : std::uint8_t { Little, Big };


// Load an unsigned integer of bytes.size() (1..8) bytes in the given byte order
inline std::uint64_t loadUInt(std::span<const std::uint8_t> bytes, Endian endian) noexcept
{
  std::uint64_t v = 0U;
  const std::size_t n = std::min<std::size_t>(bytes.size(), 8U);
  for (std::size_t i = 0U; i < n; ++i) {
    const std::size_t idx = (endian == Endian::Big) ? i : (n - 1U - i);
    v = (v << 8U) | bytes[idx];
  }
  return v;
}


// Store the lower out.size() (1..8) bytes of value in the given byte order
inline void storeUInt(std::uint64_t value, std::span<std::uint8_t> out, Endian endian) noexcept
{
  const std::size_t n = std::min<std::size_t>(out.size(), 8U);
  for (std::size_t i = 0U; i < n; ++i) {
    const std::uint8_t b = static_cast<std::uint8_t>(value >> (i * 8U));
    if (endian == Endian::Little) {
      out[i] = b;
    }
    else {
      out[n - 1U - i] = b;
    }
  }
}


// Sign extend the lower bits of value
inline std::int64_t signExtend(std::uint64_t value, unsigned bits) noexcept
{
  if (bits == 0U || bits >= 64U) {
    return static_cast<std::int64_t>(value);
  }
  const std::uint64_t m = 1ULL << (bits - 1U);
  value &= (1ULL << bits) - 1U;
  return static_cast<std::int64_t>((value ^ m) - m);
}


// Mask with the lower bits set
inline std::uint64_t lowMask(unsigned bits) noexcept
{
  return bits >= 64U ? ~0ULL : ((1ULL << bits) - 1U);
}

} // namespace util

#endif // SDM_UTIL_BYTEORDER_H
