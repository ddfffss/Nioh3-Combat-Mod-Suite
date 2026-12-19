#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"

#include "action01.hpp"
#include "ini_sync.hpp"
#include "inspect_logs.hpp"
#include "lfmb.hpp"
#include "pkg_rdb.hpp"
#include "save_backup.hpp"
#include "sha256.hpp"
#include "vanilla_pins.hpp"
#include "win_util.hpp"
#include "zlib_wrap.hpp"

namespace n3 {

struct Selection {
    std::string language = "auto";
    bool active_slots = true;
    std::string dash_skates_mode = "full";
    std::string dash_tracking_mode = "strong_heavy";
    bool combat_iai01 = true;
    bool combat_recoil2 = true;
    bool combat_preinput = true;
    bool combat_guard_dash = true;
    bool ki_pulse_sound = true;
    bool ki_pulse_visual = true;
    std::string human_down = "v5";
    bool yokai_suite = true;
    bool style_meter = true;
    bool living99_observe = false;
    bool katana_d12 = false;
    bool samurai_splitstaff = false;
    std::string perf_opt_mode = "off";

    nlohmann::json to_json() const {
        return {
            {"schema_version", "2.0.0"},
            {"language", language},
            {"features", {
                {"active_slots", active_slots},
                {"dash_skates_mode", dash_skates_mode},
                {"dash_tracking_mode", dash_tracking_mode},
                {"combat_iai01", combat_iai01},
                {"combat_recoil2", combat_recoil2},
                {"combat_preinput", combat_preinput},
                {"combat_guard_dash", combat_guard_dash},
                {"ki_pulse_sound", ki_pulse_sound},
                {"ki_pulse_visual", ki_pulse_visual},
                {"human_down", human_down},
                {"yokai_suite", yokai_suite},
                {"style_meter", style_meter},
                {"living99_observe", living99_observe},
                {"katana_d12", katana_d12},
                {"samurai_splitstaff", samurai_splitstaff},
                {"perf_opt_mode", perf_opt_mode}
            }}
        };
    }

    static bool parse(const nlohmann::json& j, Selection& out, std::string& err, int& err_code) {
        if (!j.is_object() || j.value("schema_version", "") != "2.0.0") {
            err = "selection.json must have schema_version == \"2.0.0\"";
            err_code = 12;
            return false;
        }
        out.language = j.value("language", "auto");
        if (out.language != "zh" && out.language != "en" && out.language != "auto") {
            err = "Invalid selection.language: " + out.language;
            err_code = 12;
            return false;
        }
        if (!j.contains("features") || !j.at("features").is_object()) {
            err = "selection.json missing features object";
            err_code = 12;
            return false;
        }
        const auto& f = j.at("features");
        auto req_bool = [&](const char* k, bool& dst) -> bool {
            if (!f.contains(k) || !f.at(k).is_boolean()) {
                err = std::string("selection.features.") + k + " must be boolean";
                err_code = 12;
                return false;
            }
            dst = f.at(k).get<bool>();
            return true;
        };
        auto req_str = [&](const char* k, std::string& dst, const std::vector<std::string>& allowed) -> bool {
            if (!f.contains(k) || !f.at(k).is_string()) {
                err = std::string("selection.features.") + k + " must be string";
                err_code = 12;
                return false;
            }
            dst = f.at(k).get<std::string>();
            if (std::find(allowed.begin(), allowed.end(), dst) == allowed.end()) {
                err = std::string("Invalid selection.features.") + k + ": " + dst;
                err_code = 12;
                return false;
            }
            return true;
        };

        if (!req_bool("active_slots", out.active_slots) ||
            !req_str("dash_skates_mode", out.dash_skates_mode, {"full", "balanced", "off"}) ||
            !req_str("dash_tracking_mode", out.dash_tracking_mode, {"strong_heavy", "low_all", "vanilla_all"}) ||
            !req_bool("combat_iai01", out.combat_iai01) ||
            !req_bool("combat_recoil2", out.combat_recoil2) ||
            !req_bool("combat_preinput", out.combat_preinput) ||
            !req_bool("combat_guard_dash", out.combat_guard_dash) ||
            !req_bool("ki_pulse_sound", out.ki_pulse_sound) ||
            !req_bool("ki_pulse_visual", out.ki_pulse_visual) ||
            !req_str("human_down", out.human_down, {"v5", "v4", "off"}) ||
            !req_bool("yokai_suite", out.yokai_suite) ||
            !req_bool("style_meter", out.style_meter) ||
            !req_bool("living99_observe", out.living99_observe) ||
            !req_bool("katana_d12", out.katana_d12) ||
            !req_bool("samurai_splitstaff", out.samurai_splitstaff)) {
            return false;
        }
        // Optional perf_opt_mode (defaults to "off" for backward-compatible selection JSONs)
        if (f.contains("perf_opt_mode")) {
            if (!req_str("perf_opt_mode", out.perf_opt_mode,
                         {"ExtremeHQ", "BalancedHQ", "PureArch", "Performance", "off"})) {
                return false;
            }
        } else {
            out.perf_opt_mode = "off";
        }
        if ((out.katana_d12 || out.samurai_splitstaff) && !out.active_slots) {
            err = "Dependency violation: katana_d12 and samurai_splitstaff require active_slots == true.";
            err_code = 12;
            return false;
        }
        return true;
    }
};

struct VanillaDirAudit {
    bool dir_exists = false;
    bool all_valid = false;
    size_t verified_count = 0;
    std::vector<std::string> missing_files;
    std::vector<std::string> mismatched_files;
};

static bool can_migrate_from_v301_backup(const fs::path& game_dir) {
    std::error_code ec;
    fs::path legacy_dir = game_dir / path_from_utf8(kLegacyV301BackupDirName);
    if (!fs::exists(legacy_dir, ec) || !fs::is_directory(legacy_dir, ec)) return false;
    for (const auto& pin : kVanillaPinsV301) {
        fs::path src = (std::string(pin.rel_path) == "archive/archive_03.bin")
                           ? (game_dir / path_from_utf8(pin.rel_path))
                           : (legacy_dir / path_from_utf8(pin.rel_path));
        if (!fs::exists(src, ec) || !fs::is_regular_file(src, ec)) return false;
        std::string sha, err;
        uint64_t sz = 0;
        if (!sha256_file_stream(src, sha, sz, err) || sz != pin.size_bytes || sha != pin.sha256) {
            return false;
        }
    }
    return true;
}

static VanillaDirAudit audit_vanilla_files(const fs::path& root_dir) {
    VanillaDirAudit a;
    std::error_code ec;
    a.dir_exists = fs::exists(root_dir, ec) && fs::is_directory(root_dir, ec);
    if (!a.dir_exists) return a;
    for (const auto& pin : kVanillaPinsV301) {
        fs::path p = root_dir / path_from_utf8(pin.rel_path);
        if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec)) {
            a.missing_files.push_back(pin.rel_path);
            continue;
        }
        std::string sha;
        uint64_t sz = 0;
        std::string err;
        if (!sha256_file_stream(p, sha, sz, err) || sz != pin.size_bytes || sha != pin.sha256) {
            a.mismatched_files.push_back(pin.rel_path);
            continue;
        }
        ++a.verified_count;
    }
    a.all_valid = (a.verified_count == kVanillaPinsV301.size() &&
                   a.missing_files.empty() && a.mismatched_files.empty());
    return a;
}

static bool load_json_file(const fs::path& p, nlohmann::json& out, std::string& err) {
    std::vector<uint8_t> raw;
    if (!read_file_bytes(p, raw, err)) return false;
    try {
        out = nlohmann::json::parse(raw.begin(), raw.end());
        return true;
    } catch (const std::exception& ex) {
        err = "JSON parse error in " + path_to_utf8(p) + ": " + ex.what();
        return false;
    }
}

static bool verify_bank_file_entry(const fs::path& file_path, uint64_t expected_size,
                                   const std::string& expected_sha, std::string& err) {
    std::error_code ec;
    if (!fs::exists(file_path, ec) || !fs::is_regular_file(file_path, ec)) {
        err = "Missing bank file: " + path_to_utf8(file_path);
        return false;
    }
    std::string sha;
    uint64_t sz = 0;
    if (!sha256_file_stream(file_path, sha, sz, err)) return false;
    if (sz != expected_size || sha != to_upper_ascii(expected_sha)) {
        err = "Bank file integrity mismatch: " + path_to_utf8(file_path) +
              " (got " + std::to_string(sz) + "B / " + sha + ", expected " +
              std::to_string(expected_size) + "B / " + expected_sha + ")";
        return false;
    }
    return true;
}

static bool check_no_banned_brute_g1a(const fs::path& dir, std::string& err) {
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return true;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        std::string name = path_to_utf8(entry.path().filename());
        if (iequals_ascii(name, "0x14EF2B85.g1a")) {
            err = "Banned retired file present in YokaiMorph_V4_N2Port: " + path_to_utf8(entry.path());
            return false;
        }
    }
    return true;
}

