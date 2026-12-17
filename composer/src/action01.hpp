#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

#include "nlohmann/json.hpp"
#include "sha256.hpp"
#include "win_util.hpp"

namespace n3 {

struct WeaponActionValidation {
    bool ok = false;
    uint32_t n_sec1 = 0;
    uint32_t n_sec2 = 0;
    uint32_t n_sec3 = 0;
    uint32_t sum_list1 = 0;
    uint32_t contacts_consumed = 0;
    std::string error;
};

struct ActionStateLists {
    std::array<std::vector<uint16_t>, 8> lists;
    uint16_t orig_blen = 0;

    uint16_t min_blen() const {
        size_t u16_cnt = 0;
        for (const auto& l : lists) u16_cnt += 1u + l.size();
        return static_cast<uint16_t>(align_up_sz(u16_cnt * 2u, 16u));
    }

    std::vector<uint8_t> pack(bool preserve_blen) const {
        uint16_t mb = min_blen();
        uint16_t blen = (preserve_blen && orig_blen > mb) ? orig_blen : mb;
        std::vector<uint8_t> buf(blen, 0);
        size_t pos = 0;
        for (const auto& l : lists) {
            wr_u16(buf.data() + pos, static_cast<uint16_t>(l.size()));
            pos += 2;
            for (uint16_t v : l) {
                wr_u16(buf.data() + pos, v);
                pos += 2;
            }
        }
        return buf;
    }
};

class WeaponAction01 {
public:
    std::array<std::vector<uint8_t>, 16> raw_sections;
    std::array<uint8_t, 0x40> s0_header{};
    uint32_t u32_0_delta = 0x20;
    uint16_t n_sec1 = 0, sz_sec1 = 0;
    uint16_t n_sec2 = 0, sz_sec2 = 0;
    uint16_t n_sec3 = 0, u0e = 0, sz_sec3 = 0;
    uint16_t n_sec9 = 0, n_sec15 = 0;
    std::vector<ActionStateLists> states;
    std::vector<std::array<uint8_t, 336>> sec1_records;
    std::vector<std::array<uint8_t, 128>> sec3_records;

    static bool looks_like_action01(const std::vector<uint8_t>& blob) {
        if (blob.size() < 0x84 + 0x40) return false;
        if (rd_u32(blob.data()) != 16u) return false;
        uint32_t s0_off = rd_u32(blob.data() + 4);
        uint32_t s0_sz = rd_u32(blob.data() + 8);
        if (static_cast<uint64_t>(s0_off) + s0_sz > blob.size() || s0_sz < 0x40) return false;
        return rd_u16(blob.data() + s0_off + 6) == 336u;
    }

