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

bool ResolveGameOperatorNew(
    const uint8_t* textBytes,
    size_t textSize,
    uintptr_t textVA,
    uintptr_t& outVA
) {
    // Direct unique 53B signature for libstdc++ operator new(size_t) (0x141b24ce0),
    // independent of check_data_stamp so features_targets_resolved stays functional
    // even if co-op handshake AOBs fail.
    static constexpr int16_t kPatGameOperatorNew[] = {
        0x53, 0x48, 0x83, 0xEC, 0x20,
        0xB8, 0x01, 0x00, 0x00, 0x00,
        0x48, 0x85, 0xC9,
        0x48, 0x0F, 0x45, 0xC1,
        0x48, 0x89, 0xC3,
        0x48, 0x89, 0xD9,
        0xE8, W, W, W, W,
        0x48, 0x85, 0xC0,
        0x74, 0x06,
        0x48, 0x83, 0xC4, 0x20, 0x5B, 0xC3,
        0xE8, W, W, W, W,
        0x48, 0x85, 0xC0,
        0x74, 0x04,
        0xFF, 0xD0,
        0xEB, 0xDF
    };
    size_t opNewOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatGameOperatorNew, "game_operator_new", opNewOff, nullptr)) {
        return false;
    }
    outVA = textVA + opNewOff;
    return true;
}

void ClearFeatureTargets(ResolvedTargets& res) {
    res.station_board_draw = 0;
    res.buy_exec = 0;
    res.game_credits = 0;
    res.game_owned_classes = 0;
    res.save_owned = 0;
    res.get_player_dir = 0;
    res.rb_tree_rebalance_for_erase = 0;
    res.std_string_dtor = 0;
    res.game_operator_delete = 0;
    res.show_toast = 0;

    res.imgui_begin = 0;
    res.imgui_end = 0;
    res.imgui_button = 0;
    res.imgui_same_line = 0;
    res.imgui_begin_disabled = 0;
    res.imgui_end_disabled = 0;
    res.imgui_text_colored = 0;
    res.imgui_push_style_color_u32 = 0;
    res.imgui_pop_style_color = 0;
    res.imgui_is_item_hovered = 0;
    res.imgui_set_tooltip = 0;
    res.imgui_push_id_str = 0;
    res.imgui_pop_id = 0;
    res.imgui_set_next_window_pos = 0;
    res.imgui_set_cursor_screen_pos = 0;
    res.imgui_get_item_rect_min = 0;
    res.imgui_get_item_rect_max = 0;
    res.imgui_calc_text_size = 0;
    res.imgui_get_io = 0;

    res.get_machine_class_id = 0;
    res.is_walker = 0;
    res.get_coupled_tool = 0;
    res.local_bring_entry = 0;
    res.host_bring = 0;
    res.local_send_back = 0;
    res.apply_brought_wrapper = 0;
    res.before_remove_unseat = 0;
    res.remove_machine = 0;
    res.queue_brought_broadcast = 0;
    res.leave_seat = 0;
    res.recovery_fee = 0;
    res.record_found = 0;
    res.save_core = 0;
    res.save_sync = 0;
    res.run_world = 0;
    res.world_step = 0;
    res.hud_overlay = 0;

    if (!res.coop_targets_resolved) {
        res.game_operator_new = 0;
    }

    res.features_targets_resolved = false;
}

