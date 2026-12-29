#include "profile_store.h"

#include "config.h"
#include "logger.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>

namespace dtme::profile {
namespace {

constexpr wchar_t kHistoryFileName[] = L"mod_economy_history.toml";
constexpr wchar_t kPrefsFileName[]   = L"mod_economy_prefs.toml";
constexpr size_t kMaxStoreFileBytes  = 512u * 1024u;

std::wstring JoinPath(const std::wstring& dir, const wchar_t* name) {
    if (dir.empty()) {
        return name;
    }
    std::wstring out = dir;
    if (out.back() != L'\\' && out.back() != L'/') {
        out.push_back(L'\\');
    }
    out.append(name);
    return out;
}

enum class FileReadStatus {
    Ok,
    NotFound,
    IoError,
};

FileReadStatus ReadUtf8FileStatus(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            return FileReadStatus::NotFound;
        }
        return FileReadStatus::IoError;
    }

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 ||
        static_cast<uint64_t>(sz.QuadPart) > kMaxStoreFileBytes) {
        CloseHandle(h);
        return FileReadStatus::IoError;
    }

    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t total = 0;
    while (total < out.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min)(out.size() - total, static_cast<size_t>(65536)));
        DWORD got = 0;
        if (!ReadFile(h, out.data() + total, chunk, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return FileReadStatus::IoError;
        }
        total += got;
    }
    CloseHandle(h);
    return FileReadStatus::Ok;
}

