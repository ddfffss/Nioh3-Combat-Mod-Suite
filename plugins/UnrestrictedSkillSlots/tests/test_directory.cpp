// The samurai directory has more entries than the native widget pool.
// Exercise the same three callbacks used by the DLL, with a stub layout.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "skill_menu.cpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>

namespace uss {
namespace {
struct DirectoryFixture {
    alignas(8) std::array<std::byte, 0x3000> menu{};
    std::array<DirectoryRow, 80> rows{};
    std::array<DirectoryRow, 6> headers{};
    std::array<uint32_t, 40> labels{};
    unsigned renders{};

    template<class T> T& field(size_t offset) {
        return *reinterpret_cast<T*>(menu.data() + offset);
    }
    void assign(uint32_t size) {
        field<uintptr_t>(0x2F90) = reinterpret_cast<uintptr_t>(rows.data());
        field<uintptr_t>(0x2F98) = field<uintptr_t>(0x2F90) + size * sizeof(DirectoryRow);
        field<uintptr_t>(0x2FA8) = reinterpret_cast<uintptr_t>(headers.data());
        field<uintptr_t>(0x2FB0) = field<uintptr_t>(0x2FA8) + sizeof(headers);
        field<uint32_t>(0x2F18) = 0;
        for (uint32_t i = 0; i < size; ++i) {
            rows[i].widget = i;
            rows[i].group = i < 6 ? 0u : (i < 51 ? 2 + (i - 6) / 15 : 5u);
            rows[i].command = static_cast<uint16_t>(i + 1);
            rows[i].skill = static_cast<uint16_t>(100 + i);
        }
        for (uint32_t i = 0; i < headers.size(); ++i) headers[i].group = i;
    }
};
DirectoryFixture fixture;
void __fastcall Repaint(uintptr_t menu) {
    auto& f = fixture;
    assert(menu == reinterpret_cast<uintptr_t>(f.menu.data()));
    SafetyHookContext nested{};
    nested.rcx = menu;
    DirectoryLayout(nested);
    ++f.renders;
    f.labels.fill(UINT32_MAX);
    const auto size = (f.field<uintptr_t>(0x2F98) - f.field<uintptr_t>(0x2F90)) / 64;
    for (auto& h : f.headers) h.y = 600.0f - h.group * 75.0f;
    for (uint32_t i = 0; i < size; ++i) {
        auto& row = f.rows[i];
        row.y = 550.0f - i * 45.0f;
        assert(row.widget < 40);
        if (row.widget != 39 || size <= 40) assert(f.labels[row.widget] == UINT32_MAX);
        f.labels[row.widget] = i;
    }
}

void Exercise(uint32_t size) {
    auto& f = fixture;
    f.assign(size);
    const auto menu = reinterpret_cast<uintptr_t>(f.menu.data());
    Repaint(menu);
    const auto before = f.renders;
    const auto step = [&](uint32_t index, float offset) {
        f.field<uint32_t>(0x2F18) = index;
        SafetyHookContext move{};
        move.rcx = menu;
        move.xmm1.f32[0] = offset;
        const float expected = f.headers[0].y + offset;
        DirectoryScroll(move);
        for (auto& h : f.headers) h.y += move.xmm1.f32[0];
        for (auto& r : f.rows) r.y += move.xmm1.f32[0];
        assert(f.headers[0].y == expected);
        assert(f.field<uint32_t>(0x2F18) == index);
        for (uint32_t i = 0; i < size; ++i) {
            const auto& row = f.rows[i];
            assert(row.command == i + 1 && row.skill == 100 + i);
            assert(row.y == expected - 50.0f - i * 45.0f);
            if (i < 2 || (i + 15 >= index && i <= index + 15)) {
                assert(row.widget < 40 && f.labels[row.widget] == i);
            }
            if (size > 40 && row.widget == 39) continue;
            SafetyHookContext hit{};
            hit.rbx = menu;
            hit.rsi = 0x42;
            hit.rdi = row.widget;
            DirectoryMouse(hit);
            assert(hit.rdi == i);
            assert(hit.rip == 0);
        }
        if (size > 40) {
            SafetyHookContext hit{};
            hit.rbx = menu;
            hit.rsi = 0x42;
            hit.rdi = 39;
            DirectoryMouse(hit);
            assert(hit.rip == g_menu_base + kDirectoryMouseMiss.rva);
        }
    };
    for (uint32_t i = 0; i < size; ++i) step(i, 45.0f);
    for (uint32_t i = size; i > 0; --i) step(i - 1, -45.0f);
    step(size - 1, 1200.0f);
    step(size - 1, 0.0f);
    f.field<uint32_t>(0x2F18) = 0;
    Repaint(menu);
    assert(f.rows[0].widget == 0 && f.labels[0] == 0);
    step(size - 1, 450.0f);
    step(0, -450.0f);
    if (size <= 40) assert(f.renders == before + 1);
    else assert(f.renders > before + 1);
}
} // namespace

void CheckDirectory() {
    g_menu_base = reinterpret_cast<uintptr_t>(Repaint) - kDirectoryRender;
    g_ready.store(true);
    auto& f = fixture;
    f.assign(55);
    f.rows[0].command = 15;
    f.rows[0].skill = 0xF844;
    f.rows[1].command = 20;
    SafetyHookContext initial{};
    initial.rcx = reinterpret_cast<uintptr_t>(f.menu.data());
    DirectoryLayout(initial);
    // Empty native ranges can fall back to the first instance. Reproduce
    // the lost common row even with the cursor still at the top.
    for (uint32_t i = 0; i < 55; ++i) {
        const auto id = f.rows[i].widget;
        f.labels[id < 40 ? id : 0] = i;
    }
    if (f.labels[0] != 0) {
        std::fprintf(stderr, "Execution widget overwritten by row %u on first draw\n", f.labels[0]);
        std::exit(1);
    }
    for (const auto size : {55u, 39u, 40u, 41u, 54u, 56u, 64u, 79u, 80u}) Exercise(size);
    f.assign(55);
    f.field<uint32_t>(0x2F18) = 50;
    SafetyHookContext ctx{};
    ctx.rcx = reinterpret_cast<uintptr_t>(f.menu.data());
    const auto before = f.renders;
    f.field<uint32_t>(0x1810) = 1;
    DirectoryScroll(ctx);
    f.field<uint32_t>(0x1810) = 0;
    f.rows[3].widget = 2;
    DirectoryScroll(ctx);
    assert(f.renders == before && f.rows[0].widget == 0);
    f.assign(55);
    f.field<uint32_t>(0x2F18) = 54;
    DirectoryLayout(ctx);
    assert(f.rows[54].widget == 17 && f.rows[17].widget == 39);
    ctx.rbx = ctx.rcx;
    ctx.rdi = 17;
    ctx.rsi = 0x47;
    DirectoryMouse(ctx);
    assert(ctx.rdi == 17);
    ctx.rsi = 0x42;
    DirectoryMouse(ctx);
    assert(ctx.rdi == 54);
    assert(f.renders == before);
    f.field<uint32_t>(0x2F18) = 55;
    DirectoryScroll(ctx);
    assert(f.renders == before);
    f.field<uint32_t>(0x2F18) = 0;
    DirectoryLayout(ctx);
    assert(f.rows[54].widget == 39 && f.rows[17].widget == 17);
    std::puts("Directory OK: protected common slots, 9 sizes, wraps, redraw, mouse and offscreen filtering");
}
} // namespace uss

int main() { uss::CheckDirectory(); }
