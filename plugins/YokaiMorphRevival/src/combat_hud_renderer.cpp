#include "combat_hud_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace yokai {

namespace {

constexpr float kRefHeight = 1080.0f;

[[nodiscard]] UiRect CenteredRect(float cx, float cy, float w, float h) noexcept {
    return UiRect{cx - w * 0.5f, cy - h * 0.5f, w, h};
}

[[nodiscard]] const char* GamepadSlotButtonAsset(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return ui_assets::kBtnXboxX;
        case 1u: return ui_assets::kBtnXboxY;
        case 2u: return ui_assets::kBtnXboxA;
        default: return ui_assets::kBtnXboxX;
    }
}

[[nodiscard]] const char* DefaultKbmSlotButtonAsset(uint8_t slot_idx) noexcept {
    switch (slot_idx) {
        case 0u: return ui_assets::kBtnKbmQ;
        case 1u: return ui_assets::kBtnKbmE;
        case 2u: return ui_assets::kBtnKbmM4;
        default: return ui_assets::kBtnKbmQ;
    }
}

} // namespace

bool CombatHudRenderer::ShouldDisplay(const UiFrameSnapshot& snap) noexcept {
    const bool any_orbs = snap.hud_enabled && (snap.show_yokai_orbs || snap.show_gs_orb);
    return snap.in_gameplay &&
           (any_orbs || snap.style_meter_enabled) &&
           !snap.main_menu_open &&
           !snap.cutscene_or_loading &&
           !snap.shrine_open;
}

bool CombatHudRenderer::IsAffordable(uint32_t current_reiryoku_int, uint32_t cost_int) noexcept {
    return current_reiryoku_int >= cost_int;
}

float CombatHudRenderer::ComputeChargeRatio01(
    float    current_internal,
    uint32_t cost_int,
    bool     match_native) noexcept {
    if (cost_int == 0u) {
        return 1.0f;
    }
    const float req = ReiryokuIntToInternalScaled(cost_int, match_native);
    if (req <= 0.01f) {
        return 1.0f;
    }
    return std::clamp(current_internal / req, 0.0f, 1.0f);
}