    bool parse(const std::vector<uint8_t>& blob, std::string& err) {
        if (blob.size() < 0x84) {
            err = "WeaponAction01 blob smaller than 16-section header";
            return false;
        }
        uint32_t sec_cnt = rd_u32(blob.data());
        if (sec_cnt != 16u) {
            err = "WeaponAction01 sec_count=" + std::to_string(sec_cnt) + " != 16";
            return false;
        }
        for (size_t s = 0; s < 16; ++s) {
            uint32_t off = rd_u32(blob.data() + 4 + s * 8);
            uint32_t sz = rd_u32(blob.data() + 8 + s * 8);
            if (static_cast<uint64_t>(off) + sz > blob.size()) {
                err = "WeaponAction01 sec[" + std::to_string(s) + "] overflows blob";
                return false;
            }
            raw_sections[s].assign(blob.begin() + off, blob.begin() + off + sz);
        }

        const auto& s0 = raw_sections[0];
        if (s0.size() < 0x40) {
            err = "WeaponAction01 sec0 < 0x40 bytes";
            return false;
        }
        std::memcpy(s0_header.data(), s0.data(), 0x40);
        uint32_t s0_data_len = rd_u32(s0.data() + 0x00);
        if (s0_data_len > s0.size() || (s0.size() - s0_data_len) != 0x20u) {
            err = "WeaponAction01 sec0+0x00 s0_data_len != len(sec0)-0x20";
            return false;
        }
        u32_0_delta = static_cast<uint32_t>(s0.size() - s0_data_len);

        n_sec1 = rd_u16(s0.data() + 0x04);
        sz_sec1 = rd_u16(s0.data() + 0x06);
        n_sec2 = rd_u16(s0.data() + 0x08);
        sz_sec2 = rd_u16(s0.data() + 0x0A);
        n_sec3 = rd_u16(s0.data() + 0x0C);
        u0e = rd_u16(s0.data() + 0x0E);
        sz_sec3 = rd_u16(s0.data() + 0x10);
        n_sec9 = rd_u16(s0.data() + 0x26);
        n_sec15 = rd_u16(s0.data() + 0x34);

        if (sz_sec1 != 336u || static_cast<size_t>(n_sec1) * 336u != raw_sections[1].size()) {
            err = "WeaponAction01 sec1 stride/size mismatch";
            return false;
        }
        if (sz_sec2 != 192u || static_cast<size_t>(n_sec2) * 192u != raw_sections[2].size()) {
            err = "WeaponAction01 sec2 stride/size mismatch";
            return false;
        }
        if (sz_sec3 != 128u || static_cast<size_t>(n_sec3) * 128u != raw_sections[3].size()) {
            err = "WeaponAction01 sec3 stride/size mismatch";
            return false;
        }
        if (n_sec3 >= 65535u) {
            err = "WeaponAction01 n_sec3 >= 65535 (u16 overflow)";
            return false;
        }

        const size_t tbl_end = align_up_sz(0x40u + static_cast<size_t>(n_sec1) * 2u, 16u);
        if (tbl_end > s0.size()) {
            err = "WeaponAction01 sec0 length table overflows sec0";
            return false;
        }
        size_t sum_blen = 0;
        std::vector<uint16_t> lengths(n_sec1);
        for (size_t i = 0; i < n_sec1; ++i) {
            lengths[i] = rd_u16(s0.data() + 0x40 + i * 2);
            if ((lengths[i] % 16u) != 0) {
                err = "WeaponAction01 state[" + std::to_string(i) + "] block len not 16B aligned";
                return false;
            }
            sum_blen += lengths[i];
        }
        if (tbl_end + sum_blen != s0.size()) {
            err = "WeaponAction01 sec0 size mismatch vs state block lengths";
            return false;
        }

        states.clear();
        states.reserve(n_sec1);
        size_t pos = tbl_end;
        for (size_t i = 0; i < n_sec1; ++i) {
            uint16_t blen = lengths[i];
            ActionStateLists st;
            st.orig_blen = blen;
            size_t cpos = 0;
            for (size_t li = 0; li < 8; ++li) {
                if (cpos + 2 > blen) {
                    err = "WeaponAction01 state[" + std::to_string(i) + "] list[" + std::to_string(li) + "] truncated";
                    return false;
                }
                uint16_t cnt = rd_u16(s0.data() + pos + cpos);
                cpos += 2;
                if (cpos + static_cast<size_t>(cnt) * 2u > blen) {
                    err = "WeaponAction01 state[" + std::to_string(i) + "] list[" + std::to_string(li) + "] items truncated";
                    return false;
                }
                st.lists[li].resize(cnt);
                for (uint16_t k = 0; k < cnt; ++k) {
                    st.lists[li][k] = rd_u16(s0.data() + pos + cpos + k * 2u);
                }
                cpos += static_cast<size_t>(cnt) * 2u;
            }
            for (size_t k = cpos; k < blen; ++k) {
                if (s0[pos + k] != 0) {
                    err = "WeaponAction01 nonzero pad inside state[" + std::to_string(i) + "] chunk";
                    return false;
                }
            }
            states.push_back(std::move(st));
            pos += blen;
        }

        sec1_records.resize(n_sec1);
        for (size_t i = 0; i < n_sec1; ++i) {
            std::memcpy(sec1_records[i].data(), raw_sections[1].data() + i * 336u, 336u);
        }
        sec3_records.resize(n_sec3);
        for (size_t i = 0; i < n_sec3; ++i) {
            std::memcpy(sec3_records[i].data(), raw_sections[3].data() + i * 128u, 128u);
        }
        return true;
    }

    uint16_t state_action_code(size_t idx) const {
        return rd_u16(sec1_records[idx].data() + 0x0C);
    }

    bool has_action_code(uint16_t code) const {
        for (size_t i = 0; i < sec1_records.size(); ++i) {
            if (state_action_code(i) == code) return true;
        }
        return false;
    }

