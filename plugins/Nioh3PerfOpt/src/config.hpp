#pragma once

#include "gpu_render_opt.hpp"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace perfopt {

struct Config {
    // [Telemetry] (Phase 0 baseline profiler - safe, non-intrusive)
    bool telemetry_enabled = true;
    uint32_t summary_interval_sec = 15;
    double hitch_threshold_ms = 33.0;
    bool log_lockstep_clock = true;

    // [Fixes] (Phase 1A + Phase 2 + Phase 3B CPU/GPU ceiling push)
    bool fix_waitable_handle_leak = false;
    bool suppress_debug_string_spam = false;
    bool prevent_background_starvation = false;
    bool force_allow_tearing_vrr = false;
    bool pin_hot_threads_to_pcores = false;
    bool kill_winmain_message_spin = false;
    bool enable_pso_disk_cache = false;
    bool fix_atomic_load_stalls = false;
    bool fix_atomic_load_stalls_ext = false;
    bool fix_wc_upload_rmw = false;
    bool fix_spin_backoff = false;
    bool optimize_shadow_esm = false;
    bool patch_vec4_sse = false;
    bool patch_memcpy_avx2 = false;
    bool optimize_w6_spin_wait = false;
    bool optimize_render_params_assign = false;
    bool optimize_obb_to_aabb = false;
    bool optimize_draw_list_gallop = false;
    float gi_gather_scale = 1.0f; // 1.0 = vanilla; 0.50 = HQ boost; 0.35 = Extreme HQ
    bool enable_pso_lookup_memo = false; // PCM (SynergisticDispatcherTask)
    bool enable_cbv_upload_dedup = false; // CBN + CBT (SynergisticDispatcherTask)
    bool enable_srv_table_reuse = false;  // SRT (SynergisticDispatcherTask SRV descriptor table reuse)
    bool enable_adaptive_pacing = false;  // Native v3.0.2.0 real-time dt pacing (auto-OFF online)
    bool enable_dx12_barrier_batching = false; // Lossless DX12 ResourceBarrier coalescing + UAV dedup
    bool enable_dx12_pso_dedup = false;        // Lossless redundant SetPipelineState + zero-work filter
    bool enable_dx12_state_dedup = false;      // Lossless DX12 State Dedup v2 (RootSig/OMRT/VP/SC/Topo/IBV/Blend/Stencil)
    std::string preset_name = "Custom";

    // [GpuFixes] (Phase 5 Native-Res GPU Pass Optimization via RCO1 @ 0x6406FE + RLR SSR)
    GpuConfig gpu{};
};

inline std::string trim_ascii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline bool parse_bool_val(const std::string& v, bool fallback) {
    if (v == "1" || v == "true" || v == "TRUE" || v == "True" || v == "on" || v == "ON") return true;
    if (v == "0" || v == "false" || v == "FALSE" || v == "False" || v == "off" || v == "OFF") return false;
    return fallback;
}

