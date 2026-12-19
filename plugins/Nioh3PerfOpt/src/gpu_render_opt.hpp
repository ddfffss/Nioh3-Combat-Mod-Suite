#pragma once
// Native v3.0.2.0 GPU RenderConfig (RCO1 @ 0x6406FE) & RLR Half-Size SSR Optimization
// Targets Katana Engine's low-frequency GPU passes (Volumetric Clouds, Sun Shadow Filter,
// Volumetric Fog Froxel Grid, Half-Res SSR, RenewFilter, Optional SSAO/ShadowDist) while keeping
// 100% native render resolution, geometry, textures, AO, and lighting intact.
//
// Attribution: RenderConfig field offsets & RLR half-size mechanism credit AhmxdNYC/Nioh-3-Engine (MIT License);
// verified directly against Steam v3.0.2.0 unpacked .text (RCO1 @ 0x6406FE, ApplySsrQuality @ 0x2CA710).

#include <cstdint>
#include <cstring>

namespace perfopt {

struct GpuConfig {
    bool enabled = false;
    int cloud_max_steps = 0;       // S+0x410 (0 = vanilla; 64 = Extreme HQ)
    int cloud_min_steps = 0;       // S+0x40C (0 = vanilla; 16 = Extreme HQ)
    int shadow_filter_taps = 0;    // S+0xB44 (0 = vanilla; 2 = Extreme HQ; 1 = max speed)
    float fog_grid_scale = 1.0f;   // S+0x13DC / 0x13E0 (1.0 = vanilla; 0.75 = -58% froxels, keeps glow)
    bool ssr_half_res = false;     // RLR obj+0xB8 = 1 (Katana Engine native half-size SSR trace)
    float ssr_steps_scale = 1.0f;  // S+0x107C (1.0 = vanilla; 0.75 or 0.50 = fewer ray steps)
    bool skip_renew_filter = false;// S+0x1838 / 0x1844 = 0.0f (skips 2 full-res noise/highpass passes)
    float ssao_scale = 1.0f;       // S+0x12F4 / 0x12F8 (1.0 = vanilla; 0.5 = half SSAO rays/steps)
    float shadow_dist_scale = 1.0f;// S+0xAF4 / 0xAF8 (1.0 = vanilla)
};

class GpuRenderOpt {
public:
    // Verified Steam v3.0.2.0 RenderConfig (S) field offsets
    static constexpr uint32_t kOffCloudMin = 0x040Cu;
    static constexpr uint32_t kOffCloudMax = 0x0410u;
    static constexpr uint32_t kOffEraseEnd = 0x0AF4u;
    static constexpr uint32_t kOffEraseStart = 0x0AF8u;
    static constexpr uint32_t kOffShadowTaps = 0x0B44u;
    static constexpr uint32_t kOffSsrSteps = 0x107Cu;
    static constexpr uint32_t kOffSsaoRays = 0x12F4u;
    static constexpr uint32_t kOffSsaoSteps = 0x12F8u;
    static constexpr uint32_t kOffFogX = 0x13DCu;
    static constexpr uint32_t kOffFogZ = 0x13E0u;
    static constexpr uint32_t kOffRnNoise = 0x1838u;
    static constexpr uint32_t kOffRnHighPass = 0x1844u;

    // Verified Steam v3.0.2.0 RLR/SSR half-size lookup (from ApplySsrQuality @ 0x2CA710)
    static constexpr uintptr_t kSsrGlobalRva = 0x4EBD120u;
    static constexpr uintptr_t kSsrLookupRva = 0x2CB134u;
    static constexpr uint32_t kSsrParamHash = 0xEF3D849Du;

    struct FieldTrack {
        bool wrote = false;
        uint32_t last = 0;
        uint32_t base = 0;
        uint64_t writes = 0;
        uint64_t refills = 0;
    };

    struct Snapshot {
        bool captured = false;
        int base_cloud_max = 0, out_cloud_max = 0;
        int base_cloud_min = 0, out_cloud_min = 0;
        int base_shf = 0, out_shf = 0;
        int base_fog_x = 0, out_fog_x = 0;
        int base_fog_z = 0, out_fog_z = 0;
        int base_ssr_steps = 0, out_ssr_steps = 0;
        uint32_t base_ssr_half = 0, out_ssr_half = 0;
        int base_ssao_rays = 0, out_ssao_rays = 0;
        int base_ssao_steps = 0, out_ssao_steps = 0;
        float base_rn_noise = 0.0f, base_rn_hp = 0.0f;
    };

