#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

namespace uss::lfmb {

namespace detail {

struct BitReader {
    const uint8_t* data{};
    size_t size{};
    size_t pos{};
    uint32_t bit_buf{};
    uint32_t bit_cnt{};

    bool Need(uint32_t n) noexcept {
        while (bit_cnt < n) {
            if (pos >= size) return false;
            bit_buf |= static_cast<uint32_t>(data[pos++]) << bit_cnt;
            bit_cnt += 8u;
        }
        return true;
    }

    bool ReadBits(uint32_t n, uint32_t& out) noexcept {
        if (n == 0u) {
            out = 0u;
            return true;
        }
        if (!Need(n)) return false;
        out = bit_buf & ((1u << n) - 1u);
        bit_buf >>= n;
        bit_cnt -= n;
        return true;
    }

    void AlignByte() noexcept {
        const uint32_t drop = bit_cnt & 7u;
        bit_buf >>= drop;
        bit_cnt -= drop;
    }

    bool ReadU16Aligned(uint16_t& out) noexcept {
        uint32_t v = 0u;
        if (!ReadBits(16u, v)) return false;
        out = static_cast<uint16_t>(v);
        return true;
    }
};

struct HuffmanTree {
    static constexpr uint32_t kMaxBits = 15u;
    std::array<uint16_t, kMaxBits + 1u> count{};
    std::array<uint16_t, 288u> symbols{};

    bool Build(std::span<const uint8_t> lengths, bool allow_empty = false) noexcept {
        if (lengths.size() > symbols.size()) return false;
        count.fill(0u);
        for (const uint8_t len : lengths) {
            if (len > kMaxBits) return false;
            if (len > 0u) ++count[len];
        }
        std::array<uint16_t, kMaxBits + 1u> offs{};
        uint32_t left = 1u;
        uint16_t sum = 0u;
        for (uint32_t b = 1u; b <= kMaxBits; ++b) {
            offs[b] = sum;
            sum = static_cast<uint16_t>(sum + count[b]);
            left <<= 1u;
            if (count[b] > left) return false;
            left -= count[b];
        }
        if (sum == 0u) return allow_empty;
        for (size_t i = 0; i < lengths.size(); ++i) {
            const uint8_t len = lengths[i];
            if (len > 0u) {
                symbols[offs[len]++] = static_cast<uint16_t>(i);
            }
        }
        return true;
    }

