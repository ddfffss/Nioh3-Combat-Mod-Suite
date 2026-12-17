#include "shrine_attunement_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace yokai {

namespace {

constexpr float kRefHeight = 1080.0f;

[[nodiscard]] UiRect CenteredRect(float cx, float cy, float w, float h) noexcept {
    return UiRect{cx - w * 0.5f, cy - h * 0.5f, w, h};
}

[[nodiscard]] const char* GamepadSlotButtonIcon(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return ui_assets::kBtnXboxX;
        case 1u: return ui_assets::kBtnXboxY;
        case 2u: return ui_assets::kBtnXboxA;
        default: return ui_assets::kBtnXboxX;
    }
}

[[nodiscard]] const char* DefaultKbmSlotButtonIcon(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return ui_assets::kBtnKbmQ;
        case 1u: return ui_assets::kBtnKbmE;
        case 2u: return ui_assets::kBtnKbmM4;
        default: return ui_assets::kBtnKbmQ;
    }
}

[[nodiscard]] const char* SlotGamepadKeyLabel(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return "X";
        case 1u: return "Y";
        case 2u: return "A";
        default: return "X";
    }
}

[[nodiscard]] const char* SlotKbmKeyLabel(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return "Q";
        case 1u: return "E";
        case 2u: return "M4";
        default: return "Q";
    }
}

[[nodiscard]] const char* SlotPositionLabel(uint8_t slot_idx, bool is_en) noexcept {
    if (is_en) {
        switch (slot_idx) {
            case 0u: return "Mid"; // Circle 2
            case 1u: return "Top"; // Circle 1
            case 2u: return "Bot"; // Circle 3
            default: return "Mid";
        }
    }
    switch (slot_idx) {
        case 0u: return "\xE4\xB8\xAD"; // 中 (Circle 2)
        case 1u: return "\xE4\xB8\x8A"; // 上 (Circle 1)
        case 2u: return "\xE4\xB8\x8B"; // 下 (Circle 3)
        default: return "\xE4\xB8\xAD";
    }
}

[[nodiscard]] UiColor BurstCardAccent(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return palette::kVermilion;
        case BurstForm::Feral:   return palette::kSpiritCyan;
        case BurstForm::Phantom: return palette::kYokaiViolet;
        default:                 return palette::kVermilion;
    }
}

[[nodiscard]] bool IsAmeNoMitoriGs(const ClassicGsView& gs) noexcept {
    return gs.is_ultimate ||
           gs.id == kUltimateGsAmeNoMitoriId ||
           gs.id == 102u ||
           gs.badge_key == "ame_no_mitori";
}

[[nodiscard]] std::string DeriveScalingTierLabel(const OwnedCoreView& c, bool is_en) {
    if (is_en && !c.scaling_tier_label_en.empty()) {
        return c.scaling_tier_label_en;
    }
    if (!is_en && !c.scaling_tier_label.empty()) {
        return c.scaling_tier_label;
    }
    char buf[64];
    const char* tier = "B";
    if (c.dmg_scale_mult >= 1.60f) {
        tier = "S+";
    } else if (c.dmg_scale_mult >= 1.40f) {
        tier = "S";
    } else if (c.dmg_scale_mult >= 1.20f) {
        tier = "A";
    } else if (c.dmg_scale_mult < 0.90f) {
        tier = "C";
    }
    if (is_en) {
        std::snprintf(buf, sizeof(buf), "%s Weapon Sync (x%.2f)", tier, c.dmg_scale_mult);
    } else {
        std::snprintf(
            buf,
            sizeof(buf),
            "%s \xE6\xAD\xA6\xE5\x99\xA8\xE5\x90\x8C\xE6\xAD\xA5 (x%.2f)", // S 武器同步 (x1.42)
            tier,
            c.dmg_scale_mult);
    }
    return std::string(buf);
}

// Helper to draw multi-line UTF-8 text cleanly split on '\n' or wrapped by approximate glyph width
// (breaks cleanly on ASCII spaces for English words while preserving CJK character wrapping).
void DrawWrappedText(
    UiDrawList&      draw_list,
    float            x,
    float            y,
    float            max_w,
    float            line_h,
    std::string_view text,
    float            font_size,
    UiColor          color,
    std::size_t      max_lines) {
    if (text.empty() || max_w <= 8.0f || max_lines == 0u) {
        return;
    }
    std::size_t line_idx = 0u;
    std::size_t pos = 0u;
    const std::size_t n = text.size();

    while (pos < n && line_idx < max_lines) {
        while (pos < n && text[pos] == ' ' && line_idx > 0u) {
            ++pos;
        }
        const std::size_t line_start = pos;
        std::size_t last_space = std::string_view::npos;
        float cur_w = 0.0f;
        bool wrapped_early = false;
        while (pos < n) {
            const unsigned char ch = static_cast<unsigned char>(text[pos]);
            if (ch == '\n') {
                break;
            }
            if (ch == ' ') {
                last_space = pos;
            }
            std::size_t char_len = 1u;
            float char_w = font_size * 0.54f;
            if ((ch & 0x80u) == 0u) {
                char_len = 1u;
                char_w = (ch == ' ') ? (font_size * 0.30f) : (font_size * 0.54f);
            } else if ((ch & 0xE0u) == 0xC0u) {
                char_len = 2u;
                char_w = font_size * 0.72f;
            } else if ((ch & 0xF0u) == 0xE0u) {
                char_len = 3u;
                char_w = font_size * 0.96f; // CJK Hanzi
            } else if ((ch & 0xF8u) == 0xF0u) {
                char_len = 4u;
                char_w = font_size * 1.00f;
            }
            if (pos + char_len > n) {
                char_len = n - pos;
            }
            if (cur_w > 0.0f && cur_w + char_w > max_w) {
                wrapped_early = true;
                break;
            }
            cur_w += char_w;
            pos += char_len;
        }

        std::size_t line_end = pos;
        if (wrapped_early && pos < n && (static_cast<unsigned char>(text[pos]) & 0x80u) == 0u &&
            last_space != std::string_view::npos && last_space > line_start) {
            line_end = last_space;
            pos = last_space + 1u;
        }

        const std::string_view segment = text.substr(line_start, line_end - line_start);
        if (!segment.empty()) {
            draw_list.AddText(
                x,
                y + static_cast<float>(line_idx) * line_h,
                segment,
                font_size,
                color,
                false,
                UiTextAlign::Left,
                max_w);
        }
        ++line_idx;
        if (pos < n && text[pos] == '\n') {
            ++pos;
        }
    }
}

} // namespace

const char* OwnedCoreSortModeToZh(OwnedCoreSortMode mode) noexcept {
    switch (mode) {
        case OwnedCoreSortMode::Rarity: return "\xE7\xA8\x80\xE6\x9C\x89\xE5\xBA\xA6";             // 稀有度
        case OwnedCoreSortMode::Level:  return "\xE7\xAD\x89\xE7\xBA\xA7";                         // 等级
        case OwnedCoreSortMode::Attack: return "\xE6\x94\xBB\xE5\x87\xBB\xE5\x8A\x9B";             // 攻击力
        case OwnedCoreSortMode::Cost:   return "\xE7\x81\xB5\xE5\x8A\x9B\xE6\xB6\x88\xE8\x80\x97"; // 灵力消耗
        case OwnedCoreSortMode::Id:     return "\xE7\xBC\x96\xE5\x8F\xB7 ID";                      // 编号 ID
        default:                        return "\xE7\xA8\x80\xE6\x9C\x89\xE5\xBA\xA6";
    }
}

const char* OwnedCoreSortModeToEn(OwnedCoreSortMode mode) noexcept {
    switch (mode) {
        case OwnedCoreSortMode::Rarity: return "Rarity";
        case OwnedCoreSortMode::Level:  return "Level";
        case OwnedCoreSortMode::Attack: return "Attack";
        case OwnedCoreSortMode::Cost:   return "Spirit Cost";
        case OwnedCoreSortMode::Id:     return "Core ID";
        default:                        return "Rarity";
    }
}

const char* OwnedCoreSortModeToLabel(OwnedCoreSortMode mode, bool is_en) noexcept {
    return is_en ? OwnedCoreSortModeToEn(mode) : OwnedCoreSortModeToZh(mode);
}

const char* ShrineMenuTabToZh(ShrineMenuTab tab) noexcept {
    switch (tab) {
        case ShrineMenuTab::SoulCoreAttunement:
            return "\xE9\xAD\x82\xE6\xA0\xB8\xE5\x87\xAD\xE4\xBE\x9D"; // 魂核凭依
        case ShrineMenuTab::BurstFormSelect:
            return "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\x8D\xE5\x87\xBB \xC2\xB7 \xE7\x8C\x9B/\xE8\xBF\x85/\xE5\xB9\xBB"; // 妖怪反击 · 猛/迅/幻
        case ShrineMenuTab::ClassicGsSelect:
            return "\xE5\xA4\xA9\xE5\xBE\xA1\xE9\xB8\x9F \xC2\xB7 \xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8A\x80"; // 天御鸟 · 守护灵技
        default:
            return "\xE9\xAD\x82\xE6\xA0\xB8\xE5\x87\xAD\xE4\xBE\x9D";
    }
}

const char* ShrineMenuTabToEn(ShrineMenuTab tab) noexcept {
    switch (tab) {
        case ShrineMenuTab::SoulCoreAttunement:
            return "Soul Core Attunement";
        case ShrineMenuTab::BurstFormSelect:
            return "Burst Counter \xC2\xB7 B/F/P";
        case ShrineMenuTab::ClassicGsSelect:
            return "Ame-no-Mitori \xC2\xB7 Spirit";
        default:
            return "Soul Core Attunement";
    }
}

const char* ShrineMenuTabToLabel(ShrineMenuTab tab, bool is_en) noexcept {
    return is_en ? ShrineMenuTabToEn(tab) : ShrineMenuTabToZh(tab);
}

ShrineMenuLayout ShrineAttunementMenu::ComputeLayout(float viewport_w, float viewport_h) noexcept {
    ShrineMenuLayout L{};
    const float safe_w = (viewport_w > 1.0f) ? viewport_w : 1920.0f;
    const float safe_h = (viewport_h > 1.0f) ? viewport_h : 1080.0f;
    const float s = safe_h / kRefHeight;
    L.scale = s;

    // 1. Dynamic Shrine Banner (clickable with LMB!)
    const float bar_w = 388.0f * s;
    const float bar_h = 46.0f * s;
    L.banner_rect = UiRect{(safe_w - bar_w) * 0.5f, safe_h - 94.0f * s, bar_w, bar_h};

    // 2. Centered Nioh 3 Lacquer + Antique Gold Panel
    const float panel_w = std::min(1280.0f * s, safe_w * 0.90f);
    const float panel_h = std::min(846.0f * s, safe_h * 0.88f);
    L.panel_rect = UiRect{(safe_w - panel_w) * 0.5f, (safe_h - panel_h) * 0.5f, panel_w, panel_h};

    // 3. Top-left Style Pills ([武士] / [忍者]), Top-right Filter Pill, & 3 Tabs
    const float style_pill_w = 128.0f * s;
    const float style_pill_h = 30.0f * s;
    const float style_pill_gap = 8.0f * s;
    L.style_pill_rects[0] = UiRect{
        L.panel_rect.x + 40.0f * s,
        L.panel_rect.y + 24.0f * s,
        style_pill_w,
        style_pill_h
    };
    L.style_pill_rects[1] = UiRect{
        L.panel_rect.x + 40.0f * s + style_pill_w + style_pill_gap,
        L.panel_rect.y + 24.0f * s,
        style_pill_w,
        style_pill_h
    };

    const float pill_w = 270.0f * s;
    const float pill_h = 30.0f * s;
    L.filter_pill_rect = UiRect{
        L.panel_rect.Right() - 40.0f * s - pill_w,
        L.panel_rect.y + 24.0f * s,
        pill_w,
        pill_h
    };

    const float tab_y = L.panel_rect.y + 96.0f * s;
    const float tab_h = 36.0f * s;
    const float tab_w = 260.0f * s;
    const float tab_gap = 16.0f * s;
    const float total_tabs_w = tab_w * 3.0f + tab_gap * 2.0f;
    const float tab_start_x = L.panel_rect.CenterX() - total_tabs_w * 0.5f;
    for (std::size_t t = 0u; t < 3u; ++t) {
        L.tab_rects[t] = UiRect{tab_start_x + static_cast<float>(t) * (tab_w + tab_gap), tab_y, tab_w, tab_h};
    }

    // 4. Active Tab Body & Footer
    L.body_rect = UiRect{
        L.panel_rect.x + 36.0f * s,
        L.panel_rect.y + 146.0f * s,
        L.panel_rect.w - 72.0f * s,
        L.panel_rect.h - 216.0f * s
    };
    L.footer_rect = UiRect{
        L.panel_rect.x + 36.0f * s,
        L.panel_rect.Bottom() - 56.0f * s,
        L.panel_rect.w - 72.0f * s,
        44.0f * s
    };

    // 5. Tab 0 Geometry (3 Equipped Slots + Sort Pill + List + Detail Card)
    const float top_h = 114.0f * s;
    L.top_bar_rect = UiRect{L.body_rect.x, L.body_rect.y, L.body_rect.w, top_h};

    const float slot_sz = 84.0f * s;
    const float slot_step = 104.0f * s;
    const float first_slot_cx = L.top_bar_rect.x + 68.0f * s;
    const float slot_cy = L.top_bar_rect.CenterY() - 2.0f * s;
    for (std::size_t i = 0u; i < 3u; ++i) {
        L.slot_rects[i] = CenteredRect(first_slot_cx + static_cast<float>(i) * slot_step, slot_cy, slot_sz, slot_sz);
    }

    const float sort_w = 186.0f * s;
    const float sort_h = 30.0f * s;
    L.sort_pill_rect = UiRect{
        L.top_bar_rect.Right() - 122.0f * s - sort_w,
        L.top_bar_rect.y + 66.0f * s,
        sort_w,
        sort_h
    };

    const float list_top = L.top_bar_rect.Bottom() + 14.0f * s;
    const float list_h   = L.body_rect.Bottom() - list_top;
    const float left_w   = L.body_rect.w * 0.61f;
    const float gap_x    = 16.0f * s;
    L.core_list_box   = UiRect{L.body_rect.x, list_top, left_w, list_h};
    L.core_detail_box = UiRect{L.body_rect.x + left_w + gap_x, list_top, L.body_rect.w - left_w - gap_x, list_h};

    const float pad = 8.0f * s;
    const float scrollbar_w = 8.0f * s;
    const float core_row_w = L.core_list_box.w - pad * 2.0f - scrollbar_w - 6.0f * s;
    const float core_row_h = (L.core_list_box.h - pad * 2.0f) / static_cast<float>(kVisibleCoreRows);
    for (std::size_t r = 0u; r < kVisibleCoreRows; ++r) {
        L.core_row_rects[r] = UiRect{
            L.core_list_box.x + pad,
            L.core_list_box.y + pad + static_cast<float>(r) * core_row_h,
            core_row_w,
            core_row_h - 4.0f * s
        };
    }

    // 6. Tab 1 Geometry (3 Burst Counter Cards: Brute / Feral / Phantom)
    const float b_gap = 22.0f * s;
    const float b_card_w = (L.body_rect.w - b_gap * 2.0f) / 3.0f;
    const float b_card_h = L.body_rect.h - 12.0f * s;
    for (std::size_t i = 0u; i < 3u; ++i) {
        L.burst_card_rects[i] = UiRect{
            L.body_rect.x + static_cast<float>(i) * (b_card_w + b_gap),
            L.body_rect.y + 6.0f * s,
            b_card_w,
            b_card_h
        };
    }

    // 7. Tab 2 Geometry (Ultimate / Classic Guardian Spirit Cards led by Ame-no-Mitori)
    const float gs_top_h = 64.0f * s;
    L.gs_top_bar_rect = UiRect{L.body_rect.x, L.body_rect.y, L.body_rect.w, gs_top_h};
    const float mode_pill_w = 220.0f * s;
    const float mode_pill_h = 34.0f * s;
    L.gs_mode_pill_rect = UiRect{
        L.gs_top_bar_rect.Right() - 16.0f * s - mode_pill_w,
        L.gs_top_bar_rect.CenterY() - mode_pill_h * 0.5f,
        mode_pill_w,
        mode_pill_h
    };

    const float gs_list_top = L.gs_top_bar_rect.Bottom() + 14.0f * s;
    const float gs_list_h   = L.body_rect.Bottom() - gs_list_top;
    const float gs_left_w   = L.body_rect.w * 0.59f;
    L.gs_list_box   = UiRect{L.body_rect.x, gs_list_top, gs_left_w, gs_list_h};
    L.gs_detail_box = UiRect{L.body_rect.x + gs_left_w + gap_x, gs_list_top, L.body_rect.w - gs_left_w - gap_x, gs_list_h};

    const float gs_row_w = L.gs_list_box.w - pad * 2.0f - scrollbar_w - 6.0f * s;
    const float gs_row_h = (L.gs_list_box.h - pad * 2.0f) / static_cast<float>(kVisibleGsRows);
    for (std::size_t r = 0u; r < kVisibleGsRows; ++r) {
        L.gs_row_rects[r] = UiRect{
            L.gs_list_box.x + pad,
            L.gs_list_box.y + pad + static_cast<float>(r) * gs_row_h,
            gs_row_w,
            gs_row_h - 4.0f * s
        };
    }

    return L;
}