CombatHudLayout CombatHudRenderer::ComputeLayout(
    float viewport_w,
    float viewport_h,
    float anchor_x,
    float anchor_y,
    float user_scale,
    float offset_x,
    float offset_y) noexcept {
    CombatHudLayout out{};
    const float safe_w = (viewport_w > 1.0f) ? viewport_w : 1920.0f;
    const float safe_h = (viewport_h > 1.0f) ? viewport_h : 1080.0f;

    const float clamped_ax    = std::clamp(anchor_x, 0.05f, 0.95f);
    const float clamped_ay    = std::clamp(anchor_y, 0.05f, 0.95f);
    const float clamped_scale = std::clamp(user_scale, 0.5f, 2.5f);
    const float s = (safe_h / kRefHeight) * clamped_scale;
    out.scale = s;

    // Anchor (ax, ay) matches Nioh 3 root.rdb LCSK 0x64A933B8 `Null_guardian_spirit_pos`
    // (at 1920x1080: big GS medallion center = (755.5, 967.0), native 60 = (713.0, 906.5),
    // native 40 = (682.0, 966.5)).
    const float ax = safe_w * clamped_ax + offset_x * s;
    const float ay = safe_h * clamped_ay + offset_y * s;

    const float orb_sz     = 68.0f * s; // 68 * (184/256) = 48.9px glass disk == Nioh 3 native 49px orb!
    const float ult_orb_sz = 70.0f * s;

    // Exact v4.1 4-Orb cluster matching user's red circles 1, 2, 3, 4 (ZERO 5th orb!):
    //   Circle 1 (Top, upper-left of native 60):      Slot 1 -> LT + Y / Alt + E  [1080p: (619.5,  859.0)]
    //   Circle 2 (Mid, directly left of native 40):   Slot 0 -> LT + X / Alt + Q  [1080p: (587.5,  943.0)]
    //   Circle 3 (Bot, lower-left below Circle 2):    Slot 2 -> LT + A / Alt + M4 [1080p: (576.5, 1033.0)]
    //   Circle 4 (directly BELOW native 40):          Ult GS -> LT + RT / Alt + M5 [1080p: (678.0, 1038.0)]
    out.slot_orb_rects[1] = CenteredRect(ax - 136.0f * s, ay - 108.0f * s, orb_sz,     orb_sz);
    out.slot_orb_rects[0] = CenteredRect(ax - 168.0f * s, ay -  24.0f * s, orb_sz,     orb_sz);
    out.slot_orb_rects[2] = CenteredRect(ax - 179.0f * s, ay +  66.0f * s, orb_sz,     orb_sz);
    out.ult_gs_orb_rect   = CenteredRect(ax -  77.5f * s, ay +  71.0f * s, ult_orb_sz, ult_orb_sz);

    // Account for left serif cost numerals (~34*s) and perched top combo badges (~4*s above quad)
    const float cost_pad_left = 34.0f * s;
    const float badge_pad_top = 4.0f * s;

    const UiRect all[4] = {
        out.slot_orb_rects[1],
        out.slot_orb_rects[0],
        out.slot_orb_rects[2],
        out.ult_gs_orb_rect,
    };
    float min_x = all[0].x - cost_pad_left;
    float min_y = all[0].y - badge_pad_top;
    float max_x = all[0].Right();
    float max_y = all[0].Bottom();
    for (const auto& r : all) {
        min_x = std::min(min_x, r.x - cost_pad_left);
        min_y = std::min(min_y, r.y - badge_pad_top);
        max_x = std::max(max_x, r.Right());
        max_y = std::max(max_y, r.Bottom());
    }
    out.bounds = UiRect{min_x, min_y, max_x - min_x, max_y - min_y};

    // Gentle viewport safety clamp so extreme aspect ratios or large user_scale never clip off-screen
    // (At default 1080p/1440p/4K scale=1.0, ult_gs_orb_rect.Bottom() = 1073 <= 1076 -> zero shift!)
    const float edge_margin = 4.0f * s;
    float shift_x = 0.0f;
    float shift_y = 0.0f;
    if (out.bounds.x < edge_margin) {
        shift_x = edge_margin - out.bounds.x;
    } else if (out.bounds.Right() > safe_w - edge_margin) {
        shift_x = (safe_w - edge_margin) - out.bounds.Right();
    }
    if (out.bounds.y < edge_margin) {
        shift_y = edge_margin - out.bounds.y;
    } else if (out.bounds.Bottom() > safe_h - edge_margin) {
        shift_y = (safe_h - edge_margin) - out.bounds.Bottom();
    }

    if (std::fabs(shift_x) > 0.01f || std::fabs(shift_y) > 0.01f) {
        for (auto& r : out.slot_orb_rects) {
            r.x += shift_x;
            r.y += shift_y;
        }
        out.ult_gs_orb_rect.x += shift_x;
        out.ult_gs_orb_rect.y += shift_y;
        out.bounds.x          += shift_x;
        out.bounds.y          += shift_y;
    }

    return out;
}

void CombatHudRenderer::Reset() {
    anim_time_sec_ = 0.0f;
    cached_gs_rev_ = 0u;
    cached_gs_catalog_.clear();
}

void CombatHudRenderer::SyncClassicGsCache(const UiSharedBridge& bridge) {
    const uint64_t rev = bridge.ClassicGsRevision();
    if (rev != cached_gs_rev_ || (cached_gs_catalog_.empty() && rev != 0u)) {
        cached_gs_catalog_ = bridge.CopyClassicGsCatalog();
        cached_gs_rev_     = rev;
    }
}

const ClassicGsView* CombatHudRenderer::FindActiveGs(uint32_t active_gs_id) const noexcept {
    if (active_gs_id == 0u) {
        return nullptr;
    }
    for (const auto& gs : cached_gs_catalog_) {
        if (gs.id == active_gs_id) {
            return &gs;
        }
    }
    return nullptr;
}

