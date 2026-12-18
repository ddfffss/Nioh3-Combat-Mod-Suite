// Standalone test. The captured section stays inert in a vector owned by this
// process. Verify all 4 v2.0.0-beta1 archive_03 modes + invalid rejection,
// coexistence with menu/scroll adapters, 1-bit tamper rejection, and exact byte restore.
#include "staff_ui.hpp"
#include "skill_scroll.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <fstream>
#include <filesystem>
#include <vector>
namespace ui = uss::staff_ui;
namespace k22 = uss::katana22;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::exit(2); } } while (0)
void trace(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); std::vprintf(fmt, ap); va_end(ap); std::puts("");
}
int wmain(int argc, wchar_t** argv) {
    CHECK(argc == 7);
    // argv[1]=text.bin, argv[2]=mode_00, argv[3]=mode_01, argv[4]=mode_10, argv[5]=mode_11, argv[6]=invalid
    std::ifstream in(argv[1], std::ios::binary | std::ios::ate); CHECK(in.good());
    const auto length = static_cast<size_t>(in.tellg()); in.seekg(0);
    std::vector<unsigned char> section(length + 4096, 0);
    in.read(reinterpret_cast<char*>(section.data() + 4096), static_cast<std::streamsize>(length)); CHECK(in.good());
    const auto original = section;
    uss::ModuleSectionInfo mod{reinterpret_cast<uintptr_t>(section.data()), 0x567B000, 0x1000, static_cast<uint32_t>(length), true};
    CHECK(ui::Layout(mod));

    // 1. Invalid archive_03: rejected; staff_ui must stay completely inert.
    CHECK(k22::SelectMode(std::filesystem::path(argv[6]) / L"plugins") == k22::Mode::kInvalid);
    CHECK(!k22::IsValid() && !k22::KatanaEnabled() && !k22::StaffEnabled() && k22::ActiveRows() == 0u);
    CHECK(!ui::Install(mod, &trace) && section == original);

    // 2. Mode 00 (vanilla_only, 1191 rows): valid ActiveSlots, NO Katana D12, NO staff_ui!
    CHECK(k22::SelectMode(std::filesystem::path(argv[2]) / L"plugins") == k22::Mode::kVanillaOnly);
    CHECK(k22::IsValid() && !k22::KatanaEnabled() && !k22::StaffEnabled() && k22::ActiveRows() == 1191u);
    CHECK(!ui::Install(mod, &trace) && section == original);

    // 3. Mode 01 (katana_only, 1193 rows): valid ActiveSlots + Katana D12, NO staff_ui!
    CHECK(k22::SelectMode(std::filesystem::path(argv[3]) / L"plugins") == k22::Mode::kKatanaOnly);
    CHECK(k22::IsValid() && k22::KatanaEnabled() && !k22::StaffEnabled() && k22::ActiveRows() == 1193u);
    CHECK(!ui::Install(mod, &trace) && section == original);

    // 4. Both staff modes (Mode 10 staff_only=1214, Mode 11 both=1216) must coexist with
    //    all 8 menu + 5 scroll hooks, reject every 1-bit site flip, and restore 100% of bytes.
    struct StaffCase { const wchar_t* root; k22::Mode mode; bool katana; uint32_t rows; };
    const StaffCase cases[] = {
        {argv[4], k22::Mode::kStaffOnly, false, 1214u},
        {argv[5], k22::Mode::kBoth,      true,  1216u},
    };
    for (const auto& sc : cases) {
        CHECK(k22::SelectMode(std::filesystem::path(sc.root) / L"plugins") == sc.mode);
        CHECK(k22::IsValid() && k22::KatanaEnabled() == sc.katana && k22::StaffEnabled() && k22::ActiveRows() == sc.rows);
        CHECK(uss::InstallSkillMenu(mod, &trace));
        CHECK(uss::InstallSkillScroll(mod));
        const auto with_menus = section;
        CHECK(with_menus != original);
        for (const auto& site : ui::sites) {
            section[site.offset] ^= 1;
            CHECK(!ui::Install(mod, &trace));
            CHECK(!ui::ready);
            section[site.offset] ^= 1;
        }
        CHECK(section == with_menus);
        CHECK(ui::Install(mod, &trace) && ui::ready);
        for (const auto& site : ui::sites) {
            CHECK(0 != std::memcmp(section.data() + site.offset, site.expected.data(), 12));
        }
        ui::Reset();
        CHECK(!ui::ready && section == with_menus);
        uss::ResetSkillScroll();
        uss::ResetSkillMenu();
        CHECK(section == original);
        CHECK(k22::CurrentMode() == k22::Mode::kInvalid);
    }

    std::printf("PASS 4-mode layout: modes 00/01/invalid skip staff_ui; modes 10 & 11 install 8 menu + 5 scroll + %zu staff sites and restore %zu bytes. No game code executed.\n",
                std::size(ui::sites), length);
    return 0;
}
