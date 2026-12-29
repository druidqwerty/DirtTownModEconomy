#include "economy_ui.h"
#include "shopping.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace dtme::ui {
namespace {

constexpr int kColWindowBg        = 2;
constexpr int kColChildBg         = 3;
constexpr int kColBorder          = 5;

constexpr int kCondAlways         = 1;
constexpr int kCondFirstUseEver   = 4;
constexpr int kHoveredAllowDis    = 1 << 10;

constexpr int kToggleWinFlags =
    (1 << 0)  | // NoTitleBar
    (1 << 1)  | // NoResize
    (1 << 2)  | // NoMove
    (1 << 3)  | // NoScrollbar
    (1 << 6)  | // AlwaysAutoResize
    (1 << 8)  | // NoSavedSettings
    (1 << 12);  // NoFocusOnAppearing

constexpr int kChildFlagsBorders = 1 << 0;  // ImGuiChildFlags_Borders
constexpr int kWindowFlagsHScroll = 1 << 11; // ImGuiWindowFlags_HorizontalScrollbar

constexpr int kMainPanelFlags =
    (1 << 0)  | // NoTitleBar (custom compact header with close button; resizable by user)
    (1 << 8)  | // NoSavedSettings
    kWindowFlagsHScroll | // Safety horizontal scrollbar only if user shrinks window narrower than content
    (1 << 12);  // NoFocusOnAppearing

float ClampFloat(float v, float lo, float hi) {
    if (!std::isfinite(v)) {
        return lo;
    }
    return (std::max)(lo, (std::min)(hi, v));
}

size_t CountVisibleUtf8Codepoints(const char* text) {
    if (!text) {
        return 0;
    }
    size_t count = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != 0; ++p) {
        if (p[0] == '#' && p[1] == '#') {
            break;
        }
        if ((*p & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

Vec2 MeasureText(const ImGuiApi& ui, const char* text, float fallbackFontH = 15.0f) {
    if (!text || text[0] == '\0') {
        return Vec2{ 0.0f, fallbackFontH };
    }
    if (ui.calc_text_size) {
        const Vec2 sz = ui.calc_text_size(text, nullptr, true, -1.0f);
        if (std::isfinite(sz.x) && std::isfinite(sz.y) && sz.x >= 0.0f && sz.y >= 6.0f) {
            return sz;
        }
    }
    const float cp = static_cast<float>(CountVisibleUtf8Codepoints(text));
    return Vec2{ cp * fallbackFontH * 0.52f, fallbackFontH };
}

float MeasureFontHeight(const ImGuiApi& ui) {
    const Vec2 sz = MeasureText(ui, "Ag", 15.0f);
    return ClampFloat(sz.y, 10.0f, 64.0f);
}

float MeasureBtnW(const ImGuiApi& ui, const char* label, const PanelLayoutMetrics& m) {
    const float tw = MeasureText(ui, label, m.font_h).x;
    return tw + m.frame_pad_x * 2.15f;
}

uint32_t PackCol(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return static_cast<uint32_t>(r) |
           (static_cast<uint32_t>(g) << 8) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(a) << 24);
}

std::string FmtCr(double v) {
    if (!std::isfinite(v)) {
        return "0";
    }
    const bool neg = (v < 0.0);
    const long long iv = static_cast<long long>(std::llround(std::fabs(v)));
    std::string raw = std::to_string(iv);
    std::string grouped;
    grouped.reserve(raw.size() + raw.size() / 3 + 1);
    if (neg && iv > 0) {
        grouped.push_back('-');
    }
    for (size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && ((raw.size() - i) % 3) == 0) {
            grouped.push_back(',');
        }
        grouped.push_back(raw[i]);
    }
    return grouped;
}

std::string TruncUtf8(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) {
        return s;
    }
    if (maxBytes <= 3) {
        return s.substr(0, maxBytes);
    }
    size_t cut = maxBytes - 3;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    return s.substr(0, cut) + "...";
}

char FirstAsciiUpper(const std::string& s) {
    for (unsigned char ch : s) {
        if (ch >= 'a' && ch <= 'z') {
            return static_cast<char>(ch - 'a' + 'A');
        }
        if (ch >= 'A' && ch <= 'Z') {
            return static_cast<char>(ch);
        }
    }
    return 0;
}

bool MatchesAlphaGroup(const std::string& name, int group) {
    if (group == 0) {
        return true;
    }
    const char c = FirstAsciiUpper(name);
    switch (group) {
        case 1: return (c >= 'A' && c <= 'C');
        case 2: return (c >= 'D' && c <= 'G');
        case 3: return (c >= 'H' && c <= 'L');
        case 4: return (c >= 'M' && c <= 'P');
        case 5: return (c >= 'Q' && c <= 'Z') || c == 0;
        default: return true;
    }
}

struct PanelState {
    bool open = false;
    int activeTab = 0; // 0=Settings, 1=Catalog, 2=History, 3=Portfolio, 4=Plan

    // Settings draft state
    bool draftInitialized = false;
    bool draftDirty = false;
    Settings draftSettings{};
    std::unordered_map<std::string, ItemPriceRule> draftOverrides;
    std::string feedbackMsg;
    bool feedbackIsError = false;

    // Catalog filters & sub-panel
    int statusFilter = 0;   // 0=All, 1=Unowned, 2=Owned, 3=Affordable, 4=Favorites
    int catFilter = 0;      // 0=All, 1=Vehicles, 2=Trailers, 3=Attachments
    int priceFilter = 0;    // 0=All, 1=<25k, 2=25k-150k, 3=150k-400k, 4=400k+
    int alphaFilter = 0;    // 0=All, 1=A-C, 2=D-G, 3=H-L, 4=M-P, 5=Q-Z/#
    int sortMode = 0;       // 0=Default, 1=PriceAsc, 2=PriceDesc, 3=Name
    bool packPickerOpen = false;
    std::string selectedModId;
    int bottomPaneMode = 0; // 0=Pack Bundle (B2), 1=Compare A vs B (E1)
    std::string compareIdA;
    std::string compareIdB;

    profile::HistoryFilter historyFilter;
    enum class Notice { None, WriteFailed, PlanFull, InvalidQuote, NothingNew, BatchAdded };
    Notice notice = Notice::None;
    size_t added = 0;
    bool clearPlanArmed = false;

    // Dynamic viewport / DPI / language tracking so user manual drag/resize is preserved
    bool hasInitialLayout = false;
    float lastDispW = 0.0f;
    float lastDispH = 0.0f;
    float lastFontH = 0.0f;
    bool lastUseRu = false;
};

PanelState g_ui{};

const Vec4 kColWhite  { 0.94f, 0.95f, 0.98f, 1.0f };
const Vec4 kColMuted  { 0.68f, 0.72f, 0.78f, 1.0f };
const Vec4 kColCyan   { 0.42f, 0.88f, 1.00f, 1.0f };
const Vec4 kColGreen  { 0.36f, 0.90f, 0.50f, 1.0f };
const Vec4 kColYellow { 1.00f, 0.82f, 0.28f, 1.0f };
const Vec4 kColRed    { 1.00f, 0.38f, 0.34f, 1.0f };
const Vec4 kColGold   { 1.00f, 0.84f, 0.35f, 1.0f };

bool StyledButton(
    const ImGuiApi& ui,
    const char* label,
    uint32_t colN,
    uint32_t colH,
    uint32_t colA,
    float w = 0.0f,
    float h = 0.0f
) {
    ui.push_style_color_u32(kColButton, colN);
    ui.push_style_color_u32(kColButtonHovered, colH);
    ui.push_style_color_u32(kColButtonActive, colA);
    const Vec2 sz{ w, h };
    const bool clicked = ui.button(label, &sz);
    ui.pop_style_color(3);
    return clicked;
}

bool ChipButton(const ImGuiApi& ui, const char* label, bool active, float w = 0.0f) {
    if (active) {
        return StyledButton(ui, label, PackCol(38, 124, 168, 240), PackCol(52, 148, 196, 250), PackCol(28, 96, 134, 255), w, 0.0f);
    }
    return StyledButton(ui, label, PackCol(42, 48, 60, 220), PackCol(60, 70, 86, 240), PackCol(32, 38, 48, 255), w, 0.0f);
}

void SyncDraftFromContext(const EconomyPanelContext& ctx, bool force) {
    if (!force && g_ui.draftInitialized && g_ui.draftDirty) {
        return;
    }
    g_ui.draftSettings = ctx.local_cfg.settings;
    g_ui.draftOverrides = ctx.local_overrides;
    g_ui.draftInitialized = true;
    g_ui.draftDirty = false;
}

const CatalogRow* FindRowById(const std::vector<CatalogRow>& rows, const std::string& id) {
    if (id.empty()) {
        return nullptr;
    }
    for (const CatalogRow& r : rows) {
        if (r.id == id) {
            return &r;
        }
    }
    return nullptr;
}

using Notice = PanelState::Notice;

void PreferenceResult(bool saved) {
    g_ui.notice = saved ? Notice::None : Notice::WriteFailed;
}

bool SavePlan(const EconomyPanelContext& ctx, const profile::PurchasePlan& updated) {
    g_ui.clearPlanArmed = false;
    const bool saved = ctx.prefs_available && ctx.on_set_plan && ctx.on_set_plan(ctx.user, updated);
    PreferenceResult(saved);
    return saved;
}

void TogglePlanItem(const EconomyPanelContext& ctx, const CatalogRow& row) {
    auto plan = ctx.plan;
    const auto it = std::find(plan.item_ids.begin(), plan.item_ids.end(), row.id);
    if (it != plan.item_ids.end()) {
        plan.item_ids.erase(it);
    } else if (row.is_owned || row.is_free) {
        return;
    } else if (plan.item_ids.size() >= profile::kMaxPlanItems) {
        g_ui.notice = Notice::PlanFull;
        return;
    } else {
        plan.item_ids.push_back(row.id);
    }
    SavePlan(ctx, plan);
}

void AddPlanBatch(const EconomyPanelContext& ctx, const std::string& modId) {
    g_ui.clearPlanArmed = false;
    auto plan = ctx.plan;
    switch (AddToPlan(plan, ctx.catalog, modId)) {
        case PlanAddResult::Added:
            if (SavePlan(ctx, plan)) {
                g_ui.added = plan.item_ids.size() - ctx.plan.item_ids.size();
                g_ui.notice = Notice::BatchAdded;
            }
            break;
        case PlanAddResult::NothingNew: g_ui.notice = Notice::NothingNew; break;
        case PlanAddResult::Full: g_ui.notice = Notice::PlanFull; break;
        case PlanAddResult::Invalid: g_ui.notice = Notice::InvalidQuote; break;
    }
}

void RenderPreferenceNotice(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    if (!ctx.prefs_available) {
        ui.text_colored(&kColYellow, "%s", ru ? "Личные настройки недоступны. Проверьте mod_economy_prefs.toml."
                                             : "Preferences unavailable. Check mod_economy_prefs.toml.");
        return;
    }
    if (g_ui.notice == Notice::None) return;
    switch (g_ui.notice) {
        case Notice::WriteFailed:
            ui.text_colored(&kColRed, "%s", ru ? "Не удалось сохранить настройки. Изменение отменено." : "Could not save preferences. Change rolled back.");
            break;
        case Notice::PlanFull:
            ui.text_colored(&kColYellow, ru ? "В плане максимум %zu позиций. Ничего не добавлено." : "Plan limit: %zu items. Nothing added.", profile::kMaxPlanItems);
            break;
        case Notice::InvalidQuote:
            ui.text_colored(&kColYellow, "%s", ru ? "Некорректная позиция в магазине. План не изменён." : "Invalid shop entry. Plan unchanged.");
            break;
        case Notice::NothingNew:
            ui.text_colored(&kColMuted, "%s", ru ? "Новых платных позиций для плана нет." : "No new paid items to add.");
            break;
        case Notice::BatchAdded:
            ui.text_colored(&kColGreen, ru ? "В план добавлено: %zu. Покупок не совершено." : "Added to plan: %zu. Nothing purchased.", g_ui.added);
            break;
        case Notice::None: break;
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, "OK##notice", false)) g_ui.notice = Notice::None;
}

