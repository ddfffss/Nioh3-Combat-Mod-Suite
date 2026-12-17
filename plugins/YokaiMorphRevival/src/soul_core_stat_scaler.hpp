#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "config_and_catalog.hpp"
#include "owned_soul_core_inventory.hpp"
#include "safetyhook.hpp"
#include "summon_and_reiryoku.hpp"

namespace yokai {

// Exact direct child only. A matching character type or parameter ID alone is insufficient.
[[nodiscard]] bool IsDirectMorphMelee(const SummonReiryokuApi& api, void* player,
                                       uintptr_t raw, uint8_t slot) noexcept;

struct StatScaleMultipliers {
    float hp_mult     = 1.0f; // Scales Physical HP (xmm11) & Elemental HP (xmm10)
    float ki_mult     = 1.0f; // Scales Ki (xmm7) & Max-Ki / Guard (xmm12)
    float status_mult = 1.0f; // Scales Status buildup (xmm13)
};

// Wave 11 per-slot runtime damage telemetry snapshot (lock-free, zero allocation).
struct SlotDamageTelemetry {
    uint64_t hits_total      = 0u;
    uint64_t hits_shot       = 0u;
    uint64_t raw_hp_x10      = 0u;
    uint64_t scaled_hp_x10   = 0u;
    uint64_t raw_ki_x10      = 0u;
    uint64_t scaled_ki_x10   = 0u;
    uint64_t raw_status_x10  = 0u;
    uint64_t scaled_status_x10 = 0u;
};

// Verified Nioh 3 Steam v2.02.0 player active melee weapon snapshot (V4_ENGINE_RE_SPEC.json 2.2):
//   style = *(int32_t*)(pd + 0x2470) & 1
//   styleEquip = pd + 0x590 + style * 0xF70
//   activeMeleeSlot = (*(uint8_t*)(styleEquip + 0xF68) == 0) ? 1 : 0   (PROVED inverted boolean!)
//   weaponInst = styleEquip + activeMeleeSlot * 0xE8
//   activeWeaponAtk = *(int32_t*)(eqStats + 0x24 + activeMeleeSlot * 0x40)
struct ActiveMeleeWeaponStats {
    bool     valid             = false;
    int32_t  style             = 0;
    int32_t  active_melee_slot = 0;
    int32_t  weapon_attack     = 0;
    uint16_t weapon_level      = 0u;
    uint16_t weapon_plus       = 0u;
};

// Reads live player's active equipped melee weapon attack, level, and +value cleanly under SEH.
[[nodiscard]] ActiveMeleeWeaponStats ReadPlayerActiveMeleeWeaponStats(
    void*           local_player,
    Item_GetLevelFn fn_item_get_level = nullptr) noexcept;

// Computes v4.0 2A damage multipliers anchored to active melee weapon progress + SoulCore_CalcAttack
// + real SpecialEffect YAD/perk bonuses, clamped safely to [cfg.soul_core_stat_scale_min, max].
[[nodiscard]] StatScaleMultipliers ComputeSoulCoreStatMultipliers(
    const OwnedSoulCoreItem&      item,
    const PluginConfig&           cfg,
    const ActiveMeleeWeaponStats* weapon_stats = nullptr) noexcept;

[[nodiscard]] float ComputeSoulCorePrimaryDamageMult(
    const OwnedSoulCoreItem&      item,
    const PluginConfig&           cfg,
    const ActiveMeleeWeaponStats* weapon_stats = nullptr) noexcept;

// v4.0 Soul Core 2A Stat Scaler, Yang-Slot-0 Isolation & Kasha Life Drain Engine:
//  1. Midhook OnmyoBox_CalcStat_AfterSlot0_1AB3C44 (0x01AB3C44): injects active cast Soul Core
//     ItemInstance* into ctx.rax -> 100% eliminates Yang-Slot-0 cross-talk AND works even when Yang Slot 0 is empty!
//  2. Midhook MasterDamage_ScaleOutgoingAndDR_7960B5 (0x007960B5): scales local player's ChildSummon
//     (including 2-hop sub-actors like Kasha Wheel a01[291]) and Guardian Spirit (slot 0x1E) outgoing damage.
//  3. Kasha Life Drain: heals local player safely clamped to max_hp whenever a has_life_drain slot deals HP damage!
class SoulCoreStatScaler {
public:
    static constexpr uint32_t    kYokaiSlotBase  = kYokaiChildSlotBase; // childSlot 0x10..0x13 (isolated from vanilla 0x18..0x1B!)
    static constexpr std::size_t kYokaiSlotCount = 4u;                  // childSlot 0x10..0x13
    static constexpr std::size_t kGsSlotIndex    = 4u;                  // childSlot 0x1E
    static constexpr std::size_t kTotalSlots     = 5u;

    void Reset() noexcept;

    // Arms Yang-Slot-0 isolation for an imminent Mod Soul Core cast.
    // Prefers copying 0xF0 raw_item_bytes into stable aligned storage (never dangles if inventory reallocates!),
    // falling back to live_item_ptr when raw bytes aren't supplied.
    void ArmActiveCastItemInstance(
        const void*    live_item_ptr,
        const uint8_t* raw_item_bytes_f0 = nullptr,
        uint32_t       window_ticks      = 30u) noexcept;