bool CombatHudRenderer::Render(
    UiDrawList&            draw_list,
    const UiSharedBridge&  bridge,
    const UiFrameSnapshot& snap,
    float                  viewport_w,
    float                  viewport_h,
    float                  dt_sec) {
    if (!ShouldDisplay(snap)) {
#if YMR_STYLE_CAPTURE
        C1StyleHide();
#endif
        return false;
    }

    if (dt_sec > 0.0f && dt_sec < 1.0f) {
        anim_time_sec_ += dt_sec;
        if (anim_time_sec_ > 6283.185f) {
            anim_time_sec_ -= 6283.185f;
        }
    }

    SyncClassicGsCache(bridge);
    const ClassicGsView* active_gs = FindActiveGs(snap.active_gs_id);
    const CombatHudLayout layout = ComputeLayout(
        viewport_w,
        viewport_h,
        snap.hud_orb_anchor_x,
        snap.hud_orb_anchor_y,
        snap.hud_orb_scale,
        snap.hud_offset_x,
        snap.hud_offset_y);
    const float s = layout.scale;
    const float pulse01 = 0.5f + 0.5f * std::sin(anim_time_sec_ * 3.4f);

    const InputDeviceKind device = bridge.ResolveActiveDevice(snap);
    const bool is_kbm = (device == InputDeviceKind::Kbm);

    const uint32_t cur_reiryoku_int = snap.EffectiveCurrentReiryokuInt();
    const float    cur_reiryoku_flt = snap.EffectiveReiryokuCurInternal();

    const std::string kbm_mod = ui_assets::ResolveButtonIconRelPath(snap.kbm_mod_icon, ui_assets::kBtnKbmAlt);

    const bool is_en = snap.ui_is_english;

    // -----------------------------------------------------------------------
    // 1. Orbs 1, 2, 3: 3 Authentic Nioh 2 Soul Core Orbs (Top=Slot1 LT+Y, Mid=Slot0 LT+X, Bot=Slot2 LT+A)
    // -----------------------------------------------------------------------
    if (snap.hud_enabled && snap.show_yokai_orbs) {
        static constexpr std::array<uint8_t, 3> kVisualSlotOrder = {1u, 0u, 2u};
        for (uint8_t slot_idx : kVisualSlotOrder) {
            const HudSlotSnapshot& slot = snap.slots[slot_idx];
            const bool equipped = slot.valid && slot.soul_core_id != 0u;
            const uint32_t cost_int = slot.reiryoku_cost_int;
            // The text stays in Mod units. Match brightness and fill to the actual cast gate.
            const auto price = QuoteYokaiCast(cost_int, snap.yokai_match_native_cost);
            bool affordable = false;
            float charge01 = 0.f;
            if (equipped && price.match_native) {
                affordable = cur_reiryoku_flt >= price.raw;
                charge01 = price.raw == 0.f ? 1.f : std::clamp(cur_reiryoku_flt / price.raw, 0.f, 1.f);
            } else if (equipped) {
                affordable = IsAffordable(cur_reiryoku_int, cost_int);
                charge01 = ComputeChargeRatio01(cur_reiryoku_flt, cost_int);
            }

            const std::string icon_rel = equipped
                                             ? ui_assets::ResolveOrbSoulCoreIconRelPath(slot.soul_core_id)
                                             : std::string{};

            const std::string key_a = is_kbm ? kbm_mod : std::string(ui_assets::kBtnXboxLt);
            const std::string key_b = is_kbm
                                          ? ui_assets::ResolveButtonIconRelPath(
                                                snap.kbm_slot_icons[slot_idx], DefaultKbmSlotButtonAsset(slot_idx))
                                          : std::string(GamepadSlotButtonAsset(slot_idx));

            const std::string_view orb_caption =
                is_en ? (!slot.name_en.empty() ? std::string_view(slot.name_en) : std::string_view(slot.name_zh))
                      : (!slot.name_zh.empty() ? std::string_view(slot.name_zh) : std::string_view(slot.name_en));

            RenderCircularOrb(
                draw_list,
                layout.slot_orb_rects[slot_idx],
                s,
                ui_assets::kOrbBase,
                ui_assets::kOrbGlowYokai,
                icon_rel,
                equipped,
                affordable,
                /*is_ultimate=*/false,
                snap.lt_held,
                cost_int,
                charge01,
                slot.flash_timer,
                pulse01,
                key_a,
                key_b,
                orb_caption,
                snap.hud_show_orb_labels);
        }
    }

    // -----------------------------------------------------------------------
    // 2. Orb 4 (Directly below native 40): Ultimate Guardian Spirit (100)
    //    with active Burst Counter Form encoded directly in its bg & glow color!
    //    (Brute=Crimson Red / Feral=Cyan-Sapphire Blue / Phantom=Amethyst Violet; ZERO 5th orb!)
    // -----------------------------------------------------------------------
    if (snap.hud_enabled && snap.show_gs_orb) {
        const bool gs_equipped = (snap.active_gs_id != 0u);
        // Zero is a valid quote when the guardian cost option is disabled.
        const uint32_t gs_cost = snap.gs_cost_int;
        const auto gs_price = QuoteYokaiCast(gs_cost, snap.yokai_match_native_cost);
        bool gs_affordable = false;
        float gs_charge01 = 0.0f;
        if (gs_equipped && gs_price.match_native) {
            gs_affordable = cur_reiryoku_flt >= gs_price.raw;
            gs_charge01 = gs_price.raw <= 0.01f ? 1.0f : std::clamp(cur_reiryoku_flt / gs_price.raw, 0.0f, 1.0f);
        } else if (gs_equipped) {
            gs_affordable = IsAffordable(cur_reiryoku_int, gs_cost);
            gs_charge01 = ComputeChargeRatio01(cur_reiryoku_flt, gs_cost, false);
        }

        const std::string_view badge_key = (active_gs != nullptr) ? std::string_view(active_gs->badge_key) : std::string_view{};
        const std::string gs_icon = gs_equipped
                                        ? ui_assets::ResolveOrbGsIconRelPath(snap.active_gs_id, badge_key)
                                        : std::string(ui_assets::kOrbIconGsAmeNoMitori);

        std::string key_a;
        std::string key_b;
        if (is_kbm) {
            key_a = kbm_mod;
            key_b = ui_assets::ResolveButtonIconRelPath(snap.kbm_ult_gs_icon, ui_assets::kBtnKbmM5);
        } else if (snap.gs_trigger_mode == GsTriggerMode::ReplaceNativeGs) {
            key_a = ui_assets::kBtnXboxLb;
            key_b = ui_assets::kBtnXboxY;
        } else {
            key_a = ui_assets::kBtnXboxLt;
            key_b = ui_assets::kBtnXboxRt;
        }

        std::string_view gs_label;
        if (is_en) {
            gs_label = (active_gs != nullptr && !active_gs->name_en.empty())
                           ? std::string_view(active_gs->name_en)
                           : std::string_view("Ame-no-Mitori");
        } else {
            gs_label = (active_gs != nullptr && !active_gs->name_zh.empty())
                           ? std::string_view(active_gs->name_zh)
                           : std::string_view("\xE5\xA4\xA9\xE5\xBE\xA1\xE9\xB8\x9F"); // 天御鸟
        }

        // Pulse Orb 4's Burst-colored aura on either Ultimate GS activation OR Burst Counter trigger!
        const float combined_flash = std::max(snap.gs_flash_timer, snap.burst_flash_timer);

        RenderCircularOrb(
            draw_list,
            layout.ult_gs_orb_rect,
            s,
            ui_assets::ResolveOrbUltBgRelPath(snap.burst_form),
            ui_assets::ResolveOrbUltGlowRelPath(snap.burst_form),
            gs_icon,
            gs_equipped,
            gs_affordable,
            /*is_ultimate=*/true,
            snap.lt_held,
            gs_cost,
            gs_charge01,
            combined_flash,
            pulse01,
            key_a,
            key_b,
            gs_label,
            snap.hud_show_orb_labels);
    }

#if YMR_STYLE_CAPTURE
    if (snap.style_meter_enabled) {
        const auto& style = snap.style;
        auto& img = draw_list.style_image;
        if (C1StyleDraw(&img, style.rank, style.bar, &style.fx, viewport_w, viewport_h, dt_sec)) {
            draw_list.AddImage(UiDrawList::kMeter, {img.x, img.y, img.width, img.height});
            // Only a published, effective 99 window can display a timer. Observation emits none.
            if (style.waiver_ms) {
                const auto tenth = style.waiver_ms / 100u;
                const auto time = !tenth ? std::string("<0.1") :
                    std::to_string(tenth/10u)+"."+std::to_string(tenth%10u);
                const float k=img.height/static_cast<float>(img.h);
                const std::string waiver_txt = is_en
                    ? ("Living 99 Free  " + time + "s")
                    : (std::string("\xE4\xB9\x9D\xE5\x8D\x81\xE4\xB9\x9D\xE5\x85\x8D\xE8\x80\x97  ") + time + " \xE7\xA7\x92");
                draw_list.AddText(img.x+img.width*.5f-100.f*k, img.y+img.height-38.f*k,
                    waiver_txt, 16.f*k, UiColor::FromRgba(248,225,160), false, UiTextAlign::Left,200.f*k);
            }
        }
    } else {
        C1StyleHide();
    }
#endif
    return true;
}

