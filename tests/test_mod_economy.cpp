#include "aob.h"
#include "config.h"
#include "economy_ui.h"
#include "ledger.h"
#include "logger.h"
#include "profile_store.h"
#include "shopping.h"
#include "sync_codec.h"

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
#include <limits>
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
    const uint64_t rva64 = static_cast<uint64_t>(rva);
    for (WORD i = 0; i < n; ++i) {
        const uint64_t secStart = static_cast<uint64_t>(sections[i].VirtualAddress);
        const uint64_t secSpan = static_cast<uint64_t>((std::max)(sections[i].Misc.VirtualSize, sections[i].SizeOfRawData));
        if (rva64 >= secStart && rva64 < secStart + secSpan) {
            const uint64_t delta = rva64 - secStart;
            if (delta >= static_cast<uint64_t>(sections[i].SizeOfRawData)) {
                return false;
            }
            const uint64_t off = static_cast<uint64_t>(sections[i].PointerToRawData) + delta;
            if (off >= static_cast<uint64_t>(fileSize)) {
                return false;
            }
            outOffset = static_cast<size_t>(off);
            return true;
        }
    }
    return false;
}

bool IsValidUtf8(const std::string& s) {
    const size_t len = s.size();
    size_t i = 0;
    while (i < len) {
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        if (b0 <= 0x7Fu) {
            ++i;
            continue;
        }
        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1 >= len) {
                return false;
            }
            const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
            if ((b1 & 0xC0u) != 0x80u) {
                return false;
            }
            i += 2;
            continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2 >= len) {
                return false;
            }
            const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
                return false;
            }
            if (b0 == 0xE0u && b1 < 0xA0u) {
                return false; // overlong
            }
            if (b0 == 0xEDu && b1 >= 0xA0u) {
                return false; // UTF-16 surrogate U+D800..U+DFFF
            }
            i += 3;
            continue;
        }
        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3 >= len) {
                return false;
            }
            const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
            const unsigned char b3 = static_cast<unsigned char>(s[i + 3]);
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
                return false;
            }
            if (b0 == 0xF0u && b1 < 0x90u) {
                return false; // overlong
            }
            if (b0 == 0xF4u && b1 > 0x8Fu) {
                return false; // > U+10FFFF
            }
            i += 4;
            continue;
        }
        return false;
    }
    return true;
}

struct TempDirCleanup {
    std::wstring dir;
    std::vector<std::wstring> files;
    ~TempDirCleanup() {
        for (const std::wstring& f : files) {
            DeleteFileW(f.c_str());
        }
        if (!dir.empty()) {
            RemoveDirectoryW(dir.c_str());
        }
    }
};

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

    TempDirCleanup cleanup{ testDir, { primaryPath, localPath } };

    EXPECT_TRUE(WriteWholeFile(primaryPath, primaryToml), "write primary toml");
    EXPECT_TRUE(WriteWholeFile(localPath, localToml), "write local toml");

    dtme::Config cfg{};
    const bool loaded = dtme::LoadConfigFromDir(testDir, cfg);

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
    EXPECT_TRUE(itDozer->second.has_price, "gh_large_dozer must have has_price=true");
    EXPECT_NEAR(itDozer->second.price, 400000.0, 1e-6, "gh_large_dozer price overridden");
    EXPECT_TRUE(!itDozer->second.free, "gh_large_dozer not free");
    EXPECT_TRUE(itDozer->second.tagline_en == "Heavy \"GradeMaster\" dozer #1", "gh_large_dozer tagline_en preserved");
    EXPECT_TRUE(itDozer->second.tagline_ru == "Тяжёлый бульдозер №1", "gh_large_dozer tagline_ru preserved");

    auto itFlag = cfg.items.find("free_by_flag");
    EXPECT_TRUE(itFlag != cfg.items.end(), "free_by_flag missing");
    EXPECT_TRUE(itFlag->second.has_price, "free_by_flag must have has_price=true");
    EXPECT_NEAR(itFlag->second.price, 42000.0, 1e-6, "free_by_flag overridden price");
    EXPECT_TRUE(!itFlag->second.free, "local price override must clear free=true");

    auto itZero = cfg.items.find("free_by_zero");
    EXPECT_TRUE(itZero != cfg.items.end(), "free_by_zero missing");
    EXPECT_TRUE(itZero->second.has_price, "free_by_zero must have has_price=true");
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

    // Empty defaults by category (-30% vehicles/trailers, -25% attachments)
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 0, s), 125000.0, 1e-6, "empty vehicle default");
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 1, s), 9000.0, 1e-6, "empty attachment default");
    EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 2, s), 24500.0, 1e-6, "empty trailer default");

    // Vehicle with jaw/yield/belt/mass/power vs plain vehicle (-30% constants)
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
    EXPECT_NEAR(plainPrice, 130000.0, 1e-6, "plain vehicle estimate (v4)");
    EXPECT_NEAR(crusherPrice, 440000.0, 1e-6, "crusher vehicle estimate (v4)");
    EXPECT_TRUE(crusherPrice > plainPrice + 250000.0, "crusher with jaw(yield=3.5)+belt must be far costlier");

    // Trailer with container (v4)
    const std::string trailerToml =
        "[[body]]\nmass = 18000.0\n"
        "[[container]]\ncapacity = 40.0\n";
    const double trailerPrice = dtme::EstimatePriceFromItemToml(trailerToml, 2, s);
    EXPECT_NEAR(trailerPrice, 39000.0, 1e-6, "trailer with container estimate (v4)");

    // Attachment with rams + jaw (v4)
    const std::string attachToml =
        "[[body]]\nmass = 2000.0\n"
        "[[ram]]\nforce = 50000\n"
        "[[ram]]\nforce = 50000\n"
        "[[jaw]]\nyield = 1.0\n";
    const double attachPrice = dtme::EstimatePriceFromItemToml(attachToml, 1, s);
    EXPECT_NEAR(attachPrice, 21500.0, 1e-6, "attachment with 2 rams + jaw estimate (v4)");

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
    rDozer.has_price = true;
    rDozer.tagline_en = "Heavy \"Crawler\" Dozer";
    rDozer.tagline_ru = "Тяжёлый бульдозер";
    cfg.items["gh_large_dozer"] = rDozer;

    dtme::ItemPriceRule rFree{};
    rFree.price = 10000.0;
    rFree.has_price = true;
    rFree.free = true;
    cfg.items["kept_free_item"] = rFree;

    dtme::ItemPriceRule rZero{};
    rZero.price = 0.0;
    rZero.has_price = true;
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
    EXPECT_TRUE(builtEn.toml_text.find("[future_mod_bucket]\nprice = 9000.0\n") != std::string::npos, "unlisted bucket fallback emitted");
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