bool AtomicWriteUtf8File(const std::wstring& targetPath, const std::string& data) {
    if (data.size() > kMaxStoreFileBytes) {
        return false; // Never replace a readable store with one the loader would reject.
    }
    const std::wstring tmpPath = targetPath + L".tmp";
    HANDLE h = CreateFileW(
        tmpPath.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }

    size_t total = 0;
    bool writeOk = true;
    while (total < data.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min)(data.size() - total, static_cast<size_t>(65536)));
        DWORD written = 0;
        if (!WriteFile(h, data.data() + total, chunk, &written, nullptr) || written != chunk) {
            writeOk = false;
            break;
        }
        total += written;
    }
    if (writeOk) {
        writeOk = (FlushFileBuffers(h) != FALSE);
    }
    CloseHandle(h);

    if (!writeOk) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    if (!MoveFileExW(tmpPath.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

std::string Trim(std::string_view sv) {
    size_t b = 0;
    while (b < sv.size() && (sv[b] == ' ' || sv[b] == '\t' || sv[b] == '\r' || sv[b] == '\n')) {
        ++b;
    }
    size_t e = sv.size();
    while (e > b && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) {
        --e;
    }
    return std::string(sv.substr(b, e - b));
}

void StripUtf8Bom(std::string_view& sv) {
    if (sv.size() >= 3 &&
        static_cast<unsigned char>(sv[0]) == 0xEF &&
        static_cast<unsigned char>(sv[1]) == 0xBB &&
        static_cast<unsigned char>(sv[2]) == 0xBF) {
        sv.remove_prefix(3);
    }
}

std::string StripComment(std::string_view line) {
    bool inStr = false;
    bool esc = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (inStr) {
            if (esc) {
                esc = false;
            } else if (ch == '\\') {
                esc = true;
            } else if (ch == '"') {
                inStr = false;
            }
        } else {
            if (ch == '"') {
                inStr = true;
            } else if (ch == '#') {
                return Trim(line.substr(0, i));
            }
        }
    }
    return Trim(line);
}

bool ParseQuotedString(std::string_view raw, std::string& out) {
    out.clear();
    if (raw.size() < 2 || raw.front() != '"' || raw.back() != '"') {
        return false;
    }
    raw.remove_prefix(1);
    raw.remove_suffix(1);
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        const char ch = raw[i];
        if (ch == '\\') {
            if (i + 1 >= raw.size()) {
                return false;
            }
            const char nx = raw[++i];
            switch (nx) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(nx); break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return true;
}

bool ParseDoubleStrict(const std::string& s, double& out) {
    if (s.empty()) {
        return false;
    }
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (!end || end == s.c_str() || *end != '\0' || !std::isfinite(v)) {
        return false;
    }
    out = v;
    return true;
}

std::string FormatMoney(double v) {
    if (!std::isfinite(v)) {
        v = 0.0;
    }
    char buf[64]{};
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.2f", v);
    return buf;
}

bool HasUnexpectedControlChar(std::string_view sv) {
    for (unsigned char ch : sv) {
        if ((ch < 0x20u && ch != '\t' && ch != '\r' && ch != '\n') || ch == 0x7Fu) {
            return true;
        }
    }
    return false;
}

bool ParseHistoryToml(const std::string& content, std::vector<HistoryEntry>& out) {
    out.clear();
    std::string_view view(content);
    StripUtf8Bom(view);
    if (HasUnexpectedControlChar(view)) {
        return false;
    }

    bool inEntry = false;
    HistoryEntry cur{};
    bool hasKind = false;

    auto flush = [&]() {
        if (inEntry && hasKind && !cur.item_id.empty()) {
            if (cur.display_name.empty()) {
                cur.display_name = cur.item_id;
            }
            if (cur.context.empty()) {
                cur.context = "SP";
            }
            out.push_back(cur);
        }
        cur = HistoryEntry{};
        hasKind = false;
    };

    size_t pos = 0;
    while (pos <= view.size()) {
        const size_t nl = view.find('\n', pos);
        const std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);
        const std::string line = StripComment(rawLine);

        if (!line.empty()) {
            if (line == "[[entry]]") {
                flush();
                inEntry = true;
            } else if (line.front() == '[') {
                if (line.back() != ']') {
                    out.clear();
                    return false;
                }
                flush();
                inEntry = false;
            } else if (inEntry) {
                const size_t eq = line.find('=');
                if (eq == std::string::npos) {
                    out.clear();
                    return false;
                }
                const std::string key = Trim(std::string_view(line).substr(0, eq));
                const std::string val = Trim(std::string_view(line).substr(eq + 1));
                if (key.empty() || val.empty()) {
                    out.clear();
                    return false;
                }
                std::string strVal;
                double numVal = 0.0;
                if (key == "time" && ParseQuotedString(val, strVal)) {
                    cur.timestamp = std::move(strVal);
                } else if (key == "kind" && ParseQuotedString(val, strVal)) {
                    hasKind = ParseHistoryKind(strVal, cur.kind);
                } else if (key == "item" && ParseQuotedString(val, strVal)) {
                    if (dtme::IsValidItemId(strVal)) {
                        cur.item_id = std::move(strVal);
                    }
                } else if (key == "name" && ParseQuotedString(val, strVal)) {
                    cur.display_name = std::move(strVal);
                } else if (key == "delta" && ParseDoubleStrict(val, numVal)) {
                    cur.amount_delta = numVal;
                } else if (key == "credit" && ParseDoubleStrict(val, numVal)) {
                    cur.credit_applied = (std::max)(0.0, numVal);
                } else if (key == "balance" && ParseDoubleStrict(val, numVal)) {
                    cur.balance_after = (std::max)(0.0, numVal);
                } else if (key == "ctx" && ParseQuotedString(val, strVal)) {
                    cur.context = std::move(strVal);
                }
            } else {
                // Non-empty non-comment garbage outside any section
                out.clear();
                return false;
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
    flush();

    if (out.size() > kMaxHistoryEntries) {
        out.erase(out.begin(), out.end() - static_cast<ptrdiff_t>(kMaxHistoryEntries));
    }
    return true;
}

// Saved class IDs use the game's bare ASCII alphabet. A partial parse must not
// silently discard the rest of a player's list on the next preference write.
bool ParseIdList(std::string_view value, bool plan, ProfilePrefs& prefs) {
    if (value.size() < 2 || value.front() != '[' || value.back() != ']') return false;
    value.remove_prefix(1);
    value.remove_suffix(1);
    while (!value.empty()) {
        const size_t comma = value.find(',');
        const std::string token = Trim(value.substr(0, comma));
        if (token.empty() && comma == std::string_view::npos) break; // [] or trailing comma
        if (token.size() < 3 || token.front() != '"' || token.back() != '"') return false;
        auto id = token.substr(1, token.size() - 2);
        if (!IsValidItemId(id)) return false;
        if (plan) {
            if (prefs.plan.item_ids.size() >= kMaxPlanItems || prefs.plan.Contains(id)) return false;
            prefs.plan.item_ids.push_back(std::move(id));
        } else {
            prefs.favorites.insert(std::move(id));
        }
        if (comma == std::string_view::npos) break;
        value.remove_prefix(comma + 1);
    }
    return true;
}

bool ParsePrefsToml(const std::string& content, ProfilePrefs& out) {
    std::string_view view(content);
    StripUtf8Bom(view);
    if (HasUnexpectedControlChar(view)) return false;
    ProfilePrefs parsed{};
    bool inPrefs = false;
    std::unordered_set<std::string> keys;
    auto readLine = [&view]() {
        const size_t nl = view.find('\n');
        auto line = StripComment(view.substr(0, nl));
        view.remove_prefix(nl == std::string_view::npos ? view.size() : nl + 1);
        return line;
    };
    while (!view.empty()) {
        const std::string line = readLine();
        if (line.empty()) continue;
        if (line == "[prefs]" && !inPrefs) {
            inPrefs = true;
            continue;
        }
        const size_t eq = line.find('=');
        if (!inPrefs || eq == std::string::npos) return false;
        const auto key = Trim(std::string_view(line).substr(0, eq));
        auto val = Trim(std::string_view(line).substr(eq + 1));
        if (key.empty() || val.empty() || !keys.insert(key).second) return false;
        if (key == "goal_item_id") {
            if (val.find('\\') != std::string::npos || !ParseQuotedString(val, parsed.goal_item_id) ||
                (!parsed.goal_item_id.empty() && !IsValidItemId(parsed.goal_item_id))) return false;
        } else if (key == "show_goal_in_hud" || key == "plan_cheapest_first") {
            if (val != "true" && val != "false") return false;
            bool& flag = key == "show_goal_in_hud" ? parsed.show_goal_in_hud : parsed.plan.cheapest_first;
            flag = val == "true";
        } else if (key == "plan_reserve") {
            const auto end = val.data() + val.size();
            const auto result = std::from_chars(val.data(), end, parsed.plan.reserve);
            if (result.ec != std::errc{} || result.ptr != end) return false;
        } else if (key == "favorites" || key == "plan_items") {
            if (val.front() != '[') return false;
            while (val.back() != ']' && !view.empty()) {
                const auto continuation = readLine();
                if (!continuation.empty()) {
                    val += ' ';
                    val += continuation;
                }
            }
            if (!ParseIdList(val, key == "plan_items", parsed)) return false;
        } else {
            return false; // unknown schema: don't overwrite it
        }
    }
    if (!parsed.plan.IsValid()) return false;
    out = std::move(parsed);
    return true;
}

} // namespace

std::string CurrentLocalTimestamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[32]{};
    _snprintf_s(
        buf,
        sizeof(buf),
        _TRUNCATE,
        "%04u-%02u-%02u %02u:%02u",
        static_cast<unsigned>(st.wYear),
        static_cast<unsigned>(st.wMonth),
        static_cast<unsigned>(st.wDay),
        static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute)
    );
    return buf;
}

const char* HistoryKindToString(HistoryKind kind) {
    switch (kind) {
        case HistoryKind::Buy:             return "buy";
        case HistoryKind::BuyWithTdCredit: return "buy_td_credit";
        case HistoryKind::Sell:            return "sell";
        case HistoryKind::TestDrive:       return "test_drive";
    }
    return "buy";
}

bool ParseHistoryKind(const std::string& s, HistoryKind& out) {
    if (s == "buy") {
        out = HistoryKind::Buy;
        return true;
    }
    if (s == "buy_td_credit") {
        out = HistoryKind::BuyWithTdCredit;
        return true;
    }
    if (s == "sell") {
        out = HistoryKind::Sell;
        return true;
    }
    if (s == "test_drive") {
        out = HistoryKind::TestDrive;
        return true;
    }
    return false;
}

bool ProfileStore::Load(const std::wstring& playerDir) {
    player_dir_ = playerDir;
    history_.clear();
    prefs_ = ProfilePrefs{};
    loaded_ = false;
    history_load_failed_ = false;
    prefs_load_failed_ = false;

    if (playerDir.empty()) {
        return false;
    }

    std::string histText;
    const FileReadStatus histSt = ReadUtf8FileStatus(JoinPath(playerDir, kHistoryFileName), histText);
    if (histSt == FileReadStatus::Ok) {
        if (!ParseHistoryToml(histText, history_)) {
            history_load_failed_ = true;
            dtme::log::Warn("ProfileStore: corrupt syntax in mod_economy_history.toml; write protection active");
        }
    } else if (histSt == FileReadStatus::IoError) {
        history_load_failed_ = true;
        dtme::log::Warn("ProfileStore: transient I/O error reading mod_economy_history.toml; write protection active");
    }

    std::string prefsText;
    const FileReadStatus prefsSt = ReadUtf8FileStatus(JoinPath(playerDir, kPrefsFileName), prefsText);
    if (prefsSt == FileReadStatus::Ok) {
        if (!ParsePrefsToml(prefsText, prefs_)) {
            prefs_load_failed_ = true;
            dtme::log::Warn("ProfileStore: corrupt syntax in mod_economy_prefs.toml; write protection active");
        }
    } else if (prefsSt == FileReadStatus::IoError) {
        prefs_load_failed_ = true;
        dtme::log::Warn("ProfileStore: transient I/O error reading mod_economy_prefs.toml; write protection active");
    }

    loaded_ = true;
    return !history_load_failed_ && !prefs_load_failed_;
}

bool ProfileStore::AppendHistory(const HistoryEntry& entry) {
    if (!loaded_ || history_load_failed_ || !dtme::IsValidItemId(entry.item_id)) {
        return false;
    }
    HistoryEntry clean = entry;
    if (clean.timestamp.empty()) {
        clean.timestamp = CurrentLocalTimestamp();
    }
    if (clean.display_name.empty()) {
        clean.display_name = clean.item_id;
    }
    if (clean.context.empty()) {
        clean.context = "SP";
    }
    const bool full = history_.size() == kMaxHistoryEntries;
    HistoryEntry oldest{};
    if (full) {
        oldest = std::move(history_.front());
        history_.erase(history_.begin());
    }
    history_.push_back(std::move(clean));
    if (SaveHistory()) {
        return true;
    }
    history_.pop_back();
    if (full) {
        history_.insert(history_.begin(), std::move(oldest));
    }
    return false;
}

bool ProfileStore::SaveHistory() const {
    if (!loaded_ || player_dir_.empty() || history_load_failed_) {
        return false;
    }
    std::string out;
    out.reserve(history_.size() * 160 + 128);
    out += "# Dirt Town: Mod Economy — Informational Transaction History (v1.2.0+)\n";
    out += "# Informational log only; sell refunds are governed exclusively by HMAC ledger.\n\n";

    for (const HistoryEntry& e : history_) {
        out += "[[entry]]\n";
        out += "time = \"" + dtme::EscapeTomlString(e.timestamp) + "\"\n";
        out += "kind = \"" + std::string(HistoryKindToString(e.kind)) + "\"\n";
        out += "item = \"" + dtme::EscapeTomlString(e.item_id) + "\"\n";
        out += "name = \"" + dtme::EscapeTomlString(e.display_name) + "\"\n";
        out += "delta = " + FormatMoney(e.amount_delta) + "\n";
        if (e.credit_applied > 0.0) {
            out += "credit = " + FormatMoney(e.credit_applied) + "\n";
        }
        out += "balance = " + FormatMoney(e.balance_after) + "\n";
        out += "ctx = \"" + dtme::EscapeTomlString(e.context) + "\"\n\n";
    }
    return AtomicWriteUtf8File(JoinPath(player_dir_, kHistoryFileName), out);
}

bool ProfileStore::ToggleFavorite(const std::string& itemId) {
    if (!loaded_ || !dtme::IsValidItemId(itemId)) {
        return false;
    }
    const bool added = prefs_.favorites.insert(itemId).second;
    if (!added) {
        prefs_.favorites.erase(itemId);
    }
    if (SavePrefs()) {
        return true;
    }
    if (added) {
        prefs_.favorites.erase(itemId);
    } else {
        prefs_.favorites.insert(itemId);
    }
    return false;
}

bool ProfileStore::IsFavorite(const std::string& itemId) const {
    return prefs_.favorites.find(itemId) != prefs_.favorites.end();
}

bool ProfileStore::SetGoalItem(const std::string& itemId) {
    if (!loaded_) {
        return false;
    }
    if (!itemId.empty() && !dtme::IsValidItemId(itemId)) {
        return false;
    }
    std::string previous = prefs_.goal_item_id;
    prefs_.goal_item_id = itemId;
    if (SavePrefs()) {
        return true;
    }
    prefs_.goal_item_id.swap(previous);
    return false;
}

bool ProfileStore::SetShowGoalInHud(bool show) {
    if (!loaded_) {
        return false;
    }
    const bool previous = prefs_.show_goal_in_hud;
    prefs_.show_goal_in_hud = show;
    if (SavePrefs()) {
        return true;
    }
    prefs_.show_goal_in_hud = previous;
    return false;
}

bool PurchasePlan::Contains(const std::string& id) const {
    return std::find(item_ids.begin(), item_ids.end(), id) != item_ids.end();
}

bool PurchasePlan::IsValid() const {
    if (reserve < 0 || reserve > kMaxPlanReserve || item_ids.size() > kMaxPlanItems) return false;
    std::unordered_set<std::string_view> seen;
    for (const auto& id : item_ids) {
        if (!IsValidItemId(id) || !seen.insert(id).second) return false;
    }
    return true;
}

bool ProfileStore::SetPurchasePlan(PurchasePlan plan) {
    if (!PrefsAvailable() || !plan.IsValid()) return false;
    std::swap(plan, prefs_.plan);
    if (SavePrefs()) return true;
    std::swap(plan, prefs_.plan);
    return false;
}

bool ProfileStore::SavePrefs() const {
    if (!loaded_ || player_dir_.empty() || prefs_load_failed_) {
        return false;
    }
    std::vector<std::string> sortedFavs(prefs_.favorites.begin(), prefs_.favorites.end());
    std::sort(sortedFavs.begin(), sortedFavs.end());

    std::string out;
    out.reserve(sortedFavs.size() * 28 + 160);
    out += "# Dirt Town: Mod Economy — Local UI Preferences (Favorites, Goal & Purchase Plan)\n\n";
    out += "[prefs]\n";
    out += "goal_item_id = \"" + dtme::EscapeTomlString(prefs_.goal_item_id) + "\"\n";
    out += std::string("show_goal_in_hud = ") + (prefs_.show_goal_in_hud ? "true" : "false") + "\n";
    auto writeIds = [&out](const char* key, const std::vector<std::string>& ids) {
        out += key;
        out += " = [";
        for (size_t i = 0; i < ids.size(); ++i) {
            if (i > 0) out += ", ";
            out += "\"" + dtme::EscapeTomlString(ids[i]) + "\"";
        }
        out += "]\n";
    };
    writeIds("favorites", sortedFavs);
    writeIds("plan_items", prefs_.plan.item_ids);
    out += "plan_reserve = " + std::to_string(prefs_.plan.reserve) + "\n";
    out += std::string("plan_cheapest_first = ") + (prefs_.plan.cheapest_first ? "true\n" : "false\n");
    return AtomicWriteUtf8File(JoinPath(player_dir_, kPrefsFileName), out);
}

bool HistoryFilter::Matches(const HistoryEntry& entry) const {
    if (!context.empty() && entry.context != context) return false;
    if (!item_id.empty() && entry.item_id != item_id) return false;
    switch (kind) {
        case Kind::All: return true;
        case Kind::Purchases: return entry.kind == HistoryKind::Buy || entry.kind == HistoryKind::BuyWithTdCredit;
        case Kind::Sales: return entry.kind == HistoryKind::Sell;
        case Kind::TestDrives: return entry.kind == HistoryKind::TestDrive;
    }
    return false;
}

void HistorySummary::Add(const HistoryEntry& e) {
    switch (e.kind) {
        case HistoryKind::BuyWithTdCredit:
            if (e.credit_applied > 0.0) total_td_credited += e.credit_applied;
            [[fallthrough]];
        case HistoryKind::Buy:
            ++buy_count;
            if (e.amount_delta < 0.0) total_spent -= e.amount_delta;
            break;
        case HistoryKind::Sell:
            ++sell_count;
            if (e.amount_delta > 0.0) total_refunded += e.amount_delta;
            break;
        case HistoryKind::TestDrive:
            ++td_count;
            if (e.amount_delta < 0.0) total_td_fees -= e.amount_delta;
            break;
    }
}

HistorySummary ProfileStore::ComputeSummary() const {
    HistorySummary s{};
    for (const auto& entry : history_) s.Add(entry);
    return s;
}

} // namespace dtme::profile
