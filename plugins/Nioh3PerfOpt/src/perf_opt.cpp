// Nioh3PerfOpt v0.1 — Native NIOH3-Plugin-Loader Performance Telemetry & Safe-Fixes Plugin
// Target: Steam v3.0.2.0 (DLC2), NVIDIA/AMD/Intel DX12 + Streamline (sl.interposer.dll) safe.
//
// Phase 0 (default): Zero-intrusive frame pacing, DX12 PSO compile, handle leak, debug spam,
//   thread CPU hotspot, VRAM/RAM, and 120Hz lockstep tick-per-frame telemetry.
// Phase 1 (opt-in via Nioh3PerfOpt.ini [Fixes]): Waitable handle leak guard, OutputDebugString
//   suppression, background priority-starvation guard, and VRR Allow-Tearing Present.
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "PluginAPI.h"
#include "safetyhook.hpp"
#include "pins.hpp"
#include "config.hpp"
#include "cpu_math_opt.hpp"
#include "dispatcher_opt.hpp"
#include "dx12_gpu_opt.hpp"
#include "gpu_render_opt.hpp"
#include "gpu_timestamp.hpp"
#include "gpu_xray.hpp"
#include "lockstep.hpp"
#include "perf_stats.hpp"
#include "pso_cache.hpp"
#include "v302_byte_patches.hpp"
#include "vtable_hook.hpp"
#include "xray_profiler.hpp"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using namespace perfopt;

// ---------- Globals ----------
HMODULE g_self_mod = nullptr;
Config g_cfg{};
HANDLE g_log_file = INVALID_HANDLE_VALUE;
SRWLOCK g_log_lock = SRWLOCK_INIT;
wchar_t g_plugin_dir[MAX_PATH]{};

LARGE_INTEGER g_qpc_freq{};
int64_t g_start_qpc = 0;