    using SsrLookupFn = void*(__fastcall*)(void* table, uint32_t key);

    void set_ssr_resolver(void* const* mgr_global, SsrLookupFn lookup_fn) noexcept {
        ssr_global_ = mgr_global;
        ssr_lookup_ = lookup_fn;
    }

    static inline uint32_t f2u(float f) noexcept {
        uint32_t u = 0;
        std::memcpy(&u, &f, 4);
        return u;
    }
    static inline float u2f(uint32_t u) noexcept {
        float f = 0.0f;
        std::memcpy(&f, &u, 4);
        return f;
    }

    static uint32_t track_base(uint8_t* S, uint32_t off, FieldTrack& ft) noexcept {
        uint32_t cur = 0;
        std::memcpy(&cur, S + off, 4);
        if (!ft.wrote || cur != ft.last) {
            if (ft.wrote) ++ft.refills;
            ft.base = cur;
        }
        return ft.base;
    }

    static void put_u32(uint8_t* S, uint32_t off, FieldTrack& ft, uint32_t v) noexcept {
        std::memcpy(S + off, &v, 4);
        ft.last = v;
        ft.wrote = true;
        ++ft.writes;
    }

    static int clamp_min_int(uint8_t* S, uint32_t off, FieldTrack& ft, int cap) noexcept {
        const int b = static_cast<int>(track_base(S, off, ft));
        const int v = (b > 0 && b > cap) ? cap : b;
        put_u32(S, off, ft, static_cast<uint32_t>(v));
        return v;
    }

    static int scale_int(uint8_t* S, uint32_t off, FieldTrack& ft, float mul, int lo) noexcept {
        const int b = static_cast<int>(track_base(S, off, ft));
        int v = static_cast<int>(static_cast<float>(b) * mul + 0.5f);
        if (v < lo) v = (b < lo) ? b : lo;
        if (v > b) v = b;
        put_u32(S, off, ft, static_cast<uint32_t>(v));
        return v;
    }

    static float scale_float(uint8_t* S, uint32_t off, FieldTrack& ft, float mul) noexcept {
        const float b = u2f(track_base(S, off, ft));
        const float v = b * mul;
        put_u32(S, off, ft, f2u(v));
        return v;
    }

