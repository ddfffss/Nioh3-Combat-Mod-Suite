#include "loadout_store.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <variant>
#include <vector>

namespace yokai {

namespace {

struct LJsonValue;
using LJsonArray  = std::vector<LJsonValue>;
using LJsonObject = std::vector<std::pair<std::string, LJsonValue>>;

struct LJsonValue {
    std::variant<std::nullptr_t, bool, int64_t, uint64_t, double, std::string, LJsonArray, LJsonObject> data{nullptr};

    [[nodiscard]] bool IsObject() const noexcept { return std::holds_alternative<LJsonObject>(data); }
    [[nodiscard]] bool IsArray()  const noexcept { return std::holds_alternative<LJsonArray>(data); }
    [[nodiscard]] bool IsString() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool IsBool()   const noexcept { return std::holds_alternative<bool>(data); }

    [[nodiscard]] const LJsonValue* Find(std::string_view key) const noexcept {
        if (!IsObject()) {
            return nullptr;
        }
        for (const auto& [k, v] : std::get<LJsonObject>(data)) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
};

class LJsonParser {
public:
    explicit LJsonParser(std::string_view src) noexcept : src_(src) {
        if (src_.size() >= 3u &&
            static_cast<unsigned char>(src_[0]) == 0xEFu &&
            static_cast<unsigned char>(src_[1]) == 0xBBu &&
            static_cast<unsigned char>(src_[2]) == 0xBFu) {
            pos_ = 3u;
        }
    }

    bool Parse(LJsonValue& out, std::string& err) {
        SkipWs();
        if (!ParseValue(out, 0, err)) {
            return false;
        }
        SkipWs();
        if (pos_ != src_.size()) {
            err = "trailing characters after JSON root";
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 24;

    void SkipWs() noexcept {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool Match(std::string_view lit) noexcept {
        if (src_.size() - pos_ < lit.size()) {
            return false;
        }
        if (src_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return true;
        }
        return false;
    }

    bool ParseString(std::string& out, std::string& err) {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            err = "expected '\"'";
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err = "unterminated escape";
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"');  break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/');  break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:
                        err = "unsupported escape";
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "unterminated string";
        return false;
    }

    bool ParseNumber(LJsonValue& out, std::string& err) {
        const std::size_t start = pos_;
        bool neg = false;
        bool is_float = false;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err = "invalid number";
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        const std::string tok(src_.substr(start, pos_ - start));
        char* end = nullptr;
        if (is_float) {
            const double d = std::strtod(tok.c_str(), &end);
            if (end == tok.c_str() || !std::isfinite(d)) {
                err = "invalid float";
                return false;
            }
            out.data = d;
            return true;
        }
        if (neg) {
            const long long v = std::strtoll(tok.c_str(), &end, 10);
            if (end == tok.c_str()) {
                err = "invalid int64";
                return false;
            }
            out.data = static_cast<int64_t>(v);
            return true;
        }
        const unsigned long long u = std::strtoull(tok.c_str(), &end, 10);
        if (end == tok.c_str()) {
            err = "invalid uint64";
            return false;
        }
        out.data = static_cast<uint64_t>(u);
        return true;
    }

    bool ParseValue(LJsonValue& out, int depth, std::string& err) {
        if (depth > kMaxDepth) {
            err = "nesting too deep";
            return false;
        }
        SkipWs();
        if (pos_ >= src_.size()) {
            err = "unexpected EOF";
            return false;
        }
        const char ch = src_[pos_];
        if (ch == '{') {
            ++pos_;
            LJsonObject obj;
            SkipWs();
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                out.data = std::move(obj);
                return true;
            }
            while (pos_ < src_.size()) {
                SkipWs();
                std::string key;
                if (!ParseString(key, err)) {
                    return false;
                }
                SkipWs();
                if (pos_ >= src_.size() || src_[pos_] != ':') {
                    err = "expected ':'";
                    return false;
                }
                ++pos_;
                LJsonValue val;
                if (!ParseValue(val, depth + 1, err)) {
                    return false;
                }
                obj.emplace_back(std::move(key), std::move(val));
                SkipWs();
                if (pos_ < src_.size() && src_[pos_] == ',') {
                    ++pos_;
                    continue;
                }
                if (pos_ < src_.size() && src_[pos_] == '}') {
                    ++pos_;
                    out.data = std::move(obj);
                    return true;
                }
                err = "expected ',' or '}'";
                return false;
            }
            err = "unterminated object";
            return false;
        }
        if (ch == '[') {
            ++pos_;
            LJsonArray arr;
            SkipWs();
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out.data = std::move(arr);
                return true;
            }
            while (pos_ < src_.size()) {
                LJsonValue item;
                if (!ParseValue(item, depth + 1, err)) {
                    return false;
                }
                arr.push_back(std::move(item));
                SkipWs();
                if (pos_ < src_.size() && src_[pos_] == ',') {
                    ++pos_;
                    continue;
                }
                if (pos_ < src_.size() && src_[pos_] == ']') {
                    ++pos_;
                    out.data = std::move(arr);
                    return true;
                }
                err = "expected ',' or ']'";
                return false;
            }
            err = "unterminated array";
            return false;
        }
        if (ch == '"') {
            std::string s;
            if (!ParseString(s, err)) {
                return false;
            }
            out.data = std::move(s);
            return true;
        }
        if (Match("true")) {
            out.data = true;
            return true;
        }
        if (Match("false")) {
            out.data = false;
            return true;
        }
        if (Match("null")) {
            out.data = nullptr;
            return true;
        }
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            return ParseNumber(out, err);
        }
        err = "unexpected token";
        return false;
    }

