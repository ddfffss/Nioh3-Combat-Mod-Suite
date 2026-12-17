// human #126496 / #126502: DMC-style "style meter" (rank D, C, B, A, S, SS, SSS + a gauge inside the rank). Pure state machine, no game access
// (tests/style_meter_test.c). Game glue: style_meter_game.h (fed once per FRAMEPROBE pump tick, game clock in ms).
// Generic (human rule #87625): no per-boss or per-move table. Events and their base points:
//   hit     the player's hit took HP off an enemy                  cfg.hit   (x variety factor, below)
//   blocked the player's hit connected but the enemy guarded it (no HP damage): blockPct % of a hit, same use / variety rules, counts
//           in the combo (game glue: SmBlkQ below decides which hits were guarded)
//   dodge   an enemy hit window opened and closed while the player had i-frames in it and took no damage   cfg.dodge
//   deflect the same, during the universal Samurai deflect (game glue: the move's action-row skill word is in [StyleMeter] DeflectSkill)
//                                                                                                              cfg.deflect
//   counter (avoid) the same, during any other skill move (martial art / weapon counter / ninjutsu / guardian spirit: the game's own
//           skill marks) cfg.dodge, shown as Counter; one counter per move between this and the hit counter below (game glue)
//           (game glue decides both signals; the rule here is only the priority: other skill -> counter, deflect -> deflect, else dodge)
//   ki      a Ki pulse landed within cfg.kiHitMs of a landed hit     cfg.ki   (human #126744: a pulse after a whiff scores 0; kiHitMs 0 = no gate)
//   startup (#126821) a NEW use's points x (1 + startupPct % x how far its first hit window opened between startupMinF and startupMaxF, 60 fps
//           frames, from the frame meter's own run: run.hit[0]). Slow, risky startups earn more; unknown startup = x1.
//   slow    (human 2026-11-26) a use (SmChainStep key: chained segments of one martial art are one use) whose first landed hit came
//           slowMs (500) or more after the use started scores x max(startup multiplier, slowPct % = x2) on every hit of the use
//           (SmHitMult; never below the startup ramp; the martial art bonus is not scaled). General rule, no move ids.
//   counter (#126843) + cfg.counter once per use when the player had i-frames while an enemy hit window was open in the same action run
//           (an invincible counter / attack through an attack), then landed the hit.
//   skill   (#126850 soul core, #126854 ninjutsu) cfg.soul / cfg.nin, only in combat (a landed hit within cfg.combatMs): no out-of-fight farming.
//   style   (#126843 Samurai <-> Ninja switch) cfg.style, only in combat and only once per landed hit between switches (no switch spam).
//   damaged the player lost HP: one rank down and the gauge empty (rank D with an empty gauge = the meter is idle / hidden)
// Variety: every new "use" (player action id + action run) is compared with the last SM_HIST uses; each earlier use of the same action id
// multiplies the points by repeatPct % (floor repeatFloorPct %). Further hits of the same use (multi-hit, several enemies) get multiPct % of that.
// Multi-hit cap: per use only the first multiHitCap hits (default 4, 0 = no cap) score and count toward the combo; further hits of the same
// use score 0, add nothing, do not refresh the decay delay and do not raise the combo (s->hits still counts every real hit). The summoned
// guardian spirit's hits are one use of their own (SmSummonHits), capped the same way.
// The game glue passes a use key, not the raw run: back-to-back segments of one martial art (same skill word) are one use (SmChainStep).
// Loop penalty: the ordered act ids of the player's uses are tracked; a trailing loop of period 1 (A A A ..) or period 2 (A B A B ..) that
// already completed loopReps cycles (default 3: the 4th A in a row, the 7th use of A B A B A B A) makes every further use of it score 0 for
// all its hits and take loopPts (default 10) off the gauge once per use (draining like decay: below 0 drops a rank, at D it ends idle;
// the decay delay is not refreshed). Any other move breaks the loop; an unknown act (SM_ACT_NONE / 0) breaks it too. loopReps 0 = off.
// The avoid events are moves in the same sequence (human 2026-11-25: "3 deflects in a row, the 3rd gets no points AND you lose -10"):
// a clean dodge / deflect is one step with a pseudo act id (SM_LOOP_DODGE / SM_LOOP_DEFLECT); an avoid counter is a step of its own
// skill move (act / run, the same use as that move's hits). A looped one scores 0 and costs loopPts like a looped attack use. Bonuses
// that belong to a use (counter, startup, weapon switch, guardian spirit / martial art, combo feed, Burst Break hit) are not paid for a
// looped use; Ki pulses, ninjutsu, soul core and style switches are not in the sequence.
// Rank tiers (human 2026-11-25): all of the above is the S..SSS rule (LoopFullRank). At A (LoopHalfRank) a looped use / avoid scores
// LoopHalfPct % (50) and nothing is taken off; at D..B looping costs nothing. Exception: while a human boss is at zero Ki (zero-Ki loop,
// the glue sets s->lpFree) looping costs nothing at any rank. The sequence is still counted in every case.
// Move variety (human 2026-11-25): a run keeps the set of distinct player moves that scored (SmVarietyMove: the act id of every new player
// use that scored a hit or a blocked hit, not looped / penalized uses, not unknown ids, not the summoned spirit's hits; plus pseudo ids
// SM_VAR_DODGE .. SM_VAR_KI for a scored dodge / deflect / avoid counter / Ki pulse, fed by the game glue). Each time the distinct count
// reaches varStep, 2 x varStep, .. up to varMax, the run pays varBase, then a step of varInc that grows by varGrow each milestone
// (defaults 5 moves +20, 10 +30, 15 +43, 20 +59, .., 60 +295). The same count drives the versatility multiplier on every gain (SmVersPct). The set does not reset with rank decay / an idle meter; the game glue resets it (SmVarietyReset) at a boss fight start, player
// death and a load.
// Decay: decayDelayMs after the last scoring event the gauge drains decayPerS points per second, +decayRankPct % per rank above D
// (x decayLowPct % at ranks D..decayLowRank: 60 % = 40 % slower at D..B);
// draining below 0 drops a rank (gauge refilled from that rank's top), at D it ends empty (idle).
// Slow-move pause (human 2026-11-26, SmSlowHold): while the player's attack use has run slowPauseMs (human 2026-11-28: 300) or more without landing a hit and a boss is
// within slowCm, the drain is held (s->drainHold: SmTick freezes the decay clock, lastScore is not refreshed), at most slowMaxMs per use.
// Promotion: rankPts[r] points fill rank r; the overflow carries into the next rank. SSS caps at a full gauge.
#ifndef STYLE_METER_H
#define STYLE_METER_H
#include <stdint.h>
#include <string.h>

#define SM_RANKS 7
#define SM_HIST 8
#define SM_HIT_PTS 20  // #127568 human Main PC tuning (was 10)
#define SM_DODGE_PTS 45  // #127568 (was 30)
#define SM_DEFLECT_PTS 23  // [StyleMeter] DeflectPts: human 2026-11-25 half a dodge (was 45) so other defensive options are worth using
#define SM_DEFLECT_SKILL 0x67D2u  // [StyleMeter] DeflectSkill: action-row skill word of the universal Samurai deflect (live 2026-11-23: one word
                                  // on 15 directional deflect actions 25503..25621, 276 uses, never an attack frame; weapon counters have their own)
#define SM_DEFLECT_SKILLS 8
#define SM_KI_PTS 30  // #127568 (was 20)
#define SM_PURIFY_PTS 60      // [StyleMeter] PurifyPts: a Ki pulse that purified a Yokai Realm pool (human 2026-11-28)
#define SM_PURIFY_WIN_MS 600  // ... PurifyWindowMs: the game's purify check and the player's Ki pulse within this of each other
#define SM_GRAPPLE_PTS 100    // [StyleMeter] GrapplePts: a grapple finisher on a Ki-broken boss (human 2026-11-26)
#define SM_FLUX_PTS 15        // [StyleMeter] FluxPts: a Flux (Ki pulse + switch to another stance), on top of the Ki pulse (human 2026-11-26)
#define SM_FLUX2_PTS 10       // ... Flux2Pts: + this for Flux 2 (two switches): 15 + 10 = 25
#define SM_KI_PERFECT_PTS 15  // #127075 extra on a perfect Ki pulse (the frame meter's teal check)
#define SM_NIN_GAP_MS 500     // #127065 one ninjutsu per throw: gauge drops closer than this are the same throw
#define SM_REPEAT_PCT 80  // #127568 (was 60)
#define SM_REPEAT_FLOOR_PCT 40  // #127568 (was 10)
#define SM_MULTI_PCT 100  // #127568 (was 50)
#define SM_DECAY_DELAY_MS 500   // #127568 human tuning (#126945 1.5 s, then 0.5 s); was 4000,  // human #126785: was 2500
#define SM_DECAY_PER_S 30   // #127568 (was 12);   // human #126785: harder to lose rank (2.5x ranks drain at the old 12/s)
#define SM_DECAY_RANK_PCT 50  // #127568 (was 35)
#define SM_DECAY_RAMP_PCT 150 // #127568 (was 0);     // human #126972: +N % drain per idle second after the delay (fast fade after a combo ends); 0 = flat
#define SM_COMBAT_MS 8000
#define SM_KI_HIT_MS 3000        // human #126744: whiffs must not raise the meter (Ki pulse only counts in a combo that landed)
#define SM_DAMAGE_GRACE_MS 1500  // live #126502: one multi-hit enemy combo = one rank drop
#define SM_STARTUP_MIN_F 15   // #126821: startups at or below this many 60 fps frames get no bonus
#define SM_STARTUP_MAX_F 60   // ... at or above this the full bonus
#define SM_STARTUP_PCT 100    // full bonus: points x2
#define SM_COUNTER_PTS 30
#define SM_NIN_PTS 20
#define SM_SOUL_PTS 40
#define SM_STYLE_PTS 15
#define SM_SWAP_PTS 70      // #127057 weapon swap attack (human 2026-12-01: 70; 2026-11-25: 50, doubled from 25, hard to do mid combat)
#define SM_SWAP_MS 600      // a move that starts within this of a weapon slot change is the swap attack (old rule, SmSwapHit)
#define SM_SWITCH_MS 3000   // [StyleMeter] WeaponSwitchMs: a hit with another weapon within this of the last hit is a weapon switch
#define SM_GS_PTS 25        // #127213 guardian spirit skill (Spirit Force gauge spent at a move start)
#define SM_GS_MS 1000       // ... the gauge drop must come within this of the move start
#define SM_COMBO_MS 3000        // human: combo = landed hits each within this of the previous one; getting hit breaks it
#define SM_COMBO_STEP 10        // ... a bonus every this many hits in one combo
#define SM_COMBO_BASE 25        // ... first milestone's bonus, each later one +SM_COMBO_INC, never above SM_COMBO_MAX (25, 40, 55, 70, 85, 100, 100..)
#define SM_COMBO_INC 15
#define SM_COMBO_MAX 100
#define SM_GS_HOLD_MS 1500      // human: a guardian spirit spend in combat holds the drain this long (the summoned spirit's first hit comes ~1.5 s later)
#define SM_GS_SUMMON_MS 8000  // human: hits by the summoned guardian spirit (R2 + Triangle / RT + Y) count this long after its Spirit Force spend
#define SM_GS_DROP 1.f      // ... by at least this much below the value just before the move
#define SM_MA_PTS SM_NIN_PTS // #127295 martial art: same as the ninjutsu bonus (ini MartialArtPts unset = NinjutsuPts)
#define SM_SKILL_NONE_ID 0xBA71u  // #127295 action-row skill word the game's AttackSkill test (cond 0x2F, 0x2EA15B) treats as none
#define SM_ACT_NONE 0xFFFFFFFFu
#define SM_LOOP_REPS 2      // [StyleMeter] LoopReps: cycles of a 1- or 2-move loop allowed before each further use costs points (0 = off, 2..7; human 2026-11-25: A A or A B A B is fine, the next repeat costs)
#define SM_LOOP_DODGE 0xFFFFFF01u    // loop sequence pseudo act ids of the avoid events (no real action id is this high)
#define SM_LOOP_DEFLECT 0xFFFFFF02u
#define SM_LOOP_COUNTER 0xFFFFFF03u  // an avoid counter with no move key (SmOnAvoidCounter; the game glue passes the move)
#define SM_LOOP_PTS 10      // [StyleMeter] LoopPenaltyPts: points taken off per looped use
#define SM_DAMAGE_PCT 50    // [StyleMeter] DamagePenaltyPct (human 2026-11-26, more casual): getting hit costs half a rank drop (100 = the old full drop)
#define SM_DAMAGE_FULL_RANK 3  // [StyleMeter] DamageFullRank (human 2026-11-28): from this rank (3 = A) a hit is the full drop; below it DamagePenaltyPct
// human 2026-11-25: the loop penalty depends on the rank when the looped use starts: D..B none (the use scores in full), A = the use
// scores LoopHalfPct % (no points taken off), S and up = scores 0 and costs LoopPenaltyPts. Ranks 0 D .. 6 SSS.
#define SM_LOOP_HALF_RANK 3  // [StyleMeter] LoopHalfRank: from this rank a looped use scores LoopHalfPct % (3 = A)
#define SM_LOOP_FULL_RANK 4  // [StyleMeter] LoopFullRank: from this rank a looped use scores 0 and costs LoopPenaltyPts (4 = S)
#define SM_LOOP_HALF_PCT 50  // [StyleMeter] LoopHalfPct
#define SM_LOOP_FREE_KI_MS 1000  // [StyleMeter] LoopFreeKiMs: zero-Ki loops on a human boss are free while its Ki is <= 0 and this long after
#define SM_MULTI_CAP 4      // [StyleMeter] MultiHitCap: hits per use that score / count toward the combo (0 = no cap)
#define SM_BURST_PTS 40     // human: [StyleMeter] BurstBreakPts, a boss's red (burst / GreatAttack) attack interrupted by your hit during its wind-up
#define SM_BURST_MS 1500    // ... BurstBreakMs: the boss's burst action must end within this of the hit that broke it
#define SM_BURST_CTR_ACT 1095u  // ... BurstCounterAct: the player's burst counter action id (live 2026-11-25: act 0x447 every time, 1 f startup,
                               // pad B+RT; its hit lands after the red attack is out, the boss then goes to its burst-broken action). 0 = off
