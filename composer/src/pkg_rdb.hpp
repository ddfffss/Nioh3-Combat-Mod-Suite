#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "sha256.hpp"
#include "win_util.hpp"
#include "zlib_wrap.hpp"

namespace n3 {

constexpr uint16_t kCustomStreamIndex = 158u;
constexpr uint32_t kCustomFdataHash = 0xB41FDD87u;
constexpr const char* kCustomFdataName = "0xb41fdd87.fdata";

struct RdbRowInfo {
    uint32_t ktid = 0;
    size_t rdb_offset = 0;
    size_t rdb_span = 0;
    uint32_t kind = 0;
    uint32_t nparams = 0;
    uint32_t count = 0;
    uint32_t flags = 0;
    uint64_t dec_size = 0;
    std::vector<uint8_t> options;
    bool has_stream_anchor = false;
    uint32_t fdata_offset = 0;
    uint32_t fdata_total = 0;
    uint16_t stream_index = 0;
};

struct VanillaRdbIndex {
    std::vector<uint8_t> rdb_raw;
    std::vector<uint8_t> rdx_raw;
    uint32_t rdb_count = 0;
    std::unordered_map<uint16_t, uint32_t> rdx_stream_to_hash;
    std::unordered_map<uint32_t, RdbRowInfo> by_ktid;

    bool load(const fs::path& rdb_path, const fs::path& rdx_path, std::string& err) {
        if (!read_file_bytes(rdb_path, rdb_raw, err)) return false;
        if (!read_file_bytes(rdx_path, rdx_raw, err)) return false;
        if (rdb_raw.size() < 32 || std::memcmp(rdb_raw.data(), "_DRK0000", 8) != 0 ||
            rd_u32(rdb_raw.data() + 8) != 32u) {
            err = "Invalid root.rdb header";
            return false;
        }
        rdb_count = rd_u32(rdb_raw.data() + 16);

        // Parse root.rdx (<hhI> records = 8 bytes each)
        if ((rdx_raw.size() % 8u) != 0) {
            err = "Invalid root.rdx size";
            return false;
        }
        rdx_stream_to_hash.clear();
        size_t rdx_cnt = rdx_raw.size() / 8u;
        for (size_t i = 0; i < rdx_cnt; ++i) {
            int16_t idx = rd_i16(rdx_raw.data() + i * 8);
            int16_t flg = rd_i16(rdx_raw.data() + i * 8 + 2);
            uint32_t fhash = rd_u32(rdx_raw.data() + i * 8 + 4);
            if (idx != static_cast<int16_t>(i) || flg != -1) {
                err = "Unexpected root.rdx entry at " + std::to_string(i);
                return false;
            }
            rdx_stream_to_hash[static_cast<uint16_t>(idx)] = fhash;
        }

        // Index root.rdb entries
        by_ktid.clear();
        by_ktid.reserve(rdb_count);
        size_t pos = 32;
        for (uint32_t i = 0; i < rdb_count; ++i) {
            if (pos + 56 > rdb_raw.size() || std::memcmp(rdb_raw.data() + pos, "IDRK0000", 8) != 0) {
                err = "Corrupted IDRK header in root.rdb at entry " + std::to_string(i);
                return false;
            }
            uint64_t rec_sz = rd_u64(rdb_raw.data() + pos + 8);
            uint64_t loc_sz = rd_u64(rdb_raw.data() + pos + 16);
            uint64_t dec_sz = rd_u64(rdb_raw.data() + pos + 24);
            uint32_t nparams = rd_u32(rdb_raw.data() + pos + 32);
            uint32_t ktid = rd_u32(rdb_raw.data() + pos + 36);
            uint32_t kind = rd_u32(rdb_raw.data() + pos + 40);
            uint32_t flags = rd_u32(rdb_raw.data() + pos + 44);
            uint32_t cnt = rd_u32(rdb_raw.data() + pos + 52);
            size_t stop = align_up_sz(pos + static_cast<size_t>(rec_sz), 4u);
            if (rec_sz < 56 || loc_sz > rec_sz - 56 || stop > rdb_raw.size()) {
                err = "IDRK span overflow in root.rdb at entry " + std::to_string(i);
                return false;
            }
            RdbRowInfo info;
            info.ktid = ktid;
            info.rdb_offset = pos;
            info.rdb_span = stop - pos;
            info.kind = kind;
            info.nparams = nparams;
            info.count = cnt;
            info.flags = flags;
            info.dec_size = dec_sz;
            size_t opt_len = static_cast<size_t>(rec_sz - loc_sz - 56);
            info.options.assign(rdb_raw.data() + pos + 56, rdb_raw.data() + pos + 56 + opt_len);
            if (loc_sz >= 11) {
                const uint8_t* loc = rdb_raw.data() + pos + static_cast<size_t>(rec_sz - loc_sz);
                size_t aoff = static_cast<size_t>(loc_sz - 11);
                info.has_stream_anchor = true;
                info.fdata_offset = rd_u32(loc + aoff + 0);
                info.fdata_total = rd_u32(loc + aoff + 4);
                info.stream_index = rd_u16(loc + aoff + 8);
            }
            by_ktid[ktid] = std::move(info);
            pos = stop;
        }
        if (pos != rdb_raw.size()) {
            err = "root.rdb trailing bytes after entries";
            return false;
        }
        return true;
    }

