// Equivalent C++20 -O3 reference for SIMD byte operation benchmarks.
// Matches Erydan std::text semantics identically (no UB on empty slices,
// exact bounds, zero out-of-bounds reads).
#include <algorithm>
#include <cstdint>
#include <cstring>

extern "C" {

uint64_t cpp_find_byte(const uint8_t *p, uint64_t n, uint8_t target,
                       uint64_t from) {
  if (from >= n)
    return n;
  const void *hit = std::memchr(p + from, target, static_cast<size_t>(n - from));
  return hit ? from + static_cast<uint64_t>(static_cast<const uint8_t *>(hit) -
                                            (p + from))
             : n;
}

uint64_t cpp_count_byte(const uint8_t *p, uint64_t n, uint8_t target,
                        uint64_t from) {
  if (from >= n)
    return 0;
  return static_cast<uint64_t>(
      std::count(p + from, p + n, target));
}

uint64_t cpp_eq_bytes(const uint8_t *a, uint64_t an, const uint8_t *b,
                      uint64_t bn) {
  if (an != bn)
    return 0;
  return (!an || std::memcmp(a, b, static_cast<size_t>(an)) == 0) ? 1 : 0;
}

uint64_t cpp_prefix_bytes(const uint8_t *a, uint64_t an, const uint8_t *b,
                          uint64_t bn) {
  if (bn > an)
    return 0;
  return (!bn || std::memcmp(a, b, static_cast<size_t>(bn)) == 0) ? 1 : 0;
}

uint64_t cpp_put_bytes(uint8_t *to, uint64_t have, uint64_t at,
                       const uint8_t *from, uint64_t n) {
  if (at > have || n > have - at)
    return 0;
  if (n)
    std::memcpy(to + at, from, static_cast<size_t>(n));
  return 1;
}

} // extern "C"