inline int64_t qpc_now() noexcept {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

inline double qpc_to_ms(int64_t ticks) noexcept {
    return (g_qpc_freq.QuadPart > 0)
               ? (static_cast<double>(ticks) * 1000.0 / static_cast<double>(g_qpc_freq.QuadPart))
               : 0.0;
}

// ---------- Logging ----------
void log_write_raw(const char* text, size_t len) noexcept {
    if (g_log_file == INVALID_HANDLE_VALUE || !text || !len) return;
    AcquireSRWLockExclusive(&g_log_lock);
    DWORD written = 0;
    WriteFile(g_log_file, text, static_cast<DWORD>(len), &written, nullptr);
    ReleaseSRWLockExclusive(&g_log_lock);
}

void logf(const char* fmt, ...) noexcept {
    if (g_log_file == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[2048];
    const int head = std::snprintf(buf, sizeof(buf), "[%02u:%02u:%02u.%03u] ",
                                   st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    if (head <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    int body = std::vsnprintf(buf + head, sizeof(buf) - static_cast<size_t>(head) - 2, fmt, ap);
    va_end(ap);
    if (body < 0) body = 0;
    size_t total = static_cast<size_t>(head + body);
    if (total > sizeof(buf) - 2) total = sizeof(buf) - 2;
    buf[total++] = '\n';
    buf[total] = '\0';
    log_write_raw(buf, total);
}

void init_paths_and_log() noexcept {
    wchar_t mod_path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(g_self_mod, mod_path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    wchar_t* sep = std::wcsrchr(mod_path, L'\\');
    if (!sep) return;
    const size_t dir_len = static_cast<size_t>(sep - mod_path);
    if (dir_len >= MAX_PATH - 64) return;
    std::wmemcpy(g_plugin_dir, mod_path, dir_len);
    g_plugin_dir[dir_len] = L'\0';

    wchar_t log_path[MAX_PATH]{};
    std::swprintf(log_path, MAX_PATH, L"%ls\\Nioh3PerfOpt.log", g_plugin_dir);
    g_log_file = CreateFileW(log_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    // Load or create Nioh3PerfOpt.ini
    wchar_t ini_path[MAX_PATH]{};
    std::swprintf(ini_path, MAX_PATH, L"%ls\\Nioh3PerfOpt.ini", g_plugin_dir);
    HANDLE h_ini = CreateFileW(ini_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h_ini != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER sz{};
        if (GetFileSizeEx(h_ini, &sz) && sz.QuadPart > 0 && sz.QuadPart < 262144) {
            std::string txt(static_cast<size_t>(sz.QuadPart), '\0');
            DWORD rd = 0;
            if (ReadFile(h_ini, txt.data(), static_cast<DWORD>(txt.size()), &rd, nullptr)) {
                txt.resize(rd);
                g_cfg = parse_ini_text(txt);
            }
        }
        CloseHandle(h_ini);
    } else {
        HANDLE h_out = CreateFileW(ini_path, GENERIC_WRITE, FILE_SHARE_READ,
                                   nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h_out != INVALID_HANDLE_VALUE) {
            const char* def = default_ini_text();
            DWORD wr = 0;
            WriteFile(h_out, def, static_cast<DWORD>(std::strlen(def)), &wr, nullptr);
            CloseHandle(h_out);
        }
    }
}

// ---------- Telemetry State ----------
SRWLOCK g_stats_lock = SRWLOCK_INIT;
FrameMetricsWindow g_frame_win(8192);
PsoBucket g_pso_gfx{};
PsoBucket g_pso_cmp{};
PsoBucket g_pso_stream{};
std::atomic<uint64_t> g_pso_lib_creates{0};

// Per-frame transient accumulators (reset at each Present)
std::atomic<uint64_t> g_frame_pso_gfx_cnt{0};
std::atomic<uint64_t> g_frame_pso_gfx_us{0};
std::atomic<uint64_t> g_frame_pso_cmp_cnt{0};
std::atomic<uint64_t> g_frame_pso_cmp_us{0};
std::atomic<uint64_t> g_frame_pso_strm_cnt{0};
std::atomic<uint64_t> g_frame_pso_strm_us{0};
std::atomic<uint32_t> g_frame_clock_ticks{0};

std::atomic<int64_t> g_last_present_qpc{0};
std::atomic<uint64_t> g_total_frames{0};
std::atomic<uint64_t> g_hitch_log_count{0};

// Kernel/Win32 counters
std::atomic<uint64_t> g_waitable_get_calls{0};
std::atomic<uint64_t> g_waitable_close_calls{0};
std::atomic<uint64_t> g_waitable_suppressed_leaks{0};
std::atomic<uint64_t> g_ods_a_calls{0};
std::atomic<uint64_t> g_ods_w_calls{0};
std::atomic<uint64_t> g_set_prio_calls{0};
std::atomic<uint64_t> g_set_prio_high_calls{0};
std::atomic<uint64_t> g_set_prio_clamped_calls{0};
std::atomic<uint64_t> g_set_boost_calls{0};
std::atomic<uint64_t> g_vrr_rewritten_presents{0};
std::atomic<bool> g_vrr_runtime_disabled{false};
std::atomic<uint64_t> g_winmain_idle_waits{0};
std::atomic<uint32_t> g_gpu_vendor_id{0};
std::atomic<uint32_t> g_gpu_device_id{0};
PsoDiskCache g_pso_cache{};

// Hybrid P-core CpuSet IDs
std::vector<ULONG> g_pcore_cpusets;
bool g_is_hybrid_cpu = false;
SRWLOCK g_pin_lock = SRWLOCK_INIT;
std::unordered_set<DWORD> g_pinned_tids;
std::atomic<DWORD> g_pinned_main_tid{0};
std::atomic<DWORD> g_pinned_present_tid{0};

void pin_tid_to_pcores(DWORD tid, HANDLE ht_or_null, const char* role) noexcept {
    if (!g_cfg.pin_hot_threads_to_pcores || !g_is_hybrid_cpu || g_pcore_cpusets.empty() || tid == 0) return;
    AcquireSRWLockExclusive(&g_pin_lock);
    const bool inserted = g_pinned_tids.insert(tid).second;
    ReleaseSRWLockExclusive(&g_pin_lock);
    if (!inserted) return;

    HANDLE ht = ht_or_null;
    bool owned = false;
    if (!ht) {
        ht = OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, tid);
        owned = (ht != nullptr);
    }
    if (!ht) return;
    const BOOL ok = SetThreadSelectedCpuSets(ht, g_pcore_cpusets.data(),
                                             static_cast<ULONG>(g_pcore_cpusets.size()));
    if (owned) CloseHandle(ht);
    logf("[CPU] Pinned %s thread (tid=%lu) to %zu P-core CpuSets -> ok=%d",
         role, static_cast<unsigned long>(tid), g_pcore_cpusets.size(), ok ? 1 : 0);
}

void maybe_pin_current_thread_to_pcores(const char* role, std::atomic<DWORD>& slot) noexcept {
    if (!g_cfg.pin_hot_threads_to_pcores || !g_is_hybrid_cpu || g_pcore_cpusets.empty()) return;
    const DWORD tid = GetCurrentThreadId();
    if (slot.load(std::memory_order_relaxed) == tid) return;
    DWORD expected = slot.load(std::memory_order_relaxed);
    if (!slot.compare_exchange_strong(expected, tid, std::memory_order_acq_rel)) return;
    pin_tid_to_pcores(tid, GetCurrentThread(), role);
}

DWORD g_baseline_handles = 0;
std::atomic<HWND> g_game_hwnd{nullptr};
std::atomic<bool> g_tearing_supported{false};
std::atomic<IDXGIAdapter3*> g_primary_adapter3{nullptr};

// Waitable object cache & tracking (for WL measurement + FixWaitableHandleLeak)
SRWLOCK g_waitable_lock = SRWLOCK_INIT;
IDXGISwapChain* g_cached_waitable_sc = nullptr;
HANDLE g_cached_waitable_handle = nullptr;
constexpr size_t kRecentWaitableRing = 256;
HANDLE g_recent_waitable_handles[kRecentWaitableRing]{};
size_t g_recent_waitable_idx = 0;

void track_waitable_handle(HANDLE h) noexcept {
    if (!h) return;
    AcquireSRWLockExclusive(&g_waitable_lock);
    g_recent_waitable_handles[g_recent_waitable_idx % kRecentWaitableRing] = h;
    ++g_recent_waitable_idx;
    ReleaseSRWLockExclusive(&g_waitable_lock);
}

bool is_tracked_waitable_handle(HANDLE h) noexcept {
    if (!h) return false;
    bool found = false;
    AcquireSRWLockShared(&g_waitable_lock);
    for (size_t i = 0; i < kRecentWaitableRing; ++i) {
        if (g_recent_waitable_handles[i] == h) {
            found = true;
            break;
        }
    }
    ReleaseSRWLockShared(&g_waitable_lock);
    return found;
}

// ---------- Game CLOCK Mid-Hook (read-only tick counter) & GiScaleLookup Hook ----------
SafetyHookMid g_clock_hook{};
std::atomic<bool> g_clock_hook_active{false};
SafetyHookInline g_gi_scale_hook{};
std::atomic<uint64_t> g_gi_scale_calls{0};
std::atomic<float> g_gi_last_in{0.0f};
std::atomic<float> g_gi_last_out{0.0f};

// Phase 3C/4A: SynergisticDispatcherTask PCM + CBN/CBT + SRT hooks
SafetyHookInline g_pcm_hook{};
SafetyHookInline g_cbu_hook{};
SafetyHookInline g_srt_hook{};
PsoLookupMemo g_pcm{};
CbvUploadDedup g_cbu{};
SrvTableReuse g_srt{};
std::atomic<bool> g_xray_running{false};

bool __fastcall DetourPsoCacheFindGfx(void* cache, uint8_t* key) noexcept {
    return g_pcm.find(cache, key, g_cfg.enable_pso_lookup_memo, [](void* c, uint8_t* k) {
        return g_pcm_hook.fastcall<bool>(c, k);
    });
}

void __fastcall DetourSynUploadCbvTable(uint8_t* c, int* root_idx, int stage,
                                        uint8_t* layout, uint64_t* fence_cache) noexcept {
    g_cbu.handle_upload(
        c, root_idx, stage, layout, fence_cache,
        g_cfg.enable_cbv_upload_dedup, g_cfg.enable_cbv_upload_dedup,
        [](uint8_t* cc, int* ri, int st, uint8_t* ly, uint64_t* fc) {
            g_cbu_hook.fastcall<void>(cc, ri, st, ly, fc);
        },
        [](uint64_t list_ptr, uint32_t root_param, uint64_t gpu_handle) {
            auto* cl = reinterpret_cast<ID3D12GraphicsCommandList*>(list_ptr);
            D3D12_GPU_DESCRIPTOR_HANDLE h{gpu_handle};
            cl->SetGraphicsRootDescriptorTable(root_param, h);
        });
}

void __fastcall DetourSynFlushSrvTables(uint8_t* c, uint8_t** layouts, uint64_t* fence_cache) noexcept {
    g_srt.handle_flush(
        c, layouts, fence_cache, g_cfg.enable_srv_table_reuse,
        [](uint8_t* cc, uint8_t** ly, uint64_t* fc) {
            g_srt_hook.fastcall<void>(cc, ly, fc);
        },
        [](uint64_t list_ptr, uint32_t root_param, uint64_t gpu_handle) {
            auto* cl = reinterpret_cast<ID3D12GraphicsCommandList*>(list_ptr);
            D3D12_GPU_DESCRIPTOR_HANDLE h{gpu_handle};
            cl->SetGraphicsRootDescriptorTable(root_param, h);
        });
}

void install_dispatcher_hooks() noexcept {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;

    if (g_cfg.enable_pso_lookup_memo) {
        if (pin::pso_find_v302.match(base) && g_pcm.init()) {
            auto res = safetyhook::InlineHook::create(
                reinterpret_cast<void*>(base + pin::pso_find_v302.rva), &DetourPsoCacheFindGfx);
            if (res) {
                g_pcm_hook = std::move(*res);
                logf("[PCM] PsoCacheFindGfx hooked @ 0x%llX (RVA=0x%llX, 4096-slot direct memo)",
                     static_cast<unsigned long long>(base + pin::pso_find_v302.rva),
                     static_cast<unsigned long long>(pin::pso_find_v302.rva));
            }
        } else {
            logf("[PCM] pin mismatch or alloc failed — skipped");
        }
    }

    if (g_cfg.enable_cbv_upload_dedup) {
        if (pin::cbv_upload_v302.match(base)) {
            auto res = safetyhook::InlineHook::create(
                reinterpret_cast<void*>(base + pin::cbv_upload_v302.rva), &DetourSynUploadCbvTable);
            if (res) {
                g_cbu_hook = std::move(*res);
                logf("[CBU] SynUploadCbvTable hooked @ 0x%llX (RVA=0x%llX, CBN+CBT active)",
                     static_cast<unsigned long long>(base + pin::cbv_upload_v302.rva),
                     static_cast<unsigned long long>(pin::cbv_upload_v302.rva));
            }
        } else {
            logf("[CBU] pin mismatch — skipped");
        }
    }

    if (g_cfg.enable_srv_table_reuse) {
        if (pin::srv_flush_v302.match(base)) {
            auto res = safetyhook::InlineHook::create(
                reinterpret_cast<void*>(base + pin::srv_flush_v302.rva), &DetourSynFlushSrvTables);
            if (res) {
                g_srt_hook = std::move(*res);
                logf("[SRT] SynFlushSrvTables hooked @ 0x%llX (RVA=0x%llX, SRV table reuse active)",
                     static_cast<unsigned long long>(base + pin::srv_flush_v302.rva),
                     static_cast<unsigned long long>(pin::srv_flush_v302.rva));
            }
        } else {
            logf("[SRT] pin mismatch — skipped");
        }
    }
}

float __fastcall DetourGiScaleLookup(int idx) noexcept {
    const float raw = g_gi_scale_hook.fastcall<float>(idx);
    float out = raw;
    if (g_cfg.gi_gather_scale >= 0.24f && g_cfg.gi_gather_scale < 0.999f && raw > 0.0f) {
        out = std::max(0.10f, raw * g_cfg.gi_gather_scale);
    }
    g_gi_scale_calls.fetch_add(1, std::memory_order_relaxed);
    g_gi_last_in.store(raw, std::memory_order_relaxed);
    g_gi_last_out.store(out, std::memory_order_relaxed);
    return out;
}

void apply_v302_byte_patches() noexcept {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;

    auto group_enabled = [](PatchGroup g) -> bool {
        switch (g) {
            case PatchGroup::AtomicLoad:    return g_cfg.fix_atomic_load_stalls;
            case PatchGroup::AtomicLoadExt: return g_cfg.fix_atomic_load_stalls_ext;
            case PatchGroup::WcUpload:      return g_cfg.fix_wc_upload_rmw;
            case PatchGroup::SpinPause:     return g_cfg.fix_spin_backoff;
            case PatchGroup::ShadowEsm:     return g_cfg.optimize_shadow_esm;
            case PatchGroup::Vec4Sse:       return g_cfg.patch_vec4_sse;
            case PatchGroup::MemcpyAvx2:    return g_cfg.patch_memcpy_avx2;
        }
        return false;
    };

    uint32_t applied[7]{};
    uint32_t mismatch[7]{};
    for (const auto& s : kV302BytePatches) {
        if (!group_enabled(s.group)) continue;
        const auto gi = static_cast<size_t>(s.group);
        auto* dst = reinterpret_cast<uint8_t*>(base + s.rva);
        if (std::memcmp(dst, s.orig, s.len) != 0) {
            ++mismatch[gi];
            logf("[PATCH] MISMATCH skipped %s @ RVA=0x%X", s.id, s.rva);
            continue;
        }
        DWORD old_prot = 0;
        if (!VirtualProtect(dst, s.len, PAGE_EXECUTE_READWRITE, &old_prot)) {
            ++mismatch[gi];
            continue;
        }
        std::memcpy(dst, s.repl, s.len);
        DWORD dummy = 0;
        VirtualProtect(dst, s.len, old_prot, &dummy);
        FlushInstructionCache(GetCurrentProcess(), dst, s.len);
        ++applied[gi];
    }

    logf("[PATCH] v3.0.2.0 BytePatches applied: Atomic=%u(sk=%u) AtomicExt=%u(sk=%u) WcUp=%u(sk=%u) Spin=%u(sk=%u) Esm=%u(sk=%u) Vec4Sse=%u(sk=%u) MemcpyAvx2=%u(sk=%u)",
         applied[0], mismatch[0], applied[1], mismatch[1], applied[2], mismatch[2],
         applied[3], mismatch[3], applied[4], mismatch[4], applied[5], mismatch[5],
         applied[6], mismatch[6]);
}

// Phase 4B: W6 Present-wait Sleep(0) storm killer @ 0x87E14 (3.4% of [App]Game in F9 X-Ray)
SafetyHookInline g_w6_wait_hook{};
std::atomic<uint64_t> g_w6_wait_calls{0};
std::atomic<uint64_t> g_w6_pause_exits{0};

void __fastcall DetourW6SpinWait(uint8_t* obj) noexcept {
    if (!obj) return;
    const volatile uint8_t* flag = obj + 0x7728u;
    if (*flag == 0u) return;
    g_w6_wait_calls.fetch_add(1, std::memory_order_relaxed);
    // Stage 1: short _mm_pause() backoff (sub-microsecond latency, zero kernel syscall)
    for (int i = 0; i < 64; ++i) {
        _mm_pause();
        _mm_pause();
        _mm_pause();
        _mm_pause();
        if (*flag == 0u) {
            g_w6_pause_exits.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    // Stage 2: yield quantum cleanly via SwitchToThread() + pause backoff without ZwDelayExecution storm
    while (*flag != 0u) {
        if (!SwitchToThread()) {
            for (int j = 0; j < 32; ++j) _mm_pause();
        }
    }
}

void install_w6_spin_hook() noexcept {
    if (!g_cfg.optimize_w6_spin_wait) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    if (!pin::w6_wait_v302.match(base)) {
        logf("[W6] v3.0.2.0 W6SpinWait pin mismatch @ RVA=0x%llX — skipped",
             static_cast<unsigned long long>(pin::w6_wait_v302.rva));
        return;
    }
    auto res = safetyhook::InlineHook::create(reinterpret_cast<void*>(base + pin::w6_wait_v302.rva),
                                              &DetourW6SpinWait);
    if (res) {
        g_w6_wait_hook = std::move(*res);
        logf("[W6] Present-wait Sleep(0) storm replaced @ 0x%llX (RVA=0x%llX)",
             static_cast<unsigned long long>(base + pin::w6_wait_v302.rva),
             static_cast<unsigned long long>(pin::w6_wait_v302.rva));
    } else {
        logf("[W6] InlineHook create failed");
    }
}

// Phase 4C: RPA RenderParamsAssign @ 0x283AB0 (replaces 29,594B / 4,862-insn scalar dword copy
// with 100% bit-exact AVX2 memcpy spans + exact sub-calls 0x283930 and 0x2839FC x2).
using FnRpaSub = void*(__fastcall*)(void* dst, const void* src);
SafetyHookInline g_rpa_hook{};
FnRpaSub g_rpa_sub_1 = nullptr; // RVA 0x283930
FnRpaSub g_rpa_sub_2 = nullptr; // RVA 0x2839FC
uint64_t g_rpa_calls = 0;       // plain counter (called only on [App]Game main thread)

void* __fastcall DetourRenderParamsAssign(void* dst_v, const void* src_v) noexcept {
    if (!dst_v || !src_v || dst_v == src_v) return dst_v;
    ++g_rpa_calls;
    auto* d = static_cast<uint8_t*>(dst_v);
    const auto* s = static_cast<const uint8_t*>(src_v);
    g_rpa_sub_1(d, s);
    std::memcpy(d + 0x0170u, s + 0x0170u, 0x01E4u);
    std::memcpy(d + 0x0360u, s + 0x0360u, 0x0B44u);
    std::memcpy(d + 0x0EB0u, s + 0x0EB0u, 0x0056u);
    std::memcpy(d + 0x0F08u, s + 0x0F08u, 0x0FEDu);
    std::memcpy(d + 0x1EF8u, s + 0x1EF8u, 0x0016u);
    std::memcpy(d + 0x1F10u, s + 0x1F10u, 0x0095u);
    std::memcpy(d + 0x1FA8u, s + 0x1FA8u, 0x0356u);
    std::memcpy(d + 0x2300u, s + 0x2300u, 0x0035u);
    std::memcpy(d + 0x2338u, s + 0x2338u, 0x0005u);
    std::memcpy(d + 0x2340u, s + 0x2340u, 0x0005u);
    std::memcpy(d + 0x2348u, s + 0x2348u, 0x000Au);
    std::memcpy(d + 0x2354u, s + 0x2354u, 0x0009u);
    std::memcpy(d + 0x2360u, s + 0x2360u, 0x0026u);
    std::memcpy(d + 0x2388u, s + 0x2388u, 0x0011u);
    std::memcpy(d + 0x239Cu, s + 0x239Cu, 0x004Du);
    std::memcpy(d + 0x23ECu, s + 0x23ECu, 0x0011u);
    std::memcpy(d + 0x2400u, s + 0x2400u, 0x09D8u);
    g_rpa_sub_2(d + 0x2DE0u, s + 0x2DE0u);
    g_rpa_sub_2(d + 0x3570u, s + 0x3570u);
    std::memcpy(d + 0x3D00u, s + 0x3D00u, 0x0038u);
    return dst_v;
}

void install_rpa_hook() noexcept {
    if (!g_cfg.optimize_render_params_assign) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    if (!pin::rpa_assign_v302.match(base)) {
        logf("[RPA] v3.0.2.0 RenderParamsAssign pin mismatch @ RVA=0x%llX — skipped",
             static_cast<unsigned long long>(pin::rpa_assign_v302.rva));
        return;
    }
    g_rpa_sub_1 = reinterpret_cast<FnRpaSub>(base + 0x283930u);
    g_rpa_sub_2 = reinterpret_cast<FnRpaSub>(base + 0x2839FCu);
    auto res = safetyhook::InlineHook::create(reinterpret_cast<void*>(base + pin::rpa_assign_v302.rva),
                                              &DetourRenderParamsAssign);
    if (res) {
        g_rpa_hook = std::move(*res);
        logf("[RPA] RenderParamsAssign (29.6KB scalar -> AVX2 memcpy) hooked @ 0x%llX (RVA=0x%llX)",
             static_cast<unsigned long long>(base + pin::rpa_assign_v302.rva),
             static_cast<unsigned long long>(pin::rpa_assign_v302.rva));
    } else {
        logf("[RPA] InlineHook create failed");
    }
}

// Phase 4D: CPU Deep-Dive Finale — OBB->AABB SSE2 (0x487E0) + Draw-List Gallop (0x1004C1 -> 0x101E27)
SafetyHookInline g_aabb_hook{};
SafetyHookMid g_gallop_hook{};
uintptr_t g_gallop_dest = 0;

void __fastcall DetourObbToAabb(const uint8_t* obb, uint8_t* out) noexcept {
    if (!obb || !out) return;
    obb_to_aabb_sse(obb, out);
}

void on_drawlist_gallop(SafetyHookContext& ctx) noexcept {
    const auto* arr = reinterpret_cast<const uint8_t* const* const*>(ctx.r11);
    const auto* cur = reinterpret_cast<const uint8_t*>(ctx.r14);
    const uint32_t start = static_cast<uint32_t>(ctx.r8);
    const uint32_t end = static_cast<uint32_t>(ctx.r13);
    uint64_t key = 0;
    std::memcpy(&key, cur + 0x18u, sizeof(key));
    ctx.rdx = static_cast<uint64_t>(drawlist_gallop_run_len(arr, start, end, key));
    ctx.rbx = key;
    ctx.rip = g_gallop_dest;
}

void install_cpu_math_hooks() noexcept {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;

    if (g_cfg.optimize_obb_to_aabb) {
        float c_pos1 = 0.0f, c_neg1 = 0.0f;
        std::memcpy(&c_pos1, reinterpret_cast<const void*>(base + 0x3EF617Cu), 4);
        std::memcpy(&c_neg1, reinterpret_cast<const void*>(base + 0x3EF6178u), 4);
        if (!pin::aabb_obb_v302.match(base) || c_pos1 != 1.0f || c_neg1 != -1.0f) {
            logf("[AABB] v3.0.2.0 pin/const mismatch (pos=%.1f neg=%.1f) — skipped",
                 static_cast<double>(c_pos1), static_cast<double>(c_neg1));
        } else {
            auto res = safetyhook::InlineHook::create(reinterpret_cast<void*>(base + pin::aabb_obb_v302.rva),
                                                      &DetourObbToAabb);
            if (res) {
                g_aabb_hook = std::move(*res);
                logf("[AABB] ObbToAabb (1403B/36-call -> 12-insn SSE2) hooked @ 0x%llX (RVA=0x%llX)",
                     static_cast<unsigned long long>(base + pin::aabb_obb_v302.rva),
                     static_cast<unsigned long long>(pin::aabb_obb_v302.rva));
            } else {
                logf("[AABB] InlineHook create failed");
            }
        }
    }

    if (g_cfg.optimize_draw_list_gallop) {
        if (!pin::draw_gallop_v302.match(base)) {
            logf("[GALLOP] v3.0.2.0 DrawList pin mismatch @ RVA=0x%llX — skipped",
                 static_cast<unsigned long long>(pin::draw_gallop_v302.rva));
        } else {
            g_gallop_dest = base + 0x101E27u;
            auto res = safetyhook::MidHook::create(reinterpret_cast<void*>(base + pin::draw_gallop_v302.rva),
                                                   &on_drawlist_gallop);
            if (res) {
                g_gallop_hook = std::move(*res);
                logf("[GALLOP] Draw-list galloping search hooked @ 0x%llX -> 0x%llX",
                     static_cast<unsigned long long>(base + pin::draw_gallop_v302.rva),
                     static_cast<unsigned long long>(g_gallop_dest));
            } else {
                logf("[GALLOP] MidHook create failed");
            }
        }
    }
}

// Phase 5: Native-Res GPU RenderConfig (RCO1 @ 0x6406FE) + RLR Half-Size SSR Hook
SafetyHookMid g_rco_hook{};
GpuRenderOpt g_gpu_opt{};

void on_rco_apply(SafetyHookContext& ctx) noexcept {
    // At 0x6406FE (`call qword ptr [rax + 0x4b8]`), rcx == rsi == RenderConfig* S (verified in 0x2C98EC).
    auto* S = reinterpret_cast<uint8_t*>(ctx.rcx);
    if (!S) return;
    if (g_gpu_opt.apply(S, g_cfg.gpu)) {
        const auto& sn = g_gpu_opt.snapshot();
        logf("[GPU_RCO] Live baseline -> written: Cloud=%d/%d->%d/%d Shf=%d->%d Fog=%dx%d->%dx%d SSR_Steps=%d->%d SSR_Half=%u->%u SSAO=%dx%d->%dx%d Renew=%.2f/%.2f->%s",
             sn.base_cloud_max, sn.base_cloud_min, sn.out_cloud_max, sn.out_cloud_min,
             sn.base_shf, sn.out_shf,
             sn.base_fog_x, sn.base_fog_z, sn.out_fog_x, sn.out_fog_z,
             sn.base_ssr_steps, sn.out_ssr_steps,
             sn.base_ssr_half, sn.out_ssr_half,
             sn.base_ssao_rays, sn.base_ssao_steps, sn.out_ssao_rays, sn.out_ssao_steps,
             static_cast<double>(sn.base_rn_noise), static_cast<double>(sn.base_rn_hp),
             g_cfg.gpu.skip_renew_filter ? "OFF" : "vanilla");
    }
}

void install_gpu_render_hooks() noexcept {
    if (!g_cfg.gpu.enabled) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    if (!pin::rco_apply_v302.match(base)) {
        logf("[GPU_RCO] v3.0.2.0 RCO1 pin mismatch @ RVA=0x%llX — skipped",
             static_cast<unsigned long long>(pin::rco_apply_v302.rva));
        return;
    }
    if (g_cfg.gpu.ssr_half_res) {
        if (pin::ssr_quality_v302.match(base)) {
            g_gpu_opt.set_ssr_resolver(
                reinterpret_cast<void* const*>(base + GpuRenderOpt::kSsrGlobalRva),
                reinterpret_cast<GpuRenderOpt::SsrLookupFn>(base + GpuRenderOpt::kSsrLookupRva));
            logf("[GPU_RCO] RLR Half-Res SSR resolver pinned (global=0x%llX lookup=0x%llX)",
                 static_cast<unsigned long long>(base + GpuRenderOpt::kSsrGlobalRva),
                 static_cast<unsigned long long>(base + GpuRenderOpt::kSsrLookupRva));
        } else {
            logf("[GPU_RCO] SSR pin mismatch @ RVA=0x%llX — SSR half-res disabled",
                 static_cast<unsigned long long>(pin::ssr_quality_v302.rva));
        }
    }
    auto res = safetyhook::MidHook::create(reinterpret_cast<void*>(base + pin::rco_apply_v302.rva), &on_rco_apply);
    if (res) {
        g_rco_hook = std::move(*res);
        logf("[GPU_RCO] RenderConfig hooked @ 0x%llX (Cloud=%d/%d Shf=%d Fog=%.2fx SsrHalf=%d SsrSteps=%.2fx RenewSkip=%d)",
             static_cast<unsigned long long>(base + pin::rco_apply_v302.rva),
             g_cfg.gpu.cloud_max_steps, g_cfg.gpu.cloud_min_steps,
             g_cfg.gpu.shadow_filter_taps, static_cast<double>(g_cfg.gpu.fog_grid_scale),
             g_cfg.gpu.ssr_half_res ? 1 : 0, static_cast<double>(g_cfg.gpu.ssr_steps_scale),
             g_cfg.gpu.skip_renew_filter ? 1 : 0);
    } else {
        logf("[GPU_RCO] MidHook create failed");
    }
}

void install_gi_scale_hook() noexcept {
    if (g_cfg.gi_gather_scale >= 0.999f) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    if (!pin::gi_scale_v302.match(base)) {
        logf("[XGI] v3.0.2.0 GiScaleLookup pin mismatch @ RVA=0x%llX — skipped",
             static_cast<unsigned long long>(pin::gi_scale_v302.rva));
        return;
    }
    auto res = safetyhook::InlineHook::create(reinterpret_cast<void*>(base + pin::gi_scale_v302.rva),
                                              &DetourGiScaleLookup);
    if (res) {
        g_gi_scale_hook = std::move(*res);
        logf("[XGI] GiScaleLookup hooked @ 0x%llX (RVA=0x%llX) -> scale=%.2fx",
             static_cast<unsigned long long>(base + pin::gi_scale_v302.rva),
             static_cast<unsigned long long>(pin::gi_scale_v302.rva),
             static_cast<double>(g_cfg.gi_gather_scale));
    } else {
        logf("[XGI] GiScaleLookup InlineHook failed");
    }
}

// Phase 3D: Native v3.0.2.0 Adaptive Real-Time Pacing (P1 @ 0x63BE8A + P2 @ 0x5AA4B3)
SafetyHookMid g_p1_hook{};
SafetyHookMid g_p2_hook{};
uintptr_t g_exe_base = 0;
SRWLOCK g_pacing_lock = SRWLOCK_INIT;
PacingState g_p1_state{};
PacingState g_p2_state{};
std::atomic<bool> g_pacing_online_suspended{false};
std::atomic<float> g_p1_last_r{1.0f};
std::atomic<float> g_p2_last_r{1.0f};

void on_p1_clock_step(SafetyHookContext& ctx) noexcept {
    if (!g_cfg.enable_adaptive_pacing || !ctx.rdi) return;
    const auto clk = static_cast<uintptr_t>(ctx.rdi);
    const bool online = is_online_session_v302(g_exe_base);
    g_pacing_online_suspended.store(online, std::memory_order_relaxed);
    uint8_t pause_a = 0, pause_b = 0;
    int32_t fps_cap = 0;
    std::memcpy(&pause_a, reinterpret_cast<const void*>(clk + 0x594u), 1);
    std::memcpy(&pause_b, reinterpret_cast<const void*>(clk + 0x593u), 1);
    std::memcpy(&fps_cap, reinterpret_cast<const void*>(clk + 0x620u), 4);

    const bool active = (!online && !pause_a && !pause_b);
    AcquireSRWLockExclusive(&g_pacing_lock);
    const float r = g_p1_state.update(qpc_now(), g_qpc_freq.QuadPart, fps_cap, active);
    ReleaseSRWLockExclusive(&g_pacing_lock);
    g_p1_last_r.store(r, std::memory_order_relaxed);
    if (active) {
        ctx.xmm2.f32[0] *= r;
    }
}

void on_p2_main_step(SafetyHookContext& ctx) noexcept {
    if (!g_cfg.enable_adaptive_pacing || !ctx.rbx) return;
    const auto s_ptr = static_cast<uintptr_t>(ctx.rbx);
    const bool online = is_online_session_v302(g_exe_base);
    int32_t fps_cap = 0;
    std::memcpy(&fps_cap, reinterpret_cast<const void*>(s_ptr + 0x10u), 4);

    const bool active = !online;
    AcquireSRWLockExclusive(&g_pacing_lock);
    const float r = g_p2_state.update(qpc_now(), g_qpc_freq.QuadPart, fps_cap, active);
    ReleaseSRWLockExclusive(&g_pacing_lock);
    g_p2_last_r.store(r, std::memory_order_relaxed);
    if (active) {
        ctx.xmm7.f32[0] *= r;
    }
}

void install_adaptive_pacing_hooks() noexcept {
    if (!g_cfg.enable_adaptive_pacing) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    g_exe_base = base;
    if (!base) return;
    if (!pin::p1_step_v302.match(base) || !pin::p2_step_v302.match(base) || !pin::online_v302.match(base)) {
        logf("[PACING] v3.0.2.0 P1/P2/ONLINE pin mismatch — skipped");
        return;
    }
    auto h1 = safetyhook::MidHook::create(reinterpret_cast<void*>(base + pin::p1_step_v302.rva), &on_p1_clock_step);
    auto h2 = safetyhook::MidHook::create(reinterpret_cast<void*>(base + pin::p2_step_v302.rva), &on_p2_main_step);
    if (h1 && h2) {
        g_p1_hook = std::move(*h1);
        g_p2_hook = std::move(*h2);
        logf("[PACING] Adaptive Real-Time Pacing hooked: P1=0x%llX P2=0x%llX (ONLINE auto-disable verified)",
             static_cast<unsigned long long>(base + pin::p1_step_v302.rva),
             static_cast<unsigned long long>(base + pin::p2_step_v302.rva));
    } else {
        logf("[PACING] MidHook install failed — disabled");
    }
}

void on_game_clock_tick(SafetyHookContext&) noexcept {
    g_frame_clock_ticks.fetch_add(1, std::memory_order_relaxed);
    maybe_pin_current_thread_to_pcores("MainClock", g_pinned_main_tid);
}

// ---------- COM Hook Types & Instances ----------
using FnCreateSwapChain = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using FnCreateSwapChainForHwnd = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
                                                             const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using FnPresent = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using FnPresent1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using FnResizeBuffers = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using FnResizeBuffers1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
using FnGetWaitableObj = HANDLE(STDMETHODCALLTYPE*)(IDXGISwapChain2*);

using FnCreateGfxPso = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using FnCreateCmpPso = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
using FnCreatePsoLib = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device1*, const void*, SIZE_T, REFIID, void**);
using FnCreateStreamPso = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);
using FnCreateCmdQueue = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**);
using FnCreateCmdList = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);

using FnExecCmdLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using FnQueueSignal = HRESULT(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, ID3D12Fence*, UINT64);
using FnQueueWait = HRESULT(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, ID3D12Fence*, UINT64);

using FnClClose = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using FnClReset = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using FnClClearState = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using FnClDrawInst = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using FnClDrawIdxInst = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using FnClDispatch = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using FnClCopyBuf = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT64);
using FnClCopyTex = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT, const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*);
using FnClCopyRes = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*);
using FnClCopyTiles = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Resource*, UINT64, D3D12_TILE_COPY_FLAGS);
using FnClResolveSub = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, UINT, ID3D12Resource*, UINT, DXGI_FORMAT);
using FnClIaSetTopo = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_PRIMITIVE_TOPOLOGY);
using FnClRsSetVp = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_VIEWPORT*);
using FnClRsSetSc = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RECT*);
using FnClOmSetBlend = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const FLOAT[4]);
using FnClOmSetStencil = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT);
using FnClSetPso = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using FnClBarrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);
using FnClExecBundle = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12GraphicsCommandList*);
using FnClSetHeaps = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, ID3D12DescriptorHeap* const*);
using FnClSetCmpRs = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*);
using FnClSetGfxRs = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*);
using FnClIaSetIbv = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_INDEX_BUFFER_VIEW*);
using FnClOmSetRt = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
using FnClClearDsv = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*);
using FnClClearRtv = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, const FLOAT[4], UINT, const D3D12_RECT*);
using FnClClearUavU = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const UINT[4], UINT, const D3D12_RECT*);
using FnClClearUavF = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const FLOAT[4], UINT, const D3D12_RECT*);
using FnClDiscard = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, const D3D12_DISCARD_REGION*);
using FnClBeginQuery = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT);
using FnClEndQuery = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT);
using FnClResolveQuery = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT, UINT, ID3D12Resource*, UINT64);
using FnClExecInd = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);
using FnClExecMetaCmd = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList4*, ID3D12MetaCommand*, const void*, SIZE_T);

