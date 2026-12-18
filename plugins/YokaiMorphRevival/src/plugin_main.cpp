#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include "PluginAPI.h"
#include "safetyhook.hpp"

#include "aob_resolver.hpp"
#include "action_arbiter.hpp"
#include "burst_counter_controller.hpp"
#include "config_and_catalog.hpp"
#include "dx12_overlay_hook.hpp"
#include "gs_skill_revival.hpp"
#include "p2_combat_dispatch.hpp"
#include "input_lt_remap.hpp"
#include "loadout_store.hpp"
#include "owned_soul_core_inventory.hpp"
#include "proxy_morph_controller.hpp"
#include "soul_core_stat_scaler.hpp"
#include "summon_and_reiryoku.hpp"
#include "v3_ui_shared_state.hpp"
#include "living99/mode.hpp"
#if YMR_LIVING99_OBSERVE
#include "living99/probe.hpp"
#endif
#include "style99/rank_snapshot.hpp"
#if YMR_STYLE_CAPTURE
#include "style99/c1_observer.hpp"
#endif

namespace {

constexpr const char* kPluginName    = "YokaiMorphRevival";
constexpr const char* kPluginVersion = "4.1.1";

HMODULE                           g_self_module = nullptr;
std::filesystem::path             g_loadout_path{};
yokai::PluginConfig               g_config{};
yokai::SoulCoreCatalog            g_catalog{};
yokai::MorphEngineApi             g_api{};
yokai::InputPhysicalApi           g_input_phys_api{};
yokai::OwnedInventoryApi          g_owned_inv_api{};
yokai::BurstCounterApi            g_burst_api{};
yokai::GsRevivalApi               g_gs_api{};

yokai::InputAimGateway            g_input_gw{};
yokai::ProxyMorphController       g_morph{};
yokai::OwnedSoulCoreInventory     g_owned_inv{};
yokai::LoadoutStore               g_loadout{};
yokai::SoulCoreStatScaler         g_stat_scaler{};
yokai::BurstCounterController     g_burst_ctrl{};
yokai::GsSkillRevivalController   g_gs_revival{};
yokai::UiSharedBridge             g_ui_bridge{};
yokai::Dx12OverlayHook            g_dx12_overlay{};

std::atomic<void*>                g_cached_local_player{nullptr};
yokai::ActiveMeleeWeaponStats     g_cached_weapon_stats{};
uint32_t                          g_inv_poll_counter = 0u;
uint64_t                          g_last_inv_fp      = 0u;
bool                              g_prev_shrine_open          = false;
uint64_t                          g_arbiter_tick_id           = 0u;
yokai::CombatStyle                g_active_combat_style       = yokai::CombatStyle::Samurai;
bool                              g_has_synced_combat_style   = false;
bool                              g_pending_burst_style_sync  = false;
bool                              g_pending_gs_style_sync     = false;

// Hooks (torn down in strict reverse order on rollback/unload)
SafetyHookMid    g_hook_input_gateway{};
SafetyHookMid    g_hook_ui_input_poll{};
SafetyHookMid    g_hook_gamemain_tick{};
SafetyHookMid    g_hook_render_hide{};
SafetyHookMid    g_hook_slot0_isolation{};
SafetyHookMid    g_hook_stat_scaler{};
SafetyHookMid    g_hook_master_dr{};
SafetyHookMid    g_hook_apply_hp_dr{};
SafetyHookMid    g_hook_super_armor{};
SafetyHookMid    g_hook_grab_block{};
SafetyHookInline g_hook_grab_start{};
SafetyHookMid    g_hook_can_hit_gate{};
SafetyHookMid    g_hook_spawn_actor_hitbox{};
SafetyHookMid    g_hook_shape_hitbox_create{};
SafetyHookMid    g_hook_burst_check_327432{};
SafetyHookMid    g_hook_burst_react_327D0A{};
SafetyHookMid    g_hook_burst_dmg_795CA4{};
SafetyHookMid    g_hook_reiryoku_gain{};

#if YMR_STYLE_CAPTURE
c1style::RankSnapshot g_style_rank{};
c1style::Observer g_style;
c1style::View g_style_view{};
SafetyHookMid g_before_hp{},g_after_hp{},g_ea1_reason{};
std::atomic<bool> g_style_ready{false};
std::uintptr_t g_style_session_slot{};
bool StyleActorOccupied() noexcept {
    return g_morph.IsMorphActive() || g_morph.IsPlayerFullyHidden() ||
           g_burst_ctrl.IsActive() || g_burst_ctrl.HasPendingRetaliation();
}
void OnEa1Reason(SafetyHookContext& c) {
    if (!g_config.enable_style_meter || !g_style_ready.load(std::memory_order_acquire)) return;
    const auto base=g_style_session_slot-0x4A3CB80;
    g_style.Ea1(c1style::native::Ea1Reason(base,c.rsp,c.rdi,c.r10,static_cast<std::uint32_t>(c.r11))?c.rdi:0);
}
std::uint64_t StyleOwnedSoul(std::uintptr_t player,std::uintptr_t child) noexcept {
    auto* const actor=reinterpret_cast<void*>(player);
    if (!player || !child || !g_morph.IsMorphActive() || g_morph.ActiveMorphPlayer()!=actor ||
        g_burst_ctrl.IsActive() || g_burst_ctrl.HasPendingRetaliation() ||
        g_morph.IsDissolvingChild(reinterpret_cast<void*>(child)) ||
        !yokai::IsDirectMorphMelee(g_api.summon,actor,child,g_morph.ActiveMorphChildSlot())) return 0;
    return g_morph.TotalMorphsStarted();
}
void BeforeCombatHp(SafetyHookContext& c) {
    if (g_config.enable_style_meter && g_style_ready.load(std::memory_order_acquire))
        g_style.Before(g_burst_api,c.r13,c.rsi,static_cast<int>(c.rdx & 0xFFFFFFFFu),StyleActorOccupied(),&StyleOwnedSoul);
}
void AfterCombatHp(SafetyHookContext& c) {
    if (g_config.enable_style_meter && g_style_ready.load(std::memory_order_acquire)) g_style.After(c.r13,c.rsi,&StyleOwnedSoul);
}
#endif

#if YMR_LIVING99_OBSERVE
c1living::Probe g_living99;
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
SafetyHookMid g_fee_start{},g_fee_debit{},g_fee_leave{};
std::atomic<std::uintptr_t> g_fee_image{};
void ReportFee(c1living::FeePoint p,const SafetyHookContext& c) noexcept {
    const auto base=g_fee_image.load(std::memory_order_acquire);
    if (base && g_style_ready.load(std::memory_order_acquire)) g_living99.Fee(p,c,base);
}
void OnFeeStart(SafetyHookContext& c) { ReportFee(c1living::FeePoint::Start,c); }
void OnFeeDebit(SafetyHookContext& c) { ReportFee(c1living::FeePoint::Debit,c); }
void OnFeeLeave(SafetyHookContext& c) { ReportFee(c1living::FeePoint::Leave,c); }
void DropFeeReaders() {
    g_fee_image.store(0,std::memory_order_release);
    g_fee_leave.reset(); g_fee_debit.reset(); g_fee_start.reset();
}
#endif
#endif
std::mutex    g_log_mutex{};
std::ofstream g_log_file{};

std::filesystem::path GetSelfDirectory() {
    wchar_t buf[MAX_PATH] = {};
    if (g_self_module != nullptr) {
        const DWORD len = GetModuleFileNameW(g_self_module, buf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            return std::filesystem::path(buf).parent_path();
        }
    }
    return {};
}

std::filesystem::path ResolvePluginsDirectory(const Nioh3PluginInitializeParam* param) {
    const auto self_dir = GetSelfDirectory();
    if (!self_dir.empty()) {
        return self_dir;
    }
    if (param != nullptr && param->plugins_dir != nullptr && param->plugins_dir[0] != '\0') {
        return std::filesystem::path(param->plugins_dir);
    }
    return {};
}

void OpenLogFile(const std::filesystem::path& log_path) {
    std::scoped_lock lock(g_log_mutex);
    if (g_log_file.is_open()) {
        g_log_file.close();
    }
    g_log_file.open(log_path, std::ios::out | std::ios::trunc | std::ios::binary);
}

void CloseLogFile() {
    std::scoped_lock lock(g_log_mutex);
    if (g_log_file.is_open()) {
        g_log_file.flush();
        g_log_file.close();
    }
}

void LogLine(const char* fmt, ...) noexcept {
    const DWORD saved_err = GetLastError();
    try {
        char msg[1024];
        va_list args;
        va_start(args, fmt);
        const int n = std::vsnprintf(msg, sizeof(msg), fmt, args);
        va_end(args);
        if (n <= 0) {
            SetLastError(saved_err);
            return;
        }

        SYSTEMTIME st{};
        GetLocalTime(&st);
        char prefix[64];
        std::snprintf(
            prefix,
            sizeof(prefix),
            "[%02u:%02u:%02u.%03u] ",
            st.wHour,
            st.wMinute,
            st.wSecond,
            st.wMilliseconds);

        std::scoped_lock lock(g_log_mutex);
        if (g_log_file.is_open()) {
            g_log_file << prefix << msg << "\r\n";
            g_log_file.flush();
        }
    } catch (...) {
    }
    SetLastError(saved_err);
}

void MorphLogSink(const char* msg) noexcept {
    if (msg != nullptr) {
        LogLine("%s", msg);
    }
}

void ResetAllHooks() noexcept {
    try {
        g_dx12_overlay.Shutdown();
#if YMR_STYLE_CAPTURE
        g_style_ready.store(false,std::memory_order_release);
#if YMR_LIVING99_OBSERVE && YMR_LIVING99_SHADOW
        DropFeeReaders();
#endif
        g_ea1_reason.reset(); g_after_hp.reset(); g_before_hp.reset();
        g_style.Clear(); g_style_rank={}; g_style_view={};
#endif
        g_hook_reiryoku_gain.reset();
        g_hook_burst_dmg_795CA4.reset();
        g_hook_burst_react_327D0A.reset();
        g_hook_burst_check_327432.reset();
        g_hook_shape_hitbox_create.reset();
        g_hook_spawn_actor_hitbox.reset();
        g_hook_can_hit_gate.reset();
        g_hook_grab_start.reset();
        g_hook_grab_block.reset();
        g_hook_super_armor.reset();
        g_hook_apply_hp_dr.reset();
        g_hook_master_dr.reset();
        g_hook_stat_scaler.reset();
        g_hook_slot0_isolation.reset();
        g_hook_render_hide.reset();
        g_hook_gamemain_tick.reset();
        g_hook_ui_input_poll.reset();
        g_hook_input_gateway.reset();
    } catch (...) {
    }
}

// ---------------------------------------------------------------------------
// Isolated Pure-C SEH Helpers
// ---------------------------------------------------------------------------

void* SafeGetLocalPlayer() noexcept {
    __try {
        if (!g_api.summon.fn_get_local_player) {
            return nullptr;
        }
        return g_api.summon.fn_get_local_player(0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SafeIsShrineMenuOpen() noexcept {
    __try {
        return g_api.fn_yashiro_is_open_menu != nullptr && g_api.fn_yashiro_is_open_menu();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t SafeReadFrameState(uintptr_t rsi) noexcept {
    __try {
        if (rsi == 0u) {
            return 0u;
        }
        return *reinterpret_cast<const uint32_t*>(rsi);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

float ComputeOwnedCoreScaleForUi(const yokai::OwnedSoulCoreItem& item, const yokai::PluginConfig& cfg) noexcept {
    return yokai::ComputeSoulCorePrimaryDamageMult(
        item, cfg, g_cached_weapon_stats.valid ? &g_cached_weapon_stats : nullptr);
}

// Synchronous 0-frame-latency Style Shift / GS Skill cancel bridge invoked directly from InputGateway!
bool OnImmediateMorphCancel(yokai::MorphCancelKind kind, uint32_t /*input_code*/, void* /*user_ctx*/) noexcept {
    return g_morph.ExitMorphForImmediateCancel(g_api, kind);
}

uint32_t ComputeGsDisplayCostForUi(uint32_t gs_id) noexcept {
    const auto* spec = yokai::FindClassicGsById(gs_id);
    if (spec == nullptr) {
        return 0u;
    }
    if (spec->is_ultimate) {
        return g_config.ult_gs_cost_int;
    }
    return static_cast<uint32_t>(std::lround(
        static_cast<double>(spec->reiryoku_cost_int) * static_cast<double>(g_config.classic_gs_cost_scale)));
}

void SyncStyleControllers(void* player, yokai::WatchdogReason guard, bool force_log) noexcept {
    const auto& ls = g_loadout.State();
    const auto& active_prof = ls.Profile(g_active_combat_style);
    const yokai::CombatStyle standby_style =
        (g_active_combat_style == yokai::CombatStyle::Samurai) ? yokai::CombatStyle::Ninja : yokai::CombatStyle::Samurai;
    const auto& standby_prof = ls.Profile(standby_style);

    if (!g_burst_ctrl.IsActive()) {
        g_burst_ctrl.SetActiveForm(active_prof.burst_form);
        g_pending_burst_style_sync = false;
    } else {
        g_pending_burst_style_sync = true;
    }

    g_gs_revival.SetStandbyGsId(standby_prof.active_gs_id);
    if (!g_gs_revival.HasPendingCast()) {
        g_gs_revival.SetActiveGsId(active_prof.active_gs_id);
        g_gs_revival.SetTriggerMode(ls.gs_trigger_mode);
        g_pending_gs_style_sync = false;
    } else {
        g_pending_gs_style_sync = true;
    }

    if (player != nullptr && guard == yokai::WatchdogReason::None) {
        g_gs_revival.SyncPreload(g_gs_api);
    }

    if (force_log) {
        LogLine(
            "[STYLE LOADOUT] style=%s slots=[%u,%u,%u] burst=%s gs=%u",
            yokai::CombatStyleToString(g_active_combat_style),
            active_prof.slots[0].soul_core_id,
            active_prof.slots[1].soul_core_id,
            active_prof.slots[2].soul_core_id,
            yokai::BurstFormToString(active_prof.burst_form),
            active_prof.active_gs_id);
    }
}

void PublishUiSnapshot(void* player, yokai::WatchdogReason guard, uint32_t frame_state) noexcept {
    try {
        yokai::UiFrameSnapshot snap{};
        snap.in_gameplay         = (guard == yokai::WatchdogReason::None && frame_state == 1u);
        snap.shrine_open         = (guard == yokai::WatchdogReason::ShrineMenuOpen);
        snap.main_menu_open      = (guard == yokai::WatchdogReason::MainMenuOpen);
        snap.cutscene_or_loading =
            (guard == yokai::WatchdogReason::LoadingOrStageUnload) ||
            (guard == yokai::WatchdogReason::CutsceneOrMovie) ||
            (guard == yokai::WatchdogReason::SaveBusy) ||
            (guard == yokai::WatchdogReason::PlayerNullOrChanged);
        const bool any_yokai_combat =
            g_config.enable_yokai_morph || g_config.enable_burst_counter || g_config.enable_classic_gs_revival;
        snap.hud_enabled         = g_config.enable_combat_hud;
        snap.ui_is_english       = g_ui_bridge.IsUiEnglish();
        snap.show_yokai_orbs     = g_config.enable_combat_hud && g_config.enable_yokai_morph;
        snap.show_gs_orb         = g_config.enable_combat_hud && (g_config.enable_classic_gs_revival || g_config.enable_burst_counter);
        snap.style_meter_enabled = g_config.enable_style_meter;
        snap.shrine_menu_enabled = g_config.enable_shrine_menu && any_yokai_combat;
#if YMR_STYLE_CAPTURE
        if (snap.in_gameplay && g_config.enable_style_meter) snap.style=g_style_view;
#endif
        snap.active_device       = g_input_gw.ActiveDevice();
        snap.active_device       = g_ui_bridge.ResolveActiveDevice(snap);

        const auto raw = g_input_gw.GetRawSnapshot();
        snap.lt_held = raw.modifier_held;
        snap.yokai_match_native_cost = g_config.yokai_match_native_cost;

        const yokai::CombatStyle live_style =
            (player != nullptr) ? yokai::ProxyMorphController::ReadPlayerCombatStyle(player) : g_active_combat_style;
        snap.live_combat_style  = live_style;
        snap.has_style_loadouts = true;

        const auto& ls = g_loadout.State();
        for (std::size_t si = 0u; si < 2u; ++si) {
            const yokai::CombatStyle st = (si == 1u) ? yokai::CombatStyle::Ninja : yokai::CombatStyle::Samurai;
            const auto& prof = ls.Profile(st);
            auto& dst = snap.style_loadouts[si];
            dst.burst_form   = prof.burst_form;
            dst.active_gs_id = prof.active_gs_id;
            dst.gs_cost_int  = ComputeGsDisplayCostForUi(prof.active_gs_id);
        }

        yokai::ReiryokuSnapshot published_raw{};
        if (player != nullptr && (snap.in_gameplay || snap.shrine_open)) {
            const auto rsnap = yokai::SummonReiryokuManager::ReadReiryoku(g_api.summon, player);
            published_raw = rsnap;
            if (rsnap.valid && rsnap.max > 0.0f) {
                snap.reiryoku_cur         = rsnap.current;
                snap.reiryoku_max         = rsnap.max;
                snap.current_reiryoku_int = yokai::ReiryokuInternalToInt(
                    rsnap.current, g_config.yokai_match_native_cost);
                const uint32_t max_i      = yokai::ReiryokuInternalToInt(
                    rsnap.max, g_config.yokai_match_native_cost);
                snap.max_reiryoku_int     = (max_i > 0u) ? max_i : yokai::kDefaultMaxReiryokuDisplayInt;
            }
            for (std::size_t si = 0u; si < 2u; ++si) {
                const yokai::CombatStyle st = (si == 1u) ? yokai::CombatStyle::Ninja : yokai::CombatStyle::Samurai;
                for (uint8_t s = 0u; s < 3u; ++s) {
                    const auto resolved = g_morph.SummonManager().ResolveSlotCoreForStyle(
                        g_api.summon, player, st, s, g_config, g_catalog, &g_loadout, &g_owned_inv);
                    auto& hs = snap.style_loadouts[si].slots[s];
                    hs.valid = resolved.valid;
                    if (resolved.valid) {
                        hs.soul_core_id      = resolved.soul_core_id;
                        hs.instance_uid      = resolved.instance_uid;
                        hs.reiryoku_cost_int = yokai::YokaiOrbLabel(
                            resolved.config.reiryoku_cost, g_config.reiryoku_cost_scale);
                        hs.is_refined        = resolved.config.is_refined;
                        hs.flash_timer       = (st == live_style) ? g_morph.SlotFlashTimer(s) : 0.0f;
                        hs.name_zh           = resolved.config.name_zh;
                        hs.name_en           = resolved.config.name_en;
                    }
                }
            }
            const auto& live_dst = snap.style_loadouts[yokai::CombatStyleIndex(live_style)];
            for (uint8_t s = 0u; s < 3u; ++s) {
                snap.slots[s] = live_dst.slots[s];
            }
        }

        snap.burst_form        = g_burst_ctrl.ActiveForm();
        snap.burst_cost_int    = static_cast<uint32_t>(std::lround(
            static_cast<double>(g_config.burst_cost_int) * static_cast<double>(g_config.reiryoku_cost_scale)));
        snap.burst_flash_timer = g_burst_ctrl.FlashTimer();

        snap.active_gs_id      = g_gs_revival.ActiveGsId();
        snap.gs_trigger_mode   = g_gs_revival.TriggerMode();
        snap.gs_cost_int       = g_gs_revival.ActiveGsEffectiveCostInt();
        snap.gs_flash_timer    = g_gs_revival.FlashTimer();

        snap.hud_orb_anchor_x    = g_config.hud_orb_anchor_x;
        snap.hud_orb_anchor_y    = g_config.hud_orb_anchor_y;
        snap.hud_orb_scale       = ls.has_hud_overrides ? ls.hud_scale    : g_config.hud_orb_scale;
        snap.hud_show_orb_labels = g_config.hud_show_orb_labels;
        snap.hud_offset_x        = ls.has_hud_overrides ? ls.hud_offset_x : g_config.hud_offset_x;
        snap.hud_offset_y        = ls.has_hud_overrides ? ls.hud_offset_y : g_config.hud_offset_y;

        snap.kbm_mod_icon       = yokai::KbmPhysKeyToIconId(g_config.kbm_yokai_mod_key);
        snap.kbm_slot_icons[0]  = yokai::KbmPhysKeyToIconId(g_config.kbm_slot_keys[0]);
        snap.kbm_slot_icons[1]  = yokai::KbmPhysKeyToIconId(g_config.kbm_slot_keys[1]);
        snap.kbm_slot_icons[2]  = yokai::KbmPhysKeyToIconId(g_config.kbm_slot_keys[2]);
        snap.kbm_burst_icon     = yokai::KbmPhysKeyToIconId(g_config.kbm_burst_key);
        snap.kbm_ult_gs_icon    = yokai::KbmPhysKeyToIconId(g_config.kbm_ult_gs_key);
        snap.kbm_menu_icon      = yokai::KbmPhysKeyToIconId(g_config.kbm_shrine_menu_key);

        g_ui_bridge.PublishFrameSnapshot(snap);
        if (g_config.enable_yokai_morph) {
            g_morph.ObservePublishedHud(player, snap, published_raw);
        }
    } catch (...) {
    }
}

void TickV4Systems(uint32_t frame_state, float delta_frames_60, yokai::P2CombatDispatch& combat,
                   yokai::P2CombatDispatch::Request request) noexcept {
    void* const player = SafeGetLocalPlayer();
    g_cached_local_player.store(player, std::memory_order_release);

    const auto guard = g_morph.EvaluateWatchdogGuards(g_api, player);
    const bool shrine_open = (guard == yokai::WatchdogReason::ShrineMenuOpen);

    // Hard reset combat state on stage load or player invalidation
    if (guard == yokai::WatchdogReason::LoadingOrStageUnload ||
        guard == yokai::WatchdogReason::PlayerNullOrChanged) {
        g_burst_ctrl.Reset();
        g_gs_revival.Reset(g_gs_api, /*unload_assets=*/true);
        g_stat_scaler.Reset();
        g_owned_inv.Clear();
        g_cached_weapon_stats = yokai::ActiveMeleeWeaponStats{};
        g_last_inv_fp         = 0u;
        g_inv_poll_counter    = 0u;
        g_prev_shrine_open    = false;
        g_has_synced_combat_style  = false;
        g_pending_burst_style_sync = false;
        g_pending_gs_style_sync    = false;
        g_input_gw.ClearQueuedBurstCounter();
        g_input_gw.ClearQueuedClassicGs();
        if (g_ui_bridge.IsShrineMenuVisible()) {
            g_ui_bridge.SetShrineMenuVisible(false);
        }
#if YMR_STYLE_CAPTURE
        if (g_config.enable_style_meter) {
            g_style.Clear(); g_style_rank={}; g_style_view={};
        }
#endif
        PublishUiSnapshot(nullptr, guard, frame_state);
#if YMR_LIVING99_OBSERVE
        if (g_config.enable_living99_observe) {
            g_living99.Tick(g_arbiter_tick_id,0,false,0,{},&LogLine);
        }
#endif
        return;
    }

    const bool any_yokai_combat =
        g_config.enable_yokai_morph || g_config.enable_burst_counter || g_config.enable_classic_gs_revival;

    if ((!shrine_open || !any_yokai_combat) && g_ui_bridge.IsShrineMenuVisible()) {
        g_ui_bridge.SetShrineMenuVisible(false);
    }

    if (any_yokai_combat) {
        // Wave 9 Live CombatStyle Tracking (Samurai=0 / Ninja=1) with deferred mid-cast sync
        if (player != nullptr) {
            const yokai::CombatStyle live_style = yokai::ProxyMorphController::ReadPlayerCombatStyle(player);
            if (!g_has_synced_combat_style || live_style != g_active_combat_style) {
                g_active_combat_style     = live_style;
                g_has_synced_combat_style = true;
                SyncStyleControllers(player, guard, /*force_log=*/true);
            } else if (g_pending_burst_style_sync || g_pending_gs_style_sync) {
                SyncStyleControllers(player, guard, /*force_log=*/false);
            }
        }

        // Periodically scan owned Soul Core bag (strictly READ-ONLY, formatting real SpecialEffect[7] perks on game thread!)
        const bool shrine_edge = (shrine_open != g_prev_shrine_open);
        g_prev_shrine_open = shrine_open;
        const bool allow_inv_scan = (guard == yokai::WatchdogReason::None || shrine_open);
        if (allow_inv_scan && (shrine_edge || g_last_inv_fp == 0u || (g_inv_poll_counter++ % 30u) == 0u)) {
            if (player != nullptr) {
                g_cached_weapon_stats = yokai::ReadPlayerActiveMeleeWeaponStats(player, g_api.fn_item_get_level);
            }
            if (g_owned_inv.RefreshFromGame(g_owned_inv_api, g_catalog)) {
                const auto rep = g_loadout.ReconcileWithInventory(g_owned_inv);
                if (rep.changed) {
                    LogLine(
                        "[LOADOUT] Reconciled with bag: kept=%u rebound=%u cleared=%u",
                        rep.kept_exact, rep.rebound_same_id, rep.cleared_unowned);
                }
                const uint64_t fp = g_owned_inv.Fingerprint();
                if (fp != g_last_inv_fp || shrine_edge) {
                    g_last_inv_fp = fp;
                    try {
                        auto views = g_owned_inv.BuildOwnedCoreViews(
                            g_catalog, &ComputeOwnedCoreScaleForUi, g_config);
                        g_ui_bridge.PublishOwnedCores(std::move(views));
                    } catch (...) {
                    }
                }
            }
        }

        // Drain & apply any pending Shrine Attunement Menu actions (strict owned-only enforced inside LoadoutStore!)
        try {
            const auto actions = g_ui_bridge.DrainMenuActions();
            bool loadout_changed = false;
            for (const auto& act : actions) {
                if (g_loadout.ApplyShrineAction(act, g_owned_inv)) {
                    loadout_changed = true;
                }
            }
            if (loadout_changed || g_loadout.IsDirty()) {
                SyncStyleControllers(player, guard, /*force_log=*/true);
                if (!g_loadout_path.empty()) {
                    std::string save_err;
                    if (!g_loadout.SaveToFileAtomic(g_loadout_path, &save_err)) {
                        LogLine("[WARN] Loadout atomic save failed: %s", save_err.c_str());
                    }
                }
                g_loadout.ClearDirty();
                if (player != nullptr && guard == yokai::WatchdogReason::None) {
                    if (g_config.enable_yokai_morph) {
                        g_morph.SummonManager().SyncEquippedPreloads(
                            g_api.summon, player, g_config, g_catalog, &g_loadout, &g_owned_inv);
                    }
                    if (g_config.enable_classic_gs_revival) {
                        g_gs_revival.SyncPreload(g_gs_api);
                    }
                }
            }
        } catch (...) {
        }

        combat.Service(request, player, guard, frame_state, delta_frames_60);
    }
#if YMR_STYLE_CAPTURE
    // Single publication point after the existing C1 controllers. No second input read.
    if (g_config.enable_style_meter) {
        const bool playing=g_style_ready.load(std::memory_order_acquire) && player &&
                           guard==yokai::WatchdogReason::None && frame_state==1u &&
                           c1style::native::SoloCandidate(g_style_session_slot);
        const bool claimed=playing && (StyleActorOccupied() ||
                           yokai::ProxyMorphController::IsPlayerBeingGrabbed(g_api,player));
        const auto style=g_style.Tick(g_arbiter_tick_id,reinterpret_cast<std::uintptr_t>(player),g_burst_api,
                                      delta_frames_60,playing,claimed,/*solo_candidate=*/playing);
        g_style_rank=style.rank;
        g_style_view=style.view;
        if (style.events.status==SM99_FRESH && style.view.rank>=0) {
            const auto& fx=style.view.fx;
            for (int i=0;i<fx.pops.n;++i) {
                const auto& p=fx.pops.p[i];
                if (p.tLast==fx.now) LogLine("[STYLE BONUS] frame=%llu merged=%d %s %.1f +%.1f combo=%u rank=%d bar=%d",
                    static_cast<unsigned long long>(g_arbiter_tick_id),p.count,p.label,p.pts,p.bonus,
                    fx.combo,style.view.rank,style.view.bar);
            }
        }
        if (style.events.events[SM99_SOUL_SCORED] || style.events.events[SM99_SOUL_UNSCORED])
            LogLine("[STYLE P1 SOUL] frame=%llu credited=%u rank=%d bar=%d",
                    static_cast<unsigned long long>(g_arbiter_tick_id),
                    static_cast<unsigned>(style.events.events[SM99_SOUL_SCORED]),style.rank.rank,style.view.bar);
        for (const auto& c:style.settled)
            LogLine("[STYLE P1 HP] frame=%llu id=%llu direction=%s player_act=0x%04X raw=%lld before=%lld after=%lld",
                    static_cast<unsigned long long>(c.tick),static_cast<unsigned long long>(c.serial),
                    c.attacker==style.rank.player?"player_to_enemy":"enemy_to_player",c.result.action,
                    static_cast<long long>(c.raw),static_cast<long long>(c.result.before),
                    static_cast<long long>(c.result.after));
        if (style.stats.matched || style.events.events[SM99_DODGE] || style.events.events[SM99_PERFECT_EVADE])
            LogLine("[STYLE P1] frame=%llu hp_out=%u hp_in=%u dodge=%u evade=%u rank=%d bar=%d trusted=%d",
                    static_cast<unsigned long long>(g_arbiter_tick_id),
                    style.stats.matched-style.stats.matched_incoming,style.stats.matched_incoming,
                    style.events.events[SM99_DODGE],style.events.events[SM99_PERFECT_EVADE],
                    style.rank.rank,style.view.bar,style.rank.trusted?1:0);
    }
#endif
    PublishUiSnapshot(player, guard, frame_state);
#if YMR_LIVING99_OBSERVE
    if (g_config.enable_living99_observe) {
        const unsigned living_busy=unsigned(g_morph.IsMorphActive()) | (unsigned(g_morph.IsPlayerFullyHidden())<<1)
            | (unsigned(g_burst_ctrl.IsActive())<<2) | (unsigned(g_gs_revival.HasPendingCast())<<3)
            | (unsigned(g_gs_revival.IsTalismanCastActive())<<4) | (unsigned(g_gs_revival.HasActiveGsSummon())<<5)
            | (unsigned(g_burst_ctrl.HasPendingRetaliation())<<6);
#if YMR_STYLE_CAPTURE
        const auto& living_rank=g_style_rank;
#else
        const c1style::RankSnapshot living_rank{};
#endif
        g_living99.Tick(g_arbiter_tick_id,reinterpret_cast<std::uintptr_t>(player),
            guard==yokai::WatchdogReason::None && frame_state==1u && std::isfinite(delta_frames_60)
            && delta_frames_60>0.0f,living_busy,living_rank,&LogLine
#if YMR_LIVING99_SHADOW && YMR_STYLE_CAPTURE
            ,delta_frames_60,&g_style.state()
#endif
            );
    }
#endif
}

// ---------------------------------------------------------------------------
// SafetyHook Callbacks
// ---------------------------------------------------------------------------

void OnInputGatewayMidHook(SafetyHookContext& ctx) {
#if YMR_LIVING99_OBSERVE
    const auto living_before = g_config.enable_living99_observe ? g_living99.Input(ctx) : decltype(g_living99.Input(ctx)){};
#endif
    g_input_gw.HandleMidHook(
        ctx,
        g_morph.IsMorphActive(),
        g_config,
        g_api.fn_is_in_ranged_aim,
        &g_input_phys_api,
        g_gs_revival.TriggerMode());
#if YMR_LIVING99_OBSERVE
    if (g_config.enable_living99_observe) {
        g_living99.KeysSeen(living_before,g_living99.Input(ctx),&LogLine);
    }
#endif
}

void OnUiInputAfterPollMidHook(SafetyHookContext& ctx) {
    const bool shrine_open = SafeIsShrineMenuOpen();
    yokai::InputAimGateway::HandleUiInputAfterPollMidHook(
        ctx, shrine_open, g_config, g_ui_bridge, g_dx12_overlay.IsWndProcInstalled());
}

void OnGameMainTickMidHook(SafetyHookContext& ctx) {
    yokai::ActionArbiter::BeginFrame(++g_arbiter_tick_id);
    yokai::P2CombatDispatch combat{g_morph, g_burst_ctrl, g_gs_revival, g_input_gw,
                                   g_stat_scaler, g_api, g_burst_api, g_gs_api};
    const bool any_yokai_combat =
        g_config.enable_yokai_morph || g_config.enable_burst_counter || g_config.enable_classic_gs_revival;
    const auto request = any_yokai_combat ? combat.Pick() : yokai::P2CombatDispatch::Request::None;
    if (g_config.enable_yokai_morph) {
        g_morph.OnGameMainTickMidHook(ctx, g_api, g_input_gw);
    }
    const uint32_t frame_state = SafeReadFrameState(ctx.rsi);
    const float delta_frames_60 = ctx.xmm6.f32[0];
    TickV4Systems(frame_state, delta_frames_60, combat, request);
}

void OnCharSubmitRenderPostHideMidHook(SafetyHookContext& ctx) {
    g_morph.HandleCharSubmitRenderPostHide(ctx, g_api);
}

void OnOnmyoBoxCalcStatAfterSlot0MidHook(SafetyHookContext& ctx) {
    (void)g_stat_scaler.HandleOnmyoBoxCalcStatAfterSlot0_1AB3C44(ctx);
}

void OnMasterDamageStatScaleMidHook(SafetyHookContext& ctx) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    (void)g_stat_scaler.HandleMasterDamageMidHook(ctx, g_api.summon, local_player, g_config);
}

void OnMasterDamageScaleDRMidHook(SafetyHookContext& ctx) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    const float burst_dr = g_burst_ctrl.GetIncomingDamageMultiplier(local_player);
    g_morph.HandleMasterDamageScaleDR(ctx, local_player, burst_dr);
}

void OnApplyHpDamageMidHook(SafetyHookContext& ctx) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    const float burst_dr = g_burst_ctrl.GetIncomingDamageMultiplier(local_player);
    g_morph.HandleApplyHpDamageDR(ctx, local_player, burst_dr);
}

void OnProcessHitResultSuperArmorMidHook(SafetyHookContext& ctx) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    const bool burst_sa = g_burst_ctrl.HasActiveSuperArmor(local_player);
    g_morph.HandleProcessHitResultSuperArmor(ctx, local_player, burst_sa);
}

void OnHitAcceptGrabBlockMidHook(SafetyHookContext& ctx) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    bool burst_grab = g_burst_ctrl.HasActiveGrabImmunity(local_player);
    // Verified v3.0.1.0 (@ 0x0121B15B): ctx.rdi = resolved attacker Character*, ctx.rbx = defender.
    // Never drop Red Burst grabs during Feral/Phantom active window at H09 so H15 (78A7FE) can counter them!
    if (burst_grab && !g_morph.IsMorphActive() && ctx.rdi != 0u &&
        (g_burst_ctrl.IsFeralActiveWindow() || g_burst_ctrl.IsPhantomParryWindow()) &&
        yokai::BurstCounterController::IsActorInRedBurst(g_burst_api, reinterpret_cast<void*>(ctx.rdi))) {
        burst_grab = false;
    }
    g_morph.HandleHitAcceptGrabBlock(ctx, g_api, local_player, burst_grab);
}

bool __fastcall OnGrabStartDetour(void* attacker_fsm, void* target_char, uint64_t arg3) {
    void* const local_player = g_cached_local_player.load(std::memory_order_acquire);
    const bool burst_grab = g_burst_ctrl.HasActiveGrabImmunity(local_player);
    if (g_morph.ShouldBlockGrabStart(target_char, local_player, burst_grab)) {
        return false;
    }
#if YMR_LIVING99_OBSERVE
    const bool accepted=g_hook_grab_start.call<bool>(attacker_fsm, target_char, arg3);
    if (g_config.enable_living99_observe && target_char==local_player && local_player) {
        g_living99.Grab(reinterpret_cast<std::uintptr_t>(attacker_fsm),
                        reinterpret_cast<std::uintptr_t>(local_player),accepted,&LogLine);
    }
    return accepted;
#else
    return g_hook_grab_start.call<bool>(attacker_fsm, target_char, arg3);
#endif
}

void OnHitResultCanHitGateMidHook(SafetyHookContext& ctx) {
    // Layer B: drop any in-flight / residual hit from a dissolving Yokai child first
    if (g_config.enable_yokai_morph && g_morph.HandleHitResultCanHitGateDissolve_78A7FE(ctx, g_api)) {
#if YMR_STYLE_CAPTURE
        if (g_config.enable_style_meter && g_style_ready.load(std::memory_order_acquire)) g_style.Ea1(0);
#endif
        return;
    }
#if YMR_STYLE_CAPTURE
    if (g_config.enable_style_meter && g_style_ready.load(std::memory_order_acquire))
        g_style.Gate(g_burst_api,ctx.rbx,(ctx.rax&0xffu)!=0,StyleActorOccupied());
#endif
    // Burst Counter zero-damage Red Burst intercept (Feral / Phantom) -> queues next-tick retaliation
    if (g_config.enable_burst_counter) {
        (void)g_burst_ctrl.HandleHitResultCanHitGate_78A7FE(ctx, g_burst_api);
    }
}

void OnSpawnActorHitboxMidHook(SafetyHookContext& ctx) {
    void* const actor = reinterpret_cast<void*>(ctx.rcx);
    g_burst_ctrl.NotifyActorHitboxSpawned(actor);
    g_gs_revival.NotifyActorHitboxSpawned(actor);
    (void)g_morph.HandleHitboxCreateMidHook(ctx);
}

void OnShapeHitboxCreateMidHook(SafetyHookContext& ctx) {
    (void)g_morph.HandleHitboxCreateMidHook(ctx);
}

void OnBurstBreakCheck327432MidHook(SafetyHookContext& ctx) {
    (void)g_burst_ctrl.HandleAfterBurstBreakCheck_327432(ctx, g_burst_api, g_api);
}

void OnBurstBreakReact327D0AMidHook(SafetyHookContext& ctx) {
    (void)g_burst_ctrl.HandleBurstBreakReact_327D0A(ctx);
}

void OnBurstBreakDmg795CA4MidHook(SafetyHookContext& ctx) {
    (void)g_burst_ctrl.HandleMasterDamageBurstBreak_795CA4(ctx, g_burst_api);
}

void OnReiryokuAddMidHook(SafetyHookContext& ctx) {
    yokai::SummonReiryokuManager::HandleAddReiryokuMidHook(ctx, g_api.summon, g_config);
}

bool InstallMidHook(SafetyHookMid& slot, uintptr_t addr, safetyhook::MidHookFn fn, const char* label) {
    auto created = safetyhook::MidHook::create(addr, fn);
    if (!created.has_value()) {
        LogLine("ERROR: SafetyHookMid failed on %s (0x%llX).", label, static_cast<unsigned long long>(addr));
        return false;
    }
    slot = std::move(*created);
    LogLine("Installed MidHook: %s @ 0x%llX", label, static_cast<unsigned long long>(addr));
    return true;
}

void InstallOptionalMidHook(SafetyHookMid& slot, uintptr_t addr, safetyhook::MidHookFn fn, const char* label) {
    if (addr == 0u) {
        LogLine("[WARN] Optional v4.0 MidHook skipped (AOB unresolved): %s", label);
        return;
    }
    auto created = safetyhook::MidHook::create(addr, fn);
    if (!created.has_value()) {
        LogLine("[WARN] Optional v4.0 SafetyHookMid failed on %s (0x%llX); fallback active.",
                label, static_cast<unsigned long long>(addr));
        return;
    }
    slot = std::move(*created);
    LogLine("Installed v4.0 MidHook: %s @ 0x%llX", label, static_cast<unsigned long long>(addr));
}

} // namespace

extern "C" __declspec(dllexport) bool nioh3_plugin_initialize(const Nioh3PluginInitializeParam* param) {
    try {
        const auto plugins_dir = ResolvePluginsDirectory(param);
        const auto log_path = plugins_dir.empty()
                                  ? std::filesystem::path(L"YokaiMorphRevival.log")
                                  : (plugins_dir / L"YokaiMorphRevival.log");
        const auto ini_path = plugins_dir.empty()
                                  ? std::filesystem::path(L"YokaiMorphRevival.ini")
                                  : (plugins_dir / L"YokaiMorphRevival.ini");
        const auto json_path = plugins_dir.empty()
                                   ? std::filesystem::path(L"YokaiMorphRevival_soul_cores_84.json")
                                   : (plugins_dir / L"YokaiMorphRevival_soul_cores_84.json");
        g_loadout_path = plugins_dir.empty()
                             ? std::filesystem::path(L"YokaiMorphRevival_loadout.json")
                             : (plugins_dir / L"YokaiMorphRevival_loadout.json");

        OpenLogFile(log_path);
        LogLine("================================================================");
        LogLine("%s v%s initializing (Nioh 3 Yokai & Ultimate GS Revival v4.1)", kPluginName, kPluginVersion);

        if (param == nullptr) {
            LogLine("ERROR: Nioh3PluginInitializeParam is null. Aborting safely.");
            return false;
        }

        LogLine(
            "Loader API: %u (expected %u) | Game version: %u.%u.%u.%u (%s)",
            param->loader_api_version,
            NIOH3_PLUGIN_API_VERSION,
            param->game_version_major,
            param->game_version_minor,
            param->game_version_patch,
            param->game_version_build,
            param->game_version_string ? param->game_version_string : "<null>");

        if (param->loader_api_version != NIOH3_PLUGIN_API_VERSION) {
            LogLine("ERROR: Unsupported loader API version %u. Aborting safely.", param->loader_api_version);
            return false;
        }

        if (param->game_version_major != yokai::kExpectedGameMajor ||
            param->game_version_minor != yokai::kExpectedGameMinor ||
            param->game_version_patch != yokai::kExpectedGamePatch ||
            param->game_version_build != yokai::kExpectedGameBuild) {
            LogLine(
                "ERROR: Game version mismatch (expected %u.%u.%u.%u). Refusing to hook.",
                yokai::kExpectedGameMajor,
                yokai::kExpectedGameMinor,
                yokai::kExpectedGamePatch,
                yokai::kExpectedGameBuild);
            return false;
        }

        bool found_ini = false;
        g_config = yokai::LoadPluginConfigFromFile(ini_path, &found_ini);
        LogLine(
            "Config (%s): Enabled=%d AimMode=%s DoubleTapMs=%u LegacyKeybinds=%d SlotOverrides=[%u,%u,%u,%u] DR=%.2f SA=%d GrabImm=%d VFX=%d Steer=%d CostScale=%.2f Timeout=%.1fs",
            found_ini ? "INI loaded" : "defaults",
            g_config.enabled ? 1 : 0,
            yokai::AimModeToString(g_config.aim_mode),
            g_config.aim_double_tap_window_ms,
            g_config.use_legacy_v2_keybinds ? 1 : 0,
            g_config.slot_override_core_id[0],
            g_config.slot_override_core_id[1],
            g_config.slot_override_core_id[2],
            g_config.slot_override_core_id[3],
            g_config.morph_damage_multiplier,
            g_config.enable_super_armor ? 1 : 0,
            g_config.enable_grab_immunity ? 1 : 0,
            g_config.enable_morph_vfx ? 1 : 0,
            g_config.enable_morph_steering ? 1 : 0,
            g_config.reiryoku_cost_scale,
            g_config.morph_timeout_sec);
        LogLine(
            "Config v4.1.1: StatScale=%d([%.2f,%.2f]) KashaDrain=%.2f Burst=%d(int=%u,bruteDR=%.2f) UltGS=%d(int=%u,scale=%.2f,talismanCancel=%d) CancelDissolve=%uf OrbAnchor=(%.4f,%.4f,%.2f) RefinedFilter=%d KBM=[mod=%u,slots=%u/%u/%u,burst=%u,ult=%u,menu=%u]",
            g_config.enable_soul_core_stat_scaling ? 1 : 0,
            g_config.soul_core_stat_scale_min,
            g_config.soul_core_stat_scale_max,
            g_config.kasha_life_drain_pct,
            g_config.enable_burst_counter ? 1 : 0,
            g_config.burst_cost_int,
            g_config.burst_counter_brute_dr,
            g_config.enable_classic_gs_revival ? 1 : 0,
            g_config.ult_gs_cost_int,
            g_config.classic_gs_cost_scale,
            g_config.talisman_kipulse_cancel_enabled ? 1 : 0,
            g_config.cancel_dissolve_frames,
            g_config.hud_orb_anchor_x,
            g_config.hud_orb_anchor_y,
            g_config.hud_orb_scale,
            g_config.default_filter_refined_only ? 1 : 0,
            g_config.kbm_yokai_mod_key,
            g_config.kbm_slot_keys[0],
            g_config.kbm_slot_keys[1],
            g_config.kbm_slot_keys[2],
            g_config.kbm_burst_key,
            g_config.kbm_ult_gs_key,
            g_config.kbm_shrine_menu_key);

        g_catalog.ResetToEmbeddedDefaults();
        yokai::CatalogLoadSummary cat_sum{};
        (void)g_catalog.LoadJsonOverridesFromFile(json_path, &cat_sum);
        LogLine(
            "SoulCoreCatalog: total=%zu usable=%zu refined=%zu morph=%zu summon=%zu steerable=%zu json_loaded=%d overrides=%zu%s%s",
            yokai::kSoulCoreCatalogCount,
            cat_sum.usable_count,
            cat_sum.refined_count,
            cat_sum.morph_count,
            cat_sum.summon_count,
            cat_sum.steerable_count,
            cat_sum.json_loaded ? 1 : 0,
            cat_sum.overrides_applied,
            cat_sum.warning.empty() ? "" : " note=",
            cat_sum.warning.c_str());

        g_loadout.ResetToDefaults();
        bool found_loadout = false;
        std::string loadout_err;
        if (g_loadout.LoadFromFile(g_loadout_path, &found_loadout, &loadout_err)) {
            LogLine(
                "LoadoutStore: loaded %ls (Slots=[%u,%u,%u], BurstForm=%s, ActiveGS=%u, GsMode=%s)",
                g_loadout_path.c_str(),
                g_loadout.State().slots[0].soul_core_id,
                g_loadout.State().slots[1].soul_core_id,
                g_loadout.State().slots[2].soul_core_id,
                yokai::BurstFormToString(g_loadout.State().burst_form),
                g_loadout.State().active_gs_id,
                yokai::GsTriggerModeToString(g_loadout.State().gs_trigger_mode));
        } else if (found_loadout) {
            LogLine("[WARN] LoadoutStore parse error (%s); using v4.0 Top-10 defaults.", loadout_err.c_str());
        } else {
            LogLine(
                "LoadoutStore: fresh install defaults active (Slots=[%u,%u,%u], ActiveGS=%u Ame-no-Mitori, GsMode=%s).",
                g_loadout.State().slots[0].soul_core_id,
                g_loadout.State().slots[1].soul_core_id,
                g_loadout.State().slots[2].soul_core_id,
                g_loadout.State().active_gs_id,
                yokai::GsTriggerModeToString(g_loadout.State().gs_trigger_mode));
        }

        LogLine("[J1-P2] guardian_route=1 burst_motion=1 single_dispatch=1");
        LogLine("[J1-P1] YokaiMatchNativeCost=%d RC2=4.1.1", g_config.yokai_match_native_cost ? 1 : 0);
        LogLine("[C1-P2] Wave11=1 UnifiedCostScale=%s (SoulCore/Burst/GS=%.1fx, KbmDoubleTapMod=1, CostReceipt=1, TalismanFast75=0x2983->0x2989+0x2988, Mitori=WorldGroundBolts4CE90C, PhantomCleanHold=1, DualStyleLoadout=Samurai+Ninja, ProjSafeUnmorph=1, DeferredDespawn=1, GrowthCurveW10=1, YashaW11=1, YokaiTrace=1)",
                g_config.yokai_match_native_cost ? "native10x" : "legacy5x",
                g_config.yokai_match_native_cost ? 10.0f : 5.0f);

        const bool ui_is_en = yokai::ResolveEffectiveLanguageIsEnglish(g_config.language);
#if YMR_STYLE_CAPTURE
        C1StyleSetLanguage(
            g_config.language == yokai::UiLanguage::En ? 1 :
            (g_config.language == yokai::UiLanguage::Zh ? 2 : 0));
#endif
        const bool any_yokai_combat =
            g_config.enable_yokai_morph || g_config.enable_burst_counter || g_config.enable_classic_gs_revival;
        const bool want_style_meter = g_config.enable_style_meter;
        const bool want_living99    = g_config.enable_living99_observe;
        LogLine(
            "Config v2: Language=%s(effective=%s) EnableYokaiMorph=%d EnableBurstCounter=%d EnableGuardianSpirit=%d EnableStyleMeter=%d EnableLiving99Observe=%d EnableKbmLAltRemap=%d",
            yokai::UiLanguageToString(g_config.language),
            ui_is_en ? "en" : "zh",
            g_config.enable_yokai_morph ? 1 : 0,
            g_config.enable_burst_counter ? 1 : 0,
            g_config.enable_classic_gs_revival ? 1 : 0,
            g_config.enable_style_meter ? 1 : 0,
            g_config.enable_living99_observe ? 1 : 0,
            g_config.enable_kbm_lalt_remap ? 1 : 0);

        if (!g_config.enabled) {
            LogLine("Plugin disabled via YokaiMorphRevival.ini (Enabled=0). Zero hooks installed.");
            return true;
        }
        if (!any_yokai_combat && !want_style_meter && !want_living99) {
            LogLine("All runtime features disabled via YokaiMorphRevival.ini ([Features]). Zero hooks installed.");
            return true;
        }

        const auto mod = yokai::GetMainModuleTextInfo();
        if (!mod.valid) {
            LogLine("ERROR: Failed to parse Nioh3.exe PE headers / .text section.");
            return false;
        }
        LogLine(
            "Nioh3.exe: base=0x%llX SizeOfImage=0x%08X .text RVA=0x%08X size=0x%08X",
            static_cast<unsigned long long>(mod.module_base),
            mod.image_size,
            mod.text_rva,
            mod.text_size);

        const std::span<const uint8_t> text_span(
            reinterpret_cast<const uint8_t*>(mod.module_base + mod.text_rva),
            mod.text_size);

        yokai::ResolvedAddresses resolved{};
        const bool all_mandatory_ok = yokai::ResolveAllAobs(
            text_span,
            mod.text_rva,
            mod.module_base,
            mod.image_size,
            /*verify_masked_uniqueness=*/false,
            /*check_global_bounds=*/true,
            resolved);

        for (const auto& e : resolved.entries) {
            if (!e.ok || g_config.enable_debug_log) {
                LogLine(
                    "[AOB] %-42s [%s%s] matches=%zu rva=0x%08X (expected 0x%08X) %s",
                    e.name,
                    e.source,
                    e.optional ? ",opt" : "",
                    e.exact_matches,
                    e.resolved_rva,
                    e.expected_rva,
                    e.ok ? "OK" : (e.optional ? "OPT_FALLBACK" : "FAIL"));
            }
        }

        if (!all_mandatory_ok) {
            LogLine(
                "ERROR: Mandatory AOB verification failed (%zu/%zu mandatory, %zu/%zu total resolved). Aborting safely.",
                resolved.mandatory_resolved,
                yokai::kCoreMandatoryAobCount,
                resolved.resolved_count,
                yokai::kRequiredAobCount);
            return false;
        }
        LogLine(
            "AOB verification passed: %zu/%zu total (%zu/%zu core mandatory, %zu/%zu v4.0 optional) + 11 RIP anchors + EnemyIter_Next (0x%08X).",
            resolved.resolved_count,
            yokai::kRequiredAobCount,
            resolved.mandatory_resolved,
            yokai::kCoreMandatoryAobCount,
            resolved.optional_resolved,
            resolved.optional_total,
            resolved.rva_enemy_iter_next);

        // Bind APIs & controllers BEFORE activating hooks
        g_api.BindFromResolved(resolved);
#if YMR_LIVING99_OBSERVE
        if (want_living99) {
            if (c1living::MatchesBuild(mod.module_base,mod.image_size)) {
                g_living99.Bind(mod.module_base+0x4A3CB80u);
                LogLine("[99 P1] observe=1 rules=0 game_writes=0 input=1:AE,2:14");
            } else {
                LogLine("[99 P1] observe=0 rules=0 layout_mismatch");
            }
        } else {
            LogLine("[99 P1] observe=0 disabled_by_ini (EnableLiving99Observe=0)");
        }
#endif
        g_owned_inv_api.BindFromResolved(resolved);
        g_burst_api.BindFromResolved(resolved);
        g_gs_api.BindFromResolved(resolved);

        // Corrected v4.0 3-device physical map bindings (note legacy enum names in AobId:
        //   KBM_IsKeyHeld = 0x004324DC = PS/DInput (+0x48/+0x88)
        //   RawDev_IsHeld_XInput_2974344 = 0x02974344 = Xbox/XInput (+0x188/+0x1C8)
        //   Gamepad_IsKeyHeld = 0x004340BC = KBM (+0x2C8/+0x308)!)
        g_input_phys_api = yokai::InputPhysicalApi{};
        g_input_phys_api.p_g_input_manager        = reinterpret_cast<void* const*>(resolved.addr_g_input_manager);
        g_input_phys_api.fn_ps_is_key_held        = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::KBM_IsKeyHeld));
        g_input_phys_api.fn_ps_is_key_pressed     = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::KBM_IsKeyJustPressed));
        g_input_phys_api.fn_xinput_is_key_held    = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::RawDev_IsHeld_XInput_2974344));
        g_input_phys_api.fn_xinput_is_key_pressed = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::RawDev_IsJustPressed_XInput_2974B7C));
        g_input_phys_api.fn_kbm_is_key_held       = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::Gamepad_IsKeyHeld));
        g_input_phys_api.fn_kbm_is_key_pressed    = reinterpret_cast<yokai::RawPhysKeyQueryFn>(resolved.Addr(yokai::AobId::Gamepad_IsKeyJustPressed));
        g_input_phys_api.use_direct_map_read      = true;

        g_ui_bridge.Reset();
        g_ui_bridge.SetUiIsEnglish(ui_is_en);
        g_ui_bridge.SetOverlayEnabled(g_config.enable_overlay_ui && (any_yokai_combat || want_style_meter));
        g_ui_bridge.SetFilterRefinedOnly(g_config.default_filter_refined_only);
        g_ui_bridge.PublishClassicGsCatalog(yokai::BuildClassicGsViews(g_config));

        g_input_gw.Reset();
        g_input_gw.SetLogSink(&MorphLogSink);
        g_input_gw.SetUiBridge(&g_ui_bridge);
        g_input_gw.SetImmediateMorphCancelCallback(&OnImmediateMorphCancel, nullptr);

        g_stat_scaler.Reset();
        g_owned_inv.Clear();
        yokai::ActionArbiter::Reset();
        g_arbiter_tick_id = 0u;
        g_morph.Configure(g_config, &g_catalog, &MorphLogSink);
        g_morph.SetV3Systems(&g_owned_inv, &g_loadout, &g_stat_scaler);

        g_active_combat_style      = yokai::CombatStyle::Samurai;
        g_has_synced_combat_style  = false;
        g_pending_burst_style_sync = false;
        g_pending_gs_style_sync    = false;

        g_burst_ctrl.Configure(g_config, &MorphLogSink);
        g_burst_ctrl.Reset();
        g_burst_ctrl.SetActiveForm(g_loadout.State().Profile(yokai::CombatStyle::Samurai).burst_form);

        g_gs_revival.Configure(g_config, &MorphLogSink);
        g_gs_revival.Reset(g_gs_api, /*unload_assets=*/false);
        g_gs_revival.SetActiveGsId(g_loadout.State().Profile(yokai::CombatStyle::Samurai).active_gs_id);
        g_gs_revival.SetStandbyGsId(g_loadout.State().Profile(yokai::CombatStyle::Ninja).active_gs_id);
        g_gs_revival.SetTriggerMode(g_loadout.State().gs_trigger_mode);

        // Install mandatory core SafetyHooks atomically (full rollback if any fails),
        // respecting [Features] runtime toggles so disabled subsystems install zero hooks!
        if (!InstallMidHook(
                g_hook_gamemain_tick,
                resolved.Addr(yokai::AobId::GameMain_Tick_PostPlayer_39e5ab),
                &OnGameMainTickMidHook,
                "GameMain_Tick_PostPlayer_39e5ab")) {
            ResetAllHooks();
            return false;
        }

        if (any_yokai_combat || want_living99) {
            if (!InstallMidHook(
                    g_hook_input_gateway,
                    resolved.Addr(yokai::AobId::PlayerInputCtrl_MidHook_AimGateway),
                    &OnInputGatewayMidHook,
                    "PlayerInputCtrl_MidHook_AimGateway")) {
                ResetAllHooks();
                return false;
            }
            const uintptr_t grab_start_addr = resolved.Addr(yokai::AobId::Grab_Start);
            auto grab_hook = safetyhook::InlineHook::create(grab_start_addr, &OnGrabStartDetour);
            if (!grab_hook.has_value()) {
                LogLine("ERROR: SafetyHookInline failed on Grab_Start (0x%llX).",
                        static_cast<unsigned long long>(grab_start_addr));
                ResetAllHooks();
                return false;
            }
            g_hook_grab_start = std::move(*grab_hook);
            LogLine("Installed InlineHook: Grab_Start @ 0x%llX", static_cast<unsigned long long>(grab_start_addr));
        }

        if (any_yokai_combat) {
            if (!InstallMidHook(
                    g_hook_ui_input_poll,
                    resolved.Addr(yokai::AobId::UI_InputMgr_AfterPoll_4354AF),
                    &OnUiInputAfterPollMidHook,
                    "UI_InputMgr_AfterPoll_4354AF") ||
                !InstallMidHook(
                    g_hook_render_hide,
                    resolved.Addr(yokai::AobId::Char_SubmitRender_PostHide_404d7c),
                    &OnCharSubmitRenderPostHideMidHook,
                    "Char_SubmitRender_PostHide_404d7c") ||
                !InstallMidHook(
                    g_hook_stat_scaler,
                    resolved.Addr(yokai::AobId::MasterDamage_ScaleOutgoingAndDR_7960B5),
                    &OnMasterDamageStatScaleMidHook,
                    "MasterDamage_ScaleOutgoingAndDR_7960B5") ||
                !InstallMidHook(
                    g_hook_master_dr,
                    resolved.Addr(yokai::AobId::MasterDamage_ScaleDR_7962bb),
                    &OnMasterDamageScaleDRMidHook,
                    "MasterDamage_ScaleDR_7962bb") ||
                !InstallMidHook(
                    g_hook_apply_hp_dr,
                    resolved.Addr(yokai::AobId::ApplyHpDamage),
                    &OnApplyHpDamageMidHook,
                    "ApplyHpDamage") ||
                !InstallMidHook(
                    g_hook_super_armor,
                    resolved.Addr(yokai::AobId::ProcessHitResult_SuperArmor_327c9f),
                    &OnProcessHitResultSuperArmorMidHook,
                    "ProcessHitResult_SuperArmor_327c9f") ||
                !InstallMidHook(
                    g_hook_grab_block,
                    resolved.Addr(yokai::AobId::HitAccept_GrabBlock_117a99f),
                    &OnHitAcceptGrabBlockMidHook,
                    "HitAccept_GrabBlock_117a99f")) {
                ResetAllHooks();
                return false;
            }
        }

        if (g_config.enable_burst_counter) {
            if (!InstallMidHook(
                    g_hook_burst_check_327432,
                    resolved.Addr(yokai::AobId::ProcessHitResult_AfterBurstBreakCheck_327432),
                    &OnBurstBreakCheck327432MidHook,
                    "ProcessHitResult_AfterBurstBreakCheck_327432") ||
                !InstallMidHook(
                    g_hook_burst_react_327D0A,
                    resolved.Addr(yokai::AobId::ProcessHitResult_BurstBreakReact_327D0A),
                    &OnBurstBreakReact327D0AMidHook,
                    "ProcessHitResult_BurstBreakReact_327D0A") ||
                !InstallMidHook(
                    g_hook_burst_dmg_795CA4,
                    resolved.Addr(yokai::AobId::MasterDamage_AfterBurstBreakCheck_795CA4),
                    &OnBurstBreakDmg795CA4MidHook,
                    "MasterDamage_AfterBurstBreakCheck_795CA4")) {
                ResetAllHooks();
                return false;
            }
        }

        // Install v4.0 MidHooks (with safe optional fallback logging):
        //  1. Yang-Slot-0 Isolation (OnmyoBox_CalcStat_AfterSlot0_1AB3C44)
        //  2. Zero-Damage Red Burst Intercept + Dissolving Child Hit Drop + Style Gate (HitResult_CanHit_Gate_78A7FE)
        //  3. Zero-Phantom-Hit Hitbox Creation Block (SpawnActorHitbox_2B7F30 & ShapeHitboxCreate_5CA5D8)
        if (any_yokai_combat) {
            InstallOptionalMidHook(
                g_hook_slot0_isolation,
                resolved.Addr(yokai::AobId::OnmyoBox_CalcStat_AfterSlot0_1AB3C44),
                &OnOnmyoBoxCalcStatAfterSlot0MidHook,
                "OnmyoBox_CalcStat_AfterSlot0_1AB3C44");
        }
        if (any_yokai_combat || want_style_meter) {
            InstallOptionalMidHook(
                g_hook_can_hit_gate,
                resolved.Addr(yokai::AobId::HitResult_CanHit_Gate_78A7FE),
                &OnHitResultCanHitGateMidHook,
                "HitResult_CanHit_Gate_78A7FE");
        }
        if (any_yokai_combat) {
            InstallOptionalMidHook(
                g_hook_spawn_actor_hitbox,
                resolved.Addr(yokai::AobId::SpawnActorHitbox_2B7F30),
                &OnSpawnActorHitboxMidHook,
                "SpawnActorHitbox_2B7F30");
            InstallOptionalMidHook(
                g_hook_shape_hitbox_create,
                resolved.Addr(yokai::AobId::ShapeHitboxCreate_5CA5D8),
                &OnShapeHitboxCreateMidHook,
                "ShapeHitboxCreate_5CA5D8");
        }

        if (g_config.enable_yokai_morph && g_config.reiryoku_gain_bonus_scale != 1.0f) {
            if (!InstallMidHook(
                    g_hook_reiryoku_gain,
                    resolved.Addr(yokai::AobId::ReiryokuMgr_AddReiryoku),
                    &OnReiryokuAddMidHook,
                    "ReiryokuMgr_AddReiryoku")) {
                ResetAllHooks();
                return false;
            }
        }

