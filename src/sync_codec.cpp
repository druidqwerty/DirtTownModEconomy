#include "sync_codec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dtme::sync {
namespace {

static_assert(sizeof(double) == sizeof(uint64_t), "IEEE754 64-bit double required");
static_assert(std::numeric_limits<double>::is_iec559, "IEEE754 double required");

constexpr uint8_t kFlagEnabled = 0x01u;
constexpr uint8_t kFlagAutoPriceUnlisted = 0x02u;
constexpr uint8_t kFlagHasItems = 0x04u;
constexpr uint8_t kFlagAllowSellModItems = 0x08u;
constexpr uint8_t kFlagAllowTestDrive = 0x10u;
constexpr uint8_t kFlagTestDriveCreditOnBuy = 0x20u;
constexpr uint8_t kFlagHasV12Flags = 0x40u;

constexpr uint8_t kItemFlagFree = 0x01u;
constexpr uint8_t kItemFlagHasPrice = 0x02u;

constexpr uint8_t kTestDriveNoticeVersion = 1u;

constexpr size_t kFixedPayloadBytesV1 = 7u * 8u + 4u;
constexpr size_t kFixedPayloadBytesV2 = 7u * 8u + 8u + 4u + 8u + 4u;
constexpr size_t kItemHeaderBytes = 2u + 1u + 1u + 8u;
constexpr size_t kMaxWireItemIdLen = 256u;

constexpr double kMinMultiplier = 0.01;
constexpr double kMaxMultiplier = 1000.0;
constexpr double kMinCategoryPercent = 0.0;
constexpr double kMaxCategoryPercent = 10000.0;
constexpr double kMaxShopPrice = 100000000.0;
constexpr double kDefaultVehiclePrice = 125000.0;
constexpr double kDefaultTrailerPrice = 24500.0;
constexpr double kDefaultAttachmentPrice = 9000.0;
constexpr double kDefaultSellRefundPercent = 80.0;
constexpr double kMinSellRefundPercent = 0.0;
constexpr double kMaxSellRefundPercent = 95.0;
constexpr int kDefaultTestDriveDurationSec = 180;
constexpr int kMinTestDriveDurationSec = 30;
constexpr int kMaxTestDriveDurationSec = 600;
constexpr double kDefaultTestDriveFeePercent = 5.0;
constexpr double kMinTestDriveFeePercent = 0.0;
constexpr double kMaxTestDriveFeePercent = 50.0;

constexpr std::array<uint32_t, 256> MakeCrc32Table() {
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256u; ++i) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
        }
        table[i] = c;
    }
    return table;
}

constexpr std::array<uint32_t, 256> kCrc32Table = MakeCrc32Table();

uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc = kCrc32Table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

double SanitizeMultiplier(double v) {
    if (!std::isfinite(v) || v <= 0.0) {
        return 1.0;
    }
    return std::clamp(v, kMinMultiplier, kMaxMultiplier);
}

double SanitizeCategoryPercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return 100.0;
    }
    return std::clamp(v, kMinCategoryPercent, kMaxCategoryPercent);
}

double SanitizeDefaultPrice(double v, double fallback) {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, 0.0, kMaxShopPrice);
}

double SanitizeItemPrice(double v) {
    if (!std::isfinite(v)) {
        return 0.0;
    }
    return std::clamp(v, 0.0, kMaxShopPrice);
}

double SanitizeSellRefundPercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return kDefaultSellRefundPercent;
    }
    return std::clamp(v, kMinSellRefundPercent, kMaxSellRefundPercent);
}

int SanitizeTestDriveDurationInt(int v) {
    if (v <= 0) {
        return kDefaultTestDriveDurationSec;
    }
    return std::clamp(v, kMinTestDriveDurationSec, kMaxTestDriveDurationSec);
}

