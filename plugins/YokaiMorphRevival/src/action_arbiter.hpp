#pragma once

#include <cstdint>

#include "proxy_morph_controller.hpp"

namespace yokai {

// Priority order per tick per actor (lower enum value wins).
enum class ActionCaller : uint8_t {
    GuardOrCancel  = 0, // Emergency / hard-reset / immediate cancel (highest)
    BurstCounter   = 1, // Burst Counter (preempts Morph & GS on same actor/tick)
    Morph          = 2, // Proxy-Morph coordinator
    GuardianSpirit = 3, // Guardian Spirit talisman / child
};

// Single arbitration gateway for state-mutating character action / transform calls
// (fn_fsm_force_change_action, fn_char_set_pos_full, fn_char_set_yaw_deg).
class ActionArbiter {
public:
    // Called once at the start of each main-thread game tick (tick_id >= 1).
    // tick_id == 0 means unframed/standalone mode (no per-tick winner filtering).
    static void BeginFrame(uint64_t tick_id) noexcept;
    static void Reset() noexcept;

    static bool ForceChangeAction(
        const MorphEngineApi& api,
        void*                 target_actor,
        uint32_t              action_code,
        uint32_t              mode,
        float                 start_frame,
        ActionCaller          caller) noexcept;

    static bool ForceChangeActionOnFsm(
        const MorphEngineApi& api,
        void*                 target_actor,
        void*                 fsm,
        uint32_t              action_code,
        uint32_t              mode,
        float                 start_frame,
        ActionCaller          caller) noexcept;

    static bool SetCharPosAndYaw(
        const MorphEngineApi& api,
        void*                 target_actor,
        const Vec4*           pos,
        bool                  keep_history,
        bool                  set_yaw,
        float                 yaw_deg,
        ActionCaller          caller) noexcept;

    // Transfer only this player's completed morph return. This is not a
    // priority change for unrelated actions or a release of other actors.
    [[nodiscard]] static bool HandoffMorphToGuardian(
        ProxyMorphController& morph, const MorphEngineApi& api, void* player) noexcept;

    [[nodiscard]] static uint64_t TotalRejected() noexcept;
};

} // namespace yokai
