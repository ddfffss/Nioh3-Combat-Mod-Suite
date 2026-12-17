#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "dx12_overlay_hook.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

// v4.1 Exact 4-Orb Circular Combat HUD curving cleanly around Nioh 3's native 60 (upper)
// and 40 (lower) Guardian Spirit skill orbs & big GS gauge (ZERO 5th Burst orb!):
//   - Circle 1 (`slot_orb_rects[1]`, Top, upper-left of native 60):      LT + Y / Alt + E  (Slot 1)
//   - Circle 2 (`slot_orb_rects[0]`, Mid, directly left of native 40):   LT + X / Alt + Q  (Slot 0)
//   - Circle 3 (`slot_orb_rects[2]`, Bot, lower-left below Circle 2):    LT + A / Alt + M4 (Slot 2)
//   - Circle 4 (`ult_gs_orb_rect`,   directly BELOW native 40):          LT + RT / Alt + M5 (Ult GS 100)
//     -> Encodes active Burst Counter Form directly in its orb background & aura color
//        (Brute=Crimson Red / Feral=Cyan-Sapphire Blue / Phantom=Amethyst Violet)!
struct CombatHudLayout {
    float  scale = 1.0f;
    UiRect slot_orb_rects[3]{}; // [1]=Circle 1 Top (Y/E), [0]=Circle 2 Mid (X/Q), [2]=Circle 3 Bot (A/M4)
    UiRect ult_gs_orb_rect{};   // Circle 4: Ultimate GS (100) + Burst Counter Form color aura
    UiRect bounds{};            // Outer bounding box covering all 4 orbs + costs + top badges
};

class CombatHudRenderer {
public:
    static constexpr uint32_t kDefaultBurstCostInt = kBurstCounterReiryokuCostInt; // 15
    static constexpr uint32_t kDefaultUltGsCostInt = kUltimateGsReiryokuCostInt;   // 100

    CombatHudRenderer() = default;

    // Auto-hides outside active gameplay or when any menu/shrine/cutscene is active.
    [[nodiscard]] static bool ShouldDisplay(const UiFrameSnapshot& snap) noexcept;

    // Pure resolution-independent v4.1 4-Orb layout computation (reference: 1920x1080).
    // anchor_x / anchor_y represent Nioh 3's native Guardian Spirit medallion center
    // (root.rdb LCSK 0x64A933B8 Null_guardian_spirit_pos: defaults 0.3935, 0.8954).
    [[nodiscard]] static CombatHudLayout ComputeLayout(
        float viewport_w,
        float viewport_h,
        float anchor_x   = kDefaultHudOrbAnchorX,
        float anchor_y   = kDefaultHudOrbAnchorY,
        float user_scale = 1.0f,
        float offset_x   = 0.0f,
        float offset_y   = 0.0f) noexcept;

    // Checks integer-scale Reiryoku affordability (5.0f internal == 1 displayed Reiryoku).
    [[nodiscard]] static bool IsAffordable(uint32_t current_reiryoku_int, uint32_t cost_int) noexcept;

    // Computes smooth [0..1] charge ratio from raw internal float for seamless glow/dim interpolation.
    [[nodiscard]] static float ComputeChargeRatio01(
        float    current_internal,
        uint32_t cost_int,
        bool     match_native = false) noexcept;

    // Emits all 4 Combat HUD orb draw commands into draw_list (ZERO dark rectangles, ZERO diamonds, ZERO 5th orb).
    // Returns true if HUD was drawn.
    bool Render(
        UiDrawList&            draw_list,
        const UiSharedBridge&  bridge,
        const UiFrameSnapshot& snap,
        float                  viewport_w,
        float                  viewport_h,
        float                  dt_sec);

    void Reset();

private:
    void SyncClassicGsCache(const UiSharedBridge& bridge);
    [[nodiscard]] const ClassicGsView* FindActiveGs(uint32_t active_gs_id) const noexcept;

    void RenderCircularOrb(
        UiDrawList&      draw_list,
        const UiRect&    orb_rect,
        float            scale,
        const char*      base_asset,
        const char*      glow_asset,
        std::string_view icon_asset,
        bool             equipped,
        bool             affordable,
        bool             is_ultimate,
        bool             modifier_held,
        uint32_t         cost_int,
        float            charge_ratio01,
        float            flash_timer,
        float            pulse01,
        std::string_view key_icon_a,
        std::string_view key_icon_b,
        std::string_view optional_label,
        bool             show_label) const;

    float                      anim_time_sec_     = 0.0f;
    uint64_t                   cached_gs_rev_     = 0u;
    std::vector<ClassicGsView> cached_gs_catalog_{};
};

} // namespace yokai
