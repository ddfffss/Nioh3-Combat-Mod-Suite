#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "style99/mode.hpp"
#if YMR_STYLE_CAPTURE
#include "style99/view.hpp"
#endif

namespace yokai {

// ---------------------------------------------------------------------------
// v4.0 / C1-P2 Unified Reiryoku Scale:
//   - Legacy (YokaiMatchNativeCost=0): 5.0f internal == 1 displayed Reiryoku
//   - Native (YokaiMatchNativeCost=1): 10.0f internal == 1 displayed Reiryoku
//     across Soul Cores, Burst Counter, and Guardian Spirit Skills.
// ---------------------------------------------------------------------------
inline constexpr float    kReiryokuInternalPerDisplayUnit       = 5.0f;
inline constexpr float    kReiryokuNativeInternalPerDisplayUnit = 10.0f;
inline constexpr uint32_t kDefaultMaxReiryokuDisplayInt         = 100u; // 500.0f legacy / 1000.0f native bar
inline constexpr uint32_t kBurstCounterReiryokuCostInt          = 15u;  // 75.0f legacy / 150.0f native
inline constexpr uint32_t kUltimateGsReiryokuCostInt            = 100u; // 500.0f legacy / 1000.0f native (Ame-no-Mitori)
inline constexpr uint32_t kUltimateGsAmeNoMitoriId              = 1002u;

inline constexpr std::array<uint32_t, 10> kTop10RefinedSoulCoreIds = {
    273u, // Ippon-Datara (独脚踏鞴)   — 50
    589u, // Kasha (火车)             — 65 (Life Drain)
    533u, // Gozuki (牛头鬼)          — 65
    604u, // Onryoki (怨灵鬼)         — 45
    408u, // Magatsu Warrior (祸津武士) — 50
    567u, // Ryomen Sukuna (两面宿傩)  — 65
    433u, // Yasha (夜叉)             — 45
    526u, // Mezuki (马头鬼)          — 65
    264u, // Wheelmonk (轮入道)        — 40
    303u, // Enki (猿鬼)              — 35
};

[[nodiscard]] inline constexpr bool IsTop10RefinedSoulCoreId(uint32_t soul_core_id) noexcept {
    for (uint32_t id : kTop10RefinedSoulCoreIds) {
        if (id == soul_core_id) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] inline uint32_t ReiryokuInternalToInt(float internal_value, bool match_native = false) noexcept {
    if (internal_value <= 0.0f) {
        return 0u;
    }
    // Floor with tiny epsilon so exact multiples convert cleanly without
    // falsely marking 249.5f/499.5f as affordable for a 50-cost skill.
    const float unit = match_native ? kReiryokuNativeInternalPerDisplayUnit : kReiryokuInternalPerDisplayUnit;
    return static_cast<uint32_t>((internal_value / unit) + 0.0001f);
}

[[nodiscard]] inline constexpr float ReiryokuIntToInternal(uint32_t display_int) noexcept {
    return static_cast<float>(display_int) * kReiryokuInternalPerDisplayUnit;
}

[[nodiscard]] inline constexpr float ReiryokuIntToInternalScaled(uint32_t display_int, bool match_native) noexcept {
    return static_cast<float>(display_int) *
           (match_native ? kReiryokuNativeInternalPerDisplayUnit : kReiryokuInternalPerDisplayUnit);
}

// Match the existing RC2 orb label, including its half-up rounding.
[[nodiscard]] inline uint32_t YokaiOrbLabel(uint32_t base, float scale) noexcept {
    return static_cast<uint32_t>(std::lround(static_cast<double>(base) * static_cast<double>(scale)));
}

// Unified cost quote for Soul Cores, Burst Counter, and Guardian Spirit Skills.
// When match=true (YokaiMatchNativeCost=1), 10.0f internal == 1 displayed unit;
// when match=false, legacy 5.0f internal == 1 displayed unit.
// Round/scale the displayed price first. Never convert a queued raw debit again.
struct YokaiCastPrice {
    uint32_t ui = 0u;
    float raw = 0.0f;
    bool match_native = false;
};
[[nodiscard]] inline constexpr YokaiCastPrice QuoteYokaiCast(uint32_t ui, bool match) noexcept {
    return {ui, ReiryokuIntToInternalScaled(ui, match), match};
}

// ---------------------------------------------------------------------------
// Core UI Enums
// ---------------------------------------------------------------------------
enum class UiLanguage : uint8_t {
    Auto = 0, // Resolve from Windows GetUserDefaultUILanguage(): zh on Chinese locale, else en
    Zh   = 1, // Force Simplified Chinese
    En   = 2, // Force English
};

[[nodiscard]] inline constexpr const char* UiLanguageToString(UiLanguage lang) noexcept {
    switch (lang) {
        case UiLanguage::Auto: return "auto";
        case UiLanguage::Zh:   return "zh";
        case UiLanguage::En:   return "en";
        default:               return "auto";
    }
}

[[nodiscard]] inline constexpr bool ResolveLanguageIsEnglishForLangId(UiLanguage lang, uint16_t win_lang_id) noexcept {
    if (lang == UiLanguage::En) return true;
    if (lang == UiLanguage::Zh) return false;
    // PRIMARYLANGID(win_lang_id) == LANG_CHINESE (0x04) -> Simplified Chinese; all other locales -> English
    return (win_lang_id & 0x03FFu) != 0x0004u;
}

enum class InputDeviceKind : uint8_t {
    Gamepad = 0,
    Kbm     = 1,
};

[[nodiscard]] inline constexpr const char* InputDeviceKindToString(InputDeviceKind dev) noexcept {
    switch (dev) {
        case InputDeviceKind::Gamepad: return "Gamepad";
        case InputDeviceKind::Kbm:     return "Kbm";
        default:                       return "Gamepad";
    }
}

enum class BurstForm : uint8_t {
    Brute   = 0,
    Feral   = 1,
    Phantom = 2,
};

enum class CombatStyle : uint8_t {
    Samurai = 0,
    Ninja   = 1,
};

[[nodiscard]] inline constexpr const char* CombatStyleToString(CombatStyle style) noexcept {
    switch (style) {
        case CombatStyle::Samurai: return "Samurai";
        case CombatStyle::Ninja:   return "Ninja";
        default:                   return "Samurai";
    }
}

[[nodiscard]] inline constexpr const char* CombatStyleToZh(CombatStyle style) noexcept {
    switch (style) {
        case CombatStyle::Samurai: return "\xE6\xAD\xA6\xE5\xA3\xAB"; // 武士
        case CombatStyle::Ninja:   return "\xE5\xBF\x8D\xE8\x80\x85"; // 忍者
        default:                   return "\xE6\xAD\xA6\xE5\xA3\xAB";
    }
}

[[nodiscard]] inline constexpr const char* CombatStyleToLabel(CombatStyle style, bool is_en) noexcept {
    return is_en ? CombatStyleToString(style) : CombatStyleToZh(style);
}

[[nodiscard]] inline constexpr std::size_t CombatStyleIndex(CombatStyle style) noexcept {
    return (style == CombatStyle::Ninja) ? 1u : 0u;
}

enum class GsTriggerMode : uint8_t {
    DedicatedLtRt   = 0, // v4.0 locked keybind: LT + RT (Gamepad) / Alt + M5 (KBM)
    DedicatedLtLb   = 0, // Legacy enum value alias for smooth v3->v4 transition
    ReplaceNativeGs = 1,
};

[[nodiscard]] inline constexpr const char* BurstFormToString(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return "Brute";
        case BurstForm::Feral:   return "Feral";
        case BurstForm::Phantom: return "Phantom";
        default:                 return "Brute";
    }
}

[[nodiscard]] inline constexpr const char* BurstFormToZh(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return "\xE7\x8C\x9B"; // 猛
        case BurstForm::Feral:   return "\xE8\xBF\x85"; // 迅
        case BurstForm::Phantom: return "\xE5\xB9\xBB"; // 幻
        default:                 return "\xE7\x8C\x9B";
    }
}

