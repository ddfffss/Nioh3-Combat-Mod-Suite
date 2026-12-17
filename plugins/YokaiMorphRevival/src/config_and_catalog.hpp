#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

#include "soul_cores_84_default.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

enum class AimMode : uint8_t {
    DoubleTapLT_Or_LTL3 = 0, // v4.0 default: Double-Tap & Hold LT (280ms) + LT+L3 fallback
    Toggle_LTRT         = 1,
    HoldLT_TapRT        = 2, // Legacy v2/v3 opt-in mode
};

[[nodiscard]] const char* AimModeToString(AimMode mode) noexcept;
[[nodiscard]] const char* CoreModeToString(CoreMode mode) noexcept;
[[nodiscard]] const char* KbmPhysKeyToIconId(uint32_t phys_key_id) noexcept;
[[nodiscard]] uint32_t    ParseKbmKeyNameOrId(std::string_view sv, uint32_t fallback) noexcept;
[[nodiscard]] bool        ResolveEffectiveLanguageIsEnglish(UiLanguage lang) noexcept;
[[nodiscard]] std::string BuildDefaultSoulCoreSummaryEn(uint32_t soul_core_id, std::string_view name_en, bool usable);

struct PluginConfig {
    bool     enabled                  = true;
    AimMode  aim_mode                 = AimMode::DoubleTapLT_Or_LTL3;
    uint32_t slot_override_core_id[4] = {0u, 0u, 0u, 0u};
    bool     enable_slot4_lt_a        = false;
    bool     yokai_match_native_cost  = false; // Unified 10x native Reiryoku alignment (Soul Core + Burst + GS).
    float    morph_damage_multiplier  = 0.50f;
    bool     enable_super_armor       = true;
    bool     enable_grab_immunity     = true;
    bool     enable_morph_vfx         = true;
    bool     enable_morph_steering    = true;
    float    steer_rate_deg_per_sec   = 180.0f;
    float    reiryoku_cost_scale      = 1.0f;
    float    reiryoku_gain_bonus_scale = 1.0f;
    float    morph_timeout_sec        = 10.0f;
    bool     enable_debug_log         = false;
    uint32_t log_first_n_morphs       = 200u;

    // Phase-1 v2.0.0 Nioh 2 Feel Upgrades (all toggleable with safe defaults)
    bool     enable_lock_on_snap           = true;
    bool     enable_lock_on_homing         = true;
    float    lock_on_max_distance_cm       = 2500.0f;
    float    lock_on_homing_rate_deg_per_s = 360.0f;
    bool     enable_dissolve_fade          = true;
    uint32_t dissolve_frames               = 5u;
    bool     enable_camera_quake           = true;
    float    camera_quake_scale            = 1.0f;
    bool     enable_morph_sfx              = true;
    uint32_t morph_enter_se_id             = 0x0B356E6Bu;
    bool     enable_fast_auto_unmorph      = true;
    uint32_t fast_auto_unmorph_min_frames  = 18u;

    // v3.0 / v4.0 Combat, Scaling, Burst Counter, Ultimate GS & UI
    bool     use_legacy_v2_keybinds        = false;
    bool     enable_soul_core_stat_scaling = true;
    float    soul_core_stat_scale_min      = 0.75f;
    float    soul_core_stat_scale_max      = 3.50f;
    bool     enable_burst_counter          = true;
    uint32_t burst_cost_int                = kBurstCounterReiryokuCostInt; // 15 displayed = 75.0f internal
    float    burst_counter_cost            = ReiryokuIntToInternal(kBurstCounterReiryokuCostInt);
    float    burst_counter_brute_dr        = 0.50f;
    bool     enable_classic_gs_revival     = true;
    uint32_t ult_gs_cost_int               = kUltimateGsReiryokuCostInt; // 100 displayed = 500.0f internal
    float    classic_gs_cost_scale         = 1.0f;
    bool     enable_overlay_ui             = true;
    bool     enable_combat_hud             = true;
    bool     enable_shrine_menu            = true;
    bool     enable_shrine_r3_fallback     = true;
    float    hud_offset_x                  = 0.0f;
    float    hud_offset_y                  = 0.0f;
    float    hud_scale                     = 1.0f;

    // v4.1 Calibrated 4-Orb HUD Anchor (LCSK 0.3935 / 0.8954), Double-Tap LT Aim, KBM Dual Keybinds, Cancel Dissolve, Talisman Ki-Pulse
    float    hud_orb_anchor_x              = kDefaultHudOrbAnchorX; // 0.3935f
    float    hud_orb_anchor_y              = kDefaultHudOrbAnchorY; // 0.8954f
    float    hud_orb_scale                 = 1.0f;
    bool     hud_show_orb_labels           = false;
    uint32_t aim_double_tap_window_ms      = 280u;
    uint32_t kbm_yokai_mod_key             = 238u;                  // LAlt (0xEE)
    uint32_t kbm_slot_keys[3]              = {82u, 153u, 427u};     // Q, E, Mouse4 (X1)
    uint32_t kbm_burst_key                 = 136u;                  // F
    uint32_t kbm_ult_gs_key                = 68u;                   // Mouse5 (X2)
    uint32_t kbm_shrine_menu_key           = 19u;                   // L
    bool     default_filter_refined_only   = true;
    uint32_t cancel_dissolve_frames        = 7u;
    bool     talisman_kipulse_cancel_enabled = true;
    float    kasha_life_drain_pct          = 0.08f;                 // 8% HP drain on Kasha hits
    bool     enable_vanilla_seal_watchdog  = false;                 // Disabled by default: avoids 0x28BC..0x28C1 SummonMgr deadlock

