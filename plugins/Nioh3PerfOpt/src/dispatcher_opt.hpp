#pragma once
// Native v3.0.2.0 D3D12 Replay-Thread (SynergisticDispatcherTask) CPU Optimizations:
//   1. PCM: 4096-slot direct-mapped memo in front of PsoCacheFindGfx (0x11B100)
//   2. CBN/CBT: Redundant per-draw CBV upload skip + CBV descriptor table reuse on SynUploadCbvTable (0x1185B0)
// Algorithm & Katana Engine SynCtx layout credit: AhmxdNYC/Nioh-3-Engine (MIT License).

#include <d3d12.h>
#include <immintrin.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

namespace perfopt {

// ==================== AVX2 & SSE4.2 Fast Primitives ====================
inline bool memeq_avx2(const uint8_t* a, const uint8_t* b, size_t len) noexcept {
    size_t i = 0;
#ifdef __AVX2__
    for (; i + 32 <= len; i += 32) {
        const __m256i va = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i));
        const __m256i vb = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i));
        const __m256i cmp = _mm256_cmpeq_epi8(va, vb);
        if (_mm256_movemask_epi8(cmp) != -1) return false;
    }
#endif
    for (; i + 8 <= len; i += 8) {
        uint64_t wa = 0, wb = 0;
        std::memcpy(&wa, a + i, 8);
        std::memcpy(&wb, b + i, 8);
        if (wa != wb) return false;
    }
    for (; i < len; ++i) {
        if (a[i] != b[i]) return false;
    }
    return true;
}

inline bool memeq_128b_avx2(const uint8_t* a, const uint8_t* b) noexcept {
#ifdef __AVX2__
    const __m256i c0 = _mm256_cmpeq_epi8(
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + 0)),
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + 0)));
    const __m256i c1 = _mm256_cmpeq_epi8(
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + 32)),
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + 32)));
    const __m256i c2 = _mm256_cmpeq_epi8(
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + 64)),
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + 64)));
    const __m256i c3 = _mm256_cmpeq_epi8(
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + 96)),
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + 96)));
    const __m256i all = _mm256_and_si256(_mm256_and_si256(c0, c1), _mm256_and_si256(c2, c3));
    return _mm256_movemask_epi8(all) == -1;
#else
    return std::memcmp(a, b, 0x80) == 0;
#endif
}

// 4-way parallel hardware SSE4.2 CRC32C hash (1 cycle / 8B throughput on Intel/AMD x64).
inline uint64_t srt_hash_crc32c(const uint8_t* p, uint32_t len) noexcept {
    uint64_t c0 = 0x9E3779B97F4A7C15ULL ^ len;
    uint64_t c1 = 0xC2B2AE3D27D4EB4FULL;
    uint64_t c2 = 0x165667B19E3779F9ULL;
    uint64_t c3 = 0x27D4EB2F165667C5ULL;
    uint32_t i = 0;
    for (; i + 32 <= len; i += 32) {
        uint64_t w0, w1, w2, w3;
        std::memcpy(&w0, p + i + 0, 8);
        std::memcpy(&w1, p + i + 8, 8);
        std::memcpy(&w2, p + i + 16, 8);
        std::memcpy(&w3, p + i + 24, 8);
        c0 = _mm_crc32_u64(c0, w0);
        c1 = _mm_crc32_u64(c1, w1);
        c2 = _mm_crc32_u64(c2, w2);
        c3 = _mm_crc32_u64(c3, w3);
    }
    for (; i + 8 <= len; i += 8) {
        uint64_t w = 0;
        std::memcpy(&w, p + i, 8);
        c0 = _mm_crc32_u64(c0, w);
    }
    uint64_t h = (c0 ^ (c1 << 17) ^ (c2 << 33) ^ (c3 << 49)) ^ (c1 >> 15) ^ (c2 >> 31) ^ (c3 >> 11);
    h ^= h >> 33;
    h *= 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 29;
    return h ? h : 1ULL;
}

