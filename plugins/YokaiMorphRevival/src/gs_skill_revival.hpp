#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "aob_resolver.hpp"
#include "config_and_catalog.hpp"
#include "input_lt_remap.hpp"
#include "proxy_morph_controller.hpp"
#include "soul_core_stat_scaler.hpp"
#include "summon_and_reiryoku.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

// Verified Nioh 3 Steam v2.02.0 Guardian Spirit combat summon signatures (V3/V4/V4.1 specs)
using ResMgr_RequestPreloadFn = void(__fastcall*)(uint32_t charaParamId, uint32_t loadMode, uint32_t flags);

inline constexpr uint32_t    kGuardianSpiritDedicatedSlot         = 0x1Eu; // 30 (native GS slot; never collides with 0x10..0x13 or 0x18..0x1B)
inline constexpr uint32_t    kGuardianSpiritPreloadMode           = 2u;    // ResMgr_RequestPreload loadMode=2 (GS)
inline constexpr std::size_t kClassicGsCatalogCount               = 12u;   // One talisman entry, seven native classics, four explicit proxies
inline constexpr uint32_t    kAmeNoMitoriGsId                     = 1002u;
inline constexpr uint32_t    kAmeNoMitoriCharaId                  = 0x00065136u; // Oh host for the optional N2Port bundle
inline constexpr uint32_t    kAmeNoMitoriEntryAction              = 0x518Au;     // Wave 2 isolated 01[278] 35f Swoop (sec2[7]) -> chains 0x518B
inline constexpr uint32_t    kAmeNoMitoriSecondAction             = 0x518Bu;     // Wave 2 isolated 01[278] 225f Lightning Tempest (sec2[8..10])
inline constexpr uint32_t    kAmeNoMitoriDurationCapFrames        = 265u;        // 35f + 225f + 5f margin

// Wave 9 player talisman fast-start trampoline route (a01[282] S[790] 0x2983 -> R[4494](dst_start_frame=75) ->
// S[796] 0x2989 walk-cast lower + S[795] 0x2988 upper-body mot=111 starting at f75, releasing at f104 -> ~0.50s!).
inline constexpr uint32_t    kActionTalismanSummonCast            = 0x2983u;
inline constexpr uint32_t    kActionTalismanSummonUpper           = 0x2988u;
inline constexpr uint16_t    kActionTalismanSummonWalk            = 0x2989u;
inline constexpr uint32_t    kActionKiPulsePerfect                = 0x05BAu; // Perfect Ki Pulse
inline constexpr uint32_t    kActionKiPulseNormal                 = 0x05BBu; // Normal Ki Pulse
inline constexpr float       kTalismanFastStartAnimFrame          = 75.0f;   // R[4494] dst_start_frame = 75
inline constexpr float       kTalismanReleaseAnimFrame            = 104.0f;  // Release at exact mot=111 f104!
inline constexpr float       kTalismanReleaseReal60Frame          = 38.0f;   // Fallback real60 elapsed frames
inline constexpr float       kTalismanKiPulseBufferStartAnimFrame = 86.0f;   // Pre-input buffer opens at f86
inline constexpr float       kTalismanKiPulseBufferStartReal60Frame = 8.0f;  // Fallback real60 pre-input buffer start
inline constexpr float       kTalismanKiPulseCancelAnimFrame      = 110.0f;  // Instant Ki-Pulse Cancel at >= f110
inline constexpr float       kTalismanKiPulseCancelReal60Frame    = 39.0f;   // Fallback real60 elapsed frames
inline constexpr float       kTalismanKiPulsePerfectEndAnimFrame  = 128.0f;  // Perfect Ki Pulse window f110..f128
inline constexpr float       kTalismanTotalReal60Frames           = 180.0f;  // Safety recovery timeout (180f covers full walk-cast)

struct ClassicGsSpec {
    uint32_t    id;                  // 1002 = Ame-no-Mitori, plus 11 classic slots
    uint32_t    chara_id;            // Playable CharacterParam ID (0x00065136 for the bird, 0x00093BCA for Ho-oh)
    uint32_t    action_code;         // Primary combat ActionFSM state
    uint32_t    alt_action_code;     // Secondary combat ActionFSM state (0x047C dive)
    bool        is_proxy;            // true = explicitly named substitute for a missing spirit
    bool        is_ultimate;         // true = configurable talisman entry with Ki Pulse cancel
    uint32_t    reiryoku_cost_int;   // Base cost. The UI and cast both apply the configured scale.
    uint32_t    duration_frames;     // 60 Hz duration / hard despawn cap (165 Ho-oh, 265 Ame-no-Mitori)
    bool        strict_despawn_cap;  // true on Ho-oh and Ame-no-Mitori for a strict per-host limit
    float       spawn_offset[3];     // Local (right, up, forward) spawn offset in cm
    const char* badge_key;           // Matches ui/gs_badge_<key>.png
    const char* name_zh;
    const char* name_en;
    const char* skill_name_zh;
    const char* skill_name_en;
    const char* element_zh;
    const char* summary_zh;
    const char* element_en;
    const char* summary_en;
};

