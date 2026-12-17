#!/usr/bin/env python3
"""Extract all 127 runtime-required & v4.0 binary-verified AOBs from the Phase-0 JSON specs,
v2_phase1_aob_spec.json, re_v3_engine/V3_ENGINE_RE_SPEC.json, and re_v4_engine/V4_ENGINE_RE_SPEC.json
into src/aob_patterns_generated.hpp with zero manual hex transcription.
"""

from __future__ import annotations

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC_INPUT = ROOT / "re_core" / "input_aim" / "input_aim_spec.json"
SPEC_SUMMON = ROOT / "re_core" / "summon_onmyo" / "summon_onmyo_spec.json"
SPEC_MORPH = ROOT / "re_core" / "morph_engine" / "morph_hooks_spec.json"
SPEC_V2_P1 = ROOT / "build_plugin" / "scripts" / "v2_phase1_aob_spec.json"
SPEC_V3_ENG = ROOT / "re_v3_engine" / "V3_ENGINE_RE_SPEC.json"
SPEC_V4_ENG = ROOT / "re_v4_engine" / "V4_ENGINE_RE_SPEC.json"
OUT_HPP = ROOT / "build_plugin" / "src" / "aob_patterns_generated.hpp"

REQUIRED_INPUT = [
    "PlayerInputCtrl_MidHook_AimGateway",
    "IsPlayerInRangedAim",
    "ActionFSM_ForceChangeAction",
    "KiMgr_CanKiPulse",
    "KiMgr_IsPerfectKiPulse",
    "KiMgr_ApplyKiPulseRecovery",
    "KiMgr_SetCurrentKi",
    "ActionFSM_KiPulseVFXSFX",
    "ActionFSM_PostKiPulse",
    "ActionFSM_SetFlagBit",
    "Gamepad_IsKeyHeld",
    "Gamepad_IsKeyJustPressed",
    "KBM_IsKeyHeld",
    "KBM_IsKeyJustPressed",
]

REQUIRED_SUMMON = [
    "GetLocalPlayerActor",
    "GetPlayerEquipData",
    "GetOnmyoBoxSlot",
    "GetOnmyoBoxSlotFromSave",
    "GetItemData",
    "GetSoulCore0186ByItemId",
    "ReiryokuMgr_GetActiveGauge",
    "ReiryokuGauge_SetValue",
    "ReiryokuMgr_AddReiryoku",
    "ReiryokuMgr_SubReiryoku",
    "RequestLoadCharacterAsset",
    "UnloadCharacterAsset",
    "IsCharacterAssetLoaded",
    "SpawnChildSummon",
    "UpdateChildSummons",
    "HasActiveChildSummon",
    "GetChildSlotEntry",
    "GetChildCharacter",
    "DespawnChildSlot",
    "Effect_PlayOnChar",
]

REQUIRED_MORPH = [
    "GameMain_Tick_PostPlayer_39e5ab",
    "Char_SubmitRender_PostHide_404d7c",
    "EquipMgr_GetSlotsBase",
    "EquipMgr_SetAllDisp",
    "Char_SetPos_Full",
    "Char_GetYawRad",
    "Char_SetYawDeg",
    "MoveComp_AddYawDelta",
    "Stage_Raycast",
    "Stage_DeadAreaCheck",
    "Char_GetLastLandPos",
    "MasterDamage_ScaleDR_7962bb",
    "ApplyHpDamage",
    "ProcessHitResult_SuperArmor_327c9f",
    "HitAccept_GrabBlock_117a99f",
    "Grab_Start",
    "Char_IsDieOrDying_Internal",
    "Load_IsLoadEnd_Internal",
    "UI_IsOpenMainMenu_Internal",
    "Yashiro_IsOpenMenu_Internal",
    "RTM_IsPlaying_Internal",
    "RTM_IsRtmMode_Internal",
    "Movie_IsEndOfPlay_Internal",
    "Save_IsBusy_Internal",
]

REQUIRED_V2_P1 = [
    "GetPlayerLockOnTarget",
    "Model_StartDissolveFade",
    "Camera_Quake",
    "Sound_PlaySE2D",
]

REQUIRED_V3_GLOBALS = [
    "g_inventoryManager",
    "g_ResManager",
    "g_UIManager",
    "g_InputMgr",
    "g_actorRoot",
    "g_SaveData",
    "g_StatsMgr",
]

REQUIRED_V3_FUNCS = [
    "Inv_GetCount",
    "Item_GetFamiliarityTier",
    "SoulCore_CalcAttack",
    "SoulCore_CalcDefense",
    "MasterDamage_ScaleOutgoingAndDR_7960B5",
    "ActionFSM_GetParentChar",
    "UI_InputMgr_AfterPoll_4354AF",
    "UI_IsKeyJustPressed",
    "UI_IsKeyHeld",
    "CharLogic_TestActionState",
    "IsBurstBreakHit_786898",
    "ProcessHitResult_AfterBurstBreakCheck_327432",
    "ProcessHitResult_BurstBreakReact_327D0A",
    "MasterDamage_AfterBurstBreakCheck_795CA4",
    "BurstBreak_OnDefender_11789D0",
    "BurstBreak_OnAttacker_23693A0",
    "ActorRoot_GetEnemyList",
    "EnemyIter_Begin",
    "EnemyIter_Next_CallSite",
    "ResMgr_RequestPreload",
    "SpawnChildObject",
    "GS_CalcStats_81895C",
    "GS_Skill_Dispatch",
    "SaveData_GetEquippedGS",
    "GS_Table_Lookup",
]

