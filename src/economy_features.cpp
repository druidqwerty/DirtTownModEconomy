#include "economy_features.h"
#include "economy_ui.h"
#include "shopping.h"
#include "ledger.h"
#include "logger.h"
#include "profile_store.h"
#include "sync_codec.h"

#include <MinHook.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dtme::features {
namespace {

// ============================================================================
// Exact MinGW GCC x64 / libstdc++ & Dear ImGui 1.92.9 ABI layouts
// Verified by disassembly against dirttown.exe staging5 (0.2.0 d92831bb5c11, build 20263610013).
// ============================================================================

struct PodVec2 {
    float x;
    float y;
};
static_assert(sizeof(PodVec2) == 8, "PodVec2 must be 8 bytes");
static_assert(std::is_trivially_copyable_v<PodVec2>, "PodVec2 must be trivially copyable for RAX return");
static_assert(std::is_aggregate_v<PodVec2>, "PodVec2 must be trivial aggregate with zero constructors");

struct PodVec4 {
    float x;
    float y;
    float z;
    float w;
};
static_assert(sizeof(PodVec4) == 16, "PodVec4 must be 16 bytes");
static_assert(std::is_trivially_copyable_v<PodVec4>, "PodVec4 must be trivially copyable");
static_assert(std::is_aggregate_v<PodVec4>, "PodVec4 must be trivial aggregate with zero constructors");

struct LibstdcxxStringView {
    size_t len;
    const char* ptr;
};
static_assert(sizeof(LibstdcxxStringView) == 16, "LibstdcxxStringView must be 16 bytes");

struct LibstdcxxString {
    char* _M_p;
    size_t _M_len;
    union {
        char _M_buf[16];
        size_t _M_cap;
    };
};
static_assert(sizeof(LibstdcxxString) == 32, "LibstdcxxString must be 32 bytes");

struct LibstdcxxRbTreeNodeBase {
    int32_t color;
    uint32_t _pad;
    LibstdcxxRbTreeNodeBase* parent;
    LibstdcxxRbTreeNodeBase* left;
    LibstdcxxRbTreeNodeBase* right;
};
static_assert(sizeof(LibstdcxxRbTreeNodeBase) == 0x20, "RbTreeNodeBase must be 32 bytes");

struct LibstdcxxStringSetNode {
    LibstdcxxRbTreeNodeBase base; // +0x00 (32 B)
    LibstdcxxString value;        // +0x20 (32 B)
};
static_assert(sizeof(LibstdcxxStringSetNode) == 0x40, "StringSetNode must be 64 bytes");
static_assert(offsetof(LibstdcxxStringSetNode, value) == 0x20, "StringSetNode::value offset");

struct LibstdcxxStringSet {
    uint8_t key_comp_pad[8];        // +0x00
    LibstdcxxRbTreeNodeBase header; // +0x08 (header.parent at +0x10 is root)
    size_t node_count;              // +0x28
};
static_assert(sizeof(LibstdcxxStringSet) == 48, "std::set<std::string> must be 48 bytes");
static_assert(offsetof(LibstdcxxStringSet, header) == 0x08, "StringSet::header offset");
static_assert(offsetof(LibstdcxxStringSet, node_count) == 0x28, "StringSet::node_count offset");

struct StationItem {
    const char* id;
    const char* display_name;
    const char* lower_name;
    uint8_t cat;
    uint8_t board_flag;
    uint8_t _pad[6];
};
static_assert(sizeof(StationItem) == 32, "StationItem must be 32 bytes");

struct StationItemSpan {
    const StationItem* data;
    size_t count;
};
static_assert(sizeof(StationItemSpan) == 16, "StationItemSpan must be 16 bytes");

struct ShopEntry {
    LibstdcxxString id;       // +0x00 (32 B)
    LibstdcxxString tagline;  // +0x20 (32 B)
    float price;              // +0x40 (4 B)
    uint32_t _pad;            // +0x44 (4 B)
};
static_assert(sizeof(ShopEntry) == 0x48, "ShopEntry must be 72 bytes");
static_assert(offsetof(ShopEntry, price) == 0x40, "ShopEntry::price offset");

// Verified Game* offsets (staging5, build 20263610013)
constexpr size_t kGameIsEditorOff        = 0x0D8E8; // uint8_t
constexpr size_t kGameOwnedStateOff      = 0x0E018; // uint8_t*
constexpr size_t kGameMachinesDataOff    = 0x11820; // void**
constexpr size_t kGameMachinesCountOff   = 0x11828; // size_t
constexpr size_t kGameBedPoolOff         = 0x11A18; // void* (container/bed pool struct: +0x30 data, +0x38 count, stride 0xF0, +0x40 ownerIdx)
constexpr size_t kGameBringPendingOff    = 0x11A20; // void*
constexpr size_t kGameIsHostOff          = 0x11A28; // uint8_t
constexpr size_t kGameSeatedIdxOff       = 0x11A4C; // int32_t
constexpr size_t kGameSeatStateOff       = 0x11A50; // int32_t (2 == seated)
constexpr size_t kGameLocalPlayerIdOff   = 0x11B14; // int32_t
constexpr size_t kGameBroughtDataOff     = 0x11DB0; // uint8_t* (0=starter, 1=attached, 2=delivered)
constexpr size_t kGameBroughtCountOff    = 0x11DB8; // size_t
constexpr size_t kGameBringerDataOff     = 0x11DC8; // uint8_t* (player_id+1, 0xFF=none)
constexpr size_t kGameBringerCountOff    = 0x11DD0; // size_t
constexpr size_t kGameHostIsGoneOff      = 0x12148; // uint8_t
constexpr size_t kGameIsMultiplayerOff   = 0x121C0; // uint8_t
constexpr size_t kGameIsPlayingTakeOff   = 0x121C2; // uint8_t
constexpr size_t kGameContainerTotalOff  = 0x12398; // int64_t / size_t
constexpr size_t kGameContainerFreeOff   = 0x123B0; // int64_t / size_t

// Verified OwnedState offsets
constexpr size_t kOwnedPrimaryCreditsOff = 0x68;    // double
constexpr size_t kOwnedUseAltOff         = 0x70;    // uint8_t
constexpr size_t kOwnedAltCreditsOff     = 0xA8;    // double

// Verified BringPending offsets (*(Game + 0x11A20))
constexpr size_t kBringPendingClassLenOff     = 0x08; // size_t
constexpr size_t kBringPendingSendBackIdxOff  = 0x20; // int32_t
constexpr size_t kBringPendingFieldBringIdxOff = 0x24; // int32_t
constexpr size_t kBringPendingSendBackFeeOff  = 0x28; // uint8_t
constexpr size_t kBringPendingBuyPriceOff     = 0x48; // float
constexpr size_t kBringPendingSessionReadyOff = 0x70; // uint8_t

// Verified BoardState offsets (r8 to StationBoard::draw)
constexpr size_t kBoardInShopTabOff     = 0x88; // uint8_t
constexpr size_t kBoardShopSubtabOff    = 0x89; // uint8_t (0=ATTACHMENTS, 1=MACHINES, 2=MATERIALS)
constexpr size_t kBoardSelectedItemOff  = 0x90; // LibstdcxxString

// Dear ImGui 1.92.9 constants
constexpr int kImGuiColText              = 0;
constexpr int kImGuiColWindowBg          = 2;
constexpr int kImGuiColBorder            = 5;
constexpr int kImGuiColButton            = dtme::ui::kColButton;
constexpr int kImGuiColButtonHovered     = dtme::ui::kColButtonHovered;
constexpr int kImGuiColButtonActive      = dtme::ui::kColButtonActive;
constexpr int kImGuiCondAlways           = 1;
constexpr int kImGuiHoveredAllowDisabled = 1 << 10; // 0x400
constexpr int kImGuiHudWindowFlags =
    (1 << 0) |  // NoTitleBar
    (1 << 1) |  // NoResize
    (1 << 2) |  // NoMove
    (1 << 3) |  // NoScrollbar
    (1 << 5) |  // NoCollapse
    (1 << 6) |  // AlwaysAutoResize
    (1 << 8) |  // NoSavedSettings
    (1 << 12);  // NoFocusOnAppearing

constexpr uint32_t PackImCol32(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(r);
}

constexpr size_t kMaxMachinesScan = 4096;

// Function pointer typedefs (all disassembly-verified __fastcall x64)
using FnFindShopEntry         = const ShopEntry*(__fastcall*)(const LibstdcxxStringView* id);
using FnStationItems          = StationItemSpan*(__fastcall*)(StationItemSpan* out);
using FnGetModRegistry        = void*(__fastcall*)();
using FnFindModItem           = const void*(__fastcall*)(void* reg, const LibstdcxxStringView* id);
using FnGameOperatorNew       = void*(__fastcall*)(size_t size);

using FnStationBoardDraw      = void(__fastcall*)(void* ui, void* game, void* boardState, uint8_t flag);
using FnBuyExec               = bool(__fastcall*)(void* game, const LibstdcxxString* itemId);
using FnGameCredits           = double(__fastcall*)(const void* game);
using FnGameOwnedClasses      = void*(__fastcall*)(void* game);
using FnSaveOwned             = void(__fastcall*)(const void* ownedSet, double credits);
using FnGetPlayerDir          = const LibstdcxxString*(__fastcall*)();
using FnRbTreeRebalanceErase  = void*(__fastcall*)(void* node, void* header);
using FnStdStringDtor         = void(__fastcall*)(void* str);
using FnGameOperatorDelete    = void(__fastcall*)(void* ptr);
using FnShowToast             = void(__fastcall*)(void* game, LibstdcxxString* msg, LibstdcxxString* sub);

using FnImguiBegin            = bool(__fastcall*)(const char* name, bool* pOpen, int flags);
using FnImguiEnd              = void(__fastcall*)();
using FnImguiButton           = bool(__fastcall*)(const char* label, const PodVec2* sizeArg);
using FnImguiSameLine         = void(__fastcall*)(float offsetFromStartX, float spacing);
using FnImguiBeginDisabled    = void(__fastcall*)(bool disabled);
using FnImguiEndDisabled      = void(__fastcall*)();
using FnImguiTextColored      = void(__cdecl*)(const PodVec4* col, const char* fmt, ...);
using FnImguiPushStyleColorU32 = void(__fastcall*)(int idx, uint32_t col);
using FnImguiPopStyleColor    = void(__fastcall*)(int count);
using FnImguiIsItemHovered    = bool(__fastcall*)(int flags);
using FnImguiSetTooltip       = void(__cdecl*)(const char* fmt, ...);
using FnImguiPushIdStr        = void(__fastcall*)(const char* strId);
using FnImguiPopId            = void(__fastcall*)();
using FnImguiSetNextWindowPos = void(__fastcall*)(const PodVec2* pos, int cond, const PodVec2* pivot);
using FnImguiSetCursorScrPos  = void(__fastcall*)(const PodVec2* pos);
using FnImguiGetItemRectMin   = PodVec2(__fastcall*)();
using FnImguiGetItemRectMax   = PodVec2(__fastcall*)();
using FnImguiCalcTextSize     = PodVec2(__fastcall*)(const char* text, const char* textEnd, bool hideAfterDoubleHash, float wrapWidth);
using FnImguiGetIO            = void*(__fastcall*)();
using FnImguiSetNextWinSize   = void(__fastcall*)(const PodVec2* size, int cond);
using FnImguiSetNextItemWidth = void(__fastcall*)(float itemWidth);
using FnImguiBeginChild       = bool(__fastcall*)(const char* strId, const PodVec2* size, int childFlags, int windowFlags);
using FnImguiEndChild         = void(__fastcall*)();
using FnStdStringAssign       = void(__fastcall*)(LibstdcxxString* dst, const LibstdcxxString* src);
using FnCanBringClass         = const char*(__fastcall*)(const void* game, const LibstdcxxString* classId);
using FnContainerExtraSlots   = size_t(__fastcall*)(const void* game);

using FnGetMachineClassId     = const char*(__fastcall*)(const void* game, size_t idx);
using FnIsWalker              = void*(__fastcall*)(const void* game, const void* machinePtr);
using FnGetCoupledTool        = int32_t(__fastcall*)(const void* game, int32_t idx);
using FnLocalBringEntry       = int32_t(__fastcall*)(void* game, const LibstdcxxString* classId, LibstdcxxString* errOut, uint8_t fieldFlag);
using FnHostBring             = int32_t(__fastcall*)(void* game, int32_t playerId, const LibstdcxxString* classId, LibstdcxxString* errOut, uint8_t fieldFlag);
using FnLocalSendBack         = int32_t(__fastcall*)(void* game, int32_t idx, LibstdcxxString* errOut);
using FnApplyBroughtWrapper   = bool(__fastcall*)(void* game, int32_t forPlayerId, const void* broughtPayload, uint8_t ok, uint8_t flag5);
using FnBeforeRemoveUnseat    = void(__fastcall*)(void* game, size_t idx);
using FnRemoveMachine         = void(__fastcall*)(void* game, size_t idx);
using FnQueueBroughtBroadcast = void(__fastcall*)(void* game, uint8_t kind, int32_t forPlayerId, int32_t machineIdx, const LibstdcxxString* classId, const char* errMsg);
using FnLeaveSeat             = void(__fastcall*)(void* game);
using FnRecoveryFee           = double(__fastcall*)(const void* game, size_t idx, uint8_t isSendBack);
using FnRecordFound           = void(__fastcall*)(void* game, int32_t playerId, const LibstdcxxStringView* classId);
using FnSaveCore              = bool(__fastcall*)(void* game, const LibstdcxxString* path, void* outResult);
using FnSaveSync              = bool(__fastcall*)(void* game, const LibstdcxxString* path, void* arg3);
using FnRunWorld              = int(__fastcall*)(
    uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4,
    uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8,
    uintptr_t a9, uintptr_t a10, uintptr_t a11, uintptr_t a12,
    uintptr_t a13, uintptr_t a14, uintptr_t a15, uintptr_t a16,
    uintptr_t a17
);
using FnWorldStep             = void(__fastcall*)(void* game);
using FnHudOverlay            = void(__fastcall*)(void* game, float dt);

// Synchronization
INIT_ONCE g_featureLockOnce = INIT_ONCE_STATIC_INIT;
CRITICAL_SECTION g_featureLock{};

BOOL CALLBACK InitFeatureLockOnce(PINIT_ONCE /*initOnce*/, PVOID /*param*/, PVOID* /*context*/) {
    InitializeCriticalSection(&g_featureLock);
    return TRUE;
}

CRITICAL_SECTION* GetFeatureLock() {
    InitOnceExecuteOnce(&g_featureLockOnce, InitFeatureLockOnce, nullptr, nullptr);
    return &g_featureLock;
}

struct FeatureLockGuard {
    CRITICAL_SECTION* cs;
    FeatureLockGuard() : cs(GetFeatureLock()) { EnterCriticalSection(cs); }
    ~FeatureLockGuard() { LeaveCriticalSection(cs); }
    FeatureLockGuard(const FeatureLockGuard&) = delete;
    FeatureLockGuard& operator=(const FeatureLockGuard&) = delete;
};

// Runtime pointers
bool g_featuresInstalled = false;
CoreCallbacks g_cb{};

FnFindShopEntry         g_findShopEntry         = nullptr;
FnStationItems          g_stationItems          = nullptr;
FnGetModRegistry        g_getModRegistry        = nullptr;
FnFindModItem           g_findModItem           = nullptr;
FnGameOperatorNew       g_gameOpNew             = nullptr;

FnStationBoardDraw      g_origStationBoardDraw  = nullptr;
FnBuyExec               g_origBuyExec           = nullptr;
FnGameCredits           g_gameCredits           = nullptr;
FnGameOwnedClasses      g_gameOwnedClasses      = nullptr;
FnSaveOwned             g_saveOwned             = nullptr;
FnGetPlayerDir          g_getPlayerDir          = nullptr;
FnRbTreeRebalanceErase  g_rbTreeRebalanceErase  = nullptr;
FnStdStringDtor         g_stdStringDtor         = nullptr;
FnGameOperatorDelete    g_gameOpDelete          = nullptr;
FnShowToast             g_showToast             = nullptr;

FnImguiBegin            g_imguiBegin            = nullptr;
FnImguiEnd              g_imguiEnd              = nullptr;
FnImguiButton           g_imguiButton           = nullptr;
FnImguiSameLine         g_imguiSameLine         = nullptr;
FnImguiBeginDisabled    g_imguiBeginDisabled    = nullptr;
FnImguiEndDisabled      g_origImguiEndDisabled  = nullptr;
FnImguiTextColored      g_imguiTextColored      = nullptr;
FnImguiPushStyleColorU32 g_imguiPushStyleColorU32 = nullptr;
FnImguiPopStyleColor    g_imguiPopStyleColor    = nullptr;
FnImguiIsItemHovered    g_imguiIsItemHovered    = nullptr;
FnImguiSetTooltip       g_imguiSetTooltip       = nullptr;
FnImguiPushIdStr        g_origImguiPushIdStr    = nullptr;
FnImguiPopId            g_imguiPopId            = nullptr;
FnImguiSetNextWindowPos g_imguiSetNextWindowPos = nullptr;
FnImguiSetCursorScrPos  g_imguiSetCursorScrPos  = nullptr;
FnImguiGetItemRectMin   g_imguiGetItemRectMin   = nullptr;
FnImguiGetItemRectMax   g_imguiGetItemRectMax   = nullptr;
FnImguiCalcTextSize     g_imguiCalcTextSize     = nullptr;
FnImguiGetIO            g_imguiGetIO            = nullptr;
FnImguiSetNextWinSize   g_imguiSetNextWinSize   = nullptr;
FnImguiSetNextItemWidth g_imguiSetNextItemWidth = nullptr;
FnImguiBeginChild       g_imguiBeginChild       = nullptr;
FnImguiEndChild         g_imguiEndChild         = nullptr;
FnStdStringAssign       g_stdStringAssign       = nullptr;
FnCanBringClass         g_canBringClass         = nullptr;
FnContainerExtraSlots   g_containerExtraSlots   = nullptr;

FnGetMachineClassId     g_getMachineClassId     = nullptr;
FnIsWalker              g_isWalker              = nullptr;
FnGetCoupledTool        g_getCoupledTool        = nullptr;
FnLocalBringEntry       g_localBringEntry       = nullptr;
FnHostBring             g_origHostBring         = nullptr;
FnLocalSendBack         g_localSendBack         = nullptr;
FnApplyBroughtWrapper   g_origApplyBrought      = nullptr;
FnBeforeRemoveUnseat    g_beforeRemoveUnseat    = nullptr;
FnRemoveMachine         g_removeMachine         = nullptr;
FnQueueBroughtBroadcast g_queueBroughtBroadcast = nullptr;
FnLeaveSeat             g_leaveSeat             = nullptr;
FnRecoveryFee           g_origRecoveryFee       = nullptr;
FnRecordFound           g_origRecordFound       = nullptr;
FnSaveCore              g_origSaveCore          = nullptr;
FnSaveSync              g_origSaveSync          = nullptr;
FnRunWorld              g_origRunWorld          = nullptr;
FnWorldStep             g_origWorldStep         = nullptr;
FnHudOverlay            g_origHudOverlay        = nullptr;

// Feature runtime state (protected by g_featureLock unless thread_local)
dtme::ledger::PurchaseLedger g_ledger;
dtme::profile::ProfileStore g_profileStore;
std::unordered_map<std::string, std::string> g_unlistedTomlCache;
std::unordered_map<std::string, ModItemCatalogMeta> g_catalogMetaCache;
uint64_t g_catalogMetaModGen = 0;
bool g_catalogMetaLoaded = false;
bool g_configWarningToastShown = false;
std::string g_goalReachedToastId;
int64_t g_lastGoalCheckQpc = 0;

struct SellConfirmState {
    bool active = false;
    std::string itemId;
    uint8_t subtab = 0xFFu;
    int64_t armedQpc = 0;
};
SellConfirmState g_sellConfirm{};

struct PendingCoopBuy {
    bool active = false;
    std::string itemId;
    std::string displayName;
    double expectedPrice = 0.0;
    double creditsBefore = 0.0;
    double tdCreditEligible = 0.0;
    int64_t startQpc = 0;
};
PendingCoopBuy g_pendingCoopBuy{};

struct LocalTestDriveState {
    bool active = false;
    int32_t machineIdx = -1;
    std::string classId;
    std::string displayName;
    int64_t startQpc = 0;
    int durationSec = 60;
    double feePaid = 0.0;
    bool warned30s = false;
    bool endRequested = false;
    bool buyConfirmArmed = false;
    int64_t buyConfirmQpc = 0;
    bool buyRequested = false;
    int unseatWaitTicks = 0;
    int64_t lastRetryQpc = 0;
    int64_t despawnStartQpc = 0;
};
LocalTestDriveState g_localTestDrive{};

struct PendingTestDriveState {
    bool active = false;
    std::string classId;
    std::string displayName;
    double fee = 0.0;
    int durationSec = 60;
    int64_t startQpc = 0;
};
PendingTestDriveState g_pendingTestDrive{};

struct HostPendingPeerTestDrive {
    std::string classId;
    int64_t receivedQpc = 0;
};
struct HostActivePeerTestDrive {
    int32_t machineIdx = -1;
    std::string classId;
    int64_t expiresQpc = 0;
};
struct HostDeniedPeerTestDrive {
    std::string classId;
    int64_t expireQpc = 0;
};
constexpr size_t kMaxDeniedEntriesPerPeer = 8;
std::unordered_map<int32_t, HostPendingPeerTestDrive> g_hostPendingPeerTestDrives;
std::unordered_map<int32_t, HostActivePeerTestDrive> g_hostPeerTestDrives;
std::unordered_map<int32_t, std::vector<HostDeniedPeerTestDrive>> g_hostDeniedPeerTestDrives;

void* g_lastWorldGame = nullptr;

// Thread-local UI injection markers
thread_local bool  t_inBoardDraw       = false;
thread_local void* t_boardGame         = nullptr;
thread_local void* t_boardState        = nullptr;
thread_local bool  t_sawBuyPushId      = false;
thread_local bool  t_inModShopWidgets  = false;

struct ModShopWidgetGuard {
    bool prev;
    ModShopWidgetGuard() : prev(t_inModShopWidgets) { t_inModShopWidgets = true; }
    ~ModShopWidgetGuard() { t_inModShopWidgets = prev; }
    ModShopWidgetGuard(const ModShopWidgetGuard&) = delete;
    ModShopWidgetGuard& operator=(const ModShopWidgetGuard&) = delete;
};

// ============================================================================
// Low-level timing, formatting & ABI helpers
// ============================================================================

int64_t NowQpc() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

int64_t QpcFreq() {
    static int64_t s_freq = []() {
        LARGE_INTEGER li{};
        QueryPerformanceFrequency(&li);
        return (li.QuadPart > 0) ? li.QuadPart : 10000000LL;
    }();
    return s_freq;
}

double QpcElapsedSec(int64_t startQpc, int64_t nowQpc) {
    if (nowQpc <= startQpc) {
        return 0.0;
    }
    return static_cast<double>(nowQpc - startQpc) / static_cast<double>(QpcFreq());
}

std::string FormatCreditsInt(double value) {
    if (!std::isfinite(value) || value < 0.0) {
        value = 0.0;
    }
    const long long rounded = static_cast<long long>(std::llround(value));
    char raw[64]{};
    _snprintf_s(raw, sizeof(raw), _TRUNCATE, "%lld", rounded);
    std::string s(raw);
    std::string out;
    out.reserve(s.size() + s.size() / 3);
    const size_t len = s.size();
    for (size_t i = 0; i < len; ++i) {
        if (i > 0 && ((len - i) % 3) == 0) {
            out.push_back(',');
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string FormatDurationShort(int sec, bool useRu) {
    char buf[32]{};
    if (sec >= 60 && (sec % 60) == 0) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, useRu ? "%d\xD0\xBC" : "%dm", sec / 60);
    } else {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, useRu ? "%d\xD1\x81" : "%ds", sec);
    }
    return std::string(buf);
}

LibstdcxxString MakeReadOnlyLibstdcxxFacade(std::string& backing) {
    if (backing.capacity() < 16) {
        backing.reserve(32);
    }
    LibstdcxxString facade{};
    facade._M_p = backing.data();
    facade._M_len = backing.size();
    facade._M_cap = backing.capacity();
    return facade;
}

// Truncate UTF-8 safely without splitting a multi-byte sequence.
size_t Utf8SafePrefixLen(std::string_view sv, size_t maxBytes) {
    if (sv.size() <= maxBytes) {
        return sv.size();
    }
    size_t n = maxBytes;
    while (n > 0 && (static_cast<unsigned char>(sv[n]) & 0xC0u) == 0x80u) {
        --n;
    }
    return n;
}

// RAII libstdc++ std::string allocated on the game's MinGW heap (or SSO <= 15 B).
// Safe for functions that move from the string (show_toast) or write into it (errOut).
struct GameOwnedString {
    LibstdcxxString str{};

