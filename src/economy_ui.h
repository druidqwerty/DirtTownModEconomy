#pragma once

#include "config.h"
#include "economy_features.h"
#include "profile_store.h"

#include <cstdint>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace dtme::ui {

// Upstream v1.92.9-docking has CheckboxSelectedBg before the slider/button colors.
// Share the exact indices between the panel, station actions and test-drive HUD.
inline constexpr int kColButton = 22;
inline constexpr int kColButtonHovered = 23;
inline constexpr int kColButtonActive = 24;

struct Vec2 {
    float x;
    float y;
};
static_assert(sizeof(Vec2) == 8, "Vec2 must be 8 bytes");
static_assert(std::is_trivial_v<Vec2> && std::is_standard_layout_v<Vec2>, "Vec2 must be trivial POD for MinGW x64 RAX return ABI");

struct Vec4 {
    float x;
    float y;
    float z;
    float w;
};
static_assert(sizeof(Vec4) == 16 && std::is_trivial_v<Vec4> && std::is_standard_layout_v<Vec4>, "Vec4 must be trivial POD");

struct ImGuiApi {
    bool(__fastcall* begin)(const char* name, bool* pOpen, int flags) = nullptr;
    void(__fastcall* end)() = nullptr;
    bool(__fastcall* button)(const char* label, const Vec2* size) = nullptr;
    void(__fastcall* same_line)(float offsetFromStartX, float spacing) = nullptr;
    void(__fastcall* begin_disabled)(bool disabled) = nullptr;
    void(__fastcall* end_disabled)() = nullptr;
    void(__cdecl* text_colored)(const Vec4* col, const char* fmt, ...) = nullptr;
    void(__fastcall* push_style_color_u32)(int idx, uint32_t col) = nullptr;
    void(__fastcall* pop_style_color)(int count) = nullptr;
    bool(__fastcall* is_item_hovered)(int flags) = nullptr;
    void(__cdecl* set_tooltip)(const char* fmt, ...) = nullptr;
    void(__fastcall* set_next_window_pos)(const Vec2* pos, int cond, const Vec2* pivot) = nullptr;
    void(__fastcall* set_next_window_size)(const Vec2* size, int cond) = nullptr;
    void(__fastcall* set_next_item_width)(float itemWidth) = nullptr;
    bool(__fastcall* begin_child)(const char* strId, const Vec2* size, int childFlags, int windowFlags) = nullptr;
    void(__fastcall* end_child)() = nullptr;
    void*(__fastcall* get_io)() = nullptr;
    Vec2(__fastcall* calc_text_size)(const char* text, const char* textEnd, bool hideAfterDoubleHash, float wrapWidth) = nullptr;
};

struct CatalogRow {
    std::string id;
    std::string display_name;
    uint8_t cat = 0; // 0=vehicle, 1=attachment, 2=trailer
    double shop_price = 0.0;
    double unscaled_base = 0.0;
    bool is_free = false;
    bool is_owned = false;
    bool is_auto_priced = false;
    bool is_favorite = false;
    bool is_goal = false;
    double sell_refund = 0.0;
    double td_fee = 0.0;

    std::string mod_id;
    std::string mod_name;
    double mass_kg = 0.0;
    double power_kw = 0.0;
    size_t ram_count = 0;
    bool has_container = false;
    bool specs_loaded = false;
};

struct SiteContainersInfo {
    bool valid = false;
    int active_containers = 0;
    int max_containers = 16;
    std::string selected_can_bring_err;
};

struct EconomyPanelContext {
    ImGuiApi imgui{};
    void* user = nullptr;
    bool full_data_populated = false;

    bool use_ru = false;
    bool is_mp = false;
    bool is_host = false;
    bool is_host_sync_active = false;
    bool can_select_shop_item = false;
    double credits = 0.0;

    std::string selected_item_id;
    std::string selected_item_name;
    uint8_t selected_item_cat = 0;
    bool selected_is_mod = false;

    Config effective_cfg;
    Config base_cfg;
    Config local_cfg;
    std::unordered_map<std::string, ItemPriceRule> local_overrides;
    features::RuntimeStatusSnapshot status;
    SiteContainersInfo containers;

