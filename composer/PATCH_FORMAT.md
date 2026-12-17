# Nioh 3 v3.0.1.0 (DLC2) `v2.0.0-beta1` Patch Bank & Composer Contract (`PATCH_FORMAT.md`)

**Contract Version**: `2.0.0`
**Target Game Build**: Steam Nioh 3 `v3.0.1.0` (`Nioh3.exe` SHA-256: `C1FF753823564C55EFF9C5615737488EC62873B7BEEA64414E8E4A89508E2890`)
**Owner**: `@composer` (`DLC2_v301/manager_v2/composer/`)
**Consumers / Producers**: `@schema01`, `@schema03`, `@baseline`, `@gui_bilingual`, `@plugin_inv`, `@uss_port`

All binary integers in this specification are **little-endian**. All SHA-256 digests in JSON are **64-character uppercase hex** (Composer accepts case-insensitive hex on read and always emits uppercase hex).

---

## 1. `selection.json` Contract

```json
{
  "schema_version": "2.0.0",
  "language": "auto",
  "features": {
    "active_slots": true,
    "dash_skates_mode": "full",
    "dash_tracking_mode": "strong_heavy",
    "combat_iai01": true,
    "combat_recoil2": true,
    "combat_preinput": true,
    "combat_guard_dash": true,
    "ki_pulse_sound": true,
    "ki_pulse_visual": true,
    "human_down": "v5",
    "yokai_suite": true,
    "style_meter": true,
    "living99_observe": false,
    "katana_d12": false,
    "samurai_splitstaff": false
  }
}
```

### Validation & Semantics
- `schema_version`: MUST equal `"2.0.0"`.
- `language`: `"zh" | "en" | "auto"`.
- `features.active_slots`: `bool` (default `true`).
- `features.dash_skates_mode`: `"full" | "balanced" | "off"` (default `"full"`).
- `features.dash_tracking_mode`: `"strong_heavy" | "low_all" | "vanilla_all"` (default `"strong_heavy"`).
  - When `dash_skates_mode == "off"`, `dash_tracking_mode` is **not applied** (all 64 dash states stay 100% vanilla).
  - When `dash_skates_mode` is `"full"` or `"balanced"`, `dash_tracking_mode` patches `sec1+0x130` (18B) across all 64 melee dash attacks (`strong_heavy` restores vanilla `v3.0.1.0` tracking on High/Mid Samurai + Ninja dash strong while keeping `[3,0,4]+[0,5,-1]` low-tracking glide on all dash light + Low dash strong).
- `features.combat_iai01`: `bool` (default `true`).
- `features.combat_recoil2`: `bool` (default `true`).
- `features.combat_preinput`: `bool` (default `true`).
- `features.combat_guard_dash`: `bool` (default `true`).
- `features.ki_pulse_sound`: `bool` (default `true`).
- `features.ki_pulse_visual`: `bool` (default `true`).
- `features.human_down`: `"v5" | "v4" | "off"` (default `"v5"`).
- `features.yokai_suite`: `bool` (default `true`).
- `features.style_meter`: `bool` (default `true`).
- `features.living99_observe`: `bool` (default `false`).
- `features.katana_d12`: `bool` (default `false`, experimental save-write).
- `features.samurai_splitstaff`: `bool` (default `false`, experimental save-write).
- **Mandatory Dependency Rule**: If `katana_d12 == true` OR `samurai_splitstaff == true`, then `active_slots` MUST be `true` (Composer rejects with exit code `12` / `ERR_DEPENDENCY_VIOLATION`).

---

## 2. Modular Patch Bank Directory Layout (`bank/`)

