#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "owned_soul_core_inventory.hpp"
#include "v3_ui_shared_state.hpp"

namespace yokai {

struct LoadoutSlotEntry {
    bool     configured   = false; // false -> backward-compatible fallback to vanilla OnmyoBox slot
    uint64_t instance_uid = 0u;
    uint32_t soul_core_id = 0u;

    [[nodiscard]] bool IsEquipped() const noexcept {
        return configured && (instance_uid != 0u || soul_core_id != 0u);
    }
};

struct StyleLoadoutProfile {
    std::array<LoadoutSlotEntry, 3> slots{};
    BurstForm                       burst_form   = BurstForm::Brute;
    uint32_t                        active_gs_id = kUltimateGsAmeNoMitoriId; // v4.0 Default: Ame-no-Mitori (1002)
};

struct LoadoutState {
    // Wave 9 Independent Samurai ([0]) & Ninja ([1]) Style Loadout Profiles
    std::array<StyleLoadoutProfile, 2> styles{};

    // Legacy top-level mirror of styles[Samurai] preserved for backward compatibility
    std::array<LoadoutSlotEntry, 3> slots{};
    BurstForm                       burst_form        = BurstForm::Brute;
    uint32_t                        active_gs_id      = kUltimateGsAmeNoMitoriId; // v4.0 Default: Ame-no-Mitori (1002, 100 Reiryoku)
    GsTriggerMode                   gs_trigger_mode   = GsTriggerMode::DedicatedLtRt;
    bool                            has_hud_overrides = false;
    float                           hud_offset_x      = 0.0f;
    float                           hud_offset_y      = 0.0f;
    float                           hud_scale         = 1.0f;

    [[nodiscard]] const StyleLoadoutProfile& Profile(CombatStyle style) const noexcept {
        return styles[CombatStyleIndex(style)];
    }
    [[nodiscard]] StyleLoadoutProfile& MutableProfile(CombatStyle style) noexcept {
        return styles[CombatStyleIndex(style)];
    }
    void SyncLegacyMirror() noexcept {
        slots        = styles[0].slots;
        burst_form   = styles[0].burst_form;
        active_gs_id = styles[0].active_gs_id;
    }
};

struct ReconcileReport {
    uint32_t kept_exact       = 0u;
    uint32_t rebound_same_id  = 0u;
    uint32_t cleared_unowned  = 0u;
    bool     changed          = false;
};

// Manages persistent atomic JSON storage (`plugins\YokaiMorphRevival_loadout.json`) for the
// v3.0 3-slot Soul Core attunement, M2 Burst Form, M4 Classic Guardian Spirit, and HUD settings.
// Enforces STRICT owned-only reconciliation against OwnedSoulCoreInventory (never unlocks unowned cores!).
class LoadoutStore {
public:
    LoadoutStore() noexcept { ResetToDefaults(); }

    void ResetToDefaults() noexcept;

    [[nodiscard]] bool LoadFromText(std::string_view json_text, std::string* out_err = nullptr);
    [[nodiscard]] bool LoadFromFile(const std::filesystem::path& path, bool* out_found = nullptr, std::string* out_err = nullptr);

    [[nodiscard]] std::string SerializeToJson() const;
    // Atomic save via sibling .tmp file + MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH).
    [[nodiscard]] bool SaveToFileAtomic(const std::filesystem::path& path, std::string* out_err = nullptr) const;

    // Reconciles all configured slots strictly against the live owned Soul Core inventory:
    //  - Exact instance_uid still owned -> keep as-is
    //  - Discarded/fused instance_uid, another owned copy of same soul_core_id exists -> rebind to highest-level copy
    //  - Zero owned copies of soul_core_id -> CLEAR slot (never keep unowned core!)
    ReconcileReport ReconcileWithInventory(const OwnedSoulCoreInventory& inv) noexcept;

    // Strict owned-only equip: returns false if the requested core is NOT owned in `inv`!
    bool EquipSlotOwned(
        CombatStyle                   style,
        uint8_t                       slot_idx,
        uint64_t                      instance_uid,
        uint32_t                      soul_core_id,
        const OwnedSoulCoreInventory& inv) noexcept;
    bool EquipSlotOwned(
        uint8_t                       slot_idx,
        uint64_t                      instance_uid,
        uint32_t                      soul_core_id,
        const OwnedSoulCoreInventory& inv) noexcept;

    bool UnequipSlot(CombatStyle style, uint8_t slot_idx) noexcept;
    bool UnequipSlot(uint8_t slot_idx) noexcept;
    void SetBurstForm(CombatStyle style, BurstForm form) noexcept;
    void SetBurstForm(BurstForm form) noexcept;
    void SetActiveGsId(CombatStyle style, uint32_t gs_id) noexcept;
    void SetActiveGsId(uint32_t gs_id) noexcept;
    void SetGsTriggerMode(GsTriggerMode mode) noexcept;
    void SetHudLayout(float offset_x, float offset_y, float scale) noexcept;

    // Applies a ShrineMenuAction from UiSharedBridge strictly enforcing owned-only rules.
    // Returns true if state changed and should be saved.
    bool ApplyShrineAction(const ShrineMenuAction& action, const OwnedSoulCoreInventory& inv) noexcept;

    [[nodiscard]] const LoadoutState& State() const noexcept { return state_; }
    [[nodiscard]] LoadoutState& MutableState() noexcept { return state_; }
    [[nodiscard]] bool IsDirty() const noexcept { return dirty_; }
    void ClearDirty() noexcept { dirty_ = false; }

private:
    LoadoutState state_{};
    bool         dirty_ = false;
};

} // namespace yokai
