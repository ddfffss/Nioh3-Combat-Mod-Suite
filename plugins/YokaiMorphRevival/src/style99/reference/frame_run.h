// AhmxdNYC, Nioh-3-Engine v1.8.96, MIT. See LICENSE. Selected pure expressions only.
// frame_probe.h lines 1-69. No game readers. Time in milliseconds.
#pragma once
#include <stdint.h>
#define FP_MAX_HITS 32
#define FP_TOL_MS 17.0
typedef struct {
    uint32_t act;
    double t0;
    uint32_t f0;
    int hits;
    int colliders;
    double hit[FP_MAX_HITS], end[FP_MAX_HITS];
    int open[FP_MAX_HITS];
    int great;
} FpRun;
static inline double FpFrames60(double ms) { return ms * 0.06; }
static inline void FpRunStart(FpRun* r, uint32_t act, double t, uint32_t f) {
    r->act = act; r->t0 = t; r->f0 = f; r->hits = 0; r->colliders = 0; r->great = 0;
    for (int i = 0; i < FP_MAX_HITS; ++i) { r->hit[i] = r->end[i] = -1.0; r->open[i] = 0; }
}
static inline int FpRunHitEx(FpRun* r, double t, int great, int tracked, int force, int* isNew) {
    if (great) r->great = 1;
    r->colliders++; const double rel = t - r->t0; int k;
    if (isNew) *isNew = 0;
    if (force >= 0 && force < FP_MAX_HITS) {
        while (r->hits <= force) { r->hit[r->hits] = rel; r->end[r->hits] = -1.0; r->open[r->hits] = 0; r->hits++; if (isNew) *isNew = 1; }
        k = force;
    } else {
        const int last = r->hits - 1;
        const double le = last >= 0 ? (r->end[last] > r->hit[last] ? r->end[last] : r->hit[last]) : 0;
        if (last >= 0 && (r->open[last] > 0 || rel - le <= FP_TOL_MS || r->hits == FP_MAX_HITS)) k = last;
        else { k = r->hits++; r->hit[k] = rel; r->end[k] = -1.0; r->open[k] = 0; if (isNew) *isNew = 1; }
    }
    if (tracked) r->open[k]++;
    return k;
}
static inline int FpRunHit(FpRun* r, double t, int great) { return FpRunHitEx(r, t, great, 0, -1, 0); }
static inline void FpRunHitEnd(FpRun* r, int idx, double t) {
    if (idx < 0 || idx >= FP_MAX_HITS || idx >= r->hits) return;
    if (r->open[idx] > 0) r->open[idx]--;
    if (t - r->t0 > r->end[idx]) r->end[idx] = t - r->t0;
}
static inline int FpRunCut(FpRun* r, double tEnd) {
    int n = 0;
    for (int i = 0; i < r->hits; ++i) if (r->open[i] > 0 || r->end[i] < 0) { if (tEnd - r->t0 > r->end[i]) r->end[i] = tEnd - r->t0; n++; }
    return n;
}
static inline int FpRunSummary(const FpRun* r, double tEnd, double* ran, double* startup, double* active, double* recovery) {
    *ran = tEnd - r->t0; *startup = *active = *recovery = -1.0;
    if (r->hits <= 0) return 0;
    const int n = r->hits;
    double last = r->hit[n - 1];
    for (int i = 0; i < n; ++i) if (r->end[i] > last) last = r->end[i];
    *startup = r->hit[0]; *active = last - r->hit[0]; *recovery = *ran - last;
    return 1;
}