struct GsRevivalApi {
    ResMgr_RequestPreloadFn  fn_request_preload = nullptr;
    UnloadCharacterAssetFn   fn_unload_asset    = nullptr;
    IsCharacterAssetLoadedFn fn_is_loaded       = nullptr;
    SpawnChildObjectFn       fn_spawn_child_obj = nullptr;
    GetChildSlotEntryFn      fn_get_child_entry = nullptr;
    GetChildCharacterFn      fn_get_child_char  = nullptr;
    DespawnChildSlotFn       fn_despawn_slot    = nullptr;

    void BindFromResolved(const ResolvedAddresses& resolved) noexcept;
};

[[nodiscard]] const std::array<ClassicGsSpec, kClassicGsCatalogCount>& GetClassicGsCatalog() noexcept;
[[nodiscard]] const ClassicGsSpec* FindClassicGsById(uint32_t gs_id) noexcept;
[[nodiscard]] std::vector<ClassicGsView> BuildClassicGsViews();
[[nodiscard]] std::vector<ClassicGsView> BuildClassicGsViews(const PluginConfig& cfg);

enum class GsCastStatus : uint8_t {
    Success = 0,
    Disabled,
    InvalidSpirit,
    InsufficientReiryoku,
    AssetLoading,
    SpawnFailed,
    SpawnPending,    // Submission accepted. No charge until the requested child is live.
    DebitUnconfirmed, // Native debit ran but the readback did not match. Never retry automatically.
};

using GsLogFn = void (*)(const char* msg) noexcept;

// Talisman and classic summons use the same validated slot and payment path.
class GsSkillRevivalController {
public:
    void Configure(const PluginConfig& cfg, GsLogFn log_fn = nullptr) noexcept;
    void Reset(const GsRevivalApi& api, bool unload_assets) noexcept;

    void SetActiveGsId(uint32_t gs_id) noexcept;
    [[nodiscard]] uint32_t ActiveGsId() const noexcept { return active_gs_id_; }
    void SetStandbyGsId(uint32_t gs_id) noexcept;
    [[nodiscard]] uint32_t StandbyGsId() const noexcept { return standby_gs_id_; }
    [[nodiscard]] const ClassicGsSpec* ActiveGsSpec() const noexcept;
    [[nodiscard]] uint32_t ActiveGsEffectiveCostInt() const noexcept;

    void SetTriggerMode(GsTriggerMode mode) noexcept;
    [[nodiscard]] GsTriggerMode TriggerMode() const noexcept { return trigger_mode_; }

    // Synchronizes strictly 1:1 ref-counted preload for the active GS (loadMode = 2).
    void SyncPreload(const GsRevivalApi& api) noexcept;

    // The trigger is edge-based. A user release may cancel a preload before it
    // starts. Once 0x2983 starts, no continued button press is required.
    [[nodiscard]] bool HasPendingCast() const noexcept;
    [[nodiscard]] bool IsWaitingForAsset() const noexcept;
    void CancelPendingCast() noexcept;

    // Success for a talisman means that the player action was accepted.
    // TotalCasts() advances only on a live, paid summon.
    [[nodiscard]] GsCastStatus TryCastActiveGsSkill(
        const GsRevivalApi&   api,
        const MorphEngineApi& morph_api,
        ProxyMorphController& morph_ctrl,
        void*                 player_actor,
        SoulCoreStatScaler*   stat_scaler = nullptr) noexcept;

    // 0x2983 release f20, Ki Pulse f22+, then a per-spirit lifetime.
    void TickFrame(
        const GsRevivalApi&    api,
        const MorphEngineApi&  morph_api,
        ProxyMorphController&  morph_ctrl,
        void*                  player_actor,
        float                  delta_frames_60,
        const InputAimGateway* input_gw    = nullptr,
        SoulCoreStatScaler*    stat_scaler = nullptr) noexcept;

