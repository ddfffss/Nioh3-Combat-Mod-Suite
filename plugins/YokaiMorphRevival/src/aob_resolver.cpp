#include "aob_resolver.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstring>

namespace yokai {

namespace {

// Heuristic rarity score for x64 machine code bytes so memchr skips common bytes like 0x48/0x00/0x8B/0x89.
[[nodiscard]] int ByteSkipPriority(uint8_t b) noexcept {
    switch (b) {
        case 0x00:
        case 0x48:
        case 0xFF:
        case 0x8B:
        case 0x89:
        case 0x24:
        case 0xCC:
        case 0x4C:
        case 0x41:
        case 0x83:
        case 0x0F:
            return 1;
        case 0xE8:
        case 0x74:
        case 0x75:
        case 0x40:
        case 0x85:
        case 0xC3:
        case 0x20:
        case 0x08:
        case 0x10:
            return 2;
        default:
            return 3;
    }
}

[[nodiscard]] std::size_t PickAnchorIndex(
    std::span<const uint8_t> needle,
    std::span<const uint8_t> mask) noexcept {
    std::size_t best_idx = 0;
    int best_score = -1;
    for (std::size_t i = 0; i < needle.size(); ++i) {
        if (!mask.empty() && mask[i] == 0u) {
            continue;
        }
        const int score = ByteSkipPriority(needle[i]);
        if (score > best_score) {
            best_score = score;
            best_idx = i;
            if (score == 3) {
                break;
            }
        }
    }
    return best_idx;
}

} // namespace

AobScanResult ScanAobExact(
    std::span<const uint8_t> haystack,
    uint32_t                 base_rva,
    std::span<const uint8_t> needle) {
    AobScanResult result{};
    if (needle.empty() || haystack.size() < needle.size()) {
        return result;
    }

    const std::size_t needle_len = needle.size();
    const std::size_t anchor_idx = PickAnchorIndex(needle, {});
    const uint8_t anchor_byte = needle[anchor_idx];
    const std::size_t last_start = haystack.size() - needle_len;
    const uint8_t* const data = haystack.data();

    std::size_t start_pos = 0;
    while (start_pos <= last_start) {
        const std::size_t search_offset = start_pos + anchor_idx;
        const std::size_t search_len = (last_start - start_pos) + 1u;
        const auto* hit = static_cast<const uint8_t*>(
            std::memchr(data + search_offset, anchor_byte, search_len));
        if (!hit) {
            break;
        }
        const std::size_t candidate = static_cast<std::size_t>(hit - data) - anchor_idx;
        if (std::memcmp(data + candidate, needle.data(), needle_len) == 0) {
            result.match_rvas.push_back(base_rva + static_cast<uint32_t>(candidate));
        }
        start_pos = candidate + 1u;
    }
    return result;
}

AobScanResult ScanAobMasked(
    std::span<const uint8_t> haystack,
    uint32_t                 base_rva,
    std::span<const uint8_t> needle,
    std::span<const uint8_t> mask) {
    AobScanResult result{};
    if (needle.empty() || needle.size() != mask.size() || haystack.size() < needle.size()) {
        return result;
    }

    // Check if mask is all 0xFF; if so, fast-path exact scan.
    bool has_wildcard = false;
    bool has_non_wildcard = false;
    for (const uint8_t m : mask) {
        if (m == 0u) {
            has_wildcard = true;
        } else {
            has_non_wildcard = true;
        }
    }
    if (!has_non_wildcard) {
        return result;
    }
    if (!has_wildcard) {
        return ScanAobExact(haystack, base_rva, needle);
    }

    const std::size_t needle_len = needle.size();
    const std::size_t anchor_idx = PickAnchorIndex(needle, mask);
    const uint8_t anchor_byte = needle[anchor_idx];
    const std::size_t last_start = haystack.size() - needle_len;
    const uint8_t* const data = haystack.data();

    std::size_t start_pos = 0;
    while (start_pos <= last_start) {
        const std::size_t search_offset = start_pos + anchor_idx;
        const std::size_t search_len = (last_start - start_pos) + 1u;
        const auto* hit = static_cast<const uint8_t*>(
            std::memchr(data + search_offset, anchor_byte, search_len));
        if (!hit) {
            break;
        }
        const std::size_t candidate = static_cast<std::size_t>(hit - data) - anchor_idx;
        bool matched = true;
        for (std::size_t j = 0; j < needle_len; ++j) {
            if (mask[j] != 0u && data[candidate + j] != needle[j]) {
                matched = false;
                break;
            }
        }
        if (matched) {
            result.match_rvas.push_back(base_rva + static_cast<uint32_t>(candidate));
        }
        start_pos = candidate + 1u;
    }
    return result;
}

ModuleSectionInfo GetMainModuleTextInfo() noexcept {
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

bool ResolveAllAobs(
    std::span<const uint8_t> text_span,
    uint32_t                 text_rva,
    uintptr_t                module_base,
    uint32_t                 image_size,
    bool                     verify_masked_uniqueness,
    bool                     check_global_bounds,
    ResolvedAddresses&       out) {
    out = ResolvedAddresses{};
    out.module_base = module_base;
    out.image_size = image_size;
    out.entries.reserve(kRequiredAobCount);

    bool ok_all = true;
    bool ok_opt = true;

    for (std::size_t i = 0; i < kRequiredAobCount; ++i) {
        const auto& spec = kRequiredAobs[i];
        const std::span<const uint8_t> pat_bytes(spec.bytes.data(), spec.length);
        const std::span<const uint8_t> pat_mask(spec.mask.data(), spec.length);

        const auto exact_res = ScanAobExact(text_span, text_rva, pat_bytes);

        AobEntryResolution res{};
        res.id = spec.id;
        res.name = spec.name;
        res.source = spec.source;
        res.expected_rva = spec.expected_rva;
        res.aob_offset = spec.aob_offset;
        res.exact_matches = exact_res.match_rvas.size();
        res.optional = spec.optional;

        if (spec.optional) {
            ++out.optional_total;
        }

        if (exact_res.unique() && exact_res.first_rva() >= spec.aob_offset) {
            res.resolved_rva = exact_res.first_rva() - spec.aob_offset;
        }

        bool masked_ok = true;
        if (verify_masked_uniqueness && spec.masked_unique) {
            const auto masked_res = ScanAobMasked(text_span, text_rva, pat_bytes, pat_mask);
            res.masked_checked = true;
            res.masked_matches = masked_res.match_rvas.size();
            if (!masked_res.unique() ||
                masked_res.first_rva() < spec.aob_offset ||
                (masked_res.first_rva() - spec.aob_offset) != spec.expected_rva) {
                masked_ok = false;
            }
        }

        res.ok = exact_res.unique() &&
                 (res.resolved_rva == spec.expected_rva) &&
                 masked_ok;

        if (res.ok) {
            out.rvas[i] = res.resolved_rva;
            out.addrs[i] = module_base + static_cast<uintptr_t>(res.resolved_rva);
            ++out.resolved_count;
            if (spec.optional) {
                ++out.optional_resolved;
            } else {
                ++out.mandatory_resolved;
            }
        } else {
            if (spec.optional) {
                ok_opt = false;
            } else {
                ok_all = false;
            }
        }
        out.entries.push_back(res);
    }

    // Verify RIP-relative global anchors & EnemyIter_Next call anchor dynamically
    auto verify_rip_anchor_ex = [&](AobId anchor_id, uint32_t expected_global_rva, uint32_t disp_off, uint32_t insn_len) -> bool {
        const uint32_t anchor_rva = out.Rva(anchor_id);
        if (anchor_rva == 0u || anchor_rva < text_rva) {
            return false;
        }
        const std::size_t off = static_cast<std::size_t>(anchor_rva - text_rva);
        if (off + insn_len > text_span.size()) {
            return false;
        }
        int32_t disp = 0;
        std::memcpy(&disp, text_span.data() + off + disp_off, sizeof(disp));
        const int64_t target = static_cast<int64_t>(anchor_rva) + static_cast<int64_t>(insn_len) + static_cast<int64_t>(disp);
        return target == static_cast<int64_t>(expected_global_rva);
    };
    auto verify_rip_anchor = [&](AobId anchor_id, uint32_t expected_global_rva) -> bool {
        return verify_rip_anchor_ex(anchor_id, expected_global_rva, 3u, 7u);
    };

    if (ok_all) {
        if (!verify_rip_anchor(AobId::anchor_g_inventoryManager, kRvaInventoryManager) ||
            !verify_rip_anchor(AobId::anchor_g_ResManager, kRvaResManager) ||
            !verify_rip_anchor(AobId::anchor_g_UIManager, kRvaUIManager) ||
            !verify_rip_anchor(AobId::anchor_g_InputMgr, kRvaInputManager) ||
            !verify_rip_anchor(AobId::anchor_g_actorRoot, kRvaActorRoot) ||
            !verify_rip_anchor(AobId::anchor_g_SaveData, kRvaSaveData) ||
            !verify_rip_anchor(AobId::anchor_g_StatsMgr, kRvaStatsMgr)) {
            ok_all = false;
        }

        // Resolve EnemyIter_Next (0x0054AE88) from verified call site at EnemyIter_Next_CallSite + 18 (E8 rel32)
        const uint32_t callsite_rva = out.Rva(AobId::EnemyIter_Next_CallSite);
        if (callsite_rva >= text_rva) {
            const std::size_t call_off = static_cast<std::size_t>(callsite_rva - text_rva) + 18u;
            if (call_off + 5u <= text_span.size() && text_span[call_off] == 0xE8u) {
                int32_t rel = 0;
                std::memcpy(&rel, text_span.data() + call_off + 1u, sizeof(rel));
                const int64_t callee = static_cast<int64_t>(callsite_rva + 18u + 5u) + static_cast<int64_t>(rel);
                if (callee == static_cast<int64_t>(kRvaEnemyIterNext)) {
                    out.rva_enemy_iter_next = static_cast<uint32_t>(callee);
                    out.addr_enemy_iter_next = module_base + static_cast<uintptr_t>(out.rva_enemy_iter_next);
                } else {
                    ok_all = false;
                }
            } else {
                ok_all = false;
            }
        } else {
            ok_all = false;
        }
    }

    // Verify optional v4.0 RIP global anchors (graceful fallback if unavailable)
    const bool v4_mouse_ok = verify_rip_anchor(AobId::anchor_g_MouseMgr, kRvaMouseManager);
    const bool v4_hit_ok   = verify_rip_anchor(AobId::anchor_g_HitMgr, kRvaHitManager);
    const bool v4_coll_ok  = verify_rip_anchor_ex(AobId::anchor_g_CollisionWorld, kRvaCollisionWorld, 3u, 8u);
    const bool v4_eff_ok   = verify_rip_anchor(AobId::anchor_g_EffectManager, kRvaEffectManager);
    if (!v4_mouse_ok || !v4_hit_ok || !v4_coll_ok || !v4_eff_ok) {
        ok_opt = false;
    }

    // Wave 7: Decode optional EffectMgr_Stop (0x003ED520) from verified callsite EffectMgr_StopCallsite_2C8C36 + 22 (E8 rel32)
    bool v7_eff_stop_ok = false;
    const uint32_t stop_site_rva = out.Rva(AobId::EffectMgr_StopCallsite_2C8C36);
    if (stop_site_rva >= text_rva) {
        const std::size_t call_off = static_cast<std::size_t>(stop_site_rva - text_rva) + 22u;
        if (call_off + 5u <= text_span.size() && text_span[call_off] == 0xE8u) {
            int32_t rel = 0;
            std::memcpy(&rel, text_span.data() + call_off + 1u, sizeof(rel));
            const int64_t callee = static_cast<int64_t>(stop_site_rva + 27u) + static_cast<int64_t>(rel);
            if (callee == static_cast<int64_t>(kRvaEffectMgrStop)) {
                out.rva_effect_mgr_stop = static_cast<uint32_t>(callee);
                out.addr_effect_mgr_stop = module_base + static_cast<uintptr_t>(out.rva_effect_mgr_stop);
                v7_eff_stop_ok = true;
            }
        }
    }
    if (!v7_eff_stop_ok) {
        ok_opt = false;
    }

    // Wave 8: Decode optional EffectMgr_SpawnInternal (0x004CE90C) from verified callsite EffectMgr_SpawnOnChar_2C6CE0 + 0x4A (E8 rel32)
    bool v8_eff_spawn_int_ok = false;
    const uint32_t spawn_char_rva = out.Rva(AobId::EffectMgr_SpawnOnChar_2C6CE0);
    if (spawn_char_rva >= text_rva) {
        const std::size_t call_off = static_cast<std::size_t>(spawn_char_rva - text_rva) + 0x4Au;
        if (call_off + 5u <= text_span.size() && text_span[call_off] == 0xE8u) {
            int32_t rel = 0;
            std::memcpy(&rel, text_span.data() + call_off + 1u, sizeof(rel));
            const int64_t callee = static_cast<int64_t>(spawn_char_rva + 0x4Au + 5u) + static_cast<int64_t>(rel);
            if (callee == static_cast<int64_t>(kRvaEffectMgrSpawnInternal)) {
                out.rva_effect_mgr_spawn_internal = static_cast<uint32_t>(callee);
                out.addr_effect_mgr_spawn_internal = module_base + static_cast<uintptr_t>(out.rva_effect_mgr_spawn_internal);
                v8_eff_spawn_int_ok = true;
            }
        }
    }
    if (!v8_eff_spawn_int_ok) {
        ok_opt = false;
    }

    if (check_global_bounds) {
        const uint32_t required_globals[] = {
            kRvaInputManager,
            kRvaResManager,
            kRvaPhysicsWorld,
            kRvaStageMgr,
            kRvaSaveController,
            kRvaUIManager,
            kRvaActorRoot,
            kRvaInventoryManager,
            kRvaSaveData,
            kRvaStatsMgr,
            kRvaHitAcceptRejectEpilogue,
        };
        for (const uint32_t rva : required_globals) {
            if (image_size == 0u || rva >= image_size || (image_size - rva) < 8u) {
                ok_all = false;
            }
        }
    }

    auto bound_ok = [&](uint32_t rva) noexcept -> bool {
        return !check_global_bounds || (image_size != 0u && rva < image_size && (image_size - rva) >= 8u);
    };

    out.addr_g_input_manager            = module_base + kRvaInputManager;
    out.addr_g_mouse_manager            = (v4_mouse_ok && bound_ok(kRvaMouseManager)) ? (module_base + kRvaMouseManager) : 0u;
    out.addr_g_res_manager              = module_base + kRvaResManager;
    out.addr_g_effect_manager           = (v4_eff_ok && bound_ok(kRvaEffectManager)) ? (module_base + kRvaEffectManager) : 0u;
    out.addr_g_physics_world            = module_base + kRvaPhysicsWorld;
    out.addr_g_stage_mgr                = module_base + kRvaStageMgr;
    out.addr_g_collision_world          = (v4_coll_ok && bound_ok(kRvaCollisionWorld)) ? (module_base + kRvaCollisionWorld) : 0u;
    out.addr_g_save_controller          = module_base + kRvaSaveController;
    out.addr_g_ui_manager               = module_base + kRvaUIManager;
    out.addr_g_hit_manager              = (v4_hit_ok && bound_ok(kRvaHitManager)) ? (module_base + kRvaHitManager) : 0u;
    out.addr_g_actor_root               = module_base + kRvaActorRoot;
    out.addr_g_inventory_manager        = module_base + kRvaInventoryManager;
    out.addr_g_save_data                = module_base + kRvaSaveData;
    out.addr_g_stats_mgr                = module_base + kRvaStatsMgr;
    out.addr_hit_accept_reject_epilogue = module_base + kRvaHitAcceptRejectEpilogue;
    out.all_ok                          = ok_all;
    out.all_optional_ok                 = ok_opt;
    return ok_all;
}

} // namespace yokai
