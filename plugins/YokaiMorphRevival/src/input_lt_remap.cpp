#include "input_lt_remap.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace yokai {

namespace {

constexpr uint32_t kFaceCodes[4] = {
    kInputCodeX,
    kInputCodeY,
    kInputCodeB,
    kInputCodeA,
};

constexpr uint32_t kRtCodes[4] = {
    kInputCodeRTStyleShift,
    kInputCodeRTBurstBreak,
    kInputCodeRTHipFire,
    kInputCodeRTAimFire,
};

constexpr uint32_t kL3Codes[3] = {
    kInputCodeL3Sprint,
    kInputCodeL3Crouch,
    kInputCodeL3Alt,
};

// All combat / Martial Art / Stance / Sheathe / Ninjutsu / Guardian Spirit codes suppressed while holding
// Gamepad LT as the Yokai Ability modifier.
// CRITICAL v4.0 RULE: kInputCodeLB (0x0005, Guard) is NEVER in this list — holding LT NEVER blocks Guard!
constexpr uint32_t kLtModifierSkillSuppressedCodes[] = {
    kInputCodeX,
    kInputCodeY,
    kInputCodeB,
    kInputCodeA,
    kInputCodeRTHipFire,
    kInputCodeLT,
    kInputCodeRTAimFire,
    kInputCodeSheatheIai,
    0x0094u, 0x0095u, 0x0096u, 0x0097u, 0x0098u, 0x0099u, 0x009Au, 0x009Bu,
    kInputCodeHighStance,
    kInputCodeMidStance,
    kInputCodeLowStance,
    kInputCodeAimSwitchAmmo1,
    kInputCodeAimSwitchAmmo2,
    kInputCodeGS1,
    kInputCodeGS2,
    kInputCodeGS3,
    kInputCodeRTStyleShift,
    kInputCodeRTBurstBreak,
    0x00ABu, 0x00ACu, 0x00ADu, 0x00AEu,
    0x00B5u,
    0x00B8u, 0x00B9u, 0x00BAu, 0x00BBu, 0x00BCu, 0x00BDu, 0x00BEu, 0x00BFu,
    0x00C0u, 0x00C1u, 0x00C2u, 0x00C3u, 0x00C4u, 0x00C5u, 0x00C6u, 0x00C7u,
    0x00C8u, 0x00C9u, 0x00CAu, 0x00CBu, 0x00CCu, 0x00CDu, 0x00CEu, 0x00CFu,
    0x00D0u, 0x00D1u, 0x00D2u, 0x00D3u, 0x00D4u,
};

// Pure-C SEH wipe of Nioh3.exe PlayerInputController native 16-slot InputRingBuf (ic + 0x9B0, stride 0x60)
// so stale Martial Art / attack presses from T-1..T-12 NEVER replay via InputRingBuf_FindReplay (0x003CDAFC).
// v4.1 Bug 2C: Preserves logical UseItem bit 0x0018 whenever fsm+0x9B0 != 0 so vanilla 使役符 never drops!
void ClearRingBufSlotsNoSeh(uint8_t* ringbuf, bool preserve_use_item) noexcept {
    constexpr uint64_t kUseItemMask = (1ULL << kInputCodeUseItem);
    for (size_t slot = 0u; slot < 16u; ++slot) {
        uint8_t* entry = ringbuf + slot * 0x60u;
        uint64_t keep_held0 = 0ULL;
        uint64_t keep_pres0 = 0ULL;
        if (preserve_use_item) {
            keep_held0 = (*reinterpret_cast<const uint64_t*>(entry + 0x00u)) & kUseItemMask;
            keep_pres0 = (*reinterpret_cast<const uint64_t*>(entry + 0x20u)) & kUseItemMask;
        }
        std::memset(entry, 0, 0x40u);
        if (preserve_use_item) {
            *reinterpret_cast<uint64_t*>(entry + 0x00u) |= keep_held0;
            *reinterpret_cast<uint64_t*>(entry + 0x20u) |= keep_pres0;
        }
    }
}

void SafeClearInputRingBuf(void* ic_ptr, void* fsm_ptr, bool clear_hold_frames) noexcept {
    if (!ic_ptr) {
        return;
    }
    __try {
        bool preserve_use_item = false;
        if (fsm_ptr) {
            preserve_use_item = (*reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(fsm_ptr) + 0x9B0u) != 0u);
        }
        auto* ic = static_cast<uint8_t*>(ic_ptr);
        ClearRingBufSlotsNoSeh(ic + 0x9B0u, preserve_use_item);
        if (clear_hold_frames) {
            auto* hold_frames = reinterpret_cast<uint32_t*>(ic + 0x0A4u);
            hold_frames[kInputCodeX]  = 0u;
            hold_frames[kInputCodeY]  = 0u;
            hold_frames[kInputCodeB]  = 0u;
            hold_frames[kInputCodeA]  = 0u;
            hold_frames[kInputCodeLT] = 0u;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct ExtractedInputContext {
    void*     actor              = nullptr;
    void*     fsm                = nullptr;
    uint64_t* held               = nullptr;
    uint64_t* pressed            = nullptr;
    int16_t   lstick_cam_x       = 0;
    int16_t   lstick_cam_y       = 0;
    int16_t   lstick_raw_x       = 0;
    int16_t   lstick_raw_y       = 0;
    int32_t   lstick_tier        = 0;
    float     lstick_angle       = 6.2831853f;
    bool      valid_local_player = false;
};

// Pure-C SEH wrapper (zero C++ objects with destructors) to safely inspect PlayerInputController & stack.
bool SafeExtractInputContext(const SafetyHookContext& ctx, ExtractedInputContext* out) noexcept {
    __try {
        auto* ic = reinterpret_cast<uint8_t*>(ctx.rbx);
        if (!ic || ctx.rsp == 0u) {
            return false;
        }
        const int32_t pad_idx = *reinterpret_cast<const int32_t*>(ic + 0x998);
        if (pad_idx != 0) {
            return false;
        }
        auto* actor = *reinterpret_cast<uint8_t* const*>(ic + 0x10);
        if (!actor) {
            return false;
        }
        const int32_t player_idx = *reinterpret_cast<const int32_t*>(actor + 0xAB94);
        if (player_idx != 0) {
            return false;
        }

        auto* bundle = *reinterpret_cast<uint8_t* const*>(actor + 0x3B0);
        void* fsm = bundle ? *reinterpret_cast<void* const*>(bundle + 0x08) : nullptr;

        out->actor              = actor;
        out->fsm                = fsm;
        out->held               = reinterpret_cast<uint64_t*>(ctx.rsp + 0x60);
        out->pressed            = reinterpret_cast<uint64_t*>(ctx.rsp + 0x80);
        out->lstick_cam_x       = *reinterpret_cast<const int16_t*>(ic + 0x99C);
        out->lstick_cam_y       = *reinterpret_cast<const int16_t*>(ic + 0x99E);
        out->lstick_raw_x       = *reinterpret_cast<const int16_t*>(ic + 0x9A0);
        out->lstick_raw_y       = *reinterpret_cast<const int16_t*>(ic + 0x9A2);
        out->lstick_tier        = *reinterpret_cast<const int32_t*>(ic + 0x9A8);
        out->lstick_angle       = *reinterpret_cast<const float*>(ic + 0x018);
        out->valid_local_player = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeCallIsPlayerInRangedAim(IsPlayerInRangedAimFn fn) noexcept {
    if (!fn) {
        return false;
    }
    __try {
        return fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeReadCurrentActionCode(void* fsm, uint16_t* out_code) noexcept {
    if (!fsm || !out_code) {
        return false;
    }
    __try {
        auto* f = static_cast<uint8_t*>(fsm);
        auto* act_obj = *reinterpret_cast<uint8_t* const*>(f + 0xE8);
        if (!act_obj) {
            return false;
        }
        auto* sec1_rec = *reinterpret_cast<uint8_t* const*>(act_obj + 0x20);
        if (!sec1_rec) {
            return false;
        }
        *out_code = *reinterpret_cast<const uint16_t*>(sec1_rec + 0x0C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ClearAllRtBits(uint64_t held[4], uint64_t pressed[4], uint32_t extra_collision_mask = 0u) noexcept {
    for (const uint32_t c : kRtCodes) {
        ClearInputBit(held, c);
        ClearInputBit(pressed, c);
    }
    if (extra_collision_mask != 0u) {
        for (uint32_t c = 0u; c < 32u; ++c) {
            if ((extra_collision_mask & (1u << c)) != 0u) {
                ClearInputBit(held, c);
                ClearInputBit(pressed, c);
            }
        }
    }
}

void ClearAllL3Bits(uint64_t held[4], uint64_t pressed[4]) noexcept {
    for (const uint32_t c : kL3Codes) {
        ClearInputBit(held, c);
        ClearInputBit(pressed, c);
    }
}

void ApplyFaceSuppressMask(uint64_t held[4], uint64_t pressed[4], uint8_t mask) noexcept {
    for (int i = 0; i < 4; ++i) {
        if ((mask & (1u << i)) != 0u) {
            ClearInputBit(held, kFaceCodes[i]);
            ClearInputBit(pressed, kFaceCodes[i]);
        }
    }
}

// Verified archive_03[1245] TRUE hash rec_ids (*(uint32_t*)(row + 0x58), proven by 0x01BC30EC in Nioh3.exe v2.02.0)
constexpr uint32_t kRecIdAimFire      = 13u; // row=22, code 0x000F (ctx=3 Aim Only)
constexpr uint32_t kRecIdQuickAttack  = 91u; // row=0,  code 0x0000
constexpr uint32_t kRecIdStrongAttack = 15u; // row=1,  code 0x0001
constexpr uint32_t kRecIdDodgeSprint  = 59u; // row=3,  code 0x0002
constexpr uint32_t kRecIdStanceRB     = 74u; // row=5,  code 0x0003
constexpr uint32_t kRecIdGuardLB      = 78u; // row=4,  code 0x0005

// Non-throwing exact mirror of Nioh3.exe's MSVC std::unordered_map<int32_t, uint8_t> lookup
// (0x004324DC PS, 0x02974344 XInput, 0x004340BC KBM).
// Returns false safely on missing keys, empty maps, or uninitialized buckets.
bool LookupRawDevMapBool(const uint8_t* raw_dev, size_t map_off, int32_t key) {
    if (!raw_dev || key < 0 || *raw_dev == 0u) {
        return false;
    }
    const uint8_t* map_base = raw_dev + map_off;
    const auto* myhead    = *reinterpret_cast<const uint8_t* const*>(map_base + 0x08u);
    const auto* vec_first = *reinterpret_cast<const uint8_t* const* const*>(map_base + 0x18u);
    const auto* vec_last  = *reinterpret_cast<const uint8_t* const* const*>(map_base + 0x20u);
    const uint64_t mask   = *reinterpret_cast<const uint64_t*>(map_base + 0x30u);
    if (!myhead || !vec_first || vec_last <= vec_first) {
        return false;
    }

    // FNV-1a 64-bit over 4 little-endian bytes of int32_t key (matches Nioh3.exe 0x004339D3..0x004339FD)
    uint64_t h = 0xCBF29CE484222325ULL;
    const auto* kb = reinterpret_cast<const uint8_t*>(&key);
    for (int i = 0; i < 4; ++i) {
        h ^= static_cast<uint64_t>(kb[i]);
        h *= 0x100000001B3ULL;
    }

    const uint64_t bucket   = h & mask;
    const uint64_t pair_idx = bucket * 2ULL;
    const uint64_t vec_cnt  = static_cast<uint64_t>(vec_last - vec_first);
    if (pair_idx + 1ULL >= vec_cnt) {
        return false;
    }

    const uint8_t* first = vec_first[pair_idx];
    const uint8_t* cur   = vec_first[pair_idx + 1ULL];
    if (!cur || cur == myhead) {
        return false;
    }
    for (int step = 0; step < 64 && cur != nullptr && cur != myhead; ++step) {
        if (*reinterpret_cast<const int32_t*>(cur + 0x10u) == key) {
            return *reinterpret_cast<const uint8_t*>(cur + 0x14u) != 0u;
        }
        if (cur == first) {
            break;
        }
        cur = *reinterpret_cast<const uint8_t* const*>(cur + 0x08u);
    }
    return false;
}

void EvalKeyPairDirect(
    const uint8_t* raw_dev,
    size_t         held_map_off,
    size_t         press_map_off,
    int32_t        key_a,
    int32_t        key_b,
    bool*          io_held,
    bool*          io_pressed) {
    if (!raw_dev) {
        return;
    }
    if (key_a >= 0 && key_b < 0) {
        if (LookupRawDevMapBool(raw_dev, held_map_off, key_a)) {
            *io_held = true;
        }
        if (LookupRawDevMapBool(raw_dev, press_map_off, key_a)) {
            *io_pressed = true;
        }
    } else if (key_a < 0 && key_b >= 0) {
        if (LookupRawDevMapBool(raw_dev, held_map_off, key_b)) {
            *io_held = true;
        }
        if (LookupRawDevMapBool(raw_dev, press_map_off, key_b)) {
            *io_pressed = true;
        }
    } else if (key_a >= 0 && key_b >= 0) {
        const bool ha = LookupRawDevMapBool(raw_dev, held_map_off, key_a);
        const bool hb = LookupRawDevMapBool(raw_dev, held_map_off, key_b);
        if (ha && hb) {
            *io_held = true;
        }
        if ((ha && LookupRawDevMapBool(raw_dev, press_map_off, key_b)) ||
            (LookupRawDevMapBool(raw_dev, press_map_off, key_a) && hb)) {
            *io_pressed = true;
        }
    }
}

void EvalKeyPair(
    void*             raw_dev,
    RawPhysKeyQueryFn fn_held,
    RawPhysKeyQueryFn fn_pressed,
    int32_t           key_a,
    int32_t           key_b,
    bool*             io_held,
    bool*             io_pressed) {
    if (!raw_dev || !fn_held || !fn_pressed) {
        return;
    }
    if (key_a >= 0 && key_b < 0) {
        if (fn_held(raw_dev, key_a)) {
            *io_held = true;
        }
        if (fn_pressed(raw_dev, key_a)) {
            *io_pressed = true;
        }
    } else if (key_a < 0 && key_b >= 0) {
        if (fn_held(raw_dev, key_b)) {
            *io_held = true;
        }
        if (fn_pressed(raw_dev, key_b)) {
            *io_pressed = true;
        }
    } else if (key_a >= 0 && key_b >= 0) {
        const bool ha = fn_held(raw_dev, key_a);
        const bool hb = fn_held(raw_dev, key_b);
        if (ha && hb) {
            *io_held = true;
        }
        if ((ha && fn_pressed(raw_dev, key_b)) || (fn_pressed(raw_dev, key_a) && hb)) {
            *io_pressed = true;
        }
    }
}

bool SingleKeysOverlap(int32_t a1, int32_t a2, int32_t b1, int32_t b2) noexcept {
    const int32_t ka = (a1 >= 0 && a2 < 0) ? a1 : ((a1 < 0 && a2 >= 0) ? a2 : -1);
    const int32_t kb = (b1 >= 0 && b2 < 0) ? b1 : ((b1 < 0 && b2 >= 0) ? b2 : -1);
    return ka >= 0 && ka == kb;
}

bool QuerySinglePhysKey(
    const InputPhysicalApi* phys_api,
    void*                   raw_dev,
    int32_t                 device_kind,
    int32_t                 key_id,
    bool                    want_pressed) {
    if (!phys_api || !raw_dev || key_id < 0) {
        return false;
    }
    if (phys_api->use_direct_map_read) {
        const auto* raw_bytes = static_cast<const uint8_t*>(raw_dev);
        size_t off = 0u;
        if (device_kind == kRawDevicePS) {
            off = want_pressed ? kRawDevPsPressMapOff : kRawDevPsHeldMapOff;
        } else if (device_kind == kRawDeviceXbox) {
            off = want_pressed ? kRawDevXboxPressMapOff : kRawDevXboxHeldMapOff;
        } else {
            off = want_pressed ? kRawDevKbmPressMapOff : kRawDevKbmHeldMapOff;
        }
        return LookupRawDevMapBool(raw_bytes, off, key_id);
    }

    RawPhysKeyQueryFn fn = nullptr;
    if (device_kind == kRawDevicePS) {
        fn = want_pressed
                 ? (phys_api->fn_ps_is_key_pressed ? phys_api->fn_ps_is_key_pressed : phys_api->fn_gamepad_is_key_pressed)
                 : (phys_api->fn_ps_is_key_held ? phys_api->fn_ps_is_key_held : phys_api->fn_gamepad_is_key_held);
    } else if (device_kind == kRawDeviceXbox) {
        fn = want_pressed
                 ? (phys_api->fn_xinput_is_key_pressed ? phys_api->fn_xinput_is_key_pressed : phys_api->fn_gamepad_is_key_pressed)
                 : (phys_api->fn_xinput_is_key_held ? phys_api->fn_xinput_is_key_held : phys_api->fn_gamepad_is_key_held);
    } else {
        fn = want_pressed ? phys_api->fn_kbm_is_key_pressed : phys_api->fn_kbm_is_key_held;
    }
    return fn ? fn(raw_dev, key_id) : false;
}

// Pure-C SEH reader for physical PS (dev==1), Xbox XInput (dev==2), and KBM (dev==3) inputs.
// Intentionally NOT noexcept so __except catches both hardware faults and C++ exceptions cleanly.
void SehQueryPhysicalInputs(
    const InputPhysicalApi* phys_api,
    const PluginConfig*     cfg,
    PhysicalInputSnapshot*  out) {
    if (!phys_api || !phys_api->p_g_input_manager || !cfg || !out) {
        return;
    }
    __try {
        const auto* base = static_cast<const uint8_t*>(*phys_api->p_g_input_manager);
        if (!base) {
            return;
        }
        const auto* mgr = base + 0x4E0u;
        void* raw_dev = *reinterpret_cast<void* const*>(mgr + 0x00u);
        if (!raw_dev) {
            raw_dev = const_cast<uint8_t*>(base);
        }
        const auto* raw_bytes = static_cast<const uint8_t*>(raw_dev);

        // Verified V4_ENGINE_RE_SPEC.json: active_device lives at raw_dev + 0x438 (mirrored at g_InputMgr + 0x5C8)
        int32_t dev = *reinterpret_cast<const int32_t*>(raw_bytes + kRawDevActiveDeviceOff);
        if (dev < kRawDevicePS || dev > kRawDeviceKbm) {
            dev = *reinterpret_cast<const int32_t*>(mgr + 0xE8u);
        }
        out->active_device = dev;
        out->resolved      = true;

        auto poll_gamepad = [&](int32_t gp_dev) {
            const bool is_ps = (gp_dev == kRawDevicePS);
            const int32_t k_x  = is_ps ? phys_keys::kPsX  : phys_keys::kXboxX;
            const int32_t k_y  = is_ps ? phys_keys::kPsY  : phys_keys::kXboxY;
            const int32_t k_a  = is_ps ? phys_keys::kPsA  : phys_keys::kXboxA;
            const int32_t k_b  = is_ps ? phys_keys::kPsB  : phys_keys::kXboxB;
            const int32_t k_lt = is_ps ? phys_keys::kPsLT : phys_keys::kXboxLT;
            const int32_t k_rt = is_ps ? phys_keys::kPsRT : phys_keys::kXboxRT;
            const int32_t k_lb = is_ps ? phys_keys::kPsLB : phys_keys::kXboxLB;
            const int32_t k_rb = is_ps ? phys_keys::kPsRB : phys_keys::kXboxRB;
            const int32_t k_l3 = is_ps ? phys_keys::kPsL3 : phys_keys::kXboxL3;
            const int32_t k_r3 = is_ps ? phys_keys::kPsR3 : phys_keys::kXboxR3;

            out->gp_lt_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_lt, false);
            out->gp_lt_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_lt, true);
            out->gp_rt_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_rt, false);
            out->gp_rt_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_rt, true);
            out->gp_lb_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_lb, false);
            out->gp_lb_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_lb, true);
            out->gp_rb_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_rb, false);
            out->gp_rb_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_rb, true);
            out->gp_x_held     |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_x, false);
            out->gp_x_pressed  |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_x, true);
            out->gp_y_held     |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_y, false);
            out->gp_y_pressed  |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_y, true);
            out->gp_a_held     |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_a, false);
            out->gp_a_pressed  |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_a, true);
            out->gp_b_held     |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_b, false);
            out->gp_b_pressed  |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_b, true);
            out->gp_l3_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_l3, false);
            out->gp_l3_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_l3, true);
            out->gp_r3_held    |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_r3, false);
            out->gp_r3_pressed |= QuerySinglePhysKey(phys_api, raw_dev, gp_dev, k_r3, true);
        };

        if (dev == kRawDevicePS || dev == kRawDeviceXbox) {
            poll_gamepad(dev);
        } else if (phys_api->use_direct_map_read) {
            // Also probe direct Xbox/PS maps cheaply when active_device==KBM or 0 for instant hot-swap
            poll_gamepad(kRawDeviceXbox);
            poll_gamepad(kRawDevicePS);
        }

        out->gp_any_edge =
            out->gp_lt_pressed || out->gp_rt_pressed || out->gp_lb_pressed || out->gp_rb_pressed ||
            out->gp_x_pressed || out->gp_y_pressed || out->gp_a_pressed || out->gp_b_pressed ||
            out->gp_l3_pressed || out->gp_r3_pressed;

        // Always poll KBM (dev==3) when direct map read or KBM callbacks exist (safe & non-throwing)
        const bool can_poll_kbm =
            phys_api->use_direct_map_read ||
            (dev == kRawDeviceKbm && phys_api->fn_kbm_is_key_held && phys_api->fn_kbm_is_key_pressed);
        if (can_poll_kbm) {
            const int32_t k_mod   = static_cast<int32_t>(cfg->kbm_yokai_mod_key);
            const int32_t k_burst = static_cast<int32_t>(cfg->kbm_burst_key);
            const int32_t k_ult   = static_cast<int32_t>(cfg->kbm_ult_gs_key);

            out->kbm_mod_held       = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_mod, false);
            out->kbm_mod_pressed    = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_mod, true);
            out->kbm_burst_held     = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_burst, false);
            out->kbm_burst_pressed  = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_burst, true);
            out->kbm_ult_gs_held     = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_ult, false);
            out->kbm_ult_gs_pressed  = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, k_ult, true);
            out->kbm_kipulse_pressed = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmR, true);
            out->kbm_rmb_held        = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmRmb, false);
            for (int s = 0; s < 3; ++s) {
                const int32_t ks = static_cast<int32_t>(cfg->kbm_slot_keys[s]);
                out->kbm_slot_held[s]    = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, ks, false);
                out->kbm_slot_pressed[s] = QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, ks, true);
            }

            const bool kbm_mouse_or_move_edge =
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmLmb, true) ||
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmRmb, true) ||
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmW, true) ||
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmA, true) ||
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmS, true) ||
                QuerySinglePhysKey(phys_api, raw_dev, kRawDeviceKbm, phys_keys::kKbmD, true);
            out->kbm_any_edge =
                out->kbm_mod_pressed || out->kbm_burst_pressed || out->kbm_ult_gs_pressed ||
                out->kbm_slot_pressed[0] || out->kbm_slot_pressed[1] || out->kbm_slot_pressed[2] ||
                kbm_mouse_or_move_edge;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Pure-C SEH wrapper walking g_InputMgr+0x4E0+0x18 (corrected v4.0 3-device table: 1=PS, 2=Xbox, 3=KBM!).