    static std::string fdata_filename(uint32_t fhash) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "0x%08x.fdata", fhash);
        return std::string(buf);
    }

    bool read_raw_idrk(const fs::path& fdata_dir, uint32_t ktid,
                       std::vector<uint8_t>& raw_idrk, std::string& err) const {
        auto it = by_ktid.find(ktid);
        if (it == by_ktid.end() || !it->second.has_stream_anchor) {
            err = "Resource not found in vanilla root.rdb: " + std::to_string(ktid);
            return false;
        }
        const auto& slot = it->second;
        auto sit = rdx_stream_to_hash.find(slot.stream_index);
        if (sit == rdx_stream_to_hash.end()) {
            err = "Stream index missing in vanilla root.rdx: " + std::to_string(slot.stream_index);
            return false;
        }
        fs::path fp = fdata_dir / path_from_utf8(fdata_filename(sit->second));
        if (!read_file_range(fp, slot.fdata_offset, slot.fdata_total, raw_idrk, err)) return false;
        if (raw_idrk.size() < 56 || std::memcmp(raw_idrk.data(), "IDRK0000", 8) != 0) {
            err = "Invalid IDRK header read from " + path_to_utf8(fp);
            return false;
        }
        uint64_t rec_sz = rd_u64(raw_idrk.data() + 8);
        uint32_t got_ktid = rd_u32(raw_idrk.data() + 36);
        uint32_t got_flags = rd_u32(raw_idrk.data() + 44);
        if (rec_sz != slot.fdata_total || got_ktid != ktid || got_flags != 0x100000u) {
            err = "Unexpected IDRK metadata/flags for resource " + std::to_string(ktid);
            return false;
        }
        return true;
    }

    static bool decompress_idrk_0x100000(const std::vector<uint8_t>& raw_idrk,
                                         std::vector<uint8_t>& out, std::string& err) {
        if (raw_idrk.size() < 60) {
            err = "IDRK too small";
            return false;
        }
        uint64_t rec_sz = rd_u64(raw_idrk.data() + 8);
        uint64_t enc_sz = rd_u64(raw_idrk.data() + 16);
        uint64_t dec_sz = rd_u64(raw_idrk.data() + 24);
        if (rec_sz != raw_idrk.size() || enc_sz < 4 || enc_sz > rec_sz - 56) {
            err = "IDRK size header inconsistent";
            return false;
        }
        const uint8_t* enc = raw_idrk.data() + static_cast<size_t>(rec_sz - enc_sz);
        const size_t elen = static_cast<size_t>(enc_sz);
        if (rd_u32(enc + elen - 4) != 0u) {
            err = "IDRK missing 4-byte zero terminator";
            return false;
        }
        out.clear();
        out.reserve(static_cast<size_t>(dec_sz));
        size_t pos = 0;
        std::vector<uint8_t> chunk;
        while (pos < elen - 4) {
            if (pos + 4 > elen - 4) {
                err = "IDRK truncated block length";
                return false;
            }
            uint32_t clen = rd_u32(enc + pos);
            pos += 4;
            if (clen == 0 || pos + clen > elen - 4) {
                err = "IDRK block overflow";
                return false;
            }
            if (!zlib_decompress_chunk(enc + pos, clen, 16384u, chunk, err)) return false;
            out.insert(out.end(), chunk.begin(), chunk.end());
            pos += clen;
        }
        if (pos != elen - 4 || out.size() != dec_sz) {
            err = "IDRK decompressed length mismatch";
            return false;
        }
        return true;
    }
};

