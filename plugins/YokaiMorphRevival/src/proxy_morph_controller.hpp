#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "aob_resolver.hpp"
#include "config_and_catalog.hpp"
#include "input_lt_remap.hpp"
#include "safetyhook.hpp"
#include "summon_and_reiryoku.hpp"

namespace yokai {

class SoulCoreStatScaler;

// Verified Nioh 3 v2.02.0 native function signatures (input_aim + morph_engine + v4_engine_re specs)
using ActionFSM_ForceChangeActionFn = void(__fastcall*)(void* fsm, uint32_t action_code, uint32_t mode, float blend_frames);
using KiMgr_CanKiPulseFn            = bool(__fastcall*)(void* kiMgr);
using KiMgr_IsPerfectKiPulseFn      = bool(__fastcall*)(void* kiMgr);
using KiMgr_ApplyKiPulseRecoveryFn  = void(__fastcall*)(void* kiMgr);
using KiMgr_SetCurrentKiFn          = void(__fastcall*)(void* kiMgr, float new_ki);
using ActionFSM_KiPulseVFXSFXFn     = void(__fastcall*)(void* fsm, bool is_perfect);
using ActionFSM_PostKiPulseFn       = void(__fastcall*)(void* fsm);
using ActionFSM_SetFlagBitFn        = void(__fastcall*)(void* flagBitsetPtr, uint64_t bit_idx, bool value);

using EquipMgr_GetSlotsBaseFn       = uint8_t*(__fastcall*)(void* equipMgr);
using EquipMgr_SetAllDispFn         = void(__fastcall*)(void* equipMgr, bool visible);
using Char_SetPos_FullFn            = void(__fastcall*)(void* character, const Vec4* pos, bool keepHistory);
using Char_GetYawRadFn              = float(__fastcall*)(void* character);
using Char_SetYawDegFn              = void(__fastcall*)(void* character, float yawDeg);
using MoveComp_AddYawDeltaFn        = void(__fastcall*)(void* moveComp, float deltaYawRad);
using Stage_RaycastFn               = const void*(__fastcall*)(
    void*       g_PhysicsWorld,
    const Vec4* start,
    const Vec4* end,
    Vec4*       outHitPos,
    Vec4*       outHitNormal,
    uint64_t    mask,
    bool        useStageFilter,
    uint64_t    ignoreBody);
using Stage_DeadAreaCheckFn         = bool(__fastcall*)(void* stageMgrPlus0x540, const Vec4* pos);
using Char_GetLastLandPosFn         = const Vec4*(__fastcall*)(void* character, bool useAltBuffer);

using Char_IsDieOrDyingFn           = bool(__fastcall*)(void* character);
using Load_IsLoadEndFn              = bool(__fastcall*)();
using UI_IsOpenMainMenuFn           = bool(__fastcall*)();
using Yashiro_IsOpenMenuFn          = bool(__fastcall*)();
using RTM_IsPlayingFn               = bool(__fastcall*)();
using RTM_IsRtmModeFn               = bool(__fastcall*)(int32_t modeIdx);
using Movie_IsEndOfPlayFn           = bool(__fastcall*)();
using Save_IsBusyFn                 = bool(__fastcall*)();

using GetPlayerLockOnTargetFn       = void*(__fastcall*)();
using Model_StartDissolveFadeFn     = void(__fastcall*)(void* model_plus_0x240, float target_opacity_0_to_1, float duration_frames_60);
using Camera_QuakeFn                = void(__fastcall*)(uint32_t quake_id, const Vec4* aligned16_world_pos, float scale);
using Sound_PlaySE2DFn              = uint32_t(__fastcall*)(uint32_t se_id);

// v4.0 Verified Native Hitbox Disarm, VFX & Item Signatures (V4_ENGINE_RE_SPEC.json)
using AttackCollMgr_DeleteAllFn     = void(__fastcall*)(void* attack_coll_mgr);
using EffectComp_EraseByIdFn        = void(__fastcall*)(void* inner_effect_comp, uint32_t char_effect_id, int32_t fade_mode, uint8_t flag9);
using EffectSpawnParam_InitFn       = void*(__fastcall*)(void* out_param_0x60);
using EffectMgr_SpawnOnCharFn       = uint32_t*(__fastcall*)(
    void*       g_EffectManager,
    uint32_t*   out_handle,
    uint32_t    raw_effect_id,
    const void* param_0x60,
    void*       owner_actor,
    void*       opt_callback);
// Wave 8 Verified Native World-Space 4x4 Transform Spawn (EffectMgr_SpawnInternal_4CE90C, decoded via E8 at 0x002C6D2A)
using EffectMgr_SpawnInternalFn     = uint32_t*(__fastcall*)(
    void*        eff_mgr,
    uint32_t*    out_handle,
    uint32_t     raw_id,
    const float* mat4x4_16,
    void*        spawn_param,
    void*        attach_actor,
    void*        extra);
// Wave 7 Verified Native EffectMgr Stop / FadeStop Signatures (EffectMgr_Stop_3ED520 & EffectMgr_FadeStop_6A0A84)
struct EffectFadeHandleArg {
    uint32_t handle = 0u;
    uint8_t  kind   = 0u;
    uint8_t  pad[3]{};
};
using EffectMgr_StopFn              = void(__fastcall*)(void* g_EffectManager, uint32_t handle);
using EffectMgr_FadeStopFn          = void(__fastcall*)(void* g_EffectManager, const EffectFadeHandleArg* arg, float fade_frames);
using HitResult_ResolveOwnerFn      = void*(__fastcall*)(void* raw_attacker);
using MorphItemGetLevelFn           = uint16_t(__fastcall*)(const void* item_inst);

// v4.1 Verified Bug-Fix Native Signatures (V41_BUG_RE_SPEC.json)
using Motion_GetFrameFn             = float(__fastcall*)(void* anim_comp, uint8_t layer_idx, uint8_t sub_idx);
using SummonMgr_CancelIfUnusedFn    = void(__fastcall*)(void* summon_mgr);
using ItemUse_ClearPendingFn        = void(__fastcall*)(void* pending_item_ctx);

// Verified raycast collision masks, VFX IDs, Camera_Quake presets, and SE IDs
inline constexpr uint64_t kRaycastMaskWallAndStage   = 0x6017ULL;
inline constexpr uint64_t kRaycastMaskFloorAndGround = 0x40D7ULL;
inline constexpr uint32_t kMorphVfxBurstA            = 0x182DBu; // Dark mist enter flash (0x0067D696)
inline constexpr uint32_t kMorphVfxBurstB            = 0x182DDu; // Morph exit flash (0x0067D6B1)
inline constexpr uint32_t kMorphVfxEnterHeavy        = 0x182E9u; // Native summon/transform heavy burst (0x02369F3D)
inline constexpr uint32_t kMorphVfxSlot              = 0x11u;

// v4.0/v4.1 Binary-Verified Nioh 2/3 Native VFX IDs (V41_BUG_RE_SPEC.json Bug 5)
// Strictly ONE-SHOT self-expiring VFX IDs (SAFE for manual fire-and-forget):
inline constexpr uint32_t kVfxYokaiChildDissolve     = 0x00018346u; // Nioh 2 & Nioh 3 Yokai dissolve burst!
inline constexpr uint32_t kVfxStyleShiftSamurai      = 0x000184DEu; // Style Shift -> Samurai gold flash
inline constexpr uint32_t kVfxStyleShiftNinja        = 0x000184DFu; // Style Shift -> Ninja cyan flash
inline constexpr uint32_t kVfxGsDispelBurst0         = 0x000183A4u; // GS Resonance turn-OFF dispel burst 0
inline constexpr uint32_t kVfxGsDispelBurst1         = 0x000183A5u; // GS Resonance turn-OFF dispel burst 1
inline constexpr uint32_t kVfxGsDispelBurst2         = 0x000183A6u; // GS Resonance turn-OFF dispel burst 2
inline constexpr uint32_t kVfxGsLivingEnd            = 0x000183E5u; // Living Artifact end one-shot flash
inline constexpr uint32_t kVfxRawKiPulseNormal       = 0x00002904u; // Raw Ki Pulse normal VFX
inline constexpr uint32_t kVfxRawKiPulsePerfect      = 0x0000290Eu; // Raw Ki Pulse perfect VFX

// Wave 6 Bone ID constants for EffectMgr_SpawnOnChar_2C6CE0 (EffectSpawnParam+0x00):
inline constexpr uint32_t kBoneFloor                 = 0x00u;
inline constexpr uint32_t kBoneCenter                = 0x01u;
inline constexpr uint32_t kBoneTorso                 = 0x0Au;
inline constexpr uint32_t kBoneRightHand             = 0x15u;

// Wave 8 Ironclad archive_03[690] (0x1455-resident) + archive_02 TMG strict tmg_99k==0 + (w3 & 1)==0 One-Shot G1E Raw VFX IDs:
//   - Ame-no-Mitori (天御鸟) Tracked Hand Talisman & Grounded World-Space Thunderbolts:
inline constexpr uint32_t kVfxRawMitoriTalismanCast  = 0x00002DF0u; // One-shot golden talisman glint (kBoneRightHand, scale=0.55f, hard-stopped)
inline constexpr uint32_t kVfxRawMitoriSwoopBoltA    = 0x000187A8u; // 20.9KB sky bolt A (kBoneFloor, scale=0.75f)
inline constexpr uint32_t kVfxRawMitoriSwoopBoltB    = 0x0001878Au; // Golden vertical bolt B (kBoneFloor, scale=0.75f)
inline constexpr uint32_t kVfxRawMitoriSwoopGold     = kVfxRawMitoriSwoopBoltA;
inline constexpr uint32_t kVfxRawMitoriSwoopBlue     = kVfxRawMitoriSwoopBoltB;
inline constexpr uint32_t kVfxRawMitoriSkyBolt1A     = 0x0001FD5Du; // Grounded world-space sky bolt 1A
inline constexpr uint32_t kVfxRawMitoriSkyBeamGold   = 0x0002C12Du; // Grounded world-space golden lightning beam
inline constexpr uint32_t kVfxRawMitoriSkyBolt2A     = 0x0002BF23u; // Grounded world-space sky bolt 2A
inline constexpr uint32_t kVfxRawMitoriSkyBeamBlue   = 0x000327F0u; // Grounded world-space blue-white lightning beam
inline constexpr uint32_t kVfxRawMitoriSkyBolt3A     = 0x0002C12Du; // Grounded world-space finale central bolt
inline constexpr uint32_t kVfxRawMitoriSkyBolt3B     = 0x0002C669u; // Grounded world-space finale secondary bolt
//   - Brute (猛) Restrained Crimson Fist (100% 0x1455-resident, tmg_99k=0, w3&1=0):
inline constexpr uint32_t kVfxRawBruteCastA          = 0x00000111u; // Compact crimson charge (kBoneRightHand, scale=0.65f)
inline constexpr uint32_t kVfxRawBruteSwingA         = 0x0000030Eu; // Crisp crimson fist swing A (kBoneRightHand, scale=0.80f)
inline constexpr uint32_t kVfxRawBruteSwingB         = 0x0001D4D4u; // Crisp crimson fist swing B (kBoneRightHand, scale=0.70f)
inline constexpr uint32_t kVfxRawBruteImpactA        = 0x000028B6u; // Enemy fiery detonation (kBoneTorso, scale=0.85f)
inline constexpr uint32_t kVfxRawBruteImpactB        = 0x00000118u; // Player crimson fist recoil (kBoneRightHand, scale=0.75f)
//   - Feral (迅) Sleek Minimal Cyan Dash (100% 0x1455-resident, tmg_99k=0, w3&1=0):
inline constexpr uint32_t kVfxRawFeralStartA         = 0x00027102u; // Cyan dash start A (kBoneCenter, scale=0.55f)
inline constexpr uint32_t kVfxRawFeralStartB         = 0x0002C49Fu; // Cyan dash start B (kBoneCenter, scale=0.55f)
inline constexpr uint32_t kVfxRawFeralTrailA         = 0x00002EBEu; // Single cyan dash trail (kBoneCenter, scale=0.55f)
inline constexpr uint32_t kVfxRawFeralTrailB         = 0x00002EBEu; // Legacy alias -> TrailA (removed 2nd trail)
inline constexpr uint32_t kVfxRawFeralImpactA        = 0x000100FEu; // Enemy cyan counter impact (kBoneTorso, scale=0.80f)
inline constexpr uint32_t kVfxRawFeralImpactB        = 0x00002DD4u; // Player cyan counter burst (kBoneTorso, scale=0.65f)
//   - Phantom (幻) Wave 9 Clean Understated Deep Violet Ward (ZERO ambient glints 0xC378F/0xC3799, ZERO lightning):
inline constexpr uint32_t kVfxRawPhantomStartA       = 0x00010164u; // Single cohesive deep-violet guard entry (kBoneTorso, scale=0.75f)
inline constexpr uint32_t kVfxRawPhantomStartB       = 0x00010164u; // Legacy alias only (NOT double-spawned on start!)
inline constexpr uint32_t kVfxRawPhantomHoldPulseA   = 0x00010164u; // Legacy alias only (NOT spawned during PhantomHold!)
inline constexpr uint32_t kVfxRawPhantomImpactA      = 0x00092C42u; // Enemy violet counter blast (kBoneTorso, scale=0.85f)
inline constexpr uint32_t kVfxRawPhantomImpactB      = 0x0001FD47u; // Player deep obsidian-violet counter burst (kBoneTorso, scale=0.75f, tmg_99k=0, elec_ov=0)

// Persistent / looping aura IDs (BANNED from fire-and-forget; kept ONLY for defensive EraseById cleanup!):
inline constexpr uint32_t kVfxGsTransitionFlash      = 0x000183D5u; // PERSISTENT Living Artifact overlay (DO NOT PLAY!)
inline constexpr uint32_t kVfxGsLivingActivate       = 0x000183E4u; // PERSISTENT Living Artifact overlay (DO NOT PLAY!)
inline constexpr uint32_t kVfxGsResonancePrimary0    = 0x00018395u; // PERSISTENT GS arm/body loop (DO NOT PLAY!)
inline constexpr uint32_t kVfxGsResonancePrimary1    = 0x00018396u; // PERSISTENT GS loop (DO NOT PLAY!)
inline constexpr uint32_t kVfxGsResonancePrimary2    = 0x00018394u; // PERSISTENT GS loop (DO NOT PLAY!)
inline constexpr uint32_t kVfxGsLightningBase        = 0x000183A7u; // PERSISTENT GS elemental loop (DO NOT PLAY!)

inline constexpr std::array<uint32_t, 8> kBannedPersistentVfxIds = {
    0x00018394u,
    0x00018395u,
    0x00018396u,
    0x000183A7u,
    0x000183AAu,
    0x000183D5u,
    0x000183E4u,
    0x000182DDu,
};

[[nodiscard]] inline constexpr bool IsBannedPersistentVfxId(uint32_t vfx_id) noexcept {
    for (const uint32_t id : kBannedPersistentVfxIds) {
        if (id == vfx_id) {
            return true;
        }
    }
    return false;
}

inline constexpr uint32_t kMorphQuakeEnterId         = 11u;
inline constexpr float    kMorphQuakeEnterScale      = 0.65f;
inline constexpr uint32_t kMorphQuakeImpactId        = 1u;
inline constexpr uint32_t kMorphDefaultEnterSeId     = 0x0B356E6Bu;
inline constexpr uint32_t kMaxPendingSpawnFrames     = 15u;

struct MorphEngineApi {
    SummonReiryokuApi summon{};

