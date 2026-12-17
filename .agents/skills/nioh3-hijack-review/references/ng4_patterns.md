# Patterns learned from "Additional Finishers for NG4 Ryu" v2.0 (NG4Finisher.dll)

Source: string and log-template analysis of `dllMods\NG4Finisher.dll` plus its ini and csv (2026-12-08).
Original archive: `<LOCAL_ARCHIVE_DIR>/Additional Finishers for NG4 Ryu 134 2.0.zip`.

| # | Pattern | Evidence string in DLL | How to apply to Nioh 3 |
|---|---|---|---|
| 1 | Zero game-file changes. All data is loaded at runtime from `NG4Finisher_Data\ng4mod.dat`, indexed by `ng4mod.csv` (asset path → offset, size, sub-files). | `AssetDatabase merged: %d new records (%d already there), %d records extended` | Stop shipping whole `archive_01/03.bin`. Patch tables in memory after the game loads them, and serve new assets through the loader. |
| 2 | **Add** records, never overwrite vanilla ones. Motions are redirected by name to new rows. | `motion redirect installed (%d names -> dk_ rows)` | Give each ported animation a new KTID (kassent `RdbTool::Insert(newKtid, templateKtid)` proves the RDB accepts inserts). Use new FSM rows instead of vanilla slots. |
| 3 | Hijacks are **armed** only while the mod's own content plays. | `state-0x75 ID reads 0x%x/0x%x patched (ID 60 -> 23 / 37 while armed)` | `guarded` scope. Arm on cast, disarm on every exit path. |
| 4 | Each site's original bytes are verified, and degradation is per feature. | `<feature>: site bytes differ; not installed` (dozens) | One feature fails, the rest keep working. |
| 5 | Detects foreign hooks and chains in front of them. | `the %s is hooked by another mod (jmp to %p); chaining in front of it` | Check for `E9`/`FF25` at the site and log it. |
| 6 | Central signature table with a fast path for a known build. | `sig: %d of %d addresses found (%d unchanged, %d moved)`, `rebuild sig_table.h` | `engine_db/functions.yaml` drives `aob_patterns_generated.hpp`. |
| 7 | Falls back to native behaviour when the context does not fit. | ini `tight_native`, `rotate_native`; `-> game's own finisher` | Never force a mod action when the preconditions fail. Let vanilla run. |
| 8 | Hook-timing guard. | `too late: the game had read its database ... before the hooks were in` | Asset-db / table hooks must be installed before the first archive mount. |
| 9 | Diagnostics behind ini switches: probes, perf monitor, and a release log that only records problems. | `guard probe on %d of 3 guard handlers`, `perf monitor installed` | Use `[debug]` ini flags instead of always-on spam. |
| 10 | Uses LazyLoader plugin chaining (`dinput8.dll` + `dllMods\`). | README | Nioh 3 equivalent: kassent PluginLoader, `plugins\*.dll`. |
