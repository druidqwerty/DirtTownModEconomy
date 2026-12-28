#include "hooks.h"
#include "aob.h"
#include "config.h"
#include "economy_features.h"
#include "logger.h"
#include "sync_codec.h"

#include <MinHook.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dtme::hooks {
namespace {

// Exact MinGW GCC x64 / libstdc++ ABI layouts for dirttown.exe staging5 (0.2.0 d92831bb5c11, build 20263610013)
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

struct Shop {
    void* data;
    size_t count;
    size_t capacity;
};
static_assert(sizeof(Shop) == 24, "Shop must be 24 bytes");

struct ShopEntry {
    LibstdcxxString id;       // +0x00 (32 B)
    LibstdcxxString tagline;  // +0x20 (32 B)
    float price;              // +0x40 (4 B)
    uint32_t _pad;            // +0x44 (4 B)
};
static_assert(sizeof(ShopEntry) == 0x48, "ShopEntry must be 72 bytes");
static_assert(offsetof(ShopEntry, id) == 0x00, "ShopEntry::id offset");
static_assert(offsetof(ShopEntry, tagline) == 0x20, "ShopEntry::tagline offset");
static_assert(offsetof(ShopEntry, price) == 0x40, "ShopEntry::price offset");

struct LibstdcxxByteVec {
    uint8_t* data;
    size_t size;
    size_t cap;
};
static_assert(sizeof(LibstdcxxByteVec) == 24, "LibstdcxxByteVec must be 24 bytes");
static_assert(offsetof(LibstdcxxByteVec, data) == 0x00, "LibstdcxxByteVec::data offset");
static_assert(offsetof(LibstdcxxByteVec, size) == 0x08, "LibstdcxxByteVec::size offset");
static_assert(offsetof(LibstdcxxByteVec, cap) == 0x10, "LibstdcxxByteVec::cap offset");

constexpr size_t kNetSessionPeersDataOff  = 0x1460; // void**
constexpr size_t kNetSessionPeersCountOff = 0x1468; // size_t
constexpr size_t kNetSessionIsHostOff     = 0x1BA4; // uint8_t
constexpr size_t kMaxSessionPeersScan     = 64;

constexpr size_t kPeerLinkOff             = 0x00;   // void*
constexpr size_t kPeerPlayerIdOff         = 0x08;   // int32_t
constexpr size_t kPeerIsHostPeerOff       = 0x0C;   // uint8_t

constexpr size_t kLinkVtblSendOff         = 0x10;   // void(__fastcall*)(void*, uint8_t, const uint8_t*, uint32_t)
constexpr size_t kLinkVtblIsOpenOff       = 0x30;   // bool(__fastcall*)(void*)
static_assert((kLinkVtblSendOff % sizeof(void*)) == 0, "kLinkVtblSendOff must be pointer-aligned");
static_assert((kLinkVtblIsOpenOff % sizeof(void*)) == 0, "kLinkVtblIsOpenOff must be pointer-aligned");

using FnIsOwned          = bool(__fastcall*)(void* self, const LibstdcxxStringView* id);
using FnFindShopEntry    = const void*(__fastcall*)(const LibstdcxxStringView* id);
using FnLoadShop         = Shop*(__fastcall*)();
using FnParseShop        = Shop*(__fastcall*)(Shop* sretOut, const LibstdcxxString* text);
using FnShopDtor         = void(__fastcall*)();
using FnStationItems     = StationItemSpan*(__fastcall*)(StationItemSpan* out);
using FnGetModRegistry   = void*(__fastcall*)();
using FnFindModItem      = const void*(__fastcall*)(void* reg, const LibstdcxxStringView* id);
using FnGetModGen        = uint64_t(__fastcall*)();
using FnSerializeHello   = void(__fastcall*)(void* msg, void* outBuf);
using FnDeserializeHello = bool(__fastcall*)(const uint8_t* data, size_t len, void* out);
using FnCheckDataStamp   = LibstdcxxString*(__fastcall*)(LibstdcxxString* sretOut, uint64_t joinerStamp, uint64_t hostStamp);
using FnGameOperatorNew  = void*(__fastcall*)(size_t size);
using FnHandleNetMessage = void(__fastcall*)(void* session, void* world, void* peer, const LibstdcxxByteVec* frame);
using FnSerializeWelcome = void(__fastcall*)(const void* msg, void* outBuf);
using FnNetSessionDtor   = void(__fastcall*)(void* session);
using FnNetSessionLeave  = void(__fastcall*)(void* session, double flushSec);
using FnNetPeerDrop      = void(__fastcall*)(void* session, void* world, size_t peerIdx);
using FnLinkSend         = void(__fastcall*)(void* link, uint8_t ch, const uint8_t* data, uint32_t len);
using FnLinkIsOpen       = bool(__fastcall*)(void* link);

INIT_ONCE g_shopLockOnce = INIT_ONCE_STATIC_INIT;
CRITICAL_SECTION g_shopLock{};

BOOL CALLBACK InitShopLockOnce(PINIT_ONCE /*initOnce*/, PVOID /*param*/, PVOID* /*context*/) {
    InitializeCriticalSection(&g_shopLock);
    return TRUE;
}

CRITICAL_SECTION* GetShopLock() {
    InitOnceExecuteOnce(&g_shopLockOnce, InitShopLockOnce, nullptr, nullptr);
    return &g_shopLock;
}

struct ShopLockGuard {
    CRITICAL_SECTION* cs;
    ShopLockGuard() : cs(GetShopLock()) { EnterCriticalSection(cs); }
    ~ShopLockGuard() { LeaveCriticalSection(cs); }
    ShopLockGuard(const ShopLockGuard&) = delete;
    ShopLockGuard& operator=(const ShopLockGuard&) = delete;
};

std::atomic<bool> g_shopInitialized{false};
std::atomic<uint64_t> g_lastModGen{0};
std::atomic<bool> g_localEconomyEnabled{false};
std::atomic<bool> g_requireModInCoop{true};
std::atomic<uint64_t> g_syncConfigGen{0};
std::atomic<uint64_t> g_lastSyncConfigGen{0};
std::atomic<bool> g_hasHostSyncActive{false};
std::atomic<bool> g_hostSupportsTestDriveProto{false};
std::atomic<uint8_t> g_hostSyncProtoVer{0};
void* g_clientNetSession = nullptr;
void* g_hostNetSession = nullptr;
std::unordered_set<int32_t> g_hostModdedPeerIds;

constexpr size_t   kHelloTickrateOffset = 0x40;
constexpr uint16_t kCoopTagMask         = 0xFC00u;
constexpr uint16_t kCoopTagValue        = 0xA400u;
constexpr uint16_t kCoopTickrateMask    = 0x03FFu;
static_assert((kCoopTagValue & kCoopTagMask) == kCoopTagValue, "kCoopTagValue must fit inside kCoopTagMask");
static_assert(static_cast<unsigned>(kCoopTagMask ^ kCoopTickrateMask) == 0xFFFFu,
              "kCoopTagMask and kCoopTickrateMask must partition uint16_t");

constexpr char kCoopRejectMsg[] =
    "Host requires Dirt Town: Mod Economy (Workshop #3862247526) / "
    "Хост требует Dirt Town: Mod Economy (Workshop #3862247526)";
constexpr size_t kCoopRejectMsgLen = sizeof(kCoopRejectMsg) - 1;
static_assert(kCoopRejectMsgLen > 15 && kCoopRejectMsgLen <= 256,
              "kCoopRejectMsg must exceed SSO and fit turn_away 256-byte limit");

constexpr char kCoopRejectFallback[] = "Mod Economy req";
constexpr size_t kCoopRejectFallbackLen = sizeof(kCoopRejectFallback) - 1;
static_assert(kCoopRejectFallbackLen == 15,
              "kCoopRejectFallback must be 15 bytes to fit libstdc++ SSO buffer");

bool g_capturedVanilla = false;
std::string g_vanillaShopToml;
std::unordered_set<std::string> g_vanillaShopSections;
Config g_config;
Config g_baseConfig;
std::unordered_map<std::string, ItemPriceRule> g_localItemOverrides;
ConfigHealth g_configHealth{};
std::vector<AutoPricedItemInfo> g_lastAutoPricedItems;
size_t g_lastExplicitShopCount = 0;
size_t g_lastSkippedFreeCount = 0;
bool g_hasHostSyncConfig = false;
dtme::sync::HostSyncPayload g_hostSyncPayload{};
std::wstring g_dllDir;

ResolvedTargets g_targets{};
Shop* g_shopSingleton = nullptr;

FnIsOwned          g_origIsOwned          = nullptr;
FnLoadShop         g_origLoadShop         = nullptr;
FnParseShop        g_origParseShop        = nullptr;
FnFindShopEntry    g_findShopEntry        = nullptr;
FnShopDtor         g_shopDtor             = nullptr;
FnStationItems     g_stationItems         = nullptr;
FnGetModRegistry   g_getModRegistry       = nullptr;
FnFindModItem      g_findModItem          = nullptr;
FnGetModGen        g_getModGen            = nullptr;
FnSerializeHello   g_origSerializeHello   = nullptr;
FnDeserializeHello g_origDeserializeHello = nullptr;
FnCheckDataStamp   g_origCheckDataStamp   = nullptr;
FnGameOperatorNew  g_gameOpNew            = nullptr;
FnHandleNetMessage g_origHandleNetMessage = nullptr;
FnSerializeWelcome g_origSerializeWelcome = nullptr;
FnNetSessionDtor   g_origNetSessionDtor   = nullptr;
FnNetSessionLeave  g_origNetSessionLeave  = nullptr;
FnNetPeerDrop      g_origNetPeerDrop      = nullptr;

uint8_t g_origTailBytes[4]{};
bool g_tailPatched = false;
bool g_mhInitialized = false;
bool g_installed = false;

thread_local bool t_captureVanilla = false;
thread_local bool t_inRebuildShop = false;
thread_local bool t_lastJoinerHasMod = false;
thread_local bool t_joinerHasModForWelcome = false;
thread_local bool t_welcomeSerialized = false;

std::string_view TrimAsciiView(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t' || sv[start] == '\r' || sv[start] == '\n')) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && (sv[end - 1] == ' ' || sv[end - 1] == '\t' || sv[end - 1] == '\r' || sv[end - 1] == '\n')) {
        --end;
    }
    return sv.substr(start, end - start);
}