```text
bank/
├── bank_manifest.json
├── a01/
│   ├── weapons_a0_balanced.n3lfmb      # 16 melee + 01[521] (active_slots=0, dash=balanced)
│   ├── weapons_a0_full.n3lfmb          # 16 melee + 01[521] (active_slots=0, dash=full)
│   ├── weapons_a1_off.n3lfmb           # 16 melee + 01[521] (active_slots=1, dash=off)
│   ├── weapons_a1_balanced.n3lfmb      # 16 melee + 01[521] (active_slots=1, dash=balanced)
│   ├── weapons_a1_full.n3lfmb          # 16 melee + 01[521] (active_slots=1, dash=full)
│   ├── katana_d12_a1_off.n3lfmb        # 01[446] Katana D12 override (active_slots=1, dash=off)
│   ├── katana_d12_a1_balanced.n3lfmb   # 01[446] Katana D12 override (active_slots=1, dash=balanced)
│   ├── katana_d12_a1_full.n3lfmb       # 01[446] Katana D12 override (active_slots=1, dash=full)
│   ├── common307_a1_y0.n3lfmb          # 01[307] (active_slots=1, yokai_suite=0)
│   ├── common307_a0_y1.n3lfmb          # 01[307] (active_slots=0, yokai_suite=1)
│   ├── common307_a1_y1.n3lfmb          # 01[307] (active_slots=1, yokai_suite=1)
│   ├── yokai_84.n3lfmb                 # 84 yokai/sub-actor + Mitori 01[302] (excludes 01[307])
│   ├── human_v5.n3lfmb                 # 39 human tables (HumanDown v5)
│   ├── human_v4_delta.n3lfmb           # 5 kneeling-boss overrides {67,77,106,214,249} applied on top of human_v5
│   ├── splitstaff_append.n3lfmb        # APPEND 01[570]
│   ├── dash_tracking.json              # 64-entry sec1+0x130 (30B = 5x<hhh>) tracking curve table
│   └── combat_ops.json                 # Composable 4-bit combat WeaponAction01 ops (keyed by base_id)
├── a02/
│   ├── katana_d12.n3lfmb               # 02[810]
│   ├── yokai_suite.n3lfmb              # 02[1029], 02[1071]
│   └── splitstaff_append.n3lfmb        # APPEND 02[1312]
├── a06/
│   └── splitstaff_append.n3lfmb        # APPEND 06[55]
├── a03/
│   ├── skill351_a1_k0_s0.n3lfmb        # 03[351] (1191 rows + 112 stance unlocks)
│   ├── skill351_a1_k1_s0.n3lfmb        # 03[351] (1193 rows + Katana D12)
│   ├── skill351_a1_k0_s1.n3lfmb        # 03[351] (1214 rows + Samurai Splitstaff)
│   ├── skill351_a1_k1_s1.n3lfmb        # 03[351] (1216 rows + both)
│   ├── textlinks1094_k1_s0.n3lfmb      # 03[1094] (Katana D12)
│   ├── textlinks1094_k0_s1.n3lfmb      # 03[1094] (Samurai Splitstaff)
│   ├── textlinks1094_k1_s1.n3lfmb      # 03[1094] (both)
│   ├── charaparam1155_yokai.n3lfmb     # 03[1155] (yokai_suite only: Ippon row 923)
│   ├── katana_d12_tree.n3lfmb          # 03[1191]
│   └── splitstaff_entries.n3lfmb       # 03[123,211,282,559,565,1178,1241,1293,1347] + APPEND 03[1534]
├── a08/
│   └── splitstaff.n3lfmb               # 08[0]
├── a17/
│   ├── loc_k1_s0.n3lfmb                # ZH-CN + EN archive_17 tables (Katana D12 only)
│   ├── loc_k0_s1.n3lfmb                # ZH-CN + EN archive_17 tables (Samurai Splitstaff only)
│   └── loc_k1_s1.n3lfmb                # ZH-CN + EN archive_17 tables (both)
├── pkg/
│   ├── assets_yokai.n3rdb              # 1 added asset: 0x2BAA612D (brute68.g1a)
│   ├── assets_katana_d12.n3rdb         # 14 added assets: 9 clips + 1 mesh + 4 FX
│   ├── kids_2082ad97_yokai.n3kids      # REPLACE 0x473B0BBE
│   ├── kids_2082ad97_katana.n3kids     # REPLACE 0x725A2849 + APPEND 0xDB107001..4
│   ├── kids_2082ad97_staff.n3kids      # APPEND 0xCC5B075F, 0xB36CCFCB
│   ├── kids_6d011726_staff.n3kids      # REPLACE 0x61AD16CF (CP_HUMAN_STAFF_S)
│   ├── kids_97485e9b_katana.n3kids     # INSERT_SORTED 4 D12 FX scene rows
│   ├── kids_d14d76ef_katana.n3kids     # APPEND 50 D12 objects
│   ├── kids_d14d76ef_staff.n3kids      # APPEND 41 staff objects (with 0xC607F75E fix)
│   ├── kids_d14d76ef_yokai.n3kids      # APPEND 2 brute 99700 objects
│   ├── kids_b290631c_katana.n3kids     # APPEND 14 DragonBlade loose model bindings
│   ├── kipulse_audio.json              # In-place .srsa recipe (0x8627BCDF, 0xDD2102E6)
│   └── kipulse_visual.json             # In-place .g1e recipe (3 KiPulse VFX files)
├── mods/
│   ├── Katana_D3/                      # 9 .g1a files (when katana_d12 == true)
│   └── YokaiMorph_V4_N2Port/           # 22 files (when yokai_suite == true; NEVER 0x14EF2B85.g1a!)
└── plugins/
    ├── UnrestrictedSkillSlots.dll
    ├── UnrestrictedSkillSlots.default.ini  # Seed INI copied ONLY if user has no UnrestrictedSkillSlots.ini
    ├── YokaiMorphRevival.dll
    ├── YokaiMorphRevival_soul_cores_84.json
    ├── YokaiMorphRevival.default.ini       # Seed INI copied ONLY if user has no YokaiMorphRevival.ini
    ├── YokaiMorphRevival_assets/           # 352 PNGs + manifest.json (installed alongside YokaiMorphRevival.dll)
    └── SenshinGP.dll
```