int SanitizeTestDriveDurationU32(uint32_t v) {
    if (v == 0u) {
        return kDefaultTestDriveDurationSec;
    }
    if (v < static_cast<uint32_t>(kMinTestDriveDurationSec)) {
        return kMinTestDriveDurationSec;
    }
    if (v > static_cast<uint32_t>(kMaxTestDriveDurationSec)) {
        return kMaxTestDriveDurationSec;
    }
    return static_cast<int>(v);
}

double SanitizeTestDriveFeePercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return kDefaultTestDriveFeePercent;
    }
    return std::clamp(v, kMinTestDriveFeePercent, kMaxTestDriveFeePercent);
}

void AppendU16LE(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void AppendU32LE(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void WriteU32LE(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void AppendDoubleLE(std::vector<uint8_t>& buf, double v) {
    if (v == 0.0) {
        v = 0.0; // canonicalize -0.0
    }
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for (int shift = 0; shift < 64; shift += 8) {
        buf.push_back(static_cast<uint8_t>((bits >> shift) & 0xFFull));
    }
}

uint16_t ReadU16LE(const uint8_t* src) {
    return static_cast<uint16_t>(
        static_cast<uint16_t>(src[0]) |
        (static_cast<uint16_t>(src[1]) << 8)
    );
}

uint32_t ReadU32LE(const uint8_t* src) {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16) |
           (static_cast<uint32_t>(src[3]) << 24);
}

double ReadDoubleLE(const uint8_t* src) {
    uint64_t bits = 0;
    for (int i = 0; i < 8; ++i) {
        bits |= static_cast<uint64_t>(src[i]) << (i * 8);
    }
    double v = 0.0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

void SetErr(std::string* errOut, const char* msg) {
    if (errOut) {
        *errOut = msg;
    }
}

} // namespace

std::vector<uint8_t> EncodeHostSyncPacket(const Config& hostCfg) {
    struct SortedEntry {
        const std::string* id = nullptr;
        const ItemPriceRule* rule = nullptr;
    };

    std::vector<SortedEntry> candidates;
    candidates.reserve(hostCfg.items.size());
    for (const auto& kv : hostCfg.items) {
        if (!IsValidItemId(kv.first) || kv.first.size() > kMaxWireItemIdLen) {
            continue;
        }
        candidates.push_back({&kv.first, &kv.second});
    }

    std::sort(candidates.begin(), candidates.end(), [](const SortedEntry& a, const SortedEntry& b) {
        return *a.id < *b.id;
    });

    std::vector<SortedEntry> selected;
    selected.reserve((std::min)(candidates.size(), kMaxSyncItems));

    size_t totalBytes = kSyncHeaderSize + kFixedPayloadBytesV2;
    for (const SortedEntry& entry : candidates) {
        if (selected.size() >= kMaxSyncItems) {
            break;
        }
        const size_t entryBytes = kItemHeaderBytes + entry.id->size();
        if (totalBytes + entryBytes > kMaxSyncPacketBytes) {
            break;
        }
        totalBytes += entryBytes;
        selected.push_back(entry);
    }

    const uint32_t payloadLen = static_cast<uint32_t>(totalBytes - kSyncHeaderSize);

    uint8_t flags = 0;
    if (hostCfg.settings.enabled) {
        flags |= kFlagEnabled;
    }
    if (hostCfg.settings.auto_price_unlisted) {
        flags |= kFlagAutoPriceUnlisted;
    }
    if (!selected.empty()) {
        flags |= kFlagHasItems;
    }
    if (hostCfg.settings.allow_sell_mod_items) {
        flags |= kFlagAllowSellModItems;
    }
    if (hostCfg.settings.allow_test_drive) {
        flags |= kFlagAllowTestDrive;
    }
    flags |= kFlagHasV12Flags;
    if (hostCfg.settings.test_drive_credit_on_buy) {
        flags |= kFlagTestDriveCreditOnBuy;
    }

    std::vector<uint8_t> packet;
    packet.reserve(totalBytes);

    // 16-byte header
    packet.push_back(kSyncOpcode);
    packet.push_back(static_cast<uint8_t>('D'));
    packet.push_back(static_cast<uint8_t>('T'));
    packet.push_back(static_cast<uint8_t>('M'));
    packet.push_back(static_cast<uint8_t>('E'));
    packet.push_back(kSyncProtoVersion);
    packet.push_back(flags);
    packet.push_back(0u);
    AppendU32LE(packet, payloadLen);
    AppendU32LE(packet, 0u); // CRC32 placeholder patched below

    // Payload: 7 IEEE754 doubles (v1 core)
    AppendDoubleLE(packet, SanitizeMultiplier(hostCfg.settings.price_multiplier));
    AppendDoubleLE(packet, SanitizeCategoryPercent(hostCfg.settings.vehicle_price_percent));
    AppendDoubleLE(packet, SanitizeCategoryPercent(hostCfg.settings.trailer_price_percent));
    AppendDoubleLE(packet, SanitizeCategoryPercent(hostCfg.settings.attachment_price_percent));
    AppendDoubleLE(packet, SanitizeDefaultPrice(hostCfg.settings.default_vehicle_price, kDefaultVehiclePrice));
    AppendDoubleLE(packet, SanitizeDefaultPrice(hostCfg.settings.default_trailer_price, kDefaultTrailerPrice));
    AppendDoubleLE(packet, SanitizeDefaultPrice(hostCfg.settings.default_attachment_price, kDefaultAttachmentPrice));

    // Payload v2 extension: sell refund %, test drive duration (sec), test drive fee %
    AppendDoubleLE(packet, SanitizeSellRefundPercent(hostCfg.settings.sell_refund_percent));
    AppendU32LE(
        packet,
        static_cast<uint32_t>(SanitizeTestDriveDurationInt(hostCfg.settings.test_drive_duration_sec))
    );
    AppendDoubleLE(packet, SanitizeTestDriveFeePercent(hostCfg.settings.test_drive_fee_percent));

    // Item count + sorted items
    AppendU32LE(packet, static_cast<uint32_t>(selected.size()));
    for (const SortedEntry& entry : selected) {
        const uint16_t idLen = static_cast<uint16_t>(entry.id->size());
        uint8_t itemFlags = 0;
        if (entry.rule->free) {
            itemFlags |= kItemFlagFree;
        }
        if (entry.rule->has_price) {
            itemFlags |= kItemFlagHasPrice;
        }
        const double encodedPrice = entry.rule->has_price ? SanitizeItemPrice(entry.rule->price) : 0.0;

        AppendU16LE(packet, idLen);
        packet.push_back(itemFlags);
        packet.push_back(0u);
        AppendDoubleLE(packet, encodedPrice);
        packet.insert(packet.end(), entry.id->begin(), entry.id->end());
    }

    const uint32_t crc = ComputeCrc32(packet.data() + kSyncHeaderSize, payloadLen);
    WriteU32LE(packet.data() + 12, crc);
    return packet;
}

bool DecodeHostSyncPacket(
    const uint8_t* data,
    size_t len,
    HostSyncPayload& out,
    std::string* errOut
) {
    if (errOut) {
        errOut->clear();
    }
    if (!data) {
        SetErr(errOut, "null sync packet buffer");
        return false;
    }
    if (len < kSyncHeaderSize) {
        SetErr(errOut, "sync packet shorter than 16-byte header");
        return false;
    }
    if (len > kMaxSyncPacketBytes) {
        SetErr(errOut, "sync packet exceeds maximum allowed size");
        return false;
    }

    if (data[0] != kSyncOpcode) {
        SetErr(errOut, "invalid sync opcode");
        return false;
    }
    if (data[1] != static_cast<uint8_t>('D') ||
        data[2] != static_cast<uint8_t>('T') ||
        data[3] != static_cast<uint8_t>('M') ||
        data[4] != static_cast<uint8_t>('E')) {
        SetErr(errOut, "invalid sync magic");
        return false;
    }
    const uint8_t protoVersion = data[5];
    if (protoVersion != kSyncProtoVersionV1 && protoVersion != kSyncProtoVersion) {
        SetErr(errOut, "unsupported sync protocol version");
        return false;
    }

    const uint8_t flags = data[6];
    const uint32_t payloadLen = ReadU32LE(data + 8);
    const uint32_t expectedCrc = ReadU32LE(data + 12);

    if (static_cast<size_t>(payloadLen) != len - kSyncHeaderSize) {
        SetErr(errOut, "sync payload length mismatch");
        return false;
    }

    const uint32_t actualCrc = ComputeCrc32(data + kSyncHeaderSize, static_cast<size_t>(payloadLen));
    if (actualCrc != expectedCrc) {
        SetErr(errOut, "sync CRC32 mismatch");
        return false;
    }

    const size_t minFixedBytes = (protoVersion >= kSyncProtoVersion)
        ? kFixedPayloadBytesV2
        : kFixedPayloadBytesV1;
    if (static_cast<size_t>(payloadLen) < minFixedBytes) {
        SetErr(errOut, "sync payload truncated before fixed settings");
        return false;
    }

    const uint8_t* cursor = data + kSyncHeaderSize;
    const uint8_t* const end = data + len;

    const double rawMult = ReadDoubleLE(cursor); cursor += 8;
    const double rawVehPct = ReadDoubleLE(cursor); cursor += 8;
    const double rawTrlPct = ReadDoubleLE(cursor); cursor += 8;
    const double rawAttPct = ReadDoubleLE(cursor); cursor += 8;
    const double rawDefVeh = ReadDoubleLE(cursor); cursor += 8;
    const double rawDefTrl = ReadDoubleLE(cursor); cursor += 8;
    const double rawDefAtt = ReadDoubleLE(cursor); cursor += 8;

    if (!std::isfinite(rawMult) ||
        !std::isfinite(rawVehPct) ||
        !std::isfinite(rawTrlPct) ||
        !std::isfinite(rawAttPct) ||
        !std::isfinite(rawDefVeh) ||
        !std::isfinite(rawDefTrl) ||
        !std::isfinite(rawDefAtt)) {
        SetErr(errOut, "non-finite double in sync settings");
        return false;
    }

    bool allowSell = true;
    double sellRefundPct = kDefaultSellRefundPercent;
    bool allowTestDrive = false; // v1.0.3 hosts cannot enforce Test Drive timers/save-hiding
    int testDriveDurSec = kDefaultTestDriveDurationSec;
    double testDriveFeePct = kDefaultTestDriveFeePercent;
    bool testDriveCreditOnBuy = false; // v1.0.3 and v1.1.x hosts do not set kFlagHasV12Flags

    if (protoVersion >= kSyncProtoVersion) {
        const double rawSellRefund = ReadDoubleLE(cursor); cursor += 8;
        const uint32_t rawTestDriveDur = ReadU32LE(cursor); cursor += 4;
        const double rawTestDriveFee = ReadDoubleLE(cursor); cursor += 8;

        if (!std::isfinite(rawSellRefund) || !std::isfinite(rawTestDriveFee)) {
            SetErr(errOut, "non-finite double in sync v2 settings");
            return false;
        }

        allowSell = (flags & kFlagAllowSellModItems) != 0;
        sellRefundPct = SanitizeSellRefundPercent(rawSellRefund);
        allowTestDrive = (flags & kFlagAllowTestDrive) != 0;
        testDriveDurSec = SanitizeTestDriveDurationU32(rawTestDriveDur);
        testDriveFeePct = SanitizeTestDriveFeePercent(rawTestDriveFee);
        if ((flags & kFlagHasV12Flags) != 0) {
            testDriveCreditOnBuy = (flags & kFlagTestDriveCreditOnBuy) != 0;
        }
    }

    const uint32_t itemCount = ReadU32LE(cursor);
    cursor += 4;

    if (itemCount > kMaxSyncItems) {
        SetErr(errOut, "sync item count exceeds maximum");
        return false;
    }

    const size_t remaining = static_cast<size_t>(end - cursor);
    if (static_cast<size_t>(itemCount) > remaining / (kItemHeaderBytes + 1u)) {
        SetErr(errOut, "sync payload truncated for declared item count");
        return false;
    }

    HostSyncPayload tmp;
    tmp.enabled = (flags & kFlagEnabled) != 0;
    tmp.auto_price_unlisted = (flags & kFlagAutoPriceUnlisted) != 0;
    tmp.price_multiplier = SanitizeMultiplier(rawMult);
    tmp.vehicle_price_percent = SanitizeCategoryPercent(rawVehPct);
    tmp.trailer_price_percent = SanitizeCategoryPercent(rawTrlPct);
    tmp.attachment_price_percent = SanitizeCategoryPercent(rawAttPct);
    tmp.default_vehicle_price = SanitizeDefaultPrice(rawDefVeh, kDefaultVehiclePrice);
    tmp.default_trailer_price = SanitizeDefaultPrice(rawDefTrl, kDefaultTrailerPrice);
    tmp.default_attachment_price = SanitizeDefaultPrice(rawDefAtt, kDefaultAttachmentPrice);
    tmp.allow_sell_mod_items = allowSell;
    tmp.sell_refund_percent = sellRefundPct;
    tmp.allow_test_drive = allowTestDrive;
    tmp.test_drive_duration_sec = testDriveDurSec;
    tmp.test_drive_fee_percent = testDriveFeePct;
    tmp.test_drive_credit_on_buy = testDriveCreditOnBuy;
    tmp.items.reserve(itemCount);

    std::unordered_set<std::string> seenIds;
    seenIds.reserve(itemCount);

    for (uint32_t i = 0; i < itemCount; ++i) {
        if (static_cast<size_t>(end - cursor) < kItemHeaderBytes) {
            SetErr(errOut, "truncated sync item header");
            return false;
        }
        const uint16_t idLen = ReadU16LE(cursor);
        const uint8_t itemFlags = cursor[2];
        const uint8_t pad = cursor[3];
        (void)pad;
        const double rawPrice = ReadDoubleLE(cursor + 4);
        cursor += kItemHeaderBytes;

        if (idLen == 0u || static_cast<size_t>(idLen) > kMaxWireItemIdLen) {
            SetErr(errOut, "invalid sync item id length");
            return false;
        }
        if (static_cast<size_t>(end - cursor) < static_cast<size_t>(idLen)) {
            SetErr(errOut, "truncated sync item id");
            return false;
        }
        if (!std::isfinite(rawPrice)) {
            SetErr(errOut, "non-finite sync item price");
            return false;
        }

        std::string id(reinterpret_cast<const char*>(cursor), static_cast<size_t>(idLen));
        cursor += idLen;

        if (!IsValidItemId(id)) {
            SetErr(errOut, "invalid sync item id");
            return false;
        }
        if (!seenIds.insert(id).second) {
            SetErr(errOut, "duplicate sync item id");
            return false;
        }

        HostSyncItemRule rule;
        rule.id = std::move(id);
        rule.free = (itemFlags & kItemFlagFree) != 0;
        rule.has_price = (itemFlags & kItemFlagHasPrice) != 0;
        rule.price = rule.has_price ? SanitizeItemPrice(rawPrice) : 0.0;
        tmp.items.push_back(std::move(rule));
    }

    if (cursor != end) {
        SetErr(errOut, "trailing bytes in sync payload");
        return false;
    }

    out = std::move(tmp);
    return true;
}

Config MergeHostSyncConfig(const Config& localCfg, const HostSyncPayload& hostSync) {
    Config merged;
    merged.loaded_from_file = localCfg.loaded_from_file;
    merged.primary_path = localCfg.primary_path;

    // Keep client-local presentation/diagnostics settings
    merged.settings.language = localCfg.settings.language;
    merged.settings.require_mod_in_coop = localCfg.settings.require_mod_in_coop;
    merged.settings.debug_log = localCfg.settings.debug_log;

    // Overwrite all authoritative economy settings from host (sanitized/clamped)
    merged.settings.enabled = hostSync.enabled;
    merged.settings.auto_price_unlisted = hostSync.auto_price_unlisted;
    merged.settings.price_multiplier = SanitizeMultiplier(hostSync.price_multiplier);
    merged.settings.vehicle_price_percent = SanitizeCategoryPercent(hostSync.vehicle_price_percent);
    merged.settings.trailer_price_percent = SanitizeCategoryPercent(hostSync.trailer_price_percent);
    merged.settings.attachment_price_percent = SanitizeCategoryPercent(hostSync.attachment_price_percent);
    merged.settings.default_vehicle_price =
        SanitizeDefaultPrice(hostSync.default_vehicle_price, kDefaultVehiclePrice);
    merged.settings.default_trailer_price =
        SanitizeDefaultPrice(hostSync.default_trailer_price, kDefaultTrailerPrice);
    merged.settings.default_attachment_price =
        SanitizeDefaultPrice(hostSync.default_attachment_price, kDefaultAttachmentPrice);
    merged.settings.allow_sell_mod_items = hostSync.allow_sell_mod_items;
    merged.settings.sell_refund_percent = SanitizeSellRefundPercent(hostSync.sell_refund_percent);
    merged.settings.allow_test_drive = hostSync.allow_test_drive;
    merged.settings.test_drive_duration_sec = SanitizeTestDriveDurationInt(hostSync.test_drive_duration_sec);
    merged.settings.test_drive_fee_percent = SanitizeTestDriveFeePercent(hostSync.test_drive_fee_percent);
    merged.settings.test_drive_credit_on_buy = hostSync.test_drive_credit_on_buy;

    merged.items.reserve(hostSync.items.size() + localCfg.items.size());

    // Authoritative host item rules + localized taglines from local config when present
    for (const HostSyncItemRule& hostRule : hostSync.items) {
        if (!IsValidItemId(hostRule.id)) {
            continue;
        }
        ItemPriceRule itemRule;
        itemRule.has_price = hostRule.has_price;
        itemRule.free = hostRule.free;
        itemRule.price = hostRule.has_price ? SanitizeItemPrice(hostRule.price) : 0.0;

        auto localIt = localCfg.items.find(hostRule.id);
        if (localIt != localCfg.items.end()) {
            itemRule.tagline_en = localIt->second.tagline_en;
            itemRule.tagline_ru = localIt->second.tagline_ru;
        }
        merged.items[hostRule.id] = std::move(itemRule);
    }

    // Items present only in localCfg keep ONLY localized taglines (never local price/free overrides)
    for (const auto& kv : localCfg.items) {
        if (!IsValidItemId(kv.first)) {
            continue;
        }
        if (merged.items.find(kv.first) != merged.items.end()) {
            continue;
        }
        if (!kv.second.tagline_en.empty() || !kv.second.tagline_ru.empty()) {
            ItemPriceRule taglineOnly;
            taglineOnly.price = 0.0;
            taglineOnly.has_price = false;
            taglineOnly.free = false;
            taglineOnly.tagline_en = kv.second.tagline_en;
            taglineOnly.tagline_ru = kv.second.tagline_ru;
            merged.items.emplace(kv.first, std::move(taglineOnly));
        }
    }

    return merged;
}

std::vector<uint8_t> EncodeTestDriveNotice(uint8_t action, const std::string& classId) {
    if ((action != kTestDriveActionStart && action != kTestDriveActionCancel) ||
        !IsValidItemId(classId) ||
        classId.size() > kMaxWireItemIdLen) {
        return {};
    }

    const size_t payloadLen = 2u + classId.size();
    const size_t totalBytes = kSyncHeaderSize + payloadLen;
    if (totalBytes > kMaxTestDriveNoticeBytes) {
        return {};
    }

    std::vector<uint8_t> packet;
    packet.reserve(totalBytes);

    packet.push_back(kTestDriveOpcode);
    packet.push_back(static_cast<uint8_t>('D'));
    packet.push_back(static_cast<uint8_t>('T'));
    packet.push_back(static_cast<uint8_t>('M'));
    packet.push_back(static_cast<uint8_t>('E'));
    packet.push_back(kTestDriveNoticeVersion);
    packet.push_back(action);
    packet.push_back(0u);
    AppendU32LE(packet, static_cast<uint32_t>(payloadLen));
    AppendU32LE(packet, 0u); // CRC32 placeholder patched below

    AppendU16LE(packet, static_cast<uint16_t>(classId.size()));
    packet.insert(packet.end(), classId.begin(), classId.end());

    const uint32_t crc = ComputeCrc32(packet.data() + kSyncHeaderSize, payloadLen);
    WriteU32LE(packet.data() + 12, crc);
    return packet;
}

bool DecodeTestDriveNotice(
    const uint8_t* data,
    size_t len,
    uint8_t& outAction,
    std::string& outClassId,
    std::string* errOut
) {
    if (errOut) {
        errOut->clear();
    }
    if (!data) {
        SetErr(errOut, "null test drive notice buffer");
        return false;
    }
    if (len < kSyncHeaderSize) {
        SetErr(errOut, "test drive notice shorter than 16-byte header");
        return false;
    }
    if (len > kMaxTestDriveNoticeBytes) {
        SetErr(errOut, "test drive notice exceeds maximum allowed size");
        return false;
    }

    if (data[0] != kTestDriveOpcode) {
        SetErr(errOut, "invalid test drive notice opcode");
        return false;
    }
    if (data[1] != static_cast<uint8_t>('D') ||
        data[2] != static_cast<uint8_t>('T') ||
        data[3] != static_cast<uint8_t>('M') ||
        data[4] != static_cast<uint8_t>('E')) {
        SetErr(errOut, "invalid test drive notice magic");
        return false;
    }
    if (data[5] != kTestDriveNoticeVersion) {
        SetErr(errOut, "unsupported test drive notice version");
        return false;
    }

    const uint8_t action = data[6];
    if (action != kTestDriveActionStart && action != kTestDriveActionCancel) {
        SetErr(errOut, "invalid test drive notice action");
        return false;
    }

    const uint32_t payloadLen = ReadU32LE(data + 8);
    const uint32_t expectedCrc = ReadU32LE(data + 12);
    if (static_cast<size_t>(payloadLen) != len - kSyncHeaderSize) {
        SetErr(errOut, "test drive notice payload length mismatch");
        return false;
    }

    const uint32_t actualCrc = ComputeCrc32(data + kSyncHeaderSize, static_cast<size_t>(payloadLen));
    if (actualCrc != expectedCrc) {
        SetErr(errOut, "test drive notice CRC32 mismatch");
        return false;
    }

    if (payloadLen < 2u) {
        SetErr(errOut, "test drive notice payload truncated before id length");
        return false;
    }

    const uint8_t* payload = data + kSyncHeaderSize;
    const uint16_t idLen = ReadU16LE(payload);
    if (idLen == 0u || static_cast<size_t>(idLen) > kMaxWireItemIdLen) {
        SetErr(errOut, "invalid test drive notice class id length");
        return false;
    }
    if (static_cast<size_t>(payloadLen) != 2u + static_cast<size_t>(idLen)) {
        SetErr(errOut, "test drive notice class id length mismatch");
        return false;
    }

    std::string classId(reinterpret_cast<const char*>(payload + 2u), static_cast<size_t>(idLen));
    if (!IsValidItemId(classId)) {
        SetErr(errOut, "invalid test drive notice class id");
        return false;
    }

    outAction = action;
    outClassId = std::move(classId);
    return true;
}

} // namespace dtme::sync
