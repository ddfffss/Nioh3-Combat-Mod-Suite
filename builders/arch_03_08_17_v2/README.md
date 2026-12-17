# DLC2 (Steam v3.0.1.0) `v2.0.0-beta1` Modular `archive_03` / `archive_08` / `archive_17` Patch Bank

Reproducible, LFMO-name-driven builder producing the `v2.0.0-beta1` modular `.n3lfmb` patch bank (`PATCH_FORMAT.md` v2.0.0), 4 real built `archive_03`/`08`/`17` extension fixtures (`00`, `01`, `10`, `11`), full in-game **English (`EN-US`) + Simplified Chinese (`ZH-CN`)** localization in `archive_17`, and `uss_v2_pairing.json` for `UnrestrictedSkillSlots.dll` dynamic 4-mode pairing.

## Build & Verify Commands

```powershell
# Deterministic rebuild (reads only pinned DLC2_v301/baseline/v301_vanilla/ + read-only templates)
& 'python' -B -I -X utf8 DLC2_v301/build/arch_03_08_17_v2/build_03_08_17_v2.py

# Independent offline verification suite (parses .n3lfmb from scratch, simulates all 10 valid combos, verifies EN+ZH)
& 'python' -B -I -X utf8 DLC2_v301/build/arch_03_08_17_v2/verify_03_08_17_v2.py
```

## Modular Patch Bank (`patch_bank/` — `14` `.n3lfmb` packs, `1,856,825 B` total)

Manifest: `patch_bank_manifest.json` (`B7169641C9E5F8B6C3EA4D1CC49E684298DDAE1BEC3CD97DDB1EBF2442A58463`).

| Pack (`patch_bank/<rel>`) | Size (B) | Entries | SHA-256 |
| --- | ---: | --- | --- |
| `a03/skill351_a1_k0_s0.n3lfmb` | `22,220` | `03[351]` (`1,191` rows, `112` stance unlocks) | `82F152EDE7EC32463C672775B5C5F78BBDB98A45A07027D8AEC44F3C44D9FA45` |
| `a03/skill351_a1_k1_s0.n3lfmb` | `22,275` | `03[351]` (`1,193` rows, `+0xF181/0xF182`) | `90FFF0DA040C4F1014ADD4D12879B304B26B24A94D708A38BE91D92C30D3C6BC` |
| `a03/skill351_a1_k0_s1.n3lfmb` | `22,567` | `03[351]` (`1,214` rows, `+23` Splitstaff fixed UIDs) | `2590CA4D1F7B3A91753A2CCBA5A6DBB68109FEE2AFF8276121CCBAD0CB69454B` |
| `a03/skill351_a1_k1_s1.n3lfmb` | `22,613` | `03[351]` (`1,216` rows, both) | `3D7DA5D568D9A2164E2E80D12902162A3E944F22EC242B3369D911C99CDE87B3` |
| `a03/textlinks1094_k1_s0.n3lfmb` | `26,229` | `03[1094]` (`1,193` rows) | `49C7745B4298CE1F8B92151987ED55690AB2ECC5A03FBED9623B819354B1EE98` |
| `a03/textlinks1094_k0_s1.n3lfmb` | `26,733` | `03[1094]` (`1,214` rows) | `8084ED7409FAF0F03C02FBA45D1E8DA02FC2ECCAF657D59C9B2D940B9089CA0F` |
| `a03/textlinks1094_k1_s1.n3lfmb` | `26,774` | `03[1094]` (`1,216` rows) | `AF7687D32566AAC051A7A39D91D838D303C86C336BD0C6229D7C6A59888C43C6` |
| `a03/charaparam1155_yokai.n3lfmb` | `69,040` | `03[1155]` (`yokai_suite` only: Ippon row `923`) | `8ED14E8EFE3E881B3F6A17D15355BC6E5AA1F6ABFAF0A128E213D6B9810EA640` |
| `a03/katana_d12_tree.n3lfmb` | `772` | `03[1191]` (`49` nodes, `x100` scaled) | `9F8A89378546376E984C2C8B549BCBF1460A40690700B7F08E4A8B21C4543754` |
| `a03/splitstaff_entries.n3lfmb` | `172,991` | `03[123,211,282,559,565,1178,1241,1293,1347]` + APPEND `03[1534]` (`comp=0`) | `63A03EC0D12100E5EEB287D0A8DE6E5BBF322A7D2B7D17A21DB9D154AFA965CD` |
| `a08/splitstaff.n3lfmb` | `416,612` | `08[0]` (`9,514 -> 9,518` keys) | `6F49C119EB9282D11C7926012E8A6F9733B3EB91AE3D4A4CED486EDD152469BA` |
| `a17/loc_k1_s0.n3lfmb` | `284,812` | `17[504, 757, 866, 882]` (ZH-CN + EN-US) | `C41288241E00E94D4DE6D029B63E2ADD11A4178F8419BBE62D50D39BCBD72B64` |
| `a17/loc_k0_s1.n3lfmb` | `304,565` | `17[25, 677, 866, 882]` (ZH-CN + EN-US) | `0AB008D4FBDE41E4D2BC2DDA7D68E494A886C8C15605F27DB9CF77B9A5C6A2E3` |
| `a17/loc_k1_s1.n3lfmb` | `438,622` | `17[25, 504, 677, 757, 866, 882]` (ZH-CN + EN-US) | `AEB47BC8AD0BFDE253C02AA4C2FF6FE78FFEEB95C93D7D3B8A7D7DC8FFDD0A85` |

