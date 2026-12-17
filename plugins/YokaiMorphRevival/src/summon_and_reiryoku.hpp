#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "aob_resolver.hpp"
#include "config_and_catalog.hpp"
#include "safetyhook.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

class OwnedSoulCoreInventory;
class LoadoutStore;
struct OwnedSoulCoreItem;

struct alignas(16) Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};
static_assert(sizeof(Vec4) == 16 && alignof(Vec4) == 16);

// v4.1 Bug 2A & 3A: Isolated player-unused child slots 0x10..0x13 (ZERO collision with vanilla 使役符 0x18..0x1B!)
// and direct init_action = 0x0C52 (ZERO S[0] 0x0000 boot frame!)
inline constexpr uint32_t kYokaiChildSlotBase   = 0x10u;
inline constexpr uint32_t kYokaiChildInitAction = 0x0C52u;

using SpawnChildObjectFn = void(__fastcall*)(
    void*        playerActionFSM,
    uint32_t     charaParamId,
    const float* worldMat4x4,
    const void*  optStructOrNull,
    uint32_t     childSlot,
    int32_t      p6,
    uint32_t     initActionId,
    uint8_t      p8,
    int32_t      p9,
    uint8_t      p10,
    uint8_t      autoDespawn);

// Native function pointer signatures (verified against Nioh3.exe Steam v2.02.0)
using GetLocalPlayerActorFn        = void*(__fastcall*)(uint32_t playerIdx);
using GetPlayerEquipDataFn         = void*(__fastcall*)(void* playerData);
using GetOnmyoBoxSlotFn            = void*(__fastcall*)(void* slotsBase, uint8_t slotIdx);
using GetOnmyoBoxSlotFromSaveFn    = void*(__fastcall*)(void* g_inventoryManager, uint8_t slotIdx);
using GetItemDataFn                = void*(__fastcall*)(void* resMgr_68, uint16_t itemId);
using GetSoulCore0186ByItemIdFn    = void*(__fastcall*)(uint16_t itemId);
using ReiryokuMgr_GetActiveGaugeFn = void*(__fastcall*)(void* reiryokuMgr);
using ReiryokuGauge_SetValueFn     = void(__fastcall*)(void* gauge, float newVal);
using ReiryokuMgr_AddReiryokuFn    = void(__fastcall*)(void* reiryokuMgr, float baseDelta, float bonusDelta, bool useSkillMult);
using ReiryokuMgr_SubReiryokuFn    = void(__fastcall*)(void* reiryokuMgr, float deductAmount);
using RequestLoadCharacterAssetFn  = void(__fastcall*)(uint32_t charaId, int32_t mode, int32_t unk);
using UnloadCharacterAssetFn       = void(__fastcall*)(uint32_t charaId, int32_t mode, int32_t unk);
using IsCharacterAssetLoadedFn     = bool(__fastcall*)(uint32_t charaId, uint8_t unk);
using SpawnChildSummonFn           = void(__fastcall*)(void* actionComp, uint32_t charaId, const float* mat4, uint32_t actionId, uint8_t summonSlot0_3);
using UpdateChildSummonsFn         = void(__fastcall*)(void* actionComp);
using HasActiveChildSummonFn       = bool(__fastcall*)(void* actionComp);
using GetChildSlotEntryFn          = void*(__fastcall*)(void* playerLogic, uint32_t childSlot);
using GetChildCharacterFn          = void*(__fastcall*)(void* childSlotEntry);
using DespawnChildSlotFn           = void(__fastcall*)(void* playerLogic, uint32_t childSlot);
using Effect_PlayOnCharFn          = void(__fastcall*)(void* charEffectComp, uint32_t effectId, uint32_t slot);

