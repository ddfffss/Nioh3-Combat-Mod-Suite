#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <unordered_map>
#include <vector>

#include "PluginAPI.h"
#include "aob_scanner.hpp"
#include "dispatcher_slot_table.hpp"
#include "slot_filter.hpp"
#include "staff.hpp"

namespace {

int g_tests_run = 0;
int g_tests_passed = 0;
int g_tests_failed = 0;

#define EXPECT_TRUE(cond, msg)                                                                           \
    do {                                                                                                 \
        ++g_tests_run;                                                                                   \
        if (cond) {                                                                                      \
            ++g_tests_passed;                                                                            \
        } else {                                                                                         \
            ++g_tests_failed;                                                                            \
            std::printf("[FAIL] %s:%d: %s (expr: %s)\n", __FILE__, __LINE__, (msg), #cond);              \
        }                                                                                                \
    } while (false)

#define EXPECT_EQ(a, b, msg)                                                                             \
    do {                                                                                                 \
        ++g_tests_run;                                                                                   \
        const auto _va = (a);                                                                            \
        const auto _vb = (b);                                                                            \
        if (_va == _vb) {                                                                                \
            ++g_tests_passed;                                                                            \
        } else {                                                                                         \
            ++g_tests_failed;                                                                            \
            std::printf("[FAIL] %s:%d: %s (got 0x%llX, expected 0x%llX)\n",                              \
                        __FILE__, __LINE__, (msg),                                                       \
                        static_cast<unsigned long long>(_va),                                            \
                        static_cast<unsigned long long>(_vb));                                           \
        }                                                                                                \
    } while (false)

// ---------------------------------------------------------------------------
// Exact Byte-Layout Mock Structs Matching Nioh3.exe v3.0.1.0 Offsets
// ---------------------------------------------------------------------------

struct alignas(8) MockSec1 {
    uint8_t raw[0x100]{};
    void set_code(uint16_t code) { std::memcpy(raw + 0x0C, &code, sizeof(code)); }
    void set_motion_id(int32_t mot) { std::memcpy(raw + 0x20, &mot, sizeof(mot)); }
    void set_owner_skill(uint32_t owner) { std::memcpy(raw + 0xDC, &owner, sizeof(owner)); }
};

struct alignas(8) MockActionObj {
    uint8_t raw[0x40]{};
    void set_sec1(const MockSec1* sec1) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(sec1);
        std::memcpy(raw + 0x20, &p, sizeof(p));
    }
};

struct alignas(8) MockSec3Rule {
    uint8_t raw[0x80]{};
    void set_req_skill(int32_t sk) { std::memcpy(raw + 0x3C, &sk, sizeof(sk)); }
};

struct alignas(4) MockSkillData294 {
    uint8_t raw[0xC4]{};
    void set(uint16_t van_cmd, uint8_t wep, uint8_t b9 = 0) {
        std::memcpy(raw + 0x2C, &van_cmd, sizeof(van_cmd));
        raw[0xAC] = wep;
        raw[0xB9] = b9;
    }
};

struct alignas(8) MockSkillCache {
    uint8_t header[0x7D0]{};
    uint16_t equipped[23][64][4]{};
};

struct alignas(8) MockActorSkillComp {
    uint8_t raw[0x800]{};
    void set_cache(MockSkillCache* cache) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(cache);
        std::memcpy(raw + 0x7D8, &p, sizeof(p));
    }
};

struct alignas(8) MockPlayerData {
    uint8_t raw[0x2DA0]{};
    void set_skill_comp_ptr(MockActorSkillComp* comp) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(comp);
        std::memcpy(raw + 0x2D90, &p, sizeof(p));
    }
};

struct alignas(8) MockActionComponent {
    uint8_t raw[0x20]{};
    void set_owner_fsm(void* fsm) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(fsm);
        std::memcpy(raw + 0x08, &p, sizeof(p));
    }
};

struct alignas(8) MockActor {
    uint8_t raw[0xAC00]{};
    void set_player_data(MockPlayerData* pd) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(pd);
        std::memcpy(raw + 0x3A0, &p, sizeof(p));
    }
    void set_action_comp(MockActionComponent* ac) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(ac);
        std::memcpy(raw + 0x3B0, &p, sizeof(p));
    }
    void set_player_index(int32_t idx) { std::memcpy(raw + 0xAB94, &idx, sizeof(idx)); }
};

struct alignas(8) MockActionFSM {
    uint8_t raw[0xB00]{};
    void set_vtable(const uintptr_t* vt) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(vt);
        std::memcpy(raw + 0x00, &p, sizeof(p));
    }
    void set_actor(MockActor* actor) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(actor);
        std::memcpy(raw + 0xE0, &p, sizeof(p));
    }
    void set_layer_action(uint8_t layer, MockActionObj* obj) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(obj);
        std::memcpy(raw + 0xE8 + static_cast<std::size_t>(layer) * 8u, &p, sizeof(p));
    }
    void set_raw_stance(int32_t raw_stance) { std::memcpy(raw + 0x85C, &raw_stance, sizeof(raw_stance)); }
    void set_weapon_type(uint32_t wep_type) { std::memcpy(raw + 0xA68, &wep_type, sizeof(wep_type)); }
};

struct alignas(8) MockResManager {
    uint8_t raw[0x200]{};
    void set_sd_mgr(void* sd_mgr) {
        const uintptr_t p = reinterpret_cast<uintptr_t>(sd_mgr);
        std::memcpy(raw + 0x130, &p, sizeof(p));
    }
};

// ---------------------------------------------------------------------------
// Mock Runtime Environment & Exact __fastcall Game Helper Implementations
// ---------------------------------------------------------------------------

struct MockEnv {
    static constexpr uintptr_t kFakeIsSkillEquippedAddr = 0x14020F3ECULL;
    static constexpr uintptr_t kFakeMonsterIsEqAddr     = 0x140C4094CULL;

    std::array<uintptr_t, 64> player_vtable{};
    std::array<uintptr_t, 64> monster_vtable{};
    std::unordered_map<uintptr_t, uintptr_t> parent_map;
    std::unordered_map<uint16_t, MockSkillData294> skill_db;

    MockResManager res_mgr{};
    uint8_t dummy_sd_mgr[0x40]{};
    uintptr_t global_res_mgr_ptr = 0;

    uss::RuntimeBindings bindings{};

    static inline MockEnv* current = nullptr;

    static uintptr_t __fastcall MockGetParentActor(uintptr_t actor) {
        auto it = current->parent_map.find(actor);
        return (it != current->parent_map.end()) ? it->second : actor;
    }

    static uintptr_t __fastcall MockGetActorSkillComp(uintptr_t player_data) {
        const uintptr_t ptr = *reinterpret_cast<const uintptr_t*>(player_data + 0x2D90);
        return ptr ? ptr : (player_data + 0x25A8);
    }

    static int32_t __fastcall MockWeaponTypeToSkillWepId(uint32_t wep_type) {
        // Test uses weapon_type = 0x1000 + weapon_id for 0..15, or 0xFFFF for invalid
        if (wep_type >= 0x1000u && wep_type < 0x1010u) {
            return static_cast<int32_t>(wep_type - 0x1000u);
        }
        return -1;
    }

    static int32_t __fastcall MockStanceToIdx(int32_t raw_stance) {
        // Exact match to StanceToSkillStanceIdx_555BDC: 0->0, 1->1, 2->2, 8->3, else 4
        if (raw_stance == 0) return 0;
        if (raw_stance == 1) return 1;
        if (raw_stance == 2) return 2;
        if (raw_stance == 8) return 3;
        return 4;
    }

    static uint16_t __fastcall MockGetEquippedSkillFromBuf(
        uintptr_t buf, int32_t wep, int32_t stance, uint16_t cmd_slot) {
        // Exact match to GetEquippedSkillFromBuf_556DAC: ((wep * 64 + cmd_slot) * 4 + stance)
        if (wep < 0 || wep >= 23 || stance < 0 || stance >= 4 || cmd_slot >= 64) {
            return 0;
        }
        const auto* base = reinterpret_cast<const uint16_t*>(buf);
        const std::size_t idx =
            ((static_cast<std::size_t>(wep) * 64u) + static_cast<std::size_t>(cmd_slot)) * 4u +
            static_cast<std::size_t>(stance);
        return base[idx];
    }

    static uintptr_t __fastcall MockGetSkillData294(uintptr_t /*sd_mgr*/, uint16_t sid) {
        auto it = current->skill_db.find(sid);
        if (it == current->skill_db.end()) {
            return 0;
        }
        return reinterpret_cast<uintptr_t>(&it->second);
    }

    MockEnv() {
        current = this;
        player_vtable[0xD0 / 8] = kFakeIsSkillEquippedAddr;
        monster_vtable[0xD0 / 8] = kFakeMonsterIsEqAddr;

        res_mgr.set_sd_mgr(dummy_sd_mgr);
        global_res_mgr_ptr = reinterpret_cast<uintptr_t>(&res_mgr);

        bindings.module_base = 0x140000000ULL;
        bindings.module_end = 0x14567B000ULL;
        bindings.addr_is_skill_equipped = kFakeIsSkillEquippedAddr;
        bindings.addr_res_manager = reinterpret_cast<uintptr_t>(&global_res_mgr_ptr);
        bindings.fn_get_parent_actor = &MockGetParentActor;
        bindings.fn_get_actor_skill_comp = &MockGetActorSkillComp;
        bindings.fn_wep_type_to_skill_wep_id = &MockWeaponTypeToSkillWepId;
        bindings.fn_stance_to_idx = &MockStanceToIdx;
        bindings.fn_get_equipped_skill_from_buf = &MockGetEquippedSkillFromBuf;
        bindings.fn_get_skill_data_294 = &MockGetSkillData294;
    }

    void add_skill(uint16_t sid, uint16_t van_cmd, uint8_t wep, uint8_t b9 = 0) {
        MockSkillData294 sd{};
        sd.set(van_cmd, wep, b9);
        skill_db[sid] = sd;
    }
};

struct MockPlayerRig {
    MockActor actor{};
    MockPlayerData player_data{};
    MockActorSkillComp skill_comp{};
    MockSkillCache cache{};
    MockActionComponent act_comp{};
    MockActionFSM fsm{};

    void wire(const MockEnv& env, uint32_t wep_id, int32_t raw_stance, int32_t player_index = 0) {
        skill_comp.set_cache(&cache);
        player_data.set_skill_comp_ptr(&skill_comp);
        act_comp.set_owner_fsm(&fsm);
        actor.set_player_data(&player_data);
        actor.set_action_comp(&act_comp);
        actor.set_player_index(player_index);
        fsm.set_vtable(env.player_vtable.data());
        fsm.set_actor(&actor);
        fsm.set_weapon_type(0x1000u + wep_id);
        fsm.set_raw_stance(raw_stance);
    }

    void equip(int32_t wep, int32_t stance, uint16_t cmd_slot, uint16_t sid) {
        cache.equipped[wep][cmd_slot][stance] = sid;
    }
};