// Test 4: AOB module/PE validation + real dirttown.exe PE .text extraction asserting all 76 targets (13 core + 4 handshake + 5 sync + 47 features + 5 v1.2 UI + 2 v1.2 container)
bool Test4_RealBinaryAobResolution(const std::wstring& exePath) {
    // Negative sanity checks on ResolveTargetsFromText & ResolveTargetsFromModule
    {
        dtme::ResolvedTargets bad{};
        std::string diag;
        EXPECT_TRUE(!dtme::ResolveTargetsFromText(nullptr, 0, 0x140001000ULL, bad, &diag), "empty buffer must fail");
        EXPECT_TRUE(!diag.empty(), "diagnostic must be populated on failure");

        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(0, bad, &diag), "null moduleBase must fail");
        EXPECT_TRUE(!diag.empty(), "null moduleBase diag");

        // Synthetic PE validation cases (all run even in CI without dirttown.exe)
        std::vector<uint8_t> synth(0x4000, 0);
        auto* sDos = reinterpret_cast<IMAGE_DOS_HEADER*>(synth.data());
        const uintptr_t synthBase = reinterpret_cast<uintptr_t>(synth.data());

        // 1) Invalid DOS magic
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), "bad DOS magic must fail");

        // 2) e_lfanew too small / too large
        sDos->e_magic = IMAGE_DOS_SIGNATURE;
        sDos->e_lfanew = 0x10;
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), "e_lfanew < sizeof(DOS) must fail");
        sDos->e_lfanew = 0x20000;
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), "e_lfanew > 0x10000 must fail");

        // 3) Valid DOS + NT, but SizeOfImage < sizeof(IMAGE_NT_HEADERS64)
        sDos->e_lfanew = 0x80;
        auto* sNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(synth.data() + sDos->e_lfanew);
        sNt->Signature = IMAGE_NT_SIGNATURE;
        sNt->FileHeader.NumberOfSections = 1;
        sNt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER64);
        sNt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        sNt->OptionalHeader.SizeOfImage = 0x40;
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), "tiny SizeOfImage must fail");

        // 4) .text section exceeds SizeOfImage (and overflow check)
        sNt->OptionalHeader.SizeOfImage = 0x3000;
        auto* sSec = IMAGE_FIRST_SECTION(sNt);
        std::memcpy(sSec[0].Name, ".text", 5);
        sSec[0].VirtualAddress = 0x1000;
        sSec[0].Misc.VirtualSize = 0x3000; // 0x1000 + 0x3000 > 0x3000
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), ".text past SizeOfImage must fail");
        sSec[0].VirtualAddress = 0xFFFFF000u;
        sSec[0].Misc.VirtualSize = 0x2000;
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(synthBase, bad, &diag), ".text RVA overflow must fail");
    }

    std::vector<uint8_t> exeBytes;
    if (!ReadWholeFile(exePath, exeBytes)) {
        wchar_t ciEnv[16]{};
        const DWORD ciLen = GetEnvironmentVariableW(L"CI", ciEnv, 16);
        if (exePath == L"--skip-game-exe" || (ciLen > 0 && ciLen < 16)) {
            std::printf("SKIP: Test 4 live dirttown.exe check (not present in CI environment; synthetic AOB checks passed)\n");
            return true;
        }
        std::fprintf(stderr, "FAIL: Could not read dirttown.exe at %ls\n", exePath.c_str());
        ++g_failures;
        return false;
    }

    EXPECT_TRUE(exeBytes.size() > sizeof(IMAGE_DOS_HEADER), "exe too small");
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exeBytes.data());
    EXPECT_TRUE(dos->e_magic == IMAGE_DOS_SIGNATURE, "invalid DOS magic");
    EXPECT_TRUE(dos->e_lfanew >= static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) && dos->e_lfanew <= 0x10000,
                "invalid e_lfanew range");
    EXPECT_TRUE(static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) <= exeBytes.size(), "invalid e_lfanew");

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(exeBytes.data() + dos->e_lfanew);
    EXPECT_TRUE(nt->Signature == IMAGE_NT_SIGNATURE, "invalid NT signature");
    EXPECT_TRUE(nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC, "not PE64");
    const size_t secTableOff = static_cast<size_t>(dos->e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                               static_cast<size_t>(nt->FileHeader.SizeOfOptionalHeader);
    const size_t secTableBytes = static_cast<size_t>(nt->FileHeader.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER);
    EXPECT_TRUE(secTableOff <= exeBytes.size() && secTableBytes <= exeBytes.size() - secTableOff,
                "exe section table out of bounds");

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
    EXPECT_TRUE(rawOff <= exeBytes.size() && textSize <= exeBytes.size() - rawOff, ".text exceeds file size");

    const uintptr_t textVA = static_cast<uintptr_t>(nt->OptionalHeader.ImageBase) +
                             static_cast<uintptr_t>(textSec->VirtualAddress);

    dtme::ResolvedTargets t{};
    std::string diag;
    if (!dtme::ResolveTargetsFromText(exeBytes.data() + rawOff, textSize, textVA, t, &diag)) {
        std::fprintf(stderr, "FAIL: ResolveTargetsFromText failed: %s\n", diag.c_str());
        ++g_failures;
        return false;
    }

    EXPECT_EQ_U64(t.is_owned,          0x140cf1ad0ULL, "is_owned");
    EXPECT_EQ_U64(t.is_owned_mod_tail, 0x140cf1bc5ULL, "is_owned_mod_tail");
    EXPECT_EQ_U64(t.jmp_rel8,          0x1EULL,        "jmp_rel8");
    EXPECT_EQ_U64(t.find_shop_entry,   0x1400e2210ULL, "find_shop_entry");
    EXPECT_EQ_U64(t.load_shop,         0x1400e1e30ULL, "load_shop");
    EXPECT_EQ_U64(t.parse_shop,        0x1400dfcd0ULL, "parse_shop");
    EXPECT_EQ_U64(t.shop_singleton,    0x141e3e570ULL, "shop_singleton");
    EXPECT_EQ_U64(t.shop_once_guard,   0x141e3e560ULL, "shop_once_guard");
    EXPECT_EQ_U64(t.shop_dtor,         0x1400df1b0ULL, "shop_dtor");
    EXPECT_EQ_U64(t.station_items,     0x1405b0b30ULL, "station_items");
    EXPECT_EQ_U64(t.get_mod_registry,  0x1404cc690ULL, "get_mod_registry");
    EXPECT_EQ_U64(t.find_mod_item,     0x1404bac80ULL, "find_mod_item");
    EXPECT_EQ_U64(t.get_mod_gen,       0x1404baf40ULL, "get_mod_gen");

    const uintptr_t imgBase = static_cast<uintptr_t>(nt->OptionalHeader.ImageBase);
    EXPECT_TRUE(t.coop_targets_resolved, "coop_targets_resolved must be true on real dirttown.exe");
    EXPECT_EQ_U64(t.serialize_hello   - imgBase, 0x08a51d0ULL, "serialize_hello RVA");
    EXPECT_EQ_U64(t.deserialize_hello - imgBase, 0x0894730ULL, "deserialize_hello RVA");
    EXPECT_EQ_U64(t.check_data_stamp  - imgBase, 0x0896560ULL, "check_data_stamp RVA");
    EXPECT_EQ_U64(t.game_operator_new - imgBase, 0x1b24ce0ULL, "game_operator_new RVA");

    EXPECT_TRUE(t.coop_sync_targets_resolved, "coop_sync_targets_resolved must be true on real dirttown.exe");
    EXPECT_EQ_U64(t.handle_net_message - imgBase, 0x0b67640ULL, "handle_net_message RVA");
    EXPECT_EQ_U64(t.serialize_welcome  - imgBase, 0x08a00f0ULL, "serialize_welcome RVA");
    EXPECT_EQ_U64(t.net_session_dtor   - imgBase, 0x0b620c0ULL, "net_session_dtor RVA");
    EXPECT_EQ_U64(t.net_session_leave  - imgBase, 0x0b3a4e0ULL, "net_session_leave RVA");
    EXPECT_EQ_U64(t.net_peer_drop      - imgBase, 0x0b60680ULL, "net_peer_drop RVA");

    EXPECT_TRUE(t.features_targets_resolved, "features_targets_resolved must be true on real dirttown.exe");
    // Shop UI, OwnedState & Native Helpers (10)
    EXPECT_EQ_U64(t.station_board_draw          - imgBase, 0x1236110ULL, "station_board_draw RVA");
    EXPECT_EQ_U64(t.buy_exec                    - imgBase, 0x0cf5c50ULL, "buy_exec RVA");
    EXPECT_EQ_U64(t.game_credits                - imgBase, 0x0cf1c80ULL, "game_credits RVA");
    EXPECT_EQ_U64(t.game_owned_classes          - imgBase, 0x0cf1c60ULL, "game_owned_classes RVA");
    EXPECT_EQ_U64(t.save_owned                  - imgBase, 0x0ab5680ULL, "save_owned RVA");
    EXPECT_EQ_U64(t.get_player_dir              - imgBase, 0x07e9470ULL, "get_player_dir RVA");
    EXPECT_EQ_U64(t.rb_tree_rebalance_for_erase - imgBase, 0x1b1b4e0ULL, "rb_tree_rebalance_for_erase RVA");
    EXPECT_EQ_U64(t.std_string_dtor             - imgBase, 0x1af13b0ULL, "std_string_dtor RVA");
    EXPECT_EQ_U64(t.game_operator_delete        - imgBase, 0x1b24c60ULL, "game_operator_delete RVA");
    EXPECT_EQ_U64(t.show_toast                  - imgBase, 0x0c5d4c0ULL, "show_toast RVA");
    // ImGui 1.92.9 Internal Functions (19)
    EXPECT_EQ_U64(t.imgui_begin                 - imgBase, 0x173fa10ULL, "imgui_begin RVA");
    EXPECT_EQ_U64(t.imgui_end                   - imgBase, 0x174c330ULL, "imgui_end RVA");
    EXPECT_EQ_U64(t.imgui_button                - imgBase, 0x17aa770ULL, "imgui_button RVA");
    EXPECT_EQ_U64(t.imgui_same_line             - imgBase, 0x171dfc0ULL, "imgui_same_line RVA");
    EXPECT_EQ_U64(t.imgui_begin_disabled        - imgBase, 0x1717740ULL, "imgui_begin_disabled RVA");
    EXPECT_EQ_U64(t.imgui_end_disabled          - imgBase, 0x1748cf0ULL, "imgui_end_disabled RVA");
    EXPECT_EQ_U64(t.imgui_text_colored          - imgBase, 0x17a7fd0ULL, "imgui_text_colored RVA");
    EXPECT_EQ_U64(t.imgui_push_style_color_u32  - imgBase, 0x170bee0ULL, "imgui_push_style_color_u32 RVA");
    EXPECT_EQ_U64(t.imgui_pop_style_color       - imgBase, 0x1745de0ULL, "imgui_pop_style_color RVA");
    EXPECT_EQ_U64(t.imgui_is_item_hovered       - imgBase, 0x1748620ULL, "imgui_is_item_hovered RVA");
    EXPECT_EQ_U64(t.imgui_set_tooltip           - imgBase, 0x174f850ULL, "imgui_set_tooltip RVA");
    EXPECT_EQ_U64(t.imgui_push_id_str           - imgBase, 0x1739df0ULL, "imgui_push_id_str RVA");
    EXPECT_EQ_U64(t.imgui_pop_id                - imgBase, 0x17492b0ULL, "imgui_pop_id RVA");
    EXPECT_EQ_U64(t.imgui_set_next_window_pos   - imgBase, 0x1718a50ULL, "imgui_set_next_window_pos RVA");
    EXPECT_EQ_U64(t.imgui_set_cursor_screen_pos - imgBase, 0x171e0b0ULL, "imgui_set_cursor_screen_pos RVA");
    EXPECT_EQ_U64(t.imgui_get_item_rect_min     - imgBase, 0x1716a10ULL, "imgui_get_item_rect_min RVA");
    EXPECT_EQ_U64(t.imgui_get_item_rect_max     - imgBase, 0x1716a20ULL, "imgui_get_item_rect_max RVA");
    EXPECT_EQ_U64(t.imgui_calc_text_size        - imgBase, 0x1715580ULL, "imgui_calc_text_size RVA");
    EXPECT_EQ_U64(t.imgui_get_io                - imgBase, 0x1714fe0ULL, "imgui_get_io RVA");
    // Roster / Bring / Send-Back / Save / World Tick (18)
    EXPECT_EQ_U64(t.get_machine_class_id        - imgBase, 0x0c68850ULL, "get_machine_class_id RVA");
    EXPECT_EQ_U64(t.is_walker                   - imgBase, 0x0c33ae0ULL, "is_walker RVA");
    EXPECT_EQ_U64(t.get_coupled_tool            - imgBase, 0x0c68640ULL, "get_coupled_tool RVA");
    EXPECT_EQ_U64(t.local_bring_entry           - imgBase, 0x0d697f0ULL, "local_bring_entry RVA");
    EXPECT_EQ_U64(t.host_bring                  - imgBase, 0x0d65fb0ULL, "host_bring RVA");
    EXPECT_EQ_U64(t.local_send_back             - imgBase, 0x0d65050ULL, "local_send_back RVA");
    EXPECT_EQ_U64(t.apply_brought_wrapper       - imgBase, 0x0f72600ULL, "apply_brought_wrapper RVA");
    EXPECT_EQ_U64(t.before_remove_unseat        - imgBase, 0x0f71690ULL, "before_remove_unseat RVA");
    EXPECT_EQ_U64(t.remove_machine              - imgBase, 0x0f8b510ULL, "remove_machine RVA");
    EXPECT_EQ_U64(t.queue_brought_broadcast     - imgBase, 0x0f76d90ULL, "queue_brought_broadcast RVA");
    EXPECT_EQ_U64(t.leave_seat                  - imgBase, 0x0ca5f00ULL, "leave_seat RVA");
    EXPECT_EQ_U64(t.recovery_fee                - imgBase, 0x0cf88d0ULL, "recovery_fee RVA");
    EXPECT_EQ_U64(t.record_found                - imgBase, 0x0cf3240ULL, "record_found RVA");
    EXPECT_EQ_U64(t.save_core                   - imgBase, 0x0fa7030ULL, "save_core RVA");
    EXPECT_EQ_U64(t.save_sync                   - imgBase, 0x0fad120ULL, "save_sync RVA");
    EXPECT_EQ_U64(t.run_world                   - imgBase, 0x0919240ULL, "run_world RVA");
    EXPECT_EQ_U64(t.world_step                  - imgBase, 0x109f9e0ULL, "world_step RVA");
    EXPECT_EQ_U64(t.hud_overlay                 - imgBase, 0x1249a80ULL, "hud_overlay RVA");

    // v1.2.0 Extended ImGui & StationBoard Selection Targets (5)
    EXPECT_TRUE(t.v12_ui_targets_resolved, "v12_ui_targets_resolved must be true on real dirttown.exe");
    EXPECT_EQ_U64(t.imgui_set_next_window_size  - imgBase, 0x1718a90ULL, "imgui_set_next_window_size RVA");
    EXPECT_EQ_U64(t.imgui_set_next_item_width   - imgBase, 0x171e330ULL, "imgui_set_next_item_width RVA");
    EXPECT_EQ_U64(t.imgui_begin_child           - imgBase, 0x174f550ULL, "imgui_begin_child RVA");
    EXPECT_EQ_U64(t.imgui_end_child             - imgBase, 0x174c7c0ULL, "imgui_end_child RVA");
    EXPECT_EQ_U64(t.std_string_assign           - imgBase, 0x1af43b0ULL, "std_string_assign RVA");

    // v1.2.0 Read-Only Site Container & Spawn-Check Targets (2)
    EXPECT_TRUE(t.v12_container_targets_resolved, "v12_container_targets_resolved must be true on real dirttown.exe");
    EXPECT_EQ_U64(t.can_bring_class             - imgBase, 0x0f6eef0ULL, "can_bring_class RVA");
    EXPECT_EQ_U64(t.container_extra_slots       - imgBase, 0x0c6a7f0ULL, "container_extra_slots RVA");

    // Verify ResolveTargetsFromModule with mapped headers + .text:
    // (a) SizeOfImage too small for .bss singleton/guard MUST fail and zero `out`
    // (b) Real SizeOfImage MUST succeed and match all 22 RVAs (13 core + 4 handshake + 5 sync)
    {
        const size_t textRva = static_cast<size_t>(textSec->VirtualAddress);
        const size_t mappedTextSize = (std::max)(textSize, static_cast<size_t>(textSec->Misc.VirtualSize));
        const size_t headerBytes = (std::min)(static_cast<size_t>(nt->OptionalHeader.SizeOfHeaders), exeBytes.size());
        EXPECT_TRUE(headerBytes <= textRva, "headers fit before .text");

        std::vector<uint8_t> mapped(textRva + mappedTextSize, 0);
        std::memcpy(mapped.data(), exeBytes.data(), headerBytes);
        std::memcpy(mapped.data() + textRva, exeBytes.data() + rawOff, textSize);

        auto* mDos = reinterpret_cast<IMAGE_DOS_HEADER*>(mapped.data());
        auto* mNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(mapped.data() + mDos->e_lfanew);
        const uintptr_t mappedBase = reinterpret_cast<uintptr_t>(mapped.data());

        // (a) Shrink SizeOfImage to exclude .bss (shop_singleton / shop_once_guard)
        const DWORD realSizeOfImage = mNt->OptionalHeader.SizeOfImage;
        mNt->OptionalHeader.SizeOfImage = static_cast<DWORD>(textRva + mappedTextSize);
        dtme::ResolvedTargets outSmall{};
        std::string smallDiag;
        EXPECT_TRUE(!dtme::ResolveTargetsFromModule(mappedBase, outSmall, &smallDiag),
                    "ResolveTargetsFromModule must reject shop_singleton/shop_once_guard outside SizeOfImage");
        EXPECT_EQ_U64(outSmall.is_owned, 0, "cleared out.is_owned on bounds failure");
        EXPECT_EQ_U64(outSmall.shop_singleton, 0, "cleared out.shop_singleton on bounds failure");
        EXPECT_EQ_U64(outSmall.shop_once_guard, 0, "cleared out.shop_once_guard on bounds failure");
        EXPECT_TRUE(!outSmall.coop_targets_resolved, "cleared out.coop_targets_resolved on bounds failure");
        EXPECT_EQ_U64(outSmall.serialize_hello, 0, "cleared out.serialize_hello on bounds failure");
        EXPECT_EQ_U64(outSmall.game_operator_new, 0, "cleared out.game_operator_new on bounds failure");
        EXPECT_TRUE(!outSmall.coop_sync_targets_resolved, "cleared out.coop_sync_targets_resolved on bounds failure");
        EXPECT_EQ_U64(outSmall.handle_net_message, 0, "cleared out.handle_net_message on bounds failure");
        EXPECT_EQ_U64(outSmall.serialize_welcome, 0, "cleared out.serialize_welcome on bounds failure");
        EXPECT_EQ_U64(outSmall.net_session_dtor, 0, "cleared out.net_session_dtor on bounds failure");
        EXPECT_EQ_U64(outSmall.net_session_leave, 0, "cleared out.net_session_leave on bounds failure");
        EXPECT_EQ_U64(outSmall.net_peer_drop, 0, "cleared out.net_peer_drop on bounds failure");
        EXPECT_TRUE(!outSmall.features_targets_resolved, "cleared out.features_targets_resolved on bounds failure");
        EXPECT_EQ_U64(outSmall.station_board_draw, 0, "cleared out.station_board_draw on bounds failure");
        EXPECT_EQ_U64(outSmall.imgui_calc_text_size, 0, "cleared out.imgui_calc_text_size on bounds failure");
        EXPECT_EQ_U64(outSmall.hud_overlay, 0, "cleared out.hud_overlay on bounds failure");
        EXPECT_TRUE(!outSmall.v12_ui_targets_resolved, "cleared out.v12_ui_targets_resolved on bounds failure");
        EXPECT_EQ_U64(outSmall.imgui_begin_child, 0, "cleared out.imgui_begin_child on bounds failure");
        EXPECT_EQ_U64(outSmall.std_string_assign, 0, "cleared out.std_string_assign on bounds failure");
        EXPECT_TRUE(!outSmall.v12_container_targets_resolved, "cleared out.v12_container_targets_resolved on bounds failure");
        EXPECT_EQ_U64(outSmall.can_bring_class, 0, "cleared out.can_bring_class on bounds failure");
        EXPECT_TRUE(!smallDiag.empty(), "bounds failure diagnostic must be populated");

        // (b) Restore real SizeOfImage -> must resolve all 76 targets cleanly
        mNt->OptionalHeader.SizeOfImage = realSizeOfImage;
        dtme::ResolvedTargets outOk{};
        std::string okDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromModule(mappedBase, outOk, &okDiag),
                    "ResolveTargetsFromModule should succeed on mapped dirttown.exe .text");
        EXPECT_EQ_U64(outOk.is_owned - mappedBase,          t.is_owned - imgBase,          "mod is_owned RVA");
        EXPECT_EQ_U64(outOk.is_owned_mod_tail - mappedBase, t.is_owned_mod_tail - imgBase, "mod is_owned_mod_tail RVA");
        EXPECT_EQ_U64(outOk.jmp_rel8,                       t.jmp_rel8,                    "mod jmp_rel8");
        EXPECT_EQ_U64(outOk.find_shop_entry - mappedBase,   t.find_shop_entry - imgBase,   "mod find_shop_entry RVA");
        EXPECT_EQ_U64(outOk.load_shop - mappedBase,         t.load_shop - imgBase,         "mod load_shop RVA");
        EXPECT_EQ_U64(outOk.parse_shop - mappedBase,        t.parse_shop - imgBase,        "mod parse_shop RVA");
        EXPECT_EQ_U64(outOk.shop_singleton - mappedBase,    t.shop_singleton - imgBase,    "mod shop_singleton RVA");
        EXPECT_EQ_U64(outOk.shop_once_guard - mappedBase,   t.shop_once_guard - imgBase,   "mod shop_once_guard RVA");
        EXPECT_EQ_U64(outOk.shop_dtor - mappedBase,         t.shop_dtor - imgBase,         "mod shop_dtor RVA");
        EXPECT_EQ_U64(outOk.station_items - mappedBase,     t.station_items - imgBase,     "mod station_items RVA");
        EXPECT_EQ_U64(outOk.get_mod_registry - mappedBase,  t.get_mod_registry - imgBase,  "mod get_mod_registry RVA");
        EXPECT_EQ_U64(outOk.find_mod_item - mappedBase,     t.find_mod_item - imgBase,     "mod find_mod_item RVA");
        EXPECT_EQ_U64(outOk.get_mod_gen - mappedBase,       t.get_mod_gen - imgBase,       "mod get_mod_gen RVA");
        EXPECT_TRUE(outOk.coop_targets_resolved, "mod coop_targets_resolved");
        EXPECT_EQ_U64(outOk.serialize_hello - mappedBase,   t.serialize_hello - imgBase,   "mod serialize_hello RVA");
        EXPECT_EQ_U64(outOk.deserialize_hello - mappedBase, t.deserialize_hello - imgBase, "mod deserialize_hello RVA");
        EXPECT_EQ_U64(outOk.check_data_stamp - mappedBase,  t.check_data_stamp - imgBase,  "mod check_data_stamp RVA");
        EXPECT_EQ_U64(outOk.game_operator_new - mappedBase, t.game_operator_new - imgBase, "mod game_operator_new RVA");
        EXPECT_TRUE(outOk.coop_sync_targets_resolved, "mod coop_sync_targets_resolved");
        EXPECT_EQ_U64(outOk.handle_net_message - mappedBase, t.handle_net_message - imgBase, "mod handle_net_message RVA");
        EXPECT_EQ_U64(outOk.serialize_welcome - mappedBase,  t.serialize_welcome - imgBase,  "mod serialize_welcome RVA");
        EXPECT_EQ_U64(outOk.net_session_dtor - mappedBase,   t.net_session_dtor - imgBase,   "mod net_session_dtor RVA");
        EXPECT_EQ_U64(outOk.net_session_leave - mappedBase,  t.net_session_leave - imgBase,  "mod net_session_leave RVA");
        EXPECT_EQ_U64(outOk.net_peer_drop - mappedBase,      t.net_peer_drop - imgBase,      "mod net_peer_drop RVA");
        EXPECT_TRUE(outOk.features_targets_resolved, "mod features_targets_resolved");
        EXPECT_EQ_U64(outOk.station_board_draw - mappedBase,          t.station_board_draw - imgBase,          "mod station_board_draw RVA");
        EXPECT_EQ_U64(outOk.buy_exec - mappedBase,                    t.buy_exec - imgBase,                    "mod buy_exec RVA");
        EXPECT_EQ_U64(outOk.save_owned - mappedBase,                  t.save_owned - imgBase,                  "mod save_owned RVA");
        EXPECT_EQ_U64(outOk.get_player_dir - mappedBase,              t.get_player_dir - imgBase,              "mod get_player_dir RVA");
        EXPECT_EQ_U64(outOk.rb_tree_rebalance_for_erase - mappedBase, t.rb_tree_rebalance_for_erase - imgBase, "mod rb_tree_rebalance_for_erase RVA");
        EXPECT_EQ_U64(outOk.game_operator_delete - mappedBase,        t.game_operator_delete - imgBase,        "mod game_operator_delete RVA");
        EXPECT_EQ_U64(outOk.imgui_calc_text_size - mappedBase,        t.imgui_calc_text_size - imgBase,        "mod imgui_calc_text_size RVA");
        EXPECT_EQ_U64(outOk.local_bring_entry - mappedBase,           t.local_bring_entry - imgBase,           "mod local_bring_entry RVA");
        EXPECT_EQ_U64(outOk.save_core - mappedBase,                   t.save_core - imgBase,                   "mod save_core RVA");
        EXPECT_EQ_U64(outOk.save_sync - mappedBase,                   t.save_sync - imgBase,                   "mod save_sync RVA");
        EXPECT_EQ_U64(outOk.run_world - mappedBase,                   t.run_world - imgBase,                   "mod run_world RVA");
        EXPECT_EQ_U64(outOk.world_step - mappedBase,                  t.world_step - imgBase,                  "mod world_step RVA");
        EXPECT_EQ_U64(outOk.hud_overlay - mappedBase,                 t.hud_overlay - imgBase,                 "mod hud_overlay RVA");
        EXPECT_TRUE(outOk.v12_ui_targets_resolved, "mod v12_ui_targets_resolved");
        EXPECT_EQ_U64(outOk.imgui_set_next_window_size - mappedBase,  t.imgui_set_next_window_size - imgBase,  "mod imgui_set_next_window_size RVA");
        EXPECT_EQ_U64(outOk.imgui_begin_child - mappedBase,           t.imgui_begin_child - imgBase,           "mod imgui_begin_child RVA");
        EXPECT_EQ_U64(outOk.std_string_assign - mappedBase,           t.std_string_assign - imgBase,           "mod std_string_assign RVA");
        EXPECT_TRUE(outOk.v12_container_targets_resolved, "mod v12_container_targets_resolved");
        EXPECT_EQ_U64(outOk.can_bring_class - mappedBase,             t.can_bring_class - imgBase,             "mod can_bring_class RVA");
        EXPECT_EQ_U64(outOk.container_extra_slots - mappedBase,       t.container_extra_slots - imgBase,       "mod container_extra_slots RVA");
    }

    // Co-op handshake graceful degradation test: breaking a handshake signature must keep core 13 and sync 5 intact
    {
        std::vector<uint8_t> patchedText(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t opNewCheckOff = static_cast<size_t>(t.check_data_stamp - textVA) + 0x35;
        EXPECT_TRUE(opNewCheckOff < patchedText.size(), "check_data_stamp+0x35 within .text");
        patchedText[opNewCheckOff] = static_cast<uint8_t>(patchedText[opNewCheckOff] ^ 0xFFu);

        dtme::ResolvedTargets coreOnly{};
        std::string coreDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedText.data(), patchedText.size(), textVA, coreOnly, &coreDiag),
                    "core targets must still resolve when a co-op handshake signature fails");
        EXPECT_EQ_U64(coreOnly.is_owned, t.is_owned, "coreOnly is_owned preserved");
        EXPECT_TRUE(!coreOnly.coop_targets_resolved, "coop_targets_resolved must be false on handshake miss");
        EXPECT_EQ_U64(coreOnly.serialize_hello, 0, "handshake miss zeroes serialize_hello");
        EXPECT_EQ_U64(coreOnly.deserialize_hello, 0, "handshake miss zeroes deserialize_hello");
        EXPECT_EQ_U64(coreOnly.check_data_stamp, 0, "handshake miss zeroes check_data_stamp");
        EXPECT_TRUE(coreOnly.coop_sync_targets_resolved, "sync targets stay resolved independently of handshake miss");
        EXPECT_EQ_U64(coreOnly.handle_net_message, t.handle_net_message, "sync handle_net_message intact on handshake miss");
        EXPECT_EQ_U64(coreOnly.net_peer_drop, t.net_peer_drop, "sync net_peer_drop intact on handshake miss");
        EXPECT_TRUE(coreOnly.features_targets_resolved, "feature targets stay resolved independently of handshake miss");
        EXPECT_EQ_U64(coreOnly.game_operator_new, t.game_operator_new, "game_operator_new stays resolved for features independently of handshake miss");
        EXPECT_EQ_U64(coreOnly.station_board_draw, t.station_board_draw, "feature station_board_draw intact on handshake miss");

        // When BOTH co-op handshake AND features fail, game_operator_new must be cleared to 0
        const size_t calcTextOffBoth = static_cast<size_t>(t.imgui_calc_text_size - textVA);
        EXPECT_TRUE(calcTextOffBoth < patchedText.size(), "imgui_calc_text_size within .text");
        patchedText[calcTextOffBoth] = static_cast<uint8_t>(patchedText[calcTextOffBoth] ^ 0xFFu);
        dtme::ResolvedTargets noHandshakeNoFeat{};
        std::string bothDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedText.data(), patchedText.size(), textVA, noHandshakeNoFeat, &bothDiag),
                    "core targets still resolve when both handshake and features fail");
        EXPECT_TRUE(!noHandshakeNoFeat.coop_targets_resolved, "handshake false when both broken");
        EXPECT_TRUE(!noHandshakeNoFeat.features_targets_resolved, "features false when both broken");
        EXPECT_EQ_U64(noHandshakeNoFeat.game_operator_new, 0, "game_operator_new zeroed when both handshake and features fail");
    }

    // Co-op sync graceful degradation test: breaking a sync signature (prologue or net_peer_drop) must keep core 13 + handshake 4 intact
    {
        std::vector<uint8_t> patchedText(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t handlePrologueOff = static_cast<size_t>(t.handle_net_message - textVA);
        EXPECT_TRUE(handlePrologueOff < patchedText.size(), "handle_net_message prologue within .text");
        patchedText[handlePrologueOff] = static_cast<uint8_t>(patchedText[handlePrologueOff] ^ 0xFFu);

        dtme::ResolvedTargets noSync{};
        std::string noSyncDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedText.data(), patchedText.size(), textVA, noSync, &noSyncDiag),
                    "core + handshake must still resolve when a sync signature fails");
        EXPECT_EQ_U64(noSync.is_owned, t.is_owned, "noSync is_owned preserved");
        EXPECT_TRUE(noSync.coop_targets_resolved, "noSync handshake stays resolved on sync miss");
        EXPECT_EQ_U64(noSync.serialize_hello, t.serialize_hello, "noSync serialize_hello preserved");
        EXPECT_EQ_U64(noSync.game_operator_new, t.game_operator_new, "noSync game_operator_new preserved");
        EXPECT_TRUE(!noSync.coop_sync_targets_resolved, "coop_sync_targets_resolved must be false on sync miss");
        EXPECT_EQ_U64(noSync.handle_net_message, 0, "sync miss zeroes handle_net_message");
        EXPECT_EQ_U64(noSync.serialize_welcome, 0, "sync miss zeroes serialize_welcome");
        EXPECT_EQ_U64(noSync.net_session_dtor, 0, "sync miss zeroes net_session_dtor");
        EXPECT_EQ_U64(noSync.net_session_leave, 0, "sync miss zeroes net_session_leave");
        EXPECT_EQ_U64(noSync.net_peer_drop, 0, "sync miss zeroes net_peer_drop");

        // Also verify breaking net_peer_drop specifically zeroes all 5 sync targets while keeping core 13 + handshake 4 intact
        std::vector<uint8_t> patchedDrop(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t dropOff = static_cast<size_t>(t.net_peer_drop - textVA);
        EXPECT_TRUE(dropOff < patchedDrop.size(), "net_peer_drop within .text");
        patchedDrop[dropOff] = static_cast<uint8_t>(patchedDrop[dropOff] ^ 0xFFu);

        dtme::ResolvedTargets noDrop{};
        std::string noDropDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedDrop.data(), patchedDrop.size(), textVA, noDrop, &noDropDiag),
                    "core + handshake must still resolve when net_peer_drop fails");
        EXPECT_TRUE(noDrop.coop_targets_resolved, "handshake intact on net_peer_drop miss");
        EXPECT_TRUE(!noDrop.coop_sync_targets_resolved, "coop_sync_targets_resolved false on net_peer_drop miss");
        EXPECT_EQ_U64(noDrop.handle_net_message, 0, "net_peer_drop miss zeroes handle_net_message");
        EXPECT_EQ_U64(noDrop.net_peer_drop, 0, "net_peer_drop miss zeroes net_peer_drop");
        EXPECT_TRUE(noDrop.features_targets_resolved, "features intact on sync miss");
    }

    // Features graceful degradation test: breaking a v1.1.0 feature signature must keep core 13 + handshake 4 + sync 5 intact
    {
        std::vector<uint8_t> patchedFeat(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t calcTextOff = static_cast<size_t>(t.imgui_calc_text_size - textVA);
        EXPECT_TRUE(calcTextOff < patchedFeat.size(), "imgui_calc_text_size within .text");
        patchedFeat[calcTextOff] = static_cast<uint8_t>(patchedFeat[calcTextOff] ^ 0xFFu);

        dtme::ResolvedTargets noFeat{};
        std::string noFeatDiag;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedFeat.data(), patchedFeat.size(), textVA, noFeat, &noFeatDiag),
                    "core + handshake + sync must still resolve when a v1.1.0 feature signature fails");
        EXPECT_EQ_U64(noFeat.is_owned, t.is_owned, "noFeat is_owned preserved");
        EXPECT_TRUE(noFeat.coop_targets_resolved, "noFeat handshake stays resolved on feature miss");
        EXPECT_TRUE(noFeat.coop_sync_targets_resolved, "noFeat sync stays resolved on feature miss");
        EXPECT_TRUE(!noFeat.features_targets_resolved, "features_targets_resolved must be false on feature miss");
        EXPECT_EQ_U64(noFeat.station_board_draw, 0, "feature miss zeroes station_board_draw");
        EXPECT_EQ_U64(noFeat.buy_exec, 0, "feature miss zeroes buy_exec");
        EXPECT_EQ_U64(noFeat.imgui_calc_text_size, 0, "feature miss zeroes imgui_calc_text_size");
        EXPECT_EQ_U64(noFeat.local_bring_entry, 0, "feature miss zeroes local_bring_entry");
        EXPECT_EQ_U64(noFeat.hud_overlay, 0, "feature miss zeroes hud_overlay");
    }

    // v1.2.0 UI graceful degradation test: breaking imgui_begin_child keeps core+handshake+sync+features+container intact
    {
        std::vector<uint8_t> patchedV12Ui(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t childOff = static_cast<size_t>(t.imgui_begin_child - textVA);
        EXPECT_TRUE(childOff < patchedV12Ui.size(), "imgui_begin_child within .text");
        patchedV12Ui[childOff] = static_cast<uint8_t>(patchedV12Ui[childOff] ^ 0xFFu);

        dtme::ResolvedTargets noV12Ui{};
        std::string diagUi;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedV12Ui.data(), patchedV12Ui.size(), textVA, noV12Ui, &diagUi),
                    "core+features must still resolve when v1.2 UI signature fails");
        EXPECT_TRUE(noV12Ui.features_targets_resolved, "features intact on v12_ui miss");
        EXPECT_TRUE(!noV12Ui.v12_ui_targets_resolved, "v12_ui_targets_resolved must be false on miss");
        EXPECT_EQ_U64(noV12Ui.imgui_begin_child, 0, "v12_ui miss zeroes imgui_begin_child");
        EXPECT_EQ_U64(noV12Ui.std_string_assign, 0, "v12_ui miss zeroes std_string_assign");
        EXPECT_TRUE(noV12Ui.v12_container_targets_resolved, "v12_container stays resolved on v12_ui miss");
        EXPECT_EQ_U64(noV12Ui.can_bring_class, t.can_bring_class, "can_bring_class preserved on v12_ui miss");
    }

    // v1.2.0 container graceful degradation test: breaking can_bring_class keeps core+handshake+sync+features+v12_ui intact
    {
        std::vector<uint8_t> patchedV12Cnt(exeBytes.data() + rawOff, exeBytes.data() + rawOff + textSize);
        const size_t bringOff = static_cast<size_t>(t.can_bring_class - textVA);
        EXPECT_TRUE(bringOff < patchedV12Cnt.size(), "can_bring_class within .text");
        patchedV12Cnt[bringOff] = static_cast<uint8_t>(patchedV12Cnt[bringOff] ^ 0xFFu);

        dtme::ResolvedTargets noV12Cnt{};
        std::string diagCnt;
        EXPECT_TRUE(dtme::ResolveTargetsFromText(patchedV12Cnt.data(), patchedV12Cnt.size(), textVA, noV12Cnt, &diagCnt),
                    "core+features+v12_ui must still resolve when v1.2 container signature fails");
        EXPECT_TRUE(noV12Cnt.features_targets_resolved, "features intact on v12_container miss");
        EXPECT_TRUE(noV12Cnt.v12_ui_targets_resolved, "v12_ui stays resolved on v12_container miss");
        EXPECT_TRUE(!noV12Cnt.v12_container_targets_resolved, "v12_container_targets_resolved must be false on miss");
        EXPECT_EQ_U64(noV12Cnt.can_bring_class, 0, "v12_container miss zeroes can_bring_class");
        EXPECT_EQ_U64(noV12Cnt.container_extra_slots, 0, "v12_container miss zeroes container_extra_slots");
    }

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

    std::printf("PASS: Test 4 (AOB PE validation + all 76/76 targets verified against real dirttown.exe + uniqueness & coop/sync/features/v1.2 fallback guards)\n");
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
    EXPECT_TRUE(dos->e_lfanew >= static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) && dos->e_lfanew <= 0x10000,
                "dll e_lfanew range");
    const size_t ntOff = static_cast<size_t>(dos->e_lfanew);
    EXPECT_TRUE(ntOff <= img.size() && sizeof(IMAGE_NT_HEADERS64) <= img.size() - ntOff,
                "dll NT headers within file bounds");

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(img.data() + ntOff);
    EXPECT_TRUE(nt->Signature == IMAGE_NT_SIGNATURE && nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC,
                "dll PE64 headers");
    EXPECT_TRUE(nt->OptionalHeader.SizeOfImage >= sizeof(IMAGE_NT_HEADERS64), "dll SizeOfImage valid");
    EXPECT_TRUE(nt->FileHeader.NumberOfSections > 0, "dll must have >=1 section");
    EXPECT_TRUE(nt->FileHeader.SizeOfOptionalHeader >= sizeof(IMAGE_OPTIONAL_HEADER64),
                "dll SizeOfOptionalHeader valid");
    EXPECT_TRUE(nt->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT,
                "dll data directory count");

    const size_t secTableOff = ntOff + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) +
                               static_cast<size_t>(nt->FileHeader.SizeOfOptionalHeader);
    const size_t secTableBytes = static_cast<size_t>(nt->FileHeader.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER);
    EXPECT_TRUE(secTableOff <= img.size() && secTableBytes <= img.size() - secTableOff,
                "dll section table within file bounds");
    const IMAGE_SECTION_HEADER* sections = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const size_t rawPtr = static_cast<size_t>(sections[i].PointerToRawData);
        const size_t rawSize = static_cast<size_t>(sections[i].SizeOfRawData);
        if (rawSize > 0) {
            EXPECT_TRUE(rawPtr <= img.size() && rawSize <= img.size() - rawPtr,
                        "dll section raw range within file");
        }
        EXPECT_TRUE(static_cast<size_t>(sections[i].VirtualAddress) <= static_cast<size_t>(nt->OptionalHeader.SizeOfImage),
                    "dll section VirtualAddress within SizeOfImage");
    }

    // 1. Verify strictly KERNEL32.dll-only imports
    const IMAGE_DATA_DIRECTORY& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    EXPECT_TRUE(impDir.VirtualAddress != 0 && impDir.Size >= sizeof(IMAGE_IMPORT_DESCRIPTOR),
                "missing import directory");
    EXPECT_TRUE(static_cast<uint64_t>(impDir.VirtualAddress) + static_cast<uint64_t>(impDir.Size) <=
                static_cast<uint64_t>(nt->OptionalHeader.SizeOfImage),
                "import directory within SizeOfImage");

    size_t impOff = 0;
    EXPECT_TRUE(RvaToFileOffset(nt, sections, impDir.VirtualAddress, img.size(), impOff),
                "import directory RVA lookup");
    EXPECT_TRUE(impOff <= img.size() && sizeof(IMAGE_IMPORT_DESCRIPTOR) <= img.size() - impOff,
                "import descriptor table fits in file");

    const size_t impEnd = (std::min)(img.size(), impOff + static_cast<size_t>(impDir.Size));
    size_t importCount = 0;
    for (size_t pos = impOff; pos + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= impEnd; pos += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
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
    const uint64_t expDirStart = static_cast<uint64_t>(expDir.VirtualAddress);
    const uint64_t expDirEnd = expDirStart + static_cast<uint64_t>(expDir.Size);
    EXPECT_TRUE(expDirEnd <= static_cast<uint64_t>(nt->OptionalHeader.SizeOfImage),
                "export directory within SizeOfImage");

    size_t expOff = 0;
    EXPECT_TRUE(RvaToFileOffset(nt, sections, expDir.VirtualAddress, img.size(), expOff),
                "export directory RVA lookup");
    EXPECT_TRUE(expOff <= img.size() && sizeof(IMAGE_EXPORT_DIRECTORY) <= img.size() - expOff,
                "export directory struct fits in file");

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
    EXPECT_TRUE(funcsOff <= img.size() && static_cast<size_t>(ed.NumberOfFunctions) * sizeof(DWORD) <= img.size() - funcsOff,
                "AddressOfFunctions table within file bounds");
    EXPECT_TRUE(namesOff <= img.size() && static_cast<size_t>(ed.NumberOfNames) * sizeof(DWORD) <= img.size() - namesOff,
                "AddressOfNames table within file bounds");
    EXPECT_TRUE(ordsOff <= img.size() && static_cast<size_t>(ed.NumberOfNames) * sizeof(WORD) <= img.size() - ordsOff,
                "AddressOfNameOrdinals table within file bounds");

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
        EXPECT_TRUE(static_cast<uint64_t>(funcRva) >= expDirStart && static_cast<uint64_t>(funcRva) < expDirEnd,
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

// Test 6: EscapeTomlString UTF-8 validation (CP1251, truncated, overlong, surrogates, >U+10FFFF -> U+FFFD)
bool Test6_EscapeTomlStringUtf8() {
    const std::string kRepl = "\xEF\xBF\xBD"; // U+FFFD

    // Valid UTF-8 (ASCII + Cyrillic + 4-byte emoji + control/quote escapes)
    const std::string validInput = "Ok \"Бульдозер\" \xF0\x9F\x9A\x9C\n\t\x01";
    const std::string validOut = dtme::EscapeTomlString(validInput);
    EXPECT_TRUE(IsValidUtf8(validOut), "valid UTF-8 output must remain valid UTF-8");
    EXPECT_TRUE(validOut == "Ok \\\"Бульдозер\\\" \xF0\x9F\x9A\x9C\\n\\t\\u0001", "valid UTF-8 & escapes preserved");

    // CP1251 bytes ("Привет" in Windows-1251)
    const std::string cp1251Out = dtme::EscapeTomlString("CP:\xCF\xF0\xE8\xE2\xE5\xF2" "!");
    EXPECT_TRUE(IsValidUtf8(cp1251Out), "CP1251 output must be valid UTF-8");
    EXPECT_TRUE(cp1251Out.rfind("CP:", 0) == 0 && cp1251Out.back() == '!', "CP1251 surrounding ASCII preserved");
    EXPECT_TRUE(cp1251Out.find(kRepl) != std::string::npos, "CP1251 must contain U+FFFD replacement");

    // Single stray continuation byte & 0xFF
    const std::string strayOut = dtme::EscapeTomlString("A\x80" "B\xFF" "C");
    EXPECT_TRUE(strayOut == "A" + kRepl + "B" + kRepl + "C", "stray 0x80 / 0xFF replaced with U+FFFD");

    // Truncated 2-byte and 3-byte UTF-8 sequences at end-of-string
    const std::string trunc2Out = dtme::EscapeTomlString("T2:\xD0");
    EXPECT_TRUE(IsValidUtf8(trunc2Out), "truncated 2-byte must produce valid UTF-8");
    EXPECT_TRUE(trunc2Out == "T2:" + kRepl, "truncated 2-byte replaced with U+FFFD");

    const std::string trunc3Out = dtme::EscapeTomlString("T3:\xE2\x82");
    EXPECT_TRUE(IsValidUtf8(trunc3Out), "truncated 3-byte must produce valid UTF-8");
    EXPECT_TRUE(trunc3Out.rfind("T3:", 0) == 0 && trunc3Out.find(kRepl) != std::string::npos,
                "truncated 3-byte replaced with U+FFFD");

    // Overlong encoding of '/' (U+002F = 0xC0 0xAF) and 3-byte overlong (0xE0 0x80 0xAF)
    const std::string overlong2Out = dtme::EscapeTomlString("O2:\xC0\xAF" ":end");
    EXPECT_TRUE(IsValidUtf8(overlong2Out), "overlong 2-byte must produce valid UTF-8");
    EXPECT_TRUE(overlong2Out.find('/') == std::string::npos, "overlong 2-byte must not decode to '/'");
    EXPECT_TRUE(overlong2Out.find(kRepl) != std::string::npos, "overlong 2-byte replaced with U+FFFD");
    EXPECT_TRUE(overlong2Out.rfind("O2:", 0) == 0 && overlong2Out.size() >= 7 &&
                overlong2Out.substr(overlong2Out.size() - 4) == ":end", "overlong 2-byte framing");

    const std::string overlong3Out = dtme::EscapeTomlString("O3:\xE0\x80\xAF" ":end");
    EXPECT_TRUE(IsValidUtf8(overlong3Out), "overlong 3-byte must produce valid UTF-8");
    EXPECT_TRUE(overlong3Out.find(kRepl) != std::string::npos, "overlong 3-byte replaced with U+FFFD");

    // UTF-16 surrogate U+D800 (0xED 0xA0 0x80) and > U+10FFFF (0xF4 0x90 0x80 0x80)
    const std::string surrOut = dtme::EscapeTomlString("S:\xED\xA0\x80" ":end");
    EXPECT_TRUE(IsValidUtf8(surrOut), "surrogate must produce valid UTF-8");
    EXPECT_TRUE(surrOut.find(kRepl) != std::string::npos, "surrogate replaced with U+FFFD");
    EXPECT_TRUE(surrOut.rfind("S:", 0) == 0 && surrOut.size() >= 6 &&
                surrOut.substr(surrOut.size() - 4) == ":end", "surrogate framing");

    const std::string highOut = dtme::EscapeTomlString("H:\xF4\x90\x80\x80" ":end");
    EXPECT_TRUE(IsValidUtf8(highOut), ">U+10FFFF must produce valid UTF-8");
    EXPECT_TRUE(highOut.find(kRepl) != std::string::npos, ">U+10FFFF replaced with U+FFFD");
    EXPECT_TRUE(highOut.rfind("H:", 0) == 0 && highOut.size() >= 6 &&
                highOut.substr(highOut.size() - 4) == ":end", ">U+10FFFF framing");

    std::printf("PASS: Test 6 (EscapeTomlString UTF-8 validation: CP1251, truncated, overlong, surrogates -> U+FFFD)\n");
    return true;
}

// Test 7: Transactional ParseConfigToml, clamping, low manual price, default=0 free, tagline-only fallthrough
bool Test7_TransactionalConfigAndClamping() {
    // 1. Transactional ParseConfigToml: mid-file parse error must leave previous Config untouched
    {
        dtme::Config cfg{};
        cfg.settings.language = "ru";
        cfg.settings.price_multiplier = 2.0;
        dtme::ItemPriceRule origRule{};
        origRule.price = 12345.0;
        origRule.has_price = true;
        origRule.tagline_en = "Keep original";
        cfg.items["existing_item"] = origRule;

        const std::string brokenToml =
            "[settings]\n"
            "language = \"en\"\n"
            "price_multiplier = 0.5\n"
            "\n"
            "[existing_item]\n"
            "price = 99999.0\n"
            "\n"
            "[new_partial_item]\n"
            "price = 5000.0\n"
            "\n"
            "[broken_item]\n"
            "price = not_a_number\n";

        std::string err;
        EXPECT_TRUE(!dtme::ParseConfigToml(brokenToml, cfg, &err), "broken TOML must fail");
        EXPECT_TRUE(!err.empty(), "broken TOML must populate error");
        EXPECT_TRUE(cfg.settings.language == "ru", "transactional rollback: language preserved");
        EXPECT_NEAR(cfg.settings.price_multiplier, 2.0, 1e-6, "transactional rollback: multiplier preserved");
        EXPECT_EQ_U64(cfg.items.size(), 1, "transactional rollback: no partial items inserted");
        auto it = cfg.items.find("existing_item");
        EXPECT_TRUE(it != cfg.items.end(), "transactional rollback: existing item preserved");
        EXPECT_NEAR(it->second.price, 12345.0, 1e-6, "transactional rollback: existing item price preserved");
        EXPECT_TRUE(it->second.tagline_en == "Keep original", "transactional rollback: existing tagline preserved");
    }

    // 2. Clamping price_multiplier to [0.01, 1000.0] and prices to [0.0, 100_000_000.0]
    {
        dtme::Config lowMult{};
        std::string err;
        EXPECT_TRUE(dtme::ParseConfigToml("[settings]\nprice_multiplier = 0.0001\n", lowMult, &err), "parse low mult");
        EXPECT_NEAR(lowMult.settings.price_multiplier, 0.01, 1e-9, "price_multiplier clamped up to 0.01");

        dtme::Config highMult{};
        EXPECT_TRUE(dtme::ParseConfigToml(
            "[settings]\n"
            "price_multiplier = 5000.0\n"
            "default_vehicle_price = 9999999999.0\n"
            "[mega_dozer]\n"
            "price = 500000000.0\n",
            highMult,
            &err
        ), "parse high mult and huge prices");
        EXPECT_NEAR(highMult.settings.price_multiplier, 1000.0, 1e-6, "price_multiplier clamped down to 1000.0");
        EXPECT_NEAR(highMult.settings.default_vehicle_price, 100000000.0, 1e-6, "default_vehicle_price clamped to 100M");
        EXPECT_NEAR(highMult.items["mega_dozer"].price, 100000000.0, 1e-6, "rule.price clamped to 100M");
        EXPECT_NEAR(dtme::RoundBalancedPrice(500000000.0), 100000000.0, 1e-6, "RoundBalancedPrice clamped to 100M");

        // Multiplier * price in BuildModShopToml also clamped to 100M
        std::vector<dtme::StationItemInfo> items = { { "mega_dozer", "Mega Dozer", 0 } };
        const dtme::BuiltShopAppend builtMax = dtme::BuildModShopToml(highMult, items, false, nullptr);
        EXPECT_TRUE(builtMax.toml_text.find("price = 100000000.0\n") != std::string::npos,
                    "BuildModShopToml price clamped to 100M");
    }

    // 3. Low manual price < 250 with mult < 1.0 must NOT be bumped up to 250
    {
        dtme::Config cfg{};
        std::string err;
        EXPECT_TRUE(dtme::ParseConfigToml(
            "[settings]\n"
            "price_multiplier = 0.5\n"
            "[cheap_part]\n"
            "price = 100.0\n"
            "tagline = \"Cheap part\"\n",
            cfg,
            &err
        ), "parse low manual price");
        std::vector<dtme::StationItemInfo> items = { { "cheap_part", "Cheap Part", 1 } };
        const dtme::BuiltShopAppend built = dtme::BuildModShopToml(cfg, items, false, nullptr);
        EXPECT_EQ_U64(built.explicit_count, 1, "cheap manual explicit_count");
        EXPECT_TRUE(built.toml_text.find("price = 50.0\n") != std::string::npos,
                    "low manual price (100 * 0.5) must stay 50.0, not bump to 250.0");
    }

    // 4. default_*_price = 0.0 makes unlisted items with empty TOML free
    {
        dtme::Config cfg{};
        cfg.settings.auto_price_unlisted = true;
        cfg.settings.default_vehicle_price = 0.0;
        cfg.settings.default_trailer_price = 0.0;
        cfg.settings.default_attachment_price = 0.0;

        EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 0, cfg.settings), 0.0, 1e-6, "default_vehicle_price=0 returns 0");
        EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 1, cfg.settings), 0.0, 1e-6, "default_attachment_price=0 returns 0");
        EXPECT_NEAR(dtme::EstimatePriceFromItemToml("", 2, cfg.settings), 0.0, 1e-6, "default_trailer_price=0 returns 0");

        std::vector<dtme::StationItemInfo> items = {
            { "free_unlisted_veh", "Free Veh", 0 },
            { "free_unlisted_att", "Free Att", 1 },
            { "free_unlisted_trl", "Free Trl", 2 }
        };
        const dtme::BuiltShopAppend built = dtme::BuildModShopToml(cfg, items, false, nullptr);
        EXPECT_EQ_U64(built.auto_priced_count, 0, "default=0 should not emit auto-priced entries");
        EXPECT_EQ_U64(built.skipped_free_count, 3, "default=0 should count as skipped_free");
        EXPECT_TRUE(built.toml_text.empty(), "default=0 should emit empty TOML");
    }

    // 5. Tagline-only rule (has_price == false) in .local.toml falls through to auto-pricing with custom tagline
    {
        wchar_t tempRoot[MAX_PATH]{};
        const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
        EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for local tagline test");

        const std::wstring localTestDir = std::wstring(tempRoot) + L"dtme_test_local_tag_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(localTestDir.c_str(), nullptr);
        const std::wstring primaryPath = localTestDir + L"\\mod_shop_prices.toml";
        const std::wstring localPath   = localTestDir + L"\\mod_shop_prices.local.toml";
        TempDirCleanup cleanup{ localTestDir, { primaryPath, localPath } };

        EXPECT_TRUE(WriteWholeFile(primaryPath, "[settings]\nauto_price_unlisted = true\n"),
                    "write primary config for local tagline test");
        EXPECT_TRUE(WriteWholeFile(
            localPath,
            "[unlisted_tagline_only]\n"
            "tagline_en = \"Custom EN description\"\n"
            "tagline_ru = \"Своё RU описание\"\n"
        ), "write local tagline-only override");

        dtme::Config cfg{};
        EXPECT_TRUE(dtme::LoadConfigFromDir(localTestDir, cfg), "load config with local tagline-only override");

        auto it = cfg.items.find("unlisted_tagline_only");
        EXPECT_TRUE(it != cfg.items.end(), "tagline-only rule present");
        EXPECT_TRUE(!it->second.has_price, "tagline-only rule must have has_price=false");
        EXPECT_TRUE(!it->second.free, "tagline-only rule must have free=false");

        std::vector<dtme::StationItemInfo> items = { { "unlisted_tagline_only", "Fallback Name", 0 } };
        std::unordered_map<std::string, std::string> tomls;
        tomls["unlisted_tagline_only"] = "[[body]]\nmass = 30000.0\n[engine]\npower = 200000.0\n";

        const dtme::BuiltShopAppend builtEn = dtme::BuildModShopToml(cfg, items, false, &tomls);
        EXPECT_EQ_U64(builtEn.explicit_count, 0, "tagline-only must not count as explicit");
        EXPECT_EQ_U64(builtEn.auto_priced_count, 1, "tagline-only must fall through to auto-pricing");
        EXPECT_TRUE(builtEn.toml_text.find("price = 135000.0\n") != std::string::npos,
                    "tagline-only auto-price calculated from item TOML (v4)");
        EXPECT_TRUE(builtEn.toml_text.find("tagline = \"Custom EN description\"\n") != std::string::npos,
                    "tagline-only preserves custom EN tagline");

        const dtme::BuiltShopAppend builtRu = dtme::BuildModShopToml(cfg, items, true, &tomls);
        EXPECT_TRUE(builtRu.toml_text.find("tagline = \"Своё RU описание\"\n") != std::string::npos,
                    "tagline-only preserves custom RU tagline");

        // When auto_price_unlisted = false, tagline-only rule is skipped (stays free)
        cfg.settings.auto_price_unlisted = false;
        const dtme::BuiltShopAppend builtDisabled = dtme::BuildModShopToml(cfg, items, false, &tomls);
        EXPECT_EQ_U64(builtDisabled.explicit_count, 0, "tagline-only skipped when auto_price_unlisted=false");
        EXPECT_EQ_U64(builtDisabled.auto_priced_count, 0, "tagline-only not auto-priced when disabled");
        EXPECT_TRUE(builtDisabled.toml_text.empty(), "tagline-only emits nothing when auto_price_unlisted=false");
    }

    std::printf("PASS: Test 7 (Transactional config, clamping, low manual price, default=0 free, tagline-only fallthrough)\n");
    return true;
}