bool ParseFirstTomlKeySegment(std::string_view expr, std::string& outKey) {
    outKey.clear();
    expr = TrimAsciiView(expr);
    if (expr.empty()) {
        return false;
    }

    if (expr.front() == '"') {
        std::string key;
        size_t i = 1;
        while (i < expr.size()) {
            const char c = expr[i];
            if (c == '\\') {
                if (i + 1 >= expr.size()) {
                    return false;
                }
                const char esc = expr[i + 1];
                switch (esc) {
                    case '\\': key.push_back('\\'); break;
                    case '"':  key.push_back('"');  break;
                    case 'n':  key.push_back('\n'); break;
                    case 'r':  key.push_back('\r'); break;
                    case 't':  key.push_back('\t'); break;
                    default:   key.push_back(esc);  break;
                }
                i += 2;
                continue;
            }
            if (c == '"') {
                outKey = std::move(key);
                return !outKey.empty();
            }
            key.push_back(c);
            ++i;
        }
        return false;
    }

    if (expr.front() == '\'') {
        const size_t closePos = expr.find('\'', 1);
        if (closePos == std::string_view::npos || closePos <= 1) {
            return false;
        }
        outKey.assign(expr.substr(1, closePos - 1));
        return !outKey.empty();
    }

    size_t end = 0;
    while (end < expr.size() && expr[end] != '.' && expr[end] != ' ' && expr[end] != '\t') {
        ++end;
    }
    if (end == 0) {
        return false;
    }
    outKey.assign(expr.substr(0, end));
    return true;
}

std::string_view StripTomlLineComment(std::string_view line) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inBasic) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inBasic = false;
            }
        } else if (inLiteral) {
            if (c == '\'') {
                inLiteral = false;
            }
        } else {
            if (c == '"') {
                inBasic = true;
            } else if (c == '\'') {
                inLiteral = true;
            } else if (c == '#') {
                return line.substr(0, i);
            }
        }
    }
    return line;
}

bool IsBareTomlKey(std::string_view sv) {
    if (sv.empty()) {
        return false;
    }
    for (char c : sv) {
        const bool ok = (c >= 'a' && c <= 'z') ||
                        (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') ||
                        c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string FormatRecoveredPrice(float price) {
    const double d = (price == 0.0f) ? 0.0 : static_cast<double>(price);
    char buf[96]{};
    const double rounded = std::round(d);
    if (std::fabs(d - rounded) < 1e-4) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.1f", rounded);
    } else {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.2f", d);
    }
    return std::string(buf);
}

struct TomlScanState {
    bool inMultilineBasic = false;
    bool inMultilineLiteral = false;
    int bracketDepth = 0;
    int braceDepth = 0;
};

void AdvanceTomlValueState(std::string_view sv, TomlScanState& st) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;

    size_t i = 0;
    while (i < sv.size()) {
        const char c = sv[i];
        if (st.inMultilineBasic) {
            if (c == '\\') {
                i += (i + 1 < sv.size()) ? 2 : 1;
                continue;
            }
            if (c == '"' && i + 2 < sv.size() && sv[i + 1] == '"' && sv[i + 2] == '"') {
                size_t run = 3;
                while (run < 5 && i + run < sv.size() && sv[i + run] == '"') {
                    ++run;
                }
                st.inMultilineBasic = false;
                i += run;
                continue;
            }
            ++i;
            continue;
        }
        if (st.inMultilineLiteral) {
            if (c == '\'' && i + 2 < sv.size() && sv[i + 1] == '\'' && sv[i + 2] == '\'') {
                size_t run = 3;
                while (run < 5 && i + run < sv.size() && sv[i + run] == '\'') {
                    ++run;
                }
                st.inMultilineLiteral = false;
                i += run;
                continue;
            }
            ++i;
            continue;
        }
        if (inBasic) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inBasic = false;
            }
            ++i;
            continue;
        }
        if (inLiteral) {
            if (c == '\'') {
                inLiteral = false;
            }
            ++i;
            continue;
        }

        if (c == '#') {
            break;
        }
        if (c == '"') {
            if (i + 2 < sv.size() && sv[i + 1] == '"' && sv[i + 2] == '"') {
                st.inMultilineBasic = true;
                i += 3;
                continue;
            }
            inBasic = true;
            ++i;
            continue;
        }
        if (c == '\'') {
            if (i + 2 < sv.size() && sv[i + 1] == '\'' && sv[i + 2] == '\'') {
                st.inMultilineLiteral = true;
                i += 3;
                continue;
            }
            inLiteral = true;
            ++i;
            continue;
        }
        if (c == '[') {
            ++st.bracketDepth;
        } else if (c == ']') {
            if (st.bracketDepth > 0) {
                --st.bracketDepth;
            }
        } else if (c == '{') {
            ++st.braceDepth;
        } else if (c == '}') {
            if (st.braceDepth > 0) {
                --st.braceDepth;
            }
        }
        ++i;
    }
}

size_t FindTomlEqualsOutsideQuotes(std::string_view sv) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;
    for (size_t i = 0; i < sv.size(); ++i) {
        const char c = sv[i];
        if (inBasic) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inBasic = false;
            }
        } else if (inLiteral) {
            if (c == '\'') {
                inLiteral = false;
            }
        } else {
            if (c == '"') {
                inBasic = true;
            } else if (c == '\'') {
                inLiteral = true;
            } else if (c == '#') {
                return std::string_view::npos;
            } else if (c == '=') {
                return i;
            }
        }
    }
    return std::string_view::npos;
}

