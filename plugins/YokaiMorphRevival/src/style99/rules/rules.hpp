#pragma once
#include <algorithm>
#include <cstdint>

namespace living {
using Ms = std::uint64_t;
struct Config { Ms window = 4000, debounce = 120; };
enum class State { Idle, Free, Normal };
enum class Clear { None, Forced, Depleted, Interrupted, Death, Loading, Online, Invalid };
enum class Entry { Standard, HoldCost, EscapeGrab };
enum class Event { None, GrabCounter };
struct Frame {
    Ms combat_ms = 0; // elapsed effective time BEFORE this sample
    Clear clear = Clear::None;
    bool valid = false, offline = false, alive = false, loaded = false;
    // Semantic levels after the game's remapping. Activation and
    // sheathe/dismiss are distinct commands, even while transformed.
    bool playing = false, key = false, full = false, dismiss = false;
    int style_rank = -1; // unknown/disabled
    bool captured = false, can_enter = false, can_escape = false, safe_exit = false;
};
struct Adapter {
    // Synchronous, atomic, no re-entry. EscapeGrab confirms BOTH entry and release.
    virtual bool try_enter(Entry route) = 0;
    virtual bool try_manual_exit() = 0;
    virtual ~Adapter() = default;
};
struct Result {
    Ms free_ms = 0, normal_ms = 0;
    bool entered = false, begin_normal = false, free_exit = false;
    Event event = Event::None;
    Clear cleared = Clear::None;
};
class Rules {
    Config cfg;
    State phase = State::Idle;
    Ms left = 0, lock = 0;
    bool down = false;
public:
    explicit Rules(Config config = {}) : cfg(config) {}
    State state() const { return phase; }
    Ms remaining() const { return left; }

    Result step(const Frame& f, Adapter& port) {
        Result r;
        // A shared physical button can participate in both chords. Require
        // a neutral sample before changing intent or retrying a refused edge.
        const bool activate = f.key && !f.dismiss && !down;
        const bool cancel = f.dismiss && !f.key && !down;
        down = f.key || f.dismiss;
        if (!f.offline || !f.loaded || !f.alive || !f.valid || f.clear != Clear::None) {
            r.cleared = !f.offline ? Clear::Online : !f.loaded ? Clear::Loading :
                        !f.alive ? Clear::Death : !f.valid ? Clear::Invalid : f.clear;
            phase = State::Idle;
            left = lock = 0;
            return r;
        }
        if (!f.playing) return r;
        lock -= std::min(lock, f.combat_ms);
        if (phase == State::Free) {
            r.free_ms = std::min(left, f.combat_ms);
            left -= r.free_ms;
            if (!left) {
                phase = State::Normal;
                r.begin_normal = true;
            }
        }
        if (phase == State::Normal) r.normal_ms = f.combat_ms - r.free_ms;

        if (lock || (phase == State::Free ? !cancel : !activate)) return r;
        lock = cfg.debounce;
        if (phase == State::Free) {
            if (f.safe_exit && !f.captured && port.try_manual_exit()) {
                phase = State::Idle;
                left = 0;
                r.free_exit = true;
            }
        } else if (phase == State::Idle && f.full &&
                   (f.captured ? f.can_escape : f.can_enter)) {

            const bool eligible = !f.captured && f.style_rank == 6 && cfg.window > 0;
            const Entry route = f.captured ? Entry::EscapeGrab : eligible ? Entry::HoldCost : Entry::Standard;
            if (port.try_enter(route)) {
                r.entered = true;
                if (eligible) {
                    phase = State::Free;
                    left = cfg.window;
                    // The next allowed action is a *different* command. Keep
                    // the neutral-edge requirement, not the activation timer.
                    lock = 0;
                } else {
                    phase = State::Normal;
                    r.begin_normal = true;
                    if (route == Entry::EscapeGrab) r.event = Event::GrabCounter;
                }
            }
        }
        return r;
    }
};
} // namespace living