inline void apply_preset(Config& cfg, const std::string& name) {
    if (name != "PureArch" && name != "BalancedHQ" && name != "ExtremeHQ" && name != "Performance") return;
    cfg.preset_name = name;
    // Common 100% lossless CPU + DX12 architectural optimizations across all 3 presets
    cfg.prevent_background_starvation = true;
    cfg.force_allow_tearing_vrr = true;
    cfg.pin_hot_threads_to_pcores = true;
    cfg.kill_winmain_message_spin = true;
    cfg.enable_pso_disk_cache = true;
    cfg.fix_atomic_load_stalls = true;
    cfg.fix_atomic_load_stalls_ext = true;
    cfg.fix_wc_upload_rmw = true;
    cfg.fix_spin_backoff = true;
    cfg.optimize_shadow_esm = true;
    cfg.patch_vec4_sse = true;
    cfg.optimize_render_params_assign = true;
    cfg.optimize_obb_to_aabb = true;
    cfg.optimize_draw_list_gallop = true;
    cfg.patch_memcpy_avx2 = false;
    cfg.optimize_w6_spin_wait = false;
    cfg.enable_pso_lookup_memo = true;
    cfg.enable_cbv_upload_dedup = true;
    cfg.enable_srv_table_reuse = true;
    cfg.enable_adaptive_pacing = true;
    cfg.enable_dx12_barrier_batching = true;
    cfg.enable_dx12_pso_dedup = true;
    cfg.enable_dx12_state_dedup = false; // Benchmarked: RS=0%, RT=3.5%, Misc=10.6% (off by default to keep Dispatcher lean)
    cfg.fix_waitable_handle_leak = false;
    cfg.suppress_debug_string_spam = false;

    if (name == "PureArch") {
        // 100% vanilla pixel output: pure CPU + DX12 architectural fixes only
        cfg.gi_gather_scale = 1.00f;
        cfg.gpu = GpuConfig{};
        cfg.gpu.enabled = false;
    } else if (name == "BalancedHQ") {
        // Native-resolution balanced HQ: conservative GI/cloud/fog/SSR tuning
        cfg.gi_gather_scale = 0.50f;
        cfg.gpu = GpuConfig{};
        cfg.gpu.enabled = true;
        cfg.gpu.cloud_max_steps = 96;
        cfg.gpu.cloud_min_steps = 24;
        cfg.gpu.shadow_filter_taps = 2;
        cfg.gpu.fog_grid_scale = 0.85f;
        cfg.gpu.ssr_half_res = true;
        cfg.gpu.ssr_steps_scale = 0.85f;
        cfg.gpu.skip_renew_filter = false;
        cfg.gpu.ssao_scale = 1.00f;
        cfg.gpu.shadow_dist_scale = 1.00f;
    } else if (name == "ExtremeHQ") {
        // Native-resolution Extreme HQ: maximum FPS while preserving 100% native res & vanilla SSAO/shadows
        cfg.gi_gather_scale = 0.35f;
        cfg.gpu = GpuConfig{};
        cfg.gpu.enabled = true;
        cfg.gpu.cloud_max_steps = 64;
        cfg.gpu.cloud_min_steps = 16;
        cfg.gpu.shadow_filter_taps = 2;
        cfg.gpu.fog_grid_scale = 0.75f;
        cfg.gpu.ssr_half_res = true;
        cfg.gpu.ssr_steps_scale = 0.75f;
        cfg.gpu.skip_renew_filter = true;
        cfg.gpu.ssao_scale = 1.00f;
        cfg.gpu.shadow_dist_scale = 1.00f;
    } else if (name == "Performance") {
        // Mid/Low-end GPU boost: native res + lighter SSAO, shorter distant shadow draw, coarser fog grid
        cfg.gi_gather_scale = 0.35f;
        cfg.gpu = GpuConfig{};
        cfg.gpu.enabled = true;
        cfg.gpu.cloud_max_steps = 48;
        cfg.gpu.cloud_min_steps = 12;
        cfg.gpu.shadow_filter_taps = 2;
        cfg.gpu.fog_grid_scale = 0.60f;
        cfg.gpu.ssr_half_res = true;
        cfg.gpu.ssr_steps_scale = 0.60f;
        cfg.gpu.skip_renew_filter = true;
        cfg.gpu.ssao_scale = 0.50f;
        cfg.gpu.shadow_dist_scale = 0.70f;
    }
}