void ShrineAttunementMenu::Reset() {
    menu_visible_        = false;
    filter_refined_only_ = true;
    editing_style_       = CombatStyle::Samurai;
    active_tab_          = ShrineMenuTab::SoulCoreAttunement;
    active_slot_idx_     = 0u;
    sort_mode_           = OwnedCoreSortMode::Rarity;
    core_cursor_         = 0u;
    core_scroll_         = 0u;
    burst_cursor_        = 0u;
    gs_cursor_           = 0u;
    gs_scroll_           = 0u;
    local_gs_mode_       = GsTriggerMode::DedicatedLtRt;
    gs_mode_override_    = false;
    anim_time_sec_       = 0.0f;
    cursor_x_            = 0.0f;
    cursor_y_            = 0.0f;
    cursor_visible_      = false;
    lmb_down_            = false;
    banner_hovered_      = false;
    filter_hovered_      = false;
    sort_hovered_        = false;
    gs_mode_hovered_     = false;
    hovered_style_       = -1;
    hovered_tab_         = -1;
    hovered_slot_        = -1;
    cached_owned_rev_    = 0u;
    cached_gs_rev_       = 0u;
    refined_owned_count_ = 0u;
    raw_owned_cores_.clear();
    displayed_owned_cores_.clear();
    displayed_gs_catalog_.clear();
}

void ShrineAttunementMenu::SyncCaches(const UiSharedBridge& bridge) {
    const uint64_t owned_rev = bridge.OwnedCoresRevision();
    if (owned_rev != cached_owned_rev_) {
        // STRICT OWNED-ONLY: copy exclusively from the live owned inventory snapshot!
        raw_owned_cores_  = bridge.CopyOwnedCores();
        cached_owned_rev_ = owned_rev;
        RebuildDisplayedOwnedCores();
    }

    const uint64_t gs_rev = bridge.ClassicGsRevision();
    if (gs_rev != cached_gs_rev_) {
        displayed_gs_catalog_ = bridge.CopyClassicGsCatalog();
        cached_gs_rev_        = gs_rev;
        // Lead Tab 2 with Ame-no-Mitori (天御鸟, 100 Reiryoku Ultimate GS)!
        std::stable_sort(
            displayed_gs_catalog_.begin(),
            displayed_gs_catalog_.end(),
            [](const ClassicGsView& a, const ClassicGsView& b) {
                const bool a_ult = IsAmeNoMitoriGs(a);
                const bool b_ult = IsAmeNoMitoriGs(b);
                return a_ult && !b_ult;
            });
        if (displayed_gs_catalog_.empty()) {
            gs_cursor_ = 0u;
            gs_scroll_ = 0u;
        } else if (gs_cursor_ >= displayed_gs_catalog_.size()) {
            gs_cursor_ = displayed_gs_catalog_.size() - 1u;
            EnsureGsScrollVisible();
        }
    }
}

void ShrineAttunementMenu::RebuildDisplayedOwnedCores() {
    refined_owned_count_ = 0u;
    displayed_owned_cores_.clear();
    displayed_owned_cores_.reserve(raw_owned_cores_.size());

    for (const auto& c : raw_owned_cores_) {
        if (c.is_refined) {
            ++refined_owned_count_;
        }
        if (!filter_refined_only_ || c.is_refined) {
            displayed_owned_cores_.push_back(c);
        }
    }

    auto cmp = [mode = sort_mode_](const OwnedCoreView& a, const OwnedCoreView& b) {
        switch (mode) {
            case OwnedCoreSortMode::Rarity:
                if (a.rarity != b.rarity) return a.rarity > b.rarity;
                if (a.level != b.level) return a.level > b.level;
                if (a.plus_value != b.plus_value) return a.plus_value > b.plus_value;
                if (a.attack != b.attack) return a.attack > b.attack;
                if (a.soul_core_id != b.soul_core_id) return a.soul_core_id < b.soul_core_id;
                return a.instance_uid < b.instance_uid;

            case OwnedCoreSortMode::Level:
                if (a.level != b.level) return a.level > b.level;
                if (a.plus_value != b.plus_value) return a.plus_value > b.plus_value;
                if (a.rarity != b.rarity) return a.rarity > b.rarity;
                if (a.attack != b.attack) return a.attack > b.attack;
                if (a.soul_core_id != b.soul_core_id) return a.soul_core_id < b.soul_core_id;
                return a.instance_uid < b.instance_uid;

            case OwnedCoreSortMode::Attack:
                if (a.attack != b.attack) return a.attack > b.attack;
                if (a.level != b.level) return a.level > b.level;
                if (a.rarity != b.rarity) return a.rarity > b.rarity;
                if (a.soul_core_id != b.soul_core_id) return a.soul_core_id < b.soul_core_id;
                return a.instance_uid < b.instance_uid;

            case OwnedCoreSortMode::Cost:
                if (a.reiryoku_cost_int != b.reiryoku_cost_int) return a.reiryoku_cost_int < b.reiryoku_cost_int;
                if (a.attack != b.attack) return a.attack > b.attack;
                if (a.soul_core_id != b.soul_core_id) return a.soul_core_id < b.soul_core_id;
                return a.instance_uid < b.instance_uid;

            case OwnedCoreSortMode::Id:
                if (a.soul_core_id != b.soul_core_id) return a.soul_core_id < b.soul_core_id;
                if (a.level != b.level) return a.level > b.level;
                return a.instance_uid < b.instance_uid;
        }
        return a.instance_uid < b.instance_uid;
    };
    std::stable_sort(displayed_owned_cores_.begin(), displayed_owned_cores_.end(), cmp);

    if (displayed_owned_cores_.empty()) {
        core_cursor_ = 0u;
        core_scroll_ = 0u;
    } else if (core_cursor_ >= displayed_owned_cores_.size()) {
        core_cursor_ = displayed_owned_cores_.size() - 1u;
        EnsureCoreScrollVisible();
    } else {
        EnsureCoreScrollVisible();
    }
}

UiStyleLoadoutSnapshot ShrineAttunementMenu::ActiveStyleSnap(const UiFrameSnapshot& snap) const noexcept {
    if (snap.has_style_loadouts) {
        return snap.style_loadouts[CombatStyleIndex(editing_style_)];
    }
    UiStyleLoadoutSnapshot fallback{};
    for (std::size_t i = 0u; i < 3u; ++i) {
        fallback.slots[i] = snap.slots[i];
    }
    fallback.burst_form   = snap.burst_form;
    fallback.active_gs_id = snap.active_gs_id;
    fallback.gs_cost_int  = snap.gs_cost_int;
    return fallback;
}

void ShrineAttunementMenu::AlignCursorsToSnapshot(const UiFrameSnapshot& snap) {
    const auto style_snap = ActiveStyleSnap(snap);
    const uint8_t bf = static_cast<uint8_t>(style_snap.burst_form);
    burst_cursor_ = (bf <= 2u) ? static_cast<std::size_t>(bf) : 0u;

    local_gs_mode_    = snap.gs_trigger_mode;
    gs_mode_override_ = false;

    if (!displayed_gs_catalog_.empty() && style_snap.active_gs_id != 0u) {
        for (std::size_t i = 0u; i < displayed_gs_catalog_.size(); ++i) {
            if (displayed_gs_catalog_[i].id == style_snap.active_gs_id) {
                gs_cursor_ = i;
                EnsureGsScrollVisible();
                break;
            }
        }
    }
}

void ShrineAttunementMenu::EnsureCoreScrollVisible() noexcept {
    if (displayed_owned_cores_.size() <= kVisibleCoreRows) {
        core_scroll_ = 0u;
        return;
    }
    if (core_cursor_ < core_scroll_) {
        core_scroll_ = core_cursor_;
    } else if (core_cursor_ >= core_scroll_ + kVisibleCoreRows) {
        core_scroll_ = core_cursor_ + 1u - kVisibleCoreRows;
    }
    const std::size_t max_scroll = displayed_owned_cores_.size() - kVisibleCoreRows;
    if (core_scroll_ > max_scroll) {
        core_scroll_ = max_scroll;
    }
}

void ShrineAttunementMenu::EnsureGsScrollVisible() noexcept {
    if (displayed_gs_catalog_.size() <= kVisibleGsRows) {
        gs_scroll_ = 0u;
        return;
    }
    if (gs_cursor_ < gs_scroll_) {
        gs_scroll_ = gs_cursor_;
    } else if (gs_cursor_ >= gs_scroll_ + kVisibleGsRows) {
        gs_scroll_ = gs_cursor_ + 1u - kVisibleGsRows;
    }
    const std::size_t max_scroll = displayed_gs_catalog_.size() - kVisibleGsRows;
    if (gs_scroll_ > max_scroll) {
        gs_scroll_ = max_scroll;
    }
}

void ShrineAttunementMenu::OpenMenu(UiSharedBridge& bridge, const UiFrameSnapshot& snap) {
    menu_visible_  = true;
    editing_style_ = snap.live_combat_style;
    bridge.SetShrineMenuVisible(true);
    bridge.SetShrineBannerVisible(false);
    bridge.SetFilterRefinedOnly(filter_refined_only_);
    AlignCursorsToSnapshot(snap);
}

void ShrineAttunementMenu::CloseAndSaveMenu(UiSharedBridge& bridge) {
    menu_visible_ = false;
    bridge.SetShrineMenuVisible(false);
    bridge.SetShrineBannerVisible(true);
    ShrineMenuAction close_act{};
    close_act.kind = ShrineMenuAction::Kind::SaveAndClose;
    bridge.PushMenuAction(close_act);
}

void ShrineAttunementMenu::ToggleFilterRefined(UiSharedBridge& bridge) {
    filter_refined_only_ = !filter_refined_only_;
    bridge.SetFilterRefinedOnly(filter_refined_only_);
    core_cursor_ = 0u;
    core_scroll_ = 0u;
    RebuildDisplayedOwnedCores();
}

void ShrineAttunementMenu::CycleSortMode() {
    const uint8_t next = static_cast<uint8_t>((static_cast<uint8_t>(sort_mode_) + 1u) % 5u);
    sort_mode_   = static_cast<OwnedCoreSortMode>(next);
    core_cursor_ = 0u;
    core_scroll_ = 0u;
    RebuildDisplayedOwnedCores();
}

void ShrineAttunementMenu::HandleInputEvent(
    const ShrineMenuInputEvent& ev,
    UiSharedBridge&             bridge,
    const UiFrameSnapshot&      snap) {
    if (!snap.shrine_open) {
        return;
    }

    if (ev.source_device == InputDeviceKind::Gamepad) {
        cursor_visible_ = false;
        bridge.SetMouseCursorVisible(false);
    }

    // Banner click or toggle open
    if (ev.banner_clicked_open) {
        if (!menu_visible_) {
            OpenMenu(bridge, snap);
        }
        return;
    }

    if (ev.toggle_menu) {
        if (!menu_visible_) {
            OpenMenu(bridge, snap);
        } else {
            CloseAndSaveMenu(bridge);
        }
        return;
    }

    if (!menu_visible_) {
        return;
    }

    // Cancel B / Esc saves & closes cleanly
    if (ev.cancel_b) {
        CloseAndSaveMenu(bridge);
        return;
    }

    // Wave 9 Independent Samurai (武士) / Ninja (忍者) style switch across ALL 3 tabs
    if (ev.direct_style_idx == 0 || ev.direct_style_idx == 1) {
        const CombatStyle next = (ev.direct_style_idx == 1) ? CombatStyle::Ninja : CombatStyle::Samurai;
        if (editing_style_ != next) {
            editing_style_ = next;
            AlignCursorsToSnapshot(snap);
        }
        return;
    }
    if (ev.toggle_style) {
        editing_style_ = (editing_style_ == CombatStyle::Samurai) ? CombatStyle::Ninja : CombatStyle::Samurai;
        AlignCursorsToSnapshot(snap);
        return;
    }

    // Direct tab click or LB/RB / Q/E tab switch
    if (ev.direct_tab_idx >= 0 && ev.direct_tab_idx <= 2) {
        active_tab_ = static_cast<ShrineMenuTab>(ev.direct_tab_idx);
        AlignCursorsToSnapshot(snap);
        return;
    }
    if (ev.tab_lb) {
        const uint8_t cur = static_cast<uint8_t>(active_tab_);
        active_tab_ = static_cast<ShrineMenuTab>((cur + 2u) % 3u);
        AlignCursorsToSnapshot(snap);
        return;
    }
    if (ev.tab_rb) {
        const uint8_t cur = static_cast<uint8_t>(active_tab_);
        active_tab_ = static_cast<ShrineMenuTab>((cur + 1u) % 3u);
        AlignCursorsToSnapshot(snap);
        return;
    }

    // ---- Tab 0: Soul Core Attunement (STRICT 2-LEVEL AXIS ISOLATION!) ----
    // Left/Right -> equipped slot (0..2) ONLY! NEVER moves list row!
    // Up/Down / Wheel -> Soul Core list row ONLY! NEVER changes equipped slot!
    if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
        if (ev.direct_slot_idx >= 0 && ev.direct_slot_idx <= 2) {
            active_slot_idx_ = static_cast<uint8_t>(ev.direct_slot_idx);
        }
        if (ev.nav_left) {
            active_slot_idx_ = static_cast<uint8_t>((active_slot_idx_ + 2u) % 3u);
        }
        if (ev.nav_right) {
            active_slot_idx_ = static_cast<uint8_t>((active_slot_idx_ + 1u) % 3u);
        }

        if (!displayed_owned_cores_.empty()) {
            const std::size_t count = displayed_owned_cores_.size();
            if (ev.direct_row_idx >= 0 && static_cast<std::size_t>(ev.direct_row_idx) < count) {
                core_cursor_ = static_cast<std::size_t>(ev.direct_row_idx);
                EnsureCoreScrollVisible();
                if (ev.direct_row_equip) {
                    const OwnedCoreView& chosen = displayed_owned_cores_[core_cursor_];
                    ShrineMenuAction act{};
                    act.kind         = ShrineMenuAction::Kind::EquipSlot;
                    act.target_style = editing_style_;
                    act.slot_idx     = active_slot_idx_;
                    act.instance_uid = chosen.instance_uid;
                    act.soul_core_id = chosen.soul_core_id;
                    bridge.PushMenuAction(act);
                }
            }
            if (ev.nav_up) {
                core_cursor_ = (core_cursor_ + count - 1u) % count;
                EnsureCoreScrollVisible();
            }
            if (ev.nav_down) {
                core_cursor_ = (core_cursor_ + 1u) % count;
                EnsureCoreScrollVisible();
            }
            if (ev.wheel_steps != 0) {
                const int32_t steps = ev.wheel_steps;
                if (steps > 0) {
                    const std::size_t d = static_cast<std::size_t>(steps);
                    core_cursor_ = (core_cursor_ >= d) ? (core_cursor_ - d) : 0u;
                } else {
                    const std::size_t d = static_cast<std::size_t>(-steps);
                    core_cursor_ = std::min(count - 1u, core_cursor_ + d);
                }
                EnsureCoreScrollVisible();
            }
        }

        // X / Tab -> toggle Refined Top-10 (default) vs All Owned
        if (ev.toggle_filter) {
            ToggleFilterRefined(bridge);
        }

        // L3 -> cycle sort order
        if (ev.cycle_sort) {
            CycleSortMode();
        }

        // A / Enter -> equip selected OWNED core into active_slot_idx_
        if (ev.confirm_a && !displayed_owned_cores_.empty() && core_cursor_ < displayed_owned_cores_.size()) {
            const OwnedCoreView& chosen = displayed_owned_cores_[core_cursor_];
            ShrineMenuAction act{};
            act.kind         = ShrineMenuAction::Kind::EquipSlot;
            act.target_style = editing_style_;
            act.slot_idx     = active_slot_idx_;
            act.instance_uid = chosen.instance_uid;
            act.soul_core_id = chosen.soul_core_id;
            bridge.PushMenuAction(act);
        }

        // Y / Space / RMB-on-slot -> unequip slot
        if (ev.direct_unequip_slot >= 0 && ev.direct_unequip_slot <= 2) {
            active_slot_idx_ = static_cast<uint8_t>(ev.direct_unequip_slot);
            ShrineMenuAction act{};
            act.kind         = ShrineMenuAction::Kind::UnequipSlot;
            act.target_style = editing_style_;
            act.slot_idx     = active_slot_idx_;
            bridge.PushMenuAction(act);
        } else if (ev.unequip_slot) {
            ShrineMenuAction act{};
            act.kind         = ShrineMenuAction::Kind::UnequipSlot;
            act.target_style = editing_style_;
            act.slot_idx     = active_slot_idx_;
            bridge.PushMenuAction(act);
        }
        return;
    }

    // ---- Tab 1: Burst Counter (Brute / Feral / Phantom, fixed 15 Reiryoku) ----
    if (active_tab_ == ShrineMenuTab::BurstFormSelect) {
        if (ev.direct_row_idx >= 0 && ev.direct_row_idx <= 2) {
            burst_cursor_ = static_cast<std::size_t>(ev.direct_row_idx);
            if (ev.direct_row_equip) {
                ShrineMenuAction act{};
                act.kind         = ShrineMenuAction::Kind::SetBurstForm;
                act.target_style = editing_style_;
                act.burst_form   = static_cast<BurstForm>(burst_cursor_);
                bridge.PushMenuAction(act);
            }
        }
        if (ev.nav_left || ev.nav_up) {
            burst_cursor_ = (burst_cursor_ + 2u) % 3u;
        }
        if (ev.nav_right || ev.nav_down) {
            burst_cursor_ = (burst_cursor_ + 1u) % 3u;
        }
        if (ev.confirm_a) {
            ShrineMenuAction act{};
            act.kind         = ShrineMenuAction::Kind::SetBurstForm;
            act.target_style = editing_style_;
            act.burst_form   = static_cast<BurstForm>(burst_cursor_);
            bridge.PushMenuAction(act);
        }
        return;
    }

    // ---- Tab 2: Ultimate / Classic Guardian Spirit Skills (led by Ame-no-Mitori, 100 Reiryoku) ----
    if (active_tab_ == ShrineMenuTab::ClassicGsSelect) {
        if (!displayed_gs_catalog_.empty()) {
            const std::size_t count = displayed_gs_catalog_.size();
            if (ev.direct_row_idx >= 0 && static_cast<std::size_t>(ev.direct_row_idx) < count) {
                gs_cursor_ = static_cast<std::size_t>(ev.direct_row_idx);
                EnsureGsScrollVisible();
                if (ev.direct_row_equip) {
                    ShrineMenuAction act{};
                    act.kind         = ShrineMenuAction::Kind::SetClassicGs;
                    act.target_style = editing_style_;
                    act.gs_id        = displayed_gs_catalog_[gs_cursor_].id;
                    bridge.PushMenuAction(act);
                }
            }
            // BOTH Up/Down AND Left/Right cleanly move card selection (ZERO hidden mode toggles on arrows!)
            if (ev.nav_up || ev.nav_left) {
                gs_cursor_ = (gs_cursor_ + count - 1u) % count;
                EnsureGsScrollVisible();
            }
            if (ev.nav_down || ev.nav_right) {
                gs_cursor_ = (gs_cursor_ + 1u) % count;
                EnsureGsScrollVisible();
            }
            if (ev.wheel_steps != 0) {
                if (ev.wheel_steps > 0) {
                    const std::size_t d = static_cast<std::size_t>(ev.wheel_steps);
                    gs_cursor_ = (gs_cursor_ >= d) ? (gs_cursor_ - d) : 0u;
                } else {
                    const std::size_t d = static_cast<std::size_t>(-ev.wheel_steps);
                    gs_cursor_ = std::min(count - 1u, gs_cursor_ + d);
                }
                EnsureGsScrollVisible();
            }
        }
        if (ev.confirm_a && !displayed_gs_catalog_.empty() && gs_cursor_ < displayed_gs_catalog_.size()) {
            ShrineMenuAction act{};
            act.kind         = ShrineMenuAction::Kind::SetClassicGs;
            act.target_style = editing_style_;
            act.gs_id        = displayed_gs_catalog_[gs_cursor_].id;
            bridge.PushMenuAction(act);
        }
        // Dedicated X / Tab toggles LT+RT vs ReplaceNativeGs trigger mode on Tab 2
        if (ev.toggle_filter) {
            const GsTriggerMode cur = gs_mode_override_ ? local_gs_mode_ : snap.gs_trigger_mode;
            const GsTriggerMode next = (cur == GsTriggerMode::DedicatedLtRt)
                                           ? GsTriggerMode::ReplaceNativeGs
                                           : GsTriggerMode::DedicatedLtRt;
            local_gs_mode_    = next;
            gs_mode_override_ = true;

            ShrineMenuAction act{};
            act.kind    = ShrineMenuAction::Kind::SetGsTriggerMode;
            act.gs_mode = next;
            bridge.PushMenuAction(act);
        }
    }
}