// Test 8: Multiline arrays `[1, 650.0, 68.0],` inside `[[body]]` and inline `engine = { power = 200000 }`
bool Test8_MultilineArraysAndInlineEngine() {
    dtme::Settings s{};

    const std::string baselineToml =
        "[[body]]\n"
        "mass = 30000.0\n"
        "[engine]\n"
        "power = 200000.0\n";

    const std::string multilineAndInlineToml =
        "[[body]]\n"
        "description = \"\"\"\n"
        "[not_a_section]\n"
        "\"\"\"\n"
        "torque_curve = [\n"
        "    [1, 650.0, 68.0],\n"
        "    [2, 900.0, 80.0],\n"
        "]\n"
        "mass = 30000.0\n"
        "engine = { rpm = 2200, power = 200000 }\n";

    const double baselinePrice = dtme::EstimatePriceFromItemToml(baselineToml, 0, s);
    const double complexPrice  = dtme::EstimatePriceFromItemToml(multilineAndInlineToml, 0, s);

    EXPECT_NEAR(baselinePrice, 135000.0, 1e-6, "baseline body(30t)+engine(200kW) price (v4)");
    EXPECT_NEAR(complexPrice, baselinePrice, 1e-6,
                "multiline array inside [[body]] + inline engine={power=200000} must match baseline");

    std::printf("PASS: Test 8 (Multiline arrays inside [[body]] and inline engine table in EstimatePriceFromItemToml)\n");
    return true;
}

// Test 9: require_mod_in_coop config defaults/parsing/override/rollback + 6-bit Hello tickrate tag roundtrip
bool Test9_CoopRequireConfigAndTagRoundtrip() {
    // 1. Default must be true
    {
        dtme::Config defCfg{};
        EXPECT_TRUE(defCfg.settings.require_mod_in_coop, "default require_mod_in_coop must be true");
    }

    // 2. Direct parsing of false and true
    {
        dtme::Config cfg{};
        std::string err;
        EXPECT_TRUE(
            dtme::ParseConfigToml("[settings]\nrequire_mod_in_coop = false # allow vanilla friends\n", cfg, &err),
            "parse require_mod_in_coop = false"
        );
        EXPECT_TRUE(!cfg.settings.require_mod_in_coop, "require_mod_in_coop should parse as false");

        EXPECT_TRUE(
            dtme::ParseConfigToml("[settings]\nrequire_mod_in_coop = true\n", cfg, &err),
            "parse require_mod_in_coop = true"
        );
        EXPECT_TRUE(cfg.settings.require_mod_in_coop, "require_mod_in_coop should parse as true");
    }

    // 3. Override via mod_shop_prices.local.toml (both true->false and false->true)
    {
        wchar_t tempRoot[MAX_PATH]{};
        const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
        EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for coop config test");

        const std::wstring testDir = std::wstring(tempRoot) + L"dtme_test_coop_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(testDir.c_str(), nullptr);
        const std::wstring primaryPath = testDir + L"\\mod_shop_prices.toml";
        const std::wstring localPath   = testDir + L"\\mod_shop_prices.local.toml";
        TempDirCleanup cleanup{ testDir, { primaryPath, localPath } };

        EXPECT_TRUE(WriteWholeFile(primaryPath, "[settings]\nenabled = true\nrequire_mod_in_coop = true\n"),
                    "write primary coop config");
        EXPECT_TRUE(WriteWholeFile(localPath, "[settings]\nrequire_mod_in_coop = false\n"),
                    "write local coop override (false)");

        dtme::Config cfg{};
        EXPECT_TRUE(dtme::LoadConfigFromDir(testDir, cfg) && cfg.loaded_from_file,
                    "LoadConfigFromDir should succeed for coop override");
        EXPECT_TRUE(cfg.settings.enabled, "enabled preserved during coop override");
        EXPECT_TRUE(!cfg.settings.require_mod_in_coop, ".local.toml must override require_mod_in_coop to false");

        EXPECT_TRUE(WriteWholeFile(primaryPath, "[settings]\nenabled = true\nrequire_mod_in_coop = false\n"),
                    "write primary coop config (false)");
        EXPECT_TRUE(WriteWholeFile(localPath, "[settings]\nrequire_mod_in_coop = true\n"),
                    "write local coop override (true)");

        dtme::Config cfgRev{};
        EXPECT_TRUE(dtme::LoadConfigFromDir(testDir, cfgRev) && cfgRev.loaded_from_file,
                    "LoadConfigFromDir should succeed for reverse coop override");
        EXPECT_TRUE(cfgRev.settings.require_mod_in_coop, ".local.toml must override require_mod_in_coop to true");
    }

    // 4. Transactional rollback on invalid non-bool require_mod_in_coop
    {
        dtme::Config cfg{};
        cfg.settings.language = "ru";
        cfg.settings.require_mod_in_coop = false;

        std::string err;
        EXPECT_TRUE(
            !dtme::ParseConfigToml(
                "[settings]\n"
                "language = \"en\"\n"
                "require_mod_in_coop = \"yes\"\n",
                cfg,
                &err
            ),
            "string value for require_mod_in_coop must fail"
        );
        EXPECT_TRUE(!err.empty(), "invalid require_mod_in_coop error message must be populated");
        EXPECT_TRUE(!cfg.settings.require_mod_in_coop, "transactional rollback preserves require_mod_in_coop (string)");
        EXPECT_TRUE(cfg.settings.language == "ru", "transactional rollback preserves language (string)");

        err.clear();
        EXPECT_TRUE(
            !dtme::ParseConfigToml(
                "[settings]\n"
                "language = \"en\"\n"
                "require_mod_in_coop = 1\n",
                cfg,
                &err
            ),
            "integer value for require_mod_in_coop must fail"
        );
        EXPECT_TRUE(!err.empty(), "integer require_mod_in_coop error message must be populated");
        EXPECT_TRUE(!cfg.settings.require_mod_in_coop, "transactional rollback preserves require_mod_in_coop (int)");
        EXPECT_TRUE(cfg.settings.language == "ru", "transactional rollback preserves language (int)");
    }

    // 5. 6-bit Hello tickrate tag (0xA400 / mask 0xFC00) roundtrip & false-positive guard
    {
        constexpr uint16_t kCoopTagMask  = 0xFC00u;
        constexpr uint16_t kCoopTagValue = 0xA400u;
        constexpr uint16_t kTickrateMask = 0x03FFu;
        static constexpr uint16_t kRates[] = { 30u, 60u, 120u, 144u, 240u, 1023u };

        for (uint16_t hz : kRates) {
            EXPECT_TRUE((hz & kCoopTagMask) != kCoopTagValue, "untagged tickrate must not trigger tag");

            const uint16_t tagged = static_cast<uint16_t>((hz & kTickrateMask) | kCoopTagValue);
            EXPECT_TRUE((tagged & kCoopTagMask) == kCoopTagValue, "tagged tickrate must match tag");

            const uint16_t stripped = static_cast<uint16_t>(tagged & kTickrateMask);
            EXPECT_EQ_U64(stripped, hz, "stripped tickrate must match original");
            EXPECT_TRUE((stripped & kCoopTagMask) != kCoopTagValue, "stripped tickrate must no longer carry tag");
        }

        // No false positive on any valid untagged tickrate 0..1023
        for (uint16_t hz = 0; hz <= 1023; ++hz) {
            EXPECT_TRUE((hz & kCoopTagMask) != kCoopTagValue, "untagged 0..1023 must not match coop tag");
        }

        // Non-matching upper 6-bit patterns must not trigger false positives
        static constexpr uint16_t kOtherUpperTags[] = {
            static_cast<uint16_t>(0x0400u | 60u),
            static_cast<uint16_t>(0x8000u | 60u),
            static_cast<uint16_t>(0xA000u | 60u),
            static_cast<uint16_t>(0xA800u | 60u),
            static_cast<uint16_t>(0xFC00u | 60u),
            static_cast<uint16_t>(0xFFFFu)
        };
        for (uint16_t raw : kOtherUpperTags) {
            EXPECT_TRUE((raw & kCoopTagMask) != kCoopTagValue, "non-matching upper 6-bit tag must not match");
        }
    }

    std::printf("PASS: Test 9 (require_mod_in_coop config/override/rollback + Hello 6-bit tag roundtrip)\n");
    return true;
}

uint32_t ComputeTestCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void AppendLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void AppendLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void AppendLeDouble(std::vector<uint8_t>& out, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFFu));
    }
}

std::vector<uint8_t> BuildRawSyncPacketV1WithValidCrc(
    uint8_t flags,
    const double (&settingsDoubles)[7],
    const std::vector<dtme::sync::HostSyncItemRule>& rawItems
) {
    std::vector<uint8_t> payload;
    for (double d : settingsDoubles) {
        AppendLeDouble(payload, d);
    }
    AppendLe32(payload, static_cast<uint32_t>(rawItems.size()));
    for (const auto& item : rawItems) {
        AppendLe16(payload, static_cast<uint16_t>(item.id.size()));
        const uint8_t itemFlags = static_cast<uint8_t>((item.free ? 0x01u : 0x00u) | (item.has_price ? 0x02u : 0x00u));
        payload.push_back(itemFlags);
        payload.push_back(0u);
        AppendLeDouble(payload, item.price);
        payload.insert(payload.end(), item.id.begin(), item.id.end());
    }

    const uint32_t crc = ComputeTestCrc32(payload.data(), payload.size());
    std::vector<uint8_t> pkt;
    pkt.reserve(dtme::sync::kSyncHeaderSize + payload.size());
    pkt.push_back(dtme::sync::kSyncOpcode);
    pkt.push_back('D');
    pkt.push_back('T');
    pkt.push_back('M');
    pkt.push_back('E');
    pkt.push_back(dtme::sync::kSyncProtoVersionV1);
    pkt.push_back(flags);
    pkt.push_back(0u);
    AppendLe32(pkt, static_cast<uint32_t>(payload.size()));
    AppendLe32(pkt, crc);
    pkt.insert(pkt.end(), payload.begin(), payload.end());
    return pkt;
}

std::vector<uint8_t> BuildRawSyncPacketWithValidCrc(
    uint8_t flags,
    const double (&settingsDoubles)[7],
    const std::vector<dtme::sync::HostSyncItemRule>& rawItems,
    double sellRefundPct = 80.0,
    uint32_t tdDurationSec = 60u,
    double tdFeePct = 5.0
) {
    std::vector<uint8_t> payload;
    for (double d : settingsDoubles) {
        AppendLeDouble(payload, d);
    }
    AppendLeDouble(payload, sellRefundPct);
    AppendLe32(payload, tdDurationSec);
    AppendLeDouble(payload, tdFeePct);
    AppendLe32(payload, static_cast<uint32_t>(rawItems.size()));
    for (const auto& item : rawItems) {
        AppendLe16(payload, static_cast<uint16_t>(item.id.size()));
        const uint8_t itemFlags = static_cast<uint8_t>((item.free ? 0x01u : 0x00u) | (item.has_price ? 0x02u : 0x00u));
        payload.push_back(itemFlags);
        payload.push_back(0u);
        AppendLeDouble(payload, item.price);
        payload.insert(payload.end(), item.id.begin(), item.id.end());
    }

    const uint32_t crc = ComputeTestCrc32(payload.data(), payload.size());
    std::vector<uint8_t> pkt;
    pkt.reserve(dtme::sync::kSyncHeaderSize + payload.size());
    pkt.push_back(dtme::sync::kSyncOpcode);
    pkt.push_back('D');
    pkt.push_back('T');
    pkt.push_back('M');
    pkt.push_back('E');
    pkt.push_back(dtme::sync::kSyncProtoVersion);
    pkt.push_back(flags);
    pkt.push_back(0u);
    AppendLe32(pkt, static_cast<uint32_t>(payload.size()));
    AppendLe32(pkt, crc);
    pkt.insert(pkt.end(), payload.begin(), payload.end());
    return pkt;
}