    IsPlayerInRangedAimFn         fn_is_in_ranged_aim          = nullptr;
    ActionFSM_ForceChangeActionFn fn_fsm_force_change_action   = nullptr;
    KiMgr_CanKiPulseFn            fn_kimgr_can_ki_pulse        = nullptr;
    KiMgr_IsPerfectKiPulseFn      fn_kimgr_is_perfect_pulse    = nullptr;
    KiMgr_ApplyKiPulseRecoveryFn  fn_kimgr_apply_ki_pulse      = nullptr;
    KiMgr_SetCurrentKiFn          fn_kimgr_set_current_ki      = nullptr;
    ActionFSM_KiPulseVFXSFXFn     fn_fsm_ki_pulse_vfxsfx       = nullptr;
    ActionFSM_PostKiPulseFn       fn_fsm_post_ki_pulse         = nullptr;
    ActionFSM_SetFlagBitFn        fn_fsm_set_flag_bit          = nullptr;

    EquipMgr_GetSlotsBaseFn       fn_equip_get_slots_base      = nullptr;
    EquipMgr_SetAllDispFn         fn_equip_set_all_disp        = nullptr;
    Char_SetPos_FullFn            fn_char_set_pos_full         = nullptr;
    Char_GetYawRadFn              fn_char_get_yaw_rad          = nullptr;
    Char_SetYawDegFn              fn_char_set_yaw_deg          = nullptr;
    MoveComp_AddYawDeltaFn        fn_movecomp_add_yaw_delta    = nullptr;
    Stage_RaycastFn               fn_stage_raycast             = nullptr;
    Stage_DeadAreaCheckFn         fn_stage_dead_area_check     = nullptr;
    Char_GetLastLandPosFn         fn_char_get_last_land_pos    = nullptr;

