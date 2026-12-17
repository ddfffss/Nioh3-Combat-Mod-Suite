#pragma once

#include <cstdint>

#include "safetyhook.hpp"

namespace uss {

// Exact x64 __fastcall calling conventions verified against Nioh3.exe v2.0.2.0 .text
using GetParentActorFn          = uintptr_t(__fastcall*)(uintptr_t actor);
using GetActorSkillCompFn       = uintptr_t(__fastcall*)(uintptr_t player_data);
using WeaponTypeToSkillWepIdFn  = int32_t(__fastcall*)(uint32_t weapon_type);
using StanceToSkillStanceIdxFn  = int32_t(__fastcall*)(int32_t raw_stance);
using GetEquippedSkillFromBufFn = uint16_t(__fastcall*)(uintptr_t equipped_buf, int32_t wep, int32_t stance, uint16_t cmd_slot);
using GetSkillData294Fn         = uintptr_t(__fastcall*)(uintptr_t sd_mgr, uint16_t skill_id);

using IsSkillLearnedFn = uint8_t(__fastcall*)(uintptr_t profile, uint16_t skill_id);

struct RuntimeBindings {
    uintptr_t module_base = 0;
    uintptr_t module_end = 0;
    uintptr_t addr_is_skill_equipped = 0;
    uintptr_t addr_res_manager = 0; // Address of Nioh3.exe global g_ResManager (void**)

    GetParentActorFn          fn_get_parent_actor = nullptr;
    GetActorSkillCompFn       fn_get_actor_skill_comp = nullptr;
    WeaponTypeToSkillWepIdFn  fn_wep_type_to_skill_wep_id = nullptr;
    StanceToSkillStanceIdxFn  fn_stance_to_idx = nullptr;
    GetEquippedSkillFromBufFn fn_get_equipped_skill_from_buf = nullptr;
    GetSkillData294Fn         fn_get_skill_data_294 = nullptr;
    uintptr_t addr_skill_profile = 0;
    IsSkillLearnedFn fn_is_skill_learned = nullptr;

    [[nodiscard]] bool is_ready() const noexcept {
        return addr_is_skill_equipped != 0 &&
               addr_res_manager != 0 &&
               fn_get_parent_actor != nullptr &&
               fn_get_actor_skill_comp != nullptr &&
               fn_wep_type_to_skill_wep_id != nullptr &&
               fn_stance_to_idx != nullptr &&
               fn_get_equipped_skill_from_buf != nullptr &&
               fn_get_skill_data_294 != nullptr;
    }
};

enum class FilterReason : uint8_t {
    kNone = 0,
    kNullOrInvalidPtr,
    kNonPlayerVtable,
    kNoSkillGate,
    kAiOrNpcActor,
    kMissingSkillData,
    kExemptPassiveOrSpecial,
    kInvalidWeaponOrStance,
    kMissingSkillCache,
    kSite1Matched,
    kSite1Rejected,
    kSite2HatchetsMatched,
    kSite2HatchetsRejected,
    kSite2SelfOwnerAllowed,
    kSite2VanillaSlotMatched,
    kSite2VanillaSlotRejected,
    kSehExceptionFailOpen,
};

struct FilterDecisionInfo {
    bool evaluated = false;
    bool allowed = true;
    bool is_dispatcher_site = false;
    FilterReason reason = FilterReason::kNone;
    int32_t weapon_id = -1;
    int32_t stance_idx = -1;
    uint16_t cur_code = 0;
    uint16_t req_sk = 0;
    uint16_t van_cmd = 0;
    uint16_t check_slot = 0;
    uint16_t equipped_sk = 0;
    uintptr_t actor = 0;
};

[[nodiscard]] const char* FilterReasonToString(FilterReason reason) noexcept;

// Reset per-thread last-dispatched Hatchets/shared-entry tracker (for unit tests).
void ResetThreadDispatchState() noexcept;

// Core SEH-guarded slot-aware rule filter shared by Site 1 and Site 2.
// Returns true to ALLOW (keep al==1), false to REJECT (force al=0).
[[nodiscard]] bool AllowSlotAwareRuleSafe(
    const RuntimeBindings& bindings,
    uintptr_t fsm,
    uintptr_t cur_sec1,
    uintptr_t rule,
    bool is_dispatcher_site,
    FilterDecisionInfo* out_info = nullptr) noexcept;

// Exact SafetyHookMid handlers (tested directly in both DLL and standalone unit tests).
void HandleSite1MidHook(
    const RuntimeBindings& bindings,
    SafetyHookContext& ctx,
    FilterDecisionInfo* out_info = nullptr) noexcept;

void HandleSite2MidHook(
    const RuntimeBindings& bindings,
    SafetyHookContext& ctx,
    FilterDecisionInfo* out_info = nullptr) noexcept;

} // namespace uss