static int run_verify_bank(const fs::path& bank_dir, nlohmann::json& result) {
    fs::path manifest_path = bank_dir / L"bank_manifest.json";
    nlohmann::json mj;
    std::string err;
    if (!load_json_file(manifest_path, mj, err)) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }
    if (mj.value("schema_version", "") != "2.0.0" ||
        mj.value("target_game_version", "") != kTargetGameVersion) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                  {"error", "bank_manifest.json schema_version/target_game_version mismatch"}};
        return 15;
    }
    if (!mj.contains("nioh3_exe") ||
        to_upper_ascii(mj.at("nioh3_exe").value("sha256", "")) != kNioh3ExeSha256) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                  {"error", "bank_manifest.json Nioh3.exe SHA-256 pin mismatch"}};
        return 15;
    }

    // Verify banned file absent under bank/mods/YokaiMorph_V4_N2Port
    if (!check_no_banned_brute_g1a(bank_dir / L"mods" / L"YokaiMorph_V4_N2Port", err)) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }

    size_t verified_packs = 0, verified_mods = 0, verified_plugins = 0, verified_assets = 0;
    if (mj.contains("packs") && mj.at("packs").is_object()) {
        for (auto it = mj.at("packs").begin(); it != mj.at("packs").end(); ++it) {
            fs::path p = bank_dir / path_from_utf8(it.key());
            if (!verify_bank_file_entry(p, it.value().at("size_bytes").get<uint64_t>(),
                                        it.value().at("sha256").get<std::string>(), err)) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                return 15;
            }
            ++verified_packs;
        }
    }
    if (mj.contains("managed_mods") && mj.at("managed_mods").is_object()) {
        for (auto it = mj.at("managed_mods").begin(); it != mj.at("managed_mods").end(); ++it) {
            const std::string& folder = it.key();
            for (const auto& item : it.value()) {
                std::string fname = item.at("file").get<std::string>();
                if (iequals_ascii(fname, "0x14EF2B85.g1a")) {
                    result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                              {"error", "Banned file 0x14EF2B85.g1a listed in bank_manifest.json"}};
                    return 15;
                }
                fs::path p = bank_dir / L"mods" / path_from_utf8(folder) / path_from_utf8(fname);
                if (!verify_bank_file_entry(p, item.at("size_bytes").get<uint64_t>(),
                                            item.at("sha256").get<std::string>(), err)) {
                    result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                    return 15;
                }
                ++verified_mods;
            }
        }
    }
    if (mj.contains("plugins") && mj.at("plugins").is_object()) {
        for (auto it = mj.at("plugins").begin(); it != mj.at("plugins").end(); ++it) {
            fs::path p = bank_dir / L"plugins" / path_from_utf8(it.key());
            if (!verify_bank_file_entry(p, it.value().at("size_bytes").get<uint64_t>(),
                                        it.value().at("sha256").get<std::string>(), err)) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                return 15;
            }
            ++verified_plugins;
        }
    }
    if (mj.contains("plugin_asset_dirs") && mj.at("plugin_asset_dirs").is_object()) {
        for (auto it = mj.at("plugin_asset_dirs").begin(); it != mj.at("plugin_asset_dirs").end(); ++it) {
            const std::string& folder = it.key();
            for (const auto& item : it.value()) {
                std::string fname = item.at("file").get<std::string>();
                fs::path p = bank_dir / L"plugins" / path_from_utf8(folder) / path_from_utf8(fname);
                if (!verify_bank_file_entry(p, item.at("size_bytes").get<uint64_t>(),
                                            item.at("sha256").get<std::string>(), err)) {
                    result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                    return 15;
                }
                ++verified_assets;
            }
        }
    }

    result = {
        {"ok", true},
        {"bank_dir", path_to_utf8(bank_dir)},
        {"verified_packs", verified_packs},
        {"verified_mods", verified_mods},
        {"verified_plugins", verified_plugins},
        {"verified_plugin_assets", verified_assets}
    };
    return 0;
}

static int run_inspect(const fs::path& game_dir, nlohmann::json& result) {
    std::error_code ec;
    if (!fs::exists(game_dir, ec) || !fs::is_directory(game_dir, ec)) {
        result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"},
                  {"error", "Game directory does not exist: " + path_to_utf8(game_dir)}};
        return 1;
    }

    bool running = is_nioh3_running();

    fs::path exe_path = game_dir / L"Nioh3.exe";
    bool exe_exists = fs::exists(exe_path, ec) && fs::is_regular_file(exe_path, ec);
    std::string exe_sha;
    uint64_t exe_sz = 0;
    bool version_match = false;
    if (exe_exists) {
        std::string herr;
        if (sha256_file_stream(exe_path, exe_sha, exe_sz, herr)) {
            version_match = (exe_sz == kNioh3ExeSize && exe_sha == kNioh3ExeSha256);
        }
    }

    fs::path backup_dir = game_dir / path_from_utf8(kBackupDirName);
    VanillaDirAudit backup_audit = audit_vanilla_files(backup_dir);
    VanillaDirAudit live_audit = audit_vanilla_files(game_dir);
    bool can_migrate_v301 = (!backup_audit.dir_exists && !live_audit.all_valid &&
                             can_migrate_from_v301_backup(game_dir));

    bool can_apply = false;
    nlohmann::json block_reason = nullptr;
    if (running) {
        block_reason = "game_running";
    } else if (!version_match) {
        block_reason = "version_mismatch";
    } else if (backup_audit.dir_exists && !backup_audit.all_valid) {
        block_reason = "backup_corrupted";
    } else if (!backup_audit.dir_exists && !live_audit.all_valid && !can_migrate_v301) {
        block_reason = "unrecognized_baseline";
    } else {
        can_apply = true;
    }

    fs::path dinput8 = game_dir / L"dinput8.dll";
    fs::path loose_dll = game_dir / L"plugins" / L"LooseFileLoader.dll";
    fs::path loose_ini = game_dir / L"plugins" / L"LooseFileLoader.ini";
    fs::path db_probe = game_dir / L"plugins" / L"DragonBladeProbe.dll";

    bool dinput8_exists = fs::exists(dinput8, ec);
    bool loose_exists = fs::exists(loose_dll, ec);

    nlohmann::json installed_state = nullptr;
    fs::path state_path = backup_dir / path_from_utf8(kStateFileName);
    if (fs::exists(state_path, ec)) {
        nlohmann::json st;
        std::string serr;
        if (load_json_file(state_path, st, serr)) installed_state = std::move(st);
    }

    result = {
        {"ok", true},
        {"target_game_version", kTargetGameVersion},
        {"game_dir", path_to_utf8(game_dir)},
        {"game_running", running},
        {"nioh3_exe", {
            {"exists", exe_exists},
            {"size_bytes", exe_sz},
            {"sha256", exe_sha.empty() ? nlohmann::json(nullptr) : nlohmann::json(exe_sha)},
            {"expected_sha256", kNioh3ExeSha256},
            {"version_match", version_match}
        }},
        {"backup", {
            {"dir", path_to_utf8(backup_dir)},
            {"exists", backup_audit.dir_exists},
            {"valid_vanilla", backup_audit.all_valid},
            {"verified_count", backup_audit.verified_count},
            {"expected_count", kVanillaPinsV301.size()},
            {"missing_files", backup_audit.missing_files},
            {"mismatched_files", backup_audit.mismatched_files}
        }},
        {"live_vanilla_clean", live_audit.all_valid},
        {"can_apply", can_apply},
        {"block_reason", block_reason},
        {"prerequisites", {
            {"dinput8_exists", dinput8_exists},
            {"dinput8_x64", dinput8_exists && is_valid_pe64_file(dinput8, true)},
            {"loose_loader_exists", loose_exists},
            {"loose_loader_x64", loose_exists && is_valid_pe64_file(loose_dll, true)},
            {"loose_ini_exists", fs::exists(loose_ini, ec)},
            {"vcredist_x64_present", is_vcredist_x64_present()},
            {"dragonblade_probe_present", fs::exists(db_probe, ec)}
        }},
        {"installed_state", installed_state},
        {"plugin_logs", inspect_all_plugin_logs(game_dir)}
    };
    return 0;
}

static bool remove_dir_if_exists(const fs::path& dir, std::string& err) {
    std::error_code ec;
    if (!fs::exists(dir, ec)) return true;
    fs::remove_all(dir, ec);
    if (ec) {
        err = "Failed removing directory " + path_to_utf8(dir) + ": " + ec.message();
        return false;
    }
    return true;
}

static bool remove_file_if_exists(const fs::path& p, std::string& err) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return true;
    fs::remove(p, ec);
    if (ec) {
        err = "Failed removing file " + path_to_utf8(p) + ": " + ec.message();
        return false;
    }
    return true;
}

static const std::array<const char*, 5> kManagedModFolders = {{
    "DragonBlade independent model bindings (research)",
    "Katana_D3",
    "YokaiMorph_V4_N2Port",
    "ModSuite_KiPulseSound",
    "ModSuite_KiPulseVisual"
}};

static const std::array<const char*, 5> kManagedPluginFiles = {{
    "UnrestrictedSkillSlots.dll",
    "YokaiMorphRevival.dll",
    "YokaiMorphRevival_soul_cores_84.json",
    "SenshinGP.dll",
    "Nioh3PerfOpt.dll"
}};