    std::string_view src_;
    std::size_t      pos_ = 0u;
};

[[nodiscard]] bool TryReadU64(const LJsonValue* v, uint64_t& out) {
    if (!v) return false;
    if (std::holds_alternative<uint64_t>(v->data)) {
        out = std::get<uint64_t>(v->data);
        return true;
    }
    if (std::holds_alternative<int64_t>(v->data)) {
        const int64_t iv = std::get<int64_t>(v->data);
        if (iv < 0) return false;
        out = static_cast<uint64_t>(iv);
        return true;
    }
    if (std::holds_alternative<double>(v->data)) {
        const double d = std::get<double>(v->data);
        if (!std::isfinite(d) || d < 0.0) return false;
        out = static_cast<uint64_t>(d);
        return true;
    }
    if (v->IsString()) {
        const auto& s = std::get<std::string>(v->data);
        if (s.empty()) return false;
        char* end = nullptr;
        const unsigned long long val = std::strtoull(s.c_str(), &end, 0);
        if (end == s.c_str()) return false;
        out = static_cast<uint64_t>(val);
        return true;
    }
    return false;
}

[[nodiscard]] bool TryReadU32(const LJsonValue* v, uint32_t& out) {
    uint64_t u = 0u;
    if (!TryReadU64(v, u) || u > 0xFFFFFFFFULL) {
        return false;
    }
    out = static_cast<uint32_t>(u);
    return true;
}

[[nodiscard]] bool TryReadFloat(const LJsonValue* v, float& out) {
    if (!v) return false;
    if (std::holds_alternative<double>(v->data)) {
        const double d = std::get<double>(v->data);
        if (!std::isfinite(d)) return false;
        out = static_cast<float>(d);
        return true;
    }
    if (std::holds_alternative<int64_t>(v->data)) {
        out = static_cast<float>(std::get<int64_t>(v->data));
        return true;
    }
    if (std::holds_alternative<uint64_t>(v->data)) {
        out = static_cast<float>(std::get<uint64_t>(v->data));
        return true;
    }
    return false;
}

[[nodiscard]] std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

[[nodiscard]] bool ParseStyleProfileObject(
    const LJsonValue&    obj,
    StyleLoadoutProfile& out_profile) noexcept {
    if (!obj.IsObject()) {
        return false;
    }
    bool any = false;
    if (const auto* slots_v = obj.Find("slots"); slots_v && slots_v->IsArray()) {
        any = true;
        const auto& arr = std::get<LJsonArray>(slots_v->data);
        const std::size_t n = std::min<std::size_t>(arr.size(), 3u);
        for (std::size_t i = 0u; i < n; ++i) {
            const auto& sobj = arr[i];
            if (!sobj.IsObject()) {
                continue;
            }
            LoadoutSlotEntry entry{};
            if (const auto* cfg_v = sobj.Find("configured"); cfg_v && cfg_v->IsBool()) {
                entry.configured = std::get<bool>(cfg_v->data);
            }
            (void)TryReadU64(sobj.Find("unique_instance_id"), entry.instance_uid);
            if (entry.instance_uid == 0u) {
                (void)TryReadU64(sobj.Find("instance_uid"), entry.instance_uid);
            }
            (void)TryReadU32(sobj.Find("soul_core_id"), entry.soul_core_id);
            if (entry.instance_uid != 0u || entry.soul_core_id != 0u) {
                entry.configured = true;
            }
            out_profile.slots[i] = entry;
        }
    }

    if (const auto* bf = obj.Find("burst_form")) {
        any = true;
        if (bf->IsString()) {
            const std::string low = ToLowerAscii(std::get<std::string>(bf->data));
            if (low == "feral" || low == "1") {
                out_profile.burst_form = BurstForm::Feral;
            } else if (low == "phantom" || low == "2") {
                out_profile.burst_form = BurstForm::Phantom;
            } else {
                out_profile.burst_form = BurstForm::Brute;
            }
        } else {
            uint32_t bfi = 0u;
            if (TryReadU32(bf, bfi) && bfi <= 2u) {
                out_profile.burst_form = static_cast<BurstForm>(bfi);
            }
        }
    }

    uint32_t gs_id = out_profile.active_gs_id;
    if (TryReadU32(obj.Find("active_gs_id"), gs_id)) {
        out_profile.active_gs_id = gs_id;
        any = true;
    }
    return any;
}

void SerializeStyleProfile(
    std::ostringstream&        oss,
    const char*                key_name,
    const StyleLoadoutProfile& prof) {
    oss << "  \"" << key_name << "\": {\n";
    oss << "    \"slots\": [\n";
    for (std::size_t i = 0u; i < 3u; ++i) {
        const auto& s = prof.slots[i];
        oss << "      { \"configured\": " << (s.configured ? "true" : "false")
            << ", \"unique_instance_id\": \"" << s.instance_uid << "\""
            << ", \"soul_core_id\": " << s.soul_core_id << " }"
            << (i < 2u ? "," : "") << "\n";
    }
    oss << "    ],\n";
    oss << "    \"burst_form\": \"" << BurstFormToString(prof.burst_form) << "\",\n";
    oss << "    \"active_gs_id\": " << prof.active_gs_id << "\n";
    oss << "  },\n";
}

} // namespace

void LoadoutStore::ResetToDefaults() noexcept {
    state_ = LoadoutState{};
    // Wave 9 Fresh-Install Recommended Dual-Style Top-10 Defaults:
    //   Samurai (武士): [273 Ippon-Datara, 589 Kasha, 533 Gozuki], Brute, 1002 Ame-no-Mitori
    //   Ninja   (忍者): [273 Ippon-Datara, 589 Kasha, 533 Gozuki], Feral, 1002 Ame-no-Mitori
    // Existing user loadout.json files override all fields cleanly on LoadFromFile/LoadFromText.
    auto& sam = state_.MutableProfile(CombatStyle::Samurai);
    sam.slots[0]     = LoadoutSlotEntry{true, 0u, 273u};
    sam.slots[1]     = LoadoutSlotEntry{true, 0u, 589u};
    sam.slots[2]     = LoadoutSlotEntry{true, 0u, 533u};
    sam.burst_form   = BurstForm::Brute;
    sam.active_gs_id = kUltimateGsAmeNoMitoriId;

    auto& nin = state_.MutableProfile(CombatStyle::Ninja);
    nin.slots[0]     = LoadoutSlotEntry{true, 0u, 273u};
    nin.slots[1]     = LoadoutSlotEntry{true, 0u, 589u};
    nin.slots[2]     = LoadoutSlotEntry{true, 0u, 533u};
    nin.burst_form   = BurstForm::Feral;
    nin.active_gs_id = kUltimateGsAmeNoMitoriId;

    state_.gs_trigger_mode = GsTriggerMode::DedicatedLtRt;
    state_.SyncLegacyMirror();
    dirty_ = false;
}

bool LoadoutStore::LoadFromText(std::string_view json_text, std::string* out_err) {
    LJsonValue root{};
    std::string err;
    LJsonParser parser(json_text);
    if (!parser.Parse(root, err) || !root.IsObject()) {
        if (out_err) {
            *out_err = err.empty() ? "root must be a JSON object" : err;
        }
        return false;
    }

    LoadoutState parsed{};
    StyleLoadoutProfile legacy_profile{};
    const bool has_legacy_profile = ParseStyleProfileObject(root, legacy_profile);

    StyleLoadoutProfile samurai_profile{};
    StyleLoadoutProfile ninja_profile{};
    const auto* sam_v = root.Find("samurai");
    const auto* nin_v = root.Find("ninja");
    const bool has_samurai = (sam_v != nullptr && sam_v->IsObject() && ParseStyleProfileObject(*sam_v, samurai_profile));
    const bool has_ninja   = (nin_v != nullptr && nin_v->IsObject() && ParseStyleProfileObject(*nin_v, ninja_profile));

    if (!has_samurai && !has_ninja) {
        // Legacy v4.0.0 migration: copy top-level loadout into BOTH Samurai and Ninja profiles!
        parsed.MutableProfile(CombatStyle::Samurai) = legacy_profile;
        parsed.MutableProfile(CombatStyle::Ninja)   = legacy_profile;
    } else if (has_samurai && !has_ninja) {
        parsed.MutableProfile(CombatStyle::Samurai) = samurai_profile;
        parsed.MutableProfile(CombatStyle::Ninja)   = has_legacy_profile ? legacy_profile : samurai_profile;
    } else if (!has_samurai && has_ninja) {
        parsed.MutableProfile(CombatStyle::Samurai) = has_legacy_profile ? legacy_profile : ninja_profile;
        parsed.MutableProfile(CombatStyle::Ninja)   = ninja_profile;
    } else {
        parsed.MutableProfile(CombatStyle::Samurai) = samurai_profile;
        parsed.MutableProfile(CombatStyle::Ninja)   = ninja_profile;
    }

    if (const auto* gm = root.Find("gs_trigger_mode")) {
        if (gm->IsString()) {
            const std::string low = ToLowerAscii(std::get<std::string>(gm->data));
            if (low == "replacenativegs" || low == "replace_native_gs" || low == "1") {
                parsed.gs_trigger_mode = GsTriggerMode::ReplaceNativeGs;
            } else {
                parsed.gs_trigger_mode = GsTriggerMode::DedicatedLtRt;
            }
        } else {
            uint32_t gmi = 0u;
            if (TryReadU32(gm, gmi) && gmi <= 1u) {
                parsed.gs_trigger_mode = static_cast<GsTriggerMode>(gmi);
            }
        }
    }

    if (const auto* hud = root.Find("hud"); hud && hud->IsObject()) {
        float ox = 0.0f;
        float oy = 0.0f;
        float sc = 1.0f;
        bool any = false;
        if (TryReadFloat(hud->Find("offset_x"), ox)) {
            parsed.hud_offset_x = std::clamp(ox, -2000.0f, 2000.0f);
            any = true;
        }
        if (TryReadFloat(hud->Find("offset_y"), oy)) {
            parsed.hud_offset_y = std::clamp(oy, -2000.0f, 2000.0f);
            any = true;
        }
        if (TryReadFloat(hud->Find("scale"), sc)) {
            parsed.hud_scale = std::clamp(sc, 0.5f, 2.5f);
            any = true;
        }
        if (const auto* ho = hud->Find("has_overrides"); ho && ho->IsBool()) {
            parsed.has_hud_overrides = std::get<bool>(ho->data);
        } else {
            parsed.has_hud_overrides = any;
        }
    }

    parsed.SyncLegacyMirror();
    state_ = parsed;
    dirty_ = false;
    return true;
}

bool LoadoutStore::LoadFromFile(
    const std::filesystem::path& path,
    bool*                        out_found,
    std::string*                 out_err) {
    if (out_found) {
        *out_found = false;
    }
    std::ifstream ifs(path, std::ios::in | std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    if (out_found) {
        *out_found = true;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return LoadFromText(oss.str(), out_err);
}

std::string LoadoutStore::SerializeToJson() const {
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"schema_version\": \"4.1.0\",\n";
    SerializeStyleProfile(oss, "samurai", state_.Profile(CombatStyle::Samurai));
    SerializeStyleProfile(oss, "ninja", state_.Profile(CombatStyle::Ninja));
    oss << "  \"gs_trigger_mode\": \"" << GsTriggerModeToString(state_.gs_trigger_mode) << "\",\n";
    oss << "  \"hud\": {\n";
    oss << "    \"has_overrides\": " << (state_.has_hud_overrides ? "true" : "false") << ",\n";
    char fbuf[128];
    std::snprintf(fbuf, sizeof(fbuf), "    \"offset_x\": %.2f,\n    \"offset_y\": %.2f,\n    \"scale\": %.3f\n",
                  static_cast<double>(state_.hud_offset_x),
                  static_cast<double>(state_.hud_offset_y),
                  static_cast<double>(state_.hud_scale));
    oss << fbuf;
    oss << "  }\n";
    oss << "}\n";
    return oss.str();
}

bool LoadoutStore::SaveToFileAtomic(const std::filesystem::path& path, std::string* out_err) const {
    try {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::filesystem::path tmp_path = path;
        tmp_path += L".tmp";

        const std::string payload = SerializeToJson();
        {
            std::ofstream ofs(tmp_path, std::ios::out | std::ios::trunc | std::ios::binary);
            if (!ofs.is_open()) {
                if (out_err) {
                    *out_err = "failed to open temp loadout file for writing";
                }
                return false;
            }
            ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            ofs.flush();
            if (!ofs.good()) {
                if (out_err) {
                    *out_err = "failed while writing temp loadout file";
                }
                return false;
            }
        }

        if (!MoveFileExW(
                tmp_path.c_str(),
                path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            if (out_err) {
                *out_err = "MoveFileExW atomic replace failed (err=" + std::to_string(GetLastError()) + ")";
            }
            std::filesystem::remove(tmp_path, ec);
            return false;
        }
        return true;
    } catch (...) {
        if (out_err) {
            *out_err = "exception during atomic loadout save";
        }
        return false;
    }
}

ReconcileReport LoadoutStore::ReconcileWithInventory(const OwnedSoulCoreInventory& inv) noexcept {
    ReconcileReport rep{};
    if (!inv.LastScanValid()) {
        return rep;
    }
    for (auto& profile : state_.styles) {
        for (auto& slot : profile.slots) {
            if (!slot.IsEquipped()) {
                continue;
            }
            // 1. Exact unique_instance_id match in player's live bag
            if (const auto* exact = inv.FindByInstanceUid(slot.instance_uid)) {
                if (slot.soul_core_id != exact->soul_core_id) {
                    slot.soul_core_id = exact->soul_core_id;
                    rep.changed = true;
                    dirty_ = true;
                }
                ++rep.kept_exact;
                continue;
            }
            // 2. Discarded/fused instance -> rebind gracefully to highest-level owned copy of same soul_core_id
            if (const auto* fallback = inv.FindBestBySoulCoreId(slot.soul_core_id)) {
                slot.instance_uid = fallback->instance_uid;
                slot.soul_core_id = fallback->soul_core_id;
                ++rep.rebound_same_id;
                rep.changed = true;
                dirty_ = true;
                continue;
            }
            // 3. Player owns ZERO copies of this Soul Core -> clear slot cleanly (NEVER allow unowned cast!)
            slot.instance_uid = 0u;
            slot.soul_core_id = 0u;
            ++rep.cleared_unowned;
            rep.changed = true;
            dirty_ = true;
        }
    }
    state_.SyncLegacyMirror();
    return rep;
}

bool LoadoutStore::EquipSlotOwned(
    CombatStyle                   style,
    uint8_t                       slot_idx,
    uint64_t                      instance_uid,
    uint32_t                      soul_core_id,
    const OwnedSoulCoreInventory& inv) noexcept {
    if (slot_idx >= 3u) {
        return false;
    }
    const OwnedSoulCoreItem* owned = nullptr;
    if (instance_uid != 0u) {
        owned = inv.FindByInstanceUid(instance_uid);
    }
    if (!owned && soul_core_id != 0u) {
        owned = inv.FindBestBySoulCoreId(soul_core_id);
    }
    if (!owned) {
        // Strict owned-only guard: refuse equipping any Soul Core not owned in bag!
        return false;
    }

    auto& dst = state_.MutableProfile(style).slots[slot_idx];
    const bool changed =
        !dst.configured || dst.instance_uid != owned->instance_uid || dst.soul_core_id != owned->soul_core_id;
    dst.configured   = true;
    dst.instance_uid = owned->instance_uid;
    dst.soul_core_id = owned->soul_core_id;
    state_.SyncLegacyMirror();
    if (changed) {
        dirty_ = true;
    }
    return true;
}

bool LoadoutStore::EquipSlotOwned(
    uint8_t                       slot_idx,
    uint64_t                      instance_uid,
    uint32_t                      soul_core_id,
    const OwnedSoulCoreInventory& inv) noexcept {
    return EquipSlotOwned(CombatStyle::Samurai, slot_idx, instance_uid, soul_core_id, inv);
}

bool LoadoutStore::UnequipSlot(CombatStyle style, uint8_t slot_idx) noexcept {
    if (slot_idx >= 3u) {
        return false;
    }
    auto& dst = state_.MutableProfile(style).slots[slot_idx];
    const bool changed = !dst.configured || dst.instance_uid != 0u || dst.soul_core_id != 0u;
    dst.configured   = true;
    dst.instance_uid = 0u;
    dst.soul_core_id = 0u;
    state_.SyncLegacyMirror();
    if (changed) {
        dirty_ = true;
    }
    return true;
}

bool LoadoutStore::UnequipSlot(uint8_t slot_idx) noexcept {
    return UnequipSlot(CombatStyle::Samurai, slot_idx);
}

void LoadoutStore::SetBurstForm(CombatStyle style, BurstForm form) noexcept {
    auto& prof = state_.MutableProfile(style);
    if (prof.burst_form != form) {
        prof.burst_form = form;
        state_.SyncLegacyMirror();
        dirty_ = true;
    }
}

void LoadoutStore::SetBurstForm(BurstForm form) noexcept {
    SetBurstForm(CombatStyle::Samurai, form);
}

void LoadoutStore::SetActiveGsId(CombatStyle style, uint32_t gs_id) noexcept {
    auto& prof = state_.MutableProfile(style);
    if (prof.active_gs_id != gs_id) {
        prof.active_gs_id = gs_id;
        state_.SyncLegacyMirror();
        dirty_ = true;
    }
}

void LoadoutStore::SetActiveGsId(uint32_t gs_id) noexcept {
    SetActiveGsId(CombatStyle::Samurai, gs_id);
}

void LoadoutStore::SetGsTriggerMode(GsTriggerMode mode) noexcept {
    if (state_.gs_trigger_mode != mode) {
        state_.gs_trigger_mode = mode;
        dirty_ = true;
    }
}

void LoadoutStore::SetHudLayout(float offset_x, float offset_y, float scale) noexcept {
    state_.has_hud_overrides = true;
    state_.hud_offset_x      = std::clamp(offset_x, -2000.0f, 2000.0f);
    state_.hud_offset_y      = std::clamp(offset_y, -2000.0f, 2000.0f);
    state_.hud_scale         = std::clamp(scale, 0.5f, 2.5f);
    dirty_ = true;
}

bool LoadoutStore::ApplyShrineAction(
    const ShrineMenuAction&       action,
    const OwnedSoulCoreInventory& inv) noexcept {
    switch (action.kind) {
        case ShrineMenuAction::Kind::EquipSlot:
            return EquipSlotOwned(action.target_style, action.slot_idx, action.instance_uid, action.soul_core_id, inv);
        case ShrineMenuAction::Kind::UnequipSlot:
            return UnequipSlot(action.target_style, action.slot_idx);
        case ShrineMenuAction::Kind::SetBurstForm:
            SetBurstForm(action.target_style, action.burst_form);
            return true;
        case ShrineMenuAction::Kind::SetClassicGs:
            SetActiveGsId(action.target_style, action.gs_id);
            return true;
        case ShrineMenuAction::Kind::SetGsTriggerMode:
            SetGsTriggerMode(action.gs_mode);
            return true;
        case ShrineMenuAction::Kind::SaveAndClose:
            dirty_ = true;
            return true;
        case ShrineMenuAction::Kind::None:
        default:
            return false;
    }
}

} // namespace yokai