void RenderSettingsTab(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m, float valColX) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    const bool clientReadOnly = (ctx.is_mp && !ctx.is_host && ctx.is_host_sync_active);

    SyncDraftFromContext(ctx, false);

    // ------------------------------------------------------------------------
    // A5: Config Health & Recovery Banner
    // ------------------------------------------------------------------------
    if (ctx.status.config_health.HasAnyIssue()) {
        const ConfigHealth& h = ctx.status.config_health;
        ui.text_colored(
            &kColYellow,
            "%s",
            ru ? "! Обнаружена ошибка конфигурации (экономика защищена через резервную копию .bak)"
               : "! Config parse issue detected (protected via .bak fallback)"
        );
        if (!h.main_parse_ok) {
            ui.text_colored(
                &kColRed,
                "mod_shop_prices.toml: %s%s",
                h.main_error.c_str(),
                h.main_used_backup ? (ru ? " [загружен .bak]" : " [loaded .bak]") : ""
            );
        }
        if (!h.local_parse_ok) {
            ui.text_colored(
                &kColRed,
                "mod_shop_prices.local.toml: %s%s",
                h.local_error.c_str(),
                h.local_used_backup ? (ru ? " [загружен .bak]" : " [loaded .bak]") : ""
            );
        }
        bool anyBannerBtn = false;
        if (!h.main_parse_ok && h.main_backup_exists && ctx.on_restore_backup) {
            if (StyledButton(ui, ru ? "Восстановить main из .bak##rst_m" : "Restore main .bak##rst_m",
                             PackCol(168, 112, 24, 240), PackCol(198, 134, 34, 250), PackCol(138, 90, 16, 255))) {
                std::string msg;
                const bool ok = ctx.on_restore_backup(ctx.user, false, msg);
                g_ui.feedbackMsg = msg;
                g_ui.feedbackIsError = !ok;
                if (ok) {
                    g_ui.draftDirty = false;
                    g_ui.draftInitialized = false;
                }
            }
            anyBannerBtn = true;
        }
        if (!h.local_parse_ok && h.local_backup_exists && ctx.on_restore_backup) {
            if (anyBannerBtn) {
                ui.same_line(0.0f, m.sp_med);
            }
            if (StyledButton(ui, ru ? "Восстановить local из .bak##rst_l" : "Restore local .bak##rst_l",
                             PackCol(168, 112, 24, 240), PackCol(198, 134, 34, 250), PackCol(138, 90, 16, 255))) {
                std::string msg;
                const bool ok = ctx.on_restore_backup(ctx.user, true, msg);
                g_ui.feedbackMsg = msg;
                g_ui.feedbackIsError = !ok;
                if (ok) {
                    g_ui.draftDirty = false;
                    g_ui.draftInitialized = false;
                }
            }
            anyBannerBtn = true;
        }
        if (!h.local_parse_ok && ctx.on_reset_local) {
            if (anyBannerBtn) {
                ui.same_line(0.0f, m.sp_med);
            }
            if (StyledButton(ui, ru ? "Сбросить .local.toml##rst_del" : "Reset .local.toml##rst_del",
                             PackCol(150, 44, 44, 240), PackCol(182, 58, 58, 250), PackCol(120, 32, 32, 255))) {
                std::string msg;
                const bool ok = ctx.on_reset_local(ctx.user, msg);
                g_ui.feedbackMsg = msg;
                g_ui.feedbackIsError = !ok;
                if (ok) {
                    g_ui.draftDirty = false;
                    g_ui.draftInitialized = false;
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // Co-op Client Read-Only View
    // ------------------------------------------------------------------------
    if (clientReadOnly) {
        const Settings& hs = ctx.effective_cfg.settings;
        ui.text_colored(
            &kColCyan,
            "%s (0x7E v%u)",
            ru ? "Кооп-клиент: действуют синхронизированные правила хоста (только чтение)"
               : "Co-op Client: Host-synchronized economy rules active (read-only)",
            static_cast<unsigned>(ctx.status.host_sync_proto_ver)
        );
        ui.text_colored(
            &kColWhite,
            ru ? "Множитель: %.2fx | Техника: %.0f%% | Прицепы: %.0f%% | Обвесы: %.0f%%"
               : "Multiplier: %.2fx | Vehicles: %.0f%% | Trailers: %.0f%% | Attachments: %.0f%%",
            hs.price_multiplier, hs.vehicle_price_percent, hs.trailer_price_percent, hs.attachment_price_percent
        );
        ui.text_colored(
            &kColWhite,
            ru ? "Продажа: %s (%.0f%%) | Тест-драйв: %s (%dс, %.1f%%, зачёт: %s)"
               : "Sell: %s (%.0f%%) | Test Drive: %s (%ds, %.1f%%, credit: %s)",
            hs.allow_sell_mod_items ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"),
            hs.sell_refund_percent,
            hs.allow_test_drive ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"),
            hs.test_drive_duration_sec,
            hs.test_drive_fee_percent,
            hs.test_drive_credit_on_buy ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")
        );

        ui.text_colored(&kColMuted, "%s", ru ? "Локальные настройки клиента:" : "Local client preferences:");
        ui.text_colored(&kColWhite, "%s", ru ? "Язык:" : "Language:");
        ui.same_line(0.0f, m.sp_med);
        auto setLangClient = [&](const char* code) {
            g_ui.draftSettings.language = code;
            if (ctx.on_apply_settings) {
                std::string msg;
                const bool ok = ctx.on_apply_settings(ctx.user, g_ui.draftSettings, g_ui.draftOverrides, msg);
                g_ui.feedbackMsg = msg;
                g_ui.feedbackIsError = !ok;
            }
        };
        if (ChipButton(ui, "auto##cl_la", g_ui.draftSettings.language == "auto")) setLangClient("auto");
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "EN##cl_len", g_ui.draftSettings.language == "en")) setLangClient("en");
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "RU##cl_lru", g_ui.draftSettings.language == "ru")) setLangClient("ru");
        ui.same_line(0.0f, m.sp_wide);
        if (ChipButton(ui, ru ? (ctx.show_goal_in_hud ? "Цель в HUD: ВКЛ##cl_gh" : "Цель в HUD: ВЫКЛ##cl_gh")
                              : (ctx.show_goal_in_hud ? "Goal HUD: ON##cl_gh" : "Goal HUD: OFF##cl_gh"),
                       ctx.show_goal_in_hud)) {
            if (ctx.on_set_show_goal_in_hud) {
                PreferenceResult(ctx.on_set_show_goal_in_hud(ctx.user, !ctx.show_goal_in_hud));
            }
        }
        if (!g_ui.feedbackMsg.empty()) {
            ui.text_colored(g_ui.feedbackIsError ? &kColRed : &kColGreen, "%s", g_ui.feedbackMsg.c_str());
        }
        return;
    }

    // ------------------------------------------------------------------------
    // SP / Host Editable Settings (A1 + A3 + A2 + A4)
    // ------------------------------------------------------------------------
    Settings& ds = g_ui.draftSettings;

    // A3: Presets row (wraps automatically onto second line only on cramped viewports)
    ui.text_colored(&kColCyan, "%s", ru ? "Пресеты сложности (1 клик):" : "Difficulty Presets (1-click):");
    if (!m.presets_wrap) {
        ui.same_line(0.0f, m.sp_med);
    }
    if (StyledButton(ui, ru ? "Лёгкий старт##pre_ez" : "Easy Start##pre_ez",
                     PackCol(38, 118, 72, 230), PackCol(50, 146, 88, 245), PackCol(28, 92, 54, 255))) {
        ApplyEconomyPreset(ds, EconomyPresetId::EasyStart);
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_small);
    if (StyledButton(ui, ru ? "Стандарт##pre_st" : "Standard##pre_st",
                     PackCol(42, 102, 148, 230), PackCol(56, 126, 178, 245), PackCol(30, 80, 118, 255))) {
        ApplyEconomyPreset(ds, EconomyPresetId::Standard);
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_small);
    if (StyledButton(ui, ru ? "Хардкор##pre_hc" : "Hardcore##pre_hc",
                     PackCol(156, 62, 42, 230), PackCol(186, 78, 54, 245), PackCol(124, 46, 30, 255))) {
        ApplyEconomyPreset(ds, EconomyPresetId::Hardcore);
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_small);
    if (StyledButton(ui, ru ? "Беспл. обвесы##pre_fa" : "Free Attach.##pre_fa",
                     PackCol(92, 74, 146, 230), PackCol(114, 92, 176, 245), PackCol(70, 54, 118, 255))) {
        ApplyEconomyPreset(ds, EconomyPresetId::FreeAttachments);
        g_ui.draftDirty = true;
    }

    // Dynamic uniform widths for aligned stepper/toggle columns
    const float stepBtnW = (std::max)(
        (std::max)(MeasureBtnW(ui, "-0.05", m), MeasureBtnW(ui, "+0.05", m)),
        (std::max)(MeasureBtnW(ui, "-10%", m), MeasureBtnW(ui, "+10%", m))
    );
    const float toggleBtnW = (std::max)(
        MeasureBtnW(ui, ru ? "ВКЛ" : "ON", m),
        MeasureBtnW(ui, ru ? "ВЫКЛ" : "OFF", m)
    );
    const float smallStepW = (std::max)(MeasureBtnW(ui, "-5%", m), MeasureBtnW(ui, "+5%", m));
    const float tinyStepW  = (std::max)(MeasureBtnW(ui, "-1%", m), MeasureBtnW(ui, "+1%", m));

    // Main settings child area (fills remaining space dynamically above Preview + Action buttons,
    // or uses a guaranteed minimum height on cramped viewports so it never collapses to 4px)
    const bool hasChild = (ui.begin_child && ui.end_child);
    bool settingsChildVis = true;
    if (hasChild) {
        const Vec2 childSz{ 0.0f, m.settings_child_y };
        settingsChildVis = ui.begin_child("##dtme_settings_scroll", &childSz, kChildFlagsBorders, kWindowFlagsHScroll);
    }
    if (settingsChildVis) {

    // Row 1: Global multiplier
    ui.text_colored(&kColWhite, ru ? "Множитель цен: %.2fx" : "Price Multiplier: %.2fx", ds.price_multiplier);
    ui.same_line(valColX, 0.0f);
    if (ChipButton(ui, "-0.05##m_dn", false, stepBtnW)) {
        ds.price_multiplier = (std::max)(0.10, std::round((ds.price_multiplier - 0.05) * 100.0) / 100.0);
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "+0.05##m_up", false, stepBtnW)) {
        ds.price_multiplier = (std::min)(5.00, std::round((ds.price_multiplier + 0.05) * 100.0) / 100.0);
        g_ui.draftDirty = true;
    }
    static constexpr double kMultPresets[] = { 0.5, 0.75, 1.0, 1.5, 2.0 };
    for (size_t pi = 0; pi < sizeof(kMultPresets) / sizeof(kMultPresets[0]); ++pi) {
        ui.same_line(0.0f, pi == 0 ? m.sp_med : m.sp_small);
        const double presetM = kMultPresets[pi];
        char b[32]{};
        _snprintf_s(b, sizeof(b), _TRUNCATE, "%.2gx##m_%.0f", presetM, presetM * 100.0);
        if (ChipButton(ui, b, std::fabs(ds.price_multiplier - presetM) < 0.005)) {
            ds.price_multiplier = presetM;
            g_ui.draftDirty = true;
        }
    }

    // Row 2..4: Category percentages
    auto renderPctRow = [&](const char* labelRu, const char* labelEn, const char* idTag, double& pct) {
        ui.text_colored(&kColWhite, "%s: %.0f%%", ru ? labelRu : labelEn, pct);
        ui.same_line(valColX, 0.0f);
        char bDn[32]{}, bUp[32]{}, b0[32]{}, b100[32]{};
        _snprintf_s(bDn, sizeof(bDn), _TRUNCATE, "-10%%##%s_d", idTag);
        _snprintf_s(bUp, sizeof(bUp), _TRUNCATE, "+10%%##%s_u", idTag);
        _snprintf_s(b0,  sizeof(b0),  _TRUNCATE, "%s##%s_0", ru ? "0% (беспл.)" : "0% (free)", idTag);
        _snprintf_s(b100, sizeof(b100), _TRUNCATE, "100%%##%s_1", idTag);
        if (ChipButton(ui, bDn, false, stepBtnW)) { pct = (std::max)(0.0, std::round(pct - 10.0)); g_ui.draftDirty = true; }
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, bUp, false, stepBtnW)) { pct = (std::min)(500.0, std::round(pct + 10.0)); g_ui.draftDirty = true; }
        ui.same_line(0.0f, m.sp_med);
        if (ChipButton(ui, b0, pct <= 0.0)) { pct = 0.0; g_ui.draftDirty = true; }
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, b100, std::fabs(pct - 100.0) < 0.5)) { pct = 100.0; g_ui.draftDirty = true; }
    };
    renderPctRow("Техника", "Vehicles", "veh", ds.vehicle_price_percent);
    renderPctRow("Прицепы", "Trailers", "trl", ds.trailer_price_percent);
    renderPctRow("Обвесы", "Attachments", "att", ds.attachment_price_percent);

    // Row 5: Sell settings
    ui.text_colored(&kColWhite, ru ? "Продажа модов: %.0f%%" : "Sell Mod Items: %.0f%%", ds.sell_refund_percent);
    ui.same_line(valColX, 0.0f);
    if (ChipButton(ui, ds.allow_sell_mod_items ? (ru ? "ВКЛ##sell_t" : "ON##sell_t") : (ru ? "ВЫКЛ##sell_t" : "OFF##sell_t"), ds.allow_sell_mod_items, toggleBtnW)) {
        ds.allow_sell_mod_items = !ds.allow_sell_mod_items;
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, "-5%##sr_d", false, smallStepW)) { ds.sell_refund_percent = (std::max)(0.0, std::round(ds.sell_refund_percent - 5.0)); g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "+5%##sr_u", false, smallStepW)) { ds.sell_refund_percent = (std::min)(95.0, std::round(ds.sell_refund_percent + 5.0)); g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, "80%##sr_80", std::fabs(ds.sell_refund_percent - 80.0) < 0.5)) { ds.sell_refund_percent = 80.0; g_ui.draftDirty = true; }

    // Row 6: Test Drive settings
    ui.text_colored(&kColWhite, ru ? "Тест-драйв: %dс / %.1f%%" : "Test Drive: %ds / %.1f%%", ds.test_drive_duration_sec, ds.test_drive_fee_percent);
    ui.same_line(valColX, 0.0f);
    if (ChipButton(ui, ds.allow_test_drive ? (ru ? "ВКЛ##td_t" : "ON##td_t") : (ru ? "ВЫКЛ##td_t" : "OFF##td_t"), ds.allow_test_drive, toggleBtnW)) {
        ds.allow_test_drive = !ds.allow_test_drive;
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_med);
    for (int dSec : { 60, 120, 180, 300 }) {
        char b[24]{};
        _snprintf_s(b, sizeof(b), _TRUNCATE, "%d%s##td_%d", dSec / 60, ru ? "м" : "m", dSec);
        if (ChipButton(ui, b, ds.test_drive_duration_sec == dSec)) {
            ds.test_drive_duration_sec = dSec;
            g_ui.draftDirty = true;
        }
        ui.same_line(0.0f, m.sp_small);
    }
    if (ChipButton(ui, "-1%##tf_d", false, tinyStepW)) { ds.test_drive_fee_percent = (std::max)(0.0, std::round((ds.test_drive_fee_percent - 1.0) * 10.0) / 10.0); g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "+1%##tf_u", false, tinyStepW)) { ds.test_drive_fee_percent = (std::min)(50.0, std::round((ds.test_drive_fee_percent + 1.0) * 10.0) / 10.0); g_ui.draftDirty = true; }

    // Row 7: Test Drive credit on buy + Co-op require
    ui.text_colored(&kColWhite, ru ? "Зачёт залога (%.1f%%):" : "Credit TD fee (%.1f%%):", ds.test_drive_fee_percent);
    ui.same_line(valColX, 0.0f);
    if (ChipButton(ui, ds.test_drive_credit_on_buy ? (ru ? "ВКЛ##tdc" : "ON##tdc") : (ru ? "ВЫКЛ##tdc" : "OFF##tdc"), ds.test_drive_credit_on_buy, toggleBtnW)) {
        ds.test_drive_credit_on_buy = !ds.test_drive_credit_on_buy;
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_wide);
    ui.text_colored(&kColWhite, "%s", ru ? "Требовать мод в коопе:" : "Require mod in co-op:");
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ds.require_mod_in_coop ? (ru ? "ВКЛ##reqc" : "ON##reqc") : (ru ? "ВЫКЛ##reqc" : "OFF##reqc"), ds.require_mod_in_coop, toggleBtnW)) {
        ds.require_mod_in_coop = !ds.require_mod_in_coop;
        g_ui.draftDirty = true;
    }

    // Row 8: Language + Auto-price + Goal HUD
    ui.text_colored(&kColWhite, "%s", ru ? "Язык / Автоцена:" : "Language / Auto-price:");
    ui.same_line(valColX, 0.0f);
    if (ChipButton(ui, "auto##la", ds.language == "auto")) { ds.language = "auto"; g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "EN##len", ds.language == "en")) { ds.language = "en"; g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "RU##lru", ds.language == "ru")) { ds.language = "ru"; g_ui.draftDirty = true; }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ds.auto_price_unlisted ? (ru ? "Автоцена: ВКЛ##ap" : "Auto-price: ON##ap") : (ru ? "Автоцена: ВЫКЛ##ap" : "Auto-price: OFF##ap"), ds.auto_price_unlisted)) {
        ds.auto_price_unlisted = !ds.auto_price_unlisted;
        g_ui.draftDirty = true;
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ctx.show_goal_in_hud ? (ru ? "Цель в HUD: ВКЛ##gh" : "Goal HUD: ON##gh") : (ru ? "Цель в HUD: ВЫКЛ##gh" : "Goal HUD: OFF##gh"), ctx.show_goal_in_hud)) {
        if (ctx.on_set_show_goal_in_hud) {
            PreferenceResult(ctx.on_set_show_goal_in_hud(ctx.user, !ctx.show_goal_in_hud));
        }
    }

    // ------------------------------------------------------------------------
    // A4: Quick Per-Item Price Override for Selected Mod Item
    // ------------------------------------------------------------------------
    if (ctx.selected_is_mod && !ctx.selected_item_id.empty()) {
        const CatalogRow* selRow = FindRowById(ctx.catalog, ctx.selected_item_id);
        double baseRef = 0.0;
        auto baseRuleIt = ctx.base_cfg.items.find(ctx.selected_item_id);
        if (baseRuleIt != ctx.base_cfg.items.end() && baseRuleIt->second.has_price && !baseRuleIt->second.free && baseRuleIt->second.price > 0.0) {
            baseRef = baseRuleIt->second.price;
        } else if (selRow && selRow->unscaled_base > 0.0) {
            baseRef = selRow->unscaled_base;
        }
        auto ovIt = g_ui.draftOverrides.find(ctx.selected_item_id);
        const bool hasOv = (ovIt != g_ui.draftOverrides.end());
        const bool isFreeOv = hasOv && ovIt->second.free;
        double curItemBase = (hasOv && ovIt->second.has_price && ovIt->second.price > 0.0)
            ? ovIt->second.price
            : baseRef;

        ui.text_colored(
            &kColGold,
            ru ? "Выбрано в магазине: %s (база: %s кр%s)"
               : "Selected in shop: %s (base: %s cr%s)",
            TruncUtf8(ctx.selected_item_name.empty() ? ctx.selected_item_id : ctx.selected_item_name, 38).c_str(),
            isFreeOv ? (ru ? "Беспл." : "Free") : FmtCr(curItemBase).c_str(),
            hasOv ? (ru ? ", своя правка" : ", custom") : ""
        );
        auto adjustItem = [&](double factor) {
            double startP = (curItemBase > 0.0) ? curItemBase : 10000.0;
            double nextP = RoundBalancedPrice(startP * factor);
            ItemPriceRule& r = g_ui.draftOverrides[ctx.selected_item_id];
            r.free = false;
            r.has_price = true;
            r.price = nextP;
            g_ui.draftDirty = true;
        };
        if (ChipButton(ui, "-25%##ov_m25", false)) adjustItem(0.75);
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "-10%##ov_m10", false)) adjustItem(0.90);
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "+10%##ov_p10", false)) adjustItem(1.10);
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "+25%##ov_p25", false)) adjustItem(1.25);
        ui.same_line(0.0f, m.sp_med);
        if (ChipButton(ui, isFreeOv ? (ru ? "Сделать платной##ov_fr" : "Make Paid##ov_fr") : (ru ? "Сделать бесплатной##ov_fr" : "Make Free##ov_fr"), isFreeOv)) {
            if (isFreeOv) {
                g_ui.draftOverrides.erase(ctx.selected_item_id);
            } else {
                ItemPriceRule& r = g_ui.draftOverrides[ctx.selected_item_id];
                r.free = true;
                r.has_price = false;
                r.price = 0.0;
            }
            g_ui.draftDirty = true;
        }
        if (hasOv) {
            ui.same_line(0.0f, m.sp_med);
            if (ChipButton(ui, ru ? "Сброс цены##ov_rst" : "Reset Price##ov_rst", false)) {
                g_ui.draftOverrides.erase(ctx.selected_item_id);
                g_ui.draftDirty = true;
            }
        }
    }
    } // settingsChildVis

    if (hasChild) {
        ui.end_child();
    }

    // ------------------------------------------------------------------------
    // A2: Live Price Impact Preview with Calculation Breakdown
    // ------------------------------------------------------------------------
    ui.text_colored(
        &kColCyan,
        "%s",
        ru ? "Предпросмотр влияния настроек на цены (База x Множитель x %Кат -> Итог):"
           : "Live Price Impact Preview (Base x Mult x Cat% -> Final):"
    );

    // Build effective draft Config (base + auto-priced unlisted bases + draftOverrides) so preview reflects A4 & unlisted items accurately
    Config curPreviewCfg = ctx.effective_cfg;
    Config draftPreviewCfg = ctx.base_cfg;
    draftPreviewCfg.settings = ctx.effective_cfg.settings;
    for (const AutoPricedItemInfo& ap : ctx.status.auto_priced_items) {
        if (ap.unscaled_base <= 0.0) continue;
        if (curPreviewCfg.items.find(ap.id) == curPreviewCfg.items.end() && ctx.effective_cfg.settings.auto_price_unlisted) {
            ItemPriceRule r{};
            r.has_price = true;
            r.price = ap.unscaled_base;
            curPreviewCfg.items[ap.id] = r;
        }
        if (draftPreviewCfg.items.find(ap.id) == draftPreviewCfg.items.end() && ds.auto_price_unlisted) {
            ItemPriceRule r{};
            r.has_price = true;
            r.price = ap.unscaled_base;
            draftPreviewCfg.items[ap.id] = r;
        }
    }
    for (const auto& kv : g_ui.draftOverrides) {
        ItemPriceRule& dst = draftPreviewCfg.items[kv.first];
        if (kv.second.free) {
            dst.free = true;
        } else if (kv.second.has_price) {
            dst.free = false;
            dst.has_price = true;
            dst.price = kv.second.price;
        }
    }

    std::vector<const CatalogRow*> samples;
    if (ctx.selected_is_mod) {
        if (const CatalogRow* sel = FindRowById(ctx.catalog, ctx.selected_item_id)) {
            samples.push_back(sel);
        }
    }
    // Pick up to 3 representative anchor items (attachment, mid vehicle, heavy flagship);
    // allow currently-free items that have a positive unscaled_base (e.g. Free Attachments preset).
    const CatalogRow* bestAtt = nullptr;
    const CatalogRow* bestMidVeh = nullptr;
    const CatalogRow* bestHeavyVeh = nullptr;
    for (const CatalogRow& r : ctx.catalog) {
        if (r.unscaled_base <= 0.0) continue;
        if (r.cat == 1 && (!bestAtt || std::fabs(r.unscaled_base - 8000.0) < std::fabs(bestAtt->unscaled_base - 8000.0))) {
            bestAtt = &r;
        } else if (r.cat == 0 && r.unscaled_base >= 80000.0 && r.unscaled_base <= 250000.0 &&
                   (!bestMidVeh || std::fabs(r.unscaled_base - 160000.0) < std::fabs(bestMidVeh->unscaled_base - 160000.0))) {
            bestMidVeh = &r;
        } else if (r.cat == 0 && (!bestHeavyVeh || r.unscaled_base > bestHeavyVeh->unscaled_base)) {
            bestHeavyVeh = &r;
        }
    }
    auto addUniqueSample = [&](const CatalogRow* r) {
        if (!r || samples.size() >= 4) return;
        for (const CatalogRow* ex : samples) {
            if (ex->id == r->id) return;
        }
        samples.push_back(r);
    };
    addUniqueSample(bestAtt);
    addUniqueSample(bestMidVeh);
    addUniqueSample(bestHeavyVeh);

    bool previewChildVis = true;
    if (hasChild) {
        const Vec2 prevSz{ 0.0f, m.preview_h };
        previewChildVis = ui.begin_child("##dtme_preview_box", &prevSz, kChildFlagsBorders, kWindowFlagsHScroll);
    }
    if (previewChildVis) {
    if (samples.empty()) {
        ui.text_colored(&kColMuted, "%s", ru ? "Нет модовых позиций для предпросмотра." : "No modded items to preview.");
    } else {
        for (const CatalogRow* r : samples) {
            const PricePreviewBreakdown curPv = ComputePricePreview(curPreviewCfg, ctx.effective_cfg.settings, r->id, r->cat);
            const PricePreviewBreakdown newPv = ComputePricePreview(draftPreviewCfg, ds, r->id, r->cat);
            const double curP = curPv.is_free_now ? 0.0 : curPv.cur_price;
            const double newP = newPv.is_free_new ? 0.0 : newPv.new_price;
            const bool changed = std::fabs(newP - curP) >= 1.0 || curPv.is_free_now != newPv.is_free_new;
            const Vec4& rowCol = changed ? (newP > curP ? kColYellow : kColGreen) : kColWhite;

            char line[320]{};
            if (newPv.is_free_new) {
                _snprintf_s(
                    line, sizeof(line), _TRUNCATE,
                    "%s: %s -> %s",
                    TruncUtf8(r->display_name, 26).c_str(),
                    curPv.is_free_now ? (ru ? "Беспл." : "Free") : FmtCr(curP).c_str(),
                    ru ? "Бесплатно" : "Free"
                );
            } else {
                _snprintf_s(
                    line, sizeof(line), _TRUNCATE,
                    "%s: %s x %.2f x %.0f%% -> %s (%s %s | %s +%s)",
                    TruncUtf8(r->display_name, 22).c_str(),
                    FmtCr(newPv.unscaled_base).c_str(),
                    newPv.new_multiplier,
                    newPv.new_cat_percent,
                    FmtCr(newP).c_str(),
                    ru ? "ТД" : "TD",
                    (r->cat == 1) ? "-" : FmtCr(newPv.new_td_fee).c_str(),
                    ru ? "Прод." : "Sell",
                    FmtCr(newPv.new_sell_refund).c_str()
                );
            }
            ui.text_colored(&rowCol, "%s", line);
        }
    }
    } // previewChildVis
    if (hasChild) {
        ui.end_child();
    }

    // ------------------------------------------------------------------------
    // Action Buttons: Apply & Save, Reload, Reset
    // ------------------------------------------------------------------------
    const uint32_t applyN = g_ui.draftDirty ? PackCol(34, 146, 72, 245) : PackCol(42, 108, 66, 225);
    const uint32_t applyH = g_ui.draftDirty ? PackCol(46, 174, 88, 255) : PackCol(54, 134, 84, 240);
    const uint32_t applyA = PackCol(24, 112, 54, 255);
    if (StyledButton(ui,
                     ru ? (g_ui.draftDirty ? "Применить и сохранить *##btn_apply" : "Применить и сохранить##btn_apply")
                        : (g_ui.draftDirty ? "Apply & Save *##btn_apply" : "Apply & Save##btn_apply"),
                     applyN, applyH, applyA)) {
        if (ctx.on_apply_settings) {
            std::string msg;
            const bool ok = ctx.on_apply_settings(ctx.user, ds, g_ui.draftOverrides, msg);
            g_ui.feedbackMsg = msg;
            g_ui.feedbackIsError = !ok;
            if (ok) {
                g_ui.draftDirty = false;
            }
        }
    }
    ui.same_line(0.0f, m.sp_med);
    if (StyledButton(ui, ru ? "Перечитать с диска##btn_rel" : "Reload from Disk##btn_rel",
                     PackCol(54, 68, 92, 235), PackCol(72, 90, 120, 245), PackCol(40, 52, 72, 255))) {
        if (ctx.on_reload_config) {
            std::string msg;
            const bool ok = ctx.on_reload_config(ctx.user, msg);
            g_ui.feedbackMsg = msg;
            g_ui.feedbackIsError = !ok;
            g_ui.draftDirty = false;
            g_ui.draftInitialized = false;
        }
    }
    ui.same_line(0.0f, m.sp_med);
    if (StyledButton(ui, ru ? "Сбросить к стандарту##btn_rst" : "Reset to Defaults##btn_rst",
                     PackCol(142, 46, 46, 235), PackCol(174, 60, 60, 245), PackCol(114, 34, 34, 255))) {
        if (ctx.on_reset_local) {
            std::string msg;
            const bool ok = ctx.on_reset_local(ctx.user, msg);
            g_ui.feedbackMsg = msg;
            g_ui.feedbackIsError = !ok;
            g_ui.draftDirty = false;
            g_ui.draftInitialized = false;
        }
    }
    if (!g_ui.feedbackMsg.empty()) {
        ui.text_colored(g_ui.feedbackIsError ? &kColRed : &kColGreen, "%s", g_ui.feedbackMsg.c_str());
    }
}