REQUIRED_V4_GLOBALS = [
    "g_MouseMgr",
    "g_HitMgr",
    "g_CollisionWorld",
    "g_EffectManager",
]

REQUIRED_V4_FUNCS = [
    "RawDev_IsHeld_XInput_2974344",
    "RawDev_IsJustPressed_XInput_2974B7C",
    "Item_GetLevel_2FA524",
    "EquipArr_GetSlot_F65D8",
    "SpecialEffect_GetTypeId_557DA0",
    "GetSpecialEffectType_558C50",
    "SpecialEffect_FormatNameW_1BBE2B0",
    "SpecialEffect_FormatValueW_1BC1C6C",
    "ActionFSM_HasFlag_4893B8",
    "HitResult_ResolveOwner_325F4C",
    "HitInfo_Ctor_2B42B4",
    "BuildHitResult_2B4A3C",
    "SubmitHit_7897B0",
    "HitInfo_Dtor_2B8504",
    "GetCommonAttackDataById_5CA188",
    "CollisionHandle_Delete_6670F0",
    "ClearActorAttackHitboxes_666FA0",
    "EffectComp_EraseById_2CA15C",
    "EffectMgr_SpawnOnChar_2C6CE0",
    "EffectSpawnParam_Init_48E97C",
    "AttackCollMgr_DeleteAll_5B4DA4",
    "Cond_02EF_KiPulseReady_F6594",
    "Cond_02F0_KiPulsePerfect_8440FC",
    "NiohTenshin_PlayAura_842BB0",
    "Child_GracefulEnd_681E9C",
]

REQUIRED_V4_MIDHOOKS = [
    "OnmyoBox_CalcStat_AfterSlot0_1AB3C44",
    "HitResult_CanHit_Gate_78A7FE",
    "SpawnActorHitbox_2B7F30",
    "ShapeHitboxCreate_5CA5D8",
]


def parse_pattern(exact_str: str, masked_str: str | None) -> tuple[list[int], list[int]]:
    exact_toks = exact_str.strip().split()
    bytes_out = [int(t, 16) for t in exact_toks]
    if masked_str:
        mask_toks = masked_str.strip().split()
        assert len(mask_toks) == len(exact_toks)
        mask_out = [0x00 if t == "??" else 0xFF for t in mask_toks]
    else:
        mask_out = [0xFF] * len(bytes_out)
    return bytes_out, mask_out


