# Nioh 3 Steam v3.0.1.0 (DLC2) — `archive_03` / `archive_08` / `archive_17` Schema Audit

Offline binary-verified audit comparing **clean Steam v2.02.0 vanilla** + **`split09` (`join08/rev02`)** against **live Steam v3.0.1.0 vanilla** (`<NIOH3_GAME_DIR>\archive\`, strictly read-only).

- Reproducible script: `DLC2_v301/analysis/schema03/analyze_v301_03_08_17.py`
- Machine-readable report: `DLC2_v301/analysis/schema03/v301_03_17_report.json`
- Run: `& 'python' -B -I -X utf8 DLC2_v301/analysis/schema03/analyze_v301_03_08_17.py`

---

## Executive Summary

| Archive | Entries (v2.02 -> v3.0.1) | LFMO Delta | Mod Collisions | Critical Schema Changes |
|---|---:|---|---:|---|
| `archive_03` | `1295 -> 1534` | `+246 / -7`, `1269` shifted (all 7 removed paths were rehashed via `archive_08`) | **0** | 1) `03[294]->03[351]` Skill Table **`192->196 B`** (`+4 B` **appended at `+0xC0`**);<br>2) `03[970]->03[1155]` CharaParam **`920->924 B + 3 B`** (`+4 B` **inserted at `+0x24C`**);<br>3) **ALL 16 weapon skill trees** (`03[1003]->03[1191]`, `03[17]->03[17]`, `03[307]->03[369]`) multiplied node IDs & parent strings **`×100`** (`1->100`, `16->1600`, `28->2800`, `33->3300`);<br>4) `03[186]->03[216]` Soul Core table grew `84 -> 96` (`+12` DLC2 cores). |
| `archive_08` | `1 -> 1` | Same path `/AE/50B70535...`; `8778 -> 9514` keys (`+736 / -0`, `8` rebound) | **0** | Format (`<Ii` relative offsets) and `add_paths` invariants 100% compatible. All 4 custom keys (`0x4CF4`, `0x9BA0..0x9BA2`) & `FF/FF...` paths free. |
| `archive_17` | `897 -> 920` | `+23 / -0` (one new 23-locale group); `920/920` valid `<II` + UTF-16LE | **0** | `17[23]->25`, `17[491]->504`, `17[844]->866`, `17[365]->376`. All custom keys (`0x01F9A531`, `0x02F9A540..43`, `0x03FC90B1`) free; all 3 Senshin hint keys (`0x03CDEB16`, `0x03E0C22A`, `0x03FA4BD7`) & all anchors unchanged. |

---

## 1. Byte-Level Alignment: Skill Table `03[294] -> 03[351]` (`192 B -> 196 B`)

- **Header / Shape**: magic `00220420`, rows `1101 -> 1191` (`+90` DLC2 skills, `0` removed), stride `192 (0xC0) -> 196 (0xC4)`, exact length `8 + 196 * 1191 = 233,444 B`.
- **Exact `+4 B` location**: **APPENDED AT `+0xC0..+0xC3` (`split = 0xC0`)**.
  - Across all `1,101` matched vanilla SIDs (`+0x18`), byte agreement across `[0x08..0xBF]` is **99.7843%** (`703/1101` exact; **`1090/1101`** exact when excluding new DLC2 flag bits in `+0x1E`, where `390` rows gained bits `20`/`21`/`22`).
  - **ZERO field offsets shifted in `[0x00..0xBF]`!**
- **Row index shift**: `rows 0..346` unchanged; `row 347` (`SID=0x0054` 鬼神陀螺 / Deadly Spiral) moved to **`row 1173`**; `rows 348..1100` shifted by **`-1`** (`347..1099`); the `90` new DLC2 skills occupy `1100..1172` and `1174..1190`.
- **New field `+0xC0..+0xC3` (`uint32_t`, bytes `+0xC1..+0xC3 == 0` in all 1,191 rows)**:
  - Common `1,101` vanilla rows: **`1` (`1,100` rows)**, **`2` (`1` row: `row 101`, `SID=0x44AC` 紫电 / Flash Attack)**.
  - Added `90` DLC2 rows: **`1` (`73` rows — all 58 weapon arts/variants, 12 GS skills, 2 secret arts, 1 bow passive)**, **`0` (`17` rows — new DLC2 passives at `rows 1174..1190`, `wep 21/22/23`, `cmd=0`, `flg=0`)**.
  - **Mod rule**: set **`+0xC0 = 1`** (`01 00 00 00`) for all appended weapon martial arts and mystic arts.

### Field Translation (`03[294] -> 03[351]`)

| Field | v2.02 | v3.0.1 | Delta | Common Exact | Used By |
|---|---:|---:|---:|---:|---|
| `uid0`, `uid1` | `+0x00`, `+0x04` | `+0x00`, `+0x04` | `0` | re-sequenced | `registry.py`, `split.py` |
| `link_grp..p14` | `+0x08..+0x17` | `+0x08..+0x17` | `0` | 100.00% | `Table0294` |
| `skill_id (SID)` | `+0x18` | `+0x18` | `0` | 100.00% | `UnrestrictedSkillSlots`, `active_slots`, `D12`, `registry` |
| `flags_1c` | `+0x1C` | `+0x1C` | `0` | 64.58% (`+0x1E` bits 20/21/22) | `learning.py`, `slot_directory.py` |
| `prereq_20`, `parent_24` | `+0x20`, `+0x24` | `+0x20`, `+0x24` | `0` | 99.64% / 100% | `Table0294`, variant links |
| `cmd_slot`, `cmd_disp` | `+0x2C`, `+0x30` | `+0x2C`, `+0x30` | `0` | 100.00% / 99.91% | `slot_filter.cpp`, `skill_menu.cpp`, `slot_directory.py` |
| `currency_40`, `cost_44` | `+0x40`, `+0x44` | `+0x40`, `+0x44` | `0` | 99.82% | `learning.py`, `split.py` |
| `mystic_flag_7c` | `+0x7C` | `+0x7C` | `0` | 99.36% | `split.py` |
| `weapon_id / owner` | `+0xAC` | `+0xAC` | `0` | 100.00% | `slot_filter.cpp`, `skill_menu.cpp`, `staff.hpp`, `registry.py` |
| `active_flag_b8`, `exempt_b9` | `+0xB8`, `+0xB9` | `+0xB8`, `+0xB9` | `0` | 99.91% / 100% | `slot_filter.cpp`, `skill_menu.cpp`, `active_slots.py` |
| `st_hi..flag_bf` | `+0xBA..+0xBF` | `+0xBA..+0xBF` | `0` | 99.91% | `slot_directory.py`, `registry.py` |
| **`NEW u32`** | — | **`+0xC0..+0xC3`** | **+4 B** | — | Set to `1` for custom weapon arts/mystics; update `kStride=196` & `kCount=1191` in `UnrestrictedSkillSlots.dll` |

### 90 New DLC2 Skills Breakdown (Full ZH/EN Catalog in `v301_03_17_report.json`)
- **33** brand-new weapon martial arts (`rows 1115..1147`, names in `17[297]` ZH / `17[723]` EN), e.g., Katana `0x5EC0` 踢退, `0xA859` 连环刺, `0x43A7` 天风; Ninja Splitstaff `0x5950` 逆瀑, `0x42B2` 旋舞穿刺.
- **24** weapon martial art variants (`rows 1148..1171`, `03[1094]+0x0C==0`, parent in `+0x24`, variant tag in `03[1094]+0x28`), e.g., Katana `0xC62E` 剑气·风, `0x058E` 夜叉一文字·连; Ninja Splitstaff `0x209A` 伏虎咆哮·引.
- **1** upgraded weapon art (`row 1172`, `wep 12`, `0x19ED` 浦风 贰 / Ocean Zephyr II).
- **12** Guardian Spirit skills (`wep 26`, `rows 1100..1111`, names in `17[504]`/`17[757]`).
- **20** Samurai/Ninja/Common skills (`wep 21: 6`, `wep 22: 8`, `wep 23: 6` — includes `秘奥·忍`/`秘奥·侍`/`三射寸刻` + `17` new passives at `rows 1174..1190` with `+0xC0=0`).
- **Total active melee weapon arts added (`wep < 16` & `cmd > 0`)**: **58** (across all 16 weapons: `wep 0: 5, 1: 3, 2: 4, 3: 3, 4: 4, 5: 4, 6: 3, 7: 4, 8: 3, 9: 3, 10: 4, 11: 3, 12: 5, 13: 3, 14: 4, 15: 3`).

---

## 2. Byte-Level Alignment: CharaParam `03[970] -> 03[1155]` (`920 B -> 924 B + 3 B`)

- **Header / Shape**: magic `00220420`, rows `1022 -> 1163` (`+141` new rows, `0` removed), record stride `920 (0x398) -> 924 (0x39C)` + trailing `3 * count` bytes of `b'\x1bZ\x00'` (`3066 B -> 3489 B`), `row+0x00 == 3 * row_idx` for all 1,163 rows.
- **Exact `+4 B` location**: **INSERTED AT `+0x24C..+0x24F` (`split = 0x24C`)**.
  - **Smoking-gun boundary proof across all 1,022 common CharaParam IDs (`+0x64`)**:
    - `old +0x248..+0x24B` (151–165 unique values): **`1022/1022 (100.00%)` at `delta=0`**, only `8.4–10.5%` at `delta=+4`.
    - `old +0x24C..+0x24F` (81–166 unique values): only `8.4–9.3%` at `delta=0`, **`1022/1022 (100.00%)` at `delta=+4`**!
  - Excluding header `+0x00..+0x0B` and a global low-`u16` zeroing at `old +0x37C -> new +0x380` (`933/1022` rows changed `100/200/10 -> 0`), **`1004/1022` rows are 100% bit-for-bit identical** across all remaining `906` bytes!
- **New field `+0x24C..+0x24F` (`uint32_t`)**: `0x00000000` on `926/1022` common rows & `140/141` new rows; 32-bit resource/model-variant hashes on `96` common rows + `1` new row (mostly `race 1` / `race 6`).
- **141 new CharaParam rows by `race@+0x80`**: `{0: 77, 1: 37, 2: 11, 4: 1, 6: 15}` (full list of all 64 new `race 1/2/4/6` entries with `a01` indices and ZH/EN names in JSON).

### Field Translation (`03[970] -> 03[1155]`)

| Field | v2.02 | v3.0.1 | Delta | Live Verification (`0x000D15AC` Ippon, `row 805 -> 923`) |
|---|---:|---:|---:|---|
| `str_pool_off` | `+0x000` | `+0x000` | `0` | `3 * 923 = 2769` |
| `chara_id` | `+0x064` | `+0x064` | `0` | `0x000D15AC` |
| `race / chara_type` | `+0x080` | `+0x080` | `0` | `6` (Yokai Summon) |
| `name_text_key` | `+0x0A0` | `+0x0A0` | `0` | `0x00789A59` (`17[441]` ZH / `17[144]` EN) |
| `scale_param` | `+0x120` | `+0x120` | `0` | `100` |
| `loot_group_ids[3]` | `+0x19C` | `+0x19C` | `0` | Mikoshi rows shifted **`223..228 -> 285..290`** |
| `action_table_id (a01_key)` | `+0x21C` | `+0x21C` | `0` | `0x702B` |
| `model_db_hash_0` | `+0x248` | `+0x248` | `0` | `0xF13613A5` (last unshifted dword) |
| **`NEW u32` (variant hash)** | — | **`+0x24C`** | **+4 B** | `0x00000000` |
| **`capsule_radius` (`f32`)** | `+0x264` | **`+0x268`** | **`+4`** | `100.0` at `+0x268` (`+0x264` is `0.0`!) |
| **`visual_3d_scale` (`f32`)** | `+0x2D4` | **`+0x2D8`** | **`+4`** | `1.0` at `+0x2D8` |
| **`collision_scale` (`f32`)** | `+0x2D8` | **`+0x2DC`** | **`+4`** | `1.0` at `+0x2DC` |
| **`weapon_reach_scale` (`f32`)** | `+0x2DC` | **`+0x2E0`** | **`+4`** | `1.1` at `+0x2E0` (`+0x2DC` is `1.0`!) |

---

## 3. Complete `archive_03` Table Mapping (`split09` Modified + Referenced)

### Modified by `split09` (`13` tables + `1` appended entry — **0 mod collisions**)

| v2.02 | v3.0.1 | Rows | Stride | Byte-Identical | Role & Adaptation Notes |
|---:|---:|---:|---:|:---:|---|
| `109` | **`123`** | `34 -> 34` | `36` | YES | WeaponFamilyLink (`0xF17F` free) |
| `182` | **`211`** | `528 -> 592` | `432` | no | LootGroups (`0x5A236/0x81230/0x6174` still at rows `80/81/82`, `+224..+239` empty) |
| `235` | **`282`** | `3362 -> 3785` | `416` | no | ItemTable (`0xF177/0xF17C` & sort `100002400` free; donors `0x432C`->row `453`, `0x093E`->row `450`) |
| `294` | **`351`** | `1101 -> 1191` | **`192->196`** | no | SkillTable (**+4 B at `+0xC0`**, all 25 mod SIDs & `owner=16` free) |
| `469` | **`559`** | `19 -> 19` | `28` | YES | WeaponControllerRefs (`0xF174`, `0x1EB`, `0x3F434E90` free) |
| `474` | **`565`** | `20 -> 20` | `36` | YES | SkillTreeIndex (`0xF17E`, `owner=16`, `0x4CF4` free) |
| `917` | **`1094`** | `1101 -> 1191` | `148` | no | SkillTextLinks (all 25 mod SIDs free) |
| `970` | **`1155`** | `1022 -> 1163` | **`920->924+3B`** | no | CharaParam (**+4 B at `+0x24C`**, Ippon row `805->923`, Mikoshi `223..228->285..290`) |
| `992` | **`1178`** | `23 -> 23` | `128+str` | YES | WeaponCategories (`0xF174`, `order=16` free; string pool offset `0x131` unchanged) |
| `1003` | **`1191`** | `42 -> 47` | `24+str` | no | KatanaSkillTree (**NODE IDs `×100`!** Update D12 parents `'1'->'100'`, `'16'->'1600'`; coords `(±295,260)` clear) |
| `1042` | **`1241`** | `930 -> 1063` | `96` | no | SmithingRecipes (`0xF1B6`/`0xF177` free; donor `0x40B5` moved row `311->337`, `0x432C` moved `332->357`) |
| `1085` | **`1293`** | `52 -> 52` | `20` | YES | MotionBlendTable (`0xF1A1..F1A3` & `0xFFFFE101..03` free) |
| `1130` | **`1347`** | `1714 -> 1757` | `108` | no | LootTableEntries (`0xF17D` free; donor `0x7D17` -> row `1161`) |
| `1295` | **`1534`** (append) | NEW | `24+str` | — | Custom Samurai Splitstaff SkillTree (`/FF/FF82B8DD...`, no collision, sorts after `1533`) |

### Key Read-Only Referenced `archive_03` Tables

| v2.02 | v3.0.1 | Rows | Stride | Identical | Role & Key Findings |
|---:|---:|---:|---:|:---:|---|
| `186` | **`216`** | `84 -> 96` | `84` | no | **Soul Cores (+12 DLC2 cores!)**: all 84 v2.02 cores unmoved (`0` moved, `0` yang_id changed). New cores (`rows 84..95`): Garappa, Doronyudo, Takurobi, Abura-sumashi, Fuku Kappa, Yatsu-no-Kami, Yamahime, Tsuchigumo, Deathblade Demon, Nue, Tatarimokke, Shuten Doji. |
| `17` | **`17`** | `29 -> 33` | `24+str` | no | ShieldSpear SkillTree donor (`0xBEB6` node `28->2800`, parent `'1'->'100'`) |
| `307` | **`369`** | `35 -> 38` | `24+str` | no | Ninja Splitstaff SkillTree donor (`0x2ABB` node `33->3300`) |
| `690` | **`822`** | `4379 -> 4816` | `104` | no | VFX table (`0` v2.02 IDs removed; all 21/21 `03[690]` proxy VFX IDs intact) |
| `1050` | **`1250`** | `12 -> 12` | `164` | YES | Idle costume selector (`split09` Brute/Idle split) |
| `1087` | **`1295`** | `65 -> 65` | `52` | YES | UI input key IDs (`YokaiMorphRevival`) |
| `1115` | **`1329`** | `78 -> 78` | `20` | YES | Command flags (`slot_directory.py`) |
| `1245` | **`1479`** | `85 -> 92` | `116` | no | Combat input codes (all 85 v2.02 rows byte-identical; `+7` codes `0xD5..0xDB` appended) |
| `934` / `80` / `1072` | **`1112` / `90` / `1275`** | `+11`/`+71`/`+51` | `44`/`44`/`28` | no | Twin Dragon buff chain (`0x68E6`, `0x011F`, `0x01A0`, `0x0312` payloads 100% identical) |
| `2` | **`2`** | `9 -> 9` | **`164->168`** | no | Audit-only table (`+4 B` stride; part of a 108-table `164->168 B` global schema bump in `archive_03`, not patched by `split09`) |

---

## 4. `archive_17` & `archive_08` Summary

- **`archive_17` (`897 -> 920`, `+23` entries = 1 new 23-locale group; `920/920` valid `<II` + UTF-16LE)**:
  - `17[23] -> 17[25]` (`/04/184B92C8...`, `1039 -> 1089` rows): ZH-CN item/weapon names (`0x01F9A531` free; anchor `0x014A1660` = `见越锡杖`).
  - `17[491] -> 17[504]` (`/86/C47059DA...`, `4552 -> 4604` rows): ZH-CN base skill names/descs (`0x02F9A540..0x02F9A543` free).
  - `17[844] -> 17[866]` (`/F1/1C68C111...`, `4189 -> 4322` rows): ZH-CN UI labels & categories (`0x03FC90B1` free; Senshin keys `0x03CDEB16`, `0x03E0C22A`, `0x03FA4BD7` still exact vanilla strings; anchors `0x03D3EB91`, `0x03CB27DF` intact).
  - `17[365] -> 17[376]` (`/67/16E8A932...`, `283 -> 291` rows): ZH-CN status names (`造成伤害增加` intact).
  - Additional DLC2 text tables identified: DLC2 weapon arts `17[297]` (ZH-CN) / `17[723]` (EN); DLC2 passives `17[256]` (ZH-CN) / `17[736]` (EN); character/monster names `17[441]` (ZH-CN) / `17[144]` (EN).
- **`archive_08` (`1 -> 1`, `/AE/50B70535...`, `8778 -> 9514` keys)**:
  - Format & `add_paths` invariants unchanged; `0` removed keys; `8` rebound keys (`7` are the renamed `archive_03` tables); `0` collisions on `0x4CF4`, `0x9BA0`, `0x9BA1`, `0x9BA2` or their `FF/FF...` paths; all 6 referenced vanilla keys (`0x8FD0`, `0x5DF8`, `0x56EB`, `0xC2DB`, `0x0BF9`, `0x702B`) unchanged.
