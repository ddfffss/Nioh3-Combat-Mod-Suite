#include "skill_scroll.hpp"
#include "aob_scanner.hpp"
#include "safetyhook.hpp"

#include <atomic>
#include <utility>

namespace uss {
namespace {

using scroll::kRows;
using scroll::Row;
using scroll::HighlightView;

struct Anchor {
    uint32_t rva;
    std::array<uint8_t, 24> bytes;
};

// Steam v3.0.2.0. Candidate list vector elements are 6 bytes (scroll::Row).
// Register contracts verified against DLC2_v301/runtime_code/text.bin.
constexpr Anchor kHighlight{0x021D2CBF, {
    0x4C, 0x8D, 0xB1, 0x90, 0x10, 0x00, 0x00, 0x41, 0x8B, 0xFD, 0x4C, 0x8D,
    0x3D, 0xC8, 0x77, 0xEC, 0xFF, 0x4C, 0x8D, 0x25, 0x91, 0x76, 0xEC, 0xFF}};
constexpr Anchor kRender{0x021870B7, {
    0x49, 0x89, 0x56, 0x08, 0x4C, 0x8B, 0xE9, 0x49, 0x8B, 0xCE, 0x44, 0x89,
    0x44, 0x24, 0x78, 0x89, 0x5D, 0x94, 0x88, 0x5D, 0x98, 0x49, 0x3B, 0x56}};
constexpr Anchor kCursor{0x021881DF, {
    0x48, 0x3B, 0xDA, 0x0F, 0x82, 0x70, 0xF1, 0xFF, 0xFF, 0x4D, 0x2B, 0xC1,
    0x48, 0xB8, 0xAB, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x2A, 0x49, 0xF7}};
constexpr Anchor kAlternate{0x0210DED2, {
    0x4C, 0x3B, 0xDA, 0x0F, 0x82, 0x97, 0xF2, 0xFF, 0xFF, 0x4D, 0x2B, 0xC2,
    0x48, 0x8B, 0xC3, 0x49, 0xF7, 0xE8, 0x48, 0x8B, 0xC2, 0x48, 0xC1, 0xE8}};
constexpr Anchor kMouse{0x021C0AAA, {
    0x48, 0x8B, 0x8B, 0xF8, 0x2E, 0x00, 0x00, 0x8B, 0xD7, 0x48, 0x8B, 0x01,
    0xFF, 0x50, 0x78, 0x48, 0x8B, 0x8B, 0xF8, 0x2E, 0x00, 0x00, 0x48, 0x8B}};
constexpr Anchor kBuildRows{0x02187070, {
    0x48, 0x89, 0x5C, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55,
    0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC, 0x24, 0xE0, 0xEB, 0xFF, 0xFF}};
constexpr Anchor kDrawRows{0x0218731C, {
    0x45, 0x33, 0xE4, 0x4D, 0x8D, 0xBD, 0x90, 0x10, 0x00, 0x00, 0x4D, 0x8B,
    0x46, 0x08, 0x48, 0xB8, 0xAB, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x2A}};

SafetyHookMid g_render_hook, g_cursor_hook, g_alternate_hook, g_mouse_hook, g_highlight_hook;
std::atomic<bool> g_installed{false};
uintptr_t g_base{};

enum class Phase { Idle, Requested, Drawing, Complete };
struct MenuState {
    scroll::Window window;
    HighlightView view;
    Phase phase;
};
// A single synchronous native call uses this mirror. It holds no references to
// game-owned row storage. Menu/pool addresses in Window are identity keys only.
constinit thread_local MenuState state{};

constexpr uintptr_t kBegin = offsetof(HighlightView, begin);
constexpr uintptr_t kEnd = offsetof(HighlightView, end);
constexpr uintptr_t kSelected = offsetof(HighlightView, selected);

uintptr_t ReadPointer(uintptr_t menu, uintptr_t offset) noexcept {
    return *reinterpret_cast<const uintptr_t*>(menu + offset);
}

// The game's normal entry populates its vector and paints the first page.
// For our redraw only, reuse the prepared frame and enter the draw loop before
// the vector can be cleared or the unlock filter can run a second time.
// v3.0.1.0 at 0x02185B8B: RCX = menu (mov r13, rcx is at +4), R14 = menu + 0x2FC0.
void ScrollRender(SafetyHookContext& ctx) {
    if (state.phase != Phase::Requested || ctx.rcx != state.window.owner ||
        ctx.r14 != ctx.rcx + kBegin) return;

    state.phase = Phase::Drawing;
    ctx.r13 = ctx.rcx;
    ctx.r14 = reinterpret_cast<uintptr_t>(&state.view.begin);
    ctx.rip = g_base + kDrawRows.rva;
}

// v3.0.1.0 at 0x02186CB3: RBX = loop_idx, RDX = count, R9 = begin, R8 = end,
// R13 = menu, R14 = &begin.
void ScrollPreserveCursor(SafetyHookContext& ctx) {
    if (ctx.rbx != kRows) return;
    if (state.phase == Phase::Drawing && ctx.r13 == state.window.owner &&
        ctx.r14 == reinterpret_cast<uintptr_t>(&state.view.begin)) {
        // This is the last comparison of the ten-item redraw. Native code next
        // computes (r8-r9)/6 for cursor initialization. A redraw has no new
        // items, so it must not reset that cursor to a ten-item range.
        ctx.r8 = ctx.r9;
        state.phase = Phase::Complete;
        return;
    }
    if (g_installed.load() && state.phase == Phase::Idle &&
        ctx.r14 == ctx.r13 + kBegin && ctx.rdx > kRows) {
        // On first open, trim only the paint loop, not the cursor's full count.
        state.window = {};
        ctx.rdx = kRows;
    }
}

// v3.0.1.0 at 0x0210C9A6: R11 = loop_idx, RDX = count, RSI = menu, R15 = &begin.
void ScrollAlternateLimit(SafetyHookContext& ctx) {
    if (!g_installed.load() || state.phase != Phase::Idle || ctx.r11 != kRows || ctx.rdx <= kRows ||
        ctx.r15 != ctx.rsi + kBegin) return;
    // The alternate builder uses R8/R10 for the real count after this compare.
    state.window = {};
    ctx.rdx = kRows;
}

// v3.0.1.0 at 0x021D1793: RCX = RBX = menu, RDX = count ((end - begin) / 6).
void ScrollHighlight(SafetyHookContext& ctx) {
    if (!g_installed.load() || state.phase != Phase::Idle || !ctx.rcx ||
        ctx.rcx != ctx.rbx || ctx.rdx > 0x10000u) return;

    const auto menu = ctx.rcx;
    const auto begin = ReadPointer(menu, kBegin);
    const auto end = ReadPointer(menu, kEnd);
    const auto selected = *reinterpret_cast<const uint32_t*>(menu + kSelected);
    const auto count = static_cast<uint32_t>(ctx.rdx);
    if (end < begin || end - begin != count * sizeof(Row) ||
        !state.window.Project(menu, begin, count, selected)) return;

    const auto* rows = reinterpret_cast<const Row*>(begin) + state.window.first;
    state.view.Set(std::span<const Row, kRows>(rows, kRows), selected - state.window.first);

    // All five paths (two open, directional input, wheel, mouse) converge here.
    // Redraw even when the owner and row addresses are unchanged. The native
    // menu reuses its vector when switching slots, variants or loadouts.
    using RenderFn = void(__fastcall*)(uintptr_t, int, int, uint16_t);
    const auto fn_render_skill_rows = reinterpret_cast<RenderFn>(g_base + kBuildRows.rva);
    state.phase = Phase::Requested;
    fn_render_skill_rows(menu, 0, 0, 0);
    const bool drawn = state.phase == Phase::Complete;
    state.phase = Phase::Idle;
    if (!drawn) {
        state.window = {};
        return;
    }
    // Highlight reads only [RBX+2F28/2FC0/2FC8]; RCX still owns the live UI.
    // The original function restores the saved RBX before returning.
    ctx.rbx = reinterpret_cast<uintptr_t>(&state.view);
}

void ScrollMouse(SafetyHookContext& ctx) {
    if (!g_installed.load() || state.phase != Phase::Idle || !ctx.rbx ||
        state.window.owner != ctx.rbx || ctx.rdi >= kRows) return;
    const auto begin = ReadPointer(ctx.rbx, kBegin);
    const auto end = ReadPointer(ctx.rbx, kEnd);
    if (end < begin || end - begin != state.window.count * sizeof(Row)) return;
    // Physical hover and hit-test caches have already been set. Only the
    // index passed to the native cursor setter should become absolute.
    ctx.rdi = state.window.MouseIndex(ctx.rbx, begin, state.window.count,
                                      static_cast<uint32_t>(ctx.rdi));
}

} // namespace

bool scroll::CheckText(std::span<const uint8_t> text, uint32_t text_rva) {
    for (const auto* anchor : {&kHighlight, &kRender, &kCursor, &kAlternate, &kMouse, &kBuildRows, &kDrawRows}) {
        const auto scan = ScanAobInBuffer(text, text_rva, anchor->bytes);
        if (!scan.unique() || scan.first_rva() != anchor->rva) return false;
    }
    return true;
}

bool InstallSkillScroll(const ModuleSectionInfo& mod) {
    if (g_installed.load()) return true;
    if (!mod.module_base || !IsRvaWithinModule(mod, mod.text_rva, mod.text_size)) return false;
    const auto* text = reinterpret_cast<const uint8_t*>(mod.module_base + mod.text_rva);
    if (!scroll::CheckText({text, mod.text_size}, mod.text_rva)) return false;

    const auto render = mod.module_base + kRender.rva;
    const auto cursor = mod.module_base + kCursor.rva;
    const auto alternate = mod.module_base + kAlternate.rva;
    const auto mouse = mod.module_base + kMouse.rva;
    const auto highlight = mod.module_base + kHighlight.rva;
    // Local handles roll back on every partial failure. Callbacks remain
    // inactive until all five handles have been transferred successfully.
    auto render_hook = safetyhook::MidHook::create(render, &ScrollRender);
    if (!render_hook) return false;
    auto cursor_hook = safetyhook::MidHook::create(cursor, &ScrollPreserveCursor);
    if (!cursor_hook) return false;
    auto alternate_hook = safetyhook::MidHook::create(alternate, &ScrollAlternateLimit);
    if (!alternate_hook) return false;
    auto mouse_hook = safetyhook::MidHook::create(mouse, &ScrollMouse);
    if (!mouse_hook) return false;
    auto highlight_hook = safetyhook::MidHook::create(highlight, &ScrollHighlight);
    if (!highlight_hook) return false;

    g_base = mod.module_base;
    g_render_hook = std::move(*render_hook);
    g_cursor_hook = std::move(*cursor_hook);
    g_alternate_hook = std::move(*alternate_hook);
    g_mouse_hook = std::move(*mouse_hook);
    g_highlight_hook = std::move(*highlight_hook);
    g_installed.store(true);
    return true;
}

void ResetSkillScroll() noexcept {
    g_installed.store(false);
    g_highlight_hook.reset();
    g_mouse_hook.reset();
    g_alternate_hook.reset();
    g_cursor_hook.reset();
    g_render_hook.reset();
}

} // namespace uss
