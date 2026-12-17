#pragma once
#include <cstdint>

namespace c1style {
// One publication per completed game tick. Never derive this from HUD state.
struct RankSnapshot {
    std::uint64_t frame = 0;
    std::uintptr_t player = 0;
    bool trusted = false;
    int rank = -1;
    [[nodiscard]] constexpr int For(std::uint64_t tick, std::uintptr_t owner) const noexcept {
        return trusted && tick && owner && frame == tick && player == owner &&
               rank >= 0 && rank <= 6 ? rank : -1;
    }
};
} // namespace c1style
