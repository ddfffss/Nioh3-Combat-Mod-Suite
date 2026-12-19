// Offline unit tests for Nioh3PerfOpt (stats math, INI parser, multi-vtable hook, v3.0.2.0 CLOCK pin).
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "config.hpp"
#include "cpu_math_opt.hpp"
#include "dispatcher_opt.hpp"
#include "dx12_gpu_opt.hpp"
#include "gpu_timestamp.hpp"
#include "gpu_xray.hpp"
#include "lockstep.hpp"
#include "perf_stats.hpp"
#include "pins.hpp"
#include "pso_cache.hpp"
#include "v302_byte_patches.hpp"
#include "vtable_hook.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::printf("FAIL: %s\n", name);
    }
}

bool approx_eq(double a, double b, double eps = 0.05) {
    return std::fabs(a - b) <= eps;
}

// Dummy COM-style classes to verify multi-vtable slot hook dispatch & idempotency
struct IDummy {
    virtual ~IDummy() = default;
    virtual int STDMETHODCALLTYPE Add(int x) = 0;
};

struct DummyA final : IDummy {
    int STDMETHODCALLTYPE Add(int x) override { return x + 10; }
};

struct DummyB final : IDummy {
    int STDMETHODCALLTYPE Add(int x) override { return x + 200; }
};

using FnAdd = int(STDMETHODCALLTYPE*)(IDummy*, int);
perfopt::VtableSlotHook<FnAdd> g_dummy_hook{};
int g_detour_calls = 0;

int STDMETHODCALLTYPE DetourAdd(IDummy* self, int x) {
    ++g_detour_calls;
    auto orig = g_dummy_hook.resolve_original(self);
    return orig(self, x) + 1;
}

void test_stats() {
    perfopt::FrameMetricsWindow win(1024);
    // 990 frames at 10.0ms (100 FPS) + 9 frames at 40.0ms + 1 frame at 120.0ms
    for (int i = 0; i < 990; ++i) win.record_frame(10.0, 0.5, 0, true, 1);
    for (int i = 0; i < 9; ++i) win.record_frame(40.0, 1.5, 1, false, 2);
    win.record_frame(120.0, 2.0, 1, false, 3);

    const auto s = win.compute();
    check(s.frames == 1000, "frames == 1000");
    check(approx_eq(s.avg_ms, 10.38, 0.01), "avg_ms == 10.38");
    check(approx_eq(s.p50_ms, 10.0, 0.01), "p50_ms == 10.0");
    check(approx_eq(s.max_ms, 120.0, 0.01), "max_ms == 120.0");
    // Slowest 1% (10 frames) = 9*40 + 120 = 480 => avg 48ms => 20.833 FPS
    check(approx_eq(s.low1_fps, 1000.0 / 48.0, 0.1), "low1_fps == 20.83");
    // Slowest 0.1% (1 frame) = 120ms => 8.333 FPS
    check(approx_eq(s.low01_fps, 1000.0 / 120.0, 0.05), "low01_fps == 8.33");
    check(s.hitches_33ms == 10, "hitches_33ms == 10");
    check(s.hitches_50ms == 1, "hitches_50ms == 1");
    check(s.hitches_100ms == 1, "hitches_100ms == 1");
    check(s.sync_hist[0] == 990 && s.sync_hist[1] == 10 && s.sync_hist[2] == 0, "sync_hist");
    check(s.tearing_frames == 990, "tearing_frames");
    check(s.clock_hist[1] == 990 && s.clock_hist[2] == 9 && s.clock_hist[3] == 1, "clock_hist");
}

