// Test the same callbacks against real v3.0.1.0 03[351] rows and independently built
// per-skill command masks across ALL 4 pairing modes (00, 01, 10, 11) + invalid,
// without loading the game.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "skill_menu.cpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <io.h>

namespace uss {
void CheckMenu(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    assert(input && input.tellg() > 0);
    const auto size = static_cast<std::streamsize>(input.tellg());
    std::vector<uint8_t> text(static_cast<size_t>(size));
    input.seekg(0);
    assert(input.read(reinterpret_cast<char*>(text.data()), size));
    assert(CheckMenuText(text, 0x1000));
    for (const auto rva : {kDirectoryLayout.rva, kDirectoryScroll.rva, kDirectoryMouse.rva,
                           static_cast<uint32_t>(kDirectoryRender)}) {
        text[rva - 0x1000] ^= 1;
        assert(!CheckMenuText(text, 0x1000));
        text[rva - 0x1000] ^= 1;
    }
    assert(!CheckMenuText(text, 0x1001));
    text[kSlotCandidates.compare - 0x1000] ^= 1;
    assert(!CheckMenuText(text, 0x1000));
    std::puts("Eight unique v3.0.1.0 skill menu sites and the directory renderer verified");
}

void CheckMapping() {
    _setmode(_fileno(stdin), _O_BINARY);
    std::vector<uint8_t> table(8 + kCount * kStride);
    assert(std::fread(table.data(), 1, table.size(), stdin) == table.size());
    std::vector<uint64_t> masks(kCount);
    assert(std::fread(masks.data(), sizeof(uint64_t), kCount, stdin) == kCount);
    auto* count = reinterpret_cast<uint32_t*>(table.data() + 4);
    assert(*count == kCount);
    katana22::SetMode(katana22::Mode::kVanillaOnly);
    g_ready.store(true);
    for (size_t i = 0; i < kCount; ++i) {
        const auto address = reinterpret_cast<uintptr_t>(table.data() + 8 + i * kStride);
        const auto native = *reinterpret_cast<const uint16_t*>(address + 0x2C);
        for (uintptr_t cmd = 1; cmd < 64; ++cmd) {
            const bool add = cmd != native && ((masks[i] >> cmd) & 1);
            SafetyHookContext ctx{};
            ctx.rdi = address;
            const auto test = [&](auto fn, const Site& site) {
                ctx.rip = 0;
                fn(ctx);
                assert(ctx.rip == (add ? site.match : 0));
                assert(ctx.rdi == address);
            };
            ctx.r13 = i; ctx.r12 = cmd;
            test(SamuraiDirectory, kSamuraiDirectory);
            ctx.r13 = i; ctx.r12 = cmd;
            test(NinjaDirectory, kNinjaDirectory);
            ctx.r14 = i; ctx.r15 = cmd;
            test(SlotAvailability, kSlotAvailability);
            ctx.r13 = i; ctx.rax = cmd;
            test(SlotCandidates, kSlotCandidates);
            ctx.r15 = i; ctx.r12 = cmd;
            test(LoadoutCandidates, kLoadoutCandidates);
            if (add) {
                // Single-bit mutation of skill_id must reject row
                table[8 + i * kStride + 0x18] ^= 1;
                assert(!ExtraMatch(address, i, cmd));
                table[8 + i * kStride + 0x18] ^= 1;
                *count = 3052;
                assert(!ExtraMatch(address, i, cmd));
                *count = kCount;
                g_ready.store(false);
                assert(!ExtraMatch(address, i, cmd));
                g_ready.store(true);
            }
        }
    }
    // Explicit Spear row 43 (0xA6E1 Flying Monkey, van_cmd=35): verify all 14 extra ground cmds
    // (including forward-dodge slot 7) match, native 35 does not need extra match, air/Senshin excluded.
    const auto fm_addr = reinterpret_cast<uintptr_t>(table.data() + 8 + 43 * kStride);
    assert(*reinterpret_cast<const uint16_t*>(fm_addr + 0x18) == 0xA6E1u);
    assert(*reinterpret_cast<const uint16_t*>(fm_addr + 0x2C) == 35u);
    assert(table[8 + 43 * kStride + 0xAC] == 4u);
    assert(ExtraMatch(fm_addr, 43, 7));   // forward-dodge after attack
    assert(!ExtraMatch(fm_addr, 43, 35)); // native slot handled by game natively
    assert(ExtraMatch(fm_addr, 43, 40));  // LB+X
    assert(ExtraMatch(fm_addr, 43, 49));  // LB+Y
    assert(!ExtraMatch(fm_addr, 43, 37)); // Senshin excluded on Spear
    assert(!ExtraMatch(fm_addr, 43, 29)); // Air excluded on ground skill
    katana22::Reset();
    std::puts("Five menu callbacks matched all 1191 rows x 63 commands (incl. Spear 0xA6E1 Flying Monkey)");
}

void TestMode(const char* mode_arg) {
    katana22::Mode expected = katana22::Mode::kInvalid;
    if (std::strcmp(mode_arg, "00") == 0) expected = katana22::Mode::kVanillaOnly;
    else if (std::strcmp(mode_arg, "01") == 0) expected = katana22::Mode::kKatanaOnly;
    else if (std::strcmp(mode_arg, "10") == 0) expected = katana22::Mode::kStaffOnly;
    else if (std::strcmp(mode_arg, "11") == 0) expected = katana22::Mode::kBoth;
    else if (std::strcmp(mode_arg, "invalid") == 0) expected = katana22::Mode::kInvalid;
    else std::exit(2);

    const auto detected = katana22::SelectMode(std::filesystem::current_path() / L"plugins");
    assert(detected == expected);
    const bool valid = (expected != katana22::Mode::kInvalid);
    const bool has_katana = (expected == katana22::Mode::kKatanaOnly || expected == katana22::Mode::kBoth);
    const bool has_staff  = (expected == katana22::Mode::kStaffOnly  || expected == katana22::Mode::kBoth);
    assert(katana22::IsValid() == valid);
    assert(katana22::KatanaEnabled() == has_katana);
    assert(katana22::StaffEnabled() == has_staff);

    _setmode(_fileno(stdin), _O_BINARY);
    uint32_t hdr[2]{};
    assert(std::fread(hdr, sizeof(uint32_t), 2, stdin) == 2);
    assert(hdr[0] == 0x20042200u);
    const size_t n = hdr[1];
    assert(n > 0 && n <= katana22::PairRows);
    if (valid) assert(n == katana22::ActiveRows());

    std::vector<uint8_t> table(8 + n * kStride);
    std::memcpy(table.data(), hdr, 8);
    assert(std::fread(table.data() + 8, 1, n * kStride, stdin) == n * kStride);
    std::vector<uint64_t> masks(n);
    assert(std::fread(masks.data(), sizeof(uint64_t), n, stdin) == n);
    std::vector<uint64_t> observed(n, 0);

    auto* count = reinterpret_cast<uint32_t*>(table.data() + 4);
    assert(*count == n);
    g_ready.store(true);

    for (size_t i = 0; i < n; ++i) {
        const auto address = reinterpret_cast<uintptr_t>(table.data() + 8 + i * kStride);
        const auto native = *reinterpret_cast<const uint16_t*>(address + 0x2C);
        for (uintptr_t cmd = 1; cmd < 64; ++cmd) {
            const bool add = valid && cmd != native && ((masks[i] >> cmd) & 1);
            if (cmd == native) observed[i] |= uint64_t{1} << cmd;
            SafetyHookContext ctx{};
            ctx.rdi = address;
            const auto test = [&](auto fn, const Site& site) {
                ctx.rip = 0;
                fn(ctx);
                if (ctx.rip == site.match) observed[i] |= uint64_t{1} << cmd;
                const bool extra = add && ((i < kCount && (cmd < 37 || cmd > 39)) || &site != &kNinjaDirectory);
                assert(ctx.rip == (extra ? site.match : 0));
                assert(ctx.rdi == address);
            };
            ctx.r13 = i; ctx.r12 = cmd;
            test(SamuraiDirectory, kSamuraiDirectory);
            ctx.r13 = i; ctx.r12 = cmd;
            test(NinjaDirectory, kNinjaDirectory);
            ctx.r14 = i; ctx.r15 = cmd;
            test(SlotAvailability, kSlotAvailability);
            ctx.r13 = i; ctx.rax = cmd;
            test(SlotCandidates, kSlotCandidates);
            ctx.r15 = i; ctx.r12 = cmd;
            test(LoadoutCandidates, kLoadoutCandidates);
            if (add) {
                const auto offset = 8 + i * kStride + 0x18;
                table[offset] ^= 1;
                assert(!ExtraMatch(address, i, cmd));
                table[offset] ^= 1;
                if (i >= kCount) {
                    table[offset + 1] ^= 1;
                    assert(!ExtraMatch(address, i, cmd));
                    table[offset + 1] ^= 1;
                    table[offset + 0x95] ^= 1;
                    assert(!ExtraMatch(address, i, cmd));
                    table[offset + 0x95] ^= 1;
                }
                for (uint32_t bad_count : {1191u, 1193u, 1214u, 1216u, 3052u}) {
                    if (bad_count == n) continue;
                    *count = bad_count;
                    assert(!ExtraMatch(address, i, cmd));
                }
                *count = static_cast<uint32_t>(n);
                g_ready.store(false);
                assert(!ExtraMatch(address, i, cmd));
                g_ready.store(true);
            }
        }
    }

    // Verify Senshin 37..39 strictly gated on KatanaEnabled()
    constexpr uint64_t kSenshinBits = (uint64_t{1} << 37) | (uint64_t{1} << 38) | (uint64_t{1} << 39);
    for (size_t i = 0; i < n; ++i) {
        if (!has_katana) {
            assert((observed[i] & kSenshinBits) == 0);
        }
    }

    // Verify all 23 staff rows (196-byte 1-bit flip + every pair swap + mystic/upgrade/native exclusions)
    if (has_staff) {
        const size_t base = katana22::StaffBase();
        assert(base + katana22::StaffAll.size() == n);
        for (size_t rel = 0; rel < katana22::StaffAll.size(); ++rel) {
            const size_t i = base + rel;
            auto* bytes = table.data() + 8 + i * kStride;
            const auto address = reinterpret_cast<uintptr_t>(bytes);
            for (size_t j = 0; j < kStride; ++j) {
                bytes[j] ^= 1;
                assert(!ExtraMatch(address, i, 3));
                bytes[j] ^= 1;
            }
            for (size_t other_rel = 0; other_rel < katana22::StaffAll.size(); ++other_rel) {
                if (rel == other_rel) continue;
                auto* other = table.data() + 8 + (base + other_rel) * kStride;
                std::swap_ranges(bytes, bytes + kStride, other);
                assert(!ExtraMatch(address, i, 3));
                std::swap_ranges(bytes, bytes + kStride, other);
            }
            const bool is_ground15 = (rel != 4 && rel != 5 && (rel < 13 || (rel >= 16 && rel < 20)));
            assert(ExtraMatch(address, i, 3) == is_ground15);
            if (rel >= 21) {
                const auto cmd = (rel == 21) ? 22u : 18u;
                assert(*reinterpret_cast<const uint32_t*>(address + 0x18) == (rel == 21 ? 0xF1B4u : 0xF1B5u));
                assert(observed[i] == (uint64_t{1} << cmd) && observed[i] == masks[i]);
            }
            if (rel == 4 || rel == 5 || (rel >= 13 && rel <= 15) || rel == 20) {
                const uint32_t want_sid = (rel == 4) ? 0xF193u : (rel == 5) ? 0xF194u :
                                          (rel == 20) ? 0xF1B3u : (0xF1B0u + static_cast<uint32_t>(rel - 13));
                assert(*reinterpret_cast<const uint32_t*>(address + 0x18) == want_sid);
                assert(!observed[i] && !masks[i]);
            }
        }
    }

    // Verify Spear row 43 (0xA6E1 Flying Monkey) gets full 15 ground commands in ALL valid modes, and ONLY native 35 in invalid!
    {
        constexpr uint64_t kGround15 =
            (uint64_t{1} << 3)  | (uint64_t{1} << 5)  | (uint64_t{1} << 6)  | (uint64_t{1} << 7)  |
            (uint64_t{1} << 14) | (uint64_t{1} << 17) | (uint64_t{1} << 21) | (uint64_t{1} << 24) |
            (uint64_t{1} << 26) | (uint64_t{1} << 27) | (uint64_t{1} << 35) | (uint64_t{1} << 36) |
            (uint64_t{1} << 40) | (uint64_t{1} << 44) | (uint64_t{1} << 49);
        assert(*reinterpret_cast<const uint16_t*>(table.data() + 8 + 43 * kStride + 0x18) == 0xA6E1u);
        assert(observed[43] == (valid ? kGround15 : (uint64_t{1} << 35)));
    }

    katana22::Reset();
    _setmode(_fileno(stdout), _O_BINARY);
    assert(std::fwrite(observed.data(), sizeof(uint64_t), n, stdout) == n);
}
} // namespace uss

int main(int argc, char** argv) {
    if (argc == 2) {
        if (std::strcmp(argv[1], "--rows") == 0) uss::CheckMapping();
        else uss::CheckMenu(argv[1]);
        return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], "--mode") == 0) {
        uss::TestMode(argv[2]);
        return 0;
    }
    return 2;
}
