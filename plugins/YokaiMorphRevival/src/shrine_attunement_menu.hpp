#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dx12_overlay_hook.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

enum class ShrineMenuTab : uint8_t {
    SoulCoreAttunement = 0,
    BurstFormSelect    = 1,
    ClassicGsSelect    = 2,
};

enum class OwnedCoreSortMode : uint8_t {
    Rarity = 0,
    Level  = 1,
    Attack = 2,
    Cost   = 3,
    Id     = 4,
};

[[nodiscard]] const char* OwnedCoreSortModeToZh(OwnedCoreSortMode mode) noexcept;
[[nodiscard]] const char* OwnedCoreSortModeToEn(OwnedCoreSortMode mode) noexcept;
[[nodiscard]] const char* OwnedCoreSortModeToLabel(OwnedCoreSortMode mode, bool is_en) noexcept;
[[nodiscard]] const char* ShrineMenuTabToZh(ShrineMenuTab tab) noexcept;
[[nodiscard]] const char* ShrineMenuTabToEn(ShrineMenuTab tab) noexcept;
[[nodiscard]] const char* ShrineMenuTabToLabel(ShrineMenuTab tab, bool is_en) noexcept;

// Single-source-of-truth geometry shared identically between Shrine Menu rendering
// and mouse hit-testing (zero coordinate drift across 1080p / 1440p / 4K).
struct ShrineMenuLayout {
    static constexpr std::size_t kVisibleCoreRows = 7u;
    static constexpr std::size_t kVisibleGsRows   = 7u;

    float  scale = 1.0f;
    UiRect banner_rect{};
    UiRect panel_rect{};
    UiRect body_rect{};

    // Header & Tabs
    UiRect style_pill_rects[2]{}; // Top-left [武士] / [忍者] style pills
    UiRect tab_rects[3]{};
    UiRect filter_pill_rect{};

    // Tab 0: Soul Core Attunement
    UiRect top_bar_rect{};
    UiRect slot_rects[3]{};
    UiRect sort_pill_rect{};
    UiRect core_list_box{};
    UiRect core_detail_box{};
    UiRect core_row_rects[kVisibleCoreRows]{};

    // Tab 1: Burst Form Select (Brute / Feral / Phantom)
    UiRect burst_card_rects[3]{};

    // Tab 2: Classic / Ultimate Guardian Spirit Select (led by Ame-no-Mitori)
    UiRect gs_top_bar_rect{};
    UiRect gs_mode_pill_rect{};
    UiRect gs_list_box{};
    UiRect gs_detail_box{};
    UiRect gs_row_rects[kVisibleGsRows]{};

    UiRect footer_rect{};
};

// Unified Gamepad + KBM + Mouse Shrine Attunement Menu with strict owned-only Soul Core display,
// default Refined Top-10 filter, transparent slot frames, and zero axis-confusion navigation.
class ShrineAttunementMenu {
public:
    static constexpr std::size_t kVisibleCoreRows = ShrineMenuLayout::kVisibleCoreRows;
    static constexpr std::size_t kVisibleGsRows   = ShrineMenuLayout::kVisibleGsRows;

    ShrineAttunementMenu() = default;

    // Pure resolution-independent layout computation (base reference: 1920x1080).
    [[nodiscard]] static ShrineMenuLayout ComputeLayout(float viewport_w, float viewport_h) noexcept;

    // Processes pending Gamepad/KBM/Mouse inputs, enforces auto-close on Shrine exit,
    // and emits draw commands for either the dynamic Shrine banner or the full panel + software cursor.
    // Returns true if anything (banner or full panel) was rendered.
    bool UpdateAndRender(
        UiDrawList&            draw_list,
        UiSharedBridge&        bridge,
        const UiFrameSnapshot& snap,
        float                  viewport_w,
        float                  viewport_h,
        float                  dt_sec);

    // Processes input & state machine without emitting draw commands (useful for headless logic tests).
    void UpdateStateOnly(
        UiSharedBridge&        bridge,
        const UiFrameSnapshot& snap,
        float                  viewport_w = 1920.0f,
        float                  viewport_h = 1080.0f);

    void Reset();

