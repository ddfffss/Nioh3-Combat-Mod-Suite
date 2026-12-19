#pragma once
// Phase 6B / 7B: Lossless DX12 Architectural GPU Pipeline Optimizer v2 (ZERO visual quality loss!)
// Directly fixes Katana Engine's DX12 GPU & Replay-Thread architectural flaws:
//   1. Barrier Coalescing: Merges ~800/frame consecutive unbatched ResourceBarrier(1) calls into
//      properly batched ResourceBarrier(N) calls (1 hardware L2/SM sync per pass boundary).
//   2. UAV Barrier Deduplication & Transition Collapsing:
//      - Collapses duplicate UAV(res) or UAV(res) subsumed by UAV(NULL) in the same batch.
//      - Collapses UAV(res) subsumed by a full-resource TRANSITION(res) entering/leaving UAV state.
//      - Collapses A->B + B->C same-resource transitions in the same batch into A->C (or drops A==C).
//   3. Lossless DX12 State Redundancy Elimination v2 (zero-lock per-CL state cache):
//      - SetPipelineState (~26-32% redundant)
//      - SetGraphicsRootSignature / SetComputeRootSignature (avoids NVIDIA driver root-binding invalidation)
//      - OMSetRenderTargets (~160/f, avoids redundant NVIDIA ROP/DCC tile cache flushes)
//      - IASetPrimitiveTopology, RSSetViewports, RSSetScissorRects, OMSetBlendFactor, OMSetStencilRef,
//        IASetIndexBuffer (cuts SynergisticDispatcherTask -> nvwgf2umx.dll CPU overhead)
//   4. Zero-Work Draw / Dispatch / CopyBuffer Filtering.
//
// Thread-safety: Per DX12 specification, each ID3D12GraphicsCommandList is recorded by one thread
// at a time. Lookup uses a lock-free fixed-size pointer table (SRWLock only on first-time insert).

#include <d3d12.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <new>

namespace perfopt {

class Dx12GpuOpt {
public:
    static constexpr uint32_t kMaxPending = 64u;
    static constexpr uint32_t kTableSlots = 1024u; // power of 2
    static constexpr uint32_t kMaxVpSc = 16u;
    static constexpr uint32_t kMaxRtvs = 8u;

    struct ClState {
        ID3D12GraphicsCommandList* cl = nullptr;

        // Cached DX12 command-list state (invalidated on Reset / ClearState / ExecuteBundle / MetaCommand)
        ID3D12PipelineState* last_pso = nullptr;
        ID3D12RootSignature* last_gfx_rs = nullptr;
        ID3D12RootSignature* last_cmp_rs = nullptr;

        bool has_topo = false;
        D3D12_PRIMITIVE_TOPOLOGY last_topo = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;

        bool has_vp = false;
        uint32_t num_vp = 0;
        D3D12_VIEWPORT last_vp[kMaxVpSc]{};

        bool has_sc = false;
        uint32_t num_sc = 0;
        D3D12_RECT last_sc[kMaxVpSc]{};

        bool has_blend = false;
        float last_blend[4]{};

        bool has_stencil = false;
        uint32_t last_stencil = 0;

        bool has_ibv = false;
        bool ibv_is_null = true;
        D3D12_INDEX_BUFFER_VIEW last_ibv{};

        bool has_rt = false;
        bool rt_single = false;
        bool rt_has_dsv = false;
        uint32_t rt_count = 0;
        SIZE_T rt_ptrs[kMaxRtvs]{};
        SIZE_T rt_dsv_ptr = 0;

        uint32_t pending_count = 0;
        bool has_uav_null = false;
        D3D12_RESOURCE_BARRIER pending[kMaxPending]{};

        // Per-command-list plain telemetry counters (zero lock-xadd on hot path!)
        uint64_t barrier_in_calls = 0;
        uint64_t barrier_out_calls = 0;
        uint64_t barrier_in_count = 0;
        uint64_t barrier_out_count = 0;
        uint64_t uav_deduped = 0;
        uint64_t trans_collapsed = 0;
        uint64_t pso_calls = 0;
        uint64_t pso_deduped = 0;
        uint64_t rs_calls = 0;
        uint64_t rs_deduped = 0;
        uint64_t rt_calls = 0;
        uint64_t rt_deduped = 0;
        uint64_t misc_state_calls = 0;
        uint64_t misc_state_deduped = 0;
        uint64_t zero_work_skipped = 0;