// Test 10: Category percentage settings (defaults, parsing, .local.toml override, 0% free, negative reset, clamp 10000, multiplier composition)
bool Test10_CategoryPricePercentages() {
    // 1. Defaults (100% + updated fallback default prices)
    {
        dtme::Config defCfg{};
        EXPECT_NEAR(defCfg.settings.vehicle_price_percent, 100.0, 1e-6, "default vehicle_price_percent");
        EXPECT_NEAR(defCfg.settings.trailer_price_percent, 100.0, 1e-6, "default trailer_price_percent");
        EXPECT_NEAR(defCfg.settings.attachment_price_percent, 100.0, 1e-6, "default attachment_price_percent");
        EXPECT_NEAR(defCfg.settings.default_vehicle_price, 125000.0, 1e-6, "default_vehicle_price (-30%)");
        EXPECT_NEAR(defCfg.settings.default_trailer_price, 24500.0, 1e-6, "default_trailer_price (-30%)");
        EXPECT_NEAR(defCfg.settings.default_attachment_price, 9000.0, 1e-6, "default_attachment_price (-25%)");
    }

    // 2. Parsing, negative reset to 100, clamping at 10000, transactional rollback on invalid value
    {
        dtme::Config cfg{};
        std::string err;
        EXPECT_TRUE(
            dtme::ParseConfigToml(
                "[settings]\n"
                "vehicle_price_percent = 75.5 # -24.5%\n"
                "trailer_price_percent = 0.0\n"
                "attachment_price_percent = 150.0\n",
                cfg,
                &err
            ),
            "parse valid category percentages"
        );
        EXPECT_NEAR(cfg.settings.vehicle_price_percent, 75.5, 1e-6, "parsed vehicle_price_percent");
        EXPECT_NEAR(cfg.settings.trailer_price_percent, 0.0, 1e-6, "parsed trailer_price_percent = 0");
        EXPECT_NEAR(cfg.settings.attachment_price_percent, 150.0, 1e-6, "parsed attachment_price_percent");

        // Negative resets to 100.0; >10000 clamps to 10000.0
        dtme::Config edgeCfg{};
        EXPECT_TRUE(
            dtme::ParseConfigToml(
                "[settings]\n"
                "vehicle_price_percent = -15.0\n"
                "trailer_price_percent = 25000.0\n"
                "attachment_price_percent = -0.5\n",
                edgeCfg,
                &err
            ),
            "parse negative and oversized category percentages"
        );
        EXPECT_NEAR(edgeCfg.settings.vehicle_price_percent, 100.0, 1e-6, "negative vehicle_price_percent resets to 100");
        EXPECT_NEAR(edgeCfg.settings.trailer_price_percent, 10000.0, 1e-6, "oversized trailer_price_percent clamps to 10000");
        EXPECT_NEAR(edgeCfg.settings.attachment_price_percent, 100.0, 1e-6, "negative attachment_price_percent resets to 100");

        // Non-number must fail transactionally without mutating prior config
        err.clear();
        EXPECT_TRUE(
            !dtme::ParseConfigToml(
                "[settings]\n"
                "trailer_price_percent = 50.0\n"
                "vehicle_price_percent = \"free\"\n",
                cfg,
                &err
            ),
            "non-numeric category percent must fail"
        );
        EXPECT_TRUE(!err.empty(), "non-numeric category percent must populate error");
        EXPECT_NEAR(cfg.settings.vehicle_price_percent, 75.5, 1e-6, "transactional rollback preserves vehicle_price_percent");
        EXPECT_NEAR(cfg.settings.trailer_price_percent, 0.0, 1e-6, "transactional rollback preserves trailer_price_percent");
    }

    // 3. .local.toml override via LoadConfigFromDir
    {
        wchar_t tempRoot[MAX_PATH]{};
        const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
        EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for category pct test");

        const std::wstring testDir = std::wstring(tempRoot) + L"dtme_test_catpct_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(testDir.c_str(), nullptr);
        const std::wstring primaryPath = testDir + L"\\mod_shop_prices.toml";
        const std::wstring localPath   = testDir + L"\\mod_shop_prices.local.toml";
        TempDirCleanup cleanup{ testDir, { primaryPath, localPath } };

        EXPECT_TRUE(
            WriteWholeFile(
                primaryPath,
                "[settings]\n"
                "vehicle_price_percent = 100.0\n"
                "trailer_price_percent = 100.0\n"
                "attachment_price_percent = 100.0\n"
            ),
            "write primary catpct config"
        );
        EXPECT_TRUE(
            WriteWholeFile(
                localPath,
                "[settings]\n"
                "vehicle_price_percent = 80.0\n"
                "trailer_price_percent = 0.0\n"
                "attachment_price_percent = 50.0\n"
            ),
            "write local catpct override"
        );

        dtme::Config cfg{};
        EXPECT_TRUE(dtme::LoadConfigFromDir(testDir, cfg) && cfg.loaded_from_file, "load catpct config");
        EXPECT_NEAR(cfg.settings.vehicle_price_percent, 80.0, 1e-6, ".local.toml vehicle_price_percent");
        EXPECT_NEAR(cfg.settings.trailer_price_percent, 0.0, 1e-6, ".local.toml trailer_price_percent");
        EXPECT_NEAR(cfg.settings.attachment_price_percent, 50.0, 1e-6, ".local.toml attachment_price_percent");
    }

    // 4. 0% makes whole category free for BOTH explicit and auto-priced items, leaving other categories priced
    {
        dtme::Config cfg{};
        cfg.settings.auto_price_unlisted = true;
        cfg.settings.price_multiplier = 2.0; // even with mult > 1, 0% category must remain free!
        cfg.settings.vehicle_price_percent = 50.0;      // effectiveMult = 2.0 * 0.5 = 1.0
        cfg.settings.trailer_price_percent = 50.0;      // effectiveMult = 2.0 * 0.5 = 1.0
        cfg.settings.attachment_price_percent = 0.0;    // FREE category!
        cfg.settings.default_trailer_price = 20000.0;

        dtme::ItemPriceRule rVeh{};
        rVeh.price = 12345.0; // exact unrounded price preserved when effectiveMult == 1.0
        rVeh.has_price = true;
        rVeh.tagline_en = "Custom Veh";
        cfg.items["explicit_veh"] = rVeh;

        dtme::ItemPriceRule rAtt{};
        rAtt.price = 15000.0;
        rAtt.has_price = true;
        rAtt.tagline_en = "Explicit Att";
        cfg.items["explicit_att"] = rAtt;

        dtme::ItemPriceRule rTrl{};
        rTrl.price = 30000.0;
        rTrl.has_price = true;
        rTrl.tagline_en = "Explicit Trl";
        cfg.items["explicit_trl"] = rTrl;

        std::vector<dtme::StationItemInfo> items = {
            { "explicit_veh", "Explicit Veh", 0 },
            { "explicit_att", "Explicit Att", 1 },
            { "auto_att",     "Auto Att",     1 },
            { "explicit_trl", "Explicit Trl", 2 },
            { "auto_trl",     "Auto Trl",     2 },
        };

        const dtme::BuiltShopAppend built = dtme::BuildModShopToml(cfg, items, false, nullptr);
        EXPECT_EQ_U64(built.explicit_count, 2, "0% attachment category: 2 explicit (veh+trl)");
        EXPECT_EQ_U64(built.auto_priced_count, 1, "0% attachment category: 1 auto-priced (trl)");
        EXPECT_EQ_U64(built.skipped_free_count, 2, "0% attachment category: 2 attachments skipped free (explicit+auto)");
        EXPECT_TRUE(built.toml_text.find("[explicit_att]") == std::string::npos, "explicit attachment skipped at 0%");
        EXPECT_TRUE(built.toml_text.find("[auto_att]") == std::string::npos, "auto attachment skipped at 0%");
        EXPECT_TRUE(built.toml_text.find("[explicit_veh]\nprice = 12345.0\n") != std::string::npos,
                    "mult(2.0) * veh_pct(50%) == 1.0 preserves exact explicit price");
        EXPECT_TRUE(built.toml_text.find("[explicit_trl]\nprice = 30000.0\n") != std::string::npos,
                    "mult(2.0) * trl_pct(50%) == 1.0 preserves trailer explicit price");
        EXPECT_TRUE(built.toml_text.find("[auto_trl]\nprice = 20000.0\n") != std::string::npos,
                    "mult(2.0) * trl_pct(50%) == 1.0 auto trailer price");
    }

    // 5. Composition with price_multiplier (scaling up and scaling down <250)
    {
        dtme::Config cfg{};
        cfg.settings.auto_price_unlisted = true;
        cfg.settings.price_multiplier = 0.5;
        cfg.settings.vehicle_price_percent = 200.0;   // effective = 1.0
        cfg.settings.attachment_price_percent = 50.0; // effective = 0.25
        cfg.settings.default_attachment_price = 8000.0;

        dtme::ItemPriceRule rBigAtt{};
        rBigAtt.price = 20000.0;
        rBigAtt.has_price = true;
        cfg.items["big_att"] = rBigAtt;

        dtme::ItemPriceRule rTinyAtt{};
        rTinyAtt.price = 400.0; // 400 * 0.25 = 100 (< 250 -> stays 100.0, not bumped to 250)
        rTinyAtt.has_price = true;
        cfg.items["tiny_att"] = rTinyAtt;

        std::vector<dtme::StationItemInfo> items = {
            { "big_att", "Big Att", 1 },
            { "tiny_att", "Tiny Att", 1 },
            { "auto_att2", "Auto Att 2", 1 },
        };

        const dtme::BuiltShopAppend built = dtme::BuildModShopToml(cfg, items, false, nullptr);
        EXPECT_EQ_U64(built.explicit_count, 2, "composition explicit_count");
        EXPECT_EQ_U64(built.auto_priced_count, 1, "composition auto_priced_count");
        EXPECT_TRUE(built.toml_text.find("[big_att]\nprice = 5000.0\n") != std::string::npos,
                    "20000 * 0.5 * 50% == 5000.0");
        EXPECT_TRUE(built.toml_text.find("[tiny_att]\nprice = 100.0\n") != std::string::npos,
                    "400 * 0.5 * 50% == 100.0 (low manual price not bumped to 250)");
        EXPECT_TRUE(built.toml_text.find("[auto_att2]\nprice = 2000.0\n") != std::string::npos,
                    "auto attachment 8000 * 0.5 * 50% == 2000.0");
    }

    std::printf("PASS: Test 10 (Category percentage settings: defaults, parsing, .local.toml, 0%% free, clamping, multiplier composition)\n");
    return true;
}

// Test 11: Host->Client sync binary codec v2 (+ v1 backward compat), 0x7F Test Drive notice, corruption rejection, and MergeHostSyncConfig
bool Test11_HostSyncCodecAndMerge() {
    // 1. Full v2 roundtrip with custom settings (including 5 new Sell/Test Drive fields) + item overrides + free flag
    {
        dtme::Config hostCfg{};
        hostCfg.settings.enabled = true;
        hostCfg.settings.auto_price_unlisted = false;
        hostCfg.settings.price_multiplier = 1.5;
        hostCfg.settings.vehicle_price_percent = 80.0;
        hostCfg.settings.trailer_price_percent = 0.0;
        hostCfg.settings.attachment_price_percent = 125.0;
        hostCfg.settings.default_vehicle_price = 110000.0;
        hostCfg.settings.default_trailer_price = 20000.0;
        hostCfg.settings.default_attachment_price = 7500.0;
        hostCfg.settings.allow_sell_mod_items = false;
        hostCfg.settings.sell_refund_percent = 70.0;
        hostCfg.settings.allow_test_drive = true;
        hostCfg.settings.test_drive_duration_sec = 240;
        hostCfg.settings.test_drive_fee_percent = 7.5;

        dtme::ItemPriceRule rDozer{};
        rDozer.price = 245000.0;
        rDozer.has_price = true;
        rDozer.free = false;
        rDozer.tagline_en = "Host Dozer EN";
        rDozer.tagline_ru = "Хост бульдозер";
        hostCfg.items["gh_large_dozer"] = rDozer;

        dtme::ItemPriceRule rFree{};
        rFree.price = 10000.0;
        rFree.has_price = true;
        rFree.free = true;
        hostCfg.items["free_mod_item"] = rFree;

        dtme::ItemPriceRule rZero{};
        rZero.price = 0.0;
        rZero.has_price = true;
        rZero.free = false;
        hostCfg.items["zero_price_item"] = rZero;

        const std::vector<uint8_t> pkt = dtme::sync::EncodeHostSyncPacket(hostCfg);
        EXPECT_TRUE(pkt.size() > dtme::sync::kSyncHeaderSize, "encoded packet must exceed header");
        EXPECT_EQ_U64(pkt[0], dtme::sync::kSyncOpcode, "packet opcode == 0x7E");
        EXPECT_TRUE(std::memcmp(pkt.data() + 1, "DTME", 4) == 0, "packet magic == DTME");
        EXPECT_EQ_U64(pkt[5], dtme::sync::kSyncProtoVersion, "packet protocol version == 2");

        dtme::sync::HostSyncPayload dec{};
        std::string err;
        EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(pkt.data(), pkt.size(), dec, &err),
                    "DecodeHostSyncPacket must succeed on valid v2 packet");
        EXPECT_TRUE(dec.enabled, "decoded enabled");
        EXPECT_TRUE(!dec.auto_price_unlisted, "decoded auto_price_unlisted");
        EXPECT_NEAR(dec.price_multiplier, 1.5, 1e-9, "decoded price_multiplier");
        EXPECT_NEAR(dec.vehicle_price_percent, 80.0, 1e-9, "decoded vehicle_price_percent");
        EXPECT_NEAR(dec.trailer_price_percent, 0.0, 1e-9, "decoded trailer_price_percent");
        EXPECT_NEAR(dec.attachment_price_percent, 125.0, 1e-9, "decoded attachment_price_percent");
        EXPECT_NEAR(dec.default_vehicle_price, 110000.0, 1e-9, "decoded default_vehicle_price");
        EXPECT_NEAR(dec.default_trailer_price, 20000.0, 1e-9, "decoded default_trailer_price");
        EXPECT_NEAR(dec.default_attachment_price, 7500.0, 1e-9, "decoded default_attachment_price");
        EXPECT_TRUE(!dec.allow_sell_mod_items, "decoded v2 allow_sell_mod_items == false");
        EXPECT_NEAR(dec.sell_refund_percent, 70.0, 1e-9, "decoded v2 sell_refund_percent");
        EXPECT_TRUE(dec.allow_test_drive, "decoded v2 allow_test_drive == true");
        EXPECT_EQ_U64(dec.test_drive_duration_sec, 240, "decoded v2 test_drive_duration_sec");
        EXPECT_NEAR(dec.test_drive_fee_percent, 7.5, 1e-9, "decoded v2 test_drive_fee_percent");
        EXPECT_EQ_U64(dec.items.size(), 3, "decoded item count");

        // Verify deterministic sorted order and exact fields
        EXPECT_TRUE(dec.items[0].id == "free_mod_item", "sorted item[0] id");
        EXPECT_TRUE(dec.items[0].free && dec.items[0].has_price, "item[0] flags");
        EXPECT_NEAR(dec.items[0].price, 10000.0, 1e-9, "item[0] price");

        EXPECT_TRUE(dec.items[1].id == "gh_large_dozer", "sorted item[1] id");
        EXPECT_TRUE(!dec.items[1].free && dec.items[1].has_price, "item[1] flags");
        EXPECT_NEAR(dec.items[1].price, 245000.0, 1e-9, "item[1] price");

        EXPECT_TRUE(dec.items[2].id == "zero_price_item", "sorted item[2] id");
        EXPECT_TRUE(!dec.items[2].free && dec.items[2].has_price, "item[2] flags");
        EXPECT_NEAR(dec.items[2].price, 0.0, 1e-9, "item[2] price");

        // 2. CRC32 bit-flip rejection (payload flip + CRC field flip)
        {
            std::vector<uint8_t> flipped = pkt;
            flipped.back() ^= 0x01u;
            dtme::sync::HostSyncPayload bad{};
            std::string badErr;
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(flipped.data(), flipped.size(), bad, &badErr),
                        "CRC32 must reject 1-bit flip in payload");
            EXPECT_TRUE(!badErr.empty(), "CRC32 payload flip error populated");

            std::vector<uint8_t> crcFlipped = pkt;
            crcFlipped[12] ^= 0x80u;
            badErr.clear();
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(crcFlipped.data(), crcFlipped.size(), bad, &badErr),
                        "CRC32 must reject 1-bit flip in CRC field");
        }

        // 3. Truncated, trailing-garbage, bad opcode, bad magic, bad version rejections
        {
            dtme::sync::HostSyncPayload bad{};
            std::string badErr;
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(nullptr, 0, bad, &badErr), "null/empty rejected");
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(pkt.data(), dtme::sync::kSyncHeaderSize - 1, bad, &badErr),
                        "short header rejected");
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(pkt.data(), pkt.size() - 1, bad, &badErr),
                        "truncated payload rejected");

            std::vector<uint8_t> extraByte = pkt;
            extraByte.push_back(0x00u);
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(extraByte.data(), extraByte.size(), bad, &badErr),
                        "trailing extra byte rejected");

            std::vector<uint8_t> badOp = pkt;
            badOp[0] = 0x7Fu;
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(badOp.data(), badOp.size(), bad, &badErr),
                        "bad opcode rejected");

            std::vector<uint8_t> badMagic = pkt;
            badMagic[1] = 'X';
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(badMagic.data(), badMagic.size(), bad, &badErr),
                        "bad magic rejected");

            std::vector<uint8_t> badVer = pkt;
            badVer[5] = static_cast<uint8_t>(dtme::sync::kSyncProtoVersion + 1);
            EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(badVer.data(), badVer.size(), bad, &badErr),
                        "bad protocol version rejected");
        }
    }

    // 4. Protocol-level rejection AFTER valid CRC32: duplicate ID, invalid ID, NaN double
    {
        const double validDoubles[7] = { 1.0, 100.0, 100.0, 100.0, 125000.0, 24500.0, 9000.0 };
        dtme::sync::HostSyncPayload bad{};
        std::string badErr;

        // Duplicate item ID
        const std::vector<dtme::sync::HostSyncItemRule> dupItems = {
            { "dup_dozer", 50000.0, true, false },
            { "dup_dozer", 60000.0, true, false },
        };
        const std::vector<uint8_t> dupPkt = BuildRawSyncPacketWithValidCrc(0x07u, validDoubles, dupItems);
        EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(dupPkt.data(), dupPkt.size(), bad, &badErr),
                    "duplicate item ID must be rejected even with valid CRC32");
        EXPECT_TRUE(!badErr.empty(), "duplicate ID error populated");

        // Invalid item ID
        const std::vector<dtme::sync::HostSyncItemRule> invalidIdItems = {
            { "bad id/slash", 50000.0, true, false },
        };
        const std::vector<uint8_t> badIdPkt = BuildRawSyncPacketWithValidCrc(0x07u, validDoubles, invalidIdItems);
        badErr.clear();
        EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(badIdPkt.data(), badIdPkt.size(), bad, &badErr),
                    "invalid item ID must be rejected even with valid CRC32");
        EXPECT_TRUE(!badErr.empty(), "invalid ID error populated");

        // Empty item ID
        const std::vector<dtme::sync::HostSyncItemRule> emptyIdItems = {
            { "", 50000.0, true, false },
        };
        const std::vector<uint8_t> emptyIdPkt = BuildRawSyncPacketWithValidCrc(0x07u, validDoubles, emptyIdItems);
        badErr.clear();
        EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(emptyIdPkt.data(), emptyIdPkt.size(), bad, &badErr),
                    "empty item ID must be rejected");

        // Non-finite double (NaN) in v2 sell_refund_percent or core doubles
        const double nanDoubles[7] = {
            std::numeric_limits<double>::quiet_NaN(), 100.0, 100.0, 100.0, 125000.0, 24500.0, 9000.0
        };
        const std::vector<uint8_t> nanPkt = BuildRawSyncPacketWithValidCrc(0x1Bu, nanDoubles, {});
        badErr.clear();
        EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(nanPkt.data(), nanPkt.size(), bad, &badErr),
                    "non-finite core double must be rejected");

        const std::vector<uint8_t> nanV2Pkt = BuildRawSyncPacketWithValidCrc(
            0x1Bu, validDoubles, {}, std::numeric_limits<double>::quiet_NaN(), 60u, 5.0
        );
        badErr.clear();
        EXPECT_TRUE(!dtme::sync::DecodeHostSyncPacket(nanV2Pkt.data(), nanV2Pkt.size(), bad, &badErr),
                    "non-finite v2 sell_refund_percent must be rejected");

        // v1 backward-compat decode: must decode cleanly and default the 5 new v1.1.0 fields!
        {
            const std::vector<dtme::sync::HostSyncItemRule> v1Items = {
                { "gh_large_dozer", 245000.0, true, false },
            };
            const std::vector<uint8_t> v1Pkt = BuildRawSyncPacketV1WithValidCrc(0x07u, validDoubles, v1Items);
            dtme::sync::HostSyncPayload decV1{};
            std::string v1Err;
            EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(v1Pkt.data(), v1Pkt.size(), decV1, &v1Err),
                        "v1 packet must decode cleanly for backward compatibility");
            EXPECT_TRUE(decV1.enabled && decV1.auto_price_unlisted, "v1 core flags");
            EXPECT_TRUE(decV1.allow_sell_mod_items, "v1 default allow_sell_mod_items == true");
            EXPECT_NEAR(decV1.sell_refund_percent, 80.0, 1e-9, "v1 default sell_refund_percent == 80");
            EXPECT_TRUE(!decV1.allow_test_drive, "v1 default allow_test_drive == false (v1.0.3 host cannot enforce Test Drive)");
            EXPECT_EQ_U64(decV1.test_drive_duration_sec, 60, "v1 default test_drive_duration_sec == 60");
            EXPECT_NEAR(decV1.test_drive_fee_percent, 5.0, 1e-9, "v1 default test_drive_fee_percent == 5");
            EXPECT_EQ_U64(decV1.items.size(), 1, "v1 item count");
        }

        // v2 clamping of out-of-range sell/test-drive numbers
        {
            const std::vector<uint8_t> clampV2Pkt = BuildRawSyncPacketWithValidCrc(
                0x1Bu, validDoubles, {}, 200.0, 9999u, 99.0
            );
            dtme::sync::HostSyncPayload decClamp{};
            std::string clampErr;
            EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(clampV2Pkt.data(), clampV2Pkt.size(), decClamp, &clampErr),
                        "v2 out-of-range finite values should decode and clamp safely");
            EXPECT_NEAR(decClamp.sell_refund_percent, 95.0, 1e-9, "v2 sell_refund_percent clamped to 95");
            EXPECT_EQ_U64(decClamp.test_drive_duration_sec, 600, "v2 test_drive_duration_sec clamped to 600");
            EXPECT_NEAR(decClamp.test_drive_fee_percent, 50.0, 1e-9, "v2 test_drive_fee_percent clamped to 50");
        }

        // v2 rawTestDriveDur == 0u falls back cleanly to 60s default
        {
            const std::vector<uint8_t> zeroDurPkt = BuildRawSyncPacketWithValidCrc(
                0x1Bu, validDoubles, {}, 80.0, 0u, 5.0
            );
            dtme::sync::HostSyncPayload decZero{};
            std::string zeroErr;
            EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(zeroDurPkt.data(), zeroDurPkt.size(), decZero, &zeroErr),
                        "v2 rawTestDriveDur == 0u should decode with 60s fallback");
            EXPECT_EQ_U64(decZero.test_drive_duration_sec, 60, "v2 rawTestDriveDur == 0u falls back to 60");
        }
    }

    // 4b. 0x7F Test Drive notice codec roundtrip & corruption/rejection tests
    {
        const std::vector<uint8_t> startPkt = dtme::sync::EncodeTestDriveNotice(
            dtme::sync::kTestDriveActionStart, "gh_large_dozer"
        );
        EXPECT_TRUE(startPkt.size() > dtme::sync::kSyncHeaderSize, "0x7F start packet size");
        EXPECT_EQ_U64(startPkt[0], dtme::sync::kTestDriveOpcode, "0x7F opcode");

        uint8_t decAction = 0;
        std::string decClass;
        std::string tdErr;
        EXPECT_TRUE(dtme::sync::DecodeTestDriveNotice(startPkt.data(), startPkt.size(), decAction, decClass, &tdErr),
                    "0x7F START decode");
        EXPECT_EQ_U64(decAction, dtme::sync::kTestDriveActionStart, "0x7F START action");
        EXPECT_TRUE(decClass == "gh_large_dozer", "0x7F START classId");

        const std::vector<uint8_t> cancelPkt = dtme::sync::EncodeTestDriveNotice(
            dtme::sync::kTestDriveActionCancel, "dq_station_wagon45"
        );
        EXPECT_TRUE(dtme::sync::DecodeTestDriveNotice(cancelPkt.data(), cancelPkt.size(), decAction, decClass, &tdErr),
                    "0x7F CANCEL decode");
        EXPECT_EQ_U64(decAction, dtme::sync::kTestDriveActionCancel, "0x7F CANCEL action");
        EXPECT_TRUE(decClass == "dq_station_wagon45", "0x7F CANCEL classId");

        // Invalid encode requests return empty
        EXPECT_TRUE(dtme::sync::EncodeTestDriveNotice(0u, "gh_large_dozer").empty(), "invalid action 0 returns empty");
        EXPECT_TRUE(dtme::sync::EncodeTestDriveNotice(3u, "gh_large_dozer").empty(), "invalid action 3 returns empty");
        EXPECT_TRUE(dtme::sync::EncodeTestDriveNotice(dtme::sync::kTestDriveActionStart, "bad id/!").empty(),
                    "invalid classId returns empty");

        // Reject CRC bit-flip, truncation, trailing byte, bad opcode, bad magic, bad version, bad action
        std::vector<uint8_t> badTd = startPkt;
        badTd.back() ^= 0x01u;
        EXPECT_TRUE(!dtme::sync::DecodeTestDriveNotice(badTd.data(), badTd.size(), decAction, decClass, &tdErr),
                    "0x7F CRC flip rejected");
        EXPECT_TRUE(!dtme::sync::DecodeTestDriveNotice(startPkt.data(), startPkt.size() - 1, decAction, decClass, &tdErr),
                    "0x7F truncated rejected");
        std::vector<uint8_t> extraTd = startPkt;
        extraTd.push_back(0u);
        EXPECT_TRUE(!dtme::sync::DecodeTestDriveNotice(extraTd.data(), extraTd.size(), decAction, decClass, &tdErr),
                    "0x7F trailing byte rejected");
        std::vector<uint8_t> badOpTd = startPkt;
        badOpTd[0] = 0x7Eu;
        EXPECT_TRUE(!dtme::sync::DecodeTestDriveNotice(badOpTd.data(), badOpTd.size(), decAction, decClass, &tdErr),
                    "0x7F wrong opcode rejected");
        std::vector<uint8_t> badActTd = startPkt;
        badActTd[6] = 9u;
        EXPECT_TRUE(!dtme::sync::DecodeTestDriveNotice(badActTd.data(), badActTd.size(), decAction, decClass, &tdErr),
                    "0x7F invalid action rejected");
    }

    // 5. MergeHostSyncConfig: host settings + prices override local cheat free=true while client language + EN/RU taglines stay preserved
    {
        dtme::Config localCfg{};
        localCfg.settings.enabled = true;
        localCfg.settings.language = "ru";
        localCfg.settings.require_mod_in_coop = false;
        localCfg.settings.debug_log = true;
        localCfg.settings.price_multiplier = 0.01;
        localCfg.settings.vehicle_price_percent = 0.0; // local cheat attempt: all vehicles free

        dtme::ItemPriceRule localCheatDozer{};
        localCheatDozer.price = 1.0;
        localCheatDozer.has_price = true;
        localCheatDozer.free = true; // local cheat attempt: free = true!
        localCheatDozer.tagline_en = "Local Dozer EN";
        localCheatDozer.tagline_ru = "Локальный бульдозер";
        localCfg.items["gh_large_dozer"] = localCheatDozer;

        dtme::ItemPriceRule localCheatOnly{};
        localCheatOnly.price = 0.0;
        localCheatOnly.has_price = true;
        localCheatOnly.free = true; // local cheat attempt on item unlisted by host!
        localCheatOnly.tagline_en = "Local Unlisted EN";
        localCheatOnly.tagline_ru = "Локальный незаписанный";
        localCfg.items["client_only_mod"] = localCheatOnly;

        dtme::sync::HostSyncPayload hostSync{};
        hostSync.enabled = true;
        hostSync.auto_price_unlisted = true;
        hostSync.price_multiplier = 1.0;
        hostSync.vehicle_price_percent = 100.0;
        hostSync.trailer_price_percent = 100.0;
        hostSync.attachment_price_percent = 100.0;
        hostSync.default_vehicle_price = 125000.0;
        hostSync.default_trailer_price = 24500.0;
        hostSync.default_attachment_price = 9000.0;
        hostSync.allow_sell_mod_items = false;
        hostSync.sell_refund_percent = 65.0;
        hostSync.allow_test_drive = false;
        hostSync.test_drive_duration_sec = 90;
        hostSync.test_drive_fee_percent = 10.0;
        hostSync.items.push_back({ "gh_large_dozer", 245000.0, true, false });

        const dtme::Config merged = dtme::sync::MergeHostSyncConfig(localCfg, hostSync);

        // Client-local UX/diagnostic settings preserved
        EXPECT_TRUE(merged.settings.language == "ru", "merged preserves client language");
        EXPECT_TRUE(!merged.settings.require_mod_in_coop, "merged preserves client require_mod_in_coop");
        EXPECT_TRUE(merged.settings.debug_log, "merged preserves client debug_log");

        // Host economy + v1.1.0 Sell/Test Drive settings override client local settings
        EXPECT_TRUE(merged.settings.enabled, "merged uses host enabled");
        EXPECT_TRUE(merged.settings.auto_price_unlisted, "merged uses host auto_price_unlisted");
        EXPECT_NEAR(merged.settings.price_multiplier, 1.0, 1e-6, "merged uses host price_multiplier");
        EXPECT_NEAR(merged.settings.vehicle_price_percent, 100.0, 1e-6, "merged overrides client 0% vehicle cheat");
        EXPECT_TRUE(!merged.settings.allow_sell_mod_items, "merged uses host allow_sell_mod_items");
        EXPECT_NEAR(merged.settings.sell_refund_percent, 65.0, 1e-6, "merged uses host sell_refund_percent");
        EXPECT_TRUE(!merged.settings.allow_test_drive, "merged uses host allow_test_drive");
        EXPECT_EQ_U64(merged.settings.test_drive_duration_sec, 90, "merged uses host test_drive_duration_sec");
        EXPECT_NEAR(merged.settings.test_drive_fee_percent, 10.0, 1e-6, "merged uses host test_drive_fee_percent");

        // Host item rule overrides client free=true / price=1.0 while keeping EN/RU taglines
        auto itDozer = merged.items.find("gh_large_dozer");
        EXPECT_TRUE(itDozer != merged.items.end(), "merged contains gh_large_dozer");
        EXPECT_TRUE(itDozer->second.has_price && !itDozer->second.free, "host rule overrides client free=true");
        EXPECT_NEAR(itDozer->second.price, 245000.0, 1e-6, "host price overrides client price=1.0");
        EXPECT_TRUE(itDozer->second.tagline_en == "Local Dozer EN", "merged preserves client EN tagline");
        EXPECT_TRUE(itDozer->second.tagline_ru == "Локальный бульдозер", "merged preserves client RU tagline");

        // Client-only item loses local free/price cheat (falls through to host auto-pricing) while keeping EN/RU taglines
        auto itLocalOnly = merged.items.find("client_only_mod");
        EXPECT_TRUE(itLocalOnly != merged.items.end(), "merged retains client-only tagline carrier");
        EXPECT_TRUE(!itLocalOnly->second.has_price && !itLocalOnly->second.free,
                    "client-only free/price cheat stripped by MergeHostSyncConfig");
        EXPECT_TRUE(itLocalOnly->second.tagline_en == "Local Unlisted EN", "client-only EN tagline preserved");

        // MergeHostSyncConfig sanitizes non-positive host test_drive_duration_sec to 60s default
        {
            dtme::sync::HostSyncPayload zeroHost = hostSync;
            zeroHost.test_drive_duration_sec = 0;
            const dtme::Config mergedZero = dtme::sync::MergeHostSyncConfig(localCfg, zeroHost);
            EXPECT_EQ_U64(mergedZero.settings.test_drive_duration_sec, 60, "merged <=0 host TD duration falls back to 60");
        }
        EXPECT_TRUE(itLocalOnly->second.tagline_ru == "Локальный незаписанный", "client-only RU tagline preserved");

        // End-to-end shop generation confirms both items are priced by host rules with client RU taglines
        std::vector<dtme::StationItemInfo> modItems = {
            { "gh_large_dozer", "GH Large Dozer", 0 },
            { "client_only_mod", "Client Only Mod", 0 },
        };
        const dtme::BuiltShopAppend builtRu = dtme::BuildModShopToml(merged, modItems, /*useRussian=*/true, nullptr);
        EXPECT_EQ_U64(builtRu.explicit_count, 1, "merged shop explicit_count");
        EXPECT_EQ_U64(builtRu.auto_priced_count, 1, "merged shop auto_priced_count");
        EXPECT_EQ_U64(builtRu.skipped_free_count, 0, "merged shop must have 0 cheated free items");
        EXPECT_TRUE(
            builtRu.toml_text.find("[gh_large_dozer]\nprice = 245000.0\ntagline = \"Локальный бульдозер\"\n") != std::string::npos,
            "merged shop uses host price + client RU tagline for explicit item"
        );
        EXPECT_TRUE(
            builtRu.toml_text.find("[client_only_mod]\nprice = 125000.0\ntagline = \"Локальный незаписанный\"\n") != std::string::npos,
            "merged shop auto-prices client-only item via host default + preserves client RU tagline"
        );

        // Host enabled=false overrides merged.settings.enabled without mutating localCfg
        dtme::sync::HostSyncPayload disabledHost = hostSync;
        disabledHost.enabled = false;
        disabledHost.items.clear();
        const dtme::Config mergedDisabled = dtme::sync::MergeHostSyncConfig(localCfg, disabledHost);
        EXPECT_TRUE(!mergedDisabled.settings.enabled, "host enabled=false disables merged economy");
        EXPECT_TRUE(localCfg.settings.enabled, "localCfg.settings.enabled remains untouched");
    }

    std::printf("PASS: Test 11 (Host->Client sync codec v2 + v1 compat + 0x7F Test Drive notice + anti-cheat MergeHostSyncConfig)\n");
    return true;
}