## In-Game English (`EN-US`) Localization in `archive_17.bin`

Verified across all 23 locale slots in v3.0.1.0 `archive_17.bin` that Steam Nioh 3 populates **1 active English locale (`EN-US`)** (`17[677]` items, `17[757]` skills, `17[882]` UI; legacy `17[3]`/`17[730]`/`17[545]` EN-GB stubs lack Nioh 3 weapon categories and Senshin keys):
- **Items (`17[677]` EN / `17[25]` ZH)**: `0x01F9A531` = `"Mikoshi's Khakkhara (Samurai)"` / `"见越锡杖（武士）"` (mirrors vanilla `0x014A1660` `"Mikoshi's Khakkhara"`; lore key `0x01663193` already resolves natively in `17[677]`).
- **Skills (`17[757]` EN / `17[504]` ZH)**:
  - Katana D12: `0x02F9A540` `"Zantetsuken"`, `0x02F9A541` charge/release description, `0x02F9A542` `"Senshin"`, `0x02F9A543` Senshin I-III stance description.
  - Samurai Splitstaff (all 23 nodes `0xF17A..0xF1B5`): verified 23/23 already map to native vanilla 23-locale keys with official Nioh 3 English names & descriptions in `17[757]` (`Shapeshift Strike`, `Shin Crusher`, `Dragon Dance`, `Changing Ways`, `Unruly Revolution`, `Twin Phoenix`, `Roar Power`, `Law of Lethality`, `Law of Largesse`, etc.).
- **UI Labels & Senshin Hints (`17[882]` EN / `17[866]` ZH)**:
  - Senshin hints (`0x03FA4BD7`, `0x03E0C22A`, `0x03CDEB16`): `"Senshin I/II/III ^00~HEAVY_ATTACK~"` / `"专心一/二/三式 ^00~HEAVY_ATTACK~"`.
  - Splitstaff category (`0x03FC90B1`): `"SAMURAI SPLITSTAVES"` / `"武士机关棍"` (matches `17[882]` official ALL-CAPS plural convention: `SWORDS`, `SPLITSTAVES`, `NINJA SWORDS`, `HOKO & SHIELDS`).

## `uss_v2_pairing.json` & 4 Real Built Fixtures (`fixtures/`)

- `uss_v2_pairing.json` (`1,266,807 B`, SHA-256 `8D633A18CA0D107429E51E9E9585A1F9E1A819EFA139E1F763473806B19833E9`).
- **Fixed `uid0/uid1` policy** (Katana `20938..20939 / 45588..45589`, Splitstaff `20940..20962 / 45590..45612`, strictly sorted & disjoint from vanilla `uid0 <= 20937`, `uid1 20963..45587`): all 23 Splitstaff 196B rows (including all 15 `staff_ground` SHA-256 digests) are **100% byte-identical** across `10_staff_only` and `11_both`.
- Fixtures: `fixtures/{00_vanilla_active,01_katana_only,10_staff_only,11_both}/archive/{archive_03,load_inf_03,lfm_order_03,archive_08,load_inf_08,archive_17,load_inf_17}.bin`. `11_both` `03`/`08` is 100% byte-identical to Phase 1 verified `DLC2_v301/build/arch_03_08_17/archive/`.

## Verification Status

- **Offline verification (`verify_03_08_17_v2.py`)**: **PASS** (`verification_report_v2.json`).
  - Double-build determinism: `47/47` files 100% byte-identical across consecutive builds.
  - All `14/14` `.n3lfmb` packs strictly parsed (48B fixed record header + zlib + `raw_sha256` + exact EOF).
  - All `10/10` valid `(active_slots, yokai_suite, katana_d12, samurai_splitstaff)` composer combinations simulated with 0 collisions.
  - All `4/4` real fixtures verified 1:1 against `.n3lfmb`, all `16/17` weapon skill tree DAGs verified in BOTH ZH-CN & EN-US, Forge/Equip/Drop + 96 Soul Cores + `03[1178]` byte-identity vs `staff_category.inc` + `uss_v2_pairing.json` 1:1 SHA-256 all PASS.
  - `tools/harness/run_checks.py`: ALL CHECKS PASSED.
- **Live-game verification**: **NOT RUN** (offline verification only; deferred to post-integration playtest).