        void clear_cached_state(ID3D12PipelineState* init_pso) noexcept {
            last_pso = init_pso;
            last_gfx_rs = nullptr;
            last_cmp_rs = nullptr;
            has_topo = false;
            has_vp = false;
            has_sc = false;
            has_blend = false;
            has_stencil = false;
            has_ibv = false;
            has_rt = false;
        }
    };

    static inline uint32_t hash_ptr(const void* p) noexcept {
        uint64_t x = reinterpret_cast<uintptr_t>(p);
        x ^= x >> 33;
        x *= 0xFF51AFD7ED558CCDULL;
        x ^= x >> 33;
        return static_cast<uint32_t>(x);
    }

    static inline bool transition_subsumes_uav(const D3D12_RESOURCE_BARRIER& tr, ID3D12Resource* res) noexcept {
        return res != nullptr &&
               tr.Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION &&
               tr.Flags == D3D12_RESOURCE_BARRIER_FLAG_NONE &&
               tr.Transition.pResource == res &&
               tr.Transition.Subresource == D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES &&
               ((tr.Transition.StateBefore & D3D12_RESOURCE_STATE_UNORDERED_ACCESS) != 0 ||
                (tr.Transition.StateAfter & D3D12_RESOURCE_STATE_UNORDERED_ACCESS) != 0);
    }

    // Lock-free hot lookup with 1-cycle thread-local MRU cache (same CL repeats 50-300x on replay thread).
    ClState* get_or_create(ID3D12GraphicsCommandList* cl) noexcept {
        if (!cl) return nullptr;
        thread_local const Dx12GpuOpt* tl_owner = nullptr;
        thread_local ID3D12GraphicsCommandList* tl_cl = nullptr;
        thread_local ClState* tl_st = nullptr;
        if (tl_owner == this && tl_cl == cl) [[likely]] {
            return tl_st;
        }
        const uint32_t h0 = hash_ptr(cl) & (kTableSlots - 1u);
        for (uint32_t probe = 0; probe < 32u; ++probe) {
            const uint32_t idx = (h0 + probe) & (kTableSlots - 1u);
            ClState* st = table_[idx].load(std::memory_order_acquire);
            if (!st) break;
            if (st->cl == cl) {
                tl_owner = this;
                tl_cl = cl;
                tl_st = st;
                return st;
            }
        }
        AcquireSRWLockExclusive(&insert_lock_);
        ClState* res = nullptr;
        for (uint32_t probe = 0; probe < kTableSlots; ++probe) {
            const uint32_t idx = (h0 + probe) & (kTableSlots - 1u);
            ClState* st = table_[idx].load(std::memory_order_relaxed);
            if (st && st->cl == cl) {
                res = st;
                break;
            }
            if (!st) {
                st = new (std::nothrow) ClState{};
                if (st) {
                    st->cl = cl;
                    table_[idx].store(st, std::memory_order_release);
                }
                res = st;
                break;
            }
        }
        ReleaseSRWLockExclusive(&insert_lock_);
        if (res) {
            tl_owner = this;
            tl_cl = cl;
            tl_st = res;
        }
        return res;
    }

    // Flush any queued barriers on `cl` as ONE single batched DX12 ResourceBarrier call.
    template <typename OrigBarrierFn>
    static inline void flush_state(ClState* st, ID3D12GraphicsCommandList* cl, OrigBarrierFn&& orig_barrier) noexcept {
        if (!st || st->pending_count == 0u) return;
        const uint32_t cnt = st->pending_count;
        st->pending_count = 0u;
        st->has_uav_null = false;
        ++st->barrier_out_calls;
        st->barrier_out_count += cnt;
        orig_barrier(cl, cnt, st->pending);
    }

    template <typename OrigBarrierFn>
    void flush(ID3D12GraphicsCommandList* cl, OrigBarrierFn&& orig_barrier) noexcept {
        ClState* st = get_or_create(cl);
        if (st && st->pending_count > 0u) {
            flush_state(st, cl, orig_barrier);
        }
    }

