#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace uss {

// Verified Nioh 3 Steam v3.0.2.0 constants (DLC2_v301/runtime_code)
inline constexpr uint16_t kExpectedGameMajor = 3;
inline constexpr uint16_t kExpectedGameMinor = 0;
inline constexpr uint16_t kExpectedGamePatch = 2;
inline constexpr uint16_t kExpectedGameBuild = 0;

inline constexpr uint32_t kExpectedSite1Rva = 0x005F72BAu;
inline constexpr uint32_t kExpectedSite2Rva = 0x003D99BDu;
inline constexpr uint32_t kSite1AobOffset   = 12u;
inline constexpr uint32_t kSite2AobOffset   = 12u;

// Unique 28-byte AOB signatures in Nioh3.exe v3.0.2.0 .text (count == 1)
// Site 1 (+12 -> 0x005F72BA): ActionFSM::StartOrChainAction post-CheckSec3Rule
inline constexpr std::array<uint8_t, 28> kSite1Aob = {
    0x49, 0x8B, 0xD6, 0x48, 0x8B, 0xCF, 0xFF, 0x90,
    0x28, 0x01, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x84,
    0x86, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x07, 0xBA,
    0x15, 0x01, 0x00, 0x00,
};

// Site 2 (+12 -> 0x003D99BD): ActionFSM::EvaluateTransitions post-CheckSec3Rule
inline constexpr std::array<uint8_t, 28> kSite2Aob = {
    0x48, 0x8B, 0xD7, 0x48, 0x8B, 0xCE, 0xFF, 0x90,
    0x28, 0x01, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x84,
    0x32, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x06, 0xBA,
    0x15, 0x01, 0x00, 0x00,
};

// Verified v3.0.2.0 RVAs
inline constexpr uint32_t kRvaPlayerActionFsmVtable    = 0x03C0FCB8u;
inline constexpr uint32_t kRvaIsSkillEquipped          = 0x0020F3ECu;
inline constexpr uint32_t kRvaCheckSec3Rule            = 0x006FC67Cu;
inline constexpr uint32_t kRvaGetParentActor           = 0x004EE000u;
inline constexpr uint32_t kRvaGetActorSkillComp        = 0x00210FF8u;
inline constexpr uint32_t kRvaWeaponTypeToSkillWepId   = 0x0031ACF8u;
inline constexpr uint32_t kRvaStanceToSkillStanceIdx   = 0x0031ADD4u;
inline constexpr uint32_t kRvaGetEquippedSkillFromBuf  = 0x0031AE68u;
inline constexpr uint32_t kRvaGetSkillData294          = 0x00319E84u;
inline constexpr uint32_t kRvaSkillProfile             = 0x04EB50D0u;
inline constexpr uint32_t kRvaIsSkillLearned           = 0x0031A018u;
inline constexpr uint32_t kRvaResManager               = 0x048EC640u;

struct ModuleSectionInfo {
    uintptr_t module_base = 0;
    uint32_t image_size = 0;
    uint32_t text_rva = 0;
    uint32_t text_size = 0;
    bool valid = false;
};

struct AobScanResult {
    std::vector<uint32_t> match_rvas;

    [[nodiscard]] bool unique() const noexcept { return match_rvas.size() == 1; }
    [[nodiscard]] uint32_t first_rva() const noexcept { return match_rvas.empty() ? 0u : match_rvas[0]; }
};

// Scans `haystack` (whose start corresponds to `base_rva`) for all exact occurrences of `needle`.
// Uses memchr for fast first-byte skipping with zero external dependencies or ISA assumptions.
[[nodiscard]] inline AobScanResult ScanAobInBuffer(
    std::span<const uint8_t> haystack,
    uint32_t base_rva,
    std::span<const uint8_t> needle) {
    AobScanResult result{};
    if (needle.empty() || haystack.size() < needle.size()) {
        return result;
    }

    const uint8_t first = needle[0];
    const std::size_t needle_len = needle.size();
    const std::size_t last_start = haystack.size() - needle_len;
    const uint8_t* const data = haystack.data();

    std::size_t pos = 0;
    while (pos <= last_start) {
        const auto* hit = static_cast<const uint8_t*>(
            std::memchr(data + pos, first, (last_start - pos) + 1u));
        if (!hit) {
            break;
        }
        const std::size_t idx = static_cast<std::size_t>(hit - data);
        if (needle_len == 1u || std::memcmp(hit + 1, needle.data() + 1, needle_len - 1u) == 0) {
            result.match_rvas.push_back(base_rva + static_cast<uint32_t>(idx));
        }
        pos = idx + 1u;
    }
    return result;
}

[[nodiscard]] inline ModuleSectionInfo GetMainModuleTextInfo() noexcept {
    ModuleSectionInfo info{};
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) {
        return info;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0x100000) {
        return info;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return info;
    }

    const uint32_t image_size = nt->OptionalHeader.SizeOfImage;
    const uint16_t num_sections = nt->FileHeader.NumberOfSections;
    if (image_size < 0x2000u || num_sections == 0 || num_sections > 96u) {
        return info;
    }

    const auto* sections = IMAGE_FIRST_SECTION(nt);
    for (uint16_t i = 0; i < num_sections; ++i) {
        if (std::memcmp(sections[i].Name, ".text\0\0\0", 6) == 0) {
            const uint32_t sec_rva = sections[i].VirtualAddress;
            const uint32_t sec_size = sections[i].Misc.VirtualSize;
            if (sec_rva > 0 && sec_rva < image_size && sec_size > 0 && sec_size <= image_size - sec_rva) {
                info.module_base = reinterpret_cast<uintptr_t>(base);
                info.image_size = image_size;
                info.text_rva = sec_rva;
                info.text_size = sec_size;
                info.valid = true;
            }
            break;
        }
    }
    return info;
}

[[nodiscard]] inline bool IsRvaWithinModule(const ModuleSectionInfo& info, uint32_t rva, uint32_t access_bytes = 8u) noexcept {
    return info.valid && rva < info.image_size && access_bytes <= (info.image_size - rva);
}

} // namespace uss
