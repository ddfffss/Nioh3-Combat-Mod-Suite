#pragma once

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "vanilla_pins.hpp"
#include "win_util.hpp"

namespace n3 {

// Guarantees strict valid UTF-8 output (transcoding GBK/CP_ACP bytes cleanly when not UTF-8).
inline std::string sanitize_log_line_utf8(const std::string& raw) {
    if (raw.empty()) return {};
    // Strip embedded NULs and control chars except TAB
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == 0) continue;
        if (c < 0x20u && c != '\t') continue;
        cleaned.push_back(static_cast<char>(c));
    }
    if (cleaned.empty()) return {};

    // Fast check: is it already strict valid UTF-8?
    int wlen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                     cleaned.data(), static_cast<int>(cleaned.size()), nullptr, 0);
    if (wlen > 0) {
        return cleaned;
    }

    // Fallback 1: transcode from Windows ACP (e.g. GBK/936 on ZH Windows) -> UTF-16 -> UTF-8
    int acp_wlen = ::MultiByteToWideChar(CP_ACP, 0,
                                         cleaned.data(), static_cast<int>(cleaned.size()), nullptr, 0);
    if (acp_wlen > 0) {
        std::wstring ws(static_cast<size_t>(acp_wlen), L'\0');
        if (::MultiByteToWideChar(CP_ACP, 0, cleaned.data(), static_cast<int>(cleaned.size()),
                                  ws.data(), acp_wlen) > 0) {
            std::string u8 = wide_to_utf8(ws);
            if (!u8.empty()) return u8;
        }
    }

    // Fallback 2: lossy ASCII-safe replacement
    std::string safe;
    safe.reserve(cleaned.size());
    for (unsigned char c : cleaned) {
        safe.push_back((c >= 0x20u && c <= 0x7Eu) || c == '\t' ? static_cast<char>(c) : '?');
    }
    return safe;
}

inline std::vector<std::string> split_sanitized_lines(const std::vector<uint8_t>& raw, bool drop_first_partial) {
    std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
    // Strip UTF-8 BOM if present at byte 0
    if (!drop_first_partial && text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEFu &&
        static_cast<unsigned char>(text[1]) == 0xBBu &&
        static_cast<unsigned char>(text[2]) == 0xBFu) {
        text.erase(0, 3);
    }
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string ln = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (!ln.empty()) out.push_back(sanitize_log_line_utf8(ln));
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (drop_first_partial && !out.empty()) {
        out.erase(out.begin());
    }
    return out;
}

