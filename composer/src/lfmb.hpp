#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sha256.hpp"
#include "win_util.hpp"
#include "zlib_wrap.hpp"

namespace n3 {

struct LfmbTocEntry {
    uint32_t index = 0;
    uint64_t offset = 0;
    uint64_t uncomp_size = 0;
    uint64_t comp_size = 0;
    uint64_t is_compressed = 0;
};

struct LfmbArchiveData {
    std::vector<uint8_t> raw;
    uint32_t unknown0 = 0;
    uint64_t entry_count = 0;
    uint64_t total_size = 0;
    uint64_t alignment = 0;
    std::vector<LfmbTocEntry> entries;

    bool parse(std::vector<uint8_t>&& bytes, std::string& err) {
        raw = std::move(bytes);
        entries.clear();
        if (raw.size() < 32) {
            err = "LFMB file smaller than 32-byte header";
            return false;
        }
        if (std::memcmp(raw.data(), "LFMB", 4) != 0) {
            err = "LFMB bad magic";
            return false;
        }
        unknown0 = rd_u32(raw.data() + 4);
        entry_count = rd_u64(raw.data() + 8);
        total_size = rd_u64(raw.data() + 16);
        alignment = rd_u64(raw.data() + 24);
        if (unknown0 != 0) {
            err = "LFMB nonzero reserved field";
            return false;
        }
        if (total_size != raw.size()) {
            err = "LFMB total_size mismatch";
            return false;
        }
        if (alignment != 0x1000ull) {
            err = "LFMB unexpected alignment";
            return false;
        }
        if ((raw.size() % 0x1000u) != 0) {
            err = "LFMB file length not 0x1000-aligned";
            return false;
        }
        const uint64_t toc_end = 32ull + entry_count * 32ull;
        if (toc_end > raw.size()) {
            err = "LFMB TOC exceeds file size";
            return false;
        }
        entries.reserve(static_cast<size_t>(entry_count));
        uint64_t prev_end = toc_end;
        for (uint64_t i = 0; i < entry_count; ++i) {
            const uint8_t* p = raw.data() + 32 + i * 32;
            LfmbTocEntry e;
            e.index = static_cast<uint32_t>(i);
            e.offset = rd_u64(p + 0);
            e.uncomp_size = rd_u64(p + 8);
            e.comp_size = rd_u64(p + 16);
            e.is_compressed = rd_u64(p + 24);
            if ((e.offset % 0x1000ull) != 0 || e.offset < prev_end || e.offset + e.comp_size > raw.size()) {
                err = "LFMB TOC entry out of bounds or unaligned at index " + std::to_string(i);
                return false;
            }
            if (e.is_compressed > 1) {
                err = "LFMB invalid is_compressed flag at index " + std::to_string(i);
                return false;
            }
            if (e.is_compressed == 0 && e.comp_size != e.uncomp_size) {
                err = "LFMB raw entry size mismatch at index " + std::to_string(i);
                return false;
            }
            if (e.is_compressed == 1 && (e.comp_size % 0x10ull) != 0) {
                err = "LFMB compressed entry not 0x10-aligned at index " + std::to_string(i);
                return false;
            }
            prev_end = e.offset + e.comp_size;
            entries.push_back(e);
        }
        return true;
    }