### `bank_manifest.json` Schema
```json
{
  "schema_version": "2.0.0",
  "target_game_version": "3.0.1.0",
  "nioh3_exe": {
    "size_bytes": 81244128,
    "sha256": "C1FF753823564C55EFF9C5615737488EC62873B7BEEA64414E8E4A89508E2890"
  },
  "vanilla_files": [
    {
      "rel_path": "archive/archive_01.bin",
      "size_bytes": 9846784,
      "sha256": "EF122FE8CB73C3ECB6D4FF569935D5DBCAF2C464C13457C5C0F09C5922E61880"
    }
    /* all 20 clean v3.0.1.0 vanilla files from DLC2_v301/baseline/v301_manifest.json */
  ],
  "packs": {
    "a01/weapons_a1_full.n3lfmb": { "size_bytes": 123456, "sha256": "..." }
    /* every file under bank/ except bank_manifest.json itself, using forward-slash relative paths */
  },
  "managed_mods": {
    "Katana_D3": [
      { "file": "0x3b75ef2b.g1a", "size_bytes": 12345, "sha256": "..." }
    ],
    "YokaiMorph_V4_N2Port": [
      { "file": "...", "size_bytes": 12345, "sha256": "..." }
    ]
  },
  "plugins": {
    "UnrestrictedSkillSlots.dll": { "size_bytes": 0, "sha256": "..." },
    "UnrestrictedSkillSlots.default.ini": { "size_bytes": 0, "sha256": "..." },
    "YokaiMorphRevival.dll": { "size_bytes": 0, "sha256": "..." },
    "YokaiMorphRevival_soul_cores_84.json": { "size_bytes": 62260, "sha256": "..." },
    "YokaiMorphRevival.default.ini": { "size_bytes": 0, "sha256": "..." },
    "SenshinGP.dll": { "size_bytes": 0, "sha256": "..." }
  },
  "plugin_asset_dirs": {
    "YokaiMorphRevival_assets": [
      { "file": "manifest.json", "size_bytes": 0, "sha256": "..." }
      /* all files inside bank/plugins/YokaiMorphRevival_assets/ */
    ]
  }
}
```
- Before reading any pack, plugin, or static mod file from `bank/`, Composer verifies its exact `size_bytes` and `sha256` against `bank_manifest.json`.
- Composer rejects `mods/YokaiMorph_V4_N2Port/0x14EF2B85.g1a` unconditionally (hard-coded safety ban).

---

## 3. Binary Format Specifications

### 3.1 LFMB Entry-Patch Pack (`.n3lfmb` — Magic `"N3LF"`, Version `1`)
Compact container bundling replacement or appended entries for one `archive_XX.bin`.

**Header (24 bytes):**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `char[4]` | `magic` | `"N3LF"` |
| `0x04` | `uint32` | `version` | `1` |
| `0x08` | `uint32` | `archive_vol` | `1`, `2`, `3`, `6`, `8`, or `17` |
| `0x0C` | `uint32` | `record_count` | Number of records following |
| `0x10` | `uint32` | `flags` | `0` (reserved) |
| `0x14` | `uint32` | `reserved` | `0` |

**Per-Record Layout (48 bytes / `0x30` fixed + variable path + variable payload):**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `uint32` | `entry_index` | Existing `0..base_count-1` (`op=0`) or `base_count+k` (`op=1`) |
| `0x04` | `uint8` | `op` | `0 = REPLACE_EXISTING`, `1 = APPEND_NEW` |
| `0x05` | `uint8` | `target_is_compressed` | `0` (raw), `1` (chunked zlib), or `0xFF` (inherit from vanilla entry; `op=0` only) |
| `0x06` | `uint16` | `lfmo_path_len` | Byte length of ASCII LFMO path without leading `/` and without NUL (`0` for `op=0`, `>0` for `op=1`) |
| `0x08` | `uint32` | `raw_size` | Uncompressed payload byte length |
| `0x0C` | `uint32` | `zlib_size` | Byte length of RFC 1950 zlib stream (`zlib.compress(raw, 9)`). If `0` and `raw_size > 0`, raw uncompressed bytes follow directly. |
| `0x10` | `uint8[32]` | `raw_sha256` | Raw 32-byte SHA-256 of uncompressed payload (verified after inflate) |
| `0x30` | `char[lfmo_path_len]` | `lfmo_path` | ASCII path without leading `/` (e.g. `FF/FFDDB8...`) |
| `0x30+L` | `uint8[payload_len]` | `payload` | `zlib_size` bytes if `zlib_size > 0`, else `raw_size` bytes |

