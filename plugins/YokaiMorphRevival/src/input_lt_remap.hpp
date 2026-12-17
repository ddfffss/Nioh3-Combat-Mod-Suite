#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include "safetyhook.hpp"
#include "config_and_catalog.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

// Verified archive_03[1087] Nioh 3 UI_InputMgr ui_key_ids (FIXED all 6 scrambled directions from V4_ENGINE_RE_SPEC.json!)
inline constexpr uint32_t kUiKeyA           = 0x1Du;
inline constexpr uint32_t kUiKeyB           = 0x01u;
inline constexpr uint32_t kUiKeyX           = 0x6Au;
inline constexpr uint32_t kUiKeyY           = 0x54u;
inline constexpr uint32_t kUiKeyDPadUp      = 0x24u;
inline constexpr uint32_t kUiKeyDPadDown    = 0x17u; // Fixed in v4.0 (was 0x6E)
inline constexpr uint32_t kUiKeyDPadLeft    = 0x30u; // Fixed in v4.0 (was 0x17)
inline constexpr uint32_t kUiKeyDPadRight   = 0x6Eu; // Fixed in v4.0 (was 0x30)
inline constexpr uint32_t kUiKeyLStickUp    = 0x19u;
inline constexpr uint32_t kUiKeyLStickDown  = 0x49u; // Fixed in v4.0 (was 0x14)
inline constexpr uint32_t kUiKeyLStickLeft  = 0x66u; // Fixed in v4.0 (was 0x49)
inline constexpr uint32_t kUiKeyLStickRight = 0x14u; // Fixed in v4.0 (was 0x66)
inline constexpr uint32_t kUiKeyLB          = 0x27u;
inline constexpr uint32_t kUiKeyRB          = 0x64u;
inline constexpr uint32_t kUiKeyL3          = 0x5Du; // Primary Shrine Attunement Menu toggle / Tab 0 sort cycle
inline constexpr uint32_t kUiKeyR3          = 0x52u; // Secondary fallback toggle
inline constexpr uint32_t kUiKeyLmb         = 0x51u; // UI LMB action node (cleared while Shrine Menu open)

// Verified Nioh 3 Steam v2.02.0 raw_dev active_device values (raw_dev + 0x438, UI + 0x94, Combat + 0x5C8)
inline constexpr int32_t kRawDevicePS     = 1; // PlayStation (libScePad) / DirectInput (+0x48 / +0x88)
inline constexpr int32_t kRawDeviceXbox   = 2; // Xbox / XInput (+0x188 / +0x1C8)
inline constexpr int32_t kRawDeviceKbm    = 3; // Keyboard + Mouse (+0x2C8 / +0x308)

// Verified raw_dev MSVC std::unordered_map<int32_t, uint8_t> offsets
inline constexpr std::size_t kRawDevActiveDeviceOff   = 0x438u;
inline constexpr std::size_t kRawDevPsHeldMapOff      = 0x048u;
inline constexpr std::size_t kRawDevPsPressMapOff     = 0x088u;
inline constexpr std::size_t kRawDevXboxHeldMapOff    = 0x188u;
inline constexpr std::size_t kRawDevXboxPressMapOff   = 0x1C8u;
inline constexpr std::size_t kRawDevKbmHeldMapOff     = 0x2C8u;
inline constexpr std::size_t kRawDevKbmPressMapOff    = 0x308u;

