#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "sha256.hpp"
#include "win_util.hpp"

namespace n3 {

struct SaveFileHash {
    uint64_t size_bytes = 0;
    std::string sha256;
};

inline bool collect_save_tree_hashes(const fs::path& root,
                                     std::map<std::string, SaveFileHash>& out,
                                     std::string& err) {
    out.clear();
    static constexpr const char* kFolders[2] = {"Savedata", "Savedata_backup"};
    std::error_code ec;
    for (const char* fname : kFolders) {
        fs::path sub = root / path_from_utf8(fname);
        if (!fs::exists(sub, ec)) continue;
        if (is_reparse_point_path(sub)) {
            err = "Refused reparse point in save folder: " + path_to_utf8(sub);
            return false;
        }
        if (!fs::is_directory(sub, ec)) {
            err = "Expected directory for save folder: " + path_to_utf8(sub);
            return false;
        }
        std::vector<fs::path> stack{sub};
        while (!stack.empty()) {
            fs::path dir = stack.back();
            stack.pop_back();
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                if (ec) {
                    err = "Directory iteration failed on " + path_to_utf8(dir) + ": " + ec.message();
                    return false;
                }
                const fs::path& p = entry.path();
                if (is_reparse_point_path(p)) {
                    err = "Refused reparse point inside save tree: " + path_to_utf8(p);
                    return false;
                }
                if (entry.is_directory(ec)) {
                    stack.push_back(p);
                } else if (entry.is_regular_file(ec)) {
                    fs::path rel = fs::relative(p, root, ec);
                    if (ec) {
                        err = "Relative path calculation failed for " + path_to_utf8(p);
                        return false;
                    }
                    std::string rel_key = normalize_rel_slashes(path_to_utf8(rel));
                    SaveFileHash h{};
                    if (!sha256_file_stream(p, h.sha256, h.size_bytes, err)) return false;
                    out[rel_key] = std::move(h);
                }
            }
            if (ec) {
                err = "Directory iteration error on " + path_to_utf8(dir) + ": " + ec.message();
                return false;
            }
        }
    }
    return true;
}

