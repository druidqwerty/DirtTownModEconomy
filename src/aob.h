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
    uintptr_t handle_net_message = 0;  // RVA 0x0bca8f0
    uintptr_t serialize_welcome = 0;   // RVA 0x08bf170
    uintptr_t net_session_dtor = 0;    // RVA 0x0baad50
    uintptr_t net_session_leave = 0;   // RVA 0x0b96140
    uintptr_t net_peer_drop = 0;       // RVA 0x0bc3de0
    bool coop_sync_targets_resolved = false;

    // Optional v1.1.0 feature targets (Shop UI / Sell / Test Drive / Roster / Save / ImGui;
    // independent of core 13, co-op handshake 4, and co-op sync 5).
    // Shop UI, OwnedState & Native Helpers (10)
    uintptr_t station_board_draw = 0;          // RVA 0x130f6a0
    uintptr_t buy_exec = 0;                    // RVA 0x0d646d0
    uintptr_t game_credits = 0;                // RVA 0x0d60380
    uintptr_t game_owned_classes = 0;          // RVA 0x0d60360
    uintptr_t save_owned = 0;                  // RVA 0x0b21850
    uintptr_t get_player_dir = 0;              // RVA 0x07e9c80
    uintptr_t rb_tree_rebalance_for_erase = 0; // RVA 0x1c86f10
    uintptr_t std_string_dtor = 0;             // RVA 0x1c4e810
    uintptr_t game_operator_delete = 0;        // RVA 0x1c97450
    uintptr_t show_toast = 0;                  // RVA 0x0cc3270

    // ImGui 1.92.9 Internal Functions (19)
    uintptr_t imgui_begin = 0;                 // RVA 0x181a1d0
    uintptr_t imgui_end = 0;                   // RVA 0x1826af0
    uintptr_t imgui_button = 0;                // RVA 0x1884f30
    uintptr_t imgui_same_line = 0;             // RVA 0x17f8780
    uintptr_t imgui_begin_disabled = 0;        // RVA 0x17f1f00
    uintptr_t imgui_end_disabled = 0;          // RVA 0x18234b0
    uintptr_t imgui_text_colored = 0;          // RVA 0x1882790
    uintptr_t imgui_push_style_color_u32 = 0;  // RVA 0x17e66a0
    uintptr_t imgui_pop_style_color = 0;       // RVA 0x18205a0
    uintptr_t imgui_is_item_hovered = 0;       // RVA 0x1822de0
    uintptr_t imgui_set_tooltip = 0;           // RVA 0x182a010
    uintptr_t imgui_push_id_str = 0;           // RVA 0x18145b0
    uintptr_t imgui_pop_id = 0;                // RVA 0x1823a70
    uintptr_t imgui_set_next_window_pos = 0;   // RVA 0x17f3210
    uintptr_t imgui_set_cursor_screen_pos = 0; // RVA 0x17f8870
    uintptr_t imgui_get_item_rect_min = 0;     // RVA 0x17f11d0
    uintptr_t imgui_get_item_rect_max = 0;     // RVA 0x17f11e0
    uintptr_t imgui_calc_text_size = 0;        // RVA 0x17efd40
    uintptr_t imgui_get_io = 0;                // RVA 0x17ef7a0

    // Roster / Bring / Send-Back / Save / World Tick (18)
    uintptr_t get_machine_class_id = 0;        // RVA 0x0cce5f0
    uintptr_t is_walker = 0;                   // RVA 0x0ca1b60
    uintptr_t get_coupled_tool = 0;            // RVA 0x0cce3e0
    uintptr_t local_bring_entry = 0;           // RVA 0x0dded70
    uintptr_t host_bring = 0;                  // RVA 0x0ddb5d0
    uintptr_t local_send_back = 0;             // RVA 0x0dda640
    uintptr_t apply_brought_wrapper = 0;       // RVA 0x102b610
    uintptr_t before_remove_unseat = 0;        // RVA 0x102a6f0
    uintptr_t remove_machine = 0;              // RVA 0x1043080
    uintptr_t queue_brought_broadcast = 0;     // RVA 0x102e910
    uintptr_t leave_seat = 0;                  // RVA 0x0d12d60
    uintptr_t recovery_fee = 0;                // RVA 0x0d67400
    uintptr_t record_found = 0;                // RVA 0x0d61b00
    uintptr_t save_core = 0;                   // RVA 0x1066c60
    uintptr_t save_sync = 0;                   // RVA 0x106b7b0
    uintptr_t run_world = 0;                   // RVA 0x09503f0
    uintptr_t world_step = 0;                  // RVA 0x1162860
    uintptr_t hud_overlay = 0;                 // RVA 0x1323dc0
    bool features_targets_resolved = false;

    // Optional v1.2.0 extended ImGui & StationBoard selection targets (5; independent graceful degradation).
    uintptr_t imgui_set_next_window_size = 0;  // RVA 0x17f3250
    uintptr_t imgui_set_next_item_width = 0;   // RVA 0x17f8af0
    uintptr_t imgui_begin_child = 0;           // RVA 0x1829d10
    uintptr_t imgui_end_child = 0;             // RVA 0x1826f80
    uintptr_t std_string_assign = 0;           // RVA 0x1c51810
    bool v12_ui_targets_resolved = false;

    // Optional v1.2.0 read-only site container & spawn-check targets (2; independent graceful degradation).
    uintptr_t can_bring_class = 0;             // RVA 0x1027de0
    uintptr_t container_extra_slots = 0;       // RVA 0x0cd0510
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
