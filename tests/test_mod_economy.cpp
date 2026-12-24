#include "aob.h"
#include "config.h"
#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_failures = 0;

#define EXPECT_TRUE(cond, msg)                                                           \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));       \
            ++g_failures;                                                                \
            return false;                                                                \
        }                                                                                \
    } while (0)

#define EXPECT_EQ_U64(actual, expected, label)                                           \
    do {                                                                                 \
        const uint64_t _a = static_cast<uint64_t>(actual);                               \
        const uint64_t _e = static_cast<uint64_t>(expected);                             \
        if (_a != _e) {                                                                  \
            std::fprintf(stderr, "FAIL [%s:%d]: %s = 0x%llx (expected 0x%llx)\n",        \
                         __FILE__, __LINE__, (label),                                    \
                         static_cast<unsigned long long>(_a),                            \
                         static_cast<unsigned long long>(_e));                           \
            ++g_failures;                                                                \
            return false;                                                                \
        }                                                                                \
    } while (0)

#define EXPECT_NEAR(actual, expected, eps, label)                                        \
    do {                                                                                 \
        const double _a = (actual);                                                      \
        const double _e = (expected);                                                    \
        if (std::fabs(_a - _e) > (eps)) {                                                \
            std::fprintf(stderr, "FAIL [%s:%d]: %s = %.4f (expected %.4f)\n",            \
                         __FILE__, __LINE__, (label), _a, _e);                           \
            ++g_failures;                                                                \
            return false;                                                                \
        }                                                                                \
    } while (0)

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out) {
    out.clear();
    HANDLE h = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0) {
        CloseHandle(h);
        return false;
    }

    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t offset = 0;
    while (offset < out.size()) {
        const size_t rem = out.size() - offset;
        const DWORD chunk = rem > 4u * 1024u * 1024u
            ? 4u * 1024u * 1024u
            : static_cast<DWORD>(rem);
        DWORD got = 0;
        if (!ReadFile(h, out.data() + offset, chunk, &got, nullptr) || got == 0) {
            CloseHandle(h);
            out.clear();
            return false;
        }
        offset += static_cast<size_t>(got);
    }

    CloseHandle(h);
    return true;
}

bool WriteWholeFile(const std::wstring& path, const std::string& content) {
    HANDLE h = CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(h);
    return ok != 0 && written == static_cast<DWORD>(content.size());
}

bool RvaToFileOffset(
    const IMAGE_NT_HEADERS64* nt,
    const IMAGE_SECTION_HEADER* sections,
    DWORD rva,
    size_t fileSize,
    size_t& outOffset
) {
    const WORD n = nt->FileHeader.NumberOfSections;
    for (WORD i = 0; i < n; ++i) {
        const DWORD secStart = sections[i].VirtualAddress;
        const DWORD secSpan = (std::max)(sections[i].Misc.VirtualSize, sections[i].SizeOfRawData);
        if (rva >= secStart && rva < secStart + secSpan) {
            const size_t delta = static_cast<size_t>(rva - secStart);
            if (delta >= sections[i].SizeOfRawData) {
                return false;
            }
            const size_t off = static_cast<size_t>(sections[i].PointerToRawData) + delta;
            if (off >= fileSize) {
                return false;
            }
            outOffset = off;
            return true;
        }
    }
    return false;
}

bool ReadCStringAtRva(
    const std::vector<uint8_t>& img,
    const IMAGE_NT_HEADERS64* nt,
    const IMAGE_SECTION_HEADER* sections,
    DWORD rva,
    std::string& out
) {
    size_t off = 0;
    if (!RvaToFileOffset(nt, sections, rva, img.size(), off)) {
        return false;
    }
    size_t end = off;
    while (end < img.size() && img[end] != 0) {
        ++end;
    }
    if (end >= img.size()) {
        return false;
    }
    out.assign(reinterpret_cast<const char*>(img.data() + off), end - off);
    return true;
}

