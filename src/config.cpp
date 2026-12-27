#include "config.h"
#include "ledger.h"
#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace dtme {
namespace {

constexpr uint64_t kMaxConfigBytes = 2ull * 1024ull * 1024ull;
constexpr uint64_t kMaxModFileBytes = 2ull * 1024ull * 1024ull;
constexpr uint64_t kMaxSettingsBytes = 512ull * 1024ull;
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
constexpr int kDefaultTestDriveDurationSec = 60;
constexpr int kMinTestDriveDurationSec = 30;
constexpr int kMaxTestDriveDurationSec = 600;
constexpr double kDefaultTestDriveFeePercent = 5.0;
constexpr double kMinTestDriveFeePercent = 0.0;
constexpr double kMaxTestDriveFeePercent = 50.0;

double SanitizeCategoryPercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return 100.0;
    }
    return std::clamp(v, kMinCategoryPercent, kMaxCategoryPercent);
}

double SanitizeSellRefundPercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return kDefaultSellRefundPercent;
    }
    return std::clamp(v, kMinSellRefundPercent, kMaxSellRefundPercent);
}

int SanitizeTestDriveDurationDouble(double v) {
    if (!std::isfinite(v) || v <= 0.0) {
        return kDefaultTestDriveDurationSec;
    }
    const double rounded = std::round(v);
    if (!std::isfinite(rounded) || rounded <= 0.0) {
        return kDefaultTestDriveDurationSec;
    }
    if (rounded < static_cast<double>(kMinTestDriveDurationSec)) {
        return kMinTestDriveDurationSec;
    }
    if (rounded > static_cast<double>(kMaxTestDriveDurationSec)) {
        return kMaxTestDriveDurationSec;
    }
    return static_cast<int>(rounded);
}

int SanitizeTestDriveDurationInt(int v) {
    if (v <= 0) {
        return kDefaultTestDriveDurationSec;
    }
    return std::clamp(v, kMinTestDriveDurationSec, kMaxTestDriveDurationSec);
}

double SanitizeTestDriveFeePercent(double v) {
    if (!std::isfinite(v) || v < 0.0) {
        return kDefaultTestDriveFeePercent;
    }
    return std::clamp(v, kMinTestDriveFeePercent, kMaxTestDriveFeePercent);
}

double ScaleRoundedShopPrice(double raw) {
    if (!std::isfinite(raw)) {
        return kMaxShopPrice;
    }
    double scaled = 0.0;
    if (raw < 250.0) {
        scaled = std::round(raw / 50.0) * 50.0;
        if (scaled < 1.0) {
            scaled = 1.0;
        }
    } else {
        scaled = RoundBalancedPrice(raw);
    }
    if (!std::isfinite(scaled)) {
        return kMaxShopPrice;
    }
    return std::clamp(scaled, 1.0, kMaxShopPrice);
}

std::string Trim(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && (sv[start] == ' ' || sv[start] == '\t' || sv[start] == '\r' || sv[start] == '\n')) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && (sv[end - 1] == ' ' || sv[end - 1] == '\t' || sv[end - 1] == '\r' || sv[end - 1] == '\n')) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void StripUtf8Bom(std::string_view& sv) {
    if (sv.size() >= 3 &&
        static_cast<unsigned char>(sv[0]) == 0xEF &&
        static_cast<unsigned char>(sv[1]) == 0xBB &&
        static_cast<unsigned char>(sv[2]) == 0xBF) {
        sv.remove_prefix(3);
    }
}

std::string StripInlineComment(std::string_view line) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;

    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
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
                return std::string(line.substr(0, i));
            }
        }
    }
    return std::string(line);
}

void AppendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool ParseHexDigits(std::string_view sv, size_t pos, size_t count, uint32_t& out) {
    if (pos + count > sv.size()) {
        return false;
    }
    uint32_t val = 0;
    for (size_t i = 0; i < count; ++i) {
        char c = sv[pos + i];
        val <<= 4;
        if (c >= '0' && c <= '9') {
            val |= static_cast<uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            val |= static_cast<uint32_t>(10 + c - 'a');
        } else if (c >= 'A' && c <= 'F') {
            val |= static_cast<uint32_t>(10 + c - 'A');
        } else {
            return false;
        }
    }
    out = val;
    return true;
}

bool ParseTomlString(std::string_view raw, std::string& out) {
    if (raw.size() < 2) {
        return false;
    }
    if (raw.front() == '\'' && raw.back() == '\'') {
        out.assign(raw.substr(1, raw.size() - 2));
        return out.find('\'') == std::string::npos;
    }
    if (raw.front() != '"' || raw.back() != '"') {
        return false;
    }

    std::string result;
    result.reserve(raw.size() - 2);
    size_t i = 1;
    const size_t end = raw.size() - 1;
    while (i < end) {
        char c = raw[i];
        if (c == '"') {
            return false;
        }
        if (c == '\\') {
            ++i;
            if (i >= end) {
                return false;
            }
            char esc = raw[i];
            switch (esc) {
                case '\\': result.push_back('\\'); break;
                case '"':  result.push_back('"');  break;
                case 'n':  result.push_back('\n'); break;
                case 'r':  result.push_back('\r'); break;
                case 't':  result.push_back('\t'); break;
                case 'b':  result.push_back('\b'); break;
                case 'f':  result.push_back('\f'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!ParseHexDigits(raw, i + 1, 4, cp) || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                        return false;
                    }
                    AppendUtf8Codepoint(result, cp);
                    i += 4;
                    break;
                }
                case 'U': {
                    uint32_t cp = 0;
                    if (!ParseHexDigits(raw, i + 1, 8, cp) || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                        return false;
                    }
                    AppendUtf8Codepoint(result, cp);
                    i += 8;
                    break;
                }
                default:
                    return false;
            }
        } else {
            result.push_back(c);
        }
        ++i;
    }
    out = std::move(result);
    return true;
}

bool ParseTomlBool(std::string_view raw, bool& out) {
    if (raw == "true") {
        out = true;
        return true;
    }
    if (raw == "false") {
        out = false;
        return true;
    }
    return false;
}

bool ParseTomlDouble(std::string_view raw, double& out) {
    if (raw.empty()) {
        return false;
    }
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c == '_') {
            if (i == 0 || i + 1 >= raw.size()) {
                return false;
            }
            unsigned char prev = static_cast<unsigned char>(raw[i - 1]);
            unsigned char next = static_cast<unsigned char>(raw[i + 1]);
            if (!std::isdigit(prev) || !std::isdigit(next)) {
                return false;
            }
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            return false;
        }
        cleaned.push_back(c);
    }
    if (cleaned.empty()) {
        return false;
    }

    errno = 0;
    char* endPtr = nullptr;
    double val = std::strtod(cleaned.c_str(), &endPtr);
    if (endPtr != cleaned.c_str() + cleaned.size() || errno == ERANGE || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

bool IsBareKeyChar(char c) {
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

bool ParseTomlKeyName(std::string_view raw, std::string& out) {
    std::string trimmed = Trim(raw);
    if (trimmed.empty()) {
        return false;
    }
    if (trimmed.front() == '"' || trimmed.front() == '\'') {
        return ParseTomlString(trimmed, out);
    }
    for (char c : trimmed) {
        if (!IsBareKeyChar(c) && c != '.') {
            return false;
        }
    }
    out = std::move(trimmed);
    return true;
}

bool SplitKeyValue(std::string_view line, std::string& keyOut, std::string& valueOut) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;
    size_t eqPos = std::string_view::npos;

    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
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
            } else if (c == '=') {
                eqPos = i;
                break;
            }
        }
    }

    if (eqPos == std::string_view::npos) {
        return false;
    }
    if (!ParseTomlKeyName(line.substr(0, eqPos), keyOut)) {
        return false;
    }
    valueOut = Trim(line.substr(eqPos + 1));
    return !valueOut.empty();
}

std::wstring JoinPath(const std::wstring& dir, const std::wstring& child) {
    if (dir.empty()) {
        return child;
    }
    if (child.empty()) {
        return dir;
    }
    wchar_t last = dir.back();
    if (last == L'\\' || last == L'/') {
        return dir + child;
    }
    return dir + L"\\" + child;
}

bool ReadFileUtf8(const std::wstring& path, uint64_t maxBytes, std::string& out) {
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

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(h, &fileSize) || fileSize.QuadPart < 0 ||
        static_cast<uint64_t>(fileSize.QuadPart) > maxBytes) {
        CloseHandle(h);
        return false;
    }

    const size_t expected = static_cast<size_t>(fileSize.QuadPart);
    out.reserve(expected);

    char buffer[16384];
    uint64_t totalRead = 0;
    bool ok = true;
    for (;;) {
        DWORD bytesRead = 0;
        if (!ReadFile(h, buffer, sizeof(buffer), &bytesRead, nullptr)) {
            ok = false;
            break;
        }
        if (bytesRead == 0) {
            break;
        }
        totalRead += static_cast<uint64_t>(bytesRead);
        if (totalRead > maxBytes) {
            ok = false;
            break;
        }
        out.append(buffer, static_cast<size_t>(bytesRead));
    }

    CloseHandle(h);
    if (!ok) {
        out.clear();
    }
    return ok;
}

bool GetEnvVarW(const wchar_t* name, std::wstring& out) {
    out.clear();
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) {
        return false;
    }
    std::wstring buf(static_cast<size_t>(needed), L'\0');
    DWORD written = GetEnvironmentVariableW(name, buf.data(), needed);
    if (written == 0 || written >= needed) {
        return false;
    }
    buf.resize(static_cast<size_t>(written));
    out = std::move(buf);
    return true;
}

bool Utf8ToWide(std::string_view s, std::wstring& out) {
    out.clear();
    if (s.empty()) {
        return true;
    }
    if (s.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    int srcLen = static_cast<int>(s.size());
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), srcLen, nullptr, 0);
    if (needed <= 0) {
        return false;
    }
    out.resize(static_cast<size_t>(needed));
    int converted = MultiByteToWideChar(CP_UTF8, 0, s.data(), srcLen, out.data(), needed);
    if (converted <= 0) {
        out.clear();
        return false;
    }
    out.resize(static_cast<size_t>(converted));
    return true;
}

std::vector<std::wstring> ListSubdirectories(const std::wstring& parentDir) {
    std::vector<std::wstring> dirs;
    std::wstring pattern = JoinPath(parentDir, L"*");

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return dirs;
    }
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            continue;
        }
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        dirs.push_back(JoinPath(parentDir, fd.cFileName));
    } while (FindNextFileW(hFind, &fd) != 0);

    FindClose(hFind);
    return dirs;
}

