#include "burst_counter_controller.hpp"
#include "action_arbiter.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace yokai {

void BurstCounterApi::BindFromResolved(const ResolvedAddresses& r) noexcept {
    p_g_actor_root              = reinterpret_cast<void* const*>(r.addr_g_actor_root);
    p_g_hit_manager             = reinterpret_cast<void* const*>(r.addr_g_hit_manager);
    fn_test_action_state        = reinterpret_cast<CharLogic_TestActionStateFn>(r.Addr(AobId::CharLogic_TestActionState));
    fn_action_fsm_has_flag      = reinterpret_cast<ActionFSM_HasFlagFn>(r.Addr(AobId::ActionFSM_HasFlag_4893B8));
    fn_burst_break_on_defender  = reinterpret_cast<BurstBreak_OnDefenderFn>(r.Addr(AobId::BurstBreak_OnDefender_11789D0));
    fn_burst_break_on_attacker  = reinterpret_cast<BurstBreak_OnAttackerFn>(r.Addr(AobId::BurstBreak_OnAttacker_23693A0));
    fn_get_enemy_list           = reinterpret_cast<ActorRoot_GetEnemyListFn>(r.Addr(AobId::ActorRoot_GetEnemyList));
    fn_enemy_iter_begin         = reinterpret_cast<EnemyIter_BeginFn>(r.Addr(AobId::EnemyIter_Begin));
    fn_enemy_iter_next          = reinterpret_cast<EnemyIter_NextFn>(r.addr_enemy_iter_next);

    fn_hit_result_resolve_owner = reinterpret_cast<HitResult_ResolveOwnerFn>(r.Addr(AobId::HitResult_ResolveOwner_325F4C));
    fn_hit_info_ctor            = reinterpret_cast<HitInfo_CtorFn>(r.Addr(AobId::HitInfo_Ctor_2B42B4));
    fn_build_hit_result         = reinterpret_cast<BuildHitResultFn>(r.Addr(AobId::BuildHitResult_2B4A3C));
    fn_submit_hit               = reinterpret_cast<SubmitHitFn>(r.Addr(AobId::SubmitHit_7897B0));
    fn_hit_info_dtor            = reinterpret_cast<HitInfo_DtorFn>(r.Addr(AobId::HitInfo_Dtor_2B8504));
    fn_get_common_attack_data   = reinterpret_cast<GetCommonAttackDataByIdFn>(r.Addr(AobId::GetCommonAttackDataById_5CA188));
}

