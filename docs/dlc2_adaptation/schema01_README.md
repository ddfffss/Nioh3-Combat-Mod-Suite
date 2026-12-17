# DLC2 (Steam v3.0.1.0) Audit: `archive_01`, `archive_02`, `archive_06`, `package/root.rdb` & `mods/`

Offline, strictly read-only binary comparison of **Steam v2.02.0 vanilla** and **`split09`** against **Steam v3.0.1.0 (DLC2) vanilla**.

- Reproducible generator: [`build_schema01_report.py`](build_schema01_report.py)
- Full machine-readable report: [`v301_01_02_06_rdb_report.json`](v301_01_02_06_rdb_report.json)

## 1. Verified Clean Baselines (SHA-256)

| File | v2.02.0 Vanilla Source | v2.02 SHA-256 (prefix) | v3.0.1.0 Live Vanilla SHA-256 (prefix) |
|---|---|---|---|
| `archive_01.bin` | `archive_backup_v2.02_vanilla/archive_01.bin` (`8,888,320 B`) | `8ead1b4f3edf` | `ef122fe8cb73` (`9,846,784 B`) |
| `archive_02.bin` | `Joint_CombatFeel_v202/backup-pre-wave6-.../archive_02.bin` (`264,871,936 B`) | `77d43e7df929` | `e77b787c52c7` (`266,989,568 B`) |
| `archive_06.bin` | `Wave11_next/.../backup-D12/archive/archive_06.bin` (`14,045,184 B`) | `79d9056a46bb` | `5c4ccde869fa` (`15,892,480 B`) |
| `package/root.rdb` | `Wave11_next/D/backup-pre-D-.../package/root.rdb` (`22,155,124 B`) | `1ef21981c304` | `3e9d3d30752b` (`24,136,152 B`) |
| `0x2082AD97` | `Nioh3DragonBladePoC/.../runtime008-binding/0x2082AD97.kidsobjdb` (`9,325,872 B`, `4,274 objs`) | `59feefc0e7df` | `f608017f4005` (`9,861,528 B`, `4,640 objs`) |

## 2. Executive Summary — Critical Findings for Phase 1

1. **P0 BLOCKER — Katana `01[404 -> 446]` `u16` `sum_list1` (`sec0+0x0E`) OVERFLOW**:
   - v2.02 vanilla Katana `u0e = 50,178`; `split09` (`ActiveSlots + DashSkates + CombatFeel + Iai01 + Katana D12`) adds `+14,394` -> `64,572`.
   - v3.0.1.0 vanilla Katana `01[446]` adds `+11` DLC2 states & `+274` rules -> `u0e = 51,364` (`+1,186`).
   - Naive replay: **`51,364 + 14,394 = 65,758 > 65,534` (OVERFLOW by `+224`!)** — exceeds `uint16` ceiling and will corrupt `sec0+0x0E`. Phase 1 MUST reclaim `>= 224` `list1` entries on Katana (e.g., trim redundant outgoing transitions on D12 states or prune ActiveSlots rules). All other 15 weapons remain safe (tightest remaining: Axe `308->338` projected `63,169`, margin `+2,365`).
2. **P0 BLOCKER — Outdated Loose `mods/` Overrides (4 files)**:
   - `mods/DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb` (`9,336,356 B`, `4,280` objs) vs v3.0.1.0 `root.rdb` (`9,861,528 B`, `4,640` objs): **OUTDATED — missing `366` new DLC2 objects and `+266` new motion entries across `63` modified banks** (including `+96` in `0x473B0BBE`, `+15` in `0x725A2849`, `+6` in `0xE52BF531`).
   - `mods/DragonBlade independent model bindings (research)/0xb290631c.kidsobjdb` (`5,747,116 B`, `68,440` objs) vs v3.0.1.0 `root.rdb` (`6,336,320 B`, `76,212` objs): **OUTDATED — missing `7,794` new DLC2 objects and `1,172` modified common objects**.
   - `mods/ModSuite_KiPulseSound/0x8627BCDF.srsa` (`37,647,440 -> 40,098,752 B`) and `0xDD2102E6.srsa` (`47,397,776 -> 47,753,904 B`): **OUTDATED** — vanilla sound banks grew in v3.0.1.0.