    GameOwnedString() {
        str._M_p = str._M_buf;
        str._M_len = 0;
        str._M_buf[0] = '\0';
    }

    explicit GameOwnedString(std::string_view sv) : GameOwnedString() {
        Assign(sv);
    }

    void Assign(std::string_view sv) {
        Reset();
        if (sv.size() <= 15) {
            if (!sv.empty()) {
                std::memcpy(str._M_buf, sv.data(), sv.size());
            }
            str._M_buf[sv.size()] = '\0';
            str._M_p = str._M_buf;
            str._M_len = sv.size();
            return;
        }
        if (g_gameOpNew) {
            void* mem = g_gameOpNew(sv.size() + 1);
            if (mem) {
                auto* dst = static_cast<char*>(mem);
                std::memcpy(dst, sv.data(), sv.size());
                dst[sv.size()] = '\0';
                str._M_p = dst;
                str._M_len = sv.size();
                str._M_cap = sv.size();
                return;
            }
        }
        const size_t safeLen = Utf8SafePrefixLen(sv, 15);
        if (safeLen > 0) {
            std::memcpy(str._M_buf, sv.data(), safeLen);
        }
        str._M_buf[safeLen] = '\0';
        str._M_p = str._M_buf;
        str._M_len = safeLen;
    }

    void Reset() {
        if (str._M_p && str._M_p != str._M_buf && g_stdStringDtor) {
            g_stdStringDtor(&str);
        }
        str._M_p = str._M_buf;
        str._M_len = 0;
        str._M_buf[0] = '\0';
    }

    std::string_view View() const {
        if (!str._M_p || str._M_len == 0) {
            return {};
        }
        return std::string_view(str._M_p, str._M_len);
    }

    ~GameOwnedString() {
        Reset();
    }

    GameOwnedString(const GameOwnedString&) = delete;
    GameOwnedString& operator=(const GameOwnedString&) = delete;
};

void ShowGameToast(void* game, std::string_view title, std::string_view subtitle) {
    if (!game || !g_showToast) {
        return;
    }
    // Dirt Town's show_toast(game, &visibleMsg, &logEcho) renders arg2 on screen and only echoes
    // arg3 to run.*.log. Combine title + subtitle into visibleMsg so the full details appear in-game.
    std::string combined;
    if (!title.empty() && !subtitle.empty()) {
        combined.reserve(title.size() + 3 + subtitle.size());
        combined.append(title.data(), title.size());
        combined.append(" - ");
        combined.append(subtitle.data(), subtitle.size());
    } else if (!title.empty()) {
        combined.assign(title.data(), title.size());
    } else {
        combined.assign(subtitle.data(), subtitle.size());
    }
    GameOwnedString msg(combined);
    GameOwnedString logEcho(combined);
    g_showToast(game, &msg.str, &logEcho.str);
}

std::string FormatNativeBringError(std::string_view rawErr, bool useRu) {
    auto contains = [rawErr](std::string_view needle) {
        return rawErr.find(needle) != std::string_view::npos;
    };
    if (contains("no room for another bed")) {
        return useRu
            ? "\xD0\x9B\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 \xD0\xBA\xD1\x83\xD0\xB7\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB2/\xD0\xBA\xD0\xBE\xD0\xBD\xD1\x82\xD0\xB5\xD0\xB9\xD0\xBD\xD0\xB5\xD1\x80\xD0\xBE\xD0\xB2 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5 (16): \xD0\xBE\xD1\x82\xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBB\xD0\xB8\xD1\x88\xD0\xBD\xD0\xB8\xD0\xB9 \xD1\x81\xD0\xB0\xD0\xBC\xD0\xBE\xD1\x81\xD0\xB2\xD0\xB0\xD0\xBB \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBA\xD0\xBE\xD0\xB2\xD1\x88 \xD0\xB2 \xD0\xB3\xD0\xB0\xD1\x80\xD0\xB0\xD0\xB6"
            : "Site container limit (16): send back an unused dump truck or bucket";
    }
    if (contains("no room for another bucket")) {
        return useRu
            ? "\xD0\x9B\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 \xD0\xBA\xD0\xBE\xD0\xB2\xD1\x88\xD0\xB5\xD0\xB9/\xD0\xBA\xD0\xBE\xD0\xBD\xD1\x82\xD0\xB5\xD0\xB9\xD0\xBD\xD0\xB5\xD1\x80\xD0\xBE\xD0\xB2 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5 (16): \xD0\xBE\xD1\x82\xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBB\xD0\xB8\xD1\x88\xD0\xBD\xD0\xB8\xD0\xB9 \xD0\xBA\xD0\xBE\xD0\xB2\xD1\x88 \xD0\xB8\xD0\xBB\xD0\xB8 \xD1\x81\xD0\xB0\xD0\xBC\xD0\xBE\xD1\x81\xD0\xB2\xD0\xB0\xD0\xBB \xD0\xB2 \xD0\xB3\xD0\xB0\xD1\x80\xD0\xB0\xD0\xB6"
            : "Site container limit (16): send back an unused bucket or dump truck";
    }
    if (contains("no room for another hopper")) {
        return useRu
            ? "\xD0\x9B\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 \xD0\xB1\xD1\x83\xD0\xBD\xD0\xBA\xD0\xB5\xD1\x80\xD0\xBE\xD0\xB2/\xD0\xBA\xD0\xBE\xD0\xBD\xD1\x82\xD0\xB5\xD0\xB9\xD0\xBD\xD0\xB5\xD1\x80\xD0\xBE\xD0\xB2 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5 (16): \xD1\x83\xD0\xB1\xD0\xB5\xD1\x80\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBB\xD0\xB8\xD1\x88\xD0\xBD\xD1\x8E\xD1\x8E \xD0\xB4\xD1\x80\xD0\xBE\xD0\xB1\xD0\xB8\xD0\xBB\xD0\xBA\xD1\x83 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBA\xD0\xBE\xD0\xB2\xD1\x88 \xD0\xB2 \xD0\xB3\xD0\xB0\xD1\x80\xD0\xB0\xD0\xB6"
            : "Site container limit (16): send back an unused crusher, hopper, or bucket";
    }
    if (contains("no room beside the station")) {
        return useRu
            ? "\xD0\x9D\xD0\xB5\xD1\x82 \xD0\xBC\xD0\xB5\xD1\x81\xD1\x82\xD0\xB0 \xD1\x80\xD1\x8F\xD0\xB4\xD0\xBE\xD0\xBC \xD1\x81 \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB4\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB9 \xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD1\x86\xD0\xB8\xD0\xB5\xD0\xB9 - \xD0\xBE\xD1\x81\xD0\xB2\xD0\xBE\xD0\xB1\xD0\xBE\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBF\xD0\xBB\xD0\xBE\xD1\x89\xD0\xB0\xD0\xB4\xD0\xBA\xD1\x83 \xD1\x81\xD0\xBF\xD0\xB0\xD0\xB2\xD0\xBD\xD0\xB0"
            : "No room beside the Forward Station - clear the delivery pad";
    }
    if (contains("cannot be spawned")) {
        return useRu
            ? "\xD0\xAD\xD1\x82\xD1\x83 \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD1\x83 \xD0\xBD\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xB7\xD1\x8F \xD0\xB7\xD0\xB0\xD1\x81\xD0\xBF\xD0\xB0\xD0\xB2\xD0\xBD\xD0\xB8\xD1\x82\xD1\x8C \xD0\xBD\xD0\xB0 \xD1\x82\xD0\xB5\xD0\xBA\xD1\x83\xD1\x89\xD0\xB5\xD0\xB9 \xD0\xBF\xD0\xBB\xD0\xBE\xD1\x89\xD0\xB0\xD0\xB4\xD0\xBA\xD0\xB5"
            : "This machine cannot be spawned on this site";
    }
    if (contains("no numbers left for another machine")) {
        return useRu
            ? "\xD0\x9D\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5 \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8\xD0\xB3\xD0\xBD\xD1\x83\xD1\x82 \xD0\xBF\xD1\x80\xD0\xB5\xD0\xB4\xD0\xB5\xD0\xBB \xD0\xBA\xD0\xBE\xD0\xBB\xD0\xB8\xD1\x87\xD0\xB5\xD1\x81\xD1\x82\xD0\xB2\xD0\xB0 \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD0\xB8"
            : "Site machine slot limit reached";
    }
    if (contains("not in the editor")) {
        return useRu
            ? "\xD0\x9D\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xBD\xD0\xBE \xD0\xB2 \xD1\x80\xD0\xB5\xD0\xB4\xD0\xB0\xD0\xBA\xD1\x82\xD0\xBE\xD1\x80\xD0\xB5 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82"
            : "Unavailable in map editor";
    }
    if (contains("not while a take plays")) {
        return useRu
            ? "\xD0\x9D\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xBD\xD0\xBE \xD0\xB2\xD0\xBE \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD1\x8F \xD0\xB2\xD0\xBE\xD1\x81\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB8\xD0\xB7\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xB7\xD0\xB0\xD0\xBF\xD0\xB8\xD1\x81\xD0\xB8"
            : "Unavailable while a replay is playing";
    }
    if (contains("Test drive denied")) {
        return useRu
            ? "\xD0\xA5\xD0\xBE\xD1\x81\xD1\x82 \xD0\xBE\xD1\x82\xD0\xBA\xD0\xBB\xD0\xBE\xD0\xBD\xD0\xB8\xD0\xBB \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 (\xD0\xBF\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB5\xD1\x80\xD1\x8C\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0\xD1\x81\xD1\x82\xD1\x80\xD0\xBE\xD0\xB9\xD0\xBA\xD0\xB8 \xD1\x85\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBB\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 1 \xD1\x88\xD1\x82.)"
            : "Host denied Test Drive (check host settings or 1-per-player limit)";
    }
    if (!rawErr.empty()) {
        return std::string(rawErr);
    }
    return useRu
        ? "\xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD0\xB8\xD1\x82\xD1\x8C \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD1\x83"
        : "Could not deliver vehicle";
}

void AssignGameErrString(LibstdcxxString* dst, std::string_view msg) {
    if (!dst) {
        return;
    }
    if (dst->_M_p && dst->_M_p != dst->_M_buf && g_stdStringDtor) {
        g_stdStringDtor(dst);
    }
    if (msg.size() <= 15) {
        if (!msg.empty()) {
            std::memcpy(dst->_M_buf, msg.data(), msg.size());
        }
        dst->_M_buf[msg.size()] = '\0';
        dst->_M_p = dst->_M_buf;
        dst->_M_len = msg.size();
        return;
    }
    if (g_gameOpNew) {
        void* mem = g_gameOpNew(msg.size() + 1);
        if (mem) {
            auto* out = static_cast<char*>(mem);
            std::memcpy(out, msg.data(), msg.size());
            out[msg.size()] = '\0';
            dst->_M_p = out;
            dst->_M_len = msg.size();
            dst->_M_cap = msg.size();
            return;
        }
    }
    const size_t safeLen = Utf8SafePrefixLen(msg, 15);
    if (safeLen > 0) {
        std::memcpy(dst->_M_buf, msg.data(), safeLen);
    }
    dst->_M_buf[safeLen] = '\0';
    dst->_M_p = dst->_M_buf;
    dst->_M_len = safeLen;
}

bool HostSupportsTestDriveClient() {
    return g_cb.is_host_sync_active && g_cb.is_host_sync_active() &&
           g_cb.host_supports_test_drive_proto && g_cb.host_supports_test_drive_proto();
}

void ClearSellConfirmIfActive() {
    FeatureLockGuard lock;
    if (g_sellConfirm.active) {
        g_sellConfirm = SellConfirmState{};
    }
}

void PruneHostDeniedPeerTestDrivesLocked(int64_t nowQpc) {
    for (auto it = g_hostDeniedPeerTestDrives.begin(); it != g_hostDeniedPeerTestDrives.end(); ) {
        auto& vec = it->second;
        vec.erase(
            std::remove_if(vec.begin(), vec.end(), [nowQpc](const HostDeniedPeerTestDrive& d) {
                return d.expireQpc <= nowQpc;
            }),
            vec.end()
        );
        if (vec.empty()) {
            it = g_hostDeniedPeerTestDrives.erase(it);
        } else {
            ++it;
        }
    }
}

void RecordHostDeniedPeerTestDriveLocked(int32_t peerPlayerId, const std::string& classId, int64_t nowQpc) {
    PruneHostDeniedPeerTestDrivesLocked(nowQpc);
    const int64_t expireQpc = nowQpc + 15LL * QpcFreq();
    auto& vec = g_hostDeniedPeerTestDrives[peerPlayerId];
    for (auto& entry : vec) {
        if (entry.classId == classId) {
            entry.expireQpc = expireQpc;
            return;
        }
    }
    if (vec.size() >= kMaxDeniedEntriesPerPeer) {
        vec.erase(vec.begin());
    }
    vec.push_back(HostDeniedPeerTestDrive{ classId, expireQpc });
}

bool ConsumeHostDeniedPeerTestDriveLocked(int32_t peerPlayerId, std::string_view classId, int64_t nowQpc) {
    const auto it = g_hostDeniedPeerTestDrives.find(peerPlayerId);
    if (it == g_hostDeniedPeerTestDrives.end()) {
        return false;
    }
    auto& vec = it->second;
    vec.erase(
        std::remove_if(vec.begin(), vec.end(), [nowQpc](const HostDeniedPeerTestDrive& d) {
            return d.expireQpc <= nowQpc;
        }),
        vec.end()
    );
    bool matched = false;
    for (auto entryIt = vec.begin(); entryIt != vec.end(); ++entryIt) {
        if (entryIt->classId == classId) {
            vec.erase(entryIt);
            matched = true;
            break;
        }
    }
    if (vec.empty()) {
        g_hostDeniedPeerTestDrives.erase(it);
    }
    return matched;
}

inline uint8_t ReadU8(const void* base, size_t off) {
    return *(static_cast<const uint8_t*>(base) + off);
}

inline int32_t ReadI32(const void* base, size_t off) {
    int32_t v = 0;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof(v));
    return v;
}

inline float ReadF32(const void* base, size_t off) {
    float v = 0.0f;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof(v));
    return v;
}

inline size_t ReadSize(const void* base, size_t off) {
    size_t v = 0;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof(v));
    return v;
}

inline void* ReadPtr(const void* base, size_t off) {
    void* v = nullptr;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof(v));
    return v;
}

void PromoteActiveTestDriveOnPurchase(void* game, const std::string& purchasedId) {
    const bool isMp = game && (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const bool isHost = game && (ReadU8(game, kGameIsHostOff) != 0);

    bool promotedInPlace = false;
    bool requestedClientReturn = false;
    int32_t tdIdx = -1;
    {
        FeatureLockGuard lock;
        if (g_localTestDrive.active && g_localTestDrive.classId == purchasedId) {
            tdIdx = g_localTestDrive.machineIdx;
            if (!isMp || isHost) {
                g_localTestDrive = LocalTestDriveState{};
                promotedInPlace = true;
            } else if (!g_localTestDrive.endRequested) {
                // Co-op client: never disarm host enforcement via 0x7F CANCEL; cleanly end the
                // rental while the newly purchased vehicle is owned and immediately summonable.
                g_localTestDrive.endRequested = true;
                requestedClientReturn = true;
            }
        }
    }
    if (promotedInPlace) {
        dtme::log::Info(
            "Promoted active Test Drive '%s' (idx=%d) after purchase; vehicle will remain on site and save normally",
            purchasedId.c_str(),
            tdIdx
        );
    } else if (requestedClientReturn) {
        dtme::log::Info(
            "Purchased actively test-driven vehicle '%s' (idx=%d) on Co-op client; ending rental cleanly",
            purchasedId.c_str(),
            tdIdx
        );
    }
}

std::wstring Utf8ToWide(std::string_view sv) {
    if (sv.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), nullptr, 0
    );
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), out.data(), needed
    );
    if (written <= 0) {
        return {};
    }
    return out;
}

std::wstring GetPlayerDirWide() {
    if (!g_getPlayerDir) {
        return {};
    }
    const LibstdcxxString* dir = g_getPlayerDir();
    if (!dir || !dir->_M_p || dir->_M_len == 0 || dir->_M_len > 4096) {
        return {};
    }
    return Utf8ToWide(std::string_view(dir->_M_p, dir->_M_len));
}

bool EnsureLedgerLoadedLocked() {
    const std::wstring dir = GetPlayerDirWide();
    if (dir.empty()) {
        return false;
    }
    if (!g_ledger.IsLoaded() || g_ledger.PlayerDir() != dir) {
        const bool ok = g_ledger.Load(dir);
        if (!ok && g_ledger.WasTampered()) {
            dtme::log::Warn(
                "Purchase ledger integrity check failed (tampered or cross-profile copy); "
                "using safe unscaled-base fallback until next purchase/save"
            );
        } else if (ok) {
            dtme::log::Info("Purchase ledger loaded (%zu entries)", g_ledger.EntryCount());
        }
    }
    return g_ledger.IsLoaded();
}

bool EnsureProfileStoreLoadedLocked() {
    const std::wstring dir = GetPlayerDirWide();
    if (dir.empty()) {
        return false;
    }
    if (!g_profileStore.IsLoaded() || g_profileStore.PlayerDir() != dir) {
        g_profileStore.Load(dir);
    }
    return g_profileStore.IsLoaded();
}

std::string MakeContextTag(void* game) {
    if (!game) {
        return "SP";
    }
    if (ReadU8(game, kGameIsMultiplayerOff) == 0) {
        return "SP";
    }
    return (ReadU8(game, kGameIsHostOff) != 0) ? "Host" : "Co-op";
}

void RecordHistoryEvent(
    void* game,
    dtme::profile::HistoryKind kind,
    const std::string& itemId,
    const std::string& displayName,
    double amountDelta,
    double creditApplied,
    double balanceAfter
) {
    dtme::profile::HistoryEntry e{};
    e.timestamp = dtme::profile::CurrentLocalTimestamp();
    e.kind = kind;
    e.item_id = itemId;
    e.display_name = displayName.empty() ? itemId : displayName;
    e.amount_delta = amountDelta;
    e.credit_applied = creditApplied;
    e.balance_after = balanceAfter;
    e.context = MakeContextTag(game);

    FeatureLockGuard lock;
    if (EnsureProfileStoreLoadedLocked()) {
        g_profileStore.AppendHistory(e);
    }
}

dtme::ui::SiteContainersInfo QuerySiteContainersInfo(
    void* game,
    const std::string& selectedId,
    bool checkSelectedSpawn,
    bool useRu
) {
    dtme::ui::SiteContainersInfo info{};
    if (!game || !g_containerExtraSlots) {
        return info;
    }
    if (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0) {
        return info;
    }

    const void* bedPool = ReadPtr(game, kGameBedPoolOff);
    const size_t machinesCount = ReadSize(game, kGameMachinesCountOff);
    auto* const* machines = static_cast<void* const*>(ReadPtr(game, kGameMachinesDataOff));
    const size_t totalBeds = ReadSize(game, kGameContainerTotalOff);
    const size_t freeBeds = ReadSize(game, kGameContainerFreeOff);

    if (bedPool && machinesCount <= kMaxMachinesScan && totalBeds <= 1024 && freeBeds <= 1024) {
        const auto* vecData = static_cast<const uint8_t*>(ReadPtr(bedPool, 0x30));
        const size_t vecCount = ReadSize(bedPool, 0x38);
        if (vecCount <= 1024 && (vecCount == 0 || vecData != nullptr)) {
            size_t detached = 0;
            for (size_t i = 0; i < vecCount; ++i) {
                const int32_t ownerIdx = ReadI32(vecData + i * 0xF0, 0x40);
                if (ownerIdx < 0 || static_cast<size_t>(ownerIdx) >= machinesCount ||
                    !machines || machines[ownerIdx] == nullptr) {
                    ++detached;
                }
            }
            const size_t extra = g_containerExtraSlots(game);
            if (extra <= 1024) {
                const int64_t active = static_cast<int64_t>(totalBeds) - static_cast<int64_t>(freeBeds) + static_cast<int64_t>(detached);
                info.active_containers = static_cast<int>((std::max)(static_cast<int64_t>(0), (std::min)(active, static_cast<int64_t>(1024))));
                info.max_containers = static_cast<int>(16 + extra);
                info.valid = true;
            }
        }
    }

    if (checkSelectedSpawn && g_canBringClass && !selectedId.empty() && selectedId.size() <= 256) {
        std::string clsCopy = selectedId;
        LibstdcxxString clsFacade = MakeReadOnlyLibstdcxxFacade(clsCopy);
        const char* rawErr = g_canBringClass(game, &clsFacade);
        if (rawErr && rawErr[0] != '\0') {
            info.selected_can_bring_err = FormatNativeBringError(std::string_view(rawErr), useRu);
        }
    }
    return info;
}

// ============================================================================
// Game state & OwnedState RB-tree helpers
// ============================================================================

double* GetCreditsPtr(void* game) {
    if (!game) {
        return nullptr;
    }
    auto* owned = static_cast<uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!owned) {
        return nullptr;
    }
    const uint8_t useAlt = owned[kOwnedUseAltOff];
    return reinterpret_cast<double*>(owned + (useAlt ? kOwnedAltCreditsOff : kOwnedPrimaryCreditsOff));
}

double GetCreditsValue(const void* game) {
    if (!game) {
        return 0.0;
    }
    if (g_gameCredits) {
        return g_gameCredits(game);
    }
    const auto* owned = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!owned) {
        return 0.0;
    }
    const uint8_t useAlt = owned[kOwnedUseAltOff];
    double v = 0.0;
    std::memcpy(&v, owned + (useAlt ? kOwnedAltCreditsOff : kOwnedPrimaryCreditsOff), sizeof(v));
    return v;
}