#if YMR_STYLE_CAPTURE
        if (want_style_meter) {
            // Enable all three readers together. Leave C1 playable if either cannot attach.
            if (g_hook_can_hit_gate && g_burst_api.fn_hit_result_resolve_owner &&
                c1style::native::SettlementLayout(resolved.module_base,resolved.image_size)) {
                InstallOptionalMidHook(g_before_hp,resolved.module_base+0x93147f,&BeforeCombatHp,"StyleP1_CommitBefore");
                if (g_before_hp) InstallOptionalMidHook(g_after_hp,resolved.module_base+0x93148b,&AfterCombatHp,"StyleP1_CommitAfter");
            }
            if (g_before_hp && g_after_hp)
                InstallOptionalMidHook(g_ea1_reason,resolved.module_base+0x682896,&OnEa1Reason,"StyleP1_EA1Cause");
            if (g_before_hp && g_after_hp && g_ea1_reason) {
                g_style_session_slot=resolved.module_base+0x4A3CB80;
                g_style_ready.store(true,std::memory_order_release);
                LogLine("[STYLE P1] EA1 witness, observation only, no action or cost writes");
#if YMR_LIVING99_OBSERVE && YMR_LIVING99_SHADOW
                if (want_living99) {
                    if (c1living::FeeLayout(resolved.module_base,resolved.image_size)) {
                        const auto base=resolved.module_base;
                        InstallOptionalMidHook(g_fee_start,base+0x71a169,&OnFeeStart,"Living99_StartValue");
                        if (g_fee_start) InstallOptionalMidHook(g_fee_debit,base+0x71acbd,&OnFeeDebit,"Living99_DebitValue");
                        if (g_fee_debit) InstallOptionalMidHook(g_fee_leave,base+0x71a61f,&OnFeeLeave,"Living99_NativeExit");
                        if (g_fee_start && g_fee_debit && g_fee_leave) g_fee_image.store(base,std::memory_order_release);
                        else DropFeeReaders();
                    }
                    LogLine("[99R BOOT] readers=%u writes=0 window_ms=4000",g_fee_image.load()?3u:0u);
                }
#endif
            } else {
                g_ea1_reason.reset(); g_after_hp.reset(); g_before_hp.reset();
                LogLine("[STYLE P1] unavailable, combat unchanged");
            }
        } else {
            LogLine("[STYLE P1] disabled via YokaiMorphRevival.ini (EnableStyleMeter=0).");
        }