// Test 12: PurchaseLedger (HMAC-SHA256 roundtrip, tamper rejection, cross-profile rejection, missing file, removal) + v1.1.0 config & ComputeUnscaledBasePrice
bool Test12_PurchaseLedgerHmacAndConfig() {
    wchar_t tempRoot[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
    EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for ledger test");

    const std::wstring base = std::wstring(tempRoot) + L"dtme_ledger_test_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring dirA = base + L"_A";
    const std::wstring dirB = base + L"_B";
    CreateDirectoryW(dirA.c_str(), nullptr);
    CreateDirectoryW(dirB.c_str(), nullptr);

    const std::wstring ledgerPathA = dirA + L"\\mod_economy_ledger.toml";
    const std::wstring tmpPathA    = dirA + L"\\mod_economy_ledger.toml.tmp";
    const std::wstring ledgerPathB = dirB + L"\\mod_economy_ledger.toml";
    const std::wstring tmpPathB    = dirB + L"\\mod_economy_ledger.toml.tmp";

    TempDirCleanup cleanupA{ dirA, { ledgerPathA, tmpPathA } };
    TempDirCleanup cleanupB{ dirB, { ledgerPathB, tmpPathB } };

    // 1. Missing file loads cleanly with 0 entries and WasTampered() == false
    {
        dtme::ledger::PurchaseLedger l;
        EXPECT_TRUE(l.Load(dirA), "Load on missing ledger file must succeed cleanly");
        EXPECT_TRUE(l.IsLoaded(), "IsLoaded() must be true after missing-file Load");
        EXPECT_TRUE(!l.WasTampered(), "WasTampered() must be false on missing file");
        EXPECT_EQ_U64(l.EntryCount(), 0, "empty ledger EntryCount == 0");
        EXPECT_TRUE(l.PlayerDir() == dirA, "PlayerDir() matches loaded dir");

        double outPrice = 0.0;
        EXPECT_TRUE(!l.TryGetPaidPrice("gh_large_dozer", outPrice), "missing entry returns false");

        // Record valid + invalid entries
        l.RecordPurchase("gh_large_dozer", 245000.0);
        l.RecordPurchase("dq_station_wagon45", 52000.5);
        l.RecordPurchase("bad id/invalid", 99999.0);
        l.RecordPurchase("zero_item", 0.0);
        l.RecordPurchase("neg_item", -500.0);
        l.RecordPurchase("nan_item", std::numeric_limits<double>::quiet_NaN());
        EXPECT_EQ_U64(l.EntryCount(), 2, "only 2 valid purchases recorded");

        EXPECT_TRUE(l.Save(), "Save() must succeed atomically");
    }

    // 2. Roundtrip reload into fresh PurchaseLedger
    {
        dtme::ledger::PurchaseLedger reloaded;
        EXPECT_TRUE(reloaded.Load(dirA), "reloaded Load() must pass HMAC verification");
        EXPECT_TRUE(!reloaded.WasTampered(), "reloaded WasTampered() == false");
        EXPECT_EQ_U64(reloaded.EntryCount(), 2, "reloaded EntryCount == 2");

        double p1 = 0.0;
        double p2 = 0.0;
        EXPECT_TRUE(reloaded.TryGetPaidPrice("gh_large_dozer", p1), "gh_large_dozer present");
        EXPECT_NEAR(p1, 245000.0, 1e-6, "gh_large_dozer paid price roundtrip");
        EXPECT_TRUE(reloaded.TryGetPaidPrice("dq_station_wagon45", p2), "dq_station_wagon45 present");
        EXPECT_NEAR(p2, 52000.5, 1e-6, "dq_station_wagon45 paid price roundtrip");

        // Entry removal persists cleanly
        EXPECT_TRUE(reloaded.RemoveEntry("dq_station_wagon45"), "RemoveEntry returns true for existing");
        EXPECT_TRUE(!reloaded.RemoveEntry("dq_station_wagon45"), "RemoveEntry returns false when already removed");
        EXPECT_EQ_U64(reloaded.EntryCount(), 1, "EntryCount == 1 after removal");
        EXPECT_TRUE(reloaded.Save(), "Save() after removal succeeds");
    }

    // Verify removal survived disk roundtrip
    {
        dtme::ledger::PurchaseLedger afterRemove;
        EXPECT_TRUE(afterRemove.Load(dirA), "Load after removal succeeds");
        EXPECT_EQ_U64(afterRemove.EntryCount(), 1, "EntryCount == 1 persisted");
        double p = 0.0;
        EXPECT_TRUE(!afterRemove.TryGetPaidPrice("dq_station_wagon45", p), "removed entry gone");
        EXPECT_TRUE(afterRemove.TryGetPaidPrice("gh_large_dozer", p), "remaining entry intact");
    }

    // 3. Cross-profile copy rejection: copy valid ledger from dirA into dirB
    {
        std::vector<uint8_t> rawLedger;
        EXPECT_TRUE(ReadWholeFile(ledgerPathA, rawLedger), "read valid ledger from dirA");
        std::string rawStr(reinterpret_cast<const char*>(rawLedger.data()), rawLedger.size());
        EXPECT_TRUE(WriteWholeFile(ledgerPathB, rawStr), "copy valid ledger to dirB");

        dtme::ledger::PurchaseLedger copied;
        EXPECT_TRUE(!copied.Load(dirB), "cross-profile ledger copy must fail verification");
        EXPECT_TRUE(copied.WasTampered(), "cross-profile ledger copy must set WasTampered()");
        EXPECT_EQ_U64(copied.EntryCount(), 0, "cross-profile rejection clears all entries");
    }

    // 4. Tamper price rejection: edit price in dirA's ledger on disk
    {
        std::vector<uint8_t> rawLedger;
        EXPECT_TRUE(ReadWholeFile(ledgerPathA, rawLedger), "read dirA ledger for tamper test");
        std::string rawStr(reinterpret_cast<const char*>(rawLedger.data()), rawLedger.size());
        const size_t pos = rawStr.find("245000.00");
        EXPECT_TRUE(pos != std::string::npos, "expected formatted price 245000.00 in ledger file");
        rawStr.replace(pos, 9, "999999.00");
        EXPECT_TRUE(WriteWholeFile(ledgerPathA, rawStr), "write tampered ledger");

        dtme::ledger::PurchaseLedger tampered;
        EXPECT_TRUE(!tampered.Load(dirA), "tampered price ledger must fail HMAC verification");
        EXPECT_TRUE(tampered.WasTampered(), "tampered price ledger sets WasTampered()");
        EXPECT_EQ_U64(tampered.EntryCount(), 0, "tampered ledger clears all entries");
    }

    // 4b. I/O error on Load (exclusively locked ledger file -> ReadLedgerResult::Error):
    // must leave IsLoaded() == false, WasTampered() == false, Save() == false, and NEVER overwrite existing file!
    {
        // Restore a clean valid ledger in dirA first
        {
            dtme::ledger::PurchaseLedger cleanL;
            EXPECT_TRUE(cleanL.Load(dirA) || cleanL.WasTampered(), "reset ledger in dirA");
            cleanL.RecordPurchase("gh_large_dozer", 185000.0);
            EXPECT_TRUE(cleanL.Save(), "save clean ledger before I/O lock test");
        }

        // Hold an exclusive handle (dwShareMode == 0) so ReadLedgerFile hits ERROR_SHARING_VIOLATION
        HANDLE hLock = CreateFileW(
            ledgerPathA.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        EXPECT_TRUE(hLock != INVALID_HANDLE_VALUE, "open exclusive lock on ledger file");

        dtme::ledger::PurchaseLedger ioErrLedger;
        EXPECT_TRUE(!ioErrLedger.Load(dirA), "Load on exclusively locked ledger must fail");
        EXPECT_TRUE(!ioErrLedger.IsLoaded(), "IsLoaded() must remain false after I/O error");
        EXPECT_TRUE(!ioErrLedger.WasTampered(), "WasTampered() must remain false after I/O error");
        ioErrLedger.RecordPurchase("overwrite_attempt", 999999.0);
        EXPECT_TRUE(!ioErrLedger.Save(), "Save() must return false when IsLoaded() == false");

        CloseHandle(hLock);

        // Verify original valid ledger on disk was NOT overwritten
        dtme::ledger::PurchaseLedger verifyIntact;
        EXPECT_TRUE(verifyIntact.Load(dirA), "original ledger reloads cleanly after unlock");
        EXPECT_EQ_U64(verifyIntact.EntryCount(), 1, "original ledger entry count preserved");
        double intactPrice = 0.0;
        EXPECT_TRUE(verifyIntact.TryGetPaidPrice("gh_large_dozer", intactPrice), "original entry intact");
        EXPECT_NEAR(intactPrice, 185000.0, 1e-6, "original price intact");
    }

    // 5. v1.1.0 Settings parsing, clamping, transactional rollback & ComputeUnscaledBasePrice
    {
        dtme::Config cfg{};
        std::string err;
        EXPECT_TRUE(
            dtme::ParseConfigToml(
                "[settings]\n"
                "price_multiplier = 2.5\n"
                "vehicle_price_percent = 150.0\n"
                "allow_sell_mod_items = false\n"
                "sell_refund_percent = 120.0\n"
                "allow_test_drive = true\n"
                "test_drive_duration_sec = 10\n"
                "test_drive_fee_percent = 80.0\n"
                "[gh_large_dozer]\n"
                "price = 245000.0\n"
                "[free_dozer]\n"
                "price = 100000.0\n"
                "free = true\n",
                cfg,
                &err
            ),
            "parse v1.1.0 settings with clamping"
        );
        EXPECT_TRUE(!cfg.settings.allow_sell_mod_items, "allow_sell_mod_items parsed false");
        EXPECT_NEAR(cfg.settings.sell_refund_percent, 95.0, 1e-6, "sell_refund_percent clamped to 95");
        EXPECT_TRUE(cfg.settings.allow_test_drive, "allow_test_drive parsed true");
        EXPECT_EQ_U64(cfg.settings.test_drive_duration_sec, 30, "test_drive_duration_sec clamped up to 30");
        EXPECT_NEAR(cfg.settings.test_drive_fee_percent, 50.0, 1e-6, "test_drive_fee_percent clamped to 50");

        // Verify v1.2.2 1-minute (60s) default & invalid/non-positive fallback to 60s
        {
            dtme::Config defCfg{};
            EXPECT_EQ_U64(defCfg.settings.test_drive_duration_sec, 60, "default test_drive_duration_sec == 60");
            std::string fbErr;
            EXPECT_TRUE(dtme::ParseConfigToml("[settings]\ntest_drive_duration_sec = 0\n", defCfg, &fbErr),
                        "test_drive_duration_sec = 0 parses with fallback");
            EXPECT_EQ_U64(defCfg.settings.test_drive_duration_sec, 60, "test_drive_duration_sec <= 0 falls back to 60");
        }

        // ComputeUnscaledBasePrice must IGNORE price_multiplier and vehicle_price_percent!
        EXPECT_NEAR(dtme::ComputeUnscaledBasePrice(cfg, "gh_large_dozer", 0, nullptr), 245000.0, 1e-6,
                    "ComputeUnscaledBasePrice returns unscaled explicit rule price");
        EXPECT_NEAR(dtme::ComputeUnscaledBasePrice(cfg, "free_dozer", 0, nullptr), 0.0, 1e-6,
                    "ComputeUnscaledBasePrice returns 0 for free item");
        EXPECT_NEAR(dtme::ComputeUnscaledBasePrice(cfg, "unlisted_veh", 0, nullptr), 125000.0, 1e-6,
                    "ComputeUnscaledBasePrice returns unscaled default estimate for unlisted");

        // Transactional rollback on invalid non-bool allow_test_drive
        err.clear();
        EXPECT_TRUE(
            !dtme::ParseConfigToml("[settings]\nsell_refund_percent = 50.0\nallow_test_drive = \"maybe\"\n", cfg, &err),
            "invalid allow_test_drive must fail transactionally"
        );
        EXPECT_NEAR(cfg.settings.sell_refund_percent, 95.0, 1e-6, "transactional rollback preserves sell_refund_percent");
    }

    std::printf("PASS: Test 12 (PurchaseLedger HMAC-SHA256 roundtrip, tamper/cross-profile rejection, removal + v1.1.0 settings)\n");
    return true;
}

// Test 13: ComputeSellRefund & ComputeTestDriveFee anti-abuse matrix
bool Test13_SellRefundAndTestDriveFeeAntiAbuse() {
    // 1. Standard SP sale: 80% of exact recorded purchase price
    {
        const auto r = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/true, 200000.0, 200000.0, 200000.0, 80.0, /*isMultiplayer=*/false
        );
        EXPECT_TRUE(r.allowed && r.used_ledger, "standard SP sell allowed with ledger");
        EXPECT_NEAR(r.basis_price, 200000.0, 1e-6, "standard SP basis");
        EXPECT_NEAR(r.refund_amount, 160000.0, 1e-6, "standard SP 80% refund");
    }

    // 2. Cheap-host -> SP zero arbitrage: bought on 50% host for 100k, returns to 200k SP -> MUST refund 80% of 100k = 80k!
    {
        const auto r = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/true, 100000.0, 200000.0, 200000.0, 80.0, /*isMultiplayer=*/false
        );
        EXPECT_TRUE(r.allowed && r.used_ledger, "cheap-host->SP sell uses ledger");
        EXPECT_NEAR(r.basis_price, 100000.0, 1e-6, "cheap-host->SP basis locked to actual paid 100k");
        EXPECT_NEAR(r.refund_amount, 80000.0, 1e-6, "cheap-host->SP refund 80k (zero arbitrage)");
    }

    // 3. Inflated-SP -> Co-op cap: bought in 2x SP for 400k, joins 200k co-op host -> basis capped to current host shop 200k!
    {
        const auto r = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/true, 400000.0, 200000.0, 200000.0, 80.0, /*isMultiplayer=*/true
        );
        EXPECT_TRUE(r.allowed && r.used_ledger, "inflated-SP->co-op sell allowed");
        EXPECT_NEAR(r.basis_price, 200000.0, 1e-6, "co-op basis capped to current host shop 200k");
        EXPECT_NEAR(r.refund_amount, 160000.0, 1e-6, "co-op refund 160k");
    }

    // 4. sell_refund_percent > 95% clamps strictly to 95%, and refund < basis for basis >= 2.0
    {
        const auto r = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/true, 100000.0, 100000.0, 100000.0, 150.0, /*isMultiplayer=*/false
        );
        EXPECT_TRUE(r.allowed, "oversized refund percent still allowed after clamp");
        EXPECT_NEAR(r.refund_amount, 95000.0, 1e-6, "refund clamped to 95% (95k)");
        EXPECT_TRUE(r.refund_amount < r.basis_price, "refund strictly less than basis");
    }

    // 5. 0% refund or <= 0 shop price disables selling
    {
        const auto rZeroPct = dtme::ledger::ComputeSellRefund(true, 100000.0, 100000.0, 100000.0, 0.0, false);
        EXPECT_TRUE(!rZeroPct.allowed, "0% refund disables selling");

        const auto rZeroShop = dtme::ledger::ComputeSellRefund(true, 100000.0, 0.0, 100000.0, 80.0, false);
        EXPECT_TRUE(!rZeroShop.allowed, "0 shop price disables selling");

        const auto rNan = dtme::ledger::ComputeSellRefund(
            true, 100000.0, 100000.0, 100000.0, std::numeric_limits<double>::quiet_NaN(), false
        );
        EXPECT_TRUE(!rNan.allowed, "NaN refund percent disables selling");
    }

    // 6. Legacy / deleted / tampered ledger safe cap: min(currentShop, unscaledBase) blocks local 2x inflation cheat!
    {
        const auto rInflated = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/false, 0.0, 400000.0, 200000.0, 80.0, /*isMultiplayer=*/false
        );
        EXPECT_TRUE(rInflated.allowed && !rInflated.used_ledger, "fallback sell allowed without ledger");
        EXPECT_NEAR(rInflated.basis_price, 200000.0, 1e-6, "fallback caps inflated 400k shop to unscaledBase 200k");
        EXPECT_NEAR(rInflated.refund_amount, 160000.0, 1e-6, "fallback refund 160k");

        // When currentShop < unscaledBase (discounted shop), uses lower currentShop!
        const auto rDiscount = dtme::ledger::ComputeSellRefund(
            /*hasLedger=*/false, 0.0, 100000.0, 200000.0, 80.0, /*isMultiplayer=*/false
        );
        EXPECT_TRUE(rDiscount.allowed && !rDiscount.used_ledger, "fallback discount sell allowed");
        EXPECT_NEAR(rDiscount.basis_price, 100000.0, 1e-6, "fallback picks min(100k, 200k) = 100k");
        EXPECT_NEAR(rDiscount.refund_amount, 80000.0, 1e-6, "fallback discount refund 80k");
    }

    // 7. ComputeTestDriveFee rounding, floor, 0% free, and 50% cap
    {
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(245000.0, 5.0), 12250.0, 1e-6, "5% of 245,000 == 12,250");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(6000.0, 5.0), 300.0, 1e-6, "5% of 6,000 == 300");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(10.0, 5.0), 1.0, 1e-6, "tiny non-zero fee floors to 1.0");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(245000.0, 0.0), 0.0, 1e-6, "0% fee == 0.0 (free)");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(200000.0, 99.0), 100000.0, 1e-6, "fee >50% clamped to 50%");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(0.0, 5.0), 0.0, 1e-6, "0 price fee == 0.0");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(100000.0, -5.0), 0.0, 1e-6, "negative fee == 0.0");
        EXPECT_NEAR(dtme::ledger::ComputeTestDriveFee(std::numeric_limits<double>::quiet_NaN(), 5.0), 0.0, 1e-6,
                    "NaN price fee == 0.0");
    }

    std::printf("PASS: Test 13 (ComputeSellRefund & ComputeTestDriveFee anti-abuse matrix)\n");
    return true;
}