#define SM_BURST_AVOID_MS 300  // an avoid (dodge / deflect / counter) this soon after a burst-counter Burst Break is that same event (not paid)
#define SM_VERS_STEP 5        // [StyleMeter] VersatilityStep: versatility multiplier tier every this many distinct moves (0 = off), human 2026-11-26
#define SM_VERS_BASE_PCT 10   // ... VersatilityBasePct: the first tier's multiplier (+10 % at 5 moves)
#define SM_VERS_INC_PCT 5     // ... VersatilityIncPct: each later tier adds this much (10 moves +15 %, 15 +20 %, ..)
#define SM_VERS_LATE_FROM 30  // ... VersatilityLateFrom: past this many distinct moves each tier adds VersatilityLateIncPct instead (human 2026-11-28; 0 = never)
#define SM_VERS_LATE_INC 3    // ... VersatilityLateIncPct: 35 moves +38 %, 40 +41 %, .. no cap
#define SM_DECAY_LOW_RANK 2   // [StyleMeter] DecayLowRank: ranks D..this (B) drain at DecayLowPct % (human 2026-11-26: casual friendly)
#define SM_DECAY_LOW_PCT 78   // ... DecayLowPct: 78 = 22 % slower (human 2026-11-27: was 60; x1.3 so the x1.3 bars empty in the 1.8.47 time); 100 = same as A+
#define SM_DECAY_HIGH_RANK 3  // [StyleMeter] DecayHighRank: ranks this (A) and up drain at DecayHighPct % (human 2026-11-26, 1.8.48: top ranks too easy to hold)
#define SM_DECAY_HIGH_PCT 182 // ... DecayHighPct: 182 = 82 % faster (human 2026-11-27: was 130; a full A..SS bar empties ~15 % sooner than 1.8.47, SSS ~25 %); 100 = off
#define SM_DECAY_S_PCT 200    // [StyleMeter] DecayPctS / DecayPctSS / DecayPctSSS (human 2026-11-26, 1.8.48): on top of DecayHighPct, S drains 20 %,
#define SM_DECAY_SS_PCT 200   // SS 30 % and SSS 40 % faster again (100 = off)
#define SM_DECAY_SSS_PCT 200  // human 2026-11-27: all three 100; 2026-11-29: all three 200 = S..SSS drain twice as fast
#define SM_SLOW_MS 300        // [StyleMeter] SlowMoveMs: a use that lands its first hit this long (ms) after it started is a slow move (0 = off)
#define SM_SLOW_STEP_PCT 100  // ... SlowMoveStepPct: + this % per second past SlowMoveMs (100 = +1x a second; 0 = flat x2), human 2026-11-26
#define SM_SLOW_TOP_PCT 300   // ... SlowMoveTopPct: the curve stops here (human 2026-11-26: 300 = x3, at 1.5 s)
#define SM_SLOW_PCT 200       // ... SlowMovePct: a slow move's hits x this % (never below the startup ramp)
#define SM_SLOW_CM 500        // ... SlowMovePauseCm: the drain pause AND the x2 need a boss this close (cm; 0 = any distance; human 2026-11-26)
#define SM_FAR_CM 500         // [StyleMeter] FarDrainCm: the nearest boss farther than this (cm) -> drain x FarDrainPct (human 2026-11-26)
#define SM_FAR_PCT 33         // ... FarDrainPct: 33 = a third of the normal speed at every rank while the boss is far away (100 = off; human 2026-11-30, was 50)
#define SM_SLOW_PAUSE_MS 300  // ... SlowMovePauseMs: the drain pause starts this long into an attack with no hit yet (human 2026-11-28: 300, the x2 SlowMoveMs too)
#define SM_SLOW_MAX_MS 5000   // ... SlowMovePauseMaxMs: longest drain pause per use (a held charge cannot freeze the meter; 0 = no pause; human 2026-11-26: was 3000)
#define SM_VAR_STEP 5         // [StyleMeter] VarietyStep: a bonus every this many distinct moves in one run
#define SM_VAR_BASE 20        // ... VarietyBonus: first milestone's bonus (0 = off)
#define SM_VAR_INC 10         // ... VarietyBonusStep: the 2nd milestone pays this much more than the 1st
#define SM_VAR_PCT 120       // ... VarietyPct: every milestone bonus scaled by this % (human 2026-11-25: +20%), rounded
#define SM_VAR_GROW 3         // ... VarietyBonusGrow: each later step grows by this much (20, 30, 43, 59, 78, 100, .. 295 at 60 moves)
#define SM_VAR_MAX 60         // ... VarietyMax: no milestone past this many distinct moves (at most SM_VAR_IDS)
#define SM_VAR_IDS 256        // distinct move ids remembered per run
// Points breakdown (human 2026-11-26, result card page 2): every gain is booked to one source (SmAdd's cat), the versatility multiplier's
// extra to SM_PC_VERS; losses to SM_PL_* (drain, hits taken, repetition). The hit path splits a hit into its base, the startup / slow-move
// extra and the counter bonus.
enum { SM_PC_HIT, SM_PC_STARTUP, SM_PC_COUNTER, SM_PC_BLOCK, SM_PC_DODGE, SM_PC_DEFLECT, SM_PC_DISPLACE, SM_PC_KI, SM_PC_MA, SM_PC_NIN,
       SM_PC_SOUL, SM_PC_GS, SM_PC_SWAP, SM_PC_STYLE, SM_PC_BURST, SM_PC_COMBO, SM_PC_VARIETY, SM_PC_FLUX, SM_PC_GRAPPLE, SM_PC_BLOCKCTR, SM_PC_PURIFY, SM_PC_JUMP, SM_PC_GAP, SM_PC_JUGGLE, SM_PC_LASTSEC, SM_PC_EVADE, SM_PC_AP, SM_PC_VERS, SM_PC_N };  // SM_PC_AP: human 2026-12-07 (Arts Proficiency chain multiplier extra)  // SM_PC_LASTSEC / SM_PC_EVADE: human 2026-12-04 (Last-Second Dodge!, Perfect Evade!)  // SM_PC_JUGGLE: human 2026-12-04 (Juggle Combo! extra)  // SM_PC_JUMP / SM_PC_GAP: human 2026-11-29 (Jump Dodges were booked to Dodges; Gap Closer! extra)
static const char* const sm_pc_name[SM_PC_N] = {"Hits", "Slow / Startup Bonus", "Counters", "Blocked Hits", "I-Frame Dodges", "Deflects", "Displacements",
       "Ki Pulses", "Martial Arts", "Ninjutsu", "Soul Cores", "Guardian Spirit", "Weapon Switches", "Style Switches", "Burst Breaks",
       "Combo Milestones", "Variety Milestones", "Flux", "Grapples", "Block Counters", "Realms Purified", "Jump Dodges", "Gap Closers", "Juggle Combos", "Last-Second Dodges", "Perfect Evades", "Arts Proficiency Bonus", "Versatility Bonus"};
enum { SM_PL_NONE = -1, SM_PL_DRAIN, SM_PL_DAMAGE, SM_PL_LOOP, SM_PL_N };
static const char* const sm_pl_name[SM_PL_N] = {"Meter Drain", "Hits Taken", "Repetition"};
// pseudo move ids for non-hit moves (variety set only; real act ids are small)
#define SM_VAR_DODGE 0xFFFFFF01u
#define SM_VAR_DEFLECT 0xFFFFFF02u
#define SM_VAR_COUNTER 0xFFFFFF03u
#define SM_VAR_KI 0xFFFFFF04u
#define SM_BLOCK_PCT 50       // [StyleMeter] BlockPct: a guarded (blocked) hit is worth this % of a normal hit (human: 'half the points'; 0 = off)

static const char* const sm_rank_name[SM_RANKS] = {"D", "C", "B", "A", "S", "SS", "SSS"};
// Words of the approved sprite set (Temp/rank126376/sprites/sprites.py RANKS).
static const char* const sm_rank_word[SM_RANKS] = {"Dull", "Cunning", "Bold", "Ardent", "Asura", "Sword Saint", "Heavenly"};
// human #126755 too easy (SS in ~40 hits), #126766 4x, #126785 4x too hard (C after 52 hits): 2.5x {40, 60, 80, 100, 130, 160, 200}
// human 2026-11-26 (1.8.48): ranking up too easy: every rank up costs 30 % more (D..SS x1.3, was 120 180 130 180 250 350). SSS is the top bar, not a
// rank up: kept at 500 (a bigger SSS bar would make SSS easier to keep under the same drain).
// Round 2 (same day): the climb from A is harder again: A -> S bar +10 % (257), S -> SS +20 % (390), SS -> SSS +30 % (592).
// human 2026-11-27: too hard now: A -> S, S -> SS and SS -> SSS need 20 % fewer points (257 390 592 -> 206 312 474).
// human 2026-11-27 (later): every rank flat +30 % over 1.8.47 instead (A -> S 234, S -> SS 325, SS -> SSS 455).
// human 2026-11-28: every rank, SSS too, 20 % bigger (was 156 234 169 234 325 455 500).
static const float sm_rank_pts_default[SM_RANKS] = {280.8f, 421.2f, 304.2f, 421.2f, 585.f, 819.f, 900.f};  // human 2026-11-29: D..S x1.5; 2026-11-30: SS and SSS x1.5 too (were x2 = 1092 1200 in 1.8.61; was 187.2 280.8 202.8 280.8 390 546 600)
// (history) human 2026-11-25: D and C twice as long (was 60 90; #127568 was 100 150 200 250 325 400 500)

// human 2026-11-28: defensive variety multiplier. Each defensive type that scored stays fresh DefenseMixMs (20 s; human 2026-11-29, was 30 s) after its last use;
// the number of fresh types sets a multiplier on every point gain (after the versatility multiplier, booked to Versatility bonus):
// 2 types +6 %, 3 +8 %, 4 +10 %, 5 +13 %, 6 +18 %, 7 +21 %, 8 +24 % ([StyleMeter] DefenseMixPct, the % for 0..8 types; human 2026-11-29: each +3,
// was 3 5 7 10 15). human 2026-12-04: Last-Second Dodge! and Perfect Evade! are types of their own (7 and 8 types added).
// human 2026-12-06 (log 00:44:49: guard, weapon swap, guarded hit, then Block Counter! +74 on an SSS gauge the drain had emptied from 613):
// a Block Counter! gives back the drain since the last gain, at most the last SM_BC_REFUND_MS (100 ms buckets, SmBlkCtrRefund).
#define SM_DRB_N 64
#define SM_BC_REFUND_MS 3000
enum { SM_DEF_DEFLECT, SM_DEF_DODGE, SM_DEF_JUMP, SM_DEF_COUNTER, SM_DEF_BLOCKCTR, SM_DEF_DISPLACE, SM_DEF_LASTSEC, SM_DEF_EVADE, SM_DEF_N };
static const char* const sm_def_name[SM_DEF_N] = {"Deflect", "I-Frame Dodge", "Jump Dodge", "Counter", "Block Counter", "Displacement", "Last-Second Dodge", "Perfect Evade"};
#define SM_DEF_MS 20000
#define SM_DEF_PCT_STR "0,0,6,8,10,13,18,21,24"
static const int sm_def_pct_default[SM_DEF_N + 1] = {0, 0, 6, 8, 10, 13, 18, 21, 24};
typedef struct {
    float hit, dodge, ki;                 // base points per event
    float deflect;                        // a clean avoid with the deflect signal, not a skill move
    int repeatPct, repeatFloorPct, multiPct;
    int decayDelayMs; float decayPerS; int decayRankPct; int decayRampPct;
    int damageGraceMs;                    // further damage within this window after a drop costs no extra rank
    int damagePct;                        // human 2026-11-26: getting hit costs this % of a full rank drop (100 = one rank down, gauge empty)
    int damageFullRank;                   // human 2026-11-28: at this rank and up a hit is the full drop (SM_RANKS = never)
    float kiPerfect;                      // #127075 extra points for a perfect Ki pulse (on top of ki)
    int kiHitMs;                          // a Ki pulse scores only this long after the last landed hit (0 = always)
    int combatMs;                         // the meter stays up this long after the last event when no boss fight is live
    int startupMinF, startupMaxF, startupPct;  // #126821 startup scaling
    float counter, nin, soul, style;      // #126843 / #126854 / #126850 bonus points
    float swap; int swapMs;               // #127057 weapon swap attack bonus / window
    int switchMs;                         // weapon switch: the last hit with the other weapon must be this recent
    float gs; int gsMs;                   // #127213 guardian spirit skill bonus / drop window from the move start
    int gsSummonMs;                       // human: summoned guardian spirit hits count this long after the summon's gauge spend (0 = off)
    int comboMs, comboStep, comboBase, comboInc, comboMax;  // human: combo window / milestone size / milestone bonus (0 base = no bonus)
    float ma;                             // #127295 martial art bonus (default = nin)
    int loopReps; float loopPts; int multiHitCap;  // loop penalty cycles (0 = off) / points per looped use; hits per use that score (0 = all)
    int loopHalfRank, loopFullRank, loopHalfPct;  // human: rank tiers of the loop penalty (below half = none; 7 = never)
    float burst; int burstMs, burstSkill; // human: Burst Break bonus / hit -> action end window / 1 = only skill / guardian spirit hits count
    uint32_t burstCtrAct;                 // the player's burst counter action id (its hit breaks a red attack that is already out; 0 = off)
    int versStep, versBasePct, versIncPct, versLateFrom, versLateInc; int decayLowRank, decayLowPct, decayHighRank, decayHighPct, decayTopPct[3];  // human 2026-11-26: versatility multiplier / slower D..B drain
    int varStep, varBase, varInc, varMax, varGrow, varPct; // human: move variety milestone size / first bonus / bonus step / last milestone (distinct moves)
    int blockPct;                         // a hit the enemy guarded is worth this % of a hit (0 = blocked hits score nothing)
    float fluxPts, flux2Pts;  // human 2026-11-26: Flux bonus (SmOnFlux)
    float grapplePts;         // human 2026-11-26: SmOnGrapple
    float purifyPts;          // human 2026-11-28: SmOnPurify
    int farCm, farPct;  // human 2026-11-26: drain x farPct % while the nearest boss is over farCm away
    int slowStepPct, slowTopPct;  // human 2026-11-26: slow-move curve (+% per second past slowMs, cap)
    int slowMs, slowPct, slowCm, slowMaxMs, slowPauseMs;  // human 2026-11-26: slow move (time to land) multiplier / drain pause distance / pause cap
    float rankPts[SM_RANKS];
    int defMs, defPct[SM_DEF_N + 1];      // human 2026-11-28: defensive variety window / % by fresh type count
} SmCfg;

typedef struct { int inWin, sawIfr, hit, sawDeflect, sawSkill, deflFirst, skillIfr, closeDefl; } SmDodge;  // closeDefl: human 2026-12-01  // deflFirst / skillIfr: human 2026-11-29
enum { SM_AV_NONE = 0, SM_AV_DODGE = 1, SM_AV_DEFLECT = 2, SM_AV_COUNTER = 3 };