**Composer LFMB Rebuild Behavior:**
- Untouched vanilla entries copy their exact compressed slices verbatim from clean vanilla `archive_XX.bin` (bit-identical preservation!).
- Replaced/appended entries with `is_compressed == 1` are chunked at `0x4000` (16,384B) uncompressed chunks, each chunk prefixed with `<uint32>((0x8000 | zlen) if zlen < clen else clen)` and zero-padded to `0x10`-byte alignment.
- All entry offsets and `total_size` are aligned to `0x1000` (4,096B).
- Deterministically regenerates `load_inf_XX.bin` (`<uint32> count` + `count * <uint32, uint32, uint32>(idx, uncomp_size, is_compressed)`).
- If any `op == 1` entries are appended, updates `lfm_order_XX.bin` (`LFMO`) using the exact verified insertion logic (shifting header offsets `+20,+24,+36` and file table string offsets by `+12 * appended_count`, appending `<III>(0, idx, str_off)` and `'/' + lfmo_path + '\0'`, asserting strict lexical sort after existing max path). If no entries are appended, restores exact vanilla `lfm_order_XX.bin`.

---

### 3.2 `a01/dash_tracking.json` (64-Entry `sec1+0x130` Tracking Table)
```json
{
  "schema_version": "2.0.0",
  "offset_in_sec1": 304,
  "patch_size": 30,
  "entries": [
    {
      "entry_idx": 446,
      "weapon_id": 0,
      "state_idx": 123,
      "action_code": "0x61D4",
      "stance": "high",
      "attack_kind": "dash_strong",
      "strong_heavy": "60-HEX-CHARS-30-BYTES",
      "low_all":      "60-HEX-CHARS-30-BYTES",
      "vanilla_all":  "60-HEX-CHARS-30-BYTES"
    }
  ]
}
```
- Applied in-memory on decompressed `archive_01` entries **after** weapon bases and `combat_ops`, **only** when `dash_skates_mode != "off"`.
- `offset_in_sec1` MUST be `304` (`0x130`); `patch_size` is read from header (`30` = all 5 `<hhh>` slots `0x130..0x14D`, or `18` = first 3 `<hhh>` slots; Composer validates `patch_size` in `{18, 30}` and `offset_in_sec1 + patch_size <= 336`).
- Safety checks before writing: `state_idx < n_sec1` AND `u16(sec1[state_idx] + 0x0C) == action_code` AND hex decodes to exact `patch_size` bytes.
- Writes `patch_size` bytes at `sec1[state_idx] + offset_in_sec1`.

---

### 3.3 `a01/combat_ops.json` (Composable 4-Bit `WeaponAction01` Ops — Zero Pattern Matching!)
Applied in-memory on decompressed `archive_01` weapon entries **after** selecting the weapon base (and optional Katana D12 `01[446]` override), in canonical order:
1. `combat_iai01` (if `true`)
2. `combat_recoil2` (if `true`)
3. `combat_preinput` (if `true`)
4. `combat_guard_dash` (if `true`)

Keyed by `base_id` so Composer executes exact, unambiguous index/value operations with zero pattern matching:
- Weapon base IDs for entries `!= 446` (and `446` when `katana_d12 == false`):
  `"a0_off"`, `"a0_balanced"`, `"a0_full"`, `"a1_off"`, `"a1_balanced"`, `"a1_full"`.
- Weapon base IDs for `01[446]` when `katana_d12 == true`:
  `"katana_d12_a1_off"`, `"katana_d12_a1_balanced"`, `"katana_d12_a1_full"`.

```json
{
  "schema_version": "2.0.0",
  "bases": {
    "a1_full": {
      "combat_iai01": [
        {
          "entry_idx": 446,
          "preserve_state_blen": true,
          "append_sec3": [
            "256-HEX-CHARS-128B-RULE-0",
            "256-HEX-CHARS-128B-RULE-1"
          ],
          "ops": [
            {
              "op": "append_sec1_state",
              "action_code": "0x660A",
              "raw_336_hex": "672-HEX-CHARS-336B",
              "lists": [[], [10, 11, -1, -2], [], [], [], [], [], []]
            },
            {
              "op": "list1_replace",
              "state_idx": 42,
              "action_code": "0x638B",
              "old_rule": 1234,
              "new_rule": -1
            }
          ]
        }
      ],
      "combat_recoil2": [ ... ],
      "combat_preinput": [ ... ],
      "combat_guard_dash": [ ... ]
    }
  }
}
```

