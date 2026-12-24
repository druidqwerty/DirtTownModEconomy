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

std::string ExtractLanguageFromMachineSettings(const std::string& content) {
    std::string_view view(content);
    StripUtf8Bom(view);

    bool inTopLevel = true;
    size_t pos = 0;
    while (pos <= view.size()) {
        size_t nl = view.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        std::string line = Trim(StripInlineComment(rawLine));
        if (!line.empty()) {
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
    char buf[64]{};
    double rounded = std::round(price);
    if (std::isfinite(price) && std::fabs(price - rounded) < 1e-6) {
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
    for (char ch : s) {
        unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\b': out.append("\\b");  break;
            case '\f': out.append("\\f");  break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:
                if (c < 0x20u || c == 0x7Fu) {
                    out.append("\\u00");
                    out.push_back(kHex[(c >> 4) & 0xFu]);
                    out.push_back(kHex[c & 0xFu]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

bool ParseConfigToml(const std::string& content, Config& cfg, std::string* errOut) {
    if (errOut) {
        errOut->clear();
    }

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
                    (void)cfg.items[currentItemId];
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
                        cfg.settings.enabled = b;
                    } else if (key == "language") {
                        std::string s;
                        if (!ParseTomlString(val, s)) {
                            SetError(errOut, lineNum, "expected string for settings.language");
                            return false;
                        }
                        std::string lower = ToLowerAscii(Trim(s));
                        if (lower == "auto" || lower == "en" || lower == "ru") {
                            cfg.settings.language = std::move(lower);
                        } else {
                            cfg.settings.language = "auto";
                        }
                    } else if (key == "price_multiplier") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.price_multiplier");
                            return false;
                        }
                        if (!std::isfinite(d) || d <= 0.0) {
                            cfg.settings.price_multiplier = 1.0;
                        } else {
                            cfg.settings.price_multiplier = d;
                        }
                    } else if (key == "auto_price_unlisted") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.auto_price_unlisted");
                            return false;
                        }
                        cfg.settings.auto_price_unlisted = b;
                    } else if (key == "default_vehicle_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_vehicle_price");
                            return false;
                        }
                        if (std::isfinite(d) && d >= 0.0) {
                            cfg.settings.default_vehicle_price = d;
                        }
                    } else if (key == "default_trailer_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_trailer_price");
                            return false;
                        }
                        if (std::isfinite(d) && d >= 0.0) {
                            cfg.settings.default_trailer_price = d;
                        }
                    } else if (key == "default_attachment_price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for settings.default_attachment_price");
                            return false;
                        }
                        if (std::isfinite(d) && d >= 0.0) {
                            cfg.settings.default_attachment_price = d;
                        }
                    } else if (key == "debug_log") {
                        bool b = false;
                        if (!ParseTomlBool(val, b)) {
                            SetError(errOut, lineNum, "expected boolean for settings.debug_log");
                            return false;
                        }
                        cfg.settings.debug_log = b;
                    }
                } else if (section == SectionKind::Item) {
                    ItemPriceRule& rule = cfg.items[currentItemId];
                    if (key == "price") {
                        double d = 0.0;
                        if (!ParseTomlDouble(val, d)) {
                            SetError(errOut, lineNum, "expected number for price");
                            return false;
                        }
                        rule.price = d;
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

    if (!std::isfinite(cfg.settings.price_multiplier) || cfg.settings.price_multiplier <= 0.0) {
        cfg.settings.price_multiplier = 1.0;
    }
    return true;
}

bool LoadConfigFromDir(const std::wstring& dir, Config& cfg) {
    if (dir.empty()) {
        return false;
    }

    const std::wstring mainPath = JoinPath(dir, L"mod_shop_prices.toml");
    std::string content;
    if (ReadFileUtf8(mainPath, kMaxConfigBytes, content)) {
        std::string err;
        if (ParseConfigToml(content, cfg, &err)) {
            cfg.loaded_from_file = true;
            cfg.primary_path = mainPath;
        } else {
            log::Warn("Failed to parse mod_shop_prices.toml: %s", err.c_str());
        }
    }

    const std::wstring localPath = JoinPath(dir, L"mod_shop_prices.local.toml");
    std::string localContent;
    if (ReadFileUtf8(localPath, kMaxConfigBytes, localContent)) {
        std::string err;
        if (ParseConfigToml(localContent, cfg, &err)) {
            if (!cfg.loaded_from_file) {
                cfg.loaded_from_file = true;
                cfg.primary_path = localPath;
            }
            log::Info("Applied local override mod_shop_prices.local.toml");
        } else {
            log::Warn("Failed to parse mod_shop_prices.local.toml: %s", err.c_str());
        }
    }

    return cfg.loaded_from_file;
}

bool ShouldUseRussian(const Settings& settings) {
    const std::string lang = ToLowerAscii(Trim(settings.language));
    if (lang == "ru") {
        return true;
    }
    if (lang == "en") {
        return false;
    }

    std::wstring appData;
    if (GetEnvVarW(L"APPDATA", appData)) {
        const std::wstring dtRoot = JoinPath(appData, L"Dirt Town");
        const std::vector<std::wstring> profileDirs = ListSubdirectories(dtRoot);
        for (const std::wstring& profileDir : profileDirs) {
            const std::wstring machineToml = JoinPath(profileDir, L"settings.machine.toml");
            std::string content;
            if (!ReadFileUtf8(machineToml, kMaxSettingsBytes, content)) {
                continue;
            }
            const std::string machineLang = ExtractLanguageFromMachineSettings(content);
            if (machineLang == "ru") {
                return true;
            }
            if (machineLang == "en") {
                return false;
            }
        }
    }

    return (GetUserDefaultUILanguage() & 0x3FFu) == 0x19u; // LANG_RUSSIAN
}

double RoundBalancedPrice(double raw) {
    if (!std::isfinite(raw) || raw < 250.0) {
        return 250.0;
    }
    if (raw < 1000.0) {
        double rounded = std::round(raw / 50.0) * 50.0;
        return rounded < 250.0 ? 250.0 : rounded;
    }
    if (raw < 25000.0) {
        return std::round(raw / 500.0) * 500.0;
    }
    if (raw < 100000.0) {
        return std::round(raw / 1000.0) * 1000.0;
    }
    return std::round(raw / 5000.0) * 5000.0;
}

double EstimatePriceFromItemToml(const std::string& itemTomlText, uint8_t cat, const Settings& settings) {
    if (itemTomlText.empty()) {
        if (cat == 1) {
            return RoundBalancedPrice(settings.default_attachment_price);
        }
        if (cat == 2) {
            return RoundBalancedPrice(settings.default_trailer_price);
        }
        return RoundBalancedPrice(settings.default_vehicle_price);
    }

    std::string_view view(itemTomlText);
    StripUtf8Bom(view);

    double totalMass = 0.0;
    double maxPowerW = 0.0;
    double maxTorque = 0.0;
    double maxYield = 0.0;
    bool hasJaw = false;
    bool hasBelt = false;
    bool hasContainer = false;
    bool hasWinch = false;
    bool hasScreen = false;
    size_t ramCount = 0;

    std::string currentSection;
    size_t pos = 0;
    while (pos <= view.size()) {
        size_t nl = view.find('\n', pos);
        std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);

        std::string line = Trim(StripInlineComment(rawLine));
        if (!line.empty()) {
            if (line.front() == '[') {
                std::string secName;
                if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                    secName = Trim(std::string_view(line).substr(2, line.size() - 4));
                } else if (line.size() >= 3 && line.back() == ']') {
                    secName = Trim(std::string_view(line).substr(1, line.size() - 2));
                }
                currentSection = ToLowerAscii(secName);
                if (currentSection == "jaw") {
                    hasJaw = true;
                } else if (currentSection == "belt") {
                    hasBelt = true;
                } else if (currentSection == "container") {
                    hasContainer = true;
                } else if (currentSection == "winch") {
                    hasWinch = true;
                } else if (currentSection == "screen") {
                    hasScreen = true;
                } else if (currentSection == "ram") {
                    ++ramCount;
                }
            } else {
                std::string key;
                std::string val;
                if (SplitKeyValue(line, key, val)) {
                    const std::string keyLower = ToLowerAscii(key);
                    double num = 0.0;
                    if (currentSection == "body" && keyLower == "mass") {
                        if (ParseTomlDouble(val, num) && num > 0.0) {
                            totalMass += num;
                        }
                    } else if ((currentSection == "engine" && keyLower == "power") || keyLower == "engine.power") {
                        if (ParseTomlDouble(val, num) && num > maxPowerW) {
                            maxPowerW = num;
                        }
                    } else if (keyLower == "engine_torque") {
                        if (ParseTomlDouble(val, num) && num > maxTorque) {
                            maxTorque = num;
                        }
                    } else if (currentSection == "jaw" && keyLower == "yield") {
                        if (ParseTomlDouble(val, num) && num > maxYield) {
                            maxYield = num;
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

    double raw = 0.0;
    if (cat == 1) {
        raw = 3500.0 + totalMass * 3.0 + static_cast<double>(ramCount) * 6000.0 + (hasJaw ? 12000.0 : 0.0);
        raw = (std::max)(750.0, (std::min)(120000.0, raw));
    } else if (cat == 2) {
        raw = 15000.0 + totalMass * 1.5 + (hasContainer ? 12000.0 : 0.0);
        raw = (std::max)(8000.0, (std::min)(250000.0, raw));
    } else {
        const double kw = maxPowerW / 1000.0;
        const double jawFactor = maxYield > 2.0 ? maxYield : 1.5;
        raw = 45000.0 +
              totalMass * 4.2 +
              kw * 140.0 +
              maxTorque * 18.0 +
              (hasJaw ? 90000.0 * jawFactor : 0.0) +
              (hasBelt ? 60000.0 : 0.0) +
              (hasWinch ? 30000.0 : 0.0) +
              (hasScreen ? 10000.0 : 0.0);
        raw = (std::max)(8000.0, (std::min)(2500000.0, raw));
    }

    return RoundBalancedPrice(raw);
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

    const std::wstring dtRoot = JoinPath(appData, L"Dirt Town");
    const std::vector<std::wstring> profileDirs = ListSubdirectories(dtRoot);

    for (const std::wstring& profileDir : profileDirs) {
        const wchar_t* subRoots[2] = {L"mods", L"workshop-mods"};
        for (const wchar_t* subRoot : subRoots) {
            const std::wstring modsRoot = JoinPath(profileDir, subRoot);
            const std::vector<std::wstring> modDirs = ListSubdirectories(modsRoot);

            for (const std::wstring& modDir : modDirs) {
                const std::wstring modTomlPath = JoinPath(modDir, L"mod.toml");
                std::string modToml;
                if (!ReadFileUtf8(modTomlPath, kMaxModFileBytes, modToml)) {
                    continue;
                }

                std::string_view view(modToml);
                StripUtf8Bom(view);

                bool inItem = false;
                std::string itemId;
                std::string itemFile;

                auto flushItem = [&]() {
                    if (!inItem) {
                        return;
                    }
                    if (!itemId.empty() && !itemFile.empty() &&
                        wanted.find(itemId) != wanted.end() &&
                        result.find(itemId) == result.end() &&
                        IsSafeRelativeFilePath(itemFile)) {
                        std::string normalized = itemFile;
                        std::replace(normalized.begin(), normalized.end(), '/', '\\');
                        std::wstring wideRel;
                        if (Utf8ToWide(normalized, wideRel)) {
                            const std::wstring itemPath = JoinPath(modDir, wideRel);
                            std::string itemText;
                            if (ReadFileUtf8(itemPath, kMaxModFileBytes, itemText)) {
                                result.emplace(itemId, std::move(itemText));
                            }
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

                    std::string line = Trim(StripInlineComment(rawLine));
                    if (!line.empty()) {
                        if (line.front() == '[') {
                            flushItem();
                            if (line.size() >= 4 && line[1] == '[' && line[line.size() - 2] == ']' && line.back() == ']') {
                                std::string sec = ToLowerAscii(Trim(std::string_view(line).substr(2, line.size() - 4)));
                                inItem = (sec == "item");
                            } else {
                                inItem = false;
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

                if (result.size() == wanted.size()) {
                    return result;
                }
            }
        }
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
        ? cfg.settings.price_multiplier
        : 1.0;

    for (const StationItemInfo& item : modItems) {
        if (!IsValidItemId(item.id)) {
            continue;
        }

        double finalPrice = 0.0;
        std::string tagline;

        auto it = cfg.items.find(item.id);
        if (it != cfg.items.end()) {
            const ItemPriceRule& rule = it->second;
            if (rule.free || rule.price <= 0.0) {
                ++out.skipped_free_count;
                continue;
            }
            finalPrice = (mult != 1.0) ? RoundBalancedPrice(rule.price * mult) : rule.price;
            if (!std::isfinite(finalPrice) || finalPrice < 1.0) {
                finalPrice = 1.0;
            }
            if (useRussian && !rule.tagline_ru.empty()) {
                tagline = rule.tagline_ru;
            } else if (!rule.tagline_en.empty()) {
                tagline = rule.tagline_en;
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
            finalPrice = RoundBalancedPrice(basePrice * mult);
            if (!std::isfinite(finalPrice) || finalPrice < 1.0) {
                finalPrice = 1.0;
            }
            if (item.cat == 1) {
                tagline = useRussian ? "Модовое навесное (автоцена)." : "Modded attachment (auto-priced).";
            } else if (item.cat == 2) {
                tagline = useRussian ? "Модовый прицеп (автоцена)." : "Modded trailer (auto-priced).";
            } else {
                tagline = useRussian ? "Модовая техника (автоцена)." : "Modded vehicle (auto-priced).";
            }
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
