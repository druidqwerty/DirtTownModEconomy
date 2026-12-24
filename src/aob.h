#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace dtme {

struct ResolvedTargets {
    uintptr_t is_owned = 0;
    uintptr_t is_owned_mod_tail = 0;
    uint8_t   jmp_rel8 = 0;
    uintptr_t find_shop_entry = 0;
    uintptr_t load_shop = 0;
    uintptr_t parse_shop = 0;
    uintptr_t shop_singleton = 0;
    uintptr_t shop_once_guard = 0;
    uintptr_t shop_dtor = 0;
    uintptr_t station_items = 0;
    uintptr_t get_mod_registry = 0;
    uintptr_t find_mod_item = 0;
    uintptr_t get_mod_gen = 0;

    // Optional co-op handshake targets (best-effort after the 13 core targets).
    uintptr_t serialize_hello = 0;
    uintptr_t deserialize_hello = 0;
    uintptr_t check_data_stamp = 0;
    uintptr_t game_operator_new = 0;
    bool coop_targets_resolved = false;
};

// Resolve the 13 core targets (required) and 4 optional co-op handshake targets
// from raw .text section bytes starting at virtual address textVA.
// Every AOB scan requires exactly 1 match; core failures return false with diagnostics,
// while co-op target misses leave coop_targets_resolved = false without failing core resolution.
bool ResolveTargetsFromText(
    const uint8_t* textBytes,
    size_t textSize,
    uintptr_t textVA,
    ResolvedTargets& out,
    std::string* diagOut = nullptr
);

// Inspect PE headers of a mapped image at moduleBase, locate .text, and resolve all targets.
bool ResolveTargetsFromModule(
    uintptr_t moduleBase,
    ResolvedTargets& out,
    std::string* diagOut = nullptr
);

} // namespace dtme