void SaveOwnedNow(void* game) {
    if (!game || !g_gameOwnedClasses || !g_saveOwned) {
        return;
    }
    const auto* owned = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!owned || owned[kOwnedUseAltOff] != 0) {
        return;
    }
    double* creditsPtr = GetCreditsPtr(game);
    void* ownedSet = g_gameOwnedClasses(game);
    if (!creditsPtr || !ownedSet) {
        return;
    }
    g_saveOwned(ownedSet, *creditsPtr);
}

LibstdcxxStringSetNode* FindNodeInOwnedSet(void* ownedSetPtr, std::string_view targetId) {
    if (!ownedSetPtr || targetId.empty()) {
        return nullptr;
    }
    auto* set = static_cast<LibstdcxxStringSet*>(ownedSetPtr);
    if (set->node_count == 0) {
        return nullptr;
    }
    LibstdcxxRbTreeNodeBase* cur = set->header.parent;
    for (int step = 0; cur != nullptr && step < 128; ++step) {
        auto* node = reinterpret_cast<LibstdcxxStringSetNode*>(cur);
        const char* p = node->value._M_p;
        const size_t len = node->value._M_len;
        if (!p || len > 4096) {
            return nullptr;
        }
        const std::string_view nodeSv(p, len);
        const int cmp = targetId.compare(nodeSv);
        if (cmp == 0) {
            return node;
        }
        cur = (cmp < 0) ? cur->left : cur->right;
    }
    return nullptr;
}

bool EraseNodeFromOwnedSet(void* ownedSetPtr, LibstdcxxStringSetNode* node) {
    if (!ownedSetPtr || !node || !g_rbTreeRebalanceErase || !g_stdStringDtor || !g_gameOpDelete) {
        return false;
    }
    auto* set = static_cast<LibstdcxxStringSet*>(ownedSetPtr);
    if (set->node_count == 0) {
        return false;
    }
    void* unlinked = g_rbTreeRebalanceErase(node, &set->header);
    if (!unlinked) {
        return false;
    }
    g_stdStringDtor(static_cast<uint8_t*>(unlinked) + offsetof(LibstdcxxStringSetNode, value));
    g_gameOpDelete(unlinked);
    --set->node_count;
    return true;
}

bool IsClassOwnedInSet(void* game, std::string_view classId) {
    if (!game || !g_gameOwnedClasses) {
        return false;
    }
    void* ownedSet = g_gameOwnedClasses(game);
    return FindNodeInOwnedSet(ownedSet, classId) != nullptr;
}

bool IsStrictlyModItem(std::string_view id) {
    if (id.empty() || id.size() > 256 || !g_getModRegistry || !g_findModItem) {
        return false;
    }
    void* reg = g_getModRegistry();
    if (!reg) {
        return false;
    }
    LibstdcxxStringView sv{ id.size(), id.data() };
    if (!g_findModItem(reg, &sv)) {
        return false;
    }
    if (g_cb.is_vanilla_shop_section) {
        std::string idStr(id);
        if (g_cb.is_vanilla_shop_section(idStr)) {
            return false;
        }
    }
    return true;
}

bool LookupModStationItem(std::string_view id, uint8_t& outCat, std::string& outDisplayName) {
    if (!IsStrictlyModItem(id) || !g_stationItems) {
        return false;
    }
    StationItemSpan span{};
    g_stationItems(&span);
    if (!span.data || span.count == 0) {
        return false;
    }
    for (size_t i = 0; i < span.count; ++i) {
        const StationItem& si = span.data[i];
        if (!si.id || si.id[0] == '\0') {
            continue;
        }
        if (id == si.id) {
            outCat = si.cat;
            outDisplayName = (si.display_name && si.display_name[0] != '\0')
                ? std::string(si.display_name)
                : std::string(id);
            return true;
        }
    }
    return false;
}

bool IsMachinePresent(const void* game, int32_t idx) {
    if (!game || idx < 0) {
        return false;
    }
    const size_t count = ReadSize(game, kGameMachinesCountOff);
    const auto* machines = static_cast<void* const*>(ReadPtr(game, kGameMachinesDataOff));
    if (!machines || count == 0 || count > kMaxMachinesScan) {
        return false;
    }
    const size_t uIdx = static_cast<size_t>(idx);
    return uIdx < count && machines[uIdx] != nullptr;
}

size_t CountDeployedUnits(const void* game, std::string_view classId) {
    if (!game || classId.empty() || !g_getMachineClassId) {
        return 0;
    }
    const size_t machinesCount = ReadSize(game, kGameMachinesCountOff);
    const auto* machines = static_cast<void* const*>(ReadPtr(game, kGameMachinesDataOff));
    if (!machines || machinesCount == 0 || machinesCount > kMaxMachinesScan) {
        return 0;
    }

    const size_t broughtCount = ReadSize(game, kGameBroughtCountOff);
    const auto* brought = static_cast<const uint8_t*>(ReadPtr(game, kGameBroughtDataOff));
    if (!brought || broughtCount == 0) {
        return 0;
    }

    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);
    const size_t bringerCount = ReadSize(game, kGameBringerCountOff);
    const auto* bringer = static_cast<const uint8_t*>(ReadPtr(game, kGameBringerDataOff));

    size_t deployed = 0;
    for (size_t i = 0; i < machinesCount; ++i) {
        void* m = machines[i];
        if (!m) {
            continue;
        }
        if (g_isWalker && g_isWalker(game, m) != nullptr) {
            continue;
        }
        if (i >= broughtCount || brought[i] == 0) {
            continue;
        }
        if (isMp) {
            if (!bringer || i >= bringerCount) {
                continue;
            }
            const uint8_t b = bringer[i];
            if (b != 0u && b != 0xFFu && static_cast<int32_t>(b) != (localPid + 1)) {
                continue;
            }
        }
        const char* cid = g_getMachineClassId(game, i);
        if (cid && classId == cid) {
            ++deployed;
        }
    }
    return deployed;
}

void ForceDespawnMachine(
    void* game,
    int32_t idx,
    int32_t ownerPlayerId,
    const std::string& classId,
    bool broadcastMp
) {
    if (!game || !IsMachinePresent(game, idx) || !g_beforeRemoveUnseat || !g_removeMachine) {
        return;
    }
    const size_t uIdx = static_cast<size_t>(idx);
    // Disassembly-verified: remove_machine(game, uIdx) calls 0x140ef18c0 -> unlashes (0x140f5ce30)
    // and cleanly detaches any coupled tool (0x14102a1b0) onto the ground without deleting owned/starter attachments.
    g_beforeRemoveUnseat(game, uIdx);
    if (IsMachinePresent(game, idx)) {
        g_removeMachine(game, uIdx);
    }
    if (broadcastMp && g_queueBroughtBroadcast) {
        std::string clsCopy = classId;
        LibstdcxxString clsFacade = MakeReadOnlyLibstdcxxFacade(clsCopy);
        g_queueBroughtBroadcast(game, 1, ownerPlayerId, idx, &clsFacade, nullptr);
    }
}

bool HasAnyBringPending(const void* game) {
    if (!game) {
        return true;
    }
    const void* bp = ReadPtr(game, kGameBringPendingOff);
    if (!bp) {
        return true;
    }
    if (ReadSize(bp, kBringPendingClassLenOff) != 0) {
        return true;
    }
    if (ReadI32(bp, kBringPendingSendBackIdxOff) >= 0) {
        return true;
    }
    if (ReadU8(bp, kBringPendingSendBackFeeOff) != 0) {
        return true;
    }
    if (ReadI32(bp, kBringPendingFieldBringIdxOff) >= 0) {
        return true;
    }
    return false;
}

bool IsCoopSessionReady(const void* game) {
    if (!game) {
        return false;
    }
    if (ReadU8(game, kGameHostIsGoneOff) != 0) {
        return false;
    }
    const void* bp = ReadPtr(game, kGameBringPendingOff);
    if (!bp) {
        return false;
    }
    return ReadU8(bp, kBringPendingSessionReadyOff) != 0;
}

bool TryGetCachedUnlistedItemToml(const Config& cfg, const std::string& itemId, std::string& outToml) {
    outToml.clear();
    const auto ruleIt = cfg.items.find(itemId);
    if (ruleIt != cfg.items.end() && (ruleIt->second.free || ruleIt->second.has_price)) {
        return false;
    }
    if (!cfg.settings.auto_price_unlisted) {
        return false;
    }
    {
        FeatureLockGuard lock;
        const auto cacheIt = g_unlistedTomlCache.find(itemId);
        if (cacheIt != g_unlistedTomlCache.end()) {
            outToml = cacheIt->second;
            return !outToml.empty();
        }
    }
    std::vector<std::string> one{ itemId };
    auto scanned = ScanUnlistedModItemTomls(one);
    std::string text;
    auto found = scanned.find(itemId);
    if (found != scanned.end()) {
        text = std::move(found->second);
    }
    {
        FeatureLockGuard lock;
        auto [it, inserted] = g_unlistedTomlCache.emplace(itemId, text);
        outToml = it->second;
    }
    return !outToml.empty();
}

// ============================================================================
// Sell & Test Drive actions triggered from Shop UI
// ============================================================================

void ExecuteConfirmedSell(
    void* game,
    const std::string& itemId,
    const std::string& displayName,
    uint8_t itemCat,
    const Config& effCfg,
    bool useRu
) {
    if (!game || !g_gameOwnedClasses || !g_findShopEntry) {
        return;
    }
    if (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0) {
        return;
    }
    const auto* owned = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!owned || owned[kOwnedUseAltOff] != 0) {
        return;
    }
    if (!effCfg.settings.enabled || !effCfg.settings.allow_sell_mod_items || effCfg.settings.sell_refund_percent <= 0.0) {
        return;
    }
    if (!IsStrictlyModItem(itemId)) {
        return;
    }
    if (CountDeployedUnits(game, itemId) > 0) {
        return;
    }

    LibstdcxxStringView sv{ itemId.size(), itemId.data() };
    const ShopEntry* entry = g_findShopEntry(&sv);
    if (!entry || !std::isfinite(entry->price) || entry->price <= 0.0f) {
        return;
    }

    void* ownedSet = g_gameOwnedClasses(game);
    LibstdcxxStringSetNode* node = FindNodeInOwnedSet(ownedSet, itemId);
    double* creditsPtr = GetCreditsPtr(game);
    if (!node || !creditsPtr) {
        return;
    }

    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    bool hasLedger = false;
    double ledgerPaid = 0.0;
    {
        FeatureLockGuard lock;
        if (EnsureLedgerLoadedLocked()) {
            hasLedger = g_ledger.TryGetPaidPrice(itemId, ledgerPaid);
        }
    }

    std::string unlistedToml;
    const bool hasUnlistedToml = TryGetCachedUnlistedItemToml(effCfg, itemId, unlistedToml);
    const double unscaledBase = ComputeUnscaledBasePrice(
        effCfg, itemId, itemCat, hasUnlistedToml ? &unlistedToml : nullptr
    );
    const dtme::ledger::SellRefundCalc calc = dtme::ledger::ComputeSellRefund(
        hasLedger,
        ledgerPaid,
        static_cast<double>(entry->price),
        unscaledBase,
        effCfg.settings.sell_refund_percent,
        isMp
    );
    const double afterSale = *creditsPtr + calc.refund_amount;
    if (!calc.allowed || calc.refund_amount < 1.0 || !std::isfinite(afterSale) || afterSale <= *creditsPtr) {
        return;
    }

    if (!EraseNodeFromOwnedSet(ownedSet, node)) {
        dtme::log::Error("Sell failed: RB-tree erase returned false for '%s'", itemId.c_str());
        return;
    }

    *creditsPtr += calc.refund_amount;
    {
        FeatureLockGuard lock;
        if (EnsureLedgerLoadedLocked()) {
            g_ledger.RemoveEntry(itemId);
            if (!g_ledger.Save()) {
                dtme::log::Warn("Sell: failed to persist updated purchase ledger for '%s'", itemId.c_str());
            }
        }
    }
    SaveOwnedNow(game);
    RecordHistoryEvent(game, dtme::profile::HistoryKind::Sell, itemId, displayName, calc.refund_amount, 0.0, *creditsPtr);

    const std::string refundText = FormatCreditsInt(calc.refund_amount);
    const std::string toastTitle = useRu
        ? ("\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xBE: " + displayName)
        : ("Sold: " + displayName);
    const std::string toastSub = useRu
        ? ("+" + refundText + " \xD0\xBA\xD1\x80")
        : ("+" + refundText + " cr");
    ShowGameToast(game, toastTitle, toastSub);

    dtme::log::Info(
        "Sold mod item '%s' for +%.0f cr (basis=%.0f, used_ledger=%d, mp=%d, new_credits=%.2f)",
        itemId.c_str(),
        calc.refund_amount,
        calc.basis_price,
        calc.used_ledger ? 1 : 0,
        isMp ? 1 : 0,
        *creditsPtr
    );
}

void StartTestDrive(
    void* game,
    const std::string& itemId,
    const std::string& displayName,
    double fee,
    int durationSec,
    bool useRu
) {
    if (!game || !g_localBringEntry) {
        return;
    }
    if (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0) {
        return;
    }
    const auto* ownedState = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!ownedState || ownedState[kOwnedUseAltOff] != 0) {
        return;
    }

    double* creditsPtr = GetCreditsPtr(game);
    if (!creditsPtr || !std::isfinite(*creditsPtr) || !std::isfinite(fee) || *creditsPtr < fee) {
        return;
    }

    {
        FeatureLockGuard lock;
        if (g_localTestDrive.active || g_pendingTestDrive.active) {
            return;
        }
    }

    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);

    // Must step out of seat before calling local_bring_entry
    if (ReadI32(game, kGameSeatStateOff) == 2 && g_leaveSeat) {
        g_leaveSeat(game);
    }

    std::string clsBacking = itemId;
    LibstdcxxString clsFacade = MakeReadOnlyLibstdcxxFacade(clsBacking);
    GameOwnedString errOut;

    if (!isMp || isHost) {
        const int32_t idx = g_localBringEntry(game, &clsFacade, &errOut.str, 0);
        if (idx >= 0) {
            fee = dtme::ledger::ChargeTestDriveFee(creditsPtr, fee);
            if (fee > 0.0) {
                SaveOwnedNow(game);
            }
            {
                FeatureLockGuard lock;
                g_localTestDrive = LocalTestDriveState{};
                g_localTestDrive.active = true;
                g_localTestDrive.machineIdx = idx;
                g_localTestDrive.classId = itemId;
                g_localTestDrive.displayName = displayName;
                g_localTestDrive.startQpc = NowQpc();
                g_localTestDrive.durationSec = durationSec;
                g_localTestDrive.feePaid = fee;
            }
            RecordHistoryEvent(game, dtme::profile::HistoryKind::TestDrive, itemId, displayName, -fee, 0.0, *creditsPtr);

            const std::string durStr = FormatDurationShort(durationSec, useRu);
            const std::string title = useRu
                ? ("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2: " + displayName)
                : ("Test Drive: " + displayName);
            const std::string sub = (fee > 0.0)
                ? (durStr + " (-" + FormatCreditsInt(fee) + (useRu ? " \xD0\xBA\xD1\x80)" : " cr)"))
                : durStr;
            ShowGameToast(game, title, sub);

            dtme::log::Info(
                "Test Drive started (%s): class='%s', idx=%d, duration=%ds, fee=%.0f, remaining_credits=%.2f",
                isMp ? "co-op host" : "SP",
                itemId.c_str(),
                idx,
                durationSec,
                fee,
                *creditsPtr
            );
        } else {
            const std::string_view errSv = errOut.View();
            const std::string title = useRu
                ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5\xD0\xBD"
                : "Test Drive Unavailable";
            const std::string sub = FormatNativeBringError(errSv, useRu);
            ShowGameToast(game, title, sub);
            const std::string rawLog = errSv.empty() ? std::string("<empty>") : std::string(errSv);
            dtme::log::Warn(
                "Test Drive spawn refused for '%s' (rc=%d, err='%s'); 0 cr charged",
                itemId.c_str(),
                idx,
                rawLog.c_str()
            );
        }
        return;
    }

    // Co-op client path: strictly requires v1.1.0+ host (sync v2) so host enforces timers & save-hiding
    if (!HostSupportsTestDriveClient() || !g_cb.send_test_drive_notice_to_host) {
        const std::string title = useRu
            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5\xD0\xBD"
            : "Test Drive Unavailable";
        const std::string sub = useRu
            ? "\xD0\x94\xD0\xBB\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0 \xD0\xB2 \xD0\xBA\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5 \xD1\x83 \xD1\x85\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0 \xD0\xBD\xD1\x83\xD0\xB6\xD0\xB5\xD0\xBD Mod Economy v1.1.0+"
            : "Host needs Mod Economy v1.1.0+ for Test Drive";
        ShowGameToast(game, title, sub);
        dtme::log::Warn("Co-op client Test Drive blocked for '%s': host does not support sync v2", itemId.c_str());
        return;
    }

    const bool sentNotice = g_cb.send_test_drive_notice_to_host(dtme::sync::kTestDriveActionStart, itemId);
    if (!sentNotice) {
        const std::string title = useRu
            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5\xD0\xBD"
            : "Test Drive Unavailable";
        const std::string sub = useRu
            ? "\xD0\x9D\xD0\xB5 \xD1\x83\xD0\xB4\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C \xD1\x83\xD0\xB2\xD0\xB5\xD0\xB4\xD0\xBE\xD0\xBC\xD0\xB8\xD1\x82\xD1\x8C \xD1\x85\xD0\xBE\xD1\x81\xD1\x82"
            : "Could not notify host";
        ShowGameToast(game, title, sub);
        dtme::log::Warn("Co-op client Test Drive blocked for '%s': failed to send 0x7F START notice to host", itemId.c_str());
        return;
    }

    const int32_t rc = g_localBringEntry(game, &clsFacade, &errOut.str, 0);
    if (rc == -2) {
        FeatureLockGuard lock;
        g_pendingTestDrive = PendingTestDriveState{};
        g_pendingTestDrive.active = true;
        g_pendingTestDrive.classId = itemId;
        g_pendingTestDrive.displayName = displayName;
        g_pendingTestDrive.fee = fee;
        g_pendingTestDrive.durationSec = durationSec;
        g_pendingTestDrive.startQpc = NowQpc();
        dtme::log::Info(
            "Co-op client Test Drive requested from host: class='%s', fee=%.0f, duration=%ds, notice_sent=%d",
            itemId.c_str(),
            fee,
            durationSec,
            sentNotice ? 1 : 0
        );
    } else if (rc >= 0) {
        fee = dtme::ledger::ChargeTestDriveFee(creditsPtr, fee);
        if (fee > 0.0) {
            SaveOwnedNow(game);
        }
        {
            FeatureLockGuard lock;
            g_localTestDrive = LocalTestDriveState{};
            g_localTestDrive.active = true;
            g_localTestDrive.machineIdx = rc;
            g_localTestDrive.classId = itemId;
            g_localTestDrive.displayName = displayName;
            g_localTestDrive.startQpc = NowQpc();
            g_localTestDrive.durationSec = durationSec;
            g_localTestDrive.feePaid = fee;
        }
        RecordHistoryEvent(game, dtme::profile::HistoryKind::TestDrive, itemId, displayName, -fee, 0.0, *creditsPtr);
        dtme::log::Info("Co-op client Test Drive started immediately: class='%s', idx=%d", itemId.c_str(), rc);
    } else {
        if (sentNotice && g_cb.send_test_drive_notice_to_host) {
            g_cb.send_test_drive_notice_to_host(dtme::sync::kTestDriveActionCancel, itemId);
        }
        const std::string_view errSv = errOut.View();
        const std::string title = useRu
            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBD\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD1\x83\xD0\xBF\xD0\xB5\xD0\xBD"
            : "Test Drive Unavailable";
        const std::string sub = FormatNativeBringError(errSv, useRu);
        ShowGameToast(game, title, sub);
        const std::string rawLog = errSv.empty() ? std::string("<empty>") : std::string(errSv);
        dtme::log::Warn(
            "Co-op client Test Drive local_bring_entry failed for '%s' (rc=%d, err='%s'); 0 cr charged",
            itemId.c_str(),
            rc,
            rawLog.c_str()
        );
    }
}