    [[nodiscard]] bool IsVisible() const noexcept { return menu_visible_; }
    [[nodiscard]] bool IsFilterRefinedOnly() const noexcept { return filter_refined_only_; }
    [[nodiscard]] CombatStyle EditingStyle() const noexcept { return editing_style_; }
    [[nodiscard]] ShrineMenuTab ActiveTab() const noexcept { return active_tab_; }
    [[nodiscard]] uint8_t ActiveSlotIndex() const noexcept { return active_slot_idx_; }
    [[nodiscard]] OwnedCoreSortMode SortMode() const noexcept { return sort_mode_; }
    [[nodiscard]] std::size_t CoreCursor() const noexcept { return core_cursor_; }
    [[nodiscard]] std::size_t CoreScroll() const noexcept { return core_scroll_; }
    [[nodiscard]] std::size_t BurstCursor() const noexcept { return burst_cursor_; }
    [[nodiscard]] std::size_t GsCursor() const noexcept { return gs_cursor_; }
    [[nodiscard]] std::size_t GsScroll() const noexcept { return gs_scroll_; }
    [[nodiscard]] bool IsSoftwareCursorVisible() const noexcept { return menu_visible_ && cursor_visible_; }
    [[nodiscard]] std::size_t TotalOwnedCoreCount() const noexcept { return raw_owned_cores_.size(); }
    [[nodiscard]] std::size_t RefinedOwnedCoreCount() const noexcept { return refined_owned_count_; }
    [[nodiscard]] const std::vector<OwnedCoreView>& DisplayedOwnedCores() const noexcept { return displayed_owned_cores_; }
    [[nodiscard]] const std::vector<ClassicGsView>& DisplayedClassicGs() const noexcept { return displayed_gs_catalog_; }

private:
    void SyncCaches(const UiSharedBridge& bridge);
    void RebuildDisplayedOwnedCores();
    void OpenMenu(UiSharedBridge& bridge, const UiFrameSnapshot& snap);
    void CloseAndSaveMenu(UiSharedBridge& bridge);
    void HandleInputEvent(const ShrineMenuInputEvent& ev, UiSharedBridge& bridge, const UiFrameSnapshot& snap);
    void HandleMouseFrame(
        const UiMouseInputState& mouse,
        float                    mx,
        float                    my,
        const ShrineMenuLayout&  layout,
        UiSharedBridge&          bridge,
        const UiFrameSnapshot&   snap);
    void AlignCursorsToSnapshot(const UiFrameSnapshot& snap);
    void EnsureCoreScrollVisible() noexcept;
    void EnsureGsScrollVisible() noexcept;
    void ToggleFilterRefined(UiSharedBridge& bridge);
    void CycleSortMode();

    [[nodiscard]] UiStyleLoadoutSnapshot ActiveStyleSnap(const UiFrameSnapshot& snap) const noexcept;
    [[nodiscard]] int FindEquippedSlotForCore(const UiFrameSnapshot& snap, const OwnedCoreView& core) const noexcept;
    [[nodiscard]] const OwnedCoreView* FindOwnedCoreForSlot(const HudSlotSnapshot& slot) const noexcept;

    void RenderShrineBanner(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderFullMenu(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device,
        float                   viewport_w,
        float                   viewport_h) const;

    void RenderHeaderAndTabs(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderTabSoulCores(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderTabBurstForm(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderTabClassicGs(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderFooterBar(
        UiDrawList&             draw_list,
        const ShrineMenuLayout& layout,
        const UiFrameSnapshot&  snap,
        InputDeviceKind         device) const;

    void RenderSoftwareCursor(UiDrawList& draw_list, float s) const;

    bool                       menu_visible_        = false;
    bool                       filter_refined_only_ = true; // v4.0 default: Refined Top-10!
    CombatStyle                editing_style_       = CombatStyle::Samurai;
    ShrineMenuTab              active_tab_          = ShrineMenuTab::SoulCoreAttunement;
    uint8_t                    active_slot_idx_     = 0u;
    OwnedCoreSortMode          sort_mode_           = OwnedCoreSortMode::Rarity;
    std::size_t                core_cursor_         = 0u;
    std::size_t                core_scroll_         = 0u;
    std::size_t                burst_cursor_        = 0u;
    std::size_t                gs_cursor_           = 0u;
    std::size_t                gs_scroll_           = 0u;
    GsTriggerMode              local_gs_mode_       = GsTriggerMode::DedicatedLtRt;
    bool                       gs_mode_override_    = false;
    float                      anim_time_sec_       = 0.0f;

    // Software cursor & mouse hover state
    float                      cursor_x_            = 0.0f;
    float                      cursor_y_            = 0.0f;
    bool                       cursor_visible_      = false;
    bool                       lmb_down_            = false;
    bool                       banner_hovered_      = false;
    bool                       filter_hovered_      = false;
    bool                       sort_hovered_        = false;
    bool                       gs_mode_hovered_     = false;
    int8_t                     hovered_style_       = -1;
    int8_t                     hovered_tab_         = -1;
    int8_t                     hovered_slot_        = -1;

    uint64_t                   cached_owned_rev_    = 0u;
    uint64_t                   cached_gs_rev_       = 0u;
    std::size_t                refined_owned_count_ = 0u;
    std::vector<OwnedCoreView> raw_owned_cores_{};
    std::vector<OwnedCoreView> displayed_owned_cores_{};
    std::vector<ClassicGsView> displayed_gs_catalog_{};
};

} // namespace yokai