void test_config() {
    const auto def = perfopt::parse_ini_text(perfopt::default_ini_text());
    check(def.telemetry_enabled == true, "def telemetry_enabled");
    check(def.summary_interval_sec == 15, "def summary_interval_sec");
    check(approx_eq(def.hitch_threshold_ms, 33.0, 0.01), "def hitch_threshold_ms");
    check(def.fix_waitable_handle_leak == false, "def fix_waitable_handle_leak off");
    check(def.suppress_debug_string_spam == false, "def suppress_debug_string_spam off");
    check(def.prevent_background_starvation == true, "def prevent_background_starvation on");
    check(def.force_allow_tearing_vrr == true, "def force_allow_tearing_vrr on");
    check(def.pin_hot_threads_to_pcores == true, "def pin_hot_threads_to_pcores on");
    check(def.kill_winmain_message_spin == true, "def kill_winmain_message_spin on");
    check(def.enable_pso_disk_cache == true, "def enable_pso_disk_cache on");
    check(def.fix_atomic_load_stalls == true, "def fix_atomic_load_stalls on");
    check(def.fix_wc_upload_rmw == true, "def fix_wc_upload_rmw on");
    check(def.fix_spin_backoff == true, "def fix_spin_backoff on");
    check(def.optimize_shadow_esm == true, "def optimize_shadow_esm on");
    check(approx_eq(def.gi_gather_scale, 0.35, 0.01), "def gi_gather_scale 0.35");
    check(def.gpu.enabled && def.gpu.cloud_max_steps == 64 && def.gpu.ssr_half_res && def.gpu.skip_renew_filter,
          "def gpu Extreme-HQ native-res defaults");
    check(def.enable_pso_lookup_memo == true, "def enable_pso_lookup_memo on");
    check(def.enable_cbv_upload_dedup == true, "def enable_cbv_upload_dedup on");
    check(def.enable_srv_table_reuse == true, "def enable_srv_table_reuse on");
    check(def.enable_adaptive_pacing == true, "def enable_adaptive_pacing on");

    const auto custom = perfopt::parse_ini_text(
        "[Telemetry]\n"
        "Enabled=0 ; comment\n"
        "SummaryIntervalSec = 30\n"
        "HitchThresholdMs = 25.5\n"
        "[Fixes]\n"
        "FixWaitableHandleLeak=1\n"
        "SuppressDebugStringSpam=true\n"
        "PreventBackgroundStarvation=ON\n"
        "ForceAllowTearingVrr=1\n"
        "PinHotThreadsToPCores=0\n"
        "KillWinMainMessageSpin=0\n"
        "EnablePsoDiskCache=0\n");
    check(custom.telemetry_enabled == false, "custom telemetry off");
    check(custom.summary_interval_sec == 30, "custom interval 30");
    check(approx_eq(custom.hitch_threshold_ms, 25.5, 0.01), "custom hitch 25.5");
    check(custom.fix_waitable_handle_leak == true, "custom waitable on");
    check(custom.suppress_debug_string_spam == true, "custom ods on");
    check(custom.prevent_background_starvation == true, "custom bg on");
    check(custom.force_allow_tearing_vrr == true, "custom vrr on");
    check(custom.pin_hot_threads_to_pcores == false, "custom pin pcores off");
    check(custom.kill_winmain_message_spin == false, "custom kill msg spin off");
    check(custom.enable_pso_disk_cache == false, "custom pso cache off");

    // Verify 3 built-in presets + override semantics
    const auto p_pure = perfopt::parse_ini_text("[General]\nPreset=PureArch\n");
    check(p_pure.preset_name == "PureArch" && p_pure.enable_dx12_barrier_batching &&
              !p_pure.enable_dx12_state_dedup && approx_eq(p_pure.gi_gather_scale, 1.0, 0.001) &&
              !p_pure.gpu.enabled,
          "PureArch preset enables lossless CPU+DX12 only with 100% vanilla visuals");
    const auto p_bal = perfopt::parse_ini_text("[General]\nPreset=BalancedHQ\nGpuCloudMaxSteps=80\n");
    check(p_bal.preset_name == "BalancedHQ" && approx_eq(p_bal.gi_gather_scale, 0.50, 0.001) &&
              p_bal.gpu.enabled && p_bal.gpu.cloud_max_steps == 80 && !p_bal.gpu.skip_renew_filter,
          "BalancedHQ preset sets balanced native-res HQ and allows key overrides");
    const auto p_perf = perfopt::parse_ini_text("[General]\nPreset=Performance\n");
    check(p_perf.preset_name == "Performance" && approx_eq(p_perf.gpu.ssao_scale, 0.50, 0.001) &&
              approx_eq(p_perf.gpu.shadow_dist_scale, 0.70, 0.001) &&
              approx_eq(p_perf.gpu.fog_grid_scale, 0.60, 0.001),
          "Performance preset sets lighter SSAO, shadow distance, and fog grid");

    // Verify 1-line Preset substitution in default_ini_text() is NEVER clobbered by lines below
    std::string swapped_pure = perfopt::default_ini_text();
    const auto pos = swapped_pure.find("Preset=ExtremeHQ");
    check(pos != std::string::npos, "default_ini_text contains Preset=ExtremeHQ");
    if (pos != std::string::npos) {
        swapped_pure.replace(pos, std::string("Preset=ExtremeHQ").size(), "Preset=PureArch");
        const auto s_pure = perfopt::parse_ini_text(swapped_pure);
        check(s_pure.preset_name == "PureArch" && !s_pure.gpu.enabled && approx_eq(s_pure.gi_gather_scale, 1.0, 0.001),
              "1-line Preset=PureArch swap in default INI is not clobbered");
    }
}

void test_vtable_hook() {
    DummyA a;
    DummyB b;
    check(a.Add(5) == 15, "pre-hook DummyA");
    check(b.Add(5) == 205, "pre-hook DummyB");

    // Slot 1 is Add (slot 0 is virtual destructor)
    check(g_dummy_hook.install(&a, 1, &DetourAdd), "hook DummyA");
    check(g_dummy_hook.install(&a, 1, &DetourAdd), "hook DummyA idempotent");
    check(g_dummy_hook.install(&b, 1, &DetourAdd), "hook DummyB distinct vtable");

    IDummy* pa = &a;
    IDummy* pb = &b;
    check(pa->Add(5) == 16, "post-hook DummyA dispatches to DummyA orig + 1");
    check(pb->Add(5) == 206, "post-hook DummyB dispatches to DummyB orig + 1");
    check(g_detour_calls == 2, "detour called twice");
}