3. **P0 COLLISION — `ACT35` HumanDown v5 + DLC2 Major Human Boss `01[380]` (约瑟夫 / Joseph)**:
   - `31/35` existing `ACT35` tables changed in v3.0.1.0; **`13/35` collide** with `HumanDown v5`'s sequential `0x4Exx`/`0x4Fxx`/`0x102D` state codes (`19, 51, 70, 72, 78, 97, 122, 224, 281, 315, 334, 448, 491`).
   - **Major DLC2 collision**: New DLC2 Human Boss `01[380]` (**约瑟夫 / Joseph**, `sec1=991, sec2=1001, sec3=10832`) uses `377` vanilla state codes spanning `0x5000..0x518F` — colliding **32/32** with `0x5000..0x501F` pull-ups and **38/38** with `[302 -> 332]` Universal Human Layer `0x5100..0x5125`!
   - **10 new DLC2 combat human tables** (`race == 0`, `sec2 > 0`) need `ACT35` coverage; `01[380]` (约瑟夫) has `b7=5` super-armor on `0x102D` and `01[564]` (天草四郎) has `b7=5` super-armor on both `0x102D` and `0x0473`.
   - Verified collision-free 256-code blocks across all `35` shifted `ACT35` + `10` new DLC2 human tables: **`0x5300..0x53FF`**, `0x5600..0x56FF`, `0x5700..0x57FF`, `0x5800..0x58FF`.
4. **P1 INDEX DRIFT — Player Weapons & CombatFeel**:
   - All `427` 16-section `archive_01` tables in v3.0.1.0 parse with **0 errors** and **100% identical section strides** (`336 / 192 / 128`, plus `sec4..15` unchanged).
   - All 16 player weapons + `472` Sheathed gained DLC2 states/arts (`0` missing dispatchers, `0` custom state code collisions in `0x6500..0x72FF`), **but** dispatcher `action_idx` shifted on `15/16` weapons and vanilla `list1` lengths changed on `16/16` weapons.
   - `CombatFeel`: `combo_sources.json` (`23` rows) has `0` missing codes / `0` shifted state indices, **4 rule SHA mismatches** (`w02 0x624A` rules `3446/3448`, `w05 0x61CD` rules `852/854`); `stance_sources.json` (`366` rows) has `0` missing codes / `0` motion changes, **75 shifted state indices**; Katana Iai01 `S[599] (0x638B)` shifted to `S[604]`; Axe Recoil2 `S[171]/S[188]` unshifted.

## 3. LFMO Mapping Summary (`archive_01`, `archive_02`, `archive_06`)

All 3 archives have **ZERO removed entries**; every v2.02 path maps 1:1 to a v3.0.1.0 index and 100% map to `archive_08[0]` keys.

| Archive | v2.02 | v3.0.1.0 | Added | Removed | Shifted | Common Changed | Split09 Append Target |
|---|---:|---:|---:|---:|---:|---:|---|
| `archive_01` | 517 | 570 | +53 | 0 | 507 | 130 / 517 | `517 -> 570` (Samurai Splitstaff) |
| `archive_02` | 1,243 | 1,312 | +69 | 0 | 1,227 | 48 / 1,243 | `1243 -> 1312` (Samurai Splitstaff TMG) |
| `archive_06` | 51 | 55 | +4 | 0 | 31 | 2 / 51 | `51 -> 55` (Samurai Splitstaff G2A_PACK) |

## 4. `archive_01` Detailed Tables

### 4.1 Player Weapons, Common & Staff Donors (`16` melee + `472` + `171`)

