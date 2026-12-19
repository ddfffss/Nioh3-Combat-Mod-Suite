#pragma once
// Phase 6: DX12 Architectural GPU X-Ray Anatomizer (Hotkey F8)
// Captures 60 consecutive frames of live ID3D12CommandQueue + ID3D12GraphicsCommandList activity
// with near-zero overhead when idle (single relaxed bool load).
// Exposes true Katana Engine DX12 GPU design flaws:
//   - Unbatched / consecutive ResourceBarrier storms & global UAV(NULL) full-GPU flushes
//   - Redundant SetPipelineState / SetDescriptorHeaps binds
//   - Over-fragmented ExecuteCommandLists / Queue Signal / Wait bubbles
//   - Zero-work / tiny Draw & Dispatch calls, CopyResource/CopyTextureRegion/ClearRTV/ClearDSV counts
//   - Per-PSO call frequency & geometry/threadgroup volume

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

class GpuXRay {
public:
    static constexpr uint32_t kCaptureFrames = 60u;

    struct CmdListState {
        ID3D12PipelineState* last_pso = nullptr;
        ID3D12DescriptorHeap* last_heaps[2]{};
        UINT last_heap_count = 0;
        bool last_op_was_barrier = false;
    };

    struct PsoStat {
        uint64_t draws = 0;
        uint64_t dispatches = 0;
        uint64_t indices = 0;
        uint64_t groups = 0;
    };

    bool active() const noexcept { return active_.load(std::memory_order_relaxed); }

    bool start_capture(const wchar_t* out_path) noexcept {
        bool expected = false;
        if (!active_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return false;
        }
        AcquireSRWLockExclusive(&lock_);
        wcsncpy_s(out_path_, MAX_PATH, out_path, _TRUNCATE);
        reset_counters_locked();
        frames_captured_ = 0;
        ReleaseSRWLockExclusive(&lock_);
        return true;
    }