void test_pin_against_text_bin(const char* text_bin_path) {
    std::ifstream f(text_bin_path, std::ios::binary | std::ios::ate);
    check(f.is_open(), "open v3.0.2.0 text.bin");
    if (!f.is_open()) return;
    const auto sz = f.tellg();
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    f.read(reinterpret_cast<char*>(buf.data()), sz);
    // text.bin starts at RVA 0x1000
    const uintptr_t fake_base = reinterpret_cast<uintptr_t>(buf.data()) - 0x1000u;
    check(pin::clock_v302.match(fake_base), "CLOCK v3.0.2.0 pin matches text.bin at RVA 0x63BDD8");
    check(pin::gi_scale_v302.match(fake_base), "GiScaleLookup v3.0.2.0 pin matches text.bin at RVA 0x280E1C");
    check(pin::pso_find_v302.match(fake_base), "PsoCacheFindGfx v3.0.2.0 pin matches text.bin at RVA 0x11B100");
    check(pin::cbv_upload_v302.match(fake_base), "SynUploadCbvTable v3.0.2.0 pin matches text.bin at RVA 0x1185B0");
    check(pin::srv_flush_v302.match(fake_base), "SynFlushSrvTables v3.0.2.0 pin matches text.bin at RVA 0x118390");
    check(pin::p1_step_v302.match(fake_base), "P1 clock step v3.0.2.0 pin matches text.bin at RVA 0x63BE8A");
    check(pin::p2_step_v302.match(fake_base), "P2 main step v3.0.2.0 pin matches text.bin at RVA 0x5AA4B3");
    check(pin::online_v302.match(fake_base), "ONLINE check v3.0.2.0 pin matches text.bin at RVA 0x322480");
    check(pin::w6_wait_v302.match(fake_base), "W6 spin-wait v3.0.2.0 pin matches text.bin at RVA 0x87E14");
    check(pin::rpa_assign_v302.match(fake_base), "RPA RenderParamsAssign v3.0.2.0 pin matches text.bin at RVA 0x283AB0");
    check(pin::aabb_obb_v302.match(fake_base), "AABB ObbToAabb v3.0.2.0 pin matches text.bin at RVA 0x487E0");
    check(pin::draw_gallop_v302.match(fake_base), "DrawList gallop v3.0.2.0 pin matches text.bin at RVA 0x1004C1");
    check(pin::rco_apply_v302.match(fake_base), "GPU RCO1 RenderConfig v3.0.2.0 pin matches text.bin at RVA 0x6406FE");
    check(pin::ssr_quality_v302.match(fake_base), "GPU ApplySsrQuality v3.0.2.0 pin matches text.bin at RVA 0x2CA71F");
    size_t bp_ok = 0;
    for (const auto& s : perfopt::kV302BytePatches) {
        if (std::memcmp(reinterpret_cast<const void*>(fake_base + s.rva), s.orig, s.len) == 0) ++bp_ok;
    }
    check(bp_ok == (sizeof(perfopt::kV302BytePatches) / sizeof(perfopt::kV302BytePatches[0])) && bp_ok == 379,
          "all 379 v3.0.2.0 byte patch orig bytes match text.bin");
}

} // namespace

void test_pso_hash() {
    static const uint8_t vs1[] = {1, 2, 3, 4, 5, 6, 7, 8};
    static const uint8_t ps1[] = {9, 10, 11, 12};
    static const uint8_t ps2[] = {9, 10, 11, 13};
    D3D12_INPUT_ELEMENT_DESC el{};
    el.SemanticName = "POSITION";
    el.Format = DXGI_FORMAT_R32G32B32_FLOAT;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d1{};
    d1.pRootSignature = reinterpret_cast<ID3D12RootSignature*>(0x1111);
    d1.VS = {vs1, sizeof(vs1)};
    d1.PS = {ps1, sizeof(ps1)};
    d1.InputLayout = {&el, 1};
    d1.NumRenderTargets = 1;
    d1.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d2 = d1;
    d2.pRootSignature = reinterpret_cast<ID3D12RootSignature*>(0x9999); // transient ptr differs

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d3 = d1;
    d3.PS = {ps2, sizeof(ps2)}; // shader differs

    const auto h1 = perfopt::hash_gfx_pso_desc(d1);
    const auto h2 = perfopt::hash_gfx_pso_desc(d2);
    const auto h3 = perfopt::hash_gfx_pso_desc(d3);
    check(h1.lo == h2.lo && h1.hi == h2.hi, "pso hash ignores transient pRootSignature");
    check(h1.lo != h3.lo || h1.hi != h3.hi, "pso hash distinguishes shader bytecode");
}

