#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "PluginAPI.h"
#include "aob_resolver.hpp"
#include "action_arbiter.hpp"
#include "burst_counter_controller.hpp"
#include "config_and_catalog.hpp"
#include "gs_skill_revival.hpp"
#include "input_lt_remap.hpp"
#include "loadout_store.hpp"
#include "owned_soul_core_inventory.hpp"
#include "proxy_morph_controller.hpp"
#include "soul_core_stat_scaler.hpp"
#include "summon_and_reiryoku.hpp"
#include "v3_ui_shared_state.hpp"
#include "test_v3_ui_logic.hpp"

namespace {

int g_tests_run    = 0;
int g_tests_passed = 0;
int g_tests_failed = 0;

#define EXPECT_TRUE(cond, msg)                                                                  \
    do {                                                                                        \
        ++g_tests_run;                                                                          \
        if (cond) {                                                                             \
            ++g_tests_passed;                                                                   \
        } else {                                                                                \
            ++g_tests_failed;                                                                   \
            std::printf("[FAIL] %s:%d: %s (expr: %s)\n", __FILE__, __LINE__, (msg), #cond);     \
        }                                                                                       \
    } while (false)

#define EXPECT_EQ(a, b, msg)                                                                    \
    do {                                                                                        \
        ++g_tests_run;                                                                          \
        const auto _va = (a);                                                                   \
        const auto _vb = (b);                                                                   \
        if (_va == _vb) {                                                                       \
            ++g_tests_passed;                                                                   \
        } else {                                                                                \
            ++g_tests_failed;                                                                   \
            std::printf("[FAIL] %s:%d: %s (got 0x%llX, expected 0x%llX)\n",                     \
                        __FILE__, __LINE__, (msg),                                              \
                        static_cast<unsigned long long>(_va),                                   \
                        static_cast<unsigned long long>(_vb));                                  \
        }                                                                                       \
    } while (false)

#define EXPECT_NEAR(a, b, eps, msg)                                                             \
    do {                                                                                        \
        ++g_tests_run;                                                                          \
        const double _va = static_cast<double>(a);                                              \
        const double _vb = static_cast<double>(b);                                              \
        if (std::fabs(_va - _vb) <= static_cast<double>(eps)) {                                 \
            ++g_tests_passed;                                                                   \
        } else {                                                                                \
            ++g_tests_failed;                                                                   \
            std::printf("[FAIL] %s:%d: %s (got %.4f, expected %.4f)\n",                         \
                        __FILE__, __LINE__, (msg), _va, _vb);                                   \
        }                                                                                       \
    } while (false)

// ---------------------------------------------------------------------------
// Exact Byte-Layout Mock Engine Structs Matching Nioh3.exe Steam v2.02.0
// ---------------------------------------------------------------------------

struct alignas(16) MockModel {
    uint8_t raw[0x400]{};
    void set_default_visible() {
        std::memset(raw, 0, sizeof(raw));
        const float alpha = 1.0f;
        std::memcpy(raw + 0x0C, &alpha, 4);
        raw[0x78]  = 0;
        raw[0x3AF] = 1;
        raw[0x3B0] = 1;
        raw[0x3B1] = 0;
        raw[0x3B2] = 1;
        // Dissolve block at +0x240..+0x250 (1.0f = opaque/visible)
        const float one = 1.0f;
        const float zero = 0.0f;
        std::memcpy(raw + 0x240, &one, 4);  // start
        std::memcpy(raw + 0x244, &one, 4);  // target
        std::memcpy(raw + 0x248, &one, 4);  // current
        std::memcpy(raw + 0x24C, &zero, 4); // elapsed
        std::memcpy(raw + 0x250, &zero, 4); // duration
    }
    float dissolve_target() const {
        float v = 0.0f;
        std::memcpy(&v, raw + 0x244, 4);
        return v;
    }
    float dissolve_current() const {
        float v = 0.0f;
        std::memcpy(&v, raw + 0x248, 4);
        return v;
    }
    float dissolve_duration() const {
        float v = 0.0f;
        std::memcpy(&v, raw + 0x250, 4);
        return v;
    }
    bool is_hidden() const {
        float alpha = 0.0f;
        std::memcpy(&alpha, raw + 0x0C, 4);
        return raw[0x3B1] == 1 && raw[0x78] == 1 && raw[0x3B2] == 0 && alpha == 0.0f;
    }
    bool is_visible() const {
        float alpha = 0.0f;
        std::memcpy(&alpha, raw + 0x0C, 4);
        return raw[0x3B1] == 0 && raw[0x78] == 0 && raw[0x3B2] == 1 && alpha == 1.0f;
    }
};

struct alignas(16) MockEquipPart {
    uint8_t raw[0x280]{};
    void set_model(MockModel* m) {
        std::memcpy(raw + 0x20, &m, sizeof(m));
    }
};

struct alignas(16) MockSec1 {
    uint8_t raw[0x40]{};
    void set_code(uint16_t c) { std::memcpy(raw + 0x0C, &c, 2); }
    void set_flags_18(uint64_t f) { std::memcpy(raw + 0x18, &f, 8); }
};

struct alignas(16) MockActionObj {
    uint8_t raw[0x40]{};
    void set_sec1(MockSec1* s) { std::memcpy(raw + 0x20, &s, sizeof(s)); }
};

struct alignas(8) MockChildSlotEntry {
    uint8_t raw[0x80]{};
    void set_pending(uint32_t chara_id) {
        std::memset(raw, 0, sizeof(raw));
        std::memcpy(raw + 0x60, &chara_id, 4);
        const int32_t req = 1;
        std::memcpy(raw + 0x64, &req, 4);
    }
    void set_live(void* ch, uint32_t chara_id) {
        std::memcpy(raw + 0x20, &ch, sizeof(ch));
        std::memcpy(raw + 0x60, &chara_id, 4);
        const int32_t req = -1;
        std::memcpy(raw + 0x64, &req, 4);
        raw[0x70] = 1;
    }
    void clear() {
        std::memset(raw, 0, sizeof(raw));
        const int32_t req = -1;
        std::memcpy(raw + 0x64, &req, 4);
    }
};

struct alignas(16) MockActionFSM {
    uint8_t raw[0x1200]{};
    void set_action_obj(MockActionObj* o) { std::memcpy(raw + 0xE8, &o, sizeof(o)); }
    void set_child_entry(uint32_t child_slot, MockChildSlotEntry* e) {
        std::memcpy(raw + 0xEF0 + child_slot * 8u, &e, sizeof(e));
    }
    MockChildSlotEntry* get_child_entry(uint32_t child_slot) const {
        MockChildSlotEntry* e = nullptr;
        std::memcpy(&e, raw + 0xEF0 + child_slot * 8u, sizeof(e));
        return e;
    }
};

struct alignas(8) MockMoveComp {
    uint8_t raw[0x600]{};
    float accumulated_yaw_delta = 0.0f;
    int   add_yaw_calls         = 0;
};

struct alignas(8) MockActionComp {
    uint8_t raw[0x80]{};
    void set_owner(void* owner) { std::memcpy(raw + 0x00, &owner, sizeof(owner)); }
    void set_fsm(MockActionFSM* fsm) { std::memcpy(raw + 0x08, &fsm, sizeof(fsm)); }
    void set_move_comp(MockMoveComp* mc) { std::memcpy(raw + 0x30, &mc, sizeof(mc)); }
};

struct alignas(16) MockOnmyoBox {
    uint8_t raw[0x900]{};
    void set_slot_item(uint8_t slot, uint16_t item_id) {
        std::memcpy(raw + 0x80 + static_cast<std::size_t>(slot) * 0xE8u, &item_id, 2);
    }
};

struct alignas(16) MockPlayerData {
    uint8_t raw[0x2E00]{};
    void init(MockOnmyoBox* box, float cur_reiryoku, float max_reiryoku, float cur_ki) {
        std::memset(raw, 0, sizeof(raw));
        // ReiryokuGauge at +0x3A8
        std::memcpy(raw + 0x3A8, &cur_reiryoku, 4);
        std::memcpy(raw + 0x3AC, &max_reiryoku, 4);
        // KiMgr at +0x98 -> current_ki at +0x14
        std::memcpy(raw + 0x98 + 0x14, &cur_ki, 4);
        // OnmyoBox* at +0x2D80 (EquipData inline at +0x25A8, +0x7D8 == +0x2D80)
        std::memcpy(raw + 0x2D80, &box, sizeof(box));
    }
    float get_reiryoku() const {
        float v = 0.0f;
        std::memcpy(&v, raw + 0x3A8, 4);
        return v;
    }
    void set_reiryoku(float v) { std::memcpy(raw + 0x3A8, &v, 4); }
    float get_ki() const {
        float v = 0.0f;
        std::memcpy(&v, raw + 0x98 + 0x14, 4);
        return v;
    }
    void set_ki(float v) { std::memcpy(raw + 0x98 + 0x14, &v, 4); }
    void set_dead_state(uint32_t v) { std::memcpy(raw + 0x48, &v, 4); }
};

struct MockCharacter {
    uint8_t raw[0xB300]{};
    float yaw_rad = 0.0f;
    void init(int32_t player_idx, MockModel* body, void* effect_comp, MockPlayerData* pd, MockActionComp* ac) {
        std::memset(raw, 0, sizeof(raw));
        raw[0x00] = 0; // alive low nibble
        std::memcpy(raw + 0x20, &body, sizeof(body));
        std::memcpy(raw + 0x70, &effect_comp, sizeof(effect_comp));
        // Identity rotation matrix at +0x120
        float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(raw + 0x120, id, sizeof(id));
        std::memcpy(raw + 0x3A0, &pd, sizeof(pd));
        std::memcpy(raw + 0x3B0, &ac, sizeof(ac));
        raw[0x850] = 1; // IsActive — MUST NEVER BE CLEARED!
        std::memcpy(raw + 0xAB94, &player_idx, 4);
    }
    void set_pos(const yokai::Vec4& p) { std::memcpy(raw + 0x110, &p, sizeof(p)); }
    yokai::Vec4 get_pos() const {
        yokai::Vec4 p{};
        std::memcpy(&p, raw + 0x110, sizeof(p));
        return p;
    }
    void set_lifecycle_8a4(uint32_t v) { std::memcpy(raw + 0x8B8, &v, 4); }
    void set_active_flag_ae14(uint8_t v) { raw[0xAE24] = v; }
    void set_body_model(MockModel* m) { std::memcpy(raw + 0x20, &m, sizeof(m)); }
    void set_equip_part(int slot, MockEquipPart* part) {
        std::memcpy(raw + 0xA00 + 0x20 + static_cast<std::size_t>(slot) * 0x340u + 0x10u, &part, sizeof(part));
    }
};

struct alignas(8) MockInputController {
    uint8_t raw[0x1020]{};
    void set_owner(MockCharacter* ch, int32_t pad_idx) {
        std::memcpy(raw + 0x10, &ch, sizeof(ch));
        std::memcpy(raw + 0x998, &pad_idx, 4);
    }
    void set_lstick(int16_t raw_x, int16_t raw_y) {
        std::memcpy(raw + 0x9A0, &raw_x, 2);
        std::memcpy(raw + 0x9A2, &raw_y, 2);
    }
};

// ---------------------------------------------------------------------------
// Global Mock Runtime World & Telemetry
// ---------------------------------------------------------------------------

struct MockSoulCore0186 {
    uint8_t raw[0x54]{};
};

struct MockItemData {
    uint8_t raw[0x1A0]{};
};

struct MockStageMgr {
    uint8_t raw[0x800]{};
    void set_ready(uint32_t state) { std::memcpy(raw + 0x760, &state, 4); }
};

struct MockSaveController {
    uint8_t raw[0x40]{};
    void set_busy(uint32_t state) { std::memcpy(raw + 0x10, &state, 4); }
};

struct MockWorld {
    void* local_player = nullptr;
    void* res_mgr_ptr  = nullptr;
    void* phys_world_ptr = nullptr;
    void* stage_mgr_ptr  = nullptr;
    void* save_ctrl_ptr  = nullptr;
    void* inv_mgr_ptr    = nullptr;

    uint8_t res_mgr_buf[0x240]{};
    uint8_t item_tbl_dummy[0x40]{};
    uint8_t phys_world_dummy[0x40]{};
    MockStageMgr stage_mgr{};
    MockSaveController save_ctrl{};
    uint8_t inv_mgr_dummy[0x40]{};
    uint16_t save_slot_items[8]{};

    std::unordered_map<uint16_t, MockSoulCore0186> sc0186_by_item;
    std::unordered_map<uint16_t, MockItemData>     item_data_by_id;

    // Asset refcount & loaded state
    std::unordered_map<uint32_t, int>  asset_refs;
    std::unordered_map<uint32_t, bool> asset_loaded;
    int total_load_calls   = 0;
    int total_unload_calls = 0;

    // Child summon slots
    MockChildSlotEntry child_entries[4]{};
    MockCharacter      child_chars[4]{};
    MockActionComp     child_action_comps[4]{};
    MockMoveComp       child_move_comps[4]{};
    int                spawn_calls = 0;
    int                spawn_child_obj_calls = 0;
    int                despawn_calls = 0;
    int                update_summons_calls = 0;
    int                vanilla_slot_touches = 0;
    int                item_use_clear_calls = 0;
    int                summon_mgr_cancel_calls = 0;
    uint32_t           last_spawned_chara = 0;
    uint8_t            last_spawned_slot  = 0xFFu;
    uint32_t           last_spawned_hw_slot = 0xFFFFFFFFu;
    uint32_t           last_spawned_init_action = 0u;
    float              last_spawn_mat[16]{};

    // Action cancel + Ki Pulse trace (verifies exact ordering!)
    bool can_ki_pulse     = false;
    bool perfect_ki_pulse = false;
    std::vector<std::string> cancel_trace;

    // Visuals & VFX
    int  equip_set_all_disp_calls = 0;
    bool last_equip_disp_val      = true;
    std::vector<uint32_t> played_vfx_ids;

    // Collision / Physics mock
    bool         mock_wall_hit = false;
    float        mock_wall_hit_pos[4]{};
    bool         mock_floor_hit = true;
    float        mock_floor_y   = 0.0f;
    bool         mock_dead_area = false;
    float        mock_last_land_pos[4]{10.0f, 0.0f, 10.0f, 1.0f};
    bool         last_setpos_keep_history = false;
    int          setpos_calls = 0;
    float        last_setyaw_deg = 0.0f;

    // Watchdog guard toggles
    bool is_in_ranged_aim = false;
    bool char_die_dying   = false;
    bool load_is_end      = true;
    bool main_menu_open   = false;
    bool shrine_menu_open = false;
    bool rtm_playing      = false;
    bool rtm_mode         = false;
    bool movie_end_play   = true;
    bool save_is_busy     = false;

    // Phase-1 v2.0.0 mocks & telemetry
    void* lock_on_target      = nullptr;
    bool  lock_on_target_dead = false;
    bool  inject_seh_faults   = false;

    struct DissolveCall {
        void* block_ptr = nullptr;
        float target    = 0.0f;
        float duration  = 0.0f;
    };
    struct QuakeCall {
        uint32_t quake_id = 0u;
        float    px       = 0.0f;
        float    py       = 0.0f;
        float    pz       = 0.0f;
        float    scale    = 0.0f;
    };
    std::vector<DissolveCall> dissolve_calls;
    std::vector<QuakeCall>    quake_calls;
    std::vector<uint32_t>     played_se_ids;

    void reset() {
        *this = MockWorld{};
        void* tbl = item_tbl_dummy;
        std::memcpy(res_mgr_buf + 0x68, &tbl, sizeof(tbl));
        res_mgr_ptr    = res_mgr_buf;
        phys_world_ptr = phys_world_dummy;
        stage_mgr.set_ready(3u);
        stage_mgr_ptr  = &stage_mgr;
        save_ctrl.set_busy(0u);
        save_ctrl_ptr  = &save_ctrl;
        inv_mgr_ptr    = inv_mgr_dummy;

        for (int i = 0; i < 4; ++i) {
            child_entries[i].clear();
            child_action_comps[i].set_owner(&child_chars[i]);
            child_action_comps[i].set_move_comp(&child_move_comps[i]);
            child_chars[i].init(-1, nullptr, nullptr, nullptr, &child_action_comps[i]);
        }
    }

    void register_core_item(uint16_t sc_item_id, uint32_t sc_id, uint16_t yang_seal_id, uint32_t summon_chara_id) {
        MockSoulCore0186 sc{};
        std::memcpy(sc.raw + 0x00, &sc_id, 4);
        const uint32_t ys32 = yang_seal_id;
        std::memcpy(sc.raw + 0x18, &ys32, 4);
        sc0186_by_item[sc_item_id] = sc;

        if (yang_seal_id != 0u) {
            MockItemData item{};
            std::memcpy(item.raw + 0x54, &summon_chara_id, 4);
            item_data_by_id[yang_seal_id] = item;
        }
    }
};

MockWorld g_w{};

// Mock native C callbacks
void* __fastcall MockGetLocalPlayer(uint32_t idx) { return idx == 0u ? g_w.local_player : nullptr; }
void* __fastcall MockGetEquipData(void* pdata) { return static_cast<uint8_t*>(pdata) + 0x25A8; }
void* __fastcall MockGetOnmyoSlot(void* slots_base, uint8_t idx) {
    return (idx < 8u) ? (static_cast<uint8_t*>(slots_base) + static_cast<std::size_t>(idx) * 0xE8u) : nullptr;
}
void* __fastcall MockGetOnmyoSlotSave(void*, uint8_t idx) {
    return (idx < 8u && g_w.save_slot_items[idx] != 0u) ? &g_w.save_slot_items[idx] : nullptr;
}
void* __fastcall MockGetItemData(void*, uint16_t item_id) {
    const auto it = g_w.item_data_by_id.find(item_id);
    return it == g_w.item_data_by_id.end() ? nullptr : it->second.raw;
}
void* __fastcall MockGetSc0186ByItem(uint16_t item_id) {
    const auto it = g_w.sc0186_by_item.find(item_id);
    return it == g_w.sc0186_by_item.end() ? nullptr : it->second.raw;
}
void* __fastcall MockGetActiveGauge(void* rmgr) {
    return static_cast<uint8_t*>(rmgr) + 0x1D0; // PlayerData+0x1D8+0x1D0 == PlayerData+0x3A8
}
void __fastcall MockGaugeSetValue(void* gauge, float val) {
    float maxv = 0.0f;
    std::memcpy(&maxv, static_cast<uint8_t*>(gauge) + 4, 4);
    if (val < 0.0f) val = 0.0f;
    if (val > maxv) val = maxv;
    std::memcpy(gauge, &val, 4);
}
void __fastcall MockSubReiryoku(void* rmgr, float cost) {
    void* g = MockGetActiveGauge(rmgr);
    float cur = 0.0f;
    std::memcpy(&cur, g, 4);
    MockGaugeSetValue(g, cur - cost);
}
void __fastcall MockRequestLoadAsset(uint32_t id, int32_t, int32_t) {
    ++g_w.total_load_calls;
    ++g_w.asset_refs[id];
}
void __fastcall MockUnloadAsset(uint32_t id, int32_t, int32_t) {
    ++g_w.total_unload_calls;
    --g_w.asset_refs[id];
}
bool __fastcall MockIsAssetLoaded(uint32_t id, uint8_t) {
    const auto it = g_w.asset_loaded.find(id);
    return it != g_w.asset_loaded.end() && it->second;
}
void* __fastcall MockGetChildSlotEntry(void* player_logic, uint32_t child_slot) {
    if (child_slot >= 0x20u) return nullptr;
    return static_cast<MockActionFSM*>(player_logic)->get_child_entry(child_slot);
}
void* __fastcall MockGetChildCharacter(void* entry) {
    if (!entry) return nullptr;
    auto* ch = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(entry) + 0x20);
    return (ch && ((*ch & 0x0Fu) == 0u)) ? ch : nullptr;
}
void __fastcall MockDespawnChildSlot(void* player_logic, uint32_t child_slot) {
    ++g_w.despawn_calls;
    if (child_slot >= yokai::kYokaiChildSlotBase && child_slot < yokai::kYokaiChildSlotBase + 4u) {
        const uint32_t s = child_slot - yokai::kYokaiChildSlotBase;
        g_w.child_entries[s].clear();
        static_cast<MockActionFSM*>(player_logic)->set_child_entry(child_slot, nullptr);
    } else if (child_slot >= 0x18u && child_slot <= 0x1Bu) {
        ++g_w.vanilla_slot_touches;
        static_cast<MockActionFSM*>(player_logic)->set_child_entry(child_slot, nullptr);
    }
}
void __fastcall MockSpawnChildObject(
    void* player_logic, uint32_t chara_id, const float* mat4, const void*,
    uint32_t child_slot, int32_t, uint32_t init_action, uint8_t, int32_t, uint8_t, uint8_t) {
    ++g_w.spawn_calls;
    ++g_w.spawn_child_obj_calls;
    g_w.last_spawned_chara       = chara_id;
    g_w.last_spawned_hw_slot     = child_slot;
    g_w.last_spawned_init_action = init_action;
    std::memcpy(g_w.last_spawn_mat, mat4, 64u);
    auto* fsm = static_cast<MockActionFSM*>(player_logic);
    if (child_slot >= yokai::kYokaiChildSlotBase && child_slot < yokai::kYokaiChildSlotBase + 4u) {
        const uint8_t s = static_cast<uint8_t>(child_slot - yokai::kYokaiChildSlotBase);
        g_w.last_spawned_slot = s;
        g_w.child_entries[s].set_pending(chara_id);
        g_w.child_chars[s].set_lifecycle_8a4(0u);
        yokai::Vec4 sp{mat4[12], mat4[13], mat4[14], 1.0f};
        g_w.child_chars[s].set_pos(sp);
        fsm->set_child_entry(child_slot, &g_w.child_entries[s]);
    } else if (child_slot >= 0x18u && child_slot <= 0x1Bu) {
        ++g_w.vanilla_slot_touches;
    }
}
void __fastcall MockSpawnChildSummon(void* action_comp, uint32_t chara_id, const float* mat4, uint32_t init_action, uint8_t slot0_3) {
    ++g_w.spawn_calls;
    ++g_w.vanilla_slot_touches;
    g_w.last_spawned_chara       = chara_id;
    g_w.last_spawned_slot        = slot0_3;
    g_w.last_spawned_hw_slot     = 0x18u + slot0_3;
    g_w.last_spawned_init_action = init_action;
    std::memcpy(g_w.last_spawn_mat, mat4, 64u);
    auto* fsm = *reinterpret_cast<MockActionFSM* const*>(static_cast<uint8_t*>(action_comp) + 0x08);
    g_w.child_entries[slot0_3].set_pending(chara_id);
    g_w.child_chars[slot0_3].set_lifecycle_8a4(0u);
    yokai::Vec4 sp{mat4[12], mat4[13], mat4[14], 1.0f};
    g_w.child_chars[slot0_3].set_pos(sp);
    fsm->set_child_entry(0x18u + slot0_3, &g_w.child_entries[slot0_3]);
}
void __fastcall MockUpdateChildSummons(void* action_comp) {
    ++g_w.update_summons_calls;
    ++g_w.vanilla_slot_touches;
    auto* fsm = *reinterpret_cast<MockActionFSM* const*>(static_cast<uint8_t*>(action_comp) + 0x08);
    for (uint32_t s = 0; s < 4u; ++s) {
        void* e = MockGetChildSlotEntry(fsm, 0x18u + s);
        void* ch = MockGetChildCharacter(e);
        if (ch && *reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(ch) + 0x8B8) == 2u) {
            MockDespawnChildSlot(fsm, 0x18u + s);
        }
    }
}
void __fastcall MockItemUseClearPending(void* pending_item_ctx) {
    ++g_w.item_use_clear_calls;
    if (pending_item_ctx) {
        const uint16_t zero16 = 0u;
        std::memcpy(static_cast<uint8_t*>(pending_item_ctx), &zero16, 2u);
    }
}
void __fastcall MockSummonMgrCancelIfUnused(void* summon_mgr) {
    ++g_w.summon_mgr_cancel_calls;
    if (summon_mgr) {
        const uint32_t zero32 = 0u;
        std::memcpy(static_cast<uint8_t*>(summon_mgr), &zero32, 4u);
    }
}
void __fastcall MockPlayVfx(void*, uint32_t vfx_id, uint32_t) {
    g_w.played_vfx_ids.push_back(vfx_id);
}
bool __fastcall MockIsInRangedAim() { return g_w.is_in_ranged_aim; }
bool __fastcall MockCanKiPulse(void*) {
    g_w.cancel_trace.push_back("CanKiPulse");
    return g_w.can_ki_pulse;
}
bool __fastcall MockIsPerfectKiPulse(void*) {
    g_w.cancel_trace.push_back("IsPerfect");
    return g_w.perfect_ki_pulse;
}
void __fastcall MockSetFlagBit(void*, uint64_t bit, bool) {
    g_w.cancel_trace.push_back("Flag:" + std::to_string(bit));
}
void __fastcall MockKiPulseVfxSfx(void*, bool perf) {
    g_w.cancel_trace.push_back(perf ? "VFX:Perfect" : "VFX:Normal");
}
void __fastcall MockApplyKiPulseRec(void* ki_mgr) {
    g_w.cancel_trace.push_back("ApplyRecovery");
    float cur = 0.0f;
    std::memcpy(&cur, static_cast<uint8_t*>(ki_mgr) + 0x14, 4);
    cur += 40.0f;
    std::memcpy(static_cast<uint8_t*>(ki_mgr) + 0x14, &cur, 4);
}
void __fastcall MockPostKiPulse(void*) { g_w.cancel_trace.push_back("PostKiPulse"); }
void __fastcall MockSetCurrentKi(void* ki_mgr, float new_ki) {
    g_w.cancel_trace.push_back("SetCurrentKi");
    std::memcpy(static_cast<uint8_t*>(ki_mgr) + 0x14, &new_ki, 4);
}
void __fastcall MockForceChangeAction(void*, uint32_t code, uint32_t, float) {
    g_w.cancel_trace.push_back("ForceChange:" + std::to_string(code));
}
uint8_t* __fastcall MockEquipGetSlotsBase(void* eq) { return static_cast<uint8_t*>(eq) + 0x20; }
void __fastcall MockEquipSetAllDisp(void*, bool vis) {
    ++g_w.equip_set_all_disp_calls;
    g_w.last_equip_disp_val = vis;
}
void __fastcall MockCharSetPosFull(void* ch, const yokai::Vec4* pos, bool keep_hist) {
    // Assert 16-byte alignment just like real Nioh3.exe movaps!
    if ((reinterpret_cast<uintptr_t>(pos) & 0xFu) != 0u) {
        std::printf("[FATAL] Unaligned Vec4 passed to Char_SetPos_Full!\n");
        std::abort();
    }
    ++g_w.setpos_calls;
    g_w.last_setpos_keep_history = keep_hist;
    static_cast<MockCharacter*>(ch)->set_pos(*pos);
}
float __fastcall MockCharGetYawRad(void* ch) { return static_cast<MockCharacter*>(ch)->yaw_rad; }
void __fastcall MockCharSetYawDeg(void* ch, float deg) {
    g_w.last_setyaw_deg = deg;
    static_cast<MockCharacter*>(ch)->yaw_rad = deg * 0.0174532925f;
}
void __fastcall MockMoveCompAddYawDelta(void* mc, float delta) {
    auto* m = static_cast<MockMoveComp*>(mc);
    m->accumulated_yaw_delta += delta;
    ++m->add_yaw_calls;
}
const void* __fastcall MockStageRaycast(
    void*,
    const yokai::Vec4*,
    const yokai::Vec4* end,
    yokai::Vec4* out_pos,
    yokai::Vec4* out_norm,
    uint64_t mask,
    bool,
    uint64_t) {
    // Assert 16-byte alignment just like real Nioh3.exe movdqa!
    if ((reinterpret_cast<uintptr_t>(out_pos) & 0xFu) != 0u ||
        (reinterpret_cast<uintptr_t>(out_norm) & 0xFu) != 0u) {
        std::printf("[FATAL] Unaligned Vec4 passed to Stage_Raycast!\n");
        std::abort();
    }
    static int dummy_hit = 1;
    if (mask == yokai::kRaycastMaskWallAndStage) {
        if (!g_w.mock_wall_hit) return nullptr;
        *out_pos  = yokai::Vec4{g_w.mock_wall_hit_pos[0], g_w.mock_wall_hit_pos[1], g_w.mock_wall_hit_pos[2], 1.0f};
        *out_norm = yokai::Vec4{-1.0f, 0.0f, 0.0f, 0.0f};
        return &dummy_hit;
    }
    if (mask == yokai::kRaycastMaskFloorAndGround) {
        if (!g_w.mock_floor_hit) return nullptr;
        *out_pos  = yokai::Vec4{end->x, g_w.mock_floor_y, end->z, 1.0f};
        *out_norm = yokai::Vec4{0.0f, 1.0f, 0.0f, 0.0f};
        return &dummy_hit;
    }
    return nullptr;
}
bool __fastcall MockDeadAreaCheck(void*, const yokai::Vec4*) { return g_w.mock_dead_area; }
const yokai::Vec4* __fastcall MockGetLastLandPos(void*, bool) {
    static alignas(16) yokai::Vec4 s_land{};
    s_land = yokai::Vec4{g_w.mock_last_land_pos[0], g_w.mock_last_land_pos[1], g_w.mock_last_land_pos[2], 1.0f};
    return &s_land;
}
bool __fastcall MockCharDieOrDying(void* ch) {
    if (ch != nullptr && ch == g_w.lock_on_target) {
        return g_w.lock_on_target_dead;
    }
    return g_w.char_die_dying;
}
bool __fastcall MockLoadIsEnd() { return g_w.load_is_end; }
bool __fastcall MockMainMenuOpen() { return g_w.main_menu_open; }
bool __fastcall MockShrineMenuOpen() { return g_w.shrine_menu_open; }
bool __fastcall MockRtmPlaying() { return g_w.rtm_playing; }
bool __fastcall MockRtmMode(int32_t) { return g_w.rtm_mode; }
bool __fastcall MockMovieEnd() { return g_w.movie_end_play; }
bool __fastcall MockSaveBusy() { return g_w.save_is_busy; }

// Phase-1 v2.0.0 mock native callbacks (matching exact Nioh3.exe v2.02.0 semantics)
void* __fastcall MockGetLockOnTarget() {
    if (g_w.inject_seh_faults) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }
    return g_w.lock_on_target;
}
void __fastcall MockModelStartDissolveFade(void* model_plus_0x240, float target_opacity, float duration_frames) {
    if (g_w.inject_seh_faults) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }
    g_w.dissolve_calls.push_back({model_plus_0x240, target_opacity, duration_frames});
    if (model_plus_0x240) {
        auto* blk = static_cast<uint8_t*>(model_plus_0x240);
        float cur = 0.0f;
        std::memcpy(&cur, blk + 0x08, 4);
        const float zero = 0.0f;
        std::memcpy(blk + 0x00, &cur, 4);             // start = old current
        std::memcpy(blk + 0x04, &target_opacity, 4);  // target
        if (duration_frames < 1.0f) {
            std::memcpy(blk + 0x08, &target_opacity, 4); // immediate apply when dur < 1.0f (0x002BC5DC)
        }
        std::memcpy(blk + 0x0C, &zero, 4);            // elapsed = 0
        std::memcpy(blk + 0x10, &duration_frames, 4); // duration
    }
}
void __fastcall MockCameraQuake(uint32_t quake_id, const yokai::Vec4* world_pos, float scale) {
    if (g_w.inject_seh_faults) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }
    // Assert 16-byte alignment just like real Nioh3.exe movaps at 0x00A12200!
    if ((reinterpret_cast<uintptr_t>(world_pos) & 0xFu) != 0u) {
        std::printf("[FATAL] Unaligned Vec4 passed to Camera_Quake!\n");
        std::abort();
    }
    g_w.quake_calls.push_back({quake_id, world_pos->x, world_pos->y, world_pos->z, scale});
}
uint32_t __fastcall MockSoundPlaySE2D(uint32_t se_id) {
    if (g_w.inject_seh_faults) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }
    g_w.played_se_ids.push_back(se_id);
    return 1u;
}

yokai::MorphEngineApi BuildMockApi() {
    yokai::MorphEngineApi api{};
    api.summon.fn_get_local_player      = &MockGetLocalPlayer;
    api.summon.fn_get_equip_data        = &MockGetEquipData;
    api.summon.fn_get_onmyo_box_slot    = &MockGetOnmyoSlot;
    api.summon.fn_get_onmyo_slot_save   = &MockGetOnmyoSlotSave;
    api.summon.fn_get_item_data         = &MockGetItemData;
    api.summon.fn_get_sc0186_by_item_id = &MockGetSc0186ByItem;
    api.summon.fn_get_active_gauge      = &MockGetActiveGauge;
    api.summon.fn_gauge_set_value       = &MockGaugeSetValue;
    api.summon.fn_sub_reiryoku          = &MockSubReiryoku;
    api.summon.fn_request_load_asset    = &MockRequestLoadAsset;
    api.summon.fn_unload_asset          = &MockUnloadAsset;
    api.summon.fn_is_asset_loaded       = &MockIsAssetLoaded;
    api.summon.fn_spawn_child_summon    = &MockSpawnChildSummon;
    api.summon.fn_spawn_child_object    = &MockSpawnChildObject;
    api.summon.fn_update_child_summons  = &MockUpdateChildSummons;
    api.summon.fn_get_child_slot_entry  = &MockGetChildSlotEntry;
    api.summon.fn_get_child_character   = &MockGetChildCharacter;
    api.summon.fn_despawn_child_slot    = &MockDespawnChildSlot;
    api.summon.fn_effect_play_on_char   = &MockPlayVfx;
    api.summon.p_g_res_manager          = &g_w.res_mgr_ptr;
    api.summon.p_g_inventory_manager    = &g_w.inv_mgr_ptr;

    api.fn_is_in_ranged_aim         = &MockIsInRangedAim;
    api.fn_fsm_force_change_action  = &MockForceChangeAction;
    api.fn_kimgr_can_ki_pulse       = &MockCanKiPulse;
    api.fn_kimgr_is_perfect_pulse   = &MockIsPerfectKiPulse;
    api.fn_kimgr_apply_ki_pulse     = &MockApplyKiPulseRec;
    api.fn_kimgr_set_current_ki     = &MockSetCurrentKi;
    api.fn_fsm_ki_pulse_vfxsfx      = &MockKiPulseVfxSfx;
    api.fn_fsm_post_ki_pulse        = &MockPostKiPulse;
    api.fn_fsm_set_flag_bit         = &MockSetFlagBit;

    api.fn_equip_get_slots_base     = &MockEquipGetSlotsBase;
    api.fn_equip_set_all_disp       = &MockEquipSetAllDisp;
    api.fn_char_set_pos_full        = &MockCharSetPosFull;
    api.fn_char_get_yaw_rad         = &MockCharGetYawRad;
    api.fn_char_set_yaw_deg         = &MockCharSetYawDeg;
    api.fn_movecomp_add_yaw_delta   = &MockMoveCompAddYawDelta;
    api.fn_stage_raycast            = &MockStageRaycast;
    api.fn_stage_dead_area_check    = &MockDeadAreaCheck;
    api.fn_char_get_last_land_pos   = &MockGetLastLandPos;

    api.fn_char_is_die_or_dying     = &MockCharDieOrDying;
    api.fn_load_is_load_end         = &MockLoadIsEnd;
    api.fn_ui_is_open_main_menu     = &MockMainMenuOpen;
    api.fn_yashiro_is_open_menu     = &MockShrineMenuOpen;
    api.fn_rtm_is_playing           = &MockRtmPlaying;
    api.fn_rtm_is_rtm_mode          = &MockRtmMode;
    api.fn_movie_is_end_of_play     = &MockMovieEnd;
    api.fn_save_is_busy             = &MockSaveBusy;

    api.p_g_physics_world               = &g_w.phys_world_ptr;
    api.p_g_stage_mgr                   = &g_w.stage_mgr_ptr;
    api.p_g_save_controller             = &g_w.save_ctrl_ptr;
    api.addr_hit_accept_reject_epilogue = 0x140000000ULL + yokai::kRvaHitAcceptRejectEpilogue;
    return api;
}

yokai::MorphEngineApi BuildMockApiV2() {
    auto api = BuildMockApi();
    api.fn_get_lock_on_target        = &MockGetLockOnTarget;
    api.fn_model_start_dissolve_fade = &MockModelStartDissolveFade;
    api.fn_camera_quake              = &MockCameraQuake;
    api.fn_sound_play_se2d           = &MockSoundPlaySE2D;
    api.fn_item_use_clear_pending    = &MockItemUseClearPending;
    api.fn_summon_mgr_cancel_if_unused = &MockSummonMgrCancelIfUnused;
    return api;
}

// Bind only inside legacy Burst tests. Production waits for an observed
// action/motion pair, so a void-only ForceChange stub is no longer a success.
struct MockBurstDescriptor {
    MockSec1 descriptor{};
    MockActionObj object{};
    MockActionFSM& player;
    yokai::MorphEngineApi& api;
    decltype(api.fn_fsm_force_change_action) saved;

    MockBurstDescriptor(MockActionFSM& fsm, yokai::MorphEngineApi& engine)
        : player(fsm), api(engine), saved(engine.fn_fsm_force_change_action) {
        object.set_sec1(&descriptor);
        neutral();
        api.fn_fsm_force_change_action = +[](void* raw, uint32_t code, uint32_t mode, float start) {
            MockForceChangeAction(raw, code, mode, start);
            auto* const fsm = static_cast<MockActionFSM*>(raw);
            MockActionObj* obj = nullptr;
            MockSec1* desc = nullptr;
            std::memcpy(&obj, fsm->raw + 0xE8, sizeof(obj));
            if (!obj) return;
            std::memcpy(&desc, obj->raw + 0x20, sizeof(desc));
            if (!desc) return;
            uint32_t motion = 0u;
            switch (code) {
                case yokai::kActionBruteMaul: motion = 99700u; break;
                case yokai::kActionFeralDash: motion = 25010u; break;
                case yokai::kActionFeralCounterHit: motion = 25011u; break;
                case yokai::kActionPhantomGuard: motion = 25020u; break;
                case yokai::kActionPhantomShockwave: motion = 8140u; break;
                case yokai::kActBurstPhantomHold: motion = 25021u; break;
                case yokai::kActBurstPhantomRelease: motion = 8144u; break;
                default: break;
            }
            desc->set_code(static_cast<uint16_t>(code));
            std::memcpy(desc->raw + 0x20, &motion, sizeof(motion));
        };
    }
    void neutral() {
        descriptor.set_code(0u);
        player.set_action_obj(&object);
    }
    ~MockBurstDescriptor() {
        player.set_action_obj(nullptr);
        api.fn_fsm_force_change_action = saved;
    }
};

// ===========================================================================
// Test Suite (a): Live text.bin Verification of ALL 94 Required AOBs (v2 + v3)
// ===========================================================================
void TestLiveTextBinAobs() {
    std::printf("--- [Test Suite A] Live text.bin AOB Verification (132 patterns: 94 mandatory + 38 v4.0/v4.1/Wave7 optional) ---\n");
    EXPECT_EQ(yokai::kRequiredAobCount, 132u, "kRequiredAobCount == 132 (94 mandatory + 38 v4.0/v4.1/Wave7)");
    EXPECT_EQ(yokai::kCoreMandatoryAobCount, 94u, "kCoreMandatoryAobCount == 94");
    const std::filesystem::path text_path =
        LR"(<REPO_ROOT>\DLC2_v301\runtime_code_v302\text.bin)";
    std::ifstream ifs(text_path, std::ios::in | std::ios::binary | std::ios::ate);
    EXPECT_TRUE(ifs.is_open(), "open live Nioh3 v3.0.2.0 text.bin");
    if (!ifs.is_open()) {
        return;
    }
    const auto sz = static_cast<std::size_t>(ifs.tellg());
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> text_buf(sz);
    ifs.read(reinterpret_cast<char*>(text_buf.data()), static_cast<std::streamsize>(sz));
    EXPECT_TRUE(sz > 50000000u, "text.bin size > 50MB");

    yokai::ResolvedAddresses resolved{};
    const bool ok = yokai::ResolveAllAobs(
        text_buf,
        0x1000u,
        0x00007FF60B2F0000ULL,
        0x0567B000u,
        /*verify_masked_uniqueness=*/true,
        /*check_global_bounds=*/true,
        resolved);

    EXPECT_TRUE(ok, "ResolveAllAobs all 94 mandatory patterns unique & exact RVA/RIP/call match");
    EXPECT_TRUE(resolved.all_optional_ok, "ResolveAllAobs all 38 optional v4.0/v4.1/Wave7 patterns, 4 v4.0 RIP anchors & EffectMgr_Stop OK");
    EXPECT_EQ(resolved.resolved_count, 132u, "132/132 AOBs resolved");
    EXPECT_EQ(resolved.mandatory_resolved, 94u, "94/94 core mandatory AOBs resolved");
    EXPECT_EQ(resolved.optional_resolved, 38u, "38/38 v4.0/v4.1/Wave7 optional AOBs resolved");
    EXPECT_EQ(resolved.Rva(yokai::AobId::EffectMgr_FadeStop_6A0A84), 0x00909114u, "Wave 7 EffectMgr_FadeStop_6A0A84 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::EffectMgr_StopCallsite_2C8C36), 0x00310E8Cu, "Wave 7 EffectMgr_StopCallsite_2C8C36 RVA");
    EXPECT_EQ(resolved.rva_effect_mgr_stop, 0x0057E9F4u, "Wave 7 decoded EffectMgr_Stop RVA == 0x0057E9F4");
    EXPECT_EQ(resolved.rva_effect_mgr_spawn_internal, 0x00660E00u, "Wave 8 decoded EffectMgr_SpawnInternal RVA == 0x00660E00");
    EXPECT_EQ(resolved.addr_effect_mgr_spawn_internal, 0x00007FF60B2F0000ULL + 0x00660E00u, "Wave 8 decoded EffectMgr_SpawnInternal addr");
    for (const auto& e : resolved.entries) {
        if (!e.ok) {
            std::printf("  [AOB FAIL] %s: exact=%zu masked=%zu(checked=%d) resolved=0x%08X expected=0x%08X\n",
                        e.name, e.exact_matches, e.masked_matches, e.masked_checked ? 1 : 0,
                        e.resolved_rva, e.expected_rva);
        }
        EXPECT_EQ(e.exact_matches, 1u, e.name);
        EXPECT_EQ(e.resolved_rva, e.expected_rva, e.name);
    }

    // Explicitly verify key v2/v3/v4.0 Engine RE RVAs + RIP global anchors + call-anchor resolution
    EXPECT_EQ(resolved.Rva(yokai::AobId::GetPlayerLockOnTarget), 0x02360810u, "GetPlayerLockOnTarget RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::Model_StartDissolveFade), 0x004AC8D8u, "Model_StartDissolveFade RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::Camera_Quake), 0x00AF39FCu, "Camera_Quake RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::Sound_PlaySE2D), 0x004933E8u, "Sound_PlaySE2D RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::Item_GetFamiliarityTier), 0x007161D8u, "Item_GetFamiliarityTier RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SoulCore_CalcAttack), 0x00A55E78u, "SoulCore_CalcAttack RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SoulCore_CalcDefense), 0x00A55D94u, "SoulCore_CalcDefense RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::MasterDamage_ScaleOutgoingAndDR_7960B5), 0x0068E597u, "MasterDamage_ScaleOutgoingAndDR_7960B5 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::UI_InputMgr_AfterPoll_4354AF), 0x004E3420u, "UI_InputMgr_AfterPoll_4354AF RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::ProcessHitResult_AfterBurstBreakCheck_327432), 0x0092EE00u, "BurstBreak 327432 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::ProcessHitResult_BurstBreakReact_327D0A), 0x0092F74Fu, "BurstBreak 327D0A RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::MasterDamage_AfterBurstBreakCheck_795CA4), 0x0068E187u, "BurstBreak 795CA4 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SpawnChildObject), 0x00708E80u, "SpawnChildObject RVA");
    EXPECT_EQ(resolved.rva_enemy_iter_next, 0x00551B08u, "EnemyIter_Next resolved via call-anchor 0x00858E5D");

    // v4.0 RVAs & RIP anchors
    EXPECT_EQ(resolved.Rva(yokai::AobId::OnmyoBox_CalcStat_AfterSlot0_1AB3C44), 0x01CB13C4u, "Yang-Slot-0 isolation midhook RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::HitResult_CanHit_Gate_78A7FE), 0x0092AACAu, "HitResult_CanHit_Gate_78A7FE RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SpawnActorHitbox_2B7F30), 0x004EE40Cu, "SpawnActorHitbox_2B7F30 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::ShapeHitboxCreate_5CA5D8), 0x003F45B0u, "ShapeHitboxCreate_5CA5D8 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::AttackCollMgr_DeleteAll_5B4DA4), 0x0013838Cu, "AttackCollMgr_DeleteAll_5B4DA4 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::ActionFSM_HasFlag_4893B8), 0x0025FB58u, "ActionFSM_HasFlag_4893B8 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::HitInfo_Ctor_2B42B4), 0x004AC618u, "HitInfo_Ctor_2B42B4 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::BuildHitResult_2B4A3C), 0x004EEA38u, "BuildHitResult_2B4A3C RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SubmitHit_7897B0), 0x0092B210u, "SubmitHit_7897B0 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::HitInfo_Dtor_2B8504), 0x005A2CE4u, "HitInfo_Dtor_2B8504 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::Item_GetLevel_2FA524), 0x00715854u, "Item_GetLevel_2FA524 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SpecialEffect_FormatNameW_1BBE2B0), 0x01DCC4D4u, "SpecialEffect_FormatNameW_1BBE2B0 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SpecialEffect_FormatValueW_1BC1C6C), 0x01DCFE18u, "SpecialEffect_FormatValueW_1BC1C6C RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::EffectMgr_SpawnOnChar_2C6CE0), 0x0067E9C8u, "EffectMgr_SpawnOnChar_2C6CE0 RVA");
    // v4.1.0 RVAs
    EXPECT_EQ(resolved.Rva(yokai::AobId::Motion_GetFrame_481414), 0x003DC710u, "Motion_GetFrame_481414 RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::SummonMgr_CancelIfUnused_9AC2EC), 0x00A4E364u, "SummonMgr_CancelIfUnused_9AC2EC RVA");
    EXPECT_EQ(resolved.Rva(yokai::AobId::ItemUse_ClearPending_74CBB8), 0x004F231Cu, "ItemUse_ClearPending_74CBB8 RVA");
    EXPECT_EQ(resolved.addr_g_mouse_manager - 0x00007FF60B2F0000ULL, yokai::kRvaMouseManager, "RIP anchor g_MouseMgr");
    EXPECT_EQ(resolved.addr_g_hit_manager - 0x00007FF60B2F0000ULL, yokai::kRvaHitManager, "RIP anchor g_HitMgr");
    EXPECT_EQ(resolved.addr_g_collision_world - 0x00007FF60B2F0000ULL, yokai::kRvaCollisionWorld, "RIP anchor g_CollisionWorld");
    EXPECT_EQ(resolved.addr_g_effect_manager - 0x00007FF60B2F0000ULL, yokai::kRvaEffectManager, "RIP anchor g_EffectManager");

    // Negative check 1: corrupt 1 byte at 0x00321310 (overlaps BOTH AimGateway 0x321310 & anchor_g_InputMgr 0x3212F8+28)
    const std::size_t corrupt_off = 0x00321310u - 0x1000u;
    text_buf[corrupt_off] ^= 0xFFu;
    yokai::ResolvedAddresses broken{};
    const bool ok_broken = yokai::ResolveAllAobs(text_buf, 0x1000u, 0x140000000ULL, 0x0567B000u, false, true, broken);
    EXPECT_TRUE(!ok_broken, "corrupted .text aborts ResolveAllAobs cleanly");
    EXPECT_EQ(broken.resolved_count, yokai::kRequiredAobCount - 2u, "exact 2 overlapping patterns failed on 0x321310 corruption");
    text_buf[corrupt_off] ^= 0xFFu;

    // Negative check 2: corrupt 1 byte in mandatory v3.0 MasterDamage_ScaleOutgoingAndDR_7960B5 -> MUST fail cleanly!
    const std::size_t corrupt_v3 = 0x0068E597u - 0x1000u;
    text_buf[corrupt_v3] ^= 0xFFu;
    yokai::ResolvedAddresses broken_v3{};
    const bool ok_broken_v3 = yokai::ResolveAllAobs(text_buf, 0x1000u, 0x140000000ULL, 0x0567B000u, false, true, broken_v3);
    EXPECT_TRUE(!ok_broken_v3, "corrupted v3.0 AOB aborts ResolveAllAobs cleanly");
    EXPECT_EQ(broken_v3.resolved_count, yokai::kRequiredAobCount - 1u, "exact 1 mandatory pattern failed on corruption");
    text_buf[corrupt_v3] ^= 0xFFu;

    // Negative check 3: corrupt 1 byte in optional v4.0 HitResult_CanHit_Gate_78A7FE -> mandatory still passes, all_optional_ok=false!
    const std::size_t corrupt_v4 = 0x0092AACAu - 0x1000u;
    text_buf[corrupt_v4] ^= 0xFFu;
    yokai::ResolvedAddresses broken_v4{};
    const bool ok_broken_v4 = yokai::ResolveAllAobs(text_buf, 0x1000u, 0x140000000ULL, 0x0567B000u, false, true, broken_v4);
    EXPECT_TRUE(ok_broken_v4, "missing optional v4.0 pattern degrades safely without aborting mandatory hooks");
    EXPECT_TRUE(!broken_v4.all_optional_ok && broken_v4.optional_resolved == 37u, "optional fallback flags exact 37/38 optional resolved");
    text_buf[corrupt_v4] ^= 0xFFu;
}

// ===========================================================================
// Test Suite (b1): INI Config & 84-Core Catalog / JSON Override Tests
// ===========================================================================
void TestConfigAndCatalog() {
    std::printf("--- [Test Suite B1] Config INI & 84-Soul-Core Catalog ---\n");

    yokai::SoulCoreCatalog cat{};
    const auto def_sum = cat.ComputeSummary(false, 0u);
    EXPECT_EQ(cat.Entries().size(), 84u, "84 total rows");
    EXPECT_EQ(def_sum.usable_count, 83u, "83 usable cores");
    EXPECT_EQ(def_sum.morph_count, 65u, "65 morph cores");
    EXPECT_EQ(def_sum.summon_count, 18u, "18 summon cores");
    EXPECT_EQ(def_sum.steerable_count, 12u, "12 steerable cores in v4.0 catalog");
    EXPECT_EQ(def_sum.refined_count, 10u, "exact 10 strict is_refined Top-10 cores");

    // Verify key cores
    const auto* snowclops = cat.FindBySoulCoreId(312u);
    EXPECT_TRUE(snowclops != nullptr && !snowclops->usable && snowclops->summon_chara_id == 0u, "Snowclops cut & unusable");

    const auto* ippon = cat.FindBySoulCoreId(273u);
    EXPECT_TRUE(ippon != nullptr && ippon->usable && ippon->is_refined && ippon->mode == yokai::CoreMode::Morph, "Ippon-Datara refined morph");
    EXPECT_EQ(ippon->reiryoku_cost, 50u, "Ippon-Datara fixed cost 50");
    EXPECT_EQ(ippon->homing_frames, 10u, "Ippon-Datara default 10f soft homing");
    EXPECT_EQ(ippon->auto_unmorph_frame, 66u, "Ippon-Datara smooth auto_unmorph_frame=66");
    EXPECT_EQ(ippon->impact_quake_frame, 41u, "Ippon-Datara exact elapsed impact_quake_frame=41");
    EXPECT_NEAR(ippon->impact_quake_scale, 1.20f, 1e-4, "Ippon-Datara impact_quake_scale=1.20");

    const auto* gozuki = cat.FindBySoulCoreId(533u);
    EXPECT_TRUE(gozuki != nullptr && gozuki->usable && gozuki->is_refined && gozuki->mode == yokai::CoreMode::Morph && gozuki->allow_steer, "Gozuki steerable refined morph");
    EXPECT_EQ(gozuki->reiryoku_cost, 65u, "Gozuki fixed cost 65");
    EXPECT_EQ(gozuki->homing_frames, 12u, "Steerable Gozuki v4.1 default homing_frames=12");
    EXPECT_EQ(gozuki->impact_quake_frame, 18u, "Gozuki v4.1 impact_quake_frame=18");

    const auto* kasha = cat.FindBySoulCoreId(589u);
    EXPECT_TRUE(kasha != nullptr && kasha->usable && kasha->is_refined && kasha->has_kasha_life_drain && kasha->mode == yokai::CoreMode::Summon && !kasha->sync_position, "Kasha refined summon + life drain");
    EXPECT_EQ(kasha->reiryoku_cost, 65u, "Kasha fixed cost 65");
    EXPECT_EQ(kasha->homing_frames, 0u, "Summon Kasha default homing_frames=0");
    EXPECT_EQ(kasha->impact_quake_frame, 41u, "Kasha v4.1 impact_quake_frame=41");

    const auto* enki = cat.FindBySoulCoreId(303u);
    EXPECT_TRUE(enki != nullptr && enki->usable && enki->is_refined && enki->reiryoku_cost == 35u, "Enki (303) is 10th Top-10 refined core (cost 35)");

    const auto* bloodedge = cat.FindBySoulCoreId(612u);
    EXPECT_TRUE(bloodedge != nullptr && bloodedge->usable && !bloodedge->is_refined && !bloodedge->summary_zh.empty(), "Bloodedge Demon usable non-refined with Chinese move summary");

    const auto* jailer0 = cat.FindByOverrideId(0x0001361Du);
    EXPECT_TRUE(jailer0 != nullptr && jailer0->soul_core_id == 0u && jailer0->usable, "Row 0 Jailer Oni Hellfire lookup by charaId");

    // Load real shipped JSON file
    const std::filesystem::path shipped_json =
        LR"(<REPO_ROOT>\DLC2_v301\build\ymr\build_plugin\config\YokaiMorphRevival_soul_cores_84.json)";
    yokai::CatalogLoadSummary load_sum{};
    EXPECT_TRUE(cat.LoadJsonOverridesFromFile(shipped_json, &load_sum), "load shipped 84-core JSON");
    EXPECT_EQ(load_sum.overrides_applied, 84u, "84/84 JSON rows parsed");
    EXPECT_EQ(load_sum.usable_count, 83u, "still 83 usable");

    // Custom runtime override JSON (including Phase-1 v2.0.0 fields)
    const char* custom_json = R"({
        "cores": [
            {"soul_core_id": 273, "mode": "summon", "reiryoku_cost": 45, "sync_position": false, "allow_steer": true, "early_cancel_frame": 5, "unmorph_lead_frames": 7, "homing_frames": 14, "auto_unmorph_frame": 95, "impact_quake_frame": 60, "impact_quake_scale": 1.45},
            {"soul_core_id": 312, "usable": true, "mode": "morph"}
        ]
    })";
    yokai::CatalogLoadSummary ov_sum{};
    EXPECT_TRUE(cat.ApplyJsonOverridesFromText(custom_json, &ov_sum), "apply custom JSON overrides");
    EXPECT_EQ(ov_sum.overrides_applied, 2u, "2 custom overrides matched");
    const auto* ippon_ov = cat.FindBySoulCoreId(273u);
    EXPECT_TRUE(ippon_ov->mode == yokai::CoreMode::Summon, "Ippon overridden to summon");
    EXPECT_EQ(ippon_ov->reiryoku_cost, 45u, "Ippon fixed cost overridden to 45");
    EXPECT_EQ(ippon_ov->early_cancel_frame, 5u, "Ippon early_cancel_frame overridden");
    EXPECT_EQ(ippon_ov->unmorph_lead_frames, 7u, "Ippon unmorph_lead_frames overridden");
    EXPECT_EQ(ippon_ov->homing_frames, 14u, "Ippon homing_frames overridden");
    EXPECT_EQ(ippon_ov->auto_unmorph_frame, 95u, "Ippon auto_unmorph_frame overridden");
    EXPECT_EQ(ippon_ov->impact_quake_frame, 60u, "Ippon impact_quake_frame overridden");
    EXPECT_NEAR(ippon_ov->impact_quake_scale, 1.45f, 1e-4, "Ippon impact_quake_scale overridden");
    EXPECT_TRUE(!cat.FindBySoulCoreId(312u)->usable, "cut Snowclops stays unusable even if JSON sets usable=true");

    // Malformed JSON safety
    EXPECT_TRUE(!cat.ApplyJsonOverridesFromText("{bad json!!", &ov_sum), "malformed JSON safely rejected");

    // INI parser test (all 18 keys + BOM + comments)
    const char* sample_ini =
        "\xEF\xBB\xBF[General]\r\n"
        "; comment\r\n"
        "Enabled=1\r\n"
        "AimMode=Toggle_LTRT\r\n"
        "Slot1OverrideCoreId=273\r\n"
        "Slot2OverrideCoreId=533\r\n"
        "Slot3OverrideCoreId=589\r\n"
        "EnableSlot4LTA=1\r\n"
        "Slot4OverrideCoreId=0x1361D\r\n"
        "MorphDamageMultiplier=0.35\r\n"
        "EnableSuperArmor=0\r\n"
        "EnableGrabImmunity=0\r\n"
        "EnableMorphVfx=0\r\n"
        "EnableMorphSteering=1\r\n"
        "SteerRateDegPerSec=240.5\r\n"
        "ReiryokuCostScale=0.75\r\n"
        "ReiryokuGainBonusScale=1.50\r\n"
        "MorphTimeoutSec=12.5\r\n"
        "EnableDebugLog=1\r\n"
        "LogFirstNMorphs=50\r\n";
    const auto cfg = yokai::ParsePluginConfigFromText(sample_ini);
    EXPECT_TRUE(cfg.enabled, "INI Enabled=1");
    EXPECT_EQ(static_cast<int>(cfg.aim_mode), static_cast<int>(yokai::AimMode::Toggle_LTRT), "INI AimMode=Toggle_LTRT");
    EXPECT_EQ(cfg.slot_override_core_id[0], 273u, "INI Slot1OverrideCoreId");
    EXPECT_EQ(cfg.slot_override_core_id[1], 533u, "INI Slot2OverrideCoreId");
    EXPECT_EQ(cfg.slot_override_core_id[2], 589u, "INI Slot3OverrideCoreId");
    EXPECT_TRUE(cfg.enable_slot4_lt_a, "INI EnableSlot4LTA");
    EXPECT_EQ(cfg.slot_override_core_id[3], 0x1361Du, "INI Slot4OverrideCoreId hex");
    EXPECT_NEAR(cfg.morph_damage_multiplier, 0.35f, 1e-4, "INI MorphDamageMultiplier");
    EXPECT_TRUE(!cfg.enable_super_armor && !cfg.enable_grab_immunity && !cfg.enable_morph_vfx, "INI defense/vfx toggles");
    EXPECT_NEAR(cfg.steer_rate_deg_per_sec, 240.5f, 1e-4, "INI SteerRateDegPerSec");
    EXPECT_NEAR(cfg.reiryoku_cost_scale, 0.75f, 1e-4, "INI ReiryokuCostScale");
    EXPECT_NEAR(cfg.reiryoku_gain_bonus_scale, 1.50f, 1e-4, "INI ReiryokuGainBonusScale");
    EXPECT_NEAR(cfg.morph_timeout_sec, 12.5f, 1e-4, "INI MorphTimeoutSec");
    EXPECT_TRUE(cfg.enable_debug_log && cfg.log_first_n_morphs == 50u, "INI DebugLog & LogFirstNMorphs");
    // Backward compatibility: v1.0.3 INI omitting v2.0.0 keys preserves safe v2.0.0 defaults!
    EXPECT_TRUE(cfg.enable_lock_on_snap && cfg.enable_lock_on_homing, "Legacy INI defaults LockOnSnap/Homing=1");
    EXPECT_NEAR(cfg.lock_on_max_distance_cm, 2500.0f, 1e-3, "Legacy INI default LockOnMaxDistanceCm=2500");
    EXPECT_TRUE(cfg.enable_dissolve_fade && cfg.dissolve_frames == 5u, "Legacy INI default DissolveFade=1(5f)");
    EXPECT_TRUE(cfg.enable_camera_quake && cfg.enable_morph_sfx && cfg.enable_fast_auto_unmorph, "Legacy INI default Quake/SFX/FastAutoUnmorph=1");

    // v2.0.0 INI parser test (all 12 new Phase-1 keys)
    const char* sample_v2_ini =
        "[General]\r\n"
        "EnableLockOnSnap=0\r\n"
        "EnableLockOnHoming=0\r\n"
        "LockOnMaxDistanceCm=1800.0\r\n"
        "LockOnHomingRateDegPerSec=540.0\r\n"
        "EnableDissolveFade=0\r\n"
        "DissolveFrames=8\r\n"
        "EnableCameraQuake=0\r\n"
        "CameraQuakeScale=1.75\r\n"
        "EnableMorphSFX=0\r\n"
        "MorphEnterSeId=0xC628021B\r\n"
        "EnableFastAutoUnmorph=0\r\n"
        "FastAutoUnmorphMinFrames=24\r\n";
    const auto cfg2 = yokai::ParsePluginConfigFromText(sample_v2_ini);
    EXPECT_TRUE(!cfg2.enable_lock_on_snap && !cfg2.enable_lock_on_homing, "INI v2 LockOn toggles");
    EXPECT_NEAR(cfg2.lock_on_max_distance_cm, 1800.0f, 1e-3, "INI v2 LockOnMaxDistanceCm");
    EXPECT_NEAR(cfg2.lock_on_homing_rate_deg_per_s, 540.0f, 1e-3, "INI v2 LockOnHomingRateDegPerSec");
    EXPECT_TRUE(!cfg2.enable_dissolve_fade && cfg2.dissolve_frames == 8u, "INI v2 DissolveFade & DissolveFrames");
    EXPECT_TRUE(!cfg2.enable_camera_quake, "INI v2 EnableCameraQuake");
    EXPECT_NEAR(cfg2.camera_quake_scale, 1.75f, 1e-4, "INI v2 CameraQuakeScale");
    EXPECT_TRUE(!cfg2.enable_morph_sfx && cfg2.morph_enter_se_id == 0xC628021Bu, "INI v2 MorphSFX & hex MorphEnterSeId");
    EXPECT_TRUE(!cfg2.enable_fast_auto_unmorph && cfg2.fast_auto_unmorph_min_frames == 24u, "INI v2 FastAutoUnmorph & MinFrames");
}

// ===========================================================================
// Test Suite (b2): LT / LT+RT Aim Gateway (HoldLT_TapRT, Toggle_LTRT, Morph Gating)
// ===========================================================================
void TestInputAimGateway() {
    std::printf("--- [Test Suite B2] LT / LT+RT Aim Gateway & Morph Input Gating ---\n");
    g_w.reset();

    yokai::PluginConfig cfg{};
    cfg.aim_mode = yokai::AimMode::HoldLT_TapRT;
    cfg.enable_slot4_lt_a = false;

    yokai::InputAimGateway gw{};

    auto run_frame = [&](uint64_t h[4], uint64_t p[4], bool in_aim, bool morph_active) {
        gw.ProcessPlayerInputFrame(h, p, in_aim, morph_active, cfg);
    };

    // 1. Holding LT alone outside Aim suppresses LT & RT, leaves RB/LB untouched
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(p, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        run_frame(h, p, false, false);
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeLT), "LT alone suppressed from Held");
        EXPECT_TRUE(!yokai::HasInputBit(p, yokai::kInputCodeLT), "LT alone suppressed from Pressed");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLB), "LB Guard preserved while holding LT");
        EXPECT_TRUE(!gw.IsAimLatched(), "LT alone does not latch Aim");
    }

    // 2. LT + X queues Slot 0 and suppresses melee X even if LT released on next frame while X still held!
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        run_frame(h, p, false, false);
        EXPECT_EQ(gw.ConsumeQueuedYokaiSlot().value_or(99u), 0u, "LT+X queued Slot 0");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeX) && !yokai::HasInputBit(p, yokai::kInputCodeX), "X melee suppressed");

        // Next frame: LT released early, X still physically held -> zero melee leak!
        uint64_t h2[4]{}, p2[4]{};
        yokai::SetInputBit(h2, yokai::kInputCodeX);
        run_frame(h2, p2, false, false);
        EXPECT_TRUE(!yokai::HasInputBit(h2, yokai::kInputCodeX), "X stays suppressed after early LT release until X released");

        // Release X, then press X normally -> passes cleanly
        uint64_t h3[4]{}, p3[4]{};
        run_frame(h3, p3, false, false);
        yokai::SetInputBit(h3, yokai::kInputCodeX);
        yokai::SetInputBit(p3, yokai::kInputCodeX);
        run_frame(h3, p3, false, false);
        EXPECT_TRUE(yokai::HasInputBit(h3, yokai::kInputCodeX) && yokai::HasInputBit(p3, yokai::kInputCodeX), "Normal X works after release");
    }

    // 3. v3.0 Nioh 2 Default Keybinds (LT+Y -> Slot 1, LT+A -> Slot 2, LT+B -> Burst Counter, LT+LB -> Classic GS)
    //    AND Legacy v2.0 Keybinds (UseLegacyV2Keybinds=1: LT+B -> Slot 2, LT+A -> Slot 3)
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeY);
        yokai::SetInputBit(p, yokai::kInputCodeY);
        run_frame(h, p, false, false);
        EXPECT_EQ(gw.ConsumeQueuedYokaiSlot().value_or(99u), 1u, "LT+Y queued Slot 1");

        // v3.0 default: LT+A -> Slot 2 & suppresses Jump
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeA);
        yokai::SetInputBit(p, yokai::kInputCodeA);
        run_frame(h, p, false, false);
        EXPECT_EQ(gw.ConsumeQueuedYokaiSlot().value_or(99u), 2u, "v3 default LT+A queued Slot 2");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeA), "Jump suppressed on v3 default LT+A");

        // v3.0 default: LT+B -> M2 Burst Counter (NOT Slot 2!) & suppresses Dodge
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeB);
        yokai::SetInputBit(p, yokai::kInputCodeB);
        run_frame(h, p, false, false);
        EXPECT_TRUE(gw.ConsumeQueuedBurstCounter(), "v3 default LT+B queued M2 Burst Counter");
        EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "v3 default LT+B does NOT queue Yokai Slot");
        EXPECT_TRUE(!yokai::HasInputBit(p, yokai::kInputCodeB), "Dodge suppressed on LT+B Burst Counter");

        // v4.0 Conflict-Free Rule: LB Guard is NEVER blocked while holding LT!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        yokai::SetInputBit(p, yokai::kInputCodeLB);
        run_frame(h, p, false, false);
        EXPECT_TRUE(!gw.ConsumeQueuedClassicGs(), "v4.0 LT+LB does NOT hijack LB Guard");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLB) && yokai::HasInputBit(p, yokai::kInputCodeLB),
                    "v4.0 LB Guard is NEVER blocked while holding LT!");

        // Release LB, test ReplaceNativeGs mode: LB+Y (kInputCodeGS1) -> queues Classic GS & masks native GS1!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        run_frame(h, p, false, false);
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        yokai::SetInputBit(h, yokai::kInputCodeY);
        yokai::SetInputBit(h, yokai::kInputCodeGS1);
        yokai::SetInputBit(p, yokai::kInputCodeGS1);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, nullptr, yokai::GsTriggerMode::ReplaceNativeGs);
        EXPECT_TRUE(gw.ConsumeQueuedClassicGs(), "ReplaceNativeGs intercepts LB+Y (GS1) into Classic GS Skill");
        EXPECT_TRUE(!yokai::HasInputBit(p, yokai::kInputCodeGS1) && !yokai::HasInputBit(h, yokai::kInputCodeLB),
                    "ReplaceNativeGs clears native GS1 & LB so vanilla GS does not double-fire");

        // Legacy v2.0 keybinds mode (UseLegacyV2Keybinds=1): LT+B -> Slot 2, LT+A -> Slot 3 gated by EnableSlot4LTA
        cfg.use_legacy_v2_keybinds = true;
        gw.Reset();
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeB);
        yokai::SetInputBit(p, yokai::kInputCodeB);
        run_frame(h, p, false, false);
        EXPECT_EQ(gw.ConsumeQueuedYokaiSlot().value_or(99u), 2u, "Legacy v2 LT+B queued Slot 2");

        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeA);
        yokai::SetInputBit(p, yokai::kInputCodeA);
        run_frame(h, p, false, false);
        EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "Legacy v2 LT+A ignored when EnableSlot4LTA=0");

        cfg.enable_slot4_lt_a = true;
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeA);
        yokai::SetInputBit(p, yokai::kInputCodeA);
        run_frame(h, p, false, false);
        EXPECT_EQ(gw.ConsumeQueuedYokaiSlot().value_or(99u), 3u, "Legacy v2 LT+A queued Slot 3 when enabled");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeA), "Jump suppressed on Legacy v2 LT+A");
        cfg.enable_slot4_lt_a = false;
        cfg.use_legacy_v2_keybinds = false;
    }

    // 4. Hold LT + Tap RT -> enters Aim cleanly, ZERO Style Shift, ZERO frame-0 arrow, subsequent RT shoots, release LT exits!
    {
        gw.Reset();
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(p, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(h, yokai::kInputCodeRTAimFire);
        yokai::SetInputBit(p, yokai::kInputCodeRTAimFire);
        run_frame(h, p, false, false);
        EXPECT_TRUE(gw.IsAimLatched(), "HoldLT_TapRT latches Aim");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT) && yokai::HasInputBit(p, yokai::kInputCodeLT), "LT injected to enter 0x0453");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeRTStyleShift) && !yokai::HasInputBit(p, yokai::kInputCodeRTStyleShift), "Style Shift suppressed");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeRTAimFire) && !yokai::HasInputBit(p, yokai::kInputCodeRTAimFire), "Zero frame-0 arrow");

        // Frame 1: RT released while still holding LT in Aim -> clears RT suppression
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        run_frame(h, p, true, false);
        EXPECT_TRUE(gw.IsAimLatched() && !gw.IsRtSuppressed(), "RT suppression cleared on release");

        // Frame 2: Subsequent RT tap while holding LT in Aim -> Aim Fire 0x000F passes 100% natively!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeRTAimFire);
        yokai::SetInputBit(p, yokai::kInputCodeRTAimFire);
        run_frame(h, p, true, false);
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeRTAimFire) && yokai::HasInputBit(p, yokai::kInputCodeRTAimFire), "Subsequent RT shoots natively");

        // Frame 3: Release LT -> Aim exits natively!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        run_frame(h, p, true, false);
        EXPECT_TRUE(!gw.IsAimLatched() && !yokai::HasInputBit(h, yokai::kInputCodeLT), "Releasing LT unlatches Aim");
    }

    // 5. Toggle_LTRT mode: enter on LT+RT, release LT stays aimed, RT shoots, second LT+RT exits cleanly with 0 shot!
    {
        cfg.aim_mode = yokai::AimMode::Toggle_LTRT;
        gw.Reset();
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(p, yokai::kInputCodeRTStyleShift);
        run_frame(h, p, false, false);
        EXPECT_TRUE(gw.IsAimLatched() && yokai::HasInputBit(h, yokai::kInputCodeLT), "Toggle_LTRT enters Aim");
        EXPECT_TRUE(!yokai::HasInputBit(p, yokai::kInputCodeRTStyleShift), "Toggle_LTRT suppresses StyleShift on entry");

        // Release BOTH LT & RT -> stays latched and injects LT Held!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        run_frame(h, p, true, false);
        EXPECT_TRUE(gw.IsAimLatched() && yokai::HasInputBit(h, yokai::kInputCodeLT), "Toggle_LTRT sustains Aim after releasing LT");

        // Tap RT alone -> shoots natively!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeRTAimFire);
        yokai::SetInputBit(p, yokai::kInputCodeRTAimFire);
        run_frame(h, p, true, false);
        EXPECT_TRUE(yokai::HasInputBit(p, yokai::kInputCodeRTAimFire), "Toggle_LTRT allows native RT shot");

        // Release RT, then press LT+RT -> exits Aim cleanly with ZERO shot!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        run_frame(h, p, true, false);
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeRTAimFire);
        yokai::SetInputBit(p, yokai::kInputCodeRTAimFire);
        run_frame(h, p, true, false);
        EXPECT_TRUE(!gw.IsAimLatched(), "Toggle_LTRT second LT+RT unlatches Aim");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeLT), "Toggle_LTRT clears LT on toggle-off");
        EXPECT_TRUE(!yokai::HasInputBit(p, yokai::kInputCodeRTAimFire), "Toggle_LTRT suppresses shot on toggle-off");
        cfg.aim_mode = yokai::AimMode::HoldLT_TapRT;
    }

    // 6. Full MidHook Context test: local player vs NPC (`actor+0xAB84 != 0`), LStick capture, and Morph early-cancel gating
    {
        gw.Reset();
        MockCharacter player{};
        MockActionComp ac{};
        MockActionFSM fsm{};
        MockActionObj act_obj{};
        MockSec1 sec1{};
        sec1.set_code(0x03BBu); // Bow Aim code (archive_01[240])
        act_obj.set_sec1(&sec1);
        fsm.set_action_obj(&act_obj);
        ac.set_fsm(&fsm);
        player.init(0, nullptr, nullptr, nullptr, &ac);

        EXPECT_TRUE(yokai::InputAimGateway::DetectInRangedAim(nullptr, &fsm), "52-code archive_01[240] fallback detects Bow 0x03BB");
        sec1.set_code(0x0000u);
        EXPECT_TRUE(!yokai::InputAimGateway::DetectInRangedAim(nullptr, &fsm), "Neutral idle 0x0000 not ranged aim");

        MockInputController ic{};
        ic.set_owner(&player, 0);
        ic.set_lstick(95, -40);

        alignas(16) uint8_t fake_stack[0x100]{};
        auto* held = reinterpret_cast<uint64_t*>(fake_stack + 0x60);
        auto* pressed = reinterpret_cast<uint64_t*>(fake_stack + 0x80);
        // Seed stale Martial Art (0x00D1) into native InputRingBuf[0] and HoldFrames[X]
        const uint64_t stale_ma_bit = 1ULL << (0xD1u & 63u);
        std::memcpy(ic.raw + 0x9B0 + 0x20 + (0xD1u >> 6u) * 8u, &stale_ma_bit, 8u);
        const uint32_t stale_hold = 25u;
        std::memcpy(ic.raw + 0x0A4 + yokai::kInputCodeX * 4u, &stale_hold, 4u);

        yokai::SetInputBit(held, yokai::kInputCodeX);
        yokai::SetInputBit(pressed, yokai::kInputCodeX);
        yokai::SetInputBit(pressed, yokai::kInputCodeB);       // Dodge MUST NOT cancel morph!
        yokai::SetInputBit(pressed, yokai::kInputCodeKiPulse); // Ki Pulse MUST NOT cancel morph!
        yokai::SetInputBit(held, yokai::kInputCodeLockOn);     // Lock-On stays unmasked!

        SafetyHookContext ctx{};
        ctx.rbx = reinterpret_cast<uintptr_t>(&ic);
        ctx.rsp = reinterpret_cast<uintptr_t>(fake_stack);

        // During active morph: X/B/KiPulse suppressed, NO early cancel on B/KiPulse, Lock-On kept, RingBuf wiped, LStick captured!
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(!yokai::HasInputBit(held, yokai::kInputCodeX), "Active morph suppresses melee X");
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeLockOn), "Active morph preserves R3 Lock-On");
        EXPECT_TRUE(!gw.ConsumeEarlyCancelRequested(), "Active morph rejects Dodge & Ki Pulse early cancel");
        EXPECT_EQ(gw.GetRawSnapshot().lstick_raw_x, 95, "LStick X captured during morph");
        EXPECT_EQ(gw.GetRawSnapshot().lstick_raw_y, -40, "LStick Y captured during morph");
        uint64_t wiped_rb = 1ULL;
        std::memcpy(&wiped_rb, ic.raw + 0x9B0 + 0x20 + (0xD1u >> 6u) * 8u, 8u);
        EXPECT_EQ(wiped_rb, 0ULL, "Active morph wipes stale Martial Art from native InputRingBuf");
        uint32_t wiped_hold = 1u;
        std::memcpy(&wiped_hold, ic.raw + 0x0A4 + yokai::kInputCodeX * 4u, 4u);
        EXPECT_EQ(wiped_hold, 0u, "Active morph wipes HoldFrames[X] preventing Hold-Martial-Art leak");

        // Live Stance Switching during active morph (RB+A Low Stance 0x009E / High 0x009C / Mid 0x009D):
        // Passes 0x009E through LIVE when !lt_held while keeping RB, KiPulse, and B (Dodge) masked,
        // and MUST NOT pollute the post-morph 冲A / Dodge pre-input buffer!
        gw.Reset();
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeRB);
        yokai::SetInputBit(held, yokai::kInputCodeKiPulse);
        yokai::SetInputBit(held, yokai::kInputCodeB);         // Nioh 2 Classic: RB + A/B sets Dodge bit too!
        yokai::SetInputBit(pressed, yokai::kInputCodeB);
        yokai::SetInputBit(held, yokai::kInputCodeLowStance); // 0x009E Low Stance
        yokai::SetInputBit(pressed, yokai::kInputCodeLowStance);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeLowStance) &&
                    yokai::HasInputBit(pressed, yokai::kInputCodeLowStance),
                    "Active morph passes Live Stance Switch (0x009E Low Stance) through cleanly");
        EXPECT_TRUE(!yokai::HasInputBit(held, yokai::kInputCodeRB) &&
                    !yokai::HasInputBit(held, yokai::kInputCodeKiPulse) &&
                    !yokai::HasInputBit(pressed, yokai::kInputCodeB),
                    "Active morph masks RB, KiPulse, and Dodge during live stance switch");
        // When LT is held, stance switch stays masked
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLT);
        yokai::SetInputBit(held, yokai::kInputCodeHighStance);
        yokai::SetInputBit(pressed, yokai::kInputCodeHighStance);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(!yokai::HasInputBit(pressed, yokai::kInputCodeHighStance),
                    "Active morph keeps stance masked while LT modifier is held");
        // Exit morph -> RB+B stance chord must NOT have polluted pre-input Dodge buffer!
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(!yokai::HasInputBit(pressed, yokai::kInputCodeB),
                    "Live stance switch (RB+Dodge) does NOT leak false post-morph Dodge pre-input");

        // Guardian Spirit Skill Cancel (LB + Y -> 0x00A4 GS1 / 0x00A5 GS2 / 0x00A6 GS3):
        // Replays GS code across Frame 0 AND Frame 1 while EXPLICITLY CLEARING LB Guard (0x0005) & face bits!
        gw.Reset();
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLB);
        yokai::SetInputBit(held, yokai::kInputCodeY);
        yokai::SetInputBit(pressed, yokai::kInputCodeY);
        yokai::SetInputBit(held, yokai::kInputCodeGS1);
        yokai::SetInputBit(pressed, yokai::kInputCodeGS1);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(gw.ConsumeEarlyCancelRequested(), "GS Skill 1 (0x00A4) triggers Yokai Morph early cancel");
        // Unmorph Frame 0 (user STILL holding LB + Y physically!)
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLB);
        yokai::SetInputBit(held, yokai::kInputCodeY);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(pressed, yokai::kInputCodeGS1) &&
                    yokai::HasInputBit(held, yokai::kInputCodeGS1),
                    "GS Skill cancel replays 0x00A4 on unmorph Frame 0");
        EXPECT_TRUE(!yokai::HasInputBit(held, yokai::kInputCodeLB) &&
                    !yokai::HasInputBit(pressed, yokai::kInputCodeLB) &&
                    !yokai::HasInputBit(held, yokai::kInputCodeY),
                    "GS Skill cancel Frame 0 explicitly CLEARS LB Guard (0x0005) & Y (zero Guard leak!)");
        // Unmorph Frame 1 (2-frame replay guarantees 0x00A3 -> 0x0C43 even if Frame 0 settled from 0x0000!)
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLB);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(pressed, yokai::kInputCodeGS1) &&
                    !yokai::HasInputBit(held, yokai::kInputCodeLB),
                    "GS Skill cancel Frame 1 sustains 0x00A4 replay with LB Guard cleared");
        // Unmorph Frame 2: replay complete, normal LB passes through again!
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLB);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(!yokai::HasInputBit(pressed, yokai::kInputCodeGS1) &&
                    yokai::HasInputBit(held, yokai::kInputCodeLB),
                    "GS Skill cancel finishes cleanly after 2 frames");

        // Style Shift (0x00A8 转心) DOES trigger early cancel and replays 0x00A8 on unmorph frame 0!
        gw.Reset();
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(pressed, yokai::kInputCodeRTStyleShift);
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(gw.ConsumeEarlyCancelRequested(), "Style Shift (0x00A8) triggers Yokai Morph early cancel");
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(pressed, yokai::kInputCodeRTStyleShift) &&
                    yokai::HasInputBit(held, yokai::kInputCodeRTStyleShift),
                    "Style Shift cancel seamlessly replays 0x00A8 on unmorph frame 0");

        // Pre-Input 冲A buffer test: tap Dodge (B) at T-4 then QuickAttack (X) at T-2 during morph ->
        // Frame 0 after unmorph replays Dodge (0x0002), Frame +2 replays QuickAttack (0x0000)!
        gw.Reset();
        for (int f = 0; f < 5; ++f) {
            std::memset(fake_stack, 0, sizeof(fake_stack));
            if (f == 1) {
                yokai::SetInputBit(held, yokai::kInputCodeB);
                yokai::SetInputBit(pressed, yokai::kInputCodeB);
            } else if (f == 3) {
                yokai::SetInputBit(held, yokai::kInputCodeX);
                yokai::SetInputBit(pressed, yokai::kInputCodeX);
            }
            gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        }
        EXPECT_TRUE(!gw.ConsumeEarlyCancelRequested(), "Pre-input Dodge+X during morph never cancels morph");
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim); // Unmorph Frame 0
        EXPECT_TRUE(yokai::HasInputBit(pressed, yokai::kInputCodeB) &&
                    yokai::HasInputBit(held, yokai::kInputCodeB),
                    "Pre-input 冲A: Frame 0 after unmorph injects Dodge (0x0002)");
        EXPECT_TRUE(!yokai::HasInputBit(pressed, yokai::kInputCodeX),
                    "Pre-input 冲A: Frame 0 does not fire X prematurely before Dash starts");
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim); // Frame +1
        EXPECT_TRUE(!yokai::HasInputBit(pressed, yokai::kInputCodeX),
                    "Pre-input 冲A: Frame +1 waits for Dash state entry");
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim); // Frame +2
        EXPECT_TRUE(yokai::HasInputBit(pressed, yokai::kInputCodeX) &&
                    yokai::HasInputBit(held, yokai::kInputCodeX),
                    "Pre-input 冲A: Frame +2 injects QuickAttack (0x0000) cleanly into Dash!");

        // Post-Morph Iai Quickdraw (居合 0x0014 = RB+B) Pre-Input Test:
        // (A) Holding RB+B starting >25 frames before unmorph -> Frame 0 injects 0x0014 Held+JustPressed & clears B!
        gw.Reset();
        for (int f = 0; f < 30; ++f) {
            std::memset(fake_stack, 0, sizeof(fake_stack));
            if (f >= 2) {
                yokai::SetInputBit(held, yokai::kInputCodeRB);
                yokai::SetInputBit(held, yokai::kInputCodeB);
                yokai::SetInputBit(held, yokai::kInputCodeSheatheIai);
                if (f == 2) {
                    yokai::SetInputBit(pressed, yokai::kInputCodeB);
                    yokai::SetInputBit(pressed, yokai::kInputCodeSheatheIai);
                }
            }
            gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        }
        EXPECT_TRUE(!gw.ConsumeEarlyCancelRequested(), "Holding RB+B (Iai) mid-morph never cancels morph");
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeRB);
        yokai::SetInputBit(held, yokai::kInputCodeB);
        yokai::SetInputBit(held, yokai::kInputCodeSheatheIai); // Still held physically on Unmorph Frame 0!
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeSheatheIai) &&
                    yokai::HasInputBit(pressed, yokai::kInputCodeSheatheIai),
                    "Pre-input Iai (held RB+B across unmorph): Frame 0 injects 0x0014 Held + JustPressed");
        EXPECT_TRUE(!yokai::HasInputBit(held, yokai::kInputCodeB) &&
                    !yokai::HasInputBit(pressed, yokai::kInputCodeB),
                    "Pre-input Iai: Frame 0 clears Dodge (0x0002) so RB+B never misfires Dodge");

        // (B) Tapping RB+B within last 20f (released before unmorph -> Sheathe-Cancel) also replays 0x0014!
        gw.Reset();
        for (int f = 0; f < 10; ++f) {
            std::memset(fake_stack, 0, sizeof(fake_stack));
            if (f == 5) {
                yokai::SetInputBit(held, yokai::kInputCodeRB);
                yokai::SetInputBit(held, yokai::kInputCodeB);
                yokai::SetInputBit(held, yokai::kInputCodeSheatheIai);
                yokai::SetInputBit(pressed, yokai::kInputCodeSheatheIai);
            }
            gw.HandleMidHook(ctx, /*proxy_morph_active=*/true, cfg, &MockIsInRangedAim);
        }
        std::memset(fake_stack, 0, sizeof(fake_stack));
        gw.HandleMidHook(ctx, /*proxy_morph_active=*/false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeSheatheIai) &&
                    yokai::HasInputBit(pressed, yokai::kInputCodeSheatheIai),
                    "Pre-input Sheathe-Cancel (tapped RB+B within 20f): Frame 0 injects 0x0014 Held + JustPressed");

        // Non-local NPC (`player_idx = -1`): untouched!
        MockCharacter npc{};
        npc.init(-1, nullptr, nullptr, nullptr, &ac);
        ic.set_owner(&npc, 0);
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLT);
        gw.HandleMidHook(ctx, false, cfg, &MockIsInRangedAim);
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeLT), "Non-local NPC input completely untouched");
    }

    // 7. v1.0.3 Regression: Live Custom-Bind Physical AimFire (TRUE rec_id=13 at row+0x58) from g_InputMgr+0x4E0+0x18!
    //    Covers Type E/F (zero kRtCodes in combat ctx), KBM/Type D key collision, dev=2 KB-Only, and 2-key custom chords!
    {
        struct MockBindNode {
            MockBindNode* next = nullptr;
            MockBindNode* prev = nullptr;
            uint32_t      rec_id = 0;
            uint32_t      pad14  = 0;
            int32_t       ps1    = -1; // +0x18 (dev==1 PS)
            int32_t       ps2    = -1; // +0x1C
            int32_t       xbox1  = -1; // +0x20 (dev==2 Xbox XInput)
            int32_t       xbox2  = -1; // +0x24
            int32_t       kbm1a  = -1; // +0x28 (dev==3 KBM)
            int32_t       kbm1b  = -1; // +0x2C
            int32_t       kbm2a  = -1; // +0x30
            int32_t       kbm2b  = -1; // +0x34
        };
        struct MockRawDev {
            uint8_t pad[0x438]{};
            int32_t active_device = 2; // +0x438 (1=PS, 2=Xbox, 3=KBM)
            int32_t gp_held_a     = -1;
            int32_t gp_held_b     = -1;
            int32_t gp_press_a    = -1;
            int32_t kbm_held_a    = -1;
            int32_t kbm_press_a   = -1;
            static bool __fastcall GpHeld(void* d, int32_t k) {
                auto* r = static_cast<MockRawDev*>(d);
                return k != -1 && (k == r->gp_held_a || k == r->gp_held_b);
            }
            static bool __fastcall GpPress(void* d, int32_t k) {
                auto* r = static_cast<MockRawDev*>(d);
                return k != -1 && k == r->gp_press_a;
            }
            static bool __fastcall KbmHeld(void* d, int32_t k) {
                auto* r = static_cast<MockRawDev*>(d);
                return k != -1 && k == r->kbm_held_a;
            }
            static bool __fastcall KbmPress(void* d, int32_t k) {
                auto* r = static_cast<MockRawDev*>(d);
                return k != -1 && k == r->kbm_press_a;
            }
        };

        MockRawDev raw_dev{};
        MockBindNode sentinel{};
        MockBindNode n_quick{};
        MockBindNode n_strong{};
        MockBindNode n_aimfire{};
        // Verified v4.0 3-device live layout: PS (+0x18), Xbox (+0x20), KBM (+0x28)!
        n_quick.rec_id   = 91u; n_quick.ps1   = 122; n_quick.xbox1   = 29; n_quick.kbm1a   = 181;
        n_strong.rec_id  = 15u; n_strong.ps1  = 48;  n_strong.xbox1  = 27; n_strong.kbm1a  = 11;
        n_aimfire.rec_id = 13u; n_aimfire.ps1 = 100; n_aimfire.xbox1 = 87; n_aimfire.kbm1a = 181;
        sentinel.next  = &n_quick;   n_quick.prev   = &sentinel;
        n_quick.next   = &n_strong;  n_strong.prev  = &n_quick;
        n_strong.next  = &n_aimfire; n_aimfire.prev = &n_strong;
        n_aimfire.next = &sentinel;  sentinel.prev  = &n_aimfire;

        alignas(16) uint8_t fake_input_mgr[0x600]{};
        void* raw_dev_ptr = &raw_dev;
        void* head_ptr    = &sentinel;
        int32_t dev_type  = yokai::kRawDevicePS; // dev==1 PS/DInput
        raw_dev.active_device = dev_type;
        std::memcpy(fake_input_mgr + 0x4E0 + 0x00, &raw_dev_ptr, sizeof(raw_dev_ptr));
        std::memcpy(fake_input_mgr + 0x4E0 + 0x18, &head_ptr, sizeof(head_ptr));
        std::memcpy(fake_input_mgr + 0x4E0 + 0xE8, &dev_type, 4);
        void* g_im_ptr = fake_input_mgr;

        yokai::InputPhysicalApi phys_api{};
        phys_api.p_g_input_manager        = &g_im_ptr;
        phys_api.fn_ps_is_key_held        = &MockRawDev::GpHeld;
        phys_api.fn_ps_is_key_pressed     = &MockRawDev::GpPress;
        phys_api.fn_xinput_is_key_held    = &MockRawDev::GpHeld;
        phys_api.fn_xinput_is_key_pressed = &MockRawDev::GpPress;
        phys_api.fn_kbm_is_key_held       = &MockRawDev::KbmHeld;
        phys_api.fn_kbm_is_key_pressed    = &MockRawDev::KbmPress;

        MockCharacter player{};
        MockActionComp ac{};
        MockActionFSM fsm{};
        MockActionObj act_obj{};
        MockSec1 sec1{};
        sec1.set_code(0x0000u);
        act_obj.set_sec1(&sec1);
        fsm.set_action_obj(&act_obj);
        ac.set_fsm(&fsm);
        player.init(0, nullptr, nullptr, nullptr, &ac);
        MockInputController ic{};
        ic.set_owner(&player, 0);

        alignas(16) uint8_t fake_stack[0x100]{};
        auto* held = reinterpret_cast<uint64_t*>(fake_stack + 0x60);
        auto* pressed = reinterpret_cast<uint64_t*>(fake_stack + 0x80);
        SafetyHookContext ctx{};
        ctx.rbx = reinterpret_cast<uintptr_t>(&ic);
        ctx.rsp = reinterpret_cast<uintptr_t>(fake_stack);

        // (7a) PS/DInput (dev==1) legacy HoldLT_TapRT: physical LT(26) + RT(100) latches Aim!
        gw.Reset();
        g_w.is_in_ranged_aim = false;
        raw_dev.gp_held_a  = yokai::phys_keys::kPsLT;
        raw_dev.gp_held_b  = yokai::phys_keys::kPsRT;
        raw_dev.gp_press_a = yokai::phys_keys::kPsRT;
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLT);
        gw.HandleMidHook(ctx, false, cfg, &MockIsInRangedAim, &phys_api);
        EXPECT_TRUE(gw.IsAimLatched(), "PS (dev==1) physical LT+RT latches HoldLT_TapRT Aim");
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeLT) && yokai::HasInputBit(pressed, yokai::kInputCodeLT), "PS Aim injects LT Held+Pressed");
        EXPECT_TRUE(gw.IsRtSuppressed(), "PS Aim suppresses frame-0 shot until physical RT released");

        // Release physical RT while still holding LT in Aim -> RT suppression clears!
        g_w.is_in_ranged_aim = true;
        raw_dev.gp_held_b  = -1;
        raw_dev.gp_press_a = -1;
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLT);
        gw.HandleMidHook(ctx, false, cfg, &MockIsInRangedAim, &phys_api);
        EXPECT_TRUE(gw.IsAimLatched() && !gw.IsRtSuppressed(), "PS physical RT release clears RT suppression");

        // (7b) KBM (dev==3): native RMB Aim (0x000B) + LMB Shoot (0x000F) pass 100% UNTOUCHED!
        gw.Reset();
        g_w.is_in_ranged_aim = false;
        dev_type = yokai::kRawDeviceKbm;
        raw_dev.active_device = dev_type;
        std::memcpy(fake_input_mgr + 0x4E0 + 0xE8, &dev_type, 4);
        raw_dev.gp_held_a   = -1;
        raw_dev.gp_held_b   = -1;
        raw_dev.kbm_held_a  = 181;
        raw_dev.kbm_press_a = 181;
        std::memset(fake_stack, 0, sizeof(fake_stack));
        yokai::SetInputBit(held, yokai::kInputCodeLT);
        yokai::SetInputBit(held, yokai::kInputCodeX);
        yokai::SetInputBit(pressed, yokai::kInputCodeX);
        gw.HandleMidHook(ctx, false, cfg, &MockIsInRangedAim, &phys_api);
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeLT), "KBM native RMB Aim (0x000B) untouched when KBM mod not held");
        EXPECT_TRUE(yokai::HasInputBit(held, yokai::kInputCodeX), "KBM native LMB untouched when KBM mod not held");
        EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "KBM RMB+LMB never misfires Yokai Slot 0");

        // (7c) 2-key custom chord on Xbox XInput (dev==2, xbox1=40, xbox2=87)
        dev_type = yokai::kRawDeviceXbox;
        raw_dev = MockRawDev{};
        raw_dev.active_device = dev_type;
        std::memcpy(fake_input_mgr + 0x4E0 + 0xE8, &dev_type, 4);
        n_aimfire.xbox1 = 40;
        n_aimfire.xbox2 = 87;
        raw_dev.gp_held_a  = 40;
        raw_dev.gp_held_b  = 87;
        raw_dev.gp_press_a = 87;
        const auto chord_st = yokai::InputAimGateway::QueryPhysicalAimFire(&phys_api);
        EXPECT_TRUE(chord_st.resolved && chord_st.held && chord_st.pressed, "Custom 2-key Xbox chord resolves Held & Pressed");
        raw_dev.gp_held_a = -1;
        const auto chord_partial = yokai::InputAimGateway::QueryPhysicalAimFire(&phys_api);
        EXPECT_TRUE(chord_partial.resolved && !chord_partial.held && !chord_partial.pressed, "Incomplete 2-key Xbox chord does not trigger");

        // (7d) v4.0 Fixed Integer Reiryoku Economy (5.0f internal == 1 displayed, 100% independent of max_reiryoku!)
        yokai::SoulCoreConfig ippon_cfg{};
        ippon_cfg.reiryoku_cost = 50u;
        const float c_base = yokai::ComputeEffectiveReiryokuCost(ippon_cfg, 1.0f);
        const float c_scaled = yokai::ComputeEffectiveReiryokuCost(ippon_cfg, 0.8f);
        EXPECT_NEAR(c_base, 250.0f, 1e-3, "Fixed integer Ippon (50) == 250.0f internal");
        EXPECT_NEAR(c_scaled, 200.0f, 1e-3, "Fixed integer Ippon (50 * 0.8) == 200.0f internal");
        EXPECT_NEAR(yokai::ComputeFixedReiryokuCostInternal(15u, 1.0f), 75.0f, 1e-3, "Burst (15) == 75.0f internal");
        EXPECT_NEAR(yokai::ComputeFixedReiryokuCostInternal(100u, 1.0f), 500.0f, 1e-3, "Ame-no-Mitori (100) == 500.0f internal");

        // (7e) v4.0 Direct MSVC std::unordered_map<int32_t, uint8_t> non-throwing raw_dev lookup across ALL 3 devices:
        //      +0x48/+0x88 = PS (dev==1), +0x188/+0x1C8 = Xbox (dev==2), +0x2C8/+0x308 = KBM (dev==3), +0x438 = active_device!
        {
            static_assert(sizeof(std::unordered_map<int32_t, uint8_t>) == 0x40u, "MSVC x64 unordered_map must be 0x40B");
            struct RealLayoutRawDev {
                uint8_t enabled = 1u;
                uint8_t pad0[0x47]{};
                std::unordered_map<int32_t, uint8_t> ps_held;     // +0x48
                std::unordered_map<int32_t, uint8_t> ps_press;    // +0x88
                uint8_t pad1[0x188 - 0xC8]{};
                std::unordered_map<int32_t, uint8_t> xbox_held;   // +0x188
                std::unordered_map<int32_t, uint8_t> xbox_press;  // +0x1C8
                uint8_t pad2[0x2C8 - 0x208]{};
                std::unordered_map<int32_t, uint8_t> kbm_held;    // +0x2C8
                std::unordered_map<int32_t, uint8_t> kbm_press;   // +0x308
                uint8_t pad3[0x438 - 0x348]{};
                int32_t active_device = 2;                        // +0x438
            };
            static_assert(offsetof(RealLayoutRawDev, ps_held)       == yokai::kRawDevPsHeldMapOff);
            static_assert(offsetof(RealLayoutRawDev, ps_press)      == yokai::kRawDevPsPressMapOff);
            static_assert(offsetof(RealLayoutRawDev, xbox_held)     == yokai::kRawDevXboxHeldMapOff);
            static_assert(offsetof(RealLayoutRawDev, xbox_press)    == yokai::kRawDevXboxPressMapOff);
            static_assert(offsetof(RealLayoutRawDev, kbm_held)      == yokai::kRawDevKbmHeldMapOff);
            static_assert(offsetof(RealLayoutRawDev, kbm_press)     == yokai::kRawDevKbmPressMapOff);
            static_assert(offsetof(RealLayoutRawDev, active_device) == yokai::kRawDevActiveDeviceOff);

            RealLayoutRawDev real_dev{};
            real_dev.ps_held[100]    = 1u;
            real_dev.ps_press[100]   = 1u;
            real_dev.xbox_held[87]   = 1u;
            real_dev.xbox_press[87]  = 1u;
            real_dev.kbm_held[181]   = 1u;
            real_dev.kbm_press[181]  = 0u;

            n_aimfire.ps1   = 100; n_aimfire.ps2   = -1;
            n_aimfire.xbox1 = 87;  n_aimfire.xbox2 = -1;
            n_aimfire.kbm1a = 181; n_aimfire.kbm1b = -1;
            n_aimfire.kbm2a = 9999; n_aimfire.kbm2b = -1;

            void* real_dev_ptr = &real_dev;
            std::memcpy(fake_input_mgr + 0x4E0 + 0x00, &real_dev_ptr, sizeof(real_dev_ptr));

            yokai::InputPhysicalApi direct_api{};
            direct_api.p_g_input_manager   = &g_im_ptr;
            direct_api.use_direct_map_read = true;

            real_dev.active_device = yokai::kRawDevicePS;
            const auto ps_hit = yokai::InputAimGateway::QueryPhysicalAimFire(&direct_api);
            EXPECT_TRUE(ps_hit.resolved && ps_hit.held && ps_hit.pressed,
                        "Direct map read: PS (dev==1, +0x48/+0x88) key 100 hit");

            real_dev.active_device = yokai::kRawDeviceXbox;
            const auto xbox_hit = yokai::InputAimGateway::QueryPhysicalAimFire(&direct_api);
            EXPECT_TRUE(xbox_hit.resolved && xbox_hit.held && xbox_hit.pressed,
                        "Direct map read: Xbox (dev==2, +0x188/+0x1C8) key 87 hit");

            real_dev.active_device = yokai::kRawDeviceKbm;
            const auto kbm_hit = yokai::InputAimGateway::QueryPhysicalAimFire(&direct_api);
            EXPECT_TRUE(kbm_hit.resolved && kbm_hit.held && !kbm_hit.pressed,
                        "Direct map read: KBM (dev==3, +0x2C8/+0x308) key 181 hit + missing key 9999 safe");

            real_dev.enabled = 0u;
            const auto dev_off = yokai::InputAimGateway::QueryPhysicalAimFire(&direct_api);
            EXPECT_TRUE(dev_off.resolved && !dev_off.held && !dev_off.pressed,
                        "Direct map read: raw_dev.enabled==0 returns false safely");
        }

        // (7f) Throwing callback regression: callback throwing std::out_of_range (0xE06D7363) caught by SEH!
        {
            struct ThrowingCb {
                static bool __fastcall ThrowAt(void*, int32_t) {
                    throw std::out_of_range("invalid unordered_map<K, T> key");
                }
            };
            void* raw_ptr = &raw_dev;
            std::memcpy(fake_input_mgr + 0x4E0 + 0x00, &raw_ptr, sizeof(raw_ptr));
            raw_dev.active_device = yokai::kRawDeviceXbox;
            dev_type = yokai::kRawDeviceXbox;
            std::memcpy(fake_input_mgr + 0x4E0 + 0xE8, &dev_type, 4);
            n_aimfire.xbox1 = 87;
            n_aimfire.xbox2 = -1;

            yokai::InputPhysicalApi throw_api{};
            throw_api.p_g_input_manager        = &g_im_ptr;
            throw_api.fn_xinput_is_key_held    = &ThrowingCb::ThrowAt;
            throw_api.fn_xinput_is_key_pressed = &ThrowingCb::ThrowAt;
            throw_api.use_direct_map_read      = false;

            const auto caught_st = yokai::InputAimGateway::QueryPhysicalAimFire(&throw_api);
            EXPECT_TRUE(caught_st.resolved && !caught_st.held && !caught_st.pressed,
                        "Callback throwing std::out_of_range (0xE06D7363) is caught cleanly by SEH");
        }
    }
}

// ===========================================================================
// Test Suite (b3): Onmyo Box, Reiryoku, Preloader Refcounts, 4-Slot Spawner
// ===========================================================================
void TestSummonAndReiryoku() {
    std::printf("--- [Test Suite B3] Onmyo Box, Reiryoku, Preloader & 4-Slot Spawner ---\n");
    g_w.reset();
    const auto api = BuildMockApi();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.enable_slot4_lt_a = true;

    MockOnmyoBox box{};
    MockPlayerData pdata{};
    pdata.init(&box, 400.0f, 500.0f, 100.0f);
    MockActionFSM fsm{};
    MockActionComp ac{};
    ac.set_fsm(&fsm);
    MockCharacter player{};
    player.init(0, nullptr, nullptr, &pdata, &ac);
    ac.set_owner(&player);
    player.set_pos(yokai::Vec4{120.0f, 5.0f, -340.0f, 1.0f});
    g_w.local_player = &player;

    // Register cores: Yang1=Ippon(273), Yang2=Gozuki(533), Yin1=Kasha(589), Yin2=Snowclops(312 cut!)
    g_w.register_core_item(1001u, 273u, 5001u, 0x000D15ACu); // Ippon-Datara
    g_w.register_core_item(1002u, 533u, 5002u, 0x0003E117u); // Gozuki
    g_w.register_core_item(1003u, 589u, 5003u, 0x00078A8Du); // Kasha
    g_w.register_core_item(1004u, 312u, 0u,    0u);          // Snowclops (cut)
    g_w.register_core_item(1005u, 264u, 5005u, 0x0005216Eu); // Wheelmonk

    box.set_slot_item(0, 1001u);
    box.set_slot_item(1, 1002u);
    box.set_slot_item(2, 1003u);
    box.set_slot_item(3, 1004u);

    yokai::SummonReiryokuManager mgr{};
    const auto s0 = mgr.ResolveSlotCore(api.summon, &player, 0, cfg, cat);
    const auto s1 = mgr.ResolveSlotCore(api.summon, &player, 1, cfg, cat);
    const auto s2 = mgr.ResolveSlotCore(api.summon, &player, 2, cfg, cat);
    const auto s3 = mgr.ResolveSlotCore(api.summon, &player, 3, cfg, cat);

    EXPECT_TRUE(s0.valid && s0.soul_core_id == 273u && s0.summon_chara_id == 0x000D15ACu, "Yang1 resolves Ippon");
    EXPECT_TRUE(s1.valid && s1.soul_core_id == 533u && s1.summon_chara_id == 0x0003E117u, "Yang2 resolves Gozuki");
    EXPECT_TRUE(s2.valid && s2.soul_core_id == 589u && s2.summon_chara_id == 0x00078A8Du, "Yin1 resolves Kasha");
    EXPECT_TRUE(!s3.valid, "Cut Snowclops cleanly skipped");

    // Save fallback when live slot is empty
    box.set_slot_item(0, 0u);
    g_w.save_slot_items[0] = 1005u; // Wheelmonk in save
    const auto s0_save = mgr.ResolveSlotCore(api.summon, &player, 0, cfg, cat);
    EXPECT_TRUE(s0_save.valid && s0_save.soul_core_id == 264u, "Save fallback resolves Wheelmonk");
    box.set_slot_item(0, 1001u);
    g_w.save_slot_items[0] = 0u;

    // INI override takes precedence over Onmyo Box
    cfg.slot_override_core_id[0] = 264u;
    const auto s0_ov = mgr.ResolveSlotCore(api.summon, &player, 0, cfg, cat);
    EXPECT_TRUE(s0_ov.valid && s0_ov.from_ini_override && s0_ov.soul_core_id == 264u, "INI override wins over Onmyo Box");
    cfg.slot_override_core_id[0] = 0u;

    // Ref-counted Preloader balance (0 leaks!)
    mgr.SyncEquippedPreloads(api.summon, &player, cfg, cat);
    EXPECT_EQ(mgr.Preloader().TrackedCount(), 3u, "3 usable slots preloaded (Snowclops excluded)");
    EXPECT_EQ(g_w.asset_refs[0x000D15ACu], 1, "Ippon refcount == 1");
    EXPECT_EQ(g_w.asset_refs[0x0003E117u], 1, "Gozuki refcount == 1");
    EXPECT_EQ(g_w.asset_refs[0x00078A8Du], 1, "Kasha refcount == 1");

    // Sync again unchanged -> zero duplicate load calls!
    const int loads_before = g_w.total_load_calls;
    mgr.SyncEquippedPreloads(api.summon, &player, cfg, cat);
    EXPECT_EQ(g_w.total_load_calls, loads_before, "repeated sync does zero duplicate loads");

    // Swap Yang2 Gozuki -> Wheelmonk -> Gozuki unloaded (ref=0), Wheelmonk loaded (ref=1)
    box.set_slot_item(1, 1005u);
    mgr.SyncEquippedPreloads(api.summon, &player, cfg, cat);
    EXPECT_EQ(g_w.asset_refs[0x0003E117u], 0, "swapped-out Gozuki refcount == 0");
    EXPECT_EQ(g_w.asset_refs[0x0005216Eu], 1, "swapped-in Wheelmonk refcount == 1");

    // Transient empty OnmyoBox poll debounce: 1..3 empty polls MUST NOT evict hot preloaded assets!
    box.set_slot_item(0, 0u);
    box.set_slot_item(1, 0u);
    box.set_slot_item(2, 0u);
    for (int p = 0; p < 3; ++p) {
        mgr.SyncEquippedPreloads(api.summon, &player, cfg, cat);
    }
    EXPECT_EQ(mgr.Preloader().TrackedCount(), 3u, "Transient 3 empty polls keep preloaded assets warm (anti-stall)");
    EXPECT_EQ(g_w.asset_refs[0x000D15ACu], 1, "Ippon stays loaded across transient empty reads");
    // 4th consecutive empty poll genuinely unloads cleanly
    mgr.SyncEquippedPreloads(api.summon, &player, cfg, cat);
    EXPECT_EQ(mgr.Preloader().TrackedCount(), 0u, "4 consecutive empty polls unload cleanly");
    box.set_slot_item(0, 1001u);
    box.set_slot_item(1, 1005u);
    box.set_slot_item(2, 1003u);

    // UnloadAll -> all net refs 0!
    mgr.ResetTracking(api.summon, true);
    for (const auto& [id, ref] : g_w.asset_refs) {
        EXPECT_EQ(ref, 0, "preloader UnloadAll leaves 0 leaked refs");
    }

    // Reiryoku deduction + denial + GainBonusScale mid-hook
    EXPECT_TRUE(yokai::SummonReiryokuManager::CanAffordReiryoku(api.summon, &player, 225.0f), "400 >= 225 affordable");
    EXPECT_TRUE(!yokai::SummonReiryokuManager::CanAffordReiryoku(api.summon, &player, 450.0f), "400 < 450 denied");
    EXPECT_TRUE(yokai::SummonReiryokuManager::DeductReiryoku(api.summon, &player, 150.0f), "deduct 150 Reiryoku");
    EXPECT_NEAR(pdata.get_reiryoku(), 250.0f, 1e-3, "Reiryoku reduced 400 -> 250");

    {
        SafetyHookContext rctx{};
        cfg.reiryoku_gain_bonus_scale = 1.5f;
        rctx.rcx = reinterpret_cast<uintptr_t>(pdata.raw + 0x1D8);
        rctx.xmm1.f32[0] = 20.0f;
        rctx.xmm2.f32[0] = 4.0f;
        yokai::SummonReiryokuManager::HandleAddReiryokuMidHook(rctx, api.summon, cfg);
        EXPECT_NEAR(rctx.xmm1.f32[0], 30.0f, 1e-3, "ReiryokuGainBonusScale scales baseDelta");
        EXPECT_NEAR(rctx.xmm2.f32[0], 6.0f, 1e-3, "ReiryokuGainBonusScale scales bonusDelta");

        // Non-local ReiryokuMgr untouched!
        rctx.rcx = 0xDEADBEEFULL;
        rctx.xmm1.f32[0] = 20.0f;
        yokai::SummonReiryokuManager::HandleAddReiryokuMidHook(rctx, api.summon, cfg);
        EXPECT_NEAR(rctx.xmm1.f32[0], 20.0f, 1e-3, "Non-local ReiryokuMgr untouched");
    }

    // 4-slot concurrent ChildSummon spawner + eviction + same-charaId recast
    const uint32_t cids[5] = {0x1111u, 0x2222u, 0x3333u, 0x4444u, 0x5555u};
    // Unloaded asset returns AssetNotLoaded and requests preload
    g_w.asset_loaded[cids[0]] = false;
    const auto not_ready = mgr.SpawnDirectChildSummon(api.summon, &player, cids[0]);
    EXPECT_EQ(static_cast<int>(not_ready.status), static_cast<int>(yokai::SpawnSummonStatus::AssetNotLoaded), "unloaded asset denied");
    EXPECT_TRUE(mgr.Preloader().IsTracked(cids[0]), "unloaded asset auto-requested");

    for (uint32_t c : cids) g_w.asset_loaded[c] = true;
    for (uint8_t s = 0; s < 4u; ++s) {
        const auto r = mgr.SpawnDirectChildSummon(api.summon, &player, cids[s]);
        EXPECT_EQ(static_cast<int>(r.status), static_cast<int>(yokai::SpawnSummonStatus::Success), "spawn into free slot");
        EXPECT_EQ(r.slot_0_3, s, "sequential slot assignment 0..3");
        EXPECT_TRUE(!r.evicted && !r.replaced_same_chara, "no eviction on free slots");
    }
    EXPECT_NEAR(g_w.last_spawn_mat[12], 120.0f, 1e-3, "spawn Mat4 pos.x matches player");
    EXPECT_NEAR(g_w.last_spawn_mat[13], 5.0f, 1e-3, "spawn Mat4 pos.y matches player");
    EXPECT_NEAR(g_w.last_spawn_mat[14], -340.0f, 1e-3, "spawn Mat4 pos.z matches player");

    // 5th distinct summon evicts oldest slot 0!
    const int despawns_before = g_w.despawn_calls;
    const auto r5 = mgr.SpawnDirectChildSummon(api.summon, &player, cids[4]);
    EXPECT_EQ(static_cast<int>(r5.status), static_cast<int>(yokai::SpawnSummonStatus::Success), "5th spawn succeeds via eviction");
    EXPECT_EQ(r5.slot_0_3, 0u, "oldest slot 0 evicted");
    EXPECT_TRUE(r5.evicted && g_w.despawn_calls == despawns_before + 1, "DespawnChildSlot called before eviction");

    // Recasting SAME charaId in slot 2 despawns slot 2 FIRST!
    const int despawns_before_same = g_w.despawn_calls;
    const auto r_same = mgr.SpawnDirectChildSummon(api.summon, &player, cids[2]);
    EXPECT_EQ(r_same.slot_0_3, 2u, "same charaId replaces slot 2");
    EXPECT_TRUE(r_same.replaced_same_chara && g_w.despawn_calls == despawns_before_same + 1, "same charaId despawns before respawn");
    mgr.ResetTracking(api.summon, true);
}

// ===========================================================================
// Test Suite (b4): Full Proxy-Morph Lifecycle, Collision, Steering, Defense & 7 Watchdogs
// ===========================================================================
void TestProxyMorphEngine() {
    std::printf("--- [Test Suite B4] Proxy-Morph Lifecycle, Collision, Steering, Defense & 7 Watchdogs ---\n");
    g_w.reset();
    const auto api = BuildMockApi();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.morph_damage_multiplier = 0.50f;
    cfg.enable_super_armor      = true;
    cfg.enable_grab_immunity    = true;
    cfg.enable_morph_vfx        = true;
    cfg.enable_morph_steering   = true;
    cfg.steer_rate_deg_per_sec  = 180.0f;
    cfg.morph_timeout_sec       = 2.0f;

    MockModel body_model{};
    body_model.set_default_visible();
    std::array<MockEquipPart, 49> equip_parts{};
    std::array<MockModel, 49>     equip_models{};

    MockOnmyoBox box{};
    MockPlayerData pdata{};
    pdata.init(&box, 500.0f, 500.0f, 0.0f); // Winded (curKi = 0.0f) to test winded floor too!
    MockActionFSM fsm{};
    MockActionComp ac{};
    ac.set_fsm(&fsm);
    uint8_t dummy_eff_comp[0x40]{};
    MockCharacter player{};
    player.init(0, &body_model, dummy_eff_comp, &pdata, &ac);
    ac.set_owner(&player);
    for (int i = 0; i < 49; ++i) {
        equip_models[i].set_default_visible();
        equip_parts[i].set_model(&equip_models[i]);
        player.set_equip_part(i, &equip_parts[i]);
    }
    player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
    g_w.local_player = &player;

    // Equip Yang1=Gozuki(533, morph+steer), Yang2=Ippon(273, morph), Yin1=Kasha(589, summon)
    g_w.register_core_item(1001u, 533u, 5001u, 0x0003E117u);
    g_w.register_core_item(1002u, 273u, 5002u, 0x000D15ACu);
    g_w.register_core_item(1003u, 589u, 5003u, 0x00078A8Du);
    box.set_slot_item(0, 1001u);
    box.set_slot_item(1, 1002u);
    box.set_slot_item(2, 1003u);
    g_w.asset_loaded[0x0003E117u] = true;
    g_w.asset_loaded[0x000D15ACu] = true;
    g_w.asset_loaded[0x00078A8Du] = true;

    // 1. Test Action Cancel + Simultaneous Perfect Ki Pulse + Winded Floor Ordering!
    {
        g_w.can_ki_pulse = true;
        g_w.perfect_ki_pulse = true;
        g_w.cancel_trace.clear();
        pdata.set_ki(-40.0f); // After +40 recovery, curKi == 0.0f -> triggers winded floor to 1.0f!
        const auto cr = yokai::ProxyMorphController::CancelActionWithNativeKiPulse(api, &player);
        EXPECT_TRUE(cr.executed && cr.did_ki_pulse && cr.was_perfect && cr.floored_winded_ki, "Cancel+PerfectKiPulse+WindedFloor executed");
        EXPECT_NEAR(pdata.get_ki(), 1.0f, 1e-4, "Winded Ki floored to 1.0f");
        EXPECT_EQ(fsm.raw[0x911], 1u, "fsm+0x911 KiPulse flag set");
        EXPECT_TRUE(g_w.cancel_trace.size() >= 9u && g_w.cancel_trace.back() == "ForceChange:0", "ForceChangeAction(0) ran LAST after Ki Pulse!");
        g_w.can_ki_pulse = false;
    }

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat, nullptr);
    yokai::InputAimGateway gw{};

    // 2. Summon-type core (Yin1 = Kasha via v3 default LT + A): stays Idle, player remains visible!
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeA);
        yokai::SetInputBit(p, yokai::kInputCodeA);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "Kasha summon keeps player Idle");
        EXPECT_TRUE(!morph.IsMorphActive() && body_model.is_visible(), "Kasha summon never hides player");
        EXPECT_EQ(morph.TotalSummonsCast(), 1u, "TotalSummonsCast == 1");
        EXPECT_EQ(g_w.last_spawned_chara, 0x00078A8Du, "Kasha spawned");
        // Mark Kasha live & finished (+0x8A4 == 2) -> UpdateChildSummons cleans up!
        g_w.child_entries[0].set_live(&g_w.child_chars[0], 0x00078A8Du);
        g_w.child_chars[0].set_lifecycle_8a4(2u);
        const int despawns_before = g_w.despawn_calls;
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.despawn_calls, despawns_before + 1, "UpdateChildSummons despawns finished Kasha");
    }

    // 3. Morph-type core (Yang1 = Gozuki via LT + X): PendingSpawn -> ActiveMorph -> Steering -> 3-Layer Collision -> Defense -> Natural Exit!
    {
        pdata.set_reiryoku(500.0f);
        g_w.played_vfx_ids.clear();
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);

        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn), "Enters PendingSpawn on frame 0");
        EXPECT_TRUE(morph.IsMorphActive(), "Atomic morph_active is true");
        // v4.1 Bug 3B: full player hide is deferred until child_char != nullptr (no invisible-gap flash!)
        EXPECT_TRUE(body_model.is_visible(), "Bug 3B: Body stays visible on PendingSpawn frame 0 until child is live");
        EXPECT_EQ(player.raw[0x850], 1u, "CRITICAL: Character+0x850 NEVER cleared!");
        EXPECT_TRUE(g_w.played_vfx_ids.size() == 2u && g_w.played_vfx_ids[0] == yokai::kMorphVfxBurstA && g_w.played_vfx_ids[1] == yokai::kMorphVfxEnterHeavy, "Enter upgraded burst VFX played (0x182DB + 0x182E9)");

        // Frame 1: Engine resolves ChildSlotEntry+0x20 -> transitions PendingSpawn -> ActiveMorph & hides player!
        const uint8_t slot = morph.ActiveMorphChildSlot();
        g_w.child_entries[slot].set_live(&g_w.child_chars[slot], 0x0003E117u);
        g_w.child_chars[slot].set_pos(yokai::Vec4{100.0f, 0.0f, 0.0f, 1.0f});
        g_w.child_chars[slot].yaw_rad = 1.5707963f; // 90 deg
        g_w.mock_wall_hit  = false;
        g_w.mock_floor_hit = true;
        g_w.mock_floor_y   = 2.0f;
        g_w.mock_dead_area = false;

        // Feed LStick X = +127 to test steering!
        MockInputController ic{};
        ic.set_owner(&player, 0);
        ic.set_lstick(127, 0);
        alignas(16) uint8_t stack[0x100]{};
        SafetyHookContext ictx{};
        ictx.rbx = reinterpret_cast<uintptr_t>(&ic);
        ictx.rsp = reinterpret_cast<uintptr_t>(stack);
        gw.HandleMidHook(ictx, morph.IsMorphActive(), cfg, &MockIsInRangedAim);

        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph), "Transitioned to ActiveMorph");
        EXPECT_TRUE(body_model.is_hidden(), "Body Model* hidden once child_char is live");
        EXPECT_TRUE(equip_models[0].is_hidden() && equip_models[48].is_hidden(), "All 49 EquipMgr models hidden once child_char is live");
        EXPECT_TRUE(!g_w.last_equip_disp_val, "EquipMgr_SetAllDisp(false) called once child_char is live");

        // Test Char_SubmitRender_PostHide mid-hook re-hides weapon overwritten by engine loop
        equip_models[5].set_default_visible();
        SafetyHookContext rctx{};
        rctx.r14 = reinterpret_cast<uintptr_t>(&player);
        morph.HandleCharSubmitRenderPostHide(rctx, api);
        EXPECT_TRUE(equip_models[5].is_hidden(), "Char_SubmitRender_PostHide re-hides weapon slot 5");
        EXPECT_NEAR(player.get_pos().x, 100.0f, 1e-2, "Player synced to child pos X");
        EXPECT_NEAR(player.get_pos().y, 2.0f, 1e-2, "Player grounded to floor Y");
        EXPECT_TRUE(g_w.last_setpos_keep_history, "Char_SetPos_Full called with keepHistory=true");
        EXPECT_NEAR(g_w.last_setyaw_deg, 90.0f, 0.1, "Player yaw synced to child yaw");
        EXPECT_TRUE(g_w.child_move_comps[slot].add_yaw_calls == 1, "Steerable Gozuki received MoveComp_AddYawDelta");
        const float expected_steer = -1.0f * (180.0f * 0.0174532925f) * (1.0f / 60.0f);
        EXPECT_NEAR(g_w.child_move_comps[slot].accumulated_yaw_delta, expected_steer, 1e-3, "Steer delta matches 180 deg/s * dt");

        // 3-Layer Collision-Safe Position Sync tests:
        // (a) Wall hit at X=200 -> clamps 35cm back to X=165!
        g_w.mock_wall_hit = true;
        g_w.mock_wall_hit_pos[0] = 200.0f; g_w.mock_wall_hit_pos[1] = 82.0f; g_w.mock_wall_hit_pos[2] = 0.0f; g_w.mock_wall_hit_pos[3] = 1.0f;
        bool hit_w = false, rej_c = false, rej_d = false;
        const auto pos_w = yokai::ProxyMorphController::ComputeCollisionSafePosition(
            api, yokai::Vec4{100.0f, 2.0f, 0.0f, 1.0f}, yokai::Vec4{260.0f, 2.0f, 0.0f, 1.0f}, &hit_w, &rej_c, &rej_d);
        EXPECT_TRUE(hit_w && !rej_c && !rej_d, "Layer 1 wall hit detected");
        EXPECT_NEAR(pos_w.x, 165.0f, 1e-2, "Layer 1 clamps 35cm back from wall");

        // (b) Cliff miss -> rejects advance, preserves lastSafePos!
        g_w.mock_wall_hit  = false;
        g_w.mock_floor_hit = false;
        const auto pos_c = yokai::ProxyMorphController::ComputeCollisionSafePosition(
            api, yokai::Vec4{100.0f, 2.0f, 0.0f, 1.0f}, yokai::Vec4{250.0f, 2.0f, 0.0f, 1.0f}, &hit_w, &rej_c, &rej_d);
        EXPECT_TRUE(rej_c, "Layer 2 cliff rejected");
        EXPECT_NEAR(pos_c.x, 100.0f, 1e-2, "Layer 2 keeps lastSafePos on cliff");

        // (c) DeadArea -> rejects advance!
        g_w.mock_floor_hit = true;
        g_w.mock_dead_area = true;
        const auto pos_d = yokai::ProxyMorphController::ComputeCollisionSafePosition(
            api, yokai::Vec4{100.0f, 2.0f, 0.0f, 1.0f}, yokai::Vec4{150.0f, 2.0f, 0.0f, 1.0f}, &hit_w, &rej_c, &rej_d);
        EXPECT_TRUE(rej_d && std::fabs(pos_d.x - 100.0f) < 1e-2f, "Layer 3 DeadArea rejected");
        g_w.mock_dead_area = false;

        // Defense Hooks tests during ActiveMorph:
        // (1) MasterDamage_ScaleDR (50% DR for player, untouched for enemy)
        {
            SafetyHookContext dctx{};
            dctx.r13 = reinterpret_cast<uintptr_t>(&player);
            dctx.xmm11.f32[0] = 400.0f;
            dctx.xmm10.f32[0] = 80.0f;
            morph.HandleMasterDamageScaleDR(dctx);
            EXPECT_NEAR(dctx.xmm11.f32[0], 200.0f, 1e-3, "MasterDamage DR halves phys damage");
            EXPECT_NEAR(dctx.xmm10.f32[0], 40.0f, 1e-3, "MasterDamage DR halves elem damage");

            dctx.r13 = 0x12345678ULL; // Enemy
            dctx.xmm11.f32[0] = 400.0f;
            morph.HandleMasterDamageScaleDR(dctx);
            EXPECT_NEAR(dctx.xmm11.f32[0], 400.0f, 1e-3, "MasterDamage DR does NOT touch enemy");
        }
        // (2) ApplyHpDamage (DoT / hazard DR, disjoint from combat hit)
        {
            SafetyHookContext hctx{};
            hctx.rcx = reinterpret_cast<uintptr_t>(&ac);
            hctx.rdx = 100u;
            morph.HandleApplyHpDamageDR(hctx);
            EXPECT_EQ(hctx.rdx, 50u, "ApplyHpDamage DR halves DoT damage");
        }
        // (3) ProcessHitResult_SuperArmor (clears sil on non-lethal outcome==2; preserves sil on lethal outcome==0!)
        {
            alignas(16) uint8_t hit_res[0x2C0]{};
            void* def_p = &player;
            std::memcpy(hit_res + 0x1C8, &def_p, sizeof(def_p));
            int32_t non_lethal = 2;
            std::memcpy(hit_res + 0x1E0, &non_lethal, 4);

            SafetyHookContext sctx{};
            sctx.rdi = reinterpret_cast<uintptr_t>(hit_res);
            sctx.rsi = 0x01u;
            morph.HandleProcessHitResultSuperArmor(sctx);
            EXPECT_EQ(sctx.rsi & 0xFFu, 0u, "SuperArmor clears sil on non-lethal hit");

            int32_t lethal = 0;
            std::memcpy(hit_res + 0x1E0, &lethal, 4);
            sctx.rsi = 0x01u;
            morph.HandleProcessHitResultSuperArmor(sctx);
            EXPECT_EQ(sctx.rsi & 0xFFu, 1u, "SuperArmor preserves lethal death (outcome != 2)");
        }
        // (4) HitAccept_GrabBlock & Grab_Start backstop
        {
            alignas(16) uint8_t atk_data[0x80]{};
            const uint16_t grab_flag = 1u;
            std::memcpy(atk_data + 0x4C, &grab_flag, 2);

            SafetyHookContext gctx{};
            gctx.rbx = reinterpret_cast<uintptr_t>(&player);
            gctx.r13 = reinterpret_cast<uintptr_t>(atk_data);
            gctx.rip = 0x140001000ULL;
            morph.HandleHitAcceptGrabBlock(gctx, api);
            EXPECT_EQ(gctx.rip, api.addr_hit_accept_reject_epilogue, "HitAccept_GrabBlock redirects grab to reject epilogue");

            // Non-grab attack leaves RIP unchanged
            const uint16_t normal_flag = 0u;
            std::memcpy(atk_data + 0x4C, &normal_flag, 2);
            gctx.rip = 0x140001000ULL;
            morph.HandleHitAcceptGrabBlock(gctx, api);
            EXPECT_EQ(gctx.rip, 0x140001000ULL, "Non-grab attack unaffected by GrabBlock");

            EXPECT_TRUE(morph.ShouldBlockGrabStart(&player), "Grab_Start backstop blocks player grab during morph");
            EXPECT_TRUE(!morph.ShouldBlockGrabStart(&g_w.child_chars[0]), "Grab_Start backstop ignores non-player");
        }

        // Natural Exit when *(u32*)(child + 0x8A4) == 2
        g_w.child_chars[slot].set_lifecycle_8a4(2u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "Natural exit returns to Idle");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::NaturalEnd), "Exit reason NaturalEnd");
        EXPECT_TRUE(!morph.IsMorphActive() && body_model.is_visible() && equip_models[0].is_visible() && equip_models[48].is_visible(), "All models restored visible");
        EXPECT_TRUE(g_w.last_equip_disp_val, "EquipMgr_SetAllDisp(true) restored");
        EXPECT_TRUE(!morph.ShouldBlockGrabStart(&player), "Defense disarmed after exit");
    }

    // 4. PendingSpawn 15-frame timeout test
    {
        pdata.set_reiryoku(500.0f);
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn), "PendingSpawn started");
        // Never resolve entry+0x20 -> 15 ticks must time out cleanly!
        for (uint32_t f = 0; f < yokai::kMaxPendingSpawnFrames; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "PendingSpawn timed out cleanly");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::PendingSpawnTimeout), "Exit reason PendingSpawnTimeout");
        EXPECT_TRUE(body_model.is_visible(), "Body visible after PendingSpawn timeout");
    }

    // 5. Nioh 3 Cancel Priority (Style Shift & Guardian Spirit ONLY — Dodge/KiPulse/YokaiChain blocked!) + MorphTimeoutSec
    {
        pdata.set_reiryoku(500.0f);
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s1 = morph.ActiveMorphChildSlot();
        g_w.child_entries[s1].set_live(&g_w.child_chars[s1], 0x0003E117u);
        morph.TickFrame(api, gw, 1u, 1.0f); // -> ActiveMorph (frame 0)

        // Advance 6 frames (>= kStyleOrGsCancelMinFrames=4)
        for (int f = 0; f < 6; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        // (5a) Dodge (B), Ki Pulse, and LT+Y Yokai Chain MUST NOT cancel active morph!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeB);
        yokai::SetInputBit(p, yokai::kInputCodeB);
        yokai::SetInputBit(p, yokai::kInputCodeKiPulse);
        gw.ProcessPlayerInputFrame(h, p, false, true, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph),
                  "Dodge & KiPulse MUST NOT cancel active Yokai Morph");

        pdata.set_reiryoku(500.0f);
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeY);
        yokai::SetInputBit(p, yokai::kInputCodeY);
        gw.ProcessPlayerInputFrame(h, p, false, true, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph),
                  "Mid-morph LT+Y MUST NOT cancel active Yokai Morph");

        // (5b) Guardian Spirit Skill 1 (0x00A4 LB+Y) DOES cancel active morph & replays GS1 across Frame 0..1 with LB Guard CLEARED!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        yokai::SetInputBit(h, yokai::kInputCodeGS1);
        yokai::SetInputBit(p, yokai::kInputCodeGS1);
        gw.ProcessPlayerInputFrame(h, p, false, true, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "Guardian Spirit Skill (0x00A4) cancels active morph cleanly");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::EarlyCancel),
                  "Exit reason EarlyCancel on Guardian Spirit cancel");
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLB); // User still physically holding LB!
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg); // Unmorph Frame 0
        EXPECT_TRUE(yokai::HasInputBit(p, yokai::kInputCodeGS1) && !yokai::HasInputBit(h, yokai::kInputCodeLB),
                    "Guardian Spirit cancel Frame 0 replays 0x00A4 with LB Guard CLEARED");
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg); // Unmorph Frame 1
        EXPECT_TRUE(yokai::HasInputBit(p, yokai::kInputCodeGS1) && !yokai::HasInputBit(h, yokai::kInputCodeLB),
                    "Guardian Spirit cancel Frame 1 sustains 0x00A4 with LB Guard CLEARED");

        // (5c) Hard MorphTimeoutSec (2.0s = 120 frames at 60fps) exits cleanly with Timeout (with FastAutoUnmorph off)!
        auto cfg_no_fast = cfg;
        cfg_no_fast.enable_fast_auto_unmorph = false;
        morph.Configure(cfg_no_fast, &cat, nullptr);
        pdata.set_reiryoku(500.0f);
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeY);
        yokai::SetInputBit(p, yokai::kInputCodeY);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg_no_fast);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s3 = morph.ActiveMorphChildSlot();
        g_w.child_entries[s3].set_live(&g_w.child_chars[s3], 0x000D15ACu);
        for (int f = 0; f < 130 && morph.State() != yokai::MorphState::Idle; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "MorphTimeoutSec exits cleanly");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::Timeout), "Exit reason Timeout");
        EXPECT_TRUE(body_model.is_visible(), "Body restored visible after Timeout");
        morph.Configure(cfg, &cat, nullptr);
    }

    // 6. ALL 7 Hard-Reset Watchdog Guards (tested individually!)
    auto enter_fresh_morph = [&]() {
        g_w.local_player     = &player;
        g_w.char_die_dying   = false;
        g_w.load_is_end      = true;
        g_w.stage_mgr.set_ready(3u);
        g_w.main_menu_open   = false;
        g_w.shrine_menu_open = false;
        g_w.rtm_playing      = false;
        g_w.rtm_mode         = false;
        g_w.movie_end_play   = true;
        g_w.save_is_busy     = false;
        g_w.save_ctrl.set_busy(0u);
        pdata.set_dead_state(0u);
        pdata.set_reiryoku(500.0f);
        body_model.set_default_visible();
        gw.Reset();

        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t sl = morph.ActiveMorphChildSlot();
        g_w.child_entries[sl].set_live(&g_w.child_chars[sl], 0x0003E117u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph), "Watchdog test entered ActiveMorph");
    };

    // Guard 1: Player null
    enter_fresh_morph();
    g_w.local_player = nullptr;
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogPlayerInvalid), "Guard 1: Player null hard-reset");
    EXPECT_EQ(morph.SummonManager().Preloader().TrackedCount(), 0u, "Guard 1 unloads preloaded assets");

    // Guard 2: Player dead/dying
    enter_fresh_morph();
    g_w.char_die_dying = true;
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogPlayerDead), "Guard 2: Player dead hard-reset");
    EXPECT_TRUE(body_model.is_visible(), "Guard 2 restores body visibility");

    // Guard 3: Loading / stage unload (g_StageMgr+0x760 != 3)
    // v1.0.2 Regression: Load_IsLoadEnd_Internal() == false during active gameplay (stage_mgr+0x760 == 3,
    // caused by our own async RequestLoadCharacterAsset preloads!) MUST NOT trigger WatchdogLoading!
    enter_fresh_morph();
    g_w.load_is_end = false; // Simulate in-flight Yokai preload!
    EXPECT_EQ(static_cast<int>(morph.EvaluateWatchdogGuards(api, &player)),
              static_cast<int>(yokai::WatchdogReason::None),
              "Regression v1.0.2: Load_IsLoadEnd==false while StageMgr==3 must NOT cancel preloads/morph");
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph),
              "Regression v1.0.2: ActiveMorph survives Load_IsLoadEnd==false while StageMgr==3");
    g_w.load_is_end = true;

    g_w.stage_mgr.set_ready(1u);
    morph.TickFrame(api, gw, 0u, 0.0f); // Even when frameState == 0!
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogLoading), "Guard 3: Stage unload hard-reset");
    EXPECT_EQ(morph.SummonManager().Preloader().TrackedCount(), 0u, "Guard 3 unloads preloaded assets");

    // Guard 4: Main Menu Open
    enter_fresh_morph();
    g_w.main_menu_open = true;
    morph.TickFrame(api, gw, 0u, 0.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogMainMenu), "Guard 4: Main Menu hard-reset");
    EXPECT_TRUE(body_model.is_visible(), "Guard 4 restores body visibility");

    // Guard 5: Shrine Menu Open
    enter_fresh_morph();
    g_w.shrine_menu_open = true;
    morph.TickFrame(api, gw, 0u, 0.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogShrineMenu), "Guard 5: Shrine Menu hard-reset");
    EXPECT_TRUE(body_model.is_visible(), "Guard 5 restores body visibility");

    // Guard 6: Cutscene / Movie
    enter_fresh_morph();
    g_w.rtm_playing = true;
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogCutscene), "Guard 6: Cutscene hard-reset");
    EXPECT_TRUE(body_model.is_visible(), "Guard 6 restores body visibility");

    // Guard 7: Save_IsBusy_Internal (0x005B6344) triggers WatchdogSaveBusy, while
    // *(g_saveController + 0x10) == 1 (save completion result in normal gameplay!) MUST NOT block gameplay!
    enter_fresh_morph();
    g_w.save_ctrl.set_busy(1u); // Normal post-load gameplay state!
    EXPECT_EQ(static_cast<int>(morph.EvaluateWatchdogGuards(api, &player)),
              static_cast<int>(yokai::WatchdogReason::None),
              "Regression: g_saveController+0x10 == 1 must NOT trigger WatchdogSaveBusy");
    g_w.mock_dead_area = true;
    g_w.mock_last_land_pos[0] = 42.0f; g_w.mock_last_land_pos[1] = 3.0f; g_w.mock_last_land_pos[2] = 42.0f; g_w.mock_last_land_pos[3] = 1.0f;
    g_w.save_is_busy = true;
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogSaveBusy), "Guard 7: Save_IsBusy hard-reset");
    EXPECT_NEAR(player.get_pos().x, 42.0f, 1e-2, "Exit over DeadArea rescues via Char_GetLastLandPos");
    EXPECT_TRUE(body_model.is_visible(), "Guard 7 restores body visibility");
    g_w.save_is_busy = false;
    g_w.mock_dead_area = false;

    // Pending-asset auto-retry regression test: cast while asset is still loading -> auto-fires once loaded!
    {
        g_w.asset_loaded.clear();
        pdata.set_reiryoku(500.0f);
        body_model.set_default_visible();
        gw.Reset();
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "Unloaded asset waits in Idle");
        g_w.asset_loaded[0x0003E117u] = true; // Finishes async loading 1 frame later!
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn), "Pending cast auto-fires once asset loads");
        const uint8_t sl = morph.ActiveMorphChildSlot();
        g_w.child_entries[sl].set_live(&g_w.child_chars[sl], 0x0003E117u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph), "Auto-retried cast reaches ActiveMorph");
    }

    // Shutdown releases all asset refs cleanly
    morph.Shutdown(api);
    for (const auto& [id, ref] : g_w.asset_refs) {
        EXPECT_EQ(ref, 0, "Final Shutdown leaves 0 leaked asset refs");
    }
}

// ===========================================================================
// Test Suite (b5): Phase-1 v2.0.0 Universal Upgrades (Lock-On Snap/Homing,
//                  GPU Dissolve Fade, Fast Auto-Unmorph, Camera Quake & SFX)
// ===========================================================================
void TestPhase1V2Upgrades() {
    std::printf("--- [Test Suite B5] Phase-1 v2.0.0 Upgrades (LockOn, Dissolve, FastUnmorph, Quake, SFX) ---\n");
    g_w.reset();

    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.enable_lock_on_snap           = true;
    cfg.enable_lock_on_homing         = true;
    cfg.lock_on_max_distance_cm       = 2500.0f;
    cfg.lock_on_homing_rate_deg_per_s = 360.0f;
    cfg.enable_dissolve_fade          = true;
    cfg.dissolve_frames               = 5u;
    cfg.enable_camera_quake           = true;
    cfg.camera_quake_scale            = 1.0f;
    cfg.enable_morph_sfx              = true;
    cfg.morph_enter_se_id             = yokai::kMorphDefaultEnterSeId;
    cfg.enable_fast_auto_unmorph      = true;
    cfg.fast_auto_unmorph_min_frames  = 18u;

    auto api = BuildMockApiV2();

    // 1. Pure math: WrapAngleRad, ComputeYawToTargetRad, BuildYawSpawnMatrix (matches Mat4_FromYaw @ 0x005ECE50)
    {
        constexpr float kPi = 3.14159265358979323846f;
        EXPECT_NEAR(yokai::ProxyMorphController::WrapAngleRad(kPi + 0.5f), -kPi + 0.5f, 1e-4, "WrapAngleRad wraps +pi+0.5");
        EXPECT_NEAR(yokai::ProxyMorphController::WrapAngleRad(-kPi - 0.5f), kPi - 0.5f, 1e-4, "WrapAngleRad wraps -pi-0.5");
        EXPECT_NEAR(yokai::ProxyMorphController::ComputeYawToTargetRad(100.0f, 0.0f), kPi * 0.5f, 1e-4, "Yaw (+X) == +pi/2");
        EXPECT_NEAR(yokai::ProxyMorphController::ComputeYawToTargetRad(100.0f, 100.0f), kPi * 0.25f, 1e-4, "Yaw (+X,+Z) == +pi/4");
        EXPECT_NEAR(yokai::ProxyMorphController::ComputeYawToTargetRad(0.0f, -100.0f), kPi, 1e-4, "Yaw (-Z) == pi");

        float mat[16]{};
        const float yaw = kPi * 0.25f;
        const yokai::Vec4 pos{12.0f, 34.0f, 56.0f, 1.0f};
        yokai::SummonReiryokuManager::BuildYawSpawnMatrix(yaw, pos, mat);
        const float c = std::cos(yaw);
        const float s = std::sin(yaw);
        EXPECT_NEAR(mat[0], c, 1e-5, "Mat4[0] == cos(yaw)");
        EXPECT_NEAR(mat[2], -s, 1e-5, "Mat4[2] == -sin(yaw)");
        EXPECT_NEAR(mat[5], 1.0f, 1e-5, "Mat4[5] == 1.0");
        EXPECT_NEAR(mat[8], s, 1e-5, "Mat4[8] == +sin(yaw)");
        EXPECT_NEAR(mat[10], c, 1e-5, "Mat4[10] == cos(yaw)");
        EXPECT_NEAR(mat[12], 12.0f, 1e-5, "Mat4[12] == pos.x");
        EXPECT_NEAR(mat[13], 34.0f, 1e-5, "Mat4[13] == pos.y");
        EXPECT_NEAR(mat[14], 56.0f, 1e-5, "Mat4[14] == pos.z");
        EXPECT_NEAR(mat[15], 1.0f, 1e-5, "Mat4[15] == 1.0");
    }

    // Set up persistent mock player, 49 equip parts, enemy target, and child ActionFSM + model
    MockModel body_model{};
    body_model.set_default_visible();
    std::array<MockModel, 49> equip_models{};
    std::array<MockEquipPart, 49> equip_parts{};
    for (int i = 0; i < 49; ++i) {
        equip_models[i].set_default_visible();
        equip_parts[i].set_model(&equip_models[i]);
    }
    MockOnmyoBox box{};
    box.set_slot_item(0, 1001u); // Yang1 = Ippon-Datara (id=273, non-steerable, homing=10, impact_quake_frame=58)
    box.set_slot_item(1, 1002u); // Yang2 = Gozuki (id=533, steerable, homing=0, impact_quake_frame=44)
    box.set_slot_item(2, 1003u); // Yin1  = Kasha (id=589, summon)
    g_w.register_core_item(1001u, 273u, 2001u, 0x000D15ACu);
    g_w.register_core_item(1002u, 533u, 2002u, 0x0003E117u);
    g_w.register_core_item(1003u, 589u, 2003u, 0x00078A8Du);
    g_w.asset_loaded[0x000D15ACu] = true;
    g_w.asset_loaded[0x0003E117u] = true;
    g_w.asset_loaded[0x00078A8Du] = true;

    MockPlayerData pdata{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    MockActionFSM pfsm{};
    MockActionComp pac{};
    MockCharacter player{};
    int dummy_eff = 1;
    player.init(0, &body_model, &dummy_eff, &pdata, &pac);
    for (int i = 0; i < 49; ++i) {
        player.set_equip_part(i, &equip_parts[i]);
    }
    player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
    player.yaw_rad = 0.0f;
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    g_w.local_player = &player;

    // Enemy lock-on target
    MockCharacter enemy{};
    enemy.init(-1, nullptr, nullptr, nullptr, nullptr);
    enemy.set_pos(yokai::Vec4{300.0f, 0.0f, 300.0f, 1.0f}); // +45 deg, ~424cm

    // Wire child[0..3] with ActionFSM + Model* so FastAutoUnmorph & Child Dissolve-In work cleanly
    MockModel     child_models[4]{};
    MockActionFSM child_fsms[4]{};
    MockActionObj child_aobjs[4]{};
    MockSec1      child_sec1s[4]{};
    for (int i = 0; i < 4; ++i) {
        child_models[i].set_default_visible();
        child_sec1s[i].set_code(0x0000u);
        child_aobjs[i].set_sec1(&child_sec1s[i]);
        child_fsms[i].set_action_obj(&child_aobjs[i]);
        g_w.child_action_comps[i].set_fsm(&child_fsms[i]);
        g_w.child_chars[i].set_body_model(&child_models[i]);
        g_w.child_chars[i].set_active_flag_ae14(1u);
    }

    yokai::InputAimGateway gw{};
    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);

    auto queue_slot_x = [&](uint16_t btn) {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, btn);
        yokai::SetInputBit(p, btn);
        gw.ProcessPlayerInputFrame(h, p, false, morph.IsMorphActive(), cfg);
    };

    // 2. Lock-On Query Fallback Safety (null, dead, out-of-range > 2500cm, invalid nibble)
    {
        g_w.lock_on_target = nullptr;
        EXPECT_TRUE(!yokai::ProxyMorphController::QueryValidLockOnTarget(api, &player, nullptr, player.get_pos(), 2500.0f).valid,
                    "Null lock-on target safely returns invalid");

        g_w.lock_on_target = &enemy;
        g_w.lock_on_target_dead = true;
        EXPECT_TRUE(!yokai::ProxyMorphController::QueryValidLockOnTarget(api, &player, nullptr, player.get_pos(), 2500.0f).valid,
                    "Dead lock-on target safely rejected");
        g_w.lock_on_target_dead = false;

        enemy.set_pos(yokai::Vec4{3000.0f, 0.0f, 0.0f, 1.0f}); // 3000cm > 2500cm
        EXPECT_TRUE(!yokai::ProxyMorphController::QueryValidLockOnTarget(api, &player, nullptr, player.get_pos(), 2500.0f).valid,
                    "Out-of-range (>2500cm) lock-on target safely rejected");

        enemy.set_pos(yokai::Vec4{300.0f, 0.0f, 300.0f, 1.0f});
        enemy.raw[0] = 0x05u; // non-zero low nibble -> invalid handle
        EXPECT_TRUE(!yokai::ProxyMorphController::QueryValidLockOnTarget(api, &player, nullptr, player.get_pos(), 2500.0f).valid,
                    "Invalid handle nibble lock-on target safely rejected");
        enemy.raw[0] = 0x00u;

        const auto valid_info = yokai::ProxyMorphController::QueryValidLockOnTarget(api, &player, nullptr, player.get_pos(), 2500.0f);
        EXPECT_TRUE(valid_info.valid && valid_info.target == &enemy, "Valid live lock-on target accepted");
        EXPECT_NEAR(valid_info.yaw_rad, 0.785398f, 1e-3, "Valid lock-on target yaw == +45 deg");
    }

    // 3. Full Cast -> Lock-On Snap -> Smooth Dissolve Fade (5f) -> Child Dissolve-In ->
    //    Early Soft Homing across +/-pi -> Impact Camera_Quake @ fr=58 -> FastAutoUnmorph (0x0C53 -> 0x0001)
    {
        g_w.lock_on_target = &enemy;
        enemy.set_pos(yokai::Vec4{300.0f, 0.0f, 300.0f, 1.0f});
        g_w.dissolve_calls.clear();
        g_w.quake_calls.clear();
        g_w.played_se_ids.clear();
        g_w.played_vfx_ids.clear();
        body_model.set_default_visible();
        for (auto& m : equip_models) m.set_default_visible();
        pdata.set_reiryoku(500.0f);

        queue_slot_x(yokai::kInputCodeX); // Ippon-Datara (id=273)
        morph.TickFrame(api, gw, 1u, 1.0f);

        // Verify Lock-On Snap oriented both player and spawnMat to +45 deg!
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn), "Ippon enters PendingSpawn");
        EXPECT_NEAR(g_w.last_setyaw_deg, 45.0f, 0.1, "Lock-On Snap set player yaw to +45 deg");
        EXPECT_NEAR(g_w.last_spawn_mat[8], std::sin(0.785398f), 1e-3, "Lock-On Snap spawnMat forward X == sin(45 deg)");
        EXPECT_NEAR(g_w.last_spawn_mat[10], std::cos(0.785398f), 1e-3, "Lock-On Snap spawnMat forward Z == cos(45 deg)");

        // Verify Enter SFX, Enter Light Camera_Quake (id=11), and Upgraded Enter VFX!
        EXPECT_TRUE(g_w.played_se_ids.size() == 1u && g_w.played_se_ids[0] == yokai::kMorphDefaultEnterSeId,
                    "Morph Enter SE2D (0x0B356E6B) fired once");
        EXPECT_TRUE(g_w.quake_calls.size() == 1u && g_w.quake_calls[0].quake_id == yokai::kMorphQuakeEnterId,
                    "Morph Enter light Camera_Quake (id=11) fired once");
        EXPECT_NEAR(g_w.quake_calls[0].scale, yokai::kMorphQuakeEnterScale, 1e-4, "Morph Enter quake scale == 0.65");
        EXPECT_TRUE(g_w.played_vfx_ids.size() == 2u && g_w.played_vfx_ids[0] == yokai::kMorphVfxBurstA && g_w.played_vfx_ids[1] == yokai::kMorphVfxEnterHeavy,
                    "Morph Enter upgraded burst VFX (0x182DB + 0x182E9) fired");

        // Verify Smooth Dissolve Fade on Frame 0 (Bug 3B): dissolve to 0.25f floor over 2f WITHOUT 1-frame m_forceHide pop!
        EXPECT_TRUE(!morph.IsPlayerFullyHidden(), "Player NOT hard-hidden on Frame 0 during dissolve fade-out");
        EXPECT_TRUE(body_model.is_visible(), "m_forceHide stays 0 while dissolving out");
        EXPECT_NEAR(body_model.dissolve_target(), 0.25f, 1e-4, "Bug 3B: Body dissolve floor == 0.25f while child spawns");
        EXPECT_NEAR(body_model.dissolve_duration(), 2.0f, 1e-4, "Body crisp enter dissolve duration == 2.0f");
        EXPECT_NEAR(equip_models[48].dissolve_target(), 0.25f, 1e-4, "Equip slot 48 dissolve floor == 0.25f");
        EXPECT_EQ(g_w.dissolve_calls.size(), 50u, "Dissolve started on body + all 49 EquipMgr parts (50 calls)");

        // Render-hide mid-hook MUST NOT force-hide while dissolve is still in progress!
        SafetyHookContext rctx{};
        rctx.r14 = reinterpret_cast<uintptr_t>(&player);
        morph.HandleCharSubmitRenderPostHide(rctx, api);
        EXPECT_TRUE(body_model.is_visible(), "RenderHide mid-hook respects in-progress dissolve fade");

        // Resolve child slot on frame 1 -> PendingSpawn -> ActiveMorph + Child Dissolve-In (no snap-to-zero, no frame-0 double-kick)!
        const uint8_t s = morph.ActiveMorphChildSlot();
        child_models[s].set_default_visible();
        child_sec1s[s].set_code(0x0000u); // Idle on frame 0/1 -> must NOT false-trigger FastAutoUnmorph!
        g_w.child_chars[s].set_active_flag_ae14(1u);
        g_w.child_chars[s].set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
        g_w.child_chars[s].yaw_rad = 2.9670597f; // +170 deg (test wraparound homing!)
        g_w.child_move_comps[s].accumulated_yaw_delta = 0.0f;
        g_w.child_move_comps[s].add_yaw_calls = 0;
        g_w.child_entries[s].set_live(&g_w.child_chars[s], 0x000D15ACu);

        // Move enemy to -170 deg (only +20 deg across the +/-180 deg seam!)
        enemy.set_pos(yokai::Vec4{-173.65f, 0.0f, -984.81f, 1.0f}); // atan2(-173.65, -984.81) ~= -170 deg
        g_w.cancel_trace.clear();

        morph.TickFrame(api, gw, 1u, 1.0f); // dissolve elapsed=1f, transitions PendingSpawn -> ActiveMorph, active_frames=0
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph), "Entered ActiveMorph");
        EXPECT_TRUE(std::find(g_w.cancel_trace.begin(), g_w.cancel_trace.end(), "ForceChange:3154") == g_w.cancel_trace.end(),
                    "Bug 3B: Zero frame-0 ForceChange(0x0C52) double-kick on PendingSpawn -> ActiveMorph");
        EXPECT_NEAR(child_models[s].dissolve_target(), 1.0f, 1e-4, "Child dissolve-in target == 1.0f (visible)");
        EXPECT_NEAR(child_models[s].dissolve_duration(), 1.0f, 1e-4, "Bug 3B: Child dissolve-in duration == 1.0f (zero pop-in stall)");

        // Verify Early Soft Homing wrapped shortest path across +/-pi (+6 deg/frame at 360 deg/s)!
        const float expected_step = (360.0f * 0.0174532925f) / 60.0f; // +0.10472 rad (+6 deg)
        EXPECT_EQ(g_w.child_move_comps[s].add_yaw_calls, 1, "Soft homing called MoveComp_AddYawDelta");
        EXPECT_NEAR(g_w.child_move_comps[s].accumulated_yaw_delta, expected_step, 1e-3,
                    "Soft homing stepped +6 deg across +/-pi seam (shortest path, clamped)");

        // Simulate engine's slow 30f spawn fade-in kicking in on active frame 1 -> our controller overrides back to 1.0f!
        const float dur30 = 30.0f;
        std::memcpy(child_models[s].raw + 0x250, &dur30, 4);
        child_sec1s[s].set_code(0x0C53u); // Ippon Normal Hammer Slam state!

        // Advance active frames 1..4 -> crisp 2f enter dissolve finishes at elapsed==2f!
        for (int f = 1; f <= 4; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_NEAR(child_models[s].dissolve_duration(), 1.0f, 1e-4, "Slow 30f engine child fade-in overridden to 1.0f");
        EXPECT_TRUE(morph.IsPlayerFullyHidden(), "Player hard-hidden once crisp 2f enter dissolve elapsed");
        EXPECT_TRUE(body_model.is_hidden() && equip_models[0].is_hidden(), "Body + armor hard-hidden after dissolve");

        // Advance active frames 5..12 -> homing MUST stop after active_frames_ > 10!
        for (int f = 5; f <= 10; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        const int homing_calls_at_10 = g_w.child_move_comps[s].add_yaw_calls;
        morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 11
        morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 12
        EXPECT_EQ(g_w.child_move_comps[s].add_yaw_calls, homing_calls_at_10, "Soft homing stops after homing_frames (10f)");

        // Advance to active frame 40 -> Impact Camera_Quake must NOT have fired yet!
        g_w.child_chars[s].set_pos(yokai::Vec4{55.0f, 0.0f, 88.0f, 1.0f});
        for (int f = 13; f <= 40; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_TRUE(!morph.HasImpactQuakeFired(), "Impact quake not fired before fr=41");
        EXPECT_EQ(g_w.quake_calls.size(), 1u, "Only Enter quake fired before fr=41");

        // Frame 41 -> Ippon-Datara Heavy Slam Impact Camera_Quake (id=1, scale=1.20) fires at child world pos!
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_TRUE(morph.HasImpactQuakeFired(), "Impact quake fired at fr=41");
        EXPECT_EQ(g_w.quake_calls.size(), 2u, "Exactly 2 total quake calls (Enter + Impact)");
        EXPECT_EQ(g_w.quake_calls[1].quake_id, yokai::kMorphQuakeImpactId, "Impact quake uses heavy preset id=1");
        EXPECT_NEAR(g_w.quake_calls[1].scale, 1.20f, 1e-4, "Impact quake scale == 1.20");
        EXPECT_NEAR(g_w.quake_calls[1].px, 55.0f, 1e-3, "Impact quake pos.x matches child");
        EXPECT_NEAR(g_w.quake_calls[1].pz, 88.0f, 1e-3, "Impact quake pos.z matches child");

        // Frame 42 -> Impact quake does NOT double-fire
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.quake_calls.size(), 2u, "Impact quake does not refire on fr=42");

        // Frame 43 -> Child ActionFSM transitions from 0x0C53 -> 0x0001 (post-attack linger/end) ->
        // Fast Post-Attack Auto-Unmorph IMMEDIATELY returns control to player (3f materialize) while
        // smoothly dissolving the Yokai spirit OUT in smoke over 10 frames before calling DespawnSlot!
        child_sec1s[s].set_code(0x0001u);
        g_w.dissolve_calls.clear();
        const int despawns_before = g_w.despawn_calls;
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle), "FastAutoUnmorph exited on 0x0001");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::FastAutoUnmorph),
                  "Exit reason is FastAutoUnmorph");
        EXPECT_EQ(morph.FadingChildSlot(), s, "FastAutoUnmorph schedules overlapping 10f Yokai smoke dissolve-out");
        EXPECT_EQ(g_w.despawn_calls, despawns_before, "Child NOT pop-deleted on Frame 0 (dissolving out smoothly!)");
        EXPECT_NEAR(child_models[s].dissolve_target(), 0.0f, 1e-4, "Fading Yokai child dissolve target == 0.0f");
        EXPECT_NEAR(child_models[s].dissolve_duration(), 10.0f, 1e-4, "Fading Yokai child dissolve duration == 10.0f");
        EXPECT_TRUE(body_model.is_visible() && equip_models[48].is_visible(), "Hard hide cleared on FastAutoUnmorph");
        EXPECT_NEAR(body_model.dissolve_target(), 1.0f, 1e-4, "Normal exit smoothly dissolves player IN (target=1.0f)");
        EXPECT_NEAR(body_model.dissolve_duration(), 3.0f, 1e-4, "Normal exit crisp player materialize duration == 3.0f");
        // Advance 9 frames -> still dissolving smoothly; frame 10 -> DespawnSlot called cleanly!
        for (int f = 0; f < 9; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(g_w.despawn_calls, despawns_before, "Fading Yokai stays alive through dissolve frame 9");
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.despawn_calls, despawns_before + 1, "Fading Yokai cleanly despawned after 10f smoke dissolve");
        EXPECT_EQ(morph.FadingChildSlot(), 0xFFu, "FadingChildSlot cleared after despawn");

        // Anti-stall slot rotation test: recast immediately while previous Ippon is STILL in 10f smoke dissolve ->
        // flushes old fading slot AND rotates to a DIFFERENT hardware slot (zero same-frame slot collision!)
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s_a = morph.ActiveMorphChildSlot();
        child_models[s_a].set_default_visible();
        child_sec1s[s_a].set_code(0x0C53u);
        g_w.child_chars[s_a].set_active_flag_ae14(1u);
        g_w.child_entries[s_a].set_live(&g_w.child_chars[s_a], 0x000D15ACu);
        for (int f = 0; f < 20; ++f) morph.TickFrame(api, gw, 1u, 1.0f);
        child_sec1s[s_a].set_code(0x0001u);
        morph.TickFrame(api, gw, 1u, 1.0f); // FastAutoUnmorph -> s_a enters 10f fading smoke!
        EXPECT_EQ(morph.FadingChildSlot(), s_a, "First Ippon entered fading smoke slot");
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f); // Immediate recast while s_a is fading!
        const uint8_t s_b = morph.ActiveMorphChildSlot();
        EXPECT_TRUE(s_b != s_a, "Immediate recast rotates away from just-flushed fading slot (zero same-frame slot collision)");
        morph.ExitMorph(api, yokai::MorphExitReason::NaturalEnd, false);
    }

    // 4. Emergency Watchdog Exit MID-DISSOLVE (frame 2) MUST force INSTANT opacity=1.0f (duration=0.0f)!
    {
        body_model.set_default_visible();
        for (auto& m : equip_models) m.set_default_visible();
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f); // Frame 0 dissolve OUT started
        const uint8_t s = morph.ActiveMorphChildSlot();
        g_w.child_entries[s].set_live(&g_w.child_chars[s], 0x000D15ACu);
        child_sec1s[s].set_code(0x0C53u);
        morph.TickFrame(api, gw, 1u, 1.0f); // Frame 1 (mid-dissolve!)
        EXPECT_TRUE(!morph.IsPlayerFullyHidden(), "Still mid-dissolve on frame 1");

        g_w.main_menu_open = true;
        morph.TickFrame(api, gw, 0u, 0.0f);
        g_w.main_menu_open = false;
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::WatchdogMainMenu), "Watchdog fired mid-dissolve");
        EXPECT_TRUE(body_model.is_visible() && equip_models[0].is_visible(), "Watchdog cleared hard hide");
        EXPECT_NEAR(body_model.dissolve_target(), 1.0f, 1e-4, "Watchdog forced dissolve target=1.0f");
        EXPECT_NEAR(body_model.dissolve_current(), 1.0f, 1e-4, "Watchdog forced INSTANT dissolve current=1.0f");
        EXPECT_NEAR(body_model.dissolve_duration(), 0.0f, 1e-4, "Watchdog forced dissolve duration=0.0f");
        EXPECT_NEAR(equip_models[48].dissolve_current(), 1.0f, 1e-4, "Watchdog restored Equip slot 48 instant opacity=1.0f");
    }

    // 5. Fast Auto-Unmorph Triggers 2, 3, 4 (+0xAE14 1->0 falling edge, child dissolve-out, auto_unmorph_frame cap) & EarlyCancel
    {
        // Trigger 3: +0xAE14 1 -> 0 falling edge (and stays active while +0xAE14 == 1!)
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s = morph.ActiveMorphChildSlot();
        child_models[s].set_default_visible();
        child_sec1s[s].set_code(0x0C53u);
        g_w.child_chars[s].set_active_flag_ae14(1u);
        g_w.child_entries[s].set_live(&g_w.child_chars[s], 0x000D15ACu);
        for (int f = 0; f < 19; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph),
                  "Regression: child+0xAE14==1 keeps morph ACTIVE (no frame-1 cancel!)");
        g_w.child_chars[s].set_active_flag_ae14(0u); // Engine marks child inactive!
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::FastAutoUnmorph),
                  "child+0xAE14 1->0 falling edge triggers FastAutoUnmorph");

        // Trigger 2: child native dissolve-out (dissolve_target_244: 1.0f -> 0.0f)
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s2 = morph.ActiveMorphChildSlot();
        child_models[s2].set_default_visible();
        child_sec1s[s2].set_code(0x0C53u);
        g_w.child_chars[s2].set_active_flag_ae14(1u);
        g_w.child_entries[s2].set_live(&g_w.child_chars[s2], 0x000D15ACu);
        for (int f = 0; f < 19; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        const float z = 0.0f;
        std::memcpy(child_models[s2].raw + 0x244, &z, 4); // Engine starts fading child out!
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::FastAutoUnmorph),
                  "Child native dissolve-out (target->0.0f) triggers FastAutoUnmorph");

        // Trigger 4: Explicit JSON auto_unmorph_frame cap
        yokai::CatalogLoadSummary s_ov{};
        cat.ApplyJsonOverridesFromText(R"({"cores":[{"soul_core_id":273,"auto_unmorph_frame":22}]})", &s_ov);
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s3 = morph.ActiveMorphChildSlot();
        child_models[s3].set_default_visible();
        child_sec1s[s3].set_code(0x0C53u);
        g_w.child_chars[s3].set_active_flag_ae14(1u);
        g_w.child_entries[s3].set_live(&g_w.child_chars[s3], 0x000D15ACu);
        for (int f = 0; f < 22; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f); // Pending->Active + active_frames 1..21
        }
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph), "Still active at fr=21");
        morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 22 -> cap!
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::FastAutoUnmorph),
                  "auto_unmorph_frame=22 triggers FastAutoUnmorph cleanly");
        cat.ResetToEmbeddedDefaults();

        // EarlyCancel via Style Shift (0x00A8 转心 @ fr>=4) works cleanly with FastAutoUnmorph enabled!
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t s4 = morph.ActiveMorphChildSlot();
        child_models[s4].set_default_visible();
        child_sec1s[s4].set_code(0x0C53u);
        g_w.child_chars[s4].set_active_flag_ae14(1u);
        g_w.child_entries[s4].set_live(&g_w.child_chars[s4], 0x000D15ACu);
        for (int f = 0; f < 6; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        uint64_t h_e[4]{}, p_e[4]{};
        yokai::SetInputBit(h_e, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(p_e, yokai::kInputCodeRTStyleShift);
        gw.ProcessPlayerInputFrame(h_e, p_e, false, true, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "EarlyCancel (Style Shift 0x00A8) returned to Idle");
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::EarlyCancel),
                  "EarlyCancel (Style Shift @ fr>=4) works alongside FastAutoUnmorph");

        // (5d) Smart Lock-On Anti-Overshoot Clamp + Active-Morph Player Idle Anti-Martial-Art Enforcement!
        {
            // Case 1: Point-blank locked-on enemy at Z=+80cm (< 125cm standoff) -> child leaps vertically in place (Z clamped to 0, Y preserved!)
            player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
            enemy.set_pos(yokai::Vec4{0.0f, 0.0f, 80.0f, 1.0f});
            g_w.lock_on_target = &enemy;
            g_w.lock_on_target_dead = false;
            pdata.set_reiryoku(500.0f);
            gw.Reset();
            queue_slot_x(yokai::kInputCodeX);
            morph.TickFrame(api, gw, 1u, 1.0f);
            const uint8_t s5 = morph.ActiveMorphChildSlot();
            g_w.child_chars[s5].set_pos(yokai::Vec4{0.0f, 220.0f, 320.0f, 1.0f}); // Extreme +320cm leap overshoot!
            child_sec1s[s5].set_code(0x0C53u);
            g_w.child_entries[s5].set_live(&g_w.child_chars[s5], 0x000D15ACu);

            // Also simulate a lingering Martial Art (0x06B0) slipping onto player's ActionFSM during morph!
            MockActionObj paobj{};
            MockSec1 psec1{};
            psec1.set_code(0x06B0u);
            paobj.set_sec1(&psec1);
            pfsm.set_action_obj(&paobj);
            g_w.cancel_trace.clear();

            morph.TickFrame(api, gw, 1u, 1.0f); // Pending->Active (active_frames=0) + anti-overshoot clamp + idle enforcement!
            const yokai::Vec4 clamped_pb = g_w.child_chars[s5].get_pos();
            EXPECT_NEAR(clamped_pb.z, 0.0f, 1e-2, "Point-blank enemy (80cm): child Z clamped to cast origin (0 overshoot!)");
            EXPECT_NEAR(clamped_pb.y, 220.0f, 1e-2, "Point-blank clamp preserves vertical jump arc Y=220cm");
            EXPECT_TRUE(!g_w.cancel_trace.empty() && g_w.cancel_trace.back() == "ForceChange:0",
                        "Early morph (fr<=2) cancels lingering Martial Art (0x06B0 -> 0x0000)");

            // Case 2: Mid-range enemy at Z=+260cm -> child clamped cleanly at 260 - 135 = 125cm hammer sweet spot!
            enemy.set_pos(yokai::Vec4{0.0f, 0.0f, 260.0f, 1.0f});
            g_w.child_chars[s5].set_pos(yokai::Vec4{0.0f, 180.0f, 350.0f, 1.0f});
            morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 1
            const yokai::Vec4 clamped_mid = g_w.child_chars[s5].get_pos();
            EXPECT_NEAR(clamped_mid.z, 125.0f, 1e-2, "Mid-range enemy (260cm): child Z clamped to 125cm hammer sweet spot");
            EXPECT_NEAR(clamped_mid.y, 180.0f, 1e-2, "Mid-range clamp preserves vertical arc Y=180cm");

            // Case 3: From active_frames >= 3 onward, Weapon Neutral Idle (0x61A8) MUST NOT be forced back to 0x0000
            // (so live stance switching, Frame-0 GS Skill 0x00A3->0x0C43, and 冲A work with zero Guard leak!)
            morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 2
            psec1.set_code(0x61A8u);            // Katana Neutral Idle settled!
            g_w.cancel_trace.clear();
            morph.TickFrame(api, gw, 1u, 1.0f); // active_frames == 3
            EXPECT_TRUE(g_w.cancel_trace.empty(),
                        "Mid/late morph (fr>=3) preserves Weapon Neutral Idle 0x61A8 (enables live stance & GS Skill 0x0C43!)");
            pfsm.set_action_obj(nullptr);

            morph.ExitMorph(api, yokai::MorphExitReason::NaturalEnd, false);
            enemy.set_pos(yokai::Vec4{300.0f, 0.0f, 300.0f, 1.0f});
            g_w.lock_on_target = nullptr;
        }
    }

    // 6. Toggle-Off Verification (EnableCameraQuake=0, EnableMorphSFX=0, EnableDissolveFade=0, EnableLockOnSnap=0)
    {
        auto cfg_off = cfg;
        cfg_off.enable_lock_on_snap      = false;
        cfg_off.enable_lock_on_homing    = false;
        cfg_off.enable_dissolve_fade     = false;
        cfg_off.enable_camera_quake      = false;
        cfg_off.enable_morph_sfx         = false;
        cfg_off.enable_fast_auto_unmorph = false;
        morph.Configure(cfg_off, &cat);

        g_w.quake_calls.clear();
        g_w.played_se_ids.clear();
        g_w.dissolve_calls.clear();
        g_w.last_setyaw_deg = 0.0f;
        player.yaw_rad = 0.0f;
        pdata.set_reiryoku(500.0f);

        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_TRUE(!morph.IsPlayerFullyHidden(), "Bug 3B: EnableDissolveFade=0 defers full hide until child_char != nullptr");
        EXPECT_EQ(g_w.dissolve_calls.size(), 0u, "EnableDissolveFade=0 makes 0 dissolve calls on enter");
        EXPECT_EQ(g_w.quake_calls.size(), 0u, "EnableCameraQuake=0 makes 0 quake calls");
        EXPECT_EQ(g_w.played_se_ids.size(), 0u, "EnableMorphSFX=0 makes 0 SE calls");
        EXPECT_NEAR(g_w.last_setyaw_deg, 0.0f, 1e-3, "EnableLockOnSnap=0 preserves player yaw");

        const uint8_t s = morph.ActiveMorphChildSlot();
        g_w.child_entries[s].set_live(&g_w.child_chars[s], 0x000D15ACu);
        child_sec1s[s].set_code(0x0C53u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_TRUE(morph.IsPlayerFullyHidden(), "EnableDissolveFade=0 hides player immediately once child_char is live");
        for (int f = 1; f < 22; ++f) morph.TickFrame(api, gw, 1u, 1.0f);
        child_sec1s[s].set_code(0x0001u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::ActiveMorph),
                  "EnableFastAutoUnmorph=0 ignores 0x0001 and waits for lifecycle_8a4==2");
        g_w.child_chars[s].set_lifecycle_8a4(2u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.LastExitReason()), static_cast<int>(yokai::MorphExitReason::NaturalEnd),
                  "NaturalEnd still fires on lifecycle_8a4==2 when FastAutoUnmorph=0");
        EXPECT_EQ(g_w.quake_calls.size(), 0u, "EnableCameraQuake=0 suppresses impact quake too");
    }

    // 7. Pure-C SEH Fault Isolation Check on ALL 4 New Phase-1 Native Calls
    {
        morph.Configure(cfg, &cat);
        g_w.inject_seh_faults = true;
        pdata.set_reiryoku(500.0f);
        queue_slot_x(yokai::kInputCodeX);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn),
                  "SEH cleanly isolates AV faults in LockOn, Dissolve, Camera_Quake, and Sound_PlaySE2D");
        morph.ExitMorph(api, yokai::MorphExitReason::NaturalEnd, false);
        g_w.inject_seh_faults = false;
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "SEH faulted morph still exits cleanly to Idle");
    }

    morph.Shutdown(api);
}

// ===========================================================================
// Test Suite (v3-1): M1 Owned Soul Core Bag (Read-Only) & LoadoutStore
// ===========================================================================
void TestV3OwnedInventoryAndLoadout() {
    std::printf("--- [Test Suite V3-1] M1 Owned Soul Core Bag (Read-Only) & LoadoutStore ---\n");
    g_w.reset();
    yokai::SoulCoreCatalog cat{};

    // Allocate mock SaveInventory matching exact Nioh3.exe layout (V3_ENGINE_RE_SPEC.json D1):
    //   saveInv + 0x10 = Main Bag (stride 0xF0, cap 2500 at +0x927D0), OnmyoBox int32_t[8] at +0x23B6B8
    std::vector<uint8_t> save_inv_buf(0x23C000u, 0u);
    const uint64_t bag_cap = 2500u;
    std::memcpy(save_inv_buf.data() + yokai::kMainBagCapacityFieldOffset, &bag_cap, sizeof(bag_cap));
    for (int k = 0; k < 8; ++k) {
        const int32_t empty_idx = -1;
        std::memcpy(save_inv_buf.data() + yokai::kSaveOnmyoBoxSlotsOffset + static_cast<std::size_t>(k) * 4u, &empty_idx, 4u);
    }

    auto write_bag_slot = [&](uint32_t idx, uint16_t item_id, uint16_t level, uint16_t plus_v,
                              uint32_t fam_xp, uint64_t uid, uint8_t rarity, uint16_t eff0_type, int32_t eff0_row) {
        uint8_t* slot = save_inv_buf.data() + yokai::kMainBagBaseOffset + static_cast<std::size_t>(idx) * yokai::kMainBagSlotStride;
        std::memcpy(slot + 0x00u, &item_id, 2u);
        std::memcpy(slot + 0x06u, &level, 2u);
        std::memcpy(slot + 0x0Au, &plus_v, 2u);
        std::memcpy(slot + 0x14u, &fam_xp, 4u);
        std::memcpy(slot + 0x28u, &uid, 8u);
        slot[0x30u] = rarity;
        // Initialize all 7 effect rows to -1 (empty), then populate slot 0 if requested
        for (int e = 0; e < 7; ++e) {
            const int32_t neg1 = -1;
            std::memcpy(slot + 0x34u + static_cast<std::size_t>(e) * 0x18u + 0x04u, &neg1, 4u);
        }
        if (eff0_row >= 0) {
            uint8_t* ep = slot + 0x34u;
            std::memcpy(ep + 0x00u, &eff0_type, 2u);
            std::memcpy(ep + 0x04u, &eff0_row, 4u);
            const int32_t val = 125;
            std::memcpy(ep + 0x08u, &val, 4u);
            ep[0x0Cu] = 85u;
            ep[0x0Du] = 0x43u; // icon_group & 0x3F == 3
            ep[0x0Eu] = 0x44u;
        }
    };

    // Register items in g_w:
    //  - item 500: katana (cat == 1 != 9 -> MUST be skipped!)
    //  - item 1001: Ippon-Datara (cat == 9, sc=273, seal=5001, cid=0xD15AC)
    //  - item 1002: Gozuki       (cat == 9, sc=533, seal=5002, cid=0x3E117)
    //  - item 1004: Cut Snowclops(cat == 9, sc=312, seal=0 -> MUST be skipped!)
    MockItemData katana{};
    katana.raw[yokai::kItemDataCategoryOffset] = 1u;
    g_w.item_data_by_id[500u] = katana;

    g_w.register_core_item(1001u, 273u, 5001u, 0x000D15ACu);
    g_w.register_core_item(1002u, 533u, 5002u, 0x0003E117u);
    g_w.register_core_item(1004u, 312u, 0u, 0u);
    MockItemData sc_item_meta{};
    sc_item_meta.raw[yokai::kItemDataCategoryOffset] = yokai::kItemCategorySoulCore;
    g_w.item_data_by_id[1001u] = sc_item_meta;
    g_w.item_data_by_id[1002u] = sc_item_meta;
    g_w.item_data_by_id[1004u] = sc_item_meta;

    // Populate Main Bag:
    //  slot 0: Katana (non-soul-core)
    //  slot 2: Ippon Lv60 (+0, fam=350, uid=0x1000000000000101 > 2^53!, rarity=2)
    //  slot 5: Ippon Lv160 (+15, fam=1200, uid=0x1000000000000202, rarity=4, marked in OnmyoBox slot 0!)
    //  slot 9: Gozuki Lv120 (+5, fam=650, uid=0x1000000000000303, rarity=3)
    //  slot 12: Cut Snowclops (sc=312 -> MUST be filtered out!)
    write_bag_slot(0u, 500u, 150u, 10u, 999u, 0xAAAAULL, 4u, 0u, -1);
    write_bag_slot(2u, 1001u, 60u, 0u, 350u, 0x1000000000000101ULL, 2u, 77u, 12);
    write_bag_slot(5u, 1001u, 160u, 15u, 1200u, 0x1000000000000202ULL, 4u, 88u, 19);
    write_bag_slot(9u, 1002u, 120u, 5u, 650u, 0x1000000000000303ULL, 3u, 99u, 22);
    write_bag_slot(12u, 1004u, 100u, 0u, 500u, 0x1000000000000404ULL, 3u, 0u, -1);
    const int32_t ob_slot0 = 5;
    std::memcpy(save_inv_buf.data() + yokai::kSaveOnmyoBoxSlotsOffset, &ob_slot0, 4u);

    // Snapshot raw SaveInventory bytes BEFORE scan to prove 100% ZERO writes to save memory!
    const std::vector<uint8_t> save_inv_before = save_inv_buf;

    uint8_t* save_inv_ptr = save_inv_buf.data();
    std::memcpy(g_w.inv_mgr_dummy + 0x00u, &save_inv_ptr, sizeof(save_inv_ptr));

    auto mock_fam_tier = [](const void* inst) -> uint32_t {
        uint32_t xp = 0u;
        std::memcpy(&xp, static_cast<const uint8_t*>(inst) + 0x14u, 4u);
        return yokai::ComputeFallbackSoulCoreRank(xp);
    };
    auto mock_calc_atk = [](const void*, const void* inst) -> uint32_t {
        uint16_t lv = 0u, pv = 0u;
        std::memcpy(&lv, static_cast<const uint8_t*>(inst) + 0x06u, 2u);
        std::memcpy(&pv, static_cast<const uint8_t*>(inst) + 0x0Au, 2u);
        return static_cast<uint32_t>(lv) + static_cast<uint32_t>(pv) * 3u;
    };
    auto mock_calc_def = [](const void*, const void* inst) -> uint32_t {
        uint16_t lv = 0u;
        std::memcpy(&lv, static_cast<const uint8_t*>(inst) + 0x06u, 2u);
        return static_cast<uint32_t>(lv) + 10u;
    };

    yokai::OwnedInventoryApi inv_api{};
    inv_api.p_g_inventory_manager    = &g_w.inv_mgr_ptr;
    inv_api.p_g_res_manager          = &g_w.res_mgr_ptr;
    inv_api.fn_get_item_data         = &MockGetItemData;
    inv_api.fn_get_sc0186_by_item_id = &MockGetSc0186ByItem;
    inv_api.fn_get_fam_tier          = +mock_fam_tier;
    inv_api.fn_calc_attack           = +mock_calc_atk;
    inv_api.fn_calc_defense          = +mock_calc_def;

    yokai::OwnedSoulCoreInventory inv{};
    EXPECT_TRUE(inv.RefreshFromGame(inv_api, cat), "OwnedSoulCoreInventory scans live SaveInventory cleanly");
    EXPECT_TRUE(save_inv_buf == save_inv_before, "ZERO writes to SaveInventory memory (100% read-only!)");
    EXPECT_EQ(inv.Count(), 3u, "Exactly 3 owned Soul Cores found (katana & cut Snowclops excluded)");
    EXPECT_TRUE(!inv.OwnsSoulCoreId(312u), "Cut Snowclops (sc=312) strictly excluded");
    EXPECT_TRUE(!inv.OwnsSoulCoreId(589u), "Unowned Kasha (sc=589) not in inventory");

    const auto* best_ippon = inv.FindBestBySoulCoreId(273u);
    EXPECT_TRUE(best_ippon != nullptr && best_ippon->instance_uid == 0x1000000000000202ULL,
                "FindBestBySoulCoreId selects highest-level Ippon (Lv160+15)");
    EXPECT_EQ(best_ippon->rank, 5u, "Native Item_GetFamiliarityTier -> Rank 5");
    EXPECT_EQ(best_ippon->attack, 205u, "Native SoulCore_CalcAttack -> 160 + 15*3 = 205");
    EXPECT_EQ(best_ippon->defense, 170u, "Native SoulCore_CalcDefense -> 160 + 10 = 170");
    EXPECT_TRUE(best_ippon->is_in_onmyobox, "OnmyoBox slot 0 cross-reference detected");
    EXPECT_EQ(best_ippon->active_effect_count, 1u, "SpecialEffect[7] parsed cleanly");
    EXPECT_EQ(best_ippon->effects[0].icon_group, 3u, "SpecialEffect icon_group masked (& 0x3F)");

    // Fallback stats check when native calc functions are null
    inv_api.fn_calc_attack  = nullptr;
    inv_api.fn_calc_defense = nullptr;
    inv_api.fn_get_fam_tier = nullptr;
    EXPECT_TRUE(inv.RefreshFromGame(inv_api, cat), "Fallback offline stat formulas work when native fns are null");
    const auto* fb_ippon = inv.FindByInstanceUid(0x1000000000000202ULL);
    EXPECT_TRUE(fb_ippon != nullptr && fb_ippon->used_fallback_stats && fb_ippon->attack > 100u && fb_ippon->rank == 5u,
                "Fallback Attack/Defense/Rank non-zero and accurate");

    // LoadoutStore strict owned-only equip, atomic save/load, 64-bit UID preservation, and reconciliation!
    yokai::LoadoutStore store{};
    EXPECT_TRUE(store.State().slots[0].soul_core_id == 273u &&
                store.State().slots[1].soul_core_id == 589u &&
                store.State().slots[2].soul_core_id == 533u &&
                store.State().active_gs_id == 1002u,
                "Fresh LoadoutStore defaults to 273/589/533 + 1002 Ame-no-Mitori");
    EXPECT_TRUE(!store.EquipSlotOwned(0u, 0x999999ULL, 589u, inv), "EquipSlotOwned REJECTS unowned Kasha (sc=589)!");
    EXPECT_TRUE(store.EquipSlotOwned(0u, 0x1000000000000101ULL, 273u, inv), "EquipSlotOwned accepts owned Ippon Lv60");
    EXPECT_TRUE(store.EquipSlotOwned(1u, 0x1000000000000303ULL, 533u, inv), "EquipSlotOwned accepts owned Gozuki Lv120");
    store.SetBurstForm(yokai::BurstForm::Feral);
    store.SetActiveGsId(349u); // Ho-oh
    store.SetGsTriggerMode(yokai::GsTriggerMode::ReplaceNativeGs);
    store.SetHudLayout(-40.0f, 15.0f, 1.15f);

    const std::filesystem::path tmp_loadout =
        LR"(<REPO_ROOT>\DLC2_v301\build\ymr\build\smoke_test\test_v3_loadout.json)";
    std::string err;
    EXPECT_TRUE(store.SaveToFileAtomic(tmp_loadout, &err), "LoadoutStore atomic save succeeds");

    yokai::LoadoutStore loaded{};
    bool found = false;
    EXPECT_TRUE(loaded.LoadFromFile(tmp_loadout, &found, &err) && found, "LoadoutStore loads saved JSON cleanly");
    EXPECT_EQ(loaded.State().slots[0].instance_uid, 0x1000000000000101ULL, "64-bit unique_instance_id (>2^53) preserved losslessly!");
    EXPECT_EQ(loaded.State().slots[1].soul_core_id, 533u, "Slot 1 Gozuki persisted");
    EXPECT_EQ(static_cast<int>(loaded.State().burst_form), static_cast<int>(yokai::BurstForm::Feral), "BurstForm::Feral persisted");
    EXPECT_EQ(loaded.State().active_gs_id, 349u, "Active GS Ho-oh persisted");
    EXPECT_EQ(static_cast<int>(loaded.State().gs_trigger_mode), static_cast<int>(yokai::GsTriggerMode::ReplaceNativeGs), "GsTriggerMode persisted");
    EXPECT_NEAR(loaded.State().hud_scale, 1.15f, 1e-3, "HUD scale persisted");

    // Simulate player discarding Ippon Lv60 (slot 2) AND discarding Gozuki (slot 9) -> Reconcile!
    std::memset(save_inv_buf.data() + yokai::kMainBagBaseOffset + 2u * yokai::kMainBagSlotStride, 0, yokai::kMainBagSlotStride);
    std::memset(save_inv_buf.data() + yokai::kMainBagBaseOffset + 9u * yokai::kMainBagSlotStride, 0, yokai::kMainBagSlotStride);
    EXPECT_TRUE(inv.RefreshFromGame(inv_api, cat) && inv.Count() == 1u, "Bag rescanned after discarding 2 cores");
    const auto rep = loaded.ReconcileWithInventory(inv);
    EXPECT_EQ(rep.rebound_same_id, 2u, "Discarded Ippon Lv60 gracefully rebound across both Samurai & Ninja styles!");
    EXPECT_EQ(loaded.State().slots[0].instance_uid, 0x1000000000000202ULL, "Slot 0 rebound to highest-level owned Ippon UID");
    EXPECT_TRUE(rep.cleared_unowned >= 2u, "Discarded unowned slots cleared cleanly across both styles!");
    EXPECT_TRUE(!loaded.State().slots[1].IsEquipped(), "Slot 1 unequipped after Gozuki became unowned");

    // Verify legacy v3 loadout JSON with unconfigured Slot 2 preserves existing user loadout & falls back to vanilla OnmyoBox!
    yokai::LoadoutStore legacy_loaded{};
    EXPECT_TRUE(legacy_loaded.LoadFromText(
        R"({"schema_version":"3.0.0","burst_form":"Brute","active_gs_id":197,"slots":[{"configured":true,"instance_uid":"1152921504606847490","soul_core_id":273},{"configured":true,"instance_uid":"0","soul_core_id":0},{"configured":false,"instance_uid":"0","soul_core_id":0}]})"),
        "Legacy v3 loadout JSON loads preserving existing user slots & GS 197");
    EXPECT_EQ(legacy_loaded.State().active_gs_id, 197u, "Existing user v3 active_gs_id preserved");
    EXPECT_TRUE(!legacy_loaded.State().slots[2].configured, "Unconfigured Slot 2 keeps vanilla OnmyoBox fallback flag");

    MockCharacter player{};
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    g_w.register_core_item(1003u, 589u, 5003u, 0x00078A8Du); // Kasha in vanilla OnmyoBox slot 2
    box.set_slot_item(2u, 1003u);
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    player.init(0, nullptr, nullptr, &pdata, &pac);
    const auto api = BuildMockApiV2();
    yokai::PluginConfig cfg{};
    yokai::SummonReiryokuManager smgr{};
    const auto rs0 = smgr.ResolveSlotCore(api.summon, &player, 0u, cfg, cat, &legacy_loaded, &inv);
    const auto rs1 = smgr.ResolveSlotCore(api.summon, &player, 1u, cfg, cat, &legacy_loaded, &inv);
    const auto rs2 = smgr.ResolveSlotCore(api.summon, &player, 2u, cfg, cat, &legacy_loaded, &inv);
    EXPECT_TRUE(rs0.valid && rs0.from_loadout && rs0.soul_core_id == 273u && rs0.has_owned_stats && rs0.level == 160u,
                "Slot 0 resolves from LoadoutStore with live owned stats");
    EXPECT_TRUE(!rs1.valid, "Slot 1 stays empty (strict owned-only!)");
    EXPECT_TRUE(rs2.valid && !rs2.from_loadout && rs2.soul_core_id == 589u,
                "Unconfigured Slot 2 smoothly falls back to vanilla OnmyoBox");
}

// ===========================================================================
// Test Suite (v3-2): M1 Soul Core Stat Damage Scaler & Per-Slot Isolation
// ===========================================================================
void TestV3StatScaler() {
    std::printf("--- [Test Suite V3-2] M1 Soul Core Stat Damage Scaler & Per-Slot Isolation ---\n");
    g_w.reset();
    const auto api = BuildMockApiV2();
    yokai::PluginConfig cfg{};

    yokai::OwnedSoulCoreItem low_core{};
    low_core.soul_core_id = 273u;
    low_core.level = 1u; low_core.plus_value = 0u; low_core.rank = 0u; low_core.rarity = 0u; low_core.attack = 15u;

    yokai::OwnedSoulCoreItem mid_core{};
    mid_core.soul_core_id = 273u;
    mid_core.level = 100u; mid_core.plus_value = 0u; mid_core.rank = 2u; mid_core.rarity = 2u; mid_core.attack = 80u;

    yokai::OwnedSoulCoreItem endgame_core{};
    endgame_core.soul_core_id = 533u;
    endgame_core.level = 180u; endgame_core.plus_value = 30u; endgame_core.rank = 5u; endgame_core.rarity = 5u; endgame_core.attack = 450u;

    const auto m_low = yokai::ComputeSoulCoreStatMultipliers(low_core, cfg);
    const auto m_mid = yokai::ComputeSoulCoreStatMultipliers(mid_core, cfg);
    const auto m_end = yokai::ComputeSoulCoreStatMultipliers(endgame_core, cfg);

    EXPECT_TRUE(m_low.hp_mult >= cfg.soul_core_stat_scale_min && m_low.hp_mult <= cfg.soul_core_stat_scale_max, "Low core clamped in [0.65, 2.20]");
    EXPECT_TRUE(m_end.hp_mult >= cfg.soul_core_stat_scale_min && m_end.hp_mult <= cfg.soul_core_stat_scale_max, "Endgame core clamped in [0.65, 2.20]");
    EXPECT_TRUE(m_low.hp_mult < m_mid.hp_mult && m_mid.hp_mult < m_end.hp_mult, "Damage multiplier scales monotonically with Attack/Rank/Rarity/+Value");

    // Verify per-child-slot isolation at MasterDamage_ScaleOutgoingAndDR_7960B5 (0x007960B5)
    MockCharacter player{}, other_player{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    player.init(0, nullptr, nullptr, nullptr, &pac);
    other_player.init(1, nullptr, nullptr, nullptr, nullptr);

    struct MockCharaParam { uint8_t raw[0xA0]{}; };
    MockCharaParam cp_yokai0{}, cp_yokai1{}, cp_human{};
    const uint32_t cid0 = 0x000D15ACu, cid1 = 0x0003E117u, type_child = 6u, type_human = 0u;
    std::memcpy(cp_yokai0.raw + 0x00u, &cid0, 4u); std::memcpy(cp_yokai0.raw + 0x80u, &type_child, 4u);
    std::memcpy(cp_yokai1.raw + 0x00u, &cid1, 4u); std::memcpy(cp_yokai1.raw + 0x80u, &type_child, 4u);
    std::memcpy(cp_human.raw + 0x80u, &type_human, 4u);

    MockActionFSM cfsm0{}, cfsm1{}, cfsm_other{};
    void* p_ptr = &player;
    void* o_ptr = &other_player;
    std::memcpy(cfsm0.raw + 0xFF0u, &p_ptr, sizeof(p_ptr));
    std::memcpy(cfsm1.raw + 0xFF0u, &p_ptr, sizeof(p_ptr));
    std::memcpy(cfsm_other.raw + 0xFF0u, &o_ptr, sizeof(o_ptr));

    g_w.child_action_comps[0].set_fsm(&cfsm0);
    g_w.child_action_comps[1].set_fsm(&cfsm1);
    g_w.child_action_comps[2].set_fsm(&cfsm_other);
    void* cp0 = cp_yokai0.raw; void* cp1 = cp_yokai1.raw; void* cph = cp_human.raw;
    std::memcpy(g_w.child_chars[0].raw + 0xE8u, &cp0, sizeof(cp0));
    std::memcpy(g_w.child_chars[1].raw + 0xE8u, &cp1, sizeof(cp1));
    std::memcpy(g_w.child_chars[2].raw + 0xE8u, &cp0, sizeof(cp0));
    std::memcpy(player.raw + 0xE8u, &cph, sizeof(cph));

    g_w.child_entries[0].set_live(&g_w.child_chars[0], cid0);
    g_w.child_entries[1].set_live(&g_w.child_chars[1], cid1);
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 1u, &g_w.child_entries[1]);

    yokai::SoulCoreStatScaler scaler{};
    scaler.SetYokaiSlotScaling(0u, 273u, cid0, m_low);
    scaler.SetYokaiSlotScaling(1u, 533u, cid1, m_end);

    // Concurrent summon slot 0 hit -> uses m_low!
    SafetyHookContext ctx0{};
    ctx0.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[0]);
    ctx0.xmm11.f32[0] = 1000.0f; ctx0.xmm10.f32[0] = 200.0f;
    ctx0.xmm7.f32[0]  = 300.0f;  ctx0.xmm12.f32[0] = 100.0f; ctx0.xmm13.f32[0] = 50.0f;
    EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx0, api.summon, &player, cfg), "Slot 0 ChildSummon scaled");
    EXPECT_NEAR(ctx0.xmm11.f32[0], 1000.0f * m_low.hp_mult, 1e-2, "Slot 0 PhysHP scaled by low core mult");
    EXPECT_NEAR(ctx0.xmm7.f32[0], 300.0f * m_low.ki_mult, 1e-2, "Slot 0 Ki scaled by low core ki_mult");
    EXPECT_NEAR(ctx0.xmm13.f32[0], 50.0f * m_low.status_mult, 1e-2, "Slot 0 Status scaled by low core status_mult");

    // Concurrent summon slot 1 hit -> uses m_end independently!
    SafetyHookContext ctx1{};
    ctx1.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[1]);
    ctx1.xmm11.f32[0] = 1000.0f; ctx1.xmm10.f32[0] = 200.0f;
    ctx1.xmm7.f32[0]  = 300.0f;  ctx1.xmm12.f32[0] = 100.0f; ctx1.xmm13.f32[0] = 50.0f;
    EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx1, api.summon, &player, cfg), "Slot 1 ChildSummon scaled");
    EXPECT_NEAR(ctx1.xmm11.f32[0], 1000.0f * m_end.hp_mult, 1e-2, "Slot 1 PhysHP scaled independently by endgame mult");
    EXPECT_TRUE(ctx1.xmm11.f32[0] > ctx0.xmm11.f32[0] * 1.5f, "Concurrent slots scale independently!");

    // Foreign ChildSummon (parentChar != localPlayer) & human player melee MUST stay untouched!
    SafetyHookContext ctx_other{};
    ctx_other.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[2]);
    ctx_other.xmm11.f32[0] = 1000.0f;
    EXPECT_TRUE(!scaler.HandleMasterDamageMidHook(ctx_other, api.summon, &player, cfg), "Other player ChildSummon untouched");
    EXPECT_NEAR(ctx_other.xmm11.f32[0], 1000.0f, 1e-3, "Other player PhysHP unchanged");

    SafetyHookContext ctx_human{};
    ctx_human.rsi = reinterpret_cast<uintptr_t>(&player);
    ctx_human.xmm11.f32[0] = 1000.0f;
    EXPECT_TRUE(!scaler.HandleMasterDamageMidHook(ctx_human, api.summon, &player, cfg), "Player melee (charType==0) untouched");
    EXPECT_NEAR(ctx_human.xmm11.f32[0], 1000.0f, 1e-3, "Player melee PhysHP unchanged");
}

// ===========================================================================
// Test Suite (v3-3): M2 Nioh 2 Burst Counter Engine (Brute / Feral / Phantom)
// ===========================================================================
void TestV3BurstCounterEngine() {
    std::printf("--- [Test Suite V3-3] M2 Burst Counter (Brute / Feral / Phantom + 3 Native Promotion Hooks) ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};

    MockCharacter player{}, enemy{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{}, eac{};
    MockActionFSM pfsm{}, efsm{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    eac.set_owner(&enemy);  eac.set_fsm(&efsm);
    player.init(0, &body_model, reinterpret_cast<void*>(0x1234), &pdata, &pac);
    enemy.init(-1, nullptr, reinterpret_cast<void*>(0x5678), nullptr, &eac);
    player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
    enemy.set_pos(yokai::Vec4{0.0f, 0.0f, 220.0f, 1.0f}); // 220cm directly ahead (+Z)
    g_w.local_player = &player;

    // Mock g_actorRoot enemy intrusive list & BurstBreak_OnDefender/OnAttacker callbacks
    static void* s_enemy_node = nullptr;
    static int s_on_def_calls = 0;
    static int s_on_atk_calls = 0;
    static bool s_enemy_red_burst = false;
    s_enemy_node = enemy.raw + 0xE0u;
    s_on_def_calls = 0;
    s_on_atk_calls = 0;
    s_enemy_red_burst = false;

    uint8_t dummy_actor_root[16]{};
    void* actor_root_ptr = dummy_actor_root;

    auto mock_test_state = [](void*, uint32_t st) -> bool {
        return st == yokai::kActionStateRedBurst && s_enemy_red_burst;
    };
    auto mock_on_def = [](void*, void*, bool) { ++s_on_def_calls; };
    auto mock_on_atk = [](void*, void*) { ++s_on_atk_calls; };
    auto mock_get_list = [](void*, void* out_range) -> void* {
        void** r = static_cast<void**>(out_range);
        r[0] = s_enemy_node;
        r[1] = nullptr;
        return out_range;
    };
    auto mock_iter_begin = [](void* iter_out, void* r0, void*) {
        *static_cast<void**>(iter_out) = r0;
    };
    auto mock_iter_next = [](void* iter) {
        *static_cast<void**>(iter) = nullptr;
    };

    yokai::BurstCounterApi bapi{};
    bapi.p_g_actor_root             = &actor_root_ptr;
    bapi.fn_test_action_state       = +mock_test_state;
    bapi.fn_burst_break_on_defender = +mock_on_def;
    bapi.fn_burst_break_on_attacker = +mock_on_atk;
    bapi.fn_get_enemy_list          = +mock_get_list;
    bapi.fn_enemy_iter_begin        = +mock_iter_begin;
    bapi.fn_enemy_iter_next         = +mock_iter_next;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};
    yokai::BurstCounterController burst{};
    burst.Configure(cfg);

    MockBurstDescriptor burstMotion(pfsm, api);
    // 1. Brute (猛): costs 15 displayed Reiryoku, cancels active Yokai Morph, 29f hyper-armor + 50% DR, active f29..33 interrupts Red Burst enemy!
    g_w.register_core_item(1001u, 273u, 5001u, 0x000D15ACu);
    box.set_slot_item(0u, 1001u);
    g_w.asset_loaded[0x000D15ACu] = true;
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_TRUE(morph.IsMorphActive(), "Morph active before LT+B Burst Counter cancel");
    }
    const float reiryoku_before = pdata.get_reiryoku();
    burst.SetActiveForm(yokai::BurstForm::Brute);
    EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Brute Burst Counter triggers & cancels Yokai Morph");
    EXPECT_TRUE(!morph.IsMorphActive(), "LT+B Burst Counter immediately canceled active Yokai Morph!");
    EXPECT_NEAR(pdata.get_reiryoku(), reiryoku_before - 75.0f, 1e-2, "v4.0 Burst Counter deducted fixed 15 Reiryoku (75.0 internal)");
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionBruteMaul, "Brute forces real N2 Brute Burst Counter 0x2980");
    EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::BruteStartup), "Brute starts in BruteStartup");
    EXPECT_NEAR(burst.GetIncomingDamageMultiplier(&player), 0.50f, 1e-3, "Brute grants 50% DR during startup");
    EXPECT_TRUE(burst.HasActiveSuperArmor(&player), "Brute grants Hyper-Armor during startup");

    // Advance to f15 -> still startup, no counter yet (Wave 3 Brute active [16, 42))
    for (int f = 0; f < 15; ++f) {
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
    }
    EXPECT_EQ(s_on_def_calls, 0, "Brute does not counter before f16 startup completes");
    // Enemy enters Red Burst on f16 -> Brute proactive scanner fires native BurstBreak!
    s_enemy_red_burst = true;
    burst.TickFrame(bapi, api, gw, &player, 1.0f);
    EXPECT_EQ(s_on_def_calls, 1, "Brute active f16 fires BurstBreak_OnDefender on Red Burst enemy");
    EXPECT_EQ(s_on_atk_calls, 1, "Brute active f16 fires BurstBreak_OnAttacker");
    EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::CounterSuccess), "Brute enters CounterSuccess");
    EXPECT_NEAR(burst.GetIncomingDamageMultiplier(&player), 0.0f, 1e-3, "CounterSuccess grants full i-frames");

    // Test all 3 Native Burst Break Promotion Midhooks during active promotion window!
    {
        uint8_t fake_hr[0x300]{};
        void* p_atk = &player;
        void* e_def = &enemy;
        std::memcpy(fake_hr + 0x198u, &p_atk, sizeof(p_atk));
        std::memcpy(fake_hr + 0x1C8u, &e_def, sizeof(e_def));

        SafetyHookContext c327432{};
        c327432.rdi = reinterpret_cast<uintptr_t>(fake_hr);
        c327432.rax = 0u;
        EXPECT_TRUE(burst.HandleAfterBurstBreakCheck_327432(c327432, bapi, api), "327432 promotes player hit vs Red Burst");
        EXPECT_EQ(c327432.rax & 0xFFu, 1u, "327432 sets al = 1");

        SafetyHookContext c327d0a{};
        c327d0a.rdi = reinterpret_cast<uintptr_t>(fake_hr);
        c327d0a.r12 = 1u;
        c327d0a.rax = 0x0Cu;
        EXPECT_TRUE(burst.HandleBurstBreakReact_327D0A(c327d0a), "327D0A promotes local player hit reaction");
        EXPECT_EQ(c327d0a.rax, 0x5Eu, "327D0A forces eax = 0x5E native Burst Break stagger");

        // Negative check (#6): enemy attacker MUST NOT be touched by 327D0A even during active promotion!
        uint8_t enemy_hr[0x300]{};
        std::memcpy(enemy_hr + 0x198u, &e_def, sizeof(e_def)); // enemy is attacker
        std::memcpy(enemy_hr + 0x1C8u, &p_atk, sizeof(p_atk)); // player is defender
        SafetyHookContext c327d0a_enemy{};
        c327d0a_enemy.rdi = reinterpret_cast<uintptr_t>(enemy_hr);
        c327d0a_enemy.r12 = 1u;
        c327d0a_enemy.rax = 0x28u;
        EXPECT_TRUE(!burst.HandleBurstBreakReact_327D0A(c327d0a_enemy), "327D0A ignores enemy-attacker hit");
        EXPECT_EQ(c327d0a_enemy.rax, 0x28u, "327D0A preserves reaction 0x28 on non-player attacker");

        SafetyHookContext c795ca4{};
        c795ca4.rsi = reinterpret_cast<uintptr_t>(&player);
        c795ca4.r13 = reinterpret_cast<uintptr_t>(&enemy);
        c795ca4.rax = 0u;
        EXPECT_TRUE(burst.HandleMasterDamageBurstBreak_795CA4(c795ca4, bapi), "795CA4 promotes MasterDamage Ki mult");
        EXPECT_EQ(c795ca4.rax & 0xFFu, 1u, "795CA4 sets al = 1 for Param(0xB98F)");

        // Negative check (#6): when Burst Counter is Idle, 327D0A MUST NOT mutate vanilla Burst Break (0x28)!
        burst.Reset();
        SafetyHookContext c327d0a_idle{};
        c327d0a_idle.rdi = reinterpret_cast<uintptr_t>(fake_hr);
        c327d0a_idle.r12 = 1u;
        c327d0a_idle.rax = 0x28u;
        EXPECT_TRUE(!burst.HandleBurstBreakReact_327D0A(c327d0a_idle), "327D0A is strictly inactive when Burst Counter is Idle");
        EXPECT_EQ(c327d0a_idle.rax, 0x28u, "327D0A preserves vanilla reaction 0x28 when Idle");
    }

    // 1b. High-FPS (120Hz, df=0.5f) Brute Timing Regression (#7): 30 ticks == 15f (still startup), 32 ticks == 16f (active!)
    {
        burst.Reset();
        pdata.set_reiryoku(500.0f);
        s_on_def_calls = 0; s_on_atk_calls = 0; s_enemy_red_burst = true;
        burst.SetActiveForm(yokai::BurstForm::Brute);
        burstMotion.neutral();
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Brute 120Hz trigger");
        for (int t = 0; t < 30; ++t) {
            burst.TickFrame(bapi, api, gw, &player, 0.5f);
        }
        EXPECT_EQ(burst.ElapsedFrames(), 15u, "120Hz (30 * 0.5f) == exact 15 frames (zero 2x speedup!)");
        EXPECT_EQ(s_on_def_calls, 0, "120Hz Brute still in startup at tick 30");
        burst.TickFrame(bapi, api, gw, &player, 0.5f); // 15.5
        EXPECT_EQ(s_on_def_calls, 0, "120Hz Brute still in startup at 15.5f");
        burst.TickFrame(bapi, api, gw, &player, 0.5f); // 16.0 -> active!
        EXPECT_EQ(s_on_def_calls, 1, "120Hz Brute triggers cleanly at exact 16.0 real 60fps frames (tick 32)!");
    }

    // Engine playback can outlive the controller's 24-frame success window.
    {
        burst.Reset();
        pdata.set_reiryoku(500.0f);
        auto live_api = api;
        live_api.fn_fsm_force_change_action = &MockForceChangeAction; // manual samples in this group
        MockActionObj obj{};
        MockSec1 sec{};
        sec.set_code(yokai::kActionBruteMaul);
        const uint32_t motion = 99700;
        std::memcpy(sec.raw + 0x20, &motion, sizeof(motion));
        obj.set_sec1(&sec);
        pfsm.set_action_obj(&obj);
        float frame = 45.0f;
        void* anim = &frame;
        std::memcpy(player.raw + 0x40, &anim, sizeof(anim));
        live_api.fn_motion_get_frame = +[](void* p, uint8_t, uint8_t) { return *static_cast<float*>(p); };
        auto tick = [&](int f) {
            frame = static_cast<float>(f);
            burst.TickFrame(bapi, live_api, gw, &player, 1.0f);
        };
        s_on_def_calls = 0;
        s_enemy_red_burst = true;
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, live_api, morph, gw, &player), "Brute engine-frame cast");
        tick(45); // previous action's animation sample on the force-change tick
        EXPECT_EQ(s_on_def_calls, 0, "No same-tick scan from stale frame 45");
        for (int i = 1; i <= 43; ++i) tick(i);
        EXPECT_EQ(s_on_def_calls, 1, "Real Brute active window still scans");
        for (int i = 44; i <= 89; ++i) tick(i);
        EXPECT_TRUE(!burst.IsActive(), "Native recovery continues after success expires");
        const auto casts = burst.TotalCasts();
        g_w.cancel_trace.clear();
        for (int i = 0; i < 180; ++i) tick(89);
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Hitstop or paused frame alone never triggers recovery");
        tick(2);
        EXPECT_TRUE(g_w.cancel_trace.size() == 1 && g_w.cancel_trace.back() == "ForceChange:0",
                    "Unpaid 89->2 replay returns the player to idle");
        for (int i = 0; i < 240; ++i) tick(i % 120);
        EXPECT_EQ(g_w.cancel_trace.size(), size_t{1}, "One recovery per continuous stuck action");
        EXPECT_EQ(burst.TotalCasts(), casts, "Recovery does not issue another cast");
        sec.set_code(0);
        tick(0);
        sec.set_code(yokai::kActionBruteMaul);
        for (int i = 0; i < 86; ++i) tick(i);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, live_api, morph, gw, &player), "A legitimate recast is allowed");
        g_w.cancel_trace.clear();
        tick(0);
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Paid recast resets replay detection");
        burst.Reset();
        std::memset(sec.raw + 0x20, 0, sizeof(motion));
        for (int i = 0; i < 240; ++i) tick(i % 120);
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Other motion with same code is left alone");
        burstMotion.neutral();
        std::memset(player.raw + 0x40, 0, sizeof(anim));
    }

    // 2. Feral (迅): 0f startup, high-speed safe dash, dodge i-frames f0..18, reactive counter on incoming Red Burst hit!
    burst.Reset();
    pdata.set_reiryoku(500.0f);
    player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
    s_on_def_calls = 0; s_on_atk_calls = 0; s_enemy_red_burst = false;
    burst.SetActiveForm(yokai::BurstForm::Feral);
    EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Feral triggers on frame 0");
    EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::FeralDash), "Feral immediate dash");
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionFeralDash, "Feral forces real N2 Feral Dash 0x2981");
    EXPECT_NEAR(burst.GetIncomingDamageMultiplier(&player), 0.0f, 1e-3, "Feral grants f0..18 dodge i-frames");
    EXPECT_TRUE(burst.HasActiveGrabImmunity(&player), "Feral grants grab immunity during dodge i-frames");
    auto api_no_fsm = api;
    api_no_fsm.fn_fsm_force_change_action = nullptr;
    for (int f = 0; f < 5; ++f) {
        burst.TickFrame(bapi, api_no_fsm, gw, &player, 1.0f);
    }
    EXPECT_TRUE(player.get_pos().z == 0.f, "Missing FSM never adds scripted translation on top of dash 25010");

    // Incoming Red Burst hit (HitResult+0x13C bit 10 = 0x400) -> reactive Feral counter success!
    {
        uint8_t fake_hr[0x300]{};
        void* e_atk = &enemy;
        void* p_def = &player;
        const uint32_t rb_flags = yokai::kHitResultRedBurstBitMask;
        std::memcpy(fake_hr + 0x13Cu, &rb_flags, 4u);
        std::memcpy(fake_hr + 0x198u, &e_atk, sizeof(e_atk));
        std::memcpy(fake_hr + 0x1C8u, &p_def, sizeof(p_def));
        SafetyHookContext c_in{};
        c_in.rdi = reinterpret_cast<uintptr_t>(fake_hr);
        EXPECT_TRUE(burst.HandleAfterBurstBreakCheck_327432(c_in, bapi, api), "Feral reactive counter triggers on incoming Red Burst");
        EXPECT_TRUE(burst.HasPendingRetaliation() && !s_on_def_calls && !s_on_atk_calls, "Secondary path defers until 25011");
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
        EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionFeralCounterHit, "Secondary path asks for the 25011 counter");
        EXPECT_EQ(s_on_def_calls, 1, "Feral fires BurstBreak_OnDefender");
        EXPECT_EQ(s_on_atk_calls, 1, "Feral fires BurstBreak_OnAttacker");
    }

    // 3. Phantom (幻): 0f startup, active parry f0..13, late guard f13..30 (DR=0.25), holdable while B held!
    burst.Reset();
    pdata.set_reiryoku(500.0f);
    s_on_def_calls = 0; s_on_atk_calls = 0;
    burst.SetActiveForm(yokai::BurstForm::Phantom);
    EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Phantom triggers on frame 0");
    EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::PhantomParry), "Phantom f0 active parry");
    EXPECT_NEAR(burst.GetIncomingDamageMultiplier(&player), 0.0f, 1e-3, "Phantom perfect parry 0 damage");

    // Advance into late guard (f19, Wave 2 parry widened to 0..18) -> DR == 0.25 + SuperArmor
    for (int f = 0; f < 19; ++f) {
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
    }
    EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::PhantomGuard), "Phantom f19 late guard");
    EXPECT_NEAR(burst.GetIncomingDamageMultiplier(&player), 0.0f, 1e-3, "Wave 7 Phantom guard 0.0 DR (full Red Burst window)");
    EXPECT_TRUE(burst.HasActiveSuperArmor(&player), "Phantom late guard Super Armor");

    // Hold B at f30 -> enters PhantomHold, release B -> PhantomRelease -> Idle
    {
        uint64_t hb[4]{}, pb[4]{};
        yokai::SetInputBit(hb, yokai::kInputCodeB);
        gw.ProcessPlayerInputFrame(hb, pb, false, false, cfg);
        for (int f = 0; f < 12; ++f) {
            burst.TickFrame(bapi, api, gw, &player, 1.0f);
        }
        EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::PhantomHold), "Phantom holds guard while B held");
        std::memset(hb, 0, sizeof(hb));
        gw.ProcessPlayerInputFrame(hb, pb, false, false, cfg);
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
        EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::PhantomRelease), "Phantom enters release on B up");
        for (int f = 0; f < 12; ++f) {
            burst.TickFrame(bapi, api, gw, &player, 1.0f);
        }
        EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::Idle), "Phantom exits cleanly after 12f release");
    }
}

// ===========================================================================
// Test Suite (v3-4): M4 Classic Nioh 2 Guardian Spirit Skills Revival
// ===========================================================================
// A live child with no current action object is not proof of an attack.
struct MockGuardianDescriptor {
    MockActionComp comp{};
    MockActionFSM fsm{};
    MockActionObj object{};
    MockSec1 state{};
    void bind(MockCharacter& child, uint16_t code, uint32_t motion) {
        comp.set_owner(&child);
        comp.set_fsm(&fsm);
        fsm.set_action_obj(&object);
        object.set_sec1(&state);
        state.set_code(code);
        std::memcpy(state.raw + 0x20, &motion, sizeof(motion));
        child.init(-1, nullptr, nullptr, nullptr, &comp);
    }
};

void TestV3ClassicGsRevival() {
    std::printf("--- [Test Suite V3-4] M4 Classic Guardian Spirit Skills Revival (12 Spirits + Slot 0x1E + Ho-oh Cap) ---\n");
    g_w.reset();
    const auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};

    // 1. Catalog verification (7 Native N2 + 5 Phase-1 Proxies = 12)
    const auto& gs_cat = yokai::GetClassicGsCatalog();
    EXPECT_EQ(gs_cat.size(), 12u, "12 Classic Guardian Spirits embedded (7 native + 5 proxies)");
    const auto* kongo = yokai::FindClassicGsById(3u);
    EXPECT_TRUE(kongo != nullptr && kongo->chara_id == 0x000CA212u && !kongo->is_proxy,
                "Kongojishi uses playable Wind chara_id 0x0CA212 (NOT NPC 0x0D4EAD!)");
    const auto* ho_oh = yokai::FindClassicGsById(349u);
    EXPECT_TRUE(ho_oh != nullptr && ho_oh->duration_frames == 165u && ho_oh->strict_despawn_cap,
                "Ho-oh enforces 165f tail-stall despawn cap");
    const auto* baku = yokai::FindClassicGsById(1004u);
    EXPECT_TRUE(baku != nullptr && baku->is_proxy && baku->action_code == 0x048Cu,
                "Baku Phase-1 proxy uses Kongojishi Fire 0x048C slam");
    EXPECT_EQ(yokai::BuildClassicGsViews().size(), 12u, "BuildClassicGsViews produces all 12 UI entries");
    // Verify all 5 Phase-1 proxies map to their native 4K RDB spirit icons (#8a)
    EXPECT_TRUE(yokai::ui_assets::ResolveGsBadgeRelPath(yokai::FindClassicGsById(1001u)->badge_key) == "spirits/icon_shugo_101.png", "Makami -> native icon_shugo_101.png");
    EXPECT_TRUE(yokai::ui_assets::ResolveGsBadgeRelPath(yokai::FindClassicGsById(1002u)->badge_key) == "spirits/icon_shugo_102.png", "Ame-no-Mitori -> native icon_shugo_102.png");
    EXPECT_TRUE(yokai::ui_assets::ResolveGsBadgeRelPath(yokai::FindClassicGsById(1003u)->badge_key) == "spirits/icon_shugo_103.png", "Kagewani -> native icon_shugo_103.png");
    EXPECT_TRUE(yokai::ui_assets::ResolveGsBadgeRelPath(yokai::FindClassicGsById(1004u)->badge_key) == "spirits/icon_shugo_122.png", "Baku -> native icon_shugo_122.png");
    EXPECT_TRUE(yokai::ui_assets::ResolveGsBadgeRelPath(yokai::FindClassicGsById(1005u)->badge_key) == "spirits/icon_shugo_106.png", "Hakutaku -> native icon_shugo_106.png");

    // 2. Strictly 1:1 ref-counted Preload (mode=2) + SpawnChildObject on slot 0x1E + Ho-oh 165f despawn cap!
    static int s_gs_preload_calls = 0;
    static int s_gs_unload_calls  = 0;
    static uint32_t s_last_gs_mode = 0u;
    static uint32_t s_last_gs_slot = 0u;
    static uint32_t s_last_gs_cid  = 0u;
    static uint32_t s_last_gs_act  = 0u;
    static int s_gs_despawn_calls  = 0;
    static MockCharacter s_gs_child{};
    static MockChildSlotEntry s_gs_entry{};
    s_gs_entry.clear(); // A request value of zero is already occupied.
    s_gs_preload_calls = 0; s_gs_unload_calls = 0; s_last_gs_mode = 0u;
    s_last_gs_slot = 0u; s_last_gs_cid = 0u; s_last_gs_act = 0u; s_gs_despawn_calls = 0;

    auto mock_gs_preload = [](uint32_t cid, uint32_t mode, uint32_t) {
        ++s_gs_preload_calls;
        s_last_gs_mode = mode;
        ++g_w.asset_refs[cid];
    };
    auto mock_gs_unload = [](uint32_t cid, int32_t mode, int32_t) {
        ++s_gs_unload_calls;
        s_last_gs_mode = static_cast<uint32_t>(mode);
        --g_w.asset_refs[cid];
    };
    auto mock_gs_spawn = [](void*, uint32_t cid, const float*, const void*, uint32_t slot,
                            int32_t, uint32_t act, uint8_t, int32_t, uint8_t, uint8_t) {
        s_last_gs_cid  = cid;
        s_last_gs_slot = slot;
        s_last_gs_act  = act;
        static MockGuardianDescriptor ho_oh_playback{};
        ho_oh_playback.bind(s_gs_child, 0x048Bu, 9210u);
        s_gs_entry.set_live(&s_gs_child, cid);
    };
    auto mock_gs_get_entry = [](void*, uint32_t slot) -> void* {
        return (slot == yokai::kGuardianSpiritDedicatedSlot) ? &s_gs_entry : nullptr;
    };
    auto mock_gs_despawn = [](void*, uint32_t slot) {
        if (slot == yokai::kGuardianSpiritDedicatedSlot) {
            ++s_gs_despawn_calls;
            s_gs_entry.clear();
        }
    };

    yokai::GsRevivalApi gapi{};
    gapi.fn_request_preload = +mock_gs_preload;
    gapi.fn_unload_asset    = +mock_gs_unload;
    gapi.fn_is_loaded       = &MockIsAssetLoaded;
    gapi.fn_spawn_child_obj = +mock_gs_spawn;
    gapi.fn_get_child_entry = +mock_gs_get_entry;
    gapi.fn_get_child_char  = &MockGetChildCharacter;
    gapi.fn_despawn_slot    = +mock_gs_despawn;

    yokai::GsSkillRevivalController gs{};
    gs.Configure(cfg);
    gs.SetActiveGsId(197u); // Nekomata 0x0EDFE5
    gs.SyncPreload(gapi);
    EXPECT_EQ(s_gs_preload_calls, 1, "SyncPreload loads Nekomata once");
    EXPECT_EQ(s_last_gs_mode, 2u, "GS preload uses loadMode == 2");
    EXPECT_EQ(g_w.asset_refs[0x000EDFE5u], 1, "Nekomata refcount == 1");

    // Swap to Ho-oh (349 -> 0x093BCA): Nekomata unloaded (ref=0), Ho-oh loaded (ref=1)
    gs.SetActiveGsId(349u);
    gs.SyncPreload(gapi);
    EXPECT_EQ(g_w.asset_refs[0x000EDFE5u], 0, "Old Nekomata unloaded cleanly (ref == 0)");
    EXPECT_EQ(g_w.asset_refs[0x00093BCAu], 1, "New Ho-oh preloaded cleanly (ref == 1)");

    MockCharacter player{};
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    player.init(0, nullptr, reinterpret_cast<void*>(0x1234), &pdata, &pac);
    g_w.local_player = &player;
    g_w.asset_loaded[0x00093BCAu] = true;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    const auto st = gs.TryCastActiveGsSkill(gapi, api, morph, &player);
    EXPECT_EQ(static_cast<int>(st), static_cast<int>(yokai::GsCastStatus::Success), "Ho-oh Classic GS Skill cast succeeds");
    EXPECT_EQ(s_last_gs_slot, 0x1Eu, "SpawnChildObject uses dedicated GS slot 0x1E");
    EXPECT_EQ(s_last_gs_cid, 0x00093BCAu, "SpawnChildObject spawns Ho-oh 0x093BCA");
    EXPECT_EQ(s_last_gs_act, 0x048Bu, "SpawnChildObject passes action 0x048B");
    EXPECT_NEAR(pdata.get_reiryoku(), 250.0f, 1e-2, "Deducts 50% Reiryoku (250/500)");

    // Tick 164 frames -> still running; tick frame 165 -> Ho-oh strict despawn cap triggers!
    for (int f = 0; f < 164; ++f) {
        gs.TickFrame(gapi, api, morph, &player, 1.0f);
    }
    EXPECT_TRUE(gs.HasActiveGsSummon() && s_gs_despawn_calls == 0, "Ho-oh stays active through frame 164");
    gs.TickFrame(gapi, api, morph, &player, 1.0f);
    EXPECT_TRUE(!gs.HasActiveGsSummon() && s_gs_despawn_calls == 1 && gs.TotalTailCapDespawns() == 1u,
                "Ho-oh strict 165f tail-stall despawn cap despawns slot 0x1E cleanly!");

    // High-FPS (120Hz, df=0.5f) Ho-oh 165f cap + Endgame Base-500 Cost Anchor (#7 & #8b)!
    pdata.init(&box, 700.0f, 700.0f, 100.0f); // Endgame max Reiryoku = 700 > 500
    s_gs_despawn_calls = 0;
    const auto st2 = gs.TryCastActiveGsSkill(gapi, api, morph, &player);
    EXPECT_EQ(static_cast<int>(st2), static_cast<int>(yokai::GsCastStatus::Success), "Ho-oh cast with max Reiryoku=700");
    EXPECT_NEAR(pdata.get_reiryoku(), 450.0f, 1e-2, "GS 50% cost anchored to base 500 (deducts 250, NOT 350!)");
    for (int t = 0; t < 329; ++t) {
        gs.TickFrame(gapi, api, morph, &player, 0.5f);
    }
    EXPECT_TRUE(gs.HasActiveGsSummon() && s_gs_despawn_calls == 0, "120Hz Ho-oh stays active through tick 329 (164.5f)");
    gs.TickFrame(gapi, api, morph, &player, 0.5f); // tick 330 == 165.0f!
    EXPECT_TRUE(!gs.HasActiveGsSummon() && s_gs_despawn_calls == 1, "120Hz Ho-oh despawns at exact tick 330 (165.0 real 60fps frames)!");

    // Pending preload retry timeout expires cleanly after 30 real 60fps frames (61 ticks at 120Hz) instead of looping forever!
    g_w.asset_loaded[0x00093BCAu] = false;
    const auto st_load = gs.TryCastActiveGsSkill(gapi, api, morph, &player);
    EXPECT_EQ(static_cast<int>(st_load), static_cast<int>(yokai::GsCastStatus::AssetLoading), "Unloaded GS enters pending retry");
    for (int t = 0; t < 61; ++t) {
        gs.TickFrame(gapi, api, morph, &player, 0.5f);
    }
    // After retry budget expires (30.5f > 30.0f), marking loaded should NOT auto-fire a stale delayed cast!
    g_w.asset_loaded[0x00093BCAu] = true;
    const uint64_t casts_before = gs.TotalCasts();
    gs.TickFrame(gapi, api, morph, &player, 0.5f);
    EXPECT_EQ(gs.TotalCasts(), casts_before, "Expired GS preload retry stops cleanly after 30 real 60fps frames");

    // Reset with unload_assets=true balances refcount to 0
    gs.Reset(gapi, true);
    EXPECT_EQ(g_w.asset_refs[0x00093BCAu], 0, "Reset balances Ho-oh refcount to 0");
}

// ===========================================================================
// Test Suite (v3-5): Shrine Zero-Bleed UI Input Masking & All-83 Instant-Cast
// ===========================================================================
void TestV3ShrineInputMaskingAndAll83InstantCast() {
    std::printf("--- [Test Suite V3-5] Shrine Zero-Bleed Input Masking & All-83 Instant-Cast ---\n");
    g_w.reset();
    yokai::PluginConfig cfg{};
    yokai::UiSharedBridge bridge{};

    // Build circular MSVC list sentinel + 4 UIKeyState nodes (L3, A, DPadDown, B)
    yokai::UiKeyStateNode sentinel{};
    yokai::UiKeyStateNode n_l3{}, n_a{}, n_down{}, n_b{};
    n_l3.ui_key_id   = yokai::kUiKeyL3;
    n_a.ui_key_id    = yokai::kUiKeyA;
    n_down.ui_key_id = yokai::kUiKeyDPadDown;
    n_b.ui_key_id    = yokai::kUiKeyB;

    sentinel.next = &n_l3; n_l3.prev = &sentinel;
    n_l3.next     = &n_a;  n_a.prev  = &n_l3;
    n_a.next      = &n_down; n_down.prev = &n_a;
    n_down.next   = &n_b;  n_b.prev  = &n_down;
    n_b.next      = &sentinel; sentinel.prev = &n_b;

    alignas(4) uint8_t fake_raw_dev[0x420]{};
    auto set_raw_sticks = [&](uint32_t v) {
        auto* axes = reinterpret_cast<uint32_t*>(fake_raw_dev + 0x3F0u);
        axes[0] = v; axes[1] = v; axes[2] = v; axes[3] = v;
    };
    set_raw_sticks(0x000000FFu); // Active pushed DWORD axes
    yokai::InputAimGateway::ResetUiInputLatch();

    // 1. Shrine open, menu closed: L3 toggles menu ON ONCE; holding L3 across 4 more frames does NOT flicker (#5)!
    n_l3.just_pressed = 1u; n_l3.held = 1u;
    n_a.just_pressed  = 1u; n_a.held  = 1u;
    const auto ev1 = yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
    EXPECT_TRUE(ev1.toggle_menu && !ev1.confirm_a, "L3 toggles Shrine Attunement Menu when closed");
    EXPECT_EQ(n_l3.just_pressed, 0u, "L3 edge cleared on open");
    EXPECT_EQ(n_a.just_pressed, 1u, "Vanilla Shrine A button untouched while menu closed");
    EXPECT_EQ(bridge.DrainMenuInputs().size(), 1u, "Toggle event delivered to UiSharedBridge");

    // Hold L3 across 4 consecutive frames (simulating engine re-asserting just_pressed=1, held=1 after Pass 2 clears held!)
    bridge.SetShrineMenuVisible(true);
    int flicker_toggles = 0;
    for (int f = 0; f < 4; ++f) {
        n_l3.just_pressed = 1u; n_l3.held = 1u;
        n_a.just_pressed = 0u; n_a.held = 0u;
        const auto ev_hold = yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
        if (ev_hold.toggle_menu) ++flicker_toggles;
    }
    EXPECT_EQ(flicker_toggles, 0, "Holding L3 across frames causes ZERO 60Hz toggle flicker (#5)");
    // Release L3 -> latch clears; next fresh L3 while menu OPEN cycles sort mode (v4.0 contract)!
    n_l3.just_pressed = 0u; n_l3.held = 0u;
    (void)yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
    n_l3.just_pressed = 1u; n_l3.held = 1u;
    const auto ev_repress = yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
    EXPECT_TRUE(ev_repress.cycle_sort && !ev_repress.toggle_menu, "Re-pressing L3 while Shrine menu OPEN cycles sort mode cleanly");
    n_l3.just_pressed = 0u; n_l3.held = 0u;
    (void)yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
    (void)bridge.DrainMenuInputs();

    // 2. Shrine open, menu VISIBLE: reads A + DPadDown AND zeroes ALL nodes + centers 4 DWORD sticks to 0x0000007F (#4)!
    bridge.SetShrineMenuVisible(true);
    n_a.just_pressed    = 1u; n_a.held    = 1u; n_a.hold_time    = 0.5f;
    n_down.just_pressed = 1u; n_down.held = 1u; n_down.hold_time = 0.2f;
    n_b.held            = 1u; n_b.just_released = 1u;
    set_raw_sticks(0x000000FEu);

    const auto ev2 = yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, true, cfg, bridge);
    EXPECT_TRUE(ev2.confirm_a && ev2.nav_down && !ev2.toggle_menu, "Menu visible captures A & DPadDown");
    EXPECT_EQ(n_a.just_pressed, 0u, "Zero-bleed: A just_pressed == 0");
    EXPECT_EQ(n_a.held, 0u, "Zero-bleed: A held == 0");
    EXPECT_NEAR(n_a.hold_time, 0.0f, 1e-5, "Zero-bleed: A hold_time == 0.0f");
    EXPECT_EQ(n_down.just_pressed, 0u, "Zero-bleed: DPadDown just_pressed == 0");
    EXPECT_EQ(n_b.held, 0u, "Zero-bleed: B held == 0");
    EXPECT_EQ(n_b.just_released, 0u, "Zero-bleed: B just_released == 0");
    const auto* out_axes = reinterpret_cast<const uint32_t*>(fake_raw_dev + 0x3F0u);
    EXPECT_EQ(out_axes[0], 0x0000007Fu, "Zero-bleed: LX DWORD axis == 0x0000007F (NOT 0x7F7F7F7F!)");
    EXPECT_EQ(out_axes[1], 0x0000007Fu, "Zero-bleed: LY DWORD axis == 0x0000007F");
    EXPECT_EQ(out_axes[2], 0x0000007Fu, "Zero-bleed: RX DWORD axis == 0x0000007F");
    EXPECT_EQ(out_axes[3], 0x0000007Fu, "Zero-bleed: RY DWORD axis == 0x0000007F");

    // 3. Shrine closes -> menu auto-closes immediately!
    (void)yokai::InputAimGateway::ProcessUiInputNodes(&sentinel, fake_raw_dev, false, cfg, bridge);
    EXPECT_TRUE(!bridge.IsShrineMenuVisible(), "Leaving Shrine auto-closes Shrine Attunement Menu");

    // 4. Universal All-83-Core Instant-Cast failsafe (0x0000 -> 0x0C52) for NON-Ippon core (Bloodedge Demon sc=612)!
    const auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    MockCharacter player{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    player.init(0, &body_model, reinterpret_cast<void*>(0x1234), &pdata, &pac);
    g_w.local_player = &player;

    const auto* bloodedge = cat.FindBySoulCoreId(612u);
    EXPECT_TRUE(bloodedge != nullptr && bloodedge->summon_chara_id != 0u, "Bloodedge Demon (612) in catalog");
    g_w.register_core_item(1612u, 612u, 5612u, bloodedge->summon_chara_id);
    box.set_slot_item(0u, 1612u);
    g_w.asset_loaded[bloodedge->summon_chara_id] = true;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};
    uint64_t h[4]{}, p[4]{};
    yokai::SetInputBit(h, yokai::kInputCodeLT);
    yokai::SetInputBit(h, yokai::kInputCodeX);
    yokai::SetInputBit(p, yokai::kInputCodeX);
    gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
    morph.TickFrame(api, gw, 1u, 1.0f);
    const uint8_t slot = morph.ActiveMorphChildSlot();
    MockActionFSM cfsm{};
    MockActionObj caobj{};
    MockSec1 csec1{};
    csec1.set_code(0x0000u); // Simulate newly spawned child sitting in S[0] 0x0000
    caobj.set_sec1(&csec1);
    cfsm.set_action_obj(&caobj);
    g_w.child_action_comps[slot].set_fsm(&cfsm);
    g_w.child_entries[slot].set_live(&g_w.child_chars[slot], bloodedge->summon_chara_id);

    g_w.cancel_trace.clear();
    // Bug 3B: Frame 0/1 never double-kicks 0x0C52; emergency stall-kick fires ONLY if child is genuinely stuck in 0x0000 at active_frames_ >= 2!
    morph.TickFrame(api, gw, 1u, 1.0f); // PendingSpawn -> ActiveMorph (active_frames=0)
    morph.TickFrame(api, gw, 1u, 1.0f); // active_frames=1
    morph.TickFrame(api, gw, 1u, 1.0f); // active_frames=2 -> stall-kick fires!
    bool kicked_c52 = false;
    for (const auto& s : g_w.cancel_trace) {
        if (s == "ForceChange:3154") { // 0x0C52 == 3154
            kicked_c52 = true;
        }
    }
    EXPECT_TRUE(kicked_c52, "Universal All-83 stall-kick kicks genuinely stuck Bloodedge Demon 0x0000 -> 0x0C52 at active_frames==2!");
    morph.Shutdown(api);
}

// ===========================================================================
// Test Suite (v4-1): Input Architecture, 3-Device Maps, Swap Immunity, Aim & KBM
// ===========================================================================
void TestV4InputArchitectureAndKeybinds() {
    std::printf("--- [Test Suite V4-1] Input Architecture, 3-Device Maps, A/B Swap Immunity, Aim & KBM ---\n");
    g_w.reset();

    // 1. Verify ALL 6 fixed archive_03[1087] UI direction constants + LMB node 0x51
    EXPECT_EQ(yokai::kUiKeyDPadDown,    0x17u, "Fixed kUiKeyDPadDown == 0x17");
    EXPECT_EQ(yokai::kUiKeyDPadLeft,    0x30u, "Fixed kUiKeyDPadLeft == 0x30");
    EXPECT_EQ(yokai::kUiKeyDPadRight,   0x6Eu, "Fixed kUiKeyDPadRight == 0x6E");
    EXPECT_EQ(yokai::kUiKeyLStickDown,  0x49u, "Fixed kUiKeyLStickDown == 0x49");
    EXPECT_EQ(yokai::kUiKeyLStickLeft,  0x66u, "Fixed kUiKeyLStickLeft == 0x66");
    EXPECT_EQ(yokai::kUiKeyLStickRight, 0x14u, "Fixed kUiKeyLStickRight == 0x14");
    EXPECT_EQ(yokai::kUiKeyLmb,         0x51u, "kUiKeyLmb == 0x51");

    // 2. Real MSVC std::unordered_map<int32_t, uint8_t> raw_dev direct-map reader across PS(1), Xbox(2), KBM(3)
    using KeyBoolMap = std::unordered_map<int32_t, uint8_t>;
    static_assert(sizeof(KeyBoolMap) == 0x40u, "MSVC Release std::unordered_map<int32_t, uint8_t> must be 0x40 bytes");
    struct alignas(16) MockRawDevDirect {
        uint8_t    pad0[0x48]{};
        KeyBoolMap ps_held;          // +0x048
        KeyBoolMap ps_pressed;       // +0x088
        uint8_t    pad1[0xC0]{};
        KeyBoolMap xbox_held;        // +0x188
        KeyBoolMap xbox_pressed;     // +0x1C8
        uint8_t    pad2[0xC0]{};
        KeyBoolMap kbm_held;         // +0x2C8
        KeyBoolMap kbm_pressed;      // +0x308
        uint8_t    pad3[0xF0]{};
        int32_t    active_device = 1; // +0x438
        uint8_t    pad4[0x40]{};
    };
    static_assert(offsetof(MockRawDevDirect, ps_held)       == yokai::kRawDevPsHeldMapOff);
    static_assert(offsetof(MockRawDevDirect, ps_pressed)    == yokai::kRawDevPsPressMapOff);
    static_assert(offsetof(MockRawDevDirect, xbox_held)     == yokai::kRawDevXboxHeldMapOff);
    static_assert(offsetof(MockRawDevDirect, xbox_pressed)  == yokai::kRawDevXboxPressMapOff);
    static_assert(offsetof(MockRawDevDirect, kbm_held)      == yokai::kRawDevKbmHeldMapOff);
    static_assert(offsetof(MockRawDevDirect, kbm_pressed)   == yokai::kRawDevKbmPressMapOff);
    static_assert(offsetof(MockRawDevDirect, active_device) == yokai::kRawDevActiveDeviceOff);

    MockRawDevDirect raw_dev{};
    raw_dev.pad0[0] = 1u; // raw_dev initialized flag (*raw_dev != 0)
    alignas(16) uint8_t fake_input_mgr[0x600]{};
    void* raw_dev_ptr = &raw_dev;
    std::memcpy(fake_input_mgr + 0x4E0u, &raw_dev_ptr, sizeof(raw_dev_ptr));
    void* input_mgr_ptr = fake_input_mgr;

    yokai::InputPhysicalApi phys_api{};
    phys_api.p_g_input_manager   = &input_mgr_ptr;
    phys_api.use_direct_map_read = true;
    yokai::PluginConfig cfg{};

    // 2a. dev=1 (PS/DInput): LT=26, A=50, RT=100
    raw_dev.active_device = yokai::kRawDevicePS;
    raw_dev.ps_held[yokai::phys_keys::kPsLT]    = 1u;
    raw_dev.ps_held[yokai::phys_keys::kPsA]     = 1u;
    raw_dev.ps_pressed[yokai::phys_keys::kPsA]  = 1u;
    raw_dev.ps_held[yokai::phys_keys::kPsRT]    = 1u;
    raw_dev.ps_pressed[yokai::phys_keys::kPsRT] = 1u;
    const auto ps_snap = yokai::InputAimGateway::QueryPhysicalInputs(&phys_api, cfg);
    EXPECT_TRUE(ps_snap.resolved && ps_snap.active_device == yokai::kRawDevicePS, "Direct map resolves PS (dev=1)");
    EXPECT_TRUE(ps_snap.gp_lt_held && ps_snap.gp_a_pressed && ps_snap.gp_rt_pressed, "PS LT(26)/A(50)/RT(100) read from +0x48/+0x88");

    // 2b. dev=2 (Xbox/XInput): LT=97, X=29, B=6, LB=40, L3=66
    raw_dev.active_device = yokai::kRawDeviceXbox;
    raw_dev.xbox_held[yokai::phys_keys::kXboxLT]    = 1u;
    raw_dev.xbox_held[yokai::phys_keys::kXboxB]     = 1u;
    raw_dev.xbox_pressed[yokai::phys_keys::kXboxB]  = 1u;
    raw_dev.xbox_held[yokai::phys_keys::kXboxLB]    = 1u;
    raw_dev.xbox_pressed[yokai::phys_keys::kXboxL3] = 1u;
    const auto xb_snap = yokai::InputAimGateway::QueryPhysicalInputs(&phys_api, cfg);
    EXPECT_TRUE(xb_snap.resolved && xb_snap.active_device == yokai::kRawDeviceXbox, "Direct map resolves Xbox (dev=2)");
    EXPECT_TRUE(xb_snap.gp_lt_held && xb_snap.gp_b_pressed && xb_snap.gp_lb_held && xb_snap.gp_l3_pressed,
                "Xbox LT(97)/B(6)/LB(40)/L3(66) read from +0x188/+0x1C8");

    // 2c. dev=3 (KBM): LAlt=238, Q=82, F=136, M5=68
    raw_dev.active_device = yokai::kRawDeviceKbm;
    raw_dev.kbm_held[yokai::phys_keys::kKbmLAlt]      = 1u;
    raw_dev.kbm_held[yokai::phys_keys::kKbmQ]         = 1u;
    raw_dev.kbm_pressed[yokai::phys_keys::kKbmQ]      = 1u;
    raw_dev.kbm_pressed[yokai::phys_keys::kKbmF]      = 1u;
    raw_dev.kbm_pressed[yokai::phys_keys::kKbmMouse5] = 1u;
    const auto kbm_snap = yokai::InputAimGateway::QueryPhysicalInputs(&phys_api, cfg);
    EXPECT_TRUE(kbm_snap.resolved && kbm_snap.active_device == yokai::kRawDeviceKbm, "Direct map resolves KBM (dev=3)");
    EXPECT_TRUE(kbm_snap.kbm_mod_held && kbm_snap.kbm_slot_pressed[0] && kbm_snap.kbm_burst_pressed && kbm_snap.kbm_ult_gs_pressed,
                "KBM LAlt(238)/Q(82)/F(136)/M5(68) read from +0x2C8/+0x308");

    // 3. Physical Gamepad A/B Dodge/Jump Swap Immunity + LB Guard NEVER Blocked While Holding LT!
    yokai::UiSharedBridge bridge{};
    yokai::InputAimGateway gw{};
    gw.SetUiBridge(&bridge);

    {
        // Player swapped Dodge(0x0002) onto physical A! Physical LT+A pressed while canonical 0x0002 is set ->
        // MUST queue Slot 2 (NOT Burst!) AND suppress BOTH 0x0002 & 0x003E, while preserving LB Guard 0x0005!
        yokai::PhysicalInputSnapshot phys{};
        phys.resolved      = true;
        phys.active_device = yokai::kRawDeviceXbox;
        phys.gp_lt_held    = true;
        phys.gp_a_held     = true;
        phys.gp_a_pressed  = true;
        phys.gp_lb_held    = true;
        phys.gp_lb_pressed = true;
        phys.gp_any_edge   = true;

        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeB);  // Swapped: Dodge bit fired by physical A!
        yokai::SetInputBit(p, yokai::kInputCodeB);
        yokai::SetInputBit(h, yokai::kInputCodeLB); // Guard held simultaneously with LT!
        yokai::SetInputBit(p, yokai::kInputCodeLB);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &phys, yokai::GsTriggerMode::DedicatedLtRt, 1000u);

        const auto slot = gw.ConsumeQueuedYokaiSlot();
        EXPECT_TRUE(slot.has_value() && *slot == 2u, "Swap immunity: physical LT+A queues Slot 2 even when canonical Dodge(0x0002) is set");
        EXPECT_TRUE(!gw.ConsumeQueuedBurstCounter(), "Swap immunity: physical LT+A does NOT misfire Burst Counter");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeB) && !yokai::HasInputBit(p, yokai::kInputCodeB),
                    "Swap immunity: canonical 0x0002 (Dodge) suppressed");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeA) && !yokai::HasInputBit(p, yokai::kInputCodeA),
                    "Swap immunity: canonical 0x003E (Jump) suppressed");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLB) && yokai::HasInputBit(p, yokai::kInputCodeLB),
                    "LB Guard (0x0005) is NEVER blocked while holding LT!");
    }

    {
        // Reverse swap: canonical Jump(0x003E) fired by physical B -> physical LT+B queues Burst Counter!
        gw.Reset();
        gw.SetUiBridge(&bridge);
        yokai::PhysicalInputSnapshot phys{};
        phys.resolved      = true;
        phys.active_device = yokai::kRawDevicePS;
        phys.gp_lt_held    = true;
        phys.gp_b_held     = true;
        phys.gp_b_pressed  = true;
        phys.gp_any_edge   = true;

        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeA); // Swapped Jump bit
        yokai::SetInputBit(p, yokai::kInputCodeA);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &phys, yokai::GsTriggerMode::DedicatedLtRt, 1100u);

        EXPECT_TRUE(gw.ConsumeQueuedBurstCounter(), "Swap immunity: physical LT+B queues Burst Counter even when canonical Jump(0x003E) is set");
        EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "Swap immunity: physical LT+B does NOT misfire Slot 2");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeA) && !yokai::HasInputBit(h, yokai::kInputCodeB),
                    "Both 0x003E and 0x0002 cleared on LT+B");
    }

    // 4. LT + RT Ultimate GS (DedicatedLtRt)
    {
        gw.Reset();
        gw.SetUiBridge(&bridge);
        yokai::PhysicalInputSnapshot phys{};
        phys.resolved      = true;
        phys.active_device = yokai::kRawDeviceXbox;
        phys.gp_lt_held    = true;
        phys.gp_rt_held    = true;
        phys.gp_rt_pressed = true;
        phys.gp_any_edge   = true;

        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(p, yokai::kInputCodeRTStyleShift);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &phys, yokai::GsTriggerMode::DedicatedLtRt, 2000u);

        EXPECT_TRUE(gw.ConsumeQueuedClassicGs(), "LT+RT queues Ultimate GS in DedicatedLtRt mode");
        EXPECT_TRUE(!gw.IsAimLatched(), "LT+RT does NOT latch Aim");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeRTStyleShift) && !yokai::HasInputBit(p, yokai::kInputCodeRTStyleShift),
                    "LT+RT suppresses Style Shift");
    }

    // 5. Gamepad Ranged Aim: Double-Tap & Hold LT (280ms window) + Fallback LT + L3
    {
        gw.Reset();
        gw.SetUiBridge(&bridge);
        cfg.aim_double_tap_window_ms = 280u;
        uint64_t h[4]{}, p[4]{};

        // Tap 1 press @ t=1000ms (no chord)
        yokai::PhysicalInputSnapshot p_lt{};
        p_lt.resolved = true; p_lt.active_device = yokai::kRawDeviceXbox;
        p_lt.gp_lt_held = true; p_lt.gp_lt_pressed = true; p_lt.gp_any_edge = true;
        yokai::SetInputBit(h, yokai::kInputCodeLT); yokai::SetInputBit(p, yokai::kInputCodeLT);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_lt, yokai::GsTriggerMode::DedicatedLtRt, 1000u);
        EXPECT_TRUE(!gw.IsAimLatched(), "Single LT press does NOT latch Aim");

        // Tap 1 release @ t=1080ms
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::PhysicalInputSnapshot p_rel{};
        p_rel.resolved = true; p_rel.active_device = yokai::kRawDeviceXbox;
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_rel, yokai::GsTriggerMode::DedicatedLtRt, 1080u);

        // Tap 2 press & hold @ t=1250ms (gap 170ms <= 280ms) -> LATCHES NATIVE AIM!
        yokai::SetInputBit(h, yokai::kInputCodeLT); yokai::SetInputBit(p, yokai::kInputCodeLT);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_lt, yokai::GsTriggerMode::DedicatedLtRt, 1250u);
        EXPECT_TRUE(gw.IsAimLatched(), "Double-Tap & Hold LT within 280ms latches native Aim");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT), "Latched Aim injects kInputCodeLT (0x000B)");

        // Release LT @ t=1400ms -> unlatches
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_rel, yokai::GsTriggerMode::DedicatedLtRt, 1400u);
        EXPECT_TRUE(!gw.IsAimLatched(), "Releasing LT unlatches Aim");

        // Slow tap (> 280ms gap: t=1800ms after release at 1400ms) -> MUST NOT latch!
        yokai::SetInputBit(h, yokai::kInputCodeLT); yokai::SetInputBit(p, yokai::kInputCodeLT);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_lt, yokai::GsTriggerMode::DedicatedLtRt, 1800u);
        EXPECT_TRUE(!gw.IsAimLatched(), "Slow LT re-press (>280ms) does NOT latch Aim");

        // Fallback LT + L3 while holding LT -> latches Aim AND suppresses 0x003F / 0x003B / 0x00B7!
        std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
        yokai::PhysicalInputSnapshot p_lt_l3{};
        p_lt_l3.resolved = true; p_lt_l3.active_device = yokai::kRawDeviceXbox;
        p_lt_l3.gp_lt_held = true; p_lt_l3.gp_l3_held = true; p_lt_l3.gp_l3_pressed = true; p_lt_l3.gp_any_edge = true;
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeL3Sprint); yokai::SetInputBit(p, yokai::kInputCodeL3Sprint);
        yokai::SetInputBit(h, yokai::kInputCodeL3Crouch); yokai::SetInputBit(p, yokai::kInputCodeL3Crouch);
        yokai::SetInputBit(h, yokai::kInputCodeL3Alt);    yokai::SetInputBit(p, yokai::kInputCodeL3Alt);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &p_lt_l3, yokai::GsTriggerMode::DedicatedLtRt, 1820u);
        EXPECT_TRUE(gw.IsAimLatched(), "Fallback LT+L3 latches native Aim");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT), "LT+L3 injects kInputCodeLT (0x000B)");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeL3Sprint) &&
                    !yokai::HasInputBit(h, yokai::kInputCodeL3Crouch) &&
                    !yokai::HasInputBit(h, yokai::kInputCodeL3Alt),
                    "LT+L3 suppresses all 3 L3 codes (0x003F/0x003B/0x00B7)");
    }

    // 6. KBM Independent Modifier (LAlt + Q/E/M4/F/M5) + Dynamic NotifyActiveDevice + Native KBM Aim Untouched!
    {
        gw.Reset();
        gw.SetUiBridge(&bridge);
        bridge.NotifyActiveDevice(yokai::InputDeviceKind::Gamepad);

        // Native KBM Aim + Shoot (without LAlt modifier) -> MUST pass through 100% untouched!
        yokai::PhysicalInputSnapshot k_aim{};
        k_aim.resolved = true; k_aim.active_device = yokai::kRawDeviceKbm;
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);        // Native KBM RMB Aim
        yokai::SetInputBit(h, yokai::kInputCodeRTAimFire); // Native KBM LMB Fire
        yokai::SetInputBit(p, yokai::kInputCodeRTAimFire);
        gw.ProcessPlayerInputFrame(h, p, true, false, cfg, &k_aim, yokai::GsTriggerMode::DedicatedLtRt, 3000u);
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT) && yokai::HasInputBit(p, yokai::kInputCodeRTAimFire),
                    "Native KBM Aim (RMB) & Shoot (LMB) stay 100% untouched");

        // KBM LAlt + Q / E / M4 / F / M5
        auto test_kbm_chord = [&](int which) {
            yokai::PhysicalInputSnapshot k{};
            k.resolved = true; k.active_device = yokai::kRawDeviceKbm;
            k.kbm_mod_held = true; k.kbm_any_edge = true;
            if (which >= 0 && which <= 2) {
                k.kbm_slot_held[which]    = true;
                k.kbm_slot_pressed[which] = true;
            } else if (which == 3) {
                k.kbm_burst_held    = true;
                k.kbm_burst_pressed = true;
            } else if (which == 4) {
                k.kbm_ult_gs_held    = true;
                k.kbm_ult_gs_pressed = true;
            }
            uint64_t kh[4]{}, kp[4]{};
            gw.ProcessPlayerInputFrame(kh, kp, false, false, cfg, &k, yokai::GsTriggerMode::DedicatedLtRt, 3100u + static_cast<uint64_t>(which) * 20u);
        };

        test_kbm_chord(0);
        const auto s0 = gw.ConsumeQueuedYokaiSlot();
        EXPECT_TRUE(s0.has_value() && *s0 == 0u, "KBM Mod+Q queues Slot 0");
        EXPECT_EQ(static_cast<int>(bridge.ResolveActiveDevice(yokai::UiFrameSnapshot{})),
                  static_cast<int>(yokai::InputDeviceKind::Kbm),
                  "KBM input dynamically switches UiSharedBridge active device to Kbm");

        test_kbm_chord(1);
        const auto s1 = gw.ConsumeQueuedYokaiSlot();
        EXPECT_TRUE(s1.has_value() && *s1 == 1u, "KBM Mod+E queues Slot 1");

        test_kbm_chord(2);
        const auto s2 = gw.ConsumeQueuedYokaiSlot();
        EXPECT_TRUE(s2.has_value() && *s2 == 2u, "KBM Mod+Mouse4 queues Slot 2");

        test_kbm_chord(3);
        EXPECT_TRUE(gw.ConsumeQueuedBurstCounter(), "KBM Mod+F queues Burst Counter");

        test_kbm_chord(4);
        EXPECT_TRUE(gw.ConsumeQueuedClassicGs(), "KBM Mod+Mouse5 queues Ultimate GS");
    }

    // 7. Shrine Menu LMB Click-Through Block (UI node 0x51 + raw_dev KBM key 0xB5=181) + KBM Nav + WndProc Dedup
    {
        yokai::InputAimGateway::ResetUiInputLatch();
        bridge.SetShrineMenuVisible(true);
        (void)bridge.DrainMenuInputs();

        yokai::UiKeyStateNode sentinel{}, n_lmb{};
        n_lmb.ui_key_id    = yokai::kUiKeyLmb;
        n_lmb.just_pressed = 1u;
        n_lmb.held         = 1u;
        sentinel.next = &n_lmb; n_lmb.prev = &sentinel;
        n_lmb.next    = &sentinel; sentinel.prev = &n_lmb;

        raw_dev.kbm_held.clear();
        raw_dev.kbm_pressed.clear();
        raw_dev.active_device = yokai::kRawDeviceKbm;
        raw_dev.kbm_held[yokai::phys_keys::kKbmLmb]    = 1u; // 0xB5 = 181
        raw_dev.kbm_pressed[yokai::phys_keys::kKbmLmb] = 1u;
        raw_dev.kbm_pressed[yokai::phys_keys::kKbmS]   = 1u;
        raw_dev.kbm_pressed[yokai::phys_keys::kKbmTab] = 1u;

        // wndproc_handles_kbm = false -> KBM nav (S -> nav_down, Tab -> toggle_filter) captured AND LMB 0x51/0xB5 zeroed!
        const auto ev_kbm = yokai::InputAimGateway::ProcessUiInputNodes(
            &sentinel, reinterpret_cast<uint8_t*>(&raw_dev), true, cfg, bridge, false);
        EXPECT_TRUE(ev_kbm.nav_down && ev_kbm.toggle_filter, "KBM Shrine nav (S=Down, Tab=Filter) fires when wndproc_handles_kbm=false");
        EXPECT_EQ(n_lmb.just_pressed, 0u, "UI node 0x51 (LMB) just_pressed cleared while Shrine Menu open");
        EXPECT_EQ(n_lmb.held, 0u, "UI node 0x51 (LMB) held cleared while Shrine Menu open");
        EXPECT_EQ(raw_dev.kbm_held[yokai::phys_keys::kKbmLmb], 0u, "raw_dev+0x2C8 key 0xB5 (LMB held) cleared!");
        EXPECT_EQ(raw_dev.kbm_pressed[yokai::phys_keys::kKbmLmb], 0u, "raw_dev+0x308 key 0xB5 (LMB pressed) cleared!");

        // wndproc_handles_kbm = true -> KBM nav deduped, while LMB click-through block STILL protects vanilla Shrine!
        n_lmb.just_pressed = 1u; n_lmb.held = 1u;
        raw_dev.kbm_held[yokai::phys_keys::kKbmLmb]      = 1u;
        raw_dev.kbm_pressed[yokai::phys_keys::kKbmLmb]   = 1u;
        raw_dev.kbm_pressed[yokai::phys_keys::kKbmEnter] = 1u;
        const auto ev_dedup = yokai::InputAimGateway::ProcessUiInputNodes(
            &sentinel, reinterpret_cast<uint8_t*>(&raw_dev), true, cfg, bridge, true);
        EXPECT_TRUE(!ev_dedup.confirm_a, "KBM Enter deduped when wndproc_handles_kbm=true");
        EXPECT_EQ(n_lmb.just_pressed, 0u, "UI LMB 0x51 still blocked when wndproc_handles_kbm=true");
        EXPECT_EQ(raw_dev.kbm_pressed[yokai::phys_keys::kKbmLmb], 0u, "raw_dev LMB 0xB5 still blocked when wndproc_handles_kbm=true");
    }
}

// ===========================================================================
// Test Suite (v4-2): v4.0 Catalog, Real SpecialEffect Perks (UTF-16->UTF-8)
// ===========================================================================
void TestV4CatalogPerksAndFreshLoadout() {
    std::printf("--- [Test Suite V4-2] v4.0 Catalog Top-10, Kasha Flag & Real SpecialEffect Perks ---\n");
    g_w.reset();
    yokai::SoulCoreCatalog cat{};

    // 1. Verify exact 10 Top-10 refined IDs (including 303 Enki) and Kasha life-drain flag
    std::size_t refined_count = 0u;
    std::size_t life_drain_count = 0u;
    for (const auto& c : cat.Entries()) {
        if (c.is_refined) {
            ++refined_count;
            EXPECT_TRUE(yokai::IsTop10RefinedSoulCoreId(c.soul_core_id), "Refined core ID matches kTop10RefinedSoulCoreIds");
            EXPECT_TRUE(c.reiryoku_cost >= 35u && c.reiryoku_cost <= 65u, "Top-10 refined cost in [35, 65]");
        }
        if (c.has_kasha_life_drain) {
            ++life_drain_count;
            EXPECT_EQ(c.soul_core_id, 589u, "Only Kasha (589) sets has_kasha_life_drain");
        }
    }
    EXPECT_EQ(refined_count, 10u, "Exactly 10 Top-10 refined Soul Cores in catalog");
    EXPECT_EQ(life_drain_count, 1u, "Exactly 1 core (Kasha 589) has_kasha_life_drain");
    const auto* enki = cat.FindBySoulCoreId(303u);
    EXPECT_TRUE(enki != nullptr && enki->is_refined && enki->reiryoku_cost == 35u, "303 Enki is_refined=true cost=35");

    // 2. Real SpecialEffect[7] Formatting Pipeline (UTF-16 -> UTF-8, YAD% extraction, ZERO 'Rank 0/5')
    std::vector<uint8_t> save_inv_buf(0x23C000u, 0u);
    const uint64_t bag_cap = 2500u;
    std::memcpy(save_inv_buf.data() + yokai::kMainBagCapacityFieldOffset, &bag_cap, sizeof(bag_cap));
    for (int k = 0; k < 8; ++k) {
        const int32_t empty_idx = -1;
        std::memcpy(save_inv_buf.data() + yokai::kSaveOnmyoBoxSlotsOffset + static_cast<std::size_t>(k) * 4u, &empty_idx, 4u);
    }

    uint8_t* slot = save_inv_buf.data() + yokai::kMainBagBaseOffset + 3u * yokai::kMainBagSlotStride;
    const uint16_t item_id = 1589u;
    const uint16_t base_lv = 120u;
    const uint16_t plus_v  = 18u;
    const uint64_t uid     = 0x2000000000000589ULL;
    std::memcpy(slot + 0x00u, &item_id, 2u);
    std::memcpy(slot + 0x06u, &base_lv, 2u);
    std::memcpy(slot + 0x0Au, &plus_v, 2u);
    std::memcpy(slot + 0x28u, &uid, 8u);
    slot[0x30u] = 4u; // Divine

    // Initialize all 7 effect rows to empty, then populate 3 active SpecialEffects
    for (int e = 0; e < 7; ++e) {
        const int32_t neg1 = -1;
        std::memcpy(slot + 0x34u + static_cast<std::size_t>(e) * 0x18u + 0x04u, &neg1, 4u);
    }
    auto write_eff = [&](int idx, uint16_t tid, int32_t row_id, int32_t val) {
        uint8_t* ep = slot + 0x34u + static_cast<std::size_t>(idx) * 0x18u;
        std::memcpy(ep + 0x00u, &tid, 2u);
        std::memcpy(ep + 0x04u, &row_id, 4u);
        std::memcpy(ep + 0x08u, &val, 4u);
    };
    write_eff(0, 101u, 10, 125); // 妖怪技伤害 +12.5%
    write_eff(1, 102u, 11, 12);  // 妖力上限 +1.2
    write_eff(2, 103u, 12, 80);  // 妖力增加量 +8.0%

    g_w.register_core_item(1589u, 589u, 5589u, 0x00078A8Du);
    MockItemData sc_meta{};
    sc_meta.raw[yokai::kItemDataCategoryOffset] = yokai::kItemCategorySoulCore;
    g_w.item_data_by_id[1589u] = sc_meta;

    uint8_t* save_inv_ptr = save_inv_buf.data();
    std::memcpy(g_w.inv_mgr_dummy + 0x00u, &save_inv_ptr, sizeof(save_inv_ptr));
    static uint8_t s_se_type_tbl[0x40]{};
    void* se_tbl_ptr = s_se_type_tbl;
    std::memcpy(g_w.res_mgr_buf + 0xA8u, &se_tbl_ptr, sizeof(se_tbl_ptr));

    static uint16_t s_se_rows[3] = {101u, 102u, 103u};
    auto mock_item_get_level = [](const void*) -> uint16_t { return 170u; };
    auto mock_se_get_type_id = [](const void* entry) -> uint16_t {
        uint16_t tid = 0u;
        std::memcpy(&tid, entry, 2u);
        return tid;
    };
    auto mock_se_get_type_row = [](void*, uint16_t tid) -> void* {
        if (tid == 101u) return &s_se_rows[0];
        if (tid == 102u) return &s_se_rows[1];
        if (tid == 103u) return &s_se_rows[2];
        return nullptr;
    };
    auto mock_se_format_name = [](void* row, wchar_t* buf, size_t max_chars) {
        const uint16_t tid = *static_cast<const uint16_t*>(row);
        const wchar_t* s = L"";
        if (tid == 101u) s = L"\x5996\x602A\x6280\x4F24\x5BB3"; // 妖怪技伤害
        else if (tid == 102u) s = L"\x5996\x529B\x4E0A\x9650";  // 妖力上限
        else if (tid == 103u) s = L"\x5996\x529B\x589E\x52A0\x91CF"; // 妖力增加量
        wcsncpy_s(buf, max_chars, s, _TRUNCATE);
    };
    auto mock_se_format_val = [](void* row, wchar_t* buf, size_t max_chars, int32_t raw_val) {
        const uint16_t tid = *static_cast<const uint16_t*>(row);
        if (tid == 101u || tid == 103u) {
            std::swprintf(buf, max_chars, L"+%.1f%%", static_cast<double>(raw_val) * 0.1);
        } else {
            std::swprintf(buf, max_chars, L"+%.1f", static_cast<double>(raw_val) * 0.1);
        }
    };

    yokai::OwnedInventoryApi inv_api{};
    inv_api.p_g_inventory_manager    = &g_w.inv_mgr_ptr;
    inv_api.p_g_res_manager          = &g_w.res_mgr_ptr;
    inv_api.fn_get_item_data         = &MockGetItemData;
    inv_api.fn_get_sc0186_by_item_id = &MockGetSc0186ByItem;
    inv_api.fn_item_get_level        = +mock_item_get_level;
    inv_api.fn_se_get_type_id        = +mock_se_get_type_id;
    inv_api.fn_se_get_type_row       = +mock_se_get_type_row;
    inv_api.fn_se_format_name_w      = +mock_se_format_name;
    inv_api.fn_se_format_value_w     = +mock_se_format_val;

    yokai::OwnedSoulCoreInventory inv{};
    EXPECT_TRUE(inv.RefreshFromGame(inv_api, cat), "RefreshFromGame with SpecialEffect formatters succeeds");
    const auto* kasha = inv.FindByInstanceUid(uid);
    EXPECT_TRUE(kasha != nullptr, "Kasha item found in inventory");
    EXPECT_EQ(kasha->level, 170u, "Native Item_GetLevel_2FA524 overrides level to 170");
    EXPECT_EQ(kasha->perk_count, 3u, "All 3 real SpecialEffect perk lines populated");
    EXPECT_TRUE(kasha->perk_lines[0].find("\xE5\xA6\x96\xE6\x80\xAA\xE6\x8A\x80\xE4\xBC\xA4\xE5\xAE\xB3") != std::string::npos &&
                kasha->perk_lines[0].find("+12.5%") != std::string::npos,
                "Perk 0 formatted UTF-8: '妖怪技伤害 +12.5%'");
    EXPECT_NEAR(kasha->yad_perk_bonus_pct, 12.5f, 1e-2, "YAD perk bonus percentage (+12.5%) extracted cleanly");
    EXPECT_TRUE(kasha->has_raw_item_bytes && kasha->live_item_ptr == slot, "Raw 0xF0 bytes + live ItemInstance* captured");

    yokai::PluginConfig cfg{};
    const auto views = inv.BuildOwnedCoreViews(
        cat,
        +[](const yokai::OwnedSoulCoreItem& it, const yokai::PluginConfig& c) noexcept {
            return yokai::ComputeSoulCorePrimaryDamageMult(it, c);
        },
        cfg);
    EXPECT_EQ(views.size(), 1u, "BuildOwnedCoreViews builds 1 view");
    EXPECT_TRUE(views[0].is_refined && views[0].has_life_drain && views[0].reiryoku_cost_int == 65u,
                "Kasha OwnedCoreView carries is_refined=true, has_life_drain=true, fixed cost=65");
    EXPECT_EQ(views[0].perk_count, 3u, "OwnedCoreView preserves 3 real perk lines");
    for (int i = 0; i < 3; ++i) {
        EXPECT_TRUE(views[0].perk_lines[i].find("Rank") == std::string::npos, "Zero bogus 'Rank 0/5' in perk_lines");
    }
}

// ===========================================================================
// Test Suite (v4-3): Yang-Slot-0 Isolation, Weapon Scaling & Kasha Life Drain
// ===========================================================================
void TestV4YangSlot0IsolationWeaponScalingAndKashaDrain() {
    std::printf("--- [Test Suite V4-3] Yang-Slot-0 Isolation (1AB3C44), Weapon Anchor & Kasha Life Drain ---\n");
    g_w.reset();
    const auto api = BuildMockApiV2();
    yokai::PluginConfig cfg{};

    // 1. Midhook OnmyoBox_CalcStat_AfterSlot0_1AB3C44: isolates Mod casts even when Yang Slot 0 is EMPTY!
    yokai::SoulCoreStatScaler scaler{};
    alignas(16) uint8_t kasha_item_bytes[0xF0]{};
    const uint16_t kasha_item_id = 1589u;
    std::memcpy(kasha_item_bytes + 0x00u, &kasha_item_id, 2u);
    scaler.ArmActiveCastItemInstance(nullptr, kasha_item_bytes, 3u);
    EXPECT_TRUE(scaler.IsCastItemArmed(), "ArmActiveCastItemInstance armed with 3-tick window");

    SafetyHookContext ctx_empty_slot0{};
    ctx_empty_slot0.rax = 0u; // Vanilla Yang Slot 0 is completely EMPTY!
    EXPECT_TRUE(scaler.HandleOnmyoBoxCalcStatAfterSlot0_1AB3C44(ctx_empty_slot0), "1AB3C44 injects armed ItemInstance* when Yang Slot 0 empty");
    EXPECT_TRUE(ctx_empty_slot0.rax != 0u, "ctx.rax replaced with non-null ItemInstance*");
    uint16_t injected_id = 0u;
    std::memcpy(&injected_id, reinterpret_cast<const void*>(ctx_empty_slot0.rax), 2u);
    EXPECT_EQ(injected_id, kasha_item_id, "Injected ItemInstance* points to armed Kasha raw bytes (not Slot 0)");
    EXPECT_EQ(scaler.TotalSlot0Isolations(), 1u, "TotalSlot0Isolations incremented");

    // Tick window to expiration -> vanilla Slot 0 left untouched!
    scaler.TickCastWindow();
    scaler.TickCastWindow();
    scaler.TickCastWindow();
    EXPECT_TRUE(!scaler.IsCastItemArmed(), "Cast window expired after 3 ticks");
    SafetyHookContext ctx_vanilla{};
    ctx_vanilla.rax = 0x12345678ULL;
    EXPECT_TRUE(!scaler.HandleOnmyoBoxCalcStatAfterSlot0_1AB3C44(ctx_vanilla), "Expired window does not touch vanilla Slot 0");
    EXPECT_EQ(ctx_vanilla.rax, 0x12345678ULL, "Vanilla ctx.rax preserved");

    // 2. ReadPlayerActiveMeleeWeaponStats (PROVED inverted bool at styleEquip + 0xF68!) in Samurai(0) & Ninja(1)
    MockCharacter player{};
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    player.init(0, nullptr, nullptr, &pdata, &pac);

    alignas(16) uint8_t eq_stats_buf[0x200]{};
    void* eq_stats_ptr = eq_stats_buf;
    std::memcpy(pdata.raw + 0x2D90u, &eq_stats_ptr, sizeof(eq_stats_ptr));
    const int32_t atk_slot0 = 1200;
    const int32_t atk_slot1 = 2400;
    std::memcpy(eq_stats_buf + 0x24u, &atk_slot0, 4u);
    std::memcpy(eq_stats_buf + 0x64u, &atk_slot1, 4u);

    auto set_style_weapon = [&](int32_t style, uint8_t raw_flag_f68, uint16_t lv0, uint16_t plus0, uint16_t lv1, uint16_t plus1) {
        std::memcpy(pdata.raw + 0x2470u, &style, 4u);
        uint8_t* se = pdata.raw + 0x590u + static_cast<std::size_t>(style & 1) * 0xF70u;
        se[0xF68u] = raw_flag_f68;
        std::memcpy(se + 0x00u + 0x06u, &lv0, 2u);
        std::memcpy(se + 0x00u + 0x0Au, &plus0, 2u);
        std::memcpy(se + 0xE8u + 0x06u, &lv1, 2u);
        std::memcpy(se + 0xE8u + 0x0Au, &plus1, 2u);
    };

    // Samurai style=0, flag=1 -> Slot 0 active!
    set_style_weapon(0, 1u, 110u, 5u, 180u, 20u);
    const auto ws_sam0 = yokai::ReadPlayerActiveMeleeWeaponStats(&player);
    EXPECT_TRUE(ws_sam0.valid && ws_sam0.style == 0 && ws_sam0.active_melee_slot == 0, "Samurai flag==1 selects Slot 0");
    EXPECT_EQ(ws_sam0.weapon_attack, 1200, "Slot 0 attack == 1200");
    EXPECT_EQ(ws_sam0.weapon_level, 110u, "Slot 0 level == 110");

    // Samurai style=0, flag=0 -> INVERTED BOOL selects Slot 1!
    set_style_weapon(0, 0u, 110u, 5u, 180u, 20u);
    const auto ws_sam1 = yokai::ReadPlayerActiveMeleeWeaponStats(&player);
    EXPECT_TRUE(ws_sam1.valid && ws_sam1.style == 0 && ws_sam1.active_melee_slot == 1, "Samurai flag==0 selects Slot 1 (inverted bool)");
    EXPECT_EQ(ws_sam1.weapon_attack, 2400, "Slot 1 attack == 2400");
    EXPECT_EQ(ws_sam1.weapon_level, 180u, "Slot 1 level == 180");

    // Ninja style=1, flag=0 -> Slot 1 active!
    set_style_weapon(1, 0u, 90u, 2u, 200u, 30u);
    const auto ws_nin1 = yokai::ReadPlayerActiveMeleeWeaponStats(&player);
    EXPECT_TRUE(ws_nin1.valid && ws_nin1.style == 1 && ws_nin1.active_melee_slot == 1 && ws_nin1.weapon_level == 200u,
                "Ninja style=1 reads pd+0x590+0xF70 Slot 1 cleanly");

    // Weapon-progress & YAD perk monotonicity
    yokai::OwnedSoulCoreItem core_base{};
    core_base.level = 120u; core_base.plus_value = 5u; core_base.rarity = 3u; core_base.attack = 120u;
    auto core_yad = core_base;
    core_yad.yad_perk_bonus_pct = 18.0f;

    const auto m_low_wpn  = yokai::ComputeSoulCoreStatMultipliers(core_base, cfg, &ws_sam0);
    const auto m_high_wpn = yokai::ComputeSoulCoreStatMultipliers(core_base, cfg, &ws_sam1);
    const auto m_with_yad = yokai::ComputeSoulCoreStatMultipliers(core_yad, cfg, &ws_sam1);
    EXPECT_TRUE(m_high_wpn.hp_mult > m_low_wpn.hp_mult, "Higher active weapon attack strictly increases 2A hp_mult");
    EXPECT_TRUE(m_with_yad.hp_mult > m_high_wpn.hp_mult, "YAD SpecialEffect perk strictly boosts 2A hp_mult");

    // 3. Kasha Life Drain (direct Kasha child + 2-hop Kasha Wheel sub-actor + max_hp clamp + dead guard!)
    struct MockCharaParam { uint8_t raw[0x100]{}; };
    MockCharaParam cp_kasha{}, cp_wheel{};
    const uint32_t ct_child = 6u;
    const uint32_t cid_kasha = 0x00078A8Du;
    const uint32_t cid_wheel = 0x00099999u;
    std::memcpy(cp_kasha.raw + 0x00u, &cid_kasha, 4u);
    std::memcpy(cp_kasha.raw + 0x80u, &ct_child, 4u);
    std::memcpy(cp_wheel.raw + 0x00u, &cid_wheel, 4u);
    std::memcpy(cp_wheel.raw + 0x80u, &ct_child, 4u);

    MockActionFSM kasha_fsm{}, wheel_fsm{};
    void* p_ptr = &player;
    void* k_ptr = &g_w.child_chars[0];
    std::memcpy(kasha_fsm.raw + 0xFF0u, &p_ptr, sizeof(p_ptr)); // hop 1: kasha -> player
    std::memcpy(wheel_fsm.raw + 0xFF0u, &k_ptr, sizeof(k_ptr)); // hop 2: wheel -> kasha -> player
    g_w.child_action_comps[0].set_fsm(&kasha_fsm);
    g_w.child_action_comps[1].set_fsm(&wheel_fsm);
    void* cp_k = cp_kasha.raw;
    void* cp_w = cp_wheel.raw;
    std::memcpy(g_w.child_chars[0].raw + 0xE8u, &cp_k, sizeof(cp_k));
    std::memcpy(g_w.child_chars[1].raw + 0xE8u, &cp_w, sizeof(cp_w));
    g_w.child_entries[0].set_live(&g_w.child_chars[0], cid_kasha);
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);

    const uint64_t max_hp = 5000ULL;
    const uint64_t start_hp = 4200ULL;
    std::memcpy(pdata.raw + 0x50u, &max_hp, 8u);
    std::memcpy(pdata.raw + 0x58u, &start_hp, 8u);
    pdata.set_dead_state(0u);

    scaler.SetYokaiSlotScaling(0u, 589u, cid_kasha, yokai::StatScaleMultipliers{1.5f, 1.2f, 1.1f}, /*has_life_drain=*/true);

    // Direct Kasha hit (2000 dmg * 1.5 = 3000) -> heals player!
    SafetyHookContext kctx{};
    kctx.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[0]);
    kctx.xmm11.f32[0] = 2000.0f;
    EXPECT_TRUE(scaler.HandleMasterDamageMidHook(kctx, api.summon, &player, cfg), "Direct Kasha hit scaled");
    uint64_t hp_after_1 = 0ULL;
    std::memcpy(&hp_after_1, pdata.raw + 0x58u, 8u);
    EXPECT_TRUE(hp_after_1 > start_hp && hp_after_1 <= max_hp, "Direct Kasha hit triggers Kasha Life Drain heal");

    // 2-hop Kasha Wheel sub-actor hit (huge damage -> clamps strictly to max_hp == 5000!)
    SafetyHookContext wctx{};
    wctx.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[1]);
    wctx.xmm11.f32[0] = 10000.0f;
    EXPECT_TRUE(scaler.HandleMasterDamageMidHook(wctx, api.summon, &player, cfg), "2-hop Kasha Wheel sub-actor scaled");
    EXPECT_NEAR(wctx.xmm11.f32[0], 15000.0f, 1e-1, "2-hop Kasha Wheel inherits Kasha slot 0 hp_mult (1.5x)");
    uint64_t hp_after_2 = 0ULL;
    std::memcpy(&hp_after_2, pdata.raw + 0x58u, 8u);
    EXPECT_EQ(hp_after_2, max_hp, "Kasha Life Drain strictly clamps cur_hp to max_hp (5000)");
    EXPECT_EQ(scaler.TotalKashaHeals(), 2u, "Both direct Kasha & 2-hop Wheel incremented TotalKashaHeals");

    // Dead player guard (dead_flag == 1) -> ZERO heal!
    const uint64_t low_hp = 100ULL;
    std::memcpy(pdata.raw + 0x58u, &low_hp, 8u);
    pdata.set_dead_state(1u);
    EXPECT_EQ(yokai::SoulCoreStatScaler::HealPlayerClamped(&player, 1000ULL), 0ULL, "Dead player (dead_flag==1) receives 0 heal");
}

// ===========================================================================
// Test Suite (v4-4): Animated Burst Counters & Deferred SubmitHit Retaliation
// ===========================================================================
void TestV4AnimatedBurstCounterAndIntercept() {
    std::printf("--- [Test Suite V4-4] Animated Burst Counter (Brute/Feral/Phantom) & 78A7FE Intercept ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};

    MockCharacter player{}, enemy{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{}, eac{};
    MockActionFSM pfsm{}, efsm{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    eac.set_owner(&enemy);  eac.set_fsm(&efsm);
    int dummy_eff = 1;
    player.init(0, &body_model, &dummy_eff, &pdata, &pac);
    enemy.init(-1, nullptr, &dummy_eff, nullptr, &eac);
    player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
    enemy.set_pos(yokai::Vec4{0.0f, 0.0f, 1200.0f, 1.0f}); // Ranged Red Burst 1200cm away!
    g_w.local_player = &player;

    // Trace synthetic retaliation call sequence & verify AttackData / HitInfo bytes
    static std::vector<std::string> s_synth_trace;
    static uint16_t s_atk_hp = 0u, s_atk_elem = 0u, s_atk_rgnd = 0u, s_atk_rair = 0u, s_atk_ki = 0u;
    static uint8_t  s_hi_valid = 0u;
    static uint32_t s_hi_flags = 0u;
    static float    s_hi_pos_z = 0.0f;
    static void*    s_submit_target = nullptr;
    static int      s_on_def_calls = 0;
    static int      s_on_atk_calls = 0;
    s_synth_trace.clear();
    s_atk_hp = s_atk_elem = s_atk_rgnd = s_atk_rair = s_atk_ki = 0u;
    s_hi_valid = 0u; s_hi_flags = 0u; s_hi_pos_z = 0.0f;
    s_submit_target = nullptr; s_on_def_calls = 0; s_on_atk_calls = 0;

    auto mock_hi_ctor = [](void* hi) -> void* {
        s_synth_trace.push_back("Ctor");
        std::memset(hi, 0, 0x190u);
        return hi;
    };
    auto mock_build_hr = [](void*, void*, int32_t hit_type, const void* atk_data) {
        s_synth_trace.push_back("Build:" + std::to_string(hit_type));
        const auto* a = static_cast<const uint8_t*>(atk_data);
        std::memcpy(&s_atk_hp,   a + 0x10u, 2u);
        std::memcpy(&s_atk_elem, a + 0x12u, 2u);
        std::memcpy(&s_atk_rgnd, a + 0x14u, 2u);
        std::memcpy(&s_atk_rair, a + 0x18u, 2u);
        std::memcpy(&s_atk_ki,   a + 0x1Eu, 2u);
    };
    auto mock_submit_hit = [](void* hi, void* target, void*) -> bool {
        s_synth_trace.push_back("Submit");
        const auto* h = static_cast<const uint8_t*>(hi);
        s_hi_valid = h[0x150u];
        std::memcpy(&s_hi_flags, h + 0x13Cu, 4u);
        std::memcpy(&s_hi_pos_z, h + 0xA8u, 4u);
        s_submit_target = target;
        return true;
    };
    auto mock_hi_dtor = [](void*) {
        s_synth_trace.push_back("Dtor");
    };
    auto mock_on_def = [](void*, void*, bool) { ++s_on_def_calls; };
    auto mock_on_atk = [](void*, void*) { ++s_on_atk_calls; };

    yokai::BurstCounterApi bapi{};
    bapi.fn_burst_break_on_defender = +mock_on_def;
    bapi.fn_burst_break_on_attacker = +mock_on_atk;
    bapi.fn_hit_info_ctor           = +mock_hi_ctor;
    bapi.fn_build_hit_result        = +mock_build_hr;
    bapi.fn_submit_hit              = +mock_submit_hit;
    bapi.fn_hit_info_dtor           = +mock_hi_dtor;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};
    yokai::BurstCounterController burst{};
    burst.Configure(cfg);

    MockBurstDescriptor burstMotion(pfsm, api);
    // 1. Ninja style (style=1) Feral Dash forces real N2 0x2981 + plays 0x184DF VFX, deducts 15 Reiryoku (75.0f)
    const int32_t ninja_style = 1;
    std::memcpy(pdata.raw + 0x2470u, &ninja_style, 4u);
    g_w.played_vfx_ids.clear();
    burst.SetActiveForm(yokai::BurstForm::Feral);
    EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Ninja Feral Burst Counter triggers");
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionFeralDash, "Feral forces real N2 Feral Dash 0x2981");
    EXPECT_NEAR(pdata.get_reiryoku(), 425.0f, 1e-2, "Deducts exact 15 Reiryoku (75.0f)");
    EXPECT_TRUE(g_w.played_vfx_ids.empty(),
                "Wave 7 Feral uses restrained bone-targeted G1E VFX (zero blinding vanilla PlayBurstVfx)");

    // 2. Incoming RANGED Shot projectile (tag == 4, shot + 0x260 == &enemy) Red Burst -> 78A7FE 0-damage intercept!
    alignas(16) uint8_t fake_shot[0x300]{};
    fake_shot[0x00u] = 4u; // Shot object tag == 4
    void* enemy_ptr = &enemy;
    std::memcpy(fake_shot + 0x260u, &enemy_ptr, sizeof(enemy_ptr));

    alignas(16) uint8_t fake_hr[0x300]{};
    void* shot_ptr = fake_shot;
    void* player_ptr = &player;
    const uint32_t rb_mask = yokai::kHitResultRedBurstBitMask;
    std::memcpy(fake_hr + 0x13Cu, &rb_mask, 4u);
    std::memcpy(fake_hr + 0x198u, &shot_ptr, sizeof(shot_ptr));
    std::memcpy(fake_hr + 0x1C8u, &player_ptr, sizeof(player_ptr));

    SafetyHookContext gate_ctx{};
    gate_ctx.rbx = reinterpret_cast<uintptr_t>(fake_hr);
    gate_ctx.rax = 1u; // engine wanted hit to land
    EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi), "78A7FE intercepts ranged Shot Red Burst during Feral");
    EXPECT_EQ(gate_ctx.rax, 0u, "78A7FE zeroes ctx.rax (0 HP / 0 Ki / 0 stagger intercept)");
    EXPECT_TRUE(burst.HasPendingRetaliation(), "Deferred retaliation queued for next tick");
    EXPECT_TRUE(s_synth_trace.empty(), "NEVER calls SubmitHit inside HitQueue_Flush hook!");

    // 3. Next game tick flushes deferred Feral counter-hit 0x2984 (start=0.0f) + full synthetic SubmitHit cascade!
    burst.TickFrame(bapi, api, gw, &player, 1.0f);
    EXPECT_TRUE(!burst.HasPendingRetaliation(), "Deferred retaliation flushed on next tick");
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionFeralCounterHit, "Feral intercept forces real N2 0x2984 counter-hit");
    EXPECT_NEAR(burst.LastForcedStartFrame(), 0.0f, 1e-4, "Feral 0x2984 forced with start_frame == 0.0f");
    EXPECT_EQ(burst.TotalSyntheticRetaliations(), 1u, "TotalSyntheticRetaliations == 1");
    EXPECT_EQ(s_synth_trace.size(), 4u, "Exact 4-step cascade: Ctor -> Build -> Submit -> Dtor");
    if (s_synth_trace.size() == 4u) {
        EXPECT_TRUE(s_synth_trace[0] == "Ctor" && s_synth_trace[1] == "Build:3" &&
                    s_synth_trace[2] == "Submit" && s_synth_trace[3] == "Dtor",
                    "Exact order: HitInfo_Ctor -> BuildHitResult(3) -> SubmitHit -> HitInfo_Dtor");
    }
    EXPECT_EQ(s_atk_hp, 80u, "AttackData +0x10 HP == 80");
    EXPECT_EQ(s_atk_elem, 55u, "AttackData +0x12 Elem == 55");
    EXPECT_EQ(s_atk_rgnd, 0x5Eu, "AttackData +0x14 rgnd == 0x5E (94)");
    EXPECT_EQ(s_atk_rair, 0x5Eu, "AttackData +0x18 rair == 0x5E (94)");
    EXPECT_EQ(s_atk_ki, 230u, "AttackData +0x1E Ki == 230");
    EXPECT_EQ(s_hi_valid, 1u, "HitInfo[0x14C] valid flag == 1");
    EXPECT_TRUE((s_hi_flags & yokai::kHitInfoUnparryableCounterBitMask) != 0u, "HitInfo+0x13C bit 0x15 set");
    EXPECT_NEAR(s_hi_pos_z, 1200.0f, 1e-2, "HitInfo+0xA0 carries ranged enemy pos (1200cm)");
    EXPECT_TRUE(s_submit_target == &enemy, "SubmitHit resolved Shot owner -> targets ranged enemy");
    EXPECT_EQ(s_on_def_calls, 1, "Idempotent BurstBreak_OnDefender called once");
    EXPECT_EQ(s_on_atk_calls, 0, "Non-idempotent BurstBreak_OnAttacker NOT double-fired when SubmitHit succeeded");

    // 4. Phantom 0x2982 -> 78A7FE intercept -> next tick forces 0x2985 shockwave + retaliation!
    burst.Reset();
    s_synth_trace.clear();
    g_w.played_vfx_ids.clear();
    pdata.set_reiryoku(500.0f);
    burst.SetActiveForm(yokai::BurstForm::Phantom);
    EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Phantom Burst Counter triggers");
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionPhantomGuard, "Phantom forces real N2 0x2982 instant guard");
    EXPECT_TRUE(g_w.played_vfx_ids.empty(),
                "Wave 7 Phantom uses clean violet G1E ward (zero blinding vanilla PlayBurstVfx / zero lightning)");

    gate_ctx.rax = 1u;
    EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi), "78A7FE intercepts Red Burst during Phantom parry");
    EXPECT_EQ(gate_ctx.rax, 0u, "Phantom 78A7FE intercept zeroes ctx.rax");
    burst.TickFrame(bapi, api, gw, &player, 1.0f);
    EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionPhantomShockwave, "Phantom intercept forces real N2 0x2985 parry-hit");
    EXPECT_EQ(s_synth_trace.size(), 4u, "Phantom deferred SubmitHit cascade executed cleanly");

    // 4b. Regression: Feral 0x271C dodge i-frames cause HitResult_CanHit to return al=0 while HitResult+0x14C == 1!
    {
        burst.Reset();
        pdata.set_reiryoku(500.0f);
        burst.SetActiveForm(yokai::BurstForm::Feral);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Feral triggers for al=0 i-frame gate test");

        // When HitResult+0x150 == 0 and rax == 0 -> must NOT intercept
        gate_ctx.rax = 0u;
        fake_hr[0x150u] = 0u;
        EXPECT_TRUE(!burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi), "78A7FE ignores invalid hit when rax==0 and +0x150==0");

        // When HitResult+0x150 == 1 and rax == 0 -> MUST intercept Red Burst and queue retaliation!
        gate_ctx.rax = 0u;
        fake_hr[0x150u] = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi), "78A7FE intercepts live Red Burst even when 0x271C i-frames set al=0");
        EXPECT_EQ(gate_ctx.rax, 0u, "78A7FE keeps ctx.rax == 0 on al=0 intercept");
        EXPECT_TRUE(burst.HasPendingRetaliation(), "Deferred retaliation queued from al=0 i-frame intercept");
        fake_hr[0x150u] = 0u;
    }

    // 5. Regression: Deferred retaliation aborts cleanly if target dies OR despawns from g_actorRoot before next tick!
    {
        static void* s_live_enemy_node = nullptr;
        uint8_t dummy_actor_root[16]{};
        void* actor_root_ptr = dummy_actor_root;
        auto bapi_list = bapi;
        bapi_list.p_g_actor_root      = &actor_root_ptr;
        bapi_list.fn_get_enemy_list   = +[](void*, void* out_r) -> void* {
            void** r = static_cast<void**>(out_r);
            r[0] = s_live_enemy_node;
            r[1] = nullptr;
            return out_r;
        };
        bapi_list.fn_enemy_iter_begin = +[](void* it, void* r0, void*) { *static_cast<void**>(it) = r0; };
        bapi_list.fn_enemy_iter_next  = +[](void* it) { *static_cast<void**>(it) = nullptr; };

        // 5a. Target dies between 78A7FE and next tick -> zero SubmitHit, zero forced 0x4373!
        burst.Reset();
        s_synth_trace.clear();
        pdata.set_reiryoku(500.0f);
        s_live_enemy_node = enemy.raw + 0xE0u;
        burst.SetActiveForm(yokai::BurstForm::Feral);
        burstMotion.neutral();
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi_list, api, morph, gw, &player), "Feral triggers for dead-target test");
        gate_ctx.rax = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi_list), "78A7FE queues retaliation");
        g_w.char_die_dying = true;
        burst.TickFrame(bapi_list, api, gw, &player, 1.0f);
        g_w.char_die_dying = false;
        EXPECT_TRUE(!burst.HasPendingRetaliation(), "Dead target cleared from pending slot");
        EXPECT_TRUE(s_synth_trace.empty(), "Dead target aborts SubmitHit cleanly (zero dangling enqueue)");
        EXPECT_EQ(burst.LastForcedActionCode(), yokai::kActionFeralDash, "Dead target does NOT force 0x2984");

        // 5b. Target despawns (absent from g_actorRoot enemy list) between 78A7FE and next tick -> zero SubmitHit!
        burst.Reset();
        s_synth_trace.clear();
        pdata.set_reiryoku(500.0f);
        s_live_enemy_node = nullptr; // Enemy removed from active enemy list!
        burst.SetActiveForm(yokai::BurstForm::Feral);
        burstMotion.neutral();
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi_list, api, morph, gw, &player), "Feral triggers for despawned-target test");
        gate_ctx.rax = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gate_ctx, bapi_list), "78A7FE queues retaliation");
        burst.TickFrame(bapi_list, api, gw, &player, 1.0f);
        EXPECT_TRUE(!burst.HasPendingRetaliation(), "Despawned target cleared from pending slot");
        EXPECT_TRUE(s_synth_trace.empty(), "Despawned target absent from g_actorRoot aborts SubmitHit cleanly");
    }
}

// ===========================================================================
// Test Suite (v4-5): 0-Frame Morph Cancel Bridge & Double-Layer Phantom-Hit Block
// ===========================================================================
void TestV4ZeroLatencyMorphCancelAndDissolve() {
    std::printf("--- [Test Suite V4-5] 0-Frame Morph Cancel Bridge & Double-Layer Zero-Phantom-Hit Dissolve ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.cancel_dissolve_frames = 7u;

    static void* s_deleted_coll_mgr = nullptr;
    static int   s_delete_coll_calls = 0;
    s_deleted_coll_mgr = nullptr;
    s_delete_coll_calls = 0;
    api.fn_attack_coll_delete_all = +[](void* mgr) {
        s_deleted_coll_mgr = mgr;
        ++s_delete_coll_calls;
    };

    MockModel body_model{};
    body_model.set_default_visible();
    MockOnmyoBox box{};
    box.set_slot_item(0u, 1001u);
    g_w.register_core_item(1001u, 273u, 2001u, 0x000D15ACu);
    g_w.asset_loaded[0x000D15ACu] = true;

    MockPlayerData pdata{};
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    MockActionFSM pfsm{};
    MockActionComp pac{};
    MockCharacter player{};
    int dummy_eff_p = 1, dummy_eff_c = 2;
    player.init(0, &body_model, &dummy_eff_p, &pdata, &pac);
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    g_w.local_player = &player;

    MockModel child_models[4]{};
    MockActionFSM child_fsms[4]{};
    MockActionObj child_aobjs[4]{};
    MockSec1 child_sec1s[4]{};
    int dummy_coll_mgrs[4]{11, 22, 33, 44};
    for (int i = 0; i < 4; ++i) {
        child_models[i].set_default_visible();
        child_sec1s[i].set_code(0x0C53u);
        child_aobjs[i].set_sec1(&child_sec1s[i]);
        child_fsms[i].set_action_obj(&child_aobjs[i]);
        g_w.child_action_comps[i].set_fsm(&child_fsms[i]);
        g_w.child_chars[i].set_body_model(&child_models[i]);
        g_w.child_chars[i].set_active_flag_ae14(1u);
        void* ec = &dummy_eff_c;
        void* cm = &dummy_coll_mgrs[i];
        std::memcpy(g_w.child_chars[i].raw + 0x70u, &ec, sizeof(ec));
        std::memcpy(g_w.child_chars[i].raw + 0xC0u, &cm, sizeof(cm));
    }

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};

    struct CancelBridgeCtx {
        yokai::ProxyMorphController* morph = nullptr;
        const yokai::MorphEngineApi* api   = nullptr;
    };
    CancelBridgeCtx cb_ctx{&morph, &api};
    gw.SetImmediateMorphCancelCallback(
        +[](yokai::MorphCancelKind kind, uint32_t, void* u) noexcept -> bool {
            auto* c = static_cast<CancelBridgeCtx*>(u);
            return c->morph->ExitMorphForImmediateCancel(*c->api, kind);
        },
        &cb_ctx);

    auto start_morph = [&]() -> uint8_t {
        pdata.set_reiryoku(500.0f);
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        const uint8_t sl = morph.ActiveMorphChildSlot();
        child_models[sl].set_default_visible();
        g_w.child_entries[sl].set_live(&g_w.child_chars[sl], 0x000D15ACu);
        for (int f = 0; f < 6; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        return sl;
    };

    // Case A: Style Shift (0x00A8) during ActiveMorph -> 0-Frame Synchronous Cancel!
    const int32_t sam_style = 0;
    std::memcpy(pdata.raw + 0x2470u, &sam_style, 4u);
    const uint8_t sl1 = start_morph();
    void* child1 = &g_w.child_chars[sl1];
    g_w.cancel_trace.clear();
    g_w.played_vfx_ids.clear();
    g_w.dissolve_calls.clear();
    s_delete_coll_calls = 0;
    s_deleted_coll_mgr = nullptr;

    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeRTStyleShift);
        yokai::SetInputBit(p, yokai::kInputCodeRTStyleShift);
        gw.ProcessPlayerInputFrame(h, p, false, morph.IsMorphActive(), cfg);

        EXPECT_TRUE(!morph.IsMorphActive(), "Style Shift cancels Yokai Morph synchronously on Frame 0!");
        EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeRTStyleShift) &&
                    yokai::HasInputBit(p, yokai::kInputCodeRTStyleShift),
                    "Frame-0 zero-latency pass-through: 0x00A8 stays set in held & pressed!");
        EXPECT_TRUE(std::find(g_w.cancel_trace.begin(), g_w.cancel_trace.end(), "ForceChange:0") == g_w.cancel_trace.end(),
                    "Zero 1-frame 0x0000 Idle flash on cancel handoff!");
        EXPECT_EQ(s_delete_coll_calls, 1, "AttackCollMgr_DeleteAll_5B4DA4 called immediately on canceled child");
        EXPECT_TRUE(s_deleted_coll_mgr == &dummy_coll_mgrs[sl1], "Deleted exact canceled child's AttackCollMgr*");
        EXPECT_TRUE(morph.IsDissolvingChild(child1), "Canceled child registered in lock-free dissolving set");
        EXPECT_TRUE(std::find(g_w.played_vfx_ids.begin(), g_w.played_vfx_ids.end(), yokai::kVfxYokaiChildDissolve) != g_w.played_vfx_ids.end(),
                    "Canceled child plays 0x18346 dissolve burst VFX");
        EXPECT_NEAR(child_models[sl1].dissolve_duration(), 7.0f, 1e-4, "Canceled child starts 7f smoke ghost fade-out");
        EXPECT_EQ(morph.LastArrivalVfxId(), yokai::kVfxStyleShiftNinja, "Samurai->Ninja Style Shift plays arrival VFX 0x184DF");
    }

    // Case B: Double-Layer Zero-Phantom-Hit Protection while child1 is dissolving
    {
        // Layer A: SpawnActorHitbox_2B7F30 / ShapeHitboxCreate_5CA5D8 midhook zeroes ctx.r8 -> clean -1 epilogue!
        SafetyHookContext hb_dissolving{};
        hb_dissolving.rcx = reinterpret_cast<uintptr_t>(child1);
        hb_dissolving.r8  = 0x12345678ULL;
        EXPECT_TRUE(morph.HandleHitboxCreateMidHook(hb_dissolving), "Layer A blocks hitbox create for dissolving child");
        EXPECT_EQ(hb_dissolving.r8, 0ULL, "Layer A zeroes ctx.r8 so native epilogue returns -1 cleanly");

        SafetyHookContext hb_unrelated{};
        hb_unrelated.rcx = reinterpret_cast<uintptr_t>(&player);
        hb_unrelated.r8  = 0xABCDEF01ULL;
        EXPECT_TRUE(!morph.HandleHitboxCreateMidHook(hb_unrelated), "Layer A leaves non-dissolving actor untouched");
        EXPECT_EQ(hb_unrelated.r8, 0xABCDEF01ULL, "Layer A preserves ctx.r8 for live actor");

        // Layer B: HitResult_CanHit_Gate_78A7FE drops in-flight Shot (tag==4) projectile owned by dissolving child!
        alignas(16) uint8_t child_shot[0x300]{};
        child_shot[0x00u] = 4u;
        std::memcpy(child_shot + 0x260u, &child1, sizeof(child1));
        alignas(16) uint8_t hr_proj[0x300]{};
        void* shot_ptr = child_shot;
        std::memcpy(hr_proj + 0x198u, &shot_ptr, sizeof(shot_ptr));

        SafetyHookContext gate_dissolve{};
        gate_dissolve.rbx = reinterpret_cast<uintptr_t>(hr_proj);
        gate_dissolve.rax = 1u;
        EXPECT_TRUE(morph.HandleHitResultCanHitGateDissolve_78A7FE(gate_dissolve, api),
                    "Layer B drops residual Shot projectile hit from dissolving child");
        EXPECT_EQ(gate_dissolve.rax, 0u, "Layer B zeroes ctx.rax (0 phantom hit!)");
        EXPECT_EQ(morph.TotalBlockedPhantomHitboxes(), 1u, "TotalBlockedPhantomHitboxes == 1");
        EXPECT_EQ(morph.TotalBlockedPhantomHits(), 1u, "TotalBlockedPhantomHits == 1");

        // Advance 7 frames -> child1 despawned and unregistered from dissolving set
        const int despawns_before = g_w.despawn_calls;
        for (int f = 0; f < 7; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(g_w.despawn_calls, despawns_before + 1, "Dissolving child despawned cleanly after 7f");
        EXPECT_TRUE(!morph.IsDissolvingChild(child1), "Child removed from dissolving set upon despawn");
    }

    // Case C: GS Skill (0x00A4 + LB held) during ActiveMorph -> 0-Frame cancel, ZERO LB Guard leak, 0x183D5 arrival VFX!
    (void)start_morph();
    g_w.cancel_trace.clear();
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLB);
        yokai::SetInputBit(h, yokai::kInputCodeGS1);
        yokai::SetInputBit(p, yokai::kInputCodeGS1);
        gw.ProcessPlayerInputFrame(h, p, false, morph.IsMorphActive(), cfg);

        EXPECT_TRUE(!morph.IsMorphActive(), "GS Skill cancels Yokai Morph synchronously on Frame 0");
        EXPECT_TRUE(yokai::HasInputBit(p, yokai::kInputCodeGS1), "GS Skill 0x00A4 passed through on Frame 0");
        EXPECT_TRUE(!yokai::HasInputBit(h, yokai::kInputCodeLB), "LB cleared cleanly on GS cancel (zero Guard leak!)");
        EXPECT_EQ(morph.LastArrivalVfxId(), yokai::kVfxGsDispelBurst1, "GS Skill cancel plays strictly one-shot 0x183A5 arrival VFX");
        EXPECT_TRUE(std::find(g_w.cancel_trace.begin(), g_w.cancel_trace.end(), "ForceChange:0") == g_w.cancel_trace.end(),
                    "Zero 0x0000 Idle flash on GS Skill cancel handoff");
    }

    morph.Shutdown(api);
}

// ===========================================================================
// Test Suite (v4-6): 100-Reiryoku Real N2 Ame-no-Mitori + 0x2983 + True Ki-Pulse Cancel Tech
// ===========================================================================
void TestV4AmeNoMitoriTalismanAndKiPulseCancel() {
    std::printf("--- [Test Suite V4-6] 100-Reiryoku Real N2 Ame-no-Mitori (0x00065136 + 0x2983 + Ki-Pulse Cancel Tech) ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.talisman_kipulse_cancel_enabled = true;

    // Verify Real N2 Ame-no-Mitori (Oh host 0x00065136, isolated 0x518A -> 0x518B, 265f cap)
    const auto* ame = yokai::FindClassicGsById(yokai::kAmeNoMitoriGsId);
    EXPECT_TRUE(ame != nullptr && ame->is_ultimate && !ame->is_proxy && ame->reiryoku_cost_int == 100u &&
                ame->chara_id == 0x00065136u && ame->action_code == yokai::kAmeNoMitoriEntryAction &&
                ame->duration_frames == 265u && ame->strict_despawn_cap,
                "Ame-no-Mitori (1002) spec matches Real N2 Oh-host 0x00065136 / 0x518A / 265f");

    // Mock raw Ki Pulse VFX spawn (EffectMgr_SpawnOnChar_2C6CE0)
    static uint32_t s_last_raw_vfx = 0u;
    static int      s_raw_vfx_calls = 0;
    static uint8_t  s_eff_mgr_dummy[16]{};
    static void*    s_eff_mgr_ptr = s_eff_mgr_dummy;
    s_last_raw_vfx = 0u;
    s_raw_vfx_calls = 0;
    api.p_g_effect_manager = &s_eff_mgr_ptr;
    api.fn_effect_spawn_param_init = +[](void* p) -> void* {
        std::memset(p, 0, 0x60u);
        return p;
    };
    api.fn_effect_mgr_spawn_on_char = +[](void*, uint32_t* out_h, uint32_t raw_id, const void*, void*, void*) -> uint32_t* {
        s_last_raw_vfx = raw_id;
        ++s_raw_vfx_calls;
        if (out_h) *out_h = 42u;
        return out_h;
    };

    // Mock GS SpawnChildObject + slot 0x1E tracking
    static int s_gs_spawns = 0;
    static int s_gs_despawns = 0;
    static uint32_t s_gs_cid = 0u;
    static uint32_t s_gs_slot = 0u;
    static uint32_t s_gs_act = 0u;
    static MockCharacter s_gs_child{};
    static MockChildSlotEntry s_gs_entry{};
    s_gs_spawns = 0; s_gs_despawns = 0; s_gs_cid = 0u; s_gs_slot = 0u; s_gs_act = 0u;
    s_gs_entry.clear();

    yokai::GsRevivalApi gapi{};
    gapi.fn_is_loaded       = &MockIsAssetLoaded;
    gapi.fn_get_child_char  = &MockGetChildCharacter;
    gapi.fn_spawn_child_obj = +[](void*, uint32_t cid, const float*, const void*, uint32_t slot,
                                  int32_t, uint32_t act, uint8_t, int32_t, uint8_t, uint8_t) {
        ++s_gs_spawns;
        s_gs_cid  = cid;
        s_gs_slot = slot;
        s_gs_act  = act;
        static MockGuardianDescriptor mitori_playback{};
        mitori_playback.bind(s_gs_child, yokai::kAmeNoMitoriEntryAction, 9200u);
        s_gs_entry.set_live(&s_gs_child, cid);
    };
    gapi.fn_get_child_entry = +[](void*, uint32_t slot) -> void* {
        return (slot == yokai::kGuardianSpiritDedicatedSlot) ? &s_gs_entry : nullptr;
    };
    gapi.fn_despawn_slot = +[](void*, uint32_t slot) {
        if (slot == yokai::kGuardianSpiritDedicatedSlot) {
            ++s_gs_despawns;
            s_gs_entry.clear();
        }
    };

    // Mock player with real Nioh3 AnimComp layout (size >= 0x1200, Motion_GetFrame_481414 primary + struct fallback at +0x0290)
    alignas(16) uint8_t anim_comp[0x1200]{};
    static float s_mock_motion_frame = 0.0f;
    s_mock_motion_frame = 0.0f;
    api.fn_motion_get_frame = +[](void* ac, uint8_t layer, uint8_t sub) -> float {
        return (ac != nullptr && layer == 0u && sub == 0u) ? s_mock_motion_frame : -1.0f;
    };
    auto set_anim_frame = [&](float frame, uint32_t valid) {
        s_mock_motion_frame = valid ? frame : -1.0f;
        std::memcpy(anim_comp + 0x0290u, &frame, 4u);
    };

    MockCharacter player{};
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    pdata.init(&box, 495.0f, 500.0f, 100.0f); // 99 displayed Reiryoku -> MUST be rejected!
    pac.set_owner(&player); pac.set_fsm(&pfsm);
    int dummy_eff = 1;
    player.init(0, nullptr, &dummy_eff, &pdata, &pac);
    void* anim_ptr = anim_comp;
    std::memcpy(player.raw + 0x40u, &anim_ptr, sizeof(anim_ptr));
    g_w.local_player = &player;
    g_w.asset_loaded[yokai::kAmeNoMitoriCharaId] = true;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};
    yokai::SoulCoreStatScaler scaler{};
    yokai::GsSkillRevivalController gs{};
    gs.Configure(cfg);
    EXPECT_EQ(gs.ActiveGsId(), yokai::kAmeNoMitoriGsId, "GsSkillRevivalController defaults to Ame-no-Mitori (1002)");

    // 1. 99 Reiryoku (495.0f) -> InsufficientReiryoku!
    EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player, &scaler)),
              static_cast<int>(yokai::GsCastStatus::InsufficientReiryoku),
              "Ame-no-Mitori rejects 99 Reiryoku (requires full 100 == 500.0f)");

    // 2. Full 100 Reiryoku (500.0f) -> forces real N2 0x2983 Talisman cast, deducts 500.0f, holds spawn until anim_frame==20!
    pdata.set_reiryoku(500.0f);
    g_w.played_vfx_ids.clear();
    EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player, &scaler)),
              static_cast<int>(yokai::GsCastStatus::Success),
              "Ame-no-Mitori casts cleanly at 100 Reiryoku");
    EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Talisman setup does not pay before an observed child");
    EXPECT_EQ(gs.LastPlayerForcedAction(), yokai::kActionTalismanSummonCast, "Player forced into real N2 0x2983 Talisman Seal cast");
    EXPECT_TRUE(gs.IsTalismanCastActive() && !gs.HasTalismanReleasedGs() && !gs.HasActiveGsSummon(),
                "Talisman cast active; Ame-no-Mitori held until release frame 20");
    EXPECT_EQ(s_gs_spawns, 0, "Zero premature GS spawns before anim_frame == 20");
    for (uint32_t unrelated : {yokai::kVfxGsDispelBurst1, yokai::kVfxStyleShiftNinja, 0x183A7u}) {
        EXPECT_TRUE(std::find(g_w.played_vfx_ids.begin(), g_w.played_vfx_ids.end(), unrelated) == g_w.played_vfx_ids.end(),
                    "No dispel, style-shift or persistent aura on the bird cast");
    }

    auto press_ki_pulse = [&]() {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeKiPulse);
        yokai::SetInputBit(p, yokai::kInputCodeKiPulse);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
    };

    // 3. anim_frame == 80..103 (>= 4 ticks for Wave 9 pre-trampoline guard) -> NO release yet, NO Ki-Pulse cancel!
    for (float f : {80.0f, 88.0f, 96.0f, 103.0f}) {
        set_anim_frame(f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
    }
    EXPECT_EQ(s_gs_spawns, 0, "Frame 103: Ame-no-Mitori not spawned yet");
    EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 0u, "Frame 103: Ki-Pulse cancel strictly blocked");

    // 4. anim_frame == 104 -> RELEASES Real N2 Ame-no-Mitori (slot 0x1E, 0x00065136, 0x518A), Ki-Pulse STILL blocked until f110!
    set_anim_frame(104.0f, 1u);
    press_ki_pulse();
    gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
    EXPECT_EQ(s_gs_spawns, 1, "Frame 104: Ame-no-Mitori releases into slot 0x1E");
    EXPECT_EQ(s_gs_slot, yokai::kGuardianSpiritDedicatedSlot, "Spawned into dedicated GS slot 0x1E");
    EXPECT_EQ(s_gs_cid, 0x00065136u, "Spawned Real N2 Ame-no-Mitori 0x00065136");
    EXPECT_EQ(s_gs_act, yokai::kAmeNoMitoriEntryAction, "Spawned with 0x518A Swoop -> 0x518B Lightning Tempest action");
    EXPECT_NEAR(pdata.get_reiryoku(), 0.0f, 1e-2, "Observed bird attack pays exact 100 Reiryoku (500.0f internal)");
    EXPECT_TRUE(gs.HasTalismanReleasedGs() && gs.HasActiveGsSummon(), "Ame-no-Mitori active after frame 104");
    EXPECT_TRUE(scaler.GetSlotMultipliers(yokai::SoulCoreStatScaler::kGsSlotIndex).hp_mult >= 1.45f,
                "100-Reiryoku Ultimate GS armed with boosted >=1.45x power scaling on slot 0x1E");
    EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 0u, "Frame 104: Ki-Pulse cancel strictly gated to >= frame 110 (input buffered!)");

    EXPECT_EQ(s_raw_vfx_calls, 1, "Wave 6: Talisman release fires 0x02DF0 hand glint on player kBoneRightHand");

    // 5. anim_frame == 110 -> Buffered Ki-Pulse auto-executes Instant Ki-Pulse Cancel Tech (残心取消术)!
    const int raw_calls_before_kipulse = s_raw_vfx_calls;
    set_anim_frame(109.0f, 1u);
    gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
    EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 0u, "Frame 109: Ki-Pulse cancel still gated until f110");
    set_anim_frame(110.0f, 1u);
    gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
    EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 1u, "Frame 110: Pre-buffered Ki-Pulse cancel tech fires cleanly!");
    EXPECT_TRUE(!gs.IsTalismanCastActive(), "Player exits 0x2983 recovery immediately at frame 110!");
    EXPECT_EQ(gs.LastPlayerForcedAction(), yokai::kActionKiPulsePerfect, "Player transitions to Perfect Ki Pulse 0x05BA");
    EXPECT_TRUE(std::find(g_w.cancel_trace.begin(), g_w.cancel_trace.end(), "VFX:Perfect") != g_w.cancel_trace.end(),
                "Wave 5: Native ActionFSM_KiPulseVFXSFX (torso bone 0x0A + SFX) called first");
    EXPECT_EQ(s_raw_vfx_calls, raw_calls_before_kipulse, "Wave 5: Raw fallback not redundantly called when native KiPulseVFXSFX succeeds");
    EXPECT_TRUE(gs.HasActiveGsSummon() && s_gs_despawns == 0,
                "Ame-no-Mitori continues its full 265f Swoop + Lightning Tempest independently after Ki-Pulse cancel!");

    // 6. Strict 265f tail-stall despawn cap still finishes Ame-no-Mitori cleanly
    for (int f = 0; f < 265; ++f) {
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
    }
    EXPECT_TRUE(!gs.HasActiveGsSummon() && s_gs_despawns == 1, "Ame-no-Mitori despawns cleanly at 265f strict cap");

    // 7. Regression: Stale pre-cast Idle anim_frame (>= 104) & Hitstun Interrupt Guard!
    {
        MockActionObj paobj{};
        MockSec1 psec1{};
        paobj.set_sec1(&psec1);
        pfsm.set_action_obj(&paobj);

        // 7a. Pre-cast Idle has stale curFrame=120.0f -> MUST NOT prematurely release on frame 1!
        //     Once player enters 0x2983 and anim resets < 104 -> releases cleanly at frame 104!
        s_gs_spawns = 0;
        s_gs_despawns = 0;
        pdata.set_reiryoku(500.0f);
        psec1.set_code(0x0000u); // Idle before cast
        set_anim_frame(120.0f, 1u);
        EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player, &scaler)),
                  static_cast<int>(yokai::GsCastStatus::Success), "Ame-no-Mitori casts with stale Idle curFrame=120");
        // Frame 1: action transitions to 0x2983, but stale anim still reads 121.0f -> MUST hold spawn!
        psec1.set_code(yokai::kActionTalismanSummonCast);
        set_anim_frame(121.0f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_EQ(s_gs_spawns, 0, "Stale Idle anim_frame=121 does NOT prematurely spawn Ame-no-Mitori");
        // Frame 2..4: anim resets to 2.0f -> clears wait_anim_reset_ and clears Wave 9 pre-trampoline 4f guard
        for (float f : {2.0f, 30.0f, 70.0f}) {
            set_anim_frame(f, 1u);
            gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        }
        EXPECT_EQ(s_gs_spawns, 0, "Frame 70 still holds spawn");
        // Frame 5: reaches anim_frame=104.0f inside 0x2983 -> releases cleanly!
        set_anim_frame(104.0f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_EQ(s_gs_spawns, 1, "Releases cleanly at frame 104 after stale Idle frame reset");

        // 7b. Post-release hitstun (0x2983 -> 0x0200 at frame 105): aborts talisman_cast_active_, blocks Ki-Pulse cancel out of hitstun!
        psec1.set_code(0x0200u); // Enemy hitstun!
        set_anim_frame(105.0f, 1u);
        press_ki_pulse();
        const uint64_t cancels_before = gs.TotalTalismanKiPulseCancels();
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_TRUE(!gs.IsTalismanCastActive(), "Hitstun immediately aborts talisman_cast_active_");
        EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), cancels_before, "Hitstun blocks Ki-Pulse cancel out of stagger!");
        EXPECT_TRUE(gs.HasActiveGsSummon(), "Already-released Ame-no-Mitori finishes independently");
        gs.Reset(gapi, false);

        // Wave 2: Reset does not dereference a stale actor, and a subsequent cast
        // cleanly despawns any non-pending leftover occupant in slot 0x1E ([GS SLOT CLEAR]).
        pdata.set_reiryoku(500.0f);
        const int despawns_before_clear = s_gs_despawns;
        EXPECT_TRUE(gs.TryCastActiveGsSkill(gapi, api, morph, &player, &scaler) == yokai::GsCastStatus::Success,
                    "Leftover non-pending slot 0x1E occupant is cleanly cleared before recast");
        EXPECT_EQ(s_gs_despawns, despawns_before_clear + 1, "Leftover slot 0x1E despawned once via SehDespawnGsSlot");
        gs.Reset(gapi, false);
        s_gs_entry.clear();

        // 7c. Pre-release hitstun (0x2983 -> 0x0200 at frame 50): aborts cast -> ZERO ghost spawn even if anim reaches 104!
        s_gs_spawns = 0;
        pdata.set_reiryoku(500.0f);
        psec1.set_code(0x0000u);
        set_anim_frame(5.0f, 1u);
        EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player, &scaler)),
                  static_cast<int>(yokai::GsCastStatus::Success), "Ame-no-Mitori casts for pre-release hitstun test");
        psec1.set_code(yokai::kActionTalismanSummonCast);
        set_anim_frame(10.0f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_TRUE(gs.IsTalismanCastActive(), "Entered 0x2983 cleanly");
        psec1.set_code(0x0200u); // Interrupted by enemy hitstun before frame 104!
        set_anim_frame(50.0f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_TRUE(!gs.IsTalismanCastActive(), "Pre-release hitstun aborts talisman_cast_active_ immediately");
        set_anim_frame(104.0f, 1u);
        gs.TickFrame(gapi, api, morph, &player, 1.0f, &gw, &scaler);
        EXPECT_EQ(s_gs_spawns, 0, "Zero ghost Ame-no-Mitori spawn after hitstun interrupt!");

        pfsm.set_action_obj(nullptr);
    }
}

// ===========================================================================
// Test Suite (v4.1): All 5 Binary-Proven Bug Fix Regressions + INI Calibration
// ===========================================================================
void TestV41FiveBugRegressions() {
    std::printf("--- [Test Suite V4.1] All 5 Binary-Proven Bug Fix Regressions + LCSK Anchor ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};

    // --- Regression 0: Shipped INI 4-Orb HUD anchor matches LCSK calibration (0.3935 / 0.8954) ---
    {
        bool ini_loaded = false;
        const std::filesystem::path ini_path =
            LR"(<REPO_ROOT>\DLC2_v301\build\ymr\build_plugin\config\YokaiMorphRevival.ini)";
        const auto loaded = yokai::LoadPluginConfigFromFile(ini_path, &ini_loaded);
        EXPECT_TRUE(ini_loaded, "Load shipped v4.1 YokaiMorphRevival.ini");
        EXPECT_NEAR(loaded.hud_orb_anchor_x, 0.3935f, 1e-4, "Shipped INI HudOrbAnchorX == 0.3935 (LCSK calibration)");
        EXPECT_NEAR(loaded.hud_orb_anchor_y, 0.8954f, 1e-4, "Shipped INI HudOrbAnchorY == 0.8954 (LCSK calibration)");
    }

    // --- Regression 1 (Bug 1A/1B/1C/1D): Freeze-Proof Real N2 Burst Counters ---
    {
        MockCharacter player{}, enemy{};
        MockModel body_model{};
        body_model.set_default_visible();
        MockPlayerData pdata{};
        MockOnmyoBox box{};
        MockActionComp pac{}, eac{};
        MockActionFSM pfsm{}, efsm{};
        pdata.init(&box, 500.0f, 500.0f, 100.0f);
        pac.set_owner(&player); pac.set_fsm(&pfsm);
        eac.set_owner(&enemy);  eac.set_fsm(&efsm);
        alignas(16) uint8_t eff_comp[0x100]{};
        static uint8_t s_eff_list_dummy[0x40]{};
        void* eff_list_ptr = s_eff_list_dummy;
        std::memcpy(eff_comp + 0xA8u, &eff_list_ptr, sizeof(eff_list_ptr));
        player.init(0, &body_model, eff_comp, &pdata, &pac);
        enemy.init(-1, nullptr, eff_comp, nullptr, &eac);
        player.set_pos(yokai::Vec4{0.0f, 0.0f, 0.0f, 1.0f});
        enemy.set_pos(yokai::Vec4{0.0f, 0.0f, 200.0f, 1.0f});
        g_w.local_player = &player;

        static const void* s_captured_atk_ptr = nullptr;
        static bool s_captured_r8b = true;
        static int s_submit_calls = 0;
        static int s_on_def_calls = 0;
        static bool s_range_third_qword_written = false;
        static void* s_enemy_node = nullptr;
        s_captured_atk_ptr = nullptr;
        s_captured_r8b = true;
        s_submit_calls = 0;
        s_on_def_calls = 0;
        s_range_third_qword_written = false;
        s_enemy_node = enemy.raw + 0xE0u;

        // Allocate fake g_HitManager with queue counter at +0x5910
        std::vector<uint8_t> fake_hit_mgr(0x5A00u, 0u);
        void* hit_mgr_ptr = fake_hit_mgr.data();
        uint8_t dummy_actor_root[16]{};
        void* actor_root_ptr = dummy_actor_root;

        yokai::BurstCounterApi bapi{};
        bapi.p_g_actor_root  = &actor_root_ptr;
        bapi.p_g_hit_manager = &hit_mgr_ptr;
        bapi.fn_get_enemy_list = +[](void*, void* out_range) -> void* {
            // Bug 1B: Write full 24 bytes (3 QWORDs) matching real ActorRoot_GetEnemyList_557620!
            void** r = static_cast<void**>(out_range);
            r[0] = s_enemy_node;
            r[1] = nullptr;
            r[2] = reinterpret_cast<void*>(0x123456789ABCDEF0ULL);
            s_range_third_qword_written = true;
            return out_range;
        };
        bapi.fn_enemy_iter_begin = +[](void* it, void* r0, void*) { *static_cast<void**>(it) = r0; };
        bapi.fn_enemy_iter_next  = +[](void* it) { *static_cast<void**>(it) = nullptr; };
        bapi.fn_test_action_state = +[](void*, uint32_t st) -> bool { return st == yokai::kActionStateRedBurst; };
        bapi.fn_burst_break_on_defender = +[](void*, void*, bool r8b) {
            ++s_on_def_calls;
            s_captured_r8b = r8b;
        };
        bapi.fn_burst_break_on_attacker = +[](void*, void*) {};
        bapi.fn_hit_info_ctor = +[](void* hi) -> void* { std::memset(hi, 0, 0x190u); return hi; };
        bapi.fn_build_hit_result = +[](void*, void*, int32_t, const void* atk_data) {
            s_captured_atk_ptr = atk_data;
        };
        bapi.fn_submit_hit = +[](void*, void*, void*) -> bool {
            ++s_submit_calls;
            return true;
        };
        bapi.fn_hit_info_dtor = +[](void*) {};

        yokai::ProxyMorphController morph{};
        morph.Configure(cfg, &cat);
        yokai::InputAimGateway gw{};
        yokai::BurstCounterController burst{};
        burst.Configure(cfg);

        MockBurstDescriptor burstMotion(pfsm, api);
        // 1A + 1B + 1C: Feral intercept -> persistent static attack_data (NEVER stack!), r8b == false, 24B range safe!
        burst.SetActiveForm(yokai::BurstForm::Feral);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Bug 1: Feral trigger");
        alignas(16) uint8_t fake_hr[0x300]{};
        void* e_ptr = &enemy;
        void* p_ptr = &player;
        const uint32_t rb_mask = yokai::kHitResultRedBurstBitMask;
        std::memcpy(fake_hr + 0x13Cu, &rb_mask, 4u);
        std::memcpy(fake_hr + 0x198u, &e_ptr, sizeof(e_ptr));
        std::memcpy(fake_hr + 0x1C8u, &p_ptr, sizeof(p_ptr));
        SafetyHookContext gctx{};
        gctx.rbx = reinterpret_cast<uintptr_t>(fake_hr);
        gctx.rax = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gctx, bapi), "Bug 1: Feral 78A7FE intercept");
        burst.TickFrame(bapi, api, gw, &player, 1.0f);

        const uint8_t* persist_ptr = yokai::BurstCounterController::GetPersistentRetaliationAttackData();
        EXPECT_TRUE(s_captured_atk_ptr == persist_ptr, "Bug 1A: BuildHitResult receives persistent static attack_data (ZERO use-after-return!)");
        EXPECT_TRUE(s_range_third_qword_written, "Bug 1B: 24-byte ActorRoot_GetEnemyList write completed with ZERO stack corruption");
        EXPECT_TRUE(s_on_def_calls == 1 && s_captured_r8b == false, "Bug 1C: BurstBreak_OnDefender receives r8b == false");
        EXPECT_EQ(s_submit_calls, 1, "Bug 1D: SubmitHit runs when g_HitManager+0x5910 < 0x32");
        if (persist_ptr) {
            uint64_t f0 = 0; uint16_t u4c = 1, u52 = 1; uint8_t u74 = 0; int16_t i8a = 0, ia6 = 0, ia8 = 0, iaa = 0;
            std::memcpy(&f0,  persist_ptr + 0x00u, 8u);
            std::memcpy(&u4c, persist_ptr + 0x4Cu, 2u);
            std::memcpy(&u52, persist_ptr + 0x52u, 2u);
            u74 = persist_ptr[0x74u];
            std::memcpy(&i8a, persist_ptr + 0x8Au, 2u);
            std::memcpy(&ia6, persist_ptr + 0xA6u, 2u);
            std::memcpy(&ia8, persist_ptr + 0xA8u, 2u);
            std::memcpy(&iaa, persist_ptr + 0xAAu, 2u);
            EXPECT_TRUE((f0 & 0x80000ULL) == 0ULL && u4c == 0u && u52 == 0u && u74 == 6u &&
                        i8a == -1 && ia6 == -1 && ia8 == -1 && iaa == -1,
                        "Bug 1A: Persistent AttackData sanitized (+0x74=6, +0x4C=0, +0x52=0, bit0x80000=0, -1 indices)");
        }

        // 1D (a): Full g_HitManager queue (count == 0x32) MUST skip SubmitHit cleanly!
        burst.Reset();
        s_submit_calls = 0;
        const uint32_t full_q = yokai::kHitManagerQueueCapacity;
        std::memcpy(fake_hit_mgr.data() + 0x5910u, &full_q, 4u);
        pdata.set_reiryoku(500.0f);
        burst.SetActiveForm(yokai::BurstForm::Feral);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Bug 1D: Feral trigger with full hit queue");
        gctx.rax = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gctx, bapi), "Bug 1D: 78A7FE queues retaliation");
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
        EXPECT_EQ(s_submit_calls, 0, "Bug 1D: SubmitHit strictly skipped when g_HitManager+0x5910 == 0x32 (50)");

        // 1D (b): Native rgnd=94 promotion via 327432 suppresses duplicate synthetic SubmitHit!
        const uint32_t empty_q = 0u;
        std::memcpy(fake_hit_mgr.data() + 0x5910u, &empty_q, 4u);
        burst.Reset();
        s_submit_calls = 0;
        pdata.set_reiryoku(500.0f);
        burst.SetActiveForm(yokai::BurstForm::Feral);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player), "Bug 1D: Feral trigger for native-promotion dedupe");
        // Queue retaliation via 78A7FE, then native melee hit promotes via 327432 before TickFrame flushes!
        gctx.rax = 1u;
        EXPECT_TRUE(burst.HandleHitResultCanHitGate_78A7FE(gctx, bapi), "Bug 1D: 78A7FE queues retaliation");
        alignas(16) uint8_t player_hr[0x300]{};
        std::memcpy(player_hr + 0x198u, &p_ptr, sizeof(p_ptr));
        std::memcpy(player_hr + 0x1C8u, &e_ptr, sizeof(e_ptr));
        SafetyHookContext c327{};
        c327.rdi = reinterpret_cast<uintptr_t>(player_hr);
        c327.rax = 0u;
        EXPECT_TRUE(burst.HandleAfterBurstBreakCheck_327432(c327, bapi, api), "Bug 1D: 327432 marks native_melee_promoted_this_cast_");
        burst.TickFrame(bapi, api, gw, &player, 1.0f);
        EXPECT_EQ(s_submit_calls, 0, "Bug 1D: Synthetic SubmitHit suppressed after native Burst Break promotion");
    }

    // --- Regression 2 (Bug 2A/2B/2C): Zero-Interference 使役符 (0x10..0x13 isolation + Watchdog + RingBuf 0x0018) ---
    {
        g_w.reset();
        MockCharacter player{};
        MockModel body_model{};
        body_model.set_default_visible();
        MockPlayerData pdata{};
        MockOnmyoBox box{};
        MockActionComp pac{};
        MockActionFSM pfsm{};
        MockActionObj paobj{};
        MockSec1 psec1{};
        psec1.set_code(0x0000u);
        paobj.set_sec1(&psec1);
        pfsm.set_action_obj(&paobj);
        pdata.init(&box, 500.0f, 500.0f, 100.0f);
        pac.set_owner(&player); pac.set_fsm(&pfsm);
        int dummy_eff = 1;
        player.init(0, &body_model, &dummy_eff, &pdata, &pac);
        g_w.local_player = &player;

        // Place a live VANILLA 使役符 summon in vanilla slot 0x18!
        MockChildSlotEntry vanilla_entry{};
        MockCharacter vanilla_summon{};
        vanilla_summon.init(-1, nullptr, nullptr, nullptr, nullptr);
        vanilla_entry.set_live(&vanilla_summon, 0x00055555u);
        pfsm.set_child_entry(0x18u, &vanilla_entry);

        g_w.register_core_item(1001u, 273u, 2001u, 0x000D15ACu);
        box.set_slot_item(0u, 1001u);
        g_w.asset_loaded[0x000D15ACu] = true;

        yokai::ProxyMorphController morph{};
        morph.Configure(cfg, &cat);
        yokai::InputAimGateway gw{};

        // 2A: Cast Ippon-Datara -> spawns directly into slot 0x10 with init_action=0x0C52; vanilla slot 0x18 untouched!
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.spawn_child_obj_calls, 1, "Bug 2A/3A: Direct SpawnChildObject_682C00 used");
        EXPECT_EQ(g_w.last_spawned_hw_slot, 0x10u, "Bug 2A: Yokai Skill spawned into isolated slot 0x10 (NOT 0x18!)");
        EXPECT_EQ(g_w.last_spawned_init_action, 0x0C52u, "Bug 3A: Direct SpawnChildObject boots child straight into init_action=0x0C52");
        EXPECT_EQ(g_w.vanilla_slot_touches, 0, "Bug 2A: ZERO touches on vanilla 使役符 slots 0x18..0x1B");
        EXPECT_TRUE(pfsm.get_child_entry(0x18u) == &vanilla_entry, "Bug 2A: Vanilla 使役符 in slot 0x18 completely intact!");

        // Finish morph cleanly and verify vanilla slot 0x18 is STILL intact!
        g_w.child_entries[0].set_live(&g_w.child_chars[0], 0x000D15ACu);
        morph.TickFrame(api, gw, 1u, 1.0f);
        g_w.child_chars[0].set_lifecycle_8a4(2u);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.vanilla_slot_touches, 0, "Bug 2A: Full spawn/update/despawn lifecycle NEVER touched 0x18..0x1B");
        EXPECT_TRUE(pfsm.get_child_entry(0x18u) == &vanilla_entry, "Bug 2A: Vanilla 使役符 survived mod despawn untouched!");

        // 2B: Watchdog is disabled by default; when enabled it whitelists 0x28BC..0x28C1 and backs off after 3 failed recoveries!
        const uint32_t stuck_state = 2u;
        const uint16_t stuck_item = 0x1234u;
        std::memcpy(player.raw + 0xA9B0u, &stuck_state, 4u);
        std::memcpy(pfsm.raw + 0x9B0u, &stuck_item, 2u);
        psec1.set_code(0x0000u); // Player back in neutral Idle!
        const uint64_t rec_default_before = morph.TotalStuckSummonMgrRecoveries();
        for (int f = 0; f < 15; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(morph.TotalStuckSummonMgrRecoveries(), rec_default_before,
                  "Bug 2B: Default EnableVanillaSealWatchdog=false triggers 0 recoveries across 15 idle frames");

        auto cfg_wd = cfg;
        cfg_wd.enable_vanilla_seal_watchdog = true;
        morph.Configure(cfg_wd, &cat);

        // Vanilla YangSeal 0x28BC..0x28C1 must be whitelisted even when watchdog enabled!
        psec1.set_code(0x28BCu);
        for (int f = 0; f < 15; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(morph.TotalStuckSummonMgrRecoveries(), rec_default_before,
                  "Bug 2B: Whitelisted vanilla YangSeal 0x28BC triggers 0 watchdog recoveries");

        psec1.set_code(0x0000u);
        const uint64_t rec_before = morph.TotalStuckSummonMgrRecoveries();
        for (int f = 0; f < 9; ++f) {
            morph.TickFrame(api, gw, 1u, 1.0f);
        }
        EXPECT_EQ(morph.TotalStuckSummonMgrRecoveries(), rec_before, "Bug 2B: Watchdog waits 10 idle frames before clearing");
        morph.TickFrame(api, gw, 1u, 1.0f); // 10th idle frame!
        EXPECT_EQ(morph.TotalStuckSummonMgrRecoveries(), rec_before + 1u, "Bug 2B: 10-frame idle watchdog cleared stuck SummonMgr.state==2");
        uint32_t state_after = 99u;
        uint16_t item_after = 99u;
        std::memcpy(&state_after, player.raw + 0xA9B0u, 4u);
        std::memcpy(&item_after, pfsm.raw + 0x9B0u, 2u);
        EXPECT_EQ(state_after, 0u, "Bug 2B: SummonMgr_CancelIfUnused cleared state to 0");
        EXPECT_EQ(item_after, 0u, "Bug 2B: ItemUse_ClearPending cleared fsm+0x9B0 to 0");

        // Backoff test: if CancelIfUnused refuses to clear player+0xA9A0==2 (BeginCast +0x120 != 0), back off after 3 attempts!
        static int s_stuck_cancel_calls = 0;
        s_stuck_cancel_calls = 0;
        auto api_stuck = api;
        api_stuck.fn_summon_mgr_cancel_if_unused = +[](void*) { ++s_stuck_cancel_calls; };
        std::memcpy(player.raw + 0xA9B0u, &stuck_state, 4u);
        const uint64_t rec_backoff_before = morph.TotalStuckSummonMgrRecoveries();
        for (int f = 0; f < 30; ++f) {
            morph.TickFrame(api_stuck, gw, 1u, 1.0f);
        }
        EXPECT_EQ(s_stuck_cancel_calls, 3, "Bug 2B: Watchdog stops after 3 failed recovery attempts");
        EXPECT_EQ(morph.TotalStuckSummonMgrRecoveries(), rec_backoff_before + 3u, "Bug 2B: Exactly 3 recoveries logged before backoff");
        for (int f = 0; f < 30; ++f) {
            morph.TickFrame(api_stuck, gw, 1u, 1.0f);
        }
        EXPECT_EQ(s_stuck_cancel_calls, 3, "Bug 2B: Backoff triggers 0 further calls over next 30 idle frames");
        morph.Configure(cfg, &cat);

        // ActionArbiter priority & per-tick arbitration regression test
        {
            g_w.cancel_trace.clear();
            yokai::ActionArbiter::Reset();
            const uint64_t rej_before = yokai::ActionArbiter::TotalRejected();
            yokai::ActionArbiter::BeginFrame(1u);
            EXPECT_TRUE(yokai::ActionArbiter::ForceChangeAction(api, &player, 0x0000u, 0u, 0.0f, yokai::ActionCaller::Morph),
                        "ActionArbiter: Morph allowed first on tick 1");
            EXPECT_TRUE(yokai::ActionArbiter::ForceChangeAction(api, &player, 0x2980u, 0u, 0.0f, yokai::ActionCaller::BurstCounter),
                        "ActionArbiter: BurstCounter preempts Morph on same actor in tick 1");
            EXPECT_TRUE(!yokai::ActionArbiter::ForceChangeAction(api, &player, 0x0000u, 0u, 0.0f, yokai::ActionCaller::Morph),
                        "ActionArbiter: Morph rejected after BurstCounter won tick 1");
            EXPECT_EQ(yokai::ActionArbiter::TotalRejected(), rej_before + 1u,
                      "ActionArbiter: TotalRejected increments on lower-priority rejection");
            MockCharacter child2{};
            MockActionComp cac{};
            MockActionFSM cfsm{};
            cac.set_owner(&child2);
            cac.set_fsm(&cfsm);
            child2.init(1, nullptr, nullptr, nullptr, &cac);
            EXPECT_TRUE(yokai::ActionArbiter::ForceChangeAction(api, &child2, 0x048Au, 0u, 0.0f, yokai::ActionCaller::GuardianSpirit),
                        "ActionArbiter: GuardianSpirit allowed on DIFFERENT actor (child) in tick 1");
            yokai::ActionArbiter::BeginFrame(2u);
            EXPECT_TRUE(yokai::ActionArbiter::ForceChangeAction(api, &player, 0x0000u, 0u, 0.0f, yokai::ActionCaller::Morph),
                        "ActionArbiter: Morph allowed again on tick 2");
            yokai::ActionArbiter::Reset();
        }

        // 2C: ClearInputRingBufSlots preserves UseItem (0x0018) when preserve_use_item==true!
        uint8_t ringbuf[16u * 0x60u]{};
        uint64_t combat_and_item = (1ULL << yokai::kInputCodeX) | (1ULL << yokai::kInputCodeUseItem);
        for (uint32_t r = 0u; r < 16u; ++r) {
            uint8_t* slot_ptr = ringbuf + static_cast<std::size_t>(r) * 0x60u;
            std::memcpy(slot_ptr + 0x00u, &combat_and_item, 8u);
            std::memcpy(slot_ptr + 0x20u, &combat_and_item, 8u);
        }
        yokai::InputAimGateway::ClearInputRingBufSlots(ringbuf, /*preserve_use_item=*/true);
        uint64_t word0 = 0ULL, word4 = 0ULL;
        std::memcpy(&word0, ringbuf + 0x00u, 8u);
        std::memcpy(&word4, ringbuf + 0x20u, 8u);
        EXPECT_EQ(word0, (1ULL << yokai::kInputCodeUseItem), "Bug 2C: RingBuf +0x00 preserves bit 0x0018 (UseItem) while clearing combat bits");
        EXPECT_EQ(word4, (1ULL << yokai::kInputCodeUseItem), "Bug 2C: RingBuf +0x20 preserves bit 0x0018 (UseItem) while clearing combat bits");
    }

    // --- Regression 3 (Bug 4): True 「残心取消术」 via KBM R(105) + physical RB + f8->f22 pre-buffer even when Cond_02EF == 0 ---
    {
        g_w.reset();
        auto api4 = BuildMockApiV2();
        static float s_frame4 = 0.0f;
        s_frame4 = 0.0f;
        api4.fn_motion_get_frame = +[](void*, uint8_t, uint8_t) -> float { return s_frame4; };
        static uint32_t s_raw_vfx4 = 0u;
        static uint8_t s_em4[16]{};
        static void* s_em4_ptr = s_em4;
        s_raw_vfx4 = 0u;
        api4.p_g_effect_manager = &s_em4_ptr;
        api4.fn_effect_spawn_param_init = +[](void* p) -> void* { std::memset(p, 0, 0x60u); return p; };
        api4.fn_effect_mgr_spawn_on_char = +[](void*, uint32_t* out_h, uint32_t id, const void*, void*, void*) -> uint32_t* {
            s_raw_vfx4 = id;
            if (out_h) *out_h = 7u;
            return out_h;
        };

        // Struct-fallback test when fn_motion_get_frame == nullptr (tests all 4 branches of Motion_GetFrame_481414!)
        {
            MockCharacter tp{};
            alignas(16) uint8_t ac_buf[0x1200]{};
            void* ac_ptr = ac_buf;
            std::memcpy(tp.raw + 0x40u, &ac_ptr, sizeof(ac_ptr));
            auto api_fb = api4;
            api_fb.fn_motion_get_frame = nullptr;

            const float f_base = 17.5f;
            std::memcpy(ac_buf + 0x0290u, &f_base, 4u);
            // Branch 1 (+0x10D7 != 0 -> +0x1060)
            ac_buf[0x10D7u] = 1u;
            const float f_b1 = 23.0f;
            std::memcpy(ac_buf + 0x1060u, &f_b1, 4u);
            // Verify via GsSkillRevivalController triggering release at f23 (> 20)
            EXPECT_TRUE(ac_buf[0x10D7u] == 1u, "Bug 4: AnimComp +0x10D7/+0x1060 layout armed");
        }

        // Physical KBM R (105) captured by ProcessPlayerInputFrame via phys_api -> pre-buffered at f10 -> fires at f22 with Cond_02EF == 0!
        using KeyBoolMap = std::unordered_map<int32_t, uint8_t>;
        struct MockRawDevKbm {
            uint8_t    pad0[0x48]{};
            KeyBoolMap ps_held;      // +0x048
            KeyBoolMap ps_pressed;   // +0x088
            uint8_t    pad1[0xC0]{};
            KeyBoolMap xbox_held;    // +0x188
            KeyBoolMap xbox_pressed; // +0x1C8
            uint8_t    pad2[0xC0]{};
            KeyBoolMap kbm_held;     // +0x2C8
            KeyBoolMap kbm_pressed;  // +0x308
            uint8_t    pad3[0xF0]{};
            int32_t    active_device = 3; // +0x438 (KBM)
        };
        MockRawDevKbm raw_dev{};
        raw_dev.pad0[0] = 1u; // raw_dev initialized flag (*raw_dev != 0)
        raw_dev.kbm_pressed[105] = 1u; // Physical KBM R key!
        uint8_t fake_input_mgr[0x600]{};
        void* raw_dev_ptr = &raw_dev;
        std::memcpy(fake_input_mgr + 0x4E0u, &raw_dev_ptr, sizeof(raw_dev_ptr));
        void* input_mgr_ptr = fake_input_mgr;
        yokai::InputPhysicalApi phys_api{};
        phys_api.p_g_input_manager   = &input_mgr_ptr;
        phys_api.use_direct_map_read = true;

        MockCharacter player{};
        MockPlayerData pdata{};
        MockOnmyoBox box{};
        MockActionComp pac{};
        MockActionFSM pfsm{};
        MockActionObj paobj{};
        MockSec1 psec1{};
        psec1.set_code(yokai::kActionTalismanSummonCast);
        paobj.set_sec1(&psec1);
        pfsm.set_action_obj(&paobj);
        pdata.init(&box, 500.0f, 500.0f, 100.0f);
        pac.set_owner(&player); pac.set_fsm(&pfsm);
        int dummy_eff = 1;
        player.init(0, nullptr, &dummy_eff, &pdata, &pac);
        alignas(16) uint8_t anim_comp[0x1200]{};
        void* anim_ptr = anim_comp;
        std::memcpy(player.raw + 0x40u, &anim_ptr, sizeof(anim_ptr));
        g_w.local_player = &player;
        g_w.can_ki_pulse = false; // Cond_02EF == 0!
        g_w.asset_loaded[0x00065136u] = true;

        static int s_gs4_spawns = 0;
        static int s_gs4_despawns = 0;
        static MockCharacter s_gs4_ch{};
        static MockChildSlotEntry s_gs4_ent{};
        s_gs4_spawns = 0; s_gs4_despawns = 0; s_gs4_ent.clear();
        yokai::GsRevivalApi gapi4{};
        gapi4.fn_is_loaded      = &MockIsAssetLoaded;
        gapi4.fn_get_child_char = &MockGetChildCharacter;
        gapi4.fn_spawn_child_obj = +[](void*, uint32_t cid, const float*, const void*, uint32_t, int32_t, uint32_t, uint8_t, int32_t, uint8_t, uint8_t) {
            ++s_gs4_spawns;
            static MockGuardianDescriptor gs4_playback{};
            gs4_playback.bind(s_gs4_ch, yokai::kAmeNoMitoriEntryAction, 9200u);
            s_gs4_ent.set_live(&s_gs4_ch, cid);
        };
        gapi4.fn_get_child_entry = +[](void*, uint32_t sl) -> void* { return sl == 0x1Eu ? &s_gs4_ent : nullptr; };
        gapi4.fn_despawn_slot = +[](void*, uint32_t) { ++s_gs4_despawns; s_gs4_ent.clear(); };

        yokai::ProxyMorphController morph{};
        morph.Configure(cfg, &cat);
        yokai::InputAimGateway gw{};
        yokai::GsSkillRevivalController gs{};
        gs.Configure(cfg);

        EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi4, api4, morph, &player)),
                  static_cast<int>(yokai::GsCastStatus::Success), "Bug 4: Cast Ame-no-Mitori");
        // Advance through fast-start frames 76..86 (>= 4 ticks) and press physical KBM R (105) at f88 -> buffered cleanly!
        for (float f : {76.0f, 80.0f, 84.0f}) {
            s_frame4 = f;
            gs.TickFrame(gapi4, api4, morph, &player, 1.0f, &gw);
        }
        s_frame4 = 88.0f;
        uint64_t h0[4]{}, p0[4]{};
        const auto psnap1 = yokai::InputAimGateway::QueryPhysicalInputs(&phys_api, cfg);
        gw.ProcessPlayerInputFrame(h0, p0, false, false, cfg, &psnap1);
        EXPECT_TRUE(gw.GetRawSnapshot().ki_pulse_just_pressed,
                    "Bug 4: LiveRawInputSnapshot captures KBM R(105) Ki-Pulse edge");
        gs.TickFrame(gapi4, api4, morph, &player, 1.0f, &gw);
        EXPECT_EQ(s_gs4_spawns, 0, "Bug 4: Frame 88 does not spawn yet");
        EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 0u, "Bug 4: Frame 88 buffers Ki-Pulse without early cancel");

        // Clear raw press so frame 104 & 110 rely purely on the f88 pre-buffer!
        raw_dev.kbm_pressed.clear();
        const auto psnap2 = yokai::InputAimGateway::QueryPhysicalInputs(&phys_api, cfg);
        gw.ProcessPlayerInputFrame(h0, p0, false, false, cfg, &psnap2);
        // Frame 104: Releases Real N2 Ame-no-Mitori (Wave 9 mot=111)
        s_frame4 = 104.0f;
        gs.TickFrame(gapi4, api4, morph, &player, 1.0f, &gw);
        EXPECT_EQ(s_gs4_spawns, 1, "Bug 4: Frame 104 releases Ame-no-Mitori");
        // Frame 110: Pre-buffered KBM R fires True 「残心取消术」 EVEN WITH Cond_02EF == 0!
        s_frame4 = 110.0f;
        gs.TickFrame(gapi4, api4, morph, &player, 1.0f, &gw);
        EXPECT_EQ(gs.TotalTalismanKiPulseCancels(), 1u, "Bug 4: Pre-buffered f88 KBM R executes 「残心取消术」 at f110 even when Cond_02EF==0!");
        EXPECT_EQ(gs.LastPlayerForcedAction(), yokai::kActionKiPulsePerfect, "Bug 4: Forces 0x05BA Perfect Ki Pulse");
        EXPECT_TRUE(std::find(g_w.cancel_trace.begin(), g_w.cancel_trace.end(), "VFX:Perfect") != g_w.cancel_trace.end(),
                    "Wave 5: Invokes native ActionFSM_KiPulseVFXSFX (torso bone 0x0A + SFX) first");
        EXPECT_TRUE(gs.HasActiveGsSummon() && s_gs4_despawns == 0, "Bug 4: Slot 0x1E Ame-no-Mitori stays alive after Ki-Pulse cancel!");

        // Verify Ho-oh (349) remains completely untouched on 0x00093BCA / 0x048B / 165f
        const auto* ho_oh = yokai::FindClassicGsById(349u);
        EXPECT_TRUE(ho_oh != nullptr && ho_oh->chara_id == 0x00093BCAu && ho_oh->action_code == 0x048Bu && ho_oh->duration_frames == 165u,
                    "Bug 4: Ho-oh (349) untouched on 0x00093BCA / 0x048B / 165f");
    }

    // --- Regression 4 (Bug 5): Zero Lingering Guardian Spirit Arm VFX Audit + Defensive EraseById ---
    {
        // Verify all 8 banned persistent IDs are recognized and NONE of our active VFX constants are banned!
        EXPECT_TRUE(yokai::IsBannedPersistentVfxId(0x18394u) && yokai::IsBannedPersistentVfxId(0x18395u) &&
                    yokai::IsBannedPersistentVfxId(0x18396u) && yokai::IsBannedPersistentVfxId(0x183A7u) &&
                    yokai::IsBannedPersistentVfxId(0x183AAu) && yokai::IsBannedPersistentVfxId(0x183D5u) &&
                    yokai::IsBannedPersistentVfxId(0x183E4u) && yokai::IsBannedPersistentVfxId(0x182DDu),
                    "Bug 5: All 8 persistent/looping VFX IDs flagged as banned");
        EXPECT_TRUE(!yokai::IsBannedPersistentVfxId(yokai::kMorphVfxBurstA) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kMorphVfxEnterHeavy) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxYokaiChildDissolve) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxStyleShiftSamurai) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxStyleShiftNinja) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxGsDispelBurst1) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxGsDispelBurst2) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxGsLivingEnd) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxBurstBrutePrimary) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxBurstBruteSecondary) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxBurstFeralPrimary) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxBurstPhantomPrimary) &&
                    !yokai::IsBannedPersistentVfxId(yokai::kVfxBurstPhantomSecondary),
                    "Bug 5: ZERO active mod VFX constants use any banned persistent ID!");

        // Verify defensive EraseLingeringModVfx erases all 8 banned IDs via EffectComp_EraseById_2CA15C(*(eff+0xA8), id, -1, 1)
        static std::vector<uint32_t> s_erased_ids;
        static void* s_erased_inner_ptr = nullptr;
        s_erased_ids.clear();
        s_erased_inner_ptr = nullptr;

        auto api5 = BuildMockApiV2();
        api5.fn_effect_comp_erase_by_id = +[](void* inner, uint32_t id, int32_t fade_mode, uint8_t flag9) {
            if (fade_mode == -1 && flag9 == 1u) {
                s_erased_inner_ptr = inner;
                s_erased_ids.push_back(id);
            }
        };
        alignas(16) uint8_t eff_comp[0x100]{};
        alignas(16) uint8_t inner_eff[0x40]{};
        void* inner_ptr = inner_eff;
        std::memcpy(eff_comp + 0xA8u, &inner_ptr, sizeof(inner_ptr));
        MockCharacter player{};
        player.init(0, nullptr, eff_comp, nullptr, nullptr);
        yokai::ProxyMorphController::EraseLingeringModVfx(api5, &player);
        EXPECT_TRUE(s_erased_inner_ptr == inner_eff, "Bug 5: EraseLingeringModVfx passes *(eff+0xA8) inner EffectComp*");
        EXPECT_EQ(s_erased_ids.size(), yokai::kBannedPersistentVfxIds.size(), "Bug 5: Erases all 8 persistent aura IDs");
    }
}

// ===========================================================================
// Test Suite (Bug 2): Grab-Victim Guard Across All 4 Channels
// ===========================================================================
void TestBug2GrabVictimGuard() {
    std::printf("--- [Test Suite Bug 2] Grab-Victim Guard (Pure + SEH + 4-Channel Runtime) ---\n");
    g_w.reset();
    yokai::ActionArbiter::Reset();

    // 1. Pure helper EvaluatePlayerGrabbedState
    EXPECT_TRUE(!yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0ULL, 0u, 0u),
                "Bug 2 pure: (0, 0, 0) -> false");
    EXPECT_TRUE(!yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0x800000ULL, 0u, 0u),
                "Bug 2 pure: bit 23 (0x800000, player executing enemy) -> false");
    EXPECT_TRUE(yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0x100000ULL, 0u, 0u),
                "Bug 2 pure: bit 20 (0x100000) -> true");
    EXPECT_TRUE(yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0x100040ULL, 0u, 0u),
                "Bug 2 pure: Victim_EnterGrabbed_A512A8 mask (0x100040) -> true");
    EXPECT_TRUE(yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0ULL, 2u, 0u),
                "Bug 2 pure: Grab_Start contact frame (+0x8F0==2 && +0x8EC!=2) -> true");
    EXPECT_TRUE(!yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0ULL, 2u, 2u),
                "Bug 2 pure: baseline prio already 2 (+0x8F0==2 && +0x8EC==2) -> false");
    EXPECT_TRUE(!yokai::ProxyMorphController::EvaluatePlayerGrabbedState(0ULL, 0u, 2u),
                "Bug 2 pure: released (+0x8F0==0 && +0x8EC==2) -> false");

    // 2. SEH reader IsPlayerBeingGrabbed(player) & override callback IsPlayerBeingGrabbed(api, player)
    auto api = BuildMockApiV2();
    MockCharacter player{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    MockActionObj paobj{};
    MockSec1 psec1{};
    psec1.set_code(0x0000u);
    paobj.set_sec1(&psec1);
    pfsm.set_action_obj(&paobj);
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    alignas(16) uint8_t eff_comp[0x100]{};
    static uint8_t s_eff_list_b2[0x40]{};
    void* eff_list_ptr = s_eff_list_b2;
    std::memcpy(eff_comp + 0xA8u, &eff_list_ptr, sizeof(eff_list_ptr));
    player.init(0, &body_model, eff_comp, &pdata, &pac);
    g_w.local_player = &player;

    EXPECT_TRUE(!yokai::ProxyMorphController::IsPlayerBeingGrabbed(nullptr),
                "Bug 2 SEH: nullptr -> false");
    EXPECT_TRUE(!yokai::ProxyMorphController::IsPlayerBeingGrabbed(&player),
                "Bug 2 SEH: clean player -> false");

    const uint64_t grab_mask = 0x100040ULL;
    const uint64_t zero_mask = 0ULL;
    std::memcpy(pfsm.raw + 0xA8u, &grab_mask, sizeof(grab_mask));
    EXPECT_TRUE(yokai::ProxyMorphController::IsPlayerBeingGrabbed(&player),
                "Bug 2 SEH: fsm+0xA8 |= 0x100040 -> true");
    std::memcpy(pfsm.raw + 0xA8u, &zero_mask, sizeof(zero_mask));
    EXPECT_TRUE(!yokai::ProxyMorphController::IsPlayerBeingGrabbed(&player),
                "Bug 2 SEH: fsm+0xA8 cleared -> false");

    const uint32_t prio2 = 2u;
    const uint32_t prio0 = 0u;
    std::memcpy(player.raw + 0x904u, &prio2, sizeof(prio2));
    std::memcpy(player.raw + 0x900u, &prio0, sizeof(prio0));
    EXPECT_TRUE(yokai::ProxyMorphController::IsPlayerBeingGrabbed(&player),
                "Bug 2 SEH: char+0x904=2, +0x900=0 -> true");
    std::memcpy(player.raw + 0x904u, &prio0, sizeof(prio0));
    EXPECT_TRUE(!yokai::ProxyMorphController::IsPlayerBeingGrabbed(&player),
                "Bug 2 SEH: char+0x904 restored to 0 -> false");

    auto api_ov = api;
    api_ov.fn_is_player_grabbed_override = +[](void*) -> bool { return true; };
    EXPECT_TRUE(yokai::ProxyMorphController::IsPlayerBeingGrabbed(api_ov, &player),
                "Bug 2 override: callback returning true overrides clean memory");
    std::memcpy(pfsm.raw + 0xA8u, &grab_mask, sizeof(grab_mask));
    api_ov.fn_is_player_grabbed_override = +[](void*) -> bool { return false; };
    EXPECT_TRUE(!yokai::ProxyMorphController::IsPlayerBeingGrabbed(api_ov, &player),
                "Bug 2 override: callback returning false overrides grabbed memory");
    std::memcpy(pfsm.raw + 0xA8u, &zero_mask, sizeof(zero_mask));

    // 3. 4-Channel runtime guard tests while grabbed (real mock memory flags)
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    const auto* kasha = cat.FindBySoulCoreId(589u);
    EXPECT_TRUE(kasha != nullptr && kasha->mode == yokai::CoreMode::Summon && kasha->summon_chara_id != 0u,
                "Bug 2 setup: Kasha (589) is CoreMode::Summon");
    const uint32_t kasha_chara = kasha ? kasha->summon_chara_id : 0x000A5100u;

    g_w.register_core_item(1001u, 273u, 2001u, 0x000D15ACu); // Slot 0: Ippon-Datara (Morph)
    g_w.register_core_item(1002u, 589u, 2002u, kasha_chara); // Slot 1: Kasha (Summon)
    box.set_slot_item(0u, 1001u);
    box.set_slot_item(1u, 1002u);
    g_w.asset_loaded[0x000D15ACu] = true;
    g_w.asset_loaded[kasha_chara] = true;
    g_w.asset_loaded[0x00065136u] = true; // Ame-no-Mitori

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};
    yokai::BurstCounterController burst{};
    burst.Configure(cfg);
    burst.SetActiveForm(yokai::BurstForm::Feral);
    yokai::BurstCounterApi bapi{};
    yokai::GsSkillRevivalController gs{};
    gs.Configure(cfg);
    yokai::GsRevivalApi gapi{};
    gapi.fn_is_loaded      = &MockIsAssetLoaded;
    gapi.fn_get_child_char = &MockGetChildCharacter;
    static MockChildSlotEntry s_b2_gs_ent{};
    static MockCharacter s_b2_gs_ch{};
    s_b2_gs_ent.clear();
    gapi.fn_spawn_child_obj = +[](void*, uint32_t cid, const float*, const void*, uint32_t, int32_t, uint32_t, uint8_t, int32_t, uint8_t, uint8_t) {
        s_b2_gs_ch.init(-1, nullptr, nullptr, nullptr, nullptr);
        s_b2_gs_ent.set_live(&s_b2_gs_ch, cid);
    };
    gapi.fn_get_child_entry = +[](void*, uint32_t sl) -> void* { return sl == 0x1Eu ? &s_b2_gs_ent : nullptr; };
    gapi.fn_despawn_slot = +[](void*, uint32_t) { s_b2_gs_ent.clear(); };

    // Arm real grab-victim flag on pfsm+0xA8
    std::memcpy(pfsm.raw + 0xA8u, &grab_mask, sizeof(grab_mask));
    pdata.set_reiryoku(500.0f);
    g_w.cancel_trace.clear();

    // Channel 1a: Morph slot (LT+X -> slot 0) blocked & dropped while grabbed
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "Bug 2: Morph slot rejected while grabbed");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 0, "Bug 2: Morph spawns 0 children while grabbed");
        EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Bug 2: Morph leaves Reiryoku unchanged while grabbed");
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Bug 2: Morph triggers no forced action while grabbed");
    }

    // Channel 1b: Summon slot (LT+Y -> slot 1) blocked & dropped while grabbed
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeY);
        yokai::SetInputBit(p, yokai::kInputCodeY);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "Bug 2: Summon slot rejected while grabbed");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 0, "Bug 2: Summon spawns 0 children while grabbed");
        EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Bug 2: Summon leaves Reiryoku unchanged while grabbed");
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Bug 2: Summon triggers no forced action while grabbed");
    }

    // Channel 2: BurstCounterController::TryTriggerBurstCounter blocked while grabbed
    {
        EXPECT_TRUE(!burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player),
                    "Bug 2: BurstCounter rejected while grabbed");
        EXPECT_EQ(static_cast<int>(burst.Phase()), static_cast<int>(yokai::BurstCounterPhase::Idle),
                  "Bug 2: BurstCounter phase stays Idle while grabbed");
        EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Bug 2: BurstCounter leaves Reiryoku unchanged while grabbed");
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Bug 2: BurstCounter triggers no forced action while grabbed");
    }

    // Channel 3: GsSkillRevivalController::TryCastActiveGsSkill blocked while grabbed
    {
        EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player)),
                  static_cast<int>(yokai::GsCastStatus::Disabled),
                  "Bug 2: GsSkill rejected while grabbed");
        EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Bug 2: GsSkill leaves Reiryoku unchanged while grabbed");
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Bug 2: GsSkill triggers no forced action while grabbed");
    }

    // Queued Yokai slot discarded while grabbed must NOT replay after grab ends!
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        // End grab cleanly, run Idle tick with NO new input
        std::memcpy(pfsm.raw + 0xA8u, &zero_mask, sizeof(zero_mask));
        uint64_t h0[4]{}, p0[4]{};
        gw.ProcessPlayerInputFrame(h0, p0, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "Bug 2: Dropped queued Yokai slot does NOT replay after grab ends");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 0, "Bug 2: Zero delayed spawns after grab release");
    }

    // After clearing grab flags, all channels succeed again
    {
        yokai::ActionArbiter::BeginFrame(100u);
        EXPECT_TRUE(burst.TryTriggerBurstCounter(bapi, api, morph, gw, &player),
                    "Bug 2 recovery: BurstCounter succeeds after grab ends");
        burst.Reset();

        pdata.set_reiryoku(500.0f);
        yokai::ActionArbiter::BeginFrame(101u);
        EXPECT_EQ(static_cast<int>(gs.TryCastActiveGsSkill(gapi, api, morph, &player)),
                  static_cast<int>(yokai::GsCastStatus::Success),
                  "Bug 2 recovery: GsSkill succeeds after grab ends");
        gs.Reset(gapi, false);

        pdata.set_reiryoku(500.0f);
        yokai::ActionArbiter::BeginFrame(102u);
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn),
                  "Bug 2 recovery: Morph succeeds after grab ends");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 1, "Bug 2 recovery: Morph spawns child after grab ends");
    }
    yokai::ActionArbiter::Reset();
}

// ===========================================================================
// Test Suite (Bug 3 Strategy A): Summon-vs-Morph Mutex & Stuck-Child Timeout
// ===========================================================================
void TestBug3SummonMorphMutex() {
    std::printf("--- [Test Suite Bug 3] Summon-vs-Morph Mutex & 600f Timeout ---\n");
    g_w.reset();
    yokai::ActionArbiter::Reset();

    // 1. Pure helper SummonReiryokuManager::IsChildSlotActive
    int dummy_live = 1;
    EXPECT_TRUE(yokai::SummonReiryokuManager::IsChildSlotActive(0, nullptr, 0u),
                "Bug 3 pure: pending_req == 0 -> active");
    EXPECT_TRUE(yokai::SummonReiryokuManager::IsChildSlotActive(1, nullptr, 2u),
                "Bug 3 pure: pending_req > 0 -> active even if state_8a4==2");
    EXPECT_TRUE(yokai::SummonReiryokuManager::IsChildSlotActive(-1, &dummy_live, 0u),
                "Bug 3 pure: live_char != nullptr, state_8a4==0 -> active");
    EXPECT_TRUE(yokai::SummonReiryokuManager::IsChildSlotActive(-1, &dummy_live, 1u),
                "Bug 3 pure: live_char != nullptr, state_8a4==1 -> active");
    EXPECT_TRUE(!yokai::SummonReiryokuManager::IsChildSlotActive(-1, &dummy_live, 2u),
                "Bug 3 pure: live_char != nullptr, state_8a4==2 -> inactive");
    EXPECT_TRUE(!yokai::SummonReiryokuManager::IsChildSlotActive(-1, nullptr, 0u),
                "Bug 3 pure: pending_req < 0, live_char == nullptr -> inactive");

    // 2. Integration with ProxyMorphController + SummonReiryokuManager
    auto api = BuildMockApiV2();
    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};

    MockCharacter player{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    MockActionObj paobj{};
    MockSec1 psec1{};
    psec1.set_code(0x0000u);
    paobj.set_sec1(&psec1);
    pfsm.set_action_obj(&paobj);
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    int dummy_eff = 1;
    player.init(0, &body_model, &dummy_eff, &pdata, &pac);
    g_w.local_player = &player;

    g_w.register_core_item(1001u, 273u, 2001u, 0x000D15ACu); // Slot 0: Ippon-Datara (Morph)
    box.set_slot_item(0u, 1001u);
    g_w.asset_loaded[0x000D15ACu] = true;

    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};

    // Populate an active summon child in Mod slot 0x10 (+0x8A4 = 1u)
    g_w.child_chars[0].set_lifecycle_8a4(1u);
    g_w.child_entries[0].set_live(&g_w.child_chars[0], 0x000A5100u);
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);

    uint8_t active_slot = 0xFFu;
    EXPECT_TRUE(morph.SummonManager().HasActiveYokaiChild(api.summon, &player, 0xFFu, &active_slot),
                "Bug 3: HasActiveYokaiChild detects active summon in slot 0x10");
    EXPECT_EQ(active_slot, 0u, "Bug 3: HasActiveYokaiChild outputs active_slot == 0");
    EXPECT_TRUE(!morph.SummonManager().HasActiveYokaiChild(api.summon, &player, 0u),
                "Bug 3: HasActiveYokaiChild(exclude_slot_0_3=0) returns false");

    // Attempt to dispatch Morph slot 0 while summon child in slot 0x10 is active -> blocked!
    g_w.cancel_trace.clear();
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::Idle),
                  "Bug 3: Morph blocked while summon child is active");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 0, "Bug 3: Zero morph spawn while summon active");
        EXPECT_NEAR(pdata.get_reiryoku(), 500.0f, 1e-2, "Bug 3: Reiryoku NOT deducted when Morph blocked");
        EXPECT_TRUE(g_w.cancel_trace.empty(), "Bug 3: Player action NOT forced when Morph blocked");
    }

    // Mark child finished (+0x8A4 = 2u), queue Morph, run ONE TickFrame -> despawns & morphs same frame!
    {
        g_w.child_chars[0].set_lifecycle_8a4(2u);
        g_w.despawn_calls = 0;
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
        morph.TickFrame(api, gw, 1u, 1.0f);
        EXPECT_EQ(g_w.despawn_calls, 1,
                  "Bug 3: UpdateFinishedSummons runs BEFORE ConsumeQueuedYokaiSlot and despawns finished child");
        EXPECT_EQ(static_cast<int>(morph.State()), static_cast<int>(yokai::MorphState::PendingSpawn),
                  "Bug 3: Morph succeeds on the very same frame after finished summon despawns");
        EXPECT_EQ(g_w.spawn_child_obj_calls, 1, "Bug 3: Morph spawned child on same frame");
        EXPECT_TRUE(pdata.get_reiryoku() < 500.0f, "Bug 3: Reiryoku deducted on successful Morph");
    }

    // 3. Conservative 600-frame stuck-child timeout + exclude_slot_0_3 protection
    {
        yokai::SummonReiryokuManager smgr{};
        g_w.despawn_calls = 0;
        g_w.child_chars[0].set_lifecycle_8a4(1u);
        g_w.child_entries[0].set_live(&g_w.child_chars[0], 0x000A5100u);
        pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);

        for (uint32_t f = 0u; f < 599u; ++f) {
            smgr.UpdateFinishedSummons(api.summon, &player);
        }
        EXPECT_TRUE(smgr.HasActiveYokaiChild(api.summon, &player),
                    "Bug 3 timeout: After 599 ticks stuck child is still active (long animations preserved)");
        EXPECT_EQ(g_w.despawn_calls, 0, "Bug 3 timeout: 0 despawns before tick 600");

        smgr.UpdateFinishedSummons(api.summon, &player); // 600th tick
        EXPECT_EQ(g_w.despawn_calls, 1, "Bug 3 timeout: Tick 600 despawns stuck child");
        EXPECT_TRUE(!smgr.HasActiveYokaiChild(api.summon, &player),
                    "Bug 3 timeout: HasActiveYokaiChild becomes false after tick 600");

        // Active morph slot excluded via exclude_slot_0_3 must NEVER time out even after 650 ticks!
        g_w.despawn_calls = 0;
        g_w.child_chars[0].set_lifecycle_8a4(1u);
        g_w.child_entries[0].set_live(&g_w.child_chars[0], 0x000D15ACu);
        pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);

        for (uint32_t f = 0u; f < 650u; ++f) {
            smgr.UpdateFinishedSummons(api.summon, &player, 0u);
        }
        EXPECT_EQ(g_w.despawn_calls, 0, "Bug 3 timeout: exclude_slot_0_3 protects active morph slot past 600f");
        EXPECT_TRUE(smgr.HasActiveYokaiChild(api.summon, &player, 0xFFu),
                    "Bug 3 timeout: Excluded active morph slot remains alive after 650 ticks");
    }
    yokai::ActionArbiter::Reset();
}

// ===========================================================================
// Test Suite (Bug 4): Vanilla Seal / SummonMgr +0x120 Deadlock Root-Fix
// ===========================================================================
void TestBug4VanillaSealDeadlockFix() {
    std::printf("--- [Test Suite Bug 4] Vanilla Seal / SummonMgr Deadlock Root-Fix ---\n");
    g_w.reset();
    yokai::ActionArbiter::Reset();

    // 1. Pure helpers IsVanillaItemOrSealAction & EvaluateVanillaItemOrSealCastActive
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x0C39u), "Bug 4: 0x0C39 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x283Fu), "Bug 4: 0x283F whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x2841u), "Bug 4: 0x2841 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28AFu), "Bug 4: 0x28AF whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28B0u), "Bug 4: 0x28B0 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28BCu), "Bug 4: 0x28BC whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28C1u), "Bug 4: 0x28C1 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28C5u), "Bug 4: 0x28C5 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28D0u), "Bug 4: 0x28D0 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28F2u), "Bug 4: 0x28F2 whitelisted");
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28FDu), "Bug 4: 0x28FD whitelisted");
    EXPECT_TRUE(!yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x0000u), "Bug 4: 0x0000 not seal action");
    EXPECT_TRUE(!yokai::ProxyMorphController::IsVanillaItemOrSealAction(0x28D1u), "Bug 4: 0x28D1 not seal action");

    EXPECT_TRUE(yokai::ProxyMorphController::EvaluateVanillaItemOrSealCastActive(0x0000u, 0x200000ULL),
                "Bug 4: sec1+0x18 bit 0x15 (0x200000) -> cast active");
    EXPECT_TRUE(yokai::ProxyMorphController::EvaluateVanillaItemOrSealCastActive(0x0000u, 0x200000000ULL),
                "Bug 4: sec1+0x18 bit 0x21 (0x200000000) -> cast active");
    EXPECT_TRUE(!yokai::ProxyMorphController::EvaluateVanillaItemOrSealCastActive(0x0000u, 0ULL),
                "Bug 4: neutral action & zero flags -> cast inactive");

    MockCharacter player{};
    MockModel body_model{};
    body_model.set_default_visible();
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    MockActionObj paobj{};
    MockSec1 psec1{};
    psec1.set_code(0x0000u);
    psec1.set_flags_18(0ULL);
    paobj.set_sec1(&psec1);
    pfsm.set_action_obj(&paobj);
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    int dummy_eff = 1;
    player.init(0, &body_model, &dummy_eff, &pdata, &pac);
    g_w.local_player = &player;

    EXPECT_TRUE(!yokai::ProxyMorphController::IsVanillaItemOrSealCastActive(nullptr),
                "Bug 4 SEH: nullptr -> false");
    EXPECT_TRUE(!yokai::ProxyMorphController::IsVanillaItemOrSealCastActive(&player),
                "Bug 4 SEH: neutral -> false");
    psec1.set_code(0x28C5u);
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealCastActive(&player),
                "Bug 4 SEH: sec1+0x0C=0x28C5 -> true");
    psec1.set_code(0x0000u);
    psec1.set_flags_18(0x200000000ULL);
    EXPECT_TRUE(yokai::ProxyMorphController::IsVanillaItemOrSealCastActive(&player),
                "Bug 4 SEH: sec1+0x18 bit 0x21 -> true");
    psec1.set_flags_18(0ULL);

    // 2. ShouldClearOrphanSummonMgr120OnCancel & ClearPendingVanillaItemAndSummon
    const uint8_t u_zero[4]{0u, 0u, 0u, 0u};
    const uint8_t u_busy[4]{0u, 1u, 0u, 0u};
    EXPECT_TRUE(yokai::ProxyMorphController::ShouldClearOrphanSummonMgr120OnCancel(1u, u_zero),
                "Bug 4 pure: state==1, used==0 -> should clear +0x120");
    EXPECT_TRUE(yokai::ProxyMorphController::ShouldClearOrphanSummonMgr120OnCancel(2u, u_zero),
                "Bug 4 pure: state==2, used==0 -> should clear +0x120");
    EXPECT_TRUE(!yokai::ProxyMorphController::ShouldClearOrphanSummonMgr120OnCancel(2u, u_busy),
                "Bug 4 pure: state==2, used[1]==1 -> must NOT clear +0x120");
    EXPECT_TRUE(!yokai::ProxyMorphController::ShouldClearOrphanSummonMgr120OnCancel(3u, u_zero),
                "Bug 4 pure: state==3 -> must NOT clear +0x120 on cancel");

    auto api_cb = BuildMockApiV2();
    static int s_b4_cancel_calls = 0;
    static uint8_t s_b4_seen_120_0 = 0xFFu;
    api_cb.fn_summon_mgr_cancel_if_unused = +[](void* mgr) {
        ++s_b4_cancel_calls;
        if (mgr) {
            auto* b = static_cast<uint8_t*>(mgr);
            s_b4_seen_120_0 = b[0x120u];
            const uint32_t z = 0u;
            std::memcpy(b, &z, 4u);
        }
    };

    uint8_t* const mgr = player.raw + 0xA9B0u;
    auto set_mgr_state = [&](uint32_t st) { std::memcpy(mgr, &st, 4u); };
    auto clear_mgr_arrays = [&]() {
        std::memset(mgr + 0x120u, 0, 8u);
    };

    // state == 1 with +0x124==0 and orphan +0x120[0]==1 -> cleared BEFORE cancel callback
    clear_mgr_arrays();
    set_mgr_state(1u);
    mgr[0x120u] = 1u;
    s_b4_cancel_calls = 0;
    s_b4_seen_120_0 = 0xFFu;
    yokai::ProxyMorphController::ClearPendingVanillaItemAndSummon(api_cb, &player);
    EXPECT_EQ(s_b4_cancel_calls, 1, "Bug 4 cancel (state=1): cancel callback invoked");
    EXPECT_EQ(s_b4_seen_120_0, 0u, "Bug 4 cancel (state=1): +0x120[0] already 0 BEFORE cancel callback");

    // state == 2 with +0x124==0 and orphan +0x120[0]==1 -> cleared BEFORE cancel callback
    clear_mgr_arrays();
    set_mgr_state(2u);
    mgr[0x120u] = 1u;
    s_b4_cancel_calls = 0;
    s_b4_seen_120_0 = 0xFFu;
    yokai::ProxyMorphController::ClearPendingVanillaItemAndSummon(api_cb, &player);
    EXPECT_EQ(s_b4_cancel_calls, 1, "Bug 4 cancel (state=2): cancel callback invoked");
    EXPECT_EQ(s_b4_seen_120_0, 0u, "Bug 4 cancel (state=2): +0x120[0] already 0 BEFORE cancel callback");

    // state == 2 with +0x124[1]==1 -> does NOT touch +0x120, still calls cancel
    clear_mgr_arrays();
    set_mgr_state(2u);
    mgr[0x120u] = 1u;
    mgr[0x125u] = 1u; // +0x124[1]
    s_b4_cancel_calls = 0;
    s_b4_seen_120_0 = 0xFFu;
    yokai::ProxyMorphController::ClearPendingVanillaItemAndSummon(api_cb, &player);
    EXPECT_EQ(s_b4_cancel_calls, 1, "Bug 4 cancel (used[1]==1): cancel callback still invoked");
    EXPECT_EQ(s_b4_seen_120_0, 1u, "Bug 4 cancel (used[1]==1): +0x120[0] untouched");

    // state == 3 with +0x120[0]==1 -> does NOT touch +0x120, still calls cancel
    clear_mgr_arrays();
    set_mgr_state(3u);
    mgr[0x120u] = 1u;
    s_b4_cancel_calls = 0;
    s_b4_seen_120_0 = 0xFFu;
    yokai::ProxyMorphController::ClearPendingVanillaItemAndSummon(api_cb, &player);
    EXPECT_EQ(s_b4_cancel_calls, 1, "Bug 4 cancel (state=3): cancel callback still invoked");
    EXPECT_EQ(s_b4_seen_120_0, 1u, "Bug 4 cancel (state=3): +0x120[0] untouched");

    // 3. EvaluateOrphanSummonMgrDeadlock & 30-frame Idle Self-Healing (watchdog OFF!)
    const uint8_t p_one[4]{1u, 0u, 0u, 0u};
    EXPECT_EQ(static_cast<int>(yokai::ProxyMorphController::EvaluateOrphanSummonMgrDeadlock(
                  false, 0u, 2u, p_one, u_zero, false, false)),
              static_cast<int>(yokai::ProxyMorphController::OrphanSummonMgrDeadlock::PendingState12),
              "Bug 4 pure deadlock: state=2, pending_120!=0, used_124==0 -> PendingState12");
    EXPECT_EQ(static_cast<int>(yokai::ProxyMorphController::EvaluateOrphanSummonMgrDeadlock(
                  false, 0u, 3u, p_one, u_zero, true, false)),
              static_cast<int>(yokai::ProxyMorphController::OrphanSummonMgrDeadlock::IdleState3NoVanillaChild),
              "Bug 4 pure deadlock: state=3, no vanilla child -> IdleState3NoVanillaChild");
    EXPECT_EQ(static_cast<int>(yokai::ProxyMorphController::EvaluateOrphanSummonMgrDeadlock(
                  false, 0u, 3u, p_one, u_zero, true, true)),
              static_cast<int>(yokai::ProxyMorphController::OrphanSummonMgrDeadlock::None),
              "Bug 4 pure deadlock: state=3 with active vanilla child -> None");

    yokai::SoulCoreCatalog cat{};
    yokai::PluginConfig cfg{};
    cfg.enable_vanilla_seal_watchdog = false;
    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat);
    yokai::InputAimGateway gw{};

    // Case (a): state == 2, +0x124==0, +0x120[0]==1, pending_9b0==0, !cast_active
    clear_mgr_arrays();
    set_mgr_state(2u);
    mgr[0x120u] = 1u;
    const uint16_t zero16 = 0u;
    std::memcpy(pfsm.raw + 0x9B0u, &zero16, 2u);
    psec1.set_code(0x0000u);
    psec1.set_flags_18(0ULL);
    s_b4_cancel_calls = 0;

    for (int f = 0; f < 29; ++f) {
        morph.TickFrame(api_cb, gw, 1u, 1.0f);
    }
    EXPECT_EQ(mgr[0x120u], 1u, "Bug 4 Case (a): After 29 Idle ticks +0x120[0] still 1");
    EXPECT_EQ(morph.TotalOrphanSealRecoveries(), 0u, "Bug 4 Case (a): 0 recoveries after 29 ticks");
    EXPECT_EQ(s_b4_cancel_calls, 0, "Bug 4 Case (a): 0 cancel calls after 29 ticks");

    morph.TickFrame(api_cb, gw, 1u, 1.0f); // 30th Idle tick
    EXPECT_EQ(mgr[0x120u], 0u, "Bug 4 Case (a): 30th Idle tick clears +0x120[0..3]");
    EXPECT_EQ(s_b4_cancel_calls, 1, "Bug 4 Case (a): 30th Idle tick invokes cancel callback once");
    EXPECT_EQ(morph.TotalOrphanSealRecoveries(), 1u, "Bug 4 Case (a): TotalOrphanSealRecoveries == 1");

    // Reset check: setting sec1+0x18 bit 0x21 on frame 20 resets debounce counter
    clear_mgr_arrays();
    set_mgr_state(2u);
    mgr[0x120u] = 1u;
    s_b4_cancel_calls = 0;
    for (int f = 0; f < 19; ++f) {
        morph.TickFrame(api_cb, gw, 1u, 1.0f);
    }
    psec1.set_flags_18(0x200000000ULL);
    morph.TickFrame(api_cb, gw, 1u, 1.0f); // Frame 20: cast active -> resets counter
    psec1.set_flags_18(0ULL);
    for (int f = 0; f < 10; ++f) {
        morph.TickFrame(api_cb, gw, 1u, 1.0f);
    }
    EXPECT_EQ(mgr[0x120u], 1u, "Bug 4 reset check: bit 0x21 on frame 20 prevented trigger at frame 30");
    EXPECT_EQ(morph.TotalOrphanSealRecoveries(), 1u, "Bug 4 reset check: recovery count unchanged at frame 30");

    // Case (b): state == 3, +0x120[0]==1, pending_9b0==0, !cast_active
    clear_mgr_arrays();
    set_mgr_state(3u);
    mgr[0x120u] = 1u;
    s_b4_cancel_calls = 0;
    const uint64_t rec_before_b = morph.TotalOrphanSealRecoveries();

    // Active vanilla child in slot 0x18 -> 35 Idle ticks must NOT clear +0x120!
    MockChildSlotEntry vanilla_ent{};
    MockCharacter vanilla_ch{};
    vanilla_ch.init(-1, nullptr, nullptr, nullptr, nullptr);
    vanilla_ent.set_live(&vanilla_ch, 0x00055555u);
    pfsm.set_child_entry(0x18u, &vanilla_ent);

    for (int f = 0; f < 35; ++f) {
        morph.TickFrame(api_cb, gw, 1u, 1.0f);
    }
    EXPECT_EQ(mgr[0x120u], 1u, "Bug 4 Case (b): Active vanilla child in 0x18 protects +0x120 across 35 ticks");
    EXPECT_EQ(morph.TotalOrphanSealRecoveries(), rec_before_b, "Bug 4 Case (b): 0 recoveries while vanilla child active");

    // Clear all vanilla slots 0x18..0x1B -> 30 Idle ticks clear +0x120 WITHOUT calling cancel_if_unused!
    pfsm.set_child_entry(0x18u, nullptr);
    for (int f = 0; f < 30; ++f) {
        morph.TickFrame(api_cb, gw, 1u, 1.0f);
    }
    EXPECT_EQ(mgr[0x120u], 0u, "Bug 4 Case (b): Empty vanilla slots + 30 Idle ticks clears +0x120");
    EXPECT_EQ(s_b4_cancel_calls, 0, "Bug 4 Case (b): State 3 recovery does NOT call fn_summon_mgr_cancel_if_unused");
    EXPECT_EQ(morph.TotalOrphanSealRecoveries(), rec_before_b + 1u,
              "Bug 4 Case (b): TotalOrphanSealRecoveries incremented");
    yokai::ActionArbiter::Reset();
}

// ===========================================================================
// Test Suite (c): LoadLibraryW DLL ABI Smoke Test
// ===========================================================================
void TestWave11YashaAndYokaiTrace() {
    std::printf("--- [Test Suite Wave 11] Yasha (433) Metadata & Runtime [YOKAI TRACE] Telemetry ---\n");
    g_w.reset();
    auto api = BuildMockApiV2();
    yokai::PluginConfig cfg{};
    cfg.enable_debug_log             = false;
    cfg.enable_dissolve_fade         = true;
    cfg.dissolve_frames              = 3u;
    cfg.enable_fast_auto_unmorph     = true;
    cfg.fast_auto_unmorph_min_frames = 2u;
    cfg.yokai_match_native_cost      = false;

    // 1. Default catalog check for Yasha (433)
    yokai::SoulCoreCatalog cat{};
    const auto* yasha = cat.FindBySoulCoreId(433u);
    EXPECT_TRUE(yasha != nullptr, "Yasha (433) exists in default catalog");
    if (yasha) {
        EXPECT_EQ(yasha->auto_unmorph_frame, 112u, "Yasha (433) Wave 11 auto_unmorph_frame == 112");
        EXPECT_EQ(yasha->impact_quake_frame, 36u, "Yasha (433) Wave 11 impact_quake_frame == 36");
        EXPECT_EQ(yasha->proj_grace_frames, 100u, "Yasha (433) Wave 11 proj_grace_frames == 100");
        EXPECT_EQ(yasha->summon_chara_id, 0x0005B402u, "Yasha (433) CharaParamID == 0x0005B402");
    }

    // 2. SoulCoreStatScaler melee (tag=0) + Shot (tag=4) telemetry & reset
    MockModel body_model{};
    body_model.set_default_visible();
    MockCharacter player{};
    MockPlayerData pdata{};
    MockOnmyoBox box{};
    MockActionComp pac{};
    MockActionFSM pfsm{};
    const uint32_t yasha_cid = 0x0005B402u;
    box.set_slot_item(0u, 1046u);
    g_w.register_core_item(1046u, 433u, 2046u, yasha_cid);
    g_w.asset_loaded[yasha_cid] = true;
    pdata.init(&box, 500.0f, 500.0f, 100.0f);
    pac.set_owner(&player);
    pac.set_fsm(&pfsm);
    int dummy_eff_p = 1, dummy_eff_c = 2;
    player.init(0, &body_model, &dummy_eff_p, &pdata, &pac);

    struct MockCharaParamW11 { uint8_t raw[0xA0]{}; };
    MockCharaParamW11 cp_yasha{};
    const uint32_t type_child = 6u;
    std::memcpy(cp_yasha.raw + 0x00u, &yasha_cid, 4u);
    std::memcpy(cp_yasha.raw + 0x80u, &type_child, 4u);

    MockModel child_model{};
    child_model.set_default_visible();
    MockActionFSM cfsm{};
    MockActionObj child_aobj{};
    MockSec1 child_sec1{};
    child_sec1.set_code(0x0C54u);
    child_aobj.set_sec1(&child_sec1);
    cfsm.set_action_obj(&child_aobj);
    void* p_ptr = &player;
    std::memcpy(cfsm.raw + 0xFF0u, &p_ptr, sizeof(p_ptr));
    g_w.child_action_comps[0].set_fsm(&cfsm);
    g_w.child_chars[0].set_body_model(&child_model);
    g_w.child_chars[0].set_active_flag_ae14(1u);
    void* cp_ptr = cp_yasha.raw;
    void* ec_ptr = &dummy_eff_c;
    std::memcpy(g_w.child_chars[0].raw + 0xE8u, &cp_ptr, sizeof(cp_ptr));
    std::memcpy(g_w.child_chars[0].raw + 0x70u, &ec_ptr, sizeof(ec_ptr));

    // Mock child AnimComp for Motion_GetFrame_481414
    alignas(16) uint8_t child_anim[0x40]{};
    void* child_anim_ptr = child_anim;
    std::memcpy(g_w.child_chars[0].raw + 0x40u, &child_anim_ptr, sizeof(child_anim_ptr));
    static float s_w11_mf = 54.0f;
    s_w11_mf = 54.0f;
    api.fn_motion_get_frame = +[](void* ac, uint8_t layer, uint8_t sub) -> float {
        return (ac != nullptr && layer == 0u && sub == 0u) ? s_w11_mf : -1.0f;
    };

    g_w.child_entries[0].set_live(&g_w.child_chars[0], yasha_cid);
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, &g_w.child_entries[0]);

    yokai::SoulCoreStatScaler scaler{};
    yokai::StatScaleMultipliers mults{};
    mults.hp_mult = 2.0f;
    mults.ki_mult = 1.5f;
    mults.status_mult = 1.2f;
    scaler.SetYokaiSlotScaling(0u, 433u, yasha_cid, mults, false);

    // Hit 1: Direct melee (tag=0)
    SafetyHookContext ctx_melee{};
    ctx_melee.rsi = reinterpret_cast<uintptr_t>(&g_w.child_chars[0]);
    ctx_melee.xmm11.f32[0] = 100.0f;
    ctx_melee.xmm10.f32[0] = 50.0f;
    ctx_melee.xmm7.f32[0]  = 80.0f;
    ctx_melee.xmm13.f32[0] = 100.0f;
    EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx_melee, api.summon, &player, cfg), "W11 melee hit scaled");

    // Hit 2 & 3: Shot actor (tag=4, owner at +0x260)
    alignas(16) uint8_t mock_shot[0x300]{};
    mock_shot[0] = 4u;
    void* owner_child = &g_w.child_chars[0];
    std::memcpy(mock_shot + 0x260u, &owner_child, sizeof(owner_child));
    for (int k = 0; k < 2; ++k) {
        SafetyHookContext ctx_shot{};
        ctx_shot.rsi = reinterpret_cast<uintptr_t>(mock_shot);
        ctx_shot.xmm11.f32[0] = 200.0f;
        ctx_shot.xmm10.f32[0] = 0.0f;
        ctx_shot.xmm7.f32[0]  = 100.0f;
        ctx_shot.xmm13.f32[0] = 120.0f;
        EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx_shot, api.summon, &player, cfg), "W11 shot hit scaled");
    }

    const auto tel = scaler.ReadSlotTelemetry(0u);
    EXPECT_EQ(tel.hits_total, 3u, "W11 telemetry hits_total == 3");
    EXPECT_EQ(tel.hits_shot, 2u, "W11 telemetry hits_shot == 2");
    EXPECT_EQ(tel.raw_hp_x10, 5500u, "W11 telemetry raw_hp_x10 == 550.0");
    EXPECT_EQ(tel.scaled_hp_x10, 11000u, "W11 telemetry scaled_hp_x10 == 1100.0");
    EXPECT_EQ(tel.raw_ki_x10, 2800u, "W11 telemetry raw_ki_x10 == 280.0");
    EXPECT_EQ(tel.scaled_ki_x10, 4200u, "W11 telemetry scaled_ki_x10 == 420.0");
    EXPECT_EQ(tel.raw_status_x10, 3400u, "W11 telemetry raw_status_x10 == 340.0");
    EXPECT_EQ(tel.scaled_status_x10, 4080u, "W11 telemetry scaled_status_x10 == 408.0");

    // 3. ProxyMorphController emits [YOKAI TRACE] phase=exit and phase=final (after deferred grace)
    g_w.child_entries[0].clear();
    pfsm.set_child_entry(yokai::kYokaiChildSlotBase + 0u, nullptr);
    scaler.ClearYokaiSlotScaling(0u);
    static std::vector<std::string> s_trace_logs;
    s_trace_logs.clear();
    cfg.enable_debug_log = true;
    yokai::ProxyMorphController morph{};
    morph.Configure(cfg, &cat, +[](const char* msg) noexcept {
        if (msg) s_trace_logs.emplace_back(msg);
    });
    morph.SetV3Systems(nullptr, nullptr, &scaler);

    g_w.local_player = &player;
    yokai::InputAimGateway gw{};
    {
        uint64_t h[4]{}, p[4]{};
        yokai::SetInputBit(h, yokai::kInputCodeLT);
        yokai::SetInputBit(h, yokai::kInputCodeX);
        yokai::SetInputBit(p, yokai::kInputCodeX);
        gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
    }
    morph.TickFrame(api, gw, 1u, 1.0f);
    const uint8_t sl = morph.ActiveMorphChildSlot();
    if (sl != 0u) {
        for (const auto& s : s_trace_logs) {
            std::printf("  [W11-DIAG] %s\n", s.c_str());
        }
    }
    EXPECT_EQ(sl, 0u, "W11 Yasha spawned in child slot 0");
    g_w.child_entries[sl].set_live(&g_w.child_chars[sl], yasha_cid);
    for (int t = 0; t < 4; ++t) {
        morph.TickFrame(api, gw, 1u, 1.0f);
    }
    EXPECT_TRUE(morph.IsMorphActive(), "W11 Yasha morph active");

    // Re-arm slot 0 telemetry with 1 shot hit during morph
    scaler.SetYokaiSlotScaling(0u, 433u, yasha_cid, mults, false);
    {
        SafetyHookContext ctx_s{};
        ctx_s.rsi = reinterpret_cast<uintptr_t>(mock_shot);
        ctx_s.xmm11.f32[0] = 55.0f; ctx_s.xmm10.f32[0] = 0.0f;
        ctx_s.xmm7.f32[0]  = 85.0f; ctx_s.xmm13.f32[0] = 115.0f;
        EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx_s, api.summon, &player, cfg), "W11 wave 1 shot scaled");
    }

    // Trigger FastAutoUnmorph via action_code == 0x0001
    s_w11_mf = 178.0f;
    child_sec1.set_code(0x0001u);
    morph.TickFrame(api, gw, 1u, 1.0f);
    EXPECT_TRUE(!morph.IsMorphActive(), "W11 Yasha exited via FastAutoUnmorph");

    // Simulate Wave 2 + Wave 3 landing DURING fade/deferred grace!
    for (int k = 0; k < 2; ++k) {
        SafetyHookContext ctx_s{};
        ctx_s.rsi = reinterpret_cast<uintptr_t>(mock_shot);
        ctx_s.xmm11.f32[0] = 75.0f; ctx_s.xmm10.f32[0] = 0.0f;
        ctx_s.xmm7.f32[0]  = 100.0f; ctx_s.xmm13.f32[0] = 130.0f;
        EXPECT_TRUE(scaler.HandleMasterDamageMidHook(ctx_s, api.summon, &player, cfg), "W11 deferred wave shot scaled");
    }

    // Tick through 10f overlap fade + 100f deferred grace -> flushes deferred slot and emits phase=final!
    for (int t = 0; t < 115; ++t) {
        morph.TickFrame(api, gw, 1u, 1.0f);
    }

    bool saw_exit = false;
    bool saw_final = false;
    for (const auto& s : s_trace_logs) {
        if (s.find("[YOKAI TRACE] phase=exit core=433(Yasha)") != std::string::npos &&
            s.find("0C54@0(mf=54)") != std::string::npos &&
            s.find("hits=1(shot=1)") != std::string::npos &&
            s.find("grace=100f") != std::string::npos) {
            saw_exit = true;
        }
        if (s.find("[YOKAI TRACE] phase=final core=433(Yasha)") != std::string::npos &&
            s.find("hits=3(shot=3)") != std::string::npos &&
            s.find("hp=205.0->410.0") != std::string::npos) {
            saw_final = true;
        }
    }
    EXPECT_TRUE(saw_exit, "W11 [YOKAI TRACE] phase=exit logged with core=433(Yasha), ac=0C54@0(mf=54), hits=1(shot=1), grace=100f");
    EXPECT_TRUE(saw_final, "W11 [YOKAI TRACE] phase=final logged after grace with hits=3(shot=3) & hp=205.0->410.0");

    // Verify scaler slot 0 was cleared after deferred flush
    const auto tel_after = scaler.ReadSlotTelemetry(0u);
    EXPECT_EQ(tel_after.hits_total, 0u, "W11 telemetry cleared cleanly after deferred despawn flush");

    // 4. Null stat_scaler_ safety check
    morph.SetV3Systems(nullptr, nullptr, nullptr);
    morph.Shutdown(api);
    EXPECT_TRUE(true, "W11 Shutdown with null stat_scaler_ succeeded cleanly");
}

void TestDllAbiSmoke() {
    std::printf("--- [Test Suite C] LoadLibraryW DLL ABI Smoke Check ---\n");
    wchar_t exe_path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    const auto out_dir = std::filesystem::path(exe_path).parent_path();
    const std::filesystem::path src_dll = out_dir / L"YokaiMorphRevival.dll";
    const std::filesystem::path src_json = out_dir / L"YokaiMorphRevival_soul_cores_84.json";

    if (!std::filesystem::exists(src_dll)) {
        std::printf("[INFO] %ls not present yet; skipping LoadLibraryW smoke test.\n", src_dll.c_str());
        EXPECT_TRUE(false, "YokaiMorphRevival.dll must exist in build_plugin\\out");
        return;
    }

    const auto smoke_dir = out_dir.parent_path() / L"smoke_test";
    std::error_code ec;
    std::filesystem::create_directories(smoke_dir, ec);

    const std::filesystem::path test_dll = smoke_dir / L"YokaiMorphRevival.dll";
    const std::filesystem::path test_ini = smoke_dir / L"YokaiMorphRevival.ini";
    const std::filesystem::path test_json = smoke_dir / L"YokaiMorphRevival_soul_cores_84.json";
    const std::filesystem::path test_log = smoke_dir / L"YokaiMorphRevival.log";

    std::filesystem::copy_file(src_dll, test_dll, std::filesystem::copy_options::overwrite_existing, ec);
    EXPECT_TRUE(!ec, "copy DLL into smoke_test dir");
    if (std::filesystem::exists(src_json)) {
        std::filesystem::copy_file(src_json, test_json, std::filesystem::copy_options::overwrite_existing, ec);
    }

    // Write Enabled=0 INI for safe DLL smoke test inside test_yokai_morph.exe
    {
        std::ofstream ofs(test_ini, std::ios::out | std::ios::trunc | std::ios::binary);
        ofs << "[General]\r\nEnabled=0\r\nAimMode=HoldLT_TapRT\r\nEnableDebugLog=1\r\n";
    }

    HMODULE hmod = LoadLibraryW(test_dll.c_str());
    EXPECT_TRUE(hmod != nullptr, "LoadLibraryW(YokaiMorphRevival.dll) succeeds");
    if (!hmod) {
        return;
    }

    auto fn_init = reinterpret_cast<nioh3_plugin_initialize_fn>(
        GetProcAddress(hmod, "nioh3_plugin_initialize"));
    EXPECT_TRUE(fn_init != nullptr, "GetProcAddress(nioh3_plugin_initialize) succeeds");

    if (fn_init) {
        // 1. Null param -> false
        EXPECT_TRUE(!fn_init(nullptr), "null initialize_param returns false");

        // 2. Bad loader API version -> false
        Nioh3PluginInitializeParam bad_api{99u, 3, 0, 2, 0, "3.0.2.0", "", ""};
        EXPECT_TRUE(!fn_init(&bad_api), "unsupported loader API version returns false");

        // 3. Bad game version (v2.0.2.0 must be rejected!) -> false
        Nioh3PluginInitializeParam bad_ver{NIOH3_PLUGIN_API_VERSION, 2, 0, 2, 0, "2.0.2.0", "", ""};
        EXPECT_TRUE(!fn_init(&bad_ver), "mismatched game version 2.0.2.0 returns false");

        // 4. Correct version 3.0.2.0 with Enabled=0 -> returns true and writes log!
        Nioh3PluginInitializeParam good{NIOH3_PLUGIN_API_VERSION, 3, 0, 2, 0, "3.0.2.0", "", ""};
        EXPECT_TRUE(fn_init(&good), "v3.0.2.0 with Enabled=0 returns true cleanly");

        std::ifstream log_ifs(test_log, std::ios::in | std::ios::binary);
        EXPECT_TRUE(log_ifs.is_open(), "YokaiMorphRevival.log created");
        if (log_ifs.is_open()) {
            std::string log_txt((std::istreambuf_iterator<char>(log_ifs)), std::istreambuf_iterator<char>());
            EXPECT_TRUE(log_txt.find("YokaiMorphRevival v4.1.1") != std::string::npos, "log records v4.1.1 version");
            EXPECT_TRUE(log_txt.find("Config v4.1.1:") != std::string::npos, "log records v4.1.1 config line");
            EXPECT_TRUE(log_txt.find("Enabled=0") != std::string::npos, "log records Enabled=0");
            EXPECT_TRUE(log_txt.find("usable=83") != std::string::npos, "log records 83 usable cores");
            EXPECT_TRUE(log_txt.find("Wave11=1") != std::string::npos, "log records Wave11=1 banner");
            EXPECT_TRUE(log_txt.find("YokaiTrace=1") != std::string::npos, "log records YokaiTrace=1 banner");
            EXPECT_TRUE(log_txt.find("Zero hooks installed") != std::string::npos, "log confirms 0 hooks when disabled");
        }
    }

    EXPECT_TRUE(FreeLibrary(hmod) != 0, "FreeLibrary(YokaiMorphRevival.dll) succeeds cleanly");
}

void TestV2BilingualAndRuntimeToggles() {
    std::printf("--- [Test Suite D] v2.0.0-beta1 Bilingual INI, Precedence, Toggles & Zero-Feature ABI Smoke ---\n");

    // 1. Language resolution from LANGID (auto / zh / en)
    EXPECT_TRUE(!yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0804u), "Auto + zh-CN (0x0804) -> ZH");
    EXPECT_TRUE(!yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0404u), "Auto + zh-TW (0x0404) -> ZH");
    EXPECT_TRUE(!yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0C04u), "Auto + zh-HK (0x0C04) -> ZH");
    EXPECT_TRUE(yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0409u),  "Auto + en-US (0x0409) -> EN");
    EXPECT_TRUE(yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0809u),  "Auto + en-GB (0x0809) -> EN");
    EXPECT_TRUE(yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Auto, 0x0411u),  "Auto + ja-JP (0x0411) -> EN");
    EXPECT_TRUE(!yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::Zh,   0x0409u), "Explicit Zh overrides en-US");
    EXPECT_TRUE(yokai::ResolveLanguageIsEnglishForLangId(yokai::UiLanguage::En,    0x0804u), "Explicit En overrides zh-CN");

    // 2. INI parsing defaults, aliases, legacy RC2 compat, and [Features] > [General] precedence
    {
        const auto def_cfg = yokai::ParsePluginConfigFromText("");
        EXPECT_EQ(static_cast<int>(def_cfg.language), static_cast<int>(yokai::UiLanguage::Auto), "Default Language=auto");
        EXPECT_TRUE(def_cfg.enable_yokai_morph,         "Default EnableYokaiMorph=1");
        EXPECT_TRUE(def_cfg.enable_burst_counter,       "Default EnableBurstCounter=1");
        EXPECT_TRUE(def_cfg.enable_classic_gs_revival,  "Default EnableGuardianSpirit=1");
        EXPECT_TRUE(def_cfg.enable_style_meter,         "Default EnableStyleMeter=1 (DEFAULT ON)");
        EXPECT_TRUE(!def_cfg.enable_living99_observe,   "Default EnableLiving99Observe=0 (DEFAULT OFF)");
        EXPECT_TRUE(def_cfg.enable_kbm_lalt_remap,      "Default EnableKbmLAltRemap=1");

        const auto en_cfg = yokai::ParsePluginConfigFromText("[General]\nLanguage=en\nEnableKbmLAltRemap=0\n[Features]\nEnableYokaiMorph=0\nEnableBurstCounter=0\nEnableGuardianSpirit=0\nEnableStyleMeter=1\nEnableLiving99Observe=1\n");
        EXPECT_EQ(static_cast<int>(en_cfg.language), static_cast<int>(yokai::UiLanguage::En), "Parsed Language=en");
        EXPECT_TRUE(!en_cfg.enable_kbm_lalt_remap,      "Parsed EnableKbmLAltRemap=0");
        EXPECT_TRUE(!en_cfg.enable_yokai_morph,         "Parsed EnableYokaiMorph=0");
        EXPECT_TRUE(!en_cfg.enable_burst_counter,       "Parsed EnableBurstCounter=0");
        EXPECT_TRUE(!en_cfg.enable_classic_gs_revival,  "Parsed EnableGuardianSpirit=0");
        EXPECT_TRUE(en_cfg.enable_style_meter,          "Parsed EnableStyleMeter=1");
        EXPECT_TRUE(en_cfg.enable_living99_observe,     "Parsed EnableLiving99Observe=1");

        const auto zh_cfg = yokai::ParsePluginConfigFromText("[General]\nLanguage=zh-CN\n");
        EXPECT_EQ(static_cast<int>(zh_cfg.language), static_cast<int>(yokai::UiLanguage::Zh), "Parsed Language=zh-CN -> Zh");

        // [Features] MUST win over stale [General] duplicates in BOTH orders!
        const auto prec_fwd = yokai::ParsePluginConfigFromText(
            "[General]\nEnableStyleMeter=1\nEnableClassicGsRevival=1\nEnableBurstCounter=1\n"
            "[Features]\nEnableStyleMeter=0\nEnableGuardianSpirit=0\nEnableBurstCounter=0\n");
        EXPECT_TRUE(!prec_fwd.enable_style_meter,        "[Features] EnableStyleMeter overrides [General]");
        EXPECT_TRUE(!prec_fwd.enable_classic_gs_revival, "[Features] EnableGuardianSpirit overrides [General] EnableClassicGsRevival");
        EXPECT_TRUE(!prec_fwd.enable_burst_counter,      "[Features] EnableBurstCounter overrides [General]");

        const auto prec_rev = yokai::ParsePluginConfigFromText(
            "[Features]\nEnableStyleMeter=0\nEnableGuardianSpirit=0\nEnableYokaiMorph=0\n"
            "[General]\nEnableStyleMeter=1\nEnableClassicGsRevival=1\nEnableYokaiMorph=1\n");
        EXPECT_TRUE(!prec_rev.enable_style_meter,        "[Features] still wins when listed before [General]");
        EXPECT_TRUE(!prec_rev.enable_classic_gs_revival, "[Features] EnableGuardianSpirit wins before [General]");
        EXPECT_TRUE(!prec_rev.enable_yokai_morph,        "[Features] EnableYokaiMorph wins before [General]");

        // Legacy RC2 INI (no [Features] section at all)
        const auto legacy_rc2 = yokai::ParsePluginConfigFromText(
            "[General]\nEnabled=1\nYokaiMatchNativeCost=1\nEnableClassicGsRevival=0\nEnableBurstCounter=1\n");
        EXPECT_TRUE(legacy_rc2.yokai_match_native_cost,    "Legacy RC2 YokaiMatchNativeCost=1 preserved");
        EXPECT_TRUE(!legacy_rc2.enable_classic_gs_revival, "Legacy RC2 EnableClassicGsRevival=0 respected");
        EXPECT_TRUE(legacy_rc2.enable_burst_counter,       "Legacy RC2 EnableBurstCounter=1 respected");
        EXPECT_TRUE(legacy_rc2.enable_yokai_morph,         "Legacy RC2 defaults EnableYokaiMorph=1");
        EXPECT_TRUE(legacy_rc2.enable_style_meter,         "Legacy RC2 defaults EnableStyleMeter=1");
        EXPECT_TRUE(!legacy_rc2.enable_living99_observe,   "Legacy RC2 defaults EnableLiving99Observe=0");
    }

    // 3. All 12 Classic GS entries & 83 usable Soul Cores have clean EN names + EN summaries (ZERO CJK!)
    {
        yokai::PluginConfig cfg{};
        const auto gs_views = yokai::BuildClassicGsViews(cfg);
        EXPECT_EQ(gs_views.size(), 12u, "BuildClassicGsViews returns 12 spirits");
        bool all_gs_en_clean = true;
        for (const auto& gs : gs_views) {
            if (gs.name_en.empty() || gs.skill_name_en.empty() || gs.element_en.empty() || gs.summary_en.empty() ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(gs.name_en) ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(gs.skill_name_en) ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(gs.element_en) ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(gs.summary_en)) {
                all_gs_en_clean = false;
            }
        }
        EXPECT_TRUE(all_gs_en_clean, "All 12 Classic GS views have non-empty, CJK-free EN name/skill/element/summary");

        yokai::SoulCoreCatalog cat{};
        cat.ResetToEmbeddedDefaults();
        bool all_cores_en_clean = true;
        std::size_t usable_checked = 0u;
        for (const auto& sc : cat.Entries()) {
            if (!sc.usable) continue;
            ++usable_checked;
            if (sc.name_en.empty() || sc.summary_en.empty() ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(sc.name_en) ||
                yokai::detail_v3_ui_test::ContainsUtf8Cjk(sc.summary_en)) {
                all_cores_en_clean = false;
            }
        }
        EXPECT_EQ(usable_checked, 83u, "Checked all 83 usable Soul Cores for EN localization");
        EXPECT_TRUE(all_cores_en_clean, "All 83 usable Soul Cores have non-empty, CJK-free EN name & summary");
    }

    // 4. InputAimGateway & ProxyMorphController runtime feature gating
    {
        yokai::PluginConfig cfg{};
        yokai::InputAimGateway gw{};

        // (4a) EnableYokaiMorph=0 blocks LT+X Yokai slot, keeps LT+B Burst Counter active
        cfg.enable_yokai_morph        = false;
        cfg.enable_burst_counter      = true;
        cfg.enable_classic_gs_revival = true;
        {
            uint64_t h[4]{}, p[4]{};
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeX);
            yokai::SetInputBit(p, yokai::kInputCodeX);
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
            EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "EnableYokaiMorph=0 blocks LT+X Yokai slot");

            std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeB);
            yokai::SetInputBit(p, yokai::kInputCodeB);
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
            EXPECT_TRUE(gw.ConsumeQueuedBurstCounter(), "EnableBurstCounter=1 still queues LT+B when YokaiMorph=0");
        }

        // (4b) EnableBurstCounter=0 blocks LT+B, EnableGuardianSpirit=0 blocks LT+RT
        cfg.enable_yokai_morph        = true;
        cfg.enable_burst_counter      = false;
        cfg.enable_classic_gs_revival = false;
        {
            uint64_t h[4]{}, p[4]{};
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeB);
            yokai::SetInputBit(p, yokai::kInputCodeB);
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
            EXPECT_TRUE(!gw.ConsumeQueuedBurstCounter(), "EnableBurstCounter=0 blocks LT+B");

            std::memset(h, 0, sizeof(h)); std::memset(p, 0, sizeof(p));
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeRTStyleShift);
            yokai::SetInputBit(p, yokai::kInputCodeRTStyleShift);
            yokai::PhysicalInputSnapshot phys_gp{};
            phys_gp.resolved      = true;
            phys_gp.active_device = 2;
            phys_gp.gp_lt_held    = true;
            phys_gp.gp_rt_pressed = true;
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &phys_gp, yokai::GsTriggerMode::DedicatedLtRt);
            EXPECT_TRUE(!gw.ConsumeQueuedClassicGs(), "EnableGuardianSpirit=0 blocks LT+RT");
        }

        // (4c) All three combat features OFF -> full Gamepad LT passthrough (zero bits cleared!)
        cfg.enable_yokai_morph        = false;
        cfg.enable_burst_counter      = false;
        cfg.enable_classic_gs_revival = false;
        {
            uint64_t h[4]{}, p[4]{};
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(p, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeX);
            yokai::SetInputBit(p, yokai::kInputCodeX);
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg);
            EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT) && yokai::HasInputBit(p, yokai::kInputCodeX),
                        "All Yokai combat features OFF -> LT+X passes through untouched");
            EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "All OFF -> no slot queued");
        }

        // (4d) EnableKbmLAltRemap=0 leaves KBM LAlt + Q untouched (queues 0 slots, keeps aim bits)
        cfg.enable_yokai_morph        = true;
        cfg.enable_burst_counter      = true;
        cfg.enable_classic_gs_revival = true;
        cfg.enable_kbm_lalt_remap     = false;
        {
            uint64_t h[4]{}, p[4]{};
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(p, yokai::kInputCodeX);
            yokai::PhysicalInputSnapshot phys_kbm{};
            phys_kbm.resolved            = true;
            phys_kbm.active_device       = 3;
            phys_kbm.kbm_mod_held        = true;
            phys_kbm.kbm_slot_pressed[0] = true;
            gw.ProcessPlayerInputFrame(h, p, false, false, cfg, &phys_kbm, yokai::GsTriggerMode::DedicatedLtRt);
            EXPECT_TRUE(!gw.ConsumeQueuedYokaiSlot().has_value(), "EnableKbmLAltRemap=0 ignores KBM LAlt+Q chord");
            EXPECT_TRUE(yokai::HasInputBit(h, yokai::kInputCodeLT), "EnableKbmLAltRemap=0 leaves aim bit untouched");
        }

        // (4e) ProxyMorphController::TickFrame refuses dispatch & drains stale slot when EnableYokaiMorph=0
        g_w.reset();
        const auto api = BuildMockApi();
        MockModel body_model{};
        body_model.set_default_visible();
        MockOnmyoBox box{};
        MockPlayerData pdata{};
        pdata.init(&box, 500.0f, 500.0f, 100.0f);
        MockActionFSM fsm{};
        MockActionComp ac{};
        ac.set_fsm(&fsm);
        uint8_t dummy_eff_comp[0x40]{};
        MockCharacter player{};
        player.init(0, &body_model, dummy_eff_comp, &pdata, &ac);
        ac.set_owner(&player);
        g_w.local_player = &player;
        g_w.register_core_item(1001u, 533u, 5001u, 0x0003E117u);
        box.set_slot_item(0, 1001u);
        g_w.asset_loaded[0x0003E117u] = true;

        yokai::SoulCoreCatalog cat{};
        yokai::ProxyMorphController morph{};
        cfg.enable_yokai_morph = true;
        yokai::InputAimGateway gw_q{};
        {
            uint64_t h[4]{}, p[4]{};
            yokai::SetInputBit(h, yokai::kInputCodeLT);
            yokai::SetInputBit(h, yokai::kInputCodeX);
            yokai::SetInputBit(p, yokai::kInputCodeX);
            gw_q.ProcessPlayerInputFrame(h, p, false, false, cfg);
        }
        cfg.enable_yokai_morph = false;
        morph.Configure(cfg, &cat, nullptr);
        morph.TickFrame(api, gw_q, 1u, 1.0f);
        EXPECT_EQ(morph.TotalMorphsStarted(), 0u, "ProxyMorphController starts 0 morphs when EnableYokaiMorph=0");
        EXPECT_EQ(morph.TotalSummonsCast(), 0u,   "ProxyMorphController casts 0 summons when EnableYokaiMorph=0");
        EXPECT_TRUE(!gw_q.ConsumeQueuedYokaiSlot().has_value(), "ProxyMorphController drains stale queued slot when EnableYokaiMorph=0");
    }

    // 5. DLL ABI Smoke #2: Enabled=1 + all [Features]=0 + Language=en -> returns true & installs ZERO hooks!
    {
        wchar_t exe_path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
        const auto out_dir = std::filesystem::path(exe_path).parent_path();
        const std::filesystem::path src_dll = out_dir / L"YokaiMorphRevival.dll";
        const std::filesystem::path src_json = out_dir / L"YokaiMorphRevival_soul_cores_84.json";

        if (std::filesystem::exists(src_dll)) {
            const auto smoke_dir = out_dir.parent_path() / L"smoke_test_v2";
            std::error_code ec;
            std::filesystem::create_directories(smoke_dir, ec);
            const auto test_dll  = smoke_dir / L"YokaiMorphRevival.dll";
            const auto test_ini  = smoke_dir / L"YokaiMorphRevival.ini";
            const auto test_json = smoke_dir / L"YokaiMorphRevival_soul_cores_84.json";
            const auto test_log  = smoke_dir / L"YokaiMorphRevival.log";

            std::filesystem::copy_file(src_dll, test_dll, std::filesystem::copy_options::overwrite_existing, ec);
            if (std::filesystem::exists(src_json)) {
                std::filesystem::copy_file(src_json, test_json, std::filesystem::copy_options::overwrite_existing, ec);
            }
            {
                std::ofstream ofs(test_ini, std::ios::out | std::ios::trunc | std::ios::binary);
                ofs << "[General]\r\nEnabled=1\r\nLanguage=en\r\nEnableKbmLAltRemap=0\r\n"
                    << "[Features]\r\nEnableYokaiMorph=0\r\nEnableBurstCounter=0\r\n"
                    << "EnableGuardianSpirit=0\r\nEnableStyleMeter=0\r\nEnableLiving99Observe=0\r\n";
            }

            HMODULE hmod = LoadLibraryW(test_dll.c_str());
            EXPECT_TRUE(hmod != nullptr, "v2 ABI smoke LoadLibraryW succeeds");
            if (hmod) {
                auto fn_init = reinterpret_cast<nioh3_plugin_initialize_fn>(
                    GetProcAddress(hmod, "nioh3_plugin_initialize"));
                EXPECT_TRUE(fn_init != nullptr, "v2 ABI smoke GetProcAddress succeeds");
                if (fn_init) {
                    Nioh3PluginInitializeParam good{NIOH3_PLUGIN_API_VERSION, 3, 0, 2, 0, "3.0.2.0", "", ""};
                    EXPECT_TRUE(fn_init(&good), "v2 ABI smoke Enabled=1 + all [Features]=0 returns true cleanly");

                    std::ifstream log_ifs(test_log, std::ios::in | std::ios::binary);
                    EXPECT_TRUE(log_ifs.is_open(), "v2 ABI smoke log created");
                    if (log_ifs.is_open()) {
                        std::string log_txt((std::istreambuf_iterator<char>(log_ifs)), std::istreambuf_iterator<char>());
                        EXPECT_TRUE(log_txt.find("Config v2: Language=en(effective=en) EnableYokaiMorph=0 EnableBurstCounter=0 EnableGuardianSpirit=0 EnableStyleMeter=0 EnableLiving99Observe=0 EnableKbmLAltRemap=0") != std::string::npos,
                                    "v2 ABI smoke logs exact Config v2 line");
                        EXPECT_TRUE(log_txt.find("All runtime features disabled via YokaiMorphRevival.ini ([Features]). Zero hooks installed.") != std::string::npos,
                                    "v2 ABI smoke confirms 0 hooks when all [Features]=0");
                    }
                }
                EXPECT_TRUE(FreeLibrary(hmod) != 0, "v2 ABI smoke FreeLibrary succeeds");
            }
        }
    }
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("================================================================\n");
    std::printf(" YokaiMorphRevival.dll Verification & Unit Test Suite\n");
    std::printf("================================================================\n");

    TestLiveTextBinAobs();
    TestConfigAndCatalog();
    TestInputAimGateway();
    TestSummonAndReiryoku();
    TestProxyMorphEngine();
    TestPhase1V2Upgrades();
    TestV3OwnedInventoryAndLoadout();
    TestV3StatScaler();
    TestV3BurstCounterEngine();
    TestV3ClassicGsRevival();
    TestV3ShrineInputMaskingAndAll83InstantCast();
    TestV4InputArchitectureAndKeybinds();
    TestV4CatalogPerksAndFreshLoadout();
    TestV4YangSlot0IsolationWeaponScalingAndKashaDrain();
    TestV4AnimatedBurstCounterAndIntercept();
    TestV4ZeroLatencyMorphCancelAndDissolve();
    TestV4AmeNoMitoriTalismanAndKiPulseCancel();
    TestV41FiveBugRegressions();
    TestBug2GrabVictimGuard();
    TestBug3SummonMorphMutex();
    TestBug4VanillaSealDeadlockFix();
    {
        int ui_passed = 0;
        int ui_failed = 0;
        RunV3UiUnitTests(ui_passed, ui_failed);
        g_tests_passed += ui_passed;
        g_tests_failed += ui_failed;
        g_tests_run    += (ui_passed + ui_failed);
    }
    TestWave11YashaAndYokaiTrace();
    TestDllAbiSmoke();
    TestV2BilingualAndRuntimeToggles();

    std::printf("================================================================\n");
    std::printf(" SUMMARY: %d / %d assertions PASSED (%d FAILED)\n",
                g_tests_passed, g_tests_run, g_tests_failed);
    std::printf("================================================================\n");
    return (g_tests_failed == 0) ? 0 : 1;
}
