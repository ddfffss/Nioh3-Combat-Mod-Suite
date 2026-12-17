#pragma once

namespace uss {
struct ModuleSectionInfo;
using MenuLog = void (*)(const char*, ...);
[[nodiscard]] bool InstallSkillMenu(const ModuleSectionInfo& mod, MenuLog log = nullptr);
void ResetSkillMenu() noexcept;
} // namespace uss