    // v2.0.0-beta1 Bilingual UI & Runtime Feature Toggles
    UiLanguage language                    = UiLanguage::Auto;      // auto (Windows UI lang) | zh | en
    bool       enable_yokai_morph          = true;                  // [Features] EnableYokaiMorph (default 1)
    bool       enable_style_meter          = true;                  // [Features] EnableStyleMeter (default 1 - DEFAULT ON!)
    bool       enable_living99_observe     = false;                 // [Features] EnableLiving99Observe (default 0 - DEFAULT OFF!)
    bool       enable_kbm_lalt_remap       = true;                  // [General]  EnableKbmLAltRemap (default 1)
};

struct SoulCoreConfig {
    uint16_t    row_index            = 0;
    uint32_t    soul_core_id         = 0;
    uint16_t    soul_core_hash_key   = 0;
    uint16_t    primary_item_id      = 0;
    uint16_t    yang_seal_item_id    = 0;
    uint32_t    summon_chara_id      = 0;
    bool        usable               = false;
    CoreMode    mode                 = CoreMode::Morph;
    bool        sync_position        = true;
    bool        allow_steer          = false;
    uint32_t    reiryoku_cost        = 40u;   // v4.0 fixed integer displayed scale (5.0f internal == 1)
    bool        is_refined           = false; // true strictly for Top-10 refined cores
    bool        has_kasha_life_drain = false; // true for Kasha (sc=589)
    uint32_t    early_cancel_frame   = 12u;
    uint32_t    unmorph_lead_frames  = 3u;
    uint32_t    homing_frames        = 10u;
    uint32_t    auto_unmorph_frame   = 0u;
    uint32_t    impact_quake_frame   = 0u;
    float       impact_quake_scale   = 0.0f;
    uint16_t    proj_grace_frames    = 0u;
    std::string name_en;
    std::string name_zh;
    std::string summary_zh;
    std::string summary_en;
};

struct CatalogLoadSummary {
    bool        json_loaded       = false;
    std::size_t overrides_applied = 0;
    std::size_t usable_count      = 0;
    std::size_t refined_count     = 0;
    std::size_t morph_count       = 0;
    std::size_t summon_count      = 0;
    std::size_t steerable_count   = 0;
    std::string warning;
};

class SoulCoreCatalog {
public:
    SoulCoreCatalog();

    void ResetToEmbeddedDefaults();

    // Overlays runtime user tweaks from JSON text or file onto the 84-core embedded table.
    // Never crashes on malformed JSON; preserves embedded fallback on parse error.
    bool ApplyJsonOverridesFromText(std::string_view json_text, CatalogLoadSummary* out_summary = nullptr);
    bool LoadJsonOverridesFromFile(const std::filesystem::path& json_path, CatalogLoadSummary* out_summary = nullptr);

    [[nodiscard]] const SoulCoreConfig* FindBySoulCoreId(uint32_t soul_core_id) const noexcept;
    [[nodiscard]] const SoulCoreConfig* FindBySummonCharaId(uint32_t summon_chara_id) const noexcept;
    [[nodiscard]] const SoulCoreConfig* FindByOverrideId(uint32_t override_id) const noexcept;

    [[nodiscard]] const std::array<SoulCoreConfig, kSoulCoreCatalogCount>& Entries() const noexcept {
        return entries_;
    }

    [[nodiscard]] CatalogLoadSummary ComputeSummary(bool json_loaded, std::size_t overrides_applied, std::string warning = {}) const;

private:
    void RebuildIndices();

    std::array<SoulCoreConfig, kSoulCoreCatalogCount> entries_{};
    std::unordered_map<uint32_t, std::size_t>         by_soul_core_id_{};
    std::unordered_map<uint32_t, std::size_t>         by_summon_chara_id_{};
    std::unordered_map<uint32_t, std::size_t>         by_primary_item_id_{};
};

// Pure in-memory & file INI config loaders (supports UTF-8 BOM, comments, hex/dec ints, floats).
[[nodiscard]] PluginConfig ParsePluginConfigFromText(std::string_view ini_text);
[[nodiscard]] PluginConfig LoadPluginConfigFromFile(const std::filesystem::path& ini_path, bool* out_found_file = nullptr);

// v4.0 / C1-P2 Unified Reiryoku Economy (5.0f legacy or 10.0f when match_native=true; ZERO % formulas!)
[[nodiscard]] float ComputeFixedReiryokuCostInternal(
    uint32_t displayed_cost_int,
    float    cost_scale   = 1.0f,
    bool     match_native = false) noexcept;

[[nodiscard]] float ComputeEffectiveReiryokuCost(
    const SoulCoreConfig& core,
    float                 cost_scale = 1.0f) noexcept;

[[nodiscard]] float ComputeEffectiveReiryokuCost(
    const SoulCoreConfig& core,
    float                 unused_max_reiryoku,
    float                 cost_scale) noexcept;

} // namespace yokai