struct SummonReiryokuApi {
    GetLocalPlayerActorFn        fn_get_local_player       = nullptr;
    GetPlayerEquipDataFn         fn_get_equip_data         = nullptr;
    GetOnmyoBoxSlotFn            fn_get_onmyo_box_slot     = nullptr;
    GetOnmyoBoxSlotFromSaveFn    fn_get_onmyo_slot_save    = nullptr;
    GetItemDataFn                fn_get_item_data          = nullptr;
    GetSoulCore0186ByItemIdFn    fn_get_sc0186_by_item_id  = nullptr;
    ReiryokuMgr_GetActiveGaugeFn fn_get_active_gauge       = nullptr;
    ReiryokuGauge_SetValueFn     fn_gauge_set_value        = nullptr;
    ReiryokuMgr_AddReiryokuFn    fn_add_reiryoku           = nullptr;
    ReiryokuMgr_SubReiryokuFn    fn_sub_reiryoku           = nullptr;
    RequestLoadCharacterAssetFn  fn_request_load_asset     = nullptr;
    UnloadCharacterAssetFn       fn_unload_asset           = nullptr;
    IsCharacterAssetLoadedFn     fn_is_asset_loaded        = nullptr;
    SpawnChildSummonFn           fn_spawn_child_summon     = nullptr;
    SpawnChildObjectFn           fn_spawn_child_object     = nullptr;
    UpdateChildSummonsFn         fn_update_child_summons   = nullptr;
    HasActiveChildSummonFn       fn_has_active_summon      = nullptr;
    GetChildSlotEntryFn          fn_get_child_slot_entry   = nullptr;
    GetChildCharacterFn          fn_get_child_character    = nullptr;
    DespawnChildSlotFn           fn_despawn_child_slot     = nullptr;
    Effect_PlayOnCharFn          fn_effect_play_on_char    = nullptr;

    void** p_g_res_manager       = nullptr;
    void** p_g_inventory_manager = nullptr;

    void BindFromResolved(const ResolvedAddresses& resolved) noexcept;
};

struct ResolvedSlotCore {
    bool           valid              = false;
    bool           from_ini_override  = false;
    bool           from_loadout       = false;
    bool           has_owned_stats    = false;
    uint8_t        slot_idx           = 0;
    uint32_t       soul_core_id       = 0;
    uint32_t       summon_chara_id    = 0;
    uint64_t       instance_uid       = 0u;
    uint16_t       level              = 1u;
    uint16_t       plus_value         = 0u;
    uint8_t        rank               = 0u;
    uint8_t        rarity             = 0u;
    uint32_t       attack             = 0u;
    uint32_t       defense            = 0u;
    float          yad_perk_bonus_pct = 0.0f;
    const void*    live_item_ptr      = nullptr;
    uint8_t        raw_item_bytes[0xF0]{};
    bool           has_raw_item_bytes = false;
    SoulCoreConfig config{};
};

// Opaque equality tokens for comparing observations on the game thread.
// Never dereference a stored token or emit it into a diagnostic log.
struct ReiryokuSource {
    uintptr_t manager = 0u;
    uintptr_t gauge = 0u;
    [[nodiscard]] bool SameAs(const ReiryokuSource& rhs) const noexcept {
        return manager && gauge && manager == rhs.manager && gauge == rhs.gauge;
    }
};

struct ReiryokuSnapshot {
    bool  valid   = false;
    float current = 0.0f;
    float max     = 0.0f;

    ReiryokuSource source{};

    [[nodiscard]] uint32_t CurrentInt() const noexcept { return ReiryokuInternalToInt(current); }
    [[nodiscard]] uint32_t MaxInt() const noexcept { return ReiryokuInternalToInt(max); }
};

// An unconfirmed native debit may already have mutated the gauge. Do not retry
// it or compensate blindly. Only Confirmed permits the cast to be committed.
enum class ReiryokuDebitStatus : uint8_t { Confirmed, Rejected, Unconfirmed };

// Internal units only. A missing post-read must never imply a zero balance.
// Only the source identity of the pre-debit sample is used for later comparisons.
struct ReiryokuDebitObservation {
    float before = 0.0f;
    float after = 0.0f;
    float max = 0.0f;
    float post_max = 0.0f;
    float requested = 0.0f;
    ReiryokuSource source{};
    ReiryokuDebitStatus status = ReiryokuDebitStatus::Rejected;
    bool readable_before = false;
    bool readable_after = false;
    bool same_gauge = false;
    bool attempted = false;
};