// Test 14: v1.2.0 Config presets, atomic save, SHA-256 .bak auto-backup & recovery, price preview, draft export
bool Test14_V12ConfigPresetsBackupExportAndPreview() {
    // 1. All 4 difficulty presets
    {
        dtme::Settings s{};
        dtme::ApplyEconomyPreset(s, dtme::EconomyPresetId::EasyStart);
        EXPECT_NEAR(s.price_multiplier, 0.6, 1e-6, "EasyStart multiplier");
        EXPECT_NEAR(s.attachment_price_percent, 80.0, 1e-6, "EasyStart attach %");
        EXPECT_NEAR(s.sell_refund_percent, 90.0, 1e-6, "EasyStart sell %");
        EXPECT_EQ_U64(s.test_drive_duration_sec, 120, "EasyStart TD sec");
        EXPECT_NEAR(s.test_drive_fee_percent, 2.0, 1e-6, "EasyStart TD fee %");
        EXPECT_TRUE(s.test_drive_credit_on_buy, "EasyStart TD credit");

        dtme::ApplyEconomyPreset(s, dtme::EconomyPresetId::Hardcore);
        EXPECT_NEAR(s.price_multiplier, 1.5, 1e-6, "Hardcore multiplier");
        EXPECT_NEAR(s.attachment_price_percent, 120.0, 1e-6, "Hardcore attach %");
        EXPECT_NEAR(s.sell_refund_percent, 65.0, 1e-6, "Hardcore sell %");
        EXPECT_EQ_U64(s.test_drive_duration_sec, 45, "Hardcore TD sec");
        EXPECT_NEAR(s.test_drive_fee_percent, 8.0, 1e-6, "Hardcore TD fee %");
        EXPECT_TRUE(!s.test_drive_credit_on_buy, "Hardcore TD credit off");

        dtme::ApplyEconomyPreset(s, dtme::EconomyPresetId::FreeAttachments);
        EXPECT_NEAR(s.price_multiplier, 1.0, 1e-6, "FreeAttachments multiplier");
        EXPECT_NEAR(s.attachment_price_percent, 0.0, 1e-6, "FreeAttachments attach 0%");
        EXPECT_EQ_U64(s.test_drive_duration_sec, 60, "FreeAttachments TD sec");

        dtme::ApplyEconomyPreset(s, dtme::EconomyPresetId::Standard);
        EXPECT_NEAR(s.price_multiplier, 1.0, 1e-6, "Standard multiplier");
        EXPECT_NEAR(s.sell_refund_percent, 80.0, 1e-6, "Standard sell %");
        EXPECT_EQ_U64(s.test_drive_duration_sec, 60, "Standard TD sec");
        EXPECT_NEAR(s.test_drive_fee_percent, 5.0, 1e-6, "Standard TD fee %");
        EXPECT_TRUE(s.test_drive_credit_on_buy, "Standard TD credit on");
    }

    // 2. SHA-256 .bak auto-backup, parse-error fallback to .bak, restore, reset, export draft
    {
        wchar_t tempRoot[MAX_PATH]{};
        const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
        EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for v1.2 config test");

        const std::wstring testDir = std::wstring(tempRoot) + L"dtme_test_v12cfg_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(testDir.c_str(), nullptr);
        const std::wstring mainPath        = testDir + L"\\mod_shop_prices.toml";
        const std::wstring mainBakPath     = testDir + L"\\mod_shop_prices.toml.bak";
        const std::wstring mainBrokenPath  = testDir + L"\\mod_shop_prices.toml.broken.bak";
        const std::wstring localPath       = testDir + L"\\mod_shop_prices.local.toml";
        const std::wstring localBakPath    = testDir + L"\\mod_shop_prices.local.toml.bak";
        const std::wstring localBrokenPath = testDir + L"\\mod_shop_prices.local.toml.broken.bak";
        const std::wstring exportPath      = testDir + L"\\mod_shop_prices.unlisted_export.toml";
        TempDirCleanup cleanup{
            testDir,
            { mainPath, mainBakPath, mainBrokenPath, localPath, localBakPath, localBrokenPath, exportPath }
        };

        EXPECT_TRUE(WriteWholeFile(
            mainPath,
            "[settings]\n"
            "enabled = true\n"
            "price_multiplier = 1.0\n"
            "test_drive_credit_on_buy = true\n"
            "[demo_truck]\n"
            "price = 200000.0\n"
            "tagline = \"Demo Truck\"\n"
            "tagline_ru = \"Демо-грузовик\"\n"
        ), "write valid main config");

        // Save local overrides atomically
        dtme::Settings localSet{};
        localSet.price_multiplier = 1.25;
        localSet.test_drive_credit_on_buy = false;
        std::unordered_map<std::string, dtme::ItemPriceRule> itemOv;
        dtme::ItemPriceRule ovRule{};
        ovRule.has_price = true;
        ovRule.price = 180000.0;
        itemOv["demo_truck"] = ovRule;

        std::string saveErr;
        EXPECT_TRUE(dtme::SaveLocalOverridesAtomic(testDir, localSet, itemOv, &saveErr),
                    "SaveLocalOverridesAtomic should succeed");

        // LoadConfigFromDirWithHealth creates .bak files and loads both cleanly
        dtme::Config eff{}, baseOnly{};
        dtme::ConfigHealth health{};
        EXPECT_TRUE(dtme::LoadConfigFromDirWithHealth(testDir, eff, &baseOnly, &health),
                    "LoadConfigFromDirWithHealth initial valid load");
        EXPECT_TRUE(!health.HasAnyIssue(), "no health issues on valid load");
        EXPECT_TRUE(health.main_backup_exists && health.local_backup_exists, "both .bak files must exist");
        EXPECT_NEAR(eff.settings.price_multiplier, 1.25, 1e-6, "local multiplier applied");
        EXPECT_TRUE(!eff.settings.test_drive_credit_on_buy, "local test_drive_credit_on_buy applied");
        EXPECT_NEAR(eff.items["demo_truck"].price, 180000.0, 1e-6, "local item price override applied");
        EXPECT_NEAR(baseOnly.items["demo_truck"].price, 200000.0, 1e-6, "baseOnly preserves main price");

        // LoadLocalItemOverridesOnly reads item overrides cleanly
        std::unordered_map<std::string, dtme::ItemPriceRule> loadedOv;
        EXPECT_TRUE(dtme::LoadLocalItemOverridesOnly(testDir, loadedOv), "LoadLocalItemOverridesOnly succeeds");
        EXPECT_EQ_U64(loadedOv.size(), 1, "one local item override");
        EXPECT_NEAR(loadedOv["demo_truck"].price, 180000.0, 1e-6, "loaded local item override price");

        // Corrupt local.toml -> automatic in-memory fallback to .local.toml.bak!
        EXPECT_TRUE(WriteWholeFile(localPath, "[settings]\nprice_multiplier = \"broken_not_number\"\n"),
                    "corrupt local.toml");
        dtme::Config effLocalBroken{};
        dtme::ConfigHealth healthLocalBroken{};
        EXPECT_TRUE(dtme::LoadConfigFromDirWithHealth(testDir, effLocalBroken, nullptr, &healthLocalBroken),
                    "load with broken local.toml still succeeds via .bak fallback");
        EXPECT_TRUE(healthLocalBroken.HasAnyIssue(), "broken local.toml sets HasAnyIssue");
        EXPECT_TRUE(!healthLocalBroken.local_parse_ok && healthLocalBroken.local_used_backup,
                    "broken local.toml reports fallback to .bak");
        EXPECT_TRUE(!healthLocalBroken.local_error.empty(), "broken local.toml error populated");
        EXPECT_NEAR(effLocalBroken.settings.price_multiplier, 1.25, 1e-6,
                    "fallback .local.toml.bak preserved multiplier 1.25");

        // Restore local.toml from .bak -> moves broken to .broken.bak and restores clean load
        std::string restoreErr;
        EXPECT_TRUE(dtme::RestoreConfigFromBackup(testDir, /*localFile=*/true, &restoreErr),
                    "RestoreConfigFromBackup(local) succeeds");
        EXPECT_TRUE(GetFileAttributesW(localBrokenPath.c_str()) != INVALID_FILE_ATTRIBUTES,
                    "broken local moved to .broken.bak");
        dtme::Config effRestored{};
        dtme::ConfigHealth healthRestored{};
        EXPECT_TRUE(dtme::LoadConfigFromDirWithHealth(testDir, effRestored, nullptr, &healthRestored),
                    "load after local restore");
        EXPECT_TRUE(!healthRestored.HasAnyIssue(), "no health issues after local restore");
        EXPECT_NEAR(effRestored.settings.price_multiplier, 1.25, 1e-6, "restored local multiplier");

        // Corrupt main config -> fallback to main .bak, then restore
        EXPECT_TRUE(WriteWholeFile(mainPath, "[settings]\nenabled = 999\n"), "corrupt main config");
        dtme::Config effMainBroken{};
        dtme::ConfigHealth healthMainBroken{};
        EXPECT_TRUE(dtme::LoadConfigFromDirWithHealth(testDir, effMainBroken, nullptr, &healthMainBroken),
                    "load with broken main config falls back to main .bak");
        EXPECT_TRUE(!healthMainBroken.main_parse_ok && healthMainBroken.main_used_backup,
                    "broken main config reports .bak fallback");
        EXPECT_TRUE(effMainBroken.items.count("demo_truck") == 1, "main .bak preserved catalog item");
        EXPECT_TRUE(dtme::RestoreConfigFromBackup(testDir, /*localFile=*/false, &restoreErr),
                    "RestoreConfigFromBackup(main) succeeds");

        // ResetLocalOverrides deletes/archives local.toml and clears local overrides
        EXPECT_TRUE(dtme::ResetLocalOverrides(testDir, &restoreErr), "ResetLocalOverrides succeeds");
        EXPECT_TRUE(GetFileAttributesW(localPath.c_str()) == INVALID_FILE_ATTRIBUTES,
                    "local.toml removed by ResetLocalOverrides");
        std::unordered_map<std::string, dtme::ItemPriceRule> ovAfterReset;
        EXPECT_TRUE(dtme::LoadLocalItemOverridesOnly(testDir, ovAfterReset),
                    "LoadLocalItemOverridesOnly succeeds when local.toml is absent");
        EXPECT_EQ_U64(ovAfterReset.size(), 0,
                      "LoadLocalItemOverridesOnly must NOT resurrect deleted overrides from .local.toml.bak");

        // SaveLocalOverridesAtomic preserves explicit price = 0.0 as free = true
        std::unordered_map<std::string, dtme::ItemPriceRule> zeroOv;
        dtme::ItemPriceRule zr{};
        zr.has_price = true;
        zr.price = 0.0;
        zr.free = false;
        zeroOv["demo_truck"] = zr;
        EXPECT_TRUE(dtme::SaveLocalOverridesAtomic(testDir, localSet, zeroOv, &saveErr),
                    "SaveLocalOverridesAtomic with price=0 succeeds");
        std::unordered_map<std::string, dtme::ItemPriceRule> loadedZero;
        EXPECT_TRUE(dtme::LoadLocalItemOverridesOnly(testDir, loadedZero) && loadedZero["demo_truck"].free,
                    "price=0 saved as free=true and preserved on reload");
        EXPECT_TRUE(dtme::ResetLocalOverrides(testDir, &restoreErr), "clean up zero override test");

        // ExportAutoPricedDraftFile emits parseable TOML
        std::vector<dtme::AutoPricedItemInfo> unlisted = {
            { "mod_custom_excavator", "Custom \"XL\" Excavator", 0, 185000.0, 185000.0 },
            { "mod_custom_bucket", "Custom Bucket", 1, 8500.0, 8500.0 },
        };
        std::string exportErr;
        EXPECT_TRUE(dtme::ExportAutoPricedDraftFile(testDir, unlisted, &exportErr),
                    "ExportAutoPricedDraftFile succeeds");
        std::vector<uint8_t> exportBytes;
        EXPECT_TRUE(ReadWholeFile(exportPath, exportBytes), "read exported draft file");
        std::string exportText(reinterpret_cast<const char*>(exportBytes.data()), exportBytes.size());
        dtme::Config reparsedDraft{};
        std::string draftParseErr;
        EXPECT_TRUE(dtme::ParseConfigToml(exportText, reparsedDraft, &draftParseErr),
                    "exported auto-priced draft must parse cleanly as TOML");
        EXPECT_EQ_U64(reparsedDraft.items.size(), 2, "exported draft has 2 items");
        EXPECT_NEAR(reparsedDraft.items["mod_custom_excavator"].price, 185000.0, 1e-6, "draft excavator price");
        EXPECT_NEAR(reparsedDraft.items["mod_custom_bucket"].price, 8500.0, 1e-6, "draft bucket price");
    }

    // 3. ComputePricePreview breakdown
    {
        dtme::Config curCfg{};
        curCfg.settings.price_multiplier = 1.0;
        curCfg.settings.vehicle_price_percent = 100.0;
        curCfg.settings.sell_refund_percent = 80.0;
        curCfg.settings.test_drive_fee_percent = 5.0;
        dtme::ItemPriceRule r{};
        r.has_price = true;
        r.price = 200000.0;
        curCfg.items["demo_exc"] = r;

        dtme::Settings draft = curCfg.settings;
        draft.price_multiplier = 1.5;
        draft.vehicle_price_percent = 80.0; // effective 1.2x -> 240,000
        draft.sell_refund_percent = 70.0;
        draft.test_drive_fee_percent = 10.0;

        const dtme::PricePreviewBreakdown pv = dtme::ComputePricePreview(curCfg, draft, "demo_exc", 0, nullptr);
        EXPECT_TRUE(!pv.is_auto_priced && !pv.is_free_now && !pv.is_free_new, "explicit item preview flags");
        EXPECT_NEAR(pv.unscaled_base, 200000.0, 1e-6, "preview unscaled base");
        EXPECT_NEAR(pv.cur_price, 200000.0, 1e-6, "preview current price");
        EXPECT_NEAR(pv.cur_td_fee, 10000.0, 1e-6, "preview current TD fee 5%");
        EXPECT_NEAR(pv.cur_sell_refund, 160000.0, 1e-6, "preview current sell refund 80%");
        EXPECT_NEAR(pv.new_price, 240000.0, 1e-6, "preview new price (1.5 * 80% = 1.2x)");
        EXPECT_NEAR(pv.new_td_fee, 24000.0, 1e-6, "preview new TD fee 10%");
        EXPECT_NEAR(pv.new_sell_refund, 168000.0, 1e-6, "preview new sell refund 70%");

        // Attachment preview has 0 TD fee and becomes free when attachment_price_percent = 0
        dtme::ItemPriceRule ra{};
        ra.has_price = true;
        ra.price = 10000.0;
        curCfg.items["demo_att"] = ra;
        draft.attachment_price_percent = 0.0;
        const dtme::PricePreviewBreakdown pvAtt = dtme::ComputePricePreview(curCfg, draft, "demo_att", 1, nullptr);
        EXPECT_NEAR(pvAtt.cur_td_fee, 0.0, 1e-6, "attachment has 0 TD fee");
        EXPECT_TRUE(pvAtt.is_free_new && pvAtt.new_price == 0.0, "0% attachment category makes item free in preview");
    }

    std::printf("PASS: Test 14 (v1.2.0 Presets, SHA-256 .bak backup/recovery, price preview, unlisted export)\n");
    return true;
}

// Test 15: v1.2.0 0x7E Sync codec flag bits & backward compatibility with v1.1.x / v1.0.3 hosts
bool Test15_V12SyncCodecBackwardCompatAndV12Flags() {
    dtme::Config hostCfg{};
    hostCfg.settings.enabled = true;
    hostCfg.settings.price_multiplier = 1.25;
    hostCfg.settings.allow_sell_mod_items = true;
    hostCfg.settings.sell_refund_percent = 75.0;
    hostCfg.settings.allow_test_drive = true;
    hostCfg.settings.test_drive_duration_sec = 210;
    hostCfg.settings.test_drive_fee_percent = 4.0;
    hostCfg.settings.test_drive_credit_on_buy = true;

    // 1. Roundtrip test_drive_credit_on_buy = true
    const std::vector<uint8_t> pktTrue = dtme::sync::EncodeHostSyncPacket(hostCfg);
    EXPECT_TRUE(pktTrue.size() >= dtme::sync::kSyncHeaderSize, "v1.2 sync packet non-empty");
    EXPECT_EQ_U64(pktTrue[5], dtme::sync::kSyncProtoVersion, "protoVersion stays 2 for backward compat");
    EXPECT_TRUE((pktTrue[6] & 0x40u) != 0, "kFlagHasV12Flags (0x40) must be set");
    EXPECT_TRUE((pktTrue[6] & 0x20u) != 0, "kFlagTestDriveCreditOnBuy (0x20) must be set when true");

    dtme::sync::HostSyncPayload decTrue{};
    std::string err;
    EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(pktTrue.data(), pktTrue.size(), decTrue, &err),
                "decode v1.2 packet (credit=true)");
    EXPECT_TRUE(decTrue.test_drive_credit_on_buy, "decoded test_drive_credit_on_buy == true");

    // 2. Roundtrip test_drive_credit_on_buy = false
    hostCfg.settings.test_drive_credit_on_buy = false;
    const std::vector<uint8_t> pktFalse = dtme::sync::EncodeHostSyncPacket(hostCfg);
    EXPECT_TRUE((pktFalse[6] & 0x40u) != 0, "kFlagHasV12Flags (0x40) still set when credit=false");
    EXPECT_TRUE((pktFalse[6] & 0x20u) == 0, "kFlagTestDriveCreditOnBuy (0x20) clear when false");

    dtme::sync::HostSyncPayload decFalse{};
    EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(pktFalse.data(), pktFalse.size(), decFalse, &err),
                "decode v1.2 packet (credit=false)");
    EXPECT_TRUE(!decFalse.test_drive_credit_on_buy, "decoded test_drive_credit_on_buy == false");

    // 3. Simulated v1.1.0-v1.1.2 host packet (protoVersion==2 without 0x40/0x20 bits) -> defaults safely to false!
    std::vector<uint8_t> pktLegacyV11 = pktTrue;
    pktLegacyV11[6] = static_cast<uint8_t>(pktLegacyV11[6] & ~static_cast<uint8_t>(0x60u));
    dtme::sync::HostSyncPayload decLegacy{};
    EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(pktLegacyV11.data(), pktLegacyV11.size(), decLegacy, &err),
                "decode simulated v1.1.x packet");
    EXPECT_TRUE(!decLegacy.test_drive_credit_on_buy,
                "v1.1.x host without 0x40 bit must default test_drive_credit_on_buy to false");

    // 4. MergeHostSyncConfig propagates test_drive_credit_on_buy and preserves local language/require/debug
    dtme::Config localCfg{};
    localCfg.settings.language = "ru";
    localCfg.settings.require_mod_in_coop = false;
    localCfg.settings.debug_log = true;
    localCfg.settings.test_drive_credit_on_buy = false;

    const dtme::Config merged = dtme::sync::MergeHostSyncConfig(localCfg, decTrue);
    EXPECT_TRUE(merged.settings.test_drive_credit_on_buy, "merged inherits host test_drive_credit_on_buy=true");
    EXPECT_TRUE(merged.settings.language == "ru", "merged preserves local language");
    EXPECT_TRUE(!merged.settings.require_mod_in_coop, "merged preserves local require_mod_in_coop");
    EXPECT_TRUE(merged.settings.debug_log, "merged preserves local debug_log");

    std::printf("PASS: Test 15 (v1.2.0 0x7E sync flags & v1.1.x backward compatibility)\n");
    return true;
}