bool IsSafeRelativeFilePath(const std::string& rel) {
    if (rel.empty()) {
        return false;
    }
    if (rel.front() == '/' || rel.front() == '\\') {
        return false;
    }
    if (rel.find(':') != std::string::npos) {
        return false;
    }
    size_t start = 0;
    while (start < rel.size()) {
        size_t sep = rel.find_first_of("/\\", start);
        size_t end = (sep == std::string::npos) ? rel.size() : sep;
        std::string_view seg(rel.data() + start, end - start);
        if (seg == "..") {
            return false;
        }
        if (sep == std::string::npos) {
            break;
        }
        start = sep + 1;
    }
    return true;
}

enum class TomlMultilineMode {
    None,
    Basic,
    Literal,
};

struct TomlScanState {
    TomlMultilineMode multiline = TomlMultilineMode::None;
    int bracketDepth = 0;
    int braceDepth = 0;
};

std::string ScanTomlLine(std::string_view rawLine, TomlScanState& state) {
    bool inBasic = false;
    bool inLiteral = false;
    size_t codeEnd = rawLine.size();

    size_t i = 0;
    const size_t n = rawLine.size();
    while (i < n) {
        const char c = rawLine[i];

        if (state.multiline == TomlMultilineMode::Basic) {
            if (c == '\\') {
                i += (i + 1 < n) ? 2 : 1;
                continue;
            }
            if (c == '"' && i + 2 < n && rawLine[i + 1] == '"' && rawLine[i + 2] == '"') {
                size_t run = 3;
                while (run < 5 && i + run < n && rawLine[i + run] == '"') {
                    ++run;
                }
                state.multiline = TomlMultilineMode::None;
                i += run;
                continue;
            }
            ++i;
            continue;
        }

        if (state.multiline == TomlMultilineMode::Literal) {
            if (c == '\'' && i + 2 < n && rawLine[i + 1] == '\'' && rawLine[i + 2] == '\'') {
                size_t run = 3;
                while (run < 5 && i + run < n && rawLine[i + run] == '\'') {
                    ++run;
                }
                state.multiline = TomlMultilineMode::None;
                i += run;
                continue;
            }
            ++i;
            continue;
        }

        if (inBasic) {
            if (c == '\\') {
                i += (i + 1 < n) ? 2 : 1;
                continue;
            }
            if (c == '"') {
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
            codeEnd = i;
            break;
        }
        if (c == '"' && i + 2 < n && rawLine[i + 1] == '"' && rawLine[i + 2] == '"') {
            state.multiline = TomlMultilineMode::Basic;
            i += 3;
            continue;
        }
        if (c == '\'' && i + 2 < n && rawLine[i + 1] == '\'' && rawLine[i + 2] == '\'') {
            state.multiline = TomlMultilineMode::Literal;
            i += 3;
            continue;
        }
        if (c == '"') {
            inBasic = true;
            ++i;
            continue;
        }
        if (c == '\'') {
            inLiteral = true;
            ++i;
            continue;
        }
        if (c == '[') {
            ++state.bracketDepth;
        } else if (c == ']') {
            if (state.bracketDepth > 0) {
                --state.bracketDepth;
            }
        } else if (c == '{') {
            ++state.braceDepth;
        } else if (c == '}') {
            if (state.braceDepth > 0) {
                --state.braceDepth;
            }
        }
        ++i;
    }

    return Trim(rawLine.substr(0, codeEnd));
}

void ExtractPowerFromInlineTable(std::string_view sv, bool stripOuterBraces, double& maxPowerW) {
    std::string trimmed = Trim(sv);
    std::string_view view(trimmed);
    if (stripOuterBraces && !view.empty() && view.front() == '{') {
        view.remove_prefix(1);
        if (!view.empty() && view.back() == '}') {
            view.remove_suffix(1);
        }
    }

    bool inBasic = false;
    bool inLiteral = false;
    int braceDepth = 0;
    int bracketDepth = 0;
    size_t segStart = 0;

    auto processSegment = [&](size_t segEnd) {
        std::string seg = Trim(view.substr(segStart, segEnd - segStart));
        if (seg.empty()) {
            return;
        }
        std::string subKey;
        std::string subVal;
        if (SplitKeyValue(seg, subKey, subVal) && ToLowerAscii(subKey) == "power") {
            double num = 0.0;
            if (ParseTomlDouble(subVal, num) && num > maxPowerW) {
                maxPowerW = num;
            }
        }
    };

    const size_t n = view.size();
    for (size_t i = 0; i < n; ++i) {
        const char c = view[i];
        if (inBasic) {
            if (c == '\\' && i + 1 < n) {
                ++i;
                continue;
            }
            if (c == '"') {
                inBasic = false;
            }
            continue;
        }
        if (inLiteral) {
            if (c == '\'') {
                inLiteral = false;
            }
            continue;
        }
        if (c == '"') {
            inBasic = true;
        } else if (c == '\'') {
            inLiteral = true;
        } else if (c == '{') {
            ++braceDepth;
        } else if (c == '}') {
            if (braceDepth == 0) {
                processSegment(i);
                return;
            }
            --braceDepth;
        } else if (c == '[') {
            ++bracketDepth;
        } else if (c == ']') {
            if (bracketDepth > 0) {
                --bracketDepth;
            }
        } else if (c == ',' && braceDepth == 0 && bracketDepth == 0) {
            processSegment(i);
            segStart = i + 1;
        }
    }
    processSegment(n);
}

struct ProfileEntry {
    std::wstring dir;
    bool hasMachineSettings = false;
    uint64_t lastWriteTime = 0;
};

uint64_t FileTimeToU64(const FILETIME& ft) {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | static_cast<uint64_t>(ft.dwLowDateTime);
}

bool TryGetFileLastWriteTime(const std::wstring& path, uint64_t& outTime) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    outTime = FileTimeToU64(fad.ftLastWriteTime);
    return true;
}

std::vector<ProfileEntry> ListSortedProfiles(const std::wstring& dtRoot) {
    const std::vector<std::wstring> rawDirs = ListSubdirectories(dtRoot);
    std::vector<ProfileEntry> entries;
    entries.reserve(rawDirs.size());
    for (const std::wstring& dir : rawDirs) {
        ProfileEntry entry;
        entry.dir = dir;
        const std::wstring machinePath = JoinPath(dir, L"settings.machine.toml");
        uint64_t mtime = 0;
        if (TryGetFileLastWriteTime(machinePath, mtime)) {
            entry.hasMachineSettings = true;
            entry.lastWriteTime = mtime;
        }
        entries.push_back(std::move(entry));
    }

    std::sort(entries.begin(), entries.end(), [](const ProfileEntry& a, const ProfileEntry& b) {
        if (a.hasMachineSettings != b.hasMachineSettings) {
            return a.hasMachineSettings;
        }
        if (a.lastWriteTime != b.lastWriteTime) {
            return a.lastWriteTime > b.lastWriteTime;
        }
        return a.dir < b.dir;
    });
    return entries;
}

struct ParsedVersion {
    bool present = false;
    std::vector<std::string> numericCore;
    struct Token {
        bool isNum = false;
        std::string text;
    };
    std::vector<Token> suffix;
};

std::string CanonicalDigits(std::string_view digits) {
    size_t pos = 0;
    while (pos + 1 < digits.size() && digits[pos] == '0') {
        ++pos;
    }
    return std::string(digits.substr(pos));
}

int CompareCanonicalDigits(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return a.size() < b.size() ? -1 : 1;
    }
    const int cmp = a.compare(b);
    return (cmp < 0) ? -1 : (cmp > 0 ? 1 : 0);
}

ParsedVersion ParseVersion(std::string_view raw) {
    ParsedVersion pv;
    std::string trimmed = Trim(raw);
    if (trimmed.empty()) {
        return pv;
    }
    pv.present = true;
    std::string_view sv(trimmed);
    if (sv.size() >= 2 && (sv[0] == 'v' || sv[0] == 'V') &&
        std::isdigit(static_cast<unsigned char>(sv[1]))) {
        sv.remove_prefix(1);
    }

    size_t i = 0;
    while (i < sv.size() && std::isdigit(static_cast<unsigned char>(sv[i]))) {
        size_t start = i;
        while (i < sv.size() && std::isdigit(static_cast<unsigned char>(sv[i]))) {
            ++i;
        }
        pv.numericCore.push_back(CanonicalDigits(sv.substr(start, i - start)));
        if (i < sv.size() && sv[i] == '.' &&
            i + 1 < sv.size() && std::isdigit(static_cast<unsigned char>(sv[i + 1]))) {
            ++i;
            continue;
        }
        break;
    }
    while (pv.numericCore.size() > 1 && pv.numericCore.back() == "0") {
        pv.numericCore.pop_back();
    }

    while (i < sv.size()) {
        unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c == '.' || c == '-' || c == '_' || c == '+' || std::isspace(c)) {
            ++i;
            continue;
        }
        if (std::isdigit(c)) {
            size_t start = i;
            while (i < sv.size() && std::isdigit(static_cast<unsigned char>(sv[i]))) {
                ++i;
            }
            pv.suffix.push_back({true, CanonicalDigits(sv.substr(start, i - start))});
        } else {
            size_t start = i;
            while (i < sv.size()) {
                unsigned char ch = static_cast<unsigned char>(sv[i]);
                if (std::isdigit(ch) || ch == '.' || ch == '-' || ch == '_' || ch == '+' || std::isspace(ch)) {
                    break;
                }
                ++i;
            }
            pv.suffix.push_back({false, ToLowerAscii(sv.substr(start, i - start))});
        }
    }

    return pv;
}

int CompareVersions(const std::string& aStr, const std::string& bStr) {
    if (aStr == bStr) {
        return 0;
    }
    const ParsedVersion a = ParseVersion(aStr);
    const ParsedVersion b = ParseVersion(bStr);
    if (a.present != b.present) {
        return a.present ? 1 : -1;
    }
    if (!a.present) {
        return 0;
    }
    const bool aHasNum = !a.numericCore.empty();
    const bool bHasNum = !b.numericCore.empty();
    if (aHasNum != bHasNum) {
        return aHasNum ? 1 : -1;
    }
    if (aHasNum) {
        const size_t minLen = (std::min)(a.numericCore.size(), b.numericCore.size());
        for (size_t i = 0; i < minLen; ++i) {
            const int cmp = CompareCanonicalDigits(a.numericCore[i], b.numericCore[i]);
            if (cmp != 0) {
                return cmp;
            }
        }
        if (a.numericCore.size() != b.numericCore.size()) {
            return a.numericCore.size() < b.numericCore.size() ? -1 : 1;
        }
        const bool aIsRel = a.suffix.empty();
        const bool bIsRel = b.suffix.empty();
        if (aIsRel != bIsRel) {
            return aIsRel ? 1 : -1;
        }
    }
    const size_t minSuf = (std::min)(a.suffix.size(), b.suffix.size());
    for (size_t i = 0; i < minSuf; ++i) {
        const auto& ta = a.suffix[i];
        const auto& tb = b.suffix[i];
        if (ta.isNum != tb.isNum) {
            return ta.isNum ? 1 : -1;
        }
        const int cmp = ta.isNum ? CompareCanonicalDigits(ta.text, tb.text)
                                 : (ta.text < tb.text ? -1 : (ta.text > tb.text ? 1 : 0));
        if (cmp != 0) {
            return cmp;
        }
    }
    if (a.suffix.size() != b.suffix.size()) {
        return a.suffix.size() < b.suffix.size() ? -1 : 1;
    }
    return 0;
}

