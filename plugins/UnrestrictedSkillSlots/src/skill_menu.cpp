#include "skill_menu.hpp"
#include "staff.hpp"
#include "aob_scanner.hpp"
#include "safetyhook.hpp"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <utility>

namespace uss {
namespace {

// Steam v3.0.2.0. Each site compares the command after the native context
// checks. Only the matching branch is added. The game still owns the
// stance, weapon, learned-skill checks, list data and equip operation.
struct Site {
    uint32_t compare;
    uint32_t match;
    std::array<uint8_t, 16> bytes;
};
constexpr Site kSamuraiDirectory{0x02160101, 0x02160127, {
    0x66, 0x44, 0x39, 0x67, 0x2C, 0x74, 0x1F, 0x48, 0x8B, 0x05, 0x31, 0xC5, 0x78, 0x02, 0x45, 0x03}};
constexpr Site kNinjaDirectory{0x0215F548, 0x0215F56E, {
    0x66, 0x44, 0x39, 0x67, 0x2C, 0x74, 0x1F, 0x48, 0x8B, 0x05, 0xEA, 0xD0, 0x78, 0x02, 0x45, 0x03}};
constexpr Site kSlotAvailability{0x020FC6FA, 0x020FC701, {
    0x66, 0x44, 0x39, 0x7F, 0x2C, 0x75, 0x14, 0x0F, 0xB7, 0x57, 0x18, 0x48, 0x8B, 0x0D, 0xC4, 0x89}};
constexpr Site kSlotCandidates{0x0210D0B8, 0x0210D0BE, {
    0x66, 0x39, 0x47, 0x2C, 0x75, 0x4A, 0x0F, 0xB7, 0x5F, 0x18, 0x48, 0x8B, 0x0D, 0x07, 0x80, 0xDA}};
constexpr Site kLoadoutCandidates{0x021872A8, 0x021872AF, {
    0x66, 0x44, 0x39, 0x67, 0x2C, 0x75, 0x4A, 0x0F, 0xB7, 0x5F, 0x18, 0x48, 0x8B, 0x0D, 0x16, 0xDE}};
constexpr size_t kCount = 1191;
constexpr size_t kStride = 196;
static_assert(kStride == katana22::Stride && kCount == katana22::Original.size());
std::array<SafetyHookMid, 8> g_menu_hooks;
std::atomic<bool> g_ready{false};
uintptr_t g_menu_base{};
MenuLog g_menu_log{};

struct DirectoryRow {
    uint32_t logical;
    uint32_t widget;
    std::byte padding[0x0C];
    float y;
    std::byte reserved[0x10];
    uint32_t group;
    uint16_t command;
    std::byte attributes[6];
    uint16_t skill;
    std::byte tail[10];
};
static_assert(sizeof(DirectoryRow) == 64 && offsetof(DirectoryRow, widget) == 4 &&
              offsetof(DirectoryRow, y) == 0x14 && offsetof(DirectoryRow, group) == 0x28 &&
              offsetof(DirectoryRow, command) == 0x2C && offsetof(DirectoryRow, skill) == 0x34);
constexpr uintptr_t kDirectoryRender = 0x021572A0;
constexpr std::array<uint8_t, 38> kRenderPrologue{
    0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x4C, 0x89, 0x68, 0x20,
    0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x68, 0xA1, 0x48, 0x81, 0xEC, 0xB0, 0x00, 0x00, 0x00, 0x45, 0x33, 0xFF};
struct DirectorySite {
    uint32_t rva;
    std::array<uint8_t, 16> bytes;
};
constexpr DirectorySite kDirectoryLayout{0x021572C6, {
    0x48, 0x8D, 0xB9, 0x90, 0x10, 0x00, 0x00, 0x48, 0x8B, 0xD9, 0x4C, 0x8D, 0x2D, 0x41, 0x30, 0xF4}};
constexpr DirectorySite kDirectoryScroll{0x021CDFE5, {
    0x48, 0x8B, 0xD9, 0x0F, 0x28, 0xF1, 0x48, 0x81, 0xC1, 0x60, 0x70, 0x00, 0x00, 0xE8, 0xAD, 0xCB}};
constexpr DirectorySite kDirectoryMouse{0x021C0A4B, {
    0x89, 0x73, 0x68, 0x89, 0x7B, 0x6C, 0x48, 0x89, 0x43, 0x70, 0x3B, 0xBB, 0x1C, 0x2F, 0x00, 0x00}};
constexpr DirectorySite kDirectoryMouseMiss{0x021C0919, {
    0xFF, 0xC7, 0x83, 0xFF, 0x28, 0x0F, 0x82, 0x0E, 0xFF, 0xFF, 0xFF, 0x44, 0x8B, 0x83, 0x40, 0x70}};
static_assert(kDirectoryRender + kRenderPrologue.size() == kDirectoryLayout.rva);

// Group 0x42 owns 40 row widgets. The native clear and mouse loops stop
// at 40, while the cursor and layout both walk the complete 64-byte rows.
// The empty ranges returned for indices >= 40 can resolve to the first
// matching instance. Never submit one, even for an offscreen logical row.
// Reserve the first two widgets for the native common commands, and one
// entirely offscreen widget for all rows outside the scrolling window.
constexpr uint32_t kWidgets = 40;
constexpr uint32_t kFixed = 2;
constexpr uint32_t kOffscreen = kWidgets - 1;
constexpr uint32_t kWindow = kOffscreen - kFixed;
constexpr uint32_t kGuardRows = 16;
static_assert(kWindow > 2 * kGuardRows);
using RenderDirectory = void(__fastcall*)(uintptr_t);
constinit thread_local bool g_repainting = false;

struct Directory {
    DirectoryRow* rows{};
    DirectoryRow* headers{};
    uint32_t size{};
    uint32_t selected{};
    uint32_t first{kFixed};
    bool native{};