bool RunSite1(const MockEnv& env, MockActionFSM& fsm, uint16_t disp_code, int32_t req_sk, uss::FilterDecisionInfo* info = nullptr) {
    MockSec1 sec1{};
    sec1.set_code(disp_code);
    sec1.set_motion_id(-1);
    sec1.set_owner_skill(0xFFFFFFFFu);

    MockActionObj act_obj{};
    act_obj.set_sec1(&sec1);

    MockSec3Rule rule{};
    rule.set_req_skill(req_sk);

    SafetyHookContext ctx{};
    ctx.rax = 0x12345601ULL; // al == 1 (CheckSec3Rule returned true), upper bytes nonzero to verify mask preserves upper bits!
    ctx.rdi = reinterpret_cast<uintptr_t>(&fsm);
    ctx.r15 = reinterpret_cast<uintptr_t>(&act_obj);
    ctx.r14 = reinterpret_cast<uintptr_t>(&rule);

    uss::HandleSite1MidHook(env.bindings, ctx, info);
    return (ctx.rax & 0xFFu) != 0u;
}

bool RunSite2(
    const MockEnv& env,
    MockActionFSM& fsm,
    uint8_t layer,
    uint16_t cur_code,
    uint32_t cur_owner,
    int32_t req_sk,
    uss::FilterDecisionInfo* info = nullptr) {
    MockSec1 sec1{};
    sec1.set_code(cur_code);
    sec1.set_motion_id(100);
    sec1.set_owner_skill(cur_owner);

    MockActionObj act_obj{};
    act_obj.set_sec1(&sec1);
    fsm.set_layer_action(layer, &act_obj);

    MockSec3Rule rule{};
    rule.set_req_skill(req_sk);

    SafetyHookContext ctx{};
    ctx.rax = 0xABCDEF01ULL; // al == 1
    ctx.rsi = reinterpret_cast<uintptr_t>(&fsm);
    ctx.r15 = 0xDEAD0000ULL | layer; // upper garbage bits to verify `r15 & 0xFF` masking
    ctx.rdi = reinterpret_cast<uintptr_t>(&rule);

    uss::HandleSite2MidHook(env.bindings, ctx, info);
    return (ctx.rax & 0xFFu) != 0u;
}

// ---------------------------------------------------------------------------
// Test Groups
// ---------------------------------------------------------------------------

void TestDispatcherTableAndJsonParity() {
    std::printf("--- Test 1: CoreDispatcherTable (136 entries) & JSON Parity ---\n");
    constexpr std::array<uint8_t, 16> kExpectedCounts = {
        7, 10, 7, 10, 6, 8, 10, 7, 9, 11, 7, 8, 9, 8, 9, 10
    };
    std::size_t total = 0;
    for (std::size_t w = 0; w < uss::kWeaponCount; ++w) {
        const auto& tbl = uss::kCoreDispatcherTable[w];
        EXPECT_EQ(tbl.count, kExpectedCounts[w], "Per-weapon dispatcher entry count");
        total += tbl.count;
        for (uint8_t i = 1; i < tbl.count; ++i) {
            EXPECT_TRUE(tbl.entries[i - 1].disp_code < tbl.entries[i].disp_code, "Entries strictly sorted & collision-free");
        }
    }
    EXPECT_EQ(total, 136u, "Total core dispatcher entries == 136");

    // Cross-check every single entry directly against re_bugs/dispatcher_slot_map.json
    const std::filesystem::path json_path =
        L"<REPO_ROOT>\\仁王3武技槽位魔改\\re_bugs\\dispatcher_slot_map.json";
    std::ifstream in(json_path, std::ios::binary);
    EXPECT_TRUE(in.is_open(), "Open re_bugs/dispatcher_slot_map.json");
    if (in.is_open()) {
        const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::regex wep_re(R"(\"weapon_id\"\s*:\s*(\d+))");
        const std::regex entry_re(R"(\"disp_code_u16\"\s*:\s*(\d+)[^\}]+?\"cmd_slot\"\s*:\s*(\d+))");

        std::vector<std::pair<std::size_t, int32_t>> wep_positions;
        for (std::sregex_iterator it(content.begin(), content.end(), wep_re), end; it != end; ++it) {
            const auto pos = static_cast<std::size_t>((*it).position());
            const int32_t wep = std::stoi((*it)[1].str());
            // Skip shared_entry_family_actions (before `"weapons"`)
            const auto weapons_pos = content.find("\"weapons\"");
            if (weapons_pos != std::string::npos && pos > weapons_pos) {
                wep_positions.emplace_back(pos, wep);
            }
        }
        EXPECT_EQ(wep_positions.size(), 16u, "Parsed 16 weapon blocks from dispatcher_slot_map.json");

        std::size_t verified = 0;
        for (std::size_t wi = 0; wi < wep_positions.size(); ++wi) {
            const std::size_t start = wep_positions[wi].first;
            const std::size_t stop = (wi + 1 < wep_positions.size()) ? wep_positions[wi + 1].first : content.size();
            const int32_t wep = wep_positions[wi].second;
            const std::string slice = content.substr(start, stop - start);
            for (std::sregex_iterator it(slice.begin(), slice.end(), entry_re), end; it != end; ++it) {
                const uint16_t disp = static_cast<uint16_t>(std::stoi((*it)[1].str()));
                const uint16_t slot = static_cast<uint16_t>(std::stoi((*it)[2].str()));
                EXPECT_EQ(uss::LookupCoreDispatcherSlot(wep, disp, 0xFFFFu), slot, "JSON entry matches C++ table");
                ++verified;
            }
        }
        EXPECT_EQ(verified, 136u, "Verified all 136/136 entries against dispatcher_slot_map.json");
    }

    // Verify fallback behavior for non-core dispatchers & out-of-range weapons
    EXPECT_EQ(uss::LookupCoreDispatcherSlot(0, 0x6387u, 0x18u), 0x18u, "Non-core dispatcher falls back to van_cmd");
    EXPECT_EQ(uss::LookupCoreDispatcherSlot(-1, 0x05CFu, 0x11u), 0x11u, "Invalid weapon falls back to van_cmd");
    EXPECT_EQ(uss::LookupCoreDispatcherSlot(16, 0x05CFu, 0x11u), 0x11u, "Weapon >= 16 falls back to van_cmd");
}

void TestMonsterAndAiPassthrough() {
    std::printf("--- Test 2: Monster Vtable & AI/Revenant Passthrough ---\n");
    MockEnv env;
    env.add_skill(0x2467u, 0x05u, 0u); // Katana 剑气

    // Monster ActionFSM vtable -> untouched on both Site 1 and Site 2 (even with null actor!)
    {
        uss::ResetThreadDispatchState();
        MockActionFSM monster_fsm{};
        monster_fsm.set_vtable(env.monster_vtable.data());
        monster_fsm.set_actor(nullptr);

        uss::FilterDecisionInfo info1{};
        EXPECT_TRUE(RunSite1(env, monster_fsm, 0x06B0u, 0x2467, &info1), "Monster Site 1 passthrough");
        EXPECT_EQ(info1.reason, uss::FilterReason::kNonPlayerVtable, "Monster Site 1 reason");

        uss::FilterDecisionInfo info2{};
        EXPECT_TRUE(RunSite2(env, monster_fsm, 0, 0x0010u, 0xFFFFFFFFu, 0x2467, &info2), "Monster Site 2 passthrough");
        EXPECT_EQ(info2.reason, uss::FilterReason::kNonPlayerVtable, "Monster Site 2 reason");
    }

    // Humanoid AI / Revenant / Boss (PlayerActionFSM vtable, actor+0xAB84 == -1) -> untouched!
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig revenant;
        revenant.wire(env, 0u, 1, /*player_index=*/-1);

        uss::FilterDecisionInfo info1{};
        EXPECT_TRUE(RunSite1(env, revenant.fsm, 0x06B0u, 0x2467, &info1), "Revenant/AI Site 1 passthrough");
        EXPECT_EQ(info1.reason, uss::FilterReason::kAiOrNpcActor, "Revenant/AI Site 1 reason");

        uss::FilterDecisionInfo info2{};
        EXPECT_TRUE(RunSite2(env, revenant.fsm, 0, 0x0010u, 0xFFFFFFFFu, 0x2467, &info2), "Revenant/AI Site 2 passthrough");
        EXPECT_EQ(info2.reason, uss::FilterReason::kAiOrNpcActor, "Revenant/AI Site 2 reason");
    }
}

