#pragma once
// Phase 7: Hardware DX12 GPU Timestamp Pass Profiler (Hotkey F8 -> Nioh3PerfOpt_gpu_passes.txt)
// Measures REAL millisecond-level GPU execution time on the RTX 4060 Direct Queue using
// ID3D12QueryHeap (D3D12_QUERY_TYPE_TIMESTAMP) + 32 KB readback buffer (zero GPU stall:
// resolves only slots owned by each command list on Close(), reads back 6 Presents later).
// Attributes every pass, PSO, and Direct command list with exact GPU ms, % of frame,
// GFX/CMP type, RTV/DSV formats, shader bytecode hash/size, draw/dispatch volume, and barriers.

#include <d3d12.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace perfopt {

struct PsoMeta {
    bool is_compute = false;
    uint8_t num_rtv = 0;
    uint16_t rtv_fmt0 = 0;
    uint16_t dsv_fmt = 0;
    uint32_t shader_bytes = 0;
    uint64_t shader_hash = 0;
};

inline uint64_t hash_shader_bytes(const void* data, size_t len) noexcept {
    if (!data || len == 0) return 0;
    const auto* p = static_cast<const uint8_t*>(data);
    uint64_t h = 0xCBF29CE484222325ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 0x100000001B3ULL;
    }
    return h;
}

class GpuTimestampProfiler {
public:
    static constexpr uint32_t kMaxSlots = 4096u;
    static constexpr uint32_t kWaitFramesAfterCapture = 6u;

    enum class State : uint32_t {
        Idle = 0,
        Armed = 1,     // Waiting for next Present() boundary to start a clean full frame
        Recording = 2, // Recording timestamps on Direct command lists for 1 complete frame
        Waiting = 3,   // Waiting 6 Presents for GPU to finish before Map() readback
    };

    struct Span {
        uint32_t slot_begin = 0;
        uint32_t slot_end = 0;
        uint32_t cl_seq = 0;
        ID3D12PipelineState* pso = nullptr;
        uint8_t kind = 0; // 0=GFX, 1=CMP, 2=IND, 3=CPY_BUF, 4=CPY_TEX, 5=CLR, 6=META(DLSS), 7=RT
        uint32_t draws = 0;
        uint32_t dispatches = 0;
        uint64_t work_units = 0; // indices/vertices or threadgroups
        uint32_t barriers = 0;
    };

    struct ClTrack {
        uint32_t cl_seq = 0;
        uint32_t active_span = 0xFFFFFFFFu;
        ID3D12PipelineState* cur_pso = nullptr;
        uint32_t pending_barriers = 0;
        std::vector<uint32_t> slots; // exact slots written by THIS command list (thread-safe resolve!)
    };

    bool is_recording() const noexcept {
        return state_.load(std::memory_order_acquire) == static_cast<uint32_t>(State::Recording);
    }

    bool is_active() const noexcept {
        return state_.load(std::memory_order_acquire) != static_cast<uint32_t>(State::Idle);
    }