    static uint32_t Widget(uint32_t row, uint32_t start) noexcept {
        if (row < kFixed) return row;
        if (row < start || row >= start + kWindow) return kOffscreen;
        return kFixed + (row - kFixed) % kWindow;
    }

    bool Read(uintptr_t menu) noexcept {
        if (!menu || !g_ready.load() || g_repainting ||
            *reinterpret_cast<const uint32_t*>(menu + 0x1810) != 0) return false;
        const auto begin = *reinterpret_cast<const uintptr_t*>(menu + 0x2F90);
        const auto end = *reinterpret_cast<const uintptr_t*>(menu + 0x2F98);
        const auto groups = *reinterpret_cast<const uintptr_t*>(menu + 0x2FA8);
        const auto limit = *reinterpret_cast<const uintptr_t*>(menu + 0x2FB0);
        if (!begin || end <= begin || (end - begin) % sizeof(DirectoryRow) ||
            !groups || limit <= groups || limit - groups != 6 * sizeof(DirectoryRow)) return false;
        const auto count = (end - begin) / sizeof(DirectoryRow);
        if (count <= kWidgets || count > 2 * kWidgets) return false;
        size = static_cast<uint32_t>(count);
        rows = reinterpret_cast<DirectoryRow*>(begin);
        headers = reinterpret_cast<DirectoryRow*>(groups);
        selected = *reinterpret_cast<const uint32_t*>(menu + 0x2F18);
        if (selected >= size) return false;
        for (uint32_t i = 0; i < 6; ++i) if (headers[i].group != i) return false;
        native = rows[size - 1].widget == size - 1;
        if (!native) {
            while (first < size && rows[first].widget == kOffscreen) ++first;
            if (first + kWindow > size) return false;
        }
        for (uint32_t i = 0; i < size; ++i) {
            if (rows[i].group > 5 || rows[i].widget != (native ? i : Widget(i, first))) return false;
        }
        return true;
    }