    [[nodiscard]] uint32_t PreloadedCharaId() const noexcept { return preloaded_chara_id_; }
    [[nodiscard]] uint32_t StandbyPreloadedCharaId() const noexcept { return standby_chara_id_; }
    [[nodiscard]] bool     HasActiveGsSummon() const noexcept { return active_summon_running_; }
    [[nodiscard]] bool     IsTalismanCastActive() const noexcept { return talisman_cast_active_; }
    [[nodiscard]] bool     HasTalismanReleasedGs() const noexcept { return talisman_spawned_gs_; }
    [[nodiscard]] bool     IsTalismanKiPulseBuffered() const noexcept { return talisman_kipulse_buffered_; }
    [[nodiscard]] uint32_t LastPlayerForcedAction() const noexcept { return last_player_forced_action_; }
    [[nodiscard]] uint32_t ActiveSummonFrames() const noexcept { return active_summon_frames_; }
    [[nodiscard]] uint32_t ActiveSummonCapFrames() const noexcept { return active_summon_cap_frames_; }
    [[nodiscard]] float    FlashTimer() const noexcept { return flash_timer_; }
    [[nodiscard]] uint64_t TotalCasts() const noexcept { return total_casts_; }
    [[nodiscard]] uint64_t TotalTailCapDespawns() const noexcept { return total_tail_cap_despawns_; }
    [[nodiscard]] uint64_t TotalTalismanKiPulseCancels() const noexcept { return total_talisman_kipulse_cancels_; }
    [[nodiscard]] uint64_t ActiveSummonHitboxesSpawned() const noexcept {
        return cast_hitboxes_spawned_.load(std::memory_order_relaxed);
    }

    // Wave 3 diagnostic telemetry: called from SpawnActorHitbox_2B7F30 midhook (rcx = actor*)
    void NotifyActorHitboxSpawned(void* actor) noexcept;

private:
    enum class CastPhase : uint8_t { Idle, Asset, Talisman, Child };
    struct CastRequest {
        CastPhase             phase = CastPhase::Idle;
        const ClassicGsSpec*  spec = nullptr;
        void*                 actor = nullptr; // Comparison only. Always use the current actor for calls.
        uint32_t              cost_int = 0u;
        bool                  match_native = false;
        ReiryokuSource        source{};
        int32_t               child_request = -1;
        double                elapsed = 0.0;
        void*                 child_actor = nullptr; // Comparison only, bound once after submission.
        bool                  kick_sent = false;
        uint32_t              observed_action = UINT32_MAX;
        uint32_t              observed_motion = UINT32_MAX;
        bool                  cancelled = false;
    };

    GsCastStatus StartLoadedCast(
        const GsRevivalApi&   api,
        const MorphEngineApi& morph_api,
        ProxyMorphController& morph_ctrl,
        void*                 player_actor,
        SoulCoreStatScaler*   stat_scaler) noexcept;

    GsCastStatus SpawnSpiritNow(
        const GsRevivalApi&   api,
        const MorphEngineApi& morph_api,
        void*                 player_actor,
        const Vec4&           player_pos,
        float                 yaw_rad,
        SoulCoreStatScaler*   stat_scaler) noexcept;

    GsCastStatus PollPendingChild(
        const GsRevivalApi&   api,
        const MorphEngineApi& morph_api,
        void*                 player_actor,
        SoulCoreStatScaler*   stat_scaler) noexcept;

    void TickActiveSummon(
        const GsRevivalApi&   api,
        const MorphEngineApi& morph_api,
        void*                 player_actor,
        float                 df,
        SoulCoreStatScaler*   stat_scaler) noexcept;

    void ClearTalisman(const MorphEngineApi* morph_api = nullptr) noexcept;
    void StopTalismanHandVfx(const MorphEngineApi* morph_api) noexcept;
    void ClearActiveSummon(SoulCoreStatScaler* stat_scaler, const char* reason) noexcept;
    void SampleMitoriDamage(const SoulCoreStatScaler* scaler, uint32_t action, uint32_t motion) noexcept;
    // Age is measured from the child submission. A sampled animation window
    // and a matched computation are two separate observations.
    void ReportRoute(const MorphEngineApi& api, void* player, void* fresh_child,
                     uint64_t cast, uint32_t id, const char* event, uint32_t action,
                     uint32_t motion, double age, uint64_t callbacks, float anim = -1.0f) noexcept;
    void SampleAttack(const MorphEngineApi& api, void* player, void* fresh_child,
                      uint32_t action, uint32_t motion, bool changed) noexcept;

