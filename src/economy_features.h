#pragma once

#include "aob.h"
#include "config.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace dtme::features {

struct RuntimeStatusSnapshot {
    ConfigHealth config_health;
    std::vector<AutoPricedItemInfo> auto_priced_items;
    size_t explicit_shop_count = 0;
    size_t skipped_free_count = 0;
    size_t connected_modded_peers = 0;
    uint64_t mod_gen = 0;
    uint8_t host_sync_proto_ver = 0;
    bool coop_targets_resolved = false;
    bool coop_sync_targets_resolved = false;
    bool features_targets_resolved = false;
    bool v12_ui_targets_resolved = false;
    bool v12_container_targets_resolved = false;
};

struct CoreCallbacks {
    Config (*get_effective_config)() = nullptr;
    Config (*get_base_config)() = nullptr;
    Config (*get_local_config)() = nullptr;
    std::unordered_map<std::string, ItemPriceRule> (*get_local_item_overrides)() = nullptr;
    bool (*is_vanilla_shop_section)(const std::string& id) = nullptr;
    bool (*is_host_sync_active)() = nullptr;
    bool (*host_supports_test_drive_proto)() = nullptr;
    bool (*send_test_drive_notice_to_host)(uint8_t action, const std::string& classId) = nullptr;
    bool (*apply_and_save_local_config)(
        const Settings& newSettings,
        const std::unordered_map<std::string, ItemPriceRule>& localItemOverrides,
        size_t* broadcastCountOut,
        std::string* errOut
    ) = nullptr;
    bool (*reload_config_from_disk)(size_t* broadcastCountOut, std::string* errOut) = nullptr;
    bool (*restore_config_backup)(bool localFile, size_t* broadcastCountOut, std::string* errOut) = nullptr;
    bool (*reset_local_config)(size_t* broadcastCountOut, std::string* errOut) = nullptr;
    bool (*export_auto_priced_draft)(std::string* errOut) = nullptr;
    RuntimeStatusSnapshot (*get_runtime_status)() = nullptr;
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