struct N3RdbAsset {
    uint32_t ktid = 0;
    uint32_t kind = 0;
    uint32_t nparams = 0;
    uint32_t count = 0;
    std::vector<uint8_t> options;
    std::vector<uint8_t> raw;
};

inline bool parse_n3rdb_pack(const fs::path& path, std::vector<N3RdbAsset>& out, std::string& err) {
    std::vector<uint8_t> data;
    if (!read_file_bytes(path, data, err)) return false;
    if (data.size() < 20 || std::memcmp(data.data(), "N3RD", 4) != 0) {
        err = "Invalid N3RD header: " + path_to_utf8(path);
        return false;
    }
    uint32_t ver = rd_u32(data.data() + 4);
    uint32_t cnt = rd_u32(data.data() + 8);
    uint32_t stream_idx = rd_u32(data.data() + 12);
    uint32_t fhash = rd_u32(data.data() + 16);
    if (ver != 1 || stream_idx != kCustomStreamIndex || fhash != kCustomFdataHash) {
        err = "Unsupported N3RD version/stream/hash in " + path_to_utf8(path);
        return false;
    }
    out.clear();
    out.reserve(cnt);
    size_t pos = 20;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (pos + 60 > data.size()) {
            err = "Truncated N3RD asset record in " + path_to_utf8(path);
            return false;
        }
        N3RdbAsset a;
        a.ktid = rd_u32(data.data() + pos + 0);
        a.kind = rd_u32(data.data() + pos + 4);
        a.nparams = rd_u32(data.data() + pos + 8);
        a.count = rd_u32(data.data() + pos + 12);
        uint32_t opt_len = rd_u32(data.data() + pos + 16);
        uint32_t raw_sz = rd_u32(data.data() + pos + 20);
        uint32_t z_sz = rd_u32(data.data() + pos + 24);
        std::array<uint8_t, 32> digest{};
        std::memcpy(digest.data(), data.data() + pos + 28, 32);
        pos += 60;
        size_t plen = (z_sz > 0) ? z_sz : raw_sz;
        if (pos + opt_len + plen > data.size()) {
            err = "Truncated N3RD asset payload in " + path_to_utf8(path);
            return false;
        }
        a.options.assign(data.begin() + pos, data.begin() + pos + opt_len);
        pos += opt_len;
        if (z_sz > 0) {
            if (!zlib_decompress_exact(data.data() + pos, z_sz, raw_sz, a.raw, err)) return false;
            pos += z_sz;
        } else {
            a.raw.assign(data.begin() + pos, data.begin() + pos + raw_sz);
            pos += raw_sz;
        }
        if (sha256_raw(a.raw) != digest) {
            err = "N3RD raw SHA-256 mismatch for ktid " + std::to_string(a.ktid);
            return false;
        }
        out.push_back(std::move(a));
    }
    if (pos != data.size()) {
        err = "Trailing bytes in N3RD pack: " + path_to_utf8(path);
        return false;
    }
    return true;
}

struct N3KidsRecord {
    uint32_t object_id = 0;
    uint8_t op = 0;  // 0 = REPLACE, 1 = APPEND, 2 = INSERT_SORTED
    std::vector<uint8_t> rec_bytes;
};

struct N3KidsPack {
    uint32_t target_rid = 0;
    uint32_t flags = 0;
    std::vector<N3KidsRecord> records;
};