void ExtractRootTomlSections(const std::string& tomlText, std::unordered_set<std::string>& outSections) {
    outSections.clear();
    std::string_view view(tomlText);
    if (view.size() >= 3 &&
        static_cast<unsigned char>(view[0]) == 0xEF &&
        static_cast<unsigned char>(view[1]) == 0xBB &&
        static_cast<unsigned char>(view[2]) == 0xBF) {
        view.remove_prefix(3);
    }

    bool inRootTable = true;
    TomlScanState scanState{};
    size_t pos = 0;
    while (pos <= view.size()) {
        const size_t nl = view.find('\n', pos);
        const std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        const bool atStatementStart = !scanState.inMultilineBasic &&
                                      !scanState.inMultilineLiteral &&
                                      scanState.bracketDepth == 0 &&
                                      scanState.braceDepth == 0;

        if (!atStatementStart) {
            AdvanceTomlValueState(rawLine, scanState);
        } else {
            const std::string_view trimmedRaw = TrimAsciiView(rawLine);
            if (!trimmedRaw.empty() && trimmedRaw.front() != '#') {
                if (trimmedRaw.front() == '[') {
                    const std::string_view headerLine = TrimAsciiView(StripTomlLineComment(trimmedRaw));
                    inRootTable = false;
                    std::string_view inner;
                    if (headerLine.size() >= 4 && headerLine[1] == '[' &&
                        headerLine[headerLine.size() - 2] == ']' && headerLine.back() == ']') {
                        inner = headerLine.substr(2, headerLine.size() - 4);
                    } else if (headerLine.size() >= 3 && headerLine.back() == ']') {
                        inner = headerLine.substr(1, headerLine.size() - 2);
                    }
                    std::string rootName;
                    if (!inner.empty() && ParseFirstTomlKeySegment(inner, rootName)) {
                        outSections.insert(std::move(rootName));
                    }
                } else {
                    const size_t eq = FindTomlEqualsOutsideQuotes(trimmedRaw);
                    if (eq != std::string_view::npos && eq > 0) {
                        if (inRootTable) {
                            std::string rootKey;
                            if (ParseFirstTomlKeySegment(trimmedRaw.substr(0, eq), rootKey)) {
                                outSections.insert(std::move(rootKey));
                            }
                        }
                        AdvanceTomlValueState(trimmedRaw.substr(eq + 1), scanState);
                    } else {
                        AdvanceTomlValueState(trimmedRaw, scanState);
                    }
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
}

void BuildCombinedShopToml(const std::string& vanilla, const std::string& modAppend, std::string& combinedOut) {
    combinedOut.clear();
    const size_t wantCap = (std::max)(static_cast<size_t>(32), vanilla.size() + modAppend.size() + 4);
    combinedOut.reserve(wantCap);
    combinedOut.append(vanilla);
    if (!modAppend.empty()) {
        if (!combinedOut.empty() && combinedOut.back() != '\n') {
            combinedOut.push_back('\n');
        }
        combinedOut.append(modAppend);
    }
}

LibstdcxxString MakeLibstdcxxFacade(std::string& backing) {
    // Ensure heap backing (capacity >= 16) so facade._M_p != facade._M_buf.
    if (backing.capacity() < 16) {
        backing.reserve(32);
    }
    LibstdcxxString facade{};
    facade._M_p = backing.data();
    facade._M_len = backing.size();
    facade._M_cap = backing.capacity();
    return facade;
}

BuiltShopAppend BuildCurrentModShopTomlLocked(const Config& cfg) {
    BuiltShopAppend empty{};
    if (!g_stationItems || !g_getModRegistry || !g_findModItem) {
        return empty;
    }

    void* reg = g_getModRegistry();
    if (!reg) {
        dtme::log::Debug("BuildCurrentModShopToml: mod registry is null");
        return empty;
    }

    StationItemSpan span{};
    g_stationItems(&span);
    if (!span.data || span.count == 0) {
        dtme::log::Debug("BuildCurrentModShopToml: station_items returned empty span");
        return empty;
    }

    std::vector<StationItemInfo> modItems;
    modItems.reserve(span.count);
    std::unordered_set<std::string> seenIds;
    seenIds.reserve(span.count);

    for (size_t i = 0; i < span.count; ++i) {
        const StationItem& si = span.data[i];
        if (!si.id || si.id[0] == '\0') {
            continue;
        }
        const size_t idLen = std::strlen(si.id);
        if (idLen == 0 || idLen > 256) {
            continue;
        }

        LibstdcxxStringView sv{ idLen, si.id };
        if (!g_findModItem(reg, &sv)) {
            continue;
        }

        std::string idStr(si.id, idLen);
        if (g_vanillaShopSections.find(idStr) != g_vanillaShopSections.end()) {
            dtme::log::Warn(
                "Skipping mod item '%s': collides with existing root section/key in vanilla shop.toml",
                idStr.c_str()
            );
            continue;
        }
        if (!seenIds.insert(idStr).second) {
            dtme::log::Debug("Skipping duplicate mod item '%s' in station_items", idStr.c_str());
            continue;
        }

        StationItemInfo info{};
        info.id = std::move(idStr);
        info.display_name = (si.display_name && si.display_name[0] != '\0')
            ? std::string(si.display_name)
            : info.id;
        info.cat = si.cat;
        modItems.push_back(std::move(info));
    }

    std::vector<std::string> unlistedIds;
    if (cfg.settings.auto_price_unlisted) {
        for (const StationItemInfo& m : modItems) {
            if (!IsValidItemId(m.id)) {
                continue;
            }
            const auto it = cfg.items.find(m.id);
            const bool needsAutoPrice = (it == cfg.items.end()) ||
                                        (!it->second.free && !it->second.has_price);
            if (needsAutoPrice) {
                unlistedIds.push_back(m.id);
            }
        }
    }

    std::unordered_map<std::string, std::string> unlistedTomlMap;
    if (!unlistedIds.empty()) {
        unlistedTomlMap = ScanUnlistedModItemTomls(unlistedIds);
    }

    const bool useRussian = ShouldUseRussian(cfg.settings);
    dtme::log::Debug(
        "BuildCurrentModShopToml: total_station=%zu, mod_items=%zu, unlisted=%zu (tomls_found=%zu), use_ru=%d",
        span.count,
        modItems.size(),
        unlistedIds.size(),
        unlistedTomlMap.size(),
        useRussian ? 1 : 0
    );

    BuiltShopAppend built = BuildModShopToml(
        cfg,
        modItems,
        useRussian,
        unlistedIds.empty() ? nullptr : &unlistedTomlMap
    );
    g_lastAutoPricedItems = built.auto_priced_items;
    g_lastExplicitShopCount = built.explicit_count;
    g_lastSkippedFreeCount = built.skipped_free_count;
    return built;
}

bool RecoverVanillaShopFromSingletonLocked(const Shop* s) {
    if (!s || !s->data || s->count == 0 || s->count > 4096) {
        return false;
    }

    const auto* entries = static_cast<const ShopEntry*>(s->data);
    std::string rebuilt;
    rebuilt.reserve(s->count * 96);
    std::unordered_set<std::string> sections;
    sections.reserve(s->count);

    for (size_t i = 0; i < s->count; ++i) {
        const ShopEntry& e = entries[i];
        if (!e.id._M_p || e.id._M_len == 0 || e.id._M_len > 256) {
            dtme::log::Warn(
                "RecoverVanillaShop: invalid entry[%zu] id (ptr=%p, len=%zu)",
                i,
                static_cast<const void*>(e.id._M_p),
                e.id._M_len
            );
            return false;
        }
        if (!e.tagline._M_p || e.tagline._M_len > 4096) {
            dtme::log::Warn(
                "RecoverVanillaShop: invalid entry[%zu] tagline (ptr=%p, len=%zu)",
                i,
                static_cast<const void*>(e.tagline._M_p),
                e.tagline._M_len
            );
            return false;
        }
        if (!std::isfinite(e.price) || e.price < 0.0f) {
            dtme::log::Warn(
                "RecoverVanillaShop: invalid entry[%zu] price (%.3f)",
                i,
                static_cast<double>(e.price)
            );
            return false;
        }

        std::string idStr(e.id._M_p, e.id._M_len);
        std::string tagStr(e.tagline._M_p, e.tagline._M_len);

        if (!rebuilt.empty()) {
            rebuilt.push_back('\n');
        }
        if (IsBareTomlKey(idStr)) {
            rebuilt.push_back('[');
            rebuilt.append(idStr);
            rebuilt.append("]\n");
        } else {
            rebuilt.append("[\"");
            rebuilt.append(EscapeTomlString(idStr));
            rebuilt.append("\"]\n");
        }
        rebuilt.append("price = ");
        rebuilt.append(FormatRecoveredPrice(e.price));
        rebuilt.append("\ntagline = \"");
        rebuilt.append(EscapeTomlString(tagStr));
        rebuilt.append("\"\n");

        sections.insert(std::move(idStr));
    }

    g_vanillaShopToml = std::move(rebuilt);
    g_vanillaShopSections = std::move(sections);
    dtme::log::Debug("Indexed %zu recovered vanilla shop sections", g_vanillaShopSections.size());
    return true;
}

Config GetEffectiveConfigLocked() {
    if (g_hasHostSyncConfig) {
        return dtme::sync::MergeHostSyncConfig(g_config, g_hostSyncPayload);
    }
    return g_config;
}

void ClearHostSyncConfig(const char* reason) {
    bool cleared = false;
    uint64_t newGen = 0;
    {
        ShopLockGuard lock;
        g_clientNetSession = nullptr;
        g_hostSupportsTestDriveProto.store(false, std::memory_order_release);
        g_hostSyncProtoVer.store(0, std::memory_order_release);
        if (g_hasHostSyncConfig) {
            g_hasHostSyncConfig = false;
            g_hasHostSyncActive.store(false, std::memory_order_release);
            g_hostSyncPayload = dtme::sync::HostSyncPayload{};
            newGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
            cleared = true;
        }
    }
    if (cleared) {
        dtme::log::Info(
            "Co-op host sync config cleared (%s, gen=%llu); restoring local economy settings",
            reason ? reason : "unspecified",
            static_cast<unsigned long long>(newGen)
        );
    }
}

Config GetEffectiveConfigSnapshot() {
    ShopLockGuard lock;
    return GetEffectiveConfigLocked();
}

Config GetBaseConfigSnapshot() {
    ShopLockGuard lock;
    return g_baseConfig;
}

Config GetLocalConfigSnapshot() {
    ShopLockGuard lock;
    return g_config;
}

std::unordered_map<std::string, ItemPriceRule> GetLocalItemOverridesSnapshot() {
    ShopLockGuard lock;
    return g_localItemOverrides;
}

void ClearHostSessionStateLocked() {
    g_hostNetSession = nullptr;
    g_hostModdedPeerIds.clear();
}

size_t BroadcastHostSyncToModdedPeers() {
    void* session = nullptr;
    std::unordered_set<int32_t> moddedPeers;
    std::vector<uint8_t> pkt;
    size_t itemCount = 0;
    {
        ShopLockGuard lock;
        if (g_hasHostSyncConfig || !g_hostNetSession || g_hostModdedPeerIds.empty()) {
            return 0;
        }
        session = g_hostNetSession;
        if (*(reinterpret_cast<const uint8_t*>(session) + kNetSessionIsHostOff) == 0) {
            ClearHostSessionStateLocked();
            return 0;
        }
        moddedPeers = g_hostModdedPeerIds;
        pkt = dtme::sync::EncodeHostSyncPacket(g_config);
        itemCount = g_config.items.size();
    }

    if (pkt.empty() || pkt.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return 0;
    }

    // Call SteamLink::is_open/send strictly outside g_shopLock to prevent lock reentrancy
    const auto* sessionBytes = static_cast<const uint8_t*>(session);
    void* const* peersData = nullptr;
    size_t peersCount = 0;
    std::memcpy(&peersData, sessionBytes + kNetSessionPeersDataOff, sizeof(peersData));
    std::memcpy(&peersCount, sessionBytes + kNetSessionPeersCountOff, sizeof(peersCount));
    if (!peersData || peersCount == 0 || peersCount > kMaxSessionPeersScan) {
        return 0;
    }

    size_t sent = 0;
    for (size_t i = 0; i < peersCount; ++i) {
        void* peer = peersData[i];
        if (!peer) {
            continue;
        }
        int32_t peerPid = -1;
        std::memcpy(&peerPid, static_cast<const uint8_t*>(peer) + kPeerPlayerIdOff, sizeof(peerPid));
        if (moddedPeers.find(peerPid) == moddedPeers.end()) {
            continue;
        }
        void* link = nullptr;
        std::memcpy(&link, static_cast<const uint8_t*>(peer) + kPeerLinkOff, sizeof(link));
        if (!link) {
            continue;
        }
        void* const* vtbl = nullptr;
        std::memcpy(&vtbl, link, sizeof(vtbl));
        if (!vtbl) {
            continue;
        }
        const auto fnIsOpen = reinterpret_cast<FnLinkIsOpen>(vtbl[kLinkVtblIsOpenOff / sizeof(void*)]);
        const auto fnSend   = reinterpret_cast<FnLinkSend>(vtbl[kLinkVtblSendOff / sizeof(void*)]);
        if (!fnIsOpen || !fnSend || !fnIsOpen(link)) {
            continue;
        }
        fnSend(link, 0, pkt.data(), static_cast<uint32_t>(pkt.size()));
        ++sent;
    }
    if (sent > 0) {
        dtme::log::Info(
            "Live co-op sync broadcast sent to %zu modded peer(s) (%zu bytes, %zu item rules)",
            sent,
            pkt.size(),
            itemCount
        );
    }
    return sent;
}

void RebuildShopLocked(uint64_t gen, bool reloadConfig, const char* reason);

bool ApplyAndSaveLocalConfigCallback(
    const Settings& newSettings,
    const std::unordered_map<std::string, ItemPriceRule>& localItemOverrides,
    size_t* broadcastCountOut,
    std::string* errOut
) {
    if (broadcastCountOut) {
        *broadcastCountOut = 0;
    }
    if (errOut) {
        errOut->clear();
    }

    {
        ShopLockGuard lock;
        Settings toSave = newSettings;
        std::unordered_map<std::string, ItemPriceRule> overridesToSave = localItemOverrides;

        // Co-op client safety: never allow editing host-synced economy numbers; only persist language/debug locally
        if (g_hasHostSyncConfig) {
            toSave = g_config.settings;
            toSave.language = newSettings.language;
            toSave.debug_log = newSettings.debug_log;
            overridesToSave = g_localItemOverrides;
        }

        if (!SaveLocalOverridesAtomic(g_dllDir, toSave, overridesToSave, errOut)) {
            return false;
        }

        const uint64_t modGen = g_getModGen ? g_getModGen() : g_lastModGen.load(std::memory_order_acquire);
        RebuildShopLocked(modGen, true, "in-game settings apply");
        const uint64_t syncGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
    }

    const size_t sent = BroadcastHostSyncToModdedPeers();
    if (broadcastCountOut) {
        *broadcastCountOut = sent;
    }
    return true;
}

bool ReloadConfigFromDiskCallback(size_t* broadcastCountOut, std::string* errOut) {
    if (broadcastCountOut) {
        *broadcastCountOut = 0;
    }
    if (errOut) {
        errOut->clear();
    }
    bool ok = false;
    {
        ShopLockGuard lock;
        const uint64_t modGen = g_getModGen ? g_getModGen() : g_lastModGen.load(std::memory_order_acquire);
        RebuildShopLocked(modGen, true, "manual hot-reload");
        const uint64_t syncGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
        ok = !g_configHealth.HasAnyIssue();
    }

    const size_t sent = BroadcastHostSyncToModdedPeers();
    if (broadcastCountOut) {
        *broadcastCountOut = sent;
    }
    return ok;
}

bool RestoreConfigBackupCallback(bool localFile, size_t* broadcastCountOut, std::string* errOut) {
    if (broadcastCountOut) {
        *broadcastCountOut = 0;
    }
    if (errOut) {
        errOut->clear();
    }
    {
        ShopLockGuard lock;
        if (!RestoreConfigFromBackup(g_dllDir, localFile, errOut)) {
            return false;
        }
        const uint64_t modGen = g_getModGen ? g_getModGen() : g_lastModGen.load(std::memory_order_acquire);
        RebuildShopLocked(modGen, true, localFile ? "restore local backup" : "restore main backup");
        const uint64_t syncGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
    }

    const size_t sent = BroadcastHostSyncToModdedPeers();
    if (broadcastCountOut) {
        *broadcastCountOut = sent;
    }
    return true;
}

bool ResetLocalConfigCallback(size_t* broadcastCountOut, std::string* errOut) {
    if (broadcastCountOut) {
        *broadcastCountOut = 0;
    }
    if (errOut) {
        errOut->clear();
    }
    {
        ShopLockGuard lock;
        if (!ResetLocalOverrides(g_dllDir, errOut)) {
            return false;
        }
        const uint64_t modGen = g_getModGen ? g_getModGen() : g_lastModGen.load(std::memory_order_acquire);
        RebuildShopLocked(modGen, true, "reset local overrides");
        const uint64_t syncGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
    }

    const size_t sent = BroadcastHostSyncToModdedPeers();
    if (broadcastCountOut) {
        *broadcastCountOut = sent;
    }
    return true;
}

bool ExportAutoPricedDraftCallback(std::string* errOut) {
    std::wstring dir;
    std::vector<AutoPricedItemInfo> items;
    {
        ShopLockGuard lock;
        dir = g_dllDir;
        items = g_lastAutoPricedItems;
    }
    return ExportAutoPricedDraftFile(dir, items, errOut);
}

dtme::features::RuntimeStatusSnapshot GetRuntimeStatusSnapshot() {
    ShopLockGuard lock;
    dtme::features::RuntimeStatusSnapshot snap{};
    snap.config_health = g_configHealth;
    snap.auto_priced_items = g_lastAutoPricedItems;
    snap.explicit_shop_count = g_lastExplicitShopCount;
    snap.skipped_free_count = g_lastSkippedFreeCount;
    snap.connected_modded_peers = g_hostModdedPeerIds.size();
    snap.mod_gen = g_getModGen ? g_getModGen() : g_lastModGen.load(std::memory_order_acquire);
    snap.host_sync_proto_ver = g_hostSyncProtoVer.load(std::memory_order_acquire);
    snap.coop_targets_resolved = g_targets.coop_targets_resolved;
    snap.coop_sync_targets_resolved = g_targets.coop_sync_targets_resolved;
    snap.features_targets_resolved = g_targets.features_targets_resolved;
    snap.v12_ui_targets_resolved = g_targets.v12_ui_targets_resolved;
    snap.v12_container_targets_resolved = g_targets.v12_container_targets_resolved;
    return snap;
}

bool IsVanillaShopSectionSnapshot(const std::string& id) {
    ShopLockGuard lock;
    return g_vanillaShopSections.find(id) != g_vanillaShopSections.end();
}

bool IsHostSyncActiveSnapshot() {
    return g_hasHostSyncActive.load(std::memory_order_acquire);
}

bool HostSupportsTestDriveProtoSnapshot() {
    return g_hostSupportsTestDriveProto.load(std::memory_order_acquire);
}

bool SendTestDriveNoticeToHost(uint8_t action, const std::string& classId) {
    const std::vector<uint8_t> pkt = dtme::sync::EncodeTestDriveNotice(action, classId);
    if (pkt.empty() || pkt.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return false;
    }

    void* session = nullptr;
    {
        ShopLockGuard lock;
        session = g_clientNetSession;
    }
    if (!session || (*(reinterpret_cast<const uint8_t*>(session) + kNetSessionIsHostOff) != 0)) {
        return false;
    }

    const auto* sessionBytes = static_cast<const uint8_t*>(session);
    void* const* peersData = nullptr;
    size_t peersCount = 0;
    std::memcpy(&peersData, sessionBytes + kNetSessionPeersDataOff, sizeof(peersData));
    std::memcpy(&peersCount, sessionBytes + kNetSessionPeersCountOff, sizeof(peersCount));
    if (!peersData || peersCount == 0 || peersCount > kMaxSessionPeersScan) {
        return false;
    }

    void* hostPeer = nullptr;
    for (size_t i = 0; i < peersCount; ++i) {
        void* p = peersData[i];
        if (p && (*(reinterpret_cast<const uint8_t*>(p) + kPeerIsHostPeerOff) != 0)) {
            hostPeer = p;
            break;
        }
    }
    if (!hostPeer) {
        return false;
    }

    void* link = nullptr;
    std::memcpy(&link, static_cast<const uint8_t*>(hostPeer) + kPeerLinkOff, sizeof(link));
    if (!link) {
        return false;
    }
    void* const* vtbl = nullptr;
    std::memcpy(&vtbl, link, sizeof(vtbl));
    if (!vtbl) {
        return false;
    }
    const auto fnIsOpen = reinterpret_cast<FnLinkIsOpen>(vtbl[kLinkVtblIsOpenOff / sizeof(void*)]);
    const auto fnSend   = reinterpret_cast<FnLinkSend>(vtbl[kLinkVtblSendOff / sizeof(void*)]);
    if (!fnIsOpen || !fnSend || !fnIsOpen(link)) {
        return false;
    }

    fnSend(link, 0, pkt.data(), static_cast<uint32_t>(pkt.size()));
    return true;
}

void RebuildShopLocked(uint64_t gen, bool reloadConfig, const char* reason) {
    if (!g_shopSingleton || !g_origParseShop || !g_shopDtor) {
        return;
    }

    struct RebuildGuard {
        bool prev;
        RebuildGuard() : prev(t_inRebuildShop) { t_inRebuildShop = true; }
        ~RebuildGuard() { t_inRebuildShop = prev; }
    } rebuildGuard;

    if (reloadConfig) {
        Config freshCfg{};
        Config baseCfg{};
        ConfigHealth health{};
        LoadConfigFromDirWithHealth(g_dllDir, freshCfg, &baseCfg, &health);
        dtme::log::SetDebugEnabled(freshCfg.settings.debug_log);
        g_localEconomyEnabled.store(freshCfg.settings.enabled, std::memory_order_release);
        g_requireModInCoop.store(freshCfg.settings.require_mod_in_coop, std::memory_order_release);
        g_config = std::move(freshCfg);
        g_baseConfig = std::move(baseCfg);
        g_configHealth = std::move(health);
        LoadLocalItemOverridesOnly(g_dllDir, g_localItemOverrides);
    }

    const Config effectiveCfg = GetEffectiveConfigLocked();
    BuiltShopAppend built{};
    if (effectiveCfg.settings.enabled) {
        built = BuildCurrentModShopTomlLocked(effectiveCfg);
    } else if (reloadConfig || g_hasHostSyncConfig) {
        dtme::log::Info(
            g_hasHostSyncConfig
                ? "Effective config has enabled=false (from host sync); keeping vanilla shop only"
                : "Config reloaded with enabled=false; keeping vanilla shop only"
        );
    }

    std::string combined;
    BuildCombinedShopToml(g_vanillaShopToml, built.toml_text, combined);
    LibstdcxxString facade = MakeLibstdcxxFacade(combined);

    // Non-destructive parse into a local Shop first (parse_shop is pure wrt sretOut).
    Shop tempShop{};
    g_origParseShop(&tempShop, &facade);

    bool usedVanillaFallback = false;
    if (tempShop.count == 0 && !g_vanillaShopToml.empty()) {
        dtme::log::Error(
            "RebuildShop: parse_shop returned 0 entries for combined TOML (vanilla=%zu B, append=%zu B); "
            "falling back to clean vanilla shop.toml",
            g_vanillaShopToml.size(),
            built.toml_text.size()
        );
        std::string vanillaCopy = g_vanillaShopToml;
        LibstdcxxString vanillaFacade = MakeLibstdcxxFacade(vanillaCopy);
        tempShop = Shop{};
        g_origParseShop(&tempShop, &vanillaFacade);
        usedVanillaFallback = true;
    }

    if (tempShop.count > 0 && tempShop.data != nullptr) {
        g_shopDtor();
        std::memcpy(g_shopSingleton, &tempShop, sizeof(Shop));
        dtme::log::Info(
            "Shop rebuilt (%s): mod_gen=%llu, host_sync=%d, explicit=%zu, auto_priced=%zu, skipped_free=%zu, fallback=%d, total entries=%zu",
            reason ? reason : (reloadConfig ? "mod reload" : "late-attach recovery"),
            static_cast<unsigned long long>(gen),
            g_hasHostSyncConfig ? 1 : 0,
            usedVanillaFallback ? static_cast<size_t>(0) : built.explicit_count,
            usedVanillaFallback ? static_cast<size_t>(0) : built.auto_priced_count,
            usedVanillaFallback ? static_cast<size_t>(0) : built.skipped_free_count,
            usedVanillaFallback ? 1 : 0,
            g_shopSingleton->count
        );
    } else {
        dtme::log::Error(
            "RebuildShop failed: parse_shop produced 0 entries even after vanilla fallback (mod_gen=%llu); "
            "preserving existing Shop singleton (entries=%zu)",
            static_cast<unsigned long long>(gen),
            g_shopSingleton->count
        );
    }
}

Shop* __fastcall Hook_parse_shop(Shop* out, const LibstdcxxString* text) {
    if (t_captureVanilla && text && text->_M_p) {
        t_captureVanilla = false;
        g_vanillaShopToml.assign(text->_M_p, text->_M_len);
        ExtractRootTomlSections(g_vanillaShopToml, g_vanillaShopSections);
        g_capturedVanilla = true;
        dtme::log::Debug("Indexed %zu vanilla shop.toml root sections/keys", g_vanillaShopSections.size());

        const Config effectiveCfg = GetEffectiveConfigLocked();
        BuiltShopAppend built{};
        if (effectiveCfg.settings.enabled) {
            built = BuildCurrentModShopTomlLocked(effectiveCfg);
        }

        std::string combined;
        BuildCombinedShopToml(g_vanillaShopToml, built.toml_text, combined);
        LibstdcxxString facade = MakeLibstdcxxFacade(combined);

        Shop* res = g_origParseShop(out, &facade);
        Shop* target = res ? res : out;
        bool usedVanillaFallback = false;
        if (target && target->count == 0 && !g_vanillaShopToml.empty()) {
            dtme::log::Error(
                "Initial parse_shop returned 0 entries for combined TOML (vanilla=%zu B, append=%zu B); "
                "retrying with clean vanilla shop.toml",
                g_vanillaShopToml.size(),
                built.toml_text.size()
            );
            std::string vanillaCopy = g_vanillaShopToml;
            LibstdcxxString vanillaFacade = MakeLibstdcxxFacade(vanillaCopy);
            res = g_origParseShop(out, &vanillaFacade);
            target = res ? res : out;
            usedVanillaFallback = true;
        }

        const size_t totalEntries = target ? target->count : 0;
        dtme::log::Info(
            "Shop parsed: vanilla=%zu B, host_sync=%d, explicit=%zu, auto_priced=%zu, skipped_free=%zu, append=%zu B, fallback=%d, total Shop entries=%zu",
            g_vanillaShopToml.size(),
            g_hasHostSyncConfig ? 1 : 0,
            usedVanillaFallback ? static_cast<size_t>(0) : built.explicit_count,
            usedVanillaFallback ? static_cast<size_t>(0) : built.auto_priced_count,
            usedVanillaFallback ? static_cast<size_t>(0) : built.skipped_free_count,
            usedVanillaFallback ? static_cast<size_t>(0) : built.toml_text.size(),
            usedVanillaFallback ? 1 : 0,
            totalEntries
        );
        return res;
    }

    return g_origParseShop(out, text);
}

Shop* __fastcall Hook_load_shop() {
    // Lock-free fast path (checks both mod_gen and host sync_gen)
    if (g_shopInitialized.load(std::memory_order_acquire)) {
        const uint64_t gen = g_getModGen();
        const uint64_t syncGen = g_syncConfigGen.load(std::memory_order_acquire);
        if (gen == g_lastModGen.load(std::memory_order_acquire) &&
            syncGen == g_lastSyncConfigGen.load(std::memory_order_acquire)) {
            return g_shopSingleton;
        }
    }

    ShopLockGuard shopLockGuard;
    if (t_inRebuildShop) {
        return g_shopSingleton;
    }

    if (!g_shopInitialized.load(std::memory_order_relaxed)) {
        struct CaptureGuard {
            ~CaptureGuard() { t_captureVanilla = false; }
        } guard;
        t_captureVanilla = true;

        const uint64_t syncGen = g_syncConfigGen.load(std::memory_order_acquire);
        Shop* s = g_origLoadShop();
        const uint64_t gen = g_getModGen();

        if (!g_capturedVanilla) {
            if (RecoverVanillaShopFromSingletonLocked(s)) {
                g_capturedVanilla = true;
                dtme::log::Info(
                    "Recovered vanilla shop from pre-initialized Shop singleton (entries=%zu)",
                    s ? s->count : 0
                );
                RebuildShopLocked(gen, /*reloadConfig=*/false, "late-attach recovery");
            } else {
                dtme::log::Warn(
                    "load_shop returned without triggering parse_shop and singleton recovery failed (entries=%zu)",
                    s ? s->count : 0
                );
            }
        } else {
            dtme::log::Info(
                "Shop initialized (mod_gen=%llu, host_sync=%d, entries=%zu)",
                static_cast<unsigned long long>(gen),
                g_hasHostSyncConfig ? 1 : 0,
                s ? s->count : 0
            );
        }

        g_lastModGen.store(gen, std::memory_order_release);
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
        g_shopInitialized.store(true, std::memory_order_release);
        return s ? s : g_shopSingleton;
    }

    const uint64_t gen = g_getModGen();
    const uint64_t syncGen = g_syncConfigGen.load(std::memory_order_acquire);
    const bool modChanged = (gen != g_lastModGen.load(std::memory_order_relaxed));
    const bool syncChanged = (syncGen != g_lastSyncConfigGen.load(std::memory_order_relaxed));
    if (!modChanged && !syncChanged) {
        return g_shopSingleton;
    }

    if (!g_capturedVanilla) {
        g_lastModGen.store(gen, std::memory_order_release);
        g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
        return g_shopSingleton;
    }

    const char* reason = nullptr;
    if (modChanged && syncChanged) {
        reason = g_hasHostSyncConfig ? "mod reload + host sync" : "mod reload + host sync cleared";
    } else if (modChanged) {
        reason = "mod reload";
    } else {
        reason = g_hasHostSyncConfig ? "host sync" : "host sync cleared";
    }

    // Only reload disk config when mod_gen changed; never wipe g_hostSyncPayload on mod reload.
    RebuildShopLocked(gen, /*reloadConfig=*/modChanged, reason);
    g_lastModGen.store(gen, std::memory_order_release);
    g_lastSyncConfigGen.store(syncGen, std::memory_order_release);
    return g_shopSingleton;
}

bool __fastcall Hook_is_owned(void* self, const LibstdcxxStringView* id) {
    // Real owned_set lookup (the modded-item tail is patched to return false).
    if (g_origIsOwned(self, id)) {
        return true;
    }
    if (!id || !id->ptr || id->len == 0) {
        return false;
    }

    // Never touch unowned vanilla items and never call load_shop for them.
    void* reg = g_getModRegistry();
    if (!reg || !g_findModItem(reg, id)) {
        return false;
    }

    // Mod items with overly long IDs (>256 B) are never emitted to shop.toml;
    // keep them free rather than permanently locking them out.
    if (id->len > 256) {
        return true;
    }

    // Unowned mod item: sold in shop => false (must purchase); not in shop => true (free).
    const bool inShop = (g_findShopEntry(id) != nullptr);
    return !inShop;
}

void AssignLibstdcxxRejection(LibstdcxxString* str, const char* msg, size_t len) {
    if (!str) {
        return;
    }
    if (len > 15 && g_gameOpNew) {
        void* heap = g_gameOpNew(len + 1);
        if (heap) {
            auto* dst = static_cast<char*>(heap);
            std::memcpy(dst, msg, len);
            dst[len] = '\0';
            str->_M_p = dst;
            str->_M_len = len;
            str->_M_cap = len;
            return;
        }
    }

    const size_t fbLen = (len <= 15) ? len : kCoopRejectFallbackLen;
    const char* fbSrc = (len <= 15) ? msg : kCoopRejectFallback;
    std::memcpy(str->_M_buf, fbSrc, fbLen);
    str->_M_buf[fbLen] = '\0';
    str->_M_p = str->_M_buf;
    str->_M_len = fbLen;
}

void __fastcall Hook_serialize_hello(void* msg, void* outBuf) {
    ClearHostSyncConfig("dialing host");
    if (msg && g_localEconomyEnabled.load(std::memory_order_acquire)) {
        auto* hzPtr = reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(msg) + kHelloTickrateOffset);
        struct TickrateTagGuard {
            uint16_t* ptr;
            uint16_t orig;
            explicit TickrateTagGuard(uint16_t* p) : ptr(p), orig(*p) {
                *ptr = static_cast<uint16_t>((orig & kCoopTickrateMask) | kCoopTagValue);
            }
            ~TickrateTagGuard() {
                *ptr = orig;
            }
            TickrateTagGuard(const TickrateTagGuard&) = delete;
            TickrateTagGuard& operator=(const TickrateTagGuard&) = delete;
        } guard(hzPtr);
        g_origSerializeHello(msg, outBuf);
        return;
    }
    g_origSerializeHello(msg, outBuf);
}

bool __fastcall Hook_deserialize_hello(const uint8_t* data, size_t len, void* out) {
    t_lastJoinerHasMod = false;
    t_joinerHasModForWelcome = false;
    const bool ok = g_origDeserializeHello(data, len, out);
    if (ok && out) {
        auto* hzPtr = reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(out) + kHelloTickrateOffset);
        const uint16_t rawHz = *hzPtr;
        if ((rawHz & kCoopTagMask) == kCoopTagValue) {
            t_lastJoinerHasMod = true;
            t_joinerHasModForWelcome = true;
            *hzPtr = static_cast<uint16_t>(rawHz & kCoopTickrateMask);
        }
    }
    return ok;
}

LibstdcxxString* __fastcall Hook_check_data_stamp(
    LibstdcxxString* sretOut,
    uint64_t joinerStamp,
    uint64_t hostStamp
) {
    const bool joinerHasMod = t_lastJoinerHasMod;
    t_lastJoinerHasMod = false;

    LibstdcxxString* res = g_origCheckDataStamp(sretOut, joinerStamp, hostStamp);
    if (res && res->_M_len != 0) {
        t_joinerHasModForWelcome = false;
        return res;
    }

    if (res &&
        g_localEconomyEnabled.load(std::memory_order_acquire) &&
        g_requireModInCoop.load(std::memory_order_acquire)) {
        if (!joinerHasMod) {
            t_joinerHasModForWelcome = false;
            dtme::log::Info(
                "Co-op joiner rejected: Dirt Town Mod Economy required by host (require_mod_in_coop = true)"
            );
            AssignLibstdcxxRejection(res, kCoopRejectMsg, kCoopRejectMsgLen);
        } else {
            dtme::log::Info("Co-op joiner verified: Dirt Town Mod Economy active");
        }
    }

    return res;
}

void __fastcall Hook_serialize_welcome(const void* msg, void* outBuf) {
    t_welcomeSerialized = true;
    g_origSerializeWelcome(msg, outBuf);
}

void __fastcall Hook_net_session_dtor(void* session) {
    {
        ShopLockGuard lock;
        if (g_hostNetSession == session) {
            ClearHostSessionStateLocked();
        }
    }
    ClearHostSyncConfig("session destroyed");
    dtme::features::OnClientDisconnectedFromHost();
    g_origNetSessionDtor(session);
}

void __fastcall Hook_net_session_leave(void* session, double flushSec) {
    {
        ShopLockGuard lock;
        if (g_hostNetSession == session) {
            ClearHostSessionStateLocked();
        }
    }
    ClearHostSyncConfig("session leave");
    dtme::features::OnClientDisconnectedFromHost();
    g_origNetSessionLeave(session, flushSec);
}

void __fastcall Hook_net_peer_drop(void* session, void* world, size_t peerIdx) {
    const bool isHost = session &&
        (*(reinterpret_cast<const uint8_t*>(session) + kNetSessionIsHostOff) != 0);
    bool droppedHostPeer = false;
    int32_t droppedPeerPlayerId = -1;

    if (session) {
        const auto* sessionBytes = static_cast<const uint8_t*>(session);
        void* const* peersData = nullptr;
        size_t peersCount = 0;
        std::memcpy(&peersData, sessionBytes + kNetSessionPeersDataOff, sizeof(peersData));
        std::memcpy(&peersCount, sessionBytes + kNetSessionPeersCountOff, sizeof(peersCount));
        if (peersData != nullptr && peersCount <= kMaxSessionPeersScan && peerIdx < peersCount) {
            void* peer = peersData[peerIdx];
            if (peer) {
                if (!isHost && (*(reinterpret_cast<const uint8_t*>(peer) + kPeerIsHostPeerOff) != 0)) {
                    droppedHostPeer = true;
                } else if (isHost) {
                    std::memcpy(&droppedPeerPlayerId, static_cast<const uint8_t*>(peer) + kPeerPlayerIdOff, sizeof(droppedPeerPlayerId));
                }
            }
        }
    }

    if (droppedHostPeer) {
        ClearHostSyncConfig("host peer disconnected");
        dtme::features::OnClientDisconnectedFromHost();
    }

    g_origNetPeerDrop(session, world, peerIdx);

    if (isHost && droppedPeerPlayerId >= 0) {
        {
            ShopLockGuard lock;
            g_hostModdedPeerIds.erase(droppedPeerPlayerId);
        }
        dtme::features::OnHostPeerDropped(world, droppedPeerPlayerId);
    }
}

void __fastcall Hook_HandleNetMessage(
    void* session,
    void* world,
    void* peer,
    const LibstdcxxByteVec* frame
) {
    const bool isHost = session &&
        (*(reinterpret_cast<const uint8_t*>(session) + kNetSessionIsHostOff) != 0);

    // Defense-in-depth: a host must never keep stale host-synced config from a prior client session.
    if (isHost) {
        {
            ShopLockGuard lock;
            if (g_hostNetSession != session) {
                ClearHostSessionStateLocked();
                g_hostNetSession = session;
            }
        }
        ClearHostSyncConfig("hosting session");
    } else if (session && peer && (*(reinterpret_cast<const uint8_t*>(peer) + kPeerIsHostPeerOff) != 0)) {
        ShopLockGuard lock;
        g_clientNetSession = session;
    }

    // Host receive path: intercept Client -> Host Test Drive notice (opcode 0x7F)
    if (frame && frame->data && frame->size > 0 && frame->data[0] == dtme::sync::kTestDriveOpcode) {
        if (isHost && peer) {
            uint8_t action = 0;
            std::string classId;
            std::string err;
            if (dtme::sync::DecodeTestDriveNotice(frame->data, frame->size, action, classId, &err)) {
                int32_t peerPlayerId = -1;
                std::memcpy(&peerPlayerId, static_cast<const uint8_t*>(peer) + kPeerPlayerIdOff, sizeof(peerPlayerId));
                dtme::features::OnHostReceiveTestDriveNotice(peerPlayerId, action, classId);
            } else {
                dtme::log::Warn(
                    "Co-op Test Drive notice (0x%02X, %zu B) rejected: %s",
                    static_cast<unsigned>(dtme::sync::kTestDriveOpcode),
                    frame->size,
                    err.empty() ? "invalid packet" : err.c_str()
                );
            }
        }
        return;
    }

    // Client receive path: intercept Host -> Client economy sync frame (opcode 0x7E)
    if (!isHost && frame && frame->data && frame->size > 0 &&
        frame->data[0] == dtme::sync::kSyncOpcode) {
        const bool fromHostPeer = peer &&
            (*(reinterpret_cast<const uint8_t*>(peer) + kPeerIsHostPeerOff) != 0);
        if (!fromHostPeer) {
            dtme::log::Warn(
                "Co-op sync packet (0x%02X, %zu B) ignored: sender is not host peer",
                static_cast<unsigned>(dtme::sync::kSyncOpcode),
                frame->size
            );
            return;
        }

        const uint8_t wireProtoVer = (frame->size >= 6) ? frame->data[5] : 0;
        dtme::sync::HostSyncPayload payload{};
        std::string err;
        if (!dtme::sync::DecodeHostSyncPacket(frame->data, frame->size, payload, &err)) {
            dtme::log::Warn(
                "Co-op sync packet rejected (%zu B): %s",
                frame->size,
                err.empty() ? "invalid packet" : err.c_str()
            );
            return;
        }

        const bool hostEnabled = payload.enabled;
        const bool hostAutoPrice = payload.auto_price_unlisted;
        const double hostMult = payload.price_multiplier;
        const double hostVehPct = payload.vehicle_price_percent;
        const double hostTrlPct = payload.trailer_price_percent;
        const double hostAttPct = payload.attachment_price_percent;
        const bool hostAllowSell = payload.allow_sell_mod_items;
        const double hostSellPct = payload.sell_refund_percent;
        const bool hostAllowTd = payload.allow_test_drive;
        const int hostTdDur = payload.test_drive_duration_sec;
        const double hostTdFee = payload.test_drive_fee_percent;
        const bool hostTdCredit = payload.test_drive_credit_on_buy;
        const size_t hostItemCount = payload.items.size();

        uint64_t newSyncGen = 0;
        {
            ShopLockGuard lock;
            g_hostSyncPayload = std::move(payload);
            g_hasHostSyncConfig = true;
            g_hasHostSyncActive.store(true, std::memory_order_release);
            g_hostSupportsTestDriveProto.store(wireProtoVer >= 2, std::memory_order_release);
            g_hostSyncProtoVer.store(wireProtoVer, std::memory_order_release);
            newSyncGen = g_syncConfigGen.fetch_add(1, std::memory_order_release) + 1;
        }

        dtme::log::Info(
            "Co-op sync applied from host (v%u, gen=%llu): enabled=%d, auto_price=%d, mult=%.3f, veh=%.1f%%, trl=%.1f%%, att=%.1f%%, sell=%d(%.0f%%), td=%d(%ds,%.1f%%,credit=%d), items=%zu",
            static_cast<unsigned>(wireProtoVer),
            static_cast<unsigned long long>(newSyncGen),
            hostEnabled ? 1 : 0,
            hostAutoPrice ? 1 : 0,
            hostMult,
            hostVehPct,
            hostTrlPct,
            hostAttPct,
            hostAllowSell ? 1 : 0,
            hostSellPct,
            hostAllowTd ? 1 : 0,
            hostTdDur,
            hostTdFee,
            hostTdCredit ? 1 : 0,
            hostItemCount
        );
        return;
    }

    // Client receive path: clear host sync immediately if host sends Bye (opcode 0x0F), then forward normally.
    if (!isHost && frame && frame->data && frame->size > 0 && frame->data[0] == 0x0Fu &&
        peer && (*(reinterpret_cast<const uint8_t*>(peer) + kPeerIsHostPeerOff) != 0)) {
        ClearHostSyncConfig("host sent bye");
        dtme::features::OnClientDisconnectedFromHost();
    }

    // Host send path: after accepting a modded joiner (Hello opcode 0x01 -> Welcome serialized), push config sync
    if (isHost && frame && frame->data && frame->size > 0 && frame->data[0] == 0x01u) {
        struct WelcomeSyncGuard {
            WelcomeSyncGuard() {
                t_joinerHasModForWelcome = false;
                t_welcomeSerialized = false;
            }
            ~WelcomeSyncGuard() {
                t_joinerHasModForWelcome = false;
                t_welcomeSerialized = false;
            }
            WelcomeSyncGuard(const WelcomeSyncGuard&) = delete;
            WelcomeSyncGuard& operator=(const WelcomeSyncGuard&) = delete;
        } syncGuard;

        g_origHandleNetMessage(session, world, peer, frame);

        if (t_welcomeSerialized && t_joinerHasModForWelcome && peer) {
            const auto* sessionBytes = static_cast<const uint8_t*>(session);
            void* const* peersData = nullptr;
            size_t peersCount = 0;
            std::memcpy(&peersData, sessionBytes + kNetSessionPeersDataOff, sizeof(peersData));
            std::memcpy(&peersCount, sessionBytes + kNetSessionPeersCountOff, sizeof(peersCount));

            bool peerPresent = false;
            if (peersData != nullptr && peersCount > 0 && peersCount <= kMaxSessionPeersScan) {
                for (size_t i = 0; i < peersCount; ++i) {
                    if (peersData[i] == peer) {
                        peerPresent = true;
                        break;
                    }
                }
            }

            if (!peerPresent) {
                dtme::log::Debug(
                    "Co-op sync skipped: peer no longer in session->peers (count=%zu)",
                    peersCount
                );
                return;
            }

            void* link = nullptr;
            std::memcpy(&link, static_cast<const uint8_t*>(peer) + kPeerLinkOff, sizeof(link));
            if (!link) {
                dtme::log::Debug("Co-op sync skipped: peer link is null");
                return;
            }

            void* const* vtbl = nullptr;
            std::memcpy(&vtbl, link, sizeof(vtbl));
            if (!vtbl) {
                dtme::log::Debug("Co-op sync skipped: peer link vtable is null");
                return;
            }

            const auto fnIsOpen = reinterpret_cast<FnLinkIsOpen>(vtbl[kLinkVtblIsOpenOff / sizeof(void*)]);
            const auto fnSend   = reinterpret_cast<FnLinkSend>(vtbl[kLinkVtblSendOff / sizeof(void*)]);
            if (!fnIsOpen || !fnSend) {
                dtme::log::Debug("Co-op sync skipped: peer link vtable entry is null");
                return;
            }

            if (!fnIsOpen(link)) {
                dtme::log::Debug("Co-op sync skipped: peer link is not open");
                return;
            }

            std::vector<uint8_t> pkt;
            size_t ruleCount = 0;
            {
                ShopLockGuard lock;
                pkt = dtme::sync::EncodeHostSyncPacket(g_config);
                ruleCount = g_config.items.size();
            }

            if (!pkt.empty() && pkt.size() <= static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
                fnSend(link, 0, pkt.data(), static_cast<uint32_t>(pkt.size()));
                int32_t peerPlayerId = -1;
                std::memcpy(&peerPlayerId, static_cast<const uint8_t*>(peer) + kPeerPlayerIdOff, sizeof(peerPlayerId));
                if (peerPlayerId >= 0) {
                    ShopLockGuard lock;
                    g_hostNetSession = session;
                    g_hostModdedPeerIds.insert(peerPlayerId);
                }
                dtme::log::Info(
                    "Co-op sync sent to modded joiner (player_id=%d): %zu bytes, %zu item rules",
                    peerPlayerId,
                    pkt.size(),
                    ruleCount
                );
            } else {
                dtme::log::Warn(
                    "Co-op sync skipped: encoded host sync packet is empty or oversized (%zu B)",
                    pkt.size()
                );
            }
        }
        return;
    }

    g_origHandleNetMessage(session, world, peer, frame);
}

struct SuspendedThread {
    HANDLE handle;
};

void ResumeAndCloseSuspended(SuspendedThread* list, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (list[i].handle) {
            ResumeThread(list[i].handle);
            CloseHandle(list[i].handle);
            list[i].handle = nullptr;
        }
    }
}

bool WriteCode4BytesSafe(uintptr_t addr, const uint8_t newBytes[4], uint8_t* savedOrigOut, const char* opName) {
    auto* ptr = reinterpret_cast<uint8_t*>(addr);

    DWORD oldProt = 0;
    if (!VirtualProtect(ptr, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
        dtme::log::Error(
            "%s: VirtualProtect(RWX) failed at 0x%llx (err=%lu)",
            opName,
            static_cast<unsigned long long>(addr),
            static_cast<unsigned long>(GetLastError())
        );
        return false;
    }

    constexpr int kMaxAttempts = 8;
    constexpr size_t kMaxSuspendedThreads = 1024;
    const DWORD myPid = GetCurrentProcessId();
    const DWORD myTid = GetCurrentThreadId();

    bool patched = false;
    DWORD lastSnapErr = 0;
    bool hadRipConflict = false;
    bool hitThreadCap = false;

    // Stack-allocated handle array avoids touching the process heap while other threads are suspended.
    SuspendedThread suspended[kMaxSuspendedThreads]{};

    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        size_t suspendedCount = 0;
        bool snapFailed = false;
        hitThreadCap = false;

        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) {
            lastSnapErr = GetLastError();
            snapFailed = true;
        } else {
            THREADENTRY32 te{};
            te.dwSize = sizeof(te);
            if (Thread32First(snap, &te)) {
                do {
                    if (te.dwSize >= offsetof(THREADENTRY32, th32OwnerProcessID) + sizeof(te.th32OwnerProcessID) &&
                        te.th32OwnerProcessID == myPid &&
                        te.th32ThreadID != myTid) {
                        if (suspendedCount >= kMaxSuspendedThreads) {
                            hitThreadCap = true;
                            break;
                        }
                        HANDLE hThread = OpenThread(
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT,
                            FALSE,
                            te.th32ThreadID
                        );
                        if (hThread) {
                            if (SuspendThread(hThread) != static_cast<DWORD>(-1)) {
                                suspended[suspendedCount++].handle = hThread;
                            } else {
                                CloseHandle(hThread);
                            }
                        }
                    }
                    te.dwSize = sizeof(te);
                } while (Thread32Next(snap, &te));
            }
            CloseHandle(snap);
        }

        if (snapFailed || hitThreadCap) {
            ResumeAndCloseSuspended(suspended, suspendedCount);
            if (snapFailed) {
                break;
            }
            Sleep(1);
            continue;
        }

        bool ripConflict = false;
        for (size_t i = 0; i < suspendedCount; ++i) {
            alignas(16) CONTEXT ctx{};
            ctx.ContextFlags = CONTEXT_CONTROL;
            if (!GetThreadContext(suspended[i].handle, &ctx)) {
                ripConflict = true;
                break;
            }
            if (ctx.Rip >= addr && ctx.Rip < addr + 4) {
                ripConflict = true;
                break;
            }
        }

        if (!ripConflict) {
            if (savedOrigOut) {
                std::memcpy(savedOrigOut, ptr, 4);
            }
            uint32_t patchWord = 0;
            std::memcpy(&patchWord, newBytes, sizeof(patchWord));
            *reinterpret_cast<volatile uint32_t*>(ptr) = patchWord;
            MemoryBarrier();
            FlushInstructionCache(GetCurrentProcess(), ptr, 4);
            patched = true;
            ResumeAndCloseSuspended(suspended, suspendedCount);
            break;
        }

        hadRipConflict = true;
        ResumeAndCloseSuspended(suspended, suspendedCount);
        Sleep(1);
    }

    DWORD dummyProt = 0;
    VirtualProtect(ptr, 4, oldProt, &dummyProt);

    if (!patched) {
        dtme::log::Error(
            "%s: failed to patch 4 bytes safely at 0x%llx (ripConflict=%d, threadCap=%d, snapErr=%lu)",
            opName,
            static_cast<unsigned long long>(addr),
            hadRipConflict ? 1 : 0,
            hitThreadCap ? 1 : 0,
            static_cast<unsigned long>(lastSnapErr)
        );
    }
    return patched;
}