// Verified physical key IDs (100% immune to Dodge/Jump & Confirm/Cancel remaps!)
namespace phys_keys {
// dev == 1: PlayStation / DirectInput (.rdata 0x0398D5A0)
inline constexpr int32_t kPsX       = 122;
inline constexpr int32_t kPsY       = 48;
inline constexpr int32_t kPsA       = 50;
inline constexpr int32_t kPsB       = 33;
inline constexpr int32_t kPsLT      = 26;
inline constexpr int32_t kPsRT      = 100;
inline constexpr int32_t kPsLB      = 88;
inline constexpr int32_t kPsRB      = 2;
inline constexpr int32_t kPsL3      = 113;
inline constexpr int32_t kPsR3      = 34;

// dev == 2: Xbox / XInput (.rdata 0x0398D4D0 + 0x02974EF8)
inline constexpr int32_t kXboxX     = 29;
inline constexpr int32_t kXboxY     = 27;
inline constexpr int32_t kXboxA     = 100;
inline constexpr int32_t kXboxB     = 6;
inline constexpr int32_t kXboxLT    = 97;
inline constexpr int32_t kXboxRT    = 87;
inline constexpr int32_t kXboxLB    = 40;
inline constexpr int32_t kXboxRB    = 88;
inline constexpr int32_t kXboxL3    = 66;
inline constexpr int32_t kXboxR3    = 102;

// dev == 3: Keyboard + Mouse (.rdata 0x0398D620 + MouseMgr_PollButtons_43458C)
inline constexpr int32_t kKbmL        = 19;
inline constexpr int32_t kKbmLAlt     = 238;
inline constexpr int32_t kKbmRAlt     = 12;
inline constexpr int32_t kKbmF        = 136;
inline constexpr int32_t kKbmE        = 153;
inline constexpr int32_t kKbmR        = 105; // Default KBM Ki Pulse key / Shrine style toggle
inline constexpr int32_t kKbm1        = 56;  // Shrine direct Samurai style select
inline constexpr int32_t kKbm2        = 37;  // Shrine direct Ninja style select
inline constexpr int32_t kKbmQ        = 82;
inline constexpr int32_t kKbmW        = 30;
inline constexpr int32_t kKbmA        = 108;
inline constexpr int32_t kKbmS        = 212;
inline constexpr int32_t kKbmD        = 172;
inline constexpr int32_t kKbmUp       = 326;
inline constexpr int32_t kKbmDown     = 335;
inline constexpr int32_t kKbmLeft     = 429;
inline constexpr int32_t kKbmRight    = 509;
inline constexpr int32_t kKbmEnter    = 116;
inline constexpr int32_t kKbmNumEnter = 489;
inline constexpr int32_t kKbmSpace    = 150;
inline constexpr int32_t kKbmEsc      = 240;
inline constexpr int32_t kKbmTab      = 57;
inline constexpr int32_t kKbmLmb      = 181; // 0xB5
inline constexpr int32_t kKbmRmb      = 11;
inline constexpr int32_t kKbmMmb      = 299;
inline constexpr int32_t kKbmMouse4   = 427;
inline constexpr int32_t kKbmMouse5   = 68;
inline constexpr int32_t kKbmWheelUp  = 81;
inline constexpr int32_t kKbmWheelDn  = 59;
} // namespace phys_keys

inline constexpr int32_t kRawKeyMouseLmb = phys_keys::kKbmLmb;

// Verified MSVC std::unordered_map<uint32_t, UIKeyState> node layout in UI_InputMgr+0x48
struct UiKeyStateNode {
    UiKeyStateNode* next          = nullptr; // +0x00
    UiKeyStateNode* prev          = nullptr; // +0x08
    uint32_t        ui_key_id     = 0u;      // +0x10
    uint8_t         prev_held     = 0u;      // +0x14
    uint8_t         just_pressed  = 0u;      // +0x15
    uint8_t         held          = 0u;      // +0x16
    uint8_t         just_released = 0u;      // +0x17
    float           hold_time     = 0.0f;    // +0x18
};
static_assert(offsetof(UiKeyStateNode, ui_key_id) == 0x10u);
static_assert(offsetof(UiKeyStateNode, just_pressed) == 0x15u);
static_assert(offsetof(UiKeyStateNode, held) == 0x16u);
static_assert(offsetof(UiKeyStateNode, just_released) == 0x17u);
static_assert(offsetof(UiKeyStateNode, hold_time) == 0x18u);

