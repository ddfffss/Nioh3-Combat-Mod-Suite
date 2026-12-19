# Nioh 3 Modular Mod Manager — User Guide

- **Version**: `v2.1.0`
- **Target Game Build**: **Nioh 3 Steam `v3.0.2.0` (DLC2)**
- **Suite Author**: **只知道玩大蛇的废柴 (Bilibili)**
- **License**: **CC BY-NC-SA 4.0** (Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International)

> **Martial Arts Mod Attribution**
>
> The martial-arts framework in this suite is built upon the work of Bilibili creator [暮色何其深](https://space.bilibili.com/3706924560288576) **with explicit permission from the original author**. Huge thanks for creating and sharing the original mod and supporting this adaptation!

> **100% Free & Strictly Non-Commercial Notice**
>
> This mod suite is released **completely free of charge** for personal play, study, and non-commercial community sharing. **Reselling, paywalling, paid bundles, or commercial redistribution in any form is strictly prohibited.** If you paid for this archive, demand a refund and report the seller immediately.

---

## 1. Quick Start (Zero-Dependency Native Desktop App)

1. **Extract Completely**: Extract the entire ZIP archive to a normal local folder (do **NOT** double-click inside WinRAR / 7-Zip).
2. **Close Nioh 3**: Make sure `Nioh3.exe` is completely closed and Steam Cloud sync has finished.
3. **Launch Manager**: Double-click **`Nioh3ModManager.bat`** (ASCII-safe for all Windows locales) or **`一键启动Mod管理器.bat`**.
   - Runs natively via Windows built-in `.NET Framework 4.x` WPF and the static C++17 engine `Nioh3ModComposer.exe` — **no Python, no Electron, no extra VC++ runtime required**.
   - Click the top-right **`中文 / EN`** pill to switch the entire interface instantaneously without restarting. Applying changes automatically syncs your chosen language (`Language=zh|en`) into `YokaiMorphRevival.ini` for in-game HUDs!
4. **Choose Preset & Apply**: Confirm the auto-detected Steam `Nioh3` path shows the green **`v3.0.2.0 Verified`** badge, pick one of the 4 presets (or customize any toggle), and click **`Apply Changes`**.

---

## 2. One-Click Presets Overview

| Preset | Included Features | Save Safety | Prerequisites | Best For |
| --- | --- | --- | --- | --- |
| **Recommended** | Unrestricted Skill Slots + Dash Skates (`FullSkates` + `strong_heavy` tracking) + all 6 Nioh 2 Combat Feel toggles + Human Down `v5` + Yokai Suite (>60 FPS fix) + **Style Meter HUD** + **`Nioh3PerfOpt v1.5` (`ExtremeHQ`)** | **Zero Save Risk** | `dinput8.dll` (bundled) + `LooseFileLoader.dll` | Best default single-player experience |
| **Full Suite (Exp.)** | Recommended + **Katana Dual Arts (Zantetsuken / Senshin)** + **Samurai Splitstaff (23 Nodes, Drop & Forge)** | **Writes to Save (Backup First!)** | `dinput8.dll` + `LooseFileLoader.dll` | Players wanting custom Katana arts & Samurai Splitstaff |
| **Combat Feel Only** | Unrestricted Skill Slots + Dash Skates + Nioh 2 Combat Feel + Human Down `v5` + `Nioh3PerfOpt v1.5` (no Yokai Suite or Style Meter) | **Zero Save Risk** | `dinput8.dll` (`LooseFileLoader.dll` only for Ki Pulse audio/visual) | Pure melee combat refinement + high FPS |
| **Dash Skates Only** | Dash Skates (`FullSkates`) + Vanilla High/Mid Dash Strong tracking only | **Zero Save Risk** | **Zero DLL / No Loaders Needed** | Ultra-lightweight pure archive build |

---

## 3. Feature Guide & Combat Highlights

### 3.1 Safe Hot-Toggles (Zero Save Risk · Toggle Freely Anytime)

1. **Unrestricted Skill Slots**
   - Removes restrictive stance and input-slot locks for active skills across Samurai & Ninja weapons, paired with C++ runtime anti-bleed filtering and full skill-menu scrolling (`EnableSkillScroll=1`).
   - **Spear Flying Monkey & Swallows Wing Dual-Input Customization**: Explicitly verified to support dual-input setups simultaneously — keep classic **forward-dodge after attack** execution while also assigning Flying Monkey or Swallows Wing to **custom ground slots** (e.g., Light -> Skill 1) without conflict.
2. **Dash Skates & Dash Attack Tracking**
   - **Dash Skates**: `FullSkates (Recommended)` / `Balanced` / `Off (Vanilla)`.
   - **Dash Attack Tracking (64 Melee Dash States)**:
     - **`Low-Track Dash Light + Vanilla High/Mid Dash Strong (Recommended)`** (`strong_heavy`): preserves Nioh 2 low-tracking skate curves on all dash-light and Low-stance dash-strong attacks while keeping **exact Nioh 3 v3.0.2.0 vanilla tracking** on High & Mid Samurai dash-strong and Ninja dash-strong attacks for reliable lock-on follow-ups!
     - **`Low Tracking All (Pure Nioh 2)`** (`low_all`): applies pure Nioh 2 low-tracking skate curves to all 64 dash attacks.
     - **`Vanilla Tracking All`** (`vanilla_all`): preserves 100% vanilla tracking across all 64 dash attacks.
     - *Note: When Dash Skates is set to `Off`, all 64 dash attacks stay 100% vanilla.*
3. **Nioh 2 Combat Feel (Master Toggle + 6 Individual Sub-Toggles)**
   - **Iai Quickdraw 01**: tighter sheathe-cancel quickdraw windows.
   - **Stance-Locked No-Deflect (`Recoil2`)**: evaluates guard bounce against the attack's starting stance instead of your post-Flux stance.
   - **Light/Heavy Pre-Input Buffer**: brings 23 late combo branches forward to Nioh 2 input timing.
   - **Guard-Dodge Attack Priority**: prioritizes dodge-light / dodge-strong when dodging out of Guard while keeping standing Guard skills untouched.
   - **Nioh 2 Ki Pulse Audio** *(needs `LooseFileLoader.dll`)*: generated locally from your own game files for crisp Nioh 2 Ki Pulse / Flux cues.
   - **Refined Ki Pulse Visuals** *(needs `LooseFileLoader.dll`)*: cleaner, lighter Ki Pulse visual rings preserving peak timing visibility.
4. **Human Down & Pull-Up**
   - Covers all **45 human enemy tables** (35 base + 10 DLC2 humans), removes 7-level forced super-armor, and keeps the player 100% immune.
   - **`v5 Nioh 2 Standing All (Recommended)`**: converts kneeling story bosses to Nioh 2 standing winded/panting.
   - **`v4 Preserve Story Boss Kneeling`**: preserves native kneeling winded animations on the 5 story bosses while keeping pull-ups and super-armor removal everywhere else.
   - **`Off (Vanilla)`**: restores vanilla human enemy behavior.
5. **Yokai Shift, True Burst Counter & Ame-no-Mitori (Yokai Suite)**
   - **Dual-Style 6-Core Loadout**: independent 3-slot Samurai and Ninja Soul Core sets via the in-game Shrine visual menu (83 usable cores + Top-10 refined filter), saved separately in `plugins\YokaiMorphRevival_loadout.json` (zero save pollution).
   - **True Brute / Feral / Phantom Burst Counters**: uses isolated `99700` Brute slot so vanilla idle animations are never hijacked.
   - **10x Native Anima Alignment**: defaults to `YokaiMatchNativeCost=1` matching Nioh 3's native Guardian Spirit gauge 1:1.
   - **Ame-no-Mitori Guardian Spirit Ultimate** with Talisman Ki-Pulse cancel, plus full Gamepad & KBM (`LAlt` conflict-free remap) support.
6. **Style Meter HUD**
   - **Default ON!** Live action-game style rank gauge (`D -> SSS`) supporting instant English & Chinese localization. Runs cleanly even when Yokai Suite is turned OFF.
7. **Native CPU + DX12 GPU Performance Optimizer (`Nioh3PerfOpt v1.5`)**
   - **Default ON (`ExtremeHQ`)**: Native C++ performance plugin featuring 378 verified v3.0.2.0 CPU hot-path patches (atomic stalls, AVX2/SSE2 math, RenderParams memcpy, draw-list galloping, PSO lookup memoization & disk cache, hybrid P-core affinity, background-starvation fix, and online-safe Adaptive Pacing) plus **lossless DX12 Barrier Coalescing (-68.5% redundant barriers) and PSO deduplication (26%)**.
   - **4 Built-In Presets**:
     - **`ExtremeHQ` (Default)**: 100% native resolution high visual fidelity; live-verified **104+ FPS avg / 69 FPS 1% low / 0 hitches >=33ms** on RTX 4060 1080p combat.
     - **`BalancedHQ`**: Lighter native-resolution visual tuning closer to vanilla.
     - **`PureArch`**: 100% pixel-identical vanilla visuals (pure lossless CPU + DX12 architecture fixes only).
     - **`Performance`**: Extra GPU headroom via lighter SSAO (`0.50x`), shadow distance (`0.70x`), and volumetric fog grid (`0.60x`).
   - In-game hotkeys: `F8` (GPU X-Ray + hardware timestamp pass profile), `F9` (5s CPU X-Ray), `F10` (Reset window), `F11` (Dump snapshot).
   - Also pairs with the **`YokaiMorphRevival.dll` >60 FPS Yokai Skill early-dissipation fix** so morph abilities never terminate mid-animation at high frame rates.
   - *Community Research Credits: Thanks to **AhmxdNYC** (`Nioh-3-Engine`, MIT) and **yogesh1239** (`nioh3fps`, MIT) for their pioneering Nioh 3 engine optimization work.*
8. **Living Weapon 99 Shadow Log (Experimental · Default OFF)**
   - Read-only telemetry observation mode for prototype testing; keep OFF for normal play.

### 3.2 Experimental Extensions (Writes to Character Save — Backup First!)

1. **Katana Dual Arts: Zantetsuken (`0xF181`) & Senshin (`0xF182`)**
   - Adds Zantetsuken and Senshin (with 3x3 stance branches and `SenshinGP.dll` guard-point counters) to the Katana skill tree, fully localized in both English and Simplified Chinese.
   - Automatically enables and locks **Unrestricted Skill Slots** ON.
2. **Samurai Splitstaff (23-Node Tree, Loot Drop & Blacksmith Forge)**
   - Adds the Samurai Splitstaff weapon class (including Mikoshi-Nyudo Splitstaff), 23 skill tree nodes, enemy loot drops, blacksmith forging, and full English & Simplified Chinese localization.
   - Automatically enables and locks **Unrestricted Skill Slots** ON.

---

## 4. Controls & Hotkey Quick Reference

| Action | Xbox Gamepad | PlayStation Gamepad | KBM Default (RMB Aim Untouched) |
| --- | --- | --- | --- |
| Yokai Ability Slot 1 (Mid) | `LT + X` | `L2 + Square` | `LAlt + Q` |
| Yokai Ability Slot 2 (Top) | `LT + Y` | `L2 + Triangle` | `LAlt + E` |
| Yokai Ability Slot 3 (Bot) | `LT + A` | `L2 + Cross` | `LAlt + M4` (Mouse Side 4) |
| True Burst Counter | `LT + B` | `L2 + Circle` | `LAlt + F` |
| Ame-no-Mitori Ultimate GS | `LT + RT` | `L2 + R2` | `LAlt + M5` (Mouse Side 5) |
| Ranged Aim | Double-Tap & Hold `LT` or `LT + L3` | Double-Tap & Hold `L2` or `L2 + L3` | Native `RMB / LMB` 100% Untouched |
| Shrine Dual-Style 6-Core Menu | `L3` at Shrine (`R3` backup) | `L3` at Shrine (`R3` backup) | `L` at Shrine (or click banner) |

*All hotkeys, `Language`, `YokaiMatchNativeCost`, `SoulCoreStatScaleMax`, `EnableKbmLAltRemap`, and `EnableSkillScroll` can be edited in the **Tuning & Hotkeys** tab without ever losing INI comments, custom keys, or `YokaiMorphRevival_loadout.json`.*

---

## 5. Prerequisites & Importing `LooseFileLoader.dll`

- **`dinput8.dll` (NIOH3-Plugin-Loader by kassent, MIT License)**: Bundled under MIT and auto-installed when any DLL plugin or loose asset is enabled (never installed for Zero-DLL Dash Skates Only).
- **`LooseFileLoader.dll` (Loose File Loader by kassent, NexusMods #90)**:
  - Per the author's redistribution policy, public builds do **not** bundle `LooseFileLoader.dll`.
  - **How to install**: Download the official archive from [NexusMods (#90)](https://www.nexusmods.com/nioh3/mods/90), then either:
    1. Open the **Tools & Diagnostics** tab and click **`Import LooseFileLoader Archive...`** (supports `.zip`, `.7z`, `.rar`, or extracted `LooseFileLoader.dll`); OR
    2. Place the single downloaded archive inside the manager's **`Prerequisites`** (or **`前置`**) folder before clicking **`Apply Changes`**.
  - *Credit & Notice: Thanks to kassent for NIOH3-Plugin-Loader and Loose File Loader. No separate permission was requested from kassent; please contact the suite author if removal is requested.*

---

## 6. Save Safety, Restore Vanilla & Official Update Protection

### 6.1 Independent Save Backup & SHA-256 Verification
- Enabling or disabling **Katana Dual Arts** or **Samurai Splitstaff** opens the **Experimental Save-Safety Confirmation** dialog with an embedded **`Backup Saves Now`** button.
- Backups perform a strictly **read-only** copy of `%LOCALAPPDATA%\KoeiTecmo\NIOH3\Savedata` (and `Savedata_backup` if present) into a timestamped local folder outside your game and Steam folders, accompanied by a SHA-256 manifest verifiable anytime via **`Verify Existing Backup...`**.
- **Before disabling experimental extensions**: Unequip Zantetsuken, Senshin, and Samurai Splitstaff in-game, save, and exit cleanly first.

### 6.2 Restore Pure Vanilla
- Clicking **`Restore Vanilla`** atomically restores all 20 clean Steam `v3.0.2.0` files from `archive_backup_v3.02_vanilla\` after SHA-256 verification and removes only suite-managed plugins/mods.
- **Strictly preserved**: `plugins\YokaiMorphRevival_loadout.json`, `plugins\YokaiMorphRevival.ini`, `plugins\UnrestrictedSkillSlots.ini`, `plugins\Nioh3PerfOpt.ini`, `plugins\Nioh3PerfOpt_pso.cache`, `dinput8.dll`, `plugins\LooseFileLoader.*`, and all third-party mods.

### 6.3 Official Update Protection
- Verified strictly for **Steam `v3.0.2.0`**. If an official patch updates `Nioh3.exe`, the header turns red (**`Update Detected — Write Locked!`**) and blocks all writes/rollbacks so old archives can never corrupt an updated game.
- Never copy `archive_backup_v3.02_vanilla\` over a newer game version. Use Steam's **Verify Integrity of Game Files** and consult [Koei Tecmo's Official Save Data Restore Guide](https://support.koeitecmo.info/hc/en-us/articles/55718469524249--Nioh-3-Steam-How-to-restore-save-data) if needed.

---

## 7. Troubleshooting & Headless CLI

### 7.1 Common Checks
1. **Crash on Launch / Overlay Conflicts**:
   - Open **Tools & Diagnostics -> Refresh Diagnostics** to inspect per-plugin health and log tails.
   - If you run RTSS, DLSS Frame Generation, ReShade, or third-party overlays, set **`EnableOverlayUI = 0`** in **Tuning & Hotkeys** to isolate overlay conflicts.
   - For bug reports, temporarily enable `EnableDebugLog = 1`, reproduce once, and use **Open `plugins\` / `logs\` Folder** to gather logs.
2. **Loose Assets Not Loading**:
   - Ensure `LooseFileLoader.dll` shows green **OK** in the header / Tools tab.

### 7.2 Headless CLI Mode (Automation / Power Users)
```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\Nioh3ModManager.ps1 -Headless -Action Inspect -GameDir "<NIOH3_GAME_DIR>" -Lang en
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\Nioh3ModManager.ps1 -Headless -Action Apply -Preset recommended -GameDir "<NIOH3_GAME_DIR>" -Lang en
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\Nioh3ModManager.ps1 -Headless -Action Restore -GameDir "<NIOH3_GAME_DIR>"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\Nioh3ModManager.ps1 -Headless -Action BackupSave -BackupDest "E:\Nioh3_Backups"
```