    void ClearActiveCastItemInstance() noexcept;

    // Decrements the Yang-Slot-0 isolation cast window each game tick so vanilla Yang Slot 0 casts stay untouched.
    void TickCastWindow() noexcept;

    // Midhook entry at OnmyoBox_CalcStat_AfterSlot0_1AB3C44 (0x01AB3C44).
    // Returns true if ctx.rax was replaced with our active cast Soul Core ItemInstance*.
    bool HandleOnmyoBoxCalcStatAfterSlot0_1AB3C44(SafetyHookContext& ctx) noexcept;

    // Registers multipliers (+ optional Kasha life drain flag) for a cast Yokai ChildSummon in slot 0..3.
    void SetYokaiSlotScaling(
        uint8_t                     slot_0_3,
        uint32_t                    soul_core_id,
        uint32_t                    summon_chara_id,
        const StatScaleMultipliers& mults,
        bool                        has_life_drain = false) noexcept;

    void ClearYokaiSlotScaling(uint8_t slot_0_3) noexcept;

    // Registers multipliers for Ultimate / Classic Guardian Spirit summoned into dedicated slot 0x1E.
    void SetGsSlotScaling(
        uint32_t                    gs_chara_id,
        const StatScaleMultipliers& mults) noexcept;

    void ClearGsSlotScaling() noexcept;

    [[nodiscard]] StatScaleMultipliers GetSlotMultipliers(std::size_t idx) const noexcept;
    [[nodiscard]] bool SlotHasLifeDrain(std::size_t idx) const noexcept;
    [[nodiscard]] SlotDamageTelemetry ReadSlotTelemetry(std::size_t idx) const noexcept;

    // Midhook entry at MasterDamage_ScaleOutgoingAndDR_7960B5 (0x007960B5).
    // Returns true if outgoing damage registers (xmm11/xmm10/xmm7/xmm12/xmm13) were scaled.
    bool HandleMasterDamageMidHook(
        SafetyHookContext&       ctx,
        const SummonReiryokuApi& api,
        void*                    local_player,
        const PluginConfig&      cfg) noexcept;

    // Exposed helper for unit tests: heals local_player safely clamped to [cur_hp, max_hp] (zero heal if dead).
    [[nodiscard]] static uint64_t HealPlayerClamped(void* local_player, uint64_t heal_amount) noexcept;

    // A matched outgoing damage callback is not proof of final HP loss.
    [[nodiscard]] uint64_t SlotDamageObservations(std::size_t idx) const noexcept {
        return idx < kTotalSlots ? slots_[idx].damage_observations.load(std::memory_order_relaxed) : 0u;
    }
    [[nodiscard]] uint64_t TotalHitsScaled() const noexcept {
        return total_hits_scaled_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalSlot0Isolations() const noexcept {
        return total_slot0_isolations_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalKashaHeals() const noexcept {
        return total_kasha_heals_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t TotalKashaHpHealed() const noexcept {
        return total_kasha_hp_healed_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t DiagGsExactSlotMatches() const noexcept {
        return diag_gs_exact_slot_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t DiagGsFallbackMatches() const noexcept {
        return diag_gs_fallback_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] uint64_t DiagGsHitResultMatches() const noexcept {
        return diag_gs_hit_result_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] bool IsCastItemArmed() const noexcept {
        return active_cast_item_ptr_.load(std::memory_order_acquire) != nullptr &&
               active_cast_window_ticks_.load(std::memory_order_acquire) > 0u;
    }

private:
    struct AtomicSlotEntry {
        std::atomic<uint64_t> damage_observations{0u};
        std::atomic<uint64_t> hits_total{0u};
        std::atomic<uint64_t> hits_shot{0u};
        std::atomic<uint64_t> raw_hp_x10{0u};
        std::atomic<uint64_t> scaled_hp_x10{0u};
        std::atomic<uint64_t> raw_ki_x10{0u};
        std::atomic<uint64_t> scaled_ki_x10{0u};
        std::atomic<uint64_t> raw_status_x10{0u};
        std::atomic<uint64_t> scaled_status_x10{0u};
        std::atomic<uint32_t> soul_core_id{0u};
        std::atomic<uint32_t> chara_id{0u};
        std::atomic<float>    hp_mult{1.0f};
        std::atomic<float>    ki_mult{1.0f};
        std::atomic<float>    status_mult{1.0f};
        std::atomic<bool>     has_life_drain{false};
    };

    alignas(16) uint8_t                      active_cast_item_storage_[0xF0]{};
    std::atomic<const void*>                 active_cast_item_ptr_{nullptr};
    std::atomic<uint32_t>                    active_cast_window_ticks_{0u};

    std::array<AtomicSlotEntry, kTotalSlots> slots_{};
    std::atomic<uint64_t>                    total_hits_scaled_{0u};
    std::atomic<uint64_t>                    total_slot0_isolations_{0u};
    std::atomic<uint64_t>                    total_kasha_heals_{0u};
    std::atomic<uint64_t>                    total_kasha_hp_healed_{0u};
    std::atomic<uint64_t>                    diag_gs_exact_slot_{0u};
    std::atomic<uint64_t>                    diag_gs_fallback_{0u};
    std::atomic<uint64_t>                    diag_gs_hit_result_{0u};
};

} // namespace yokai