| wid | Table | v2.02 -> v3.0.1.0 | `sec1` | `sec2` | `sec3` | v3.0.1.0 `u0e` | Proj `u0e` (`+s09`) | Margin to 65,534 | DLC2 `+sk` | Collisions |
|---:|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| 0 | Katana | `404 -> 446` | `725->736 (+11)` | `538->556 (+18)` | `9437->9711 (+274)` | 51,364 | **65,758** (`+14,394`) | **-224 OVERFLOW** | +6 | 0 |
| 1 | NinjaSword | `400 -> 441` | `364->368 (+4)` | `324->331 (+7)` | `4462->4547 (+85)` | 22,116 | 22,747 (`+631`) | +42,787 | +3 | 0 |
| 2 | DualSwords | `91 -> 99` | `707->716 (+9)` | `915->956 (+41)` | `9330->9537 (+207)` | 49,439 | 50,840 (`+1,401`) | +14,694 | +4 | 0 |
| 3 | DualNinjaSwords | `117 -> 126` | `383->392 (+9)` | `406->417 (+11)` | `4414->4538 (+124)` | 23,628 | 24,315 (`+687`) | +41,219 | +4 | 0 |
| 4 | Spear | `371 -> 411` | `691->718 (+27)` | `759->791 (+32)` | `9113->9625 (+512)` | 54,338 | 55,839 (`+1,501`) | +9,695 | +4 | 0 |
| 5 | Axe | `308 -> 338` | `788->805 (+17)` | `916->944 (+28)` | `9135->9343 (+208)` | 61,619 | 63,169 (`+1,550`) | +2,365 | +5 | 0 |
| 6 | Kusarigama | `193 -> 209` | `399->409 (+10)` | `824->935 (+111)` | `4431->4561 (+130)` | 23,546 | 24,399 (`+853`) | +41,135 | +3 | 0 |
| 7 | Odachi | `178 -> 193` | `735->742 (+7)` | `633->648 (+15)` | `9334->9502 (+168)` | 50,654 | 52,342 (`+1,688`) | +13,192 | +4 | 0 |
| 8 | Tonfa | `321 -> 352` | `419->428 (+9)` | `494->515 (+21)` | `4572->4713 (+141)` | 26,397 | 27,209 (`+812`) | +38,325 | +3 | 0 |
| 9 | Hatchets | `135 -> 146` | `462->475 (+13)` | `449->452 (+3)` | `4727->4857 (+130)` | 28,811 | 29,789 (`+978`) | +35,745 | +3 | 0 |
| 10 | Switchglaive | `261 -> 283` | `883->894 (+11)` | `1125->1168 (+43)` | `11476->11657 (+181)` | 55,673 | 57,464 (`+1,791`) | +8,070 | +4 | 0 |
| 11 | Splitstaff (Nin) | `412 -> 455` | `398->412 (+14)` | `1671->1770 (+99)` | `4458->4602 (+144)` | 25,297 | 26,268 (`+971`) | +39,266 | +3 | 0 |
| 12 | Fists | `505 -> 556` | `689->709 (+20)` | `594->618 (+24)` | `10120->10639 (+519)` | 51,787 | 53,461 (`+1,674`) | +12,073 | +8 | 0 |
| 13 | Talons | `377 -> 417` | `410->416 (+6)` | `518->530 (+12)` | `4627->4861 (+234)` | 25,717 | 26,705 (`+988`) | +38,829 | +8 | 0 |
| 14 | HokoShield_Sam | `246 -> 266` | `709->739 (+30)` | `688->736 (+48)` | `8972->9329 (+357)` | 51,642 | 53,077 (`+1,435`) | +12,457 | +4 | 0 |
| 15 | HokoShield_Nin | `74 -> 80` | `437->460 (+23)` | `381->424 (+43)` | `5552->5770 (+218)` | 28,458 | 29,319 (`+861`) | +36,215 | +3 | 0 |
| -1 | SheathedCommon | `472 -> 521` | `235->240 (+5)` | `84->84 (+0)` | `3491->3555 (+64)` | 14,030 | 14,456 (`+426`) | +51,078 | 0 | 0 |
| -2 | NpcStaffDonor | `171 -> 184` | `494->494 (+0)` | `1557->1557 (+0)` | `5714->5714 (+0)` | 20,715 | — | +44,819 | 0 | **BYTE-IDENTICAL** |

### 4.2 Mitori, BurstCounter & Yokai Tables

- **Mitori `278 -> 302`**: **BYTE-IDENTICAL** (`31 / 7 / 26`), zero collisions with `0x518A`, `0x518B`.
- **Player Common / BurstCounter `282 -> 307`**: `sec1 787->812 (+25)`, `sec2 117->117 (BYTE-IDENTICAL)`, `sec3 4324->4395 (+71)`. Zero collisions with `0x2980..0x2989` or motions `70800`, `99700`, `8140`, `8144`, `25021` (`70000` remains native on `0x28EC`/`0x28C9`). Templates `0x28CE` (`755->762`), `0x28CF` (`756->763`), `0x28FD` (`602->609`) have **byte-identical `sec1` records**.
- **Top-10 + 3 Yokai (`515->568`, `88->94`, `126->137`, `374->414`, `291->321`, `357->395`, `514->567`, `114->123`, `499->550`, `354->392`, `479->529`, `26->27`, `153->164`)**: **ALL 13/13 BYTE-IDENTICAL** to v2.02 vanilla!
- **Other 71 `split09` YokaiMorphRevival tables**: **70/71 BYTE-IDENTICAL**; only `416 -> 460` had minor `sec1`/`sec5` edits (`sec1=19, sec2=4, sec3=16` unchanged).