[[nodiscard]] inline constexpr const char* BurstFormToLabel(BurstForm form, bool is_en) noexcept {
    return is_en ? BurstFormToString(form) : BurstFormToZh(form);
}

[[nodiscard]] inline constexpr const char* GsTriggerModeToString(GsTriggerMode mode) noexcept {
    switch (mode) {
        case GsTriggerMode::DedicatedLtRt:   return "DedicatedLtRt";
        case GsTriggerMode::ReplaceNativeGs: return "ReplaceNativeGs";
        default:                             return "DedicatedLtRt";
    }
}

[[nodiscard]] inline constexpr const char* GsTriggerModeToZh(GsTriggerMode mode) noexcept {
    switch (mode) {
        case GsTriggerMode::DedicatedLtRt:
            return "LT+RT \xE7\x8B\xAC\xE7\xAB\x8B\xE8\xA7\xA6\xE5\x8F\x91 (Alt+M5)"; // LT+RT 独立触发 (Alt+M5)
        case GsTriggerMode::ReplaceNativeGs:
            return "\xE6\x9B\xBF\xE6\x8D\xA2\xE5\x8E\x9F\xE7\x94\x9F\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8A\x80 (LB+Y)"; // 替换原生守护灵技 (LB+Y)
        default:
            return "LT+RT \xE7\x8B\xAC\xE7\xAB\x8B\xE8\xA7\xA6\xE5\x8F\x91 (Alt+M5)";
    }
}