    Char_IsDieOrDyingFn           fn_char_is_die_or_dying      = nullptr;
    Load_IsLoadEndFn              fn_load_is_load_end          = nullptr;
    UI_IsOpenMainMenuFn           fn_ui_is_open_main_menu      = nullptr;
    Yashiro_IsOpenMenuFn          fn_yashiro_is_open_menu      = nullptr;
    RTM_IsPlayingFn               fn_rtm_is_playing            = nullptr;
    RTM_IsRtmModeFn               fn_rtm_is_rtm_mode           = nullptr;
    Movie_IsEndOfPlayFn           fn_movie_is_end_of_play      = nullptr;
    Save_IsBusyFn                 fn_save_is_busy              = nullptr;

    GetPlayerLockOnTargetFn       fn_get_lock_on_target        = nullptr;
    Model_StartDissolveFadeFn     fn_model_start_dissolve_fade = nullptr;
    Camera_QuakeFn                fn_camera_quake              = nullptr;
    Sound_PlaySE2DFn              fn_sound_play_se2d           = nullptr;

    // v4.0 additions
    AttackCollMgr_DeleteAllFn     fn_attack_coll_delete_all    = nullptr;
    EffectComp_EraseByIdFn        fn_effect_comp_erase_by_id   = nullptr;
    EffectSpawnParam_InitFn       fn_effect_spawn_param_init   = nullptr;
    EffectMgr_SpawnOnCharFn       fn_effect_mgr_spawn_on_char  = nullptr;
    EffectMgr_SpawnInternalFn     fn_effect_mgr_spawn_internal = nullptr;
    EffectMgr_StopFn              fn_effect_mgr_stop           = nullptr;
    EffectMgr_FadeStopFn          fn_effect_mgr_fade_stop      = nullptr;
    HitResult_ResolveOwnerFn      fn_hit_result_resolve_owner  = nullptr;
    MorphItemGetLevelFn           fn_item_get_level            = nullptr;