#### Local Rule Reference Encoding (Collision-Free Across All 16 Combinations!)
Inside any `entry_ops` block (`append_sec3` + `ops`):
- Before running `ops`, Composer records `base_n3 = sec3.size()` and appends all `append_sec3` 128-byte rules (giving them runtime indices `base_n3 + 0, base_n3 + 1, ...`).
- Any rule ID integer `r` inside `ops` is resolved as:
  - **`r >= 0`**: existing base `sec3` rule index `r` (must be `< base_n3`).
  - **`r < 0`**: newly appended local rule `base_n3 + (-r - 1)` (i.e. `-1` -> `append_sec3[0]`, `-2` -> `append_sec3[1]`, etc.!).
- Because all 4 combat features are disjoint on base anchor rules and allocate fresh `sec3` indices via `base_n3 + local_idx`, ANY of the 16 (`2^4`) subsets of `(combat_iai01, combat_recoil2, combat_preinput, combat_guard_dash)` composes cleanly with zero index collisions!

#### Supported Op Primitives (6 exact primitives)
Every state-targeting op includes BOTH `state_idx` (uint32) AND `action_code` (`"0x...."`); Composer asserts `state_idx < n_sec1 && u16(sec1[state_idx]+0x0C) == action_code` before applying!
1. **`append_sec1_state`**:
   - `{ "op": "append_sec1_state", "action_code": "0x660A", "raw_336_hex": "<672 hex>", "lists": [l0, l1, l2, l3, l4, l5, l6, l7] }` (or shorthand `"list1": [...]` with `l0, l2..l7` empty).
   - Asserts `lists[0]` is empty (preserving sequential `sec2` contacts) and `action_code` does not collide with any existing state. Resolves negative rule IDs in `lists[1]`.
2. **`list1_remove_values`**:
   - `{ "op": "list1_remove_values", "state_idx": N, "action_code": "0x....", "rules": [r0, r1, ...] }`
   - Removes every occurrence of each listed rule ID from `states[state_idx].lists[1]`.
3. **`list1_insert_before`**:
   - `{ "op": "list1_insert_before", "state_idx": N, "action_code": "0x....", "anchor_rule": R, "rules": [r0, r1, ...] }`
   - Finds first occurrence of `anchor_rule` in `lists[1]` (fails if absent) and inserts resolved `rules` immediately before it.
4. **`list1_insert_after`**:
   - `{ "op": "list1_insert_after", "state_idx": N, "action_code": "0x....", "anchor_rule": R, "rules": [r0, r1, ...] }`
   - Finds first occurrence of `anchor_rule` in `lists[1]` (fails if absent) and inserts resolved `rules` immediately after it.
5. **`list1_append`**:
   - `{ "op": "list1_append", "state_idx": N, "action_code": "0x....", "rules": [r0, r1, ...], "skip_if_present": true }`
   - Appends resolved `rules` to the end of `lists[1]` (skipping any already present if `skip_if_present == true`).
6. **`list1_replace`**:
   - `{ "op": "list1_replace", "state_idx": N, "action_code": "0x....", "old_rule": R, "new_rule": R2 }` (or `"new_rules": [...]` to replace 1 entry with N entries)
   - Replaces first occurrence (or all occurrences if `"replace_all": true`) of `old_rule` in `lists[1]` with resolved `new_rule`/`new_rules`. (Fails if `old_rule` not found.)
7. **`set_sec1_bytes`**:
   - `{ "op": "set_sec1_bytes", "state_idx": N, "action_code": "0x....", "offset": O, "bytes_hex": "...", "expected_old_hex": "..." }` (optional `expected_old_hex`).
   - Patches raw bytes inside `sec1[state_idx]`.

*(Optional compact binary equivalent `.n3ops` is NOT needed because the JSON across all bases is `<200 KB`, parses in `<3 ms` in C++, and is trivially auditable by verifiers!)*

---

### 3.4 Built-In `WeaponAction01` Safety Gate (Mandatory in `Nioh3ModComposer.exe`)
Before writing ANY modified `archive_01.bin` entry to disk, Composer parses every modified/appended 16-section `WeaponAction01` entry and MUST verify ALL of:
1. `sec_count == 16` and every `(off, sz)` fits inside entry size.
2. `s0_data_len == len(sec0) - 0x20`.
3. `sz_sec1 == 336` and `n_sec1 * 336 == len(sec1)`.
4. `sz_sec2 == 192` and `n_sec2 * 192 == len(sec2)`.
5. `sz_sec3 == 128` and `n_sec3 * 128 == len(sec3)` and `n_sec3 <= 65534`.
6. `tbl_end + sum(state_block_lens) == len(sec0)`, every `blen % 16 == 0`, zero nonzero trailing pad inside state chunks.
7. **`sum_list1 <= 65534`** AND **`sec0+0x0E (u0e) == sum_list1`** (hard u16 overflow prevention!).
8. Every index in `list[0] < n_sec2`, `list[1] < n_sec3`, `list[2] < n_sec9`, `list[7] < n_sec15`.
9. **Sequential `sec2` contact invariant** (exact mirror of `check_contacts.py`): walking `st = 0 .. n_sec1-1` with cursor `start = 0`, `list[0]` MUST equal `[start, start+1, ..., start+len-1]`, `end <= n_sec2`, and final `start == n_sec2` (`0` mismatched actions, `0` OOB!).