[[nodiscard]] inline constexpr const char* GsTriggerModeToEn(GsTriggerMode mode) noexcept {
    switch (mode) {
        case GsTriggerMode::DedicatedLtRt:   return "LT+RT Dedicated (Alt+M5)";
        case GsTriggerMode::ReplaceNativeGs: return "Replace Native GS Skill (LB+Y)";
        default:                             return "LT+RT Dedicated (Alt+M5)";
    }
}

[[nodiscard]] inline constexpr const char* GsTriggerModeToLabel(GsTriggerMode mode, bool is_en) noexcept {
    return is_en ? GsTriggerModeToEn(mode) : GsTriggerModeToZh(mode);
}

// ---------------------------------------------------------------------------
// Soul Core, Classic Guardian Spirit & HUD Snapshot Views (v4.0 Contract)
// ---------------------------------------------------------------------------
struct OwnedCoreView {
    uint64_t                   instance_uid      = 0u;
    int32_t                    inv_slot_idx      = -1;
    uint32_t                   soul_core_id      = 0u;
    uint32_t                   summon_chara_id   = 0u;
    uint16_t                   item_id           = 0u;
    uint16_t                   level             = 1u;
    uint16_t                   plus_value        = 0u;
    uint8_t                    rarity            = 0u; // 0..5 (Common..Ethereal)
    uint32_t                   attack            = 0u;
    uint32_t                   defense           = 0u;
    uint32_t                   reiryoku_cost_int = 40u; // Fixed integer scale (35..65 Top-10, 5.0f internal == 1)
    float                      dmg_scale_mult    = 1.0f;
    bool                       is_morph          = true;
    bool                       is_steerable      = false;
    bool                       is_in_onmyobox    = false;
    bool                       is_refined        = false; // true strictly for locked Top-10 shared cores
    bool                       has_life_drain    = false; // true for Kasha (sc=589) or cores with life-drain perk
    std::array<std::string, 3> perk_lines{};              // Real Soul Core special effects / affixes (NO broken Rank 0/5!)
    uint8_t                    perk_count        = 0u;    // Number of populated entries in perk_lines (0..3)
    std::string                scaling_tier_label{};      // e.g., "S+ 武器同步" / "A 武器联动"
    std::string                scaling_tier_label_en{};   // e.g., "S+ Weapon Sync" / "A Weapon Link"
    std::string                name_zh{};
    std::string                name_en{};
    std::string                summary_zh{};
    std::string                summary_en{};
};

struct ClassicGsView {
    uint32_t    id                = 0u;
    uint32_t    chara_id          = 0u;
    uint32_t    action_code       = 0x048Bu;
    bool        is_proxy          = false;
    bool        is_ultimate       = false; // true for Ame-no-Mitori (100 Reiryoku Ultimate GS)
    uint32_t    reiryoku_cost_int = kUltimateGsReiryokuCostInt; // Fixed integer scale (e.g., 100)
    std::string badge_key{};
    std::string name_zh{};
    std::string name_en{};
    std::string skill_name_zh{};
    std::string element_zh{};
    std::string summary_zh{};
    std::string skill_name_en{};
    std::string element_en{};
    std::string summary_en{};
};

struct HudSlotSnapshot {
    bool        valid             = false;
    uint32_t    soul_core_id      = 0u;
    uint64_t    instance_uid      = 0u;
    uint32_t    reiryoku_cost_int = 0u;   // Fixed integer scale (35..65)
    bool        is_refined        = false;
    float       flash_timer       = 0.0f;
    std::string name_zh{};
    std::string name_en{};
};

struct UiStyleLoadoutSnapshot {
    HudSlotSnapshot slots[3]{};
    BurstForm       burst_form   = BurstForm::Brute;
    uint32_t        active_gs_id = kUltimateGsAmeNoMitoriId;
    uint32_t        gs_cost_int  = kUltimateGsReiryokuCostInt;
};

// Default normalized anchor calibrated directly to Nioh 3 root.rdb LCSK 0x64A933B8
// (`Null_guardian_spirit_pos` = (-409, -854) at 4K -> (755.5, 967.0) at 1080p).
// Our 4 circular orbs (#1 LT+Y, #2 LT+X, #3 LT+A, #4 LT+RT UltGS+BurstColor) curve
// cleanly to the left & below Nioh 3's native 60 (713, 906.5) and 40 (682, 966.5) orbs.
inline constexpr float kDefaultHudOrbAnchorX = 0.3935f;
inline constexpr float kDefaultHudOrbAnchorY = 0.8954f;