VtableSlotHook<FnCreateSwapChain> g_hk_create_sc{};
VtableSlotHook<FnCreateSwapChainForHwnd> g_hk_create_sc_hwnd{};
VtableSlotHook<FnPresent> g_hk_present{};
VtableSlotHook<FnPresent1> g_hk_present1{};
VtableSlotHook<FnResizeBuffers> g_hk_resize{};
VtableSlotHook<FnResizeBuffers1> g_hk_resize1{};
VtableSlotHook<FnGetWaitableObj> g_hk_get_waitable{};

VtableSlotHook<FnCreateGfxPso> g_hk_create_gfx_pso{};
VtableSlotHook<FnCreateCmpPso> g_hk_create_cmp_pso{};
VtableSlotHook<FnCreatePsoLib> g_hk_create_pso_lib{};
VtableSlotHook<FnCreateStreamPso> g_hk_create_stream_pso{};
VtableSlotHook<FnCreateCmdQueue> g_hk_create_cmd_queue{};
VtableSlotHook<FnCreateCmdList> g_hk_create_cmd_list{};

VtableSlotHook<FnExecCmdLists> g_hk_exec_cmd_lists{};
VtableSlotHook<FnQueueSignal> g_hk_queue_signal{};
VtableSlotHook<FnQueueWait> g_hk_queue_wait{};

VtableSlotHook<FnClClose> g_hk_cl_close{};
VtableSlotHook<FnClReset> g_hk_cl_reset{};
VtableSlotHook<FnClClearState> g_hk_cl_clear_state{};
VtableSlotHook<FnClDrawInst> g_hk_cl_draw{};
VtableSlotHook<FnClDrawIdxInst> g_hk_cl_draw_idx{};
VtableSlotHook<FnClDispatch> g_hk_cl_dispatch{};
VtableSlotHook<FnClCopyBuf> g_hk_cl_copy_buf{};
VtableSlotHook<FnClCopyTex> g_hk_cl_copy_tex{};
VtableSlotHook<FnClCopyRes> g_hk_cl_copy_res{};
VtableSlotHook<FnClCopyTiles> g_hk_cl_copy_tiles{};
VtableSlotHook<FnClResolveSub> g_hk_cl_resolve_sub{};
VtableSlotHook<FnClIaSetTopo> g_hk_cl_ia_topo{};
VtableSlotHook<FnClRsSetVp> g_hk_cl_rs_vp{};
VtableSlotHook<FnClRsSetSc> g_hk_cl_rs_sc{};
VtableSlotHook<FnClOmSetBlend> g_hk_cl_om_blend{};
VtableSlotHook<FnClOmSetStencil> g_hk_cl_om_stencil{};
VtableSlotHook<FnClSetPso> g_hk_cl_set_pso{};
VtableSlotHook<FnClBarrier> g_hk_cl_barrier{};
VtableSlotHook<FnClExecBundle> g_hk_cl_exec_bundle{};
VtableSlotHook<FnClSetHeaps> g_hk_cl_set_heaps{};
VtableSlotHook<FnClSetCmpRs> g_hk_cl_set_cmp_rs{};
VtableSlotHook<FnClSetGfxRs> g_hk_cl_set_gfx_rs{};
VtableSlotHook<FnClIaSetIbv> g_hk_cl_ia_ibv{};
VtableSlotHook<FnClOmSetRt> g_hk_cl_om_rt{};
VtableSlotHook<FnClClearDsv> g_hk_cl_clear_dsv{};
VtableSlotHook<FnClClearRtv> g_hk_cl_clear_rtv{};
VtableSlotHook<FnClClearUavU> g_hk_cl_clear_uav_u{};
VtableSlotHook<FnClClearUavF> g_hk_cl_clear_uav_f{};
VtableSlotHook<FnClDiscard> g_hk_cl_discard{};
VtableSlotHook<FnClBeginQuery> g_hk_cl_begin_q{};
VtableSlotHook<FnClEndQuery> g_hk_cl_end_q{};
VtableSlotHook<FnClResolveQuery> g_hk_cl_resolve_q{};
VtableSlotHook<FnClExecInd> g_hk_cl_exec_ind{};
VtableSlotHook<FnClExecMetaCmd> g_hk_cl_exec_meta{};

GpuXRay g_gpu_xray{};
GpuTimestampProfiler g_gpu_ts{};
Dx12GpuOpt g_dx12_opt{};
SRWLOCK g_qtype_lock = SRWLOCK_INIT;
std::unordered_map<ID3D12CommandQueue*, D3D12_COMMAND_LIST_TYPE> g_queue_types;

inline void flush_dx12_barriers(ID3D12GraphicsCommandList* cl) noexcept {
    if (!g_cfg.enable_dx12_barrier_batching) return;
    g_dx12_opt.flush(cl, [](ID3D12GraphicsCommandList* c, UINT n, const D3D12_RESOURCE_BARRIER* b) {
        g_hk_cl_barrier.resolve_original(c)(c, n, b);
    });
}

inline void ts_record_work(ID3D12GraphicsCommandList* cl, uint8_t kind, uint64_t units) noexcept {
    if (!g_gpu_ts.is_recording()) [[likely]] return;
    g_gpu_ts.on_work(
        cl, kind, units, g_dx12_opt.current_pso(cl),
        [](ID3D12GraphicsCommandList* c, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT idx) {
            g_hk_cl_end_q.resolve_original(c)(c, h, t, idx);
        });
}

D3D12_COMMAND_LIST_TYPE lookup_queue_type(ID3D12CommandQueue* q) noexcept {
    D3D12_COMMAND_LIST_TYPE t = D3D12_COMMAND_LIST_TYPE_DIRECT;
    AcquireSRWLockShared(&g_qtype_lock);
    if (auto it = g_queue_types.find(q); it != g_queue_types.end()) t = it->second;
    ReleaseSRWLockShared(&g_qtype_lock);
    return t;
}