    bool Bind() noexcept {
        // Hysteresis leaves room for adjacent rows and avoids redrawing
        // on every keystroke. Jumping straight to either end also works.
        uint32_t start = first;
        if (selected < first + kGuardRows) {
            constexpr auto back = kWindow - 1 - kGuardRows;
            start = selected > back + kFixed ? selected - back : kFixed;
        } else if (selected >= first + kWindow - kGuardRows) {
            start = std::min(selected - kGuardRows, size - kWindow);
        }
        if (!native && start == first) return false;
        for (uint32_t i = 0; i < size; ++i) rows[i].widget = Widget(i, start);
        native = false;
        first = start;
        return true;
    }
};

void DirectoryLayout(SafetyHookContext& ctx) {
    Directory directory;
    if (!directory.Read(ctx.rcx)) return;
    if (directory.native && g_menu_log) {
        const auto* rows = directory.rows;
        g_menu_log("[Directory] count=%u selected=%u common group/cmd/skill=%u/%02X/%04X,%u/%02X/%04X",
                   directory.size, directory.selected, rows[0].group, rows[0].command, rows[0].skill,
                   rows[1].group, rows[1].command, rows[1].skill);
        // Snapshot the equipment on a menu rebuild, away from combat input.
        // Missing stance/command = FFFF, visible but unassigned = 0000.
        uint32_t skills[3][3]{};
        uint32_t combo[3][3]{};
        for (auto& stance : combo) for (auto& id : stance) id = 0xFFFF;
        for (auto& stance : skills) for (auto& id : stance) id = 0xFFFF;
        for (uint32_t i = 0; i < directory.size; ++i) {
            const auto& row = rows[i];
            if (row.group < 2 || row.group > 4) continue;
            auto& stance = skills[row.group - 2];
            if (row.command >= 37 && row.command <= 39)
                combo[row.group-2][row.command-37] = row.skill;
            if (row.command == 7) stance[0] = row.skill;
            if (row.command == 14) stance[1] = row.skill;
            if (row.command == 27) stance[2] = row.skill;
        }
        g_menu_log("[Slots] forward/guard-hold/sprint-hold high=%04X/%04X/%04X mid=%04X/%04X/%04X low=%04X/%04X/%04X",
                   skills[0][0], skills[0][1], skills[0][2], skills[1][0], skills[1][1], skills[1][2],
                   skills[2][0], skills[2][1], skills[2][2]);
        if (combo[0][0] != 0xFFFF || combo[1][0] != 0xFFFF || combo[2][0] != 0xFFFF)
            g_menu_log("[Senshin] high=%04X/%04X/%04X mid=%04X/%04X/%04X low=%04X/%04X/%04X",
                       combo[0][0], combo[0][1], combo[0][2], combo[1][0], combo[1][1], combo[1][2],
                       combo[2][0], combo[2][1], combo[2][2]);
    }
    directory.Bind();
}

void DirectoryScroll(SafetyHookContext& ctx) {
    Directory directory;
    if (!directory.Read(ctx.rcx)) return;
    const auto previous = directory.headers[0].y;
    if (!std::isfinite(previous) || !directory.Bind()) return;

    // The full layout populates labels/icons but also resets all group
    // positions. Restore the accumulated translation in the pending
    // layout pass. Its caller still sees only the real cursor movement.
    const auto fn_render_directory = reinterpret_cast<RenderDirectory>(g_menu_base + kDirectoryRender);
    g_repainting = true;
    fn_render_directory(ctx.rcx);
    g_repainting = false;
    auto delta = ctx.xmm1;
    delta.f32[0] += previous - directory.headers[0].y;
    ctx.xmm1 = delta;
}

void DirectoryMouse(SafetyHookContext& ctx) {
    if (ctx.rsi != 0x42 || ctx.rdi >= kWidgets) return;
    Directory directory;
    if (!directory.Read(ctx.rbx) || directory.native || ctx.rdi < kFixed) return;
    if (ctx.rdi == kOffscreen) {
        ctx.rip = g_menu_base + kDirectoryMouseMiss.rva;
        return;
    }
    // Both hover and click consume EDI. Only visible widgets are unique.
    ctx.rdi = directory.first + (ctx.rdi + kWindow - directory.first % kWindow) % kWindow;
}

bool Ground(uint16_t cmd) noexcept {
    switch (cmd) {
        case 3: case 5: case 6: case 7: case 14: case 17: case 21: case 24:
        case 26: case 27: case 35: case 36: case 40: case 44: case 49: return true;
        default: return false;
    }
}

bool Air(uint16_t cmd) noexcept {
    return cmd == 29 || cmd == 52 || cmd == 53 || cmd == 54;
}

// Mixed commands also contain counters. Only these nine active skills
// belong to v3's verified ground pool.
bool AdditionalGround(uint16_t cmd, uint16_t id) noexcept {
    if (cmd == 22) {
        return id == 0x877D || id == 0x59BF || id == 0x2A40 || id == 0xCA39 || id == 0xA78C;
    }
    return cmd == 45 && (id == 0x1C9C || id == 0x8490 || id == 0xAF4A || id == 0xB5C1);
}

bool ExtraMatch(uintptr_t address, uintptr_t index, uintptr_t command) noexcept {
    if (!g_ready.load() || !address || index >= katana22::PairRows) return false;
    const auto* row = reinterpret_cast<const uint8_t*>(address);
    const auto target = static_cast<uint16_t>(command);
    const auto source = *reinterpret_cast<const uint16_t*>(row + 0x2C);
    if (source == target || !(row[0xB8] & 1)) return false;
    // GetSkillData294ByIndex returns header + 8 + index * 196. Avoid
    // duplicating entries if paired with a legacy cloned table.
    const auto count = address - index * kStride - sizeof(uint32_t);
    const auto rows = *reinterpret_cast<const uint32_t*>(count);
    const auto expected_rows = katana22::ActiveRows();
    if (expected_rows == 0u || rows != expected_rows) return false;

    if (katana22::StaffEnabled() && index >= katana22::StaffBase()) {
        const size_t rel = index - katana22::StaffBase();
        const auto i = staff::Find(*reinterpret_cast<const uint16_t*>(row + 0x18));
        return Ground(target) && i < staff::RelRows.size()
            && staff::RelRows[i] == rel && staff::Verified(row, i);
    }
    if (row[0xAC] >= 16) return false;
    // Native per-stance commands 37..39 have no primary/secondary users.
    // Reuse weapon 0's Ground candidates only when Katana D12 mode is active (01 or 11).
    const bool chain = katana22::KatanaEnabled() && row[0xAC] == 0 &&
                       target >= 37 && target <= 39;
    if (index >= kCount) {
        return katana22::KatanaEnabled() && index < kCount + katana22::KatanaGround.size()
            && (Ground(target) || (chain && index == kCount))
            && katana22::KatanaRow(rows, index, row);
    }
    if (!katana22::OriginalRow(rows, index, row)) return false;
    if (chain) return source != 21 && source != 26 && Ground(source);
    if (Air(target)) return Air(source);
    if (!Ground(target) || source == 21 || source == 26) return false;
    return Ground(source) || AdditionalGround(source, *reinterpret_cast<const uint16_t*>(row + 0x18));
}

void SamuraiDirectory(SafetyHookContext& ctx) {
    if (ExtraMatch(ctx.rdi, ctx.r13, ctx.r12)) ctx.rip = g_menu_base + kSamuraiDirectory.match;
}

void NinjaDirectory(SafetyHookContext& ctx) {
    if (ctx.r13 < kCount && (ctx.r12 < 37 || ctx.r12 > 39) && ExtraMatch(ctx.rdi, ctx.r13, ctx.r12)) ctx.rip = g_menu_base + kNinjaDirectory.match;
}

void SlotAvailability(SafetyHookContext& ctx) {
    if (ExtraMatch(ctx.rdi, ctx.r14, ctx.r15)) ctx.rip = g_menu_base + kSlotAvailability.match;
}

void SlotCandidates(SafetyHookContext& ctx) {
    if (ExtraMatch(ctx.rdi, ctx.r13, ctx.rax)) ctx.rip = g_menu_base + kSlotCandidates.match;
}

void LoadoutCandidates(SafetyHookContext& ctx) {
    if (ExtraMatch(ctx.rdi, ctx.r15, ctx.r12)) ctx.rip = g_menu_base + kLoadoutCandidates.match;
}

bool CheckMenuText(std::span<const uint8_t> text, uint32_t rva) {
    if (kDirectoryRender < rva || kDirectoryLayout.rva - rva > text.size() ||
        std::memcmp(text.data() + (kDirectoryRender - rva), kRenderPrologue.data(),
                    kRenderPrologue.size()) != 0) return false;
    for (const auto* site : {&kDirectoryLayout, &kDirectoryScroll, &kDirectoryMouse, &kDirectoryMouseMiss}) {
        const auto scan = ScanAobInBuffer(text, rva, site->bytes);
        if (!scan.unique() || scan.first_rva() != site->rva) return false;
    }
    for (const Site* site : {&kSamuraiDirectory, &kNinjaDirectory, &kSlotAvailability, &kSlotCandidates, &kLoadoutCandidates}) {
        const auto scan = ScanAobInBuffer(text, rva, site->bytes);
        if (!scan.unique() || scan.first_rva() != site->compare) return false;
    }
    return true;
}

} // namespace

bool InstallSkillMenu(const ModuleSectionInfo& mod, MenuLog log) {
    if (g_ready.load()) return true;
    if (!mod.module_base || !IsRvaWithinModule(mod, mod.text_rva, mod.text_size)) return false;
    const auto* text = reinterpret_cast<const uint8_t*>(mod.module_base + mod.text_rva);
    if (!CheckMenuText({text, mod.text_size}, mod.text_rva)) return false;

    // Local handles roll back on partial failure, and callbacks stay dormant.
    const auto site0 = mod.module_base + kSamuraiDirectory.compare;
    auto hook0 = safetyhook::MidHook::create(site0, &SamuraiDirectory);
    if (!hook0) return false;
    const auto site1 = mod.module_base + kNinjaDirectory.compare;
    auto hook1 = safetyhook::MidHook::create(site1, &NinjaDirectory);
    if (!hook1) return false;
    const auto site2 = mod.module_base + kSlotAvailability.compare;
    auto hook2 = safetyhook::MidHook::create(site2, &SlotAvailability);
    if (!hook2) return false;
    const auto site3 = mod.module_base + kSlotCandidates.compare;
    auto hook3 = safetyhook::MidHook::create(site3, &SlotCandidates);
    if (!hook3) return false;
    const auto site4 = mod.module_base + kLoadoutCandidates.compare;
    auto hook4 = safetyhook::MidHook::create(site4, &LoadoutCandidates);
    if (!hook4) return false;
    const auto site5 = mod.module_base + kDirectoryLayout.rva;
    auto hook5 = safetyhook::MidHook::create(site5, &DirectoryLayout);
    if (!hook5) return false;
    const auto site6 = mod.module_base + kDirectoryScroll.rva;
    auto hook6 = safetyhook::MidHook::create(site6, &DirectoryScroll);
    if (!hook6) return false;
    const auto site7 = mod.module_base + kDirectoryMouse.rva;
    auto hook7 = safetyhook::MidHook::create(site7, &DirectoryMouse);
    if (!hook7) return false;
    g_menu_base = mod.module_base;
    g_menu_log = log;
    g_menu_hooks[0] = std::move(*hook0);
    g_menu_hooks[1] = std::move(*hook1);
    g_menu_hooks[2] = std::move(*hook2);
    g_menu_hooks[3] = std::move(*hook3);
    g_menu_hooks[4] = std::move(*hook4);
    g_menu_hooks[5] = std::move(*hook5);
    g_menu_hooks[6] = std::move(*hook6);
    g_menu_hooks[7] = std::move(*hook7);
    g_ready.store(true);
    return true;
}

void ResetSkillMenu() noexcept {
    g_ready.store(false);
    katana22::Reset();
    for (auto& hook : g_menu_hooks) hook.reset();
}

} // namespace uss