void RenderSwapQuote(const EconomyPanelContext& ctx, const CatalogRow& a, const CatalogRow& b) {
    if (a.is_owned == b.is_owned) return;
    const bool ru = ctx.use_ru;
    const auto& from = a.is_owned ? a : b;
    const auto& to = a.is_owned ? b : a;
    const auto& cfg = ctx.effective_cfg.settings;
    const bool enabled = cfg.enabled && cfg.allow_sell_mod_items && cfg.sell_refund_percent > 0.0 && ctx.count_deployed;
    // Scan deployed machines at most once, only for an open comparison of one owned and one paid item.
    const size_t deployed = enabled && !to.is_free && from.sell_refund > 0.0 ? ctx.count_deployed(ctx.user, from.id) : 0;
    const auto quote = EstimateSwap(from, to, ctx.credits, ctx.prefs_available ? ctx.plan.reserve : 0, enabled, deployed);
    const auto& ui = ctx.imgui;
    const char* direction = a.is_owned ? "A -> B" : "B -> A";
    switch (quote.status) {
        case SwapStatus::NotApplicable: break;
        case SwapStatus::Unavailable:
            ui.text_colored(&kColMuted, ru ? "Замена %s: продажа недоступна." : "Swap %s: resale unavailable.", direction);
            break;
        case SwapStatus::Deployed:
            ui.text_colored(&kColYellow, ru ? "Замена %s: сначала верните технику с карты (%zu)." : "Swap %s: return deployed units first (%zu).", direction, deployed);
            break;
        case SwapStatus::Quoted:
            ui.text_colored(quote.shortfall > 0.0 ? &kColGold : &kColGreen,
                            ru ? "Расчёт %s: %s %s кр  |  Не хватает %s: %s кр"
                               : "Estimate %s: %s %s cr  |  Shortfall %s: %s cr",
                            direction, quote.difference < 0.0 ? (ru ? "остаток от продажи" : "surplus") : (ru ? "доплата" : "top-up"),
                            FmtCr(std::fabs(quote.difference)).c_str(),
                            ctx.prefs_available ? (ru ? "с резервом" : "incl. reserve") : (ru ? "без резерва" : "excl. reserve"),
                            FmtCr(std::ceil(quote.shortfall)).c_str());
            break;
    }
}

