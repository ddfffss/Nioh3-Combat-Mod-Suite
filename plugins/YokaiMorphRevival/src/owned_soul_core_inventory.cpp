#include "owned_soul_core_inventory.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace yokai {

void OwnedInventoryApi::BindFromResolved(const ResolvedAddresses& r) noexcept {
    p_g_inventory_manager    = reinterpret_cast<void* const*>(r.addr_g_inventory_manager);
    p_g_res_manager          = reinterpret_cast<void* const*>(r.addr_g_res_manager);
    fn_get_item_data         = reinterpret_cast<GetItemDataFn>(r.Addr(AobId::GetItemData));
    fn_get_sc0186_by_item_id = reinterpret_cast<GetSoulCore0186ByItemIdFn>(r.Addr(AobId::GetSoulCore0186ByItemId));
    fn_get_fam_tier          = reinterpret_cast<Item_GetFamiliarityTierFn>(r.Addr(AobId::Item_GetFamiliarityTier));
    fn_item_get_level        = reinterpret_cast<Item_GetLevelFn>(r.Addr(AobId::Item_GetLevel_2FA524));
    fn_calc_attack           = reinterpret_cast<SoulCore_CalcAttackFn>(r.Addr(AobId::SoulCore_CalcAttack));
    fn_calc_defense          = reinterpret_cast<SoulCore_CalcDefenseFn>(r.Addr(AobId::SoulCore_CalcDefense));
    fn_se_get_type_id        = reinterpret_cast<SpecialEffect_GetTypeIdFn>(r.Addr(AobId::SpecialEffect_GetTypeId_557DA0));
    fn_se_get_type_row       = reinterpret_cast<GetSpecialEffectTypeFn>(r.Addr(AobId::GetSpecialEffectType_558C50));
    fn_se_format_name_w      = reinterpret_cast<SpecialEffect_FormatNameWFn>(r.Addr(AobId::SpecialEffect_FormatNameW_1BBE2B0));
    fn_se_format_value_w     = reinterpret_cast<SpecialEffect_FormatValueWFn>(r.Addr(AobId::SpecialEffect_FormatValueW_1BC1C6C));
}

uint8_t ComputeFallbackSoulCoreRank(uint32_t familiarity_xp) noexcept {
    // 6-tier rank scale (0..5) when native Item_GetFamiliarityTier is unavailable in mocks.
    if (familiarity_xp >= 1200u) return 5u;
    if (familiarity_xp >= 900u)  return 4u;
    if (familiarity_xp >= 600u)  return 3u;
    if (familiarity_xp >= 300u)  return 2u;
    if (familiarity_xp >= 100u)  return 1u;
    return 0u;
}

uint32_t ComputeFallbackSoulCoreAttack(uint16_t level, uint16_t plus_value, uint8_t rank, uint8_t rarity) noexcept {
    const uint32_t lv   = std::clamp<uint32_t>(level, 1u, 300u);
    const uint32_t plus = std::min<uint32_t>(plus_value, 200u);
    const uint32_t rk   = std::min<uint32_t>(rank, 5u);
    const uint32_t rar  = std::min<uint32_t>(rarity, 5u);
    // Smooth curve matching Nioh 3 Soul Core attack progression (~20 at Lv1 .. ~190 at Lv180+20 Rank 5)
    const double base = 18.0 + static_cast<double>(lv) * 0.55 +
                        static_cast<double>(plus) * 2.20 +
                        static_cast<double>(rk) * 4.50 +
                        static_cast<double>(rar) * 3.00;
    return static_cast<uint32_t>(std::max<long long>(1LL, std::llround(base)));
}

uint32_t ComputeFallbackSoulCoreDefense(uint16_t level, uint16_t plus_value, uint8_t rank, uint8_t rarity) noexcept {
    const uint32_t lv   = std::clamp<uint32_t>(level, 1u, 300u);
    const uint32_t plus = std::min<uint32_t>(plus_value, 200u);
    const uint32_t rk   = std::min<uint32_t>(rank, 5u);
    const uint32_t rar  = std::min<uint32_t>(rarity, 5u);
    const double base = 16.0 + static_cast<double>(lv) * 0.50 +
                        static_cast<double>(plus) * 2.00 +
                        static_cast<double>(rk) * 4.00 +
                        static_cast<double>(rar) * 2.50;
    return static_cast<uint32_t>(std::max<long long>(1LL, std::llround(base)));
}