// Verified canonical Nioh 3 input_codes (archive_03[1245])
inline constexpr uint32_t kInputCodeX              = 0x0000u; // Quick Attack
inline constexpr uint32_t kInputCodeY              = 0x0001u; // Strong Attack
inline constexpr uint32_t kInputCodeB              = 0x0002u; // Dodge / Sprint
inline constexpr uint32_t kInputCodeRB             = 0x0003u; // Stance / Interact
inline constexpr uint32_t kInputCodeLB             = 0x0005u; // Guard (NEVER blocked while holding LT!)
inline constexpr uint32_t kInputCodeRTHipFire      = 0x0006u; // Legacy hip-fire
inline constexpr uint32_t kInputCodeLockOn         = 0x0007u; // R3 Lock-On (keep unmasked during morph)
inline constexpr uint32_t kInputCodeLT             = 0x000Bu; // Ranged Aim -> Gamepad LT / KBM LAlt Yokai Modifier
inline constexpr uint32_t kInputCodeAim            = kInputCodeLT;
inline constexpr uint32_t kInputCodeRTAimFire      = 0x000Fu; // Aim Fire (Context 3: Aim Only)
inline constexpr uint32_t kInputCodeSheatheIai     = 0x0014u; // RB + B Sheathe / Iai
inline constexpr uint32_t kInputCodeKiPulse        = 0x0017u; // Ki Pulse (also Talisman cancel tech!)
inline constexpr uint32_t kInputCodeUseItem        = 0x0018u; // Vanilla UseItem (preserved in RingBuf when fsm+0x9B0 != 0!)
inline constexpr uint32_t kInputCodeAimZoom        = 0x0027u; // R3 Aim Zoom (keep unmasked during morph)
inline constexpr uint32_t kInputCodeL3Crouch       = 0x003Bu; // L3 Crouch (suppressed on LT+L3 Aim latch)
inline constexpr uint32_t kInputCodeA              = 0x003Eu; // Jump (suppressed alongside 0x0002 for A/B swap immunity)
inline constexpr uint32_t kInputCodeL3Sprint       = 0x003Fu; // L3 Sprint (suppressed on LT+L3 Aim latch)
inline constexpr uint32_t kInputCodeHighStance     = 0x009Cu;
inline constexpr uint32_t kInputCodeMidStance      = 0x009Du;
inline constexpr uint32_t kInputCodeLowStance      = 0x009Eu;
inline constexpr uint32_t kInputCodeAimSwitchAmmo1 = 0x009Fu;
inline constexpr uint32_t kInputCodeAimSwitchAmmo2 = 0x00A0u;
inline constexpr uint32_t kInputCodeGS1            = 0x00A4u; // Guardian Spirit Skill 1 (LB + Y) -> cancels Yokai Morph
inline constexpr uint32_t kInputCodeGS2            = 0x00A5u; // Guardian Spirit Skill 2 (LB + X) -> cancels Yokai Morph
inline constexpr uint32_t kInputCodeGS3            = 0x00A6u; // Guardian Spirit Skill 3 -> cancels Yokai Morph
inline constexpr uint32_t kInputCodeRTStyleShift   = 0x00A8u; // Style Shift (转心) -> cancels Yokai Morph
inline constexpr uint32_t kInputCodeRTBurstBreak   = 0x00AAu; // Burst Break Alt (转心) -> cancels Yokai Morph
inline constexpr uint32_t kInputCodeL3Alt          = 0x00B7u; // L3 Alt (suppressed on LT+L3 Aim latch)

inline constexpr uint32_t kPreInputWindowFrames    = 20u;     // ~333ms @ 60fps post-morph pre-input buffer

using IsPlayerInRangedAimFn = bool(__fastcall*)();
using RawPhysKeyQueryFn     = bool(__fastcall*)(void* raw_dev, int32_t phys_key_id);

enum class MorphCancelKind : uint8_t {
    None       = 0,
    StyleShift = 1,
    GsSkill    = 2,
    Burst      = 3,
    UltGs      = 4,
};

// Optional synchronous 0-frame-latency cancel callback invoked directly inside CombatInput_Suppress_43647C
// (same game thread as ActionFSM::Update!) so Style Shift / GS Skill transitions happen with 0-frame latency
// and ZERO 0x0000 Idle flash!
using ImmediateMorphCancelFn = bool (*)(MorphCancelKind kind, uint32_t input_code, void* user_ctx) noexcept;

struct InputPhysicalApi {
    void* const*      p_g_input_manager         = nullptr;
    RawPhysKeyQueryFn fn_ps_is_key_held         = nullptr; // dev==1 PS/DInput (0x004324DC)
    RawPhysKeyQueryFn fn_ps_is_key_pressed      = nullptr; // dev==1 PS/DInput (0x00432138)
    RawPhysKeyQueryFn fn_xinput_is_key_held     = nullptr; // dev==2 Xbox/XInput (0x02974344)
    RawPhysKeyQueryFn fn_xinput_is_key_pressed  = nullptr; // dev==2 Xbox/XInput (0x02974B7C)
    RawPhysKeyQueryFn fn_kbm_is_key_held        = nullptr; // dev==3 KBM (0x004340BC)
    RawPhysKeyQueryFn fn_kbm_is_key_pressed     = nullptr; // dev==3 KBM (0x004340EC)
    // Legacy aliases preserved for existing test fixtures
    RawPhysKeyQueryFn fn_gamepad_is_key_held    = nullptr;
    RawPhysKeyQueryFn fn_gamepad_is_key_pressed = nullptr;
    // Production Nioh3.exe mode: read raw_dev's MSVC std::unordered_map<int32_t, uint8_t> directly
    // without calling Nioh3.exe's throwing .at(key).
    bool              use_direct_map_read       = false;
};