inline bool is_forbidden_save_dest(const fs::path& dest_abs, const fs::path& src_abs) {
    std::string d_low = path_to_utf8(dest_abs);
    std::string s_low = path_to_utf8(src_abs);
    auto lower = [](std::string& s) {
        for (char& c : s) {
            if (c == '/') c = '\\';
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        while (!s.empty() && s.back() == '\\') s.pop_back();
    };
    lower(d_low);
    lower(s_low);
    if (d_low == s_low || (d_low.size() > s_low.size() && d_low.compare(0, s_low.size(), s_low) == 0 &&
                           d_low[s_low.size()] == '\\')) {
        return true;
    }
    static constexpr const char* kBlockedSegs[] = {
        "\\steam", "\\steamapps", "\\userdata", "\\savedata", "\\savedata_backup"
    };
    std::string padded = d_low + "\\";
    for (const char* seg : kBlockedSegs) {
        std::string needle = std::string(seg) + "\\";
        if (padded.find(needle) != std::string::npos) return true;
    }
    return false;
}

inline int run_backup_save(const fs::path& dest_parent, const fs::path& optional_save_source,
                           nlohmann::json& result) {
    if (is_nioh3_running()) {
        result = {{"ok", false}, {"error_code", "ERR_GAME_RUNNING"},
                  {"error", "Nioh3.exe is running; close the game and wait for Steam Cloud sync before backing up saves."}};
        return 10;
    }

    fs::path save_root;
    if (!optional_save_source.empty()) {
        save_root = optional_save_source;
    } else {
        std::string local_app = get_env_utf8(L"LOCALAPPDATA");
        if (local_app.empty()) {
            result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                      {"error", "LOCALAPPDATA environment variable is not set."}};
            return 30;
        }
        save_root = path_from_utf8(local_app) / L"KoeiTecmo" / L"NIOH3";
    }

    std::error_code ec;
    fs::path src_abs = fs::weakly_canonical(save_root, ec);
    if (ec) src_abs = fs::absolute(save_root, ec);
    fs::path dst_parent_abs = fs::weakly_canonical(dest_parent, ec);
    if (ec) dst_parent_abs = fs::absolute(dest_parent, ec);

    if (!fs::exists(src_abs / L"Savedata", ec) || !fs::is_directory(src_abs / L"Savedata", ec)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"save_source", path_to_utf8(src_abs)},
                  {"error", "Savedata directory not found under " + path_to_utf8(src_abs)}};
        return 30;
    }
    if (has_reparse_ancestor(src_abs) || has_reparse_ancestor(dst_parent_abs)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Refused reparse point/symlink in save source or destination path."}};
        return 30;
    }
    if (is_forbidden_save_dest(dst_parent_abs, src_abs)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Backup destination must be outside Steam, game, and Savedata directories."}};
        return 30;
    }

    fs::create_directories(dst_parent_abs, ec);
    if (ec) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Failed to create destination folder: " + ec.message()}};
        return 30;
    }

    std::map<std::string, SaveFileHash> before;
    std::string err;
    if (!collect_save_tree_hashes(src_abs, before, err)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
        return 30;
    }
    if (before.empty()) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "No save files found inside Savedata / Savedata_backup."}};
        return 30;
    }

    // Create unique timestamped backup subfolder
    uint64_t tick = ::GetTickCount64();
    uint32_t pid = ::GetCurrentProcessId();
    char uniq[24]{};
    std::snprintf(uniq, sizeof(uniq), "%04x%04x",
                  static_cast<unsigned>(pid & 0xFFFFu), static_cast<unsigned>(tick & 0xFFFFu));
    std::string tag = "Nioh3-backup-" + local_timestamp_tag() + "-" + uniq;
    fs::path out_dir = dst_parent_abs / path_from_utf8(tag);
    if (fs::exists(out_dir, ec)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Backup target folder already exists: " + path_to_utf8(out_dir)}};
        return 30;
    }
    fs::create_directories(out_dir, ec);
    if (ec) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Failed to create backup subfolder: " + ec.message()}};
        return 30;
    }

    uint64_t total_bytes = 0;
    bool has_savedata_bin = false;
    for (const auto& kv : before) {
        fs::path src_file = src_abs / path_from_utf8(kv.first);
        fs::path dst_file = out_dir / path_from_utf8(kv.first);
        std::string actual_sha;
        uint64_t copied_sz = 0;
        if (!atomic_copy_file_verified(src_file, dst_file, kv.second.sha256, actual_sha, copied_sz, err)) {
            result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
            return 30;
        }
        total_bytes += copied_sz;
        std::string up = to_upper_ascii(kv.first);
        if (up.size() >= 13 && up.compare(0, 9, "SAVEDATA/") == 0 &&
            up.compare(up.size() - 13, 13, "/SAVEDATA.BIN") == 0) {
            has_savedata_bin = true;
        }
    }

    // Re-hash destination AND source to ensure zero concurrent modification
    std::map<std::string, SaveFileHash> after_dest, after_src;
    if (!collect_save_tree_hashes(out_dir, after_dest, err) ||
        !collect_save_tree_hashes(src_abs, after_src, err)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
        return 30;
    }
    auto maps_equal = [](const std::map<std::string, SaveFileHash>& a,
                         const std::map<std::string, SaveFileHash>& b) -> bool {
        if (a.size() != b.size()) return false;
        for (const auto& kv : a) {
            auto it = b.find(kv.first);
            if (it == b.end() || it->second.size_bytes != kv.second.size_bytes ||
                it->second.sha256 != kv.second.sha256) {
                return false;
            }
        }
        return true;
    };
    if (!maps_equal(before, after_dest) || !maps_equal(before, after_src) || is_nioh3_running()) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Save files changed concurrently or verification failed during backup."}};
        return 30;
    }

    nlohmann::json files_json = nlohmann::json::object();
    for (const auto& kv : before) {
        files_json[kv.first] = {
            {"size_bytes", kv.second.size_bytes},
            {"sha256", kv.second.sha256}
        };
    }
    nlohmann::json manifest = {
        {"type", "Nioh3-Steam-SaveBackup-v2"},
        {"created_utc", utc_now_iso8601()},
        {"source_dir", path_to_utf8(src_abs)},
        {"file_count", before.size()},
        {"total_bytes", total_bytes},
        {"has_savedata_bin", has_savedata_bin},
        {"files", files_json}
    };
    std::string m_text = manifest.dump(2) + "\n";
    std::string m_sha;
    fs::path manifest_path = out_dir / L"save_backup_manifest.json";
    if (!atomic_write_bytes(manifest_path, reinterpret_cast<const uint8_t*>(m_text.data()),
                            m_text.size(), m_sha, err)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
        return 30;
    }

    nlohmann::json warnings = nlohmann::json::array();
    if (!has_savedata_bin) {
        warnings.push_back("No SAVEDATA.BIN found under Savedata/*; verify Steam account and save slots.");
    }
    result = {
        {"ok", true},
        {"backup_dir", path_to_utf8(out_dir)},
        {"manifest_path", path_to_utf8(manifest_path)},
        {"manifest_sha256", m_sha},
        {"file_count", before.size()},
        {"total_bytes", total_bytes},
        {"has_savedata_bin", has_savedata_bin},
        {"warnings", warnings}
    };
    return 0;
}