    bool Decode(BitReader& br, uint16_t& sym) const noexcept {
        int32_t code = 0;
        int32_t first = 0;
        int32_t index = 0;
        for (uint32_t len = 1u; len <= kMaxBits; ++len) {
            uint32_t bit = 0u;
            if (!br.ReadBits(1u, bit)) return false;
            code |= static_cast<int32_t>(bit);
            const int32_t cnt = static_cast<int32_t>(count[len]);
            if (code - cnt < first) {
                sym = symbols[static_cast<size_t>(index + (code - first))];
                return true;
            }
            index += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return false;
    }
};

inline uint32_t Adler32(std::span<const uint8_t> data) noexcept {
    constexpr uint32_t kMod = 65521u;
    uint32_t a = 1u;
    uint32_t b = 0u;
    for (const uint8_t byte : data) {
        a += byte;
        if (a >= kMod) a -= kMod;
        b += a;
        if (b >= kMod) b -= kMod;
    }
    return (b << 16u) | a;
}

inline bool DecodeBlock(BitReader& br, const HuffmanTree& lit_tree, const HuffmanTree& dist_tree,
                        std::vector<uint8_t>& out, size_t max_out) {
    static constexpr std::array<uint16_t, 29> kLenBase{
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr std::array<uint8_t, 29> kLenExtra{
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr std::array<uint16_t, 30> kDistBase{
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr std::array<uint8_t, 30> kDistExtra{
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        uint16_t sym = 0u;
        if (!lit_tree.Decode(br, sym)) return false;
        if (sym < 256u) {
            if (out.size() >= max_out) return false;
            out.push_back(static_cast<uint8_t>(sym));
        } else if (sym == 256u) {
            return true;
        } else {
            const uint32_t lidx = static_cast<uint32_t>(sym) - 257u;
            if (lidx >= kLenBase.size()) return false;
            uint32_t extra = 0u;
            if (!br.ReadBits(kLenExtra[lidx], extra)) return false;
            const size_t length = static_cast<size_t>(kLenBase[lidx]) + extra;

            uint16_t dsym = 0u;
            if (!dist_tree.Decode(br, dsym)) return false;
            if (dsym >= kDistBase.size()) return false;
            uint32_t dextra = 0u;
            if (!br.ReadBits(kDistExtra[dsym], dextra)) return false;
            const size_t dist = static_cast<size_t>(kDistBase[dsym]) + dextra;
            if (dist == 0u || dist > out.size() || out.size() + length > max_out) return false;

            for (size_t i = 0; i < length; ++i) {
                const uint8_t b = out[out.size() - dist];
                out.push_back(b);
            }
        }
    }
}

} // namespace detail

// RFC 1950 zlib stream decompressor (with Adler-32 verification), zero external dependencies.
inline bool InflateZlib(std::span<const uint8_t> in, std::vector<uint8_t>& out, size_t max_out) {
    if (in.size() < 6u) return false;
    const uint8_t cmf = in[0];
    const uint8_t flg = in[1];
    if ((cmf & 0x0Fu) != 8u || (cmf >> 4u) > 7u) return false;
    if (((static_cast<uint32_t>(cmf) << 8u) | flg) % 31u != 0u) return false;
    if ((flg & 0x20u) != 0u) return false; // preset dictionary unsupported

    detail::BitReader br{in.data() + 2u, in.size() - 6u, 0u, 0u, 0u};
    const size_t start_size = out.size();
    const size_t limit = start_size + max_out;

    uint32_t bfinal = 0u;
    do {
        uint32_t btype = 0u;
        if (!br.ReadBits(1u, bfinal) || !br.ReadBits(2u, btype)) return false;

        if (btype == 0u) {
            br.AlignByte();
            uint16_t len = 0u;
            uint16_t nlen = 0u;
            if (!br.ReadU16Aligned(len) || !br.ReadU16Aligned(nlen)) return false;
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (out.size() + len > limit) return false;
            for (uint16_t i = 0; i < len; ++i) {
                uint32_t bv = 0u;
                if (!br.ReadBits(8u, bv)) return false;
                out.push_back(static_cast<uint8_t>(bv));
            }
        } else if (btype == 1u) {
            std::array<uint8_t, 288> lit_lens{};
            for (size_t i = 0; i <= 143; ++i) lit_lens[i] = 8u;
            for (size_t i = 144; i <= 255; ++i) lit_lens[i] = 9u;
            for (size_t i = 256; i <= 279; ++i) lit_lens[i] = 7u;
            for (size_t i = 280; i <= 287; ++i) lit_lens[i] = 8u;
            std::array<uint8_t, 32> dist_lens{};
            dist_lens.fill(5u);

            detail::HuffmanTree lit_tree{};
            detail::HuffmanTree dist_tree{};
            if (!lit_tree.Build(lit_lens) || !dist_tree.Build(dist_lens)) return false;
            if (!detail::DecodeBlock(br, lit_tree, dist_tree, out, limit)) return false;
        } else if (btype == 2u) {
            uint32_t hlit = 0u, hdist = 0u, hclen = 0u;
            if (!br.ReadBits(5u, hlit) || !br.ReadBits(5u, hdist) || !br.ReadBits(4u, hclen)) return false;
            hlit += 257u;
            hdist += 1u;
            hclen += 4u;
            if (hlit > 286u || hdist > 30u) return false;

            static constexpr std::array<uint8_t, 19> kOrder{
                16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
            };
            std::array<uint8_t, 19> cl_lens{};
            for (uint32_t i = 0; i < hclen; ++i) {
                uint32_t v = 0u;
                if (!br.ReadBits(3u, v)) return false;
                cl_lens[kOrder[i]] = static_cast<uint8_t>(v);
            }
            detail::HuffmanTree cl_tree{};
            if (!cl_tree.Build(cl_lens)) return false;

            std::array<uint8_t, 316> all_lens{};
            const uint32_t total = hlit + hdist;
            uint32_t idx = 0u;
            while (idx < total) {
                uint16_t sym = 0u;
                if (!cl_tree.Decode(br, sym)) return false;
                if (sym < 16u) {
                    all_lens[idx++] = static_cast<uint8_t>(sym);
                } else if (sym == 16u) {
                    if (idx == 0u) return false;
                    uint32_t rep = 0u;
                    if (!br.ReadBits(2u, rep)) return false;
                    rep += 3u;
                    if (idx + rep > total) return false;
                    const uint8_t prev = all_lens[idx - 1u];
                    for (uint32_t r = 0; r < rep; ++r) all_lens[idx++] = prev;
                } else if (sym == 17u) {
                    uint32_t rep = 0u;
                    if (!br.ReadBits(3u, rep)) return false;
                    rep += 3u;
                    if (idx + rep > total) return false;
                    for (uint32_t r = 0; r < rep; ++r) all_lens[idx++] = 0u;
                } else if (sym == 18u) {
                    uint32_t rep = 0u;
                    if (!br.ReadBits(7u, rep)) return false;
                    rep += 11u;
                    if (idx + rep > total) return false;
                    for (uint32_t r = 0; r < rep; ++r) all_lens[idx++] = 0u;
                } else {
                    return false;
                }
            }
            detail::HuffmanTree lit_tree{};
            detail::HuffmanTree dist_tree{};
            if (!lit_tree.Build(std::span<const uint8_t>(all_lens.data(), hlit))) return false;
            if (!dist_tree.Build(std::span<const uint8_t>(all_lens.data() + hlit, hdist), true)) return false;
            if (!detail::DecodeBlock(br, lit_tree, dist_tree, out, limit)) return false;
        } else {
            return false;
        }
    } while (bfinal == 0u);

    const size_t t_off = in.size() - 4u;
    const uint32_t expected_adler =
        (static_cast<uint32_t>(in[t_off]) << 24u) |
        (static_cast<uint32_t>(in[t_off + 1u]) << 16u) |
        (static_cast<uint32_t>(in[t_off + 2u]) << 8u) |
        static_cast<uint32_t>(in[t_off + 3u]);
    const uint32_t actual_adler = detail::Adler32(
        std::span<const uint8_t>(out.data() + start_size, out.size() - start_size));
    return actual_adler == expected_adler;
}

struct TocEntry {
    uint64_t offset{};
    uint64_t uncomp_size{};
    uint64_t comp_size{};
    uint64_t is_compressed{};
};

class ArchiveReader {
public:
    bool OpenAndVerify(const std::filesystem::path& archive_path,
                       const std::filesystem::path& load_inf_path) {
        entries_.clear();
        archive_path_.clear();

        // 1. Read and validate load_inf_XX.bin
        std::ifstream inf(load_inf_path, std::ios::binary | std::ios::ate);
        if (!inf) return false;
        const auto inf_len = inf.tellg();
        if (inf_len < 4 || inf_len > 4 * 1024 * 1024) return false;
        std::vector<uint8_t> inf_bytes(static_cast<size_t>(inf_len));
        inf.seekg(0);
        if (!inf.read(reinterpret_cast<char*>(inf_bytes.data()), inf_len)) return false;

        uint32_t inf_count = 0u;
        std::memcpy(&inf_count, inf_bytes.data(), 4u);
        if (inf_count == 0u || inf_count > 65536u) return false;
        if (inf_bytes.size() != 4u + static_cast<size_t>(inf_count) * 12u) return false;

        // 2. Read and validate LFMB header + TOC of archive_XX.bin
        std::ifstream arc(archive_path, std::ios::binary | std::ios::ate);
        if (!arc) return false;
        const auto arc_len = arc.tellg();
        if (arc_len < 32) return false;
        const uint64_t file_size = static_cast<uint64_t>(arc_len);
        if ((file_size & 0xFFFull) != 0ull) return false;

        uint8_t hdr[32]{};
        arc.seekg(0);
        if (!arc.read(reinterpret_cast<char*>(hdr), 32)) return false;
        if (std::memcmp(hdr, "LFMB", 4u) != 0) return false;

        uint32_t reserved = 0u;
        uint64_t entry_count = 0u, total_size = 0u, alignment = 0u;
        std::memcpy(&reserved, hdr + 4u, 4u);
        std::memcpy(&entry_count, hdr + 8u, 8u);
        std::memcpy(&total_size, hdr + 16u, 8u);
        std::memcpy(&alignment, hdr + 24u, 8u);
        if (reserved != 0u || entry_count != inf_count || total_size != file_size || alignment != 0x1000ull) {
            return false;
        }
        const uint64_t toc_end = 32ull + entry_count * 32ull;
        if (toc_end > file_size) return false;

        std::vector<uint8_t> toc_bytes(static_cast<size_t>(entry_count * 32ull));
        if (!arc.read(reinterpret_cast<char*>(toc_bytes.data()),
                      static_cast<std::streamsize>(toc_bytes.size()))) {
            return false;
        }

        entries_.resize(static_cast<size_t>(entry_count));
        uint64_t prev_end = toc_end;
        for (uint32_t i = 0; i < inf_count; ++i) {
            TocEntry e{};
            std::memcpy(&e.offset, toc_bytes.data() + i * 32u + 0u, 8u);
            std::memcpy(&e.uncomp_size, toc_bytes.data() + i * 32u + 8u, 8u);
            std::memcpy(&e.comp_size, toc_bytes.data() + i * 32u + 16u, 8u);
            std::memcpy(&e.is_compressed, toc_bytes.data() + i * 32u + 24u, 8u);

            uint32_t li_idx = 0u, li_uncomp = 0u, li_comp_flag = 0u;
            std::memcpy(&li_idx, inf_bytes.data() + 4u + i * 12u + 0u, 4u);
            std::memcpy(&li_uncomp, inf_bytes.data() + 4u + i * 12u + 4u, 4u);
            std::memcpy(&li_comp_flag, inf_bytes.data() + 4u + i * 12u + 8u, 4u);

            if (li_idx != i || li_uncomp != e.uncomp_size || li_comp_flag != e.is_compressed) return false;
            if ((e.offset & 0xFFFull) != 0ull || e.offset < prev_end) return false;
            if (e.comp_size > file_size || e.offset > file_size - e.comp_size) return false;
            if (e.is_compressed > 1ull) return false;
            if (e.is_compressed == 0ull) {
                if (e.comp_size != e.uncomp_size) return false;
            } else {
                if ((e.comp_size & 0xFull) != 0ull) return false;
            }
            prev_end = e.offset + e.comp_size;
            entries_[i] = e;
        }
        archive_path_ = archive_path;
        return true;
    }

    [[nodiscard]] size_t EntryCount() const noexcept { return entries_.size(); }

    bool ReadEntry(size_t index, std::vector<uint8_t>& out, size_t max_uncomp = 8u * 1024u * 1024u) const {
        out.clear();
        if (index >= entries_.size() || archive_path_.empty()) return false;
        const auto& e = entries_[index];
        if (e.uncomp_size > max_uncomp || e.comp_size > max_uncomp * 2u + 65536u) return false;

        std::ifstream arc(archive_path_, std::ios::binary);
        if (!arc) return false;
        arc.seekg(static_cast<std::streamoff>(e.offset));
        std::vector<uint8_t> raw(static_cast<size_t>(e.comp_size));
        if (!arc.read(reinterpret_cast<char*>(raw.data()),
                      static_cast<std::streamsize>(raw.size()))) {
            return false;
        }

        if (e.is_compressed == 0ull) {
            out = std::move(raw);
            return out.size() == e.uncomp_size;
        }

        out.reserve(static_cast<size_t>(e.uncomp_size));
        size_t pos = 0u;
        const size_t end = raw.size();
        while (pos < end && out.size() < e.uncomp_size) {
            if (pos + 4u > end) return false;
            uint32_t hdr = 0u;
            std::memcpy(&hdr, raw.data() + pos, 4u);
            if ((hdr & ~0xFFFFu) != 0u) return false;
            const bool is_z = (hdr & 0x8000u) != 0u;
            const size_t blen = static_cast<size_t>(hdr & 0x7FFFu);
            if (blen == 0u || pos + 4u + blen > end) return false;

            const size_t before = out.size();
            if (is_z) {
                if (!InflateZlib(std::span<const uint8_t>(raw.data() + pos + 4u, blen), out, 0x4000u)) {
                    return false;
                }
            } else {
                if (blen > 0x4000u || out.size() + blen > e.uncomp_size) return false;
                out.insert(out.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos + 4u),
                           raw.begin() + static_cast<std::ptrdiff_t>(pos + 4u + blen));
            }
            if (out.size() - before > 0x4000u) return false;

            const size_t step = (4u + blen + 0xFu) & ~size_t{0xFu};
            if (pos + step > end) return false;
            for (size_t p = pos + 4u + blen; p < pos + step; ++p) {
                if (raw[p] != 0u) return false;
            }
            pos += step;
        }
        if (out.size() != e.uncomp_size) return false;
        for (size_t p = pos; p < end; ++p) {
            if (raw[p] != 0u) return false;
        }
        return true;
    }

private:
    std::filesystem::path archive_path_{};
    std::vector<TocEntry> entries_{};
};

} // namespace uss::lfmb