struct PhysicalInputSnapshot {
    bool    resolved          = false;
    int32_t active_device     = 0; // 1=PS/DInput, 2=Xbox/XInput, 3=KBM

    // Physical Gamepad buttons (resolved from dev 1 PS or dev 2 Xbox maps — immune to A/B swap!)
    bool    gp_lt_held        = false;
    bool    gp_lt_pressed     = false;
    bool    gp_rt_held        = false;
    bool    gp_rt_pressed     = false;
    bool    gp_lb_held        = false;
    bool    gp_lb_pressed     = false;
    bool    gp_rb_held        = false;
    bool    gp_rb_pressed     = false;
    bool    gp_x_held         = false;
    bool    gp_x_pressed      = false;
    bool    gp_y_held         = false;
    bool    gp_y_pressed      = false;
    bool    gp_a_held         = false;
    bool    gp_a_pressed      = false;
    bool    gp_b_held         = false;
    bool    gp_b_pressed      = false;
    bool    gp_l3_held        = false;
    bool    gp_l3_pressed     = false;
    bool    gp_r3_held        = false;
    bool    gp_r3_pressed     = false;

    // Physical KBM keys (dev 3 +0x2C8 / +0x308)
    bool    kbm_mod_held      = false;
    bool    kbm_mod_pressed   = false;
    bool    kbm_slot_held[3]{};
    bool    kbm_slot_pressed[3]{};
    bool    kbm_burst_held    = false;
    bool    kbm_burst_pressed = false;
    bool    kbm_ult_gs_held   = false;
    bool    kbm_ult_gs_pressed = false;
    bool    kbm_kipulse_pressed = false; // Physical KBM Ki-Pulse key ('R' = 105)
    bool    kbm_rmb_held        = false; // Physical KBM RMB (11) -> preserves native RMB Aim!

    bool    gp_any_edge       = false;
    bool    kbm_any_edge      = false;
};

struct PhysicalAimFireState {
    bool     resolved            = false;
    bool     held                = false;
    bool     pressed             = false;
    int32_t  active_device       = 0; // 1=PS/DInput, 2=Xbox/XInput, 3=KBM
    int32_t  ps_key1             = -1;
    int32_t  ps_key2             = -1;
    int32_t  xbox_key1           = -1;
    int32_t  xbox_key2           = -1;
    int32_t  kbm_key1a           = -1;
    int32_t  kbm_key1b           = -1;
    int32_t  kbm_key2a           = -1;
    int32_t  kbm_key2b           = -1;
    uint32_t colliding_code_mask = 0;
    uint32_t diag_nodes_visited  = 0;
};

inline constexpr bool HasInputBit(const uint64_t mask[4], uint32_t code) noexcept {
    return code < 256u && ((mask[code >> 6u] & (1ULL << (code & 63u))) != 0ULL);
}

inline constexpr void SetInputBit(uint64_t mask[4], uint32_t code) noexcept {
    if (code < 256u) {
        mask[code >> 6u] |= (1ULL << (code & 63u));
    }
}

inline constexpr void ClearInputBit(uint64_t mask[4], uint32_t code) noexcept {
    if (code < 256u) {
        mask[code >> 6u] &= ~(1ULL << (code & 63u));
    }
}

// Authoritative 52-code archive_01[240] Ranged Aim action code check (0 player melee collisions).
[[nodiscard]] inline constexpr bool IsRangedAimActionCode(uint16_t code) noexcept {
    return code == 0x0453u || code == 0x0454u || code == 0x03B1u || code == 0x03BBu ||
           (code >= 0x1F36u && code <= 0x1F38u) ||
           (code >= 0x6D60u && code <= 0x6D8Cu);
}

struct LiveRawInputSnapshot {
    uint64_t        held[4]{};
    uint64_t        just_pressed[4]{};
    uint64_t        just_released[4]{};
    int16_t         lstick_cam_x     = 0;
    int16_t         lstick_cam_y     = 0;
    int16_t         lstick_raw_x     = 0;
    int16_t         lstick_raw_y     = 0;
    int32_t         lstick_tier      = 0;
    float           lstick_angle     = 6.2831853f;
    int32_t         raw_device_id    = 0; // 1=PS, 2=Xbox, 3=KBM
    InputDeviceKind active_device    = InputDeviceKind::Gamepad;
    bool            modifier_held    = false; // LT (Gamepad) or KbmYokaiModKey (KBM)
    bool            ki_pulse_just_pressed = false; // Logical 0x0017/RB + physical PS/Xbox RB + KBM R (Bug 4C!)
    // Rebound physical B/Circle or the configured KBM counter key, before suppression.
    bool            burst_held_valid = false;
    bool            burst_held       = false;
};

