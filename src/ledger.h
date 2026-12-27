#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace dtme::ledger {

std::array<uint8_t, 32> Sha256(const uint8_t* data, size_t len);
std::array<uint8_t, 32> HmacSha256(
    const uint8_t* key,
    size_t keyLen,
    const uint8_t* data,
    size_t dataLen
);

struct SellRefundCalc {
    bool allowed = false;
    double basis_price = 0.0;
    double refund_amount = 0.0;
    bool used_ledger = false;
};

SellRefundCalc ComputeSellRefund(
    bool hasLedgerPrice,
    double ledgerPaidPrice,
    double currentShopPrice,
    double unscaledBasePrice,
    double refundPercent,
    bool isMultiplayer
);

double ComputeTestDriveFee(double currentShopPrice, double feePercent);

// Delivery can occur after the balance has changed. Return only the amount debited.
double ChargeTestDriveFee(double* balance, double requested);

class PurchaseLedger {
public:
    bool Load(const std::wstring& playerDir);
    bool Save() const;

    void RecordPurchase(const std::string& itemId, double paidPrice);
    bool TryGetPaidPrice(const std::string& itemId, double& outPaidPrice) const;
    bool RemoveEntry(const std::string& itemId);

    bool WasTampered() const;
    bool IsLoaded() const;
    size_t EntryCount() const;
    const std::wstring& PlayerDir() const;
    const std::map<std::string, double>& Entries() const { return entries_; }

private:
    std::wstring player_dir_;
    std::string profile_tag_;
    std::array<uint8_t, 32> hmac_key_{};
    std::map<std::string, double> entries_;
    bool loaded_ = false;
    mutable bool tampered_ = false;
};

} // namespace dtme::ledger
