#include "action_arbiter.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>

namespace yokai {

namespace {

constexpr std::size_t kMaxActorsPerTick = 8u;

struct ActorWinnerSlot {
    void*        actor       = nullptr;
    ActionCaller best_caller = ActionCaller::GuardianSpirit;
};

struct SpinLockGuard {
    std::atomic_flag& flag;
    explicit SpinLockGuard(std::atomic_flag& f) noexcept : flag(f) {
        while (flag.test_and_set(std::memory_order_acquire)) {
        }
    }
    ~SpinLockGuard() noexcept {
        flag.clear(std::memory_order_release);
    }
};

std::atomic_flag                         g_lock = ATOMIC_FLAG_INIT;
uint64_t                                 g_current_tick = 0u;
std::array<ActorWinnerSlot, kMaxActorsPerTick> g_winners{};
std::size_t                              g_winner_count = 0u;
std::atomic<uint64_t>                    g_total_rejected{0u};

bool TryClaimActorForTick(void* actor, ActionCaller caller) noexcept {
    if (!actor) {
        return false;
    }
    SpinLockGuard guard(g_lock);
    if (g_current_tick == 0u) {
        return true; // Unframed mode (e.g. legacy standalone unit tests)
    }
    for (std::size_t i = 0u; i < g_winner_count; ++i) {
        if (g_winners[i].actor == actor) {
            if (static_cast<uint8_t>(caller) > static_cast<uint8_t>(g_winners[i].best_caller)) {
                g_total_rejected.fetch_add(1u, std::memory_order_relaxed);
                return false;
            }
            g_winners[i].best_caller = caller;
            return true;
        }
    }
    if (g_winner_count < kMaxActorsPerTick) {
        g_winners[g_winner_count++] = ActorWinnerSlot{actor, caller};
    }
    return true;
}

void* SehResolveActorFsm(void* actor) noexcept {
    __try {
        if (!actor) {
            return nullptr;
        }
        const auto* ch = static_cast<const uint8_t*>(actor);
        const auto* logic = *reinterpret_cast<const uint8_t* const*>(ch + 0x3B0u);
        return logic ? *reinterpret_cast<void* const*>(logic + 0x08u) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehCallForceChangeAction(
    ActionFSM_ForceChangeActionFn fn,
    void*                         fsm,
    uint32_t                      action_code,
    uint32_t                      mode,
    float                         start_frame) noexcept {
    __try {
        if (!fn || !fsm) {
            return false;
        }
        fn(fsm, action_code, mode, start_frame);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehCallSetPosAndYaw(
    const MorphEngineApi& api,
    void*                 target_actor,
    const Vec4*           pos,
    bool                  keep_history,
    bool                  set_yaw,
    float                 yaw_deg) noexcept {
    __try {
        if (!target_actor) {
            return false;
        }
        bool did_any = false;
        if (pos && api.fn_char_set_pos_full) {
            alignas(16) Vec4 aligned = *pos;
            aligned.w = 1.0f;
            api.fn_char_set_pos_full(target_actor, &aligned, keep_history);
            did_any = true;
        }
        if (set_yaw && api.fn_char_set_yaw_deg && std::isfinite(yaw_deg)) {
            api.fn_char_set_yaw_deg(target_actor, yaw_deg);
            did_any = true;
        }
        return did_any;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

void ActionArbiter::BeginFrame(uint64_t tick_id) noexcept {
    SpinLockGuard guard(g_lock);
    g_current_tick = tick_id;
    g_winner_count = 0u;
}

void ActionArbiter::Reset() noexcept {
    SpinLockGuard guard(g_lock);
    g_current_tick = 0u;
    g_winner_count = 0u;
    g_total_rejected.store(0u, std::memory_order_relaxed);
}

bool ActionArbiter::HandoffMorphToGuardian(
    ProxyMorphController& morph, const MorphEngineApi& api, void* player) noexcept {
    // The final player-position write belongs to Morph. It normally wins
    // against GuardianSpirit. Verify ownership before ending the morph, and
    // allow a higher-priority guard or counter to pre-empt the transfer.
    if (!player || !morph.IsMorphActive() || morph.ActiveMorphPlayer() != player ||
        !TryClaimActorForTick(player, ActionCaller::Morph)) return false;
    // Do not hold the arbitration lock while restoring position or visibility.
    if (!morph.ExitMorphForImmediateCancel(api, MorphCancelKind::UltGs) ||
        morph.IsMorphActive() || morph.ActiveMorphPlayer()) return false;
    SpinLockGuard guard(g_lock);
    if (!g_current_tick) return true;
    for (std::size_t i = 0; i < g_winner_count; ++i) {
        auto& winner = g_winners[i];
        if (winner.actor != player) continue;
        if (winner.best_caller != ActionCaller::Morph) return false;
        winner.best_caller = ActionCaller::GuardianSpirit;
        return true;
    }
    return false;
}

bool ActionArbiter::ForceChangeAction(
    const MorphEngineApi& api,
    void*                 target_actor,
    uint32_t              action_code,
    uint32_t              mode,
    float                 start_frame,
    ActionCaller          caller) noexcept {
    if (!api.fn_fsm_force_change_action || !target_actor) {
        return false;
    }
    void* const fsm = SehResolveActorFsm(target_actor);
    if (!fsm) {
        return false;
    }
    return ForceChangeActionOnFsm(api, target_actor, fsm, action_code, mode, start_frame, caller);
}

bool ActionArbiter::ForceChangeActionOnFsm(
    const MorphEngineApi& api,
    void*                 target_actor,
    void*                 fsm,
    uint32_t              action_code,
    uint32_t              mode,
    float                 start_frame,
    ActionCaller          caller) noexcept {
    if (!api.fn_fsm_force_change_action || !target_actor || !fsm) {
        return false;
    }
    if (!TryClaimActorForTick(target_actor, caller)) {
        return false;
    }
    return SehCallForceChangeAction(api.fn_fsm_force_change_action, fsm, action_code, mode, start_frame);
}

bool ActionArbiter::SetCharPosAndYaw(
    const MorphEngineApi& api,
    void*                 target_actor,
    const Vec4*           pos,
    bool                  keep_history,
    bool                  set_yaw,
    float                 yaw_deg,
    ActionCaller          caller) noexcept {
    if (!target_actor) {
        return false;
    }
    if ((!pos || !api.fn_char_set_pos_full) && (!set_yaw || !api.fn_char_set_yaw_deg)) {
        return false;
    }
    if (!TryClaimActorForTick(target_actor, caller)) {
        return false;
    }
    return SehCallSetPosAndYaw(api, target_actor, pos, keep_history, set_yaw, yaw_deg);
}

uint64_t ActionArbiter::TotalRejected() noexcept {
    return g_total_rejected.load(std::memory_order_relaxed);
}

} // namespace yokai
