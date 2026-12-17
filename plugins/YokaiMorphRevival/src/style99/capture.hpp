#pragma once
#include "score_feed.hpp"
#include "reference/frame_run.h"
#include <array>

namespace c1style {
// Value-only part of SmCapture, FmPlayerIfrBits, SmHpEvent and SmFeed.
// AhmxdNYC / Nioh-3-Engine v1.8.96 (MIT). No game reads. These are internal
// borrowed observations, not a plugin API. A default frame has no authority.
struct Threat {
    std::uint32_t action = 0;
    bool valid = false, pulse = false, great = false, grab = false;
    float x_cm = 0, z_cm = 0;
};
struct LiveWindow {
    unsigned slot = 0;
    std::uint32_t action = 0;
    bool used = false;
};
struct DefenseBits {
    static constexpr unsigned eligible = (1u << 9) - 1u;
    unsigned predicates = 0; // the nine eligible predicates in selector order
    bool no_damage = false, hurtbox_off = false;
};
class Stripe {
    unsigned off_ = 0;
public:
    bool Step(const DefenseBits& b) noexcept {
        off_ |= ~b.predicates & DefenseBits::eligible;
        return b.no_damage || b.hurtbox_off || (b.predicates & off_) != 0;
    }
};
struct CaptureRow {
    std::uint64_t run = 0;
    std::uint32_t action = 0, skill_word = 0;
    double age_ms = -1.;
    Stance stance = Stance::Unknown;
    Move move = Move::Unknown; // normalized action row marker, never a button
    Defense defense = Defense::Unknown;
    bool alive = false, idle = false, guarded = false, hurt = false; // reaction, no damage implied
    bool skill = false, guardian_or_ninja = false, deflect = false;
    float x_cm = 0, z_cm = 0;
    DefenseBits immunity{};
    // First frame of a new observed run has all openings so far. Later
    // frames contain only the new openings, timed from this same action.
    std::span<const double> openings_ms{};
    std::uint8_t ki_result = 0; // FSM accepted recovered pulse bits. No input or motion proxy.
};
enum class Side { Unknown, Enemy, Ally };
struct Contact {
    std::uint64_t tick = 0, serial = 0, attacker = 0, victim = 0;
    Side side = Side::Unknown; // other actor relative to the local player
    std::int64_t raw = 0;      // pre-application signal, not HP lost
    HpChange result{};         // independent settlement for this same event, if known
    bool operator==(const Contact&) const = default;
};
struct CaptureInput {
    std::uint64_t tick = 0, owner = 0;
    bool complete = false; // same-tick snapshot, before window pulses are consumed
    CaptureRow player{};
    std::span<const Threat> enemies{};
    std::span<const LiveWindow> windows{};
    std::span<const Contact> contacts{};
    std::uint64_t soul_cast = 0; // direct owned child, same-cast HP decrease verified in Observer
};
struct CaptureStats {
    std::uint32_t open = 0;
    unsigned player = 0, received = 0, ally = 0, zero = 0, unverified = 0;
    unsigned matched = 0, matched_incoming = 0;
    bool iframe = false, valid = false;
    float nearest_cm = -1.f, startup_frames = -1.f;
};
struct Collected {
    CombatSample frame{};
    std::array<HpChange,64> receipts{};
    CaptureStats stats{};
};
class Capture {
    Stripe stripe_{};
    FpRun run_{};
    std::uint64_t active_ = 0, consumed_ = 0;
    double previous_age_ = -1.;

