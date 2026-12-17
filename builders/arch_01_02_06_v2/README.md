# DLC2 (Steam v3.0.1.0) `v2.0.0-beta1` Modular `archive_01/02/06` Patch Bank

Modular patch bank conforming 1:1 to `DLC2_v301/manager_v2/composer/PATCH_FORMAT.md` v2.0.0 (`.n3lfmb` `N3LF` v1 with 24B header + 48B fixed record header, 64-entry 30B `dash_tracking.json`, and 9-base composable `combat_ops.json`), plus new `DashTracking` (`strong_heavy` / `low_all` / `vanilla_all`) and `HumanDown v4` alongside `v5` across all 45 combat human tables.

## Patch Bank Outputs (`patch_bank/` — `21` files, `18,242,403 B` total)

All 21 files passed deterministic double-build verification (`--check-repro`, `21/21` byte-identical) and are indexed in `arch_01_02_06_v2_manifest.json`:

- **`a01/` (17 files)**:
  - Weapon bases (`16` melee + Sheathed `01[521]`): `weapons_{a0_balanced,a0_full,a1_off,a1_balanced,a1_full}.n3lfmb`
  - Katana D12 `01[446]` overrides: `katana_d12_a1_{off,balanced,full}.n3lfmb`
  - PlayerCommon `01[307]`: `common307_{a1_y0,a0_y1,a1_y1}.n3lfmb`
  - Orthogonal feature packs: `yokai_84.n3lfmb` (`85` entries: `84` yokai/sub-actor + Mitori `302`), `human_v5.n3lfmb` (`39` human tables), `human_v4_delta.n3lfmb` (`5` kneeling-boss overrides `{67, 77, 106, 214, 249}`), `splitstaff_append.n3lfmb` (`APPEND 01[570]`)
  - Composable JSON tables: `dash_tracking.json` (`27,910 B`, 64 entries × 30B `5x<hhh>` at `sec1+0x130`), `combat_ops.json` (`6,564,245 B`, 9 bases × 4 disjoint combat bits)
- **`a02/` (3 files)**: `katana_d12.n3lfmb` (`02[810]`), `yokai_suite.n3lfmb` (`02[1029, 1071]`), `splitstaff_append.n3lfmb` (`APPEND 02[1312]`)
- **`a06/` (1 file)**: `splitstaff_append.n3lfmb` (`APPEND 06[55]`, `idle09` curve `2000` fixed)

## Key Features Added in `v2.0.0-beta1`

1. **`DashTracking` (`strong_heavy` NEW DEFAULT, per `#65`)**:
   - Classifies all 64 melee dash attacks strictly from `0x0469`/`0x046A` dispatcher stance conditions (`0x02DA=High`, `0x02DB=Mid`, `0x02DC=Low`).
   - `strong_heavy`: preserves exact Steam v3.0.1.0 vanilla `sec1+0x130` (30B) on all **`24`** High/Mid Samurai Dash Strong + Ninja Dash Strong attacks, while keeping FullSkates low-tracking `[(3,0,4),(0,5,-1)]` glide on all **`40`** Dash Quick + Low Samurai Dash Strong attacks.
   - `low_all`: FullSkates low-tracking on all 64 dash attacks (`split09` parity).
   - `vanilla_all`: exact v3.0.1.0 vanilla `sec1+0x130` on all 64 dash attacks.
   - Explicitly verified Spear `01[411]` Flying Monkey (`飞猿`, `0xA6E1`) retains BOTH `0x6370` (forward-dodge after attack) AND all 15 custom ground slots (`0x636D` light->skill1, `0x05CF`, etc.; `16` dispatchers total).
2. **`HumanDown v4` alongside `v5` across ALL 45 Combat Human Tables**:
   - Both `v5` and `v4` use collision-free `0x5300..0x53FF`, cover all 45 human tables (`35` shifted `ACT35` + `10` new DLC2 humans; `0` of the 10 DLC2 tables use kneeling `mot=30100/30101`), clear 7-level `b7=5` & `EA7`/`EA5` super-armor, preserve all 6 DLC2 `C1BC1`/`C1BC2` grapples, and keep Player/Yokai 100% vanilla-immune on `[332]`.
   - `v4` differs from `v5` strictly on the 5 kneeling story bosses `{67 Red Woman, 77 Okita Soji, 106 Hiruko, 214 Takeda Shingen, 249 Yamagata Masakage}`, preserving native `mot=30100/30101` & kneeling stand-up exits (`0x4E3C/4E36/4E35/4E3E`) while keeping standing pull-ups & 7-level super-armor clearing.

## Rebuild & Offline Verification Commands

```powershell
& 'python' 'DLC2_v301\build\arch_01_02_06_v2\build_patch_bank_v2.py' --check-repro
& 'python' 'DLC2_v301\build\arch_01_02_06_v2\verify_patch_bank_v2.py'
& 'python' 'tools\harness\run_checks.py'
```

## Verification Status

- **Offline / Static / Matrix / FSM Simulation**: **PASS** (`verification_report.json`, `humandown_v301_v2_report.json`):
  - `21/21` patch bank files verified (`N3LF` v1 24B/48B headers + zlib + 32B raw SHA-256 + JSON schemas).
  - **Exhaustive matrix**: **`3,920`** `WeaponAction01` tables validated against `PATCH_FORMAT.md` §3.4 safety gate (`0` parse errors, `0` `u16` overflows, `0` `sec2` contact OOB; Katana D12 max `u0e = 62,870`, margin `2,664` below `65,534`; Axe max `u0e = 63,165`).
  - **Full `split09` (`low_all`) reconstruction parity vs verified Phase 1 `#43`**: `archive_02`, `load_inf_02`, `lfm_order_02`, `archive_06`, `load_inf_06`, `lfm_order_06`, `lfm_order_01` 100% SHA-256 bit-identical; `570/571` `archive_01` entries 100% byte-identical + Katana `01[446]` 100% semantically isomorphic.
  - `Wave11_next/D8_hits/check_contacts.py` (`446, 570, 455, 266, 307, 302`): ALL PASS (`0` OOB).
  - `tools/research/check_martial_art.py`: Katana `01[446]` `0xF181`/`0xF182` **`37/37` `本项相符` (`0` pending)** across all 6 `katana_d12_a1_{off,balanced,full}` × `combat_4_bits={0000,1111}` combos + Splitstaff `01[570]` `--trace` PASS.
  - `verify_humandown_v301_v2.py`: HumanDown `v5` (**`11,705` passed / `0` failed**) & `v4` (**`11,694` passed / `0` failed**) across `45/45` human tables.
  - `tools/harness/run_checks.py`: `ALL CHECKS PASSED`.
- **Live-Game Testing**: **NOT RUN** (offline build & verification only).