bool ApplyTailPatch(uintptr_t addr, uint8_t jmpRel8) {
    const uint8_t patchBytes[4] = { 0x31, 0xC0, 0xEB, jmpRel8 };
    if (!WriteCode4BytesSafe(addr, patchBytes, g_origTailBytes, "ApplyTailPatch")) {
        return false;
    }
    g_tailPatched = true;
    return true;
}

void RevertTailPatch() {
    if (!g_tailPatched || g_targets.is_owned_mod_tail == 0) {
        return;
    }
    if (WriteCode4BytesSafe(g_targets.is_owned_mod_tail, g_origTailBytes, nullptr, "RevertTailPatch")) {
        g_tailPatched = false;
    }
}

void RollbackInstall() {
    if (g_mhInitialized) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
        g_mhInitialized = false;
    }
    RevertTailPatch();
    dtme::features::ResetStateAndClearPointers();
    g_origIsOwned = nullptr;
    g_origLoadShop = nullptr;
    g_origParseShop = nullptr;
    g_origSerializeHello = nullptr;
    g_origDeserializeHello = nullptr;
    g_origCheckDataStamp = nullptr;
    g_gameOpNew = nullptr;
    g_origHandleNetMessage = nullptr;
    g_origSerializeWelcome = nullptr;
    g_origNetSessionDtor = nullptr;
    g_origNetSessionLeave = nullptr;
    g_origNetPeerDrop = nullptr;
    {
        ShopLockGuard lock;
        g_clientNetSession = nullptr;
        ClearHostSessionStateLocked();
        g_hasHostSyncConfig = false;
        g_hasHostSyncActive.store(false, std::memory_order_release);
        g_hostSupportsTestDriveProto.store(false, std::memory_order_release);
        g_hostSyncProtoVer.store(0, std::memory_order_release);
        g_hostSyncPayload = dtme::sync::HostSyncPayload{};
        g_syncConfigGen.store(0, std::memory_order_release);
        g_lastSyncConfigGen.store(0, std::memory_order_release);
    }
    g_localEconomyEnabled.store(false, std::memory_order_release);
    g_installed = false;
}

} // namespace