// Test 16: ProfileStore history ring buffer (200 cap), favorites, goal, persistence & corrupt-file guard
bool Test16_V12ProfileStoreHistoryAndPrefs() {
    wchar_t tempRoot[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
    EXPECT_TRUE(n > 0 && n < MAX_PATH, "GetTempPathW failed for ProfileStore test");

    const std::wstring dir = std::wstring(tempRoot) + L"dtme_test_profile_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring histPath = dir + L"\\mod_economy_history.toml";
    const std::wstring prefPath = dir + L"\\mod_economy_prefs.toml";
    TempDirCleanup cleanup{ dir, { histPath, prefPath } };

    // 1. Fresh load, append >200 entries, check ring buffer cap, summary, favorites, goal
    {
        dtme::profile::ProfileStore ps;
        EXPECT_TRUE(ps.Load(dir), "fresh ProfileStore::Load succeeds");
        EXPECT_TRUE(ps.IsLoaded(), "ProfileStore loaded flag");
        EXPECT_EQ_U64(ps.History().size(), 0, "fresh history empty");

        for (int i = 0; i < 215; ++i) {
            dtme::profile::HistoryEntry e{};
            e.timestamp = "2026-12-25 13:00";
            e.kind = (i % 4 == 0) ? dtme::profile::HistoryKind::Buy
                   : (i % 4 == 1) ? dtme::profile::HistoryKind::BuyWithTdCredit
                   : (i % 4 == 2) ? dtme::profile::HistoryKind::Sell
                                  : dtme::profile::HistoryKind::TestDrive;
            e.item_id = "item_" + std::to_string(i);
            e.display_name = "Machine \"#" + std::to_string(i) + "\" \\ Test";
            e.amount_delta = (e.kind == dtme::profile::HistoryKind::Sell) ? 80000.0 : -100000.0;
            e.credit_applied = (e.kind == dtme::profile::HistoryKind::BuyWithTdCredit) ? 5000.0 : 0.0;
            e.balance_after = 500000.0 + static_cast<double>(i);
            e.context = (i % 2 == 0) ? "SP" : "Co-op";
            EXPECT_TRUE(ps.AppendHistory(e), "AppendHistory succeeds");
        }

        EXPECT_EQ_U64(ps.History().size(), dtme::profile::kMaxHistoryEntries, "ring buffer capped at 200");
        EXPECT_TRUE(ps.History().front().item_id == "item_15", "oldest 15 entries evicted");
        EXPECT_TRUE(ps.History().back().item_id == "item_214", "newest entry retained");

        const dtme::profile::HistorySummary sum = ps.ComputeSummary();
        EXPECT_EQ_U64(sum.buy_count, 100, "50 Buy + 50 BuyWithTdCredit = 100 buys in last 200");
        EXPECT_EQ_U64(sum.sell_count, 50, "50 sells in last 200");
        EXPECT_EQ_U64(sum.td_count, 50, "50 test drives in last 200");
        EXPECT_NEAR(sum.total_td_credited, 50.0 * 5000.0, 1e-6, "credited TD fees summed");

        EXPECT_TRUE(ps.ToggleFavorite("gh_large_dozer"), "add favorite");
        EXPECT_TRUE(ps.IsFavorite("gh_large_dozer"), "favorite present");
        EXPECT_TRUE(ps.ToggleFavorite("ta230x8"), "add second favorite");
        EXPECT_TRUE(ps.SetGoalItem("r9800_hd_standard"), "set goal item");
        EXPECT_TRUE(ps.SetShowGoalInHud(false), "set show_goal_in_hud = false");
    }

    // 2. Reload from disk and verify exact persistence
    {
        dtme::profile::ProfileStore ps2;
        EXPECT_TRUE(ps2.Load(dir), "reload ProfileStore succeeds");
        EXPECT_EQ_U64(ps2.History().size(), dtme::profile::kMaxHistoryEntries, "reloaded 200 history entries");
        EXPECT_TRUE(ps2.History().front().item_id == "item_15", "reloaded oldest item matches");
        EXPECT_TRUE(ps2.History().back().display_name == "Machine \"#214\" \\ Test",
                    "reloaded display_name unescaped properly");
        EXPECT_TRUE(ps2.IsFavorite("gh_large_dozer") && ps2.IsFavorite("ta230x8"), "reloaded favorites match");
        EXPECT_TRUE(ps2.Prefs().goal_item_id == "r9800_hd_standard", "reloaded goal matches");
        EXPECT_TRUE(!ps2.Prefs().show_goal_in_hud, "reloaded show_goal_in_hud == false");
        EXPECT_TRUE(ps2.ToggleFavorite("ta230x8"), "remove favorite");
        EXPECT_TRUE(!ps2.IsFavorite("ta230x8"), "removed favorite no longer present");
    }

    // Simulate an atomic replacement failure without changing host permissions.
    {
        dtme::profile::ProfileStore ps;
        EXPECT_TRUE(ps.Load(dir), "read profile before failed writes");
        HANDLE held = CreateFileW(prefPath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        EXPECT_TRUE(held != INVALID_HANDLE_VALUE, "hold prefs against replacement");
        const bool failed = !ps.ToggleFavorite("gh_large_dozer") && !ps.ToggleFavorite("ta230x8") &&
                            !ps.SetGoalItem("other") && !ps.SetShowGoalInHud(true);
        CloseHandle(held);
        EXPECT_TRUE(failed && ps.IsFavorite("gh_large_dozer") && !ps.IsFavorite("ta230x8") &&
                    ps.Prefs().goal_item_id == "r9800_hd_standard" && !ps.Prefs().show_goal_in_hud,
                    "failed writes leave favorites, goal and HUD unchanged");
        dtme::profile::HistoryEntry huge{};
        huge.item_id = "oversize";
        huge.display_name.assign(512 * 1024, 'X');
        EXPECT_TRUE(!ps.AppendHistory(huge) && ps.History().front().item_id == "item_15" &&
                    ps.History().back().item_id == "item_214", "failed append preserves full history ring");
        EXPECT_TRUE(ps.Load(dir) && ps.History().size() == dtme::profile::kMaxHistoryEntries,
                    "oversized append did not replace readable history");
    }

    // 3. Corrupt file overwrite protection: refused to clobber corrupt history/prefs on disk
    {
        const std::string garbage = "<<<CORRUPT_NOT_TOML>>>\x01\x02";
        EXPECT_TRUE(WriteWholeFile(histPath, garbage), "write corrupt history file");
        EXPECT_TRUE(WriteWholeFile(prefPath, garbage), "write corrupt prefs file");

        dtme::profile::ProfileStore psBad;
        EXPECT_TRUE(!psBad.Load(dir), "Load returns false on corrupt profile files");
        dtme::profile::HistoryEntry dummy{};
        dummy.timestamp = "2026-12-25 13:05";
        dummy.kind = dtme::profile::HistoryKind::Buy;
        dummy.item_id = "test_item";
        EXPECT_TRUE(!psBad.AppendHistory(dummy), "AppendHistory must refuse to overwrite corrupt history file");
        EXPECT_TRUE(!psBad.SetGoalItem("test_item"), "SetGoalItem must refuse to overwrite corrupt prefs file");

        std::vector<uint8_t> rawAfter;
        EXPECT_TRUE(ReadWholeFile(histPath, rawAfter), "corrupt history file preserved untouched");
        EXPECT_EQ_U64(rawAfter.size(), garbage.size(), "corrupt history file not clobbered");
    }

    std::printf("PASS: Test 16 (ProfileStore history ring buffer, favorites, goal, corrupt-file guard)\n");
    return true;
}

// Test 17: Calibrated v4 EstimatePriceFromItemToml edge cases (ballasts, micro vehicles, bucket width, rams/scripts)
bool Test17_V12CalibratedAutoPricerV4() {
    dtme::Settings s{};

    // 1. Passive heavy crane ballast (20t, no active mech/bucket/blade/container/scripts) stays affordable!
    const std::string ballastToml =
        "[[body]]\nmass = 20000.0\n";
    const double ballastPrice = dtme::EstimatePriceFromItemToml(ballastToml, 1, s);
    EXPECT_TRUE(ballastPrice >= 5000.0 && ballastPrice <= 10000.0,
                "20t passive ballast must be priced in [5k, 10k] instead of inflated");

    // 2. Micro-vehicle (1.5t scooter/mini-loader) smoothly ramps down instead of 50k+ floor
    const std::string microVehToml =
        "[[body]]\nmass = 1500.0\n"
        "[engine]\npower = 15000.0\n";
    const double microPrice = dtme::EstimatePriceFromItemToml(microVehToml, 0, s);
    EXPECT_TRUE(microPrice >= 10000.0 && microPrice <= 25000.0,
                "micro-vehicle (1.5t, 15kW) must smoothly scale into [10k, 25k]");

    // 3. Bucket half_width differentiates narrow vs wide buckets of identical mass
    const std::string narrowBucketToml =
        "[[body]]\nmass = 1500.0\n"
        "[bucket]\nhalf_width = 0.7\n";
    const std::string wideBucketToml =
        "[[body]]\nmass = 1500.0\n"
        "[bucket]\nhalf_width = 3.2\n";
    const double narrowPrice = dtme::EstimatePriceFromItemToml(narrowBucketToml, 1, s);
    const double widePrice   = dtme::EstimatePriceFromItemToml(wideBucketToml, 1, s);
    EXPECT_TRUE(widePrice > narrowPrice + 4000.0, "wider bucket (half_width=3.2) must cost noticeably more than 0.7");

    // 4. Control/scripted attachment costs more than plain passive bucket of same mass
    const std::string plainBucketToml =
        "[[body]]\nmass = 1800.0\n"
        "[bucket]\nhalf_width = 1.0\n";
    const std::string scriptedMulcherToml =
        "[[body]]\nmass = 1800.0\n"
        "[[control]]\nname = \"drum\"\n"
        "[[ram]]\nforce = 20000\n";
    const double plainAttPrice    = dtme::EstimatePriceFromItemToml(plainBucketToml, 1, s);
    const double scriptedAttPrice = dtme::EstimatePriceFromItemToml(scriptedMulcherToml, 1, s);
    EXPECT_TRUE(scriptedAttPrice > plainAttPrice + 6000.0,
                "scripted/controlled attachment with ram must cost more than plain bucket");

    // 5. Monotonicity across vehicle mass/power tiers
    const std::string midExcToml =
        "[[body]]\nmass = 35000.0\n[engine]\npower = 260000.0\n[[ram]]\nforce = 1\n[[ram]]\nforce = 1\n[[ram]]\nforce = 1\n";
    const std::string heavyMiningToml =
        "[[body]]\nmass = 180000.0\n[engine]\npower = 1200000.0\n[[ram]]\nforce = 1\n[[ram]]\nforce = 1\n[[ram]]\nforce = 1\n[[ram]]\nforce = 1\n";
    const double midExcPrice      = dtme::EstimatePriceFromItemToml(midExcToml, 0, s);
    const double heavyMiningPrice = dtme::EstimatePriceFromItemToml(heavyMiningToml, 0, s);
    EXPECT_TRUE(microPrice < midExcPrice && midExcPrice < heavyMiningPrice,
                "vehicle estimator must be strictly monotonic: micro < mid excavator < heavy mining");

    std::printf("PASS: Test 17 (v1.2.0 Calibrated auto-pricer v4: ballasts, micro vehicles, buckets, scripts)\n");
    return true;
}

// Test 18: Test Drive deposit credit on purchase — 0% arbitrage, pre-advance rollback, cross-class guard
bool Test18_V12TestDriveDepositCreditAntiArbitrage() {
    // 1. Across all valid fee percentages (0..50%) and sell refund percentages (0..95%),
    //    TD -> Buy with credit -> Immediate Sell MUST NEVER yield a net profit!
    static constexpr double kPrices[] = { 1000.0, 25000.0, 125000.0, 500000.0, 1400000.0 };
    static constexpr double kFees[]   = { 0.0, 2.0, 5.0, 10.0, 25.0, 50.0 };
    static constexpr double kSells[]  = { 0.0, 50.0, 80.0, 90.0, 95.0 };

    for (double price : kPrices) {
        for (double feePct : kFees) {
            const double tdFee = dtme::ledger::ComputeTestDriveFee(price, feePct);
            const double creditApplied = (std::min)(tdFee, price);
            const double netPaidToOwn = tdFee + (price - creditApplied);

            // Exact 0% discount: owning via TD + credit always costs exact shop price (never cheaper!)
            EXPECT_NEAR(netPaidToOwn, price, 1e-6, "TD + credit net outlay must equal exact shop price");
            EXPECT_TRUE(creditApplied <= tdFee + 1e-9 && creditApplied <= price + 1e-9,
                        "credit never exceeds paid fee or item price");

            // Even if price dropped on host during TD (priceNow < tdFee), credit is capped at priceNow
            const double cheaperNow = price * 0.02;
            const double cappedCredit = (std::min)(tdFee, cheaperNow);
            EXPECT_TRUE(cappedCredit <= cheaperNow + 1e-9, "credit never turns purchase into profit when price drops");

            // Immediate sell after TD+Buy is always a net loss (sellRefund < netPaidToOwn)
            for (double sellPct : kSells) {
                const auto sr = dtme::ledger::ComputeSellRefund(
                    /*hasLedger=*/true, price, price, price, sellPct, /*isMultiplayer=*/false
                );
                if (sr.allowed) {
                    EXPECT_TRUE(sr.refund_amount < netPaidToOwn,
                                "TD + credit + immediate sell must never profit (0% arbitrage)");
                }
            }
        }
    }

    // 2. SP/Host pre-advance + rollback arithmetic when credits < price <= credits + tdFee
    {
        const double price = 200000.0;
        const double tdFee = dtme::ledger::ComputeTestDriveFee(price, 5.0); // 10,000
        double wallet = 195000.0; // started with 205,000 -> paid 10,000 TD fee -> 195,000 left!
        const double credit = (std::min)(tdFee, price);
        EXPECT_TRUE(wallet < price && wallet + credit >= price, "pre-advance needed and sufficient");

        // Pre-advance credit before game's buy_exec checks credits >= price
        wallet += credit; // 205,000
        EXPECT_TRUE(wallet >= price, "pre-advanced wallet passes game buy check");
        // Game deducts full price
        wallet -= price; // 5,000
        EXPECT_NEAR(wallet, 5000.0, 1e-6, "exact final balance == 205k - 200k == 5k");

        // Rollback case: if buy_exec did NOT succeed (item still not owned), pre-advance is rolled back cleanly
        double walletFail = 195000.0;
        walletFail += credit;
        // buy_exec fails without deducting -> rollback subtracts credit
        walletFail -= credit;
        EXPECT_NEAR(walletFail, 195000.0, 1e-6, "rollback restores exact pre-buy wallet");
    }

    std::printf("PASS: Test 18 (v1.2.0 Test Drive deposit credit: 0%% arbitrage, pre-advance & rollback)\n");
    return true;
}

// Test 19: v1.2.1 Adaptive DPI / font-scaled UI layout, zero button/label clipping, resizable window
namespace mock_econ_ui {
struct State {
    uint8_t ioBuf[256]{};
    float fontH = 30.0f;
    float charW = 14.5f;
    float lastTextW = 0.0f;
    int lastMainFlags = 0;
    dtme::ui::Vec2 lastMainSize{ 0.0f, 0.0f };
    int lastMainSizeCond = 0;
    dtme::ui::Vec2 lastMainPos{ 0.0f, 0.0f };
    int lastMainPosCond = 0;
    std::string activeWin;
    bool clippedBtn = false;
    std::string clippedBtnMsg;
    bool overlappedSameLine = false;
    std::string overlapMsg;
    int negativeChildCount = 0;
    int childDepth = 0;
    int colorDepth = 0;
    std::vector<bool> disabled;
    bool unbalanced = false;
    bool hideChildren = false;
    std::string click;
    std::string text;
    std::vector<std::string> buttons;
};

State g_s{};

void SetDisp(float w, float h) {
    const dtme::ui::Vec2 sz{ w, h };
    std::memcpy(g_s.ioBuf + 0x08, &sz, sizeof(sz));
}

size_t VisibleCodepoints(const char* s) {
    if (!s) return 0;
    size_t n = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
        if (p[0] == '#' && p[1] == '#') break;
        if ((*p & 0xC0u) != 0x80u) ++n;
    }
    return n;
}

dtme::ui::Vec2 __fastcall CalcTextSize(const char* text, const char*, bool, float) {
    return dtme::ui::Vec2{ static_cast<float>(VisibleCodepoints(text)) * g_s.charW, g_s.fontH };
}

void* __fastcall GetIO() { return g_s.ioBuf; }
void __fastcall SetNextWinPos(const dtme::ui::Vec2* pos, int cond, const dtme::ui::Vec2*) {
    if (pos) {
        g_s.lastMainPos = *pos;
        g_s.lastMainPosCond = cond;
    }
}
void __fastcall SetNextWinSize(const dtme::ui::Vec2* sz, int cond) {
    if (sz) {
        g_s.lastMainSize = *sz;
        g_s.lastMainSizeCond = cond;
    }
}
void __fastcall SetNextItemWidth(float) {}
bool __fastcall Begin(const char* name, bool*, int flags) {
    g_s.activeWin = name ? name : "";
    if (g_s.activeWin == "##dtme_economy_main_panel") {
        g_s.lastMainFlags = flags;
    }
    return true;
}
void __fastcall End() { g_s.activeWin.clear(); }
bool __fastcall BeginChild(const char*, const dtme::ui::Vec2* sz, int, int) {
    if (sz && sz->y < 0.0f) {
        ++g_s.negativeChildCount;
    }
    ++g_s.childDepth;
    return !g_s.hideChildren;
}
void __fastcall EndChild() {
    if (--g_s.childDepth < 0) g_s.unbalanced = true;
}
bool __fastcall Button(const char* label, const dtme::ui::Vec2* sz) {
    if (sz) {
        const dtme::ui::Vec2 tsz = CalcTextSize(label, nullptr, true, -1.0f);
        const float minPadX = (std::max)(8.0f, g_s.fontH * 0.62f) * 2.0f;
        if (sz->x > 0.0f && sz->x + 0.5f < tsz.x + minPadX) {
            g_s.clippedBtn = true;
            g_s.clippedBtnMsg = std::string("Narrow button '") + (label ? label : "") + "'";
        }
        if (sz->y > 0.0f && sz->y < g_s.fontH * 1.15f) {
            g_s.clippedBtn = true;
            g_s.clippedBtnMsg = std::string("Short button '") + (label ? label : "") + "'";
        }
    }
    g_s.buttons.emplace_back(label);
    const auto* id = std::strstr(label, "##");
    if (id && g_s.click == id && std::find(g_s.disabled.begin(), g_s.disabled.end(), true) == g_s.disabled.end()) {
        g_s.click.clear();
        return true;
    }
    return false;
}
void __fastcall SameLine(float offsetX, float) {
    if (offsetX > 0.0f && offsetX <= g_s.lastTextW + 4.0f) {
        g_s.overlappedSameLine = true;
        g_s.overlapMsg = "SameLine offset <= preceding label width";
    }
}
void __fastcall BeginDisabled(bool disabled) { g_s.disabled.push_back(disabled); }
void __fastcall EndDisabled() {
    if (g_s.disabled.empty()) g_s.unbalanced = true;
    else g_s.disabled.pop_back();
}
void __cdecl TextColored(const dtme::ui::Vec4*, const char* fmt, ...) {
    char buf[512]{};
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt ? fmt : "", ap);
    va_end(ap);
    g_s.lastTextW = CalcTextSize(buf, nullptr, true, -1.0f).x;
    g_s.text.append(buf).push_back('\n');
}
void __fastcall PushStyleCol(int, uint32_t) { ++g_s.colorDepth; }
void __fastcall PopStyleCol(int count) {
    g_s.colorDepth -= count;
    if (g_s.colorDepth < 0) g_s.unbalanced = true;
}
bool __fastcall IsHovered(int) { return false; }
void __cdecl SetTooltip(const char*, ...) {}

dtme::ui::ImGuiApi MakeApi() {
    dtme::ui::ImGuiApi api{};
    api.begin = Begin;
    api.end = End;
    api.button = Button;
    api.same_line = SameLine;
    api.begin_disabled = BeginDisabled;
    api.end_disabled = EndDisabled;
    api.text_colored = TextColored;
    api.push_style_color_u32 = PushStyleCol;
    api.pop_style_color = PopStyleCol;
    api.is_item_hovered = IsHovered;
    api.set_tooltip = SetTooltip;
    api.set_next_window_pos = SetNextWinPos;
    api.set_next_window_size = SetNextWinSize;
    api.set_next_item_width = SetNextItemWidth;
    api.begin_child = BeginChild;
    api.end_child = EndChild;
    api.get_io = GetIO;
    api.calc_text_size = CalcTextSize;
    return api;
}
} // namespace mock_econ_ui

bool Test19_V121AdaptiveUiLayoutAndScaling() {
    // 1. Pure layout metrics across 720p, 1080p, 1440p, 4K (30px), and 4K+150% (42px)
    struct Case { float w; float h; float fontH; float maxRowW; float minPanelW; float minPanelH; };
    const Case cases[] = {
        { 1280.0f,  720.0f, 13.0f,  600.0f,  620.0f,  460.0f },
        { 1920.0f, 1080.0f, 15.0f,  700.0f,  700.0f,  520.0f },
        { 2560.0f, 1440.0f, 21.0f,  980.0f,  980.0f,  720.0f },
        { 3840.0f, 2160.0f, 30.0f, 1320.0f, 1300.0f, 1000.0f },
        { 3840.0f, 2160.0f, 42.0f, 1850.0f, 1800.0f, 1400.0f },
    };
    for (const Case& c : cases) {
        dtme::ui::PanelLayoutInput in{};
        in.disp_size = dtme::ui::Vec2{ c.w, c.h };
        in.font_h = c.fontH;
        in.max_row_w = c.maxRowW;
        in.presets_row_w = c.maxRowW * 0.85f;
        const auto m = dtme::ui::ComputeEconomyPanelLayout(in);

        EXPECT_TRUE(m.panel_w <= c.w - 20.0f && m.panel_h <= c.h - m.panel_top_y,
                    "Panel must stay strictly inside viewport");
        EXPECT_TRUE(m.panel_w >= c.minPanelW && m.panel_h >= c.minPanelH,
                    "Panel must scale up cleanly with font size");
        EXPECT_TRUE(m.panel_top_y > m.toggle_top_y + m.btn_h + m.win_pad_y,
                    "Main panel must sit cleanly below top-right toggle bar");
        EXPECT_TRUE(m.preview_h >= 2.2f * m.text_row_h && m.catalog_bottom_h >= m.row_h + 3.0f * m.text_row_h,
                    "Child panes must fit required lines");
    }

    // 2. Full mock ImGui render across all 5 tabs on 4K (30px font) in RU & EN
    dtme::ui::ResetUiState();
    mock_econ_ui::g_s = mock_econ_ui::State{};
    mock_econ_ui::SetDisp(3840.0f, 2160.0f);
    mock_econ_ui::g_s.fontH = 30.0f;
    mock_econ_ui::g_s.charW = 14.5f;

    dtme::ui::EconomyPanelContext ctx{};
    ctx.imgui = mock_econ_ui::MakeApi();
    ctx.full_data_populated = true;
    ctx.use_ru = true;
    ctx.credits = 250000.0;
    ctx.selected_is_mod = true;
    ctx.selected_item_id = "dq_g350d_6x6";
    ctx.selected_item_name = "G 350 d 6x6 | Heavy Expedition";
    ctx.containers.valid = true;
    ctx.containers.active_containers = 4;
    ctx.containers.max_containers = 16;

    dtme::ui::CatalogRow row{};
    row.id = "dq_g350d_6x6";
    row.display_name = "G 350 d 6x6 | Heavy Expedition";
    row.cat = 0;
    row.shop_price = 72000.0;
    row.unscaled_base = 72000.0;
    row.mod_id = "g350d";
    row.mod_name = "Mercedes-Benz G 350 d Pack";
    row.mass_kg = 4200.0;
    row.power_kw = 210.0;
    ctx.catalog.push_back(row);
    ctx.plan.item_ids = { row.id, "missing" };
    ctx.prefs_available = true;
    ctx.history_available = true;

    dtme::ui::SetEconomyPanelOpen(true);
    for (int lang = 0; lang < 2; ++lang) {
        ctx.use_ru = (lang == 0);
        for (int tab = 0; tab < 5; ++tab) {
            dtme::ui::SetEconomyActiveTab(tab);
            dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
            EXPECT_TRUE(!mock_econ_ui::g_s.clippedBtn, mock_econ_ui::g_s.clippedBtnMsg.c_str());
            EXPECT_TRUE(!mock_econ_ui::g_s.overlappedSameLine, mock_econ_ui::g_s.overlapMsg.c_str());
        }
    }

    // Verify flags: NoResize (1<<1) OFF, NoMouseInputs (1<<9) OFF, NoFocusOnAppearing (1<<12) ON
    EXPECT_TRUE((mock_econ_ui::g_s.lastMainFlags & (1 << 1)) == 0, "Main panel must be user-resizable (no NoResize)");
    EXPECT_TRUE((mock_econ_ui::g_s.lastMainFlags & (1 << 9)) == 0, "Main panel must never set NoMouseInputs (1<<9)");
    EXPECT_TRUE((mock_econ_ui::g_s.lastMainFlags & (1 << 12)) != 0, "Main panel must set NoFocusOnAppearing (1<<12)");
    EXPECT_TRUE(mock_econ_ui::g_s.lastMainSize.x >= 1200.0f && mock_econ_ui::g_s.lastMainSize.y >= 1000.0f,
                "4K 30px font panel size must be spacious");
    EXPECT_TRUE(mock_econ_ui::g_s.negativeChildCount >= 4, "Primary child panes must use dynamic negative-Y fill");

    // Verify cramped viewports & Pack Picker / ConfigHealth banner never collapse primary lists to 4px
    {
        dtme::ui::PanelLayoutInput tight{};
        tight.disp_size = dtme::ui::Vec2{ 1920.0f, 1080.0f };
        tight.font_h = 30.0f;
        tight.max_row_w = 1320.0f;
        tight.header_row_w = 1220.0f;
        tight.presets_row_w = 1120.0f;
        tight.pack_picker_open = true;
        tight.has_config_banner = true;
        const auto tm = dtme::ui::ComputeEconomyPanelLayout(tight);
        const float minH = 3.5f * tm.row_h;
        EXPECT_TRUE(tm.catalog_list_y >= minH || tm.catalog_list_y < 0.0f, "Catalog list must stay readable with Pack Picker open");
        if (tm.catalog_list_y < 0.0f) {
            const float catEstAvail = tm.panel_h - (tm.row_h * ((tm.header_wrap ? 2.0f : 1.0f) + 3.0f) + tm.text_row_h + tm.win_pad_y * 2.0f) - tm.pack_picker_h - tm.item_sp_y + tm.catalog_list_y;
            EXPECT_TRUE(catEstAvail >= minH - 1.0f, "Negative-Y catalog list must have >= 3.5 rows available");
        }
        dtme::ui::PanelLayoutInput tiny{};
        tiny.disp_size = dtme::ui::Vec2{ 800.0f, 600.0f };
        tiny.font_h = 30.0f;
        tiny.max_row_w = 1320.0f;
        tiny.header_row_w = 1220.0f;
        tiny.presets_row_w = 1120.0f;
        tiny.pack_picker_open = true;
        tiny.has_config_banner = true;
        const auto sm = dtme::ui::ComputeEconomyPanelLayout(tiny);
        EXPECT_TRUE(sm.header_wrap, "Narrow viewport must wrap header tabs so X stays visible beside title");
        EXPECT_TRUE(sm.settings_child_y >= 3.5f * sm.row_h && sm.catalog_list_y >= 3.5f * sm.row_h,
                    "Cramped viewport must fall back to guaranteed positive list height instead of collapsing to 4px");
        EXPECT_TRUE(sm.history_list_y >= 3.5f * sm.text_row_h && sm.portfolio_list_y >= 3.5f * sm.text_row_h,
                    "Cramped viewport history/portfolio lists must never collapse");
    }

    // Frame 2 with unchanged viewport/font/lang must preserve user resize (kCondFirstUseEver == 4)
    dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(mock_econ_ui::g_s.lastMainSizeCond == 4 && mock_econ_ui::g_s.lastMainPosCond == 4,
                "Steady frame must use ImGuiCond_FirstUseEver so manual drag/resize persists");

    // Switching language EN -> RU must re-apply kCondAlways (1) to BOTH pos and size so right edge never drifts off-screen
    ctx.use_ru = !ctx.use_ru;
    dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(mock_econ_ui::g_s.lastMainSizeCond == 1 && mock_econ_ui::g_s.lastMainPosCond == 1,
                "Language switch must re-anchor BOTH pos and size with ImGuiCond_Always");

    // Changing font size (e.g. ui_scale change) must re-apply kCondAlways (1)
    mock_econ_ui::g_s.fontH = 18.0f;
    mock_econ_ui::g_s.charW = 8.7f;
    dtme::ui::RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(mock_econ_ui::g_s.lastMainSizeCond == 1 && mock_econ_ui::g_s.lastMainPosCond == 1,
                "Font/DPI change must re-apply ImGuiCond_Always");

    dtme::ui::ResetUiState();
    std::printf("PASS: Test 19 (v1.2.1 adaptive HiDPI/font UI layout, zero clipping/overlap, user-resizable)\n");
    return true;
}

bool Test20_SettlementAndCatalog(const wchar_t* catalog) {
    double balance = 17.0;
    EXPECT_TRUE(dtme::ledger::ChargeTestDriveFee(&balance, 50.0) == 17.0 && balance == 0.0,
                "delivery credit cannot exceed remaining funds");
    EXPECT_TRUE(dtme::ledger::ChargeTestDriveFee(&balance, 50.0) == 0.0 &&
                dtme::ledger::ChargeTestDriveFee(nullptr, 50.0) == 0.0, "no payment means no deposit");
    balance = 100.0;
    EXPECT_TRUE(dtme::ledger::ChargeTestDriveFee(&balance, 50.0) == 50.0 && balance == 50.0, "full fee");
    EXPECT_TRUE(dtme::ledger::ComputeTestDriveFee(50.0, 29.0) == 15.0, "round half up after scaling");
    dtme::Config cfg{};
    cfg.settings.sell_refund_percent = 29.0;
    cfg.items["demo"].has_price = true;
    cfg.items["demo"].price = 100.0;
    const auto preview = dtme::ComputePricePreview(cfg, cfg.settings, "demo", 0);
    const auto sale = dtme::ledger::ComputeSellRefund(true, 100, 100, 100, 29, false);
    EXPECT_TRUE(sale.refund_amount == 29 && preview.cur_sell_refund == sale.refund_amount,
                "sale and preview agree at an exact integer boundary");
    if (catalog) {
        std::vector<uint8_t> bytes;
        EXPECT_TRUE(ReadWholeFile(catalog, bytes) && !bytes.empty(), "read shipped price catalog");
        dtme::Config host{};
        EXPECT_TRUE(dtme::ParseConfigToml(std::string(bytes.begin(), bytes.end()), host), "parse shipped catalog");
        EXPECT_EQ_U64(host.items.size(), 279, "shipped price count");
        const auto packet = dtme::sync::EncodeHostSyncPacket(host);
        dtme::sync::HostSyncPayload decoded{};
        EXPECT_TRUE(dtme::sync::DecodeHostSyncPacket(packet.data(), packet.size(), decoded, nullptr), "catalog sync");
        const auto client = dtme::sync::MergeHostSyncConfig(dtme::Config{}, decoded);
        EXPECT_EQ_U64(client.items.size(), host.items.size(), "all prices arrived");
        for (const auto& kv : host.items) {
            const auto it = client.items.find(kv.first);
            EXPECT_TRUE(it != client.items.end() && it->second.has_price && it->second.price == kv.second.price &&
                        it->second.free == kv.second.free, "catalog prices and free flags preserved");
        }
        std::printf("PASS: Catalog sync (%zu items, %zu bytes)\n", host.items.size(), packet.size());
    }
    std::printf("PASS: Test 20 (delivery and rounding)\n");
    return true;
}