void RenderModShopButtons(void* game, void* boardState) {
    ModShopWidgetGuard widgetGuard;

    if (!game || !boardState || !g_cb.get_effective_config || !g_findShopEntry ||
        !g_gameOwnedClasses || !g_imguiGetItemRectMin || !g_imguiGetItemRectMax ||
        !g_imguiCalcTextSize || !g_imguiSetCursorScrPos || !g_imguiButton ||
        !g_imguiPushStyleColorU32 || !g_imguiPopStyleColor || !g_imguiBeginDisabled ||
        !g_origImguiEndDisabled || !g_imguiIsItemHovered || !g_imguiSetTooltip) {
        return;
    }

    if (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0) {
        ClearSellConfirmIfActive();
        return;
    }
    const auto* ownedState = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!ownedState || ownedState[kOwnedUseAltOff] != 0) {
        ClearSellConfirmIfActive();
        return;
    }
    if (ReadU8(boardState, kBoardInShopTabOff) != 1) {
        ClearSellConfirmIfActive();
        return;
    }
    const uint8_t subtab = ReadU8(boardState, kBoardShopSubtabOff);
    if (subtab != 0 && subtab != 1) {
        ClearSellConfirmIfActive();
        return;
    }

    const auto* selStr = reinterpret_cast<const LibstdcxxString*>(
        static_cast<const uint8_t*>(boardState) + kBoardSelectedItemOff
    );
    if (!selStr->_M_p || selStr->_M_len == 0 || selStr->_M_len > 256) {
        ClearSellConfirmIfActive();
        return;
    }
    const std::string selectedId(selStr->_M_p, selStr->_M_len);

    uint8_t itemCat = 0;
    std::string displayName;
    if (!LookupModStationItem(selectedId, itemCat, displayName)) {
        ClearSellConfirmIfActive();
        return;
    }

    LibstdcxxStringView sv{ selectedId.size(), selectedId.data() };
    const ShopEntry* entry = g_findShopEntry(&sv);
    if (!entry || !std::isfinite(entry->price) || entry->price <= 0.0f) {
        ClearSellConfirmIfActive();
        return;
    }

    const PodVec2 buyMin = g_imguiGetItemRectMin();
    const PodVec2 buyMax = g_imguiGetItemRectMax();
    if (!std::isfinite(buyMin.x) || !std::isfinite(buyMin.y) ||
        !std::isfinite(buyMax.x) || !std::isfinite(buyMax.y) ||
        (buyMax.x - buyMin.x) < 16.0f || (buyMax.y - buyMin.y) < 10.0f) {
        return;
    }
    const float buyH = (std::max)(24.0f, buyMax.y - buyMin.y);

    const Config effCfg = g_cb.get_effective_config();
    if (!effCfg.settings.enabled) {
        return;
    }
    const bool useRu = ShouldUseRussian(effCfg.settings);
    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);

    void* ownedSet = g_gameOwnedClasses(game);
    const bool isOwned = (FindNodeInOwnedSet(ownedSet, selectedId) != nullptr);

    // ------------------------------------------------------------------------
    // Case A: OWNED mod item (vehicles & attachments) -> Sell button
    // ------------------------------------------------------------------------
    if (isOwned) {
        if (!effCfg.settings.allow_sell_mod_items || effCfg.settings.sell_refund_percent <= 0.0) {
            return;
        }

        bool hasLedger = false;
        double ledgerPaid = 0.0;
        bool confirming = false;
        const int64_t now = NowQpc();
        {
            FeatureLockGuard lock;
            if (EnsureLedgerLoadedLocked()) {
                hasLedger = g_ledger.TryGetPaidPrice(selectedId, ledgerPaid);
            }
            if (g_sellConfirm.active) {
                if (g_sellConfirm.itemId != selectedId ||
                    g_sellConfirm.subtab != subtab ||
                    QpcElapsedSec(g_sellConfirm.armedQpc, now) > 5.0) {
                    g_sellConfirm = SellConfirmState{};
                } else {
                    confirming = true;
                }
            }
        }

        std::string unlistedToml;
        const bool hasUnlistedToml = TryGetCachedUnlistedItemToml(effCfg, selectedId, unlistedToml);
        const double unscaledBase = ComputeUnscaledBasePrice(
            effCfg, selectedId, itemCat, hasUnlistedToml ? &unlistedToml : nullptr
        );
        const dtme::ledger::SellRefundCalc calc = dtme::ledger::ComputeSellRefund(
            hasLedger,
            ledgerPaid,
            static_cast<double>(entry->price),
            unscaledBase,
            effCfg.settings.sell_refund_percent,
            isMp
        );
        if (!calc.allowed) {
            return;
        }

        const size_t deployed = CountDeployedUnits(game, selectedId);
        const bool disabled = (deployed > 0);
        if (disabled && confirming) {
            FeatureLockGuard lock;
            g_sellConfirm = SellConfirmState{};
            confirming = false;
        }

        const std::string refundStr = FormatCreditsInt(calc.refund_amount);
        std::string label;
        if (confirming) {
            label = useRu
                ? ("\xD0\xA2\xD0\xBE\xD1\x87\xD0\xBD\xD0\xBE \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD1\x82\xD1\x8C? (+" + refundStr + " \xD0\xBA\xD1\x80)##dtme_sell_btn")
                : ("Confirm Sell? (+" + refundStr + " cr)##dtme_sell_btn");
        } else {
            label = useRu
                ? ("\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD1\x82\xD1\x8C (+" + refundStr + " \xD0\xBA\xD1\x80)##dtme_sell_btn")
                : ("Sell (+" + refundStr + " cr)##dtme_sell_btn");
        }

        const PodVec2 textSz = g_imguiCalcTextSize(label.c_str(), nullptr, true, -1.0f);
        const float fontH = (std::isfinite(textSz.y) && textSz.y >= 8.0f && textSz.y <= 64.0f) ? textSz.y : 15.0f;
        const float padX = (std::max)(26.0f, fontH * 1.45f);
        const float gapX = (std::max)(10.0f, fontH * 0.50f);
        const float btnW = (std::max)((std::max)(126.0f, fontH * 7.5f), textSz.x + padX);
        const float btnX = (std::max)(16.0f, buyMin.x - btnW - gapX);
        const PodVec2 btnPos{ btnX, buyMin.y };
        const PodVec2 btnSize{ btnW, buyH };

        const uint32_t colNormal  = confirming ? PackImCol32(215, 74, 24, 245) : PackImCol32(158, 42, 42, 235);
        const uint32_t colHovered = confirming ? PackImCol32(238, 94, 34, 255) : PackImCol32(188, 54, 54, 245);
        const uint32_t colActive  = confirming ? PackImCol32(184, 56, 16, 255) : PackImCol32(126, 30, 30, 255);

        g_imguiSetCursorScrPos(&btnPos);
        g_imguiPushStyleColorU32(kImGuiColButton, colNormal);
        g_imguiPushStyleColorU32(kImGuiColButtonHovered, colHovered);
        g_imguiPushStyleColorU32(kImGuiColButtonActive, colActive);
        if (disabled) {
            g_imguiBeginDisabled(true);
        }
        const bool clicked = g_imguiButton(label.c_str(), &btnSize);
        if (disabled) {
            g_origImguiEndDisabled();
        }
        g_imguiPopStyleColor(3);

        if (g_imguiIsItemHovered(kImGuiHoveredAllowDisabled)) {
            char tip[512]{};
            const double effectivePct = (std::min)(95.0, (std::max)(0.0, effCfg.settings.sell_refund_percent));
            const std::string basisStr = FormatCreditsInt(calc.basis_price);
            if (disabled) {
                if (useRu) {
                    _snprintf_s(
                        tip, sizeof(tip), _TRUNCATE,
                        "\xD0\x9D\xD0\xB5\xD0\xBB\xD1\x8C\xD0\xB7\xD1\x8F \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD1\x82\xD1\x8C: \xD0\xBD\xD0\xB0 \xD0\xBF\xD0\xBB\xD0\xBE\xD1\x89\xD0\xB0\xD0\xB4\xD0\xBA\xD0\xB5 \xD1\x80\xD0\xB0\xD0\xB7\xD0\xB2\xD1\x91\xD1\x80\xD0\xBD\xD1\x83\xD1\x82\xD0\xBE %zu \xD0\xB5\xD0\xB4.\n"
                        "\xD0\x92\xD0\xB5\xD1\x80\xD0\xBD\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xB2\xD1\x81\xD1\x8E \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD1\x83 \xD0\xB2 \xD0\xB3\xD0\xB0\xD1\x80\xD0\xB0\xD0\xB6 \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB4 \xD0\xBF\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD0\xB6\xD0\xB5\xD0\xB9.\n"
                        "\xD0\x92\xD0\xBE\xD0\xB7\xD0\xB2\xD1\x80\xD0\xB0\xD1\x82: +%s \xD0\xBA\xD1\x80 (%.0f%% \xD0\xBE\xD1\x82 %s \xD0\xBA\xD1\x80).",
                        deployed,
                        refundStr.c_str(),
                        effectivePct,
                        basisStr.c_str()
                    );
                } else {
                    _snprintf_s(
                        tip, sizeof(tip), _TRUNCATE,
                        "Cannot sell: %zu unit(s) currently deployed on the site.\n"
                        "Send back all deployed units before selling.\n"
                        "Refund: +%s cr (%.0f%% of %s cr basis).",
                        deployed,
                        refundStr.c_str(),
                        effectivePct,
                        basisStr.c_str()
                    );
                }
            } else {
                const char* basisKindEn = calc.used_ledger ? "recorded purchase price" : "capped base price";
                const char* basisKindRu = calc.used_ledger
                    ? "\xD1\x84\xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD1\x87\xD0\xB5\xD1\x81\xD0\xBA\xD0\xBE\xD0\xB9 \xD1\x86\xD0\xB5\xD0\xBD\xD1\x8B \xD0\xBF\xD0\xBE\xD0\xBA\xD1\x83\xD0\xBF\xD0\xBA\xD0\xB8"
                    : "\xD0\xB1\xD0\xB0\xD0\xB7\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB9 \xD1\x86\xD0\xB5\xD0\xBD\xD1\x8B";
                if (useRu) {
                    _snprintf_s(
                        tip, sizeof(tip), _TRUNCATE,
                        "\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB4\xD0\xB0\xD1\x82\xD1\x8C %s \xD0\xB7\xD0\xB0 +%s \xD0\xBA\xD1\x80 (%.0f%% \xD0\xBE\xD1\x82 %s: %s \xD0\xBA\xD1\x80).%s",
                        displayName.c_str(),
                        refundStr.c_str(),
                        effectivePct,
                        basisKindRu,
                        basisStr.c_str(),
                        confirming ? "\n\xD0\x9D\xD0\xB0\xD0\xB6\xD0\xBC\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xB5\xD1\x89\xD1\x91 \xD1\x80\xD0\xB0\xD0\xB7 \xD0\xB2 \xD1\x82\xD0\xB5\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5 5 \xD1\x81\xD0\xB5\xD0\xBA. \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xBF\xD0\xBE\xD0\xB4\xD1\x82\xD0\xB2\xD0\xB5\xD1\x80\xD0\xB6\xD0\xB4\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F." : ""
                    );
                } else {
                    _snprintf_s(
                        tip, sizeof(tip), _TRUNCATE,
                        "Sell %s for +%s cr (%.0f%% of %s: %s cr).%s",
                        displayName.c_str(),
                        refundStr.c_str(),
                        effectivePct,
                        basisKindEn,
                        basisStr.c_str(),
                        confirming ? "\nClick again within 5s to confirm." : ""
                    );
                }
            }
            g_imguiSetTooltip("%s", tip);
        }

        if (clicked && !disabled) {
            if (!confirming) {
                FeatureLockGuard lock;
                g_sellConfirm.active = true;
                g_sellConfirm.itemId = selectedId;
                g_sellConfirm.subtab = subtab;
                g_sellConfirm.armedQpc = NowQpc();
            } else {
                {
                    FeatureLockGuard lock;
                    g_sellConfirm = SellConfirmState{};
                }
                ExecuteConfirmedSell(game, selectedId, displayName, itemCat, effCfg, useRu);
            }
        }
        return;
    }

    // Selected item is no longer owned -> never keep a stale Sell confirmation armed
    ClearSellConfirmIfActive();

    // ------------------------------------------------------------------------
    // Case B: UNOWNED mod VEHICLE/TRAILER (subtab == 1, NEVER attachments!) -> Test Drive
    // ------------------------------------------------------------------------
    if (subtab != 1 || itemCat == 1 || itemCat == 3) {
        return;
    }
    const bool coopClientUnsupportedHost = (isMp && !isHost && !HostSupportsTestDriveClient());
    if (!effCfg.settings.allow_test_drive && !coopClientUnsupportedHost) {
        return;
    }

    const int durSec = (std::max)(30, (std::min)(600, effCfg.settings.test_drive_duration_sec));
    const double fee = dtme::ledger::ComputeTestDriveFee(
        static_cast<double>(entry->price),
        effCfg.settings.test_drive_fee_percent
    );
    const double credits = GetCreditsValue(game);

    bool hasActiveOrPendingTd = false;
    {
        FeatureLockGuard lock;
        hasActiveOrPendingTd = g_localTestDrive.active || g_pendingTestDrive.active;
    }

    bool disabled = false;
    std::string disableReason;
    if (coopClientUnsupportedHost) {
        disabled = true;
        disableReason = useRu
            ? "\xD0\x94\xD0\xBB\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0 \xD0\xB2 \xD0\xBA\xD0\xBE\xD0\xBE\xD0\xBF\xD0\xB5 \xD1\x83 \xD1\x85\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0 \xD0\xBD\xD1\x83\xD0\xB6\xD0\xB5\xD0\xBD Mod Economy v1.1.0+."
            : "Host needs Mod Economy v1.1.0+ for Test Drive.";
    } else if (hasActiveOrPendingTd) {
        disabled = true;
        disableReason = useRu
            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD1\x83\xD0\xB6\xD0\xB5 \xD0\xB0\xD0\xBA\xD1\x82\xD0\xB8\xD0\xB2\xD0\xB5\xD0\xBD. \xD0\xA1\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB0\xD0\xBB\xD0\xB0 \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD0\xB8\xD1\x82\xD0\xB5 \xD1\x82\xD0\xB5\xD0\xBA\xD1\x83\xD1\x89\xD0\xB8\xD0\xB9."
            : "A Test Drive is already active or pending. End it first.";
    } else if (isMp && !isHost && !IsCoopSessionReady(game)) {
        disabled = true;
        disableReason = useRu
            ? "\xD0\xA1\xD0\xB5\xD1\x82\xD0\xB5\xD0\xB2\xD0\xB0\xD1\x8F \xD1\x81\xD0\xB5\xD1\x81\xD1\x81\xD0\xB8\xD1\x8F \xD0\xBD\xD0\xB5 \xD0\xB3\xD0\xBE\xD1\x82\xD0\xBE\xD0\xB2\xD0\xB0 \xD0\xB8\xD0\xBB\xD0\xB8 \xD1\x85\xD0\xBE\xD1\x81\xD1\x82 \xD0\xBE\xD1\x82\xD0\xBA\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB8\xD0\xBB\xD1\x81\xD1\x8F."
            : "Co-op session is not ready or host is gone.";
    } else if (HasAnyBringPending(game)) {
        disabled = true;
        disableReason = useRu
            ? "\xD0\x94\xD0\xBE\xD0\xB6\xD0\xB4\xD0\xB8\xD1\x82\xD0\xB5\xD1\x81\xD1\x8C \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F \xD1\x82\xD0\xB5\xD0\xBA\xD1\x83\xD1\x89\xD0\xB5\xD0\xB9 \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD0\xBA\xD0\xB8/\xD0\xB2\xD0\xBE\xD0\xB7\xD0\xB2\xD1\x80\xD0\xB0\xD1\x82\xD0\xB0."
            : "Wait for the current delivery/send-back request to finish.";
    } else if (fee > 0.0 && credits < fee) {
        disabled = true;
        const std::string feeStr = FormatCreditsInt(fee);
        disableReason = useRu
            ? ("\xD0\x9D\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD1\x82\xD0\xBE\xD1\x87\xD0\xBD\xD0\xBE \xD0\xBA\xD1\x80\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xBE\xD0\xB2 (\xD0\xBD\xD1\x83\xD0\xB6\xD0\xBD\xD0\xBE " + feeStr + " \xD0\xBA\xD1\x80).")
            : ("Not enough credits (need " + feeStr + " cr).");
    }

    const std::string durStr = FormatDurationShort(durSec, useRu);
    const std::string feeStr = FormatCreditsInt(fee);
    std::string label;
    if (fee > 0.0) {
        label = useRu
            ? ("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 " + durStr + " (" + feeStr + " \xD0\xBA\xD1\x80)##dtme_td_btn")
            : ("Test Drive " + durStr + " (" + feeStr + " cr)##dtme_td_btn");
    } else {
        label = useRu
            ? ("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 " + durStr + " (\xD0\x91\xD0\xB5\xD1\x81\xD0\xBF\xD0\xBB.)##dtme_td_btn")
            : ("Test Drive " + durStr + " (Free)##dtme_td_btn");
    }

    const PodVec2 textSz = g_imguiCalcTextSize(label.c_str(), nullptr, true, -1.0f);
    const float fontH = (std::isfinite(textSz.y) && textSz.y >= 8.0f && textSz.y <= 64.0f) ? textSz.y : 15.0f;
    const float padX = (std::max)(26.0f, fontH * 1.45f);
    const float gapX = (std::max)(10.0f, fontH * 0.50f);
    const float btnW = (std::max)((std::max)(148.0f, fontH * 8.5f), textSz.x + padX);
    const float btnX = (std::max)(16.0f, buyMin.x - btnW - gapX);
    const PodVec2 btnPos{ btnX, buyMin.y };
    const PodVec2 btnSize{ btnW, buyH };

    g_imguiSetCursorScrPos(&btnPos);
    g_imguiPushStyleColorU32(kImGuiColButton,        PackImCol32(32, 118, 154, 235));
    g_imguiPushStyleColorU32(kImGuiColButtonHovered, PackImCol32(44, 148, 190, 245));
    g_imguiPushStyleColorU32(kImGuiColButtonActive,  PackImCol32(24, 92, 122, 255));
    if (disabled) {
        g_imguiBeginDisabled(true);
    }
    const bool clicked = g_imguiButton(label.c_str(), &btnSize);
    if (disabled) {
        g_origImguiEndDisabled();
    }
    g_imguiPopStyleColor(3);

    if (g_imguiIsItemHovered(kImGuiHoveredAllowDisabled)) {
        if (disabled) {
            g_imguiSetTooltip("%s", disableReason.c_str());
        } else {
            char tip[512]{};
            const double feePct = (std::min)(50.0, (std::max)(0.0, effCfg.settings.test_drive_fee_percent));
            if (useRu) {
                _snprintf_s(
                    tip, sizeof(tip), _TRUNCATE,
                    "\xD0\x90\xD1\x80\xD0\xB5\xD0\xBD\xD0\xB4\xD0\xBE\xD0\xB2\xD0\xB0\xD1\x82\xD1\x8C %s \xD0\xBD\xD0\xB0 %s (%.1f%% = %s \xD0\xBA\xD1\x80).%s\n"
                    "\xD0\xA2\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD0\xB0 \xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE\xD0\xBC\xD0\xB0\xD1\x82\xD0\xB8\xD1\x87\xD0\xB5\xD1\x81\xD0\xBA\xD0\xB8 \xD0\xB2\xD0\xB5\xD1\x80\xD0\xBD\xD1\x91\xD1\x82\xD1\x81\xD1\x8F \xD0\xBF\xD0\xBE \xD1\x82\xD0\xB0\xD0\xB9\xD0\xBC\xD0\xB5\xD1\x80\xD1\x83 \xD0\xB8 \xD0\xBD\xD0\xB5 \xD1\x81\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD1\x8F\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F \xD0\xB2 \xD1\x81\xD0\xB5\xD0\xB9\xD0\xB2.",
                    displayName.c_str(),
                    durStr.c_str(),
                    feePct,
                    feeStr.c_str(),
                    effCfg.settings.test_drive_credit_on_buy
                        ? "\n\xD0\x9F\xD1\x80\xD0\xB8 \xD0\xBF\xD0\xBE\xD0\xBA\xD1\x83\xD0\xBF\xD0\xBA\xD0\xB5 \xD0\xB2\xD0\xBE \xD0\xB2\xD1\x80\xD0\xB5\xD0\xBC\xD1\x8F \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0 \xD0\xBA\xD0\xBE\xD0\xBC\xD0\xB8\xD1\x81\xD1\x81\xD0\xB8\xD1\x8F \xD0\xB7\xD0\xB0\xD1\x81\xD1\x87\xD0\xB8\xD1\x82\xD1\x8B\xD0\xB2\xD0\xB0\xD0\xB5\xD1\x82\xD1\x81\xD1\x8F \xD0\xB2 \xD1\x81\xD1\x87\xD1\x91\xD1\x82 \xD1\x86\xD0\xB5\xD0\xBD\xD1\x8B."
                        : ""
                );
            } else {
                _snprintf_s(
                    tip, sizeof(tip), _TRUNCATE,
                    "Rent %s for %s (%.1f%% fee = %s cr).%s\n"
                    "Auto-returns when the timer ends and is never saved to map saves.",
                    displayName.c_str(),
                    durStr.c_str(),
                    feePct,
                    feeStr.c_str(),
                    effCfg.settings.test_drive_credit_on_buy
                        ? "\nFee is credited toward purchase if you buy during the Test Drive."
                        : ""
                );
            }
            const dtme::ui::SiteContainersInfo cInfo = QuerySiteContainersInfo(game, selectedId, true, useRu);
            if (!cInfo.selected_can_bring_err.empty()) {
                const size_t curLen = std::strlen(tip);
                _snprintf_s(
                    tip + curLen,
                    sizeof(tip) - curLen,
                    _TRUNCATE,
                    "\n%s %s",
                    useRu ? "[!]" : "[!]",
                    cInfo.selected_can_bring_err.c_str()
                );
            } else if (cInfo.valid && cInfo.active_containers >= cInfo.max_containers - 2) {
                const size_t curLen = std::strlen(tip);
                _snprintf_s(
                    tip + curLen,
                    sizeof(tip) - curLen,
                    _TRUNCATE,
                    useRu ? "\n\xD0\x9A\xD0\xBE\xD0\xBD\xD1\x82\xD0\xB5\xD0\xB9\xD0\xBD\xD0\xB5\xD1\x80\xD1\x8B \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5: %d / %d"
                          : "\nSite containers: %d / %d",
                    cInfo.active_containers,
                    cInfo.max_containers
                );
            }
            g_imguiSetTooltip("%s", tip);
        }
    }

    if (clicked && !disabled) {
        StartTestDrive(game, selectedId, displayName, fee, durSec, useRu);
    }
}

// ============================================================================
// Detour Hooks (13 feature hooks)
// ============================================================================