    WeaponActionValidation validate(bool check_u0e_header = true) const {
        WeaponActionValidation v;
        v.n_sec1 = static_cast<uint32_t>(sec1_records.size());
        v.n_sec2 = n_sec2;
        v.n_sec3 = static_cast<uint32_t>(sec3_records.size());
        if (states.size() != sec1_records.size()) {
            v.error = "states.size() != sec1_records.size()";
            return v;
        }
        if (v.n_sec1 >= 65535u) {
            v.error = "n_sec1 >= 65535 (u16 overflow)";
            return v;
        }
        if (v.n_sec3 >= 65535u) {
            v.error = "n_sec3=" + std::to_string(v.n_sec3) + " >= 65535 (u16 overflow)";
            return v;
        }
        if (sz_sec1 != 336u || sz_sec2 != 192u || sz_sec3 != 128u) {
            v.error = "invalid section strides";
            return v;
        }
        if (static_cast<size_t>(n_sec2) * 192u != raw_sections[2].size()) {
            v.error = "sec2 size mismatch";
            return v;
        }

        uint32_t total_l1 = 0;
        uint32_t contact_cursor = 0;
        for (size_t si = 0; si < states.size(); ++si) {
            const auto& st = states[si];
            // Sequential sec2 contact span invariant (exact mirror of check_contacts.py)
            const auto& l0 = st.lists[0];
            uint32_t end_c = contact_cursor + static_cast<uint32_t>(l0.size());
            if (end_c > n_sec2) {
                v.error = "state[" + std::to_string(si) + "] sec2 contact OOB: end=" +
                          std::to_string(end_c) + " > n_sec2=" + std::to_string(n_sec2);
                return v;
            }
            for (size_t k = 0; k < l0.size(); ++k) {
                if (l0[k] != contact_cursor + k) {
                    v.error = "state[" + std::to_string(si) + "] non-sequential sec2 list[0] at k=" +
                              std::to_string(k) + " (got " + std::to_string(l0[k]) + ", expected " +
                              std::to_string(contact_cursor + k) + ")";
                    return v;
                }
            }
            contact_cursor = end_c;

            // Bounds checks on list[1], list[2], list[7]
            for (uint16_t r : st.lists[1]) {
                if (r >= v.n_sec3) {
                    v.error = "state[" + std::to_string(si) + "] list[1] sec3 idx " +
                              std::to_string(r) + " >= " + std::to_string(v.n_sec3);
                    return v;
                }
            }
            for (uint16_t r : st.lists[2]) {
                if (r >= n_sec9) {
                    v.error = "state[" + std::to_string(si) + "] list[2] sec9 idx " +
                              std::to_string(r) + " >= " + std::to_string(n_sec9);
                    return v;
                }
            }
            for (uint16_t r : st.lists[7]) {
                if (r >= n_sec15) {
                    v.error = "state[" + std::to_string(si) + "] list[7] sec15 idx " +
                              std::to_string(r) + " >= " + std::to_string(n_sec15);
                    return v;
                }
            }
            total_l1 += static_cast<uint32_t>(st.lists[1].size());
        }

        v.sum_list1 = total_l1;
        v.contacts_consumed = contact_cursor;
        if (total_l1 > 65534u) {
            v.error = "sum_list1=" + std::to_string(total_l1) + " > 65534 (u16 overflow!)";
            return v;
        }
        if (check_u0e_header && u0e != total_l1) {
            v.error = "sec0+0x0E u0e=" + std::to_string(u0e) + " != sum_list1=" + std::to_string(total_l1);
            return v;
        }
        if (contact_cursor != n_sec2) {
            v.error = "sec2 cumulative contacts=" + std::to_string(contact_cursor) +
                      " != n_sec2=" + std::to_string(n_sec2);
            return v;
        }
        v.ok = true;
        return v;
    }