    // Queue barriers with lossless coalescing, UAV deduplication, transition-UAV subsumption,
    // and A->B->C transition collapsing.
    template <typename OrigBarrierFn>
    void queue_barriers(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RESOURCE_BARRIER* b,
                        OrigBarrierFn&& orig_barrier) noexcept {
        if (!b || n == 0u) return;
        ClState* st = get_or_create(cl);
        if (!st) {
            orig_barrier(cl, n, b);
            return;
        }
        ++st->barrier_in_calls;
        st->barrier_in_count += n;

        for (UINT i = 0; i < n; ++i) {
            const D3D12_RESOURCE_BARRIER& cur = b[i];

            if (cur.Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) {
                if (cur.Transition.StateBefore == cur.Transition.StateAfter) {
                    ++st->trans_collapsed;
                    continue;
                }
                // Full-resource transition touching UAV state subsumes any earlier UAV(res) in this batch!
                if (transition_subsumes_uav(cur, cur.Transition.pResource)) {
                    uint32_t write_idx = 0u;
                    for (uint32_t j = 0u; j < st->pending_count; ++j) {
                        if (st->pending[j].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV &&
                            st->pending[j].UAV.pResource == cur.Transition.pResource) {
                            ++st->uav_deduped;
                            continue;
                        }
                        if (write_idx != j) st->pending[write_idx] = st->pending[j];
                        ++write_idx;
                    }
                    st->pending_count = write_idx;
                }
                // Check if an existing non-split transition for the exact same (pResource, Subresource)
                // ends where this transition begins: A->B + B->C => A->C (or drop if A==C).
                if (cur.Flags == D3D12_RESOURCE_BARRIER_FLAG_NONE) {
                    bool merged = false;
                    for (uint32_t j = st->pending_count; j > 0u; --j) {
                        D3D12_RESOURCE_BARRIER& prev = st->pending[j - 1u];
                        if (prev.Type == D3D12_RESOURCE_BARRIER_TYPE_TRANSITION &&
                            prev.Flags == D3D12_RESOURCE_BARRIER_FLAG_NONE &&
                            prev.Transition.pResource == cur.Transition.pResource &&
                            prev.Transition.Subresource == cur.Transition.Subresource) {
                            if (prev.Transition.StateAfter == cur.Transition.StateBefore) {
                                if (prev.Transition.StateBefore == cur.Transition.StateAfter) {
                                    for (uint32_t k = j - 1u; k + 1u < st->pending_count; ++k) {
                                        st->pending[k] = st->pending[k + 1u];
                                    }
                                    --st->pending_count;
                                } else {
                                    prev.Transition.StateAfter = cur.Transition.StateAfter;
                                }
                                ++st->trans_collapsed;
                                merged = true;
                            }
                            break;
                        }
                    }
                    if (merged) continue;
                }
            } else if (cur.Type == D3D12_RESOURCE_BARRIER_TYPE_UAV) {
                if (st->has_uav_null) {
                    ++st->uav_deduped;
                    continue;
                }
                if (cur.UAV.pResource == nullptr) {
                    uint32_t write_idx = 0u;
                    for (uint32_t j = 0u; j < st->pending_count; ++j) {
                        if (st->pending[j].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV) {
                            ++st->uav_deduped;
                            continue;
                        }
                        if (write_idx != j) st->pending[write_idx] = st->pending[j];
                        ++write_idx;
                    }
                    st->pending_count = write_idx;
                    st->has_uav_null = true;
                } else {
                    bool dup = false;
                    for (uint32_t j = 0u; j < st->pending_count; ++j) {
                        if ((st->pending[j].Type == D3D12_RESOURCE_BARRIER_TYPE_UAV &&
                             st->pending[j].UAV.pResource == cur.UAV.pResource) ||
                            transition_subsumes_uav(st->pending[j], cur.UAV.pResource)) {
                            dup = true;
                            break;
                        }
                    }
                    if (dup) {
                        ++st->uav_deduped;
                        continue;
                    }
                }
            }

            if (st->pending_count >= kMaxPending) {
                flush_state(st, cl, orig_barrier);
                if (cur.Type == D3D12_RESOURCE_BARRIER_TYPE_UAV && cur.UAV.pResource == nullptr) {
                    st->has_uav_null = true;
                }
            }
            st->pending[st->pending_count++] = cur;
        }
    }