inline bool parse_n3kids_pack(const fs::path& path, uint32_t expected_rid,
                              N3KidsPack& out, std::string& err) {
    std::vector<uint8_t> data;
    if (!read_file_bytes(path, data, err)) return false;
    if (data.size() < 24 || std::memcmp(data.data(), "N3KD", 4) != 0) {
        err = "Invalid N3KD header: " + path_to_utf8(path);
        return false;
    }
    uint32_t ver = rd_u32(data.data() + 4);
    uint32_t rid = rd_u32(data.data() + 8);
    uint32_t cnt = rd_u32(data.data() + 12);
    uint32_t flags = rd_u32(data.data() + 16);
    uint32_t res = rd_u32(data.data() + 20);
    if (ver != 1 || res != 0 || (expected_rid != 0 && rid != expected_rid)) {
        err = "Unexpected N3KD header fields in " + path_to_utf8(path);
        return false;
    }
    out.target_rid = rid;
    out.flags = flags;
    out.records.clear();
    out.records.reserve(cnt);

    size_t pos = 24;
    for (uint32_t i = 0; i < cnt; ++i) {
        if (pos + 12 > data.size()) {
            err = "Truncated N3KD record header in " + path_to_utf8(path);
            return false;
        }
        N3KidsRecord r;
        r.object_id = rd_u32(data.data() + pos + 0);
        r.op = data[pos + 4];
        if (data[pos + 5] != 0 || data[pos + 6] != 0 || data[pos + 7] != 0 || r.op > 2) {
            err = "Invalid N3KD record op/reserved in " + path_to_utf8(path);
            return false;
        }
        uint32_t rsz = rd_u32(data.data() + pos + 8);
        pos += 12;
        if ((rsz % 4u) != 0 || rsz < 16 || pos + rsz > data.size()) {
            err = "Invalid N3KD record size in " + path_to_utf8(path);
            return false;
        }
        r.rec_bytes.assign(data.begin() + pos, data.begin() + pos + rsz);
        pos += rsz;
        if (std::memcmp(r.rec_bytes.data(), "IDOK0000", 8) != 0 ||
            rd_u32(r.rec_bytes.data() + 12) != r.object_id) {
            err = "Invalid IDOK0000 record or mismatched object_id in " + path_to_utf8(path);
            return false;
        }
        out.records.push_back(std::move(r));
    }
    if (pos != data.size()) {
        err = "Trailing bytes in N3KD pack: " + path_to_utf8(path);
        return false;
    }
    return true;
}

inline bool apply_n3kids_packs(const std::vector<uint8_t>& vanilla_raw,
                               const std::vector<N3KidsPack>& packs,
                               std::vector<uint8_t>& out, std::string& err) {
    if (vanilla_raw.size() < 28 || std::memcmp(vanilla_raw.data(), "_DOK0000", 8) != 0) {
        err = "Invalid KIDSOBJDB _DOK0000 header";
        return false;
    }
    uint32_t hdr_sz = rd_u32(vanilla_raw.data() + 8);
    uint32_t count = rd_u32(vanilla_raw.data() + 16);
    uint32_t length = rd_u32(vanilla_raw.data() + 24);
    if (hdr_sz != 28u || length != vanilla_raw.size()) {
        err = "KIDSOBJDB header size/length mismatch";
        return false;
    }

    struct RecSlice {
        uint32_t oid = 0;
        bool from_vanilla = false;
        size_t off = 0;
        size_t len = 0;
        const std::vector<uint8_t>* owned = nullptr;
    };

    std::vector<RecSlice> recs;
    recs.reserve(count + 64);
    std::unordered_map<uint32_t, size_t> id_to_pos;
    id_to_pos.reserve(count + 64);

    size_t p = 28;
    for (uint32_t i = 0; i < count; ++i) {
        if (p + 16 > vanilla_raw.size() || std::memcmp(vanilla_raw.data() + p, "IDOK0000", 8) != 0) {
            err = "Corrupted IDOK0000 record in vanilla KIDSOBJDB";
            return false;
        }
        uint32_t sz = rd_u32(vanilla_raw.data() + p + 8);
        uint32_t oid = rd_u32(vanilla_raw.data() + p + 12);
        size_t end = align_up_sz(p + sz, 4u);
        if (sz < 16 || end > vanilla_raw.size()) {
            err = "IDOK0000 span overflow in vanilla KIDSOBJDB";
            return false;
        }
        id_to_pos[oid] = recs.size();
        recs.push_back(RecSlice{oid, true, p, end - p, nullptr});
        p = end;
    }
    if (p != length) {
        err = "KIDSOBJDB parse end != header length";
        return false;
    }

    bool key_sorted = false;
    for (const auto& pk : packs) {
        if (pk.flags & 1u) key_sorted = true;
        for (const auto& r : pk.records) {
            if (r.op == 0) {
                auto it = id_to_pos.find(r.object_id);
                if (it == id_to_pos.end()) {
                    err = "KIDSOBJDB REPLACE missing object_id " + std::to_string(r.object_id);
                    return false;
                }
                recs[it->second] = RecSlice{r.object_id, false, 0, r.rec_bytes.size(), &r.rec_bytes};
            } else if (r.op == 1 || r.op == 2) {
                if (id_to_pos.count(r.object_id)) {
                    err = "KIDSOBJDB duplicate object_id " + std::to_string(r.object_id);
                    return false;
                }
                id_to_pos[r.object_id] = recs.size();
                recs.push_back(RecSlice{r.object_id, false, 0, r.rec_bytes.size(), &r.rec_bytes});
                if (r.op == 2) key_sorted = true;
            }
        }
    }

    if (key_sorted) {
        std::sort(recs.begin(), recs.end(),
                  [](const RecSlice& a, const RecSlice& b) { return a.oid < b.oid; });
    }

    size_t body_len = 0;
    for (const auto& r : recs) body_len += r.len;
    out.resize(28u + body_len);
    std::memcpy(out.data(), vanilla_raw.data(), 28u);
    wr_u32(out.data() + 16, static_cast<uint32_t>(recs.size()));
    wr_u32(out.data() + 24, static_cast<uint32_t>(out.size()));
    size_t wp = 28;
    for (const auto& r : recs) {
        const uint8_t* src = r.from_vanilla ? (vanilla_raw.data() + r.off) : r.owned->data();
        std::memcpy(out.data() + wp, src, r.len);
        wp += r.len;
    }
    return true;
}