enum class SpawnSummonStatus : uint8_t {
    Success = 0,
    InvalidInput,
    UnusableCore,
    AssetNotLoaded,
    InternalError,
};

struct SpawnSummonResult {
    SpawnSummonStatus status              = SpawnSummonStatus::InvalidInput;
    uint8_t           slot_0_3            = 0xFFu;
    uint8_t           despawned_slot      = 0xFFu;
    bool              evicted             = false;
    bool              replaced_same_chara = false;
};

// Strictly 1:1 ref-counted background preloader for equipped Yokai character assets.
class AssetPreloadTracker {
public:
    void SyncDesiredSet(const SummonReiryokuApi& api, std::span<const uint32_t> desired_chara_ids) noexcept;
    void EnsureRequested(const SummonReiryokuApi& api, uint32_t chara_id) noexcept;
    void UnloadAll(const SummonReiryokuApi& api) noexcept;

    [[nodiscard]] bool IsTracked(uint32_t chara_id) const noexcept;
    [[nodiscard]] std::size_t TrackedCount() const noexcept { return tracked_.size(); }
    [[nodiscard]] const std::vector<uint32_t>& TrackedIds() const noexcept { return tracked_; }

private:
    std::vector<uint32_t> tracked_;
};

// Manages Onmyo Box reads, Reiryoku gauge, ref-counted preloading, and 4-slot concurrent ChildSummon spawning.
class SummonReiryokuManager {
public:
    void ResetTracking(const SummonReiryokuApi& api, bool unload_assets) noexcept;

    // Reads slot 0..3 for an explicit CombatStyle honoring INI overrides -> LoadoutStore -> OnmyoBox fallback.
    [[nodiscard]] ResolvedSlotCore ResolveSlotCoreForStyle(
        const SummonReiryokuApi&      api,
        void*                         player_actor,
        CombatStyle                   style,
        uint8_t                       slot_idx,
        const PluginConfig&           cfg,
        const SoulCoreCatalog&        catalog,
        const LoadoutStore*           loadout   = nullptr,
        const OwnedSoulCoreInventory* owned_inv = nullptr) const noexcept;

    // Reads slot 0..3 using the live player's CombatStyle (Samurai when player_actor == nullptr).
    [[nodiscard]] ResolvedSlotCore ResolveSlotCore(
        const SummonReiryokuApi&      api,
        void*                         player_actor,
        uint8_t                       slot_idx,
        const PluginConfig&           cfg,
        const SoulCoreCatalog&        catalog,
        const LoadoutStore*           loadout   = nullptr,
        const OwnedSoulCoreInventory* owned_inv = nullptr) const noexcept;

    // Polls equipped active slots (0..2, plus 3 if legacy EnableSlot4LTA) and syncs ref-counted preloads.
    void SyncEquippedPreloads(
        const SummonReiryokuApi&      api,
        void*                         player_actor,
        const PluginConfig&           cfg,
        const SoulCoreCatalog&        catalog,
        const LoadoutStore*           loadout   = nullptr,
        const OwnedSoulCoreInventory* owned_inv = nullptr) noexcept;

    // Reiryoku gauge helpers (v4.0: fixed integer economy, 5.0f internal == 1 displayed)
    [[nodiscard]] static ReiryokuSnapshot ReadReiryoku(const SummonReiryokuApi& api, void* player_actor) noexcept;
    [[nodiscard]] static bool CanAffordReiryoku(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        float                    cost,
        ReiryokuSnapshot*        out_snap = nullptr) noexcept;
    [[nodiscard]] static bool CanAffordReiryokuInt(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        uint32_t                 cost_int,
        float                    cost_scale = 1.0f,
        ReiryokuSnapshot*        out_snap   = nullptr) noexcept;
    [[nodiscard]] static ReiryokuDebitStatus TryDeductReiryoku(
        const SummonReiryokuApi& api, void* player_actor, float cost,
        ReiryokuDebitObservation* out = nullptr,
        const ReiryokuSource* expected_source = nullptr) noexcept;
    static bool DeductReiryoku(const SummonReiryokuApi& api, void* player_actor, float cost) noexcept;
    static bool DeductReiryokuInt(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        uint32_t                 cost_int,
        float                    cost_scale = 1.0f) noexcept;