### 4.3 `+53` Newly Added `archive_01` Entries (100% Matched via `CharaParam` `03[1155]`)

- **10 DLC2 Combat Human NPC / Boss tables** (`race == 0`, `sec2 > 0`, `0x090 == 4`) — **candidates for `ACT35` (HumanDown v5) expansion**:
  - `01[131]` **立花宗茂 (Tachibana Muneshige)** (`sec1=141, sec2=63, sec3=783`)
  - `01[183]` **立花宗茂 (Tachibana Muneshige)** NPC variant (`sec1=152, sec2=6, sec3=344`)
  - `01[187]` **下针金作 (Sagebari Kinsaku)** (`sec1=158, sec2=1, sec3=350`)
  - `01[305]` **深谋远虑的碧翠丝 (Beatrice the Prudent)** (`sec1=57, sec2=13, sec3=246`)
  - `01[366]` **炼金兵 (Alchemist Soldier)** (`sec1=433, sec2=289, sec3=3192`, has `0x0473`/`0x03F7`)
  - `01[380]` **约瑟夫 (Joseph)** (`sec1=991, sec2=1001, sec3=10832`, has `0x102D` w/ **`b7=5` super-armor**, `0x0473`, `0x03F7`; **`0x5000..0x518F` collision!**)
  - `01[443]` **诡计多端的伊格纳西奥 (Ignacio the Schemer)** (`sec1=160, sec2=15, sec3=330`)
  - `01[449]` **天草四郎 (Amakusa Shiro)** NPC variant (`sec1=173, sec2=25, sec3=415`)
  - `01[466]` **约瑟夫 (Joseph)** NPC variant (`sec1=156, sec2=1, sec3=351`)
  - `01[564]` **天草四郎 (Amakusa Shiro)** (`sec1=358, sec2=166, sec3=2200`, has `0x102D` & `0x0473` w/ **`b7=5` super-armor**, `0x03F7`)
- **25 DLC2 Yokai** (`race == 1`), **12 DLC2 Soul Core / Summon** (`race == 6`), **5 DLC2 Spirit / Companion** (`race == 2`), **1 DLC2 Other** (`race == 4`, `01[527]`), **0 new player weapons**.
- Human Common **`302 -> 332`**: `+34` states (`sec1 767->801`, `sec3 4719->4837`), `0x0FA0` `367->376`, `0x102D` `302->303`, zero local codes in `0x5000..0x518F`. Global `sec5` table **`347 -> 384`**: `131,040 B` (`630` records), modified vs v2.02.

## 5. `archive_02` (TMG) & `archive_06` (Weapon Curves)

### `archive_02` (`1,243 -> 1,312`, all `384` `TMG_PACK` entries valid, `0` format errors)

| Role | v2.02 -> v3.0.1.0 | Status | Rows | `split09` Notes |
|---|---|---|---|---|
| Katana D12 | `764 -> 810` | DIFF (`+15`, `7` chg) | `434 -> 449` | `0` collisions with `99680..99688` |
| Player Common / BurstCounter | `971 -> 1029` | DIFF (`+51`, `9` chg) | `1569 -> 1620` | `max=99601`, `70000==70800`, `99700` free |
| Mitori / Oh | `1013 -> 1071` | **BYTE-IDENTICAL** | `11 -> 11` | `8,480 B`, 23 VFX ID edits apply cleanly |
| NPC Staff (`171`) TMG | `1083 -> 1147` | **BYTE-IDENTICAL** | `236 -> 236` | `448,384 B` |
| Ninja Splitstaff (`412`) TMG | `670 -> 708` | DIFF (`+6`, `3` chg) | `258 -> 264` | Re-extract donor if importing DLC2 staff moves |
| Samurai Splitstaff TMG (append) | `1243 -> 1312` | APPEND | `270` | `/FF/FFBFAEC1...` sorts last |

### `archive_06` (`51 -> 55`, all `41` `G2A_PACK` + `14` `CPSM0000` valid, only `2/51` common entries changed)

