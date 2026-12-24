#include "aob.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

namespace dtme {
namespace {

constexpr int16_t W = -1; // wildcard byte

void SetDiag(std::string* diagOut, const char* msg) {
    if (diagOut && msg) {
        *diagOut = msg;
    }
}

void SetDiagFmt(std::string* diagOut, const char* fmt, ...) {
    if (!diagOut || !fmt) {
        return;
    }
    char buf[512]{};
    va_list args;
    va_start(args, fmt);
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    *diagOut = buf;
}

bool MatchPatternAt(const uint8_t* buf, size_t offset, const int16_t* pat, size_t patLen) {
    for (size_t i = 0; i < patLen; ++i) {
        const int16_t expected = pat[i];
        if (expected >= 0 && buf[offset + i] != static_cast<uint8_t>(expected)) {
            return false;
        }
    }
    return true;
}

template <size_t N>
bool FindUniqueInRange(
    const uint8_t* buf,
    size_t bufSize,
    size_t rangeStart,
    size_t rangeEnd,
    const int16_t (&pat)[N],
    const char* name,
    size_t& outOffset,
    std::string* diagOut
) {
    if (!buf || rangeStart > rangeEnd || rangeEnd > bufSize) {
        SetDiagFmt(diagOut, "%s: invalid scan range [0x%zx, 0x%zx) for size 0x%zx",
                   name, rangeStart, rangeEnd, bufSize);
        return false;
    }
    if (rangeEnd - rangeStart < N) {
        SetDiagFmt(diagOut, "%s: scan window (0x%zx bytes) smaller than pattern (%zu bytes)",
                   name, rangeEnd - rangeStart, N);
        return false;
    }

    const size_t lastStart = rangeEnd - N;
    size_t matchCount = 0;
    size_t firstOff = 0;
    size_t secondOff = 0;

    if (pat[0] >= 0) {
        const uint8_t leadByte = static_cast<uint8_t>(pat[0]);
        size_t pos = rangeStart;
        while (pos <= lastStart) {
            const size_t avail = (lastStart - pos) + 1;
            const void* hit = std::memchr(buf + pos, leadByte, avail);
            if (!hit) {
                break;
            }
            const size_t idx = static_cast<size_t>(static_cast<const uint8_t*>(hit) - buf);
            if (MatchPatternAt(buf, idx, pat, N)) {
                ++matchCount;
                if (matchCount == 1) {
                    firstOff = idx;
                } else if (matchCount == 2) {
                    secondOff = idx;
                }
            }
            pos = idx + 1;
        }
    } else {
        for (size_t idx = rangeStart; idx <= lastStart; ++idx) {
            if (MatchPatternAt(buf, idx, pat, N)) {
                ++matchCount;
                if (matchCount == 1) {
                    firstOff = idx;
                } else if (matchCount == 2) {
                    secondOff = idx;
                }
            }
        }
    }

    if (matchCount == 0) {
        SetDiagFmt(diagOut, "%s: pattern not found in [0x%zx, 0x%zx)", name, rangeStart, rangeEnd);
        return false;
    }
    if (matchCount > 1) {
        SetDiagFmt(diagOut, "%s: ambiguous pattern (%zu matches; first=+0x%zx, second=+0x%zx)",
                   name, matchCount, firstOff, secondOff);
        return false;
    }

    outOffset = firstOff;
    return true;
}

bool MatchBytes(const uint8_t* buf, size_t bufSize, size_t offset, const uint8_t* expected, size_t len) {
    if (offset > bufSize || len > bufSize - offset) {
        return false;
    }
    return std::memcmp(buf + offset, expected, len) == 0;
}

bool DecodeRipRelative(
    const uint8_t* buf,
    size_t bufSize,
    uintptr_t textVA,
    size_t instrOff,
    size_t dispOffInInstr,
    size_t instrLen,
    uintptr_t& outVA
) {
    if (instrOff > bufSize || instrLen > bufSize - instrOff || dispOffInInstr + 4 > instrLen) {
        return false;
    }
    int32_t disp = 0;
    std::memcpy(&disp, buf + instrOff + dispOffInInstr, sizeof(disp));
    const uintptr_t nextVA = textVA + instrOff + instrLen;
    outVA = nextVA + static_cast<uintptr_t>(static_cast<intptr_t>(disp));
    return true;
}

bool VAInText(uintptr_t va, uintptr_t textVA, size_t textSize, size_t& outOff) {
    if (va < textVA) {
        return false;
    }
    const uintptr_t delta = va - textVA;
    if (delta >= textSize) {
        return false;
    }
    outOff = static_cast<size_t>(delta);
    return true;
}

} // namespace

bool ResolveTargetsFromText(
    const uint8_t* textBytes,
    size_t textSize,
    uintptr_t textVA,
    ResolvedTargets& out,
    std::string* diagOut
) {
    out = ResolvedTargets{};
    if (diagOut) {
        diagOut->clear();
    }
    if (!textBytes || textSize == 0) {
        SetDiag(diagOut, "empty .text buffer");
        return false;
    }

    ResolvedTargets res{};

    // 1. is_owned (0x140d601d0)
    static constexpr int16_t kPatIsOwned[] = {
        0x41, 0x55, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xB9, 0x58,
        0xE0, 0x00, 0x00, 0x48, 0x8B, 0x32
    };
    size_t isOwnedOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize, kPatIsOwned, "is_owned", isOwnedOff, diagOut)) {
        return false;
    }
    res.is_owned = textVA + isOwnedOff;

    // 2. is_owned_mod_tail (0x140d602c5) strictly inside [is_owned + 0x80, is_owned + 0x160]
    static constexpr int16_t kPatIsOwnedModTail[] = {
        0xE8, W, W, W, W,
        0x48, 0x8D, 0x54, 0x24, 0x20,
        0x48, 0x89, 0x74, 0x24, 0x20,
        0x48, 0x89, 0xC1
    };
    const size_t tailWinStart = isOwnedOff + 0x80;
    const size_t tailWinEnd = (std::min)(textSize, isOwnedOff + 0x160);
    size_t tailOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, tailWinStart, tailWinEnd,
                           kPatIsOwnedModTail, "is_owned_mod_tail", tailOff, diagOut)) {
        return false;
    }

    // Verify tail + 28 == `test rax, rax; setne al` (48 85 C0 0F 95 C0)
    // and tail + 34 == epilogue `add rsp, 0x38` (48 83 C4 38).
    static constexpr uint8_t kExpectedTestSetne[6] = { 0x48, 0x85, 0xC0, 0x0F, 0x95, 0xC0 };
    static constexpr uint8_t kExpectedEpilogue[4]  = { 0x48, 0x83, 0xC4, 0x38 };
    if (!MatchBytes(textBytes, textSize, tailOff + 28, kExpectedTestSetne, sizeof(kExpectedTestSetne))) {
        SetDiagFmt(diagOut, "is_owned_mod_tail: missing `test rax,rax; setne al` at tail+28 (0x%llx)",
                   static_cast<unsigned long long>(textVA + tailOff + 28));
        return false;
    }
    if (!MatchBytes(textBytes, textSize, tailOff + 34, kExpectedEpilogue, sizeof(kExpectedEpilogue))) {
        SetDiagFmt(diagOut, "is_owned_mod_tail: missing epilogue `add rsp, 0x38` at tail+34 (0x%llx)",
                   static_cast<unsigned long long>(textVA + tailOff + 34));
        return false;
    }

    const size_t epilogueOff = tailOff + 34;
    const size_t patchEndOff = tailOff + 4;
    if (epilogueOff <= patchEndOff || (epilogueOff - patchEndOff) > 127) {
        SetDiagFmt(diagOut, "is_owned_mod_tail: jmp_rel8 out of range (%zu)", epilogueOff - patchEndOff);
        return false;
    }
    res.is_owned_mod_tail = textVA + tailOff;
    res.jmp_rel8 = static_cast<uint8_t>(epilogueOff - patchEndOff);

    // 3. find_shop_entry (0x1400e5aa0) -> call load_shop at +0x11
    static constexpr int16_t kPatFindShopEntry[] = {
        0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x8B, 0x29,
        0x4C, 0x8B, 0x61, 0x08,
        0xE8, W, W, W, W
    };
    size_t findShopOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatFindShopEntry, "find_shop_entry", findShopOff, diagOut)) {
        return false;
    }
    res.find_shop_entry = textVA + findShopOff;

    if (textBytes[findShopOff + 0x11] != 0xE8) {
        SetDiag(diagOut, "find_shop_entry: expected 0xE8 call opcode at +0x11");
        return false;
    }
    if (!DecodeRipRelative(textBytes, textSize, textVA, findShopOff + 0x11, 1, 5, res.load_shop)) {
        SetDiag(diagOut, "find_shop_entry: failed to decode load_shop rel32");
        return false;
    }

    // 4. Inside load_shop [load_shop, load_shop + 0x240]
    size_t loadShopOff = 0;
    if (!VAInText(res.load_shop, textVA, textSize, loadShopOff) || loadShopOff + 0x240 > textSize) {
        SetDiagFmt(diagOut, "load_shop VA 0x%llx outside .text window",
                   static_cast<unsigned long long>(res.load_shop));
        return false;
    }

    static constexpr uint8_t kExpectedGuardMovzx[3] = { 0x0F, 0xB6, 0x05 };
    static constexpr uint8_t kExpectedLeaRbx[3]     = { 0x48, 0x8D, 0x1D };
    if (!MatchBytes(textBytes, textSize, loadShopOff + 0x06, kExpectedGuardMovzx, sizeof(kExpectedGuardMovzx))) {
        SetDiagFmt(diagOut, "load_shop: missing `movzx eax, byte ptr [rip+disp]` at +0x06 (0x%llx)",
                   static_cast<unsigned long long>(res.load_shop + 0x06));
        return false;
    }
    if (!DecodeRipRelative(textBytes, textSize, textVA, loadShopOff + 0x06, 3, 7, res.shop_once_guard)) {
        SetDiag(diagOut, "load_shop: failed to decode shop_once_guard");
        return false;
    }

    if (!MatchBytes(textBytes, textSize, loadShopOff + 0x0D, kExpectedLeaRbx, sizeof(kExpectedLeaRbx))) {
        SetDiagFmt(diagOut, "load_shop: missing `lea rbx, [rip+disp]` at +0x0D (0x%llx)",
                   static_cast<unsigned long long>(res.load_shop + 0x0D));
        return false;
    }
    if (!DecodeRipRelative(textBytes, textSize, textVA, loadShopOff + 0x0D, 3, 7, res.shop_singleton)) {
        SetDiag(diagOut, "load_shop: failed to decode shop_singleton");
        return false;
    }

    // Anchor inside [load_shop + 0x100, load_shop + 0x220]
    static constexpr int16_t kPatParseAnchor[] = {
        0xE8, W, W, W, W,
        0x84, 0xC0,
        0x75, 0x11,
        0x48, 0x8B, 0x54, 0x24, 0x50,
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8, W, W, W, W,
        0x48, 0x8D, 0x1D, W, W, W, W,
        0x48, 0x89, 0xF2,
        0x48, 0x89, 0xD9,
        0xE8, W, W, W, W
    };
    size_t anchorOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, loadShopOff + 0x100, loadShopOff + 0x220,
                           kPatParseAnchor, "load_shop.parse_anchor", anchorOff, diagOut)) {
        return false;
    }

    // Cross-check shop_singleton at anchor + 0x1A (`48 8D 1D disp32`)
    uintptr_t singletonCheck = 0;
    if (!MatchBytes(textBytes, textSize, anchorOff + 0x1A, kExpectedLeaRbx, sizeof(kExpectedLeaRbx)) ||
        !DecodeRipRelative(textBytes, textSize, textVA, anchorOff + 0x1A, 3, 7, singletonCheck) ||
        singletonCheck != res.shop_singleton) {
        SetDiagFmt(diagOut, "load_shop: shop_singleton cross-check mismatch (0x%llx vs 0x%llx)",
                   static_cast<unsigned long long>(res.shop_singleton),
                   static_cast<unsigned long long>(singletonCheck));
        return false;
    }

    // Decode parse_shop from call rel32 at anchor + 0x27 (`E8 rel32`)
    if (textBytes[anchorOff + 0x27] != 0xE8 ||
        !DecodeRipRelative(textBytes, textSize, textVA, anchorOff + 0x27, 1, 5, res.parse_shop)) {
        SetDiag(diagOut, "load_shop: failed to decode parse_shop");
        return false;
    }
    size_t parseShopOff = 0;
    if (!VAInText(res.parse_shop, textVA, textSize, parseShopOff)) {
        SetDiagFmt(diagOut, "parse_shop VA 0x%llx outside .text",
                   static_cast<unsigned long long>(res.parse_shop));
        return false;
    }

    // Dtor + guard release inside [anchor + 0x2C, load_shop + 0x220]
    static constexpr int16_t kPatDtorAnchor[] = {
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8, W, W, W, W,
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8
    };
    size_t dtorAnchorOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, anchorOff + 0x2C, loadShopOff + 0x220,
                           kPatDtorAnchor, "load_shop.dtor_anchor", dtorAnchorOff, diagOut)) {
        return false;
    }

    if (!DecodeRipRelative(textBytes, textSize, textVA, dtorAnchorOff, 3, 7, res.shop_dtor)) {
        SetDiag(diagOut, "load_shop: failed to decode shop_dtor");
        return false;
    }
    size_t shopDtorOff = 0;
    if (!VAInText(res.shop_dtor, textVA, textSize, shopDtorOff)) {
        SetDiagFmt(diagOut, "shop_dtor VA 0x%llx outside .text",
                   static_cast<unsigned long long>(res.shop_dtor));
        return false;
    }

    uintptr_t guardCheck = 0;
    if (!DecodeRipRelative(textBytes, textSize, textVA, dtorAnchorOff + 0x0C, 3, 7, guardCheck) ||
        guardCheck != res.shop_once_guard) {
        SetDiagFmt(diagOut, "load_shop: shop_once_guard cross-check mismatch (0x%llx vs 0x%llx)",
                   static_cast<unsigned long long>(res.shop_once_guard),
                   static_cast<unsigned long long>(guardCheck));
        return false;
    }

    // 5. station_items (0x140591cf0)
    static constexpr int16_t kPatStationItems[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x68, 0x01, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0x50, 0x01, 0x00, 0x00,
        0x48, 0x89, 0x8C, 0x24, 0xB0, 0x01, 0x00, 0x00
    };
    size_t stationItemsOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatStationItems, "station_items", stationItemsOff, diagOut)) {
        return false;
    }
    res.station_items = textVA + stationItemsOff;

    // 6. get_mod_registry (0x1404a8a50)
    static constexpr int16_t kPatGetModRegistry[] = {
        0x53, 0x48, 0x83, 0xEC, 0x40,
        0xE8, W, W, W, W,
        0x48, 0x83, 0x38, 0x00,
        0x74, 0x10
    };
    size_t getModRegOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatGetModRegistry, "get_mod_registry", getModRegOff, diagOut)) {
        return false;
    }
    res.get_mod_registry = textVA + getModRegOff;

    // 7. find_mod_item (0x140493e50)
    static constexpr int16_t kPatFindModItem[] = {
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x38,
        0x48, 0x6B, 0x79, 0x38, 0x70,
        0x48, 0x8B, 0x71, 0x30,
        0x4C, 0x8B, 0x02
    };
    size_t findModItemOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatFindModItem, "find_mod_item", findModItemOff, diagOut)) {
        return false;
    }
    res.find_mod_item = textVA + findModItemOff;

    // 8. get_mod_gen (0x140494130)
    static constexpr int16_t kPatGetModGen[] = {
        0x48, 0x83, 0xEC, 0x28,
        0xE8, W, W, W, W,
        0x48, 0x8B, 0x40, 0x18,
        0x48, 0x83, 0xC4, 0x28
    };
    size_t getModGenOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatGetModGen, "get_mod_gen", getModGenOff, diagOut)) {
        return false;
    }
    res.get_mod_gen = textVA + getModGenOff;

    // 9. Optional co-op handshake targets (best-effort; core shop stays active if these miss).
    // 9a. serialize_hello (0x1408c3c80)
    static constexpr int16_t kPatSerializeHello[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00,
        0x48, 0x8B, 0x72, 0x08,
        0x48, 0x89, 0xD3,
        0x49, 0x89, 0xCD,
        0x48, 0x89, 0x54, 0x24, 0x58
    };
    // 9b. deserialize_hello (0x1408b2930)
    static constexpr int16_t kPatDeserializeHello[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x50,
        0x48, 0x85, 0xD2,
        0x7E, 0x05,
        0x80, 0x39, 0x01,
        0x74, 0x18
    };
    // 9c. check_data_stamp (0x1408b48b0) + game_operator_new (0x141c974d0) via +0x35/+0x3A
    static constexpr int16_t kPatCheckDataStamp[] = {
        0x48, 0x83, 0xEC, 0x28,
        0x49, 0x89, 0xC9,
        0x4C, 0x39, 0xC2,
        0x75, 0x24,
        0x48, 0x8D, 0x41, 0x10,
        0xC6, 0x41, 0x10, 0x00,
        0x48, 0x89, 0x01,
        0x4C
    };
    static constexpr uint8_t kExpectedOpNewCall[6] = {
        0xB9, 0x27, 0x00, 0x00, 0x00, 0xE8
    };

    size_t serializeHelloOff = 0;
    size_t deserializeHelloOff = 0;
    size_t checkDataStampOff = 0;
    uintptr_t gameOpNewVA = 0;
    size_t gameOpNewOff = 0;

    const bool coopOk =
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatSerializeHello, "serialize_hello", serializeHelloOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatDeserializeHello, "deserialize_hello", deserializeHelloOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatCheckDataStamp, "check_data_stamp", checkDataStampOff, nullptr) &&
        MatchBytes(textBytes, textSize, checkDataStampOff + 0x35,
                   kExpectedOpNewCall, sizeof(kExpectedOpNewCall)) &&
        DecodeRipRelative(textBytes, textSize, textVA, checkDataStampOff + 0x3A, 1, 5, gameOpNewVA) &&
        VAInText(gameOpNewVA, textVA, textSize, gameOpNewOff);

    if (coopOk) {
        res.serialize_hello = textVA + serializeHelloOff;
        res.deserialize_hello = textVA + deserializeHelloOff;
        res.check_data_stamp = textVA + checkDataStampOff;
        res.game_operator_new = gameOpNewVA;
        res.coop_targets_resolved = true;
    } else {
        res.serialize_hello = 0;
        res.deserialize_hello = 0;
        res.check_data_stamp = 0;
        res.game_operator_new = 0;
        res.coop_targets_resolved = false;
    }

    // 10. Optional co-op config sync targets (best-effort; independent of core 13 and v1.0.2 handshake).
    // 10a. handle_net_message (0x140bca8f0): unique 29B body anchor at +0x6D + verified 19B prologue at bodyOff-0x6D
    static constexpr int16_t kPatHandleNetMessageBody[] = {
        0x49, 0x89, 0xCE, 0x48, 0x89, 0xD3, 0x4C, 0x89,
        0xC5, 0x4D, 0x89, 0xCC, 0x48, 0x8D, 0xB4, 0x24,
        0x5F, 0x0A, 0x00, 0x00, 0x48, 0x83, 0xE6, 0xE0,
        0x49, 0x83, 0x79, 0x08, 0x00
    };
    static constexpr uint8_t kExpectedHandleNetMessagePrologue[19] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0x18,
        0x0B, 0x00, 0x00
    };
    constexpr size_t kHandleNetMessageBodyOffset = 0x6D;

    // 10b. serialize_welcome (0x1408bf170)
    static constexpr int16_t kPatSerializeWelcome[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x48,
        0x48, 0x8B, 0x7A, 0x08, 0x48, 0x89, 0xD3, 0x48,
        0x89, 0xCE, 0x48, 0x89, 0x54, 0x24, 0x38, 0x48,
        0x8D, 0x57, 0x01, 0x48, 0x89, 0xD9, 0xE8, W, W, W, W,
        0x48, 0x8B, 0x03, 0x48, 0x89, 0xD9, 0xC6, 0x04,
        0x38, 0x02
    };

    // 10c. net_session_dtor (0x140baad50)
    static constexpr int16_t kPatNetSessionDtor[] = {
        0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57,
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B,
        0x1D, W, W, W, W, 0x48, 0x89, 0xCF, 0x48, 0x85,
        0xDB, 0x74, 0x2D
    };

    // 10d. net_session_leave (0x140b96140)
    static constexpr int16_t kPatNetSessionLeave[] = {
        0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57,
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x70, 0xC5, 0xF8,
        0x11, 0x74, 0x24, 0x40, 0xC5, 0xF8, 0x11, 0x7C,
        0x24, 0x50, 0xC5, 0x78, 0x11, 0x44, 0x24, 0x60,
        0xC4, 0x41, 0x39, 0xEF, 0xC0
    };

    // 10e. net_peer_drop (0x140bc3de0)
    static constexpr int16_t kPatNetPeerDrop[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0xC8, 0x00, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0xA0, 0x00, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xBC, 0x24, 0xB0, 0x00, 0x00, 0x00,
        0x48, 0x8D, 0x3D, W, W, W, W,
        0x48, 0x8B, 0x81, 0x60, 0x14, 0x00, 0x00,
        0x4E, 0x8B, 0x24, 0xC0,
        0x49, 0x89, 0xCD,
        0x49, 0x8B, 0x0C, 0x24
    };

    size_t handleNetMessageBodyOff = 0;
    size_t serializeWelcomeOff = 0;
    size_t netSessionDtorOff = 0;
    size_t netSessionLeaveOff = 0;
    size_t netPeerDropOff = 0;

    const bool coopSyncOk =
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatHandleNetMessageBody, "handle_net_message.body", handleNetMessageBodyOff, nullptr) &&
        handleNetMessageBodyOff >= kHandleNetMessageBodyOffset &&
        MatchBytes(textBytes, textSize, handleNetMessageBodyOff - kHandleNetMessageBodyOffset,
                   kExpectedHandleNetMessagePrologue, sizeof(kExpectedHandleNetMessagePrologue)) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatSerializeWelcome, "serialize_welcome", serializeWelcomeOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatNetSessionDtor, "net_session_dtor", netSessionDtorOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatNetSessionLeave, "net_session_leave", netSessionLeaveOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatNetPeerDrop, "net_peer_drop", netPeerDropOff, nullptr);

    if (coopSyncOk) {
        res.handle_net_message = textVA + (handleNetMessageBodyOff - kHandleNetMessageBodyOffset);
        res.serialize_welcome = textVA + serializeWelcomeOff;
        res.net_session_dtor = textVA + netSessionDtorOff;
        res.net_session_leave = textVA + netSessionLeaveOff;
        res.net_peer_drop = textVA + netPeerDropOff;
        res.coop_sync_targets_resolved = true;
    } else {
        res.handle_net_message = 0;
        res.serialize_welcome = 0;
        res.net_session_dtor = 0;
        res.net_session_leave = 0;
        res.net_peer_drop = 0;
        res.coop_sync_targets_resolved = false;
    }

    out = res;
    return true;
}