void RenderCatalogTab(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    const bool hasChild = (ui.begin_child && ui.end_child);

    // Build mod-pack list for filter (B1)
    struct PackAgg {
        std::string modId;
        std::string modName;
        size_t total = 0;
        size_t owned = 0;
    };
    std::map<std::string, PackAgg> packsByKey;
    for (const CatalogRow& r : ctx.catalog) {
        const std::string key = r.mod_id.empty() ? std::string("_other") : r.mod_id;
        PackAgg& agg = packsByKey[key];
        if (agg.modId.empty()) {
            agg.modId = key;
            agg.modName = r.mod_name.empty() ? (ru ? "Прочие моды" : "Other Mods") : r.mod_name;
        }
        ++agg.total;
        if (r.is_owned) {
            ++agg.owned;
        }
    }

    // Filter row 1: Status
    if (ChipButton(ui, ru ? "Все##sf0" : "All##sf0", g_ui.statusFilter == 0)) g_ui.statusFilter = 0;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Некупл.##sf1" : "Unowned##sf1", g_ui.statusFilter == 1)) g_ui.statusFilter = 1;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Мои##sf2" : "Owned##sf2", g_ui.statusFilter == 2)) g_ui.statusFilter = 2;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "По карману##sf3" : "Affordable##sf3", g_ui.statusFilter == 3)) g_ui.statusFilter = 3;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "* Избранное##sf4" : "* Favorites##sf4", g_ui.statusFilter == 4)) g_ui.statusFilter = 4;
    ui.same_line(0.0f, m.sp_wide);

    // Mod-pack filter toggle button
    std::string packBtnLabel;
    if (g_ui.selectedModId.empty()) {
        char buf[64]{};
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, ru ? "Пак: Все (%zu)##pk_tgl" : "Pack: All (%zu)##pk_tgl", packsByKey.size());
        packBtnLabel = buf;
    } else {
        auto it = packsByKey.find(g_ui.selectedModId);
        const std::string nm = (it != packsByKey.end()) ? it->second.modName : g_ui.selectedModId;
        packBtnLabel = (ru ? "Пак: " : "Pack: ") + TruncUtf8(nm, 24) + "##pk_tgl";
    }
    if (ChipButton(ui, packBtnLabel.c_str(), g_ui.packPickerOpen || !g_ui.selectedModId.empty())) {
        g_ui.packPickerOpen = !g_ui.packPickerOpen;
    }
    if (!g_ui.selectedModId.empty()) {
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, "X##pk_clr", false)) {
            g_ui.selectedModId.clear();
            g_ui.packPickerOpen = false;
        }
    }

    // Filter row 2: Category + Price range
    if (ChipButton(ui, ru ? "Все кат.##cf0" : "All Cat##cf0", g_ui.catFilter == 0)) g_ui.catFilter = 0;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Техника##cf1" : "Vehicles##cf1", g_ui.catFilter == 1)) g_ui.catFilter = 1;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Прицепы##cf2" : "Trailers##cf2", g_ui.catFilter == 2)) g_ui.catFilter = 2;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Обвесы##cf3" : "Attach.##cf3", g_ui.catFilter == 3)) g_ui.catFilter = 3;
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "Цена:Все##pf0" : "Price:All##pf0", g_ui.priceFilter == 0)) g_ui.priceFilter = 0;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "<25k##pf1", g_ui.priceFilter == 1)) g_ui.priceFilter = 1;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "25-150k##pf2", g_ui.priceFilter == 2)) g_ui.priceFilter = 2;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "150-400k##pf3", g_ui.priceFilter == 3)) g_ui.priceFilter = 3;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, "400k+##pf4", g_ui.priceFilter == 4)) g_ui.priceFilter = 4;

    // Filter row 3: Alphabet quick filter + Sort
    const char* alphaLabels[6] = { "A-Z", "A-C", "D-G", "H-L", "M-P", "Q-Z" };
    for (int i = 0; i < 6; ++i) {
        char b[24]{};
        _snprintf_s(b, sizeof(b), _TRUNCATE, "%s##af%d", alphaLabels[i], i);
        if (ChipButton(ui, b, g_ui.alphaFilter == i)) g_ui.alphaFilter = i;
        if (i < 5) {
            ui.same_line(0.0f, m.sp_small);
        }
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "Станд.##so0" : "Def.##so0", g_ui.sortMode == 0)) g_ui.sortMode = 0;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Цена^##so1" : "Price^##so1", g_ui.sortMode == 1)) g_ui.sortMode = 1;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Ценаv##so2" : "Pricev##so2", g_ui.sortMode == 2)) g_ui.sortMode = 2;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Имя##so3" : "Name##so3", g_ui.sortMode == 3)) g_ui.sortMode = 3;

    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "Сбросить##catalog_reset" : "Reset##catalog_reset", false)) {
        g_ui.statusFilter = g_ui.catFilter = g_ui.priceFilter = g_ui.alphaFilter = g_ui.sortMode = 0;
        g_ui.packPickerOpen = false;
        g_ui.selectedModId.clear();
    }

    // Collapsible Mod-Pack picker drawer
    if (g_ui.packPickerOpen) {
        bool pkChildVis = true;
        if (hasChild) {
            const Vec2 pkSz{ 0.0f, m.pack_picker_h };
            pkChildVis = ui.begin_child("##dtme_pack_picker", &pkSz, kChildFlagsBorders, 0);
        }
        if (pkChildVis) {
        if (ChipButton(ui, ru ? "Показать все мод-паки##pk_all" : "Show all mod packs##pk_all", g_ui.selectedModId.empty())) {
            g_ui.selectedModId.clear();
            g_ui.packPickerOpen = false;
        }
        std::vector<const PackAgg*> sortedPacks;
        sortedPacks.reserve(packsByKey.size());
        for (const auto& kv : packsByKey) {
            sortedPacks.push_back(&kv.second);
        }
        std::sort(sortedPacks.begin(), sortedPacks.end(), [](const PackAgg* a, const PackAgg* b) {
            return a->modName < b->modName;
        });
        for (const PackAgg* p : sortedPacks) {
            char buf[256]{};
            _snprintf_s(
                buf, sizeof(buf), _TRUNCATE,
                "%s (%zu/%zu)##pk_%s",
                TruncUtf8(p->modName, 44).c_str(),
                p->owned,
                p->total,
                p->modId.c_str()
            );
            if (ChipButton(ui, buf, g_ui.selectedModId == p->modId)) {
                g_ui.selectedModId = p->modId;
                g_ui.packPickerOpen = false;
            }
        }
        } // pkChildVis
        if (hasChild) {
            ui.end_child();
        }
    }

    // Filter & sort catalog rows
    std::vector<const CatalogRow*> filtered;
    filtered.reserve(ctx.catalog.size());
    for (const CatalogRow& r : ctx.catalog) {
        if (g_ui.statusFilter == 1 && r.is_owned) continue;
        if (g_ui.statusFilter == 2 && !r.is_owned) continue;
        if (g_ui.statusFilter == 3 && (r.is_owned || (!r.is_free && r.shop_price > ctx.credits))) continue;
        if (g_ui.statusFilter == 4 && !r.is_favorite) continue;

        if (g_ui.catFilter == 1 && r.cat != 0) continue;
        if (g_ui.catFilter == 2 && r.cat != 2) continue;
        if (g_ui.catFilter == 3 && r.cat != 1) continue;

        const double p = r.is_free ? 0.0 : r.shop_price;
        if (g_ui.priceFilter == 1 && p >= 25000.0) continue;
        if (g_ui.priceFilter == 2 && (p < 25000.0 || p >= 150000.0)) continue;
        if (g_ui.priceFilter == 3 && (p < 150000.0 || p >= 400000.0)) continue;
        if (g_ui.priceFilter == 4 && p < 400000.0) continue;

        if (!MatchesAlphaGroup(r.display_name, g_ui.alphaFilter)) continue;

        if (!g_ui.selectedModId.empty()) {
            const std::string key = r.mod_id.empty() ? std::string("_other") : r.mod_id;
            if (key != g_ui.selectedModId) continue;
        }
        filtered.push_back(&r);
    }

    if (g_ui.sortMode == 1) {
        std::sort(filtered.begin(), filtered.end(), [](const CatalogRow* a, const CatalogRow* b) {
            const double pa = a->is_free ? 0.0 : a->shop_price;
            const double pb = b->is_free ? 0.0 : b->shop_price;
            if (pa != pb) return pa < pb;
            return a->display_name < b->display_name;
        });
    } else if (g_ui.sortMode == 2) {
        std::sort(filtered.begin(), filtered.end(), [](const CatalogRow* a, const CatalogRow* b) {
            const double pa = a->is_free ? 0.0 : a->shop_price;
            const double pb = b->is_free ? 0.0 : b->shop_price;
            if (pa != pb) return pa > pb;
            return a->display_name < b->display_name;
        });
    } else if (g_ui.sortMode == 3) {
        std::sort(filtered.begin(), filtered.end(), [](const CatalogRow* a, const CatalogRow* b) {
            return a->display_name < b->display_name;
        });
    }

    ui.text_colored(
        &kColMuted,
        ru ? "Найдено: %zu из %zu   |   В плане: %zu   |   Нажмите название, чтобы открыть карточку"
           : "Showing %zu of %zu   |   Planned: %zu   |   Click a name to open its shop card",
        filtered.size(), ctx.catalog.size(), ctx.plan.item_ids.size()
    );

    bool listChildVis = true;
    if (hasChild) {
        const Vec2 listSz{ 0.0f, m.catalog_list_y };
        listChildVis = ui.begin_child("##dtme_catalog_list", &listSz, kChildFlagsBorders, 0);
    }
    if (listChildVis) {
    const float favW  = (std::max)(m.btn_h, MeasureBtnW(ui, "*", m));
    const float goalW = MeasureBtnW(ui, ru ? "Цель" : "Goal", m);
    const float cmpW  = MeasureBtnW(ui, "+AB", m);
    const float planW = MeasureBtnW(ui, ru ? "+План" : "+Plan", m);
    const float rightReserveW = goalW + cmpW + planW + m.sp_small * 3.0f + 1.0f;

    const size_t renderCap = (std::min)(filtered.size(), static_cast<size_t>(1024));
    for (size_t i = 0; i < renderCap; ++i) {
        const CatalogRow* r = filtered[i];
        const bool isSel = (r->id == ctx.selected_item_id);

        // Favorite star button
        char favLbl[160]{};
        _snprintf_s(favLbl, sizeof(favLbl), _TRUNCATE, "%s##fv_%s", r->is_favorite ? "*" : ".", r->id.c_str());
        if (StyledButton(
                ui,
                favLbl,
                r->is_favorite ? PackCol(186, 134, 24, 240) : PackCol(44, 50, 62, 210),
                r->is_favorite ? PackCol(216, 158, 36, 255) : PackCol(66, 74, 90, 235),
                PackCol(142, 100, 16, 255),
                favW,
                0.0f)) {
            if (ctx.on_toggle_favorite) {
                PreferenceResult(ctx.on_toggle_favorite(ctx.user, r->id));
            }
        }
        ui.same_line(0.0f, m.sp_small);

        // Item select button (negative width dynamically fills remaining row width before +Plan, Goal & +AB)
        char nameLbl[256]{};
        const char* tag = r->is_owned ? (ru ? "[МОЯ]" : "[OWN]")
                                      : (r->is_free ? (ru ? "[БЕСПЛ]" : "[FREE]")
                                                    : (r->shop_price <= ctx.credits ? "[OK]" : "[--]"));
        _snprintf_s(
            nameLbl, sizeof(nameLbl), _TRUNCATE,
            "%s %s (%s)##sel_%s",
            tag,
            TruncUtf8(r->display_name, 36).c_str(),
            r->is_free ? (ru ? "Беспл." : "Free") : FmtCr(r->shop_price).c_str(),
            r->id.c_str()
        );
        const uint32_t rowN = isSel ? PackCol(38, 120, 164, 240) : PackCol(36, 42, 54, 220);
        const uint32_t rowHCol = isSel ? PackCol(50, 146, 198, 250) : PackCol(54, 64, 82, 240);
        if (StyledButton(ui, nameLbl, rowN, rowHCol, PackCol(28, 92, 128, 255), -rightReserveW, 0.0f)) {
            if (ctx.can_select_shop_item && ctx.on_select_shop_item) {
                ctx.on_select_shop_item(ctx.user, r->id, r->cat);
            }
        }
        if (ui.is_item_hovered(kHoveredAllowDis)) {
            char tip[320]{};
            _snprintf_s(
                tip, sizeof(tip), _TRUNCATE,
                "%s\n%s: %s\n%s: %.1f t | %.0f kW%s",
                r->display_name.c_str(),
                ru ? "Пак" : "Pack",
                r->mod_name.empty() ? "-" : r->mod_name.c_str(),
                ru ? "ТТХ" : "Specs",
                r->mass_kg / 1000.0,
                r->power_kw,
                r->has_container ? (ru ? " | Кузов/контейнер (слот 16)" : " | Container slot (16 cap)") : ""
            );
            ui.set_tooltip("%s", tip);
        }

        // Use the complete class ID (up to 128 bytes), not a truncated display name.
        ui.same_line(0.0f, m.sp_small);
        const bool planned = ctx.plan.Contains(r->id);
        const bool editable = ctx.prefs_available && (planned || (!r->is_owned && !r->is_free));
        const char* planText = !editable ? "-" : planned ? (ru ? "-План" : "-Plan") : (ru ? "+План" : "+Plan");
        const std::string planLabel = std::string(planText) + "##plan_" + r->id;
        ui.begin_disabled(!editable);
        if (ChipButton(ui, planLabel.c_str(), planned, planW) && editable) TogglePlanItem(ctx, *r);
        ui.end_disabled();
        if (editable && ui.is_item_hovered(kHoveredAllowDis)) {
            ui.set_tooltip("%s", planned ? (ru ? "Убрать из плана" : "Remove from plan")
                                         : (ru ? "Добавить в план без покупки" : "Add to plan without buying"));
        }

        // Goal button (C2) for unowned paid items
        ui.same_line(0.0f, m.sp_small);
        if (!r->is_owned && !r->is_free) {
            char goalLbl[160]{};
            _snprintf_s(goalLbl, sizeof(goalLbl), _TRUNCATE, "%s##gl_%s", ru ? "Цель" : "Goal", r->id.c_str());
            if (ChipButton(ui, goalLbl, r->is_goal, goalW)) {
                if (ctx.on_set_goal) {
                    PreferenceResult(ctx.on_set_goal(ctx.user, r->is_goal ? std::string() : r->id));
                }
            }
        } else {
            char padLbl[160]{};
            _snprintf_s(padLbl, sizeof(padLbl), _TRUNCATE, "-##glp_%s", r->id.c_str());
            ui.begin_disabled(true);
            ChipButton(ui, padLbl, false, goalW);
            ui.end_disabled();
        }

        // Compare slot button (E1)
        ui.same_line(0.0f, m.sp_small);
        const bool isA = (g_ui.compareIdA == r->id);
        const bool isB = (g_ui.compareIdB == r->id);
        char cmpLbl[160]{};
        _snprintf_s(cmpLbl, sizeof(cmpLbl), _TRUNCATE, "%s##cm_%s", isA ? "A" : (isB ? "B" : "+AB"), r->id.c_str());
        if (ChipButton(ui, cmpLbl, isA || isB, cmpW)) {
            if (isA) {
                g_ui.compareIdA.clear();
            } else if (isB) {
                g_ui.compareIdB.clear();
            } else if (g_ui.compareIdA.empty()) {
                g_ui.compareIdA = r->id;
                g_ui.bottomPaneMode = 1;
            } else {
                g_ui.compareIdB = r->id;
                g_ui.bottomPaneMode = 1;
            }
        }
    }
    } // listChildVis
    if (hasChild) {
        ui.end_child();
    }

    // ------------------------------------------------------------------------
    // Bottom Pane Switcher: Pack Bundle (B2) vs Side-by-Side Compare (E1)
    // ------------------------------------------------------------------------
    if (ChipButton(ui, ru ? "Комплект##bp0" : "Pack bundle##bp0", g_ui.bottomPaneMode == 0)) {
        g_ui.bottomPaneMode = 0;
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "Сравнить A и B##bp1" : "Compare A and B##bp1", g_ui.bottomPaneMode == 1)) {
        g_ui.bottomPaneMode = 1;
    }

    bool botChildVis = true;
    if (hasChild) {
        const Vec2 botSz{ 0.0f, m.catalog_bottom_h };
        botChildVis = ui.begin_child("##dtme_catalog_bottom", &botSz, kChildFlagsBorders, kWindowFlagsHScroll);
    }
    if (botChildVis) {

    if (g_ui.bottomPaneMode == 0) {
        // B2: Pack Bundle View for selected item
        const CatalogRow* sel = FindRowById(ctx.catalog, ctx.selected_item_id);
        if (!sel || sel->mod_id.empty()) {
            ui.text_colored(
                &kColMuted,
                "%s",
                ru ? "Выберите любую модовую позицию, чтобы увидеть состав и стоимость комплекта её мод-пака."
                   : "Select any modded item to see its mod-pack bundle and remaining set cost."
            );
        } else {
            std::vector<const CatalogRow*> packItems;
            double totalPack = 0.0;
            double remainingPack = 0.0;
            for (const CatalogRow& r : ctx.catalog) {
                if (r.mod_id == sel->mod_id) {
                    packItems.push_back(&r);
                    const double p = r.is_free ? 0.0 : r.shop_price;
                    totalPack += p;
                    if (!r.is_owned) {
                        remainingPack += p;
                    }
                }
            }
            ui.text_colored(
                &kColGold,
                ru ? "Пак: %s (%zu поз.) | Комплект: %s кр | Осталось докупить: %s кр"
                   : "Pack: %s (%zu items) | Full set: %s cr | Remaining: %s cr",
                TruncUtf8(sel->mod_name, 26).c_str(),
                packItems.size(),
                FmtCr(totalPack).c_str(),
                FmtCr(remainingPack).c_str()
            );
            if (ctx.prefs_available && remainingPack > 0.0 &&
                ChipButton(ui, ru ? "+ В план: недостающее из пака##plan_pack" : "+ Plan missing pack items##plan_pack", false)) {
                AddPlanBatch(ctx, sel->mod_id);
            }
            for (const CatalogRow* pr : packItems) {
                char b[256]{};
                _snprintf_s(
                    b, sizeof(b), _TRUNCATE,
                    "%s %s (%s)##pk_go_%s",
                    pr->is_owned ? (ru ? "[МОЯ]" : "[OWN]") : "[+]",
                    TruncUtf8(pr->display_name, 34).c_str(),
                    pr->is_free ? (ru ? "Беспл." : "Free") : FmtCr(pr->shop_price).c_str(),
                    pr->id.c_str()
                );
                if (ChipButton(ui, b, pr->id == sel->id)) {
                    if (ctx.can_select_shop_item && ctx.on_select_shop_item) {
                        ctx.on_select_shop_item(ctx.user, pr->id, pr->cat);
                    }
                }
            }
        }
    } else {
        // E1: Side-by-Side Compare A vs B
        bool anyCmpBtn = false;
        if (ctx.selected_is_mod && !ctx.selected_item_id.empty()) {
            if (ChipButton(ui, ru ? "Выбранную -> A##cmp_sa" : "Selected -> A##cmp_sa", false)) {
                if (g_ui.compareIdB == ctx.selected_item_id) g_ui.compareIdB.clear();
                g_ui.compareIdA = ctx.selected_item_id;
            }
            ui.same_line(0.0f, m.sp_med);
            if (ChipButton(ui, ru ? "Выбранную -> B##cmp_sb" : "Selected -> B##cmp_sb", false)) {
                if (g_ui.compareIdA == ctx.selected_item_id) g_ui.compareIdA.clear();
                g_ui.compareIdB = ctx.selected_item_id;
            }
            anyCmpBtn = true;
        }
        if (!g_ui.compareIdA.empty() || !g_ui.compareIdB.empty()) {
            if (anyCmpBtn) {
                ui.same_line(0.0f, m.sp_med);
            }
            if (ChipButton(ui, ru ? "Очистить A/B##cmp_clr" : "Clear A/B##cmp_clr", false)) {
                g_ui.compareIdA.clear();
                g_ui.compareIdB.clear();
            }
        }

        const CatalogRow* a = FindRowById(ctx.catalog, g_ui.compareIdA);
        const CatalogRow* b = FindRowById(ctx.catalog, g_ui.compareIdB);
        if (!a && !b) {
            ui.text_colored(
                &kColMuted,
                "%s",
                ru ? "Нажмите [+AB] в списке каталога или кнопки выше, чтобы сравнить 2 машины рядом."
                   : "Click [+AB] in the catalog list or buttons above to compare 2 machines side by side."
            );
        } else {
            auto fmtName = [&](const CatalogRow* r) -> std::string {
                return r ? TruncUtf8(r->display_name, 24) : std::string("-");
            };
            ui.text_colored(&kColCyan, "A: %-26s | B: %s", fmtName(a).c_str(), fmtName(b).c_str());

            const double pA = (a && !a->is_free) ? a->shop_price : 0.0;
            const double pB = (b && !b->is_free) ? b->shop_price : 0.0;
            const double diff = (a && b) ? (pB - pA) : 0.0;
            ui.text_colored(
                &kColWhite,
                ru ? "Цена: %s  vs  %s   (разница B-A: %s%s кр)"
                   : "Price: %s  vs  %s   (diff B-A: %s%s cr)",
                a ? FmtCr(pA).c_str() : "-",
                b ? FmtCr(pB).c_str() : "-",
                diff > 0.0 ? "+" : "",
                (a && b) ? FmtCr(diff).c_str() : "-"
            );
            if (a && b) RenderSwapQuote(ctx, *a, *b);
            ui.text_colored(
                &kColWhite,
                ru ? "Тест-драйв: %s vs %s  |  Оценка продажи: %s vs %s"
                   : "Test drive: %s vs %s  |  Est. resale: %s vs %s",
                (a && a->td_fee > 0.0) ? FmtCr(a->td_fee).c_str() : "-",
                (b && b->td_fee > 0.0) ? FmtCr(b->td_fee).c_str() : "-",
                (a && a->sell_refund > 0.0) ? FmtCr(a->sell_refund).c_str() : "-",
                (b && b->sell_refund > 0.0) ? FmtCr(b->sell_refund).c_str() : "-"
            );

            const double tA = (a && a->mass_kg > 0.0) ? (a->mass_kg / 1000.0) : 0.0;
            const double tB = (b && b->mass_kg > 0.0) ? (b->mass_kg / 1000.0) : 0.0;
            const double crPerTA = (tA > 0.01 && pA > 0.0) ? (pA / tA) : 0.0;
            const double crPerTB = (tB > 0.01 && pB > 0.0) ? (pB / tB) : 0.0;
            ui.text_colored(
                &kColMuted,
                ru ? "Масса: %.1f т vs %.1f т | Мощн.: %.0f vs %.0f кВт | кр/т: %s vs %s"
                   : "Mass: %.1f t vs %.1f t | Power: %.0f vs %.0f kW | cr/t: %s vs %s",
                tA, tB,
                a ? a->power_kw : 0.0,
                b ? b->power_kw : 0.0,
                crPerTA > 0.0 ? FmtCr(crPerTA).c_str() : "-",
                crPerTB > 0.0 ? FmtCr(crPerTB).c_str() : "-"
            );
            ui.text_colored(
                &kColMuted,
                ru ? "Слот контейнера (лимит 16): %s vs %s | Гидравлика (rams): %zu vs %zu"
                   : "Container slot (16 cap): %s vs %s | Hydraulics (rams): %zu vs %zu",
                (a && a->has_container) ? (ru ? "ДА" : "YES") : (ru ? "нет" : "no"),
                (b && b->has_container) ? (ru ? "ДА" : "YES") : (ru ? "нет" : "no"),
                a ? a->ram_count : static_cast<size_t>(0),
                b ? b->ram_count : static_cast<size_t>(0)
            );
        }
    }
    } // botChildVis

    if (hasChild) {
        ui.end_child();
    }
}