std::string ExtractLanguageFromMachineSettings(const std::string& content) {
    std::string_view view(content);
    StripUtf8Bom(view);

    bool inTopLevel = true;
    TomlScanState scanState;
    size_t pos = 0;
    while (pos <= view.size()) {
        size_t nl = view.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        const bool startedInsideValue = (scanState.multiline != TomlMultilineMode::None) ||
                                        (scanState.bracketDepth > 0) ||
                                        (scanState.braceDepth > 0);
        std::string line = ScanTomlLine(rawLine, scanState);
        if (!startedInsideValue && !line.empty()) {
            if (line.front() == '[') {
                inTopLevel = false;
            } else if (inTopLevel) {
                std::string key;
                std::string val;
                if (SplitKeyValue(line, key, val) && key == "language") {
                    std::string parsed;
                    if (ParseTomlString(val, parsed)) {
                        return ToLowerAscii(Trim(parsed));
                    }
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
    return {};
}

std::string FormatTomlPrice(double price) {
    if (!std::isfinite(price) || price <= 0.0) {
        price = 0.0;
    } else if (price > kMaxShopPrice) {
        price = kMaxShopPrice;
    }
    char buf[64]{};
    double rounded = std::round(price);
    if (std::fabs(price - rounded) < 1e-6) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.1f", rounded);
    } else {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.2f", price);
    }
    return std::string(buf);
}

void SetError(std::string* errOut, size_t lineNum, const std::string& msg) {
    if (!errOut) {
        return;
    }
    *errOut = "line " + std::to_string(lineNum) + ": " + msg;
}

} // namespace

bool IsValidItemId(const std::string& id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    for (char c : id) {
        if (!IsBareKeyChar(c)) {
            return false;
        }
    }
    return true;
}

std::string EscapeTomlString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    static constexpr char kHex[] = "0123456789ABCDEF";
    static constexpr char kReplacementUtf8[] = "\xEF\xBF\xBD";

    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        if (b0 < 0x80u) {
            switch (b0) {
                case '\\': out.append("\\\\"); break;
                case '"':  out.append("\\\""); break;
                case '\b': out.append("\\b");  break;
                case '\f': out.append("\\f");  break;
                case '\n': out.append("\\n");  break;
                case '\r': out.append("\\r");  break;
                case '\t': out.append("\\t");  break;
                default:
                    if (b0 < 0x20u || b0 == 0x7Fu) {
                        out.append("\\u00");
                        out.push_back(kHex[(b0 >> 4) & 0xFu]);
                        out.push_back(kHex[b0 & 0xFu]);
                    } else {
                        out.push_back(static_cast<char>(b0));
                    }
                    break;
            }
            ++i;
            continue;
        }

        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1 < n) {
                const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
                if ((b1 & 0xC0u) == 0x80u) {
                    out.append(s.data() + i, 2);
                    i += 2;
                    continue;
                }
            }
            out.append(kReplacementUtf8, 3);
            ++i;
            continue;
        }

        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2 < n) {
                const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
                const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                    const uint32_t cp =
                        (static_cast<uint32_t>(b0 & 0x0Fu) << 12) |
                        (static_cast<uint32_t>(b1 & 0x3Fu) << 6) |
                        static_cast<uint32_t>(b2 & 0x3Fu);
                    if (cp >= 0x0800u && (cp < 0xD800u || cp > 0xDFFFu)) {
                        out.append(s.data() + i, 3);
                        i += 3;
                        continue;
                    }
                }
            }
            out.append(kReplacementUtf8, 3);
            ++i;
            continue;
        }

        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3 < n) {
                const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
                const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
                const unsigned char b3 = static_cast<unsigned char>(s[i + 3]);
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
                    const uint32_t cp =
                        (static_cast<uint32_t>(b0 & 0x07u) << 18) |
                        (static_cast<uint32_t>(b1 & 0x3Fu) << 12) |
                        (static_cast<uint32_t>(b2 & 0x3Fu) << 6) |
                        static_cast<uint32_t>(b3 & 0x3Fu);
                    if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                        out.append(s.data() + i, 4);
                        i += 4;
                        continue;
                    }
                }
            }
            out.append(kReplacementUtf8, 3);
            ++i;
            continue;
        }

        out.append(kReplacementUtf8, 3);
        ++i;
    }
    return out;
}

bool ParseConfigToml(const std::string& content, Config& cfg, std::string* errOut) {
    if (errOut) {
        errOut->clear();
    }

    Config tmp = cfg;

    std::string_view view(content);
    StripUtf8Bom(view);

    enum class SectionKind {
        None,
        Settings,
        Item,
    };

    SectionKind section = SectionKind::None;
    std::string currentItemId;
    bool currentItemSawFreeTrue = false;

    size_t pos = 0;
    size_t lineNum = 0;
    while (pos <= view.size()) {
        ++lineNum;
        size_t nl = view.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        std::string line = Trim(StripInlineComment(rawLine));
        if (!line.empty()) {
            if (line.front() == '[') {
                if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                    SetError(errOut, lineNum, "array-of-tables headers are not supported in mod shop config");
                    return false;
                }
                if (line.size() < 3 || line.back() != ']') {
                    SetError(errOut, lineNum, "malformed section header");
                    return false;
                }
                std::string headerName;
                if (!ParseTomlKeyName(std::string_view(line).substr(1, line.size() - 2), headerName)) {
                    SetError(errOut, lineNum, "invalid section name");
                    return false;
                }
                if (headerName == "settings") {
                    section = SectionKind::Settings;
                    currentItemId.clear();
                    currentItemSawFreeTrue = false;
                } else {
                    if (!IsValidItemId(headerName)) {
                        SetError(errOut, lineNum, "invalid item id '" + headerName + "'");
                        return false;
                    }
                    section = SectionKind::Item;
                    currentItemId = std::move(headerName);
                    currentItemSawFreeTrue = false;
                    (void)tmp.items[currentItemId];
                }
            } else {
                std::string key;
                std::string val;
                if (!SplitKeyValue(line, key, val)) {
                    SetError(errOut, lineNum, "expected key = value");
                    return false;
                }

                if (section == SectionKind::Settings) {
                    if (key == "enabled") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.enabled");
                            return false;
                        }
                        tmp.settings.enabled = b;
                    } else if (key == "language") {
                        std::string s;
                        if (!ParseTomlString(val, s)) {
                            SetError(errOut, lineNum, "expected string for settings.language");
                            return false;
                        }
                        std::string lower = ToLowerAscii(Trim(s));
                        if (lower == "auto" || lower == "en" || lower == "ru") {
                            tmp.settings.language = std::move(lower);
                        } else {
                            tmp.settings.language = "auto";
                        }
                    } else if (key == "price_multiplier") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.price_multiplier");
                            return false;
                        }
                        if (!std::isfinite(d) || d <= 0.0) {
                            tmp.settings.price_multiplier = 1.0;
                        } else {
                            tmp.settings.price_multiplier = std::clamp(d, kMinMultiplier, kMaxMultiplier);
                        }
                    } else if (key == "vehicle_price_percent") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.vehicle_price_percent");
                            return false;
                        }
                        tmp.settings.vehicle_price_percent = SanitizeCategoryPercent(d);
                    } else if (key == "trailer_price_percent") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.trailer_price_percent");
                            return false;
                        }
                        tmp.settings.trailer_price_percent = SanitizeCategoryPercent(d);
                    } else if (key == "attachment_price_percent") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.attachment_price_percent");
                            return false;
                        }
                        tmp.settings.attachment_price_percent = SanitizeCategoryPercent(d);
                    } else if (key == "auto_price_unlisted") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.auto_price_unlisted");
                            return false;
                        }
                        tmp.settings.auto_price_unlisted = b;
                    } else if (key == "default_vehicle_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_vehicle_price");
                            return false;
                        }
                        tmp.settings.default_vehicle_price = std::clamp(d, 0.0, kMaxShopPrice);
                    } else if (key == "default_trailer_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_trailer_price");
                            return false;
                        }
                        tmp.settings.default_trailer_price = std::clamp(d, 0.0, kMaxShopPrice);
                    } else if (key == "default_attachment_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_attachment_price");
                            return false;
                        }
                        tmp.settings.default_attachment_price = std::clamp(d, 0.0, kMaxShopPrice);
                    } else if (key == "require_mod_in_coop") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.require_mod_in_coop");
                            return false;
                        }
                        tmp.settings.require_mod_in_coop = b;
                    } else if (key == "allow_sell_mod_items") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.allow_sell_mod_items");
                            return false;
                        }
                        tmp.settings.allow_sell_mod_items = b;
                    } else if (key == "sell_refund_percent") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.sell_refund_percent");
                            return false;
                        }
                        tmp.settings.sell_refund_percent = SanitizeSellRefundPercent(d);
                    } else if (key == "allow_test_drive") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.allow_test_drive");
                            return false;
                        }
                        tmp.settings.allow_test_drive = b;
                    } else if (key == "test_drive_duration_sec") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.test_drive_duration_sec");
                            return false;
                        }
                        tmp.settings.test_drive_duration_sec = SanitizeTestDriveDurationDouble(d);
                    } else if (key == "test_drive_fee_percent") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.test_drive_fee_percent");
                            return false;
                        }
                        tmp.settings.test_drive_fee_percent = SanitizeTestDriveFeePercent(d);
                    } else if (key == "test_drive_credit_on_buy") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.test_drive_credit_on_buy");
                            return false;
                        }
                        tmp.settings.test_drive_credit_on_buy = b;
                    } else if (key == "debug_log") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.debug_log");
                            return false;
                        }
                        tmp.settings.debug_log = b;
                    }
                } else if (section == SectionKind::Item) {
                    ItemPriceRule& rule = tmp.items[currentItemId];
                    if (key == "price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d) || !std::isfinite(d)) {
                            SetError(errOut, lineNum, "expected number for price");
                            return false;
                        }
                        if (d > kMaxShopPrice) {
                            d = kMaxShopPrice;
                        }
                        rule.price = d;
                        rule.has_price = true;
                        if (!currentItemSawFreeTrue) {
                            rule.free = false;
                        }
                    } else if (key == "free") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for free");
                            return false;
                        }
                        rule.free = b;
                        if (b) {
                            currentItemSawFreeTrue = true;
                        }
                    } else if (key == "tagline" || key == "tagline_en") {
                        std::string s;
                        if (!ParseTomlString(val, s)) {
                            SetError(errOut, lineNum, "expected string for " + key);
                            return false;
                        }
                        rule.tagline_en = std::move(s);
                    } else if (key == "tagline_ru") {
                        std::string s;
                        if (!ParseTomlString(val, s)) {
                            SetError(errOut, lineNum, "expected string for tagline_ru");
                            return false;
                        }
                        rule.tagline_ru = std::move(s);
                    }
                } else {
                    SetError(errOut, lineNum, "key-value pair outside of any section");
                    return false;
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }

    if (!std::isfinite(tmp.settings.price_multiplier) || tmp.settings.price_multiplier <= 0.0) {
        tmp.settings.price_multiplier = 1.0;
    } else {
        tmp.settings.price_multiplier = std::clamp(tmp.settings.price_multiplier, kMinMultiplier, kMaxMultiplier);
    }
    tmp.settings.vehicle_price_percent = SanitizeCategoryPercent(tmp.settings.vehicle_price_percent);
    tmp.settings.trailer_price_percent = SanitizeCategoryPercent(tmp.settings.trailer_price_percent);
    tmp.settings.attachment_price_percent = SanitizeCategoryPercent(tmp.settings.attachment_price_percent);
    tmp.settings.default_vehicle_price = std::isfinite(tmp.settings.default_vehicle_price)
        ? std::clamp(tmp.settings.default_vehicle_price, 0.0, kMaxShopPrice)
        : kDefaultVehiclePrice;
    tmp.settings.default_trailer_price = std::isfinite(tmp.settings.default_trailer_price)
        ? std::clamp(tmp.settings.default_trailer_price, 0.0, kMaxShopPrice)
        : kDefaultTrailerPrice;
    tmp.settings.default_attachment_price = std::isfinite(tmp.settings.default_attachment_price)
        ? std::clamp(tmp.settings.default_attachment_price, 0.0, kMaxShopPrice)
        : kDefaultAttachmentPrice;
    tmp.settings.sell_refund_percent = SanitizeSellRefundPercent(tmp.settings.sell_refund_percent);
    tmp.settings.test_drive_duration_sec = SanitizeTestDriveDurationInt(tmp.settings.test_drive_duration_sec);
    tmp.settings.test_drive_fee_percent = SanitizeTestDriveFeePercent(tmp.settings.test_drive_fee_percent);

    cfg = std::move(tmp);
    return true;
}