static bool has_other_third_party_plugin_dlls(const fs::path& plugins_dir) {
    std::error_code ec;
    if (!fs::exists(plugins_dir, ec) || !fs::is_directory(plugins_dir, ec)) return false;
    for (const auto& entry : fs::directory_iterator(plugins_dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::string name = path_to_utf8(entry.path().filename());
        std::string ext = path_to_utf8(entry.path().extension());
        if (!iequals_ascii(ext, ".dll")) continue;
        bool is_managed = false;
        for (const char* mf : kManagedPluginFiles) {
            if (iequals_ascii(name, mf)) { is_managed = true; break; }
        }
        if (!is_managed) return true;
    }
    return false;
}

static int run_restore(const fs::path& game_dir, nlohmann::json& result) {
    const uint64_t t0 = ::GetTickCount64();
    if (is_nioh3_running()) {
        result = {{"ok", false}, {"error_code", "ERR_GAME_RUNNING"},
                  {"error", "Nioh3.exe is running; close the game before restoring vanilla files."}};
        return 10;
    }

    fs::path backup_dir = game_dir / path_from_utf8(kBackupDirName);
    VanillaDirAudit audit = audit_vanilla_files(backup_dir);
    if (!audit.dir_exists || !audit.all_valid) {
        result = {{"ok", false}, {"error_code", "ERR_BACKUP_INVALID"},
                  {"backup_dir", path_to_utf8(backup_dir)},
                  {"verified_count", audit.verified_count},
                  {"missing_files", audit.missing_files},
                  {"mismatched_files", audit.mismatched_files},
                  {"error", "Vanilla v3.0.2.0 backup is missing or corrupted; refusing partial restore."}};
        return 14;
    }

    // Read previous manager state (to check if dinput8.dll was installed by manager)
    bool installed_dinput8 = false;
    fs::path state_path = backup_dir / path_from_utf8(kStateFileName);
    {
        std::error_code ec;
        if (fs::exists(state_path, ec)) {
            nlohmann::json st;
            std::string serr;
            if (load_json_file(state_path, st, serr)) {
                installed_dinput8 = st.value("installed_dinput8_by_manager", false);
            }
        }
    }

    std::string err;
    nlohmann::json restored_files = nlohmann::json::array();
    for (const auto& pin : kVanillaPinsV301) {
        fs::path src = backup_dir / path_from_utf8(pin.rel_path);
        fs::path dst = game_dir / path_from_utf8(pin.rel_path);
        std::string cur_sha;
        uint64_t cur_sz = 0;
        std::string ignore_err;
        if (sha256_file_stream(dst, cur_sha, cur_sz, ignore_err) &&
            cur_sz == pin.size_bytes && cur_sha == pin.sha256) {
            restored_files.push_back(pin.rel_path);
            continue;
        }
        std::string actual_sha;
        uint64_t sz = 0;
        if (!atomic_copy_file_verified(src, dst, pin.sha256, actual_sha, sz, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        restored_files.push_back(pin.rel_path);
    }

    // Remove custom fdata
    if (!remove_file_if_exists(game_dir / L"package" / path_from_utf8(kCustomFdataName), err)) {
        result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
        return 22;
    }

    // Remove ONLY managed plugin files & YokaiMorphRevival_assets (strictly preserve INIs, loadout.json, LooseFileLoader, logs!)
    fs::path plugins_dir = game_dir / L"plugins";
    nlohmann::json removed_items = nlohmann::json::array();
    for (const char* pf : kManagedPluginFiles) {
        fs::path p = plugins_dir / path_from_utf8(pf);
        std::error_code ec;
        if (fs::exists(p, ec)) {
            if (!remove_file_if_exists(p, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            removed_items.push_back(std::string("plugins/") + pf);
        }
    }
    {
        fs::path assets_dir = plugins_dir / L"YokaiMorphRevival_assets";
        std::error_code ec;
        if (fs::exists(assets_dir, ec)) {
            if (!remove_dir_if_exists(assets_dir, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            removed_items.push_back("plugins/YokaiMorphRevival_assets");
        }
    }

    // Remove ONLY the 5 managed mods/ folders (preserve all unrelated user mods!)
    fs::path mods_dir = game_dir / L"mods";
    for (const char* mf : kManagedModFolders) {
        fs::path p = mods_dir / path_from_utf8(mf);
        std::error_code ec;
        if (fs::exists(p, ec)) {
            if (!remove_dir_if_exists(p, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            removed_items.push_back(std::string("mods/") + mf);
        }
    }

    // Remove dinput8.dll ONLY if installed by manager AND no other third-party plugin DLLs remain
    if (installed_dinput8 && !has_other_third_party_plugin_dlls(plugins_dir)) {
        fs::path din = game_dir / L"dinput8.dll";
        std::error_code ec;
        if (fs::exists(din, ec)) {
            if (!remove_file_if_exists(din, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            removed_items.push_back("dinput8.dll");
            installed_dinput8 = false;
        }
    }

    // Verify final live game dir is 20/20 clean vanilla
    VanillaDirAudit post_audit = audit_vanilla_files(game_dir);
    if (!post_audit.all_valid) {
        result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"},
                  {"error", "Post-restore vanilla verification failed."},
                  {"missing_files", post_audit.missing_files},
                  {"mismatched_files", post_audit.mismatched_files}};
        return 22;
    }

    nlohmann::json new_state = {
        {"schema_version", "2.0.0"},
        {"mode", "vanilla_restored"},
        {"updated_utc", utc_now_iso8601()},
        {"installed_dinput8_by_manager", installed_dinput8}
    };
    std::string st_txt = new_state.dump(2) + "\n";
    std::string st_sha;
    if (!atomic_write_bytes(state_path, reinterpret_cast<const uint8_t*>(st_txt.data()),
                            st_txt.size(), st_sha, err)) {
        result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
        return 22;
    }

    result = {
        {"ok", true},
        {"game_dir", path_to_utf8(game_dir)},
        {"restored_vanilla_count", restored_files.size()},
        {"removed_managed_items", removed_items},
        {"preserved_user_configs", {
            "plugins/YokaiMorphRevival.ini",
            "plugins/YokaiMorphRevival_loadout.json",
            "plugins/UnrestrictedSkillSlots.ini",
            "plugins/Nioh3PerfOpt.ini",
            "plugins/Nioh3PerfOpt_pso.cache",
            "plugins/LooseFileLoader.dll",
            "plugins/LooseFileLoader.ini"
        }},
        {"elapsed_ms", ::GetTickCount64() - t0}
    };
    return 0;
}

static int run_apply(const fs::path& game_dir, const fs::path& selection_path,
                     const fs::path& bank_dir, const fs::path& prereq_dir,
                     const fs::path& vanilla_fdata_override, bool allow_missing_loose,
                     nlohmann::json& result) {
    const uint64_t t0 = ::GetTickCount64();
    std::string err;

    // 1. Parse & validate selection.json
    nlohmann::json sel_json;
    if (!load_json_file(selection_path, sel_json, err)) {
        result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", err}};
        return 1;
    }
    Selection sel;
    int sel_ec = 12;
    if (!Selection::parse(sel_json, sel, err, sel_ec)) {
        result = {{"ok", false}, {"error_code", "ERR_DEPENDENCY_VIOLATION"}, {"error", err}};
        return sel_ec;
    }

    // 2. Update Protection Gate: process check & Nioh3.exe SHA-256 == v3.0.1.0
    if (is_nioh3_running()) {
        result = {{"ok", false}, {"error_code", "ERR_GAME_RUNNING"},
                  {"error", "Nioh3.exe is currently running; close the game before applying mods."}};
        return 10;
    }
    {
        fs::path exe_path = game_dir / L"Nioh3.exe";
        std::string exe_sha;
        uint64_t exe_sz = 0;
        if (!sha256_file_stream(exe_path, exe_sha, exe_sz, err) ||
            exe_sz != kNioh3ExeSize || exe_sha != kNioh3ExeSha256) {
            result = {{"ok", false}, {"error_code", "ERR_VERSION_MISMATCH"},
                      {"actual_sha256", exe_sha},
                      {"expected_sha256", kNioh3ExeSha256},
                      {"error", "Update Protection: Nioh3.exe does not match Steam v3.0.2.0; write refused."}};
            return 11;
        }
    }

    // 3. Load bank_manifest.json & helper to verify any bank file on read
    nlohmann::json bank_manifest;
    if (!load_json_file(bank_dir / L"bank_manifest.json", bank_manifest, err)) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }
    if (bank_manifest.value("schema_version", "") != "2.0.0" ||
        bank_manifest.value("target_game_version", "") != kTargetGameVersion) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                  {"error", "bank_manifest.json schema/version mismatch"}};
        return 15;
    }
    if (!check_no_banned_brute_g1a(bank_dir / L"mods" / L"YokaiMorph_V4_N2Port", err)) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }

    auto verify_bank_pack = [&](const std::string& rel, fs::path& out_path) -> bool {
        if (!bank_manifest.contains("packs") || !bank_manifest.at("packs").contains(rel)) {
            err = "Pack not registered in bank_manifest.json: " + rel;
            return false;
        }
        const auto& meta = bank_manifest.at("packs").at(rel);
        out_path = bank_dir / path_from_utf8(rel);
        return verify_bank_file_entry(out_path, meta.at("size_bytes").get<uint64_t>(),
                                      meta.at("sha256").get<std::string>(), err);
    };
    auto verify_bank_plugin = [&](const std::string& name, fs::path& out_path) -> bool {
        if (!bank_manifest.contains("plugins") || !bank_manifest.at("plugins").contains(name)) {
            err = "Plugin not registered in bank_manifest.json: " + name;
            return false;
        }
        const auto& meta = bank_manifest.at("plugins").at(name);
        out_path = bank_dir / L"plugins" / path_from_utf8(name);
        return verify_bank_file_entry(out_path, meta.at("size_bytes").get<uint64_t>(),
                                      meta.at("sha256").get<std::string>(), err);
    };

    // 4. Verify or create archive_backup_v3.02_vanilla (Update Protection baseline gate!)
    fs::path backup_dir = game_dir / path_from_utf8(kBackupDirName);
    VanillaDirAudit b_audit = audit_vanilla_files(backup_dir);
    bool created_backup_now = false;
    if (b_audit.dir_exists) {
        if (!b_audit.all_valid) {
            result = {{"ok", false}, {"error_code", "ERR_BACKUP_INVALID"},
                      {"missing_files", b_audit.missing_files},
                      {"mismatched_files", b_audit.mismatched_files},
                      {"error", "Existing archive_backup_v3.02_vanilla is incomplete or corrupted."}};
            return 14;
        }
    } else {
        VanillaDirAudit l_audit = audit_vanilla_files(game_dir);
        bool migrate_v301 = (!l_audit.all_valid && can_migrate_from_v301_backup(game_dir));
        if (!l_audit.all_valid && !migrate_v301) {
            result = {{"ok", false}, {"error_code", "ERR_UNRECOGNIZED_BASELINE"},
                      {"missing_files", l_audit.missing_files},
                      {"mismatched_files", l_audit.mismatched_files},
                      {"error", "No vanilla backup exists and live game files do not match clean Steam v3.0.2.0; verify game files in Steam first."}};
            return 13;
        }
        // Create clean verified v3.0.2.0 backup now (either from live clean dir, or
        // seamlessly migrated from verified v3.0.1.0 backup + live clean v3.0.2.0 archive_03.bin)
        fs::path legacy_v301 = game_dir / path_from_utf8(kLegacyV301BackupDirName);
        nlohmann::json bm_files = nlohmann::json::array();
        for (const auto& pin : kVanillaPinsV301) {
            fs::path src = (migrate_v301 && std::string(pin.rel_path) != "archive/archive_03.bin")
                               ? (legacy_v301 / path_from_utf8(pin.rel_path))
                               : (game_dir / path_from_utf8(pin.rel_path));
            fs::path dst = backup_dir / path_from_utf8(pin.rel_path);
            std::string sha;
            uint64_t sz = 0;
            if (!atomic_copy_file_verified(src, dst, pin.sha256, sha, sz, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            bm_files.push_back({{"rel_path", pin.rel_path}, {"size_bytes", sz}, {"sha256", sha}});
        }
        nlohmann::json bman = {
            {"schema_version", "2.0.0"},
            {"target_game_version", kTargetGameVersion},
            {"created_utc", utc_now_iso8601()},
            {"nioh3_exe_sha256", kNioh3ExeSha256},
            {"files", bm_files}
        };
        std::string bman_txt = bman.dump(2) + "\n";
        std::string bman_sha;
        if (!atomic_write_bytes(backup_dir / L"vanilla_backup_manifest.json",
                                reinterpret_cast<const uint8_t*>(bman_txt.data()),
                                bman_txt.size(), bman_sha, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        created_backup_now = true;
    }

    // 5. Determine DLL & Prerequisite needs BEFORE composing/writing
    const bool need_uss = sel.active_slots;
    const bool need_ymr = sel.yokai_suite || sel.style_meter || sel.living99_observe;
    const bool need_senshin = sel.katana_d12;
    const bool need_perf_opt = (sel.perf_opt_mode != "off");
    const bool need_loose = sel.yokai_suite || sel.katana_d12 || sel.ki_pulse_sound || sel.ki_pulse_visual;
    const bool need_dinput8 = need_uss || need_ymr || need_senshin || need_perf_opt || need_loose;
    const bool experimental_active = sel.katana_d12 || sel.samurai_splitstaff;

    // Load previous state to track whether dinput8.dll was installed by manager
    bool prev_installed_dinput8 = false;
    fs::path state_path = backup_dir / path_from_utf8(kStateFileName);
    {
        std::error_code ec;
        if (fs::exists(state_path, ec)) {
            nlohmann::json st;
            std::string serr;
            if (load_json_file(state_path, st, serr)) {
                prev_installed_dinput8 = st.value("installed_dinput8_by_manager", false);
            }
        }
    }

    // Pre-check dinput8.dll & LooseFileLoader.dll
    fs::path live_dinput8 = game_dir / L"dinput8.dll";
    fs::path prereq_dinput8;
    bool will_install_dinput8 = false;
    {
        std::error_code ec;
        if (need_dinput8) {
            if (fs::exists(live_dinput8, ec)) {
                if (!is_valid_pe64_file(live_dinput8, true)) {
                    result = {{"ok", false}, {"error_code", "ERR_PREREQ_MISSING"},
                              {"error", "Existing dinput8.dll in game dir is not a valid x64 PE DLL."}};
                    return 16;
                }
            } else {
                if (prereq_dir.empty()) {
                    result = {{"ok", false}, {"error_code", "ERR_PREREQ_MISSING"},
                              {"error", "dinput8.dll is required for selected features but --prereq-dir was not supplied."}};
                    return 16;
                }
                prereq_dinput8 = prereq_dir / L"dinput8.dll";
                if (!fs::exists(prereq_dinput8, ec) || !is_valid_pe64_file(prereq_dinput8, true)) {
                    result = {{"ok", false}, {"error_code", "ERR_PREREQ_MISSING"},
                              {"error", "Valid x64 dinput8.dll not found in --prereq-dir: " + path_to_utf8(prereq_dinput8)}};
                    return 16;
                }
                will_install_dinput8 = true;
            }
        }
    }

    fs::path live_loose_dll = game_dir / L"plugins" / L"LooseFileLoader.dll";
    fs::path live_loose_ini = game_dir / L"plugins" / L"LooseFileLoader.ini";
    fs::path prereq_loose_dll, prereq_loose_ini;
    bool will_install_loose_dll = false;
    bool will_install_loose_ini = false;
    bool loose_loader_present = false;
    nlohmann::json warnings = nlohmann::json::array();
    {
        std::error_code ec;
        if (fs::exists(live_loose_dll, ec)) {
            if (!is_valid_pe64_file(live_loose_dll, true)) {
                result = {{"ok", false}, {"error_code", "ERR_PREREQ_MISSING"},
                          {"error", "Existing plugins/LooseFileLoader.dll is not a valid x64 PE DLL."}};
                return 16;
            }
            loose_loader_present = true;
        } else if (need_loose && !prereq_dir.empty()) {
            fs::path cand = prereq_dir / L"LooseFileLoader.dll";
            if (fs::exists(cand, ec) && is_valid_pe64_file(cand, true)) {
                prereq_loose_dll = cand;
                will_install_loose_dll = true;
                loose_loader_present = true;
            }
        }
        if (loose_loader_present && !fs::exists(live_loose_ini, ec) && !prereq_dir.empty()) {
            fs::path cand_ini = prereq_dir / L"LooseFileLoader.ini";
            if (fs::exists(cand_ini, ec)) {
                prereq_loose_ini = cand_ini;
                will_install_loose_ini = true;
            }
        }
        if (need_loose && !loose_loader_present) {
            if (!allow_missing_loose) {
                warnings.push_back("LooseFileLoader.dll not installed; loose-file mods (YokaiMorph_V4_N2Port, Katana_D3, KiPulseSound/Visual) will not load until LooseFileLoader.dll is installed.");
            } else {
                warnings.push_back("LooseFileLoader.dll not installed (--allow-missing-loose active).");
            }
        }
    }

    // -------------------------------------------------------------------------
    // 6. Compose ALL 6 archives in memory from clean vanilla backup
    // -------------------------------------------------------------------------
    auto load_pack_into_overrides = [&](const std::string& pack_rel, uint32_t vol,
                                        std::map<uint32_t, LfmbEntryOverride>& ov_map,
                                        int& out_ec) -> bool {
        fs::path pp;
        if (!verify_bank_pack(pack_rel, pp)) { out_ec = 15; return false; }
        N3LfmbPack pk;
        if (!parse_n3lfmb_pack(pp, vol, pk, err)) { out_ec = 21; return false; }
        for (auto& r : pk.records) {
            LfmbEntryOverride ov;
            ov.raw_payload = std::move(r.raw_payload);
            ov.target_is_compressed = r.target_is_compressed;
            ov.is_append = (r.op == 1);
            ov.lfmo_path = std::move(r.lfmo_path);
            ov_map[r.entry_index] = std::move(ov);
        }
        return true;
    };

    // --- 6A. archive_01 ---
    std::map<uint32_t, LfmbEntryOverride> ov_01;
    LfmbArchiveData van_01;
    std::vector<uint8_t> van_lfmo_01;
    {
        std::vector<uint8_t> raw01;
        if (!read_file_bytes(backup_dir / L"archive" / L"archive_01.bin", raw01, err) ||
            !van_01.parse(std::move(raw01), err) ||
            !read_file_bytes(backup_dir / L"archive" / L"lfm_order_01.bin", van_lfmo_01, err)) {
            result = {{"ok", false}, {"error_code", "ERR_BACKUP_INVALID"}, {"error", err}};
            return 14;
        }
    }

    int load_ec = 21;
    const std::string weapon_base_id =
        std::string(sel.active_slots ? "a1_" : "a0_") + sel.dash_skates_mode;
    if (!( !sel.active_slots && sel.dash_skates_mode == "off" )) {
        if (!load_pack_into_overrides("a01/weapons_" + weapon_base_id + ".n3lfmb", 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
    }
    if (sel.katana_d12) {
        if (!load_pack_into_overrides("a01/katana_d12_a1_" + sel.dash_skates_mode + ".n3lfmb", 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
    }

    // Apply combat_ops.json (canonical order: iai01 -> recoil2 -> preinput -> guard_dash)
    const bool any_combat = sel.combat_iai01 || sel.combat_recoil2 ||
                            sel.combat_preinput || sel.combat_guard_dash;
    if (any_combat) {
        fs::path cops_path;
        if (!verify_bank_pack("a01/combat_ops.json", cops_path)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
        nlohmann::json cops;
        if (!load_json_file(cops_path, cops, err) || !cops.contains("bases") || !cops.at("bases").is_object()) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"},
                      {"error", err.empty() ? "Invalid combat_ops.json" : err}};
            return 21;
        }
        const auto& bases = cops.at("bases");
        const std::string katana_base_id = sel.katana_d12
            ? ("katana_d12_a1_" + sel.dash_skates_mode) : weapon_base_id;

        const std::array<std::pair<const char*, bool>, 4> combat_order = {{
            {"combat_iai01",      sel.combat_iai01},
            {"combat_recoil2",    sel.combat_recoil2},
            {"combat_preinput",   sel.combat_preinput},
            {"combat_guard_dash", sel.combat_guard_dash}
        }};

        // Collect all entry_ops to run per feature in canonical order
        for (const auto& [feat_name, enabled] : combat_order) {
            if (!enabled) continue;
            // Apply for weapon_base_id (skipping 446 if katana_d12 uses katana_base_id)
            auto apply_from_base = [&](const std::string& bid, bool only_446, bool skip_446) -> bool {
                if (!bases.contains(bid)) return true;
                const auto& bobj = bases.at(bid);
                if (!bobj.contains(feat_name) || !bobj.at(feat_name).is_array()) return true;
                for (const auto& eop : bobj.at(feat_name)) {
                    uint32_t eidx = eop.at("entry_idx").get<uint32_t>();
                    if (only_446 && eidx != 446u) continue;
                    if (skip_446 && eidx == 446u) continue;
                    if (!ov_01.count(eidx)) {
                        LfmbEntryOverride base_ov;
                        if (!van_01.decompress_entry(eidx, base_ov.raw_payload, err)) return false;
                        base_ov.target_is_compressed = 0xFF;
                        base_ov.is_append = false;
                        ov_01[eidx] = std::move(base_ov);
                    }
                    WeaponAction01 wa;
                    if (!wa.parse(ov_01[eidx].raw_payload, err)) return false;
                    if (!wa.apply_combat_entry_ops(eop, err)) return false;
                    bool preserve = eop.value("preserve_state_blen", true);
                    std::vector<uint8_t> rebuilt;
                    if (!wa.to_bytes(preserve, true, rebuilt, err)) return false;
                    ov_01[eidx].raw_payload = std::move(rebuilt);
                }
                return true;
            };
            if (!apply_from_base(weapon_base_id, false, sel.katana_d12)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            if (sel.katana_d12 && !apply_from_base(katana_base_id, true, false)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
        }
    }

    // Apply dash_tracking.json (ONLY when dash_skates_mode != "off")
    if (sel.dash_skates_mode != "off") {
        fs::path dt_path;
        if (!verify_bank_pack("a01/dash_tracking.json", dt_path)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
        nlohmann::json dtj;
        if (!load_json_file(dt_path, dtj, err) || !dtj.contains("entries") || !dtj.at("entries").is_array()) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"},
                      {"error", err.empty() ? "Invalid dash_tracking.json" : err}};
            return 21;
        }
        const size_t offset_s1 = dtj.value("offset_in_sec1", static_cast<size_t>(0x130u));
        const size_t patch_sz = dtj.value("patch_size", static_cast<size_t>(30u));

        // Group tracking entries by archive_01 entry_idx
        std::map<uint32_t, std::vector<const nlohmann::json*>> by_entry;
        for (const auto& item : dtj.at("entries")) {
            by_entry[item.at("entry_idx").get<uint32_t>()].push_back(&item);
        }
        for (const auto& [eidx, items] : by_entry) {
            if (!ov_01.count(eidx)) {
                LfmbEntryOverride base_ov;
                if (!van_01.decompress_entry(eidx, base_ov.raw_payload, err)) {
                    result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                    return 21;
                }
                ov_01[eidx] = std::move(base_ov);
            }
            WeaponAction01 wa;
            if (!wa.parse(ov_01[eidx].raw_payload, err)) {
                result = {{"ok", false}, {"error_code", "ERR_ACTION01_VALIDATION_FAILED"},
                          {"entry_idx", eidx}, {"error", err}};
                return 20;
            }
            for (const nlohmann::json* item : items) {
                size_t si = item->at("state_idx").get<size_t>();
                uint16_t code = 0;
                if (!WeaponAction01::parse_u16_hex_or_int(item->at("action_code"), code)) {
                    result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"},
                              {"error", "Invalid action_code in dash_tracking.json"}};
                    return 21;
                }
                std::vector<uint8_t> curve;
                if (!item->contains(sel.dash_tracking_mode) ||
                    !parse_hex_bytes(item->at(sel.dash_tracking_mode).get<std::string>(), curve) ||
                    curve.size() != patch_sz) {
                    result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"},
                              {"error", "Invalid tracking hex in dash_tracking.json"}};
                    return 21;
                }
                if (!wa.apply_dash_tracking_entry(si, code, offset_s1, curve, err)) {
                    result = {{"ok", false}, {"error_code", "ERR_ACTION01_VALIDATION_FAILED"},
                              {"entry_idx", eidx}, {"error", err}};
                    return 20;
                }
            }
            std::vector<uint8_t> rebuilt;
            if (!wa.to_bytes(true, true, rebuilt, err)) {
                result = {{"ok", false}, {"error_code", "ERR_ACTION01_VALIDATION_FAILED"},
                          {"entry_idx", eidx}, {"error", err}};
                return 20;
            }
            ov_01[eidx].raw_payload = std::move(rebuilt);
        }
    }

    // Orthogonal archive_01 packs: common307, yokai_84, human_down, splitstaff_append
    if (sel.active_slots || sel.yokai_suite) {
        std::string c307 = std::string("a01/common307_a") + (sel.active_slots ? "1" : "0") +
                           "_y" + (sel.yokai_suite ? "1" : "0") + ".n3lfmb";
        if (!load_pack_into_overrides(c307, 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
    }
    if (sel.yokai_suite) {
        if (!load_pack_into_overrides("a01/yokai_84.n3lfmb", 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
    }
    if (sel.human_down == "v5" || sel.human_down == "v4") {
        if (!load_pack_into_overrides("a01/human_v5.n3lfmb", 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
        if (sel.human_down == "v4") {
            if (!load_pack_into_overrides("a01/human_v4_delta.n3lfmb", 1, ov_01, load_ec)) {
                result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
                return load_ec;
            }
        }
    }
    if (sel.samurai_splitstaff) {
        if (!load_pack_into_overrides("a01/splitstaff_append.n3lfmb", 1, ov_01, load_ec)) {
            result = {{"ok", false}, {"error_code", load_ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
            return load_ec;
        }
    }

    // MANDATORY BUILT-IN WeaponAction01 SAFETY GATE BEFORE TOUCHING DISK!
    uint32_t a01_tables_checked = 0;
    uint32_t max_sum_list1 = 0;
    uint32_t max_sum_list1_entry = 0;
    for (const auto& [eidx, ov] : ov_01) {
        if (!WeaponAction01::looks_like_action01(ov.raw_payload)) continue;
        WeaponAction01 wa;
        if (!wa.parse(ov.raw_payload, err)) {
            result = {{"ok", false}, {"error_code", "ERR_ACTION01_VALIDATION_FAILED"},
                      {"entry_idx", eidx}, {"error", "archive_01[" + std::to_string(eidx) + "] parse: " + err}};
            return 20;
        }
        WeaponActionValidation v = wa.validate(true);
        if (!v.ok) {
            result = {{"ok", false}, {"error_code", "ERR_ACTION01_VALIDATION_FAILED"},
                      {"entry_idx", eidx}, {"sum_list1", v.sum_list1},
                      {"error", "archive_01[" + std::to_string(eidx) + "] validation: " + v.error}};
            return 20;
        }
        ++a01_tables_checked;
        if (v.sum_list1 > max_sum_list1) {
            max_sum_list1 = v.sum_list1;
            max_sum_list1_entry = eidx;
        }
    }

    // Build archive_01 bundle if non-empty
    bool has_built_01 = !ov_01.empty();
    BuiltLfmbBundle built_01;
    if (has_built_01 && !build_patched_lfmb(van_01, van_lfmo_01, ov_01, built_01, err)) {
        result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
        return 21;
    }

    // Helper for volumes 02, 03, 06, 08, 17
    struct BuiltVolPlan {
        const char* vol_str = "";
        bool modified = false;
        BuiltLfmbBundle bundle;
    };
    auto compose_simple_vol = [&](const char* vol_str, uint32_t vol_num,
                                  const std::vector<std::string>& pack_rels,
                                  BuiltVolPlan& plan) -> int {
        plan.vol_str = vol_str;
        plan.modified = !pack_rels.empty();
        if (!plan.modified) return 0;

        std::map<uint32_t, LfmbEntryOverride> ovs;
        for (const auto& pr : pack_rels) {
            int ec = 21;
            if (!load_pack_into_overrides(pr, vol_num, ovs, ec)) {
                result = {{"ok", false}, {"error_code", ec == 15 ? "ERR_BANK_INTEGRITY" : "ERR_COMPOSE_FAILED"}, {"error", err}};
                return ec;
            }
        }
        std::vector<uint8_t> raw_arc, raw_lfmo;
        LfmbArchiveData van_arc;
        std::string vs(vol_str);
        if (!read_file_bytes(backup_dir / L"archive" / path_from_utf8("archive_" + vs + ".bin"), raw_arc, err) ||
            !van_arc.parse(std::move(raw_arc), err) ||
            !read_file_bytes(backup_dir / L"archive" / path_from_utf8("lfm_order_" + vs + ".bin"), raw_lfmo, err)) {
            result = {{"ok", false}, {"error_code", "ERR_BACKUP_INVALID"}, {"error", err}};
            return 14;
        }
        if (!build_patched_lfmb(van_arc, raw_lfmo, ovs, plan.bundle, err)) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
            return 21;
        }
        return 0;
    };

    // --- 6B. archive_02, 03, 06, 08, 17 ---
    std::vector<std::string> packs_02, packs_03, packs_06, packs_08, packs_17;
    if (sel.katana_d12) packs_02.push_back("a02/katana_d12.n3lfmb");
    if (sel.yokai_suite) packs_02.push_back("a02/yokai_suite.n3lfmb");
    if (sel.samurai_splitstaff) packs_02.push_back("a02/splitstaff_append.n3lfmb");

    if (sel.active_slots) {
        packs_03.push_back(std::string("a03/skill351_a1_k") + (sel.katana_d12 ? "1" : "0") +
                           "_s" + (sel.samurai_splitstaff ? "1" : "0") + ".n3lfmb");
    }
    if (sel.katana_d12 || sel.samurai_splitstaff) {
        packs_03.push_back(std::string("a03/textlinks1094_k") + (sel.katana_d12 ? "1" : "0") +
                           "_s" + (sel.samurai_splitstaff ? "1" : "0") + ".n3lfmb");
    }
    if (sel.yokai_suite) packs_03.push_back("a03/charaparam1155_yokai.n3lfmb");
    if (sel.katana_d12) packs_03.push_back("a03/katana_d12_tree.n3lfmb");
    if (sel.samurai_splitstaff) packs_03.push_back("a03/splitstaff_entries.n3lfmb");

    if (sel.samurai_splitstaff) packs_06.push_back("a06/splitstaff_append.n3lfmb");
    if (sel.samurai_splitstaff) packs_08.push_back("a08/splitstaff.n3lfmb");
    if (sel.katana_d12 || sel.samurai_splitstaff) {
        packs_17.push_back(std::string("a17/loc_k") + (sel.katana_d12 ? "1" : "0") +
                           "_s" + (sel.samurai_splitstaff ? "1" : "0") + ".n3lfmb");
    }

    BuiltVolPlan plan_02, plan_03, plan_06, plan_08, plan_17;
    int rc = 0;
    if ((rc = compose_simple_vol("02", 2, packs_02, plan_02)) != 0) return rc;
    if ((rc = compose_simple_vol("03", 3, packs_03, plan_03)) != 0) return rc;
    if ((rc = compose_simple_vol("06", 6, packs_06, plan_06)) != 0) return rc;
    if ((rc = compose_simple_vol("08", 8, packs_08, plan_08)) != 0) return rc;
    if ((rc = compose_simple_vol("17", 17, packs_17, plan_17)) != 0) return rc;

    // -------------------------------------------------------------------------
    // 7. Compose package/ (root.rdb, root.rdx, 0xb41fdd87.fdata) + generated loose files
    // -------------------------------------------------------------------------
    const bool need_pkg_rdb = sel.yokai_suite || sel.katana_d12 || sel.samurai_splitstaff;
    const bool need_vanilla_fdata = need_pkg_rdb || sel.ki_pulse_sound || sel.ki_pulse_visual;
    const fs::path fdata_dir = vanilla_fdata_override.empty()
                                   ? (game_dir / L"package") : vanilla_fdata_override;

    VanillaRdbIndex van_rdb;
    if (need_vanilla_fdata) {
        if (!van_rdb.load(backup_dir / L"package" / L"root.rdb",
                          backup_dir / L"package" / L"root.rdx", err)) {
            result = {{"ok", false}, {"error_code", "ERR_BACKUP_INVALID"}, {"error", err}};
            return 14;
        }
    }

    std::vector<uint8_t> built_rdb, built_rdx, built_fdata;
    std::vector<uint8_t> loose_2082ad97, loose_b290631c;
    if (need_pkg_rdb) {
        // 7a. Load added RDB assets (.n3rdb)
        std::vector<N3RdbAsset> added_assets;
        auto load_n3rdb = [&](const std::string& rel) -> int {
            fs::path pp;
            if (!verify_bank_pack(rel, pp)) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                return 15;
            }
            std::vector<N3RdbAsset> part;
            if (!parse_n3rdb_pack(pp, part, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            for (auto& a : part) added_assets.push_back(std::move(a));
            return 0;
        };
        if (sel.yokai_suite && (rc = load_n3rdb("pkg/assets_yokai.n3rdb")) != 0) return rc;
        if (sel.katana_d12 && (rc = load_n3rdb("pkg/assets_katana_d12.n3rdb")) != 0) return rc;
        std::sort(added_assets.begin(), added_assets.end(),
                  [](const N3RdbAsset& a, const N3RdbAsset& b) { return a.ktid < b.ktid; });

        // Initialize 0xb41fdd87.fdata with 16-byte PDRK0000 header
        built_fdata.assign(16, 0);
        std::memcpy(built_fdata.data(), "PDRK0000", 8);
        wr_u32(built_fdata.data() + 8, 16u);
        wr_u32(built_fdata.data() + 12, 0u);

        std::map<uint32_t, std::vector<uint8_t>> proposed_rdb_rows;
        std::vector<uint32_t> added_ktids;
        for (const auto& a : added_assets) {
            std::vector<uint8_t> zstream, rdb_row, fd_blob;
            if (!pack_idrk_zstream_from_raw(a.raw, zstream, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            uint32_t foff = static_cast<uint32_t>(built_fdata.size());
            encode_idrk_from_zstream(a.ktid, a.raw.size(), a.kind, a.nparams, a.count,
                                     a.options, zstream, foff, rdb_row, fd_blob);
            built_fdata.insert(built_fdata.end(), fd_blob.begin(), fd_blob.end());
            proposed_rdb_rows[a.ktid] = std::move(rdb_row);
            added_ktids.push_back(a.ktid);
        }

        auto load_kids_packs = [&](uint32_t rid, const std::vector<std::string>& rels,
                                   std::vector<N3KidsPack>& out_packs) -> int {
            out_packs.clear();
            for (const auto& rel : rels) {
                fs::path pp;
                if (!verify_bank_pack(rel, pp)) {
                    result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                    return 15;
                }
                N3KidsPack pk;
                if (!parse_n3kids_pack(pp, rid, pk, err)) {
                    result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                    return 21;
                }
                out_packs.push_back(std::move(pk));
            }
            return 0;
        };

        auto emit_modified_kids_full = [&](uint32_t rid, const std::vector<std::string>& rels,
                                           std::vector<uint8_t>* keep_raw_out) -> int {
            std::vector<N3KidsPack> packs;
            if ((rc = load_kids_packs(rid, rels, packs)) != 0) return rc;
            std::vector<uint8_t> raw_idrk, van_raw, patched;
            if (!van_rdb.read_raw_idrk(fdata_dir, rid, raw_idrk, err) ||
                !VanillaRdbIndex::decompress_idrk_0x100000(raw_idrk, van_raw, err) ||
                !apply_n3kids_packs(van_raw, packs, patched, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            std::vector<uint8_t> zstream, rdb_row, fd_blob;
            if (!pack_idrk_zstream_from_raw(patched, zstream, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            const auto& slot = van_rdb.by_ktid.at(rid);
            uint32_t foff = static_cast<uint32_t>(built_fdata.size());
            encode_idrk_from_zstream(rid, patched.size(), slot.kind, slot.nparams, slot.count,
                                     slot.options, zstream, foff, rdb_row, fd_blob);
            built_fdata.insert(built_fdata.end(), fd_blob.begin(), fd_blob.end());
            proposed_rdb_rows[rid] = std::move(rdb_row);
            if (keep_raw_out) *keep_raw_out = std::move(patched);
            return 0;
        };

        // 7b. 0x2082AD97 (always active when any of the 3 is on; order: katana -> staff -> yokai)
        {
            std::vector<std::string> rels;
            if (sel.katana_d12) rels.push_back("pkg/kids_2082ad97_katana.n3kids");
            if (sel.samurai_splitstaff) rels.push_back("pkg/kids_2082ad97_staff.n3kids");
            if (sel.yokai_suite) rels.push_back("pkg/kids_2082ad97_yokai.n3kids");
            if ((rc = emit_modified_kids_full(0x2082AD97u, rels, sel.katana_d12 ? &loose_2082ad97 : nullptr)) != 0)
                return rc;
        }
        // 7c. 0x6D011726 (samurai_splitstaff only)
        if (sel.samurai_splitstaff) {
            if ((rc = emit_modified_kids_full(0x6D011726u, {"pkg/kids_6d011726_staff.n3kids"}, nullptr)) != 0)
                return rc;
        }
        // 7d. 0x97485E9B (katana_d12 only, sorted insert)
        if (sel.katana_d12) {
            if ((rc = emit_modified_kids_full(0x97485E9Bu, {"pkg/kids_97485e9b_katana.n3kids"}, nullptr)) != 0)
                return rc;
        }
        // 7e. 0xD14D76EF (order: katana -> staff -> yokai; 16KB zlib block-passthrough fast path!)
        {
            std::vector<std::string> rels;
            if (sel.katana_d12) rels.push_back("pkg/kids_d14d76ef_katana.n3kids");
            if (sel.samurai_splitstaff) rels.push_back("pkg/kids_d14d76ef_staff.n3kids");
            if (sel.yokai_suite) rels.push_back("pkg/kids_d14d76ef_yokai.n3kids");
            std::vector<N3KidsPack> packs;
            if ((rc = load_kids_packs(0xD14D76EFu, rels, packs)) != 0) return rc;
            std::vector<uint8_t> raw_idrk, zstream, rdb_row, fd_blob;
            uint64_t new_dec_sz = 0;
            if (!van_rdb.read_raw_idrk(fdata_dir, 0xD14D76EFu, raw_idrk, err) ||
                !build_kids_append_packblocks_fast(raw_idrk, packs, zstream, new_dec_sz, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            const auto& slot = van_rdb.by_ktid.at(0xD14D76EFu);
            uint32_t foff = static_cast<uint32_t>(built_fdata.size());
            encode_idrk_from_zstream(0xD14D76EFu, new_dec_sz, slot.kind, slot.nparams, slot.count,
                                     slot.options, zstream, foff, rdb_row, fd_blob);
            built_fdata.insert(built_fdata.end(), fd_blob.begin(), fd_blob.end());
            proposed_rdb_rows[0xD14D76EFu] = std::move(rdb_row);
        }
        // 7f. Loose 0xB290631C (katana_d12 only)
        if (sel.katana_d12) {
            std::vector<N3KidsPack> packs;
            if ((rc = load_kids_packs(0xB290631Cu, {"pkg/kids_b290631c_katana.n3kids"}, packs)) != 0) return rc;
            std::vector<uint8_t> raw_idrk, van_raw;
            if (!van_rdb.read_raw_idrk(fdata_dir, 0xB290631Cu, raw_idrk, err) ||
                !VanillaRdbIndex::decompress_idrk_0x100000(raw_idrk, van_raw, err) ||
                !apply_n3kids_packs(van_raw, packs, loose_b290631c, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
        }

        // Merge root.rdb + append stream 158 to root.rdx
        if (!merge_root_rdb(van_rdb, proposed_rdb_rows, added_ktids, built_rdb, err)) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
            return 21;
        }
        built_rdx = van_rdb.rdx_raw;
        size_t ro = built_rdx.size();
        built_rdx.resize(ro + 8);
        wr_i16(built_rdx.data() + ro + 0, static_cast<int16_t>(kCustomStreamIndex));
        wr_i16(built_rdx.data() + ro + 2, -1);
        wr_u32(built_rdx.data() + ro + 4, kCustomFdataHash);
    }

    // 7g. KiPulseSound & KiPulseVisual recipes (in-memory before any disk write!)
    std::vector<std::pair<std::string, std::vector<uint8_t>>> built_audio_files;
    if (sel.ki_pulse_sound) {
        fs::path ap;
        if (!verify_bank_pack("pkg/kipulse_audio.json", ap)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
        nlohmann::json aj;
        if (!load_json_file(ap, aj, err) || !aj.contains("banks") || !aj.at("banks").is_array()) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", "Invalid kipulse_audio.json"}};
            return 21;
        }
        for (const auto& bank_entry : aj.at("banks")) {
            std::string fname;
            std::vector<uint8_t> data;
            if (!build_kipulse_audio_file(van_rdb, fdata_dir, bank_entry, fname, data, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            built_audio_files.push_back({std::move(fname), std::move(data)});
        }
    }

    std::vector<std::pair<std::string, std::vector<uint8_t>>> built_visual_files;
    if (sel.ki_pulse_visual) {
        fs::path vp;
        if (!verify_bank_pack("pkg/kipulse_visual.json", vp)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
        nlohmann::json vj;
        if (!load_json_file(vp, vj, err) || !vj.contains("files") || !vj.at("files").is_array()) {
            result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", "Invalid kipulse_visual.json"}};
            return 21;
        }
        for (const auto& f_entry : vj.at("files")) {
            std::string fname;
            std::vector<uint8_t> data;
            if (!build_kipulse_visual_file(van_rdb, fdata_dir, f_entry, fname, data, err)) {
                result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"}, {"error", err}};
                return 21;
            }
            built_visual_files.push_back({std::move(fname), std::move(data)});
        }
    }

    // Pre-verify all bank plugins & static mods needed BEFORE committing any file to <game_dir>
    fs::path bank_uss_dll, bank_uss_ini, bank_ymr_dll, bank_ymr_cores, bank_ymr_ini, bank_senshin_dll;
    fs::path bank_perf_opt_dll, bank_perf_opt_ini;
    if (need_uss) {
        if (!verify_bank_plugin("UnrestrictedSkillSlots.dll", bank_uss_dll)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
        if (bank_manifest.contains("plugins") &&
            bank_manifest.at("plugins").contains("UnrestrictedSkillSlots.default.ini")) {
            if (!verify_bank_plugin("UnrestrictedSkillSlots.default.ini", bank_uss_ini)) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                return 15;
            }
        }
    }
    if (need_ymr) {
        if (!verify_bank_plugin("YokaiMorphRevival.dll", bank_ymr_dll) ||
            !verify_bank_plugin("YokaiMorphRevival_soul_cores_84.json", bank_ymr_cores) ||
            !verify_bank_plugin("YokaiMorphRevival.default.ini", bank_ymr_ini)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
    }
    if (need_senshin) {
        if (!verify_bank_plugin("SenshinGP.dll", bank_senshin_dll)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
    }
    if (need_perf_opt) {
        if (!verify_bank_plugin("Nioh3PerfOpt.dll", bank_perf_opt_dll) ||
            !verify_bank_plugin("Nioh3PerfOpt.default.ini", bank_perf_opt_ini)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
            return 15;
        }
    }

    // Pre-verify ALL required managed_mods files and plugin_asset_dirs files BEFORE writing any file to <game_dir>!
    auto preverify_managed_mod = [&](const std::string& folder) -> bool {
        if (!bank_manifest.contains("managed_mods") || !bank_manifest.at("managed_mods").contains(folder)) {
            err = "Managed mod folder missing in bank_manifest.json: " + folder;
            return false;
        }
        if (!check_no_banned_brute_g1a(bank_dir / L"mods" / path_from_utf8(folder), err)) {
            return false;
        }
        for (const auto& item : bank_manifest.at("managed_mods").at(folder)) {
            std::string fname = item.at("file").get<std::string>();
            if (iequals_ascii(fname, "0x14EF2B85.g1a")) {
                err = "Banned file 0x14EF2B85.g1a listed in managed_mods/" + folder;
                return false;
            }
            fs::path src = bank_dir / L"mods" / path_from_utf8(folder) / path_from_utf8(fname);
            if (!verify_bank_file_entry(src, item.at("size_bytes").get<uint64_t>(),
                                        item.at("sha256").get<std::string>(), err)) {
                return false;
            }
        }
        return true;
    };
    if (sel.katana_d12 && !preverify_managed_mod("Katana_D3")) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }
    if (sel.yokai_suite && !preverify_managed_mod("YokaiMorph_V4_N2Port")) {
        result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
        return 15;
    }
    if (need_ymr && bank_manifest.contains("plugin_asset_dirs") &&
        bank_manifest.at("plugin_asset_dirs").contains("YokaiMorphRevival_assets")) {
        for (const auto& item : bank_manifest.at("plugin_asset_dirs").at("YokaiMorphRevival_assets")) {
            std::string fname = item.at("file").get<std::string>();
            fs::path src = bank_dir / L"plugins" / L"YokaiMorphRevival_assets" / path_from_utf8(fname);
            if (!verify_bank_file_entry(src, item.at("size_bytes").get<uint64_t>(),
                                        item.at("sha256").get<std::string>(), err)) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"}, {"error", err}};
                return 15;
            }
        }
    }

    // -------------------------------------------------------------------------
    // 8. ALL COMPOSITIONS & VALIDATIONS PASSED -> ATOMIC COMMIT TO <game_dir>!
    // -------------------------------------------------------------------------
    nlohmann::json files_written = nlohmann::json::array();
    auto commit_bytes = [&](const std::string& rel, const std::vector<uint8_t>& buf) -> bool {
        std::string sha;
        if (!atomic_write_bytes(game_dir / path_from_utf8(rel), buf, sha, err)) return false;
        files_written.push_back({{"rel_path", rel}, {"size_bytes", buf.size()}, {"sha256", sha}});
        return true;
    };
    auto commit_vanilla = [&](const std::string& rel) -> bool {
        for (const auto& pin : kVanillaPinsV301) {
            if (rel == pin.rel_path) {
                fs::path dst = game_dir / path_from_utf8(rel);
                std::string cur_sha;
                uint64_t cur_sz = 0;
                std::string ignore_err;
                if (sha256_file_stream(dst, cur_sha, cur_sz, ignore_err) &&
                    cur_sz == pin.size_bytes && cur_sha == pin.sha256) {
                    files_written.push_back({{"rel_path", rel}, {"size_bytes", cur_sz}, {"sha256", cur_sha},
                                             {"vanilla", true}, {"already_clean", true}});
                    return true;
                }
                std::string sha;
                uint64_t sz = 0;
                if (!atomic_copy_file_verified(backup_dir / path_from_utf8(rel),
                                               dst, pin.sha256, sha, sz, err)) return false;
                files_written.push_back({{"rel_path", rel}, {"size_bytes", sz}, {"sha256", sha}, {"vanilla", true}});
                return true;
            }
        }
        err = "Internal error: unknown vanilla pin " + rel;
        return false;
    };

    // 8a. Commit archives 01, 02, 03, 06, 08, 17
    auto commit_vol = [&](const char* vs, bool modified, const BuiltLfmbBundle& b) -> bool {
        std::string s(vs);
        if (modified) {
            return commit_bytes("archive/archive_" + s + ".bin", b.archive_bytes) &&
                   commit_bytes("archive/load_inf_" + s + ".bin", b.load_inf_bytes) &&
                   commit_bytes("archive/lfm_order_" + s + ".bin", b.lfmo_bytes);
        }
        return commit_vanilla("archive/archive_" + s + ".bin") &&
               commit_vanilla("archive/load_inf_" + s + ".bin") &&
               commit_vanilla("archive/lfm_order_" + s + ".bin");
    };
    if (!commit_vol("01", has_built_01, built_01) ||
        !commit_vol("02", plan_02.modified, plan_02.bundle) ||
        !commit_vol("03", plan_03.modified, plan_03.bundle) ||
        !commit_vol("06", plan_06.modified, plan_06.bundle) ||
        !commit_vol("08", plan_08.modified, plan_08.bundle) ||
        !commit_vol("17", plan_17.modified, plan_17.bundle)) {
        result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
        return 22;
    }

    // 8b. Commit package/
    if (need_pkg_rdb) {
        if (!commit_bytes(std::string("package/") + kCustomFdataName, built_fdata) ||
            !commit_bytes("package/root.rdb", built_rdb) ||
            !commit_bytes("package/root.rdx", built_rdx)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    } else {
        if (!commit_vanilla("package/root.rdb") ||
            !commit_vanilla("package/root.rdx") ||
            !remove_file_if_exists(game_dir / L"package" / path_from_utf8(kCustomFdataName), err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    }

    // 8c. Commit managed mods/ (5 folders strictly isolated from user mods!)
    auto sync_static_mod_folder = [&](const std::string& folder, bool active) -> int {
        fs::path dst_dir = game_dir / L"mods" / path_from_utf8(folder);
        if (!remove_dir_if_exists(dst_dir, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        if (!active) return 0;
        if (!bank_manifest.contains("managed_mods") || !bank_manifest.at("managed_mods").contains(folder)) {
            result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                      {"error", "Managed mod folder missing in bank_manifest.json: " + folder}};
            return 15;
        }
        for (const auto& item : bank_manifest.at("managed_mods").at(folder)) {
            std::string fname = item.at("file").get<std::string>();
            if (iequals_ascii(fname, "0x14EF2B85.g1a")) {
                result = {{"ok", false}, {"error_code", "ERR_BANK_INTEGRITY"},
                          {"error", "Refused banned file 0x14EF2B85.g1a"}};
                return 15;
            }
            fs::path src = bank_dir / L"mods" / path_from_utf8(folder) / path_from_utf8(fname);
            fs::path dst = dst_dir / path_from_utf8(fname);
            std::string sha;
            uint64_t sz = 0;
            if (!atomic_copy_file_verified(src, dst, item.at("sha256").get<std::string>(), sha, sz, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
        }
        return 0;
    };

    // Folder 1: DragonBlade independent model bindings (research)
    {
        fs::path db_dir = game_dir / L"mods" / path_from_utf8("DragonBlade independent model bindings (research)");
        if (!remove_dir_if_exists(db_dir, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        if (sel.katana_d12) {
            if (!commit_bytes("mods/DragonBlade independent model bindings (research)/0x2082ad97.kidsobjdb", loose_2082ad97) ||
                !commit_bytes("mods/DragonBlade independent model bindings (research)/0xb290631c.kidsobjdb", loose_b290631c)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
        }
    }
    // Folder 2 & 3: Katana_D3 & YokaiMorph_V4_N2Port
    if ((rc = sync_static_mod_folder("Katana_D3", sel.katana_d12)) != 0) return rc;
    if ((rc = sync_static_mod_folder("YokaiMorph_V4_N2Port", sel.yokai_suite)) != 0) return rc;

    // Folder 4: ModSuite_KiPulseSound
    {
        fs::path dir = game_dir / L"mods" / L"ModSuite_KiPulseSound";
        if (!remove_dir_if_exists(dir, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        for (const auto& [fn, data] : built_audio_files) {
            if (!commit_bytes("mods/ModSuite_KiPulseSound/" + fn, data)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
        }
    }
    // Folder 5: ModSuite_KiPulseVisual
    {
        fs::path dir = game_dir / L"mods" / L"ModSuite_KiPulseVisual";
        if (!remove_dir_if_exists(dir, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        for (const auto& [fn, data] : built_visual_files) {
            if (!commit_bytes("mods/ModSuite_KiPulseVisual/" + fn, data)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
        }
    }

    // 8d. Quarantine obsolete DragonBladeProbe.dll if present
    nlohmann::json quarantined = nlohmann::json::array();
    {
        fs::path probe = game_dir / L"plugins" / L"DragonBladeProbe.dll";
        std::error_code ec;
        if (fs::exists(probe, ec)) {
            fs::path qdst = backup_dir / L"quarantine" / L"DragonBladeProbe.dll";
            std::string qsha;
            uint64_t qsz = 0;
            if (!atomic_copy_file_verified(probe, qdst, "", qsha, qsz, err) ||
                !remove_file_if_exists(probe, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            quarantined.push_back({{"file", "plugins/DragonBladeProbe.dll"}, {"quarantine_path", path_to_utf8(qdst)}, {"sha256", qsha}});
        }
    }

    // 8e. Commit plugins & INIs (NEVER modify YokaiMorphRevival_loadout.json!)
    fs::path plugins_dir = game_dir / L"plugins";
    auto copy_plugin_checked = [&](const fs::path& src, const std::string& rel_dst, const std::string& exp_sha) -> bool {
        std::string sha;
        uint64_t sz = 0;
        if (!atomic_copy_file_verified(src, game_dir / path_from_utf8(rel_dst), exp_sha, sha, sz, err)) return false;
        files_written.push_back({{"rel_path", rel_dst}, {"size_bytes", sz}, {"sha256", sha}});
        return true;
    };

    if (need_uss) {
        if (!copy_plugin_checked(bank_uss_dll, "plugins/UnrestrictedSkillSlots.dll",
                                 bank_manifest.at("plugins").at("UnrestrictedSkillSlots.dll").at("sha256").get<std::string>())) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        std::error_code ec;
        fs::path live_uss_ini = plugins_dir / L"UnrestrictedSkillSlots.ini";
        if (!bank_uss_ini.empty() && !fs::exists(live_uss_ini, ec)) {
            if (!copy_plugin_checked(bank_uss_ini, "plugins/UnrestrictedSkillSlots.ini",
                                     bank_manifest.at("plugins").at("UnrestrictedSkillSlots.default.ini").at("sha256").get<std::string>())) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
        }
    } else {
        if (!remove_file_if_exists(plugins_dir / L"UnrestrictedSkillSlots.dll", err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    }

    if (need_ymr) {
        if (!copy_plugin_checked(bank_ymr_dll, "plugins/YokaiMorphRevival.dll",
                                 bank_manifest.at("plugins").at("YokaiMorphRevival.dll").at("sha256").get<std::string>()) ||
            !copy_plugin_checked(bank_ymr_cores, "plugins/YokaiMorphRevival_soul_cores_84.json",
                                 bank_manifest.at("plugins").at("YokaiMorphRevival_soul_cores_84.json").at("sha256").get<std::string>())) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        // Sync YokaiMorphRevival_assets/ if present in manifest
        if (bank_manifest.contains("plugin_asset_dirs") &&
            bank_manifest.at("plugin_asset_dirs").contains("YokaiMorphRevival_assets")) {
            fs::path dst_assets = plugins_dir / L"YokaiMorphRevival_assets";
            if (!remove_dir_if_exists(dst_assets, err)) {
                result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                return 22;
            }
            for (const auto& item : bank_manifest.at("plugin_asset_dirs").at("YokaiMorphRevival_assets")) {
                std::string fname = item.at("file").get<std::string>();
                fs::path src = bank_dir / L"plugins" / L"YokaiMorphRevival_assets" / path_from_utf8(fname);
                fs::path dst = dst_assets / path_from_utf8(fname);
                std::string sha;
                uint64_t sz = 0;
                if (!atomic_copy_file_verified(src, dst, item.at("sha256").get<std::string>(), sha, sz, err)) {
                    result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
                    return 22;
                }
            }
        }
        // In-place sync of YokaiMorphRevival.ini (preserving comments/keybinds/unknown keys!)
        std::string ini_sha;
        if (!sync_ymr_ini_file(plugins_dir / L"YokaiMorphRevival.ini", bank_ymr_ini,
                               sel.language, sel.yokai_suite, sel.style_meter, sel.living99_observe,
                               ini_sha, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        files_written.push_back({{"rel_path", "plugins/YokaiMorphRevival.ini"}, {"sha256", ini_sha}, {"synced_in_place", true}});
    } else {
        if (!remove_file_if_exists(plugins_dir / L"YokaiMorphRevival.dll", err) ||
            !remove_file_if_exists(plugins_dir / L"YokaiMorphRevival_soul_cores_84.json", err) ||
            !remove_dir_if_exists(plugins_dir / L"YokaiMorphRevival_assets", err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    }

    if (need_senshin) {
        if (!copy_plugin_checked(bank_senshin_dll, "plugins/SenshinGP.dll",
                                 bank_manifest.at("plugins").at("SenshinGP.dll").at("sha256").get<std::string>())) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    } else {
        if (!remove_file_if_exists(plugins_dir / L"SenshinGP.dll", err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    }

    if (need_perf_opt) {
        if (!copy_plugin_checked(bank_perf_opt_dll, "plugins/Nioh3PerfOpt.dll",
                                 bank_manifest.at("plugins").at("Nioh3PerfOpt.dll").at("sha256").get<std::string>())) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        std::string perf_ini_sha;
        if (!sync_perf_opt_ini_file(plugins_dir / L"Nioh3PerfOpt.ini", bank_perf_opt_ini,
                                    sel.perf_opt_mode, perf_ini_sha, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        files_written.push_back({{"rel_path", "plugins/Nioh3PerfOpt.ini"}, {"sha256", perf_ini_sha}, {"synced_in_place", true}});
    } else {
        if (!remove_file_if_exists(plugins_dir / L"Nioh3PerfOpt.dll", err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
    }

    // 8f. Install/remove dinput8.dll (ZERO DLLs for Pure DashSkates!) & optional LocalOnly LooseFileLoader
    bool installed_dinput8_by_manager = prev_installed_dinput8;
    if (will_install_dinput8) {
        std::string sha;
        uint64_t sz = 0;
        if (!atomic_copy_file_verified(prereq_dinput8, live_dinput8, "", sha, sz, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        installed_dinput8_by_manager = true;
        files_written.push_back({{"rel_path", "dinput8.dll"}, {"size_bytes", sz}, {"sha256", sha}});
    } else if (!need_dinput8 && prev_installed_dinput8 && !has_other_third_party_plugin_dlls(plugins_dir)) {
        if (!remove_file_if_exists(live_dinput8, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        installed_dinput8_by_manager = false;
    }

    if (will_install_loose_dll) {
        std::string sha;
        uint64_t sz = 0;
        if (!atomic_copy_file_verified(prereq_loose_dll, live_loose_dll, "", sha, sz, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        files_written.push_back({{"rel_path", "plugins/LooseFileLoader.dll"}, {"size_bytes", sz}, {"sha256", sha}});
    }
    if (will_install_loose_ini) {
        std::string sha;
        uint64_t sz = 0;
        if (!atomic_copy_file_verified(prereq_loose_ini, live_loose_ini, "", sha, sz, err)) {
            result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
            return 22;
        }
        files_written.push_back({{"rel_path", "plugins/LooseFileLoader.ini"}, {"size_bytes", sz}, {"sha256", sha}});
    }

    // 8g. Save nioh3_mod_manager_state.json inside archive_backup_v3.01_vanilla/
    nlohmann::json state_doc = {
        {"schema_version", "2.0.0"},
        {"mode", "composed"},
        {"target_game_version", kTargetGameVersion},
        {"applied_utc", utc_now_iso8601()},
        {"selection", sel.to_json()},
        {"installed_dinput8_by_manager", installed_dinput8_by_manager},
        {"needs_dinput8", need_dinput8},
        {"needs_loose_loader", need_loose},
        {"loose_loader_present", loose_loader_present},
        {"experimental_active", experimental_active}
    };
    std::string st_txt = state_doc.dump(2) + "\n";
    std::string st_sha;
    if (!atomic_write_bytes(state_path, reinterpret_cast<const uint8_t*>(st_txt.data()),
                            st_txt.size(), st_sha, err)) {
        result = {{"ok", false}, {"error_code", "ERR_IO_ATOMIC"}, {"error", err}};
        return 22;
    }

    result = {
        {"ok", true},
        {"game_dir", path_to_utf8(game_dir)},
        {"created_vanilla_backup", created_backup_now},
        {"applied_selection", sel.to_json()},
        {"needs_dinput8", need_dinput8},
        {"needs_loose_loader", need_loose},
        {"loose_loader_present", loose_loader_present},
        {"experimental_active", experimental_active},
        {"quarantined", quarantined},
        {"warnings", warnings},
        {"action01_validation", {
            {"tables_checked", a01_tables_checked},
            {"max_sum_list1", max_sum_list1},
            {"max_sum_list1_entry", max_sum_list1_entry},
            {"contact_errors", 0}
        }},
        {"files_written_count", files_written.size()},
        {"files_written", files_written},
        {"elapsed_ms", ::GetTickCount64() - t0}
    };
    return 0;
}

}  // namespace n3

static std::string get_opt(const std::vector<std::string>& args, const std::string& flag) {
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == flag) return args[i + 1];
    }
    return {};
}

static bool has_flag(const std::vector<std::string>& args, const std::string& flag) {
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == flag) return true;
    }
    return false;
}

int wmain(int argc, wchar_t** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> args;
    args.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.push_back(n3::wide_to_utf8(argv[i]));
    }

    nlohmann::json result;
    int rc = 1;

    if (args.size() < 2) {
        result = {
            {"ok", false},
            {"error_code", "ERR_CLI_ARGS"},
            {"error", "Usage: Nioh3ModComposer.exe <inspect|apply|restore|backup-save|verify-save|verify-bank> [options]"}
        };
        std::cout << result.dump(2) << "\n";
        return 1;
    }

    const std::string& cmd = args[1];
    try {
        if (cmd == "inspect") {
            std::string gdir = get_opt(args, "--game-dir");
            if (gdir.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Missing --game-dir"}};
                rc = 1;
            } else {
                rc = n3::run_inspect(n3::path_from_utf8(gdir), result);
            }
        } else if (cmd == "apply") {
            std::string gdir = get_opt(args, "--game-dir");
            std::string selp = get_opt(args, "--selection");
            std::string bank = get_opt(args, "--bank");
            std::string prereq = get_opt(args, "--prereq-dir");
            std::string vfdata = get_opt(args, "--vanilla-fdata-dir");
            bool allow_missing = has_flag(args, "--allow-missing-loose");
            if (gdir.empty() || selp.empty() || bank.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"},
                          {"error", "apply requires --game-dir, --selection, and --bank"}};
                rc = 1;
            } else {
                rc = n3::run_apply(n3::path_from_utf8(gdir), n3::path_from_utf8(selp),
                                   n3::path_from_utf8(bank),
                                   prereq.empty() ? n3::fs::path() : n3::path_from_utf8(prereq),
                                   vfdata.empty() ? n3::fs::path() : n3::path_from_utf8(vfdata),
                                   allow_missing, result);
            }
        } else if (cmd == "restore") {
            std::string gdir = get_opt(args, "--game-dir");
            if (gdir.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Missing --game-dir"}};
                rc = 1;
            } else {
                rc = n3::run_restore(n3::path_from_utf8(gdir), result);
            }
        } else if (cmd == "backup-save") {
            std::string dest = get_opt(args, "--dest");
            std::string src = get_opt(args, "--save-source");
            if (dest.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Missing --dest"}};
                rc = 1;
            } else {
                rc = n3::run_backup_save(n3::path_from_utf8(dest),
                                         src.empty() ? n3::fs::path() : n3::path_from_utf8(src),
                                         result);
            }
        } else if (cmd == "verify-save") {
            std::string bdir = get_opt(args, "--backup-dir");
            if (bdir.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Missing --backup-dir"}};
                rc = 1;
            } else {
                rc = n3::run_verify_save(n3::path_from_utf8(bdir), result);
            }
        } else if (cmd == "verify-bank") {
            std::string bank = get_opt(args, "--bank");
            if (bank.empty()) {
                result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Missing --bank"}};
                rc = 1;
            } else {
                rc = n3::run_verify_bank(n3::path_from_utf8(bank), result);
            }
        } else {
            result = {{"ok", false}, {"error_code", "ERR_CLI_ARGS"}, {"error", "Unknown subcommand: " + cmd}};
            rc = 1;
        }
    } catch (const std::exception& ex) {
        result = {{"ok", false}, {"error_code", "ERR_COMPOSE_FAILED"},
                  {"error", std::string("Unhandled exception: ") + ex.what()}};
        rc = 21;
    }

    try {
        std::cout << result.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << "\n";
    } catch (const std::exception& ex) {
        nlohmann::json fallback = {
            {"ok", false},
            {"error_code", "ERR_COMPOSE_FAILED"},
            {"error", std::string("JSON serialization failed: ") + ex.what()}
        };
        std::cout << fallback.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << "\n";
        return 21;
    }
    return rc;
}