Any failure aborts `apply` immediately with exit code `20` (`ERR_ACTION01_VALIDATION_FAILED`) before any target file in `<game_dir>` is modified.

---

### 3.5 KIDSOBJDB Delta Pack (`.n3kids` — Magic `"N3KD"`, Version `1`)
**Header (24 bytes):**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `char[4]` | `magic` | `"N3KD"` |
| `0x04` | `uint32` | `version` | `1` |
| `0x08` | `uint32` | `target_rid` | Target KIDSOBJDB resource ID (e.g. `0x2082AD97`, `0xD14D76EF`, ...) |
| `0x0C` | `uint32` | `record_count` | Number of records |
| `0x10` | `uint32` | `flags` | `bit 0 = 1` for key-sorted table (`0x97485E9B`), else `0` |
| `0x14` | `uint32` | `reserved` | `0` |

**Per-Record Layout:**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `uint32` | `object_id` | KIDS object ID (must match `u32(rec_bytes + 12)`) |
| `0x04` | `uint8` | `op` | `0 = REPLACE_EXISTING`, `1 = APPEND_TAIL`, `2 = INSERT_SORTED` |
| `0x05` | `uint8[3]` | `reserved` | `0, 0, 0` |
| `0x08` | `uint32` | `rec_size` | 4-byte aligned byte size of `IDOK0000` record |
| `0x0C` | `uint8[rec_size]` | `rec_bytes` | Exact 4-byte aligned `IDOK0000` record |

**Composer Composition Order (ensuring 100% parity with verified `#33`/`#34` when all 3 are ON):**
- `0x2082AD97`: apply `katana` -> `staff` -> `yokai` (replacements by `object_id`, appends in pack order). Written to `0xb41fdd87.fdata` (via `root.rdb`), AND also written loose to `mods/DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb` **only** when `katana_d12 == true`.
- `0xD14D76EF`: pure-append order `katana` (50) -> `staff` (41) -> `yokai` (2). Uses **zero-recompression 16KB block-passthrough fast path** directly from vanilla `package/0xaf1960fa.fdata` (only block `0` header and final partial/appended tail blocks are recompressed!).
- `0x6D011726`: apply `staff` only when `samurai_splitstaff == true`.
- `0x97485E9B`: apply `katana` (`INSERT_SORTED`) only when `katana_d12 == true`.
- `0xB290631C`: apply `katana` (`APPEND_TAIL`) onto vanilla `0xB290631C` (read from vanilla `package/0xe634eeb2.fdata`), written loose to `mods/DragonBlade independent model bindings (research)/0xb290631c.kidsobjdb` only when `katana_d12 == true`.

---

### 3.6 Added RDB/FDATA Asset Pack (`.n3rdb` — Magic `"N3RD"`, Version `1`)
**Header (20 bytes):**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `char[4]` | `magic` | `"N3RD"` |
| `0x04` | `uint32` | `version` | `1` |
| `0x08` | `uint32` | `asset_count` | Number of custom resources |
| `0x0C` | `uint32` | `stream_index` | `158` |
| `0x10` | `uint32` | `fdata_hash` | `0xB41FDD87` |

**Per-Asset Record (60 bytes fixed + `options` + `payload`):**
| Offset | Type | Field | Description |
|---:|---|---|---|
| `0x00` | `uint32` | `ktid` | Resource ID |
| `0x04` | `uint32` | `kind` | IDRK `type_id` (`H_IDRK[7]`) |
| `0x08` | `uint32` | `nparams` | IDRK `nparams` (`H_IDRK[5]`) |
| `0x0C` | `uint32` | `count` | IDRK `count` (`H_IDRK[10]`) |
| `0x10` | `uint32` | `options_len` | Byte length of IDRK option bytes |
| `0x14` | `uint32` | `raw_size` | Uncompressed asset byte length |
| `0x18` | `uint32` | `zlib_size` | RFC 1950 zlib stream length (`0` if raw uncompressed) |
| `0x1C` | `uint8[32]` | `raw_sha256` | SHA-256 of uncompressed asset bytes |
| `0x3C` | `uint8[options_len]` | `options` | Exact IDRK option bytes |
| `0x3C+O` | `uint8[payload_len]` | `payload` | `zlib_size` bytes if `zlib_size > 0`, else `raw_size` bytes |

