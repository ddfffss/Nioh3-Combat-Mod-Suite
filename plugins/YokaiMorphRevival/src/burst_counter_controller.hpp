#pragma once

#include <atomic>
#include <cstdint>

#include "aob_resolver.hpp"
#include "config_and_catalog.hpp"
#include "input_lt_remap.hpp"
#include "proxy_morph_controller.hpp"
#include "safetyhook.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

// Verified Nioh 3 Steam v2.02.0 Burst Counter engine signatures (V3 + V4_ENGINE_RE_SPEC.json D3)
using CharLogic_TestActionStateFn = bool(__fastcall*)(void* charLogic, uint32_t stateId);
using ActionFSM_HasFlagFn         = bool(__fastcall*)(void* charLogic, uint32_t flagId);
using BurstBreak_OnDefenderFn     = void(__fastcall*)(void* defenderActionFSM, void* attackerChar, bool isRangedBurstBreak);
using BurstBreak_OnAttackerFn     = void(__fastcall*)(void* attackerActionFSM, void* defenderChar);
using ActorRoot_GetEnemyListFn    = void*(__fastcall*)(void* actorRoot, void* outRange24B);
using EnemyIter_BeginFn           = void(__fastcall*)(void* iterOut32B, void* rangeBegin, void* rangeEnd);
using EnemyIter_NextFn            = void(__fastcall*)(void* iter32B);

using HitInfo_CtorFn              = void*(__fastcall*)(void* hitInfo0x190);
using BuildHitResultFn            = void(__fastcall*)(void* hitInfo0x190, void* attackerActor, int32_t hitType, const void* attackData0xC0);
using SubmitHitFn                 = bool(__fastcall*)(void* hitInfo0x190, void* targetActor, void* optNull);
using HitInfo_DtorFn              = void(__fastcall*)(void* hitInfo0x190);
using GetCommonAttackDataByIdFn   = const void*(__fastcall*)(uint32_t commonAttackId);

// Verified engine bitmasks & action states
inline constexpr uint32_t kActionStateRedBurst              = 0x75u;       // ActionFSM+0x1060 bit 11 (0x800)
inline constexpr uint32_t kActionFsmRedBurstBitMask         = 0x00000800u; // bit 11
inline constexpr uint32_t kHitResultRedBurstBitMask         = 0x00000400u; // HitResult+0x13C bit 10
inline constexpr uint32_t kHitInfoUnparryableCounterBitMask = (1u << 0x15u);
inline constexpr uint32_t kBurstBreakHitReactionGround      = 0x5Eu;       // 94
inline constexpr uint32_t kBurstBreakHitReactionAir         = 0x5Fu;       // 95
inline constexpr uint32_t kCommonAttackIdBurstTemplate      = 0x021Eu;

// v4.1 Real Nioh 2 Player a01[282] Burst Counter Action States (#168 & V41_BUG_RE_SPEC.json):
//   0x2980 = Brute (99700 / 0x2BAA612D.g1a, 68f, native rgnd=94 f18..39, cancel f42, exit f64)
//   0x2981 = Feral Dash (25010 / 0xCD0D8938.g1a, 50f, 0x271C f0..24, dash move f1..22, exit f44)
//   0x2984 = Feral Counter-Hit (25011 / 0xCDBA34D7.g1a, 60f, native rgnd=94 f8..25)
//   0x2982 = Phantom Entry (25020 / 0xF65D6DB9.g1a, 30f, 10072 f0..30 -> 0x2986)
//   0x2986 = Phantom Steady Hold-Guard Loop (25021 / 0xF70A1958.g1a, 120f loop, dr=0, sa=true, grab=true)
//   0x2987 = Phantom Hold Release Exit (8144 / 0xE4C1789B.g1a, 30f -> 0x0000)
//   0x2985 = Phantom Counter Blast (8140 / 0xE20ECA1F.g1a, 105f, native rgnd=94 f6..21)
inline constexpr uint32_t kActionBruteMaul                  = 0x2980u;
inline constexpr uint32_t kActionFeralDash                  = 0x2981u;
inline constexpr uint32_t kActionFeralCounterHit            = 0x2984u;
inline constexpr uint32_t kActionPhantomGuard               = 0x2982u;
inline constexpr uint32_t kActionPhantomShockwave           = 0x2985u;
inline constexpr uint32_t kActBurstPhantomHold              = 0x2986u;
inline constexpr uint32_t kActBurstPhantomRelease           = 0x2987u;

