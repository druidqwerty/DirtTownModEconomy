#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace dtme::profile {

inline constexpr size_t kMaxHistoryEntries = 200;

enum class HistoryKind : uint8_t {
    Buy = 0,
    BuyWithTdCredit = 1,
    Sell = 2,
    TestDrive = 3,
};

struct HistoryEntry {
    std::string timestamp;    // "YYYY-MM-DD HH:MM" (local time)
    HistoryKind kind = HistoryKind::Buy;
    std::string item_id;
    std::string display_name;
    double amount_delta = 0.0;   // negative for buy/td fee, positive for sell refund
    double credit_applied = 0.0; // >0 for BuyWithTdCredit
    double balance_after = 0.0;
    std::string context;      // "SP", "Host", "Co-op"
};

struct HistorySummary {
    double total_spent = 0.0;
    double total_refunded = 0.0;
    double total_td_fees = 0.0;
    double total_td_credited = 0.0;
    size_t buy_count = 0;
    size_t sell_count = 0;
    size_t td_count = 0;
};

struct ProfilePrefs {
    std::unordered_set<std::string> favorites;
    std::string goal_item_id;
    bool show_goal_in_hud = true;
};

std::string CurrentLocalTimestamp();
const char* HistoryKindToString(HistoryKind kind);
bool ParseHistoryKind(const std::string& s, HistoryKind& out);

class ProfileStore {
public:
    bool Load(const std::wstring& playerDir);

    bool AppendHistory(const HistoryEntry& entry);
    bool SaveHistory() const;

    bool ToggleFavorite(const std::string& itemId);
    bool IsFavorite(const std::string& itemId) const;
    bool SetGoalItem(const std::string& itemId);
    bool SetShowGoalInHud(bool show);
    bool SavePrefs() const;

    bool IsLoaded() const { return loaded_; }
    const std::wstring& PlayerDir() const { return player_dir_; }
    const std::vector<HistoryEntry>& History() const { return history_; }
    const ProfilePrefs& Prefs() const { return prefs_; }
    HistorySummary ComputeSummary() const;

private:
    std::wstring player_dir_;
    std::vector<HistoryEntry> history_;
    ProfilePrefs prefs_;
    bool loaded_ = false;
    bool history_load_failed_ = false;
    bool prefs_load_failed_ = false;
};

} // namespace dtme::profile