void ResolveFeatureTargets(
    const uint8_t* textBytes,
    size_t textSize,
    uintptr_t textVA,
    ResolvedTargets& res
) {
    // 11. Optional v1.1.0 feature targets (47 targets; best-effort, independent of core 13, handshake 4, and sync 5).
    // --- Group A: Shop UI, OwnedState & Native Helpers (10) ---
    // 11a. station_board_draw (0x141236110): body anchor +0x52 + verified 16B prologue at bodyOff-0x52
    static constexpr int16_t kPatStationBoardDrawBody[] = {
        0xC5, 0x78, 0x11, 0xAC, 0x24, 0xA0, 0x06, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xB4, 0x24, 0xB0, 0x06, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xBC, 0x24, 0xC0, 0x06, 0x00, 0x00,
        0xBB, 0x06, 0x00, 0x00, 0x00
    };
    static constexpr uint8_t kExpectedStationBoardDrawPrologue[16] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0xD8
    };
    constexpr size_t kStationBoardDrawBodyOffset = 0x52;

    // 11b. buy_exec (0x140cf5c50)
    static constexpr int16_t kPatBuyExec[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0x28,
        0x02, 0x00, 0x00, 0xC5, 0xF8, 0x11, 0xB4, 0x24,
        0x10, 0x02, 0x00, 0x00, 0x48, 0x8B, 0x42, 0x08,
        0x48, 0x8B, 0x3A, 0x4C, 0x8B, 0xB1, 0x18, 0xE0, 0x00, 0x00
    };

    // 11c. game_credits (0x140cf1c80)
    static constexpr int16_t kPatGameCredits[] = {
        0x48, 0x8B, 0x81, 0x18, 0xE0, 0x00, 0x00,
        0x80, 0x78, 0x70, 0x00, 0x74, 0x13,
        0xC5, 0xFB, 0x10, 0x80, 0xA8, 0x00, 0x00, 0x00
    };

    // 11d. game_owned_classes (0x140cf1c60)
    static constexpr int16_t kPatGameOwnedClasses[] = {
        0x48, 0x8B, 0x91, 0x18, 0xE0, 0x00, 0x00,
        0x48, 0x8D, 0x42, 0x78, 0x80, 0x7A, 0x70, 0x00,
        0x48, 0x0F, 0x44, 0xC2
    };

    // 11e. save_owned (0x140ab5680)
    static constexpr int16_t kPatSaveOwned[] = {
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x68, 0x48, 0x89,
        0xCA, 0xC5, 0xF9, 0x10, 0xD1, 0x48, 0x8D, 0x4C,
        0x24, 0x20
    };

    // 11f. get_player_dir (0x1407e9470): decoded from E8 call at save_owned + 0x21 + prologue verification
    static constexpr int16_t kPatGetPlayerDirPrologue[] = {
        0x48, 0x83, 0xEC, 0x38,
        0x0F, 0xB6, 0x05, W, W, W, W,
        0x4C, 0x8D, 0x15, W, W, W, W,
        0x84, 0xC0, 0x74, 0x0A,
        0x4C, 0x89, 0xD0, 0x48, 0x83, 0xC4, 0x38, 0xC3, 0x66, 0x90,
        0x48, 0x8D, 0x0D, W, W, W, W,
        0x4C, 0x89, 0x54, 0x24, 0x28,
        0xE8, W, W, W, W,
        0x4C, 0x8B, 0x54, 0x24, 0x28,
        0x85, 0xC0, 0x74, 0xDC
    };

    // 11g. rb_tree_rebalance_for_erase (0x141b1b4e0)
    static constexpr int16_t kPatRbTreeRebalanceForErase[] = {
        0x53, 0x4C, 0x8B, 0x51, 0x10, 0x4C, 0x8B, 0x49,
        0x18, 0x49, 0x89, 0xCB, 0x49, 0x89, 0xD0, 0x4D,
        0x85, 0xD2
    };

    // 11h. std_string_dtor (0x141af13b0) + 11i. game_operator_delete (0x141b24c60) via E9 jmp at +0x0F
    static constexpr int16_t kPatStdStringDtor[] = {
        0x48, 0x8B, 0x01, 0x48, 0x83, 0xC1, 0x10, 0x48,
        0x39, 0xC8, 0x74, 0x0C, 0x48, 0x89, 0xC1, 0xE9,
        W, W, W, W, 0x0F, 0x1F, 0x40, 0x00, 0xC3, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x57, 0x56,
        0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0xB8, 0xFE,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F
    };
    static constexpr uint8_t kExpectedCallE8[1] = { 0xE8 };
    static constexpr uint8_t kExpectedJmpE9[1]  = { 0xE9 };

    // 11j. show_toast (0x140c5d4c0)
    static constexpr int16_t kPatShowToast[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0xB8,
        0x00, 0x00, 0x00, 0x48, 0x89, 0xCE, 0x48, 0x8B,
        0x0A, 0x48, 0x89, 0xD0
    };

    // --- Group B: ImGui 1.92.9 Internal Functions (19) ---
    // 11k. imgui_begin (0x14173fa10)
    static constexpr int16_t kPatImguiBegin[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0xF8,
        0x01, 0x00, 0x00,
        0x0F, 0x11, 0xB4, 0x24, 0x50, 0x01, 0x00, 0x00,
        0x0F, 0x11, 0xBC, 0x24, 0x60, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0x84, 0x24, 0x70, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0x8C, 0x24, 0x80, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0x94, 0x24, 0x90, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0x9C, 0x24, 0xA0, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0xA4, 0x24, 0xB0, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0xAC, 0x24, 0xC0, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0xB4, 0x24, 0xD0, 0x01, 0x00, 0x00,
        0x44, 0x0F, 0x11, 0xBC, 0x24, 0xE0, 0x01, 0x00, 0x00,
        0x48, 0x8B, 0x35, W, W, W, W
    };

    // 11l. imgui_end (0x14174c330)
    static constexpr int16_t kPatImguiEnd[] = {
        0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x30,
        0x48, 0x8B, 0x1D, W, W, W, W,
        0x48, 0x63, 0xB3, 0xF0, 0x15, 0x00, 0x00
    };

    // 11m. imgui_button (0x1417aa770)
    static constexpr int16_t kPatImguiButton[] = {
        0x41, 0x57, 0x41, 0x56, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00,
        0x48, 0x8B, 0x05, W, W, W, W,
        0x45, 0x31, 0xD2, 0x48, 0x8B, 0x18,
        0x4C, 0x8B, 0x8B, 0x20, 0x16, 0x00, 0x00,
        0x48, 0x89, 0xCE,
        0x41, 0xC6, 0x81, 0x0B, 0x01, 0x00, 0x00, 0x01
    };

    // 11n. imgui_same_line (0x14171dfc0)
    static constexpr int16_t kPatImguiSameLine[] = {
        0x48, 0x8B, 0x15, W, W, W, W,
        0x48, 0x8B, 0x82, 0x20, 0x16, 0x00, 0x00,
        0x80, 0xB8, 0x0E, 0x01, 0x00, 0x00, 0x00,
        0x0F, 0x85, W, W, W, W,
        0x66, 0x0F, 0xEF, 0xD2,
        0xF3, 0x0F, 0x10, 0x98, 0x64, 0x01, 0x00, 0x00
    };

    // 11o. imgui_begin_disabled (0x141717740)
    static constexpr int16_t kPatImguiBeginDisabled[] = {
        0x53, 0x48, 0x83, 0xEC, 0x40,
        0x4C, 0x8B, 0x0D, W, W, W, W,
        0x41, 0x8B, 0x81, 0xC8, 0x1F, 0x00, 0x00
    };

    // 11p. imgui_end_disabled (0x141748cf0)
    static constexpr int16_t kPatImguiEndDisabled[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x0F, 0xB7, 0x90, 0x88, 0x28, 0x00, 0x00,
        0x66, 0x85, 0xD2, 0x7E, 0x55
    };

    // 11q. imgui_text_colored (0x1417a7fd0)
    static constexpr int16_t kPatImguiTextColored[] = {
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x48,
        0x48, 0x89, 0xD3, 0x48, 0x8D, 0x74, 0x24, 0x70,
        0x48, 0x89, 0xCA
    };

    // 11r. imgui_push_style_color_u32 (0x14170bee0)
    static constexpr int16_t kPatImguiPushStyleColorU32[] = {
        0x41, 0x56, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x58,
        0x4C, 0x8B, 0x0D, W, W, W, W,
        0x48, 0x63, 0xD9
    };

    // 11s. imgui_pop_style_color (0x141745de0)
    static constexpr int16_t kPatImguiPopStyleColor[] = {
        0x48, 0x83, 0xEC, 0x38,
        0x4C, 0x8B, 0x05, W, W, W, W,
        0x45, 0x8B, 0x90, 0x10, 0x21, 0x00, 0x00
    };

    // 11t. imgui_is_item_hovered (0x141748620)
    static constexpr int16_t kPatImguiIsItemHovered[] = {
        0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x20,
        0x48, 0x8B, 0x35, W, W, W, W,
        0x48, 0x8B, 0xBE, 0x20, 0x16, 0x00, 0x00
    };

    // 11u. imgui_set_tooltip (0x14174f850)
    static constexpr int16_t kPatImguiSetTooltip[] = {
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x38,
        0x48, 0x89, 0x54, 0x24, 0x58,
        0x48, 0x89, 0xCB,
        0x48, 0x8D, 0x74, 0x24, 0x58
    };

    // 11v. imgui_push_id_str (0x141739df0)
    static constexpr int16_t kPatImguiPushIdStr[] = {
        0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x30,
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x98, 0x20, 0x16, 0x00, 0x00
    };

    // 11w. imgui_pop_id (0x1417492b0)
    static constexpr int16_t kPatImguiPopId[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x90, 0x20, 0x16, 0x00, 0x00,
        0x8B, 0x82, 0x48, 0x01, 0x00, 0x00,
        0x83, 0xF8, 0x01, 0x7E, 0x0F
    };

    // 11x. imgui_set_next_window_pos (0x141718a50)
    static constexpr int16_t kPatImguiSetNextWindowPos[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x09,
        0x83, 0x88, 0x58, 0x20, 0x00, 0x00, 0x01
    };

    // 11y. imgui_set_cursor_screen_pos (0x14171e0b0)
    static constexpr int16_t kPatImguiSetCursorScreenPos[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x11,
        0x48, 0x8B, 0x80, 0x20, 0x16, 0x00, 0x00
    };

    // 11z. imgui_get_item_rect_min (0x141716a10)
    static constexpr int16_t kPatImguiGetItemRectMin[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x80, 0x14, 0x20, 0x00, 0x00,
        0xC3, 0x90,
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x80, 0x1C, 0x20, 0x00, 0x00
    };

    // 11aa. imgui_get_item_rect_max (0x141716a20)
    static constexpr int16_t kPatImguiGetItemRectMax[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x8B, 0x80, 0x1C, 0x20, 0x00, 0x00,
        0xC3, 0x90,
        0x48, 0x8B, 0x05, W, W, W, W,
        0xF3, 0x0F, 0x7E, 0x88, 0x14, 0x20, 0x00, 0x00
    };

    // 11ab. imgui_calc_text_size (0x141715580)
    static constexpr int16_t kPatImguiCalcTextSize[] = {
        0x48, 0x83, 0xEC, 0x48,
        0x4C, 0x8B, 0x0D, W, W, W, W,
        0x45, 0x84, 0xC0, 0x74, 0x43,
        0x48, 0x85, 0xD2,
        0x0F, 0x84, 0xB7, 0x00, 0x00
    };

    // 11ac. imgui_get_io (0x141714fe0)
    static constexpr int16_t kPatImguiGetIo[] = {
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x83, 0xC0, 0x30, 0xC3,
        0x0F, 0x1F, 0x40, 0x00
    };

    // --- Group C: Roster / Bring / Send-Back / Save / World Tick (18) ---
    // 11ad. get_machine_class_id (0x140c68850)
    static constexpr int16_t kPatGetMachineClassId[] = {
        0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x20,
        0x4C, 0x8B, 0x81, 0x28, 0x18, 0x01, 0x00,
        0x49, 0x89, 0xC9, 0x49, 0x89, 0xD3
    };

    // 11ae. is_walker (0x140c33ae0)
    static constexpr int16_t kPatIsWalker[] = {
        0x4C, 0x8B, 0x89, 0x80, 0xEF, 0x00, 0x00,
        0x49, 0x8B, 0x41, 0x10, 0x4D, 0x8B, 0x41, 0x30,
        0x4C, 0x39, 0xC0, 0x74, 0x21
    };

    // 11af. get_coupled_tool (0x140c68640)
    static constexpr int16_t kPatGetCoupledTool[] = {
        0x48, 0x83, 0xEC, 0x38, 0x49, 0x89, 0xC9, 0x85, 0xD2,
        0x0F, 0x88, W, W, W, W,
        0x89, 0xD2, 0x48, 0x3B, 0x91, 0x28, 0x18, 0x01, 0x00
    };

    // 11ag. local_bring_entry (0x140d697f0)
    static constexpr int16_t kPatLocalBringEntry[] = {
        0x41, 0x57, 0x41, 0x56, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x58,
        0x48, 0x8B, 0xB1, 0x20, 0x1A, 0x01, 0x00,
        0x49, 0x89, 0xCA
    };

    // 11ah. host_bring (0x140d65fb0)
    static constexpr int16_t kPatHostBring[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x48, 0x02, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0x30, 0x02, 0x00, 0x00,
        0xC5, 0xC9, 0x57, 0xF6,
        0x48, 0x8D, 0x84, 0x24, 0x1F, 0x02, 0x00, 0x00
    };

    // 11ai. local_send_back (0x140d65050)
    static constexpr int16_t kPatLocalSendBack[] = {
        0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x50,
        0x48, 0x89, 0xCE, 0x89, 0xD3, 0x4D, 0x89, 0xC2, 0x85, 0xD2
    };

    // 11aj. apply_brought_wrapper (0x140f72600)
    static constexpr int16_t kPatApplyBroughtWrapper[] = {
        0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x50,
        0xB8, 0x01, 0x00, 0x00, 0x00,
        0x41, 0x8B, 0x30, 0x49, 0x89, 0xCA, 0x41, 0x89, 0xD3
    };

    // 11ak. before_remove_unseat (0x140f71690)
    static constexpr int16_t kPatBeforeRemoveUnseat[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0xA8, 0x00, 0x00, 0x00,
        0xC4, 0xE2, 0x7D, 0x59, 0x25, W, W, W, W
    };

    // 11al. remove_machine (0x140f8b510)
    static constexpr int16_t kPatRemoveMachine[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x88, 0x02, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0x60, 0x02, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xBC, 0x24, 0x70, 0x02, 0x00, 0x00,
        0x48, 0x89, 0xCB, 0x48, 0x89, 0xD5,
        0x48, 0x3B, 0x91, 0x28, 0x18, 0x01, 0x00
    };

    // 11am. queue_brought_broadcast (0x140f76d90)
    static constexpr int16_t kPatQueueBroughtBroadcast[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x58, 0x01, 0x00, 0x00,
        0x4C, 0x8B, 0xA4, 0x24, 0xC8, 0x01, 0x00, 0x00
    };

    // 11an. leave_seat (0x140ca5f00)
    static constexpr int16_t kPatLeaveSeat[] = {
        0x41, 0x57, 0xB8, 0x50, 0x22, 0x00, 0x00,
        0x41, 0x56, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0xE8, W, W, W, W,
        0x48, 0x29, 0xC4
    };

    // 11ao. recovery_fee (0x140cf88d0)
    static constexpr int16_t kPatRecoveryFee[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x55, 0x57,
        0x56, 0x53, 0x48, 0x83, 0xEC, 0x40,
        0x44, 0x88, 0x84, 0x24, 0x90, 0x00, 0x00, 0x00
    };

    // 11ap. record_found (0x140cf3240)
    static constexpr int16_t kPatRecordFound[] = {
        0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57,
        0x56, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00,
        0x49, 0x8B, 0x28
    };

    // 11aq. save_core (0x140fa7030): tightened with xmm7 + stack-align anchor to avoid false match at 0x040e180
    static constexpr int16_t kPatSaveCore[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x98, 0x04, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0x70, 0x04, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xBC, 0x24, 0x80, 0x04, 0x00, 0x00,
        0x48, 0x8D, 0x84, 0x24, 0xDF, 0x03, 0x00, 0x00,
        0x48, 0x89, 0x94, 0x24, 0xE8, 0x04, 0x00, 0x00,
        0x49, 0x89, 0xCB, 0x48, 0x83, 0xE0, 0xE0
    };

    // 11ar. save_sync (0x140fad120)
    static constexpr int16_t kPatSaveSync[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0xC8, 0x0B, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0xA0, 0x0B, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xBC, 0x24, 0xB0, 0x0B, 0x00, 0x00
    };

    // 11as. run_world (0x140919240)
    static constexpr int16_t kPatRunWorld[] = {
        0x41, 0x57, 0xB8, 0xC8, 0xF5, 0x03, 0x00,
        0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0xE8, W, W, W, W
    };

    // 11at. world_step (0x14109f9e0): body anchor +0x52 + verified 16B prologue at bodyOff-0x52
    static constexpr int16_t kPatWorldStepBody[] = {
        0xC5, 0x78, 0x11, 0xAC, 0x24, 0x70, 0x07, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xB4, 0x24, 0x80, 0x07, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xBC, 0x24, 0x90, 0x07, 0x00, 0x00,
        0x48, 0x8B, 0xB9, 0x18, 0x2A, 0x01, 0x00
    };
    static constexpr uint8_t kExpectedWorldStepPrologue[16] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0xA8
    };
    constexpr size_t kWorldStepBodyOffset = 0x52;

    // 11au. hud_overlay (0x141249a80): body anchor +0x52 + verified 16B prologue at bodyOff-0x52
    static constexpr int16_t kPatHudOverlayBody[] = {
        0xC5, 0x78, 0x11, 0xAC, 0x24, 0x70, 0x03, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xB4, 0x24, 0x80, 0x03, 0x00, 0x00,
        0xC5, 0x78, 0x11, 0xBC, 0x24, 0x90, 0x03, 0x00, 0x00,
        0x48, 0x89, 0xCB
    };
    static constexpr uint8_t kExpectedHudOverlayPrologue[16] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x81, 0xEC, 0xA8
    };
    constexpr size_t kHudOverlayBodyOffset = 0x52;

    size_t stationBoardDrawBodyOff = 0;
    size_t buyExecOff = 0;
    size_t gameCreditsOff = 0;
    size_t gameOwnedClassesOff = 0;
    size_t saveOwnedOff = 0;
    uintptr_t getPlayerDirCallVA = 0;
    size_t getPlayerDirCallOff = 0;
    size_t rbTreeRebalanceOff = 0;
    size_t stdStringDtorOff = 0;
    uintptr_t gameOpDeleteVA = 0;
    size_t gameOpDeleteOff = 0;
    size_t showToastOff = 0;

    size_t imguiBeginOff = 0;
    size_t imguiEndOff = 0;
    size_t imguiButtonOff = 0;
    size_t imguiSameLineOff = 0;
    size_t imguiBeginDisabledOff = 0;
    size_t imguiEndDisabledOff = 0;
    size_t imguiTextColoredOff = 0;
    size_t imguiPushStyleColorU32Off = 0;
    size_t imguiPopStyleColorOff = 0;
    size_t imguiIsItemHoveredOff = 0;
    size_t imguiSetTooltipOff = 0;
    size_t imguiPushIdStrOff = 0;
    size_t imguiPopIdOff = 0;
    size_t imguiSetNextWindowPosOff = 0;
    size_t imguiSetCursorScreenPosOff = 0;
    size_t imguiGetItemRectMinOff = 0;
    size_t imguiGetItemRectMaxOff = 0;
    size_t imguiCalcTextSizeOff = 0;
    size_t imguiGetIoOff = 0;

    size_t getMachineClassIdOff = 0;
    size_t isWalkerOff = 0;
    size_t getCoupledToolOff = 0;
    size_t localBringEntryOff = 0;
    size_t hostBringOff = 0;
    size_t localSendBackOff = 0;
    size_t applyBroughtWrapperOff = 0;
    size_t beforeRemoveUnseatOff = 0;
    size_t removeMachineOff = 0;
    size_t queueBroughtBroadcastOff = 0;
    size_t leaveSeatOff = 0;
    size_t recoveryFeeOff = 0;
    size_t recordFoundOff = 0;
    size_t saveCoreOff = 0;
    size_t saveSyncOff = 0;
    size_t runWorldOff = 0;
    size_t worldStepBodyOff = 0;
    size_t hudOverlayBodyOff = 0;
    uintptr_t featureOpNewVA = 0;

    const bool featuresOk =
        // Shared native allocator required by GameOwnedString / show_toast (independent of co-op handshake).
        ResolveGameOperatorNew(textBytes, textSize, textVA, featureOpNewVA) &&
        (res.game_operator_new == 0 || featureOpNewVA == res.game_operator_new) &&
        // Group A (10)
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatStationBoardDrawBody, "station_board_draw.body", stationBoardDrawBodyOff, nullptr) &&
        stationBoardDrawBodyOff >= kStationBoardDrawBodyOffset &&
        MatchBytes(textBytes, textSize, stationBoardDrawBodyOff - kStationBoardDrawBodyOffset,
                   kExpectedStationBoardDrawPrologue, sizeof(kExpectedStationBoardDrawPrologue)) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatBuyExec, "buy_exec", buyExecOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatGameCredits, "game_credits", gameCreditsOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatGameOwnedClasses, "game_owned_classes", gameOwnedClassesOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatSaveOwned, "save_owned", saveOwnedOff, nullptr) &&
        MatchBytes(textBytes, textSize, saveOwnedOff + 0x21,
                   kExpectedCallE8, sizeof(kExpectedCallE8)) &&
        DecodeRipRelative(textBytes, textSize, textVA, saveOwnedOff + 0x21, 1, 5, getPlayerDirCallVA) &&
        VAInText(getPlayerDirCallVA, textVA, textSize, getPlayerDirCallOff) &&
        getPlayerDirCallOff + sizeof(kPatGetPlayerDirPrologue) / sizeof(kPatGetPlayerDirPrologue[0]) <= textSize &&
        MatchPatternAt(textBytes, getPlayerDirCallOff, kPatGetPlayerDirPrologue,
                       sizeof(kPatGetPlayerDirPrologue) / sizeof(kPatGetPlayerDirPrologue[0])) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatRbTreeRebalanceForErase, "rb_tree_rebalance_for_erase", rbTreeRebalanceOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatStdStringDtor, "std_string_dtor", stdStringDtorOff, nullptr) &&
        MatchBytes(textBytes, textSize, stdStringDtorOff + 0x0F,
                   kExpectedJmpE9, sizeof(kExpectedJmpE9)) &&
        DecodeRipRelative(textBytes, textSize, textVA, stdStringDtorOff + 0x0F, 1, 5, gameOpDeleteVA) &&
        VAInText(gameOpDeleteVA, textVA, textSize, gameOpDeleteOff) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatShowToast, "show_toast", showToastOff, nullptr) &&
        // Group B (19)
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiBegin, "imgui_begin", imguiBeginOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiEnd, "imgui_end", imguiEndOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiButton, "imgui_button", imguiButtonOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiSameLine, "imgui_same_line", imguiSameLineOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiBeginDisabled, "imgui_begin_disabled", imguiBeginDisabledOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiEndDisabled, "imgui_end_disabled", imguiEndDisabledOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiTextColored, "imgui_text_colored", imguiTextColoredOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiPushStyleColorU32, "imgui_push_style_color_u32", imguiPushStyleColorU32Off, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiPopStyleColor, "imgui_pop_style_color", imguiPopStyleColorOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiIsItemHovered, "imgui_is_item_hovered", imguiIsItemHoveredOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiSetTooltip, "imgui_set_tooltip", imguiSetTooltipOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiPushIdStr, "imgui_push_id_str", imguiPushIdStrOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiPopId, "imgui_pop_id", imguiPopIdOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiSetNextWindowPos, "imgui_set_next_window_pos", imguiSetNextWindowPosOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiSetCursorScreenPos, "imgui_set_cursor_screen_pos", imguiSetCursorScreenPosOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiGetItemRectMin, "imgui_get_item_rect_min", imguiGetItemRectMinOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiGetItemRectMax, "imgui_get_item_rect_max", imguiGetItemRectMaxOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiCalcTextSize, "imgui_calc_text_size", imguiCalcTextSizeOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatImguiGetIo, "imgui_get_io", imguiGetIoOff, nullptr) &&
        // Group C (18)
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatGetMachineClassId, "get_machine_class_id", getMachineClassIdOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatIsWalker, "is_walker", isWalkerOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatGetCoupledTool, "get_coupled_tool", getCoupledToolOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatLocalBringEntry, "local_bring_entry", localBringEntryOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatHostBring, "host_bring", hostBringOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatLocalSendBack, "local_send_back", localSendBackOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatApplyBroughtWrapper, "apply_brought_wrapper", applyBroughtWrapperOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatBeforeRemoveUnseat, "before_remove_unseat", beforeRemoveUnseatOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatRemoveMachine, "remove_machine", removeMachineOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatQueueBroughtBroadcast, "queue_brought_broadcast", queueBroughtBroadcastOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatLeaveSeat, "leave_seat", leaveSeatOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatRecoveryFee, "recovery_fee", recoveryFeeOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatRecordFound, "record_found", recordFoundOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatSaveCore, "save_core", saveCoreOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatSaveSync, "save_sync", saveSyncOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatRunWorld, "run_world", runWorldOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatWorldStepBody, "world_step.body", worldStepBodyOff, nullptr) &&
        worldStepBodyOff >= kWorldStepBodyOffset &&
        MatchBytes(textBytes, textSize, worldStepBodyOff - kWorldStepBodyOffset,
                   kExpectedWorldStepPrologue, sizeof(kExpectedWorldStepPrologue)) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize,
                          kPatHudOverlayBody, "hud_overlay.body", hudOverlayBodyOff, nullptr) &&
        hudOverlayBodyOff >= kHudOverlayBodyOffset &&
        MatchBytes(textBytes, textSize, hudOverlayBodyOff - kHudOverlayBodyOffset,
                   kExpectedHudOverlayPrologue, sizeof(kExpectedHudOverlayPrologue));

    if (featuresOk) {
        res.station_board_draw = textVA + (stationBoardDrawBodyOff - kStationBoardDrawBodyOffset);
        res.buy_exec = textVA + buyExecOff;
        res.game_credits = textVA + gameCreditsOff;
        res.game_owned_classes = textVA + gameOwnedClassesOff;
        res.save_owned = textVA + saveOwnedOff;
        res.get_player_dir = getPlayerDirCallVA;
        res.rb_tree_rebalance_for_erase = textVA + rbTreeRebalanceOff;
        res.std_string_dtor = textVA + stdStringDtorOff;
        res.game_operator_delete = gameOpDeleteVA;
        res.show_toast = textVA + showToastOff;

        res.imgui_begin = textVA + imguiBeginOff;
        res.imgui_end = textVA + imguiEndOff;
        res.imgui_button = textVA + imguiButtonOff;
        res.imgui_same_line = textVA + imguiSameLineOff;
        res.imgui_begin_disabled = textVA + imguiBeginDisabledOff;
        res.imgui_end_disabled = textVA + imguiEndDisabledOff;
        res.imgui_text_colored = textVA + imguiTextColoredOff;
        res.imgui_push_style_color_u32 = textVA + imguiPushStyleColorU32Off;
        res.imgui_pop_style_color = textVA + imguiPopStyleColorOff;
        res.imgui_is_item_hovered = textVA + imguiIsItemHoveredOff;
        res.imgui_set_tooltip = textVA + imguiSetTooltipOff;
        res.imgui_push_id_str = textVA + imguiPushIdStrOff;
        res.imgui_pop_id = textVA + imguiPopIdOff;
        res.imgui_set_next_window_pos = textVA + imguiSetNextWindowPosOff;
        res.imgui_set_cursor_screen_pos = textVA + imguiSetCursorScreenPosOff;
        res.imgui_get_item_rect_min = textVA + imguiGetItemRectMinOff;
        res.imgui_get_item_rect_max = textVA + imguiGetItemRectMaxOff;
        res.imgui_calc_text_size = textVA + imguiCalcTextSizeOff;
        res.imgui_get_io = textVA + imguiGetIoOff;

        res.get_machine_class_id = textVA + getMachineClassIdOff;
        res.is_walker = textVA + isWalkerOff;
        res.get_coupled_tool = textVA + getCoupledToolOff;
        res.local_bring_entry = textVA + localBringEntryOff;
        res.host_bring = textVA + hostBringOff;
        res.local_send_back = textVA + localSendBackOff;
        res.apply_brought_wrapper = textVA + applyBroughtWrapperOff;
        res.before_remove_unseat = textVA + beforeRemoveUnseatOff;
        res.remove_machine = textVA + removeMachineOff;
        res.queue_brought_broadcast = textVA + queueBroughtBroadcastOff;
        res.leave_seat = textVA + leaveSeatOff;
        res.recovery_fee = textVA + recoveryFeeOff;
        res.record_found = textVA + recordFoundOff;
        res.save_core = textVA + saveCoreOff;
        res.save_sync = textVA + saveSyncOff;
        res.run_world = textVA + runWorldOff;
        res.world_step = textVA + (worldStepBodyOff - kWorldStepBodyOffset);
        res.hud_overlay = textVA + (hudOverlayBodyOff - kHudOverlayBodyOffset);
        res.game_operator_new = featureOpNewVA;

        res.features_targets_resolved = true;
    } else {
        ClearFeatureTargets(res);
    }
}

