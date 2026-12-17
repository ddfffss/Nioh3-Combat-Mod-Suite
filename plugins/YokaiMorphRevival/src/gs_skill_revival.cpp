#include "gs_skill_revival.hpp"
#include <limits>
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

void GsRevivalApi::BindFromResolved(const ResolvedAddresses& r) noexcept {
    fn_request_preload = reinterpret_cast<ResMgr_RequestPreloadFn>(r.Addr(AobId::ResMgr_RequestPreload));
    fn_unload_asset    = reinterpret_cast<UnloadCharacterAssetFn>(r.Addr(AobId::UnloadCharacterAsset));
    fn_is_loaded       = reinterpret_cast<IsCharacterAssetLoadedFn>(r.Addr(AobId::IsCharacterAssetLoaded));
    fn_spawn_child_obj = reinterpret_cast<SpawnChildObjectFn>(r.Addr(AobId::SpawnChildObject));
    fn_get_child_entry = reinterpret_cast<GetChildSlotEntryFn>(r.Addr(AobId::GetChildSlotEntry));
    fn_get_child_char  = reinterpret_cast<GetChildCharacterFn>(r.Addr(AobId::GetChildCharacter));
    fn_despawn_slot    = reinterpret_cast<DespawnChildSlotFn>(r.Addr(AobId::DespawnChildSlot));
}

