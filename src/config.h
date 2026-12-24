#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dtme {

struct ItemPriceRule {
    double price = 0.0;       // <= 0.0 or free==true means keep free
    bool has_price = false;
    bool free = false;
    std::string tagline_en;
    std::string tagline_ru;
};

struct Settings {
    bool enabled = true;
    std::string language = "auto";  // "auto", "en", "ru"
    double price_multiplier = 1.0;
    double vehicle_price_percent = 100.0;
    double trailer_price_percent = 100.0;
    double attachment_price_percent = 100.0;
    bool auto_price_unlisted = true;
    double default_vehicle_price = 125000.0;
    double default_trailer_price = 24500.0;
    double default_attachment_price = 9000.0;
    bool require_mod_in_coop = true;
    bool allow_sell_mod_items = true;
    double sell_refund_percent = 80.0;     // clamped [0.0, 95.0], invalid/neg -> 80.0
    bool allow_test_drive = true;
    int test_drive_duration_sec = 180;     // clamped [30, 600], invalid/<=0 -> 180
    double test_drive_fee_percent = 5.0;   // clamped [0.0, 50.0], invalid/neg -> 5.0
    bool debug_log = false;
};

struct Config {
    Settings settings;
    std::unordered_map<std::string, ItemPriceRule> items;
    bool loaded_from_file = false;
    std::wstring primary_path;
};

struct StationItemInfo {
    std::string id;
    std::string display_name;
    uint8_t cat = 0; // 0=vehicle, 1=attachment, 2=trailer, 3=material
};

struct BuiltShopAppend {
    std::string toml_text;
    size_t explicit_count = 0;
    size_t auto_priced_count = 0;
    size_t skipped_free_count = 0;
};

bool ParseConfigToml(const std::string& content, Config& cfg, std::string* errOut = nullptr);
bool LoadConfigFromDir(const std::wstring& dir, Config& cfg);
bool ShouldUseRussian(const Settings& settings);
double RoundBalancedPrice(double raw);
double EstimatePriceFromItemToml(const std::string& itemTomlText, uint8_t cat, const Settings& settings);
double ComputeUnscaledBasePrice(
    const Config& cfg,
    const std::string& itemId,
    uint8_t cat,
    const std::string* itemTomlText = nullptr
);
std::unordered_map<std::string, std::string> ScanUnlistedModItemTomls(const std::vector<std::string>& unlistedIds);
std::string EscapeTomlString(const std::string& s);
bool IsValidItemId(const std::string& id);
BuiltShopAppend BuildModShopToml(
    const Config& cfg,
    const std::vector<StationItemInfo>& modItems,
    bool useRussian,
    const std::unordered_map<std::string, std::string>* unlistedTomlMap = nullptr
);

} // namespace dtme