void TestKatanaCrossSlotBugsAndMultiSlot() {
    std::printf("--- Test 3: Katana Bug #1, Bug #2 & Simultaneous Multi-Slot ---\n");
    MockEnv env;
    constexpr uint16_t kSwordKi     = 0x2467u; // 剑气 (vanilla 0x05)
    constexpr uint16_t kZongJuan    = 0x4679u; // 总卷 (vanilla 0x31)
    constexpr uint16_t kNightRain   = 0x34A8u; // 小夜时雨 (vanilla 0x11)
    env.add_skill(kSwordKi,   0x05u, 0u);
    env.add_skill(kZongJuan,  0x31u, 0u);
    env.add_skill(kNightRain, 0x11u, 0u);

    // Katana Bug #1: Hold Y (0x03) = 剑气, LB+Y (0x31) = 总卷
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 0u, /*Mid=*/1);
        rig.equip(0, 1, 0x03u, kSwordKi);
        rig.equip(0, 1, 0x31u, kZongJuan);

        // Press LB+Y (disp 0x06B0 -> slot 0x31): must reject 剑气 and allow 总卷!
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x06B0u, kSwordKi),  "Bug #1: LB+Y rejects 剑气");
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x06B0u, kZongJuan), "Bug #1: LB+Y allows 总卷");

        // Press Hold Y (disp 0x638C -> slot 0x03): must allow 剑气 and reject 总卷!
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x638Cu, kSwordKi),  "Bug #1: Hold Y allows 剑气");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638Cu, kZongJuan), "Bug #1: Hold Y rejects 总卷");
    }
    for (uint16_t cmd : std::array<uint16_t, 13>{7,14,17,21,24,26,27,35,36,44,52,53,54}) {
        MockPlayerRig rig;
        rig.wire(env, 0u, 2);
        rig.equip(0, 2, 0x05u, kSwordKi);
        const auto code = static_cast<uint16_t>(0x6500u + cmd);
        EXPECT_TRUE(!RunSite1(env, rig.fsm, code, kSwordKi), "Empty extension ignores native slot");
        rig.equip(0, 2, cmd, kZongJuan);
        EXPECT_TRUE(RunSite1(env, rig.fsm, code, kZongJuan), "Extension uses the selected low stance skill");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, code, kSwordKi), "No cross-slot activation");
        EXPECT_TRUE(RunSite1(env, rig.fsm, 0x650Fu, kSwordKi), "Unallocated ID retains native fallback");
    }

    {
        for (const auto m : {uss::katana22::Mode::kVanillaOnly, uss::katana22::Mode::kKatanaOnly,
                             uss::katana22::Mode::kStaffOnly,   uss::katana22::Mode::kBoth}) {
            uss::katana22::SetMode(m);
            MockPlayerRig rig;
            rig.wire(env, 0u, 2);
            env.add_skill(0xAC88, 0x28, 0);
            rig.equip(0, 2, 0x28, 0xAC88);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6607, 0xAC88), "Button-only Hitenken cannot fire on a light dodge");
            rig.equip(0, 2, 7, kSwordKi);
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x6607, kSwordKi), "Light dodge reads its own slot across all 4 modes");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6607, 0xAC88), "Light dodge ignores the button slot");
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CF, 0xAC88), "Normal Hitenken remains available");
            rig.equip(0, 2, 7, 0xAC88);
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x6607, 0xAC88), "Both Hitenken entries can coexist");
        }
        uss::katana22::Reset();
    }

    // Katana Bug #2: LB+Y (0x31) = 剑气, Hold Y (0x03) = 小夜时雨
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 0u, /*Mid=*/1);
        rig.equip(0, 1, 0x31u, kSwordKi);
        rig.equip(0, 1, 0x03u, kNightRain);

        // Press Hold Y (disp 0x638C -> slot 0x03): must reject 剑气 and allow 小夜时雨!
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638Cu, kSwordKi),   "Bug #2: Hold Y rejects 剑气");
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x638Cu, kNightRain), "Bug #2: Hold Y allows 小夜时雨");

        // Press LB+Y (disp 0x06B0 -> slot 0x31): must allow 剑气 and reject 小夜时雨!
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x06B0u, kSwordKi),   "Bug #2: LB+Y allows 剑气");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x06B0u, kNightRain), "Bug #2: LB+Y rejects 小夜时雨");

        // Inside 小夜时雨's own action (A308, cur_owner == kNightRain): self-follow-up MUST be allowed even though moved out of 0x11!
        uss::FilterDecisionInfo info{};
        EXPECT_TRUE(RunSite2(env, rig.fsm, 0, 0x6310u, kNightRain, kNightRain, &info),
                    "Self-follow-up (cur_owner == req_sk) allowed on moved skill");
        EXPECT_EQ(info.reason, uss::FilterReason::kSite2SelfOwnerAllowed, "Self-follow-up reason");
    }

    // Simultaneous LB+X (0x28) = 剑气 AND LB+Y (0x31) = 剑气
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 0u, /*High=*/0);
        rig.equip(0, 0, 0x28u, kSwordKi);
        rig.equip(0, 0, 0x31u, kSwordKi);

        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05CFu, kSwordKi), "Multi-slot: LB+X allows 剑气");
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x06B0u, kSwordKi), "Multi-slot: LB+Y allows 剑气");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638Cu, kSwordKi), "Multi-slot: Hold Y (empty) rejects 剑气");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638Du, kSwordKi), "Multi-slot: vanilla Light->Y (0x05, empty) rejects 剑气");
    }
}

// D7 offline. RunSite1 uses the real HandleSite1MidHook with the prior AL=1,
// FSM in RDI, current dispatcher in R15 and candidate sec3 in R14.
struct D7Route { uint16_t disp, slot; };
constexpr D7Route kD7Routes[] = {
    {0x638C, 3}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x638D, 5}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x638E, 6}, // F181 #10686 -> 6FA3, F182 #10445 -> 6F82
    {0x6507, 7}, // F181 #10695 -> 6FA5, F182 #10445 -> 6F82
    {0x6607, 7}, // F181 #10695 -> 6FA5, F182 #10445 -> 6F82
    {0x650E, 14}, // F181 #10695 -> 6FA5, F182 #10445 -> 6F82
    {0x638B, 17}, // F181 #10712 -> 6FA7, F182 #10445 -> 6F82
    {0x6515, 21}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x6518, 24}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x651A, 26}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x651B, 27}, // F181 #10686 -> 6FA3, F182 #10445 -> 6F82
    {0x6523, 35}, // F181 #10444 -> 6F81, F182 #10445 -> 6F82
    {0x6524, 36}, // F181 #10722 -> 6FA9, F182 #10445 -> 6F82
    {0x05CF, 40}, // F181 #10444 -> 6F81, F182 #10445 -> 6F82
    {0x652C, 44}, // F181 #10677 -> 6FA1, F182 #10445 -> 6F82
    {0x06B0, 49}, // F181 #10722 -> 6FA9, F182 #10445 -> 6F82
    {0x6525, 37}, // additional filter case
    {0x6526, 38}, // additional filter case
    {0x6527, 39}, // additional filter case
};

void TestD7Site1() {
    std::printf("--- D7 Site1: 01[446] Katana D12 Senshin 3x3 (modes 01 & 11 active; modes 00/10/invalid gated off) ---\n");
    uss::ResetThreadDispatchState();
    MockEnv env;
    constexpr uint16_t first = 0xF181, second = 0xF182;
    env.add_skill(first, 40, 0);
    env.add_skill(second, 49, 0);
    const int initial = g_tests_run;
    const int failures = g_tests_failed;
    auto verify = [&](MockPlayerRig& rig, int32_t weapon, int32_t stance,
                      D7Route route, uint16_t sid, uint16_t nativeCmd,
                      uint16_t equipped, const char* scenario) {
        uss::FilterDecisionInfo info{};
        const bool got = RunSite1(env, rig.fsm, route.disp, sid, &info);
        const bool allow = equipped == sid;
        const auto reason = allow ? uss::FilterReason::kSite1Matched : uss::FilterReason::kSite1Rejected;
        const bool correct = got == allow && info.allowed == allow && info.reason == reason &&
            info.evaluated && info.is_dispatcher_site && info.weapon_id == weapon &&
            info.stance_idx == stance && info.cur_code == route.disp && info.req_sk == sid &&
            info.van_cmd == nativeCmd && info.check_slot == route.slot && info.equipped_sk == equipped;
        if (!correct && g_tests_failed - failures < 12) {
            std::printf("D7 mismatch %s weapon=%d stance=%d disp=%04X req=%04X slot=%u/%u equipped=%04X/%04X reason=%s\n",
                scenario, weapon, stance, unsigned(route.disp), unsigned(sid),
                unsigned(info.check_slot), unsigned(route.slot), unsigned(info.equipped_sk),
                unsigned(equipped), uss::FilterReasonToString(info.reason));
        }
        EXPECT_TRUE(correct, scenario);
    };

    // Both Mode 01 (katana_only) and Mode 11 (both) enable Senshin 0x6525..0x6527!
    for (const auto mode : {uss::katana22::Mode::kKatanaOnly, uss::katana22::Mode::kBoth}) {
        uss::katana22::SetMode(mode);
        for (int32_t stance = 0; stance < 3; ++stance) {
            for (const auto a : kD7Routes) {
                for (const uint16_t sid : {first, second}) {
                    MockPlayerRig rig{};
                    rig.wire(env, 0u, stance);
                    const uint16_t other = sid == first ? second : first;
                    auto check = [&](D7Route route, uint16_t req, uint16_t worn, const char* scenario) {
                        verify(rig, 0, stance, route, req, req == first ? 40 : 49, worn, scenario);
                    };
                    check(a, sid, 0, "unequipped");
                    for (int32_t alt = 0; alt < 3; ++alt) {
                        if (alt == stance) continue;
                        rig.equip(0, alt, a.slot, sid);
                        check(a, sid, 0, "equipped only in a different stance");
                        rig.equip(0, stance, a.slot, other);
                        check(a, sid, other, "other stance cannot override this stance");
                        rig.equip(0, stance, a.slot, 0);
                        rig.equip(0, alt, a.slot, 0);
                    }
                    rig.equip(0, stance, a.slot, sid);
                    check(a, sid, sid, "matching command and stance");
                    check(a, other, sid, "wrong skill on matching command");
                    for (const auto b : kD7Routes) {
                        if (b.slot == a.slot) {
                            if (b.disp != a.disp) check(b, sid, sid, "6507 and 6607 share slot 7");
                            continue;
                        }
                        rig.equip(0, stance, b.slot, other);
                        check(a, other, sid, "other skill is equipped in another slot only");
                        check(b, sid, other, "same stance but wrong command");
                        check(b, other, other, "both skills coexist");
                        rig.equip(0, stance, b.slot, sid);
                        check(a, sid, sid, "same skill on two commands A");
                        check(b, sid, sid, "same skill on two commands B");
                        rig.equip(0, stance, a.slot, 0);
                        check(a, sid, 0, "unequipped here but still on B");
                        check(b, sid, sid, "B remains active after removal from A");
                        rig.equip(0, stance, b.slot, 0);
                        rig.equip(0, stance, a.slot, sid);
                    }
                    rig.equip(0, stance, a.slot, 0);
                    check(a, sid, 0, "removed last copy");
                }
            }
        }
    }

    // Verify non-Katana-D12 modes (00 vanilla_only, 10 staff_only, invalid) strictly disable 0x6525..0x6527!
    constexpr uint16_t kSwordKi = 0x2467u;
    env.add_skill(kSwordKi, 5u, 0u);
    for (const auto off_mode : {uss::katana22::Mode::kVanillaOnly,
                                uss::katana22::Mode::kStaffOnly,
                                uss::katana22::Mode::kInvalid}) {
        uss::katana22::SetMode(off_mode);
        for (int32_t stance = 0; stance < 3; ++stance) {
            MockPlayerRig rig{};
            rig.wire(env, 0u, stance);
            for (uint16_t cmd = 37; cmd <= 39; ++cmd) {
                const D7Route fallback{static_cast<uint16_t>(0x6500u + cmd), 5u};
                rig.equip(0, stance, cmd, kSwordKi);
                verify(rig, 0, stance, fallback, kSwordKi, 5u, 0u,
                       "Senshin 0x6525..0x6527 disabled when Katana D12 mode is OFF");
                rig.equip(0, stance, cmd, 0u);
                rig.equip(0, stance, 5u, kSwordKi);
                verify(rig, 0, stance, fallback, kSwordKi, 5u, kSwordKi,
                       "Katana falls back to van_cmd on 0x6525..0x6527 when Katana D12 is OFF");
                rig.equip(0, stance, 5u, 0u);
            }
        }
    }
    uss::katana22::SetMode(uss::katana22::Mode::kBoth);
    const int katana = g_tests_run - initial;
    // Use real canonical 03[351] ground rows. Non-katana weapons keep
    // native command lookup for all three unassigned dispatcher IDs.
    struct Control { int32_t weapon, rawStance, index; uint16_t sid; };
    constexpr Control controls[] = {
        {1, 8, 3, 0x1AF2}, // row 355
        {2, 0, 0, 0x19D8}, // row 64
        {3, 8, 3, 0x417E}, // row 773
        {4, 0, 0, 0x5010}, // row 48
        {5, 0, 0, 0xCA98}, // row 58
        {6, 8, 3, 0x1618}, // row 97
        {7, 0, 0, 0x8101}, // row 141
        {8, 8, 3, 0xA60C}, // row 174
        {9, 8, 3, 0x0B81}, // row 208
        {10, 0, 0, 0x1A6B}, // row 239
        {11, 8, 3, 0x9BCD}, // row 269
        {12, 0, 0, 0x2074}, // row 291
        {13, 8, 3, 0xC1A3}, // row 395
        {14, 0, 0, 0x16A2}, // row 1039
        {15, 8, 3, 0xFB86}, // row 1063
    };
    for (const auto c : controls) {
        MockPlayerRig rig{};
        rig.wire(env, static_cast<uint32_t>(c.weapon), c.rawStance);
        env.add_skill(c.sid, 40, static_cast<uint8_t>(c.weapon));
        for (uint16_t cmd = 37; cmd <= 39; ++cmd) {
            const D7Route native{static_cast<uint16_t>(0x6500u + cmd), 40};
            rig.equip(c.weapon, c.index, cmd, c.sid);
            verify(rig, c.weapon, c.index, native, c.sid, 40, 0, "new command ignored on other weapons");
            rig.equip(c.weapon, c.index, cmd, 0);
            rig.equip(c.weapon, c.index, 40, c.sid);
            verify(rig, c.weapon, c.index, native, c.sid, 40, c.sid, "other weapon keeps native command");
            rig.equip(c.weapon, c.index, 40, 0);
        }
    }
    uss::katana22::Reset();
    std::printf("D7 Site1: katana=%d other-weapons=%d failures=%d\n",
                katana, g_tests_run - initial - katana, g_tests_failed - failures);
    uss::ResetThreadDispatchState();
}