namespace {

// Positive tick deltas enter as binary32. At a mathematical integer N,
// their summed rounding errors are bounded by N * 2^-24. Snap only the
// comparison, never the running clock, and never an engine animation sample.
inline double CastFrameAge(double age) noexcept {
    constexpr double unit_roundoff = std::numeric_limits<float>::epsilon() * 0.5;
    const double n = std::round(age);
    return std::abs(age - n) < n * unit_roundoff ? n : age;
}

// Ame-no-Mitori uses the N2Port bundle on the Oh host. Ho-oh keeps its own
// character. Other classics are native Nioh 3 spirits or explicit proxies.
constexpr std::array<ClassicGsSpec, kClassicGsCatalogCount> kClassicGsCatalog = {{
    {
        1002u, kAmeNoMitoriCharaId, kAmeNoMitoriEntryAction, kAmeNoMitoriSecondAction, false, true, 100u, kAmeNoMitoriDurationCapFrames, true,
        {0.0f, 60.0f, 120.0f},
        "ame_no_mitori", "天御鸟", "Ame-no-Mitori", "天御雷风暴", "Celestial Lightning Tempest", "雷",
        "举符召唤，可残心取消。使用凰宿主，天御鸟外观与动作依赖 N2Port。",
        "Lightning",
        "Talisman summon with Ki-Pulse cancel. Uses Oh host; Ame-no-Mitori model and moves require N2Port."
    },

    // --- 7 Native Nioh 2 Guardian Spirits in Nioh 3 ---
    {
        197u, 0x000EDFE5u, 0x048Bu, 0x048Cu, false, false, 50u, 136u, false,
        {0.0f, 0.0f, 120.0f},
        "nekomata", "猫又", "Nekomata", "招雷苦无", "Electrified Kunai", "雷",
        "召唤猫又散射附雷苦无",
        "Lightning",
        "Summons Nekomata to scatter lightning-imbued kunai."
    },
    {
        115u, 0x000CA622u, 0x048Bu, 0x047Cu, false, false, 50u, 180u, false,
        {0.0f, 120.0f, 100.0f},
        "tengen_kujaku", "天眼孔雀", "Tengen Kujaku", "变幻越鸟", "Elemental Roulette", "四象",
        "召唤天眼孔雀释放四象元素轮转",
        "Four Elements",
        "Summons Tengen Kujaku to unleash a four-element storm."
    },
    {
        359u, 0x000DD6B9u, 0x048Bu, 0x048Cu, false, false, 50u, 121u, false,
        {0.0f, 0.0f, 140.0f},
        "enko", "焰虎", "Enko", "灼火虎爪", "Blazing Claw", "火",
        "召唤焰虎突进猛扑爆发火柱",
        "Fire",
        "Summons Enko to pounce forward and erupt fiery pillars."
    },
    {
        292u, 0x00074C7Fu, 0x048Bu, 0x048Bu, false, false, 50u, 133u, false,
        {0.0f, 0.0f, 110.0f},
        "shin_roku", "神鹿", "Shin-Roku", "神使鸣雷", "Divine Thunder", "雷",
        "召唤神鹿引动范围落雷",
        "Lightning",
        "Summons Shin-Roku to call down area-wide lightning strikes."
    },
    {
        273u, 0x0003E333u, 0x048Bu, 0x4E2Eu, false, false, 50u, 100u, false,
        {0.0f, 80.0f, 120.0f},
        "kurama_tengu", "鞍马天狗", "Kurama Tengu", "鞍马之山风", "Kurama's Tempest", "风",
        "召唤鞍马天狗掀起暴风斩击",
        "Wind",
        "Summons Kurama Tengu to unleash fierce tempest slashes."
    },
    {
        349u, 0x00093BCAu, 0x048Bu, 0x047Cu, false, false, 50u, 165u, true, // Strict 165f tail-stall cap!
        {0.0f, 110.0f, 120.0f},
        "ho_oh", "凤凰", "Ho-oh", "雷光滑翔", "Fulgent Flight", "雷",
        "召唤凤凰雷光滑翔清场",
        "Lightning",
        "Summons Ho-oh for a radiant lightning glide across the arena."
    },
    {
        3u, 0x000CA212u, 0x048Bu, 0x048Cu, false, false, 50u, 98u, false,
        {0.0f, 0.0f, 140.0f},
        "kongojishi", "金刚狮子", "Kongojishi", "密林雾散", "Devastation Shot", "火风",
        "召唤金刚狮子震地烈风轰击",
        "Fire / Wind",
        "Summons Kongojishi for a ground-shaking gale impact."
    },

    // --- 4 Classic Nioh 2 Proxy Spirits ---
    {
        1001u, 0x000DD6B9u, 0x048Bu, 0x048Cu, true, false, 50u, 121u, false,
        {0.0f, 0.0f, 140.0f},
        "makami", "真神 (代理)", "Makami (Proxy)", "真神炎舞", "Makami's Fire Leap", "火",
        "借用焰虎的模型和招式。",
        "Fire",
        "Uses Enko's model and attack moveset."
    },
    {
        1003u, 0x000BADD7u, 0x048Bu, 0x047Cu, true, false, 50u, 150u, false,
        {0.0f, 20.0f, 140.0f},
        "kagewani", "影鳄 (代理)", "Kagewani (Proxy)", "黑波噬咬", "Shadow Shark Surge", "水",
        "借用金虎鲸的模型和招式。",
        "Water",
        "Uses Shachihoko's model and attack moveset."
    },
    {
        1004u, 0x0003F452u, 0x048Cu, 0x048Bu, true, false, 50u, 156u, false,
        {0.0f, 0.0f, 140.0f},
        "baku", "梦貘 (代理)", "Baku (Proxy)", "噩梦吞噬", "Nightmare Miasma", "妖/火风",
        "借用火属性金刚狮子的模型和招式。",
        "Corruption / Fire",
        "Uses Fire Kongojishi's model and attack moveset."
    },
    {
        1005u, 0x00074C7Fu, 0x048Bu, 0x048Bu, true, false, 50u, 133u, false,
        {0.0f, 0.0f, 110.0f},
        "hakutaku", "白泽 (代理)", "Hakutaku (Proxy)", "白泽雷诫", "Hakutaku's Thunderbolts", "雷",
        "借用神鹿的模型和招式。",
        "Lightning",
        "Uses Shin-Roku's model and attack moveset."
    },
}};

constexpr float kRadToDeg = 57.29577951308232f;

// Pure-C SEH Helpers

bool SehPreloadGs(const GsRevivalApi* api, uint32_t chara_id) noexcept {
    __try {
        if (api && api->fn_request_preload && chara_id != 0u) {
            api->fn_request_preload(chara_id, kGuardianSpiritPreloadMode, 0u);
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

void SehUnloadGs(const GsRevivalApi* api, uint32_t chara_id) noexcept {
    __try {
        if (api && api->fn_unload_asset && chara_id != 0u) {
            api->fn_unload_asset(chara_id, static_cast<int32_t>(kGuardianSpiritPreloadMode), 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehIsGsLoaded(const GsRevivalApi* api, uint32_t chara_id) noexcept {
    __try {
        if (!api || !api->fn_is_loaded || chara_id == 0u) {
            return false;
        }
        return api->fn_is_loaded(chara_id, 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* SehGetPlayerActionFsm(void* player_actor) noexcept {
    __try {
        if (!player_actor) {
            return nullptr;
        }
        const auto* logic = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x3B0u);
        return logic ? *reinterpret_cast<void* const*>(logic + 0x08u) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SehForcePlayerAction(const MorphEngineApi* morph_api, void* player_actor, uint32_t action_code) noexcept {
    if (!morph_api || !player_actor) {
        return false;
    }
    return ActionArbiter::ForceChangeAction(
        *morph_api, player_actor, action_code, 0u, 0.0f, ActionCaller::GuardianSpirit);
}

// v4.1 Bug 4A: True engine animation frame reader via Motion_GetFrame_481414 (0x00481414)
// with exact struct fallback matching 0x00481414 disassembly:
//   *(u8*)(p40+0x10D7) -> *(f32*)(p40+0x1060),
//   else *(u8*)(p40+0x1183) -> *(f32*)(p40+0x10F0),
//   else *(u8*)(p40+0x0BC0) -> *(f32*)(p40+0x0B38),
//   else *(f32*)(p40+0x0290).
bool SehReadPlayerAnimFrame(const MorphEngineApi* morph_api, void* player_actor, float* out_frame) noexcept {
    __try {
        if (!player_actor || !out_frame) {
            return false;
        }
        auto* anim_comp = *reinterpret_cast<uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x40u);
        if (!anim_comp) {
            return false;
        }
        float f = -1.0f;
        if (morph_api && morph_api->fn_motion_get_frame) {
            f = morph_api->fn_motion_get_frame(anim_comp, 0u, 0u);
        } else {
            if (*reinterpret_cast<const uint8_t*>(anim_comp + 0x10D7u) != 0u) {
                f = *reinterpret_cast<const float*>(anim_comp + 0x1060u);
            } else if (*reinterpret_cast<const uint8_t*>(anim_comp + 0x1183u) != 0u) {
                f = *reinterpret_cast<const float*>(anim_comp + 0x10F0u);
            } else if (*reinterpret_cast<const uint8_t*>(anim_comp + 0x0BC0u) != 0u) {
                f = *reinterpret_cast<const float*>(anim_comp + 0x0B38u);
            } else {
                f = *reinterpret_cast<const float*>(anim_comp + 0x0290u);
            }
        }
        if (!std::isfinite(f) || f < 0.0f || f > 10000.0f) {
            return false;
        }
        *out_frame = f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehReadPlayerActionCode(void* player_actor, uint16_t* out_code) noexcept {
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
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Wave 8: Upper-body action code reader for walk-cast 0x2988 ([fsm + 0x2E8] -> [+0x20] -> *(u16*)(+0x0C)).
bool SehReadPlayerUpperActionCode(void* player_actor, uint16_t* out_code) noexcept {
    __try {
        if (!player_actor || !out_code) {
            return false;
        }
        const auto* logic = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x3B0u);
        const auto* fsm   = logic ? *reinterpret_cast<const uint8_t* const*>(logic + 0x08u) : nullptr;
        const auto* aobj  = fsm ? *reinterpret_cast<const uint8_t* const*>(fsm + 0x2E8u) : nullptr;
        const auto* sec1  = aobj ? *reinterpret_cast<const uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (!sec1) {
            return false;
        }
        *out_code = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Wave 8: Upper-body animation frame reader for walk-cast 0x2988 (AnimComp at player+0x40):
//   *(u8*)(anim+0x1233) != 0 -> *(f32*)(anim+0x11A0),
//   else *(u8*)(anim+0xC50) != 0 -> *(f32*)(anim+0xBC8),
//   else *(f32*)(anim+0x348).
bool SehReadPlayerUpperAnimFrame(void* player_actor, float* out_frame) noexcept {
    __try {
        if (!player_actor || !out_frame) {
            return false;
        }
        const auto* anim_comp = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(player_actor) + 0x40u);
        if (!anim_comp) {
            return false;
        }
        float f = -1.0f;
        if (*reinterpret_cast<const uint8_t*>(anim_comp + 0x1233u) != 0u) {
            f = *reinterpret_cast<const float*>(anim_comp + 0x11A0u);
        } else if (*reinterpret_cast<const uint8_t*>(anim_comp + 0x0C50u) != 0u) {
            f = *reinterpret_cast<const float*>(anim_comp + 0x0BC8u);
        } else {
            f = *reinterpret_cast<const float*>(anim_comp + 0x0348u);
        }
        if (!std::isfinite(f) || f < 0.0f || f > 10000.0f) {
            return false;
        }
        *out_frame = f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

constexpr bool IsTalismanCastActionFamily(uint16_t code) noexcept {
    return code == kActionTalismanSummonCast ||
           code == kActionTalismanSummonUpper ||
           code == kActionTalismanSummonWalk;
}

void SehDespawnGsSlot(const GsRevivalApi* api, void* player_actor) noexcept {
    __try {
        if (!api || !api->fn_despawn_slot || !player_actor) {
            return;
        }
        void* fsm = SehGetPlayerActionFsm(player_actor);
        if (fsm) {
            api->fn_despawn_slot(fsm, kGuardianSpiritDedicatedSlot);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehReadPlayerPosAndYaw(const MorphEngineApi* morph_api, void* player_actor, Vec4* out_pos, float* out_yaw_rad) noexcept {
    __try {
        if (!player_actor || !out_pos || !out_yaw_rad) {
            return false;
        }
        std::memcpy(out_pos, static_cast<const uint8_t*>(player_actor) + 0x110u, sizeof(Vec4));
        if (!std::isfinite(out_pos->x) || !std::isfinite(out_pos->y) || !std::isfinite(out_pos->z)) {
            return false;
        }
        float yaw = 0.0f;
        if (morph_api && morph_api->fn_char_get_yaw_rad) {
            yaw = morph_api->fn_char_get_yaw_rad(player_actor);
            if (!std::isfinite(yaw)) {
                yaw = 0.0f;
            }
        }
        *out_yaw_rad = yaw;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehSetPlayerYawDeg(const MorphEngineApi* morph_api, void* player_actor, float yaw_deg) noexcept {
    if (morph_api && player_actor && std::isfinite(yaw_deg)) {
        (void)ActionArbiter::SetCharPosAndYaw(
            *morph_api, player_actor, nullptr, true, true, yaw_deg, ActionCaller::GuardianSpirit);
    }
}

bool SehSpawnClassicGsObject(
    const GsRevivalApi* api,
    void*               player_actor,
    uint32_t            chara_id,
    uint32_t            action_code,
    const Vec4*         spawn_pos,
    float               yaw_rad) noexcept {
    __try {
        if (!api || !api->fn_spawn_child_obj || !player_actor || !spawn_pos || chara_id == 0u) {
            return false;
        }
        void* player_fsm = SehGetPlayerActionFsm(player_actor);
        if (!player_fsm) {
            return false;
        }
        alignas(16) float mat[16]{};
        SummonReiryokuManager::BuildYawSpawnMatrix(yaw_rad, *spawn_pos, mat);

        api->fn_spawn_child_obj(
            player_fsm,
            chara_id,
            mat,
            nullptr,
            kGuardianSpiritDedicatedSlot,
            -1,
            action_code,
            0u,
            -1,
            0u,
            1u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Shared by the native entries and their named proxy variants. Values are
// action-state metadata, not asset or effect identifiers. Each tuple has
// been checked against the selected P1 profile in checks/guardian_routes.py.
struct GuardianRoute {
    uint32_t character, attack, entry_motion, appear_a, appear_b;
};
constexpr GuardianRoute kRoutes[] = {
    {kAmeNoMitoriCharaId, kAmeNoMitoriEntryAction, 9200u, 9200u, 9200u},
    {0x000EDFE5u, 0x048Bu, 9100u, 9000u, 9001u},
    {0x000CA622u, 0x048Bu, 9100u, 9000u, 9001u},
    {0x000DD6B9u, 0x048Bu, 9100u, 9000u, 9001u},
    {0x00074C7Fu, 0x048Bu, 9110u, 9000u, 9001u},
    {0x0003E333u, 0x048Bu, 9210u, 9200u, 9200u},
    {0x00093BCAu, 0x048Bu, 9210u, 9200u, 9200u},
    {0x000CA212u, 0x048Bu, 9500u, 9400u, 9400u},
    {0x000BADD7u, 0x048Bu, 9210u, 9400u,    3u},
    {0x0003F452u, 0x048Cu, 9510u, 9400u, 9400u},
};
constexpr const GuardianRoute* FindRoute(const ClassicGsSpec& spec) noexcept {
    for (const auto& route : kRoutes) {
        if (spec.chara_id == route.character && spec.action_code == route.attack) return &route;
    }
    return nullptr;
}

struct GsChildInspect {
    bool     available     = false;
    uint32_t chara_id      = 0u;
    int32_t  pending_req   = -1;
    bool     has_child     = false;
    void*    child_char    = nullptr;
    uint32_t lifecycle_8a4 = 0u;
    bool     has_action    = false;
    uint16_t action_code   = 0u;

    uint32_t motion        = 0u;

    // Wave 2 isolated 01[278] Ame-no-Mitori states (0x518A -> 0x518B; vanilla 0x048A/0x048B untouched).
    bool mitori_action() const noexcept {
        return has_action && chara_id == kAmeNoMitoriCharaId &&
               ((action_code == kAmeNoMitoriEntryAction && motion == 9200u) ||
                (action_code == kAmeNoMitoriSecondAction && motion == 9210u));
    }

    bool at_attack(const ClassicGsSpec& spec) const noexcept {
        if (!has_child || !has_action || chara_id != spec.chara_id) return false;
        if (spec.id == kAmeNoMitoriGsId) return mitori_action();
        const auto* route = FindRoute(spec);
        return route && action_code == route->attack && motion == route->entry_motion;
    }
    bool at_bootstrap(const ClassicGsSpec& spec) const noexcept {
        if (!has_child || !has_action || chara_id != spec.chara_id) return false;
        const auto* route = FindRoute(spec);
        if (!route) return false;
        // Never restart on a motion number alone. In particular 0x0C52/9210
        // is the normal immediate transition to the bird's first action.
        return action_code == 0x0000u || action_code == 0x045Cu ||
               (action_code == 0x047Au && motion == route->appear_a) ||
               (action_code == 0x047Bu && motion == route->appear_b) ||
               (spec.id == kAmeNoMitoriGsId && action_code == 0x048Au && motion == route->entry_motion);
    }

    bool pending() const noexcept { return pending_req >= 0; }
    bool occupied() const noexcept { return has_child || pending(); }
};

void SehInspectGsSlot(const GsRevivalApi* api, void* player_actor, GsChildInspect* out) noexcept {
    __try {
        if (!api || !api->fn_get_child_entry || !api->fn_get_child_char || !player_actor || !out) {
            return;
        }
        void* player_fsm = SehGetPlayerActionFsm(player_actor);
        if (!player_fsm) {
            return;
        }
        void* entry = api->fn_get_child_entry(player_fsm, kGuardianSpiritDedicatedSlot);
        if (!entry) {
            out->available = true;
            return;
        }
        // Same slot fields as SummonReiryokuManager's existing hardware child check.
        const auto* raw = static_cast<const uint8_t*>(entry);
        out->chara_id = *reinterpret_cast<const uint32_t*>(raw + 0x60u);
        out->pending_req = *reinterpret_cast<const int32_t*>(raw + 0x64u);
        void* child = api->fn_get_child_char(entry);
        out->available = true;
        if (!child) {
            return;
        }
        out->has_child     = true;
        out->child_char    = child;
        out->lifecycle_8a4 = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(child) + 0x8B8u);

        const auto* logic = *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(child) + 0x3B0u);
        const auto* fsm   = logic ? *reinterpret_cast<const uint8_t* const*>(logic + 0x08u) : nullptr;
        const auto* aobj  = fsm ? *reinterpret_cast<const uint8_t* const*>(fsm + 0xE8u) : nullptr;
        const auto* sec1  = aobj ? *reinterpret_cast<const uint8_t* const*>(aobj + 0x20u) : nullptr;
        if (sec1) {
            out->has_action  = true;
            out->action_code = *reinterpret_cast<const uint16_t*>(sec1 + 0x0Cu);
            out->motion = *reinterpret_cast<const uint32_t*>(sec1 + 0x20u);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out) *out = GsChildInspect{};
    }
}

bool SehForceGsChildAction(const MorphEngineApi* morph_api, void* child_char, uint32_t action_code) noexcept {
    if (!morph_api || !child_char) {
        return false;
    }
    return ActionArbiter::ForceChangeAction(
        *morph_api, child_char, action_code, 0u, 0.0f, ActionCaller::GuardianSpirit);
}

struct ChildModelDiag {
    void*   model       = nullptr;
    float   alpha_pre   = -1.0f;
    uint8_t hidden      = 0u;
    bool    fade_called = false;
    float   cpos[3]{};
    float   ppos[3]{};
};

void SehForceChildVisibleAndDiag(
    const MorphEngineApi* api,
    void*                 child_char,
    void*                 player_actor,
    ChildModelDiag*       out) noexcept {
    __try {
        if (!out) {
            return;
        }
        *out = ChildModelDiag{};
        if (child_char) {
            auto* child_bytes = static_cast<uint8_t*>(child_char);
            std::memcpy(out->cpos, child_bytes + 0x110u, sizeof(out->cpos));
            auto* child_model = *reinterpret_cast<uint8_t* const*>(child_bytes + 0x20u);
            out->model = child_model;
            if (child_model) {
                out->alpha_pre = *reinterpret_cast<const float*>(child_model + 0x248u);
                out->hidden    = *reinterpret_cast<const uint8_t*>(child_model + 0x3B1u);
                if (out->hidden != 0u) {
                    *reinterpret_cast<uint8_t*>(child_model + 0x3B1u) = 0u;
                }
                if (api && api->fn_model_start_dissolve_fade) {
                    api->fn_model_start_dissolve_fade(child_model + 0x240u, 1.0f, 1.0f);
                    out->fade_called = true;
                }
            }
        }
        if (player_actor) {
            std::memcpy(out->ppos, static_cast<const uint8_t*>(player_actor) + 0x110u, sizeof(out->ppos));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehPlayGsVfxPreset(const MorphEngineApi* morph_api, void* actor, uint32_t vfx_id) noexcept {
    __try {
        if (!morph_api || !morph_api->summon.fn_effect_play_on_char || !actor || vfx_id == 0u) {
            return;
        }
        void* eff = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(actor) + 0x70u);
        if (eff) {
            morph_api->summon.fn_effect_play_on_char(eff, vfx_id, kMorphVfxSlot);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Keep the existing classic cue separate. The bird already has a talisman and
// native host events. A style switch or transformation flash is not its lightning.
void SehPlayClassicFeedback(
    const MorphEngineApi* morph_api,
    const PluginConfig&   cfg,
    void*                 player_actor,
    const Vec4&           pos) noexcept {
    __try {
        if (cfg.enable_morph_vfx) {
            SehPlayGsVfxPreset(morph_api, player_actor, kMorphVfxEnterHeavy);
        }
        if (cfg.enable_morph_sfx && morph_api->fn_sound_play_se2d && cfg.morph_enter_se_id != 0u) {
            (void)morph_api->fn_sound_play_se2d(cfg.morph_enter_se_id);
        }
        if (cfg.enable_camera_quake && morph_api->fn_camera_quake && cfg.camera_quake_scale > 0.0f) {
            alignas(16) Vec4 aligned = pos;
            aligned.w = 1.0f;
            morph_api->fn_camera_quake(kMorphQuakeEnterId, &aligned, 0.70f * cfg.camera_quake_scale);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool CheckGsFunding(const SummonReiryokuApi& api, void* actor, float cost, const ReiryokuSource& source) noexcept {
    ReiryokuSnapshot live{};
    return SummonReiryokuManager::CanAffordReiryoku(api, actor, cost, &live) &&
           std::isfinite(live.current) && std::isfinite(live.max) && live.current >= cost &&
           live.source.SameAs(source);
}

uint32_t ComputeEffectiveReiryokuCostInt(
    uint32_t base_cost_int,
    float    cost_scale) noexcept {
    if (!std::isfinite(cost_scale)) {
        return base_cost_int; // Same fallback as an invalid INI multiplier.
    }
    if (base_cost_int == 0u || cost_scale <= 0.0f) {
        return 0u;
    }
    const double scaled = std::round(static_cast<double>(base_cost_int) * static_cast<double>(cost_scale));
    constexpr auto max_cost = (std::numeric_limits<uint32_t>::max)();
    return scaled >= static_cast<double>(max_cost) ? max_cost : static_cast<uint32_t>(scaled);
}

uint32_t EffectiveGsCost(const ClassicGsSpec& spec, const PluginConfig& cfg) noexcept {
    return ComputeEffectiveReiryokuCostInt(
        spec.is_ultimate ? cfg.ult_gs_cost_int : spec.reiryoku_cost_int, cfg.classic_gs_cost_scale);
}

} // namespace

const std::array<ClassicGsSpec, kClassicGsCatalogCount>& GetClassicGsCatalog() noexcept {
    return kClassicGsCatalog;
}

const ClassicGsSpec* FindClassicGsById(uint32_t gs_id) noexcept {
    for (const auto& s : kClassicGsCatalog) {
        if (s.id == gs_id) {
            return &s;
        }
    }
    return nullptr;
}

std::vector<ClassicGsView> BuildClassicGsViews() {
    return BuildClassicGsViews(PluginConfig{});
}

std::vector<ClassicGsView> BuildClassicGsViews(const PluginConfig& cfg) {
    std::vector<ClassicGsView> out;
    out.reserve(kClassicGsCatalogCount);
    for (const auto& s : kClassicGsCatalog) {
        ClassicGsView v{};
        v.id                = s.id;
        v.chara_id          = s.chara_id;
        v.action_code       = s.action_code;
        v.is_proxy          = s.is_proxy;
        v.is_ultimate       = s.is_ultimate;
        v.reiryoku_cost_int = EffectiveGsCost(s, cfg);
        v.badge_key         = s.badge_key;
        v.name_zh           = s.name_zh;
        v.name_en           = s.name_en;
        v.skill_name_zh     = s.skill_name_zh;
        v.element_zh        = s.element_zh;
        v.summary_zh        = s.summary_zh;
        v.skill_name_en     = s.skill_name_en ? s.skill_name_en : "";
        v.element_en        = s.element_en ? s.element_en : "";
        v.summary_en        = s.summary_en ? s.summary_en : "";
        out.push_back(std::move(v));
    }
    return out;
}

void GsSkillRevivalController::Configure(const PluginConfig& cfg, GsLogFn log_fn) noexcept {
    if (!cfg.enable_classic_gs_revival) CancelPendingCast();
    cfg_    = cfg;
    log_fn_ = log_fn;
}

void GsSkillRevivalController::LogEvent(const char* fmt, ...) noexcept {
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

void GsSkillRevivalController::StopTalismanHandVfx(const MorphEngineApi* morph_api) noexcept {
    if (talisman_hand_vfx_handle_ != 0u) {
        if (morph_api != nullptr) {
            (void)ProxyMorphController::StopGlobalRawEffect(*morph_api, talisman_hand_vfx_handle_, 0.0f);
        } else {
            pending_stop_hand_vfx_handle_ = talisman_hand_vfx_handle_;
        }
        talisman_hand_vfx_handle_ = 0u;
    }
    talisman_release_real60_ = -1.0;
}

void GsSkillRevivalController::ClearTalisman(const MorphEngineApi* morph_api) noexcept {
    StopTalismanHandVfx(morph_api);
    talisman_cast_active_      = false;
    talisman_actor_            = nullptr;
    talisman_wait_anim_reset_  = false;
    talisman_had_animation_    = false;
    talisman_previous_frame_   = 0.0f;
    talisman_had_action_reader_ = false;
    talisman_entered_action_    = false;
    talisman_kipulse_buffered_ = false;
    talisman_elapsed_real60_   = 0.0f;
    talisman_before_entry_real60_ = 0.0f;
}

void GsSkillRevivalController::ReportRoute(
    const MorphEngineApi& api, void* player, void* fresh_child, uint64_t cast, uint32_t id,
    const char* event, uint32_t action, uint32_t motion, double age, uint64_t callbacks, float anim) noexcept {
    if (!log_fn_) return;
    if (fresh_child && anim < 0.0f) (void)SehReadPlayerAnimFrame(&api, fresh_child, &anim);
    bool geometry = false;
    float horizontal = -1.0f, vertical = 0.0f;
    if (id == kAmeNoMitoriGsId && fresh_child && player && cfg_.enable_lock_on_snap) {
        alignas(16) Vec4 origin{}, child{};
        float yaw = 0.0f;
        // Re-use the existing position reader without invoking the player yaw function
        // on the summon. Read a current lock, never store the target across ticks.
        if (SehReadPlayerPosAndYaw(nullptr, player, &origin, &yaw) &&
            SehReadPlayerPosAndYaw(nullptr, fresh_child, &child, &yaw)) {
            const auto lock = ProxyMorphController::QueryValidLockOnTarget(
                api, player, fresh_child, origin, cfg_.lock_on_max_distance_cm);
            if (lock.valid) {
                horizontal = std::hypot(child.x - lock.pos.x, child.z - lock.pos.z);
                vertical = child.y - lock.pos.y;
                geometry = std::isfinite(horizontal) && std::isfinite(vertical);
            }
        }
    }
    LogEvent("[GS P2] cast=%llu id=%u event=%s action=0x%04X motion=%u anim=%.3f age60=%.3f "
             "callbacks=%llu lock=%d horizontal=%.2f dy=%.2f", cast, id, event, action, motion, anim,
             age, callbacks, geometry ? 1 : 0, geometry ? horizontal : -1.0f, geometry ? vertical : 0.0f);
}

void GsSkillRevivalController::NotifyActorHitboxSpawned(void* actor) noexcept {
    if (!actor) {
        return;
    }
    if (active_child_atomic_.load(std::memory_order_acquire) == actor) {
        cast_hitboxes_spawned_.fetch_add(1u, std::memory_order_relaxed);
    }
}

void GsSkillRevivalController::SampleAttack(
    const MorphEngineApi& api, void* player, void* fresh_child,
    uint32_t action, uint32_t motion, bool changed) noexcept {
    auto& w = mitori_watch_;
    if (!w.cast || !fresh_child) return;
    const bool is_swoop_act  = (action == kAmeNoMitoriEntryAction && motion == 9200u);
    const bool is_strike_act = (action == kAmeNoMitoriSecondAction && motion == 9210u);
    const bool dive   = !w.saw_swoop && is_swoop_act;
    const bool strike = !w.saw_strike && is_strike_act;
    const bool need_vfx = cfg_.enable_morph_vfx && (
        (is_swoop_act && (!w.vfx_swoop1 || !w.vfx_swoop2)) ||
        (is_strike_act && (!w.vfx_clap1 || !w.vfx_clap2 || !w.vfx_clap3)));
    if (!dive && !strike && !changed && !need_vfx) return;
    float anim = -1.0f;
    const bool sampled = SehReadPlayerAnimFrame(&api, fresh_child, &anim);
    const double age = w.submission_delay + active_summon_frames_ + frame_accum_;
    if (changed && log_fn_) ReportRoute(api, player, fresh_child, w.cast, kAmeNoMitoriGsId,
        "route", action, motion, age, w.observed, anim);
    if (!sampled) return;

    // Wave 8 Ironclad 0x1455-resident One-Shot Thunderbolts:
    //   - 0x518A swoop: 0x187A8 (f6, scale=0.75f) + 0x1878A (f18, scale=0.75f) on kBoneFloor (zero looping 0x2725E/0x2C114!)
    //   - 0x518B wing-claps: Ground-level world-space 4x4 bolts via EffectMgr_SpawnInternal_4CE90C (NEVER floating at Y+110!)
    if (cfg_.enable_morph_vfx) {
        if (is_swoop_act) {
            if (!w.vfx_swoop1 && anim >= 6.0f) {
                w.vfx_swoop1 = true;
                uint32_t ha = 0u;
                const bool oka = ProxyMorphController::SpawnGlobalRawEffect(
                    api, fresh_child, kVfxRawMitoriSwoopBoltA, &ha, kBoneFloor, 0.75f);
                LogEvent("[GS VFX] cast=%llu stage=swoop1 anim=%.2f a_ok=%u a_h=0x%X",
                         w.cast, anim, oka ? 1u : 0u, ha);
            }
            if (!w.vfx_swoop2 && anim >= 18.0f) {
                w.vfx_swoop2 = true;
                uint32_t ha = 0u;
                const bool oka = ProxyMorphController::SpawnGlobalRawEffect(
                    api, fresh_child, kVfxRawMitoriSwoopBoltB, &ha, kBoneFloor, 0.75f);
                LogEvent("[GS VFX] cast=%llu stage=swoop2 anim=%.2f a_ok=%u a_h=0x%X",
                         w.cast, anim, oka ? 1u : 0u, ha);
            }
        } else if (is_strike_act) {
            void* bolt_target = fresh_child;
            alignas(16) Vec4 child_pos{};
            float child_yaw = 0.0f;
            const bool have_cpos = SehReadPlayerPosAndYaw(nullptr, fresh_child, &child_pos, &child_yaw);
            alignas(16) Vec4 ground{
                have_cpos ? child_pos.x : mitori_track_.spawn_x,
                mitori_track_.active ? mitori_track_.base_y : (have_cpos ? child_pos.y : 0.0f),
                have_cpos ? child_pos.z : mitori_track_.spawn_z,
                1.0f
            };
            bool locked_bolt = false;
            if (have_cpos && api.fn_get_lock_on_target) {
                alignas(16) Vec4 ppos{};
                float pyaw = 0.0f;
                const bool have_ppos = SehReadPlayerPosAndYaw(nullptr, player, &ppos, &pyaw);
                const LockOnTargetInfo lock = ProxyMorphController::QueryValidLockOnTarget(
                    api, player, fresh_child, have_ppos ? ppos : child_pos, cfg_.lock_on_max_distance_cm);
                if (lock.valid && lock.target != nullptr) {
                    const float bdx = lock.pos.x - child_pos.x;
                    const float bdy = lock.pos.y - child_pos.y;
                    const float bdz = lock.pos.z - child_pos.z;
                    if (bdx * bdx + bdy * bdy + bdz * bdz <= (480.0f * 480.0f)) {
                        bolt_target = lock.target;
                        ground = Vec4{lock.pos.x, lock.pos.y, lock.pos.z, 1.0f};
                        locked_bolt = true;
                    }
                }
            }
            const float fwd_x   = mitori_track_.active ? mitori_track_.fwd_x : 0.0f;
            const float fwd_z   = mitori_track_.active ? mitori_track_.fwd_z : 1.0f;
            const float right_x = -fwd_z;
            const float right_z =  fwd_x;
            const uint32_t world_flag = (api.fn_effect_mgr_spawn_internal != nullptr) ? 1u : 0u;
            auto offset_ground = [&](float fwd_cm, float right_cm) noexcept -> Vec4 {
                return Vec4{
                    ground.x + fwd_x * fwd_cm + right_x * right_cm,
                    ground.y,
                    ground.z + fwd_z * fwd_cm + right_z * right_cm,
                    1.0f
                };
            };
            if (!w.vfx_clap1 && anim >= 10.0f) {
                w.vfx_clap1 = true;
                uint32_t ha = 0u, hb = 0u;
                const Vec4 pos_b = offset_ground(90.0f, -150.0f);
                const bool oka = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBolt1A, ground, &ha, 1.0f, bolt_target);
                const bool okb = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBeamGold, pos_b, &hb, 0.85f, bolt_target);
                LogEvent("[GS VFX] cast=%llu stage=clap1 anim=%.2f world=%u lock_bolt=%u a_ok=%u a_h=0x%X b_ok=%u b_h=0x%X",
                         w.cast, anim, world_flag, locked_bolt ? 1u : 0u, oka ? 1u : 0u, ha, okb ? 1u : 0u, hb);
            }
            if (!w.vfx_clap2 && anim >= 52.0f) {
                w.vfx_clap2 = true;
                uint32_t ha = 0u, hb = 0u;
                const Vec4 pos_b = offset_ground(90.0f, 150.0f);
                const bool oka = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBolt2A, ground, &ha, 1.0f, bolt_target);
                const bool okb = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBeamBlue, pos_b, &hb, 0.85f, bolt_target);
                LogEvent("[GS VFX] cast=%llu stage=clap2 anim=%.2f world=%u lock_bolt=%u a_ok=%u a_h=0x%X b_ok=%u b_h=0x%X",
                         w.cast, anim, world_flag, locked_bolt ? 1u : 0u, oka ? 1u : 0u, ha, okb ? 1u : 0u, hb);
            }
            if (!w.vfx_clap3 && anim >= 105.0f) {
                w.vfx_clap3 = true;
                uint32_t ha = 0u, hb = 0u, hc = 0u;
                const Vec4 pos_b = offset_ground(140.0f, -160.0f);
                const Vec4 pos_c = offset_ground(140.0f,  160.0f);
                const bool oka = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBolt3A, ground, &ha, 1.10f, bolt_target);
                const bool okb = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBolt1A, pos_b, &hb, 0.90f, bolt_target);
                const bool okc = ProxyMorphController::SpawnGlobalRawEffectWorld(
                    api, kVfxRawMitoriSkyBolt2A, pos_c, &hc, 0.90f, bolt_target);
                LogEvent("[GS VFX] cast=%llu stage=clap3 anim=%.2f world=%u lock_bolt=%u a_ok=%u a_h=0x%X b_ok=%u b_h=0x%X c_ok=%u c_h=0x%X",
                         w.cast, anim, world_flag, locked_bolt ? 1u : 0u, oka ? 1u : 0u, ha, okb ? 1u : 0u, hb, okc ? 1u : 0u, hc);
            }
        }
    }

    if (!log_fn_) return;
    auto log_rel_pos = [&](const char* stage) noexcept {
        alignas(16) Vec4 ppos{}, cpos{};
        float pyaw = 0.0f, cyaw = 0.0f;
        if (SehReadPlayerPosAndYaw(nullptr, player, &ppos, &pyaw) &&
            SehReadPlayerPosAndYaw(nullptr, fresh_child, &cpos, &cyaw)) {
            const float dx = cpos.x - ppos.x;
            const float dy = cpos.y - ppos.y;
            const float dz = cpos.z - ppos.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            LogEvent("[GS POS] cast=%llu stage=%s dx=%.1f dy=%.1f dz=%.1f dist=%.1f",
                     w.cast, stage, dx, dy, dz, dist);
        }
    };
    // Wave 4 01[278] sec2[7..10] windows (0x518A f6..31, 0x518B f10..37/52..83/105..144).
    if (dive && anim >= 6.0f && anim < 46.0f) {
        w.saw_swoop = true;
        ReportRoute(api, player, fresh_child, w.cast, kAmeNoMitoriGsId,
            "swoop", action, motion, age, w.observed, anim);
        log_rel_pos("swoop");
    } else if (strike && anim >= 10.0f && anim < 38.0f) {
        w.saw_strike = true;
        ReportRoute(api, player, fresh_child, w.cast, kAmeNoMitoriGsId,
            "strike", action, motion, age, w.observed, anim);
        log_rel_pos("strike");
    }
}

void GsSkillRevivalController::SampleMitoriDamage(
    const SoulCoreStatScaler* scaler, uint32_t action, uint32_t motion) noexcept {
    auto& w = mitori_watch_;
    if (!w.source) return;
    const bool same = scaler == w.source;
    const uint64_t count = same ? scaler->SlotDamageObservations(SoulCoreStatScaler::kGsSlotIndex) : 0u;
    if (!same || count < w.prior) {
        LogEvent("[GS WATCH GAP] id=%u cast=%llu source_changed=%d last60=%.3f",
                 kAmeNoMitoriGsId, w.cast, same ? 0 : 1, w.age);
        w.source = nullptr;
        return;
    }
    const float age = static_cast<float>(active_summon_frames_) + frame_accum_;
    const uint64_t delta = count - w.prior;
    if (delta) {
        w.observed += delta;
        // A callback between polls cannot be attributed to either end of a
        // motion transition. Keep both samples and their interval, not a hit frame.
        LogEvent("[GS DAMAGE SAMPLE] id=%u cast=%llu delta=%llu total=%llu from60=%.3f to60=%.3f "
                 "prev=0x%04X/%u now=0x%04X/%u",
                 kAmeNoMitoriGsId, w.cast, delta, w.observed, w.age, age,
                 w.action, w.motion, action, motion);
    }
    w.prior = count;
    w.age = age;
    w.action = action;
    w.motion = motion;
}

void GsSkillRevivalController::ClearActiveSummon(SoulCoreStatScaler* stat_scaler, const char* reason) noexcept {
    const uint64_t hb_count = cast_hitboxes_spawned_.exchange(0u, std::memory_order_relaxed);
    if (mitori_watch_.cast) {
        const auto& w = mitori_watch_;
        LogEvent("[GS P2] cast=%llu id=%u event=end action=0x%04X motion=%u anim=-1.000 age60=%.3f "
                 "callbacks=%llu reason=%s swoop=%d strike=%d hb=%llu", w.cast, kAmeNoMitoriGsId,
                 w.action, w.motion, w.submission_delay + active_summon_frames_ + frame_accum_,
                 w.observed, reason, w.saw_swoop ? 1 : 0, w.saw_strike ? 1 : 0,
                 static_cast<unsigned long long>(hb_count));
        LogEvent("[GS WATCH END] id=%u cast=%llu reason=%s observed=%llu source=%d last60=%.3f hb=%llu",
                 kAmeNoMitoriGsId, w.cast, reason, w.observed, w.source ? 1 : 0, w.age,
                 static_cast<unsigned long long>(hb_count));
        mitori_watch_ = {};
    }
    if (stat_scaler && active_summon_running_) stat_scaler->ClearGsSlotScaling();
    active_summon_running_    = false;
    active_actor_             = nullptr;
    active_child_             = nullptr;
    active_child_atomic_.store(nullptr, std::memory_order_release);
    active_summon_chara_id_   = 0u;
    active_summon_frames_     = 0u;
    active_summon_cap_frames_ = 0u;
    observed_child_motion_    = UINT32_MAX;
    observed_child_action_    = UINT32_MAX;
    action_kick_sent_         = false;
    frame_accum_              = 0.0f;
    mitori_track_             = {};
}

void GsSkillRevivalController::Reset(const GsRevivalApi& api, bool unload_assets) noexcept {
    // The watchdog may call Reset after the player was destroyed. Never touch
    // stored player/child pointers here.
    if (unload_assets) {
        if (preloaded_chara_id_) SehUnloadGs(&api, preloaded_chara_id_);
        if (standby_chara_id_) SehUnloadGs(&api, standby_chara_id_);
        if (retained_chara_id_) SehUnloadGs(&api, retained_chara_id_);
        preloaded_chara_id_ = 0u;
        standby_chara_id_ = 0u;
        retained_chara_id_ = 0u;
    }
    pending_ = {};
    ClearTalisman();
    pending_stop_hand_vfx_handle_ = 0u;
    ClearActiveSummon(nullptr, "reset");
    talisman_spawned_gs_ = false;
    last_player_forced_action_ = 0u;
    flash_timer_ = 0.0f;
}

bool GsSkillRevivalController::HasPendingCast() const noexcept {
    return pending_.phase != CastPhase::Idle && !pending_.cancelled;
}

bool GsSkillRevivalController::IsWaitingForAsset() const noexcept {
    return pending_.phase == CastPhase::Asset;
}

void GsSkillRevivalController::CancelPendingCast() noexcept {
    // A native request may already exist. Validate ownership on the next tick
    // with the current actor before retiring it. The charge is disarmed now.
    if (pending_.phase == CastPhase::Child) {
        pending_.cancelled = true;
    } else {
        pending_ = {};
    }
    ClearTalisman();
}

void GsSkillRevivalController::SetActiveGsId(uint32_t gs_id) noexcept {
    if (gs_id != active_gs_id_ && (gs_id == 0u || FindClassicGsById(gs_id) != nullptr)) {
        CancelPendingCast();
        active_gs_id_ = gs_id;
    }
}

void GsSkillRevivalController::SetStandbyGsId(uint32_t gs_id) noexcept {
    if (gs_id == 0u || FindClassicGsById(gs_id) != nullptr) {
        standby_gs_id_ = gs_id;
    }
}

void GsSkillRevivalController::SetTriggerMode(GsTriggerMode mode) noexcept {
    if (trigger_mode_ != mode) CancelPendingCast();
    trigger_mode_ = mode;
}

const ClassicGsSpec* GsSkillRevivalController::ActiveGsSpec() const noexcept {
    return FindClassicGsById(active_gs_id_);
}

uint32_t GsSkillRevivalController::ActiveGsEffectiveCostInt() const noexcept {
    if (HasPendingCast()) return pending_.cost_int;
    const auto* spec = ActiveGsSpec();
    return spec ? EffectiveGsCost(*spec, cfg_) : 0u;
}

void GsSkillRevivalController::SyncPreload(const GsRevivalApi& api) noexcept {
    const auto* spec = cfg_.enable_classic_gs_revival ? ActiveGsSpec() : nullptr;
    const uint32_t desired = spec ? spec->chara_id : 0u;
    const auto* standby_spec = (cfg_.enable_classic_gs_revival && standby_gs_id_ != 0u)
        ? FindClassicGsById(standby_gs_id_) : nullptr;
    const uint32_t desired_standby =
        (standby_spec && standby_spec->chara_id != 0u && standby_spec->chara_id != desired)
            ? standby_spec->chara_id : 0u;
    const uint32_t in_use = pending_.phase == CastPhase::Child
        ? pending_.spec->chara_id : active_summon_chara_id_;

    if (retained_chara_id_ && retained_chara_id_ != in_use &&
        retained_chara_id_ != desired && retained_chara_id_ != desired_standby) {
        SehUnloadGs(&api, retained_chara_id_);
        retained_chara_id_ = 0u;
    }

    // Zero-churn swap when Style Shifting between two already-preloaded Guardian Spirits!
    if (desired != 0u && desired == standby_chara_id_) {
        std::swap(preloaded_chara_id_, standby_chara_id_);
    }

    // 1. Sync active style's GS (preloaded_chara_id_)
    if (desired != preloaded_chara_id_) {
        if (preloaded_chara_id_) {
            if (desired_standby != 0u && preloaded_chara_id_ == desired_standby && standby_chara_id_ == 0u) {
                standby_chara_id_ = preloaded_chara_id_;
            } else if (preloaded_chara_id_ == in_use && retained_chara_id_ == 0u) {
                retained_chara_id_ = preloaded_chara_id_;
            } else {
                SehUnloadGs(&api, preloaded_chara_id_);
            }
            preloaded_chara_id_ = 0u;
        }
        if (desired && desired == retained_chara_id_) {
            preloaded_chara_id_ = retained_chara_id_;
            retained_chara_id_ = 0u;
        } else if (desired && SehPreloadGs(&api, desired)) {
            preloaded_chara_id_ = desired;
        }
    }

    // 2. Sync opposite style's standby GS (standby_chara_id_) for zero-latency Style Shift!
    if (desired_standby != standby_chara_id_) {
        if (standby_chara_id_) {
            if (standby_chara_id_ == in_use && retained_chara_id_ == 0u && standby_chara_id_ != preloaded_chara_id_) {
                retained_chara_id_ = standby_chara_id_;
            } else {
                SehUnloadGs(&api, standby_chara_id_);
            }
            standby_chara_id_ = 0u;
        }
        if (desired_standby && desired_standby == retained_chara_id_) {
            standby_chara_id_ = retained_chara_id_;
            retained_chara_id_ = 0u;
        } else if (desired_standby && SehPreloadGs(&api, desired_standby)) {
            standby_chara_id_ = desired_standby;
        }
    }
}

GsCastStatus GsSkillRevivalController::TryCastActiveGsSkill(
    const GsRevivalApi&   api,
    const MorphEngineApi& morph_api,
    ProxyMorphController& morph_ctrl,
    void*                 player_actor,
    SoulCoreStatScaler*   stat_scaler) noexcept {
    if (!cfg_.enable_classic_gs_revival) {
        LogEvent("[GS DENY] reason=disabled id=%u", active_gs_id_);
        return GsCastStatus::Disabled;
    }
    if (!player_actor) {
        LogEvent("[GS DENY] reason=null_player id=%u", active_gs_id_);
        return GsCastStatus::Disabled;
    }
    if (pending_.phase != CastPhase::Idle) {
        LogEvent("[GS DENY] reason=pending_active id=%u phase=%u", active_gs_id_, static_cast<unsigned>(pending_.phase));
        return GsCastStatus::Disabled;
    }
    if (ProxyMorphController::IsPlayerBeingGrabbed(morph_api, player_actor)) {
        LogEvent("[GS DENY] reason=player_grabbed id=%u", active_gs_id_);
        return GsCastStatus::Disabled;
    }
    const auto* spec = ActiveGsSpec();
    if (!spec || !spec->chara_id || !FindRoute(*spec)) {
        LogEvent("[GS DENY] reason=invalid_spirit id=%u", active_gs_id_);
        return GsCastStatus::InvalidSpirit;
    }
    if (!api.fn_is_loaded || !api.fn_spawn_child_obj || !api.fn_get_child_entry ||
        !api.fn_get_child_char || !api.fn_despawn_slot) {
        LogEvent("[GS DENY] reason=missing_api id=%u loaded=%d spawn=%d entry=%d char=%d despawn=%d",
                 spec->id, api.fn_is_loaded ? 1 : 0, api.fn_spawn_child_obj ? 1 : 0,
                 api.fn_get_child_entry ? 1 : 0, api.fn_get_child_char ? 1 : 0,
                 api.fn_despawn_slot ? 1 : 0);
        return GsCastStatus::SpawnFailed;
    }

    const uint32_t cost_int = EffectiveGsCost(*spec, cfg_);
    const bool match_native = cfg_.yokai_match_native_cost;
    const float cost = ComputeFixedReiryokuCostInternal(cost_int, 1.0f, match_native);
    if (cost > 0.0f && !morph_api.summon.fn_sub_reiryoku) {
        LogEvent("[GS DENY] reason=missing_sub_reiryoku id=%u cost=%.3f (%u int)", spec->id, cost, cost_int);
        return GsCastStatus::SpawnFailed;
    }
    ReiryokuSnapshot snapshot{};
    if (!SummonReiryokuManager::CanAffordReiryoku(morph_api.summon, player_actor, cost, &snapshot) ||
        !std::isfinite(snapshot.current) || !std::isfinite(snapshot.max) || snapshot.current < cost) {
        LogEvent("[GS DENY] reason=low_reiryoku id=%u current=%.3f max=%.3f cost=%.3f (%u int)",
                 spec->id, snapshot.current, snapshot.max, cost, cost_int);
        return GsCastStatus::InsufficientReiryoku;
    }

    pending_ = { CastPhase::Asset, spec, player_actor, cost_int, match_native, snapshot.source };
    ++gs_request_sequence_;
    if (!SehIsGsLoaded(&api, spec->chara_id)) {
        SyncPreload(api);
        if (preloaded_chara_id_ == spec->chara_id) {
            LogEvent("[GS DENY] reason=asset_loading id=%u cid=0x%08X", spec->id, spec->chara_id);
            return GsCastStatus::AssetLoading;
        }
        LogEvent("[GS DENY] reason=asset_preload_failed id=%u cid=0x%08X", spec->id, spec->chara_id);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }
    return StartLoadedCast(api, morph_api, morph_ctrl, player_actor, stat_scaler);
}

GsCastStatus GsSkillRevivalController::StartLoadedCast(
    const GsRevivalApi&   api,
    const MorphEngineApi& morph_api,
    ProxyMorphController& morph_ctrl,
    void*                 player_actor,
    SoulCoreStatScaler*   stat_scaler) noexcept {
    const auto& spec = *pending_.spec;
    const float cost = ComputeFixedReiryokuCostInternal(pending_.cost_int, 1.0f, pending_.match_native);
    if (!CheckGsFunding(morph_api.summon, player_actor, cost, pending_.source)) {
        LogEvent("[GS DENY] reason=funding_lost_on_start id=%u cost=%.3f (%u int)", spec.id, cost, pending_.cost_int);
        pending_ = {};
        return GsCastStatus::InsufficientReiryoku;
    }
    alignas(16) Vec4 player_pos{};
    float yaw_rad = 0.0f;
    if (!SehReadPlayerPosAndYaw(&morph_api, player_actor, &player_pos, &yaw_rad) ||
        (cost > 0.0f && !morph_api.summon.fn_sub_reiryoku) ||
        (!morph_api.fn_fsm_force_change_action && (spec.is_ultimate || !morph_ctrl.IsMorphActive()))) {
        LogEvent("[GS DENY] reason=start_api_unavailable id=%u force_action=%d sub=%d",
                 spec.id, morph_api.fn_fsm_force_change_action ? 1 : 0,
                 morph_api.summon.fn_sub_reiryoku ? 1 : 0);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }

    // Inspect slot 0x1E: if a non-pending foreign child lingers, log and despawn it cleanly
    // instead of silently failing the user's Guardian Spirit Skill cast.
    GsChildInspect slot{};
    SehInspectGsSlot(&api, player_actor, &slot);
    const bool own_child = active_summon_running_ && active_actor_ == player_actor &&
        slot.child_char == active_child_ && slot.chara_id == active_summon_chara_id_;
    if (!slot.available || slot.pending()) {
        LogEvent("[GS DENY] reason=slot_0x1e_unavailable_or_pending id=%u avail=%d pending=%d cid=0x%08X state=%u",
                 spec.id, slot.available ? 1 : 0, slot.pending_req, slot.chara_id, slot.lifecycle_8a4);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }
    if (slot.has_child && !own_child) {
        LogEvent("[GS SLOT CLEAR] id=%u clearing foreign slot 0x1E occupant cid=0x%08X state=%u",
                 spec.id, slot.chara_id, slot.lifecycle_8a4);
        SehDespawnGsSlot(&api, player_actor);
        slot = {};
        SehInspectGsSlot(&api, player_actor, &slot);
        if (!slot.available || slot.occupied()) {
            LogEvent("[GS DENY] reason=slot_0x1e_occupied_after_clear id=%u avail=%d pending=%d cid=0x%08X state=%u",
                     spec.id, slot.available ? 1 : 0, slot.pending_req, slot.chara_id, slot.lifecycle_8a4);
            pending_ = {};
            return GsCastStatus::SpawnFailed;
        }
    }
    if (morph_ctrl.IsMorphActive()) {
        if (!ActionArbiter::HandoffMorphToGuardian(morph_ctrl, morph_api, player_actor)) {
            LogEvent("[GS DENY] reason=morph_handoff_rejected id=%u", spec.id);
            pending_ = {};
            return GsCastStatus::Disabled;
        }
    } else {
        // The helper's executed flag only confirms its setup. Submit the classic
        // neutral change here so the arbiter result belongs to this GS request.
        const auto setup = ProxyMorphController::CancelActionWithNativeKiPulse(
            morph_api, player_actor, /*force_neutral_idle=*/false);
        if (!setup.executed || (!spec.is_ultimate && !SehForcePlayerAction(&morph_api, player_actor, 0x0000u))) {
            LogEvent("[GS DENY] reason=cancel_failed id=%u setup=%d", spec.id, setup.executed ? 1 : 0);
            pending_ = {};
            return GsCastStatus::SpawnFailed;
        }
    }
    if (cfg_.enable_lock_on_snap) {
        const LockOnTargetInfo lock = ProxyMorphController::QueryValidLockOnTarget(
            morph_api, player_actor, nullptr, player_pos, cfg_.lock_on_max_distance_cm);
        if (lock.valid && std::isfinite(lock.yaw_rad)) {
            yaw_rad = lock.yaw_rad;
            SehSetPlayerYawDeg(&morph_api, player_actor, yaw_rad * kRadToDeg);
        }
    }
    ClearTalisman(&morph_api);
    talisman_spawned_gs_ = false;
    if (!spec.is_ultimate) {
        return SpawnSpiritNow(api, morph_api, player_actor, player_pos, yaw_rad, stat_scaler);
    }

    uint16_t pre_cast_action = 0u;
    const bool has_pre_action = SehReadPlayerActionCode(player_actor, &pre_cast_action) ||
                                SehReadPlayerUpperActionCode(player_actor, &pre_cast_action);
    float pre_cast_anim = 0.0f;
    const bool has_pre_anim = SehReadPlayerAnimFrame(&morph_api, player_actor, &pre_cast_anim);
    ProxyMorphController::ClearPendingVanillaItemAndSummon(morph_api, player_actor);
    if (!SehForcePlayerAction(&morph_api, player_actor, kActionTalismanSummonCast)) {
        LogEvent("[GS DENY] reason=force_talisman_failed id=%u action=0x%04X", spec.id, kActionTalismanSummonCast);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }
    pending_.phase             = CastPhase::Talisman;
    pending_.elapsed           = 0.0f;
    talisman_actor_            = player_actor;
    talisman_cast_active_      = true;
    talisman_had_action_reader_ = has_pre_action;
    talisman_wait_anim_reset_  = has_pre_anim && pre_cast_anim > 0.0f;
    talisman_previous_frame_   = pre_cast_anim;
    talisman_had_animation_    = has_pre_anim;
    last_player_forced_action_ = kActionTalismanSummonCast;
    LogEvent("[ULT GS CAST v4.1] id=%u cid=0x%08X action=0x%04X cost=%.1f(%u int) pending=0x2983 preAnim=%.1f cast=%llu",
             spec.id, spec.chara_id, spec.action_code, cost, pending_.cost_int, has_pre_anim ? pre_cast_anim : -1.0f,
             gs_request_sequence_);
    return GsCastStatus::Success;
}

GsCastStatus GsSkillRevivalController::SpawnSpiritNow(
    const GsRevivalApi&   api,
    const MorphEngineApi& morph_api,
    void*                 player_actor,
    const Vec4&           player_pos,
    float                 yaw_rad,
    SoulCoreStatScaler*   stat_scaler) noexcept {
    const auto& spec = *pending_.spec;
    const float cost = ComputeFixedReiryokuCostInternal(pending_.cost_int, 1.0f, pending_.match_native);
    if (!CheckGsFunding(morph_api.summon, player_actor, cost, pending_.source)) {
        LogEvent("[GS DENY] reason=funding_lost_on_spawn id=%u cost=%.3f (%u int)", spec.id, cost, pending_.cost_int);
        pending_ = {};
        return GsCastStatus::InsufficientReiryoku;
    }
    if (!SehIsGsLoaded(&api, spec.chara_id) || (cost > 0.0f && !morph_api.summon.fn_sub_reiryoku)) {
        LogEvent("[GS DENY] reason=asset_unloaded_on_spawn id=%u cid=0x%08X", spec.id, spec.chara_id);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }

    GsChildInspect before{};
    SehInspectGsSlot(&api, player_actor, &before);
    if (before.available && !before.pending() && before.has_child) {
        const bool own_prev = active_summon_running_ && active_actor_ == player_actor &&
            before.child_char == active_child_ && before.chara_id == active_summon_chara_id_;
        if (!own_prev) {
            LogEvent("[GS SLOT CLEAR] id=%u clearing foreign slot 0x1E occupant on spawn cid=0x%08X state=%u",
                     spec.id, before.chara_id, before.lifecycle_8a4);
        }
        SehDespawnGsSlot(&api, player_actor);
        before = {};
        SehInspectGsSlot(&api, player_actor, &before);
    }
    if (!before.available || before.occupied()) {
        LogEvent("[GS DENY] reason=slot_0x1e_occupied_on_spawn id=%u avail=%d pending=%d cid=0x%08X state=%u",
                 spec.id, before.available ? 1 : 0, before.pending_req, before.chara_id, before.lifecycle_8a4);
        pending_ = {};
        return GsCastStatus::SpawnFailed;
    }
    ClearActiveSummon(stat_scaler, "new_cast");
    const float sin_y = std::sin(yaw_rad);
    const float cos_y = std::cos(yaw_rad);
    const float ox = spec.spawn_offset[0];
    const float oy = spec.spawn_offset[1];
    const float oz = spec.spawn_offset[2];
    alignas(16) Vec4 spawn_pos{
        player_pos.x + cos_y * ox + sin_y * oz,
        player_pos.y + oy,
        player_pos.z - sin_y * ox + cos_y * oz,
        1.0f
    };

    // Wave 6 Ame-no-Mitori smooth deceleration swoop curve & lock-on anchor state.
    mitori_track_ = {};
    if (spec.id == kAmeNoMitoriGsId) {
        mitori_track_.active  = true;
        mitori_track_.spawn_x = spawn_pos.x;
        mitori_track_.spawn_y = spawn_pos.y;
        mitori_track_.spawn_z = spawn_pos.z;
        mitori_track_.base_y  = player_pos.y;
        mitori_track_.fwd_x   = sin_y;
        mitori_track_.fwd_z   = cos_y;
        mitori_track_.target_dist = 420.0f;
        if (cfg_.enable_lock_on_snap) {
            const LockOnTargetInfo lock = ProxyMorphController::QueryValidLockOnTarget(
                morph_api, player_actor, nullptr, player_pos, cfg_.lock_on_max_distance_cm);
            if (lock.valid) {
                mitori_track_.locked   = true;
                mitori_track_.target_x = lock.pos.x;
                mitori_track_.target_y = lock.pos.y;
                mitori_track_.target_z = lock.pos.z;
                const float tdx = lock.pos.x - spawn_pos.x;
                const float tdz = lock.pos.z - spawn_pos.z;
                const float raw_d = std::hypot(tdx, tdz);
                mitori_track_.target_dist = std::clamp(raw_d, 90.0f, 900.0f);
                if (raw_d > 1e-2f) {
                    mitori_track_.fwd_x = tdx / raw_d;
                    mitori_track_.fwd_z = tdz / raw_d;
                }
            }
        }
    }

    // The native submission returns void. Confirm the matching child separately.
    pending_.phase = CastPhase::Child;
    pending_.elapsed = 0.0f;
    ReportRoute(morph_api, player_actor, nullptr, gs_request_sequence_, spec.id,
                "submit", 0x10000u, 0u, 0.0, 0u);
    if (!SehSpawnClassicGsObject(&api, player_actor, spec.chara_id, spec.action_code, &spawn_pos, yaw_rad)) {
        pending_.cancelled = true;
    }
    return PollPendingChild(api, morph_api, player_actor, stat_scaler);
}

GsCastStatus GsSkillRevivalController::PollPendingChild(
    const GsRevivalApi&   api,
    const MorphEngineApi& morph_api,
    void*                 player_actor,
    SoulCoreStatScaler*   stat_scaler) noexcept {
    const auto& spec = *pending_.spec;
    GsChildInspect slot{};
    SehInspectGsSlot(&api, player_actor, &slot);
    const double delay = pending_.elapsed;
    auto failed = [&]() noexcept {
        ReportRoute(morph_api, player_actor, nullptr, gs_request_sequence_, spec.id,
            "failed", slot.has_action ? slot.action_code : 0x10000u, slot.motion, delay, 0u);
    };
    if (!slot.available || !slot.occupied() || slot.chara_id != spec.chara_id ||
        (pending_.child_actor && (slot.pending() || pending_.child_actor != slot.child_char)) ||
        (slot.pending() && pending_.child_request >= 0 && slot.pending_req != pending_.child_request)) {
        failed();
        LogEvent("[GS SPAWN FAILED] id=%u expected=0x%08X observed=0x%08X pending=%d",
                 spec.id, spec.chara_id, slot.chara_id, slot.pending_req);
        pending_ = {};
        ClearTalisman(&morph_api);
        return GsCastStatus::SpawnFailed;
    }
    if (pending_.cancelled || CastFrameAge(pending_.elapsed) > 15.0f || (slot.has_child && slot.lifecycle_8a4 == 2u)) {
        failed();
        LogEvent("[GS RETIRE] id=%u cancelled=%d waited=%.1f state=%u",
                 spec.id, pending_.cancelled ? 1 : 0, pending_.elapsed, slot.lifecycle_8a4);
        pending_ = {};
        ClearTalisman(&morph_api);
        SehDespawnGsSlot(&api, player_actor);
        return GsCastStatus::SpawnFailed;
    }
    if (slot.pending()) {
        pending_.child_request = slot.pending_req;
        return GsCastStatus::SpawnPending;
    }

    pending_.child_actor = slot.child_char;
    const uint32_t cost_int = pending_.cost_int;
    const float cost = ComputeFixedReiryokuCostInternal(cost_int, 1.0f, pending_.match_native);
    // The spawn callback returns void. Neither success from the submitter,
    // a matching character, nor a shared motion is evidence of an attack.
    auto sample = [&]() noexcept {
        const uint32_t observed = slot.has_action ? slot.action_code : 0x10000u;
        if (observed != pending_.observed_action || slot.motion != pending_.observed_motion) {
            pending_.observed_action = observed;
            pending_.observed_motion = slot.motion;
            ReportRoute(morph_api, player_actor, slot.child_char, gs_request_sequence_, spec.id,
                       "route", observed, slot.motion, delay, 0u);
            LogEvent("[GS ROUTE] id=%u read=%d action=0x%04X motion=%u waited60=%.2f matched=%d cast=%llu",
                     spec.id, slot.has_action ? 1 : 0, slot.action_code, slot.motion,
                     pending_.elapsed, slot.at_attack(spec) ? 1 : 0, gs_request_sequence_);
        }
    };
    sample();
    if (slot.at_bootstrap(spec) && !pending_.kick_sent) {
        pending_.kick_sent = true;
        const bool funded = CheckGsFunding(morph_api.summon, player_actor, cost, pending_.source);
        if (funded) ReportRoute(morph_api, player_actor, slot.child_char, gs_request_sequence_, spec.id,
                                "correct", slot.action_code, slot.motion, delay, 0u);
        const bool accepted = funded && SehForceGsChildAction(&morph_api, slot.child_char, spec.action_code);
        LogEvent("[GS CHILD START] cid=0x%08X action=0x%04X accepted=%d cast=%llu",
                 spec.chara_id, spec.action_code, accepted ? 1 : 0, gs_request_sequence_);
        // The call can complete immediately or replace the slot. Never use its
        // old actor for a second operation before acquiring the live slot again.
        GsChildInspect current{};
        SehInspectGsSlot(&api, player_actor, &current);
        const bool ours = current.available && !current.pending() && current.has_child &&
            current.child_char == pending_.child_actor && current.chara_id == spec.chara_id;
        if (!accepted || !ours || current.lifecycle_8a4 == 2u) {
            failed();
            pending_ = {};
            ClearTalisman(&morph_api);
            if (ours) SehDespawnGsSlot(&api, player_actor);
            return funded ? GsCastStatus::SpawnFailed : GsCastStatus::InsufficientReiryoku;
        }
        slot = current;
        sample();
    }
    if (!slot.at_attack(spec)) return GsCastStatus::SpawnPending;
    // Disarm before entering the debit API. An unconfirmed write is never retried
    // and never "refunded" speculatively.
    const auto expected_source = pending_.source;
    pending_ = {};
    ReiryokuDebitObservation obs{};
    const auto debit = SummonReiryokuManager::TryDeductReiryoku(
        morph_api.summon, player_actor, cost, &obs, &expected_source);
    const bool source_matches = obs.source.SameAs(expected_source);
    const bool comparable = source_matches && obs.readable_before && obs.readable_after &&
                            obs.same_gauge && obs.max == obs.post_max;
    LogEvent("[GS DEBIT] id=%u cost=%.6f attempted=%u source_ok=%u before=%.6f max=%.6f after=%.6f "
             "post_max=%.6f comparable=%u delta=%.6f status=%u cast=%llu",
             spec.id, obs.requested, obs.attempted ? 1u : 0u, source_matches ? 1u : 0u,
             obs.readable_before ? obs.before : -1.0f, obs.readable_before ? obs.max : -1.0f,
             obs.readable_after ? obs.after : -1.0f, obs.readable_after ? obs.post_max : -1.0f,
             comparable ? 1u : 0u, comparable ? obs.before - obs.after : -1.0f, static_cast<unsigned>(debit),
             gs_request_sequence_);
    if (debit != ReiryokuDebitStatus::Confirmed) {
        failed();
        ClearTalisman(&morph_api);
        GsChildInspect current{};
        SehInspectGsSlot(&api, player_actor, &current);
        if (current.available && !current.pending() && current.child_char == slot.child_char &&
            current.chara_id == spec.chara_id) {
            SehDespawnGsSlot(&api, player_actor);
        }
        LogEvent("[GS DEBIT %s] id=%u cost=%.1f",
                 debit == ReiryokuDebitStatus::Unconfirmed ? "UNCONFIRMED" : "REJECTED", spec.id, cost);
        return debit == ReiryokuDebitStatus::Unconfirmed
            ? GsCastStatus::DebitUnconfirmed : GsCastStatus::InsufficientReiryoku;
    }

    ReportRoute(morph_api, player_actor, nullptr, gs_request_sequence_, spec.id, "confirmed",
                slot.action_code, slot.motion, delay, 0u);
    active_summon_running_    = true;
    active_actor_             = player_actor;
    active_child_             = slot.child_char;
    cast_hitboxes_spawned_.store(0u, std::memory_order_relaxed);
    active_child_atomic_.store(slot.child_char, std::memory_order_release);
    {
        ChildModelDiag diag{};
        SehForceChildVisibleAndDiag(&morph_api, slot.child_char, player_actor, &diag);
        LogEvent("[GS MODEL DIAG] cast=%llu id=%u child=0x%llX model=0x%llX alpha_pre=%.3f hidden=%u "
                 "cpos=(%.1f,%.1f,%.1f) ppos=(%.1f,%.1f,%.1f) fade_called=%u",
                 gs_request_sequence_, spec.id,
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(slot.child_char)),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(diag.model)),
                 diag.alpha_pre, static_cast<unsigned>(diag.hidden),
                 diag.cpos[0], diag.cpos[1], diag.cpos[2],
                 diag.ppos[0], diag.ppos[1], diag.ppos[2],
                 diag.fade_called ? 1u : 0u);
    }
    action_kick_sent_         = slot.has_action;
    active_summon_chara_id_   = spec.chara_id;
    active_summon_action_     = spec.action_code;
    active_summon_cap_frames_ = spec.strict_despawn_cap ? spec.duration_frames : (spec.duration_frames + 30u);
    talisman_spawned_gs_      = spec.is_ultimate;
    flash_timer_              = 0.65f;
    ++total_casts_;
    if (stat_scaler != nullptr) {
        StatScaleMultipliers mults{};
        if (spec.is_ultimate) {
            mults.hp_mult     = 1.45f;
            mults.ki_mult     = 1.35f;
            mults.status_mult = 1.40f;
            const ActiveMeleeWeaponStats weapon =
                ReadPlayerActiveMeleeWeaponStats(player_actor, morph_api.fn_item_get_level);
            if (weapon.valid && weapon.weapon_attack > 300) {
                const float bonus = std::clamp(std::pow(static_cast<float>(weapon.weapon_attack) / 300.0f, 0.22f), 1.0f, 1.55f);
                mults.hp_mult = std::clamp(mults.hp_mult * bonus, 1.0f, cfg_.soul_core_stat_scale_max);
                mults.ki_mult = std::clamp(mults.ki_mult * bonus, 1.0f, cfg_.soul_core_stat_scale_max);
            }
        }
        stat_scaler->SetGsSlotScaling(spec.chara_id, mults);
    }
    if (spec.id == kAmeNoMitoriGsId) {
        const uint64_t baseline = stat_scaler
            ? stat_scaler->SlotDamageObservations(SoulCoreStatScaler::kGsSlotIndex) : 0u;
        mitori_watch_ = {gs_request_sequence_, stat_scaler, baseline, 0u, 0.0f, slot.action_code, slot.motion};
        mitori_watch_.submission_delay = delay;
        LogEvent("[GS WATCH] id=%u cast=%llu source=%d action=0x%04X motion=%u",
                 spec.id, gs_request_sequence_, stat_scaler ? 1 : 0, slot.action_code, slot.motion);
    }

    if (!spec.is_ultimate) {
        alignas(16) Vec4 pos{};
        float yaw = 0.0f;
        if (SehReadPlayerPosAndYaw(&morph_api, player_actor, &pos, &yaw)) {
            SehPlayClassicFeedback(&morph_api, cfg_, player_actor, pos);
        }
    }
    LogEvent("[%s] id=%u cid=0x%08X action=0x%04X cost=%.1f(%u int) confirmed=1 cap=%uf cast=%llu",
             spec.is_ultimate ? "ULT GS RELEASE v4.1" : "GS CAST v4", spec.id, spec.chara_id,
             spec.action_code, cost, cost_int, active_summon_cap_frames_, gs_request_sequence_);
    return GsCastStatus::Success;
}

void GsSkillRevivalController::TickActiveSummon(
    const GsRevivalApi&   api,
    const MorphEngineApi& morph_api,
    void*                 player_actor,
    float                 df,
    SoulCoreStatScaler*   stat_scaler) noexcept {
    GsChildInspect slot{};
    SehInspectGsSlot(&api, player_actor, &slot);
    if (!slot.available || slot.pending() || slot.child_char != active_child_ ||
        slot.chara_id != active_summon_chara_id_) {
        // Native expiration or replacement. Never kick or despawn the new owner.
        ClearActiveSummon(stat_scaler, "slot_changed");
        return;
    }
    frame_accum_ += std::min(df, static_cast<float>(active_summon_cap_frames_));
    const uint32_t step = static_cast<uint32_t>(std::floor(frame_accum_ + 1e-4f));
    frame_accum_ = std::max(0.0f, frame_accum_ - static_cast<float>(step));
    active_summon_frames_ += step;
    SampleMitoriDamage(stat_scaler, slot.has_action ? slot.action_code : 0x10000u, slot.motion);
    // Wave 6 Ame-no-Mitori smooth deceleration swoop curve & lock-on anchor:
    //   - 0x518A (anim 0..32f): ease-out e = 1 - pow(1 - t, 2.2f) from spawn_pos to dest_xz
    //     (locked [90,900] cm toward target or unlocked 420 cm forward), y = base_y + 60 + 35*sin(pi*t).
    //   - 0x518B: anchor over locked target (target_x, target_y + 60, target_z) or final dest_xz.
    if (mitori_watch_.cast != 0u && mitori_track_.active && slot.has_action && slot.lifecycle_8a4 != 2u &&
        morph_api.fn_char_set_pos_full != nullptr) {
        alignas(16) Vec4 ppos{}, cpos{};
        float pyaw = 0.0f, cyaw = 0.0f;
        if (SehReadPlayerPosAndYaw(nullptr, player_actor, &ppos, &pyaw) &&
            SehReadPlayerPosAndYaw(nullptr, slot.child_char, &cpos, &cyaw)) {
            if (cfg_.enable_lock_on_snap) {
                const LockOnTargetInfo lock = ProxyMorphController::QueryValidLockOnTarget(
                    morph_api, player_actor, slot.child_char, ppos, cfg_.lock_on_max_distance_cm);
                if (lock.valid) {
                    mitori_track_.locked   = true;
                    mitori_track_.target_x = lock.pos.x;
                    mitori_track_.target_y = lock.pos.y;
                    mitori_track_.target_z = lock.pos.z;
                    const float tdx = lock.pos.x - mitori_track_.spawn_x;
                    const float tdz = lock.pos.z - mitori_track_.spawn_z;
                    const float raw_d = std::hypot(tdx, tdz);
                    mitori_track_.target_dist = std::clamp(raw_d, 90.0f, 900.0f);
                    if (raw_d > 1e-2f) {
                        mitori_track_.fwd_x = tdx / raw_d;
                        mitori_track_.fwd_z = tdz / raw_d;
                    }
                }
            }
            const float dest_x = mitori_track_.locked
                ? (mitori_track_.spawn_x + mitori_track_.fwd_x * mitori_track_.target_dist)
                : (mitori_track_.spawn_x + mitori_track_.fwd_x * 420.0f);
            const float dest_z = mitori_track_.locked
                ? (mitori_track_.spawn_z + mitori_track_.fwd_z * mitori_track_.target_dist)
                : (mitori_track_.spawn_z + mitori_track_.fwd_z * 420.0f);
            const float base_y = mitori_track_.locked ? mitori_track_.target_y : mitori_track_.base_y;

            if (slot.action_code == kAmeNoMitoriEntryAction) {
                float child_anim = -1.0f;
                const bool has_child_anim = SehReadPlayerAnimFrame(&morph_api, slot.child_char, &child_anim);
                const float anim_f = has_child_anim ? child_anim : static_cast<float>(active_summon_frames_);
                const float t = std::clamp(anim_f / 32.0f, 0.0f, 1.0f);
                const float e = 1.0f - std::pow(1.0f - t, 2.2f);
                constexpr float kPi = 3.14159265358979323846f;
                const float dx = dest_x - mitori_track_.spawn_x;
                const float dz = dest_z - mitori_track_.spawn_z;
                const float face_deg = (dx * dx + dz * dz > 1e-2f)
                    ? (std::atan2(dx, dz) * kRadToDeg) : (cyaw * kRadToDeg);
                const alignas(16) Vec4 desired{
                    mitori_track_.spawn_x + dx * e,
                    base_y + 60.0f + 35.0f * std::sin(kPi * t),
                    mitori_track_.spawn_z + dz * e,
                    1.0f
                };
                (void)ActionArbiter::SetCharPosAndYaw(
                    morph_api, slot.child_char, &desired, true, true, face_deg, ActionCaller::GuardianSpirit);
                if (!mitori_track_.logged_p1) {
                    mitori_track_.logged_p1 = true;
                    LogEvent("[GS TRACK] cast=%llu phase=0x518A locked=%d target_dist=%.1f dest_xz=(%.1f,%.1f) t=%.2f",
                             mitori_watch_.cast, mitori_track_.locked ? 1 : 0,
                             mitori_track_.locked ? mitori_track_.target_dist : 420.0f, dest_x, dest_z, t);
                }
            } else if (slot.action_code == kAmeNoMitoriSecondAction) {
                const float anchor_x = mitori_track_.locked ? mitori_track_.target_x : dest_x;
                const float anchor_z = mitori_track_.locked ? mitori_track_.target_z : dest_z;
                const float p2_delta = std::hypot(cpos.x - anchor_x, cpos.z - anchor_z);
                const alignas(16) Vec4 desired{
                    anchor_x,
                    base_y + 60.0f,
                    anchor_z,
                    1.0f
                };
                (void)ActionArbiter::SetCharPosAndYaw(
                    morph_api, slot.child_char, &desired, true, false, 0.0f, ActionCaller::GuardianSpirit);
                if (!mitori_track_.logged_p2) {
                    mitori_track_.logged_p2 = true;
                    LogEvent("[GS TRACK] cast=%llu phase=0x518B locked=%d target_dist=%.1f anchor_xz=(%.1f,%.1f) p2_delta=%.1f",
                             mitori_watch_.cast, mitori_track_.locked ? 1 : 0,
                             mitori_track_.locked ? mitori_track_.target_dist : 420.0f, anchor_x, anchor_z, p2_delta);
                }
            }
        }
    }
    if (slot.has_action && slot.lifecycle_8a4 != 2u) {
        SampleAttack(morph_api, player_actor, slot.child_char, slot.action_code, slot.motion,
                     observed_child_action_ != slot.action_code || observed_child_motion_ != slot.motion);
    }
    const bool ending = slot.lifecycle_8a4 == 2u || active_summon_frames_ >= active_summon_cap_frames_;
    // Even an empty cast can reach the second motion only on its final
    // sample. Identity was checked above. This never extends the lifetime.
    if ((!ending || mitori_watch_.cast) && slot.has_action &&
        (observed_child_action_ != slot.action_code || observed_child_motion_ != slot.motion)) {
        observed_child_action_ = slot.action_code;
        observed_child_motion_ = slot.motion;
        LogEvent("[GS CHILD] cid=0x%08X requested=0x%04X observed=0x%04X frame=%u motion=%u mitori=%d "
                 "bird_cast=%llu age60=%.3f ending=%d",
                 slot.chara_id, active_summon_action_, slot.action_code, active_summon_frames_,
                 slot.motion, slot.mitori_action() ? 1 : 0, mitori_watch_.cast,
                 static_cast<float>(active_summon_frames_) + frame_accum_, ending ? 1 : 0);
        if (!ending && slot.action_code != 0x0000u && slot.action_code != 0x045Cu) {
            action_kick_sent_ = true;
        }
    }
    if (ending) {
        if (slot.lifecycle_8a4 != 2u) ++total_tail_cap_despawns_;
        SehDespawnGsSlot(&api, player_actor);
        ClearActiveSummon(stat_scaler, slot.lifecycle_8a4 == 2u ? "ended" : "cap");
        return;
    }
    if (slot.has_action && !action_kick_sent_ && active_summon_frames_ <= 4u) {
        action_kick_sent_ = true;
        const bool ok = SehForceGsChildAction(&morph_api, slot.child_char, active_summon_action_);
        LogEvent("[GS CHILD START] cid=0x%08X action=0x%04X accepted=%d",
                 slot.chara_id, active_summon_action_, ok ? 1 : 0);
    }
}

void GsSkillRevivalController::TickFrame(
    const GsRevivalApi&    api,
    const MorphEngineApi&  morph_api,
    ProxyMorphController&  morph_ctrl,
    void*                  player_actor,
    float                  delta_frames_60,
    const InputAimGateway* input_gw,
    SoulCoreStatScaler*    stat_scaler) noexcept {
    if (pending_stop_hand_vfx_handle_ != 0u) {
        (void)ProxyMorphController::StopGlobalRawEffect(morph_api, pending_stop_hand_vfx_handle_, 0.0f);
        pending_stop_hand_vfx_handle_ = 0u;
    }
    if (active_summon_running_ && active_actor_ != player_actor) ClearActiveSummon(stat_scaler, "actor_changed");
    if (pending_.phase != CastPhase::Idle && pending_.actor != player_actor) pending_ = {};
    if (talisman_cast_active_ && talisman_actor_ != player_actor) ClearTalisman(&morph_api);
    if (!player_actor) return;

    const float df = delta_frames_60;
    if (!std::isfinite(df) || df <= 0.0f) return;
    flash_timer_ = std::max(0.0f, flash_timer_ - df / 60.0f);
    if (active_summon_running_) TickActiveSummon(api, morph_api, player_actor, df, stat_scaler);

    if (pending_.phase == CastPhase::Idle && !talisman_cast_active_) return;
    if (!cfg_.enable_classic_gs_revival || ProxyMorphController::IsPlayerBeingGrabbed(morph_api, player_actor) ||
        (pending_.spec && pending_.spec != ActiveGsSpec())) {
        StopTalismanHandVfx(&morph_api);
        CancelPendingCast();
    }

    if (pending_.phase == CastPhase::Asset) {
        pending_.elapsed += df;
        if (CastFrameAge(pending_.elapsed) > 30.0f) {
            pending_ = {};
        } else if (SehIsGsLoaded(&api, pending_.spec->chara_id)) {
            (void)StartLoadedCast(api, morph_api, morph_ctrl, player_actor, stat_scaler);
        }
        // Never charge the just-started talisman for time spent waiting on assets.
        return;
    }
    if (!talisman_cast_active_) {
        if (pending_.phase == CastPhase::Child) {
            pending_.elapsed += df;
            (void)PollPendingChild(api, morph_api, player_actor, stat_scaler);
        }
        return;
    }

    talisman_elapsed_real60_ += df;
    uint16_t action = 0u;
    const bool has_action = SehReadPlayerActionCode(player_actor, &action);
    uint16_t upper_action = 0u;
    const bool has_upper_action = SehReadPlayerUpperActionCode(player_actor, &upper_action);
    const bool in_upper_talisman = has_upper_action && (upper_action == kActionTalismanSummonUpper);
    const bool in_lower_talisman = has_action && (action == kActionTalismanSummonCast || action == kActionTalismanSummonWalk);
    const bool in_talisman = in_upper_talisman || in_lower_talisman;
    const uint16_t active_talisman_action = in_upper_talisman ? upper_action : action;

    float anim = 0.0f;
    bool has_anim = false;
    if (in_upper_talisman) {
        has_anim = SehReadPlayerUpperAnimFrame(player_actor, &anim);
        if (!has_anim) {
            has_anim = SehReadPlayerAnimFrame(&morph_api, player_actor, &anim);
        }
    } else {
        has_anim = SehReadPlayerAnimFrame(&morph_api, player_actor, &anim);
    }

    auto interrupt = [&](const char* reason) noexcept {
        LogEvent("[%s] %s action=0x%04X real60=%.1f",
                 talisman_spawned_gs_ ? "ULT GS RECOVERY END" : "ULT GS ABORT",
                 reason, active_talisman_action, talisman_elapsed_real60_);
        StopTalismanHandVfx(&morph_api);
        CancelPendingCast();
        if (pending_.phase == CastPhase::Child) {
            (void)PollPendingChild(api, morph_api, player_actor, stat_scaler);
        }
    };
    const double request_elapsed = CastFrameAge(talisman_elapsed_real60_);
    if (request_elapsed >= kTalismanTotalReal60Frames) {
        interrupt("timeout");
        return;
    }
    if (in_talisman) {
        if (!talisman_entered_action_) {
            LogEvent("[GS TALISMAN ENTER] id=%u cast=%llu action=0x%04X anim=%.2f prior60=%.3f",
                     kAmeNoMitoriGsId, gs_request_sequence_, active_talisman_action, has_anim ? anim : -1.0f,
                     talisman_before_entry_real60_);
        }
        talisman_entered_action_ = true;
    } else if (talisman_entered_action_) {
        // A native pulse ends the player's recovery, not an already submitted
        // summon. Keep the existing request identity and original deadline.
        // A pulse alone cannot prove release or pay for the child.
        const bool released = pending_.phase == CastPhase::Child && !pending_.cancelled;
        if ((released || talisman_spawned_gs_) && has_action &&
            (action == kActionKiPulsePerfect || action == kActionKiPulseNormal)) {
            ++total_talisman_kipulse_cancels_;
            last_player_forced_action_ = action;
            ClearTalisman(&morph_api);
            LogEvent("[ULT GS KIPULSE CANCEL] native_fsm action=0x%04X receipt_pending=%d", action, released ? 1 : 0);
            if (released) {
                pending_.elapsed += df;
                (void)PollPendingChild(api, morph_api, player_actor, stat_scaler);
            }
        } else {
            interrupt("left_0x2983");
        }
        return;
    } else if (!has_action && !has_upper_action && talisman_had_action_reader_) {
        // Do not mistake a different clip's frame number for a valid release.
        interrupt("lost_player_action");
        return;
    } else if (has_action || has_upper_action || !has_anim) {
        // Time spent on the preceding action is not talisman startup. Its
        // latest frame can still be visible on the first 0x2983/0x2988 update.
        talisman_before_entry_real60_ = talisman_elapsed_real60_;
        talisman_had_action_reader_ |= (has_action || has_upper_action);
        if (has_anim && anim > 0.0f) {
            talisman_wait_anim_reset_ = true;
            talisman_previous_frame_ = anim;
        }
        if (request_elapsed > 10.0f) interrupt("never_entered_0x2983");
        return;
    }

    const double cast_elapsed = CastFrameAge(talisman_elapsed_real60_ - talisman_before_entry_real60_);
    if (talisman_wait_anim_reset_) {
        // Wave 9 fast-start trampoline (0x2983 -> R[4494](dst_start_frame=75) -> 0x2989 + 0x2988):
        // Entering 0x2988 at anim=75.0f after a melee combo (e.g. preAnim=10..60 or >104) MUST NOT
        // fail with stale_anim_never_reset.
        const bool in_fast_start_upper = in_upper_talisman && has_anim && anim < kTalismanReleaseAnimFrame;
        const bool rewound = has_anim && anim < talisman_previous_frame_ && anim < kTalismanReleaseAnimFrame;
        const bool in_startup = has_anim && (
            anim <= 3.0f * cast_elapsed ||
            (anim >= (kTalismanFastStartAnimFrame - 2.0f) &&
             anim <= (kTalismanFastStartAnimFrame + 3.0f * cast_elapsed) &&
             anim < kTalismanReleaseAnimFrame));
        if (!has_anim || (!in_fast_start_upper && !rewound && !in_startup)) {
            if (request_elapsed > 10.0f) interrupt("stale_anim_never_reset");
            return;
        }
        talisman_wait_anim_reset_ = false;
    }

    // Wave 9 guard against stale pre-trampoline release: if still waiting to release on lower-body 0x2983
    // without upper 0x2988 and anim >= 104 during the first 4 frames, wait for R[4494] to land on 0x2989/0x2988.
    if (pending_.phase == CastPhase::Talisman && has_action && action == kActionTalismanSummonCast &&
        !in_upper_talisman && has_anim && anim >= kTalismanReleaseAnimFrame && cast_elapsed < 4.0) {
        return;
    }

    // Wall time is only a fallback for a cast with no animation clock.
    // A later gap cannot release or pulse early. Continue polling a child
    // whose release was already witnessed on the correct clock.
    talisman_had_animation_ |= has_anim;
    const double frame = has_anim ? anim : talisman_had_animation_ ? -1.0 : cast_elapsed;
    if (talisman_hand_vfx_handle_ != 0u) {
        const bool hand_anim_done = has_anim && anim >= 118.0f;
        const bool hand_time_done = talisman_release_real60_ >= 0.0 &&
            CastFrameAge(talisman_elapsed_real60_ - talisman_release_real60_) >= 14.0;
        if (hand_anim_done || hand_time_done) {
            StopTalismanHandVfx(&morph_api);
        }
    }
    if (input_gw && cfg_.talisman_kipulse_cancel_enabled &&
        frame >= (has_anim ? kTalismanKiPulseBufferStartAnimFrame : kTalismanKiPulseBufferStartReal60Frame)) {
        if (input_gw->GetRawSnapshot().ki_pulse_just_pressed) {
            talisman_kipulse_buffered_ = true;
        }
    }
    if (pending_.phase == CastPhase::Child) {
        pending_.elapsed += df;
        (void)PollPendingChild(api, morph_api, player_actor, stat_scaler);
    } else if (pending_.phase == CastPhase::Talisman &&
               frame >= (has_anim ? kTalismanReleaseAnimFrame : kTalismanReleaseReal60Frame)) {
        alignas(16) Vec4 pos{};
        float yaw = 0.0f;
        if (!SehReadPlayerPosAndYaw(&morph_api, player_actor, &pos, &yaw)) {
            interrupt("invalid_player_position");
            return;
        }
        if (cfg_.enable_lock_on_snap) {
            const auto lock = ProxyMorphController::QueryValidLockOnTarget(
                morph_api, player_actor, nullptr, pos, cfg_.lock_on_max_distance_cm);
            if (lock.valid && std::isfinite(lock.yaw_rad)) yaw = lock.yaw_rad;
        }
        LogEvent("[ULT GS SUBMIT] id=%u anim=%.1f real60=%.1f cast=%llu cast60=%.3f action_seen=%d",
                 pending_.spec->id, has_anim ? anim : -1.0f, talisman_elapsed_real60_, gs_request_sequence_,
                 cast_elapsed, talisman_entered_action_ ? 1 : 0);
        if (cfg_.enable_morph_vfx && pending_.spec->id == kAmeNoMitoriGsId) {
            StopTalismanHandVfx(&morph_api);
            uint32_t cast_h = 0u;
            const bool cast_ok = ProxyMorphController::SpawnGlobalRawEffect(
                morph_api, player_actor, kVfxRawMitoriTalismanCast, &cast_h, kBoneRightHand, 0.55f);
            if (cast_ok && cast_h != 0u) {
                talisman_hand_vfx_handle_ = cast_h;
                talisman_release_real60_  = talisman_elapsed_real60_;
            }
            LogEvent("[GS VFX] cast=%llu stage=talisman_release anim=%.2f ok=%u h=0x%X",
                     gs_request_sequence_, has_anim ? anim : -1.0f, cast_ok ? 1u : 0u, cast_h);
        }
        const auto result = SpawnSpiritNow(api, morph_api, player_actor, pos, yaw, stat_scaler);
        if (result != GsCastStatus::Success && result != GsCastStatus::SpawnPending) {
            interrupt("spawn_or_payment_failed");
            return;
        }
    }

    if (talisman_cast_active_ && talisman_spawned_gs_ && cfg_.talisman_kipulse_cancel_enabled &&
        talisman_kipulse_buffered_ &&
        frame >= (has_anim ? kTalismanKiPulseCancelAnimFrame : kTalismanKiPulseCancelReal60Frame)) {
        const bool perfect = frame <= kTalismanKiPulsePerfectEndAnimFrame;
        const uint32_t cancel = perfect ? kActionKiPulsePerfect : kActionKiPulseNormal;
        ClearTalisman(&morph_api);
        if (SehForcePlayerAction(&morph_api, player_actor, cancel)) {
            last_player_forced_action_ = cancel;
            ++total_talisman_kipulse_cancels_;
            (void)ProxyMorphController::PlayRawKiPulseVfx(morph_api, player_actor, perfect);
            LogEvent("[ULT GS KIPULSE CANCEL] action=0x%04X perfect=%d", cancel, perfect ? 1 : 0);
        }
    }
}

} // namespace yokai