void RenderPlanTab(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    const auto& plan = ctx.plan;
    if (!ctx.prefs_available) return;
    const auto report = BuildPlanReport(plan, ctx.catalog, ctx.credits);
    const bool canOpen = ctx.can_select_shop_item && ctx.on_select_shop_item;
    ui.text_colored(&kColCyan, ru ? "План закупок  %zu/%zu   |   Баланс: %s кр   |   Бюджет: %s кр"
                                  : "Purchase plan  %zu/%zu   |   Balance: %s cr   |   Budget: %s cr",
                    plan.item_ids.size(), profile::kMaxPlanItems, FmtCr(ctx.credits).c_str(), FmtCr(report.budget).c_str());
    ui.text_colored(&kColMuted, "%s", ru ? "Только расчёт по ценам магазина. Резерв не блокирует деньги. Зачёт тест-драйва не учтён."
                                          : "Shop quotes only. The reserve does not lock funds. Test drive credits are not included.");

    ui.text_colored(&kColWhite, ru ? "Резерв: %s кр" : "Reserve: %s cr", FmtCr(plan.reserve).c_str());
    auto reserveButton = [&](const char* label, int value, bool preset) {
        ui.same_line(0.0f, m.sp_small);
        if (ChipButton(ui, label, preset && value == plan.reserve) && value != plan.reserve) {
            auto updated = plan;
            updated.reserve = value;
            SavePlan(ctx, updated);
        }
    };
    reserveButton("0##res0", 0, true);
    reserveButton("10k##res10", 10000, true);
    reserveButton("25k##res25", 25000, true);
    reserveButton("50k##res50", 50000, true);
    reserveButton("100k##res100", 100000, true);
    reserveButton("250k##res250", 250000, true);
    reserveButton("-5k##res_minus", (std::max)(0, plan.reserve - 5000), false);
    reserveButton("+5k##res_plus", (std::min)(profile::kMaxPlanReserve, plan.reserve + 5000), false);

    const bool priority = ChipButton(ui, ru ? "По приоритету##order_priority" : "Priority##order_priority", !plan.cheapest_first);
    ui.same_line(0.0f, m.sp_small);
    const bool cheap = ChipButton(ui, ru ? "Сначала дешёвые##order_cheapest" : "Cheapest first##order_cheapest", plan.cheapest_first);
    if ((priority && plan.cheapest_first) || (cheap && !plan.cheapest_first)) {
        auto updated = plan;
        updated.cheapest_first = cheap;
        SavePlan(ctx, updated);
    }
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "+ Из избранного##plan_favs" : "+ From favorites##plan_favs", false)) AddPlanBatch(ctx, {});
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "В каталог##plan_catalog" : "Catalog##plan_catalog", false)) SetEconomyActiveTab(1);

    if (plan.item_ids.empty()) {
        ui.text_colored(&kColGold, "%s", ru ? "Начните с «+План» в каталоге или добавьте недостающие позиции из комплекта."
                                            : "Use +Plan in the catalog, add missing pack items, or start with your favorites.");
        return;
    }

    ui.text_colored(report.shortfall > 0.0 ? &kColGold : &kColGreen,
                    ru ? "К оплате: %s кр   |   Не хватает с учётом резерва: %s кр"
                       : "To buy: %s cr   |   Shortfall including reserve: %s cr",
                    FmtCr(report.due).c_str(), FmtCr(std::ceil(report.shortfall)).c_str());
    ui.text_colored(&kColWhite,
                    ru ? "Сейчас: %zu из %zu за %s кр   |   Останется на счету: %s кр"
                       : "Ready: %zu of %zu for %s cr   |   Balance after: %s cr",
                    report.ready, report.pending, FmtCr(report.ready_cost).c_str(), FmtCr(ctx.credits - report.ready_cost).c_str());
    if (report.missing) {
        ui.text_colored(&kColYellow, ru ? "Нет цены или мода: %zu. Эти позиции не входят в расчёт."
                                       : "Missing mod or price: %zu. Excluded from totals.", report.missing);
    }
    ui.text_colored(&kColMuted, "%s", ru ? "[OK] — входит в бюджет. Дорогие позиции пропускаются. Нажмите название для просмотра."
                                         : "[OK] fits the remaining budget. Unaffordable items are skipped. Click a name to inspect.");

    if (g_ui.clearPlanArmed) {
        if (ChipButton(ui, ru ? "Отмена##plan_cancel" : "Cancel##plan_cancel", false)) g_ui.clearPlanArmed = false;
        ui.same_line(0.0f, m.sp_wide);
        if (StyledButton(ui, ru ? "Да, убрать весь список##plan_confirm" : "Yes, remove all items##plan_confirm",
                         PackCol(146, 52, 48), PackCol(174, 65, 60), PackCol(116, 45, 40))) {
            auto updated = plan;
            updated.item_ids.clear();
            SavePlan(ctx, updated);
        }
    } else {
        ui.begin_disabled(!canOpen || !report.next);
        if (ChipButton(ui, ru ? "Показать первую [OK]##plan_next" : "Show first [OK]##plan_next", false) && canOpen && report.next) {
            ctx.on_select_shop_item(ctx.user, report.next->id, report.next->cat);
        }
        ui.end_disabled();
        ui.same_line(0.0f, m.sp_med);
        ui.begin_disabled(!report.owned);
        if (ChipButton(ui, ru ? "Убрать купленное##plan_prune" : "Remove owned##plan_prune", false) && report.owned) {
            auto updated = plan;
            auto& ids = updated.item_ids;
            ids.erase(std::remove_if(ids.begin(), ids.end(), [&](const auto& id) {
                const auto* row = FindRowById(ctx.catalog, id);
                return row && row->is_owned;
            }), ids.end());
            SavePlan(ctx, updated);
        }
        ui.end_disabled();
        ui.same_line(0.0f, m.sp_med);
        if (ChipButton(ui, ru ? "Очистить список##plan_clear" : "Clear list##plan_clear", false)) g_ui.clearPlanArmed = true;
    }

    const bool hasChild = ui.begin_child && ui.end_child;
    const Vec2 listSize{0.0f, m.plan_list_y};
    if (!hasChild || ui.begin_child("##dtme_plan_list", &listSize, kChildFlagsBorders, 0)) {
        const float goalW = MeasureBtnW(ui, ru ? "Цель" : "Goal", m);
        for (const PlanLine& line : report.lines) {
            const auto& id = plan.item_ids[line.priority];
            const CatalogRow* item = line.item;
            const bool paid = line.status == PlanStatus::Ready || line.status == PlanStatus::Later;
            if (ChipButton(ui, ("X##drop_" + id).c_str(), false)) {
                auto updated = plan;
                updated.item_ids.erase(updated.item_ids.begin() + static_cast<ptrdiff_t>(line.priority));
                SavePlan(ctx, updated);
            }
            if (ui.is_item_hovered(kHoveredAllowDis)) ui.set_tooltip("%s", ru ? "Убрать из плана" : "Remove from plan");
            if (!plan.cheapest_first) {
                ui.same_line(0.0f, m.sp_small);
                ui.begin_disabled(line.priority == 0);
                if (ChipButton(ui, ("^##first_" + id).c_str(), false) && line.priority > 0) {
                    auto updated = plan;
                    auto first = updated.item_ids.begin();
                    auto selected = first + static_cast<ptrdiff_t>(line.priority);
                    std::rotate(first, selected, selected + 1);
                    SavePlan(ctx, updated);
                }
                ui.end_disabled();
                if (ui.is_item_hovered(kHoveredAllowDis)) ui.set_tooltip("%s", ru ? "Переместить в начало" : "Move to top");
            }
            ui.same_line(0.0f, m.sp_small);
            const bool goal = ctx.goal_item_id == id;
            const std::string goalLabel = std::string(ru ? "Цель" : "Goal") + "##target_" + id;
            ui.begin_disabled(!paid && !goal);
            if (ChipButton(ui, goalLabel.c_str(), goal, goalW) && (paid || goal) && ctx.on_set_goal) {
                PreferenceResult(ctx.on_set_goal(ctx.user, goal ? std::string{} : id));
            }
            ui.end_disabled();
            ui.same_line(0.0f, m.sp_small);
            const char* tag = "";
            switch (line.status) {
                case PlanStatus::Missing: tag = ru ? "[НЕТ]" : "[N/A]"; break;
                case PlanStatus::Owned:   tag = ru ? "[КУПЛЕНО]" : "[OWNED]"; break;
                case PlanStatus::Free:    tag = ru ? "[БЕСПЛ.]" : "[FREE]"; break;
                case PlanStatus::Ready:   tag = "[OK]"; break;
                case PlanStatus::Later:   tag = ru ? "[ПОЗЖЕ]" : "[LATER]"; break;
            }
            std::string label = std::string(tag) + " ";
            if (paid) label += FmtCr(item->shop_price) + (ru ? " кр  |  " : " cr  |  ");
            label += TruncUtf8(item ? item->display_name : id, 56) + "##view_" + id;
            ui.begin_disabled(!item || !canOpen);
            const uint32_t color = ctx.selected_item_id == id ? PackCol(38, 120, 164) :
                (line.status == PlanStatus::Ready ? PackCol(36, 104, 78) : PackCol(44, 52, 66));
            if (StyledButton(ui, label.c_str(), color, PackCol(54, 125, 156), PackCol(34, 86, 110), -1.0f) && item && canOpen) {
                ctx.on_select_shop_item(ctx.user, id, item->cat);
            }
            ui.end_disabled();
            if (ui.is_item_hovered(kHoveredAllowDis)) ui.set_tooltip("%s", item ? item->display_name.c_str() : id.c_str());
        }
    }
    if (hasChild) ui.end_child();
}