void SehQueryPhysicalAimFire(const InputPhysicalApi* phys_api, PhysicalAimFireState* out) {
    if (!phys_api || !phys_api->p_g_input_manager || !out) {
        return;
    }
    __try {
        const auto* base = static_cast<const uint8_t*>(*phys_api->p_g_input_manager);
        if (!base) {
            return;
        }
        const auto* mgr = base + 0x4E0u;
        void* raw_dev = *reinterpret_cast<void* const*>(mgr + 0x00u);
        if (!raw_dev) {
            raw_dev = const_cast<uint8_t*>(base);
        }
        const auto* raw_dev_bytes = static_cast<const uint8_t*>(raw_dev);
        int32_t active_dev = *reinterpret_cast<const int32_t*>(raw_dev_bytes + kRawDevActiveDeviceOff);
        if (active_dev < kRawDevicePS || active_dev > kRawDeviceKbm) {
            active_dev = *reinterpret_cast<const int32_t*>(mgr + 0xE8u);
        }
        const auto* list_head = *reinterpret_cast<const uint8_t* const*>(mgr + 0x18u);
        if (!raw_dev || !list_head) {
            return;
        }
        out->active_device = active_dev;

        struct CombatBindSnapshot {
            uint32_t code   = 0xFFu;
            int32_t  ps1    = -1;
            int32_t  ps2    = -1;
            int32_t  xbox1  = -1;
            int32_t  xbox2  = -1;
            int32_t  kbm1a  = -1;
            int32_t  kbm1b  = -1;
            int32_t  kbm2a  = -1;
            int32_t  kbm2b  = -1;
        };
        CombatBindSnapshot combat_binds[5]{};
        int combat_count = 0;

        bool found_aim_fire = false;
        uint32_t visited = 0u;
        const auto* node = *reinterpret_cast<const uint8_t* const*>(list_head);
        for (int iter = 0; iter < 512 && node != nullptr && node != list_head; ++iter) {
            ++visited;
            const uint32_t rec_id = *reinterpret_cast<const uint32_t*>(node + 0x10u);
            if (rec_id == kRecIdAimFire) {
                // Verified V4_ENGINE_RE_SPEC.json Table 1.1:
                //   +0x18/+0x1C = PS (dev==1)
                //   +0x20/+0x24 = Xbox (dev==2)
                //   +0x28/+0x2C, +0x30/+0x34 = KBM (dev==3)
                out->ps_key1   = *reinterpret_cast<const int32_t*>(node + 0x18u);
                out->ps_key2   = *reinterpret_cast<const int32_t*>(node + 0x1Cu);
                out->xbox_key1 = *reinterpret_cast<const int32_t*>(node + 0x20u);
                out->xbox_key2 = *reinterpret_cast<const int32_t*>(node + 0x24u);
                out->kbm_key1a = *reinterpret_cast<const int32_t*>(node + 0x28u);
                out->kbm_key1b = *reinterpret_cast<const int32_t*>(node + 0x2Cu);
                out->kbm_key2a = *reinterpret_cast<const int32_t*>(node + 0x30u);
                out->kbm_key2b = *reinterpret_cast<const int32_t*>(node + 0x34u);
                found_aim_fire = true;
            } else if (combat_count < 5) {
                uint32_t c = 0xFFu;
                if (rec_id == kRecIdQuickAttack) {
                    c = kInputCodeX;
                } else if (rec_id == kRecIdStrongAttack) {
                    c = kInputCodeY;
                } else if (rec_id == kRecIdDodgeSprint) {
                    c = kInputCodeB;
                } else if (rec_id == kRecIdStanceRB) {
                    c = kInputCodeRB;
                } else if (rec_id == kRecIdGuardLB) {
                    c = kInputCodeLB;
                }
                if (c < 32u) {
                    auto& cb = combat_binds[combat_count++];
                    cb.code  = c;
                    cb.ps1   = *reinterpret_cast<const int32_t*>(node + 0x18u);
                    cb.ps2   = *reinterpret_cast<const int32_t*>(node + 0x1Cu);
                    cb.xbox1 = *reinterpret_cast<const int32_t*>(node + 0x20u);
                    cb.xbox2 = *reinterpret_cast<const int32_t*>(node + 0x24u);
                    cb.kbm1a = *reinterpret_cast<const int32_t*>(node + 0x28u);
                    cb.kbm1b = *reinterpret_cast<const int32_t*>(node + 0x2Cu);
                    cb.kbm2a = *reinterpret_cast<const int32_t*>(node + 0x30u);
                    cb.kbm2b = *reinterpret_cast<const int32_t*>(node + 0x34u);
                }
            }
            node = *reinterpret_cast<const uint8_t* const*>(node);
        }
        out->diag_nodes_visited = visited;

        if (!found_aim_fire) {
            return;
        }
        out->resolved = true;

        bool held = false;
        bool pressed = false;
        const bool direct = phys_api->use_direct_map_read;

        if (active_dev == kRawDevicePS) {
            if (direct) {
                EvalKeyPairDirect(
                    raw_dev_bytes, kRawDevPsHeldMapOff, kRawDevPsPressMapOff,
                    out->ps_key1, out->ps_key2, &held, &pressed);
            } else {
                auto fn_h = phys_api->fn_ps_is_key_held ? phys_api->fn_ps_is_key_held : phys_api->fn_gamepad_is_key_held;
                auto fn_p = phys_api->fn_ps_is_key_pressed ? phys_api->fn_ps_is_key_pressed : phys_api->fn_gamepad_is_key_pressed;
                EvalKeyPair(raw_dev, fn_h, fn_p, out->ps_key1, out->ps_key2, &held, &pressed);
            }
            for (int i = 0; i < combat_count; ++i) {
                if (SingleKeysOverlap(out->ps_key1, out->ps_key2, combat_binds[i].ps1, combat_binds[i].ps2)) {
                    out->colliding_code_mask |= (1u << combat_binds[i].code);
                }
            }
        } else if (active_dev == kRawDeviceXbox) {
            if (direct) {
                EvalKeyPairDirect(
                    raw_dev_bytes, kRawDevXboxHeldMapOff, kRawDevXboxPressMapOff,
                    out->xbox_key1, out->xbox_key2, &held, &pressed);
            } else {
                auto fn_h = phys_api->fn_xinput_is_key_held ? phys_api->fn_xinput_is_key_held : phys_api->fn_gamepad_is_key_held;
                auto fn_p = phys_api->fn_xinput_is_key_pressed ? phys_api->fn_xinput_is_key_pressed : phys_api->fn_gamepad_is_key_pressed;
                EvalKeyPair(raw_dev, fn_h, fn_p, out->xbox_key1, out->xbox_key2, &held, &pressed);
            }
            for (int i = 0; i < combat_count; ++i) {
                if (SingleKeysOverlap(out->xbox_key1, out->xbox_key2, combat_binds[i].xbox1, combat_binds[i].xbox2)) {
                    out->colliding_code_mask |= (1u << combat_binds[i].code);
                }
            }
        } else if (active_dev == kRawDeviceKbm) {
            if (direct) {
                EvalKeyPairDirect(
                    raw_dev_bytes, kRawDevKbmHeldMapOff, kRawDevKbmPressMapOff,
                    out->kbm_key1a, out->kbm_key1b, &held, &pressed);
                EvalKeyPairDirect(
                    raw_dev_bytes, kRawDevKbmHeldMapOff, kRawDevKbmPressMapOff,
                    out->kbm_key2a, out->kbm_key2b, &held, &pressed);
            } else {
                EvalKeyPair(
                    raw_dev, phys_api->fn_kbm_is_key_held, phys_api->fn_kbm_is_key_pressed,
                    out->kbm_key1a, out->kbm_key1b, &held, &pressed);
                EvalKeyPair(
                    raw_dev, phys_api->fn_kbm_is_key_held, phys_api->fn_kbm_is_key_pressed,
                    out->kbm_key2a, out->kbm_key2b, &held, &pressed);
            }
            for (int i = 0; i < combat_count; ++i) {
                const bool hit =
                    SingleKeysOverlap(out->kbm_key1a, out->kbm_key1b, combat_binds[i].kbm1a, combat_binds[i].kbm1b) ||
                    SingleKeysOverlap(out->kbm_key1a, out->kbm_key1b, combat_binds[i].kbm2a, combat_binds[i].kbm2b) ||
                    SingleKeysOverlap(out->kbm_key2a, out->kbm_key2b, combat_binds[i].kbm1a, combat_binds[i].kbm1b) ||
                    SingleKeysOverlap(out->kbm_key2a, out->kbm_key2b, combat_binds[i].kbm2a, combat_binds[i].kbm2b);
                if (hit) {
                    out->colliding_code_mask |= (1u << combat_binds[i].code);
                }
            }
        } else if (direct) {
            EvalKeyPairDirect(raw_dev_bytes, kRawDevPsHeldMapOff, kRawDevPsPressMapOff, out->ps_key1, out->ps_key2, &held, &pressed);
            EvalKeyPairDirect(raw_dev_bytes, kRawDevXboxHeldMapOff, kRawDevXboxPressMapOff, out->xbox_key1, out->xbox_key2, &held, &pressed);
            EvalKeyPairDirect(raw_dev_bytes, kRawDevKbmHeldMapOff, kRawDevKbmPressMapOff, out->kbm_key1a, out->kbm_key1b, &held, &pressed);
        }

        out->held    = held;
        out->pressed = pressed;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

} // namespace

void InputAimGateway::Reset() noexcept {
    last_actor_                        = nullptr;
    std::memset(prev_raw_held_, 0, sizeof(prev_raw_held_));
    aim_latch_                         = false;
    aim_grace_frames_                  = 0;
    prev_gp_lt_held_                   = false;
    lt_used_for_chord_                 = false;
    lt_last_tap_release_ms_            = 0u;
    lt_last_press_ms_                  = 0u;
    synth_clock_ms_                    = 0u;
    suppress_rt_until_release_         = false;
    suppress_rt_collision_mask_        = 0u;
    suppress_lt_until_release_         = false;
    suppress_lb_until_release_         = false;
    suppress_l3_until_release_         = false;
    suppress_face_mask_                = 0u;
    kbm_aim_latch_                     = false;
    kbm_aim_grace_frames_              = 0;
    prev_kbm_mod_held_                 = false;
    kbm_mod_used_for_chord_            = false;
    kbm_mod_last_tap_release_ms_       = 0u;
    kbm_mod_last_press_ms_             = 0u;
    kbm_suppress_chord_mask_           = 0u;
    prev_proxy_morph_active_           = false;
    morph_frame_counter_               = 0u;
    pending_cancel_replay_code_        = 0xFFFFFFFFu;
    pending_cancel_is_gs_              = false;
    pending_cancel_replay_frames_left_ = 0u;
    buf_dodge_frame_                   = 0u;
    buf_quick_frame_                   = 0u;
    buf_strong_frame_                  = 0u;
    buf_jump_frame_                    = 0u;
    buf_sheathe_frame_                 = 0u;
    delayed_followup_code_             = 0xFFFFFFFFu;
    delayed_followup_countdown_        = 0u;
    need_ringbuf_wipe_                 = false;
    raw_snapshot_                      = LiveRawInputSnapshot{};
    queued_yokai_slot_.store(-1, std::memory_order_relaxed);
    queued_burst_counter_.store(false, std::memory_order_relaxed);
    queued_classic_gs_.store(false, std::memory_order_relaxed);
    early_cancel_requested_.store(false, std::memory_order_relaxed);
    last_early_cancel_kind_.store(MorphCancelKind::None, std::memory_order_relaxed);
}

PhysicalInputSnapshot InputAimGateway::QueryPhysicalInputs(
    const InputPhysicalApi* phys_api,
    const PluginConfig&     cfg) noexcept {
    PhysicalInputSnapshot snap{};
    SehQueryPhysicalInputs(phys_api, &cfg, &snap);
    return snap;
}

PhysicalAimFireState InputAimGateway::QueryPhysicalAimFire(const InputPhysicalApi* phys_api) noexcept {
    PhysicalAimFireState st{};
    SehQueryPhysicalAimFire(phys_api, &st);
    return st;
}

void InputAimGateway::ClearInputRingBufSlots(uint8_t* ringbuf_16x60, bool preserve_use_item) noexcept {
    if (ringbuf_16x60 != nullptr) {
        ClearRingBufSlotsNoSeh(ringbuf_16x60, preserve_use_item);
    }
}

bool InputAimGateway::DetectInRangedAim(IsPlayerInRangedAimFn fn_is_in_aim, void* fsm) noexcept {
    if (SafeCallIsPlayerInRangedAim(fn_is_in_aim)) {
        return true;
    }
    uint16_t code = 0u;
    if (SafeReadCurrentActionCode(fsm, &code)) {
        return IsRangedAimActionCode(code);
    }
    return false;
}

void InputAimGateway::UpdateActiveDevice(InputDeviceKind dev) noexcept {
    active_device_.store(dev, std::memory_order_release);
    if (ui_bridge_) {
        ui_bridge_->NotifyActiveDevice(dev);
    }
}

void InputAimGateway::QueueYokaiSlot(uint8_t slot) noexcept {
    queued_yokai_slot_.store(static_cast<int32_t>(slot), std::memory_order_release);
}

std::optional<uint8_t> InputAimGateway::PeekQueuedYokaiSlot() const noexcept {
    const int32_t v = queued_yokai_slot_.load(std::memory_order_acquire);
    if (v < 0 || v > 3) {
        return std::nullopt;
    }
    return static_cast<uint8_t>(v);
}

std::optional<uint8_t> InputAimGateway::ConsumeQueuedYokaiSlot() noexcept {
    const int32_t v = queued_yokai_slot_.exchange(-1, std::memory_order_acq_rel);
    if (v < 0 || v > 3) {
        return std::nullopt;
    }
    return static_cast<uint8_t>(v);
}

void InputAimGateway::ClearQueuedYokaiSlot() noexcept {
    queued_yokai_slot_.store(-1, std::memory_order_release);
}

bool InputAimGateway::ConsumeQueuedBurstCounter() noexcept {
    return queued_burst_counter_.exchange(false, std::memory_order_acq_rel);
}

void InputAimGateway::ClearQueuedBurstCounter() noexcept {
    queued_burst_counter_.store(false, std::memory_order_release);
}

bool InputAimGateway::ConsumeQueuedClassicGs() noexcept {
    return queued_classic_gs_.exchange(false, std::memory_order_acq_rel);
}

void InputAimGateway::ClearQueuedClassicGs() noexcept {
    queued_classic_gs_.store(false, std::memory_order_release);
}

bool InputAimGateway::ConsumeEarlyCancelRequested() noexcept {
    return early_cancel_requested_.exchange(false, std::memory_order_acq_rel);
}

void InputAimGateway::ClearEarlyCancelRequested() noexcept {
    early_cancel_requested_.store(false, std::memory_order_release);
}

void InputAimGateway::ClearPendingCancelReplay() noexcept {
    pending_cancel_replay_code_        = 0xFFFFFFFFu;
    pending_cancel_is_gs_              = false;
    pending_cancel_replay_frames_left_ = 0u;
}

LiveRawInputSnapshot InputAimGateway::GetRawSnapshot() const noexcept {
    return raw_snapshot_;
}

void InputAimGateway::HandleMidHook(
    SafetyHookContext&      ctx,
    bool                    proxy_morph_active,
    const PluginConfig&     cfg,
    IsPlayerInRangedAimFn   fn_is_in_aim,
    const InputPhysicalApi* phys_api,
    GsTriggerMode           gs_trigger_mode) noexcept {
    ExtractedInputContext ex{};
    if (!SafeExtractInputContext(ctx, &ex) || !ex.valid_local_player) {
        return;
    }

    if (ex.actor != last_actor_) {
        Reset();
        last_actor_ = ex.actor;
    }

    if (log_fn_ && !logged_first_hit_.exchange(true, std::memory_order_acq_rel)) {
        char buf[160];
        std::snprintf(
            buf,
            sizeof(buf),
            "[LIVE] InputGateway v4.0 mid-hook active (actor=0x%llX fsm=0x%llX)",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ex.actor)),
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ex.fsm)));
        log_fn_(buf);
    }

    raw_snapshot_.lstick_cam_x = ex.lstick_cam_x;
    raw_snapshot_.lstick_cam_y = ex.lstick_cam_y;
    raw_snapshot_.lstick_raw_x = ex.lstick_raw_x;
    raw_snapshot_.lstick_raw_y = ex.lstick_raw_y;
    raw_snapshot_.lstick_tier  = ex.lstick_tier;
    raw_snapshot_.lstick_angle = ex.lstick_angle;

    const bool in_aim = DetectInRangedAim(fn_is_in_aim, ex.fsm);

    PhysicalInputSnapshot phys{};
    if (phys_api != nullptr) {
        phys = QueryPhysicalInputs(phys_api, cfg);
        if (phys.resolved && log_fn_ && !logged_phys_bind_.exchange(true, std::memory_order_acq_rel)) {
            const auto aim_diag = QueryPhysicalAimFire(phys_api);
            char buf[260];
            std::snprintf(
                buf,
                sizeof(buf),
                "[LIVE] InputGateway v4.0 physical maps active (%s): dev=%d PS=(%d,%d) Xbox=(%d,%d) KBM=(%d,%d) nodes=%u",
                phys_api->use_direct_map_read ? "direct" : "cb",
                phys.active_device,
                aim_diag.ps_key1, aim_diag.ps_key2,
                aim_diag.xbox_key1, aim_diag.xbox_key2,
                aim_diag.kbm_key1a, aim_diag.kbm_key1b,
                aim_diag.diag_nodes_visited);
            log_fn_(buf);
        }
    }

    const uint64_t now_ms = ::GetTickCount64();
    ProcessPlayerInputFrame(
        ex.held,
        ex.pressed,
        in_aim,
        proxy_morph_active,
        cfg,
        phys.resolved ? &phys : nullptr,
        gs_trigger_mode,
        now_ms);

    if (need_ringbuf_wipe_) {
        SafeClearInputRingBuf(reinterpret_cast<void*>(ctx.rbx), ex.fsm, /*clear_hold_frames=*/true);
        need_ringbuf_wipe_ = false;
    }
}

