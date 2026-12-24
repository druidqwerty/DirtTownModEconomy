#pragma once

#include "aob.h"
#include "config.h"

#include <cstdint>
#include <string>

namespace dtme::features {

struct CoreCallbacks {
    Config (*get_effective_config)() = nullptr;
    bool (*is_vanilla_shop_section)(const std::string& id) = nullptr;
    bool (*is_host_sync_active)() = nullptr;
    bool (*host_supports_test_drive_proto)() = nullptr;
    bool (*send_test_drive_notice_to_host)(uint8_t action, const std::string& classId) = nullptr;
};

// Create MinHook hooks for all v1.1.0 Sell & Test Drive runtime features.
// Requires targets.features_targets_resolved == true. Does not call MH_EnableHook.
bool CreateHooks(const ResolvedTargets& targets, const CoreCallbacks& callbacks);

// Reset all runtime state and clear function pointers (called during RollbackInstall / Shutdown).
void ResetStateAndClearPointers();

// Host network hook notification when a peer sends opcode 0x7F (Test Drive START/CANCEL).
void OnHostReceiveTestDriveNotice(int32_t peerPlayerId, uint8_t action, const std::string& classId);

// Host network hook notification when a peer disconnects; force-despawns that peer's active Test Drive.
void OnHostPeerDropped(void* game, int32_t peerPlayerId);

// Client network hook notification when disconnecting/leaving a co-op host session.
void OnClientDisconnectedFromHost();

bool IsInstalled();

} // namespace dtme::features
