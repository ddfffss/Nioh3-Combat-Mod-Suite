#include "soul_core_stat_scaler.hpp"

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

namespace {

constexpr uint32_t kCharTypeGuardianSpirit = 2u;
constexpr uint32_t kCharTypeChildSummon    = 6u;
constexpr uint32_t kYokaiSlotBase          = SoulCoreStatScaler::kYokaiSlotBase; // 0x10..0x13
constexpr uint32_t kGsDedicatedSlot        = 0x1Eu;

// Pure-C SEH reader for player active melee weapon stats (V4_ENGINE_RE_SPEC.json 2.2)
bool SehReadActiveMeleeWeapon(
    void*                   local_player,
    Item_GetLevelFn         fn_item_get_level,
    ActiveMeleeWeaponStats* out) noexcept {
    __try {
        if (!local_player || !out) {
            return false;
        }
        auto* actor = static_cast<uint8_t*>(local_player);
        auto* pd    = *reinterpret_cast<uint8_t* const*>(actor + 0x3A0u);
        if (!pd) {
            return false;
        }
        const int32_t style = *reinterpret_cast<const int32_t*>(pd + 0x2470u) & 1;
        uint8_t* style_equip = pd + 0x590u + static_cast<std::size_t>(style) * 0xF70u;

        // PROVED inverted boolean (0x002B588D / 0x000F5A97 / 0x002FD2DC / 0x002A2BAD):
        //   byte at styleEquip + 0xF68 != 0 => Slot 0 active; == 0 => Slot 1 active!
        const uint8_t raw_flag = *reinterpret_cast<const uint8_t*>(style_equip + 0xF68u);
        const int32_t active_slot = (raw_flag == 0u) ? 1 : 0;

        uint8_t* weapon_inst = style_equip + static_cast<std::size_t>(active_slot) * 0xE8u;
        uint16_t weapon_level = 0u;
        if (fn_item_get_level) {
            weapon_level = fn_item_get_level(weapon_inst);
        } else {
            weapon_level = *reinterpret_cast<const uint16_t*>(weapon_inst + 0x06u);
        }
        const uint16_t weapon_plus = *reinterpret_cast<const uint16_t*>(weapon_inst + 0x0Au);

        uint8_t* eq_stats = *reinterpret_cast<uint8_t* const*>(pd + 0x2D90u);
        if (!eq_stats) {
            eq_stats = pd + 0x25A8u;
        }
        const int32_t weapon_atk =
            *reinterpret_cast<const int32_t*>(eq_stats + 0x24u + static_cast<std::size_t>(active_slot) * 0x40u);

        if (weapon_atk <= 0 || weapon_atk > 1000000) {
            return false;
        }

        out->valid             = true;
        out->style             = style;
        out->active_melee_slot = active_slot;
        out->weapon_attack     = weapon_atk;
        out->weapon_level      = weapon_level;
        out->weapon_plus       = weapon_plus;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Pure-C SEH safe player heal clamped strictly to max_hp (verified from BurstBreak_OnAttacker_23693A0):
//   pd = *(uint8_t**)(player + 0x3A0)
//   dead_flag = *(uint32_t*)(pd + 0x48) (== 1 when dead)
//   max_hp    = *(uint64_t*)(pd + 0x50)
//   cur_hp    = *(uint64_t*)(pd + 0x58)
uint64_t SehHealPlayerClamped(void* local_player, uint64_t heal_amount) noexcept {
    __try {
        if (!local_player || heal_amount == 0ULL) {
            return 0ULL;
        }
        auto* actor = static_cast<uint8_t*>(local_player);
        auto* pd    = *reinterpret_cast<uint8_t* const*>(actor + 0x3A0u);
        if (!pd) {
            return 0ULL;
        }
        const uint32_t dead_flag = *reinterpret_cast<const uint32_t*>(pd + 0x48u);
        if (dead_flag != 0u) {
            return 0ULL;
        }
        const uint64_t max_hp = *reinterpret_cast<const uint64_t*>(pd + 0x50u);
        const uint64_t cur_hp = *reinterpret_cast<const uint64_t*>(pd + 0x58u);
        if (cur_hp == 0ULL || max_hp == 0ULL || max_hp > 10000000ULL || cur_hp >= max_hp) {
            return 0ULL;
        }
        const uint64_t room   = max_hp - cur_hp;
        const uint64_t actual = (heal_amount < room) ? heal_amount : room;
        *reinterpret_cast<uint64_t*>(pd + 0x58u) = cur_hp + actual;
        return actual;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0ULL;
    }
}

struct ResolvedChildAttacker {
    bool     direct_child = false;
    bool     matched_local_child = false;
    bool     via_hit_result      = false;
    bool     is_shot             = false;
    uint32_t char_type           = 0u;
    uint32_t chara_param_id      = 0u;
    int32_t  matched_slot_idx    = -1; // 0..3 = Yokai slot 0x10..0x13, 4 = GS slot 0x1E, -1 = fallback by chara_id
};

uint64_t ClampFloatToTenths(float v) noexcept {
    if (!(v > 0.0f) || !std::isfinite(v)) {
        return 0u;
    }
    const double scaled = static_cast<double>(v) * 10.0;
    if (scaled >= 1.0e15) {
        return 1000000000000000ULL;
    }
    return static_cast<uint64_t>(std::llround(scaled));
}

void* SehGetParentChar(const uint8_t* ch) noexcept {
    if (!ch || (((*ch) & 0x0Fu) != 0u)) {
        return nullptr;
    }
    const auto* char_logic = *reinterpret_cast<const uint8_t* const*>(ch + 0x3B0u);
    if (!char_logic) {
        return nullptr;
    }
    const auto* action_fsm = *reinterpret_cast<const uint8_t* const*>(char_logic + 0x08u);
    if (!action_fsm) {
        return nullptr;
    }
    return *reinterpret_cast<void* const*>(action_fsm + 0xFF0u);
}

const uint8_t* UnwrapActorOrShotOwner(const uint8_t* raw) noexcept {
    if (!raw) {
        return nullptr;
    }
    const uint8_t tag = (*raw) & 0x0Fu;
    if (tag == 0u) {
        return raw;
    }
    if (tag == 4u) {
        // Shot / Projectile actor -> owner Character* at +0x260 (verified 0x00325F7A)
        const auto* owner = *reinterpret_cast<const uint8_t* const*>(raw + 0x260u);
        if (owner && (((*owner) & 0x0Fu) == 0u)) {
            return owner;
        }
    }
    return nullptr;
}

// Pure-C SEH attacker inspection & exact slot match (supports 2-hop sub-actors like Kasha Wheel a01[291],
// Shot->owner unwrapping, direct slot 0x1E GS match, and HitResult+0x198 GS attribution!)
bool SehInspectLocalChildAttacker(
    const SummonReiryokuApi* api,
    uintptr_t                rsi_attacker,
    uintptr_t                r14_hit_result,
    void*                    local_player,
    ResolvedChildAttacker*   out) noexcept {
    __try {
        if (!local_player || !out) {
            return false;
        }

        // Resolve live slot 0x1E Guardian Spirit child pointer once if API is bound.
        void* p_fsm = nullptr;
        void* gs_slot_child = nullptr;
        if (api && api->fn_get_child_slot_entry && api->fn_get_child_character) {
            const auto* p_logic = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(local_player) + 0x3B0u);
            p_fsm = p_logic ? *reinterpret_cast<void* const*>(p_logic + 0x08u) : nullptr;
            if (p_fsm) {
                void* gs_entry = api->fn_get_child_slot_entry(p_fsm, kGsDedicatedSlot);
                if (gs_entry) {
                    gs_slot_child = api->fn_get_child_character(gs_entry);
                }
            }
        }

        const auto* raw_rsi = reinterpret_cast<const uint8_t*>(rsi_attacker);
        bool is_shot_attacker = (raw_rsi != nullptr && (((*raw_rsi) & 0x0Fu) == 4u));
        const auto* atk = UnwrapActorOrShotOwner(raw_rsi);
        bool from_hit_result = false;
        // Wave 5 GS audit: if MasterDamage resolved rsi to local_player (or null/non-child) while
        // HitResult+0x198 carries our live slot 0x1E Guardian Spirit (or a Shot owned by it), inspect raw +0x198!
        if (r14_hit_result != 0u && gs_slot_child != nullptr &&
            (atk == nullptr || atk == static_cast<const uint8_t*>(local_player))) {
            const auto* hr_raw = *reinterpret_cast<const uint8_t* const*>(
                reinterpret_cast<const uint8_t*>(r14_hit_result) + 0x198u);
            const auto* hr_atk = UnwrapActorOrShotOwner(hr_raw);
            if (hr_atk && (hr_atk == gs_slot_child || SehGetParentChar(hr_atk) == gs_slot_child)) {
                atk = static_cast<const uint8_t*>(gs_slot_child);
                from_hit_result = true;
                is_shot_attacker = (hr_raw != nullptr && (((*hr_raw) & 0x0Fu) == 4u));
            }
        }
        if (!atk) {
            return false;
        }

        const auto* chara_param = *reinterpret_cast<const uint8_t* const*>(atk + 0xE8u);
        if (!chara_param) {
            return false;
        }
        const uint32_t char_type      = *reinterpret_cast<const uint32_t*>(chara_param + 0x80u);
        const uint32_t chara_param_id = *reinterpret_cast<const uint32_t*>(chara_param + 0x00u);

        // Hop 1: direct child summon (parent == local_player)
        // Hop 2: secondary summon sub-actor (e.g. Kasha Wheel a01[291], Ryomen Fire/Water -> parent->parent == local_player)
        void* const parent_char = SehGetParentChar(atk);
        const uint8_t* slot_match_actor = nullptr;
        uint32_t match_char_type        = char_type;
        uint32_t match_chara_param_id   = chara_param_id;

        if (parent_char == local_player) {
            slot_match_actor = atk;
        } else if (parent_char != nullptr) {
            const auto* p_bytes = static_cast<const uint8_t*>(parent_char);
            if (SehGetParentChar(p_bytes) == local_player) {
                slot_match_actor = p_bytes;
                const auto* p_param = *reinterpret_cast<const uint8_t* const*>(p_bytes + 0xE8u);
                if (p_param) {
                    match_char_type      = *reinterpret_cast<const uint32_t*>(p_param + 0x80u);
                    match_chara_param_id = *reinterpret_cast<const uint32_t*>(p_param + 0x00u);
                }
            }
        } else if (gs_slot_child != nullptr && atk == gs_slot_child) {
            // Direct slot 0x1E identity match when ActionFSM+0xFF0 is null on the Guardian Spirit child
            // (strictly rejects non-null foreign parent_char != local_player!).
            slot_match_actor = atk;
            match_char_type  = kCharTypeGuardianSpirit;
        }

        if (!slot_match_actor) {
            return false;
        }
        const bool is_live_gs_slot = (gs_slot_child != nullptr && slot_match_actor == gs_slot_child);
        if (!is_live_gs_slot &&
            match_char_type != kCharTypeChildSummon && match_char_type != kCharTypeGuardianSpirit) {
            return false;
        }

        out->direct_child = (parent_char == local_player && slot_match_actor == raw_rsi);
        out->matched_local_child = true;
        out->via_hit_result      = from_hit_result;
        out->is_shot             = is_shot_attacker;
        out->char_type           = is_live_gs_slot ? kCharTypeGuardianSpirit : match_char_type;
        out->chara_param_id      = match_chara_param_id;
        out->matched_slot_idx    = is_live_gs_slot ? static_cast<int32_t>(SoulCoreStatScaler::kGsSlotIndex) : -1;

        if (out->matched_slot_idx < 0 && p_fsm && api && api->fn_get_child_slot_entry && api->fn_get_child_character) {
            if (match_char_type == kCharTypeChildSummon) {
                for (uint32_t s = 0u; s < 4u; ++s) {
                    void* entry = api->fn_get_child_slot_entry(p_fsm, kYokaiSlotBase + s);
                    if (entry && api->fn_get_child_character(entry) == slot_match_actor) {
                        out->matched_slot_idx = static_cast<int32_t>(s);
                        break;
                    }
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

bool IsDirectMorphMelee(const SummonReiryokuApi& api, void* player,
                         uintptr_t raw, uint8_t slot) noexcept {
    ResolvedChildAttacker info{};
    return slot < SoulCoreStatScaler::kYokaiSlotCount && raw &&
        SehInspectLocalChildAttacker(&api,raw,0,player,&info) &&
        info.matched_local_child && info.direct_child && !info.is_shot &&
        info.char_type==kCharTypeChildSummon && info.matched_slot_idx==slot;
}

ActiveMeleeWeaponStats ReadPlayerActiveMeleeWeaponStats(
    void*           local_player,
    Item_GetLevelFn fn_item_get_level) noexcept {
    ActiveMeleeWeaponStats out{};
    (void)SehReadActiveMeleeWeapon(local_player, fn_item_get_level, &out);
    return out;
}

StatScaleMultipliers ComputeSoulCoreStatMultipliers(
    const OwnedSoulCoreItem&      item,
    const PluginConfig&           cfg,
    const ActiveMeleeWeaponStats* weapon_stats) noexcept {
    StatScaleMultipliers out{};
    if (!cfg.enable_soul_core_stat_scaling) {
        return out;
    }

    const float lo = std::clamp(cfg.soul_core_stat_scale_min, 0.25f, 1.0f);
    const float hi = std::clamp(cfg.soul_core_stat_scale_max, lo, 5.0f);

    // Wave 10 Independently Anchored Monotonic Progression Curve:
    // Eliminates the legacy weapon_atk / (eff_atk * 3.2) self-cancellation so upgrades in
    // Soul Core attack/level, melee weapon attack, rarity, +value, and YAD% all scale monotonically!
    constexpr float kBaselineCoreAtk   = 80.0f;
    constexpr float kBaselineWeaponAtk = 260.0f;
    const uint32_t eff_atk = (item.attack > 0u)
                                 ? item.attack
                                 : ComputeFallbackSoulCoreAttack(item.level, item.plus_value, 0u, item.rarity);
    const float core_ratio = std::clamp(static_cast<float>(eff_atk) / kBaselineCoreAtk, 0.45f, 4.50f);
    const float core_power = std::pow(core_ratio, 0.48f);

    float weapon_anchor = 1.0f;
    if (weapon_stats != nullptr && weapon_stats->valid && weapon_stats->weapon_attack > 0) {
        const float wpn_ratio = std::clamp(static_cast<float>(weapon_stats->weapon_attack) / kBaselineWeaponAtk, 0.50f, 8.00f);
        weapon_anchor = std::pow(wpn_ratio, 0.28f);
    }

    const float rarity_bonus = 0.040f * static_cast<float>(std::min<uint8_t>(item.rarity, 5u));
    const float plus_bonus   = std::min<float>(0.45f, 0.015f * static_cast<float>(item.plus_value));
    const float yad_bonus    = std::clamp(item.yad_perk_bonus_pct / 100.0f, 0.0f, 0.80f);
    const float invest_mult  = 1.0f + rarity_bonus + plus_bonus + yad_bonus;

    const float raw_hp = core_power * weapon_anchor * invest_mult;
    out.hp_mult     = std::clamp(raw_hp, lo, hi);
    out.ki_mult     = std::clamp(1.0f + (out.hp_mult - 1.0f) * 0.45f, lo, std::min(hi, 2.20f));
    out.status_mult = std::clamp(1.0f + (out.hp_mult - 1.0f) * 0.35f, lo, std::min(hi, 1.80f));
    return out;
}

float ComputeSoulCorePrimaryDamageMult(
    const OwnedSoulCoreItem&      item,
    const PluginConfig&           cfg,
    const ActiveMeleeWeaponStats* weapon_stats) noexcept {
    return ComputeSoulCoreStatMultipliers(item, cfg, weapon_stats).hp_mult;
}

uint64_t SoulCoreStatScaler::HealPlayerClamped(void* local_player, uint64_t heal_amount) noexcept {
    return SehHealPlayerClamped(local_player, heal_amount);
}

void SoulCoreStatScaler::Reset() noexcept {
    ClearActiveCastItemInstance();
    for (auto& s : slots_) {
        s.damage_observations.store(0u, std::memory_order_relaxed);
        s.hits_total.store(0u, std::memory_order_relaxed);
        s.hits_shot.store(0u, std::memory_order_relaxed);
        s.raw_hp_x10.store(0u, std::memory_order_relaxed);
        s.scaled_hp_x10.store(0u, std::memory_order_relaxed);
        s.raw_ki_x10.store(0u, std::memory_order_relaxed);
        s.scaled_ki_x10.store(0u, std::memory_order_relaxed);
        s.raw_status_x10.store(0u, std::memory_order_relaxed);
        s.scaled_status_x10.store(0u, std::memory_order_relaxed);
        s.soul_core_id.store(0u, std::memory_order_release);
        s.chara_id.store(0u, std::memory_order_release);
        s.hp_mult.store(1.0f, std::memory_order_release);
        s.ki_mult.store(1.0f, std::memory_order_release);
        s.status_mult.store(1.0f, std::memory_order_release);
        s.has_life_drain.store(false, std::memory_order_release);
    }
    total_hits_scaled_.store(0u, std::memory_order_release);
    total_slot0_isolations_.store(0u, std::memory_order_release);
    total_kasha_heals_.store(0u, std::memory_order_release);
    total_kasha_hp_healed_.store(0u, std::memory_order_release);
    diag_gs_exact_slot_.store(0u, std::memory_order_release);
    diag_gs_fallback_.store(0u, std::memory_order_release);
    diag_gs_hit_result_.store(0u, std::memory_order_release);
}

void SoulCoreStatScaler::ArmActiveCastItemInstance(
    const void*    live_item_ptr,
    const uint8_t* raw_item_bytes_f0,
    uint32_t       window_ticks) noexcept {
    if (window_ticks == 0u) {
        ClearActiveCastItemInstance();
        return;
    }
    if (raw_item_bytes_f0 != nullptr) {
        // Disarm first so readers never observe torn copy
        active_cast_item_ptr_.store(nullptr, std::memory_order_release);
        std::memcpy(active_cast_item_storage_, raw_item_bytes_f0, sizeof(active_cast_item_storage_));
        active_cast_window_ticks_.store(window_ticks, std::memory_order_release);
        active_cast_item_ptr_.store(active_cast_item_storage_, std::memory_order_release);
    } else if (live_item_ptr != nullptr) {
        active_cast_window_ticks_.store(window_ticks, std::memory_order_release);
        active_cast_item_ptr_.store(live_item_ptr, std::memory_order_release);
    } else {
        ClearActiveCastItemInstance();
    }
}

void SoulCoreStatScaler::ClearActiveCastItemInstance() noexcept {
    active_cast_item_ptr_.store(nullptr, std::memory_order_release);
    active_cast_window_ticks_.store(0u, std::memory_order_release);
}

void SoulCoreStatScaler::TickCastWindow() noexcept {
    uint32_t cur = active_cast_window_ticks_.load(std::memory_order_acquire);
    if (cur == 0u) {
        return;
    }
    if (cur == 1u) {
        ClearActiveCastItemInstance();
    } else {
        active_cast_window_ticks_.store(cur - 1u, std::memory_order_release);
    }
}

bool SoulCoreStatScaler::HandleOnmyoBoxCalcStatAfterSlot0_1AB3C44(SafetyHookContext& ctx) noexcept {
    if (active_cast_window_ticks_.load(std::memory_order_acquire) == 0u) {
        return false;
    }
    const void* inst = active_cast_item_ptr_.load(std::memory_order_acquire);
    if (!inst) {
        return false;
    }
    // Verified at Nioh3.exe 0x01AB3C44 (right after `xor edx, edx; call 0x5536F4` for Yang Slot 0):
    // `mov rsi, rax; movzx edx, word ptr [rax]` reads Soul Core ItemInstance* from rax!
    // Injecting our armed Soul Core ItemInstance* works identically whether Yang Slot 0 is occupied OR empty!
    ctx.rax = reinterpret_cast<uintptr_t>(inst);
    total_slot0_isolations_.fetch_add(1u, std::memory_order_relaxed);
    return true;
}

void SoulCoreStatScaler::SetYokaiSlotScaling(
    uint8_t                     slot_0_3,
    uint32_t                    soul_core_id,
    uint32_t                    summon_chara_id,
    const StatScaleMultipliers& mults,
    bool                        has_life_drain) noexcept {
    if (slot_0_3 >= kYokaiSlotCount) {
        return;
    }
    auto& dst = slots_[slot_0_3];
    dst.hits_total.store(0u, std::memory_order_relaxed);
    dst.hits_shot.store(0u, std::memory_order_relaxed);
    dst.raw_hp_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_hp_x10.store(0u, std::memory_order_relaxed);
    dst.raw_ki_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_ki_x10.store(0u, std::memory_order_relaxed);
    dst.raw_status_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_status_x10.store(0u, std::memory_order_relaxed);
    dst.hp_mult.store(mults.hp_mult, std::memory_order_release);
    dst.ki_mult.store(mults.ki_mult, std::memory_order_release);
    dst.status_mult.store(mults.status_mult, std::memory_order_release);
    dst.has_life_drain.store(has_life_drain, std::memory_order_release);
    dst.soul_core_id.store(soul_core_id, std::memory_order_release);
    dst.chara_id.store(summon_chara_id, std::memory_order_release);
}

void SoulCoreStatScaler::ClearYokaiSlotScaling(uint8_t slot_0_3) noexcept {
    if (slot_0_3 >= kYokaiSlotCount) {
        return;
    }
    auto& dst = slots_[slot_0_3];
    dst.chara_id.store(0u, std::memory_order_release);
    dst.soul_core_id.store(0u, std::memory_order_release);
    dst.hp_mult.store(1.0f, std::memory_order_release);
    dst.ki_mult.store(1.0f, std::memory_order_release);
    dst.status_mult.store(1.0f, std::memory_order_release);
    dst.has_life_drain.store(false, std::memory_order_release);
    dst.hits_total.store(0u, std::memory_order_relaxed);
    dst.hits_shot.store(0u, std::memory_order_relaxed);
    dst.raw_hp_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_hp_x10.store(0u, std::memory_order_relaxed);
    dst.raw_ki_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_ki_x10.store(0u, std::memory_order_relaxed);
    dst.raw_status_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_status_x10.store(0u, std::memory_order_relaxed);
}

void SoulCoreStatScaler::SetGsSlotScaling(
    uint32_t                    gs_chara_id,
    const StatScaleMultipliers& mults) noexcept {
    auto& dst = slots_[kGsSlotIndex];
    dst.hits_total.store(0u, std::memory_order_relaxed);
    dst.hits_shot.store(0u, std::memory_order_relaxed);
    dst.raw_hp_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_hp_x10.store(0u, std::memory_order_relaxed);
    dst.raw_ki_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_ki_x10.store(0u, std::memory_order_relaxed);
    dst.raw_status_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_status_x10.store(0u, std::memory_order_relaxed);
    dst.hp_mult.store(mults.hp_mult, std::memory_order_release);
    dst.ki_mult.store(mults.ki_mult, std::memory_order_release);
    dst.status_mult.store(mults.status_mult, std::memory_order_release);
    dst.has_life_drain.store(false, std::memory_order_release);
    dst.soul_core_id.store(0u, std::memory_order_release);
    dst.chara_id.store(gs_chara_id, std::memory_order_release);
}

void SoulCoreStatScaler::ClearGsSlotScaling() noexcept {
    auto& dst = slots_[kGsSlotIndex];
    dst.chara_id.store(0u, std::memory_order_release);
    dst.soul_core_id.store(0u, std::memory_order_release);
    dst.hp_mult.store(1.0f, std::memory_order_release);
    dst.ki_mult.store(1.0f, std::memory_order_release);
    dst.status_mult.store(1.0f, std::memory_order_release);
    dst.has_life_drain.store(false, std::memory_order_release);
    dst.hits_total.store(0u, std::memory_order_relaxed);
    dst.hits_shot.store(0u, std::memory_order_relaxed);
    dst.raw_hp_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_hp_x10.store(0u, std::memory_order_relaxed);
    dst.raw_ki_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_ki_x10.store(0u, std::memory_order_relaxed);
    dst.raw_status_x10.store(0u, std::memory_order_relaxed);
    dst.scaled_status_x10.store(0u, std::memory_order_relaxed);
}

SlotDamageTelemetry SoulCoreStatScaler::ReadSlotTelemetry(std::size_t idx) const noexcept {
    SlotDamageTelemetry out{};
    if (idx < kTotalSlots) {
        const auto& s = slots_[idx];
        out.hits_total        = s.hits_total.load(std::memory_order_relaxed);
        out.hits_shot         = s.hits_shot.load(std::memory_order_relaxed);
        out.raw_hp_x10        = s.raw_hp_x10.load(std::memory_order_relaxed);
        out.scaled_hp_x10     = s.scaled_hp_x10.load(std::memory_order_relaxed);
        out.raw_ki_x10        = s.raw_ki_x10.load(std::memory_order_relaxed);
        out.scaled_ki_x10     = s.scaled_ki_x10.load(std::memory_order_relaxed);
        out.raw_status_x10    = s.raw_status_x10.load(std::memory_order_relaxed);
        out.scaled_status_x10 = s.scaled_status_x10.load(std::memory_order_relaxed);
    }
    return out;
}

StatScaleMultipliers SoulCoreStatScaler::GetSlotMultipliers(std::size_t idx) const noexcept {
    StatScaleMultipliers out{};
    if (idx < kTotalSlots) {
        out.hp_mult     = slots_[idx].hp_mult.load(std::memory_order_acquire);
        out.ki_mult     = slots_[idx].ki_mult.load(std::memory_order_acquire);
        out.status_mult = slots_[idx].status_mult.load(std::memory_order_acquire);
    }
    return out;
}

bool SoulCoreStatScaler::SlotHasLifeDrain(std::size_t idx) const noexcept {
    return (idx < kTotalSlots) ? slots_[idx].has_life_drain.load(std::memory_order_acquire) : false;
}

bool SoulCoreStatScaler::HandleMasterDamageMidHook(
    SafetyHookContext&       ctx,
    const SummonReiryokuApi& api,
    void*                    local_player,
    const PluginConfig&      cfg) noexcept {
    if (!local_player) {
        return false;
    }

    ResolvedChildAttacker info{};
    if (!SehInspectLocalChildAttacker(&api, ctx.rsi, ctx.r14, local_player, &info) || !info.matched_local_child) {
        return false;
    }

    int32_t slot_idx = info.matched_slot_idx;
    if (slot_idx < 0) {
        if (info.char_type == kCharTypeGuardianSpirit) {
            if (slots_[kGsSlotIndex].chara_id.load(std::memory_order_acquire) == info.chara_param_id &&
                info.chara_param_id != 0u) {
                slot_idx = static_cast<int32_t>(kGsSlotIndex);
            }
        } else if (info.chara_param_id != 0u) {
            for (std::size_t s = 0u; s < kYokaiSlotCount; ++s) {
                if (slots_[s].chara_id.load(std::memory_order_acquire) == info.chara_param_id) {
                    slot_idx = static_cast<int32_t>(s);
                    break;
                }
            }
        }
    }

    if (slot_idx < 0 || static_cast<std::size_t>(slot_idx) >= kTotalSlots) {
        return false;
    }

    auto& entry = slots_[static_cast<std::size_t>(slot_idx)];
    if (entry.chara_id.load(std::memory_order_acquire) == 0u) {
        return false;
    }

    if (entry.chara_id.load(std::memory_order_acquire) == info.chara_param_id) {
        entry.damage_observations.fetch_add(1u, std::memory_order_relaxed);
        if (static_cast<std::size_t>(slot_idx) == kGsSlotIndex) {
            if (info.via_hit_result) {
                diag_gs_hit_result_.fetch_add(1u, std::memory_order_relaxed);
            } else if (info.matched_slot_idx == static_cast<int32_t>(kGsSlotIndex)) {
                diag_gs_exact_slot_.fetch_add(1u, std::memory_order_relaxed);
            } else {
                diag_gs_fallback_.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }
    const float raw_hp     = std::max(0.0f, ctx.xmm11.f32[0]) + std::max(0.0f, ctx.xmm10.f32[0]);
    const float raw_ki     = std::max(0.0f, ctx.xmm7.f32[0]);
    const float raw_status = std::max(0.0f, ctx.xmm13.f32[0]);

    bool scaled = false;
    if (cfg.enable_soul_core_stat_scaling) {
        const float lo   = std::clamp(cfg.soul_core_stat_scale_min, 0.25f, 1.0f);
        const float hi   = std::clamp(cfg.soul_core_stat_scale_max, lo, 5.0f);
        const float hp_m = std::clamp(entry.hp_mult.load(std::memory_order_acquire), lo, hi);
        const float ki_m = std::clamp(entry.ki_mult.load(std::memory_order_acquire), lo, hi);
        const float st_m = std::clamp(entry.status_mult.load(std::memory_order_acquire), lo, hi);

        // MasterDamage_ScaleOutgoingAndDR_7960B5 verified mutable registers:
        //   xmm11 = PhysHP, xmm10 = ElemHP, xmm7 = Ki, xmm12 = MaxKi/Guard, xmm13 = Status
        ctx.xmm11.f32[0] *= hp_m;
        ctx.xmm10.f32[0] *= hp_m;
        ctx.xmm7.f32[0]  *= ki_m;
        ctx.xmm12.f32[0] *= ki_m;
        ctx.xmm13.f32[0] *= st_m;
        total_hits_scaled_.fetch_add(1u, std::memory_order_relaxed);
        scaled = true;
    }

    const float scaled_hp     = std::max(0.0f, ctx.xmm11.f32[0]) + std::max(0.0f, ctx.xmm10.f32[0]);
    const float scaled_ki     = std::max(0.0f, ctx.xmm7.f32[0]);
    const float scaled_status = std::max(0.0f, ctx.xmm13.f32[0]);

    entry.hits_total.fetch_add(1u, std::memory_order_relaxed);
    if (info.is_shot) {
        entry.hits_shot.fetch_add(1u, std::memory_order_relaxed);
    }
    entry.raw_hp_x10.fetch_add(ClampFloatToTenths(raw_hp), std::memory_order_relaxed);
    entry.scaled_hp_x10.fetch_add(ClampFloatToTenths(scaled_hp), std::memory_order_relaxed);
    entry.raw_ki_x10.fetch_add(ClampFloatToTenths(raw_ki), std::memory_order_relaxed);
    entry.scaled_ki_x10.fetch_add(ClampFloatToTenths(scaled_ki), std::memory_order_relaxed);
    entry.raw_status_x10.fetch_add(ClampFloatToTenths(raw_status), std::memory_order_relaxed);
    entry.scaled_status_x10.fetch_add(ClampFloatToTenths(scaled_status), std::memory_order_relaxed);

    // v4.0 Kasha Life Drain on Hit (has_kasha_life_drain -> heal player safely clamped to max_hp!)
    if (entry.has_life_drain.load(std::memory_order_acquire) && cfg.kasha_life_drain_pct > 0.0f) {
        const float hp_dmg = std::max(0.0f, ctx.xmm11.f32[0]) + std::max(0.0f, ctx.xmm10.f32[0]);
        if (hp_dmg > 0.0f) {
            const uint64_t heal_req = std::max<uint64_t>(
                15ULL,
                static_cast<uint64_t>(std::lround(static_cast<double>(hp_dmg) * static_cast<double>(cfg.kasha_life_drain_pct))));
            const uint64_t healed = SehHealPlayerClamped(local_player, heal_req);
            if (healed > 0ULL) {
                total_kasha_heals_.fetch_add(1u, std::memory_order_relaxed);
                total_kasha_hp_healed_.fetch_add(healed, std::memory_order_relaxed);
            }
        }
    }

    return scaled;
}

} // namespace yokai
