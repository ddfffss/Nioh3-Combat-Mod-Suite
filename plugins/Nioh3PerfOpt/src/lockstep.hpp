#pragma once
// Native Steam v3.0.2.0 Adaptive Real-Time Pacing (P1 @ 0x63BE8A + P2 @ 0x5AA4B3)
// Eliminates slow-motion below FPS cap and smooths 120Hz/60Hz tick-step time conservation.
// Automatically suspends in online/co-op sessions via verified ONLINE global (0x4A3CB80 + 0x34).
// Algorithm inspiration: yogesh1239/nioh3fps (MIT License).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace perfopt {

struct PacingConfig {
    double min_dt_sec = 1.0 / 240.0;  // 4.17 ms floor
    double max_dt_sec = 1.0 / 20.0;   // 50.0 ms ceiling (protects against alt-tab/load spikes)
    double reset_gap_sec = 0.15;      // >150 ms gap resets history cleanly
    float min_factor = 0.25f;
    float max_factor = 2.50f;
};

struct PacingState {
    int64_t last_qpc = 0;
    double debt_sec = 0.0;
    float last_factor = 1.0f;
    uint64_t active_ticks = 0;
    uint64_t passthrough_ticks = 0;

    void reset() noexcept {
        last_qpc = 0;
        debt_sec = 0.0;
        last_factor = 1.0f;
    }

    // Returns multiplier r applied to the engine's nominal step (1 / fps_cap).
    // Conserves real wall-clock time via debt tracking whenever clamped.
    float update(int64_t now_qpc, int64_t qpc_freq, int32_t fps_cap,
                 bool enabled, const PacingConfig& cfg = {}) noexcept {
        if (!enabled || qpc_freq <= 0 || fps_cap < 24 || fps_cap > 360) {
            reset();
            ++passthrough_ticks;
            return 1.0f;
        }
        if (last_qpc == 0 || now_qpc <= last_qpc) {
            last_qpc = now_qpc;
            debt_sec = 0.0;
            last_factor = 1.0f;
            ++passthrough_ticks;
            return 1.0f;
        }

        const double dt = static_cast<double>(now_qpc - last_qpc) / static_cast<double>(qpc_freq);
        last_qpc = now_qpc;

        if (dt >= cfg.reset_gap_sec) {
            debt_sec = 0.0;
            last_factor = 1.0f;
            ++passthrough_ticks;
            return 1.0f;
        }

        const double nominal = 1.0 / static_cast<double>(fps_cap);
        const double wanted = dt + debt_sec;
        const double clamped = std::clamp(wanted, cfg.min_dt_sec, cfg.max_dt_sec);
        // Carry bounded residual debt so 1.0s real time == 1.0s simulation time
        debt_sec = std::clamp(wanted - clamped, -0.02, 0.02);

        const float raw_r = static_cast<float>(clamped / nominal);
        const float r = std::clamp(raw_r, cfg.min_factor, cfg.max_factor);
        last_factor = r;
        ++active_ticks;
        return r;
    }
};

// Safe read of Nioh 3 v3.0.2.0 online session flag (ONLINE global @ base + 0x4A3CB80, offset +0x34).
// Returns true if in an online/co-op session (state == 1 or 2) so pacing cleanly suspends.
inline bool is_online_session_v302(uintptr_t module_base) noexcept {
    constexpr uintptr_t kOnlineGlobalRva = 0x4A3CB80u;
    constexpr size_t kOnlineFlagOff = 0x34u;
    if (!module_base) return false;
    uintptr_t mgr = 0;
    std::memcpy(&mgr, reinterpret_cast<const void*>(module_base + kOnlineGlobalRva), sizeof(mgr));
    if (mgr < 0x10000u) return false;
    int32_t state = 0;
    std::memcpy(&state, reinterpret_cast<const void*>(mgr + kOnlineFlagOff), sizeof(state));
    return state == 1 || state == 2;
}

} // namespace perfopt