namespace {

bool FileExistsW(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool AtomicWriteUtf8(const std::wstring& path, const std::string& content) {
    const std::wstring tmpPath = path + L".tmp";
    HANDLE h = CreateFileW(
        tmpPath.c_str(),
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

    size_t writtenTotal = 0;
    bool ok = true;
    while (writtenTotal < content.size()) {
        const DWORD chunk = static_cast<DWORD>((std::min)(
            content.size() - writtenTotal,
            static_cast<size_t>(65536)
        ));
        DWORD written = 0;
        if (!WriteFile(h, content.data() + writtenTotal, chunk, &written, nullptr) || written != chunk) {
            ok = false;
            break;
        }
        writtenTotal += written;
    }
    if (ok) {
        ok = (FlushFileBuffers(h) != FALSE);
    }
    CloseHandle(h);

    if (!ok) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

void UpdateBackupIfChanged(const std::wstring& sourcePath, const std::string& validContent) {
    const std::wstring bakPath = sourcePath + L".bak";
    std::string existingBak;
    if (ReadFileUtf8(bakPath, kMaxConfigBytes, existingBak)) {
        const auto curHash = dtme::ledger::Sha256(
            reinterpret_cast<const uint8_t*>(validContent.data()), validContent.size()
        );
        const auto bakHash = dtme::ledger::Sha256(
            reinterpret_cast<const uint8_t*>(existingBak.data()), existingBak.size()
        );
        if (curHash == bakHash) {
            return;
        }
    }
    if (!AtomicWriteUtf8(bakPath, validContent)) {
        log::Debug("Could not update config backup file");
    }
}

std::string FormatSettingFloat(double v, int decimals) {
    if (!std::isfinite(v)) {
        v = 0.0;
    }
    char buf[64]{};
    if (decimals == 3) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.3f", v);
    } else if (decimals == 2) {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.2f", v);
    } else {
        _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.1f", v);
    }
    return buf;
}

struct ParsedItemSpecs {
    double totalMass = 0.0;
    double maxPowerW = 0.0;
    double maxTorque = 0.0;
    double maxYield = 0.0;
    double maxBucketHalfWidth = 0.0;
    bool hasJaw = false;
    bool hasBelt = false;
    bool hasContainer = false;
    bool hasWinch = false;
    bool hasScreen = false;
    bool hasBucket = false;
    bool hasBlade = false;
    bool hasScripts = false;
    bool hasControl = false;
    size_t ramCount = 0;
};

ParsedItemSpecs ParseItemSpecsFromToml(const std::string& itemTomlText) {
    ParsedItemSpecs sp{};
    if (itemTomlText.empty()) {
        return sp;
    }

    std::string_view view(itemTomlText);
    StripUtf8Bom(view);

    std::string currentSection;
    TomlScanState scanState;
    bool inInlineEngine = false;
    int inlineEngineDepth = 0;

    size_t pos = 0;
    while (pos <= view.size()) {
        size_t nl = view.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        const TomlMultilineMode prevMultiline = scanState.multiline;
        const int prevBracketDepth = scanState.bracketDepth;
        const int prevBraceDepth = scanState.braceDepth;
        const bool startedInsideValue = (prevMultiline != TomlMultilineMode::None) ||
                                        (prevBracketDepth > 0) ||
                                        (prevBraceDepth > 0);

        std::string line = ScanTomlLine(rawLine, scanState);
        if (startedInsideValue) {
            if (inInlineEngine &&
                prevMultiline == TomlMultilineMode::None &&
                prevBracketDepth == 0 &&
                prevBraceDepth == inlineEngineDepth &&
                !line.empty()) {
                ExtractPowerFromInlineTable(line, false, sp.maxPowerW);
            }
            if (inInlineEngine && scanState.braceDepth < inlineEngineDepth) {
                inInlineEngine = false;
                inlineEngineDepth = 0;
            }
        } else if (!line.empty()) {
            if (line.front() == '[') {
                std::string secName;
                if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                    secName = Trim(std::string_view(line).substr(2, line.size() - 4));
                } else if (line.size() >= 3 && line.back() == ']') {
                    secName = Trim(std::string_view(line).substr(1, line.size() - 2));
                }
                currentSection = ToLowerAscii(secName);
                if (currentSection == "jaw") {
                    sp.hasJaw = true;
                } else if (currentSection == "belt") {
                    sp.hasBelt = true;
                } else if (currentSection == "container") {
                    sp.hasContainer = true;
                } else if (currentSection == "winch") {
                    sp.hasWinch = true;
                } else if (currentSection == "screen") {
                    sp.hasScreen = true;
                } else if (currentSection == "bucket") {
                    sp.hasBucket = true;
                } else if (currentSection == "blade") {
                    sp.hasBlade = true;
                } else if (currentSection == "scripts") {
                    sp.hasScripts = true;
                } else if (currentSection == "control") {
                    sp.hasControl = true;
                } else if (currentSection == "ram") {
                    ++sp.ramCount;
                }
            } else {
                std::string key;
                std::string val;
                if (SplitKeyValue(line, key, val)) {
                    const std::string keyLower = ToLowerAscii(key);
                    double num = 0.0;
                    if (currentSection == "body" && keyLower == "mass") {
                        if (ParseTomlDouble(val, num) && num > 0.0) {
                            sp.totalMass += num;
                        }
                    } else if ((currentSection == "engine" && keyLower == "power") || keyLower == "engine.power") {
                        if (ParseTomlDouble(val, num) && num > sp.maxPowerW) {
                            sp.maxPowerW = num;
                        }
                    } else if (keyLower == "engine" && !val.empty() && val.front() == '{') {
                        ExtractPowerFromInlineTable(val, true, sp.maxPowerW);
                        if (scanState.braceDepth > 0) {
                            inInlineEngine = true;
                            inlineEngineDepth = scanState.braceDepth;
                        }
                    } else if (keyLower == "engine_torque") {
                        if (ParseTomlDouble(val, num) && num > sp.maxTorque) {
                            sp.maxTorque = num;
                        }
                    } else if (currentSection == "jaw" && keyLower == "yield") {
                        if (ParseTomlDouble(val, num) && num > sp.maxYield) {
                            sp.maxYield = num;
                        }
                    } else if (currentSection == "bucket" && keyLower == "half_width") {
                        if (ParseTomlDouble(val, num) && num > sp.maxBucketHalfWidth) {
                            sp.maxBucketHalfWidth = num;
                        }
                    }
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }
    return sp;
}

} // namespace

bool LoadConfigFromDirWithHealth(
    const std::wstring& dir,
    Config& cfg,
    Config* baseOnlyOut,
    ConfigHealth* healthOut
) {
    if (healthOut) {
        *healthOut = ConfigHealth{};
    }
    if (baseOnlyOut) {
        *baseOnlyOut = Config{};
    }
    if (dir.empty()) {
        return false;
    }

    ConfigHealth health{};
    const std::wstring mainPath = JoinPath(dir, L"mod_shop_prices.toml");
    const std::wstring mainBakPath = mainPath + L".bak";
    health.main_present = FileExistsW(mainPath);
    health.main_backup_exists = FileExistsW(mainBakPath);

    std::string content;
    if (health.main_present && ReadFileUtf8(mainPath, kMaxConfigBytes, content)) {
        std::string err;
        if (ParseConfigToml(content, cfg, &err)) {
            cfg.loaded_from_file = true;
            cfg.primary_path = mainPath;
            health.main_parse_ok = true;
            UpdateBackupIfChanged(mainPath, content);
            health.main_backup_exists = FileExistsW(mainBakPath);
        } else {
            health.main_parse_ok = false;
            health.main_error = err;
            log::Warn("Failed to parse mod_shop_prices.toml: %s", err.c_str());

            std::string bakContent;
            if (health.main_backup_exists && ReadFileUtf8(mainBakPath, kMaxConfigBytes, bakContent)) {
                std::string bakErr;
                if (ParseConfigToml(bakContent, cfg, &bakErr)) {
                    cfg.loaded_from_file = true;
                    cfg.primary_path = mainBakPath;
                    health.main_used_backup = true;
                    log::Warn("Recovered base economy prices in memory from mod_shop_prices.toml.bak");
                }
            }
        }
    } else if (health.main_present) {
        health.main_parse_ok = false;
        health.main_error = "I/O error reading mod_shop_prices.toml";
    }

    if (baseOnlyOut) {
        *baseOnlyOut = cfg;
    }

    const std::wstring localPath = JoinPath(dir, L"mod_shop_prices.local.toml");
    const std::wstring localBakPath = localPath + L".bak";
    health.local_present = FileExistsW(localPath);
    health.local_backup_exists = FileExistsW(localBakPath);

    std::string localContent;
    if (health.local_present && ReadFileUtf8(localPath, kMaxConfigBytes, localContent)) {
        std::string err;
        if (ParseConfigToml(localContent, cfg, &err)) {
            if (!cfg.loaded_from_file) {
                cfg.loaded_from_file = true;
                cfg.primary_path = localPath;
            }
            health.local_parse_ok = true;
            UpdateBackupIfChanged(localPath, localContent);
            health.local_backup_exists = FileExistsW(localBakPath);
            log::Info("Applied local override mod_shop_prices.local.toml");
        } else {
            health.local_parse_ok = false;
            health.local_error = err;
            log::Warn("Failed to parse mod_shop_prices.local.toml: %s", err.c_str());

            std::string bakContent;
            if (health.local_backup_exists && ReadFileUtf8(localBakPath, kMaxConfigBytes, bakContent)) {
                std::string bakErr;
                if (ParseConfigToml(bakContent, cfg, &bakErr)) {
                    if (!cfg.loaded_from_file) {
                        cfg.loaded_from_file = true;
                        cfg.primary_path = localBakPath;
                    }
                    health.local_used_backup = true;
                    log::Warn("Recovered local overrides in memory from mod_shop_prices.local.toml.bak");
                }
            }
        }
    } else if (health.local_present) {
        health.local_parse_ok = false;
        health.local_error = "I/O error reading mod_shop_prices.local.toml";
    }

    if (healthOut) {
        *healthOut = std::move(health);
    }
    return cfg.loaded_from_file;
}

bool LoadConfigFromDir(const std::wstring& dir, Config& cfg) {
    return LoadConfigFromDirWithHealth(dir, cfg, nullptr, nullptr);
}

bool LoadLocalItemOverridesOnly(
    const std::wstring& dir,
    std::unordered_map<std::string, ItemPriceRule>& outOverrides
) {
    outOverrides.clear();
    if (dir.empty()) {
        return false;
    }
    const std::wstring localPath = JoinPath(dir, L"mod_shop_prices.local.toml");
    // If mod_shop_prices.local.toml does not exist (fresh install or after ResetLocalOverrides),
    // never resurrect deleted overrides from an older .local.toml.bak!
    const DWORD attrs = GetFileAttributesW(localPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return true;
    }

    std::string content;
    Config tmp{};
    if (!ReadFileUtf8(localPath, kMaxConfigBytes, content) || !ParseConfigToml(content, tmp, nullptr)) {
        const std::wstring bakPath = localPath + L".bak";
        std::string bakContent;
        if (!ReadFileUtf8(bakPath, kMaxConfigBytes, bakContent) || !ParseConfigToml(bakContent, tmp, nullptr)) {
            return false;
        }
    }
    outOverrides = std::move(tmp.items);
    return true;
}

bool SaveLocalOverridesAtomic(
    const std::wstring& dir,
    const Settings& settings,
    const std::unordered_map<std::string, ItemPriceRule>& localItemOverrides,
    std::string* errOut
) {
    if (errOut) {
        errOut->clear();
    }
    if (dir.empty()) {
        if (errOut) {
            *errOut = "empty config directory";
        }
        return false;
    }

    const std::wstring localPath = JoinPath(dir, L"mod_shop_prices.local.toml");
    std::string prevContent;
    if (ReadFileUtf8(localPath, kMaxConfigBytes, prevContent)) {
        Config probe{};
        if (ParseConfigToml(prevContent, probe, nullptr)) {
            UpdateBackupIfChanged(localPath, prevContent);
        }
    }

    const double mult = (std::isfinite(settings.price_multiplier) && settings.price_multiplier > 0.0)
        ? std::clamp(settings.price_multiplier, kMinMultiplier, kMaxMultiplier)
        : 1.0;
    const double vehPct = SanitizeCategoryPercent(settings.vehicle_price_percent);
    const double trlPct = SanitizeCategoryPercent(settings.trailer_price_percent);
    const double attPct = SanitizeCategoryPercent(settings.attachment_price_percent);
    const double defVeh = std::isfinite(settings.default_vehicle_price)
        ? std::clamp(settings.default_vehicle_price, 0.0, kMaxShopPrice)
        : kDefaultVehiclePrice;
    const double defTrl = std::isfinite(settings.default_trailer_price)
        ? std::clamp(settings.default_trailer_price, 0.0, kMaxShopPrice)
        : kDefaultTrailerPrice;
    const double defAtt = std::isfinite(settings.default_attachment_price)
        ? std::clamp(settings.default_attachment_price, 0.0, kMaxShopPrice)
        : kDefaultAttachmentPrice;
    const double sellPct = SanitizeSellRefundPercent(settings.sell_refund_percent);
    const int tdDur = SanitizeTestDriveDurationInt(settings.test_drive_duration_sec);
    const double tdFee = SanitizeTestDriveFeePercent(settings.test_drive_fee_percent);

    std::string lang = ToLowerAscii(Trim(settings.language));
    if (lang != "en" && lang != "ru") {
        lang = "auto";
    }

    std::string out;
    out.reserve(1024 + localItemOverrides.size() * 96);
    out += "# Dirt Town: Mod Economy — Local User Overrides (auto-saved from in-game Economy Panel)\n";
    out += "# Safe to edit manually; a backup is kept in mod_shop_prices.local.toml.bak.\n\n";
    out += "[settings]\n";
    out += std::string("enabled = ") + (settings.enabled ? "true" : "false") + "\n";
    out += "language = \"" + lang + "\"\n";
    out += "price_multiplier = " + FormatSettingFloat(mult, 3) + "\n";
    out += "vehicle_price_percent = " + FormatSettingFloat(vehPct, 1) + "\n";
    out += "trailer_price_percent = " + FormatSettingFloat(trlPct, 1) + "\n";
    out += "attachment_price_percent = " + FormatSettingFloat(attPct, 1) + "\n";
    out += std::string("auto_price_unlisted = ") + (settings.auto_price_unlisted ? "true" : "false") + "\n";
    out += "default_vehicle_price = " + FormatTomlPrice(defVeh) + "\n";
    out += "default_trailer_price = " + FormatTomlPrice(defTrl) + "\n";
    out += "default_attachment_price = " + FormatTomlPrice(defAtt) + "\n";
    out += std::string("require_mod_in_coop = ") + (settings.require_mod_in_coop ? "true" : "false") + "\n";
    out += std::string("allow_sell_mod_items = ") + (settings.allow_sell_mod_items ? "true" : "false") + "\n";
    out += "sell_refund_percent = " + FormatSettingFloat(sellPct, 1) + "\n";
    out += std::string("allow_test_drive = ") + (settings.allow_test_drive ? "true" : "false") + "\n";
    out += "test_drive_duration_sec = " + std::to_string(tdDur) + "\n";
    out += "test_drive_fee_percent = " + FormatSettingFloat(tdFee, 1) + "\n";
    out += std::string("test_drive_credit_on_buy = ") + (settings.test_drive_credit_on_buy ? "true" : "false") + "\n";
    out += std::string("debug_log = ") + (settings.debug_log ? "true" : "false") + "\n";

    std::vector<std::string> sortedIds;
    sortedIds.reserve(localItemOverrides.size());
    for (const auto& kv : localItemOverrides) {
        if (IsValidItemId(kv.first)) {
            sortedIds.push_back(kv.first);
        }
    }
    std::sort(sortedIds.begin(), sortedIds.end());

    for (const std::string& id : sortedIds) {
        const ItemPriceRule& r = localItemOverrides.at(id);
        if (!r.free && !r.has_price && r.tagline_en.empty() && r.tagline_ru.empty()) {
            continue;
        }
        out += "\n[" + id + "]\n";
        if (r.free || (r.has_price && (!std::isfinite(r.price) || r.price <= 0.0))) {
            out += "free = true\n";
        } else if (r.has_price) {
            out += "price = " + FormatTomlPrice((std::min)(r.price, kMaxShopPrice)) + "\n";
        }
        if (!r.tagline_en.empty()) {
            out += "tagline = \"" + EscapeTomlString(r.tagline_en) + "\"\n";
        }
        if (!r.tagline_ru.empty()) {
            out += "tagline_ru = \"" + EscapeTomlString(r.tagline_ru) + "\"\n";
        }
    }

    // Validate generated TOML before touching disk
    Config verifyCfg{};
    std::string parseErr;
    if (!ParseConfigToml(out, verifyCfg, &parseErr)) {
        if (errOut) {
            *errOut = "internal validation failed: " + parseErr;
        }
        return false;
    }

    if (!AtomicWriteUtf8(localPath, out)) {
        if (errOut) {
            *errOut = "failed to write mod_shop_prices.local.toml";
        }
        return false;
    }
    UpdateBackupIfChanged(localPath, out);
    return true;
}

bool RestoreConfigFromBackup(
    const std::wstring& dir,
    bool localFile,
    std::string* errOut
) {
    if (errOut) {
        errOut->clear();
    }
    if (dir.empty()) {
        if (errOut) {
            *errOut = "empty config directory";
        }
        return false;
    }
    const std::wstring targetPath = JoinPath(dir, localFile ? L"mod_shop_prices.local.toml" : L"mod_shop_prices.toml");
    const std::wstring bakPath = targetPath + L".bak";
    std::string bakContent;
    if (!ReadFileUtf8(bakPath, kMaxConfigBytes, bakContent)) {
        if (errOut) {
            *errOut = "backup file not found";
        }
        return false;
    }
    Config probe{};
    std::string parseErr;
    if (!ParseConfigToml(bakContent, probe, &parseErr)) {
        if (errOut) {
            *errOut = "backup file is also invalid: " + parseErr;
        }
        return false;
    }
    if (FileExistsW(targetPath)) {
        const std::wstring brokenPath = targetPath + L".broken.bak";
        MoveFileExW(targetPath.c_str(), brokenPath.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    if (!AtomicWriteUtf8(targetPath, bakContent)) {
        if (errOut) {
            *errOut = "failed to write restored config file";
        }
        return false;
    }
    return true;
}

bool ResetLocalOverrides(const std::wstring& dir, std::string* errOut) {
    if (errOut) {
        errOut->clear();
    }
    if (dir.empty()) {
        if (errOut) {
            *errOut = "empty config directory";
        }
        return false;
    }
    const std::wstring localPath = JoinPath(dir, L"mod_shop_prices.local.toml");
    if (!FileExistsW(localPath)) {
        return true;
    }
    std::string prevContent;
    if (ReadFileUtf8(localPath, kMaxConfigBytes, prevContent)) {
        Config probe{};
        if (ParseConfigToml(prevContent, probe, nullptr)) {
            UpdateBackupIfChanged(localPath, prevContent);
        } else {
            const std::wstring brokenPath = localPath + L".broken.bak";
            MoveFileExW(localPath.c_str(), brokenPath.c_str(), MOVEFILE_REPLACE_EXISTING);
            return true;
        }
    }
    if (!DeleteFileW(localPath.c_str())) {
        if (errOut) {
            *errOut = "failed to delete mod_shop_prices.local.toml";
        }
        return false;
    }
    return true;
}

bool ExportAutoPricedDraftFile(
    const std::wstring& dir,
    const std::vector<AutoPricedItemInfo>& items,
    std::string* errOut
) {
    if (errOut) {
        errOut->clear();
    }
    if (dir.empty()) {
        if (errOut) {
            *errOut = "empty config directory";
        }
        return false;
    }
    const std::wstring exportPath = JoinPath(dir, L"mod_shop_prices.unlisted_export.toml");
    std::string out;
    out.reserve(items.size() * 140 + 256);
    out += "# Dirt Town: Mod Economy — Auto-Priced Unlisted Workshop Mods Draft\n";
    out += "# Copy any section into mod_shop_prices.local.toml to fine-tune its price or tagline.\n\n";
    for (const AutoPricedItemInfo& item : items) {
        if (!IsValidItemId(item.id)) {
            continue;
        }
        const char* catLabel = (item.cat == 1) ? "attachment" : ((item.cat == 2) ? "trailer" : "vehicle");
        out += "# " + item.display_name + " (" + catLabel + ")\n";
        out += "[" + item.id + "]\n";
        out += "price = " + FormatTomlPrice(item.unscaled_base) + "\n";
        out += "tagline = \"" + EscapeTomlString(item.display_name) + "\"\n\n";
    }
    if (!AtomicWriteUtf8(exportPath, out)) {
        if (errOut) {
            *errOut = "failed to write mod_shop_prices.unlisted_export.toml";
        }
        return false;
    }
    return true;
}

void ApplyEconomyPreset(Settings& settings, EconomyPresetId preset) {
    switch (preset) {
        case EconomyPresetId::EasyStart:
            settings.enabled = true;
            settings.price_multiplier = 0.6;
            settings.vehicle_price_percent = 100.0;
            settings.trailer_price_percent = 100.0;
            settings.attachment_price_percent = 80.0;
            settings.allow_sell_mod_items = true;
            settings.sell_refund_percent = 90.0;
            settings.allow_test_drive = true;
            settings.test_drive_duration_sec = 120;
            settings.test_drive_fee_percent = 2.0;
            settings.test_drive_credit_on_buy = true;
            break;
        case EconomyPresetId::Standard:
            settings.enabled = true;
            settings.price_multiplier = 1.0;
            settings.vehicle_price_percent = 100.0;
            settings.trailer_price_percent = 100.0;
            settings.attachment_price_percent = 100.0;
            settings.allow_sell_mod_items = true;
            settings.sell_refund_percent = 80.0;
            settings.allow_test_drive = true;
            settings.test_drive_duration_sec = 60;
            settings.test_drive_fee_percent = 5.0;
            settings.test_drive_credit_on_buy = true;
            break;
        case EconomyPresetId::Hardcore:
            settings.enabled = true;
            settings.price_multiplier = 1.5;
            settings.vehicle_price_percent = 100.0;
            settings.trailer_price_percent = 100.0;
            settings.attachment_price_percent = 120.0;
            settings.allow_sell_mod_items = true;
            settings.sell_refund_percent = 65.0;
            settings.allow_test_drive = true;
            settings.test_drive_duration_sec = 45;
            settings.test_drive_fee_percent = 8.0;
            settings.test_drive_credit_on_buy = false;
            break;
        case EconomyPresetId::FreeAttachments:
            settings.enabled = true;
            settings.price_multiplier = 1.0;
            settings.vehicle_price_percent = 100.0;
            settings.trailer_price_percent = 100.0;
            settings.attachment_price_percent = 0.0;
            settings.allow_sell_mod_items = true;
            settings.sell_refund_percent = 80.0;
            settings.allow_test_drive = true;
            settings.test_drive_duration_sec = 60;
            settings.test_drive_fee_percent = 5.0;
            settings.test_drive_credit_on_buy = true;
            break;
    }
}

PricePreviewBreakdown ComputePricePreview(
    const Config& curCfg,
    const Settings& draftSettings,
    const std::string& itemId,
    uint8_t cat,
    const std::string* unlistedTomlText
) {
    PricePreviewBreakdown out{};
    if (!IsValidItemId(itemId)) {
        return out;
    }

    auto it = curCfg.items.find(itemId);
    const ItemPriceRule* rulePtr = (it != curCfg.items.end()) ? &it->second : nullptr;
    const bool explicitFree = (rulePtr && rulePtr->free);
    const bool explicitPriced = (rulePtr && rulePtr->has_price && std::isfinite(rulePtr->price) && rulePtr->price > 0.0);
    out.is_auto_priced = (!explicitFree && !explicitPriced);

    auto evalOne = [&](const Settings& st, double& outMult, double& outCatPct, double& outBase, double& outFinal, bool& outFree, double& outTdFee, double& outSellRef) {
        outMult = (std::isfinite(st.price_multiplier) && st.price_multiplier > 0.0)
            ? std::clamp(st.price_multiplier, kMinMultiplier, kMaxMultiplier)
            : 1.0;
        const double rawCat = (cat == 1)
            ? st.attachment_price_percent
            : ((cat == 2) ? st.trailer_price_percent : st.vehicle_price_percent);
        outCatPct = SanitizeCategoryPercent(rawCat);
        if (!st.enabled || explicitFree || outCatPct <= 0.0) {
            outFree = true;
            outFinal = 0.0;
            outTdFee = 0.0;
            outSellRef = 0.0;
            return;
        }
        if (explicitPriced) {
            outBase = (std::min)(rulePtr->price, kMaxShopPrice);
        } else if (st.auto_price_unlisted) {
            const std::string empty;
            outBase = EstimatePriceFromItemToml(unlistedTomlText ? *unlistedTomlText : empty, cat, st);
        } else {
            outBase = 0.0;
        }
        if (!std::isfinite(outBase) || outBase <= 0.0) {
            outFree = true;
            outFinal = 0.0;
            outTdFee = 0.0;
            outSellRef = 0.0;
            return;
        }
        outFree = false;
        const double effMult = outMult * (outCatPct / 100.0);
        if (explicitPriced && std::fabs(effMult - 1.0) <= 1e-9) {
            outFinal = std::clamp(outBase, 1.0, kMaxShopPrice);
        } else {
            outFinal = ScaleRoundedShopPrice(outBase * effMult);
        }
        outTdFee = (cat != 1 && cat != 3 && st.allow_test_drive)
            ? dtme::ledger::ComputeTestDriveFee(outFinal, st.test_drive_fee_percent)
            : 0.0;
        const double sellPct = SanitizeSellRefundPercent(st.sell_refund_percent);
        outSellRef = (st.allow_sell_mod_items && sellPct > 0.0)
            ? dtme::ledger::ComputeSellRefund(true, outFinal, outFinal, outFinal, sellPct, false).refund_amount
            : 0.0;
    };

    double curBase = 0.0;
    double newBase = 0.0;
    evalOne(curCfg.settings, out.cur_multiplier, out.cur_cat_percent, curBase, out.cur_price, out.is_free_now, out.cur_td_fee, out.cur_sell_refund);
    evalOne(draftSettings, out.new_multiplier, out.new_cat_percent, newBase, out.new_price, out.is_free_new, out.new_td_fee, out.new_sell_refund);
    out.unscaled_base = (newBase > 0.0) ? newBase : curBase;
    return out;
}

bool ShouldUseRussian(const Settings& settings) {
    const std::string lang = ToLowerAscii(Trim(settings.language));
    if (lang == "ru") {
        return true;
    }
    if (lang == "en") {
        return false;
    }

    // Cache auto-detected game/OS language for 5s so per-frame HUD/UI callers never scan %APPDATA% at 60+ FPS
    static std::atomic<uint64_t> s_lastProbeMs{ 0 };
    static std::atomic<int> s_cachedAutoRu{ -1 };
    const uint64_t nowMs = GetTickCount64();
    const uint64_t prevMs = s_lastProbeMs.load(std::memory_order_acquire);
    const int cached = s_cachedAutoRu.load(std::memory_order_acquire);
    if (cached >= 0 && prevMs != 0 && (nowMs - prevMs) < 5000ULL) {
        return cached != 0;
    }

    bool detectedRu = ((GetUserDefaultUILanguage() & 0x3FFu) == 0x19u); // LANG_RUSSIAN
    std::wstring appData;
    if (GetEnvVarW(L"APPDATA", appData)) {
        const std::wstring dtRoot = JoinPath(appData, L"Dirt Town");
        const std::vector<ProfileEntry> profiles = ListSortedProfiles(dtRoot);
        if (!profiles.empty() && profiles.front().hasMachineSettings) {
            const std::wstring machineToml = JoinPath(profiles.front().dir, L"settings.machine.toml");
            std::string content;
            if (ReadFileUtf8(machineToml, kMaxSettingsBytes, content)) {
                const std::string machineLang = ExtractLanguageFromMachineSettings(content);
                if (machineLang == "ru") {
                    detectedRu = true;
                } else if (machineLang == "en") {
                    detectedRu = false;
                }
            }
        }
    }

    s_cachedAutoRu.store(detectedRu ? 1 : 0, std::memory_order_release);
    s_lastProbeMs.store(nowMs, std::memory_order_release);
    return detectedRu;
}

double RoundBalancedPrice(double raw) {
    if (!std::isfinite(raw) || raw < 250.0) {
        return 250.0;
    }
    if (raw >= kMaxShopPrice) {
        return kMaxShopPrice;
    }
    double rounded = 0.0;
    if (raw < 1000.0) {
        rounded = std::round(raw / 50.0) * 50.0;
        if (rounded < 250.0) {
            rounded = 250.0;
        }
    } else if (raw < 25000.0) {
        rounded = std::round(raw / 500.0) * 500.0;
    } else if (raw < 100000.0) {
        rounded = std::round(raw / 1000.0) * 1000.0;
    } else {
        rounded = std::round(raw / 5000.0) * 5000.0;
    }
    return (std::min)(rounded, kMaxShopPrice);
}

double EstimatePriceFromItemToml(const std::string& itemTomlText, uint8_t cat, const Settings& settings) {
    if (itemTomlText.empty()) {
        double defPrice = settings.default_vehicle_price;
        if (cat == 1) {
            defPrice = settings.default_attachment_price;
        } else if (cat == 2) {
            defPrice = settings.default_trailer_price;
        }
        if (!std::isfinite(defPrice) || defPrice <= 0.0) {
            return 0.0;
        }
        return RoundBalancedPrice(defPrice);
    }

    const ParsedItemSpecs sp = ParseItemSpecsFromToml(itemTomlText);
    const double m = sp.totalMass;
    double raw = 0.0;
    if (cat == 1) {
        const bool hasActiveMech = sp.ramCount > 0 || sp.hasJaw || sp.hasBelt || sp.hasScreen || sp.hasControl;
        // Passive heavy counterweights/ballasts/rigging without hydraulics, bucket, blade, container, or scripts
        if (m >= 3200.0 && !hasActiveMech && !sp.hasBucket && !sp.hasBlade && !sp.hasContainer && !sp.hasScripts) {
            raw = 1400.0 + m * 0.30;
            raw = (std::max)(1000.0, (std::min)(18000.0, raw));
        } else {
            const double scale = (std::min)(1.0, (std::max)(0.28, m / 1400.0));
            const double base = 550.0 + (std::min)(m, 1200.0) * 1.40;
            const double massPart = (std::min)(m, 3500.0) * 2.15 + (std::max)(0.0, m - 3500.0) * 0.65;
            const double bucketWidthPart = sp.hasBucket
                ? (std::max)(0.0, sp.maxBucketHalfWidth - 0.8) * 3200.0
                : 0.0;
            const size_t cappedRams1 = (std::min)(sp.ramCount, static_cast<size_t>(3));
            const size_t cappedRams2 = (sp.ramCount > 3)
                ? (std::min)(sp.ramCount, static_cast<size_t>(6)) - 3
                : 0;
            const double ramPart = (static_cast<double>(cappedRams1) * 2800.0 +
                                    static_cast<double>(cappedRams2) * 600.0) * scale;
            const double ctrlPart = (sp.hasControl ? 6500.0 : (sp.hasScripts ? 4200.0 : 0.0)) * scale;
            raw = base + massPart + bucketWidthPart + ramPart + ctrlPart +
                  (sp.hasJaw ? 9500.0 : 0.0) +
                  (sp.hasBelt ? 4000.0 : 0.0) +
                  (sp.hasScreen ? 6000.0 : 0.0);
            raw = (std::max)(550.0, (std::min)(42000.0, raw));
        }
    } else if (cat == 2) {
        const size_t cappedRams = (std::min)(sp.ramCount, static_cast<size_t>(4));
        raw = 9500.0 + m * 1.15 + (sp.hasContainer ? 9000.0 : 0.0) + static_cast<double>(cappedRams) * 2500.0;
        raw = (std::max)(5500.0, (std::min)(160000.0, raw));
    } else {
        const double kw = sp.maxPowerW / 1000.0;
        const double jawFactor = sp.maxYield > 2.0 ? sp.maxYield : 1.5;
        const double base = 4500.0 + ((std::min)(m, 6000.0) / 6000.0) * 27000.0;
        const double massPart = (std::min)(m, 80000.0) * 2.85 + (std::max)(0.0, m - 80000.0) * 1.95;
        const size_t cappedRams = (std::min)(sp.ramCount, static_cast<size_t>(10));
        raw = base +
              massPart +
              kw * 96.0 +
              sp.maxTorque * 12.0 +
              static_cast<double>(cappedRams) * 1500.0 +
              (sp.hasJaw ? 63000.0 * jawFactor : 0.0) +
              (sp.hasBelt ? 42000.0 : 0.0) +
              (sp.hasWinch ? 21000.0 : 0.0) +
              (sp.hasScreen ? 7000.0 : 0.0);
        raw = (std::max)(5000.0, (std::min)(1400000.0, raw));
    }

    return RoundBalancedPrice(raw);
}

double ComputeUnscaledBasePrice(
    const Config& cfg,
    const std::string& itemId,
    uint8_t cat,
    const std::string* itemTomlText
) {
    if (!IsValidItemId(itemId)) {
        return 0.0;
    }

    auto it = cfg.items.find(itemId);
    const ItemPriceRule* rulePtr = (it != cfg.items.end()) ? &it->second : nullptr;

    if (rulePtr && rulePtr->free) {
        return 0.0;
    }

    if (rulePtr && rulePtr->has_price) {
        if (!std::isfinite(rulePtr->price) || rulePtr->price <= 0.0) {
            return 0.0;
        }
        return (std::min)(rulePtr->price, kMaxShopPrice);
    }

    if (!cfg.settings.auto_price_unlisted) {
        return 0.0;
    }

    const std::string emptyToml;
    const double basePrice = EstimatePriceFromItemToml(
        itemTomlText ? *itemTomlText : emptyToml,
        cat,
        cfg.settings
    );
    if (!std::isfinite(basePrice) || basePrice <= 0.0) {
        return 0.0;
    }
    return (std::min)(basePrice, kMaxShopPrice);
}

std::unordered_map<std::string, std::string> ScanUnlistedModItemTomls(const std::vector<std::string>& unlistedIds) {
    std::unordered_map<std::string, std::string> result;
    if (unlistedIds.empty()) {
        return result;
    }

    std::unordered_set<std::string> wanted(unlistedIds.begin(), unlistedIds.end());
    std::wstring appData;
    if (!GetEnvVarW(L"APPDATA", appData)) {
        return result;
    }

    struct ModItemCandidate {
        size_t profileRank = 0;
        bool isLocalMod = false;
        std::string version;
        std::wstring itemPath;
    };

    std::unordered_map<std::string, std::vector<ModItemCandidate>> candidates;

    const std::wstring dtRoot = JoinPath(appData, L"Dirt Town");
    const std::vector<ProfileEntry> profiles = ListSortedProfiles(dtRoot);

    for (size_t profileRank = 0; profileRank < profiles.size(); ++profileRank) {
        const std::wstring& profileDir = profiles[profileRank].dir;
        struct SubRootSpec {
            const wchar_t* name;
            bool isLocal;
        };
        const SubRootSpec subRoots[2] = {
            {L"mods", true},
            {L"workshop-mods", false},
        };

        for (const SubRootSpec& subRoot : subRoots) {
            const std::wstring modsRoot = JoinPath(profileDir, subRoot.name);
            std::vector<std::wstring> modDirs = ListSubdirectories(modsRoot);
            std::sort(modDirs.begin(), modDirs.end());

            for (const std::wstring& modDir : modDirs) {
                const std::wstring modTomlPath = JoinPath(modDir, L"mod.toml");
                std::string modToml;
                if (!ReadFileUtf8(modTomlPath, kMaxModFileBytes, modToml)) {
                    continue;
                }

                std::string_view view(modToml);
                StripUtf8Bom(view);

                bool inTopLevel = true;
                bool inItem = false;
                std::string modVersion;
                std::string itemId;
                std::string itemFile;
                TomlScanState scanState;

                auto flushItem = [&]() {
                    if (!inItem) {
                        return;
                    }
                    if (!itemId.empty() && !itemFile.empty() &&
                        wanted.find(itemId) != wanted.end() &&
                        IsSafeRelativeFilePath(itemFile)) {
                        std::string normalized = itemFile;
                        std::replace(normalized.begin(), normalized.end(), '/', '\\');
                        std::wstring wideRel;
                        if (Utf8ToWide(normalized, wideRel)) {
                            ModItemCandidate cand;
                            cand.profileRank = profileRank;
                            cand.isLocalMod = subRoot.isLocal;
                            cand.version = modVersion;
                            cand.itemPath = JoinPath(modDir, wideRel);
                            candidates[itemId].push_back(std::move(cand));
                        }
                    }
                    itemId.clear();
                    itemFile.clear();
                };

                size_t pos = 0;
                while (pos <= view.size()) {
                    size_t nl = view.find('\n', pos);
                    std::string_view rawLine = (nl == std::string_view::npos)
                        ? view.substr(pos)
                        : view.substr(pos, nl - pos);

                    const bool startedInsideValue = (scanState.multiline != TomlMultilineMode::None) ||
                                                    (scanState.bracketDepth > 0) ||
                                                    (scanState.braceDepth > 0);
                    std::string line = ScanTomlLine(rawLine, scanState);
                    if (!startedInsideValue && !line.empty()) {
                        if (line.front() == '[') {
                            flushItem();
                            inTopLevel = false;
                            if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                                std::string sec = ToLowerAscii(Trim(std::string_view(line).substr(2, line.size() - 4)));
                                inItem = (sec == "item");
                            } else {
                                inItem = false;
                            }
                        } else if (inTopLevel) {
                            std::string key;
                            std::string val;
                            if (SplitKeyValue(line, key, val) && ToLowerAscii(key) == "version") {
                                std::string parsedStr;
                                if (ParseTomlString(val, parsedStr)) {
                                    modVersion = Trim(parsedStr);
                                } else {
                                    std::string cleaned;
                                    cleaned.reserve(val.size());
                                    for (char ch : val) {
                                        if (ch != '_') {
                                            cleaned.push_back(ch);
                                        }
                                    }
                                    modVersion = Trim(cleaned);
                                }
                            }
                        } else if (inItem) {
                            std::string key;
                            std::string val;
                            if (SplitKeyValue(line, key, val)) {
                                const std::string keyLower = ToLowerAscii(key);
                                if (keyLower == "id") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        itemId = std::move(s);
                                    }
                                } else if (keyLower == "file") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        itemFile = std::move(s);
                                    }
                                }
                            }
                        }
                    }

                    if (nl == std::string_view::npos) {
                        break;
                    }
                    pos = nl + 1;
                }
                flushItem();
            }
        }
    }

    for (auto& kv : candidates) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const ModItemCandidate& a, const ModItemCandidate& b) {
            if (a.profileRank != b.profileRank) {
                return a.profileRank < b.profileRank;
            }
            if (a.isLocalMod != b.isLocalMod) {
                return a.isLocalMod;
            }
            const int verCmp = CompareVersions(a.version, b.version);
            if (verCmp != 0) {
                return verCmp > 0;
            }
            return a.itemPath < b.itemPath;
        });

        for (const ModItemCandidate& cand : list) {
            std::string itemText;
            if (ReadFileUtf8(cand.itemPath, kMaxModFileBytes, itemText)) {
                result.emplace(kv.first, std::move(itemText));
                break;
            }
        }
    }

    return result;
}