void ResolveV12Targets(
    const uint8_t* textBytes,
    size_t textSize,
    uintptr_t textVA,
    ResolvedTargets& res
) {
    // 12a. Optional v1.2.0 extended ImGui & StationBoard selection targets (5).
    static constexpr int16_t kPatImguiSetNextWindowSize[] = {
        0x48, 0x8B, 0x05, -1, -1, -1, -1,
        0x48, 0x8B, 0x09,
        0x83, 0x88, 0x58, 0x20, 0x00, 0x00, 0x02,
        0x48, 0x89, 0x88, 0x7C, 0x20, 0x00, 0x00,
        0xB9, 0x01, 0x00, 0x00, 0x00
    };
    static constexpr int16_t kPatImguiSetNextItemWidth[] = {
        0x48, 0x8B, 0x05, -1, -1, -1, -1,
        0x83, 0x88, 0xD0, 0x1F, 0x00, 0x00, 0x01,
        0xF3, 0x0F, 0x11, 0x80, 0xE8, 0x1F, 0x00, 0x00,
        0xC3
    };
    static constexpr int16_t kPatImguiBeginChild[] = {
        0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x40,
        0x48, 0x8B, 0x05, -1, -1, -1, -1,
        0x48, 0x8B, 0xB0, 0x20, 0x16, 0x00, 0x00,
        0x48, 0x8B, 0x86, 0x50, 0x01, 0x00, 0x00,
        0xC6, 0x86, 0x0B, 0x01, 0x00, 0x00, 0x01,
        0x48, 0x89, 0xD7,
        0x48, 0x63, 0x96, 0x48, 0x01, 0x00, 0x00
    };
    static constexpr int16_t kPatImguiEndChild[] = {
        0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00,
        0x0F, 0x11, 0x74, 0x24, 0x60,
        0x0F, 0x11, 0x7C, 0x24, 0x70,
        0x44, 0x0F, 0x11, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00
    };
    static constexpr int16_t kPatStdStringAssign[] = {
        0x53, 0x48, 0x83, 0xEC, 0x40,
        0x49, 0x89, 0xC9,
        0x49, 0x89, 0xD2,
        0x48, 0x39, 0xD1, 0x74, 0x2F,
        0x48, 0x8B, 0x01,
        0x48, 0x8D, 0x59, 0x10,
        0x4C, 0x8B, 0x5A, 0x08,
        0x48, 0x39, 0xC3
    };

    size_t setNextWinSizeOff = 0;
    size_t setNextItemWOff = 0;
    size_t beginChildOff = 0;
    size_t endChildOff = 0;
    size_t stdStrAssignOff = 0;

    const bool uiOk =
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatImguiSetNextWindowSize, "imgui_set_next_window_size", setNextWinSizeOff, nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatImguiSetNextItemWidth,  "imgui_set_next_item_width",  setNextItemWOff,   nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatImguiBeginChild,        "imgui_begin_child",          beginChildOff,     nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatImguiEndChild,          "imgui_end_child",            endChildOff,       nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatStdStringAssign,        "std_string_assign",          stdStrAssignOff,   nullptr);

    if (uiOk) {
        res.imgui_set_next_window_size = textVA + setNextWinSizeOff;
        res.imgui_set_next_item_width  = textVA + setNextItemWOff;
        res.imgui_begin_child          = textVA + beginChildOff;
        res.imgui_end_child            = textVA + endChildOff;
        res.std_string_assign          = textVA + stdStrAssignOff;
        res.v12_ui_targets_resolved    = true;
    } else {
        res.imgui_set_next_window_size = 0;
        res.imgui_set_next_item_width  = 0;
        res.imgui_begin_child          = 0;
        res.imgui_end_child            = 0;
        res.std_string_assign          = 0;
        res.v12_ui_targets_resolved    = false;
    }

    // 12b. Optional v1.2.0 read-only site container & spawn-check targets (2).
    static constexpr int16_t kPatCanBringClass[] = {
        0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x30,
        0x48, 0x8B, 0x42, 0x08,
        0x48, 0x89, 0xCE,
        0x48, 0x8B, 0x0A,
        0x48, 0x89, 0xD3,
        0x48, 0x89, 0x44, 0x24, 0x20,
        0x48, 0x89, 0x4C, 0x24, 0x28
    };
    static constexpr int16_t kPatContainerExtraSlots[] = {
        0x41, 0x56, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x20,
        0x48, 0x89, 0xCF,
        0x80, 0xB9, 0xC2, 0x21, 0x01, 0x00, 0x00,
        0x0F, 0x85, 0x16, 0x02, 0x00, 0x00,
        0x80, 0xB9, 0xE8, 0xD8, 0x00, 0x00, 0x00
    };

    size_t canBringOff = 0;
    size_t extraSlotsOff = 0;

    const bool containerOk =
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatCanBringClass,       "can_bring_class",       canBringOff,   nullptr) &&
        FindUniqueInRange(textBytes, textSize, 0, textSize, kPatContainerExtraSlots, "container_extra_slots", extraSlotsOff, nullptr);

    if (containerOk) {
        res.can_bring_class                = textVA + canBringOff;
        res.container_extra_slots          = textVA + extraSlotsOff;
        res.v12_container_targets_resolved = true;
    } else {
        res.can_bring_class                = 0;
        res.container_extra_slots          = 0;
        res.v12_container_targets_resolved = false;
    }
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

    // 1. is_owned (0x140cf1ad0)
    static constexpr int16_t kPatIsOwned[] = {
        0x41, 0x55, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xB9, 0x18,
        0xE0, 0x00, 0x00, 0x48, 0x8B, 0x32
    };
    size_t isOwnedOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize, kPatIsOwned, "is_owned", isOwnedOff, diagOut)) {
        return false;
    }
    res.is_owned = textVA + isOwnedOff;

    // 2. is_owned_mod_tail (0x140cf1bc5) strictly inside [is_owned + 0x80, is_owned + 0x160]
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

    // 3. find_shop_entry (0x1400e2210) -> call load_shop at +0x11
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
    if (!MatchBytes(textBytes, textSize, loadShopOff + 0x07, kExpectedGuardMovzx, sizeof(kExpectedGuardMovzx))) {
        SetDiagFmt(diagOut, "load_shop: missing `movzx eax, byte ptr [rip+disp]` at +0x07 (0x%llx)",
                   static_cast<unsigned long long>(res.load_shop + 0x07));
        return false;
    }
    if (!DecodeRipRelative(textBytes, textSize, textVA, loadShopOff + 0x07, 3, 7, res.shop_once_guard)) {
        SetDiag(diagOut, "load_shop: failed to decode shop_once_guard");
        return false;
    }

    if (!MatchBytes(textBytes, textSize, loadShopOff + 0x0E, kExpectedLeaRbx, sizeof(kExpectedLeaRbx))) {
        SetDiagFmt(diagOut, "load_shop: missing `lea rbx, [rip+disp]` at +0x0E (0x%llx)",
                   static_cast<unsigned long long>(res.load_shop + 0x0E));
        return false;
    }
    if (!DecodeRipRelative(textBytes, textSize, textVA, loadShopOff + 0x0E, 3, 7, res.shop_singleton)) {
        SetDiag(diagOut, "load_shop: failed to decode shop_singleton");
        return false;
    }

    // Anchor inside [load_shop + 0x100, load_shop + 0x220]
    static constexpr int16_t kPatParseAnchor[] = {
        0xE8, W, W, W, W,
        0x84, 0xC0,
        0x0F, 0x84, W, W, W, W,
        0x48, 0x8D, 0x1D, W, W, W, W,
        0x48, 0x8D, 0x54, 0x24, 0x30,
        0x48, 0x89, 0xD9,
        0xE8, W, W, W, W
    };
    size_t anchorOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, loadShopOff + 0x100, loadShopOff + 0x220,
                           kPatParseAnchor, "load_shop.parse_anchor", anchorOff, diagOut)) {
        return false;
    }

    // Cross-check shop_singleton at anchor + 0x0D (`48 8D 1D disp32`)
    uintptr_t singletonCheck = 0;
    if (!MatchBytes(textBytes, textSize, anchorOff + 0x0D, kExpectedLeaRbx, sizeof(kExpectedLeaRbx)) ||
        !DecodeRipRelative(textBytes, textSize, textVA, anchorOff + 0x0D, 3, 7, singletonCheck) ||
        singletonCheck != res.shop_singleton) {
        SetDiagFmt(diagOut, "load_shop: shop_singleton cross-check mismatch (0x%llx vs 0x%llx)",
                   static_cast<unsigned long long>(res.shop_singleton),
                   static_cast<unsigned long long>(singletonCheck));
        return false;
    }

    // Decode parse_shop from call rel32 at anchor + 0x1C (`E8 rel32`)
    if (textBytes[anchorOff + 0x1C] != 0xE8 ||
        !DecodeRipRelative(textBytes, textSize, textVA, anchorOff + 0x1C, 1, 5, res.parse_shop)) {
        SetDiag(diagOut, "load_shop: failed to decode parse_shop");
        return false;
    }
    size_t parseShopOff = 0;
    if (!VAInText(res.parse_shop, textVA, textSize, parseShopOff)) {
        SetDiagFmt(diagOut, "parse_shop VA 0x%llx outside .text",
                   static_cast<unsigned long long>(res.parse_shop));
        return false;
    }

    // Dtor + guard release inside [anchor + 0x21, load_shop + 0x220]
    static constexpr int16_t kPatDtorAnchor[] = {
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8, W, W, W, W,
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8
    };
    size_t dtorAnchorOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, anchorOff + 0x21, loadShopOff + 0x220,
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

    // 5. station_items (0x1405b0b30)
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

    // 6. get_mod_registry (0x1404cc690): unique AOB + cross-checked against E8 call at station_items + 0x33
    static constexpr int16_t kPatGetModRegistry[] = {
        0x48, 0x83, 0xEC, 0x48,
        0xE8, W, W, W, W,
        0x48, 0x83, 0x38, 0x00,
        0x75, 0x24,
        0xC5, 0xF9, 0xEF, 0xC0,
        0x48, 0x8D, 0x4C, 0x24, 0x20
    };
    size_t getModRegOff = 0;
    if (!FindUniqueInRange(textBytes, textSize, 0, textSize,
                           kPatGetModRegistry, "get_mod_registry", getModRegOff, diagOut)) {
        return false;
    }
    res.get_mod_registry = textVA + getModRegOff;
    if (stationItemsOff + 0x38 > textSize || textBytes[stationItemsOff + 0x33] != 0xE8) {
        SetDiag(diagOut, "station_items: expected 0xE8 call to get_mod_registry at +0x33");
        return false;
    }
    uintptr_t modRegCallVA = 0;
    if (!DecodeRipRelative(textBytes, textSize, textVA, stationItemsOff + 0x33, 1, 5, modRegCallVA) ||
        modRegCallVA != res.get_mod_registry) {
        SetDiagFmt(diagOut, "station_items: get_mod_registry cross-check mismatch (0x%llx vs 0x%llx)",
                   static_cast<unsigned long long>(res.get_mod_registry),
                   static_cast<unsigned long long>(modRegCallVA));
        return false;
    }

    // 7. find_mod_item (0x1404bac80)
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

    // 8. get_mod_gen (0x1404baf40): decoded from E8 call at station_items + 0x3B + prologue verification
    static constexpr int16_t kPatGetModGenPrologue[] = {
        0x48, 0x83, 0xEC, 0x28,
        0x0F, 0xB6, 0x05, W, W, W, W,
        0x84, 0xC0,
        0x74, 0x11,
        0x48, 0x8B, 0x05, W, W, W, W,
        0x48, 0x83, 0xC4, 0x28,
        0xC3
    };
    if (stationItemsOff + 0x40 > textSize || textBytes[stationItemsOff + 0x3B] != 0xE8) {
        SetDiag(diagOut, "station_items: expected 0xE8 call to get_mod_gen at +0x3B");
        return false;
    }
    size_t getModGenOff = 0;
    if (!DecodeRipRelative(textBytes, textSize, textVA, stationItemsOff + 0x3B, 1, 5, res.get_mod_gen) ||
        !VAInText(res.get_mod_gen, textVA, textSize, getModGenOff)) {
        SetDiag(diagOut, "station_items: failed to decode get_mod_gen target inside .text");
        return false;
    }
    constexpr size_t kGetModGenPrologueLen = sizeof(kPatGetModGenPrologue) / sizeof(kPatGetModGenPrologue[0]);
    if (getModGenOff + kGetModGenPrologueLen > textSize ||
        !MatchPatternAt(textBytes, getModGenOff, kPatGetModGenPrologue, kGetModGenPrologueLen)) {
        SetDiagFmt(diagOut, "get_mod_gen: prologue mismatch at 0x%llx",
                   static_cast<unsigned long long>(res.get_mod_gen));
        return false;
    }

    // 9. Optional co-op handshake targets (best-effort; core shop stays active if these miss).
    // 9a. serialize_hello (0x1408a51d0)
    static constexpr int16_t kPatSerializeHello[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00,
        0x48, 0x8B, 0x72, 0x08,
        0x48, 0x89, 0xD3,
        0x49, 0x89, 0xCD,
        0x48, 0x89, 0x54, 0x24, 0x58
    };
    // 9b. deserialize_hello (0x140894730)
    static constexpr int16_t kPatDeserializeHello[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x83, 0xEC, 0x50,
        0x48, 0x85, 0xD2,
        0x7E, 0x05,
        0x80, 0x39, 0x01,
        0x74, 0x18
    };
    // 9c. check_data_stamp (0x140896560) + game_operator_new (0x141b24ce0) via +0x35/+0x3A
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
    // 10a. handle_net_message (0x140b67640): unique 32B body anchor at +0x73 + verified 18B prologue at bodyOff-0x73
    static constexpr int16_t kPatHandleNetMessageBody[] = {
        0x49, 0x89, 0xCD, 0x49, 0x89, 0xD4, 0x4C, 0x89,
        0xC3, 0x4C, 0x89, 0xCD, 0x48, 0x8D, 0x84, 0x24,
        0xDF, 0x12, 0x00, 0x00, 0x48, 0x83, 0xE0, 0xE0,
        0x49, 0x89, 0xC7, 0x49, 0x83, 0x79, 0x08, 0x00
    };
    static constexpr uint8_t kExpectedHandleNetMessagePrologue[18] = {
        0x41, 0x57, 0xB8, 0x98, 0x13, 0x00, 0x00,
        0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x55, 0x57, 0x56, 0x53,
        0xE8
    };
    constexpr size_t kHandleNetMessageBodyOffset = 0x73;

    // 10b. serialize_welcome (0x1408a00f0)
    static constexpr int16_t kPatSerializeWelcome[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x48,
        0x48, 0x8B, 0x7A, 0x08, 0x48, 0x89, 0xD3, 0x48,
        0x89, 0xCE, 0x48, 0x89, 0x54, 0x24, 0x38, 0x48,
        0x8D, 0x57, 0x01, 0x48, 0x89, 0xD9, 0xE8, W, W, W, W,
        0x48, 0x8B, 0x03, 0x48, 0x89, 0xD9, 0xC6, 0x04,
        0x38, 0x02
    };

    // 10c. net_session_dtor (0x140b620c0)
    static constexpr int16_t kPatNetSessionDtor[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x38,
        0x48, 0x89, 0xCD,
        0x48, 0x8D, 0x0D, W, W, W, W,
        0xE8, W, W, W, W,
        0x48, 0x8B, 0x3D, W, W, W, W
    };

    // 10d. net_session_leave (0x140b3a4e0)
    static constexpr int16_t kPatNetSessionLeave[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x68,
        0xC5, 0xF8, 0x11, 0x74, 0x24, 0x50,
        0x48, 0x8D, 0x3D, W, W, W, W,
        0x4C, 0x8D, 0x25, W, W, W, W,
        0x48, 0x89, 0xCE, 0xC5, 0xF9, 0x10, 0xF1
    };

    // 10e. net_peer_drop (0x140b60680)
    static constexpr int16_t kPatNetPeerDrop[] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
        0x55, 0x57, 0x56, 0x53,
        0x48, 0x81, 0xEC, 0xB8, 0x01, 0x00, 0x00,
        0xC5, 0xF8, 0x11, 0xB4, 0x24, 0xA0, 0x01, 0x00, 0x00,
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

    // 11. Optional v1.1.0 feature targets (best-effort; independent of core 13, handshake 4, and sync 5).
    ResolveFeatureTargets(textBytes, textSize, textVA, res);

    // 12. Optional v1.2.0 extended UI & container diagnostic targets.
    ResolveV12Targets(textBytes, textSize, textVA, res);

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