    // v4.1 Bug-fix bindings
    Motion_GetFrameFn             fn_motion_get_frame            = nullptr;
    SummonMgr_CancelIfUnusedFn    fn_summon_mgr_cancel_if_unused = nullptr;
    ItemUse_ClearPendingFn        fn_item_use_clear_pending      = nullptr;

    // Optional mock/test override for Bug 2 grab-victim detection
    using IsPlayerGrabbedFn = bool (*)(void* player_actor);
    IsPlayerGrabbedFn             fn_is_player_grabbed_override  = nullptr;

    void**    p_g_physics_world               = nullptr;
    void**    p_g_stage_mgr                   = nullptr;
    void**    p_g_save_controller             = nullptr;
    void**    p_g_effect_manager              = nullptr;
    uintptr_t addr_hit_accept_reject_epilogue = 0;

    void BindFromResolved(const ResolvedAddresses& resolved) noexcept;
};

enum class MorphState : uint8_t {
    Idle         = 0,
    PendingSpawn = 1,
    ActiveMorph  = 2,
};

enum class WatchdogReason : uint8_t {
    None                 = 0,
    PlayerNullOrChanged  = 1,
    PlayerDeadOrDying    = 2,
    LoadingOrStageUnload = 3,
    MainMenuOpen         = 4,
    ShrineMenuOpen       = 5,
    CutsceneOrMovie      = 6,
    SaveBusy             = 7,
};

enum class MorphExitReason : uint8_t {
    None                  = 0,
    NaturalEnd            = 1,
    EarlyCancel           = 2,
    ChainYokai            = 3,
    Timeout               = 4,
    PendingSpawnTimeout   = 5,
    ChildMissing          = 6,
    WatchdogPlayerInvalid = 7,
    WatchdogPlayerDead    = 8,
    WatchdogLoading       = 9,
    WatchdogMainMenu      = 10,
    WatchdogShrineMenu    = 11,
    WatchdogCutscene      = 12,
    WatchdogSaveBusy      = 13,
    PluginShutdown        = 14,
    FastAutoUnmorph       = 15,
};

[[nodiscard]] const char* WatchdogReasonToString(WatchdogReason reason) noexcept;
[[nodiscard]] const char* MorphExitReasonToString(MorphExitReason reason) noexcept;

struct CancelKiPulseResult {
    bool executed          = false;
    bool did_ki_pulse      = false;
    bool was_perfect       = false;
    bool floored_winded_ki = false;
};

struct LockOnTargetInfo {
    bool  valid   = false;
    void* target  = nullptr;
    Vec4  pos{};
    float yaw_rad = 0.0f;
    float dist_cm = 0.0f;
};

using MorphLogFn = void (*)(const char* msg) noexcept;

class ProxyMorphController {
public:
    static constexpr std::size_t kMaxDissolvingChildren = 8u;

    void Configure(const PluginConfig& cfg, const SoulCoreCatalog* catalog, MorphLogFn log_fn = nullptr) noexcept;
    void SetV3Systems(
        const OwnedSoulCoreInventory* owned_inv,
        const LoadoutStore*           loadout,
        SoulCoreStatScaler*           stat_scaler) noexcept {
        owned_inv_   = owned_inv;
        loadout_     = loadout;
        stat_scaler_ = stat_scaler;
    }
    void Shutdown(const MorphEngineApi& api) noexcept;

    // Pure math & Lock-On query helpers (exposed for direct unit testing)
    [[nodiscard]] static float WrapAngleRad(float angle_rad) noexcept;
    [[nodiscard]] static float ComputeYawToTargetRad(float dx, float dz) noexcept;
    [[nodiscard]] static LockOnTargetInfo QueryValidLockOnTarget(
        const MorphEngineApi& api,
        void*                 player_actor,
        void*                 ignore_char,
        const Vec4&           origin_pos,
        float                 max_distance_cm) noexcept;

    // Smooth GPU dissolve helper on player body + all 49 EquipMgr part models (1.0f=visible, 0.0f=invisible)
    static void StartPlayerDissolveFade(
        const MorphEngineApi& api,
        void*                 player_actor,
        float                 target_opacity_0_to_1,
        float                 duration_frames_60) noexcept;

    // Executes Nioh 2-authentic Action Cancel + Simultaneous Native Ki Pulse BEFORE spawn.
    [[nodiscard]] static CancelKiPulseResult CancelActionWithNativeKiPulse(
        const MorphEngineApi& api,
        void*                 player_actor,
        bool                  force_neutral_idle = true) noexcept;

    // v4.1 Bug 2B / Bug 4: Vanilla Seal / SummonMgr deadlock detection & cleanup helpers
    enum class OrphanSummonMgrDeadlock : uint8_t {
        None                     = 0,
        PendingState12           = 1,
        IdleState3NoVanillaChild = 2,
    };

