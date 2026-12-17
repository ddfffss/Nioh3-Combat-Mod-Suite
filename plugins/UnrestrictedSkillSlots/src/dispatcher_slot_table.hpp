#pragma once

// AUTO-GENERATED FILE — DO NOT EDIT BY HAND.
// Source: dispatcher_slot_map.json (schema 1.0.0, Nioh3_Steam_v2.02.0)
// Regenerate via: python scripts/gen_dispatcher_table.py

#include <array>
#include <cstddef>
#include <cstdint>

namespace uss {

struct DispatcherSlotEntry {
    uint16_t disp_code;
    uint8_t cmd_slot;
    uint8_t reserved;
};

inline constexpr std::size_t kWeaponCount = 16;
inline constexpr std::size_t kMaxDispatchersPerWeapon = 11;
inline constexpr std::size_t kCoreDispatcherEntryCount = 136;

struct WeaponDispatcherTable {
    uint8_t count;
    std::array<DispatcherSlotEntry, kMaxDispatchersPerWeapon> entries;
};

// Sorted ascending by disp_code per weapon (0..15). Fits entirely in L1 cache.
inline constexpr std::array<WeaponDispatcherTable, kWeaponCount> kCoreDispatcherTable = {{
    // Weapon 0: Katana (7 entries)
    WeaponDispatcherTable{
        7u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Bu, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Cu, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Du, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Eu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 1: NinjaSword (10 entries)
    WeaponDispatcherTable{
        10u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D4u, 0x2Cu, 0u}, // tier1_ground/primary_left
            DispatcherSlotEntry{0x05D5u, 0x2Cu, 0u}, // tier1_ground/primary_right
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D9u, 0x36u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6283u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6284u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6290u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 2: DualSwords (7 entries)
    WeaponDispatcherTable{
        7u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Fu, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6398u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6399u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x639Du, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 3: DualNinjaSwords (10 entries)
    WeaponDispatcherTable{
        10u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D4u, 0x2Cu, 0u}, // tier1_ground/primary_left
            DispatcherSlotEntry{0x05D5u, 0x2Cu, 0u}, // tier1_ground/primary_right
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D9u, 0x36u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6290u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6291u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62B5u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 4: Spear (6 entries)
    WeaponDispatcherTable{
        6u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x636Du, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x636Eu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6372u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 5: Axe (8 entries)
    WeaponDispatcherTable{
        8u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6392u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6393u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6394u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6395u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63E9u, 0x03u, 0u}, // tier1_ground/secondary_strong_chain
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 6: Kusarigama (10 entries)
    WeaponDispatcherTable{
        10u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05DAu, 0x34u, 0u}, // tier3_air/primary_left
            DispatcherSlotEntry{0x05DBu, 0x34u, 0u}, // tier3_air/primary_right
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62A4u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62A5u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62A6u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62A7u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 7: Odachi (7 entries)
    WeaponDispatcherTable{
        7u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6374u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6375u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6376u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6377u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 8: Tonfa (9 entries)
    WeaponDispatcherTable{
        9u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D9u, 0x36u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x624Fu, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6250u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6251u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6252u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 9: Hatchets (11 entries)
    WeaponDispatcherTable{
        11u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D4u, 0x2Cu, 0u}, // tier1_ground/primary_left
            DispatcherSlotEntry{0x05D5u, 0x2Cu, 0u}, // tier1_ground/primary_right
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D9u, 0x36u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6272u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6273u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62D8u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6302u, 0x06u, 0u}, // tier1_ground/primary
        }},
    },
    // Weapon 10: Switchglaive (7 entries)
    WeaponDispatcherTable{
        7u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63C9u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63CAu, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63CBu, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63CCu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 11: Splitstaff (8 entries)
    WeaponDispatcherTable{
        8u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x625Eu, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x625Fu, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6260u, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6261u, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 12: Fists (9 entries)
    WeaponDispatcherTable{
        9u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6379u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x637Au, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x637Bu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63DAu, 0x28u, 0u}, // tier1_ground/secondary_unbroken
            DispatcherSlotEntry{0x63DBu, 0x31u, 0u}, // tier1_ground/secondary_unbroken
            DispatcherSlotEntry{0x63DCu, 0x03u, 0u}, // tier1_ground/secondary_unbroken_mirror
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 13: Talons (8 entries)
    WeaponDispatcherTable{
        8u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6265u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6266u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x626Bu, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x626Eu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 14: HokoShield_Sam (9 entries)
    WeaponDispatcherTable{
        9u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Bu, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Cu, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Du, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x638Eu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x63F7u, 0x03u, 0u}, // tier1_ground/secondary_hold_y
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
    // Weapon 15: HokoShield_Nin (10 entries)
    WeaponDispatcherTable{
        10u,
        {{
            DispatcherSlotEntry{0x05CFu, 0x28u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x05D7u, 0x1Du, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x05D8u, 0x35u, 0u}, // tier3_air/primary
            DispatcherSlotEntry{0x06B0u, 0x31u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6265u, 0x11u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x6266u, 0x03u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x626Bu, 0x05u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x626Eu, 0x06u, 0u}, // tier1_ground/primary
            DispatcherSlotEntry{0x62E3u, 0x03u, 0u}, // tier1_ground/secondary_hold_y
            DispatcherSlotEntry{0x62ECu, 0x1Du, 0u}, // tier3_air/secondary_air_hold_y
            DispatcherSlotEntry{0x0000u, 0x00u, 0u},
        }},
    },
}};

// O(1) bounded lookup (at most 11 comparisons in L1 cache; sorted per weapon).
// Returns mapped cmd_slot (0..63), or `fallback` if (weapon_id, disp_code) is not in the core table.
[[nodiscard]] constexpr uint16_t LookupCoreDispatcherSlot(
    int32_t weapon_id, uint16_t disp_code, uint16_t fallback) noexcept {
    if (weapon_id < 0 || weapon_id >= static_cast<int32_t>(kWeaponCount)) {
        return fallback;
    }
    const auto& table = kCoreDispatcherTable[static_cast<std::size_t>(weapon_id)];
    for (uint8_t i = 0; i < table.count; ++i) {
        const uint16_t code = table.entries[i].disp_code;
        if (code == disp_code) {
            return table.entries[i].cmd_slot;
        }
        if (code > disp_code) {
            break;
        }
    }
    return fallback;
}

// Compile-time integrity check that the generated table contains all 136 entries.
consteval std::size_t CountCoreDispatcherEntries() noexcept {
    std::size_t total = 0;
    for (const auto& table : kCoreDispatcherTable) {
        total += table.count;
    }
    return total;
}
static_assert(CountCoreDispatcherEntries() == kCoreDispatcherEntryCount);

} // namespace uss