void STDMETHODCALLTYPE DetourExecCmdLists(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_execute_lists(lookup_queue_type(q), n);
    g_hk_exec_cmd_lists.resolve_original(q)(q, n, lists);
}
HRESULT STDMETHODCALLTYPE DetourQueueSignal(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_queue_signal();
    return g_hk_queue_signal.resolve_original(q)(q, f, v);
}
HRESULT STDMETHODCALLTYPE DetourQueueWait(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_queue_wait();
    return g_hk_queue_wait.resolve_original(q)(q, f, v);
}
HRESULT STDMETHODCALLTYPE DetourClClose(ID3D12GraphicsCommandList* cl) {
    flush_dx12_barriers(cl);
    if (g_gpu_ts.is_active()) [[unlikely]] {
        g_gpu_ts.on_close(
            cl,
            [](ID3D12GraphicsCommandList* c, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT idx) {
                g_hk_cl_end_q.resolve_original(c)(c, h, t, idx);
            },
            [](ID3D12GraphicsCommandList* c, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT s, UINT n,
               ID3D12Resource* dst, UINT64 off) {
                g_hk_cl_resolve_q.resolve_original(c)(c, h, t, s, n, dst, off);
            });
    }
    return g_hk_cl_close.resolve_original(cl)(cl);
}
HRESULT STDMETHODCALLTYPE DetourClReset(ID3D12GraphicsCommandList* cl, ID3D12CommandAllocator* a, ID3D12PipelineState* pso) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_reset(cl, pso);
    const HRESULT hr = g_hk_cl_reset.resolve_original(cl)(cl, a, pso);
    if (SUCCEEDED(hr)) {
        if (g_cfg.enable_dx12_barrier_batching || g_cfg.enable_dx12_pso_dedup || g_cfg.enable_dx12_state_dedup) {
            g_dx12_opt.on_reset_or_clear(cl, pso);
        }
        if (g_gpu_ts.is_recording()) [[unlikely]] g_gpu_ts.on_set_pso(cl, pso);
    }
    return hr;
}
void STDMETHODCALLTYPE DetourClClearState(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    flush_dx12_barriers(cl);
    g_hk_cl_clear_state.resolve_original(cl)(cl, pso);
    if (g_cfg.enable_dx12_pso_dedup || g_cfg.enable_dx12_barrier_batching || g_cfg.enable_dx12_state_dedup) {
        g_dx12_opt.on_reset_or_clear(cl, pso);
    }
    if (g_gpu_ts.is_recording()) [[unlikely]] g_gpu_ts.on_set_pso(cl, pso);
}
void STDMETHODCALLTYPE DetourClDrawInst(ID3D12GraphicsCommandList* cl, UINT vc, UINT ic, UINT sv, UINT si) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_draw(cl, vc, ic);
    if (g_cfg.enable_dx12_pso_dedup && (vc == 0u || ic == 0u)) {
        g_dx12_opt.record_zero_work_skip(cl);
        return;
    }
    flush_dx12_barriers(cl);
    ts_record_work(cl, 0u, static_cast<uint64_t>(vc) * static_cast<uint64_t>(ic));
    g_hk_cl_draw.resolve_original(cl)(cl, vc, ic, sv, si);
}
void STDMETHODCALLTYPE DetourClDrawIdxInst(ID3D12GraphicsCommandList* cl, UINT idxc, UINT ic, UINT si, INT bv, UINT sinst) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_draw_indexed(cl, idxc, ic);
    if (g_cfg.enable_dx12_pso_dedup && (idxc == 0u || ic == 0u)) {
        g_dx12_opt.record_zero_work_skip(cl);
        return;
    }
    flush_dx12_barriers(cl);
    ts_record_work(cl, 0u, static_cast<uint64_t>(idxc) * static_cast<uint64_t>(ic));
    g_hk_cl_draw_idx.resolve_original(cl)(cl, idxc, ic, si, bv, sinst);
}
void STDMETHODCALLTYPE DetourClDispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_dispatch(cl, x, y, z);
    if (g_cfg.enable_dx12_pso_dedup && (x == 0u || y == 0u || z == 0u)) {
        g_dx12_opt.record_zero_work_skip(cl);
        return;
    }
    flush_dx12_barriers(cl);
    ts_record_work(cl, 1u, static_cast<uint64_t>(x) * static_cast<uint64_t>(y) * static_cast<uint64_t>(z));
    g_hk_cl_dispatch.resolve_original(cl)(cl, x, y, z);
}
void STDMETHODCALLTYPE DetourClCopyBuf(ID3D12GraphicsCommandList* cl, ID3D12Resource* d, UINT64 doff, ID3D12Resource* s, UINT64 soff, UINT64 n) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_copy(cl, 0);
    if (g_cfg.enable_dx12_pso_dedup && n == 0u) {
        g_dx12_opt.record_zero_work_skip(cl);
        return;
    }
    flush_dx12_barriers(cl);
    ts_record_work(cl, 3u, n);
    g_hk_cl_copy_buf.resolve_original(cl)(cl, d, doff, s, soff, n);
}
void STDMETHODCALLTYPE DetourClCopyTex(ID3D12GraphicsCommandList* cl, const D3D12_TEXTURE_COPY_LOCATION* d, UINT dx, UINT dy, UINT dz, const D3D12_TEXTURE_COPY_LOCATION* s, const D3D12_BOX* box) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_copy(cl, 1);
    flush_dx12_barriers(cl);
    ts_record_work(cl, 4u, 1u);
    g_hk_cl_copy_tex.resolve_original(cl)(cl, d, dx, dy, dz, s, box);
}
void STDMETHODCALLTYPE DetourClCopyRes(ID3D12GraphicsCommandList* cl, ID3D12Resource* d, ID3D12Resource* s) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_copy(cl, 2);
    flush_dx12_barriers(cl);
    ts_record_work(cl, 4u, 1u);
    g_hk_cl_copy_res.resolve_original(cl)(cl, d, s);
}
void STDMETHODCALLTYPE DetourClCopyTiles(ID3D12GraphicsCommandList* cl, ID3D12Resource* tr, const D3D12_TILED_RESOURCE_COORDINATE* c, const D3D12_TILE_REGION_SIZE* sz, ID3D12Resource* b, UINT64 off, D3D12_TILE_COPY_FLAGS fl) {
    flush_dx12_barriers(cl);
    ts_record_work(cl, 4u, 1u);
    g_hk_cl_copy_tiles.resolve_original(cl)(cl, tr, c, sz, b, off, fl);
}
void STDMETHODCALLTYPE DetourClResolveSub(ID3D12GraphicsCommandList* cl, ID3D12Resource* d, UINT ds, ID3D12Resource* s, UINT ss, DXGI_FORMAT fmt) {
    flush_dx12_barriers(cl);
    ts_record_work(cl, 4u, 1u);
    g_hk_cl_resolve_sub.resolve_original(cl)(cl, d, ds, s, ss, fmt);
}
void STDMETHODCALLTYPE DetourClIaSetTopo(ID3D12GraphicsCommandList* cl, D3D12_PRIMITIVE_TOPOLOGY topo) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_topo(cl, topo)) return;
    g_hk_cl_ia_topo.resolve_original(cl)(cl, topo);
}
void STDMETHODCALLTYPE DetourClRsSetVp(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_VIEWPORT* vps) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_viewports(cl, n, vps)) return;
    g_hk_cl_rs_vp.resolve_original(cl)(cl, n, vps);
}
void STDMETHODCALLTYPE DetourClRsSetSc(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RECT* scs) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_scissors(cl, n, scs)) return;
    g_hk_cl_rs_sc.resolve_original(cl)(cl, n, scs);
}
void STDMETHODCALLTYPE DetourClOmSetBlend(ID3D12GraphicsCommandList* cl, const FLOAT factor[4]) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_blend(cl, factor)) return;
    g_hk_cl_om_blend.resolve_original(cl)(cl, factor);
}
void STDMETHODCALLTYPE DetourClOmSetStencil(ID3D12GraphicsCommandList* cl, UINT ref) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_stencil(cl, ref)) return;
    g_hk_cl_om_stencil.resolve_original(cl)(cl, ref);
}
void STDMETHODCALLTYPE DetourClSetPso(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_set_pso(cl, pso);
    if (g_gpu_ts.is_recording()) [[unlikely]] g_gpu_ts.on_set_pso(cl, pso);
    if (g_cfg.enable_dx12_pso_dedup && g_dx12_opt.should_skip_set_pso(cl, pso)) {
        return;
    }
    g_hk_cl_set_pso.resolve_original(cl)(cl, pso);
}
void STDMETHODCALLTYPE DetourClBarrier(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RESOURCE_BARRIER* b) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_barrier(cl, n, b);
    if (g_gpu_ts.is_recording()) [[unlikely]] g_gpu_ts.on_barrier(cl, n);
    if (g_cfg.enable_dx12_barrier_batching) {
        g_dx12_opt.queue_barriers(cl, n, b, [](ID3D12GraphicsCommandList* c, UINT cnt, const D3D12_RESOURCE_BARRIER* arr) {
            g_hk_cl_barrier.resolve_original(c)(c, cnt, arr);
        });
        return;
    }
    g_hk_cl_barrier.resolve_original(cl)(cl, n, b);
}
void STDMETHODCALLTYPE DetourClExecBundle(ID3D12GraphicsCommandList* cl, ID3D12GraphicsCommandList* bundle) {
    flush_dx12_barriers(cl);
    g_hk_cl_exec_bundle.resolve_original(cl)(cl, bundle);
    if (g_cfg.enable_dx12_pso_dedup || g_cfg.enable_dx12_state_dedup) g_dx12_opt.on_external_state_change(cl);
}
void STDMETHODCALLTYPE DetourClSetHeaps(ID3D12GraphicsCommandList* cl, UINT n, ID3D12DescriptorHeap* const* h) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_set_heaps(cl, n, h);
    g_hk_cl_set_heaps.resolve_original(cl)(cl, n, h);
}
void STDMETHODCALLTYPE DetourClSetCmpRs(ID3D12GraphicsCommandList* cl, ID3D12RootSignature* rs) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_cmp_rs(cl, rs)) return;
    g_hk_cl_set_cmp_rs.resolve_original(cl)(cl, rs);
}
void STDMETHODCALLTYPE DetourClSetGfxRs(ID3D12GraphicsCommandList* cl, ID3D12RootSignature* rs) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_gfx_rs(cl, rs)) return;
    g_hk_cl_set_gfx_rs.resolve_original(cl)(cl, rs);
}
void STDMETHODCALLTYPE DetourClIaSetIbv(ID3D12GraphicsCommandList* cl, const D3D12_INDEX_BUFFER_VIEW* view) {
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_ibv(cl, view)) return;
    g_hk_cl_ia_ibv.resolve_original(cl)(cl, view);
}
void STDMETHODCALLTYPE DetourClOmSetRt(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rts, BOOL single, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_om_set_rt(cl);
    if (g_cfg.enable_dx12_state_dedup && g_dx12_opt.should_skip_set_rt(cl, n, rts, single, dsv)) return;
    flush_dx12_barriers(cl);
    g_hk_cl_om_rt.resolve_original(cl)(cl, n, rts, single, dsv);
}
void STDMETHODCALLTYPE DetourClClearDsv(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE dsv, D3D12_CLEAR_FLAGS fl, FLOAT d, UINT8 st, UINT nr, const D3D12_RECT* r) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_clear_dsv(cl);
    flush_dx12_barriers(cl);
    ts_record_work(cl, 5u, 1u);
    g_hk_cl_clear_dsv.resolve_original(cl)(cl, dsv, fl, d, st, nr, r);
}
void STDMETHODCALLTYPE DetourClClearRtv(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE rtv, const FLOAT col[4], UINT nr, const D3D12_RECT* r) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_clear_rtv(cl);
    flush_dx12_barriers(cl);
    ts_record_work(cl, 5u, 1u);
    g_hk_cl_clear_rtv.resolve_original(cl)(cl, rtv, col, nr, r);
}
void STDMETHODCALLTYPE DetourClClearUavU(ID3D12GraphicsCommandList* cl, D3D12_GPU_DESCRIPTOR_HANDLE g, D3D12_CPU_DESCRIPTOR_HANDLE c, ID3D12Resource* r, const UINT v[4], UINT nr, const D3D12_RECT* rc) {
    flush_dx12_barriers(cl);
    ts_record_work(cl, 5u, 1u);
    g_hk_cl_clear_uav_u.resolve_original(cl)(cl, g, c, r, v, nr, rc);
}
void STDMETHODCALLTYPE DetourClClearUavF(ID3D12GraphicsCommandList* cl, D3D12_GPU_DESCRIPTOR_HANDLE g, D3D12_CPU_DESCRIPTOR_HANDLE c, ID3D12Resource* r, const FLOAT v[4], UINT nr, const D3D12_RECT* rc) {
    flush_dx12_barriers(cl);
    ts_record_work(cl, 5u, 1u);
    g_hk_cl_clear_uav_f.resolve_original(cl)(cl, g, c, r, v, nr, rc);
}
void STDMETHODCALLTYPE DetourClDiscard(ID3D12GraphicsCommandList* cl, ID3D12Resource* r, const D3D12_DISCARD_REGION* reg) {
    flush_dx12_barriers(cl);
    g_hk_cl_discard.resolve_original(cl)(cl, r, reg);
}
void STDMETHODCALLTYPE DetourClBeginQuery(ID3D12GraphicsCommandList* cl, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i) {
    flush_dx12_barriers(cl);
    g_hk_cl_begin_q.resolve_original(cl)(cl, h, t, i);
}
void STDMETHODCALLTYPE DetourClEndQuery(ID3D12GraphicsCommandList* cl, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i) {
    flush_dx12_barriers(cl);
    g_hk_cl_end_q.resolve_original(cl)(cl, h, t, i);
}
void STDMETHODCALLTYPE DetourClResolveQuery(ID3D12GraphicsCommandList* cl, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT s, UINT n, ID3D12Resource* d, UINT64 off) {
    flush_dx12_barriers(cl);
    g_hk_cl_resolve_q.resolve_original(cl)(cl, h, t, s, n, d, off);
}
void STDMETHODCALLTYPE DetourClExecInd(ID3D12GraphicsCommandList* cl, ID3D12CommandSignature* sig, UINT maxc, ID3D12Resource* ab, UINT64 ao, ID3D12Resource* cb, UINT64 co) {
    if (g_gpu_xray.active()) [[unlikely]] g_gpu_xray.record_exec_indirect(cl, maxc);
    flush_dx12_barriers(cl);
    ts_record_work(cl, 2u, maxc);
    g_hk_cl_exec_ind.resolve_original(cl)(cl, sig, maxc, ab, ao, cb, co);
}
void STDMETHODCALLTYPE DetourClExecMetaCmd(ID3D12GraphicsCommandList4* cl4, ID3D12MetaCommand* mc, const void* params, SIZE_T sz) {
    flush_dx12_barriers(cl4);
    ts_record_work(cl4, 6u, 1u);
    g_hk_cl_exec_meta.resolve_original(cl4)(cl4, mc, params, sz);
    if (g_cfg.enable_dx12_pso_dedup || g_cfg.enable_dx12_state_dedup) g_dx12_opt.on_external_state_change(cl4);
}