void RenderHistoryTab(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    const bool hasChild = (ui.begin_child && ui.end_child);

    if (!ctx.history_available) {
        ui.text_colored(&kColYellow, "%s", ru ? "Журнал недоступен. Проверьте mod_economy_history.toml." : "History unavailable. Check mod_economy_history.toml.");
        return;
    }
    auto& filter = g_ui.historyFilter;
    using Kind = profile::HistoryFilter::Kind;
    if (ChipButton(ui, ru ? "Все##hf0" : "All##hf0", filter.kind == Kind::All)) filter.kind = Kind::All;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Покупки##hf1" : "Purchases##hf1", filter.kind == Kind::Purchases)) filter.kind = Kind::Purchases;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Продажи##hf2" : "Sales##hf2", filter.kind == Kind::Sales)) filter.kind = Kind::Sales;
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Тест-драйвы##hf3" : "Test drives##hf3", filter.kind == Kind::TestDrives)) filter.kind = Kind::TestDrives;
    ui.same_line(0.0f, m.sp_med);
    if (ChipButton(ui, ru ? "Сбросить##hf_reset" : "Reset##hf_reset", false)) filter = {};

    if (ChipButton(ui, ru ? "Все режимы##hc0" : "All modes##hc0", filter.context.empty())) filter.context.clear();
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Один##hc1" : "Solo##hc1", filter.context == "SP")) filter.context = "SP";
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Хост##hc2" : "Host##hc2", filter.context == "Host")) filter.context = "Host";
    ui.same_line(0.0f, m.sp_small);
    if (ChipButton(ui, ru ? "Гость##hc3" : "Guest##hc3", filter.context == "Co-op")) filter.context = "Co-op";
    ui.same_line(0.0f, m.sp_med);
    const bool hasSelection = ctx.selected_is_mod && !ctx.selected_item_id.empty();
    ui.begin_disabled(!hasSelection);
    if (ChipButton(ui, ru ? "Выбранная модель##hf_item" : "Selected item##hf_item", hasSelection && filter.item_id == ctx.selected_item_id) && hasSelection) {
        filter.item_id = (filter.item_id == ctx.selected_item_id) ? std::string{} : ctx.selected_item_id;
    }
    ui.end_disabled();
    if (!filter.item_id.empty()) {
        const auto* row = FindRowById(ctx.catalog, filter.item_id);
        ui.same_line(0.0f, m.sp_small);
        const std::string label = TruncUtf8(row ? row->display_name : filter.item_id, 30) + "  X##hf_clear_item";
        if (ChipButton(ui, label.c_str(), true)) filter.item_id.clear();
    }

    profile::HistorySummary s{};
    std::vector<const profile::HistoryEntry*> visible;
    visible.reserve(ctx.history.size());
    for (auto it = ctx.history.rbegin(); it != ctx.history.rend(); ++it) {
        if (filter.Matches(*it)) {
            s.Add(*it);
            visible.push_back(&*it);
        }
    }
    ui.text_colored(s.Net() >= 0.0 ? &kColGreen : &kColGold,
                    ru ? "Операции: %zu из %zu   |   Изменение баланса по выборке: %s%s кр"
                       : "Transactions: %zu of %zu   |   Net change for selection: %s%s cr",
                    visible.size(), ctx.history.size(), s.Net() > 0 ? "+" : "", FmtCr(s.Net()).c_str());
    ui.text_colored(
        &kColCyan,
        ru ? "Покупки (%zu): -%s кр | Продажи (%zu): +%s кр | Тесты (%zu): -%s кр (зачёт %s)"
           : "Buys (%zu): -%s cr | Sells (%zu): +%s cr | Test drives (%zu): -%s cr (credit %s)",
        s.buy_count, FmtCr(s.total_spent).c_str(),
        s.sell_count, FmtCr(s.total_refunded).c_str(),
        s.td_count, FmtCr(s.total_td_fees).c_str(), FmtCr(s.total_td_credited).c_str()
    );

    bool histChildVis = true;
    if (hasChild) {
        const Vec2 hSz{ 0.0f, m.history_list_y };
        histChildVis = ui.begin_child("##dtme_history_list", &hSz, kChildFlagsBorders, kWindowFlagsHScroll);
    }

    if (histChildVis) {
    for (const auto* entry : visible) {
        const profile::HistoryEntry& e = *entry;

        const char* kindTxt = "";
        const Vec4* col = &kColWhite;
        switch (e.kind) {
            case profile::HistoryKind::Buy:
                kindTxt = ru ? "ПОКУПКА" : "BUY";
                col = &kColYellow;
                break;
            case profile::HistoryKind::BuyWithTdCredit:
                kindTxt = ru ? "ВЫКУП(-ТД)" : "BUY(-TD)";
                col = &kColCyan;
                break;
            case profile::HistoryKind::Sell:
                kindTxt = ru ? "ПРОДАЖА" : "SELL";
                col = &kColGreen;
                break;
            case profile::HistoryKind::TestDrive:
                kindTxt = ru ? "ТЕСТ-ДР." : "TESTDRV";
                col = &kColMuted;
                break;
        }
        char line[320]{};
        _snprintf_s(
            line, sizeof(line), _TRUNCATE,
            "[%s] %-10s %-26s %s%s %s  (%s: %s) [%s]",
            e.timestamp.c_str(),
            kindTxt,
            TruncUtf8(e.display_name, 26).c_str(),
            e.amount_delta > 0.0 ? "+" : "",
            FmtCr(e.amount_delta).c_str(),
            ru ? "кр" : "cr",
            ru ? "бал." : "bal",
            FmtCr(e.balance_after).c_str(),
            e.context.c_str()
        );
        ui.text_colored(col, "%s", line);
    }

    if (visible.empty()) {
        ui.text_colored(&kColMuted, "%s", ctx.history.empty()
            ? (ru ? "Покупки, продажи и тест-драйвы появятся здесь." : "Purchases, sales and test drives will appear here.")
            : (ru ? "По этим фильтрам операций нет." : "No transactions match these filters."));
    }
    } // histChildVis

    if (hasChild) {
        ui.end_child();
    }

    ui.text_colored(
        &kColMuted,
        ru ? "Информационный журнал (до 200 последних операций). Возврат (%.0f%%) защищён HMAC-леджером."
           : "Informational log (up to 200 recent entries). Refunds (%.0f%%) remain enforced by HMAC ledger.",
        ctx.effective_cfg.settings.sell_refund_percent
    );
}

