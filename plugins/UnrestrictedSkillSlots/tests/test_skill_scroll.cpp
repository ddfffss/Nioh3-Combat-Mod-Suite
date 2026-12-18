#include "skill_scroll.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {

using namespace uss::scroll;

void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "skill_scroll FAILED: %s\n", message);
        std::exit(1);
    }
}

void ExerciseList(uint32_t count) {
    std::vector<Row> list(count);
    for (uint32_t i = 1; i < count; ++i) {
        list[i] = Row{static_cast<uint16_t>(i), static_cast<uint16_t>(0xABCDu), static_cast<uint16_t>(i ^ 0x55AAu)};
    }
    const auto original = list;
    const auto key = reinterpret_cast<uintptr_t>(list.data());
    Window window{};
    HighlightView view{};
    auto visit = [&](uint32_t cursor) {
        const bool changed = window.Project(1, key, count, cursor);
        Check(changed == (count > kRows && cursor < count), "small or invalid list");
        if (!changed) return;
        const uint32_t first = window.first;
        Check(first <= cursor && cursor < first + kRows && first + kRows <= count,
              "selected row outside physical range");
        view.Set(std::span<const Row, kRows>(list.data() + first, kRows), cursor - first);
        Check(view.begin != list.data() + first && view.end - view.begin == kRows,
              "mirror owns the complete page");
        Check(view.begin[view.selected] == original[cursor], "label and equipped ID diverged");
        Check((view.begin[0].skill == 0) == (first == 0), "unequip row appeared on another page");
        for (uint32_t i = 0; i < kRows; ++i) {
            const auto idx = window.MouseIndex(1, key, count, i);
            Check(idx == first + i && view.begin[i] == original[idx], "mouse mapped to wrong skill");
        }
    };

    visit(count / 2);                    // reopen on a previously equipped skill
    for (uint32_t i = 0; i < count; ++i) visit(i);
    if (count > kRows) {
        Check(window.first == count - kRows, "last page");
        visit(count - kRows);            // click first visible item at bottom
        Check(window.first == count - kRows, "mouse moved page under cursor");
        Check(window.MouseIndex(2, key, count, 1) == 1, "other menu inherited page");
        Check(window.MouseIndex(1, key + sizeof(Row), count, 1) == 1, "reallocated list inherited page");
        Check(window.MouseIndex(1, key, count - 1, 1) == 1, "changed size inherited page");
        Check(window.MouseIndex(1, key, count, kRows) == kRows, "invalid row remapped");
        visit(0);
        Check(window.first == 0, "wrap to first page");
    }
    for (uint32_t i = count; i > 0; --i) visit(i - 1);
    visit(count);
    Check(window.owner == 0 && list == original, "stale view or modified real vector");
}

void CheckDump(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    Check(input && input.tellg() > 0, "cannot read offline text section");
    const auto size = static_cast<std::streamsize>(input.tellg());
    std::vector<uint8_t> text(static_cast<size_t>(size));
    input.seekg(0);
    Check(static_cast<bool>(input.read(reinterpret_cast<char*>(text.data()), size)), "short read");
    Check(CheckText(text, 0x1000), "missing or ambiguous v3.0.2.0 instruction anchors");
    Check(!CheckText(text, 0x1001), "wrong section RVA accepted");
    text[0x021D2CBF - 0x1000] ^= 1;
    Check(!CheckText(text, 0x1000), "changed highlight site accepted");
}

} // namespace

int main(int argc, char** argv) {
    for (const uint32_t n : {0u, 1u, 6u, 7u, 9u, 10u, 11u, 19u, 20u, 21u, 33u, 64u, 256u}) {
        ExerciseList(n);
    }
    Window window{};
    Check(!window.Project(0, 1, 50, 11) && !window.Project(1, 0, 50, 11), "invalid menu pointer");
    Check(!CheckText({}, 0), "empty section accepted");
    if (argc > 1) CheckDump(argv[1]);
    std::printf("skill_scroll OK: 13 list sizes, wrap, reopen, mouse, view lifetime%s\n",
                argc > 1 ? ", offline v3.0.2.0 anchors" : "");
    return 0;
}