    [[nodiscard]] static constexpr bool EvaluatePlayerGrabbedState(
        uint64_t fsm_flags_a8, uint32_t prio_8f0, uint32_t prio_8ec) noexcept {
        return ((fsm_flags_a8 & 0x100000ULL) != 0ULL) || (prio_8f0 == 2u && prio_8ec != 2u);
    }

    [[nodiscard]] static bool IsPlayerBeingGrabbed(void* player_actor) noexcept;
    [[nodiscard]] static bool IsPlayerBeingGrabbed(const MorphEngineApi& api, void* player_actor) noexcept;

    [[nodiscard]] static constexpr bool IsVanillaItemOrSealAction(uint16_t code) noexcept {
        return code == 0x0C39u ||
               code == 0x283Fu ||
               code == 0x2841u ||
               code == 0x28AFu ||
               (code >= 0x28B0u && code <= 0x28D0u) ||
               (code >= 0x28F2u && code <= 0x28FDu);
    }

    [[nodiscard]] static constexpr bool EvaluateVanillaItemOrSealCastActive(
        uint16_t cur_act, uint64_t sec1_flags_18) noexcept {
        return IsVanillaItemOrSealAction(cur_act) ||
               ((sec1_flags_18 & ((1ULL << 0x15) | (1ULL << 0x21))) != 0ULL);
    }

    [[nodiscard]] static constexpr bool ShouldClearOrphanSummonMgr120OnCancel(
        uint32_t summon_mgr_state, const uint8_t used_124[4]) noexcept {
        return (summon_mgr_state == 1u || summon_mgr_state == 2u) &&
               used_124[0] == 0u && used_124[1] == 0u && used_124[2] == 0u && used_124[3] == 0u;
    }

    [[nodiscard]] static constexpr OrphanSummonMgrDeadlock EvaluateOrphanSummonMgrDeadlock(
        bool          item_or_seal_cast_active,
        uint16_t      pending_item_9b0,
        uint32_t      summon_mgr_state,
        const uint8_t pending_120[4],
        const uint8_t used_124[4],
        bool          vanilla_slots_inspected_ok,
        bool          any_vanilla_child_active) noexcept {
        if (item_or_seal_cast_active || pending_item_9b0 != 0u) {
            return OrphanSummonMgrDeadlock::None;
        }
        if ((pending_120[0] | pending_120[1] | pending_120[2] | pending_120[3]) == 0u) {
            return OrphanSummonMgrDeadlock::None;
        }
        if ((summon_mgr_state == 1u || summon_mgr_state == 2u) &&
            (used_124[0] | used_124[1] | used_124[2] | used_124[3]) == 0u) {
            return OrphanSummonMgrDeadlock::PendingState12;
        }
        if (summon_mgr_state == 3u && vanilla_slots_inspected_ok && !any_vanilla_child_active) {
            return OrphanSummonMgrDeadlock::IdleState3NoVanillaChild;
        }
        return OrphanSummonMgrDeadlock::None;
    }

    [[nodiscard]] static bool IsVanillaItemOrSealCastActive(void* player_actor) noexcept;

    // v4.1 Bug 2B: Clears pending vanilla item (fsm+0x9B0) & stuck SummonMgr (player+0xA9A0 in {1,2})
    // before any ActionFSM_ForceChangeAction or 10-frame watchdog recovery.
    static void ClearPendingVanillaItemAndSummon(
        const MorphEngineApi& api,
        void*                 player_actor) noexcept;

    // v4.1 Bug 5: Defensive EffectComp_EraseById_2CA15C sweep for all 8 persistent/looping aura IDs.
    static void EraseLingeringModVfx(
        const MorphEngineApi& api,
        void*                 player_actor) noexcept;

    // Plays raw native Ki Pulse VFX (0x2904 normal / 0x290E perfect) via EffectMgr_SpawnOnChar_2C6CE0
    // (falling back to ActionFSM_KiPulseVFXSFX when EffectMgr is not bound).
    static bool PlayRawKiPulseVfx(
        const MorphEngineApi& api,
        void*                 player_actor,
        bool                  is_perfect) noexcept;

    // Wave 9: Reads live player CombatStyle via SEH-guarded PlayerData+0x2470 & 1 (0=Samurai, 1=Ninja).
    [[nodiscard]] static CombatStyle ReadPlayerCombatStyle(void* player_actor) noexcept;

    // Wave 6/7/8: Spawns a verified global archive_03[690] one-shot raw VFX on any actor & bone via
    // EffectSpawnParam_Init_48E97C + EffectMgr_SpawnOnChar_2C6CE0 (SEH-guarded, optional uniform XYZ scale at +0x30..+0x38).
    static bool SpawnGlobalRawEffect(
        const MorphEngineApi& api,
        void*                 actor,
        uint32_t              raw_effect_id,
        uint32_t*             out_handle = nullptr,
        uint32_t              bone_id    = 0u,
        float                 scale      = 1.0f) noexcept;

    // Wave 8: Spawns a world-space raw VFX at exact ground/world coordinates using a scaled 4x4 transform matrix via
    // EffectMgr_SpawnInternal_4CE90C (falling back to SpawnGlobalRawEffect on fallback_actor when unbound).
    static bool SpawnGlobalRawEffectWorld(
        const MorphEngineApi& api,
        uint32_t              raw_effect_id,
        const Vec4&           world_pos,
        uint32_t*             out_handle     = nullptr,
        float                 scale          = 1.0f,
        void*                 fallback_actor = nullptr) noexcept;

    // Wave 7: Smoothly fade-stops or hard-stops a global raw VFX handle via
    // EffectMgr_FadeStop_6A0A84 (when fade_frames > 0) or EffectMgr_Stop_3ED520 (SEH-guarded).
    static bool StopGlobalRawEffect(
        const MorphEngineApi& api,
        uint32_t              handle,
        float                 fade_frames = 5.0f) noexcept;

    // Applies hide/unhide on body Model* + all 49 EquipMgr slots (+0x3B1, +0x78, +0x3B2, +0x0C).
    // NEVER touches Character+0x850!
    static void ApplyPlayerVisualHide(const MorphEngineApi& api, void* player_actor, bool hide) noexcept;