void ShrineAttunementMenu::HandleMouseFrame(
    const UiMouseInputState& mouse,
    float                    mx,
    float                    my,
    const ShrineMenuLayout&  layout,
    UiSharedBridge&          bridge,
    const UiFrameSnapshot&   snap) {
    banner_hovered_  = false;
    filter_hovered_  = false;
    sort_hovered_    = false;
    gs_mode_hovered_ = false;
    hovered_style_   = -1;
    hovered_tab_     = -1;
    hovered_slot_    = -1;

    if (!menu_visible_) {
        banner_hovered_ = layout.banner_rect.Contains(mx, my);
        if (mouse.lmb_clicked && banner_hovered_) {
            OpenMenu(bridge, snap);
        }
        return;
    }

    // Hover state updates
    for (int8_t si = 0; si < 2; ++si) {
        if (layout.style_pill_rects[si].Contains(mx, my)) {
            hovered_style_ = si;
            break;
        }
    }
    for (int8_t t = 0; t < 3; ++t) {
        if (layout.tab_rects[t].Contains(mx, my)) {
            hovered_tab_ = t;
            break;
        }
    }
    if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
        filter_hovered_ = layout.filter_pill_rect.Contains(mx, my);
        sort_hovered_   = layout.sort_pill_rect.Contains(mx, my);
        for (int8_t i = 0; i < 3; ++i) {
            if (layout.slot_rects[i].Contains(mx, my)) {
                hovered_slot_ = i;
                break;
            }
        }
    } else if (active_tab_ == ShrineMenuTab::ClassicGsSelect) {
        gs_mode_hovered_ = layout.gs_mode_pill_rect.Contains(mx, my);
    }

    // Hover moves list/card selection cleanly on mouse movement (NEVER changes active_slot_idx_!)
    if (mouse.moved_this_frame) {
        if (active_tab_ == ShrineMenuTab::SoulCoreAttunement && !displayed_owned_cores_.empty()) {
            const std::size_t vis_count = std::min(kVisibleCoreRows, displayed_owned_cores_.size() - core_scroll_);
            for (std::size_t r = 0u; r < vis_count; ++r) {
                if (layout.core_row_rects[r].Contains(mx, my)) {
                    core_cursor_ = core_scroll_ + r;
                    break;
                }
            }
        } else if (active_tab_ == ShrineMenuTab::BurstFormSelect) {
            for (std::size_t i = 0u; i < 3u; ++i) {
                if (layout.burst_card_rects[i].Contains(mx, my)) {
                    burst_cursor_ = i;
                    break;
                }
            }
        } else if (active_tab_ == ShrineMenuTab::ClassicGsSelect && !displayed_gs_catalog_.empty()) {
            const std::size_t vis_count = std::min(kVisibleGsRows, displayed_gs_catalog_.size() - gs_scroll_);
            for (std::size_t r = 0u; r < vis_count; ++r) {
                if (layout.gs_row_rects[r].Contains(mx, my)) {
                    gs_cursor_ = gs_scroll_ + r;
                    break;
                }
            }
        }
    }

    // Mouse wheel scrolling (NEVER touches equipped slot!)
    if (mouse.wheel_delta != 0) {
        int32_t steps = mouse.wheel_delta / 120;
        if (steps == 0) {
            steps = (mouse.wheel_delta > 0) ? 1 : -1;
        }
        ShrineMenuInputEvent wev{};
        wev.source_device = InputDeviceKind::Kbm;
        wev.wheel_steps   = steps;
        HandleInputEvent(wev, bridge, snap);
    }

    // Right-click handling: RMB outside panel closes & saves; RMB on Tab 0 slot card unequips that slot
    if (mouse.rmb_clicked) {
        if (!layout.panel_rect.Contains(mx, my)) {
            CloseAndSaveMenu(bridge);
            return;
        }
        if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
            for (int8_t i = 0; i < 3; ++i) {
                if (layout.slot_rects[i].Contains(mx, my)) {
                    ShrineMenuInputEvent uev{};
                    uev.source_device       = InputDeviceKind::Kbm;
                    uev.direct_unequip_slot = i;
                    HandleInputEvent(uev, bridge, snap);
                    return;
                }
            }
        }
        return;
    }

    // Left-click direct actions
    if (mouse.lmb_clicked) {
        // 0. Direct Style Pill clicks ([武士] / [忍者] across ALL 3 tabs)
        if (hovered_style_ >= 0) {
            ShrineMenuInputEvent sev{};
            sev.source_device    = InputDeviceKind::Kbm;
            sev.direct_style_idx = hovered_style_;
            HandleInputEvent(sev, bridge, snap);
            return;
        }

        // 1. Direct tab clicks
        if (hovered_tab_ >= 0) {
            ShrineMenuInputEvent tev{};
            tev.source_device  = InputDeviceKind::Kbm;
            tev.direct_tab_idx = hovered_tab_;
            HandleInputEvent(tev, bridge, snap);
            return;
        }

        if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
            // 2. Filter pill click (Refined Top-10 <-> All Owned)
            if (layout.filter_pill_rect.Contains(mx, my)) {
                ToggleFilterRefined(bridge);
                return;
            }
            // 3. Sort pill click
            if (layout.sort_pill_rect.Contains(mx, my)) {
                CycleSortMode();
                return;
            }
            // 4. Direct equipped slot card click (changes active_slot_idx_ ONLY)
            for (int8_t i = 0; i < 3; ++i) {
                if (layout.slot_rects[i].Contains(mx, my)) {
                    active_slot_idx_ = static_cast<uint8_t>(i);
                    return;
                }
            }
            // 5. Direct Soul Core row click (selects row & equips immediately into active_slot_idx_)
            if (!displayed_owned_cores_.empty()) {
                const std::size_t vis_count = std::min(kVisibleCoreRows, displayed_owned_cores_.size() - core_scroll_);
                for (std::size_t r = 0u; r < vis_count; ++r) {
                    if (layout.core_row_rects[r].Contains(mx, my)) {
                        ShrineMenuInputEvent rev{};
                        rev.source_device    = InputDeviceKind::Kbm;
                        rev.direct_row_idx   = static_cast<int32_t>(core_scroll_ + r);
                        rev.direct_row_equip = true;
                        HandleInputEvent(rev, bridge, snap);
                        return;
                    }
                }
            }
        } else if (active_tab_ == ShrineMenuTab::BurstFormSelect) {
            for (int32_t i = 0; i < 3; ++i) {
                if (layout.burst_card_rects[i].Contains(mx, my)) {
                    ShrineMenuInputEvent bev{};
                    bev.source_device    = InputDeviceKind::Kbm;
                    bev.direct_row_idx   = i;
                    bev.direct_row_equip = true;
                    HandleInputEvent(bev, bridge, snap);
                    return;
                }
            }
        } else if (active_tab_ == ShrineMenuTab::ClassicGsSelect) {
            if (layout.gs_mode_pill_rect.Contains(mx, my)) {
                ShrineMenuInputEvent mev{};
                mev.source_device = InputDeviceKind::Kbm;
                mev.toggle_filter = true;
                HandleInputEvent(mev, bridge, snap);
                return;
            }
            if (!displayed_gs_catalog_.empty()) {
                const std::size_t vis_count = std::min(kVisibleGsRows, displayed_gs_catalog_.size() - gs_scroll_);
                for (std::size_t r = 0u; r < vis_count; ++r) {
                    if (layout.gs_row_rects[r].Contains(mx, my)) {
                        ShrineMenuInputEvent gev{};
                        gev.source_device    = InputDeviceKind::Kbm;
                        gev.direct_row_idx   = static_cast<int32_t>(gs_scroll_ + r);
                        gev.direct_row_equip = true;
                        HandleInputEvent(gev, bridge, snap);
                        return;
                    }
                }
            }
        }
    }
}

void ShrineAttunementMenu::UpdateStateOnly(
    UiSharedBridge&        bridge,
    const UiFrameSnapshot& snap,
    float                  viewport_w,
    float                  viewport_h) {
    SyncCaches(bridge);

    if (gs_mode_override_ && snap.gs_trigger_mode == local_gs_mode_) {
        gs_mode_override_ = false;
    }

    // Auto-close immediately whenever the native Shrine menu exits, menu feature is disabled, or overlay is disabled
    if (!snap.shrine_open || !snap.shrine_menu_enabled || !bridge.IsOverlayEnabled()) {
        if (menu_visible_ || bridge.IsShrineMenuVisible()) {
            menu_visible_ = false;
            bridge.SetShrineMenuVisible(false);
        }
        bridge.SetShrineBannerVisible(false);
        bridge.ClearMenuInputs();
        bridge.ResetMouseTransient();
        cursor_visible_ = false;
        lmb_down_       = false;
        return;
    }

    const float safe_w = (viewport_w > 1.0f) ? viewport_w : 1920.0f;
    const float safe_h = (viewport_h > 1.0f) ? viewport_h : 1080.0f;
    const ShrineMenuLayout layout = ComputeLayout(safe_w, safe_h);

    // Publish live Shrine banner hit rect for safe WndProc click-through isolation
    bridge.SetShrineBannerRect(UiBannerHitRect{
        layout.banner_rect.x,
        layout.banner_rect.y,
        layout.banner_rect.w,
        layout.banner_rect.h
    });

    const bool was_visible = menu_visible_;
    const auto events = bridge.DrainMenuInputs();
    for (const auto& ev : events) {
        HandleInputEvent(ev, bridge, snap);
    }

    UiMouseInputState mouse = bridge.ConsumeMouseFrameState();
    const float scale_x = (mouse.view_w > 1.0f) ? (safe_w / mouse.view_w) : 1.0f;
    const float scale_y = (mouse.view_h > 1.0f) ? (safe_h / mouse.view_h) : 1.0f;
    const float mx = std::clamp(mouse.client_x * scale_x, 0.0f, safe_w);
    const float my = std::clamp(mouse.client_y * scale_y, 0.0f, safe_h);

    if (!was_visible && menu_visible_) {
        // Swallow any same-frame click that just opened the menu so it cannot click through into a row/tab
        mouse.lmb_clicked = false;
        mouse.rmb_clicked = false;
    }

    if (mouse.AnyFrameEvent() || mouse.cursor_visible) {
        cursor_x_       = mx;
        cursor_y_       = my;
        cursor_visible_ = mouse.cursor_visible;
        lmb_down_       = mouse.lmb_down;
        HandleMouseFrame(mouse, mx, my, layout, bridge, snap);
    } else {
        lmb_down_ = mouse.lmb_down;
    }

    bridge.SetShrineBannerVisible(snap.shrine_open && !menu_visible_);
}

bool ShrineAttunementMenu::UpdateAndRender(
    UiDrawList&            draw_list,
    UiSharedBridge&        bridge,
    const UiFrameSnapshot& snap,
    float                  viewport_w,
    float                  viewport_h,
    float                  dt_sec) {
    if (dt_sec > 0.0f && dt_sec < 1.0f) {
        anim_time_sec_ += dt_sec;
        if (anim_time_sec_ > 6283.185f) {
            anim_time_sec_ -= 6283.185f;
        }
    }

    UpdateStateOnly(bridge, snap, viewport_w, viewport_h);

    if (!snap.shrine_open || !snap.shrine_menu_enabled || !bridge.IsOverlayEnabled()) {
        return false;
    }

    const ShrineMenuLayout layout = ComputeLayout(viewport_w, viewport_h);
    const InputDeviceKind device = bridge.ResolveActiveDevice(snap);

    if (!menu_visible_) {
        RenderShrineBanner(draw_list, layout, snap, device);
    } else {
        RenderFullMenu(draw_list, layout, snap, device, viewport_w, viewport_h);
    }
    return true;
}

int ShrineAttunementMenu::FindEquippedSlotForCore(const UiFrameSnapshot& snap, const OwnedCoreView& core) const noexcept {
    const auto style_snap = ActiveStyleSnap(snap);
    for (int i = 0; i < 3; ++i) {
        const auto& sl = style_snap.slots[i];
        if (!sl.valid) continue;
        if (sl.instance_uid != 0u && core.instance_uid != 0u) {
            if (sl.instance_uid == core.instance_uid) return i;
        } else if (sl.soul_core_id == core.soul_core_id) {
            return i;
        }
    }
    return -1;
}

const OwnedCoreView* ShrineAttunementMenu::FindOwnedCoreForSlot(const HudSlotSnapshot& slot) const noexcept {
    if (!slot.valid) return nullptr;
    for (const auto& c : raw_owned_cores_) {
        if (slot.instance_uid != 0u && c.instance_uid == slot.instance_uid) {
            return &c;
        }
    }
    for (const auto& c : raw_owned_cores_) {
        if (c.soul_core_id == slot.soul_core_id) {
            return &c;
        }
    }
    return nullptr;
}