// Legacy v4.0 fallback constants (retained for reference only)
inline constexpr uint32_t kActionBruteFastAlt               = 0x427Au;
inline constexpr uint32_t kActionFeralDashNinBase           = 0x2981u;
inline constexpr uint32_t kActionFeralDashSamBase           = 0x2981u;
inline constexpr uint32_t kActionPhantomFollowup            = 0x2985u;

// v4.1 Bug 5: Strictly ONE-SHOT self-expiring Burst Counter VFX presets (ZERO persistent/looping auras!)
inline constexpr uint32_t kVfxBurstBrutePrimary             = kMorphVfxEnterHeavy;     // 0x182E9 (heavy burst)
inline constexpr uint32_t kVfxBurstBruteSecondary           = kVfxGsLivingEnd;         // 0x183E5 (one-shot flash)
inline constexpr uint32_t kVfxBurstFeralPrimary             = kVfxStyleShiftNinja;     // 0x184DF (cyan flash)
inline constexpr uint32_t kVfxBurstPhantomPrimary           = kVfxGsDispelBurst2;      // 0x183A6 (dispel burst)
inline constexpr uint32_t kVfxBurstPhantomSecondary         = kVfxGsLivingEnd;         // 0x183E5 (one-shot flash)

inline constexpr uint32_t kHitManagerQueueCapacity          = 0x32u; // g_HitManager + 0x5910 hard cap (50 slots)

// Wave 3 tuned 60fps Burst Counter frame specs (synced with 01[282] sec2[117..119] + resampled N2 Brute):
//   Brute   0x2980: active scan/promo [16, 42), sec2[117] 18..39 (Sphere 260cm), cancel >=42, SA 0..44, exit 64
//   Feral   0x2981: dash move f1..16 (17.5cm/f, ~280cm), counter 0..24, dodge i-frames 0..25, 0x2984 sec2[118] 8..25
//   Phantom 0x2982: parry 0..18, guard 19..29, hold loop up to 120f, 0x2985 sec2[119] 6..21 (Sphere 300cm)
inline constexpr uint32_t kBruteStartupFrames               = 16u;
inline constexpr uint32_t kBruteActiveStartFrame            = 16u;
inline constexpr uint32_t kBruteActiveEndFrame              = 41u;
inline constexpr uint32_t kBruteEarlyCancelFrame            = 42u;
inline constexpr uint32_t kBruteSuperArmorEndFrame          = 44u;
inline constexpr uint32_t kBruteTotalFrames                 = 64u;

inline constexpr uint32_t kFeralStartupFrames               = 0u;
inline constexpr uint32_t kFeralActiveFwdEndFrame           = 17u;
inline constexpr uint32_t kFeralActiveSideBackEndFrame      = 14u;
inline constexpr uint32_t kFeralIframesEndFrame             = 18u;
inline constexpr uint32_t kFeralDashMoveEndFrame            = 22u;
inline constexpr uint32_t kFeralTotalFwdFrames              = 38u;
inline constexpr uint32_t kFeralTotalSideBackFrames         = 36u;

inline constexpr uint32_t kPhantomStartupFrames             = 0u;
inline constexpr uint32_t kPhantomActiveParryEndFrame       = 18u;
inline constexpr uint32_t kPhantomGuardEndFrame             = 30u;
inline constexpr uint32_t kPhantomMaxHoldFrames             = 180u;
inline constexpr uint32_t kPhantomReleaseRecovFrames        = 12u;

inline constexpr uint32_t kBurstSuccessIframes              = 24u;
inline constexpr uint32_t kBurstPromotionGraceFrames        = 24u;

struct BurstCounterApi {
    void* const*                p_g_actor_root              = nullptr;
    void* const*                p_g_hit_manager             = nullptr; // v4.1 Bug 1D: g_HitManager (0x047452E0) queue guard!
    CharLogic_TestActionStateFn fn_test_action_state        = nullptr;
    ActionFSM_HasFlagFn         fn_action_fsm_has_flag      = nullptr;
    BurstBreak_OnDefenderFn     fn_burst_break_on_defender  = nullptr;
    BurstBreak_OnAttackerFn     fn_burst_break_on_attacker  = nullptr;
    ActorRoot_GetEnemyListFn    fn_get_enemy_list           = nullptr;
    EnemyIter_BeginFn           fn_enemy_iter_begin         = nullptr;
    EnemyIter_NextFn            fn_enemy_iter_next          = nullptr;

