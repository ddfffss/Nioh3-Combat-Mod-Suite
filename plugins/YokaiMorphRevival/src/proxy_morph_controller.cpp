#include "proxy_morph_controller.hpp"
#include "action_arbiter.hpp"
#include "loadout_store.hpp"
#include "owned_soul_core_inventory.hpp"
#include "soul_core_stat_scaler.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace yokai {

void MorphEngineApi::BindFromResolved(const ResolvedAddresses& r) noexcept {
    summon.BindFromResolved(r);

    fn_is_in_ranged_aim        = reinterpret_cast<IsPlayerInRangedAimFn>(r.Addr(AobId::IsPlayerInRangedAim));
    fn_fsm_force_change_action = reinterpret_cast<ActionFSM_ForceChangeActionFn>(r.Addr(AobId::ActionFSM_ForceChangeAction));
    fn_kimgr_can_ki_pulse      = reinterpret_cast<KiMgr_CanKiPulseFn>(r.Addr(AobId::KiMgr_CanKiPulse));
    fn_kimgr_is_perfect_pulse  = reinterpret_cast<KiMgr_IsPerfectKiPulseFn>(r.Addr(AobId::KiMgr_IsPerfectKiPulse));
    fn_kimgr_apply_ki_pulse    = reinterpret_cast<KiMgr_ApplyKiPulseRecoveryFn>(r.Addr(AobId::KiMgr_ApplyKiPulseRecovery));
    fn_kimgr_set_current_ki    = reinterpret_cast<KiMgr_SetCurrentKiFn>(r.Addr(AobId::KiMgr_SetCurrentKi));
    fn_fsm_ki_pulse_vfxsfx     = reinterpret_cast<ActionFSM_KiPulseVFXSFXFn>(r.Addr(AobId::ActionFSM_KiPulseVFXSFX));
    fn_fsm_post_ki_pulse       = reinterpret_cast<ActionFSM_PostKiPulseFn>(r.Addr(AobId::ActionFSM_PostKiPulse));
    fn_fsm_set_flag_bit        = reinterpret_cast<ActionFSM_SetFlagBitFn>(r.Addr(AobId::ActionFSM_SetFlagBit));

    fn_equip_get_slots_base    = reinterpret_cast<EquipMgr_GetSlotsBaseFn>(r.Addr(AobId::EquipMgr_GetSlotsBase));
    fn_equip_set_all_disp      = reinterpret_cast<EquipMgr_SetAllDispFn>(r.Addr(AobId::EquipMgr_SetAllDisp));
    fn_char_set_pos_full       = reinterpret_cast<Char_SetPos_FullFn>(r.Addr(AobId::Char_SetPos_Full));
    fn_char_get_yaw_rad        = reinterpret_cast<Char_GetYawRadFn>(r.Addr(AobId::Char_GetYawRad));
    fn_char_set_yaw_deg        = reinterpret_cast<Char_SetYawDegFn>(r.Addr(AobId::Char_SetYawDeg));
    fn_movecomp_add_yaw_delta  = reinterpret_cast<MoveComp_AddYawDeltaFn>(r.Addr(AobId::MoveComp_AddYawDelta));
    fn_stage_raycast           = reinterpret_cast<Stage_RaycastFn>(r.Addr(AobId::Stage_Raycast));
    fn_stage_dead_area_check   = reinterpret_cast<Stage_DeadAreaCheckFn>(r.Addr(AobId::Stage_DeadAreaCheck));
    fn_char_get_last_land_pos  = reinterpret_cast<Char_GetLastLandPosFn>(r.Addr(AobId::Char_GetLastLandPos));

    fn_char_is_die_or_dying    = reinterpret_cast<Char_IsDieOrDyingFn>(r.Addr(AobId::Char_IsDieOrDying_Internal));
    fn_load_is_load_end        = reinterpret_cast<Load_IsLoadEndFn>(r.Addr(AobId::Load_IsLoadEnd_Internal));
    fn_ui_is_open_main_menu    = reinterpret_cast<UI_IsOpenMainMenuFn>(r.Addr(AobId::UI_IsOpenMainMenu_Internal));
    fn_yashiro_is_open_menu    = reinterpret_cast<Yashiro_IsOpenMenuFn>(r.Addr(AobId::Yashiro_IsOpenMenu_Internal));
    fn_rtm_is_playing          = reinterpret_cast<RTM_IsPlayingFn>(r.Addr(AobId::RTM_IsPlaying_Internal));
    fn_rtm_is_rtm_mode         = reinterpret_cast<RTM_IsRtmModeFn>(r.Addr(AobId::RTM_IsRtmMode_Internal));
    fn_movie_is_end_of_play    = reinterpret_cast<Movie_IsEndOfPlayFn>(r.Addr(AobId::Movie_IsEndOfPlay_Internal));
    fn_save_is_busy            = reinterpret_cast<Save_IsBusyFn>(r.Addr(AobId::Save_IsBusy_Internal));

    fn_get_lock_on_target        = reinterpret_cast<GetPlayerLockOnTargetFn>(r.Addr(AobId::GetPlayerLockOnTarget));
    fn_model_start_dissolve_fade = reinterpret_cast<Model_StartDissolveFadeFn>(r.Addr(AobId::Model_StartDissolveFade));
    fn_camera_quake              = reinterpret_cast<Camera_QuakeFn>(r.Addr(AobId::Camera_Quake));
    fn_sound_play_se2d           = reinterpret_cast<Sound_PlaySE2DFn>(r.Addr(AobId::Sound_PlaySE2D));

    fn_attack_coll_delete_all    = reinterpret_cast<AttackCollMgr_DeleteAllFn>(r.Addr(AobId::AttackCollMgr_DeleteAll_5B4DA4));
    fn_effect_comp_erase_by_id   = reinterpret_cast<EffectComp_EraseByIdFn>(r.Addr(AobId::EffectComp_EraseById_2CA15C));
    fn_effect_spawn_param_init   = reinterpret_cast<EffectSpawnParam_InitFn>(r.Addr(AobId::EffectSpawnParam_Init_48E97C));
    fn_effect_mgr_spawn_on_char  = reinterpret_cast<EffectMgr_SpawnOnCharFn>(r.Addr(AobId::EffectMgr_SpawnOnChar_2C6CE0));
    fn_effect_mgr_spawn_internal = reinterpret_cast<EffectMgr_SpawnInternalFn>(r.addr_effect_mgr_spawn_internal);
    fn_effect_mgr_stop           = reinterpret_cast<EffectMgr_StopFn>(r.addr_effect_mgr_stop);
    fn_effect_mgr_fade_stop      = reinterpret_cast<EffectMgr_FadeStopFn>(r.Addr(AobId::EffectMgr_FadeStop_6A0A84));
    fn_hit_result_resolve_owner  = reinterpret_cast<HitResult_ResolveOwnerFn>(r.Addr(AobId::HitResult_ResolveOwner_325F4C));
    fn_item_get_level            = reinterpret_cast<MorphItemGetLevelFn>(r.Addr(AobId::Item_GetLevel_2FA524));

    fn_motion_get_frame            = reinterpret_cast<Motion_GetFrameFn>(r.Addr(AobId::Motion_GetFrame_481414));
    fn_summon_mgr_cancel_if_unused = reinterpret_cast<SummonMgr_CancelIfUnusedFn>(r.Addr(AobId::SummonMgr_CancelIfUnused_9AC2EC));
    fn_item_use_clear_pending      = reinterpret_cast<ItemUse_ClearPendingFn>(r.Addr(AobId::ItemUse_ClearPending_74CBB8));

    p_g_physics_world               = reinterpret_cast<void**>(r.addr_g_physics_world);
    p_g_stage_mgr                   = reinterpret_cast<void**>(r.addr_g_stage_mgr);
    p_g_save_controller             = reinterpret_cast<void**>(r.addr_g_save_controller);
    p_g_effect_manager              = reinterpret_cast<void**>(r.addr_g_effect_manager);
    addr_hit_accept_reject_epilogue = r.addr_hit_accept_reject_epilogue;
}

const char* WatchdogReasonToString(WatchdogReason reason) noexcept {
    switch (reason) {
        case WatchdogReason::None:                 return "None";
        case WatchdogReason::PlayerNullOrChanged:  return "PlayerNullOrChanged";
        case WatchdogReason::PlayerDeadOrDying:    return "PlayerDeadOrDying";
        case WatchdogReason::LoadingOrStageUnload: return "LoadingOrStageUnload";
        case WatchdogReason::MainMenuOpen:         return "MainMenuOpen";
        case WatchdogReason::ShrineMenuOpen:       return "ShrineMenuOpen";
        case WatchdogReason::CutsceneOrMovie:      return "CutsceneOrMovie";
        case WatchdogReason::SaveBusy:             return "SaveBusy";
    }
    return "Unknown";
}

const char* MorphExitReasonToString(MorphExitReason reason) noexcept {
    switch (reason) {
        case MorphExitReason::None:                  return "None";
        case MorphExitReason::NaturalEnd:            return "NaturalEnd";
        case MorphExitReason::EarlyCancel:           return "EarlyCancel";
        case MorphExitReason::ChainYokai:            return "ChainYokai";
        case MorphExitReason::Timeout:               return "Timeout";
        case MorphExitReason::PendingSpawnTimeout:   return "PendingSpawnTimeout";
        case MorphExitReason::ChildMissing:          return "ChildMissing";
        case MorphExitReason::WatchdogPlayerInvalid: return "WatchdogPlayerInvalid";
        case MorphExitReason::WatchdogPlayerDead:    return "WatchdogPlayerDead";
        case MorphExitReason::WatchdogLoading:       return "WatchdogLoading";
        case MorphExitReason::WatchdogMainMenu:      return "WatchdogMainMenu";
        case MorphExitReason::WatchdogShrineMenu:    return "WatchdogShrineMenu";
        case MorphExitReason::WatchdogCutscene:      return "WatchdogCutscene";
        case MorphExitReason::WatchdogSaveBusy:      return "WatchdogSaveBusy";
        case MorphExitReason::PluginShutdown:        return "PluginShutdown";
        case MorphExitReason::FastAutoUnmorph:       return "FastAutoUnmorph";
    }
    return "Unknown";
}