inline Config parse_ini_text(const std::string& text) {
    Config cfg{};
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = (eol < text.size()) ? (eol + 1) : text.size();

        // Strip comments
        const size_t sc = line.find_first_of(";#");
        if (sc != std::string::npos) line.resize(sc);
        line = trim_ascii(line);
        if (line.empty() || line[0] == '[') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim_ascii(line.substr(0, eq));
        const std::string val = trim_ascii(line.substr(eq + 1));

        if (key == "Preset") apply_preset(cfg, val);
        else if (key == "Enabled") cfg.telemetry_enabled = parse_bool_val(val, cfg.telemetry_enabled);
        else if (key == "SummaryIntervalSec") {
            const unsigned long n = std::strtoul(val.c_str(), nullptr, 10);
            if (n >= 5 && n <= 300) cfg.summary_interval_sec = static_cast<uint32_t>(n);
        } else if (key == "HitchThresholdMs") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 10.0 && d <= 500.0) cfg.hitch_threshold_ms = d;
        } else if (key == "LogLockstepClock") cfg.log_lockstep_clock = parse_bool_val(val, cfg.log_lockstep_clock);
        else if (key == "FixWaitableHandleLeak") cfg.fix_waitable_handle_leak = parse_bool_val(val, cfg.fix_waitable_handle_leak);
        else if (key == "SuppressDebugStringSpam") cfg.suppress_debug_string_spam = parse_bool_val(val, cfg.suppress_debug_string_spam);
        else if (key == "PreventBackgroundStarvation") cfg.prevent_background_starvation = parse_bool_val(val, cfg.prevent_background_starvation);
        else if (key == "ForceAllowTearingVrr") cfg.force_allow_tearing_vrr = parse_bool_val(val, cfg.force_allow_tearing_vrr);
        else if (key == "PinHotThreadsToPCores") cfg.pin_hot_threads_to_pcores = parse_bool_val(val, cfg.pin_hot_threads_to_pcores);
        else if (key == "KillWinMainMessageSpin") cfg.kill_winmain_message_spin = parse_bool_val(val, cfg.kill_winmain_message_spin);
        else if (key == "EnablePsoDiskCache") cfg.enable_pso_disk_cache = parse_bool_val(val, cfg.enable_pso_disk_cache);
        else if (key == "FixAtomicLoadStalls") cfg.fix_atomic_load_stalls = parse_bool_val(val, cfg.fix_atomic_load_stalls);
        else if (key == "FixAtomicLoadStallsExt") cfg.fix_atomic_load_stalls_ext = parse_bool_val(val, cfg.fix_atomic_load_stalls_ext);
        else if (key == "FixWcUploadRmw") cfg.fix_wc_upload_rmw = parse_bool_val(val, cfg.fix_wc_upload_rmw);
        else if (key == "FixSpinBackoff") cfg.fix_spin_backoff = parse_bool_val(val, cfg.fix_spin_backoff);
        else if (key == "OptimizeShadowEsm") cfg.optimize_shadow_esm = parse_bool_val(val, cfg.optimize_shadow_esm);
        else if (key == "PatchVec4Sse") cfg.patch_vec4_sse = parse_bool_val(val, cfg.patch_vec4_sse);
        else if (key == "PatchMemcpyAvx2") cfg.patch_memcpy_avx2 = parse_bool_val(val, cfg.patch_memcpy_avx2);
        else if (key == "OptimizeW6SpinWait") cfg.optimize_w6_spin_wait = parse_bool_val(val, cfg.optimize_w6_spin_wait);
        else if (key == "OptimizeRenderParamsAssign") cfg.optimize_render_params_assign = parse_bool_val(val, cfg.optimize_render_params_assign);
        else if (key == "OptimizeObbToAabb") cfg.optimize_obb_to_aabb = parse_bool_val(val, cfg.optimize_obb_to_aabb);
        else if (key == "OptimizeDrawListGallop") cfg.optimize_draw_list_gallop = parse_bool_val(val, cfg.optimize_draw_list_gallop);
        else if (key == "GiGatherScale") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 0.25 && d <= 1.0) cfg.gi_gather_scale = static_cast<float>(d);
        }
        else if (key == "EnablePsoLookupMemo") cfg.enable_pso_lookup_memo = parse_bool_val(val, cfg.enable_pso_lookup_memo);
        else if (key == "EnableCbvUploadDedup") cfg.enable_cbv_upload_dedup = parse_bool_val(val, cfg.enable_cbv_upload_dedup);
        else if (key == "EnableSrvTableReuse") cfg.enable_srv_table_reuse = parse_bool_val(val, cfg.enable_srv_table_reuse);
        else if (key == "EnableAdaptivePacing") cfg.enable_adaptive_pacing = parse_bool_val(val, cfg.enable_adaptive_pacing);
        else if (key == "Dx12BarrierBatching") cfg.enable_dx12_barrier_batching = parse_bool_val(val, cfg.enable_dx12_barrier_batching);
        else if (key == "Dx12PsoDedup") cfg.enable_dx12_pso_dedup = parse_bool_val(val, cfg.enable_dx12_pso_dedup);
        else if (key == "Dx12StateDedup") cfg.enable_dx12_state_dedup = parse_bool_val(val, cfg.enable_dx12_state_dedup);
        else if (key == "GpuOptEnabled") cfg.gpu.enabled = parse_bool_val(val, cfg.gpu.enabled);
        else if (key == "GpuCloudMaxSteps") {
            const long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 256) cfg.gpu.cloud_max_steps = static_cast<int>(n);
        } else if (key == "GpuCloudMinSteps") {
            const long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 128) cfg.gpu.cloud_min_steps = static_cast<int>(n);
        } else if (key == "GpuShadowFilterTaps") {
            const long n = std::strtol(val.c_str(), nullptr, 10);
            if (n >= 0 && n <= 16) cfg.gpu.shadow_filter_taps = static_cast<int>(n);
        } else if (key == "GpuFogGridScale") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 0.25 && d <= 1.0) cfg.gpu.fog_grid_scale = static_cast<float>(d);
        } else if (key == "GpuSsrHalfRes") cfg.gpu.ssr_half_res = parse_bool_val(val, cfg.gpu.ssr_half_res);
        else if (key == "GpuSsrStepsScale") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 0.25 && d <= 1.0) cfg.gpu.ssr_steps_scale = static_cast<float>(d);
        } else if (key == "GpuSkipRenewFilter") cfg.gpu.skip_renew_filter = parse_bool_val(val, cfg.gpu.skip_renew_filter);
        else if (key == "GpuSsaoScale") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 0.25 && d <= 1.0) cfg.gpu.ssao_scale = static_cast<float>(d);
        } else if (key == "GpuShadowDistScale") {
            const double d = std::strtod(val.c_str(), nullptr);
            if (d >= 0.20 && d <= 1.0) cfg.gpu.shadow_dist_scale = static_cast<float>(d);
        }
    }
    return cfg;
}

