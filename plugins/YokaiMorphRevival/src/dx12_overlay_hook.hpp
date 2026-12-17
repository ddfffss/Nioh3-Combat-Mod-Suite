#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "v3_ui_shared_state.hpp"

namespace yokai {

// Packed RGBA color stored as 0xAABBGGRR (little-endian R,G,B,A matching DXGI_FORMAT_R8G8B8A8_UNORM).
struct UiColor {
    uint32_t rgba = 0xFFFFFFFFu;

    [[nodiscard]] static constexpr UiColor FromRgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255u) noexcept {
        return UiColor{
            (static_cast<uint32_t>(a) << 24) |
            (static_cast<uint32_t>(b) << 16) |
            (static_cast<uint32_t>(g) << 8)  |
            static_cast<uint32_t>(r)
        };
    }

    [[nodiscard]] constexpr UiColor WithAlpha(uint8_t a) const noexcept {
        return UiColor{(rgba & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24)};
    }

    [[nodiscard]] constexpr UiColor WithAlphaF(float alpha01) const noexcept {
        const float clamped = (alpha01 < 0.0f) ? 0.0f : ((alpha01 > 1.0f) ? 1.0f : alpha01);
        return WithAlpha(static_cast<uint8_t>(clamped * 255.0f + 0.5f));
    }
};