// Fast-path 16KB zlib block-passthrough for pure-append KIDSOBJDB (e.g. 108 MB 0xD14D76EF).
// Produces the exact 16KB packblocks z-stream (terminated by 4 zero bytes) and new uncompressed size.
inline bool build_kids_append_packblocks_fast(const std::vector<uint8_t>& vanilla_raw_idrk,
                                              const std::vector<N3KidsPack>& packs,
                                              std::vector<uint8_t>& out_zstream,
                                              uint64_t& out_dec_size,
                                              std::string& err) {
    uint64_t rec_sz = rd_u64(vanilla_raw_idrk.data() + 8);
    uint64_t enc_sz = rd_u64(vanilla_raw_idrk.data() + 16);
    uint64_t dec_sz = rd_u64(vanilla_raw_idrk.data() + 24);
    if (rec_sz != vanilla_raw_idrk.size() || enc_sz < 8 || enc_sz > rec_sz - 56) {
        err = "Fast-path IDRK size mismatch";
        return false;
    }
    const uint8_t* enc = vanilla_raw_idrk.data() + static_cast<size_t>(rec_sz - enc_sz);
    const size_t elen = static_cast<size_t>(enc_sz);
    if (rd_u32(enc + elen - 4) != 0u) {
        err = "Fast-path IDRK missing 0 terminator";
        return false;
    }

    std::vector<std::pair<size_t, uint32_t>> chunks;
    size_t pos = 0;
    while (pos < elen - 4) {
        if (pos + 4 > elen - 4) {
            err = "Fast-path IDRK truncated chunk header";
            return false;
        }
        uint32_t clen = rd_u32(enc + pos);
        if (clen == 0 || pos + 4 + clen > elen - 4) {
            err = "Fast-path IDRK chunk overflow";
            return false;
        }
        chunks.push_back({pos + 4, clen});
        pos += 4 + clen;
    }
    if (pos != elen - 4 || chunks.size() < 2) {
        err = "Fast-path requires at least 2 compressed chunks";
        return false;
    }

    std::vector<uint8_t> tail;
    uint32_t added_objs = 0;
    for (const auto& pk : packs) {
        for (const auto& r : pk.records) {
            if (r.op != 1) {
                err = "Fast-path only supports pure APPEND_TAIL ops";
                return false;
            }
            tail.insert(tail.end(), r.rec_bytes.begin(), r.rec_bytes.end());
            ++added_objs;
        }
    }

    // 1. Decompress chunk 0, patch KIDS header (+16 count, +24 file_size), recompress
    std::vector<uint8_t> blk0;
    if (!zlib_decompress_chunk(enc + chunks[0].first, chunks[0].second, 16384u, blk0, err)) return false;
    if (blk0.size() < 28 || std::memcmp(blk0.data(), "_DOK0000", 8) != 0 ||
        rd_u32(blk0.data() + 24) != dec_sz) {
        err = "Fast-path block 0 KIDS header mismatch";
        return false;
    }
    uint32_t old_cnt = rd_u32(blk0.data() + 16);
    out_dec_size = dec_sz + tail.size();
    wr_u32(blk0.data() + 16, old_cnt + added_objs);
    wr_u32(blk0.data() + 24, static_cast<uint32_t>(out_dec_size));

    std::vector<uint8_t> z0;
    if (!zlib_compress_bytes(blk0.data(), blk0.size(), 7, z0, err)) return false;

    // 2. Decompress final chunk, append tail, re-chunk at 16384B
    std::vector<uint8_t> blk_last;
    const auto& last_c = chunks.back();
    if (!zlib_decompress_chunk(enc + last_c.first, last_c.second, 16384u, blk_last, err)) return false;
    blk_last.insert(blk_last.end(), tail.begin(), tail.end());

    // 3. Assemble z0 + raw middle chunks (1..N-2) + recompressed blk_last + 4 zero bytes
    const size_t mid_start = chunks[1].first - 4;
    const size_t mid_end = chunks.back().first - 4;
    out_zstream.clear();
    out_zstream.reserve(4 + z0.size() + (mid_end - mid_start) + blk_last.size() + 64);

    auto push_u32 = [&](uint32_t v) {
        size_t o = out_zstream.size();
        out_zstream.resize(o + 4);
        wr_u32(out_zstream.data() + o, v);
    };
    push_u32(static_cast<uint32_t>(z0.size()));
    out_zstream.insert(out_zstream.end(), z0.begin(), z0.end());
    if (mid_end > mid_start) {
        out_zstream.insert(out_zstream.end(), enc + mid_start, enc + mid_end);
    }
    std::vector<uint8_t> zc;
    for (size_t i = 0; i < blk_last.size(); i += 16384u) {
        size_t clen = (std::min<size_t>)(16384u, blk_last.size() - i);
        if (!zlib_compress_bytes(blk_last.data() + i, clen, 7, zc, err)) return false;
        push_u32(static_cast<uint32_t>(zc.size()));
        out_zstream.insert(out_zstream.end(), zc.begin(), zc.end());
    }
    push_u32(0u);
    return true;
}