// Test 1: Config TOML parsing, .local.toml override, free/price=0, multiplier, escaping, RU/EN.
bool Test1_ConfigParsingAndOverrides() {
    wchar_t tempRoot[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
    EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed");

    const std::wstring testDir = std::wstring(tempRoot) + L"dtme_test_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(testDir.c_str(), nullptr);

    const std::string primaryToml =
        "\xEF\xBB\xBF"
        "[settings]\n"
        "enabled = true # inline comment\n"
        "language = \"ru\"\n"
        "price_multiplier = 1.25\n"
        "auto_price_unlisted = true\n"
        "default_vehicle_price = 180_000.0\n"
        "default_trailer_price = 35_000.0\n"
        "default_attachment_price = 12_000.0\n"
        "debug_log = false\n"
        "\n"
        "[gh_large_dozer]\n"
        "price = 350_000.0 # crawler dozer\n"
        "tagline_en = \"Heavy \\\"GradeMaster\\\" dozer #1\"\n"
        "tagline_ru = \"Тяжёлый бульдозер №1\"\n"
        "\n"
        "[free_by_flag]\n"
        "price = 50000.0\n"
        "free = true\n"
        "\n"
        "[free_by_zero]\n"
        "price = 0.0\n"
        "\n"
        "[\"quoted_item\"]\n"
        "price = 15000\n"
        "tagline = 'Literal # not comment'\n";

    const std::string localToml =
        "[settings]\n"
        "language = \"en\"\n"
        "price_multiplier = 0.5\n"
        "\n"
        "[free_by_flag]\n"
        "price = 42000.0\n"
        "\n"
        "[gh_large_dozer]\n"
        "price = 400000.0\n";

    const std::wstring primaryPath = testDir + L"\\mod_shop_prices.toml";
    const std::wstring localPath   = testDir + L"\\mod_shop_prices.local.toml";

    EXPECT_TRUE(WriteWholeFile(primaryPath, primaryToml), "write primary toml");
    EXPECT_TRUE(WriteWholeFile(localPath, localToml), "write local toml");

    dtme::Config cfg{};
    const bool loaded = dtme::LoadConfigFromDir(testDir, cfg);

    DeleteFileW(primaryPath.c_str());
    DeleteFileW(localPath.c_str());
    RemoveDirectoryW(testDir.c_str());

    EXPECT_TRUE(loaded && cfg.loaded_from_file, "LoadConfigFromDir should succeed");
    EXPECT_TRUE(cfg.settings.enabled, "enabled should stay true");
    EXPECT_TRUE(cfg.settings.language == "en", "local override should switch language to en");
    EXPECT_NEAR(cfg.settings.price_multiplier, 0.5, 1e-6, "local override price_multiplier");
    EXPECT_TRUE(!dtme::ShouldUseRussian(cfg.settings), "ShouldUseRussian(en) must be false");

    dtme::Settings ruSettings = cfg.settings;
    ruSettings.language = "ru";
    EXPECT_TRUE(dtme::ShouldUseRussian(ruSettings), "ShouldUseRussian(ru) must be true");

    auto itDozer = cfg.items.find("gh_large_dozer");
    EXPECT_TRUE(itDozer != cfg.items.end(), "gh_large_dozer missing");
    EXPECT_NEAR(itDozer->second.price, 400000.0, 1e-6, "gh_large_dozer price overridden");
    EXPECT_TRUE(!itDozer->second.free, "gh_large_dozer not free");
    EXPECT_TRUE(itDozer->second.tagline_en == "Heavy \"GradeMaster\" dozer #1", "gh_large_dozer tagline_en preserved");
    EXPECT_TRUE(itDozer->second.tagline_ru == "Тяжёлый бульдозер №1", "gh_large_dozer tagline_ru preserved");

    auto itFlag = cfg.items.find("free_by_flag");
    EXPECT_TRUE(itFlag != cfg.items.end(), "free_by_flag missing");
    EXPECT_NEAR(itFlag->second.price, 42000.0, 1e-6, "free_by_flag overridden price");
    EXPECT_TRUE(!itFlag->second.free, "local price override must clear free=true");

    auto itZero = cfg.items.find("free_by_zero");
    EXPECT_TRUE(itZero != cfg.items.end(), "free_by_zero missing");
    EXPECT_NEAR(itZero->second.price, 0.0, 1e-6, "free_by_zero price == 0");

    auto itQuoted = cfg.items.find("quoted_item");
    EXPECT_TRUE(itQuoted != cfg.items.end(), "quoted_item missing");
    EXPECT_TRUE(itQuoted->second.tagline_en == "Literal # not comment", "literal string preserved");

    // Negative/zero price_multiplier clamps safely to 1.0
    dtme::Config badMult{};
    std::string err;
    EXPECT_TRUE(dtme::ParseConfigToml("[settings]\nprice_multiplier = -2.0\n", badMult, &err), "parse negative mult");
    EXPECT_NEAR(badMult.settings.price_multiplier, 1.0, 1e-6, "invalid price_multiplier resets to 1.0");

    // Escaping and item ID validation
    const std::string escaped = dtme::EscapeTomlString("a\"b\\c\nd\te");
    EXPECT_TRUE(escaped == "a\\\"b\\\\c\\nd\\te", "EscapeTomlString mismatch");
    EXPECT_TRUE(dtme::IsValidItemId("gh_bd776gm_pat"), "valid id rejected");
    EXPECT_TRUE(!dtme::IsValidItemId(""), "empty id accepted");
    EXPECT_TRUE(!dtme::IsValidItemId("bad id/slash"), "invalid id accepted");

    std::printf("PASS: Test 1 (Config TOML parsing, .local.toml override, escaping, RU/EN)\n");
    return true;
}

// Test 2: EstimatePriceFromItemToml & RoundBalancedPrice
bool Test2_PriceEstimationAndRounding() {
    EXPECT_NEAR(dtme::RoundBalancedPrice(10.0), 250.0, 1e-6, "RoundBalancedPrice floor");
    EXPECT_NEAR(dtme::RoundBalancedPrice(730.0), 750.0, 1e-6, "RoundBalancedPrice <1000 step 50");
    EXPECT_NEAR(dtme::RoundBalancedPrice(14300.0), 14500.0, 1e-6, "RoundBalancedPrice <25000 step 500");
    EXPECT_NEAR(dtme::RoundBalancedPrice(48600.0), 49000.0, 1e-6, "RoundBalancedPrice <100000 step 1000");
    EXPECT_NEAR(dtme::RoundBalancedPrice(352600.0), 355000.0, 1e-6, "RoundBalancedPrice >=100000 step 5000");

    dtme::Settings s{};

    // Empty defaults by category
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 0, s), 180000.0, 1e-6, "empty vehicle default");
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 1, s), 12000.0, 1e-6, "empty attachment default");
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 2, s), 35000.0, 1e-6, "empty trailer default");

    // Vehicle with jaw/yield/belt/mass/power vs plain vehicle
    const std::string plainVehToml =
        "[[body]]\nmass = 25000.0\n"
        "[engine]\npower = 300000.0\n";
    const std::string crusherVehToml =
        "[[body]]\nmass = 25000.0\n"
        "[[body]]\nmass = 15000.0\n"
        "[engine]\npower = 350000.0\n"
        "[[jaw]]\nyield = 3.5\n"
        "[[belt]]\nspeed = 4.0\n";

    const double plainPrice   = dtme::EstimatePriceFromItemToml(plainVehToml, 0, s);
    const double crusherPrice = dtme::EstimatePriceFromItemToml(crusherVehToml, 0, s);
    EXPECT_TRUE(plainPrice >= 150000.0 && plainPrice <= 300000.0, "plain vehicle estimate range");
    EXPECT_TRUE(crusherPrice > plainPrice + 300000.0, "crusher with jaw(yield=3.5)+belt must be far costlier");

    // Trailer with container
    const std::string trailerToml =
        "[[body]]\nmass = 18000.0\n"
        "[[container]]\ncapacity = 40.0\n";
    const double trailerPrice = dtme::EstimatePriceFromItemToml(trailerToml, 2, s);
    EXPECT_NEAR(trailerPrice, 54000.0, 1e-6, "trailer with container estimate");

    // Attachment with rams + jaw
    const std::string attachToml =
        "[[body]]\nmass = 2000.0\n"
        "[[ram]]\nforce = 50000\n"
        "[[ram]]\nforce = 50000\n"
        "[[jaw]]\nyield = 1.0\n";
    const double attachPrice = dtme::EstimatePriceFromItemToml(attachToml, 1, s);
    EXPECT_NEAR(attachPrice, 34000.0, 1e-6, "attachment with 2 rams + jaw estimate");

    std::printf("PASS: Test 2 (EstimatePriceFromItemToml & RoundBalancedPrice)\n");
    return true;
}