    // 3-Layer Collision-Safe Position Sync (wall sweep 0x6017 -> floor probe 0x40D7 -> DeadAreaCheck).
    [[nodiscard]] static Vec4 ComputeCollisionSafePosition(
        const MorphEngineApi& api,
        const Vec4&           last_safe_pos,
        const Vec4&           child_pos,
        bool*                 out_clamped_wall   = nullptr,
        bool*                 out_rejected_cliff = nullptr,
        bool*                 out_rejected_dead  = nullptr) noexcept;

    // Evaluates all 7 hard-reset watchdog guards unconditionally.
    [[nodiscard]] WatchdogReason EvaluateWatchdogGuards(
        const MorphEngineApi& api,
        void*                 current_player) const noexcept;

    // Per-frame main-thread tick called from GameMain_Tick mid-hook (0x0039E5AB).
    void OnGameMainTickMidHook(
        SafetyHookContext&    ctx,
        const MorphEngineApi& api,
        InputAimGateway&      input_gw) noexcept;

    void TickFrame(
        const MorphEngineApi& api,
        InputAimGateway&      input_gw,
        uint32_t              frame_state,
        float                 delta_frames_60) noexcept;

    // Read-only HUD publication observer for [YOKAI COST] stage=receipt telemetry (C1-r2-cost-receipt).
    void ObservePublishedHud(
        void*                   player,
        const UiFrameSnapshot&  snap,
        const ReiryokuSnapshot& raw) noexcept;

    // v4.0 Synchronous 0-Frame Latency Cancel Bridge (Style Shift / GS Skill / Burst / Ult GS)!
    // Immediately disarms child hitboxes, plays 0x18346 + 7f smoke dissolve, unhides player WITHOUT
    // forcing 0x0000 Idle flash, and plays differentiated arrival VFX (0x184DE/0x184DF vs 0x183D5).
    bool ExitMorphForImmediateCancel(
        const MorphEngineApi& api,
        MorphCancelKind       cancel_kind) noexcept;

    // v4.0/Wave10 Lock-Free Double-Layer Zero-Phantom-Hit Dissolving Child Tracker & Hook Handlers:
    // block_shots == true (EarlyCancel): blocks BOTH melee AND in-flight Shots.
    // block_shots == false (FastAutoUnmorph/NaturalEnd): blocks melee while ALLOWING already-launched Shots!
    void RegisterDissolvingChild(void* child_char, bool block_shots = true) noexcept;
    void UnregisterDissolvingChild(void* child_char) noexcept;
    void ClearDissolvingChildren() noexcept;
    [[nodiscard]] bool IsDissolvingChild(void* actor) const noexcept;
    [[nodiscard]] bool ShouldBlockDissolvingHit(void* raw_atk, void* owner_atk, bool is_shot_hit) const noexcept;
    [[nodiscard]] bool ShouldBlockHitboxCreate(void* owner_actor) const noexcept;

    // Midhook handler for SpawnActorHitbox_2B7F30 & ShapeHitboxCreate_5CA5D8:
    // sets ctx.r8 = 0 when owner (ctx.rcx) is dissolving so native epilogue returns -1 cleanly!
    bool HandleHitboxCreateMidHook(SafetyHookContext& ctx) const noexcept;

    // Midhook handler for HitResult_CanHit_Gate_78A7FE (Layer B):
    // drops any in-flight projectile / hitbox hit from a dissolving child (sets ctx.rax = 0)!
    bool HandleHitResultCanHitGateDissolve_78A7FE(
        SafetyHookContext&    ctx,
        const MorphEngineApi& api) const noexcept;

    // Defense & render hook handlers
    void HandleCharSubmitRenderPostHide(SafetyHookContext& ctx, const MorphEngineApi& api) const noexcept;
    void HandleMasterDamageScaleDR(
        SafetyHookContext& ctx,
        void*              local_player_hint = nullptr,
        float              external_dr_mult  = 1.0f) const noexcept;
    void HandleApplyHpDamageDR(
        SafetyHookContext& ctx,
        void*              local_player_hint = nullptr,
        float              external_dr_mult  = 1.0f) const noexcept;
    void HandleProcessHitResultSuperArmor(
        SafetyHookContext& ctx,
        void*              local_player_hint    = nullptr,
        bool               external_super_armor = false) const noexcept;
    void HandleHitAcceptGrabBlock(
        SafetyHookContext&    ctx,
        const MorphEngineApi& api,
        void*                 local_player_hint    = nullptr,
        bool                  external_grab_immune = false) const noexcept;
    [[nodiscard]] bool ShouldBlockGrabStart(
        void* target_char,
        void* local_player_hint    = nullptr,
        bool  external_grab_immune = false) const noexcept;

    // Force exit / hard reset
    void ExitMorph(
        const MorphEngineApi& api,
        MorphExitReason       reason,
        bool                  skip_actor_writes = false,
        MorphCancelKind       cancel_kind       = MorphCancelKind::None) noexcept;