struct UiFrameSnapshot {
#if YMR_STYLE_CAPTURE
    c1style::View style{};
#endif
    bool            in_gameplay          = false;
    bool            shrine_open          = false;
    bool            main_menu_open       = false;
    bool            cutscene_or_loading  = false;
    bool            hud_enabled          = true;

    // Active input device (drives Gamepad vs KBM prompts across HUD & Shrine Menu)
    InputDeviceKind active_device        = InputDeviceKind::Gamepad;

    // Reiryoku: fixed integer displayed scale (5.0f internal == 1 displayed) + raw floats for smooth glow/fill
    float           reiryoku_cur         = 0.0f;
    float           reiryoku_max         = 500.0f;
    uint32_t        current_reiryoku_int = 0u;
    uint32_t        max_reiryoku_int     = kDefaultMaxReiryokuDisplayInt;

    // Active modifier hold (LT on Gamepad or KBM modifier key e.g. Left Alt)
    bool            lt_held              = false;
    bool            yokai_match_native_cost = false; // Unified 10x native Reiryoku alignment (Soul Core + Burst + GS).

    // 3 Soul Core slots mapped to v4.1 Combat HUD Circles 1..3:
    //   [1] = Circle 1 (Top, upper-left of native 60):     LT+Y / Alt+E
    //   [0] = Circle 2 (Middle, directly left of native 40): LT+X / Alt+Q
    //   [2] = Circle 3 (Bottom, lower-left below Circle 2): LT+A / Alt+M4
    HudSlotSnapshot slots[3]{};

    // Burst Counter state (Brute=Red / Feral=Blue / Phantom=Purple, fixed cost 15).
    // v4.1 encodes active Burst Form directly into Orb 4's background & aura color (ZERO 5th orb!).
    BurstForm       burst_form           = BurstForm::Brute;
    uint32_t        burst_cost_int       = kBurstCounterReiryokuCostInt;
    float           burst_flash_timer    = 0.0f;

    // Circle 4 (directly below native 40): Ultimate / Classic Guardian Spirit Skill (Ame-no-Mitori, cost 100)
    // with Burst Form color-coded orb glass & radiant aura.
    uint32_t        active_gs_id         = kUltimateGsAmeNoMitoriId;
    GsTriggerMode   gs_trigger_mode      = GsTriggerMode::DedicatedLtRt;
    uint32_t        gs_cost_int          = kUltimateGsReiryokuCostInt;
    float           gs_flash_timer       = 0.0f;

    // Wave 9 Independent Samurai (武士) & Ninja (忍者) Style Loadouts:
    // Legacy top-level slots/burst_form/active_gs_id/gs_cost_int remain synced to live_combat_style.
    CombatStyle            live_combat_style  = CombatStyle::Samurai;
    bool                   has_style_loadouts = false;
    UiStyleLoadoutSnapshot style_loadouts[2]{};

    // v4.1 Exact 4-Orb Circular HUD Layout Config (anchor = Nioh 3 native GS gauge center)
    float           hud_orb_anchor_x     = kDefaultHudOrbAnchorX; // Normalized [0.05..0.95]
    float           hud_orb_anchor_y     = kDefaultHudOrbAnchorY; // Normalized [0.05..0.95]
    float           hud_orb_scale        = 1.0f;                  // [0.5..2.5]
    bool            hud_show_orb_labels  = false;                 // Default false: pure Image-4 minimalism!
    float           hud_offset_x         = 0.0f;                  // Optional fine pixel nudge (at 1080p ref)
    float           hud_offset_y         = 0.0f;

    // Dynamic KBM keybind badge IDs (matching manifest.json `buttons/<id>.png`)
    std::string                kbm_mod_icon    = "btn_kbm_alt";
    std::array<std::string, 3> kbm_slot_icons  = {"btn_kbm_q", "btn_kbm_e", "btn_kbm_m4"};
    std::string                kbm_burst_icon  = "btn_kbm_f";
    std::string                kbm_ult_gs_icon = "btn_kbm_m5";
    std::string                kbm_menu_icon   = "btn_kbm_l";

    // v2.0.0-beta1 Bilingual UI & Granular Feature Visibility
    bool            ui_is_english        = false; // Resolved from Language=auto|zh|en
    bool            show_yokai_orbs      = true;  // Orbs 1..3 (Soul Cores; requires hud_enabled && EnableYokaiMorph)
    bool            show_gs_orb          = true;  // Orb 4 (Ult GS + Burst aura; requires hud_enabled && (EnableGuardianSpirit || EnableBurstCounter))
    bool            style_meter_enabled  = true;  // Style Meter HUD (independent of Yokai Orbs!)
    bool            shrine_menu_enabled  = true;  // Shrine Banner & Attunement Menu visibility