    void LogEvent(const char* fmt, ...) noexcept;

    PluginConfig         cfg_{};
    GsLogFn              log_fn_                         = nullptr;
    uint32_t             active_gs_id_                   = kAmeNoMitoriGsId; // v4.0 Default: Ame-no-Mitori (1002)
    uint32_t             standby_gs_id_                  = 0u;               // Wave 9: Opposite style GS for zero-latency Style Shift
    GsTriggerMode        trigger_mode_                   = GsTriggerMode::DedicatedLtRt;
    uint32_t             preloaded_chara_id_             = 0u;
    uint32_t             standby_chara_id_               = 0u;

    uint32_t             retained_chara_id_              = 0u;
    CastRequest          pending_{};
    void*                talisman_actor_                 = nullptr;
    void*                active_actor_                   = nullptr;
    void*                active_child_                   = nullptr;
    uint32_t             observed_child_motion_          = UINT32_MAX;
    uint32_t             observed_child_action_          = UINT32_MAX;

    // Only the active, confirmed bird can collect matched slot callbacks.
    // These are cumulative damage computations, not proof of HP loss or lightning.
    struct MitoriWatch {
        uint64_t cast = 0u;
        const SoulCoreStatScaler* source = nullptr; // Identity only. Never dereference stored pointers.
        uint64_t prior = 0u;
        uint64_t observed = 0u;
        float age = 0.0f;
        uint32_t action = 0u;
        uint32_t motion = 0u;
        double submission_delay = 0.0;
        bool   saw_swoop = false;
        bool   saw_strike = false;
        bool   vfx_swoop1 = false;
        bool   vfx_swoop2 = false;
        bool   vfx_swoop3 = false;
        bool   vfx_clap1 = false;
        bool   vfx_clap2 = false;
        bool   vfx_clap3 = false;
    } mitori_watch_{};
    // Wave 6 Ame-no-Mitori smooth ease-out swoop curve & lock-on anchor ([90,900]cm locked, 420cm unlocked).
    struct MitoriTrackState {
        bool  active      = false;
        bool  locked      = false;
        float spawn_x     = 0.0f;
        float spawn_y     = 0.0f;
        float spawn_z     = 0.0f;
        float base_y      = 0.0f;
        float fwd_x       = 0.0f;
        float fwd_z       = 1.0f;
        float target_x    = 0.0f;
        float target_y    = 0.0f;
        float target_z    = 0.0f;
        float target_dist = 420.0f;
        bool  logged_p1   = false;
        bool  logged_p2   = false;
    } mitori_track_{};
    std::atomic<void*>   active_child_atomic_{nullptr};
    std::atomic<uint64_t> cast_hitboxes_spawned_{0u};
    uint64_t gs_request_sequence_ = 0u;

    // 0x2983 and Ki Pulse recovery can outlast the paid child request.
    bool                 talisman_cast_active_           = false;
    bool                 talisman_spawned_gs_            = false;
    bool                 talisman_wait_anim_reset_       = false;
    bool                 talisman_had_animation_         = false;
    float                talisman_previous_frame_        = 0.0f;
    bool                 talisman_had_action_reader_     = false;
    bool                 talisman_entered_action_        = false;
    bool                 talisman_kipulse_buffered_      = false;
    // Accumulate before rounding to the frame API's float precision at a gate.
    // Fractional deltas at 90/144/165 Hz otherwise move exact boundaries.
    double               talisman_elapsed_real60_        = 0.0;
    double               talisman_before_entry_real60_   = 0.0;
    uint32_t             talisman_hand_vfx_handle_       = 0u;
    uint32_t             pending_stop_hand_vfx_handle_   = 0u;
    double               talisman_release_real60_        = -1.0;
    uint32_t             last_player_forced_action_      = 0u;

    bool                 active_summon_running_          = false;
    uint32_t             active_summon_chara_id_         = 0u;
    uint32_t             active_summon_action_           = 0x048Bu;
    uint32_t             active_summon_frames_           = 0u;
    uint32_t             active_summon_cap_frames_       = 0u;
    bool                 action_kick_sent_               = false;
    float                frame_accum_                    = 0.0f;

    float                flash_timer_                    = 0.0f;

    uint64_t             total_casts_                    = 0u;
    uint64_t             total_tail_cap_despawns_        = 0u;
    uint64_t             total_talisman_kipulse_cancels_ = 0u;
};

} // namespace yokai