bool ResolveTargetsFromModule(
    uintptr_t moduleBase,
    ResolvedTargets& out,
    std::string* diagOut
) {
    out = ResolvedTargets{};
    if (diagOut) {
        diagOut->clear();
    }
    if (moduleBase == 0) {
        SetDiag(diagOut, "moduleBase is null");
        return false;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(moduleBase);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        dos->e_lfanew > 0x10000) {
        SetDiag(diagOut, "invalid DOS header");
        return false;
    }

    const size_t ntOffset = static_cast<size_t>(dos->e_lfanew);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(moduleBase + ntOffset);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        SetDiag(diagOut, "invalid PE64 NT headers");
        return false;
    }

    const size_t sizeOfImage = static_cast<size_t>(nt->OptionalHeader.SizeOfImage);
    if (sizeOfImage < sizeof(IMAGE_NT_HEADERS64) ||
        ntOffset > sizeOfImage - sizeof(IMAGE_NT_HEADERS64) ||
        sizeOfImage > (std::numeric_limits<uintptr_t>::max)() - moduleBase) {
        SetDiag(diagOut, "invalid PE64 SizeOfImage");
        return false;
    }

    const size_t optHdrOff = ntOffset + offsetof(IMAGE_NT_HEADERS64, OptionalHeader);
    const size_t optHdrSize = static_cast<size_t>(nt->FileHeader.SizeOfOptionalHeader);
    if (optHdrSize < sizeof(IMAGE_OPTIONAL_HEADER64) ||
        optHdrOff > sizeOfImage ||
        optHdrSize > sizeOfImage - optHdrOff) {
        SetDiag(diagOut, "PE64 OptionalHeader out of image bounds");
        return false;
    }

    const size_t secTableOff = optHdrOff + optHdrSize;
    const WORD numSections = nt->FileHeader.NumberOfSections;
    const size_t secTableBytes = static_cast<size_t>(numSections) * sizeof(IMAGE_SECTION_HEADER);
    if (secTableOff > sizeOfImage || secTableBytes > sizeOfImage - secTableOff) {
        SetDiag(diagOut, "PE64 section table out of image bounds");
        return false;
    }

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < numSections; ++i) {
        char nameBuf[9]{};
        std::memcpy(nameBuf, sec[i].Name, 8);
        if (std::strcmp(nameBuf, ".text") == 0) {
            const size_t secRva = static_cast<size_t>(sec[i].VirtualAddress);
            const size_t textSize = sec[i].Misc.VirtualSize > 0
                ? static_cast<size_t>(sec[i].Misc.VirtualSize)
                : static_cast<size_t>(sec[i].SizeOfRawData);
            if (secRva > sizeOfImage || textSize > sizeOfImage - secRva) {
                SetDiagFmt(diagOut, ".text section out of image bounds (rva=0x%zx, size=0x%zx, image=0x%zx)",
                           secRva, textSize, sizeOfImage);
                return false;
            }

            const uintptr_t textVA = moduleBase + secRva;
            const auto* textBytes = reinterpret_cast<const uint8_t*>(textVA);
            if (!ResolveTargetsFromText(textBytes, textSize, textVA, out, diagOut)) {
                return false;
            }

            auto inImage = [moduleBase, sizeOfImage](uintptr_t va) -> bool {
                return va >= moduleBase && (va - moduleBase) < sizeOfImage;
            };
            if (!inImage(out.shop_singleton)) {
                const uintptr_t badVa = out.shop_singleton;
                out = ResolvedTargets{};
                SetDiagFmt(diagOut, "shop_singleton VA 0x%llx outside image [0x%llx, 0x%llx)",
                           static_cast<unsigned long long>(badVa),
                           static_cast<unsigned long long>(moduleBase),
                           static_cast<unsigned long long>(moduleBase + sizeOfImage));
                return false;
            }
            if (!inImage(out.shop_once_guard)) {
                const uintptr_t badVa = out.shop_once_guard;
                out = ResolvedTargets{};
                SetDiagFmt(diagOut, "shop_once_guard VA 0x%llx outside image [0x%llx, 0x%llx)",
                           static_cast<unsigned long long>(badVa),
                           static_cast<unsigned long long>(moduleBase),
                           static_cast<unsigned long long>(moduleBase + sizeOfImage));
                return false;
            }
            return true;
        }
    }

    SetDiag(diagOut, ".text section not found in module");
    return false;
}

} // namespace dtme