void TestSpearFlyingMonkey() {
    std::printf("--- Test 3b: Spear 01[411] Flying Monkey (0xA6E1) Dual-Input (Forward-Dodge 0x6507 + Light->Skill1 0x6370/0x6523 + 15 Ground Slots) ---\n");
    uss::ResetThreadDispatchState();
    MockEnv env;
    // Real v3.0.1.0 03[351] row 43: Spear (wep=4) Flying Monkey (0xA6E1), vanilla_cmd=35 (0x23, X->LB+X).
    constexpr uint16_t kFlyingMonkey = 0xA6E1u;
    constexpr uint16_t kSpearOther   = 0x5010u; // Real Spear skill (row 48, van_cmd=40)
    env.add_skill(kFlyingMonkey, 35u, 4u);
    env.add_skill(kSpearOther,   40u, 4u);

    // Exact 16 zero-frame ground dispatchers verified in modded 01[411] for Flying Monkey (0xA6E1):
    constexpr D7Route kSpearRoutes[] = {
        {0x6372,  3}, // Hold Y
        {0x636D,  5}, // Light -> Y
        {0x636E,  6}, // Heavy -> X
        {0x6507,  7}, // Forward-dodge after attack
        {0x650E, 14}, // Guard + Hold
        {0x6511, 17}, // Sheathe / special
        {0x6515, 21}, // Custom ground 21
        {0x6518, 24}, // Custom ground 24
        {0x651A, 26}, // Custom ground 26
        {0x651B, 27}, // Sprint + Hold
        {0x6370, 35}, // Vanilla Light -> Skill1 (slot 35)
        {0x6523, 35}, // ActiveSlots Light -> Skill1 (slot 35)
        {0x6524, 36}, // Custom ground 36
        {0x05CF, 40}, // LB+X
        {0x652C, 44}, // Custom ground 44
        {0x06B0, 49}, // LB+Y
    };

    const int initial = g_tests_run;
    for (const auto mode : {uss::katana22::Mode::kVanillaOnly, uss::katana22::Mode::kKatanaOnly,
                            uss::katana22::Mode::kStaffOnly,   uss::katana22::Mode::kBoth}) {
        uss::katana22::SetMode(mode);
        for (int32_t stance = 0; stance < 3; ++stance) {
            MockPlayerRig rig{};
            rig.wire(env, 4u, stance);

            // 1. Equipped ONLY on forward-dodge after attack (slot 7 -> 0x6507):
            //    0x6507 ALLOWS; light->skill1 (0x6370 & 0x6523) and all other 13 ground dispatchers REJECT!
            rig.equip(4, stance, 7u, kFlyingMonkey);
            for (const auto r : kSpearRoutes) {
                uss::FilterDecisionInfo info{};
                const bool got = RunSite1(env, rig.fsm, r.disp, kFlyingMonkey, &info);
                const bool want = (r.slot == 7u);
                EXPECT_TRUE(got == want && info.check_slot == r.slot &&
                            info.equipped_sk == (want ? kFlyingMonkey : 0u),
                            "Flying Monkey on forward-dodge (slot 7): only 0x6507 fires");
            }
            // Site 2: self-owner continuation allowed even when moved to slot 7; non-owner vanilla shortcut rejected!
            {
                uss::FilterDecisionInfo s2_self{};
                EXPECT_TRUE(RunSite2(env, rig.fsm, 0, 0x6100u, kFlyingMonkey, kFlyingMonkey, &s2_self) &&
                            s2_self.reason == uss::FilterReason::kSite2SelfOwnerAllowed,
                            "Flying Monkey self-owner continuation allowed when moved to slot 7");
                uss::FilterDecisionInfo s2_van{};
                EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6100u, 0xFFFFFFFFu, kFlyingMonkey, &s2_van) &&
                            s2_van.reason == uss::FilterReason::kSite2VanillaSlotRejected,
                            "Flying Monkey Site-2 vanilla shortcut rejected when only on slot 7");
            }

            // 2. Equipped ONLY on light->skill1 (slot 35 -> BOTH 0x6370 and 0x6523):
            //    BOTH 0x6370 and 0x6523 ALLOW; forward-dodge (0x6507) and all other 13 dispatchers REJECT!
            rig.equip(4, stance, 7u, 0u);
            rig.equip(4, stance, 35u, kFlyingMonkey);
            for (const auto r : kSpearRoutes) {
                uss::FilterDecisionInfo info{};
                const bool got = RunSite1(env, rig.fsm, r.disp, kFlyingMonkey, &info);
                const bool want = (r.slot == 35u);
                EXPECT_TRUE(got == want && info.check_slot == r.slot &&
                            info.equipped_sk == (want ? kFlyingMonkey : 0u),
                            "Flying Monkey on light->skill1 (slot 35): both 0x6370 and 0x6523 fire, 0x6507 rejected");
            }
            {
                uss::FilterDecisionInfo s2_van{};
                EXPECT_TRUE(RunSite2(env, rig.fsm, 0, 0x6100u, 0xFFFFFFFFu, kFlyingMonkey, &s2_van) &&
                            s2_van.reason == uss::FilterReason::kSite2VanillaSlotMatched,
                            "Flying Monkey Site-2 vanilla shortcut allowed when on slot 35");
            }

            // 3. Dual-input coexistence: equipped on BOTH forward-dodge (slot 7) AND light->skill1 (slot 35)
            //    plus another Spear skill (0x5010) on LB+X (slot 40): zero cross-bleed!
            rig.equip(4, stance, 7u, kFlyingMonkey);
            rig.equip(4, stance, 40u, kSpearOther);
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6507u, kFlyingMonkey), "Dual-equipped Flying Monkey: 0x6507 fires");
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6370u, kFlyingMonkey), "Dual-equipped Flying Monkey: 0x6370 fires");
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6523u, kFlyingMonkey), "Dual-equipped Flying Monkey: 0x6523 fires");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CFu, kFlyingMonkey), "Dual-equipped Flying Monkey: LB+X rejects Flying Monkey");
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05CFu, kSpearOther),   "Dual-equipped Flying Monkey: LB+X allows 0x5010");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6507u, kSpearOther),   "Dual-equipped Flying Monkey: 0x6507 rejects 0x5010");
            // Unequip slot 7 -> slot 35 still fires; re-equip slot 7 and unequip slot 35 -> slot 7 still fires!
            rig.equip(4, stance, 7u, 0u);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6507u, kFlyingMonkey), "After removing slot 7: 0x6507 rejected");
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6370u, kFlyingMonkey), "After removing slot 7: 0x6370 still active");
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6523u, kFlyingMonkey), "After removing slot 7: 0x6523 still active");
            rig.equip(4, stance, 7u, kFlyingMonkey);
            rig.equip(4, stance, 35u, 0u);
            EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6507u, kFlyingMonkey), "After removing slot 35: 0x6507 still active");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6370u, kFlyingMonkey), "After removing slot 35: 0x6370 rejected");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x6523u, kFlyingMonkey), "After removing slot 35: 0x6523 rejected");
            rig.equip(4, stance, 7u, 0u);
            rig.equip(4, stance, 40u, 0u);

            // 4. Full 15-slot custom ground sweep + stance isolation
            for (const auto a : kSpearRoutes) {
                rig.equip(4, stance, a.slot, kFlyingMonkey);
                for (const auto b : kSpearRoutes) {
                    const bool want = (b.slot == a.slot);
                    EXPECT_TRUE(RunSite1(env, rig.fsm, b.disp, kFlyingMonkey) == want,
                                "Spear Flying Monkey exact 15-slot isolation");
                }
                for (int32_t alt = 0; alt < 3; ++alt) {
                    if (alt == stance) continue;
                    rig.fsm.set_raw_stance(alt);
                    EXPECT_TRUE(!RunSite1(env, rig.fsm, a.disp, kFlyingMonkey),
                                "Spear Flying Monkey rejects wrong stance");
                }
                rig.fsm.set_raw_stance(stance);
                rig.equip(4, stance, a.slot, 0u);
            }
        }
    }
    uss::katana22::Reset();
    std::printf("Spear Flying Monkey (0xA6E1): %d assertions across 4 modes x 3 stances x 16 dispatchers.\n",
                g_tests_run - initial);
    uss::ResetThreadDispatchState();
}

