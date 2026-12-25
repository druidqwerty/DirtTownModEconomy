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
    bool test_drive_credit_on_buy = true;  // credit paid Test Drive fee toward purchase while active
    bool debug_log = false;
};

enum class EconomyPresetId : uint8_t {
    EasyStart = 0,
    Standard = 1,
    Hardcore = 2,
    FreeAttachments = 3,
};

struct ConfigHealth {
    bool main_present = false;
    bool main_parse_ok = true;
    bool main_used_backup = false;
    bool main_backup_exists = false;
    std::string main_error;

    bool local_present = false;
    bool local_parse_ok = true;
    bool local_used_backup = false;
    bool local_backup_exists = false;
    std::string local_error;

    bool HasAnyIssue() const {
        return !main_parse_ok || !local_parse_ok || main_used_backup || local_used_backup;
    }
};

struct AutoPricedItemInfo {
    std::string id;
    std::string display_name;
    uint8_t cat = 0;
    double unscaled_base = 0.0;
    double final_price = 0.0;
};

struct PricePreviewBreakdown {
    double unscaled_base = 0.0;
    double cur_multiplier = 1.0;
    double cur_cat_percent = 100.0;
    double cur_price = 0.0;
    double cur_td_fee = 0.0;
    double cur_sell_refund = 0.0;

    double new_multiplier = 1.0;
    double new_cat_percent = 100.0;
    double new_price = 0.0;
    double new_td_fee = 0.0;
    double new_sell_refund = 0.0;

    bool is_free_now = false;
    bool is_free_new = false;
    bool is_auto_priced = false;
};

struct ModItemCatalogMeta {
    std::string mod_id;
    std::string mod_name;
    double mass_kg = 0.0;
    double power_kw = 0.0;
    size_t ram_count = 0;
    bool has_container = false;
    bool has_bucket = false;
    bool has_jaw = false;
    bool has_belt = false;
    bool has_winch = false;
    bool specs_loaded = false;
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
    std::vector<AutoPricedItemInfo> auto_priced_items;
};

bool ParseConfigToml(const std::string& content, Config& cfg, std::string* errOut = nullptr);
bool LoadConfigFromDir(const std::wstring& dir, Config& cfg);
bool LoadConfigFromDirWithHealth(
    const std::wstring& dir,
    Config& cfg,
    Config* baseOnlyOut = nullptr,
    ConfigHealth* healthOut = nullptr
);
bool LoadLocalItemOverridesOnly(
    const std::wstring& dir,
    std::unordered_map<std::string, ItemPriceRule>& outOverrides
);
bool SaveLocalOverridesAtomic(
    const std::wstring& dir,
    const Settings& settings,
    const std::unordered_map<std::string, ItemPriceRule>& localItemOverrides,
    std::string* errOut = nullptr
);
bool RestoreConfigFromBackup(
    const std::wstring& dir,
    bool localFile,
    std::string* errOut = nullptr
);
bool ResetLocalOverrides(
    const std::wstring& dir,
    std::string* errOut = nullptr
);
bool ExportAutoPricedDraftFile(
    const std::wstring& dir,
    const std::vector<AutoPricedItemInfo>& items,
    std::string* errOut = nullptr
);
void ApplyEconomyPreset(Settings& settings, EconomyPresetId preset);
PricePreviewBreakdown ComputePricePreview(
    const Config& curCfg,
    const Settings& draftSettings,
    const std::string& itemId,
    uint8_t cat,
    const std::string* unlistedTomlText = nullptr
);
std::unordered_map<std::string, ModItemCatalogMeta> ScanInstalledModCatalogMeta();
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
