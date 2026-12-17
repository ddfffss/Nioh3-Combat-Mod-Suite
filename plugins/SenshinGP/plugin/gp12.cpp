// Nioh 3 3.0.1.0. Read an already settled guard on the player's two actions.
// All game calls are on the normal main update, after the hit queue returns.
#include "PluginAPI.h"
#include "safetyhook.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <utility>
#include "guard9.hpp"
#include "native_guard.hpp"
#include "pins.hpp"

namespace gp12 {
using guard9::Event;
using guard9::Settlement;
using Ptr = std::uintptr_t;

struct Interface {
    void* (__fastcall *player)(uint32_t);
    void* (__fastcall *init)(void*);
    uint32_t* (__fastcall *spawn)(void*, uint32_t*, uint32_t, const void*, void*, void*);
    void (__fastcall *stop)(void*, uint32_t);
    void** manager;
    native_guard::Dispatch timed_sound;
};
Interface api{};
SafetyHookMid settle_hook, update_hook;
HMODULE self{};
HANDLE file = INVALID_HANDLE_VALUE;

void open_log() noexcept {
    if (!self) return;
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    auto* sep = std::wcsrchr(path, L'\\');
    if (!sep) return;
    constexpr wchar_t name[] = L"SenshinGP.log";
    if (static_cast<size_t>(sep + 1 - path) + _countof(name) > MAX_PATH) return;
    std::memcpy(sep+1, name, sizeof(name));
    file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}
void log(const char* line) noexcept {
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written{};
    WriteFile(file, line, static_cast<DWORD>(std::strlen(line)), &written, nullptr);
}
void close_log() noexcept {
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
}

template<class T> T field(Ptr addr, size_t offset) noexcept {
    T value;
    std::memcpy(&value, reinterpret_cast<const void*>(addr + offset), sizeof(T));
    return value;
}

bool action(Ptr player, Settlement& s) noexcept {
    if (!player) return false;
    const auto logic = field<Ptr>(player, 0x3B0);
    if (!logic) return false;
    const auto fsm = field<Ptr>(logic, 0x08);
    if (!fsm) return false;
    const auto active = field<Ptr>(fsm, 0xE8);
    if (!active) return false;
    const auto sec = field<Ptr>(active, 0x20);
    if (!sec) return false;
    s.guarding = field<uint8_t>(fsm, 0xEAE);
    s.owner = field<uint32_t>(sec, 0xDC);
    s.action = field<uint16_t>(sec, 0x0C);
    s.motion = field<uint32_t>(sec, 0x20);
    return true;
}

bool read_guard(Ptr result, Settlement& s) noexcept {
    __try {
        if (!result) return false;
        s.outcome = field<int32_t>(result, 0x1E0);
        s.kind = field<int32_t>(result, 0x1E4);
        s.reaction = field<int32_t>(result, 0x1FC);
        if (s.outcome != 2 || s.kind != 1 || (s.reaction != 13 && s.reaction != 14)) return false;
        s.defender = field<Ptr>(result, 0x1C8);
        if (!s.defender) return false;
        s.local_player = reinterpret_cast<Ptr>(api.player(0));
        if (s.defender != s.local_player) return false;
        s.attacker = field<Ptr>(result, 0x198);
        const auto attack = field<Ptr>(result, 0x190);
        if (!attack) return false;
        s.defender_tag = field<uint8_t>(s.defender, 0);
        s.attack_flags = field<uint32_t>(attack, 0);
        s.variant = field<uint8_t>(result, 0x287) != 0;
        return action(s.defender, s);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Pending { Ptr actor; Event cue; int reaction; };
// One fixed slot per entry of the game's queue. Do not retain HitResult pointers.
Pending pending[0x32]{};
size_t count{};
void on_settle(SafetyHookContext& ctx) noexcept {
    Settlement s{};
    if (count == _countof(pending) || !read_guard(ctx.rdi, s)) return;
    const auto cue = guard9::classify(s);
    if (cue != Event::none) pending[count++] = {s.defender, cue, s.reaction};
}

// 02[764->810] 2601 slot 0 places 10570 relative to the actor, not a blade bone.
// 02[914] 5041/5042 slot 5 uses the same FX at half scale, start 0 / stop 3.
// A single burst with those dimensions, no extra light or moving sword trail.
constexpr uint32_t flash_id = 10570;
constexpr float flash_frames = 3.f;
uint32_t emit(void* manager, Ptr actor) noexcept {
    if (!manager || !actor) return 0;
    __try {
        alignas(16) uint8_t param[0x60]{};
        api.init(param);
        constexpr int32_t bone = -1;
        constexpr float unused_end = 65535.f; // +76 = FFFF at frame 0, param +7 stays off.
        constexpr float local[] = {
            0.f, 115.7238998413086f, 71.48890686035156f, 1.f,
            0.f, 0.f, 0.f, 1.f,
            .5f, .5f, .5f, 1.f
        };
        std::memcpy(param, &bone, sizeof(bone));
        std::memcpy(param + 0x0C, &unused_end, sizeof(unused_end));
        std::memcpy(param + 0x10, local, sizeof(local));
        uint32_t handle = 0;
        api.spawn(manager, &handle, flash_id, param, reinterpret_cast<void*>(actor), nullptr);
        return handle;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

struct Stroke {
    Ptr actor;
    void* manager;
    uint32_t handle;
    float elapsed;
    Event cue;
};
Stroke stroke{};
void end_stroke(void* current) noexcept {
    const auto previous = stroke;
    stroke = {};
    if (previous.handle && previous.manager == current && current) {
        __try { api.stop(current, previous.handle); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

bool same_move(Ptr actor) noexcept {
    __try {
        Settlement s{};
        if (!action(actor,s)) return false;
        // A guarded entry can become the hold phase or the original 13 reaction.
        if (s.action == 0x03F7) return true;
        if (s.owner != 0xF182) return false;
        if (stroke.cue == Event::x1_C) return s.motion == 99686 && s.action == 0x6F87;
        return s.motion == 99681 && (s.action == 0x6F82 || s.action == 0x6F89);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void advance(Ptr actor, void* manager, float frames) noexcept {
    if (!stroke.handle) return;
    const float age = stroke.elapsed + frames;
    if (actor != stroke.actor || manager != stroke.manager || !same_move(actor) ||
        !(age >= 0.f && age < flash_frames)) {
        end_stroke(manager);
    } else {
        stroke.elapsed = age;
    }
}

void feedback(const Pending& p, void* manager, bool& reserved13) noexcept {
    const bool entry = p.cue == Event::enter_D;
    const auto sound = native_guard::submit(p.actor, p.reaction, reserved13, api.timed_sound);
    // A reserved 13 can start 2063 with its own 10580 on frame 0.
    const bool native = sound == native_guard::Result::original;
    const auto handle = native ? 0u : emit(manager,p.actor);
    if (handle) stroke = {p.actor,manager,handle,0.f,p.cue};
    char line[192]{};
    std::snprintf(line, sizeof(line),
        "%llu guard=%s action=%s reaction=%d cue=F1DA88F4 timed=%s fx=%u flash=%08X\r\n",
        static_cast<unsigned long long>(GetTickCount64()),entry ? "D" : "C",entry ? "6F82" : "6F87",
        p.reaction,native_guard::label(sound),native ? 0u : flash_id,handle);
    log(line);
}
#include "read_fx.hpp"
void on_update(SafetyHookContext& ctx) noexcept {
    fx12::tick();
    if (!count && !stroke.handle) return;
    const auto actor = reinterpret_cast<Ptr>(api.player(0));
    void* manager = *api.manager;
    if (!count) {
        advance(actor,manager,ctx.xmm6.f32[0]);
        return;
    }
    const size_t n = count;
    count = 0;
    end_stroke(manager);
    bool reserved13 = false;
    for (size_t i = 0; i < n; ++i) {
        const auto p = pending[i];
        if (p.actor != actor) continue;
        if (i) end_stroke(manager);
        feedback(p,manager,reserved13);
    }
}

bool compatible(const Nioh3PluginInitializeParam* v) noexcept {
    return v && v->loader_api_version == NIOH3_PLUGIN_API_VERSION &&
        v->game_version_major == 3 && v->game_version_minor == 0 &&
        v->game_version_patch == 1 && v->game_version_build == 0;
}
bool attach(SafetyHookMid& slot, Ptr address, safetyhook::MidHookFn callback) {
    auto made = safetyhook::MidHook::create(address, callback);
    if (!made.has_value()) return false;
    slot = std::move(*made);
    return true;
}
bool start(Ptr base) {
    if (!base || !pin::matches(base)) {
        log("D12 unsupported game or changed sites. No callbacks installed.\r\n");
        return false;
    }
    api = {
        reinterpret_cast<decltype(api.player)>(base+pin::player.rva),
        reinterpret_cast<decltype(api.init)>(base+pin::params.rva),
        reinterpret_cast<decltype(api.spawn)>(base+pin::burst.rva),
        reinterpret_cast<decltype(api.stop)>(base+pin::end_fx.rva),
        reinterpret_cast<void**>(base+pin::manager),
        reinterpret_cast<decltype(api.timed_sound)>(base+pin::timed_sound.rva)
    };
    fx12::frame_of = reinterpret_cast<fx12::Frame>(base+pin::anim_frame.rva);
    fx12::instance = reinterpret_cast<fx12::Resolve>(base+pin::resolve.rva);
    if (!attach(update_hook,base+pin::end_hits.rva,on_update) ||
        !attach(settle_hook,base+pin::settle.rva,on_settle)) return false;
    log("D12 ready API1 3.0.1.0 guard=on audio=TMG-F1DA88F4 fx=10570 half 3f trace=F181\r\n");
    return true;
}
} // namespace gp12

extern "C" __declspec(dllexport) bool nioh3_plugin_initialize(const Nioh3PluginInitializeParam* param) {
    using namespace gp12;
    if (!compatible(param)) return false;
    if (settle_hook) return true;
    open_log();
    try {
        if (start(reinterpret_cast<Ptr>(GetModuleHandleW(L"Nioh3.exe")))) return true;
    } catch (...) {}
    settle_hook.reset();
    update_hook.reset();
    log("D12 not active.\r\n");
    close_log();
    return false;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) gp12::self = mod;
    return TRUE;
}
