#pragma once
#include "config.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dtme::sync {

inline constexpr uint8_t kSyncOpcode = 0x7Eu;
inline constexpr size_t kSyncHeaderSize = 16;
inline constexpr uint8_t kSyncProtoVersion = 1;
inline constexpr size_t kMaxSyncPacketBytes = 256u * 1024u;
inline constexpr size_t kMaxSyncItems = 4096u;

struct HostSyncItemRule {
    std::string id;
    double price = 0.0;
    bool has_price = false;
    bool free = false;
};

struct HostSyncPayload {
    bool enabled = true;
    bool auto_price_unlisted = true;
    double price_multiplier = 1.0;
    double vehicle_price_percent = 100.0;
    double trailer_price_percent = 100.0;
    double attachment_price_percent = 100.0;
    double default_vehicle_price = 125000.0;
    double default_trailer_price = 24500.0;
    double default_attachment_price = 9000.0;
    std::vector<HostSyncItemRule> items;
};

std::vector<uint8_t> EncodeHostSyncPacket(const Config& hostCfg);

bool DecodeHostSyncPacket(
    const uint8_t* data,
    size_t len,
    HostSyncPayload& out,
    std::string* errOut = nullptr
);

Config MergeHostSyncConfig(const Config& localCfg, const HostSyncPayload& hostSync);

} // namespace dtme::sync