    [[nodiscard]] uint32_t EffectiveCurrentReiryokuInt() const noexcept {
        if (current_reiryoku_int > 0u) {
            return current_reiryoku_int;
        }
        return ReiryokuInternalToInt(reiryoku_cur, yokai_match_native_cost);
    }

    [[nodiscard]] uint32_t EffectiveMaxReiryokuInt() const noexcept {
        if (max_reiryoku_int > 0u) {
            return max_reiryoku_int;
        }
        const uint32_t derived = ReiryokuInternalToInt(reiryoku_max, yokai_match_native_cost);
        return (derived > 0u) ? derived : kDefaultMaxReiryokuDisplayInt;
    }

    [[nodiscard]] float EffectiveReiryokuCurInternal() const noexcept {
        if (reiryoku_cur > 0.0f) {
            return reiryoku_cur;
        }
        return ReiryokuIntToInternalScaled(current_reiryoku_int, yokai_match_native_cost);
    }

    [[nodiscard]] float EffectiveReiryokuMaxInternal() const noexcept {
        if (reiryoku_max > 0.0f) {
            return reiryoku_max;
        }
        return ReiryokuIntToInternalScaled(EffectiveMaxReiryokuInt(), yokai_match_native_cost);
    }
};

using UiSharedSnapshot = UiFrameSnapshot;

// ---------------------------------------------------------------------------
// Mouse & Combined Navigation Inputs (Gamepad + KBM + Mouse)
// ---------------------------------------------------------------------------
struct UiMouseInputState {
    float   client_x         = 0.0f;
    float   client_y         = 0.0f;
    float   view_w           = 1920.0f;
    float   view_h           = 1080.0f;
    bool    lmb_down         = false;
    bool    lmb_clicked      = false;
    bool    rmb_clicked      = false;
    int32_t wheel_delta      = 0;     // Positive = scroll up (+120/notch), Negative = scroll down (-120/notch)
    bool    moved_this_frame = false;
    bool    cursor_visible   = false;

    [[nodiscard]] bool AnyFrameEvent() const noexcept {
        return lmb_clicked || rmb_clicked || wheel_delta != 0 || moved_this_frame;
    }
};

struct ShrineMenuInputEvent {
    InputDeviceKind source_device       = InputDeviceKind::Gamepad;

    // Menu lifecycle
    bool toggle_menu         = false; // Closed: L3/R3/L opens. Open: L (KBM) or R3 saves & closes.
    bool banner_clicked_open = false; // LMB click on Shrine Banner -> opens menu immediately
    bool cancel_b            = false; // B / Esc / RMB-outside -> saves & closes

    // Strict 2-axis navigation (Tab 0: Left/Right = slots 0..2 ONLY; Up/Down = list rows ONLY!)
    bool nav_up              = false; // DPad-Up / LStick-Up / W / Up
    bool nav_down            = false; // DPad-Down / LStick-Down / S / Down
    bool nav_left            = false; // DPad-Left / LStick-Left / A / Left
    bool nav_right           = false; // DPad-Right / LStick-Right / D / Right

    // Unified v4.0 actions (Gamepad + KBM)
    bool confirm_a           = false; // A / Enter -> equip active core / burst form / GS
    bool toggle_filter       = false; // X / Tab -> toggle Refined Top-10 (default) vs All Owned
    bool unequip_slot        = false; // Y / Space -> unequip active slot
    bool cycle_sort          = false; // L3 (while menu open) -> cycle sort mode
    bool tab_lb              = false; // LB / Q -> previous tab
    bool tab_rb              = false; // RB / E -> next tab
    bool toggle_style        = false; // KBM 'R' -> toggle Samurai / Ninja editing style

    // Direct mouse / targeted interactions (-1 = unused)
    int8_t  direct_style_idx    = -1;    // 0=Samurai, 1=Ninja (LT/RT, KBM 1/2, or style pill click)
    int8_t  direct_tab_idx      = -1;    // 0..2 direct tab selection
    int8_t  direct_slot_idx     = -1;    // 0..2 direct slot card selection
    int8_t  direct_unequip_slot = -1;    // 0..2 direct slot card RMB unequip
    int32_t direct_row_idx      = -1;    // >=0 direct list/card index
    bool    direct_row_equip    = false; // when true with direct_row_idx >= 0, equip immediately
    int32_t wheel_steps         = 0;     // +N scroll up, -N scroll down