inline bool pack_idrk_zstream_from_raw(const std::vector<uint8_t>& raw,
                                       std::vector<uint8_t>& out_zstream, std::string& err) {
    out_zstream.clear();
    std::vector<uint8_t> zc;
    for (size_t i = 0; i < raw.size(); i += 16384u) {
        size_t clen = (std::min<size_t>)(16384u, raw.size() - i);
        if (!zlib_compress_bytes(raw.data() + i, clen, 7, zc, err)) return false;
        size_t o = out_zstream.size();
        out_zstream.resize(o + 4);
        wr_u32(out_zstream.data() + o, static_cast<uint32_t>(zc.size()));
        out_zstream.insert(out_zstream.end(), zc.begin(), zc.end());
    }
    size_t o = out_zstream.size();
    out_zstream.resize(o + 4, 0);
    return true;
}

inline void encode_idrk_from_zstream(uint32_t ktid, uint64_t dec_size, uint32_t kind,
                                     uint32_t nparams, uint32_t count,
                                     const std::vector<uint8_t>& options,
                                     const std::vector<uint8_t>& zstream,
                                     uint32_t fdata_offset,
                                     std::vector<uint8_t>& out_rdb_row,
                                     std::vector<uint8_t>& out_fdata_blob) {
    const uint64_t meta_len = 56ull + options.size();
    const uint64_t fdata_rec_sz = meta_len + zstream.size();
    const uint32_t z_crc = crc32_bytes(zstream);

    // Build fdata blob (56B IDRK + options + zstream, padded to 16B)
    out_fdata_blob.assign(align_up_sz(static_cast<size_t>(fdata_rec_sz), 16u), 0);
    std::memcpy(out_fdata_blob.data(), "IDRK0000", 8);
    wr_u64(out_fdata_blob.data() + 8, fdata_rec_sz);
    wr_u64(out_fdata_blob.data() + 16, zstream.size());
    wr_u64(out_fdata_blob.data() + 24, dec_size);
    wr_u32(out_fdata_blob.data() + 32, nparams);
    wr_u32(out_fdata_blob.data() + 36, ktid);
    wr_u32(out_fdata_blob.data() + 40, kind);
    wr_u32(out_fdata_blob.data() + 44, 0x100000u);
    wr_u32(out_fdata_blob.data() + 48, z_crc);
    wr_u32(out_fdata_blob.data() + 52, count);
    if (!options.empty()) std::memcpy(out_fdata_blob.data() + 56, options.data(), options.size());
    if (!zstream.empty()) std::memcpy(out_fdata_blob.data() + 56 + options.size(), zstream.data(), zstream.size());

    // Build root.rdb row (56B IDRK + options + 13B anchor, padded to 4B)
    const uint64_t rdb_rec_sz = meta_len + 13ull;
    out_rdb_row.assign(align_up_sz(static_cast<size_t>(rdb_rec_sz), 4u), 0);
    std::memcpy(out_rdb_row.data(), "IDRK0000", 8);
    wr_u64(out_rdb_row.data() + 8, rdb_rec_sz);
    wr_u64(out_rdb_row.data() + 16, 13ull);
    wr_u64(out_rdb_row.data() + 24, dec_size);
    wr_u32(out_rdb_row.data() + 32, nparams);
    wr_u32(out_rdb_row.data() + 36, ktid);
    wr_u32(out_rdb_row.data() + 40, kind);
    wr_u32(out_rdb_row.data() + 44, 0x120000u);
    wr_u32(out_rdb_row.data() + 48, 0u);
    wr_u32(out_rdb_row.data() + 52, count);
    if (!options.empty()) std::memcpy(out_rdb_row.data() + 56, options.data(), options.size());
    uint8_t* anch = out_rdb_row.data() + 56 + options.size();
    wr_u16(anch + 0, 0x0401u);
    wr_u32(anch + 2, fdata_offset);
    wr_u32(anch + 6, static_cast<uint32_t>(fdata_rec_sz));
    wr_u16(anch + 10, kCustomStreamIndex);
    anch[12] = 0;
}

