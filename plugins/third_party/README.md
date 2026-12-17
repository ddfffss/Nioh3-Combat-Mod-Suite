# Shared Plugin Third-Party Dependencies

This directory stores small, source-only third-party dependencies shared by `plugins/YokaiMorphRevival/` and `plugins/UnrestrictedSkillSlots/`:

- `PluginAPI.h` — from [kassent/NIOH3-Plugin-Loader](https://github.com/kassent/NIOH3-Plugin-Loader) (MIT License)
- `safetyhook.hpp`, `safetyhook.cpp`, `SAFETYHOOK_LICENSE.txt` — [SafetyHook](https://github.com/cursey/safetyhook) (Boost Software License 1.0)
- `ZYDIS_LICENSE.txt` — [Zydis](https://github.com/zyantific/zydis) (MIT License)

## Fetching the Zydis Amalgamation (`Zydis.c` + `Zydis.h`)

To keep this Git repository lean and pure-source without committing a 12 MB auto-generated C amalgamation, `Zydis.c` and `Zydis.h` are excluded via `.gitignore`.

Before building `YokaiMorphRevival.dll` or `UnrestrictedSkillSlots.dll`:

1. Download the **amalgamated** release archive (`zydis-amalgamated.tar.gz` or `Zydis.c` + `Zydis.h` from v4.1.0+) from:
   <https://github.com/zyantific/zydis/releases>
2. Place `Zydis.c` and `Zydis.h` directly inside `plugins/third_party/`:
   ```text
   plugins/third_party/
   ├── PluginAPI.h
   ├── safetyhook.cpp
   ├── safetyhook.hpp
   ├── SAFETYHOOK_LICENSE.txt
   ├── ZYDIS_LICENSE.txt
   ├── Zydis.c        <-- downloaded from zyantific/zydis releases
   └── Zydis.h        <-- downloaded from zyantific/zydis releases
   ```
3. Run CMake normally; both `plugins/YokaiMorphRevival/CMakeLists.txt` and `plugins/UnrestrictedSkillSlots/CMakeLists.txt` automatically locate `plugins/third_party/`.

*(Note: `plugins/SenshinGP` and `composer/` do **not** require Zydis and build immediately out of the box.)*
