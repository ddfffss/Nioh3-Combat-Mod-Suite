#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include "PluginAPI.h"
#include "safetyhook.hpp"

#include "aob_scanner.hpp"
#include "dispatcher_slot_table.hpp"
#include "slot_filter.hpp"
#include "skill_scroll.hpp"
#include "skill_menu.hpp"
#include "katana22.hpp"
#include "staff_ui.hpp"

namespace {

constexpr const char* kPluginName    = "UnrestrictedSkillSlots";
constexpr const char* kPluginVersion = "3.2.0";

struct PluginConfig {
    bool enabled = true;
    bool skill_scroll = true;
    bool enable_debug_log = false;
    uint32_t log_first_n = 0; // 0 = unlimited when enable_debug_log=true
};

HMODULE g_self_module = nullptr;
PluginConfig g_config{};
uss::RuntimeBindings g_bindings{};
SafetyHookMid g_hook_site1{};
SafetyHookMid g_hook_site2{};

std::mutex g_log_mutex{};
std::ofstream g_log_file{};
std::atomic<uint64_t> g_debug_logged_count{0};

std::filesystem::path GetSelfDirectory() {
    wchar_t buf[MAX_PATH] = {};
    if (g_self_module != nullptr) {
        const DWORD len = GetModuleFileNameW(g_self_module, buf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            return std::filesystem::path(buf).parent_path();
        }
    }
    return {};
}

std::filesystem::path ResolvePluginsDirectory(const Nioh3PluginInitializeParam* param) {
    if (param != nullptr && param->plugins_dir != nullptr && param->plugins_dir[0] != '\0') {
        // NIOH3-Plugin-Loader passes ANSI/UTF-8 path in plugins_dir; prefer self module directory
        // if it exists so non-ASCII Windows paths are always handled safely via wide strings.
        const auto self_dir = GetSelfDirectory();
        if (!self_dir.empty()) {
            return self_dir;
        }
        return std::filesystem::path(param->plugins_dir);
    }
    return GetSelfDirectory();
}

void OpenLogFile(const std::filesystem::path& log_path) {
    std::scoped_lock lock(g_log_mutex);
    if (g_log_file.is_open()) {
        g_log_file.close();
    }
    g_log_file.open(log_path, std::ios::out | std::ios::trunc | std::ios::binary);
}

void CloseLogFile() {
    std::scoped_lock lock(g_log_mutex);
    if (g_log_file.is_open()) {
        g_log_file.flush();
        g_log_file.close();
    }
}

void LogLine(const char* fmt, ...) {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    const int n = std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    if (n <= 0) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[64];
    std::snprintf(
        prefix,
        sizeof(prefix),
        "[%02u:%02u:%02u.%03u] ",
        st.wHour,
        st.wMinute,
        st.wSecond,
        st.wMilliseconds);

    std::scoped_lock lock(g_log_mutex);
    if (g_log_file.is_open()) {
        g_log_file << prefix << msg << "\r\n";
        g_log_file.flush();
    }
}

PluginConfig LoadIniConfig(const std::filesystem::path& ini_path) {
    PluginConfig cfg{};
    const std::wstring ini_w = ini_path.wstring();

    auto read_int = [&](const wchar_t* key, int default_val) -> int {
        constexpr int kSentinel = -2147483647;
        int val = static_cast<int>(GetPrivateProfileIntW(L"General", key, kSentinel, ini_w.c_str()));
        if (val != kSentinel) {
            return val;
        }
        val = static_cast<int>(GetPrivateProfileIntW(L"UnrestrictedSkillSlots", key, kSentinel, ini_w.c_str()));
        if (val != kSentinel) {
            return val;
        }
        return default_val;
    };

    cfg.enabled = read_int(L"Enabled", 1) != 0;
    cfg.skill_scroll = read_int(L"EnableSkillScroll", 1) != 0;
    cfg.enable_debug_log = read_int(L"EnableDebugLog", 0) != 0;
    const int log_n = read_int(L"LogFirstN", 0);
    cfg.log_first_n = (log_n > 0) ? static_cast<uint32_t>(log_n) : 0u;
    return cfg;
}

void MaybeLogDecision(const uss::FilterDecisionInfo& info) noexcept {
    if (!g_config.enable_debug_log || !info.evaluated) {
        return;
    }
    // Skip noisy non-player / no-skill-gate passthroughs unless something meaningful occurred.
    if (info.reason == uss::FilterReason::kNonPlayerVtable ||
        info.reason == uss::FilterReason::kNoSkillGate) {
        return;
    }
    const uint64_t idx = g_debug_logged_count.fetch_add(1u, std::memory_order_relaxed) + 1u;
    if (g_config.log_first_n > 0u && idx > g_config.log_first_n) {
        return;
    }

    const DWORD saved_err = GetLastError();
    try {
        LogLine(
            "[DECISION #%llu] site=%s allow=%d reason=%s wep=%d stance=%d cur=0x%04X req=0x%04X van_cmd=0x%02X check_slot=0x%02X eq=0x%04X actor=0x%llX",
            static_cast<unsigned long long>(idx),
            info.is_dispatcher_site ? "Site1(StartOrChain)" : "Site2(EvalTrans)",
            info.allowed ? 1 : 0,
            uss::FilterReasonToString(info.reason),
            info.weapon_id,
            info.stance_idx,
            info.cur_code,
            info.req_sk,
            info.van_cmd,
            info.check_slot,
            info.equipped_sk,
            static_cast<unsigned long long>(info.actor));
    } catch (...) {
        // Never allow debug logging failures to abort combat.
    }
    SetLastError(saved_err);
}

void Site1MidHookCallback(SafetyHookContext& ctx) {
    if (!g_config.enable_debug_log) {
        uss::HandleSite1MidHook(g_bindings, ctx, nullptr);
        return;
    }
    uss::FilterDecisionInfo info{};
    uss::HandleSite1MidHook(g_bindings, ctx, &info);
    MaybeLogDecision(info);
}

void Site2MidHookCallback(SafetyHookContext& ctx) {
    if (!g_config.enable_debug_log) {
        uss::HandleSite2MidHook(g_bindings, ctx, nullptr);
        return;
    }
    uss::FilterDecisionInfo info{};
    uss::HandleSite2MidHook(g_bindings, ctx, &info);
    MaybeLogDecision(info);
}

void ResetAllHooks() noexcept {
    try {
        uss::staff_ui::Reset();
        uss::ResetSkillScroll();
        uss::ResetSkillMenu();
        g_hook_site2.reset();
        g_hook_site1.reset();
    } catch (...) {
    }
}

bool ValidateVtableAnchors(const uss::ModuleSectionInfo& mod) noexcept {
    if (!uss::IsRvaWithinModule(mod, uss::kRvaPlayerActionFsmVtable, 0x130u)) {
        return false;
    }
    const auto* vtable = reinterpret_cast<const uintptr_t*>(mod.module_base + uss::kRvaPlayerActionFsmVtable);
    const uintptr_t expected_is_eq = mod.module_base + uss::kRvaIsSkillEquipped;
    const uintptr_t expected_check = mod.module_base + uss::kRvaCheckSec3Rule;
    __try {
        return vtable[0xD0u / 8u] == expected_is_eq && vtable[0x128u / 8u] == expected_check;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

extern "C" __declspec(dllexport) bool nioh3_plugin_initialize(const Nioh3PluginInitializeParam* param) {
    try {
        const auto plugins_dir = ResolvePluginsDirectory(param);
        const auto log_path = plugins_dir.empty()
                                  ? std::filesystem::path(L"UnrestrictedSkillSlots.log")
                                  : (plugins_dir / L"UnrestrictedSkillSlots.log");
        const auto ini_path = plugins_dir.empty()
                                  ? std::filesystem::path(L"UnrestrictedSkillSlots.ini")
                                  : (plugins_dir / L"UnrestrictedSkillSlots.ini");

        OpenLogFile(log_path);
        LogLine("========================================");
        LogLine("%s v%s initializing", kPluginName, kPluginVersion);

        if (param == nullptr) {
            LogLine("ERROR: Nioh3PluginInitializeParam is null. Aborting safely.");
            return false;
        }

        LogLine(
            "Loader API: %u (expected %u) | Game version: %u.%u.%u.%u (%s)",
            param->loader_api_version,
            NIOH3_PLUGIN_API_VERSION,
            param->game_version_major,
            param->game_version_minor,
            param->game_version_patch,
            param->game_version_build,
            param->game_version_string ? param->game_version_string : "<null>");

        if (param->loader_api_version != NIOH3_PLUGIN_API_VERSION) {
            LogLine("ERROR: Unsupported loader API version %u. Aborting safely.", param->loader_api_version);
            return false;
        }

        if (param->game_version_major != uss::kExpectedGameMajor ||
            param->game_version_minor != uss::kExpectedGameMinor ||
            param->game_version_patch != uss::kExpectedGamePatch ||
            param->game_version_build != uss::kExpectedGameBuild) {
            LogLine(
                "ERROR: Game version mismatch (expected %u.%u.%u.%u). Refusing to hook to prevent crash.",
                uss::kExpectedGameMajor,
                uss::kExpectedGameMinor,
                uss::kExpectedGamePatch,
                uss::kExpectedGameBuild);
            return false;
        }

        g_config = LoadIniConfig(ini_path);
        const auto pair_mode = g_config.enabled ? uss::katana22::SelectMode(plugins_dir) : uss::katana22::Mode::kInvalid;
        LogLine("Dynamic 4-mode archive_03 pairing: %s (katana=%d, staff=%d, rows=%u)",
                uss::katana22::ModeName(pair_mode),
                uss::katana22::KatanaEnabled() ? 1 : 0,
                uss::katana22::StaffEnabled() ? 1 : 0,
                uss::katana22::ActiveRows());
        LogLine(
            "Config: Enabled=%d, EnableDebugLog=%d, LogFirstN=%u",
            g_config.enabled ? 1 : 0,
            g_config.enable_debug_log ? 1 : 0,
            g_config.log_first_n);
        LogLine(
            "CoreDispatcherTable loaded: %zu entries across %zu weapons (0 collisions)",
            uss::kCoreDispatcherEntryCount,
            uss::kWeaponCount);

        if (!g_config.enabled) {
            LogLine("Plugin disabled via UnrestrictedSkillSlots.ini (Enabled=0). No hooks installed.");
            return true;
        }

        const auto mod = uss::GetMainModuleTextInfo();
        if (!mod.valid) {
            LogLine("ERROR: Failed to parse Nioh3.exe PE headers / .text section.");
            return false;
        }
        LogLine(
            "Nioh3.exe: base=0x%llX SizeOfImage=0x%08X .text RVA=0x%08X size=0x%08X",
            static_cast<unsigned long long>(mod.module_base),
            mod.image_size,
            mod.text_rva,
            mod.text_size);

        // Validate all fixed helper RVAs & globals lie within Nioh3.exe bounds.
        const uint32_t required_rvas[] = {
            uss::kRvaPlayerActionFsmVtable,
            uss::kRvaIsSkillEquipped,
            uss::kRvaCheckSec3Rule,
            uss::kRvaGetParentActor,
            uss::kRvaGetActorSkillComp,
            uss::kRvaWeaponTypeToSkillWepId,
            uss::kRvaStanceToSkillStanceIdx,
            uss::kRvaGetEquippedSkillFromBuf,
            uss::kRvaGetSkillData294,
            uss::kRvaSkillProfile,
            uss::kRvaIsSkillLearned,
            uss::kRvaResManager,
        };
        for (const uint32_t rva : required_rvas) {
            if (!uss::IsRvaWithinModule(mod, rva, 8u)) {
                LogLine("ERROR: Required RVA 0x%08X exceeds Nioh3.exe SizeOfImage 0x%08X.", rva, mod.image_size);
                return false;
            }
        }

        if (!ValidateVtableAnchors(mod)) {
            LogLine(
                "ERROR: PlayerActionFSM vtable anchor mismatch at RVA 0x%08X (+0xD0 != 0x%08X or +0x128 != 0x%08X).",
                uss::kRvaPlayerActionFsmVtable,
                uss::kRvaIsSkillEquipped,
                uss::kRvaCheckSec3Rule);
            return false;
        }
        LogLine("PlayerActionFSM vtable anchor verified (+0xD0=0x%08X, +0x128=0x%08X).",
            uss::kRvaIsSkillEquipped,
            uss::kRvaCheckSec3Rule);

        // Scan .text for BOTH unique 28-byte AOB signatures and verify exact expected RVAs.
        const std::span<const uint8_t> text_span(
            reinterpret_cast<const uint8_t*>(mod.module_base + mod.text_rva),
            mod.text_size);

        const auto site1_scan = uss::ScanAobInBuffer(text_span, mod.text_rva, uss::kSite1Aob);
        const auto site2_scan = uss::ScanAobInBuffer(text_span, mod.text_rva, uss::kSite2Aob);

        const uint32_t site1_rva = site1_scan.unique() ? (site1_scan.first_rva() + uss::kSite1AobOffset) : 0u;
        const uint32_t site2_rva = site2_scan.unique() ? (site2_scan.first_rva() + uss::kSite2AobOffset) : 0u;

        LogLine(
            "AOB Site 1 (StartOrChainAction): matches=%zu resolved_rva=0x%08X (expected 0x%08X)",
            site1_scan.match_rvas.size(),
            site1_rva,
            uss::kExpectedSite1Rva);
        LogLine(
            "AOB Site 2 (EvaluateTransitions): matches=%zu resolved_rva=0x%08X (expected 0x%08X)",
            site2_scan.match_rvas.size(),
            site2_rva,
            uss::kExpectedSite2Rva);

        if (!site1_scan.unique() || site1_rva != uss::kExpectedSite1Rva ||
            !site2_scan.unique() || site2_rva != uss::kExpectedSite2Rva) {
            LogLine("ERROR: AOB verification failed (non-unique or RVA mismatch). Refusing to install hooks.");
            return false;
        }

        // Bind runtime helpers BEFORE activating hooks.
        g_bindings.module_base = mod.module_base;
        g_bindings.module_end = mod.module_base + mod.image_size;
        g_bindings.addr_is_skill_equipped = mod.module_base + uss::kRvaIsSkillEquipped;
        g_bindings.addr_skill_profile = mod.module_base + uss::kRvaSkillProfile;
        g_bindings.fn_is_skill_learned =
            reinterpret_cast<uss::IsSkillLearnedFn>(mod.module_base + uss::kRvaIsSkillLearned);
        g_bindings.addr_res_manager = mod.module_base + uss::kRvaResManager;
        g_bindings.fn_get_parent_actor =
            reinterpret_cast<uss::GetParentActorFn>(mod.module_base + uss::kRvaGetParentActor);
        g_bindings.fn_get_actor_skill_comp =
            reinterpret_cast<uss::GetActorSkillCompFn>(mod.module_base + uss::kRvaGetActorSkillComp);
        g_bindings.fn_wep_type_to_skill_wep_id =
            reinterpret_cast<uss::WeaponTypeToSkillWepIdFn>(mod.module_base + uss::kRvaWeaponTypeToSkillWepId);
        g_bindings.fn_stance_to_idx =
            reinterpret_cast<uss::StanceToSkillStanceIdxFn>(mod.module_base + uss::kRvaStanceToSkillStanceIdx);
        g_bindings.fn_get_equipped_skill_from_buf =
            reinterpret_cast<uss::GetEquippedSkillFromBufFn>(mod.module_base + uss::kRvaGetEquippedSkillFromBuf);
        g_bindings.fn_get_skill_data_294 =
            reinterpret_cast<uss::GetSkillData294Fn>(mod.module_base + uss::kRvaGetSkillData294);

        const uintptr_t site1_addr = mod.module_base + site1_rva;
        const uintptr_t site2_addr = mod.module_base + site2_rva;

        auto hook1 = safetyhook::MidHook::create(site1_addr, &Site1MidHookCallback);
        if (!hook1.has_value()) {
            LogLine("ERROR: SafetyHookMid failed on Site 1 (0x%llX).", static_cast<unsigned long long>(site1_addr));
            return false;
        }
        g_hook_site1 = std::move(*hook1);

        auto hook2 = safetyhook::MidHook::create(site2_addr, &Site2MidHookCallback);
        if (!hook2.has_value()) {
            LogLine("ERROR: SafetyHookMid failed on Site 2 (0x%llX). Rolling back Site 1.",
                static_cast<unsigned long long>(site2_addr));
            ResetAllHooks();
            return false;
        }
        g_hook_site2 = std::move(*hook2);
        if (!uss::InstallSkillMenu(mod, &LogLine)) {
            LogLine("ERROR: Could not install canonical skill menu filters. Rolling back.");
            ResetAllHooks();
            return false;
        }
        LogLine("Canonical skill menu enabled (two directories, availability, two candidate lists).");
        if (uss::katana22::StaffEnabled()) {
            if (!uss::staff_ui::Install(mod, &LogLine)) {
                LogLine("[SamuraiStaff] paired staff adapter unavailable. New category stays inactive.");
            }
        } else {
            LogLine("[SamuraiStaff] not active in mode %s; 53 staff UI/1EB hooks skipped.",
                    uss::katana22::ModeName(pair_mode));
        }
        LogLine("Samurai directory scrolling enabled (2 fixed, 37 scrolling, 1 offscreen).");
        if (!g_config.skill_scroll) {
            LogLine("Skill menu scrolling disabled in INI.");
        } else if (uss::InstallSkillScroll(mod)) {
            LogLine("Skill menu scrolling enabled (10 visible rows).");
        } else {
            LogLine("WARNING: Skill menu scrolling unavailable. Keeping native UI and slot filters.");
        }

        LogLine("Hook Site 1 installed at 0x%llX (RVA 0x%08X).",
            static_cast<unsigned long long>(site1_addr), site1_rva);
        LogLine("Hook Site 2 installed at 0x%llX (RVA 0x%08X).",
            static_cast<unsigned long long>(site2_addr), site2_rva);
        LogLine("%s v%s initialized successfully.", kPluginName, kPluginVersion);
        return true;
    } catch (...) {
        ResetAllHooks();
        LogLine("ERROR: Unhandled exception during initialization. Rolled back hooks.");
        return false;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_self_module = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (lpReserved == nullptr) {
            ResetAllHooks();
            CloseLogFile();
        }
    }
    return TRUE;
}