HRESULT STDMETHODCALLTYPE DetourCreateCmdQueue(ID3D12Device* dev, const D3D12_COMMAND_QUEUE_DESC* desc, REFIID riid, void** pp) {
    const HRESULT hr = g_hk_create_cmd_queue.resolve_original(dev)(dev, desc, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp && desc) {
        ID3D12CommandQueue* q = nullptr;
        if (SUCCEEDED(static_cast<IUnknown*>(*pp)->QueryInterface(__uuidof(ID3D12CommandQueue), reinterpret_cast<void**>(&q))) && q) {
            AcquireSRWLockExclusive(&g_qtype_lock);
            g_queue_types[q] = desc->Type;
            ReleaseSRWLockExclusive(&g_qtype_lock);
            if (desc->Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
                g_gpu_ts.register_direct_queue(q);
            }
            g_hk_exec_cmd_lists.install(q, 10, &DetourExecCmdLists);
            g_hk_queue_signal.install(q, 14, &DetourQueueSignal);
            g_hk_queue_wait.install(q, 15, &DetourQueueWait);
            q->Release();
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourCreateCmdList(ID3D12Device* dev, UINT node, D3D12_COMMAND_LIST_TYPE type,
                                              ID3D12CommandAllocator* alloc, ID3D12PipelineState* init_pso,
                                              REFIID riid, void** pp) {
    const HRESULT hr = g_hk_create_cmd_list.resolve_original(dev)(dev, node, type, alloc, init_pso, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        ID3D12GraphicsCommandList* cl = nullptr;
        if (SUCCEEDED(static_cast<IUnknown*>(*pp)->QueryInterface(__uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void**>(&cl))) && cl) {
            g_hk_cl_close.install(cl, 9, &DetourClClose);
            g_hk_cl_reset.install(cl, 10, &DetourClReset);
            g_hk_cl_clear_state.install(cl, 11, &DetourClClearState);
            g_hk_cl_draw.install(cl, 12, &DetourClDrawInst);
            g_hk_cl_draw_idx.install(cl, 13, &DetourClDrawIdxInst);
            g_hk_cl_dispatch.install(cl, 14, &DetourClDispatch);
            g_hk_cl_copy_buf.install(cl, 15, &DetourClCopyBuf);
            g_hk_cl_copy_tex.install(cl, 16, &DetourClCopyTex);
            g_hk_cl_copy_res.install(cl, 17, &DetourClCopyRes);
            g_hk_cl_copy_tiles.install(cl, 18, &DetourClCopyTiles);
            g_hk_cl_resolve_sub.install(cl, 19, &DetourClResolveSub);
            if (g_cfg.enable_dx12_state_dedup) {
                g_hk_cl_ia_topo.install(cl, 20, &DetourClIaSetTopo);
                g_hk_cl_rs_vp.install(cl, 21, &DetourClRsSetVp);
                g_hk_cl_rs_sc.install(cl, 22, &DetourClRsSetSc);
                g_hk_cl_om_blend.install(cl, 23, &DetourClOmSetBlend);
                g_hk_cl_om_stencil.install(cl, 24, &DetourClOmSetStencil);
                g_hk_cl_set_cmp_rs.install(cl, 29, &DetourClSetCmpRs);
                g_hk_cl_set_gfx_rs.install(cl, 30, &DetourClSetGfxRs);
                g_hk_cl_ia_ibv.install(cl, 43, &DetourClIaSetIbv);
            }
            g_hk_cl_set_pso.install(cl, 25, &DetourClSetPso);
            g_hk_cl_barrier.install(cl, 26, &DetourClBarrier);
            g_hk_cl_exec_bundle.install(cl, 27, &DetourClExecBundle);
            g_hk_cl_set_heaps.install(cl, 28, &DetourClSetHeaps);
            g_hk_cl_om_rt.install(cl, 46, &DetourClOmSetRt);
            g_hk_cl_clear_dsv.install(cl, 47, &DetourClClearDsv);
            g_hk_cl_clear_rtv.install(cl, 48, &DetourClClearRtv);
            g_hk_cl_clear_uav_u.install(cl, 49, &DetourClClearUavU);
            g_hk_cl_clear_uav_f.install(cl, 50, &DetourClClearUavF);
            g_hk_cl_discard.install(cl, 51, &DetourClDiscard);
            g_hk_cl_begin_q.install(cl, 52, &DetourClBeginQuery);
            g_hk_cl_end_q.install(cl, 53, &DetourClEndQuery);
            g_hk_cl_resolve_q.install(cl, 54, &DetourClResolveQuery);
            g_hk_cl_exec_ind.install(cl, 59, &DetourClExecInd);
            ID3D12GraphicsCommandList4* cl4 = nullptr;
            if (SUCCEEDED(cl->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&cl4))) && cl4) {
                g_hk_cl_exec_meta.install(cl4, 71, &DetourClExecMetaCmd);
                if (static_cast<ID3D12GraphicsCommandList*>(cl4) != cl) {
                    g_gpu_ts.register_cmd_list_type(cl4, type);
                }
                cl4->Release();
            }
            g_gpu_ts.register_cmd_list_type(cl, type);
            if (g_cfg.enable_dx12_barrier_batching || g_cfg.enable_dx12_pso_dedup || g_cfg.enable_dx12_state_dedup) {
                g_dx12_opt.on_reset_or_clear(cl, init_pso);
            }
            cl->Release();
        }
    }
    return hr;
}

// Original IAT pointers
using FnD3D12CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
using FnCreateDXGIFactory = HRESULT(WINAPI*)(REFIID, void**);
using FnCreateDXGIFactory1 = HRESULT(WINAPI*)(REFIID, void**);
using FnCreateDXGIFactory2 = HRESULT(WINAPI*)(UINT, REFIID, void**);
using FnOutputDebugStringA = void(WINAPI*)(LPCSTR);
using FnOutputDebugStringW = void(WINAPI*)(LPCWSTR);
using FnSetThreadPriority = BOOL(WINAPI*)(HANDLE, int);
using FnSetThreadPriorityBoost = BOOL(WINAPI*)(HANDLE, BOOL);
using FnCloseHandle = BOOL(WINAPI*)(HANDLE);
using FnPeekMessageW = BOOL(WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
using FnPeekMessageA = BOOL(WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);

FnD3D12CreateDevice g_orig_d3d12_create_device = nullptr;
FnCreateDXGIFactory g_orig_create_dxgi_factory = nullptr;
FnCreateDXGIFactory1 g_orig_create_dxgi_factory1 = nullptr;
FnCreateDXGIFactory2 g_orig_create_dxgi_factory2 = nullptr;
FnOutputDebugStringA g_orig_ods_a = nullptr;
FnOutputDebugStringW g_orig_ods_w = nullptr;
FnSetThreadPriority g_orig_set_thread_prio = nullptr;
FnSetThreadPriorityBoost g_orig_set_thread_boost = nullptr;
FnCloseHandle g_orig_close_handle = nullptr;
FnPeekMessageW g_orig_peek_msg_w = nullptr;
FnPeekMessageA g_orig_peek_msg_a = nullptr;

// ---------- Hook Forward Decls ----------
void hook_device_interfaces(IUnknown* unk) noexcept;
void hook_factory_interfaces(IUnknown* unk) noexcept;
void hook_swapchain_interfaces(IDXGISwapChain* sc) noexcept;

// ---------- PSO Hooks (with optional ID3D12PipelineLibrary Disk Cache) ----------
HRESULT STDMETHODCALLTYPE DetourCreateGfxPso(ID3D12Device* dev,
                                             const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,
                                             REFIID riid, void** pp) {
    auto orig = g_hk_create_gfx_pso.resolve_original(dev);
    const int64_t t0 = qpc_now();

    HRESULT hr = E_FAIL;
    wchar_t cache_name[40]{};
    bool cache_hit = false;
    if (g_cfg.enable_pso_disk_cache && g_pso_cache.is_ready() && desc && pp) {
        if (g_pso_cache.try_load_gfx(desc, riid, pp, cache_name)) {
            hr = S_OK;
            cache_hit = true;
        }
    }
    if (!cache_hit) {
        hr = orig(dev, desc, riid, pp);
        if (SUCCEEDED(hr) && pp && *pp && cache_name[0] != L'\0') {
            g_pso_cache.store_pipeline(cache_name, static_cast<ID3D12PipelineState*>(*pp));
        }
    }

    const double ms = qpc_to_ms(qpc_now() - t0);
    if (SUCCEEDED(hr)) {
        if (desc && pp && *pp) {
            PsoMeta meta{};
            meta.is_compute = false;
            meta.num_rtv = static_cast<uint8_t>(desc->NumRenderTargets);
            meta.rtv_fmt0 = (desc->NumRenderTargets > 0) ? static_cast<uint16_t>(desc->RTVFormats[0]) : 0u;
            meta.dsv_fmt = static_cast<uint16_t>(desc->DSVFormat);
            const void* sh_ptr = (desc->PS.BytecodeLength > 0 && desc->PS.pShaderBytecode)
                                     ? desc->PS.pShaderBytecode
                                     : desc->VS.pShaderBytecode;
            const size_t sh_len = (desc->PS.BytecodeLength > 0 && desc->PS.pShaderBytecode)
                                      ? desc->PS.BytecodeLength
                                      : desc->VS.BytecodeLength;
            meta.shader_bytes = static_cast<uint32_t>(sh_len);
            meta.shader_hash = hash_shader_bytes(sh_ptr, sh_len);
            g_gpu_ts.register_pso_meta(static_cast<ID3D12PipelineState*>(*pp), meta);
        }
        AcquireSRWLockExclusive(&g_stats_lock);
        g_pso_gfx.add(ms);
        ReleaseSRWLockExclusive(&g_stats_lock);
        g_frame_pso_gfx_cnt.fetch_add(1, std::memory_order_relaxed);
        g_frame_pso_gfx_us.fetch_add(static_cast<uint64_t>(ms * 1000.0), std::memory_order_relaxed);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourCreateCmpPso(ID3D12Device* dev,
                                             const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
                                             REFIID riid, void** pp) {
    auto orig = g_hk_create_cmp_pso.resolve_original(dev);
    const int64_t t0 = qpc_now();

    HRESULT hr = E_FAIL;
    wchar_t cache_name[40]{};
    bool cache_hit = false;
    if (g_cfg.enable_pso_disk_cache && g_pso_cache.is_ready() && desc && pp) {
        if (g_pso_cache.try_load_cmp(desc, riid, pp, cache_name)) {
            hr = S_OK;
            cache_hit = true;
        }
    }
    if (!cache_hit) {
        hr = orig(dev, desc, riid, pp);
        if (SUCCEEDED(hr) && pp && *pp && cache_name[0] != L'\0') {
            g_pso_cache.store_pipeline(cache_name, static_cast<ID3D12PipelineState*>(*pp));
        }
    }

    const double ms = qpc_to_ms(qpc_now() - t0);
    if (SUCCEEDED(hr)) {
        if (desc && pp && *pp) {
            PsoMeta meta{};
            meta.is_compute = true;
            meta.shader_bytes = static_cast<uint32_t>(desc->CS.BytecodeLength);
            meta.shader_hash = hash_shader_bytes(desc->CS.pShaderBytecode, desc->CS.BytecodeLength);
            g_gpu_ts.register_pso_meta(static_cast<ID3D12PipelineState*>(*pp), meta);
        }
        AcquireSRWLockExclusive(&g_stats_lock);
        g_pso_cmp.add(ms);
        ReleaseSRWLockExclusive(&g_stats_lock);
        g_frame_pso_cmp_cnt.fetch_add(1, std::memory_order_relaxed);
        g_frame_pso_cmp_us.fetch_add(static_cast<uint64_t>(ms * 1000.0), std::memory_order_relaxed);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourCreatePsoLib(ID3D12Device1* dev, const void* blob,
                                             SIZE_T sz, REFIID riid, void** pp) {
    auto orig = g_hk_create_pso_lib.resolve_original(dev);
    g_pso_lib_creates.fetch_add(1, std::memory_order_relaxed);
    const HRESULT hr = orig(dev, blob, sz, riid, pp);
    logf("[D3D12] CreatePipelineLibrary called: blob_bytes=%zu hr=0x%08lX", static_cast<size_t>(sz), hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourCreateStreamPso(ID3D12Device2* dev,
                                                const D3D12_PIPELINE_STATE_STREAM_DESC* desc,
                                                REFIID riid, void** pp) {
    auto orig = g_hk_create_stream_pso.resolve_original(dev);
    const int64_t t0 = qpc_now();
    const HRESULT hr = orig(dev, desc, riid, pp);
    const double ms = qpc_to_ms(qpc_now() - t0);
    if (SUCCEEDED(hr)) {
        AcquireSRWLockExclusive(&g_stats_lock);
        g_pso_stream.add(ms);
        ReleaseSRWLockExclusive(&g_stats_lock);
        g_frame_pso_strm_cnt.fetch_add(1, std::memory_order_relaxed);
        g_frame_pso_strm_us.fetch_add(static_cast<uint64_t>(ms * 1000.0), std::memory_order_relaxed);
    }
    return hr;
}

// ---------- Present / Waitable / Resize Hooks ----------
void record_present_telemetry(double present_ms, UINT sync_interval, UINT flags) noexcept {
    if (!g_cfg.telemetry_enabled) return;
    if ((flags & DXGI_PRESENT_TEST) != 0u) return;

    uint32_t gx_frames = 0;
    if (g_gpu_xray.on_present_frame(gx_frames)) {
        logf("[GPU_XRAY] Capture COMPLETE (%u frames) -> Nioh3PerfOpt_gpu_xray.txt", gx_frames);
    }

    const int64_t now = qpc_now();
    const int64_t prev = g_last_present_qpc.exchange(now, std::memory_order_acq_rel);
    const uint64_t frame_idx = g_total_frames.fetch_add(1, std::memory_order_relaxed) + 1;

    const uint32_t clk_ticks = g_frame_clock_ticks.exchange(0, std::memory_order_relaxed);
    const uint64_t pso_g_cnt = g_frame_pso_gfx_cnt.exchange(0, std::memory_order_relaxed);
    const double pso_g_ms = static_cast<double>(g_frame_pso_gfx_us.exchange(0, std::memory_order_relaxed)) / 1000.0;
    const uint64_t pso_c_cnt = g_frame_pso_cmp_cnt.exchange(0, std::memory_order_relaxed);
    const double pso_c_ms = static_cast<double>(g_frame_pso_cmp_us.exchange(0, std::memory_order_relaxed)) / 1000.0;
    const uint64_t pso_s_cnt = g_frame_pso_strm_cnt.exchange(0, std::memory_order_relaxed);
    const double pso_s_ms = static_cast<double>(g_frame_pso_strm_us.exchange(0, std::memory_order_relaxed)) / 1000.0;

    if (prev == 0) return;
    const double dt_ms = qpc_to_ms(now - prev);
    if (dt_ms <= 0.0 || dt_ms > 30000.0) return;

    uint32_t ts_spans = 0;
    double ts_gpu_ms = 0.0;
    if (g_gpu_ts.on_present(dt_ms, ts_spans, ts_gpu_ms)) {
        logf("[GPU_TS] Hardware Timestamp Pass Profile COMPLETE (spans=%u gpu_active=%.3fms) -> Nioh3PerfOpt_gpu_passes.txt",
             ts_spans, ts_gpu_ms);
    }

    const bool tearing = (flags & DXGI_PRESENT_ALLOW_TEARING) != 0u;

    AcquireSRWLockExclusive(&g_stats_lock);
    g_frame_win.record_frame(dt_ms, present_ms, sync_interval, tearing, clk_ticks);
    ReleaseSRWLockExclusive(&g_stats_lock);

    if (dt_ms >= g_cfg.hitch_threshold_ms) {
        const uint64_t hc = g_hitch_log_count.fetch_add(1, std::memory_order_relaxed);
        if (hc < 300 || dt_ms >= 100.0) {
            logf("[HITCH #%llu] frame=%llu dt=%.2fms present=%.2fms si=%u tearing=%d clk=%u | "
                 "pso_gfx=%llu(%.2fms) pso_cmp=%llu(%.2fms) pso_strm=%llu(%.2fms)",
                 static_cast<unsigned long long>(hc + 1),
                 static_cast<unsigned long long>(frame_idx),
                 dt_ms, present_ms, sync_interval, tearing ? 1 : 0, clk_ticks,
                 static_cast<unsigned long long>(pso_g_cnt), pso_g_ms,
                 static_cast<unsigned long long>(pso_c_cnt), pso_c_ms,
                 static_cast<unsigned long long>(pso_s_cnt), pso_s_ms);
        }
    }
}

bool maybe_rewrite_vrr_present(IDXGISwapChain* sc, UINT& sync_interval, UINT& flags) noexcept {
    if (!g_cfg.force_allow_tearing_vrr || g_vrr_runtime_disabled.load(std::memory_order_relaxed)) return false;
    if (!g_tearing_supported.load(std::memory_order_relaxed)) return false;
    if ((flags & DXGI_PRESENT_TEST) != 0u) return false;
    if ((flags & DXGI_PRESENT_ALLOW_TEARING) != 0u && sync_interval == 0u) return false;

    BOOL fullscreen = FALSE;
    if (SUCCEEDED(sc->GetFullscreenState(&fullscreen, nullptr)) && fullscreen) return false;

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(sc->GetDesc(&desc))) return false;
    if ((desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) == 0u) return false;

    sync_interval = 0u;
    flags |= DXGI_PRESENT_ALLOW_TEARING;
    g_vrr_rewritten_presents.fetch_add(1, std::memory_order_relaxed);
    return true;
}

HRESULT STDMETHODCALLTYPE DetourPresent(IDXGISwapChain* sc, UINT sync_interval, UINT flags) {
    maybe_pin_current_thread_to_pcores("Present", g_pinned_present_tid);
    auto orig = g_hk_present.resolve_original(sc);
    const UINT orig_si = sync_interval;
    const UINT orig_flags = flags;
    const bool rewrote = maybe_rewrite_vrr_present(sc, sync_interval, flags);
    const int64_t t0 = qpc_now();
    HRESULT hr = orig(sc, sync_interval, flags);
    if (rewrote && FAILED(hr)) {
        g_vrr_runtime_disabled.store(true, std::memory_order_relaxed);
        logf("[VRR] Present(0, ALLOW_TEARING) returned hr=0x%08lX — falling back to original (%u, 0x%X)",
             hr, orig_si, orig_flags);
        sync_interval = orig_si;
        flags = orig_flags;
        hr = orig(sc, sync_interval, flags);
    }
    const double present_ms = qpc_to_ms(qpc_now() - t0);
    record_present_telemetry(present_ms, sync_interval, flags);
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourPresent1(IDXGISwapChain1* sc, UINT sync_interval, UINT flags,
                                         const DXGI_PRESENT_PARAMETERS* params) {
    maybe_pin_current_thread_to_pcores("Present1", g_pinned_present_tid);
    auto orig = g_hk_present1.resolve_original(sc);
    const UINT orig_si = sync_interval;
    const UINT orig_flags = flags;
    const bool rewrote = maybe_rewrite_vrr_present(sc, sync_interval, flags);
    const int64_t t0 = qpc_now();
    HRESULT hr = orig(sc, sync_interval, flags, params);
    if (rewrote && FAILED(hr)) {
        g_vrr_runtime_disabled.store(true, std::memory_order_relaxed);
        logf("[VRR] Present1(0, ALLOW_TEARING) returned hr=0x%08lX — falling back to original (%u, 0x%X)",
             hr, orig_si, orig_flags);
        sync_interval = orig_si;
        flags = orig_flags;
        hr = orig(sc, sync_interval, flags, params);
    }
    const double present_ms = qpc_to_ms(qpc_now() - t0);
    record_present_telemetry(present_ms, sync_interval, flags);
    return hr;
}

void invalidate_waitable_cache_for(IDXGISwapChain* sc) noexcept {
    AcquireSRWLockExclusive(&g_waitable_lock);
    if (g_cached_waitable_sc == sc) {
        g_cached_waitable_sc = nullptr;
        g_cached_waitable_handle = nullptr;
    }
    ReleaseSRWLockExclusive(&g_waitable_lock);
}

HRESULT STDMETHODCALLTYPE DetourResizeBuffers(IDXGISwapChain* sc, UINT count, UINT w, UINT h,
                                              DXGI_FORMAT fmt, UINT flags) {
    auto orig = g_hk_resize.resolve_original(sc);
    if (g_cfg.force_allow_tearing_vrr && g_tearing_supported.load(std::memory_order_relaxed)) {
        flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    invalidate_waitable_cache_for(sc);
    const HRESULT hr = orig(sc, count, w, h, fmt, flags);
    logf("[DXGI] ResizeBuffers(%u, %ux%u, fmt=%u, flags=0x%X) -> hr=0x%08lX",
         count, w, h, static_cast<unsigned>(fmt), flags, hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourResizeBuffers1(IDXGISwapChain3* sc, UINT count, UINT w, UINT h,
                                               DXGI_FORMAT fmt, UINT flags,
                                               const UINT* node_mask, IUnknown* const* queues) {
    auto orig = g_hk_resize1.resolve_original(sc);
    if (g_cfg.force_allow_tearing_vrr && g_tearing_supported.load(std::memory_order_relaxed)) {
        flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    invalidate_waitable_cache_for(sc);
    const HRESULT hr = orig(sc, count, w, h, fmt, flags, node_mask, queues);
    logf("[DXGI] ResizeBuffers1(%u, %ux%u, fmt=%u, flags=0x%X) -> hr=0x%08lX",
         count, w, h, static_cast<unsigned>(fmt), flags, hr);
    return hr;
}

HANDLE STDMETHODCALLTYPE DetourGetWaitableObj(IDXGISwapChain2* sc) {
    auto orig = g_hk_get_waitable.resolve_original(sc);
    g_waitable_get_calls.fetch_add(1, std::memory_order_relaxed);

    if (g_cfg.fix_waitable_handle_leak) {
        AcquireSRWLockShared(&g_waitable_lock);
        if (g_cached_waitable_sc == sc && g_cached_waitable_handle != nullptr) {
            HANDLE h = g_cached_waitable_handle;
            ReleaseSRWLockShared(&g_waitable_lock);
            g_waitable_suppressed_leaks.fetch_add(1, std::memory_order_relaxed);
            return h;
        }
        ReleaseSRWLockShared(&g_waitable_lock);

        HANDLE h = orig(sc);
        if (h) {
            AcquireSRWLockExclusive(&g_waitable_lock);
            g_cached_waitable_sc = sc;
            g_cached_waitable_handle = h;
            g_recent_waitable_handles[g_recent_waitable_idx % kRecentWaitableRing] = h;
            ++g_recent_waitable_idx;
            ReleaseSRWLockExclusive(&g_waitable_lock);
        }
        return h;
    }

    HANDLE h = orig(sc);
    track_waitable_handle(h);
    return h;
}

// ---------- Factory & SwapChain Creation Hooks ----------
HRESULT STDMETHODCALLTYPE DetourCreateSwapChain(IDXGIFactory* fac, IUnknown* dev,
                                                DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** out_sc) {
    auto orig = g_hk_create_sc.resolve_original(fac);
    DXGI_SWAP_CHAIN_DESC local_desc{};
    DXGI_SWAP_CHAIN_DESC* use_desc = desc;
    if (desc) {
        local_desc = *desc;
        if (local_desc.OutputWindow) g_game_hwnd.store(local_desc.OutputWindow, std::memory_order_relaxed);
        if (g_cfg.force_allow_tearing_vrr && g_tearing_supported.load(std::memory_order_relaxed) &&
            local_desc.Windowed) {
            local_desc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
        use_desc = &local_desc;
    }
    const HRESULT hr = orig(fac, dev, use_desc, out_sc);
    if (SUCCEEDED(hr) && out_sc && *out_sc) {
        logf("[DXGI] CreateSwapChain: %ux%u bufs=%u swapEffect=%u flags=0x%X windowed=%d",
             use_desc ? use_desc->BufferDesc.Width : 0u,
             use_desc ? use_desc->BufferDesc.Height : 0u,
             use_desc ? use_desc->BufferCount : 0u,
             use_desc ? static_cast<unsigned>(use_desc->SwapEffect) : 0u,
             use_desc ? use_desc->Flags : 0u,
             use_desc ? (use_desc->Windowed ? 1 : 0) : -1);
        hook_swapchain_interfaces(*out_sc);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE DetourCreateSwapChainForHwnd(IDXGIFactory2* fac, IUnknown* dev, HWND hwnd,
                                                       const DXGI_SWAP_CHAIN_DESC1* desc,
                                                       const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs_desc,
                                                       IDXGIOutput* restrict_out,
                                                       IDXGISwapChain1** out_sc) {
    auto orig = g_hk_create_sc_hwnd.resolve_original(fac);
    if (hwnd) g_game_hwnd.store(hwnd, std::memory_order_relaxed);

    DXGI_SWAP_CHAIN_DESC1 local_desc{};
    const DXGI_SWAP_CHAIN_DESC1* use_desc = desc;
    if (desc) {
        local_desc = *desc;
        const bool is_windowed = (!fs_desc || fs_desc->Windowed);
        if (g_cfg.force_allow_tearing_vrr && g_tearing_supported.load(std::memory_order_relaxed) &&
            is_windowed &&
            (local_desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD ||
             local_desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL)) {
            local_desc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
        use_desc = &local_desc;
    }

    const HRESULT hr = orig(fac, dev, hwnd, use_desc, fs_desc, restrict_out, out_sc);
    if (SUCCEEDED(hr) && out_sc && *out_sc) {
        logf("[DXGI] CreateSwapChainForHwnd: hwnd=0x%p %ux%u fmt=%u bufs=%u swapEffect=%u flags=0x%X (origFlags=0x%X tearing=%d waitable=%d)",
             static_cast<void*>(hwnd),
             use_desc ? use_desc->Width : 0u,
             use_desc ? use_desc->Height : 0u,
             use_desc ? static_cast<unsigned>(use_desc->Format) : 0u,
             use_desc ? use_desc->BufferCount : 0u,
             use_desc ? static_cast<unsigned>(use_desc->SwapEffect) : 0u,
             use_desc ? use_desc->Flags : 0u,
             desc ? desc->Flags : 0u,
             (use_desc && (use_desc->Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)) ? 1 : 0,
             (use_desc && (use_desc->Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) ? 1 : 0);
        hook_swapchain_interfaces(*out_sc);
    }
    return hr;
}

// ---------- COM Hook Installers (exact SDK 10.0.26100.0 slots) ----------
void hook_device_interfaces(IUnknown* unk) noexcept {
    if (!unk) return;
    ID3D12Device* dev = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(ID3D12Device), reinterpret_cast<void**>(&dev))) && dev) {
        g_gpu_ts.register_device(dev);
        const bool ok_g = g_hk_create_gfx_pso.install(dev, 10, &DetourCreateGfxPso);
        const bool ok_c = g_hk_create_cmp_pso.install(dev, 11, &DetourCreateCmpPso);
        const bool ok_q = g_hk_create_cmd_queue.install(dev, 8, &DetourCreateCmdQueue);
        const bool ok_l0 = g_hk_create_cmd_list.install(dev, 12, &DetourCreateCmdList);
        logf("[HOOK] ID3D12Device(%p): CreateGfxPso[10]=%d CreateCmpPso[11]=%d CreateCmdQ[8]=%d CreateCmdList[12]=%d",
             static_cast<void*>(dev), ok_g ? 1 : 0, ok_c ? 1 : 0, ok_q ? 1 : 0, ok_l0 ? 1 : 0);

        ID3D12Device1* dev1 = nullptr;
        if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device1), reinterpret_cast<void**>(&dev1))) && dev1) {
            const bool ok_l = g_hk_create_pso_lib.install(dev1, 47, &DetourCreatePsoLib);
            logf("[HOOK] ID3D12Device1(%p): CreatePipelineLibrary[47]=%d",
                 static_cast<void*>(dev1), ok_l ? 1 : 0);
            dev1->Release();
        }
        ID3D12Device2* dev2 = nullptr;
        if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D12Device2), reinterpret_cast<void**>(&dev2))) && dev2) {
            const bool ok_s = g_hk_create_stream_pso.install(dev2, 50, &DetourCreateStreamPso);
            logf("[HOOK] ID3D12Device2(%p): CreatePipelineState[50]=%d",
                 static_cast<void*>(dev2), ok_s ? 1 : 0);
            dev2->Release();
        }
        if (g_cfg.enable_pso_disk_cache && !g_pso_cache.is_ready() && g_plugin_dir[0] != L'\0') {
            wchar_t cpath[MAX_PATH]{};
            std::swprintf(cpath, MAX_PATH, L"%ls\\Nioh3PerfOpt_pso.cache", g_plugin_dir);
            std::string status;
            const bool ok_lib = g_pso_cache.init(
                dev, g_gpu_vendor_id.load(std::memory_order_relaxed),
                g_gpu_device_id.load(std::memory_order_relaxed), cpath, status);
            logf("[PSO CACHE] init=%d %s", ok_lib ? 1 : 0, status.c_str());
        }
        dev->Release();
    }
}

void probe_factory_adapter_and_tearing(IUnknown* unk) noexcept {
    if (!unk) return;
    IDXGIFactory5* fac5 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactory5), reinterpret_cast<void**>(&fac5))) && fac5) {
        BOOL allow = FALSE;
        if (SUCCEEDED(fac5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow)))) {
            g_tearing_supported.store(allow != FALSE, std::memory_order_relaxed);
            logf("[DXGI] CheckFeatureSupport(ALLOW_TEARING) = %d", allow ? 1 : 0);
        }
        fac5->Release();
    }

    if (g_primary_adapter3.load(std::memory_order_relaxed) != nullptr) return;
    IDXGIFactory6* fac6 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&fac6))) && fac6) {
        IDXGIAdapter1* ad1 = nullptr;
        if (SUCCEEDED(fac6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                       __uuidof(IDXGIAdapter1),
                                                       reinterpret_cast<void**>(&ad1))) && ad1) {
            DXGI_ADAPTER_DESC1 ad_desc{};
            if (SUCCEEDED(ad1->GetDesc1(&ad_desc))) {
                g_gpu_vendor_id.store(ad_desc.VendorId, std::memory_order_relaxed);
                g_gpu_device_id.store(ad_desc.DeviceId, std::memory_order_relaxed);
                char gpu_name[256]{};
                WideCharToMultiByte(CP_UTF8, 0, ad_desc.Description, -1, gpu_name, sizeof(gpu_name), nullptr, nullptr);
                logf("[GPU] HighPerf Adapter: %s (Vendor=0x%04X Device=0x%04X DedicatedVRAM=%.0fMB)",
                     gpu_name, ad_desc.VendorId, ad_desc.DeviceId,
                     static_cast<double>(ad_desc.DedicatedVideoMemory) / (1024.0 * 1024.0));
            }
            IDXGIAdapter3* ad3 = nullptr;
            if (SUCCEEDED(ad1->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&ad3))) && ad3) {
                IDXGIAdapter3* expected = nullptr;
                if (!g_primary_adapter3.compare_exchange_strong(expected, ad3, std::memory_order_acq_rel)) {
                    ad3->Release();
                }
            }
            ad1->Release();
        }
        fac6->Release();
    }
}