    [[nodiscard]] bool AnyPressed() const noexcept {
        return toggle_menu || banner_clicked_open || cancel_b ||
               nav_up || nav_down || nav_left || nav_right ||
               confirm_a || toggle_filter || unequip_slot || cycle_sort ||
               tab_lb || tab_rb || toggle_style ||
               direct_style_idx >= 0 ||
               direct_tab_idx >= 0 || direct_slot_idx >= 0 || direct_unequip_slot >= 0 ||
               direct_row_idx >= 0 || wheel_steps != 0;
    }
};

using ShrineNavigationInput = ShrineMenuInputEvent;

struct ShrineMenuAction {
    enum class Kind : uint8_t {
        None             = 0,
        EquipSlot        = 1,
        UnequipSlot      = 2,
        SetBurstForm     = 3,
        SetClassicGs     = 4,
        SetGsTriggerMode = 5,
        SaveAndClose     = 6,
    };

    Kind          kind         = Kind::None;
    CombatStyle   target_style = CombatStyle::Samurai;
    uint8_t       slot_idx     = 0u;
    uint64_t      instance_uid = 0u;
    uint32_t      soul_core_id = 0u;
    BurstForm     burst_form   = BurstForm::Brute;
    uint32_t      gs_id        = 0u;
    GsTriggerMode gs_mode      = GsTriggerMode::DedicatedLtRt;
};

using UiActionCommand = ShrineMenuAction;

// Shared snapshot of Shrine menu UI state (useful for diagnostics & WndProc banner hit-testing)
struct UiBannerHitRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] bool Contains(float px, float py) const noexcept {
        return w > 0.0f && h > 0.0f && px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

// Thread-safe bridge connecting the game/input thread (v4-combat-core), Win32 WndProc hook,
// and the DX12 Present render thread (CombatHudRenderer + ShrineAttunementMenu).
class UiSharedBridge {
public:
    static constexpr std::size_t kMaxPendingEvents = 64u;

    UiSharedBridge() = default;
    UiSharedBridge(const UiSharedBridge&) = delete;
    UiSharedBridge& operator=(const UiSharedBridge&) = delete;

    void Reset() {
        shrine_menu_visible_.store(false, std::memory_order_release);
        shrine_banner_visible_.store(false, std::memory_order_release);
        overlay_enabled_.store(true, std::memory_order_release);
        filter_refined_only_.store(true, std::memory_order_release);
        ui_is_english_.store(false, std::memory_order_release);
        active_device_override_.store(static_cast<uint8_t>(InputDeviceKind::Gamepad), std::memory_order_release);
        has_device_override_.store(false, std::memory_order_release);
        {
            std::scoped_lock lock(snapshot_mutex_);
            snapshot_ = UiFrameSnapshot{};
        }
        {
            std::scoped_lock lock(catalog_mutex_);
            owned_cores_.clear();
            classic_gs_catalog_.clear();
            owned_cores_rev_.fetch_add(1u, std::memory_order_release);
            classic_gs_rev_.fetch_add(1u, std::memory_order_release);
        }
        {
            std::scoped_lock lock(input_mutex_);
            pending_inputs_.clear();
        }
        {
            std::scoped_lock lock(action_mutex_);
            pending_actions_.clear();
        }
        {
            std::scoped_lock lock(mouse_mutex_);
            mouse_state_ = UiMouseInputState{};
            banner_rect_ = UiBannerHitRect{};
        }
    }

    // ---- Frame Snapshot (Game Thread -> Render Thread) ----
    void PublishFrameSnapshot(const UiFrameSnapshot& snap) {
        std::scoped_lock lock(snapshot_mutex_);
        snapshot_ = snap;
    }

    [[nodiscard]] UiFrameSnapshot CopyFrameSnapshot() const {
        std::scoped_lock lock(snapshot_mutex_);
        return snapshot_;
    }

    // ---- Owned Soul Core Inventory View (Game Thread -> Render Thread) ----
    void PublishOwnedCores(std::vector<OwnedCoreView> cores) {
        std::scoped_lock lock(catalog_mutex_);
        owned_cores_ = std::move(cores);
        owned_cores_rev_.fetch_add(1u, std::memory_order_release);
    }

    [[nodiscard]] std::vector<OwnedCoreView> CopyOwnedCores() const {
        std::scoped_lock lock(catalog_mutex_);
        return owned_cores_;
    }

    [[nodiscard]] uint64_t OwnedCoresRevision() const noexcept {
        return owned_cores_rev_.load(std::memory_order_acquire);
    }

