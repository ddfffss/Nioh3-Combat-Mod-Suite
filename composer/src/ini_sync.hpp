#pragma once

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "win_util.hpp"

namespace n3 {

struct IniUpdate {
    std::string section;
    std::string key;
    std::string value;
};

inline std::string trim_ascii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

// Preserves comments, blank lines, ordering, unknown keys, keybinds, and CRLF/LF style.
// Strips any leading UTF-8 BOM so [General] at byte 0 is always matched cleanly.
// Updates existing keys inside their target section (case-insensitive section & key match),
// or appends missing keys to the end of their target section (creating the section at EOF if absent).
inline std::string sync_ini_text_in_place(const std::string& original_in,
                                          const std::vector<IniUpdate>& updates) {
    std::string original = original_in;
    if (original.size() >= 3 &&
        static_cast<unsigned char>(original[0]) == 0xEFu &&
        static_cast<unsigned char>(original[1]) == 0xBBu &&
        static_cast<unsigned char>(original[2]) == 0xBFu) {
        original.erase(0, 3);
    }
    // Detect dominant line ending
    const std::string eol = (original.find("\r\n") != std::string::npos || original.empty()) ? "\r\n" : "\n";

    // Split into lines (strip trailing \r)
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < original.size()) {
        size_t nl = original.find('\n', pos);
        if (nl == std::string::npos) {
            std::string ln = original.substr(pos);
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            lines.push_back(std::move(ln));
            break;
        }
        std::string ln = original.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        lines.push_back(std::move(ln));
        pos = nl + 1;
    }

    // Track whether each update was applied in place
    std::vector<bool> applied(updates.size(), false);
    std::string cur_section;

    for (std::string& line : lines) {
        std::string trimmed = trim_ascii(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') continue;
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            cur_section = trim_ascii(trimmed.substr(1, trimmed.size() - 2));
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim_ascii(line.substr(0, eq));
        for (size_t i = 0; i < updates.size(); ++i) {
            if (iequals_ascii(cur_section, updates[i].section) &&
                iequals_ascii(key, updates[i].key)) {
                // Preserve any trailing inline comment if separated by spaces + ';'
                std::string rhs = line.substr(eq + 1);
                std::string comment;
                size_t semi = rhs.find(';');
                if (semi != std::string::npos) {
                    comment = " " + trim_ascii(rhs.substr(semi));
                }
                line = updates[i].key + "=" + updates[i].value + comment;
                applied[i] = true;
            }
        }
    }

    // Group unapplied updates by section (preserving update order)
    std::vector<std::string> sec_order;
    std::map<std::string, std::vector<size_t>> pending_by_sec;
    for (size_t i = 0; i < updates.size(); ++i) {
        if (applied[i]) continue;
        std::string sec_key = to_upper_ascii(updates[i].section);
        if (!pending_by_sec.count(sec_key)) sec_order.push_back(sec_key);
        pending_by_sec[sec_key].push_back(i);
    }

    for (const std::string& sec_key : sec_order) {
        const auto& idxs = pending_by_sec[sec_key];
        // Find existing section boundaries
        size_t sec_end = std::string::npos;
        bool in_target = false;
        for (size_t li = 0; li < lines.size(); ++li) {
            std::string trimmed = trim_ascii(lines[li]);
            if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
                std::string name = trim_ascii(trimmed.substr(1, trimmed.size() - 2));
                if (in_target) {
                    sec_end = li;
                    break;
                }
                if (iequals_ascii(name, updates[idxs[0]].section)) {
                    in_target = true;
                    sec_end = lines.size();
                }
            }
        }
        if (in_target && sec_end != std::string::npos) {
            // Insert before trailing blank lines of this section
            size_t ins = sec_end;
            while (ins > 0 && trim_ascii(lines[ins - 1]).empty()) --ins;
            std::vector<std::string> to_ins;
            for (size_t idx : idxs) {
                to_ins.push_back(updates[idx].key + "=" + updates[idx].value);
            }
            lines.insert(lines.begin() + static_cast<ptrdiff_t>(ins), to_ins.begin(), to_ins.end());
        } else {
            if (!lines.empty() && !trim_ascii(lines.back()).empty()) {
                lines.emplace_back();
            }
            lines.push_back("[" + updates[idxs[0]].section + "]");
            for (size_t idx : idxs) {
                lines.push_back(updates[idx].key + "=" + updates[idx].value);
            }
        }
    }

    std::string result;
    result.reserve(original.size() + 256);
    for (size_t i = 0; i < lines.size(); ++i) {
        result += lines[i];
        result += eol;
    }
    return result;
}

inline bool sync_ymr_ini_file(const fs::path& ini_path, const fs::path& default_seed_ini,
                              const std::string& language, bool yokai_suite,
                              bool style_meter, bool living99_observe,
                              std::string& written_sha, std::string& err) {
    std::string orig_text;
    std::error_code ec;
    if (fs::exists(ini_path, ec)) {
        std::vector<uint8_t> raw;
        if (!read_file_bytes(ini_path, raw, err)) return false;
        orig_text.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    } else if (!default_seed_ini.empty() && fs::exists(default_seed_ini, ec)) {
        std::vector<uint8_t> raw;
        if (!read_file_bytes(default_seed_ini, raw, err)) return false;
        orig_text.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    }

    const std::string b_yok = yokai_suite ? "1" : "0";
    const std::string b_sty = style_meter ? "1" : "0";
    const std::string b_l99 = living99_observe ? "1" : "0";
    std::vector<IniUpdate> updates = {
        {"General",  "Language",              language},
        {"Features", "EnableYokaiMorph",      b_yok},
        {"Features", "EnableBurstCounter",    b_yok},
        {"Features", "EnableGuardianSpirit",  b_yok},
        {"Features", "EnableStyleMeter",      b_sty},
        {"Features", "EnableLiving99Observe", b_l99},
    };
    std::string updated = sync_ini_text_in_place(orig_text, updates);
    return atomic_write_bytes(ini_path, reinterpret_cast<const uint8_t*>(updated.data()),
                              updated.size(), written_sha, err);
}

inline bool sync_perf_opt_ini_file(const fs::path& ini_path, const fs::path& default_seed_ini,
                                   const std::string& preset_mode,
                                   std::string& written_sha, std::string& err) {
    std::string orig_text;
    std::error_code ec;
    if (fs::exists(ini_path, ec)) {
        std::vector<uint8_t> raw;
        if (!read_file_bytes(ini_path, raw, err)) return false;
        orig_text.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    } else if (!default_seed_ini.empty() && fs::exists(default_seed_ini, ec)) {
        std::vector<uint8_t> raw;
        if (!read_file_bytes(default_seed_ini, raw, err)) return false;
        orig_text.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    }

    std::vector<IniUpdate> updates = {
        {"General", "Preset", preset_mode},
    };
    std::string updated = sync_ini_text_in_place(orig_text, updates);
    return atomic_write_bytes(ini_path, reinterpret_cast<const uint8_t*>(updated.data()),
                              updated.size(), written_sha, err);
}

}  // namespace n3
