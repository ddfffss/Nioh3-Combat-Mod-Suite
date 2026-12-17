#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "sha256.hpp"

namespace n3 {

namespace fs = std::filesystem;

inline std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int needed = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

inline std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                       nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                          out.data(), needed, nullptr, nullptr);
    return out;
}

inline fs::path path_from_utf8(const std::string& s) {
    return fs::path(utf8_to_wide(s));
}

inline std::string path_to_utf8(const fs::path& p) {
    return wide_to_utf8(p.wstring());
}

inline std::string normalize_rel_slashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

inline bool iequals_wide(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wchar_t ca = a[i];
        wchar_t cb = b[i];
        if (ca >= L'A' && ca <= L'Z') ca = static_cast<wchar_t>(ca - L'A' + L'a');
        if (cb >= L'A' && cb <= L'Z') cb = static_cast<wchar_t>(cb - L'A' + L'a');
        if (ca != cb) return false;
    }
    return true;
}

inline bool iequals_ascii(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

inline bool is_process_running_w(const std::wstring& exe_name) {
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (::Process32FirstW(snap, &pe)) {
        do {
            if (iequals_wide(pe.szExeFile, exe_name)) {
                found = true;
                break;
            }
        } while (::Process32NextW(snap, &pe));
    }
    ::CloseHandle(snap);
    return found;
}

inline bool is_nioh3_running() {
    return is_process_running_w(L"Nioh3.exe");
}

inline bool is_reparse_point_path(const fs::path& p) {
    DWORD attrs = ::GetFileAttributesW(p.wstring().c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    return (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

inline bool has_reparse_ancestor(const fs::path& p) {
    std::error_code ec;
    fs::path cur = fs::absolute(p, ec);
    if (ec) cur = p;
    while (!cur.empty()) {
        if (is_reparse_point_path(cur)) return true;
        fs::path parent = cur.parent_path();
        if (parent == cur) break;
        cur = parent;
    }
    return false;
}

inline bool read_file_bytes(const fs::path& p, std::vector<uint8_t>& out, std::string& err) {
    HANDLE h = ::CreateFileW(p.wstring().c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                             nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = "Failed to open for read: " + path_to_utf8(p) +
              " (Win32=" + std::to_string(::GetLastError()) + ")";
        return false;
    }
    LARGE_INTEGER sz{};
    if (!::GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        DWORD le = ::GetLastError();
        ::CloseHandle(h);
        err = "Failed to query size: " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    const uint64_t total = static_cast<uint64_t>(sz.QuadPart);
    out.resize(static_cast<size_t>(total));
    uint64_t pos = 0;
    while (pos < total) {
        DWORD to_read = static_cast<DWORD>((std::min<uint64_t>)(total - pos, 64ull * 1024 * 1024));
        DWORD got = 0;
        if (!::ReadFile(h, out.data() + pos, to_read, &got, nullptr) || got == 0) {
            DWORD le = ::GetLastError();
            ::CloseHandle(h);
            err = "Failed reading file: " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
            return false;
        }
        pos += got;
    }
    ::CloseHandle(h);
    return true;
}

inline bool read_file_range(const fs::path& p, uint64_t offset, size_t len,
                            std::vector<uint8_t>& out, std::string& err) {
    HANDLE h = ::CreateFileW(p.wstring().c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = "Failed to open for range read: " + path_to_utf8(p) +
              " (Win32=" + std::to_string(::GetLastError()) + ")";
        return false;
    }
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(offset);
    if (!::SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) {
        DWORD le = ::GetLastError();
        ::CloseHandle(h);
        err = "SetFilePointerEx failed on " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    out.resize(len);
    size_t pos = 0;
    while (pos < len) {
        DWORD to_read = static_cast<DWORD>((std::min<size_t>)(len - pos, 64u * 1024 * 1024));
        DWORD got = 0;
        if (!::ReadFile(h, out.data() + pos, to_read, &got, nullptr) || got == 0) {
            DWORD le = ::GetLastError();
            ::CloseHandle(h);
            err = "ReadFile range failed on " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
            return false;
        }
        pos += got;
    }
    ::CloseHandle(h);
    return true;
}

inline bool sha256_file_stream(const fs::path& p, std::string& hex_out, uint64_t& size_out, std::string& err) {
    HANDLE h = ::CreateFileW(p.wstring().c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                             nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = "Failed to open for hash: " + path_to_utf8(p) +
              " (Win32=" + std::to_string(::GetLastError()) + ")";
        return false;
    }
    LARGE_INTEGER sz{};
    if (!::GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        DWORD le = ::GetLastError();
        ::CloseHandle(h);
        err = "Failed to query size: " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    size_out = static_cast<uint64_t>(sz.QuadPart);
    Sha256 hasher;
    std::vector<uint8_t> buf(1024u * 1024u);
    uint64_t total_read = 0;
    while (total_read < size_out) {
        DWORD got = 0;
        if (!::ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            DWORD le = ::GetLastError();
            ::CloseHandle(h);
            err = "ReadFile failed during hash: " + path_to_utf8(p) + " (Win32=" + std::to_string(le) + ")";
            return false;
        }
        if (got == 0) break;
        hasher.update(buf.data(), got);
        total_read += got;
    }
    ::CloseHandle(h);
    if (total_read != size_out) {
        err = "Short read during hash: " + path_to_utf8(p);
        return false;
    }
    auto d = hasher.finalize();
    hex_out = bytes_to_hex_upper(d.data(), d.size());
    return true;
}

inline bool atomic_write_bytes(const fs::path& dst, const uint8_t* data, size_t len,
                               std::string& written_sha256, std::string& err) {
    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
        if (ec) {
            err = "create_directories failed for " + path_to_utf8(dst.parent_path()) + ": " + ec.message();
            return false;
        }
    }
    const std::string expected_sha = sha256_hex(data, len);
    const fs::path tmp = fs::path(dst.wstring() + L".composer_" +
                                  std::to_wstring(::GetCurrentProcessId()) + L".tmp");

    HANDLE h = ::CreateFileW(tmp.wstring().c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = "Failed to create temp file: " + path_to_utf8(tmp) +
              " (Win32=" + std::to_string(::GetLastError()) + ")";
        return false;
    }
    size_t pos = 0;
    while (pos < len) {
        DWORD chunk = static_cast<DWORD>((std::min<size_t>)(len - pos, 64u * 1024 * 1024));
        DWORD wrote = 0;
        if (!::WriteFile(h, data + pos, chunk, &wrote, nullptr) || wrote != chunk) {
            DWORD le = ::GetLastError();
            ::CloseHandle(h);
            ::DeleteFileW(tmp.wstring().c_str());
            err = "WriteFile failed on temp file: " + path_to_utf8(tmp) +
                  " (Win32=" + std::to_string(le) + ")";
            return false;
        }
        pos += wrote;
    }
    if (!::FlushFileBuffers(h)) {
        DWORD le = ::GetLastError();
        ::CloseHandle(h);
        ::DeleteFileW(tmp.wstring().c_str());
        err = "FlushFileBuffers failed on temp file: " + path_to_utf8(tmp) +
              " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    ::CloseHandle(h);

    // Read-back SHA-256 verification before atomic commit
    std::string verify_sha;
    uint64_t verify_sz = 0;
    if (!sha256_file_stream(tmp, verify_sha, verify_sz, err)) {
        ::DeleteFileW(tmp.wstring().c_str());
        return false;
    }
    if (verify_sz != len || verify_sha != expected_sha) {
        ::DeleteFileW(tmp.wstring().c_str());
        err = "Temp file SHA-256 readback mismatch on " + path_to_utf8(dst);
        return false;
    }

    if (!::MoveFileExW(tmp.wstring().c_str(), dst.wstring().c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD le = ::GetLastError();
        ::DeleteFileW(tmp.wstring().c_str());
        err = "MoveFileExW failed committing " + path_to_utf8(dst) +
              " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    written_sha256 = expected_sha;
    return true;
}

inline bool atomic_write_bytes(const fs::path& dst, const std::vector<uint8_t>& v,
                               std::string& written_sha256, std::string& err) {
    return atomic_write_bytes(dst, v.data(), v.size(), written_sha256, err);
}

inline bool atomic_copy_file_verified(const fs::path& src, const fs::path& dst,
                                      const std::string& expected_sha_optional,
                                      std::string& actual_sha_out, uint64_t& size_out,
                                      std::string& err) {
    std::string src_sha;
    uint64_t src_sz = 0;
    if (!sha256_file_stream(src, src_sha, src_sz, err)) return false;
    if (!expected_sha_optional.empty() && src_sha != to_upper_ascii(expected_sha_optional)) {
        err = "Source SHA-256 mismatch for " + path_to_utf8(src) + ": got " + src_sha +
              ", expected " + expected_sha_optional;
        return false;
    }

    std::error_code ec;
    if (dst.has_parent_path()) {
        fs::create_directories(dst.parent_path(), ec);
        if (ec) {
            err = "create_directories failed: " + ec.message();
            return false;
        }
    }
    const fs::path tmp = fs::path(dst.wstring() + L".composer_" +
                                  std::to_wstring(::GetCurrentProcessId()) + L".tmp");

    HANDLE hin = ::CreateFileW(src.wstring().c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                               nullptr);
    if (hin == INVALID_HANDLE_VALUE) {
        err = "Failed to open source for copy: " + path_to_utf8(src);
        return false;
    }
    HANDLE hout = ::CreateFileW(tmp.wstring().c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hout == INVALID_HANDLE_VALUE) {
        ::CloseHandle(hin);
        err = "Failed to create temp copy target: " + path_to_utf8(tmp);
        return false;
    }

    std::vector<uint8_t> buf(4u * 1024u * 1024u);
    Sha256 hasher;
    uint64_t copied = 0;
    while (copied < src_sz) {
        DWORD got = 0;
        if (!::ReadFile(hin, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            ::CloseHandle(hin);
            ::CloseHandle(hout);
            ::DeleteFileW(tmp.wstring().c_str());
            err = "ReadFile failed during copy: " + path_to_utf8(src);
            return false;
        }
        if (got == 0) break;
        DWORD wrote = 0;
        if (!::WriteFile(hout, buf.data(), got, &wrote, nullptr) || wrote != got) {
            ::CloseHandle(hin);
            ::CloseHandle(hout);
            ::DeleteFileW(tmp.wstring().c_str());
            err = "WriteFile failed during copy: " + path_to_utf8(tmp);
            return false;
        }
        hasher.update(buf.data(), got);
        copied += got;
    }
    ::CloseHandle(hin);
    if (!::FlushFileBuffers(hout)) {
        ::CloseHandle(hout);
        ::DeleteFileW(tmp.wstring().c_str());
        err = "FlushFileBuffers failed on copy temp: " + path_to_utf8(tmp);
        return false;
    }
    ::CloseHandle(hout);

    auto d = hasher.finalize();
    std::string stream_sha = bytes_to_hex_upper(d.data(), d.size());
    if (copied != src_sz || stream_sha != src_sha) {
        ::DeleteFileW(tmp.wstring().c_str());
        err = "Streaming copy mismatch on " + path_to_utf8(src);
        return false;
    }
    std::string rb_sha;
    uint64_t rb_sz = 0;
    if (!sha256_file_stream(tmp, rb_sha, rb_sz, err) || rb_sz != src_sz || rb_sha != src_sha) {
        ::DeleteFileW(tmp.wstring().c_str());
        err = "Readback verify failed on temp copy " + path_to_utf8(dst);
        return false;
    }
    if (!::MoveFileExW(tmp.wstring().c_str(), dst.wstring().c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD le = ::GetLastError();
        ::DeleteFileW(tmp.wstring().c_str());
        err = "MoveFileExW failed on " + path_to_utf8(dst) + " (Win32=" + std::to_string(le) + ")";
        return false;
    }
    actual_sha_out = src_sha;
    size_out = src_sz;
    return true;
}

inline bool is_valid_pe64_file(const fs::path& p, bool require_dll) {
    HANDLE h = ::CreateFileW(p.wstring().c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    uint8_t dos[64]{};
    DWORD got = 0;
    if (!::ReadFile(h, dos, sizeof(dos), &got, nullptr) || got != sizeof(dos)) {
        ::CloseHandle(h);
        return false;
    }
    if (dos[0] != 'M' || dos[1] != 'Z') {
        ::CloseHandle(h);
        return false;
    }
    uint32_t pe_off = 0;
    std::memcpy(&pe_off, dos + 0x3C, 4);
    if (pe_off < 64 || pe_off > 1024 * 1024) {
        ::CloseHandle(h);
        return false;
    }
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(pe_off);
    if (!::SetFilePointerEx(h, li, nullptr, FILE_BEGIN)) {
        ::CloseHandle(h);
        return false;
    }
    uint8_t pe[28]{};
    if (!::ReadFile(h, pe, sizeof(pe), &got, nullptr) || got != sizeof(pe)) {
        ::CloseHandle(h);
        return false;
    }
    ::CloseHandle(h);
    if (pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) return false;
    uint16_t machine = 0, chars = 0, opt_magic = 0;
    std::memcpy(&machine, pe + 4, 2);
    std::memcpy(&chars, pe + 22, 2);
    std::memcpy(&opt_magic, pe + 24, 2);
    if (machine != 0x8664u || opt_magic != 0x020Bu) return false;
    if (require_dll && (chars & 0x2000u) == 0) return false;
    return true;
}

inline bool is_vcredist_x64_present() {
    wchar_t sysdir[MAX_PATH]{};
    UINT n = ::GetSystemDirectoryW(sysdir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    fs::path base(sysdir);
    return is_valid_pe64_file(base / L"vcruntime140.dll", true) &&
           is_valid_pe64_file(base / L"vcruntime140_1.dll", true) &&
           is_valid_pe64_file(base / L"msvcp140.dll", true);
}

inline std::string get_env_utf8(const wchar_t* name) {
    DWORD needed = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring buf(needed, L'\0');
    DWORD got = ::GetEnvironmentVariableW(name, buf.data(), needed);
    if (got == 0) return {};
    buf.resize(got);
    return wide_to_utf8(buf);
}

inline std::string utc_now_iso8601() {
    SYSTEMTIME st{};
    ::GetSystemTime(&st);
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return std::string(buf);
}

inline std::string local_timestamp_tag() {
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%04u%02u%02u-%02u%02u%02u-%03u",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return std::string(buf);
}

inline uint16_t rd_u16(const uint8_t* p) noexcept {
    uint16_t v = 0;
    std::memcpy(&v, p, 2);
    return v;
}
inline int16_t rd_i16(const uint8_t* p) noexcept {
    int16_t v = 0;
    std::memcpy(&v, p, 2);
    return v;
}
inline uint32_t rd_u32(const uint8_t* p) noexcept {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}
inline int32_t rd_i32(const uint8_t* p) noexcept {
    int32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}
inline uint64_t rd_u64(const uint8_t* p) noexcept {
    uint64_t v = 0;
    std::memcpy(&v, p, 8);
    return v;
}

inline void wr_u16(uint8_t* p, uint16_t v) noexcept { std::memcpy(p, &v, 2); }
inline void wr_i16(uint8_t* p, int16_t v) noexcept { std::memcpy(p, &v, 2); }
inline void wr_u32(uint8_t* p, uint32_t v) noexcept { std::memcpy(p, &v, 4); }
inline void wr_i32(uint8_t* p, int32_t v) noexcept { std::memcpy(p, &v, 4); }
inline void wr_u64(uint8_t* p, uint64_t v) noexcept { std::memcpy(p, &v, 8); }

inline uint64_t align_up_u64(uint64_t val, uint64_t align) noexcept {
    return (val + align - 1ull) & ~(align - 1ull);
}
inline size_t align_up_sz(size_t val, size_t align) noexcept {
    return (val + align - 1u) & ~(align - 1u);
}

}  // namespace n3