bool Install(uintptr_t moduleBase, const std::wstring& dllDir) {
    if (g_installed) {
        return true;
    }

    g_dllDir = dllDir;

    Config cfg{};
    Config baseCfg{};
    ConfigHealth health{};
    LoadConfigFromDirWithHealth(dllDir, cfg, &baseCfg, &health);
    g_baseConfig = std::move(baseCfg);
    g_configHealth = std::move(health);
    LoadLocalItemOverridesOnly(dllDir, g_localItemOverrides);
    dtme::log::SetDebugEnabled(cfg.settings.debug_log);
    g_localEconomyEnabled.store(cfg.settings.enabled, std::memory_order_release);
    g_requireModInCoop.store(cfg.settings.require_mod_in_coop, std::memory_order_release);

    dtme::log::Info(
        "Config loaded: from_file=%d, enabled=%d, require_coop=%d, lang=%s, mult=%.3f, veh=%.1f%%, trl=%.1f%%, att=%.1f%%, sell=%d(%.0f%%), td=%d(%ds,%.1f%%), auto_price=%d, explicit_rules=%zu, debug=%d",
        cfg.loaded_from_file ? 1 : 0,
        cfg.settings.enabled ? 1 : 0,
        cfg.settings.require_mod_in_coop ? 1 : 0,
        cfg.settings.language.c_str(),
        cfg.settings.price_multiplier,
        cfg.settings.vehicle_price_percent,
        cfg.settings.trailer_price_percent,
        cfg.settings.attachment_price_percent,
        cfg.settings.allow_sell_mod_items ? 1 : 0,
        cfg.settings.sell_refund_percent,
        cfg.settings.allow_test_drive ? 1 : 0,
        cfg.settings.test_drive_duration_sec,
        cfg.settings.test_drive_fee_percent,
        cfg.settings.auto_price_unlisted ? 1 : 0,
        cfg.items.size(),
        cfg.settings.debug_log ? 1 : 0
    );

    if (!cfg.settings.enabled) {
        dtme::log::Info("Mod economy disabled via config (enabled = false); skipping hooks");
        return true;
    }

    ResolvedTargets targets{};
    std::string diag;
    if (!ResolveTargetsFromModule(moduleBase, targets, &diag)) {
        g_localEconomyEnabled.store(false, std::memory_order_release);
        dtme::log::Error("AOB resolution failed (0 patches applied): %s", diag.c_str());
        return false;
    }

    dtme::log::Info(
        "AOB targets resolved (base=0x%llx): is_owned=0x%llx tail=0x%llx(+0x%02X) find_shop=0x%llx load_shop=0x%llx parse_shop=0x%llx singleton=0x%llx guard=0x%llx dtor=0x%llx station_items=0x%llx mod_reg=0x%llx find_mod=0x%llx mod_gen=0x%llx",
        static_cast<unsigned long long>(moduleBase),
        static_cast<unsigned long long>(targets.is_owned),
        static_cast<unsigned long long>(targets.is_owned_mod_tail),
        static_cast<unsigned>(targets.jmp_rel8),
        static_cast<unsigned long long>(targets.find_shop_entry),
        static_cast<unsigned long long>(targets.load_shop),
        static_cast<unsigned long long>(targets.parse_shop),
        static_cast<unsigned long long>(targets.shop_singleton),
        static_cast<unsigned long long>(targets.shop_once_guard),
        static_cast<unsigned long long>(targets.shop_dtor),
        static_cast<unsigned long long>(targets.station_items),
        static_cast<unsigned long long>(targets.get_mod_registry),
        static_cast<unsigned long long>(targets.find_mod_item),
        static_cast<unsigned long long>(targets.get_mod_gen)
    );

    if (targets.coop_targets_resolved) {
        dtme::log::Info(
            "Co-op AOB targets resolved: serialize_hello=0x%llx deserialize_hello=0x%llx check_data_stamp=0x%llx op_new=0x%llx",
            static_cast<unsigned long long>(targets.serialize_hello),
            static_cast<unsigned long long>(targets.deserialize_hello),
            static_cast<unsigned long long>(targets.check_data_stamp),
            static_cast<unsigned long long>(targets.game_operator_new)
        );
    }

    if (targets.coop_sync_targets_resolved) {
        dtme::log::Info(
            "Co-op sync AOB targets resolved: handle_net_message=0x%llx serialize_welcome=0x%llx net_session_dtor=0x%llx net_session_leave=0x%llx net_peer_drop=0x%llx",
            static_cast<unsigned long long>(targets.handle_net_message),
            static_cast<unsigned long long>(targets.serialize_welcome),
            static_cast<unsigned long long>(targets.net_session_dtor),
            static_cast<unsigned long long>(targets.net_session_leave),
            static_cast<unsigned long long>(targets.net_peer_drop)
        );
    }

    if (targets.features_targets_resolved) {
        dtme::log::Info(
            "v1.1.0 Sell & Test Drive AOB targets resolved (47/47): board_draw=0x%llx buy_exec=0x%llx save_owned=0x%llx world_step=0x%llx hud=0x%llx",
            static_cast<unsigned long long>(targets.station_board_draw),
            static_cast<unsigned long long>(targets.buy_exec),
            static_cast<unsigned long long>(targets.save_owned),
            static_cast<unsigned long long>(targets.world_step),
            static_cast<unsigned long long>(targets.hud_overlay)
        );
    }

    if (targets.v12_ui_targets_resolved) {
        dtme::log::Info(
            "v1.2.0 Extended UI AOB targets resolved (5/5): set_win_size=0x%llx begin_child=0x%llx end_child=0x%llx str_assign=0x%llx",
            static_cast<unsigned long long>(targets.imgui_set_next_window_size),
            static_cast<unsigned long long>(targets.imgui_begin_child),
            static_cast<unsigned long long>(targets.imgui_end_child),
            static_cast<unsigned long long>(targets.std_string_assign)
        );
    }

    if (targets.v12_container_targets_resolved) {
        dtme::log::Info(
            "v1.2.0 Container diagnostic AOB targets resolved (2/2): can_bring=0x%llx extra_slots=0x%llx",
            static_cast<unsigned long long>(targets.can_bring_class),
            static_cast<unsigned long long>(targets.container_extra_slots)
        );
    }

    g_config = std::move(cfg);
    g_targets = targets;
    g_shopSingleton  = reinterpret_cast<Shop*>(targets.shop_singleton);
    g_findShopEntry  = reinterpret_cast<FnFindShopEntry>(targets.find_shop_entry);
    g_shopDtor       = reinterpret_cast<FnShopDtor>(targets.shop_dtor);
    g_stationItems   = reinterpret_cast<FnStationItems>(targets.station_items);
    g_getModRegistry = reinterpret_cast<FnGetModRegistry>(targets.get_mod_registry);
    g_findModItem    = reinterpret_cast<FnFindModItem>(targets.find_mod_item);
    g_getModGen      = reinterpret_cast<FnGetModGen>(targets.get_mod_gen);
    g_gameOpNew      = reinterpret_cast<FnGameOperatorNew>(targets.game_operator_new);

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK) {
        dtme::log::Error("MH_Initialize failed: %s (%d)", MH_StatusToString(st), static_cast<int>(st));
        RollbackInstall();
        return false;
    }
    g_mhInitialized = true;

    st = MH_CreateHook(
        reinterpret_cast<LPVOID>(targets.load_shop),
        reinterpret_cast<LPVOID>(&Hook_load_shop),
        reinterpret_cast<LPVOID*>(&g_origLoadShop)
    );
    if (st != MH_OK) {
        dtme::log::Error("MH_CreateHook(load_shop) failed: %s", MH_StatusToString(st));
        RollbackInstall();
        return false;
    }

    st = MH_CreateHook(
        reinterpret_cast<LPVOID>(targets.parse_shop),
        reinterpret_cast<LPVOID>(&Hook_parse_shop),
        reinterpret_cast<LPVOID*>(&g_origParseShop)
    );
    if (st != MH_OK) {
        dtme::log::Error("MH_CreateHook(parse_shop) failed: %s", MH_StatusToString(st));
        RollbackInstall();
        return false;
    }

    st = MH_CreateHook(
        reinterpret_cast<LPVOID>(targets.is_owned),
        reinterpret_cast<LPVOID>(&Hook_is_owned),
        reinterpret_cast<LPVOID*>(&g_origIsOwned)
    );
    if (st != MH_OK) {
        dtme::log::Error("MH_CreateHook(is_owned) failed: %s", MH_StatusToString(st));
        RollbackInstall();
        return false;
    }

    bool coopHooksCreated = false;
    if (targets.coop_targets_resolved) {
        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.serialize_hello),
            reinterpret_cast<LPVOID>(&Hook_serialize_hello),
            reinterpret_cast<LPVOID*>(&g_origSerializeHello)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(serialize_hello) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.deserialize_hello),
            reinterpret_cast<LPVOID>(&Hook_deserialize_hello),
            reinterpret_cast<LPVOID*>(&g_origDeserializeHello)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(deserialize_hello) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.check_data_stamp),
            reinterpret_cast<LPVOID>(&Hook_check_data_stamp),
            reinterpret_cast<LPVOID*>(&g_origCheckDataStamp)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(check_data_stamp) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }
        coopHooksCreated = true;
    } else {
        dtme::log::Warn(
            "Co-op mod verification disabled: network handshake AOB signatures did not match this build"
        );
    }

    bool coopSyncHooksCreated = false;
    if (coopHooksCreated && targets.coop_sync_targets_resolved) {
        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.handle_net_message),
            reinterpret_cast<LPVOID>(&Hook_HandleNetMessage),
            reinterpret_cast<LPVOID*>(&g_origHandleNetMessage)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(handle_net_message) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.serialize_welcome),
            reinterpret_cast<LPVOID>(&Hook_serialize_welcome),
            reinterpret_cast<LPVOID*>(&g_origSerializeWelcome)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(serialize_welcome) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.net_session_dtor),
            reinterpret_cast<LPVOID>(&Hook_net_session_dtor),
            reinterpret_cast<LPVOID*>(&g_origNetSessionDtor)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(net_session_dtor) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.net_session_leave),
            reinterpret_cast<LPVOID>(&Hook_net_session_leave),
            reinterpret_cast<LPVOID*>(&g_origNetSessionLeave)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(net_session_leave) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }

        st = MH_CreateHook(
            reinterpret_cast<LPVOID>(targets.net_peer_drop),
            reinterpret_cast<LPVOID>(&Hook_net_peer_drop),
            reinterpret_cast<LPVOID*>(&g_origNetPeerDrop)
        );
        if (st != MH_OK) {
            dtme::log::Error("MH_CreateHook(net_peer_drop) failed: %s", MH_StatusToString(st));
            RollbackInstall();
            return false;
        }
        coopSyncHooksCreated = true;
    } else if (coopHooksCreated) {
        dtme::log::Warn(
            "Co-op host->client config sync disabled: sync AOB signatures did not match this build"
        );
    }

    bool featureHooksCreated = false;
    if (targets.features_targets_resolved) {
        dtme::features::CoreCallbacks cb{};
        cb.get_effective_config           = &GetEffectiveConfigSnapshot;
        cb.get_base_config                = &GetBaseConfigSnapshot;
        cb.get_local_config               = &GetLocalConfigSnapshot;
        cb.get_local_item_overrides       = &GetLocalItemOverridesSnapshot;
        cb.is_vanilla_shop_section        = &IsVanillaShopSectionSnapshot;
        cb.is_host_sync_active            = &IsHostSyncActiveSnapshot;
        cb.host_supports_test_drive_proto = &HostSupportsTestDriveProtoSnapshot;
        cb.send_test_drive_notice_to_host = &SendTestDriveNoticeToHost;
        cb.apply_and_save_local_config    = &ApplyAndSaveLocalConfigCallback;
        cb.reload_config_from_disk        = &ReloadConfigFromDiskCallback;
        cb.restore_config_backup          = &RestoreConfigBackupCallback;
        cb.reset_local_config             = &ResetLocalConfigCallback;
        cb.export_auto_priced_draft       = &ExportAutoPricedDraftCallback;
        cb.get_runtime_status             = &GetRuntimeStatusSnapshot;
        if (!dtme::features::CreateHooks(targets, cb)) {
            dtme::log::Error("v1.1.0 feature hooks creation failed; rolling back install");
            RollbackInstall();
            return false;
        }
        featureHooksCreated = true;
    } else {
        dtme::log::Warn(
            "v1.1.0 Sell & Test Drive features disabled: feature AOB signatures did not match this build"
        );
    }

    if (!ApplyTailPatch(targets.is_owned_mod_tail, targets.jmp_rel8)) {
        RollbackInstall();
        return false;
    }

    st = MH_EnableHook(MH_ALL_HOOKS);
    if (st != MH_OK) {
        dtme::log::Error("MH_EnableHook failed: %s", MH_StatusToString(st));
        RollbackInstall();
        return false;
    }

    g_installed = true;
    if (*reinterpret_cast<const volatile uint8_t*>(targets.shop_once_guard) != 0) {
        dtme::log::Warn(
            "shop_once_guard is already non-zero at hook install (late attach); "
            "vanilla shop will be recovered from Shop singleton on first load_shop call"
        );
    }
    const int totalHooks = 3 +
                           (coopHooksCreated ? 3 : 0) +
                           (coopSyncHooksCreated ? 5 : 0) +
                           (featureHooksCreated ? 13 : 0);
    dtme::log::Info(
        "Installed %d hooks (core=3, handshake=%d, sync=%d, features=%d) + 4-byte is_owned_mod_tail patch successfully",
        totalHooks,
        coopHooksCreated ? 3 : 0,
        coopSyncHooksCreated ? 5 : 0,
        featureHooksCreated ? 13 : 0
    );
    return true;
}

void Shutdown(bool processTerminating) {
    if (processTerminating) {
        return;
    }
    if (!g_installed && !g_tailPatched && !g_mhInitialized) {
        return;
    }
    RollbackInstall();
    dtme::log::Info("Hooks and tail patch cleanly removed");
}

} // namespace dtme::hooks