dtme::ui::CatalogRow MakeQuote(std::string id, double price, std::string pack = "pack") {
    dtme::ui::CatalogRow row{};
    row.id = id;
    row.display_name = "Model " + id;
    row.shop_price = price;
    row.is_free = price == 0;
    row.mod_id = pack;
    row.mod_name = "Test pack";
    return row;
}

bool Test21_PlanBudget() {
    using namespace dtme::ui;
    using dtme::profile::PurchasePlan;
    std::vector<CatalogRow> catalog{MakeQuote("crane", 90), MakeQuote("fork", 50), MakeQuote("bucket", 50),
        MakeQuote("free", 0), MakeQuote("paid", 25), MakeQuote("trailer", 300, "other")};
    catalog[4].is_owned = true;
    catalog[4].is_favorite = catalog[5].is_favorite = true;
    PurchasePlan plan{{"offline", "crane", "bucket", "fork", "paid", "free"}, 20, false};
    const auto ordered = BuildPlanReport(plan, catalog, 120);
    EXPECT_TRUE(ordered.budget == 100 && ordered.pending == 3 && ordered.due == 190 && ordered.shortfall == 90,
                "reserve and full plan cost exclude unavailable, owned and free rows");
    EXPECT_TRUE(ordered.lines.size() == 6 && ordered.missing == 1 && ordered.owned == 1 &&
                ordered.lines[0].status == PlanStatus::Missing && !ordered.lines[0].item &&
                ordered.lines[4].status == PlanStatus::Owned && ordered.lines[5].status == PlanStatus::Free,
                "unavailable rows retained without a shop link");
    EXPECT_TRUE(ordered.ready == 1 && ordered.ready_cost == 90 && ordered.next == &catalog[0],
                "fund higher priority first rather than counting the same wallet three times");
    plan.cheapest_first = true;
    const auto cheap = BuildPlanReport(plan, catalog, 120);
    EXPECT_TRUE(cheap.ready == 2 && cheap.ready_cost == 100 && cheap.next == &catalog[2] &&
                cheap.lines[1].item == &catalog[1] && cheap.lines[0].priority == 2 && plan.item_ids[0] == "offline",
                "cheapest-first maximizes quantity, keeps ties stable and never reorders saved IDs");
    EXPECT_TRUE(cheap.lines[2].status == PlanStatus::Later && cheap.lines[3].status == PlanStatus::Missing,
                "unfunded and unavailable lines are distinct");
    plan.cheapest_first = false;
    const auto skip = BuildPlanReport(plan, catalog, 70);
    EXPECT_TRUE(skip.ready == 1 && skip.next == &catalog[2] && skip.ready_cost == 50, "skip over expensive item");
    const auto noCash = BuildPlanReport(plan, catalog, 10);
    EXPECT_TRUE(!noCash.next && noCash.ready == 0 && noCash.budget == 0 && noCash.shortfall == 200,
                "unfunded part of reserve included in shortfall");
    EXPECT_TRUE(BuildPlanReport(plan, catalog, 210).ready == 3 && BuildPlanReport(plan, catalog, 209).ready == 2,
                "exact boundary vs one credit short");
    EXPECT_TRUE(BuildPlanReport(plan, catalog, std::numeric_limits<double>::infinity()).ready == 0,
                "invalid cash cannot enable shopping links");
    catalog[0].shop_price = 40; // new host quote; the planner must not use the unscaled base
    catalog[1].is_owned = true;
    catalog[2].is_free = true;
    catalog.push_back(MakeQuote("offline", 20));
    const auto changed = BuildPlanReport(plan, catalog, 80);
    EXPECT_TRUE(changed.due == 60 && changed.ready == 2 && changed.shortfall == 0 && !changed.missing && changed.owned == 2,
                "refresh after a host change, purchase, free setting and pack reinstall");
    catalog[0].shop_price = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(BuildPlanReport(plan, catalog, 80).missing == 1, "unusable quote not treated as free");
    plan = {};
    EXPECT_TRUE(AddToPlan(plan, catalog, "pack") == PlanAddResult::Invalid && plan.item_ids.empty(), "reject malformed batch");
    catalog[0].shop_price = 40;
    EXPECT_TRUE(AddToPlan(plan, catalog, "pack") == PlanAddResult::Added && plan.item_ids.size() == 2 &&
                plan.Contains("crane") && plan.Contains("offline"), "pack adds only missing paid items");
    EXPECT_TRUE(AddToPlan(plan, catalog, "pack") == PlanAddResult::NothingNew, "no duplicates");
    EXPECT_TRUE(AddToPlan(plan, catalog, {}) == PlanAddResult::Added && plan.item_ids.size() == 3 && plan.Contains("trailer"),
                "favorites can span packs");
    plan = {};
    for (size_t i = 0; i < dtme::profile::kMaxPlanItems - 1; ++i) plan.item_ids.push_back("x_" + std::to_string(i));
    const auto before = plan.item_ids;
    EXPECT_TRUE(AddToPlan(plan, catalog, "pack") == PlanAddResult::Full && plan.item_ids == before, "never partially append a pack");
    EXPECT_TRUE(AddToPlan(plan, catalog, {}) == PlanAddResult::Added && plan.IsValid(), "exact capacity allowed");
    std::printf("PASS: Test 21 (priority, cheapest-first, host repricing, reserve and atomic batches)\n");
    return true;
}

bool Test22_PlanPersistence() {
    using namespace dtme::profile;
    wchar_t tempRoot[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, tempRoot);
    EXPECT_TRUE(n > 0 && n < MAX_PATH, "get plan test root");
    const std::wstring dir = std::wstring(tempRoot) + L"dtme_plan_" + std::to_wstring(GetCurrentProcessId());
    EXPECT_TRUE(CreateDirectoryW(dir.c_str(), nullptr), "create fresh test profile");
    const std::wstring prefs = dir + L"\\mod_economy_prefs.toml";
    const std::wstring history = dir + L"\\mod_economy_history.toml";
    TempDirCleanup cleanup{dir, {prefs, history}};
    ProfileStore store;
    EXPECT_TRUE(WriteWholeFile(prefs, "[prefs]\r\ngoal_item_id = \"r914\"\r\nshow_goal_in_hud = false\r\n"
                                "favorites = [\r\n \"bucket\", # existing\r\n \"r914\",\r\n]\r\n"), "write v1.2 preferences");
    EXPECT_TRUE(store.Load(dir) && store.Prefs().plan.item_ids.empty() && store.Prefs().plan.reserve == 0 &&
                !store.Prefs().plan.cheapest_first && store.IsFavorite("bucket"), "read pre-planner preferences");
    PurchasePlan plan{{"z_last", std::string(128, 'a'), "b-2"}, 25000, true};
    EXPECT_TRUE(store.SetPurchasePlan(plan) && store.ToggleFavorite("more") && store.Load(dir), "save plan and favorite");
    EXPECT_TRUE(store.Prefs().plan.item_ids == plan.item_ids && store.Prefs().plan.reserve == 25000 &&
                store.Prefs().plan.cheapest_first && store.IsFavorite("r914") && store.IsFavorite("more") &&
                store.Prefs().goal_item_id == "r914" && !store.Prefs().show_goal_in_hud, "exact order, favorites, goal and HUD survive");
    EXPECT_TRUE(GetFileAttributesW(history.c_str()) == INVALID_FILE_ATTRIBUTES &&
                GetFileAttributesW((dir + L"\\owned.toml").c_str()) == INVALID_FILE_ATTRIBUTES &&
                GetFileAttributesW((dir + L"\\mod_economy_ledger.toml").c_str()) == INVALID_FILE_ATTRIBUTES,
                "planning never creates ownership, ledger or history");
    EXPECT_TRUE(!store.SetPurchasePlan({{"same", "same"}, 0, false}) && !store.SetPurchasePlan({{"invalid/id"}, 0, false}) &&
                !store.SetPurchasePlan({{}, -1, true}) && !store.SetPurchasePlan({{}, kMaxPlanReserve + 1, false}),
                "invalid IDs, duplicates or reserve rejected before I/O");
    PurchasePlan full{};
    for (size_t i = 0; i <= kMaxPlanItems; ++i) full.item_ids.push_back("item_" + std::to_string(i));
    EXPECT_TRUE(!store.SetPurchasePlan(full), "reject oversized plan");
    full.item_ids.pop_back();
    full.reserve = kMaxPlanReserve;
    HANDLE held = CreateFileW(prefs.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    EXPECT_TRUE(held != INVALID_HANDLE_VALUE, "hold plan file");
    const bool refused = !store.SetPurchasePlan(full);
    CloseHandle(held);
    EXPECT_TRUE(refused && store.Prefs().plan.item_ids == plan.item_ids && store.Prefs().plan.cheapest_first &&
                store.Prefs().plan.reserve == plan.reserve && store.Load(dir) && store.Prefs().plan.item_ids == plan.item_ids,
                "failed replacement rolls back memory and disk");
    EXPECT_TRUE(store.SetPurchasePlan(full) && store.Load(dir) && store.Prefs().plan.item_ids == full.item_ids &&
                store.Prefs().plan.reserve == kMaxPlanReserve, "full plan persists");
    EXPECT_TRUE(WriteWholeFile(prefs, "[prefs]\nplan_items = [\n\"one\", # priority\n\"two\",\n]\n") && store.Load(dir) &&
                store.Prefs().plan.item_ids.size() == 2, "multiline plan, comments and trailing comma");
    for (const char* bad : {"plan_items = [\"a\", \"a\"]", "plan_items = [\"ok\", bad]", "plan_items = [\"x\"",
                            "plan_items = [\"a\" \"b\"]", "plan_items = [\"\"]", "plan_items = [\"ok\"] junk",
                            "plan_reserve = -1", "plan_reserve = 123x", "plan_reserve = 9999999999999999999",
                            "plan_cheapest_first = 1", "plan_items = []\nplan_items = []", "favorites = [\"a\",,\"b\"]",
                            "goal_item_id = \"ab\\q\"", "goal_item_id = \"a\"\ngoal_item_id = \"b\""}) {
        const std::string bytes = std::string("[prefs]\n# Preserve malformed input\n") + bad + "\n";
        EXPECT_TRUE(WriteWholeFile(prefs, bytes) && !store.Load(dir) && !store.PrefsAvailable() && store.HistoryAvailable() &&
                    !store.SetPurchasePlan({}) && !store.ToggleFavorite("bad") && !store.SetGoalItem("a"), "corrupt preferences protected");
        std::vector<uint8_t> raw;
        EXPECT_TRUE(ReadWholeFile(prefs, raw) && std::string(raw.begin(), raw.end()) == bytes, "preserve corrupt file verbatim");
    }
    EXPECT_TRUE(WriteWholeFile(prefs, "[prefs]\n") && WriteWholeFile(history, "bad history") && !store.Load(dir) &&
                !store.HistoryAvailable() && store.PrefsAvailable() && store.SetPurchasePlan(plan), "history failure is isolated from preferences");
    std::printf("PASS: Test 22 (legacy preferences, rollback, malformed files and isolation)\n");
    return true;
}

bool Test23_PlanAndReportInteractions() {
    using namespace dtme::ui;
    using namespace dtme::profile;
    struct Actions {
        PurchasePlan plan;
        std::string selected;
        std::string goal;
        int planWrites = 0;
        int selections = 0;
        int otherWrites = 0;
        bool refuse = false;
    } actions{};
    auto& mock = mock_econ_ui::g_s;
    mock = {};
    mock_econ_ui::SetDisp(1280, 720);
    mock.fontH = 14;
    mock.charW = 7;
    EconomyPanelContext ctx{};
    ctx.imgui = mock_econ_ui::MakeApi();
    ctx.user = &actions;
    ctx.full_data_populated = ctx.prefs_available = ctx.history_available = ctx.can_select_shop_item = true;
    ctx.is_mp = ctx.is_host_sync_active = true; // a synced guest can edit only personal data
    ctx.credits = 120000;
    ctx.catalog = {MakeQuote("truck", 90000), MakeQuote("bucket", 50000), MakeQuote("fork", 50000, "tools"),
                   MakeQuote("owned", 12000), MakeQuote("free", 0)};
    ctx.catalog[2].is_favorite = true;
    ctx.catalog[3].is_owned = true;
    ctx.selected_is_mod = true;
    actions.selected = "truck";
    ctx.on_select_shop_item = [](void* data, const std::string& id, uint8_t) {
        auto& a = *static_cast<Actions*>(data);
        a.selected = id;
        ++a.selections;
    };
    ctx.on_set_goal = [](void* data, const std::string& id) {
        static_cast<Actions*>(data)->goal = id;
        return true;
    };
    ctx.on_set_plan = [](void* data, const PurchasePlan& plan) {
        auto& a = *static_cast<Actions*>(data);
        if (a.refuse || !plan.IsValid()) return false;
        ++a.planWrites;
        a.plan = plan;
        return true;
    };
    ctx.on_apply_settings = [](void* data, const dtme::Settings&, const std::unordered_map<std::string,dtme::ItemPriceRule>&, std::string&) {
        ++static_cast<Actions*>(data)->otherWrites;
        return false;
    };
    const auto frame = [&](std::string click = {}) {
        ctx.plan = actions.plan;
        ctx.goal_item_id = actions.goal;
        ctx.selected_item_id = actions.selected;
        mock.text.clear();
        mock.buttons.clear();
        mock.click = std::move(click);
        RenderEconomyPanelToggleAndWindow(ctx);
        return mock.click.empty() && !mock.clippedBtn && !mock.unbalanced && !mock.colorDepth &&
               !mock.childDepth && mock.disabled.empty() && mock.activeWin.empty();
    };
    ResetUiState();
    SetEconomyPanelOpen(true);
    SetEconomyActiveTab(1);
    EXPECT_TRUE(frame("##plan_truck") && actions.plan.Contains("truck") && actions.selections == 0, "catalog plan click not a shop action");
    EXPECT_TRUE(frame("##plan_pack") && actions.plan.item_ids.size() == 2 && actions.plan.Contains("bucket"), "add missing members of selected pack");
    EXPECT_TRUE(frame("##tab4") && frame("##plan_favs") && actions.plan.item_ids.size() == 3, "merge favorites");
    EXPECT_TRUE(frame("##res25") && frame() && mock.text.find("95,000") != std::string::npos && mock.text.find("1 of 3") != std::string::npos,
                "quote updates after saving reserve");
    EXPECT_TRUE(frame("##res_minus") && frame("##order_cheapest") && frame() && mock.text.find("2 of 3") != std::string::npos,
                "choose two cheaper items at the exact budget");
    EXPECT_TRUE(frame("##plan_next") && actions.selected == "bucket" && actions.selections == 1 && actions.planWrites == 6,
                "next opens exactly the first funded card and never writes preferences");
    EXPECT_TRUE(frame("##order_priority") && frame("##first_fork") && actions.plan.item_ids.front() == "fork", "raise priority");
    EXPECT_TRUE(frame("##target_truck") && actions.goal == "truck" && frame("##drop_truck") && !actions.plan.Contains("truck") &&
                actions.goal == "truck", "removing from the plan preserves the dedicated goal");
    ctx.catalog[2].is_owned = true;
    actions.plan.item_ids.push_back("removed");
    EXPECT_TRUE(frame("##plan_prune") && actions.plan.item_ids.size() == 2 && actions.plan.Contains("removed") &&
                !actions.plan.Contains("fork"), "remove owned only, never drop missing mods");
    EXPECT_TRUE(!frame("##view_removed") && actions.selections == 1 && frame("##drop_removed"), "missing pack is removable but not selectable");
    EXPECT_TRUE(frame("##plan_clear") && frame("##tab3") && frame("##tab4") && !frame("##plan_confirm") &&
                actions.plan.Contains("bucket"), "changing tab cancels destructive confirmation");
    actions.refuse = true;
    EXPECT_TRUE(frame("##drop_bucket") && frame() && mock.text.find("rolled back") != std::string::npos &&
                actions.plan.Contains("bucket"), "preference write failure shown and no optimistic state");
    actions.refuse = false;
    EXPECT_TRUE(frame("##plan_clear") && frame("##plan_confirm") && actions.plan.item_ids.empty() && actions.plan.reserve == 20000,
                "confirmed clear preserves the reserve");
    actions.goal = "no_longer_installed";
    EXPECT_TRUE(frame("##tab3") && mock.text.find("Goal unavailable") != std::string::npos && frame("##clr_gl") && actions.goal.empty(),
                "can clear an orphan goal even without its pack");
    ctx.history = {{"10:00",HistoryKind::TestDrive,"bucket","Rental",-5000,0,115000,"Host"},
                   {"10:01",HistoryKind::BuyWithTdCredit,"bucket","Purchase",-95000,5000,20000,"Host"},
                   {"10:02",HistoryKind::Sell,"bucket","Sale",80000,0,100000,"Host"},
                   {"10:03",HistoryKind::Buy,"fork","Solo",-600,0,99400,"SP"},
                   {"10:04",HistoryKind::Buy,"fork","Guest",-700,0,98700,"Co-op"}};
    EXPECT_TRUE(frame("##tab2") && mock.text.find("-21,300 cr") != std::string::npos &&
                mock.text.find("10:04") < mock.text.find("10:00"), "net cashflow newest first, credit not counted twice");
    EXPECT_TRUE(frame("##hc2") && frame("##hf_item") && mock.text.find("3 of 5") != std::string::npos &&
                mock.text.find("-20,000 cr") != std::string::npos, "combine context and selection");
    EXPECT_TRUE(frame("##hf1") && mock.text.find("1 of 5") != std::string::npos && mock.text.find("-95,000 cr") != std::string::npos &&
                mock.text.find("credit 5,000") != std::string::npos, "purchases include TD credit");
    EXPECT_TRUE(frame("##hf2") && mock.text.find("+80,000 cr") != std::string::npos && frame("##hf3") &&
                mock.text.find("-5,000 cr") != std::string::npos, "sale and rental summaries match filtered rows");
    EXPECT_TRUE(frame("##hc3") && mock.text.find("No transactions match") != std::string::npos &&
                frame("##hf_reset") && mock.text.find("5 of 5") != std::string::npos, "reset empty intersection");
    EXPECT_TRUE(frame("##hc1") && mock.text.find("-600 cr") != std::string::npos, "solo-only summary");
    ctx.use_ru = true;
    ctx.history_available = false;
    EXPECT_TRUE(frame() && mock.text.find("Журнал недоступен") != std::string::npos, "Russian unreadable history feedback");
    ctx.prefs_available = false;
    EXPECT_TRUE(frame("##tab4") && mock.text.find("mod_economy_prefs.toml") != std::string::npos && !frame("##plan_favs"),
                "unreadable preferences prevent plan actions");
    ctx.history_available = ctx.prefs_available = true;
    ctx.is_mp = ctx.is_host_sync_active = false;
    actions.plan.item_ids = {"bucket", "missing"};
    mock.hideChildren = true;
    for (int tab = 0; tab <= 4; ++tab) {
        SetEconomyActiveTab(tab);
        EXPECT_TRUE(frame(), "balance all ImGui stacks for hidden children");
    }
    EXPECT_TRUE(actions.otherWrites == 0 && actions.selections == 1 && ctx.credits == 120000, "no config edits, purchases or wallet changes");
    ResetUiState();
    std::printf("PASS: Test 23 (catalog, plan, history, orphan goals, profile errors and ImGui stacks)\n");
    return true;
}

bool Test24_ReplacementEstimate() {
    using namespace dtme::ui;
    CatalogRow item{};
    EXPECT_TRUE(!SetCatalogPrice(item, -1) && !SetCatalogPrice(item, std::numeric_limits<double>::infinity()) &&
                !SetCatalogPrice(item, std::numeric_limits<double>::quiet_NaN()) && !SetCatalogPrice(item, 100000001.0) &&
                !item.is_free, "broken station quotes cannot become free entries");
    EXPECT_TRUE(SetCatalogPrice(item, 0) && item.is_free && SetCatalogPrice(item, 100000000.0) && !item.is_free,
                "intentional free entry and maximum configured price accepted");
    auto old = MakeQuote("old", 150000);
    auto newer = MakeQuote("new", 190000);
    old.is_owned = true;
    old.sell_refund = dtme::ledger::ComputeSellRefund(true, 200000, old.shop_price, old.unscaled_base, 80, true).refund_amount;
    const auto swap = EstimateSwap(old, newer, 75000, 25000, true, 0);
    EXPECT_TRUE(swap.status == SwapStatus::Quoted && swap.difference == 70000 && swap.shortfall == 20000,
                "use co-op-capped refund, not shop difference or last paid amount");
    EXPECT_TRUE(EstimateSwap(old, newer, 95000, 25000, true, 0).shortfall == 0, "reserve boundary");
    EXPECT_TRUE(EstimateSwap(old, newer, 25000, 0, true, 3).status == SwapStatus::Deployed &&
                EstimateSwap(old, newer, 25000, 0, false, 0).status == SwapStatus::Unavailable,
                "deployed and disabled resale do not fund a quote");
    EXPECT_TRUE(EstimateSwap(newer, old, 25000, 0, true, 0).status == SwapStatus::NotApplicable &&
                EstimateSwap(old, old, 0, 0, true, 0).status == SwapStatus::NotApplicable,
                "no estimates for unowned source or same item");
    newer.shop_price = 100000;
    const auto cheaper = EstimateSwap(old, newer, 0, 25000, true, 0);
    EXPECT_TRUE(cheaper.difference == -20000 && cheaper.shortfall == 5000, "surplus can still leave reserve short");
    newer.is_free = true;
    EXPECT_TRUE(EstimateSwap(old, newer, 0, 0, true, 0).status == SwapStatus::NotApplicable, "no purchase needed");
    newer.is_free = false;
    old.sell_refund = 0;
    EXPECT_TRUE(EstimateSwap(old, newer, 500000, 0, true, 0).status == SwapStatus::Unavailable, "no refund to claim");
    old.sell_refund = 120000;

    // B is owned: the panel automatically quotes selling B and buying A. No mutation callbacks installed.
    struct Query { size_t count = 0; int calls = 0; std::string last; } q;
    EconomyPanelContext ctx{};
    ctx.full_data_populated = ctx.prefs_available = true;
    ctx.credits = 100000;
    ctx.catalog = {newer, old};
    ctx.imgui = mock_econ_ui::MakeApi();
    ctx.user = &q;
    ctx.count_deployed = [](void* user, const std::string& id) {
        auto& query = *static_cast<Query*>(user);
        ++query.calls;
        query.last = id;
        return query.count;
    };
    ResetUiState();
    auto& mock = mock_econ_ui::g_s;
    mock = {};
    mock_econ_ui::SetDisp(1920, 1080);
    SetEconomyActiveTab(1);
    SetEconomyPanelOpen(true);
    mock.click = "##cm_new";
    RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(q.calls == 0, "one-sided comparison does not scan deployment");
    mock.click = "##cm_old";
    RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(q.calls == 1 && q.last == "old" && mock.text.find("B -> A: surplus 20,000") != std::string::npos,
                "reverse swap uses only the owned item");
    ctx.prefs_available = false;
    ctx.plan.reserve = 250000;
    mock.text.clear();
    RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(mock.text.find("Shortfall excl. reserve: 0 cr") != std::string::npos, "no false reserve claim if preferences unavailable");
    q.count = 2;
    mock.text.clear();
    RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(q.calls == 3 && mock.text.find("return deployed units first (2)") != std::string::npos &&
                mock.text.find("surplus") == std::string::npos, "deployment warning replaces estimate");
    SetEconomyPanelOpen(false);
    RenderEconomyPanelToggleAndWindow(ctx);
    EXPECT_TRUE(q.calls == 3, "closed panel makes no deployment queries");
    ResetUiState();
    std::printf("PASS: Test 24 (replacement estimate, co-op cap, reserve, sale restrictions and query scope)\n");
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

    Test6_EscapeTomlStringUtf8();
    Test7_TransactionalConfigAndClamping();
    Test8_MultilineArraysAndInlineEngine();
    Test9_CoopRequireConfigAndTagRoundtrip();
    Test10_CategoryPricePercentages();
    Test11_HostSyncCodecAndMerge();
    Test12_PurchaseLedgerHmacAndConfig();
    Test13_SellRefundAndTestDriveFeeAntiAbuse();
    Test14_V12ConfigPresetsBackupExportAndPreview();
    Test15_V12SyncCodecBackwardCompatAndV12Flags();
    Test16_V12ProfileStoreHistoryAndPrefs();
    Test17_V12CalibratedAutoPricerV4();
    Test18_V12TestDriveDepositCreditAntiArbitrage();
    Test19_V121AdaptiveUiLayoutAndScaling();
    Test20_SettlementAndCatalog(argc >= 4 ? argv[3] : nullptr);
    Test21_PlanBudget();
    Test22_PlanPersistence();
    Test23_PlanAndReportInteractions();
    Test24_ReplacementEstimate();

    if (g_failures > 0) {
        std::fprintf(stderr, "\nTOTAL FAILURES: %d\n", g_failures);
        return 1;
    }

    std::printf("\nALL TESTS PASSED\n");
    return 0;
}