void TestLfmbAnd4ModeSelect(const std::filesystem::path& stage_root) {
    std::printf("--- Test 3c: Dynamic 4-Mode LFMB + Row-SHA256 Archive Verification & Negative Tests ---\n");
    namespace k22 = uss::katana22;
    const int initial = g_tests_run;

    // 1. All 5 valid v3.0.1.0 configurations (pure vanilla 00, active 00, katana 01, staff 10, both 11)
    struct ValidCase { const wchar_t* dir; k22::Mode mode; bool katana; bool staff; uint32_t rows; size_t base; };
    const ValidCase valids[] = {
        {L"mode_00_vanilla", k22::Mode::kVanillaOnly, false, false, 1191u, k22::PairRows},
        {L"mode_00_active",  k22::Mode::kVanillaOnly, false, false, 1191u, k22::PairRows},
        {L"mode_01_katana",  k22::Mode::kKatanaOnly,  true,  false, 1193u, k22::PairRows},
        {L"mode_10_staff",   k22::Mode::kStaffOnly,   false, true,  1214u, 1191u},
        {L"mode_11_both",    k22::Mode::kBoth,        true,  true,  1216u, 1193u},
    };
    for (const auto& vc : valids) {
        const auto got = k22::SelectMode(stage_root / vc.dir / L"plugins");
        EXPECT_EQ(static_cast<unsigned>(got), static_cast<unsigned>(vc.mode), "SelectMode matches expected v2 mode");
        EXPECT_TRUE(k22::IsValid(), "Valid mode sets IsValid");
        EXPECT_TRUE(k22::KatanaEnabled() == vc.katana, "KatanaEnabled matches mode");
        EXPECT_TRUE(k22::StaffEnabled() == vc.staff, "StaffEnabled matches mode");
        EXPECT_EQ(k22::ActiveRows(), vc.rows, "ActiveRows matches mode");
        EXPECT_EQ(k22::StaffBase(), vc.base, "StaffBase matches mode");
    }

    // 2. Corrupted / mismatched negative fixtures MUST all strictly return Mode::kInvalid!
    for (const wchar_t* neg : {L"neg_corrupt_row351", L"neg_bad_load_inf", L"neg_bad_559",
                               L"neg_bad_1178", L"neg_bad_entry_count", L"neg_missing_dir"}) {
        const auto got = k22::SelectMode(stage_root / neg / L"plugins");
        EXPECT_EQ(static_cast<unsigned>(got), static_cast<unsigned>(k22::Mode::kInvalid),
                  "Corrupted or mismatched archive_03 strictly rejected");
        EXPECT_TRUE(!k22::IsValid() && !k22::KatanaEnabled() && !k22::StaffEnabled() && k22::ActiveRows() == 0u,
                    "Rejected archive clears all mode flags");
    }
    // Relative path or non-"plugins" leaf directory strictly rejected
    EXPECT_EQ(static_cast<unsigned>(k22::SelectMode(L"plugins")),
              static_cast<unsigned>(k22::Mode::kInvalid), "Relative plugins path rejected");
    EXPECT_EQ(static_cast<unsigned>(k22::SelectMode(stage_root / L"mode_11_both" / L"archive")),
              static_cast<unsigned>(k22::Mode::kInvalid), "Non-plugins leaf dir rejected");

    k22::Reset();
    std::printf("4-Mode LFMB Selection: %d assertions passed (5 valid configs + 8 negative cases).\n",
                g_tests_run - initial);
}