// Test 3: BuildModShopToml output validity, free skip, auto-pricing
bool Test3_BuildModShopToml() {
    dtme::Config cfg{};
    cfg.settings.price_multiplier = 1.0;
    cfg.settings.auto_price_unlisted = true;

    dtme::ItemPriceRule rDozer{};
    rDozer.price = 350000.0;
    rDozer.tagline_en = "Heavy \"Crawler\" Dozer";
    rDozer.tagline_ru = "Тяжёлый бульдозер";
    cfg.items["gh_large_dozer"] = rDozer;

    dtme::ItemPriceRule rFree{};
    rFree.price = 10000.0;
    rFree.free = true;
    cfg.items["kept_free_item"] = rFree;

    dtme::ItemPriceRule rZero{};
    rZero.price = 0.0;
    cfg.items["zero_price_item"] = rZero;

    std::vector<dtme::StationItemInfo> modItems = {
        { "gh_large_dozer", "GH Large Dozer", 0 },
        { "kept_free_item", "Freebie", 0 },
        { "zero_price_item", "Zeroed", 1 },
        { "future_mod_crusher", "Future Crusher", 0 },
        { "future_mod_bucket", "Future Bucket", 1 },
        { "invalid id!", "Bad", 0 },
    };

    std::unordered_map<std::string, std::string> unlistedTomls;
    unlistedTomls["future_mod_crusher"] =
        "[[body]]\nmass = 30000\n"
        "[engine]\npower = 400000\n"
        "[[jaw]]\nyield = 2.5\n";

    const dtme::BuiltShopAppend builtEn = dtme::BuildModShopToml(cfg, modItems, false, &unlistedTomls);
    EXPECT_EQ_U64(builtEn.explicit_count, 1, "explicit_count");
    EXPECT_EQ_U64(builtEn.auto_priced_count, 2, "auto_priced_count");
    EXPECT_EQ_U64(builtEn.skipped_free_count, 2, "skipped_free_count");

    EXPECT_TRUE(builtEn.toml_text.find("[gh_large_dozer]\nprice = 350000.0\ntagline = \"Heavy \\\"Crawler\\\" Dozer\"\n") != std::string::npos,
                "explicit EN section format");
    EXPECT_TRUE(builtEn.toml_text.find("[kept_free_item]") == std::string::npos, "free item must be skipped");
    EXPECT_TRUE(builtEn.toml_text.find("[zero_price_item]") == std::string::npos, "zero-price item must be skipped");
    EXPECT_TRUE(builtEn.toml_text.find("[future_mod_crusher]\n") != std::string::npos, "unlisted crusher emitted");
    EXPECT_TRUE(builtEn.toml_text.find("[future_mod_bucket]\nprice = 12000.0\n") != std::string::npos, "unlisted bucket fallback emitted");
    EXPECT_TRUE(builtEn.toml_text.find("invalid id!") == std::string::npos, "invalid id must be skipped");

    // Re-parse emitted TOML with our own parser to guarantee strict TOML validity!
    dtme::Config reparsed{};
    std::string parseErr;
    EXPECT_TRUE(dtme::ParseConfigToml(builtEn.toml_text, reparsed, &parseErr), "emitted TOML must re-parse cleanly");
    EXPECT_EQ_U64(reparsed.items.size(), 3, "reparsed item count");

    // Verify RU tagline selection
    const dtme::BuiltShopAppend builtRu = dtme::BuildModShopToml(cfg, modItems, true, &unlistedTomls);
    EXPECT_TRUE(builtRu.toml_text.find("tagline = \"Тяжёлый бульдозер\"") != std::string::npos, "RU tagline emitted");

    // Verify auto_price_unlisted = false skips unlisted items
    cfg.settings.auto_price_unlisted = false;
    const dtme::BuiltShopAppend builtNoAuto = dtme::BuildModShopToml(cfg, modItems, false, &unlistedTomls);
    EXPECT_EQ_U64(builtNoAuto.explicit_count, 1, "no-auto explicit_count");
    EXPECT_EQ_U64(builtNoAuto.auto_priced_count, 0, "no-auto auto_priced_count");
    EXPECT_EQ_U64(builtNoAuto.skipped_free_count, 2, "no-auto skipped_free_count");

    std::printf("PASS: Test 3 (BuildModShopToml formatting, free skip, auto-pricing, RU/EN)\n");
    return true;
}

