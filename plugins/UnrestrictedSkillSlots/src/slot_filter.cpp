#include "slot_filter.hpp"
#include "staff.hpp"
#include "dispatcher_slot_table.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace uss {

namespace {

// Per-thread last dispatched (actor, skill_id) from Site 1 for Hatchets
// shared-entry charge families (0x6287 太山发止, 0x62D7 日月发止).
thread_local uintptr_t g_last_dispatched_actor = 0;
thread_local uint16_t  g_last_dispatched_sid   = 0;

// Fast user-mode canonical x64 pointer guard (no syscalls on hot path).
[[nodiscard]] inline bool IsValidUserPtr(uintptr_t ptr, uintptr_t span = 8u) noexcept {
    constexpr uintptr_t kMinUserPtr = 0x10000ULL;
    constexpr uintptr_t kMaxUserPtr = 0x00007FFFFFFFFFFFULL;
    return ptr >= kMinUserPtr && span <= kMaxUserPtr && ptr <= (kMaxUserPtr - span);
}

inline void SetReason(FilterDecisionInfo* info, FilterReason reason, bool allowed) noexcept {
    if (info) {
        info->reason = reason;
        info->allowed = allowed;
    }
}

// Pure POD implementation (no C++ destructors) safe to call inside __try / __except.
[[nodiscard]] bool AllowSlotAwareRuleImpl(
    const RuntimeBindings& b,
    uintptr_t fsm,
    uintptr_t cur_sec1,
    uintptr_t rule,
    bool is_dispatcher_site,
    FilterDecisionInfo* out_info) noexcept {
    if (out_info) {
        out_info->evaluated = true;
        out_info->is_dispatcher_site = is_dispatcher_site;
    }

    if (!b.is_ready() ||
        !IsValidUserPtr(fsm, 0xA6Cu) ||
        !IsValidUserPtr(cur_sec1, 0xE0u) ||
        !IsValidUserPtr(rule, 0x40u)) {
        SetReason(out_info, FilterReason::kNullOrInvalidPtr, true);
        return true;
    }

    // 1. Strict PlayerActionFSM type guard (never touch Monster ActionFSM 0x03C0EEC8!).
    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(fsm);
    if (!IsValidUserPtr(vtable, 0xD8u)) {
        SetReason(out_info, FilterReason::kNullOrInvalidPtr, true);
        return true;
    }
    const uintptr_t vfn_is_skill_equipped = *reinterpret_cast<const uintptr_t*>(vtable + 0xD0u);
    if (vfn_is_skill_equipped != b.addr_is_skill_equipped) {
        SetReason(out_info, FilterReason::kNonPlayerVtable, true);
        return true;
    }

    // 2. Only filter active required_skill_id rules (sec3 + 0x3C).
    const int32_t req_sk_raw = *reinterpret_cast<const int32_t*>(rule + 0x3Cu);
    if (req_sk_raw <= 0 || req_sk_raw >= 0xFFFF) {
        SetReason(out_info, FilterReason::kNoSkillGate, true);
        return true;
    }
    const uint16_t req_sk = static_cast<uint16_t>(req_sk_raw);
    if (out_info) {
        out_info->req_sk = req_sk;
    }

    // 3. Resolve PlayerActor (+ parent redirect matching 0x0020F429) & exclude AI/NPC/Boss/Revenant (-1).
    uintptr_t actor = *reinterpret_cast<const uintptr_t*>(fsm + 0xE0u);
    if (!IsValidUserPtr(actor, 0xAB98u)) {
        SetReason(out_info, FilterReason::kNullOrInvalidPtr, true);
        return true;
    }
    const uintptr_t parent = b.fn_get_parent_actor(actor);
    const bool redirected = (IsValidUserPtr(parent, 0xAB98u) && parent != actor);
    if (redirected) {
        actor = parent;
    }
    if (out_info) {
        out_info->actor = actor;
    }
    if (*reinterpret_cast<const int32_t*>(actor + 0xAB94u) == -1) {
        SetReason(out_info, FilterReason::kAiOrNpcActor, true);
        return true;
    }

    // 4. Canonical SkillData294 lookup. Bind the requested id to its own 03 row.
    const auto staff_index = staff::Find(req_sk);
    const bool staff_skill = staff_index < staff::Skills.size();
    if (!IsValidUserPtr(b.addr_res_manager, 8u)) {
        SetReason(out_info, FilterReason::kMissingSkillData, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t res_mgr = *reinterpret_cast<const uintptr_t*>(b.addr_res_manager);
    if (!IsValidUserPtr(res_mgr, 0x138u)) {
        SetReason(out_info, FilterReason::kMissingSkillData, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t sd_mgr = *reinterpret_cast<const uintptr_t*>(res_mgr + 0x130u);
    if (!IsValidUserPtr(sd_mgr, 0x28u)) {
        SetReason(out_info, FilterReason::kMissingSkillData, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t sd = b.fn_get_skill_data_294(sd_mgr, req_sk);
    if (!IsValidUserPtr(sd, 0xC4u)) {
        SetReason(out_info, FilterReason::kMissingSkillData, !staff_skill);
        return !staff_skill;
    }

    const uint16_t van_cmd = *reinterpret_cast<const uint16_t*>(sd + 0x2Cu);
    const uint8_t  sd_wep  = *reinterpret_cast<const uint8_t*>(sd + 0xACu);
    const uint8_t  sd_b9   = *reinterpret_cast<const uint8_t*>(sd + 0xB9u);
    if (out_info) {
        out_info->van_cmd = van_cmd;
    }

    if (staff_skill && !staff::Verified(reinterpret_cast<const uint8_t*>(sd), staff_index)) {
        SetReason(out_info, FilterReason::kMissingSkillData, false);
        return false;
    }
    // Passives (cmd==0, e.g. 居合 贰), mystic/common skills (b9==1 or wep>15), Switchglaive 转变 (1,2,0x17):
    if (van_cmd == 0u || sd_b9 == 1u || (sd_wep > 15u && !staff_skill) ||
        van_cmd == 1u || van_cmd == 2u || van_cmd == 0x17u) {
        SetReason(out_info, FilterReason::kExemptPassiveOrSpecial, true);
        return true;
    }

    // 5. Leave original IDs 0..15 alone. Native registration is a separate prerequisite.
    const uint32_t group = *reinterpret_cast<const uint32_t*>(fsm + 0xA68u);
    const int32_t wep = b.fn_wep_type_to_skill_wep_id(group);
    if (out_info) {
        out_info->weapon_id = wep;
    }
    if (staff_skill || wep == staff::Owner || group == staff::Group) {
        if (!staff_skill || wep != staff::Owner || group != staff::Group) {
            SetReason(out_info, FilterReason::kInvalidWeaponOrStance, false);
            return false;
        }
    } else if (wep < 0 || wep > 15) {
        SetReason(out_info, FilterReason::kInvalidWeaponOrStance, true);
        return true;
    }

    uintptr_t stance_fsm = fsm;
    if (redirected) {
        const uintptr_t act_comp = *reinterpret_cast<const uintptr_t*>(actor + 0x3B0u);
        if (IsValidUserPtr(act_comp, 0x10u)) {
            const uintptr_t owner_fsm = *reinterpret_cast<const uintptr_t*>(act_comp + 0x08u);
            if (IsValidUserPtr(owner_fsm, 0x860u)) {
                stance_fsm = owner_fsm;
            }
        }
    }
    const int32_t stance = b.fn_stance_to_idx(
        *reinterpret_cast<const int32_t*>(stance_fsm + 0x85Cu));
    if (out_info) {
        out_info->stance_idx = stance;
    }
    if (stance < 0 || stance >= 4 || (staff_skill && stance == 3)) {
        SetReason(out_info, FilterReason::kInvalidWeaponOrStance, !staff_skill);
        return !staff_skill;
    }

    // 6. Resolve combat equipped_skills[23][64][4] buffer (exact same buffer as 0x007B2EDC).
    const uintptr_t player_data = *reinterpret_cast<const uintptr_t*>(actor + 0x3A0u);
    if (!IsValidUserPtr(player_data, 0x2D98u)) {
        SetReason(out_info, FilterReason::kMissingSkillCache, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t comp = b.fn_get_actor_skill_comp(player_data);
    if (!IsValidUserPtr(comp, 0x7E0u)) {
        SetReason(out_info, FilterReason::kMissingSkillCache, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t cache = *reinterpret_cast<const uintptr_t*>(comp + 0x7D8u);
    if (!IsValidUserPtr(cache, 0x7D0u + 23u * 64u * 4u * 2u)) {
        SetReason(out_info, FilterReason::kMissingSkillCache, !staff_skill);
        return !staff_skill;
    }
    const uintptr_t equipped_buf = cache + 0x7D0u;

    const uint16_t cur_code  = *reinterpret_cast<const uint16_t*>(cur_sec1 + 0x0Cu);
    const uint32_t cur_owner = *reinterpret_cast<const uint32_t*>(cur_sec1 + 0xDCu);
    if (out_info) {
        out_info->cur_code = cur_code;
    }

    if (is_dispatcher_site) {
        // SITE 1 (0x005F72BA): Zero-frame dispatcher in StartOrChainAction.
        // The extra zero-frame states are reserved by re_bugs/active_slots.py.
        // Never interpret unrelated action IDs (including passive/finisher commands) as slots.
        uint16_t check_slot = staff_skill ? staff::Command(cur_code)
                                          : LookupCoreDispatcherSlot(wep, cur_code, van_cmd);
        if (staff_skill && !check_slot) {
            SetReason(out_info, FilterReason::kSite1Rejected, false);
            return false;
        }
        if (!staff_skill) switch (cur_code) {
            case 0x6525: case 0x6526: case 0x6527:
                if (wep == 0 && katana22::KatanaEnabled()) check_slot = static_cast<uint16_t>(cur_code - 0x6500u);
                break;
            case 0x6607: // ActiveSlots katana light + forward dodge, same loadout as 0x6507 (all 4 modes)
                if (wep == 0) check_slot = 7;
                break;
            case 0x6507: case 0x650E: case 0x6511: case 0x6515: case 0x6518: case 0x651A: case 0x651B:
            case 0x6523: case 0x6524: case 0x652C: case 0x6534: case 0x6535: case 0x6536:
                check_slot = static_cast<uint16_t>(cur_code - 0x6500u);
                break;
        }
        const uint16_t eq = b.fn_get_equipped_skill_from_buf(equipped_buf, wep, stance, check_slot);
        if (out_info) {
            out_info->check_slot = check_slot;
            out_info->equipped_sk = eq;
        }
        if (eq != req_sk) {
            SetReason(out_info, FilterReason::kSite1Rejected, false);
            return false; // REJECT cross-slot hijack
        }
        // Reset clears the default command only. Recheck a matched local staff slot
        // before starting it. Never apply the local learned list to another player.
        if (staff_skill && *reinterpret_cast<const int32_t*>(actor + 0xAB94u) == 0) {
            const uintptr_t profile = IsValidUserPtr(b.addr_skill_profile, 8u)
                ? *reinterpret_cast<const uintptr_t*>(b.addr_skill_profile) : 0;
            if (!IsValidUserPtr(profile, 8u) || !b.fn_is_skill_learned ||
                !b.fn_is_skill_learned(profile, req_sk)) {
                SetReason(out_info, FilterReason::kSite1Rejected, false);
                return false;
            }
        }
        g_last_dispatched_actor = actor;
        g_last_dispatched_sid = req_sk;
        SetReason(out_info, FilterReason::kSite1Matched, true);
        return true;
    }

    // SITE 2 (0x003D99BD): Animated action transition in EvaluateTransitions.
    // (a) Hatchets shared-entry charge families (0x6287 太山发止, 0x62D7 日月发止):
    // Checked BEFORE cur_owner == req_sk because sec1+0xDC on 0x6287/0x62D7 is Base (0x7AB9/0xA2AB);
    // matching (g_last_dispatched_actor == actor && g_last_dispatched_sid == req_sk) lets Base + 阳 + 阴
    // coexist simultaneously across 3 different slots with zero cross-bleed.
    if (wep == 9 && (cur_code == 0x6287u || cur_code == 0x62D7u)) {
        const bool ok = (g_last_dispatched_actor == actor && g_last_dispatched_sid == req_sk);
        SetReason(
            out_info,
            ok ? FilterReason::kSite2HatchetsMatched : FilterReason::kSite2HatchetsRejected,
            ok);
        return ok;
    }

    // (b) Internal follow-up inside skill's own action (e.g. 小夜时雨 A308) -> always allow.
    if (cur_owner == static_cast<uint32_t>(req_sk)) {
        SetReason(out_info, FilterReason::kSite2SelfOwnerAllowed, true);
        return true;
    }

    // No direct staff gate outside its own skill and the 16 zero-frame dispatchers.
    if (staff_skill) {
        SetReason(out_info, FilterReason::kSite2VanillaSlotRejected, false);
        return false;
    }
    // (c) Vanilla-slot direct shortcut from a non-owner action (1,405 H2b KEEP_VANILLA_ONLY rules):
    // Require skill to actually be equipped in its canonical vanilla command slot.
    const uint16_t eq = b.fn_get_equipped_skill_from_buf(equipped_buf, wep, stance, van_cmd);
    if (out_info) {
        out_info->check_slot = van_cmd;
        out_info->equipped_sk = eq;
    }
    const bool ok = (eq == req_sk);
    SetReason(
        out_info,
        ok ? FilterReason::kSite2VanillaSlotMatched : FilterReason::kSite2VanillaSlotRejected,
        ok);
    return ok;
}

} // namespace

const char* FilterReasonToString(FilterReason reason) noexcept {
    switch (reason) {
        case FilterReason::kNone:                    return "none";
        case FilterReason::kNullOrInvalidPtr:        return "null_or_invalid_ptr";
        case FilterReason::kNonPlayerVtable:         return "non_player_vtable";
        case FilterReason::kNoSkillGate:             return "no_skill_gate";
        case FilterReason::kAiOrNpcActor:            return "ai_or_npc_actor";
        case FilterReason::kMissingSkillData:        return "missing_skill_data";
        case FilterReason::kExemptPassiveOrSpecial:  return "exempt_passive_or_special";
        case FilterReason::kInvalidWeaponOrStance:   return "invalid_weapon_or_stance";
        case FilterReason::kMissingSkillCache:       return "missing_skill_cache";
        case FilterReason::kSite1Matched:            return "site1_matched";
        case FilterReason::kSite1Rejected:           return "site1_rejected";
        case FilterReason::kSite2HatchetsMatched:    return "site2_hatchets_matched";
        case FilterReason::kSite2HatchetsRejected:   return "site2_hatchets_rejected";
        case FilterReason::kSite2SelfOwnerAllowed:   return "site2_self_owner_allowed";
        case FilterReason::kSite2VanillaSlotMatched: return "site2_vanilla_slot_matched";
        case FilterReason::kSite2VanillaSlotRejected:return "site2_vanilla_slot_rejected";
        case FilterReason::kSehExceptionFailOpen:    return "seh_exception_fail_open";
        default:                                     return "unknown";
    }
}

void ResetThreadDispatchState() noexcept {
    g_last_dispatched_actor = 0;
    g_last_dispatched_sid = 0;
}

bool AllowSlotAwareRuleSafe(
    const RuntimeBindings& bindings,
    uintptr_t fsm,
    uintptr_t cur_sec1,
    uintptr_t rule,
    bool is_dispatcher_site,
    FilterDecisionInfo* out_info) noexcept {
    __try {
        return AllowSlotAwareRuleImpl(bindings, fsm, cur_sec1, rule, is_dispatcher_site, out_info);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_info) {
            out_info->evaluated = true;
            out_info->is_dispatcher_site = is_dispatcher_site;
            out_info->reason = FilterReason::kSehExceptionFailOpen;
            out_info->allowed = true;
        }
        return true; // Fail-open: never crash combat on unexpected pointer state
    }
}

void HandleSite1MidHook(
    const RuntimeBindings& bindings,
    SafetyHookContext& ctx,
    FilterDecisionInfo* out_info) noexcept {
    if ((ctx.rax & 0xFFu) == 0u || !IsValidUserPtr(ctx.r15, 0x28u)) {
        return;
    }
    __try {
        const uintptr_t cur_sec1 = *reinterpret_cast<const uintptr_t*>(ctx.r15 + 0x20u);
        if (!AllowSlotAwareRuleImpl(bindings, ctx.rdi, cur_sec1, ctx.r14, /*is_dispatcher_site=*/true, out_info)) {
            ctx.rax &= ~0xFFULL; // force al = 0
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_info) {
            out_info->evaluated = true;
            out_info->is_dispatcher_site = true;
            out_info->reason = FilterReason::kSehExceptionFailOpen;
            out_info->allowed = true;
        }
    }
}

void HandleSite2MidHook(
    const RuntimeBindings& bindings,
    SafetyHookContext& ctx,
    FilterDecisionInfo* out_info) noexcept {
    if ((ctx.rax & 0xFFu) == 0u || !IsValidUserPtr(ctx.rsi, 0xF0u)) {
        return;
    }
    __try {
        const uint8_t layer = static_cast<uint8_t>(ctx.r15 & 0xFFu);
        const uintptr_t cur_obj_addr = ctx.rsi + static_cast<uintptr_t>(layer) * 8u + 0xE8u;
        if (!IsValidUserPtr(cur_obj_addr, 8u)) {
            return;
        }
        const uintptr_t cur_obj = *reinterpret_cast<const uintptr_t*>(cur_obj_addr);
        const uintptr_t cur_sec1 = IsValidUserPtr(cur_obj, 0x28u)
                                       ? *reinterpret_cast<const uintptr_t*>(cur_obj + 0x20u)
                                       : 0u;
        if (!AllowSlotAwareRuleImpl(bindings, ctx.rsi, cur_sec1, ctx.rdi, /*is_dispatcher_site=*/false, out_info)) {
            ctx.rax &= ~0xFFULL; // force al = 0
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_info) {
            out_info->evaluated = true;
            out_info->is_dispatcher_site = false;
            out_info->reason = FilterReason::kSehExceptionFailOpen;
            out_info->allowed = true;
        }
    }
}

} // namespace uss
