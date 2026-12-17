---
name: nioh3-live-triage
description: >-
  Use after the user plays a Nioh 3 mod build and reports problems, or whenever logs from
  <NIOH3_GAME_DIR>\plugins|logs need analysis, or before writing any handoff/progress claim
  about live behaviour (counts, success rates, "never fires", "fixed"). Turns logs into verified numbers and maps
  symptoms to hijack points.
---

# Nioh 3 live-playtest triage

## Steps
1. **Collect logs**. Read-only. Copy the following from the game dir into `logs/<version>_playtest/`:
   - `plugins\YokaiMorphRevival.log`, `plugins\YokaiMorphRevival.ini`, `plugins\YokaiMorphRevival_loadout.json`
   - `plugins\UnrestrictedSkillSlots.log`
   - `logs\LooseFileLoader.log`
   - `NIOH3PluginLoader.log`, if present (crash dumps as module+offset)

   The game dir is outside the workspace sandbox, so the copy needs elevated access. Copy only. Never write into the game dir.
2. **Get the numbers**:
   ```powershell
   & 'python' tools\harness\log_stats.py logs\<ver>_playtest\YokaiMorphRevival.log --json logs\<ver>_playtest\stats.json
   ```
   - Tag counts with first and last timestamps
   - Funnels (burst success/cast, GS release/cast, ki-pulse cancel)
   - Spam detection
   - Error-like lines
3. **Collect the user's symptoms**. Ask the user for a concrete list: what they pressed, what they expected, and what
   happened. Never guess symptoms from logs alone.
4. **Map each symptom to hijack points**. Search `engine_db/hijacks.yaml` by owner and effect. Typical mappings:
   - Vanilla item / talisman / seal misbehaves → H03 watchdog (M-entries, `fn_item_use_clear_pending`, `fn_summon_mgr_cancel_if_unused`) and shared summon FSMs (`shared_tables`).
   - Input eaten or wrong action → H01 input gateway (M04/M05), USS H23/H24.
   - Hits or grabs behave oddly → H07–H10, H15–H17.
   - Animation looks right but has no VFX/SFX/hitbox → events not ported (see `nioh3-n2-port`).
5. **Check the asset side**. Grep `LooseFileLoader.log` for each override KTID. A KTID that is "found" but never "loaded"
   means the asset path is not used in that flow.
6. **Report**. Every number must come from step 2. Mark each line as one of:
   - verified (log + user)
   - log-only
   - user-only
   - hypothesis

   Update the handoff document with the stats output, not prose from memory.

## Known v4.1 baseline (from log_stats on logs/live_v41_playtest, 2026-12-08)
- WATCHDOG fired 6063 times, about every 0.167 s. The self-heal never succeeds.
- Burst success/cast was 4/104 (3.8%).
- Ult GS release/cast was 41/43. Ki-pulse cancel fired 15 times. The old handoff said 0; that was wrong.
- MORPH ENTER fired 10 times, all within the first 2 minutes.