void test_dispatcher_opt() {
    // 1. Test PsoLookupMemo hit, miss, and generation invalidation
    perfopt::PsoLookupMemo pcm;
    check(pcm.init(), "pcm init");
    alignas(16) uint8_t fake_cache[0x40]{};
    *reinterpret_cast<void**>(fake_cache + 0x00) = reinterpret_cast<void*>(0x1234);
    *reinterpret_cast<uint32_t*>(fake_cache + 0x28) = 10u; // count
    *reinterpret_cast<uint32_t*>(fake_cache + 0x34) = 64u; // cap

    uint8_t key[0x90]{};
    *reinterpret_cast<uint32_t*>(key) = 0xDEADBEEFu;
    key[8] = 0x55;
    int orig_calls = 0;
    auto fake_orig = [&](void*, uint8_t* k) -> bool {
        ++orig_calls;
        *reinterpret_cast<uint64_t*>(k + 0x88) = 0xCAFEBABE12345678ULL;
        return true;
    };
    check(pcm.find(fake_cache, key, true, fake_orig), "pcm miss populates");
    check(orig_calls == 1, "pcm miss called orig once");
    *reinterpret_cast<uint64_t*>(key + 0x88) = 0;
    check(pcm.find(fake_cache, key, true, fake_orig), "pcm hit succeeds");
    check(orig_calls == 1, "pcm hit did NOT call orig");
    check(*reinterpret_cast<uint64_t*>(key + 0x88) == 0xCAFEBABE12345678ULL, "pcm hit restored PSO*");
    // Bump generation count -> must invalidate and call orig again
    *reinterpret_cast<uint32_t*>(fake_cache + 0x28) = 11u;
    check(pcm.find(fake_cache, key, true, fake_orig), "pcm post-gen-change re-fetches");
    check(orig_calls == 2, "pcm invalidated on count change");

    // 2. Test CbvUploadDedup CBN skip + CBT table reuse
    perfopt::CbvUploadDedup cbu;
    std::vector<uint8_t> syn(0x1200, 0);
    uint8_t shadow_buf[64]{};
    shadow_buf[0] = 42;
    uint64_t stamps[16]{};
    uint32_t layout_entries[2] = {64u, 0u}; // size=64, slot=0
    uint8_t layout[0x50]{};
    *reinterpret_cast<uint32_t**>(layout + 0x38) = layout_entries;
    *reinterpret_cast<uint32_t*>(layout + 0x40) = 1u; // count
    *reinterpret_cast<uint32_t*>(layout + 0x44) = 1u; // n

    auto& tag = *reinterpret_cast<uint64_t*>(syn.data() + perfopt::CbvUploadDedup::kTag);
    auto& list = *reinterpret_cast<uint64_t*>(syn.data() + perfopt::CbvUploadDedup::kList);
    auto& stag = *reinterpret_cast<uint64_t*>(syn.data() + perfopt::CbvUploadDedup::kStagBase);
    tag = 100;
    list = 0xABCDEF00ULL;
    stag = 0x55550000ULL;
    *reinterpret_cast<uint64_t**>(syn.data() + perfopt::CbvUploadDedup::kRing + 0x30) = stamps;
    *reinterpret_cast<uint32_t*>(syn.data() + perfopt::CbvUploadDedup::kRing + 0x38) = 0u;
    *reinterpret_cast<uint32_t*>(syn.data() + perfopt::CbvUploadDedup::kRingInc) = 32u;
    *reinterpret_cast<uint64_t*>(syn.data() + perfopt::CbvUploadDedup::kRingGpu) = 0x100000ULL;
    *reinterpret_cast<uint8_t**>(syn.data() + perfopt::CbvUploadDedup::kShadow) = shadow_buf;
    *reinterpret_cast<uint32_t*>(syn.data() + perfopt::CbvUploadDedup::kSizes) = 64u;
    auto& mask = *reinterpret_cast<uint32_t*>(syn.data() + perfopt::CbvUploadDedup::kMask);

    int root_idx = 2;
    int upload_orig_calls = 0;
    uint64_t bound_handle = 0;
    auto orig_upload = [&](uint8_t* cc, int*, int, uint8_t*, uint64_t*) {
        ++upload_orig_calls;
        auto& cur = *reinterpret_cast<uint32_t*>(cc + perfopt::CbvUploadDedup::kRing + 0x44);
        stamps[cur] = tag;
        cur += 1;
    };
    auto bind_tbl = [&](uint64_t, uint32_t, uint64_t h) { bound_handle = h; };

    mask = 1u;
    cbu.handle_upload(syn.data(), &root_idx, 0, layout, nullptr, true, true, orig_upload, bind_tbl);
    check(upload_orig_calls == 1, "cbu first upload calls orig");

    // Second call with identical shadow bytes -> CBN clears dirty bit & CBT reuses GPU handle!
    mask = 1u;
    cbu.handle_upload(syn.data(), &root_idx, 0, layout, nullptr, true, true, orig_upload, bind_tbl);
    check(upload_orig_calls == 1, "cbu identical draw skipped orig via CBT");
    check(bound_handle == 0x100000ULL, "cbu bound cached GPU handle");
    check(cbu.skipped() == 1 && cbu.tbl_hits() == 1, "cbu counters incremented");

    // 3. Test SrvTableReuse (SRT) hit/miss on identical staging SRV descriptors
    perfopt::SrvTableReuse srt;
    std::vector<uint8_t> srv_syn(0x1200, 0);
    std::vector<uint8_t> staging_heap(0x4000, 0);
    uint64_t srv_stamps[64]{};
    // Put 2 descriptors (32B each) at stage 0 offset 0x70 * 32
    staging_heap[0x70 * 32 + 0] = 0xAA;
    staging_heap[0x70 * 32 + 32] = 0xBB;

    uint8_t srv_layout0[0x60]{};
    *reinterpret_cast<uint32_t*>(srv_layout0 + 0x48) = 2u; // n = 2 descriptors
    uint8_t* srv_layouts[8]{srv_layout0};

    *reinterpret_cast<uint64_t*>(srv_syn.data() + perfopt::SrvTableReuse::kTag) = 777;
    *reinterpret_cast<uint64_t*>(srv_syn.data() + perfopt::SrvTableReuse::kList) = 0xCAFE0000ULL;
    *reinterpret_cast<uint32_t*>(srv_syn.data() + perfopt::SrvTableReuse::kStagInc) = 32u;
    *reinterpret_cast<uint64_t*>(srv_syn.data() + perfopt::SrvTableReuse::kStagBase) =
        reinterpret_cast<uint64_t>(staging_heap.data());
    *reinterpret_cast<uint32_t*>(srv_syn.data() + perfopt::SrvTableReuse::kSrvStages) = 1u;
    *reinterpret_cast<uint32_t*>(srv_syn.data() + perfopt::SrvTableReuse::kSrvRoot) = 4u;
    auto& srv_dirty = *reinterpret_cast<uint32_t*>(srv_syn.data() + perfopt::SrvTableReuse::kSrvDirty);

    uint8_t* sring = srv_syn.data() + perfopt::SrvTableReuse::kSrvRing;
    *reinterpret_cast<uint32_t*>(sring + 0x18) = 32u;
    *reinterpret_cast<uint64_t*>(sring + 0x28) = 0x200000ULL;
    *reinterpret_cast<uint64_t**>(sring + 0x30) = srv_stamps;
    *reinterpret_cast<uint32_t*>(sring + 0x38) = 0u;

    int srv_orig_calls = 0;
    uint64_t srv_bound = 0;
    auto orig_srv = [&](uint8_t* cc, uint8_t**, uint64_t*) {
        ++srv_orig_calls;
        auto& cur = *reinterpret_cast<uint32_t*>(cc + perfopt::SrvTableReuse::kSrvRing + 0x44);
        srv_stamps[cur] = 777;
        srv_stamps[cur + 1] = 777;
        cur += 2;
        *reinterpret_cast<uint32_t*>(cc + perfopt::SrvTableReuse::kSrvDirty) &= ~1u;
    };
    auto bind_srv = [&](uint64_t, uint32_t, uint64_t h) { srv_bound = h; };

    srv_dirty = 1u;
    srt.handle_flush(srv_syn.data(), srv_layouts, nullptr, true, orig_srv, bind_srv);
    check(srv_orig_calls == 1, "srt first flush calls orig");

    // Second flush with identical staging SRVs -> reuses cached GPU handle without calling orig!
    srv_dirty = 1u;
    srt.handle_flush(srv_syn.data(), srv_layouts, nullptr, true, orig_srv, bind_srv);
    check(srv_orig_calls == 1, "srt identical SRV table skipped orig");
    check(srv_bound == 0x200000ULL, "srt bound cached SRV GPU handle");
    check(srt.hits() == 1 && srt.hit_descs() == 2, "srt hit counters incremented");

    // 4. Test AVX2 memeq_avx2 + hardware CRC32C srt_hash_crc32c
    uint8_t buf_a[160]{}, buf_b[160]{};
    for (size_t i = 0; i < sizeof(buf_a); ++i) buf_a[i] = buf_b[i] = static_cast<uint8_t>(i * 7u + 3u);
    check(perfopt::memeq_avx2(buf_a, buf_b, sizeof(buf_a)), "memeq_avx2 equal 160B");
    const uint64_t ch1 = perfopt::srt_hash_crc32c(buf_a, sizeof(buf_a));
    buf_b[159] ^= 1u;
    check(!perfopt::memeq_avx2(buf_a, buf_b, sizeof(buf_a)), "memeq_avx2 detects tail byte diff");
    buf_b[159] ^= 1u;
    buf_b[37] ^= 1u;
    check(!perfopt::memeq_avx2(buf_a, buf_b, sizeof(buf_a)), "memeq_avx2 detects mid AVX2 chunk diff");
    const uint64_t ch2 = perfopt::srt_hash_crc32c(buf_b, sizeof(buf_b));
    check(ch1 != 0 && ch1 != ch2, "srt_hash_crc32c distinguishes single-bit change");
}