    bool Damage(const CaptureInput& in, Collected& out) noexcept {
        const Contact* prev = nullptr;
        auto& m = out.stats;
        for (const auto& h : in.contacts) {
            if (h.tick != in.tick || !h.serial || !h.attacker || !h.victim ||
                (prev && prev->serial > h.serial)) return false;
            if (prev && prev->serial == h.serial) {
                if (*prev != h) return false;
                continue;
            }
            prev = &h;
            // Do not let a later frame upgrade an unmatched, zero or allied
            // signal to a second, apparently payable hit.
            if (h.serial <= consumed_) continue;
            consumed_ = h.serial;
            const auto& r = h.result;
            if (r.serial && (r.serial != h.serial || r.attacker != h.attacker ||
                             r.victim != h.victim || r.before < 0 || r.after < 0)) return false;
            if (h.attacker == h.victim) continue;
            if (h.raw <= 0) { ++m.zero; continue; }
            const bool gave = h.attacker == in.owner, took = h.victim == in.owner;
            if (gave) ++m.player;
            else if (took) ++m.received;
            else if (h.side == Side::Ally) ++m.ally;
            if (!gave && !took) continue;
            if (h.side != Side::Enemy || !r.serial || !r.settled || !r.versus_enemy ||
                r.before <= r.after || (gave && (!r.use_id || !r.action || r.action == SM_ACT_NONE))) {
                ++m.unverified;
                // Unresolved incoming damage cannot prove a clean evade.
                if (took) out.frame.priority = Defense::Unknown;
                continue;
            }
            out.receipts[m.matched++] = r;
            if (took) ++m.matched_incoming;
        }
        return true;
    }
public:
    // The 17 ms FpRun merging rule affects startup/summary only. It never
    // fabricates an open window in the absence of a pulse or a live collider.
    static std::uint32_t Open(std::span<const Threat> enemies,
                              std::span<const LiveWindow> windows) noexcept {
        if (enemies.size() > 26 || windows.size() > 128) return 0;
        std::uint32_t mask = 0;
        for (std::size_t s = 0; s < enemies.size(); ++s) {
            const auto& a = enemies[s];
            if (a.valid && (a.pulse || a.great || a.grab)) mask |= 1u << s;
        }
        for (const auto& w : windows) {
            if (!w.used || w.slot >= enemies.size()) continue;
            const auto& a = enemies[w.slot];
            if (a.valid && a.action == w.action) mask |= 1u << w.slot;
        }
        return mask;
    }
    void Disarm() noexcept {
        stripe_ = {};
        active_ = 0;
        previous_age_ = -1.;
        // The same actor's serial high-water mark survives interruption.
    }
    bool Read(const CaptureInput& in, std::uint64_t tick, std::uint64_t owner,
              Collected& out) noexcept {
        out = {};
        const auto& p = in.player;
        if (!tick || !owner || in.tick != tick || in.owner != owner || !in.complete ||
            !p.run || (!p.action && !p.idle) || p.action == SM_ACT_NONE || !p.alive ||
            !std::isfinite(p.age_ms) || p.age_ms < 0. || !std::isfinite(p.x_cm) ||
            !std::isfinite(p.z_cm) || p.immunity.predicates > DefenseBits::eligible ||
            in.enemies.size() > 26 || in.windows.size() > 128 || in.contacts.size() > 64 ||
            p.openings_ms.size() > 128) return false;
        for (const auto& w : in.windows)
            if (w.used && w.slot >= in.enemies.size()) return false;
        auto& f = out.frame;
        auto& c = out.stats;
        c.open = Open(in.enemies,in.windows);
        for (const auto& a : in.enemies) {
            if (!a.valid) continue;
            // Preserve SmDispDist's float rounding at the 150/350 cm boundaries.
            const float dx = p.x_cm - a.x_cm, dz = p.z_cm - a.z_cm;
            const float dist = sqrtf(dx * dx + dz * dz);
            if (!std::isfinite(dist)) return false;
            if (c.nearest_cm < 0.f || dist < c.nearest_cm) c.nearest_cm = dist;
        }
        if (active_ != p.run) {
            FpRunStart(&run_,p.action,0.,0);
            active_ = p.run;
            previous_age_ = -1.;
        } else if (run_.act != p.action || p.age_ms < previous_age_) return false;
        for (double t : p.openings_ms) {
            if (!std::isfinite(t) || t < 0. || t < previous_age_ || t > p.age_ms ||
                run_.colliders >= 1000000) return false;
            (void)FpRunHit(&run_,t,0);
            previous_age_ = t;
        }
        previous_age_ = p.age_ms;
        if (run_.hits && run_.hit[0] >= 0.) c.startup_frames = static_cast<float>(FpFrames60(run_.hit[0]));
        c.iframe = stripe_.Step(p.immunity);
        f.tick = tick; f.owner = owner; f.run = p.run; f.action = p.action;
        f.skill_word = p.skill_word; f.stance = p.stance; f.move = p.move;
        f.priority = p.defense; f.complete = true; f.clean_start = p.idle;
        f.alive = p.alive; f.enemy_open = c.open != 0; f.iframe = c.iframe;
        f.guarded = p.guarded; f.hurt = p.hurt; f.skill_row = p.skill;
        f.guardian_or_ninja_skill = p.guardian_or_ninja; f.deflect = p.deflect;
        f.x_cm = p.x_cm; f.z_cm = p.z_cm; f.boss_cm = c.nearest_cm;
        f.startup_frames = c.startup_frames; f.run_age_ms = p.age_ms;
        if (!Damage(in,out)) return false;
        c.valid = true;
        return true;
    }
};
} // namespace c1style