bool __fastcall Hook_buy_exec(void* game, const LibstdcxxString* itemId) {
    std::string idStr;
    if (itemId && itemId->_M_p && itemId->_M_len > 0 && itemId->_M_len <= 256) {
        idStr.assign(itemId->_M_p, itemId->_M_len);
    }

    const bool isMp = game && (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const bool isHost = game && (ReadU8(game, kGameIsHostOff) != 0);
    const bool isEditorOrTake = !game || (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0);

    Config effCfg{};
    bool hasEffCfg = false;
    if (g_cb.get_effective_config) {
        effCfg = g_cb.get_effective_config();
        hasEffCfg = true;
    }
    const bool useRu = hasEffCfg && ShouldUseRussian(effCfg.settings);
    const bool creditEnabled = hasEffCfg && effCfg.settings.enabled && effCfg.settings.test_drive_credit_on_buy;

    double tdFeeEligible = 0.0;
    if (!isEditorOrTake && creditEnabled && !idStr.empty() && IsStrictlyModItem(idStr)) {
        FeatureLockGuard lock;
        const bool alreadyPendingThisBuy = (g_pendingCoopBuy.active && g_pendingCoopBuy.itemId == idStr);
        if (!alreadyPendingThisBuy && g_localTestDrive.active &&
            g_localTestDrive.classId == idStr && g_localTestDrive.feePaid > 0.0) {
            tdFeeEligible = g_localTestDrive.feePaid;
        }
    }

    const double creditsBefore = game ? GetCreditsValue(game) : 0.0;
    double* creditsPtr = game ? GetCreditsPtr(game) : nullptr;

    // SP / Host: if player has enough credits WITH the active Test Drive deposit credit
    // (creditsBefore < shopPrice <= creditsBefore + tdFeeEligible), temporarily advance the
    // deposit so native buy_exec passes its balance check, with guaranteed rollback on failure.
    double preAdvance = 0.0;
    if ((!isMp || isHost) && tdFeeEligible > 0.0 && creditsPtr && g_findShopEntry && !IsClassOwnedInSet(game, idStr)) {
        LibstdcxxStringView sv{ idStr.size(), idStr.data() };
        const ShopEntry* entry = g_findShopEntry(&sv);
        if (entry && std::isfinite(entry->price) && entry->price > 0.0f) {
            const double shopPrice = static_cast<double>(entry->price);
            if (creditsBefore < shopPrice && (creditsBefore + tdFeeEligible) >= shopPrice) {
                preAdvance = (std::min)(tdFeeEligible, shopPrice);
                *creditsPtr += preAdvance;
            }
        }
    }

    const bool ok = g_origBuyExec(game, itemId);
    if (!ok || !game || idStr.empty()) {
        if (preAdvance > 0.0 && creditsPtr) {
            *creditsPtr = (std::max)(0.0, *creditsPtr - preAdvance);
        }
        return ok;
    }

    if (isEditorOrTake || !IsStrictlyModItem(idStr)) {
        if (preAdvance > 0.0 && creditsPtr) {
            *creditsPtr = (std::max)(0.0, *creditsPtr - preAdvance);
        }
        return ok;
    }

    uint8_t itemCat = 0;
    std::string displayName = idStr;
    LookupModStationItem(idStr, itemCat, displayName);

    const double creditsAfter = GetCreditsValue(game);
    const double paid = (creditsBefore + preAdvance) - creditsAfter;
    if (std::isfinite(paid) && paid > 0.0) {
        double appliedCredit = 0.0;
        if (preAdvance > 0.0) {
            appliedCredit = (std::min)(preAdvance, paid);
            if (preAdvance > paid && creditsPtr) {
                *creditsPtr = (std::max)(0.0, *creditsPtr - (preAdvance - paid));
            }
        } else if (tdFeeEligible > 0.0 && creditsPtr) {
            appliedCredit = (std::min)(tdFeeEligible, paid);
            *creditsPtr += appliedCredit;
        }

        // Net spent by player = tdFee (already paid) + (paid - appliedCredit) == paid (0% arbitrage).
        {
            FeatureLockGuard lock;
            if (EnsureLedgerLoadedLocked()) {
                g_ledger.RecordPurchase(idStr, paid);
                if (!g_ledger.Save()) {
                    dtme::log::Warn("Buy ledger save failed for '%s'", idStr.c_str());
                }
            }
            if (EnsureProfileStoreLoadedLocked() && g_profileStore.Prefs().goal_item_id == idStr) {
                g_profileStore.SetGoalItem(std::string());
            }
            if (appliedCredit > 0.0 && g_localTestDrive.active && g_localTestDrive.classId == idStr) {
                g_localTestDrive.feePaid = 0.0;
            }
        }
        SaveOwnedNow(game);
        const double finalBal = GetCreditsValue(game);
        if (appliedCredit > 0.0) {
            RecordHistoryEvent(
                game,
                dtme::profile::HistoryKind::BuyWithTdCredit,
                idStr,
                displayName,
                -(paid - appliedCredit),
                appliedCredit,
                finalBal
            );
            const std::string title = useRu
                ? ("\xD0\x9A\xD1\x83\xD0\xBF\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xBE: " + displayName)
                : ("Purchased: " + displayName);
            const std::string sub = useRu
                ? ("\xD0\xB7\xD0\xB0\xD1\x87\xD1\x82\xD1\x91\xD0\xBD \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 (+" + FormatCreditsInt(appliedCredit) + " \xD0\xBA\xD1\x80)")
                : ("Test Drive deposit credited (+" + FormatCreditsInt(appliedCredit) + " cr)");
            ShowGameToast(game, title, sub);
        } else {
            RecordHistoryEvent(game, dtme::profile::HistoryKind::Buy, idStr, displayName, -paid, 0.0, finalBal);
        }

        PromoteActiveTestDriveOnPurchase(game, idStr);
        dtme::log::Info(
            "Recorded mod purchase in ledger: '%s' paid=%.2f cr (td_credit=%.2f cr)",
            idStr.c_str(),
            paid,
            appliedCredit
        );
        return ok;
    }

    if (preAdvance > 0.0 && creditsPtr) {
        *creditsPtr = (std::max)(0.0, *creditsPtr - preAdvance);
    }

    // Co-op client async purchase: buy_exec queues bring (-2) and pays on delivery.
    if (isMp && !isHost) {
        const void* bp = ReadPtr(game, kGameBringPendingOff);
        if (bp) {
            const float pendingPrice = ReadF32(bp, kBringPendingBuyPriceOff);
            if (std::isfinite(pendingPrice) && pendingPrice > 0.0f) {
                FeatureLockGuard lock;
                g_pendingCoopBuy.active = true;
                g_pendingCoopBuy.itemId = idStr;
                g_pendingCoopBuy.displayName = displayName;
                g_pendingCoopBuy.expectedPrice = static_cast<double>(pendingPrice);
                g_pendingCoopBuy.creditsBefore = creditsBefore;
                g_pendingCoopBuy.tdCreditEligible = tdFeeEligible;
                g_pendingCoopBuy.startQpc = NowQpc();
                dtme::log::Debug(
                    "Tracking pending co-op client purchase: '%s' expected=%.2f cr (td_credit=%.2f)",
                    idStr.c_str(),
                    static_cast<double>(pendingPrice),
                    tdFeeEligible
                );
            }
        }
    }
    return ok;
}

void RenderEconomyPanelOverlay(void* game, void* boardState) {
    if (!game || !boardState || !g_cb.get_effective_config || !g_stationItems || !g_findShopEntry || !g_gameOwnedClasses) {
        return;
    }
    if (ReadU8(game, kGameIsEditorOff) != 0 || ReadU8(game, kGameIsPlayingTakeOff) != 0) {
        return;
    }
    const auto* ownedState = static_cast<const uint8_t*>(ReadPtr(game, kGameOwnedStateOff));
    if (!ownedState || ownedState[kOwnedUseAltOff] != 0) {
        return;
    }

    ModShopWidgetGuard widgetGuard;

    dtme::ui::EconomyPanelContext ctx{};
    ctx.imgui.begin                = g_imguiBegin;
    ctx.imgui.end                  = g_imguiEnd;
    ctx.imgui.button               = reinterpret_cast<bool(__fastcall*)(const char*, const dtme::ui::Vec2*)>(g_imguiButton);
    ctx.imgui.same_line            = g_imguiSameLine;
    ctx.imgui.begin_disabled       = g_imguiBeginDisabled;
    ctx.imgui.end_disabled         = g_origImguiEndDisabled;
    ctx.imgui.text_colored         = reinterpret_cast<void(__cdecl*)(const dtme::ui::Vec4*, const char*, ...)>(g_imguiTextColored);
    ctx.imgui.push_style_color_u32 = g_imguiPushStyleColorU32;
    ctx.imgui.pop_style_color      = g_imguiPopStyleColor;
    ctx.imgui.is_item_hovered      = g_imguiIsItemHovered;
    ctx.imgui.set_tooltip          = g_imguiSetTooltip;
    ctx.imgui.set_next_window_pos  = reinterpret_cast<void(__fastcall*)(const dtme::ui::Vec2*, int, const dtme::ui::Vec2*)>(g_imguiSetNextWindowPos);
    ctx.imgui.set_next_window_size = reinterpret_cast<void(__fastcall*)(const dtme::ui::Vec2*, int)>(g_imguiSetNextWinSize);
    ctx.imgui.set_next_item_width  = g_imguiSetNextItemWidth;
    ctx.imgui.begin_child          = reinterpret_cast<bool(__fastcall*)(const char*, const dtme::ui::Vec2*, int, int)>(g_imguiBeginChild);
    ctx.imgui.end_child            = g_imguiEndChild;
    ctx.imgui.get_io               = g_imguiGetIO;
    ctx.imgui.calc_text_size       = reinterpret_cast<dtme::ui::Vec2(__fastcall*)(const char*, const char*, bool, float)>(g_imguiCalcTextSize);

    ctx.effective_cfg = g_cb.get_effective_config();
    if (g_cb.get_runtime_status) {
        ctx.status = g_cb.get_runtime_status();
    }
    ctx.use_ru = ShouldUseRussian(ctx.effective_cfg.settings);

    const bool panelOpen = dtme::ui::IsEconomyPanelOpen();
    if (!panelOpen) {
        ctx.full_data_populated = false;
        ctx.containers = QuerySiteContainersInfo(game, {}, false, ctx.use_ru);
        dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
        return;
    }

    ctx.full_data_populated = true;
    ctx.base_cfg      = g_cb.get_base_config ? g_cb.get_base_config() : ctx.effective_cfg;
    ctx.local_cfg     = g_cb.get_local_config ? g_cb.get_local_config() : ctx.effective_cfg;
    if (g_cb.get_local_item_overrides) {
        ctx.local_overrides = g_cb.get_local_item_overrides();
    }

    ctx.is_mp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    ctx.is_host = (ReadU8(game, kGameIsHostOff) != 0);
    ctx.is_host_sync_active = g_cb.is_host_sync_active && g_cb.is_host_sync_active();
    ctx.can_select_shop_item = (g_stdStringAssign != nullptr);
    ctx.credits = GetCreditsValue(game);

    const auto* selStr = reinterpret_cast<const LibstdcxxString*>(
        static_cast<const uint8_t*>(boardState) + kBoardSelectedItemOff
    );
    if (selStr->_M_p && selStr->_M_len > 0 && selStr->_M_len <= 256) {
        ctx.selected_item_id.assign(selStr->_M_p, selStr->_M_len);
        ctx.selected_is_mod = LookupModStationItem(ctx.selected_item_id, ctx.selected_item_cat, ctx.selected_item_name);
    }

    ctx.containers = QuerySiteContainersInfo(
        game,
        ctx.selected_item_id,
        ctx.selected_is_mod && ctx.selected_item_cat != 1 && ctx.selected_item_cat != 3,
        ctx.use_ru
    );

    // Lazily scan installed mod-pack metadata & specs once per mod_gen
    std::unordered_map<std::string, ModItemCatalogMeta> metaSnap;
    bool needMetaScan = false;
    {
        FeatureLockGuard lock;
        if (!g_catalogMetaLoaded || g_catalogMetaModGen != ctx.status.mod_gen) {
            needMetaScan = true;
        } else {
            metaSnap = g_catalogMetaCache;
        }
    }
    if (needMetaScan) {
        metaSnap = ScanInstalledModCatalogMeta();
        FeatureLockGuard lock;
        g_catalogMetaCache = metaSnap;
        g_catalogMetaModGen = ctx.status.mod_gen;
        g_catalogMetaLoaded = true;
    }

    dtme::profile::ProfilePrefs prefsSnap{};
    std::map<std::string, double> ledgerSnap;
    {
        FeatureLockGuard lock;
        EnsureLedgerLoadedLocked();
        if (EnsureProfileStoreLoadedLocked()) {
            ctx.prefs_available = g_profileStore.PrefsAvailable();
            ctx.history_available = g_profileStore.HistoryAvailable();
            if (ctx.history_available) ctx.history = g_profileStore.History();
            if (ctx.prefs_available) prefsSnap = g_profileStore.Prefs();
        }
        ctx.ledger_loaded = g_ledger.IsLoaded();
        ctx.ledger_tampered = g_ledger.WasTampered();
        ctx.ledger_entry_count = g_ledger.EntryCount();
        ledgerSnap = g_ledger.Entries();
    }
    ctx.plan = std::move(prefsSnap.plan);
    ctx.show_goal_in_hud = prefsSnap.show_goal_in_hud;
    ctx.goal_item_id = prefsSnap.goal_item_id;

    // Index auto-priced unscaled bases for accurate catalog/preview breakdown
    std::unordered_map<std::string, double> autoBaseById;
    autoBaseById.reserve(ctx.status.auto_priced_items.size());
    for (const AutoPricedItemInfo& ap : ctx.status.auto_priced_items) {
        if (ap.unscaled_base > 0.0) {
            autoBaseById[ap.id] = ap.unscaled_base;
        }
    }

    // Build catalog & portfolio stats from live station_items()
    void* ownedSet = g_gameOwnedClasses(game);
    StationItemSpan span{};
    g_stationItems(&span);
    if (span.data && span.count > 0 && span.count <= 4096) {
        ctx.catalog.reserve(span.count);
        for (size_t i = 0; i < span.count; ++i) {
            const StationItem& si = span.data[i];
            if (!si.id || si.id[0] == '\0' || si.cat == 3) {
                continue;
            }
            const std::string id(si.id);
            if (!IsStrictlyModItem(id)) {
                continue;
            }

            dtme::ui::CatalogRow row{};
            row.id = id;
            row.display_name = (si.display_name && si.display_name[0] != '\0') ? si.display_name : id;
            row.cat = si.cat;
            row.is_owned = (FindNodeInOwnedSet(ownedSet, id) != nullptr);
            row.is_favorite = (prefsSnap.favorites.find(id) != prefsSnap.favorites.end());
            row.is_goal = (!prefsSnap.goal_item_id.empty() && prefsSnap.goal_item_id == id);

            LibstdcxxStringView sv{ id.size(), id.data() };
            const ShopEntry* entry = g_findShopEntry(&sv);
            // Deliberately free items have no shop entry. A malformed entry is
            // different: keep it out of the catalog and flag its plan row as unavailable.
            if (!dtme::ui::SetCatalogPrice(row, entry ? static_cast<double>(entry->price) : 0.0)) continue;

            auto ruleIt = ctx.effective_cfg.items.find(id);
            row.is_auto_priced = (ruleIt == ctx.effective_cfg.items.end() || (!ruleIt->second.has_price && !ruleIt->second.free));
            auto apIt = autoBaseById.find(id);
            if (row.is_auto_priced && apIt != autoBaseById.end()) {
                row.unscaled_base = apIt->second;
            } else {
                row.unscaled_base = ComputeUnscaledBasePrice(ctx.effective_cfg, id, si.cat, nullptr);
            }

            if (ctx.effective_cfg.settings.enabled && !row.is_owned && !row.is_free && row.cat != 1 && ctx.effective_cfg.settings.allow_test_drive) {
                row.td_fee = dtme::ledger::ComputeTestDriveFee(row.shop_price, ctx.effective_cfg.settings.test_drive_fee_percent);
            }

            auto ledIt = ledgerSnap.find(id);
            const bool hasLed = (ledIt != ledgerSnap.end());
            const double ledPaid = hasLed ? ledIt->second : 0.0;
            if (row.is_owned && !row.is_free && ctx.effective_cfg.settings.enabled && ctx.effective_cfg.settings.allow_sell_mod_items) {
                const dtme::ledger::SellRefundCalc calc = dtme::ledger::ComputeSellRefund(
                    hasLed, ledPaid, row.shop_price, row.unscaled_base, ctx.effective_cfg.settings.sell_refund_percent, ctx.is_mp
                );
                if (calc.allowed) {
                    row.sell_refund = calc.refund_amount;
                }
            }

            if (row.is_owned) {
                if (row.cat == 1) {
                    ++ctx.owned_mod_attachments;
                } else {
                    ++ctx.owned_mod_vehicles;
                }
                if (hasLed) {
                    ctx.portfolio_paid_total += ledPaid;
                } else if (!row.is_free) {
                    ctx.portfolio_paid_total += row.shop_price;
                }
                ctx.portfolio_refund_total += row.sell_refund;
            }

            auto mIt = metaSnap.find(id);
            if (mIt != metaSnap.end()) {
                row.mod_id = mIt->second.mod_id;
                row.mod_name = mIt->second.mod_name;
                row.mass_kg = mIt->second.mass_kg;
                row.power_kw = mIt->second.power_kw;
                row.ram_count = mIt->second.ram_count;
                row.has_container = mIt->second.has_container;
                row.specs_loaded = mIt->second.specs_loaded;
            }

            ctx.catalog.push_back(std::move(row));
        }
    }

    struct PanelActionTarget {
        void* game = nullptr;
        void* boardState = nullptr;
        bool useRu = false;
    } target{ game, boardState, ctx.use_ru };
    ctx.user = &target;

    ctx.count_deployed = [](void* u, const std::string& itemId) {
        return CountDeployedUnits(static_cast<PanelActionTarget*>(u)->game, itemId);
    };
    ctx.on_select_shop_item = [](void* u, const std::string& itemId, uint8_t cat) {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!t || !t->boardState || !g_stdStringAssign || !IsValidItemId(itemId)) {
            return;
        }
        auto* b = static_cast<uint8_t*>(t->boardState);
        b[kBoardInShopTabOff] = 1;
        b[kBoardShopSubtabOff] = (cat == 1) ? 0 : 1;
        std::string copy = itemId;
        LibstdcxxString facade = MakeReadOnlyLibstdcxxFacade(copy);
        auto* dstStr = reinterpret_cast<LibstdcxxString*>(b + kBoardSelectedItemOff);
        g_stdStringAssign(dstStr, &facade);
        ClearSellConfirmIfActive();
    };
    ctx.on_toggle_favorite = [](void*, const std::string& itemId) {
        FeatureLockGuard lock;
        return EnsureProfileStoreLoadedLocked() && g_profileStore.ToggleFavorite(itemId);
    };
    ctx.on_set_goal = [](void*, const std::string& itemId) {
        FeatureLockGuard lock;
        if (!EnsureProfileStoreLoadedLocked() || !g_profileStore.SetGoalItem(itemId)) return false;
        g_goalReachedToastId.clear();
        return true;
    };
    ctx.on_set_show_goal_in_hud = [](void*, bool show) {
        FeatureLockGuard lock;
        return EnsureProfileStoreLoadedLocked() && g_profileStore.SetShowGoalInHud(show);
    };
    ctx.on_set_plan = [](void*, const dtme::profile::PurchasePlan& plan) {
        FeatureLockGuard lock;
        return EnsureProfileStoreLoadedLocked() && g_profileStore.SetPurchasePlan(plan);
    };
    ctx.on_apply_settings = [](void* u, const Settings& s, const std::unordered_map<std::string, ItemPriceRule>& ov, std::string& msg) -> bool {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!g_cb.apply_and_save_local_config) {
            msg = "unavailable";
            return false;
        }
        size_t sentPeers = 0;
        std::string err;
        const bool ok = g_cb.apply_and_save_local_config(s, ov, &sentPeers, &err);
        const bool ru = t && t->useRu;
        if (!ok) {
            msg = (ru ? "\xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0: " : "Error: ") + err;
            return false;
        }
        if (sentPeers > 0) {
            char b[128]{};
            _snprintf_s(b, sizeof(b), _TRUNCATE,
                        ru ? "\xD0\xA1\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xBE \xD0\xB8 \xD0\xBE\xD1\x82\xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xBE %zu \xD0\xB8\xD0\xB3\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0\xD0\xBC!"
                           : "Saved & synced live to %zu modded peer(s)!",
                        sentPeers);
            msg = b;
        } else {
            msg = ru ? "\xD0\x9D\xD0\xB0\xD1\x81\xD1\x82\xD1\x80\xD0\xBE\xD0\xB9\xD0\xBA\xD0\xB8 \xD0\xBF\xD1\x80\xD0\xB8\xD0\xBC\xD0\xB5\xD0\xBD\xD0\xB5\xD0\xBD\xD1\x8B \xD0\xB8 \xD1\x81\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBD\xD1\x8B!" : "Settings applied and saved!";
        }
        return true;
    };
    ctx.on_reload_config = [](void* u, std::string& msg) -> bool {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!g_cb.reload_config_from_disk) return false;
        size_t sentPeers = 0;
        std::string err;
        const bool ok = g_cb.reload_config_from_disk(&sentPeers, &err);
        const bool ru = t && t->useRu;
        msg = ok
            ? (ru ? "\xD0\x9A\xD0\xBE\xD0\xBD\xD1\x84\xD0\xB8\xD0\xB3 \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD1\x87\xD0\xB8\xD1\x82\xD0\xB0\xD0\xBD \xD1\x81 \xD0\xB4\xD0\xB8\xD1\x81\xD0\xBA\xD0\xB0." : "Config reloaded from disk.")
            : (ru ? "\xD0\x9F\xD0\xB5\xD1\x80\xD0\xB5\xD1\x87\xD0\xB8\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE \xD1\x81 \xD0\xBE\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xBE\xD0\xB9 (\xD1\x81\xD0\xBC. \xD0\xB1\xD0\xB0\xD0\xBD\xD0\xBD\xD0\xB5\xD1\x80)." : "Reloaded with parse warning (see banner).");
        return ok;
    };
    ctx.on_restore_backup = [](void* u, bool localFile, std::string& msg) -> bool {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!g_cb.restore_config_backup) return false;
        size_t sentPeers = 0;
        std::string err;
        const bool ok = g_cb.restore_config_backup(localFile, &sentPeers, &err);
        const bool ru = t && t->useRu;
        msg = ok
            ? (ru ? "\xD0\x9A\xD0\xBE\xD0\xBD\xD1\x84\xD0\xB8\xD0\xB3 \xD0\xB2\xD0\xBE\xD1\x81\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD \xD0\xB8\xD0\xB7 .bak!" : "Config restored from .bak!")
            : ((ru ? "\xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD0\xB2\xD0\xBE\xD1\x81\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F: " : "Restore error: ") + err);
        return ok;
    };
    ctx.on_reset_local = [](void* u, std::string& msg) -> bool {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!g_cb.reset_local_config) return false;
        size_t sentPeers = 0;
        std::string err;
        const bool ok = g_cb.reset_local_config(&sentPeers, &err);
        const bool ru = t && t->useRu;
        msg = ok
            ? (ru ? "\xD0\x9B\xD0\xBE\xD0\xBA\xD0\xB0\xD0\xBB\xD1\x8C\xD0\xBD\xD1\x8B\xD0\xB5 \xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2\xD0\xBA\xD0\xB8 \xD1\x81\xD0\xB1\xD1\x80\xD0\xBE\xD1\x88\xD0\xB5\xD0\xBD\xD1\x8B \xD0\xBA \xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xB4\xD0\xB0\xD1\x80\xD1\x82\xD1\x83." : "Local overrides reset to defaults.")
            : ((ru ? "\xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD1\x81\xD0\xB1\xD1\x80\xD0\xBE\xD1\x81\xD0\xB0: " : "Reset error: ") + err);
        return ok;
    };
    ctx.on_export_unlisted = [](void* u, std::string& msg) -> bool {
        auto* t = static_cast<PanelActionTarget*>(u);
        if (!g_cb.export_auto_priced_draft) return false;
        std::string err;
        const bool ok = g_cb.export_auto_priced_draft(&err);
        const bool ru = t && t->useRu;
        msg = ok
            ? (ru ? "\xD0\xAD\xD0\xBA\xD1\x81\xD0\xBF\xD0\xBE\xD1\x80\xD1\x82\xD0\xB8\xD1\x80\xD0\xBE\xD0\xB2\xD0\xB0\xD0\xBD\xD0\xBE \xD0\xB2 mod_shop_prices.unlisted_export.toml" : "Exported to mod_shop_prices.unlisted_export.toml")
            : ((ru ? "\xD0\x9E\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD1\x8D\xD0\xBA\xD1\x81\xD0\xBF\xD0\xBE\xD1\x80\xD1\x82\xD0\xB0: " : "Export error: ") + err);
        return ok;
    };

    dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
}

void __fastcall Hook_station_board_draw(void* ui, void* game, void* boardState, uint8_t flag) {
    if (boardState) {
        const uint8_t inShopTab = ReadU8(boardState, kBoardInShopTabOff);
        const uint8_t subtab = ReadU8(boardState, kBoardShopSubtabOff);
        FeatureLockGuard lock;
        if (g_sellConfirm.active &&
            (inShopTab != 1 || (subtab != 0 && subtab != 1) || g_sellConfirm.subtab != subtab)) {
            g_sellConfirm = SellConfirmState{};
        }
    }

    struct BoardDrawGuard {
        bool prevIn;
        void* prevGame;
        void* prevBoard;
        bool prevSawBuy;
        BoardDrawGuard(void* g, void* b)
            : prevIn(t_inBoardDraw),
              prevGame(t_boardGame),
              prevBoard(t_boardState),
              prevSawBuy(t_sawBuyPushId) {
            t_inBoardDraw = true;
            t_boardGame = g;
            t_boardState = b;
            t_sawBuyPushId = false;
        }
        ~BoardDrawGuard() {
            t_inBoardDraw = prevIn;
            t_boardGame = prevGame;
            t_boardState = prevBoard;
            t_sawBuyPushId = prevSawBuy;
        }
        BoardDrawGuard(const BoardDrawGuard&) = delete;
        BoardDrawGuard& operator=(const BoardDrawGuard&) = delete;
    } guard(game, boardState);

    g_origStationBoardDraw(ui, game, boardState, flag);
    RenderEconomyPanelOverlay(game, boardState);
}