    // ---- Classic / Ultimate Guardian Spirit Catalog (Game Thread -> Render Thread) ----
    void PublishClassicGsCatalog(std::vector<ClassicGsView> catalog) {
        std::scoped_lock lock(catalog_mutex_);
        classic_gs_catalog_ = std::move(catalog);
        classic_gs_rev_.fetch_add(1u, std::memory_order_release);
    }

    [[nodiscard]] std::vector<ClassicGsView> CopyClassicGsCatalog() const {
        std::scoped_lock lock(catalog_mutex_);
        return classic_gs_catalog_;
    }

    [[nodiscard]] uint64_t ClassicGsRevision() const noexcept {
        return classic_gs_rev_.load(std::memory_order_acquire);
    }

    // ---- Shrine Inputs (UI_InputMgr Hook + Win32 WndProc -> Render/Menu Thread) ----
    void PushMenuInput(const ShrineMenuInputEvent& ev) {
        if (!ev.AnyPressed()) {
            return;
        }
        std::scoped_lock lock(input_mutex_);
        if (pending_inputs_.size() >= kMaxPendingEvents) {
            pending_inputs_.erase(pending_inputs_.begin());
        }
        pending_inputs_.push_back(ev);
    }

    [[nodiscard]] std::vector<ShrineMenuInputEvent> DrainMenuInputs() {
        std::scoped_lock lock(input_mutex_);
        std::vector<ShrineMenuInputEvent> out;
        out.swap(pending_inputs_);
        return out;
    }

    void ClearMenuInputs() {
        std::scoped_lock lock(input_mutex_);
        pending_inputs_.clear();
    }

    // ---- Shrine Menu Actions (Render/Menu Thread -> Game Thread LoadoutStore) ----
    void PushMenuAction(const ShrineMenuAction& action) {
        if (action.kind == ShrineMenuAction::Kind::None) {
            return;
        }
        std::scoped_lock lock(action_mutex_);
        if (pending_actions_.size() >= kMaxPendingEvents) {
            pending_actions_.erase(pending_actions_.begin());
        }
        pending_actions_.push_back(action);
    }

    [[nodiscard]] std::vector<ShrineMenuAction> DrainMenuActions() {
        std::scoped_lock lock(action_mutex_);
        std::vector<ShrineMenuAction> out;
        out.swap(pending_actions_);
        return out;
    }

    void ClearMenuActions() {
        std::scoped_lock lock(action_mutex_);
        pending_actions_.clear();
    }

    // ---- Mouse Input Accumulation (WndProc Thread -> Render Thread) ----
    void UpdateMouseMove(float client_x, float client_y, float view_w, float view_h) {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_.client_x         = client_x;
        mouse_state_.client_y         = client_y;
        if (view_w > 1.0f) mouse_state_.view_w = view_w;
        if (view_h > 1.0f) mouse_state_.view_h = view_h;
        mouse_state_.moved_this_frame = true;
        mouse_state_.cursor_visible   = true;
    }

    void UpdateMouseButton(bool is_left, bool is_down, float client_x, float client_y, float view_w, float view_h) {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_.client_x       = client_x;
        mouse_state_.client_y       = client_y;
        if (view_w > 1.0f) mouse_state_.view_w = view_w;
        if (view_h > 1.0f) mouse_state_.view_h = view_h;
        mouse_state_.cursor_visible = true;
        if (is_left) {
            if (is_down && !mouse_state_.lmb_down) {
                mouse_state_.lmb_clicked = true;
            }
            mouse_state_.lmb_down = is_down;
        } else {
            if (is_down) {
                mouse_state_.rmb_clicked = true;
            }
        }
    }

    void AddMouseWheel(int32_t wheel_delta, float client_x, float client_y, float view_w, float view_h) {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_.client_x       = client_x;
        mouse_state_.client_y       = client_y;
        if (view_w > 1.0f) mouse_state_.view_w = view_w;
        if (view_h > 1.0f) mouse_state_.view_h = view_h;
        mouse_state_.wheel_delta   += wheel_delta;
        mouse_state_.cursor_visible = true;
    }

    void SetMouseState(const UiMouseInputState& state) {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_ = state;
    }

    [[nodiscard]] UiMouseInputState ConsumeMouseFrameState() {
        std::scoped_lock lock(mouse_mutex_);
        const UiMouseInputState out   = mouse_state_;
        mouse_state_.lmb_clicked      = false;
        mouse_state_.rmb_clicked      = false;
        mouse_state_.wheel_delta      = 0;
        mouse_state_.moved_this_frame = false;
        return out;
    }

    [[nodiscard]] UiMouseInputState PeekMouseState() const {
        std::scoped_lock lock(mouse_mutex_);
        return mouse_state_;
    }