void test_adaptive_pacing() {
    perfopt::PacingState st{};
    const int64_t qpf = 10000000LL; // 10 MHz
    // First tick -> passthrough 1.0
    check(approx_eq(st.update(10000000LL, qpf, 120, true), 1.0, 0.001), "pacing first tick == 1.0");
    // 10.0ms real frame at 120Hz cap -> nominal 8.333ms -> factor = 1.20
    check(approx_eq(st.update(10100000LL, qpf, 120, true), 1.20, 0.01), "pacing 10ms @ 120cap == 1.20x");
    // Online disabled -> returns 1.0 and resets
    check(approx_eq(st.update(10200000LL, qpf, 120, false), 1.0, 0.001), "pacing disabled -> 1.0");
    // 1.0 second of 96 FPS frames (10.4167ms each) must sum to ~1.0s simulated time
    perfopt::PacingState st2{};
    int64_t t = qpf;
    (void)st2.update(t, qpf, 120, true);
    double sim_sec = 0.0;
    for (int i = 0; i < 96; ++i) {
        t += qpf / 96;
        const float r = st2.update(t, qpf, 120, true);
        sim_sec += (1.0 / 120.0) * static_cast<double>(r);
    }
    check(approx_eq(sim_sec, 1.0, 0.01), "pacing 96fps @ 120cap conserves 1.00s real time");
}