void __fastcall Hook_imgui_push_id_str(const char* strId) {
    if (t_inBoardDraw && !t_inModShopWidgets && strId && std::strcmp(strId, "buy") == 0) {
        t_sawBuyPushId = true;
    }
    g_origImguiPushIdStr(strId);
}

void __fastcall Hook_imgui_end_disabled() {
    g_origImguiEndDisabled();
    if (t_inBoardDraw && !t_inModShopWidgets && t_sawBuyPushId) {
        t_sawBuyPushId = false;
        RenderModShopButtons(t_boardGame, t_boardState);
    }
}

void __fastcall Hook_hud_overlay(void* game, float dt) {
    g_origHudOverlay(game, dt);

    if (!game || !g_imguiGetIO || !g_imguiSetNextWindowPos || !g_imguiBegin || !g_imguiEnd ||
        !g_imguiTextColored || !g_imguiSameLine || !g_imguiButton ||
        !g_imguiPushStyleColorU32 || !g_imguiPopStyleColor) {
        return;
    }

    LocalTestDriveState snap{};
    bool hasTd = false;
    dtme::profile::ProfilePrefs prefsSnap{};
    {
        FeatureLockGuard lock;
        if (g_localTestDrive.active) {
            snap = g_localTestDrive;
            hasTd = true;
        }
        // The closed panel must not copy favorites or the purchase plan every HUD frame.
        if (g_profileStore.PrefsAvailable()) {
            const auto& prefs = g_profileStore.Prefs();
            prefsSnap.show_goal_in_hud = prefs.show_goal_in_hud;
            if (prefs.show_goal_in_hud) prefsSnap.goal_item_id = prefs.goal_item_id;
        }
    }

    const bool hasGoalHud = prefsSnap.show_goal_in_hud && !prefsSnap.goal_item_id.empty();
    if (!hasTd && !hasGoalHud) {
        return;
    }

    const void* io = g_imguiGetIO();
    if (!io) {
        return;
    }
    PodVec2 dispSize{};
    std::memcpy(&dispSize, static_cast<const uint8_t*>(io) + 0x08, sizeof(dispSize));
    if (!std::isfinite(dispSize.x) || !std::isfinite(dispSize.y) || dispSize.x < 100.0f || dispSize.y < 100.0f) {
        return;
    }

    Config effCfg{};
    bool useRu = false;
    if (g_cb.get_effective_config) {
        effCfg = g_cb.get_effective_config();
        useRu = ShouldUseRussian(effCfg.settings);
    }

    float hudFontH = 15.0f;
    if (g_imguiCalcTextSize) {
        const PodVec2 probe = g_imguiCalcTextSize("Ag", nullptr, true, -1.0f);
        if (std::isfinite(probe.y) && probe.y >= 10.0f && probe.y <= 64.0f) {
            hudFontH = probe.y;
        }
    }
    const float hudTopY = (std::max)(14.0f, (std::min)(28.0f, std::round(hudFontH * 0.55f)));
    const float hudRowPitch = std::round(hudFontH * 2.95f + 10.0f);
    const float hudSpMed = (std::max)(8.0f, std::round(hudFontH * 0.50f));
    const float hudSpSmall = (std::max)(6.0f, std::round(hudFontH * 0.40f));

    if (hasTd) {
        const int64_t now = NowQpc();
        const double elapsed = QpcElapsedSec(snap.startQpc, now);
        const double rem = (std::max)(0.0, static_cast<double>(snap.durationSec) - elapsed);
        const int remInt = static_cast<int>(std::ceil(rem));
        const int mm = remInt / 60;
        const int ss = remInt % 60;

        PodVec4 textCol{ 0.45f, 0.90f, 1.0f, 1.0f };
        uint32_t borderCol = PackImCol32(60, 175, 215, 225);
        if (rem <= 10.0) {
            textCol = PodVec4{ 1.0f, 0.30f, 0.25f, 1.0f };
            borderCol = PackImCol32(232, 60, 56, 245);
        } else if (rem <= 30.0) {
            textCol = PodVec4{ 1.0f, 0.78f, 0.22f, 1.0f };
            borderCol = PackImCol32(236, 176, 42, 235);
        }

        // Compute Buy-from-HUD button state (D1)
        double shopPrice = 0.0;
        bool canShowBuy = false;
        bool canAffordBuy = false;
        double netDue = 0.0;
        const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
        const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);
        const bool creditOn = effCfg.settings.enabled && effCfg.settings.test_drive_credit_on_buy && snap.feePaid > 0.0;
        if (g_findShopEntry && !IsClassOwnedInSet(game, snap.classId)) {
            LibstdcxxStringView sv{ snap.classId.size(), snap.classId.data() };
            const ShopEntry* entry = g_findShopEntry(&sv);
            if (entry && std::isfinite(entry->price) && entry->price > 0.0f) {
                shopPrice = static_cast<double>(entry->price);
                const double creditAmt = creditOn ? (std::min)(snap.feePaid, shopPrice) : 0.0;
                netDue = (std::max)(0.0, shopPrice - creditAmt);
                const double curCredits = GetCreditsValue(game);
                canShowBuy = true;
                canAffordBuy = (!isMp || isHost) ? (curCredits + creditAmt >= shopPrice) : (curCredits >= shopPrice);
            }
        }
        bool buyConfirming = snap.buyConfirmArmed && QpcElapsedSec(snap.buyConfirmQpc, now) <= 5.0;
        if (snap.buyConfirmArmed && !buyConfirming) {
            FeatureLockGuard lock;
            if (g_localTestDrive.active) {
                g_localTestDrive.buyConfirmArmed = false;
            }
        }

        ModShopWidgetGuard widgetGuard;
        const PodVec2 winPos{ dispSize.x * 0.5f, hudTopY };
        const PodVec2 pivot{ 0.5f, 0.0f };
        g_imguiSetNextWindowPos(&winPos, kImGuiCondAlways, &pivot);
        g_imguiPushStyleColorU32(kImGuiColWindowBg, PackImCol32(18, 24, 34, 215));
        g_imguiPushStyleColorU32(kImGuiColBorder, borderCol);

        if (g_imguiBegin("##dtme_test_drive_hud", nullptr, kImGuiHudWindowFlags)) {
            char labelBuf[256]{};
            if (useRu) {
                _snprintf_s(
                    labelBuf, sizeof(labelBuf), _TRUNCATE,
                    "\xD0\xA2\xD0\x95\xD0\xA1\xD0\xA2-\xD0\x94\xD0\xA0\xD0\x90\xD0\x99\xD0\x92: %s  [%02d:%02d]",
                    snap.displayName.c_str(),
                    mm,
                    ss
                );
            } else {
                _snprintf_s(
                    labelBuf, sizeof(labelBuf), _TRUNCATE,
                    "TEST DRIVE: %s  [%02d:%02d]",
                    snap.displayName.c_str(),
                    mm,
                    ss
                );
            }
            g_imguiTextColored(&textCol, "%s", labelBuf);

            const PodVec2 autoSize{ 0.0f, 0.0f };
            if (canShowBuy) {
                g_imguiSameLine(0.0f, hudSpMed);
                char buyLbl[128]{};
                if (buyConfirming) {
                    _snprintf_s(
                        buyLbl, sizeof(buyLbl), _TRUNCATE,
                        useRu ? "\xD0\xA2\xD0\xBE\xD1\x87\xD0\xBD\xD0\xBE \xD0\xBA\xD1\x83\xD0\xBF\xD0\xB8\xD1\x82\xD1\x8C? (%s \xD0\xBA\xD1\x80)##dtme_td_buy"
                              : "Confirm Buy? (%s cr)##dtme_td_buy",
                        FormatCreditsInt(netDue).c_str()
                    );
                } else {
                    _snprintf_s(
                        buyLbl, sizeof(buyLbl), _TRUNCATE,
                        useRu ? "\xD0\x9A\xD1\x83\xD0\xBF\xD0\xB8\xD1\x82\xD1\x8C (%s \xD0\xBA\xD1\x80)##dtme_td_buy"
                              : "Buy (%s cr)##dtme_td_buy",
                        FormatCreditsInt(netDue).c_str()
                    );
                }
                g_imguiPushStyleColorU32(kImGuiColButton,        buyConfirming ? PackImCol32(212, 126, 20, 245) : PackImCol32(34, 138, 72, 235));
                g_imguiPushStyleColorU32(kImGuiColButtonHovered, buyConfirming ? PackImCol32(236, 148, 34, 255) : PackImCol32(46, 168, 88, 245));
                g_imguiPushStyleColorU32(kImGuiColButtonActive,  PackImCol32(24, 106, 54, 255));
                const bool dis = !canAffordBuy || snap.buyRequested;
                const bool applyDisable = dis && g_imguiBeginDisabled && g_origImguiEndDisabled;
                if (applyDisable) {
                    g_imguiBeginDisabled(true);
                }
                const bool buyClicked = g_imguiButton(buyLbl, &autoSize);
                if (applyDisable) {
                    g_origImguiEndDisabled();
                }
                g_imguiPopStyleColor(3);

                if (g_imguiIsItemHovered && g_imguiSetTooltip && g_imguiIsItemHovered(kImGuiHoveredAllowDisabled)) {
                    const double creditAmtDisp = creditOn ? (std::min)(snap.feePaid, shopPrice) : 0.0;
                    if (!canAffordBuy) {
                        g_imguiSetTooltip(
                            useRu ? "\xD0\x9D\xD0\xB5\xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD1\x82\xD0\xBE\xD1\x87\xD0\xBD\xD0\xBE \xD0\xBA\xD1\x80\xD0\xB5\xD0\xB4\xD0\xB8\xD1\x82\xD0\xBE\xD0\xB2 (\xD0\xBD\xD1\x83\xD0\xB6\xD0\xBD\xD0\xBE %s \xD0\xBA\xD1\x80)."
                                  : "Not enough credits (need %s cr).",
                            FormatCreditsInt((!isMp || isHost) ? netDue : shopPrice).c_str()
                        );
                    } else if (creditOn) {
                        if (isMp && !isHost) {
                            g_imguiSetTooltip(
                                useRu ? "\xD0\x9A\xD0\xBE\xD0\xBE\xD0\xBF: \xD0\xBF\xD0\xBE\xD0\xBA\xD1\x83\xD0\xBF\xD0\xBA\xD0\xB0 \xD0\xB7\xD0\xB0 %s \xD0\xBA\xD1\x80, \xD0\xB7\xD0\xB0\xD0\xBB\xD0\xBE\xD0\xB3 +%s \xD0\xBA\xD1\x80 \xD0\xB2\xD0\xB5\xD1\x80\xD0\xBD\xD1\x91\xD1\x82\xD1\x81\xD1\x8F \xD1\x81\xD1\x80\xD0\xB0\xD0\xB7\xD1\x83 \xD0\xBF\xD0\xBE\xD1\x81\xD0\xBB\xD0\xB5 \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xB2\xD0\xBA\xD0\xB8 (\xD0\xB8\xD1\x82\xD0\xBE\xD0\xB3\xD0\xBE %s \xD0\xBA\xD1\x80)."
                                      : "Co-op: requires %s cr upfront; +%s cr Test Drive deposit refunds upon delivery (net %s cr).",
                                FormatCreditsInt(shopPrice).c_str(),
                                FormatCreditsInt(creditAmtDisp).c_str(),
                                FormatCreditsInt(netDue).c_str()
                            );
                        } else {
                            g_imguiSetTooltip(
                                useRu ? "\xD0\x92\xD1\x8B\xD0\xBA\xD1\x83\xD0\xBF\xD0\xB8\xD1\x82\xD1\x8C \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD1\x83 \xD1\x81 \xD0\xB7\xD0\xB0\xD1\x87\xD1\x91\xD1\x82\xD0\xBE\xD0\xBC \xD0\xB7\xD0\xB0\xD0\xBB\xD0\xBE\xD0\xB3\xD0\xB0 +%s \xD0\xBA\xD1\x80 (\xD0\xB8\xD1\x82\xD0\xBE\xD0\xB3\xD0\xBE \xD0\xB4\xD0\xBE\xD0\xBF\xD0\xBB\xD0\xB0\xD1\x82\xD0\xB0 %s \xD0\xBA\xD1\x80)."
                                      : "Buy now with Test Drive deposit credit +%s cr (net due %s cr).",
                                FormatCreditsInt(creditAmtDisp).c_str(),
                                FormatCreditsInt(netDue).c_str()
                            );
                        }
                    } else {
                        g_imguiSetTooltip(
                            useRu ? "\xD0\x9A\xD1\x83\xD0\xBF\xD0\xB8\xD1\x82\xD1\x8C \xD1\x82\xD0\xB5\xD1\x85\xD0\xBD\xD0\xB8\xD0\xBA\xD1\x83 \xD0\xB7\xD0\xB0 %s \xD0\xBA\xD1\x80."
                                  : "Buy vehicle for %s cr.",
                            FormatCreditsInt(shopPrice).c_str()
                        );
                    }
                }

                if (buyClicked && !dis) {
                    FeatureLockGuard lock;
                    if (g_localTestDrive.active) {
                        if (!buyConfirming) {
                            g_localTestDrive.buyConfirmArmed = true;
                            g_localTestDrive.buyConfirmQpc = now;
                        } else {
                            g_localTestDrive.buyConfirmArmed = false;
                            g_localTestDrive.buyRequested = true;
                        }
                    }
                }
            }

            g_imguiSameLine(0.0f, hudSpSmall);
            g_imguiPushStyleColorU32(kImGuiColButton,        PackImCol32(165, 48, 48, 235));
            g_imguiPushStyleColorU32(kImGuiColButtonHovered, PackImCol32(198, 62, 62, 245));
            g_imguiPushStyleColorU32(kImGuiColButtonActive,  PackImCol32(132, 34, 34, 255));
            const char* endLabel = useRu
                ? "\xD0\x97\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD0\xB8\xD1\x82\xD1\x8C##dtme_td_end"
                : "End Now##dtme_td_end";
            if (g_imguiButton(endLabel, &autoSize)) {
                FeatureLockGuard lock;
                if (g_localTestDrive.active) {
                    g_localTestDrive.endRequested = true;
                }
            }
            g_imguiPopStyleColor(3);
        }
        g_imguiEnd();
        g_imguiPopStyleColor(2);
    }

    // Optional compact Savings Goal HUD badge (C2)
    if (prefsSnap.show_goal_in_hud && !prefsSnap.goal_item_id.empty() && g_findShopEntry &&
        ReadU8(game, kGameIsEditorOff) == 0 && ReadU8(game, kGameIsPlayingTakeOff) == 0 &&
        !IsClassOwnedInSet(game, prefsSnap.goal_item_id)) {
        LibstdcxxStringView sv{ prefsSnap.goal_item_id.size(), prefsSnap.goal_item_id.data() };
        const ShopEntry* gEntry = g_findShopEntry(&sv);
        if (gEntry && std::isfinite(gEntry->price) && gEntry->price > 0.0f) {
            uint8_t gCat = 0;
            std::string gName = prefsSnap.goal_item_id;
            LookupModStationItem(prefsSnap.goal_item_id, gCat, gName);

            const double price = static_cast<double>(gEntry->price);
            const double curCr = GetCreditsValue(game);
            const double pct = (std::min)(100.0, (curCr / price) * 100.0);
            const double rem = (std::max)(0.0, price - curCr);
            const bool reached = (rem <= 0.0);

            ModShopWidgetGuard widgetGuard;
            const PodVec2 gPos{ dispSize.x * 0.5f, hasTd ? (hudTopY + hudRowPitch) : hudTopY };
            const PodVec2 gPivot{ 0.5f, 0.0f };
            g_imguiSetNextWindowPos(&gPos, kImGuiCondAlways, &gPivot);
            g_imguiPushStyleColorU32(kImGuiColWindowBg, PackImCol32(18, 24, 34, 195));
            g_imguiPushStyleColorU32(kImGuiColBorder, reached ? PackImCol32(60, 200, 100, 235) : PackImCol32(198, 158, 42, 210));
            if (g_imguiBegin("##dtme_goal_hud", nullptr, kImGuiHudWindowFlags)) {
                const PodVec4 gCol = reached ? PodVec4{ 0.36f, 0.94f, 0.52f, 1.0f } : PodVec4{ 1.0f, 0.86f, 0.36f, 1.0f };
                char gBuf[256]{};
                if (reached) {
                    _snprintf_s(
                        gBuf, sizeof(gBuf), _TRUNCATE,
                        useRu ? "\xD0\xA6\xD0\xB5\xD0\xBB\xD1\x8C \xD0\xB4\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8\xD0\xB3\xD0\xBD\xD1\x83\xD1\x82\xD0\xB0: %s (%s \xD0\xBA\xD1\x80)!"
                              : "Goal Ready: %s (%s cr)!",
                        gName.c_str(),
                        FormatCreditsInt(price).c_str()
                    );
                } else {
                    _snprintf_s(
                        gBuf, sizeof(gBuf), _TRUNCATE,
                        useRu ? "\xD0\xA6\xD0\xB5\xD0\xBB\xD1\x8C: %s  [%.0f%% | \xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C %s \xD0\xBA\xD1\x80]"
                              : "Goal: %s  [%.0f%% | need %s cr]",
                        gName.c_str(),
                        pct,
                        FormatCreditsInt(rem).c_str()
                    );
                }
                g_imguiTextColored(&gCol, "%s", gBuf);
            }
            g_imguiEnd();
            g_imguiPopStyleColor(2);
        }
    }
}

