#pragma once
// On-demand 5-second 200Hz Stack-Walking X-Ray Profiler (triggered by F9 in-game).
// Uses native Windows x64 RtlLookupFunctionEntry + RtlVirtualUnwind (zero dbghelp lockups)
// to attribute both in-game hot functions AND ntdll/driver syscalls to exact Nioh3.exe+FnStart RVAs.

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace perfopt {

struct UnwindFrame {
    uintptr_t rip = 0;
    uintptr_t fn_start = 0;
    uintptr_t mod_base = 0;
};

// Pure POD SEH-safe stack walker (runs AFTER ResumeThread on a copied CONTEXT).
inline uint32_t walk_context_frames_seh(CONTEXT ctx, UnwindFrame* out, uint32_t max_frames) noexcept {
    uint32_t count = 0;
    __try {
        for (uint32_t depth = 0; depth < max_frames; ++depth) {
            const DWORD64 rip = ctx.Rip;
            if (rip < 0x10000ULL) break;

            DWORD64 img_base = 0;
            PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(rip, &img_base, nullptr);

            out[count].rip = static_cast<uintptr_t>(rip);
            out[count].mod_base = static_cast<uintptr_t>(img_base);
            out[count].fn_start = (rf && img_base) ? static_cast<uintptr_t>(img_base + rf->BeginAddress) : static_cast<uintptr_t>(rip);
            ++count;

            if (!rf || !img_base) {
                // Leaf function without pdata: pop return address from Rsp
                if (ctx.Rsp < 0x10000ULL) break;
                DWORD64 ret_addr = 0;
                std::memcpy(&ret_addr, reinterpret_cast<const void*>(ctx.Rsp), sizeof(ret_addr));
                ctx.Rip = ret_addr;
                ctx.Rsp += 8;
            } else {
                PVOID handler_data = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, img_base, rip, rf, &ctx, &handler_data, &establisher, nullptr);
            }
            if (ctx.Rip == 0 || ctx.Rip == rip) break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Stop unwinding cleanly if stack memory was recycled after ResumeThread
    }
    return count;
}

class XRayProfiler {
public:
    struct TargetThread {
        std::string name;
        DWORD tid = 0;
        HANDLE handle = nullptr;
        uint32_t total_samples = 0;
        std::unordered_map<std::string, uint32_t> leaf_hits;
        std::unordered_map<std::string, uint32_t> game_caller_hits;
    };

    static std::string resolve_mod_name(uintptr_t addr, uintptr_t& out_base) {
        out_base = 0;
        if (!addr) return "?";
        HMODULE mod = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(addr), &mod) &&
            mod) {
            out_base = reinterpret_cast<uintptr_t>(mod);
            wchar_t wpath[MAX_PATH]{};
            if (GetModuleFileNameW(mod, wpath, MAX_PATH) > 0) {
                const wchar_t* bn = std::wcsrchr(wpath, L'\\');
                bn = bn ? (bn + 1) : wpath;
                char u8[96]{};
                WideCharToMultiByte(CP_UTF8, 0, bn, -1, u8, sizeof(u8), nullptr, nullptr);
                return u8;
            }
        }
        return "unk";
    }

    static std::string format_frame(const UnwindFrame& f, uintptr_t exe_base) {
        char buf[192]{};
        if (f.mod_base == exe_base && exe_base != 0) {
            std::snprintf(buf, sizeof(buf), "Nioh3.exe+0x%llX",
                          static_cast<unsigned long long>(f.fn_start - exe_base));
            return buf;
        }
        uintptr_t base = f.mod_base;
        std::string mname = resolve_mod_name(f.fn_start ? f.fn_start : f.rip, base);
        if (base != 0) {
            const uintptr_t sym = (f.fn_start >= base) ? f.fn_start : f.rip;
            std::snprintf(buf, sizeof(buf), "%s+0x%llX", mname.c_str(),
                          static_cast<unsigned long long>(sym - base));
        } else {
            std::snprintf(buf, sizeof(buf), "0x%llX", static_cast<unsigned long long>(f.rip));
        }
        return buf;
    }

    static bool run_capture(const wchar_t* out_path, uint32_t duration_ms, uint32_t interval_ms,
                            std::string& out_summary) {
        const uintptr_t exe_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const DWORD pid = GetCurrentProcessId();
        const DWORD self_tid = GetCurrentThreadId();

        static const char* const kWantNames[] = {
            "[App]Game",
            "KIDSTaskScheduler0",
            "SynergisticDispatcherTask",
            "KIDSTaskScheduler12",
        };
        std::vector<TargetThread> targets;
        for (const char* nm : kWantNames) {
            TargetThread t{};
            t.name = nm;
            targets.push_back(std::move(t));
        }

        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te{};
            te.dwSize = sizeof(te);
            if (Thread32First(snap, &te)) {
                do {
                    if (te.th32OwnerProcessID != pid || te.th32ThreadID == self_tid) continue;
                    HANDLE ht = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT,
                                           FALSE, te.th32ThreadID);
                    if (!ht) continue;
                    PWSTR wdesc = nullptr;
                    bool kept = false;
                    if (SUCCEEDED(GetThreadDescription(ht, &wdesc)) && wdesc) {
                        char u8[96]{};
                        WideCharToMultiByte(CP_UTF8, 0, wdesc, -1, u8, sizeof(u8), nullptr, nullptr);
                        for (auto& t : targets) {
                            if (t.tid == 0 && t.name == u8) {
                                t.tid = te.th32ThreadID;
                                t.handle = ht;
                                kept = true;
                                break;
                            }
                        }
                        LocalFree(wdesc);
                    }
                    if (!kept) CloseHandle(ht);
                } while (Thread32Next(snap, &te));
            }
            CloseHandle(snap);
        }

        const uint32_t steps = (interval_ms > 0) ? (duration_ms / interval_ms) : 1000u;
        for (uint32_t step = 0; step < steps; ++step) {
            for (auto& t : targets) {
                if (!t.handle) continue;
                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                bool ok = false;
                if (SuspendThread(t.handle) != static_cast<DWORD>(-1)) {
                    ok = (GetThreadContext(t.handle, &ctx) != FALSE);
                    ResumeThread(t.handle);
                }
                if (!ok) continue;

                UnwindFrame frames[6]{};
                const uint32_t nf = walk_context_frames_seh(ctx, frames, 6);
                if (nf == 0) continue;

                ++t.total_samples;
                const std::string leaf_str = format_frame(frames[0], exe_base);
                ++t.leaf_hits[leaf_str];

                // Attribute syscall/driver frames to the first Nioh3.exe caller up the stack!
                std::string attr = leaf_str;
                if (frames[0].mod_base != exe_base) {
                    for (uint32_t d = 1; d < nf; ++d) {
                        if (frames[d].mod_base == exe_base) {
                            attr = format_frame(frames[d], exe_base) + " -> " + leaf_str;
                            break;
                        }
                    }
                }
                ++t.game_caller_hits[attr];
            }
            Sleep(interval_ms);
        }

        for (auto& t : targets) {
            if (t.handle) {
                CloseHandle(t.handle);
                t.handle = nullptr;
            }
        }

        FILE* f = _wfopen(out_path, L"wb");
        if (!f) return false;

        std::fprintf(f, "========================================================================\n");
        std::fprintf(f, "Nioh3PerfOpt v0.7 X-Ray Stack-Walk Profile (%ums @ %ums interval)\n",
                     duration_ms, interval_ms);
        std::fprintf(f, "Nioh3.exe Base = 0x%llX\n", static_cast<unsigned long long>(exe_base));
        std::fprintf(f, "========================================================================\n\n");

        uint32_t total_all = 0;
        for (const auto& t : targets) {
            total_all += t.total_samples;
            std::fprintf(f, "--- Thread: %s (tid=%lu, samples=%u) ---\n",
                         t.name.c_str(), static_cast<unsigned long>(t.tid), t.total_samples);
            if (t.total_samples == 0) {
                std::fprintf(f, "  (not found or 0 samples)\n\n");
                continue;
            }

            auto dump_top = [&](const char* title, const std::unordered_map<std::string, uint32_t>& m, size_t top_n) {
                std::vector<std::pair<std::string, uint32_t>> v(m.begin(), m.end());
                std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
                std::fprintf(f, "  [%s]\n", title);
                const size_t lim = (v.size() < top_n) ? v.size() : top_n;
                for (size_t i = 0; i < lim; ++i) {
                    const double pct = 100.0 * static_cast<double>(v[i].second) / static_cast<double>(t.total_samples);
                    std::fprintf(f, "    %5.1f%% (%4u)  %s\n", pct, v[i].second, v[i].first.c_str());
                }
            };

            dump_top("Top 20 Game-Caller Attributed Hotspots", t.game_caller_hits, 20);
            dump_top("Top 10 Raw Leaf Functions", t.leaf_hits, 10);
            std::fprintf(f, "\n");
        }
        std::fclose(f);

        char sb[160]{};
        std::snprintf(sb, sizeof(sb), "captured %u total samples across %zu threads", total_all, targets.size());
        out_summary = sb;
        return true;
    }
};

} // namespace perfopt