// ==================== 1. PCM: Graphics PSO Lookup Direct-Mapped Memo ====================
class PsoLookupMemo {
public:
    static constexpr size_t kEntSize = 0x90;   // hash u32, pad u32, key[0x80], PSO*
    static constexpr size_t kCountOff = 0x28;  // cache entry count
    static constexpr size_t kCapOff = 0x34;    // cache capacity
    static constexpr uint32_t kSlots = 4096u;

    struct Slot {
        uint32_t valid = 0;
        uint32_t pad = 0;
        uint8_t ent[kEntSize]{};
    };

    bool init() noexcept {
        if (tab_) return true;
        tab_ = static_cast<Slot*>(
            VirtualAlloc(nullptr, sizeof(Slot) * kSlots, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        return tab_ != nullptr;
    }

    template <typename OrigFn>
    bool find(void* cache, uint8_t* key, bool enabled, OrigFn&& call_orig) noexcept {
        if (!enabled || !tab_ || !cache || !key) {
            return call_orig(cache, key);
        }

        void* primary = primary_cache_.load(std::memory_order_acquire);
        if (!primary) {
            void* expected = nullptr;
            if (primary_cache_.compare_exchange_strong(expected, cache, std::memory_order_acq_rel)) {
                primary = cache;
            } else {
                primary = expected;
            }
        }
        if (cache != primary) {
            other_.fetch_add(1, std::memory_order_relaxed);
            return call_orig(cache, key);
        }

        AcquireSRWLockExclusive(&lock_);
        const auto* cb = static_cast<const uint8_t*>(cache);
        uint32_t cnt = 0, cap = 0;
        void* root = nullptr;
        std::memcpy(&cnt, cb + kCountOff, sizeof(cnt));
        std::memcpy(&cap, cb + kCapOff, sizeof(cap));
        std::memcpy(&root, cb, sizeof(root));

        if (cnt != gen_count_ || cap != gen_cap_ || root != gen_root_) {
            for (uint32_t i = 0; i < kSlots; ++i) tab_[i].valid = 0;
            gen_count_ = cnt;
            gen_cap_ = cap;
            gen_root_ = root;
            ++flushes_plain_;
        }

        ++lookups_plain_;
        uint32_t h = 0;
        std::memcpy(&h, key, sizeof(h));
        Slot& s = tab_[(h ^ (h >> 12)) & (kSlots - 1u)];
        uint32_t sh = 0;
        std::memcpy(&sh, s.ent, sizeof(sh));
        if (s.valid && sh == h && memeq_128b_avx2(s.ent + 8, key + 8)) {
            std::memcpy(key, s.ent, kEntSize);
            ++hits_plain_;
            ReleaseSRWLockExclusive(&lock_);
            return true;
        }

        const bool found = call_orig(cache, key);
        ++misses_plain_;
        if (found) {
            std::memcpy(s.ent, key, kEntSize);
            s.valid = 1;
        }
        ReleaseSRWLockExclusive(&lock_);
        return found;
    }

    uint64_t lookups() const noexcept { return lookups_plain_; }
    uint64_t hits() const noexcept { return hits_plain_; }
    uint64_t misses() const noexcept { return misses_plain_; }
    uint64_t flushes() const noexcept { return flushes_plain_; }

private:
    SRWLOCK lock_ = SRWLOCK_INIT;
    Slot* tab_ = nullptr;
    std::atomic<void*> primary_cache_{nullptr};
    uint32_t gen_count_ = 0xFFFFFFFFu;
    uint32_t gen_cap_ = 0;
    void* gen_root_ = nullptr;
    uint64_t lookups_plain_ = 0;
    uint64_t hits_plain_ = 0;
    uint64_t misses_plain_ = 0;
    uint64_t flushes_plain_ = 0;
    std::atomic<uint64_t> other_{0};
};

// ==================== 2. CBN + CBT: CBV Constant Upload Dedup & Table Reuse ====================
class CbvUploadDedup {
public:
    // Verified DLC2 / Steam v3.0.2.0 SynCtx layout (100% matched in SynUploadCbvTable @ 0x1185B0)
    static constexpr size_t kList = 0x580;     // ID3D12GraphicsCommandList*
    static constexpr size_t kTag = 0x6D0;      // u64 fence value for open command list
    static constexpr size_t kStagBase = 0x940; // u64 CPU staging descriptor heap base
    static constexpr size_t kRing = 0x980;     // DescRing: +30h stamps*, +38h base, +44h cursor, +4Ch wraps
    static constexpr size_t kRingInc = 0x998;  // u32 shader-visible descriptor increment
    static constexpr size_t kRingGpu = 0x9A8;  // u64 shader-visible GPU descriptor heap base
    static constexpr size_t kMask = 0xB70;     // u32[8] CbvDirtyMask
    static constexpr size_t kTblN = 0xB90;     // u32[8] CBV table size last copied
    static constexpr size_t kShadow = 0xBB0;   // u8*[8*14] CPU shadow per slot
    static constexpr size_t kSizes = 0xF30;    // u32[8*14] size of last upload per slot
    static constexpr int kStages = 7;
    static constexpr int kSlots = 14;
    static constexpr int kIdxCount = kStages * kSlots;
    static constexpr int kMaxCtx = 8;

    struct Rec {
        uint8_t* bytes = nullptr;
        uint32_t cap = 0;
        uint32_t size = 0;
        uint64_t epoch = 0;
        uint64_t tag = 0;
        uint64_t list = 0;
        uint64_t stag = 0;
    };

    struct Tbl {
        uint64_t epoch = 0;
        uint64_t tag = 0;
        uint64_t list = 0;
        uint64_t stag = 0;
        uint64_t handle = 0;
        uint32_t n = 0;
        int root = 0;
    };

    struct Ctx {
        uint8_t* c = nullptr;
        uint64_t epoch = 1;
        bool tracking = false;
        // Per-context plain counters (zero lock-xadd on the per-draw hot path!)
        uint64_t calls = 0;
        uint64_t uploads = 0;
        uint64_t total_bytes = 0;
        uint64_t skipped = 0;
        uint64_t skipped_bytes = 0;
        uint64_t tbl_hits = 0;
        uint64_t cuts = 0;
        uint64_t cut_redos = 0;
        Rec rec[kIdxCount]{};
        Tbl tbl[kStages]{};
    };

    template <typename T>
    static inline T& at(uint8_t* base, size_t off) noexcept {
        return *reinterpret_cast<T*>(base + off);
    }

    static bool store_rec(Rec& r, const uint8_t* src, uint32_t size) noexcept {
        if (r.cap < size) {
            const uint32_t new_cap = (size + 255u) & ~255u;
            auto* p = static_cast<uint8_t*>(std::realloc(r.bytes, new_cap));
            if (!p) return false;
            r.bytes = p;
            r.cap = new_cap;
        }
        std::memcpy(r.bytes, src, size);
        r.size = size;
        return true;
    }

    Ctx* find_ctx(uint8_t* c) noexcept {
        for (int i = 0; i < kMaxCtx; ++i) {
            Ctx* x = ctxs_[i].load(std::memory_order_acquire);
            if (!x) break;
            if (x->c == c) return x;
        }
        AcquireSRWLockExclusive(&ctx_lock_);
        Ctx* res = nullptr;
        for (int i = 0; i < kMaxCtx; ++i) {
            Ctx* x = ctxs_[i].load(std::memory_order_relaxed);
            if (x && x->c == c) {
                res = x;
                break;
            }
            if (!x) {
                x = new (std::nothrow) Ctx{};
                if (x) {
                    x->c = c;
                    ctxs_[i].store(x, std::memory_order_release);
                }
                res = x;
                break;
            }
        }
        ReleaseSRWLockExclusive(&ctx_lock_);
        return res;
    }

    template <typename OrigFn, typename BindTblFn>
    void handle_upload(uint8_t* c, int* root_idx, int stage, uint8_t* layout, uint64_t* fence_cache,
                       bool enable_cbn, bool enable_cbt, OrigFn&& call_orig, BindTblFn&& bind_tbl) noexcept {
        Ctx* x = ((enable_cbn || enable_cbt) && c && root_idx && layout && stage >= 0 && stage < kStages)
                     ? find_ctx(c)
                     : nullptr;
        if (!x) {
            call_orig(c, root_idx, stage, layout, fence_cache);
            return;
        }
        if (!x->tracking) {
            ++x->epoch;
            x->tracking = true;
        }

        ++x->calls;
        const uint64_t tag = at<uint64_t>(c, kTag);
        const uint64_t list = at<uint64_t>(c, kList);
        const uint64_t stag = at<uint64_t>(c, kStagBase);
        uint32_t* maskp = &at<uint32_t>(c, kMask + static_cast<size_t>(stage) * 4u);
        const uint32_t mask0 = *maskp;
        const uint32_t count = at<uint32_t>(layout, 0x40);
        const uint32_t n = at<uint32_t>(layout, 0x44);
        const uint32_t* ent = at<uint32_t*>(layout, 0x38);

        uint32_t mask = mask0;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t size = ent[2u * i];
            const uint32_t slot = ent[2u * i + 1u];
            if (((mask0 >> (slot & 31u)) & 1u) == 0u || slot >= static_cast<uint32_t>(kSlots)) continue;

            const int idx = stage * kSlots + static_cast<int>(slot);
            Rec& r = x->rec[idx];
            ++x->uploads;
            x->total_bytes += size;

            const uint8_t* sh = at<uint8_t*>(c, kShadow + static_cast<size_t>(idx) * 8u);
            const bool eq = (r.epoch == x->epoch && r.size == size && sh != nullptr &&
                             r.tag == tag && r.list == list && r.stag == stag &&
                             at<uint32_t>(c, kSizes + static_cast<size_t>(idx) * 4u) == size &&
                             memeq_avx2(r.bytes, sh, size));
            if (!eq) continue;
            if (enable_cbn) {
                mask &= ~(1u << (slot & 31u));
                ++x->skipped;
                x->skipped_bytes += size;
            }
        }

        // CBT: every dirty slot in this stage was identical -> reuse previous CBV GPU descriptor table directly!
        Tbl& t = x->tbl[stage];
        const int root = *root_idx;
        if (enable_cbt && (mask & 0x7FFFFFFFu) == 0u && n != 0u &&
            t.epoch == x->epoch && t.tag == tag && t.list == list && t.stag == stag &&
            t.n == n && t.root == root && list != 0u) {
            ++x->tbl_hits;
            bind_tbl(list, static_cast<uint32_t>(root + stage), t.handle);
            at<uint32_t>(c, kTblN + static_cast<size_t>(stage) * 4u) = n;
            *maskp = mask;
            return;
        }

        *maskp = mask;
        uint8_t* ring = c + kRing;
        const uint32_t cur0 = at<uint32_t>(ring, 0x44);
        const uint32_t wraps0 = at<uint32_t>(ring, 0x4C);

        call_orig(c, root_idx, stage, layout, fence_cache);

        const uint64_t tag2 = at<uint64_t>(c, kTag);
        const uint64_t list2 = at<uint64_t>(c, kList);
        if (tag2 != tag || list2 != list) {
            // Command list was cut (ring wrapped/flushed mid-call): invalidate stage & re-upload any CBN-skipped slots
            ++x->cuts;
            for (int s = 0; s < kSlots; ++s) x->rec[stage * kSlots + s].epoch = 0;
            t.epoch = 0;
            const uint32_t redo = mask0 & ~mask & 0x7FFFFFFFu;
            if (redo != 0u) {
                ++x->cut_redos;
                *maskp = redo;
                call_orig(c, root_idx, stage, layout, fence_cache);
            }
            return;
        }

        // Record freshly uploaded slot shadows
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t size = ent[2u * i];
            const uint32_t slot = ent[2u * i + 1u];
            if (((mask >> (slot & 31u)) & 1u) == 0u || slot >= static_cast<uint32_t>(kSlots)) continue;
            const int idx = stage * kSlots + static_cast<int>(slot);
            Rec& r = x->rec[idx];
            const uint8_t* sh = at<uint8_t*>(c, kShadow + static_cast<size_t>(idx) * 8u);
            if (sh && store_rec(r, sh, size)) {
                r.epoch = x->epoch;
                r.tag = tag;
                r.list = list;
                r.stag = stag;
            } else {
                r.epoch = 0;
            }
        }

        // Verify descriptor ring cursor & fence stamps to cache the GPU table handle for CBT
        const uint32_t cur1 = at<uint32_t>(ring, 0x44);
        const uint32_t wraps1 = at<uint32_t>(ring, 0x4C);
        const uint64_t* stamps = at<uint64_t*>(ring, 0x30);
        bool ok = (n != 0u && stamps != nullptr &&
                   (cur1 == cur0 + n || (cur1 == 0u && wraps1 == wraps0 + 1u)));
        for (uint32_t i = 0; ok && i < n; ++i) {
            ok = (stamps[cur0 + i] == tag);
        }
        if (ok) {
            const uint32_t idx_t = at<uint32_t>(ring, 0x38) + cur0;
            t.handle = static_cast<uint64_t>(static_cast<uint32_t>(idx_t * at<uint32_t>(c, kRingInc))) +
                       at<uint64_t>(c, kRingGpu);
            t.epoch = x->epoch;
            t.tag = tag;
            t.list = list;
            t.stag = stag;
            t.n = n;
            t.root = root;
        } else {
            t.epoch = 0;
        }
    }

