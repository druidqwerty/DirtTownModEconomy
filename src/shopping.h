#pragma once

#include "profile_store.h"

#include <cstddef>
#include <vector>

namespace dtme::ui {
struct CatalogRow;

// Zero is an intentional free quote. Invalid prices must not appear as free items.
bool SetCatalogPrice(CatalogRow& item, double price);

enum class PlanStatus { Missing, Owned, Free, Ready, Later };

struct PlanLine {
    size_t priority; // index into PurchasePlan::item_ids, even when previewing cheapest-first
    const CatalogRow* item; // borrowed from the current frame, nullptr for a missing mod
    PlanStatus status;
};

struct PlanReport {
    std::vector<PlanLine> lines;
    double budget = 0.0;
    double due = 0.0;
    double ready_cost = 0.0;
    double shortfall = 0.0;
    size_t pending = 0;
    size_t ready = 0;
    size_t owned = 0;
    size_t missing = 0;
    const CatalogRow* next = nullptr;
};

// No wallet, ownership, profile or networking actions. The report must not outlive catalog.
PlanReport BuildPlanReport(const profile::PurchasePlan& plan, const std::vector<CatalogRow>& catalog, double credits);

enum class SwapStatus { NotApplicable, Unavailable, Deployed, Quoted };
struct SwapQuote {
    SwapStatus status = SwapStatus::NotApplicable;
    double difference = 0.0; // replacement price minus the refund; negative means a surplus
    double shortfall = 0.0;  // extra cash needed to also keep the personal reserve
};

SwapQuote EstimateSwap(const CatalogRow& from, const CatalogRow& to, double credits, int reserve,
                       bool sellingEnabled, size_t deployed);

enum class PlanAddResult { Added, NothingNew, Full, Invalid };
// Add a pack (nonempty modId) or favorites (empty modId), never a partial batch.
PlanAddResult AddToPlan(profile::PurchasePlan& plan, const std::vector<CatalogRow>& catalog, const std::string& modId);
} // namespace dtme::ui
