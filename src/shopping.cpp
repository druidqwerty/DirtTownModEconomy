#include "shopping.h"

#include "economy_ui.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>

namespace dtme::ui {
namespace {
constexpr double kMaxQuote = 100000000.0; // same upper bound as the price config
bool ValidPrice(const CatalogRow& row) {
    return std::isfinite(row.shop_price) && row.shop_price > 0.0 && row.shop_price <= kMaxQuote;
}
} // namespace

bool SetCatalogPrice(CatalogRow& item, double price) {
    if (!std::isfinite(price) || price < 0.0 || price > kMaxQuote) return false;
    item.shop_price = price;
    item.is_free = price == 0.0;
    return true;
}

PlanReport BuildPlanReport(const profile::PurchasePlan& plan, const std::vector<CatalogRow>& catalog, double credits) {
    PlanReport result{};
    const double cash = std::isfinite(credits) ? (std::max)(credits, 0.0) : 0.0;
    const int reserve = std::clamp(plan.reserve, 0, profile::kMaxPlanReserve);
    result.budget = (std::max)(0.0, cash - reserve);
    if (plan.item_ids.empty()) return result;

    // Index only the short list. No catalog copies, and no saved prices to go stale on a host switch.
    std::unordered_map<std::string_view, size_t> wanted;
    result.lines.reserve(plan.item_ids.size());
    for (size_t i = 0; i < plan.item_ids.size(); ++i) {
        if (wanted.emplace(plan.item_ids[i], result.lines.size()).second) {
            result.lines.push_back({i, nullptr, PlanStatus::Missing});
        }
    }
    for (const auto& row : catalog) {
        const auto it = wanted.find(row.id);
        if (it == wanted.end()) continue;
        PlanLine& line = result.lines[it->second];
        if (line.item) continue;
        if (row.is_owned) {
            line.status = PlanStatus::Owned;
            ++result.owned;
        } else if (row.is_free) {
            line.status = PlanStatus::Free;
        } else if (ValidPrice(row)) {
            line.status = PlanStatus::Later;
            result.due += row.shop_price;
            ++result.pending;
        } else {
            continue; // A bad quote is not a zero-price deal.
        }
        line.item = &row;
    }
    if (plan.cheapest_first) {
        // Equal quotes retain priority. Owned, free and unavailable rows follow paid items.
        std::stable_sort(result.lines.begin(), result.lines.end(), [](const PlanLine& a, const PlanLine& b) {
            if (a.status != PlanStatus::Later) return false;
            return b.status != PlanStatus::Later || a.item->shop_price < b.item->shop_price;
        });
    }
    for (auto& line : result.lines) {
        if (line.status == PlanStatus::Missing) ++result.missing;
        if (line.status != PlanStatus::Later) continue;
        if (result.ready_cost + line.item->shop_price <= result.budget) {
            line.status = PlanStatus::Ready;
            result.ready_cost += line.item->shop_price;
            ++result.ready;
            if (!result.next) result.next = line.item;
        }
    }
    // Include the unfunded part of the reserve, even when the wallet is smaller than the buffer.
    if (result.pending) result.shortfall = (std::max)(0.0, result.due + reserve - cash);
    return result;
}

SwapQuote EstimateSwap(const CatalogRow& from, const CatalogRow& to, double credits, int reserve,
                       bool sellingEnabled, size_t deployed) {
    if (from.id == to.id || !from.is_owned || to.is_owned || to.is_free) return {};
    if (!sellingEnabled || from.is_free || !ValidPrice(from) || !ValidPrice(to) ||
        !std::isfinite(credits) || credits < 0.0 || !std::isfinite(from.sell_refund) || from.sell_refund < 1.0 ||
        !std::isfinite(credits + from.sell_refund) || credits + from.sell_refund <= credits) {
        return {SwapStatus::Unavailable};
    }
    if (deployed) return {SwapStatus::Deployed};
    const double difference = to.shop_price - from.sell_refund;
    const double needed = difference + std::clamp(reserve, 0, profile::kMaxPlanReserve) - credits;
    return {SwapStatus::Quoted, difference, (std::max)(needed, 0.0)};
}

PlanAddResult AddToPlan(profile::PurchasePlan& plan, const std::vector<CatalogRow>& catalog, const std::string& modId) {
    auto updated = plan;
    for (const auto& row : catalog) {
        if (modId.empty() ? !row.is_favorite : row.mod_id != modId) continue;
        if (row.is_owned || row.is_free || updated.Contains(row.id)) continue;
        if (!IsValidItemId(row.id) || !ValidPrice(row)) return PlanAddResult::Invalid;
        if (updated.item_ids.size() >= profile::kMaxPlanItems) return PlanAddResult::Full;
        updated.item_ids.push_back(row.id);
    }
    if (updated.item_ids.size() == plan.item_ids.size()) return PlanAddResult::NothingNew;
    plan.item_ids.swap(updated.item_ids);
    return PlanAddResult::Added;
}
} // namespace dtme::ui