    uint64_t calls() const noexcept { return sum_field(&Ctx::calls); }
    uint64_t uploads() const noexcept { return sum_field(&Ctx::uploads); }
    uint64_t skipped() const noexcept { return sum_field(&Ctx::skipped); }
    uint64_t skipped_bytes() const noexcept { return sum_field(&Ctx::skipped_bytes); }
    uint64_t tbl_hits() const noexcept { return sum_field(&Ctx::tbl_hits); }
    uint64_t cuts() const noexcept { return sum_field(&Ctx::cuts); }

private:
    uint64_t sum_field(uint64_t Ctx::*member) const noexcept {
        uint64_t tot = 0;
        for (int i = 0; i < kMaxCtx; ++i) {
            const Ctx* x = ctxs_[i].load(std::memory_order_acquire);
            if (!x) break;
            tot += x->*member;
        }
        return tot;
    }

    SRWLOCK ctx_lock_ = SRWLOCK_INIT;
    std::atomic<Ctx*> ctxs_[kMaxCtx]{};
};

// ==================== 3. SRT: SRV Texture Descriptor Table Reuse ====================
// Hooks SynFlushSrvTables (v3.0.2.0 @ 0x118390). Reuses byte-identical shader-visible
// SRV descriptor tables within the same open command list (~2,350 CopyDescriptorsSimple/frame).
// Uses one-time VirtualQuery per command-list + 4-way hardware SSE4.2 CRC32C + AVX2 memeq
// (zero SEH frames & zero lock-xadd on the per-draw hot path).
inline size_t srt_readable_span(const uint8_t* base) noexcept {
    if (!base) return 0u;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(base, &mbi, sizeof(mbi)) == 0) return 0u;
    if (mbi.State != MEM_COMMIT) return 0u;
    const DWORD p = mbi.Protect & 0xFFu;
    if (p == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD) != 0u) return 0u;
    const auto region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    const auto start = reinterpret_cast<uintptr_t>(base);
    return (region_end > start) ? static_cast<size_t>(region_end - start) : 0u;
}