namespace {

[[nodiscard]] std::string WideToUtf8(const wchar_t* wstr) {
    if (!wstr || wstr[0] == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed - 1), '\0');
    (void)WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed, nullptr, nullptr);
    // Trim leading/trailing ASCII whitespace
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\r' || out.back() == '\n')) {
        out.pop_back();
    }
    std::size_t lead = 0u;
    while (lead < out.size() && (out[lead] == ' ' || out[lead] == '\t')) {
        ++lead;
    }
    if (lead > 0u) {
        out.erase(0u, lead);
    }
    return out;
}

[[nodiscard]] const char* DeriveScalingTierLabel(float mult) noexcept {
    if (mult >= 1.45f) return "S+ \xE6\xAD\xA6\xE5\x99\xA8\xE5\x90\x8C\xE6\xAD\xA5"; // S+ 武器同步
    if (mult >= 1.15f) return "S \xE6\xAD\xA6\xE5\x99\xA8\xE8\x81\x94\xE5\x8A\xA8";  // S 武器联动
    if (mult >= 0.95f) return "A \xE6\xAD\xA6\xE5\x99\xA8\xE8\x81\x94\xE5\x8A\xA8";  // A 武器联动
    return "B \xE9\xAD\x82\xE6\xA0\xB8\xE5\x9F\xBA\xE5\x87\x86";                     // B 魂核基准
}

[[nodiscard]] const char* DeriveScalingTierLabelEn(float mult) noexcept {
    if (mult >= 1.45f) return "S+ Weapon Sync";
    if (mult >= 1.15f) return "S Weapon Link";
    if (mult >= 0.95f) return "A Weapon Link";
    return "B Core Base";
}

} // namespace

OwnedCoreView OwnedSoulCoreItem::ToOwnedCoreView(
    const SoulCoreCatalog& catalog,
    float                  dmg_scale_mult) const {
    OwnedCoreView v{};
    v.instance_uid       = instance_uid;
    v.inv_slot_idx       = inv_slot_idx;
    v.soul_core_id       = soul_core_id;
    v.summon_chara_id    = summon_chara_id;
    v.item_id            = item_id;
    v.level              = level;
    v.plus_value         = plus_value;
    v.rarity             = rarity;
    v.attack             = attack;
    v.defense            = defense;
    v.dmg_scale_mult     = dmg_scale_mult;
    v.is_in_onmyobox     = is_in_onmyobox;
    v.perk_lines         = perk_lines;
    v.perk_count         = std::min<uint8_t>(perk_count, 3u);
    v.scaling_tier_label    = DeriveScalingTierLabel(dmg_scale_mult);
    v.scaling_tier_label_en = DeriveScalingTierLabelEn(dmg_scale_mult);

    const SoulCoreConfig* cfg = catalog.FindBySoulCoreId(soul_core_id);
    if (!cfg && summon_chara_id != 0u) {
        cfg = catalog.FindBySummonCharaId(summon_chara_id);
    }
    if (cfg) {
        v.reiryoku_cost_int = cfg->reiryoku_cost;
        v.is_morph          = (cfg->mode == CoreMode::Morph);
        v.is_steerable      = cfg->allow_steer;
        v.is_refined        = cfg->is_refined;
        v.has_life_drain    = cfg->has_kasha_life_drain;
        v.name_zh           = cfg->name_zh;
        v.name_en           = cfg->name_en;
        v.summary_zh        = cfg->summary_zh;
        v.summary_en        = cfg->summary_en;
    } else {
        v.reiryoku_cost_int = 40u;
        v.is_morph          = true;
        v.is_steerable      = false;
        v.is_refined        = IsTop10RefinedSoulCoreId(soul_core_id);
        v.has_life_drain    = (soul_core_id == 589u);
        v.name_en           = "SoulCore #" + std::to_string(soul_core_id);
        v.name_zh           = v.name_en;
        v.summary_en        = BuildDefaultSoulCoreSummaryEn(soul_core_id, v.name_en, true);
    }
    return v;
}