// Test 4: Real dirttown.exe PE .text extraction + ResolveTargetsFromText asserting all 13 targets
bool Test4_RealBinaryAobResolution(const std::wstring& exePath) {
    // Negative sanity check first: empty buffer must fail cleanly
    {
        dtme::ResolvedTargets bad{};
        std::string diag;
        EXPECT_TRUE(!dtme::ResolveTargetsFromText(nullptr, 0, 0x140001000ULL, bad, &diag), "empty buffer must fail");
        EXPECT_TRUE(!diag.empty(), "diagnostic must be populated on failure");
    }

    std::vector<uint8_t> exeBytes;
    if (!ReadWholeFile(exePath, exeBytes)) {
        wchar_t ciEnv[16]{};
        const DWORD ciLen = GetEnvironmentVariableW(L"CI", ciEnv, 16);
        if (exePath == L"--skip-game-exe" || (ciLen > 0 && ciLen < 16)) {
            std::printf("SKIP: Test 4 (dirttown.exe not present in CI environment)\n");
            return true;
        }
        std::fprintf(stderr, "FAIL: Could not read dirttown.exe at %ls\n", exePath.c_str());
        ++g_failures;
        return false;
    }

    EXPECT_TRUE(exeBytes.size() > sizeof(IMAGE_DOS_HEADER), "exe too small");
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exeBytes.data());
    EXPECT_TRUE(dos->e_magic == IMAGE_DOS_SIGNATURE, "invalid DOS magic");
    EXPECT_TRUE(static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) <= exeBytes.size(), "invalid e_lfanew");

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(exeBytes.data() + dos->e_lfanew);
    EXPECT_TRUE(nt->Signature == IMAGE_NT_SIGNATURE, "invalid NT signature");
    EXPECT_TRUE(nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC, "not PE64");

    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);
    const IMAGE_SECTION_HEADER* textSec = nullptr;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char nameBuf[9]{};
        std::memcpy(nameBuf, sections[i].Name, 8);
        if (std::strcmp(nameBuf, ".text") == 0) {
            textSec = &sections[i];
            break;
        }
    }
    EXPECT_TRUE(textSec != nullptr, ".text section not found in dirttown.exe");

    const size_t rawOff = static_cast<size_t>(textSec->PointerToRawData);
    const size_t textSize = textSec->Misc.VirtualSize > 0
        ? (std::min)(static_cast<size_t>(textSec->Misc.VirtualSize), static_cast<size_t>(textSec->SizeOfRawData))
        : static_cast<size_t>(textSec->SizeOfRawData);
    EXPECT_TRUE(rawOff + textSize <= exeBytes.size(), ".text exceeds file size");

    const uintptr_t textVA = static_cast<uintptr_t>(nt->OptionalHeader.ImageBase) +
                             static_cast<uintptr_t>(textSec->VirtualAddress);

    dtme::ResolvedTargets t{};
    std::string diag;
    if (!dtme::ResolveTargetsFromText(exeBytes.data() + rawOff, textSize, textVA, t, &diag)) {
        std::fprintf(stderr, "FAIL: ResolveTargetsFromText failed: %s\n", diag.c_str());
        ++g_failures;
        return false;
    }

    EXPECT_EQ_U64(t.is_owned,          0x140d601d0ULL, "is_owned");
    EXPECT_EQ_U64(t.is_owned_mod_tail, 0x140d602c5ULL, "is_owned_mod_tail");
    EXPECT_EQ_U64(t.jmp_rel8,          0x1EULL,        "jmp_rel8");
    EXPECT_EQ_U64(t.find_shop_entry,   0x1400e5aa0ULL, "find_shop_entry");
    EXPECT_EQ_U64(t.load_shop,         0x1400e5720ULL, "load_shop");
    EXPECT_EQ_U64(t.parse_shop,        0x1400e2b10ULL, "parse_shop");
    EXPECT_EQ_U64(t.shop_singleton,    0x141fdd530ULL, "shop_singleton");
    EXPECT_EQ_U64(t.shop_once_guard,   0x141fdd520ULL, "shop_once_guard");
    EXPECT_EQ_U64(t.shop_dtor,         0x1400db370ULL, "shop_dtor");
    EXPECT_EQ_U64(t.station_items,     0x140591cf0ULL, "station_items");
    EXPECT_EQ_U64(t.get_mod_registry,  0x1404a8a50ULL, "get_mod_registry");
    EXPECT_EQ_U64(t.find_mod_item,     0x140493e50ULL, "find_mod_item");
    EXPECT_EQ_U64(t.get_mod_gen,       0x140494130ULL, "get_mod_gen");

    // Ambiguity guard test: duplicate buffer must fail with ambiguous diagnostic!
    {
        std::vector<uint8_t> dupBuf(textSize * 2);
        std::memcpy(dupBuf.data(), exeBytes.data() + rawOff, textSize);
        std::memcpy(dupBuf.data() + textSize, exeBytes.data() + rawOff, textSize);
        dtme::ResolvedTargets dupOut{};
        std::string dupDiag;
        EXPECT_TRUE(!dtme::ResolveTargetsFromText(dupBuf.data(), dupBuf.size(), textVA, dupOut, &dupDiag),
                    "duplicated .text must fail uniqueness check");
        EXPECT_TRUE(dupDiag.find("ambiguous") != std::string::npos,
                    "duplicated .text diagnostic must mention ambiguous");
    }

    std::printf("PASS: Test 4 (All 13 AOB targets verified against real dirttown.exe + uniqueness guard)\n");
    return true;
}

