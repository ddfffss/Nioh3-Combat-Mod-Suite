#pragma once
#include <cstdint>
#include <cstring>

namespace native_guard {
using Ptr = std::uintptr_t;
using Dispatch = void (__fastcall *)(void* track, const void* timing,
                                    const void* stamp, std::int32_t layer);

// 02[764] 2601 slot 6 and 2063 slot 10 have identical kind-10 parameters.
// Single-stamp table, static lifetime. No sample data or game-owned pointers.
alignas(16) inline constexpr std::uint32_t timing[] = {
    1, 1, 40, 52, 52, 132, 132, 132, 132, 132,
    0, 10, 0,
    0, 0, 0, 0, 0, 1, 2, 0xF1DA88F4u, 0, 0,
    0, 0xFFFFFFFFu, 100, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 1, 0, 0xFFFFFFFFu, 0
};
static_assert(sizeof(timing) == 132 && timing[4] + 80 == sizeof(timing));

enum class Result { called, original, unavailable };
inline const char* label(Result s) noexcept {
    return s==Result::called ? "called" : s==Result::original ? "original_route" : "unavailable";
}

template<typename T> inline T read(Ptr p, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(p + offset), sizeof(T));
    return value;
}

// One pending native response per defender. A higher-priority response may
// prevent 13 reaching the FSM. Never infer that a sound was actually heard.
inline bool queued_original(Ptr actor) noexcept {
    const auto logic = read<Ptr>(actor, 0x3B0);
    const auto fsm = logic ? read<Ptr>(logic, 8) : 0;
    if (!fsm) return false;
    if (read<std::int32_t>(fsm, 0x7AC) == 13) return true;
    const auto active = read<Ptr>(fsm, 0xE8);
    const auto state = active ? read<Ptr>(active, 0x20) : 0;
    if (!state) return false;
    const auto code = read<std::uint16_t>(state, 0x0C);
    return code == 0x03F7 || code == 0x61C5 || code == 0x6203 || code == 0x6241;
}

inline Result submit(Ptr actor, int reaction, bool& reserved13, Dispatch dispatch) noexcept {
    __try {
        if (reaction == 13 && !reserved13 && queued_original(actor)) {
            reserved13 = true;
            return Result::original;
        }
        // Same actor, current timing controller, layer 0. No cached clock or audio handles.
        const auto controller = read<Ptr>(actor, 0x70);
        if (!controller || !read<std::uint8_t>(controller, 0x130)) return Result::unavailable;
        const auto track = read<Ptr>(controller, 0xA8);
        if (!track || read<Ptr>(track, 8) != actor || !read<Ptr>(track, 0x78))
            return Result::unavailable;
        dispatch(reinterpret_cast<void*>(track), timing, timing+10, -1);
        return Result::called;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Result::unavailable;
    }
}
} // namespace native_guard