void ShrineAttunementMenu::RenderShrineBanner(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const UiRect& bar = layout.banner_rect;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const float pulse = 0.5f + 0.5f * std::sin(anim_time_sec_ * 3.0f);

    draw_list.AddRectGradientH(
        bar,
        banner_hovered_ ? UiColor::FromRgba(0x2A, 0x1D, 0x15, 0xEE) : palette::kDarkLacquer.WithAlpha(220u),
        banner_hovered_ ? UiColor::FromRgba(0x36, 0x24, 0x18, 0xEE) : UiColor::FromRgba(0x22, 0x1A, 0x13, 0xE6));
    draw_list.AddRectOutline(
        bar,
        banner_hovered_ ? (2.0f * s) : (1.5f * s),
        banner_hovered_ ? palette::kBrightGold : palette::kAntiqueGold.WithAlphaF(0.76f + 0.24f * pulse));

    draw_list.AddRectFilled(UiRect{bar.x + 2.0f * s, bar.y + 4.0f * s, 3.0f * s, bar.h - 8.0f * s}, palette::kVermilion);

    const float icon_sz = 26.0f * s;
    const std::string btn_icon = is_kbm
                                     ? ui_assets::ResolveButtonIconRelPath(snap.kbm_menu_icon, ui_assets::kBtnKbmL)
                                     : std::string(ui_assets::kBtnXboxLs);
    draw_list.AddImage(btn_icon, UiRect{bar.x + 14.0f * s, bar.CenterY() - icon_sz * 0.5f, icon_sz, icon_sz});

    const bool is_en = snap.ui_is_english;
    if (is_kbm) {
        draw_list.AddText(
            bar.x + 48.0f * s,
            bar.y + 11.0f * s,
            is_en ? "[L] Yokai Attunement" : "[L] \xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE6\x90\xAD\xE9\x85\x8D", // [L] 妖怪技搭配
            18.0f * s,
            palette::kBrightGold,
            true);
        draw_list.AddText(
            bar.Right() - 16.0f * s,
            bar.y + 14.0f * s,
            is_en ? "(Click)" : "(\xE9\xBC\xA0\xE6\xA0\x87\xE5\x8F\xAF\xE7\x82\xB9)", // (鼠标可点)
            13.5f * s,
            palette::kRefinedMint,
            false,
            UiTextAlign::Right);
    } else {
        draw_list.AddText(
            bar.x + 48.0f * s,
            bar.y + 11.0f * s,
            is_en ? "[L3] Yokai Attunement" : "[L3] \xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE6\x90\xAD\xE9\x85\x8D", // [L3] 妖怪技搭配
            18.0f * s,
            palette::kBrightGold,
            true);
        draw_list.AddText(
            bar.Right() - 16.0f * s,
            bar.y + 14.0f * s,
            is_en ? "(R3 Alt)" : "(R3 \xE5\xA4\x87\xE7\x94\xA8)", // (R3 备用)
            13.5f * s,
            palette::kMutedParchment,
            false,
            UiTextAlign::Right);
    }
}

void ShrineAttunementMenu::RenderFullMenu(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device,
    float                   viewport_w,
    float                   viewport_h) const {
    const float safe_w = (viewport_w > 1.0f) ? viewport_w : 1920.0f;
    const float safe_h = (viewport_h > 1.0f) ? viewport_h : 1080.0f;
    const float s = layout.scale;
    const UiRect& panel = layout.panel_rect;

    // 1. Subtle atmospheric dark scrim behind Shrine panel (RMB here saves & closes)
    draw_list.AddRectFilled(UiRect{0.0f, 0.0f, safe_w, safe_h}, UiColor::FromRgba(0x06, 0x05, 0x04, 0x9C));

    // 2. Centered Nioh 3 Lacquer + Antique Gold Panel (9-sliced shrine_panel_bg.png)
    draw_list.AddRectFilled(panel, palette::kLacquerPanel);
    draw_list.AddImageNineSlice(
        ui_assets::kShrinePanelBg,
        panel,
        1024.0f,
        640.0f,
        96.0f,
        48.0f * s,
        palette::kPureWhite);
    draw_list.AddRectOutline(panel, 1.5f * s, palette::kAntiqueGold.WithAlpha(220u));

    // 3. Header + Clickable Style Pills + Tabs + Filter Pill
    RenderHeaderAndTabs(draw_list, layout, snap, device);

    // 4. Active Tab Body
    switch (active_tab_) {
        case ShrineMenuTab::SoulCoreAttunement:
            RenderTabSoulCores(draw_list, layout, snap, device);
            break;
        case ShrineMenuTab::BurstFormSelect:
            RenderTabBurstForm(draw_list, layout, snap, device);
            break;
        case ShrineMenuTab::ClassicGsSelect:
            RenderTabClassicGs(draw_list, layout, snap, device);
            break;
    }

    // 5. Context-Sensitive Device-Aware Footer Bar
    RenderFooterBar(draw_list, layout, snap, device);

    // 6. Custom Software Mouse Cursor ON TOP of everything whenever KBM/mouse active!
    if (cursor_visible_) {
        RenderSoftwareCursor(draw_list, s);
    }
}

void ShrineAttunementMenu::RenderHeaderAndTabs(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const UiRect& panel = layout.panel_rect;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const bool is_en  = snap.ui_is_english;

    // Top-left clickable Style Pills: [ 武士 ] / [ Samurai ] & [ 忍者 ] / [ Ninja ] across ALL 3 tabs!
    for (int8_t si = 0; si < 2; ++si) {
        const CombatStyle st = (si == 1) ? CombatStyle::Ninja : CombatStyle::Samurai;
        const bool is_editing = (editing_style_ == st);
        const bool is_live    = (snap.live_combat_style == st);
        const bool is_hov     = (hovered_style_ == si);
        const UiRect& sp      = layout.style_pill_rects[si];
        const UiColor accent  = (st == CombatStyle::Samurai) ? palette::kVermilion : palette::kSpiritCyan;
        const UiColor border  = (st == CombatStyle::Samurai) ? palette::kBrightGold : palette::kUltCyanWhite;

        draw_list.AddRectFilled(
            sp,
            is_editing
                ? (is_hov ? accent.WithAlpha(185u) : accent.WithAlpha(130u))
                : (is_hov ? palette::kLacquerRowSel : palette::kDarkLacquer.WithAlpha(220u)));
        draw_list.AddRectOutline(
            sp,
            (is_editing || is_hov) ? (1.6f * s) : (1.1f * s),
            is_editing ? border : (is_hov ? palette::kAntiqueGold : palette::kDimGold.WithAlpha(170u)));

        std::string lbl = CombatStyleToLabel(st, is_en);
        if (is_live) {
            lbl += is_en ? " (Live)" : " (\xE5\xBD\x93\xE5\x89\x8D)"; // (当前)
        }
        draw_list.AddText(
            sp.CenterX(),
            sp.y + 7.0f * s,
            lbl,
            13.0f * s,
            is_editing ? palette::kWarmIvory : (is_hov ? border : palette::kMutedParchment),
            is_editing,
            UiTextAlign::Center,
            sp.w - 8.0f * s);
    }

    // Title
    draw_list.AddText(
        panel.CenterX(),
        panel.y + 18.0f * s,
        is_en ? "Shrine \xC2\xB7 Soul Core Attunement"
              : "\xE7\xA5\x9E\xE7\xA4\xBE \xC2\xB7 \xE9\xAD\x82\xE6\xA0\xB8\xE5\x87\xAD\xE4\xBE\x9D", // 神社 · 魂核凭依
        28.0f * s,
        palette::kBrightGold,
        true,
        UiTextAlign::Center);

    draw_list.AddText(
        panel.CenterX(),
        panel.y + 50.0f * s,
        "NIOH 3 v4.1  \xC2\xB7  TOP-10 REFINED SOUL CORES  \xC2\xB7  BURST COLOR ORB  \xC2\xB7  AME-NO-MITORI",
        11.5f * s,
        palette::kAntiqueGold.WithAlpha(210u),
        false,
        UiTextAlign::Center);

    // Top-right clickable Filter Pill on Tab 0 (Refined Top-10 [default] vs All Owned)
    if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
        const UiRect& fp = layout.filter_pill_rect;
        draw_list.AddRectFilled(
            fp,
            filter_refined_only_
                ? (filter_hovered_ ? palette::kVermilion.WithAlpha(165u) : palette::kVermilion.WithAlpha(110u))
                : (filter_hovered_ ? palette::kLacquerRowSel : palette::kDarkLacquer.WithAlpha(220u)));
        draw_list.AddRectOutline(
            fp,
            filter_hovered_ ? (1.6f * s) : (1.1f * s),
            filter_refined_only_ ? palette::kBrightGold : palette::kAntiqueGold);

        char fbuf[96];
        if (filter_refined_only_) {
            std::snprintf(
                fbuf,
                sizeof(fbuf),
                is_en ? "\xE2\x98\x85 Refined Top-10 (%zu/%zu)  [%s]"
                      : "\xE2\x98\x85 \xE7\xB2\xBE\xE4\xBF\xAE Top-10 (%zu/%zu)  [%s]", // ★ 精修 Top-10 (N/M) [Tab/X]
                refined_owned_count_,
                raw_owned_cores_.size(),
                is_kbm ? "Tab" : "X");
        } else {
            std::snprintf(
                fbuf,
                sizeof(fbuf),
                is_en ? "All Owned (%zu)  [%s]"
                      : "\xE5\x85\xA8\xE9\x83\xA8\xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89 (%zu)  [%s]", // 全部已持有 (M) [Tab/X]
                raw_owned_cores_.size(),
                is_kbm ? "Tab" : "X");
        }
        draw_list.AddText(
            fp.CenterX(),
            fp.y + 7.0f * s,
            fbuf,
            12.5f * s,
            filter_refined_only_ ? palette::kBrightGold : palette::kWarmIvory,
            true,
            UiTextAlign::Center,
            fp.w - 10.0f * s);
    }

    // Filigree divider ornament (1024x128)
    const float orn_w = std::min(panel.w - 80.0f * s, 760.0f * s);
    const float orn_h = 32.0f * s;
    draw_list.AddImage(
        ui_assets::kShrineHeaderOrnament,
        UiRect{panel.CenterX() - orn_w * 0.5f, panel.y + 62.0f * s, orn_w, orn_h});

    // Tab Strip (LB/Q [Tab 0] [Tab 1] [Tab 2] RB/E)
    const float btn_sz = 24.0f * s;
    const UiRect& first_tab = layout.tab_rects[0];
    const UiRect& last_tab  = layout.tab_rects[2];
    draw_list.AddImage(
        is_kbm ? ui_assets::kBtnKbmQ : ui_assets::kBtnXboxLb,
        UiRect{first_tab.x - btn_sz - 12.0f * s, first_tab.CenterY() - btn_sz * 0.5f, btn_sz, btn_sz});
    draw_list.AddImage(
        is_kbm ? ui_assets::kBtnKbmE : ui_assets::kBtnXboxRb,
        UiRect{last_tab.Right() + 12.0f * s, last_tab.CenterY() - btn_sz * 0.5f, btn_sz, btn_sz});

    for (uint8_t t = 0u; t < 3u; ++t) {
        const auto tab_enum = static_cast<ShrineMenuTab>(t);
        const bool selected = (active_tab_ == tab_enum);
        const bool hovered  = (hovered_tab_ == static_cast<int8_t>(t));
        const UiRect& tr    = layout.tab_rects[t];

        if (selected) {
            draw_list.AddRectGradientV(
                tr,
                UiColor::FromRgba(0x46, 0x26, 0x1A, 0xF0),
                UiColor::FromRgba(0x24, 0x18, 0x12, 0xF0));
            draw_list.AddRectOutline(tr, 1.5f * s, palette::kBrightGold);
            draw_list.AddRectFilled(UiRect{tr.x + 8.0f * s, tr.Bottom() - 3.0f * s, tr.w - 16.0f * s, 3.0f * s}, palette::kVermilion);
        } else {
            draw_list.AddRectFilled(tr, hovered ? palette::kLacquerRowHov : palette::kLacquerCard.WithAlpha(180u));
            draw_list.AddRectOutline(tr, 1.0f * s, hovered ? palette::kAntiqueGold : palette::kDimGold.WithAlpha(160u));
        }

        draw_list.AddText(
            tr.CenterX(),
            tr.y + 8.0f * s,
            ShrineMenuTabToLabel(tab_enum, is_en),
            15.5f * s,
            selected ? palette::kWarmIvory : (hovered ? palette::kBrightGold : palette::kMutedParchment),
            selected,
            UiTextAlign::Center);
    }
}