std::unordered_map<std::string, ModItemCatalogMeta> ScanInstalledModCatalogMeta() {
    std::unordered_map<std::string, ModItemCatalogMeta> result;
    std::wstring appData;
    if (!GetEnvVarW(L"APPDATA", appData)) {
        return result;
    }

    struct MetaCandidate {
        size_t profileRank = 0;
        bool isLocalMod = false;
        std::string version;
        std::string modId;
        std::string modName;
        std::wstring itemPath;
    };

    std::unordered_map<std::string, std::vector<MetaCandidate>> candidates;
    const std::wstring dtRoot = JoinPath(appData, L"Dirt Town");
    const std::vector<ProfileEntry> profiles = ListSortedProfiles(dtRoot);

    for (size_t profileRank = 0; profileRank < profiles.size(); ++profileRank) {
        const std::wstring& profileDir = profiles[profileRank].dir;
        struct SubRootSpec {
            const wchar_t* name;
            bool isLocal;
        };
        const SubRootSpec subRoots[2] = {
            {L"mods", true},
            {L"workshop-mods", false},
        };

        for (const SubRootSpec& subRoot : subRoots) {
            const std::wstring modsRoot = JoinPath(profileDir, subRoot.name);
            std::vector<std::wstring> modDirs = ListSubdirectories(modsRoot);
            std::sort(modDirs.begin(), modDirs.end());

            for (const std::wstring& modDir : modDirs) {
                const std::wstring modTomlPath = JoinPath(modDir, L"mod.toml");
                std::string modToml;
                if (!ReadFileUtf8(modTomlPath, kMaxModFileBytes, modToml)) {
                    continue;
                }

                std::string_view view(modToml);
                StripUtf8Bom(view);

                bool inTopLevel = true;
                bool inItem = false;
                std::string modVersion;
                std::string modId;
                std::string modName;
                std::string itemId;
                std::string itemFile;
                TomlScanState scanState;

                auto flushItem = [&]() {
                    if (!inItem) {
                        return;
                    }
                    if (!itemId.empty() && IsValidItemId(itemId)) {
                        MetaCandidate cand;
                        cand.profileRank = profileRank;
                        cand.isLocalMod = subRoot.isLocal;
                        cand.version = modVersion;
                        cand.modId = modId.empty() ? itemId : modId;
                        cand.modName = modName.empty() ? cand.modId : modName;
                        if (!itemFile.empty() && IsSafeRelativeFilePath(itemFile)) {
                            std::string normalized = itemFile;
                            std::replace(normalized.begin(), normalized.end(), '/', '\\');
                            std::wstring wideRel;
                            if (Utf8ToWide(normalized, wideRel)) {
                                cand.itemPath = JoinPath(modDir, wideRel);
                            }
                        }
                        candidates[itemId].push_back(std::move(cand));
                    }
                    itemId.clear();
                    itemFile.clear();
                };

                size_t pos = 0;
                while (pos <= view.size()) {
                    const size_t nl = view.find('\n', pos);
                    const std::string_view rawLine = (nl == std::string_view::npos)
                        ? view.substr(pos)
                        : view.substr(pos, nl - pos);

                    const bool startedInsideValue = (scanState.multiline != TomlMultilineMode::None) ||
                                                    (scanState.bracketDepth > 0) ||
                                                    (scanState.braceDepth > 0);
                    const std::string line = ScanTomlLine(rawLine, scanState);
                    if (!startedInsideValue && !line.empty()) {
                        if (line.front() == '[') {
                            flushItem();
                            inTopLevel = false;
                            if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                                const std::string sec = ToLowerAscii(Trim(std::string_view(line).substr(2, line.size() - 4)));
                                inItem = (sec == "item");
                            } else {
                                inItem = false;
                            }
                        } else if (inTopLevel) {
                            std::string key;
                            std::string val;
                            if (SplitKeyValue(line, key, val)) {
                                const std::string keyLower = ToLowerAscii(key);
                                if (keyLower == "version") {
                                    std::string parsedStr;
                                    if (ParseTomlString(val, parsedStr)) {
                                        modVersion = Trim(parsedStr);
                                    } else {
                                        modVersion = Trim(val);
                                    }
                                } else if (keyLower == "id") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        modId = Trim(s);
                                    }
                                } else if (keyLower == "name") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        modName = Trim(s);
                                    }
                                }
                            }
                        } else if (inItem) {
                            std::string key;
                            std::string val;
                            if (SplitKeyValue(line, key, val)) {
                                const std::string keyLower = ToLowerAscii(key);
                                if (keyLower == "id") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        itemId = std::move(s);
                                    }
                                } else if (keyLower == "file") {
                                    std::string s;
                                    if (ParseTomlString(val, s)) {
                                        itemFile = std::move(s);
                                    }
                                }
                            }
                        }
                    }

                    if (nl == std::string_view::npos) {
                        break;
                    }
                    pos = nl + 1;
                }
                flushItem();
            }
        }
    }

    for (auto& kv : candidates) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const MetaCandidate& a, const MetaCandidate& b) {
            if (a.profileRank != b.profileRank) {
                return a.profileRank < b.profileRank;
            }
            if (a.isLocalMod != b.isLocalMod) {
                return a.isLocalMod;
            }
            const int verCmp = CompareVersions(a.version, b.version);
            if (verCmp != 0) {
                return verCmp > 0;
            }
            return a.itemPath < b.itemPath;
        });

        const MetaCandidate& best = list.front();
        ModItemCatalogMeta meta{};
        meta.mod_id = best.modId;
        meta.mod_name = best.modName;
        if (!best.itemPath.empty()) {
            std::string itemText;
            if (ReadFileUtf8(best.itemPath, kMaxModFileBytes, itemText)) {
                const ParsedItemSpecs sp = ParseItemSpecsFromToml(itemText);
                meta.mass_kg = sp.totalMass;
                meta.power_kw = sp.maxPowerW / 1000.0;
                meta.ram_count = sp.ramCount;
                meta.has_container = sp.hasContainer;
                meta.has_bucket = sp.hasBucket;
                meta.has_jaw = sp.hasJaw;
                meta.has_belt = sp.hasBelt;
                meta.has_winch = sp.hasWinch;
                meta.specs_loaded = true;
            }
        }
        result.emplace(kv.first, std::move(meta));
    }

    return result;
}

