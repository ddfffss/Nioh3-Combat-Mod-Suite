#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "combat_hud_renderer.hpp"
#include "dx12_overlay_hook.hpp"
#include "gs_skill_revival.hpp"
#include "shrine_attunement_menu.hpp"
#include "style99/author_canvas.h"
#include "v3_ui_shared_state.hpp"

namespace yokai {

namespace detail_v3_ui_test {

inline bool DrawListContainsImage(const UiDrawList& dl, std::string_view key) {
    for (const auto& cmd : dl.Commands()) {
        if (cmd.texture_key == key) {
            return true;
        }
    }
    return false;
}

inline int FindFirstImageCommandIndex(const UiDrawList& dl, std::string_view key) {
    const auto& cmds = dl.Commands();
    for (std::size_t i = 0u; i < cmds.size(); ++i) {
        if (cmds[i].texture_key == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline int FindLastImageCommandIndex(const UiDrawList& dl, std::string_view key) {
    const auto& cmds = dl.Commands();
    for (std::size_t i = cmds.size(); i > 0u; --i) {
        if (cmds[i - 1u].texture_key == key) {
            return static_cast<int>(i - 1u);
        }
    }
    return -1;
}

inline bool DrawListContainsTextExact(const UiDrawList& dl, std::string_view text) {
    for (const auto& cmd : dl.Commands()) {
        if (cmd.kind == UiDrawCommand::Kind::Text && cmd.text == text) {
            return true;
        }
    }
    return false;
}

inline bool DrawListContainsTextSubstring(const UiDrawList& dl, std::string_view needle) {
    for (const auto& cmd : dl.Commands()) {
        if (cmd.kind == UiDrawCommand::Kind::Text && cmd.text.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

inline bool ContainsUtf8Cjk(std::string_view s) noexcept {
    std::size_t i = 0u;
    const std::size_t n = s.size();
    while (i < n) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        if ((b & 0x80u) == 0u) {
            ++i;
            continue;
        }
        uint32_t cp = 0u;
        std::size_t len = 1u;
        if ((b & 0xE0u) == 0xC0u && i + 1u < n) {
            cp = ((b & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1u]) & 0x3Fu);
            len = 2u;
        } else if ((b & 0xF0u) == 0xE0u && i + 2u < n) {
            cp = ((b & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(s[i + 1u]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 2u]) & 0x3Fu);
            len = 3u;
        } else if ((b & 0xF8u) == 0xF0u && i + 3u < n) {
            cp = ((b & 0x07u) << 18) |
                 ((static_cast<unsigned char>(s[i + 1u]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(s[i + 2u]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(s[i + 3u]) & 0x3Fu);
            len = 4u;
        }
        if ((cp >= 0x3000u && cp <= 0x303Fu) ||
            (cp >= 0x4E00u && cp <= 0x9FFFu) ||
            (cp >= 0xF900u && cp <= 0xFAFFu) ||
            (cp >= 0xFF00u && cp <= 0xFFEFu)) {
            return true;
        }
        i += len;
    }
    return false;
}

inline bool DrawListHasAnyCjk(const UiDrawList& dl, std::string* offending = nullptr) {
    for (const auto& cmd : dl.Commands()) {
        if (cmd.kind == UiDrawCommand::Kind::Text && ContainsUtf8Cjk(cmd.text)) {
            if (offending != nullptr) {
                *offending = cmd.text;
            }
            return true;
        }
    }
    return false;
}

inline bool RectsOverlap(const UiRect& a, const UiRect& b) noexcept {
    return a.x < b.Right() && a.Right() > b.x && a.y < b.Bottom() && a.Bottom() > b.y;
}

inline intptr_t PackClientXY(float x, float y) noexcept {
    const uint16_t ux = static_cast<uint16_t>(static_cast<int16_t>(std::lround(x)));
    const uint16_t uy = static_cast<uint16_t>(static_cast<int16_t>(std::lround(y)));
    return static_cast<intptr_t>((static_cast<uintptr_t>(uy) << 16) | static_cast<uintptr_t>(ux));
}

inline std::vector<ClassicGsView> MakeSample12ClassicGsCatalog() {
    std::vector<ClassicGsView> list;
    list.reserve(12u);

    auto make_gs = [](uint32_t id, uint32_t cid, uint32_t act, bool proxy, bool ult, uint32_t cost_int,
                      const char* badge, const char* zh, const char* en, const char* sk, const char* elem,
                      const char* sum = "") {
        ClassicGsView v{};
        v.id                = id;
        v.chara_id          = cid;
        v.action_code       = act;
        v.is_proxy          = proxy;
        v.is_ultimate       = ult;
        v.reiryoku_cost_int = cost_int;
        v.badge_key         = badge;
        v.name_zh           = zh;
        v.name_en           = en;
        v.skill_name_zh     = sk;
        v.element_zh        = elem;
        v.summary_zh        = sum;
        return v;
    };

    // Intentionally place Ame-no-Mitori later in raw list so we verify Shrine Tab 2 hoists it to index 0!
    list.push_back(make_gs(197u,  0x0EDFE5u, 0x048Bu, false, false, 60u,  "nekomata",      "\xE7\x8C\xAB\xE5\x8F\x88",                 "Nekomata",      "\xE6\x8B\x9B\xE9\x9B\xB7\xE8\x8B\xA6\xE6\x97\xA0", "\xE9\x9B\xB7"));
    list.push_back(make_gs(115u,  0x0CA622u, 0x048Bu, false, false, 60u,  "tengen_kujaku", "\xE5\xA4\xA9\xE7\x9C\xBC\xE5\xAD\x94\xE9\x9B\x80", "Tengen Kujaku", "\xE5\x8F\x98\xE5\xB9\xBB\xE8\xB6\x8A\xE9\xB8\x9F", "\xE5\xA4\x9A\xE5\xB1\x9E\xE6\x80\xA7"));
    list.push_back(make_gs(359u,  0x0DD6B9u, 0x048Bu, false, false, 60u,  "enko",          "\xE7\x84\xB0\xE8\x99\x8E",                 "Enko",          "\xE7\x81\xBC\xE7\x81\xAB\xE8\x99\x8E\xE7\x88\xAA", "\xE7\x81\xAB"));
    list.push_back(make_gs(292u,  0x074C7Fu, 0x048Bu, false, false, 60u,  "shin_roku",     "\xE7\xA5\x9E\xE9\xB9\xBF",                 "Shin-Roku",     "\xE7\xA5\x9E\xE4\xBD\xBF\xE9\xB8\xA3\xE9\x9B\xB7", "\xE9\x9B\xB7"));
    list.push_back(make_gs(273u,  0x03E333u, 0x048Bu, false, false, 60u,  "kurama_tengu",  "\xE9\x9E\x8D\xE9\xA9\xAC\xE5\xA4\xA9\xE7\x8B\x97", "Kurama Tengu",  "\xE9\x9E\x8D\xE9\xA9\xAC\xE4\xB9\x8B\xE5\xB1\xB1\xE9\xA3\x8E", "\xE9\xA3\x8E"));
    list.push_back(make_gs(349u,  0x093BCAu, 0x048Bu, false, false, 60u,  "ho_oh",         "\xE5\x87\xA4\xE5\x87\xB0",                 "Ho-oh",         "\xE9\x9B\xB7\xE5\x85\x89\xE6\xBB\x91\xE7\xBF\x94", "\xE9\x9B\xB7"));
    list.push_back(make_gs(3u,    0x0CA212u, 0x048Bu, false, false, 60u,  "kongojishi",    "\xE9\x87\x91\xE5\x88\x9A\xE7\x8B\xAE\xE5\xAD\x90", "Kongojishi",    "\xE5\xAF\x86\xE6\x9E\x97\xE9\x9B\xBE\xE6\x95\xA3", "\xE7\x81\xAB+\xE9\xA3\x8E"));
    list.push_back(make_gs(1001u, 0x0DD6B9u, 0x048Bu, true,  false, 60u,  "makami",        "\xE7\x9C\x9F\xE7\xA5\x9E",                 "Makami",        "\xE7\x9C\x9F\xE7\xA5\x9E\xE7\x82\x8E\xE8\x88\x9E", "\xE7\x81\xAB"));
    list.push_back(make_gs(
        1002u, 0x093BCAu, 0x048Bu, true, true, 100u,
        "ame_no_mitori", "\xE5\xA4\xA9\xE5\xBE\xA1\xE9\xB8\x9F", "Ame-no-Mitori",
        "\xE8\xBF\x85\xE9\x9B\xB7\xE7\xBF\xBC\xE5\x87\xBB", "\xE9\x9B\xB7",
        "\xE4\xBB\x81\xE7\x8E\x8B" "2 \xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE6\x8B\x9B\xE6\x9D\xA5\xE7\xAC\xA6\xE5\x8A\xA8\xE4\xBD\x9C + \xE6\xAE\x8B\xE5\xBF\x83\xE5\x8F\x96\xE6\xB6\x88\xE9\x87\x8C\xE6\x8A\x80"));
    list.push_back(make_gs(1003u, 0x0BADD7u, 0x048Bu, true,  false, 60u,  "kagewani",      "\xE5\xBD\xB1\xE9\xB3\x84",                 "Kagewani",      "\xE9\xBB\x91\xE6\xB3\xA2\xE5\x99\xAC\xE5\x92\xAC", "\xE6\xB0\xB4"));
    list.push_back(make_gs(1004u, 0x03F452u, 0x048Cu, true,  false, 60u,  "baku",          "\xE6\xA2\xA6\xE8\xB2\x98",                 "Baku",          "\xE5\x99\xA9\xE6\xA2\xA6\xE5\x90\x9E\xE5\x99\xAC", "\xE7\x81\xAB+\xE9\xA3\x8E"));
    list.push_back(make_gs(1005u, 0x074C7Fu, 0x048Bu, true,  false, 60u,  "hakutaku",      "\xE7\x99\xBD\xE6\xB3\xBD",                 "Hakutaku",      "\xE7\x99\xBD\xE6\xB3\xBD\xE9\x9B\xB7\xE8\xAF\xAB", "\xE9\x9B\xB7"));
    return list;
}

// 4 owned cores: 3 Top-10 Refined (Ippon 273, Kasha 589, Gozuki 533) + 1 Unrefined (Red Kappa 118)
inline std::vector<OwnedCoreView> MakeSampleOwnedCoresMixed() {
    std::vector<OwnedCoreView> cores;

    OwnedCoreView c1{};
    c1.instance_uid       = 1001u;
    c1.inv_slot_idx       = 4;
    c1.soul_core_id       = 273u;
    c1.summon_chara_id    = 0x0111u;
    c1.item_id            = 5001u;
    c1.level              = 180u;
    c1.plus_value         = 12u;
    c1.rarity             = 4u; // Divine
    c1.attack             = 64u;
    c1.defense            = 48u;
    c1.reiryoku_cost_int  = 50u;
    c1.dmg_scale_mult     = 1.42f;
    c1.is_morph           = true;
    c1.is_steerable       = false;
    c1.is_refined         = true;
    c1.has_life_drain     = false;
    c1.perk_lines         = {
        "\xE7\x81\xAB\xE7\x84\xB0\xE9\x87\x8D\xE9\x94\xA4\xE5\xBF\x85\xE5\xAE\x9A\xE7\xA1\xAC\xE7\x9B\xB4", // 火焰重锤必定硬直
        "\xE5\xB8\xB8\xE6\x9A\x97\xE5\x86\x85\xE7\x81\xB5\xE5\x8A\x9B\xE5\x9B\x9E\xE5\xA4\x8D +12%",
        ""
    };
    c1.perk_count         = 2u;
    c1.scaling_tier_label = "S \xE6\xAD\xA6\xE5\x99\xA8\xE5\x90\x8C\xE6\xAD\xA5 (x1.42)";
    c1.name_zh            = "\xE7\x8B\xAC\xE8\x84\x9A\xE8\xB8\x8F\xE9\x9E\xB4"; // 独脚踏鞴
    c1.name_en            = "Ippon-Datara";
    c1.summary_zh         = "Track 2A \xE7\x9E\xAC\xE5\x8F\x91\xE5\xA4\xA7\xE9\x94\xA4\xE7\xA0\xB8\xE5\x9C\xB0";
    cores.push_back(c1);

    OwnedCoreView c2{};
    c2.instance_uid       = 1002u;
    c2.inv_slot_idx       = 9;
    c2.soul_core_id       = 589u;
    c2.summon_chara_id    = 0x0222u;
    c2.item_id            = 5002u;
    c2.level              = 190u;
    c2.plus_value         = 15u;
    c2.rarity             = 5u; // Ethereal (highest rarity)
    c2.attack             = 88u;
    c2.defense            = 40u;
    c2.reiryoku_cost_int  = 65u;
    c2.dmg_scale_mult     = 1.65f;
    c2.is_morph           = false;
    c2.is_steerable       = false;
    c2.is_refined         = true;
    c2.has_life_drain     = true;
    c2.perk_lines         = {
        "\xE7\x82\xBD\xE7\x83\x88\xE5\x8F\x8C\xE8\xBD\xAE\xE8\xBF\xBD\xE8\xB8\xAA\xE7\x81\xBC\xE7\x83\xA7", // 炽烈双轮追踪灼烧
        "\xE7\xA7\xBB\xE5\x8A\xA8\xE9\x80\x9F\xE5\xBA\xA6\xE6\x8F\x90\xE5\x8D\x87 (\xE5\x90\xB8\xE6\x94\xB6\xE7\xB2\xBE\xE5\x8D\x8E)",
        ""
    };
    c2.perk_count         = 2u;
    c2.scaling_tier_label = "S+ \xE6\xAD\xA6\xE5\x99\xA8\xE5\x90\x8C\xE6\xAD\xA5 (x1.65)";
    c2.name_zh            = "\xE7\x81\xAB\xE8\xBD\xA6"; // 火车
    c2.name_en            = "Kasha";
    c2.summary_zh         = "\xE7\x81\xAB\xE8\xBD\xAE\xE7\xAA\x81\xE8\xBF\x9B\xE5\x90\xB8\xE8\xA1\x80";
    cores.push_back(c2);

    OwnedCoreView c3{};
    c3.instance_uid       = 1003u;
    c3.inv_slot_idx       = 15;
    c3.soul_core_id       = 533u;
    c3.summon_chara_id    = 0x0333u;
    c3.item_id            = 5003u;
    c3.level              = 175u;
    c3.plus_value         = 10u;
    c3.rarity             = 3u; // Exotic
    c3.attack             = 96u; // Highest attack!
    c3.defense            = 54u;
    c3.reiryoku_cost_int  = 35u; // Lowest cost for sorting test!
    c3.dmg_scale_mult     = 1.50f;
    c3.is_morph           = true;
    c3.is_steerable       = true;
    c3.is_in_onmyobox     = true;
    c3.is_refined         = true;
    c3.has_life_drain     = false;
    c3.perk_lines         = {"\xE4\xBB\x81\xE7\x8E\x8B" "2\xE7\xBA\xA7\xE5\x89\x8A\xE7\xB2\xBE\xE6\xA0\xB8\xE5\xBC\xB9", "", ""};
    c3.perk_count         = 1u;
    c3.name_zh            = "\xE7\x89\x9B\xE5\xA4\xB4\xE9\xAC\xBC"; // 牛头鬼
    c3.name_en            = "Gozuki";
    c3.summary_zh         = "\xE7\x8C\x9B\xE7\x83\x88\xE5\x86\xB2\xE6\x92\x9E\xE5\x89\x8A\xE7\xB2\xBE";
    cores.push_back(c3);

    // Unrefined owned core (filtered out by default Refined Top-10 filter, visible when toggled to All Owned!)
    OwnedCoreView c4{};
    c4.instance_uid       = 1004u;
    c4.inv_slot_idx       = 22;
    c4.soul_core_id       = 118u; // Red Kappa (unrefined)
    c4.summon_chara_id    = 0x0444u;
    c4.item_id            = 5004u;
    c4.level              = 170u;
    c4.plus_value         = 5u;
    c4.rarity             = 4u;
    c4.attack             = 75u;
    c4.defense            = 70u;
    c4.reiryoku_cost_int  = 40u;
    c4.dmg_scale_mult     = 1.25f;
    c4.is_morph           = true;
    c4.is_steerable       = true;
    c4.is_refined         = false;
    c4.name_zh            = "\xE8\xB5\xA4\xE6\xB2\xB3\xE7\xAB\xA5"; // 赤河童
    c4.name_en            = "Red Kappa";
    c4.summary_zh         = "\xE5\xB8\xB8\xE8\xA7\x84\xE5\x8F\xAF\xE7\x94\xA8\xE9\xAD\x82\xE6\xA0\xB8";
    cores.push_back(c4);

    return cores;
}

} // namespace detail_v3_ui_test

inline void RunV3UiUnitTests(int& passed, int& failed) {
#define YMR_UI_EXPECT_TRUE(cond, msg)                                                              \
    do {                                                                                           \
        if (cond) {                                                                                \
            ++passed;                                                                              \
        } else {                                                                                   \
            ++failed;                                                                              \
            std::printf("[V4-UI FAIL] %s:%d: %s (expr: %s)\n", __FILE__, __LINE__, (msg), #cond);  \
        }                                                                                          \
    } while (false)

#define YMR_UI_EXPECT_EQ(a, b, msg)                                                                \
    do {                                                                                           \
        const auto _va = (a);                                                                      \
        const auto _vb = (b);                                                                      \
        if (_va == _vb) {                                                                          \
            ++passed;                                                                              \
        } else {                                                                                   \
            ++failed;                                                                              \
            std::printf("[V4-UI FAIL] %s:%d: %s (got %llu, expected %llu)\n",                      \
                        __FILE__, __LINE__, (msg),                                                 \
                        static_cast<unsigned long long>(_va),                                      \
                        static_cast<unsigned long long>(_vb));                                     \
        }                                                                                          \
    } while (false)

#define YMR_UI_EXPECT_NEAR(a, b, eps, msg)                                                         \
    do {                                                                                           \
        const double _va = static_cast<double>(a);                                                 \
        const double _vb = static_cast<double>(b);                                                 \
        if (std::fabs(_va - _vb) <= static_cast<double>(eps)) {                                    \
            ++passed;                                                                              \
        } else {                                                                                   \
            ++failed;                                                                              \
            std::printf("[V4-UI FAIL] %s:%d: %s (got %.4f, expected %.4f)\n",                      \
                        __FILE__, __LINE__, (msg), _va, _vb);                                      \
        }                                                                                          \
    } while (false)

    std::printf("--- [V4 UI Suite 1] Shared State Contract, Fixed Integer Reiryoku & Thread-Safe Bridge ---\n");
    {
        // Fixed integer scale: 5.0f internal == 1 displayed Reiryoku
        YMR_UI_EXPECT_EQ(ReiryokuInternalToInt(0.0f),   0u,   "0 internal == 0 displayed");
        YMR_UI_EXPECT_EQ(ReiryokuInternalToInt(75.0f),  15u,  "75 internal == 15 displayed (Burst)");
        YMR_UI_EXPECT_EQ(ReiryokuInternalToInt(249.5f), 49u,  "249.5 internal == 49 displayed (not yet 50)");
        YMR_UI_EXPECT_EQ(ReiryokuInternalToInt(250.0f), 50u,  "250 internal == 50 displayed (Ippon)");
        YMR_UI_EXPECT_EQ(ReiryokuInternalToInt(500.0f), 100u, "500 internal == 100 displayed (Ame-no-Mitori)");
        YMR_UI_EXPECT_NEAR(ReiryokuIntToInternal(15u),  75.0f,  0.001f, "15 displayed == 75 internal");
        YMR_UI_EXPECT_NEAR(ReiryokuIntToInternal(100u), 500.0f, 0.001f, "100 displayed == 500 internal");

        // Top-10 locked IDs helper
        for (uint32_t id : kTop10RefinedSoulCoreIds) {
            YMR_UI_EXPECT_TRUE(IsTop10RefinedSoulCoreId(id), "Top-10 ID recognized");
        }
        YMR_UI_EXPECT_TRUE(!IsTop10RefinedSoulCoreId(118u), "Red Kappa 118 is not Top-10 refined");
        YMR_UI_EXPECT_TRUE(!IsTop10RefinedSoulCoreId(312u), "Cut core 312 is not Top-10 refined");

        UiSharedBridge bridge{};
        YMR_UI_EXPECT_TRUE(!bridge.IsShrineMenuVisible(), "menu starts hidden");
        YMR_UI_EXPECT_TRUE(!bridge.IsShrineBannerVisible(), "banner starts hidden");
        YMR_UI_EXPECT_TRUE(bridge.IsOverlayEnabled(), "overlay enabled by default");
        YMR_UI_EXPECT_TRUE(bridge.IsFilterRefinedOnly(), "filter_refined_only defaults true");

        UiFrameSnapshot snap{};
        snap.in_gameplay          = true;
        snap.active_device        = InputDeviceKind::Kbm;
        snap.reiryoku_cur         = 390.0f;
        snap.reiryoku_max         = 500.0f;
        snap.current_reiryoku_int = 78u;
        snap.max_reiryoku_int     = 100u;
        snap.burst_form           = BurstForm::Feral;
        snap.active_gs_id         = kUltimateGsAmeNoMitoriId;
        bridge.PublishFrameSnapshot(snap);

        const UiFrameSnapshot copy = bridge.CopyFrameSnapshot();
        YMR_UI_EXPECT_TRUE(copy.in_gameplay, "snapshot in_gameplay preserved");
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(copy.active_device), static_cast<uint8_t>(InputDeviceKind::Kbm), "active_device Kbm preserved");
        YMR_UI_EXPECT_EQ(copy.EffectiveCurrentReiryokuInt(), 78u, "integer reiryoku 78 preserved");
        YMR_UI_EXPECT_EQ(copy.EffectiveMaxReiryokuInt(), 100u, "integer max reiryoku 100 preserved");
        YMR_UI_EXPECT_TRUE(!copy.hud_show_orb_labels, "hud_show_orb_labels defaults false");

        // Mouse accumulator merges move + click + wheel across messages and clears one-shots on consume
        bridge.UpdateMouseMove(420.0f, 300.0f, 1920.0f, 1080.0f);
        bridge.UpdateMouseButton(true, true, 420.0f, 300.0f, 1920.0f, 1080.0f);
        bridge.AddMouseWheel(-120, 420.0f, 300.0f, 1920.0f, 1080.0f);
        const UiMouseInputState m1 = bridge.ConsumeMouseFrameState();
        YMR_UI_EXPECT_TRUE(m1.moved_this_frame && m1.lmb_clicked && m1.lmb_down && m1.cursor_visible, "Mouse frame accumulated move+click");
        YMR_UI_EXPECT_EQ(m1.wheel_delta, -120, "Mouse wheel accumulated");
        const UiMouseInputState m2 = bridge.ConsumeMouseFrameState();
        YMR_UI_EXPECT_TRUE(!m2.lmb_clicked && !m2.moved_this_frame && m2.wheel_delta == 0 && m2.lmb_down && m2.cursor_visible,
                           "One-shot mouse latches cleared after consume while held state persists");

        // Concurrent pub/sub smoke test
        std::atomic<bool> done{false};
        std::thread producer([&]() {
            for (int i = 0; i < 300; ++i) {
                UiFrameSnapshot s{};
                s.in_gameplay          = true;
                s.current_reiryoku_int = static_cast<uint32_t>(i % 101);
                bridge.PublishFrameSnapshot(s);
                ShrineMenuAction a{};
                a.kind     = ShrineMenuAction::Kind::EquipSlot;
                a.slot_idx = static_cast<uint8_t>(i % 3);
                bridge.PushMenuAction(a);
            }
            done.store(true, std::memory_order_release);
        });
        std::size_t drained = 0u;
        while (!done.load(std::memory_order_acquire)) {
            (void)bridge.CopyFrameSnapshot();
            drained += bridge.DrainMenuActions().size();
        }
        producer.join();
        drained += bridge.DrainMenuActions().size();
        YMR_UI_EXPECT_TRUE(drained > 0u, "Concurrent action pub/sub delivered actions");

        bridge.Reset();
        YMR_UI_EXPECT_TRUE(bridge.IsFilterRefinedOnly(), "Reset restores filter_refined_only == true");
    }

    std::printf("--- [V4.1 UI Suite 2] Exact 4-Orb Combat HUD (Circles 1-4, ZERO 5th Orb, Authentic Nioh 2 Icons, Burst Color Orb 4) ---\n");
    {
        UiFrameSnapshot s{};
        s.in_gameplay         = true;
        s.hud_enabled         = true;
        s.main_menu_open      = false;
        s.cutscene_or_loading = false;
        s.shrine_open         = false;
        YMR_UI_EXPECT_TRUE(CombatHudRenderer::ShouldDisplay(s), "HUD visible in gameplay");
        s.shrine_open = true;
        YMR_UI_EXPECT_TRUE(!CombatHudRenderer::ShouldDisplay(s), "HUD hidden in shrine");
        s.shrine_open = false;
        s.cutscene_or_loading = true;
        YMR_UI_EXPECT_TRUE(!CombatHudRenderer::ShouldDisplay(s), "HUD hidden in cutscene/loading");
        s.cutscene_or_loading = false;

        // Default anchor matches exact Nioh 3 root.rdb LCSK 0x64A933B8 Null_guardian_spirit_pos (0.3935, 0.8954)!
        YMR_UI_EXPECT_NEAR(kDefaultHudOrbAnchorX, 0.3935f, 0.0005f, "Default anchor X matches LCSK 0x64A933B8");
        YMR_UI_EXPECT_NEAR(kDefaultHudOrbAnchorY, 0.8954f, 0.0005f, "Default anchor Y matches LCSK 0x64A933B8");

        // Multi-resolution 1080p / 1440p / 4K layout: strict pairwise non-overlap of ALL 4 orbs
        // AND zero overlap with Nioh 3's native 60 orb (713, 906.5) & native 40 orb (682, 966.5)!
        const float res_list[3][2] = {{1920.0f, 1080.0f}, {2560.0f, 1440.0f}, {3840.0f, 2160.0f}};
        for (const auto& res : res_list) {
            const auto L = CombatHudRenderer::ComputeLayout(res[0], res[1]);
            YMR_UI_EXPECT_TRUE(L.bounds.x >= 0.0f && L.bounds.Right() <= res[0] &&
                               L.bounds.y >= 0.0f && L.bounds.Bottom() <= res[1], "4-orb HUD strictly inside viewport");

            const UiRect orbs[4] = {
                L.slot_orb_rects[1], // Circle 1 (Top: LT+Y / Alt+E)
                L.slot_orb_rects[0], // Circle 2 (Mid: LT+X / Alt+Q)
                L.slot_orb_rects[2], // Circle 3 (Bot: LT+A / Alt+M4)
                L.ult_gs_orb_rect,   // Circle 4 (Bottom-Right: LT+RT / Alt+M5 Ult GS + Burst Color)
            };
            for (int i = 0; i < 4; ++i) {
                for (int j = i + 1; j < 4; ++j) {
                    YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::RectsOverlap(orbs[i], orbs[j]), "No two HUD orbs overlap");
                }
            }
            // Exact vertical ordering: Circle 1 (Slot 1 LT+Y) ABOVE Circle 2 (Slot 0 LT+X) ABOVE Circle 3 (Slot 2 LT+A)!
            YMR_UI_EXPECT_TRUE(L.slot_orb_rects[1].CenterY() < L.slot_orb_rects[0].CenterY(), "Circle 1 (Slot 1 LT+Y) strictly above Circle 2 (Slot 0 LT+X)");
            YMR_UI_EXPECT_TRUE(L.slot_orb_rects[0].CenterY() < L.slot_orb_rects[2].CenterY(), "Circle 2 (Slot 0 LT+X) strictly above Circle 3 (Slot 2 LT+A)");
            // Circle 4 sits to the RIGHT of Circle 3 and directly BELOW native 40 orb!
            YMR_UI_EXPECT_TRUE(L.slot_orb_rects[2].CenterX() < L.ult_gs_orb_rect.CenterX(), "Circle 4 right of Circle 3");

            // Verify zero visual-disk overlap with Nioh 3's native 60 (713, 906.5) & 40 (682, 966.5) orbs (49px glass diameter)
            const float sc = res[1] / 1080.0f;
            const UiRect nat60{713.0f * sc - 25.0f * sc, 906.5f * sc - 25.0f * sc, 50.0f * sc, 50.0f * sc};
            const UiRect nat40{682.0f * sc - 25.0f * sc, 966.5f * sc - 25.0f * sc, 50.0f * sc, 50.0f * sc};
            for (const auto& o : orbs) {
                const UiRect glass{o.CenterX() - 25.0f * sc, o.CenterY() - 25.0f * sc, 50.0f * sc, 50.0f * sc};
                YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::RectsOverlap(glass, nat60), "Our orb glass never overlaps native 60 orb");
                YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::RectsOverlap(glass, nat40), "Our orb glass never overlaps native 40 orb");
            }
        }

        // Scale clamping & anchor parameterization
        const auto l_min = CombatHudRenderer::ComputeLayout(1920.0f, 1080.0f, kDefaultHudOrbAnchorX, kDefaultHudOrbAnchorY, 0.1f);
        const auto l_max = CombatHudRenderer::ComputeLayout(1920.0f, 1080.0f, kDefaultHudOrbAnchorX, kDefaultHudOrbAnchorY, 8.0f);
        YMR_UI_EXPECT_NEAR(l_min.scale, 0.5f, 0.001f, "hud_orb_scale clamped to 0.5 min");
        YMR_UI_EXPECT_NEAR(l_max.scale, 2.5f, 0.001f, "hud_orb_scale clamped to 2.5 max");

        // Live Render: Gamepad Mode (Reiryoku = 55 -> Slot 0 Ippon 50 READY, Slot 1 Kasha 65 DIMMED,
        // Slot 2 unrefined sc=0 40 READY w/ authentic circular Nioh 2 orb icon, Orb 4 Ame-no-Mitori 100 DIMMED in Phantom Purple!)
        UiSharedBridge bridge{};
        bridge.PublishClassicGsCatalog(detail_v3_ui_test::MakeSample12ClassicGsCatalog());

        s.active_device        = InputDeviceKind::Gamepad;
        s.reiryoku_cur         = 275.0f; // 55 displayed
        s.reiryoku_max         = 500.0f;
        s.current_reiryoku_int = 55u;
        s.max_reiryoku_int     = 100u;
        s.lt_held              = false;
        s.slots[0]             = HudSlotSnapshot{true, 273u, 1001u, 50u, true,  0.4f, "\xE7\x8B\xAC\xE8\x84\x9A\xE8\xB8\x8F\xE9\x9E\xB4"};
        s.slots[1]             = HudSlotSnapshot{true, 589u, 1002u, 65u, true,  0.0f, "\xE7\x81\xAB\xE8\xBD\xA6"};
        s.slots[2]             = HudSlotSnapshot{true, 0u,   1004u, 40u, false, 0.0f, "\xE5\xB1\xB1\xE5\xA7\xA5"}; // Non-Top-10 still uses circular orb_icon_sc_0!
        s.slots[2].soul_core_id = 10u; // Non-Top-10 official Soul Core ID 10!
        s.burst_form           = BurstForm::Phantom;
        s.burst_cost_int       = 15u;
        s.active_gs_id         = kUltimateGsAmeNoMitoriId;
        s.gs_trigger_mode      = GsTriggerMode::DedicatedLtRt;
        s.gs_cost_int          = 100u;

        CombatHudRenderer hud{};
        UiDrawList dl_pad{};
        dl_pad.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(hud.Render(dl_pad, bridge, s, 1920.0f, 1080.0f, 0.016f), "Gamepad 4-orb HUD rendered");

        // ZERO dark rectangular boxes, ZERO diamonds, ZERO '%', ZERO 5th Burst orb!
        int untextured_quads = 0;
        int diamonds         = 0;
        for (const auto& cmd : dl_pad.Commands()) {
            if (cmd.kind == UiDrawCommand::Kind::Quad && cmd.texture_key.empty()) ++untextured_quads;
            if (cmd.kind == UiDrawCommand::Kind::Diamond) ++diamonds;
        }
        YMR_UI_EXPECT_EQ(untextured_quads, 0, "Combat HUD emits ZERO dark rectangular backdrops");
        YMR_UI_EXPECT_EQ(diamonds, 0, "Combat HUD emits ZERO legacy v3.0 diamonds");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsTextSubstring(dl_pad, "%"), "Combat HUD contains ZERO '%' strings");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kHudSlotFrame), "Combat HUD does NOT draw legacy diamond frame");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxB), "ZERO 5th Burst orb: Combat HUD does NOT draw LT+B");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsTextExact(dl_pad, "15"), "ZERO 5th Burst orb: Combat HUD does NOT draw 15 cost");