// Real v3.0.1.0 03[351] 196-byte records and the exact 01[517/570] Sec1 / Sec3 gate lists.
// The actor, native availability check and equipment cache are synthetic.
struct StaffSkill {
    uint16_t sid, native, ninja, start;
    uint8_t bytes[196];
};
constexpr StaffSkill kStaffArts[] = {
    {0xF17A,40,0x2ABB,0x6F74,{204,81,0,0,22,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,122,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,40,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,88,2,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF190,5,0xD1E3,0x6C40,{205,81,0,0,23,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,144,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,188,2,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF191,49,0xA66A,0x6C48,{206,81,0,0,24,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,145,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,49,0,0,0,49,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,44,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF192,5,0x2E00,0x6C50,{207,81,0,0,25,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,146,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,144,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF195,7,0x6CA7,0x6C58,{210,81,0,0,28,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,149,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,7,0,0,0,7,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,88,2,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF196,5,0xDFC8,0x6C60,{211,81,0,0,29,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,150,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,176,241,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,244,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF197,40,0x7AC3,0x6C68,{212,81,0,0,30,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,151,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,40,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,44,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF198,49,0x631D,0x6C70,{213,81,0,0,31,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,152,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,49,0,0,0,49,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,177,241,0,0,178,241,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,188,2,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF199,49,0xF8BE,0x6C78,{214,81,0,0,32,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,153,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,49,0,0,0,49,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,244,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19A,6,0x6122,0x6C88,{215,81,0,0,33,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,154,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,6,0,0,0,6,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,144,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19C,14,0x38D8,0x6C98,{216,81,0,0,34,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,156,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,14,0,0,0,14,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,188,2,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19B,40,0x228A,0x6CE0,{220,81,0,0,38,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,155,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,40,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,244,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19D,40,0x9BCD,0x6CE8,{221,81,0,0,39,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,157,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,40,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,179,241,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,194,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19E,40,0xBCAC,0x6D18,{222,81,0,0,40,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,158,241,0,0,4,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,40,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,229,245,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,250,0,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
    {0xF19F,49,0xD6F9,0x6D30,{223,81,0,0,41,178,0,0,255,255,255,255,255,255,255,255,0,0,0,0,255,255,255,255,159,241,0,0,4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,49,0,0,0,49,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,100,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,194,1,0,0,60,0,16,0,1,0,0,0,0,0,0,0,0,1,17,0,1,1,1,0,0,0,1,0,0,0}},
};
constexpr D7Route kStaffRoutes[] = {
    {0x05CF,40},
    {0x06B0,49},
    {0x638B,17},
    {0x638C,3},
    {0x638D,5},
    {0x638E,6},
    {0x63F7,3},
    {0x6507,7},
    {0x650E,14},
    {0x6515,21},
    {0x6518,24},
    {0x651A,26},
    {0x651B,27},
    {0x6523,35},
    {0x6524,36},
    {0x652C,44},
};
struct alignas(8) StaffGate {
    uint8_t sec1[336];
    uint8_t rules[17][128];
};
static_assert(sizeof(StaffGate)==336+17*128 && std::size(kStaffRoutes)==16 && std::size(kStaffArts)==15);
int32_t __fastcall TestMapStaff(uint32_t group) {
    if (group==0xF174u) return 16;
    if (group==0x17D6u) return 11;
    return MockEnv::MockWeaponTypeToSkillWepId(group);
}

static uintptr_t TestProfile;
static uint16_t TestLockedStaff;
static int TestLearnReads;
static uint8_t __fastcall TestLearned(uintptr_t profile, uint16_t sid) {
    ++TestLearnReads;
    return profile == TestProfile && sid != TestLockedStaff;
}

void TestStaff(const std::filesystem::path& stage_root) {
    std::printf("--- v3.0.1.0 01[570] Samurai Splitstaff (Modes 10 & 11 active; Modes 00/01/invalid rejected) ---\n");
    const int initial = g_tests_run;
    MockEnv env;
    env.bindings.fn_wep_type_to_skill_wep_id = &TestMapStaff;
    TestProfile = reinterpret_cast<uintptr_t>(&env);
    env.bindings.addr_skill_profile = reinterpret_cast<uintptr_t>(&TestProfile);
    env.bindings.fn_is_skill_learned = &TestLearned;
    std::array<StaffGate, 16> gates{};
    std::ifstream input(stage_root / L"01-570-gates.bin", std::ios::binary);
    input.read(reinterpret_cast<char*>(gates.data()), sizeof(gates));
    EXPECT_TRUE(input.gcount() == static_cast<std::streamsize>(sizeof(gates)) && input.peek() == EOF,
                "exact v3.0.1.0 01[570] gate fixture");
    for (const auto& art : kStaffArts) {
        std::memcpy(env.skill_db[art.sid].raw, art.bytes, sizeof(art.bytes));
        env.add_skill(art.ninja, art.native, 11);
    }
    env.add_skill(0x16A2, 40, 14);
    env.add_skill(0xF181, 40, 0);
    env.add_skill(0xF182, 49, 0);
    env.add_skill(0xD28C, 46, 21);

    // Non-staff modes (00 vanilla, 00 active, 01 katana, invalid) MUST reject all 15 Samurai Splitstaff arts!
    for (const wchar_t* non_staff_dir : {L"mode_00_vanilla", L"mode_00_active", L"mode_01_katana", L"neg_corrupt_row351"}) {
        uss::katana22::SelectMode(stage_root / non_staff_dir / L"plugins");
        EXPECT_TRUE(!uss::katana22::StaffEnabled(), "Non-staff mode leaves StaffEnabled false");
        for (const auto& art : kStaffArts) {
            MockPlayerRig rig{};
            rig.wire(env, 16, 0);
            rig.fsm.set_weapon_type(0xF174);
            rig.equip(16, 0, 3u, art.sid);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638Cu, art.sid), "Non-staff mode rejects staff Site 1");
            EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, art.start, art.sid, art.sid), "Non-staff mode rejects staff Site 2");
        }
    }

    auto verify = [&](MockPlayerRig& rig, int32_t stance, D7Route route, const StaffSkill& art, uint16_t equipped) {
        uss::FilterDecisionInfo info{};
        const bool got = RunSite1(env, rig.fsm, route.disp, art.sid, &info);
        const bool want = equipped == art.sid;
        EXPECT_TRUE(got == want && info.allowed == want && info.evaluated && info.is_dispatcher_site &&
                    info.reason == (want ? uss::FilterReason::kSite1Matched : uss::FilterReason::kSite1Rejected) &&
                    info.weapon_id == 16 && info.stance_idx == stance && info.check_slot == route.slot &&
                    info.equipped_sk == equipped && info.req_sk == art.sid && info.cur_code == route.disp &&
                    info.van_cmd == art.native, "staff dispatch: exact stance, command, native id and equipped id");
    };

    // Run full 15-skill x 16-gate x 3-stance x 16-rotation verification on BOTH Mode 10 (staff_only) AND Mode 11 (both)!
    struct StaffModeCase { const wchar_t* dir; uss::katana22::Mode mode; };
    const StaffModeCase staff_cases[] = {
        {L"mode_10_staff", uss::katana22::Mode::kStaffOnly},
        {L"mode_11_both",  uss::katana22::Mode::kBoth},
    };
    int total_lists = 0, total_accepted = 0;
    for (const auto& sc : staff_cases) {
        EXPECT_EQ(static_cast<unsigned>(uss::katana22::SelectMode(stage_root / sc.dir / L"plugins")),
                  static_cast<unsigned>(sc.mode), "paired 03 selects expected staff mode");
        for (const auto& art : kStaffArts) {
            const auto sid = art.sid;
            for (int32_t stance = 0; stance < 3; ++stance) for (const auto a : kStaffRoutes) {
                MockPlayerRig rig{};
                rig.wire(env, 16, stance);
                rig.fsm.set_weapon_type(0xF174);
                verify(rig, stance, a, art, 0);
                for (int32_t alt = 0; alt < 4; ++alt) {
                    if (alt == stance) continue;
                    rig.equip(16, alt, a.slot, sid);
                    verify(rig, stance, a, art, 0);
                    rig.equip(16, alt, a.slot, 0);
                }
                for (int32_t alt = 0; alt < 23; ++alt) {
                    if (alt == 16) continue;
                    rig.equip(alt, stance, a.slot, sid);
                    verify(rig, stance, a, art, 0);
                    rig.equip(alt, stance, a.slot, 0);
                }
                rig.equip(16, stance, a.slot, art.ninja);
                verify(rig, stance, a, art, art.ninja);
                rig.equip(16, stance, a.slot, sid);
                verify(rig, stance, a, art, sid);
                for (const auto b : kStaffRoutes) {
                    if (a.slot == b.slot) { verify(rig, stance, b, art, sid); continue; }
                    verify(rig, stance, b, art, 0);
                    for (const auto& other : kStaffArts) {
                        rig.equip(16, stance, b.slot, other.sid);
                        verify(rig, stance, b, art, other.sid);
                        verify(rig, stance, b, other, other.sid);
                        verify(rig, stance, a, art, sid);
                        verify(rig, stance, a, other, sid);
                        rig.equip(16, stance, a.slot, 0);
                        verify(rig, stance, a, art, 0);
                        verify(rig, stance, b, other, other.sid);
                        rig.equip(16, stance, b.slot, 0);
                        rig.equip(16, stance, a.slot, sid);
                    }
                }
                rig.equip(16, stance, a.slot, 0);
                verify(rig, stance, a, art, 0);
            }
            MockPlayerRig rig{};
            rig.wire(env, 16, 0);
            rig.fsm.set_weapon_type(0xF174);
            for (int i = 0; i < 4; ++i)
                for (uint16_t j = 0; j < 64; ++j) rig.equip(16, i, j, sid);
            const auto cache = rig.cache;
            for (uint32_t i = 0; i <= 0xFFFF; ++i) {
                const auto code = static_cast<uint16_t>(i);
                bool identified = false;
                for (const auto entry : kStaffRoutes) if (entry.disp == code) identified = true;
                EXPECT_TRUE(RunSite1(env, rig.fsm, code, sid) == identified, "no implicit fallback to native command");
            }
            EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x620A, 0xFFFFFFFFu, sid), "no non-owner direct shortcut");
            EXPECT_TRUE(RunSite2(env, rig.fsm, 0, art.start, sid, -1), "actual no-skill hold continuation");
            const auto saved = env.skill_db[sid];
            for (const auto& other : kStaffArts) {
                EXPECT_TRUE(RunSite2(env, rig.fsm, 0, other.start, other.sid, sid) == (sid == other.sid), "owned follow-up only");
                env.skill_db[sid] = env.skill_db[other.sid];
                EXPECT_TRUE(RunSite1(env, rig.fsm, 0x638D, sid) == (sid == other.sid), "valid-but-swapped skill row");
                env.skill_db[sid] = saved;
                EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CF, other.ninja), "ninja art cannot occupy staff slot");
            }
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CF, 0x16A2), "shield art cannot occupy staff slot");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CF, 0xF181), "Zantetsuken cannot occupy staff slot");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CF, 0xF182), "Senshin cannot occupy staff slot");
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CF, 0xD28C), "common skill still exempt");
            for (int raw : {8, 3, -1}) {
                rig.fsm.set_raw_stance(raw);
                EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "ninja or invalid stance");
            }
            rig.fsm.set_raw_stance(0);
            for (auto raw : {0x1000u, 0x100Bu, 0x100Eu, 0x1010u, 0x17D6u, 0xFFFFu}) {
                rig.fsm.set_weapon_type(raw);
                EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "wrong equipment group");
            }
            rig.fsm.set_weapon_type(0xF174);
            env.bindings.fn_wep_type_to_skill_wep_id = MockEnv::MockWeaponTypeToSkillWepId;
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "unavailable group mapping");
            env.bindings.fn_wep_type_to_skill_wep_id = &TestMapStaff;
            for (auto& b : env.skill_db[sid].raw) {
                b ^= 1;
                EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "mutated skill row");
                b ^= 1;
            }
            env.skill_db.erase(sid);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "missing canonical skill");
            env.skill_db[sid] = saved;
            rig.skill_comp.set_cache(nullptr);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "unavailable equipment cache");
            rig.skill_comp.set_cache(&rig.cache);
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x638C, sid), "positive control");
            TestLockedStaff = sid;
            const int before = TestLearnReads;
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "reset blocks matching local staff command");
            EXPECT_TRUE(TestLearnReads == before + 1, "one learned lookup per matched command");
            rig.actor.set_player_index(1);
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x638C, sid), "never read local profile for another player");
            EXPECT_TRUE(TestLearnReads == before + 1, "remote does not consult the local profile");
            rig.actor.set_player_index(0);
            TestLockedStaff = 0;
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x638C, sid), "relearn restores the matched command");
            uss::katana22::SetMode(uss::katana22::Mode::kInvalid);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x638C, sid), "unpaired archive");
            EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, art.start, sid, sid), "unpaired continuation");
            uss::katana22::SetMode(sc.mode);
            EXPECT_TRUE(std::memcmp(&cache, &rig.cache, sizeof(cache)) == 0, "cache read only");
        }
        MockPlayerRig rig{};
        rig.wire(env, 16, 0);
        // Rotate all fifteen choices and one empty slot. Each stance contains all fifteen
        // skills, including simultaneous F190 and F192 (both naturally on X -> Y).
        int lists = 0, accepted = 0;
        for (int turn = 0; turn < 16; ++turn) {
            for (int stance = 0; stance < 3; ++stance) for (int slot = 0; slot < 64; ++slot) {
                const int pos = (slot + stance + turn) % 16;
                rig.equip(16, stance, static_cast<uint16_t>(slot), pos == 15 ? 0 : kStaffArts[pos].sid);
            }
            const auto cache = rig.cache;
            for (int stance = 0; stance < 3; ++stance) {
                rig.fsm.set_raw_stance(stance);
                rig.fsm.set_weapon_type(0xF174);
                for (size_t j = 0; j < gates.size(); ++j) {
                    const auto& gate = gates[j];
                    const auto route = kStaffRoutes[j];
                    const auto worn = cache.equipped[16][route.slot][stance];
                    MockActionObj obj{};
                    const auto ptr = reinterpret_cast<uintptr_t>(gate.sec1);
                    std::memcpy(obj.raw + 0x20, &ptr, sizeof(ptr));
                    unsigned allowed = 0;
                    for (const auto& rule : gate.rules) {
                        SafetyHookContext ctx{};
                        // Supply the native condition result, including F199 and F19A.
                        const bool branch = rule[32] == 0xDC && rule[33] == 2;
                        const bool available = !branch || ((stance == 2) != (rule[42] != 0));
                        ctx.rax = 0xABCD0000ULL + available;
                        ctx.rdi = reinterpret_cast<uintptr_t>(&rig.fsm);
                        ctx.r15 = reinterpret_cast<uintptr_t>(&obj);
                        ctx.r14 = reinterpret_cast<uintptr_t>(rule);
                        uss::FilterDecisionInfo info{};
                        uss::HandleSite1MidHook(env.bindings, ctx, &info);
                        uint32_t req = 0;
                        std::memcpy(&req, rule + 0x3C, sizeof(req));
                        if (!available) {
                            EXPECT_TRUE(!info.evaluated && ctx.rax == 0xABCD0000ULL, "never override the rejected sibling");
                            continue;
                        }
                        if ((req == 0xF199 || req == 0xF19A) && req == worn) {
                            EXPECT_TRUE(branch && rule[1] == 0x6C && ((rule[0] >= (req == 0xF199 ? 0x80 : 0x90)) == (stance == 2)),
                                        "one F199 or F19A variant per stance");
                        }
                        EXPECT_TRUE(info.cur_code == route.disp && info.check_slot == route.slot &&
                                    info.req_sk == req && info.equipped_sk == worn &&
                                    ctx.rax == (0xABCD0000ULL + (req == worn)), "real 01 gate in list order");
                        allowed += static_cast<unsigned>(ctx.rax & 1u);
                        ctx.rax = 0xABCD0000ULL;
                        info = {};
                        uss::HandleSite1MidHook(env.bindings, ctx, &info);
                        EXPECT_TRUE(!info.evaluated && ctx.rax == 0xABCD0000ULL, "never turn native denial into a match");
                    }
                    EXPECT_TRUE(allowed == (worn ? 1u : 0u), "exactly one selected skill or zero on empty");
                    ++lists;
                    accepted += static_cast<int>(allowed);
                }
            }
            EXPECT_TRUE(std::memcmp(&cache, &rig.cache, sizeof(cache)) == 0, "mixed stance cache read only");
        }
        EXPECT_TRUE(lists == 768 && accepted == 720, "three stances x sixteen rotations x sixteen dispatcher lists");
        total_lists += lists;
        total_accepted += accepted;
        rig.fsm.set_weapon_type(0x17D6);
        rig.fsm.set_raw_stance(8);
        for (const auto& art : kStaffArts) {
            const uint16_t code = art.native == 6 ? 0x6261 : art.native == 14 ? 0x650E : art.native == 7 ? 0x6507 : art.native == 5 ? 0x6260 : (art.native == 49 ? 0x06B0 : 0x05CF);
            rig.equip(11, 3, art.native, art.ninja);
            EXPECT_TRUE(RunSite1(env, rig.fsm, code, art.ninja), "ninja original skill in its own stance");
            EXPECT_TRUE(!RunSite1(env, rig.fsm, code, art.sid), "no staff leakage to ninja");
            rig.equip(11, 3, art.native, 0);
            EXPECT_TRUE(!RunSite1(env, rig.fsm, code, art.ninja), "ninja command removal");
        }
        uss::katana22::Reset();
    }
    std::printf("Splitstaff assertions=%d (modes 10 & 11). Real 01[570] lists=%d matched=%d empty=%d. Mock actor, no live game.\n",
                g_tests_run - initial, total_lists, total_accepted, total_lists - total_accepted);
}

