---
name: nioh3-hijack-review
description: >-
  Use before and after ANY change to the Nioh 3 mods that touches game behaviour: adding/modifying a SafetyHook
  mid/inline hook, rewriting ctx registers, writing game memory, calling a state-changing native Nioh3.exe function,
  patching archive_01/02/03 tables, adding LooseFileLoader overrides, or reusing a native action/motion/chara/slot ID.
  Also use when diagnosing "mod conflicts", "breaks vanilla", or interaction bugs between yokai/burst/GS/USS/skates.
---

# Nioh 3 hijack review（劫持点评审）

The single biggest source of bugs in this project is unmanaged hijacking of shared vanilla code and data.
This skill is the gate.

## Before writing code
1. **Look for an existing hijack point**. Read `engine_db/hijacks.yaml` and `engine_db/generated/hijack_report.md`.
   If one already exists, extend it instead of adding another.
2. **Classify the change**: hook / ctx_mutation / mem_write / native_mutating / archive patch / loose override / id_reuse.
3. **Choose the scope**, in this order of preference:
   - `mod_only`: the change only touches objects or IDs that the mod created (new KTID, cloned FSM row, mod child slot).
   - `guarded`: the hook runs for vanilla, but **the first statement** early-returns unless a mod context is armed.
     Example: `if (!g_ctx.armed || actor != g_ctx.mod_actor) return;`. Disarm on every exit path (cancel, death, load, menu).
   - `global`: needs explicit user approval, plus a written plan for removing it later.
4. **Check vanilla sharing**: does vanilla content use the target? Typical cases are summon FSMs (shared with 使役符), the
   player FSM a01[282], native GS child slot 0x1E, and vanilla motion slots. If it does, clone the target or add a new one.
   Do not modify it in place.
5. **Mutating native calls**: if the symbol is already in `native_mutating` with other owners, route the call through
   the shared arbiter. Never add another direct caller.
6. **Register it first**. Add the entry to `engine_db/hijacks.yaml` with id, match, target, owner, effect, scope,
   scope_verified=false, shared_with_vanilla, and risk.

## Hook implementation checklist
- Resolve the target from `engine_db/functions.yaml` (AOB plus expected RVA). Require a unique match.
- Before installing, compare the site's expected original bytes. If they differ, log it and **disable only this feature**.
- If the site already starts with `E9`/`FF 25`, another mod has hooked it. SafetyHook chains, but log it.
- Every ini feature switch has to be able to disable its hooks independently.
- No per-frame "repair" of vanilla state (watchdogs). If a state looks stuck, find out why. Do not clear it in a loop.

## After writing code
```powershell
& 'python' tools\harness\check_hijacks.py
```
- It must report `ERRORS=0`. Typical errors and fixes:
  - `UNREGISTERED HOOK/CTX/MEM WRITE`: register the site, or remove it.
  - `DISALLOWED NATIVE CALLER`: route the call through the arbiter. Widen `allowed_owners` only with review.
  - `UNCLASSIFIED NATIVE CALL`: classify the symbol as `native_mutating` or `native_readonly`.
  - `LIVE KTID COLLISION` (with `--game-dir`): two mod folders override the same asset.
- Commit the regenerated `engine_db/generated/*` together with the code.
- Set `scope_verified: true` only after a code review shows the guard runs first, **and** a live log shows the vanilla
  path is untouched. For example: use a vanilla summoning seal and confirm the mod logs nothing.

## Reference
- The NG4 Finisher Mod patterns this gate is based on are in [references/ng4_patterns.md](references/ng4_patterns.md).
