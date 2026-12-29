// Exercise the production panel with real ImGui layout and input dispatch. This
// executable creates no window, uses no game files, and never sends system input.
#include "economy_ui.h"
#include "imgui.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

namespace {
using namespace dtme::ui;
using dtme::profile::PurchasePlan;

static_assert(IMGUI_VERSION_NUM == 19290, "Use the version vendored by Dirt Town staging5");
static_assert(offsetof(ImGuiIO, DisplaySize) == 0x08);
static_assert(ImGuiCol_Button == kColButton && ImGuiCol_ButtonHovered == kColButtonHovered &&
              ImGuiCol_ButtonActive == kColButtonActive);
static_assert(ImGuiWindowFlags_NoFocusOnAppearing == (1 << 12));
static_assert(ImGuiHoveredFlags_AllowWhenDisabled == (1 << 10));

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::map<std::string, ImVec2> buttons;

bool Button(const char* label, const Vec2* size) {
    const bool pressed = ImGui::Button(label, {size->x, size->y});
    const auto* id = std::strstr(label, "##");
    if (id && ImGui::IsItemVisible()) {
        const auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
        buttons[id] = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
        const auto text = ImGui::CalcTextSize(label, nullptr, true);
        Require(hi.x - lo.x + 1.0f >= text.x + 2 * ImGui::GetStyle().FramePadding.x,
                std::string("Clipped button: ") + label);
    }
    return pressed;
}

void Text(const Vec4* c, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ImGui::TextColoredV({c->x, c->y, c->z, c->w}, fmt, args);
    va_end(args);
}

ImGuiApi PanelApi() {
    ImGuiApi a{};
    a.begin = ImGui::Begin;
    a.end = ImGui::End;
    a.button = Button;
    a.same_line = ImGui::SameLine;
    a.begin_disabled = ImGui::BeginDisabled;
    a.end_disabled = ImGui::EndDisabled;
    a.text_colored = Text;
    a.push_style_color_u32 = [](int id, uint32_t color) { ImGui::PushStyleColor(id, color); };
    a.pop_style_color = ImGui::PopStyleColor;
    a.is_item_hovered = ImGui::IsItemHovered;
    a.set_tooltip = ImGui::SetTooltip;
    a.set_next_window_pos = [](const Vec2* p, int cond, const Vec2* pivot) {
        ImGui::SetNextWindowPos({p->x, p->y}, cond, {pivot->x, pivot->y});
    };
    a.set_next_window_size = [](const Vec2* s, int cond) { ImGui::SetNextWindowSize({s->x, s->y}, cond); };
    a.set_next_item_width = ImGui::SetNextItemWidth;
    a.begin_child = [](const char* id, const Vec2* s, int child, int flags) {
        return ImGui::BeginChild(id, {s->x, s->y}, child, flags);
    };
    a.end_child = ImGui::EndChild;
    a.get_io = []() -> void* { return &ImGui::GetIO(); };
    a.calc_text_size = [](const char* s, const char* end, bool hide, float wrap) {
        const auto v = ImGui::CalcTextSize(s, end, hide, wrap);
        return Vec2{v.x, v.y};
    };
    return a;
}

struct State {
    PurchasePlan plan;
    std::string selected = "loader";
    std::string goal;
    int writes = 0;
};

void Run(float width, float height, float font, bool russian) {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = {width, height};
    io.DeltaTime = 1.0f / 60.0f;
    // No renderer backend: bake a static atlas. Minimal Windows runners may lack Segoe UI.
    const char* fontFile = "C:/Windows/Fonts/segoeui.ttf";
    FILE* file = nullptr;
    if (fopen_s(&file, fontFile, "rb") == 0) {
        fclose(file);
        Require(io.Fonts->AddFontFromFileTTF(fontFile, font, nullptr, io.Fonts->GetGlyphRangesCyrillic()) != nullptr, "Font load");
    } else {
        ImFontConfig fc{};
        fc.SizePixels = font;
        io.Fonts->AddFontDefault(&fc);
    }
    unsigned char* pixels = nullptr;
    int atlasW = 0, atlasH = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasW, &atlasH);
    Require(pixels && atlasW && atlasH, "Font atlas");
    auto& style = ImGui::GetStyle();
    style.FramePadding = {font * 0.60f, font * 0.30f};
    style.WindowPadding = {font * 0.5f, font * 0.5f};
    style.ItemSpacing = {font * 0.30f, font * 0.40f};

