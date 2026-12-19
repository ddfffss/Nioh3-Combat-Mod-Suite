#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <windows.h>

namespace perfopt {

// Multi-vtable COM slot hooker.
// Patches only the function pointer in the COM object's vtable (never modifies
// function prologue bytes), so it is 100% orthogonal to SafetyHookInline hooks
// installed by YokaiMorphRevival.dll, sl.interposer.dll, or Steam overlay.
template <typename FnPtr, size_t MaxVtables = 8>
struct VtableSlotHook {
    struct Entry {
        std::atomic<uintptr_t> vtbl{0};
        std::atomic<uintptr_t> orig{0};
    };

    Entry entries[MaxVtables]{};
    std::atomic<size_t> count{0};
    SRWLOCK lock = SRWLOCK_INIT;

    bool install(void* com_obj, size_t slot, FnPtr detour) noexcept {
        if (!com_obj || !detour) return false;
        void** vtbl = *reinterpret_cast<void***>(com_obj);
        if (!vtbl) return false;

        AcquireSRWLockExclusive(&lock);
        const uintptr_t vtbl_key = reinterpret_cast<uintptr_t>(vtbl);
        const size_t n = count.load(std::memory_order_relaxed);
        for (size_t i = 0; i < n; ++i) {
            if (entries[i].vtbl.load(std::memory_order_relaxed) == vtbl_key) {
                ReleaseSRWLockExclusive(&lock);
                return true; // Already hooked this vtable
            }
        }
        if (n >= MaxVtables) {
            ReleaseSRWLockExclusive(&lock);
            return false;
        }

        void* current = vtbl[slot];
        if (current == reinterpret_cast<void*>(detour)) {
            ReleaseSRWLockExclusive(&lock);
            return true;
        }

        DWORD old_prot = 0;
        if (!VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &old_prot)) {
            ReleaseSRWLockExclusive(&lock);
            return false;
        }

        // Publish original BEFORE swapping vtable slot so concurrent callers
        // on other threads always resolve a valid original function pointer.
        entries[n].orig.store(reinterpret_cast<uintptr_t>(current), std::memory_order_release);
        entries[n].vtbl.store(vtbl_key, std::memory_order_release);
        count.store(n + 1, std::memory_order_release);

        InterlockedExchangePointer(&vtbl[slot], reinterpret_cast<void*>(detour));

        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), old_prot, &dummy);
        ReleaseSRWLockExclusive(&lock);
        return true;
    }

    FnPtr resolve_original(void* com_obj) const noexcept {
        if (!com_obj) return nullptr;
        const uintptr_t vtbl_key = reinterpret_cast<uintptr_t>(*reinterpret_cast<void***>(com_obj));
        if (entries[0].vtbl.load(std::memory_order_relaxed) == vtbl_key) [[likely]] {
            return reinterpret_cast<FnPtr>(entries[0].orig.load(std::memory_order_relaxed));
        }
        const size_t n = count.load(std::memory_order_acquire);
        for (size_t i = 0; i < n; ++i) {
            if (entries[i].vtbl.load(std::memory_order_acquire) == vtbl_key) {
                return reinterpret_cast<FnPtr>(entries[i].orig.load(std::memory_order_acquire));
            }
        }
        // Fallback to first recorded original if a derived wrapper delegates cleanly.
        if (n > 0) {
            return reinterpret_cast<FnPtr>(entries[0].orig.load(std::memory_order_acquire));
        }
        return nullptr;
    }
};

// Patch an imported function in a loaded PE module's Import Address Table (IAT).
// Matches dll_name case-insensitively (or nullptr to match any DLL) and exact func_name.
inline bool patch_iat(HMODULE mod, const char* dll_name, const char* func_name,
                      void* detour, void** out_orig) noexcept {
    if (!mod || !func_name || !detour) return false;
    const auto base = reinterpret_cast<uintptr_t>(mod);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return false;

    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        const char* cur_dll = reinterpret_cast<const char*>(base + desc->Name);
        if (dll_name && _stricmp(cur_dll, dll_name) != 0) continue;

        const uintptr_t ilt_rva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        auto* ilt = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + ilt_rva);
        auto* iat = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->FirstThunk);

        for (; ilt->u1.AddressOfData != 0; ++ilt, ++iat) {
            if (IMAGE_SNAP_BY_ORDINAL64(ilt->u1.Ordinal)) continue;
            const auto* imp = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + ilt->u1.AddressOfData);
            if (std::strcmp(imp->Name, func_name) != 0) continue;

            void** slot = reinterpret_cast<void**>(&iat->u1.Function);
            void* prev = *slot;
            if (prev == detour) {
                if (out_orig && !*out_orig) *out_orig = prev;
                return true;
            }
            DWORD old_prot = 0;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_prot)) return false;
            if (out_orig) *out_orig = prev;
            InterlockedExchangePointer(slot, detour);
            DWORD dummy = 0;
            VirtualProtect(slot, sizeof(void*), old_prot, &dummy);
            return true;
        }
    }
    return false;
}

} // namespace perfopt