void test_cpu_math_opt() {
    // 1. Verify ObbToAabb SSE2 matches exact 6-face projection and preserves W lanes
    alignas(16) float obb[20]{};
    obb[0] = 10.0f; obb[1] = -5.0f; obb[2] = 3.0f; obb[3] = 1.0f;      // center
    obb[4] = 0.6f;  obb[5] = -0.8f; obb[6] = 0.0f; obb[7] = 0.0f;      // axis_x
    obb[8] = 0.8f;  obb[9] =  0.6f; obb[10] = 0.0f; obb[11] = 0.0f;    // axis_y
    obb[12] = 0.0f; obb[13] = 0.0f; obb[14] = -1.0f; obb[15] = 0.0f;   // axis_z
    obb[16] = 2.0f; obb[17] = 3.0f; obb[18] = 4.0f;                    // hx, hy, hz
    alignas(16) float out[8]{0, 0, 0, 99.0f, 0, 0, 0, -77.0f};
    perfopt::obb_to_aabb_sse(reinterpret_cast<const uint8_t*>(obb), reinterpret_cast<uint8_t*>(out));
    // ex = |0.6|*2 + |0.8|*3 = 3.6; ey = |0.8|*2 + |0.6|*3 = 3.4; ez = |-1|*4 = 4.0
    check(approx_eq(out[0], 13.6, 1e-5) && approx_eq(out[1], -1.6, 1e-5) && approx_eq(out[2], 7.0, 1e-5),
          "obb_to_aabb_sse max exact");
    check(approx_eq(out[4], 6.4, 1e-5) && approx_eq(out[5], -8.4, 1e-5) && approx_eq(out[6], -1.0, 1e-5),
          "obb_to_aabb_sse min exact");
    check(out[3] == 99.0f && out[7] == -77.0f, "obb_to_aabb_sse preserves untouched W lanes");

    // 2. Verify DrawList galloping search matches binary search for run lengths 1, 2, 3, 7, 17, full-end
    struct FakeItem { uint8_t pad[0x18]; uint64_t key; };
    const uint32_t N = 40;
    std::vector<FakeItem> items(N);
    std::vector<const uint8_t*> ptrs(N);
    std::vector<const uint8_t* const*> arr(N);
    auto set_keys = [&](const std::vector<uint64_t>& ks) {
        for (uint32_t i = 0; i < N; ++i) {
            items[i].key = ks[i];
            ptrs[i] = reinterpret_cast<const uint8_t*>(&items[i]);
            arr[i] = &ptrs[i];
        }
    };
    // Pattern: 1x(10), 2x(20), 7x(30), 17x(40), 13x(50)
    std::vector<uint64_t> ks;
    ks.push_back(10);
    for (int i = 0; i < 2; ++i) ks.push_back(20);
    for (int i = 0; i < 7; ++i) ks.push_back(30);
    for (int i = 0; i < 17; ++i) ks.push_back(40);
    for (int i = 0; i < 13; ++i) ks.push_back(50);
    set_keys(ks);
    check(perfopt::drawlist_gallop_run_len(arr.data(), 1, N, 10) == 1, "gallop run_len=1");
    check(perfopt::drawlist_gallop_run_len(arr.data(), 2, N, 20) == 2, "gallop run_len=2");
    check(perfopt::drawlist_gallop_run_len(arr.data(), 4, N, 30) == 7, "gallop run_len=7");
    check(perfopt::drawlist_gallop_run_len(arr.data(), 11, N, 40) == 17, "gallop run_len=17");
    check(perfopt::drawlist_gallop_run_len(arr.data(), 28, N, 50) == 13, "gallop run_len=13 to end");
}