class SrvTableReuse {
public:
    static constexpr size_t kList = 0x580;
    static constexpr size_t kTag = 0x6D0;
    static constexpr size_t kStagInc = 0x938;
    static constexpr size_t kStagBase = 0x940;
    static constexpr size_t kSrvRing = 0x9D0;
    static constexpr size_t kSrvStages = 0xAF0;
    static constexpr size_t kSrvRoot = 0xAF8;
    static constexpr size_t kSrvDirty = 0x10F0;
    static constexpr size_t kSrvN = 0x10F4;
    static constexpr uint32_t kSrvMaxN = 0x30u;
    static constexpr uint32_t kSlots = 4096u;
    static constexpr uint32_t kArenaBytes = 1u << 20; // 1 MB per open list
    static constexpr int kMaxCtx = 8;

    struct Ent {
        uint64_t key = 0;
        uint64_t handle = 0;
        uint32_t gen = 0;
        uint32_t n = 0;
        uint32_t off = 0;
        uint32_t len = 0;
    };

    struct Ctx {
        uint8_t* c = nullptr;
        uint64_t tag = 0;
        uint64_t list = 0;
        uint64_t stag = 0;
        const uint8_t* bytes = nullptr;
        size_t verified_bytes = 0;
        uint32_t stag_inc = 0;
        uint32_t gen = 1;
        uint32_t arena_used = 0;
        uint32_t used = 0;
        // Per-context plain counters (zero lock-xadd on the per-draw hot path!)
        uint64_t tables = 0;
        uint64_t hits = 0;
        uint64_t descs = 0;
        uint64_t hit_descs = 0;
        uint64_t cuts = 0;
        Ent ent[kSlots]{};
        uint8_t arena[kArenaBytes]{};
    };