void TestHatchetsSharedEntryCoexistence() {
    std::printf("--- Test 4: Hatchets 太山/日月发止 Base+阳+阴 Coexistence & Actor Isolation ---\n");
    MockEnv env;
    // 太山发止 family (shared entry 0x6287, sec1+0xDC = 0x7AB9)
    constexpr uint16_t kTaishanBase = 0x7AB9u;
    constexpr uint16_t kTaishanYang = 0x12D7u;
    constexpr uint16_t kTaishanYin  = 0x77CBu;
    // 日月发止 family (shared entry 0x62D7, sec1+0xDC = 0xA2AB)
    constexpr uint16_t kRiyueBase   = 0xA2ABu;
    constexpr uint16_t kRiyueYang   = 0x0FF5u;
    constexpr uint16_t kRiyueYin    = 0x1277u;

    env.add_skill(kTaishanBase, 0x03u, 9u);
    env.add_skill(kTaishanYang, 0x03u, 9u);
    env.add_skill(kTaishanYin,  0x03u, 9u);
    env.add_skill(kRiyueBase,   0x03u, 9u);
    env.add_skill(kRiyueYang,   0x03u, 9u);
    env.add_skill(kRiyueYin,    0x03u, 9u);

    // Hatchets is Ninja style (raw_stance == 8 -> stance_idx == 3)
    MockPlayerRig rig;
    rig.wire(env, 9u, /*Ninja=*/8);
    rig.equip(9, 3, 0x03u, kTaishanBase); // Hold Y = Base
    rig.equip(9, 3, 0x28u, kTaishanYang); // LB+X   = 阳
    rig.equip(9, 3, 0x31u, kTaishanYin);  // LB+Y   = 阴

    // 1. Trigger via LB+X (0x05CF) -> 阳
    uss::ResetThreadDispatchState();
    EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CFu, kTaishanBase), "Hatchets LB+X rejects Base");
    EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05CFu, kTaishanYang), "Hatchets LB+X allows 阳");
    EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05CFu, kTaishanYin),  "Hatchets LB+X rejects 阴");
    // Now inside 0x6287 (Site 2, cur_owner = Base 0x7AB9): ONLY 阳 passes!
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanBase), "0x6287 after 阳 rejects Base");
    EXPECT_TRUE( RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYang), "0x6287 after 阳 allows 阳");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYin),  "0x6287 after 阳 rejects 阴");

    // 2. Trigger via LB+Y (0x06B0) -> 阴
    EXPECT_TRUE( RunSite1(env, rig.fsm, 0x06B0u, kTaishanYin),  "Hatchets LB+Y allows 阴");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanBase), "0x6287 after 阴 rejects Base");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYang), "0x6287 after 阴 rejects 阳");
    EXPECT_TRUE( RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYin),  "0x6287 after 阴 allows 阴");

    // 3. Trigger via Hold Y (0x6272) -> Base
    EXPECT_TRUE( RunSite1(env, rig.fsm, 0x6272u, kTaishanBase), "Hatchets Hold Y allows Base");
    EXPECT_TRUE( RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanBase), "0x6287 after Base allows Base");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYang), "0x6287 after Base rejects 阳");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x6287u, kTaishanBase, kTaishanYin),  "0x6287 after Base rejects 阴");

    // 4. Same 3-slot coexistence for 日月发止 (0x62D7)
    rig.equip(9, 3, 0x03u, kRiyueBase);
    rig.equip(9, 3, 0x28u, kRiyueYang);
    rig.equip(9, 3, 0x31u, kRiyueYin);
    EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05CFu, kRiyueYang), "Hatchets 日月 LB+X allows 阳");
    EXPECT_TRUE( RunSite2(env, rig.fsm, 0, 0x62D7u, kRiyueBase, kRiyueYang), "0x62D7 after 阳 allows 阳");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x62D7u, kRiyueBase, kRiyueYin),  "0x62D7 after 阳 rejects 阴");
    EXPECT_TRUE( RunSite1(env, rig.fsm, 0x06B0u, kRiyueYin),  "Hatchets 日月 LB+Y allows 阴");
    EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x62D7u, kRiyueBase, kRiyueYang), "0x62D7 after 阴 rejects 阳");
    EXPECT_TRUE( RunSite2(env, rig.fsm, 0, 0x62D7u, kRiyueBase, kRiyueYin),  "0x62D7 after 阴 allows 阴");

    // 5. Cross-actor thread_local isolation: Actor 2 must NOT inherit Actor 1's last_dispatched_sid!
    MockPlayerRig rig2;
    rig2.wire(env, 9u, /*Ninja=*/8);
    rig2.equip(9, 3, 0x31u, kRiyueYin);
    EXPECT_TRUE(!RunSite2(env, rig2.fsm, 0, 0x62D7u, kRiyueBase, kRiyueYin),
                "Actor 2 cannot inherit Actor 1's last_dispatched_sid");
}

void TestSite2VanillaShortcutAndExemptions() {
    std::printf("--- Test 5: Site-2 Vanilla-Shortcut Gating, Passives, Switchglaive, Air & Fallback ---\n");
    MockEnv env;
    constexpr uint16_t kOdachiSheathe   = 0x7777u; // 拔即斩 (wep=7, van_cmd=0x11)
    constexpr uint16_t kPassiveSkill    = 0x1111u; // Passive (van_cmd=0)
    constexpr uint16_t kMysticArt       = 0x2222u; // Mystic art (b9=1)
    constexpr uint16_t kCommonSkill     = 0x3333u; // Common skill (wep=0x15 > 15)
    constexpr uint16_t kSgSwitch1       = 0x759Eu; // Switchglaive 转变 (van_cmd=1)
    constexpr uint16_t kSgSwitch2       = 0x2EE1u; // Switchglaive 转变 (van_cmd=2)
    constexpr uint16_t kSgSwitch17      = 0x04B9u; // Switchglaive 转变 (van_cmd=0x17)
    constexpr uint16_t kAirSkillA       = 0x4444u; // Air Hold Y (wep=1, van_cmd=0x1D)
    constexpr uint16_t kAirSkillB       = 0x5555u; // Air LB+X (wep=1, van_cmd=0x35)
    constexpr uint16_t kAirSkillC       = 0x6666u; // Air LB+Y (wep=1, van_cmd=0x36)
    constexpr uint16_t kNonCoreSkill    = 0x8888u; // Vanilla-only non-core dispatcher skill (wep=0, van_cmd=0x18)

    env.add_skill(kOdachiSheathe, 0x11u, 7u);
    env.add_skill(kPassiveSkill,  0x00u, 0u, 0u);
    env.add_skill(kMysticArt,     0x28u, 0u, 1u);
    env.add_skill(kCommonSkill,   0x28u, 0x15u, 0u);
    env.add_skill(kSgSwitch1,     0x01u, 10u);
    env.add_skill(kSgSwitch2,     0x02u, 10u);
    env.add_skill(kSgSwitch17,    0x17u, 10u);
    env.add_skill(kAirSkillA,     0x1Du, 1u);
    env.add_skill(kAirSkillB,     0x35u, 1u);
    env.add_skill(kAirSkillC,     0x36u, 1u);
    env.add_skill(kNonCoreSkill,  0x18u, 0u);

    // Site-2 vanilla-shortcut gating: Odachi 拔即斩 moved to LB+X (0x28) -> old RB+B shortcut BLOCKED; in 0x11 -> ALLOWED!
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 7u, /*Low=*/2);
        rig.equip(7, 2, 0x28u, kOdachiSheathe); // moved to LB+X

        uss::FilterDecisionInfo info_block{};
        EXPECT_TRUE(!RunSite2(env, rig.fsm, 0, 0x0100u, 0xFFFFFFFFu, kOdachiSheathe, &info_block),
                    "Site 2 blocks old vanilla shortcut when skill moved to another slot");
        EXPECT_EQ(info_block.reason, uss::FilterReason::kSite2VanillaSlotRejected, "Site 2 block reason");

        rig.equip(7, 2, 0x11u, kOdachiSheathe); // also equipped in vanilla slot 0x11
        uss::FilterDecisionInfo info_allow{};
        EXPECT_TRUE(RunSite2(env, rig.fsm, 1, 0x0100u, 0xFFFFFFFFu, kOdachiSheathe, &info_allow),
                    "Site 2 allows vanilla shortcut when equipped in vanilla slot (layer=1)");
        EXPECT_EQ(info_allow.reason, uss::FilterReason::kSite2VanillaSlotMatched, "Site 2 allow reason");
    }

    // Passives, Mystic Arts, Common skills, Switchglaive 转变 (1, 2, 0x17) -> ALWAYS passthrough!
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 10u, /*Mid=*/1);
        for (const uint16_t sk : {kPassiveSkill, kMysticArt, kCommonSkill, kSgSwitch1, kSgSwitch2, kSgSwitch17}) {
            EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CFu, sk), "Exempt skill allowed on Site 1");
            EXPECT_TRUE(RunSite2(env, rig.fsm, 0, 0x0100u, 0xFFFFFFFFu, sk), "Exempt skill allowed on Site 2");
        }
    }

    // Air slot dispatchers (0x05D7->0x1D, 0x05D8->0x35, 0x05D9->0x36) on NinjaSword (wep=1, raw_stance=8 -> idx=3)
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 1u, /*Ninja=*/8);
        rig.equip(1, 3, 0x1Du, kAirSkillA);
        rig.equip(1, 3, 0x35u, kAirSkillB);
        rig.equip(1, 3, 0x36u, kAirSkillC);

        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05D7u, kAirSkillA), "Air 0x05D7 (0x1D) allows AirSkillA");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05D7u, kAirSkillB), "Air 0x05D7 (0x1D) rejects AirSkillB");
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05D8u, kAirSkillB), "Air 0x05D8 (0x35) allows AirSkillB");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05D8u, kAirSkillC), "Air 0x05D8 (0x35) rejects AirSkillC");
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x05D9u, kAirSkillC), "Air 0x05D9 (0x36) allows AirSkillC");
        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x05D9u, kAirSkillA), "Air 0x05D9 (0x36) rejects AirSkillA");
    }

    // Non-core dispatcher fallback to van_cmd (e.g. Katana non-core 0x027F -> checks van_cmd=0x18)
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig rig;
        rig.wire(env, 0u, /*High=*/0);
        rig.equip(0, 0, 0x28u, kNonCoreSkill); // moved to 0x28, NOT in van_cmd 0x18

        EXPECT_TRUE(!RunSite1(env, rig.fsm, 0x027Fu, kNonCoreSkill), "Non-core dispatcher rejects when moved out of van_cmd");
        rig.equip(0, 0, 0x18u, kNonCoreSkill); // equipped in van_cmd 0x18
        EXPECT_TRUE( RunSite1(env, rig.fsm, 0x027Fu, kNonCoreSkill), "Non-core dispatcher allows when equipped in van_cmd");
    }

    // Parent actor redirect (matches 0x0028A8C9 + owner_fsm stance lookup)
    {
        uss::ResetThreadDispatchState();
        MockPlayerRig parent_rig;
        parent_rig.wire(env, 0u, /*Low=*/2);
        parent_rig.equip(0, 2, 0x28u, kNonCoreSkill);

        MockPlayerRig child_rig;
        child_rig.wire(env, 0u, /*High=*/0); // child has stance 0, parent has stance 2!
        env.parent_map[reinterpret_cast<uintptr_t>(&child_rig.actor)] =
            reinterpret_cast<uintptr_t>(&parent_rig.actor);

        EXPECT_TRUE(RunSite1(env, child_rig.fsm, 0x05CFu, kNonCoreSkill),
                    "Parent actor redirect resolves parent stance & skill cache");
        env.parent_map.clear();
    }
}

