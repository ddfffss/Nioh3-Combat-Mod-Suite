#pragma once
// Native v3.0.2.0 CPU Hot-Loop Replacements:
//   1. OBB -> AABB SSE2 replacement for Nioh3.exe+0x487E0 (replaces 1,403B / 36-call scalar 6-face projection)
//   2. Draw-list run-length galloping search for Nioh3.exe+0x1004C1 -> 0x101E27 (replaces full O(log N) binary search)
//
// Attribution: Katana Engine AABB & draw-list gallop concepts inspired by AhmxdNYC/Nioh-3-Engine (MIT License);
// standalone Steam v3.0.2.0 implementations verified directly against unpacked .text and .rdata.

#include <immintrin.h>

#include <cstdint>
#include <cstring>

namespace perfopt {

// Exact 1:1 SSE2 equivalent of Nioh3.exe+0x487E0 (`void ObbToAabb(const OBB* obb, AABB* out)`):
//   obb+0x00: center (x, y, z, _)
//   obb+0x10: axis_x (x, y, z, _)
//   obb+0x20: axis_y (x, y, z, _)
//   obb+0x30: axis_z (x, y, z, _)
//   obb+0x40: half_extents (hx, hy, hz)
//   out+0x00..0x0B: max (x, y, z)  [proven from .rdata 0x3EF617C=+1.0f, 0x3EF6178=-1.0f]
//   out+0x10..0x1B: min (x, y, z)  [leaves out+0x0C and out+0x1C untouched, identical to original]
inline void obb_to_aabb_sse(const uint8_t* obb, uint8_t* out) noexcept {
    const __m128 abs_mask = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
    const __m128 c = _mm_loadu_ps(reinterpret_cast<const float*>(obb + 0x00u));
    const __m128 ax = _mm_and_ps(_mm_loadu_ps(reinterpret_cast<const float*>(obb + 0x10u)), abs_mask);
    const __m128 ay = _mm_and_ps(_mm_loadu_ps(reinterpret_cast<const float*>(obb + 0x20u)), abs_mask);
    const __m128 az = _mm_and_ps(_mm_loadu_ps(reinterpret_cast<const float*>(obb + 0x30u)), abs_mask);
    const __m128 hx = _mm_set1_ps(*reinterpret_cast<const float*>(obb + 0x40u));
    const __m128 hy = _mm_set1_ps(*reinterpret_cast<const float*>(obb + 0x44u));
    const __m128 hz = _mm_set1_ps(*reinterpret_cast<const float*>(obb + 0x48u));

    const __m128 e = _mm_add_ps(_mm_add_ps(_mm_mul_ps(ax, hx), _mm_mul_ps(ay, hy)), _mm_mul_ps(az, hz));
    const __m128 hi = _mm_add_ps(c, e);
    const __m128 lo = _mm_sub_ps(c, e);

    alignas(16) float vhi[4];
    alignas(16) float vlo[4];
    _mm_store_ps(vhi, hi);
    _mm_store_ps(vlo, lo);
    auto* f = reinterpret_cast<float*>(out);
    f[0] = vhi[0];
    f[1] = vhi[1];
    f[2] = vhi[2];
    f[4] = vlo[0];
    f[5] = vlo[1];
    f[6] = vlo[2];
}

// Exact galloping search equivalent of Nioh3.exe+0x1004C1..0x100502:
// Given `start = r15 + 1 < end = r13d`, returns `run_len = 1 + count of consecutive items in [start, end)`
// whose `(*arr[idx])->key (+0x18)` equals `key`.
inline uint32_t drawlist_gallop_run_len(const uint8_t* const* const* arr, uint32_t start,
                                        uint32_t end, uint64_t key) noexcept {
    auto key_at = [&](uint32_t idx) noexcept -> uint64_t {
        const uint8_t* p = *arr[idx];
        uint64_t k = 0;
        std::memcpy(&k, p + 0x18u, sizeof(k));
        return k;
    };

    if (start >= end || key_at(start) != key) {
        return 1u;
    }

    uint32_t lo = start;
    uint32_t step = 1u;
    uint32_t pos = start + 1u;
    while (pos < end && key_at(pos) == key) {
        lo = pos;
        step <<= 1u;
        pos = (step < end - start) ? (start + step) : end;
    }
    uint32_t b_lo = lo + 1u;
    uint32_t b_hi = (pos < end) ? pos : end;
    while (b_lo < b_hi) {
        const uint32_t mid = b_lo + ((b_hi - b_lo) >> 1u);
        if (key_at(mid) == key) {
            b_lo = mid + 1u;
        } else {
            b_hi = mid;
        }
    }
    return (b_lo - start) + 1u;
}

} // namespace perfopt