    // Optional ReiryokuGainBonusScale mid-hook callback at ReiryokuMgr_AddReiryoku (0x00623E88).
    static void HandleAddReiryokuMidHook(
        SafetyHookContext&       ctx,
        const SummonReiryokuApi& api,
        const PluginConfig&      cfg) noexcept;

    // Checks whether `chara_id` assets are currently loaded (and requests load if missing).
    [[nodiscard]] bool IsAssetReadyOrRequest(const SummonReiryokuApi& api, uint32_t chara_id) noexcept;

    // Spawns `summon_chara_id` into one of the 4 isolated Yokai child slots (0..3 -> 0x10..0x13)
    // via direct SpawnChildObject_682C00(init_action=0x0C52) with ZERO vanilla 使役符 (0x18..0x1B) collision!
    // When `override_yaw` is true, builds the verified Nioh 3 row-major Y-rotation matrix for `override_yaw_rad`.
    [[nodiscard]] SpawnSummonResult SpawnDirectChildSummon(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        uint32_t                 summon_chara_id,
        uint8_t                  protected_morph_slot = 0xFFu,
        bool                     override_yaw         = false,
        float                    override_yaw_rad     = 0.0f,
        uint8_t                  avoid_slot           = 0xFFu) noexcept;

    // Builds Nioh 3's verified row-major SE(3) yaw + translation matrix (matches Mat4_FromYaw @ 0x005ECE50).
    static void BuildYawSpawnMatrix(float yaw_rad, const Vec4& pos, float (&out_mat)[16]) noexcept;

    static constexpr uint32_t kStuckChildTimeoutFrames = 600u;

    [[nodiscard]] static constexpr bool IsChildSlotActive(
        int32_t pending_req, const void* live_char, uint32_t child_state_8a4) noexcept {
        return (pending_req >= 0) || (live_char != nullptr && child_state_8a4 != 2u);
    }

    [[nodiscard]] static bool HasAnyActiveVanillaChildSlot(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        bool*                    out_inspection_ok = nullptr) noexcept;

    static void DespawnSlot(const SummonReiryokuApi& api, void* player_actor, uint8_t slot_0_3) noexcept;
    void UpdateFinishedSummons(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        uint8_t                  exclude_slot_0_3  = 0xFFu,
        uint8_t                  exclude_slot2_0_3 = 0xFFu,
        uint8_t                  exclude_mask      = 0u) noexcept;
    [[nodiscard]] bool HasActiveYokaiChild(
        const SummonReiryokuApi& api,
        void*                    player_actor,
        uint8_t                  exclude_slot_0_3  = 0xFFu,
        uint8_t*                 out_active_slot   = nullptr,
        uint8_t                  exclude_slot2_0_3 = 0xFFu,
        uint8_t                  exclude_mask      = 0u) const noexcept;

    [[nodiscard]] AssetPreloadTracker& Preloader() noexcept { return preloader_; }
    [[nodiscard]] const AssetPreloadTracker& Preloader() const noexcept { return preloader_; }

private:
    AssetPreloadTracker      preloader_{};
    std::array<uint64_t, 4>  slot_spawn_seq_{0, 0, 0, 0};
    std::array<uint32_t, 4>  slot_chara_id_{0, 0, 0, 0};
    std::array<uint32_t, 4>  slot_active_frames_{0u, 0u, 0u, 0u};
    uint64_t                 next_spawn_seq_    = 0;
    uint8_t                  next_slot_cursor_  = 0;
    uint32_t                 empty_preload_polls_ = 0;
};

} // namespace yokai