    // ---------- Lossless DX12 State Redundancy Filters ----------
    bool should_skip_set_pso(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->pso_calls;
        if (pso && pso == st->last_pso) {
            ++st->pso_deduped;
            return true;
        }
        st->last_pso = pso;
        return false;
    }

    bool should_skip_set_gfx_rs(ID3D12GraphicsCommandList* cl, ID3D12RootSignature* rs) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->rs_calls;
        if (rs && rs == st->last_gfx_rs) {
            ++st->rs_deduped;
            return true;
        }
        st->last_gfx_rs = rs;
        return false;
    }

    bool should_skip_set_cmp_rs(ID3D12GraphicsCommandList* cl, ID3D12RootSignature* rs) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->rs_calls;
        if (rs && rs == st->last_cmp_rs) {
            ++st->rs_deduped;
            return true;
        }
        st->last_cmp_rs = rs;
        return false;
    }

    bool should_skip_set_topo(ID3D12GraphicsCommandList* cl, D3D12_PRIMITIVE_TOPOLOGY topo) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->misc_state_calls;
        if (st->has_topo && st->last_topo == topo) {
            ++st->misc_state_deduped;
            return true;
        }
        st->has_topo = true;
        st->last_topo = topo;
        return false;
    }

    bool should_skip_set_viewports(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_VIEWPORT* vps) noexcept {
        ClState* st = get_or_create(cl);
        if (!st || n == 0u || n > kMaxVpSc || !vps) {
            if (st) st->has_vp = false;
            return false;
        }
        ++st->misc_state_calls;
        const size_t bytes = static_cast<size_t>(n) * sizeof(D3D12_VIEWPORT);
        if (st->has_vp && st->num_vp == n && std::memcmp(st->last_vp, vps, bytes) == 0) {
            ++st->misc_state_deduped;
            return true;
        }
        st->has_vp = true;
        st->num_vp = n;
        std::memcpy(st->last_vp, vps, bytes);
        return false;
    }

    bool should_skip_set_scissors(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RECT* scs) noexcept {
        ClState* st = get_or_create(cl);
        if (!st || n == 0u || n > kMaxVpSc || !scs) {
            if (st) st->has_sc = false;
            return false;
        }
        ++st->misc_state_calls;
        const size_t bytes = static_cast<size_t>(n) * sizeof(D3D12_RECT);
        if (st->has_sc && st->num_sc == n && std::memcmp(st->last_sc, scs, bytes) == 0) {
            ++st->misc_state_deduped;
            return true;
        }
        st->has_sc = true;
        st->num_sc = n;
        std::memcpy(st->last_sc, scs, bytes);
        return false;
    }

    bool should_skip_set_blend(ID3D12GraphicsCommandList* cl, const FLOAT factor[4]) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->misc_state_calls;
        static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        const float* src = factor ? factor : kZero;
        if (st->has_blend && std::memcmp(st->last_blend, src, sizeof(st->last_blend)) == 0) {
            ++st->misc_state_deduped;
            return true;
        }
        st->has_blend = true;
        std::memcpy(st->last_blend, src, sizeof(st->last_blend));
        return false;
    }

    bool should_skip_set_stencil(ID3D12GraphicsCommandList* cl, UINT ref) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->misc_state_calls;
        if (st->has_stencil && st->last_stencil == ref) {
            ++st->misc_state_deduped;
            return true;
        }
        st->has_stencil = true;
        st->last_stencil = ref;
        return false;
    }

    bool should_skip_set_ibv(ID3D12GraphicsCommandList* cl, const D3D12_INDEX_BUFFER_VIEW* view) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return false;
        ++st->misc_state_calls;
        if (st->has_ibv) {
            if (!view && st->ibv_is_null) {
                ++st->misc_state_deduped;
                return true;
            }
            if (view && !st->ibv_is_null && std::memcmp(&st->last_ibv, view, sizeof(D3D12_INDEX_BUFFER_VIEW)) == 0) {
                ++st->misc_state_deduped;
                return true;
            }
        }
        st->has_ibv = true;
        if (view) {
            st->ibv_is_null = false;
            st->last_ibv = *view;
        } else {
            st->ibv_is_null = true;
        }
        return false;
    }

    bool should_skip_set_rt(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rts,
                            BOOL single_range, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) noexcept {
        ClState* st = get_or_create(cl);
        if (!st || n > kMaxRtvs || (n > 0u && !rts)) {
            if (st) st->has_rt = false;
            return false;
        }
        ++st->rt_calls;
        const bool is_single = (single_range != FALSE);
        const uint32_t cmp_cnt = (n == 0u) ? 0u : (is_single ? 1u : n);
        const bool has_d = (dsv != nullptr);
        const SIZE_T d_ptr = has_d ? dsv->ptr : 0u;

        if (st->has_rt && st->rt_count == n && st->rt_single == is_single &&
            st->rt_has_dsv == has_d && (!has_d || st->rt_dsv_ptr == d_ptr)) {
            bool same = true;
            for (uint32_t i = 0u; i < cmp_cnt; ++i) {
                if (st->rt_ptrs[i] != rts[i].ptr) {
                    same = false;
                    break;
                }
            }
            if (same) {
                ++st->rt_deduped;
                return true;
            }
        }
        st->has_rt = true;
        st->rt_count = n;
        st->rt_single = is_single;
        st->rt_has_dsv = has_d;
        st->rt_dsv_ptr = d_ptr;
        for (uint32_t i = 0u; i < cmp_cnt; ++i) st->rt_ptrs[i] = rts[i].ptr;
        return false;
    }

    void on_reset_or_clear(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* init_pso) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return;
        st->clear_cached_state(init_pso);
        st->pending_count = 0u;
        st->has_uav_null = false;
    }

    // ExecuteBundle / ExecuteMetaCommand (DLSS) / BeginRenderPass may mutate arbitrary command-list state.
    void on_external_state_change(ID3D12GraphicsCommandList* cl) noexcept {
        ClState* st = get_or_create(cl);
        if (!st) return;
        st->clear_cached_state(nullptr);
    }

    void on_execute_bundle(ID3D12GraphicsCommandList* cl) noexcept {
        on_external_state_change(cl);
    }

    void record_zero_work_skip(ID3D12GraphicsCommandList* cl) noexcept {
        if (ClState* st = get_or_create(cl)) ++st->zero_work_skipped;
    }

    ID3D12PipelineState* current_pso(ID3D12GraphicsCommandList* cl) noexcept {
        ClState* st = get_or_create(cl);
        return st ? st->last_pso : nullptr;
    }

    struct Stats {
        uint64_t barrier_in_calls = 0;
        uint64_t barrier_out_calls = 0;
        uint64_t barrier_in_count = 0;
        uint64_t barrier_out_count = 0;
        uint64_t uav_deduped = 0;
        uint64_t trans_collapsed = 0;
        uint64_t pso_calls = 0;
        uint64_t pso_deduped = 0;
        uint64_t rs_calls = 0;
        uint64_t rs_deduped = 0;
        uint64_t rt_calls = 0;
        uint64_t rt_deduped = 0;
        uint64_t misc_state_calls = 0;
        uint64_t misc_state_deduped = 0;
        uint64_t zero_work_skipped = 0;
    };

    Stats snapshot_stats() const noexcept {
        Stats s{};
        for (uint32_t i = 0; i < kTableSlots; ++i) {
            const ClState* st = table_[i].load(std::memory_order_acquire);
            if (!st) continue;
            s.barrier_in_calls += st->barrier_in_calls;
            s.barrier_out_calls += st->barrier_out_calls;
            s.barrier_in_count += st->barrier_in_count;
            s.barrier_out_count += st->barrier_out_count;
            s.uav_deduped += st->uav_deduped;
            s.trans_collapsed += st->trans_collapsed;
            s.pso_calls += st->pso_calls;
            s.pso_deduped += st->pso_deduped;
            s.rs_calls += st->rs_calls;
            s.rs_deduped += st->rs_deduped;
            s.rt_calls += st->rt_calls;
            s.rt_deduped += st->rt_deduped;
            s.misc_state_calls += st->misc_state_calls;
            s.misc_state_deduped += st->misc_state_deduped;
            s.zero_work_skipped += st->zero_work_skipped;
        }
        return s;
    }

private:
    SRWLOCK insert_lock_ = SRWLOCK_INIT;
    std::atomic<ClState*> table_[kTableSlots]{};
};

} // namespace perfopt