using InputLogFn = void (*)(const char* msg) noexcept;

class InputAimGateway {
public:
    void Reset() noexcept;
    void SetLogSink(InputLogFn log_fn) noexcept { log_fn_ = log_fn; }
    void SetUiBridge(UiSharedBridge* bridge) noexcept { ui_bridge_ = bridge; }
    void SetImmediateMorphCancelCallback(ImmediateMorphCancelFn cb, void* user_ctx) noexcept {
        immediate_cancel_cb_  = cb;
        immediate_cancel_ctx_ = user_ctx;
    }

    // Entry point invoked directly by SafetyHookMid at CombatInput_Suppress_43647C (0x0043647C).
    void HandleMidHook(
        SafetyHookContext&      ctx,
        bool                    proxy_morph_active,
        const PluginConfig&     cfg,
        IsPlayerInRangedAimFn   fn_is_in_aim,
        const InputPhysicalApi* phys_api        = nullptr,
        GsTriggerMode           gs_trigger_mode = GsTriggerMode::DedicatedLtRt) noexcept;

    // Lower-level testable helper operating directly on raw stack masks + physical snapshot + aim state.
    void ProcessPlayerInputFrame(
        uint64_t                     held[4],
        uint64_t                     pressed[4],
        bool                         in_aim,
        bool                         proxy_morph_active,
        const PluginConfig&          cfg,
        const PhysicalInputSnapshot* phys            = nullptr,
        GsTriggerMode                gs_trigger_mode = GsTriggerMode::DedicatedLtRt,
        uint64_t                     now_ms          = 0u) noexcept;

    // Entry point invoked by SafetyHookMid at UI_InputMgr_AfterPoll_4354AF (0x004354AF).
    static void HandleUiInputAfterPollMidHook(
        SafetyHookContext&  ctx,
        bool                shrine_open,
        const PluginConfig& cfg,
        UiSharedBridge&     bridge,
        bool                wndproc_handles_kbm = false) noexcept;

    // Direct testable helper operating on a UI_InputMgr sentinel list + raw_dev buffer.
    static ShrineMenuInputEvent ProcessUiInputNodes(
        UiKeyStateNode*     sentinel_head,
        uint8_t*            raw_dev_base,
        bool                shrine_open,
        const PluginConfig& cfg,
        UiSharedBridge&     bridge,
        bool                wndproc_handles_kbm = false) noexcept;

    static void ResetUiInputLatch() noexcept;

    // SEH-protected physical input reader for PS (dev=1), Xbox XInput (dev=2), and KBM (dev=3).
    [[nodiscard]] static PhysicalInputSnapshot QueryPhysicalInputs(
        const InputPhysicalApi* phys_api,
        const PluginConfig&     cfg) noexcept;

    // SEH-protected reader for live AimFire (rec_id=13) across corrected 3-device table.
    [[nodiscard]] static PhysicalAimFireState QueryPhysicalAimFire(const InputPhysicalApi* phys_api) noexcept;

    [[nodiscard]] std::optional<uint8_t> PeekQueuedYokaiSlot() const noexcept;
    [[nodiscard]] std::optional<uint8_t> ConsumeQueuedYokaiSlot() noexcept;
    void ClearQueuedYokaiSlot() noexcept;

    [[nodiscard]] bool ConsumeQueuedBurstCounter() noexcept;
    void ClearQueuedBurstCounter() noexcept;

    [[nodiscard]] bool ConsumeQueuedClassicGs() noexcept;
    void ClearQueuedClassicGs() noexcept;

    [[nodiscard]] bool ConsumeEarlyCancelRequested() noexcept;
    [[nodiscard]] MorphCancelKind LastEarlyCancelKind() const noexcept {
        return last_early_cancel_kind_.load(std::memory_order_acquire);
    }
    void ClearEarlyCancelRequested() noexcept;
    void ClearPendingCancelReplay() noexcept;