namespace {

constexpr float    kRadToDeg             = 57.29577951308232f;
constexpr float    kBruteConeRangeCm     = 450.0f;
constexpr float    kBrutePointBlankCm    = 200.0f;
constexpr float    kBruteMinForwardDot   = 0.25f;
constexpr uint32_t kBurstCounterSeId     = 0x0B356E6Bu;

// v4.1 Bug 1A [CRITICAL USE-AFTER-RETURN FIX]:
// BuildHitResult_2B4A3C stores the raw AttackData* pointer inside g_HitManager's deferred queue
// AND caches it permanently at [enemy_fsm + 0x7E8]. Therefore AttackData MUST live in persistent
// static aligned storage — NEVER on the local stack!
alignas(16) uint8_t g_burst_retal_attack_data[0xC0]{};
std::atomic<bool>   g_burst_retal_inited{false};
std::atomic<bool>   g_burst_retal_has_tmpl{false};

void SehInitPersistentBurstAttackData(const BurstCounterApi* api) noexcept {
    const bool already = g_burst_retal_inited.load(std::memory_order_acquire);
    const bool has_tmpl = g_burst_retal_has_tmpl.load(std::memory_order_acquire);
    if (already && (has_tmpl || !api || !api->fn_get_common_attack_data)) {
        return;
    }
    __try {
        alignas(16) uint8_t tmp[0xC0]{};
        bool loaded_tmpl = false;
        if (api && api->fn_get_common_attack_data) {
            const void* src = api->fn_get_common_attack_data(kCommonAttackIdBurstTemplate);
            if (src) {
                std::memcpy(tmp, src, sizeof(tmp));
                loaded_tmpl = true;
            }
        }
        // Sanitize ALL dangerous flags & hitstop fields (V41_BUG_RE_SPEC.json Bug 1A):
        *reinterpret_cast<uint64_t*>(tmp + 0x00u) &= ~0x80000ULL;
        *reinterpret_cast<uint16_t*>(tmp + 0x10u)  = 80u;
        *reinterpret_cast<uint16_t*>(tmp + 0x12u)  = 55u;
        *reinterpret_cast<uint16_t*>(tmp + 0x14u)  = static_cast<uint16_t>(kBurstBreakHitReactionGround);
        *reinterpret_cast<uint16_t*>(tmp + 0x18u)  = static_cast<uint16_t>(kBurstBreakHitReactionGround);
        *reinterpret_cast<uint16_t*>(tmp + 0x1Eu)  = 230u;
        *reinterpret_cast<uint16_t*>(tmp + 0x4Cu)  = 0u; // NEVER grab!
        *reinterpret_cast<uint16_t*>(tmp + 0x52u)  = 0u; // clear special param
        *reinterpret_cast<uint16_t*>(tmp + 0x5Cu)  = static_cast<uint16_t>(kBurstBreakHitReactionGround);
        *reinterpret_cast<uint16_t*>(tmp + 0x5Eu)  = static_cast<uint16_t>(kBurstBreakHitReactionGround);
        *reinterpret_cast<int16_t*>(tmp + 0x74u)   = 6;  // crisp 6f hitstop (NEVER garbage!)
        *reinterpret_cast<int16_t*>(tmp + 0x8Au)   = -1;
        *reinterpret_cast<int16_t*>(tmp + 0xA6u)   = -1;
        *reinterpret_cast<int16_t*>(tmp + 0xA8u)   = -1;
        *reinterpret_cast<int16_t*>(tmp + 0xAAu)   = -1;
        std::memcpy(g_burst_retal_attack_data, tmp, sizeof(tmp));
        if (loaded_tmpl) {
            g_burst_retal_has_tmpl.store(true, std::memory_order_release);
        }
        g_burst_retal_inited.store(true, std::memory_order_release);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Pure-C SEH helpers (zero C++ destructors inside __try!)

void* SehGetActionFsm(void* character) noexcept {
    __try {
        if (!character) {
            return nullptr;
        }
        const auto* ch = static_cast<const uint8_t*>(character);
        if (((*ch) & 0x0Fu) != 0u) {
            return nullptr;
        }
        const auto* logic = *reinterpret_cast<const uint8_t* const*>(ch + 0x3B0u);
        if (!logic) {
            return nullptr;
        }
        return *reinterpret_cast<void* const*>(logic + 0x08u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehForcePlayerAction(
    const MorphEngineApi* morph_api,
    void*                 player_actor,
    uint32_t              action_code,
    float                 start_frame) noexcept {
    if (!morph_api || !player_actor) {
        return false;
    }
    return ActionArbiter::ForceChangeAction(
        *morph_api, player_actor, action_code, 0u, start_frame, ActionCaller::BurstCounter);
}

bool SehIsActorInRedBurst(const BurstCounterApi* api, void* character) noexcept {
    __try {
        if (!character) {
            return false;
        }
        const auto* ch = static_cast<const uint8_t*>(character);
        if (((*ch) & 0x0Fu) != 0u) {
            return false;
        }
        void* logic = *reinterpret_cast<void* const*>(ch + 0x3B0u);
        if (!logic) {
            return false;
        }
        if (api && api->fn_action_fsm_has_flag) {
            if (api->fn_action_fsm_has_flag(logic, kActionStateRedBurst)) {
                return true;
            }
        }
        if (api && api->fn_test_action_state) {
            return api->fn_test_action_state(logic, kActionStateRedBurst);
        }
        const auto* fsm = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(logic) + 0x08u);
        if (!fsm) {
            return false;
        }
        const uint32_t flags = *reinterpret_cast<const uint32_t*>(fsm + 0x1060u);
        return (flags & kActionFsmRedBurstBitMask) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadPos(void* character, Vec4* out) noexcept {
    __try {
        if (!character || !out) {
            return false;
        }
        std::memcpy(out, static_cast<const uint8_t*>(character) + 0x110u, sizeof(Vec4));
        return std::isfinite(out->x) && std::isfinite(out->y) && std::isfinite(out->z);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehGetYawRad(const MorphEngineApi* api, void* character, float* out_rad) noexcept {
    __try {
        if (!api || !api->fn_char_get_yaw_rad || !character || !out_rad) {
            return false;
        }
        const float y = api->fn_char_get_yaw_rad(character);
        if (!std::isfinite(y)) {
            return false;
        }
        *out_rad = y;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehSetPosAndYaw(const MorphEngineApi* api, void* character, const Vec4* pos, bool set_yaw, float yaw_deg) noexcept {
    if (!api || !character) {
        return;
    }
    (void)ActionArbiter::SetCharPosAndYaw(
        *api, character, pos, true, set_yaw, yaw_deg, ActionCaller::BurstCounter);
}

void SehPlayBurstQuake(const MorphEngineApi* api, uint32_t quake_id, const Vec4* pos, float scale) noexcept {
    __try {
        if (!api || !api->fn_camera_quake || !pos || scale <= 0.0f) {
            return;
        }
        alignas(16) Vec4 aligned = *pos;
        aligned.w = 1.0f;
        api->fn_camera_quake(quake_id, &aligned, scale);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlayBurstSe(const MorphEngineApi* api, uint32_t se_id) noexcept {
    __try {
        if (!api || !api->fn_sound_play_se2d || se_id == 0u) {
            return;
        }
        (void)api->fn_sound_play_se2d(se_id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct ExtractedHitResultActors {
    void* attacker        = nullptr;
    void* defender        = nullptr;
    bool  is_red_burst_hi = false;
    bool  ok              = false;
};

bool SehExtractHitResultActors(
    uintptr_t              hit_result_addr,
    const BurstCounterApi* api,
    ExtractedHitResultActors* out) noexcept {
    __try {
        if (hit_result_addr == 0u || !out) {
            return false;
        }
        const auto* hr = reinterpret_cast<const uint8_t*>(hit_result_addr);

        void* def = nullptr;
        const auto* raw_def = *reinterpret_cast<const uint8_t* const*>(hr + 0x1C8u);
        if (raw_def && (((*raw_def) & 0x0Fu) == 0u)) {
            def = const_cast<uint8_t*>(raw_def);
        }

        void* atk = nullptr;
        void* raw_atk = *reinterpret_cast<void* const*>(hr + 0x198u);
        if (raw_atk) {
            if (api && api->fn_hit_result_resolve_owner) {
                void* resolved = api->fn_hit_result_resolve_owner(raw_atk);
                if (resolved && (((*static_cast<const uint8_t*>(resolved)) & 0x0Fu) == 0u)) {
                    atk = resolved;
                }
            }
            if (!atk) {
                const auto* raw_bytes = static_cast<const uint8_t*>(raw_atk);
                const uint8_t tag = (*raw_bytes) & 0x0Fu;
                if (tag == 0u) {
                    atk = raw_atk;
                } else if (tag == 4u) {
                    const auto* shot_owner = *reinterpret_cast<const uint8_t* const*>(raw_bytes + 0x260u);
                    if (shot_owner && (((*shot_owner) & 0x0Fu) == 0u)) {
                        atk = const_cast<uint8_t*>(shot_owner);
                    }
                }
            }
        }

        const uint32_t hit_flags = *reinterpret_cast<const uint32_t*>(hr + 0x13Cu);
        out->attacker        = atk;
        out->defender        = def;
        out->is_red_burst_hi = (hit_flags & kHitResultRedBurstBitMask) != 0u;
        out->ok              = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SehScanRedBurstEnemy(
    const BurstCounterApi* api,
    void*                  player_actor,
    float                  player_yaw_rad,
    float                  max_range_cm,
    float                  min_forward_dot,
    bool*                  out_any_red_seen = nullptr) noexcept {
    __try {
        if (out_any_red_seen) {
            *out_any_red_seen = false;
        }
        if (!api || !player_actor || !api->p_g_actor_root ||
            !api->fn_get_enemy_list || !api->fn_enemy_iter_begin || !api->fn_enemy_iter_next) {
            return nullptr;
        }
        void* actor_root = *api->p_g_actor_root;
        if (!actor_root) {
            return nullptr;
        }
        Vec4 player_pos{};
        if (!SehReadPos(player_actor, &player_pos)) {
            return nullptr;
        }

        const float fwd_x = std::sin(player_yaw_rad);
        const float fwd_z = std::cos(player_yaw_rad);
        const float max_range_sq = max_range_cm * max_range_cm;
        const float pb_sq = kBrutePointBlankCm * kBrutePointBlankCm;

        // v4.1 Bug 1B: ActorRoot_GetEnemyList_39753C writes 24 bytes (begin, end, cap) -> MUST be void*[3]!
        void* range[3]{nullptr, nullptr, nullptr};
        (void)api->fn_get_enemy_list(actor_root, range);

        uint8_t iter[32]{};
        api->fn_enemy_iter_begin(iter, range[0], range[1]);

        void* best_enemy = nullptr;
        float best_dist_sq = max_range_sq + 1.0f;

        for (int guard = 0; guard < 256; ++guard) {
            void* node = *reinterpret_cast<void* const*>(iter);
            if (!node) {
                break;
            }
            auto* enemy = static_cast<uint8_t*>(node) - 0xE0u;
            if (enemy != player_actor && (((*enemy) & 0x0Fu) == 0u)) {
                if (SehIsActorInRedBurst(api, enemy)) {
                    if (out_any_red_seen) {
                        *out_any_red_seen = true;
                    }
                    Vec4 epos{};
                    if (SehReadPos(enemy, &epos)) {
                        const float dx = epos.x - player_pos.x;
                        const float dy = epos.y - player_pos.y;
                        const float dz = epos.z - player_pos.z;
                        const float dsq = dx * dx + dy * dy + dz * dz;
                        if (dsq <= max_range_sq && dsq < best_dist_sq) {
                            const float hlen = std::sqrt(dx * dx + dz * dz);
                            const float dot = (hlen > 1.0f) ? ((dx * fwd_x + dz * fwd_z) / hlen) : 1.0f;
                            if (dsq <= pb_sq || dot >= min_forward_dot) {
                                best_dist_sq = dsq;
                                best_enemy = enemy;
                            }
                        }
                    }
                }
            }
            api->fn_enemy_iter_next(iter);
        }
        return best_enemy;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// Wave 7 (verified at Nioh3.exe 0x005B4E16): AttackCollMgr* lives at enemy+0xC0, active hitbox count at +0x10.
bool SehEnemyHasActiveAttackHitbox(void* enemy_actor) noexcept {
    __try {
        if (!enemy_actor) {
            return false;
        }
        const auto* coll_mgr = *reinterpret_cast<const uint8_t* const*>(
            static_cast<const uint8_t*>(enemy_actor) + 0xC0u);
        if (!coll_mgr) {
            return false;
        }
        return *reinterpret_cast<const uint64_t*>(coll_mgr + 0x10u) > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Wave 7: Scans g_actorRoot for nearest Red Burst enemy along [seg_start -> seg_end]:
//   - Feral (is_feral=true): (has_active_hb && seg_dist <= 300cm) || (seg_dist <= 200cm)
//   - Phantom (is_feral=false): STRICTLY has_active_hb && dist_to_player <= 320cm (never fires during early windup!)
void* SehScanRedBurstForFeralOrPhantom(
    const BurstCounterApi* api,
    void*                  player_actor,
    const Vec4&            seg_start,
    const Vec4&            seg_end,
    bool                   is_feral,
    bool*                  out_any_red,
    bool*                  out_any_active_hb) noexcept {
    __try {
        if (out_any_red)       *out_any_red       = false;
        if (out_any_active_hb) *out_any_active_hb = false;
        if (!api || !player_actor || !api->p_g_actor_root ||
            !api->fn_get_enemy_list || !api->fn_enemy_iter_begin || !api->fn_enemy_iter_next) {
            return nullptr;
        }
        void* actor_root = *api->p_g_actor_root;
        if (!actor_root) {
            return nullptr;
        }

        const float sx = seg_end.x - seg_start.x;
        const float sz = seg_end.z - seg_start.z;
        const float seg_len_sq = sx * sx + sz * sz;

        void* range[3]{nullptr, nullptr, nullptr};
        (void)api->fn_get_enemy_list(actor_root, range);

        uint8_t iter[32]{};
        api->fn_enemy_iter_begin(iter, range[0], range[1]);

        void* best_enemy = nullptr;
        float best_dist  = 1e9f;

        for (int guard = 0; guard < 256; ++guard) {
            void* node = *reinterpret_cast<void* const*>(iter);
            if (!node) {
                break;
            }
            auto* enemy = static_cast<uint8_t*>(node) - 0xE0u;
            if (enemy != player_actor && (((*enemy) & 0x0Fu) == 0u)) {
                if (SehIsActorInRedBurst(api, enemy)) {
                    if (out_any_red) {
                        *out_any_red = true;
                    }
                    Vec4 epos{};
                    if (SehReadPos(enemy, &epos)) {
                        const float dy = std::fabs(epos.y - seg_end.y);
                        if (dy <= 240.0f) {
                            float t = 1.0f;
                            if (seg_len_sq > 1e-4f) {
                                t = ((epos.x - seg_start.x) * sx + (epos.z - seg_start.z) * sz) / seg_len_sq;
                                if (t < 0.0f) t = 0.0f;
                                if (t > 1.0f) t = 1.0f;
                            }
                            const float cx = seg_start.x + t * sx;
                            const float cz = seg_start.z + t * sz;
                            const float seg_dist = std::hypot(epos.x - cx, epos.z - cz);
                            const bool has_active_hb = SehEnemyHasActiveAttackHitbox(enemy);
                            if (has_active_hb && out_any_active_hb) {
                                *out_any_active_hb = true;
                            }
                            const bool qualifies = is_feral
                                ? ((has_active_hb && seg_dist <= 300.0f) || (seg_dist <= 200.0f))
                                : (has_active_hb && seg_dist <= 320.0f);
                            if (qualifies && seg_dist < best_dist) {
                                best_dist  = seg_dist;
                                best_enemy = enemy;
                            }
                        }
                    }
                }
            }
            api->fn_enemy_iter_next(iter);
        }
        return best_enemy;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehIsEnemyActorStillLive(
    const BurstCounterApi* api,
    const MorphEngineApi*  morph_api,
    void*                  target_actor) noexcept {
    __try {
        if (!target_actor) {
            return false;
        }
        const auto* tgt = static_cast<const uint8_t*>(target_actor);
        if (((*tgt) & 0x0Fu) != 0u) {
            return false;
        }
        if (morph_api && morph_api->fn_char_is_die_or_dying) {
            if (morph_api->fn_char_is_die_or_dying(target_actor)) {
                return false;
            }
        }
        if (api && api->p_g_actor_root && *api->p_g_actor_root &&
            api->fn_get_enemy_list && api->fn_enemy_iter_begin && api->fn_enemy_iter_next) {
            void* actor_root = *api->p_g_actor_root;
            // v4.1 Bug 1B: ActorRoot_GetEnemyList_39753C writes 24 bytes (begin, end, cap) -> MUST be void*[3]!
            void* range[3]{nullptr, nullptr, nullptr};
            (void)api->fn_get_enemy_list(actor_root, range);

            uint8_t iter[32]{};
            api->fn_enemy_iter_begin(iter, range[0], range[1]);

            bool found_live = false;
            for (int guard = 0; guard < 256; ++guard) {
                void* node = *reinterpret_cast<void* const*>(iter);
                if (!node) {
                    break;
                }
                if (static_cast<uint8_t*>(node) - 0xE0u == tgt) {
                    found_live = true;
                    break;
                }
                api->fn_enemy_iter_next(iter);
            }
            if (!found_live) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehInvokeNativeBurstBreak(
    const BurstCounterApi* api,
    void*                  player_actor,
    void*                  enemy_actor,
    bool                   invoke_on_attacker) noexcept {
    __try {
        if (!api || !player_actor || !enemy_actor || !api->fn_burst_break_on_defender) return false;
        void* const enemy_fsm = SehGetActionFsm(enemy_actor);
        if (!enemy_fsm) return false;
        api->fn_burst_break_on_defender(enemy_fsm, player_actor, false);
        if (invoke_on_attacker && api->fn_burst_break_on_attacker) {
            if (void* player_fsm = SehGetActionFsm(player_actor)) {
                api->fn_burst_break_on_attacker(player_fsm, enemy_actor);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Verified v4.1 Freeze-Proof synthetic weapon-scaled Burst Counter retaliation cascade:
// Executed strictly on the NEXT game tick outside HitQueue_Flush, using persistent static AttackData!
bool SehSubmitSyntheticRetaliation(
    const BurstCounterApi* api,
    void*                  player_actor,
    void*                  target_actor) noexcept {
    __try {
        if (!api || !player_actor || !target_actor ||
            !api->fn_hit_info_ctor || !api->fn_build_hit_result ||
            !api->fn_submit_hit || !api->fn_hit_info_dtor) {
            return false;
        }
        if (((*static_cast<const uint8_t*>(target_actor)) & 0x0Fu) != 0u) {
            return false;
        }

        // v4.1 Bug 1D: Check g_HitManager + 0x5910 queue capacity (< 0x32) before enqueuing!
        if (api->p_g_hit_manager != nullptr) {
            const auto* hit_mgr = static_cast<const uint8_t*>(*api->p_g_hit_manager);
            if (hit_mgr != nullptr) {
                const uint32_t queued = *reinterpret_cast<const uint32_t*>(hit_mgr + 0x5910u);
                if (queued >= kHitManagerQueueCapacity) {
                    return false;
                }
            }
        }

        // v4.1 Bug 1A: Initialize persistent static AttackData once & pass its static address (NEVER stack!)
        SehInitPersistentBurstAttackData(api);

        alignas(16) uint8_t hit_info[0x1C0]{};
        (void)api->fn_hit_info_ctor(hit_info);
        api->fn_build_hit_result(hit_info, player_actor, 3, g_burst_retal_attack_data);
        hit_info[0x150u] = 1u; // valid hit flag (v3.0.1.0 +4 shift from 0x14C)
        *reinterpret_cast<uint32_t*>(hit_info + 0x13Cu) |= kHitInfoUnparryableCounterBitMask;
        std::memcpy(hit_info + 0xA0u, static_cast<const uint8_t*>(target_actor) + 0x110u, 16u);
        const bool submitted = api->fn_submit_hit(hit_info, target_actor, nullptr);
        api->fn_hit_info_dtor(hit_info);
        return submitted;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehIsHitResultValid14C(uintptr_t hit_result_addr) noexcept {
    __try {
        if (hit_result_addr == 0u) {
            return false;
        }
        return *reinterpret_cast<const uint8_t*>(hit_result_addr + 0x150u) != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}


// Wave 5 a01[282] binds 7 distinct Burst Counter action / motion pairs (incl. Phantom 4-state FSM).
// Do not treat an action code reused by an unrelated motion as our cast.
constexpr uint32_t BurstMotion(uint32_t action) noexcept {
    switch (action) {
        case kActionBruteMaul:        return 99700u;
        case kActionFeralDash:        return 25010u;
        case kActionFeralCounterHit:  return 25011u;
        case kActionPhantomGuard:     return 25020u;
        case kActionPhantomShockwave: return 8140u;
        case kActBurstPhantomHold:    return 25021u;
        case kActBurstPhantomRelease: return 8144u;
        default:                      return 0u;
    }
}

constexpr bool IsPhantomNeutralIdle(uint16_t code) noexcept {
    return code == 0x0000u || code == 0x07D0u || code == 0x05DCu;
}

constexpr uint32_t BurstEntry(BurstForm form) noexcept {
    switch (form) {
        case BurstForm::Brute:   return kActionBruteMaul;
        case BurstForm::Feral:   return kActionFeralDash;
        case BurstForm::Phantom: return kActionPhantomGuard;
        default:                 return 0u;
    }
}

// Reuse the original Brute transition grace measured in real 60 Hz frames.
constexpr float kTransitionGrace = 3.0f;

struct BurstSample {
    uint16_t code{};
    uint32_t motion{};
    float frame{};
    bool has_code{};
    bool has_frame{};

    bool Matches(uint32_t action) const noexcept {
        return has_code && code == action && motion != 0u && motion == BurstMotion(action);
    }

    bool Confirms(uint32_t action, bool use_animation, float prior, bool require_rewind,
                  float waited60 = 0.0f) const noexcept {
        if (!Matches(action)) return false;
        if (!use_animation) return !require_rewind;
        if (!has_frame) return false;
        // A newly published action can be paired with a still advancing
        // old clock. Bound the very first sample by the entry speeds in
        // the RC2 action table and the existing grace. A late host tick
        // may legitimately cover more than one whole grace period.
        const float initial_speed = action == kActionBruteMaul ? 2.0f :
                                    action == kActionFeralDash ? 1.5f :
                                    action == kActionFeralCounterHit ? 1.15f : 1.0f;
        if (frame > initial_speed * std::max(waited60, kTransitionGrace)) return false;
        if (prior <= 0.0f) return !require_rewind;
        // An identical sample is ambiguous. A same-motion recast must rewind.
        return require_rewind ? frame < prior : frame != prior;
    }
};

bool SehReadPlayerActionCodeForBurst(void* player_actor, uint16_t* out_code, uint32_t* motion) noexcept {
    __try {
        if (!player_actor || !out_code) {
            return false;
        }
        const auto* logic = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x3B0u);
        const auto* fsm   = logic ? *reinterpret_cast<const uint8_t* const*>(logic + 0x08u) : nullptr;
        const auto* aobj  = fsm ? *reinterpret_cast<const uint8_t* const*>(fsm + 0xE8u) : nullptr;
        const auto* sec1  = aobj ? *reinterpret_cast<const uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (!sec1) {
            return false;
        }
        *out_code = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
        if (BurstMotion(*out_code) != 0u) {
            *motion = *reinterpret_cast<const uint32_t*>(sec1 + 0x20u);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadPlayerAnimFrameForBurst(const MorphEngineApi* morph_api, void* player_actor, float* out_frame) noexcept {
    __try {
        if (!morph_api || !morph_api->fn_motion_get_frame || !player_actor || !out_frame) {
            return false;
        }
        auto* anim_comp = *reinterpret_cast<uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x40u);
        if (!anim_comp) {
            return false;
        }
        const float f = morph_api->fn_motion_get_frame(anim_comp, 0u, 0u);
        if (!std::isfinite(f) || f < 0.0f || f > 10000.0f) {
            return false;
        }
        *out_frame = f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}


BurstSample ReadBurstSample(const MorphEngineApi& api, void* player, bool include_previous = false) noexcept {
    BurstSample sample{};
    sample.has_code = SehReadPlayerActionCodeForBurst(player, &sample.code, &sample.motion);
    if ((include_previous || sample.Matches(sample.code)) && api.fn_motion_get_frame) {
        sample.has_frame = SehReadPlayerAnimFrameForBurst(&api, player, &sample.frame);
    }
    return sample;
}

// The P2 gateway can expose the remapped physical key. Unextended 4.1.1
// snapshots retain their existing logical-B fallback.
template<class Snapshot>
bool IsBurstHeld(const Snapshot& raw) noexcept {
    if constexpr (requires { raw.burst_held_valid; raw.burst_held; }) {
        if (raw.burst_held_valid) return raw.burst_held;
    }
    return HasInputBit(raw.held, kInputCodeB);
}

bool ValidBurstGauge(const ReiryokuSnapshot& s) noexcept {
    return s.valid && std::isfinite(s.current) && std::isfinite(s.max) &&
           s.current >= 0.0f && s.max > 0.0f;
}

template<class Snapshot>
bool SameBurstGauge(const Snapshot& a, const Snapshot& b) noexcept {
    if (!ValidBurstGauge(a) || !ValidBurstGauge(b) || a.max != b.max) return false;
    if constexpr (requires { a.source.SameAs(b.source); }) {
        return a.source.SameAs(b.source);
    } else {
        // Base P1 exposes current/max only. Same actor was checked by TickFrame.
        return true;
    }
}

} // namespace

void BurstCounterController::Configure(const PluginConfig& cfg, BurstLogFn log_fn) noexcept {
    cfg_    = cfg;
    log_fn_ = log_fn;
}

void BurstCounterController::Reset() noexcept {
    playback_ = {};
    phase_.store(BurstCounterPhase::Idle, std::memory_order_release);
    active_player_.store(nullptr, std::memory_order_release);
    pending_retaliation_target_.store(nullptr, std::memory_order_release);
    retaliation_promoted_target_.store(nullptr, std::memory_order_release);
    cached_dr_mult_.store(1.0f, std::memory_order_release);
    cached_super_armor_.store(false, std::memory_order_release);
    cached_grab_immune_.store(false, std::memory_order_release);
    cached_promotion_active_.store(false, std::memory_order_release);
    counter_triggered_this_cast_.store(false, std::memory_order_release);
    native_melee_promoted_target_.store(nullptr, std::memory_order_release);
    elapsed_frames_          = 0u;
    frame_accum_             = 0.0f;
    hold_frames_             = 0u;
    release_frames_          = 0u;
    success_frames_          = 0u;
    flash_timer_             = 0.0f;
    pending_gauge_           = {};
    pending_cost_            = 0.0f;
    awaiting_follow_up_      = nullptr;
    pending_retal_source_    = nullptr;
    awaiting_frames_         = 0.0f;
    prior_motion_frame_      = -1.0f;
    trace_                   = {};
    stalled_frames_          = 0.0f;
    last_anim_frame_         = 0.0f;
    require_rewind_          = false;
    use_animation_           = false;
    feral_counter_open_      = false;
    brute_can_cancel_        = false;
    brute_armor_active_      = true;
    brute_swing_vfx_fired_   = false;
    phantom_saw_phys_hold_   = false;
    phantom_jitter_miss_     = 0u;
    feral_trail_stage_       = 0u;
    phantom_hold_vfx_timer_  = 0u;
    active_vfx_handles_.fill(0u);
    active_vfx_count_        = 0u;
    phantom_hold_vfx_handle_ = 0u;
    feral_dash_origin_[0]    = 0.0f;
    feral_dash_origin_[1]    = 0.0f;
    feral_dash_origin_[2]    = 0.0f;
    feral_dash_origin_[3]    = 1.0f;
    last_forced_action_code_ = 0u;
    last_forced_start_frame_ = 0.0f;
    cast_canhit_on_player_.store(0u, std::memory_order_relaxed);
    cast_canhit_red_.store(0u, std::memory_order_relaxed);
    cast_scan_ticks_.store(0u, std::memory_order_relaxed);
    cast_scan_red_any_.store(0u, std::memory_order_relaxed);
    cast_hitboxes_spawned_.store(0u, std::memory_order_relaxed);
    brute_lunge_yaw_rad_ = 0.0f;
}

void BurstCounterController::LogEvent(const char* fmt, ...) noexcept {
    if (!log_fn_) {
        return;
    }
    char buf[384];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n > 0) {
        log_fn_(buf);
    }
}

void BurstCounterController::RecordActiveVfxHandle(uint32_t handle) noexcept {
    if (handle == 0u) {
        return;
    }
    if (active_vfx_count_ < active_vfx_handles_.size()) {
        active_vfx_handles_[active_vfx_count_++] = handle;
    }
}

void BurstCounterController::StopAllActiveVfx(const MorphEngineApi& api, float fade_frames) noexcept {
    for (uint8_t i = 0u; i < active_vfx_count_; ++i) {
        if (active_vfx_handles_[i] != 0u) {
            (void)ProxyMorphController::StopGlobalRawEffect(api, active_vfx_handles_[i], fade_frames);
            active_vfx_handles_[i] = 0u;
        }
    }
    active_vfx_count_ = 0u;
    if (phantom_hold_vfx_handle_ != 0u) {
        (void)ProxyMorphController::StopGlobalRawEffect(api, phantom_hold_vfx_handle_, fade_frames);
        phantom_hold_vfx_handle_ = 0u;
    }
}

void BurstCounterController::TracePhase(const char* event, void* actor, uint32_t code,
                                        uint32_t motion, float frame) noexcept {
    if (!cfg_.enable_debug_log || !log_fn_) return;
    alignas(16) Vec4 pos{};
    const bool relative = trace_.have_origin && SehReadPos(actor, &pos);
    const float dx = relative ? pos.x - trace_.x : 0.0f;
    const float dz = relative ? pos.z - trace_.z : 0.0f;
    const float s = std::sin(trace_.yaw);
    const float c = std::cos(trace_.yaw);
    LogEvent("[BURST PHASE] event=%s form=%s phase=%u age60=%.3f action=0x%04X motion=%u "
             "anim=%.3f promotion=%u armor=%u dr=%.3f stick=%d,%d relative=%u forward=%.3f right=%.3f cast=%llu vfx_enabled=%u",
             event, BurstFormToString(cast_form_), static_cast<unsigned>(Phase()), trace_.age60,
             code, motion, frame, IsBurstPromotionActive() ? 1u : 0u,
             HasActiveSuperArmor(actor) ? 1u : 0u, GetIncomingDamageMultiplier(actor),
             requested_stick_x_, requested_stick_y_, relative ? 1u : 0u, dx * s + dz * c, dx * c - dz * s,
             static_cast<unsigned long long>(TotalCasts()), cfg_.enable_morph_vfx ? 1u : 0u);
}

void BurstCounterController::TraceMotionSample(uint32_t action, float frame) noexcept {
    if (!cfg_.enable_debug_log || !log_fn_) return;
    auto& t = trace_;
    const bool first = t.observed_action != action;
    const float previous = first ? -1.0f : t.high_frame;
    auto record = [&](const char* event) noexcept {
        LogEvent("[BURST MOTION] cast=%llu form=%s action=0x%04X motion=%u event=%s "
                 "age60=%.3f request60=%.3f previous=%.3f anim=%.3f max_step=%.3f max_interval60=%.3f",
                 static_cast<unsigned long long>(TotalCasts()), BurstFormToString(cast_form_),
                 action, BurstMotion(action), event, t.age60, t.age60 - t.requested60,
                 previous, frame, t.max_step, t.max_interval60);
    };
    if (first) {
        t.observed_action = action;
        t.advanced_at60 = t.age60;
        t.high_frame = frame;
        t.max_step = t.max_interval60 = 0.0f;
        t.advanced = t.window_seen = false;
        record("observed");
    } else if (frame > previous) {
        t.max_step = std::max(t.max_step, frame - previous);
        t.max_interval60 = std::max(t.max_interval60, t.age60 - t.advanced_at60);
        t.advanced_at60 = t.age60;
        t.high_frame = frame;
        if (!t.advanced) {
            t.advanced = true;
            record("first_advance");
        }
    }
    // Wave 3 A01[282] hitbox ranges, for diagnostics only. Neither passing nor
    // missing the configured frames proves contact, damage or a visual effect.
    if (t.window_seen) return;
    float start, end;
    switch (action) {
        case kActionBruteMaul:        start = 18.0f; end = 40.0f; break;
        case kActionFeralCounterHit:  start =  8.0f; end = 26.0f; break;
        case kActionPhantomShockwave: start =  6.0f; end = 22.0f; break;
        default: return;
    }
    if (frame >= start) {
        t.window_seen = true;
        record(frame < end ? "window_sample" : "window_skipped");
    }
}

void BurstCounterController::RefreshDefenseAtomics() noexcept {
    const auto ph = phase_.load(std::memory_order_acquire);
    float dr      = 1.0f;
    bool  sa      = false;
    bool  grab    = false;
    bool  promo   = false;

    switch (ph) {
        case BurstCounterPhase::BruteStartup:
            dr    = cfg_.burst_counter_brute_dr;
            sa    = true;
            promo = false;
            break;
        case BurstCounterPhase::BruteActive:
            dr    = cfg_.burst_counter_brute_dr;
            sa    = true;
            promo = true;
            break;
        case BurstCounterPhase::BruteRecovery:
            dr    = brute_armor_active_ ? cfg_.burst_counter_brute_dr : 1.0f;
            sa    = brute_armor_active_;
            promo = false;
            break;
        case BurstCounterPhase::FeralDash:
            dr    = 0.0f;
            sa    = true;
            grab  = true;
            promo = feral_counter_open_;
            break;
        case BurstCounterPhase::FeralRecovery:
            dr    = 1.0f;
            sa    = false;
            grab  = false;
            promo = false;
            break;
        case BurstCounterPhase::PhantomParry:
            dr    = 0.0f;
            sa    = true;
            grab  = true;
            promo = true;
            break;
        case BurstCounterPhase::PhantomGuard:
            dr    = 0.0f;
            sa    = true;
            grab  = true;
            promo = true;
            break;
        case BurstCounterPhase::PhantomHold:
            dr    = 0.0f;
            sa    = true;
            grab  = true;
            promo = true;
            break;
        case BurstCounterPhase::PhantomRelease:
            dr    = 1.0f;
            sa    = false;
            grab  = false;
            promo = false;
            break;
        case BurstCounterPhase::CounterSuccess:
            dr    = 0.0f;
            sa    = true;
            grab  = true;
            promo = (success_frames_ <= kBurstPromotionGraceFrames);
            break;
        case BurstCounterPhase::Idle:
        default:
            break;
    }

    cached_dr_mult_.store(dr, std::memory_order_release);
    cached_super_armor_.store(sa, std::memory_order_release);
    cached_grab_immune_.store(grab, std::memory_order_release);
    cached_promotion_active_.store(promo, std::memory_order_release);
}

bool BurstCounterController::TryTriggerBurstCounter(
    const BurstCounterApi& api,
    const MorphEngineApi&  morph_api,
    ProxyMorphController&  morph_ctrl,
    const InputAimGateway& input_gw,
    void*                  player_actor) noexcept {
    if (!cfg_.enable_burst_counter || !player_actor) return false;
    const auto phase = Phase();
    if (phase != BurstCounterPhase::Idle &&
        !(phase == BurstCounterPhase::BruteRecovery && brute_can_cancel_) &&
        phase != BurstCounterPhase::FeralRecovery && phase != BurstCounterPhase::PhantomRelease) {
        return false;
    }
    const BurstForm form = ActiveForm();
    const uint32_t action = BurstEntry(form);
    if (!action || !morph_api.fn_fsm_force_change_action || !SehGetActionFsm(player_actor) ||
        ProxyMorphController::IsPlayerBeingGrabbed(morph_api, player_actor)) {
        LogEvent("[BURST DENY] form=%s action unavailable or player grabbed", BurstFormToString(form));
        return false;
    }

    // Decision #1: Unified 10x native Reiryoku alignment when YokaiMatchNativeCost=1
    // (Burst 15 -> 150.0f internal when enabled; legacy 75.0f when disabled).
    const float cost = ComputeFixedReiryokuCostInternal(
        cfg_.burst_cost_int, cfg_.reiryoku_cost_scale, cfg_.yokai_match_native_cost);
    const auto gauge = SummonReiryokuManager::ReadReiryoku(morph_api.summon, player_actor);
    if (!std::isfinite(cost) || cost < 0.f || !ValidBurstGauge(gauge) ||
        (cost > 0.f && !morph_api.summon.fn_sub_reiryoku) || gauge.current < cost) {
        LogEvent("[BURST DENY] form=%s unavailable gauge/current=%.4f cost=%.4f",
                 BurstFormToString(form), gauge.current, cost);
        return false;
    }
    const auto raw = input_gw.GetRawSnapshot();
    if (morph_ctrl.IsMorphActive()) {
        (void)morph_ctrl.ExitMorphForImmediateCancel(morph_api, MorphCancelKind::Burst);
    } else {
        (void)ProxyMorphController::CancelActionWithNativeKiPulse(
            morph_api, player_actor, /*force_neutral_idle=*/false);
    }
    ProxyMorphController::ClearPendingVanillaItemAndSummon(morph_api, player_actor);

    // Native dispatch returns void. A successful call can still leave the
    // old action playing. Reserve this one input and wait for confirmation.
    const auto before = ReadBurstSample(morph_api, player_actor, /*include_previous=*/true);
    MotionTrace origin{};
    if (cfg_.enable_debug_log && log_fn_) {
        alignas(16) Vec4 pos{};
        origin.have_origin = SehReadPos(player_actor, &pos) &&
                             SehGetYawRad(&morph_api, player_actor, &origin.yaw);
        origin.x = pos.x;
        origin.z = pos.z;
    }
    if (!SehForcePlayerAction(&morph_api, player_actor, action, 0.0f)) {
        LogEvent("[BURST DENY] action=0x%04X dispatch rejected", action);
        return false;
    }
    StopAllActiveVfx(morph_api, 0.0f);
    Reset();
    trace_ = origin;
    pending_gauge_ = gauge;
    pending_cost_ = cost;
    active_player_.store(player_actor, std::memory_order_release);
    cast_form_.store(form, std::memory_order_release);
    last_forced_action_code_ = action;
    requested_cam_x_       = raw.lstick_cam_x;
    requested_cam_y_       = raw.lstick_cam_y;
    requested_stick_angle_ = raw.lstick_angle;
    requested_stick_x_     = raw.lstick_raw_x;
    requested_stick_y_     = raw.lstick_raw_y;
    const auto after = ReadBurstSample(morph_api, player_actor);
    use_animation_ = morph_api.fn_motion_get_frame != nullptr;
    require_rewind_ = before.Matches(action);
    prior_motion_frame_ = before.has_frame ? before.frame : -1.0f;
    if (!after.Confirms(action, use_animation_, prior_motion_frame_, require_rewind_)) {
        phase_.store(BurstCounterPhase::AwaitAction, std::memory_order_release);
        LogEvent("[BURST WAIT] form=%s stage=entry expected=0x%04X/%u observed=0x%04X/%u",
                 BurstFormToString(form), action, BurstMotion(action), after.code, after.motion);
        return true;
    }
    (void)api;
    if (!CommitBurstStart(morph_api, player_actor, morph_ctrl.TakeBurstArrivalReceiver(player_actor))) return false;
    TracePhase("start", player_actor, after.code, after.motion, after.has_frame ? after.frame : -1.0f);
    if (after.has_frame) TraceMotionSample(action, after.frame);
    return true;
}

bool BurstCounterController::CommitBurstStart(const MorphEngineApi& morph_api, void* player_actor,
                                               const void* arrival_receiver) noexcept {
    (void)arrival_receiver;
    const BurstForm form = cast_form_.load(std::memory_order_acquire);
    const float cost = pending_cost_;
    const auto before = SummonReiryokuManager::ReadReiryoku(morph_api.summon, player_actor);
    const bool ready = SameBurstGauge(pending_gauge_, before) && before.current >= cost;
    const bool called = ready && SummonReiryokuManager::DeductReiryoku(morph_api.summon, player_actor, cost);
    const auto after = SummonReiryokuManager::ReadReiryoku(morph_api.summon, player_actor);
    const bool comparable = SameBurstGauge(before, after);
    const float delta = comparable ? before.current - after.current : 0.0f;
    const bool confirmed = called && comparable &&
        (cost == 0.f || (delta > 0.f && std::fabs(delta - cost) <= 1e-3f));
    if (cfg_.enable_debug_log || !confirmed) {
        LogEvent("[BURST DEBIT] form=%s cost=%.4f before=%.4f after=%.4f ready=%u called=%u "
                 "comparable=%u delta=%.4f confirmed=%u", BurstFormToString(form), cost,
                 before.current, after.current, ready ? 1u : 0u, called ? 1u : 0u,
                 comparable ? 1u : 0u, delta, confirmed ? 1u : 0u);
    }
    if (!confirmed) {
        // No blind retry or credit. Only cancel our own confirmed motion.
        if (ReadBurstSample(morph_api, player_actor).Matches(last_forced_action_code_) &&
            !ProxyMorphController::IsPlayerBeingGrabbed(morph_api, player_actor)) {
            (void)SehForcePlayerAction(&morph_api, player_actor, 0u, 0.0f);
        }
        LogEvent("[BURST DENY] debit failed form=%s cost=%.1f", BurstFormToString(form), cost);
        StopAllActiveVfx(morph_api, 0.0f);
        Reset();
        return false;
    }

    awaiting_frames_ = 0.0f;
    prior_motion_frame_ = -1.0f;
    flash_timer_ = 0.45f;
    cast_canhit_on_player_.store(0u, std::memory_order_relaxed);
    cast_canhit_red_.store(0u, std::memory_order_relaxed);
    cast_scan_ticks_.store(0u, std::memory_order_relaxed);
    cast_scan_red_any_.store(0u, std::memory_order_relaxed);
    cast_hitboxes_spawned_.store(0u, std::memory_order_relaxed);
    ++total_casts_;

    alignas(16) Vec4 cur_pos{};
    if (SehReadPos(player_actor, &cur_pos)) {
        last_safe_pos_[0]     = cur_pos.x;
        last_safe_pos_[1]     = cur_pos.y;
        last_safe_pos_[2]     = cur_pos.z;
        last_safe_pos_[3]     = 1.0f;
        feral_dash_origin_[0] = cur_pos.x;
        feral_dash_origin_[1] = cur_pos.y;
        feral_dash_origin_[2] = cur_pos.z;
        feral_dash_origin_[3] = 1.0f;
    }

    float cur_yaw_rad = 0.0f;
    (void)SehGetYawRad(&morph_api, player_actor, &cur_yaw_rad);
    brute_lunge_yaw_rad_ = cur_yaw_rad;

    if (cfg_.enable_morph_sfx) {
        SehPlayBurstSe(&morph_api, kBurstCounterSeId);
    }
    if (cfg_.enable_camera_quake && cfg_.camera_quake_scale > 0.0f) {
        const alignas(16) Vec4 qpos{last_safe_pos_[0], last_safe_pos_[1], last_safe_pos_[2], 1.0f};
        SehPlayBurstQuake(&morph_api, kMorphQuakeEnterId, &qpos, 0.55f * cfg_.camera_quake_scale);
    }

    if (form == BurstForm::Brute) {
        // Wave 8 Brute (猛): Compact Fiery Crimson Fist — CastA (0x00111, scale=0.65f) on kBoneRightHand
        brute_armor_active_    = true;
        brute_swing_vfx_fired_ = false;
        if (cfg_.enable_morph_vfx) {
            uint32_t ha = 0u;
            const bool oka = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawBruteCastA, &ha, kBoneRightHand, 0.65f);
            if (oka) RecordActiveVfxHandle(ha);
            if (cfg_.enable_debug_log || oka) {
                LogEvent("[BURST VFX] form=Brute stage=cast cast=%llu dispatched=%u a_ok=%u a_h=0x%X",
                         static_cast<unsigned long long>(TotalCasts()), oka ? 1u : 0u, oka ? 1u : 0u, ha);
            }
        }
        phase_.store(BurstCounterPhase::BruteStartup, std::memory_order_release);
    } else if (form == BurstForm::Feral) {
        // Wave 5/7 Feral (迅): 360° camera-relative world vector from RawPadSnapshot (+0x99C/+0x99E)
        // with lstick_angle (+0x018, < 6.28f) fallback (both use atan2f(world_x, world_z)!).
        const float cx = static_cast<float>(requested_cam_x_);
        const float cz = static_cast<float>(requested_cam_y_);
        const float cmag = std::hypot(cx, cz);
        bool has_stick_dir = false;
        if (cmag > 24.0f) {
            feral_dash_dir_x_ = cx / cmag;
            feral_dash_dir_z_ = cz / cmag;
            has_stick_dir = true;
        } else if (std::isfinite(requested_stick_angle_) && requested_stick_angle_ < 6.28f &&
                   requested_stick_angle_ > -6.28f) {
            feral_dash_dir_x_ = std::sin(requested_stick_angle_);
            feral_dash_dir_z_ = std::cos(requested_stick_angle_);
            has_stick_dir = true;
        } else {
            feral_dash_dir_x_ = std::sin(cur_yaw_rad);
            feral_dash_dir_z_ = std::cos(cur_yaw_rad);
        }
        feral_is_forward_ = true;
        feral_dash_yaw_deg_ = std::atan2(feral_dash_dir_x_, feral_dash_dir_z_) * kRadToDeg;
        if (has_stick_dir) {
            SehSetPosAndYaw(&morph_api, player_actor, nullptr, /*set_yaw=*/true, feral_dash_yaw_deg_);
        }

        feral_counter_open_ = true;
        feral_trail_stage_  = 0u;
        if (cfg_.enable_morph_vfx) {
            uint32_t ha = 0u, hb = 0u;
            const bool oka = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawFeralStartA, &ha, kBoneCenter, 0.55f);
            const bool okb = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawFeralStartB, &hb, kBoneCenter, 0.55f);
            if (oka) RecordActiveVfxHandle(ha);
            if (okb) RecordActiveVfxHandle(hb);
            if (cfg_.enable_debug_log || oka || okb) {
                LogEvent("[BURST VFX] form=Feral stage=start cast=%llu dispatched=%u a_ok=%u a_h=0x%X b_ok=%u b_h=0x%X",
                         static_cast<unsigned long long>(TotalCasts()), (oka || okb) ? 1u : 0u, oka ? 1u : 0u, ha, okb ? 1u : 0u, hb);
            }
        }
        phase_.store(BurstCounterPhase::FeralDash, std::memory_order_release);
    } else {
        // Wave 9 Phantom (幻): Single cohesive deep-violet guard entry (0x10164 Torso 0.75f, zero StartB / zero glints!)
        phantom_hold_vfx_timer_ = 0u;
        if (cfg_.enable_morph_vfx) {
            uint32_t ha = 0u;
            const bool oka = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawPhantomStartA, &ha, kBoneTorso, 0.75f);
            if (oka) RecordActiveVfxHandle(ha);
            if (cfg_.enable_debug_log || oka) {
                LogEvent("[BURST VFX] form=Phantom stage=start cast=%llu dispatched=%u a_ok=%u a_h=0x%X b_ok=0 b_h=0x0",
                         static_cast<unsigned long long>(TotalCasts()), oka ? 1u : 0u, oka ? 1u : 0u, ha);
            }
        }
        phase_.store(BurstCounterPhase::PhantomParry, std::memory_order_release);
    }

    RefreshDefenseAtomics();
    LogEvent("[BURST CAST v4.1] form=%s action=0x%04X motion=%u cost=%.4f phase=%u clock=%s cast=%llu",
             BurstFormToString(form), last_forced_action_code_, BurstMotion(last_forced_action_code_), cost,
             static_cast<unsigned>(Phase()), use_animation_ ? "motion" : "descriptor",
             static_cast<unsigned long long>(TotalCasts()));
    return true;
}

void BurstCounterController::CommitFollowUp(
    const BurstCounterApi& api, const MorphEngineApi& morph_api, void* player, void* target,
    const char* source_tag) noexcept {
    const char* tag = source_tag ? source_tag : pending_retal_source_;
    awaiting_follow_up_ = nullptr;
    pending_retal_source_ = nullptr;
    awaiting_frames_ = 0.0f;
    last_anim_frame_ = 0.0f;
    frame_accum_ = 0.0f;
    const bool feral = cast_form_.load(std::memory_order_acquire) == BurstForm::Feral;
    StopAllActiveVfx(morph_api, 0.0f);
    LogEvent("[BURST RETAL] form=%s stage=followup target=0x%llX action=0x%04X",
             BurstFormToString(cast_form_),
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(target)),
             last_forced_action_code_);
    TriggerNativeBurstBreakSuccess(api, morph_api, player, target,
        tag ? tag : (feral ? "FeralIntercept" : "PhantomIntercept"), /*invoke_submit_hit=*/true);
}

bool BurstCounterController::SubmitSyntheticBurstRetaliation(
    const BurstCounterApi& api,
    void*                  player_actor,
    void*                  target_actor) noexcept {
    const bool ok = SehSubmitSyntheticRetaliation(&api, player_actor, target_actor);
    LogEvent("[BURST RETAL] form=%s stage=synthetic target=0x%llX submitted=%u",
             BurstFormToString(cast_form_),
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(target_actor)),
             ok ? 1u : 0u);
    if (ok) {
        total_synthetic_retaliations_.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void BurstCounterController::TriggerNativeBurstBreakSuccess(
    const BurstCounterApi& api,
    const MorphEngineApi&  morph_api,
    void*                  player_actor,
    void*                  enemy_actor,
    const char*            source_tag,
    bool                   invoke_submit_hit) noexcept {
    if (counter_triggered_this_cast_.exchange(true, std::memory_order_acq_rel)) {
        return; // Strictly one-shot per cast
    }

    retaliation_promoted_target_.store(enemy_actor, std::memory_order_release);
    const bool promoted = native_melee_promoted_target_.load(std::memory_order_acquire) == enemy_actor;
    const bool submitted = invoke_submit_hit && !promoted &&
                           SubmitSyntheticBurstRetaliation(api, player_actor, enemy_actor);
    // A native hit will already award its attacker. Fallback only after
    // invoking a real defender callback, never for a missing/failed path.
    const bool defender = SehInvokeNativeBurstBreak(&api, player_actor, enemy_actor,
                                                    !submitted && !promoted);
    if (!promoted && !submitted && !defender) {
        LogEvent("[BURST RETAL ABORT] form=%s reason=no_dispatch", BurstFormToString(cast_form_));
        StopAllActiveVfx(morph_api, 0.0f);
        Reset();
        return;
    }

    alignas(16) Vec4 ppos{};
    alignas(16) Vec4 epos{};
    if (SehReadPos(player_actor, &ppos) && SehReadPos(enemy_actor, &epos)) {
        const float dx = epos.x - ppos.x;
        const float dz = epos.z - ppos.z;
        if (dx * dx + dz * dz > 1.0f) {
            const float yaw_deg = std::atan2(dx, dz) * kRadToDeg;
            SehSetPosAndYaw(&morph_api, player_actor, nullptr, /*set_yaw=*/true, yaw_deg);
        }
        if (cfg_.enable_camera_quake && cfg_.camera_quake_scale > 0.0f) {
            SehPlayBurstQuake(&morph_api, kMorphQuakeImpactId, &ppos, 1.15f * cfg_.camera_quake_scale);
        }
    }

    // Wave 8: Hard-stop cast/swing/trail/hold VFX immediately (0.0f -> EffectMgr_Stop_3ED520) BEFORE spawning impact VFX!
    StopAllActiveVfx(morph_api, 0.0f);

    if (cfg_.enable_morph_vfx) {
        // Wave 8 Restrained, Crisp Bone-Targeted Counter Success G1E VFX (0x1455-resident, tmg_99k=0, w3&1=0, zero Phantom lightning!):
        const BurstForm sf = cast_form_.load(std::memory_order_acquire);
        uint32_t enemy_id = 0u, player_id = 0u;
        uint32_t player_bone = kBoneTorso;
        float enemy_scale = 1.0f, player_scale = 1.0f;
        if (sf == BurstForm::Brute) {
            enemy_id     = kVfxRawBruteImpactA;
            player_id    = kVfxRawBruteImpactB;
            player_bone  = kBoneRightHand;
            enemy_scale  = 0.85f;
            player_scale = 0.75f;
        } else if (sf == BurstForm::Feral) {
            enemy_id     = kVfxRawFeralImpactA;
            player_id    = kVfxRawFeralImpactB;
            player_bone  = kBoneTorso;
            enemy_scale  = 0.80f;
            player_scale = 0.65f;
        } else {
            enemy_id     = kVfxRawPhantomImpactA;
            player_id    = kVfxRawPhantomImpactB;
            player_bone  = kBoneTorso;
            enemy_scale  = 0.85f;
            player_scale = 0.75f;
        }
        uint32_t eh = 0u, ph_h = 0u;
        const bool eok = ProxyMorphController::SpawnGlobalRawEffect(morph_api, enemy_actor, enemy_id, &eh, kBoneTorso, enemy_scale);
        const bool pok = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, player_id, &ph_h, player_bone, player_scale);
        if (cfg_.enable_debug_log || eok || pok) {
            LogEvent("[BURST VFX] form=%s stage=impact cast=%llu dispatched=%u e_id=0x%X e_ok=%u e_h=0x%X p_id=0x%X p_ok=%u p_h=0x%X",
                     BurstFormToString(sf), static_cast<unsigned long long>(TotalCasts()), (eok || pok) ? 1u : 0u,
                     enemy_id, eok ? 1u : 0u, eh, player_id, pok ? 1u : 0u, ph_h);
        }
    }
    if (cfg_.enable_morph_sfx) {
        SehPlayBurstSe(&morph_api, kBurstCounterSeId);
    }

    success_frames_ = 0u;
    flash_timer_    = 0.70f;
    phase_.store(BurstCounterPhase::CounterSuccess, std::memory_order_release);
    total_successes_.fetch_add(1u, std::memory_order_relaxed);
    RefreshDefenseAtomics();

    LogEvent("[BURST SUCCESS v4.1] form=%s via=%s enemy=0x%llX action=0x%04X native=%u submitted=%u defender_call=%u",
             BurstFormToString(cast_form_), source_tag ? source_tag : "unknown",
             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(enemy_actor)),
             last_forced_action_code_, promoted ? 1u : 0u, submitted ? 1u : 0u, defender ? 1u : 0u);
}

bool BurstCounterController::CheckBruteReplay(
    const MorphEngineApi& api, void* player, float frame) noexcept {
    if (playback_.actor != player) {
        playback_ = {player, frame};
        return false;
    }
    if (playback_.recovered) return false;
    const float previous = playback_.frame;
    playback_.frame = frame;
    if (frame >= previous) {
        playback_.advanced += frame - previous;
        return false;
    }
    // Keep the existing replay threshold independent from the hitbox.
    // Pauses, slow motion and clock jitter alone don't count.
    const bool replay = playback_.advanced >= 12.0f && previous >= 41.0f && frame <= 20.0f;
    if (previous - frame > 1.0f) playback_.advanced = 0.0f;
    if (!replay || ProxyMorphController::IsPlayerBeingGrabbed(api, player)) return false;
    const bool released = SehForcePlayerAction(&api, player, 0u, 0.0f);
    LogEvent("[BRUTE REPLAY] action=0x2980 motion=%u frame=%.1f->%.1f phase=%u neutral=%u",
             BurstMotion(kActionBruteMaul), previous, frame, static_cast<unsigned>(Phase()), released ? 1u : 0u);
    if (!released) return false;
    StopAllActiveVfx(api, 0.0f);
    Reset();
    playback_ = {player, frame, 0.0f, true};
    return true;
}

void BurstCounterController::TickFrame(
    const BurstCounterApi& api,
    const MorphEngineApi&  morph_api,
    const InputAimGateway& input_gw,
    void*                  player_actor,
    float                  delta_frames_60) noexcept {
    if (!std::isfinite(delta_frames_60) || delta_frames_60 <= 0.0f) return;
    // The longest controller timer is the Phantom hold. Saturate time
    // beyond its full lifetime rather than wrapping or inventing a tick.
    const float df = std::min(delta_frames_60, static_cast<float>(kPhantomMaxHoldFrames));
    flash_timer_ = std::max(0.0f, flash_timer_ - df / 60.0f);

    auto ph = Phase();
    if (!cfg_.enable_burst_counter || !player_actor ||
        (ph != BurstCounterPhase::Idle &&
         (active_player_.load(std::memory_order_acquire) != player_actor ||
          ProxyMorphController::IsPlayerBeingGrabbed(morph_api, player_actor)))) {
        StopAllActiveVfx(morph_api, 0.0f);
        Reset();
        return;
    }
    // Idle controllers may finish observing their own Brute clip, never
    // adopt an unrelated animation or poll every non-Burst frame.
    if (ph == BurstCounterPhase::Idle && playback_.actor != player_actor) {
        playback_ = {};
        return;
    }
    const auto sample = ReadBurstSample(morph_api, player_actor);
    if (!sample.Matches(kActionBruteMaul)) {
        playback_ = {};
    } else if (sample.has_frame && ph != BurstCounterPhase::AwaitAction &&
               CheckBruteReplay(morph_api, player_actor, sample.frame)) {
        return;
    }
    if (ph == BurstCounterPhase::Idle) return;

    const BurstForm form = cast_form_.load(std::memory_order_acquire);
    trace_.age60 += df;
    auto trace_sample = [&](const char* event) noexcept {
        TracePhase(event, player_actor, sample.code, sample.motion, sample.has_frame ? sample.frame : -1.0f);
    };
    const bool waiting = ph == BurstCounterPhase::AwaitAction;
    if (waiting) {
        // Check the observation before expiring: a slow tick may span the
        // entire transition. Never replay a request or debit a second time.
        if (!sample.Confirms(last_forced_action_code_, use_animation_, prior_motion_frame_, require_rewind_,
                             awaiting_frames_ + df)) {
            awaiting_frames_ += df;
            if (awaiting_frames_ >= kTransitionGrace) {
                LogEvent("[BURST DENY] form=%s stage=%s expected=0x%04X/%u observed=0x%04X/%u "
                         "before=%.3f frame=%.3f waited60=%.3f", BurstFormToString(form),
                         awaiting_follow_up_ ? "retaliation" : "entry", last_forced_action_code_,
                         BurstMotion(last_forced_action_code_), sample.code, sample.motion, prior_motion_frame_,
                         sample.has_frame ? sample.frame : -1.f, awaiting_frames_);
                StopAllActiveVfx(morph_api, 0.0f);
                Reset();
            }
            return;
        }
        if (awaiting_follow_up_) {
            if (SehIsEnemyActorStillLive(&api, &morph_api, awaiting_follow_up_)) {
                trace_sample("follow_confirmed");
                if (sample.has_frame) TraceMotionSample(sample.code, sample.frame);
                CommitFollowUp(api, morph_api, player_actor, awaiting_follow_up_, pending_retal_source_);
            } else {
                LogEvent("[BURST RETAL ABORT] form=%s target expired during action change", BurstFormToString(form));
                StopAllActiveVfx(morph_api, 0.0f);
                Reset();
            }
            return;
        }
        if (!CommitBurstStart(morph_api, player_actor)) return;
        trace_sample("start");
        ph = Phase();
    }

    // Wave 5 Phantom 4-state FSM (0x2982 Entry -> 0x2986 Steady Hold -> 0x2987 Release -> Idle 0x0000/0x07D0/0x05DC).
    // Accept natural transitions across the Phantom state chain and valid neutral idle exits without false interruption!
    const float old_clock = use_animation_ ? last_anim_frame_ : static_cast<float>(elapsed_frames_);
    const bool phantom_in_hold_clip    = (form == BurstForm::Phantom) && sample.Matches(kActBurstPhantomHold);
    const bool phantom_in_release_clip = (form == BurstForm::Phantom) && sample.Matches(kActBurstPhantomRelease);
    const bool phantom_in_entry_clip   = (form == BurstForm::Phantom) && sample.Matches(kActionPhantomGuard);
    const bool phantom_neutral = form == BurstForm::Phantom && sample.has_code && IsPhantomNeutralIdle(sample.code) &&
        (ph == BurstCounterPhase::PhantomHold || ph == BurstCounterPhase::PhantomRelease ||
         (ph == BurstCounterPhase::PhantomGuard && old_clock + df >= kPhantomGuardEndFrame));
    const bool phantom_chain_ok = (form == BurstForm::Phantom) && (
        (ph == BurstCounterPhase::PhantomGuard && phantom_in_hold_clip) ||
        (ph == BurstCounterPhase::PhantomParry && phantom_in_hold_clip) ||
        (ph == BurstCounterPhase::PhantomHold && (phantom_in_hold_clip || phantom_in_entry_clip)) ||
        (ph == BurstCounterPhase::PhantomRelease && (phantom_in_release_clip || phantom_in_hold_clip || phantom_in_entry_clip)));
    if (!phantom_neutral && !phantom_chain_ok && !sample.Matches(last_forced_action_code_)) {
        trace_sample("interrupted");
        LogEvent("[BURST END] form=%s interrupted at %.2f observed=0x%04X/%u canhit=%u(red=%u) scan=%u(anyRed=%u) hb=%u",
                 BurstFormToString(form), old_clock, sample.code, sample.motion,
                 cast_canhit_on_player_.load(std::memory_order_relaxed),
                 cast_canhit_red_.load(std::memory_order_relaxed),
                 cast_scan_ticks_.load(std::memory_order_relaxed),
                 cast_scan_red_any_.load(std::memory_order_relaxed),
                 cast_hitboxes_spawned_.load(std::memory_order_relaxed));
        StopAllActiveVfx(morph_api, 0.0f);
        Reset();
        return;
    }
    const bool independent_timer = ph == BurstCounterPhase::PhantomHold ||
        ph == BurstCounterPhase::PhantomRelease || ph == BurstCounterPhase::CounterSuccess;
    if (use_animation_ && !phantom_neutral && !sample.has_frame) {
        awaiting_frames_ += df;
        if (awaiting_frames_ >= kTransitionGrace) {
            LogEvent("[BURST END] form=%s missing animation samples for %.2f frames", BurstFormToString(form), awaiting_frames_);
            StopAllActiveVfx(morph_api, 0.0f);
            Reset();
            return;
        }
        // Never advance an animation window on wall time. Already-established
        // real-time protection and hold/release timers must still age.
        if (!independent_timer) return;
    } else {
        awaiting_frames_ = 0.0f;
    }

    // A readable clock can also be stuck. Never advance a hit window by
    // wall time. Drop our protection after one complete form lifetime with
    // no animation progress. Hold, release and success have their own clocks.
    const bool phantom_looped = use_animation_ && form == BurstForm::Phantom &&
        (phantom_in_hold_clip ||
         (sample.Matches(kActionPhantomGuard) &&
          last_anim_frame_ >= 26.0f && sample.frame < last_anim_frame_ - 10.0f));
    const bool phantom_terminal_hold = use_animation_ && form == BurstForm::Phantom &&
        ph == BurstCounterPhase::PhantomGuard && sample.Matches(kActionPhantomGuard) &&
        last_anim_frame_ >= 28.5f && sample.frame >= 28.5f && elapsed_frames_ >= 29u;
    if (use_animation_ && !waiting && !phantom_neutral && !independent_timer &&
        !phantom_looped && !phantom_terminal_hold &&
        sample.frame <= last_anim_frame_) {
        const auto limit = form == BurstForm::Brute ? kBruteTotalFrames :
                           form == BurstForm::Feral ? (feral_is_forward_ ?
                               kFeralTotalFwdFrames : kFeralTotalSideBackFrames) : kPhantomGuardEndFrame;
        stalled_frames_ += df;
        if (stalled_frames_ >= static_cast<float>(limit)) {
            trace_sample("stalled");
            LogEvent("[BURST STALL] form=%s action=0x%04X/%u frame=%.2f stalled60=%.2f",
                     BurstFormToString(form), sample.code, sample.motion, sample.frame, stalled_frames_);
            StopAllActiveVfx(morph_api, 0.0f);
            Reset();
            return;
        }
    } else {
        stalled_frames_ = 0.0f;
    }

    if (sample.has_frame && sample.Matches(last_forced_action_code_)) {
        TraceMotionSample(sample.code, sample.frame);
    }

    auto dispatch_followup = [&](void* target, const char* source_tag) noexcept {
        if (!SehIsEnemyActorStillLive(&api, &morph_api, target)) {
            LogEvent("[BURST RETAL ABORT] target dead or despawned");
            return false;
        }
        trace_sample("intercept");
        const uint32_t follow_up = form == BurstForm::Feral ? kActionFeralCounterHit : kActionPhantomShockwave;
        if (!SehForcePlayerAction(&morph_api, player_actor, follow_up, 0.0f)) {
            LogEvent("[BURST RETAL ABORT] action=0x%04X rejected", follow_up);
            StopAllActiveVfx(morph_api, 0.0f);
            Reset();
            return true;
        }
        last_forced_action_code_ = follow_up;
        pending_retal_source_ = source_tag;
        trace_.requested60 = trace_.age60;
        const auto follow_sample = ReadBurstSample(morph_api, player_actor);
        require_rewind_ = false;
        prior_motion_frame_ = sample.has_frame ? sample.frame : -1.0f;
        if (!follow_sample.Confirms(follow_up, use_animation_, prior_motion_frame_, false)) {
            awaiting_follow_up_ = target;
            awaiting_frames_ = 0.f;
            LogEvent("[BURST WAIT] form=%s stage=retaliation expected=0x%04X/%u observed=0x%04X/%u",
                     BurstFormToString(form), follow_up, BurstMotion(follow_up), follow_sample.code, follow_sample.motion);
            phase_.store(BurstCounterPhase::AwaitAction, std::memory_order_release);
            RefreshDefenseAtomics();
        } else {
            TracePhase("follow_confirmed", player_actor, follow_sample.code, follow_sample.motion,
                       follow_sample.has_frame ? follow_sample.frame : -1.0f);
            if (follow_sample.has_frame) TraceMotionSample(follow_up, follow_sample.frame);
            CommitFollowUp(api, morph_api, player_actor, target, source_tag);
        }
        return true;
    };

    // Wave 7: Retaliate across FeralDash AND all three Phantom defensive phases (Parry/Guard/Hold)!
    if (void* target = pending_retaliation_target_.exchange(nullptr, std::memory_order_acq_rel);
        target && (ph == BurstCounterPhase::FeralDash ||
                   ph == BurstCounterPhase::PhantomParry ||
                   ph == BurstCounterPhase::PhantomGuard ||
                   ph == BurstCounterPhase::PhantomHold)) {
        if (dispatch_followup(target, form == BurstForm::Feral ? "FeralIntercept" : "PhantomIntercept")) {
            return;
        }
    }

    // A delayed confirmation is the first frame of the cast. The time
    // spent waiting does not count toward the fallback or success timers.
    if (!waiting) frame_accum_ += df;
    const uint32_t step_frames = static_cast<uint32_t>(std::floor(frame_accum_ + 1e-4f));
    frame_accum_ = std::max(0.0f, frame_accum_ - static_cast<float>(step_frames));
    // Controller expiry can precede the engine's next action. Preserve
    // only the matching Brute observation across this natural boundary.
    // External resets, actor changes and paid recasts still clear it.
    auto finish = [&](const char* reason = "complete") noexcept {
        trace_sample("exit");
        LogEvent("[BURST END] form=%s reason=%s phase=%u elapsed=%u anim=%.2f canhit=%u(red=%u) scan=%u(anyRed=%u) hb=%u",
                 BurstFormToString(form), reason ? reason : "complete",
                 static_cast<unsigned>(ph), elapsed_frames_, last_anim_frame_,
                 cast_canhit_on_player_.load(std::memory_order_relaxed),
                 cast_canhit_red_.load(std::memory_order_relaxed),
                 cast_scan_ticks_.load(std::memory_order_relaxed),
                 cast_scan_red_any_.load(std::memory_order_relaxed),
                 cast_hitboxes_spawned_.load(std::memory_order_relaxed));
        StopAllActiveVfx(morph_api, 0.0f);
        ProxyMorphController::EraseLingeringModVfx(morph_api, player_actor);
        const auto observer = form == BurstForm::Brute && sample.Matches(kActionBruteMaul)
            ? playback_ : BrutePlayback{};
        Reset();
        playback_ = observer;
    };
    if (ph == BurstCounterPhase::CounterSuccess) {
        success_frames_ += step_frames;
        if (success_frames_ >= kBurstSuccessIframes) {
            finish("counter_success_done");
        } else {
            RefreshDefenseAtomics();
        }
        return;
    }
    if (!use_animation_ && step_frames == 0u) return;
    elapsed_frames_ += step_frames;
    if (use_animation_) {
        last_anim_frame_ = std::max(last_anim_frame_, (phantom_neutral || phantom_looped) ?
            static_cast<float>(kPhantomGuardEndFrame) : sample.frame);
    }
    const bool was_promoting = IsBurstPromotionActive();
    const bool was_armored = HasActiveSuperArmor(player_actor);
    const float clock = use_animation_ ? last_anim_frame_ : static_cast<float>(elapsed_frames_);
    if (form == BurstForm::Brute) {
        // Wave 3 01[282] 0x2980: sec2[117] start=18 dur=22 (18..39 Sphere 260cm), scan/promo [16, 42),
        // smooth capsule forward lunge f12..36 (7.5 cm/f, ~180cm), early cancel >=42, SA 0..44, exit 64.
        const float start = static_cast<float>(kBruteActiveStartFrame);
        const float end   = static_cast<float>(kBruteActiveEndFrame + 1u);
        const float exit  = static_cast<float>(kBruteTotalFrames);
        brute_can_cancel_   = clock >= static_cast<float>(kBruteEarlyCancelFrame);
        brute_armor_active_ = clock <= static_cast<float>(kBruteSuperArmorEndFrame);

        // Wave 3 Brute forward lunge: bone 1 XZ was zeroed in 0x2BAA612D.g1a to prevent 2.2m snap-back;
        // drive real collision-safe forward capsule displacement during f12..36 (~180cm total).
        if (!waiting && clock >= 12.0f && clock <= 36.0f &&
            morph_api.fn_fsm_force_change_action && morph_api.fn_char_set_pos_full) {
            const float step_clock = std::clamp(clock - old_clock, 0.0f, 2.0f);
            if (step_clock > 1e-3f) {
                alignas(16) Vec4 cur_pos{};
                if (SehReadPos(player_actor, &cur_pos)) {
                    float yaw_rad = brute_lunge_yaw_rad_;
                    (void)SehGetYawRad(&morph_api, player_actor, &yaw_rad);
                    constexpr float kBruteLungeCmPerFrame = 7.5f;
                    const float dist = std::min(step_clock * kBruteLungeCmPerFrame, 15.0f);
                    alignas(16) Vec4 cand{
                        cur_pos.x + std::sin(yaw_rad) * dist,
                        cur_pos.y,
                        cur_pos.z + std::cos(yaw_rad) * dist,
                        1.0f,
                    };
                    const alignas(16) Vec4 safe = ProxyMorphController::ComputeCollisionSafePosition(
                        morph_api, cur_pos, cand);
                    const float mdx = safe.x - cur_pos.x;
                    const float mdz = safe.z - cur_pos.z;
                    if (mdx * mdx + mdz * mdz > 0.25f) {
                        last_safe_pos_[0] = safe.x;
                        last_safe_pos_[1] = safe.y;
                        last_safe_pos_[2] = safe.z;
                        last_safe_pos_[3] = 1.0f;
                        SehSetPosAndYaw(&morph_api, player_actor, &safe, /*set_yaw=*/false, 0.0f);
                    }
                }
            }
        }

        if (!waiting && !brute_swing_vfx_fired_ && clock >= 18.0f && cfg_.enable_morph_vfx) {
            brute_swing_vfx_fired_ = true;
            StopAllActiveVfx(morph_api, 0.0f);
            uint32_t ha = 0u, hb = 0u;
            const bool oka = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawBruteSwingA, &ha, kBoneRightHand, 0.80f);
            const bool okb = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawBruteSwingB, &hb, kBoneRightHand, 0.70f);
            if (oka) RecordActiveVfxHandle(ha);
            if (okb) RecordActiveVfxHandle(hb);
            if (cfg_.enable_debug_log || oka || okb) {
                LogEvent("[BURST VFX] form=Brute stage=swing cast=%llu dispatched=%u a_ok=%u a_h=0x%X b_ok=%u b_h=0x%X",
                         static_cast<unsigned long long>(TotalCasts()), (oka || okb) ? 1u : 0u, oka ? 1u : 0u, ha, okb ? 1u : 0u, hb);
            }
        }

        if (clock < start) {
            phase_.store(BurstCounterPhase::BruteStartup, std::memory_order_release);
        } else if (clock < end) {
            phase_.store(BurstCounterPhase::BruteActive, std::memory_order_release);
            float yaw_rad = brute_lunge_yaw_rad_;
            (void)SehGetYawRad(&morph_api, player_actor, &yaw_rad);
            cast_scan_ticks_.fetch_add(1u, std::memory_order_relaxed);
            bool any_red = false;
            void* enemy = SehScanRedBurstEnemy(
                &api, player_actor, yaw_rad, kBruteConeRangeCm, kBruteMinForwardDot, &any_red);
            if (any_red) {
                cast_scan_red_any_.fetch_add(1u, std::memory_order_relaxed);
            }
            if (enemy) {
                trace_sample("brute_contact");
                TriggerNativeBurstBreakSuccess(api, morph_api, player_actor, enemy, "BruteScan", true);
                return;
            }
        } else {
            if (ph != BurstCounterPhase::BruteRecovery) {
                StopAllActiveVfx(morph_api, 0.0f);
            }
            phase_.store(BurstCounterPhase::BruteRecovery, std::memory_order_release);
            const auto raw = input_gw.GetRawSnapshot();
            if (clock >= exit || (brute_can_cancel_ &&
                (HasInputBit(raw.just_pressed, kInputCodeB) || HasInputBit(raw.just_pressed, kInputCodeLB)))) {
                finish(clock >= exit ? "brute_exit" : "brute_cancel");
                return;
            }
        }
    } else if (form == BurstForm::Feral) {
        const float counter_end = use_animation_ ? (feral_is_forward_ ? 24.0f : 21.0f) :
            static_cast<float>((feral_is_forward_ ? kFeralActiveFwdEndFrame : kFeralActiveSideBackEndFrame) + 1u);
        const float dodge_end = use_animation_ ? 25.0f : static_cast<float>(kFeralIframesEndFrame + 1u);
        const float exit = use_animation_ ? (feral_is_forward_ ? 44.0f : 42.0f) :
            static_cast<float>(feral_is_forward_ ? kFeralTotalFwdFrames : kFeralTotalSideBackFrames);
        feral_counter_open_ = clock < counter_end;

        // Wave 5 Feral dash: 360° camera-relative dash over f1..22 with snappy ease-out speed
        // 29.0 * (1 - 0.55 * t) cm/f (~410..430cm total, matching Nioh 2 270cm * 150% = 405cm),
        // step_clock cap 3.0f, per-tick cap 50.0cm, strictly collision-safe!
        if (!waiting && clock >= 1.0f && clock <= static_cast<float>(kFeralDashMoveEndFrame) &&
            morph_api.fn_fsm_force_change_action && morph_api.fn_char_set_pos_full) {
            const float step_clock = std::clamp(clock - old_clock, 0.0f, 3.0f);
            if (step_clock > 1e-3f) {
                alignas(16) Vec4 cur_pos{};
                if (SehReadPos(player_actor, &cur_pos)) {
                    const float t = std::clamp(
                        (clock - 1.0f) / static_cast<float>(kFeralDashMoveEndFrame - 1u), 0.0f, 1.0f);
                    const float speed = 29.0f * (1.0f - 0.55f * t);
                    const float dist = std::min(step_clock * speed, 50.0f);
                    alignas(16) Vec4 cand{
                        cur_pos.x + feral_dash_dir_x_ * dist,
                        cur_pos.y,
                        cur_pos.z + feral_dash_dir_z_ * dist,
                        1.0f,
                    };
                    const alignas(16) Vec4 safe = ProxyMorphController::ComputeCollisionSafePosition(
                        morph_api, cur_pos, cand);
                    const float mdx = safe.x - cur_pos.x;
                    const float mdz = safe.z - cur_pos.z;
                    if (mdx * mdx + mdz * mdz > 0.25f) {
                        last_safe_pos_[0] = safe.x;
                        last_safe_pos_[1] = safe.y;
                        last_safe_pos_[2] = safe.z;
                        last_safe_pos_[3] = 1.0f;
                        SehSetPosAndYaw(&morph_api, player_actor, &safe, /*set_yaw=*/false, 0.0f);
                    }
                }
            }
        }

        // Wave 8 Feral Dash Trail: ONLY 1 crisp trail stage (clock >= 8.0f: single 0x02EBE at 0.55f on kBoneCenter)
        if (cfg_.enable_morph_vfx && !waiting && clock < dodge_end) {
            if (feral_trail_stage_ == 0u && clock >= 8.0f) {
                feral_trail_stage_ = 1u;
                uint32_t ha = 0u;
                const bool oka = ProxyMorphController::SpawnGlobalRawEffect(morph_api, player_actor, kVfxRawFeralTrailA, &ha, kBoneCenter, 0.55f);
                if (oka) RecordActiveVfxHandle(ha);
                if (cfg_.enable_debug_log || oka) {
                    LogEvent("[BURST VFX] form=Feral stage=trail1 cast=%llu anim=%.1f dispatched=%u a_ok=%u a_h=0x%X",
                             static_cast<unsigned long long>(TotalCasts()), clock, oka ? 1u : 0u, oka ? 1u : 0u, ha);
                }
            }
        }
        // Wave 7 Feral proactive dash-segment Red Burst contact scan (dash-through / afterimage contact):
        if (!waiting && feral_counter_open_ &&
            !counter_triggered_this_cast_.load(std::memory_order_acquire) &&
            !HasPendingRetaliation()) {
            alignas(16) Vec4 cur_pos{};
            if (SehReadPos(player_actor, &cur_pos)) {
                const alignas(16) Vec4 seg_start{
                    feral_dash_origin_[0], feral_dash_origin_[1], feral_dash_origin_[2], 1.0f};
                cast_scan_ticks_.fetch_add(1u, std::memory_order_relaxed);
                bool any_red = false, any_hb = false;
                void* enemy = SehScanRedBurstForFeralOrPhantom(
                    &api, player_actor, seg_start, cur_pos, /*is_feral=*/true, &any_red, &any_hb);
                if (any_red) {
                    cast_scan_red_any_.fetch_add(1u, std::memory_order_relaxed);
                }
                if (enemy && dispatch_followup(enemy, "FeralDashContact")) {
                    return;
                }
            }
        }
        if (clock < dodge_end) {
            phase_.store(BurstCounterPhase::FeralDash, std::memory_order_release);
        } else if (clock < exit) {
            if (ph != BurstCounterPhase::FeralRecovery) {
                StopAllActiveVfx(morph_api, 0.0f);
            }
            phase_.store(BurstCounterPhase::FeralRecovery, std::memory_order_release);
        } else {
            finish("feral_exit");
            return;
        }
    } else {
        const auto raw_snap = input_gw.GetRawSnapshot();
        const bool raw_held = IsBurstHeld(raw_snap);
        if (raw_snap.burst_held_valid && raw_snap.burst_held) {
            phantom_saw_phys_hold_ = true;
        }
        // Debounce transient physical-snapshot loss (e.g., 1-2 frame chord/device flicker) during hold
        // while honoring explicit physical release immediately.
        bool held = raw_held;
        if (ph == BurstCounterPhase::PhantomHold && !raw_held) {
            if (phantom_saw_phys_hold_ && !raw_snap.burst_held_valid && phantom_jitter_miss_ < 3u) {
                ++phantom_jitter_miss_;
                held = true;
            } else {
                phantom_jitter_miss_ = 0u;
            }
        } else {
            phantom_jitter_miss_ = 0u;
        }

        if (ph == BurstCounterPhase::PhantomHold) {
            if (phantom_in_hold_clip) {
                last_forced_action_code_ = kActBurstPhantomHold;
            }
            hold_frames_ += step_frames;
            // Wave 9 Phantom Steady Hold Guard (0x2986): ZERO periodic micro-flash/glint re-spawns during hold;
            // StopAllActiveVfx(morph_api, 0.0f) still hard-stops the entry ward cleanly on release/cancel/reset.
            if (!held || hold_frames_ >= kPhantomMaxHoldFrames) {
                StopAllActiveVfx(morph_api, 0.0f);
                release_frames_ = 0u;
                phase_.store(BurstCounterPhase::PhantomRelease, std::memory_order_release);
                if (phantom_in_hold_clip || phantom_in_entry_clip) {
                    if (SehForcePlayerAction(&morph_api, player_actor, kActBurstPhantomRelease, 0.0f)) {
                        last_forced_action_code_ = kActBurstPhantomRelease;
                    } else {
                        (void)SehForcePlayerAction(&morph_api, player_actor, 0u, 0.0f);
                    }
                }
            }
        } else if (ph == BurstCounterPhase::PhantomRelease) {
            if (phantom_in_release_clip) {
                last_forced_action_code_ = kActBurstPhantomRelease;
            }
            release_frames_ += step_frames;
            if (release_frames_ >= kPhantomReleaseRecovFrames) {
                if (phantom_in_hold_clip || phantom_in_entry_clip) {
                    (void)SehForcePlayerAction(&morph_api, player_actor, 0u, 0.0f);
                }
                finish("phantom_release");
                return;
            }
        } else if (clock < static_cast<float>(kPhantomActiveParryEndFrame + 1u) && !phantom_looped) {
            phase_.store(BurstCounterPhase::PhantomParry, std::memory_order_release);
        } else if (clock < static_cast<float>(kPhantomGuardEndFrame) && !phantom_looped && !phantom_terminal_hold) {
            phase_.store(BurstCounterPhase::PhantomGuard, std::memory_order_release);
        } else if (held) {
            hold_frames_ = 0u;
            phantom_jitter_miss_ = 0u;
            phantom_hold_vfx_timer_ = 0u;
            last_anim_frame_ = std::max(last_anim_frame_, static_cast<float>(kPhantomGuardEndFrame));
            phase_.store(BurstCounterPhase::PhantomHold, std::memory_order_release);
            if (phantom_in_hold_clip) {
                last_forced_action_code_ = kActBurstPhantomHold;
            } else if (phantom_in_entry_clip) {
                if (SehForcePlayerAction(&morph_api, player_actor, kActBurstPhantomHold, 0.0f)) {
                    last_forced_action_code_ = kActBurstPhantomHold;
                }
            }
        } else {
            if (phantom_in_hold_clip || phantom_in_entry_clip) {
                (void)SehForcePlayerAction(&morph_api, player_actor, kActBurstPhantomRelease, 0.0f);
            }
            finish("phantom_tap");
            return;
        }
        // Wave 7 Phantom proactive active-hitbox Red Burst scan across PhantomParry/PhantomGuard/PhantomHold
        // (ONLY fires when enemy has active attack hitbox && dist <= 320cm; NEVER triggers on early windup!):
        const auto cur_ph = Phase();
        if (!waiting &&
            (cur_ph == BurstCounterPhase::PhantomParry ||
             cur_ph == BurstCounterPhase::PhantomGuard ||
             cur_ph == BurstCounterPhase::PhantomHold) &&
            !counter_triggered_this_cast_.load(std::memory_order_acquire) &&
            !HasPendingRetaliation()) {
            alignas(16) Vec4 cur_pos{};
            if (SehReadPos(player_actor, &cur_pos)) {
                cast_scan_ticks_.fetch_add(1u, std::memory_order_relaxed);
                bool any_red = false, any_hb = false;
                void* enemy = SehScanRedBurstForFeralOrPhantom(
                    &api, player_actor, cur_pos, cur_pos, /*is_feral=*/false, &any_red, &any_hb);
                if (any_red) {
                    cast_scan_red_any_.fetch_add(1u, std::memory_order_relaxed);
                }
                if (enemy && dispatch_followup(enemy, "PhantomActiveRed")) {
                    return;
                }
            }
        }
    }
    RefreshDefenseAtomics();
    if (ph != Phase() || was_promoting != IsBurstPromotionActive() || was_armored != HasActiveSuperArmor(player_actor)) {
        trace_sample("change");
    }
}

const uint8_t* BurstCounterController::GetPersistentRetaliationAttackData() noexcept {
    return g_burst_retal_attack_data;
}

void* BurstCounterController::FindRedBurstEnemyInForwardCone(
    const BurstCounterApi& api,
    void*                  player_actor,
    float                  player_yaw_rad,
    float                  max_range_cm,
    float                  min_forward_dot) noexcept {
    return SehScanRedBurstEnemy(&api, player_actor, player_yaw_rad, max_range_cm, min_forward_dot);
}

bool BurstCounterController::IsActorInRedBurst(
    const BurstCounterApi& api,
    void*                  character) noexcept {
    return SehIsActorInRedBurst(&api, character);
}

bool BurstCounterController::HandleHitResultCanHitGate_78A7FE(
    SafetyHookContext&     ctx,
    const BurstCounterApi& api) noexcept {
    if (!cfg_.enable_burst_counter || !IsActive()) {
        return false;
    }
    const bool engine_can_hit = (ctx.rax & 0xFFULL) != 0ULL;
    // Ghidra-verified (FUN_14078a7f0 -> FUN_14078ac18 -> FUN_1402a3238 -> FUN_1402a3264):
    // Feral 0x271C dodge i-frames set defender_fsm+0xEA1=1 causing HitResult_CanHit to return al=0
    // while HitResult+0x14C is still 1. Allow Feral/Phantom to intercept live Red Burst hits even on al=0.
    if (!engine_can_hit && !SehIsHitResultValid14C(ctx.rbx)) {
        return false;
    }
    const auto ph = Phase();
    const bool in_counter_window = IsFeralActiveWindow() || IsPhantomParryWindow();
    const bool in_phantom_guard  = (ph == BurstCounterPhase::PhantomGuard || ph == BurstCounterPhase::PhantomHold);
    if (!in_counter_window && !in_phantom_guard) {
        return false;
    }
    void* const player = active_player_.load(std::memory_order_acquire);
    if (!player) {
        return false;
    }

    // Verified at 0x0078A7FE: rbx = HitResult*, al = CanHit
    ExtractedHitResultActors actors{};
    if (!SehExtractHitResultActors(ctx.rbx, &api, &actors) || !actors.ok) {
        return false;
    }
    if (actors.defender != player || actors.attacker == nullptr || actors.attacker == player) {
        return false;
    }

    cast_canhit_on_player_.fetch_add(1u, std::memory_order_relaxed);
    const bool is_red_burst = actors.is_red_burst_hi || SehIsActorInRedBurst(&api, actors.attacker);
    if (is_red_burst) {
        cast_canhit_red_.fetch_add(1u, std::memory_order_relaxed);
    }
    if (cfg_.enable_debug_log) {
        LogEvent("[BURST CANHIT] form=%s phase=%u al=%u red=%u(hi=%u) attacker=0x%llX",
                 BurstFormToString(cast_form_), static_cast<unsigned>(ph),
                 engine_can_hit ? 1u : 0u, is_red_burst ? 1u : 0u, actors.is_red_burst_hi ? 1u : 0u,
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(actors.attacker)));
    }
    if (in_counter_window && is_red_burst) {
        // Clean 0-damage / 0-Ki / 0-stagger / 0-status Red Burst counter intercept!
        ctx.rax = 0ULL;
        total_intercepts_78a7fe_.fetch_add(1u, std::memory_order_relaxed);
        LogEvent("[BURST INTERCEPT] form=%s mode=red_counter phase=%u attacker=0x%llX",
                 BurstFormToString(cast_form_), static_cast<unsigned>(ph),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(actors.attacker)));

        // Queue deferred next-tick retaliation (NEVER call SubmitHit_7897B0 inside HitQueue_Flush!)
        void* expected_null = nullptr;
        (void)pending_retaliation_target_.compare_exchange_strong(expected_null, actors.attacker, std::memory_order_acq_rel);
        return true;
    }

    if (in_phantom_guard && !is_red_burst) {
        // PhantomGuard / PhantomHold: cleanly block normal non-red hits (0 HP / 0 stagger)!
        ctx.rax = 0ULL;
        total_phantom_guard_blocks_.fetch_add(1u, std::memory_order_relaxed);
        LogEvent("[BURST INTERCEPT] form=Phantom mode=guard_block phase=%u attacker=0x%llX",
                 static_cast<unsigned>(ph),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(actors.attacker)));
        return true;
    }

    return false;
}

bool BurstCounterController::HandleAfterBurstBreakCheck_327432(
    SafetyHookContext&     ctx,
    const BurstCounterApi& api,
    const MorphEngineApi&  morph_api) noexcept {
    if (!cfg_.enable_burst_counter || !IsActive()) {
        return false;
    }
    void* const player = active_player_.load(std::memory_order_acquire);
    if (!player) {
        return false;
    }

    ExtractedHitResultActors actors{};
    if (!SehExtractHitResultActors(ctx.rdi, &api, &actors) || !actors.ok) {
        return false;
    }

    // Path A: Outgoing player hit promotion against Red Burst enemy OR our deferred retaliation target!
    if (actors.attacker == player && actors.defender != nullptr && actors.defender != player) {
        const bool is_promoted_retal =
            (retaliation_promoted_target_.load(std::memory_order_acquire) == actors.defender);
        if (IsBurstPromotionActive() && (is_promoted_retal || SehIsActorInRedBurst(&api, actors.defender))) {
            ctx.rax = (ctx.rax & ~0xFFULL) | 1ULL;
            if (!is_promoted_retal) {
                // A contact with another enemy must not consume this target's
                // deferred counter. Save only a matching native promotion.
                void* pending = pending_retaliation_target_.load(std::memory_order_acquire);
                if ((!pending || pending == actors.defender) &&
                    native_melee_promoted_target_.exchange(actors.defender, std::memory_order_acq_rel) != actors.defender) {
                    LogEvent("[BURST PROMOTION] form=%s via=NativeMelee327432 enemy=0x%llX",
                             BurstFormToString(cast_form_),
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(actors.defender)));
                }
            }
            total_promotions_327432_.fetch_add(1u, std::memory_order_relaxed);
            return true;
        }
    }

    (void)morph_api;
    // Path B: Fallback incoming Red Burst check if HitResult_CanHit_Gate_78A7FE wasn't installed
    if (actors.defender == player && actors.attacker != nullptr && actors.attacker != player) {
        if (IsFeralActiveWindow() || IsPhantomParryWindow()) {
            const bool is_red_burst = actors.is_red_burst_hi || SehIsActorInRedBurst(&api, actors.attacker);
            if (is_red_burst) {
                // Never issue an attack or an award inside this contact callback.
                void* empty = nullptr;
                if (pending_retaliation_target_.compare_exchange_strong(
                        empty, actors.attacker, std::memory_order_acq_rel)) {
                    LogEvent("[BURST INTERCEPT] form=%s mode=fallback_327432 attacker=0x%llX",
                             BurstFormToString(cast_form_),
                             static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(actors.attacker)));
                }
                return true;
            }
        }
    }

    return false;
}

bool BurstCounterController::HandleBurstBreakReact_327D0A(SafetyHookContext& ctx) noexcept {
    if (!cfg_.enable_burst_counter || !IsBurstPromotionActive()) {
        return false;
    }
    void* const player = active_player_.load(std::memory_order_acquire);
    if (!player) {
        return false;
    }
    ExtractedHitResultActors actors{};
    if (!SehExtractHitResultActors(ctx.rdi, nullptr, &actors) || !actors.ok ||
        actors.attacker != player || actors.defender == nullptr || actors.defender == player) {
        return false;
    }
    const uint8_t is_burst_break = static_cast<uint8_t>(ctx.r12 & 0xFFULL);
    if (is_burst_break == 0u) {
        return false;
    }
    const uint32_t react_id = static_cast<uint32_t>(ctx.rax & 0xFFFFFFFFULL);
    if (react_id != kBurstBreakHitReactionGround && react_id != kBurstBreakHitReactionAir) {
        ctx.rax = static_cast<uintptr_t>(kBurstBreakHitReactionGround);
        total_react_overrides_327D0A_.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }
    return false;
}

bool BurstCounterController::HandleMasterDamageBurstBreak_795CA4(
    SafetyHookContext&     ctx,
    const BurstCounterApi& api) noexcept {
    if (!cfg_.enable_burst_counter || !IsBurstPromotionActive()) {
        return false;
    }
    void* const player = active_player_.load(std::memory_order_acquire);
    if (!player) {
        return false;
    }
    void* const attacker = reinterpret_cast<void*>(ctx.rsi);
    void* const defender = reinterpret_cast<void*>(ctx.r13);
    const bool is_promoted_retal =
        (retaliation_promoted_target_.load(std::memory_order_acquire) == defender);
    if (attacker == player && defender != nullptr && defender != player &&
        (is_promoted_retal || SehIsActorInRedBurst(&api, defender))) {
        ctx.rax = (ctx.rax & ~0xFFULL) | 1ULL;
        total_ki_mult_promotions_795CA4_.fetch_add(1u, std::memory_order_relaxed);
        return true;
    }
    return false;
}

void BurstCounterController::NotifyActorHitboxSpawned(void* actor) noexcept {
    if (!actor || !IsActive()) {
        return;
    }
    if (active_player_.load(std::memory_order_acquire) == actor) {
        cast_hitboxes_spawned_.fetch_add(1u, std::memory_order_relaxed);
    }
}

float BurstCounterController::GetIncomingDamageMultiplier(void* defender_char) const noexcept {
    if (!IsActive() || defender_char == nullptr ||
        active_player_.load(std::memory_order_acquire) != defender_char) {
        return 1.0f;
    }
    return cached_dr_mult_.load(std::memory_order_acquire);
}

bool BurstCounterController::HasActiveSuperArmor(void* defender_char) const noexcept {
    if (!IsActive() || defender_char == nullptr ||
        active_player_.load(std::memory_order_acquire) != defender_char) {
        return false;
    }
    return cached_super_armor_.load(std::memory_order_acquire);
}

bool BurstCounterController::HasActiveGrabImmunity(void* defender_char) const noexcept {
    if (!IsActive() || defender_char == nullptr ||
        active_player_.load(std::memory_order_acquire) != defender_char) {
        return false;
    }
    return cached_grab_immune_.load(std::memory_order_acquire);
}

bool BurstCounterController::IsBurstPromotionActive() const noexcept {
    return IsActive() && cached_promotion_active_.load(std::memory_order_acquire);
}

bool BurstCounterController::IsFeralActiveWindow() const noexcept {
    if (phase_.load(std::memory_order_acquire) != BurstCounterPhase::FeralDash) {
        return false;
    }
    return cached_promotion_active_.load(std::memory_order_acquire);
}

bool BurstCounterController::IsPhantomParryWindow() const noexcept {
    const auto ph = phase_.load(std::memory_order_acquire);
    return ph == BurstCounterPhase::PhantomParry ||
           ph == BurstCounterPhase::PhantomGuard ||
           ph == BurstCounterPhase::PhantomHold;
}

bool BurstCounterController::IsPhantomGuardOrParryWindow() const noexcept {
    const auto ph = phase_.load(std::memory_order_acquire);
    return ph == BurstCounterPhase::PhantomParry ||
           ph == BurstCounterPhase::PhantomGuard ||
           ph == BurstCounterPhase::PhantomHold;
}

} // namespace yokai