    void SetMouseCursorVisible(bool visible) {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_.cursor_visible = visible;
    }

    void ResetMouseTransient() {
        std::scoped_lock lock(mouse_mutex_);
        mouse_state_.lmb_down         = false;
        mouse_state_.lmb_clicked      = false;
        mouse_state_.rmb_clicked      = false;
        mouse_state_.wheel_delta      = 0;
        mouse_state_.moved_this_frame = false;
        mouse_state_.cursor_visible   = false;
    }

    // ---- Shrine Banner Hit Rect (Render Thread -> WndProc Thread) ----
    void SetShrineBannerRect(const UiBannerHitRect& rect) {
        std::scoped_lock lock(mouse_mutex_);
        banner_rect_ = rect;
    }

    [[nodiscard]] bool IsPointInShrineBanner(float client_x, float client_y) const {
        if (!shrine_banner_visible_.load(std::memory_order_acquire)) {
            return false;
        }
        std::scoped_lock lock(mouse_mutex_);
        return banner_rect_.Contains(client_x, client_y);
    }

    // ---- Lock-free Visibility, Filter & Device Flags ----
    void SetShrineMenuVisible(bool visible) noexcept {
        shrine_menu_visible_.store(visible, std::memory_order_release);
    }

    [[nodiscard]] bool IsShrineMenuVisible() const noexcept {
        return shrine_menu_visible_.load(std::memory_order_acquire);
    }

    void SetShrineBannerVisible(bool visible) noexcept {
        shrine_banner_visible_.store(visible, std::memory_order_release);
    }

    [[nodiscard]] bool IsShrineBannerVisible() const noexcept {
        return shrine_banner_visible_.load(std::memory_order_acquire);
    }

    void SetOverlayEnabled(bool enabled) noexcept {
        overlay_enabled_.store(enabled, std::memory_order_release);
    }

    [[nodiscard]] bool IsOverlayEnabled() const noexcept {
        return overlay_enabled_.load(std::memory_order_acquire);
    }

    void SetFilterRefinedOnly(bool refined_only) noexcept {
        filter_refined_only_.store(refined_only, std::memory_order_release);
    }

    [[nodiscard]] bool IsFilterRefinedOnly() const noexcept {
        return filter_refined_only_.load(std::memory_order_acquire);
    }

    void SetUiIsEnglish(bool is_en) noexcept {
        ui_is_english_.store(is_en, std::memory_order_release);
    }

    [[nodiscard]] bool IsUiEnglish() const noexcept {
        return ui_is_english_.load(std::memory_order_acquire);
    }

    // Device notification from WndProc / Input hooks (merged with snap.active_device cleanly)
    void NotifyActiveDevice(InputDeviceKind dev) noexcept {
        active_device_override_.store(static_cast<uint8_t>(dev), std::memory_order_release);
        has_device_override_.store(true, std::memory_order_release);
    }

    void ClearActiveDeviceOverride() noexcept {
        has_device_override_.store(false, std::memory_order_release);
    }

    [[nodiscard]] InputDeviceKind ResolveActiveDevice(const UiFrameSnapshot& snap) const noexcept {
        if (has_device_override_.load(std::memory_order_acquire)) {
            return static_cast<InputDeviceKind>(active_device_override_.load(std::memory_order_acquire));
        }
        return snap.active_device;
    }

private:
    mutable std::mutex                snapshot_mutex_{};
    UiFrameSnapshot                   snapshot_{};

    mutable std::mutex                catalog_mutex_{};
    std::vector<OwnedCoreView>        owned_cores_{};
    std::vector<ClassicGsView>        classic_gs_catalog_{};
    std::atomic<uint64_t>             owned_cores_rev_{0u};
    std::atomic<uint64_t>             classic_gs_rev_{0u};

    mutable std::mutex                input_mutex_{};
    std::vector<ShrineMenuInputEvent> pending_inputs_{};

    mutable std::mutex                action_mutex_{};
    std::vector<ShrineMenuAction>     pending_actions_{};

    mutable std::mutex                mouse_mutex_{};
    UiMouseInputState                 mouse_state_{};
    UiBannerHitRect                   banner_rect_{};

    std::atomic<bool>                 shrine_menu_visible_{false};
    std::atomic<bool>                 shrine_banner_visible_{false};
    std::atomic<bool>                 overlay_enabled_{true};
    std::atomic<bool>                 filter_refined_only_{true};
    std::atomic<bool>                 ui_is_english_{false};
    std::atomic<uint8_t>              active_device_override_{0u};
    std::atomic<bool>                 has_device_override_{false};
};

} // namespace yokai