void RenderPortfolioTab(const EconomyPanelContext& ctx, const PanelLayoutMetrics& m) {
    const ImGuiApi& ui = ctx.imgui;
    const bool ru = ctx.use_ru;
    const bool hasChild = (ui.begin_child && ui.end_child);

    // 1. Portfolio Summary
    ui.text_colored(&kColCyan, "%s", ru ? "Сводка автопарка (модовая техника):" : "Modded Fleet Portfolio:");
    ui.text_colored(
        &kColWhite,
        ru ? "Куплено: %zu ед. техники, %zu обвесов | Потрачено (леджер): %s кр | Возврат: +%s кр"
           : "Owned: %zu vehicles, %zu attachments | Ledger value: %s cr | Sell value: +%s cr",
        ctx.owned_mod_vehicles,
        ctx.owned_mod_attachments,
        FmtCr(ctx.portfolio_paid_total).c_str(),
        FmtCr(ctx.portfolio_refund_total).c_str()
    );

    // Active Savings Goal (C2)
    if (!ctx.goal_item_id.empty()) {
        if (const CatalogRow* gr = FindRowById(ctx.catalog, ctx.goal_item_id)) {
            const double price = gr->is_free ? 0.0 : gr->shop_price;
            const double pct = (price > 0.0) ? (std::min)(100.0, (ctx.credits / price) * 100.0) : 100.0;
            const double rem = (std::max)(0.0, price - ctx.credits);
            ui.text_colored(
                rem <= 0.0 ? &kColGreen : &kColGold,
                ru ? "Цель накопления: %s — %.0f%% (%s / %s кр, осталось %s кр)"
                   : "Savings Goal: %s — %.0f%% (%s / %s cr, need %s cr)",
                gr->display_name.c_str(),
                pct,
                FmtCr(ctx.credits).c_str(),
                FmtCr(price).c_str(),
                FmtCr(rem).c_str()
            );
        } else {
            ui.text_colored(&kColYellow, ru ? "Цель недоступна: %s" : "Goal unavailable: %s", TruncUtf8(ctx.goal_item_id, 42).c_str());
        }
        ui.same_line(0.0f, m.sp_med);
        if (ChipButton(ui, ru ? "Снять цель##clr_gl" : "Clear Goal##clr_gl", false) && ctx.on_set_goal) {
            PreferenceResult(ctx.on_set_goal(ctx.user, std::string()));
        }
    }

    // 2. Site Container Slots Diagnostic (B3)
    ui.text_colored(&kColCyan, "%s", ru ? "Слоты воксельных контейнеров на карте (кузова / ковши / бункеры):" : "Site Voxel Container Slots (beds / buckets / hoppers):");
    if (ctx.containers.valid) {
        const bool full = ctx.containers.active_containers >= ctx.containers.max_containers;
        const bool nearFull = ctx.containers.active_containers >= (ctx.containers.max_containers - 2);
        const Vec4& cCol = full ? kColRed : (nearFull ? kColYellow : kColGreen);
        ui.text_colored(
            &cCol,
            ru ? "Занято контейнеров: %d / %d%s"
               : "Active containers: %d / %d%s",
            ctx.containers.active_containers,
            ctx.containers.max_containers,
            full ? (ru ? "  [ЛИМИТ! Отправьте лишний самосвал/ковш в гараж]" : "  [FULL! Send a spare dump truck/bucket back]") : ""
        );
        if (!ctx.containers.selected_can_bring_err.empty()) {
            ui.text_colored(
                &kColYellow,
                ru ? "Выбранная машина сейчас не заспавнится: %s"
                   : "Selected vehicle spawn check: %s",
                ctx.containers.selected_can_bring_err.c_str()
            );
        }
    } else {
        ui.text_colored(&kColMuted, "%s", ru ? "Диагностика контейнеров недоступна для этого билда." : "Container diagnostics unavailable on this build.");
    }

    // 3. Mod Health & Co-op Status
    const features::RuntimeStatusSnapshot& st = ctx.status;
    ui.text_colored(&kColCyan, "%s", ru ? "Диагностика состояния мода (v1.3.0):" : "Mod Economy Health (v1.3.0):");
    ui.text_colored(
        &kColWhite,
        "AOB: Core=13/13 | Co-op=%s | Sync=%s | Feat=%s | v1.2 UI=%s | Cont=%s",
        st.coop_targets_resolved ? "4/4" : "OFF",
        st.coop_sync_targets_resolved ? "5/5" : "OFF",
        st.features_targets_resolved ? "47/47" : "OFF",
        st.v12_ui_targets_resolved ? "5/5" : "OFF",
        st.v12_container_targets_resolved ? "2/2" : "OFF"
    );
    ui.text_colored(
        ctx.ledger_tampered ? &kColYellow : &kColGreen,
        ru ? "HMAC-леджер: %s (%zu записей)"
           : "HMAC Ledger: %s (%zu entries)",
        ctx.ledger_tampered ? (ru ? "FALLBACK (проверка целостности)" : "FALLBACK (integrity check)")
                            : (ctx.ledger_loaded ? "OK" : "-"),
        ctx.ledger_entry_count
    );
    ui.text_colored(
        &kColWhite,
        ru ? "Позиций в магазине: %zu ручных, %zu автооценённых, %zu беспл."
           : "Shop items: %zu manual, %zu auto-priced, %zu free",
        st.explicit_shop_count,
        st.auto_priced_items.size(),
        st.skipped_free_count
    );
    ui.text_colored(
        &kColWhite,
        ru ? "Режим: %s | Мод-пиров (хост): %zu | Бэкапы: main=%s, local=%s"
           : "Mode: %s | Modded peers (host): %zu | Backups: main=%s, local=%s",
        !ctx.is_mp ? (ru ? "Одиночная игра" : "Singleplayer")
                   : (ctx.is_host ? (ru ? "Кооп (Хост)" : "Co-op (Host)")
                                  : (ctx.is_host_sync_active ? (ru ? "Кооп (Синк с хостом)" : "Co-op (Synced)") : (ru ? "Кооп (Ванильный хост)" : "Co-op (Vanilla host)"))),
        st.connected_modded_peers,
        st.config_health.main_backup_exists ? "OK" : "-",
        st.config_health.local_backup_exists ? "OK" : "-"
    );

    // 4. Auto-Priced Unlisted Mods Inspector + File Export (B3)
    ui.text_colored(
        &kColCyan,
        ru ? "Автооценённые новинки (%zu):" : "Auto-Priced Unlisted Mods (%zu):",
        st.auto_priced_items.size()
    );
    if (!st.auto_priced_items.empty() && ctx.on_export_unlisted) {
        ui.same_line(0.0f, m.sp_med);
        if (StyledButton(ui, ru ? "Экспорт в файл##exp_ap" : "Export Draft File##exp_ap",
                         PackCol(44, 118, 154, 235), PackCol(58, 144, 186, 250), PackCol(32, 92, 122, 255))) {
            std::string msg;
            const bool ok = ctx.on_export_unlisted(ctx.user, msg);
            g_ui.feedbackMsg = msg;
            g_ui.feedbackIsError = !ok;
        }
    }

    bool apChildVis = true;
    if (hasChild) {
        const float apY = (m.portfolio_list_y > 0.0f)
            ? m.portfolio_list_y
            : (g_ui.feedbackMsg.empty() ? 0.0f : -m.portfolio_feedback_reserve_h);
        const Vec2 apSz{ 0.0f, apY };
        apChildVis = ui.begin_child("##dtme_autopriced_list", &apSz, kChildFlagsBorders, kWindowFlagsHScroll);
    }
    if (apChildVis) {
    if (st.auto_priced_items.empty()) {
        ui.text_colored(
            &kColGreen,
            "%s",
            ru ? "Все установленные моды имеют ручные сбалансированные цены!"
               : "All installed mods have hand-balanced manual prices!"
        );
    } else {
        for (const AutoPricedItemInfo& ap : st.auto_priced_items) {
            ui.text_colored(
                &kColWhite,
                "[%s] %s — %s: %s -> %s",
                ap.id.c_str(),
                TruncUtf8(ap.display_name, 26).c_str(),
                ru ? "база" : "base",
                FmtCr(ap.unscaled_base).c_str(),
                FmtCr(ap.final_price).c_str()
            );
        }
    }
    } // apChildVis
    if (hasChild) {
        ui.end_child();
    }
    if (!g_ui.feedbackMsg.empty()) {
        ui.text_colored(g_ui.feedbackIsError ? &kColRed : &kColGreen, "%s", g_ui.feedbackMsg.c_str());
    }
}

} // namespace

PanelLayoutMetrics ComputeEconomyPanelLayout(const PanelLayoutInput& in) {
    PanelLayoutMetrics m{};
    m.font_h      = ClampFloat(in.font_h, 10.0f, 64.0f);
    m.scale       = m.font_h / 15.0f;
    m.frame_pad_x = (std::max)(8.0f, m.font_h * 0.62f);
    m.frame_pad_y = (std::max)(4.0f, m.font_h * 0.32f);
    m.btn_h       = m.font_h + m.frame_pad_y * 2.0f;
    m.item_sp_x   = (std::max)(4.0f, m.font_h * 0.30f);
    m.item_sp_y   = (std::max)(4.0f, m.font_h * 0.42f);
    m.sp_small    = (std::max)(4.0f, std::round(m.font_h * 0.28f));
    m.sp_med      = (std::max)(8.0f, std::round(m.font_h * 0.54f));
    m.sp_wide     = (std::max)(12.0f, std::round(m.font_h * 0.85f));
    m.row_h       = m.btn_h + m.item_sp_y;
    m.text_row_h  = m.font_h + m.item_sp_y;
    m.win_pad_x   = (std::max)(8.0f, m.font_h * 0.55f);
    m.win_pad_y   = (std::max)(8.0f, m.font_h * 0.55f);
    m.scrollbar_w = (std::max)(16.0f, m.font_h * 0.78f);

    const float dispW = (std::max)(320.0f, std::isfinite(in.disp_size.x) ? in.disp_size.x : 1920.0f);
    const float dispH = (std::max)(240.0f, std::isfinite(in.disp_size.y) ? in.disp_size.y : 1080.0f);

    m.toggle_margin_x = ClampFloat(std::round(m.font_h * 0.65f), 12.0f, 28.0f);
    m.toggle_top_y    = ClampFloat(std::round(m.font_h * 0.50f), 10.0f, 24.0f);
    const float toggleEstH = m.btn_h + m.win_pad_y * 2.0f + m.item_sp_y * 0.5f;
    m.panel_top_y = std::round(m.toggle_top_y + toggleEstH + m.item_sp_y);

    const float maxPanelW = (std::max)(300.0f, dispW - m.toggle_margin_x * 2.0f);
    const float baseDesiredW = (std::max)(in.max_row_w, 46.0f * m.font_h);
    const float desiredW = baseDesiredW + m.win_pad_x * 2.0f + m.scrollbar_w + m.sp_med;
    m.panel_w = std::round((std::min)(maxPanelW, (std::max)(420.0f, desiredW)));

    const float innerW = (std::max)(240.0f, m.panel_w - m.win_pad_x * 2.0f);
    m.header_wrap = (in.header_row_w > innerW);
    m.presets_wrap = (in.presets_row_w > innerW);

    const float bottomMargin = ClampFloat(std::round(m.font_h * 0.80f), 14.0f, 32.0f);
    const float maxPanelH = (std::max)(220.0f, dispH - m.panel_top_y - bottomMargin);

    // Ideal vertical layout fits: Header + Presets + 9 Settings rows + Preview header + 4 Preview lines + Action row + Feedback
    const float headerRows = (m.header_wrap ? 2.0f : 1.0f) + (in.has_notice ? 1.0f : 0.0f);
    const float presetsRows = m.presets_wrap ? 2.0f : 1.0f;
    const float idealPreviewH = 4.25f * m.text_row_h + m.win_pad_y * 2.0f;
    const float topOverheadH = m.row_h * (headerRows + presetsRows) + m.win_pad_y * 2.0f;
    const float idealSettingsChildH = 9.0f * m.row_h + m.win_pad_y * 2.0f;
    const float idealDesiredH = topOverheadH + idealSettingsChildH + idealPreviewH + m.row_h + 2.0f * m.text_row_h + m.item_sp_y * 2.0f;
    m.panel_h = std::round((std::min)(maxPanelH, (std::max)(360.0f, idealDesiredH)));

    // Keep child boxes balanced and NEVER let any list collapse to 4px on cramped viewports
    const float minListBtnH = std::round(3.5f * m.row_h + m.win_pad_y * 2.0f);
    const float minListTxtH = std::round(3.5f * m.text_row_h + m.win_pad_y * 2.0f);

    const float bannerEstH = in.has_config_banner ? (3.0f * m.text_row_h + m.row_h) : 0.0f;
    const float availBodyH = (std::max)(120.0f, m.panel_h - topOverheadH - bannerEstH - m.row_h - 2.0f * m.text_row_h);
    const float minPreviewH = 2.2f * m.text_row_h + m.win_pad_y * 1.5f;
    m.preview_h = std::round(ClampFloat(idealPreviewH, minPreviewH, (std::max)(minPreviewH, availBodyH * 0.34f)));
    const float settingsReserveH = std::round(m.preview_h + m.row_h + 2.0f * m.text_row_h + m.item_sp_y * 1.5f);
    const float estSettingsAvailH = m.panel_h - topOverheadH - bannerEstH - settingsReserveH;
    m.settings_child_y = (estSettingsAvailH >= minListBtnH) ? -settingsReserveH : minListBtnH;

    // Catalog tab: Header + 3 filter rows + count text + optional Pack Picker + Catalog List + Switcher + Bottom Pane
    const float catTopBaseH = m.row_h * (headerRows + 3.0f) + m.text_row_h + m.win_pad_y * 2.0f;
    const float idealCatBotH = m.row_h + 5.2f * m.text_row_h + m.win_pad_y * 2.0f;
    const float minCatBotH = m.row_h + 3.0f * m.text_row_h + m.win_pad_y * 1.5f;
    const float catBotMaxH = (std::max)(minCatBotH, m.panel_h * (in.pack_picker_open ? 0.28f : 0.34f));
    m.catalog_bottom_h = std::round(ClampFloat(idealCatBotH, minCatBotH, catBotMaxH));
    const float catalogReserveH = std::round(m.catalog_bottom_h + m.row_h + m.item_sp_y * 1.5f);

    const float idealPackH = 3.8f * m.row_h + m.win_pad_y * 2.0f;
    const float minPackH = 2.2f * m.row_h + m.win_pad_y * 1.5f;
    const float freeForPackAndList = m.panel_h - catTopBaseH - catalogReserveH;
    const float maxPackForList = (std::max)(minPackH, freeForPackAndList - minListBtnH - m.item_sp_y);
    m.pack_picker_h = std::round(ClampFloat(idealPackH, minPackH, (std::min)(maxPackForList, (std::max)(minPackH, m.panel_h * 0.24f))));

    const float estCatalogAvailH = freeForPackAndList - (in.pack_picker_open ? (m.pack_picker_h + m.item_sp_y) : 0.0f);
    m.catalog_list_y = (estCatalogAvailH >= minListBtnH) ? -catalogReserveH : minListBtnH;

    // Plan: reserve, ordering, actions and up to six lines of status including missing mods.
    const float estPlanAvailH = m.panel_h - m.row_h * (headerRows + 3.0f) - 6.0f * m.text_row_h - m.win_pad_y * 2.0f;
    m.plan_list_y = estPlanAvailH >= minListBtnH ? 0.0f : minListBtnH;

    // History: two filter rows, two summary lines and a footer.
    const float historyReserveH = std::round(m.text_row_h + m.item_sp_y * 0.75f);
    const float estHistoryAvailH = m.panel_h - (m.row_h * (headerRows + 2.0f) + 2.0f * m.text_row_h + m.win_pad_y * 2.0f) - historyReserveH;
    m.history_list_y = (estHistoryAvailH >= minListTxtH) ? -historyReserveH : minListTxtH;

    // Portfolio tab: Header + ~12 text lines/sections + Auto-priced List + optional Feedback line
    m.portfolio_feedback_reserve_h = std::round(m.text_row_h + m.item_sp_y * 0.75f);
    const float estPortfolioAvailH = m.panel_h - (m.row_h * (headerRows + 1.0f) + 11.0f * m.text_row_h + m.win_pad_y * 2.0f) - m.portfolio_feedback_reserve_h;
    m.portfolio_list_y = (estPortfolioAvailH >= minListTxtH) ? 0.0f : minListTxtH;
    return m;
}

bool IsEconomyPanelOpen() {
    return g_ui.open;
}

void SetEconomyPanelOpen(bool open) {
    g_ui.open = open;
    if (!open) g_ui.clearPlanArmed = false;
}

void SetEconomyActiveTab(int tab) {
    g_ui.clearPlanArmed = false;
    g_ui.notice = Notice::None;
    g_ui.activeTab = (tab >= 0 && tab <= 4) ? tab : 0;
}

void ResetUiState() {
    g_ui = PanelState{};
}