void ShrineAttunementMenu::RenderTabSoulCores(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const bool is_en  = snap.ui_is_english;
    const float pulse = 0.5f + 0.5f * std::sin(anim_time_sec_ * 3.6f);

    // ---- Top Attunement Summary Bar (3 Slots + Equipped Totals + Clickable Sort Pill) ----
    const UiRect& top_bar = layout.top_bar_rect;
    draw_list.AddRectFilled(top_bar, palette::kLacquerCard);
    draw_list.AddRectOutline(top_bar, 1.0f * s, palette::kDimGold.WithAlpha(185u));

    const auto style_snap = ActiveStyleSnap(snap);
    uint32_t total_atk = 0u;
    uint32_t total_def = 0u;

    for (uint8_t i = 0u; i < 3u; ++i) {
        const UiRect& sr      = layout.slot_rects[i];
        const bool is_target  = (active_slot_idx_ == i);
        const bool is_hovered = (hovered_slot_ == static_cast<int8_t>(i));
        const HudSlotSnapshot& sl = style_snap.slots[i];

        const OwnedCoreView* slot_oc = FindOwnedCoreForSlot(sl);
        if (slot_oc != nullptr) {
            total_atk += slot_oc->attack;
            total_def += slot_oc->defense;
        }

        // Layer 0: Active/Hover glow behind slot
        if (is_target || is_hovered) {
            const UiRect gr = CenteredRect(sr.CenterX(), sr.CenterY(), sr.w * 1.24f, sr.h * 1.24f);
            draw_list.AddImage(
                ui_assets::kHudSlotGlow,
                gr,
                palette::kBrightGold.WithAlphaF(is_target ? (0.65f + 0.30f * pulse) : 0.42f),
                UiBlendMode::Additive);
        }

        // Layer 1: Subtle translucent dark diamond backing (NEVER over the portrait!)
        const UiRect inner = CenteredRect(sr.CenterX(), sr.CenterY(), sr.w * 0.74f, sr.h * 0.74f);
        draw_list.AddDiamondFilled(inner, palette::kDarkLacquer.WithAlpha(150u));

        // Layer 2: 4K Soul Core portrait rendered UNDER transparent ui/hud_slot_frame.png (alpha=0 center!)
        if (sl.valid && sl.soul_core_id != 0u) {
            const UiRect pr = CenteredRect(sr.CenterX(), sr.CenterY(), sr.w * 0.72f, sr.h * 0.72f);
            draw_list.AddImage(ui_assets::ResolveSoulCoreIconRelPath(sl.soul_core_id), pr);
        } else {
            draw_list.AddText(sr.CenterX(), sr.CenterY() - 7.0f * s, is_en ? "Empty" : "\xE7\xA9\xBA", 14.0f * s, palette::kDimGold, false, UiTextAlign::Center); // 空
        }

        // Layer 3: Fixed 100%-transparent-interior ui/hud_slot_frame.png ON TOP -> portrait 100% visible!
        draw_list.AddImage(
            ui_assets::kHudSlotFrame,
            sr,
            is_target ? palette::kBrightGold : (is_hovered ? palette::kWarmIvory : palette::kPureWhite));

        // Layer 4: Serif integer Reiryoku cost (top-left) + Device-aware key badge (bottom-right)
        const uint32_t disp_slot_cost = (sl.reiryoku_cost_int > 0u)
                                            ? sl.reiryoku_cost_int
                                            : ((slot_oc != nullptr) ? slot_oc->reiryoku_cost_int : 0u);
        if (sl.valid && disp_slot_cost > 0u) {
            char cbuf[16];
            std::snprintf(cbuf, sizeof(cbuf), "%u", disp_slot_cost);
            draw_list.AddText(
                sr.x + 2.0f * s,
                sr.y + 1.0f * s,
                cbuf,
                14.5f * s,
                palette::kPearlOrbMist,
                true,
                UiTextAlign::Left,
                0.0f,
                true,
                /*serif=*/true);
        }

        const float bsz = 21.0f * s;
        const std::string slot_btn = is_kbm
                                         ? ui_assets::ResolveButtonIconRelPath(snap.kbm_slot_icons[i], DefaultKbmSlotButtonIcon(i))
                                         : std::string(GamepadSlotButtonIcon(i));
        draw_list.AddImage(slot_btn, CenteredRect(sr.Right() - 4.0f * s, sr.Bottom() - 4.0f * s, bsz, bsz));
    }

    // Center Summary Block: Active Slot (clearly showing Top/Mid/Bot HUD orb position!) + Total ATK/DEF
    const float mid_x = top_bar.x + 354.0f * s;
    char slot_hdr[160];
    if (is_kbm) {
        std::snprintf(
            slot_hdr,
            sizeof(slot_hdr),
            is_en ? "Target Slot:  Alt + %s (%s)  (Slot %u/3 \xC2\xB7 LMB Select / RMB Unequip)"
                  : "\xE5\xBD\x93\xE5\x89\x8D\xE7\x9B\xAE\xE6\xA0\x87\xE6\xA7\xBD\xE4\xBD\x8D:  Alt + %s (%s)  (\xE6\xA7\xBD\xE4\xBD\x8D %u/3 \xC2\xB7 \xE5\xB7\xA6\xE9\x94\xAE\xE9\x80\x89\xE6\xA7\xBD/\xE5\x8F\xB3\xE9\x94\xAE\xE5\x8D\xB8\xE4\xB8\x8B)",
            SlotKbmKeyLabel(active_slot_idx_),
            SlotPositionLabel(active_slot_idx_, is_en),
            static_cast<unsigned>(active_slot_idx_ + 1u));
    } else {
        std::snprintf(
            slot_hdr,
            sizeof(slot_hdr),
            is_en ? "Target Slot:  LT + %s (%s)  (Slot %u/3 \xC2\xB7 Left/Right Switch)"
                  : "\xE5\xBD\x93\xE5\x89\x8D\xE7\x9B\xAE\xE6\xA0\x87\xE6\xA7\xBD\xE4\xBD\x8D:  LT + %s (%s)  (\xE6\xA7\xBD\xE4\xBD\x8D %u/3 \xC2\xB7 \xE5\xB7\xA6\xE5\x8F\xB3\xE5\x88\x87\xE6\xA7\xBD)",
            SlotGamepadKeyLabel(active_slot_idx_),
            SlotPositionLabel(active_slot_idx_, is_en),
            static_cast<unsigned>(active_slot_idx_ + 1u));
    }
    draw_list.AddText(mid_x, top_bar.y + 13.0f * s, slot_hdr, 16.0f * s, palette::kBrightGold, true);

    char stat_line[160];
    std::snprintf(
        stat_line,
        sizeof(stat_line),
        is_en ? "Attuned Total:  ATK +%u  /  DEF +%u   |   Showing: %zu / %zu"
              : "\xE5\xB7\xB2\xE5\x87\xAD\xE4\xBE\x9D\xE6\x80\xBB\xE5\xB1\x9E\xE6\x80\xA7:  ATK +%u  /  DEF +%u   |   \xE5\xBD\x93\xE5\x89\x8D\xE6\x98\xBE\xE7\xA4\xBA: %zu / %zu \xE6\x9E\x9A",
        total_atk,
        total_def,
        displayed_owned_cores_.size(),
        raw_owned_cores_.size());
    draw_list.AddText(mid_x, top_bar.y + 41.0f * s, stat_line, 14.0f * s, palette::kWarmIvory);

    std::string mode_line;
    if (is_en) {
        mode_line = std::string("Editing: ") + CombatStyleToLabel(editing_style_, true) +
                    "   |   Burst: " + BurstFormToLabel(style_snap.burst_form, true) +
                    " (15 Spirit)   |   Filter: " +
                    (filter_refined_only_ ? "Refined Top-10" : "All Owned");
    } else {
        mode_line = std::string("\xE5\xBD\x93\xE5\x89\x8D\xE7\xBC\x96\xE8\xBE\x91: ") + CombatStyleToZh(editing_style_) +
                    "   |   \xE5\xA6\x96\xE5\x8F\x8D: " + BurstFormToZh(style_snap.burst_form) +
                    " (15 \xE7\x81\xB5\xE5\x8A\x9B)   |   \xE7\xAD\x9B\xE9\x80\x89: " +
                    (filter_refined_only_ ? "\xE7\xB2\xBE\xE4\xBF\xAE Top-10" : "\xE5\x85\xA8\xE9\x83\xA8\xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89");
    }
    draw_list.AddText(mid_x, top_bar.y + 71.0f * s, mode_line, 13.0f * s, palette::kAntiqueGold);

    // Clickable Sort Pill
    const UiRect& sp = layout.sort_pill_rect;
    draw_list.AddRectFilled(sp, sort_hovered_ ? palette::kLacquerRowSel : palette::kDarkLacquer.WithAlpha(220u));
    draw_list.AddRectOutline(sp, sort_hovered_ ? (1.5f * s) : (1.0f * s), sort_hovered_ ? palette::kBrightGold : palette::kAntiqueGold);
    std::string sort_lbl =
        std::string(is_en ? (is_kbm ? "Sort: " : "[L3] Sort: ") : (is_kbm ? "\xE6\x8E\x92\xE5\xBA\x8F: " : "[L3] \xE6\x8E\x92\xE5\xBA\x8F: ")) +
        OwnedCoreSortModeToLabel(sort_mode_, is_en);
    draw_list.AddText(sp.CenterX(), sp.y + 7.0f * s, sort_lbl, 12.5f * s, palette::kBrightGold, true, UiTextAlign::Center);

    // Right mini badges: Burst Counter emblem + Live v4.1 Burst-Color Orb 4 preview (Ame-no-Mitori / active GS)
    const float mini_sz = 46.0f * s;
    draw_list.AddImage(
        ui_assets::ResolveBurstEmblemRelPath(style_snap.burst_form),
        UiRect{top_bar.Right() - mini_sz * 2.0f - 22.0f * s, top_bar.CenterY() - mini_sz * 0.5f, mini_sz, mini_sz});
    const UiRect mini_orb4{top_bar.Right() - mini_sz - 14.0f * s, top_bar.CenterY() - mini_sz * 0.5f, mini_sz, mini_sz};
    draw_list.AddImage(ui_assets::ResolveOrbUltBgRelPath(style_snap.burst_form), mini_orb4);
    draw_list.AddImage(
        ui_assets::ResolveOrbUltGlowRelPath(style_snap.burst_form),
        CenteredRect(mini_orb4.CenterX(), mini_orb4.CenterY(), mini_sz * 1.06f, mini_sz * 1.06f),
        palette::kPureWhite.WithAlpha(220u));
    draw_list.AddImage(ui_assets::ResolveOrbGsIconRelPath(style_snap.active_gs_id, ""), mini_orb4);

    // ---- Main Split: Left Scrollable Owned List + Right Detail Card ----
    const UiRect& list_box   = layout.core_list_box;
    const UiRect& detail_box = layout.core_detail_box;

    draw_list.AddRectFilled(list_box, palette::kLacquerCard.WithAlpha(210u));
    draw_list.AddRectOutline(list_box, 1.0f * s, palette::kDimGold.WithAlpha(180u));

    if (displayed_owned_cores_.empty()) {
        if (filter_refined_only_ && !raw_owned_cores_.empty()) {
            draw_list.AddText(
                list_box.CenterX(),
                list_box.CenterY() - 20.0f * s,
                is_en ? "No owned Soul Cores match the Refined Top-10 filter"
                      : "\xE5\xBD\x93\xE5\x89\x8D\xE7\xB2\xBE\xE4\xBF\xAE Top-10 \xE7\xAD\x9B\xE9\x80\x89\xE4\xB8\x8B\xE6\x9A\x82\xE6\x97\xA0\xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89\xE9\xAD\x82\xE6\xA0\xB8", // 当前精修 Top-10 筛选下暂无已持有魂核
                18.0f * s,
                palette::kBrightGold,
                true,
                UiTextAlign::Center);
            char hint_buf[180];
            std::snprintf(
                hint_buf,
                sizeof(hint_buf),
                is_en ? "You own %zu Soul Cores \xE2\x80\x94 press [X] / [Tab] or click top-right for All Owned"
                      : "\xE8\x83\x8C\xE5\x8C\x85\xE5\x85\xB1\xE6\x9C\x89 %zu \xE6\x9E\x9A\xE9\xAD\x82\xE6\xA0\xB8\xEF\xBC\x8C\xE6\x8C\x89 [X] / [Tab] \xE6\x88\x96\xE7\x82\xB9\xE5\x87\xBB\xE5\x8F\xB3\xE4\xB8\x8A\xE8\xA7\x92\xE5\x88\x87\xE6\x8D\xA2\xE3\x80\x8C\xE5\x85\xA8\xE9\x83\xA8\xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89\xE3\x80\x8D",
                raw_owned_cores_.size());
            draw_list.AddText(
                list_box.CenterX(),
                list_box.CenterY() + 14.0f * s,
                hint_buf,
                14.0f * s,
                palette::kWarmIvory,
                false,
                UiTextAlign::Center,
                list_box.w - 32.0f * s);
        } else {
            draw_list.AddText(
                list_box.CenterX(),
                list_box.CenterY() - 18.0f * s,
                is_en ? "No Soul Cores in Inventory"
                      : "\xE8\x83\x8C\xE5\x8C\x85\xE4\xB8\xAD\xE6\x9A\x82\xE6\x97\xA0\xE9\xAD\x82\xE6\xA0\xB8", // 背包中暂无魂核
                20.0f * s,
                palette::kAntiqueGold,
                true,
                UiTextAlign::Center);
            draw_list.AddText(
                list_box.CenterX(),
                list_box.CenterY() + 14.0f * s,
                is_en ? "Only actually owned Soul Cores are shown (defeat Yokai to obtain)"
                      : "\xE4\xBB\x85\xE6\x98\xBE\xE7\xA4\xBA\xE5\xAE\x9E\xE9\x99\x85\xE6\x8B\xA5\xE6\x9C\x89\xE7\x9A\x84\xE9\xAD\x82\xE6\xA0\xB8\xEF\xBC\x88\xE5\x87\xBB\xE8\xB4\xA5\xE5\xA6\x96\xE6\x80\xAA\xE8\x8E\xB7\xE5\xBE\x97\xE5\x90\x8E\xE8\x87\xAA\xE5\x8A\xA8\xE5\x90\x8C\xE6\xAD\xA5\xEF\xBC\x89",
                14.0f * s,
                palette::kMutedParchment,
                false,
                UiTextAlign::Center,
                list_box.w - 32.0f * s);
        }
    } else {
        const float pad = 8.0f * s;
        const float scrollbar_w = 8.0f * s;
        draw_list.PushClipRect(UiRect{list_box.x + 2.0f * s, list_box.y + 2.0f * s, list_box.w - 4.0f * s, list_box.h - 4.0f * s});
        const std::size_t end_idx = std::min(displayed_owned_cores_.size(), core_scroll_ + kVisibleCoreRows);
        for (std::size_t idx = core_scroll_; idx < end_idx; ++idx) {
            const OwnedCoreView& core = displayed_owned_cores_[idx];
            const std::size_t vis_row = idx - core_scroll_;
            const UiRect& row = layout.core_row_rects[vis_row];
            const bool selected = (idx == core_cursor_);
            const int eq_slot = FindEquippedSlotForCore(snap, core);

            if (selected) {
                draw_list.AddRectGradientH(row, palette::kLacquerRowSel, UiColor::FromRgba(0x1E, 0x16, 0x12, 0xEB));
                draw_list.AddImage(ui_assets::kNativeYashiroCursor, row, palette::kPureWhite.WithAlpha(64u));
                draw_list.AddRectOutline(row, 1.5f * s, palette::kBrightGold);
                draw_list.AddRectFilled(UiRect{row.x + 2.0f * s, row.y + 4.0f * s, 3.0f * s, row.h - 8.0f * s}, palette::kVermilion);
            } else {
                draw_list.AddRectFilled(row, palette::kLacquerRow);
                draw_list.AddRectOutline(row, 1.0f * s, palette::kDimGold.WithAlpha(85u));
            }

            // 4K Portrait thumbnail
            const float thumb_sz = std::min(row.h - 10.0f * s, 46.0f * s);
            const UiRect thumb{row.x + 12.0f * s, row.CenterY() - thumb_sz * 0.5f, thumb_sz, thumb_sz};
            draw_list.AddImage(ui_assets::ResolveSoulCoreIconRelPath(core.soul_core_id), thumb);
            draw_list.AddRectOutline(thumb, 1.0f * s, palette::RarityColor(core.rarity).WithAlpha(185u));

            // Title line: Name + Lv (+plus)
            const float tx = thumb.Right() + 12.0f * s;
            std::string title;
            if (is_en) {
                title = core.name_en.empty() ? core.name_zh : core.name_en;
            } else {
                title = core.name_zh.empty() ? core.name_en : core.name_zh;
                if (!core.name_en.empty() && !core.name_zh.empty()) {
                    title += " / ";
                    title += core.name_en;
                }
            }
            char lv_buf[32];
            if (core.plus_value > 0u) {
                std::snprintf(lv_buf, sizeof(lv_buf), "  Lv.%u (+%u)", core.level, core.plus_value);
            } else {
                std::snprintf(lv_buf, sizeof(lv_buf), "  Lv.%u", core.level);
            }
            title += lv_buf;

            draw_list.AddText(
                tx,
                row.y + 6.0f * s,
                title,
                15.0f * s,
                palette::RarityColor(core.rarity),
                selected,
                UiTextAlign::Left,
                row.w - (tx - row.x) - 224.0f * s);

            // Second line: First real perk or localized summary (NEVER Rank 0/5!)
            std::string sub;
            const std::string& loc_summary = is_en
                                                 ? (!core.summary_en.empty() ? core.summary_en : core.summary_zh)
                                                 : (!core.summary_zh.empty() ? core.summary_zh : core.summary_en);
            if (core.perk_count > 0u && !core.perk_lines[0].empty()) {
                sub = core.perk_lines[0];
            } else if (!loc_summary.empty()) {
                sub = loc_summary;
            } else if (is_en) {
                sub = core.is_morph
                          ? (core.is_steerable ? "Yokai Morph \xC2\xB7 Steerable" : "Yokai Morph")
                          : "Yokai Summon";
            } else {
                sub = core.is_morph
                          ? (core.is_steerable
                                 ? "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\x98\xE8\xBA\xAB \xC2\xB7 \xE5\x8F\xAF\xE8\xBD\xAC\xE5\x90\x91"
                                 : "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\x98\xE8\xBA\xAB")
                          : "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\xAC\xE5\x94\xA4";
            }
            draw_list.AddText(
                tx,
                row.y + 28.0f * s,
                sub,
                12.5f * s,
                palette::kMutedParchment,
                false,
                UiTextAlign::Left,
                row.w - (tx - row.x) - 224.0f * s);

            // Right stats column: ATK/DEF + Fixed integer Reiryoku cost (NO Rank! NO '%'!)
            const float stat_right = row.Right() - 114.0f * s;
            char atk_buf[48];
            std::snprintf(atk_buf, sizeof(atk_buf), "ATK +%u / DEF +%u", core.attack, core.defense);
            draw_list.AddText(stat_right, row.y + 8.0f * s, atk_buf, 13.0f * s, palette::kWarmIvory, false, UiTextAlign::Right);

            char cost_buf[36];
            std::snprintf(
                cost_buf,
                sizeof(cost_buf),
                is_en ? "%u Spirit" : "%u \xE7\x81\xB5\xE5\x8A\x9B",
                core.reiryoku_cost_int); // 50 灵力
            draw_list.AddText(stat_right, row.y + 28.0f * s, cost_buf, 13.0f * s, palette::kBrightGold, true, UiTextAlign::Right, 0.0f, true, /*serif=*/true);

            // Equipped / Refined / Owned Status Badge
            const UiRect badge{row.Right() - 102.0f * s, row.CenterY() - 13.0f * s, 94.0f * s, 26.0f * s};
            if (eq_slot >= 0) {
                char eq_lbl[48];
                std::snprintf(
                    eq_lbl,
                    sizeof(eq_lbl),
                    "%s(%s) \xC2\xB7 %s", // X(中) · Q  or  X(Mid) · Q
                    SlotGamepadKeyLabel(static_cast<uint8_t>(eq_slot)),
                    SlotPositionLabel(static_cast<uint8_t>(eq_slot), is_en),
                    SlotKbmKeyLabel(static_cast<uint8_t>(eq_slot)));
                draw_list.AddRectFilled(badge, palette::kVermilion.WithAlpha(185u));
                draw_list.AddRectOutline(badge, 1.0f * s, palette::kBrightGold);
                draw_list.AddText(badge.CenterX(), badge.y + 5.0f * s, eq_lbl, 11.5f * s, palette::kWarmIvory, true, UiTextAlign::Center);
            } else {
                const char* tag_txt = nullptr;
                if (is_en) {
                    tag_txt = core.is_refined ? "Refined" : (core.is_in_onmyobox ? "Onmyo Box" : "Owned");
                } else {
                    tag_txt = core.is_refined
                                  ? "\xE7\xB2\xBE\xE4\xBF\xAE \xC2\xB7 \xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89" // 精修 · 已持有
                                  : (core.is_in_onmyobox ? "\xE9\x98\xB4\xE9\x98\xB3\xE7\xAE\xB1" : "\xE5\xB7\xB2\xE6\x8C\x81\xE6\x9C\x89");
                }
                draw_list.AddRectFilled(badge, palette::kDarkLacquer.WithAlpha(200u));
                draw_list.AddRectOutline(badge, 1.0f * s, core.is_refined ? palette::kAntiqueGold.WithAlpha(175u) : palette::kDimGold.WithAlpha(130u));
                draw_list.AddText(
                    badge.CenterX(),
                    badge.y + 5.0f * s,
                    tag_txt,
                    11.5f * s,
                    core.is_refined ? palette::kBrightGold : palette::kMutedParchment,
                    false,
                    UiTextAlign::Center);
            }
        }
        draw_list.PopClipRect();

        // Scrollbar when list exceeds visible rows
        if (displayed_owned_cores_.size() > kVisibleCoreRows) {
            const UiRect track{list_box.Right() - pad - scrollbar_w, list_box.y + pad, scrollbar_w, list_box.h - pad * 2.0f};
            draw_list.AddRectFilled(track, palette::kDarkLacquer.WithAlpha(190u));
            const float ratio = static_cast<float>(kVisibleCoreRows) / static_cast<float>(displayed_owned_cores_.size());
            const float thumb_h = std::max(28.0f * s, track.h * ratio);
            const float max_scroll = static_cast<float>(displayed_owned_cores_.size() - kVisibleCoreRows);
            const float t = (max_scroll > 0.0f) ? (static_cast<float>(core_scroll_) / max_scroll) : 0.0f;
            const UiRect sthumb{track.x + 1.0f * s, track.y + t * (track.h - thumb_h), track.w - 2.0f * s, thumb_h};
            draw_list.AddRectFilled(sthumb, palette::kAntiqueGold);
        }
    }

    // ---- Right Detail Card (NO Rank 0/5! Fixed integer cost + Real Perks + Weapon Scaling Tier!) ----
    draw_list.AddRectGradientV(
        detail_box,
        UiColor::FromRgba(0x1E, 0x19, 0x15, 0xEC),
        UiColor::FromRgba(0x13, 0x10, 0x0E, 0xF2));
    draw_list.AddRectOutline(detail_box, 1.0f * s, palette::kAntiqueGold.WithAlpha(190u));

    if (!displayed_owned_cores_.empty() && core_cursor_ < displayed_owned_cores_.size()) {
        const OwnedCoreView& c = displayed_owned_cores_[core_cursor_];
        const float px = detail_box.x + 20.0f * s;
        const float pw = detail_box.w - 40.0f * s;

        // Large 4K Portrait rendered UNDER fixed 100%-transparent ui/hud_slot_frame.png!
        const float big_sz = 108.0f * s;
        const UiRect big_frame = CenteredRect(detail_box.CenterX(), detail_box.y + 68.0f * s, big_sz, big_sz);
        draw_list.AddImage(
            ui_assets::kHudSlotGlow,
            CenteredRect(big_frame.CenterX(), big_frame.CenterY(), big_sz * 1.18f, big_sz * 1.18f),
            palette::RarityColor(c.rarity).WithAlpha(115u),
            UiBlendMode::Additive);
        draw_list.AddImage(
            ui_assets::ResolveSoulCoreIconRelPath(c.soul_core_id),
            CenteredRect(big_frame.CenterX(), big_frame.CenterY(), big_sz * 0.74f, big_sz * 0.74f));
        draw_list.AddImage(ui_assets::kHudSlotFrame, big_frame);

        // Name (EN primary in EN mode, ZH primary + EN subtitle in ZH mode)
        const std::string& primary_name = is_en
                                              ? (c.name_en.empty() ? c.name_zh : c.name_en)
                                              : (c.name_zh.empty() ? c.name_en : c.name_zh);
        draw_list.AddText(
            detail_box.CenterX(),
            detail_box.y + 126.0f * s,
            primary_name,
            20.5f * s,
            palette::RarityColor(c.rarity),
            true,
            UiTextAlign::Center,
            pw);
        if (!is_en && !c.name_en.empty()) {
            draw_list.AddText(
                detail_box.CenterX(),
                detail_box.y + 152.0f * s,
                c.name_en,
                13.0f * s,
                palette::kMutedParchment,
                false,
                UiTextAlign::Center,
                pw);
        } else if (is_en) {
            char sub_id_buf[48];
            std::snprintf(sub_id_buf, sizeof(sub_id_buf), "Soul Core #%u", c.soul_core_id);
            draw_list.AddText(
                detail_box.CenterX(),
                detail_box.y + 152.0f * s,
                sub_id_buf,
                13.0f * s,
                palette::kMutedParchment,
                false,
                UiTextAlign::Center,
                pw);
        }

        // Divider
        const float div_y = detail_box.y + 174.0f * s;
        draw_list.AddRectFilled(UiRect{px, div_y, pw, 1.0f * s}, palette::kDimGold.WithAlpha(180u));

        auto draw_kv = [&](float ry, const char* label, const std::string& val, UiColor val_col) {
            draw_list.AddText(px, ry, label, 13.5f * s, palette::kMutedParchment);
            draw_list.AddText(detail_box.Right() - 20.0f * s, ry, val, 14.0f * s, val_col, true, UiTextAlign::Right);
        };

        float ry = div_y + 10.0f * s;
        const float step = 25.0f * s;
        char buf[64];

        std::snprintf(buf, sizeof(buf), "Lv.%u (+%u)  [%s]", c.level, c.plus_value, palette::RarityName(c.rarity, is_en));
        draw_kv(
            ry,
            is_en ? "Level / Rarity" : "\xE7\xAD\x89\xE7\xBA\xA7 / \xE7\xA8\x80\xE6\x9C\x89\xE5\xBA\xA6",
            buf,
            palette::RarityColor(c.rarity));
        ry += step;

        draw_kv(
            ry,
            is_en ? "Refinement Tier" : "\xE7\xB2\xBE\xE4\xBF\xAE\xE8\xAF\x84\xE7\xBA\xA7", // 精修评级
            c.is_refined
                ? (is_en ? "\xE2\x98\x85 Refined Top-10" : "\xE2\x98\x85 \xE7\xB2\xBE\xE4\xBF\xAE Top-10")
                : (is_en ? "Standard Usable Core" : "\xE5\xB8\xB8\xE8\xA7\x84\xE5\x8F\xAF\xE7\x94\xA8\xE9\xAD\x82\xE6\xA0\xB8"),
            c.is_refined ? palette::kRefinedMint : palette::kMutedParchment);
        ry += step;

        std::snprintf(buf, sizeof(buf), "ATK +%u  /  DEF +%u", c.attack, c.defense);
        draw_kv(ry, is_en ? "ATK / DEF Bonus" : "\xE6\x94\xBB\xE9\x98\xB2\xE5\x8A\xA0\xE6\x88\x90", buf, palette::kWarmIvory); // 攻防加成
        ry += step;

        std::snprintf(buf, sizeof(buf), is_en ? "%u Spirit" : "%u \xE7\x81\xB5\xE5\x8A\x9B", c.reiryoku_cost_int); // 50 灵力 (fixed int, NO %)
        draw_kv(ry, is_en ? "Spirit Cost" : "\xE7\x81\xB5\xE5\x8A\x9B\xE6\xB6\x88\xE8\x80\x97", buf, palette::kSpiritCyan); // 灵力消耗
        ry += step;

        draw_kv(
            ry,
            is_en ? "Weapon Scaling" : "\xE6\xAD\xA6\xE5\x99\xA8\xE6\x94\xBB\xE5\x87\xBB\xE8\x81\x94\xE5\x8A\xA8",
            DeriveScalingTierLabel(c, is_en),
            palette::kBrightGold); // 武器攻击联动
        ry += step;

        std::string mode_str;
        if (is_en) {
            mode_str = c.is_morph
                           ? (c.is_steerable ? "Yokai Morph (Steerable)" : "Yokai Morph")
                           : "Yokai Summon";
        } else {
            mode_str = c.is_morph
                           ? (c.is_steerable
                                  ? "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\x98\xE8\xBA\xAB (\xE5\x8F\xAF\xE8\xBD\xAC\xE5\x90\x91)"
                                  : "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\x98\xE8\xBA\xAB")
                           : "\xE5\xA6\x96\xE6\x80\xAA\xE5\x8F\xAC\xE5\x94\xA4";
        }
        draw_kv(ry, is_en ? "Cast Form" : "\xE6\x96\xBD\xE6\x94\xBE\xE5\xBD\xA2\xE6\x80\x81", mode_str, palette::kAntiqueGold); // 施放形态
        ry += step + 6.0f * s;

        // Real Soul Core Perks / Affixes Block (replaces broken Rank 0/5!)
        draw_list.AddRectFilled(UiRect{px, ry, pw, 1.0f * s}, palette::kDimGold.WithAlpha(155u));
        ry += 8.0f * s;

        draw_list.AddText(
            px,
            ry,
            is_en ? "Soul Core Perks / Special Effects"
                  : "\xE9\xAD\x82\xE6\xA0\xB8\xE8\xAF\x8D\xE6\x9D\xA1 / \xE7\x89\xB9\xE6\xAE\x8A\xE6\x95\x88\xE6\x9E\x9C", // 魂核词条 / 特殊效果
            13.0f * s,
            palette::kBrightGold,
            true);
        ry += 21.0f * s;

        uint8_t emitted_perks = 0u;
        const uint8_t max_p = std::min<uint8_t>(c.perk_count, 3u);
        for (uint8_t p = 0u; p < max_p; ++p) {
            if (c.perk_lines[p].empty()) continue;
            const std::string line = std::string("\xE2\x97\x86 ") + c.perk_lines[p]; // ◆ ...
            draw_list.AddText(px, ry, line, 13.0f * s, palette::kWarmIvory, false, UiTextAlign::Left, pw);
            ry += 20.0f * s;
            ++emitted_perks;
        }
        if (c.has_life_drain && emitted_perks < 3u) {
            draw_list.AddText(
                px,
                ry,
                is_en ? "\xE2\x99\xA5 Life Drain (Yokai Ability Hit) AA"
                      : "\xE2\x99\xA5 \xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE5\x91\xBD\xE4\xB8\xAD\xE5\x90\xB8\xE8\xA1\x80 AA", // ♥ 妖怪技命中吸血 AA
                13.0f * s,
                palette::kRefinedMint,
                true,
                UiTextAlign::Left,
                pw);
            ry += 20.0f * s;
            ++emitted_perks;
        }
        const std::string& detail_summary = is_en
                                                ? (!c.summary_en.empty() ? c.summary_en : c.summary_zh)
                                                : (!c.summary_zh.empty() ? c.summary_zh : c.summary_en);
        if (emitted_perks == 0u) {
            const std::string desc = detail_summary.empty()
                                         ? (is_en ? "Click or press [A]/[Enter] to attune to the selected slot."
                                                  : "\xE7\x82\xB9\xE5\x87\xBB\xE6\x88\x96\xE6\x8C\x89 [A]/[Enter] \xE5\x87\xAD\xE4\xBE\x9D\xE8\x87\xB3\xE5\xBD\x93\xE5\x89\x8D\xE6\xA7\xBD\xE4\xBD\x8D\xE3\x80\x82")
                                         : detail_summary;
            DrawWrappedText(draw_list, px, ry, pw, 19.5f * s, desc, 13.0f * s, palette::kWarmIvory.WithAlpha(230u), 4u);
        } else if (!detail_summary.empty() && ry + 20.0f * s < detail_box.Bottom() - 8.0f * s) {
            ry += 4.0f * s;
            DrawWrappedText(draw_list, px, ry, pw, 18.5f * s, detail_summary, 12.5f * s, palette::kMutedParchment, 2u);
        }
    } else {
        draw_list.AddText(
            detail_box.CenterX(),
            detail_box.CenterY() - 10.0f * s,
            is_en ? "Select an owned Soul Core"
                  : "\xE8\xAF\xB7\xE9\x80\x89\xE6\x8B\xA9\xE5\xB7\xB2\xE6\x8B\xA5\xE6\x9C\x89\xE7\x9A\x84\xE9\xAD\x82\xE6\xA0\xB8",
            15.0f * s,
            palette::kMutedParchment,
            false,
            UiTextAlign::Center);
    }
}