void TestSafetyGuardsAndSeh() {
    std::printf("--- Test 6: al==0 Early Exit, No-Skill-Gate & SEH Fault Safety ---\n");
    MockEnv env;
    MockPlayerRig rig;
    rig.wire(env, 0u, 1);

    // Pre-existing al == 0 must stay 0 without touching invalid pointers
    {
        SafetyHookContext ctx{};
        ctx.rax = 0x11223300ULL; // al == 0
        ctx.rdi = 0xDEADBEEF;
        ctx.r15 = 0xDEADBEEF;
        ctx.r14 = 0xDEADBEEF;
        uss::HandleSite1MidHook(env.bindings, ctx, nullptr);
        EXPECT_EQ(ctx.rax, 0x11223300ULL, "Site 1 leaves rax untouched when al==0");

        ctx.rsi = 0xDEADBEEF;
        uss::HandleSite2MidHook(env.bindings, ctx, nullptr);
        EXPECT_EQ(ctx.rax, 0x11223300ULL, "Site 2 leaves rax untouched when al==0");
    }

    // No skill gate (sec3+0x3C == -1 or 0 or 0xFFFF) -> passthrough
    {
        EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CFu, -1),     "req_sk == -1 passes through");
        EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CFu, 0),      "req_sk == 0 passes through");
        EXPECT_TRUE(RunSite1(env, rig.fsm, 0x05CFu, 0xFFFF), "req_sk == 0xFFFF passes through");
    }

    // SEH fail-open on unmapped user-range pointer
    {
        uss::FilterDecisionInfo info{};
        const bool ok = uss::AllowSlotAwareRuleSafe(
            env.bindings,
            0x0000000012340000ULL, // unmapped canonical user address
            0x0000000012350000ULL,
            0x0000000012360000ULL,
            true,
            &info);
        EXPECT_TRUE(ok, "SEH catches access violation and fails open (returns true)");
        EXPECT_EQ(info.reason, uss::FilterReason::kSehExceptionFailOpen, "SEH fault reason recorded");
    }
}

void TestLiveBinaryAobAndVtableAnchors() {
    std::printf("--- Test 7: Live Nioh3.exe v3.0.1.0 text.bin AOB & rdata.bin Vtable Verification ---\n");
    const std::filesystem::path text_path =
        L"<REPO_ROOT>\\DLC2_v301\\runtime_code_v302\\text.bin";
    const std::filesystem::path rdata_path =
        L"<REPO_ROOT>\\DLC2_v301\\runtime_code_v302\\rdata.bin";

    std::ifstream tf(text_path, std::ios::binary | std::ios::ate);
    EXPECT_TRUE(tf.is_open(), "Open DLC2_v301/runtime_code/text.bin");
    if (tf.is_open()) {
        const auto sz = static_cast<std::size_t>(tf.tellg());
        tf.seekg(0);
        std::vector<uint8_t> text(sz);
        tf.read(reinterpret_cast<char*>(text.data()), static_cast<std::streamsize>(sz));
        EXPECT_EQ(sz, 62844595u, "text.bin size matches Nioh3 v3.0.1.0 capture (62,844,595 B)");

        constexpr uint32_t kTextRva = 0x1000u;
        const auto s1 = uss::ScanAobInBuffer(text, kTextRva, uss::kSite1Aob);
        const auto s2 = uss::ScanAobInBuffer(text, kTextRva, uss::kSite2Aob);

        EXPECT_EQ(s1.match_rvas.size(), 1u, "Site 1 AOB unique (count == 1) across 62.8 MB .text");
        EXPECT_EQ(s1.first_rva() + uss::kSite1AobOffset, uss::kExpectedSite1Rva, "Site 1 AOB +12 == 0x005F72BA");

        EXPECT_EQ(s2.match_rvas.size(), 1u, "Site 2 AOB unique (count == 1) across 62.8 MB .text");
        EXPECT_EQ(s2.first_rva() + uss::kSite2AobOffset, uss::kExpectedSite2Rva, "Site 2 AOB +12 == 0x003D99BD");

        std::printf("  Verified Site 1: match_rva=0x%08X + %u = 0x%08X (count=%zu)\n",
                    s1.first_rva(), uss::kSite1AobOffset, s1.first_rva() + uss::kSite1AobOffset, s1.match_rvas.size());
        std::printf("  Verified Site 2: match_rva=0x%08X + %u = 0x%08X (count=%zu)\n",
                    s2.first_rva(), uss::kSite2AobOffset, s2.first_rva() + uss::kSite2AobOffset, s2.match_rvas.size());
    }

    std::ifstream rf(rdata_path, std::ios::binary | std::ios::ate);
    EXPECT_TRUE(rf.is_open(), "Open DLC2_v301/runtime_code/rdata.bin");
    if (rf.is_open()) {
        const auto sz = static_cast<std::size_t>(rf.tellg());
        rf.seekg(0);
        std::vector<uint8_t> rdata(sz);
        rf.read(reinterpret_cast<char*>(rdata.data()), static_cast<std::streamsize>(sz));
        constexpr uint32_t kRdataRva = 0x03BF0000u;
        constexpr uint64_t kCaptureBase = 0x7FF794CD0000ULL;

        auto read_rva = [&](uint32_t table_rva, uint32_t off) -> uint32_t {
            uint64_t va = 0;
            std::memcpy(&va, rdata.data() + (table_rva - kRdataRva) + off, sizeof(va));
            return static_cast<uint32_t>(va - kCaptureBase);
        };
        EXPECT_EQ(read_rva(uss::kRvaPlayerActionFsmVtable, 0xD0u), uss::kRvaIsSkillEquipped,
                  "PlayerActionFSM vtable[+0xD0] == 0x0020F3EC");
        EXPECT_EQ(read_rva(uss::kRvaPlayerActionFsmVtable, 0x128u), uss::kRvaCheckSec3Rule,
                  "PlayerActionFSM vtable[+0x128] == 0x006FC67C");
        EXPECT_TRUE(read_rva(0x03C0FEC8u, 0xD0u) != uss::kRvaIsSkillEquipped,
                    "MonsterActionFSM vtable[+0xD0] != Player IsSkillEquipped");
    }
}

void TestDllAbiAndGracefulRejection() {
    std::printf("--- Test 8: Live DLL Export ABI, Version Guard & Embedded AOB Audit ---\n");
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto directory = std::filesystem::path(exe).parent_path();
    const auto dll_src = directory / L"UnrestrictedSkillSlots.dll";
    const auto smoke_dir = directory / L"smoke_test";

    std::error_code ec;
    std::filesystem::create_directories(smoke_dir, ec);
    const std::filesystem::path dll_copy = smoke_dir / L"UnrestrictedSkillSlots.dll";
    const std::filesystem::path ini_copy = smoke_dir / L"UnrestrictedSkillSlots.ini";
    const std::filesystem::path log_copy = smoke_dir / L"UnrestrictedSkillSlots.log";
    std::filesystem::copy_file(dll_src, dll_copy, std::filesystem::copy_options::overwrite_existing, ec);
    EXPECT_TRUE(!ec, "Copy UnrestrictedSkillSlots.dll into build/smoke_test");

    // Verify both exact 28-byte AOB patterns are embedded in the compiled DLL binary
    {
        std::ifstream df(dll_src, std::ios::binary | std::ios::ate);
        EXPECT_TRUE(df.is_open(), "Open compiled UnrestrictedSkillSlots.dll for AOB audit");
        if (df.is_open()) {
            const auto sz = static_cast<std::size_t>(df.tellg());
            df.seekg(0);
            std::vector<uint8_t> dll_bytes(sz);
            df.read(reinterpret_cast<char*>(dll_bytes.data()), static_cast<std::streamsize>(sz));
            EXPECT_TRUE(uss::ScanAobInBuffer(dll_bytes, 0u, uss::kSite1Aob).match_rvas.size() >= 1u,
                        "Compiled DLL embeds exact 28B kSite1Aob bytes");
            EXPECT_TRUE(uss::ScanAobInBuffer(dll_bytes, 0u, uss::kSite2Aob).match_rvas.size() >= 1u,
                        "Compiled DLL embeds exact 28B kSite2Aob bytes");
        }
    }

    EXPECT_TRUE(!std::filesystem::exists(ini_copy), "isolated smoke test");

    HMODULE hmod = LoadLibraryW(dll_copy.c_str());
    EXPECT_TRUE(hmod != nullptr, "LoadLibraryW(UnrestrictedSkillSlots.dll) succeeds");
    if (!hmod) {
        return;
    }

    const auto init_fn = reinterpret_cast<nioh3_plugin_initialize_fn>(
        GetProcAddress(hmod, "nioh3_plugin_initialize"));
    EXPECT_TRUE(init_fn != nullptr, "GetProcAddress('nioh3_plugin_initialize') resolves");

    if (init_fn) {
        // 1. Null param -> graceful false
        EXPECT_TRUE(!init_fn(nullptr), "nioh3_plugin_initialize(nullptr) returns false");

        // 2. Old game version (2.0.2.0) and future game version (3.0.2.0) -> graceful false
        Nioh3PluginInitializeParam bad_ver{};
        bad_ver.loader_api_version = NIOH3_PLUGIN_API_VERSION;
        bad_ver.game_version_major = 2;
        bad_ver.game_version_minor = 0;
        bad_ver.game_version_patch = 1;
        bad_ver.game_version_build = 0;
        bad_ver.game_version_string = "2.0.2.0";
        bad_ver.game_root_dir = ".";
        bad_ver.plugins_dir = ".";
        EXPECT_TRUE(!init_fn(&bad_ver), "Old game version (2.0.2.0) rejected gracefully");

        bad_ver.game_version_major = 3;
        bad_ver.game_version_minor = 0;
        bad_ver.game_version_patch = 1;
        bad_ver.game_version_build = 0;
        bad_ver.game_version_string = "3.0.1.0";
        EXPECT_TRUE(!init_fn(&bad_ver), "Old game version (3.0.1.0) rejected gracefully");

        // 3. Matching version 3.0.1.0 on non-Nioh3 host exe -> AOB/bounds mismatch -> graceful false
        Nioh3PluginInitializeParam ok_ver = bad_ver;
        ok_ver.game_version_patch = 2;
        ok_ver.game_version_string = "3.0.2.0";
        EXPECT_TRUE(!init_fn(&ok_ver), "Non-Nioh3 host process rejected gracefully (bounds/AOB guard)");

        EXPECT_TRUE(std::filesystem::exists(log_copy), "Startup diagnostic log created next to DLL");
    }

    EXPECT_TRUE(FreeLibrary(hmod) != 0, "FreeLibrary(UnrestrictedSkillSlots.dll) unloads cleanly");
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path stage_root(argv[1]);
    std::printf("=== UnrestrictedSkillSlots v3.2.0 (v2.0.0-beta1 4-Mode Pairing) Verification Suite ===\n");
    TestDispatcherTableAndJsonParity();
    TestMonsterAndAiPassthrough();
    TestKatanaCrossSlotBugsAndMultiSlot();
    TestSpearFlyingMonkey();
    TestLfmbAnd4ModeSelect(stage_root);
    TestD7Site1();
    TestStaff(stage_root);
    TestHatchetsSharedEntryCoexistence();
    TestSite2VanillaShortcutAndExemptions();
    TestSafetyGuardsAndSeh();
    TestLiveBinaryAobAndVtableAnchors();
    TestDllAbiAndGracefulRejection();

    std::printf("\n=== SUMMARY: %d/%d assertions passed, %d failed ===\n",
                g_tests_passed, g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