typedef struct {
    int rank;               // 0 = D .. 6 = SSS
    float pts;              // points inside the rank, 0 .. rankPts[rank]
    int active;             // 0 = idle (D, empty): hidden
    int keepD;              // human 2026-11-26: set by the glue while a boss fight runs: D is the floor (an empty D stays shown, never idle / unranked)
    double lastScore;       // game ms of the last scoring event (decay delay)
    double lastEvent;       // game ms of the last event of any kind (combat timeout)
    uint32_t hist[SM_HIST]; int histN, histPos;
    uint32_t useAct; uint64_t useRun; float useFactor; int useOn;
    SmDodge dodge;
    double lastHit;         // game ms of the last landed hit (Ki pulse gate)
    double lastDamaged;     // game ms of the last rank drop (damage grace), <0 = none
    int dmgFull;            // the last drop was a full drop (grace hits keep the gauge empty)
    uint32_t hitsAtStyle;   // s->hits at the last scored style switch (one switch bonus per landed hit)
    uint32_t hits, dodges, kis, damaged;   // counters (log / tests)
    uint32_t counters, nins, souls, styles;
    uint32_t soulsScored, soulsAtStyle;  // #126913 soul core uses that scored / soulsScored at the last scored style switch
    double lastStyleT;      // #127065 game ms of the last scored style switch (a first switch counts even from idle)
    uint32_t kiPerfects;
    double lastSwap; int swapPaid;   // #127057 game ms of the last weapon slot change / its swap attack already scored
    uint32_t swaps, swapHits;
    int hitSlot; double hitSlotT;    // weapon slot of the last landed hit (-1 unknown) / its game ms (weapon switch bonus)
    uint32_t gsUses, gsHits;  // #127213 guardian spirit skill moves seen / scored
    uint32_t maUses, maHits;  // #127295 martial art moves seen / scored
    double lastSoul;        // game ms of the last scored soul core use (a switch inside that form counts, #126913)
    uint32_t deflects;      // clean avoids that were deflects
    uint32_t counterAvoids; // clean avoids during a skill move that counted as that move's counter
    uint32_t purifies;      // human 2026-11-28: Yokai Realm pools purified by a Ki pulse (SmOnPurify)
    uint32_t blockCounters; // human 2026-11-28: Block Counter! (a guarded hit then a martial art at once / a parry row)
    uint32_t combo, comboBest, comboBonuses;  // human: landed hits in the current combo / longest combo / milestone bonuses paid
    double comboT;          // game ms of the combo's last hit
    uint32_t lpA, lpB; int lpN1, lpN2;   // loop penalty: act of the last / the one before use, trailing period-1 / period-2 run lengths (uses)
    uint64_t lpRun; int lpOn, lpPen, lpHits;  // the current player use (own run key), its loop tier (SM_LP_*), its hits so far (multi-hit cap)
    int lpFree;             // human: set by the game glue each tick: a human boss is at zero Ki (zero-Ki loop): looping costs nothing at any rank
    uint32_t loopHalfs, loopFrees;  // looped uses scored at LoopHalfPct % (rank A) / looped uses forgiven (rank D..B or a zero-Ki loop)
    float loopHalfLost;     // points the rank-A tier did not pay (shown in the "Repetitive!" pop-up)
    uint32_t countedHits, cappedHits, loopPens; float loopLost;  // hits that scored (combo feed) / over the cap / looped uses / points they cost
    uint32_t bursts;        // human: Burst Breaks (a boss's red attack interrupted in its wind-up)
    uint32_t blocked;       // hits the enemy guarded that scored (also counted in hits)
    uint32_t displaces;     // human 2026-11-26: Displacement! awards that scored (result card)
    uint32_t crouchCancels; // human 2026-11-26: crouch (TMTM) cancels (style_tmtm.h, result card)
    uint32_t flux1, flux2;  // human 2026-11-26: Flux 1 / Flux 2 (SmFluxStep, result card)
    uint32_t dispLanded, dispStreaks; float dispStreakLast;  // human 2026-11-26: displacements landed (looped too) / x3 bonuses paid / the last one
    uint32_t grapples;      // human 2026-11-26: Ki-break grapple finishers on a boss (SmOnGrapple)
    float earned[SM_PC_N], lost[SM_PL_N];  // human 2026-11-26: points by source / losses (result card page 2)
    float useMult;          // the current use's startup / slow-move multiplier (to split its hits' points)
    uint32_t varIds[SM_VAR_IDS]; int varN;  // human: distinct moves that scored this run (SmVarietyMove)
    int drainFar;           // human 2026-11-26: set by the glue each tick: the nearest boss is over farCm away -> SmTick drains x farPct %
    int drainHold;          // human 2026-11-26: set by the game glue each tick (slow-move wind-up near a boss): SmTick does not drain
    int jumpPct;            // human 2026-11-28: set by the glue around the move scoring: the first air move after a Jump Dodge! (style_jump.h), 0/100 = none
    uint32_t jumpDodges;    // human 2026-11-28: Jump Dodge! awards (also counted in dodges)
    int gapPct;             // human 2026-11-29: set by the glue around the move scoring: the Gap Closer! move (style_gap.h), 0/100 = none
    uint32_t gapClosers;    // ... Gap Closer! moves that scored (result card)
    int jugglePct;          // human 2026-12-04: set by the glue around the move scoring: a Juggle Combo! runs on the boss hit (style_juggle.h), 0/100 = none
    uint32_t juggles;       // ... Juggle Combo! starts (result card)
    uint32_t lastSecDodges, perfectEvades;  // human 2026-12-04: Last-Second Dodge! / Perfect Evade! awards (result card; not in dodges / counterAvoids)
    double defT[SM_DEF_N]; int defHas;  // human 2026-11-28: game ms each defensive type last scored / bit = seen since the reset
    int defPctNow;          // set by the glue each tick (SmDefPct): the defensive variety % SmAdd applies
    float defPts;           // points the defensive variety multiplier added
    uint32_t varBonuses; int varMile; float varLastPts, varPts; float versPts;  // variety milestones paid / the last one (distinct moves, bonus) / all bonus points
    float drB[SM_DRB_N]; int64_t drBi[SM_DRB_N]; float drPeak;  // human 2026-12-06: drain since the last gain (100 ms buckets) / the meter held at that gain (SmBlkCtrRefund)
    float bcRefunded;       // human 2026-12-06: drain points a Block Counter! gave back (log)
    int apPct10;            // human 2026-12-07: set by the glue each tick: Arts Proficiency chain multiplier, tenths of a % (1.5 % per full 10 s of the current AP chain; 0 = AP off)
    float apPts;            // ... points it added
    uint32_t apLongestMs, apTotalMs;  // ... set by the glue each tick: this run's longest AP chain / all AP time (game ms; the tracker restarts them at a fight start / death / load)
} SmState;