    [[nodiscard]] LiveRawInputSnapshot GetRawSnapshot() const noexcept;
    [[nodiscard]] InputDeviceKind ActiveDevice() const noexcept {
        return active_device_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool IsAimLatched() const noexcept { return aim_latch_ || kbm_aim_latch_; }
    [[nodiscard]] bool IsKbmAimLatched() const noexcept { return kbm_aim_latch_; }
    [[nodiscard]] int  AimGraceFrames() const noexcept {
        return aim_grace_frames_ > kbm_aim_grace_frames_ ? aim_grace_frames_ : kbm_aim_grace_frames_;
    }
    [[nodiscard]] bool IsRtSuppressed() const noexcept { return suppress_rt_until_release_; }

    // Exposed for unit tests: clears 16x0x60 InputRingBuf while optionally preserving UseItem bit 0x0018 (Bug 2C)
    static void ClearInputRingBufSlots(uint8_t* ringbuf_16x60, bool preserve_use_item) noexcept;

    // Exposed for unit tests to inspect / verify Ranged Aim dual detection
    [[nodiscard]] static bool DetectInRangedAim(IsPlayerInRangedAimFn fn_is_in_aim, void* fsm) noexcept;

private:
    void QueueYokaiSlot(uint8_t slot) noexcept;
    void UpdateActiveDevice(InputDeviceKind dev) noexcept;

    void*    last_actor_                 = nullptr;
    uint64_t prev_raw_held_[4]{};
    bool     aim_latch_                  = false;
    int      aim_grace_frames_           = 0;
    bool     prev_gp_lt_held_            = false;
    bool     lt_used_for_chord_          = false;
    uint64_t lt_last_tap_release_ms_     = 0u;
    uint64_t lt_last_press_ms_           = 0u;
    uint64_t synth_clock_ms_             = 0u;

    bool     suppress_rt_until_release_  = false;
    uint32_t suppress_rt_collision_mask_ = 0u;
    bool     suppress_lt_until_release_  = false;
    bool     suppress_lb_until_release_  = false;
    bool     suppress_l3_until_release_  = false;
    uint8_t  suppress_face_mask_         = 0u; // bit 0=X, 1=Y, 2=B, 3=A

    // Unified KBM DoubleTapMod state machine (mirrors Gamepad DoubleTapLT_Or_LTL3)
    bool     kbm_aim_latch_               = false;
    int      kbm_aim_grace_frames_        = 0;
    bool     prev_kbm_mod_held_           = false;
    bool     kbm_mod_used_for_chord_      = false;
    uint64_t kbm_mod_last_tap_release_ms_ = 0u;
    uint64_t kbm_mod_last_press_ms_       = 0u;
    uint8_t  kbm_suppress_chord_mask_     = 0u; // bit 0..2=slots 0..2, bit 3=burst, bit 4=ult_gs

    // Active-morph cancel replay & post-morph pre-input buffer
    bool     prev_proxy_morph_active_           = false;
    uint32_t morph_frame_counter_               = 0u;
    uint32_t pending_cancel_replay_code_        = 0xFFFFFFFFu;
    bool     pending_cancel_is_gs_              = false;
    uint32_t pending_cancel_replay_frames_left_ = 0u;
    uint32_t buf_dodge_frame_                   = 0u;
    uint32_t buf_quick_frame_                   = 0u;
    uint32_t buf_strong_frame_                  = 0u;
    uint32_t buf_jump_frame_                    = 0u;
    uint32_t buf_sheathe_frame_                 = 0u;
    uint32_t delayed_followup_code_             = 0xFFFFFFFFu;
    uint32_t delayed_followup_countdown_        = 0u;
    bool     need_ringbuf_wipe_                 = false;

    LiveRawInputSnapshot         raw_snapshot_{};
    std::atomic<InputDeviceKind> active_device_{InputDeviceKind::Gamepad};
    std::atomic<int32_t>         queued_yokai_slot_{-1};
    std::atomic<bool>            queued_burst_counter_{false};
    std::atomic<bool>            queued_classic_gs_{false};
    std::atomic<bool>            early_cancel_requested_{false};
    std::atomic<MorphCancelKind> last_early_cancel_kind_{MorphCancelKind::None};

    UiSharedBridge*        ui_bridge_            = nullptr;
    ImmediateMorphCancelFn immediate_cancel_cb_  = nullptr;
    void*                  immediate_cancel_ctx_ = nullptr;
    InputLogFn             log_fn_               = nullptr;
    std::atomic<bool>      logged_first_hit_{false};
    std::atomic<bool>      logged_first_lt_{false};
    std::atomic<bool>      logged_phys_bind_{false};
    std::atomic<bool>      logged_first_aim_latch_{false};
};

} // namespace yokai
