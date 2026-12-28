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

    // Optional co-op config sync targets (best-effort; independent of core 13 and v1.0.2 handshake).
    uintptr_t handle_net_message = 0;  // RVA 0x0b67640
    uintptr_t serialize_welcome = 0;   // RVA 0x08a00f0
    uintptr_t net_session_dtor = 0;    // RVA 0x0b620c0
    uintptr_t net_session_leave = 0;   // RVA 0x0b3a4e0
    uintptr_t net_peer_drop = 0;       // RVA 0x0b60680
    bool coop_sync_targets_resolved = false;

    // Optional v1.1.0 feature targets (Shop UI / Sell / Test Drive / Roster / Save / ImGui;
    // independent of core 13, co-op handshake 4, and co-op sync 5).
    // Shop UI, OwnedState & Native Helpers (10)
    uintptr_t station_board_draw = 0;          // RVA 0x1236110
    uintptr_t buy_exec = 0;                    // RVA 0x0cf5c50
    uintptr_t game_credits = 0;                // RVA 0x0cf1c80
    uintptr_t game_owned_classes = 0;          // RVA 0x0cf1c60
    uintptr_t save_owned = 0;                  // RVA 0x0ab5680
    uintptr_t get_player_dir = 0;              // RVA 0x07e9470
    uintptr_t rb_tree_rebalance_for_erase = 0; // RVA 0x1b1b4e0
    uintptr_t std_string_dtor = 0;             // RVA 0x1af13b0
    uintptr_t game_operator_delete = 0;        // RVA 0x1b24c60
    uintptr_t show_toast = 0;                  // RVA 0x0c5d4c0

    // ImGui 1.92.9 Internal Functions (19)
    uintptr_t imgui_begin = 0;                 // RVA 0x173fa10
    uintptr_t imgui_end = 0;                   // RVA 0x174c330
    uintptr_t imgui_button = 0;                // RVA 0x17aa770
    uintptr_t imgui_same_line = 0;             // RVA 0x171dfc0
    uintptr_t imgui_begin_disabled = 0;        // RVA 0x1717740
    uintptr_t imgui_end_disabled = 0;          // RVA 0x1748cf0
    uintptr_t imgui_text_colored = 0;          // RVA 0x17a7fd0
    uintptr_t imgui_push_style_color_u32 = 0;  // RVA 0x170bee0
    uintptr_t imgui_pop_style_color = 0;       // RVA 0x1745de0
    uintptr_t imgui_is_item_hovered = 0;       // RVA 0x1748620
    uintptr_t imgui_set_tooltip = 0;           // RVA 0x174f850
    uintptr_t imgui_push_id_str = 0;           // RVA 0x1739df0
    uintptr_t imgui_pop_id = 0;                // RVA 0x17492b0
    uintptr_t imgui_set_next_window_pos = 0;   // RVA 0x1718a50
    uintptr_t imgui_set_cursor_screen_pos = 0; // RVA 0x171e0b0
    uintptr_t imgui_get_item_rect_min = 0;     // RVA 0x1716a10
    uintptr_t imgui_get_item_rect_max = 0;     // RVA 0x1716a20
    uintptr_t imgui_calc_text_size = 0;        // RVA 0x1715580
    uintptr_t imgui_get_io = 0;                // RVA 0x1714fe0

    // Roster / Bring / Send-Back / Save / World Tick (18)
    uintptr_t get_machine_class_id = 0;        // RVA 0x0c68850
    uintptr_t is_walker = 0;                   // RVA 0x0c33ae0
    uintptr_t get_coupled_tool = 0;            // RVA 0x0c68640
    uintptr_t local_bring_entry = 0;           // RVA 0x0d697f0
    uintptr_t host_bring = 0;                  // RVA 0x0d65fb0
    uintptr_t local_send_back = 0;             // RVA 0x0d65050
    uintptr_t apply_brought_wrapper = 0;       // RVA 0x0f72600
    uintptr_t before_remove_unseat = 0;        // RVA 0x0f71690
    uintptr_t remove_machine = 0;              // RVA 0x0f8b510
    uintptr_t queue_brought_broadcast = 0;     // RVA 0x0f76d90
    uintptr_t leave_seat = 0;                  // RVA 0x0ca5f00
    uintptr_t recovery_fee = 0;                // RVA 0x0cf88d0
    uintptr_t record_found = 0;                // RVA 0x0cf3240
    uintptr_t save_core = 0;                   // RVA 0x0fa7030
    uintptr_t save_sync = 0;                   // RVA 0x0fad120
    uintptr_t run_world = 0;                   // RVA 0x0919240
    uintptr_t world_step = 0;                  // RVA 0x109f9e0
    uintptr_t hud_overlay = 0;                 // RVA 0x1249a80
    bool features_targets_resolved = false;

    // Optional v1.2.0 extended ImGui & StationBoard selection targets (5; independent graceful degradation).
    uintptr_t imgui_set_next_window_size = 0;  // RVA 0x1718a90
    uintptr_t imgui_set_next_item_width = 0;   // RVA 0x171e330
    uintptr_t imgui_begin_child = 0;           // RVA 0x174f550
    uintptr_t imgui_end_child = 0;             // RVA 0x174c7c0
    uintptr_t std_string_assign = 0;           // RVA 0x1af43b0
    bool v12_ui_targets_resolved = false;

    // Optional v1.2.0 read-only site container & spawn-check targets (2; independent graceful degradation).
    uintptr_t can_bring_class = 0;             // RVA 0x0f6eef0
    uintptr_t container_extra_slots = 0;       // RVA 0x0c6a7f0
    bool v12_container_targets_resolved = false;
};

// Resolve the 13 core targets (required), 4 optional co-op handshake targets,
// 5 optional co-op config sync targets, and 47 optional v1.1.0 feature targets from
// raw .text section bytes starting at virtual address textVA. Every AOB scan requires
// exactly 1 match; core failures return false with diagnostics, while optional
// co-op/sync/feature misses only clear their respective target group without failing
// core resolution.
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
