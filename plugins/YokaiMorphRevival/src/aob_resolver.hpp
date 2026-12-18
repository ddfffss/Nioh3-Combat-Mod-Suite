#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "aob_patterns_generated.hpp"

namespace yokai {

// Verified Nioh 3 Steam v3.0.2.0 constants
inline constexpr uint16_t kExpectedGameMajor = 3;
inline constexpr uint16_t kExpectedGameMinor = 0;
inline constexpr uint16_t kExpectedGamePatch = 2;
inline constexpr uint16_t kExpectedGameBuild = 0;

// Verified Nioh 3 Steam v3.0.2.0 global singleton & epilogue RVAs
inline constexpr uint32_t kRvaInputManager            = 0x04EC8790u;
inline constexpr uint32_t kRvaMouseManager            = 0x04F3F398u;
inline constexpr uint32_t kRvaResManager              = 0x048EC640u;
inline constexpr uint32_t kRvaEffectManager           = 0x048EC648u;
inline constexpr uint32_t kRvaPhysicsWorld            = 0x048EC660u;
inline constexpr uint32_t kRvaStageMgr                = 0x048EC668u;
inline constexpr uint32_t kRvaCollisionWorld          = 0x048F9A18u;
inline constexpr uint32_t kRvaSaveController          = 0x048FAF50u;
inline constexpr uint32_t kRvaUIManager               = 0x048FAFA0u;
inline constexpr uint32_t kRvaHitManager              = 0x04EA8B50u;
inline constexpr uint32_t kRvaActorRoot               = 0x04EA8BB8u;
inline constexpr uint32_t kRvaInventoryManager        = 0x04EB4DA0u;
inline constexpr uint32_t kRvaSaveData                = 0x04EB50D0u;
inline constexpr uint32_t kRvaStatsMgr                = 0x04EB50E8u;
inline constexpr uint32_t kRvaEnemyIterNext           = 0x00551B08u;
inline constexpr uint32_t kRvaEffectMgrStop           = 0x0057E9F4u;
inline constexpr uint32_t kRvaEffectMgrSpawnInternal  = 0x00660E00u;
inline constexpr uint32_t kRvaHitAcceptRejectEpilogue = 0x0121E14Eu;

struct ModuleSectionInfo {
    uintptr_t module_base = 0;
    uint32_t  image_size  = 0;
    uint32_t  text_rva    = 0;
    uint32_t  text_size   = 0;
    bool      valid       = false;
};

struct AobScanResult {
    std::vector<uint32_t> match_rvas;

    [[nodiscard]] bool     unique() const noexcept { return match_rvas.size() == 1u; }
    [[nodiscard]] uint32_t first_rva() const noexcept { return match_rvas.empty() ? 0u : match_rvas[0]; }
};

struct AobEntryResolution {
    AobId       id             = AobId::Count;
    const char* name           = "";
    const char* source         = "";
    uint32_t    expected_rva   = 0;
    uint32_t    resolved_rva   = 0;
    uint32_t    aob_offset     = 0;
    std::size_t exact_matches  = 0;
    std::size_t masked_matches = 0;
    bool        masked_checked = false;
    bool        optional       = false;
    bool        ok             = false;
};

struct ResolvedAddresses {
    uintptr_t module_base = 0;
    uint32_t  image_size  = 0;

    std::array<uint32_t, kRequiredAobCount>  rvas{};
    std::array<uintptr_t, kRequiredAobCount> addrs{};

    uintptr_t addr_g_input_manager            = 0;
    uintptr_t addr_g_mouse_manager            = 0;
    uintptr_t addr_g_res_manager              = 0;
    uintptr_t addr_g_effect_manager           = 0;
    uintptr_t addr_g_physics_world            = 0;
    uintptr_t addr_g_stage_mgr                = 0;
    uintptr_t addr_g_collision_world          = 0;
    uintptr_t addr_g_save_controller          = 0;
    uintptr_t addr_g_ui_manager               = 0;
    uintptr_t addr_g_hit_manager              = 0;
    uintptr_t addr_g_actor_root               = 0;
    uintptr_t addr_g_inventory_manager        = 0;
    uintptr_t addr_g_save_data                = 0;
    uintptr_t addr_g_stats_mgr                = 0;
    uint32_t  rva_enemy_iter_next             = 0;
    uintptr_t addr_enemy_iter_next            = 0;
    uint32_t  rva_effect_mgr_stop             = 0;
    uintptr_t addr_effect_mgr_stop            = 0;
    uint32_t  rva_effect_mgr_spawn_internal   = 0;
    uintptr_t addr_effect_mgr_spawn_internal  = 0;
    uintptr_t addr_hit_accept_reject_epilogue = 0;

    std::vector<AobEntryResolution> entries;
    std::size_t                     resolved_count          = 0;
    std::size_t                     mandatory_resolved      = 0;
    std::size_t                     optional_resolved       = 0;
    std::size_t                     optional_total          = 0;
    bool                            all_ok                  = false;
    bool                            all_optional_ok         = false;

    [[nodiscard]] uint32_t Rva(AobId id) const noexcept {
        return rvas[static_cast<std::size_t>(id)];
    }

    [[nodiscard]] uintptr_t Addr(AobId id) const noexcept {
        return addrs[static_cast<std::size_t>(id)];
    }

    [[nodiscard]] bool Has(AobId id) const noexcept {
        return addrs[static_cast<std::size_t>(id)] != 0u;
    }
};

// Scans `haystack` (starting at `base_rva`) for all exact occurrences of `needle`.
[[nodiscard]] AobScanResult ScanAobExact(
    std::span<const uint8_t> haystack,
    uint32_t                 base_rva,
    std::span<const uint8_t> needle);

// Scans `haystack` (starting at `base_rva`) for all masked occurrences (`mask[i] == 0xFF` required, `0x00` wildcard).
[[nodiscard]] AobScanResult ScanAobMasked(
    std::span<const uint8_t> haystack,
    uint32_t                 base_rva,
    std::span<const uint8_t> needle,
    std::span<const uint8_t> mask);

// Parses the current host process main executable (`Nioh3.exe`) PE headers for `.text`.
[[nodiscard]] ModuleSectionInfo GetMainModuleTextInfo() noexcept;

[[nodiscard]] inline bool IsRvaWithinModule(
    const ModuleSectionInfo& info,
    uint32_t                 rva,
    uint32_t                 access_bytes = 8u) noexcept {
    return info.valid && rva < info.image_size && access_bytes <= (info.image_size - rva);
}

// Resolves and verifies ALL 62 required AOB entries against `text_span` (live .text or offline text.bin).
// Fails cleanly (`out.all_ok == false`) if ANY pattern fails count == 1 or RVA check.
[[nodiscard]] bool ResolveAllAobs(
    std::span<const uint8_t> text_span,
    uint32_t                 text_rva,
    uintptr_t                module_base,
    uint32_t                 image_size,
    bool                     verify_masked_uniqueness,
    bool                     check_global_bounds,
    ResolvedAddresses&       out);

} // namespace yokai