    // Called once per render frame on the RCO thread right before RenderConfig::Apply(rsi, S).
    // Returns true on the very first frame where a live baseline snapshot was captured (for 1-time logging).
    bool apply(uint8_t* S, const GpuConfig& cfg) noexcept {
        if (!S || !cfg.enabled) return false;
        ++ticks_;

        const int cmx_b = static_cast<int>(track_base(S, kOffCloudMax, f_cloud_max_));
        const int cmn_b = static_cast<int>(track_base(S, kOffCloudMin, f_cloud_min_));
        const int shf_b = static_cast<int>(track_base(S, kOffShadowTaps, f_shf_));
        const int fx_b = static_cast<int>(track_base(S, kOffFogX, f_fog_x_));
        const int fz_b = static_cast<int>(track_base(S, kOffFogZ, f_fog_z_));
        const int ssr_b = static_cast<int>(track_base(S, kOffSsrSteps, f_ssr_steps_));
        const int aor_b = static_cast<int>(track_base(S, kOffSsaoRays, f_ssao_rays_));
        const int aos_b = static_cast<int>(track_base(S, kOffSsaoSteps, f_ssao_steps_));
        const float rn_b = u2f(track_base(S, kOffRnNoise, f_rn_noise_));
        const float rh_b = u2f(track_base(S, kOffRnHighPass, f_rn_hp_));

        int cmx_o = cmx_b, cmn_o = cmn_b, shf_o = shf_b, fx_o = fx_b, fz_o = fz_b;
        int ssr_o = ssr_b, aor_o = aor_b, aos_o = aos_b;

        if (cfg.cloud_max_steps > 0) cmx_o = clamp_min_int(S, kOffCloudMax, f_cloud_max_, cfg.cloud_max_steps);
        if (cfg.cloud_min_steps > 0) cmn_o = clamp_min_int(S, kOffCloudMin, f_cloud_min_, cfg.cloud_min_steps);
        if (cfg.shadow_filter_taps > 0) shf_o = clamp_min_int(S, kOffShadowTaps, f_shf_, cfg.shadow_filter_taps);

        if (cfg.fog_grid_scale > 0.20f && cfg.fog_grid_scale < 0.999f) {
            fx_o = scale_int(S, kOffFogX, f_fog_x_, cfg.fog_grid_scale, 16);
            fz_o = scale_int(S, kOffFogZ, f_fog_z_, cfg.fog_grid_scale, 8);
        }

        if (cfg.ssr_steps_scale > 0.20f && cfg.ssr_steps_scale < 0.999f) {
            ssr_o = scale_int(S, kOffSsrSteps, f_ssr_steps_, cfg.ssr_steps_scale, 1);
        }

        if (cfg.ssao_scale > 0.20f && cfg.ssao_scale < 0.999f) {
            aor_o = scale_int(S, kOffSsaoRays, f_ssao_rays_, cfg.ssao_scale, 1);
            aos_o = scale_int(S, kOffSsaoSteps, f_ssao_steps_, cfg.ssao_scale, 1);
        }

        if (cfg.shadow_dist_scale > 0.15f && cfg.shadow_dist_scale < 0.999f) {
            scale_float(S, kOffEraseEnd, f_erase_end_, cfg.shadow_dist_scale);
            scale_float(S, kOffEraseStart, f_erase_start_, cfg.shadow_dist_scale);
        }

        if (cfg.skip_renew_filter) {
            put_u32(S, kOffRnNoise, f_rn_noise_, 0u);
            put_u32(S, kOffRnHighPass, f_rn_hp_, 0u);
        }

        uint32_t ssr_half_b = 0, ssr_half_o = 0;
        if (cfg.ssr_half_res && ssr_global_ && ssr_lookup_) {
            void* mgr = *ssr_global_;
            void* table = mgr ? *reinterpret_cast<void* const*>(static_cast<uint8_t*>(mgr) + 0x538u) : nullptr;
            auto* obj = table ? static_cast<uint8_t*>(ssr_lookup_(table, kSsrParamHash)) : nullptr;
            if (obj) {
                auto* flag = reinterpret_cast<uint32_t*>(obj + 0xB8u);
                ssr_half_b = *flag;
                *flag = 1u;
                ssr_half_o = 1u;
                ++ssr_half_writes_;
            }
        }

        // Capture a live gameplay snapshot once S actually holds populated non-zero values
        if (!snap_.captured && (cmx_b > 0 || shf_b > 0 || fx_b > 0 || ssr_b > 0)) {
            snap_.captured = true;
            snap_.base_cloud_max = cmx_b; snap_.out_cloud_max = cmx_o;
            snap_.base_cloud_min = cmn_b; snap_.out_cloud_min = cmn_o;
            snap_.base_shf = shf_b;       snap_.out_shf = shf_o;
            snap_.base_fog_x = fx_b;      snap_.out_fog_x = fx_o;
            snap_.base_fog_z = fz_b;      snap_.out_fog_z = fz_o;
            snap_.base_ssr_steps = ssr_b; snap_.out_ssr_steps = ssr_o;
            snap_.base_ssr_half = ssr_half_b; snap_.out_ssr_half = ssr_half_o;
            snap_.base_ssao_rays = aor_b; snap_.out_ssao_rays = aor_o;
            snap_.base_ssao_steps = aos_b; snap_.out_ssao_steps = aos_o;
            snap_.base_rn_noise = rn_b;   snap_.base_rn_hp = rh_b;
            return true;
        }
        return false;
    }

    uint64_t ticks() const noexcept { return ticks_; }
    uint64_t ssr_half_writes() const noexcept { return ssr_half_writes_; }
    const Snapshot& snapshot() const noexcept { return snap_; }

private:
    void* const* ssr_global_ = nullptr;
    SsrLookupFn ssr_lookup_ = nullptr;
    FieldTrack f_cloud_max_{};
    FieldTrack f_cloud_min_{};
    FieldTrack f_erase_end_{};
    FieldTrack f_erase_start_{};
    FieldTrack f_shf_{};
    FieldTrack f_ssr_steps_{};
    FieldTrack f_ssao_rays_{};
    FieldTrack f_ssao_steps_{};
    FieldTrack f_fog_x_{};
    FieldTrack f_fog_z_{};
    FieldTrack f_rn_noise_{};
    FieldTrack f_rn_hp_{};
    uint64_t ticks_ = 0;
    uint64_t ssr_half_writes_ = 0;
    Snapshot snap_{};
};

} // namespace perfopt
