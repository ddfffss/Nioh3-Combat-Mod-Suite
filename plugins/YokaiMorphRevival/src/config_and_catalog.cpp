#include "config_and_catalog.hpp"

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
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <variant>
#include <vector>

namespace yokai {

const char* AimModeToString(AimMode mode) noexcept {
    switch (mode) {
        case AimMode::DoubleTapLT_Or_LTL3: return "DoubleTapLT_Or_LTL3";
        case AimMode::Toggle_LTRT:         return "Toggle_LTRT";
        case AimMode::HoldLT_TapRT:        return "HoldLT_TapRT";
    }
    return "DoubleTapLT_Or_LTL3";
}

const char* CoreModeToString(CoreMode mode) noexcept {
    switch (mode) {
        case CoreMode::Morph:  return "morph";
        case CoreMode::Summon: return "summon";
    }
    return "morph";
}

const char* KbmPhysKeyToIconId(uint32_t phys_key_id) noexcept {
    switch (phys_key_id) {
        case 238u:
        case 12u:  return "btn_kbm_alt";
        case 82u:  return "btn_kbm_q";
        case 153u: return "btn_kbm_e";
        case 136u: return "btn_kbm_f";
        case 19u:  return "btn_kbm_l";
        case 427u: return "btn_kbm_m4";
        case 68u:  return "btn_kbm_m5";
        case 181u: return "btn_kbm_lmb";
        case 11u:  return "btn_kbm_rmb";
        case 13u:
        case 25u:  return "btn_kbm_shift";
        case 57u:  return "btn_kbm_tab";
        case 150u: return "btn_kbm_space";
        case 116u:
        case 489u: return "btn_kbm_enter";
        case 240u: return "btn_kbm_esc";
        default:   return "btn_kbm_alt";
    }
}

uint32_t ParseKbmKeyNameOrId(std::string_view sv, uint32_t fallback) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
    if (sv.empty()) {
        return fallback;
    }
    std::string low;
    low.reserve(sv.size());
    for (const char ch : sv) {
        low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    if (low == "lalt" || low == "alt")     return 238u;
    if (low == "ralt")                     return 12u;
    if (low == "lshift" || low == "shift") return 13u;
    if (low == "rshift")                   return 25u;
    if (low == "lctrl" || low == "ctrl")   return 162u;
    if (low == "rctrl")                    return 428u;
    if (low == "q")                        return 82u;
    if (low == "e")                        return 153u;
    if (low == "f")                        return 136u;
    if (low == "r")                        return 105u;
    if (low == "c")                        return 32u;
    if (low == "l")                        return 19u;
    if (low == "tab")                      return 57u;
    if (low == "space")                    return 150u;
    if (low == "enter")                    return 116u;
    if (low == "esc" || low == "escape")   return 240u;
    if (low == "m4" || low == "mouse4" || low == "x1") return 427u;
    if (low == "m5" || low == "mouse5" || low == "x2") return 68u;
    if (low == "mmb" || low == "mouse3")   return 299u;
    if (low == "1")                        return 56u;
    if (low == "2")                        return 37u;
    if (low == "3")                        return 74u;
    if (low == "4")                        return 121u;
    if (low == "z")                        return 151u;
    if (low == "x")                        return 53u;
    if (low == "v")                        return 51u;
    if (low == "g")                        return 184u;

    char* end = nullptr;
    const unsigned long long v = std::strtoull(low.c_str(), &end, 0);
    if (end != low.c_str() && v > 0ULL && v <= 1024ULL) {
        return static_cast<uint32_t>(v);
    }
    return fallback;
}

bool ResolveEffectiveLanguageIsEnglish(UiLanguage lang) noexcept {
    if (lang == UiLanguage::En) return true;
    if (lang == UiLanguage::Zh) return false;
    return ResolveLanguageIsEnglishForLangId(UiLanguage::Auto, static_cast<uint16_t>(::GetUserDefaultUILanguage()));
}

std::string BuildDefaultSoulCoreSummaryEn(uint32_t soul_core_id, std::string_view name_en, bool usable) {
    if (!usable) {
        return "Cut Soul Core (no summon actor, unusable)";
    }
    switch (soul_core_id) {
        case 264u: return "Nioh 2 Wheelmonk (20f ignition + continuous flame roll + crisp 13f brake)";
        case 273u: return "Nioh 2 Ippon-Datara Hammer Slam (removes Dark Realm stall + forced stagger fire pool)";
        case 303u: return "Nioh 2 Enki Leap & Spear Throw (23f i-frame leap + fast aerial toss + 5f recovery)";
        case 408u: return "Nioh 2 Magatsu Blade Waves (trimmed windup + dual synchronized wave bursts)";
        case 433u: return "Nioh 2 Yasha Water Wave (direct Purity wave without N3 combo prefix + 90f recovery)";
        case 526u: return "Nioh 2 Mezuki Great Saw Cleave (trimmed windup + 36f wide slash + 86f recovery)";
        case 533u: return "Nioh 2 Gozuki Bull Charge (15f instant ram + launch + heavy Ki-break impact)";
        case 567u: return "Nioh 2 Ryomen Fire/Water Vortex (1:1 spin cadence + dual sync + instant Confusion)";
        case 589u: return "Nioh 2 Kasha Flaming Wheel (instant wheel launch + fast homing burn + Life Drain)";
        case 604u: return "Nioh 2 Onryoki Ball-and-Chain Spin (17f escape spin + forced stagger + 123f recovery)";
        default: {
            std::string out(name_en.empty() ? "Soul Core" : name_en);
            out += " (0-frame instant-cast universal)";
            return out;
        }
    }
}

namespace {

[[nodiscard]] std::string_view TrimView(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

[[nodiscard]] bool ParseBoolValue(std::string_view sv, bool fallback) {
    const std::string low = ToLowerAscii(TrimView(sv));
    if (low == "1" || low == "true" || low == "yes" || low == "on") {
        return true;
    }
    if (low == "0" || low == "false" || low == "no" || low == "off") {
        return false;
    }
    return fallback;
}

[[nodiscard]] uint32_t ParseUInt32Value(std::string_view sv, uint32_t fallback) {
    const std::string s(TrimView(sv));
    if (s.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const unsigned long long val = std::strtoull(s.c_str(), &end, 0);
    if (end == s.c_str()) {
        return fallback;
    }
    if (s[0] == '-') {
        return 0u;
    }
    return static_cast<uint32_t>(std::min<unsigned long long>(val, 0xFFFFFFFFULL));
}

[[nodiscard]] float ParseFloatValue(std::string_view sv, float fallback, float lo, float hi) {
    const std::string s(TrimView(sv));
    if (s.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const float val = std::strtof(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(val)) {
        return fallback;
    }
    return std::clamp(val, lo, hi);
}

// ---------------------------------------------------------------------------
// Minimal Zero-Dependency Recursive-Descent JSON Parser for 84-Core Overrides
// ---------------------------------------------------------------------------

struct JsonValue;
using JsonArray  = std::vector<JsonValue>;
using JsonObject = std::vector<std::pair<std::string, JsonValue>>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject> data{nullptr};

    [[nodiscard]] bool IsObject() const noexcept { return std::holds_alternative<JsonObject>(data); }
    [[nodiscard]] bool IsArray()  const noexcept { return std::holds_alternative<JsonArray>(data); }
    [[nodiscard]] bool IsString() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool IsNumber() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool IsBool()   const noexcept { return std::holds_alternative<bool>(data); }

    [[nodiscard]] const JsonValue* FindField(std::string_view key) const noexcept {
        if (!IsObject()) {
            return nullptr;
        }
        for (const auto& [k, v] : std::get<JsonObject>(data)) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) noexcept : src_(src) {
        if (src_.size() >= 3 &&
            static_cast<unsigned char>(src_[0]) == 0xEFu &&
            static_cast<unsigned char>(src_[1]) == 0xBBu &&
            static_cast<unsigned char>(src_[2]) == 0xBFu) {
            pos_ = 3;
        }
    }

    bool Parse(JsonValue& out, std::string& err) {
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
    static constexpr int kMaxDepth = 32;

    void SkipWs() noexcept {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool MatchLiteral(std::string_view lit) noexcept {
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
                    case 'u': {
                        if (pos_ + 4 > src_.size()) {
                            err = "short \\u escape";
                            return false;
                        }
                        uint32_t cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(10 + h - 'a');
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(10 + h - 'A');
                            else {
                                err = "invalid hex in \\u escape";
                                return false;
                            }
                        }
                        // Encode BMP codepoint as UTF-8
                        if (cp < 0x80u) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800u) {
                            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else {
                            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        err = "unsupported escape sequence";
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "unterminated string";
        return false;
    }

    bool ParseNumber(double& out, std::string& err) {
        const std::size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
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
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        const std::string token(src_.substr(start, pos_ - start));
        char* end = nullptr;
        out = std::strtod(token.c_str(), &end);
        if (end == token.c_str() || !std::isfinite(out)) {
            err = "number conversion failed";
            return false;
        }
        return true;
    }

    bool ParseValue(JsonValue& out, int depth, std::string& err) {
        if (depth > kMaxDepth) {
            err = "JSON nesting too deep";
            return false;
        }
        SkipWs();
        if (pos_ >= src_.size()) {
            err = "unexpected end of JSON";
            return false;
        }
        const char ch = src_[pos_];
        if (ch == '{') {
            ++pos_;
            JsonObject obj;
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
                    err = "expected ':' in object";
                    return false;
                }
                ++pos_;
                JsonValue val;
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
                err = "expected ',' or '}' in object";
                return false;
            }
            err = "unterminated object";
            return false;
        }
        if (ch == '[') {
            ++pos_;
            JsonArray arr;
            SkipWs();
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                out.data = std::move(arr);
                return true;
            }
            while (pos_ < src_.size()) {
                JsonValue item;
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
                err = "expected ',' or ']' in array";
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
        if (MatchLiteral("true")) {
            out.data = true;
            return true;
        }
        if (MatchLiteral("false")) {
            out.data = false;
            return true;
        }
        if (MatchLiteral("null")) {
            out.data = nullptr;
            return true;
        }
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            double d = 0.0;
            if (!ParseNumber(d, err)) {
                return false;
            }
            out.data = d;
            return true;
        }
        err = "unexpected JSON token";
        return false;
    }

    std::string_view src_;
    std::size_t      pos_ = 0;
};

[[nodiscard]] bool TryReadJsonU32(const JsonValue* v, uint32_t& out) {
    if (!v) {
        return false;
    }
    if (v->IsNumber()) {
        const double d = std::get<double>(v->data);
        if (d < 0.0 || d > 4294967295.0) {
            return false;
        }
        out = static_cast<uint32_t>(std::llround(d));
        return true;
    }
    if (v->IsString()) {
        const auto& s = std::get<std::string>(v->data);
        if (s.empty()) {
            return false;
        }
        char* end = nullptr;
        const unsigned long long val = std::strtoull(s.c_str(), &end, 0);
        if (end == s.c_str()) {
            return false;
        }
        out = static_cast<uint32_t>(std::min<unsigned long long>(val, 0xFFFFFFFFULL));
        return true;
    }
    return false;
}

[[nodiscard]] bool TryReadJsonFloat(const JsonValue* v, float& out) {
    if (!v) {
        return false;
    }
    if (v->IsNumber()) {
        const double d = std::get<double>(v->data);
        if (!std::isfinite(d)) {
            return false;
        }
        out = static_cast<float>(d);
        return true;
    }
    return false;
}

} // namespace

SoulCoreCatalog::SoulCoreCatalog() {
    ResetToEmbeddedDefaults();
}

void SoulCoreCatalog::ResetToEmbeddedDefaults() {
    for (std::size_t i = 0; i < kSoulCoreCatalogCount; ++i) {
        const auto& src = kDefaultSoulCores[i];
        SoulCoreConfig dst{};
        dst.row_index           = src.row_index;
        dst.soul_core_id        = src.soul_core_id;
        dst.soul_core_hash_key  = src.soul_core_hash_key;
        dst.primary_item_id     = src.primary_item_id;
        dst.yang_seal_item_id   = src.yang_seal_item_id;
        dst.summon_chara_id     = src.summon_chara_id;
        dst.usable              = src.usable;
        dst.mode                = src.mode;
        dst.sync_position        = src.sync_position;
        dst.allow_steer          = src.allow_steer;
        dst.reiryoku_cost        = src.reiryoku_cost;
        dst.is_refined           = src.is_refined;
        dst.has_kasha_life_drain = src.has_kasha_life_drain;
        dst.early_cancel_frame   = src.early_cancel_frame;
        dst.unmorph_lead_frames = src.unmorph_lead_frames;
        dst.homing_frames       = src.homing_frames;
        dst.auto_unmorph_frame  = src.auto_unmorph_frame;
        dst.impact_quake_frame  = src.impact_quake_frame;
        dst.impact_quake_scale  = src.impact_quake_scale;
        dst.proj_grace_frames   = src.proj_grace_frames;
        dst.name_en             = src.name_en;
        dst.name_zh             = src.name_zh;
        dst.summary_zh          = src.summary_zh ? src.summary_zh : "";
        dst.summary_en          = BuildDefaultSoulCoreSummaryEn(src.soul_core_id, src.name_en ? src.name_en : "", src.usable);
        entries_[i] = std::move(dst);
    }
    RebuildIndices();
}

void SoulCoreCatalog::RebuildIndices() {
    by_soul_core_id_.clear();
    by_summon_chara_id_.clear();
    by_primary_item_id_.clear();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        by_soul_core_id_[entries_[i].soul_core_id] = i;
        if (entries_[i].summon_chara_id != 0u) {
            by_summon_chara_id_[entries_[i].summon_chara_id] = i;
        }
        if (entries_[i].primary_item_id != 0u) {
            by_primary_item_id_[entries_[i].primary_item_id] = i;
        }
    }
}

bool SoulCoreCatalog::ApplyJsonOverridesFromText(
    std::string_view    json_text,
    CatalogLoadSummary* out_summary) {
    JsonValue root{};
    std::string err;
    JsonParser parser(json_text);
    if (!parser.Parse(root, err)) {
        if (out_summary) {
            *out_summary = ComputeSummary(false, 0u, "JSON parse error: " + err);
        }
        return false;
    }

    const JsonArray* cores_arr = nullptr;
    if (root.IsArray()) {
        cores_arr = &std::get<JsonArray>(root.data);
    } else if (root.IsObject()) {
        const JsonValue* cf = root.FindField("cores");
        if (cf && cf->IsArray()) {
            cores_arr = &std::get<JsonArray>(cf->data);
        }
    }
    if (!cores_arr) {
        if (out_summary) {
            *out_summary = ComputeSummary(false, 0u, "JSON missing top-level 'cores' array");
        }
        return false;
    }

    std::size_t applied = 0u;
    for (const JsonValue& row : *cores_arr) {
        if (!row.IsObject()) {
            continue;
        }

        SoulCoreConfig* target = nullptr;
        uint32_t sc_id = 0u;
        if (TryReadJsonU32(row.FindField("soul_core_id"), sc_id)) {
            const auto it = by_soul_core_id_.find(sc_id);
            if (it != by_soul_core_id_.end()) {
                target = &entries_[it->second];
            }
        }
        if (!target) {
            uint32_t ch_id = 0u;
            if (TryReadJsonU32(row.FindField("summon_chara_id"), ch_id) ||
                TryReadJsonU32(row.FindField("summon_chara_id_int"), ch_id)) {
                const auto it = by_summon_chara_id_.find(ch_id);
                if (it != by_summon_chara_id_.end()) {
                    target = &entries_[it->second];
                }
            }
        }
        if (!target) {
            continue;
        }

        // Never enable a cut core that lacks a summon_chara_id (e.g. Snowclops row 33)
        if (const auto* u = row.FindField("usable"); u && u->IsBool()) {
            const bool req_usable = std::get<bool>(u->data);
            if (!req_usable) {
                target->usable = false;
            } else if (target->summon_chara_id != 0u) {
                target->usable = true;
            }
        }

        const JsonValue* mode_v = row.FindField("mode");
        if (!mode_v) {
            mode_v = row.FindField("recommended_mode");
        }
        if (mode_v && mode_v->IsString()) {
            const std::string low = ToLowerAscii(std::get<std::string>(mode_v->data));
            if (low == "morph") {
                target->mode = CoreMode::Morph;
            } else if (low == "summon") {
                target->mode = CoreMode::Summon;
            }
        }

        uint32_t cost_int = 0u;
        const JsonValue* cost_v = row.FindField("reiryoku_cost");
        if (!cost_v) {
            cost_v = row.FindField("reiryoku_cost_pct");
        }
        if (!cost_v) {
            cost_v = row.FindField("reiryoku_cost_pct_base500");
        }
        if (TryReadJsonU32(cost_v, cost_int)) {
            target->reiryoku_cost = std::clamp(cost_int, 0u, 200u);
        }

        if (const auto* rf = row.FindField("is_refined"); rf && rf->IsBool()) {
            target->is_refined = std::get<bool>(rf->data);
        }

        if (const auto* ld = row.FindField("has_kasha_life_drain"); ld && ld->IsBool()) {
            target->has_kasha_life_drain = std::get<bool>(ld->data);
        }

        if (const auto* sp = row.FindField("sync_position"); sp && sp->IsBool()) {
            target->sync_position = std::get<bool>(sp->data);
        }

        if (const auto* st = row.FindField("allow_steer"); st && st->IsBool()) {
            target->allow_steer = std::get<bool>(st->data);
        }

        uint32_t ecf = 0u;
        if (TryReadJsonU32(row.FindField("early_cancel_frame"), ecf)) {
            target->early_cancel_frame = std::clamp(ecf, 0u, 600u);
        }

        uint32_t ulf = 0u;
        if (TryReadJsonU32(row.FindField("unmorph_lead_frames"), ulf)) {
            target->unmorph_lead_frames = std::clamp(ulf, 0u, 120u);
        }

        uint32_t hf = 0u;
        if (TryReadJsonU32(row.FindField("homing_frames"), hf)) {
            target->homing_frames = std::clamp(hf, 0u, 120u);
        }

        uint32_t auf = 0u;
        if (TryReadJsonU32(row.FindField("auto_unmorph_frame"), auf)) {
            target->auto_unmorph_frame = std::clamp(auf, 0u, 600u);
        }

        uint32_t iqf = 0u;
        if (TryReadJsonU32(row.FindField("impact_quake_frame"), iqf)) {
            target->impact_quake_frame = std::clamp(iqf, 0u, 600u);
        }

        float iqs = 0.0f;
        if (TryReadJsonFloat(row.FindField("impact_quake_scale"), iqs)) {
            target->impact_quake_scale = std::clamp(iqs, 0.0f, 3.0f);
        }

        uint32_t pgf = 0u;
        if (TryReadJsonU32(row.FindField("proj_grace_frames"), pgf)) {
            target->proj_grace_frames = static_cast<uint16_t>(std::clamp(pgf, 0u, 600u));
        }

        if (const auto* sz = row.FindField("summary_zh"); sz && sz->IsString()) {
            target->summary_zh = std::get<std::string>(sz->data);
        } else if (const auto* sz4 = row.FindField("v4_move_name_zh"); sz4 && sz4->IsString()) {
            target->summary_zh = std::get<std::string>(sz4->data);
        } else if (const auto* sz3 = row.FindField("v3_move_name_zh"); sz3 && sz3->IsString()) {
            target->summary_zh = std::get<std::string>(sz3->data);
        }
        if (const auto* se = row.FindField("summary_en"); se && se->IsString()) {
            target->summary_en = std::get<std::string>(se->data);
        }

        ++applied;
    }

    if (out_summary) {
        *out_summary = ComputeSummary(true, applied);
    }
    return true;
}

bool SoulCoreCatalog::LoadJsonOverridesFromFile(
    const std::filesystem::path& json_path,
    CatalogLoadSummary*          out_summary) {
    std::ifstream ifs(json_path, std::ios::in | std::ios::binary);
    if (!ifs.is_open()) {
        if (out_summary) {
            *out_summary = ComputeSummary(false, 0u, "override JSON not found (using embedded 84-core defaults)");
        }
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return ApplyJsonOverridesFromText(oss.str(), out_summary);
}

const SoulCoreConfig* SoulCoreCatalog::FindBySoulCoreId(uint32_t soul_core_id) const noexcept {
    const auto it = by_soul_core_id_.find(soul_core_id);
    if (it == by_soul_core_id_.end()) {
        return nullptr;
    }
    return &entries_[it->second];
}

const SoulCoreConfig* SoulCoreCatalog::FindBySummonCharaId(uint32_t summon_chara_id) const noexcept {
    if (summon_chara_id == 0u) {
        return nullptr;
    }
    const auto it = by_summon_chara_id_.find(summon_chara_id);
    if (it == by_summon_chara_id_.end()) {
        return nullptr;
    }
    return &entries_[it->second];
}

const SoulCoreConfig* SoulCoreCatalog::FindByOverrideId(uint32_t override_id) const noexcept {
    if (override_id == 0u) {
        return nullptr;
    }
    if (const auto* by_sc = FindBySoulCoreId(override_id)) {
        return by_sc;
    }
    if (const auto* by_ch = FindBySummonCharaId(override_id)) {
        return by_ch;
    }
    const auto it = by_primary_item_id_.find(override_id);
    if (it != by_primary_item_id_.end()) {
        return &entries_[it->second];
    }
    return nullptr;
}

CatalogLoadSummary SoulCoreCatalog::ComputeSummary(
    bool        json_loaded,
    std::size_t overrides_applied,
    std::string warning) const {
    CatalogLoadSummary s{};
    s.json_loaded = json_loaded;
    s.overrides_applied = overrides_applied;
    s.warning = std::move(warning);
    for (const auto& e : entries_) {
        if (!e.usable) {
            continue;
        }
        ++s.usable_count;
        if (e.is_refined) {
            ++s.refined_count;
        }
        if (e.mode == CoreMode::Morph) {
            ++s.morph_count;
        } else {
            ++s.summon_count;
        }
        if (e.allow_steer) {
            ++s.steerable_count;
        }
    }
    return s;
}

PluginConfig ParsePluginConfigFromText(std::string_view ini_text) {
    PluginConfig cfg{};
    if (ini_text.size() >= 3 &&
        static_cast<unsigned char>(ini_text[0]) == 0xEFu &&
        static_cast<unsigned char>(ini_text[1]) == 0xBBu &&
        static_cast<unsigned char>(ini_text[2]) == 0xBFu) {
        ini_text.remove_prefix(3);
    }

    std::string current_section;
    // Track [Features] precedence over stale [General] keys & EnableGuardianSpirit over legacy EnableClassicGsRevival
    bool features_set_yokai_morph    = false;
    bool features_set_burst_counter  = false;
    bool features_set_style_meter    = false;
    bool features_set_living99       = false;
    int  gs_toggle_priority          = 0; // 1=General legacy, 2=Features legacy, 3=General new, 4=Features new

    std::size_t pos = 0;
    while (pos < ini_text.size()) {
        std::size_t eol = ini_text.find('\n', pos);
        if (eol == std::string_view::npos) {
            eol = ini_text.size();
        }
        std::string_view line = ini_text.substr(pos, eol - pos);
        pos = (eol < ini_text.size()) ? (eol + 1u) : eol;

        // Strip comments (';' or '#')
        const std::size_t semi = line.find(';');
        const std::size_t hash = line.find('#');
        const std::size_t cut = std::min(semi, hash);
        if (cut != std::string_view::npos) {
            line = line.substr(0, cut);
        }
        line = TrimView(line);
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[') {
            const std::size_t close = line.find(']');
            if (close != std::string_view::npos && close > 1u) {
                current_section = ToLowerAscii(TrimView(line.substr(1u, close - 1u)));
            }
            continue;
        }
        const bool in_features = (current_section == "features");

        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string key = ToLowerAscii(TrimView(line.substr(0, eq)));
        const std::string_view val = TrimView(line.substr(eq + 1u));

        if (key == "enabled") {
            cfg.enabled = ParseBoolValue(val, cfg.enabled);
        } else if (key == "language" || key == "lang") {
            const std::string low = ToLowerAscii(val);
            if (low == "auto" || low == "system") {
                cfg.language = UiLanguage::Auto;
            } else if (low == "zh" || low == "zh-cn" || low == "zh_cn" || low == "cn" || low == "chinese") {
                cfg.language = UiLanguage::Zh;
            } else if (low == "en" || low == "en-us" || low == "en_us" || low == "english") {
                cfg.language = UiLanguage::En;
            }
        } else if (key == "enableyokaimorph" || key == "enable_yokai_morph") {
            if (in_features || !features_set_yokai_morph) {
                cfg.enable_yokai_morph = ParseBoolValue(val, cfg.enable_yokai_morph);
                if (in_features) features_set_yokai_morph = true;
            }
        } else if (key == "enablestylemeter" || key == "enable_style_meter") {
            if (in_features || !features_set_style_meter) {
                cfg.enable_style_meter = ParseBoolValue(val, cfg.enable_style_meter);
                if (in_features) features_set_style_meter = true;
            }
        } else if (key == "enableliving99observe" || key == "enable_living99_observe") {
            if (in_features || !features_set_living99) {
                cfg.enable_living99_observe = ParseBoolValue(val, cfg.enable_living99_observe);
                if (in_features) features_set_living99 = true;
            }
        } else if (key == "enablekbmlaltremap" || key == "enable_kbm_lalt_remap") {
            cfg.enable_kbm_lalt_remap = ParseBoolValue(val, cfg.enable_kbm_lalt_remap);
        } else if (key == "aimmode") {
            const std::string low = ToLowerAscii(val);
            if (low == "toggle_ltrt" || low == "toggle") {
                cfg.aim_mode = AimMode::Toggle_LTRT;
            } else if (low == "holdlt_taprt" || low == "hold") {
                cfg.aim_mode = AimMode::HoldLT_TapRT;
            } else if (low == "doubletaplt_or_ltl3" || low == "doubletap") {
                cfg.aim_mode = AimMode::DoubleTapLT_Or_LTL3;
            }
        } else if (key == "slot1overridecoreid") {
            cfg.slot_override_core_id[0] = ParseUInt32Value(val, 0u);
        } else if (key == "slot2overridecoreid") {
            cfg.slot_override_core_id[1] = ParseUInt32Value(val, 0u);
        } else if (key == "slot3overridecoreid") {
            cfg.slot_override_core_id[2] = ParseUInt32Value(val, 0u);
        } else if (key == "enableslot4lta") {
            cfg.enable_slot4_lt_a = ParseBoolValue(val, cfg.enable_slot4_lt_a);
        } else if (key == "slot4overridecoreid") {
            cfg.slot_override_core_id[3] = ParseUInt32Value(val, 0u);
        } else if (key == "morphdamagemultiplier") {
            cfg.morph_damage_multiplier = ParseFloatValue(val, cfg.morph_damage_multiplier, 0.0f, 5.0f);
        } else if (key == "enablesuperarmor") {
            cfg.enable_super_armor = ParseBoolValue(val, cfg.enable_super_armor);
        } else if (key == "enablegrabimmunity") {
            cfg.enable_grab_immunity = ParseBoolValue(val, cfg.enable_grab_immunity);
        } else if (key == "enablemorphvfx") {
            cfg.enable_morph_vfx = ParseBoolValue(val, cfg.enable_morph_vfx);
        } else if (key == "enablemorphsteering") {
            cfg.enable_morph_steering = ParseBoolValue(val, cfg.enable_morph_steering);
        } else if (key == "steerratedegpersec") {
            cfg.steer_rate_deg_per_sec = ParseFloatValue(val, cfg.steer_rate_deg_per_sec, 0.0f, 720.0f);
        } else if (key == "reiryokucostscale") {
            cfg.reiryoku_cost_scale = ParseFloatValue(val, cfg.reiryoku_cost_scale, 0.0f, 5.0f);
        } else if (key == "yokaimatchnativecost") {
            cfg.yokai_match_native_cost = ParseBoolValue(val, false);
        } else if (key == "reiryokugainbonusscale") {
            cfg.reiryoku_gain_bonus_scale = ParseFloatValue(val, cfg.reiryoku_gain_bonus_scale, 0.0f, 10.0f);
        } else if (key == "morphtimeoutsec") {
            cfg.morph_timeout_sec = ParseFloatValue(val, cfg.morph_timeout_sec, 1.0f, 60.0f);
        } else if (key == "enabledebuglog") {
            cfg.enable_debug_log = ParseBoolValue(val, cfg.enable_debug_log);
        } else if (key == "logfirstnmorphs") {
            cfg.log_first_n_morphs = ParseUInt32Value(val, cfg.log_first_n_morphs);
        } else if (key == "enablelockonsnap") {
            cfg.enable_lock_on_snap = ParseBoolValue(val, cfg.enable_lock_on_snap);
        } else if (key == "enablelockonhoming") {
            cfg.enable_lock_on_homing = ParseBoolValue(val, cfg.enable_lock_on_homing);
        } else if (key == "lockonmaxdistancecm") {
            cfg.lock_on_max_distance_cm = ParseFloatValue(val, cfg.lock_on_max_distance_cm, 100.0f, 10000.0f);
        } else if (key == "lockonhomingratedegpersec") {
            cfg.lock_on_homing_rate_deg_per_s = ParseFloatValue(val, cfg.lock_on_homing_rate_deg_per_s, 30.0f, 1080.0f);
        } else if (key == "enabledissolvefade") {
            cfg.enable_dissolve_fade = ParseBoolValue(val, cfg.enable_dissolve_fade);
        } else if (key == "dissolveframes") {
            cfg.dissolve_frames = std::clamp(ParseUInt32Value(val, cfg.dissolve_frames), 0u, 30u);
        } else if (key == "enablecameraquake") {
            cfg.enable_camera_quake = ParseBoolValue(val, cfg.enable_camera_quake);
        } else if (key == "cameraquakescale") {
            cfg.camera_quake_scale = ParseFloatValue(val, cfg.camera_quake_scale, 0.0f, 3.0f);
        } else if (key == "enablemorphsfx") {
            cfg.enable_morph_sfx = ParseBoolValue(val, cfg.enable_morph_sfx);
        } else if (key == "morphenterseid") {
            cfg.morph_enter_se_id = ParseUInt32Value(val, cfg.morph_enter_se_id);
        } else if (key == "enablefastautounmorph") {
            cfg.enable_fast_auto_unmorph = ParseBoolValue(val, cfg.enable_fast_auto_unmorph);
        } else if (key == "fastautounmorphminframes") {
            cfg.fast_auto_unmorph_min_frames = std::clamp(ParseUInt32Value(val, cfg.fast_auto_unmorph_min_frames), 4u, 180u);
        } else if (key == "uselegacyv2keybinds") {
            cfg.use_legacy_v2_keybinds = ParseBoolValue(val, cfg.use_legacy_v2_keybinds);
        } else if (key == "enablesoulcorestatscaling") {
            cfg.enable_soul_core_stat_scaling = ParseBoolValue(val, cfg.enable_soul_core_stat_scaling);
        } else if (key == "soulcorestatscalemin") {
            cfg.soul_core_stat_scale_min = ParseFloatValue(val, cfg.soul_core_stat_scale_min, 0.25f, 1.0f);
        } else if (key == "soulcorestatscalemax") {
            cfg.soul_core_stat_scale_max = ParseFloatValue(val, cfg.soul_core_stat_scale_max, 1.0f, 5.0f);
        } else if (key == "enableburstcounter" || key == "enable_burst_counter") {
            if (in_features || !features_set_burst_counter) {
                cfg.enable_burst_counter = ParseBoolValue(val, cfg.enable_burst_counter);
                if (in_features) features_set_burst_counter = true;
            }
        } else if (key == "burstcostint" || key == "burst_cost_int") {
            cfg.burst_cost_int = std::clamp(ParseUInt32Value(val, cfg.burst_cost_int), 0u, 200u);
            cfg.burst_counter_cost = ReiryokuIntToInternal(cfg.burst_cost_int);
        } else if (key == "burstcountercost") {
            cfg.burst_counter_cost = ParseFloatValue(val, cfg.burst_counter_cost, 0.0f, 500.0f);
            cfg.burst_cost_int = ReiryokuInternalToInt(cfg.burst_counter_cost);
        } else if (key == "burstcounterbrutedr") {
            cfg.burst_counter_brute_dr = ParseFloatValue(val, cfg.burst_counter_brute_dr, 0.0f, 1.0f);
        } else if (key == "enableguardianspirit" || key == "enable_guardian_spirit") {
            const int prio = in_features ? 4 : 3;
            if (prio >= gs_toggle_priority) {
                cfg.enable_classic_gs_revival = ParseBoolValue(val, cfg.enable_classic_gs_revival);
                gs_toggle_priority = prio;
            }
        } else if (key == "enableclassicgsrevival" || key == "enable_classic_gs_revival") {
            const int prio = in_features ? 2 : 1;
            if (prio >= gs_toggle_priority) {
                cfg.enable_classic_gs_revival = ParseBoolValue(val, cfg.enable_classic_gs_revival);
                gs_toggle_priority = prio;
            }
        } else if (key == "ultgscostint" || key == "ult_gs_cost_int") {
            cfg.ult_gs_cost_int = std::clamp(ParseUInt32Value(val, cfg.ult_gs_cost_int), 0u, 200u);
        } else if (key == "classicgscostscale") {
            cfg.classic_gs_cost_scale = ParseFloatValue(val, cfg.classic_gs_cost_scale, 0.0f, 5.0f);
        } else if (key == "enableoverlayui") {
            cfg.enable_overlay_ui = ParseBoolValue(val, cfg.enable_overlay_ui);
        } else if (key == "enablecombathud") {
            cfg.enable_combat_hud = ParseBoolValue(val, cfg.enable_combat_hud);
        } else if (key == "enableshrinemenu") {
            cfg.enable_shrine_menu = ParseBoolValue(val, cfg.enable_shrine_menu);
        } else if (key == "enableshriner3fallback") {
            cfg.enable_shrine_r3_fallback = ParseBoolValue(val, cfg.enable_shrine_r3_fallback);
        } else if (key == "hudoffsetx") {
            cfg.hud_offset_x = ParseFloatValue(val, cfg.hud_offset_x, -2000.0f, 2000.0f);
        } else if (key == "hudoffsety") {
            cfg.hud_offset_y = ParseFloatValue(val, cfg.hud_offset_y, -2000.0f, 2000.0f);
        } else if (key == "hudscale") {
            cfg.hud_scale = ParseFloatValue(val, cfg.hud_scale, 0.5f, 2.5f);
            cfg.hud_orb_scale = cfg.hud_scale;
        } else if (key == "hudorbanchorx" || key == "hud_orb_anchor_x") {
            cfg.hud_orb_anchor_x = ParseFloatValue(val, cfg.hud_orb_anchor_x, 0.05f, 0.95f);
        } else if (key == "hudorbanchory" || key == "hud_orb_anchor_y") {
            cfg.hud_orb_anchor_y = ParseFloatValue(val, cfg.hud_orb_anchor_y, 0.05f, 0.95f);
        } else if (key == "hudorbscale" || key == "hud_orb_scale") {
            cfg.hud_orb_scale = ParseFloatValue(val, cfg.hud_orb_scale, 0.5f, 2.5f);
            cfg.hud_scale = cfg.hud_orb_scale;
        } else if (key == "hudshoworblabels" || key == "hud_show_orb_labels") {
            cfg.hud_show_orb_labels = ParseBoolValue(val, cfg.hud_show_orb_labels);
        } else if (key == "aimdoubletapwindowms" || key == "aim_double_tap_window_ms") {
            cfg.aim_double_tap_window_ms = std::clamp(ParseUInt32Value(val, cfg.aim_double_tap_window_ms), 100u, 800u);
        } else if (key == "kbmyokaimodkey" || key == "kbm_yokai_mod_key") {
            cfg.kbm_yokai_mod_key = ParseKbmKeyNameOrId(val, cfg.kbm_yokai_mod_key);
        } else if (key == "kbmslot1key" || key == "kbm_slot1_key") {
            cfg.kbm_slot_keys[0] = ParseKbmKeyNameOrId(val, cfg.kbm_slot_keys[0]);
        } else if (key == "kbmslot2key" || key == "kbm_slot2_key") {
            cfg.kbm_slot_keys[1] = ParseKbmKeyNameOrId(val, cfg.kbm_slot_keys[1]);
        } else if (key == "kbmslot3key" || key == "kbm_slot3_key") {
            cfg.kbm_slot_keys[2] = ParseKbmKeyNameOrId(val, cfg.kbm_slot_keys[2]);
        } else if (key == "kbmburstkey" || key == "kbm_burst_key") {
            cfg.kbm_burst_key = ParseKbmKeyNameOrId(val, cfg.kbm_burst_key);
        } else if (key == "kbmultgskey" || key == "kbm_ult_gs_key") {
            cfg.kbm_ult_gs_key = ParseKbmKeyNameOrId(val, cfg.kbm_ult_gs_key);
        } else if (key == "kbmshrinemenukey" || key == "kbm_shrine_menu_key") {
            cfg.kbm_shrine_menu_key = ParseKbmKeyNameOrId(val, cfg.kbm_shrine_menu_key);
        } else if (key == "defaultfilterrefinedonly" || key == "default_filter_refined_only") {
            cfg.default_filter_refined_only = ParseBoolValue(val, cfg.default_filter_refined_only);
        } else if (key == "canceldissolveframes" || key == "cancel_dissolve_frames") {
            cfg.cancel_dissolve_frames = std::clamp(ParseUInt32Value(val, cfg.cancel_dissolve_frames), 0u, 30u);
        } else if (key == "talismankipulsecancelenabled" || key == "talisman_kipulse_cancel_enabled") {
            cfg.talisman_kipulse_cancel_enabled = ParseBoolValue(val, cfg.talisman_kipulse_cancel_enabled);
        } else if (key == "kashalifedrainpct" || key == "kasha_life_drain_pct") {
            cfg.kasha_life_drain_pct = ParseFloatValue(val, cfg.kasha_life_drain_pct, 0.0f, 0.50f);
        } else if (key == "enablevanillasealwatchdog" || key == "enable_vanilla_seal_watchdog") {
            cfg.enable_vanilla_seal_watchdog = ParseBoolValue(val, cfg.enable_vanilla_seal_watchdog);
        }
    }

    if (cfg.soul_core_stat_scale_max < cfg.soul_core_stat_scale_min) {
        cfg.soul_core_stat_scale_max = cfg.soul_core_stat_scale_min;
    }

    if (cfg.yokai_match_native_cost) {
        cfg.burst_counter_cost = ReiryokuIntToInternalScaled(cfg.burst_cost_int, true);
    }

    return cfg;
}

PluginConfig LoadPluginConfigFromFile(const std::filesystem::path& ini_path, bool* out_found_file) {
    std::ifstream ifs(ini_path, std::ios::in | std::ios::binary);
    if (!ifs.is_open()) {
        if (out_found_file) {
            *out_found_file = false;
        }
        return PluginConfig{};
    }
    if (out_found_file) {
        *out_found_file = true;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return ParsePluginConfigFromText(oss.str());
}

float ComputeFixedReiryokuCostInternal(
    uint32_t displayed_cost_int,
    float    cost_scale,
    bool     match_native) noexcept {
    if (displayed_cost_int == 0u || !std::isfinite(cost_scale) || cost_scale <= 0.0f) {
        return 0.0f;
    }
    if (match_native) {
        return QuoteYokaiCast(YokaiOrbLabel(displayed_cost_int, cost_scale), true).raw;
    }
    return ReiryokuIntToInternal(displayed_cost_int) * cost_scale;
}

float ComputeEffectiveReiryokuCost(
    const SoulCoreConfig& core,
    float                 cost_scale) noexcept {
    return ComputeFixedReiryokuCostInternal(core.reiryoku_cost, cost_scale);
}

float ComputeEffectiveReiryokuCost(
    const SoulCoreConfig& core,
    float                 /*unused_max_reiryoku*/,
    float                 cost_scale) noexcept {
    return ComputeFixedReiryokuCostInternal(core.reiryoku_cost, cost_scale);
}

} // namespace yokai