    // Called once per Present(); stops capture and writes report once kCaptureFrames are collected.
    bool on_present_frame(uint32_t& out_frames) noexcept {
        if (!active_.load(std::memory_order_relaxed)) return false;
        AcquireSRWLockExclusive(&lock_);
        if (!active_.load(std::memory_order_relaxed)) {
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        ++frames_captured_;
        if (frames_captured_ < kCaptureFrames) {
            ReleaseSRWLockExclusive(&lock_);
            return false;
        }
        active_.store(false, std::memory_order_release);
        out_frames = frames_captured_;
        write_report_locked();
        ReleaseSRWLockExclusive(&lock_);
        return true;
    }

    void record_execute_lists(D3D12_COMMAND_LIST_TYPE qtype, UINT num_lists) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++exec_calls_;
        exec_lists_ += num_lists;
        if (qtype == D3D12_COMMAND_LIST_TYPE_DIRECT) ++exec_direct_;
        else if (qtype == D3D12_COMMAND_LIST_TYPE_COMPUTE) ++exec_compute_;
        else if (qtype == D3D12_COMMAND_LIST_TYPE_COPY) ++exec_copy_;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_queue_signal() noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++queue_signals_;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_queue_wait() noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++queue_waits_;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_reset(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* init_pso) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++cmd_resets_;
        auto& st = cl_state_[cl];
        st.last_pso = init_pso;
        st.last_heap_count = 0;
        st.last_heaps[0] = st.last_heaps[1] = nullptr;
        st.last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_set_pso(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++set_pso_calls_;
        auto& st = cl_state_[cl];
        if (pso && pso == st.last_pso) ++set_pso_redundant_;
        st.last_pso = pso;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_set_heaps(ID3D12GraphicsCommandList* cl, UINT n, ID3D12DescriptorHeap* const* heaps) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++set_heaps_calls_;
        auto& st = cl_state_[cl];
        if (n <= 2u && n == st.last_heap_count && heaps) {
            bool same = true;
            for (UINT i = 0; i < n; ++i) {
                if (heaps[i] != st.last_heaps[i]) {
                    same = false;
                    break;
                }
            }
            if (same) ++set_heaps_redundant_;
        }
        st.last_heap_count = (n <= 2u) ? n : 0u;
        if (heaps && n <= 2u) {
            for (UINT i = 0; i < n; ++i) st.last_heaps[i] = heaps[i];
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_barrier(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RESOURCE_BARRIER* b) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++barrier_calls_;
        barrier_total_ += n;
        if (n == 1u) ++barrier_single_calls_;
        auto& st = cl_state_[cl];
        if (st.last_op_was_barrier) ++barrier_consecutive_calls_;
        st.last_op_was_barrier = true;
        if (b) {
            for (UINT i = 0; i < n; ++i) {
                if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) {
                    ++barrier_transition_;
                    if (b[i].Transition.StateBefore == b[i].Transition.StateAfter) {
                        ++barrier_noop_transition_;
                    }
                    if ((b[i].Flags & D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY) != 0 ||
                        (b[i].Flags & D3D12_RESOURCE_BARRIER_FLAG_END_ONLY) != 0) {
                        ++barrier_split_;
                    }
                } else if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV) {
                    ++barrier_uav_;
                    if (b[i].UAV.pResource == nullptr) ++barrier_uav_null_;
                } else if (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_ALIASING) {
                    ++barrier_aliasing_;
                }
            }
        }
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_draw_indexed(ID3D12GraphicsCommandList* cl, UINT idx_cnt, UINT inst_cnt) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++draw_idx_calls_;
        if (idx_cnt == 0u || inst_cnt == 0u) ++draw_zero_work_;
        else if (idx_cnt <= 36u && inst_cnt == 1u) ++draw_tiny_;
        auto& st = cl_state_[cl];
        st.last_op_was_barrier = false;
        auto& ps = pso_stats_[st.last_pso];
        ++ps.draws;
        ps.indices += static_cast<uint64_t>(idx_cnt) * static_cast<uint64_t>(inst_cnt);
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_draw(ID3D12GraphicsCommandList* cl, UINT vtx_cnt, UINT inst_cnt) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++draw_nonidx_calls_;
        if (vtx_cnt == 0u || inst_cnt == 0u) ++draw_zero_work_;
        auto& st = cl_state_[cl];
        st.last_op_was_barrier = false;
        auto& ps = pso_stats_[st.last_pso];
        ++ps.draws;
        ps.indices += static_cast<uint64_t>(vtx_cnt) * static_cast<uint64_t>(inst_cnt);
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_dispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++dispatch_calls_;
        const uint64_t grp = static_cast<uint64_t>(x) * static_cast<uint64_t>(y) * static_cast<uint64_t>(z);
        if (grp == 0u) ++dispatch_zero_work_;
        else if (grp <= 4u) ++dispatch_tiny_;
        auto& st = cl_state_[cl];
        st.last_op_was_barrier = false;
        auto& ps = pso_stats_[st.last_pso];
        ++ps.dispatches;
        ps.groups += grp;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_exec_indirect(ID3D12GraphicsCommandList* cl, UINT max_cnt) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++exec_indirect_calls_;
        exec_indirect_max_sum_ += max_cnt;
        cl_state_[cl].last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_copy(ID3D12GraphicsCommandList* cl, int kind) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        if (kind == 0) ++copy_buf_calls_;
        else if (kind == 1) ++copy_tex_calls_;
        else ++copy_res_calls_;
        cl_state_[cl].last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_clear_rtv(ID3D12GraphicsCommandList* cl) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++clear_rtv_calls_;
        cl_state_[cl].last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_clear_dsv(ID3D12GraphicsCommandList* cl) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++clear_dsv_calls_;
        cl_state_[cl].last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    void record_om_set_rt(ID3D12GraphicsCommandList* cl) noexcept {
        if (!active()) return;
        AcquireSRWLockExclusive(&lock_);
        ++om_set_rt_calls_;
        cl_state_[cl].last_op_was_barrier = false;
        ReleaseSRWLockExclusive(&lock_);
    }

    // Unit-test accessors
    uint64_t barrier_consecutive() const noexcept { return barrier_consecutive_calls_; }
    uint64_t barrier_uav_null() const noexcept { return barrier_uav_null_; }
    uint64_t set_pso_redundant() const noexcept { return set_pso_redundant_; }

private:
    void reset_counters_locked() noexcept {
        cl_state_.clear();
        pso_stats_.clear();
        exec_calls_ = exec_lists_ = exec_direct_ = exec_compute_ = exec_copy_ = 0;
        queue_signals_ = queue_waits_ = cmd_resets_ = 0;
        set_pso_calls_ = set_pso_redundant_ = 0;
        set_heaps_calls_ = set_heaps_redundant_ = 0;
        barrier_calls_ = barrier_total_ = barrier_single_calls_ = barrier_consecutive_calls_ = 0;
        barrier_transition_ = barrier_noop_transition_ = barrier_split_ = 0;
        barrier_uav_ = barrier_uav_null_ = barrier_aliasing_ = 0;
        draw_idx_calls_ = draw_nonidx_calls_ = draw_zero_work_ = draw_tiny_ = 0;
        dispatch_calls_ = dispatch_zero_work_ = dispatch_tiny_ = 0;
        exec_indirect_calls_ = exec_indirect_max_sum_ = 0;
        copy_buf_calls_ = copy_tex_calls_ = copy_res_calls_ = 0;
        clear_rtv_calls_ = clear_dsv_calls_ = om_set_rt_calls_ = 0;
    }

    void write_report_locked() noexcept {
        FILE* f = _wfopen(out_path_, L"wb");
        if (!f) return;
        const double nf = frames_captured_ > 0 ? static_cast<double>(frames_captured_) : 1.0;
        std::fprintf(f, "========================================================================\n");
        std::fprintf(f, "Nioh3PerfOpt v1.2 DX12 GPU Architectural X-Ray (%u frames)\n", frames_captured_);
        std::fprintf(f, "========================================================================\n\n");

        std::fprintf(f, "[1. Command Queue & Submission Architecture (per-frame avg)]\n");
        std::fprintf(f, "  ExecuteCommandLists: %.1f/frame (lists=%.1f/frame | Direct=%.1f Compute=%.1f Copy=%.1f)\n",
                     exec_calls_ / nf, exec_lists_ / nf, exec_direct_ / nf, exec_compute_ / nf, exec_copy_ / nf);
        std::fprintf(f, "  CmdList::Reset:      %.1f/frame | Queue::Signal=%.1f/frame | Queue::Wait=%.1f/frame\n\n",
                     cmd_resets_ / nf, queue_signals_ / nf, queue_waits_ / nf);

        std::fprintf(f, "[2. ResourceBarrier & Pipeline Flush Audit (per-frame avg)]\n");
        std::fprintf(f, "  Barrier calls:       %.1f/frame (total barriers=%.1f/frame, avg %.2f/call)\n",
                     barrier_calls_ / nf, barrier_total_ / nf,
                     barrier_calls_ ? (static_cast<double>(barrier_total_) / static_cast<double>(barrier_calls_)) : 0.0);
        std::fprintf(f, "  Unbatched (N==1):    %.1f/frame (%.1f%% of calls)\n",
                     barrier_single_calls_ / nf,
                     barrier_calls_ ? (100.0 * static_cast<double>(barrier_single_calls_) / static_cast<double>(barrier_calls_)) : 0.0);
        std::fprintf(f, "  CONSECUTIVE calls:   %.1f/frame (ZERO work between barrier calls -> directly mergeable!)\n",
                     barrier_consecutive_calls_ / nf);
        std::fprintf(f, "  Transition:          %.1f/frame (noop Before==After: %.1f/frame | split Begin/End: %.1f/frame)\n",
                     barrier_transition_ / nf, barrier_noop_transition_ / nf, barrier_split_ / nf);
        std::fprintf(f, "  UAV barriers:        %.1f/frame (GLOBAL UAV(NULL) full-GPU flush: %.1f/frame!)\n",
                     barrier_uav_ / nf, barrier_uav_null_ / nf);
        std::fprintf(f, "  Aliasing barriers:   %.1f/frame\n\n", barrier_aliasing_ / nf);

        std::fprintf(f, "[3. State Binding & Redundancy Audit (per-frame avg)]\n");
        std::fprintf(f, "  SetPipelineState:    %.1f/frame (REDUNDANT same-PSO: %.1f/frame, %.1f%%)\n",
                     set_pso_calls_ / nf, set_pso_redundant_ / nf,
                     set_pso_calls_ ? (100.0 * static_cast<double>(set_pso_redundant_) / static_cast<double>(set_pso_calls_)) : 0.0);
        std::fprintf(f, "  SetDescriptorHeaps:  %.1f/frame (REDUNDANT same-heaps: %.1f/frame, %.1f%%)\n",
                     set_heaps_calls_ / nf, set_heaps_redundant_ / nf,
                     set_heaps_calls_ ? (100.0 * static_cast<double>(set_heaps_redundant_) / static_cast<double>(set_heaps_calls_)) : 0.0);
        std::fprintf(f, "  OMSetRenderTargets:  %.1f/frame | ClearRTV=%.1f/frame | ClearDSV=%.1f/frame\n\n",
                     om_set_rt_calls_ / nf, clear_rtv_calls_ / nf, clear_dsv_calls_ / nf);

        std::fprintf(f, "[4. Draw / Dispatch / Copy Breakdown (per-frame avg)]\n");
        std::fprintf(f, "  DrawIndexedInstanced: %.1f/frame | DrawInstanced: %.1f/frame | ExecuteIndirect: %.1f/frame (maxSum=%.1f)\n",
                     draw_idx_calls_ / nf, draw_nonidx_calls_ / nf, exec_indirect_calls_ / nf, exec_indirect_max_sum_ / nf);
        std::fprintf(f, "  Zero-work draws:      %.1f/frame | Tiny draws (<=12 tris, 1 inst): %.1f/frame\n",
                     draw_zero_work_ / nf, draw_tiny_ / nf);
        std::fprintf(f, "  Dispatch (Compute):   %.1f/frame (zero-work=%.1f, tiny<=4 grp=%.1f)\n",
                     dispatch_calls_ / nf, dispatch_zero_work_ / nf, dispatch_tiny_ / nf);
        std::fprintf(f, "  Copies:               CopyBuffer=%.1f | CopyTexture=%.1f | CopyResource=%.1f/frame\n\n",
                     copy_buf_calls_ / nf, copy_tex_calls_ / nf, copy_res_calls_ / nf);

        std::vector<std::pair<ID3D12PipelineState*, PsoStat>> top(pso_stats_.begin(), pso_stats_.end());
        std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) {
            return (a.second.draws + a.second.dispatches) > (b.second.draws + b.second.dispatches);
        });
        std::fprintf(f, "[5. Top 15 Most-Invoked PSOs (unique PSOs used=%zu)]\n", top.size());
        const size_t lim = std::min<size_t>(top.size(), 15u);
        for (size_t i = 0; i < lim; ++i) {
            const auto& [pso, st] = top[i];
            std::fprintf(f, "  #%02zu PSO=%p  draws=%.1f/f (idx=%.0f/f)  dispatches=%.1f/f (grp=%.0f/f)\n",
                         i + 1, static_cast<void*>(pso),
                         st.draws / nf, st.indices / nf, st.dispatches / nf, st.groups / nf);
        }
        std::fclose(f);
    }

    SRWLOCK lock_ = SRWLOCK_INIT;
    std::atomic<bool> active_{false};
    wchar_t out_path_[MAX_PATH]{};
    uint32_t frames_captured_ = 0;

    std::unordered_map<ID3D12GraphicsCommandList*, CmdListState> cl_state_;
    std::unordered_map<ID3D12PipelineState*, PsoStat> pso_stats_;

    uint64_t exec_calls_ = 0, exec_lists_ = 0, exec_direct_ = 0, exec_compute_ = 0, exec_copy_ = 0;
    uint64_t queue_signals_ = 0, queue_waits_ = 0, cmd_resets_ = 0;
    uint64_t set_pso_calls_ = 0, set_pso_redundant_ = 0;
    uint64_t set_heaps_calls_ = 0, set_heaps_redundant_ = 0;
    uint64_t barrier_calls_ = 0, barrier_total_ = 0, barrier_single_calls_ = 0, barrier_consecutive_calls_ = 0;
    uint64_t barrier_transition_ = 0, barrier_noop_transition_ = 0, barrier_split_ = 0;
    uint64_t barrier_uav_ = 0, barrier_uav_null_ = 0, barrier_aliasing_ = 0;
    uint64_t draw_idx_calls_ = 0, draw_nonidx_calls_ = 0, draw_zero_work_ = 0, draw_tiny_ = 0;
    uint64_t dispatch_calls_ = 0, dispatch_zero_work_ = 0, dispatch_tiny_ = 0;
    uint64_t exec_indirect_calls_ = 0, exec_indirect_max_sum_ = 0;
    uint64_t copy_buf_calls_ = 0, copy_tex_calls_ = 0, copy_res_calls_ = 0;
    uint64_t clear_rtv_calls_ = 0, clear_dsv_calls_ = 0, om_set_rt_calls_ = 0;
};

} // namespace perfopt