        // Verify authentic Nioh 2 circular-masked orb icons (NO custom monochrome SVG skill_orb_sc_*!)
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbBase), "HUD draws orb_base for Soul Core orbs 1-3");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbGlowYokai), "HUD draws orb_glow_yokai for ready Soul Cores");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbDimMask), "HUD draws orb_dim_mask for unaffordable Kasha 65 & Ult GS 100");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, "ui/orb_icon_sc_273.png"), "HUD draws circular-masked Nioh 2 Ippon icon");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, "ui/orb_icon_sc_589.png"), "HUD draws circular-masked Nioh 2 Kasha icon");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, "ui/orb_icon_sc_10.png"), "Non-Top-10 core 10 draws circular-masked ModUI orb icon");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_pad, "ui/skill_orb_sc_273.png"), "Deprecated custom SVG skill_orb_sc_273 NOT used");

        // Verify Orb 4 encodes Phantom Purple color (EVEN WHILE CHARGING at 55!) + official Ame-no-Mitori medallion!
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbUltBgPhantom), "Orb 4 uses Phantom Purple orb_ult_bg_phantom");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbUltGlowPhantom), "Orb 4 preserves Phantom Purple halo even while charging");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kOrbIconGsAmeNoMitori), "Orb 4 draws authentic Nioh 2 Ame-no-Mitori medallion");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxLt), "Gamepad HUD draws LT");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxY), "Gamepad HUD draws Y (Circle 1 Top)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxX), "Gamepad HUD draws X (Circle 2 Mid)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxA), "Gamepad HUD draws A (Circle 3 Bot)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_pad, ui_assets::kBtnXboxRt), "Gamepad HUD draws RT (Circle 4 Ult GS)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextExact(dl_pad, "50"), "HUD displays integer cost 50");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextExact(dl_pad, "65"), "HUD displays integer cost 65");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextExact(dl_pad, "40"), "HUD displays integer cost 40");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextExact(dl_pad, "100"), "HUD displays integer cost 100");

        // Verify Brute Red & Feral Blue Orb 4 switching + KBM full 100 Reiryoku!
        s.burst_form           = BurstForm::Brute;
        s.active_device        = InputDeviceKind::Kbm;
        s.reiryoku_cur         = 500.0f;
        s.current_reiryoku_int = 100u;
        UiDrawList dl_kbm{};
        dl_kbm.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(hud.Render(dl_kbm, bridge, s, 1920.0f, 1080.0f, 0.016f), "KBM Brute HUD rendered");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kOrbUltBgBrute), "Brute form switches Orb 4 bg to Crimson Red");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kOrbUltGlowBrute), "Brute form activates Crimson Red Ult glow at 100");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kOrbDimMask), "All 4 orbs ready -> zero dim mask");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmAlt), "KBM HUD draws Alt mod");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmE), "KBM HUD draws E (Circle 1 Slot 1)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmQ), "KBM HUD draws Q (Circle 2 Slot 0)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmM4), "KBM HUD draws M4 (Circle 3 Slot 2)");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmM5), "KBM HUD draws M5 (Circle 4 Ult GS)");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnKbmF), "ZERO 5th Burst orb: KBM HUD does NOT draw F");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl_kbm, ui_assets::kBtnXboxLt), "KBM HUD does NOT draw Xbox LT");

        s.burst_form = BurstForm::Feral;
        UiDrawList dl_feral{};
        dl_feral.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(hud.Render(dl_feral, bridge, s, 1920.0f, 1080.0f, 0.016f), "Feral HUD rendered");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_feral, ui_assets::kOrbUltBgFeral), "Feral form switches Orb 4 bg to Cyan Blue");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl_feral, ui_assets::kOrbUltGlowFeral), "Feral form activates Cyan Blue Ult glow");
    }

    std::printf("--- [V4 UI Suite 3] Shrine Menu: 3-Tab Isolation, Refined Top-10 Default, Transparent Frame & Zero Rank 0/5 ---\n");
    {
        UiSharedBridge bridge{};
        ShrineAttunementMenu menu{};
        UiDrawList dl{};

        UiFrameSnapshot snap{};
        snap.in_gameplay          = true;
        snap.shrine_open          = true;
        snap.active_device        = InputDeviceKind::Gamepad;
        snap.burst_form           = BurstForm::Brute;
        snap.active_gs_id         = kUltimateGsAmeNoMitoriId;
        snap.slots[0]             = HudSlotSnapshot{true, 273u, 1001u, 50u, true, 0.0f, "\xE7\x8B\xAC\xE8\x84\x9A\xE8\xB8\x8F\xE9\x9E\xB4"};

        bridge.PublishOwnedCores(detail_v3_ui_test::MakeSampleOwnedCoresMixed()); // 3 refined + 1 unrefined
        bridge.PublishClassicGsCatalog(detail_v3_ui_test::MakeSample12ClassicGsCatalog());

        // 1. Dynamic Shrine Banner: Gamepad shows [L3], KBM shows [L] + 鼠标可点
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f), "Gamepad banner rendered");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kBtnXboxLs), "Gamepad banner shows L3 icon");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "[L3]"), "Gamepad banner shows [L3]");
        YMR_UI_EXPECT_TRUE(bridge.IsShrineBannerVisible(), "Bridge tracks shrine_banner_visible == true");

        snap.active_device = InputDeviceKind::Kbm;
        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kBtnKbmL), "KBM banner shows L keycap");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "\xE9\xBC\xA0\xE6\xA0\x87\xE5\x8F\xAF\xE7\x82\xB9"), "KBM banner shows 鼠标可点");

        // 2. Open menu via L3 toggle -> Default Refined Top-10 filter shows ONLY 3 refined cores (hides Red Kappa 118)!
        snap.active_device = InputDeviceKind::Gamepad;
        ShrineMenuInputEvent open_ev{};
        open_ev.toggle_menu = true;
        bridge.PushMenuInput(open_ev);
        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);

        YMR_UI_EXPECT_TRUE(menu.IsVisible(), "Shrine menu opened");
        YMR_UI_EXPECT_TRUE(menu.IsFilterRefinedOnly(), "Shrine menu defaults to Refined Top-10 filter == true");
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores().size(), 3u, "Refined filter shows ONLY 3 refined owned cores");
        YMR_UI_EXPECT_EQ(menu.TotalOwnedCoreCount(), 4u, "Total owned core count == 4");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsImage(dl, "icons/sc_118.png"), "Unrefined Red Kappa hidden while filter_refined_only=true");

        // Visual Integrity: portrait drawn STRICTLY UNDER transparent ui/hud_slot_frame.png + ZERO Rank 0/5 strings!
        const int idx_portrait = detail_v3_ui_test::FindFirstImageCommandIndex(dl, "icons/sc_273.png");
        const int idx_frame    = detail_v3_ui_test::FindFirstImageCommandIndex(dl, ui_assets::kHudSlotFrame);
        YMR_UI_EXPECT_TRUE(idx_portrait >= 0 && idx_frame > idx_portrait, "4K Soul Core portrait rendered UNDER transparent hud_slot_frame.png");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsTextSubstring(dl, "Rank "), "ZERO broken 'Rank 0/5' strings in Shrine Menu");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsTextSubstring(dl, "R0 "), "ZERO broken 'R0' strings in Shrine Menu");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "\xE5\x90\xB8\xE8\xA1\x80"), "Real Kasha life-drain perk rendered on detail card");

        // 3. STRICT Tab 0 Axis Isolation:
        //    Left/Right ONLY changes active_slot_idx_ (NEVER core_cursor_)
        //    Up/Down ONLY changes core_cursor_ (NEVER active_slot_idx_)
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 0u, "Start slot == 0");
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 0u, "Start core cursor == 0");

        ShrineMenuInputEvent ev_right{};
        ev_right.nav_right = true;
        bridge.PushMenuInput(ev_right);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 1u, "Tab 0 Right -> slot 1");
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 0u, "Tab 0 Right NEVER moves core_cursor");

        ShrineMenuInputEvent ev_down{};
        ev_down.nav_down = true;
        bridge.PushMenuInput(ev_down);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 1u, "Tab 0 Down -> core_cursor 1");
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 1u, "Tab 0 Down NEVER changes active_slot_idx");

        ShrineMenuInputEvent ev_left{};
        ev_left.nav_left = true;
        bridge.PushMenuInput(ev_left);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 0u, "Tab 0 Left -> slot 0");
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 1u, "Tab 0 Left NEVER moves core_cursor");

        // X/Tab toggles filter_refined_only -> All Owned (now 4 cores including Red Kappa 118!)
        ShrineMenuInputEvent ev_filter{};
        ev_filter.toggle_filter = true;
        bridge.PushMenuInput(ev_filter);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_TRUE(!menu.IsFilterRefinedOnly(), "X/Tab toggled to All Owned");
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores().size(), 4u, "All Owned shows all 4 cores (3 refined + 1 unrefined)");

        // Toggle back to Refined Top-10
        bridge.PushMenuInput(ev_filter);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_TRUE(menu.IsFilterRefinedOnly(), "Second X/Tab restored Refined Top-10");
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores().size(), 3u, "Back to 3 refined cores");

        // L3 cycle_sort cycles through Level -> Attack -> Cost -> Id
        ShrineMenuInputEvent ev_sort{};
        ev_sort.cycle_sort = true;
        bridge.PushMenuInput(ev_sort); // Level
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(menu.SortMode()), static_cast<uint8_t>(OwnedCoreSortMode::Level), "L3 cycled to Level sort");
        bridge.PushMenuInput(ev_sort); // Attack (Gozuki 96 first)
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores()[0].soul_core_id, 533u, "Attack sort puts Gozuki (ATK 96) first");
        bridge.PushMenuInput(ev_sort); // Cost (Gozuki 35 first)
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores()[0].reiryoku_cost_int, 35u, "Cost sort puts lowest fixed int cost (35) first");

        // Y/Space unequips active slot
        ShrineMenuInputEvent ev_unequip{};
        ev_unequip.unequip_slot = true;
        bridge.PushMenuInput(ev_unequip);
        menu.UpdateStateOnly(bridge, snap);
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "Y/Space emitted UnequipSlot");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].kind), static_cast<uint8_t>(ShrineMenuAction::Kind::UnequipSlot), "Action is UnequipSlot");
            }
        }

        // 4. Tab 1 (Burst Counter): displays fixed 15 灵力 + Burst-coded Orb 4 previews (Brute Red / Feral Blue / Phantom Purple) + Burst crests!
        ShrineMenuInputEvent ev_rb{};
        ev_rb.tab_rb = true;
        bridge.PushMenuInput(ev_rb);
        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(menu.ActiveTab()), static_cast<uint8_t>(ShrineMenuTab::BurstFormSelect), "RB switched to Tab 1");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kOrbUltBgBrute), "Tab 1 draws Brute crimson Orb 4 preview");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kOrbUltBgFeral), "Tab 1 draws Feral cyan Orb 4 preview");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kOrbUltBgPhantom), "Tab 1 draws Phantom amethyst Orb 4 preview");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kBurstBrute), "Tab 1 draws Brute crest");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kOrbIconGsAmeNoMitori), "Tab 1 previews Ame-no-Mitori inside Burst-colored Orb 4");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "15 \xE7\x81\xB5\xE5\x8A\x9B"), "Tab 1 displays fixed 15 灵力");
        YMR_UI_EXPECT_TRUE(!detail_v3_ui_test::DrawListContainsTextSubstring(dl, "10%"), "Tab 1 does NOT display old 10%");

        bridge.PushMenuInput(ev_right);
        ShrineMenuInputEvent ev_a{};
        ev_a.confirm_a = true;
        bridge.PushMenuInput(ev_a);
        menu.UpdateStateOnly(bridge, snap);
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "Tab 1 A emitted SetBurstForm");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].burst_form), static_cast<uint8_t>(BurstForm::Feral), "Selected Feral");
            }
        }

        // 5. Tab 2 (Ultimate / Classic GS): Led by Ame-no-Mitori at index 0! Left/Right moves selection cleanly WITHOUT mutating trigger mode!
        bridge.PushMenuInput(ev_rb);
        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(menu.ActiveTab()), static_cast<uint8_t>(ShrineMenuTab::ClassicGsSelect), "RB switched to Tab 2");
        YMR_UI_EXPECT_EQ(menu.DisplayedClassicGs().size(), 12u, "All 12 GS entries listed");
        YMR_UI_EXPECT_EQ(menu.DisplayedClassicGs()[0].id, kUltimateGsAmeNoMitoriId, "Ame-no-Mitori hoisted to index 0 leading Tab 2!");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsImage(dl, ui_assets::kOrbIconGsAmeNoMitori), "Tab 2 draws authentic Nioh 2 Ame-no-Mitori orb medallion");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "100 \xE7\x81\xB5\xE5\x8A\x9B"), "Tab 2 displays fixed 100 灵力");
        YMR_UI_EXPECT_TRUE(detail_v3_ui_test::DrawListContainsTextSubstring(dl, "LT + RT"), "Tab 2 displays LT + RT combo");

        // Pressing Right on Tab 2 MUST advance gs_cursor_ (0 -> 1) and emit ZERO SetGsTriggerMode actions!
        bridge.PushMenuInput(ev_right);
        menu.UpdateStateOnly(bridge, snap);
        YMR_UI_EXPECT_EQ(menu.GsCursor(), 1u, "Tab 2 Right cleanly advances gs_cursor to 1");
        YMR_UI_EXPECT_EQ(bridge.DrainMenuActions().size(), 0u, "Tab 2 Right does NOT accidentally toggle trigger mode");
    }

    std::printf("--- [V4 UI Suite 4] Mouse Hit-Testing, Software Cursor & Win32 WndProc Message Isolation ---\n");
    {
        UiSharedBridge bridge{};
        ShrineAttunementMenu menu{};
        UiDrawList dl{};

        UiFrameSnapshot snap{};
        snap.in_gameplay   = true;
        snap.shrine_open   = true;
        snap.active_device = InputDeviceKind::Kbm;
        snap.active_gs_id  = kUltimateGsAmeNoMitoriId;

        bridge.PublishOwnedCores(detail_v3_ui_test::MakeSampleOwnedCoresMixed());
        bridge.PublishClassicGsCatalog(detail_v3_ui_test::MakeSample12ClassicGsCatalog());

        const ShrineMenuLayout L = ShrineAttunementMenu::ComputeLayout(1920.0f, 1080.0f);

        // Prime banner rect via initial frame
        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);
        YMR_UI_EXPECT_TRUE(bridge.IsShrineBannerVisible() && !bridge.IsShrineMenuVisible(), "Banner visible before click");

        // WndProc: LMB outside banner while menu closed -> NOT consumed!
        const bool consumed_outside = Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(100.0f, 100.0f), 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!consumed_outside, "Click outside Shrine banner passes through to Nioh 3");

        // WndProc: LMB INSIDE banner while menu closed -> CONSUMED, immediately latches
        // bridge.IsShrineMenuVisible()==true pre-Present (zero 1-frame YashiroMenu click-through!)
        // AND consumes a pre-Present WM_LBUTTONUP cleanly!
        const bool consumed_banner = Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.banner_rect.CenterX(), L.banner_rect.CenterY()), 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(consumed_banner, "Click inside Shrine banner consumed by overlay");
        YMR_UI_EXPECT_TRUE(bridge.IsShrineMenuVisible(), "Banner LMB immediately latches bridge.IsShrineMenuVisible()==true pre-Present");
        YMR_UI_EXPECT_TRUE(!bridge.IsShrineBannerVisible(), "Banner LMB immediately clears bridge.IsShrineBannerVisible() pre-Present");
        const bool consumed_banner_up = Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.banner_rect.CenterX(), L.banner_rect.CenterY()), 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(consumed_banner_up, "Pre-Present WM_LBUTTONUP after banner click is consumed (zero click-through)");

        dl.Clear(1920.0f, 1080.0f);
        menu.UpdateAndRender(dl, bridge, snap, 1920.0f, 1080.0f, 0.016f);
        YMR_UI_EXPECT_TRUE(menu.IsVisible() && bridge.IsShrineMenuVisible(), "Banner click opened Shrine menu");
        YMR_UI_EXPECT_TRUE(menu.IsSoftwareCursorVisible(), "Software mouse cursor visible after mouse interaction");

        // Mouse click on Slot 2 card -> selects active_slot_idx == 2 without touching core_cursor_
        const bool c_slot2 = Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.slot_rects[2].CenterX(), L.slot_rects[2].CenterY()), 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(c_slot2, "LMB in open menu consumed");
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.slot_rects[2].CenterX(), L.slot_rects[2].CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 2u, "LMB on slot card 2 selected slot 2");
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 0u, "LMB on slot card NEVER moved core_cursor");

        // Mouse wheel down -> moves core_cursor 0 -> 1 without touching active_slot_idx (stays 2!)
        const uintptr_t wheel_down_wp = static_cast<uintptr_t>(static_cast<uint16_t>(static_cast<int16_t>(-120))) << 16;
        const bool c_wheel = Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_MOUSEWHEEL, wheel_down_wp, detail_v3_ui_test::PackClientXY(L.core_list_box.CenterX(), L.core_list_box.CenterY()), 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(c_wheel, "WM_MOUSEWHEEL consumed when menu open");
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 1u, "Mouse wheel down moved core_cursor to 1");
        YMR_UI_EXPECT_EQ(menu.ActiveSlotIndex(), 2u, "Mouse wheel NEVER changed active_slot_idx");

        // LMB on Row 2 -> selects row 2 and immediately emits EquipSlot(slot=2, core=row2)!
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.core_row_rects[2].CenterX(), L.core_row_rects[2].CenterY()), 1920.0f, 1080.0f);
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.core_row_rects[2].CenterX(), L.core_row_rects[2].CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_EQ(menu.CoreCursor(), 2u, "LMB on row 2 moved cursor to 2");
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "LMB on row 2 emitted EquipSlot");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].kind), static_cast<uint8_t>(ShrineMenuAction::Kind::EquipSlot), "Action is EquipSlot");
                YMR_UI_EXPECT_EQ(acts[0].slot_idx, 2u, "Equipped into active slot 2");
            }
        }

        // LMB on Filter Pill -> toggles filter_refined_only (true -> false)
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.filter_pill_rect.CenterX(), L.filter_pill_rect.CenterY()), 1920.0f, 1080.0f);
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.filter_pill_rect.CenterX(), L.filter_pill_rect.CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!menu.IsFilterRefinedOnly(), "LMB on filter pill toggled to All Owned");
        YMR_UI_EXPECT_EQ(menu.DisplayedOwnedCores().size(), 4u, "All 4 owned cores shown after pill click");

        // RMB on Slot 1 card -> unequips slot 1
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_RBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.slot_rects[1].CenterX(), L.slot_rects[1].CenterY()), 1920.0f, 1080.0f);
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_RBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.slot_rects[1].CenterX(), L.slot_rects[1].CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "RMB on slot 1 emitted UnequipSlot");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].kind), static_cast<uint8_t>(ShrineMenuAction::Kind::UnequipSlot), "Action is UnequipSlot");
                YMR_UI_EXPECT_EQ(acts[0].slot_idx, 1u, "Unequipped slot 1");
            }
        }

        // LMB on Tab 1 -> switches directly to Burst Counter tab, then LMB on Phantom card equips Phantom
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.tab_rects[1].CenterX(), L.tab_rects[1].CenterY()), 1920.0f, 1080.0f);
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.tab_rects[1].CenterX(), L.tab_rects[1].CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(menu.ActiveTab()), static_cast<uint8_t>(ShrineMenuTab::BurstFormSelect), "LMB on Tab 1 switched tab");

        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(L.burst_card_rects[2].CenterX(), L.burst_card_rects[2].CenterY()), 1920.0f, 1080.0f);
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_LBUTTONUP, 0u, detail_v3_ui_test::PackClientXY(L.burst_card_rects[2].CenterX(), L.burst_card_rects[2].CenterY()), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "LMB on Phantom burst card emitted SetBurstForm");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].burst_form), static_cast<uint8_t>(BurstForm::Phantom), "Clicked Phantom card");
            }
        }

        // RMB OUTSIDE panel -> saves & closes cleanly!
        (void)Dx12OverlayHook::ProcessOverlayWindowMessage(
            bridge, WM_RBUTTONDOWN, 0u, detail_v3_ui_test::PackClientXY(10.0f, 10.0f), 1920.0f, 1080.0f);
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!menu.IsVisible() && !bridge.IsShrineMenuVisible(), "RMB outside panel closed menu");
        {
            const auto acts = bridge.DrainMenuActions();
            YMR_UI_EXPECT_EQ(acts.size(), 1u, "RMB outside panel emitted SaveAndClose");
            if (acts.size() == 1u) {
                YMR_UI_EXPECT_EQ(static_cast<uint8_t>(acts[0].kind), static_cast<uint8_t>(ShrineMenuAction::Kind::SaveAndClose), "Action is SaveAndClose");
            }
        }

        // WndProc 'L' key while banner visible immediately latches menu visible pre-Present, reopens menu, and Esc closes it!
        YMR_UI_EXPECT_TRUE(Dx12OverlayHook::ProcessOverlayWindowMessage(bridge, WM_KEYDOWN, 'L', 0, 1920.0f, 1080.0f), "'L' consumed on banner");
        YMR_UI_EXPECT_TRUE(bridge.IsShrineMenuVisible() && !bridge.IsShrineBannerVisible(), "'L' on banner immediately latches bridge menu visible pre-Present");
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(menu.IsVisible(), "'L' opened menu");
        YMR_UI_EXPECT_TRUE(Dx12OverlayHook::ProcessOverlayWindowMessage(bridge, WM_KEYDOWN, VK_ESCAPE, 0, 1920.0f, 1080.0f), "Esc consumed in open menu");
        menu.UpdateStateOnly(bridge, snap, 1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!menu.IsVisible(), "Esc closed menu");
        (void)bridge.DrainMenuActions();
    }

    std::printf("--- [V4.1 UI Suite 5] v4.1 Asset Pack Verification (352 PNGs, Circular Masks, Transparent Frame) & Hook Lifecycle ---\n");
    {
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbSoulCoreIconRelPath(273u) == "ui/orb_icon_sc_273.png", "Top-10 Ippon resolves circular Nioh 2 orb icon");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbSoulCoreIconRelPath(303u) == "ui/orb_icon_sc_303.png", "Top-10 Enki resolves circular Nioh 2 orb icon");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbSoulCoreIconRelPath(10u)  == "ui/orb_icon_sc_10.png",  "Non-Top-10 core resolves circular ModUI orb icon");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbGsIconRelPath(1002u, "ame_no_mitori") == ui_assets::kOrbIconGsAmeNoMitori, "Ame-no-Mitori resolves official Nioh 2 orb medallion");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbGsIconRelPath(1001u, "") == "ui/orb_icon_gs_makami.png", "Makami resolves by numeric gs_id");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveOrbGsIconRelPath(3u, "kongojishi") == "ui/orb_icon_gs_kongojishi.png", "Kongojishi resolves circular medallion");
        YMR_UI_EXPECT_TRUE(std::string_view(ui_assets::ResolveOrbUltBgRelPath(BurstForm::Brute))   == ui_assets::kOrbUltBgBrute,   "Brute Ult bg resolves");
        YMR_UI_EXPECT_TRUE(std::string_view(ui_assets::ResolveOrbUltBgRelPath(BurstForm::Feral))   == ui_assets::kOrbUltBgFeral,   "Feral Ult bg resolves");
        YMR_UI_EXPECT_TRUE(std::string_view(ui_assets::ResolveOrbUltBgRelPath(BurstForm::Phantom)) == ui_assets::kOrbUltBgPhantom, "Phantom Ult bg resolves");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveButtonIconRelPath("btn_kbm_q", ui_assets::kBtnKbmQ) == "buttons/btn_kbm_q.png", "KBM icon id resolves to buttons/*.png");
        YMR_UI_EXPECT_TRUE(ui_assets::ResolveAssetDiskPath(L"C:\\Assets", "../secret.png").empty(), "Path traversal rejected");

        // Live verification against YokaiMorphRevival_assets v4.1 pack (352 PNGs)
        const std::filesystem::path asset_pack_root =
            LR"(<REPO_ROOT>\仁王3妖怪技变身复活\releases\plugin\YokaiMorphRevival_assets)";
        std::error_code ec;
        if (std::filesystem::exists(asset_pack_root, ec) && !ec) {
            const char* required_v41_paths[] = {
                ui_assets::kOrbBase,
                ui_assets::kOrbGlowReady,
                ui_assets::kOrbGlowYokai,
                ui_assets::kOrbGlowUlt,
                ui_assets::kOrbDimMask,
                ui_assets::kOrbUltBgBrute,
                ui_assets::kOrbUltGlowBrute,
                ui_assets::kOrbUltBgFeral,
                ui_assets::kOrbUltGlowFeral,
                ui_assets::kOrbUltBgPhantom,
                ui_assets::kOrbUltGlowPhantom,
                "ui/orb_icon_sc_273.png",
                "ui/orb_icon_sc_589.png",
                "ui/orb_icon_sc_533.png",
                "ui/orb_icon_sc_604.png",
                "ui/orb_icon_sc_408.png",
                "ui/orb_icon_sc_567.png",
                "ui/orb_icon_sc_433.png",
                "ui/orb_icon_sc_526.png",
                "ui/orb_icon_sc_264.png",
                "ui/orb_icon_sc_303.png",
                "ui/orb_icon_sc_0.png",
                "ui/orb_icon_sc_10.png",
                ui_assets::kOrbIconGsAmeNoMitori,
                "ui/orb_icon_gs_makami.png",
                "ui/orb_icon_gs_kagewani.png",
                "ui/orb_icon_gs_baku.png",
                "ui/orb_icon_gs_hakutaku.png",
                "ui/orb_icon_gs_kurama_tengu.png",
                "ui/orb_icon_gs_nekomata.png",
                "ui/orb_icon_gs_tengen_kujaku.png",
                "ui/orb_icon_gs_enko.png",
                "ui/orb_icon_gs_shin_roku.png",
                "ui/orb_icon_gs_ho_oh.png",
                "ui/orb_icon_gs_kongojishi.png",
                ui_assets::kBurstBrute,
                ui_assets::kBurstFeral,
                ui_assets::kBurstPhantom,
                ui_assets::kHudSlotFrame,
                ui_assets::kHudSlotGlow,
                ui_assets::kShrinePanelBg,
                ui_assets::kShrineHeaderOrnament,
                ui_assets::kNativeYashiroCursor,
                ui_assets::kBtnXboxLt,
                ui_assets::kBtnXboxRt,
                ui_assets::kBtnXboxX,
                ui_assets::kBtnXboxY,
                ui_assets::kBtnXboxA,
                ui_assets::kBtnXboxB,
                ui_assets::kBtnKbmL,
                ui_assets::kBtnKbmAlt,
                ui_assets::kBtnKbmF,
                ui_assets::kBtnKbmE,
                ui_assets::kBtnKbmQ,
                ui_assets::kBtnKbmEsc,
                ui_assets::kBtnKbmEnter,
                ui_assets::kBtnKbmSpace,
                ui_assets::kBtnKbmShift,
                ui_assets::kBtnKbmTab,
                ui_assets::kBtnKbmLmb,
                ui_assets::kBtnKbmRmb,
                ui_assets::kBtnKbmM4,
                ui_assets::kBtnKbmM5,
            };
            for (const char* rel : required_v41_paths) {
                const auto p = ui_assets::ResolveAssetDiskPath(asset_pack_root, rel);
                YMR_UI_EXPECT_TRUE(std::filesystem::exists(p, ec) && !ec, rel);
            }

            // CRITICAL CHECK: Verify ui/hud_slot_frame.png interior center pixel has alpha == 0!
            uint32_t w = 0u, h = 0u;
            std::vector<uint8_t> rgba{};
            YMR_UI_EXPECT_TRUE(
                ui_assets::DecodePngFileRgba(
                    ui_assets::ResolveAssetDiskPath(asset_pack_root, ui_assets::kHudSlotFrame),
                    w, h, rgba),
                "WIC decoded ui/hud_slot_frame.png");
            YMR_UI_EXPECT_EQ(w, 256u, "hud_slot_frame width == 256");
            YMR_UI_EXPECT_EQ(h, 256u, "hud_slot_frame height == 256");
            if (w == 256u && h == 256u && rgba.size() == 256u * 256u * 4u) {
                const uint8_t center_alpha = rgba[(128u * 256u + 128u) * 4u + 3u];
                YMR_UI_EXPECT_EQ(center_alpha, 0u, "hud_slot_frame.png interior center pixel alpha == 0 (100% transparent!)");
            }

            // Verify WIC decode of Burst-coded Orb 4 + circular-masked Nioh 2 Ippon & Ame-no-Mitori (zero corner alpha!)
            YMR_UI_EXPECT_TRUE(
                ui_assets::DecodePngFileRgba(
                    ui_assets::ResolveAssetDiskPath(asset_pack_root, ui_assets::kOrbUltBgBrute),
                    w, h, rgba) && w == 256u && h == 256u,
                "WIC decoded ui/orb_ult_bg_brute.png (256x256)");
            YMR_UI_EXPECT_TRUE(
                ui_assets::DecodePngFileRgba(
                    ui_assets::ResolveAssetDiskPath(asset_pack_root, "ui/orb_icon_sc_273.png"),
                    w, h, rgba) && w == 256u && h == 256u && rgba[3u] == 0u,
                "WIC decoded circular-masked ui/orb_icon_sc_273.png (256x256, corner alpha==0)");
            YMR_UI_EXPECT_TRUE(
                ui_assets::DecodePngFileRgba(
                    ui_assets::ResolveAssetDiskPath(asset_pack_root, ui_assets::kOrbIconGsAmeNoMitori),
                    w, h, rgba) && w == 256u && h == 256u && rgba[3u] == 0u,
                "WIC decoded circular-masked ui/orb_icon_gs_ame_no_mitori.png (256x256, corner alpha==0)");
        }

        // Graceful DX12 hook disabled lifecycle (zero hooks, zero WndProc subclass)
        UiSharedBridge hook_bridge{};
        Dx12OverlayHook overlay{};
        YMR_UI_EXPECT_TRUE(overlay.Initialize(&hook_bridge, L"", nullptr, /*enabled=*/false), "Disabled overlay Init returns true");
        YMR_UI_EXPECT_TRUE(!overlay.IsHookInstalled(), "Disabled overlay installs zero DX12 hooks");
        YMR_UI_EXPECT_TRUE(!overlay.IsWndProcInstalled(), "Disabled overlay installs zero WndProc hooks");
        YMR_UI_EXPECT_TRUE(!hook_bridge.IsOverlayEnabled(), "Disabled overlay sets overlay_enabled=false");
        overlay.Shutdown();
        YMR_UI_EXPECT_EQ(overlay.RenderedFrameCount(), 0u, "Disabled overlay rendered 0 frames");
    }

    // -----------------------------------------------------------------------
    // 10. v2.0.0-beta1 Bilingual HUD/Shrine/Style99 & Standalone Style Meter
    // -----------------------------------------------------------------------
    {
        using detail_v3_ui_test::ContainsUtf8Cjk;
        using detail_v3_ui_test::DrawListContainsImage;
        using detail_v3_ui_test::DrawListContainsTextExact;
        using detail_v3_ui_test::DrawListContainsTextSubstring;
        using detail_v3_ui_test::DrawListHasAnyCjk;
        using detail_v3_ui_test::MakeSampleOwnedCoresMixed;

        // (10a) style99 C1Style* language bridge (EN mode forces Georgia + English strings; ZH translates; Auto restores)
        char pop_buf[96]{};
        C1StyleSetLanguage(1); // Force EN
        YMR_UI_EXPECT_EQ(C1StyleGetLanguage(), 1, "C1StyleSetLanguage(1) sets EN mode");
        YMR_UI_EXPECT_EQ(C1StyleIsChinese(), 0, "C1StyleIsChinese() == 0 in EN mode");
        YMR_UI_EXPECT_TRUE(std::wcscmp(C1StyleFontFace(), L"Georgia") == 0, "C1StyleFontFace() == Georgia in EN mode");
        YMR_UI_EXPECT_TRUE(std::strcmp(C1StyleTranslateName("Perfect Evade!"), "Perfect Evade!") == 0, "C1StyleTranslateName keeps EN in EN mode");
        YMR_UI_EXPECT_TRUE(std::strcmp(C1StyleTranslatePopup("Variety x5!", pop_buf, sizeof(pop_buf)), "Variety x5!") == 0,
                           "C1StyleTranslatePopup keeps EN in EN mode");
        YMR_UI_EXPECT_TRUE(!ContainsUtf8Cjk(C1StyleTranslateName("Martial Art")), "C1StyleTranslateName EN has 0 CJK");

        C1StyleSetLanguage(2); // Force ZH
        YMR_UI_EXPECT_EQ(C1StyleGetLanguage(), 2, "C1StyleSetLanguage(2) sets ZH mode");
        if (C1StyleIsChinese() != 0) {
            YMR_UI_EXPECT_TRUE(std::strcmp(C1StyleTranslateName("Perfect Evade!"), "Perfect Evade!") != 0,
                               "C1StyleTranslateName translates to Chinese in ZH mode");
            YMR_UI_EXPECT_TRUE(ContainsUtf8Cjk(C1StyleTranslateName("Martial Art")),
                               "C1StyleTranslateName ZH emits Chinese label");
            YMR_UI_EXPECT_TRUE(ContainsUtf8Cjk(C1StyleTranslatePopup("Variety x5!", pop_buf, sizeof(pop_buf))),
                               "C1StyleTranslatePopup ZH emits Chinese popup");
        }
        C1StyleSetLanguage(0); // Restore Auto
        YMR_UI_EXPECT_EQ(C1StyleGetLanguage(), 0, "C1StyleSetLanguage(0) restores Auto mode");

        // Build clean gameplay snapshot
        UiFrameSnapshot snap{};
        snap.in_gameplay          = true;
        snap.hud_enabled          = true;
        snap.active_device        = InputDeviceKind::Gamepad;
        snap.reiryoku_cur         = 500.0f;
        snap.reiryoku_max         = 500.0f;
        snap.current_reiryoku_int = 100u;
        snap.max_reiryoku_int     = 100u;
        snap.burst_form           = BurstForm::Brute;
        snap.burst_cost_int       = 15u;
        snap.active_gs_id         = kUltimateGsAmeNoMitoriId;
        snap.gs_trigger_mode      = GsTriggerMode::DedicatedLtRt;
        snap.gs_cost_int          = 100u;
        snap.slots[0]             = HudSlotSnapshot{true, 273u, 1001u, 50u, true, 0.0f, "\xE7\x8B\xAC\xE8\x84\x9A\xE8\xB8\x8F\xE9\x9E\xB4", "Ippon-Datara"};
        snap.slots[1]             = HudSlotSnapshot{true, 589u, 1002u, 65u, true, 0.0f, "\xE7\x81\xAB\xE8\xBD\xA6", "Kasha"};
        snap.slots[2]             = HudSlotSnapshot{true, 533u, 1003u, 35u, true, 0.0f, "\xE7\x89\x9B\xE5\xA4\xB4\xE9\xAC\xBC", "Gozuki"};

        // (10b) Standalone Style Meter HUD (yokai_suite=false, style_meter=true -> ONLY Style Meter, ZERO orbs!)
        UiSharedBridge bridge{};
        CombatHudRenderer hud{};
        UiDrawList dl{};
        snap.show_yokai_orbs     = false;
        snap.show_gs_orb         = false;
        snap.style_meter_enabled = true;
        snap.shrine_menu_enabled = false;
        snap.style.rank          = 2;
        snap.style.bar           = 550;
        snap.style.fx.now        = 1.0;

        C1StyleSetLanguage(1);
        dl.Clear(1920.0f, 1080.0f);
        const bool drew_style_only = hud.Render(dl, bridge, snap, 1920.0f, 1080.0f, 1.0f / 60.0f);
        YMR_UI_EXPECT_TRUE(drew_style_only, "Standalone Style Meter HUD renders with yokai/gs orbs OFF");
        YMR_UI_EXPECT_TRUE(DrawListContainsImage(dl, UiDrawList::kMeter), "Standalone Style Meter emits meter quad");
        YMR_UI_EXPECT_TRUE(!DrawListContainsImage(dl, ui_assets::kOrbBase), "Standalone Style Meter emits ZERO Yokai orbs");
        YMR_UI_EXPECT_TRUE(!DrawListContainsImage(dl, ui_assets::kOrbUltBgBrute), "Standalone Style Meter emits ZERO GS orb");
        C1StyleSetLanguage(0);

        // (10c) EnableCombatHud=0 (hud_enabled=false) hides Yokai/GS orbs but KEEPS Style Meter visible when EnableStyleMeter=1!
        snap.hud_enabled         = false;
        snap.show_yokai_orbs     = true;
        snap.show_gs_orb         = true;
        snap.style_meter_enabled = true;
        snap.style.rank          = 3;
        snap.style.bar           = 700;
        C1StyleSetLanguage(1);
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(CombatHudRenderer::ShouldDisplay(snap),
                           "EnableCombatHud=0 + EnableStyleMeter=1 keeps ShouldDisplay true");
        YMR_UI_EXPECT_TRUE(hud.Render(dl, bridge, snap, 1920.0f, 1080.0f, 1.0f / 60.0f),
                           "EnableCombatHud=0 + EnableStyleMeter=1 renders Style Meter");
        YMR_UI_EXPECT_TRUE(DrawListContainsImage(dl, UiDrawList::kMeter),
                           "EnableCombatHud=0 + EnableStyleMeter=1 emits kMeter quad");
        YMR_UI_EXPECT_TRUE(!DrawListContainsImage(dl, ui_assets::kOrbBase),
                           "EnableCombatHud=0 suppresses Yokai orbs");
        YMR_UI_EXPECT_TRUE(!DrawListContainsImage(dl, ui_assets::kOrbUltBgBrute),
                           "EnableCombatHud=0 suppresses GS orb");

        // Both EnableCombatHud=0 and EnableStyleMeter=0 -> hides entire HUD cleanly
        snap.style_meter_enabled = false;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!CombatHudRenderer::ShouldDisplay(snap),
                           "EnableCombatHud=0 + EnableStyleMeter=0 hides Combat HUD");
        YMR_UI_EXPECT_TRUE(!hud.Render(dl, bridge, snap, 1920.0f, 1080.0f, 1.0f / 60.0f) && dl.Commands().empty(),
                           "EnableCombatHud=0 + EnableStyleMeter=0 emits 0 commands");
        C1StyleSetLanguage(0);

        // (10c-2) Style Meter OFF + Yokai Orbs ON -> emits orbs, ZERO meter quad
        snap.hud_enabled         = true;
        snap.show_yokai_orbs     = true;
        snap.show_gs_orb         = true;
        snap.style_meter_enabled = false;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(hud.Render(dl, bridge, snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "Yokai HUD renders with Style Meter OFF");
        YMR_UI_EXPECT_TRUE(DrawListContainsImage(dl, ui_assets::kOrbBase), "Yokai orbs emitted when Style Meter OFF");
        YMR_UI_EXPECT_TRUE(!DrawListContainsImage(dl, UiDrawList::kMeter), "Zero Style Meter quad when style_meter_enabled=false");

        // (10d) Combat HUD English mode (hud_show_orb_labels=true + Living99 Free banner -> 100% EN, ZERO CJK!)
        snap.ui_is_english       = true;
        snap.hud_show_orb_labels = true;
        snap.style_meter_enabled = true;
        snap.style.waiver_ms     = 12500u;
        C1StyleSetLanguage(1);
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(hud.Render(dl, bridge, snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "Combat HUD renders in EN mode");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Ippon-Datara"), "EN Combat HUD shows EN soul core label");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Ame-no-Mitori"), "EN Combat HUD shows EN Ame-no-Mitori label");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Living 99 Free"), "EN Combat HUD shows EN Living 99 Free banner");
        std::string bad_cjk{};
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Combat HUD emits ZERO CJK characters");
        C1StyleSetLanguage(0);

        // (10e) Shrine Menu disabled when shrine_menu_enabled=false
        ShrineAttunementMenu shrine{};
        UiFrameSnapshot s_snap = snap;
        s_snap.in_gameplay         = false;
        s_snap.shrine_open         = true;
        s_snap.ui_is_english       = true;
        s_snap.shrine_menu_enabled = false;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(!shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f),
                           "Shrine menu suppresses banner & panel when shrine_menu_enabled=false");
        YMR_UI_EXPECT_TRUE(dl.Commands().empty(), "Disabled shrine menu emits 0 draw commands");

        // (10f) Full Shrine Menu EN sweep across Banner (KBM & Gamepad) + All 3 Tabs + Empty states -> ZERO CJK!
        s_snap.shrine_menu_enabled = true;
        auto cores_en = MakeSampleOwnedCoresMixed();
        for (auto& c : cores_en) {
            c.scaling_tier_label_en = "S+ Weapon Sync";
            c.summary_en            = "Refined Yokai Soul Core ability.";
            c.perk_count            = 0u;
            c.perk_lines            = {};
        }
        bridge.PublishOwnedCores(cores_en);
        bridge.PublishClassicGsCatalog(BuildClassicGsViews(PluginConfig{}));

        // Banner KBM
        s_snap.active_device = InputDeviceKind::Kbm;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine KBM banner renders");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "[L] Yokai Attunement"), "EN KBM banner text");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine KBM banner emits ZERO CJK");

        // Banner Gamepad
        s_snap.active_device = InputDeviceKind::Gamepad;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine Gamepad banner renders");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "[L3] Yokai Attunement"), "EN Gamepad banner text");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine Gamepad banner emits ZERO CJK");

        // Open Shrine Menu -> Tab 0 (Soul Core Attunement)
        s_snap.active_device = InputDeviceKind::Kbm;
        ShrineMenuInputEvent ev_open{};
        ev_open.toggle_menu = true;
        bridge.PushMenuInput(ev_open);
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine Tab 0 renders");
        YMR_UI_EXPECT_TRUE(shrine.IsVisible(), "EN Shrine menu opened");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Shrine \xC2\xB7 Soul Core Attunement"), "EN Shrine title");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Save & Close"), "EN Shrine Tab 0 footer");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine Tab 0 emits ZERO CJK");

        // Tab 0 empty bag state in EN
        bridge.PublishOwnedCores({});
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine Tab 0 empty bag renders");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "No Soul Cores in Inventory"), "EN empty bag message");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine Tab 0 empty bag emits ZERO CJK");

        // Tab 1 (Burst Counter)
        ShrineMenuInputEvent ev_rb{};
        ev_rb.tab_rb = true;
        bridge.PushMenuInput(ev_rb);
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine Tab 1 renders");
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(shrine.ActiveTab()), static_cast<uint8_t>(ShrineMenuTab::BurstFormSelect), "Switched to EN Tab 1");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextExact(dl, "BRUTE"), "EN Burst card BRUTE");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextExact(dl, "FERAL"), "EN Burst card FERAL");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextExact(dl, "PHANTOM"), "EN Burst card PHANTOM");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Fixed Cost 15 Spirit"), "EN Burst fixed cost");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine Tab 1 emits ZERO CJK");

        // Tab 2 (Classic & Ultimate Guardian Spirits)
        bridge.PushMenuInput(ev_rb);
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "EN Shrine Tab 2 renders");
        YMR_UI_EXPECT_EQ(static_cast<uint8_t>(shrine.ActiveTab()), static_cast<uint8_t>(ShrineMenuTab::ClassicGsSelect), "Switched to EN Tab 2");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Guardian Spirit Trigger:"), "EN GS top banner");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Switch Trigger Mode"), "EN GS mode pill");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Ame-no-Mitori"), "EN GS Ame-no-Mitori");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "Celestial Lightning Tempest"), "EN GS skill name");
        YMR_UI_EXPECT_TRUE(!DrawListHasAnyCjk(dl, &bad_cjk), "EN Shrine Tab 2 emits ZERO CJK");

        // Verify ZH mode still renders authentic Chinese labels cleanly
        s_snap.ui_is_english = false;
        dl.Clear(1920.0f, 1080.0f);
        YMR_UI_EXPECT_TRUE(shrine.UpdateAndRender(dl, bridge, s_snap, 1920.0f, 1080.0f, 1.0f / 60.0f), "ZH Shrine Tab 2 renders");
        YMR_UI_EXPECT_TRUE(DrawListContainsTextSubstring(dl, "\xE5\xAE\x88\xE6\x8A\xA4\xE7\x81\xB5\xE5\xA4\xA7\xE6\x8B\x9B\xE8\xA7\xA6\xE5\x8F\x91:"),
                           "ZH Shrine Tab 2 retains Chinese labels");
        YMR_UI_EXPECT_TRUE(DrawListHasAnyCjk(dl, &bad_cjk), "ZH Shrine Tab 2 contains Chinese labels");
    }

#undef YMR_UI_EXPECT_NEAR
#undef YMR_UI_EXPECT_EQ
#undef YMR_UI_EXPECT_TRUE
}

} // namespace yokai

using yokai::RunV3UiUnitTests;