void CombatHudRenderer::RenderCircularOrb(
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
    bool             show_label) const {
    // Layer 0: Translucent glass orb base (pearl mist for Soul Cores; vivid Brute/Feral/Phantom glass for Orb 4!)
    const char* eff_base = (base_asset != nullptr) ? base_asset : ui_assets::kOrbBase;
    const UiColor base_tint = equipped
                                  ? ((affordable || is_ultimate) ? palette::kPureWhite : palette::kPureWhite.WithAlpha(220u))
                                  : palette::kPureWhite.WithAlpha(110u);
    draw_list.AddImage(eff_base, orb_rect, base_tint);

    // Layer 1: Luminous radiant aura (full blaze when affordable; soft Burst-colored rim halo on Orb 4 even while charging!)
    if (equipped && glow_asset != nullptr) {
        if (affordable) {
            const float glow_alpha = (modifier_held ? 0.94f : 0.86f) + 0.12f * pulse01;
            const float glow_scale = modifier_held ? 1.07f : 1.03f;
            const UiRect glow_rect = CenteredRect(
                orb_rect.CenterX(),
                orb_rect.CenterY(),
                orb_rect.w * glow_scale,
                orb_rect.h * glow_scale);
            draw_list.AddImage(glow_asset, glow_rect, palette::kPureWhite.WithAlphaF(std::min(1.0f, glow_alpha)));

            if (modifier_held || is_ultimate) {
                const float halo_a = modifier_held ? (0.36f + 0.16f * pulse01) : (0.24f + 0.12f * pulse01);
                draw_list.AddImage(
                    glow_asset,
                    CenteredRect(orb_rect.CenterX(), orb_rect.CenterY(), orb_rect.w * 1.12f, orb_rect.h * 1.12f),
                    palette::kPureWhite.WithAlphaF(halo_a),
                    UiBlendMode::Additive);
            }
        } else if (is_ultimate) {
            // Keep Brute Red / Feral Blue / Phantom Purple aura unmistakable at all times during combat!
            const float idle_halo_a = 0.48f + 0.10f * pulse01;
            draw_list.AddImage(
                glow_asset,
                CenteredRect(orb_rect.CenterX(), orb_rect.CenterY(), orb_rect.w * 1.01f, orb_rect.h * 1.01f),
                palette::kPureWhite.WithAlphaF(idle_halo_a));
        }
    }

    // Layer 2: Circular-masked authentic Nioh 2 icon (Soul Core or Guardian Spirit medallion, pre-framed to 256x256 ORB_R=92!)
    if (equipped && !icon_asset.empty()) {
        const UiColor icon_tint = affordable
                                      ? palette::kPureWhite
                                      : UiColor::FromRgba(0xB8, 0xB2, 0xAC, 0xC8);
        draw_list.AddImage(icon_asset, orb_rect, icon_tint);
    }

    // Layer 3: Smooth circular dim veil when unaffordable / empty (keeps Orb 4 outer Burst bezel unobstructed!)
    if (!equipped || !affordable) {
        const float clamped_charge = std::clamp(charge_ratio01, 0.0f, 1.0f);
        const float dim_alpha = !equipped
                                    ? 0.65f
                                    : (is_ultimate ? (0.48f - 0.16f * clamped_charge) : (0.82f - 0.28f * clamped_charge));
        const UiRect dim_rect = is_ultimate
                                    ? CenteredRect(orb_rect.CenterX(), orb_rect.CenterY(), orb_rect.w * 0.82f, orb_rect.h * 0.82f)
                                    : orb_rect;
        draw_list.AddImage(ui_assets::kOrbDimMask, dim_rect, palette::kPureWhite.WithAlphaF(dim_alpha));
    }

    // Layer 4: Cast / Burst Counter activation flash burst
    if (flash_timer > 0.001f && glow_asset != nullptr) {
        const float f = std::clamp(flash_timer, 0.0f, 1.0f);
        const float expand = 1.0f + (1.0f - f) * 0.44f;
        const UiRect flash_rect = CenteredRect(
            orb_rect.CenterX(),
            orb_rect.CenterY(),
            orb_rect.w * expand,
            orb_rect.h * expand);
        draw_list.AddImage(
            glow_asset,
            flash_rect,
            palette::kPureWhite.WithAlphaF(f * 0.95f),
            UiBlendMode::Additive);
    }

    // Layer 5: Device-aware combo button badges perched cleanly on top glass rim
    const float btn_sz  = 21.0f * scale;
    const float btn_gap = 2.0f * scale;
    const float total_w = btn_sz * 2.0f + btn_gap;
    const float bx      = orb_rect.CenterX() - total_w * 0.5f;
    const float by      = orb_rect.y - 3.0f * scale;
    const UiColor btn_tint = equipped
                                 ? (affordable
                                        ? palette::kPureWhite
                                        : palette::kWarmIvory.WithAlpha(200u))
                                 : palette::kWarmIvory.WithAlpha(115u);
    if (!key_icon_a.empty()) {
        draw_list.AddImage(key_icon_a, UiRect{bx, by, btn_sz, btn_sz}, btn_tint);
    }
    if (!key_icon_b.empty()) {
        draw_list.AddImage(key_icon_b, UiRect{bx + btn_sz + btn_gap, by, btn_sz, btn_sz}, btn_tint);
    }

    // Layer 6: Pure white serif integer Reiryoku cost to the LEFT of the orb (NO '%'!)
    if (equipped && cost_int > 0u) {
        char cost_buf[16];
        std::snprintf(cost_buf, sizeof(cost_buf), "%u", cost_int);
        const UiColor cost_col = !affordable
                                     ? palette::kDimOrbCost
                                     : (is_ultimate ? palette::kUltCyanWhite : palette::kPureWhite);
        draw_list.AddText(
            orb_rect.x + 2.0f * scale,
            orb_rect.CenterY() - 10.0f * scale,
            cost_buf,
            19.0f * scale,
            cost_col,
            /*bold=*/false,
            UiTextAlign::Right,
            /*max_width=*/0.0f,
            /*shadow=*/true,
            /*serif=*/true);
    }

    // Layer 7: Optional floating caption ONLY when explicitly enabled (default false for pure Image-4 minimalism)
    if (show_label && equipped && !optional_label.empty()) {
        draw_list.AddText(
            orb_rect.CenterX(),
            orb_rect.Bottom() + 2.0f * scale,
            optional_label,
            11.0f * scale,
            affordable ? palette::kPearlOrbMist : palette::kMutedParchment.WithAlpha(185u),
            /*bold=*/false,
            UiTextAlign::Center,
            orb_rect.w * 1.45f,
            /*shadow=*/true,
            /*serif=*/false);
    }
}

} // namespace yokai