When `(yokai_suite || katana_d12 || samurai_splitstaff)` is `true`, Composer writes `package/0xb41fdd87.fdata` (`PDRK0000` header + all active added assets sorted by `ktid` + all active modified KIDSOBJDBs), merges their `IDRK` rows into vanilla `root.rdb` in sorted `ktid` order, and appends `<hhI>(158, -1, 0xB41FDD87)` to vanilla `root.rdx`.
When all 3 are `false`, Composer restores exact vanilla `package/root.rdb` & `package/root.rdx` and deletes `package/0xb41fdd87.fdata`.

---

### 3.7 `pkg/kipulse_audio.json` & `pkg/kipulse_visual.json`
Compatible with RC2 `audio.json` / `visual.json` (extended with optional SHA-256 verification pins):

**`kipulse_audio.json`:**
```json
{
  "version": 1,
  "banks": [
    {
      "id": 2250751199,
      "fdata": 2306321798,
      "offset": 0,
      "stored": 0,
      "size": 37647440,
      "vanilla_sha256": "...",
      "result_sha256": "...",
      "ops": [
        [49440, 51408, 8],
        [49460, 1065353216]
      ]
    }
  ]
}
```
- 2-element op `[dst_off, u32_val]`: writes little-endian `uint32` `u32_val` at `out[dst_off]`.
- 3-element op `[dst_off, src_off, length]`: copies `length` bytes from **unmodified vanilla buffer** `orig[src_off..src_off+length]` to `out[dst_off]`.
- Output file: `<game_dir>/mods/ModSuite_KiPulseSound/0x{id:08X}.srsa`.
- `vanilla_sha256` is the SHA-256 of the **uncompressed** vanilla resource bytes; `result_sha256` is the SHA-256 of the **uncompressed** patched output bytes; `offset` & `stored` match v3.0.1.0 `root.rdb` (verified against `root.rdb` / `root.rdx`).
- Note: Composer reads `id` using `vanilla root.rdb` + `root.rdx` -> `<vanilla_fdata_dir>/0x{fdata:08x}.fdata` (and verifies `offset`/`stored` when non-zero).

**`kipulse_visual.json`:**
```json
{
  "version": 1,
  "files": [
    {
      "id": 2137432629,
      "fdata": 146748760,
      "offset": 0,
      "stored": 0,
      "size": 27096,
      "vanilla_sha256": "...",
      "result_sha256": "...",
      "ops": [
        [3968, 4283993575, 4291354879]
      ]
    }
  ]
}
```
- 3-element op `[dst_off, expected_old_u32, new_u32]`: asserts `u32(out, dst_off) == expected_old_u32`, then writes `new_u32`.
- Output file: `<game_dir>/mods/ModSuite_KiPulseVisual/0x{id:08X}.g1e`.

---

## 4. `Nioh3ModComposer.exe` CLI & JSON Contract

All subcommands emit **strict UTF-8 JSON** on `stdout` (diagnostic progress/errors may also appear in the JSON `error` / `warnings` fields; exit code `0` on success, non-zero on failure).

### Exit Codes
| Code | Constant | Meaning |
|---:|---|---|
| `0` | `OK` | Success |
| `1` | `ERR_CLI_ARGS` | Invalid arguments or missing file |
| `10` | `ERR_GAME_RUNNING` | `Nioh3.exe` process is running |
| `11` | `ERR_VERSION_MISMATCH` | `Nioh3.exe` missing or SHA-256 != v3.0.1.0 (Update Protection) |
| `12` | `ERR_DEPENDENCY_VIOLATION` | Invalid `selection.json` (e.g. `katana_d12`/`samurai_splitstaff` without `active_slots`) |
| `13` | `ERR_UNRECOGNIZED_BASELINE` | No valid `archive_backup_v3.01_vanilla` exists AND current game files are unrecognized/modded |
| `14` | `ERR_BACKUP_INVALID` | `archive_backup_v3.01_vanilla` missing or SHA-256 corrupted |
| `15` | `ERR_BANK_INTEGRITY` | Patch bank file missing or SHA-256 mismatch |
| `16` | `ERR_PREREQ_MISSING` | Required `dinput8.dll` missing from `--prereq-dir` (or invalid x64 PE) |
| `20` | `ERR_ACTION01_VALIDATION_FAILED` | Built-in `WeaponAction01` / `sum_list1 <= 65534` / `sec2` contact check failed |
| `21` | `ERR_COMPOSE_FAILED` | LFMB / KIDS / RDB / audio / visual composition failed |
| `22` | `ERR_IO_ATOMIC` | Atomic write / verify / rename failed |
| `30` | `ERR_SAVE_BACKUP` | Save discovery, reparse-point check, copy, or verify failed |