void ShrineAttunementMenu::RenderTabBurstForm(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const bool is_en  = snap.ui_is_english;
    const float pulse = 0.5f + 0.5f * std::sin(anim_time_sec_ * 3.5f);

    struct BurstCardSpec {
        BurstForm   form;
        const char* title_zh;
        const char* title_en;
        const char* subtitle_zh;
        const char* subtitle_en;
        const char* mech_line1_zh;
        const char* mech_line1_en;
        const char* mech_line2_zh;
        const char* mech_line2_en;
        const char* desc_zh;
        const char* desc_en;
    };

    static constexpr BurstCardSpec kSpecs[3] = {
        {
            BurstForm::Brute,
            "\xE7\x8C\x9B  \xC2\xB7  BRUTE", // 猛 · BRUTE
            "BRUTE",
            "\xE4\xB8\xBB\xE5\x8A\xA8\xE6\x89\x93\xE6\x96\xAD \xC2\xB7 \xE9\x9C\xB8\xE4\xBD\x93\xE8\xBF\x8E\xE5\x87\xBB", // 主动打断 · 霸体迎击
            "Proactive Interrupt \xC2\xB7 Hyper Armor",
            "\xE5\x8F\x91\xE7\x94\x9F: 18F  |  \xE6\x94\xBB\xE5\x87\xBB\xE5\x88\xA4\xE5\xAE\x9A: \xE5\x89\x8D\xE6\x96\xB9\xE7\x9C\x9F\xE5\xAE\x9E Hitbox",
            "Startup: 18F  |  Active Forward Hitbox",
            "\xE9\x9C\xB8\xE4\xBD\x93 50% \xE5\x87\x8F\xE4\xBC\xA4  |  \xE5\x8F\x96\xE6\xB6\x88\xE5\xB8\xA7: 32F",
            "50% Hyper Armor DR  |  Cancel: 32F",
            "\xE4\xBB\xA5\xE9\x9C\xB8\xE4\xBD\x93\xE4\xB8\xBB\xE5\x8A\xA8\xE6\x8C\xA5\xE5\x87\xBB\xE5\xB9\xB6\xE9\x87\x8A\xE6\x94\xBE\xE5\x89\x8D\xE6\x96\xB9\xE7\xA0\xB4\xE6\x8B\x9B\xE5\x88\xA4\xE5\xAE\x9A\xEF\xBC\x8C\xE6\x97\xA0\xE9\x9C\x80\xE7\xAD\x89\xE5\xBE\x85\xE6\x95\x8C\xE6\x8B\x9B\xE8\x90\xBD\xE5\x9C\xB0\xE5\x8D\xB3\xE5\x8F\xAF\xE7\x9B\xB4\xE6\x8E\xA5\xE6\x89\x93\xE6\x96\xAD\xE7\xBA\xA2\xE5\x85\x89\xE5\xA4\xA7\xE6\x8B\x9B\xE3\x80\x82",
            "Swing forward with hyper armor and an active hitbox to interrupt red Burst Attacks before they land."
        },
        {
            BurstForm::Feral,
            "\xE8\xBF\x85  \xC2\xB7  FERAL", // 迅 · FERAL
            "FERAL",
            "\xE7\x9E\xAC\xE6\xAD\xA5\xE6\xAE\x8B\xE5\xBD\xB1 \xC2\xB7 \xE9\xAB\x98\xE9\x80\x9F\xE7\xAA\x81\xE8\xBF\x9B", // 瞬步残影 · 高速突进
            "Instant Dash \xC2\xB7 Afterimage Counter",
            "\xE5\x8F\x91\xE7\x94\x9F: 0F  |  \xE6\x97\xA0\xE6\x95\x8C\xE7\xAA\x97\xE5\x8F\xA3: 0~18F",
            "Startup: 0F  |  I-Frames: 0~18F",
            "\xE7\x9C\x9F\xE5\xAE\x9E\xE5\x86\xB2\xE5\x88\xBA\xE4\xBD\x8D\xE7\xA7\xBB + \xE6\xAE\x8B\xE5\xBD\xB1\xE5\x8F\x8D\xE5\x87\xBB  |  \xE5\x8F\xAF\xE5\x8F\x96\xE6\xB6\x88\xE5\x90\x8E\xE6\x91\x87",
            "Real Dash + Afterimage  |  Recovery Cancel",
            "\xE9\x9B\xB6\xE5\xB8\xA7\xE6\xB2\xBF\xE6\x91\x87\xE6\x9D\x86/\xE6\x96\xB9\xE5\x90\x91\xE9\x94\xAE\xE9\xAB\x98\xE9\x80\x9F\xE5\x86\xB2\xE5\x88\xBA\xE5\xB9\xB6\xE7\x95\x99\xE4\xB8\x8B\xE6\xAE\x8B\xE5\xBD\xB1\xEF\xBC\x8C\xE8\xBF\x8E\xE9\x9D\xA2\xE7\xA9\xBF\xE8\xBF\x87\xE7\xBA\xA2\xE5\x85\x89\xE5\xA4\xA7\xE6\x8B\x9B\xE7\xAB\x8B\xE5\x8D\xB3\xE7\xA0\xB4\xE6\x8B\x9B\xEF\xBC\x8C\xE4\xBA\xA6\xE5\x8F\xAF\xE9\xAB\x98\xE9\x80\x9F\xE5\x8F\x96\xE6\xB6\x88\xE5\xA6\x96\xE6\x8A\x80\xE5\x90\x8E\xE6\x91\x87\xE3\x80\x82",
            "Dash instantly along movement input leaving an afterimage; collide with red Burst Attacks or cancel recovery."
        },
        {
            BurstForm::Phantom,
            "\xE5\xB9\xBB  \xC2\xB7  PHANTOM", // 幻 · PHANTOM
            "PHANTOM",
            "\xE5\x8E\x9F\xE5\x9C\xB0\xE5\xA6\x96\xE7\x9B\xBE \xC2\xB7 \xE7\xB2\xBE\xE5\x87\x86\xE5\xBC\xB9\xE5\x8F\x8D", // 原地妖盾 · 精准弹反
            "Yokai Ward \xC2\xB7 Timed Parry",
            "\xE5\x8F\x91\xE7\x94\x9F: 0F  |  \xE7\xB2\xBE\xE5\x87\x86\xE5\xBC\xB9\xE5\x8F\x8D: 0~14F",
            "Startup: 0F  |  Parry Window: 0~14F",
            "\xE5\x85\xA8\xE6\x96\xB9\xE4\xBD\x8D\xE5\xA6\x96\xE7\x9B\xBE\xE6\xA0\xBC\xE6\x8C\xA1: 14~30F  |  \xE6\x9E\x81\xE9\x80\x9F\xE6\x81\xA2\xE5\xA4\x8D",
            "360\xC2\xB0 Guard: 14~30F  |  Fast Recovery",
            "\xE9\x9B\xB6\xE5\xB8\xA7\xE5\xB1\x95\xE5\xBC\x80\xE5\x85\xA8\xE6\x96\xB9\xE4\xBD\x8D\xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\xA4\xE7\x9B\xBE\xEF\xBC\x8C\xE7\xB2\xBE\xE5\x87\x86\xE6\x8E\xA5\xE4\xB8\x8B\xE7\xBA\xA2\xE5\x85\x89\xE5\xA4\xA7\xE6\x8B\x9B\xE7\xAB\x8B\xE5\x8D\xB3\xE8\xA7\xA6\xE5\x8F\x91\xE7\xA0\xB4\xE5\xA4\xA7\xE6\x8B\x9B\xE4\xB8\x8E\xE5\xA4\xA7\xE9\xA2\x9D\xE5\x89\x8A\xE7\xB2\xBE\xE3\x80\x82",
            "Deploy a 360-degree yokai ward on frame 0; parry red Burst Attacks on contact for massive Ki damage."
        },
    };

    const auto style_snap = ActiveStyleSnap(snap);
    const uint32_t burst_cost = (snap.burst_cost_int > 0u) ? snap.burst_cost_int : kBurstCounterReiryokuCostInt;

    for (std::size_t i = 0u; i < 3u; ++i) {
        const auto& sp = kSpecs[i];
        const UiRect& card = layout.burst_card_rects[i];
        const bool selected = (burst_cursor_ == i);
        const bool equipped = (style_snap.burst_form == sp.form);
        const UiColor accent = BurstCardAccent(sp.form);

        draw_list.AddRectGradientV(
            card,
            selected ? UiColor::FromRgba(0x2B, 0x1E, 0x17, 0xF2) : palette::kLacquerCard,
            palette::kDarkLacquer.WithAlpha(242u));
        draw_list.AddRectOutline(
            card,
            selected ? (2.2f * s) : (1.2f * s),
            selected ? palette::kBrightGold : (equipped ? accent : palette::kDimGold.WithAlpha(165u)));

        // Top accent strip
        draw_list.AddRectFilled(UiRect{card.x + 2.0f * s, card.y + 2.0f * s, card.w - 4.0f * s, 4.0f * s}, accent);

        // Equipped ribbon
        if (equipped) {
            const UiRect rib{card.CenterX() - 92.0f * s, card.y + 16.0f * s, 184.0f * s, 26.0f * s};
            draw_list.AddRectFilled(rib, accent.WithAlpha(190u));
            draw_list.AddRectOutline(rib, 1.0f * s, palette::kBrightGold);
            draw_list.AddText(
                rib.CenterX(),
                rib.y + 5.0f * s,
                is_en ? "EQUIPPED" : "\xE5\xBD\x93\xE5\x89\x8D\xE8\xA3\x85\xE5\xA4\x87 \xC2\xB7 EQUIPPED",
                12.5f * s,
                palette::kWarmIvory,
                true,
                UiTextAlign::Center);
        }

        // v4.1 Burst-Form Color-Coded Orb 4 Live Preview (shows exact Crimson/Cyan/Amethyst HUD aura!) + Burst Crest
        const float orb_sz = 148.0f * s;
        const UiRect orb = CenteredRect(card.CenterX(), card.y + 134.0f * s, orb_sz, orb_sz);
        draw_list.AddImage(ui_assets::ResolveOrbUltBgRelPath(sp.form), orb);
        draw_list.AddImage(
            ui_assets::ResolveOrbUltGlowRelPath(sp.form),
            CenteredRect(orb.CenterX(), orb.CenterY(), orb_sz * (selected || equipped ? 1.12f : 1.04f), orb_sz * (selected || equipped ? 1.12f : 1.04f)),
            palette::kPureWhite.WithAlphaF(selected || equipped ? (0.78f + 0.20f * pulse) : 0.62f));
        draw_list.AddImage(ui_assets::ResolveOrbGsIconRelPath(style_snap.active_gs_id, ""), orb);
        const float crest_sz = 46.0f * s;
        draw_list.AddImage(
            ui_assets::ResolveBurstEmblemRelPath(sp.form),
            CenteredRect(orb.Right() - 12.0f * s, orb.Bottom() - 14.0f * s, crest_sz, crest_sz));

        // Title & Subtitle
        draw_list.AddText(card.CenterX(), card.y + 220.0f * s, is_en ? sp.title_en : sp.title_zh, 22.0f * s, accent, true, UiTextAlign::Center);
        draw_list.AddText(card.CenterX(), card.y + 250.0f * s, is_en ? sp.subtitle_en : sp.subtitle_zh, 14.5f * s, palette::kBrightGold, false, UiTextAlign::Center);

        // Fixed integer 15 Reiryoku cost & mechanics box (NO '%'!)
        const UiRect cost_box{card.x + 20.0f * s, card.y + 282.0f * s, card.w - 40.0f * s, 74.0f * s};
        draw_list.AddRectFilled(cost_box, palette::kDarkLacquer.WithAlpha(210u));
        draw_list.AddRectOutline(cost_box, 1.0f * s, palette::kDimGold.WithAlpha(140u));

        char cost_hdr[96];
        std::snprintf(
            cost_hdr,
            sizeof(cost_hdr),
            is_en ? "%s  \xC2\xB7  Fixed Cost %u Spirit"
                  : "%s  \xC2\xB7  \xE5\x9B\xBA\xE5\xAE\x9A\xE6\xB6\x88\xE8\x80\x97 %u \xE7\x81\xB5\xE5\x8A\x9B", // LT+B / Alt+F · 固定消耗 15 灵力
            is_kbm ? "Alt + F" : "LT + B",
            burst_cost);
        draw_list.AddText(cost_box.CenterX(), cost_box.y + 8.0f * s, cost_hdr, 13.5f * s, palette::kBrightGold, true, UiTextAlign::Center);
        draw_list.AddText(cost_box.CenterX(), cost_box.y + 30.0f * s, is_en ? sp.mech_line1_en : sp.mech_line1_zh, 12.5f * s, palette::kWarmIvory, false, UiTextAlign::Center);
        draw_list.AddText(cost_box.CenterX(), cost_box.y + 50.0f * s, is_en ? sp.mech_line2_en : sp.mech_line2_zh, 12.5f * s, palette::kMutedParchment, false, UiTextAlign::Center);

        // Mechanic description
        DrawWrappedText(
            draw_list,
            card.x + 22.0f * s,
            card.y + 372.0f * s,
            card.w - 44.0f * s,
            21.0f * s,
            is_en ? sp.desc_en : sp.desc_zh,
            14.0f * s,
            palette::kWarmIvory.WithAlpha(235u),
            6u);
    }
}