    bool to_bytes(bool preserve_state_blen, bool update_sum_list1,
                  std::vector<uint8_t>& out, std::string& err) {
        const size_t n1 = sec1_records.size();
        const size_t n3 = sec3_records.size();
        if (n1 != states.size() || n1 >= 65535u || n3 >= 65535u) {
            err = "WeaponAction01::to_bytes count overflow";
            return false;
        }
        uint32_t sum_l1 = 0;
        for (const auto& st : states) sum_l1 += static_cast<uint32_t>(st.lists[1].size());
        if (sum_l1 > 65534u) {
            err = "WeaponAction01::to_bytes sum_list1=" + std::to_string(sum_l1) + " > 65534";
            return false;
        }

        std::vector<std::vector<uint8_t>> chunks;
        chunks.reserve(n1);
        size_t total_chunks = 0;
        for (const auto& st : states) {
            chunks.push_back(st.pack(preserve_state_blen));
            total_chunks += chunks.back().size();
        }
        const size_t tbl_end = align_up_sz(0x40u + n1 * 2u, 16u);
        const size_t s0_len = tbl_end + total_chunks;
        std::vector<uint8_t> s0(s0_len, 0);

        std::array<uint8_t, 0x40> hdr = s0_header;
        wr_u32(hdr.data() + 0x00, static_cast<uint32_t>(s0_len - u32_0_delta));
        wr_u16(hdr.data() + 0x04, static_cast<uint16_t>(n1));
        wr_u16(hdr.data() + 0x0C, static_cast<uint16_t>(n3));
        if (update_sum_list1) {
            wr_u16(hdr.data() + 0x0E, static_cast<uint16_t>(sum_l1));
            u0e = static_cast<uint16_t>(sum_l1);
        }
        n_sec1 = static_cast<uint16_t>(n1);
        n_sec3 = static_cast<uint16_t>(n3);

        std::memcpy(s0.data(), hdr.data(), 0x40);
        for (size_t i = 0; i < n1; ++i) {
            wr_u16(s0.data() + 0x40 + i * 2u, static_cast<uint16_t>(chunks[i].size()));
        }
        size_t pos = tbl_end;
        for (const auto& c : chunks) {
            std::memcpy(s0.data() + pos, c.data(), c.size());
            pos += c.size();
        }

        std::array<std::vector<uint8_t>, 16> secs;
        size_t total_len = 0x84;
        for (size_t s = 0; s < 16; ++s) {
            if (s == 0) {
                secs[s] = std::move(s0);
            } else if (s == 1) {
                secs[s].resize(n1 * 336u);
                for (size_t i = 0; i < n1; ++i) {
                    std::memcpy(secs[s].data() + i * 336u, sec1_records[i].data(), 336u);
                }
            } else if (s == 3) {
                secs[s].resize(n3 * 128u);
                for (size_t i = 0; i < n3; ++i) {
                    std::memcpy(secs[s].data() + i * 128u, sec3_records[i].data(), 128u);
                }
            } else {
                secs[s] = raw_sections[s];
            }
            total_len += secs[s].size();
        }

        out.assign(total_len, 0);
        wr_u32(out.data(), 16u);
        uint32_t cur = 0x84u;
        for (size_t s = 0; s < 16; ++s) {
            uint32_t ssz = static_cast<uint32_t>(secs[s].size());
            wr_u32(out.data() + 4 + s * 8, cur);
            wr_u32(out.data() + 8 + s * 8, ssz);
            if (ssz > 0) std::memcpy(out.data() + cur, secs[s].data(), ssz);
            cur += ssz;
        }
        return true;
    }

    static bool parse_u16_hex_or_int(const nlohmann::json& j, uint16_t& out) {
        if (j.is_number_unsigned() || j.is_number_integer()) {
            int64_t v = j.get<int64_t>();
            if (v < 0 || v > 0xFFFF) return false;
            out = static_cast<uint16_t>(v);
            return true;
        }
        if (j.is_string()) {
            std::string s = j.get<std::string>();
            try {
                unsigned long v = std::stoul(s, nullptr, 0);
                if (v > 0xFFFFu) return false;
                out = static_cast<uint16_t>(v);
                return true;
            } catch (...) {
                return false;
            }
        }
        return false;
    }