void RenderEconomyPanelToggleAndWindow(const EconomyPanelContext& ctx) {
    const ImGuiApi& ui = ctx.imgui;
    if (!ui.begin || !ui.end || !ui.button || !ui.same_line || !ui.text_colored ||
        !ui.push_style_color_u32 || !ui.pop_style_color || !ui.set_next_window_pos ||
        !ui.get_io || !ui.is_item_hovered || !ui.set_tooltip || !ui.begin_disabled || !ui.end_disabled) {
        return;
    }

    const void* io = ui.get_io();
    if (!io) {
        return;
    }
    Vec2 dispSize{};
    std::memcpy(&dispSize, static_cast<const uint8_t*>(io) + 0x08, sizeof(dispSize));
    if (!std::isfinite(dispSize.x) || !std::isfinite(dispSize.y) || dispSize.x < 320.0f || dispSize.y < 240.0f) {
        return;
    }

    const bool ru = ctx.use_ru;
    const float fontH = MeasureFontHeight(ui);
    PanelLayoutInput probeIn{};
    probeIn.disp_size = dispSize;
    probeIn.font_h = fontH;
    const PanelLayoutMetrics probeM = ComputeEconomyPanelLayout(probeIn);

    const bool hasCfgIssue = ctx.status.config_health.HasAnyIssue();
    const bool contFull = ctx.containers.valid && (ctx.containers.active_containers >= ctx.containers.max_containers);

    // 1. Compact Floating Toggle Button (top-right, clear of vanilla Forward Station controls)
    {
        const Vec2 tPos{ dispSize.x - probeM.toggle_margin_x, probeM.toggle_top_y };
        const Vec2 tPivot{ 1.0f, 0.0f };
        ui.set_next_window_pos(&tPos, kCondAlways, &tPivot);
        ui.push_style_color_u32(kColWindowBg, PackCol(18, 24, 34, 225));
        ui.push_style_color_u32(kColBorder, hasCfgIssue ? PackCol(236, 176, 42, 245) : PackCol(58, 160, 206, 225));
        if (ui.begin("##dtme_econ_toggle_bar", nullptr, kToggleWinFlags)) {
            char btnLbl[96]{};
            if (hasCfgIssue) {
                _snprintf_s(btnLbl, sizeof(btnLbl), _TRUNCATE, "%s",
                            ru ? "! Экономика (ошибка конфига)##dtme_tgl" : "! Economy (Config Issue)##dtme_tgl");
            } else if (ctx.containers.valid) {
                _snprintf_s(btnLbl, sizeof(btnLbl), _TRUNCATE,
                            ru ? "Экономика [%d/%d]##dtme_tgl" : "Mod Economy [%d/%d]##dtme_tgl",
                            ctx.containers.active_containers, ctx.containers.max_containers);
            } else {
                _snprintf_s(btnLbl, sizeof(btnLbl), _TRUNCATE, "%s",
                            ru ? "Экономика v1.3.0##dtme_tgl" : "Mod Economy v1.3.0##dtme_tgl");
            }
            const uint32_t colN = hasCfgIssue ? PackCol(184, 118, 20, 245)
                                              : (contFull ? PackCol(168, 46, 46, 240)
                                                          : (g_ui.open ? PackCol(42, 134, 178, 245) : PackCol(32, 92, 128, 235)));
            const uint32_t colH = hasCfgIssue ? PackCol(214, 142, 32, 255) : PackCol(56, 158, 206, 250);
            if (StyledButton(ui, btnLbl, colN, colH, PackCol(24, 78, 108, 255))) {
                SetEconomyPanelOpen(!g_ui.open);
                if (g_ui.open) {
                    if (ctx.full_data_populated) {
                        SyncDraftFromContext(ctx, false);
                    } else {
                        g_ui.draftInitialized = false;
                    }
                }
            }
            if (ui.is_item_hovered(kHoveredAllowDis)) {
                ui.set_tooltip(
                    "%s",
                    ru ? "Открыть панель Dirt Town: Mod Economy (настройки, каталог, план, история, портфель)"
                       : "Open Dirt Town: Mod Economy panel (settings, catalog, plan, history, portfolio)"
                );
            }
        }
        ui.end();
        ui.pop_style_color(2);
    }

    if (!g_ui.open || !ctx.full_data_populated) {
        return;
    }

    // 2. Measure real rendered text widths in current font & language so zero controls clip
    const float titleW = MeasureText(ui, "Dirt Town: Mod Economy v1.3.0", fontH).x;
    const float headerRowW =
        titleW + probeM.sp_wide +
        MeasureBtnW(ui, ru ? "Настройки" : "Settings", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Каталог" : "Catalog", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "План" : "Plan", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "История" : "History", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Портфель" : "Portfolio", probeM) + probeM.sp_wide +
        MeasureBtnW(ui, " X ", probeM);

    const float presetsRowW =
        MeasureText(ui, ru ? "Пресеты сложности (1 клик):" : "Difficulty Presets (1-click):", fontH).x + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Лёгкий старт" : "Easy Start", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Стандарт" : "Standard", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Хардкор" : "Hardcore", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Беспл. обвесы" : "Free Attach.", probeM);

    const char* leftLabelsRu[] = {
        "Множитель цен: 5.00x",
        "Техника: 500%",
        "Прицепы: 500%",
        "Обвесы: 500%",
        "Продажа модов: 95%",
        "Тест-драйв: 600с / 50.0%",
        "Зачёт залога (50.0%):",
        "Язык / Автоцена:"
    };
    const char* leftLabelsEn[] = {
        "Price Multiplier: 5.00x",
        "Vehicles: 500%",
        "Trailers: 500%",
        "Attachments: 500%",
        "Sell Mod Items: 95%",
        "Test Drive: 600s / 50.0%",
        "Credit TD fee (50.0%):",
        "Language / Auto-price:"
    };
    float maxLeftLabelW = 0.0f;
    for (size_t i = 0; i < 8; ++i) {
        maxLeftLabelW = (std::max)(maxLeftLabelW, MeasureText(ui, ru ? leftLabelsRu[i] : leftLabelsEn[i], fontH).x);
    }
    const float valColX = std::round(maxLeftLabelW + probeM.win_pad_x + probeM.sp_med * 1.5f);

    const float stepBtnW = (std::max)(
        (std::max)(MeasureBtnW(ui, "-0.05", probeM), MeasureBtnW(ui, "+0.05", probeM)),
        (std::max)(MeasureBtnW(ui, "-10%", probeM), MeasureBtnW(ui, "+10%", probeM))
    );
    const float toggleBtnW = (std::max)(
        MeasureBtnW(ui, ru ? "ВКЛ" : "ON", probeM),
        MeasureBtnW(ui, ru ? "ВЫКЛ" : "OFF", probeM)
    );
    const float tinyStepW = (std::max)(MeasureBtnW(ui, "-1%", probeM), MeasureBtnW(ui, "+1%", probeM));

    const float multRowW =
        valColX + stepBtnW * 2.0f + probeM.sp_small + probeM.sp_med +
        MeasureBtnW(ui, "0.5x", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "0.75x", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "1x", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "1.5x", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "2x", probeM) + probeM.win_pad_x + probeM.scrollbar_w;

    const float tdRowW =
        valColX + toggleBtnW + probeM.sp_med +
        MeasureBtnW(ui, ru ? "1м" : "1m", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "2м" : "2m", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "3м" : "3m", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "5м" : "5m", probeM) + probeM.sp_small +
        tinyStepW * 2.0f + probeM.sp_small + probeM.win_pad_x + probeM.scrollbar_w;

    const float langRowW =
        valColX +
        MeasureBtnW(ui, "auto", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "EN", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "RU", probeM) + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Автоцена: ВЫКЛ" : "Auto-price: OFF", probeM) + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Цель в HUD: ВЫКЛ" : "Goal HUD: OFF", probeM) + probeM.win_pad_x + probeM.scrollbar_w;

    const float previewHdrW = MeasureText(
        ui,
        ru ? "Предпросмотр влияния настроек на цены (База x Множитель x %Кат -> Итог):"
           : "Live Price Impact Preview (Base x Mult x Cat% -> Final):",
        fontH
    ).x;

    const float previewSampleW = MeasureText(
        ui,
        ru ? "Vertex JC1813 (2004)..: 160,000 x 1.00 x 100% -> 160,000 (ТД 8,000 | Прод. +128,000)"
           : "Vertex JC1813 (2004)..: 160,000 x 1.00 x 100% -> 160,000 (TD 8,000 | Sell +128,000)",
        fontH
    ).x + probeM.win_pad_x * 2.0f + probeM.scrollbar_w;

    const float actionsRowW =
        MeasureBtnW(ui, ru ? "Применить и сохранить *" : "Apply & Save *", probeM) + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Перечитать с диска" : "Reload from Disk", probeM) + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Сбросить к стандарту" : "Reset to Defaults", probeM);

    const float catFilterRow1W =
        MeasureBtnW(ui, ru ? "Все" : "All", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Некупл." : "Unowned", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Мои" : "Owned", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "По карману" : "Affordable", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "* Избранное" : "* Favorites", probeM) + probeM.sp_wide +
        MeasureBtnW(ui, ru ? "Пак: Mercedes-Benz G 350..." : "Pack: Mercedes-Benz G 350...", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "X", probeM);

    const float catFilterRow2W =
        MeasureBtnW(ui, ru ? "Все кат." : "All Cat", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Техника" : "Vehicles", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Прицепы" : "Trailers", probeM) + probeM.sp_small +
        MeasureBtnW(ui, ru ? "Обвесы" : "Attach.", probeM) + probeM.sp_med +
        MeasureBtnW(ui, ru ? "Цена:Все" : "Price:All", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "<25k", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "25-150k", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "150-400k", probeM) + probeM.sp_small +
        MeasureBtnW(ui, "400k+", probeM);

    const float historySummaryW = MeasureText(
        ui,
        ru ? "Покупки (99): -9,999,999 кр | Продажи (99): +9,999,999 кр | Аренда (99): -999,999 кр (зачтено +999,999)"
           : "Buys (99): -9,999,999 cr | Sells (99): +9,999,999 cr | Test Drives (99): -999,999 cr (credited +999,999)",
        fontH
    ).x;

    const float portfolioModeW = MeasureText(
        ui,
        ru ? "Режим: Кооп (Синк с хостом) | Мод-пиров (хост): 16 | Бэкапы: main=OK, local=OK"
           : "Mode: Co-op (Vanilla host) | Modded peers (host): 16 | Backups: main=OK, local=OK",
        fontH
    ).x;

    const float cfgBannerW = hasCfgIssue
        ? MeasureText(
              ui,
              ru ? "! Обнаружена ошибка конфигурации (экономика защищена через резервную копию .bak)"
                 : "! Config parse issue detected (protected via .bak fallback)",
              fontH
          ).x
        : 0.0f;

    float widestRow = headerRowW;
    widestRow = (std::max)(widestRow, presetsRowW);
    widestRow = (std::max)(widestRow, multRowW);
    widestRow = (std::max)(widestRow, tdRowW);
    widestRow = (std::max)(widestRow, langRowW);
    widestRow = (std::max)(widestRow, previewHdrW);
    widestRow = (std::max)(widestRow, previewSampleW);
    widestRow = (std::max)(widestRow, actionsRowW);
    widestRow = (std::max)(widestRow, catFilterRow1W);
    widestRow = (std::max)(widestRow, catFilterRow2W);
    widestRow = (std::max)(widestRow, historySummaryW);
    widestRow = (std::max)(widestRow, portfolioModeW);
    widestRow = (std::max)(widestRow, cfgBannerW);

    PanelLayoutInput layoutIn{};
    layoutIn.disp_size = dispSize;
    layoutIn.font_h = fontH;
    layoutIn.max_row_w = widestRow;
    layoutIn.header_row_w = headerRowW;
    layoutIn.presets_row_w = presetsRowW;
    layoutIn.has_config_banner = hasCfgIssue;
    layoutIn.pack_picker_open = g_ui.packPickerOpen;
    layoutIn.has_notice = !ctx.prefs_available || g_ui.notice != Notice::None;
    const PanelLayoutMetrics layout = ComputeEconomyPanelLayout(layoutIn);

    const bool viewportOrFontChanged =
        !g_ui.hasInitialLayout ||
        std::fabs(dispSize.x - g_ui.lastDispW) > 1.5f ||
        std::fabs(dispSize.y - g_ui.lastDispH) > 1.5f ||
        std::fabs(fontH - g_ui.lastFontH) > 1.5f;
    const bool langChanged = g_ui.hasInitialLayout && (ru != g_ui.lastUseRu);
    const int winLayoutCond = (viewportOrFontChanged || langChanged) ? kCondAlways : kCondFirstUseEver;

    const Vec2 winPos{ dispSize.x - layout.toggle_margin_x, layout.panel_top_y };
    const Vec2 winPivot{ 1.0f, 0.0f };
    ui.set_next_window_pos(&winPos, winLayoutCond, &winPivot);
    if (ui.set_next_window_size) {
        const Vec2 winSz{ layout.panel_w, layout.panel_h };
        ui.set_next_window_size(&winSz, winLayoutCond);
    }

    g_ui.hasInitialLayout = true;
    g_ui.lastDispW = dispSize.x;
    g_ui.lastDispH = dispSize.y;
    g_ui.lastFontH = fontH;
    g_ui.lastUseRu = ru;

    ui.push_style_color_u32(kColWindowBg, PackCol(16, 21, 30, 242));
    ui.push_style_color_u32(kColChildBg,  PackCol(22, 28, 40, 220));
    ui.push_style_color_u32(kColBorder,   PackCol(64, 166, 212, 235));

    if (ui.begin("##dtme_economy_main_panel", nullptr, kMainPanelFlags)) {
        // Header + tabs + close button (on cramped viewports, keep X beside title and wrap tabs to line 2)
        ui.text_colored(&kColCyan, "%s", "Dirt Town: Mod Economy v1.3.0");
        auto closeButton = [&]() {
            ui.same_line(0.0f, layout.sp_wide);
            if (StyledButton(ui, " X ##dtme_close", PackCol(150, 44, 44, 235), PackCol(186, 58, 58, 250), PackCol(118, 32, 32, 255))) {
                SetEconomyPanelOpen(false);
            }
        };
        if (layout.header_wrap) closeButton();
        else ui.same_line(0.0f, layout.sp_wide);
        if (ChipButton(ui, ru ? "Настройки##tab0" : "Settings##tab0", g_ui.activeTab == 0)) SetEconomyActiveTab(0);
        ui.same_line(0.0f, layout.sp_small);
        if (ChipButton(ui, ru ? "Каталог##tab1" : "Catalog##tab1", g_ui.activeTab == 1)) SetEconomyActiveTab(1);
        ui.same_line(0.0f, layout.sp_small);
        if (ChipButton(ui, ru ? "План##tab4" : "Plan##tab4", g_ui.activeTab == 4)) SetEconomyActiveTab(4);
        ui.same_line(0.0f, layout.sp_small);
        if (ChipButton(ui, ru ? "История##tab2" : "History##tab2", g_ui.activeTab == 2)) SetEconomyActiveTab(2);
        ui.same_line(0.0f, layout.sp_small);
        if (ChipButton(ui, ru ? "Портфель##tab3" : "Portfolio##tab3", g_ui.activeTab == 3)) SetEconomyActiveTab(3);
        if (!layout.header_wrap) closeButton();
        RenderPreferenceNotice(ctx, layout);

        if (g_ui.activeTab == 4) {
            RenderPlanTab(ctx, layout);
        } else if (g_ui.activeTab == 0) {
            RenderSettingsTab(ctx, layout, valColX);
        } else if (g_ui.activeTab == 1) {
            RenderCatalogTab(ctx, layout);
        } else if (g_ui.activeTab == 2) {
            RenderHistoryTab(ctx, layout);
        } else {
            RenderPortfolioTab(ctx, layout);
        }
    }
    ui.end();
    ui.pop_style_color(3);
}

} // namespace dtme::ui