    bool decompress_entry(uint32_t idx, std::vector<uint8_t>& out, std::string& err) const {
        if (idx >= entries.size()) {
            err = "LFMB entry index out of range: " + std::to_string(idx);
            return false;
        }
        const auto& e = entries[idx];
        out.clear();
        if (e.uncomp_size == 0) return true;
        const uint8_t* src = raw.data() + e.offset;
        if (e.is_compressed == 0) {
            out.assign(src, src + e.comp_size);
            return true;
        }
        out.reserve(static_cast<size_t>(e.uncomp_size));
        size_t pos = 0;
        const size_t end = static_cast<size_t>(e.comp_size);
        std::vector<uint8_t> chunk;
        while (pos < end && out.size() < e.uncomp_size) {
            if (pos + 4 > end) {
                err = "LFMB truncated chunk header in entry " + std::to_string(idx);
                return false;
            }
            uint32_t hdr = rd_u32(src + pos);
            if ((hdr & ~0xFFFFu) != 0) {
                err = "LFMB unexpected high bits in chunk header in entry " + std::to_string(idx);
                return false;
            }
            bool is_z = (hdr & 0x8000u) != 0;
            uint32_t blen = hdr & 0x7FFFu;
            if (pos + 4 + blen > end) {
                err = "LFMB chunk payload overflow in entry " + std::to_string(idx);
                return false;
            }
            if (is_z) {
                if (!zlib_decompress_chunk(src + pos + 4, blen, 0x4000u, chunk, err)) {
                    err = "LFMB entry " + std::to_string(idx) + ": " + err;
                    return false;
                }
                out.insert(out.end(), chunk.begin(), chunk.end());
            } else {
                if (blen > 0x4000u) {
                    err = "LFMB raw chunk > 0x4000 in entry " + std::to_string(idx);
                    return false;
                }
                out.insert(out.end(), src + pos + 4, src + pos + 4 + blen);
            }
            size_t step = align_up_sz(4u + blen, 0x10u);
            for (size_t k = pos + 4 + blen; k < pos + step; ++k) {
                if (src[k] != 0) {
                    err = "LFMB nonzero alignment pad in entry " + std::to_string(idx);
                    return false;
                }
            }
            pos += step;
        }
        if (out.size() != e.uncomp_size || pos != end) {
            err = "LFMB decompressed size/end mismatch in entry " + std::to_string(idx);
            return false;
        }
        return true;
    }
};

inline bool compress_lfmb_payload(const std::vector<uint8_t>& raw, int level,
                                  std::vector<uint8_t>& out, std::string& err) {
    out.clear();
    if (raw.empty()) return true;
    constexpr size_t kChunk = 0x4000u;
    std::vector<uint8_t> zbuf;
    for (size_t pos = 0; pos < raw.size(); pos += kChunk) {
        size_t clen = (std::min<size_t>)(kChunk, raw.size() - pos);
        if (!zlib_compress_bytes(raw.data() + pos, clen, level, zbuf, err)) return false;
        size_t start_out = out.size();
        if (zbuf.size() < clen && zbuf.size() <= 0x7FFFu) {
            uint32_t hdr = 0x8000u | static_cast<uint32_t>(zbuf.size());
            out.resize(start_out + 4 + zbuf.size());
            wr_u32(out.data() + start_out, hdr);
            std::memcpy(out.data() + start_out + 4, zbuf.data(), zbuf.size());
        } else {
            uint32_t hdr = static_cast<uint32_t>(clen);
            out.resize(start_out + 4 + clen);
            wr_u32(out.data() + start_out, hdr);
            std::memcpy(out.data() + start_out + 4, raw.data() + pos, clen);
        }
        size_t rem = out.size() & 0xFu;
        if (rem != 0) {
            out.resize(out.size() + (0x10u - rem), 0);
        }
    }
    return true;
}

inline std::vector<uint8_t> build_load_inf_bytes(const std::vector<LfmbTocEntry>& entries) {
    std::vector<uint8_t> out(4u + entries.size() * 12u, 0);
    wr_u32(out.data(), static_cast<uint32_t>(entries.size()));
    for (size_t i = 0; i < entries.size(); ++i) {
        uint8_t* p = out.data() + 4 + i * 12;
        wr_u32(p + 0, static_cast<uint32_t>(i));
        wr_u32(p + 4, static_cast<uint32_t>(entries[i].uncomp_size));
        wr_u32(p + 8, static_cast<uint32_t>(entries[i].is_compressed));
    }
    return out;
}

inline bool append_lfmo_entries(const std::vector<uint8_t>& vanilla_lfmo,
                                const std::vector<std::pair<uint32_t, std::string>>& appends,
                                std::vector<uint8_t>& out, std::string& err) {
    if (appends.empty()) {
        out = vanilla_lfmo;
        return true;
    }
    if (vanilla_lfmo.size() < 40 || std::memcmp(vanilla_lfmo.data(), "LFMO", 4) != 0) {
        err = "LFMO invalid magic/header";
        return false;
    }
    uint32_t dir_cnt = rd_u32(vanilla_lfmo.data() + 4);
    uint32_t file_cnt = rd_u32(vanilla_lfmo.data() + 8);
    uint32_t dir_off = rd_u32(vanilla_lfmo.data() + 12);
    uint32_t file_off = rd_u32(vanilla_lfmo.data() + 16);
    uint32_t dir_str = rd_u32(vanilla_lfmo.data() + 20);
    uint32_t file_str = rd_u32(vanilla_lfmo.data() + 24);
    uint32_t reserved = rd_u32(vanilla_lfmo.data() + 28);
    uint32_t dir_id0 = rd_u32(vanilla_lfmo.data() + 32);
    uint32_t dir_s0 = rd_u32(vanilla_lfmo.data() + 36);
    const uint32_t table_end = 40u + 12u * file_cnt;
    if (dir_cnt != 1 || dir_off != 32 || file_off != 40 || dir_str != table_end ||
        file_str != table_end + 8 || reserved != 0 || dir_id0 != 0 || dir_s0 != table_end ||
        table_end > vanilla_lfmo.size()) {
        err = "LFMO unexpected header layout";
        return false;
    }

    // Validate existing max path is strictly less than each appended path
    std::string max_path;
    for (uint32_t i = 0; i < file_cnt; ++i) {
        uint32_t str_off = rd_u32(vanilla_lfmo.data() + 40 + i * 12 + 8);
        if (str_off >= vanilla_lfmo.size()) {
            err = "LFMO existing string offset out of bounds";
            return false;
        }
        const char* s = reinterpret_cast<const char*>(vanilla_lfmo.data() + str_off);
        size_t max_len = vanilla_lfmo.size() - str_off;
        size_t slen = ::strnlen(s, max_len);
        std::string cur(s, slen);
        if (i > 0 && !(max_path < cur)) {
            // Keep tracking max even if unsorted, though vanilla is sorted
        }
        if (cur > max_path) max_path = cur;
    }

    const uint32_t add_n = static_cast<uint32_t>(appends.size());
    const uint32_t shift = 12u * add_n;
    out.clear();
    out.reserve(vanilla_lfmo.size() + shift + 128 * add_n);
    out.insert(out.end(), vanilla_lfmo.begin(), vanilla_lfmo.begin() + table_end);
    // Insert placeholder table rows
    out.resize(table_end + shift, 0);
    // Copy original dir strings + file strings
    out.insert(out.end(), vanilla_lfmo.begin() + table_end, vanilla_lfmo.end());

    // Shift header offsets (+20, +24, +36) and existing file_table str_offs
    wr_u32(out.data() + 8, file_cnt + add_n);
    wr_u32(out.data() + 20, dir_str + shift);
    wr_u32(out.data() + 24, file_str + shift);
    wr_u32(out.data() + 36, dir_s0 + shift);
    for (uint32_t i = 0; i < file_cnt; ++i) {
        size_t p = 40u + i * 12u + 8u;
        wr_u32(out.data() + p, rd_u32(out.data() + p) + shift);
    }

    std::string prev_path = max_path;
    for (uint32_t k = 0; k < add_n; ++k) {
        uint32_t idx = appends[k].first;
        if (idx != file_cnt + k) {
            err = "LFMO append index not contiguous: got " + std::to_string(idx) +
                  ", expected " + std::to_string(file_cnt + k);
            return false;
        }
        std::string full_path = "/" + appends[k].second;
        if (!(prev_path < full_path)) {
            err = "LFMO appended path does not sort strictly after existing paths: " + full_path;
            return false;
        }
        prev_path = full_path;
        uint32_t str_off = static_cast<uint32_t>(out.size());
        uint8_t* row = out.data() + table_end + k * 12u;
        wr_u32(row + 0, 0u);
        wr_u32(row + 4, idx);
        wr_u32(row + 8, str_off);
        out.insert(out.end(), full_path.begin(), full_path.end());
        out.push_back(0);
    }
    return true;
}

struct N3LfmbRecord {
    uint32_t entry_index = 0;
    uint8_t op = 0;                    // 0 = REPLACE_EXISTING, 1 = APPEND_NEW
    uint8_t target_is_compressed = 0xFF;
    std::string lfmo_path;             // ASCII without leading '/'
    std::vector<uint8_t> raw_payload;
};

struct N3LfmbPack {
    uint32_t archive_vol = 0;
    std::vector<N3LfmbRecord> records;
};

inline bool parse_n3lfmb_pack(const fs::path& path, uint32_t expected_vol,
                              N3LfmbPack& out, std::string& err) {
    std::vector<uint8_t> raw;
    if (!read_file_bytes(path, raw, err)) return false;
    if (raw.size() < 24 || std::memcmp(raw.data(), "N3LF", 4) != 0) {
        err = "Invalid N3LF magic/header: " + path_to_utf8(path);
        return false;
    }
    uint32_t ver = rd_u32(raw.data() + 4);
    uint32_t vol = rd_u32(raw.data() + 8);
    uint32_t cnt = rd_u32(raw.data() + 12);
    uint32_t flags = rd_u32(raw.data() + 16);
    uint32_t res = rd_u32(raw.data() + 20);
    if (ver != 1 || flags != 0 || res != 0) {
        err = "Unsupported N3LF header version/flags in " + path_to_utf8(path);
        return false;
    }
    if (expected_vol != 0 && vol != expected_vol) {
        err = "N3LF archive_vol mismatch in " + path_to_utf8(path);
        return false;
    }
    out.archive_vol = vol;
    out.records.clear();
    out.records.reserve(cnt);

    size_t pos = 24;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (pos + 48 > raw.size()) {
            err = "N3LF truncated record header in " + path_to_utf8(path);
            return false;
        }
        N3LfmbRecord rec;
        rec.entry_index = rd_u32(raw.data() + pos + 0);
        rec.op = raw[pos + 4];
        rec.target_is_compressed = raw[pos + 5];
        uint16_t path_len = rd_u16(raw.data() + pos + 6);
        uint32_t raw_sz = rd_u32(raw.data() + pos + 8);
        uint32_t z_sz = rd_u32(raw.data() + pos + 12);
        std::array<uint8_t, 32> expected_digest{};
        std::memcpy(expected_digest.data(), raw.data() + pos + 16, 32);
        pos += 48;

        if (rec.op > 1) {
            err = "N3LF invalid op in " + path_to_utf8(path);
            return false;
        }
        if ((rec.op == 0 && path_len != 0) || (rec.op == 1 && path_len == 0)) {
            err = "N3LF invalid lfmo_path_len for op in " + path_to_utf8(path);
            return false;
        }
        if (rec.op == 1 && rec.target_is_compressed > 1) {
            err = "N3LF APPEND record must set target_is_compressed to 0 or 1 in " + path_to_utf8(path);
            return false;
        }
        size_t payload_len = (z_sz > 0) ? z_sz : raw_sz;
        if (pos + path_len + payload_len > raw.size()) {
            err = "N3LF truncated record payload in " + path_to_utf8(path);
            return false;
        }
        if (path_len > 0) {
            rec.lfmo_path.assign(reinterpret_cast<const char*>(raw.data() + pos), path_len);
            pos += path_len;
        }
        if (z_sz > 0) {
            if (!zlib_decompress_exact(raw.data() + pos, z_sz, raw_sz, rec.raw_payload, err)) {
                err = "N3LF inflate failed in " + path_to_utf8(path) + ": " + err;
                return false;
            }
            pos += z_sz;
        } else {
            rec.raw_payload.assign(raw.data() + pos, raw.data() + pos + raw_sz);
            pos += raw_sz;
        }
        auto actual_digest = sha256_raw(rec.raw_payload);
        if (actual_digest != expected_digest) {
            err = "N3LF raw SHA-256 mismatch on entry " + std::to_string(rec.entry_index) +
                  " in " + path_to_utf8(path);
            return false;
        }
        out.records.push_back(std::move(rec));
    }
    if (pos != raw.size()) {
        err = "N3LF trailing bytes in " + path_to_utf8(path);
        return false;
    }
    return true;
}