void ShrineAttunementMenu::RenderTabClassicGs(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const bool is_en  = snap.ui_is_english;
    const auto style_snap = ActiveStyleSnap(snap);
    const GsTriggerMode eff_mode = gs_mode_override_ ? local_gs_mode_ : snap.gs_trigger_mode;
    const float pulse = 0.5f + 0.5f * std::sin(anim_time_sec_ * 3.5f);

    // ---- Top Trigger Mode Banner ----
    const UiRect& top_bar = layout.gs_top_bar_rect;
    draw_list.AddRectFilled(top_bar, palette::kLacquerCard);
    draw_list.AddRectOutline(top_bar, 1.0f * s, palette::kDimGold.WithAlpha(185u));

    draw_list.AddText(
        top_bar.x + 18.0f * s,
        top_bar.y + 11.0f * s,
        is_en ? "Guardian Spirit Trigger:"
              : "\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE5\xA4\xA7\xE6\x8B\x9B\xE8\xA7\xA6\xE5\x8F\x91:", // 守护灵大招触发:
        15.0f * s,
        palette::kMutedParchment,
        true);

    draw_list.AddText(
        top_bar.x + (is_en ? 208.0f : 148.0f) * s,
        top_bar.y + 10.0f * s,
        GsTriggerModeToLabel(eff_mode, is_en),
        16.0f * s,
        palette::kUltCyanWhite,
        true);

    draw_list.AddText(
        top_bar.x + 18.0f * s,
        top_bar.y + 36.0f * s,
        is_en ? "Nioh 2 Guardian Spirit Talisman + Ki Pulse Cancel \xC2\xB7 Led by Ame-no-Mitori (100 Spirit)"
              : "\xE4\xBB\x81\xE7\x8E\x8B" "2 \xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8B\x9B\xE6\x9D\xA5\xE7\xAC\xA6\xE5\x8A\xA8\xE4\xBD\x9C + \xE6\xAE\x8B\xE5\xBF\x83\xE5\x8F\x96\xE6\xB6\x88\xE9\x87\x8C\xE6\x8A\x80 \xC2\xB7 \xE5\xA4\xA9\xE5\xBE\xA1\xE9\xB8\x9F\xE9\xA2\x86\xE8\xA1\x94 (100 \xE7\x81\xB5\xE5\x8A\x9B)",
        13.0f * s,
        palette::kAntiqueGold);

    // Clickable Trigger Mode Toggle Pill
    const UiRect& mp = layout.gs_mode_pill_rect;
    draw_list.AddRectFilled(mp, gs_mode_hovered_ ? palette::kLacquerRowSel : palette::kDarkLacquer.WithAlpha(220u));
    draw_list.AddRectOutline(mp, gs_mode_hovered_ ? (1.6f * s) : (1.1f * s), gs_mode_hovered_ ? palette::kBrightGold : palette::kAntiqueGold);
    const float bsz = 20.0f * s;
    draw_list.AddImage(
        is_kbm ? ui_assets::kBtnKbmTab : ui_assets::kBtnXboxX,
        UiRect{mp.x + 12.0f * s, mp.CenterY() - bsz * 0.5f, bsz, bsz});
    draw_list.AddText(
        mp.x + 40.0f * s,
        mp.CenterY() - 8.5f * s,
        is_en ? "Switch Trigger Mode"
              : "\xE5\x88\x87\xE6\x8D\xA2\xE8\xA7\xA6\xE5\x8F\x91\xE6\x96\xB9\xE5\xBC\x8F", // 切换触发方式
        14.0f * s,
        palette::kBrightGold,
        true);

    // ---- Main Split: Left Scrollable GS List + Right GS Detail Card ----
    const UiRect& list_box   = layout.gs_list_box;
    const UiRect& detail_box = layout.gs_detail_box;

    draw_list.AddRectFilled(list_box, palette::kLacquerCard.WithAlpha(210u));
    draw_list.AddRectOutline(list_box, 1.0f * s, palette::kDimGold.WithAlpha(180u));

    if (displayed_gs_catalog_.empty()) {
        draw_list.AddText(
            list_box.CenterX(),
            list_box.CenterY() - 10.0f * s,
            is_en ? "No Guardian Spirit skills available"
                  : "\xE6\x9A\x82\xE6\x97\xA0\xE5\x8F\xAF\xE7\x94\xA8\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8A\x80\xE7\x9B\xAE\xE5\xBD\x95",
            18.0f * s,
            palette::kMutedParchment,
            false,
            UiTextAlign::Center);
    } else {
        const float pad = 8.0f * s;
        const float scrollbar_w = 8.0f * s;
        draw_list.PushClipRect(UiRect{list_box.x + 2.0f * s, list_box.y + 2.0f * s, list_box.w - 4.0f * s, list_box.h - 4.0f * s});
        const std::size_t end_idx = std::min(displayed_gs_catalog_.size(), gs_scroll_ + kVisibleGsRows);
        for (std::size_t idx = gs_scroll_; idx < end_idx; ++idx) {
            const ClassicGsView& gs = displayed_gs_catalog_[idx];
            const std::size_t vis_row = idx - gs_scroll_;
            const UiRect& row = layout.gs_row_rects[vis_row];
            const bool selected = (idx == gs_cursor_);
            const bool equipped = (style_snap.active_gs_id != 0u && gs.id == style_snap.active_gs_id);
            const bool is_ult   = IsAmeNoMitoriGs(gs);

            if (selected) {
                draw_list.AddRectGradientH(row, palette::kLacquerRowSel, UiColor::FromRgba(0x1C, 0x16, 0x12, 0xEB));
                draw_list.AddImage(ui_assets::kNativeYashiroCursor, row, palette::kPureWhite.WithAlpha(64u));
                draw_list.AddRectOutline(row, 1.5f * s, is_ult ? palette::kUltCyanWhite : palette::kBrightGold);
                draw_list.AddRectFilled(UiRect{row.x + 2.0f * s, row.y + 4.0f * s, 3.0f * s, row.h - 8.0f * s}, palette::kSpiritCyan);
            } else {
                draw_list.AddRectFilled(row, palette::kLacquerRow);
                draw_list.AddRectOutline(row, 1.0f * s, is_ult ? palette::kSpiritCyan.WithAlpha(120u) : palette::kDimGold.WithAlpha(85u));
            }

            const float thumb_sz = std::min(row.h - 10.0f * s, 46.0f * s);
            const UiRect thumb{row.x + 12.0f * s, row.CenterY() - thumb_sz * 0.5f, thumb_sz, thumb_sz};
            draw_list.AddImage(ui_assets::ResolveOrbUltBgRelPath(style_snap.burst_form), thumb);
            draw_list.AddImage(ui_assets::ResolveOrbGsIconRelPath(gs.id, gs.badge_key), thumb);

            const float tx = thumb.Right() + 12.0f * s;
            std::string title;
            if (is_en) {
                title = !gs.name_en.empty() ? gs.name_en : gs.name_zh;
            } else {
                title = gs.name_zh;
                if (!gs.name_en.empty()) {
                    title += " / ";
                    title += gs.name_en;
                }
            }
            draw_list.AddText(tx, row.y + 6.0f * s, title, 15.5f * s, is_ult ? palette::kUltCyanWhite : palette::kWarmIvory, selected || is_ult, UiTextAlign::Left, row.w - 235.0f * s);

            std::string sub;
            if (is_en) {
                sub = !gs.skill_name_en.empty() ? gs.skill_name_en : gs.skill_name_zh;
                const std::string& elem = !gs.element_en.empty() ? gs.element_en : gs.element_zh;
                if (!elem.empty()) {
                    sub += "  \xC2\xB7  ";
                    sub += elem;
                }
            } else {
                sub = gs.skill_name_zh;
                if (!gs.element_zh.empty()) {
                    sub += "  \xC2\xB7  ";
                    sub += gs.element_zh;
                }
            }
            draw_list.AddText(tx, row.y + 29.0f * s, sub, 12.5f * s, palette::kAntiqueGold, false, UiTextAlign::Left, row.w - 235.0f * s);

            // Origin / Ultimate tag
            const float tag_x = row.Right() - 190.0f * s;
            const UiRect origin_tag{tag_x, row.CenterY() - 12.0f * s, 84.0f * s, 24.0f * s};
            const char* origin_lbl = is_en
                                         ? (is_ult ? "\xE2\x98\x85 Ultimate" : (gs.is_proxy ? "Proxy GS" : "Classic GS"))
                                         : (is_ult ? "\xE2\x98\x85 \xE5\xA4\xA7\xE6\x8B\x9B" // ★ 大招
                                                   : (gs.is_proxy ? "\xE4\xB8\x80\xE6\x9C\x9F\xE4\xBB\xA3\xE7\x90\x86" : "\xE5\x8E\x9F\xE7\x94\x9F\xE5\xA4\x8D\xE5\x88\xBB"));
            draw_list.AddRectFilled(
                origin_tag,
                is_ult ? palette::kSpiritCyan.WithAlpha(78u) : (gs.is_proxy ? palette::kDimGold.WithAlpha(110u) : palette::kSpiritCyan.WithAlpha(48u)));
            draw_list.AddRectOutline(
                origin_tag,
                1.0f * s,
                is_ult ? palette::kUltCyanWhite : (gs.is_proxy ? palette::kAntiqueGold : palette::kSpiritCyan));
            draw_list.AddText(
                origin_tag.CenterX(),
                origin_tag.y + 4.5f * s,
                origin_lbl,
                11.5f * s,
                is_ult ? palette::kUltCyanWhite : (gs.is_proxy ? palette::kBrightGold : palette::kSpiritCyan),
                true,
                UiTextAlign::Center);

            // Equipped / Fixed integer Reiryoku cost badge (NO '%'!)
            const UiRect eq_box{row.Right() - 96.0f * s, row.CenterY() - 13.0f * s, 88.0f * s, 26.0f * s};
            if (equipped) {
                draw_list.AddRectFilled(eq_box, palette::kVermilion.WithAlpha(185u));
                draw_list.AddRectOutline(eq_box, 1.0f * s, palette::kBrightGold);
                draw_list.AddText(eq_box.CenterX(), eq_box.y + 5.0f * s, is_en ? "Equipped" : "\xE5\xB7\xB2\xE8\xA3\x85\xE5\xA4\x87", 12.0f * s, palette::kWarmIvory, true, UiTextAlign::Center);
            } else {
                char cost_lbl[28];
                const uint32_t cost_val = gs.reiryoku_cost_int;
                std::snprintf(cost_lbl, sizeof(cost_lbl), is_en ? "%u Spirit" : "%u \xE7\x81\xB5\xE5\x8A\x9B", cost_val); // 100 灵力
                draw_list.AddRectFilled(eq_box, palette::kDarkLacquer.WithAlpha(195u));
                draw_list.AddRectOutline(eq_box, 1.0f * s, palette::kDimGold.WithAlpha(135u));
                draw_list.AddText(eq_box.CenterX(), eq_box.y + 5.0f * s, cost_lbl, 11.5f * s, palette::kBrightGold, false, UiTextAlign::Center, 0.0f, true, /*serif=*/true);
            }
        }
        draw_list.PopClipRect();

        if (displayed_gs_catalog_.size() > kVisibleGsRows) {
            const UiRect track{list_box.Right() - pad - scrollbar_w, list_box.y + pad, scrollbar_w, list_box.h - pad * 2.0f};
            draw_list.AddRectFilled(track, palette::kDarkLacquer.WithAlpha(190u));
            const float ratio = static_cast<float>(kVisibleGsRows) / static_cast<float>(displayed_gs_catalog_.size());
            const float thumb_h = std::max(28.0f * s, track.h * ratio);
            const float max_scroll = static_cast<float>(displayed_gs_catalog_.size() - kVisibleGsRows);
            const float t = (max_scroll > 0.0f) ? (static_cast<float>(gs_scroll_) / max_scroll) : 0.0f;
            draw_list.AddRectFilled(UiRect{track.x + 1.0f * s, track.y + t * (track.h - thumb_h), track.w - 2.0f * s, thumb_h}, palette::kAntiqueGold);
        }
    }

    // ---- Right Classic / Ultimate GS Detail Card ----
    draw_list.AddRectGradientV(
        detail_box,
        UiColor::FromRgba(0x1E, 0x19, 0x15, 0xEC),
        UiColor::FromRgba(0x13, 0x10, 0x0E, 0xF2));
    draw_list.AddRectOutline(detail_box, 1.0f * s, palette::kAntiqueGold.WithAlpha(190u));

    if (!displayed_gs_catalog_.empty() && gs_cursor_ < displayed_gs_catalog_.size()) {
        const ClassicGsView& gs = displayed_gs_catalog_[gs_cursor_];
        const bool is_ult = IsAmeNoMitoriGs(gs);
        const float px = detail_box.x + 22.0f * s;
        const float pw = detail_box.w - 44.0f * s;

        // Large v4.1 Orb 4 Preview with Active Burst Color & Official Nioh 2 Guardian Spirit Medallion!
        const float badge_sz = 132.0f * s;
        const UiRect b_rect = CenteredRect(detail_box.CenterX(), detail_box.y + 78.0f * s, badge_sz, badge_sz);
        draw_list.AddImage(ui_assets::ResolveOrbUltBgRelPath(style_snap.burst_form), b_rect);
        draw_list.AddImage(
            ui_assets::ResolveOrbUltGlowRelPath(style_snap.burst_form),
            CenteredRect(b_rect.CenterX(), b_rect.CenterY(), badge_sz * 1.14f, badge_sz * 1.14f),
            palette::kPureWhite.WithAlphaF(0.76f + 0.22f * pulse));
        draw_list.AddImage(ui_assets::ResolveOrbGsIconRelPath(gs.id, gs.badge_key), b_rect);

        const std::string& gs_primary = is_en
                                            ? (!gs.name_en.empty() ? gs.name_en : gs.name_zh)
                                            : gs.name_zh;
        const std::string& gs_sub = is_en
                                        ? (!gs.skill_name_en.empty() ? gs.skill_name_en : gs.name_en)
                                        : gs.name_en;
        draw_list.AddText(detail_box.CenterX(), detail_box.y + 148.0f * s, gs_primary, 22.0f * s, is_ult ? palette::kUltCyanWhite : palette::kBrightGold, true, UiTextAlign::Center, pw);
        draw_list.AddText(detail_box.CenterX(), detail_box.y + 176.0f * s, gs_sub, 14.0f * s, palette::kMutedParchment, false, UiTextAlign::Center, pw);

        const float div_y = detail_box.y + 202.0f * s;
        draw_list.AddRectFilled(UiRect{px, div_y, pw, 1.0f * s}, palette::kDimGold.WithAlpha(180u));

        auto draw_kv = [&](float ry, const char* lbl, const std::string& val, UiColor col) {
            draw_list.AddText(px, ry, lbl, 14.0f * s, palette::kMutedParchment);
            draw_list.AddText(detail_box.Right() - 22.0f * s, ry, val, 14.5f * s, col, true, UiTextAlign::Right);
        };

        float ry = div_y + 12.0f * s;
        const float step = 27.0f * s;
        char buf[64];

        const std::string& skill_lbl = is_en
                                           ? (!gs.skill_name_en.empty() ? gs.skill_name_en : gs.skill_name_zh)
                                           : gs.skill_name_zh;
        const std::string& elem_lbl  = is_en
                                           ? (!gs.element_en.empty() ? gs.element_en : gs.element_zh)
                                           : gs.element_zh;
        draw_kv(ry, is_en ? "Guardian Spirit Skill" : "\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8A\x80", skill_lbl, palette::kWarmIvory); // 守护灵技
        ry += step;
        draw_kv(ry, is_en ? "Element" : "\xE5\x85\x83\xE7\xB4\xA0\xE5\xB1\x9E\xE6\x80\xA7", elem_lbl, palette::kSpiritCyan); // 元素属性
        ry += step;
        const uint32_t cost_val = gs.reiryoku_cost_int;
        std::snprintf(buf, sizeof(buf), is_en ? "%u Spirit" : "%u \xE7\x81\xB5\xE5\x8A\x9B", cost_val); // 100 灵力
        draw_kv(ry, is_en ? "Spirit Cost" : "\xE7\x81\xB5\xE5\x8A\x9B\xE6\xB6\x88\xE8\x80\x97", buf, is_ult ? palette::kUltCyanWhite : palette::kBrightGold);
        ry += step;

        // Device-aware trigger combo display (LT+RT / Alt+M5)
        draw_kv(
            ry,
            is_en ? "Trigger Input" : "\xE6\x96\xBD\xE6\x94\xBE\xE6\x8C\x89\xE9\x94\xAE", // 施放按键
            is_kbm
                ? (is_en ? "Alt + M5 (Mouse Side)" : "Alt + M5 (\xE9\xBC\xA0\xE6\xA0\x87\xE4\xBE\xA7\xE9\x94\xAE)")
                : (eff_mode == GsTriggerMode::DedicatedLtRt ? "LT + RT" : "LB + Y"),
            palette::kBrightGold);
        ry += step;

        draw_kv(
            ry,
            is_en ? "Mechanics" : "\xE5\x8A\xA8\xE4\xBD\x9C\xE6\x9C\xBA\xE5\x88\xB6", // 动作机制
            is_en ? "Nioh 2 Talisman + Ki Pulse Cancel"
                  : "\xE4\xBB\x81\xE7\x8E\x8B" "2 \xE6\x8B\x9B\xE6\x9D\xA5\xE7\xAC\xA6 + \xE6\xAE\x8B\xE5\xBF\x83\xE5\x8F\x96\xE6\xB6\x88", // 仁王2 招来符 + 残心取消
            palette::kRefinedMint);
        ry += step + 10.0f * s;

        std::string gs_desc;
        if (is_en) {
            gs_desc = !gs.summary_en.empty()
                          ? gs.summary_en
                          : "Nioh 2 Guardian Spirit Talisman with Ki Pulse cancel. Click or press [A]/[Enter] to equip.";
        } else {
            gs_desc = !gs.summary_zh.empty()
                          ? gs.summary_zh
                          : "\xE4\xBB\x81\xE7\x8E\x8B" "2 \xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8B\x9B\xE6\x9D\xA5\xE7\xAC\xA6\xE5\x8A\xA8\xE4\xBD\x9C + \xE6\xAE\x8B\xE5\xBF\x83\xE5\x8F\x96\xE6\xB6\x88\xE9\x87\x8C\xE6\x8A\x80\xEF\xBC\x8C\xE7\x82\xB9\xE5\x87\xBB\xE6\x88\x96\xE6\x8C\x89 [A]/[Enter] \xE8\xA3\x85\xE5\xA4\x87\xE3\x80\x82";
        }
        DrawWrappedText(draw_list, px, ry, pw, 20.5f * s, gs_desc, 13.5f * s, palette::kWarmIvory.WithAlpha(230u), 4u);
    }
}