    void register_device(ID3D12Device* dev) noexcept {
        if (!dev) return;
        AcquireSRWLockExclusive(&lock_);
        if (!device_) {
            device_ = dev;
            device_->AddRef();
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void register_direct_queue(ID3D12CommandQueue* q) noexcept {
        if (!q) return;
        AcquireSRWLockExclusive(&lock_);
        if (!direct_queue_) {
            direct_queue_ = q;
            direct_queue_->AddRef();
            UINT64 freq = 0;
            if (SUCCEEDED(q->GetTimestampFrequency(&freq)) && freq > 0) {
                gpu_freq_hz_ = freq;
            }
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void register_pso_meta(ID3D12PipelineState* pso, const PsoMeta& meta) noexcept {
        if (!pso) return;
        AcquireSRWLockExclusive(&meta_lock_);
        pso_meta_[pso] = meta;
        ReleaseSRWLockExclusive(&meta_lock_);
    }

    void register_cmd_list_type(ID3D12GraphicsCommandList* cl, D3D12_COMMAND_LIST_TYPE t) noexcept {
        if (!cl) return;
        AcquireSRWLockExclusive(&cltype_lock_);
        cl_types_[cl] = t;
        ReleaseSRWLockExclusive(&cltype_lock_);
    }

    bool is_direct_list(ID3D12GraphicsCommandList* cl) noexcept {
        bool ok = false;
        AcquireSRWLockShared(&cltype_lock_);
        if (auto it = cl_types_.find(cl); it != cl_types_.end()) {
            ok = (it->second == D3D12_COMMAND_LIST_TYPE_DIRECT);
        }
        ReleaseSRWLockShared(&cltype_lock_);
        return ok;
    }

    bool arm(const wchar_t* out_path) noexcept {
        AcquireSRWLockExclusive(&lock_);
        if (state_.load(std::memory_order_relaxed) != static_cast<uint32_t>(State::Idle)) {
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        if (!ensure_resources_locked()) {
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        wcsncpy_s(out_path_, MAX_PATH, out_path, _TRUNCATE);
        spans_.clear();
        cl_tracks_.clear();
        std::memset(slot_resolved_, 0, sizeof(slot_resolved_));
        next_slot_ = 0;
        next_cl_seq_ = 0;
        wait_frames_left_ = 0;
        state_.store(static_cast<uint32_t>(State::Armed), std::memory_order_release);
        ReleaseSRWLockExclusive(&lock_);
        return true;
    }

    // Called once per Present(). Returns true when the readback report has been written.
    bool on_present(double frame_dt_ms, uint32_t& out_spans, double& out_gpu_ms) noexcept {
        const auto st = static_cast<State>(state_.load(std::memory_order_acquire));
        if (st == State::Idle) return false;

        AcquireSRWLockExclusive(&lock_);
        const auto cur = static_cast<State>(state_.load(std::memory_order_relaxed));
        if (cur == State::Armed) {
            spans_.clear();
            cl_tracks_.clear();
            std::memset(slot_resolved_, 0, sizeof(slot_resolved_));
            next_slot_ = 0;
            next_cl_seq_ = 0;
            state_.store(static_cast<uint32_t>(State::Recording), std::memory_order_release);
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        if (cur == State::Recording) {
            captured_wall_ms_ = frame_dt_ms;
            wait_frames_left_ = kWaitFramesAfterCapture;
            state_.store(static_cast<uint32_t>(State::Waiting), std::memory_order_release);
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        if (cur == State::Waiting) {
            if (wait_frames_left_ > 1u) {
                --wait_frames_left_;
                ReleaseSRWLockExclusive(&lock_);
                return false;
            }
            out_spans = static_cast<uint32_t>(spans_.size());
            out_gpu_ms = write_report_locked();
            cl_tracks_.clear();
            state_.store(static_cast<uint32_t>(State::Idle), std::memory_order_release);
            ReleaseSRWLockExclusive(&lock_);
            return true;
        }
        ReleaseSRWLockExclusive(&lock_);
        return false;
    }

    void on_set_pso(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) noexcept {
        if (!is_recording() || !is_direct_list(cl)) return;
        AcquireSRWLockExclusive(&lock_);
        if (is_recording()) {
            cl_tracks_[cl].cur_pso = pso;
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void on_barrier(ID3D12GraphicsCommandList* cl, UINT n) noexcept {
        if (!is_recording() || !is_direct_list(cl)) return;
        AcquireSRWLockExclusive(&lock_);
        if (is_recording()) {
            cl_tracks_[cl].pending_barriers += n;
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    template <typename OrigEndQueryFn>
    void on_work(ID3D12GraphicsCommandList* cl, uint8_t kind, uint64_t units,
                 ID3D12PipelineState* fallback_pso, OrigEndQueryFn&& orig_end_query) noexcept {
        if (!is_recording() || !is_direct_list(cl)) return;
        AcquireSRWLockExclusive(&lock_);
        if (!is_recording() || !query_heap_) {
            ReleaseSRWLockExclusive(&lock_);
            return;
        }
        auto& tr = cl_tracks_[cl];
        if (tr.cl_seq == 0u) tr.cl_seq = ++next_cl_seq_;
        if (!tr.cur_pso && fallback_pso) tr.cur_pso = fallback_pso;

        // Keep Copy/Clear/MetaCommand spans cleanly separate from graphics/compute PSOs.
        ID3D12PipelineState* effective_pso = (kind >= 3u) ? nullptr : tr.cur_pso;

        const bool need_new = (tr.active_span == 0xFFFFFFFFu) ||
                              (spans_[tr.active_span].pso != effective_pso) ||
                              (spans_[tr.active_span].kind != kind);
        if (need_new) {
            if (next_slot_ + 2u < kMaxSlots) {
                const uint32_t ts_slot = next_slot_++;
                orig_end_query(cl, query_heap_, D3D12_QUERY_TYPE_TIMESTAMP, ts_slot);
                tr.slots.push_back(ts_slot);
                if (tr.active_span != 0xFFFFFFFFu) {
                    spans_[tr.active_span].slot_end = ts_slot;
                }
                Span sp{};
                sp.slot_begin = ts_slot;
                sp.slot_end = ts_slot;
                sp.cl_seq = tr.cl_seq;
                sp.pso = effective_pso;
                sp.kind = kind;
                sp.barriers = tr.pending_barriers;
                tr.pending_barriers = 0;
                tr.active_span = static_cast<uint32_t>(spans_.size());
                spans_.push_back(sp);
            }
        }
        if (tr.active_span != 0xFFFFFFFFu) {
            auto& sp = spans_[tr.active_span];
            if (kind == 1u) ++sp.dispatches;
            else ++sp.draws;
            sp.work_units += units;
            if (tr.pending_barriers > 0u) {
                sp.barriers += tr.pending_barriers;
                tr.pending_barriers = 0;
            }
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    template <typename OrigEndQueryFn, typename OrigResolveQueryFn>
    void on_close(ID3D12GraphicsCommandList* cl, OrigEndQueryFn&& orig_end_query,
                  OrigResolveQueryFn&& orig_resolve_query) noexcept {
        if (!is_active() || !is_direct_list(cl)) return;
        AcquireSRWLockExclusive(&lock_);
        auto it = cl_tracks_.find(cl);
        if (it == cl_tracks_.end() || !query_heap_ || !readback_buf_) {
            ReleaseSRWLockExclusive(&lock_);
            return;
        }
        auto& tr = it->second;
        if (tr.active_span != 0xFFFFFFFFu && next_slot_ < kMaxSlots) {
            const uint32_t end_slot = next_slot_++;
            orig_end_query(cl, query_heap_, D3D12_QUERY_TYPE_TIMESTAMP, end_slot);
            tr.slots.push_back(end_slot);
            spans_[tr.active_span].slot_end = end_slot;
        }
        // Coalesce ONLY the slots written by THIS command list into contiguous ResolveQueryData runs
        // (100% thread-safe when multiple Direct command lists record in parallel!).
        if (!tr.slots.empty()) {
            std::sort(tr.slots.begin(), tr.slots.end());
            size_t i = 0;
            while (i < tr.slots.size()) {
                const uint32_t run_start = tr.slots[i];
                uint32_t run_len = 1u;
                slot_resolved_[run_start] = 1u;
                while (i + run_len < tr.slots.size() && tr.slots[i + run_len] == run_start + run_len) {
                    slot_resolved_[run_start + run_len] = 1u;
                    ++run_len;
                }
                orig_resolve_query(cl, query_heap_, D3D12_QUERY_TYPE_TIMESTAMP,
                                   run_start, run_len, readback_buf_,
                                   static_cast<UINT64>(run_start) * sizeof(uint64_t));
                i += run_len;
            }
        }
        cl_tracks_.erase(it);
        ReleaseSRWLockExclusive(&lock_);
    }

    // Pure helpers for unit testing duration conversion & slot coalescing
    static double ticks_to_ms(uint64_t t0, uint64_t t1, uint64_t freq_hz) noexcept {
        if (t1 <= t0 || freq_hz == 0) return 0.0;
        return static_cast<double>(t1 - t0) * 1000.0 / static_cast<double>(freq_hz);
    }

    static std::vector<std::pair<uint32_t, uint32_t>> coalesce_slot_runs(std::vector<uint32_t> slots) {
        std::vector<std::pair<uint32_t, uint32_t>> runs;
        if (slots.empty()) return runs;
        std::sort(slots.begin(), slots.end());
        size_t i = 0;
        while (i < slots.size()) {
            const uint32_t start = slots[i];
            uint32_t len = 1u;
            while (i + len < slots.size() && slots[i + len] == start + len) ++len;
            runs.emplace_back(start, len);
            i += len;
        }
        return runs;
    }

private:
    bool ensure_resources_locked() noexcept {
        if (query_heap_ && readback_buf_ && gpu_freq_hz_ > 0) return true;
        if (!device_ || !direct_queue_) return false;
        if (gpu_freq_hz_ == 0) {
            UINT64 freq = 0;
            if (FAILED(direct_queue_->GetTimestampFrequency(&freq)) || freq == 0) return false;
            gpu_freq_hz_ = freq;
        }
        if (!query_heap_) {
            D3D12_QUERY_HEAP_DESC qhd{};
            qhd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            qhd.Count = kMaxSlots;
            if (FAILED(device_->CreateQueryHeap(&qhd, __uuidof(ID3D12QueryHeap),
                                                reinterpret_cast<void**>(&query_heap_)))) {
                return false;
            }
        }
        if (!readback_buf_) {
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC rd{};
            rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            rd.Width = static_cast<UINT64>(kMaxSlots) * sizeof(uint64_t);
            rd.Height = 1;
            rd.DepthOrArraySize = 1;
            rd.MipLevels = 1;
            rd.Format = DXGI_FORMAT_UNKNOWN;
            rd.SampleDesc.Count = 1;
            rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                        D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                        __uuidof(ID3D12Resource),
                                                        reinterpret_cast<void**>(&readback_buf_)))) {
                return false;
            }
        }
        return true;
    }

    double write_report_locked() noexcept {
        if (!readback_buf_ || gpu_freq_hz_ == 0 || spans_.empty()) return 0.0;
        void* mapped = nullptr;
        D3D12_RANGE rr{0, static_cast<SIZE_T>(next_slot_) * sizeof(uint64_t)};
        if (FAILED(readback_buf_->Map(0, &rr, &mapped)) || !mapped) return 0.0;

        const auto* ts = static_cast<const uint64_t*>(mapped);

        struct PsoAgg {
            double ms = 0.0;
            uint32_t spans = 0;
            uint32_t draws = 0;
            uint32_t dispatches = 0;
            uint64_t units = 0;
            uint32_t barriers = 0;
            uint8_t kind = 0;
        };
        struct ClAgg {
            double active_ms = 0.0;
            uint64_t min_ts = UINT64_MAX;
            uint64_t max_ts = 0;
            uint32_t spans = 0;
            uint32_t draws = 0;
            uint32_t dispatches = 0;
            uint32_t barriers = 0;
        };
        std::unordered_map<ID3D12PipelineState*, PsoAgg> by_pso;
        std::unordered_map<uint32_t, ClAgg> by_cl;
        double cat_ms[8]{};
        double total_gpu_ms = 0.0;
        uint64_t min_ts = UINT64_MAX, max_ts = 0;

        struct TimedSpan {
            double ms;
            Span sp;
        };
        std::vector<TimedSpan> timed;
        timed.reserve(spans_.size());

        for (const auto& sp : spans_) {
            if (sp.slot_end <= sp.slot_begin || sp.slot_end >= next_slot_) continue;
            if (!slot_resolved_[sp.slot_begin] || !slot_resolved_[sp.slot_end]) continue;
            const uint64_t t0 = ts[sp.slot_begin];
            const uint64_t t1 = ts[sp.slot_end];
            if (t0 == 0 || t1 == 0 || t1 < t0) continue;
            const double ms = ticks_to_ms(t0, t1, gpu_freq_hz_);
            if (ms > 50.0) continue; // ignore outlier wrap/unwritten slots
            if (t0 < min_ts) min_ts = t0;
            if (t1 > max_ts) max_ts = t1;
            total_gpu_ms += ms;
            cat_ms[sp.kind & 7u] += ms;

            // Give each non-PSO category (CopyBuf/CopyTex/Clear/MetaCmd) its own synthetic bucket key
            // so DLSS MetaCommand, CopyTexture, CopyBuffer, and Clear never merge into one bucket!
            auto* bucket_key = sp.pso ? sp.pso
                                      : reinterpret_cast<ID3D12PipelineState*>(static_cast<uintptr_t>(0x10u + (sp.kind & 7u)));
            auto& agg = by_pso[bucket_key];
            agg.ms += ms;
            ++agg.spans;
            agg.draws += sp.draws;
            agg.dispatches += sp.dispatches;
            agg.units += sp.work_units;
            agg.barriers += sp.barriers;
            agg.kind = sp.kind;

            auto& ca = by_cl[sp.cl_seq];
            ca.active_ms += ms;
            if (t0 < ca.min_ts) ca.min_ts = t0;
            if (t1 > ca.max_ts) ca.max_ts = t1;
            ++ca.spans;
            ca.draws += sp.draws;
            ca.dispatches += sp.dispatches;
            ca.barriers += sp.barriers;

            timed.push_back({ms, sp});
        }

        const double wall_gpu_span_ms = (max_ts > min_ts) ? ticks_to_ms(min_ts, max_ts, gpu_freq_hz_) : total_gpu_ms;
        const double bubble_ms = (wall_gpu_span_ms > total_gpu_ms) ? (wall_gpu_span_ms - total_gpu_ms) : 0.0;

        D3D12_RANGE wr{0, 0};
        readback_buf_->Unmap(0, &wr);

        FILE* f = _wfopen(out_path_, L"wb");
        if (f) {
            std::fprintf(f, "========================================================================\n");
            std::fprintf(f, "Nioh3PerfOpt v1.5 RTX Hardware GPU Timestamp Pass Profile (1 Direct Frame)\n");
            std::fprintf(f, "GPU Timestamp Freq = %llu Hz | Slots Used = %u / %u | Timed Spans = %zu | Direct CLs = %zu\n",
                         static_cast<unsigned long long>(gpu_freq_hz_), next_slot_, kMaxSlots,
                         timed.size(), by_cl.size());
            std::fprintf(f, "========================================================================\n\n");

            std::fprintf(f, "[1. Frame GPU Time Summary]\n");
            std::fprintf(f, "  Wall Present dt:      %.3f ms\n", captured_wall_ms_);
            std::fprintf(f, "  GPU First->Last Span: %.3f ms\n", wall_gpu_span_ms);
            std::fprintf(f, "  GPU Active Sum:       %.3f ms  |  Inter-List/Queue Bubbles: %.3f ms (%.1f%%)\n",
                         total_gpu_ms, bubble_ms,
                         wall_gpu_span_ms > 0.0 ? (100.0 * bubble_ms / wall_gpu_span_ms) : 0.0);
            std::fprintf(f, "  Category Breakdown:   GFX=%.3f | CMP=%.3f | IND=%.3f | CPY_BUF=%.3f | CPY_TEX=%.3f | CLR=%.3f | META(DLSS)=%.3f ms\n\n",
                         cat_ms[0], cat_ms[1], cat_ms[2], cat_ms[3], cat_ms[4], cat_ms[5], cat_ms[6]);

            std::vector<std::pair<ID3D12PipelineState*, PsoAgg>> top_pso(by_pso.begin(), by_pso.end());
            std::sort(top_pso.begin(), top_pso.end(), [](const auto& a, const auto& b) {
                return a.second.ms > b.second.ms;
            });

            std::fprintf(f, "[2. Top 25 Heaviest PSOs / Ops by REAL GPU Milliseconds (unique=%zu)]\n", top_pso.size());
            const size_t plim = std::min<size_t>(top_pso.size(), 25u);
            static const char* kKindNm[8] = {"GFX", "CMP", "IND", "CBUF", "CTEX", "CLR", "META", "RT"};
            AcquireSRWLockShared(&meta_lock_);
            for (size_t i = 0; i < plim; ++i) {
                const auto& [pso, a] = top_pso[i];
                const bool is_synth = (reinterpret_cast<uintptr_t>(pso) < 0x100u);
                PsoMeta m{};
                if (!is_synth) {
                    if (auto it = pso_meta_.find(pso); it != pso_meta_.end()) m = it->second;
                }
                const char* tag = is_synth ? kKindNm[a.kind & 7u] : (m.is_compute ? "CMP" : "GFX");
                const double pct = total_gpu_ms > 0.0 ? (100.0 * a.ms / total_gpu_ms) : 0.0;
                std::fprintf(f, "  #%02zu %6.3f ms (%4.1f%%) | %-4s rtv=%u(fmt=%u) dsv=%u sh=%uB(0x%016llX) | spans=%u drw=%u dsp=%u units=%llu bar=%u\n",
                             i + 1, a.ms, pct, tag,
                             static_cast<unsigned>(m.num_rtv), static_cast<unsigned>(m.rtv_fmt0),
                             static_cast<unsigned>(m.dsv_fmt), m.shader_bytes,
                             static_cast<unsigned long long>(m.shader_hash),
                             a.spans, a.draws, a.dispatches,
                             static_cast<unsigned long long>(a.units), a.barriers);
            }

            std::sort(timed.begin(), timed.end(), [](const auto& a, const auto& b) { return a.ms > b.ms; });
            std::fprintf(f, "\n[3. Top 20 Heaviest Single Pass Spans]\n");
            const size_t slim = std::min<size_t>(timed.size(), 20u);
            for (size_t i = 0; i < slim; ++i) {
                const auto& ts_it = timed[i];
                PsoMeta m{};
                if (ts_it.sp.pso) {
                    if (auto it = pso_meta_.find(ts_it.sp.pso); it != pso_meta_.end()) m = it->second;
                }
                std::fprintf(f, "  #%02zu %6.3f ms | cl#%02u %-4s | rtv=%u(fmt=%u) dsv=%u sh=%uB(0x%016llX) | drw=%u dsp=%u units=%llu bar=%u\n",
                             i + 1, ts_it.ms, ts_it.sp.cl_seq, kKindNm[ts_it.sp.kind & 7u],
                             static_cast<unsigned>(m.num_rtv), static_cast<unsigned>(m.rtv_fmt0),
                             static_cast<unsigned>(m.dsv_fmt), m.shader_bytes,
                             static_cast<unsigned long long>(m.shader_hash),
                             ts_it.sp.draws, ts_it.sp.dispatches,
                             static_cast<unsigned long long>(ts_it.sp.work_units), ts_it.sp.barriers);
            }
            ReleaseSRWLockShared(&meta_lock_);

            std::vector<std::pair<uint32_t, ClAgg>> cls(by_cl.begin(), by_cl.end());
            std::sort(cls.begin(), cls.end(), [](const auto& a, const auto& b) {
                return a.second.min_ts < b.second.min_ts;
            });
            std::fprintf(f, "\n[4. Direct Command List Timeline (Execution Order, %zu lists)]\n", cls.size());
            uint64_t prev_end = 0;
            for (const auto& [seq, ca] : cls) {
                const double rel_start = (min_ts < UINT64_MAX && ca.min_ts >= min_ts)
                                             ? ticks_to_ms(min_ts, ca.min_ts, gpu_freq_hz_)
                                             : 0.0;
                const double span_ms = (ca.max_ts > ca.min_ts) ? ticks_to_ms(ca.min_ts, ca.max_ts, gpu_freq_hz_) : 0.0;
                const double gap_ms = (prev_end > 0 && ca.min_ts > prev_end)
                                          ? ticks_to_ms(prev_end, ca.min_ts, gpu_freq_hz_)
                                          : 0.0;
                if (ca.max_ts > prev_end) prev_end = ca.max_ts;
                std::fprintf(f, "  cl#%02u @ +%6.3f ms (gap=%5.3f ms) | wall=%6.3f ms active=%6.3f ms | spans=%u drw=%u dsp=%u bar=%u\n",
                             seq, rel_start, gap_ms, span_ms, ca.active_ms,
                             ca.spans, ca.draws, ca.dispatches, ca.barriers);
            }
            std::fclose(f);
        }
        return total_gpu_ms;
    }

    SRWLOCK lock_ = SRWLOCK_INIT;
    SRWLOCK meta_lock_ = SRWLOCK_INIT;
    SRWLOCK cltype_lock_ = SRWLOCK_INIT;
    std::atomic<uint32_t> state_{static_cast<uint32_t>(State::Idle)};

    ID3D12Device* device_ = nullptr;
    ID3D12CommandQueue* direct_queue_ = nullptr;
    ID3D12QueryHeap* query_heap_ = nullptr;
    ID3D12Resource* readback_buf_ = nullptr;
    UINT64 gpu_freq_hz_ = 0;

    wchar_t out_path_[MAX_PATH]{};
    double captured_wall_ms_ = 0.0;
    uint32_t next_slot_ = 0;
    uint32_t next_cl_seq_ = 0;
    uint32_t wait_frames_left_ = 0;
    uint8_t slot_resolved_[kMaxSlots]{};

    std::vector<Span> spans_;
    std::unordered_map<ID3D12GraphicsCommandList*, ClTrack> cl_tracks_;
    std::unordered_map<ID3D12PipelineState*, PsoMeta> pso_meta_;
    std::unordered_map<ID3D12GraphicsCommandList*, D3D12_COMMAND_LIST_TYPE> cl_types_;
};

} // namespace perfopt
