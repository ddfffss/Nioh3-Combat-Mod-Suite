#pragma once
#include "katana22_ids.hpp"
#include "lfmb_reader.hpp"
#include "menu_digest.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <span>
#include <vector>

namespace uss::katana22 {

// Dynamic 4-Mode Pairing for Nioh 3 Steam v3.0.1.0 (v2.0.0-beta1).
// Strict row-level SHA-256 verification of archive_03.bin[351] (+ [559]/[1178]/[1534] for Staff modes).
// Never retains any global table pointer or mutable reference to a game row.
enum class Mode : uint8_t {
    kInvalid     = 0,
    kVanillaOnly = 1, // Mode 00: 1191 rows (vanilla OR 112 ActiveSlots stance unlocks), 1534 entries
    kKatanaOnly  = 2, // Mode 01: 1193 rows (+F181/F182), 1534 entries
    kStaffOnly   = 3, // Mode 10: 1214 rows (+23 Samurai Splitstaff rows), 1535 entries
    kBoth        = 4, // Mode 11: 1216 rows (+F181/F182 + 23 Samurai Splitstaff rows), 1535 entries
};

inline std::atomic<Mode> mode{Mode::kInvalid};

[[nodiscard]] inline Mode CurrentMode() noexcept {
    return mode.load();
}

inline void SetMode(Mode m) noexcept {
    mode.store(m);
}

inline void Reset() noexcept {
    mode.store(Mode::kInvalid);
}

[[nodiscard]] inline bool IsValid() noexcept {
    return mode.load() != Mode::kInvalid;
}

[[nodiscard]] inline bool KatanaEnabled() noexcept {
    const auto m = mode.load();
    return m == Mode::kKatanaOnly || m == Mode::kBoth;
}

[[nodiscard]] inline bool StaffEnabled() noexcept {
    const auto m = mode.load();
    return m == Mode::kStaffOnly || m == Mode::kBoth;
}

[[nodiscard]] inline uint32_t ActiveRows() noexcept {
    switch (mode.load()) {
        case Mode::kVanillaOnly: return static_cast<uint32_t>(OriginalCount);
        case Mode::kKatanaOnly:  return static_cast<uint32_t>(KatanaRows);
        case Mode::kStaffOnly:   return static_cast<uint32_t>(StaffOnlyRows);
        case Mode::kBoth:        return static_cast<uint32_t>(BothRows);
        default:                 return 0u;
    }
}

[[nodiscard]] inline size_t StaffBase() noexcept {
    switch (mode.load()) {
        case Mode::kStaffOnly: return OriginalCount;
        case Mode::kBoth:      return OriginalCount + KatanaGround.size();
        default:               return PairRows;
    }
}

[[nodiscard]] inline const char* ModeName(Mode m) noexcept {
    switch (m) {
        case Mode::kVanillaOnly: return "00:vanilla_only (1191 rows)";
        case Mode::kKatanaOnly:  return "01:katana_only (1193 rows, +F181/F182 + Senshin 3x3)";
        case Mode::kStaffOnly:   return "10:staff_only (1214 rows, +Samurai Splitstaff 23 rows + 53 UI/1EB hooks)";
        case Mode::kBoth:        return "11:both (1216 rows, +Katana D12 + Samurai Splitstaff)";
        default:                 return "invalid/unpaired";
    }
}

static_assert(Original.size() == OriginalCount);
static_assert(OriginalCount + KatanaGround.size() == KatanaRows);
static_assert(OriginalCount + StaffAll.size() == StaffOnlyRows);
static_assert(OriginalCount + KatanaGround.size() + StaffAll.size() == BothRows);

// Verify a single 196-byte original row [0..1190]: accepts either the ActiveSlots-unlocked hash
// (identical to vanilla on 1079 rows) or the pure vanilla hash on the 112 Samurai stance-unlock rows.
[[nodiscard]] inline bool VerifyOriginalRowHash(size_t index, const uint8_t* row) noexcept {
    if (index >= OriginalCount || !row) return false;
    const auto digest = menu::Digest(std::span<const uint8_t>(row, Stride));
    if (digest == Original[index]) return true;
    const auto it = std::lower_bound(
        OriginalVanilla112.begin(),
        OriginalVanilla112.end(),
        static_cast<uint16_t>(index),
        [](const VanillaRowHash& entry, uint16_t key) noexcept { return entry.index < key; });
    return it != OriginalVanilla112.end() && it->index == index && digest == it->sha;
}

[[nodiscard]] inline bool OriginalRow(uint32_t count, size_t index, const uint8_t* row) noexcept {
    const uint32_t expected = ActiveRows();
    if (expected == 0u || count != expected || index >= OriginalCount) return false;
    return VerifyOriginalRowHash(index, row);
}

[[nodiscard]] inline bool KatanaRow(uint32_t count, size_t index, const uint8_t* row) noexcept {
    if (!KatanaEnabled() || count != ActiveRows() || !row) return false;
    if (index < OriginalCount || index >= OriginalCount + KatanaGround.size()) return false;
    return menu::Digest(std::span<const uint8_t>(row, Stride)) == KatanaGround[index - OriginalCount];
}

[[nodiscard]] inline bool VerifyStaffSideTables(const lfmb::ArchiveReader& reader) {
    if (reader.EntryCount() != StaffArchiveEntryCount) return false;

    // 1. Verify 03[559] ControllerRefs has 20 rows and row[19] == StaffControllerRow (0xF174 / 0x800001EB)
    std::vector<uint8_t> raw559;
    if (!reader.ReadEntry(ControllerRefsEntry, raw559)) return false;
    if (raw559.size() != 8u + 20u * 28u) return false;
    uint32_t magic = 0u, cnt = 0u;
    std::memcpy(&magic, raw559.data(), 4u);
    std::memcpy(&cnt, raw559.data() + 4u, 4u);
    if (magic != 0x20042200u || cnt != 20u) return false;
    if (std::memcmp(raw559.data() + 8u + 19u * 28u, StaffControllerRow.data(), StaffControllerRow.size()) != 0) {
        return false;
    }

    // 2. Verify 03[1178] WeaponCategories has 24 rows, row[23] == StaffCategoryColdRow, and "CTG_TK_SAMURAI\0"
    std::vector<uint8_t> raw1178;
    if (!reader.ReadEntry(WeaponCategoriesEntry, raw1178)) return false;
    constexpr size_t kCatPrefix = 8u + 24u * 128u;
    if (raw1178.size() < kCatPrefix + 0xB1u + 15u) return false;
    std::memcpy(&magic, raw1178.data(), 4u);
    std::memcpy(&cnt, raw1178.data() + 4u, 4u);
    if (magic != 0x20042200u || cnt != 24u) return false;
    if (std::memcmp(raw1178.data() + 8u + 23u * 128u, StaffCategoryColdRow.data(), StaffCategoryColdRow.size()) != 0) {
        return false;
    }
    uint32_t str_off = 0u;
    std::memcpy(&str_off, StaffCategoryColdRow.data(), 4u);
    if (kCatPrefix + str_off + 15u > raw1178.size()) return false;
    if (std::memcmp(raw1178.data() + kCatPrefix + str_off, "CTG_TK_SAMURAI", 15u) != 0) {
        return false;
    }
    return true;
}

inline Mode SelectMode(const std::filesystem::path& plugins) noexcept {
    mode.store(Mode::kInvalid);
    if (!plugins.is_absolute() || plugins.filename() != L"plugins") return Mode::kInvalid;
    try {
        const auto dir = plugins.parent_path() / L"archive";
        lfmb::ArchiveReader reader;
        if (!reader.OpenAndVerify(dir / L"archive_03.bin", dir / L"load_inf_03.bin")) {
            return Mode::kInvalid;
        }
        std::vector<uint8_t> raw351;
        if (!reader.ReadEntry(SkillTableEntry, raw351)) return Mode::kInvalid;
        if (raw351.size() < 8u) return Mode::kInvalid;

        uint32_t magic = 0u, row_count = 0u;
        std::memcpy(&magic, raw351.data(), 4u);
        std::memcpy(&row_count, raw351.data() + 4u, 4u);
        if (magic != 0x20042200u) return Mode::kInvalid;
        if (raw351.size() != 8u + static_cast<size_t>(row_count) * Stride) return Mode::kInvalid;

        Mode detected = Mode::kInvalid;
        if (row_count == OriginalCount)      detected = Mode::kVanillaOnly;
        else if (row_count == KatanaRows)    detected = Mode::kKatanaOnly;
        else if (row_count == StaffOnlyRows) detected = Mode::kStaffOnly;
        else if (row_count == BothRows)      detected = Mode::kBoth;
        else return Mode::kInvalid;

        // Strictly verify entry count for non-staff vs staff modes
        const bool has_staff = (detected == Mode::kStaffOnly || detected == Mode::kBoth);
        if (!has_staff && reader.EntryCount() != BaseArchiveEntryCount) return Mode::kInvalid;

        // Verify ALL 1,191 original rows (accepting both pure vanilla and 112 ActiveSlots stance unlocks)
        for (size_t i = 0; i < OriginalCount; ++i) {
            if (!VerifyOriginalRowHash(i, raw351.data() + 8u + i * Stride)) {
                return Mode::kInvalid;
            }
        }

        // Verify Katana D12 rows (1191, 1192) when Katana is enabled
        if (detected == Mode::kKatanaOnly || detected == Mode::kBoth) {
            for (size_t k = 0; k < KatanaGround.size(); ++k) {
                const uint8_t* r = raw351.data() + 8u + (OriginalCount + k) * Stride;
                if (menu::Digest(std::span<const uint8_t>(r, Stride)) != KatanaGround[k]) {
                    return Mode::kInvalid;
                }
            }
        }

        // Verify all 23 Samurai Splitstaff rows + side tables (03[559], 03[1178], 1535 entries) when Staff is enabled
        if (has_staff) {
            const size_t staff_base = (detected == Mode::kBoth) ? (OriginalCount + KatanaGround.size()) : OriginalCount;
            for (size_t k = 0; k < StaffAll.size(); ++k) {
                const uint8_t* r = raw351.data() + 8u + (staff_base + k) * Stride;
                if (menu::Digest(std::span<const uint8_t>(r, Stride)) != StaffAll[k]) {
                    return Mode::kInvalid;
                }
            }
            if (!VerifyStaffSideTables(reader)) return Mode::kInvalid;
        }

        mode.store(detected);
        return detected;
    } catch (...) {
        return Mode::kInvalid;
    }
}

inline bool Select(const std::filesystem::path& plugins) noexcept {
    return SelectMode(plugins) != Mode::kInvalid;
}

} // namespace uss::katana22