namespace {

// Pure-C POD used inside SEH blocks (zero C++ destructors!)
struct RawBagHeader {
    const uint8_t* save_inv        = nullptr;
    const uint8_t* bag_base        = nullptr;
    void*          item_data_table = nullptr;
    void*          se_type_table   = nullptr;
    uint32_t       capacity        = 0u;
    int32_t        onmyo_slots[kSaveOnmyoBoxSlotCount]{-1, -1, -1, -1, -1, -1, -1, -1};
};

struct RawScannedCoreSlot {
    bool                  valid               = false;
    const void*           live_item_ptr       = nullptr;
    uint8_t               raw_bytes[kMainBagSlotStride]{};
    uint64_t              instance_uid        = 0u;
    int32_t               inv_slot_idx        = -1;
    uint16_t              item_id             = 0u;
    uint32_t              soul_core_id        = 0u;
    uint32_t              summon_chara_id     = 0u;
    uint16_t              level               = 1u;
    uint16_t              base_drop_level     = 1u;
    uint16_t              plus_value          = 0u;
    uint32_t              familiarity_xp      = 0u;
    uint8_t               rank                = 0u;
    uint32_t              flags               = 0u;
    uint32_t              acquire_order_id    = 0u;
    uint8_t               rarity              = 0u;
    uint32_t              attack              = 0u;
    uint32_t              defense             = 0u;
    bool                  used_fallback_stats = false;
    SoulCoreSpecialEffect effects[kItemInstanceEffectCount]{};
    uint32_t              active_effect_count = 0u;
    wchar_t               perk_names_w[3][160]{};
    wchar_t               perk_vals_w[3][40]{};
    uint8_t               perk_count          = 0u;
};

bool SehReadBagHeader(const OwnedInventoryApi* api, RawBagHeader* out) noexcept {
    __try {
        if (!api || !out || !api->p_g_inventory_manager || !api->p_g_res_manager ||
            !api->fn_get_item_data || !api->fn_get_sc0186_by_item_id) {
            return false;
        }
        const auto* inv_mgr = static_cast<const uint8_t*>(*api->p_g_inventory_manager);
        const auto* res_mgr = static_cast<const uint8_t*>(*api->p_g_res_manager);
        if (!inv_mgr || !res_mgr) {
            return false;
        }
        const auto* save_inv = *reinterpret_cast<const uint8_t* const*>(inv_mgr + 0x00u);
        void* item_tbl = *reinterpret_cast<void* const*>(res_mgr + 0x68u);
        void* se_tbl   = *reinterpret_cast<void* const*>(res_mgr + 0xA8u);
        if (!save_inv || !item_tbl) {
            return false;
        }
        const uint64_t raw_cap = *reinterpret_cast<const uint64_t*>(save_inv + kMainBagCapacityFieldOffset);
        if (raw_cap == 0u || raw_cap > 10000u) {
            return false;
        }
        out->save_inv        = save_inv;
        out->bag_base        = save_inv + kMainBagBaseOffset;
        out->item_data_table = item_tbl;
        out->se_type_table   = se_tbl;
        out->capacity        = static_cast<uint32_t>(raw_cap > kMainBagMaxCapacity ? kMainBagMaxCapacity : raw_cap);

        const auto* onmyo_arr = reinterpret_cast<const int32_t*>(save_inv + kSaveOnmyoBoxSlotsOffset);
        for (std::size_t k = 0u; k < kSaveOnmyoBoxSlotCount; ++k) {
            out->onmyo_slots[k] = onmyo_arr[k];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadSingleBagSlot(
    const OwnedInventoryApi* api,
    const RawBagHeader*      hdr,
    uint32_t                 slot_idx,
    RawScannedCoreSlot*      out) noexcept {
    __try {
        const uint8_t* slot = hdr->bag_base + static_cast<std::size_t>(slot_idx) * kMainBagSlotStride;
        const uint16_t item_id = *reinterpret_cast<const uint16_t*>(slot + 0x00u);
        if (item_id == 0u) {
            return false;
        }

        const auto* item_data = static_cast<const uint8_t*>(api->fn_get_item_data(hdr->item_data_table, item_id));
        if (!item_data) {
            return false;
        }
        if (item_data[kItemDataCategoryOffset] != kItemCategorySoulCore) {
            return false;
        }

        const auto* sc0186 = static_cast<const uint8_t*>(api->fn_get_sc0186_by_item_id(item_id));
        if (!sc0186) {
            return false;
        }

        const uint32_t soul_core_id = *reinterpret_cast<const uint32_t*>(sc0186 + 0x00u);
        const uint32_t yang_seal_id = *reinterpret_cast<const uint32_t*>(sc0186 + 0x18u);
        if (yang_seal_id == 0u) {
            // Skip cut content (e.g., Snowclops sc=312 has yang_seal_id == 0)
            return false;
        }

        uint32_t summon_chara_id = 0u;
        const auto* seal_data = static_cast<const uint8_t*>(
            api->fn_get_item_data(hdr->item_data_table, static_cast<uint16_t>(yang_seal_id)));
        if (seal_data) {
            summon_chara_id = *reinterpret_cast<const uint32_t*>(seal_data + 0x54u);
        }

        uint16_t level        = *reinterpret_cast<const uint16_t*>(slot + 0x06u);
        if (api->fn_item_get_level) {
            const uint16_t native_lv = api->fn_item_get_level(slot);
            if (native_lv > 0u) {
                level = native_lv;
            }
        }
        const uint16_t base_drop_lv = *reinterpret_cast<const uint16_t*>(slot + 0x08u);
        const uint16_t plus_val     = *reinterpret_cast<const uint16_t*>(slot + 0x0Au);
        const uint32_t fam_xp       = *reinterpret_cast<const uint32_t*>(slot + 0x14u);
        const uint32_t flags        = *reinterpret_cast<const uint32_t*>(slot + 0x18u);
        const uint32_t acq_order    = *reinterpret_cast<const uint32_t*>(slot + 0x1Cu);
        uint64_t       uid          = *reinterpret_cast<const uint64_t*>(slot + 0x28u);
        uint8_t        rarity       = slot[0x30u];
        if (rarity == 0xFFu) {
            rarity = 0u;
        } else if (rarity > 5u) {
            rarity = 5u;
        }
        if (uid == 0u || uid == 0xFFFFFFFFFFFFFFFFULL) {
            // Stable synthetic key when an older/mocked ItemInstance has unset UID
            const uint32_t disc = (acq_order != 0u) ? acq_order : (slot_idx + 1u);
            uid = 0x8000000000000000ULL |
                  (static_cast<uint64_t>(item_id) << 32u) |
                  static_cast<uint64_t>(disc);
        }

        uint8_t rank = 0u;
        if (api->fn_get_fam_tier) {
            const uint32_t r = api->fn_get_fam_tier(slot);
            rank = static_cast<uint8_t>(r > 5u ? 5u : r);
        } else {
            rank = ComputeFallbackSoulCoreRank(fam_xp);
        }

        uint32_t atk = 0u;
        uint32_t def = 0u;
        bool used_fallback = false;
        if (api->fn_calc_attack) {
            atk = api->fn_calc_attack(item_data, slot);
        }
        if (api->fn_calc_defense) {
            def = api->fn_calc_defense(item_data, slot);
        }
        if (atk == 0u) {
            atk = ComputeFallbackSoulCoreAttack(level, plus_val, rank, rarity);
            used_fallback = true;
        }
        if (def == 0u) {
            def = ComputeFallbackSoulCoreDefense(level, plus_val, rank, rarity);
            used_fallback = true;
        }

        uint32_t eff_cnt = 0u;
        uint8_t  perk_cnt = 0u;
        const bool can_format_perks =
            (hdr->se_type_table != nullptr) &&
            (api->fn_se_get_type_id != nullptr) &&
            (api->fn_se_get_type_row != nullptr) &&
            (api->fn_se_format_name_w != nullptr) &&
            (api->fn_se_format_value_w != nullptr);

        for (std::size_t e = 0u; e < kItemInstanceEffectCount; ++e) {
            const uint8_t* ep = slot + kItemInstanceEffectsOffset + e * kItemInstanceEffectStride;
            SoulCoreSpecialEffect se{};
            se.effect_type_id = *reinterpret_cast<const uint16_t*>(ep + 0x00u);
            se.effect_row_id  = *reinterpret_cast<const int32_t*>(ep + 0x04u);
            se.effect_value   = *reinterpret_cast<const int32_t*>(ep + 0x08u);
            se.roll_percent   = ep[0x0Cu];
            se.icon_group     = static_cast<uint8_t>(ep[0x0Du] & 0x3Fu);
            se.effect_flags   = ep[0x0Eu];

            const uint16_t roll_row_u16 = *reinterpret_cast<const uint16_t*>(ep + 0x04u);
            if (can_format_perks && roll_row_u16 != 0u && roll_row_u16 != 0xFFFFu) {
                const uint16_t resolved_type = api->fn_se_get_type_id(ep);
                if (resolved_type != 0u) {
                    se.effect_type_id = resolved_type;
                    if (perk_cnt < 3u) {
                        void* se_row = api->fn_se_get_type_row(hdr->se_type_table, resolved_type);
                        if (se_row) {
                            out->perk_names_w[perk_cnt][0] = L'\0';
                            out->perk_vals_w[perk_cnt][0]  = L'\0';
                            api->fn_se_format_name_w(se_row, out->perk_names_w[perk_cnt], 160u);
                            api->fn_se_format_value_w(se_row, out->perk_vals_w[perk_cnt], 40u, se.effect_value);
                            if (out->perk_names_w[perk_cnt][0] != L'\0') {
                                ++perk_cnt;
                            }
                        }
                    }
                }
            }

            out->effects[e] = se;
            if (se.IsPresent() || (roll_row_u16 != 0u && roll_row_u16 != 0xFFFFu)) {
                ++eff_cnt;
            }
        }

        out->valid               = true;
        out->live_item_ptr       = slot;
        std::memcpy(out->raw_bytes, slot, kMainBagSlotStride);
        out->instance_uid        = uid;
        out->inv_slot_idx        = static_cast<int32_t>(slot_idx);
        out->item_id             = item_id;
        out->soul_core_id        = soul_core_id;
        out->summon_chara_id     = summon_chara_id;
        out->level               = (level > 0u) ? level : 1u;
        out->base_drop_level     = base_drop_lv;
        out->plus_value          = plus_val;
        out->familiarity_xp      = fam_xp;
        out->rank                = rank;
        out->flags               = flags;
        out->acquire_order_id    = acq_order;
        out->rarity              = rarity;
        out->attack              = atk;
        out->defense             = def;
        out->used_fallback_stats = used_fallback;
        out->active_effect_count = eff_cnt;
        out->perk_count          = perk_cnt;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

[[nodiscard]] bool IsBetterOwnedCandidate(
    const OwnedSoulCoreItem& cand,
    const OwnedSoulCoreItem& current_best) noexcept {
    if (cand.level != current_best.level) {
        return cand.level > current_best.level;
    }
    if (cand.plus_value != current_best.plus_value) {
        return cand.plus_value > current_best.plus_value;
    }
    if (cand.attack != current_best.attack) {
        return cand.attack > current_best.attack;
    }
    if (cand.rarity != current_best.rarity) {
        return cand.rarity > current_best.rarity;
    }
    if (cand.rank != current_best.rank) {
        return cand.rank > current_best.rank;
    }
    return cand.instance_uid < current_best.instance_uid;
}

[[nodiscard]] uint64_t HashMix64(uint64_t h, uint64_t v) noexcept {
    h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6u) + (h >> 2u);
    return h;
}

} // namespace

void OwnedSoulCoreInventory::Clear() noexcept {
    items_.clear();
    by_uid_.clear();
    best_by_sc_id_.clear();
    by_inv_slot_.clear();
    fingerprint_     = 0u;
    last_scan_valid_ = false;
}

bool OwnedSoulCoreInventory::RefreshFromGame(
    const OwnedInventoryApi& api,
    const SoulCoreCatalog&   catalog) noexcept {
    RawBagHeader hdr{};
    if (!SehReadBagHeader(&api, &hdr)) {
        last_scan_valid_ = false;
        return false;
    }

    std::vector<OwnedSoulCoreItem> scanned;
    try {
        scanned.reserve(128u);
        for (uint32_t i = 0u; i < hdr.capacity; ++i) {
            RawScannedCoreSlot raw{};
            if (!SehReadSingleBagSlot(&api, &hdr, i, &raw) || !raw.valid) {
                continue;
            }

            // Cross-check against 84-core catalog to guarantee cut cores are never exposed
            const SoulCoreConfig* cat = catalog.FindBySoulCoreId(raw.soul_core_id);
            if (!cat && raw.summon_chara_id != 0u) {
                cat = catalog.FindBySummonCharaId(raw.summon_chara_id);
            }
            if (cat && !cat->usable) {
                continue;
            }
            const uint32_t resolved_chara =
                (raw.summon_chara_id != 0u) ? raw.summon_chara_id : (cat ? cat->summon_chara_id : 0u);
            if (resolved_chara == 0u) {
                continue;
            }

            OwnedSoulCoreItem item{};
            item.instance_uid        = raw.instance_uid;
            item.inv_slot_idx        = raw.inv_slot_idx;
            item.item_id             = raw.item_id;
            item.soul_core_id        = cat ? cat->soul_core_id : raw.soul_core_id;
            item.summon_chara_id     = resolved_chara;
            item.level               = raw.level;
            item.base_drop_level     = raw.base_drop_level;
            item.plus_value          = raw.plus_value;
            item.familiarity_xp      = raw.familiarity_xp;
            item.rank                = raw.rank;
            item.flags               = raw.flags;
            item.acquire_order_id    = raw.acquire_order_id;
            item.rarity              = raw.rarity;
            item.attack              = raw.attack;
            item.defense             = raw.defense;
            item.used_fallback_stats = raw.used_fallback_stats;
            item.live_item_ptr       = raw.live_item_ptr;
            item.has_raw_item_bytes  = true;
            std::memcpy(item.raw_item_bytes.data(), raw.raw_bytes, kMainBagSlotStride);
            item.active_effect_count = raw.active_effect_count;
            for (std::size_t e = 0u; e < kItemInstanceEffectCount; ++e) {
                item.effects[e] = raw.effects[e];
            }
            uint8_t out_perks = 0u;
            for (uint8_t p = 0u; p < raw.perk_count && p < 3u; ++p) {
                std::string name_utf8 = WideToUtf8(raw.perk_names_w[p]);
                std::string val_utf8  = WideToUtf8(raw.perk_vals_w[p]);
                if (name_utf8.empty()) {
                    continue;
                }
                if (!val_utf8.empty()) {
                    item.perk_lines[out_perks] = name_utf8 + " " + val_utf8;
                } else {
                    item.perk_lines[out_perks] = std::move(name_utf8);
                }
                // Detect Yokai Ability Damage / Soul Core damage bonus perks safely
                const auto& line = item.perk_lines[out_perks];
                if (line.find("Yokai Ability Damage") != std::string::npos ||
                    line.find("\xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE4\xBC\xA4\xE5\xAE\xB3") != std::string::npos ||
                    line.find("\xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE3\x83\x80\xE3\x83\xA1\xE3\x83\xBC\xE3\x82\xB8") != std::string::npos) {
                    const std::size_t pct_pos = val_utf8.find('%');
                    if (pct_pos != std::string::npos) {
                        char* endp = nullptr;
                        const float parsed_pct = std::strtof(val_utf8.c_str(), &endp);
                        if (endp != val_utf8.c_str() && std::isfinite(parsed_pct) && parsed_pct > 0.0f) {
                            item.yad_perk_bonus_pct = std::min(35.0f, item.yad_perk_bonus_pct + parsed_pct);
                        }
                    }
                }
                ++out_perks;
            }
            item.perk_count = out_perks;
            for (std::size_t s = 0u; s < kSaveOnmyoBoxSlotCount; ++s) {
                if (hdr.onmyo_slots[s] == item.inv_slot_idx) {
                    item.is_in_onmyobox = true;
                    break;
                }
            }
            scanned.push_back(item);
        }
    } catch (...) {
        last_scan_valid_ = false;
        return false;
    }

    items_ = std::move(scanned);
    RebuildIndices();
    last_scan_valid_ = true;
    return true;
}

void OwnedSoulCoreInventory::SetItemsForTesting(std::vector<OwnedSoulCoreItem> items) {
    items_ = std::move(items);
    RebuildIndices();
    last_scan_valid_ = true;
}

void OwnedSoulCoreInventory::RebuildIndices() noexcept {
    try {
        by_uid_.clear();
        best_by_sc_id_.clear();
        by_inv_slot_.clear();
        uint64_t fp = 0xCBF29CE484222325ULL;
        fp = HashMix64(fp, static_cast<uint64_t>(items_.size()));
        for (std::size_t i = 0u; i < items_.size(); ++i) {
            const auto& it = items_[i];
            by_uid_[it.instance_uid] = i;
            if (it.inv_slot_idx >= 0) {
                by_inv_slot_[it.inv_slot_idx] = i;
            }
            const auto b_it = best_by_sc_id_.find(it.soul_core_id);
            if (b_it == best_by_sc_id_.end() || IsBetterOwnedCandidate(it, items_[b_it->second])) {
                best_by_sc_id_[it.soul_core_id] = i;
            }
            fp = HashMix64(fp, it.instance_uid);
            fp = HashMix64(fp, (static_cast<uint64_t>(it.soul_core_id) << 32u) |
                               (static_cast<uint64_t>(it.level) << 16u) |
                               static_cast<uint64_t>(it.plus_value));
            fp = HashMix64(fp, (static_cast<uint64_t>(it.attack) << 32u) |
                               (static_cast<uint64_t>(it.rank) << 8u) |
                               static_cast<uint64_t>(it.rarity));
            fp = HashMix64(fp, it.is_in_onmyobox ? 1ULL : 0ULL);
        }
        fingerprint_ = fp;
    } catch (...) {
    }
}

const OwnedSoulCoreItem* OwnedSoulCoreInventory::FindByInstanceUid(uint64_t instance_uid) const noexcept {
    if (instance_uid == 0u) {
        return nullptr;
    }
    const auto it = by_uid_.find(instance_uid);
    if (it == by_uid_.end() || it->second >= items_.size()) {
        return nullptr;
    }
    return &items_[it->second];
}

const OwnedSoulCoreItem* OwnedSoulCoreInventory::FindBestBySoulCoreId(uint32_t soul_core_id) const noexcept {
    const auto it = best_by_sc_id_.find(soul_core_id);
    if (it == best_by_sc_id_.end() || it->second >= items_.size()) {
        return nullptr;
    }
    return &items_[it->second];
}

const OwnedSoulCoreItem* OwnedSoulCoreInventory::FindByInvSlot(int32_t inv_slot_idx) const noexcept {
    if (inv_slot_idx < 0) {
        return nullptr;
    }
    const auto it = by_inv_slot_.find(inv_slot_idx);
    if (it == by_inv_slot_.end() || it->second >= items_.size()) {
        return nullptr;
    }
    return &items_[it->second];
}

std::vector<OwnedCoreView> OwnedSoulCoreInventory::BuildOwnedCoreViews(
    const SoulCoreCatalog& catalog,
    float (*compute_dmg_mult_fn)(const OwnedSoulCoreItem&, const PluginConfig&) noexcept,
    const PluginConfig&    cfg) const {
    std::vector<OwnedCoreView> views;
    views.reserve(items_.size());
    for (const auto& item : items_) {
        const float mult = compute_dmg_mult_fn ? compute_dmg_mult_fn(item, cfg) : 1.0f;
        views.push_back(item.ToOwnedCoreView(catalog, mult));
    }
    return views;
}

} // namespace yokai