def main() -> None:
    d_in = json.loads(SPEC_INPUT.read_text(encoding="utf-8"))
    d_sum = json.loads(SPEC_SUMMON.read_text(encoding="utf-8"))
    d_mor = json.loads(SPEC_MORPH.read_text(encoding="utf-8"))
    d_v2p1 = json.loads(SPEC_V2_P1.read_text(encoding="utf-8"))
    d_v3 = json.loads(SPEC_V3_ENG.read_text(encoding="utf-8"))
    d_v4 = json.loads(SPEC_V4_ENG.read_text(encoding="utf-8"))

    in_map = {}
    for lst_key in ("primary_hooks", "native_callees", "optional_diagnostic_or_fallback_hooks"):
        for item in d_in.get(lst_key, []):
            in_map[item["name"]] = item

    sum_map = d_sum["functions"]
    mor_map = {a["name"]: a for a in d_mor["anchors"]}
    v2p1_map = {a["name"]: a for a in d_v2p1["anchors"]}
    v3_globals = d_v3["globals"]
    v3_funcs = d_v3["functions_and_hooks"]
    v4_globals = d_v4["globals"]
    v4_funcs = d_v4["functions"]
    v4_midhooks = d_v4["midhooks"]

    entries: list[dict] = []

    for name in REQUIRED_INPUT:
        rec = in_map[name]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["aob_exact"], rec.get("aob_masked"))
        masked_unique = int(rec.get("masked_match_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "input_aim",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
            }
        )

    for name in REQUIRED_SUMMON:
        rec = sum_map[name]
        rva = int(rec["rva"], 16)
        offset = int(rec["aob_28b_offset"])
        b_exact, b_mask = parse_pattern(rec["aob_28b"], None)
        entries.append(
            {
                "id": name,
                "source": "summon_onmyo",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": True,
            }
        )

    for name in REQUIRED_MORPH:
        rec = mor_map[name]
        rva = int(rec["rva"], 16)
        offset = int(rec["aob_offset"])
        b_exact, b_mask = parse_pattern(rec["aob_28b"], rec.get("aob_28b_masked"))
        masked_unique = int(rec.get("aob_masked_match_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "morph_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
            }
        )

    for name in REQUIRED_V2_P1:
        rec = v2p1_map[name]
        rva = int(rec["rva"], 16)
        offset = int(rec["aob_offset"])
        b_exact, b_mask = parse_pattern(rec["aob_28b"], rec.get("aob_28b_masked"))
        masked_unique = int(rec.get("aob_masked_match_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "v2_phase1",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
            }
        )

    for name in REQUIRED_V3_GLOBALS:
        grec = v3_globals[name]
        rec = grec["aob"]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["exact_aob"], rec.get("masked_aob"))
        masked_unique = int(rec.get("masked_count", 0)) == 1
        entries.append(
            {
                "id": rec["name"],
                "source": "v3_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
            }
        )

    for name in REQUIRED_V3_FUNCS:
        rec = v3_funcs[name]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["exact_aob"], rec.get("masked_aob"))
        masked_unique = int(rec.get("masked_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "v3_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
                "optional": False,
            }
        )

    for name in REQUIRED_V4_GLOBALS:
        grec = v4_globals[name]
        rec = grec["aob"]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["exact_aob"], rec.get("masked_aob"))
        masked_unique = int(rec.get("masked_count", 0)) == 1
        entries.append(
            {
                "id": rec["name"],
                "source": "v4_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
                "optional": True,
            }
        )

    for name in REQUIRED_V4_FUNCS:
        rec = v4_funcs[name]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["exact_aob"], rec.get("masked_aob"))
        masked_unique = int(rec.get("masked_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "v4_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
                "optional": True,
            }
        )

    for name in REQUIRED_V4_MIDHOOKS:
        rec = v4_midhooks[name]
        rva = int(rec["rva"], 16)
        offset = int(rec.get("aob_offset", 0))
        b_exact, b_mask = parse_pattern(rec["exact_aob"], rec.get("masked_aob"))
        masked_unique = int(rec.get("masked_count", 0)) == 1
        entries.append(
            {
                "id": name,
                "source": "v4_engine",
                "rva": rva,
                "aob_offset": offset,
                "bytes": b_exact,
                "mask": b_mask,
                "masked_unique": masked_unique,
                "optional": True,
            }
        )

    assert len(entries) == 127, f"Expected 127 entries (94 v2/v3 + 33 v4.0), got {len(entries)}"
    max_len = max(len(e["bytes"]) for e in entries)
    assert max_len <= 48, f"Pattern len {max_len} > 48"

    lines = [
        "#pragma once",
        "",
        "// AUTO-GENERATED by scripts/gen_aob_table.py from Phase-0 + v2.0 + v3.0 + v4.0 Engine RE JSON specs.",
        "// DO NOT EDIT BY HAND.",
        "",
        "#include <array>",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace yokai {",
        "",
        "enum class AobId : std::size_t {",
    ]
    for idx, e in enumerate(entries):
        lines.append(f"    {e['id']} = {idx},")
    lines.extend(
        [
            f"    Count = {len(entries)},",
            "};",
            "",
            "inline constexpr std::size_t kRequiredAobCount = static_cast<std::size_t>(AobId::Count);",
            "inline constexpr std::size_t kCoreMandatoryAobCount = 94u;",
            "inline constexpr std::size_t kMaxAobPatternLen = 48;",
            "",
            "struct AobSpecEntry {",
            "    AobId                                  id;",
            "    const char*                            name;",
            "    const char*                            source;",
            "    uint32_t                               expected_rva;",
            "    uint32_t                               aob_offset;",
            "    uint8_t                                length;",
            "    bool                                   masked_unique;",
            "    bool                                   optional;",
            "    std::array<uint8_t, kMaxAobPatternLen> bytes;",
            "    std::array<uint8_t, kMaxAobPatternLen> mask;",
            "};",
            "",
            "inline constexpr std::array<AobSpecEntry, kRequiredAobCount> kRequiredAobs = {{",
        ]
    )

    for e in entries:
        b_pad = e["bytes"] + [0] * (48 - len(e["bytes"]))
        m_pad = e["mask"] + [0] * (48 - len(e["mask"]))
        b_str = ", ".join(f"0x{x:02X}" for x in b_pad)
        m_str = ", ".join(f"0x{x:02X}" for x in m_pad)
        is_opt = bool(e.get("optional", False))
        lines.append(
            f"    {{AobId::{e['id']}, \"{e['id']}\", \"{e['source']}\", "
            f"0x{e['rva']:08X}u, {e['aob_offset']}u, {len(e['bytes'])}u, "
            f"{'true' if e['masked_unique'] else 'false'}, "
            f"{'true' if is_opt else 'false'}, "
            f"{{{b_str}}}, {{{m_str}}}}},"
        )

    lines.extend(
        [
            "}};",
            "",
            "} // namespace yokai",
            "",
        ]
    )

    OUT_HPP.write_text("\n".join(lines), encoding="utf-8")
    print(f"Generated {OUT_HPP} with {len(entries)} verified AOB specs (max_len={max_len}).")


if __name__ == "__main__":
    main()
