#pragma once
#include "katana22.hpp"

// Split07 / v2.0.0-beta1 (Steam v3.0.1.0).
// Fifteen learned Samurai splitstaff ground arts sharing the 15 ground commands.
// Relative row indices support both Mode 10 (staff_only, base=1191) and Mode 11 (both, base=1193).
namespace uss::staff {
inline constexpr uint32_t Group = 0xF174;
inline constexpr int32_t Owner = 16;
inline constexpr std::array<uint16_t, 15> Skills{
    0xF17A, 0xF190, 0xF191, 0xF192, 0xF195, 0xF196, 0xF197, 0xF198,
    0xF199, 0xF19A, 0xF19C, 0xF19B, 0xF19D, 0xF19E, 0xF19F
};
// Offsets relative to katana22::StaffBase() (1191 in Mode 10, 1193 in Mode 11).
// Excludes mystics (rel 4,5), follow-ups/upgrades (rel 13,14,15,20), and native 22/18 pair (rel 21,22).
inline constexpr std::array<size_t, Skills.size()> RelRows{
    0, 1, 2, 3, 6, 7, 8, 9, 10, 11, 12, 16, 17, 18, 19
};

constexpr size_t Find(uint16_t sid) noexcept {
    for (size_t i = 0; i < Skills.size(); ++i) {
        if (Skills[i] == sid) return i;
    }
    return Skills.size();
}

static_assert(Skills.size() + 8 == katana22::StaffAll.size());

inline bool Verified(const uint8_t* row, size_t skill) noexcept {
    if (skill >= Skills.size() || !katana22::StaffEnabled() || !row || row[0xAC] != Owner) {
        return false;
    }
    return menu::Digest(std::span<const uint8_t>(row, katana22::Stride)) == katana22::StaffAll[RelRows[skill]];
}

// These are the only zero-frame actions with these fifteen skills in 01[570] (v2.02: 01[517]).
// No vanilla-slot fallback for an unknown action or a Senshin/air slot.
constexpr uint16_t Command(uint16_t code) noexcept {
    switch (code) {
        case 0x05CF: return 40;
        case 0x06B0: return 49;
        case 0x638B: return 17;
        case 0x638C: case 0x63F7: return 3;
        case 0x638D: return 5;
        case 0x638E: return 6;
        case 0x6507: case 0x650E: case 0x6515: case 0x6518: case 0x651A:
        case 0x651B: case 0x6523: case 0x6524: case 0x652C:
            return static_cast<uint16_t>(code - 0x6500u);
        default: return 0;
    }
}
} // namespace uss::staff
