#include "hooks.h"
#include "aob.h"
#include "config.h"
#include "logger.h"

#include <MinHook.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dtme::hooks {
namespace {

// Exact MinGW GCC x64 / libstdc++ ABI layouts for dirttown.exe (build 20263572033)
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

using FnIsOwned        = bool(__fastcall*)(void* self, const LibstdcxxStringView* id);
using FnFindShopEntry  = const void*(__fastcall*)(const LibstdcxxStringView* id);
using FnLoadShop       = Shop*(__fastcall*)();
using FnParseShop      = Shop*(__fastcall*)(Shop* sretOut, const LibstdcxxString* text);
using FnShopDtor       = void(__fastcall*)();
using FnStationItems   = StationItemSpan*(__fastcall*)(StationItemSpan* out);
using FnGetModRegistry = void*(__fastcall*)();
using FnFindModItem    = const void*(__fastcall*)(void* reg, const LibstdcxxStringView* id);
using FnGetModGen      = uint64_t(__fastcall*)();

SRWLOCK g_shopLock = SRWLOCK_INIT;
std::atomic<bool> g_shopInitialized{false};
std::atomic<uint64_t> g_lastModGen{0};

bool g_capturedVanilla = false;
std::string g_vanillaShopToml;
std::unordered_set<std::string> g_vanillaShopSections;
Config g_config;
std::wstring g_dllDir;

ResolvedTargets g_targets{};
Shop* g_shopSingleton = nullptr;

FnIsOwned        g_origIsOwned    = nullptr;
FnLoadShop       g_origLoadShop   = nullptr;
FnParseShop      g_origParseShop  = nullptr;
FnFindShopEntry  g_findShopEntry  = nullptr;
FnShopDtor       g_shopDtor       = nullptr;
FnStationItems   g_stationItems   = nullptr;
FnGetModRegistry g_getModRegistry = nullptr;
FnFindModItem    g_findModItem    = nullptr;
FnGetModGen      g_getModGen      = nullptr;

uint8_t g_origTailBytes[4]{};
bool g_tailPatched = false;
bool g_mhInitialized = false;
bool g_installed = false;

thread_local bool t_captureVanilla = false;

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
    size_t pos = 0;
    while (pos <= view.size()) {
        const size_t nl = view.find('\n', pos);
        const std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        const std::string_view line = TrimAsciiView(StripTomlLineComment(rawLine));
        if (!line.empty()) {
            if (line.front() == '[') {
                inRootTable = false;
                std::string_view inner;
                if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                    inner = line.substr(2, line.size() - 4);
                } else if (line.size() >= 3 && line.back() == ']') {
                    inner = line.substr(1, line.size() - 2);
                }
                std::string rootName;
                if (!inner.empty() && ParseFirstTomlKeySegment(inner, rootName)) {
                    outSections.insert(std::move(rootName));
                }
            } else if (inRootTable) {
                const size_t eq = line.find('=');
                if (eq != std::string_view::npos && eq > 0) {
                    std::string rootKey;
                    if (ParseFirstTomlKeySegment(line.substr(0, eq), rootKey)) {
                        outSections.insert(std::move(rootKey));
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
            if (IsValidItemId(m.id) && cfg.items.find(m.id) == cfg.items.end()) {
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

    return BuildModShopToml(
        cfg,
        modItems,
        useRussian,
        unlistedIds.empty() ? nullptr : &unlistedTomlMap
    );
}

Shop* __fastcall Hook_parse_shop(Shop* out, const LibstdcxxString* text) {
    if (t_captureVanilla && text && text->_M_p) {
        t_captureVanilla = false;
        g_vanillaShopToml.assign(text->_M_p, text->_M_len);
        ExtractRootTomlSections(g_vanillaShopToml, g_vanillaShopSections);
        g_capturedVanilla = true;
        dtme::log::Debug("Indexed %zu vanilla shop.toml root sections/keys", g_vanillaShopSections.size());

        BuiltShopAppend built{};
        if (g_config.settings.enabled) {
            built = BuildCurrentModShopTomlLocked(g_config);
        }

        std::string combined;
        BuildCombinedShopToml(g_vanillaShopToml, built.toml_text, combined);
        LibstdcxxString facade = MakeLibstdcxxFacade(combined);

        Shop* res = g_origParseShop(out, &facade);
        const size_t totalEntries = res ? res->count : (out ? out->count : 0);
        dtme::log::Info(
            "Shop parsed: vanilla=%zu B, explicit=%zu, auto_priced=%zu, skipped_free=%zu, append=%zu B, total Shop entries=%zu",
            g_vanillaShopToml.size(),
            built.explicit_count,
            built.auto_priced_count,
            built.skipped_free_count,
            built.toml_text.size(),
            totalEntries
        );
        return res;
    }

    return g_origParseShop(out, text);
}

Shop* __fastcall Hook_load_shop() {
    // Lock-free fast path
    if (g_shopInitialized.load(std::memory_order_acquire)) {
        const uint64_t gen = g_getModGen();
        if (gen == g_lastModGen.load(std::memory_order_acquire)) {
            return g_shopSingleton;
        }
    }

    struct SrwExclusiveGuard {
        SRWLOCK* lock;
        explicit SrwExclusiveGuard(SRWLOCK* l) : lock(l) { AcquireSRWLockExclusive(lock); }
        ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(lock); }
    } shopLockGuard(&g_shopLock);

    if (!g_shopInitialized.load(std::memory_order_relaxed)) {
        struct CaptureGuard {
            ~CaptureGuard() { t_captureVanilla = false; }
        } guard;
        t_captureVanilla = true;

        Shop* s = g_origLoadShop();
        const uint64_t gen = g_getModGen();
        g_lastModGen.store(gen, std::memory_order_release);
        g_shopInitialized.store(true, std::memory_order_release);

        if (!g_capturedVanilla) {
            dtme::log::Warn(
                "load_shop returned without triggering parse_shop (already initialized before hook attach? entries=%zu)",
                s ? s->count : 0
            );
        } else {
            dtme::log::Info(
                "Shop initialized (mod_gen=%llu, entries=%zu)",
                static_cast<unsigned long long>(gen),
                s ? s->count : 0
            );
        }

        return s;
    }

    const uint64_t gen = g_getModGen();
    if (gen == g_lastModGen.load(std::memory_order_relaxed)) {
        return g_shopSingleton;
    }

    if (!g_capturedVanilla) {
        g_lastModGen.store(gen, std::memory_order_release);
        return g_shopSingleton;
    }

    // Mods were reloaded in menu: destroy old singleton, zero it, reload config, and re-parse.
    g_shopDtor();
    std::memset(g_shopSingleton, 0, sizeof(Shop));

    Config freshCfg{};
    LoadConfigFromDir(g_dllDir, freshCfg);
    dtme::log::SetDebugEnabled(freshCfg.settings.debug_log);
    g_config = std::move(freshCfg);

    BuiltShopAppend built{};
    if (g_config.settings.enabled) {
        built = BuildCurrentModShopTomlLocked(g_config);
    } else {
        dtme::log::Info("Config reloaded with enabled=false; keeping vanilla shop only");
    }

    std::string combined;
    BuildCombinedShopToml(g_vanillaShopToml, built.toml_text, combined);
    LibstdcxxString facade = MakeLibstdcxxFacade(combined);

    g_origParseShop(g_shopSingleton, &facade);
    g_lastModGen.store(gen, std::memory_order_release);

    dtme::log::Info(
        "Shop rebuilt on mod reload: mod_gen=%llu, explicit=%zu, auto_priced=%zu, skipped_free=%zu, total entries=%zu",
        static_cast<unsigned long long>(gen),
        built.explicit_count,
        built.auto_priced_count,
        built.skipped_free_count,
        g_shopSingleton->count
    );

    return g_shopSingleton;
}

bool __fastcall Hook_is_owned(void* self, const LibstdcxxStringView* id) {
    // Real owned_set lookup (the modded-item tail is patched to return false).
    if (g_origIsOwned(self, id)) {
        return true;
    }
    if (!id || !id->ptr || id->len == 0 || id->len > 256) {
        return false;
    }

    // Never touch unowned vanilla items and never call load_shop for them.
    void* reg = g_getModRegistry();
    if (!reg || !g_findModItem(reg, id)) {
        return false;
    }

    // Unowned mod item: sold in shop => false (must purchase); not in shop => true (free).
    const bool inShop = (g_findShopEntry(id) != nullptr);
    return !inShop;
}

bool ApplyTailPatch(uintptr_t addr, uint8_t jmpRel8) {
    auto* ptr = reinterpret_cast<uint8_t*>(addr);
    std::memcpy(g_origTailBytes, ptr, sizeof(g_origTailBytes));

    DWORD oldProt = 0;
    if (!VirtualProtect(ptr, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
        dtme::log::Error(
            "VirtualProtect(RWX) failed at is_owned_mod_tail 0x%llx (err=%lu)",
            static_cast<unsigned long long>(addr),
            static_cast<unsigned long>(GetLastError())
        );
        return false;
    }

    const uint8_t patchBytes[4] = { 0x31, 0xC0, 0xEB, jmpRel8 };
    uint32_t patchWord = 0;
    std::memcpy(&patchWord, patchBytes, sizeof(patchWord));
    *reinterpret_cast<volatile uint32_t*>(ptr) = patchWord;

    DWORD dummyProt = 0;
    VirtualProtect(ptr, 4, oldProt, &dummyProt);
    FlushInstructionCache(GetCurrentProcess(), ptr, 4);
    g_tailPatched = true;
    return true;
}

void RevertTailPatch() {
    if (!g_tailPatched || g_targets.is_owned_mod_tail == 0) {
        return;
    }
    auto* ptr = reinterpret_cast<uint8_t*>(g_targets.is_owned_mod_tail);
    DWORD oldProt = 0;
    if (VirtualProtect(ptr, 4, PAGE_EXECUTE_READWRITE, &oldProt)) {
        uint32_t origWord = 0;
        std::memcpy(&origWord, g_origTailBytes, sizeof(origWord));
        *reinterpret_cast<volatile uint32_t*>(ptr) = origWord;

        DWORD dummyProt = 0;
        VirtualProtect(ptr, 4, oldProt, &dummyProt);
        FlushInstructionCache(GetCurrentProcess(), ptr, 4);
    }
    g_tailPatched = false;
}

void RollbackInstall() {
    RevertTailPatch();
    if (g_mhInitialized) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
        g_mhInitialized = false;
    }
    g_origIsOwned = nullptr;
    g_origLoadShop = nullptr;
    g_origParseShop = nullptr;
    g_installed = false;
}

} // namespace

bool Install(uintptr_t moduleBase, const std::wstring& dllDir) {
    if (g_installed) {
        return true;
    }

    g_dllDir = dllDir;

    Config cfg{};
    LoadConfigFromDir(dllDir, cfg);
    dtme::log::SetDebugEnabled(cfg.settings.debug_log);

    dtme::log::Info(
        "Config loaded: from_file=%d, enabled=%d, lang=%s, mult=%.3f, auto_price=%d, explicit_rules=%zu, debug=%d",
        cfg.loaded_from_file ? 1 : 0,
        cfg.settings.enabled ? 1 : 0,
        cfg.settings.language.c_str(),
        cfg.settings.price_multiplier,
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

    g_config = std::move(cfg);
    g_targets = targets;
    g_shopSingleton  = reinterpret_cast<Shop*>(targets.shop_singleton);
    g_findShopEntry  = reinterpret_cast<FnFindShopEntry>(targets.find_shop_entry);
    g_shopDtor       = reinterpret_cast<FnShopDtor>(targets.shop_dtor);
    g_stationItems   = reinterpret_cast<FnStationItems>(targets.station_items);
    g_getModRegistry = reinterpret_cast<FnGetModRegistry>(targets.get_mod_registry);
    g_findModItem    = reinterpret_cast<FnFindModItem>(targets.find_mod_item);
    g_getModGen      = reinterpret_cast<FnGetModGen>(targets.get_mod_gen);

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK) {
        dtme::log::Error("MH_Initialize failed: %s (%d)", MH_StatusToString(st), static_cast<int>(st));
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

    st = MH_EnableHook(MH_ALL_HOOKS);
    if (st != MH_OK) {
        dtme::log::Error("MH_EnableHook failed: %s", MH_StatusToString(st));
        RollbackInstall();
        return false;
    }

    if (!ApplyTailPatch(targets.is_owned_mod_tail, targets.jmp_rel8)) {
        RollbackInstall();
        return false;
    }

    g_installed = true;
    dtme::log::Info("All 3 hooks + 4-byte is_owned_mod_tail patch installed successfully");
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
