# DLC2 (v3.0.1.0) Plugin Adaptation Inventory (`split09`)

Offline audit of the 3 active `split09` C++ plugins installed in `<NIOH3_GAME_DIR>\plugins\` (plus `DragonBladeProbe.dll` / `LooseFileLoader.dll` triage), their canonical source trees & build commands, every binary-version-sensitive dependency, and a reusable offline AOB/RIP scanner dry-run on v2.02.0.

## Deliverables

- [`plugin_inventory.json`](plugin_inventory.json) — Machine-readable inventory extracted directly from the 3 canonical source trees (reproducible via [`build_plugin_inventory.py`](build_plugin_inventory.py)).
- [`scan_v301_aobs.py`](scan_v301_aobs.py) — Reusable offline AOB + RIP-relative/E8 target scanner for any captured `{text,rdata,pdata}.bin` (+ `capture.json`) directory.
- [`v202_dryrun_report.json`](v202_dryrun_report.json) — Dry-run verification output against `<MODDING_TOOLS_DIR>\evidence\runtime-code\` (160/160 PASS, 21/21 RIP/E8 decoders OK).
- [`v301_scan_report.json`](v301_scan_report.json) — Live v3.0.1.0 scan output against `DLC2_v301/runtime_code/` (`source_masked`: 92/160 PASS; `reloc_masked`: 102/160 PASS, 15/21 canonical RIP/E8 decoders OK + 2/4 fixed-pin `g_SessionSlot` decoders OK; fixed pins: 35/84 exact, 41/84 `reloc_masked`).

---

## 1. Canonical Sources & Build Commands (100% SHA-256 Matched to Installed `split09` DLLs)

| Plugin DLL | Installed Size & SHA-256 | Canonical Staged Source Tree | Derivation / Patch | Build Entrypoint |
|---|---|---|---|---|
| `YokaiMorphRevival.dll` (v4.1.1) | 1,848,320 B · `98ce9fde3aa03dad0c198eca4006dda035be2b173ff1f841c7385fa77610e130` | `Wave11_next/P1_20261215/next/join09/c1r1/build_plugin/` (83/83 files match `source.json`) | `author07/art04/build_plugin/` + `join09/c1r1/brute.patch` (`5200b8c0da89`, Brute motion `70800 -> 99700`) | `Wave11_next/P1_20261215/next/join09/build_counter.py` (CMake + Ninja, MSVC x64 `/MT /W4 /WX /Brepro`) |
| `UnrestrictedSkillSlots.dll` (v3.1.4) | 899,584 B · `91fafdcd3970b389c81669a148e1d1549dc8d5bed0d1d10704771a47981e3fe4` | `Wave11_next/P1_20261215/next/join08/ui02/project/` (**NOT** `ui01` `99e4b0f53a4b`!) | `join06/ui01/project/` + `join08/ui02/staff.patch` (`b05c0501d115`, paired with `join08/rev02` `archive_03`) | `Wave11_next/P1_20261215/next/slots07/second/fourth/build4.py` (CMake + Ninja, MSVC x64 `/MT /W4 /WX`) |
| `SenshinGP.dll` (D12) | 708,608 B · `bb070a7b4bc3a6c3b40a28c0f222ee38c47849118c7ed35067d0dbb074d8b0b7` | `Wave11_next/D12/trace/plugin/` + `Wave11_next/D9_guard/guard9.hpp` + `Wave11_next/D12/trace/buildA/pins.hpp` | Generated `pins.hpp` from v2.02 `text.bin` (`plugin12.py` SHA-256 `877456fabf87`) | `Wave11_next/D12/trace/plugin12.py` (`cl.exe /std:c++latest /O2 /MT /W4 /WX /Brepro /LD` + `safetyhook_static.lib`) |

### Non-`split09` DLLs Present in `plugins/`

- **`DragonBladeProbe.dll`** (1,507,840 B · `a256c8360770...`, mtime `2026-10-06`): **OBSOLETE RESEARCH PROBE — NOT NEEDED BY `split09`.** Exact match to `<MODDING_TOOLS_DIR>\build-native-vs2026\bin\Release\DragonBladeProbe.dll` (`backups/probe-011-frozen`). Absent from `split09/manifest.json`, `split08/manifest.json`, and RC2; only checked opportunistically by `Wave11_next/D12/check_log12.py`. Exclude from v3.0.1.0 adaptation.
- **`LooseFileLoader.dll`** (1,104,384 B · `d161d6fee919...`): Third-party infrastructure; already initializes cleanly on v3.0.1.0 (`NIOH3PluginLoader.log` 2026-12-17 13:10:13).

---

## 2. Version Gates, AOBs, and HIGH-RISK Hardcoded RVAs

All 3 active plugins failed immediately on v3.0.1.0 due to explicit `2.0.2.0` version gates (`YokaiMorphRevival.log`, `UnrestrictedSkillSlots.log`; `SenshinGP.dll` returns `false` before opening its log).

| Plugin | Version / Image Gates | Scannable AOB / Unique-Pin Patterns | Fixed-RVA `memcmp` Pins (Non-AOB) | Hardcoded RVAs (NO AOB — HIGH RISK) |
|---|---|---|---|---|
| `YokaiMorphRevival` | `2.0.2.0` (`aob_resolver.hpp:15-18`), `ScanAobExact` + `resolved_rva == expected_rva` (`aob_resolver.cpp:224,255`), `image_size == 0x52FB000` (`living99/probe.hpp:138`) | **132** (94 mandatory, 38 optional; 11 RIP global anchors + 3 E8 call decoders; **9** have unmasked rel32/RIP operands in source `mask[]`) | **32** (`style99/c1_observer.hpp`: 9; `living99/probe.hpp`: 4; `living99/fee_layout.hpp`: 19) | **Core (4)**: `kRvaPhysicsWorld` (`0x045B9E50`), `kRvaStageMgr` (`0x045B9E58`), `kRvaSaveController` (`0x045C8480`), `kRvaHitAcceptRejectEpilogue` (`0x0117C6ED`). **Style99 (user-visible)**: `g_style_session_slot` (`0x04709B50`), MidHooks `0x329889`/`0x329895`/`0x2A32AE`, return addrs `0x2A3252`/`0x78AD42`. **Living99 (shadow, writes=0)**: MidHooks `0x8430AD`/`0x842A31`/`0x1AB4CF3` + 12 return addrs. |
| `UnrestrictedSkillSlots` | `2.0.2.0` (`aob_scanner.hpp:21-24`), exact RVA asserts on all 18 AOBs, `image_size == 0x52FB000` (`staff_ui.hpp:332`), `archive_03.bin`/`load_inf_03.bin` SHA-256 & byte-size pin (`katana22_ids.hpp:25-28`) | **18** (2 combat `aob_scanner.hpp`, 9 `skill_menu.cpp`, 7 `skill_scroll.cpp`; all exact unmasked in v2.02; 5 `skill_menu` sites decode `g_ResManager` / `kRvaSkillProfile`) | **52** (`kRenderPrologue` 38 B: 1; `staff_sites.inc` 12 B pins: 51, of which 11 are non-unique in `.text`) | **Core (12)**: `kRvaPlayerActionFsmVtable` (`0x038FE698` `.rdata`), `kRvaIsSkillEquipped` (`0x28A88C`), `kRvaCheckSec3Rule` (`0x2B2D88`), `kRvaGetParentActor` (`0x2B2CF4`), `kRvaGetActorSkillComp` (`0x28AD94`), `kRvaWeaponTypeToSkillWepId` (`0x555B08`), `kRvaStanceToSkillStanceIdx` (`0x555BDC`), `kRvaGetEquippedSkillFromBuf` (`0x556DAC`), `kRvaGetSkillData294` (`0x556E0C`), `kRvaSkillProfile` (`0x4751860`), `kRvaIsSkillLearned` (`0x555EB8`), `kRvaResManager` (`0x45B9E30`). **Menu**: 5 `match` jump RVAs. **Staff UI**: 51 MidHook RVAs + `StaffPreload` global (`0x04B50348`) + `OverviewAttach` `.rdata` end (`0x039779E8`) + 8 RET RVAs + 16 branch targets. |
| `SenshinGP` | `2.0.2.0` (`gp12.cpp:213-217`), 10 fixed-RVA `memcmp` pins (`pins.hpp:7-29`), `plugin12.py` v2.02 `text.bin` SHA-256 pin | **10** (`pins.hpp` 24/42 B byte pins — **ZERO runtime AOB scanner**, but all 10 bytes are unique in v2.02 `.text`; `load_mgr` decodes `g_EffectManager`, `player` decodes `g_ActorRoot`) | **0** (all 10 promoted to scannable unique pins) | **ALL 11** (`pin::settle`, `end_hits`, `timed_sound`, `player`, `params`, `burst`, `end_fx`, `load_mgr`, `anim_frame`, `resolve`, plus global `pin::manager = 0x045B9E38`). Note: 5 of 10 (`player`, `params`, `burst`, `end_fx`, `anim_frame`) + `g_EffectManager` overlap directly with `YokaiMorphRevival` AOBs! |

### Critical Engineering Traps Found in v2.02 Code

1. **`YokaiMorphRevival/src/aob_resolver.cpp` does NOT relocate dynamically**: `ResolveAllAobs` calls `ScanAobExact` and requires `res.resolved_rva == spec.expected_rva` and `target == kRva*`. Furthermore, 9 of its 132 source masks leave `0xFF` on rel32/RIP displacements (`GetLocalPlayerActor`, `GetOnmyoBoxSlotFromSave`, `GetItemData`, `GetSoulCore0186ByItemId`, `ReiryokuMgr_SubReiryoku`, `RequestLoadCharacterAsset`, `IsCharacterAssetLoaded`, `HasActiveChildSummon`, `DespawnChildSlot`), and 3 of those (`GetLocalPlayerActor`, `GetItemData`, `DespawnChildSlot`) become non-unique once reloc-masked and need longer v3.0.1.0 signatures.
2. **Active `style99` & `living99` subsystems in `YokaiMorphRevival.dll`**: `YMR_STYLE_CAPTURE=1`, `YMR_LIVING99_OBSERVE=1`, and `YMR_LIVING99_SHADOW=1` are compiled into `split09`'s DLL. Both fail softly without blocking core Yokai Morph, **but** Style Meter HUD (`style99`) is a visible `split09` feature and depends on 3 hardcoded MidHooks (`0x329889`, `0x329895`, `0x2A32AE`), 2 return addresses, and `g_style_session_slot` (`0x04709B50`).
3. **PE `SizeOfImage` gates**: Both `living99/probe.hpp:138` and `UnrestrictedSkillSlots/src/staff_ui.hpp:332` hardcode `image_size == 0x52FB000` (v3.0.1.0 is `0x567A000`).

---

## 3. Table Index, Row Count, Stride & Companion File Dependencies

| Dependency | Affected Plugin(s) | v2.02.0 Assumption | v3.0.1.0 Impact / Action |
|---|---|---|---|
| **Skill Table** (`03[294] -> 03[351]`) | `UnrestrictedSkillSlots` (`katana22_ids.hpp`, `katana22.hpp`, `staff.hpp`, `skill_menu.cpp`, `slot_filter.cpp`, `staff_sites.inc:40`) | `Stride = 192` (`0xC0`), `kCount = 1101`, `PairRows = 1126`, Staff rows `1103..1122`, fields `+0x18` (SID), `+0x2C` (cmd), `+0xAC` (owner), `+0xB8` (flag), `+0xB9` (mystic), 1,118 embedded 192-byte row SHA-256s + exact `archive_03`/`load_inf_03` SHA-256s | **CRITICAL BREAK (offsets unshifted per `schema03`)**: v3.0.1.0 stride is **196 B (`0xC4`)** (`+4 B` **appended at `+0xC0..+0xC3`**, so `+0x00..+0xBF` including `+0x18`/`+0x2C`/`+0xAC`/`+0xB8`/`+0xB9` have `delta=0`) and vanilla rows grew `1101 -> 1191` (`+90` DLC2 skills). Must still update stride (`196`), `kCount` (`1191`), `PairRows`, Staff row indices, and regenerate all row & archive SHA-256 digests. |
| **CharaParam** (`03[970] -> 03[1155]`) | `YokaiMorphRevival` (`soul_core_stat_scaler.cpp:213-236`) | Reads `chara_param + 0x00` (`chara_param_id`) and `chara_param + 0x80` (`char_type`) via `*(actor + 0xE8)` | **SAFE (confirmed by `schema03`)**: v3.0.1.0 stride grew `920 B -> 924 B`, with `+4 B` inserted at `+0x24C`. Both reads (`+0x00`, `+0x80`) are `< 0x24C` and remain **unshifted**. |
| **Weapon Category** (`03[992] -> 03[1178]`) | `UnrestrictedSkillSlots` (`staff_category.inc`, `staff_ui.hpp:115-157`) | Hardcoded 128-byte `cold` row bytes, `FormKey = 0x1EB`, string-pool offset `0xB1`/`0x131`, `OriginalCount = 18` overview categories | **SAFE (confirmed by `schema03`)**: `03[992] -> 03[1178]` is **byte-identical** to v2.02.0 (only index shifted `992 -> 1178`). |
| **Soul Core Catalog** (`YokaiMorphRevival_soul_cores_84.json` + `03[186] -> 03[216]`) | `YokaiMorphRevival` (`config_and_catalog.hpp`, `owned_soul_core_inventory.cpp`) | Installed JSON (`399a24b78d1a`, 84 rows / 83 usable, `game_version: Nioh 3 Steam v2.02.0`), fixed `std::array<SoulCoreConfig, 84>`, reads `sc0186+0x00` & `+0x18` | **COMPATIBLE / OPTIONAL EXPANSION (`schema03`)**: `03[216]` grew `84 -> 96` (`+12` DLC2 cores; existing 84 unchanged/unmoved). Existing 84-core catalog continues working; expand `kSoulCoreCatalogCount` to `96` only if exposing DLC2 cores. |
| **`engine_db/*.yaml`** | Repo harness (`tools/harness/run_checks.py`) | Pinned to `game_build: 2.0.2.0` (`functions.yaml`: 170 entries, `hijacks.yaml`: 37 hooks, `ids.yaml`: 138 entries) against legacy `仁王3*` trees | Must be updated (marking refuted v2.02 facts `status: wrong` rather than deleting) once v3.0.1.0 hooks land. |

---

## 4. Offline Scanner Usage & v2.02.0 Dry-Run Verification

Dry-run command executed against v2.02.0 runtime dump:

```powershell
$py = 'python'
& $py 'DLC2_v301\analysis\plugins\scan_v301_aobs.py' `
  --runtime-dir '<MODDING_TOOLS_DIR>\evidence\runtime-code' `
  --include-fixed-pins --verify-v202 `
  --out 'DLC2_v301\analysis\plugins\v202_dryrun_report.json'
```

Observed v2.02.0 dry-run results (exit code `0`, `3.78s` default / `9.38s` with `--include-fixed-pins`):

| Plugin | Canonical Patterns | `source_masked` PASS | `exact` PASS | `reloc_masked` PASS | RIP / E8 Decoders OK |
|---|---:|---:|---:|---:|---:|
| `YokaiMorphRevival` | 132 | **132 / 132** | **132 / 132** | 129 / 132 | **14 / 14** |
| `UnrestrictedSkillSlots` | 18 | **18 / 18** | **18 / 18** | 15 / 18 | **5 / 5** |
| `SenshinGP` | 10 | **10 / 10** | **10 / 10** | 8 / 10 | **2 / 2** |
| **Total** | **160** | **160 / 160 (100%)** | **160 / 160 (100%)** | **152 / 160** | **21 / 21 (100%)** |

---

## 5. Steam v3.0.1.0 Runtime Code Scan Results (`v301_scan_report.json`)

Executed against read-only unpacked vanilla Steam v3.0.1.0 dump `DLC2_v301/runtime_code/` (`EXE SHA-256: C1FF753823564C55...`, `ImageSize = 0x0567A000`, `.text` RVA `0x1000` / `62,839,067 B` entropy `6.400532`, `.rdata` RVA `0x03BEF000`, `.pdata` RVA `0x05197000`, `.data` RVA `0x047E3000`; exit code `0`, `11.19s`):

```powershell
$py = 'python'
& $py 'DLC2_v301\analysis\plugins\scan_v301_aobs.py' `
  --runtime-dir 'DLC2_v301\runtime_code' `
  --mode reloc_masked --include-fixed-pins `
  --out 'DLC2_v301\analysis\plugins\v301_scan_report.json'
```

### Canonical AOB / Unique-Pin Survival (160 Patterns)

| Plugin | Total | `source_masked` PASS | `reloc_masked` PASS (Mand / Opt) | `reloc_masked` MISS | `reloc_masked` AMBIG | `exact` PASS | RIP / E8 OK |
|---|---:|---:|---:|---:|---:|---:|---:|
| `YokaiMorphRevival` | 132 | 84 (47M / 1A) | **89** (62/94 mand, 27/38 opt) | 40 | 3 | 39 | **13 / 14** |
| `UnrestrictedSkillSlots` | 18 | 4 (14M / 0A) | **7** (6/11 mand, 1/7 opt) | 9 | 2 | 4 | **1 / 5** |
| `SenshinGP` | 10 | 4 (6M / 0A) | **6** (6/10 mand) | 3 | 1 | 4 | **1 / 2** |
| **Total** | **160** | **92** (67M / 1A) | **102** (74/115 mand, 28/45 opt) | **52** | **6** | **47** | **15 / 21** |

- `reloc_masked` rescued **10** patterns with **0** regressions (`YMR`: `GetSoulCore0186ByItemId`, `ReiryokuMgr_SubReiryoku`, `RequestLoadCharacterAsset`, `IsCharacterAssetLoaded`, `HasActiveChildSummon`; `USS`: `kSlotAvailability`, `kDirectoryLayout`, `kDirectoryScroll`; `SenshinGP`: `pin::end_hits`, `pin::load_mgr`).
- **0 / 160** patterns remained at their v2.02.0 RVA (every function moved).

### Extended Fixed-RVA `memcmp` Pin Survival (84 Pins)

| Plugin | Subsystem | Total | `exact` PASS | `reloc_masked` PASS | MISS | AMBIG | Notes |
|---|---|---:|---:|---:|---:|---:|---|
| `YokaiMorphRevival` | `style99` + `living99` | 32 | 3 | **8** | 3 | 21 | `style99_online` & `style99_coop` both uniquely resolved and decoded `g_SessionSlot = 0x04A3BB80` (`+0x332030`) |
| `UnrestrictedSkillSlots` | `kDirectoryRender` + `staff_ui` (51) | 52 | 32 | **33** | 8 | 11 | `kDirectoryRender` disambiguated to `0x02155D74` (`kDirectoryLayout - 0x26`); 33/51 `staff_ui` unique + 7 trivially paired in `+0x257k..+0x258k` |

### Decoded v3.0.1.0 Globals & Direct E8 Targets (Cross-Plugin Verified)

| Target | v2.02.0 RVA | v3.0.1.0 RVA | Delta | Source Anchor(s) |
|---|---:|---:|---:|---|
| `g_HitManager` | `0x047452E0` | `0x04EA7B50` | `+0x762870` | YMR `anchor_g_HitMgr` |
| `g_ActorRoot` | `0x04745348` | `0x04EA7BB8` | `+0x762870` | YMR `anchor_g_actorRoot` (also SenshinGP `pin::player`) |
| `g_InventoryManager` | `0x04751530` | `0x04EB3DA0` | `+0x762870` | YMR `anchor_g_inventoryManager` |
| `g_SaveData` / `kRvaSkillProfile` | `0x04751860` | `0x04EB40D0` | `+0x762870` | YMR `anchor_g_SaveData` **AND** USS `kSlotAvailability` (exact match) |
| `g_StatsMgr` | `0x04751878` | `0x04EB40E8` | `+0x762870` | YMR `anchor_g_StatsMgr` |
| `g_ResManager` | `0x045B9E30` | `0x048EB620` | `+0x3317F0` | YMR `anchor_g_ResManager` (also USS `kRvaResManager`) |
| `g_EffectManager` / `pin::manager` | `0x045B9E38` | `0x048EB628` | `+0x3317F0` | YMR `anchor_g_EffectManager` **AND** SenshinGP `pin::load_mgr` (exact match) |
| `g_CollisionWorld` | `0x045C6F38` | `0x048F8A08` | `+0x331AD0` | YMR `anchor_g_CollisionWorld` |
| `g_SessionSlot` (`style99` / `living99`) | `0x04709B50` | `0x04A3BB80` | `+0x332030` | YMR `style99_online` **AND** `style99_coop` (exact match) |
| `g_InputManager` | `0x04B5A7C8` | `0x04EC7790` | `+0x36CFC8` | YMR `anchor_g_InputMgr` |
| `g_MouseManager` | `0x04BD08D8` | `0x04F3E398` | `+0x36DAC0` | YMR `anchor_g_MouseMgr` |
| `EnemyIter_Next` (E8) | `0x0054AE88` | `0x00551B08` | `+0x6C80` | YMR `EnemyIter_Next_CallSite` |
| `EffectMgr_SpawnInternal` (E8) | `0x004CE90C` | `0x00660E00` | `+0x1924F4` | YMR `EffectMgr_SpawnOnChar_2C6CE0` |
| `EffectMgr_Stop` / `pin::end_fx` (E8) | `0x003ED520` | `0x0057E9F4` | `+0x1914D4` | YMR `EffectMgr_StopCallsite_2C8C36` (disambiguates SenshinGP `pin::end_fx` hit #2!) |

### Cross-Check Disambiguations & Remaining Phase 1 Reverse-Engineering Scope

1. **`SenshinGP` (smallest Phase 1 target — 7/10 already resolved)**:
   - Unique PASS (6): `pin::end_hits` (`0x005AA67A`), `pin::timed_sound` (`0x0030EB14`), `pin::params` (`0x0030E464`), `pin::burst` (`0x0067E9C8`), `pin::load_mgr` (`0x003F1CD7` -> `pin::manager = 0x048EB628`), `pin::resolve` (`0x005AB8A0`).
   - Disambiguated (1): `pin::end_fx` = `0x0057E9F4` (hit #2 of 3, confirmed by YMR `EffectMgr_Stop`).
   - Remaining MISS (3): `pin::settle` (`v202=0x003277C4`), `pin::player` (`0x0020A914`, shared with YMR `GetLocalPlayerActor`; `g_ActorRoot` already resolved to `0x04EA7BB8`), `pin::anim_frame` (`0x00481414`, shared with YMR `Motion_GetFrame_481414`).
2. **`UnrestrictedSkillSlots`**:
   - Unique PASS (7/18): `kSite1Aob` (`0x005F72BA`), `kSite2Aob` (`0x003D99BD`), `kSlotAvailability` (`0x020FB1CE` -> `kRvaSkillProfile = 0x04EB40D0`), `kDirectoryLayout` (`0x02155D9A`), `kDirectoryScroll` (`0x021CCAB9`), `kDirectoryMouse` (`0x021BF51F`), `scroll::kMouse` (`0x021BF57E`).
   - Near-trivial AMBIGUOUS (2): `kNinjaDirectory` & `kSamuraiDirectory` share the exact pair `[0x0215E01C, 0x0215EBD5]` (delta `~+0x25B700`, same `+0x258k..+0x25Fk` UI cluster); `kDirectoryRender` disambiguates to `0x02155D74` (`kDirectoryLayout - 0x26`).
   - Remaining AOB MISS (9: 3 mandatory `kSlotCandidates`, `kLoadoutCandidates`, `kDirectoryMouseMiss` + 6 optional `scroll::*`), plus 10 core hardcoded helpers/vtables (`kRvaPlayerActionFsmVtable` + 9 helpers, since `kRvaSkillProfile` & `kRvaResManager` are already decoded) and 8 MISS / 3 generic-prologue AMBIG in `staff_ui` (likely shifted by `0xC0 -> 0xC4` SkillTable stride immediate).
3. **`YokaiMorphRevival`**:
   - Unique PASS (89/132): 62/94 mandatory + 27/38 optional; 13/14 RIP/E8 anchors resolved (only `anchor_g_UIManager` missed).
   - AMBIGUOUS (3 mandatory): `GetItemData` (`cnt=6`; hit #4 `0x0030339C - 0x18 = 0x00303384`, matching `capture.json`'s `get_item_data_call_targets` probe!), `DespawnChildSlot` (`[0x0031DDC4, 0x0070A650]`), `EnemyIter_Begin` (`[0x00898EE8, 0x00971158]`).
   - Remaining MISS (40: 29 mandatory + 11 optional) plus 4 core hardcoded RVAs (`kRvaPhysicsWorld`, `kRvaStageMgr`, `kRvaSaveController`, `kRvaHitAcceptRejectEpilogue`) and `style99`/`living99` fixed hooks.
