#pragma once
#include "view.hpp"
#include "score_events.h"

namespace c1style {
// Only final score values can enter the render snapshot. This function has no
// access to actions, input, HP, a native form or any game-owned gauge.
[[nodiscard]] inline View ScoreView(const Sm99Batch& update, int current_bonus) noexcept {
    if (update.status != SM99_FRESH || update.rank < 0 || update.rank >= SM_RANKS ||
        update.bar < 0 || update.bar > 1000) return {};
    return View{update.rank, update.bar, current_bonus > 0 ? current_bonus : 0};
}
// A zero-point nonblocked contact is still a hit. It must not be presented
// as a number of earned points. Incoming raw contacts are not confirmations.
inline Feedback ScoredFeedback(const Sm99Batch& update, unsigned matched, unsigned incoming) noexcept {
    if (update.status != SM99_FRESH || update.rank < 0 || update.rank >= SM_RANKS ||
        matched > 64 || incoming > matched) return {};
    Feedback f{};
    const auto& events = update.events;
    if (events[SM99_NONBLOCKED] == matched-incoming) f.hits = matched-incoming;
    if (incoming && events[SM99_HURT_WINDOW]) f.defense = DefenseLabel::Hurt;
    else if (!incoming && !events[SM99_HURT_WINDOW]) {
        if (events[SM99_PERFECT_EVADE]) f.defense = DefenseLabel::Perfect;
        else if (events[SM99_LAST_SECOND]) f.defense = DefenseLabel::LastSecond;
        else if (events[SM99_DODGE]) f.defense = DefenseLabel::IFrame;
        else if (events[SM99_DEFLECT]) f.defense = DefenseLabel::Deflect;
        else if (events[SM99_AVOID_COUNTER]) f.defense = DefenseLabel::SkillCounter;
    }
    return f;
}
} // namespace c1style