- Changed common entries: `06[28 -> 29]` (`173 -> 189` clips) and **`06[47 -> 50]`** (Ninja Splitstaff: `132 -> 138` clips, `+6` clips `[5540, 5541, 5550, 95000, 95001, 95002]`).
- **`06[50 -> 54]`** (NPC Staff `171` donor): **BYTE-IDENTICAL** (`372` clips).
- **`split09` `idle09` scaling curve `2000` / `92000`**: Both `clip 2000` (`4,384 B`, 80f, 32 bones, SHA `3a693563...`) and `clip 92000` (`4,384 B`, 1000f, 32 bones, SHA `2d7b03aa...`) are **100% byte-identical** in v3.0.1.0; applying `idle09`'s 32-byte copies at `+1568` & `+2720` from `06[50][92000]` onto `06[54][2000]` reproduces `split09` `06[51][2000]` **byte-for-byte**.
- `+4` new `archive_06` entries: `06[20]` (`1` clip `[1060]`), `06[33]` (`1` clip `[1070]`), `06[43]` (`3` clips `[7160..7162]`), `06[53]` (`6` clips `[0..6920]`). Samurai Splitstaff appends at **`06[55]`**.

## 6. `package/root.rdb` & Live `mods/` Conflict Audit

- **RDB format**: `_DRK0000` 32-byte header is **100% identical** (`241,590 -> 262,552` entries, `+21,393 / -431`, `1,390` size changes).
- **`root.rdx`**: Clean v3.0.1.0 `root.rdx` on disk (`1,264 B`, `158` streams `0..157`, SHA `09bb5b37...`) leaves custom stream **`158`** (`0xb41fdd87.fdata`) free.
- **Zero ID collisions**: All `15` `split09` custom RDB resource IDs (`0x2BAA612D`, `0x2C113092`, `0x3B75EF2B..0x40DB4C23`, `0x549FB951`, `0x5D1A12A7`, `0x9E1204EB`, `0xCB2AFDB4`) and all 4 `99700` derived IDs (`0x5BC7C0B0`, `0xB352028C`, `0x97FE10D5`, `0x2BAA612D`) have **0 collisions** across `root.rdb`, `system.rdb`, `0xD14D76EF`, `0x285CB0C3`, and `0x2082AD97`.
- **Key resource hashes**:
  - `0x2082AD97`: `4,274 -> 4,640` objects (`+366 / -0`), `9,325,872 -> 9,861,528 B`. Inside: `0x473B0BBE` `1,777 -> 1,873` (`+96`, strictly sorted `max=99601 < 99700`, sentinel `0xB8FA6841`, `70800` present), `0x725A2849` Katana `+15` (`441`), `0xE52BF531` Ninja Splitstaff `+6` (`224`), `0x0466983C` NPC Staff identical (`236`), `0xCC5B075F`/`0xB36CCFCB` absent (free).
  - `0xD14D76EF`: `93.7 MB -> 108.1 MB` (`267,798` objs, `+33,093` vs `split09`). `70800` chain (`0x2CFFAB58 -> 0x3D8E3F2D -> 0x14EF2B85`, events `[0x7C4C3884]`) intact.
  - `0x6D011726`: `2,138 -> 2,321` registry rows (`+183`), `82` objects. `CP_HUMAN_STAFF_S` / `0x3F434E90` / `0xCC5B075F` free; `CP_HUMAN_TASETSU` `437 -> 470`, `CP_HUMAN_TASETSU_NINJA` `438 -> 471`.
  - `0x97485E9B`: `6,173 -> 6,754` objects (`+589` vs `split09`).
  - `0x14EF2B85`: `6,304 B`, SHA `e09dce69...` — **BYTE-IDENTICAL** to v2.02 vanilla.
- **Live `mods/` loose files (`46` hex-named files audited)**:
  - **4 OUTDATED** (must remove/rebuild on v3.0.1.0): `0x2082ad97.kidsobjdb`, `0xb290631c.kidsobjdb`, `ModSuite_KiPulseSound/0x8627BCDF.srsa`, `ModSuite_KiPulseSound/0xDD2102E6.srsa`.
  - Remaining `42` files (`9` `Katana_D3/*.g1a` custom IDs, `3` `ModSuite_KiPulseVisual/*.g1e`, `22` `YokaiMorph_V4_N2Port/*`, `7` `kirin great sword/*`, `1` `DragonBlade host animation probe/0xe69c9eb4.g1a`) have unchanged vanilla sizes / zero ID collisions.