namespace {

constexpr float kPi       = 3.14159265358979323846f;
constexpr float kTwoPi    = 6.28318530717958647692f;
constexpr float kRadToDeg = 57.29577951308232f;
constexpr float kDegToRad = 0.017453292519943295f;
constexpr uint32_t kChildSummonSlotBase = kYokaiChildSlotBase; // 0x10..0x13 (isolated from vanilla 使役符 0x18..0x1B!)
constexpr int kEquipMgrSlotCount = 49;

MorphExitReason WatchdogToExitReason(WatchdogReason w) noexcept {
    switch (w) {
        case WatchdogReason::PlayerNullOrChanged:  return MorphExitReason::WatchdogPlayerInvalid;
        case WatchdogReason::PlayerDeadOrDying:    return MorphExitReason::WatchdogPlayerDead;
        case WatchdogReason::LoadingOrStageUnload: return MorphExitReason::WatchdogLoading;
        case WatchdogReason::MainMenuOpen:         return MorphExitReason::WatchdogMainMenu;
        case WatchdogReason::ShrineMenuOpen:       return MorphExitReason::WatchdogShrineMenu;
        case WatchdogReason::CutsceneOrMovie:      return MorphExitReason::WatchdogCutscene;
        case WatchdogReason::SaveBusy:             return MorphExitReason::WatchdogSaveBusy;
        default:                                   return MorphExitReason::None;
    }
}

// ---------------------------------------------------------------------------
// Isolated Pure-C SEH Helpers (zero C++ destructors inside __try blocks)
// ---------------------------------------------------------------------------

void* SehGetLocalPlayer(const MorphEngineApi* api) noexcept {
    __try {
        if (!api || !api->summon.fn_get_local_player) {
            return nullptr;
        }
        return api->summon.fn_get_local_player(0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehReadFrameState(uintptr_t rsi, uint32_t* out_state) noexcept {
    __try {
        if (rsi == 0u || !out_state) {
            return false;
        }
        *out_state = *reinterpret_cast<const uint32_t*>(rsi);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadVec4(const void* base, std::size_t offset, Vec4* out) noexcept {
    __try {
        if (!base || !out) {
            return false;
        }
        std::memcpy(out, static_cast<const uint8_t*>(base) + offset, sizeof(Vec4));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehIsPlayerBeingGrabbed(void* player_actor) noexcept {
    __try {
        if (!player_actor) {
            return false;
        }
        const auto* base = static_cast<const uint8_t*>(player_actor);
        const uint32_t prio_8f0 = *reinterpret_cast<const uint32_t*>(base + 0x904u);
        const uint32_t prio_8ec = *reinterpret_cast<const uint32_t*>(base + 0x900u);
        uint64_t flags_a8 = 0ULL;
        const auto* action_comp = *reinterpret_cast<const uint8_t* const*>(base + 0x3B0u);
        if (action_comp) {
            const auto* fsm = *reinterpret_cast<const uint8_t* const*>(action_comp + 0x08u);
            if (fsm) {
                flags_a8 = *reinterpret_cast<const uint64_t*>(fsm + 0xA8u);
            }
        }
        return ProxyMorphController::EvaluatePlayerGrabbedState(flags_a8, prio_8f0, prio_8ec);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehIsVanillaItemOrSealCastActive(void* player_actor) noexcept {
    __try {
        if (!player_actor) {
            return false;
        }
        const auto* actor  = static_cast<const uint8_t*>(player_actor);
        const auto* bundle = *reinterpret_cast<const uint8_t* const*>(actor + 0x3B0u);
        const auto* fsm    = bundle ? *reinterpret_cast<const uint8_t* const*>(bundle + 0x08u) : nullptr;
        const auto* aobj   = fsm ? *reinterpret_cast<const uint8_t* const*>(fsm + 0xE8u) : nullptr;
        const auto* sec1   = aobj ? *reinterpret_cast<const uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (!sec1) {
            return false;
        }
        const uint16_t cur_act       = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
        const uint64_t sec1_flags_18 = *reinterpret_cast<const uint64_t*>(sec1 + 0x18u);
        return ProxyMorphController::EvaluateVanillaItemOrSealCastActive(cur_act, sec1_flags_18);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Isolated write helper (M19): clears the 4 orphaned pending bytes at SummonMgr+0x120..+0x123.
void ClearSummonMgrPending120Bytes(uint8_t* mgr) noexcept {
    for (uint32_t i = 0u; i < 4u; ++i) {
        *reinterpret_cast<uint8_t*>(mgr + 0x120 + i) = 0u;
    }
}

struct SummonMgrSnapshot {
    bool     valid            = false;
    bool     cast_active      = false;
    uint16_t pending_item_9b0 = 0u;
    uint32_t state            = 0u;
    uint8_t  pending_120[4]{};
    uint8_t  used_124[4]{};
};

bool SehReadSummonMgrSnapshot(void* player_actor, SummonMgrSnapshot* out) noexcept {
    __try {
        if (!player_actor || !out) {
            return false;
        }
        *out = SummonMgrSnapshot{};
        const auto* actor  = static_cast<const uint8_t*>(player_actor);
        const auto* bundle = *reinterpret_cast<const uint8_t* const*>(actor + 0x3B0u);
        const auto* fsm    = bundle ? *reinterpret_cast<const uint8_t* const*>(bundle + 0x08u) : nullptr;
        if (!fsm) {
            return false;
        }
        out->pending_item_9b0 = *reinterpret_cast<const uint16_t*>(fsm + 0x9B0u);
        const auto* aobj = *reinterpret_cast<const uint8_t* const*>(fsm + 0xE8u);
        const auto* sec1 = aobj ? *reinterpret_cast<const uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (sec1) {
            const uint16_t cur_act       = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
            const uint64_t sec1_flags_18 = *reinterpret_cast<const uint64_t*>(sec1 + 0x18u);
            out->cast_active = ProxyMorphController::EvaluateVanillaItemOrSealCastActive(cur_act, sec1_flags_18);
        }
        const uint8_t* const mgr = actor + 0xA9B0u;
        out->state = *reinterpret_cast<const uint32_t*>(mgr + 0x00u);
        for (uint32_t i = 0u; i < 4u; ++i) {
            out->pending_120[i] = *reinterpret_cast<const uint8_t*>(mgr + 0x120u + i);
            out->used_124[i]    = *reinterpret_cast<const uint8_t*>(mgr + 0x124u + i);
        }
        out->valid = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehRecoverOrphanSummonMgrDeadlock(
    const MorphEngineApi*                         api,
    void*                                         player_actor,
    ProxyMorphController::OrphanSummonMgrDeadlock deadlock) noexcept {
    __try {
        if (!player_actor || deadlock == ProxyMorphController::OrphanSummonMgrDeadlock::None) {
            return false;
        }
        uint8_t* const mgr = static_cast<uint8_t*>(player_actor) + 0xA9B0u;
        ClearSummonMgrPending120Bytes(mgr);
        if (deadlock == ProxyMorphController::OrphanSummonMgrDeadlock::PendingState12 &&
            api != nullptr && api->fn_summon_mgr_cancel_if_unused != nullptr) {
            api->fn_summon_mgr_cancel_if_unused(mgr);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// v4.1 Bug 2B / Bug 4: Clears pending vanilla item (fsm+0x9B0) & stuck SummonMgr (player+0xA9A0)
// before ActionFSM_ForceChangeAction interrupts a vanilla 使役符 cast.
void SehClearPendingVanillaItemAndSummon(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !player_actor ||
            (!api->fn_item_use_clear_pending && !api->fn_summon_mgr_cancel_if_unused)) {
            return;
        }
        auto* actor = static_cast<uint8_t*>(player_actor);
        if (api->fn_item_use_clear_pending) {
            auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0u);
            auto* fsm    = bundle ? *reinterpret_cast<uint8_t* const*>(bundle + 0x08u) : nullptr;
            if (fsm && *reinterpret_cast<const uint16_t*>(fsm + 0x9B0u) != 0u) {
                api->fn_item_use_clear_pending(fsm + 0x9B0u);
            }
        }
        if (api->fn_summon_mgr_cancel_if_unused) {
            uint8_t* const mgr = actor + 0xA9B0u;
            const uint32_t st  = *reinterpret_cast<const uint32_t*>(mgr + 0x00u);
            if (st != 0u) {
                uint8_t used_124[4]{};
                for (uint32_t i = 0u; i < 4u; ++i) {
                    used_124[i] = *reinterpret_cast<const uint8_t*>(mgr + 0x124u + i);
                }
                if (ProxyMorphController::ShouldClearOrphanSummonMgr120OnCancel(st, used_124)) {
                    ClearSummonMgrPending120Bytes(mgr);
                }
                api->fn_summon_mgr_cancel_if_unused(mgr);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehIsVanillaSummonMgrStuckOutsideItemCast(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !player_actor ||
            (!api->fn_item_use_clear_pending && !api->fn_summon_mgr_cancel_if_unused)) {
            return false;
        }
        auto* actor  = static_cast<uint8_t*>(player_actor);
        auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0u);
        auto* fsm    = bundle ? *reinterpret_cast<uint8_t* const*>(bundle + 0x08u) : nullptr;
        if (!fsm) {
            return false;
        }
        const uint16_t pending_item = *reinterpret_cast<const uint16_t*>(fsm + 0x9B0u);
        const uint32_t summon_state = api->fn_summon_mgr_cancel_if_unused
                                          ? *reinterpret_cast<const uint32_t*>(actor + 0xA9B0u)
                                          : 0u;
        if (pending_item == 0u && summon_state != 1u && summon_state != 2u) {
            return false;
        }
        // Check if player is currently executing a vanilla item / summoning seal action
        auto* aobj = *reinterpret_cast<uint8_t* const*>(fsm + 0xE8u);
        auto* sec1 = aobj ? *reinterpret_cast<uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (sec1) {
            const uint16_t cur_code      = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
            const uint64_t sec1_flags_18 = *reinterpret_cast<const uint64_t*>(sec1 + 0x18u);
            if (ProxyMorphController::EvaluateVanillaItemOrSealCastActive(cur_code, sec1_flags_18)) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// v4.1 Bug 5: Defensive EffectComp_EraseById_2CA15C sweep for all 8 persistent/looping aura IDs.
void SehEraseLingeringModVfx(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !api->fn_effect_comp_erase_by_id || !player_actor) {
            return;
        }
        auto* eff_comp = *reinterpret_cast<uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x70u);
        if (!eff_comp) {
            return;
        }
        void* eff_list = *reinterpret_cast<void* const*>(eff_comp + 0xA8u);
        if (!eff_list) {
            return;
        }
        for (const uint32_t vfx_id : kBannedPersistentVfxIds) {
            api->fn_effect_comp_erase_by_id(eff_list, vfx_id, -1, 1u);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehCancelActionWithKiPulse(
    const MorphEngineApi* api,
    void*                 player_actor,
    bool                  force_neutral_idle,
    CancelKiPulseResult*  out) noexcept {
    __try {
        if (!api || !player_actor || !out) {
            return;
        }
        if (force_neutral_idle && !api->fn_fsm_force_change_action) {
            return;
        }
        auto* actor  = static_cast<uint8_t*>(player_actor);
        auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0);
        auto* fsm    = bundle ? *reinterpret_cast<uint8_t* const*>(bundle + 0x08) : nullptr;
        if (!fsm) {
            return;
        }

        // Step 1: Simultaneous Native Ki Pulse MUST run BEFORE ActionFSM_ForceChangeAction!
        auto* pdata = *reinterpret_cast<uint8_t* const*>(actor + 0x3A0);
        if (pdata) {
            uint8_t* ki_mgr = pdata + 0x98;
            if (api->fn_kimgr_can_ki_pulse && api->fn_kimgr_can_ki_pulse(ki_mgr)) {
                const bool is_perfect =
                    api->fn_kimgr_is_perfect_pulse ? api->fn_kimgr_is_perfect_pulse(ki_mgr) : false;
                if (api->fn_fsm_set_flag_bit) {
                    api->fn_fsm_set_flag_bit(fsm + 0x1060, 0x18ULL, true);
                    if (is_perfect) {
                        api->fn_fsm_set_flag_bit(fsm + 0x1060, 0x19ULL, true);
                    }
                    api->fn_fsm_set_flag_bit(fsm + 0x1060, 0x1AULL, true);
                }
                *reinterpret_cast<uint8_t*>(fsm + 0x911) = 1u;

                if (api->fn_fsm_ki_pulse_vfxsfx) {
                    api->fn_fsm_ki_pulse_vfxsfx(fsm, is_perfect);
                }
                if (api->fn_kimgr_apply_ki_pulse) {
                    api->fn_kimgr_apply_ki_pulse(ki_mgr);
                }
                if (api->fn_fsm_post_ki_pulse) {
                    api->fn_fsm_post_ki_pulse(fsm);
                }
                out->did_ki_pulse = true;
                out->was_perfect  = is_perfect;
            }

            // Step 2: Winded safety floor (if curKi <= 0.0f after Ki Pulse check, set tiny floor 1.0f)
            const float cur_ki = *reinterpret_cast<const float*>(ki_mgr + 0x14);
            if (cur_ki <= 0.0f && api->fn_kimgr_set_current_ki) {
                api->fn_kimgr_set_current_ki(ki_mgr, 1.0f);
                out->floored_winded_ki = true;
            }
        }

        // Step 2b (v4.1 Bug 2B): Clear any pending vanilla item / SummonMgr state before forcing action cancel
        SehClearPendingVanillaItemAndSummon(api, player_actor);

        // Step 3: Clean Native Action Cancel -> universal Neutral Idle (0x0000) when requested
        if (force_neutral_idle && api->fn_fsm_force_change_action) {
            (void)ActionArbiter::ForceChangeActionOnFsm(
                *api, player_actor, fsm, 0x0000u, 0u, 0.0f, ActionCaller::Morph);
        }
        out->executed = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

const void* SehPlayCharPresetVfx(const MorphEngineApi* api, void* actor, uint32_t preset_vfx_id) noexcept {
    __try {
        if (!api || !api->summon.fn_effect_play_on_char || !actor || preset_vfx_id == 0u) {
            return nullptr;
        }
        void* eff_comp = *reinterpret_cast<void* const*>(static_cast<uint8_t*>(actor) + 0x70u);
        if (eff_comp) {
            api->summon.fn_effect_play_on_char(eff_comp, preset_vfx_id, kMorphVfxSlot);
            return eff_comp;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return nullptr;
}

bool SehSpawnGlobalRawEffect(
    const MorphEngineApi* api,
    void*                 actor,
    uint32_t              raw_effect_id,
    uint32_t*             out_handle,
    uint32_t              bone_id,
    float                 scale) noexcept {
    __try {
        if (out_handle) {
            *out_handle = 0u;
        }
        if (!api || !actor || raw_effect_id == 0u ||
            !api->fn_effect_mgr_spawn_on_char || !api->fn_effect_spawn_param_init || !api->p_g_effect_manager) {
            return false;
        }
        void* eff_mgr = *api->p_g_effect_manager;
        if (!eff_mgr) {
            return false;
        }
        alignas(16) uint8_t spawn_param[0x60]{};
        api->fn_effect_spawn_param_init(spawn_param);
        if (bone_id != 0u) {
            *reinterpret_cast<uint32_t*>(spawn_param + 0x00u) = bone_id;
        }
        if (std::isfinite(scale) && scale > 0.0f && std::fabs(scale - 1.0f) > 1e-3f) {
            *reinterpret_cast<float*>(spawn_param + 0x30u) = scale;
            *reinterpret_cast<float*>(spawn_param + 0x34u) = scale;
            *reinterpret_cast<float*>(spawn_param + 0x38u) = scale;
        }
        uint32_t handle = 0u;
        (void)api->fn_effect_mgr_spawn_on_char(eff_mgr, &handle, raw_effect_id, spawn_param, actor, nullptr);
        if (out_handle) {
            *out_handle = handle;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSpawnGlobalRawEffectWorld(
    const MorphEngineApi* api,
    uint32_t              raw_effect_id,
    const Vec4*           world_pos,
    uint32_t*             out_handle,
    float                 scale) noexcept {
    __try {
        if (out_handle) {
            *out_handle = 0u;
        }
        if (!api || !world_pos || raw_effect_id == 0u ||
            !api->fn_effect_mgr_spawn_internal || !api->p_g_effect_manager) {
            return false;
        }
        void* eff_mgr = *api->p_g_effect_manager;
        if (!eff_mgr) {
            return false;
        }
        if (!std::isfinite(world_pos->x) || !std::isfinite(world_pos->y) || !std::isfinite(world_pos->z)) {
            return false;
        }
        const float s = (std::isfinite(scale) && scale > 0.0f) ? scale : 1.0f;
        alignas(16) float mat[16]{
            s, 0.0f, 0.0f, 0.0f,
            0.0f, s, 0.0f, 0.0f,
            0.0f, 0.0f, s, 0.0f,
            world_pos->x, world_pos->y, world_pos->z, 1.0f
        };
        uint32_t handle = 0u;
        (void)api->fn_effect_mgr_spawn_internal(eff_mgr, &handle, raw_effect_id, mat, nullptr, nullptr, nullptr);
        if (out_handle) {
            *out_handle = handle;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehStopGlobalRawEffect(
    const MorphEngineApi* api,
    uint32_t              handle,
    float                 fade_frames) noexcept {
    __try {
        if (!api || handle == 0u || !api->p_g_effect_manager) {
            return false;
        }
        void* eff_mgr = *api->p_g_effect_manager;
        if (!eff_mgr) {
            return false;
        }
        if (fade_frames <= 0.0f && api->fn_effect_mgr_stop) {
            api->fn_effect_mgr_stop(eff_mgr, handle);
            return true;
        }
        if (fade_frames > 0.0f && api->fn_effect_mgr_fade_stop) {
            EffectFadeHandleArg arg{};
            arg.handle = handle;
            arg.kind   = 0u;
            api->fn_effect_mgr_fade_stop(eff_mgr, &arg, fade_frames);
            return true;
        }
        if (api->fn_effect_mgr_stop) {
            api->fn_effect_mgr_stop(eff_mgr, handle);
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehPlayRawKiPulseVfx(const MorphEngineApi* api, void* player_actor, bool is_perfect) noexcept {
    __try {
        if (!api || !player_actor) {
            return false;
        }
        // Wave 5: Call native ActionFSM_KiPulseVFXSFX (0x0084422C) FIRST!
        // Disassembly confirms local player (player_idx == 0) skips the gate, binds bone 0x0A (torso center),
        // spawns 0x2904/0x290E cleanly at chest height, and plays native Ki Pulse SFX.
        if (api->fn_fsm_ki_pulse_vfxsfx) {
            auto* bundle = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3B0u);
            void* fsm = bundle ? *reinterpret_cast<void* const*>(bundle + 0x08u) : nullptr;
            if (fsm) {
                api->fn_fsm_ki_pulse_vfxsfx(fsm, is_perfect);
                return true;
            }
        }
        // Fallback when fn_fsm_ki_pulse_vfxsfx is unbound: bind torso bone 0x0A (+0x00) instead of floor 0x00!
        if (api->fn_effect_mgr_spawn_on_char && api->fn_effect_spawn_param_init && api->p_g_effect_manager) {
            void* eff_mgr = *api->p_g_effect_manager;
            if (eff_mgr) {
                alignas(16) uint8_t spawn_param[0x60]{};
                api->fn_effect_spawn_param_init(spawn_param);
                *reinterpret_cast<uint32_t*>(spawn_param + 0x00u) = 0x0Au; // Torso center bone (0x0A)
                uint32_t out_handle = 0u;
                const uint32_t raw_id = is_perfect ? kVfxRawKiPulsePerfect : kVfxRawKiPulseNormal;
                (void)api->fn_effect_mgr_spawn_on_char(eff_mgr, &out_handle, raw_id, spawn_param, player_actor, nullptr);
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehDisarmChildHitboxes(const MorphEngineApi* api, void* child_char) noexcept {
    __try {
        if (!api || !api->fn_attack_coll_delete_all || !child_char) {
            return;
        }
        // Verified N2_VFX_FINDINGS.md §3.1: AttackCollMgr* lives at *(void**)(childChar + 0xC0)
        // Deletes ONLY outgoing Attack layer (0x440003F) + 6 weapon trails while preserving hurtbox & visuals!
        void* coll_mgr = *reinterpret_cast<void* const*>(static_cast<uint8_t*>(child_char) + 0xC0u);
        if (coll_mgr) {
            api->fn_attack_coll_delete_all(coll_mgr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int32_t SehReadPlayerStyle(void* player_actor) noexcept {
    __try {
        if (!player_actor) {
            return 0;
        }
        const auto* pd = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x3A0u);
        if (!pd) {
            return 0;
        }
        return *reinterpret_cast<const int32_t*>(pd + 0x2470u) & 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool SehExtractHitResultAttackers(
    uintptr_t             hit_result_addr,
    const MorphEngineApi* api,
    void**                out_raw_atk,
    void**                out_owner_atk) noexcept {
    __try {
        if (hit_result_addr == 0u || !out_raw_atk || !out_owner_atk) {
            return false;
        }
        const auto* hr = reinterpret_cast<const uint8_t*>(hit_result_addr);
        void* raw_atk  = *reinterpret_cast<void* const*>(hr + 0x198u);
        *out_raw_atk   = raw_atk;
        void* owner    = raw_atk;
        if (raw_atk) {
            if (api && api->fn_hit_result_resolve_owner) {
                void* resolved = api->fn_hit_result_resolve_owner(raw_atk);
                if (resolved) {
                    owner = resolved;
                }
            } else {
                const auto* raw_bytes = static_cast<const uint8_t*>(raw_atk);
                if (((*raw_bytes) & 0x0Fu) == 4u) {
                    void* shot_owner = *reinterpret_cast<void* const*>(raw_bytes + 0x260u);
                    if (shot_owner) {
                        owner = shot_owner;
                    }
                }
            }
        }
        *out_owner_atk = owner;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyModelHideFlags(uint8_t* model, bool hide) noexcept {
    if (!model) {
        return;
    }
    *reinterpret_cast<uint8_t*>(model + 0x3B1) = hide ? 1u : 0u;     // m_forceHide
    *reinterpret_cast<uint8_t*>(model + 0x78)  = hide ? 1u : 0u;     // m_hide2
    *reinterpret_cast<uint8_t*>(model + 0x3B2) = hide ? 0u : 1u;     // m_shadowDisp
    *reinterpret_cast<float*>(model + 0x0C)    = hide ? 0.0f : 1.0f; // alpha_B
}

void SehApplyPlayerVisualHide(const MorphEngineApi* api, void* player_actor, bool hide) noexcept {
    __try {
        if (!api || !player_actor) {
            return;
        }
        auto* actor = static_cast<uint8_t*>(player_actor);

        // Body Model* at actor + 0x20 (NEVER touch actor + 0x850!)
        auto* body_model = *reinterpret_cast<uint8_t* const*>(actor + 0x20);
        ApplyModelHideFlags(body_model, hide);

        // Embedded 49-slot EquipMgr at actor + 0xA00 (v3.0.1.0 +0x10 shift from 0x9F0)
        uint8_t* equip_mgr = actor + 0xA00;
        uint8_t* slots = nullptr;
        if (api->fn_equip_get_slots_base) {
            slots = api->fn_equip_get_slots_base(equip_mgr);
        } else {
            auto* heap_ptr = *reinterpret_cast<uint8_t* const*>(equip_mgr + 0x9F60);
            const uint32_t heap_cnt = *reinterpret_cast<const uint32_t*>(equip_mgr + 0x9F6C);
            slots = (heap_ptr && heap_cnt != 0u) ? heap_ptr : (equip_mgr + 0x20);
        }
        if (slots) {
            for (int i = 0; i < kEquipMgrSlotCount; ++i) {
                auto* part = *reinterpret_cast<uint8_t* const*>(slots + static_cast<std::size_t>(i) * 0x340u + 0x10u);
                if (part) {
                    auto* part_model = *reinterpret_cast<uint8_t* const*>(part + 0x20);
                    ApplyModelHideFlags(part_model, hide);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehSetEquipAllDisp(const MorphEngineApi* api, void* player_actor, bool visible) noexcept {
    __try {
        if (api && api->fn_equip_set_all_disp && player_actor) {
            api->fn_equip_set_all_disp(static_cast<uint8_t*>(player_actor) + 0xA00, visible);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlayMorphEnterVfx(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !api->summon.fn_effect_play_on_char || !player_actor) {
            return;
        }
        void* eff_comp = *reinterpret_cast<void* const*>(static_cast<uint8_t*>(player_actor) + 0x70);
        if (eff_comp) {
            api->summon.fn_effect_play_on_char(eff_comp, kMorphVfxBurstA, kMorphVfxSlot);
            api->summon.fn_effect_play_on_char(eff_comp, kMorphVfxEnterHeavy, kMorphVfxSlot);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlayMorphExitVfx(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !api->summon.fn_effect_play_on_char || !player_actor) {
            return;
        }
        void* eff_comp = *reinterpret_cast<void* const*>(static_cast<uint8_t*>(player_actor) + 0x70);
        if (eff_comp) {
            // v4.1 Bug 5: Strictly one-shot Yokai mist burst 0x182DB (NEVER semi-persistent 0x182DD!)
            api->summon.fn_effect_play_on_char(eff_comp, kMorphVfxBurstA, kMorphVfxSlot);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehStartPlayerDissolve(
    const MorphEngineApi* api,
    void*                 player_actor,
    float                 target_opacity_0_to_1,
    float                 duration_frames_60) noexcept {
    __try {
        if (!api || !api->fn_model_start_dissolve_fade || !player_actor) {
            return;
        }
        auto* actor = static_cast<uint8_t*>(player_actor);

        // Body Model* at actor + 0x20 -> dissolve state block at +0x240 (1.0f = opaque, 0.0f = invisible)
        auto* body_model = *reinterpret_cast<uint8_t* const*>(actor + 0x20);
        if (body_model) {
            api->fn_model_start_dissolve_fade(body_model + 0x240, target_opacity_0_to_1, duration_frames_60);
        }

        // Embedded 49-slot EquipMgr at actor + 0xA00 (v3.0.1.0 +0x10 shift from 0x9F0)
        uint8_t* equip_mgr = actor + 0xA00;
        uint8_t* slots = nullptr;
        if (api->fn_equip_get_slots_base) {
            slots = api->fn_equip_get_slots_base(equip_mgr);
        } else {
            auto* heap_ptr = *reinterpret_cast<uint8_t* const*>(equip_mgr + 0x9F60);
            const uint32_t heap_cnt = *reinterpret_cast<const uint32_t*>(equip_mgr + 0x9F6C);
            slots = (heap_ptr && heap_cnt != 0u) ? heap_ptr : (equip_mgr + 0x20);
        }
        if (slots) {
            for (int i = 0; i < kEquipMgrSlotCount; ++i) {
                auto* part = *reinterpret_cast<uint8_t* const*>(slots + static_cast<std::size_t>(i) * 0x340u + 0x10u);
                if (part) {
                    auto* part_model = *reinterpret_cast<uint8_t* const*>(part + 0x20);
                    if (part_model) {
                        api->fn_model_start_dissolve_fade(part_model + 0x240, target_opacity_0_to_1, duration_frames_60);
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehStartChildDissolveIn(
    const MorphEngineApi* api,
    void*                 child_char,
    float                 duration_frames_60,
    bool                  snap_zero_first) noexcept {
    __try {
        if (!api || !api->fn_model_start_dissolve_fade || !child_char) {
            return;
        }
        auto* child_model = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(child_char) + 0x20);
        if (!child_model) {
            return;
        }
        if (snap_zero_first && duration_frames_60 > 0.0f) {
            api->fn_model_start_dissolve_fade(child_model + 0x240, 0.0f, 0.0f);
        }
        api->fn_model_start_dissolve_fade(child_model + 0x240, 1.0f, duration_frames_60);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehStartChildDissolveOut(
    const MorphEngineApi* api,
    void*                 child_char,
    float                 duration_frames_60) noexcept {
    __try {
        if (!api || !api->fn_model_start_dissolve_fade || !child_char) {
            return;
        }
        auto* child_model = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(child_char) + 0x20);
        if (!child_model) {
            return;
        }
        api->fn_model_start_dissolve_fade(child_model + 0x240, 0.0f, duration_frames_60);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlayCameraQuake(
    const MorphEngineApi* api,
    uint32_t              quake_id,
    const Vec4*           world_pos,
    float                 scale) noexcept {
    __try {
        if (!api || !api->fn_camera_quake || !world_pos) {
            return;
        }
        if (quake_id < 1u || quake_id > 30u || !std::isfinite(scale) || scale <= 0.0f) {
            return;
        }
        // Camera_Quake copies world_pos via movaps; enforce 16-byte stack alignment!
        alignas(16) Vec4 aligned_pos = *world_pos;
        aligned_pos.w = 1.0f;
        api->fn_camera_quake(quake_id, &aligned_pos, scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlaySe2D(const MorphEngineApi* api, uint32_t se_id) noexcept {
    __try {
        if (!api || !api->fn_sound_play_se2d || se_id == 0u) {
            return;
        }
        (void)api->fn_sound_play_se2d(se_id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehQueryLockOnTarget(
    const MorphEngineApi* api,
    void*                 player_actor,
    void*                 ignore_char,
    const Vec4*           origin_pos,
    float                 max_distance_cm,
    LockOnTargetInfo*     out) noexcept {
    __try {
        if (!api || !api->fn_get_lock_on_target || !origin_pos || !out || max_distance_cm <= 0.0f) {
            return false;
        }
        void* target = api->fn_get_lock_on_target();
        if (!target || target == player_actor || target == ignore_char) {
            return false;
        }
        // Verify live entity handle low nibble == 0 (same intrusive guard as HitResult)
        if (((*static_cast<const uint8_t*>(target)) & 0x0Fu) != 0u) {
            return false;
        }
        if (api->fn_char_is_die_or_dying && api->fn_char_is_die_or_dying(target)) {
            return false;
        }
        alignas(16) Vec4 tpos{};
        std::memcpy(&tpos, static_cast<const uint8_t*>(target) + 0x110, sizeof(Vec4));
        if (!std::isfinite(tpos.x) || !std::isfinite(tpos.y) || !std::isfinite(tpos.z)) {
            return false;
        }
        const float dx = tpos.x - origin_pos->x;
        const float dy = tpos.y - origin_pos->y;
        const float dz = tpos.z - origin_pos->z;
        const float horiz_sq = dx * dx + dz * dz;
        const float dist_sq  = horiz_sq + dy * dy;
        if (horiz_sq < 1.0f || dist_sq > (max_distance_cm * max_distance_cm)) {
            return false;
        }
        out->valid   = true;
        out->target  = target;
        out->pos     = tpos;
        out->yaw_rad = std::atan2(dx, dz);
        out->dist_cm = std::sqrt(dist_sq);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadLiveTargetPos(
    const MorphEngineApi* api,
    void*                 target,
    Vec4*                 out_pos) noexcept {
    __try {
        if (!api || !target || !out_pos) {
            return false;
        }
        if (((*static_cast<const uint8_t*>(target)) & 0x0Fu) != 0u) {
            return false;
        }
        if (api->fn_char_is_die_or_dying && api->fn_char_is_die_or_dying(target)) {
            return false;
        }
        alignas(16) Vec4 p{};
        std::memcpy(&p, static_cast<const uint8_t*>(target) + 0x110, sizeof(Vec4));
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
            return false;
        }
        p.w = 1.0f;
        *out_pos = p;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Guarantees the hidden player stays in Neutral Idle (0x0000) throughout PendingSpawn / ActiveMorph,
// preventing any lingering Martial Art or sub-transition from executing concurrently with the Yokai Ability!
bool SehEnforcePlayerIdleDuringMorph(const MorphEngineApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !api->fn_fsm_force_change_action || !player_actor) {
            return false;
        }
        auto* actor  = static_cast<uint8_t*>(player_actor);
        auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0);
        auto* fsm    = bundle ? *reinterpret_cast<uint8_t* const*>(bundle + 0x08) : nullptr;
        if (!fsm) {
            return false;
        }
        auto* act_obj = *reinterpret_cast<uint8_t* const*>(fsm + 0xE8);
        auto* sec1    = act_obj ? *reinterpret_cast<uint8_t* const*>(act_obj + 0x20) : nullptr;
        if (!sec1) {
            return false;
        }
        const uint16_t cur_code = *reinterpret_cast<const uint16_t*>(sec1 + 0x0C);
        if (cur_code != 0x0000u) {
            SehClearPendingVanillaItemAndSummon(api, player_actor);
            return ActionArbiter::ForceChangeActionOnFsm(
                *api, player_actor, fsm, 0x0000u, 0u, 0.0f, ActionCaller::Morph);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Anti-stall failsafe: if a newly spawned Yokai child with known instant router 0x0C52 (e.g. Ippon-Datara
// 0x000D15AC) ever remains in S[0] (0x0000 idle), immediately kick its ActionFSM into 0x0C52!
bool SehForceChildAction(const MorphEngineApi* api, void* child_char, uint32_t action_code) noexcept {
    __try {
        if (!api || !api->fn_fsm_force_change_action || !child_char) {
            return false;
        }
        auto* actor  = static_cast<uint8_t*>(child_char);
        auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0);
        auto* fsm    = bundle ? *reinterpret_cast<uint8_t* const*>(bundle + 0x08) : nullptr;
        if (!fsm) {
            return false;
        }
        return ActionArbiter::ForceChangeActionOnFsm(
            *api, child_char, fsm, action_code, 0u, 0.0f, ActionCaller::Morph);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehStageRaycast(
    const MorphEngineApi* api,
    const Vec4*           start,
    const Vec4*           end,
    Vec4*                 out_hit_pos,
    Vec4*                 out_hit_norm,
    uint64_t              mask) noexcept {
    __try {
        if (!api || !api->fn_stage_raycast || !api->p_g_physics_world) {
            return false;
        }
        void* phys_world = *api->p_g_physics_world;
        if (!phys_world) {
            return false;
        }
        return api->fn_stage_raycast(phys_world, start, end, out_hit_pos, out_hit_norm, mask, true, 0ULL) != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehIsInDeadArea(const MorphEngineApi* api, const Vec4* pos) noexcept {
    __try {
        if (!api || !api->fn_stage_dead_area_check || !api->p_g_stage_mgr || !pos) {
            return false;
        }
        auto* stage_mgr = static_cast<uint8_t*>(*api->p_g_stage_mgr);
        if (!stage_mgr) {
            return false;
        }
        return api->fn_stage_dead_area_check(stage_mgr + 0x540, pos);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehGetLastLandPos(const MorphEngineApi* api, void* player_actor, Vec4* out) noexcept {
    __try {
        if (!api || !api->fn_char_get_last_land_pos || !player_actor || !out) {
            return false;
        }
        const Vec4* p = api->fn_char_get_last_land_pos(player_actor, false);
        if (!p) {
            return false;
        }
        *out = *p;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehSetCharPosAndYaw(
    const MorphEngineApi* api,
    void*                 player_actor,
    const Vec4*           pos,
    bool                  set_yaw,
    float                 yaw_deg) noexcept {
    if (!api || !player_actor) {
        return;
    }
    (void)ActionArbiter::SetCharPosAndYaw(
        *api, player_actor, pos, true, set_yaw, yaw_deg, ActionCaller::Morph);
}

bool SehGetCharYawRad(const MorphEngineApi* api, void* character, float* out_rad) noexcept {
    __try {
        if (!api || !api->fn_char_get_yaw_rad || !character || !out_rad) {
            return false;
        }
        *out_rad = api->fn_char_get_yaw_rad(character);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehAddChildYawDelta(const MorphEngineApi* api, void* child_char, float delta_yaw_rad) noexcept {
    __try {
        if (!api || !api->fn_movecomp_add_yaw_delta || !child_char) {
            return;
        }
        auto* action_comp = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(child_char) + 0x3B0);
        void* move_comp = action_comp ? *reinterpret_cast<void* const*>(action_comp + 0x30) : nullptr;
        if (move_comp) {
            api->fn_movecomp_add_yaw_delta(move_comp, delta_yaw_rad);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct ChildSlotInspect {
    bool     has_entry              = false;
    void*    child_char             = nullptr;
    uint32_t lifecycle_8a4          = 0u;
    bool     has_active_flag_ae14   = false;
    uint8_t  active_flag_ae14       = 0u;
    bool     has_action_code        = false;
    uint16_t action_code            = 0u;
    bool     has_dissolve_state     = false;
    float    dissolve_target_244    = 1.0f;
    float    dissolve_duration_250  = 0.0f;
};

bool SehReadChildActiveFlagAE14(void* child_char, uint8_t* out_flag) noexcept {
    __try {
        if (!child_char || !out_flag) {
            return false;
        }
        *out_flag = *reinterpret_cast<const uint8_t*>(static_cast<const uint8_t*>(child_char) + 0xAE24);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CopyCoreName24(char (&dst)[24], const char* src) noexcept {
    std::memset(dst, 0, sizeof(dst));
    if (!src || src[0] == '\0') {
        dst[0] = '?';
        return;
    }
    for (std::size_t i = 0u; i + 1u < sizeof(dst) && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
}

bool SehReadChildMotionFrame(const MorphEngineApi* api, void* child_char, float* out_frame) noexcept {
    __try {
        if (!api || !api->fn_motion_get_frame || !child_char || !out_frame) {
            return false;
        }
        void* anim_comp = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(child_char) + 0x40u);
        if (!anim_comp) {
            return false;
        }
        const float f = api->fn_motion_get_frame(anim_comp, 0u, 0u);
        if (!std::isfinite(f) || f < 0.0f) {
            return false;
        }
        *out_frame = f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadChildActionCode(void* child_char, uint16_t* out_code) noexcept {
    __try {
        if (!child_char || !out_code) {
            return false;
        }
        auto* bundle = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(child_char) + 0x3B0);
        if (!bundle) {
            return false;
        }
        auto* fsm = *reinterpret_cast<const uint8_t* const*>(bundle + 0x08);
        if (!fsm) {
            return false;
        }
        auto* state_holder = *reinterpret_cast<const uint8_t* const*>(fsm + 0xE8);
        if (!state_holder) {
            return false;
        }
        auto* cur_action = *reinterpret_cast<const uint8_t* const*>(state_holder + 0x20);
        if (!cur_action) {
            return false;
        }
        *out_code = *reinterpret_cast<const uint16_t*>(cur_action + 0x0C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadChildDissolveState(void* child_char, float* out_target_244, float* out_dur_250) noexcept {
    __try {
        if (!child_char || !out_target_244 || !out_dur_250) {
            return false;
        }
        auto* child_model = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(child_char) + 0x20);
        if (!child_model) {
            return false;
        }
        *out_target_244 = *reinterpret_cast<const float*>(child_model + 0x244);
        *out_dur_250    = *reinterpret_cast<const float*>(child_model + 0x250);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehInspectMorphChild(
    const MorphEngineApi* api,
    void*                 player_actor,
    uint8_t               slot_0_3,
    ChildSlotInspect*     out) noexcept {
    __try {
        if (!api || !player_actor || !out || slot_0_3 >= 4u) {
            return;
        }
        auto* action_comp = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3B0);
        void* player_logic = action_comp ? *reinterpret_cast<void* const*>(action_comp + 0x08) : nullptr;
        if (!player_logic || !api->summon.fn_get_child_slot_entry) {
            return;
        }
        void* entry = api->summon.fn_get_child_slot_entry(player_logic, kChildSummonSlotBase + slot_0_3);
        if (!entry) {
            return;
        }
        out->has_entry = true;
        void* child = api->summon.fn_get_child_character ? api->summon.fn_get_child_character(entry) : nullptr;
        out->child_char = child;
        if (child) {
            out->lifecycle_8a4 = *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(child) + 0x8B8);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }

    // Read extended Phase-1 Fast Auto-Unmorph signals in isolated SEH blocks so a partial struct
    // (or compact unit-test mock) never aborts lifecycle_8a4 inspection.
    if (out->child_char) {
        uint8_t ae14 = 0u;
        if (SehReadChildActiveFlagAE14(out->child_char, &ae14)) {
            out->has_active_flag_ae14 = true;
            out->active_flag_ae14     = ae14;
        }
        uint16_t code = 0u;
        if (SehReadChildActionCode(out->child_char, &code)) {
            out->has_action_code = true;
            out->action_code     = code;
        }
        float d_tgt = 1.0f;
        float d_dur = 0.0f;
        if (SehReadChildDissolveState(out->child_char, &d_tgt, &d_dur)) {
            out->has_dissolve_state    = true;
            out->dissolve_target_244   = d_tgt;
            out->dissolve_duration_250 = d_dur;
        }
    }
}

WatchdogReason SehEvaluateGuards(
    const MorphEngineApi* api,
    void*                 current_player,
    bool                  morph_active,
    void*                 expected_morph_player) noexcept {
    __try {
        // Guard 3: Loading / Stage Unload (evaluate early before touching potentially stale stage actors)
        // NOTE (v1.0.2 fix): Load_IsLoadEnd_Internal (0x003B3424) checks g_ResManager+0x500
        // (ALL pending async character/resource loads, including our own RequestLoadCharacterAsset
        // preloads!). Querying it during active gameplay causes our own preload to trigger
        // LoadingOrStageUnload 1 frame later and cancel itself in an infinite loop!
        // Use g_StageMgr+0x760 == 3 (Active Gameplay Stage) as the authoritative stage-ready gate;
        // only fall back to fn_load_is_load_end() when p_g_stage_mgr is unavailable.
        if (api->p_g_stage_mgr) {
            auto* stage_mgr = static_cast<uint8_t*>(*api->p_g_stage_mgr);
            if (!stage_mgr || *reinterpret_cast<const uint32_t*>(stage_mgr + 0x760) != 3u) {
                return WatchdogReason::LoadingOrStageUnload;
            }
        } else if (api->fn_load_is_load_end && !api->fn_load_is_load_end()) {
            return WatchdogReason::LoadingOrStageUnload;
        }

        // Guard 1: Player null or reallocated
        if (!current_player || (morph_active && current_player != expected_morph_player)) {
            return WatchdogReason::PlayerNullOrChanged;
        }

        // Guard 2: Player Dead / Dying
        {
            auto* pdata = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(current_player) + 0x3A0);
            if (pdata && *reinterpret_cast<const uint32_t*>(pdata + 0x48) == 1u) {
                return WatchdogReason::PlayerDeadOrDying;
            }
            if (api->fn_char_is_die_or_dying && api->fn_char_is_die_or_dying(current_player)) {
                return WatchdogReason::PlayerDeadOrDying;
            }
        }

        // Guard 4: Main / Pause Menu
        if (api->fn_ui_is_open_main_menu && api->fn_ui_is_open_main_menu()) {
            return WatchdogReason::MainMenuOpen;
        }

        // Guard 5: Shrine (Yashiro) Menu
        if (api->fn_yashiro_is_open_menu && api->fn_yashiro_is_open_menu()) {
            return WatchdogReason::ShrineMenuOpen;
        }

        // Guard 6: Cutscene / RTM / Movie
        if ((api->fn_rtm_is_playing && api->fn_rtm_is_playing()) ||
            (api->fn_rtm_is_rtm_mode && api->fn_rtm_is_rtm_mode(0)) ||
            (api->fn_movie_is_end_of_play && !api->fn_movie_is_end_of_play())) {
            return WatchdogReason::CutsceneOrMovie;
        }

        // Guard 7: Save / Load Busy
        // NOTE: Use ONLY Save_IsBusy_Internal (0x005B6344 -> byte [g_gameMain + 0x1AD]).
        // Disassembly of SaveController::StartSave (0x005B6CB0) and callers (0x01C33C7E, 0x01D75268)
        // proves *(uint32_t*)(g_saveController + 0x10) is the save COMPLETION RESULT (cleared to 0
        // on save start and stays 1 throughout 100% of normal gameplay), NOT a busy flag!
        if (api->fn_save_is_busy && api->fn_save_is_busy()) {
            return WatchdogReason::SaveBusy;
        }

        return WatchdogReason::None;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return WatchdogReason::PlayerNullOrChanged;
    }
}

bool SehReadActionCompOwner(uintptr_t action_comp_addr, void** out_owner) noexcept {
    __try {
        if (action_comp_addr == 0u || !out_owner) {
            return false;
        }
        *out_owner = *reinterpret_cast<void* const*>(action_comp_addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadHitResultSuperArmor(uintptr_t hit_result_addr, void** out_def, bool* out_valid_def, int32_t* out_outcome) noexcept {
    __try {
        if (hit_result_addr == 0u) {
            return false;
        }
        auto* hr = reinterpret_cast<const uint8_t*>(hit_result_addr);
        auto* def = *reinterpret_cast<const uint8_t* const*>(hr + 0x1C8);
        *out_def = const_cast<uint8_t*>(def);
        *out_valid_def = (def != nullptr) && (((*def) & 0x0Fu) == 0u);
        *out_outcome = *reinterpret_cast<const int32_t*>(hr + 0x1E0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehIsGrabAttackData(uintptr_t attack_data_addr) noexcept {
    __try {
        if (attack_data_addr == 0u) {
            return false;
        }
        const uint16_t flags = *reinterpret_cast<const uint16_t*>(attack_data_addr + 0x4C);
        return (flags & 1u) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// ProxyMorphController Implementation
// ---------------------------------------------------------------------------

void ProxyMorphController::Configure(
    const PluginConfig&    cfg,
    const SoulCoreCatalog* catalog,
    MorphLogFn             log_fn) noexcept {
    StopHudWatch("stopped");
    burst_arrival_ = {};
    cfg_     = cfg;
    catalog_ = catalog;
    log_fn_  = log_fn;
}

void ProxyMorphController::RegisterDissolvingChild(void* child_char, bool block_shots) noexcept {
    if (!child_char) {
        return;
    }
    for (auto& slot : dissolving_children_) {
        if (slot.child.load(std::memory_order_acquire) == child_char) {
            slot.block_shots.store(block_shots, std::memory_order_release);
            return;
        }
    }
    for (auto& slot : dissolving_children_) {
        if (slot.child.load(std::memory_order_acquire) != nullptr) {
            continue;
        }
        slot.block_shots.store(block_shots, std::memory_order_relaxed);
        void* expected = nullptr;
        if (slot.child.compare_exchange_strong(expected, child_char, std::memory_order_acq_rel)) {
            slot.block_shots.store(block_shots, std::memory_order_release);
            return;
        }
    }
    // Overwrite slot 0 if all 8 saturated
    dissolving_children_[0].block_shots.store(block_shots, std::memory_order_relaxed);
    dissolving_children_[0].child.store(child_char, std::memory_order_release);
}

void ProxyMorphController::UnregisterDissolvingChild(void* child_char) noexcept {
    if (!child_char) {
        return;
    }
    for (auto& slot : dissolving_children_) {
        void* expected = child_char;
        if (slot.child.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel)) {
            slot.block_shots.store(true, std::memory_order_release);
        }
    }
}

void ProxyMorphController::ClearDissolvingChildren() noexcept {
    for (auto& slot : dissolving_children_) {
        slot.child.store(nullptr, std::memory_order_release);
        slot.block_shots.store(true, std::memory_order_release);
    }
}

bool ProxyMorphController::IsDissolvingChild(void* actor) const noexcept {
    if (!actor) {
        return false;
    }
    for (const auto& slot : dissolving_children_) {
        if (slot.child.load(std::memory_order_acquire) == actor) {
            return true;
        }
    }
    return false;
}

bool ProxyMorphController::ShouldBlockDissolvingHit(
    void* raw_atk,
    void* owner_atk,
    bool  is_shot_hit) const noexcept {
    // Direct melee hit from a dissolving child is ALWAYS blocked.
    if (raw_atk != nullptr && IsDissolvingChild(raw_atk)) {
        return true;
    }
    if (owner_atk == nullptr) {
        return false;
    }
    for (const auto& slot : dissolving_children_) {
        if (slot.child.load(std::memory_order_acquire) == owner_atk) {
            if (!is_shot_hit || slot.block_shots.load(std::memory_order_acquire)) {
                return true;
            }
            return false;
        }
    }
    return false;
}

bool ProxyMorphController::ShouldBlockHitboxCreate(void* owner_actor) const noexcept {
    return owner_actor != nullptr && IsDissolvingChild(owner_actor);
}

bool ProxyMorphController::HandleHitboxCreateMidHook(SafetyHookContext& ctx) const noexcept {
    void* owner = reinterpret_cast<void*>(ctx.rcx);
    if (!ShouldBlockHitboxCreate(owner)) {
        return false;
    }
    // Verified at SpawnActorHitbox_2B7F30 (0x002B7F7C: test rbx, rbx -> je 0x2b831e)
    // and ShapeHitboxCreate_5CA5D8 (0x005CA629: test r8, r8 -> je 0x5ca86b):
    // zeroing r8 forces clean native epilogue return of -1 with ZERO stack/ABI risk!
    ctx.r8 = 0u;
    total_blocked_phantom_hitboxes_.fetch_add(1u, std::memory_order_relaxed);
    return true;
}

bool ProxyMorphController::HandleHitResultCanHitGateDissolve_78A7FE(
    SafetyHookContext&    ctx,
    const MorphEngineApi& api) const noexcept {
    if ((ctx.rax & 0xFFULL) == 0ULL) {
        return false;
    }
    void* raw_atk   = nullptr;
    void* owner_atk = nullptr;
    if (!SehExtractHitResultAttackers(ctx.rbx, &api, &raw_atk, &owner_atk)) {
        return false;
    }
    const bool is_shot_hit = (raw_atk != nullptr && owner_atk != nullptr && raw_atk != owner_atk);
    if (ShouldBlockDissolvingHit(raw_atk, owner_atk, is_shot_hit)) {
        ctx.rax = 0ULL; // Drop residual melee / EarlyCancel in-flight hit cleanly before ProcessHitResult!
        total_blocked_phantom_hits_.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void ProxyMorphController::DisarmAndDissolveChild(
    const MorphEngineApi& api,
    void*                 child_char,
    float                 fade_frames,
    bool                  block_shots) noexcept {
    if (!child_char) {
        return;
    }
    // 1. Register in lock-free dissolving set FIRST (blocks new melee hitboxes immediately;
    //    blocks Shots only on EarlyCancel, allows already-launched Shots on natural/fast unmorph!)
    RegisterDissolvingChild(child_char, block_shots);
    // 2. Immediately delete ALL outgoing Attack hitboxes + 6 weapon trails (preserves hurtbox & visuals; NEVER mutates flag 0x6C!)
    SehDisarmChildHitboxes(&api, child_char);
    // 3. Play Nioh 2/3 Yokai dissolve smoke burst VFX (0x00018346)
    if (cfg_.enable_morph_vfx) {
        SehPlayCharPresetVfx(&api, child_char, kVfxYokaiChildDissolve);
    }
    // 4. Start smooth ghost fade-out (0.0 opacity)
    if (fade_frames > 0.0f) {
        SehStartChildDissolveOut(&api, child_char, fade_frames);
    }
}

uint8_t ProxyMorphController::ActiveDeferredSlotMask() const noexcept {
    uint8_t mask = 0u;
    for (uint8_t s = 0u; s < 4u; ++s) {
        if (deferred_despawn_[s].active) {
            mask |= static_cast<uint8_t>(1u << s);
        }
    }
    return mask;
}

void ProxyMorphController::FlushFadingChild(
    const MorphEngineApi& api,
    void*                 player_actor,
    bool                  skip_actor_writes) noexcept {
    void* const prev_child          = fading_child_char_;
    fading_child_char_              = nullptr;
    fading_child_proj_grace_frames_ = 0u;
    fading_child_block_shots_       = true;
    fading_child_core_id_           = 0u;
    std::memset(fading_child_core_name_, 0, sizeof(fading_child_core_name_));
    fading_child_blk_hit_start_     = 0u;
    fading_child_blk_hb_start_      = 0u;
    if (fading_child_slot_ >= 4u) {
        fading_child_frames_left_ = 0u;
        UnregisterDissolvingChild(prev_child);
        return;
    }
    const uint8_t slot        = fading_child_slot_;
    fading_child_slot_        = 0xFFu;
    fading_child_frames_left_ = 0u;
    if (!skip_actor_writes && player_actor) {
        SummonReiryokuManager::DespawnSlot(api.summon, player_actor, slot);
    }
    UnregisterDissolvingChild(prev_child);
}

void ProxyMorphController::PromoteFadingToDeferred(
    const MorphEngineApi& api,
    void*                 player_actor) noexcept {
    if (fading_child_slot_ >= 4u) {
        fading_child_char_              = nullptr;
        fading_child_frames_left_       = 0u;
        fading_child_proj_grace_frames_ = 0u;
        fading_child_block_shots_       = true;
        fading_child_core_id_           = 0u;
        std::memset(fading_child_core_name_, 0, sizeof(fading_child_core_name_));
        fading_child_blk_hit_start_     = 0u;
        fading_child_blk_hb_start_      = 0u;
        return;
    }
    if (fading_child_proj_grace_frames_ == 0u || fading_child_block_shots_ || fading_child_char_ == nullptr) {
        FlushFadingChild(api, player_actor, /*skip_actor_writes=*/false);
        return;
    }
    const uint8_t  slot          = fading_child_slot_;
    void* const    child_char    = fading_child_char_;
    const uint32_t grace         = static_cast<uint32_t>(fading_child_proj_grace_frames_);
    const uint32_t core_id       = fading_child_core_id_;
    char           core_name[24]{};
    CopyCoreName24(core_name, fading_child_core_name_);
    const uint64_t blk_hit_start = fading_child_blk_hit_start_;
    const uint64_t blk_hb_start  = fading_child_blk_hb_start_;

    fading_child_slot_              = 0xFFu;
    fading_child_char_              = nullptr;
    fading_child_frames_left_       = 0u;
    fading_child_proj_grace_frames_ = 0u;
    fading_child_block_shots_       = true;
    fading_child_core_id_           = 0u;
    std::memset(fading_child_core_name_, 0, sizeof(fading_child_core_name_));
    fading_child_blk_hit_start_     = 0u;
    fading_child_blk_hb_start_      = 0u;

    if (deferred_despawn_[slot].active && deferred_despawn_[slot].child_char != child_char) {
        UnregisterDissolvingChild(deferred_despawn_[slot].child_char);
    }
    // Keep child invisible via prior dissolve-out (NEVER ApplyPlayerVisualHide on Yokai child!),
    // re-disarm melee hitboxes, keep dissolving entry in block_shots=false mode, and keep stat_scaler_ active!
    SehDisarmChildHitboxes(&api, child_char);
    RegisterDissolvingChild(child_char, /*block_shots=*/false);
    DeferredDespawnEntry next{};
    next.active        = true;
    next.child_char    = child_char;
    next.frames_left   = grace;
    next.soul_core_id  = core_id;
    CopyCoreName24(next.core_name, core_name);
    next.blk_hit_start = blk_hit_start;
    next.blk_hb_start  = blk_hb_start;
    deferred_despawn_[slot] = next;
    LogMorphEvent("[DEFERRED DESPAWN] slot=%u grace=%uf (proj-safe)", static_cast<unsigned>(slot), grace);
}

void ProxyMorphController::ClearDeferredDespawnTrackingOnly(uint8_t slot_0_3) noexcept {
    if (slot_0_3 >= 4u || !deferred_despawn_[slot_0_3].active) {
        return;
    }
    void* const prev_child      = deferred_despawn_[slot_0_3].child_char;
    deferred_despawn_[slot_0_3] = DeferredDespawnEntry{};
    UnregisterDissolvingChild(prev_child);
}

void ProxyMorphController::FlushDeferredDespawnSlot(
    const MorphEngineApi& api,
    void*                 player_actor,
    uint8_t               slot_0_3,
    bool                  skip_actor_writes) noexcept {
    if (slot_0_3 >= 4u || !deferred_despawn_[slot_0_3].active) {
        return;
    }
    const DeferredDespawnEntry saved = deferred_despawn_[slot_0_3];
    void* const prev_child           = saved.child_char;
    deferred_despawn_[slot_0_3]      = DeferredDespawnEntry{};
    if (!skip_actor_writes && (cfg_.enable_debug_log || logged_yokai_traces_ < 200u)) {
        ++logged_yokai_traces_;
        const SlotDamageTelemetry tel = stat_scaler_ ? stat_scaler_->ReadSlotTelemetry(slot_0_3) : SlotDamageTelemetry{};
        const uint64_t blk_hit_now = total_blocked_phantom_hits_.load(std::memory_order_relaxed);
        const uint64_t blk_hb_now  = total_blocked_phantom_hitboxes_.load(std::memory_order_relaxed);
        const uint64_t blk_hit_d   = (blk_hit_now >= saved.blk_hit_start) ? (blk_hit_now - saved.blk_hit_start) : 0u;
        const uint64_t blk_hb_d    = (blk_hb_now >= saved.blk_hb_start) ? (blk_hb_now - saved.blk_hb_start) : 0u;
        LogLifecycleEvent(
            "[YOKAI TRACE] phase=final core=%u(%s) slot=%u grace_end hits=%llu(shot=%llu) "
            "hp=%llu.%llu->%llu.%llu ki=%llu.%llu->%llu.%llu st=%llu.%llu->%llu.%llu blk_hit=%llu blk_hb=%llu",
            saved.soul_core_id,
            saved.core_name[0] ? saved.core_name : "?",
            static_cast<unsigned>(slot_0_3),
            static_cast<unsigned long long>(tel.hits_total),
            static_cast<unsigned long long>(tel.hits_shot),
            static_cast<unsigned long long>(tel.raw_hp_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_hp_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_hp_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_hp_x10 % 10u),
            static_cast<unsigned long long>(tel.raw_ki_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_ki_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_ki_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_ki_x10 % 10u),
            static_cast<unsigned long long>(tel.raw_status_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_status_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_status_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_status_x10 % 10u),
            static_cast<unsigned long long>(blk_hit_d),
            static_cast<unsigned long long>(blk_hb_d));
    }
    if (!skip_actor_writes && player_actor) {
        SummonReiryokuManager::DespawnSlot(api.summon, player_actor, slot_0_3);
        if (stat_scaler_ != nullptr) {
            stat_scaler_->ClearYokaiSlotScaling(slot_0_3);
        }
    }
    UnregisterDissolvingChild(prev_child);
}

void ProxyMorphController::RecordMorphTraceAction(
    const MorphEngineApi& api,
    void*                 child_char,
    uint16_t              action_code) noexcept {
    if (action_code == trace_last_ac_) {
        return;
    }
    trace_last_ac_ = action_code;
    if (trace_ac_count_ >= 8u) {
        return;
    }
    MorphAcStep step{};
    step.ac       = action_code;
    step.active_f = static_cast<uint16_t>(std::min<uint32_t>(active_frames_, 65535u));
    float mf = 0.0f;
    if (SehReadChildMotionFrame(&api, child_char, &mf)) {
        step.has_mot_f = true;
        step.mot_f     = static_cast<uint16_t>(std::min<uint32_t>(static_cast<uint32_t>(mf + 0.5f), 65535u));
    }
    trace_ac_seq_[trace_ac_count_++] = step;
}

void ProxyMorphController::FlushAllDeferredDespawns(
    const MorphEngineApi& api,
    void*                 player_actor,
    bool                  skip_actor_writes) noexcept {
    for (uint8_t s = 0u; s < 4u; ++s) {
        if (deferred_despawn_[s].active) {
            FlushDeferredDespawnSlot(api, player_actor, s, skip_actor_writes);
        }
    }
}

void ProxyMorphController::TickDeferredDespawns(
    const MorphEngineApi& api,
    void*                 player_actor) noexcept {
    for (uint8_t s = 0u; s < 4u; ++s) {
        if (!deferred_despawn_[s].active) {
            continue;
        }
        if (deferred_despawn_[s].frames_left > 0u) {
            --deferred_despawn_[s].frames_left;
        }
        if (deferred_despawn_[s].frames_left == 0u) {
            FlushDeferredDespawnSlot(api, player_actor, s, /*skip_actor_writes=*/false);
        }
    }
}

void ProxyMorphController::Shutdown(const MorphEngineApi& api) noexcept {
    StopHudWatch("stopped");
    burst_arrival_ = {};
    if (state_ != MorphState::Idle) {
        ExitMorph(api, MorphExitReason::PluginShutdown, /*skip_actor_writes=*/false);
    }
    void* const local_player = SehGetLocalPlayer(&api);
    FlushFadingChild(api, local_player, /*skip_actor_writes=*/false);
    FlushAllDeferredDespawns(api, local_player, /*skip_actor_writes=*/false);
    ClearDissolvingChildren();
    orphan_summon_120_frames_ = 0u;
    summon_mgr_.ResetTracking(api.summon, /*unload_assets=*/true);
}

bool ProxyMorphController::CanLogCostReceipt() const noexcept {
    if (!log_fn_) {
        return false;
    }
    if (cfg_.enable_debug_log) {
        return true;
    }
    return cfg_.log_first_n_morphs > 0u && logged_cost_receipts_ < cfg_.log_first_n_morphs;
}

long long ProxyMorphController::PublishedPrice(
    void*                   player,
    uint8_t                 slot,
    const ResolvedSlotCore& resolved,
    const ReiryokuSnapshot& raw) const noexcept {
    const auto& h = last_hud_;
    if (slot >= 3u || !h.enabled || h.player != player || h.frame + 1u != hud_frame_ ||
        !h.raw.valid || !h.raw.source.SameAs(raw.source) || h.raw.max != raw.max) {
        return -1LL;
    }
    const auto& s = h.slots[slot];
    return s.valid && s.core == resolved.soul_core_id && s.uid == resolved.instance_uid
               ? static_cast<long long>(s.price)
               : -1LL;
}

void ProxyMorphController::FinishCostReceipt(const char* reason, bool settled) noexcept {
    if (!receipt_.id) {
        return;
    }
    const auto r = receipt_;
    receipt_.id = 0u; // Emit at most once per cast, even if logging re-enters.
    if (!CanLogCostReceipt()) {
        return;
    }
    const auto& w = hud_watch_;
    const bool sync  = (w.id == r.id);
    const bool later = sync && settled;
    const bool input = (r.input.cap == r.cap && r.input.raw >= 0.0f);
    struct Value {
        char text[24] = "na";
        Value(bool valid, double x) noexcept {
            if (valid && std::isfinite(x)) {
                std::snprintf(text, sizeof(text), "%.9g", x);
            }
        }
    };
    const double current = last_hud_.raw.current;
    ++logged_cost_receipts_;
    LogLifecycleEvent(
        "[YOKAI COST] id=%llu stage=receipt slot=%u core=%u child=%u "
        "input_ui=%lld prior_ui=%lld ui=%u request=%.9g status=%u "
        "input_raw=%s before=%.9g after=%s max=%.9g sync_loss=%s "
        "age60=%s later=%s pre_change=%s post_change=%s peak_gain=%s "
        "net=%s input_net=%s refund=unknown stop=%s",
        static_cast<unsigned long long>(r.id),
        static_cast<unsigned>(r.slot),
        r.core,
        static_cast<unsigned>(r.child),
        r.input.hud,
        r.prior_hud,
        r.ui,
        static_cast<double>(r.request),
        static_cast<unsigned>(r.status),
        Value(input, r.input.raw).text,
        static_cast<double>(r.before),
        Value(sync, w.after).text,
        static_cast<double>(r.cap),
        Value(sync, static_cast<double>(r.before) - w.after).text,
        Value(later, w.age60).text,
        Value(later, current).text,
        Value(input, static_cast<double>(r.before) - r.input.raw).text,
        Value(later, current - w.after).text,
        Value(later, static_cast<double>(w.peak) - w.after).text,
        Value(later, static_cast<double>(r.before) - current).text,
        Value(later && input, static_cast<double>(r.input.raw) - current).text,
        reason ? reason : "unknown");
}

void ProxyMorphController::StopHudWatch(const char* reason) noexcept {
    FinishCostReceipt(reason);
    hud_watch_ = {};
    last_hud_  = {};
}

void ProxyMorphController::ObservePublishedHud(
    void*                   player,
    const UiFrameSnapshot&  snap,
    const ReiryokuSnapshot& raw) noexcept {
    PublishedHud h{};
    h.frame   = hud_frame_;
    h.player  = player;
    h.enabled = snap.in_gameplay && snap.hud_enabled && !snap.main_menu_open &&
                !snap.cutscene_or_loading && !snap.shrine_open;
    h.raw     = raw;
    for (uint8_t s = 0u; s < 3u; ++s) {
        h.slots[s] = {
            snap.slots[s].valid,
            snap.slots[s].soul_core_id,
            snap.slots[s].instance_uid,
            snap.slots[s].reiryoku_cost_int,
        };
    }
    last_hud_ = h;

    auto& w = hud_watch_;
    if (!w.id) {
        return;
    }
    const bool continuity_lost =
        !h.enabled || h.player != w.player || !h.raw.valid ||
        !h.raw.source.SameAs(w.source) || h.raw.max != w.max ||
        (w.slot < 3u && (!h.slots[w.slot].valid ||
                         h.slots[w.slot].core != w.core ||
                         h.slots[w.slot].uid != w.uid));
    if (continuity_lost) {
        FinishCostReceipt("lost");
        w = {};
        return;
    }
    if (h.raw.current > w.peak) {
        w.peak = h.raw.current;
    }
    if (!w.settled && w.age60 + 1e-4 >= static_cast<double>(kMaxPendingSpawnFrames)) {
        FinishCostReceipt("settled", true);
        w.settled = true;
        w = {};
    }
}

void ProxyMorphController::LogLifecycleEvent(const char* fmt, ...) noexcept {
    if (!log_fn_) {
        return;
    }
    char buf[512];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n > 0) {
        log_fn_(buf);
    }
}

void ProxyMorphController::LogMorphEvent(const char* fmt, ...) noexcept {
    if (!log_fn_) {
        return;
    }
    // Always log the first LogFirstNMorphs events even when EnableDebugLog=0;
    // when EnableDebugLog=1, log without cap.
    if (!cfg_.enable_debug_log) {
        if (cfg_.log_first_n_morphs == 0u || logged_morph_events_ >= cfg_.log_first_n_morphs) {
            return;
        }
    }
    char buf[512];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n > 0) {
        ++logged_morph_events_;
        log_fn_(buf);
    }
}

float ProxyMorphController::WrapAngleRad(float angle_rad) noexcept {
    if (!std::isfinite(angle_rad)) {
        return 0.0f;
    }
    float a = std::fmod(angle_rad + kPi, kTwoPi);
    if (a < 0.0f) {
        a += kTwoPi;
    }
    return a - kPi;
}

float ProxyMorphController::ComputeYawToTargetRad(float dx, float dz) noexcept {
    if (!std::isfinite(dx) || !std::isfinite(dz) || (dx * dx + dz * dz) < 1e-6f) {
        return 0.0f;
    }
    return std::atan2(dx, dz);
}

LockOnTargetInfo ProxyMorphController::QueryValidLockOnTarget(
    const MorphEngineApi& api,
    void*                 player_actor,
    void*                 ignore_char,
    const Vec4&           origin_pos,
    float                 max_distance_cm) noexcept {
    LockOnTargetInfo info{};
    (void)SehQueryLockOnTarget(&api, player_actor, ignore_char, &origin_pos, max_distance_cm, &info);
    return info;
}

void ProxyMorphController::StartPlayerDissolveFade(
    const MorphEngineApi& api,
    void*                 player_actor,
    float                 target_opacity_0_to_1,
    float                 duration_frames_60) noexcept {
    SehStartPlayerDissolve(&api, player_actor, target_opacity_0_to_1, duration_frames_60);
}

CancelKiPulseResult ProxyMorphController::CancelActionWithNativeKiPulse(
    const MorphEngineApi& api,
    void*                 player_actor,
    bool                  force_neutral_idle) noexcept {
    CancelKiPulseResult res{};
    SehCancelActionWithKiPulse(&api, player_actor, force_neutral_idle, &res);
    return res;
}

bool ProxyMorphController::IsPlayerBeingGrabbed(void* player_actor) noexcept {
    return SehIsPlayerBeingGrabbed(player_actor);
}

bool ProxyMorphController::IsPlayerBeingGrabbed(const MorphEngineApi& api, void* player_actor) noexcept {
    if (api.fn_is_player_grabbed_override != nullptr) {
        return api.fn_is_player_grabbed_override(player_actor);
    }
    return SehIsPlayerBeingGrabbed(player_actor);
}

bool ProxyMorphController::IsVanillaItemOrSealCastActive(void* player_actor) noexcept {
    return SehIsVanillaItemOrSealCastActive(player_actor);
}

CombatStyle ProxyMorphController::ReadPlayerCombatStyle(void* player_actor) noexcept {
    return (SehReadPlayerStyle(player_actor) != 0) ? CombatStyle::Ninja : CombatStyle::Samurai;
}

void ProxyMorphController::ClearPendingVanillaItemAndSummon(
    const MorphEngineApi& api,
    void*                 player_actor) noexcept {
    SehClearPendingVanillaItemAndSummon(&api, player_actor);
}

void ProxyMorphController::EraseLingeringModVfx(
    const MorphEngineApi& api,
    void*                 player_actor) noexcept {
    SehEraseLingeringModVfx(&api, player_actor);
}

bool ProxyMorphController::PlayRawKiPulseVfx(
    const MorphEngineApi& api,
    void*                 player_actor,
    bool                  is_perfect) noexcept {
    return SehPlayRawKiPulseVfx(&api, player_actor, is_perfect);
}

bool ProxyMorphController::SpawnGlobalRawEffect(
    const MorphEngineApi& api,
    void*                 actor,
    uint32_t              raw_effect_id,
    uint32_t*             out_handle,
    uint32_t              bone_id,
    float                 scale) noexcept {
    return SehSpawnGlobalRawEffect(&api, actor, raw_effect_id, out_handle, bone_id, scale);
}

bool ProxyMorphController::SpawnGlobalRawEffectWorld(
    const MorphEngineApi& api,
    uint32_t              raw_effect_id,
    const Vec4&           world_pos,
    uint32_t*             out_handle,
    float                 scale,
    void*                 fallback_actor) noexcept {
    if (api.fn_effect_mgr_spawn_internal != nullptr) {
        return SehSpawnGlobalRawEffectWorld(&api, raw_effect_id, &world_pos, out_handle, scale);
    }
    if (fallback_actor != nullptr) {
        return SpawnGlobalRawEffect(api, fallback_actor, raw_effect_id, out_handle, kBoneFloor, scale);
    }
    if (out_handle) {
        *out_handle = 0u;
    }
    return false;
}

bool ProxyMorphController::StopGlobalRawEffect(
    const MorphEngineApi& api,
    uint32_t              handle,
    float                 fade_frames) noexcept {
    return SehStopGlobalRawEffect(&api, handle, fade_frames);
}

void ProxyMorphController::ApplyPlayerVisualHide(
    const MorphEngineApi& api,
    void*                 player_actor,
    bool                  hide) noexcept {
    SehApplyPlayerVisualHide(&api, player_actor, hide);
}

Vec4 ProxyMorphController::ComputeCollisionSafePosition(
    const MorphEngineApi& api,
    const Vec4&           last_safe_pos,
    const Vec4&           child_pos,
    bool*                 out_clamped_wall,
    bool*                 out_rejected_cliff,
    bool*                 out_rejected_dead) noexcept {
    if (out_clamped_wall)   *out_clamped_wall   = false;
    if (out_rejected_cliff) *out_rejected_cliff = false;
    if (out_rejected_dead)  *out_rejected_dead  = false;

    alignas(16) Vec4 cand = child_pos;
    cand.w = 1.0f;

    // Layer 1: Chest-height horizontal Wall Sweep (mask = 0x6017, Y + 80cm, clamp 35cm back)
    const float dx = child_pos.x - last_safe_pos.x;
    const float dz = child_pos.z - last_safe_pos.z;
    const float horiz_sq = dx * dx + dz * dz;
    if (horiz_sq > 1.0f) {
        const float horiz_len = std::sqrt(horiz_sq);
        const float dir_x = dx / horiz_len;
        const float dir_z = dz / horiz_len;

        alignas(16) Vec4 wall_start{last_safe_pos.x, last_safe_pos.y + 80.0f, last_safe_pos.z, 1.0f};
        alignas(16) Vec4 wall_end{child_pos.x, child_pos.y + 80.0f, child_pos.z, 1.0f};
        alignas(16) Vec4 hit_pos{};
        alignas(16) Vec4 hit_norm{};

        if (SehStageRaycast(&api, &wall_start, &wall_end, &hit_pos, &hit_norm, kRaycastMaskWallAndStage)) {
            const float hdx = hit_pos.x - last_safe_pos.x;
            const float hdz = hit_pos.z - last_safe_pos.z;
            const float dist_to_hit = std::sqrt(hdx * hdx + hdz * hdz);
            const float allowed = std::max(0.0f, dist_to_hit - 35.0f);
            cand.x = last_safe_pos.x + dir_x * allowed;
            cand.z = last_safe_pos.z + dir_z * allowed;
            if (out_clamped_wall) {
                *out_clamped_wall = true;
            }
        }
    }

    // Layer 2: Downward Floor / Cliff Grounding Probe (mask = 0x40D7, +100cm .. -250cm)
    const bool has_physics = (api.fn_stage_raycast != nullptr) &&
                             (api.p_g_physics_world != nullptr) &&
                             (*api.p_g_physics_world != nullptr);
    if (has_physics) {
        alignas(16) Vec4 floor_start{cand.x, cand.y + 100.0f, cand.z, 1.0f};
        alignas(16) Vec4 floor_end{cand.x, cand.y - 250.0f, cand.z, 1.0f};
        alignas(16) Vec4 floor_hit{};
        alignas(16) Vec4 floor_norm{};

        if (!SehStageRaycast(&api, &floor_start, &floor_end, &floor_hit, &floor_norm, kRaycastMaskFloorAndGround)) {
            // No floor under candidate -> cliff edge! Refuse XZ advance.
            if (out_rejected_cliff) {
                *out_rejected_cliff = true;
            }
            return last_safe_pos;
        }
        if (std::fabs(floor_hit.y - last_safe_pos.y) > 180.0f) {
            // Extreme vertical step (>180cm ceiling snap or pit) -> refuse advance.
            if (out_rejected_cliff) {
                *out_rejected_cliff = true;
            }
            return last_safe_pos;
        }
        cand.y = floor_hit.y;
    }

    // Layer 3: Stage DeadArea / Kill-Box Check (0x0031DDF0)
    if (SehIsInDeadArea(&api, &cand)) {
        if (out_rejected_dead) {
            *out_rejected_dead = true;
        }
        return last_safe_pos;
    }

    return cand;
}

WatchdogReason ProxyMorphController::EvaluateWatchdogGuards(
    const MorphEngineApi& api,
    void*                 current_player) const noexcept {
    return SehEvaluateGuards(&api, current_player, state_ != MorphState::Idle, morph_player_);
}

void ProxyMorphController::OnGameMainTickMidHook(
    SafetyHookContext&    ctx,
    const MorphEngineApi& api,
    InputAimGateway&      input_gw) noexcept {
    uint32_t frame_state = 0u;
    if (!SehReadFrameState(ctx.rsi, &frame_state)) {
        frame_state = 0u;
    }
    const float delta_frames_60 = ctx.xmm6.f32[0];
    TickFrame(api, input_gw, frame_state, delta_frames_60);
}

void ProxyMorphController::TickFrame(
    const MorphEngineApi& api,
    InputAimGateway&      input_gw,
    uint32_t              frame_state,
    float                 delta_frames_60) noexcept {
    burst_arrival_ = {}; // Proxy tick precedes the burst controller each gameplay update.
    if (!cfg_.enable_yokai_morph && state_ == MorphState::Idle) {
        input_gw.ClearQueuedYokaiSlot();
        pending_cast_slot_ = -1;
        pending_cast_wait_frames_ = 0u;
        return;
    }
    void* player = SehGetLocalPlayer(&api);

    // Step 1: Evaluate all 7 Hard-Reset Watchdog Guards unconditionally (even when paused/loading/menus)
    const WatchdogReason guard = EvaluateWatchdogGuards(api, player);
    if (!has_logged_guard_ || guard != last_logged_guard_) {
        const WatchdogReason prev = last_logged_guard_;
        last_logged_guard_ = guard;
        const bool was_init = has_logged_guard_;
        has_logged_guard_ = true;
        if (cfg_.enable_debug_log || logged_guard_changes_ < 12u) {
            ++logged_guard_changes_;
            LogLifecycleEvent(
                "[WATCHDOG] %s -> %s (frame_state=%u player=0x%llX)",
                was_init ? WatchdogReasonToString(prev) : "Init",
                WatchdogReasonToString(guard),
                frame_state,
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(player)));
        }
    }
    if (guard != WatchdogReason::None) {
        StopHudWatch("stopped");
        const bool skip_writes =
            (guard == WatchdogReason::LoadingOrStageUnload) ||
            (guard == WatchdogReason::PlayerNullOrChanged);
        if (state_ != MorphState::Idle) {
            ExitMorph(api, WatchdogToExitReason(guard), skip_writes);
        } else if (!skip_writes && player) {
            EraseLingeringModVfx(api, player);
        }
        FlushFadingChild(api, player, skip_writes);
        FlushAllDeferredDespawns(api, player, skip_writes);
        stuck_summon_mgr_frames_ = 0u;
        watchdog_consecutive_failures_ = 0u;
        orphan_summon_120_frames_ = 0u;
        if (guard == WatchdogReason::LoadingOrStageUnload ||
            guard == WatchdogReason::PlayerNullOrChanged) {
            summon_mgr_.ResetTracking(api.summon, /*unload_assets=*/true);
            last_seen_player_ = nullptr;
            preload_poll_counter_ = 0u;
            has_logged_slots_ = false;
        }
        pending_cast_slot_ = -1;
        pending_cast_wait_frames_ = 0u;
        input_gw.ClearQueuedYokaiSlot();
        input_gw.ClearEarlyCancelRequested();
        return;
    }

    // Step 2: Sync ref-counted background preloads for Yang1/Yang2/Yin1 (+ INI overrides)
    const bool player_changed = (player != last_seen_player_);
    if (player_changed) {
        last_seen_player_ = player;
        preload_poll_counter_ = 0u;
        has_logged_slots_ = false;
    }
    if (catalog_ && (player_changed || (preload_poll_counter_++ % 15u) == 0u)) {
        summon_mgr_.SyncEquippedPreloads(api.summon, player, cfg_, *catalog_, loadout_, owned_inv_);
        if (log_fn_) {
            const uint8_t slot_limit = (cfg_.use_legacy_v2_keybinds && cfg_.enable_slot4_lt_a) ? 4u : 3u;
            uint32_t cur_cores[4]{};
            ResolvedSlotCore resolved_slots[4]{};
            bool changed = !has_logged_slots_;
            for (uint8_t s = 0; s < slot_limit; ++s) {
                resolved_slots[s] = summon_mgr_.ResolveSlotCore(api.summon, player, s, cfg_, *catalog_, loadout_, owned_inv_);
                cur_cores[s] = resolved_slots[s].valid ? resolved_slots[s].soul_core_id : 0u;
                if (cur_cores[s] != last_logged_slot_cores_[s]) {
                    changed = true;
                }
            }
            if (changed) {
                has_logged_slots_ = true;
                for (int s = 0; s < 4; ++s) {
                    last_logged_slot_cores_[s] = cur_cores[s];
                }
                const auto rsnap = SummonReiryokuManager::ReadReiryoku(api.summon, player);
                LogLifecycleEvent(
                    "[PRELOAD] S0=%u(%s,0x%X) S1=%u(%s,0x%X) S2=%u(%s,0x%X) | Reiryoku=%.1f/%.1f",
                    resolved_slots[0].soul_core_id,
                    resolved_slots[0].valid ? resolved_slots[0].config.name_en.c_str() : "empty",
                    resolved_slots[0].summon_chara_id,
                    resolved_slots[1].soul_core_id,
                    resolved_slots[1].valid ? resolved_slots[1].config.name_en.c_str() : "empty",
                    resolved_slots[1].summon_chara_id,
                    resolved_slots[2].soul_core_id,
                    resolved_slots[2].valid ? resolved_slots[2].config.name_en.c_str() : "empty",
                    resolved_slots[2].summon_chara_id,
                    rsnap.valid ? rsnap.current : -1.0f,
                    rsnap.valid ? rsnap.max : -1.0f);
            }
        }
    }

    // Only advance combat morph/summon state during active gameplay frames
    if (frame_state != 1u) {
        StopHudWatch("stopped");
        return;
    }

    const float df_hud = (delta_frames_60 > 0.0f && delta_frames_60 < 15.0f) ? delta_frames_60 : 1.0f;
    if (hud_watch_.id) {
        if (!last_hud_.player || last_hud_.frame != hud_frame_) {
            FinishCostReceipt("no_publication");
            hud_watch_ = {};
        } else {
            ++hud_watch_.ticks;
            hud_watch_.age60 += static_cast<double>(df_hud);
        }
    }
    ++hud_frame_;

    if (!logged_first_active_tick_) {
        logged_first_active_tick_ = true;
        LogLifecycleEvent(
            "[LIVE] GameMainTick active gameplay loop running (player=0x%llX dt60=%.2f)",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(player)),
            delta_frames_60);
    }

    const float dt_sec = (delta_frames_60 > 0.0f && delta_frames_60 < 15.0f)
                             ? (delta_frames_60 / 60.0f)
                             : 0.0f;

    for (float& ft : slot_flash_timers_) {
        if (ft > 0.0f) {
            ft = std::max(0.0f, ft - (dt_sec > 0.0f ? dt_sec : (1.0f / 60.0f)));
        }
    }
    if (stat_scaler_ != nullptr) {
        stat_scaler_->TickCastWindow();
    }

    // Step 2b: Advance projectile-safe deferred despawn timers first, then overlapping Yokai smoke dissolve-out timer
    TickDeferredDespawns(api, player);
    if (fading_child_slot_ < 4u) {
        if (fading_child_frames_left_ > 0u) {
            --fading_child_frames_left_;
        }
        if (fading_child_frames_left_ == 0u) {
            if (fading_child_proj_grace_frames_ > 0u && !fading_child_block_shots_) {
                PromoteFadingToDeferred(api, player);
            } else {
                FlushFadingChild(api, player, /*skip_actor_writes=*/false);
            }
        }
    }

    // Step 3: Advance Active / Pending Proxy-Morph BEFORE calling UpdateChildSummons
    //         so we capture final position & +0x8A4==2 cleanly before despawn!
    // v4.1 Bug 3B: NEVER hard-hide player during PendingSpawn (before child_char != nullptr)!
    // Track dissolve elapsed frames, but ONLY finalize full hide once state_ == ActiveMorph.
    if (state_ == MorphState::PendingSpawn && !player_dissolve_done_) {
        const float df = (delta_frames_60 > 0.0f && delta_frames_60 < 15.0f) ? delta_frames_60 : 1.0f;
        player_dissolve_elapsed_frames_ += df;
    } else if (state_ == MorphState::ActiveMorph && !player_dissolve_done_) {
        const float df = (delta_frames_60 > 0.0f && delta_frames_60 < 15.0f) ? delta_frames_60 : 1.0f;
        const float enter_fade_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 2.0f);
        player_dissolve_elapsed_frames_ += df;
        if (player_dissolve_elapsed_frames_ >= enter_fade_frames) {
            player_dissolve_done_ = true;
            player_fully_hidden_.store(true, std::memory_order_release);
            SehSetEquipAllDisp(&api, player, false);
            ApplyPlayerVisualHide(api, player, true);
        }
    }

    // Step 2b+: Reclaim any morph slot that could not be despawned during a skip-writes watchdog exit
    if (orphaned_morph_slot_mask_ != 0u && player != nullptr) {
        for (uint8_t s = 0u; s < 4u; ++s) {
            if ((orphaned_morph_slot_mask_ & static_cast<uint8_t>(1u << s)) != 0u) {
                SummonReiryokuManager::DespawnSlot(api.summon, player, s);
            }
        }
        orphaned_morph_slot_mask_ = 0u;
    }

    // Step 2c: Clean up finished Summon-type ChildSummons in isolated mod slots 0x10..0x13
    // ONCE per active tick BEFORE the Idle branch consumes queued input (protecting active morph slot).
    const uint8_t active_morph_slot =
        (state_ == MorphState::PendingSpawn || state_ == MorphState::ActiveMorph) ? morph_child_slot_ : 0xFFu;
    summon_mgr_.UpdateFinishedSummons(
        api.summon, player, active_morph_slot, fading_child_slot_, ActiveDeferredSlotMask());

    if (state_ != MorphState::Idle) {
        orphan_summon_120_frames_ = 0u;
    }

    if (state_ == MorphState::PendingSpawn) {
        ++pending_frames_;
        elapsed_sec_ += dt_sec;

        ChildSlotInspect info{};
        SehInspectMorphChild(&api, player, morph_child_slot_, &info);

        if (!info.has_entry) {
            ExitMorph(api, MorphExitReason::ChildMissing, false);
        } else if (info.child_char != nullptr) {
            state_ = MorphState::ActiveMorph;
            if (info.has_action_code) {
                RecordMorphTraceAction(api, info.child_char, info.action_code);
            }
            if (pending_frames_ >= 3u && (cfg_.enable_debug_log || logged_stall_warns_ < 20u)) {
                ++logged_stall_warns_;
                LogLifecycleEvent(
                    "[STALL WARN] slow PendingSpawn pending_frames=%u chara=0x%08X childSlot=%u action=0x%04X",
                    pending_frames_,
                    active_core_.summon_chara_id,
                    morph_child_slot_,
                    info.has_action_code ? info.action_code : 0xFFFFu);
            }
            (void)SehEnforcePlayerIdleDuringMorph(&api, player);
            // v4.1 Bug 3B: Child is now live! Finalize player hide (either immediately if dissolve off/done,
            // or finish smooth dissolve from 0.25 -> 0.0 over 1 frame).
            const bool use_dissolve =
                cfg_.enable_dissolve_fade && (cfg_.dissolve_frames > 0u) && (api.fn_model_start_dissolve_fade != nullptr);
            if (!use_dissolve) {
                player_dissolve_done_ = true;
                player_fully_hidden_.store(true, std::memory_order_release);
                SehSetEquipAllDisp(&api, player, false);
                ApplyPlayerVisualHide(api, player, true);
            } else if (!player_dissolve_done_) {
                const float enter_fade_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 2.0f);
                if (player_dissolve_elapsed_frames_ >= enter_fade_frames) {
                    player_dissolve_done_ = true;
                    player_fully_hidden_.store(true, std::memory_order_release);
                    SehSetEquipAllDisp(&api, player, false);
                    ApplyPlayerVisualHide(api, player, true);
                } else {
                    SehStartPlayerDissolve(&api, player, 0.0f, 1.0f);
                }
            }
            // v4.1 Bug 3B: Do NOT force 0x0C52 on frame 0 (SpawnChildObject already passes init_action=0x0C52;
            // forcing 0x0C52 on frame 0 parks mot=-1 router for +1 hesitation tick!). Emergency stall-kick
            // remains active in ActiveMorph ONLY if genuinely stuck in 0x0000 at active_frames_ >= 2!
            if (info.has_action_code && info.action_code != 0x0000u && info.action_code != 0x0001u) {
                saw_child_attack_action_ = true;
            }
            if (info.has_active_flag_ae14 && info.active_flag_ae14 != 0u) {
                saw_child_ae14_active_ = true;
            }
            if (info.has_dissolve_state && info.dissolve_target_244 >= 0.5f) {
                saw_child_dissolve_visible_ = true;
            }
            if (cfg_.enable_dissolve_fade && cfg_.dissolve_frames > 0u && api.fn_model_start_dissolve_fade && !child_dissolve_in_triggered_) {
                child_dissolve_in_triggered_ = true;
                // v4.1 Bug 3B: snap_zero_first=false + crisp 1.0f dissolve-in eliminates invisible 1-beat gap!
                const float child_in_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 1.0f);
                SehStartChildDissolveIn(&api, info.child_char, child_in_frames, /*snap_zero_first=*/false);
            }
            StepActiveMorph(api, input_gw, player, info.child_char, dt_sec);
        } else if (pending_frames_ >= kMaxPendingSpawnFrames) {
            ExitMorph(api, MorphExitReason::PendingSpawnTimeout, false);
        } else {
            if (input_gw.ConsumeEarlyCancelRequested()) {
                input_gw.ClearPendingCancelReplay();
            }
            (void)SehEnforcePlayerIdleDuringMorph(&api, player);
        }
    } else if (state_ == MorphState::ActiveMorph) {
        if (dt_sec > 0.0f) {
            ++active_frames_;
            active_frames_60_ += static_cast<double>(delta_frames_60);
            elapsed_sec_ += dt_sec;
        }

        if (elapsed_sec_ >= cfg_.morph_timeout_sec) {
            ExitMorph(api, MorphExitReason::Timeout, false);
        } else {
            ChildSlotInspect info{};
            SehInspectMorphChild(&api, player, morph_child_slot_, &info);
            if (!info.has_entry || info.child_char == nullptr) {
                ExitMorph(api, MorphExitReason::ChildMissing, false);
            } else if (info.lifecycle_8a4 == 2u) {
                ExitMorph(api, MorphExitReason::NaturalEnd, false);
            } else {
                // Override slow 30-frame vanilla summon fade-in (0x0042F540) if it kicked in on active frame 1..3
                if (cfg_.enable_dissolve_fade && cfg_.dissolve_frames > 0u && api.fn_model_start_dissolve_fade &&
                    active_frames_ <= 3u && info.has_dissolve_state && info.dissolve_target_244 >= 0.99f) {
                    const float child_in_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 1.0f);
                    if (info.dissolve_duration_250 > (child_in_frames + 1.0f)) {
                        SehStartChildDissolveIn(&api, info.child_char, child_in_frames, /*snap_zero_first=*/false);
                    }
                }

                // Track child FSM / lifecycle state transitions for Fast Post-Attack Auto-Unmorph
                if (info.has_action_code) {
                    RecordMorphTraceAction(api, info.child_char, info.action_code);
                }
                if (info.has_action_code && info.action_code != 0x0000u && info.action_code != 0x0001u) {
                    saw_child_attack_action_ = true;
                } else if (info.has_action_code && info.action_code == 0x0000u &&
                           !saw_child_attack_action_ && active_frames_ >= 2u && active_frames_ <= 4u) {
                    if (active_core_.usable && !child_stall_kick_sent_) {
                        child_stall_kick_sent_ = true;
                        (void)SehForceChildAction(&api, info.child_char, 0x0C52u);
                        if (cfg_.enable_debug_log || logged_stall_warns_ < 20u) {
                            ++logged_stall_warns_;
                            LogLifecycleEvent(
                                "[STALL KICK] core=%u(%s) child idle (0x0000) on active_f=%u -> forced 0x0C52 (slot=%u)",
                                active_core_.soul_core_id,
                                active_core_.name_en.c_str(),
                                active_frames_,
                                morph_child_slot_);
                        }
                    } else if (active_frames_ == 3u && (cfg_.enable_debug_log || logged_stall_warns_ < 20u)) {
                        ++logged_stall_warns_;
                        LogLifecycleEvent(
                            "[STALL WARN] child still in 0x0000 on active_f=%u chara=0x%08X slot=%u",
                            active_frames_,
                            active_core_.summon_chara_id,
                            morph_child_slot_);
                    }
                }
                if (info.has_active_flag_ae14 && info.active_flag_ae14 != 0u) {
                    saw_child_ae14_active_ = true;
                }
                if (info.has_dissolve_state && info.dissolve_target_244 >= 0.5f) {
                    saw_child_dissolve_visible_ = true;
                }

                bool fast_auto_end = false;
                // Normalize 60Hz-calibrated morph frame thresholds using exact double sum of engine delta_frames_60
                // so Soul Cores (e.g. Ippon-Datara 66f = 1.10s) match 60 FPS bit-identically and never dissolve early at >60 FPS.
                const double active_f60 = active_frames_60_;
                if (cfg_.enable_fast_auto_unmorph) {
                    const double min_f60 = static_cast<double>(cfg_.fast_auto_unmorph_min_frames);
                    if (saw_child_attack_action_ && active_f60 >= min_f60 &&
                        info.has_action_code && (info.action_code == 0x0000u || info.action_code == 0x0001u)) {
                        fast_auto_end = true;
                    } else if (saw_child_dissolve_visible_ && active_f60 >= min_f60 &&
                               info.has_dissolve_state && info.dissolve_target_244 <= 0.01f) {
                        fast_auto_end = true;
                    } else if (saw_child_ae14_active_ && active_f60 >= min_f60 &&
                               info.has_active_flag_ae14 && info.active_flag_ae14 == 0u) {
                        fast_auto_end = true;
                    } else if (active_core_.auto_unmorph_frame > 0u &&
                               active_f60 >= static_cast<double>(active_core_.auto_unmorph_frame)) {
                        fast_auto_end = true;
                    }
                }

                if (fast_auto_end) {
                    ExitMorph(api, MorphExitReason::FastAutoUnmorph, false);
                } else {
                    // Nioh 3 Priority Rule: ONLY Style Shift (转心 0x00A8/0x00AA) or Guardian Spirit Skill
                    // (守护灵技能 0x00A4/0x00A5) can cancel an active Yokai Morph (available from frame 4 onward).
                    // Dodge, Ki Pulse, melee, and mid-morph Yokai chains cannot cancel an active Yokai Ability.
                    constexpr double kStyleOrGsCancelMinFrames60 = 4.0;
                    bool exited_early = false;
                    (void)input_gw.ConsumeQueuedYokaiSlot();
                    if (active_f60 >= kStyleOrGsCancelMinFrames60) {
                        if (input_gw.ConsumeEarlyCancelRequested()) {
                            ExitMorph(api, MorphExitReason::EarlyCancel, false, input_gw.LastEarlyCancelKind());
                            exited_early = true;
                        }
                    } else {
                        if (input_gw.ConsumeEarlyCancelRequested()) {
                            input_gw.ClearPendingCancelReplay();
                        }
                    }

                    if (!exited_early) {
                        // Enforce universal 0x0000 ONLY on frames 0..2 to kill any cast-frame Martial Art leak;
                        // from frame 3 onward, allow ActionFSM to settle naturally into Weapon Stance Neutral Idle
                        // (0x61A8 / 0x0002) so live stance switching, Frame-0 GS Skill (0x00A3->0x0C43), and
                        // post-morph 冲A execute cleanly with zero Guard leak and zero pose snap!
                        if (active_frames_ <= 2u) {
                            (void)SehEnforcePlayerIdleDuringMorph(&api, player);
                        }
                        StepActiveMorph(api, input_gw, player, info.child_char, dt_sec);
                    }
                }
            }
        }
    } else {
        // State == Idle: optional 10-frame watchdog for stuck vanilla SummonMgr.state == 1/2
        if (cfg_.enable_vanilla_seal_watchdog && SehIsVanillaSummonMgrStuckOutsideItemCast(&api, player)) {
            if (++stuck_summon_mgr_frames_ >= 10u) {
                if (watchdog_consecutive_failures_ < 3u) {
                    ClearPendingVanillaItemAndSummon(api, player);
                    stuck_summon_mgr_frames_ = 0u;
                    ++total_stuck_summon_mgr_recoveries_;
                    LogLifecycleEvent("[WATCHDOG] Recovered stuck vanilla SummonMgr/PendingItem after 10f idle");
                    if (SehIsVanillaSummonMgrStuckOutsideItemCast(&api, player)) {
                        ++watchdog_consecutive_failures_;
                        if (watchdog_consecutive_failures_ >= 3u) {
                            LogLifecycleEvent("[WATCHDOG] Backing off after 3 failed recovery attempts");
                        }
                    } else {
                        watchdog_consecutive_failures_ = 0u;
                    }
                } else {
                    stuck_summon_mgr_frames_ = 0u;
                }
            }
        } else {
            stuck_summon_mgr_frames_ = 0u;
            watchdog_consecutive_failures_ = 0u;
        }

        // Always-on zero-false-positive orphan SummonMgr +0x120 deadlock self-healing (30f debounce)
        SummonMgrSnapshot sm_snap{};
        if (SehReadSummonMgrSnapshot(player, &sm_snap) && sm_snap.valid) {
            bool vanilla_ok = false;
            bool any_vanilla_child = false;
            if (sm_snap.state == 3u) {
                any_vanilla_child = SummonReiryokuManager::HasAnyActiveVanillaChildSlot(
                    api.summon, player, &vanilla_ok);
            }
            const OrphanSummonMgrDeadlock deadlock = EvaluateOrphanSummonMgrDeadlock(
                sm_snap.cast_active,
                sm_snap.pending_item_9b0,
                sm_snap.state,
                sm_snap.pending_120,
                sm_snap.used_124,
                vanilla_ok,
                any_vanilla_child);
            if (deadlock != OrphanSummonMgrDeadlock::None) {
                if (++orphan_summon_120_frames_ >= 30u) {
                    (void)SehRecoverOrphanSummonMgrDeadlock(&api, player, deadlock);
                    orphan_summon_120_frames_ = 0u;
                    ++total_orphan_seal_recoveries_;
                    LogLifecycleEvent(
                        "[SEAL RECOVERY] Cleared orphaned SummonMgr +0x120 deadlock (kind=%u, state=%u, total=%llu)",
                        static_cast<unsigned>(deadlock),
                        static_cast<unsigned>(sm_snap.state),
                        static_cast<unsigned long long>(total_orphan_seal_recoveries_));
                }
            } else {
                orphan_summon_120_frames_ = 0u;
            }
        } else {
            orphan_summon_120_frames_ = 0u;
        }

        // State == Idle: check for new Yokai Ability trigger (LT + X/Y/B(/A)) or pending asset retry
        input_gw.ClearEarlyCancelRequested();
        if (IsPlayerBeingGrabbed(api, player)) {
            if (const auto dropped_slot = input_gw.ConsumeQueuedYokaiSlot(); dropped_slot.has_value()) {
                LogMorphEvent(
                    "[GRAB GUARD] Dropped queued Yokai slot %u while grabbed",
                    static_cast<unsigned>(*dropped_slot));
            }
        } else if (const auto req_slot = input_gw.ConsumeQueuedYokaiSlot(); req_slot.has_value()) {
            pending_cast_slot_ = -1;
            pending_cast_wait_frames_ = 0u;
            (void)TryDispatchYokaiSlot(api, player, *req_slot, /*is_chain_from_active_morph=*/false);
        } else if (pending_cast_slot_ >= 0) {
            const uint8_t retry_slot = static_cast<uint8_t>(pending_cast_slot_);
            if (++pending_cast_wait_frames_ <= 30u) {
                if (TryDispatchYokaiSlot(api, player, retry_slot, /*is_chain_from_active_morph=*/false)) {
                    pending_cast_slot_ = -1;
                    pending_cast_wait_frames_ = 0u;
                }
            } else {
                LogMorphEvent("[CAST TIMEOUT] slot=%u asset failed to finish loading within 30f", retry_slot);
                pending_cast_slot_ = -1;
                pending_cast_wait_frames_ = 0u;
            }
        }
    }
}

bool ProxyMorphController::TryDispatchYokaiSlot(
    const MorphEngineApi& api,
    void*                 player_actor,
    uint8_t               slot_idx,
    bool                  is_chain_from_active_morph) noexcept {
    if (!cfg_.enable_yokai_morph || !catalog_ || !player_actor || slot_idx >= 4u) {
        return false;
    }

    if (IsPlayerBeingGrabbed(api, player_actor)) {
        LogMorphEvent(
            "[GRAB GUARD] Blocked Yokai dispatch (slot=%u) while grabbed",
            static_cast<unsigned>(slot_idx));
        return false;
    }

    const ResolvedSlotCore resolved =
        summon_mgr_.ResolveSlotCore(api.summon, player_actor, slot_idx, cfg_, *catalog_, loadout_, owned_inv_);
    if (!resolved.valid || !resolved.config.usable || resolved.summon_chara_id == 0u) {
        LogMorphEvent("[CAST DENY] slot=%u empty or unusable core", slot_idx);
        return false;
    }

    if (resolved.config.mode == CoreMode::Morph) {
        const uint8_t exclude_slot =
            (state_ == MorphState::PendingSpawn || state_ == MorphState::ActiveMorph) ? morph_child_slot_ : 0xFFu;
        uint8_t active_summon_slot = 0xFFu;
        if (summon_mgr_.HasActiveYokaiChild(
                api.summon,
                player_actor,
                exclude_slot,
                &active_summon_slot,
                fading_child_slot_,
                ActiveDeferredSlotMask())) {
            LogMorphEvent(
                "[SUMMON MUTEX] Blocked Morph (slot=%u) while summon child slot=%u is active",
                static_cast<unsigned>(slot_idx),
                static_cast<unsigned>(active_summon_slot));
            return false;
        }
    }

    ReiryokuSnapshot gauge{};
    const auto initial_snap = SummonReiryokuManager::ReadReiryoku(api.summon, player_actor);
    if (!initial_snap.valid || initial_snap.max <= 0.0f) {
        LogMorphEvent(
            "[CAST DENY] slot=%u core=%u Reiryoku unreadable (valid=%d max=%.1f)",
            slot_idx,
            resolved.soul_core_id,
            initial_snap.valid ? 1 : 0,
            initial_snap.max);
        return false;
    }
    // RC2's disabled path historically uses the unrounded, scaled amount.
    const bool match = cfg_.yokai_match_native_cost;
    const auto price = QuoteYokaiCast(
        YokaiOrbLabel(resolved.config.reiryoku_cost, cfg_.reiryoku_cost_scale), match);
    const float cost = match ? price.raw : ComputeEffectiveReiryokuCost(resolved.config, cfg_.reiryoku_cost_scale);
    if (!SummonReiryokuManager::CanAffordReiryoku(api.summon, player_actor, cost, &gauge) ||
        (match && (!(gauge.current >= cost) || (cost > 0.f && !api.summon.fn_sub_reiryoku)))) {
        LogMorphEvent(
            "[CAST DENY] slot=%u core=%u(%s) low Reiryoku %.1f < %.1f",
            slot_idx,
            resolved.soul_core_id,
            resolved.config.name_en.c_str(),
            gauge.current,
            cost);
        return false;
    }

    // Must verify asset loaded BEFORE canceling action or deducting Reiryoku!
    if (!summon_mgr_.IsAssetReadyOrRequest(api.summon, resolved.summon_chara_id)) {
        if (!is_chain_from_active_morph && pending_cast_slot_ < 0) {
            pending_cast_slot_ = static_cast<int8_t>(slot_idx);
            pending_cast_wait_frames_ = 0u;
            if (cfg_.enable_debug_log || logged_stall_warns_ < 20u) {
                ++logged_stall_warns_;
                LogLifecycleEvent(
                    "[CAST WAIT] slot=%u core=%u(%s) chara=0x%08X asset loading, auto-retrying up to 30f",
                    slot_idx,
                    resolved.soul_core_id,
                    resolved.config.name_en.c_str(),
                    resolved.summon_chara_id);
            }
        }
        return false;
    }

    // If chaining from an active morph, exit the old morph FIRST (despawns old slot cleanly)
    if (is_chain_from_active_morph && state_ != MorphState::Idle) {
        ExitMorph(api, MorphExitReason::ChainYokai, false);
    }
    // Promote projectile-safe fading child to deferred despawn (preserving in-flight shots!) or flush EarlyCancel fade.
    const uint8_t prev_fading_slot = fading_child_slot_;
    if (fading_child_slot_ < 4u && fading_child_proj_grace_frames_ > 0u && !fading_child_block_shots_) {
        PromoteFadingToDeferred(api, player_actor);
    } else {
        FlushFadingChild(api, player_actor, /*skip_actor_writes=*/false);
    }

    // A new summon may affect the balance even before its own debit.
    // End the previous receipt comparison but keep last_hud_ for this quote.
    FinishCostReceipt("next_cast");
    hud_watch_ = {};
    const long long prior_hud_price = PublishedPrice(player_actor, slot_idx, resolved, initial_snap);

    // Execute Nioh 2-authentic Action Cancel + Simultaneous Native Ki Pulse!
    const CancelKiPulseResult cancel_res = CancelActionWithNativeKiPulse(api, player_actor);

    // Preserve the unmodified RC2 path when the option is not selected.
    ReiryokuSnapshot legacy_before{};
    ReiryokuSnapshot legacy_after{};
    bool legacy_debited = false;
    if (!match) {
        legacy_before = gauge;
        if (!SummonReiryokuManager::DeductReiryoku(api.summon, player_actor, cost)) {
            LogMorphEvent("[CAST FAIL] slot=%u core=%u DeductReiryoku failed", slot_idx, resolved.soul_core_id);
            return false;
        }
        legacy_debited = true;
        if (CanLogCostReceipt()) {
            legacy_after = SummonReiryokuManager::ReadReiryoku(api.summon, player_actor);
        }
    }

    // Phase-1 v2.0.0 Lock-On Auto-Snap: orient player & spawnMat toward locked-on enemy within max distance
    bool  snap_override_yaw = false;
    float snap_yaw_rad      = 0.0f;
    void* snapped_target    = nullptr;
    alignas(16) Vec4 cast_origin{};
    const bool has_cast_origin = SehReadVec4(player_actor, 0x110, &cast_origin);
    if (cfg_.enable_lock_on_snap && has_cast_origin) {
        const LockOnTargetInfo lock = QueryValidLockOnTarget(
            api,
            player_actor,
            nullptr,
            cast_origin,
            cfg_.lock_on_max_distance_cm);
        if (lock.valid) {
            snap_override_yaw = true;
            snap_yaw_rad      = lock.yaw_rad;
            snapped_target    = lock.target;
            SehSetCharPosAndYaw(&api, player_actor, nullptr, /*set_yaw=*/true, lock.yaw_rad * kRadToDeg);
        }
    }

    // v4.0 Yang-Slot-0 Isolation: arm this Soul Core's ItemInstance* BEFORE spawning child summon
    // so OnmyoBox_CalcStat_AfterSlot0_1AB3C44 injects the exact cast core (works even if Yang Slot 0 is empty!).
    if (stat_scaler_ != nullptr && (resolved.has_raw_item_bytes || resolved.live_item_ptr != nullptr)) {
        stat_scaler_->ArmActiveCastItemInstance(
            resolved.live_item_ptr,
            resolved.has_raw_item_bytes ? resolved.raw_item_bytes : nullptr,
            30u);
    }

    // Direct ChildSummon spawn (zero seal stock consumed, zero shortcut required, round-robin avoiding flushed slot)
    const SpawnSummonResult spawn_res = summon_mgr_.SpawnDirectChildSummon(
        api.summon,
        player_actor,
        resolved.summon_chara_id,
        0xFFu,
        snap_override_yaw,
        snap_yaw_rad,
        prev_fading_slot);
    if (spawn_res.despawned_slot < 4u) {
        ClearDeferredDespawnTrackingOnly(spawn_res.despawned_slot);
    }
    if (spawn_res.status != SpawnSummonStatus::Success) {
        if (stat_scaler_ != nullptr) {
            stat_scaler_->ClearActiveCastItemInstance();
        }
        LogMorphEvent(
            "[CAST FAIL] slot=%u core=%u chara=0x%08X SpawnDirectChildSummon status=%u",
            slot_idx,
            resolved.soul_core_id,
            resolved.summon_chara_id,
            static_cast<unsigned>(spawn_res.status));
        return false;
    }
    if (spawn_res.slot_0_3 < 4u) {
        ClearDeferredDespawnTrackingOnly(spawn_res.slot_0_3);
    }

    // A failed immediate submission must not consume the opt-in quote. RC2 reports
    // submission, not the later animation, a hit, or any native UI conversion.
    ReiryokuSnapshot receipt_before = legacy_before;
    ReiryokuSnapshot receipt_after  = legacy_after;
    bool             receipt_attempted = legacy_debited;
    ReiryokuDebitStatus receipt_status = ReiryokuDebitStatus::Rejected;
    if (match) {
        ReiryokuSnapshot before{};
        if (!SummonReiryokuManager::CanAffordReiryoku(api.summon, player_actor, cost, &before) ||
            !(before.current >= cost) ||
            !SummonReiryokuManager::DeductReiryoku(api.summon, player_actor, cost)) {
            SummonReiryokuManager::DespawnSlot(api.summon, player_actor, spawn_res.slot_0_3);
            if (stat_scaler_ != nullptr) {
                stat_scaler_->ClearActiveCastItemInstance();
            }
            LogMorphEvent("[J1-P1] slot=%u core=%u payment rejected", slot_idx, resolved.soul_core_id);
            return false;
        }
        const auto after = SummonReiryokuManager::ReadReiryoku(api.summon, player_actor);
        LogLifecycleEvent("[J1-P1] slot=%u core=%u label=%u requested=%.3f before=%.3f after=%.3f read=%d",
                          slot_idx, resolved.soul_core_id, price.ui, cost, before.current, after.current,
                          after.valid ? 1 : 0);
        receipt_before    = before;
        receipt_after     = after;
        receipt_attempted = true;
    }
    if (receipt_attempted && CanLogCostReceipt()) {
        const bool same_gauge = receipt_before.valid && receipt_after.valid &&
                                receipt_before.source.SameAs(receipt_after.source) &&
                                receipt_before.max == receipt_after.max;
        if (cost == 0.0f) {
            receipt_status = ReiryokuDebitStatus::Confirmed;
        } else if (same_gauge && std::fabs((receipt_before.current - receipt_after.current) - cost) <= 1e-3f) {
            receipt_status = ReiryokuDebitStatus::Confirmed;
        } else {
            receipt_status = ReiryokuDebitStatus::Unconfirmed;
        }
        const uint64_t rid = ++cost_receipt_seq_;
        receipt_ = {};
        receipt_.input     = {prior_hud_price, initial_snap.current, initial_snap.max};
        receipt_.prior_hud = prior_hud_price;
        receipt_.ui        = price.ui;
        receipt_.id        = rid;
        receipt_.core      = resolved.soul_core_id;
        receipt_.slot      = slot_idx;
        receipt_.child     = spawn_res.slot_0_3;
        receipt_.request   = cost;
        receipt_.before    = receipt_before.current;
        receipt_.cap       = receipt_before.max;
        receipt_.status    = receipt_status;
        if (same_gauge) {
            hud_watch_ = {
                rid,
                player_actor,
                resolved.instance_uid,
                resolved.soul_core_id,
                slot_idx,
                spawn_res.slot_0_3,
                receipt_before.source,
                receipt_before.max,
                receipt_after.current,
                receipt_after.current,
                0.0,
                0u,
                false,
            };
        } else {
            FinishCostReceipt("unreadable");
        }
    }

    // Register per-child-slot v4.0 2A Soul Core stat damage scaling (anchored to active melee weapon + perks)
    // + Kasha Life Drain flag & HUD flash pulse!
    if (slot_idx < 3u) {
        slot_flash_timers_[slot_idx] = 0.45f;
    }
    if (stat_scaler_ != nullptr) {
        StatScaleMultipliers mults{};
        if (resolved.has_owned_stats) {
            OwnedSoulCoreItem tmp{};
            tmp.soul_core_id       = resolved.soul_core_id;
            tmp.level              = resolved.level;
            tmp.plus_value         = resolved.plus_value;
            tmp.rank               = resolved.rank;
            tmp.rarity             = resolved.rarity;
            tmp.attack             = resolved.attack;
            tmp.defense            = resolved.defense;
            tmp.yad_perk_bonus_pct = resolved.yad_perk_bonus_pct;
            const ActiveMeleeWeaponStats weapon =
                ReadPlayerActiveMeleeWeaponStats(player_actor, api.fn_item_get_level);
            mults = ComputeSoulCoreStatMultipliers(tmp, cfg_, weapon.valid ? &weapon : nullptr);
        }
        stat_scaler_->SetYokaiSlotScaling(
            spawn_res.slot_0_3,
            resolved.soul_core_id,
            resolved.summon_chara_id,
            mults,
            resolved.config.has_kasha_life_drain);
    }

    if (resolved.config.mode == CoreMode::Summon) {
        ++total_summons_cast_;
        if (cfg_.enable_morph_vfx) {
            SehPlayMorphEnterVfx(&api, player_actor);
        }
        if (cfg_.enable_morph_sfx && cfg_.morph_enter_se_id != 0u) {
            SehPlaySe2D(&api, cfg_.morph_enter_se_id);
        }
        LogMorphEvent(
            "[SUMMON] slot=%u core=%u(%s) chara=0x%08X childSlot=%u cost=%.1f kiPulse=%d(perf=%d) lockSnap=%d",
            slot_idx,
            resolved.soul_core_id,
            resolved.config.name_en.c_str(),
            resolved.summon_chara_id,
            spawn_res.slot_0_3,
            cost,
            cancel_res.did_ki_pulse ? 1 : 0,
            cancel_res.was_perfect ? 1 : 0,
            snap_override_yaw ? 1 : 0);
        return true;
    }

    // Morph mode: Enter Proxy-Morph!
    EnterMorph(
        api,
        player_actor,
        spawn_res.slot_0_3,
        resolved.config,
        snapped_target,
        has_cast_origin ? &cast_origin : nullptr,
        snap_yaw_rad);
    LogMorphEvent(
        "[MORPH ENTER] slot=%u core=%u(%s) chara=0x%08X childSlot=%u cost=%.1f kiPulse=%d(perf=%d) steer=%d lockSnap=%d",
        slot_idx,
        resolved.soul_core_id,
        resolved.config.name_en.c_str(),
        resolved.summon_chara_id,
        spawn_res.slot_0_3,
        cost,
        cancel_res.did_ki_pulse ? 1 : 0,
        cancel_res.was_perfect ? 1 : 0,
        resolved.config.allow_steer ? 1 : 0,
        snap_override_yaw ? 1 : 0);
    return true;
}

void ProxyMorphController::EnterMorph(
    const MorphEngineApi& api,
    void*                 player_actor,
    uint8_t               child_slot_0_3,
    const SoulCoreConfig& core_cfg,
    void*                 lock_target,
    const Vec4*           cast_origin,
    float                 lock_yaw_rad) noexcept {
    if (cfg_.enable_morph_vfx) {
        SehPlayMorphEnterVfx(&api, player_actor);
    }
    if (cfg_.enable_morph_sfx && cfg_.morph_enter_se_id != 0u) {
        SehPlaySe2D(&api, cfg_.morph_enter_se_id);
    }

    alignas(16) Vec4 cur_pos{};
    const bool has_cur_pos = SehReadVec4(player_actor, 0x110, &cur_pos);
    if (has_cur_pos) {
        last_safe_pos_[0] = cur_pos.x;
        last_safe_pos_[1] = cur_pos.y;
        last_safe_pos_[2] = cur_pos.z;
        last_safe_pos_[3] = 1.0f;
        if (cfg_.enable_camera_quake && cfg_.camera_quake_scale > 0.0f) {
            SehPlayCameraQuake(&api, kMorphQuakeEnterId, &cur_pos, kMorphQuakeEnterScale * cfg_.camera_quake_scale);
        }
    }

    const bool use_dissolve =
        cfg_.enable_dissolve_fade && (cfg_.dissolve_frames > 0u) && (api.fn_model_start_dissolve_fade != nullptr);
    // v4.1 Bug 3B: Defer full player hide until child_char != nullptr!
    // While in PendingSpawn, clamp dissolve floor to 0.25f so Ippon-Datara NEVER vanishes into an invisible gap.
    player_dissolve_done_           = false;
    player_dissolve_elapsed_frames_ = 0.0f;
    player_fully_hidden_.store(false, std::memory_order_release);
    if (use_dissolve) {
        const float enter_fade_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 2.0f);
        SehStartPlayerDissolve(&api, player_actor, 0.25f, enter_fade_frames);
    }

    morph_player_               = player_actor;
    morph_child_slot_           = child_slot_0_3;
    active_core_                = core_cfg;
    pending_frames_             = 0u;
    active_frames_              = 0u;
    active_frames_60_           = 0.0;
    elapsed_sec_                = 0.0f;
    trace_ac_count_             = 0u;
    trace_last_ac_              = 0xFFFFu;
    trace_blk_hit_start_        = total_blocked_phantom_hits_.load(std::memory_order_relaxed);
    trace_blk_hb_start_         = total_blocked_phantom_hitboxes_.load(std::memory_order_relaxed);
    child_dissolve_in_triggered_ = false;
    saw_child_attack_action_    = false;
    saw_child_ae14_active_      = false;
    saw_child_dissolve_visible_ = false;
    impact_quake_fired_         = false;
    child_stall_kick_sent_      = false;
    morph_lock_target_          = (!core_cfg.allow_steer) ? lock_target : nullptr;
    morph_has_lock_clamp_       = (morph_lock_target_ != nullptr) && (cast_origin != nullptr || has_cur_pos);
    if (cast_origin != nullptr) {
        morph_cast_origin_[0] = cast_origin->x;
        morph_cast_origin_[1] = cast_origin->y;
        morph_cast_origin_[2] = cast_origin->z;
        morph_cast_origin_[3] = 1.0f;
    } else if (has_cur_pos) {
        morph_cast_origin_[0] = cur_pos.x;
        morph_cast_origin_[1] = cur_pos.y;
        morph_cast_origin_[2] = cur_pos.z;
        morph_cast_origin_[3] = 1.0f;
    }
    morph_cast_dir_x_ = std::sin(lock_yaw_rad);
    morph_cast_dir_z_ = std::cos(lock_yaw_rad);
    state_                      = MorphState::PendingSpawn;
    ++total_morphs_started_;

    morph_player_atomic_.store(player_actor, std::memory_order_release);
    morph_active_.store(true, std::memory_order_release);
}

void ProxyMorphController::StepActiveMorph(
    const MorphEngineApi& api,
    InputAimGateway&      input_gw,
    void*                 player_actor,
    void*                 child_char,
    float                 dt_sec) noexcept {
    // 1. Phase-2 Left-Stick Steering (for rolling/charging morph cores with allow_steer == true)
    if (cfg_.enable_morph_steering && active_core_.allow_steer && dt_sec > 0.0f && cfg_.steer_rate_deg_per_sec > 0.0f) {
        const auto raw = input_gw.GetRawSnapshot();
        const int32_t sx = static_cast<int32_t>(raw.lstick_raw_x);
        if (sx > 12 || sx < -12) {
            const float norm_x = std::clamp(static_cast<float>(sx) / 127.0f, -1.0f, 1.0f);
            const float max_step = 0.35f;
            const float delta_yaw = std::clamp(
                -norm_x * (cfg_.steer_rate_deg_per_sec * kDegToRad) * dt_sec,
                -max_step,
                max_step);
            SehAddChildYawDelta(&api, child_char, delta_yaw);
        }
    } else if (cfg_.enable_lock_on_homing && !active_core_.allow_steer &&
               active_core_.homing_frames > 0u &&
               active_frames_60_ <= static_cast<double>(active_core_.homing_frames) &&
               dt_sec > 0.0f && cfg_.lock_on_homing_rate_deg_per_s > 0.0f) {
        // 1b. Phase-1 v2.0.0 Early Soft Homing for non-steerable morphs during frames 0..homing_frames
        alignas(16) Vec4 child_pos_h{};
        float child_yaw_rad = 0.0f;
        if (SehReadVec4(child_char, 0x110, &child_pos_h) && SehGetCharYawRad(&api, child_char, &child_yaw_rad)) {
            const LockOnTargetInfo lock = QueryValidLockOnTarget(
                api,
                player_actor,
                child_char,
                child_pos_h,
                cfg_.lock_on_max_distance_cm);
            if (lock.valid) {
                const float err = WrapAngleRad(lock.yaw_rad - child_yaw_rad);
                const float max_step = std::min(0.50f, (cfg_.lock_on_homing_rate_deg_per_s * kDegToRad) * dt_sec);
                const float step = std::clamp(err, -max_step, max_step);
                if (std::fabs(step) > 1e-4f) {
                    SehAddChildYawDelta(&api, child_char, step);
                }
            }
        }
    }

    // 2. Smart Lock-On Anti-Overshoot Clamp (for non-steerable leaping/lunging morphs like Ippon-Datara):
    //    Prevents root motion from flying past point-blank locked-on enemies while preserving vertical jump arc!
    alignas(16) Vec4 child_pos{};
    const bool has_child_pos = SehReadVec4(child_char, 0x110, &child_pos);
    if (morph_has_lock_clamp_ && morph_lock_target_ != nullptr && has_child_pos) {
        alignas(16) Vec4 target_pos{};
        if (SehReadLiveTargetPos(&api, morph_lock_target_, &target_pos)) {
            const float to_tx = target_pos.x - morph_cast_origin_[0];
            const float to_tz = target_pos.z - morph_cast_origin_[2];
            const float to_len = std::sqrt(to_tx * to_tx + to_tz * to_tz);
            const float ux = (to_len >= 10.0f) ? (to_tx / to_len) : morph_cast_dir_x_;
            const float uz = (to_len >= 10.0f) ? (to_tz / to_len) : morph_cast_dir_z_;
            const float target_proj = to_tx * ux + to_tz * uz;
            const float child_dx    = child_pos.x - morph_cast_origin_[0];
            const float child_dz    = child_pos.z - morph_cast_origin_[2];
            const float child_proj  = child_dx * ux + child_dz * uz;
            // 135cm standoff keeps hammer head (120*1.25=150cm reach) dead-center on target (point-blank leaps vertically!)
            constexpr float kLockOnSlamStandoffCm = 135.0f;
            const float max_proj = std::max(0.0f, target_proj - kLockOnSlamStandoffCm);
            if (child_proj > max_proj) {
                const float excess = child_proj - max_proj;
                if (excess > 0.5f) {
                    child_pos.x -= ux * excess;
                    child_pos.z -= uz * excess;
                    child_pos.w  = 1.0f;
                    SehSetCharPosAndYaw(&api, child_char, &child_pos, /*set_yaw=*/false, 0.0f);
                }
            }
        }
    }

    // 2b. 3-Layer Collision-Safe Position & Yaw Sync (Option B: native GameCamera tracks hidden player!)
    if (active_core_.sync_position && has_child_pos) {
        const alignas(16) Vec4 prev_safe = LastSafePos();
        const alignas(16) Vec4 safe_pos = ComputeCollisionSafePosition(api, prev_safe, child_pos);
        last_safe_pos_[0] = safe_pos.x;
        last_safe_pos_[1] = safe_pos.y;
        last_safe_pos_[2] = safe_pos.z;
        last_safe_pos_[3] = 1.0f;

        float child_yaw_rad = 0.0f;
        const bool has_yaw = SehGetCharYawRad(&api, child_char, &child_yaw_rad);
        SehSetCharPosAndYaw(&api, player_actor, &safe_pos, has_yaw, child_yaw_rad * kRadToDeg);
    }

    // 3. Phase-1 v2.0.0 Heavy Impact Camera_Quake at per-core impact_quake_frame
    if (cfg_.enable_camera_quake && cfg_.camera_quake_scale > 0.0f &&
        !impact_quake_fired_ &&
        active_core_.impact_quake_frame > 0u &&
        active_core_.impact_quake_scale > 0.0f &&
        active_frames_60_ >= static_cast<double>(active_core_.impact_quake_frame)) {
        impact_quake_fired_ = true;
        const alignas(16) Vec4 quake_pos = has_child_pos ? child_pos : LastSafePos();
        SehPlayCameraQuake(
            &api,
            kMorphQuakeImpactId,
            &quake_pos,
            active_core_.impact_quake_scale * cfg_.camera_quake_scale);
    }
}

bool ProxyMorphController::ExitMorphForImmediateCancel(
    const MorphEngineApi& api,
    MorphCancelKind       cancel_kind) noexcept {
    if (state_ == MorphState::Idle) {
        return false;
    }
    ExitMorph(api, MorphExitReason::EarlyCancel, /*skip_actor_writes=*/false, cancel_kind);
    return true;
}

void ProxyMorphController::ExitMorph(
    const MorphEngineApi& api,
    MorphExitReason       reason,
    bool                  skip_actor_writes,
    MorphCancelKind       cancel_kind) noexcept {
    // 1. Disarm atomic hooks FIRST so DR, SuperArmor, GrabBlock, and RenderHide stop immediately!
    morph_active_.store(false, std::memory_order_release);
    player_fully_hidden_.store(false, std::memory_order_release);
    morph_player_atomic_.store(nullptr, std::memory_order_release);

    void* const tracked_player     = morph_player_;
    const uint8_t tracked_slot     = morph_child_slot_;
    const bool was_sync_pos        = active_core_.sync_position;
    const uint16_t saved_proj_grace = active_core_.proj_grace_frames;
    const uint32_t saved_core_id   = active_core_.soul_core_id;
    char           saved_core_name[24]{};
    CopyCoreName24(saved_core_name, active_core_.name_en.c_str());
    const uint32_t saved_active_frames = active_frames_;
    const uint8_t  saved_ac_count      = trace_ac_count_;
    MorphAcStep    saved_ac_seq[8]{};
    for (uint8_t i = 0u; i < saved_ac_count && i < 8u; ++i) {
        saved_ac_seq[i] = trace_ac_seq_[i];
    }
    const uint64_t saved_blk_hit_start = trace_blk_hit_start_;
    const uint64_t saved_blk_hb_start  = trace_blk_hb_start_;
    const bool was_dissolve_done   = player_dissolve_done_;
    const alignas(16) Vec4 saved_safe_pos = LastSafePos();

    state_                      = MorphState::Idle;
    morph_player_               = nullptr;
    morph_child_slot_           = 0xFFu;
    pending_frames_             = 0u;
    active_frames_              = 0u;
    active_frames_60_           = 0.0;
    elapsed_sec_                = 0.0f;
    trace_ac_count_             = 0u;
    trace_last_ac_              = 0xFFFFu;
    player_dissolve_done_       = false;
    player_dissolve_elapsed_frames_ = 0.0f;
    child_dissolve_in_triggered_ = false;
    saw_child_attack_action_    = false;
    saw_child_ae14_active_      = false;
    saw_child_dissolve_visible_ = false;
    impact_quake_fired_         = false;
    child_stall_kick_sent_      = false;
    morph_lock_target_          = nullptr;
    morph_has_lock_clamp_       = false;
    last_exit_reason_           = reason;
    last_cancel_kind_           = cancel_kind;
    last_arrival_vfx_id_        = 0u;
    burst_arrival_              = {};

    LogMorphEvent("[MORPH EXIT] reason=%s cancel=%u slot=%u",
                  MorphExitReasonToString(reason),
                  static_cast<unsigned>(cancel_kind),
                  tracked_slot);

    if (cfg_.enable_debug_log || logged_yokai_traces_ < 200u) {
        ++logged_yokai_traces_;
        char ac_buf[160]{};
        std::size_t pos = 0u;
        for (uint8_t i = 0u; i < saved_ac_count && i < 8u && pos + 24u < sizeof(ac_buf); ++i) {
            const int n = saved_ac_seq[i].has_mot_f
                              ? std::snprintf(
                                    ac_buf + pos,
                                    sizeof(ac_buf) - pos,
                                    "%s%04X@%u(mf=%u)",
                                    (i > 0u) ? "->" : "",
                                    static_cast<unsigned>(saved_ac_seq[i].ac),
                                    static_cast<unsigned>(saved_ac_seq[i].active_f),
                                    static_cast<unsigned>(saved_ac_seq[i].mot_f))
                              : std::snprintf(
                                    ac_buf + pos,
                                    sizeof(ac_buf) - pos,
                                    "%s%04X@%u",
                                    (i > 0u) ? "->" : "",
                                    static_cast<unsigned>(saved_ac_seq[i].ac),
                                    static_cast<unsigned>(saved_ac_seq[i].active_f));
            if (n > 0) {
                pos += static_cast<std::size_t>(n);
            }
        }
        const SlotDamageTelemetry tel =
            (stat_scaler_ && tracked_slot < 4u) ? stat_scaler_->ReadSlotTelemetry(tracked_slot) : SlotDamageTelemetry{};
        const uint64_t blk_hit_now = total_blocked_phantom_hits_.load(std::memory_order_relaxed);
        const uint64_t blk_hb_now  = total_blocked_phantom_hitboxes_.load(std::memory_order_relaxed);
        const uint64_t blk_hit_d   = (blk_hit_now >= saved_blk_hit_start) ? (blk_hit_now - saved_blk_hit_start) : 0u;
        const uint64_t blk_hb_d    = (blk_hb_now >= saved_blk_hb_start) ? (blk_hb_now - saved_blk_hb_start) : 0u;
        const bool is_nat_or_fast =
            (reason == MorphExitReason::FastAutoUnmorph) || (reason == MorphExitReason::NaturalEnd);
        const uint16_t eff_grace = is_nat_or_fast ? saved_proj_grace : 0u;
        LogLifecycleEvent(
            "[YOKAI TRACE] phase=exit core=%u(%s) slot=%u active_f=%u reason=%s ac=[%s] "
            "hits=%llu(shot=%llu) hp=%llu.%llu->%llu.%llu ki=%llu.%llu->%llu.%llu st=%llu.%llu->%llu.%llu "
            "blk_hit=%llu blk_hb=%llu grace=%uf",
            saved_core_id,
            saved_core_name,
            static_cast<unsigned>(tracked_slot),
            saved_active_frames,
            MorphExitReasonToString(reason),
            ac_buf,
            static_cast<unsigned long long>(tel.hits_total),
            static_cast<unsigned long long>(tel.hits_shot),
            static_cast<unsigned long long>(tel.raw_hp_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_hp_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_hp_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_hp_x10 % 10u),
            static_cast<unsigned long long>(tel.raw_ki_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_ki_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_ki_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_ki_x10 % 10u),
            static_cast<unsigned long long>(tel.raw_status_x10 / 10u),
            static_cast<unsigned long long>(tel.raw_status_x10 % 10u),
            static_cast<unsigned long long>(tel.scaled_status_x10 / 10u),
            static_cast<unsigned long long>(tel.scaled_status_x10 % 10u),
            static_cast<unsigned long long>(blk_hit_d),
            static_cast<unsigned long long>(blk_hb_d),
            static_cast<unsigned>(eff_grace));
    }

    if (skip_actor_writes || !tracked_player) {
        if (tracked_slot < 4u) {
            orphaned_morph_slot_mask_ |= static_cast<uint8_t>(1u << tracked_slot);
        }
        return;
    }

    // Verify tracked player is still the live local player before mutating
    if (SehGetLocalPlayer(&api) != tracked_player) {
        if (tracked_slot < 4u) {
            orphaned_morph_slot_mask_ |= static_cast<uint8_t>(1u << tracked_slot);
        }
        return;
    }

    // v4.1 Bug 5: Defensive erasure of any persistent/looping aura IDs on morph exit
    EraseLingeringModVfx(api, tracked_player);

    // Differentiated v4.1 Strictly One-Shot Player Arrival VFX (ZERO persistent/looping arm auras!):
    // - StyleShift -> Samurai (0x184DE) or Ninja (0x184DF) one-shot flash matching destination style
    // - GsSkill / UltGs -> GS Resonance dispel burst 1 (0x183A5, strictly one-shot!)
    // - Burst -> Living Artifact end one-shot flash (0x183E5, strictly one-shot!)
    // - NaturalEnd / FastAutoUnmorph -> Yokai dark mist one-shot burst (0x182DB, strictly one-shot!)
    const bool play_vfx = cfg_.enable_morph_vfx &&
                          reason != MorphExitReason::WatchdogPlayerDead &&
                          reason != MorphExitReason::WatchdogLoading &&
                          reason != MorphExitReason::PluginShutdown;
    const bool burst_return = reason == MorphExitReason::EarlyCancel && cancel_kind == MorphCancelKind::Burst;
    if (play_vfx && !burst_return) {
        if (reason == MorphExitReason::EarlyCancel && cancel_kind == MorphCancelKind::StyleShift) {
            const int32_t cur_style = SehReadPlayerStyle(tracked_player);
            const uint32_t shift_vfx = (cur_style == 0) ? kVfxStyleShiftNinja : kVfxStyleShiftSamurai;
            SehPlayCharPresetVfx(&api, tracked_player, shift_vfx);
            last_arrival_vfx_id_ = shift_vfx;
        } else if (reason == MorphExitReason::EarlyCancel &&
                   (cancel_kind == MorphCancelKind::GsSkill || cancel_kind == MorphCancelKind::UltGs)) {
            SehPlayCharPresetVfx(&api, tracked_player, kVfxGsDispelBurst1);
            last_arrival_vfx_id_ = kVfxGsDispelBurst1;
        } else {
            SehPlayMorphExitVfx(&api, tracked_player);
            last_arrival_vfx_id_ = kMorphVfxBurstA;
        }
    }

    // Final DeadArea safety check + Char_GetLastLandPos fallback rescue
    if (SehIsInDeadArea(&api, &saved_safe_pos)) {
        alignas(16) Vec4 land_fallback{};
        if (SehGetLastLandPos(&api, tracked_player, &land_fallback)) {
            SehSetCharPosAndYaw(&api, tracked_player, &land_fallback, false, 0.0f);
        }
    } else if (was_sync_pos) {
        SehSetCharPosAndYaw(&api, tracked_player, &saved_safe_pos, false, 0.0f);
    }

    // Restore body + all 49 equipment slots + weapon elemental buff VFX immediately
    // (NEVER call ActionFSM_ForceChangeAction(0x0000) here -> zero 1-frame Idle flash on Style Shift / GS cancel!)
    ApplyPlayerVisualHide(api, tracked_player, false);
    SehSetEquipAllDisp(&api, tracked_player, true);

    if (api.fn_model_start_dissolve_fade) {
        const bool is_smooth_unmorph =
            cfg_.enable_dissolve_fade &&
            (cfg_.dissolve_frames > 0u) &&
            (reason == MorphExitReason::NaturalEnd ||
             reason == MorphExitReason::FastAutoUnmorph);
        if (is_smooth_unmorph) {
            const float exit_fade_frames = std::min<float>(static_cast<float>(cfg_.dissolve_frames), 3.0f);
            if (was_dissolve_done) {
                SehStartPlayerDissolve(&api, tracked_player, 0.0f, 0.0f);
            }
            SehStartPlayerDissolve(&api, tracked_player, 1.0f, exit_fade_frames);
        } else {
            SehStartPlayerDissolve(&api, tracked_player, 1.0f, 0.0f);
        }
    }

    // A burst can confirm on this same tick. Restore the body first and
    // remember only a completed call, never a missing receiver or exception.
    if (play_vfx && burst_return) {
        if (const auto* receiver = SehPlayCharPresetVfx(&api, tracked_player, kVfxGsLivingEnd)) {
            last_arrival_vfx_id_ = kVfxGsLivingEnd;
            burst_arrival_ = {tracked_player, receiver};
        }
    }

    // Handle any older fading slot before processing the current child slot
    if (fading_child_slot_ < 4u) {
        if (fading_child_slot_ != tracked_slot &&
            fading_child_proj_grace_frames_ > 0u &&
            !fading_child_block_shots_) {
            PromoteFadingToDeferred(api, tracked_player);
        } else {
            FlushFadingChild(api, tracked_player, /*skip_actor_writes=*/false);
        }
    }

    // v4.0/Wave10 Double-Layer Zero-Phantom-Hit Child Dissolve (~7f on EarlyCancel, ~10f on FastAutoUnmorph):
    // - EarlyCancel: block_shots=true, proj_grace=0 -> blocks BOTH melee & in-flight Shots, despawns immediately after fade.
    // - FastAutoUnmorph / NaturalEnd: block_shots=false, proj_grace=saved_proj_grace -> blocks residual melee while
    //   ALLOWING already-launched Shots to land, keeping invisible child alive in deferred_despawn_ for proj_grace frames!
    if (tracked_slot < 4u) {
        bool started_overlap_fade     = false;
        bool entered_deferred_despawn = false;
        const bool is_natural_or_fast =
            (reason == MorphExitReason::FastAutoUnmorph) ||
            (reason == MorphExitReason::NaturalEnd);
        const bool     block_shots = !is_natural_or_fast;
        const uint16_t proj_grace  = is_natural_or_fast ? saved_proj_grace : 0u;
        const bool want_cancel_dissolve =
            (reason == MorphExitReason::EarlyCancel) && (cfg_.cancel_dissolve_frames > 0u);
        const bool want_fast_unmorph_fade =
            (reason == MorphExitReason::FastAutoUnmorph) &&
            cfg_.enable_dissolve_fade &&
            (cfg_.dissolve_frames > 0u);

        if (want_cancel_dissolve || want_fast_unmorph_fade) {
            ChildSlotInspect fade_info{};
            SehInspectMorphChild(&api, tracked_player, tracked_slot, &fade_info);
            if (fade_info.has_entry && fade_info.child_char != nullptr && fade_info.lifecycle_8a4 != 2u) {
                const uint32_t fade_ticks = want_cancel_dissolve ? cfg_.cancel_dissolve_frames : 10u;
                DisarmAndDissolveChild(api, fade_info.child_char, static_cast<float>(fade_ticks), block_shots);
                fading_child_slot_              = tracked_slot;
                fading_child_char_              = fade_info.child_char;
                fading_child_frames_left_       = fade_ticks;
                fading_child_proj_grace_frames_ = proj_grace;
                fading_child_block_shots_       = block_shots;
                fading_child_core_id_           = saved_core_id;
                CopyCoreName24(fading_child_core_name_, saved_core_name);
                fading_child_blk_hit_start_     = saved_blk_hit_start;
                fading_child_blk_hb_start_      = saved_blk_hb_start;
                started_overlap_fade            = true;
            }
        }
        if (!started_overlap_fade && proj_grace > 0u) {
            ChildSlotInspect grace_info{};
            SehInspectMorphChild(&api, tracked_player, tracked_slot, &grace_info);
            if (grace_info.has_entry && grace_info.child_char != nullptr) {
                SehDisarmChildHitboxes(&api, grace_info.child_char);
                if (grace_info.lifecycle_8a4 != 2u) {
                    SehStartChildDissolveOut(&api, grace_info.child_char, 1.0f);
                }
                RegisterDissolvingChild(grace_info.child_char, /*block_shots=*/false);
                if (deferred_despawn_[tracked_slot].active &&
                    deferred_despawn_[tracked_slot].child_char != grace_info.child_char) {
                    UnregisterDissolvingChild(deferred_despawn_[tracked_slot].child_char);
                }
                DeferredDespawnEntry next{};
                next.active        = true;
                next.child_char    = grace_info.child_char;
                next.frames_left   = static_cast<uint32_t>(proj_grace);
                next.soul_core_id  = saved_core_id;
                CopyCoreName24(next.core_name, saved_core_name);
                next.blk_hit_start = saved_blk_hit_start;
                next.blk_hb_start  = saved_blk_hb_start;
                deferred_despawn_[tracked_slot] = next;
                entered_deferred_despawn = true;
            }
        }
        if (!started_overlap_fade && !entered_deferred_despawn) {
            // Even on immediate despawn (watchdog/shutdown/timeout), disarm active hitboxes first!
            ChildSlotInspect info{};
            SehInspectMorphChild(&api, tracked_player, tracked_slot, &info);
            if (info.child_char != nullptr) {
                SehDisarmChildHitboxes(&api, info.child_char);
            }
            ClearDeferredDespawnTrackingOnly(tracked_slot);
            SummonReiryokuManager::DespawnSlot(api.summon, tracked_player, tracked_slot);
        }
    }
}

// ---------------------------------------------------------------------------
// Defense & Visibility Hook Handlers
// ---------------------------------------------------------------------------

void ProxyMorphController::HandleCharSubmitRenderPostHide(
    SafetyHookContext&    ctx,
    const MorphEngineApi& api) const noexcept {
    if (!morph_active_.load(std::memory_order_acquire) ||
        !player_fully_hidden_.load(std::memory_order_acquire)) {
        return;
    }
    void* const player = morph_player_atomic_.load(std::memory_order_acquire);
    if (player && reinterpret_cast<void*>(ctx.r14) == player) {
        ApplyPlayerVisualHide(api, player, true);
    }
}

void ProxyMorphController::HandleMasterDamageScaleDR(
    SafetyHookContext& ctx,
    void*              local_player_hint,
    float              external_dr_mult) const noexcept {
    void* const morph_player = morph_active_.load(std::memory_order_acquire)
                                   ? morph_player_atomic_.load(std::memory_order_acquire)
                                   : nullptr;
    void* const target_player = morph_player ? morph_player : local_player_hint;
    if (!target_player || reinterpret_cast<void*>(ctx.r13) != target_player) {
        return;
    }

    float mult = 1.0f;
    if (morph_player != nullptr) {
        mult = std::min(mult, cfg_.morph_damage_multiplier);
    }
    if (external_dr_mult < 1.0f && external_dr_mult >= 0.0f) {
        mult = std::min(mult, external_dr_mult);
    }
    if (mult != 1.0f) {
        ctx.xmm11.f32[0] *= mult;
        ctx.xmm10.f32[0] *= mult;
    }
}

void ProxyMorphController::HandleApplyHpDamageDR(
    SafetyHookContext& ctx,
    void*              local_player_hint,
    float              external_dr_mult) const noexcept {
    void* const morph_player = morph_active_.load(std::memory_order_acquire)
                                   ? morph_player_atomic_.load(std::memory_order_acquire)
                                   : nullptr;
    void* const target_player = morph_player ? morph_player : local_player_hint;
    void* owner = nullptr;
    if (!target_player || !SehReadActionCompOwner(ctx.rcx, &owner) || owner != target_player) {
        return;
    }

    float mult = 1.0f;
    if (morph_player != nullptr) {
        mult = std::min(mult, cfg_.morph_damage_multiplier);
    }
    if (external_dr_mult < 1.0f && external_dr_mult >= 0.0f) {
        mult = std::min(mult, external_dr_mult);
    }
    if (mult == 1.0f) {
        return;
    }

    const int32_t dmg = static_cast<int32_t>(ctx.rdx & 0xFFFFFFFFULL);
    if (dmg <= 0) {
        return;
    }
    const int32_t scaled = (mult <= 0.0f)
                               ? 0
                               : std::max<int32_t>(
                                     1,
                                     static_cast<int32_t>(std::lround(static_cast<double>(dmg) * static_cast<double>(mult))));
    ctx.rdx = static_cast<uintptr_t>(static_cast<uint32_t>(scaled));
}

void ProxyMorphController::HandleProcessHitResultSuperArmor(
    SafetyHookContext& ctx,
    void*              local_player_hint,
    bool               external_super_armor) const noexcept {
    const bool morph_sa = cfg_.enable_super_armor && morph_active_.load(std::memory_order_acquire);
    if (!morph_sa && !external_super_armor) {
        return;
    }
    void* const player = morph_sa ? morph_player_atomic_.load(std::memory_order_acquire) : local_player_hint;
    if (!player) {
        return;
    }
    void* def = nullptr;
    bool valid_def = false;
    int32_t outcome = 0;
    if (!SehReadHitResultSuperArmor(ctx.rdi, &def, &valid_def, &outcome)) {
        return;
    }
    // Preserve lethal death (outcome != 2); grant Super Armor ONLY on non-lethal hits (outcome == 2)!
    if (valid_def && def == player && outcome == 2) {
        ctx.rsi &= ~0xFFULL; // Clear sil -> native jump to 0x00327D3B (SuperArmor_NoFlinch)
    }
}

void ProxyMorphController::HandleHitAcceptGrabBlock(
    SafetyHookContext&    ctx,
    const MorphEngineApi& api,
    void*                 local_player_hint,
    bool                  external_grab_immune) const noexcept {
    const bool morph_grab = cfg_.enable_grab_immunity && morph_active_.load(std::memory_order_acquire);
    if (!morph_grab && !external_grab_immune) {
        return;
    }
    void* const player = morph_grab ? morph_player_atomic_.load(std::memory_order_acquire) : local_player_hint;
    if (!player || reinterpret_cast<void*>(ctx.rbx) != player) {
        return;
    }
    if (api.addr_hit_accept_reject_epilogue != 0u && SehIsGrabAttackData(ctx.r13)) {
        ctx.rip = api.addr_hit_accept_reject_epilogue;
    }
}

bool ProxyMorphController::ShouldBlockGrabStart(
    void* target_char,
    void* local_player_hint,
    bool  external_grab_immune) const noexcept {
    const bool morph_grab = cfg_.enable_grab_immunity && morph_active_.load(std::memory_order_acquire);
    if (!morph_grab && !external_grab_immune) {
        return false;
    }
    void* const player = morph_grab ? morph_player_atomic_.load(std::memory_order_acquire) : local_player_hint;
    return player != nullptr && target_char == player;
}

} // namespace yokai