inline bool merge_root_rdb(const VanillaRdbIndex& vanilla,
                           const std::map<uint32_t, std::vector<uint8_t>>& proposed_rows,
                           const std::vector<uint32_t>& added_ktids_sorted,
                           std::vector<uint8_t>& out_rdb, std::string& err) {
    out_rdb.clear();
    out_rdb.reserve(vanilla.rdb_raw.size() + 4096);
    out_rdb.insert(out_rdb.end(), vanilla.rdb_raw.begin(), vanilla.rdb_raw.begin() + 32);
    wr_u32(out_rdb.data() + 16, vanilla.rdb_count + static_cast<uint32_t>(added_ktids_sorted.size()));

    size_t pos = 32;
    size_t add_idx = 0;
    uint32_t seen = 0;
    for (uint32_t i = 0; i < vanilla.rdb_count; ++i) {
        uint64_t rec_sz = rd_u64(vanilla.rdb_raw.data() + pos + 8);
        uint32_t k = rd_u32(vanilla.rdb_raw.data() + pos + 36);
        size_t stop = align_up_sz(pos + static_cast<size_t>(rec_sz), 4u);

        while (add_idx < added_ktids_sorted.size() && added_ktids_sorted[add_idx] < k) {
            uint32_t ins_k = added_ktids_sorted[add_idx++];
            const auto& row = proposed_rows.at(ins_k);
            out_rdb.insert(out_rdb.end(), row.begin(), row.end());
            ++seen;
        }
        if (add_idx < added_ktids_sorted.size() && added_ktids_sorted[add_idx] == k) {
            err = "RDB key collision on added resource " + std::to_string(k);
            return false;
        }
        auto it = proposed_rows.find(k);
        if (it != proposed_rows.end()) {
            out_rdb.insert(out_rdb.end(), it->second.begin(), it->second.end());
        } else {
            out_rdb.insert(out_rdb.end(), vanilla.rdb_raw.begin() + pos, vanilla.rdb_raw.begin() + stop);
        }
        ++seen;
        pos = stop;
    }
    while (add_idx < added_ktids_sorted.size()) {
        uint32_t ins_k = added_ktids_sorted[add_idx++];
        const auto& row = proposed_rows.at(ins_k);
        out_rdb.insert(out_rdb.end(), row.begin(), row.end());
        ++seen;
    }
    if (seen != vanilla.rdb_count + added_ktids_sorted.size()) {
        err = "RDB merge count mismatch";
        return false;
    }
    return true;
}

