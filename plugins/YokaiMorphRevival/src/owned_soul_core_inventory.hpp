#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "aob_resolver.hpp"
#include "config_and_catalog.hpp"
#include "summon_and_reiryoku.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

// Verified Nioh 3 Steam v2.02.0 Soul Core inventory, dynamic stat & SpecialEffect formatting signatures
using Item_GetFamiliarityTierFn     = uint32_t(__fastcall*)(const void* itemInstance);
using Item_GetLevelFn               = uint16_t(__fastcall*)(const void* itemInstance);
using SoulCore_CalcAttackFn         = uint32_t(__fastcall*)(const void* itemData, const void* itemInstance);
using SoulCore_CalcDefenseFn        = uint32_t(__fastcall*)(const void* itemData, const void* itemInstance);
using SpecialEffect_GetTypeIdFn     = uint16_t(__fastcall*)(const void* seEntry);
using GetSpecialEffectTypeFn        = void*(__fastcall*)(void* seTypeTable, uint16_t typeId);
using SpecialEffect_FormatNameWFn   = void(__fastcall*)(void* seTypeRow, wchar_t* outBuf, size_t maxChars);
using SpecialEffect_FormatValueWFn  = void(__fastcall*)(void* seTypeRow, wchar_t* outBuf, size_t maxChars, int32_t rawVal);

// Verified Main Bag & ItemInstance layout constants (V3_ENGINE_RE_SPEC.json D1)
inline constexpr std::size_t kMainBagBaseOffset          = 0x10u;
inline constexpr std::size_t kMainBagSlotStride          = 0xF0u;
inline constexpr std::size_t kMainBagCapacityFieldOffset = 0x927D0u;
inline constexpr uint32_t    kMainBagMaxCapacity         = 2500u;
inline constexpr std::size_t kSaveOnmyoBoxSlotsOffset    = 0x23B6B8u;
inline constexpr std::size_t kSaveOnmyoBoxSlotCount      = 8u;
inline constexpr uint8_t     kItemCategorySoulCore       = 9u;
inline constexpr std::size_t kItemDataCategoryOffset     = 0x182u;
inline constexpr std::size_t kItemInstanceEffectsOffset  = 0x34u;
inline constexpr std::size_t kItemInstanceEffectStride   = 0x18u;
inline constexpr std::size_t kItemInstanceEffectCount    = 7u;

struct OwnedInventoryApi {
    void* const*                 p_g_inventory_manager    = nullptr;
    void* const*                 p_g_res_manager          = nullptr;
    GetItemDataFn                fn_get_item_data         = nullptr;
    GetSoulCore0186ByItemIdFn    fn_get_sc0186_by_item_id = nullptr;
    Item_GetFamiliarityTierFn    fn_get_fam_tier          = nullptr;
    Item_GetLevelFn              fn_item_get_level        = nullptr;
    SoulCore_CalcAttackFn        fn_calc_attack           = nullptr;
    SoulCore_CalcDefenseFn       fn_calc_defense          = nullptr;
    SpecialEffect_GetTypeIdFn    fn_se_get_type_id        = nullptr;
    GetSpecialEffectTypeFn       fn_se_get_type_row       = nullptr;
    SpecialEffect_FormatNameWFn  fn_se_format_name_w      = nullptr;
    SpecialEffect_FormatValueWFn fn_se_format_value_w     = nullptr;

    void BindFromResolved(const ResolvedAddresses& resolved) noexcept;
};

struct SoulCoreSpecialEffect {
    uint16_t effect_type_id = 0u;
    int32_t  effect_row_id  = -1;
    int32_t  effect_value   = 0;
    uint8_t  roll_percent   = 0u;
    uint8_t  icon_group     = 0u;
    uint8_t  effect_flags   = 0u;

    [[nodiscard]] bool IsPresent() const noexcept { return effect_row_id >= 0 && effect_type_id != 0u; }
};