    // Diagnostics / State inspection for unit tests
    [[nodiscard]] MorphState State() const noexcept { return state_; }
    // A competing accepted input may retire an unissued preload retry.
    // Submitted or active soul cores keep the P1 lifetime and payment rules.
    void CancelUnissuedSlotRetry() noexcept {
        pending_cast_slot_ = -1;
        pending_cast_wait_frames_ = 0u;
    }
    [[nodiscard]] bool IsMorphActive() const noexcept { return morph_active_.load(std::memory_order_acquire); }
    [[nodiscard]] bool IsPlayerFullyHidden() const noexcept { return player_fully_hidden_.load(std::memory_order_acquire); }
    [[nodiscard]] bool HasImpactQuakeFired() const noexcept { return impact_quake_fired_; }
    [[nodiscard]] void* ActiveMorphPlayer() const noexcept { return morph_player_atomic_.load(std::memory_order_acquire); }
    [[nodiscard]] uint8_t ActiveMorphChildSlot() const noexcept { return morph_child_slot_; }
    [[nodiscard]] uint8_t FadingChildSlot() const noexcept { return fading_child_slot_; }
    [[nodiscard]] uint8_t ActiveDeferredSlotMask() const noexcept;
    [[nodiscard]] bool IsDeferredDespawnActive(uint8_t slot_0_3) const noexcept {
        return slot_0_3 < 4u && deferred_despawn_[slot_0_3].active;
    }
    [[nodiscard]] uint32_t DeferredDespawnFramesLeft(uint8_t slot_0_3) const noexcept {
        return (slot_0_3 < 4u && deferred_despawn_[slot_0_3].active) ? deferred_despawn_[slot_0_3].frames_left : 0u;
    }
    [[nodiscard]] MorphExitReason LastExitReason() const noexcept { return last_exit_reason_; }
    [[nodiscard]] MorphCancelKind LastCancelKind() const noexcept { return last_cancel_kind_; }
    [[nodiscard]] uint32_t LastArrivalVfxId() const noexcept { return last_arrival_vfx_id_; }
    // Main-thread handoff only. Never dereference a cached component.
    [[nodiscard]] const void* TakeBurstArrivalReceiver(void* actor) noexcept {
        const auto* receiver = burst_arrival_.actor == actor ? burst_arrival_.receiver : nullptr;
        burst_arrival_ = {};
        return receiver;
    }
    [[nodiscard]] uint32_t PendingFrames() const noexcept { return pending_frames_; }
    [[nodiscard]] uint32_t ActiveFrames() const noexcept { return active_frames_; }
    [[nodiscard]] float ElapsedSec() const noexcept { return elapsed_sec_; }
    [[nodiscard]] Vec4 LastSafePos() const noexcept {
        return Vec4{last_safe_pos_[0], last_safe_pos_[1], last_safe_pos_[2], last_safe_pos_[3]};
    }
    [[nodiscard]] uint64_t TotalMorphsStarted() const noexcept { return total_morphs_started_; }
    [[nodiscard]] uint64_t TotalSummonsCast() const noexcept { return total_summons_cast_; }
    [[nodiscard]] uint64_t TotalBlockedPhantomHitboxes() const noexcept {
        return total_blocked_phantom_hitboxes_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalBlockedPhantomHits() const noexcept {
        return total_blocked_phantom_hits_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalStuckSummonMgrRecoveries() const noexcept {
        return total_stuck_summon_mgr_recoveries_;
    }
    [[nodiscard]] uint64_t TotalOrphanSealRecoveries() const noexcept {
        return total_orphan_seal_recoveries_;
    }
    [[nodiscard]] float SlotFlashTimer(uint8_t slot_idx) const noexcept {
        return slot_idx < 3u ? slot_flash_timers_[slot_idx] : 0.0f;
    }
    [[nodiscard]] SummonReiryokuManager& SummonManager() noexcept { return summon_mgr_; }

private:
    bool TryDispatchYokaiSlot(
        const MorphEngineApi& api,
        void*                 player_actor,
        uint8_t               slot_idx,
        bool                  is_chain_from_active_morph) noexcept;

    void EnterMorph(
        const MorphEngineApi& api,
        void*                 player_actor,
        uint8_t               child_slot_0_3,
        const SoulCoreConfig& core_cfg,
        void*                 lock_target  = nullptr,
        const Vec4*           cast_origin  = nullptr,
        float                 lock_yaw_rad = 0.0f) noexcept;

    void StepActiveMorph(
        const MorphEngineApi& api,
        InputAimGateway&      input_gw,
        void*                 player_actor,
        void*                 child_char,
        float                 dt_sec) noexcept;

    void DisarmAndDissolveChild(
        const MorphEngineApi& api,
        void*                 child_char,
        float                 fade_frames,
        bool                  block_shots = true) noexcept;

    void FlushFadingChild(const MorphEngineApi& api, void* player_actor, bool skip_actor_writes) noexcept;
    void PromoteFadingToDeferred(const MorphEngineApi& api, void* player_actor) noexcept;
    void ClearDeferredDespawnTrackingOnly(uint8_t slot_0_3) noexcept;
    void FlushDeferredDespawnSlot(
        const MorphEngineApi& api,
        void*                 player_actor,
        uint8_t               slot_0_3,
        bool                  skip_actor_writes) noexcept;
    void FlushAllDeferredDespawns(const MorphEngineApi& api, void* player_actor, bool skip_actor_writes) noexcept;
    void TickDeferredDespawns(const MorphEngineApi& api, void* player_actor) noexcept;

    void LogMorphEvent(const char* fmt, ...) noexcept;
    void LogLifecycleEvent(const char* fmt, ...) noexcept;
    void RecordMorphTraceAction(const MorphEngineApi& api, void* child_char, uint16_t action_code) noexcept;

    // Diagnostics-only [YOKAI COST] stage=receipt telemetry (C1-r2-cost-receipt).
    // Never participates in admission, charging, retries, or refunds.
    struct PublishedHudSlot {
        bool     valid = false;
        uint32_t core  = 0u;
        uint64_t uid   = 0u;
        uint32_t price = 0u;
    };
    struct PublishedHud {
        uint64_t         frame   = 0u;
        void*            player  = nullptr;
        bool             enabled = false;
        ReiryokuSnapshot raw{};
        PublishedHudSlot slots[3]{};
    };
    struct HudWatch {
        uint64_t       id      = 0u;
        void*          player  = nullptr;
        uint64_t       uid     = 0u;
        uint32_t       core    = 0u;
        uint8_t        slot    = 0u;
        uint8_t        child   = 0u;
        ReiryokuSource source{};
        float          max     = 0.0f;
        float          after   = 0.0f;
        float          peak    = 0.0f;
        double         age60   = 0.0;
        uint32_t       ticks   = 0u;
        bool           settled = false;
    };
    struct InputOffer {
        long long hud = -1;
        float     raw = -1.0f;
        float     cap = 0.0f;
    };
    struct CostReceipt {
        InputOffer          input{};
        long long           prior_hud = -1;
        uint32_t            ui        = 0u;
        uint64_t            id        = 0u;
        uint32_t            core      = 0u;
        uint8_t             slot      = 0u;
        uint8_t             child     = 0u;
        float               request   = 0.0f;
        float               before    = 0.0f;
        float               cap       = 0.0f;
        ReiryokuDebitStatus status    = ReiryokuDebitStatus::Rejected;
    };

    [[nodiscard]] bool CanLogCostReceipt() const noexcept;
    [[nodiscard]] long long PublishedPrice(
        void*                   player,
        uint8_t                 slot,
        const ResolvedSlotCore& resolved,
        const ReiryokuSnapshot& raw) const noexcept;
    void FinishCostReceipt(const char* reason, bool settled = false) noexcept;
    void StopHudWatch(const char* reason = "stopped") noexcept;

    PluginConfig                  cfg_{};
    const SoulCoreCatalog*        catalog_     = nullptr;
    const OwnedSoulCoreInventory* owned_inv_   = nullptr;
    const LoadoutStore*           loadout_     = nullptr;
    SoulCoreStatScaler*           stat_scaler_ = nullptr;
    MorphLogFn                    log_fn_      = nullptr;
    float                         slot_flash_timers_[3]{0.0f, 0.0f, 0.0f};

    SummonReiryokuManager  summon_mgr_{};

    struct DissolvingEntry {
        std::atomic<void*> child{nullptr};
        std::atomic<bool>  block_shots{true};
    };
    struct MorphAcStep {
        uint16_t ac        = 0u;
        uint16_t active_f  = 0u;
        uint16_t mot_f     = 0u;
        bool     has_mot_f = false;
    };
    struct DeferredDespawnEntry {
        bool     active        = false;
        void*    child_char    = nullptr;
        uint32_t frames_left   = 0u;
        uint32_t soul_core_id  = 0u;
        char     core_name[24]{};
        uint64_t blk_hit_start = 0u;
        uint64_t blk_hb_start  = 0u;
    };

    std::array<DissolvingEntry, kMaxDissolvingChildren> dissolving_children_{};
    std::array<DeferredDespawnEntry, 4>                 deferred_despawn_{};
    mutable std::atomic<uint64_t>                       total_blocked_phantom_hitboxes_{0u};
    mutable std::atomic<uint64_t>                       total_blocked_phantom_hits_{0u};

    MorphState             state_                          = MorphState::Idle;
    std::atomic<bool>      morph_active_{false};
    std::atomic<bool>      player_fully_hidden_{false};
    std::atomic<void*>     morph_player_atomic_{nullptr};
    void*                  morph_player_                   = nullptr;
    void*                  last_seen_player_               = nullptr;
    uint8_t                morph_child_slot_               = 0xFFu;
    uint8_t                fading_child_slot_              = 0xFFu;
    void*                  fading_child_char_              = nullptr;
    uint32_t               fading_child_frames_left_       = 0u;
    uint16_t               fading_child_proj_grace_frames_ = 0u;
    bool                   fading_child_block_shots_       = true;
    uint32_t               fading_child_core_id_           = 0u;
    char                   fading_child_core_name_[24]{};
    uint64_t               fading_child_blk_hit_start_     = 0u;
    uint64_t               fading_child_blk_hb_start_      = 0u;
    SoulCoreConfig         active_core_{};
    MorphAcStep            trace_ac_seq_[8]{};
    uint8_t                trace_ac_count_                 = 0u;
    uint16_t               trace_last_ac_                  = 0xFFFFu;
    uint64_t               trace_blk_hit_start_            = 0u;
    uint64_t               trace_blk_hb_start_             = 0u;
    uint32_t               logged_yokai_traces_            = 0u;
    float                  last_safe_pos_[4]{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t               pending_frames_                 = 0u;
    uint32_t               active_frames_                  = 0u;
    double                 active_frames_60_               = 0.0;
    float                  elapsed_sec_                    = 0.0f;
    bool                   player_dissolve_done_           = false;
    float                  player_dissolve_elapsed_frames_ = 0.0f;
    bool                   child_dissolve_in_triggered_    = false;
    bool                   saw_child_attack_action_        = false;
    bool                   saw_child_ae14_active_          = false;
    bool                   saw_child_dissolve_visible_     = false;
    bool                   impact_quake_fired_             = false;
    void*                  morph_lock_target_              = nullptr;
    float                  morph_cast_origin_[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float                  morph_cast_dir_x_               = 0.0f;
    float                  morph_cast_dir_z_               = 1.0f;
    bool                   morph_has_lock_clamp_           = false;
    uint32_t               preload_poll_counter_           = 0u;
    MorphExitReason        last_exit_reason_               = MorphExitReason::None;
    MorphCancelKind        last_cancel_kind_               = MorphCancelKind::None;
    uint32_t               last_arrival_vfx_id_            = 0u;
    struct BurstArrival { void* actor{}; const void* receiver{}; } burst_arrival_{};
    uint64_t               total_morphs_started_           = 0u;
    uint64_t               total_summons_cast_             = 0u;
    uint64_t               logged_morph_events_            = 0u;
    int8_t                 pending_cast_slot_              = -1;
    uint32_t               pending_cast_wait_frames_       = 0u;
    bool                   logged_first_active_tick_       = false;
    WatchdogReason         last_logged_guard_              = WatchdogReason::None;
    bool                   has_logged_guard_               = false;
    uint32_t               logged_guard_changes_           = 0u;
    uint32_t               last_logged_slot_cores_[4]{};
    bool                   has_logged_slots_               = false;
    uint32_t               logged_stall_warns_             = 0u;
    bool                   child_stall_kick_sent_          = false;
    uint32_t               stuck_summon_mgr_frames_           = 0u;
    uint32_t               watchdog_consecutive_failures_     = 0u;
    uint64_t               total_stuck_summon_mgr_recoveries_ = 0u;
    uint32_t               orphan_summon_120_frames_          = 0u;
    uint64_t               total_orphan_seal_recoveries_      = 0u;
    uint8_t                orphaned_morph_slot_mask_          = 0u;

    uint64_t               hud_frame_                         = 0u;
    uint64_t               cost_receipt_seq_                  = 0u;
    uint64_t               logged_cost_receipts_              = 0u;
    PublishedHud           last_hud_{};
    HudWatch               hud_watch_{};
    CostReceipt            receipt_{};
};

} // namespace yokai