struct LfmbEntryOverride {
    std::vector<uint8_t> raw_payload;
    uint8_t target_is_compressed = 0xFF;  // 0xFF = inherit from vanilla
    bool is_append = false;
    std::string lfmo_path;
};

struct BuiltLfmbBundle {
    std::vector<uint8_t> archive_bytes;
    std::vector<uint8_t> load_inf_bytes;
    std::vector<uint8_t> lfmo_bytes;
    uint32_t old_count = 0;
    uint32_t new_count = 0;
    uint32_t modified_count = 0;
    uint32_t appended_count = 0;
};

inline bool build_patched_lfmb(const LfmbArchiveData& base_arc,
                               const std::vector<uint8_t>& base_lfmo,
                               const std::map<uint32_t, LfmbEntryOverride>& overrides,
                               BuiltLfmbBundle& out, std::string& err) {
    const uint32_t old_cnt = static_cast<uint32_t>(base_arc.entry_count);
    const uint64_t align = base_arc.alignment;

    std::vector<std::pair<uint32_t, const LfmbEntryOverride*>> appends;
    uint32_t mod_existing = 0;
    for (const auto& kv : overrides) {
        if (kv.second.is_append) {
            if (kv.first < old_cnt) {
                err = "LFMB append index < old_entry_count: " + std::to_string(kv.first);
                return false;
            }
            appends.push_back({kv.first, &kv.second});
        } else {
            if (kv.first >= old_cnt) {
                err = "LFMB replace index >= old_entry_count: " + std::to_string(kv.first);
                return false;
            }
            ++mod_existing;
        }
    }
    std::sort(appends.begin(), appends.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t k = 0; k < appends.size(); ++k) {
        if (appends[k].first != old_cnt + k) {
            err = "LFMB append indices not contiguous starting at " + std::to_string(old_cnt);
            return false;
        }
    }

    const uint32_t new_cnt = old_cnt + static_cast<uint32_t>(appends.size());
    const uint64_t header_end = align_up_u64(32ull + static_cast<uint64_t>(new_cnt) * 32ull, align);

    std::vector<LfmbTocEntry> toc;
    toc.reserve(new_cnt);
    // Keep slices: either view into base_arc.raw (if untouched) or owned buffer
    struct BlobRef {
        bool from_base = false;
        uint64_t base_off = 0;
        size_t len = 0;
        std::vector<uint8_t> owned;
    };
    std::vector<BlobRef> blobs;
    blobs.reserve(new_cnt);

    uint64_t cursor = header_end;
    for (uint32_t i = 0; i < old_cnt; ++i) {
        const auto& oe = base_arc.entries[i];
        auto it = overrides.find(i);
        LfmbTocEntry ne{};
        ne.index = i;
        ne.offset = cursor;
        BlobRef br;
        if (it == overrides.end()) {
            ne.uncomp_size = oe.uncomp_size;
            ne.comp_size = oe.comp_size;
            ne.is_compressed = oe.is_compressed;
            br.from_base = true;
            br.base_off = oe.offset;
            br.len = static_cast<size_t>(oe.comp_size);
        } else {
            const auto& ov = it->second;
            uint64_t flg = (ov.target_is_compressed <= 1) ? ov.target_is_compressed : oe.is_compressed;
            ne.uncomp_size = ov.raw_payload.size();
            ne.is_compressed = flg;
            if (ov.raw_payload.empty()) {
                br.len = 0;
            } else if (flg == 0) {
                br.owned = ov.raw_payload;
                br.len = br.owned.size();
            } else {
                if (!compress_lfmb_payload(ov.raw_payload, 9, br.owned, err)) return false;
                br.len = br.owned.size();
            }
            ne.comp_size = br.len;
        }
        toc.push_back(ne);
        blobs.push_back(std::move(br));
        if (ne.comp_size > 0) {
            cursor = align_up_u64(ne.offset + ne.comp_size, align);
        }
    }

    std::vector<std::pair<uint32_t, std::string>> lfmo_appends;
    for (const auto& ap : appends) {
        uint32_t idx = ap.first;
        const auto& ov = *ap.second;
        LfmbTocEntry ne{};
        ne.index = idx;
        ne.offset = cursor;
        ne.uncomp_size = ov.raw_payload.size();
        ne.is_compressed = ov.target_is_compressed;
        BlobRef br;
        if (ov.raw_payload.empty()) {
            br.len = 0;
        } else if (ne.is_compressed == 0) {
            br.owned = ov.raw_payload;
            br.len = br.owned.size();
        } else {
            if (!compress_lfmb_payload(ov.raw_payload, 9, br.owned, err)) return false;
            br.len = br.owned.size();
        }
        ne.comp_size = br.len;
        toc.push_back(ne);
        blobs.push_back(std::move(br));
        lfmo_appends.push_back({idx, ov.lfmo_path});
        if (ne.comp_size > 0) {
            cursor = align_up_u64(ne.offset + ne.comp_size, align);
        }
    }

    const uint64_t total_size = cursor;
    out.archive_bytes.assign(static_cast<size_t>(total_size), 0);
    std::memcpy(out.archive_bytes.data(), "LFMB", 4);
    wr_u32(out.archive_bytes.data() + 4, base_arc.unknown0);
    wr_u64(out.archive_bytes.data() + 8, new_cnt);
    wr_u64(out.archive_bytes.data() + 16, total_size);
    wr_u64(out.archive_bytes.data() + 24, align);

    for (uint32_t i = 0; i < new_cnt; ++i) {
        uint8_t* tp = out.archive_bytes.data() + 32 + static_cast<size_t>(i) * 32;
        wr_u64(tp + 0, toc[i].offset);
        wr_u64(tp + 8, toc[i].uncomp_size);
        wr_u64(tp + 16, toc[i].comp_size);
        wr_u64(tp + 24, toc[i].is_compressed);
        const auto& br = blobs[i];
        if (br.len > 0) {
            const uint8_t* src = br.from_base ? (base_arc.raw.data() + br.base_off) : br.owned.data();
            std::memcpy(out.archive_bytes.data() + toc[i].offset, src, br.len);
        }
    }

    out.load_inf_bytes = build_load_inf_bytes(toc);
    if (!append_lfmo_entries(base_lfmo, lfmo_appends, out.lfmo_bytes, err)) return false;
    out.old_count = old_cnt;
    out.new_count = new_cnt;
    out.modified_count = mod_existing;
    out.appended_count = static_cast<uint32_t>(appends.size());
    return true;
}

}  // namespace n3
