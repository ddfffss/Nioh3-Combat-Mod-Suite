#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace perfopt {

struct PsoBucket {
    uint64_t calls = 0;
    double total_ms = 0.0;
    double max_ms = 0.0;
    uint64_t ge_1ms = 0;
    uint64_t ge_10ms = 0;

    void add(double ms) noexcept {
        ++calls;
        total_ms += ms;
        if (ms > max_ms) max_ms = ms;
        if (ms >= 1.0) ++ge_1ms;
        if (ms >= 10.0) ++ge_10ms;
    }

    void reset() noexcept {
        calls = 0;
        total_ms = 0.0;
        max_ms = 0.0;
        ge_1ms = 0;
        ge_10ms = 0;
    }
};

struct FrameSummary {
    uint64_t frames = 0;
    double elapsed_s = 0.0;
    double avg_fps = 0.0;
    double avg_ms = 0.0;
    double p50_ms = 0.0;
    double p95_ms = 0.0;
    double p99_ms = 0.0;
    double p999_ms = 0.0;
    double low1_fps = 0.0;
    double low01_fps = 0.0;
    double max_ms = 0.0;
    uint64_t hitches_33ms = 0;
    uint64_t hitches_50ms = 0;
    uint64_t hitches_100ms = 0;
    double present_avg_ms = 0.0;
    double present_max_ms = 0.0;
    uint64_t sync_hist[3] = {0, 0, 0};     // si==0, si==1, si>=2
    uint64_t tearing_frames = 0;
    uint64_t clock_hist[4] = {0, 0, 0, 0}; // 0, 1, 2, 3+ ticks per frame
    double avg_clock_ticks = 0.0;
};

class FrameMetricsWindow {
public:
    explicit FrameMetricsWindow(size_t reserve_n = 4096) {
        dt_ms_.reserve(reserve_n);
    }

    void reset() {
        dt_ms_.clear();
        total_dt_ms_ = 0.0;
        max_dt_ms_ = 0.0;
        hitches_33_ = 0;
        hitches_50_ = 0;
        hitches_100_ = 0;
        total_present_ms_ = 0.0;
        max_present_ms_ = 0.0;
        sync_hist_[0] = sync_hist_[1] = sync_hist_[2] = 0;
        tearing_frames_ = 0;
        clock_hist_[0] = clock_hist_[1] = clock_hist_[2] = clock_hist_[3] = 0;
        total_clock_ticks_ = 0;
    }

    void record_frame(double dt_ms, double present_ms, uint32_t sync_interval,
                      bool allow_tearing, uint32_t clock_ticks) {
        if (dt_ms_.size() < 120000) {
            dt_ms_.push_back(dt_ms);
        }
        total_dt_ms_ += dt_ms;
        if (dt_ms > max_dt_ms_) max_dt_ms_ = dt_ms;
        if (dt_ms >= 33.0) ++hitches_33_;
        if (dt_ms >= 50.0) ++hitches_50_;
        if (dt_ms >= 100.0) ++hitches_100_;

        total_present_ms_ += present_ms;
        if (present_ms > max_present_ms_) max_present_ms_ = present_ms;

        const size_t si_idx = (sync_interval >= 2u) ? 2u : static_cast<size_t>(sync_interval);
        ++sync_hist_[si_idx];
        if (allow_tearing) ++tearing_frames_;

        const size_t clk_idx = (clock_ticks >= 3u) ? 3u : static_cast<size_t>(clock_ticks);
        ++clock_hist_[clk_idx];
        total_clock_ticks_ += clock_ticks;
    }

    FrameSummary compute() const {
        FrameSummary s{};
        const size_t n = dt_ms_.size();
        if (n == 0) return s;

        s.frames = static_cast<uint64_t>(n);
        s.elapsed_s = total_dt_ms_ / 1000.0;
        s.avg_ms = total_dt_ms_ / static_cast<double>(n);
        s.avg_fps = (s.avg_ms > 1e-6) ? (1000.0 / s.avg_ms) : 0.0;
        s.max_ms = max_dt_ms_;
        s.hitches_33ms = hitches_33_;
        s.hitches_50ms = hitches_50_;
        s.hitches_100ms = hitches_100_;
        s.present_avg_ms = total_present_ms_ / static_cast<double>(n);
        s.present_max_ms = max_present_ms_;
        for (int i = 0; i < 3; ++i) s.sync_hist[i] = sync_hist_[i];
        s.tearing_frames = tearing_frames_;
        for (int i = 0; i < 4; ++i) s.clock_hist[i] = clock_hist_[i];
        s.avg_clock_ticks = static_cast<double>(total_clock_ticks_) / static_cast<double>(n);

        std::vector<double> sorted = dt_ms_;
        std::sort(sorted.begin(), sorted.end());

        auto pct = [&](double q) -> double {
            const double pos = q * static_cast<double>(n - 1);
            const size_t idx = static_cast<size_t>(pos);
            return sorted[idx < n ? idx : (n - 1)];
        };

        s.p50_ms = pct(0.50);
        s.p95_ms = pct(0.95);
        s.p99_ms = pct(0.99);
        s.p999_ms = pct(0.999);

        // Industry-standard 1% low / 0.1% low: average of the slowest 1% / 0.1% frames.
        auto tail_avg_fps = [&](double tail_frac) -> double {
            size_t tail_n = static_cast<size_t>(static_cast<double>(n) * tail_frac);
            if (tail_n < 1) tail_n = 1;
            double sum = 0.0;
            for (size_t i = n - tail_n; i < n; ++i) sum += sorted[i];
            const double avg_tail_ms = sum / static_cast<double>(tail_n);
            return (avg_tail_ms > 1e-6) ? (1000.0 / avg_tail_ms) : 0.0;
        };

        s.low1_fps = tail_avg_fps(0.01);
        s.low01_fps = tail_avg_fps(0.001);
        return s;
    }

private:
    std::vector<double> dt_ms_;
    double total_dt_ms_ = 0.0;
    double max_dt_ms_ = 0.0;
    uint64_t hitches_33_ = 0;
    uint64_t hitches_50_ = 0;
    uint64_t hitches_100_ = 0;
    double total_present_ms_ = 0.0;
    double max_present_ms_ = 0.0;
    uint64_t sync_hist_[3] = {0, 0, 0};
    uint64_t tearing_frames_ = 0;
    uint64_t clock_hist_[4] = {0, 0, 0, 0};
    uint64_t total_clock_ticks_ = 0;
};

} // namespace perfopt