inline int run_verify_save(const fs::path& backup_dir, nlohmann::json& result) {
    std::error_code ec;
    fs::path root = fs::weakly_canonical(backup_dir, ec);
    if (ec) root = fs::absolute(backup_dir, ec);
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Backup directory does not exist: " + path_to_utf8(backup_dir)}};
        return 30;
    }

    fs::path v2_manifest = root / L"save_backup_manifest.json";
    fs::path v1_manifest = root / L"SHA256.json";
    fs::path chosen;
    bool is_v2 = false;
    if (fs::exists(v2_manifest, ec)) {
        chosen = v2_manifest;
        is_v2 = true;
    } else if (fs::exists(v1_manifest, ec)) {
        chosen = v1_manifest;
        is_v2 = false;
    } else {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", "Missing save_backup_manifest.json (or SHA256.json) in " + path_to_utf8(root)}};
        return 30;
    }

    std::vector<uint8_t> raw;
    std::string err;
    if (!read_file_bytes(chosen, raw, err)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
        return 30;
    }
    nlohmann::json mj;
    try {
        mj = nlohmann::json::parse(raw.begin(), raw.end());
    } catch (const std::exception& ex) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                  {"error", std::string("Invalid manifest JSON: ") + ex.what()}};
        return 30;
    }

    std::map<std::string, SaveFileHash> expected;
    if (is_v2) {
        if (mj.value("type", "") != "Nioh3-Steam-SaveBackup-v2" || !mj.contains("files") ||
            !mj.at("files").is_object()) {
            result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                      {"error", "Unexpected save_backup_manifest.json format."}};
            return 30;
        }
        for (auto it = mj.at("files").begin(); it != mj.at("files").end(); ++it) {
            std::string rel = normalize_rel_slashes(it.key());
            SaveFileHash h{};
            h.size_bytes = it.value().at("size_bytes").get<uint64_t>();
            h.sha256 = to_upper_ascii(it.value().at("sha256").get<std::string>());
            expected[rel] = std::move(h);
        }
    } else {
        if (mj.value("type", "") != "Nioh3-Steam-Copy-v1" || !mj.contains("files") ||
            !mj.at("files").is_object()) {
            result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"},
                      {"error", "Unexpected SHA256.json format."}};
            return 30;
        }
        for (auto it = mj.at("files").begin(); it != mj.at("files").end(); ++it) {
            std::string rel = normalize_rel_slashes(it.key());
            SaveFileHash h{};
            h.size_bytes = 0;
            h.sha256 = to_upper_ascii(it.value().get<std::string>());
            expected[rel] = std::move(h);
        }
    }

    std::map<std::string, SaveFileHash> actual;
    if (!collect_save_tree_hashes(root, actual, err)) {
        result = {{"ok", false}, {"error_code", "ERR_SAVE_BACKUP"}, {"error", err}};
        return 30;
    }

    nlohmann::json missing = nlohmann::json::array();
    nlohmann::json extra = nlohmann::json::array();
    nlohmann::json mismatched = nlohmann::json::array();

    for (const auto& kv : expected) {
        auto it = actual.find(kv.first);
        if (it == actual.end()) {
            missing.push_back(kv.first);
        } else if (it->second.sha256 != kv.second.sha256 ||
                   (is_v2 && it->second.size_bytes != kv.second.size_bytes)) {
            mismatched.push_back({
                {"file", kv.first},
                {"expected_sha256", kv.second.sha256},
                {"actual_sha256", it->second.sha256}
            });
        }
    }
    for (const auto& kv : actual) {
        if (!expected.count(kv.first)) extra.push_back(kv.first);
    }

    bool ok = !expected.empty() && missing.empty() && extra.empty() && mismatched.empty();
    result = {
        {"ok", ok},
        {"backup_dir", path_to_utf8(root)},
        {"manifest_type", mj.value("type", "")},
        {"expected_count", expected.size()},
        {"actual_count", actual.size()},
        {"missing_files", missing},
        {"extra_files", extra},
        {"mismatched_files", mismatched}
    };
    if (!ok) {
        result["error_code"] = "ERR_SAVE_BACKUP";
        result["error"] = "Save backup integrity verification failed.";
        return 30;
    }
    return 0;
}

}  // namespace n3