void __fastcall Hook_world_step(void* game) {
    g_origWorldStep(game);
    if (!game) {
        return;
    }

    const int64_t now = NowQpc();
    {
        FeatureLockGuard lock;
        g_lastWorldGame = game;
    }

    // 0. One-time config health warning toast & periodic Savings Goal check (0.5s)
    // Strictly avoid calling g_cb (g_shopLock) while holding FeatureLockGuard, and avoid per-tick Config copies.
    {
        bool needCfgWarnCheck = false;
        {
            FeatureLockGuard lock;
            EnsureProfileStoreLoadedLocked();
            needCfgWarnCheck = (!g_configWarningToastShown && g_cb.get_runtime_status != nullptr);
        }
        bool showCfgWarn = false;
        if (needCfgWarnCheck) {
            const RuntimeStatusSnapshot st = g_cb.get_runtime_status();
            if (st.config_health.HasAnyIssue()) {
                FeatureLockGuard lock;
                if (!g_configWarningToastShown) {
                    g_configWarningToastShown = true;
                    showCfgWarn = true;
                }
            }
        }
        if (showCfgWarn) {
            const bool useRu = g_cb.get_effective_config && ShouldUseRussian(g_cb.get_effective_config().settings);
            ShowGameToast(
                game,
                useRu ? "Mod Economy: \xD0\xBE\xD1\x88\xD0\xB8\xD0\xB1\xD0\xBA\xD0\xB0 \xD0\xBA\xD0\xBE\xD0\xBD\xD1\x84\xD0\xB8\xD0\xB3\xD0\xB0" : "Mod Economy: Config Parse Error",
                useRu ? "\xD0\x9E\xD1\x82\xD0\xBA\xD1\x80\xD0\xBE\xD0\xB9\xD1\x82\xD0\xB5 \xD0\xBF\xD0\xB0\xD0\xBD\xD0\xB5\xD0\xBB\xD1\x8C \xD0\xAD\xD0\xBA\xD0\xBE\xD0\xBD\xD0\xBE\xD0\xBC\xD0\xB8\xD0\xBA\xD0\xB0 \xD0\xB2 \xD0\xBC\xD0\xB0\xD0\xB3\xD0\xB0\xD0\xB7\xD0\xB8\xD0\xBD\xD0\xB5 \xD0\xB4\xD0\xBB\xD1\x8F \xD0\xB2\xD0\xBE\xD1\x81\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F \xD0\xB8\xD0\xB7 .bak"
                      : "Open the Economy panel in Forward Station to restore from .bak"
            );
        }

        bool checkGoal = false;
        std::string goalId;
        {
            FeatureLockGuard lock;
            if (g_profileStore.IsLoaded() && !g_profileStore.Prefs().goal_item_id.empty() &&
                (g_lastGoalCheckQpc == 0 || QpcElapsedSec(g_lastGoalCheckQpc, now) >= 0.5)) {
                g_lastGoalCheckQpc = now;
                goalId = g_profileStore.Prefs().goal_item_id;
                checkGoal = true;
            }
        }
        if (checkGoal && g_findShopEntry && ReadU8(game, kGameIsEditorOff) == 0) {
            if (IsClassOwnedInSet(game, goalId)) {
                FeatureLockGuard lock;
                if (g_profileStore.IsLoaded() && g_profileStore.Prefs().goal_item_id == goalId) {
                    g_profileStore.SetGoalItem(std::string());
                }
                g_goalReachedToastId.clear();
            } else {
                LibstdcxxStringView sv{ goalId.size(), goalId.data() };
                const ShopEntry* ge = g_findShopEntry(&sv);
                if (ge && std::isfinite(ge->price) && ge->price > 0.0f &&
                    GetCreditsValue(game) >= static_cast<double>(ge->price)) {
                    bool shouldNotify = false;
                    {
                        FeatureLockGuard lock;
                        if (g_goalReachedToastId != goalId) {
                            g_goalReachedToastId = goalId;
                            shouldNotify = true;
                        }
                    }
                    if (shouldNotify) {
                        const bool useRu = g_cb.get_effective_config && ShouldUseRussian(g_cb.get_effective_config().settings);
                        uint8_t gCat = 0;
                        std::string gName = goalId;
                        LookupModStationItem(goalId, gCat, gName);
                        ShowGameToast(
                            game,
                            useRu ? ("\xD0\xA5\xD0\xB2\xD0\xB0\xD1\x82\xD0\xB0\xD0\xB5\xD1\x82 \xD0\xBD\xD0\xB0 \xD1\x86\xD0\xB5\xD0\xBB\xD1\x8C: " + gName)
                                  : ("Goal Reached: " + gName),
                            FormatCreditsInt(static_cast<double>(ge->price)) + (useRu ? " \xD0\xBA\xD1\x80" : " cr")
                        );
                    }
                }
            }
        }
    }

    // 1. Complete pending Co-op client shop purchase recording in ledger once owned
    {
        PendingCoopBuy pendingBuy{};
        {
            FeatureLockGuard lock;
            if (g_pendingCoopBuy.active) {
                pendingBuy = g_pendingCoopBuy;
            }
        }
        if (pendingBuy.active) {
            if (IsClassOwnedInSet(game, pendingBuy.itemId)) {
                const double curCredits = GetCreditsValue(game);
                const double actualDelta = pendingBuy.creditsBefore - curCredits;
                const double paid = (std::isfinite(actualDelta) && actualDelta > 0.0)
                    ? (std::min)(actualDelta, pendingBuy.expectedPrice)
                    : pendingBuy.expectedPrice;

                double appliedCredit = 0.0;
                double* creditsPtr = GetCreditsPtr(game);
                if (pendingBuy.tdCreditEligible > 0.0 && creditsPtr) {
                    appliedCredit = (std::min)(pendingBuy.tdCreditEligible, paid);
                    *creditsPtr += appliedCredit;
                }

                {
                    FeatureLockGuard lock;
                    g_pendingCoopBuy = PendingCoopBuy{};
                    if (EnsureLedgerLoadedLocked()) {
                        g_ledger.RecordPurchase(pendingBuy.itemId, paid);
                        g_ledger.Save();
                    }
                    if (EnsureProfileStoreLoadedLocked() && g_profileStore.Prefs().goal_item_id == pendingBuy.itemId) {
                        g_profileStore.SetGoalItem(std::string());
                    }
                    if (appliedCredit > 0.0 && g_localTestDrive.active && g_localTestDrive.classId == pendingBuy.itemId) {
                        g_localTestDrive.feePaid = 0.0;
                    }
                }
                SaveOwnedNow(game);
                const double finalBal = GetCreditsValue(game);
                if (appliedCredit > 0.0) {
                    RecordHistoryEvent(
                        game,
                        dtme::profile::HistoryKind::BuyWithTdCredit,
                        pendingBuy.itemId,
                        pendingBuy.displayName,
                        -(paid - appliedCredit),
                        appliedCredit,
                        finalBal
                    );
                    const bool useRu = g_cb.get_effective_config && ShouldUseRussian(g_cb.get_effective_config().settings);
                    ShowGameToast(
                        game,
                        useRu ? ("\xD0\x9A\xD1\x83\xD0\xBF\xD0\xBB\xD0\xB5\xD0\xBD\xD0\xBE: " + pendingBuy.displayName)
                              : ("Purchased: " + pendingBuy.displayName),
                        useRu ? ("\xD0\xB7\xD0\xB0\xD1\x87\xD1\x82\xD1\x91\xD0\xBD \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 (+" + FormatCreditsInt(appliedCredit) + " \xD0\xBA\xD1\x80)")
                              : ("Test Drive deposit credited (+" + FormatCreditsInt(appliedCredit) + " cr)")
                    );
                } else {
                    RecordHistoryEvent(
                        game,
                        dtme::profile::HistoryKind::Buy,
                        pendingBuy.itemId,
                        pendingBuy.displayName,
                        -paid,
                        0.0,
                        finalBal
                    );
                }
                PromoteActiveTestDriveOnPurchase(game, pendingBuy.itemId);
                dtme::log::Info(
                    "Recorded co-op client purchase in ledger: '%s' paid=%.2f cr (td_credit=%.2f cr)",
                    pendingBuy.itemId.c_str(),
                    paid,
                    appliedCredit
                );
            } else if (QpcElapsedSec(pendingBuy.startQpc, now) > 20.0) {
                FeatureLockGuard lock;
                g_pendingCoopBuy = PendingCoopBuy{};
            }
        }
    }

    // 2. Pending Co-op client Test Drive timeout (15s -> clear, charge 0)
    {
        PendingTestDriveState pendingTd{};
        bool timedOut = false;
        {
            FeatureLockGuard lock;
            if (g_pendingTestDrive.active && QpcElapsedSec(g_pendingTestDrive.startQpc, now) > 15.0) {
                pendingTd = g_pendingTestDrive;
                g_pendingTestDrive = PendingTestDriveState{};
                timedOut = true;
            }
        }
        if (timedOut) {
            if (g_cb.is_host_sync_active && g_cb.is_host_sync_active() &&
                g_cb.host_supports_test_drive_proto && g_cb.host_supports_test_drive_proto() &&
                g_cb.send_test_drive_notice_to_host) {
                g_cb.send_test_drive_notice_to_host(dtme::sync::kTestDriveActionCancel, pendingTd.classId);
            }
            dtme::log::Warn(
                "Co-op client Test Drive timed out waiting for host reply ('%s'); 0 cr charged",
                pendingTd.classId.c_str()
            );
        }
    }

    // 3. Active local Test Drive expiration / manual send-back handling
    {
        LocalTestDriveState td{};
        bool hasTd = false;
        {
            FeatureLockGuard lock;
            if (g_localTestDrive.active) {
                td = g_localTestDrive;
                hasTd = true;
            }
        }
        if (hasTd) {
            if (!IsMachinePresent(game, td.machineIdx)) {
                {
                    FeatureLockGuard lock;
                    g_localTestDrive = LocalTestDriveState{};
                }
                if (td.endRequested || td.despawnStartQpc != 0 ||
                    QpcElapsedSec(td.startQpc, now) >= static_cast<double>(td.durationSec)) {
                    bool useRu = false;
                    if (g_cb.get_effective_config) {
                        useRu = ShouldUseRussian(g_cb.get_effective_config().settings);
                    }
                    const std::string title = useRu
                        ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD1\x91\xD0\xBD"
                        : "Test Drive Ended";
                    ShowGameToast(game, title, td.displayName);
                }
                dtme::log::Info(
                    "Local Test Drive finished: vehicle '%s' (idx=%d) removed from site",
                    td.classId.c_str(),
                    td.machineIdx
                );
            } else {
                // Handle Buy-from-HUD request safely on world_step game thread (D1)
                if (td.buyRequested) {
                    {
                        FeatureLockGuard lock;
                        if (g_localTestDrive.active) {
                            g_localTestDrive.buyRequested = false;
                        }
                    }
                    std::string clsCopy = td.classId;
                    LibstdcxxString clsFacade = MakeReadOnlyLibstdcxxFacade(clsCopy);
                    Hook_buy_exec(game, &clsFacade);
                    return;
                }

                const double elapsed = QpcElapsedSec(td.startQpc, now);
                const double rem = static_cast<double>(td.durationSec) - elapsed;
                if (!td.warned30s && td.durationSec > 35 && rem <= 30.0 && rem > 1.0 && !td.endRequested) {
                    {
                        FeatureLockGuard lock;
                        if (g_localTestDrive.active) {
                            g_localTestDrive.warned30s = true;
                        }
                    }
                    const bool useRu = g_cb.get_effective_config && ShouldUseRussian(g_cb.get_effective_config().settings);
                    ShowGameToast(
                        game,
                        useRu ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2: \xD0\xBE\xD1\x81\xD1\x82\xD0\xB0\xD0\xBB\xD0\xBE\xD1\x81\xD1\x8C 30 \xD1\x81\xD0\xB5\xD0\xBA" : "Test Drive: 30s left",
                        td.displayName
                    );
                }
                if (td.endRequested || elapsed >= static_cast<double>(td.durationSec)) {
                    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
                    const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);
                    const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);

                    bool useRu = false;
                    if (g_cb.get_effective_config) {
                        useRu = ShouldUseRussian(g_cb.get_effective_config().settings);
                    }

                    const int32_t coupledTool = g_getCoupledTool ? g_getCoupledTool(game, td.machineIdx) : -1;
                    // On Co-op Client manual early End Now with a coupled attachment: keep player seated
                    // and prompt them to detach first (host_send_back would otherwise delete the coupled tool).
                    if (isMp && !isHost && coupledTool >= 0 &&
                        td.endRequested && elapsed < static_cast<double>(td.durationSec)) {
                        {
                            FeatureLockGuard lock;
                            if (g_localTestDrive.active) {
                                g_localTestDrive.endRequested = false;
                            }
                        }
                        const std::string msg = useRu
                            ? "\xD0\xA1\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB0\xD0\xBB\xD0\xB0 \xD0\xBE\xD1\x82\xD1\x86\xD0\xB5\xD0\xBF\xD0\xB8\xD1\x82\xD0\xB5 \xD0\xBD\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x81\xD0\xBD\xD0\xBE\xD0\xB5 \xD0\xBF\xD0\xB5\xD1\x80\xD0\xB5\xD0\xB4 \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5\xD0\xBC \xD1\x82\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2\xD0\xB0"
                            : "Uncouple your attachment before ending Test Drive early";
                        ShowGameToast(game, msg, {});
                        return;
                    }

                    // Eject from seat only if seated in the Test Drive vehicle
                    if (ReadI32(game, kGameSeatStateOff) == 2 && g_leaveSeat) {
                        const int32_t seatedIdx = ReadI32(game, kGameSeatedIdxOff);
                        if (seatedIdx == td.machineIdx) {
                            g_leaveSeat(game);
                            if (isMp && !isHost) {
                                FeatureLockGuard lock;
                                if (g_localTestDrive.active) {
                                    g_localTestDrive.unseatWaitTicks = 2;
                                }
                                return;
                            }
                        }
                    }

                    if (!isMp || isHost) {
                        // Use ForceDespawnMachine directly instead of local_send_back:
                        // local_send_back calls remove_machine on any coupled tool, which would destroy
                        // owned/starter attachments; remove_machine(td.machineIdx) safely detaches them.
                        ForceDespawnMachine(game, td.machineIdx, localPid, td.classId, isMp && isHost);
                        {
                            FeatureLockGuard lock;
                            g_localTestDrive = LocalTestDriveState{};
                        }
                        const std::string title = useRu
                            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xB7\xD0\xB0\xD0\xB2\xD0\xB5\xD1\x80\xD1\x88\xD1\x91\xD0\xBD"
                            : "Test Drive Ended";
                        ShowGameToast(game, title, td.displayName);
                        dtme::log::Info(
                            "Local Test Drive despawned (%s): class='%s', idx=%d",
                            td.endRequested ? "manual end" : "timer expired",
                            td.classId.c_str(),
                            td.machineIdx
                        );
                    } else {
                        // Co-op client: never call local_send_back while an attachment is coupled (host_send_back
                        // would delete the coupled tool); on expiry wait for v2 host ForceDespawnMachine (detaches cleanly).
                        if (coupledTool >= 0) {
                            bool giveUp = false;
                            {
                                FeatureLockGuard lock;
                                if (g_localTestDrive.active) {
                                    if (g_localTestDrive.despawnStartQpc == 0) {
                                        g_localTestDrive.despawnStartQpc = now;
                                    }
                                    if (QpcElapsedSec(g_localTestDrive.despawnStartQpc, now) > 15.0) {
                                        g_localTestDrive = LocalTestDriveState{};
                                        giveUp = true;
                                    }
                                }
                            }
                            if (giveUp) {
                                dtme::log::Warn(
                                    "Co-op client Test Drive timed out waiting for host ForceDespawnMachine with coupled tool (class='%s', idx=%d)",
                                    td.classId.c_str(),
                                    td.machineIdx
                                );
                            }
                        } else {
                            // Uncoupled co-op client Test Drive: wait 2 ticks after unseating, then retry local_send_back every 0.5s up to 10s
                            bool shouldTrySendBack = false;
                            bool giveUp = false;
                            {
                                FeatureLockGuard lock;
                                if (g_localTestDrive.active) {
                                    if (g_localTestDrive.unseatWaitTicks > 0) {
                                        --g_localTestDrive.unseatWaitTicks;
                                    } else {
                                        if (g_localTestDrive.despawnStartQpc == 0) {
                                            g_localTestDrive.despawnStartQpc = now;
                                        }
                                        if (QpcElapsedSec(g_localTestDrive.despawnStartQpc, now) > 10.0) {
                                            g_localTestDrive = LocalTestDriveState{};
                                            giveUp = true;
                                        } else if (g_localTestDrive.lastRetryQpc == 0 ||
                                                   QpcElapsedSec(g_localTestDrive.lastRetryQpc, now) >= 0.5) {
                                            g_localTestDrive.lastRetryQpc = now;
                                            shouldTrySendBack = true;
                                        }
                                    }
                                }
                            }
                            if (giveUp) {
                                dtme::log::Warn(
                                    "Co-op client Test Drive send-back timed out after 10s (class='%s', idx=%d); clearing local state",
                                    td.classId.c_str(),
                                    td.machineIdx
                                );
                            } else if (shouldTrySendBack && g_localSendBack) {
                                GameOwnedString errOut;
                                g_localSendBack(game, td.machineIdx, &errOut.str);
                            }
                        }
                    }
                }
            }
        }
    }

    // 4. Host-side Co-op Test Drive enforcement
    const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
    const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);
    if (isMp && isHost) {
        std::vector<std::pair<int32_t, HostActivePeerTestDrive>> expiredList;
        {
            FeatureLockGuard lock;
            PruneHostDeniedPeerTestDrivesLocked(now);
            for (auto it = g_hostPendingPeerTestDrives.begin(); it != g_hostPendingPeerTestDrives.end(); ) {
                if (QpcElapsedSec(it->second.receivedQpc, now) > 20.0) {
                    it = g_hostPendingPeerTestDrives.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_hostPeerTestDrives.begin(); it != g_hostPeerTestDrives.end(); ) {
                if (!IsMachinePresent(game, it->second.machineIdx)) {
                    it = g_hostPeerTestDrives.erase(it);
                } else if (now >= it->second.expiresQpc) {
                    expiredList.emplace_back(it->first, it->second);
                    it = g_hostPeerTestDrives.erase(it);
                } else {
                    ++it;
                }
            }
        }

        for (const auto& [peerPid, activeTd] : expiredList) {
            ForceDespawnMachine(game, activeTd.machineIdx, peerPid, activeTd.classId, /*broadcastMp=*/true);
            dtme::log::Info(
                "Host force-despawned expired peer Test Drive (player_id=%d, idx=%d, class='%s')",
                peerPid,
                activeTd.machineIdx,
                activeTd.classId.c_str()
            );
        }
    }
}

bool __fastcall Hook_apply_brought_wrapper(
    void* game,
    int32_t forPlayerId,
    const void* broughtPayload,
    uint8_t ok,
    uint8_t flag5
) {
    const bool ret = g_origApplyBrought(game, forPlayerId, broughtPayload, ok, flag5);
    if (!game || !broughtPayload) {
        return ret;
    }

    const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);
    if (forPlayerId != localPid) {
        return ret;
    }

    const int32_t machineIdx = ReadI32(broughtPayload, 0x00);
    const auto* clsStr = reinterpret_cast<const LibstdcxxString*>(
        static_cast<const uint8_t*>(broughtPayload) + 0x08
    );
    if (!clsStr->_M_p || clsStr->_M_len == 0 || clsStr->_M_len > 256) {
        return ret;
    }
    const std::string_view payloadClassId(clsStr->_M_p, clsStr->_M_len);

    PendingTestDriveState pending{};
    bool matched = false;
    {
        FeatureLockGuard lock;
        if (g_pendingTestDrive.active && g_pendingTestDrive.classId == payloadClassId) {
            pending = g_pendingTestDrive;
            g_pendingTestDrive = PendingTestDriveState{};
            matched = true;
        }
    }

    if (!matched) {
        return ret;
    }

    bool useRu = false;
    if (g_cb.get_effective_config) {
        useRu = ShouldUseRussian(g_cb.get_effective_config().settings);
    }

    if (ok != 0 && ret && machineIdx >= 0) {
        double* creditsPtr = GetCreditsPtr(game);
        pending.fee = dtme::ledger::ChargeTestDriveFee(creditsPtr, pending.fee);
        if (pending.fee > 0.0) {
            SaveOwnedNow(game);
        }
        {
            FeatureLockGuard lock;
            g_localTestDrive = LocalTestDriveState{};
            g_localTestDrive.active = true;
            g_localTestDrive.machineIdx = machineIdx;
            g_localTestDrive.classId = pending.classId;
            g_localTestDrive.displayName = pending.displayName;
            g_localTestDrive.startQpc = NowQpc();
            g_localTestDrive.durationSec = pending.durationSec;
            g_localTestDrive.feePaid = pending.fee;
        }
        RecordHistoryEvent(game, dtme::profile::HistoryKind::TestDrive, pending.classId, pending.displayName, -pending.fee, 0.0, GetCreditsValue(game));

        const std::string durStr = FormatDurationShort(pending.durationSec, useRu);
        const std::string title = useRu
            ? ("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2: " + pending.displayName)
            : ("Test Drive: " + pending.displayName);
        const std::string sub = (pending.fee > 0.0)
            ? (durStr + " (-" + FormatCreditsInt(pending.fee) + (useRu ? " \xD0\xBA\xD1\x80)" : " cr)"))
            : durStr;
        ShowGameToast(game, title, sub);

        dtme::log::Info(
            "Co-op client Test Drive active: class='%s', idx=%d, duration=%ds, fee=%.0f",
            pending.classId.c_str(),
            machineIdx,
            pending.durationSec,
            pending.fee
        );
    } else {
        const std::string title = useRu
            ? "\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82-\xD0\xB4\xD1\x80\xD0\xB0\xD0\xB9\xD0\xB2 \xD0\xBE\xD1\x82\xD0\xBA\xD0\xBB\xD0\xBE\xD0\xBD\xD1\x91\xD0\xBD"
            : "Test Drive Refused";
        const std::string detail = pending.displayName + (useRu
            ? " (\xD0\xBB\xD0\xB8\xD0\xBC\xD0\xB8\xD1\x82 \xD0\xBA\xD1\x83\xD0\xB7\xD0\xBE\xD0\xB2\xD0\xBE\xD0\xB2/\xD0\xBC\xD0\xB5\xD1\x81\xD1\x82\xD0\xB0 \xD0\xBD\xD0\xB0 \xD0\xBA\xD0\xB0\xD1\x80\xD1\x82\xD0\xB5 \xD0\xB8\xD0\xBB\xD0\xB8 \xD0\xBE\xD1\x82\xD0\xBA\xD0\xB0\xD0\xB7 \xD1\x85\xD0\xBE\xD1\x81\xD1\x82\xD0\xB0)"
            : " (site container/space limit or host policy)");
        ShowGameToast(game, title, detail);
        dtme::log::Warn(
            "Co-op client Test Drive refused by host for '%s' (ok=%u, ret=%d, idx=%d); 0 cr charged",
            pending.classId.c_str(),
            static_cast<unsigned>(ok),
            ret ? 1 : 0,
            machineIdx
        );
    }
    return ret;
}

int32_t __fastcall Hook_host_bring(
    void* game,
    int32_t playerId,
    const LibstdcxxString* classId,
    LibstdcxxString* errOut,
    uint8_t fieldFlag
) {
    if (game && classId && classId->_M_p && classId->_M_len > 0 && classId->_M_len <= 256) {
        const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);
        if (playerId != localPid) {
            const std::string_view clsSv(classId->_M_p, classId->_M_len);
            bool denied = false;
            {
                FeatureLockGuard lock;
                denied = ConsumeHostDeniedPeerTestDriveLocked(playerId, clsSv, NowQpc());
            }
            if (denied) {
                static constexpr char kDeniedMsg[] = "Test drive denied";
                AssignGameErrString(errOut, kDeniedMsg);
                if (ReadU8(game, kGameIsMultiplayerOff) != 0 && g_queueBroughtBroadcast) {
                    const uint8_t kind = (fieldFlag != 0) ? 6u : 0u;
                    g_queueBroughtBroadcast(game, kind, playerId, -1, classId, kDeniedMsg);
                }
                dtme::log::Warn(
                    "Host refused denied peer Test Drive bring: player_id=%d, class='%.*s'",
                    playerId,
                    static_cast<int>(clsSv.size()),
                    clsSv.data()
                );
                return -1;
            }
        }
    }

    const int32_t ret = g_origHostBring(game, playerId, classId, errOut, fieldFlag);
    if (ret < 0 || !game || !classId || !classId->_M_p || classId->_M_len == 0 || classId->_M_len > 256) {
        return ret;
    }

    const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);
    if (playerId == localPid) {
        return ret;
    }

    const std::string_view clsSv(classId->_M_p, classId->_M_len);
    int durSec = 60;
    if (g_cb.get_effective_config) {
        const Config effCfg = g_cb.get_effective_config();
        durSec = (std::max)(30, (std::min)(600, effCfg.settings.test_drive_duration_sec));
    }

    bool promoted = false;
    {
        FeatureLockGuard lock;
        const auto it = g_hostPendingPeerTestDrives.find(playerId);
        if (it != g_hostPendingPeerTestDrives.end() && it->second.classId == clsSv) {
            HostActivePeerTestDrive active{};
            active.machineIdx = ret;
            active.classId = it->second.classId;
            active.expiresQpc = NowQpc() + static_cast<int64_t>(durSec + 5) * QpcFreq();
            g_hostPeerTestDrives[playerId] = std::move(active);
            g_hostPendingPeerTestDrives.erase(it);
            promoted = true;
        }
    }

    if (promoted) {
        dtme::log::Info(
            "Host tracking active peer Test Drive: player_id=%d, idx=%d, class='%.*s', limit=%ds+5s",
            playerId,
            ret,
            static_cast<int>(clsSv.size()),
            clsSv.data(),
            durSec
        );
    }
    return ret;
}

double __fastcall Hook_recovery_fee(const void* game, size_t idx, uint8_t isSendBack) {
    {
        FeatureLockGuard lock;
        if (g_localTestDrive.active &&
            g_localTestDrive.machineIdx >= 0 &&
            static_cast<size_t>(g_localTestDrive.machineIdx) == idx) {
            return 0.0;
        }
        for (const auto& [peerPid, activeTd] : g_hostPeerTestDrives) {
            if (activeTd.machineIdx >= 0 && static_cast<size_t>(activeTd.machineIdx) == idx) {
                return 0.0;
            }
        }
    }
    return g_origRecoveryFee(game, idx, isSendBack);
}

void __fastcall Hook_record_found(void* game, int32_t playerId, const LibstdcxxStringView* id) {
    if (game && id && id->ptr && id->len > 0 && id->len <= 256) {
        const std::string_view sv(id->ptr, id->len);
        const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);
        FeatureLockGuard lock;
        if (playerId == localPid && g_localTestDrive.active && g_localTestDrive.classId == sv) {
            return;
        }
        const auto peerIt = g_hostPeerTestDrives.find(playerId);
        if (peerIt != g_hostPeerTestDrives.end() && peerIt->second.classId == sv) {
            return;
        }
    }
    g_origRecordFound(game, playerId, id);
}

bool __fastcall Hook_save_sync(void* game, const LibstdcxxString* path, void* arg3) {
    if (game) {
        const bool isMp = (ReadU8(game, kGameIsMultiplayerOff) != 0);
        const bool isHost = (ReadU8(game, kGameIsHostOff) != 0);
        const int32_t localPid = ReadI32(game, kGameLocalPlayerIdOff);

        LocalTestDriveState localTd{};
        std::vector<std::pair<int32_t, HostActivePeerTestDrive>> peerTds;
        {
            FeatureLockGuard lock;
            if (g_localTestDrive.active && (!isMp || isHost)) {
                localTd = g_localTestDrive;
                g_localTestDrive = LocalTestDriveState{};
            }
            if (isMp && isHost && !g_hostPeerTestDrives.empty()) {
                for (const auto& kv : g_hostPeerTestDrives) {
                    peerTds.push_back(kv);
                }
                g_hostPeerTestDrives.clear();
            }
        }

        if (localTd.active && IsMachinePresent(game, localTd.machineIdx)) {
            ForceDespawnMachine(game, localTd.machineIdx, localPid, localTd.classId, isMp && isHost);
            dtme::log::Info(
                "save_sync: force-despawned local Test Drive '%s' (idx=%d) before saving map",
                localTd.classId.c_str(),
                localTd.machineIdx
            );
        }
        for (const auto& [peerPid, td] : peerTds) {
            if (IsMachinePresent(game, td.machineIdx)) {
                ForceDespawnMachine(game, td.machineIdx, peerPid, td.classId, /*broadcastMp=*/true);
                dtme::log::Info(
                    "save_sync: force-despawned peer Test Drive (player_id=%d, '%s', idx=%d) before saving map",
                    peerPid,
                    td.classId.c_str(),
                    td.machineIdx
                );
            }
        }
    }
    return g_origSaveSync(game, path, arg3);
}