    // v4.0 Zero-Damage Intercept & Synthetic Counter-Hit Pipeline
    HitResult_ResolveOwnerFn    fn_hit_result_resolve_owner = nullptr;
    HitInfo_CtorFn              fn_hit_info_ctor            = nullptr;
    BuildHitResultFn            fn_build_hit_result         = nullptr;
    SubmitHitFn                 fn_submit_hit               = nullptr;
    HitInfo_DtorFn              fn_hit_info_dtor            = nullptr;
    GetCommonAttackDataByIdFn   fn_get_common_attack_data   = nullptr;

    void BindFromResolved(const ResolvedAddresses& resolved) noexcept;
};

enum class BurstCounterPhase : uint8_t {
    Idle            = 0,
    BruteStartup    = 1,
    BruteActive     = 2,
    BruteRecovery   = 3,
    FeralDash       = 4,
    FeralRecovery   = 5,
    PhantomParry    = 6,
    PhantomGuard    = 7,
    PhantomHold     = 8,
    PhantomRelease  = 9,
    CounterSuccess  = 10,
    AwaitAction     = 11, // Request accepted, action/motion pair not yet observed. No defenses.
};

using BurstLogFn = void (*)(const char* msg) noexcept;

// v4.0 Animated + Damage-Dealing Brute / Feral / Phantom Burst Counter Engine (LT+B / Mod+F, 15 Reiryoku).
class BurstCounterController {
public:
    void Configure(const PluginConfig& cfg, BurstLogFn log_fn = nullptr) noexcept;
    void Reset() noexcept;

    void SetActiveForm(BurstForm form) noexcept {
        const auto old = active_form_.exchange(form, std::memory_order_acq_rel);
        if (old != form) {
            LogEvent("[BURST FORM] previous=%s current=%s", BurstFormToString(old), BurstFormToString(form));
        }
    }
    [[nodiscard]] BurstForm ActiveForm() const noexcept {
        return active_form_.load(std::memory_order_acquire);
    }

    // True reserves this request, including a delayed native transition.
    // TotalCasts and defense become visible only after a confirmed debit.
    bool TryTriggerBurstCounter(
        const BurstCounterApi& api,
        const MorphEngineApi&  morph_api,
        ProxyMorphController&  morph_ctrl,
        const InputAimGateway& input_gw,
        void*                  player_actor) noexcept;

    // Verify action ownership before deferred retaliation, then advance
    // animation windows or the existing 60 Hz timer when no reader is bound.
    void TickFrame(
        const BurstCounterApi& api,
        const MorphEngineApi&  morph_api,
        const InputAimGateway& input_gw,
        void*                  player_actor,
        float                  delta_frames_60) noexcept;

    // v4.0 Zero-Damage Intercept Midhook at HitResult_CanHit_Gate_78A7FE (0x0078A7FE):
    // Sets ctx.rax = 0 (0 HP / 0 Ki / 0 stagger / 0 status) on Red Burst hits intersecting Feral/Phantom
    // and queues deferred next-tick SubmitHit_7897B0 retaliation onto the attacker (works at ANY range!).
    bool HandleHitResultCanHitGate_78A7FE(
        SafetyHookContext&     ctx,
        const BurstCounterApi& api) noexcept;

    // 3 Verified Native Burst Break Promotion Midhooks (V3/V4_ENGINE_RE_SPEC.json):
    bool HandleAfterBurstBreakCheck_327432(
        SafetyHookContext&     ctx,
        const BurstCounterApi& api,
        const MorphEngineApi&  morph_api) noexcept;

    bool HandleBurstBreakReact_327D0A(SafetyHookContext& ctx) noexcept;

    bool HandleMasterDamageBurstBreak_795CA4(
        SafetyHookContext&     ctx,
        const BurstCounterApi& api) noexcept;

    // Wave 3 diagnostic telemetry: called from SpawnActorHitbox_2B7F30 midhook (rcx = actor*)
    void NotifyActorHitboxSpawned(void* actor) noexcept;

    // Defense hook integration helpers (lock-free atomics)
    [[nodiscard]] bool  IsActive() const noexcept { return phase_.load(std::memory_order_acquire) != BurstCounterPhase::Idle; }
    [[nodiscard]] BurstCounterPhase Phase() const noexcept { return phase_.load(std::memory_order_acquire); }
    [[nodiscard]] float GetIncomingDamageMultiplier(void* defender_char) const noexcept;
    [[nodiscard]] bool  HasActiveSuperArmor(void* defender_char) const noexcept;
    [[nodiscard]] bool  HasActiveGrabImmunity(void* defender_char) const noexcept;
    [[nodiscard]] bool  IsBurstPromotionActive() const noexcept;
    [[nodiscard]] bool  IsFeralActiveWindow() const noexcept;
    [[nodiscard]] bool  IsPhantomParryWindow() const noexcept;
    [[nodiscard]] bool  IsPhantomGuardOrParryWindow() const noexcept;