void InputAimGateway::ProcessPlayerInputFrame(
    uint64_t                     held[4],
    uint64_t                     pressed[4],
    bool                         in_aim,
    bool                         proxy_morph_active,
    const PluginConfig&          cfg,
    const PhysicalInputSnapshot* phys,
    GsTriggerMode                gs_trigger_mode,
    uint64_t                     now_ms) noexcept {
    uint64_t raw_held[4]{};
    uint64_t raw_pressed[4]{};
    std::memcpy(raw_held, held, sizeof(raw_held));
    std::memcpy(raw_pressed, pressed, sizeof(raw_pressed));

    for (int i = 0; i < 4; ++i) {
        raw_snapshot_.held[i]          = raw_held[i];
        raw_snapshot_.just_pressed[i]  = raw_pressed[i];
        raw_snapshot_.just_released[i] = prev_raw_held_[i] & ~raw_held[i];
        prev_raw_held_[i]              = raw_held[i];
    }

    // Resolve monotonic millisecond timestamp (unit tests pass explicit now_ms; live uses GetTickCount64)
    uint64_t cur_ms = now_ms;
    if (cur_ms == 0u) {
        synth_clock_ms_ += 16u;
        cur_ms = synth_clock_ms_;
    }

    // Dynamic Gamepad <-> KBM device detection & UI badge notification
    if (phys != nullptr && phys->resolved) {
        raw_snapshot_.raw_device_id = phys->active_device;
        if (phys->gp_any_edge || phys->gp_lt_held) {
            UpdateActiveDevice(InputDeviceKind::Gamepad);
        } else if (phys->kbm_any_edge || phys->kbm_mod_held) {
            UpdateActiveDevice(InputDeviceKind::Kbm);
        } else if (phys->active_device == kRawDeviceKbm) {
            UpdateActiveDevice(InputDeviceKind::Kbm);
        } else if (phys->active_device == kRawDevicePS || phys->active_device == kRawDeviceXbox) {
            UpdateActiveDevice(InputDeviceKind::Gamepad);
        }
    }
    const InputDeviceKind cur_dev = active_device_.load(std::memory_order_acquire);
    raw_snapshot_.active_device = cur_dev;

    // v2.0.0-beta1 Runtime Feature Gating:
    // If Yokai Morph, Burst Counter, and Guardian Spirit are ALL disabled (e.g., standalone Style Meter mode)
    // and no morph is active, leave all player inputs (LT, LAlt, face buttons, aim) 100% vanilla untouched!
    const bool any_combat_feature =
        cfg.enable_yokai_morph || cfg.enable_burst_counter || cfg.enable_classic_gs_revival;
    if (!any_combat_feature && !proxy_morph_active) {
        raw_snapshot_.modifier_held         = false;
        raw_snapshot_.burst_held_valid      = false;
        raw_snapshot_.burst_held            = false;
        raw_snapshot_.ki_pulse_just_pressed =
            HasInputBit(raw_pressed, kInputCodeKiPulse) ||
            HasInputBit(raw_pressed, kInputCodeRB) ||
            (phys != nullptr && phys->resolved && (phys->gp_rb_pressed || phys->kbm_kipulse_pressed));
        aim_latch_            = false;
        aim_grace_frames_     = 0;
        kbm_aim_latch_        = false;
        kbm_aim_grace_frames_ = 0;
        prev_gp_lt_held_      = false;
        prev_kbm_mod_held_    = false;
        return;
    }

    // Determine physical Gamepad vs KBM input signals (100% immune to A/B Dodge/Jump swaps!)
    const bool use_phys_gp = (phys != nullptr && phys->resolved &&
                              (phys->active_device == kRawDevicePS ||
                               phys->active_device == kRawDeviceXbox ||
                               phys->gp_lt_held ||
                               phys->gp_any_edge));
    const bool is_kbm_primary = (phys != nullptr && phys->resolved &&
                                 phys->active_device == kRawDeviceKbm &&
                                 !phys->gp_lt_held &&
                                 !phys->gp_any_edge);

    const bool gp_lt_held = is_kbm_primary
                                ? false
                                : (use_phys_gp ? phys->gp_lt_held : HasInputBit(raw_held, kInputCodeLT));
    const bool gp_lt_pressed = is_kbm_primary
                                   ? false
                                   : (use_phys_gp ? phys->gp_lt_pressed : HasInputBit(raw_pressed, kInputCodeLT));
    const bool raw_rt_held =
        HasInputBit(raw_held, kInputCodeRTStyleShift) ||
        HasInputBit(raw_held, kInputCodeRTBurstBreak) ||
        HasInputBit(raw_held, kInputCodeRTHipFire) ||
        HasInputBit(raw_held, kInputCodeRTAimFire);
    const bool raw_rt_pressed =
        HasInputBit(raw_pressed, kInputCodeRTStyleShift) ||
        HasInputBit(raw_pressed, kInputCodeRTBurstBreak) ||
        HasInputBit(raw_pressed, kInputCodeRTHipFire) ||
        HasInputBit(raw_pressed, kInputCodeRTAimFire);
    const bool gp_rt_held = is_kbm_primary
                                ? false
                                : (use_phys_gp ? phys->gp_rt_held : raw_rt_held);
    const bool gp_rt_pressed = is_kbm_primary
                                   ? false
                                   : (use_phys_gp ? phys->gp_rt_pressed : raw_rt_pressed);
    // Wave 2 LT+RT reliability: accept physical RT OR canonical RT press when LT is held.
    const bool gp_rt_trigger = is_kbm_primary ? false : (gp_rt_pressed || raw_rt_pressed);
    auto log_gs_queued = [&](const char* via, bool in_morph) noexcept {
        if (log_fn_) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "[GS QUEUED] via=%s morph=%u dev=%s",
                          via ? via : "unknown", in_morph ? 1u : 0u, InputDeviceKindToString(cur_dev));
            log_fn_(buf);
        }
    };
    const bool gp_x_held     = use_phys_gp ? phys->gp_x_held     : HasInputBit(raw_held, kInputCodeX);
    const bool gp_x_pressed  = use_phys_gp ? phys->gp_x_pressed  : HasInputBit(raw_pressed, kInputCodeX);
    const bool gp_y_held     = use_phys_gp ? phys->gp_y_held     : HasInputBit(raw_held, kInputCodeY);
    const bool gp_y_pressed  = use_phys_gp ? phys->gp_y_pressed  : HasInputBit(raw_pressed, kInputCodeY);
    const bool gp_a_held     = use_phys_gp ? phys->gp_a_held     : HasInputBit(raw_held, kInputCodeA);
    const bool gp_a_pressed  = use_phys_gp ? phys->gp_a_pressed  : HasInputBit(raw_pressed, kInputCodeA);
    const bool gp_b_held     = use_phys_gp ? phys->gp_b_held     : HasInputBit(raw_held, kInputCodeB);
    const bool gp_b_pressed  = use_phys_gp ? phys->gp_b_pressed  : HasInputBit(raw_pressed, kInputCodeB);
    const bool gp_lb_held    = use_phys_gp ? phys->gp_lb_held    : HasInputBit(raw_held, kInputCodeLB);
    const bool gp_l3_held    = is_kbm_primary
                                   ? false
                                   : (use_phys_gp ? phys->gp_l3_held
                                                  : (HasInputBit(raw_held, kInputCodeL3Sprint) ||
                                                     HasInputBit(raw_held, kInputCodeL3Crouch) ||
                                                     HasInputBit(raw_held, kInputCodeL3Alt)));
    const bool gp_l3_pressed = is_kbm_primary
                                   ? false
                                   : (use_phys_gp ? phys->gp_l3_pressed
                                                  : (HasInputBit(raw_pressed, kInputCodeL3Sprint) ||
                                                     HasInputBit(raw_pressed, kInputCodeL3Crouch) ||
                                                     HasInputBit(raw_pressed, kInputCodeL3Alt)));

    const bool kbm_phys_valid     = (phys != nullptr && phys->resolved);
    const bool kbm_remap_active   = kbm_phys_valid && cfg.enable_kbm_lalt_remap;
    const bool kbm_mod_held       = kbm_remap_active && (phys->kbm_mod_held || phys->kbm_mod_pressed);
    const bool kbm_rmb_held       = kbm_phys_valid && phys->kbm_rmb_held;
    const bool kbm_burst_pressed  = kbm_remap_active && kbm_mod_held && phys->kbm_burst_pressed;
    const bool kbm_ult_gs_pressed = kbm_remap_active && kbm_mod_held && phys->kbm_ult_gs_pressed;

    const bool any_mod_held = gp_lt_held || kbm_mod_held;
    raw_snapshot_.burst_held_valid = phys && phys->resolved &&
        (cur_dev == InputDeviceKind::Kbm || (cur_dev == InputDeviceKind::Gamepad && use_phys_gp) ||
         phys->gp_b_held || phys->kbm_burst_held);
    // Wave 5: Accept physical burst key held on either active device so releasing LT or a
    // stray mouse jiggle while holding Gamepad B never drops Phantom Hold-Guard!
    raw_snapshot_.burst_held = raw_snapshot_.burst_held_valid &&
        (phys->kbm_burst_held || phys->gp_b_held);
    raw_snapshot_.modifier_held = any_mod_held;
    raw_snapshot_.ki_pulse_just_pressed =
        HasInputBit(raw_pressed, kInputCodeKiPulse) ||
        HasInputBit(raw_pressed, kInputCodeRB) ||
        (phys != nullptr && phys->resolved && (phys->gp_rb_pressed || phys->kbm_kipulse_pressed));

    if (gp_lt_held && log_fn_ && !logged_first_lt_.exchange(true, std::memory_order_acq_rel)) {
        log_fn_("[LIVE] First Gamepad LT Yokai modifier observed by InputGateway v4.0.");
    }

    // Release latched suppressions once their physical + canonical buttons are released
    if (suppress_rt_until_release_ && !gp_rt_held && !raw_rt_held) {
        suppress_rt_until_release_  = false;
        suppress_rt_collision_mask_ = 0u;
    }
    if (suppress_lt_until_release_ && !gp_lt_held) {
        suppress_lt_until_release_ = false;
    }
    if (suppress_lb_until_release_ && !gp_lb_held && !HasInputBit(raw_held, kInputCodeLB)) {
        suppress_lb_until_release_ = false;
    }
    if (suppress_l3_until_release_ && !gp_l3_held &&
        !HasInputBit(raw_held, kInputCodeL3Sprint) &&
        !HasInputBit(raw_held, kInputCodeL3Crouch) &&
        !HasInputBit(raw_held, kInputCodeL3Alt)) {
        suppress_l3_until_release_ = false;
    }
    {
        const bool face_still_held[4] = {
            gp_x_held || HasInputBit(raw_held, kInputCodeX),
            gp_y_held || HasInputBit(raw_held, kInputCodeY),
            gp_b_held || HasInputBit(raw_held, kInputCodeB),
            gp_a_held || HasInputBit(raw_held, kInputCodeA),
        };
        for (int i = 0; i < 4; ++i) {
            if ((suppress_face_mask_ & (1u << i)) != 0u && !face_still_held[i]) {
                suppress_face_mask_ &= static_cast<uint8_t>(~(1u << i));
            }
        }
    }
    if (!kbm_phys_valid) {
        kbm_suppress_chord_mask_ = 0u;
    } else {
        for (uint8_t s = 0u; s < 3u; ++s) {
            if ((kbm_suppress_chord_mask_ & (1u << s)) != 0u &&
                !phys->kbm_slot_held[s] && !phys->kbm_slot_pressed[s]) {
                kbm_suppress_chord_mask_ &= static_cast<uint8_t>(~(1u << s));
            }
        }
        if ((kbm_suppress_chord_mask_ & (1u << 3u)) != 0u &&
            !phys->kbm_burst_held && !phys->kbm_burst_pressed) {
            kbm_suppress_chord_mask_ &= static_cast<uint8_t>(~(1u << 3u));
        }
        if ((kbm_suppress_chord_mask_ & (1u << 4u)) != 0u &&
            !phys->kbm_ult_gs_held && !phys->kbm_ult_gs_pressed) {
            kbm_suppress_chord_mask_ &= static_cast<uint8_t>(~(1u << 4u));
        }
    }

    // -----------------------------------------------------------------------
    // Mode 1: Active Proxy-Morph (PendingSpawn or ActiveMorph)
    // - 0-Frame Latency Style Shift (0x00A8/0x00AA) & GS Skill (0x00A4..0x00A6) Cancel Bridge!
    // - Burst Counter (LT+B / Mod+F) & Ultimate GS (LT+RT / Mod+M5 / LB+Y) cancel morph immediately!
    // - Live Stance Switching (0x009C/0x009D/0x009E) passes through cleanly mid-morph.
    // - Post-morph 20-frame Pre-Input Buffer (冲A, Dodge, Attack, Sheathe/Iai) preserved!
    // -----------------------------------------------------------------------
    if (proxy_morph_active) {
        if (!prev_proxy_morph_active_) {
            morph_frame_counter_               = 0u;
            pending_cancel_replay_code_        = 0xFFFFFFFFu;
            pending_cancel_is_gs_              = false;
            pending_cancel_replay_frames_left_ = 0u;
            buf_dodge_frame_                   = 0u;
            buf_quick_frame_                   = 0u;
            buf_strong_frame_                  = 0u;
            buf_jump_frame_                    = 0u;
            buf_sheathe_frame_                 = 0u;
            delayed_followup_code_             = 0xFFFFFFFFu;
            delayed_followup_countdown_        = 0u;
            prev_proxy_morph_active_           = true;
        }
        ++morph_frame_counter_;
        need_ringbuf_wipe_ = true;

        aim_latch_                   = false;
        aim_grace_frames_            = 0;
        prev_gp_lt_held_             = gp_lt_held;
        lt_last_tap_release_ms_      = 0u;
        kbm_aim_latch_               = false;
        kbm_aim_grace_frames_        = 0;
        prev_kbm_mod_held_           = kbm_mod_held;
        kbm_mod_last_tap_release_ms_ = 0u;

        // Priority 1: Burst Counter (Gamepad LT+B or KBM Mod+F) cancels Yokai Morph
        if (cfg.enable_burst_counter &&
            ((!cfg.use_legacy_v2_keybinds && gp_lt_held && gp_b_pressed) || kbm_burst_pressed)) {
            queued_burst_counter_.store(true, std::memory_order_release);
            if (gp_lt_held) {
                suppress_face_mask_ |= (1u << 2u) | (1u << 3u); // Suppress BOTH 0x0002 & 0x003E!
                lt_used_for_chord_ = true;
            }
            if (kbm_burst_pressed) {
                kbm_suppress_chord_mask_ |= (1u << 3u);
                kbm_mod_used_for_chord_   = true;
            }
            last_early_cancel_kind_.store(MorphCancelKind::Burst, std::memory_order_release);
            early_cancel_requested_.store(true, std::memory_order_release);
            pending_cancel_replay_code_ = 0xFFFFFFFFu;
            pending_cancel_is_gs_       = false;
        }
        // Priority 2: Ultimate / Classic GS (LT+RT in DedicatedLtRt, KBM Mod+M5, or ReplaceNativeGs LB+Y)
        // CRITICAL v4.0 RULE: LB Guard (0x0005) is NEVER hijacked by LT+LB!
        else if (cfg.enable_classic_gs_revival &&
                 ((gs_trigger_mode == GsTriggerMode::DedicatedLtRt &&
                   cfg.aim_mode == AimMode::DoubleTapLT_Or_LTL3 &&
                   gp_lt_held && gp_rt_trigger && !suppress_rt_until_release_) ||
                  kbm_ult_gs_pressed ||
                  (gs_trigger_mode == GsTriggerMode::ReplaceNativeGs && HasInputBit(raw_pressed, kInputCodeGS1)))) {
            queued_classic_gs_.store(true, std::memory_order_release);
            const char* gs_via = kbm_ult_gs_pressed
                                     ? "kbm_ult_gs"
                                     : (gs_trigger_mode == GsTriggerMode::ReplaceNativeGs
                                            ? "replace_native_gs"
                                            : (gp_rt_pressed ? "gp_phys_lt_rt" : "gp_canon_lt_rt"));
            log_gs_queued(gs_via, /*in_morph=*/true);
            if (gs_trigger_mode == GsTriggerMode::DedicatedLtRt && gp_lt_held) {
                suppress_rt_until_release_ = true;
                lt_used_for_chord_         = true;
            } else if (gs_trigger_mode == GsTriggerMode::ReplaceNativeGs) {
                suppress_lb_until_release_ = true;
                suppress_face_mask_ |= (1u << 1u);
            }
            if (kbm_ult_gs_pressed) {
                kbm_suppress_chord_mask_ |= (1u << 4u);
                kbm_mod_used_for_chord_   = true;
            }
            last_early_cancel_kind_.store(MorphCancelKind::UltGs, std::memory_order_release);
            early_cancel_requested_.store(true, std::memory_order_release);
            pending_cancel_replay_code_ = 0xFFFFFFFFu;
            pending_cancel_is_gs_       = false;
        }
        // Priority 3: 0-Frame Latency Native Style Shift (0x00A8/0x00AA when !gp_lt_held) & GS Skill (0x00A4..0x00A6)
        else {
            if (kbm_phys_valid && kbm_mod_held) {
                for (uint8_t s = 0u; s < 3u; ++s) {
                    if (phys->kbm_slot_pressed[s]) {
                        kbm_suppress_chord_mask_ |= static_cast<uint8_t>(1u << s);
                        kbm_mod_used_for_chord_   = true;
                    }
                }
            }
            uint32_t cancel_code = 0xFFFFFFFFu;
            bool cancel_is_gs = false;
            if (!gp_lt_held && HasInputBit(raw_pressed, kInputCodeRTStyleShift)) {
                cancel_code = kInputCodeRTStyleShift;
            } else if (!gp_lt_held && HasInputBit(raw_pressed, kInputCodeRTBurstBreak)) {
                cancel_code = kInputCodeRTBurstBreak;
            } else if (HasInputBit(raw_pressed, kInputCodeGS1)) {
                cancel_code = kInputCodeGS1;
                cancel_is_gs = true;
            } else if (HasInputBit(raw_pressed, kInputCodeGS2)) {
                cancel_code = kInputCodeGS2;
                cancel_is_gs = true;
            } else if (HasInputBit(raw_pressed, kInputCodeGS3)) {
                cancel_code = kInputCodeGS3;
                cancel_is_gs = true;
            }

            if (cancel_code < 256u) {
                const MorphCancelKind kind = cancel_is_gs ? MorphCancelKind::GsSkill : MorphCancelKind::StyleShift;
                last_early_cancel_kind_.store(kind, std::memory_order_release);

                // Synchronous 0-frame-latency exit bridge!
                if (immediate_cancel_cb_ != nullptr &&
                    immediate_cancel_cb_(kind, cancel_code, immediate_cancel_ctx_)) {
                    prev_proxy_morph_active_           = false;
                    need_ringbuf_wipe_                 = false;
                    pending_cancel_replay_code_        = 0xFFFFFFFFu;
                    pending_cancel_is_gs_              = false;
                    pending_cancel_replay_frames_left_ = 0u;

                    const bool keep_lock_h = HasInputBit(held, kInputCodeLockOn);
                    const bool keep_lock_p = HasInputBit(pressed, kInputCodeLockOn);
                    std::memset(held, 0, sizeof(uint64_t) * 4u);
                    std::memset(pressed, 0, sizeof(uint64_t) * 4u);
                    if (keep_lock_h) SetInputBit(held, kInputCodeLockOn);
                    if (keep_lock_p) SetInputBit(pressed, kInputCodeLockOn);
                    // Pass ONLY the Style Shift / GS Skill cancel bit straight through on Frame 0
                    // (LB 0x0005 & face attacks stay 0 -> zero Guard leak, 0-frame latency!).
                    SetInputBit(held, cancel_code);
                    SetInputBit(pressed, cancel_code);
                    return;
                }

                // Fallback deferred 2-frame replay if no immediate callback is wired
                early_cancel_requested_.store(true, std::memory_order_release);
                pending_cancel_replay_code_ = cancel_code;
                pending_cancel_is_gs_       = cancel_is_gs;
            } else if (!any_mod_held && pending_cancel_replay_code_ == 0xFFFFFFFFu) {
                if (HasInputBit(raw_pressed, kInputCodeSheatheIai)) {
                    buf_sheathe_frame_ = morph_frame_counter_;
                }
                const bool stance_chord_active =
                    HasInputBit(raw_held, kInputCodeRB) ||
                    HasInputBit(raw_pressed, kInputCodeHighStance) ||
                    HasInputBit(raw_pressed, kInputCodeMidStance) ||
                    HasInputBit(raw_pressed, kInputCodeLowStance);
                if (!stance_chord_active) {
                    if (HasInputBit(raw_pressed, kInputCodeB)) {
                        buf_dodge_frame_ = morph_frame_counter_;
                    }
                    if (HasInputBit(raw_pressed, kInputCodeX)) {
                        buf_quick_frame_ = morph_frame_counter_;
                    }
                    if (HasInputBit(raw_pressed, kInputCodeY)) {
                        buf_strong_frame_ = morph_frame_counter_;
                    }
                    if (HasInputBit(raw_pressed, kInputCodeA)) {
                        buf_jump_frame_ = morph_frame_counter_;
                    }
                }
            }
        }

        // Preserve ONLY Lock-On (0x0007), Aim Zoom (0x0027), and (when !any_mod_held) Live Stance Switch
        const bool keep_lock_h = HasInputBit(held, kInputCodeLockOn);
        const bool keep_lock_p = HasInputBit(pressed, kInputCodeLockOn);
        const bool keep_zoom_h = HasInputBit(held, kInputCodeAimZoom);
        const bool keep_zoom_p = HasInputBit(pressed, kInputCodeAimZoom);
        const bool keep_hi_h   = !any_mod_held && HasInputBit(held, kInputCodeHighStance);
        const bool keep_hi_p   = !any_mod_held && HasInputBit(pressed, kInputCodeHighStance);
        const bool keep_mid_h  = !any_mod_held && HasInputBit(held, kInputCodeMidStance);
        const bool keep_mid_p  = !any_mod_held && HasInputBit(pressed, kInputCodeMidStance);
        const bool keep_lo_h   = !any_mod_held && HasInputBit(held, kInputCodeLowStance);
        const bool keep_lo_p   = !any_mod_held && HasInputBit(pressed, kInputCodeLowStance);

        std::memset(held, 0, sizeof(uint64_t) * 4u);
        std::memset(pressed, 0, sizeof(uint64_t) * 4u);
        if (keep_lock_h) SetInputBit(held, kInputCodeLockOn);
        if (keep_lock_p) SetInputBit(pressed, kInputCodeLockOn);
        if (keep_zoom_h) SetInputBit(held, kInputCodeAimZoom);
        if (keep_zoom_p) SetInputBit(pressed, kInputCodeAimZoom);
        if (keep_hi_h)   SetInputBit(held, kInputCodeHighStance);
        if (keep_hi_p)   SetInputBit(pressed, kInputCodeHighStance);
        if (keep_mid_h)  SetInputBit(held, kInputCodeMidStance);
        if (keep_mid_p)  SetInputBit(pressed, kInputCodeMidStance);
        if (keep_lo_h)   SetInputBit(held, kInputCodeLowStance);
        if (keep_lo_p)   SetInputBit(pressed, kInputCodeLowStance);
        return;
    }

    // -----------------------------------------------------------------------
    // Post-Morph Frame-0..1 Replay: fallback Cancel OR buffered Pre-Input (冲A, Dodge, Attack, Sheathe/Iai)
    // -----------------------------------------------------------------------
    bool replayed_unmorph_action = false;
    const bool just_exited_morph = prev_proxy_morph_active_;
    if (prev_proxy_morph_active_) {
        prev_proxy_morph_active_ = false;
        need_ringbuf_wipe_       = false;

        if (pending_cancel_replay_code_ < 256u) {
            pending_cancel_replay_frames_left_ = 2u;
        } else if (!any_mod_held && !in_aim) {
            auto is_fresh = [&](uint32_t f) noexcept -> bool {
                return f != 0u && morph_frame_counter_ >= f &&
                       (morph_frame_counter_ - f) <= kPreInputWindowFrames;
            };
            const bool fresh_dodge   = is_fresh(buf_dodge_frame_);
            const bool fresh_quick   = is_fresh(buf_quick_frame_);
            const bool fresh_strong  = is_fresh(buf_strong_frame_);
            const bool fresh_jump    = is_fresh(buf_jump_frame_);
            const bool fresh_sheathe = is_fresh(buf_sheathe_frame_);

            const bool sheathe_currently_held = HasInputBit(raw_held, kInputCodeSheatheIai);
            const bool dodge_currently_held   = HasInputBit(raw_held, kInputCodeB) && !HasInputBit(raw_held, kInputCodeRB);
            const bool want_dash_attack =
                (fresh_dodge && fresh_quick && buf_dodge_frame_ <= buf_quick_frame_ + 2u) ||
                (dodge_currently_held && fresh_quick);

            auto inject_sheathe_iai = [&]() noexcept {
                ClearInputBit(held, kInputCodeB);    ClearInputBit(pressed, kInputCodeB);
                ClearInputBit(held, kInputCodeX);    ClearInputBit(pressed, kInputCodeX);
                ClearInputBit(held, kInputCodeY);    ClearInputBit(pressed, kInputCodeY);
                ClearInputBit(held, kInputCodeA);    ClearInputBit(pressed, kInputCodeA);
                ClearInputBit(pressed, kInputCodeHighStance);
                ClearInputBit(pressed, kInputCodeMidStance);
                ClearInputBit(pressed, kInputCodeLowStance);
                SetInputBit(held, kInputCodeSheatheIai);
                SetInputBit(pressed, kInputCodeSheatheIai);
                replayed_unmorph_action = true;
            };

            if (sheathe_currently_held) {
                inject_sheathe_iai();
            } else if (want_dash_attack) {
                SetInputBit(held, kInputCodeB);
                SetInputBit(pressed, kInputCodeB);
                delayed_followup_code_      = kInputCodeX;
                delayed_followup_countdown_ = 2u;
                replayed_unmorph_action     = true;
            } else if (fresh_sheathe) {
                inject_sheathe_iai();
            } else if (fresh_dodge) {
                SetInputBit(held, kInputCodeB);
                SetInputBit(pressed, kInputCodeB);
                replayed_unmorph_action = true;
            } else if (fresh_quick || fresh_strong || fresh_jump) {
                uint32_t best_code  = 0xFFFFFFFFu;
                uint32_t best_frame = 0u;
                if (fresh_quick && buf_quick_frame_ >= best_frame) {
                    best_frame = buf_quick_frame_;
                    best_code  = kInputCodeX;
                }
                if (fresh_strong && buf_strong_frame_ >= best_frame) {
                    best_frame = buf_strong_frame_;
                    best_code  = kInputCodeY;
                }
                if (fresh_jump && buf_jump_frame_ >= best_frame) {
                    best_frame = buf_jump_frame_;
                    best_code  = kInputCodeA;
                }
                if (best_code < 256u) {
                    SetInputBit(held, best_code);
                    SetInputBit(pressed, best_code);
                    replayed_unmorph_action = true;
                }
            }
        }

        buf_dodge_frame_   = 0u;
        buf_quick_frame_   = 0u;
        buf_strong_frame_  = 0u;
        buf_jump_frame_    = 0u;
        buf_sheathe_frame_ = 0u;
    }

    if (pending_cancel_replay_frames_left_ > 0u && pending_cancel_replay_code_ < 256u) {
        --pending_cancel_replay_frames_left_;
        ClearInputBit(held, kInputCodeLB);
        ClearInputBit(pressed, kInputCodeLB);
        if (pending_cancel_is_gs_) {
            ClearInputBit(held, kInputCodeX); ClearInputBit(pressed, kInputCodeX);
            ClearInputBit(held, kInputCodeY); ClearInputBit(pressed, kInputCodeY);
            ClearInputBit(held, kInputCodeB); ClearInputBit(pressed, kInputCodeB);
            ClearInputBit(held, kInputCodeA); ClearInputBit(pressed, kInputCodeA);
        }
        SetInputBit(held, pending_cancel_replay_code_);
        SetInputBit(pressed, pending_cancel_replay_code_);
        replayed_unmorph_action = true;
        if (pending_cancel_replay_frames_left_ == 0u) {
            pending_cancel_replay_code_ = 0xFFFFFFFFu;
            pending_cancel_is_gs_       = false;
        }
    } else if (!just_exited_morph && delayed_followup_countdown_ > 0u) {
        --delayed_followup_countdown_;
        if (delayed_followup_countdown_ == 0u) {
            if (delayed_followup_code_ < 256u && !any_mod_held && !in_aim) {
                SetInputBit(held, delayed_followup_code_);
                SetInputBit(pressed, delayed_followup_code_);
            }
            delayed_followup_code_ = 0xFFFFFFFFu;
        }
    }

    if (replayed_unmorph_action) {
        prev_gp_lt_held_   = gp_lt_held;
        prev_kbm_mod_held_ = kbm_mod_held;
        return;
    }

    // -----------------------------------------------------------------------
    // Mode 2: Unified KBM DoubleTapMod State Machine (LAlt + Q / E / M4 / F / M5)
    // - Single tap / hold LAlt = Yokai Modifier ONLY (suppresses bow aim 0x000B etc. unless RMB held)
    // - Double-tap & hold LAlt (within AimDoubleTapWindowMs) = latches native Ranged Aim until release
    // - Native RMB Aim / LMB Shoot when LAlt is not held remains 100% untouched!
    // - Chord sub-key suppression (Q/E/M4/F/M5) stays latched until physical key release.
    // -----------------------------------------------------------------------
    auto clear_kbm_aim_bits = [&]() noexcept {
        ClearInputBit(held, kInputCodeAim);            ClearInputBit(pressed, kInputCodeAim);
        ClearInputBit(held, kInputCodeRTAimFire);      ClearInputBit(pressed, kInputCodeRTAimFire);
        ClearInputBit(held, kInputCodeRTHipFire);      ClearInputBit(pressed, kInputCodeRTHipFire);
        ClearInputBit(held, kInputCodeAimSwitchAmmo1); ClearInputBit(pressed, kInputCodeAimSwitchAmmo1);
        ClearInputBit(held, kInputCodeAimSwitchAmmo2); ClearInputBit(pressed, kInputCodeAimSwitchAmmo2);
    };
    auto apply_kbm_chord_suppressions = [&]() noexcept {
        for (const uint32_t c : kLtModifierSkillSuppressedCodes) {
            if (c == kInputCodeLT || c == kInputCodeRTAimFire || c == kInputCodeRTHipFire ||
                c == kInputCodeAimSwitchAmmo1 || c == kInputCodeAimSwitchAmmo2) {
                continue;
            }
            ClearInputBit(held, c);
            ClearInputBit(pressed, c);
        }
        ClearInputBit(held, kInputCodeRB);     ClearInputBit(pressed, kInputCodeRB);
        ClearInputBit(held, kInputCodeLockOn); ClearInputBit(pressed, kInputCodeLockOn);
    };

    if (kbm_remap_active && !gp_lt_held) {
        const uint32_t tap_window_ms = cfg.aim_double_tap_window_ms;
        const bool kbm_rising  = kbm_mod_held && !prev_kbm_mod_held_;
        const bool kbm_falling = !kbm_mod_held && prev_kbm_mod_held_;
        const bool any_kbm_chord_pressed =
            (cfg.enable_yokai_morph && (phys->kbm_slot_pressed[0] || phys->kbm_slot_pressed[1] || phys->kbm_slot_pressed[2])) ||
            (cfg.enable_burst_counter && phys->kbm_burst_pressed) ||
            (cfg.enable_classic_gs_revival && phys->kbm_ult_gs_pressed);

        if (kbm_rising) {
            if (!in_aim && !kbm_rmb_held && !any_kbm_chord_pressed &&
                kbm_mod_last_tap_release_ms_ > 0u &&
                cur_ms >= kbm_mod_last_tap_release_ms_ &&
                (cur_ms - kbm_mod_last_tap_release_ms_) <= tap_window_ms) {
                kbm_aim_latch_               = true;
                kbm_aim_grace_frames_        = 24;
                kbm_mod_last_tap_release_ms_ = 0u;
                kbm_mod_used_for_chord_      = false;
                SetInputBit(held, kInputCodeAim);
                SetInputBit(pressed, kInputCodeAim);
                if (log_fn_ && !logged_first_aim_latch_.exchange(true, std::memory_order_acq_rel)) {
                    log_fn_("[LIVE] First Double-Tap & Hold KBM Mod Ranged Aim latch activated.");
                }
            } else {
                kbm_mod_used_for_chord_ = false;
                kbm_mod_last_press_ms_  = cur_ms;
            }
        } else if (kbm_falling) {
            if (!kbm_aim_latch_ && !kbm_mod_used_for_chord_ && kbm_mod_last_press_ms_ > 0u &&
                cur_ms >= kbm_mod_last_press_ms_ &&
                (cur_ms - kbm_mod_last_press_ms_) <= tap_window_ms) {
                kbm_mod_last_tap_release_ms_ = cur_ms;
            } else {
                kbm_mod_last_tap_release_ms_ = 0u;
            }
            kbm_aim_latch_          = false;
            kbm_aim_grace_frames_   = 0;
            kbm_mod_used_for_chord_ = false;
            kbm_mod_last_press_ms_  = 0u;
        } else if (kbm_mod_held && kbm_aim_latch_) {
            if (in_aim) {
                kbm_aim_grace_frames_ = 0;
            } else if (kbm_aim_grace_frames_ > 0) {
                --kbm_aim_grace_frames_;
            } else {
                kbm_aim_latch_ = false;
            }
            if (kbm_aim_latch_) {
                SetInputBit(held, kInputCodeAim);
            }
        }
    } else if (gp_lt_held) {
        kbm_aim_latch_        = false;
        kbm_aim_grace_frames_ = 0;
    }

    if (kbm_mod_held && kbm_remap_active && !gp_lt_held) {
        if (!kbm_aim_latch_ && !kbm_rmb_held && !in_aim) {
            bool kbm_queued = false;
            if (cfg.enable_yokai_morph) {
                for (uint8_t s = 0u; s < 3u; ++s) {
                    if (phys->kbm_slot_pressed[s]) {
                        QueueYokaiSlot(s);
                        kbm_suppress_chord_mask_ |= static_cast<uint8_t>(1u << s);
                        kbm_mod_used_for_chord_   = true;
                        kbm_queued                = true;
                    }
                }
            }
            if (cfg.enable_burst_counter && phys->kbm_burst_pressed) {
                queued_burst_counter_.store(true, std::memory_order_release);
                kbm_suppress_chord_mask_ |= (1u << 3u);
                kbm_mod_used_for_chord_   = true;
                kbm_queued                = true;
            }
            if (cfg.enable_classic_gs_revival && phys->kbm_ult_gs_pressed) {
                queued_classic_gs_.store(true, std::memory_order_release);
                log_gs_queued("kbm_ult_gs", /*in_morph=*/false);
                kbm_suppress_chord_mask_ |= (1u << 4u);
                kbm_mod_used_for_chord_   = true;
                kbm_queued                = true;
            }
            if (kbm_queued) {
                need_ringbuf_wipe_ = true;
            }
            // Single-tap / single-hold LAlt is Yokai Modifier ONLY -> zero bow-aim leak!
            clear_kbm_aim_bits();
            if (kbm_queued || kbm_suppress_chord_mask_ != 0u) {
                apply_kbm_chord_suppressions();
            }
        } else if (kbm_suppress_chord_mask_ != 0u) {
            apply_kbm_chord_suppressions();
        }
        prev_gp_lt_held_   = gp_lt_held;
        prev_kbm_mod_held_ = kbm_mod_held;
        return;
    }

    if (is_kbm_primary) {
        // Pure KBM gameplay without Yokai modifier held:
        // keep latched chord sub-key suppression active until physical key release,
        // while native KBM RMB Aim (0x000B) & LMB Shoot (0x000F) stay 100% untouched!
        if (kbm_suppress_chord_mask_ != 0u) {
            apply_kbm_chord_suppressions();
        }
        aim_latch_         = false;
        aim_grace_frames_  = 0;
        prev_gp_lt_held_   = false;
        prev_kbm_mod_held_ = kbm_mod_held;
        return;
    }

    prev_kbm_mod_held_ = kbm_mod_held;

    // -----------------------------------------------------------------------
    // Mode 3: Gamepad Gameplay & Ranged Aim Gateway (100% physical-key immune to A/B swap)
    // -----------------------------------------------------------------------
    auto apply_release_suppressions = [&]() noexcept {
        ApplyFaceSuppressMask(held, pressed, suppress_face_mask_);
        if (suppress_lb_until_release_) {
            ClearInputBit(held, kInputCodeLB);
            ClearInputBit(pressed, kInputCodeLB);
        }
        if (suppress_l3_until_release_) {
            ClearAllL3Bits(held, pressed);
        }
    };

    auto run_gamepad_yokai_modifier = [&]() noexcept {
        bool queued_any = false;
        if (cfg.enable_yokai_morph) {
            if (gp_x_pressed) {
                QueueYokaiSlot(0u);
                suppress_face_mask_ |= (1u << 0u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
            if (gp_y_pressed) {
                QueueYokaiSlot(1u);
                suppress_face_mask_ |= (1u << 1u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
        }

        if (!cfg.use_legacy_v2_keybinds) {
            // v4.0 Conflict-Free Gamepad Keybinds (LB Guard is NEVER blocked!):
            //   LT + X = Slot 0, LT + Y = Slot 1, LT + A = Slot 2
            //   LT + B = Burst Counter (15 Reiryoku)
            //   LT + RT = Ultimate GS Ame-no-Mitori (100 Reiryoku) when DedicatedLtRt
            if (cfg.enable_yokai_morph && gp_a_pressed) {
                QueueYokaiSlot(2u);
                // Suppress BOTH 0x0002 (Dodge) & 0x003E (Jump) -> 100% A/B swap immune!
                suppress_face_mask_ |= (1u << 2u) | (1u << 3u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
            if (cfg.enable_burst_counter && gp_b_pressed) {
                queued_burst_counter_.store(true, std::memory_order_release);
                suppress_face_mask_ |= (1u << 2u) | (1u << 3u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
            if (cfg.enable_classic_gs_revival && gs_trigger_mode == GsTriggerMode::DedicatedLtRt &&
                cfg.aim_mode == AimMode::DoubleTapLT_Or_LTL3 &&
                gp_rt_trigger && !suppress_rt_until_release_) {
                queued_classic_gs_.store(true, std::memory_order_release);
                log_gs_queued(gp_rt_pressed ? "gp_phys_lt_rt" : "gp_canon_lt_rt", /*in_morph=*/false);
                suppress_rt_until_release_ = true;
                lt_used_for_chord_ = true;
                queued_any = true;
            }
        } else {
            // Legacy v2.0 Keybinds (LB Guard still NEVER hijacked!)
            if (cfg.enable_yokai_morph && gp_b_pressed) {
                QueueYokaiSlot(2u);
                suppress_face_mask_ |= (1u << 2u) | (1u << 3u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
            if (cfg.enable_yokai_morph && cfg.enable_slot4_lt_a && gp_a_pressed) {
                QueueYokaiSlot(3u);
                suppress_face_mask_ |= (1u << 2u) | (1u << 3u);
                lt_used_for_chord_ = true;
                queued_any = true;
            }
        }

        if (queued_any) {
            need_ringbuf_wipe_ = true;
        }

        // Suppress LT Aim, RT, Face melee/dodge/jump, and Martial Art / Stance / Sheathe / GS codes.
        // CRITICAL: kInputCodeLB (0x0005 Guard) is NEVER cleared unless DedicatedLtLb explicitly fired!
        for (const uint32_t c : kLtModifierSkillSuppressedCodes) {
            ClearInputBit(held, c);
            ClearInputBit(pressed, c);
        }
        if (suppress_lb_until_release_) {
            ClearInputBit(held, kInputCodeLB);
            ClearInputBit(pressed, kInputCodeLB);
        }
        if (suppress_l3_until_release_) {
            ClearAllL3Bits(held, pressed);
        }
    };

    // ReplaceNativeGs mode: intercept native GS Skill 1 (LB+Y, kInputCodeGS1) outside Ranged Aim
    if (!gp_lt_held && !in_aim && !aim_latch_ &&
        cfg.enable_classic_gs_revival && gs_trigger_mode == GsTriggerMode::ReplaceNativeGs &&
        HasInputBit(raw_pressed, kInputCodeGS1)) {
        queued_classic_gs_.store(true, std::memory_order_release);
        log_gs_queued("replace_native_gs", /*in_morph=*/false);
        suppress_lb_until_release_ = true;
        suppress_face_mask_ |= (1u << 1u);
        need_ringbuf_wipe_ = true;
        ClearInputBit(held, kInputCodeGS1);
        ClearInputBit(pressed, kInputCodeGS1);
        ClearInputBit(held, kInputCodeLB);
        ClearInputBit(pressed, kInputCodeLB);
        ClearInputBit(held, kInputCodeY);
        ClearInputBit(pressed, kInputCodeY);
        prev_gp_lt_held_ = gp_lt_held;
        return;
    }

    // v4.0 Default Aim Mode: Double-Tap & Hold LT (280ms window) + Fallback LT + L3!
    if (cfg.aim_mode == AimMode::DoubleTapLT_Or_LTL3) {
        const uint32_t tap_window_ms = cfg.aim_double_tap_window_ms;
        const bool lt_rising  = gp_lt_held && !prev_gp_lt_held_;
        const bool lt_falling = !gp_lt_held && prev_gp_lt_held_;

        if (lt_rising) {
            if (!in_aim && lt_last_tap_release_ms_ > 0u && cur_ms >= lt_last_tap_release_ms_ &&
                (cur_ms - lt_last_tap_release_ms_) <= tap_window_ms) {
                aim_latch_              = true;
                aim_grace_frames_       = 24;
                lt_last_tap_release_ms_ = 0u;
                lt_used_for_chord_      = false;
                SetInputBit(held, kInputCodeLT);
                SetInputBit(pressed, kInputCodeLT);
                if (log_fn_ && !logged_first_aim_latch_.exchange(true, std::memory_order_acq_rel)) {
                    log_fn_("[LIVE] First Double-Tap & Hold LT Ranged Aim latch activated.");
                }
            } else {
                lt_used_for_chord_ = false;
                lt_last_press_ms_  = cur_ms;
            }
        } else if (lt_falling) {
            if (!aim_latch_ && !lt_used_for_chord_ && lt_last_press_ms_ > 0u &&
                cur_ms >= lt_last_press_ms_ && (cur_ms - lt_last_press_ms_) <= tap_window_ms) {
                lt_last_tap_release_ms_ = cur_ms;
            } else {
                lt_last_tap_release_ms_ = 0u;
            }
            aim_latch_         = false;
            aim_grace_frames_  = 0;
            lt_used_for_chord_ = false;
            lt_last_press_ms_  = 0u;
        }

        if (gp_lt_held) {
            // Fallback LT + L3 Aim latch (suppresses 0x003F Sprint / 0x003B Crouch / 0x00B7 Alt!)
            if (!aim_latch_ && !in_aim && gp_l3_pressed && !suppress_l3_until_release_) {
                aim_latch_                 = true;
                aim_grace_frames_          = 24;
                suppress_l3_until_release_ = true;
                lt_used_for_chord_         = true;
                SetInputBit(held, kInputCodeLT);
                SetInputBit(pressed, kInputCodeLT);
                ClearAllL3Bits(held, pressed);
                if (log_fn_ && !logged_first_aim_latch_.exchange(true, std::memory_order_acq_rel)) {
                    log_fn_("[LIVE] First LT+L3 Ranged Aim latch activated.");
                }
            } else if (aim_latch_) {
                if (in_aim) {
                    aim_grace_frames_ = 0;
                } else if (aim_grace_frames_ > 0) {
                    --aim_grace_frames_;
                } else {
                    aim_latch_ = false;
                }
                if (aim_latch_) {
                    // Sustain native digital 0x000B (works in BOTH Samurai & Ninja!)
                    SetInputBit(held, kInputCodeLT);
                }
            }
        }

        if (gp_lt_held && !aim_latch_ && !in_aim) {
            run_gamepad_yokai_modifier();
        } else {
            if (suppress_rt_until_release_) {
                ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
            }
            apply_release_suppressions();
        }

        prev_gp_lt_held_ = gp_lt_held;
        return;
    }

    // Legacy Aim Mode: Toggle_LTRT (for users explicitly opting into v2/v3 INI mode)
    if (cfg.aim_mode == AimMode::Toggle_LTRT) {
        if (aim_latch_) {
            const bool toggle_off_ltrt = gp_lt_held && gp_rt_pressed && !suppress_rt_until_release_;
            const bool cancel_dodge    = !gp_lt_held && HasInputBit(raw_pressed, kInputCodeB);

            if (toggle_off_ltrt || cancel_dodge) {
                aim_latch_        = false;
                aim_grace_frames_ = 0;
                ClearInputBit(held, kInputCodeLT);
                ClearInputBit(pressed, kInputCodeLT);
                if (toggle_off_ltrt) {
                    suppress_rt_until_release_ = true;
                    suppress_lt_until_release_ = true;
                    ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
                }
            } else {
                if (in_aim) {
                    aim_grace_frames_ = 0;
                } else if (aim_grace_frames_ > 0) {
                    --aim_grace_frames_;
                } else {
                    aim_latch_ = false;
                }

                if (aim_latch_) {
                    SetInputBit(held, kInputCodeLT);
                    ClearInputBit(pressed, kInputCodeLT);
                    ClearInputBit(held, kInputCodeRTStyleShift); ClearInputBit(pressed, kInputCodeRTStyleShift);
                    ClearInputBit(held, kInputCodeRTBurstBreak); ClearInputBit(pressed, kInputCodeRTBurstBreak);
                    ClearInputBit(held, kInputCodeRTHipFire);    ClearInputBit(pressed, kInputCodeRTHipFire);
                    if (suppress_rt_until_release_) {
                        ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
                    }
                    apply_release_suppressions();
                    prev_gp_lt_held_ = gp_lt_held;
                    return;
                }
            }
        }

        if (suppress_lt_until_release_) {
            ClearInputBit(held, kInputCodeLT);
            ClearInputBit(pressed, kInputCodeLT);
            if (suppress_rt_until_release_) {
                ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
            }
            apply_release_suppressions();
            prev_gp_lt_held_ = gp_lt_held;
            return;
        }

        if (gp_lt_held && !in_aim &&
            (gp_rt_pressed || (gp_lt_pressed && gp_rt_held)) &&
            !suppress_rt_until_release_) {
            aim_latch_                 = true;
            aim_grace_frames_          = 24;
            suppress_rt_until_release_ = true;
            SetInputBit(held, kInputCodeLT);
            SetInputBit(pressed, kInputCodeLT);
            ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
            apply_release_suppressions();
            prev_gp_lt_held_ = gp_lt_held;
            return;
        }

        if (gp_lt_held && !in_aim) {
            run_gamepad_yokai_modifier();
        } else {
            if (suppress_rt_until_release_) {
                ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
            }
            apply_release_suppressions();
        }
        prev_gp_lt_held_ = gp_lt_held;
        return;
    }

    // Legacy Aim Mode: HoldLT_TapRT
    if (!gp_lt_held) {
        aim_latch_        = false;
        aim_grace_frames_ = 0;
    } else {
        if (aim_latch_) {
            if (in_aim) {
                aim_grace_frames_ = 0;
            } else if (aim_grace_frames_ > 0) {
                --aim_grace_frames_;
                SetInputBit(held, kInputCodeLT);
            } else {
                aim_latch_ = false;
            }
        } else if (!in_aim &&
                   (gp_rt_pressed || (gp_lt_pressed && gp_rt_held)) &&
                   !suppress_rt_until_release_) {
            aim_latch_                 = true;
            aim_grace_frames_          = 24;
            suppress_rt_until_release_ = true;
            SetInputBit(held, kInputCodeLT);
            SetInputBit(pressed, kInputCodeLT);
        }
    }

    if (gp_lt_held && !aim_latch_ && !in_aim) {
        run_gamepad_yokai_modifier();
    } else {
        if (suppress_rt_until_release_) {
            ClearAllRtBits(held, pressed, suppress_rt_collision_mask_);
        }
        apply_release_suppressions();
    }
    prev_gp_lt_held_ = gp_lt_held;
}

namespace {

// Pure-C SEH helper to clear a single key inside raw_dev's MSVC std::unordered_map<int32_t, uint8_t>
void SehClearRawDevMapBool(uint8_t* raw_dev, size_t map_off, int32_t key) noexcept {
    __try {
        if (!raw_dev || key < 0 || *raw_dev == 0u) {
            return;
        }
        uint8_t* map_base = raw_dev + map_off;
        const auto* myhead     = *reinterpret_cast<const uint8_t* const*>(map_base + 0x08u);
        auto* const* vec_first = *reinterpret_cast<uint8_t* const* const*>(map_base + 0x18u);
        auto* const* vec_last  = *reinterpret_cast<uint8_t* const* const*>(map_base + 0x20u);
        const uint64_t mask    = *reinterpret_cast<const uint64_t*>(map_base + 0x30u);
        if (!myhead || !vec_first || vec_last <= vec_first) {
            return;
        }
        uint64_t h = 0xCBF29CE484222325ULL;
        const auto* kb = reinterpret_cast<const uint8_t*>(&key);
        for (int i = 0; i < 4; ++i) {
            h ^= static_cast<uint64_t>(kb[i]);
            h *= 0x100000001B3ULL;
        }
        const uint64_t pair_idx = (h & mask) * 2ULL;
        const uint64_t vec_cnt  = static_cast<uint64_t>(vec_last - vec_first);
        if (pair_idx + 1ULL >= vec_cnt) {
            return;
        }
        uint8_t* first = vec_first[pair_idx];
        uint8_t* cur   = vec_first[pair_idx + 1ULL];
        for (int step = 0; step < 64 && cur != nullptr && cur != myhead; ++step) {
            if (*reinterpret_cast<const int32_t*>(cur + 0x10u) == key) {
                *reinterpret_cast<uint8_t*>(cur + 0x14u) = 0u;
                return;
            }
            if (cur == first) {
                break;
            }
            cur = *reinterpret_cast<uint8_t* const*>(cur + 0x08u);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehLookupRawDevKbmBool(const uint8_t* raw_dev, size_t map_off, int32_t key) noexcept {
    __try {
        return LookupRawDevMapBool(raw_dev, map_off, key);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

constexpr uint32_t kUiBitL3       = 1u << 0u;
constexpr uint32_t kUiBitR3       = 1u << 1u;
constexpr uint32_t kUiBitUp       = 1u << 2u;
constexpr uint32_t kUiBitDown     = 1u << 3u;
constexpr uint32_t kUiBitLeft     = 1u << 4u;
constexpr uint32_t kUiBitRight    = 1u << 5u;
constexpr uint32_t kUiBitA        = 1u << 6u;
constexpr uint32_t kUiBitB        = 1u << 7u;
constexpr uint32_t kUiBitX        = 1u << 8u;
constexpr uint32_t kUiBitY        = 1u << 9u;
constexpr uint32_t kUiBitLB       = 1u << 10u;
constexpr uint32_t kUiBitRB       = 1u << 11u;
constexpr uint32_t kUiBitKbmMenu  = 1u << 12u;
constexpr uint32_t kUiBitKbmUp    = 1u << 13u;
constexpr uint32_t kUiBitKbmDown  = 1u << 14u;
constexpr uint32_t kUiBitKbmLeft  = 1u << 15u;
constexpr uint32_t kUiBitKbmRight = 1u << 16u;
constexpr uint32_t kUiBitKbmEnter = 1u << 17u;
constexpr uint32_t kUiBitKbmEsc   = 1u << 18u;
constexpr uint32_t kUiBitKbmTab   = 1u << 19u;
constexpr uint32_t kUiBitKbmSpace = 1u << 20u;
constexpr uint32_t kUiBitKbmQ     = 1u << 21u;
constexpr uint32_t kUiBitKbmE     = 1u << 22u;
constexpr uint32_t kUiBitLT       = 1u << 23u;
constexpr uint32_t kUiBitRT       = 1u << 24u;
constexpr uint32_t kUiBitKbmR     = 1u << 25u;
constexpr uint32_t kUiBitKbm1     = 1u << 26u;
constexpr uint32_t kUiBitKbm2     = 1u << 27u;

constexpr uint32_t kUiGamepadMask = 0x00000FFFu | kUiBitLT | kUiBitRT;
constexpr uint32_t kUiKbmMask     = 0x007FF000u | kUiBitKbmR | kUiBitKbm1 | kUiBitKbm2;

std::atomic<uint32_t> g_ui_prev_held_mask{0u};

struct UiInputProcessOut {
    uint32_t cur_mask    = 0u;
    int32_t  raw_dev_id  = 0;
    bool     gp_rising   = false;
    bool     kbm_rising  = false;
};

void SehProcessUiInputNodes(
    UiKeyStateNode*       sentinel_head,
    uint8_t*              raw_dev_base,
    bool                  menu_visible,
    bool                  enable_r3_fallback,
    uint32_t              kbm_shrine_key,
    bool                  wndproc_handles_kbm,
    uint32_t              prev_held_mask,
    UiInputProcessOut*    out_meta,
    ShrineMenuInputEvent* out_ev) noexcept {
    __try {
        if (!out_ev || !out_meta) {
            return;
        }

        uint32_t cur_mask = 0u;
        if (raw_dev_base != nullptr) {
            out_meta->raw_dev_id = *reinterpret_cast<const int32_t*>(raw_dev_base + kRawDevActiveDeviceOff);
        }

        // Pass 1A: Snapshot live UI_InputMgr Gamepad nodes BEFORE Pass 2 zeroes them.
        if (sentinel_head != nullptr) {
            UiKeyStateNode* node = sentinel_head->next;
            for (int guard = 0; guard < 512 && node != nullptr && node != sentinel_head; ++guard) {
                if (node->held != 0u || node->just_pressed != 0u) {
                    switch (node->ui_key_id) {
                        case kUiKeyL3:          cur_mask |= kUiBitL3;    break;
                        case kUiKeyR3:          cur_mask |= kUiBitR3;    break;
                        case kUiKeyDPadUp:
                        case kUiKeyLStickUp:    cur_mask |= kUiBitUp;    break;
                        case kUiKeyDPadDown:
                        case kUiKeyLStickDown:  cur_mask |= kUiBitDown;  break;
                        case kUiKeyDPadLeft:
                        case kUiKeyLStickLeft:  cur_mask |= kUiBitLeft;  break;
                        case kUiKeyDPadRight:
                        case kUiKeyLStickRight: cur_mask |= kUiBitRight; break;
                        case kUiKeyA:           cur_mask |= kUiBitA;     break;
                        case kUiKeyB:           cur_mask |= kUiBitB;     break;
                        case kUiKeyX:           cur_mask |= kUiBitX;     break;
                        case kUiKeyY:           cur_mask |= kUiBitY;     break;
                        case kUiKeyLB:          cur_mask |= kUiBitLB;    break;
                        case kUiKeyRB:          cur_mask |= kUiBitRB;    break;
                        default: break;
                    }
                }
                node = node->next;
            }
        }

        // Pass 1B: Poll KBM keys from raw_dev+0x2C8 / +0x308 (VERIFIED v4.0 KBM offsets!).
        // When WndProc subclass is active, skip duplicate default KBM keys already handled by WndProc,
        // while STILL honoring custom rebound kbm_shrine_key != 'L' (19).
        if (raw_dev_base != nullptr) {
            auto kbm_down = [&](int32_t key_id) noexcept -> bool {
                return SehLookupRawDevKbmBool(raw_dev_base, kRawDevKbmHeldMapOff, key_id) ||
                       SehLookupRawDevKbmBool(raw_dev_base, kRawDevKbmPressMapOff, key_id);
            };
            const int32_t menu_key = static_cast<int32_t>(kbm_shrine_key);
            if (!wndproc_handles_kbm || menu_key != phys_keys::kKbmL) {
                if (kbm_down(menu_key)) {
                    cur_mask |= kUiBitKbmMenu;
                }
            }
            if (menu_visible) {
                auto ps_down = [&](int32_t key_id) noexcept -> bool {
                    return SehLookupRawDevKbmBool(raw_dev_base, kRawDevPsHeldMapOff, key_id) ||
                           SehLookupRawDevKbmBool(raw_dev_base, kRawDevPsPressMapOff, key_id);
                };
                auto xbox_down = [&](int32_t key_id) noexcept -> bool {
                    return SehLookupRawDevKbmBool(raw_dev_base, kRawDevXboxHeldMapOff, key_id) ||
                           SehLookupRawDevKbmBool(raw_dev_base, kRawDevXboxPressMapOff, key_id);
                };
                if (out_meta->raw_dev_id == kRawDevicePS) {
                    if (ps_down(phys_keys::kPsLT)) cur_mask |= kUiBitLT;
                    if (ps_down(phys_keys::kPsRT)) cur_mask |= kUiBitRT;
                } else if (out_meta->raw_dev_id == kRawDeviceXbox) {
                    if (xbox_down(phys_keys::kXboxLT)) cur_mask |= kUiBitLT;
                    if (xbox_down(phys_keys::kXboxRT)) cur_mask |= kUiBitRT;
                } else if (out_meta->raw_dev_id != kRawDeviceKbm) {
                    if (ps_down(phys_keys::kPsLT) || xbox_down(phys_keys::kXboxLT)) cur_mask |= kUiBitLT;
                    if (ps_down(phys_keys::kPsRT) || xbox_down(phys_keys::kXboxRT)) cur_mask |= kUiBitRT;
                }
            }
            if (!wndproc_handles_kbm) {
                if (kbm_down(phys_keys::kKbmW) || kbm_down(phys_keys::kKbmUp))       cur_mask |= kUiBitKbmUp;
                if (kbm_down(phys_keys::kKbmS) || kbm_down(phys_keys::kKbmDown))     cur_mask |= kUiBitKbmDown;
                if (kbm_down(phys_keys::kKbmA) || kbm_down(phys_keys::kKbmLeft))     cur_mask |= kUiBitKbmLeft;
                if (kbm_down(phys_keys::kKbmD) || kbm_down(phys_keys::kKbmRight))    cur_mask |= kUiBitKbmRight;
                if (kbm_down(phys_keys::kKbmEnter) || kbm_down(phys_keys::kKbmNumEnter)) cur_mask |= kUiBitKbmEnter;
                if (kbm_down(phys_keys::kKbmEsc))                                    cur_mask |= kUiBitKbmEsc;
                if (kbm_down(phys_keys::kKbmTab))                                    cur_mask |= kUiBitKbmTab;
                if (kbm_down(phys_keys::kKbmSpace))                                  cur_mask |= kUiBitKbmSpace;
                if (kbm_down(phys_keys::kKbmQ))                                      cur_mask |= kUiBitKbmQ;
                if (kbm_down(phys_keys::kKbmE))                                      cur_mask |= kUiBitKbmE;
                if (kbm_down(phys_keys::kKbmR))                                      cur_mask |= kUiBitKbmR;
                if (kbm_down(phys_keys::kKbm1))                                      cur_mask |= kUiBitKbm1;
                if (kbm_down(phys_keys::kKbm2))                                      cur_mask |= kUiBitKbm2;
            }
        }

        out_meta->cur_mask = cur_mask;
        const uint32_t rising = cur_mask & ~prev_held_mask;
        out_meta->gp_rising  = (rising & kUiGamepadMask) != 0u;
        out_meta->kbm_rising = (rising & kUiKbmMask) != 0u;

        // Open / close toggle logic:
        // - When closed: L3 (or R3 fallback) or KBM L opens menu.
        // - When open: L3 cycles sort mode (v4.0 ShrineAttunementMenu contract!), R3 / KBM L toggles close, B/Esc saves & closes.
        if (!menu_visible) {
            if ((rising & kUiBitL3) != 0u ||
                (enable_r3_fallback && (rising & kUiBitR3) != 0u) ||
                (rising & kUiBitKbmMenu) != 0u) {
                out_ev->toggle_menu = true;
            }
        } else {
            if ((enable_r3_fallback && (rising & kUiBitR3) != 0u) ||
                (rising & kUiBitKbmMenu) != 0u) {
                out_ev->toggle_menu = true;
            }
            out_ev->nav_up        = ((rising & (kUiBitUp    | kUiBitKbmUp))    != 0u);
            out_ev->nav_down      = ((rising & (kUiBitDown  | kUiBitKbmDown))  != 0u);
            out_ev->nav_left      = ((rising & (kUiBitLeft  | kUiBitKbmLeft))  != 0u);
            out_ev->nav_right     = ((rising & (kUiBitRight | kUiBitKbmRight)) != 0u);
            out_ev->confirm_a     = ((rising & (kUiBitA     | kUiBitKbmEnter)) != 0u);
            out_ev->cancel_b      = ((rising & (kUiBitB     | kUiBitKbmEsc))   != 0u);
            out_ev->toggle_filter = ((rising & (kUiBitX     | kUiBitKbmTab))   != 0u);
            out_ev->unequip_slot  = ((rising & (kUiBitY     | kUiBitKbmSpace)) != 0u);
            out_ev->cycle_sort    = ((rising & kUiBitL3) != 0u);
            out_ev->tab_lb        = ((rising & (kUiBitLB    | kUiBitKbmQ))     != 0u);
            out_ev->tab_rb        = ((rising & (kUiBitRB    | kUiBitKbmE))     != 0u);
            out_ev->toggle_style  = ((rising & kUiBitKbmR) != 0u);
            if ((rising & (kUiBitLT | kUiBitKbm1)) != 0u) {
                out_ev->direct_style_idx = 0;
            } else if ((rising & (kUiBitRT | kUiBitKbm2)) != 0u) {
                out_ev->direct_style_idx = 1;
            }
        }

        if (out_meta->kbm_rising && !out_meta->gp_rising) {
            out_ev->source_device = InputDeviceKind::Kbm;
        } else if (out_meta->gp_rising) {
            out_ev->source_device = InputDeviceKind::Gamepad;
        } else if (out_meta->raw_dev_id == kRawDeviceKbm) {
            out_ev->source_device = InputDeviceKind::Kbm;
        } else {
            out_ev->source_device = InputDeviceKind::Gamepad;
        }

        // Pass 2: Zero-Bleed Masking (verified V4_ENGINE_RE_SPEC.json 1.3!)
        // When Shrine Menu is open: clear ALL UI_InputMgr nodes (including UI node 0x51 LMB!),
        // center raw_dev stick axes +0x3F0..+0x3FC = 0x7F, AND clear raw_dev+0x2C8/+0x308 KBM LMB (0xB5 = 181),
        // RMB (11), and menu navigation keys so ZERO clicks/keys bleed through to Nioh 3's native YashiroMenu!
        if (menu_visible) {
            if (sentinel_head != nullptr) {
                UiKeyStateNode* node = sentinel_head->next;
                for (int guard = 0; guard < 512 && node != nullptr && node != sentinel_head; ++guard) {
                    node->just_pressed  = 0u;
                    node->held          = 0u;
                    node->just_released = 0u;
                    node->hold_time     = 0.0f;
                    node = node->next;
                }
            }
            if (raw_dev_base != nullptr) {
                auto* stick_axes = reinterpret_cast<uint32_t*>(raw_dev_base + 0x3F0u);
                stick_axes[0] = 0x0000007Fu;
                stick_axes[1] = 0x0000007Fu;
                stick_axes[2] = 0x0000007Fu;
                stick_axes[3] = 0x0000007Fu;

                // Fixed v4.0 offsets: KBM maps are at +0x2C8 (held) and +0x308 (just_pressed)!
                const int32_t kbm_clear_keys[] = {
                    phys_keys::kKbmLmb,
                    phys_keys::kKbmRmb,
                    static_cast<int32_t>(kbm_shrine_key),
                    phys_keys::kKbmEnter,
                    phys_keys::kKbmNumEnter,
                    phys_keys::kKbmSpace,
                    phys_keys::kKbmEsc,
                    phys_keys::kKbmTab,
                    phys_keys::kKbmW,
                    phys_keys::kKbmA,
                    phys_keys::kKbmS,
                    phys_keys::kKbmD,
                    phys_keys::kKbmQ,
                    phys_keys::kKbmE,
                    phys_keys::kKbmR,
                    phys_keys::kKbm1,
                    phys_keys::kKbm2,
                    phys_keys::kKbmUp,
                    phys_keys::kKbmDown,
                    phys_keys::kKbmLeft,
                    phys_keys::kKbmRight,
                };
                for (const int32_t k : kbm_clear_keys) {
                    SehClearRawDevMapBool(raw_dev_base, kRawDevKbmHeldMapOff, k);
                    SehClearRawDevMapBool(raw_dev_base, kRawDevKbmPressMapOff, k);
                }
                // Clear physical LT/RT so style switching never bleeds to native YashiroMenu
                SehClearRawDevMapBool(raw_dev_base, kRawDevPsHeldMapOff, phys_keys::kPsLT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevPsPressMapOff, phys_keys::kPsLT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevPsHeldMapOff, phys_keys::kPsRT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevPsPressMapOff, phys_keys::kPsRT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevXboxHeldMapOff, phys_keys::kXboxLT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevXboxPressMapOff, phys_keys::kXboxLT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevXboxHeldMapOff, phys_keys::kXboxRT);
                SehClearRawDevMapBool(raw_dev_base, kRawDevXboxPressMapOff, phys_keys::kXboxRT);
            }
        } else if (out_ev->toggle_menu ||
                   (cur_mask & (kUiBitL3 | (enable_r3_fallback ? kUiBitR3 : 0u) | kUiBitKbmMenu)) != 0u) {
            // Clear only L3 / R3 / menu key while opening from Shrine root
            if (sentinel_head != nullptr) {
                UiKeyStateNode* node = sentinel_head->next;
                for (int guard = 0; guard < 512 && node != nullptr && node != sentinel_head; ++guard) {
                    const uint32_t k = node->ui_key_id;
                    if (k == kUiKeyL3 || (enable_r3_fallback && k == kUiKeyR3)) {
                        node->just_pressed  = 0u;
                        node->held          = 0u;
                        node->just_released = 0u;
                        node->hold_time     = 0.0f;
                    }
                    node = node->next;
                }
            }
            if (raw_dev_base != nullptr) {
                SehClearRawDevMapBool(raw_dev_base, kRawDevKbmHeldMapOff, static_cast<int32_t>(kbm_shrine_key));
                SehClearRawDevMapBool(raw_dev_base, kRawDevKbmPressMapOff, static_cast<int32_t>(kbm_shrine_key));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehExtractUiInputMgr(
    uintptr_t        rbx_ui_input_mgr,
    UiKeyStateNode** out_head,
    uint8_t**        out_raw_dev) noexcept {
    __try {
        if (rbx_ui_input_mgr == 0u || !out_head || !out_raw_dev) {
            return false;
        }
        auto* mgr = reinterpret_cast<uint8_t*>(rbx_ui_input_mgr);
        *out_raw_dev = *reinterpret_cast<uint8_t**>(mgr + 0x00u);
        *out_head    = *reinterpret_cast<UiKeyStateNode**>(mgr + 0x50u);
        return (*out_head != nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

void InputAimGateway::ResetUiInputLatch() noexcept {
    g_ui_prev_held_mask.store(0u, std::memory_order_release);
}

ShrineMenuInputEvent InputAimGateway::ProcessUiInputNodes(
    UiKeyStateNode*     sentinel_head,
    uint8_t*            raw_dev_base,
    bool                shrine_open,
    const PluginConfig& cfg,
    UiSharedBridge&     bridge,
    bool                wndproc_handles_kbm) noexcept {
    ShrineMenuInputEvent ev{};
    const bool any_yokai_feature =
        cfg.enable_yokai_morph || cfg.enable_burst_counter || cfg.enable_classic_gs_revival;
    if (!shrine_open || !cfg.enable_shrine_menu || !any_yokai_feature || !bridge.IsOverlayEnabled()) {
        g_ui_prev_held_mask.store(0u, std::memory_order_release);
        if (bridge.IsShrineMenuVisible()) {
            bridge.SetShrineMenuVisible(false);
        }
        return ev;
    }

    const bool menu_visible = bridge.IsShrineMenuVisible();
    const uint32_t prev_mask = g_ui_prev_held_mask.load(std::memory_order_acquire);
    UiInputProcessOut meta{};
    meta.cur_mask = prev_mask;
    SehProcessUiInputNodes(
        sentinel_head,
        raw_dev_base,
        menu_visible,
        cfg.enable_shrine_r3_fallback,
        cfg.kbm_shrine_menu_key,
        wndproc_handles_kbm,
        prev_mask,
        &meta,
        &ev);
    g_ui_prev_held_mask.store(meta.cur_mask, std::memory_order_release);

    if (meta.gp_rising) {
        bridge.NotifyActiveDevice(InputDeviceKind::Gamepad);
    } else if (meta.kbm_rising) {
        bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
    } else if (meta.raw_dev_id == kRawDeviceKbm) {
        bridge.NotifyActiveDevice(InputDeviceKind::Kbm);
    } else if (meta.raw_dev_id == kRawDevicePS || meta.raw_dev_id == kRawDeviceXbox) {
        bridge.NotifyActiveDevice(InputDeviceKind::Gamepad);
    }

    if (ev.AnyPressed()) {
        try {
            bridge.PushMenuInput(ev);
        } catch (...) {
        }
    }
    return ev;
}

void InputAimGateway::HandleUiInputAfterPollMidHook(
    SafetyHookContext&  ctx,
    bool                shrine_open,
    const PluginConfig& cfg,
    UiSharedBridge&     bridge,
    bool                wndproc_handles_kbm) noexcept {
    const bool any_yokai_feature =
        cfg.enable_yokai_morph || cfg.enable_burst_counter || cfg.enable_classic_gs_revival;
    if (!shrine_open || !cfg.enable_shrine_menu || !any_yokai_feature || !bridge.IsOverlayEnabled()) {
        g_ui_prev_held_mask.store(0u, std::memory_order_release);
        if (bridge.IsShrineMenuVisible()) {
            bridge.SetShrineMenuVisible(false);
        }
        return;
    }
    UiKeyStateNode* head = nullptr;
    uint8_t* raw_dev     = nullptr;
    if (!SehExtractUiInputMgr(ctx.rbx, &head, &raw_dev)) {
        return;
    }
    (void)ProcessUiInputNodes(head, raw_dev, shrine_open, cfg, bridge, wndproc_handles_kbm);
}

} // namespace yokai