// Test 5 (optional when VERSION.dll path is provided): KERNEL32.dll-only imports + 17 forwarder exports
bool Test5_VersionDllPeVerification(const std::wstring& dllPath) {
    static constexpr const char* kExpectedExports[17] = {
        "GetFileVersionInfoA",
        "GetFileVersionInfoByHandle",
        "GetFileVersionInfoExA",
        "GetFileVersionInfoExW",
        "GetFileVersionInfoSizeA",
        "GetFileVersionInfoSizeExA",
        "GetFileVersionInfoSizeExW",
        "GetFileVersionInfoSizeW",
        "GetFileVersionInfoW",
        "VerFindFileA",
        "VerFindFileW",
        "VerInstallFileA",
        "VerInstallFileW",
        "VerLanguageNameA",
        "VerLanguageNameW",
        "VerQueryValueA",
        "VerQueryValueW"
    };

    std::vector<uint8_t> img;
    if (!ReadWholeFile(dllPath, img)) {
        std::fprintf(stderr, "FAIL: Could not read VERSION.dll at %ls\n", dllPath.c_str());
        ++g_failures;
        return false;
    }

    EXPECT_TRUE(img.size() > sizeof(IMAGE_DOS_HEADER), "dll too small");
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(img.data());
    EXPECT_TRUE(dos->e_magic == IMAGE_DOS_SIGNATURE, "dll DOS magic");

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(img.data() + dos->e_lfanew);
    EXPECT_TRUE(nt->Signature == IMAGE_NT_SIGNATURE && nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC,
                "dll PE64 headers");
    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);

    // 1. Verify strictly KERNEL32.dll-only imports
    const IMAGE_DATA_DIRECTORY& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    EXPECT_TRUE(impDir.VirtualAddress != 0 && impDir.Size >= sizeof(IMAGE_IMPORT_DESCRIPTOR),
                "missing import directory");

    size_t impOff = 0;
    EXPECT_TRUE(RvaToFileOffset(nt, sections, impDir.VirtualAddress, img.size(), impOff),
                "import directory RVA lookup");

    size_t importCount = 0;
    for (size_t pos = impOff; pos + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= img.size(); pos += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        IMAGE_IMPORT_DESCRIPTOR desc{};
        std::memcpy(&desc, img.data() + pos, sizeof(desc));
        if (desc.Name == 0 && desc.FirstThunk == 0 && desc.OriginalFirstThunk == 0) {
            break;
        }
        std::string dllName;
        EXPECT_TRUE(ReadCStringAtRva(img, nt, sections, desc.Name, dllName), "read imported DLL name");
        if (_stricmp(dllName.c_str(), "KERNEL32.dll") != 0) {
            std::fprintf(stderr, "FAIL: Forbidden non-KERNEL32 import found in VERSION.dll: %s\n", dllName.c_str());
            ++g_failures;
            return false;
        }
        ++importCount;
    }
    EXPECT_EQ_U64(importCount, 1, "expected exactly 1 imported DLL (KERNEL32.dll)");

    const IMAGE_DATA_DIRECTORY& delayDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    EXPECT_EQ_U64(delayDir.Size, 0, "delay-load import directory must be empty");

    // 2. Verify all 17 forwarder exports to C:\Windows\System32\version.*
    const IMAGE_DATA_DIRECTORY& expDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    EXPECT_TRUE(expDir.VirtualAddress != 0 && expDir.Size >= sizeof(IMAGE_EXPORT_DIRECTORY),
                "missing export directory");

    size_t expOff = 0;
    EXPECT_TRUE(RvaToFileOffset(nt, sections, expDir.VirtualAddress, img.size(), expOff),
                "export directory RVA lookup");

    IMAGE_EXPORT_DIRECTORY ed{};
    std::memcpy(&ed, img.data() + expOff, sizeof(ed));
    EXPECT_EQ_U64(ed.NumberOfFunctions, 17, "export NumberOfFunctions");
    EXPECT_EQ_U64(ed.NumberOfNames, 17, "export NumberOfNames");

    size_t funcsOff = 0;
    size_t namesOff = 0;
    size_t ordsOff  = 0;
    EXPECT_TRUE(RvaToFileOffset(nt, sections, ed.AddressOfFunctions, img.size(), funcsOff), "AddressOfFunctions");
    EXPECT_TRUE(RvaToFileOffset(nt, sections, ed.AddressOfNames, img.size(), namesOff), "AddressOfNames");
    EXPECT_TRUE(RvaToFileOffset(nt, sections, ed.AddressOfNameOrdinals, img.size(), ordsOff), "AddressOfNameOrdinals");

    bool seen[17]{};
    for (DWORD i = 0; i < ed.NumberOfNames; ++i) {
        DWORD nameRva = 0;
        WORD ordIdx = 0;
        std::memcpy(&nameRva, img.data() + namesOff + static_cast<size_t>(i) * sizeof(DWORD), sizeof(DWORD));
        std::memcpy(&ordIdx, img.data() + ordsOff + static_cast<size_t>(i) * sizeof(WORD), sizeof(WORD));
        EXPECT_TRUE(ordIdx < ed.NumberOfFunctions, "ordinal index bounds");

        DWORD funcRva = 0;
        std::memcpy(&funcRva, img.data() + funcsOff + static_cast<size_t>(ordIdx) * sizeof(DWORD), sizeof(DWORD));

        // Forwarded export must point inside the export directory range
        EXPECT_TRUE(funcRva >= expDir.VirtualAddress && funcRva < expDir.VirtualAddress + expDir.Size,
                    "export is not a PE forwarder");

        std::string expName;
        std::string forwardTarget;
        EXPECT_TRUE(ReadCStringAtRva(img, nt, sections, nameRva, expName), "read export name");
        EXPECT_TRUE(ReadCStringAtRva(img, nt, sections, funcRva, forwardTarget), "read forwarder string");

        const DWORD actualOrd = ed.Base + static_cast<DWORD>(ordIdx);
        EXPECT_TRUE(actualOrd >= 1 && actualOrd <= 17, "ordinal 1..17");
        const size_t expectedIdx = static_cast<size_t>(actualOrd - 1);
        EXPECT_TRUE(expName == kExpectedExports[expectedIdx], "export name/ordinal mismatch");

        const std::string expectedForward = std::string("C:\\Windows\\System32\\version.") + expName;
        if (_stricmp(forwardTarget.c_str(), expectedForward.c_str()) != 0) {
            std::fprintf(stderr, "FAIL: Export %s forwards to '%s', expected '%s'\n",
                         expName.c_str(), forwardTarget.c_str(), expectedForward.c_str());
            ++g_failures;
            return false;
        }
        seen[expectedIdx] = true;
    }

    for (size_t i = 0; i < 17; ++i) {
        EXPECT_TRUE(seen[i], "missing one of the 17 version.dll exports");
    }

    // 3. Runtime passive-proxy check: LoadLibraryW inside test_mod_economy.exe must resolve exports without touching hooks/log
    HMODULE mod = LoadLibraryW(dllPath.c_str());
    EXPECT_TRUE(mod != nullptr, "LoadLibraryW(VERSION.dll) failed");
    for (size_t i = 0; i < 17; ++i) {
        FARPROC p = GetProcAddress(mod, kExpectedExports[i]);
        if (!p) {
            std::fprintf(stderr, "FAIL: GetProcAddress(%s) returned NULL\n", kExpectedExports[i]);
            FreeLibrary(mod);
            ++g_failures;
            return false;
        }
    }
    FreeLibrary(mod);

    std::printf("PASS: Test 5 (VERSION.dll strictly KERNEL32.dll-only + all 17 forwarders verified)\n");
    return true;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);

    std::wstring dllPath;
    std::wstring exePath = L"G:\\Steam\\steamapps\\common\\Dirt Town\\dirttown.exe";

    if (argc >= 2 && argv[1] && argv[1][0] != L'\0') {
        dllPath = argv[1];
    }
    if (argc >= 3 && argv[2] && argv[2][0] != L'\0') {
        exePath = argv[2];
    }

    Test1_ConfigParsingAndOverrides();
    Test2_PriceEstimationAndRounding();
    Test3_BuildModShopToml();
    Test4_RealBinaryAobResolution(exePath);

    if (!dllPath.empty()) {
        Test5_VersionDllPeVerification(dllPath);
    } else {
        std::printf("SKIP: Test 5 (pass path to VERSION.dll as argv[1] to verify PE imports/exports)\n");
    }

    if (g_failures > 0) {
        std::fprintf(stderr, "\nTOTAL FAILURES: %d\n", g_failures);
        return 1;
    }

    std::printf("\nALL TESTS PASSED\n");
    return 0;
}