    std::vector<CatalogRow> catalog;
    std::vector<profile::HistoryEntry> history;
    profile::PurchasePlan plan;
    bool prefs_available = false;
    bool history_available = false;

    bool ledger_loaded = false;
    bool ledger_tampered = false;
    size_t ledger_entry_count = 0;
    double portfolio_paid_total = 0.0;
    double portfolio_refund_total = 0.0;
    size_t owned_mod_vehicles = 0;
    size_t owned_mod_attachments = 0;

    bool show_goal_in_hud = true;
    std::string goal_item_id;

    size_t (*count_deployed)(void* user, const std::string& itemId) = nullptr;
    void (*on_select_shop_item)(void* user, const std::string& itemId, uint8_t cat) = nullptr;
    bool (*on_toggle_favorite)(void* user, const std::string& itemId) = nullptr;
    bool (*on_set_goal)(void* user, const std::string& itemId) = nullptr;
    bool (*on_set_show_goal_in_hud)(void* user, bool show) = nullptr;
    bool (*on_set_plan)(void* user, const profile::PurchasePlan& plan) = nullptr;
    bool (*on_apply_settings)(
        void* user,
        const Settings& newSettings,
        const std::unordered_map<std::string, ItemPriceRule>& overrides,
        std::string& statusMsgOut
    ) = nullptr;
    bool (*on_reload_config)(void* user, std::string& statusMsgOut) = nullptr;
    bool (*on_restore_backup)(void* user, bool localFile, std::string& statusMsgOut) = nullptr;
    bool (*on_reset_local)(void* user, std::string& statusMsgOut) = nullptr;
    bool (*on_export_unlisted)(void* user, std::string& statusMsgOut) = nullptr;
};

struct PanelLayoutInput {
    Vec2 disp_size{ 1920.0f, 1080.0f };
    float font_h = 15.0f;
    float max_row_w = 640.0f;
    float header_row_w = 540.0f;
    float presets_row_w = 560.0f;
    bool has_config_banner = false;
    bool pack_picker_open = false;
    bool has_notice = false;
};

struct PanelLayoutMetrics {
    float font_h = 15.0f;
    float scale = 1.0f;
    float frame_pad_x = 9.3f;
    float frame_pad_y = 4.8f;
    float btn_h = 24.6f;
    float item_sp_x = 4.5f;
    float item_sp_y = 6.3f;
    float sp_small = 4.0f;
    float sp_med = 8.0f;
    float sp_wide = 14.0f;
    float row_h = 30.9f;
    float text_row_h = 21.3f;
    float win_pad_x = 8.25f;
    float win_pad_y = 8.25f;
    float scrollbar_w = 16.0f;

    float toggle_margin_x = 16.0f;
    float toggle_top_y = 14.0f;
    float panel_top_y = 60.0f;
    float panel_w = 720.0f;
    float panel_h = 620.0f;

    bool header_wrap = false;
    bool presets_wrap = false;
    float preview_h = 108.0f;
    float settings_child_y = -180.0f; // negative = dynamic fill; positive = guaranteed min height on cramped viewports
    float pack_picker_h = 130.0f;
    float catalog_bottom_h = 145.0f;
    float catalog_list_y = -190.0f;   // negative = dynamic fill; positive = guaranteed min height on cramped viewports
    float plan_list_y = 0.0f;
    float history_list_y = -28.0f;    // negative = dynamic fill; positive = guaranteed min height on cramped viewports
    float portfolio_list_y = 0.0f;    // 0/negative = dynamic fill; positive = guaranteed min height on cramped viewports
    float portfolio_feedback_reserve_h = 28.0f;
};

PanelLayoutMetrics ComputeEconomyPanelLayout(const PanelLayoutInput& in);

bool IsEconomyPanelOpen();
void SetEconomyPanelOpen(bool open);
void SetEconomyActiveTab(int tab);
void RenderEconomyPanelToggleAndWindow(const EconomyPanelContext& ctx);
void ResetUiState();

} // namespace dtme::ui