void hook_factory_interfaces(IUnknown* unk) noexcept {
    if (!unk) return;
    probe_factory_adapter_and_tearing(unk);

    IDXGIFactory* fac = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactory), reinterpret_cast<void**>(&fac))) && fac) {
        g_hk_create_sc.install(fac, 10, &DetourCreateSwapChain);
        fac->Release();
    }
    IDXGIFactory2* fac2 = nullptr;
    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&fac2))) && fac2) {
        const bool ok = g_hk_create_sc_hwnd.install(fac2, 15, &DetourCreateSwapChainForHwnd);
        logf("[HOOK] IDXGIFactory2(%p): CreateSwapChainForHwnd[15]=%d",
             static_cast<void*>(fac2), ok ? 1 : 0);
        fac2->Release();
    }
}

void hook_swapchain_interfaces(IDXGISwapChain* sc) noexcept {
    if (!sc) return;
    const bool ok_p = g_hk_present.install(sc, 8, &DetourPresent);
    const bool ok_r = g_hk_resize.install(sc, 13, &DetourResizeBuffers);

    bool ok_p1 = false;
    IDXGISwapChain1* sc1 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&sc1))) && sc1) {
        ok_p1 = g_hk_present1.install(sc1, 22, &DetourPresent1);
        sc1->Release();
    }

    bool ok_w = false;
    IDXGISwapChain2* sc2 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain2), reinterpret_cast<void**>(&sc2))) && sc2) {
        ok_w = g_hk_get_waitable.install(sc2, 33, &DetourGetWaitableObj);
        sc2->Release();
    }

    bool ok_r1 = false;
    IDXGISwapChain3* sc3 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&sc3))) && sc3) {
        ok_r1 = g_hk_resize1.install(sc3, 39, &DetourResizeBuffers1);
        sc3->Release();
    }

    logf("[HOOK] IDXGISwapChain(%p): Present[8]=%d Present1[22]=%d Resize[13]=%d Resize1[39]=%d GetWaitable[33]=%d",
         static_cast<void*>(sc), ok_p ? 1 : 0, ok_p1 ? 1 : 0, ok_r ? 1 : 0, ok_r1 ? 1 : 0, ok_w ? 1 : 0);

    // Fallback device hook capture from swapchain
    ID3D12Device* dev = nullptr;
    if (SUCCEEDED(sc->GetDevice(__uuidof(ID3D12Device), reinterpret_cast<void**>(&dev))) && dev) {
        hook_device_interfaces(dev);
        dev->Release();
    }
}

// ---------- IAT Hook Detours ----------
HRESULT WINAPI DetourD3D12CreateDevice(IUnknown* adapter, D3D_FEATURE_LEVEL fl, REFIID riid, void** pp) {
    const HRESULT hr = g_orig_d3d12_create_device(adapter, fl, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        logf("[IAT] D3D12CreateDevice succeeded (fl=0x%X dev=%p)", static_cast<unsigned>(fl), *pp);
        hook_device_interfaces(static_cast<IUnknown*>(*pp));
    }
    return hr;
}

HRESULT WINAPI DetourCreateDXGIFactory(REFIID riid, void** pp) {
    const HRESULT hr = g_orig_create_dxgi_factory(riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        hook_factory_interfaces(static_cast<IUnknown*>(*pp));
    }
    return hr;
}

HRESULT WINAPI DetourCreateDXGIFactory1(REFIID riid, void** pp) {
    const HRESULT hr = g_orig_create_dxgi_factory1(riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        hook_factory_interfaces(static_cast<IUnknown*>(*pp));
    }
    return hr;
}

HRESULT WINAPI DetourCreateDXGIFactory2(UINT flags, REFIID riid, void** pp) {
    const HRESULT hr = g_orig_create_dxgi_factory2(flags, riid, pp);
    if (SUCCEEDED(hr) && pp && *pp) {
        hook_factory_interfaces(static_cast<IUnknown*>(*pp));
    }
    return hr;
}

void WINAPI DetourOutputDebugStringA(LPCSTR str) {
    g_ods_a_calls.fetch_add(1, std::memory_order_relaxed);
    if (g_cfg.suppress_debug_string_spam && !IsDebuggerPresent()) return;
    g_orig_ods_a(str);
}

void WINAPI DetourOutputDebugStringW(LPCWSTR str) {
    g_ods_w_calls.fetch_add(1, std::memory_order_relaxed);
    if (g_cfg.suppress_debug_string_spam && !IsDebuggerPresent()) return;
    g_orig_ods_w(str);
}

BOOL WINAPI DetourSetThreadPriority(HANDLE h_thread, int prio) {
    g_set_prio_calls.fetch_add(1, std::memory_order_relaxed);
    if (prio >= THREAD_PRIORITY_HIGHEST) {
        g_set_prio_high_calls.fetch_add(1, std::memory_order_relaxed);
    }
    if (g_cfg.prevent_background_starvation && prio > THREAD_PRIORITY_ABOVE_NORMAL) {
        g_set_prio_clamped_calls.fetch_add(1, std::memory_order_relaxed);
        prio = THREAD_PRIORITY_ABOVE_NORMAL;
    }
    return g_orig_set_thread_prio(h_thread, prio);
}

BOOL WINAPI DetourSetThreadPriorityBoost(HANDLE h_thread, BOOL disable_boost) {
    g_set_boost_calls.fetch_add(1, std::memory_order_relaxed);
    if (g_cfg.prevent_background_starvation && disable_boost) {
        return TRUE;
    }
    return g_orig_set_thread_boost(h_thread, disable_boost);
}

BOOL WINAPI DetourCloseHandle(HANDLE h) {
    if (h) {
        if (g_cfg.fix_waitable_handle_leak) {
            AcquireSRWLockShared(&g_waitable_lock);
            const bool is_cached = (g_cached_waitable_handle != nullptr && h == g_cached_waitable_handle);
            ReleaseSRWLockShared(&g_waitable_lock);
            if (is_cached) {
                g_waitable_close_calls.fetch_add(1, std::memory_order_relaxed);
                return TRUE; // Keep cached handle alive
            }
        } else if (is_tracked_waitable_handle(h)) {
            g_waitable_close_calls.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return g_orig_close_handle(h);
}

void maybe_sleep_idle_message_pump() noexcept {
    if (!g_cfg.kill_winmain_message_spin) return;
    const DWORD tid = GetCurrentThreadId();
    // Never sleep if somehow called from MainClock or Present thread
    if (tid == g_pinned_main_tid.load(std::memory_order_relaxed) ||
        tid == g_pinned_present_tid.load(std::memory_order_relaxed)) {
        return;
    }
    // Wait up to 1ms, waking instantaneously (<10us) on ANY input/window message!
    MsgWaitForMultipleObjectsEx(0, nullptr, 1, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    g_winmain_idle_waits.fetch_add(1, std::memory_order_relaxed);
}

BOOL WINAPI DetourPeekMessageW(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    thread_local uint32_t tl_empty_w = 0;
    const BOOL got = g_orig_peek_msg_w(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
    if (got) {
        tl_empty_w = 0;
    } else if (++tl_empty_w >= 2u) {
        tl_empty_w = 0;
        maybe_sleep_idle_message_pump();
    }
    return got;
}

BOOL WINAPI DetourPeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    thread_local uint32_t tl_empty_a = 0;
    const BOOL got = g_orig_peek_msg_a(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
    if (got) {
        tl_empty_a = 0;
    } else if (++tl_empty_a >= 2u) {
        tl_empty_a = 0;
        maybe_sleep_idle_message_pump();
    }
    return got;
}

// ---------- CPU Topology & Per-Thread CPU Hotspot + RIP Sampler ----------
void log_cpu_topology() noexcept {
    ULONG needed = 0;
    GetSystemCpuSetInformation(nullptr, 0, &needed, GetCurrentProcess(), 0);
    if (needed == 0) return;
    std::vector<uint8_t> buf(needed);
    if (!GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buf.data()),
                                    needed, &needed, GetCurrentProcess(), 0)) {
        return;
    }
    std::unordered_map<uint8_t, uint32_t> eff_counts;
    uint8_t max_eff = 0;
    uint32_t total_logical = 0;
    size_t off = 0;
    while (off < needed) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buf.data() + off);
        if (info->Size == 0) break;
        if (info->Type == CpuSetInformation) {
            ++total_logical;
            ++eff_counts[info->CpuSet.EfficiencyClass];
            if (info->CpuSet.EfficiencyClass > max_eff) max_eff = info->CpuSet.EfficiencyClass;
        }
        off += info->Size;
    }
    g_is_hybrid_cpu = (eff_counts.size() >= 2);
    g_pcore_cpusets.clear();
    off = 0;
    while (off < needed) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buf.data() + off);
        if (info->Size == 0) break;
        if (info->Type == CpuSetInformation && info->CpuSet.EfficiencyClass == max_eff) {
            g_pcore_cpusets.push_back(info->CpuSet.Id);
        }
        off += info->Size;
    }
    std::string cls_str;
    for (const auto& kv : eff_counts) {
        char tmp[48];
        std::snprintf(tmp, sizeof(tmp), "effClass%u=%u ", static_cast<unsigned>(kv.first), kv.second);
        cls_str += tmp;
    }
    logf("[CPU] LogicalCores=%u HybridClasses=%zu (%s) PcoreCpuSets=%zu",
         total_logical, eff_counts.size(), cls_str.c_str(), g_pcore_cpusets.size());
}

using FnNtQueryInformationThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
FnNtQueryInformationThread g_nt_query_thread = nullptr;

std::string format_code_addr(uintptr_t addr) {
    if (!addr) return "0";
    HMODULE mod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(addr), &mod) &&
        mod) {
        wchar_t wpath[MAX_PATH]{};
        if (GetModuleFileNameW(mod, wpath, MAX_PATH) > 0) {
            const wchar_t* base_name = std::wcsrchr(wpath, L'\\');
            base_name = base_name ? (base_name + 1) : wpath;
            char name[128]{};
            WideCharToMultiByte(CP_UTF8, 0, base_name, -1, name, sizeof(name), nullptr, nullptr);
            char out[192]{};
            std::snprintf(out, sizeof(out), "%s+0x%llX", name,
                          static_cast<unsigned long long>(addr - reinterpret_cast<uintptr_t>(mod)));
            return out;
        }
    }
    char hex[32]{};
    std::snprintf(hex, sizeof(hex), "0x%llX", static_cast<unsigned long long>(addr));
    return hex;
}

struct ThreadCpuSample {
    DWORD tid = 0;
    uint64_t total_100ns = 0;
    double delta_ms = 0.0;
    int prio = 0;
    uintptr_t start_addr = 0;
    uintptr_t live_rip = 0;
    std::string name;
};

std::unordered_map<DWORD, uint64_t> g_prev_thread_cpu;