void ShrineAttunementMenu::RenderFooterBar(
    UiDrawList&             draw_list,
    const ShrineMenuLayout& layout,
    const UiFrameSnapshot&  snap,
    InputDeviceKind         device) const {
    const float s = layout.scale;
    const bool is_kbm = (device == InputDeviceKind::Kbm);
    const bool is_en  = snap.ui_is_english;
    const UiRect& bar = layout.footer_rect;

    draw_list.AddRectFilled(bar, palette::kDarkLacquer.WithAlpha(225u));
    draw_list.AddRectOutline(bar, 1.0f * s, palette::kDimGold.WithAlpha(160u));

    float cx = bar.x + 14.0f * s;
    const float icon_sz = 20.0f * s;
    const float iy = bar.CenterY() - icon_sz * 0.5f;
    const float ty = bar.CenterY() - 8.0f * s;

    auto add_hint = [&](std::string_view btn_icon, const char* label, float width_hint) {
        draw_list.AddImage(btn_icon, UiRect{cx, iy, icon_sz, icon_sz});
        cx += icon_sz + 6.0f * s;
        draw_list.AddText(cx, ty, label, 13.0f * s, palette::kWarmIvory);
        cx += width_hint * s;
    };

    const char* style_hint_lbl = is_en
        ? (is_kbm ? "[R / 1\xC2\xB7" "2] Samurai/Ninja" : "[LT / RT] Samurai/Ninja")
        : (is_kbm ? "[R / 1\xC2\xB7" "2] \xE5\x88\x87\xE6\x8D\xA2\xE6\xAD\xA6\xE5\xA3\xAB/\xE5\xBF\x8D\xE8\x80\x85"
                  : "[LT / RT] \xE5\x88\x87\xE6\x8D\xA2\xE6\xAD\xA6\xE5\xA3\xAB/\xE5\xBF\x8D\xE8\x80\x85");
    if (active_tab_ == ShrineMenuTab::SoulCoreAttunement) {
        if (is_en) {
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "Attune", 62.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmTab   : ui_assets::kBtnXboxX, "Filter (Refined/All)", 140.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmSpace : ui_assets::kBtnXboxY, "Unequip", 68.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, is_kbm ? "Click / Scroll" : "Up/Dn Core \xC2\xB7 L/R Slot", 148.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E Tab" : "LB/RB Tab", 82.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 168.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "Save & Close", 88.0f);
        } else {
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "\xE5\x87\xAD\xE4\xBE\x9D\xE8\xA3\x85\xE5\xA4\x87", 68.0f);                 // 凭依装备
            add_hint(is_kbm ? ui_assets::kBtnKbmTab   : ui_assets::kBtnXboxX, "\xE5\x88\x87\xE6\x8D\xA2\xE7\xAD\x9B\xE9\x80\x89(\xE7\xB2\xBE\xE4\xBF\xAE/\xE5\x85\xA8\xE9\x83\xA8)", 134.0f); // 切换筛选(精修/全部)
            add_hint(is_kbm ? ui_assets::kBtnKbmSpace : ui_assets::kBtnXboxY, "\xE5\x8D\xB8\xE4\xB8\x8B\xE6\xA7\xBD\xE4\xBD\x8D", 68.0f);                 // 卸下槽位
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, is_kbm ? "\xE5\xB7\xA6\xE9\x94\xAE\xE7\x82\xB9\xE9\x80\x89 / \xE6\xBB\x9A\xE8\xBD\xAE" : "\xE4\xB8\x8A\xE4\xB8\x8B\xE9\x80\x89\xE6\xA0\xB8 / \xE5\xB7\xA6\xE5\x8F\xB3\xE5\x88\x87\xE6\xA7\xBD", 136.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5" : "LB/RB \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5", 96.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 166.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "\xE4\xBF\x9D\xE5\xAD\x98\xE5\x85\xB3\xE9\x97\xAD", 72.0f);                  // 保存关闭
        }
    } else if (active_tab_ == ShrineMenuTab::BurstFormSelect) {
        if (is_en) {
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, "Select Form (Brute/Feral/Phantom)", 236.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "Equip (15 Spirit)", 126.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E Switch Tab" : "LB/RB Switch Tab", 124.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 174.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "Save & Close", 96.0f);
        } else {
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, "\xE9\x80\x89\xE6\x8B\xA9\xE5\xA6\x96\xE5\x8F\x8D\xE5\x9E\x8B (\xE7\x8C\x9B/\xE8\xBF\x85/\xE5\xB9\xBB)", 168.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x88\x87\xE6\x8D\xA2 (15 \xE7\x81\xB5\xE5\x8A\x9B)", 122.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5" : "LB/RB \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5", 112.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 174.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "\xE4\xBF\x9D\xE5\xAD\x98\xE5\x85\xB3\xE9\x97\xAD", 84.0f);
        }
    } else {
        if (is_en) {
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, "Select Guardian Spirit", 152.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "Equip GS Skill", 108.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmTab   : ui_assets::kBtnXboxX, "Switch Trigger", 108.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E Switch Tab" : "LB/RB Switch Tab", 120.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 172.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "Save & Close", 96.0f);
        } else {
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxDpad, "\xE9\x80\x89\xE6\x8B\xA9\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE5\xA4\xA7\xE6\x8B\x9B", 122.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEnter : ui_assets::kBtnXboxA, "\xE8\xA3\x85\xE5\xA4\x87\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8A\x80", 104.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmTab   : ui_assets::kBtnXboxX, "\xE5\x88\x87\xE6\x8D\xA2\xE8\xA7\xA6\xE5\x8F\x91\xE6\xA8\xA1\xE5\xBC\x8F", 104.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmQ     : ui_assets::kBtnXboxLb, is_kbm ? "Q/E \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5" : "LB/RB \xE5\x88\x87\xE6\x8D\xA2\xE5\x88\x86\xE9\xA1\xB5", 108.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmLmb   : ui_assets::kBtnXboxLt, style_hint_lbl, 170.0f);
            add_hint(is_kbm ? ui_assets::kBtnKbmEsc   : ui_assets::kBtnXboxB, "\xE4\xBF\x9D\xE5\xAD\x98\xE5\x85\xB3\xE9\x97\xAD", 84.0f);
        }
    }
}

void ShrineAttunementMenu::RenderSoftwareCursor(UiDrawList& draw_list, float s) const {
    // High-visibility Nioh gold/lacquer diamond pointer rendered on top of Shrine Menu
    // so the player always sees their exact click target even when Nioh 3 hides the OS cursor.
    const float sz = (lmb_down_ ? 14.0f : 17.0f) * s;
    const float cx = cursor_x_;
    const float cy = cursor_y_;

    // Outer shadow halo
    draw_list.AddDiamondFilled(
        CenteredRect(cx + 1.5f * s, cy + 1.5f * s, sz + 5.0f * s, sz + 5.0f * s),
        palette::kShadowBlack);
    // Crisp antique-gold rim
    draw_list.AddDiamondFilled(
        CenteredRect(cx, cy, sz + 3.0f * s, sz + 3.0f * s),
        lmb_down_ ? palette::kVermilion : palette::kBrightGold);
    // Dark lacquer core
    draw_list.AddDiamondFilled(
        CenteredRect(cx, cy, sz * 0.62f, sz * 0.62f),
        palette::kDarkLacquer);
    // Pure white pinpoint center + diagonal tail accent
    draw_list.AddRectFilled(
        CenteredRect(cx, cy, 3.0f * s, 3.0f * s),
        palette::kPureWhite);
    draw_list.AddRectFilled(
        UiRect{cx + 5.0f * s, cy + 5.0f * s, 9.0f * s, 2.2f * s},
        palette::kBrightGold);
    draw_list.AddRectFilled(
        UiRect{cx + 5.0f * s, cy + 5.0f * s, 2.2f * s, 9.0f * s},
        palette::kBrightGold);
}

} // namespace yokai