static inline void SmCfgDefaults(SmCfg* c) {
    c->hit = (float)SM_HIT_PTS; c->dodge = (float)SM_DODGE_PTS; c->deflect = (float)SM_DEFLECT_PTS; c->ki = (float)SM_KI_PTS; c->kiPerfect = (float)SM_KI_PERFECT_PTS;
    c->repeatPct = SM_REPEAT_PCT; c->repeatFloorPct = SM_REPEAT_FLOOR_PCT; c->multiPct = SM_MULTI_PCT;
    c->decayDelayMs = SM_DECAY_DELAY_MS; c->decayPerS = (float)SM_DECAY_PER_S; c->decayRankPct = SM_DECAY_RANK_PCT; c->decayRampPct = SM_DECAY_RAMP_PCT;
    c->startupMinF = SM_STARTUP_MIN_F; c->startupMaxF = SM_STARTUP_MAX_F; c->startupPct = SM_STARTUP_PCT;
    c->counter = (float)SM_COUNTER_PTS; c->nin = (float)SM_NIN_PTS; c->soul = (float)SM_SOUL_PTS; c->style = (float)SM_STYLE_PTS; c->swap = (float)SM_SWAP_PTS; c->swapMs = SM_SWAP_MS; c->switchMs = SM_SWITCH_MS;
    c->gs = (float)SM_GS_PTS; c->gsMs = SM_GS_MS; c->gsSummonMs = SM_GS_SUMMON_MS;
    c->comboMs = SM_COMBO_MS; c->comboStep = SM_COMBO_STEP; c->comboBase = SM_COMBO_BASE; c->comboInc = SM_COMBO_INC; c->comboMax = SM_COMBO_MAX;
    c->burst = (float)SM_BURST_PTS; c->burstMs = SM_BURST_MS; c->burstSkill = 0; c->burstCtrAct = SM_BURST_CTR_ACT;
    c->ma = c->nin;  // #127295 the martial art bonus follows the ninjutsu bonus unless set
    c->loopReps = SM_LOOP_REPS; c->loopPts = (float)SM_LOOP_PTS; c->multiHitCap = SM_MULTI_CAP;
    c->loopHalfRank = SM_LOOP_HALF_RANK; c->loopFullRank = SM_LOOP_FULL_RANK; c->loopHalfPct = SM_LOOP_HALF_PCT;
    c->combatMs = SM_COMBAT_MS; c->kiHitMs = SM_KI_HIT_MS; c->damageGraceMs = SM_DAMAGE_GRACE_MS; c->damagePct = SM_DAMAGE_PCT; c->damageFullRank = SM_DAMAGE_FULL_RANK;
    c->blockPct = SM_BLOCK_PCT;
    c->farCm = SM_FAR_CM; c->farPct = SM_FAR_PCT; c->fluxPts = (float)SM_FLUX_PTS; c->flux2Pts = (float)SM_FLUX2_PTS; c->grapplePts = (float)SM_GRAPPLE_PTS; c->purifyPts = (float)SM_PURIFY_PTS;
    c->slowStepPct = SM_SLOW_STEP_PCT; c->slowTopPct = SM_SLOW_TOP_PCT;
    c->slowMs = SM_SLOW_MS; c->slowPct = SM_SLOW_PCT; c->slowCm = SM_SLOW_CM; c->slowMaxMs = SM_SLOW_MAX_MS; c->slowPauseMs = SM_SLOW_PAUSE_MS;
    c->versStep = SM_VERS_STEP; c->versBasePct = SM_VERS_BASE_PCT; c->versIncPct = SM_VERS_INC_PCT; c->versLateFrom = SM_VERS_LATE_FROM; c->versLateInc = SM_VERS_LATE_INC; c->decayLowRank = SM_DECAY_LOW_RANK; c->decayLowPct = SM_DECAY_LOW_PCT; c->decayHighRank = SM_DECAY_HIGH_RANK; c->decayHighPct = SM_DECAY_HIGH_PCT; c->decayTopPct[0] = SM_DECAY_S_PCT; c->decayTopPct[1] = SM_DECAY_SS_PCT; c->decayTopPct[2] = SM_DECAY_SSS_PCT;
    c->varStep = SM_VAR_STEP; c->varBase = SM_VAR_BASE; c->varInc = SM_VAR_INC; c->varMax = SM_VAR_MAX; c->varGrow = SM_VAR_GROW; c->varPct = SM_VAR_PCT;
    for (int i = 0; i < SM_RANKS; ++i) c->rankPts[i] = sm_rank_pts_default[i];
    c->defMs = SM_DEF_MS; for (int i = 0; i <= SM_DEF_N; ++i) c->defPct[i] = sm_def_pct_default[i];
}
// Clamp ini values into sane ranges (no zero-size rank, no negative points).
static inline void SmCfgClamp(SmCfg* c) {
    if (c->defMs < 0) c->defMs = 0; if (c->defMs > 600000) c->defMs = 600000;  // human 2026-11-28 defensive variety
    for (int i = 0; i <= SM_DEF_N; ++i) { if (c->defPct[i] < 0) c->defPct[i] = 0; if (c->defPct[i] > 200) c->defPct[i] = 200; }
    if (c->hit < 0) c->hit = 0; if (c->dodge < 0) c->dodge = 0; if (c->deflect < 0) c->deflect = 0; if (c->ki < 0) c->ki = 0; if (c->kiPerfect < 0) c->kiPerfect = 0;
    if (c->repeatPct < 0) c->repeatPct = 0; if (c->repeatPct > 100) c->repeatPct = 100;
    if (c->repeatFloorPct < 0) c->repeatFloorPct = 0; if (c->repeatFloorPct > 100) c->repeatFloorPct = 100;
    if (c->multiPct < 0) c->multiPct = 0; if (c->multiPct > 100) c->multiPct = 100;
    if (c->decayDelayMs < 0) c->decayDelayMs = 0; if (c->decayPerS < 0) c->decayPerS = 0; if (c->decayRankPct < 0) c->decayRankPct = 0; if (c->decayRampPct < 0) c->decayRampPct = 0;
    if (c->combatMs < 0) c->combatMs = 0;
    if (c->damageGraceMs < 0) c->damageGraceMs = 0;
    if (c->damagePct < 0) c->damagePct = 0; if (c->damagePct > 100) c->damagePct = 100;
    if (c->damageFullRank < 0) c->damageFullRank = 0; if (c->damageFullRank > SM_RANKS) c->damageFullRank = SM_RANKS;
    if (c->kiHitMs < 0) c->kiHitMs = 0;
    if (c->startupMinF < 0) c->startupMinF = 0; if (c->startupMaxF <= c->startupMinF) c->startupMaxF = c->startupMinF + 1;
    if (c->startupPct < 0) c->startupPct = 0; if (c->startupPct > 500) c->startupPct = 500;
    if (c->counter < 0) c->counter = 0; if (c->nin < 0) c->nin = 0; if (c->soul < 0) c->soul = 0; if (c->style < 0) c->style = 0;
    if (c->swap < 0) c->swap = 0; if (c->swapMs < 0) c->swapMs = 0; if (c->swapMs > 5000) c->swapMs = 5000; if (c->switchMs < 0) c->switchMs = 0; if (c->switchMs > 30000) c->switchMs = 30000;
    if (c->gs < 0) c->gs = 0; if (c->gsMs < 0) c->gsMs = 0; if (c->gsMs > 5000) c->gsMs = 5000;
    if (c->gsSummonMs < 0) c->gsSummonMs = 0; if (c->gsSummonMs > 30000) c->gsSummonMs = 30000;
    if (c->comboMs < 200) c->comboMs = 200; if (c->comboMs > 20000) c->comboMs = 20000; if (c->comboStep < 2) c->comboStep = 2; if (c->comboStep > 1000) c->comboStep = 1000;
    if (c->comboBase < 0) c->comboBase = 0; if (c->comboInc < 0) c->comboInc = 0; if (c->comboMax < c->comboBase) c->comboMax = c->comboBase;
    if (c->ma < 0) c->ma = 0;
    if (c->loopReps < 0) c->loopReps = 0; if (c->loopReps == 1) c->loopReps = 2; if (c->loopReps > 7) c->loopReps = 7;
    if (c->loopFullRank < 0) c->loopFullRank = 0; if (c->loopFullRank > 7) c->loopFullRank = 7;
    if (c->loopHalfRank < 0) c->loopHalfRank = 0; if (c->loopHalfRank > c->loopFullRank) c->loopHalfRank = c->loopFullRank;
    if (c->loopHalfPct < 0) c->loopHalfPct = 0; if (c->loopHalfPct > 100) c->loopHalfPct = 100;
    if (c->loopPts < 0) c->loopPts = 0; if (c->loopPts > 1000) c->loopPts = 1000; if (c->multiHitCap < 0) c->multiHitCap = 0; if (c->multiHitCap > 64) c->multiHitCap = 64;
    if (c->burst < 0) c->burst = 0; if (c->burstMs < 100) c->burstMs = 100; if (c->burstMs > 10000) c->burstMs = 10000; c->burstSkill = c->burstSkill ? 1 : 0;
    if (c->blockPct < 0) c->blockPct = 0; if (c->blockPct > 100) c->blockPct = 100;
    if (c->slowStepPct < 0) c->slowStepPct = 0; if (c->slowStepPct > 1000) c->slowStepPct = 1000; if (c->slowTopPct > 2000) c->slowTopPct = 2000;
    if (c->slowMs < 0) c->slowMs = 0; if (c->slowMs > 10000) c->slowMs = 10000; if (c->slowPct < 100) c->slowPct = 100; if (c->slowTopPct < c->slowPct) c->slowTopPct = c->slowPct; if (c->slowPct > 1000) c->slowPct = 1000;
    if (c->grapplePts < 0.f) c->grapplePts = 0.f; if (c->purifyPts < 0.f) c->purifyPts = 0.f;
    if (c->fluxPts < 0.f) c->fluxPts = 0.f; if (c->flux2Pts < 0.f) c->flux2Pts = 0.f;
    if (c->farCm < 0) c->farCm = 0; if (c->farPct < 0) c->farPct = 0; if (c->farPct > 100) c->farPct = 100;
    if (c->slowCm < 0) c->slowCm = 0; if (c->slowCm > 100000) c->slowCm = 100000; if (c->slowMaxMs < 0) c->slowMaxMs = 0; if (c->slowMaxMs > 30000) c->slowMaxMs = 30000; if (c->slowPauseMs < 0) c->slowPauseMs = 0; if (c->slowPauseMs > 10000) c->slowPauseMs = 10000;
    if (c->varStep < 1) c->varStep = 1; if (c->varStep > SM_VAR_IDS) c->varStep = SM_VAR_IDS; if (c->varBase < 0) c->varBase = 0; if (c->varInc < 0) c->varInc = 0; if (c->varGrow < 0) c->varGrow = 0; if (c->varPct < 0) c->varPct = 0; if (c->varPct > 1000) c->varPct = 1000;
    if (c->varMax < 0) c->varMax = 0; if (c->varMax > SM_VAR_IDS) c->varMax = SM_VAR_IDS;
    if (c->versStep < 0) c->versStep = 0; if (c->versBasePct < 0) c->versBasePct = 0; if (c->versIncPct < 0) c->versIncPct = 0;
    if (c->versBasePct > 1000) c->versBasePct = 1000; if (c->versIncPct > 1000) c->versIncPct = 1000;
    if (c->versLateFrom < 0) c->versLateFrom = 0; if (c->versLateInc < 0) c->versLateInc = 0; if (c->versLateInc > 1000) c->versLateInc = 1000;
    if (c->decayLowPct < 0) c->decayLowPct = 0; if (c->decayLowPct > 1000) c->decayLowPct = 1000; if (c->decayLowRank < -1) c->decayLowRank = -1; if (c->decayLowRank > SM_RANKS - 1) c->decayLowRank = SM_RANKS - 1;
    if (c->decayHighPct < 0) c->decayHighPct = 0; if (c->decayHighPct > 1000) c->decayHighPct = 1000; if (c->decayHighRank < 0) c->decayHighRank = 0; if (c->decayHighRank > SM_RANKS) c->decayHighRank = SM_RANKS;
    for (int i = 0; i < 3; ++i) { if (c->decayTopPct[i] < 0) c->decayTopPct[i] = 0; if (c->decayTopPct[i] > 1000) c->decayTopPct[i] = 1000; }
    for (int i = 0; i < SM_RANKS; ++i) if (!(c->rankPts[i] >= 1.f)) c->rankPts[i] = 1.f;
}
// human 2026-12-06: drain since the last gain, in 100 ms buckets (SmTick notes, SmAdd / a hit taken clears).
static inline void SmDrClear(SmState* s) { for (int i = 0; i < SM_DRB_N; ++i) { s->drB[i] = 0.f; s->drBi[i] = -1; } }
static inline void SmDrNote(SmState* s, double t, float d) {
    if (!(d > 0.f)) return;
    const int64_t bi = (int64_t)(t / 100.0); const int k = (int)(((bi % SM_DRB_N) + SM_DRB_N) % SM_DRB_N);
    if (s->drBi[k] != bi) { s->drBi[k] = bi; s->drB[k] = 0.f; }
    s->drB[k] += d;
}
static inline void SmReset(SmState* s) {
    uint8_t* p = (uint8_t*)s; for (unsigned i = 0; i < sizeof *s; ++i) p[i] = 0;
    s->useAct = SM_ACT_NONE; s->lastScore = s->lastEvent = s->lastHit = s->lastSoul = s->lastSwap = s->lastStyleT = s->hitSlotT = s->comboT = -1e18; s->lastDamaged = -1; s->hitSlot = -1;
    s->lpA = s->lpB = SM_ACT_NONE;
    SmDrClear(s);
}
static inline float SmGauge(const SmState* s, const SmCfg* c) {
    if (!s->active) return 0.f;
    const float g = s->pts / c->rankPts[s->rank];
    return g < 0.f ? 0.f : g > 1.f ? 1.f : g;
}
// Versatility multiplier (human 2026-11-26): every point gain is scaled by 1 + SmVersPct / 100, from the run's distinct move count (s->varN):
// versStep (5) moves = versBasePct (10) %, then +versIncPct (5) % every versStep more (10 = 15 %, 15 = 20 %, ..), no cap; past versLateFrom (30) moves +versLateInc (3) % a tier. versStep 0 = off.
static inline int SmVersPct(const SmState* s, const SmCfg* c) {
    if (c->versStep <= 0 || s->varN < c->versStep) return 0;
    const int k = s->varN / c->versStep;  // tiers reached
    // human 2026-11-28: from move versLateFrom + 1 on, each tier adds versLateInc (3 %) instead of versIncPct (5 %): 30 = +35 %, 35 +38 %, 40 +41 %
    const int kl = c->versLateFrom > 0 ? c->versLateFrom / c->versStep : k;  // tiers at the full step
    if (k <= kl) return c->versBasePct + (k - 1) * c->versIncPct;
    return c->versBasePct + (kl - 1) * c->versIncPct + (k - kl) * c->versLateInc;
}
// human 2026-11-28: the sources that are a move's own points (the Jump Dodge! air bonus scales these, not combo / variety / Ki / avoids)
static inline int SmJumpCat(int cat) { return cat == SM_PC_HIT || cat == SM_PC_BLOCK || cat == SM_PC_MA || cat == SM_PC_NIN || cat == SM_PC_SOUL || cat == SM_PC_GS; }
// Points the meter can still lose (this rank's gauge + every lower rank's bar).
static inline float SmHeld(const SmState* s, const SmCfg* c) { float a = s->active ? s->pts : 0.f; for (int r = 0; r < s->rank; ++r) a += c->rankPts[r]; return a; }
// human 2026-12-06: raw meter raise (ranks up, capped at the top); books nothing.
static inline void SmRaise(SmState* s, const SmCfg* c, float pts) {
    s->active = 1; s->pts += pts;
    while (s->rank < SM_RANKS - 1 && s->pts >= c->rankPts[s->rank]) { s->pts -= c->rankPts[s->rank]; s->rank++; }
    if (s->rank == SM_RANKS - 1 && s->pts > c->rankPts[s->rank]) s->pts = c->rankPts[s->rank];
}
// Adds pts x the versatility multiplier, booked to source `cat` (SM_PC_*; the multiplier's extra to SM_PC_VERS); returns the points
// actually added (0 for pts <= 0).
static inline float SmAdd(SmState* s, const SmCfg* c, float pts, int cat) {
    if (pts <= 0.f) return 0.f;
    if (s->jumpPct > 100 && SmJumpCat(cat)) pts = pts * (float)s->jumpPct / 100.f;  // human 2026-11-28: air move after a Jump Dodge!
    if (cat >= 0 && cat < SM_PC_N) s->earned[cat] += pts;
    if (s->gapPct > 100 && SmJumpCat(cat)) { const float x = pts * (float)(s->gapPct - 100) / 100.f; pts += x; s->earned[SM_PC_GAP] += x; }  // human 2026-11-29: Gap Closer! (extra booked to Gap Closers)
    if (s->jugglePct > 100 && SmJumpCat(cat)) { const float x = pts * (float)(s->jugglePct - 100) / 100.f; pts += x; s->earned[SM_PC_JUGGLE] += x; }  // human 2026-12-04: Juggle Combo!
    const int vp = SmVersPct(s, c);
    if (vp > 0) { const float x = pts * (float)vp / 100.f; pts += x; s->versPts += x; s->earned[SM_PC_VERS] += x; }
    if (s->defPctNow > 0) { const float x = pts * (float)s->defPctNow / 100.f; pts += x; s->defPts += x; s->earned[SM_PC_VERS] += x; }  // human 2026-11-28
    if (s->apPct10 > 0) { const float x = pts * (float)s->apPct10 / 1000.f; pts += x; s->apPts += x; s->earned[SM_PC_AP] += x; }  // human 2026-12-07: Arts Proficiency chain (every gain while AP runs)
    SmRaise(s, c, pts);
    SmDrClear(s); s->drPeak = SmHeld(s, c);  // human 2026-12-06: a gain starts a new drain stretch (SmBlkCtrRefund)
    return pts;
}
// human 2026-11-28: defensive variety. SmDefNote when a defensive event scored; SmDefCount = fresh types at t; SmDefPct = their %.
static inline void SmDefNote(SmState* s, int type, double t) { if (type >= 0 && type < SM_DEF_N) { s->defT[type] = t; s->defHas |= 1 << type; } }
static inline int SmDefCount(const SmState* s, const SmCfg* c, double t) {
    int n = 0; for (int i = 0; i < SM_DEF_N; ++i) if ((s->defHas >> i & 1) && t - s->defT[i] <= (double)c->defMs) n++;
    return n;
}
static inline int SmDefPct(const SmState* s, const SmCfg* c, double t) { const int n = SmDefCount(s, c, t); return c->defMs > 0 ? c->defPct[n] : 0; }
static inline void SmDefReset(SmState* s) { s->defHas = 0; s->defPctNow = 0; }
// Points lost (loop penalty): drains like SmTick's decay (below 0 drops a rank, refilled from that rank's top; at D it ends empty / idle).
// Does not touch lastScore. Nothing to lose when idle.
// human 2026-11-26: a boss fight is running (glue, every tick): the meter shows at least D from the first boss hit to the fight's end, so
// stopping or running away sits at D instead of going unranked. Off again: an empty D goes idle with the next decay as before.
static inline void SmKeepD(SmState* s, int on) { s->keepD = on ? 1 : 0; if (on && !s->active) { s->active = 1; s->rank = 0; s->pts = 0.f; } }
// lcat: the loss's source (SM_PL_*; SM_PL_NONE = not booked).
static inline void SmSub(SmState* s, const SmCfg* c, float pts, int lcat) {
    if (!(pts > 0.f) || !s->active) return;
    if (lcat >= 0 && lcat < SM_PL_N) { const float h = SmHeld(s, c); s->lost[lcat] += pts < h ? pts : h; }
    s->pts -= pts;
    while (s->pts < 0.f) {
        if (s->rank == 0) { s->pts = 0.f; s->active = s->keepD ? 1 : 0; s->useOn = 0; break; }
        s->rank--; s->pts += c->rankPts[s->rank];
    }
}
// Loop penalty, once per new player use with act id `act`: 1 = the use continues a period-1 (A A A ..) or period-2 (A B A B ..) loop that
// already completed loopReps cycles (period 1: more than loopReps uses in a row, period 2: more than 2 x loopReps). Unknown act breaks it.
static inline int SmLoopStep(SmState* s, const SmCfg* c, uint32_t act) {
    if (act == SM_ACT_NONE || act == 0) { s->lpA = s->lpB = SM_ACT_NONE; s->lpN1 = s->lpN2 = 0; return 0; }
    const int n1 = act == s->lpA ? s->lpN1 + 1 : 1;
    const int n2 = s->lpA == SM_ACT_NONE || act == s->lpA ? 1 : act == s->lpB && s->lpN2 >= 2 ? s->lpN2 + 1 : 2;
    s->lpN1 = n1; s->lpN2 = n2; s->lpB = s->lpA; s->lpA = act;
    return c->loopReps > 0 && (n1 > c->loopReps || n2 > 2 * c->loopReps);
}
// Tier of a looped use (human 2026-11-25), from the rank when it starts: SM_LP_NONE below loopHalfRank (D..B: scores in full),
// SM_LP_HALF below loopFullRank (A: scores loopHalfPct %, nothing taken off), SM_LP_FULL from it (S..SSS: scores 0, costs loopPts).
// A zero-Ki loop on a human boss (s->lpFree, set by the glue) is always SM_LP_NONE. The loop sequence itself is counted either way.
enum { SM_LP_NONE = 0, SM_LP_HALF = 1, SM_LP_FULL = 2 };
static inline int SmLoopTier(SmState* s, const SmCfg* c, int looped) {
    if (!looped) return SM_LP_NONE;
    if (s->lpFree || s->rank < c->loopHalfRank) { s->loopFrees++; return SM_LP_NONE; }
    if (s->rank < c->loopFullRank) { s->loopHalfs++; return SM_LP_HALF; }
    return SM_LP_FULL;
}
static inline void SmLoopPay(SmState* s, const SmCfg* c) { s->loopPens++; s->loopLost += c->loopPts; SmSub(s, c, c->loopPts, SM_PL_LOOP); }
// A player use (act, run key): the first call of a new run steps the loop (and pays a looped use's penalty); returns its tier (SM_LP_*).
static inline int SmLoopUse(SmState* s, const SmCfg* c, uint32_t act, uint64_t run) {
    if (!s->lpOn || run != s->lpRun) {
        s->lpOn = 1; s->lpRun = run; s->lpHits = 0; s->lpPen = SmLoopTier(s, c, SmLoopStep(s, c, act));
        if (s->lpPen == SM_LP_FULL) SmLoopPay(s, c);
    }
    return s->lpPen;
}
// A one-shot move with no use of its own (pseudo act id): one step; returns its tier (SM_LP_FULL: penalty paid). The current use is
// untouched, so the further hits of an attack that a dodge happened in stay that attack's use.
static inline int SmLoopEvent(SmState* s, const SmCfg* c, uint32_t act) {
    const int pen = SmLoopTier(s, c, SmLoopStep(s, c, act));
    if (pen == SM_LP_FULL) SmLoopPay(s, c);
    return pen;
}
// Points of a one-shot move of tier `tier`: 0 when full, loopHalfPct % when half (the part not paid goes to s->loopHalfLost).
static inline float SmLoopScale(SmState* s, const SmCfg* c, int tier, float pts) {
    if (tier == SM_LP_FULL) return 0.f;
    if (tier != SM_LP_HALF) return pts;
    const float p = pts * (float)c->loopHalfPct / 100.f;
    s->loopHalfLost += pts - p; return p;
}
// Move variety: a new run (fight start / death / load). The meter itself is untouched.
static inline void SmVarietyReset(SmState* s) { s->varN = 0; s->varMile = 0; s->varLastPts = 0.f; }
// Move variety: move `id` scored (a real act id or SM_VAR_*). A new distinct move that brings the count to a milestone (every varStep, up to
// varMax) pays the bonus (added to the gauge, refreshes the decay delay) and returns it; else 0 (s->varMile = the count it paid at).
static inline float SmVarietyMove(SmState* s, const SmCfg* c, double t, uint32_t id) {
    if (id == SM_ACT_NONE || id == 0 || s->varN >= SM_VAR_IDS) return 0.f;  // the set keeps counting past varMax (versatility)
    for (int i = 0; i < s->varN; ++i) if (s->varIds[i] == id) return 0.f;
    s->varIds[s->varN++] = id;
    if (c->varStep <= 0 || s->varN % c->varStep || s->varN > c->varMax) return 0.f;
    const int k = s->varN / c->varStep - 1;  // 0 = the first milestone; the step itself grows by varGrow each milestone
    float b = (float)(int)((float)(c->varBase + k * c->varInc + c->varGrow * k * (k - 1) / 2) * (float)c->varPct / 100.f + 0.5f);
    if (!(b > 0.f) || c->varBase <= 0) return 0.f;  // VarietyBonus 0 = off (the count still runs)
    b = SmAdd(s, c, b, SM_PC_VARIETY); s->lastEvent = s->lastScore = t;
    s->varBonuses++; s->varMile = s->varN; s->varLastPts = b; s->varPts += b;
    return b;
}
// Variety factor for a NEW use of action id `act` (1.0 for an unknown id: no data, no penalty).
static inline float SmVariety(const SmState* s, const SmCfg* c, uint32_t act) {
    if (act == SM_ACT_NONE || act == 0) return 1.f;
    int n = 0; for (int i = 0; i < s->histN; ++i) if (s->hist[i] == act) n++;
    float f = 1.f; for (int i = 0; i < n; ++i) f *= (float)c->repeatPct / 100.f;
    const float fl = (float)c->repeatFloorPct / 100.f;
    return f < fl ? fl : f;
}
// #126821 startup multiplier: startupF = 60 fps frames from the action start to its first hit window (< 0 = unknown -> 1).
static inline float SmStartupMult(const SmCfg* c, float startupF) {
    if (!(startupF >= 0.f) || c->startupPct <= 0) return 1.f;
    float k = (startupF - (float)c->startupMinF) / (float)(c->startupMaxF - c->startupMinF);
    k = k < 0.f ? 0.f : k > 1.f ? 1.f : k;
    return 1.f + k * (float)c->startupPct / 100.f;
}
// Slow move (human 2026-11-26): landMs = game ms from the start of the use to its first landed hit (< 0 = unknown / not tracked -> 1).
// >= slowMs: slowPct / 100 (x2); else 1. slowMs 0 = off.
// human 2026-11-26: the slow-move rule (pause and x2) only applies with a boss within slowCm (distCm < 0 = unknown: no).
static inline int SmSlowNear(const SmCfg* c, float distCm) { return distCm >= 0.f && (c->slowCm <= 0 || distCm <= (float)c->slowCm); }
// human 2026-11-26 curve: + slowStepPct % (100 = +1x) per second past slowMs, up to slowTopPct % (400 = x4):
// 0.5 s x2, 1 s x2.5, 1.5 s+ x3 (cap SlowMoveTopPct 300).
static inline float SmSlowMult(const SmCfg* c, double landMs) {
    if (c->slowMs <= 0 || !(landMs >= (double)c->slowMs)) return 1.f;
    float m = (float)c->slowPct / 100.f + (float)c->slowStepPct / 100.f * (float)((landMs - (double)c->slowMs) / 1000.0);
    const float top = (float)c->slowTopPct / 100.f;
    if (m > top) m = top;
    if (m < (float)c->slowPct / 100.f) m = (float)c->slowPct / 100.f;
    return m;
}
// A new use's hit multiplier: the higher of the startup ramp and the slow-move factor (a move never earns less than with the ramp alone).
static inline float SmHitMult(const SmCfg* c, float startupF, double landMs) {
    const float a = SmStartupMult(c, startupF), b = SmSlowMult(c, landMs);
    return a > b ? a : b;
}
// One hit landed. act = the player's action id at the hit, run = a key of that action run (a new run of the same id = a new use).
// startupF: that run's startup (frames, < 0 unknown); counter: 1 = the run had i-frames inside an enemy hit window (bonus once per use).
// summon = 1: a summoned guardian spirit hit (SmSummonHits does its own cap; no loop tracking, so its hits between the player's do not
// split or repeat the player's use).
// pct: % of the hit's value (100 = a hit that took HP, blockPct = a guarded hit). landMs: the use's time to land (SmSlowMult; < 0 = none).
static inline float SmOnHitUseL(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, double landMs, int counter, int summon, int pct) {
    float f, bonus = 0.f;
    if (!summon) {  // loop penalty / multi-hit cap, per player use (own run key)
        SmLoopUse(s, c, act, run);
        if (s->lpPen == SM_LP_FULL || (c->multiHitCap > 0 && s->lpHits >= c->multiHitCap)) {  // scores 0, no decay refresh, no combo
            if (s->lpPen != SM_LP_FULL) s->cappedHits++;
            s->hits++; s->lastEvent = s->lastHit = t; return 0.f;
        }
        s->lpHits++;
    }
    const int pct0 = pct;
    if (!summon && s->lpPen == SM_LP_HALF) pct = pct * c->loopHalfPct / 100;  // rank A: a looped use scores loopHalfPct % (still a scored hit / combo)
    if (s->useOn && act == s->useAct && run == s->useRun) f = s->useFactor * (float)c->multiPct / 100.f;
    else {
        s->useMult = SmHitMult(c, startupF, landMs);
        f = SmVariety(s, c, act) * s->useMult;
        if (counter && c->counter > 0.f) { bonus = c->counter; s->counters++; }
        const int newUse = !s->useOn || run != s->useRun;  // a chained segment (same use key, new act) is not a new move
        s->useOn = 1; s->useAct = act; s->useRun = run; s->useFactor = f;
        if (!summon && newUse) SmVarietyMove(s, c, t, act);  // human: move variety (the glue reads varBonuses for the banner)
        if (act != SM_ACT_NONE && act != 0) { s->hist[s->histPos] = act; s->histPos = (s->histPos + 1) % SM_HIST; if (s->histN < SM_HIST) s->histN++; }
    }
    const float p = (c->hit * f + bonus) * (float)pct / 100.f;
    if (pct != pct0) s->loopHalfLost += (c->hit * f + bonus) * (float)(pct0 - pct) / 100.f;
    const int cat = summon ? SM_PC_GS : pct0 != 100 ? SM_PC_BLOCK : SM_PC_HIT;
    const float gain_ = SmAdd(s, c, p, cat); s->hits++; s->lastEvent = s->lastHit = t; if (p > 0.f) s->lastScore = t;
    if (cat == SM_PC_HIT && p > 0.f) {  // book the startup / slow-move extra and the counter bonus to their own sources
        const float m = s->useMult > 1.f ? s->useMult : 1.f, base = c->hit * f * (float)pct / 100.f;
        const float su = base * (m - 1.f) / m, cb = bonus * (float)pct / 100.f;
        s->earned[SM_PC_HIT] -= su + cb; s->earned[SM_PC_STARTUP] += su; s->earned[SM_PC_COUNTER] += cb;
    }
    s->countedHits++;
    return gain_;
}
// Multi-segment moves: one martial art can play as several back-to-back action runs, each a new act id. Switch Glaive Infinite Retribution
// (game log 2026-11-25): 25351 lead-in (3 hits) -> 25352 spin (2..15 hits) -> 25353 finisher (0..3 hits), all skill word 0x42B, each run
// starting on the tick the last one ended. With the run as the use key the multi-hit cap allowed 4 per segment (up to 10 combo per
// use). SmChainStep, once per tick with the player's run, returns the use key to pass as `run` to SmOnHit*: a run that starts directly
// after the last one (no tick between, no idle / unknown act) whose action row is a skill row with the same skill word as the last run's,
// and whose act id is not yet in the chain, keeps the chain's key (same use: one cap, one loop step); anything else starts a new use
// keyed by its own run. A repeat of an act in the chain (A B C A) is a new use, so re-casting the same martial art back to back still
// counts. skill = SmSkillWord's result (1 skill row, 0 not, -1 unreadable this tick): a contiguous run stays in the chain while its row
// is unreadable, decided once on the first readable tick (or as a new use after SM_CHAIN_WAIT ticks unreadable).
#define SM_CHAIN_ACTS 8
#define SM_CHAIN_WAIT 30
#define SM_CHAIN_NOSKILL 0xFFFFFFFFu
typedef struct { uint64_t run, key; uint32_t skw, prevSkw; int n, pending, wait; uint32_t acts[SM_CHAIN_ACTS]; } SmChain;
static inline void SmChainReset(SmChain* ch) {
    ch->run = ch->key = 0; ch->skw = ch->prevSkw = SM_CHAIN_NOSKILL; ch->n = ch->pending = ch->wait = 0;
}
static inline uint64_t SmChainStep(SmChain* ch, uint64_t run, uint32_t act, int skill, uint32_t skw) {
    if (!run || act == SM_ACT_NONE || act == 0) { SmChainReset(ch); return run; }
    if (run != ch->run) {
        const int contig = ch->run != 0 && ch->skw != SM_CHAIN_NOSKILL;
        int seen = 0; for (int i = 0; i < ch->n; ++i) if (ch->acts[i] == act) seen = 1;
        ch->prevSkw = ch->skw; ch->run = run; ch->skw = SM_CHAIN_NOSKILL; ch->wait = 0;
        if (contig && !seen && ch->n < SM_CHAIN_ACTS) { ch->pending = 1; ch->acts[ch->n++] = act; }  // tentatively the same use
        else { ch->pending = 0; ch->key = run; ch->acts[0] = act; ch->n = 1; }
    }
    if (skill >= 0) {
        const uint32_t w = skill > 0 ? skw : SM_CHAIN_NOSKILL;
        if (ch->pending && w != ch->prevSkw) { ch->key = run; ch->acts[0] = act; ch->n = 1; }  // not the same move: a new use
        ch->pending = 0; ch->skw = w;
    } else if (ch->pending && ++ch->wait > SM_CHAIN_WAIT) { ch->pending = 0; ch->key = run; ch->acts[0] = act; ch->n = 1; }
    return ch->key;
}
static inline float SmOnHitUsePct(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, int counter, int summon, int pct) { return SmOnHitUseL(s, c, t, act, run, startupF, -1.0, counter, summon, pct); }
static inline float SmOnHitExL(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, double landMs, int counter) { return SmOnHitUseL(s, c, t, act, run, startupF, landMs, counter, 0, 100); }
static inline float SmOnHitUse(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, int counter, int summon) { return SmOnHitUsePct(s, c, t, act, run, startupF, counter, summon, 100); }
static inline float SmOnHitPct(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, int counter, int pct) { return SmOnHitUsePct(s, c, t, act, run, startupF, counter, 0, pct); }
static inline float SmOnHitEx(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, int counter) { return SmOnHitUsePct(s, c, t, act, run, startupF, counter, 0, 100); }
// A hit the enemy guarded: blockPct % of the same hit (variety, multi-hit, startup and counter rules unchanged). It is a landed hit for the
// Ki pulse gate / combat / style switch (s->hits), and s->blocked. blockPct 0 = nothing happens (the hit is not counted at all).
static inline float SmOnBlockedHitL(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, double landMs, int counter) {
    if (c->blockPct <= 0) return 0.f;
    s->blocked++;
    return SmOnHitUseL(s, c, t, act, run, startupF, landMs, counter, 0, c->blockPct);
}
static inline float SmOnBlockedHit(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run, float startupF, int counter) { return SmOnBlockedHitL(s, c, t, act, run, startupF, -1.0, counter); }
// Slow move (human 2026-11-26), per player use. SmSlowUse once per tick with the use key and the use's start (game ms, the first run's
// t0); SmSlowLand on the tick the use lands its first hit (returns 1 then: w->landMs = time to land); SmSlowHold once per tick: 1 = hold
// the drain this tick (s->drainHold). Held while: the use is an attack move (attack: the glue's signal), has run >= slowMs, has not landed,
// a boss is within slowCm (distCm < 0 = unknown: no hold; slowCm 0 = any distance), and this use has held less than slowMaxMs in all
// (then w->capped = 1, w->capNew = 1 on that tick). A whiff (the use ends with no hit) just ends the hold; nothing is refreshed.
typedef struct { uint64_t key; double t0, landMs, heldMs; int on, landed, capped, capNew; } SmSlow;
static inline void SmSlowReset(SmSlow* w) { w->key = 0; w->t0 = 0.0; w->landMs = -1.0; w->heldMs = 0.0; w->on = w->landed = w->capped = w->capNew = 0; }
static inline int SmSlowUse(SmSlow* w, uint64_t key, double t0) {
    if (w->on && key == w->key) return 0;
    SmSlowReset(w); w->on = key != 0; w->key = key; w->t0 = t0; return 1;
}
static inline int SmSlowLand(SmSlow* w, double now) {
    if (!w->on || w->landed) return 0;
    w->landed = 1; w->landMs = now - w->t0; if (w->landMs < 0.0) w->landMs = 0.0; return 1;
}
static inline int SmSlowHold(SmSlow* w, const SmCfg* c, double now, double dt, int attack, float distCm) {
    w->capNew = 0;
    if (!w->on || w->landed || w->capped || !attack || c->slowMs <= 0 || c->slowMaxMs <= 0) return 0;
    if (!(now - w->t0 >= (double)c->slowPauseMs)) return 0;  // human 2026-11-28: SlowMovePauseMs (0.3 s), the x2 keeps SlowMoveMs
    if (!(distCm >= 0.f) || (c->slowCm > 0 && distCm > (float)c->slowCm)) return 0;
    if (dt > 0) w->heldMs += dt;
    if (w->heldMs >= (double)c->slowMaxMs) { w->capped = 1; w->capNew = 1; }
    return 1;
}
// human 2026-11-28: moves that hold the drain the whole time they play ([StyleMeter] DrainPauseSkills, action-row skill words): the grapple
// (0xBA40: grab 10222 -> throw 5778) and spear Bracing Breeze (0x885C: stance 25400 -> parry 5852 -> follow-up 25403 / 25401, a slow Block
// Counter). Per tick: key = the current use (0 = none), match = its skill word is listed; 1 = hold the drain this tick. At most maxMs per
// use (a held stance cannot freeze the meter; 0 = no cap); a new use starts fresh.
typedef struct { uint64_t key; double heldMs; int capped, capNew; } SmSkillHold;
static inline void SmSkillHoldReset(SmSkillHold* h) { h->key = 0; h->heldMs = 0.0; h->capped = h->capNew = 0; }
static inline int SmSkillHoldStep(SmSkillHold* h, uint64_t key, int match, double dt, int maxMs) {
    h->capNew = 0;
    if (key != h->key) { SmSkillHoldReset(h); h->key = key; }
    if (!key || !match || h->capped) return 0;
    if (dt > 0) h->heldMs += dt;
    if (maxMs > 0 && h->heldMs >= (double)maxMs) { h->capped = 1; h->capNew = 1; }
    return 1;
}
// Attack moves the glue has seen open a hit window (learned per act id; general, no ids written in): a later use of the same act is known
// as an attack from its first frame, before its window opens (a slow heavy attack's wind-up).
#define SM_ATK_IDS 256
typedef struct { uint32_t id[SM_ATK_IDS]; int n, pos; } SmAtkSet;
static inline int SmAtkKnown(const SmAtkSet* a, uint32_t act) {
    if (act == SM_ACT_NONE || act == 0) return 0;
    for (int i = 0; i < a->n; ++i) if (a->id[i] == act) return 1;
    return 0;
}
static inline void SmAtkLearn(SmAtkSet* a, uint32_t act) {
    if (act == SM_ACT_NONE || act == 0 || SmAtkKnown(a, act)) return;
    if (a->n < SM_ATK_IDS) a->id[a->n++] = act; else { a->id[a->pos] = act; a->pos = (a->pos + 1) % SM_ATK_IDS; }
}
// Guarded-hit detection (game glue feeds it from the hit apply 327DEC, which calls HP damage 787268 once and Ki damage 844604 once per hit,
// both with the same hit object). One entry per (hit object, victim): SM_BLK_HP = the hit took HP (raw > 0), SM_BLK_HP0 = the HP damage
// call came with 0, SM_BLK_KI = the hit did Ki damage. An entry is decided one tick after it was first noted (so both calls of one hit are
// in): blocked = Ki damage and no HP damage. A hit that did HP damage is never a blocked hit (no double count). A 0 HP call without Ki
// damage is NOT a guard: live log 2026-11-25, 225 of 229 such 'blocked' hits were the player's own deflect (skill 0x67D2) / burst counter
// (act 0x447) touching the attacker (Ki 0), each also scored as Deflect / Dodge; the real guards (boss in its guard action) had Ki 120-146.
#define SM_BLK_Q 64
enum { SM_BLK_KI = 1, SM_BLK_HP0 = 2, SM_BLK_HP = 4 };
typedef struct { uint64_t hit, vic; float ki; uint8_t fl, age; } SmBlkEv;
typedef struct { SmBlkEv e[SM_BLK_Q]; int n; uint32_t dropped; } SmBlkQ;
static inline void SmBlkNote(SmBlkQ* q, uint64_t hit, uint64_t vic, int fl, float ki) {
    if (!hit || !vic || !fl) return;
    for (int i = 0; i < q->n; ++i) if (q->e[i].hit == hit && q->e[i].vic == vic) { q->e[i].fl |= (uint8_t)fl; if (ki > 0.f) q->e[i].ki += ki; return; }
    if (q->n >= SM_BLK_Q) { q->dropped++; return; }
    SmBlkEv* e = &q->e[q->n++]; e->hit = hit; e->vic = vic; e->fl = (uint8_t)fl; e->ki = ki > 0.f ? ki : 0.f; e->age = 0;
}
// Once per tick: decides the entries noted before this tick, ages the new ones. Returns the number of blocked hits; the first maxOut are
// copied to out (log). Decided entries are removed.
static inline int SmBlkTake(SmBlkQ* q, SmBlkEv* out, int maxOut) {
    int nb = 0, k = 0;
    for (int i = 0; i < q->n; ++i) {
        SmBlkEv e = q->e[i];
        if (!e.age) { e.age = 1; q->e[k++] = e; continue; }
        if (!(e.fl & SM_BLK_HP) && (e.fl & SM_BLK_KI) && e.ki > 0.f) { if (out && nb < maxOut) out[nb] = e; nb++; }
    }
    q->n = k;
    return nb;
}
static inline float SmOnHit(SmState* s, const SmCfg* c, double t, uint32_t act, uint64_t run) { return SmOnHitEx(s, c, t, act, run, -1.f, 0); }
// In combat = a hit landed within combatMs (skills / style switches outside a fight score nothing and do not wake the meter).
static inline int SmInCombat(const SmState* s, const SmCfg* c, double t) { return t - s->lastHit <= (double)c->combatMs; }
// #126850 soul core / #126854 ninjutsu used. kind 0 = ninjutsu, 1 = soul core.
static inline float SmOnSkill(SmState* s, const SmCfg* c, double t, int kind) {
    if (kind) s->souls++; else s->nins++;
    if (!SmInCombat(s, c, t)) return 0.f;
    const float p = kind ? c->soul : c->nin;
    if (p <= 0.f) return 0.f;
    if (kind) { s->soulsScored++; s->lastSoul = t; }
    const float gain_ = SmAdd(s, c, p, kind ? SM_PC_SOUL : SM_PC_NIN); s->lastEvent = s->lastScore = t; return gain_;
}
// #127057 weapon swap attack: the active weapon slot changed (the game's GetActiveWeaponSlot) ...
// Weapon switch (any way of switching: flash / swap attack, the quick-swap button, ...): a landed hit with a different weapon slot than the
// last landed hit, while that hit is recent (switchMs, 3 s: fluid switching, not a switch between fights). Once per switch: the next hit with the same weapon is a normal hit. slot < 0 =
// unknown (nothing scores, nothing is remembered).
static inline float SmWeaponHit(SmState* s, const SmCfg* c, double t, int slot) {
    if (slot < 0) return 0.f;
    const int sw = s->hitSlot >= 0 && slot != s->hitSlot && t - s->hitSlotT <= (double)c->switchMs;
    s->hitSlot = slot; s->hitSlotT = t;
    if (!sw || c->swap <= 0.f) return 0.f;
    s->swapHits++;
    const float gain_ = SmAdd(s, c, c->swap, SM_PC_SWAP); s->lastEvent = s->lastScore = t; return gain_;
}
static inline void SmOnSwap(SmState* s, double t) { s->swaps++; s->lastSwap = t; s->swapPaid = 0; }
// ... and a move that started within swapMs of that change landed a hit: one bonus per slot change (swap spam without hits scores nothing).
static inline float SmSwapHit(SmState* s, const SmCfg* c, double t, double runStart) {
    if (s->swapPaid || c->swap <= 0.f) return 0.f;
    const double d = runStart - s->lastSwap;
    if (d < -(double)c->swapMs || d > (double)c->swapMs) return 0.f;
    s->swapPaid = 1; s->swapHits++;
    const float gain_ = SmAdd(s, c, c->swap, SM_PC_SWAP); s->lastEvent = s->lastScore = t; return gain_;
}
// #126843 Samurai <-> Ninja style switch: scores in combat, once per landed hit since the last scored switch.
// #126913 mid soul core: a switch within combatMs of a scored soul core use also scores, once per such use (the form itself may land no
// hit before the switch, and BR's FormStyleSwitch replays a press made inside the form at its end).
static inline float SmOnStyle(SmState* s, const SmCfg* c, double t) {
    s->styles++;
    if (c->style <= 0.f) return 0.f;
    const int byHit = SmInCombat(s, c, t) && s->hits != s->hitsAtStyle;
    const int bySoul = s->soulsScored != s->soulsAtStyle && t - s->lastSoul <= (double)c->combatMs;
    // #127065: the mode switch has its own attack, so a switch from an idle / empty meter scores too: one per combatMs with no hit between
    const int byIdle = t - s->lastStyleT > (double)c->combatMs;
    if (!byHit && !bySoul && !byIdle) return 0.f;
    s->hitsAtStyle = s->hits; s->soulsAtStyle = s->soulsScored; s->lastStyleT = t;
    const float gain_ = SmAdd(s, c, c->style, SM_PC_STYLE); s->lastEvent = s->lastScore = t; return gain_;
}
// Clean dodge / deflect: still counted when looped (it happened), but a looped one scores 0 and costs loopPts (no decay refresh).
static inline float SmOnDodge(SmState* s, const SmCfg* c, double t) {
    s->dodges++; s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, SM_LOOP_DODGE), c->dodge);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_DODGE); s->lastScore = t; return gain_;
}
// human 2026-12-04 (style_dodge_near.h): Last-Second Dodge! = left the spot just before the attack, no i-frames. Dodge points, its own loop id,
// count and card line (not in dodges).
#define SM_LOOP_LASTSEC 0xFFFFFF06u
static inline float SmOnLastSecDodge(SmState* s, const SmCfg* c, double t) {
    s->lastSecDodges++; s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, SM_LOOP_LASTSEC), c->dodge);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_LASTSEC); s->lastScore = t; return gain_;
}
// human 2026-12-04: Perfect Evade! (the game's Evade move: a Ninja dodge right before the hit). Dodge points, its own repetition sequence
// (like the dodges: "subject to the move repeat penalty"), count and card line. count = 0 when this move was already counted (glue).
#define SM_LOOP_EVADE 0xFFFFFF07u
static inline float SmOnPerfectEvade(SmState* s, const SmCfg* c, double t, int count, uint32_t act, uint64_t run) {
    (void)act; (void)run;
    if (count) s->perfectEvades++;
    s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, SM_LOOP_EVADE), c->dodge);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_EVADE); s->lastScore = t; return gain_;
}
// human 2026-11-28: Jump Dodge! (style_jump.h): a dodge (counted in dodges) with its own loop id and points; 2026-11-29 booked to Jump Dodges (card page 2).
static inline float SmOnJumpDodge(SmState* s, const SmCfg* c, double t, float pts) {
    s->dodges++; s->jumpDodges++; s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, 0xFFFFFF05u), pts);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_JUMP); s->lastScore = t; return gain_;
}
static inline float SmOnDeflect(SmState* s, const SmCfg* c, double t) {
    s->deflects++; s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, SM_LOOP_DEFLECT), c->deflect);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_DEFLECT); s->lastScore = t; return gain_;
}
// Counter by avoiding: dodge points; count = 1 when this move has not been counted as a counter yet (the hit counter may have been first).
// act / run = the skill move (a loop step of that use, shared with its hits: a looped move's avoid scores 0, the penalty is paid once).
// run must be the same use key its hits get (SmChainStep's), else a chained move's avoid and hits are different uses of one act.
static inline float SmOnAvoidCounterUse(SmState* s, const SmCfg* c, double t, int count, uint32_t act, uint64_t run) {
    if (count) s->counterAvoids++;
    s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopUse(s, c, act, run), c->dodge);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_COUNTER); s->lastScore = t; return gain_;
}
// human 2026-11-28: Block Counter! (style_meter_game.h, SmBlkCtrStep): the avoid counter's loop / repeat rules at pts, its own card line.
static inline float SmOnBlockCounter(SmState* s, const SmCfg* c, double t, int count, float pts, uint32_t act, uint64_t run) {
    if (count) s->blockCounters++;
    s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopUse(s, c, act, run), pts);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_BLOCKCTR); s->lastScore = t; return gain_;
}
// human 2026-12-06: a Block Counter! (call before SmOnBlockCounter) gives back the drain since the last gain within the last ms (blocking
// scores nothing, so the meter drained while the player guarded). Never above the meter held at that gain (a rank floor refilled it) and
// not across a hit taken. Unbooks it from 'Meter Drain'. Returns the points given back.
static inline float SmBlkCtrRefund(SmState* s, const SmCfg* c, double t, int ms) {
    if (ms <= 0) return 0.f;
    const int64_t lo = (int64_t)((t - (double)ms) / 100.0), hi = (int64_t)(t / 100.0);
    float sum = 0.f;
    for (int i = 0; i < SM_DRB_N; ++i) if (s->drBi[i] >= lo && s->drBi[i] <= hi) sum += s->drB[i];
    const float room = s->drPeak - SmHeld(s, c), r = sum < room ? sum : room;
    if (!(r > 0.f)) return 0.f;
    SmRaise(s, c, r);
    s->lost[SM_PL_DRAIN] -= r; if (s->lost[SM_PL_DRAIN] < 0.f) s->lost[SM_PL_DRAIN] = 0.f;
    s->bcRefunded += r; SmDrClear(s);
    return r;
}
static inline float SmOnAvoidCounter(SmState* s, const SmCfg* c, double t, int count) {
    if (count) s->counterAvoids++;
    s->lastEvent = t;
    const float p = SmLoopScale(s, c, SmLoopEvent(s, c, SM_LOOP_COUNTER), c->dodge);
    if (!(p > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_COUNTER); s->lastScore = t; return gain_;
}
// #127065 / #127075 ninjutsu gate: n gauge drops this tick -> 1 if it is a new throw. One per throw (drops within SM_NIN_GAP_MS of the
// last one are the same throw, e.g. two +20 10 ms apart, act 34000 -> 34052), and only in Ninja mode (style 1; -1 = unknown is allowed).
static inline int SmNinGate(double* lastT, double t, int n, int style) {
    if (n <= 0 || style == 0) return 0;
    const int fresh = t - *lastT >= SM_NIN_GAP_MS;
    *lastT = t;  // a chain of drops keeps extending the same throw
    return fresh;
}
// #127213 guardian spirit skill gate (same idea as SmNinGate: a gauge spend, no act ids). Fed once per tick with the player move key `run`
// and the Spirit Force gauge `cur` (< 0 = unreadable). On a new move the value of the tick before it is the base; a drop of >= SM_GS_DROP
// below the base within winMs of the move start marks the move as a guardian spirit skill, once per move. A refill (cur above the base)
// raises the base, so it never counts. Returns 1 on the tick the move is marked.
typedef struct { uint64_t run; double t0; float prev, base; int on, gs, paid; } SmGsMove;
static inline void SmGsReset(SmGsMove* g) { g->run = 0; g->t0 = -1e18; g->prev = g->base = -1.f; g->on = g->gs = g->paid = 0; }
static inline int SmGsStep(SmGsMove* g, double t, uint64_t run, float cur, int winMs) {
    if (!g->on || run != g->run) { g->on = 1; g->run = run; g->t0 = t; g->base = g->prev; g->gs = g->paid = 0; }
    int mark = 0;
    if (cur < 0.f) g->base = -1.f;  // unreadable inside the move: no base, no mark this move
    else if (g->base >= 0.f) {
        if (cur > g->base) g->base = cur;
        else if (!g->gs && g->base - cur >= SM_GS_DROP && t - g->t0 <= (double)winMs) { g->gs = 1; mark = 1; }
    }
    g->prev = cur;
    return mark;
}
// ... and the marked move scored points (movePts = its own points so far): the bonus once per move.
static inline float SmGsPay(SmState* s, const SmCfg* c, SmGsMove* g, double t, float movePts) {
    if (!g->gs || g->paid || !(movePts > 0.f) || c->gs <= 0.f) return 0.f;
    g->paid = 1; s->gsHits++;
    const float gain_ = SmAdd(s, c, c->gs, SM_PC_GS); s->lastEvent = s->lastScore = t; return gain_;
}
// human: summoned guardian spirit (the attack that sends the spirit out, R2 + Triangle on PlayStation). Its hits come from the spirit's
// own actor (same team as the player), so they are not the player's hits. A guardian spirit gauge spend opens a window of gsSummonMs;
// each hit by a same-team actor inside it scores like a hit of the summon move (one use: variety, multi-hit, keeps the meter from
// draining) and the guardian spirit bonus once per summon, unless that move already paid it with the player's own hits.
typedef struct { double t0; uint64_t run; uint32_t act; int paid; int hitsN; } SmSummon;  // hitsN: hits so far (multi-hit cap)
static inline void SmSummonReset(SmSummon* m) { m->t0 = -1e18; m->run = 0; m->act = 0; m->paid = 1; m->hitsN = 0; }
static inline void SmSummonOpen(SmSummon* m, double t, uint64_t run, uint32_t act) { m->t0 = t; m->run = run; m->act = act; m->paid = 0; m->hitsN = 0; }
static inline int SmSummonLive(const SmSummon* m, const SmCfg* c, double t) { return c->gsSummonMs > 0 && t - m->t0 >= 0.0 && t - m->t0 <= (double)c->gsSummonMs; }
static inline float SmSummonHits(SmState* s, const SmCfg* c, SmSummon* m, double t, int n, float* bonus) {
    float p = 0.f; *bonus = 0.f;
    if (n <= 0 || !SmSummonLive(m, c, t)) return 0.f;
    for (int i = 0; i < n && i < 64; ++i) {
        if (c->multiHitCap > 0 && m->hitsN >= c->multiHitCap) { s->hits++; s->cappedHits++; s->lastEvent = s->lastHit = t; continue; }  // over the cap
        m->hitsN++; p += SmOnHitUse(s, c, t, m->act, m->run, -1.f, 0, 1);
    }
    if (!m->paid && c->gs > 0.f) { m->paid = 1; s->gsHits++; *bonus = SmAdd(s, c, c->gs, SM_PC_GS); s->lastEvent = s->lastScore = t; }
    return p;
}
// #127295 martial art, from the game's own action data (no act ids, no input): the current action's 336-byte file row
// R = [[ctrl+0xE8]+0x20] has a skill word at dword R+0xDC. The game's state test 0x2E9948 cond 0x2F (-> hit +0x13C bit 6,
// Collision::Damage::Hit::IsAttackAttackSkill) is true when that dword's bit 31 is clear and its low u16 is not 0xBA71.
// MartialArtPts unset (< 0) = NinjutsuPts.
static inline int SmSkillRow(uint32_t w) { return !(w >> 31) && (w & 0xFFFFu) != SM_SKILL_NONE_ID; }
static inline float SmMaPtsResolve(int ini, float nin) { return ini < 0 ? nin : (float)ini; }
// Per move: `skill` = 1 the move's row is a skill row, 0 not, -1 unreadable; `other` = this move is already another skill bonus
// (guardian spirit gauge drop / ninjutsu gauge spend: those rows carry the skill word too). Returns 1 on the tick the move is marked.
typedef struct { uint64_t run; int on, ma, other, paid; } SmMaMove;
static inline void SmMaReset(SmMaMove* m) { m->run = 0; m->on = m->ma = m->other = m->paid = 0; }
static inline int SmMaStep(SmMaMove* m, uint64_t run, int skill, int other) {
    if (!m->on || run != m->run) { m->on = 1; m->run = run; m->ma = m->other = m->paid = 0; }
    if (other) m->other = 1;
    if (skill > 0 && !m->ma) { m->ma = 1; return 1; }
    return 0;
}
// ... paid once per move on its first scored points (movePts = the move's own points so far), never on a guardian spirit / ninjutsu move.
static inline float SmMaPay(SmState* s, const SmCfg* c, SmMaMove* m, double t, float movePts) {
    if (!m->ma || m->other || m->paid || !(movePts > 0.f) || c->ma <= 0.f) return 0.f;
    m->paid = 1; s->maHits++;
    const float gain_ = SmAdd(s, c, c->ma, SM_PC_MA); s->lastEvent = s->lastScore = t; return gain_;
}
// human: Burst Break. A boss's red attack (the game's GreatAttack / unblockable flag, u16 row +0x04 bit 0x2000 of its current action row) is
// interrupted by the player's hit (or the summoned guardian spirit's) during its wind-up. One SmBurst per boss slot, stepped once per tick
// with that slot's current action run:
//   valid  the slot has a boss with a readable action run (0 = gone / replaced: forgotten, no award)
//   key    run key (start frame << 32 | act), act = its action id
//   row    the current run's row has GreatAttack: 1 yes, 0 no, -1 unread this tick (sticky: one read of 1 marks the run)
//   next   the row's next-action id (u16 +0xE0; SM_ACT_NONE / 0xFFFF / 0 = none): the wind-up flowing into that action is not a break
//   great  the frame probe saw an unblockable collider created in this run (run.great): the attack came out, too late to break it
//   hit    0 none, 1 a hit landed on this boss this tick, 2 the same by a skill move / guardian spirit (pts = its points, for the pop-up),
//          3 the same by the player's burst counter (BurstCounterAct): it beats the red attack while it is out, so it counts even with great
// A hit counts while the run is a burst run and !great (a burst-counter hit: any time in the burst run). When the run ends (key changes) the hits of that same tick still belong to the old
// run (the hit is what ended it). Award when the old run was a burst run, got a counted hit, never created its unblockable collider, ended
// within burstMs of its last counted hit, and the new action is not its continuation (the new row is a burst row too, or it is the old row's
// next action); a burst-counter hit waives the collider rule. Each candidate (burst run with a counted hit) that ends returns SM_BB_MISS or
// SM_BB_AWARD with *o filled for the log.
// Burst counter vs dodge: the counter has i-frames inside the boss's hit window, so the dodge detector sees a clean avoid a few ticks after the
// counter hit (live: hit, then "dodge +45", then the action change). SmBurstAvoid decides that avoid is the Burst Break's own (no Dodge!).
enum { SM_BB_NONE = 0, SM_BB_AWARD = 1, SM_BB_MISS = 2 };
enum { SM_BB_HIT = 1, SM_BB_HIT_SKILL = 2, SM_BB_HIT_CTR = 3 };
typedef struct { uint64_t key; uint32_t act, next; int on, burst, great, hit, hits, ctr, held; double hitT; float hitPts; } SmBurst;
typedef struct { uint32_t act, newAct, next; int great, cont, hitKind, hits, late, noSkill, ctr, held; double ago; float hitPts; } SmBurstEnd;
static inline void SmBurstReset(SmBurst* b) { b->key = 0; b->act = b->next = SM_ACT_NONE; b->on = b->burst = b->great = b->hit = b->hits = b->ctr = b->held = 0; b->hitT = -1e18; b->hitPts = 0.f; }
static inline void SmBurstHit(SmBurst* b, int hit, float pts, double t) {
    if (!hit || !b->burst || (b->great && hit < SM_BB_HIT_CTR)) return;
    if (hit > b->hit) b->hit = hit;
    if (hit == SM_BB_HIT_CTR) b->ctr++;
    b->hits++; b->hitT = t; b->hitPts = pts;
}
static inline int SmBurstNextOk(uint32_t n) { return n != SM_ACT_NONE && n != 0xFFFFu && n != 0; }
static inline int SmBurstStep(SmBurst* b, const SmCfg* c, double t, int valid, uint64_t key, uint32_t act, int row, uint32_t next, int great, int hit, float pts, SmBurstEnd* o) {
    int r = SM_BB_NONE;
    if (!valid) { SmBurstReset(b); return r; }
    if (b->on && key != b->key) {  // the old run ended this tick: this tick's hits are its own
        SmBurstHit(b, hit, pts, t); hit = 0;
        if (b->burst && b->hit) {
            o->act = b->act; o->newAct = act; o->next = b->next; o->great = b->great; o->hitKind = b->hit; o->hits = b->hits; o->ago = t - b->hitT; o->hitPts = b->hitPts;
            o->ctr = b->ctr; o->held = b->held;
            o->cont = row > 0 || (SmBurstNextOk(b->next) && (act & 0xFFFFu) == (b->next & 0xFFFFu));
            o->late = o->ago > (double)c->burstMs; o->noSkill = c->burstSkill && b->hit < 2;
            r = (!o->great || o->ctr) && !o->cont && !o->late && !o->noSkill ? SM_BB_AWARD : SM_BB_MISS;
        }
        b->on = 0;
    }
    if (!b->on) { SmBurstReset(b); b->on = 1; b->key = key; b->act = act; }
    if (row > 0) b->burst = 1;
    if (SmBurstNextOk(next) && !SmBurstNextOk(b->next)) b->next = next;
    if (great) b->great = 1;  // a collider and a hit in one tick: the attack is out, the hit is too late
    SmBurstHit(b, hit, pts, t);
    return r;
}
// The hit kind of a player hit on a boss: the burst counter action, else a skill move (2) or a plain hit (1).
static inline int SmBurstHitKind(const SmCfg* c, uint32_t act, int skill) { return c->burstCtrAct && act == c->burstCtrAct ? SM_BB_HIT_CTR : skill ? SM_BB_HIT_SKILL : SM_BB_HIT; }
// An avoid (SM_AV_*) seen this tick, after this tick's SmBurstStep: 1 = it is the burst counter's own avoid, not scored now. Held (b->held =
// avoid) while the live burst run has a burst-counter hit: SmBurstStep then returns it in o->held, and the glue pays it after all when that
// run ends with SM_BB_MISS (no Burst Break: the avoid was real). Also 1 within SM_BURST_AVOID_MS after a burst-counter award (ctrAwardT).
static inline int SmBurstAvoid(SmBurst* b, double ctrAwardT, double t, int avoid) {
    if (!avoid) return 0;
    if (b && b->on && b->burst && b->ctr && !b->held) { b->held = avoid; return 1; }
    return t >= ctrAwardT && t - ctrAwardT <= (double)SM_BURST_AVOID_MS;
}
static inline float SmOnBurst(SmState* s, const SmCfg* c, double t) {
    s->bursts++;
    if (c->burst <= 0.f) return 0.f;
    const float gain_ = SmAdd(s, c, c->burst, SM_PC_BURST); s->lastEvent = s->lastScore = t; return gain_;
}
// #127075 Ki pulse with the perfect flag: perfect adds kiPerfect on top when the pulse scores at all.
static inline float SmOnKiEx(SmState* s, const SmCfg* c, double t, int perfect) {
    s->kis++;
    if (c->kiHitMs > 0 && !(t - s->lastHit <= (double)c->kiHitMs)) return 0.f;
    float p = c->ki;
    if (perfect && c->kiPerfect > 0.f) { p += c->kiPerfect; s->kiPerfects++; }
    const float gain_ = SmAdd(s, c, p, SM_PC_KI); s->lastEvent = s->lastScore = t; return gain_;
}
// human 2026-11-26: the player grappled a Ki-broken boss (the boss's finisher state starts inside its Ki break: training.c KiBreakTick). Flat
// grapplePts, no loop scaling. Returns the points added.
// human 2026-11-28: a Ki pulse purified a Yokai Realm pool. Flat purifyPts through SmAdd (every multiplier applies), no Ki-hit gate (the
// pools are often cleared before the first hit). Returns the points added.
static inline float SmOnPurify(SmState* s, const SmCfg* c, double t) {
    s->purifies++;
    if (!(c->purifyPts > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, c->purifyPts, SM_PC_PURIFY); s->lastEvent = s->lastScore = t; return gain_;
}
// human 2026-11-28 (Demon of Pride test, 19 pulses, 7 cleared): purifying a pool runs one game check (frame_meter_game.h KIFLAG hook
// 2362ED7, pulse object +0x13C bit 0x2000) on the pool's parts ~1 tick after the R1 pulse; a pulse with nothing to purify never runs it.
// Per tick: ki = the player's Ki pulse this tick, flag = the check ran this tick. Returns 1 = pay one purify (once per pulse), -1 = the
// check ran with no pulse within winMs (logged, not paid), 0 = nothing.
typedef struct { double tKi, tFlag; int kiPaid; } SmPurify;
static inline void SmPurifyReset(SmPurify* p) { p->tKi = p->tFlag = -1e18; p->kiPaid = 1; }
static inline int SmPurifyStep(SmPurify* p, double t, int ki, int flag, int winMs) {
    if (ki) { p->tKi = t; p->kiPaid = 0; }
    if (flag) p->tFlag = t;
    if (p->tFlag > -1e17 && !p->kiPaid && p->tKi > -1e17 && (p->tFlag - p->tKi <= winMs && p->tKi - p->tFlag <= winMs)) { p->kiPaid = 1; p->tFlag = -1e18; return 1; }
    if (p->tFlag > -1e17 && t - p->tFlag > winMs) { const int stray = !(p->kiPaid && p->tKi > -1e17 && p->tFlag - p->tKi <= winMs); p->tFlag = -1e18; return stray ? -1 : 0; }
    return 0;
}
static inline float SmOnGrapple(SmState* s, const SmCfg* c, double t) {
    s->grapples++;
    if (!(c->grapplePts > 0.f)) return 0.f;
    const float gain_ = SmAdd(s, c, c->grapplePts, SM_PC_GRAPPLE); s->lastEvent = s->lastScore = t; return gain_;
}
// human 2026-11-26: a finished Flux chain (len 1 = Flux 1, 2+ = Flux 2): fluxPts (+ flux2Pts), only within kiHitMs of a landed hit (like the
// Ki pulse: no points on air). Returns the points added.
static inline float SmOnFlux(SmState* s, const SmCfg* c, double t, int len) {
    if (len <= 0) return 0.f;
    const float p = c->fluxPts + (len >= 2 ? c->flux2Pts : 0.f);
    if (!(p > 0.f) || (c->kiHitMs > 0 && !(t - s->lastHit <= (double)c->kiHitMs))) return 0.f;
    const float gain_ = SmAdd(s, c, p, SM_PC_FLUX); s->lastEvent = s->lastScore = t; return gain_;
}
static inline float SmOnKi(SmState* s, const SmCfg* c, double t) {
    s->kis++;
    if (c->kiHitMs > 0 && !(t - s->lastHit <= (double)c->kiHitMs)) return 0.f;  // pulse after a whiff: no points, no decay reset
    const float gain_ = SmAdd(s, c, c->ki, SM_PC_KI); s->lastEvent = s->lastScore = t; return gain_;
}
static inline void SmOnDamaged(SmState* s, const SmCfg* c, double t) {
    s->damaged++; s->lastEvent = t; s->combo = 0;  // getting hit breaks the combo
    SmDrClear(s); s->drPeak = 0.f;  // human 2026-12-06: a hit taken ends the stretch a Block Counter! could give back
    if (s->dodge.inWin) s->dodge.hit = 1;
    if (s->lastDamaged >= 0 && t - s->lastDamaged < (double)c->damageGraceMs) {  // same combo: no second drop
        if (s->dmgFull) { if (s->active && s->pts > 0.f) s->lost[SM_PL_DAMAGE] += s->pts; s->pts = 0.f; }
        return;
    }
    s->lastDamaged = t;
    s->useOn = 0; s->useAct = SM_ACT_NONE;
    s->dmgFull = c->damagePct >= 100 || s->rank >= c->damageFullRank;  // human 2026-11-28: A..SSS full drop, D..B DamagePenaltyPct
    if (!s->dmgFull) {  // human 2026-11-26: a share of the full drop (this rank's points + the rank below's bar), drained like decay
        const float full = s->pts + (s->rank > 0 ? c->rankPts[s->rank - 1] : 0.f);
        SmSub(s, c, full * (float)c->damagePct / 100.f, SM_PL_DAMAGE);
        if (s->rank == 0 && !(s->pts > 0.f)) { s->pts = 0.f; s->active = s->keepD ? 1 : 0; }  // an empty D goes idle (as the full drop does), but not in a boss fight
        return;
    }
    const float held = SmHeld(s, c);
    if (s->rank > 0) s->rank--;
    s->pts = 0.f; s->active = s->rank > 0 || s->keepD;
    s->lost[SM_PL_DAMAGE] += held - SmHeld(s, c);  // booked like the half drop (page 2 'Hits taken')
}
// human: combo. n landed hits this tick (the player's and the summoned spirit's). A gap over comboMs starts a new combo; every comboStep-th
// hit of one combo pays a milestone bonus (comboBase, +comboInc each later milestone, capped at comboMax). Returns the bonus paid;
// *mile = the combo count of the last milestone reached this tick (0 = none).
static inline float SmComboMilestone(const SmCfg* c, uint32_t combo) {
    if (c->comboStep <= 0 || combo == 0 || combo % (uint32_t)c->comboStep) return 0.f;
    const int k = (int)(combo / (uint32_t)c->comboStep) - 1; const int b = c->comboBase + k * c->comboInc;
    return (float)(b > c->comboMax ? c->comboMax : b);
}
static inline float SmComboHits(SmState* s, const SmCfg* c, double t, int n, uint32_t* mile) {
    float bonus = 0.f; *mile = 0;
    for (int i = 0; i < n && i < 64; ++i) {
        if (s->combo && t - s->comboT > (double)c->comboMs) s->combo = 0;
        s->combo++; s->comboT = t;
        if (s->combo > s->comboBest) s->comboBest = s->combo;
        const float b = SmComboMilestone(c, s->combo);
        if (b > 0.f) { bonus += b; *mile = s->combo; s->comboBonuses++; }
    }
    if (bonus > 0.f) { bonus = SmAdd(s, c, bonus, SM_PC_COMBO); s->lastEvent = s->lastScore = t; }
    return bonus;
}
// the combo ended (gap over comboMs): the count drops to 0. Per tick.
static inline void SmComboTick(SmState* s, const SmCfg* c, double t) { if (s->combo && t - s->comboT > (double)c->comboMs) s->combo = 0; }
// Per tick: idle decay. t = game ms now, dt = game ms since the last tick.
static inline void SmTick(SmState* s, const SmCfg* c, double t, double dt) {
    if (!s->active || dt <= 0) return;
    if (s->drainHold) { if (s->lastScore > -1e17) s->lastScore += dt; return; }  // slow-move pause: the decay clock stands still (delay and ramp too)
    double idle = t - s->lastScore - (double)c->decayDelayMs;
    if (idle <= 0) return;
    const double idleAll = idle;  // ms idle past the delay: the ramp grows with it (#126972)
    if (idle > dt) idle = dt;
    float d = c->decayPerS * (1.f + (float)s->rank * (float)c->decayRankPct / 100.f) * (float)(idle / 1000.0);
    if (c->decayRampPct > 0) d *= 1.f + (float)c->decayRampPct / 100.f * (float)(idleAll / 1000.0);
    if (s->rank <= c->decayLowRank) d *= (float)c->decayLowPct / 100.f;
    if (s->rank >= c->decayHighRank) d *= (float)c->decayHighPct / 100.f;  // human 2026-11-26 (1.8.48): A and up drain 30 % faster
    if (s->rank >= 4) d *= (float)c->decayTopPct[s->rank - 4] / 100.f;     // ... and S / SS / SSS 20 / 30 / 40 % faster again
    if (s->drainFar) d *= (float)c->farPct / 100.f;  // human 2026-11-26: the boss is far away (e.g. ran across the arena): slower drain (2026-11-30: 1/3 speed)
    { const float h = SmHeld(s, c); s->lost[SM_PL_DRAIN] += d < h ? d : h; SmDrNote(s, t, d < h ? d : h); }  // human 2026-11-26: points breakdown
    s->pts -= d;
    while (s->pts < 0.f) {
        if (s->rank == 0) { s->pts = 0.f; s->active = s->keepD ? 1 : 0; s->useOn = 0; break; }
        s->rank--; s->pts += c->rankPts[s->rank];
    }
}
// Dodge detector, once per tick: enemyActive = an enemy hit window is open now, ifr = the player has i-frames now, tookHit = the player lost HP
// this tick. 1 on the tick the window closes when i-frames were seen inside it and no damage came in.
// deflectNow / skillNow = the deflect signal / the player's move is a skill, this tick. Returns SM_AV_* on the tick the window closes clean
// (i-frames seen, no damage): a skill move anywhere in the window = counter, else the deflect signal = deflect, else dodge.
// human 2026-11-29 (DoP 00:51:13: deflect 25557 met the boss's swing, then counter art 25332 in the same window paid Counter!): a deflect
// with i-frames before any skill move in the window did the avoiding: deflect, even when a skill move follows.
// human 2026-11-29 ("25332 has no counter frames"; it paid Counter! 50 times on i-frames from the dodge / deflect / guard step before it):
// a counter needs i-frames DURING the skill move (the same tick); a skill move without its own i-frames does not make the avoid a counter.
// human 2026-12-01 (Demon of Pride blue projectile, live log 12:56:53 / 12:57:02): a projectile's hitbox ends on the very frame a deflect meets
// it (deflect move 3 ms old, window closed 1 ms later), so no i-frames are ever seen inside the window. deflectFresh = the deflect move started
// within SM_DEFL_CLOSE_MS of this tick: on the close tick it counts as the deflect that ended the window (Deflect!, unless damage came in).
// A deflect that has been running longer (a late / missed one that was only a guard) still needs i-frames seen inside the window.
#define SM_DEFL_CLOSE_MS 60.0
static inline int SmDodgeStepDf(SmDodge* d, int enemyActive, int ifr, int tookHit, int deflectNow, int skillNow, int deflectFresh) {
    int award = SM_AV_NONE;
    if (enemyActive) {
        if (!d->inWin) { d->inWin = 1; d->sawIfr = 0; d->hit = 0; d->sawDeflect = 0; d->sawSkill = 0; d->deflFirst = 0; d->skillIfr = 0; }
        if (ifr) d->sawIfr = 1;
        if (skillNow) { d->sawSkill = 1; if (ifr) d->skillIfr = 1; }
        if (deflectNow) { d->sawDeflect = 1; if (ifr && !d->skillIfr) d->deflFirst = 1; }
        if (tookHit) d->hit = 1;
    } else if (d->inWin) {
        if (tookHit) d->hit = 1;  // the damage of the last frame of the window lands on the close tick
        if (deflectNow) d->sawDeflect = 1;
        if (skillNow) d->sawSkill = 1;
        d->closeDefl = 0;
        if (deflectNow && deflectFresh && !d->sawIfr && !d->hit) { d->sawIfr = 1; d->sawDeflect = 1; d->deflFirst = 1; d->closeDefl = 1; }  // human 2026-12-01
        award = d->sawIfr && !d->hit ? (d->skillIfr && !d->deflFirst ? SM_AV_COUNTER : d->sawDeflect ? SM_AV_DEFLECT : SM_AV_DODGE) : SM_AV_NONE;
        d->inWin = 0;
    }
    return award;
}
static inline int SmDodgeStepEx(SmDodge* d, int enemyActive, int ifr, int tookHit, int deflectNow, int skillNow) { return SmDodgeStepDf(d, enemyActive, ifr, tookHit, deflectNow, skillNow, 0); }
// human 2026-11-25: a knockdown / get-up has i-frames inside the boss's next hit window (log: acts 10087 / 10084 / 1480, a median 0.6 s
// after the player took damage, 132 false "Dodge!"). A plain dodge (no skill row) closing this soon after the player was hurt is not paid.
#define SM_DODGE_HURT_MS 1500
// human 2026-11-26 (log 07:17, Takeda): a knockdown (act 1476, 3.7 s) then the get-up (1475) paid "Dodge +45" 4 s after the hit. The hurt
// time now follows the hurt chain: the run the player is in when hit (or the one starting within SM_HURT_NEXT_MS after it), and the run right
// after that one (the get-up), refresh lastHurt every tick; the gate then runs SM_DODGE_HURT_MS past the chain's end.
#define SM_HURT_NEXT_MS 150
// human 2026-11-26 Flux (Ki pulse R1 + a stance switch to another stance, pressed together; up to two switches): the game plays it as its own
// action row with skill word SM_FLUX_SKILL (0xCEC4; first switch acts 25298.., second 25339..). A same-stance press plays a plain row
// (no flux). One flux row = Flux 1, two back-to-back = Flux 2. Per tick: run = the player's run key, isFlux = this run's row is a flux row
// (1), not (0), unread yet (-1). Returns the finished chain's length (1, 2, ..) on the tick it ends, else 0.
#define SM_FLUX_SKILL 0xCEC4u
// human 2026-11-26 (1.8.48): the grapple is the game's grapple row: skill word 0xBA40 (grab 10222 on Y near a Ki-broken enemy, then the throw
// 5778 that lands). Takeda 20:20:29: the boss finisher states (35 / B0 / 2C) stayed 0 through a real grapple, so the throw landing on a boss
// is what scores it ([StyleMeter] GrappleSkill).
#define SM_GRAPPLE_SKILL 0xBA40u
typedef struct { uint64_t run; int dec, len; } SmFluxDet;
static inline void SmFluxReset(SmFluxDet* f) { f->run = 0; f->dec = 0; f->len = 0; }
static inline int SmFluxStep(SmFluxDet* f, uint64_t run, int isFlux) {
    int out = 0;
    if (!run) { out = f->len; SmFluxReset(f); return out; }
    if (run != f->run) { f->run = run; f->dec = 0; }
    if (!f->dec && isFlux >= 0) {
        f->dec = 1;
        if (isFlux) f->len++;
        else if (f->len) { out = f->len; f->len = 0; }
    }
    return out;
}
typedef struct { uint64_t run, lastRun; double hitT; int left; } SmHurtChain;  // left = chained runs still to follow (the get-up)
static inline void SmHurtReset(SmHurtChain* h) { h->run = h->lastRun = 0; h->hitT = -1e18; h->left = 0; }
// Per tick: run = the player's run key (0 = none), hurt = the player took damage this tick. Returns 1 while the hurt chain lasts.
static inline int SmHurtStep(SmHurtChain* h, double t, uint64_t run, int hurt) {
    if (hurt) { h->hitT = t; h->run = run; h->left = 1; }
    else if (run != h->lastRun && h->run) {
        if (t - h->hitT <= (double)SM_HURT_NEXT_MS && h->lastRun == h->run) h->run = run;   // the reaction starts just after the hit
        else if (h->lastRun == h->run && h->left > 0) { h->run = run; h->left--; }           // the get-up after the reaction
        else h->run = 0;
    }
    h->lastRun = run;
    return h->run != 0 && run == h->run;
}
static inline int SmDodgeHurtGate(int avoid, double t, double lastHurt) { return avoid == SM_AV_DODGE && t - lastHurt < (double)SM_DODGE_HURT_MS ? SM_AV_NONE : avoid; }
// human 2026-11-28 (Tomoe, spear Bracing Breeze 0x6338 -> parry 0x16DC -> air follow-up 0x633B ~1.5 s later): a block parry has no
// i-frames, so it was never a Counter!, and the slow follow-up let the meter drain. Block Counter!: the player guarded an enemy hit (its Ki
// damage on the player, no HP taken) and a martial art (skill row, not a deflect) starts within ms after it, or a listed parry row starts
// ([StyleMeter] BlockCounterActs, the parry itself). Paid once, at that move's start; its hits score as usual.
// Per tick: run = the player's run key (0 = none), guarded = a guarded hit this tick, skill = this run's skill row (-1 unread, 0 none,
// 1 martial art), listed = the run's action is in BlockCounterActs. Returns SM_BC_* on the tick to pay.
enum { SM_BC_NONE = 0, SM_BC_GUARD = 1, SM_BC_LISTED = 2 };
#define SM_BC_MS 700
#define SM_BC_PTS 54  // human 2026-11-28: a Counter! (DodgePts 45) + 20 %: a block costs Ki and does not stop elemental damage
typedef struct { double guardT; uint64_t guardRun, candRun, lastRun; int cand; } SmBlkCtr;
static inline void SmBlkCtrReset(SmBlkCtr* b) { memset(b, 0, sizeof *b); b->guardT = -1e18; }
static inline int SmBlkCtrStep(SmBlkCtr* b, double t, uint64_t run, int guarded, int skill, int listed, int ms) {
    if (guarded) { b->guardT = t; b->guardRun = run; }
    const int fresh = run && run != b->lastRun;
    b->lastRun = run;
    if (fresh) {
        b->cand = 0;
        if (listed) { b->guardT = -1e18; return SM_BC_LISTED; }
        if (run != b->guardRun && t - b->guardT <= (double)ms) { b->cand = 1; b->candRun = run; }
    }
    if (b->cand && run == b->candRun) {
        if (skill > 0) { b->cand = 0; b->guardT = -1e18; return SM_BC_GUARD; }
        if (skill == 0) b->cand = 0;  // not a martial art (a guard reaction, a step): the guard stays open for the next move
    }
    return SM_BC_NONE;
}
static inline int SmDodgeStep(SmDodge* d, int enemyActive, int ifr, int tookHit) { return SmDodgeStepEx(d, enemyActive, ifr, tookHit, 0, 0) != 0; }
// Visible: something to show, and a boss fight is live or the last event is recent.
static inline int SmVisible(const SmState* s, const SmCfg* c, double t, int fight) {
    return s->active && (fight || t - s->lastEvent < (double)c->combatMs);
}
// #127003 move logger: one record per player move (action run), hit or miss. Pure (formatting only) so the test covers it.
typedef struct {
    uint32_t act; double ms;      // action id, run length (game ms)
    int windows, landed;          // hit windows the move opened (frame probe) / hits that landed on an enemy during it
    float startupF;               // first hit window, 60 fps frames (-1 = no window: a non-attack or a whiff with no collider)
    int style;                    // 0 Samurai, 1 Ninja, -1 unknown (chr +0xA95C)
    uint16_t btn; uint8_t lt, rt; // XInput buttons / triggers held when the move started (stance / weapon swap / guardian are pad combos)
    int soulForm;                 // a soul core form started (BR FormUseTick / seal use) within SM_MOVE_SOUL_MS before the move
    int nin, great, enemy;        // ninjutsu gauge spent during it / GreatAttack collider / an enemy hit window was open at its start
    int slot, swapped;            // #127057 active weapon slot at its start (-1 unknown) / it was a weapon swap attack (scored)
    float sf0, sfMin, sfMax;      // #127213 Spirit Force gauge just before the move / lowest during it / its max (sfMax <= 0 = unread)
    int gs;                       // #127213 marked as a guardian spirit skill (gauge drop at its start)
    int skillRd, ma; uint32_t skill;  // #127295 action-row skill word read / it scored as a martial art / the word (R+0xDC)
    int posOk; float p0[2], b0[2], moved, turn, dist0, dist1;  // human (Displacement!): player / nearest boss at the start (x, z cm), farthest
                                  // from the start, bearing change around the boss, distance to it at the start / at the last tick
} SmMoveRec;
#define SM_MOVE_SOUL_MS 20000
static inline int SmPadStr(char* o, int n, uint16_t b, uint8_t lt, uint8_t rt) {
    static const struct { uint16_t m; const char* s; } k[] = { {0x1000,"A"},{0x2000,"B"},{0x4000,"X"},{0x8000,"Y"},{0x0100,"LB"},{0x0200,"RB"},
        {0x0040,"LS"},{0x0080,"RS"},{0x0001,"Up"},{0x0002,"Down"},{0x0004,"Left"},{0x0008,"Right"},{0x0010,"Start"},{0x0020,"Back"} };
    int w = 0; o[0] = 0;
    for (unsigned i = 0; i < sizeof k / sizeof k[0] && w < n - 1; ++i) if (b & k[i].m) w += snprintf(o + w, n - w, "%s%s", w ? "+" : "", k[i].s);
    if (lt > 64 && w < n - 1) w += snprintf(o + w, n - w, "%sLT", w ? "+" : "");
    if (rt > 64 && w < n - 1) w += snprintf(o + w, n - w, "%sRT", w ? "+" : "");
    if (!w) w = snprintf(o, n, "-");
    return w;
}
static inline int SmMoveFmt(char* o, int n, const SmMoveRec* m) {
    char pad[96], su[24]; SmPadStr(pad, sizeof pad, m->btn, m->lt, m->rt);
    if (m->startupF < 0) snprintf(su, sizeof su, "-"); else snprintf(su, sizeof su, "%.0f f", m->startupF);
    char sf[64]; if (m->sfMax > 0.f) snprintf(sf, sizeof sf, " | spirit %.1f->%.1f/%.1f%s", m->sf0, m->sfMin, m->sfMax, m->gs ? " guardian spirit" : ""); else sf[0] = 0;
    char sk[48]; if (!m->skillRd) sk[0] = 0; else if (SmSkillRow(m->skill)) snprintf(sk, sizeof sk, " | skill 0x%X%s", m->skill, m->ma ? " martial art" : ""); else snprintf(sk, sizeof sk, " | skill -");
    char sl[32]; if (m->slot >= 0) snprintf(sl, sizeof sl, " | slot %d%s", m->slot, m->swapped ? " swap attack" : ""); else sl[0] = 0;
    char ps[80]; if (m->posOk) snprintf(ps, sizeof ps, " | moved %.2f m around boss %.0f deg dist %.2f->%.2f m", m->moved / 100.f, m->turn, m->dist0 / 100.f, m->dist1 / 100.f); else ps[0] = 0;
    return snprintf(o, n, "act 0x%X (%u) %.0f ms %.0f f | %s | windows %d landed %d startup %s | %s | pad %s%s%s%s%s%s%s%s%s",
        m->act, m->act, m->ms, m->ms * 0.06, m->landed > 0 ? "HIT" : m->windows > 0 ? "MISS" : "no attack", m->windows, m->landed,
        su, m->style == 0 ? "Samurai" : m->style == 1 ? "Ninja" : "style ?",
        pad, m->soulForm ? " | soul core form" : "", m->nin ? " | ninjutsu" : "", m->great ? " | great" : "", m->enemy ? " | enemy attacking" : "", sl, sf, sk, ps);
}
#endif