BuiltShopAppend BuildModShopToml(
    const Config& cfg,
    const std::vector<StationItemInfo>& modItems,
    bool useRussian,
    const std::unordered_map<std::string, std::string>* unlistedTomlMap
) {
    BuiltShopAppend out;
    const double mult = (std::isfinite(cfg.settings.price_multiplier) && cfg.settings.price_multiplier > 0.0)
        ? std::clamp(cfg.settings.price_multiplier, kMinMultiplier, kMaxMultiplier)
        : 1.0;

    for (const StationItemInfo& item : modItems) {
        if (!IsValidItemId(item.id)) {
            continue;
        }

        double finalPrice = 0.0;
        std::string tagline;

        const double rawCatPercent = (item.cat == 1)
            ? cfg.settings.attachment_price_percent
            : ((item.cat == 2) ? cfg.settings.trailer_price_percent : cfg.settings.vehicle_price_percent);
        const double catPercent = SanitizeCategoryPercent(rawCatPercent);
        if (catPercent <= 0.0) {
            ++out.skipped_free_count;
            continue;
        }
        const double effectiveMult = mult * (catPercent / 100.0);

        auto it = cfg.items.find(item.id);
        const ItemPriceRule* rulePtr = (it != cfg.items.end()) ? &it->second : nullptr;

        if (rulePtr && rulePtr->free) {
            ++out.skipped_free_count;
            continue;
        }

        if (rulePtr && rulePtr->has_price) {
            if (!std::isfinite(rulePtr->price) || rulePtr->price <= 0.0) {
                ++out.skipped_free_count;
                continue;
            }
            if (std::fabs(effectiveMult - 1.0) > 1e-9) {
                finalPrice = ScaleRoundedShopPrice(rulePtr->price * effectiveMult);
            } else {
                finalPrice = std::clamp(rulePtr->price, 1.0, kMaxShopPrice);
            }

            if (useRussian && !rulePtr->tagline_ru.empty()) {
                tagline = rulePtr->tagline_ru;
            } else if (!rulePtr->tagline_en.empty()) {
                tagline = rulePtr->tagline_en;
            } else {
                tagline = item.display_name;
            }
            ++out.explicit_count;
        } else {
            if (!cfg.settings.auto_price_unlisted) {
                continue;
            }
            std::string itemToml;
            if (unlistedTomlMap) {
                auto mapIt = unlistedTomlMap->find(item.id);
                if (mapIt != unlistedTomlMap->end()) {
                    itemToml = mapIt->second;
                }
            }
            const double basePrice = EstimatePriceFromItemToml(itemToml, item.cat, cfg.settings);
            if (!std::isfinite(basePrice) || basePrice <= 0.0) {
                ++out.skipped_free_count;
                continue;
            }
            finalPrice = ScaleRoundedShopPrice(basePrice * effectiveMult);

            if (rulePtr && useRussian && !rulePtr->tagline_ru.empty()) {
                tagline = rulePtr->tagline_ru;
            } else if (rulePtr && !rulePtr->tagline_en.empty()) {
                tagline = rulePtr->tagline_en;
            } else if (item.cat == 1) {
                tagline = useRussian ? "Модовое навесное (автоцена)." : "Modded attachment (auto-priced).";
            } else if (item.cat == 2) {
                tagline = useRussian ? "Модовый прицеп (автоцена)." : "Modded trailer (auto-priced).";
            } else {
                tagline = useRussian ? "Модовая техника (автоцена)." : "Modded vehicle (auto-priced).";
            }
            AutoPricedItemInfo apInfo{};
            apInfo.id = item.id;
            apInfo.display_name = item.display_name.empty() ? item.id : item.display_name;
            apInfo.cat = item.cat;
            apInfo.unscaled_base = basePrice;
            apInfo.final_price = finalPrice;
            out.auto_priced_items.push_back(std::move(apInfo));
            ++out.auto_priced_count;
        }

        if (!out.toml_text.empty()) {
            out.toml_text.push_back('\n');
        }
        out.toml_text.push_back('[');
        out.toml_text.append(item.id);
        out.toml_text.append("]\nprice = ");
        out.toml_text.append(FormatTomlPrice(finalPrice));
        out.toml_text.append("\ntagline = \"");
        out.toml_text.append(EscapeTomlString(tagline));
        out.toml_text.append("\"\n");
    }

    return out;
}

} // namespace dtme