    [[nodiscard]] float    FlashTimer() const noexcept { return flash_timer_; }
    [[nodiscard]] uint32_t ElapsedFrames() const noexcept { return elapsed_frames_; }
    [[nodiscard]] uint32_t LastForcedActionCode() const noexcept { return last_forced_action_code_; }
    [[nodiscard]] float    LastForcedStartFrame() const noexcept { return last_forced_start_frame_; }
    [[nodiscard]] bool     HasPendingRetaliation() const noexcept {
        return pending_retaliation_target_.load(std::memory_order_acquire) != nullptr;
    }
    [[nodiscard]] uint64_t TotalCasts() const noexcept { return total_casts_; }
    [[nodiscard]] uint64_t TotalCounterSuccesses() const noexcept {
        return total_successes_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalIntercepts78A7FE() const noexcept {
        return total_intercepts_78a7fe_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalPhantomGuardBlocks() const noexcept {
        return total_phantom_guard_blocks_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalSyntheticRetaliations() const noexcept {
        return total_synthetic_retaliations_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalPromotions327432() const noexcept {
        return total_promotions_327432_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalReactOverrides327D0A() const noexcept {
        return total_react_overrides_327D0A_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalKiMultPromotions795CA4() const noexcept {
        return total_ki_mult_promotions_795CA4_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint32_t CastCanHitOnPlayer() const noexcept {
        return cast_canhit_on_player_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint32_t CastCanHitRed() const noexcept {
        return cast_canhit_red_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint32_t CastScanTicks() const noexcept {
        return cast_scan_ticks_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint32_t CastScanRedAny() const noexcept {
        return cast_scan_red_any_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint32_t CastHitboxesSpawned() const noexcept {
        return cast_hitboxes_spawned_.load(std::memory_order_relaxed);
    }

    // Exposed helper for unit tests: persistent static AttackData buffer (Bug 1A — NEVER on stack!)
    [[nodiscard]] static const uint8_t* GetPersistentRetaliationAttackData() noexcept;

    // Exposed helper for unit tests: scans g_actorRoot for nearest enemy in ActionState 0x75 within forward cone.
    [[nodiscard]] static void* FindRedBurstEnemyInForwardCone(
        const BurstCounterApi& api,
        void*                  player_actor,
        float                  player_yaw_rad,
        float                  max_range_cm,
        float                  min_forward_dot) noexcept;

    [[nodiscard]] static bool IsActorInRedBurst(
        const BurstCounterApi& api,
        void*                  character) noexcept;

private:
    // Diagnostic snapshots, relative to the facing at the request. They
    // are never used as movement, collision or hit inputs.
    struct MotionTrace {
        float x{}, z{}, yaw{}, age60{};
        bool have_origin{};
        uint32_t observed_action{};
        float requested60{}, advanced_at60{}, high_frame{}, max_step{}, max_interval60{};
        bool advanced{}, window_seen{};
    } trace_;
    void TraceMotionSample(uint32_t action, float frame) noexcept;
    void TracePhase(const char* event, void* actor, uint32_t code, uint32_t motion, float frame) noexcept;

    // The engine can still be playing Brute after CounterSuccess expires.
    struct BrutePlayback {
        void* actor{};
        float frame{};
        float advanced{};
        bool recovered{};
    } playback_{};
    bool CheckBruteReplay(const MorphEngineApi& api, void* player, float frame) noexcept;

    bool CommitBurstStart(const MorphEngineApi& api, void* player,
                          const void* arrival_receiver = nullptr) noexcept;
    void CommitFollowUp(const BurstCounterApi& api, const MorphEngineApi& morph_api,
                        void* player, void* target, const char* source_tag = nullptr) noexcept;
    bool SubmitSyntheticBurstRetaliation(
        const BurstCounterApi& api,
        void*                  player_actor,
        void*                  target_actor) noexcept;

    void TriggerNativeBurstBreakSuccess(
        const BurstCounterApi& api,
        const MorphEngineApi&  morph_api,
        void*                  player_actor,
        void*                  enemy_actor,
        const char*            source_tag,
        bool                   invoke_submit_hit = false) noexcept;

    void RecordActiveVfxHandle(uint32_t handle) noexcept;
    void StopAllActiveVfx(const MorphEngineApi& api, float fade_frames = 0.0f) noexcept;
    void RefreshDefenseAtomics() noexcept;
    void LogEvent(const char* fmt, ...) noexcept;

    PluginConfig                   cfg_{};
    BurstLogFn                     log_fn_ = nullptr;
    std::atomic<BurstForm>         active_form_{BurstForm::Brute};
    std::atomic<BurstCounterPhase> phase_{BurstCounterPhase::Idle};
    std::atomic<void*>             active_player_{nullptr};

    // Deferred next-tick retaliation queue (NEVER call SubmitHit_7897B0 inside HitQueue_Flush!)
    std::atomic<void*>             pending_retaliation_target_{nullptr};
    std::atomic<void*>             retaliation_promoted_target_{nullptr};

    // Cached lock-free defense flags updated every phase transition / frame
    std::atomic<float>             cached_dr_mult_{1.0f};
    std::atomic<bool>              cached_super_armor_{false};
    std::atomic<bool>              cached_grab_immune_{false};
    std::atomic<bool>              cached_promotion_active_{false};
    std::atomic<bool>              counter_triggered_this_cast_{false};
    std::atomic<void*>             native_melee_promoted_target_{nullptr};

    std::atomic<BurstForm>         cast_form_{BurstForm::Brute};
    // Main-thread state. Pending requests never reissue ForceChangeAction.
    void*                          awaiting_follow_up_      = nullptr;
    const char*                    pending_retal_source_    = nullptr;
    float                          awaiting_frames_         = 0.0f;
    ReiryokuSnapshot               pending_gauge_{};
    float                          pending_cost_ = 0.0f;
    float                          prior_motion_frame_      = -1.0f;
    float                          stalled_frames_           = 0.0f;
    float                          last_anim_frame_         = 0.0f;
    bool                           require_rewind_          = false;
    bool                           use_animation_           = false;
    bool                           feral_counter_open_      = false;
    bool                           brute_can_cancel_        = false;
    bool                           brute_armor_active_      = true;
    bool                           brute_swing_vfx_fired_   = false;
    int16_t                        requested_cam_x_         = 0;
    int16_t                        requested_cam_y_         = 0;
    float                          requested_stick_angle_   = 6.2831853f;
    int16_t                        requested_stick_x_       = 0;
    int16_t                        requested_stick_y_       = 0;
    bool                           phantom_saw_phys_hold_   = false;
    uint32_t                       phantom_jitter_miss_     = 0u;
    uint8_t                        feral_trail_stage_       = 0u;
    uint32_t                       phantom_hold_vfx_timer_  = 0u;
    std::array<uint32_t, 12>       active_vfx_handles_{};
    uint8_t                        active_vfx_count_        = 0u;
    uint32_t                       phantom_hold_vfx_handle_ = 0u;
    bool                           feral_is_forward_        = true;
    float                          feral_dash_dir_x_        = 0.0f;
    float                          feral_dash_dir_z_        = 1.0f;
    float                          feral_dash_yaw_deg_      = 0.0f;
    float                          feral_dash_origin_[4]{0.0f, 0.0f, 0.0f, 1.0f};
    float                          last_safe_pos_[4]{0.0f, 0.0f, 0.0f, 1.0f};
    uint32_t                       last_forced_action_code_ = 0u;
    float                          last_forced_start_frame_ = 0.0f;
    uint32_t                       elapsed_frames_          = 0u;
    float                          frame_accum_             = 0.0f;
    uint32_t                       hold_frames_             = 0u;
    uint32_t                       release_frames_          = 0u;
    uint32_t                       success_frames_          = 0u;
    float                          flash_timer_             = 0.0f;

    std::atomic<uint64_t>          total_casts_{0u};
    std::atomic<uint64_t>          total_successes_{0u};
    std::atomic<uint64_t>          total_intercepts_78a7fe_{0u};
    std::atomic<uint64_t>          total_phantom_guard_blocks_{0u};
    std::atomic<uint64_t>          total_synthetic_retaliations_{0u};
    std::atomic<uint64_t>          total_promotions_327432_{0u};
    std::atomic<uint64_t>          total_react_overrides_327D0A_{0u};
    std::atomic<uint64_t>          total_ki_mult_promotions_795CA4_{0u};

    // Wave 3 per-cast diagnostic counters (reset on CommitBurstStart / Reset)
    std::atomic<uint32_t>          cast_canhit_on_player_{0u};
    std::atomic<uint32_t>          cast_canhit_red_{0u};
    std::atomic<uint32_t>          cast_scan_ticks_{0u};
    std::atomic<uint32_t>          cast_scan_red_any_{0u};
    std::atomic<uint32_t>          cast_hitboxes_spawned_{0u};
    float                          brute_lunge_yaw_rad_ = 0.0f;
};

} // namespace yokai