inline bool build_kipulse_audio_file(const VanillaRdbIndex& vanilla, const fs::path& fdata_dir,
                                     const nlohmann::json& bank_entry,
                                     std::string& out_filename, std::vector<uint8_t>& out_bytes,
                                     std::string& err) {
    uint32_t rid = bank_entry.at("id").get<uint32_t>();
    size_t expected_sz = bank_entry.at("size").get<size_t>();
    std::vector<uint8_t> raw_idrk, van;
    if (!vanilla.read_raw_idrk(fdata_dir, rid, raw_idrk, err)) return false;
    if (!VanillaRdbIndex::decompress_idrk_0x100000(raw_idrk, van, err)) return false;
    if (van.size() != expected_sz) {
        err = "KiPulseAudio vanilla size mismatch for rid " + std::to_string(rid);
        return false;
    }
    if (bank_entry.contains("vanilla_sha256") && bank_entry.at("vanilla_sha256").is_string()) {
        std::string exp = to_upper_ascii(bank_entry.at("vanilla_sha256").get<std::string>());
        if (sha256_hex(van) != exp) {
            err = "KiPulseAudio vanilla SHA-256 mismatch for rid " + std::to_string(rid);
            return false;
        }
    }
    out_bytes = van;
    for (const auto& op : bank_entry.at("ops")) {
        if (!op.is_array() || (op.size() != 2 && op.size() != 3)) {
            err = "KiPulseAudio invalid op entry";
            return false;
        }
        size_t dst = op[0].get<size_t>();
        if (op.size() == 2) {
            uint32_t val = op[1].get<uint32_t>();
            if (dst + 4 > out_bytes.size()) {
                err = "KiPulseAudio write u32 OOB";
                return false;
            }
            wr_u32(out_bytes.data() + dst, val);
        } else {
            size_t src = op[1].get<size_t>();
            size_t len = op[2].get<size_t>();
            if (src + len > van.size() || dst + len > out_bytes.size()) {
                err = "KiPulseAudio copy span OOB";
                return false;
            }
            std::memcpy(out_bytes.data() + dst, van.data() + src, len);
        }
    }
    if (bank_entry.contains("result_sha256") && bank_entry.at("result_sha256").is_string()) {
        std::string exp = to_upper_ascii(bank_entry.at("result_sha256").get<std::string>());
        if (sha256_hex(out_bytes) != exp) {
            err = "KiPulseAudio result SHA-256 mismatch for rid " + std::to_string(rid);
            return false;
        }
    }
    char fname[32]{};
    std::snprintf(fname, sizeof(fname), "0x%08X.srsa", rid);
    out_filename = fname;
    return true;
}

inline bool build_kipulse_visual_file(const VanillaRdbIndex& vanilla, const fs::path& fdata_dir,
                                      const nlohmann::json& file_entry,
                                      std::string& out_filename, std::vector<uint8_t>& out_bytes,
                                      std::string& err) {
    uint32_t rid = file_entry.at("id").get<uint32_t>();
    size_t expected_sz = file_entry.at("size").get<size_t>();
    std::vector<uint8_t> raw_idrk, van;
    if (!vanilla.read_raw_idrk(fdata_dir, rid, raw_idrk, err)) return false;
    if (!VanillaRdbIndex::decompress_idrk_0x100000(raw_idrk, van, err)) return false;
    if (van.size() != expected_sz) {
        err = "KiPulseVisual vanilla size mismatch for rid " + std::to_string(rid);
        return false;
    }
    if (file_entry.contains("vanilla_sha256") && file_entry.at("vanilla_sha256").is_string()) {
        std::string exp = to_upper_ascii(file_entry.at("vanilla_sha256").get<std::string>());
        if (sha256_hex(van) != exp) {
            err = "KiPulseVisual vanilla SHA-256 mismatch for rid " + std::to_string(rid);
            return false;
        }
    }
    out_bytes = van;
    for (const auto& op : file_entry.at("ops")) {
        if (!op.is_array() || op.size() != 3) {
            err = "KiPulseVisual invalid op entry";
            return false;
        }
        size_t off = op[0].get<size_t>();
        uint32_t old_v = op[1].get<uint32_t>();
        uint32_t new_v = op[2].get<uint32_t>();
        if (off + 4 > out_bytes.size()) {
            err = "KiPulseVisual op OOB";
            return false;
        }
        if (rd_u32(out_bytes.data() + off) != old_v) {
            err = "KiPulseVisual expected old u32 mismatch at offset " + std::to_string(off);
            return false;
        }
        wr_u32(out_bytes.data() + off, new_v);
    }
    if (file_entry.contains("result_sha256") && file_entry.at("result_sha256").is_string()) {
        std::string exp = to_upper_ascii(file_entry.at("result_sha256").get<std::string>());
        if (sha256_hex(out_bytes) != exp) {
            err = "KiPulseVisual result SHA-256 mismatch for rid " + std::to_string(rid);
            return false;
        }
    }
    char fname[32]{};
    std::snprintf(fname, sizeof(fname), "0x%08X.g1e", rid);
    out_filename = fname;
    return true;
}

}  // namespace n3
