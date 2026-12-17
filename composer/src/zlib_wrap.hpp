#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "zlib.h"

namespace n3 {

inline uint32_t crc32_bytes(const uint8_t* data, size_t len) {
    uLong crc = ::crc32(0L, Z_NULL, 0);
    size_t pos = 0;
    while (pos < len) {
        size_t chunk = len - pos;
        if (chunk > 0x40000000u) chunk = 0x40000000u;
        crc = ::crc32(crc, data + pos, static_cast<uInt>(chunk));
        pos += chunk;
    }
    return static_cast<uint32_t>(crc);
}

inline uint32_t crc32_bytes(const std::vector<uint8_t>& v) {
    if (v.empty()) return crc32_bytes(nullptr, 0);
    return crc32_bytes(v.data(), v.size());
}

inline bool zlib_compress_bytes(const uint8_t* src, size_t src_len, int level,
                                std::vector<uint8_t>& out, std::string& err) {
    if (src_len > static_cast<size_t>((std::numeric_limits<uLong>::max)())) {
        err = "zlib_compress_bytes: input exceeds uLong range";
        return false;
    }
    uLong bound = ::compressBound(static_cast<uLong>(src_len));
    out.resize(bound);
    uLongf dst_len = bound;
    int rc = ::compress2(out.data(), &dst_len, src, static_cast<uLong>(src_len), level);
    if (rc != Z_OK) {
        err = "zlib compress2 failed with code " + std::to_string(rc);
        return false;
    }
    out.resize(dst_len);
    return true;
}

inline bool zlib_decompress_exact(const uint8_t* src, size_t src_len, size_t expected_raw_size,
                                  std::vector<uint8_t>& out, std::string& err) {
    if (expected_raw_size == 0 && src_len == 0) {
        out.clear();
        return true;
    }
    out.resize(expected_raw_size);
    z_stream strm{};
    int rc = ::inflateInit(&strm);
    if (rc != Z_OK) {
        err = "inflateInit failed: " + std::to_string(rc);
        return false;
    }
    strm.next_in = const_cast<Bytef*>(src);
    size_t in_pos = 0;
    size_t out_pos = 0;

    while (true) {
        if (strm.avail_in == 0 && in_pos < src_len) {
            size_t take = src_len - in_pos;
            if (take > 0x40000000u) take = 0x40000000u;
            strm.next_in = const_cast<Bytef*>(src + in_pos);
            strm.avail_in = static_cast<uInt>(take);
            in_pos += take;
        }
        if (strm.avail_out == 0 && out_pos < expected_raw_size) {
            size_t room = expected_raw_size - out_pos;
            if (room > 0x40000000u) room = 0x40000000u;
            strm.next_out = out.data() + out_pos;
            strm.avail_out = static_cast<uInt>(room);
            out_pos += room;
        }
        uInt prev_out = strm.avail_out;
        rc = ::inflate(&strm, Z_NO_FLUSH);
        if (rc == Z_STREAM_END) {
            size_t total_out = strm.total_out;
            // For >4GB streams total_out wraps on 32-bit uLong (Windows!), track manually:
            size_t actual_written = out_pos - strm.avail_out;
            size_t remaining_in = (src_len - in_pos) + strm.avail_in;
            ::inflateEnd(&strm);
            (void)total_out;
            if (actual_written != expected_raw_size) {
                err = "zlib inflate size mismatch: got " + std::to_string(actual_written) +
                      ", expected " + std::to_string(expected_raw_size);
                return false;
            }
            if (remaining_in != 0) {
                err = "zlib inflate has trailing unused input bytes: " + std::to_string(remaining_in);
                return false;
            }
            return true;
        }
        if (rc != Z_OK) {
            ::inflateEnd(&strm);
            err = "zlib inflate failed with code " + std::to_string(rc);
            return false;
        }
        if (strm.avail_out == 0 && out_pos == expected_raw_size && prev_out == 0) {
            ::inflateEnd(&strm);
            err = "zlib inflate output exceeded expected_raw_size";
            return false;
        }
    }
}

inline bool zlib_decompress_chunk(const uint8_t* src, size_t src_len, size_t max_out_size,
                                  std::vector<uint8_t>& out, std::string& err) {
    out.resize(max_out_size);
    z_stream strm{};
    int rc = ::inflateInit(&strm);
    if (rc != Z_OK) {
        err = "inflateInit failed: " + std::to_string(rc);
        return false;
    }
    strm.next_in = const_cast<Bytef*>(src);
    strm.avail_in = static_cast<uInt>(src_len);
    strm.next_out = out.data();
    strm.avail_out = static_cast<uInt>(max_out_size);

    rc = ::inflate(&strm, Z_FINISH);
    size_t written = max_out_size - strm.avail_out;
    uInt leftover = strm.avail_in;
    ::inflateEnd(&strm);
    if (rc != Z_STREAM_END) {
        err = "zlib chunk inflate failed (rc=" + std::to_string(rc) + ")";
        return false;
    }
    if (leftover != 0) {
        err = "zlib chunk inflate trailing input (" + std::to_string(leftover) + "B)";
        return false;
    }
    out.resize(written);
    return true;
}

}  // namespace n3