// Finds byte offset of the last session banner ("--------" or "========") in the file
// by scanning backward in 256 KB chunks, then returns startup lines (first 32 KB of that session)
// and tail lines (last 32 KB of the file) so multi-MB logs never lose their startup header!
inline void read_last_log_session(const fs::path& p,
                                  std::vector<std::string>& out_head_lines,
                                  std::vector<std::string>& out_tail_lines) {
    out_head_lines.clear();
    out_tail_lines.clear();
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    uint64_t fsz = fs::file_size(p, ec);
    if (ec || fsz == 0) return;

    std::string err;
    constexpr uint64_t kSmallLimit = 256ull * 1024ull;
    if (fsz <= kSmallLimit) {
        std::vector<uint8_t> raw;
        if (!read_file_bytes(p, raw, err)) return;
        auto all = split_sanitized_lines(raw, false);
        size_t last_banner = 0;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].find("--------") != std::string::npos ||
                all[i].find("========") != std::string::npos) {
                last_banner = i;
            }
        }
        out_head_lines.assign(all.begin() + static_cast<ptrdiff_t>(last_banner), all.end());
        out_tail_lines = out_head_lines;
        return;
    }

    // Large log (>256 KB): scan backward in 256 KB windows (up to 32 MB) for last session banner
    constexpr uint64_t kChunk = 256ull * 1024ull;
    constexpr uint64_t kOverlap = 64ull;
    uint64_t scan_limit = (fsz > 32ull * 1024ull * 1024ull) ? (fsz - 32ull * 1024ull * 1024ull) : 0ull;
    uint64_t session_off = 0;
    bool found_banner = false;

    uint64_t cursor = fsz;
    while (cursor > scan_limit) {
        uint64_t win_start = (cursor > kChunk) ? (cursor - kChunk) : 0ull;
        uint64_t win_end = (std::min<uint64_t>)(fsz, cursor + kOverlap);
        std::vector<uint8_t> buf;
        if (!read_file_range(p, win_start, static_cast<size_t>(win_end - win_start), buf, err)) break;
        std::string s(reinterpret_cast<const char*>(buf.data()), buf.size());
        size_t p1 = s.rfind("--------");
        size_t p2 = s.rfind("========");
        size_t best = std::string::npos;
        if (p1 != std::string::npos && p2 != std::string::npos) best = (std::max)(p1, p2);
        else if (p1 != std::string::npos) best = p1;
        else if (p2 != std::string::npos) best = p2;

        if (best != std::string::npos) {
            // Back up to start of line containing the banner
            size_t line_start = s.rfind('\n', best);
            uint64_t rel_off = (line_start == std::string::npos) ? 0ull : static_cast<uint64_t>(line_start + 1);
            session_off = win_start + rel_off;
            found_banner = true;
            break;
        }
        if (win_start == 0) break;
        cursor = win_start;
    }
    (void)found_banner;

    constexpr uint64_t kHeadBytes = 32ull * 1024ull;
    constexpr uint64_t kTailBytes = 32ull * 1024ull;
    {
        uint64_t hlen = (std::min<uint64_t>)(kHeadBytes, fsz - session_off);
        std::vector<uint8_t> hbuf;
        if (read_file_range(p, session_off, static_cast<size_t>(hlen), hbuf, err)) {
            out_head_lines = split_sanitized_lines(hbuf, false);
        }
    }
    {
        uint64_t tstart = (fsz > kTailBytes) ? (fsz - kTailBytes) : 0ull;
        if (tstart < session_off) tstart = session_off;
        std::vector<uint8_t> tbuf;
        if (read_file_range(p, tstart, static_cast<size_t>(fsz - tstart), tbuf, err)) {
            out_tail_lines = split_sanitized_lines(tbuf, tstart > session_off);
        }
    }
}

inline std::string extract_version_token(const std::vector<std::string>& lines) {
    for (const auto& ln : lines) {
        for (const char* pat : {"Game version: ", "game version: ", "ready API1 ", "Game="}) {
            size_t idx = ln.find(pat);
            if (idx != std::string::npos) {
                size_t s = idx + std::strlen(pat);
                size_t e = s;
                while (e < ln.size() && ((ln[e] >= '0' && ln[e] <= '9') || ln[e] == '.')) ++e;
                if (e > s) return ln.substr(s, e - s);
            }
        }
    }
    return {};
}

inline bool is_log_error_line(const std::string& ln) {
    std::string low = ln;
    for (char& c : low) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    // Explicitly ignore benign gameplay telemetry lines (e.g. Ame-no-Mitori dodge-cancel)
    if (low.find("[ult gs abort]") != std::string::npos) return false;

    return low.find("[error]") != std::string::npos ||
           low.find("error:") != std::string::npos ||
           low.find("[fatal]") != std::string::npos ||
           low.find("fatal:") != std::string::npos ||
           low.find("aborting") != std::string::npos ||
           low.find("unsupported game version") != std::string::npos ||
           low.find("version mismatch") != std::string::npos ||
           low.find("sha-256 mismatch") != std::string::npos ||
           low.find("hash mismatch") != std::string::npos ||
           low.find("pairing failed") != std::string::npos ||
           low.find("failed to ") != std::string::npos ||
           low.find("initialization failed") != std::string::npos ||
           low.find("hook failed") != std::string::npos ||
           low.find("install failed") != std::string::npos;
}

