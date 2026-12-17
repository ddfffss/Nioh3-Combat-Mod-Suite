#include "summon_and_reiryoku.hpp"
#include "loadout_store.hpp"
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
#include <cstring>

namespace yokai {

void SummonReiryokuApi::BindFromResolved(const ResolvedAddresses& r) noexcept {
    fn_get_local_player      = reinterpret_cast<GetLocalPlayerActorFn>(r.Addr(AobId::GetLocalPlayerActor));
    fn_get_equip_data        = reinterpret_cast<GetPlayerEquipDataFn>(r.Addr(AobId::GetPlayerEquipData));
    fn_get_onmyo_box_slot    = reinterpret_cast<GetOnmyoBoxSlotFn>(r.Addr(AobId::GetOnmyoBoxSlot));
    fn_get_onmyo_slot_save   = reinterpret_cast<GetOnmyoBoxSlotFromSaveFn>(r.Addr(AobId::GetOnmyoBoxSlotFromSave));
    fn_get_item_data         = reinterpret_cast<GetItemDataFn>(r.Addr(AobId::GetItemData));
    fn_get_sc0186_by_item_id = reinterpret_cast<GetSoulCore0186ByItemIdFn>(r.Addr(AobId::GetSoulCore0186ByItemId));
    fn_get_active_gauge      = reinterpret_cast<ReiryokuMgr_GetActiveGaugeFn>(r.Addr(AobId::ReiryokuMgr_GetActiveGauge));
    fn_gauge_set_value       = reinterpret_cast<ReiryokuGauge_SetValueFn>(r.Addr(AobId::ReiryokuGauge_SetValue));
    fn_add_reiryoku          = reinterpret_cast<ReiryokuMgr_AddReiryokuFn>(r.Addr(AobId::ReiryokuMgr_AddReiryoku));
    fn_sub_reiryoku          = reinterpret_cast<ReiryokuMgr_SubReiryokuFn>(r.Addr(AobId::ReiryokuMgr_SubReiryoku));
    fn_request_load_asset    = reinterpret_cast<RequestLoadCharacterAssetFn>(r.Addr(AobId::RequestLoadCharacterAsset));
    fn_unload_asset          = reinterpret_cast<UnloadCharacterAssetFn>(r.Addr(AobId::UnloadCharacterAsset));
    fn_is_asset_loaded       = reinterpret_cast<IsCharacterAssetLoadedFn>(r.Addr(AobId::IsCharacterAssetLoaded));
    fn_spawn_child_summon    = reinterpret_cast<SpawnChildSummonFn>(r.Addr(AobId::SpawnChildSummon));
    fn_spawn_child_object    = reinterpret_cast<SpawnChildObjectFn>(r.Addr(AobId::SpawnChildObject));
    fn_update_child_summons  = reinterpret_cast<UpdateChildSummonsFn>(r.Addr(AobId::UpdateChildSummons));
    fn_has_active_summon     = reinterpret_cast<HasActiveChildSummonFn>(r.Addr(AobId::HasActiveChildSummon));
    fn_get_child_slot_entry  = reinterpret_cast<GetChildSlotEntryFn>(r.Addr(AobId::GetChildSlotEntry));
    fn_get_child_character   = reinterpret_cast<GetChildCharacterFn>(r.Addr(AobId::GetChildCharacter));
    fn_despawn_child_slot    = reinterpret_cast<DespawnChildSlotFn>(r.Addr(AobId::DespawnChildSlot));
    fn_effect_play_on_char   = reinterpret_cast<Effect_PlayOnCharFn>(r.Addr(AobId::Effect_PlayOnChar));

    p_g_res_manager       = reinterpret_cast<void**>(r.addr_g_res_manager);
    p_g_inventory_manager = reinterpret_cast<void**>(r.addr_g_inventory_manager);
}

namespace {

constexpr uint32_t kChildSummonSlotBase  = kYokaiChildSlotBase; // 0x10..0x13 (isolated from vanilla 使役符 0x18..0x1B!)
constexpr uint8_t  kVanillaChildSlotBase = 0x18u;               // Vanilla 使役符 child slots 0x18..0x1B

// ---------------------------------------------------------------------------
// Pure-C SEH Wrappers (zero C++ objects with destructors -> /W4 /WX clean)
// ---------------------------------------------------------------------------

struct RawOnmyoSlotRead {
    bool     ok              = false;
    uint32_t soul_core_id    = 0;
    uint32_t yang_seal_id    = 0;
    uint32_t summon_chara_id = 0;
};

bool SehReadOnmyoSlot(
    const SummonReiryokuApi* api,
    void*                    player_actor,
    uint8_t                  slot_idx,
    RawOnmyoSlotRead*        out) noexcept {
    __try {
        if (!api || !out || slot_idx >= 8u) {
            return false;
        }
        uint16_t sc_item_id = 0u;

        // Primary path: live PlayerData -> GetPlayerEquipData -> OnmyoBox (+0x7D8) -> GetOnmyoBoxSlot (+0x80)
        if (player_actor && api->fn_get_equip_data && api->fn_get_onmyo_box_slot) {
            auto* pdata = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3A0);
            if (pdata) {
                auto* equip_data = static_cast<uint8_t*>(api->fn_get_equip_data(pdata));
                if (equip_data) {
                    auto* onmyo_box = *reinterpret_cast<uint8_t* const*>(equip_data + 0x7D8);
                    if (onmyo_box) {
                        void* slot_ptr = api->fn_get_onmyo_box_slot(onmyo_box + 0x80, slot_idx);
                        if (slot_ptr) {
                            sc_item_id = *reinterpret_cast<const uint16_t*>(slot_ptr);
                        }
                    }
                }
            }
        }

        // Fallback path: Save inventory reader GetOnmyoBoxSlotFromSave (0x005529D8)
        if (sc_item_id == 0u && api->fn_get_onmyo_slot_save && api->p_g_inventory_manager) {
            void* inv_mgr = *api->p_g_inventory_manager;
            if (inv_mgr) {
                void* save_slot = api->fn_get_onmyo_slot_save(inv_mgr, slot_idx);
                if (save_slot) {
                    sc_item_id = *reinterpret_cast<const uint16_t*>(save_slot);
                }
            }
        }

        if (sc_item_id == 0u || !api->fn_get_sc0186_by_item_id) {
            return false;
        }

        auto* sc0186 = static_cast<uint8_t*>(api->fn_get_sc0186_by_item_id(sc_item_id));
        if (!sc0186) {
            return false;
        }

        const uint32_t soul_core_id = *reinterpret_cast<const uint32_t*>(sc0186 + 0x00);
        const uint32_t yang_seal_id = *reinterpret_cast<const uint32_t*>(sc0186 + 0x18);
        if (yang_seal_id == 0u) {
            // Cut content (e.g., Snowclops row 33) has yang_seal_id == 0
            return false;
        }

        uint32_t summon_chara_id = 0u;
        if (api->fn_get_item_data && api->p_g_res_manager) {
            auto* res_mgr = static_cast<uint8_t*>(*api->p_g_res_manager);
            if (res_mgr) {
                void* item_tbl = *reinterpret_cast<void* const*>(res_mgr + 0x68);
                if (item_tbl) {
                    auto* seal_data = static_cast<uint8_t*>(
                        api->fn_get_item_data(item_tbl, static_cast<uint16_t>(yang_seal_id)));
                    if (seal_data) {
                        summon_chara_id = *reinterpret_cast<const uint32_t*>(seal_data + 0x54);
                    }
                }
            }
        }

        out->ok              = true;
        out->soul_core_id    = soul_core_id;
        out->yang_seal_id    = yang_seal_id;
        out->summon_chara_id = summon_chara_id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadReiryoku(const SummonReiryokuApi* api, void* player_actor, float* out_cur, float* out_max,
                     ReiryokuSource* identity) noexcept {
    __try {
        if (!api || !api->fn_get_active_gauge || !player_actor) {
            return false;
        }
        auto* pdata = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3A0);
        if (!pdata) {
            return false;
        }
        auto* gauge = static_cast<uint8_t*>(api->fn_get_active_gauge(pdata + 0x1D8));
        if (!gauge) {
            return false;
        }
        if (identity) {
            *identity = {reinterpret_cast<uintptr_t>(pdata + 0x1D8), reinterpret_cast<uintptr_t>(gauge)};
        }
        *out_cur = *reinterpret_cast<const float*>(gauge + 0x00);
        *out_max = *reinterpret_cast<const float*>(gauge + 0x04);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSubReiryoku(const SummonReiryokuApi* api, void* player_actor, float cost) noexcept {
    __try {
        if (!api || !api->fn_sub_reiryoku || !player_actor) {
            return false;
        }
        auto* pdata = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3A0);
        if (!pdata) {
            return false;
        }
        api->fn_sub_reiryoku(pdata + 0x1D8, cost);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehRequestLoadAsset(const SummonReiryokuApi* api, uint32_t chara_id) noexcept {
    __try {
        if (api && api->fn_request_load_asset && chara_id != 0u) {
            api->fn_request_load_asset(chara_id, 1, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehUnloadAsset(const SummonReiryokuApi* api, uint32_t chara_id) noexcept {
    __try {
        if (api && api->fn_unload_asset && chara_id != 0u) {
            api->fn_unload_asset(chara_id, 1, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehIsAssetLoaded(const SummonReiryokuApi* api, uint32_t chara_id) noexcept {
    __try {
        if (!api || !api->fn_is_asset_loaded || chara_id == 0u) {
            return false;
        }
        return api->fn_is_asset_loaded(chara_id, 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

CombatStyle SehReadPlayerCombatStyle(void* player_actor) noexcept {
    __try {
        if (!player_actor) {
            return CombatStyle::Samurai;
        }
        const auto* pd = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x3A0u);
        if (!pd) {
            return CombatStyle::Samurai;
        }
        return ((*reinterpret_cast<const int32_t*>(pd + 0x2470u) & 1) != 0)
                   ? CombatStyle::Ninja
                   : CombatStyle::Samurai;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return CombatStyle::Samurai;
    }
}

bool SehGetActionCompAndLogic(void* player_actor, void** out_action_comp, void** out_player_logic) noexcept {
    __try {
        if (!player_actor) {
            return false;
        }
        auto* action_comp = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(player_actor) + 0x3B0);
        if (!action_comp) {
            return false;
        }
        auto* player_logic = *reinterpret_cast<void* const*>(action_comp + 0x08);
        if (!player_logic) {
            return false;
        }
        *out_action_comp  = action_comp;
        *out_player_logic = player_logic;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct SlotStatusSnapshot {
    bool     occupied        = false;
    int32_t  pending_req     = -1;
    void*    live_char       = nullptr;
    uint32_t chara_id        = 0u;
    uint32_t child_state_8a4 = 0u;
};

bool SehInspectHardwareChildSlot(
    const SummonReiryokuApi* api,
    void*                    player_logic,
    uint8_t                  hw_slot,
    SlotStatusSnapshot*      out) noexcept {
    __try {
        if (!api || !api->fn_get_child_slot_entry || !player_logic || !out) {
            return false;
        }
        *out = SlotStatusSnapshot{};
        auto* entry = static_cast<uint8_t*>(
            api->fn_get_child_slot_entry(player_logic, static_cast<uint32_t>(hw_slot)));
        if (!entry) {
            return true;
        }
        const int32_t pending_req = *reinterpret_cast<const int32_t*>(entry + 0x64);
        void* live_char = api->fn_get_child_character ? api->fn_get_child_character(entry) : nullptr;
        uint32_t state_8a4 = 0u;
        if (live_char != nullptr) {
            state_8a4 = *reinterpret_cast<const uint32_t*>(
                reinterpret_cast<const uint8_t*>(live_char) + 0x8B8u);
        }
        out->pending_req     = pending_req;
        out->live_char       = live_char;
        out->occupied        = (pending_req >= 0) || (live_char != nullptr);
        out->chara_id        = *reinterpret_cast<const uint32_t*>(entry + 0x60);
        out->child_state_8a4 = state_8a4;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehInspectChildSlot(
    const SummonReiryokuApi* api,
    void*                    player_logic,
    uint8_t                  slot_0_3,
    SlotStatusSnapshot*      out) noexcept {
    if (slot_0_3 >= 4u) {
        return false;
    }
    return SehInspectHardwareChildSlot(
        api, player_logic, static_cast<uint8_t>(kChildSummonSlotBase + slot_0_3), out);
}

bool SehDespawnChildSlot(const SummonReiryokuApi* api, void* player_logic, uint8_t slot_0_3) noexcept {
    __try {
        if (!api || !api->fn_despawn_child_slot || !player_logic || slot_0_3 >= 4u) {
            return false;
        }
        api->fn_despawn_child_slot(player_logic, kChildSummonSlotBase + slot_0_3);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehBuildSpawnMatAndSpawn(
    const SummonReiryokuApi* api,
    void*                    player_actor,
    void*                    action_comp,
    void*                    player_logic,
    uint32_t                 summon_chara_id,
    uint8_t                  slot_0_3,
    bool                     override_yaw,
    float                    override_yaw_rad) noexcept {
    __try {
        if (!api || (!api->fn_spawn_child_object && !api->fn_spawn_child_summon) ||
            !player_actor || !action_comp || !player_logic || slot_0_3 >= 4u) {
            return false;
        }
        auto* p = static_cast<const uint8_t*>(player_actor);
        alignas(16) Vec4 pos{};
        std::memcpy(&pos, p + 0x110, sizeof(Vec4));

        alignas(16) float spawn_mat[16]{};
        if (override_yaw && std::isfinite(override_yaw_rad)) {
            SummonReiryokuManager::BuildYawSpawnMatrix(override_yaw_rad, pos, spawn_mat);
        } else {
            std::memcpy(spawn_mat, p + 0x120, 64u);
            // Enforce clean rigid SE(3) rotation rows (0..2) and world pos from actor+0x110
            spawn_mat[3]  = 0.0f;
            spawn_mat[7]  = 0.0f;
            spawn_mat[11] = 0.0f;
            spawn_mat[12] = pos.x;
            spawn_mat[13] = pos.y;
            spawn_mat[14] = pos.z;
            spawn_mat[15] = 1.0f;
        }

        // v4.1 Bug 2A & 3A: Direct SpawnChildObject_682C00 into player-unused isolated slots 0x10..0x13
        // with direct init_action = 0x0C52 (zero collision with vanilla 使役符 0x18..0x1B, zero 0x0000 boot frame!)
        if (api->fn_spawn_child_object) {
            api->fn_spawn_child_object(
                player_logic,
                summon_chara_id,
                spawn_mat,
                nullptr,
                kChildSummonSlotBase + slot_0_3,
                -1,
                kYokaiChildInitAction,
                0u,
                -1,
                0u,
                1u);
        } else {
            api->fn_spawn_child_summon(action_comp, summon_chara_id, spawn_mat, kYokaiChildInitAction, slot_0_3);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SehGetLocalReiryokuMgr(const SummonReiryokuApi* api) noexcept {
    __try {
        if (!api || !api->fn_get_local_player) {
            return nullptr;
        }
        auto* player = static_cast<uint8_t*>(api->fn_get_local_player(0u));
        if (!player) {
            return nullptr;
        }
        auto* pdata = *reinterpret_cast<uint8_t* const*>(player + 0x3A0);
        return pdata ? (pdata + 0x1D8) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// AssetPreloadTracker (Strictly 1:1 Ref-Counted)
// ---------------------------------------------------------------------------

void AssetPreloadTracker::SyncDesiredSet(
    const SummonReiryokuApi&  api,
    std::span<const uint32_t> desired_chara_ids) noexcept {
    // Deduplicate desired set (small fixed cap <= 8)
    uint32_t dedup[8]{};
    std::size_t dedup_count = 0u;
    for (const uint32_t id : desired_chara_ids) {
        if (id == 0u || dedup_count >= 8u) {
            continue;
        }
        bool seen = false;
        for (std::size_t j = 0; j < dedup_count; ++j) {
            if (dedup[j] == id) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            dedup[dedup_count++] = id;
        }
    }

    // 1. Request load for any desired id not currently tracked
    for (std::size_t i = 0; i < dedup_count; ++i) {
        const uint32_t id = dedup[i];
        if (!IsTracked(id)) {
            SehRequestLoadAsset(&api, id);
            try {
                tracked_.push_back(id);
            } catch (...) {
                // If allocation fails, immediately balance the refcount
                SehUnloadAsset(&api, id);
            }
        }
    }

    // 2. Unload any previously tracked id no longer in desired set
    std::size_t write_idx = 0u;
    for (std::size_t i = 0; i < tracked_.size(); ++i) {
        const uint32_t id = tracked_[i];
        bool keep = false;
        for (std::size_t j = 0; j < dedup_count; ++j) {
            if (dedup[j] == id) {
                keep = true;
                break;
            }
        }
        if (keep) {
            tracked_[write_idx++] = id;
        } else {
            SehUnloadAsset(&api, id);
        }
    }
    tracked_.resize(write_idx);
}

void AssetPreloadTracker::EnsureRequested(const SummonReiryokuApi& api, uint32_t chara_id) noexcept {
    if (chara_id == 0u || IsTracked(chara_id)) {
        return;
    }
    SehRequestLoadAsset(&api, chara_id);
    try {
        tracked_.push_back(chara_id);
    } catch (...) {
        SehUnloadAsset(&api, chara_id);
    }
}

void AssetPreloadTracker::UnloadAll(const SummonReiryokuApi& api) noexcept {
    for (const uint32_t id : tracked_) {
        SehUnloadAsset(&api, id);
    }
    tracked_.clear();
}

bool AssetPreloadTracker::IsTracked(uint32_t chara_id) const noexcept {
    for (const uint32_t id : tracked_) {
        if (id == chara_id) {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// SummonReiryokuManager
// ---------------------------------------------------------------------------

void SummonReiryokuManager::ResetTracking(const SummonReiryokuApi& api, bool unload_assets) noexcept {
    if (unload_assets) {
        preloader_.UnloadAll(api);
    }
    slot_spawn_seq_.fill(0u);
    slot_chara_id_.fill(0u);
    slot_active_frames_.fill(0u);
    next_spawn_seq_      = 0u;
    next_slot_cursor_    = 0u;
    empty_preload_polls_ = 0u;
}

ResolvedSlotCore SummonReiryokuManager::ResolveSlotCoreForStyle(
    const SummonReiryokuApi&      api,
    void*                         player_actor,
    CombatStyle                   style,
    uint8_t                       slot_idx,
    const PluginConfig&           cfg,
    const SoulCoreCatalog&        catalog,
    const LoadoutStore*           loadout,
    const OwnedSoulCoreInventory* owned_inv) const noexcept {
    ResolvedSlotCore result{};
    result.slot_idx = slot_idx;
    if (slot_idx >= 4u) {
        return result;
    }

    auto attach_owned_stats = [&](const OwnedSoulCoreItem* item) noexcept {
        if (!item) {
            return;
        }
        result.has_owned_stats    = true;
        result.instance_uid       = item->instance_uid;
        result.level              = item->level;
        result.plus_value         = item->plus_value;
        result.rank               = item->rank;
        result.rarity             = item->rarity;
        result.attack             = item->attack;
        result.defense            = item->defense;
        result.yad_perk_bonus_pct = item->yad_perk_bonus_pct;
        result.live_item_ptr      = item->live_item_ptr;
        result.has_raw_item_bytes = item->has_raw_item_bytes;
        if (item->has_raw_item_bytes) {
            std::memcpy(result.raw_item_bytes, item->raw_item_bytes.data(), sizeof(result.raw_item_bytes));
        }
    };

    // 1. Check INI manual slot override first (> 0 overrides everything)
    const uint32_t override_id = cfg.slot_override_core_id[slot_idx];
    if (override_id > 0u) {
        const SoulCoreConfig* entry = catalog.FindByOverrideId(override_id);
        if (entry && entry->usable && entry->summon_chara_id != 0u) {
            result.valid             = true;
            result.from_ini_override = true;
            result.soul_core_id      = entry->soul_core_id;
            result.summon_chara_id   = entry->summon_chara_id;
            result.config            = *entry;
            if (owned_inv && owned_inv->LastScanValid()) {
                attach_owned_stats(owned_inv->FindBestBySoulCoreId(entry->soul_core_id));
            }
        }
        return result;
    }

    // 2. Check Independent Style LoadoutStore (slots 0..2, STRICTLY owned-only!)
    if (loadout != nullptr && slot_idx < 3u) {
        const auto& lslot = loadout->State().Profile(style).slots[slot_idx];
        if (lslot.configured) {
            if (!lslot.IsEquipped()) {
                return result; // Explicitly unequipped in Shrine Attunement Menu
            }
            const OwnedSoulCoreItem* owned = nullptr;
            if (owned_inv != nullptr && owned_inv->LastScanValid()) {
                owned = owned_inv->FindByInstanceUid(lslot.instance_uid);
                if (!owned && lslot.soul_core_id != 0u) {
                    owned = owned_inv->FindBestBySoulCoreId(lslot.soul_core_id);
                }
                if (!owned) {
                    // Strict owned-only guard: never allow casting an unowned core!
                    return result;
                }
            }
            const uint32_t sc_id = owned ? owned->soul_core_id : lslot.soul_core_id;
            const SoulCoreConfig* entry = catalog.FindBySoulCoreId(sc_id);
            if (!entry && owned && owned->summon_chara_id != 0u) {
                entry = catalog.FindBySummonCharaId(owned->summon_chara_id);
            }
            if (!entry || !entry->usable) {
                return result;
            }
            const uint32_t chara_id =
                (owned && owned->summon_chara_id != 0u) ? owned->summon_chara_id : entry->summon_chara_id;
            if (chara_id == 0u) {
                return result;
            }
            result.valid           = true;
            result.from_loadout    = true;
            result.soul_core_id    = entry->soul_core_id;
            result.summon_chara_id = chara_id;
            result.config          = *entry;
            result.config.summon_chara_id = chara_id;
            if (owned) {
                attach_owned_stats(owned);
            } else {
                result.instance_uid = lslot.instance_uid;
            }
            return result;
        }
    }

    // 3. Backward-compatible fallback: live Onmyo Box (0=Yang1, 1=Yang2, 2=Yin1, 3=Yin2) with save fallback
    RawOnmyoSlotRead raw{};
    if (!SehReadOnmyoSlot(&api, player_actor, slot_idx, &raw) || !raw.ok) {
        return result;
    }

    const auto* entry = catalog.FindBySoulCoreId(raw.soul_core_id);
    if (!entry && raw.summon_chara_id != 0u) {
        entry = catalog.FindBySummonCharaId(raw.summon_chara_id);
    }

    if (entry) {
        if (!entry->usable) {
            return result; // Explicitly skip cut Snowclops or user-disabled cores
        }
        const uint32_t chara_id = (raw.summon_chara_id != 0u) ? raw.summon_chara_id : entry->summon_chara_id;
        if (chara_id == 0u) {
            return result;
        }
        result.valid           = true;
        result.soul_core_id    = entry->soul_core_id;
        result.summon_chara_id = chara_id;
        result.config          = *entry;
        result.config.summon_chara_id = chara_id;
        if (owned_inv && owned_inv->LastScanValid()) {
            attach_owned_stats(owned_inv->FindBestBySoulCoreId(entry->soul_core_id));
        }
        return result;
    }

    // Unknown custom core ID with valid summon_chara_id: construct safe default morph config
    if (raw.summon_chara_id != 0u) {
        result.valid                    = true;
        result.soul_core_id             = raw.soul_core_id;
        result.summon_chara_id          = raw.summon_chara_id;
        result.config.soul_core_id      = raw.soul_core_id;
        result.config.summon_chara_id   = raw.summon_chara_id;
        result.config.usable            = true;
        result.config.mode              = CoreMode::Morph;
        result.config.sync_position      = true;
        result.config.allow_steer        = false;
        result.config.reiryoku_cost      = 40u;
        result.config.early_cancel_frame = 12u;
        if (owned_inv && owned_inv->LastScanValid()) {
            attach_owned_stats(owned_inv->FindBestBySoulCoreId(raw.soul_core_id));
        }
    }
    return result;
}

ResolvedSlotCore SummonReiryokuManager::ResolveSlotCore(
    const SummonReiryokuApi&      api,
    void*                         player_actor,
    uint8_t                       slot_idx,
    const PluginConfig&           cfg,
    const SoulCoreCatalog&        catalog,
    const LoadoutStore*           loadout,
    const OwnedSoulCoreInventory* owned_inv) const noexcept {
    const CombatStyle live_style = SehReadPlayerCombatStyle(player_actor);
    return ResolveSlotCoreForStyle(api, player_actor, live_style, slot_idx, cfg, catalog, loadout, owned_inv);
}

void SummonReiryokuManager::SyncEquippedPreloads(
    const SummonReiryokuApi&      api,
    void*                         player_actor,
    const PluginConfig&           cfg,
    const SoulCoreCatalog&        catalog,
    const LoadoutStore*           loadout,
    const OwnedSoulCoreInventory* owned_inv) noexcept {
    uint32_t desired[8]{};
    std::size_t count = 0u;
    auto add_unique = [&](uint32_t cid) noexcept {
        if (cid == 0u || count >= 8u) {
            return;
        }
        for (std::size_t i = 0u; i < count; ++i) {
            if (desired[i] == cid) {
                return;
            }
        }
        desired[count++] = cid;
    };

    const uint8_t slot_limit = (cfg.use_legacy_v2_keybinds && cfg.enable_slot4_lt_a) ? 4u : 3u;
    if (loadout != nullptr) {
        // Wave 9 Zero-Latency Dual-Style Preload: preload all distinct cores across BOTH Samurai & Ninja (up to 6)!
        const CombatStyle styles[2] = {CombatStyle::Samurai, CombatStyle::Ninja};
        for (CombatStyle st : styles) {
            for (uint8_t s = 0; s < slot_limit; ++s) {
                const auto resolved = ResolveSlotCoreForStyle(api, player_actor, st, s, cfg, catalog, loadout, owned_inv);
                if (resolved.valid && resolved.summon_chara_id != 0u) {
                    add_unique(resolved.summon_chara_id);
                }
            }
        }
    } else {
        for (uint8_t s = 0; s < slot_limit; ++s) {
            const auto resolved = ResolveSlotCore(api, player_actor, s, cfg, catalog, loadout, owned_inv);
            if (resolved.valid && resolved.summon_chara_id != 0u) {
                add_unique(resolved.summon_chara_id);
            }
        }
    }
    // Debounce transient all-empty OnmyoBox reads (e.g., mid style-switch/UI hiccup) so a 1-poll glitch
    // NEVER unloads hot Soul Core assets and triggers a 15-30f [CAST WAIT] stall!
    if (count == 0u && preloader_.TrackedCount() > 0u) {
        if (++empty_preload_polls_ < 4u) {
            return;
        }
    } else {
        empty_preload_polls_ = 0u;
    }
    preloader_.SyncDesiredSet(api, std::span<const uint32_t>(desired, count));
}

ReiryokuSnapshot SummonReiryokuManager::ReadReiryoku(const SummonReiryokuApi& api, void* player_actor) noexcept {
    ReiryokuSnapshot snap{};
    if (SehReadReiryoku(&api, player_actor, &snap.current, &snap.max, &snap.source)) {
        snap.valid = true;
    }
    return snap;
}

bool SummonReiryokuManager::CanAffordReiryoku(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    float                    cost,
    ReiryokuSnapshot*        out_snap) noexcept {
    const auto snap = ReadReiryoku(api, player_actor);
    if (out_snap) {
        *out_snap = snap;
    }
    if (!snap.valid || snap.max <= 0.0f) {
        return false;
    }
    if (cost <= 0.0f) {
        return true;
    }
    return (snap.current + 1e-3f) >= cost;
}

bool SummonReiryokuManager::CanAffordReiryokuInt(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    uint32_t                 cost_int,
    float                    cost_scale,
    ReiryokuSnapshot*        out_snap) noexcept {
    const float internal_cost = ComputeFixedReiryokuCostInternal(cost_int, cost_scale);
    return CanAffordReiryoku(api, player_actor, internal_cost, out_snap);
}

bool SummonReiryokuManager::DeductReiryoku(const SummonReiryokuApi& api, void* player_actor, float cost) noexcept {
    if (cost <= 0.0f) {
        return true;
    }
    return SehSubReiryoku(&api, player_actor, cost);
}

// Only reached by the observed guardian path. Keep the P1 soul-core payment path intact.
ReiryokuDebitStatus SummonReiryokuManager::TryDeductReiryoku(
    const SummonReiryokuApi& api, void* player_actor, float cost,
    ReiryokuDebitObservation* out, const ReiryokuSource* expected_source) noexcept {
    ReiryokuDebitObservation local{};
    auto& obs = out ? *out : local;
    obs = {};
    obs.requested = cost;
    const auto before = ReadReiryoku(api, player_actor);
    obs.readable_before = before.valid && std::isfinite(before.current) &&
        std::isfinite(before.max) && before.current >= 0.0f && before.max > 0.0f;
    if (!obs.readable_before) return obs.status;
    obs.source = before.source;
    obs.before = before.current;
    obs.max = before.max;
    if (!std::isfinite(cost) || cost < 0.0f || before.current < cost ||
        (expected_source && !obs.source.SameAs(*expected_source))) return obs.status;
    if (cost == 0.0f) {
        obs.status = ReiryokuDebitStatus::Confirmed;
        return obs.status;
    }
    const float expected = before.current - cost;
    if (!api.fn_sub_reiryoku || expected >= before.current) return obs.status;
    obs.attempted = true;
    obs.status = ReiryokuDebitStatus::Unconfirmed;
    const bool submitted = DeductReiryoku(api, player_actor, cost);
    const auto after = ReadReiryoku(api, player_actor);
    obs.readable_after = after.valid && std::isfinite(after.current) && std::isfinite(after.max) &&
        after.current >= 0.0f && after.max > 0.0f;
    if (obs.readable_after) {
        obs.after = after.current;
        obs.post_max = after.max;
        obs.same_gauge = before.source.SameAs(after.source);
        if (submitted && obs.same_gauge && before.max == after.max && after.current == expected) {
            obs.status = ReiryokuDebitStatus::Confirmed;
        }
    }
    return obs.status;
}

bool SummonReiryokuManager::DeductReiryokuInt(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    uint32_t                 cost_int,
    float                    cost_scale) noexcept {
    const float internal_cost = ComputeFixedReiryokuCostInternal(cost_int, cost_scale);
    return DeductReiryoku(api, player_actor, internal_cost);
}

void SummonReiryokuManager::HandleAddReiryokuMidHook(
    SafetyHookContext&       ctx,
    const SummonReiryokuApi& api,
    const PluginConfig&      cfg) noexcept {
    const float scale = cfg.reiryoku_gain_bonus_scale;
    if (scale == 1.0f || scale <= 0.0f) {
        return;
    }
    void* local_rmgr = SehGetLocalReiryokuMgr(&api);
    if (!local_rmgr || reinterpret_cast<void*>(ctx.rcx) != local_rmgr) {
        return;
    }
    if (ctx.xmm1.f32[0] > 0.0f) {
        ctx.xmm1.f32[0] *= scale;
    }
    if (ctx.xmm2.f32[0] > 0.0f) {
        ctx.xmm2.f32[0] *= scale;
    }
}

bool SummonReiryokuManager::IsAssetReadyOrRequest(const SummonReiryokuApi& api, uint32_t chara_id) noexcept {
    if (chara_id == 0u) {
        return false;
    }
    if (SehIsAssetLoaded(&api, chara_id)) {
        return true;
    }
    preloader_.EnsureRequested(api, chara_id);
    return false;
}

void SummonReiryokuManager::BuildYawSpawnMatrix(float yaw_rad, const Vec4& pos, float (&out_mat)[16]) noexcept {
    // Verified against Nioh3.exe Mat4_FromYaw (0x005ECE50) & Char_GetYawRad (0x00356018):
    // Row-vector convention (v' = v * M) with +Z forward (sin(yaw), 0, cos(yaw)):
    //   Row 0 (Right):   [ cos(yaw), 0, -sin(yaw), 0 ]
    //   Row 1 (Up):      [ 0,        1,  0,        0 ]
    //   Row 2 (Forward): [ sin(yaw), 0,  cos(yaw), 0 ]
    //   Row 3 (Pos):     [ pos.x,    pos.y, pos.z, 1 ]
    const float c = std::cos(yaw_rad);
    const float s = std::sin(yaw_rad);
    out_mat[0]  = c;
    out_mat[1]  = 0.0f;
    out_mat[2]  = -s;
    out_mat[3]  = 0.0f;
    out_mat[4]  = 0.0f;
    out_mat[5]  = 1.0f;
    out_mat[6]  = 0.0f;
    out_mat[7]  = 0.0f;
    out_mat[8]  = s;
    out_mat[9]  = 0.0f;
    out_mat[10] = c;
    out_mat[11] = 0.0f;
    out_mat[12] = pos.x;
    out_mat[13] = pos.y;
    out_mat[14] = pos.z;
    out_mat[15] = 1.0f;
}

SpawnSummonResult SummonReiryokuManager::SpawnDirectChildSummon(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    uint32_t                 summon_chara_id,
    uint8_t                  protected_morph_slot,
    bool                     override_yaw,
    float                    override_yaw_rad,
    uint8_t                  avoid_slot) noexcept {
    SpawnSummonResult res{};
    if (!player_actor) {
        res.status = SpawnSummonStatus::InvalidInput;
        return res;
    }
    if (summon_chara_id == 0u) {
        res.status = SpawnSummonStatus::UnusableCore;
        return res;
    }
    if (!IsAssetReadyOrRequest(api, summon_chara_id)) {
        res.status = SpawnSummonStatus::AssetNotLoaded;
        return res;
    }

    void* action_comp  = nullptr;
    void* player_logic = nullptr;
    if (!SehGetActionCompAndLogic(player_actor, &action_comp, &player_logic)) {
        res.status = SpawnSummonStatus::InternalError;
        return res;
    }

    SlotStatusSnapshot slots[4]{};
    for (uint8_t s = 0; s < 4u; ++s) {
        if (!SehInspectChildSlot(&api, player_logic, s, &slots[s])) {
            res.status = SpawnSummonStatus::InternalError;
            return res;
        }
        if (!slots[s].occupied) {
            slot_spawn_seq_[s]     = 0u;
            slot_chara_id_[s]      = 0u;
            slot_active_frames_[s] = 0u;
        }
    }

    // 1. Same-charaId recast caveat: despawn any existing non-protected slot holding the same charaId first,
    //    then prefer spawning into a DIFFERENT free slot (round-robin) so DespawnChildSlot & SpawnChildSummon
    //    never collide on the exact same hardware slot on the same frame!
    uint8_t chosen = 0xFFu;
    uint8_t despawned_same_slot = 0xFFu;
    for (uint8_t s = 0; s < 4u; ++s) {
        if (s == protected_morph_slot) {
            continue;
        }
        if (slots[s].occupied && slots[s].chara_id == summon_chara_id) {
            SehDespawnChildSlot(&api, player_logic, s);
            slots[s].occupied      = false;
            slot_spawn_seq_[s]     = 0u;
            slot_chara_id_[s]      = 0u;
            slot_active_frames_[s] = 0u;
            despawned_same_slot = s;
            res.despawned_slot      = s;
            res.replaced_same_chara = true;
            break;
        }
    }

    // 2. Choose first free slot in round-robin order (avoiding just-flushed/just-despawned slots on pass 1)
    if (chosen == 0xFFu) {
        for (int pass = 0; pass < 2 && chosen == 0xFFu; ++pass) {
            for (uint8_t k = 0; k < 4u; ++k) {
                const uint8_t s = static_cast<uint8_t>((next_slot_cursor_ + k) & 3u);
                if (s == protected_morph_slot) {
                    continue;
                }
                if (pass == 0 && (s == avoid_slot || s == despawned_same_slot)) {
                    continue;
                }
                if (!slots[s].occupied) {
                    chosen = s;
                    break;
                }
            }
        }
    }

    // 3. Otherwise all 4 slots are occupied -> evict the oldest non-protected slot cleanly
    if (chosen == 0xFFu) {
        uint64_t oldest_seq = UINT64_MAX;
        for (uint8_t s = 0; s < 4u; ++s) {
            if (s == protected_morph_slot) {
                continue;
            }
            if (slot_spawn_seq_[s] < oldest_seq) {
                oldest_seq = slot_spawn_seq_[s];
                chosen = s;
            }
        }
        if (chosen == 0xFFu) {
            chosen = 0u;
        }
        SehDespawnChildSlot(&api, player_logic, chosen);
        res.despawned_slot = chosen;
        res.evicted = true;
    }

    if (!SehBuildSpawnMatAndSpawn(
            &api,
            player_actor,
            action_comp,
            player_logic,
            summon_chara_id,
            chosen,
            override_yaw,
            override_yaw_rad)) {
        res.status = SpawnSummonStatus::InternalError;
        return res;
    }

    slot_spawn_seq_[chosen]     = ++next_spawn_seq_;
    slot_chara_id_[chosen]      = summon_chara_id;
    slot_active_frames_[chosen] = 0u;
    next_slot_cursor_           = static_cast<uint8_t>((chosen + 1u) & 3u);
    res.status   = SpawnSummonStatus::Success;
    res.slot_0_3 = chosen;
    return res;
}

bool SummonReiryokuManager::HasAnyActiveVanillaChildSlot(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    bool*                    out_inspection_ok) noexcept {
    if (out_inspection_ok != nullptr) {
        *out_inspection_ok = false;
    }
    void* action_comp  = nullptr;
    void* player_logic = nullptr;
    if (!player_actor || !SehGetActionCompAndLogic(player_actor, &action_comp, &player_logic)) {
        return false;
    }
    bool any_active = false;
    for (uint8_t s = 0u; s < 4u; ++s) {
        SlotStatusSnapshot snap{};
        if (!SehInspectHardwareChildSlot(
                &api, player_logic, static_cast<uint8_t>(kVanillaChildSlotBase + s), &snap)) {
            return false;
        }
        if (snap.pending_req >= 0 || snap.live_char != nullptr) {
            any_active = true;
        }
    }
    if (out_inspection_ok != nullptr) {
        *out_inspection_ok = true;
    }
    return any_active;
}

void SummonReiryokuManager::DespawnSlot(const SummonReiryokuApi& api, void* player_actor, uint8_t slot_0_3) noexcept {
    void* action_comp  = nullptr;
    void* player_logic = nullptr;
    if (slot_0_3 < 4u && SehGetActionCompAndLogic(player_actor, &action_comp, &player_logic)) {
        SehDespawnChildSlot(&api, player_logic, slot_0_3);
    }
}

void SummonReiryokuManager::UpdateFinishedSummons(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    uint8_t                  exclude_slot_0_3,
    uint8_t                  exclude_slot2_0_3,
    uint8_t                  exclude_mask) noexcept {
    void* action_comp  = nullptr;
    void* player_logic = nullptr;
    if (!player_actor || !SehGetActionCompAndLogic(player_actor, &action_comp, &player_logic)) {
        return;
    }
    for (uint8_t s = 0u; s < 4u; ++s) {
        if (s == exclude_slot_0_3 || s == exclude_slot2_0_3 ||
            (exclude_mask & static_cast<uint8_t>(1u << s)) != 0u) {
            slot_active_frames_[s] = 0u;
            continue;
        }
        SlotStatusSnapshot snap{};
        if (!SehInspectChildSlot(&api, player_logic, s, &snap)) {
            continue;
        }
        if (snap.live_char != nullptr && snap.child_state_8a4 == 2u) {
            (void)SehDespawnChildSlot(&api, player_logic, s);
            slot_active_frames_[s] = 0u;
        } else if (!IsChildSlotActive(snap.pending_req, snap.live_char, snap.child_state_8a4)) {
            slot_active_frames_[s] = 0u;
        } else {
            if (slot_active_frames_[s] < kStuckChildTimeoutFrames) {
                ++slot_active_frames_[s];
            }
            if (slot_active_frames_[s] == kStuckChildTimeoutFrames) {
                if (snap.live_char != nullptr) {
                    (void)SehDespawnChildSlot(&api, player_logic, s);
                }
                slot_active_frames_[s] = kStuckChildTimeoutFrames + 1u;
            }
        }
    }
}

bool SummonReiryokuManager::HasActiveYokaiChild(
    const SummonReiryokuApi& api,
    void*                    player_actor,
    uint8_t                  exclude_slot_0_3,
    uint8_t*                 out_active_slot,
    uint8_t                  exclude_slot2_0_3,
    uint8_t                  exclude_mask) const noexcept {
    void* action_comp  = nullptr;
    void* player_logic = nullptr;
    if (!player_actor || !SehGetActionCompAndLogic(player_actor, &action_comp, &player_logic)) {
        return false;
    }
    for (uint8_t s = 0u; s < 4u; ++s) {
        if (s == exclude_slot_0_3 || s == exclude_slot2_0_3 ||
            (exclude_mask & static_cast<uint8_t>(1u << s)) != 0u) {
            continue;
        }
        if (slot_active_frames_[s] >= kStuckChildTimeoutFrames) {
            continue;
        }
        SlotStatusSnapshot snap{};
        if (SehInspectChildSlot(&api, player_logic, s, &snap) &&
            IsChildSlotActive(snap.pending_req, snap.live_char, snap.child_state_8a4)) {
            if (out_active_slot != nullptr) {
                *out_active_slot = s;
            }
            return true;
        }
    }
    return false;
}

} // namespace yokai