void sample_top_threads(uint32_t& out_thread_count, std::vector<ThreadCpuSample>& out_top) {
    out_thread_count = 0;
    out_top.clear();
    const DWORD pid = GetCurrentProcessId();
    const DWORD self_tid = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    std::unordered_map<DWORD, uint64_t> cur_map;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid) continue;
            ++out_thread_count;
            HANDLE ht = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
            if (!ht) continue;
            FILETIME ct{}, et{}, kt{}, ut{};
            if (GetThreadTimes(ht, &ct, &et, &kt, &ut)) {
                const uint64_t k = (static_cast<uint64_t>(kt.dwHighDateTime) << 32) | kt.dwLowDateTime;
                const uint64_t u = (static_cast<uint64_t>(ut.dwHighDateTime) << 32) | ut.dwLowDateTime;
                const uint64_t tot = k + u;
                cur_map[te.th32ThreadID] = tot;
                const auto it = g_prev_thread_cpu.find(te.th32ThreadID);
                if (it != g_prev_thread_cpu.end() && tot >= it->second) {
                    const double d_ms = static_cast<double>(tot - it->second) / 10000.0;
                    if (d_ms >= 5.0) {
                        out_top.push_back({te.th32ThreadID, tot, d_ms, GetThreadPriority(ht), 0, 0, {}});
                    }
                }
            }
            CloseHandle(ht);
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    g_prev_thread_cpu.swap(cur_map);

    std::sort(out_top.begin(), out_top.end(),
              [](const ThreadCpuSample& a, const ThreadCpuSample& b) { return a.delta_ms > b.delta_ms; });
    if (out_top.size() > 6) out_top.resize(6);

    // Enrich top 6 hot threads with Win32StartAddress + ThreadDescription + 1 brief RIP sample
    if (!g_nt_query_thread) {
        if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
            g_nt_query_thread = reinterpret_cast<FnNtQueryInformationThread>(
                GetProcAddress(ntdll, "NtQueryInformationThread"));
        }
    }
    for (auto& s : out_top) {
        if (s.tid == self_tid) continue;
        HANDLE ht = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT,
                               FALSE, s.tid);
        if (!ht) continue;
        if (g_nt_query_thread) {
            PVOID start = nullptr;
            if (g_nt_query_thread(ht, 9 /*ThreadQuerySetWin32StartAddress*/, &start, sizeof(start), nullptr) == 0) {
                s.start_addr = reinterpret_cast<uintptr_t>(start);
            }
        }
        PWSTR wdesc = nullptr;
        if (SUCCEEDED(GetThreadDescription(ht, &wdesc)) && wdesc) {
            if (wdesc[0] != L'\0') {
                char u8[96]{};
                WideCharToMultiByte(CP_UTF8, 0, wdesc, -1, u8, sizeof(u8), nullptr, nullptr);
                s.name = u8;
                if (g_cfg.pin_hot_threads_to_pcores &&
                    (s.name == "[App]Game" || s.name == "SynergisticDispatcherTask" ||
                     s.name == "KIDSTaskScheduler0" || s.name == "ExecuteCommandListsThread")) {
                    pin_tid_to_pcores(s.tid, nullptr, s.name.c_str());
                }
            }
            LocalFree(wdesc);
        }
        // Only take a single ~50us RIP sample for heavy CPU threads (>1000ms in interval)
        if (s.delta_ms >= 1000.0) {
            if (SuspendThread(ht) != static_cast<DWORD>(-1)) {
                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(ht, &ctx)) {
                    s.live_rip = static_cast<uintptr_t>(ctx.Rip);
                }
                ResumeThread(ht);
            }
        }
        CloseHandle(ht);
    }
}

// ---------- Summary Writer (Log + JSON) ----------
int64_t g_window_start_qpc = 0;

void dump_summary(const char* reason, bool write_json) noexcept {
    FrameSummary fs{};
    PsoBucket pg{}, pc{}, ps{};
    AcquireSRWLockShared(&g_stats_lock);
    fs = g_frame_win.compute();
    pg = g_pso_gfx;
    pc = g_pso_cmp;
    ps = g_pso_stream;
    ReleaseSRWLockShared(&g_stats_lock);

    const double wall_s = qpc_to_ms(qpc_now() - g_window_start_qpc) / 1000.0;

    DWORD handles_now = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles_now);
    const int64_t handles_delta = static_cast<int64_t>(handles_now) - static_cast<int64_t>(g_baseline_handles);

    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
    const double ws_mb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    const double commit_mb = static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0);

    double vram_use_mb = -1.0, vram_budget_mb = -1.0;
    if (IDXGIAdapter3* ad3 = g_primary_adapter3.load(std::memory_order_acquire)) {
        DXGI_QUERY_VIDEO_MEMORY_INFO vmi{};
        if (SUCCEEDED(ad3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vmi))) {
            vram_use_mb = static_cast<double>(vmi.CurrentUsage) / (1024.0 * 1024.0);
            vram_budget_mb = static_cast<double>(vmi.Budget) / (1024.0 * 1024.0);
        }
    }

    uint32_t thread_cnt = 0;
    std::vector<ThreadCpuSample> top_threads;
    sample_top_threads(thread_cnt, top_threads);

    const uint64_t wait_get = g_waitable_get_calls.load(std::memory_order_relaxed);
    const uint64_t wait_cls = g_waitable_close_calls.load(std::memory_order_relaxed);
    const uint64_t wait_sup = g_waitable_suppressed_leaks.load(std::memory_order_relaxed);
    const uint64_t ods_a = g_ods_a_calls.load(std::memory_order_relaxed);
    const uint64_t ods_w = g_ods_w_calls.load(std::memory_order_relaxed);
    const uint64_t sprio = g_set_prio_calls.load(std::memory_order_relaxed);
    const uint64_t sprio_hi = g_set_prio_high_calls.load(std::memory_order_relaxed);
    const uint64_t sboost = g_set_boost_calls.load(std::memory_order_relaxed);
    const uint64_t vrr_rw = g_vrr_rewritten_presents.load(std::memory_order_relaxed);
    const uint64_t pso_lib = g_pso_lib_creates.load(std::memory_order_relaxed);

    logf("========== [SUMMARY: %s] wall=%.1fs frames=%llu ==========",
         reason, wall_s, static_cast<unsigned long long>(fs.frames));
    logf("  FPS: avg=%.1f (%.2fms) | 1%%low=%.1f (p99=%.2fms) | 0.1%%low=%.1f (p999=%.2fms) | p50=%.2fms p95=%.2fms max=%.2fms",
         fs.avg_fps, fs.avg_ms, fs.low1_fps, fs.p99_ms, fs.low01_fps, fs.p999_ms, fs.p50_ms, fs.p95_ms, fs.max_ms);
    logf("  Hitches: >=33ms:%llu >=50ms:%llu >=100ms:%llu | Present: avg=%.2fms max=%.2fms si=[0:%llu 1:%llu 2+:%llu] tearing=%llu vrr_rw=%llu",
         static_cast<unsigned long long>(fs.hitches_33ms),
         static_cast<unsigned long long>(fs.hitches_50ms),
         static_cast<unsigned long long>(fs.hitches_100ms),
         fs.present_avg_ms, fs.present_max_ms,
         static_cast<unsigned long long>(fs.sync_hist[0]),
         static_cast<unsigned long long>(fs.sync_hist[1]),
         static_cast<unsigned long long>(fs.sync_hist[2]),
         static_cast<unsigned long long>(fs.tearing_frames),
         static_cast<unsigned long long>(vrr_rw));
    logf("  Lockstep CLOCK(v302=%d): ticks/frame avg=%.3f hist=[0:%llu 1:%llu 2:%llu 3+:%llu] | Pacing(en=%d online=%d p1=%.3f p2=%.3f)",
         g_clock_hook_active.load(std::memory_order_relaxed) ? 1 : 0,
         fs.avg_clock_ticks,
         static_cast<unsigned long long>(fs.clock_hist[0]),
         static_cast<unsigned long long>(fs.clock_hist[1]),
         static_cast<unsigned long long>(fs.clock_hist[2]),
         static_cast<unsigned long long>(fs.clock_hist[3]),
         g_cfg.enable_adaptive_pacing ? 1 : 0,
         g_pacing_online_suspended.load(std::memory_order_relaxed) ? 1 : 0,
         static_cast<double>(g_p1_last_r.load(std::memory_order_relaxed)),
         static_cast<double>(g_p2_last_r.load(std::memory_order_relaxed)));
    logf("  PSO: gfx=%llu(tot=%.1fms max=%.1fms >=1ms:%llu >=10ms:%llu) cmp=%llu(tot=%.1fms max=%.1fms >=1ms:%llu) strm=%llu(tot=%.1fms max=%.1fms) lib=%llu | Cache(hit=%llu miss=%llu stored=%llu fail=%llu)",
         static_cast<unsigned long long>(pg.calls), pg.total_ms, pg.max_ms,
         static_cast<unsigned long long>(pg.ge_1ms), static_cast<unsigned long long>(pg.ge_10ms),
         static_cast<unsigned long long>(pc.calls), pc.total_ms, pc.max_ms,
         static_cast<unsigned long long>(pc.ge_1ms),
         static_cast<unsigned long long>(ps.calls), ps.total_ms, ps.max_ms,
         static_cast<unsigned long long>(pso_lib),
         static_cast<unsigned long long>(g_pso_cache.hits()),
         static_cast<unsigned long long>(g_pso_cache.misses()),
         static_cast<unsigned long long>(g_pso_cache.stored()),
         static_cast<unsigned long long>(g_pso_cache.store_fails()));
    logf("  OS/Win32: handles=%lu(delta=%+lld) winmain_waits=%llu rpa=%llu | SetPrio=%llu(high=%llu clamped=%llu) Boost=%llu | XGI(calls=%llu %.2f->%.2f) GPU_RCO(ticks=%llu ssrHalf=%llu)",
         static_cast<unsigned long>(handles_now), static_cast<long long>(handles_delta),
         static_cast<unsigned long long>(g_winmain_idle_waits.load(std::memory_order_relaxed)),
         static_cast<unsigned long long>(g_rpa_calls),
         static_cast<unsigned long long>(sprio), static_cast<unsigned long long>(sprio_hi),
         static_cast<unsigned long long>(g_set_prio_clamped_calls.load(std::memory_order_relaxed)),
         static_cast<unsigned long long>(sboost),
         static_cast<unsigned long long>(g_gi_scale_calls.load(std::memory_order_relaxed)),
         static_cast<double>(g_gi_last_in.load(std::memory_order_relaxed)),
         static_cast<double>(g_gi_last_out.load(std::memory_order_relaxed)),
         static_cast<unsigned long long>(g_gpu_opt.ticks()),
         static_cast<unsigned long long>(g_gpu_opt.ssr_half_writes()));
    {
        const uint64_t pcm_l = g_pcm.lookups();
        const uint64_t pcm_h = g_pcm.hits();
        const uint64_t cbu_u = g_cbu.uploads();
        const uint64_t cbu_s = g_cbu.skipped();
        const uint64_t srt_t = g_srt.tables();
        const uint64_t srt_h = g_srt.hits();
        if (pcm_l > 0 || cbu_u > 0 || srt_t > 0) {
            logf("  Dispatcher: PCM(hit=%llu/%llu %.1f%%) | CBU(skip=%llu/%llu %.1f%% saved=%.1fMB tblHit=%llu) | SRT(hit=%llu/%llu %.1f%% descs=%llu cuts=%llu)",
                 static_cast<unsigned long long>(pcm_h), static_cast<unsigned long long>(pcm_l),
                 pcm_l ? (100.0 * static_cast<double>(pcm_h) / static_cast<double>(pcm_l)) : 0.0,
                 static_cast<unsigned long long>(cbu_s), static_cast<unsigned long long>(cbu_u),
                 cbu_u ? (100.0 * static_cast<double>(cbu_s) / static_cast<double>(cbu_u)) : 0.0,
                 static_cast<double>(g_cbu.skipped_bytes()) / (1024.0 * 1024.0),
                 static_cast<unsigned long long>(g_cbu.tbl_hits()),
                 static_cast<unsigned long long>(srt_h), static_cast<unsigned long long>(srt_t),
                 srt_t ? (100.0 * static_cast<double>(srt_h) / static_cast<double>(srt_t)) : 0.0,
                 static_cast<unsigned long long>(g_srt.hit_descs()),
                 static_cast<unsigned long long>(g_srt.cuts()));
        }
        const auto ds = g_dx12_opt.snapshot_stats();
        if (ds.barrier_in_calls > 0 || ds.pso_calls > 0 || ds.rs_calls > 0 || ds.rt_calls > 0) {
            const double b_red = ds.barrier_in_calls
                                     ? (100.0 * static_cast<double>(ds.barrier_in_calls - ds.barrier_out_calls) /
                                        static_cast<double>(ds.barrier_in_calls))
                                     : 0.0;
            const double p_red = ds.pso_calls
                                     ? (100.0 * static_cast<double>(ds.pso_deduped) /
                                        static_cast<double>(ds.pso_calls))
                                     : 0.0;
            const double rs_red = ds.rs_calls
                                      ? (100.0 * static_cast<double>(ds.rs_deduped) /
                                         static_cast<double>(ds.rs_calls))
                                      : 0.0;
            const double rt_red = ds.rt_calls
                                      ? (100.0 * static_cast<double>(ds.rt_deduped) /
                                         static_cast<double>(ds.rt_calls))
                                      : 0.0;
            const double ms_red = ds.misc_state_calls
                                      ? (100.0 * static_cast<double>(ds.misc_state_deduped) /
                                         static_cast<double>(ds.misc_state_calls))
                                      : 0.0;
            logf("  DX12_OPT: Barriers(%llu->%llu -%.1f%% uav=%llu fold=%llu) | Dedup: PSO=%.1f%%(%llu) RS=%.1f%%(%llu) RT=%.1f%%(%llu) Misc=%.1f%%(%llu) | ZeroSkip=%llu",
                 static_cast<unsigned long long>(ds.barrier_in_calls),
                 static_cast<unsigned long long>(ds.barrier_out_calls), b_red,
                 static_cast<unsigned long long>(ds.uav_deduped),
                 static_cast<unsigned long long>(ds.trans_collapsed),
                 p_red, static_cast<unsigned long long>(ds.pso_deduped),
                 rs_red, static_cast<unsigned long long>(ds.rs_deduped),
                 rt_red, static_cast<unsigned long long>(ds.rt_deduped),
                 ms_red, static_cast<unsigned long long>(ds.misc_state_deduped),
                 static_cast<unsigned long long>(ds.zero_work_skipped));
        }
    }
    logf("  Mem/Threads: threads=%u RAM_WS=%.0fMB Commit=%.0fMB VRAM=%.0f/%.0fMB",
         thread_cnt, ws_mb, commit_mb, vram_use_mb, vram_budget_mb);

    if (!top_threads.empty()) {
        for (const auto& t : top_threads) {
            const std::string s_addr = format_code_addr(t.start_addr);
            const std::string r_addr = t.live_rip ? format_code_addr(t.live_rip) : "-";
            logf("  HotThread tid=%lu cpu=%.0fms p=%d start=%s rip=%s%s%s",
                 static_cast<unsigned long>(t.tid), t.delta_ms, t.prio,
                 s_addr.c_str(), r_addr.c_str(),
                 t.name.empty() ? "" : " name=", t.name.c_str());
        }
    }

    if (write_json && g_plugin_dir[0] != L'\0') {
        wchar_t jpath[MAX_PATH]{};
        std::swprintf(jpath, MAX_PATH, L"%ls\\Nioh3PerfOpt_summary.json", g_plugin_dir);
        FILE* f = _wfopen(jpath, L"wb");
        if (f) {
            std::fprintf(f,
                         "{\n"
                         "  \"reason\": \"%s\",\n"
                         "  \"wall_s\": %.2f,\n"
                         "  \"fixes\": {\"waitable_leak\": %d, \"suppress_ods\": %d, \"bg_starvation\": %d, \"vrr_tearing\": %d},\n"
                         "  \"fps\": {\"frames\": %llu, \"avg\": %.2f, \"low1\": %.2f, \"low01\": %.2f, \"avg_ms\": %.3f, \"p50_ms\": %.3f, \"p95_ms\": %.3f, \"p99_ms\": %.3f, \"p999_ms\": %.3f, \"max_ms\": %.3f},\n"
                         "  \"hitches\": {\"ge_33ms\": %llu, \"ge_50ms\": %llu, \"ge_100ms\": %llu},\n"
                         "  \"present\": {\"avg_ms\": %.3f, \"max_ms\": %.3f, \"si0\": %llu, \"si1\": %llu, \"si2p\": %llu, \"tearing\": %llu, \"vrr_rewritten\": %llu},\n"
                         "  \"clock\": {\"active\": %d, \"avg_ticks\": %.3f, \"h0\": %llu, \"h1\": %llu, \"h2\": %llu, \"h3p\": %llu},\n"
                         "  \"pso\": {\"gfx_calls\": %llu, \"gfx_ms\": %.2f, \"gfx_max_ms\": %.2f, \"gfx_ge1ms\": %llu, \"gfx_ge10ms\": %llu, \"cmp_calls\": %llu, \"cmp_ms\": %.2f, \"cmp_max_ms\": %.2f, \"strm_calls\": %llu, \"strm_ms\": %.2f, \"lib_creates\": %llu},\n"
                         "  \"os\": {\"handles\": %lu, \"handles_delta\": %lld, \"waitable_get\": %llu, \"waitable_close\": %llu, \"suppressed_leaks\": %llu, \"ods_a\": %llu, \"ods_w\": %llu, \"set_prio\": %llu, \"set_prio_high\": %llu, \"set_boost\": %llu},\n"
                         "  \"mem\": {\"threads\": %u, \"ws_mb\": %.1f, \"commit_mb\": %.1f, \"vram_use_mb\": %.1f, \"vram_budget_mb\": %.1f}\n"
                         "}\n",
                         reason, wall_s,
                         g_cfg.fix_waitable_handle_leak ? 1 : 0,
                         g_cfg.suppress_debug_string_spam ? 1 : 0,
                         g_cfg.prevent_background_starvation ? 1 : 0,
                         g_cfg.force_allow_tearing_vrr ? 1 : 0,
                         static_cast<unsigned long long>(fs.frames), fs.avg_fps, fs.low1_fps, fs.low01_fps,
                         fs.avg_ms, fs.p50_ms, fs.p95_ms, fs.p99_ms, fs.p999_ms, fs.max_ms,
                         static_cast<unsigned long long>(fs.hitches_33ms),
                         static_cast<unsigned long long>(fs.hitches_50ms),
                         static_cast<unsigned long long>(fs.hitches_100ms),
                         fs.present_avg_ms, fs.present_max_ms,
                         static_cast<unsigned long long>(fs.sync_hist[0]),
                         static_cast<unsigned long long>(fs.sync_hist[1]),
                         static_cast<unsigned long long>(fs.sync_hist[2]),
                         static_cast<unsigned long long>(fs.tearing_frames),
                         static_cast<unsigned long long>(vrr_rw),
                         g_clock_hook_active.load(std::memory_order_relaxed) ? 1 : 0, fs.avg_clock_ticks,
                         static_cast<unsigned long long>(fs.clock_hist[0]),
                         static_cast<unsigned long long>(fs.clock_hist[1]),
                         static_cast<unsigned long long>(fs.clock_hist[2]),
                         static_cast<unsigned long long>(fs.clock_hist[3]),
                         static_cast<unsigned long long>(pg.calls), pg.total_ms, pg.max_ms,
                         static_cast<unsigned long long>(pg.ge_1ms), static_cast<unsigned long long>(pg.ge_10ms),
                         static_cast<unsigned long long>(pc.calls), pc.total_ms, pc.max_ms,
                         static_cast<unsigned long long>(ps.calls), ps.total_ms,
                         static_cast<unsigned long long>(pso_lib),
                         static_cast<unsigned long>(handles_now), static_cast<long long>(handles_delta),
                         static_cast<unsigned long long>(wait_get), static_cast<unsigned long long>(wait_cls),
                         static_cast<unsigned long long>(wait_sup),
                         static_cast<unsigned long long>(ods_a), static_cast<unsigned long long>(ods_w),
                         static_cast<unsigned long long>(sprio), static_cast<unsigned long long>(sprio_hi),
                         static_cast<unsigned long long>(sboost),
                         thread_cnt, ws_mb, commit_mb, vram_use_mb, vram_budget_mb);
            std::fclose(f);
        }
    }
}