void test_gpu_render_opt() {
    perfopt::GpuRenderOpt opt;
    std::vector<uint8_t> S(0x2000, 0);
    auto set_i32 = [&](uint32_t off, int v) { std::memcpy(S.data() + off, &v, 4); };
    auto get_i32 = [&](uint32_t off) { int v = 0; std::memcpy(&v, S.data() + off, 4); return v; };
    auto set_f32 = [&](uint32_t off, float v) { std::memcpy(S.data() + off, &v, 4); };
    auto get_f32 = [&](uint32_t off) { float v = 0.0f; std::memcpy(&v, S.data() + off, 4); return v; };

    set_i32(perfopt::GpuRenderOpt::kOffCloudMax, 256);
    set_i32(perfopt::GpuRenderOpt::kOffCloudMin, 32);
    set_i32(perfopt::GpuRenderOpt::kOffShadowTaps, 8);
    set_i32(perfopt::GpuRenderOpt::kOffFogX, 160);
    set_i32(perfopt::GpuRenderOpt::kOffFogZ, 64);
    set_i32(perfopt::GpuRenderOpt::kOffSsrSteps, 64);
    set_f32(perfopt::GpuRenderOpt::kOffRnNoise, 0.25f);
    set_f32(perfopt::GpuRenderOpt::kOffRnHighPass, 0.50f);

    // Mock RLR SSR manager -> table -> obj+0xB8
    static uint8_t fake_rlr_obj[0x100]{};
    *reinterpret_cast<uint32_t*>(fake_rlr_obj + 0xB8) = 0u;
    uint8_t fake_mgr[0x600]{};
    void* fake_table = reinterpret_cast<void*>(0x12345678ULL);
    std::memcpy(fake_mgr + 0x538, &fake_table, sizeof(fake_table));
    void* mgr_ptr = fake_mgr;
    auto fake_lookup = [](void* tbl, uint32_t key) noexcept -> void* {
        return (tbl == reinterpret_cast<void*>(0x12345678ULL) && key == perfopt::GpuRenderOpt::kSsrParamHash)
                   ? static_cast<void*>(fake_rlr_obj)
                   : nullptr;
    };
    opt.set_ssr_resolver(&mgr_ptr, fake_lookup);

    perfopt::GpuConfig gcfg{};
    gcfg.enabled = true;
    gcfg.cloud_max_steps = 64;
    gcfg.cloud_min_steps = 16;
    gcfg.shadow_filter_taps = 2;
    gcfg.fog_grid_scale = 0.75f;
    gcfg.ssr_half_res = true;
    gcfg.ssr_steps_scale = 0.75f;
    gcfg.skip_renew_filter = true;

    check(opt.apply(S.data(), gcfg), "gpu_opt first frame captures baseline snapshot");
    check(get_i32(perfopt::GpuRenderOpt::kOffCloudMax) == 64 && get_i32(perfopt::GpuRenderOpt::kOffCloudMin) == 16,
          "gpu_opt clamps cloud steps");
    check(get_i32(perfopt::GpuRenderOpt::kOffShadowTaps) == 2, "gpu_opt clamps shadow filter taps");
    check(get_i32(perfopt::GpuRenderOpt::kOffFogX) == 120 && get_i32(perfopt::GpuRenderOpt::kOffFogZ) == 48,
          "gpu_opt scales fog froxels 0.75x");
    check(get_i32(perfopt::GpuRenderOpt::kOffSsrSteps) == 48, "gpu_opt scales SSR steps 0.75x");
    check(*reinterpret_cast<uint32_t*>(fake_rlr_obj + 0xB8) == 1u, "gpu_opt sets RLR SSR half-res flag");
    check(get_f32(perfopt::GpuRenderOpt::kOffRnNoise) == 0.0f && get_f32(perfopt::GpuRenderOpt::kOffRnHighPass) == 0.0f,
          "gpu_opt zeroes RenewFilter noise/highpass");

    // Second frame WITHOUT engine refill -> MUST NOT compound 0.75x * 0.75x!
    check(!opt.apply(S.data(), gcfg), "gpu_opt second frame does not re-log snapshot");
    check(get_i32(perfopt::GpuRenderOpt::kOffFogX) == 120 && get_i32(perfopt::GpuRenderOpt::kOffSsrSteps) == 48,
          "gpu_opt never compounds scaled values across frames");

    // Verify DX12 GpuXRay detects consecutive barriers, UAV(NULL) flushes, and redundant PSO binds
    perfopt::GpuXRay gx;
    check(gx.start_capture(L"nul"), "gpu_xray start_capture");
    auto* fake_cl = reinterpret_cast<ID3D12GraphicsCommandList*>(0x1000);
    auto* fake_pso = reinterpret_cast<ID3D12PipelineState*>(0x2000);
    D3D12_RESOURCE_BARRIER b_uav{};
    b_uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    b_uav.UAV.pResource = nullptr;
    gx.record_barrier(fake_cl, 1, &b_uav);
    gx.record_barrier(fake_cl, 1, &b_uav);
    gx.record_set_pso(fake_cl, fake_pso);
    gx.record_set_pso(fake_cl, fake_pso);
    check(gx.barrier_consecutive() == 1, "gpu_xray detects consecutive barrier calls");
    check(gx.barrier_uav_null() == 2, "gpu_xray detects global UAV(NULL) flushes");
    check(gx.set_pso_redundant() == 1, "gpu_xray detects redundant SetPipelineState");

    // Verify Dx12GpuOpt lossless barrier coalescing, UAV(NULL) subsumption, A->B->C fold, and PSO dedup
    perfopt::Dx12GpuOpt dopt;
    std::vector<D3D12_RESOURCE_BARRIER> emitted;
    int out_calls = 0;
    auto fake_emit = [&](ID3D12GraphicsCommandList*, UINT n, const D3D12_RESOURCE_BARRIER* arr) {
        ++out_calls;
        for (UINT i = 0; i < n; ++i) emitted.push_back(arr[i]);
    };
    auto* r1 = reinterpret_cast<ID3D12Resource*>(0xA001);
    auto* r2 = reinterpret_cast<ID3D12Resource*>(0xA002);
    D3D12_RESOURCE_BARRIER t1{};
    t1.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    t1.Transition = {r1, 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    D3D12_RESOURCE_BARRIER t2{};
    t2.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    t2.Transition = {r1, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    D3D12_RESOURCE_BARRIER u1{};
    u1.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; u1.UAV.pResource = r2;
    D3D12_RESOURCE_BARRIER u_null{};
    u_null.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; u_null.UAV.pResource = nullptr;

    dopt.queue_barriers(fake_cl, 1, &t1, fake_emit);
    dopt.queue_barriers(fake_cl, 1, &u1, fake_emit);
    dopt.queue_barriers(fake_cl, 1, &t2, fake_emit);
    dopt.queue_barriers(fake_cl, 1, &u_null, fake_emit);
    dopt.queue_barriers(fake_cl, 1, &u1, fake_emit);
    check(out_calls == 0, "dx12_opt batches consecutive barriers without early flush");
    dopt.flush(fake_cl, fake_emit);
    check(out_calls == 1, "dx12_opt merges 5 calls into 1 single batched call");
    check(emitted.size() == 2, "dx12_opt folded A->B->C and subsumed 2 UAV(r2) under 1 UAV(NULL)");
    check(emitted[0].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION &&
              emitted[0].Transition.StateBefore == D3D12_RESOURCE_STATE_COMMON &&
              emitted[0].Transition.StateAfter == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
          "dx12_opt collapsed transition endpoints A->C");
    check(emitted[1].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV && emitted[1].UAV.pResource == nullptr,
          "dx12_opt preserved single UAV(NULL)");
    check(!dopt.should_skip_set_pso(fake_cl, fake_pso), "dx12_opt first SetPSO passes");
    check(dopt.should_skip_set_pso(fake_cl, fake_pso), "dx12_opt redundant SetPSO skipped");
    dopt.on_execute_bundle(fake_cl);
    check(!dopt.should_skip_set_pso(fake_cl, fake_pso), "dx12_opt ExecuteBundle invalidates PSO cache");

    // Verify Transition-subsumed UAV(R) barrier elimination (DX12 spec lossless)
    emitted.clear();
    out_calls = 0;
    D3D12_RESOURCE_BARRIER tr_uav{};
    tr_uav.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    tr_uav.Transition = {r2, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                         D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    dopt.queue_barriers(fake_cl, 1, &u1, fake_emit);     // UAV(r2)
    dopt.queue_barriers(fake_cl, 1, &tr_uav, fake_emit); // TRANSITION(r2: UAV->SRV) subsumes earlier UAV(r2)!
    dopt.queue_barriers(fake_cl, 1, &u1, fake_emit);     // Trailing UAV(r2) also subsumed!
    dopt.flush(fake_cl, fake_emit);
    check(emitted.size() == 1 && emitted[0].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
          "dx12_opt full-resource UAV transition subsumes redundant UAV(r2) before & after");

    // Verify Lossless DX12 State Dedup v2 (RootSig, OMSetRenderTargets, Viewport, Topo, IBV, invalidation)
    auto* rs1 = reinterpret_cast<ID3D12RootSignature*>(0x3001);
    check(!dopt.should_skip_set_gfx_rs(fake_cl, rs1), "dx12_opt first GfxRS passes");
    check(dopt.should_skip_set_gfx_rs(fake_cl, rs1), "dx12_opt duplicate GfxRS skipped");
    check(!dopt.should_skip_set_cmp_rs(fake_cl, rs1), "dx12_opt CmpRS tracked independently of GfxRS");
    check(dopt.should_skip_set_cmp_rs(fake_cl, rs1), "dx12_opt duplicate CmpRS skipped");

    D3D12_CPU_DESCRIPTOR_HANDLE rts[2] = {{0x1000}, {0x1020}};
    D3D12_CPU_DESCRIPTOR_HANDLE dsv{0x2000};
    check(!dopt.should_skip_set_rt(fake_cl, 2, rts, FALSE, &dsv), "dx12_opt first OMRT passes");
    check(dopt.should_skip_set_rt(fake_cl, 2, rts, FALSE, &dsv), "dx12_opt identical OMRT skipped");
    D3D12_CPU_DESCRIPTOR_HANDLE dsv2{0x2020};
    check(!dopt.should_skip_set_rt(fake_cl, 2, rts, FALSE, &dsv2), "dx12_opt different DSV passes");

    D3D12_VIEWPORT vp{0.f, 0.f, 1920.f, 1080.f, 0.f, 1.f};
    check(!dopt.should_skip_set_viewports(fake_cl, 1, &vp), "dx12_opt first VP passes");
    check(dopt.should_skip_set_viewports(fake_cl, 1, &vp), "dx12_opt duplicate VP skipped");
    check(!dopt.should_skip_set_topo(fake_cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST), "dx12_opt first topo passes");
    check(dopt.should_skip_set_topo(fake_cl, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST), "dx12_opt duplicate topo skipped");
    dopt.on_external_state_change(fake_cl);
    check(!dopt.should_skip_set_gfx_rs(fake_cl, rs1) && !dopt.should_skip_set_rt(fake_cl, 2, rts, FALSE, &dsv2),
          "dx12_opt MetaCommand/Bundle external state change invalidates all cached DX12 state");

    // Verify GpuTimestampProfiler helpers (ticks_to_ms, shader hash, multi-threaded slot run coalescing)
    check(approx_eq(perfopt::GpuTimestampProfiler::ticks_to_ms(1000000ULL, 2500000ULL, 1000000000ULL), 1.5, 1e-6),
          "gpu_ts ticks_to_ms 1.5ms @ 1GHz");
    check(perfopt::GpuTimestampProfiler::ticks_to_ms(500ULL, 500ULL, 1000000000ULL) == 0.0,
          "gpu_ts ticks_to_ms zero delta");
    static const uint8_t sh_a[] = {0x44, 0x58, 0x42, 0x43, 0x01};
    static const uint8_t sh_b[] = {0x44, 0x58, 0x42, 0x43, 0x02};
    check(perfopt::hash_shader_bytes(sh_a, sizeof(sh_a)) != perfopt::hash_shader_bytes(sh_b, sizeof(sh_b)),
          "gpu_ts hash_shader_bytes distinguishes bytecode");
    const auto runs = perfopt::GpuTimestampProfiler::coalesce_slot_runs({10, 12, 11, 20, 21, 5});
    check(runs.size() == 3 && runs[0].first == 5 && runs[0].second == 1 &&
              runs[1].first == 10 && runs[1].second == 3 && runs[2].first == 20 && runs[2].second == 2,
          "gpu_ts coalesce_slot_runs splits interleaved multi-thread slots cleanly");
}

int main(int argc, char** argv) {
    test_stats();
    test_config();
    test_vtable_hook();
    test_pso_hash();
    test_dispatcher_opt();
    test_adaptive_pacing();
    test_cpu_math_opt();
    test_gpu_render_opt();
    if (argc > 1) test_pin_against_text_bin(argv[1]);
    std::printf("[test_perf_opt] PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
