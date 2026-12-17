#pragma once
#include <cstdint>
#include "author_canvas.h"

namespace c1style {
// Only values cross between C1 and the scoring owner. No game object, raw key,
// loader handle, pointer to a controller or pending input leaves CombatDispatch.
enum class Use : std::uint8_t { None, Morph, Summon, Ambiguous };
struct Dispatch {
    bool playable = false;
    bool grabbed_veto = false;
    bool occupied = true;
    float delta60 = 0.f;
    Use use = Use::None;
    bool native_only = false; // priority vetoed C1, no C1 work owns the frame
    bool guardian_only = false; // independent child, no C1 control of the player
};

inline Use ConfirmedUse(std::uint64_t m0, std::uint64_t s0,
                        std::uint64_t m1, std::uint64_t s1) noexcept {
    if (m1 == m0 && s1 == s0) return Use::None;
    if (s0 == s1 && m1 > m0 && m1 - m0 == 1) return Use::Morph;
    if (m0 == m1 && s1 > s0 && s1 - s0 == 1) return Use::Summon;
    return Use::Ambiguous;
}

// No storage for input, actor identities, native resources or action requests.
enum class DefenseLabel : std::uint8_t { None, Hurt, IFrame, LastSecond, Perfect, Deflect, SkillCounter };
struct Feedback {
    unsigned hits = 0; // verified in this publication, not points or a combo
    DefenseLabel defense = DefenseLabel::None;
    bool Any() const noexcept { return hits || defense != DefenseLabel::None; }
};
struct View {
    int rank = -1;
    int bar = 0;    // thousandths of the current rank, never a transformation gauge
    int soul_bonus = 0;
    Feedback feedback{};
    std::uint64_t waiver_ms = 0; // effective time left, not a balance
    int martial_bonus = 0;
    C1StyleFx fx{};
};
} // namespace c1style