    template <typename T>
    static inline T& at(uint8_t* base, size_t off) noexcept {
        return *reinterpret_cast<T*>(base + off);
    }

    Ctx* find_ctx(uint8_t* c) noexcept {
        for (int i = 0; i < kMaxCtx; ++i) {
            Ctx* x = ctxs_[i].load(std::memory_order_acquire);
            if (!x) break;
            if (x->c == c) return x;
        }
        AcquireSRWLockExclusive(&ctx_lock_);
        Ctx* res = nullptr;
        for (int i = 0; i < kMaxCtx; ++i) {
            Ctx* x = ctxs_[i].load(std::memory_order_relaxed);
            if (x && x->c == c) {
                res = x;
                break;
            }
            if (!x) {
                x = static_cast<Ctx*>(
                    VirtualAlloc(nullptr, sizeof(Ctx), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
                if (x) {
                    x->c = c;
                    x->gen = 1;
                    ctxs_[i].store(x, std::memory_order_release);
                }
                res = x;
                break;
            }
        }
        ReleaseSRWLockExclusive(&ctx_lock_);
        return res;
    }

    static void reset_list(Ctx* x, uint64_t tag, uint64_t list, uint64_t stag, uint32_t inc) noexcept {
        // Only run VirtualQuery when the staging heap base or descriptor increment actually changes
        // (avoids 1,000+ NtQueryVirtualMemory kernel syscalls/sec across command-list flushes!).
        if (stag != x->stag || inc != x->stag_inc) {
            x->bytes = reinterpret_cast<const uint8_t*>(stag);
            x->stag_inc = inc;
            x->verified_bytes = (inc != 0u && (inc & 7u) == 0u) ? srt_readable_span(x->bytes) : 0u;
        }
        x->tag = tag;
        x->list = list;
        x->stag = stag;
        x->arena_used = 0;
        x->used = 0;
        if (++x->gen == 0u) {
            std::memset(x->ent, 0, sizeof(x->ent));
            x->gen = 1u;
        }
    }

    static Ent* lookup(Ctx* x, uint64_t key, uint32_t n, const uint8_t* bytes, uint32_t len,
                       Ent** free_slot) noexcept {
        *free_slot = nullptr;
        uint32_t idx = static_cast<uint32_t>(key >> 20) & (kSlots - 1u);
        for (uint32_t probe = 0; probe < 64u; ++probe, idx = (idx + 1u) & (kSlots - 1u)) {
            Ent& e = x->ent[idx];
            if (e.gen != x->gen) {
                *free_slot = &e;
                return nullptr;
            }
            if (e.key == key && e.n == n && e.len == len &&
                memeq_avx2(x->arena + e.off, bytes, len)) {
                return &e;
            }
        }
        return nullptr;
    }

    template <typename OrigFn, typename BindTblFn>
    void handle_flush(uint8_t* c, uint8_t** layouts, uint64_t* fence_cache, bool enabled,
                      OrigFn&& call_orig, BindTblFn&& bind_tbl) noexcept {
        if (!enabled || !c || !layouts) {
            call_orig(c, layouts, fence_cache);
            return;
        }
        const uint32_t nst = at<uint32_t>(c, kSrvStages);
        uint32_t* dirtyp = &at<uint32_t>(c, kSrvDirty);
        if (nst == 0u || nst > 8u || ((*dirtyp) & ((1u << nst) - 1u)) == 0u) {
            call_orig(c, layouts, fence_cache);
            return;
        }
        Ctx* x = find_ctx(c);
        if (!x) {
            call_orig(c, layouts, fence_cache);
            return;
        }

        const uint32_t inc = at<uint32_t>(c, kStagInc);
        const uint64_t cur_tag = at<uint64_t>(c, kTag);
        const uint64_t cur_list = at<uint64_t>(c, kList);
        const uint64_t cur_stag = at<uint64_t>(c, kStagBase);
        if (cur_tag != x->tag || cur_list != x->list || cur_stag != x->stag) {
            reset_list(x, cur_tag, cur_list, cur_stag, inc);
        }

        uint8_t* ring = c + kSrvRing;

        for (uint32_t s = 0; s < at<uint32_t>(c, kSrvStages) && s < 8u; ++s) {
            const uint32_t bit = 1u << s;
            if (((*dirtyp) & bit) == 0u || !layouts[s]) continue;
            const uint32_t n = at<uint32_t>(layouts[s], 0x48);
            if (n == 0u) continue;

            const size_t stg_off = static_cast<size_t>(0x70u + s * kSrvMaxN) * inc;
            const uint32_t len = n * inc;
            const uint8_t* stg = x->bytes ? (x->bytes + stg_off) : nullptr;
            uint64_t key = 0;
            Ent* free_slot = nullptr;
            Ent* hit = nullptr;
            const bool readable = (stg != nullptr && n <= kSrvMaxN && len > 0u &&
                                   stg_off + len <= x->verified_bytes);
            ++x->tables;
            x->descs += n;
            if (readable) {
                key = srt_hash_crc32c(stg, len);
                hit = lookup(x, key, n, stg, len, &free_slot);
            }
            if (hit && x->list != 0u) {
                ++x->hits;
                x->hit_descs += n;
                bind_tbl(x->list, at<uint32_t>(c, kSrvRoot) + s, hit->handle);
                at<uint32_t>(c, kSrvN + static_cast<size_t>(s) * 4u) = n;
                *dirtyp &= ~bit;
                continue;
            }

            // Hide other dirty stages so original processes only stage s (preserves exact list-cut ordering)
            const uint32_t others = (*dirtyp) & ~bit;
            const uint32_t cur0 = at<uint32_t>(ring, 0x44);
            const uint32_t wraps0 = at<uint32_t>(ring, 0x4C);
            const uint64_t tag0 = x->tag;
            const uint64_t list0 = x->list;

            uint32_t saved_n[8]{};
            for (uint32_t t = s + 1u; t < 8u; ++t) {
                if ((others >> t) & 1u) {
                    saved_n[t] = at<uint32_t>(c, kSrvN + static_cast<size_t>(t) * 4u);
                    at<uint32_t>(c, kSrvN + static_cast<size_t>(t) * 4u) = 0xFFFFFFFFu;
                }
            }

            *dirtyp = bit;
            call_orig(c, layouts, fence_cache);

            uint32_t bound_after_cut = 0u;
            for (uint32_t t = s + 1u; t < 8u; ++t) {
                if (((others >> t) & 1u) == 0u) continue;
                if (at<uint32_t>(c, kSrvN + static_cast<size_t>(t) * 4u) != 0xFFFFFFFFu) {
                    bound_after_cut |= (1u << t);
                } else {
                    at<uint32_t>(c, kSrvN + static_cast<size_t>(t) * 4u) = saved_n[t];
                }
            }

            const uint64_t tag2 = at<uint64_t>(c, kTag);
            const uint64_t list2 = at<uint64_t>(c, kList);
            const uint64_t stag2 = at<uint64_t>(c, kStagBase);
            if (tag2 != tag0 || list2 != list0 || stag2 != x->stag) {
                ++x->cuts;
                reset_list(x, tag2, list2, stag2, inc);
                *dirtyp |= (others & ~bound_after_cut);
                continue;
            }
            *dirtyp |= others;

            if (!readable || !free_slot) continue;
            const uint32_t cur1 = at<uint32_t>(ring, 0x44);
            const uint32_t wraps1 = at<uint32_t>(ring, 0x4C);
            const uint64_t* stamps = at<uint64_t*>(ring, 0x30);
            bool ok = (stamps != nullptr &&
                       (cur1 == cur0 + n || (cur1 == 0u && wraps1 == wraps0 + 1u)));
            for (uint32_t i = 0; ok && i < n; ++i) ok = (stamps[cur0 + i] == tag0);
            if (!ok) continue;
            if (x->arena_used + len > kArenaBytes || x->used >= (kSlots / 2u)) continue;

            const uint32_t idx_t = at<uint32_t>(ring, 0x38) + cur0;
            std::memcpy(x->arena + x->arena_used, stg, len);
            free_slot->key = key;
            free_slot->n = n;
            free_slot->len = len;
            free_slot->off = x->arena_used;
            free_slot->handle = static_cast<uint64_t>(static_cast<uint32_t>(idx_t * at<uint32_t>(ring, 0x18))) +
                                at<uint64_t>(ring, 0x28);
            free_slot->gen = x->gen;
            x->arena_used += len;
            ++x->used;
        }
    }

    uint64_t tables() const noexcept { return sum_field(&Ctx::tables); }
    uint64_t hits() const noexcept { return sum_field(&Ctx::hits); }
    uint64_t descs() const noexcept { return sum_field(&Ctx::descs); }
    uint64_t hit_descs() const noexcept { return sum_field(&Ctx::hit_descs); }
    uint64_t cuts() const noexcept { return sum_field(&Ctx::cuts); }

private:
    uint64_t sum_field(uint64_t Ctx::*member) const noexcept {
        uint64_t tot = 0;
        for (int i = 0; i < kMaxCtx; ++i) {
            const Ctx* x = ctxs_[i].load(std::memory_order_acquire);
            if (!x) break;
            tot += x->*member;
        }
        return tot;
    }

    SRWLOCK ctx_lock_ = SRWLOCK_INIT;
    std::atomic<Ctx*> ctxs_[kMaxCtx]{};
};

} // namespace perfopt