// Official Nioh 3 v4.1 Palette (verified against YokaiMorphRevival_assets/manifest.json v4.1.0)
namespace palette {
inline constexpr UiColor kDarkLacquer    = UiColor::FromRgba(0x12, 0x10, 0x0E, 0xFF); // #12100E
inline constexpr UiColor kLacquerPanel   = UiColor::FromRgba(0x16, 0x13, 0x10, 0xEE);
inline constexpr UiColor kLacquerCard    = UiColor::FromRgba(0x1D, 0x19, 0x15, 0xE6);
inline constexpr UiColor kLacquerRow     = UiColor::FromRgba(0x18, 0x15, 0x12, 0xCC);
inline constexpr UiColor kLacquerRowSel  = UiColor::FromRgba(0x32, 0x22, 0x18, 0xEB);
inline constexpr UiColor kLacquerRowHov  = UiColor::FromRgba(0x27, 0x1D, 0x16, 0xDF);
inline constexpr UiColor kAntiqueGold    = UiColor::FromRgba(0xC9, 0xA4, 0x5C, 0xFF); // #C9A45C
inline constexpr UiColor kBrightGold     = UiColor::FromRgba(0xED, 0xCF, 0x86, 0xFF);
inline constexpr UiColor kDimGold        = UiColor::FromRgba(0x7B, 0x65, 0x3C, 0xFF);
inline constexpr UiColor kPearlOrbMist   = UiColor::FromRgba(0xEF, 0xE6, 0xD4, 0xFF); // #EFE6D4
inline constexpr UiColor kVermilion      = UiColor::FromRgba(0xB8, 0x3B, 0x28, 0xFF); // #B83B28
inline constexpr UiColor kSpiritCyan     = UiColor::FromRgba(0x4F, 0xD1, 0xC5, 0xFF); // #4FD1C5
inline constexpr UiColor kUltCyanWhite   = UiColor::FromRgba(0xC4, 0xFB, 0xFF, 0xFF); // #C4FBFF
inline constexpr UiColor kYokaiViolet    = UiColor::FromRgba(0x9B, 0x59, 0xB6, 0xFF); // #9B59B6
inline constexpr UiColor kSumiOutline    = UiColor::FromRgba(0x1B, 0x19, 0x1C, 0xFF); // #1B191C
inline constexpr UiColor kWarmIvory      = UiColor::FromRgba(0xF2, 0xEA, 0xD8, 0xFF);
inline constexpr UiColor kMutedParchment = UiColor::FromRgba(0xAE, 0xA3, 0x8C, 0xFF);
inline constexpr UiColor kDimOrbCost     = UiColor::FromRgba(0x8B, 0x85, 0x7C, 0xE0);
inline constexpr UiColor kRefinedMint    = UiColor::FromRgba(0x8A, 0xE8, 0xC7, 0xFF);
inline constexpr UiColor kPureWhite      = UiColor::FromRgba(0xFF, 0xFF, 0xFF, 0xFF);
inline constexpr UiColor kShadowBlack    = UiColor::FromRgba(0x00, 0x00, 0x00, 0xC0);

[[nodiscard]] inline constexpr UiColor RarityColor(uint8_t rarity) noexcept {
    switch (rarity) {
        case 0u: return UiColor::FromRgba(0xE6, 0xE6, 0xE6, 0xFF); // Common (White)
        case 1u: return UiColor::FromRgba(0xE8, 0xCB, 0x5A, 0xFF); // Uncommon (Yellow)
        case 2u: return UiColor::FromRgba(0x5E, 0xA9, 0xEC, 0xFF); // Rare (Blue)
        case 3u: return UiColor::FromRgba(0xB2, 0x72, 0xEB, 0xFF); // Exotic (Purple)
        case 4u: return UiColor::FromRgba(0x4E, 0xCE, 0x7A, 0xFF); // Divine (Green)
        case 5u: return UiColor::FromRgba(0xEE, 0x7D, 0x38, 0xFF); // Ethereal (Orange)
        default: return kWarmIvory;
    }
}

[[nodiscard]] inline constexpr const char* RarityNameZh(uint8_t rarity) noexcept {
    switch (rarity) {
        case 0u: return "\xE5\x87\xA1\xE5\x93\x81"; // 凡品
        case 1u: return "\xE8\x89\xAF\xE5\x93\x81"; // 良品
        case 2u: return "\xE5\x90\x8D\xE5\x93\x81"; // 名品
        case 3u: return "\xE5\xA4\xA7\xE5\x90\x8D\xE7\x89\xA9"; // 大名物
        case 4u: return "\xE7\xA5\x9E\xE5\x99\xA8"; // 神器
        case 5u: return "\xE4\xBB\x99\xE5\x93\x81"; // 仙品
        default: return "\xE9\xAD\x82\xE6\xA0\xB8"; // 魂核
    }
}

[[nodiscard]] inline constexpr const char* RarityNameEn(uint8_t rarity) noexcept {
    switch (rarity) {
        case 0u: return "Common";
        case 1u: return "Uncommon";
        case 2u: return "Rare";
        case 3u: return "Exotic";
        case 4u: return "Divine";
        case 5u: return "Ethereal";
        default: return "Soul Core";
    }
}

[[nodiscard]] inline constexpr const char* RarityName(uint8_t rarity, bool is_en) noexcept {
    return is_en ? RarityNameEn(rarity) : RarityNameZh(rarity);
}
} // namespace palette

