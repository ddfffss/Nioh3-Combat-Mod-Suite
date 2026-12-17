// Portable, owner-thread reader for the MIT v1.8.96 Style Meter.
// These are changes to *scoring counters*, not verified HP changes or game input.
// No game API, file access, locks, writer callbacks, re-awarding or stored pointers.
#ifndef C1_STYLE99_SCORE_EVENTS_H
#define C1_STYLE99_SCORE_EVENTS_H
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include "reference/style_meter.h"

#ifdef __cplusplus
extern "C" {
#endif

enum Sm99Kind {
    SM99_NONBLOCKED,    /* includes tracked summons and zero-point contacts */
    SM99_BLOCKED,       /* part of upstream hits */
    SM99_DODGE,         /* ordinary only */
    SM99_JUMP_DODGE,    /* part of upstream dodges */
    SM99_LAST_SECOND,   /* separate in v1.8.96 */
    SM99_PERFECT_EVADE,
    SM99_DEFLECT,
    SM99_AVOID_COUNTER, /* never an original grab counter */
    SM99_HURT_WINDOW,   /* SmOnDamaged calls, not the amount of HP lost */
    SM99_SOUL_SCORED,   /* subset of souls */
    SM99_SOUL_UNSCORED,
    SM99_KINDS
};

enum Sm99Status {
    SM99_UNAVAILABLE = 0, SM99_FRESH, SM99_DUPLICATE,
    SM99_STALE, SM99_GAP, SM99_CONFLICT, SM99_NEW_EPOCH_REQUIRED
};

typedef struct Sm99Sample {
    uint32_t count[SM99_KINDS];
    int rank;            /* -1 = idle */
    int bar;             /* score progress in thousandths; never Amrita */
    float points, limit; /* distinguish two conflicting versions of the same publication */
} Sm99Sample;

typedef struct Sm99Cursor {
    uint64_t epoch, sequence;
    Sm99Sample previous;
    int invalid;
} Sm99Cursor;

typedef struct Sm99Batch {
    enum Sm99Status status;
    uint32_t events[SM99_KINDS];
    int rank, bar;
} Sm99Batch;

static inline Sm99Batch Sm99Empty(enum Sm99Status status) {
    Sm99Batch b;
    memset(&b, 0, sizeof b);
    b.status = status;
    b.rank = -1;
    return b;
}

static inline int Sm99ReadCounters(const SmState* s, const SmCfg* c, Sm99Sample* p) {
    if (!p || !s || !c || s->rank < 0 || s->rank >= SM_RANKS ||
        !isfinite(s->pts) || !isfinite(c->rankPts[s->rank]) || c->rankPts[s->rank] <= 0.f ||
        s->blocked > s->hits || s->jumpDodges > s->dodges || s->soulsScored > s->souls) return 0;
    p->count[SM99_NONBLOCKED] = s->hits - s->blocked;
    p->count[SM99_BLOCKED] = s->blocked;
    p->count[SM99_DODGE] = s->dodges - s->jumpDodges;
    p->count[SM99_JUMP_DODGE] = s->jumpDodges;
    p->count[SM99_LAST_SECOND] = s->lastSecDodges;
    p->count[SM99_PERFECT_EVADE] = s->perfectEvades;
    p->count[SM99_DEFLECT] = s->deflects;
    p->count[SM99_AVOID_COUNTER] = s->counterAvoids;
    p->count[SM99_HURT_WINDOW] = s->damaged;
    p->count[SM99_SOUL_SCORED] = s->soulsScored;
    p->count[SM99_SOUL_UNSCORED] = s->souls - s->soulsScored;
    p->rank = s->active ? s->rank : -1;
    p->bar = s->active ? (int)(SmGauge(s, c) * 1000.f) : 0;
    p->points = s->pts;
    p->limit = c->rankPts[s->rank];
    return 1;
}

// A fresh attachment is silent even if the scorer already has thousands of hits.
// Epoch is a monotonically increasing local lifetime managed by the scoring owner.
static inline int Sm99Open(Sm99Cursor* x, uint64_t epoch, uint64_t prior_sequence,
                           const SmState* s, const SmCfg* c) {
    Sm99Sample p;
    if (!x || !epoch || epoch <= x->epoch || !Sm99ReadCounters(s,c,&p)) return 0;
    x->previous = p;
    x->epoch = epoch;
    x->sequence = prior_sequence;
    x->invalid = 0;
    return 1;
}

// Call once per finalized score update, never per draw. Keep the whole sequence
// even when several samples have the same rounded game time and action.
static inline Sm99Batch Sm99Observe(Sm99Cursor* x, uint64_t epoch, uint64_t sequence,
                                    const SmState* s, const SmCfg* c) {
    Sm99Sample p;
    if (!x || !x->epoch || !epoch || !sequence) return Sm99Empty(SM99_UNAVAILABLE);
    if (epoch != x->epoch || sequence < x->sequence) return Sm99Empty(SM99_STALE);
    if (x->invalid) return Sm99Empty(SM99_NEW_EPOCH_REQUIRED);
    if (!Sm99ReadCounters(s,c,&p)) {
        x->invalid = 1;
        return Sm99Empty(SM99_CONFLICT);
    }
    const Sm99Sample* prior = &x->previous;
    if (sequence == x->sequence) {
        if (p.rank != prior->rank || p.bar != prior->bar || p.points != prior->points ||
            p.limit != prior->limit || memcmp(p.count,prior->count,sizeof p.count)) {
            x->invalid = 1;
            return Sm99Empty(SM99_CONFLICT);
        }
        return Sm99Empty(SM99_DUPLICATE);
    }
    const int gap = sequence - x->sequence > 1;
    Sm99Batch out = Sm99Empty(gap ? SM99_GAP : SM99_FRESH);
    for (int i=0; i<SM99_KINDS; ++i) {
        if (p.count[i] < prior->count[i]) {
            x->invalid = 1;
            return Sm99Empty(SM99_CONFLICT);
        }
        if (!gap) out.events[i] = p.count[i] - prior->count[i];
    }
    x->previous = p;
    x->sequence = sequence;
    if (!gap) { out.rank = p.rank; out.bar = p.bar; }
    return out;
}

#ifdef __cplusplus
}
#endif
#endif