struct OwnedSoulCoreItem {
    uint64_t    instance_uid        = 0u;
    int32_t     inv_slot_idx        = -1;
    uint16_t    item_id             = 0u;
    uint32_t    soul_core_id        = 0u;
    uint32_t    summon_chara_id     = 0u;
    uint16_t    level               = 1u;
    uint16_t    base_drop_level     = 1u;
    uint16_t    plus_value          = 0u;
    uint32_t    familiarity_xp      = 0u;
    uint8_t     rank                = 0u; // Retained for internal compatibility only; NEVER displayed in v4.0 UI
    uint32_t    flags               = 0u;
    uint32_t    acquire_order_id    = 0u;
    uint8_t     rarity              = 0u; // 0..5
    uint32_t    attack              = 0u;
    uint32_t    defense             = 0u;
    bool        is_in_onmyobox      = false;
    bool        used_fallback_stats = false;
    const void* live_item_ptr       = nullptr; // Live SaveInventory ItemInstance* for Yang-Slot-0 isolation
    bool        has_raw_item_bytes  = false;
    std::array<uint8_t, kMainBagSlotStride> raw_item_bytes{};
    std::array<SoulCoreSpecialEffect, kItemInstanceEffectCount> effects{};
    std::size_t active_effect_count = 0u;
    std::array<std::string, 3> perk_lines{};   // Real formatted SpecialEffect perks (UTF-8)
    uint8_t     perk_count          = 0u;      // 0..3 populated perk lines
    float       yad_perk_bonus_pct  = 0.0f;    // Extracted Yokai Ability Damage / perk bonus percentage

    [[nodiscard]] OwnedCoreView ToOwnedCoreView(
        const SoulCoreCatalog& catalog,
        float                  dmg_scale_mult) const;
};

// Safe offline/mock stat formulas used ONLY when native SoulCore_CalcAttack / CalcDefense / FamTier
// are unavailable (e.g., offline unit tests or null pointer fallback).
[[nodiscard]] uint8_t  ComputeFallbackSoulCoreRank(uint32_t familiarity_xp) noexcept;
[[nodiscard]] uint32_t ComputeFallbackSoulCoreAttack(uint16_t level, uint16_t plus_value, uint8_t rank, uint8_t rarity) noexcept;
[[nodiscard]] uint32_t ComputeFallbackSoulCoreDefense(uint16_t level, uint16_t plus_value, uint8_t rank, uint8_t rarity) noexcept;

// Strictly READ-ONLY scanner for owned Soul Cores in Nioh 3's live SaveInventory Main Bag.
// Performs ZERO writes to game memory; every pointer dereference is isolated inside pure-C SEH.
class OwnedSoulCoreInventory {
public:
    void Clear() noexcept;

    // Scans Main Bag (`saveInv + 0x10`, stride `0xF0`, up to `2500` slots) strictly read-only.
    // Returns true if SaveInventory was readable (even if 0 Soul Cores are owned).
    bool RefreshFromGame(const OwnedInventoryApi& api, const SoulCoreCatalog& catalog) noexcept;

    // Direct population helper for unit tests.
    void SetItemsForTesting(std::vector<OwnedSoulCoreItem> items);

    [[nodiscard]] const std::vector<OwnedSoulCoreItem>& Items() const noexcept { return items_; }
    [[nodiscard]] std::size_t Count() const noexcept { return items_.size(); }
    [[nodiscard]] bool Empty() const noexcept { return items_.empty(); }
    [[nodiscard]] uint64_t Fingerprint() const noexcept { return fingerprint_; }
    [[nodiscard]] bool LastScanValid() const noexcept { return last_scan_valid_; }

    [[nodiscard]] const OwnedSoulCoreItem* FindByInstanceUid(uint64_t instance_uid) const noexcept;
    [[nodiscard]] const OwnedSoulCoreItem* FindBestBySoulCoreId(uint32_t soul_core_id) const noexcept;
    [[nodiscard]] const OwnedSoulCoreItem* FindByInvSlot(int32_t inv_slot_idx) const noexcept;
    [[nodiscard]] bool OwnsSoulCoreId(uint32_t soul_core_id) const noexcept {
        return FindBestBySoulCoreId(soul_core_id) != nullptr;
    }

    // Builds OwnedCoreView list for UiSharedBridge (Shrine Attunement Menu — STRICTLY owned only!).
    [[nodiscard]] std::vector<OwnedCoreView> BuildOwnedCoreViews(
        const SoulCoreCatalog& catalog,
        float (*compute_dmg_mult_fn)(const OwnedSoulCoreItem&, const PluginConfig&) noexcept,
        const PluginConfig& cfg) const;

private:
    void RebuildIndices() noexcept;

    std::vector<OwnedSoulCoreItem>              items_{};
    std::unordered_map<uint64_t, std::size_t>   by_uid_{};
    std::unordered_map<uint32_t, std::size_t>   best_by_sc_id_{};
    std::unordered_map<int32_t, std::size_t>    by_inv_slot_{};
    uint64_t                                    fingerprint_     = 0u;
    bool                                        last_scan_valid_ = false;
};

} // namespace yokai