    bool apply_combat_entry_ops(const nlohmann::json& entry_ops, std::string& err) {
        const size_t base_n3 = sec3_records.size();
        size_t appended_n3 = 0;
        if (entry_ops.contains("append_sec3")) {
            const auto& arr = entry_ops.at("append_sec3");
            if (!arr.is_array()) {
                err = "combat_ops append_sec3 must be array";
                return false;
            }
            for (const auto& item : arr) {
                std::vector<uint8_t> b;
                if (!item.is_string() || !parse_hex_bytes(item.get<std::string>(), b) || b.size() != 128u) {
                    err = "combat_ops append_sec3 item must be 256-char hex (128B)";
                    return false;
                }
                if (sec3_records.size() >= 65534u) {
                    err = "combat_ops sec3 overflow (>= 65534)";
                    return false;
                }
                std::array<uint8_t, 128> rec{};
                std::memcpy(rec.data(), b.data(), 128u);
                sec3_records.push_back(rec);
                ++appended_n3;
            }
        }

        auto resolve_rule_id = [&](int64_t r, uint16_t& out) -> bool {
            if (r >= 0) {
                if (static_cast<size_t>(r) >= base_n3) {
                    err = "combat_ops base rule id out of range: " + std::to_string(r);
                    return false;
                }
                out = static_cast<uint16_t>(r);
                return true;
            }
            size_t local_idx = static_cast<size_t>(-r - 1);
            if (local_idx >= appended_n3) {
                err = "combat_ops local rule id out of range: " + std::to_string(r);
                return false;
            }
            size_t resolved = base_n3 + local_idx;
            if (resolved >= 65535u) {
                err = "combat_ops resolved rule id >= 65535";
                return false;
            }
            out = static_cast<uint16_t>(resolved);
            return true;
        };

        auto check_state = [&](const nlohmann::json& op, size_t& state_idx) -> bool {
            if (!op.contains("state_idx") || !op.contains("action_code")) {
                err = "combat_ops missing state_idx or action_code";
                return false;
            }
            state_idx = op.at("state_idx").get<size_t>();
            uint16_t expected_code = 0;
            if (!parse_u16_hex_or_int(op.at("action_code"), expected_code)) {
                err = "combat_ops invalid action_code";
                return false;
            }
            if (state_idx >= sec1_records.size()) {
                err = "combat_ops state_idx OOB: " + std::to_string(state_idx);
                return false;
            }
            uint16_t actual = state_action_code(state_idx);
            if (actual != expected_code) {
                err = "combat_ops state[" + std::to_string(state_idx) + "] action_code mismatch: got " +
                      std::to_string(actual) + ", expected " + std::to_string(expected_code);
                return false;
            }
            return true;
        };

        if (!entry_ops.contains("ops") || !entry_ops.at("ops").is_array()) {
            err = "combat_ops missing ops array";
            return false;
        }

        for (const auto& op : entry_ops.at("ops")) {
            const std::string kind = op.at("op").get<std::string>();
            if (kind == "append_sec1_state") {
                uint16_t code = 0;
                if (!parse_u16_hex_or_int(op.at("action_code"), code)) {
                    err = "append_sec1_state invalid action_code";
                    return false;
                }
                if (has_action_code(code)) {
                    err = "append_sec1_state duplicate action_code " + std::to_string(code);
                    return false;
                }
                std::vector<uint8_t> raw336;
                if (!parse_hex_bytes(op.at("raw_336_hex").get<std::string>(), raw336) || raw336.size() != 336u) {
                    err = "append_sec1_state raw_336_hex must be 336B";
                    return false;
                }
                if (rd_u16(raw336.data() + 0x0C) != code) {
                    err = "append_sec1_state raw_336 action_code mismatch";
                    return false;
                }
                ActionStateLists st{};
                if (op.contains("lists")) {
                    const auto& ls = op.at("lists");
                    if (!ls.is_array() || ls.size() != 8) {
                        err = "append_sec1_state lists must have 8 elements";
                        return false;
                    }
                    for (size_t li = 0; li < 8; ++li) {
                        for (const auto& item : ls[li]) {
                            if (li == 1) {
                                uint16_t r = 0;
                                if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                                st.lists[1].push_back(r);
                            } else {
                                st.lists[li].push_back(item.get<uint16_t>());
                            }
                        }
                    }
                } else if (op.contains("list1")) {
                    for (const auto& item : op.at("list1")) {
                        uint16_t r = 0;
                        if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                        st.lists[1].push_back(r);
                    }
                }
                if (!st.lists[0].empty()) {
                    err = "append_sec1_state lists[0] must be empty to preserve sequential sec2 contacts";
                    return false;
                }
                std::array<uint8_t, 336> s1rec{};
                std::memcpy(s1rec.data(), raw336.data(), 336u);
                sec1_records.push_back(s1rec);
                states.push_back(std::move(st));
            } else if (kind == "list1_remove_values") {
                size_t si = 0;
                if (!check_state(op, si)) return false;
                std::unordered_set<uint16_t> rem;
                for (const auto& item : op.at("rules")) {
                    uint16_t r = 0;
                    if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                    rem.insert(r);
                }
                auto& l1 = states[si].lists[1];
                l1.erase(std::remove_if(l1.begin(), l1.end(),
                                        [&](uint16_t v) { return rem.count(v) != 0; }),
                         l1.end());
            } else if (kind == "list1_insert_before" || kind == "list1_insert_after") {
                size_t si = 0;
                if (!check_state(op, si)) return false;
                uint16_t anchor = 0;
                if (!resolve_rule_id(op.at("anchor_rule").get<int64_t>(), anchor)) return false;
                std::vector<uint16_t> ins;
                for (const auto& item : op.at("rules")) {
                    uint16_t r = 0;
                    if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                    ins.push_back(r);
                }
                auto& l1 = states[si].lists[1];
                auto it = std::find(l1.begin(), l1.end(), anchor);
                if (it == l1.end()) {
                    err = kind + ": anchor_rule " + std::to_string(anchor) +
                          " not found in state[" + std::to_string(si) + "]";
                    return false;
                }
                if (kind == "list1_insert_after") ++it;
                l1.insert(it, ins.begin(), ins.end());
            } else if (kind == "list1_append") {
                size_t si = 0;
                if (!check_state(op, si)) return false;
                bool skip = op.value("skip_if_present", true);
                auto& l1 = states[si].lists[1];
                for (const auto& item : op.at("rules")) {
                    uint16_t r = 0;
                    if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                    if (skip && std::find(l1.begin(), l1.end(), r) != l1.end()) continue;
                    l1.push_back(r);
                }
            } else if (kind == "list1_replace") {
                size_t si = 0;
                if (!check_state(op, si)) return false;
                uint16_t old_r = 0;
                if (!resolve_rule_id(op.at("old_rule").get<int64_t>(), old_r)) return false;
                std::vector<uint16_t> repl;
                if (op.contains("new_rules")) {
                    for (const auto& item : op.at("new_rules")) {
                        uint16_t r = 0;
                        if (!resolve_rule_id(item.get<int64_t>(), r)) return false;
                        repl.push_back(r);
                    }
                } else {
                    uint16_t r = 0;
                    if (!resolve_rule_id(op.at("new_rule").get<int64_t>(), r)) return false;
                    repl.push_back(r);
                }
                bool replace_all = op.value("replace_all", false);
                auto& l1 = states[si].lists[1];
                size_t count_replaced = 0;
                std::vector<uint16_t> next_l1;
                next_l1.reserve(l1.size() + repl.size());
                for (uint16_t v : l1) {
                    if (v == old_r && (replace_all || count_replaced == 0)) {
                        next_l1.insert(next_l1.end(), repl.begin(), repl.end());
                        ++count_replaced;
                    } else {
                        next_l1.push_back(v);
                    }
                }
                if (count_replaced == 0) {
                    err = "list1_replace: old_rule " + std::to_string(old_r) +
                          " not found in state[" + std::to_string(si) + "]";
                    return false;
                }
                l1 = std::move(next_l1);
            } else if (kind == "set_sec1_bytes") {
                size_t si = 0;
                if (!check_state(op, si)) return false;
                size_t off = op.at("offset").get<size_t>();
                std::vector<uint8_t> nb;
                if (!parse_hex_bytes(op.at("bytes_hex").get<std::string>(), nb) || off + nb.size() > 336u) {
                    err = "set_sec1_bytes invalid offset or hex length";
                    return false;
                }
                if (op.contains("expected_old_hex") && op.at("expected_old_hex").is_string()) {
                    std::vector<uint8_t> ob;
                    if (!parse_hex_bytes(op.at("expected_old_hex").get<std::string>(), ob) ||
                        ob.size() != nb.size() ||
                        std::memcmp(sec1_records[si].data() + off, ob.data(), ob.size()) != 0) {
                        err = "set_sec1_bytes expected_old_hex mismatch on state[" + std::to_string(si) + "]";
                        return false;
                    }
                }
                std::memcpy(sec1_records[si].data() + off, nb.data(), nb.size());
            } else {
                err = "Unknown combat_ops op: " + kind;
                return false;
            }
        }
        return true;
    }

    bool apply_dash_tracking_entry(size_t state_idx, uint16_t expected_code,
                                   size_t offset_in_sec1, const std::vector<uint8_t>& curve_bytes,
                                   std::string& err) {
        if (offset_in_sec1 != 0x130u || (curve_bytes.size() != 18u && curve_bytes.size() != 30u) ||
            offset_in_sec1 + curve_bytes.size() > 336u) {
            err = "dash_tracking invalid offset/patch_size";
            return false;
        }
        if (state_idx >= sec1_records.size()) {
            err = "dash_tracking state_idx OOB: " + std::to_string(state_idx);
            return false;
        }
        uint16_t actual = state_action_code(state_idx);
        if (actual != expected_code) {
            err = "dash_tracking state[" + std::to_string(state_idx) + "] action_code mismatch: got " +
                  std::to_string(actual) + ", expected " + std::to_string(expected_code);
            return false;
        }
        std::memcpy(sec1_records[state_idx].data() + offset_in_sec1, curve_bytes.data(), curve_bytes.size());
        return true;
    }
};

}  // namespace n3