inline bool is_log_ok_line(const std::string& ln, const std::string& kind) {
    if (kind == "NIOH3PluginLoader") {
        return ln.find("Plugin initialized:") != std::string::npos ||
               ln.find("plugin host initialized") != std::string::npos;
    }
    if (kind == "LooseFileLoader") {
        return ln.find("Plugin initialized") != std::string::npos;
    }
    if (kind == "YokaiMorphRevival") {
        return ln.find("Installed MidHook:") != std::string::npos ||
               ln.find("initialized successfully") != std::string::npos;
    }
    if (kind == "UnrestrictedSkillSlots") {
        return ln.find("initialized successfully") != std::string::npos;
    }
    if (kind == "SenshinGP") {
        return ln.find("ready API1") != std::string::npos;
    }
    if (kind == "Nioh3PerfOpt") {
        return ln.find("initialized cleanly") != std::string::npos;
    }
    return false;
}

inline nlohmann::json inspect_single_log(const fs::path& p, const std::string& kind) {
    std::error_code ec;
    if (!fs::exists(p, ec)) {
        return {
            {"exists", false},
            {"path", path_to_utf8(p)},
            {"status", "missing"},
            {"game_version", nullptr},
            {"summary_lines", nlohmann::json::array()}
        };
    }
    std::vector<std::string> head_lines, tail_lines;
    read_last_log_session(p, head_lines, tail_lines);

    std::string ver = extract_version_token(head_lines);
    if (ver.empty()) ver = extract_version_token(tail_lines);

    bool has_error = false;
    bool has_ok = false;
    auto scan = [&](const std::vector<std::string>& lines) {
        for (const auto& ln : lines) {
            if (is_log_error_line(ln)) has_error = true;
            if (is_log_ok_line(ln, kind)) has_ok = true;
        }
    };
    scan(head_lines);
    if (&tail_lines != &head_lines) scan(tail_lines);

    std::string status = "warn";
    if (has_error) status = "error";
    else if (has_ok) status = "ok";
    if (!ver.empty() && ver != kTargetGameVersion && status == "ok") {
        status = "warn";
    }

    const auto& src_tail = tail_lines.empty() ? head_lines : tail_lines;
    nlohmann::json tail = nlohmann::json::array();
    size_t keep = (std::min<size_t>)(src_tail.size(), 12u);
    size_t start = src_tail.size() - keep;
    for (size_t i = start; i < src_tail.size(); ++i) {
        tail.push_back(src_tail[i]);
    }

    return {
        {"exists", true},
        {"path", path_to_utf8(p)},
        {"status", status},
        {"game_version", ver.empty() ? nlohmann::json(nullptr) : nlohmann::json(ver)},
        {"summary_lines", tail}
    };
}

inline nlohmann::json inspect_all_plugin_logs(const fs::path& game_dir) {
    return {
        {"NIOH3PluginLoader",      inspect_single_log(game_dir / L"logs" / L"NIOH3PluginLoader.log", "NIOH3PluginLoader")},
        {"LooseFileLoader",        inspect_single_log(game_dir / L"logs" / L"LooseFileLoader.log", "LooseFileLoader")},
        {"YokaiMorphRevival",      inspect_single_log(game_dir / L"plugins" / L"YokaiMorphRevival.log", "YokaiMorphRevival")},
        {"UnrestrictedSkillSlots", inspect_single_log(game_dir / L"plugins" / L"UnrestrictedSkillSlots.log", "UnrestrictedSkillSlots")},
        {"SenshinGP",              inspect_single_log(game_dir / L"plugins" / L"SenshinGP.log", "SenshinGP")},
        {"Nioh3PerfOpt",           inspect_single_log(game_dir / L"plugins" / L"Nioh3PerfOpt.log", "Nioh3PerfOpt")}
    };
}

}  // namespace n3
