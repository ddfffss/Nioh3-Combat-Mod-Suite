#pragma once
#include "burst_counter_controller.hpp"
#include "gs_skill_revival.hpp"
#include "soul_core_stat_scaler.hpp"
#include <cmath>

namespace yokai {

// One selection runs before the existing P1 morph tick. Service runs afterwards,
// at the usual V4 entry. No extra input hook and no second morph tick.
struct P2CombatDispatch {
    ProxyMorphController& morph;
    BurstCounterController& counter;
    GsSkillRevivalController& guardian;
    InputAimGateway& input;
    SoulCoreStatScaler& scaler;
    const MorphEngineApi& api;
    const BurstCounterApi& burst_api;
    const GsRevivalApi& gs_api;

    enum class Request { None, Slot, Burst, Spirit };

    [[nodiscard]] Request Pick() noexcept {
        const bool burst = input.ConsumeQueuedBurstCounter();
        const bool gs = input.ConsumeQueuedClassicGs();
        const bool slot = input.PeekQueuedYokaiSlot().has_value();
        if (burst || gs) {
            // The chosen controller owns a morph cancel only once it accepts.
            const auto prior = input.LastEarlyCancelKind();
            if (prior == MorphCancelKind::Burst || prior == MorphCancelKind::UltGs)
                input.ClearEarlyCancelRequested();
        }
        if (burst || counter.IsActive()) {
            input.ClearQueuedYokaiSlot();
            morph.CancelUnissuedSlotRetry();
            return burst ? Request::Burst : Request::None;
        }
        if (slot) {
            guardian.CancelPendingCast();
            return Request::Slot;
        }
        if (gs) {
            morph.CancelUnissuedSlotRetry();
            return Request::Spirit;
        }
        return Request::None;
    }

    void Service(Request request, void* player, WatchdogReason guard,
                 uint32_t frame_state, float delta60) noexcept {
        if (!player || guard != WatchdogReason::None || frame_state != 1u) {
            guardian.CancelPendingCast();
            counter.Reset();
            return;
        }
        if (!std::isfinite(delta60) || delta60 <= 0.0f) return;
        if (ProxyMorphController::IsPlayerBeingGrabbed(api, player)) {
            guardian.CancelPendingCast();
            counter.Reset();
            // The guardian can outlive the seal. Service only the cleanup / confirmed child.
            guardian.TickFrame(gs_api, api, morph, player, delta60, &input, &scaler);
            return;
        }
        guardian.SyncPreload(gs_api);
        bool began_burst = false;
        bool began_guardian = false;
        if (request == Request::Burst) {
            began_burst = counter.TryTriggerBurstCounter(burst_api, api, morph, input, player);
            if (began_burst) guardian.CancelPendingCast();
        } else if (request == Request::Spirit && !counter.IsActive()) {
            const auto status = guardian.TryCastActiveGsSkill(gs_api, api, morph, player, &scaler);
            began_guardian = status == GsCastStatus::Success || status == GsCastStatus::AssetLoading ||
                             status == GsCastStatus::SpawnPending;
        }
        // At acceptance the observed motion age is zero, even on a 30 Hz update.
        if (!began_burst) counter.TickFrame(burst_api, api, input, player, delta60);
        if (!began_guardian) guardian.TickFrame(gs_api, api, morph, player, delta60, &input, &scaler);
    }
};
} // namespace yokai