void reset_benchmark_window() noexcept {
    AcquireSRWLockExclusive(&g_stats_lock);
    g_frame_win.reset();
    g_pso_gfx.reset();
    g_pso_cmp.reset();
    g_pso_stream.reset();
    ReleaseSRWLockExclusive(&g_stats_lock);
    g_window_start_qpc = qpc_now();
    g_hitch_log_count.store(0, std::memory_order_relaxed);
    logf("********** [BENCHMARK WINDOW RESET via F10] **********");
}

// ---------- Background Monitor Thread ----------
std::atomic<bool> g_stop_worker{false};
HANDLE g_worker_thread = nullptr;

DWORD WINAPI XRayWorker(LPVOID) {
    if (g_plugin_dir[0] != L'\0') {
        wchar_t out_path[MAX_PATH]{};
        std::swprintf(out_path, MAX_PATH, L"%ls\\Nioh3PerfOpt_profile.txt", g_plugin_dir);
        logf("[XRAY] Starting 5-second 200Hz stack-walk flamegraph capture (F9)...");
        std::string summary;
        const bool ok = XRayProfiler::run_capture(out_path, 5000u, 5u, summary);
        logf("[XRAY] Capture %s (%s) -> Nioh3PerfOpt_profile.txt", ok ? "COMPLETE" : "FAILED", summary.c_str());
    }
    g_xray_running.store(false, std::memory_order_release);
    return 0;
}

DWORD WINAPI MonitorWorker(LPVOID) {
    bool prev_f8 = false;
    bool prev_f9 = false;
    bool prev_f10 = false;
    bool prev_f11 = false;
    int64_t last_summary = qpc_now();
    int64_t last_pso_flush = qpc_now();

    while (!g_stop_worker.load(std::memory_order_relaxed)) {
        Sleep(100);
        if (g_stop_worker.load(std::memory_order_relaxed)) break;

        const bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
        if (f8 && !prev_f8 && g_plugin_dir[0] != L'\0') {
            wchar_t gx_path[MAX_PATH]{};
            std::swprintf(gx_path, MAX_PATH, L"%ls\\Nioh3PerfOpt_gpu_xray.txt", g_plugin_dir);
            if (g_gpu_xray.start_capture(gx_path)) {
                logf("[GPU_XRAY] Starting 60-frame DX12 GPU Architectural X-Ray capture (F8)...");
            }
            wchar_t ts_path[MAX_PATH]{};
            std::swprintf(ts_path, MAX_PATH, L"%ls\\Nioh3PerfOpt_gpu_passes.txt", g_plugin_dir);
            if (g_gpu_ts.arm(ts_path)) {
                logf("[GPU_TS] Armed RTX Hardware GPU Timestamp Pass Profiler (F8 -> Nioh3PerfOpt_gpu_passes.txt)...");
            } else {
                logf("[GPU_TS] Arm skipped (busy or Direct queue/device not ready)");
            }
        }
        prev_f8 = f8;

        const bool f9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
        if (f9 && !prev_f9) {
            bool expected = false;
            if (g_xray_running.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                if (HANDLE xt = CreateThread(nullptr, 0, &XRayWorker, nullptr, 0, nullptr)) {
                    CloseHandle(xt);
                } else {
                    g_xray_running.store(false, std::memory_order_release);
                }
            }
        }
        prev_f9 = f9;

        const bool f10 = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
        if (f10 && !prev_f10) reset_benchmark_window();
        prev_f10 = f10;

        const bool f11 = (GetAsyncKeyState(VK_F11) & 0x8000) != 0;
        if (f11 && !prev_f11) dump_summary("HOTKEY_F11", true);
        prev_f11 = f11;

        if (g_cfg.enable_pso_disk_cache && g_pso_cache.is_ready()) {
            const double since_flush_s = qpc_to_ms(qpc_now() - last_pso_flush) / 1000.0;
            if (since_flush_s >= 45.0) {
                last_pso_flush = qpc_now();
                size_t saved = 0;
                if (g_pso_cache.flush_to_disk(saved)) {
                    logf("[PSO CACHE] Periodic flush saved %.2f MB (stored=%llu)",
                         static_cast<double>(saved) / (1024.0 * 1024.0),
                         static_cast<unsigned long long>(g_pso_cache.stored()));
                }
            }
        }

        if (g_cfg.telemetry_enabled) {
            const double since_s = qpc_to_ms(qpc_now() - last_summary) / 1000.0;
            if (since_s >= static_cast<double>(g_cfg.summary_interval_sec)) {
                last_summary = qpc_now();
                dump_summary("PERIODIC", true);
            }
        }
    }
    return 0;
}

void install_iat_hooks() noexcept {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return;

    auto try_patch = [&](const char* dll, const char* fn, void* detour, void** orig) -> bool {
        const bool ok = patch_iat(exe, dll, fn, detour, orig);
        if (ok) logf("[IAT] Hooked %s!%s (orig=%p)", dll ? dll : "*", fn, orig ? *orig : nullptr);
        return ok;
    };

    // Streamline interposer (primary import in Nioh3.exe v3.0.2.0) + fallback native DLLs
    if (!try_patch("sl.interposer.dll", "D3D12CreateDevice", reinterpret_cast<void*>(&DetourD3D12CreateDevice),
                   reinterpret_cast<void**>(&g_orig_d3d12_create_device))) {
        try_patch("d3d12.dll", "D3D12CreateDevice", reinterpret_cast<void*>(&DetourD3D12CreateDevice),
                  reinterpret_cast<void**>(&g_orig_d3d12_create_device));
    }
    if (!try_patch("sl.interposer.dll", "CreateDXGIFactory", reinterpret_cast<void*>(&DetourCreateDXGIFactory),
                   reinterpret_cast<void**>(&g_orig_create_dxgi_factory))) {
        try_patch("dxgi.dll", "CreateDXGIFactory", reinterpret_cast<void*>(&DetourCreateDXGIFactory),
                  reinterpret_cast<void**>(&g_orig_create_dxgi_factory));
    }
    if (!try_patch("sl.interposer.dll", "CreateDXGIFactory1", reinterpret_cast<void*>(&DetourCreateDXGIFactory1),
                   reinterpret_cast<void**>(&g_orig_create_dxgi_factory1))) {
        try_patch("dxgi.dll", "CreateDXGIFactory1", reinterpret_cast<void*>(&DetourCreateDXGIFactory1),
                  reinterpret_cast<void**>(&g_orig_create_dxgi_factory1));
    }
    if (!try_patch("sl.interposer.dll", "CreateDXGIFactory2", reinterpret_cast<void*>(&DetourCreateDXGIFactory2),
                   reinterpret_cast<void**>(&g_orig_create_dxgi_factory2))) {
        try_patch("dxgi.dll", "CreateDXGIFactory2", reinterpret_cast<void*>(&DetourCreateDXGIFactory2),
                  reinterpret_cast<void**>(&g_orig_create_dxgi_factory2));
    }

    // Kernel32 OS/Win32 hooks
    try_patch("KERNEL32.dll", "OutputDebugStringA", reinterpret_cast<void*>(&DetourOutputDebugStringA),
              reinterpret_cast<void**>(&g_orig_ods_a));
    try_patch("KERNEL32.dll", "OutputDebugStringW", reinterpret_cast<void*>(&DetourOutputDebugStringW),
              reinterpret_cast<void**>(&g_orig_ods_w));
    try_patch("KERNEL32.dll", "SetThreadPriority", reinterpret_cast<void*>(&DetourSetThreadPriority),
              reinterpret_cast<void**>(&g_orig_set_thread_prio));
    try_patch("KERNEL32.dll", "SetThreadPriorityBoost", reinterpret_cast<void*>(&DetourSetThreadPriorityBoost),
              reinterpret_cast<void**>(&g_orig_set_thread_boost));
    try_patch("KERNEL32.dll", "CloseHandle", reinterpret_cast<void*>(&DetourCloseHandle),
              reinterpret_cast<void**>(&g_orig_close_handle));
    try_patch("USER32.dll", "PeekMessageW", reinterpret_cast<void*>(&DetourPeekMessageW),
              reinterpret_cast<void**>(&g_orig_peek_msg_w));
    try_patch("USER32.dll", "PeekMessageA", reinterpret_cast<void*>(&DetourPeekMessageA),
              reinterpret_cast<void**>(&g_orig_peek_msg_a));
}

void install_clock_observer() noexcept {
    if (!g_cfg.log_lockstep_clock) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    if (!pin::clock_v302.match(base)) {
        logf("[CLOCK] v3.0.2.0 pin mismatch at RVA=0x%llX — skipping read-only CLOCK observer",
             static_cast<unsigned long long>(pin::clock_v302.rva));
        return;
    }
    auto res = safetyhook::MidHook::create(reinterpret_cast<void*>(base + pin::clock_v302.rva),
                                           &on_game_clock_tick);
    if (res) {
        g_clock_hook = std::move(*res);
        g_clock_hook_active.store(true, std::memory_order_release);
        logf("[CLOCK] Read-only 120Hz lockstep observer hooked @ 0x%llX (RVA=0x%llX)",
             static_cast<unsigned long long>(base + pin::clock_v302.rva),
             static_cast<unsigned long long>(pin::clock_v302.rva));
    } else {
        logf("[CLOCK] MidHook create failed");
    }
}

} // namespace

extern "C" __declspec(dllexport) bool nioh3_plugin_initialize(const Nioh3PluginInitializeParam* param) {
    QueryPerformanceFrequency(&g_qpc_freq);
    g_start_qpc = qpc_now();
    g_window_start_qpc = g_start_qpc;
    GetProcessHandleCount(GetCurrentProcess(), &g_baseline_handles);

    init_paths_and_log();
    logf("================================================================");
    logf("Nioh3PerfOpt v1.5 initializing (Preset=%s | Lossless DX12 State Dedup v2 + Barrier Coalescer + 378 CPU Patches + RTX Pass Profiler)",
         g_cfg.preset_name.c_str());
    if (param) {
        logf("Loader API=%u | Game=%s (%u.%u.%u.%u)",
             param->loader_api_version,
             param->game_version_string ? param->game_version_string : "unknown",
             param->game_version_major, param->game_version_minor,
             param->game_version_patch, param->game_version_build);
    }
    logf("Config: Telemetry=%d Interval=%us Hitch>=%.1fms ClockObs=%d | Fixes: BgStarve=%d Vrr=%d PCore=%d MsgSpin=%d PsoCache=%d | Deep: Atomic=%d AtomicExt=%d WcUp=%d Spin=%d Esm=%d Vec4=%d RPA=%d AABB=%d Gallop=%d GiScale=%.2f PCM=%d CBU=%d SRT=%d Pacing=%d",
         g_cfg.telemetry_enabled ? 1 : 0, g_cfg.summary_interval_sec, g_cfg.hitch_threshold_ms,
         g_cfg.log_lockstep_clock ? 1 : 0,
         g_cfg.prevent_background_starvation ? 1 : 0,
         g_cfg.force_allow_tearing_vrr ? 1 : 0,
         g_cfg.pin_hot_threads_to_pcores ? 1 : 0,
         g_cfg.kill_winmain_message_spin ? 1 : 0,
         g_cfg.enable_pso_disk_cache ? 1 : 0,
         g_cfg.fix_atomic_load_stalls ? 1 : 0,
         g_cfg.fix_atomic_load_stalls_ext ? 1 : 0,
         g_cfg.fix_wc_upload_rmw ? 1 : 0,
         g_cfg.fix_spin_backoff ? 1 : 0,
         g_cfg.optimize_shadow_esm ? 1 : 0,
         g_cfg.patch_vec4_sse ? 1 : 0,
         g_cfg.optimize_render_params_assign ? 1 : 0,
         g_cfg.optimize_obb_to_aabb ? 1 : 0,
         g_cfg.optimize_draw_list_gallop ? 1 : 0,
         static_cast<double>(g_cfg.gi_gather_scale),
         g_cfg.enable_pso_lookup_memo ? 1 : 0,
         g_cfg.enable_cbv_upload_dedup ? 1 : 0,
         g_cfg.enable_srv_table_reuse ? 1 : 0,
         g_cfg.enable_adaptive_pacing ? 1 : 0);
    logf("Baseline process handles: %lu | Hotkeys: F8=GPU X-Ray + RTX Timestamp Pass Profile, F9=5s CPU X-Ray, F10=Reset window, F11=Dump snapshot",
         static_cast<unsigned long>(g_baseline_handles));

    log_cpu_topology();
    install_iat_hooks();
    apply_v302_byte_patches();
    install_w6_spin_hook();
    install_rpa_hook();
    install_cpu_math_hooks();
    install_gpu_render_hooks();
    install_gi_scale_hook();
    install_dispatcher_hooks();
    install_adaptive_pacing_hooks();
    install_clock_observer();

    g_worker_thread = CreateThread(nullptr, 0, &MonitorWorker, nullptr, 0, nullptr);
    logf("Nioh3PerfOpt v1.5 initialized cleanly.");
    return true;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self_mod = mod;
        DisableThreadLibraryCalls(mod);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_stop_worker.store(true, std::memory_order_release);
        if (g_worker_thread) {
            WaitForSingleObject(g_worker_thread, 400);
            CloseHandle(g_worker_thread);
            g_worker_thread = nullptr;
        }
        if (g_cfg.enable_pso_disk_cache && g_pso_cache.is_ready()) {
            size_t saved = 0;
            if (g_pso_cache.flush_to_disk(saved)) {
                logf("[PSO CACHE] Exit flush saved %.2f MB (stored=%llu)",
                     static_cast<double>(saved) / (1024.0 * 1024.0),
                     static_cast<unsigned long long>(g_pso_cache.stored()));
            }
        }
        if (g_log_file != INVALID_HANDLE_VALUE) {
            dump_summary("EXIT", true);
            CloseHandle(g_log_file);
            g_log_file = INVALID_HANDLE_VALUE;
        }
    }
    return TRUE;
}
