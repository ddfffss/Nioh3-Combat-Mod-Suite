#pragma once
#include <cstdint>

namespace guard9 {
enum class Event : std::uint8_t { none, enter_D, x1_C };

// One immutable observation at 92F19E (v3.0.1.0, RDI = HitResult). No game memory access.
// Reject incomplete reads at the caller. Addresses are used only for equality.
struct Settlement {
    std::uintptr_t local_player{}, defender{}, attacker{};  // HR+1C8 and +198
    std::uint8_t defender_tag{};                           // *defender
    std::int32_t outcome{}, kind{}, reaction{};            // HR+1E0, +1E4, +1FC
    std::uint32_t attack_flags{};                          // first dword at *(HR+190)
    bool variant{};                                        // HR+287 != 0
    std::uint8_t guarding{};                               // defender FSM+EAE (v3.0.1.0, +4 from v2.02 +EAA)
    std::uint16_t action{};                                // active sec1+0C
    std::uint32_t owner{}, motion{};                       // sec1+DC and +20
};

constexpr Event classify(const Settlement& s) noexcept {
    if (!s.local_player || s.defender != s.local_player || (s.defender_tag & 15u) ||
        !s.attacker || s.attacker == s.local_player) return Event::none;
    if (s.outcome != 2 || s.kind != 1 || (s.reaction != 13 && s.reaction != 14) ||
        s.guarding != 1 || s.owner != 0xF182) return Event::none;

    // 92CC18..92CC48 (v3.0.1.0). Settle can force kind=1 even when these flags veto guard.
    const auto flags = s.attack_flags;
    if (flags & 2u) return Event::none;
    if (!(s.variant && (flags & 0x800u)) &&
        ((flags & 0x80u) || (s.variant && (flags & 0x1000u)))) return Event::none;

    if (s.action == 0x6F82 && s.motion == 99681) return Event::enter_D;
    if (s.action == 0x6F87 && s.motion == 99686) return Event::x1_C;
    return Event::none;
}

// Construct once for one settlement, not once per frame or action transition.
// The observer consumes the event once, even if the actor changes actions.
class Receipt {
    Event event_;
public:
    explicit constexpr Receipt(const Settlement& s) noexcept : event_(classify(s)) {}
    Receipt(const Receipt&) = delete;
    Receipt& operator=(const Receipt&) = delete;
    constexpr Event take() noexcept {
        const auto e = event_;
        event_ = Event::none;
        return e;
    }
};
} // namespace guard9
