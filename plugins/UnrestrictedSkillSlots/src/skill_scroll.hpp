#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace uss {

struct ModuleSectionInfo;
[[nodiscard]] bool InstallSkillScroll(const ModuleSectionInfo& mod);
void ResetSkillScroll() noexcept;

namespace scroll {

// Both vanilla builders clear exactly ten instances of UI group 0x47.
inline constexpr uint32_t kRows = 10;

// The skill selection and the equipped ID must remain absolute. Only the
// renderer sees a window; this includes the initial "unequip" item at index 0.
struct Window {
    uintptr_t owner{};
    uintptr_t items{};
    uint32_t count{};
    uint32_t first{};

    [[nodiscard]] bool Project(uintptr_t menu, uintptr_t begin, uint32_t size,
                               uint32_t selected) noexcept {
        if (!menu || !begin || size <= kRows || selected >= size) {
            *this = {};
            return false;
        }
        if (menu != owner || items != begin || count != size) {
            *this = {menu, begin, size, 0};
        }
        if (selected < first) {
            first = selected;
        } else if (selected >= first + kRows) {
            first = selected + 1 - kRows;
        }
        return true;
    }

    [[nodiscard]] uint32_t MouseIndex(uintptr_t menu, uintptr_t begin, uint32_t size,
                                      uint32_t row) const noexcept {
        return owner == menu && items == begin && count == size && size > kRows && row < kRows
            ? first + row : row;
    }
};

// Steam v3.0.1.0 candidate list elements grew from 4 bytes to 6 bytes
// (word skill ID + 4 bytes of metadata/flags, stride 6 in 0x0209F4C0 / 0x021D1847).
struct Row {
    uint16_t skill{};
    uint16_t flags{};
    uint16_t extra{};
    constexpr bool operator==(const Row&) const noexcept = default;
};
static_assert(sizeof(Row) == 6);

// Highlight reads only these three fields through RBX. RCX retains the live
// menu used for the real UI group, and this mirror owns its own row data.
struct HighlightView {
    std::byte padding[0x2F28];
    uint32_t selected;
    std::byte reserved[0x2FC0 - 0x2F2C];
    const Row* begin;
    const Row* end;
    std::array<Row, kRows> rows;

    void Set(std::span<const Row, kRows> visible, uint32_t local) noexcept {
        for (size_t i = 0; i < rows.size(); ++i) rows[i] = visible[i];
        begin = rows.data();
        end = begin + rows.size();
        selected = local;
    }
};
static_assert(offsetof(HighlightView, selected) == 0x2F28);
static_assert(offsetof(HighlightView, begin) == 0x2FC0);
static_assert(offsetof(HighlightView, end) == 0x2FC8);

[[nodiscard]] bool CheckText(std::span<const uint8_t> text, uint32_t text_rva);

} // namespace scroll
} // namespace uss