    State state;
    EconomyPanelContext ctx{};
    ctx.imgui = PanelApi();
    ctx.user = &state;
    ctx.use_ru = russian;
    ctx.credits = 125000;
    ctx.prefs_available = ctx.history_available = ctx.full_data_populated = true;
    ctx.can_select_shop_item = ctx.selected_is_mod = true;
    ctx.on_set_plan = [](void* user, const PurchasePlan& plan) {
        auto& s = *static_cast<State*>(user);
        if (!plan.IsValid()) return false;
        s.plan = plan;
        ++s.writes;
        return true;
    };
    ctx.on_select_shop_item = [](void* user, const std::string& id, uint8_t) { static_cast<State*>(user)->selected = id; };
    ctx.on_set_goal = [](void* user, const std::string& id) { static_cast<State*>(user)->goal = id; return true; };
    auto add = [&](const char* id, const char* name, double price, bool favorite) {
        CatalogRow row{};
        row.id = id;
        row.display_name = name;
        row.shop_price = price;
        row.mod_id = row.mod_name = favorite ? "other" : "fleet";
        row.is_favorite = favorite;
        ctx.catalog.push_back(row);
    };
    add("loader", "Wheel loader", 95000, false);
    add("crane", "Crane", 80000, false);
    add("tool", "Bucket", 20000, true);
    ctx.catalog.back().cat = 1;
    ResetUiState();
    SetEconomyPanelOpen(true);
    SetEconomyActiveTab(1);
    auto frame = [&]() {
        buttons.clear();
        ImGui::NewFrame();
        ctx.plan = state.plan;
        ctx.selected_item_id = state.selected;
        ctx.goal_item_id = state.goal;
        RenderEconomyPanelToggleAndWindow(ctx);
        ImGui::Render();
        Require(ImGui::GetDrawData()->TotalVtxCount > 0, "Empty frame");
    };
    auto click = [&](const std::string& id) {
        frame();
        frame();
        Require(buttons.count(id) != 0, "Button not visible: " + id);
        const auto pos = buttons.at(id);
        io.AddMousePosEvent(pos.x, pos.y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        frame();
    };
    click("##plan_loader");
    Require(state.plan.item_ids.size() == 1, "Add from catalog");
    click("##plan_pack");
    click("##tab4");
    click("##plan_favs");
    Require(state.plan.item_ids.size() == 3, "Pack + favorites");
    click("##res25");
    click("##target_crane");
    click("##order_cheapest");
    click("##plan_next");
    Require(state.selected == "tool" && state.goal == "crane" && state.plan.cheapest_first &&
            state.plan.reserve == 25000 && state.writes == 5, "Wrong plan, goal or selection");
    click("##plan_clear");
    click("##plan_cancel");
    click("##tab2");
    click("##hc3");
    click("##hf_item");
    Require(buttons.count("##hf_clear_item") != 0, "Filter chip not visible");
    click("##tab3");
    click("##tab0");
    click("##tab4");
    Require(state.writes == 5 && buttons.count("##plan_clear"), "Unexpected edit on tab change");
    std::printf("PASS: real ImGui %s, %.0fx%.0f, %s\n", ImGui::GetVersion(), width, height, russian ? "RU" : "EN");
    ImGui::DestroyContext();
}
} // namespace

int main() {
    try {
        for (bool russian : {false, true}) {
            Run(1280, 720, 14, russian);
            Run(1920, 1080, 15, russian);
            Run(3840, 2160, 30, russian);
        }
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "FAIL: %s\n", ex.what());
        return 1;
    }
}