### Subcommands
1. **`inspect --game-dir <dir> [--bank <dir>]`**
   - Read-only inspection; always returns JSON (`ok: true` unless `--game-dir` doesn't exist):
   - Fields:
     - `game_dir`, `game_running` (bool), `nioh3_exe` (`{exists, size_bytes, sha256, version_match}`)
     - `backup` (`{dir, exists, valid_vanilla, verified_count, expected_count, missing_files, mismatched_files}`)
     - `live_vanilla_clean` (bool — true if all 20 files in `<game_dir>` currently match v3.0.1.0 vanilla pins)
     - `can_apply` (bool), `block_reason` (`null | "game_running" | "version_mismatch" | "unrecognized_baseline" | "backup_corrupted"`)
     - `prerequisites` (`{dinput8_exists, dinput8_x64, loose_loader_exists, loose_loader_x64, loose_ini_exists, vcredist_x64_present, dragonblade_probe_present}`)
     - `installed_state` (contents of `<game_dir>\archive_backup_v3.01_vanilla\nioh3_mod_manager_state.json` or `null`)
     - `plugin_logs` (parsed structured statuses for `NIOH3PluginLoader`, `LooseFileLoader`, `YokaiMorphRevival`, `UnrestrictedSkillSlots`, `SenshinGP`: `{exists, path, status: "ok"|"warn"|"error"|"missing", game_version, summary_lines}`)
2. **`apply --game-dir <dir> --selection <json> --bank <dir> [--prereq-dir <dir>] [--vanilla-fdata-dir <dir>] [--allow-missing-loose]`**
   - Enforces Update Protection (`game_running == false`, `Nioh3.exe` SHA-256 == v3.0.1.0, valid backup OR 20/20 clean vanilla).
   - Creates `archive_backup_v3.01_vanilla\` on first clean install (20 files + `vanilla_backup_manifest.json`).
   - Composes archives, `package/`, `mods/`, DLLs, optional `dinput8.dll` (ONLY when `needs_dinput8 == true`; Pure DashSkates installs ZERO DLLs!), quarantines `DragonBladeProbe.dll` if present, syncs `YokaiMorphRevival.ini` in-place (preserving user keys/keybinds; NEVER touching `YokaiMorphRevival_loadout.json`!), writes `nioh3_mod_manager_state.json`.
   - Returns JSON with `ok`, `applied_selection`, `needs_dinput8`, `needs_loose_loader`, `loose_loader_present`, `experimental_active`, `quarantined`, `files_written`, `action01_validation` (`{tables_checked, max_sum_list1, max_sum_list1_entry, contact_errors: 0}`), `elapsed_ms`.
3. **`restore --game-dir <dir> [--bank <dir>]`**
   - Refuses if `Nioh3.exe` running.
   - Verifies all 20 files in `archive_backup_v3.01_vanilla\` against pinned v3.0.1.0 SHA-256s BEFORE touching `<game_dir>`, restores atomically, removes `package/0xb41fdd87.fdata`, removes only managed DLLs and 5 managed `mods/` folders, removes `dinput8.dll` only if installed by manager and no third-party plugin DLLs remain.
   - **Strictly preserves** `YokaiMorphRevival.ini`, `YokaiMorphRevival_loadout.json`, `UnrestrictedSkillSlots.ini`, `LooseFileLoader.dll`, `LooseFileLoader.ini`, logs, and all unrelated user mods.
4. **`backup-save --dest <dir> [--save-source <dir>]`**
   - Refuses if `Nioh3.exe` running.
   - Auto-discovers `%LOCALAPPDATA%\KoeiTecmo\NIOH3` (unless `--save-source` is passed for sandbox tests); refuses reparse points/symlinks and refuses `--dest` inside Steam/game/save directories.
   - Read-only copy of `Savedata` and `Savedata_backup` into `<dest>\Nioh3-backup-YYYYMMDD-HHMMSS-<hex8>\`, verifies source-unchanged AND dest-matches-source SHA-256, writes `save_backup_manifest.json` (`type: "Nioh3-Steam-SaveBackup-v2"`).
5. **`verify-save --backup-dir <dir>`**
   - Verifies `save_backup_manifest.json` (and also accepts legacy `SHA256.json` `Nioh3-Steam-Copy-v1`!) 1:1 against every file in `--backup-dir` (detecting missing, extra, or modified files).
6. **`verify-bank --bank <dir>`**
   - Verifies `bank_manifest.json` and every listed pack/mod/plugin SHA-256 + ensures banned `0x14EF2B85.g1a` is absent.