#endif
        if (g_config.enable_overlay_ui && (any_yokai_combat || want_style_meter)) {
            const auto assets_dir = plugins_dir.empty()
                                        ? std::filesystem::path(L"YokaiMorphRevival_assets")
                                        : (plugins_dir / L"YokaiMorphRevival_assets");
            if (!g_dx12_overlay.Initialize(&g_ui_bridge, assets_dir, &MorphLogSink, /*enabled=*/true)) {
                LogLine("[WARN] DX12 Overlay Hook did not initialize; continuing cleanly without HUD/Shrine overlay.");
            } else {
                LogLine("DX12 Overlay Hook worker started (assets=%ls).", assets_dir.c_str());
            }
        } else {
            LogLine("DX12 Overlay UI disabled via YokaiMorphRevival.ini (EnableOverlayUI=0).");
        }

        LogLine("%s v%s initialized successfully.", kPluginName, kPluginVersion);
        return true;
    } catch (...) {
        ResetAllHooks();
        LogLine("ERROR: Unhandled exception during initialization. Rolled back all hooks.");
        return false;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_self_module = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        g_dx12_overlay.Shutdown(/*from_dll_detach=*/true);
        if (lpReserved == nullptr) {
            g_burst_ctrl.Reset();
            g_gs_revival.Reset(g_gs_api, /*unload_assets=*/true);
            g_morph.Shutdown(g_api);
            ResetAllHooks();
            CloseLogFile();
        }
    }
    return TRUE;
}