inline const char* default_ini_text() noexcept {
    return
        "; Nioh3PerfOpt v1.5 (CPU+GPU Architecture Suite: Lossless DX12 Barrier Coalescer + PSO Dedup + 378 CPU Patches + 4 Presets)\n"
        "; Hotkeys: F8 = GPU X-Ray + RTX Timestamp Pass Profile, F9 = 5s CPU X-Ray, F10 = Reset window, F11 = Dump snapshot\n"
        ";\n"
        "[General]\n"
        "; One-line Preset: PureArch (100% lossless architecture) | BalancedHQ | ExtremeHQ (default) | Performance | Custom\n"
        "; All settings in [Fixes] and [GpuFixes] are driven by Preset unless uncommented below.\n"
        "Preset=ExtremeHQ\n"
        "\n"
        "[Telemetry]\n"
        "Enabled=1\n"
        "SummaryIntervalSec=15\n"
        "HitchThresholdMs=33.0\n"
        "LogLockstepClock=1\n"
        "\n"
        "[Fixes]\n"
        "; Advanced overrides (uncomment any key below to override the selected Preset):\n"
        "; PreventBackgroundStarvation=1\n"
        "; ForceAllowTearingVrr=1\n"
        "; PinHotThreadsToPCores=1\n"
        "; KillWinMainMessageSpin=1\n"
        "; EnablePsoDiskCache=1\n"
        "; FixAtomicLoadStalls=1\n"
        "; FixAtomicLoadStallsExt=1\n"
        "; FixWcUploadRmw=1\n"
        "; FixSpinBackoff=1\n"
        "; OptimizeShadowEsm=1\n"
        "; PatchVec4Sse=1\n"
        "; OptimizeRenderParamsAssign=1\n"
        "; OptimizeObbToAabb=1\n"
        "; OptimizeDrawListGallop=1\n"
        "; PatchMemcpyAvx2=0\n"
        "; OptimizeW6SpinWait=0\n"
        "; GiGatherScale=0.35\n"
        "; EnablePsoLookupMemo=1\n"
        "; EnableCbvUploadDedup=1\n"
        "; EnableSrvTableReuse=1\n"
        "; EnableAdaptivePacing=1\n"
        "; FixWaitableHandleLeak=0\n"
        "; SuppressDebugStringSpam=0\n"
        "\n"
        "[GpuFixes]\n"
        "; Advanced GPU overrides (uncomment any key below to override the selected Preset):\n"
        "; Dx12BarrierBatching=1\n"
        "; Dx12PsoDedup=1\n"
        "; Dx12StateDedup=0\n"
        "; GpuOptEnabled=1\n"
        "; GpuCloudMaxSteps=64\n"
        "; GpuCloudMinSteps=16\n"
        "; GpuShadowFilterTaps=2\n"
        "; GpuFogGridScale=0.75\n"
        "; GpuSsrHalfRes=1\n"
        "; GpuSsrStepsScale=0.75\n"
        "; GpuSkipRenewFilter=1\n"
        "; GpuSsaoScale=1.00\n"
        "; GpuShadowDistScale=1.00\n";
}

} // namespace perfopt