bool __fastcall Hook_save_core(void* game, const LibstdcxxString* path, void* outResult) {
    struct HiddenMachinesGuard {
        void* game = nullptr;
        std::vector<std::pair<size_t, void*>> hiddenMachines;
        bool hidSeat = false;
        int32_t origSeatedIdx = -1;
        int32_t origSeatState = 0;

        explicit HiddenMachinesGuard(void* g) : game(g) {
            if (!game) {
                return;
            }
            std::vector<int32_t> targetIndices;
            {
                FeatureLockGuard lock;
                if (g_localTestDrive.active && g_localTestDrive.machineIdx >= 0) {
                    targetIndices.push_back(g_localTestDrive.machineIdx);
                }
                for (const auto& [peerPid, td] : g_hostPeerTestDrives) {
                    if (td.machineIdx >= 0) {
                        targetIndices.push_back(td.machineIdx);
                    }
                }
            }
            if (targetIndices.empty()) {
                return;
            }

            const size_t machinesCount = ReadSize(game, kGameMachinesCountOff);
            auto** machines = static_cast<void**>(ReadPtr(game, kGameMachinesDataOff));
            if (!machines || machinesCount == 0 || machinesCount > kMaxMachinesScan) {
                return;
            }

            // Disassembly-verified: save_core skips null machine slots without shifting indices and never
            // accesses coupler pointers (0xe630/0x1068) or get_coupled_tool. Hide ONLY the Test Drive
            // vehicle slot(s) themselves — NEVER hide coupled owned/map-starter attachments!
            const int32_t curSeatedIdx = ReadI32(game, kGameSeatedIdxOff);
            for (int32_t idx : targetIndices) {
                if (idx < 0 || static_cast<size_t>(idx) >= machinesCount) {
                    continue;
                }
                const size_t uIdx = static_cast<size_t>(idx);
                if (machines[uIdx] == nullptr) {
                    continue;
                }
                // Deduplicate
                bool alreadyHidden = false;
                for (const auto& kv : hiddenMachines) {
                    if (kv.first == uIdx) {
                        alreadyHidden = true;
                        break;
                    }
                }
                if (alreadyHidden) {
                    continue;
                }
                hiddenMachines.emplace_back(uIdx, machines[uIdx]);
                machines[uIdx] = nullptr;

                if (!hidSeat && curSeatedIdx == idx) {
                    hidSeat = true;
                    origSeatedIdx = curSeatedIdx;
                    origSeatState = ReadI32(game, kGameSeatStateOff);
                    const int32_t negOne = -1;
                    const int32_t zero = 0;
                    std::memcpy(static_cast<uint8_t*>(game) + kGameSeatedIdxOff, &negOne, sizeof(negOne));
                    std::memcpy(static_cast<uint8_t*>(game) + kGameSeatStateOff, &zero, sizeof(zero));
                }
            }
        }

        ~HiddenMachinesGuard() {
            if (!game) {
                return;
            }
            const size_t machinesCount = ReadSize(game, kGameMachinesCountOff);
            auto** machines = static_cast<void**>(ReadPtr(game, kGameMachinesDataOff));
            if (machines && machinesCount <= kMaxMachinesScan) {
                for (const auto& [uIdx, ptr] : hiddenMachines) {
                    if (uIdx < machinesCount) {
                        machines[uIdx] = ptr;
                    }
                }
            }
            if (hidSeat) {
                std::memcpy(static_cast<uint8_t*>(game) + kGameSeatedIdxOff, &origSeatedIdx, sizeof(origSeatedIdx));
                std::memcpy(static_cast<uint8_t*>(game) + kGameSeatStateOff, &origSeatState, sizeof(origSeatState));
            }
        }

        HiddenMachinesGuard(const HiddenMachinesGuard&) = delete;
        HiddenMachinesGuard& operator=(const HiddenMachinesGuard&) = delete;
    } hideGuard(game);

    return g_origSaveCore(game, path, outResult);
}

int __fastcall Hook_run_world(
    uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4,
    uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8,
    uintptr_t a9, uintptr_t a10, uintptr_t a11, uintptr_t a12,
    uintptr_t a13, uintptr_t a14, uintptr_t a15, uintptr_t a16,
    uintptr_t a17
) {
    const int res = g_origRunWorld(
        a1, a2, a3, a4,
        a5, a6, a7, a8,
        a9, a10, a11, a12,
        a13, a14, a15, a16,
        a17
    );

    FeatureLockGuard lock;
    g_localTestDrive = LocalTestDriveState{};
    g_pendingTestDrive = PendingTestDriveState{};
    g_pendingCoopBuy = PendingCoopBuy{};
    g_hostPendingPeerTestDrives.clear();
    g_hostPeerTestDrives.clear();
    g_hostDeniedPeerTestDrives.clear();
    g_sellConfirm = SellConfirmState{};
    g_lastWorldGame = nullptr;
    g_configWarningToastShown = false;
    g_goalReachedToastId.clear();
    g_lastGoalCheckQpc = 0;
    dtme::ui::ResetUiState();
    return res;
}

bool CreateOneHook(uintptr_t target, void* detour, void** origOut, const char* name) {
    const MH_STATUS st = MH_CreateHook(
        reinterpret_cast<LPVOID>(target),
        detour,
        origOut
    );
    if (st != MH_OK) {
        dtme::log::Error("MH_CreateHook(%s) failed: %s", name, MH_StatusToString(st));
        return false;
    }
    return true;
}

} // namespace

bool CreateHooks(const ResolvedTargets& targets, const CoreCallbacks& callbacks) {
    if (!targets.features_targets_resolved) {
        return false;
    }

    g_cb = callbacks;

    g_findShopEntry         = reinterpret_cast<FnFindShopEntry>(targets.find_shop_entry);
    g_stationItems          = reinterpret_cast<FnStationItems>(targets.station_items);
    g_getModRegistry        = reinterpret_cast<FnGetModRegistry>(targets.get_mod_registry);
    g_findModItem           = reinterpret_cast<FnFindModItem>(targets.find_mod_item);
    g_gameOpNew             = reinterpret_cast<FnGameOperatorNew>(targets.game_operator_new);

    g_gameCredits           = reinterpret_cast<FnGameCredits>(targets.game_credits);
    g_gameOwnedClasses      = reinterpret_cast<FnGameOwnedClasses>(targets.game_owned_classes);
    g_saveOwned             = reinterpret_cast<FnSaveOwned>(targets.save_owned);
    g_getPlayerDir          = reinterpret_cast<FnGetPlayerDir>(targets.get_player_dir);
    g_rbTreeRebalanceErase  = reinterpret_cast<FnRbTreeRebalanceErase>(targets.rb_tree_rebalance_for_erase);
    g_stdStringDtor         = reinterpret_cast<FnStdStringDtor>(targets.std_string_dtor);
    g_gameOpDelete          = reinterpret_cast<FnGameOperatorDelete>(targets.game_operator_delete);
    g_showToast             = reinterpret_cast<FnShowToast>(targets.show_toast);

    g_imguiBegin            = reinterpret_cast<FnImguiBegin>(targets.imgui_begin);
    g_imguiEnd              = reinterpret_cast<FnImguiEnd>(targets.imgui_end);
    g_imguiButton           = reinterpret_cast<FnImguiButton>(targets.imgui_button);
    g_imguiSameLine         = reinterpret_cast<FnImguiSameLine>(targets.imgui_same_line);
    g_imguiBeginDisabled    = reinterpret_cast<FnImguiBeginDisabled>(targets.imgui_begin_disabled);
    g_imguiTextColored      = reinterpret_cast<FnImguiTextColored>(targets.imgui_text_colored);
    g_imguiPushStyleColorU32 = reinterpret_cast<FnImguiPushStyleColorU32>(targets.imgui_push_style_color_u32);
    g_imguiPopStyleColor    = reinterpret_cast<FnImguiPopStyleColor>(targets.imgui_pop_style_color);
    g_imguiIsItemHovered    = reinterpret_cast<FnImguiIsItemHovered>(targets.imgui_is_item_hovered);
    g_imguiSetTooltip       = reinterpret_cast<FnImguiSetTooltip>(targets.imgui_set_tooltip);
    g_imguiPopId            = reinterpret_cast<FnImguiPopId>(targets.imgui_pop_id);
    g_imguiSetNextWindowPos = reinterpret_cast<FnImguiSetNextWindowPos>(targets.imgui_set_next_window_pos);
    g_imguiSetCursorScrPos  = reinterpret_cast<FnImguiSetCursorScrPos>(targets.imgui_set_cursor_screen_pos);
    g_imguiGetItemRectMin   = reinterpret_cast<FnImguiGetItemRectMin>(targets.imgui_get_item_rect_min);
    g_imguiGetItemRectMax   = reinterpret_cast<FnImguiGetItemRectMax>(targets.imgui_get_item_rect_max);
    g_imguiCalcTextSize     = reinterpret_cast<FnImguiCalcTextSize>(targets.imgui_calc_text_size);
    g_imguiGetIO            = reinterpret_cast<FnImguiGetIO>(targets.imgui_get_io);
    g_imguiSetNextWinSize   = reinterpret_cast<FnImguiSetNextWinSize>(targets.imgui_set_next_window_size);
    g_imguiSetNextItemWidth = reinterpret_cast<FnImguiSetNextItemWidth>(targets.imgui_set_next_item_width);
    g_imguiBeginChild       = reinterpret_cast<FnImguiBeginChild>(targets.imgui_begin_child);
    g_imguiEndChild         = reinterpret_cast<FnImguiEndChild>(targets.imgui_end_child);
    g_stdStringAssign       = reinterpret_cast<FnStdStringAssign>(targets.std_string_assign);
    g_canBringClass         = reinterpret_cast<FnCanBringClass>(targets.can_bring_class);
    g_containerExtraSlots   = reinterpret_cast<FnContainerExtraSlots>(targets.container_extra_slots);

    g_getMachineClassId     = reinterpret_cast<FnGetMachineClassId>(targets.get_machine_class_id);
    g_isWalker              = reinterpret_cast<FnIsWalker>(targets.is_walker);
    g_getCoupledTool        = reinterpret_cast<FnGetCoupledTool>(targets.get_coupled_tool);
    g_localBringEntry       = reinterpret_cast<FnLocalBringEntry>(targets.local_bring_entry);
    g_localSendBack         = reinterpret_cast<FnLocalSendBack>(targets.local_send_back);
    g_beforeRemoveUnseat    = reinterpret_cast<FnBeforeRemoveUnseat>(targets.before_remove_unseat);
    g_removeMachine         = reinterpret_cast<FnRemoveMachine>(targets.remove_machine);
    g_queueBroughtBroadcast = reinterpret_cast<FnQueueBroughtBroadcast>(targets.queue_brought_broadcast);
    g_leaveSeat             = reinterpret_cast<FnLeaveSeat>(targets.leave_seat);

    if (!CreateOneHook(targets.buy_exec,              reinterpret_cast<void*>(&Hook_buy_exec),              reinterpret_cast<void**>(&g_origBuyExec),          "buy_exec") ||
        !CreateOneHook(targets.station_board_draw,    reinterpret_cast<void*>(&Hook_station_board_draw),    reinterpret_cast<void**>(&g_origStationBoardDraw), "station_board_draw") ||
        !CreateOneHook(targets.imgui_push_id_str,     reinterpret_cast<void*>(&Hook_imgui_push_id_str),     reinterpret_cast<void**>(&g_origImguiPushIdStr),   "imgui_push_id_str") ||
        !CreateOneHook(targets.imgui_end_disabled,    reinterpret_cast<void*>(&Hook_imgui_end_disabled),    reinterpret_cast<void**>(&g_origImguiEndDisabled), "imgui_end_disabled") ||
        !CreateOneHook(targets.hud_overlay,           reinterpret_cast<void*>(&Hook_hud_overlay),           reinterpret_cast<void**>(&g_origHudOverlay),       "hud_overlay") ||
        !CreateOneHook(targets.world_step,            reinterpret_cast<void*>(&Hook_world_step),            reinterpret_cast<void**>(&g_origWorldStep),        "world_step") ||
        !CreateOneHook(targets.recovery_fee,          reinterpret_cast<void*>(&Hook_recovery_fee),          reinterpret_cast<void**>(&g_origRecoveryFee),      "recovery_fee") ||
        !CreateOneHook(targets.record_found,          reinterpret_cast<void*>(&Hook_record_found),          reinterpret_cast<void**>(&g_origRecordFound),      "record_found") ||
        !CreateOneHook(targets.save_sync,             reinterpret_cast<void*>(&Hook_save_sync),             reinterpret_cast<void**>(&g_origSaveSync),         "save_sync") ||
        !CreateOneHook(targets.save_core,             reinterpret_cast<void*>(&Hook_save_core),             reinterpret_cast<void**>(&g_origSaveCore),         "save_core") ||
        !CreateOneHook(targets.run_world,             reinterpret_cast<void*>(&Hook_run_world),             reinterpret_cast<void**>(&g_origRunWorld),         "run_world") ||
        !CreateOneHook(targets.apply_brought_wrapper, reinterpret_cast<void*>(&Hook_apply_brought_wrapper), reinterpret_cast<void**>(&g_origApplyBrought),     "apply_brought_wrapper") ||
        !CreateOneHook(targets.host_bring,            reinterpret_cast<void*>(&Hook_host_bring),            reinterpret_cast<void**>(&g_origHostBring),        "host_bring")) {
        return false;
    }

    g_featuresInstalled = true;
    return true;
}

void ResetStateAndClearPointers() {
    {
        FeatureLockGuard lock;
        g_localTestDrive = LocalTestDriveState{};
        g_pendingTestDrive = PendingTestDriveState{};
        g_pendingCoopBuy = PendingCoopBuy{};
        g_hostPendingPeerTestDrives.clear();
        g_hostPeerTestDrives.clear();
        g_hostDeniedPeerTestDrives.clear();
        g_sellConfirm = SellConfirmState{};
        g_unlistedTomlCache.clear();
        g_catalogMetaCache.clear();
        g_catalogMetaModGen = 0;
        g_catalogMetaLoaded = false;
        g_configWarningToastShown = false;
        g_goalReachedToastId.clear();
        g_lastGoalCheckQpc = 0;
        g_ledger = dtme::ledger::PurchaseLedger{};
        g_profileStore = dtme::profile::ProfileStore{};
        g_lastWorldGame = nullptr;
        dtme::ui::ResetUiState();
    }

    g_featuresInstalled     = false;
    g_cb                    = CoreCallbacks{};

    g_findShopEntry         = nullptr;
    g_stationItems          = nullptr;
    g_getModRegistry        = nullptr;
    g_findModItem           = nullptr;
    g_gameOpNew             = nullptr;

    g_origStationBoardDraw  = nullptr;
    g_origBuyExec           = nullptr;
    g_gameCredits           = nullptr;
    g_gameOwnedClasses      = nullptr;
    g_saveOwned             = nullptr;
    g_getPlayerDir          = nullptr;
    g_rbTreeRebalanceErase  = nullptr;
    g_stdStringDtor         = nullptr;
    g_gameOpDelete          = nullptr;
    g_showToast             = nullptr;

    g_imguiBegin            = nullptr;
    g_imguiEnd              = nullptr;
    g_imguiButton           = nullptr;
    g_imguiSameLine         = nullptr;
    g_imguiBeginDisabled    = nullptr;
    g_origImguiEndDisabled  = nullptr;
    g_imguiTextColored      = nullptr;
    g_imguiPushStyleColorU32 = nullptr;
    g_imguiPopStyleColor    = nullptr;
    g_imguiIsItemHovered    = nullptr;
    g_imguiSetTooltip       = nullptr;
    g_origImguiPushIdStr    = nullptr;
    g_imguiPopId            = nullptr;
    g_imguiSetNextWindowPos = nullptr;
    g_imguiSetCursorScrPos  = nullptr;
    g_imguiGetItemRectMin   = nullptr;
    g_imguiGetItemRectMax   = nullptr;
    g_imguiCalcTextSize     = nullptr;
    g_imguiGetIO            = nullptr;
    g_imguiSetNextWinSize   = nullptr;
    g_imguiSetNextItemWidth = nullptr;
    g_imguiBeginChild       = nullptr;
    g_imguiEndChild         = nullptr;
    g_stdStringAssign       = nullptr;
    g_canBringClass         = nullptr;
    g_containerExtraSlots   = nullptr;

    g_getMachineClassId     = nullptr;
    g_isWalker              = nullptr;
    g_getCoupledTool        = nullptr;
    g_localBringEntry       = nullptr;
    g_origHostBring         = nullptr;
    g_localSendBack         = nullptr;
    g_origApplyBrought      = nullptr;
    g_beforeRemoveUnseat    = nullptr;
    g_removeMachine         = nullptr;
    g_queueBroughtBroadcast = nullptr;
    g_leaveSeat             = nullptr;
    g_origRecoveryFee       = nullptr;
    g_origRecordFound       = nullptr;
    g_origSaveCore          = nullptr;
    g_origSaveSync          = nullptr;
    g_origRunWorld          = nullptr;
    g_origWorldStep         = nullptr;
    g_origHudOverlay        = nullptr;
}

void OnHostReceiveTestDriveNotice(int32_t peerPlayerId, uint8_t action, const std::string& classId) {
    if (!g_featuresInstalled || peerPlayerId < 0) {
        return;
    }

    if (action == dtme::sync::kTestDriveActionCancel) {
        bool forcedImmediateExpire = false;
        int32_t activeIdx = -1;
        std::string activeClass;
        {
            FeatureLockGuard lock;
            g_hostPendingPeerTestDrives.erase(peerPlayerId);
            const auto activeIt = g_hostPeerTestDrives.find(peerPlayerId);
            if (activeIt != g_hostPeerTestDrives.end()) {
                // Zero-trust enforcement: never drop an already-spawned rental without despawning.
                // Force immediate expiry so Hook_world_step despawns it cleanly on the game thread
                // while Hook_save_core / Hook_save_sync keep protecting saves in the interim.
                activeIt->second.expiresQpc = 1;
                activeIdx = activeIt->second.machineIdx;
                activeClass = activeIt->second.classId;
                forcedImmediateExpire = true;
            }
        }
        if (forcedImmediateExpire) {
            dtme::log::Warn(
                "Host received CANCEL for already-spawned peer Test Drive (player_id=%d, idx=%d, active_class='%s', notice_class='%s'); scheduled immediate force-despawn",
                peerPlayerId,
                activeIdx,
                activeClass.c_str(),
                classId.c_str()
            );
        } else {
            dtme::log::Debug(
                "Host cleared pending peer Test Drive notice (player_id=%d, class='%s')",
                peerPlayerId,
                classId.c_str()
            );
        }
        return;
    }

    if (action != dtme::sync::kTestDriveActionStart) {
        return;
    }

    const int64_t now = NowQpc();
    if (!g_cb.get_effective_config) {
        FeatureLockGuard lock;
        RecordHostDeniedPeerTestDriveLocked(peerPlayerId, classId, now);
        return;
    }
    const Config effCfg = g_cb.get_effective_config();
    if (!effCfg.settings.enabled || !effCfg.settings.allow_test_drive) {
        {
            FeatureLockGuard lock;
            g_hostPendingPeerTestDrives.erase(peerPlayerId);
            RecordHostDeniedPeerTestDriveLocked(peerPlayerId, classId, now);
        }
        dtme::log::Warn(
            "Host rejected peer Test Drive START (player_id=%d, class='%s'): disabled by host config",
            peerPlayerId,
            classId.c_str()
        );
        return;
    }

    uint8_t itemCat = 0;
    std::string displayName;
    if (!LookupModStationItem(classId, itemCat, displayName) || itemCat == 1 || itemCat == 3) {
        {
            FeatureLockGuard lock;
            g_hostPendingPeerTestDrives.erase(peerPlayerId);
            RecordHostDeniedPeerTestDriveLocked(peerPlayerId, classId, now);
        }
        dtme::log::Warn(
            "Host rejected peer Test Drive START (player_id=%d, class='%s'): not an eligible modded vehicle",
            peerPlayerId,
            classId.c_str()
        );
        return;
    }

    FeatureLockGuard lock;
    const auto activeIt = g_hostPeerTestDrives.find(peerPlayerId);
    if (activeIt != g_hostPeerTestDrives.end()) {
        if (!g_lastWorldGame || IsMachinePresent(g_lastWorldGame, activeIt->second.machineIdx)) {
            g_hostPendingPeerTestDrives.erase(peerPlayerId);
            RecordHostDeniedPeerTestDriveLocked(peerPlayerId, classId, now);
            dtme::log::Warn(
                "Host rejected peer Test Drive START (player_id=%d, class='%s'): peer already has active Test Drive",
                peerPlayerId,
                classId.c_str()
            );
            return;
        }
        g_hostPeerTestDrives.erase(activeIt);
    }
    HostPendingPeerTestDrive pending{};
    pending.classId = classId;
    pending.receivedQpc = now;
    g_hostPendingPeerTestDrives[peerPlayerId] = std::move(pending);
    dtme::log::Info(
        "Host recorded pending peer Test Drive START (player_id=%d, class='%s')",
        peerPlayerId,
        classId.c_str()
    );
}

void OnHostPeerDropped(void* game, int32_t peerPlayerId) {
    if (!g_featuresInstalled || peerPlayerId < 0) {
        return;
    }

    void* targetGame = game;
    HostActivePeerTestDrive activeTd{};
    bool hadActive = false;
    {
        FeatureLockGuard lock;
        g_hostPendingPeerTestDrives.erase(peerPlayerId);
        g_hostDeniedPeerTestDrives.erase(peerPlayerId);
        const auto it = g_hostPeerTestDrives.find(peerPlayerId);
        if (it != g_hostPeerTestDrives.end()) {
            activeTd = it->second;
            g_hostPeerTestDrives.erase(it);
            hadActive = true;
        }
        if (!targetGame) {
            targetGame = g_lastWorldGame;
        }
    }

    if (hadActive && targetGame && IsMachinePresent(targetGame, activeTd.machineIdx)) {
        ForceDespawnMachine(targetGame, activeTd.machineIdx, peerPlayerId, activeTd.classId, /*broadcastMp=*/true);
        dtme::log::Info(
            "Host force-despawned Test Drive of dropped peer (player_id=%d, idx=%d, class='%s')",
            peerPlayerId,
            activeTd.machineIdx,
            activeTd.classId.c_str()
        );
    }
}

void OnClientDisconnectedFromHost() {
    FeatureLockGuard lock;
    const bool hadAny = g_localTestDrive.active || g_pendingTestDrive.active || g_pendingCoopBuy.active;
    g_localTestDrive = LocalTestDriveState{};
    g_pendingTestDrive = PendingTestDriveState{};
    g_pendingCoopBuy = PendingCoopBuy{};
    g_sellConfirm = SellConfirmState{};
    if (hadAny) {
        dtme::log::Info("Cleared local Test Drive / pending co-op state after disconnect from host");
    }
}

bool IsInstalled() {
    return g_featuresInstalled;
}

} // namespace dtme::features
