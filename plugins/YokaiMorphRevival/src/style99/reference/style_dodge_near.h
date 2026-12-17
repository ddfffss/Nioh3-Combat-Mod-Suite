// human 2026-12-04: Samurai Dodge! rules ("it should only count dodging if you were close enough by it and either i-frames through the move or
// moved out of that spot just before the attack would have landed there"). Pure (no game access); tests/style_dodge_near_test.c.
// Glue: style_meter_game.h (every tick, next to SmDodgeStepDf). near: Samurai I-Frame Dodge!; stepped: Last-Second Dodge! in both styles (Ninja i-frames = Perfect Evade!).
//   near     the nearest boss was within DodgeNearCm (350; Samurai I-Frame Dodge!: DodgeIFrameNearCm 150, human 2026-12-05 "make sure it's very close") at some tick of the boss hit window or DodgeLeadMs (300) before it opened.
//            No boss distance seen at all = near (the old rule, nothing to judge by).
//   stepped  the player's position moved DodgeStepCm (100) or more from where it was DodgeLeadMs before the window opened, by the time
//            the window closed: the player left the spot the attack was aimed at just before it came out.
// An I-Frame Dodge! (Samurai) needs near. A window with no i-frames, no damage, no guard and near + stepped is a Last-Second Dodge!.
// Limit (no hitbox geometry is read): a swing that would have missed anyway still counts when the player was close and moving.
#ifndef STYLE_DODGE_NEAR_H
#define STYLE_DODGE_NEAR_H
#include <math.h>

#define SM_DN_NEAR_CM 350   // [StyleMeter] DodgeNearCm (0 = no distance rule)
#define SM_DN_STEP_CM 100   // [StyleMeter] DodgeStepCm (0 = no Last-Second Dodge!)
#define SM_DN_LEAD_MS 300   // [StyleMeter] DodgeLeadMs
#define SM_DN_IFR_NEAR_CM 150  // [StyleMeter] DodgeIFrameNearCm: the I-Frame Dodge! distance (0 = no distance rule)
#define SM_DN_HIST 128      // position samples kept (about 2 s at 60 fps)

typedef struct { int nearCm, stepCm, leadMs, ifrNearCm; } SmDnCfg;
typedef struct {
    double t[SM_DN_HIST]; float x[SM_DN_HIST], z[SM_DN_HIST], d[SM_DN_HIST]; int head, n;
    int inWin, haveStart, sawD; float minD, sx, sz, maxStep;
} SmDn;
typedef struct { int closed, isNear, stepped, ifrNear; float minD, step; } SmDnOut;

static inline void SmDnCfgDefaults(SmDnCfg* c) { c->nearCm = SM_DN_NEAR_CM; c->stepCm = SM_DN_STEP_CM; c->leadMs = SM_DN_LEAD_MS; c->ifrNearCm = SM_DN_IFR_NEAR_CM; }
static inline void SmDnCfgClamp(SmDnCfg* c) {
    if (c->nearCm < 0) c->nearCm = 0; if (c->nearCm > 5000) c->nearCm = 5000;
    if (c->stepCm < 0) c->stepCm = 0; if (c->stepCm > 1000) c->stepCm = 1000;
    if (c->leadMs < 0) c->leadMs = 0; if (c->leadMs > 1500) c->leadMs = 1500;
    if (c->ifrNearCm < 0) c->ifrNearCm = 0; if (c->ifrNearCm > 5000) c->ifrNearCm = 5000;
}
static inline void SmDnReset(SmDn* s) { s->head = s->n = 0; s->inWin = s->haveStart = s->sawD = 0; s->minD = 0.f; s->sx = s->sz = s->maxStep = 0.f; }
// One tick. enemyOpen = a boss hit window is open now; posOk / x, z = the player's position (cm); bossCm = the nearest boss (< 0 unknown).
// Fills *o on the tick the window closes (o->closed = 1), else o->closed = 0.
static inline void SmDnStep(SmDn* s, const SmDnCfg* c, double t, int enemyOpen, int posOk, float x, float z, float bossCm, SmDnOut* o) {
    o->closed = 0; o->isNear = 0; o->stepped = 0; o->ifrNear = 0; o->minD = -1.f; o->step = 0.f;
    if (enemyOpen && !s->inWin) {  // window opens: start = the newest sample at least leadMs old (else the oldest one we have)
        s->inWin = 1; s->haveStart = 0; s->sawD = 0; s->minD = 0.f; s->maxStep = 0.f;
        int best = -1;
        for (int k = 0; k < s->n; ++k) {
            const int i = (s->head - 1 - k + SM_DN_HIST) % SM_DN_HIST;
            best = i;
            if (t - s->t[i] >= (double)c->leadMs) break;
        }
        if (best >= 0) {
            s->haveStart = 1; s->sx = s->x[best]; s->sz = s->z[best];
            // the boss distances between the start sample and now count as "near" too
            for (int k = 0; k < s->n; ++k) {
                const int i = (s->head - 1 - k + SM_DN_HIST) % SM_DN_HIST;
                if (s->d[i] >= 0.f && (!s->sawD || s->d[i] < s->minD)) { s->minD = s->d[i]; s->sawD = 1; }
                if (i == best) break;
            }
        }
    }
    if (posOk) {
        s->t[s->head] = t; s->x[s->head] = x; s->z[s->head] = z; s->d[s->head] = bossCm;
        s->head = (s->head + 1) % SM_DN_HIST; if (s->n < SM_DN_HIST) s->n++;
    }
    if (s->inWin) {
        if (bossCm >= 0.f && (!s->sawD || bossCm < s->minD)) { s->minD = bossCm; s->sawD = 1; }
        if (posOk && !s->haveStart) { s->haveStart = 1; s->sx = x; s->sz = z; }
        if (posOk && s->haveStart) { const float dx = x - s->sx, dz = z - s->sz, m = sqrtf(dx * dx + dz * dz); if (m > s->maxStep) s->maxStep = m; }
        if (!enemyOpen) {
            s->inWin = 0; o->closed = 1;
            o->minD = s->sawD ? s->minD : -1.f; o->step = s->maxStep;
            o->isNear = c->nearCm <= 0 || !s->sawD || s->minD <= (float)c->nearCm;
            o->ifrNear = c->ifrNearCm <= 0 || !s->sawD || s->minD <= (float)c->ifrNearCm;
            o->stepped = c->stepCm > 0 && s->haveStart && s->maxStep >= (float)c->stepCm;
        }
    }
}
#endif