struct UiRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] constexpr float Right() const noexcept { return x + w; }
    [[nodiscard]] constexpr float Bottom() const noexcept { return y + h; }
    [[nodiscard]] constexpr float CenterX() const noexcept { return x + w * 0.5f; }
    [[nodiscard]] constexpr float CenterY() const noexcept { return y + h * 0.5f; }

    [[nodiscard]] constexpr bool Contains(float px, float py) const noexcept {
        return w > 0.0f && h > 0.0f && px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

enum class UiBlendMode : uint8_t {
    Alpha    = 0,
    Additive = 1,
};

enum class UiTextAlign : uint8_t {
    Left   = 0,
    Center = 1,
    Right  = 2,
};

struct UiDrawCommand {
    enum class Kind : uint8_t {
        Quad      = 0,
        Diamond   = 1,
        Text      = 2,
        NineSlice = 3,
    };

    Kind        kind             = Kind::Quad;
    UiBlendMode blend            = UiBlendMode::Alpha;
    UiRect      rect{};
    UiRect      clip_rect{};
    bool        has_clip         = false;
    UiColor     color_tl         = palette::kPureWhite;
    UiColor     color_tr         = palette::kPureWhite;
    UiColor     color_bl         = palette::kPureWhite;
    UiColor     color_br         = palette::kPureWhite;
    float       u0               = 0.0f;
    float       v0               = 0.0f;
    float       u1               = 1.0f;
    float       v1               = 1.0f;
    float       slice_src_w      = 1024.0f;
    float       slice_src_h      = 640.0f;
    float       slice_margin_src = 96.0f;
    float       slice_margin_dst = 48.0f;
    std::string texture_key{}; // empty = 1x1 solid white texture
    std::string text{};
    float       font_size        = 18.0f;
    bool        font_bold        = false;
    bool        font_serif       = false; // true -> Georgia / Times New Roman serif numerals (Image-4 orb costs)
    bool        text_shadow      = true;
    UiTextAlign text_align       = UiTextAlign::Left;
    float       max_width        = 0.0f; // 0 = no truncation
};

// Pure C++23 resolution-independent 2D draw list consumed by DX12 renderer AND unit tests.
class UiDrawList {
public:
#if YMR_STYLE_CAPTURE
    // Exclusive to the RenderFrame lock. No pointer enters the shared game snapshot.
    C1StyleImage style_image{};
    static constexpr std::string_view kMeter = "@c1-style-meter";
#endif
    void Clear(float viewport_w, float viewport_h) {
#if YMR_STYLE_CAPTURE
        style_image = {};
#endif
        viewport_w_ = viewport_w;
        viewport_h_ = viewport_h;
        commands_.clear();
        clip_stack_.clear();
    }

    [[nodiscard]] float ViewportWidth() const noexcept { return viewport_w_; }
    [[nodiscard]] float ViewportHeight() const noexcept { return viewport_h_; }
    [[nodiscard]] const std::vector<UiDrawCommand>& Commands() const noexcept { return commands_; }

    void PushClipRect(const UiRect& r) {
        UiRect clipped = r;
        if (!clip_stack_.empty()) {
            const UiRect& parent = clip_stack_.back();
            const float x0 = std::max(parent.x, r.x);
            const float y0 = std::max(parent.y, r.y);
            const float x1 = std::min(parent.Right(), r.Right());
            const float y1 = std::min(parent.Bottom(), r.Bottom());
            clipped = UiRect{x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
        }
        clip_stack_.push_back(clipped);
    }

    void PopClipRect() {
        if (!clip_stack_.empty()) {
            clip_stack_.pop_back();
        }
    }

    void AddRectFilled(const UiRect& r, UiColor color, UiBlendMode blend = UiBlendMode::Alpha) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind     = UiDrawCommand::Kind::Quad;
        cmd.blend    = blend;
        cmd.rect     = r;
        cmd.color_tl = cmd.color_tr = cmd.color_bl = cmd.color_br = color;
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddRectGradientV(const UiRect& r, UiColor top_col, UiColor bot_col, UiBlendMode blend = UiBlendMode::Alpha) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind     = UiDrawCommand::Kind::Quad;
        cmd.blend    = blend;
        cmd.rect     = r;
        cmd.color_tl = cmd.color_tr = top_col;
        cmd.color_bl = cmd.color_br = bot_col;
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddRectGradientH(const UiRect& r, UiColor left_col, UiColor right_col, UiBlendMode blend = UiBlendMode::Alpha) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind     = UiDrawCommand::Kind::Quad;
        cmd.blend    = blend;
        cmd.rect     = r;
        cmd.color_tl = cmd.color_bl = left_col;
        cmd.color_tr = cmd.color_br = right_col;
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddRectOutline(const UiRect& r, float thickness, UiColor color) {
        if (r.w <= 0.0f || r.h <= 0.0f || thickness <= 0.0f) return;
        const float t = std::min(thickness, std::min(r.w, r.h) * 0.5f);
        AddRectFilled(UiRect{r.x, r.y, r.w, t}, color);
        AddRectFilled(UiRect{r.x, r.Bottom() - t, r.w, t}, color);
        AddRectFilled(UiRect{r.x, r.y + t, t, r.h - 2.0f * t}, color);
        AddRectFilled(UiRect{r.Right() - t, r.y + t, t, r.h - 2.0f * t}, color);
    }

    void AddDiamondFilled(const UiRect& r, UiColor color, UiBlendMode blend = UiBlendMode::Alpha) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind     = UiDrawCommand::Kind::Diamond;
        cmd.blend    = blend;
        cmd.rect     = r;
        cmd.color_tl = cmd.color_tr = cmd.color_bl = cmd.color_br = color;
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddImage(
        std::string_view texture_key,
        const UiRect&    r,
        UiColor          tint  = palette::kPureWhite,
        UiBlendMode      blend = UiBlendMode::Alpha,
        float            u0    = 0.0f,
        float            v0    = 0.0f,
        float            u1    = 1.0f,
        float            v1    = 1.0f) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind        = UiDrawCommand::Kind::Quad;
        cmd.blend       = blend;
        cmd.rect        = r;
        cmd.color_tl    = cmd.color_tr = cmd.color_bl = cmd.color_br = tint;
        cmd.u0          = u0;
        cmd.v0          = v0;
        cmd.u1          = u1;
        cmd.v1          = v1;
        cmd.texture_key = std::string(texture_key);
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddImageNineSlice(
        std::string_view texture_key,
        const UiRect&    r,
        float            src_w,
        float            src_h,
        float            margin_src,
        float            margin_dst,
        UiColor          tint = palette::kPureWhite) {
        if (r.w <= 0.0f || r.h <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind             = UiDrawCommand::Kind::NineSlice;
        cmd.blend            = UiBlendMode::Alpha;
        cmd.rect             = r;
        cmd.color_tl         = cmd.color_tr = cmd.color_bl = cmd.color_br = tint;
        cmd.slice_src_w      = src_w;
        cmd.slice_src_h      = src_h;
        cmd.slice_margin_src = margin_src;
        cmd.slice_margin_dst = margin_dst;
        cmd.texture_key      = std::string(texture_key);
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

    void AddText(
        float            x,
        float            y,
        std::string_view utf8_text,
        float            font_size,
        UiColor          color,
        bool             bold       = false,
        UiTextAlign      align      = UiTextAlign::Left,
        float            max_width  = 0.0f,
        bool             shadow     = true,
        bool             serif      = false) {
        if (utf8_text.empty() || font_size <= 0.0f) return;
        UiDrawCommand cmd{};
        cmd.kind        = UiDrawCommand::Kind::Text;
        cmd.blend       = UiBlendMode::Alpha;
        cmd.rect        = UiRect{x, y, max_width, font_size};
        cmd.color_tl    = cmd.color_tr = cmd.color_bl = cmd.color_br = color;
        cmd.text        = std::string(utf8_text);
        cmd.font_size   = font_size;
        cmd.font_bold   = bold;
        cmd.font_serif  = serif;
        cmd.text_align  = align;
        cmd.max_width   = max_width;
        cmd.text_shadow = shadow;
        AttachClip(cmd);
        commands_.push_back(std::move(cmd));
    }

private:
    void AttachClip(UiDrawCommand& cmd) const {
        if (!clip_stack_.empty()) {
            cmd.has_clip  = true;
            cmd.clip_rect = clip_stack_.back();
        }
    }

    float                      viewport_w_ = 1920.0f;
    float                      viewport_h_ = 1080.0f;
    std::vector<UiDrawCommand> commands_{};
    std::vector<UiRect>        clip_stack_{};
};

// Pure helper utilities for asset relative path resolution (verified against manifest.json v4.1.0)
namespace ui_assets {

// v4.1 Circular Orb Layers (256x256 RGBA)
inline constexpr const char* kOrbBase                = "ui/orb_base.png";
inline constexpr const char* kOrbGlowReady           = "ui/orb_glow_ready.png";
inline constexpr const char* kOrbGlowYokai           = "ui/orb_glow_yokai.png";
inline constexpr const char* kOrbGlowUlt             = "ui/orb_glow_ult.png";
inline constexpr const char* kOrbDimMask             = "ui/orb_dim_mask.png";

// v4.1 Orb 4 Burst-Form Color-Coded Background & Radiant Aura (ZERO 5th orb!)
inline constexpr const char* kOrbUltBgBrute          = "ui/orb_ult_bg_brute.png";
inline constexpr const char* kOrbUltGlowBrute        = "ui/orb_ult_glow_brute.png";
inline constexpr const char* kOrbUltBgFeral          = "ui/orb_ult_bg_feral.png";
inline constexpr const char* kOrbUltGlowFeral        = "ui/orb_ult_glow_feral.png";
inline constexpr const char* kOrbUltBgPhantom        = "ui/orb_ult_bg_phantom.png";
inline constexpr const char* kOrbUltGlowPhantom      = "ui/orb_ult_glow_phantom.png";

// v4.1 Authentic Circular-Masked Nioh 2 Guardian Spirit Medallion Default (Ame-no-Mitori)
inline constexpr const char* kOrbIconGsAmeNoMitori   = "ui/orb_icon_gs_ame_no_mitori.png";

// Shrine Menu & Fixed 100%-Transparent Frame Sprites
inline constexpr const char* kHudSlotFrame           = "ui/hud_slot_frame.png";
inline constexpr const char* kHudSlotGlow            = "ui/hud_slot_glow.png";
inline constexpr const char* kBurstBrute             = "ui/burst_brute.png";
inline constexpr const char* kBurstFeral             = "ui/burst_feral.png";
inline constexpr const char* kBurstPhantom           = "ui/burst_phantom.png";
inline constexpr const char* kShrinePanelBg          = "ui/shrine_panel_bg.png";
inline constexpr const char* kShrineHeaderOrnament   = "ui/shrine_header_ornament.png";
inline constexpr const char* kIconFallbackYokai      = "ui/icon_fallback_yokai.png";
inline constexpr const char* kNativeYashiroCursor    = "ui/native/native_yashiro_cursor.png";

// Native 4K Xbox Gamepad Icons (17)
inline constexpr const char* kBtnXboxA               = "buttons/btn_xbox_a.png";
inline constexpr const char* kBtnXboxB               = "buttons/btn_xbox_b.png";
inline constexpr const char* kBtnXboxX               = "buttons/btn_xbox_x.png";
inline constexpr const char* kBtnXboxY               = "buttons/btn_xbox_y.png";
inline constexpr const char* kBtnXboxLt              = "buttons/btn_xbox_lt.png";
inline constexpr const char* kBtnXboxLb              = "buttons/btn_xbox_lb.png";
inline constexpr const char* kBtnXboxRt              = "buttons/btn_xbox_rt.png";
inline constexpr const char* kBtnXboxRb              = "buttons/btn_xbox_rb.png";
inline constexpr const char* kBtnXboxLs              = "buttons/btn_xbox_ls.png";
inline constexpr const char* kBtnXboxRs              = "buttons/btn_xbox_rs.png";
inline constexpr const char* kBtnXboxDpad            = "buttons/btn_xbox_dpad.png";

// Native 4K KBM / Mouse Icons (14, G1T 0x634C4ACD)
inline constexpr const char* kBtnKbmL                = "buttons/btn_kbm_l.png";
inline constexpr const char* kBtnKbmAlt              = "buttons/btn_kbm_alt.png";
inline constexpr const char* kBtnKbmF                = "buttons/btn_kbm_f.png";
inline constexpr const char* kBtnKbmE                = "buttons/btn_kbm_e.png";
inline constexpr const char* kBtnKbmQ                = "buttons/btn_kbm_q.png";
inline constexpr const char* kBtnKbmEsc              = "buttons/btn_kbm_esc.png";
inline constexpr const char* kBtnKbmEnter            = "buttons/btn_kbm_enter.png";
inline constexpr const char* kBtnKbmSpace            = "buttons/btn_kbm_space.png";
inline constexpr const char* kBtnKbmShift            = "buttons/btn_kbm_shift.png";
inline constexpr const char* kBtnKbmTab              = "buttons/btn_kbm_tab.png";
inline constexpr const char* kBtnKbmLmb              = "buttons/btn_kbm_lmb.png";
inline constexpr const char* kBtnKbmRmb              = "buttons/btn_kbm_rmb.png";
inline constexpr const char* kBtnKbmM4               = "buttons/btn_kbm_m4.png";
inline constexpr const char* kBtnKbmM5               = "buttons/btn_kbm_m5.png";

[[nodiscard]] std::string ResolveSoulCoreIconRelPath(uint32_t soul_core_id);
[[nodiscard]] std::string ResolveOrbSoulCoreIconRelPath(uint32_t soul_core_id);
[[nodiscard]] const char* ResolveOrbUltBgRelPath(BurstForm form) noexcept;
[[nodiscard]] const char* ResolveOrbUltGlowRelPath(BurstForm form) noexcept;
[[nodiscard]] std::string ResolveOrbGsIconRelPath(uint32_t gs_id, std::string_view badge_key);
[[nodiscard]] const char* ResolveBurstEmblemRelPath(BurstForm form) noexcept;
[[nodiscard]] std::string ResolveGsBadgeRelPath(std::string_view badge_key);
[[nodiscard]] std::string ResolveButtonIconRelPath(std::string_view icon_id_or_path, const char* fallback_rel);
[[nodiscard]] std::filesystem::path ResolveAssetDiskPath(
    const std::filesystem::path& assets_root,
    std::string_view             relative_path);

// Decodes a RGBA PNG file from disk via dynamic Windows Imaging Component (WIC).
// Returns false safely without throwing if WIC is unavailable or the file is missing/corrupt.
[[nodiscard]] bool DecodePngFileRgba(
    const std::filesystem::path& png_path,
    uint32_t&                    out_width,
    uint32_t&                    out_height,
    std::vector<uint8_t>&        out_rgba);

} // namespace ui_assets

using OverlayLogSinkFn = void (*)(const char* msg) noexcept;

// DX12 SwapChain + Direct CommandQueue overlay hook + safe Win32 WndProc mouse/key subclass.
// Zero static imports outside KERNEL32.dll (d3d12/dxgi/gdi32/user32/ole32 all resolved dynamically).
class Dx12OverlayHook {
public:
    Dx12OverlayHook();
    ~Dx12OverlayHook();

    Dx12OverlayHook(const Dx12OverlayHook&) = delete;
    Dx12OverlayHook& operator=(const Dx12OverlayHook&) = delete;

    // Starts the overlay hook lifecycle asynchronously (off DllMain/loader lock).
    // Safe to call when enabled == false (does nothing and leaves zero hooks installed).
    bool Initialize(
        UiSharedBridge*              bridge,
        const std::filesystem::path& assets_dir,
        OverlayLogSinkFn             log_sink = nullptr,
        bool                         enabled  = true);

    // Cleanly restores original WndProc, stops background worker, unhooks DX12/DXGI,
    // waits GPU fence, and releases all COM objects.
    // When from_dll_detach == true (called from DllMain DLL_PROCESS_DETACH), detaches
    // safely under OS Loader Lock without joining threads, locking mutexes, or calling COM Release.
    void Shutdown(bool from_dll_detach = false) noexcept;

    [[nodiscard]] bool IsHookInstalled() const noexcept;
    [[nodiscard]] bool IsOverlayActive() const noexcept;
    [[nodiscard]] bool IsWndProcInstalled() const noexcept;
    [[nodiscard]] uint64_t RenderedFrameCount() const noexcept;

    // Pure testable Win32 WndProc message router (used by subclassed HWND hook AND unit tests).
    // Returns true if the message was consumed by the overlay (caller returns 0 without chaining to game WndProc).
    [[nodiscard]] static bool ProcessOverlayWindowMessage(
        UiSharedBridge& bridge,
        uint32_t        msg,
        uintptr_t       wparam,
        intptr_t        lparam,
        float           view_w,
        float           view_h) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace yokai
