#include "ledger.h"
#include "config.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <string_view>

namespace dtme::ledger {
namespace {

constexpr uint64_t kMaxLedgerBytes = 512ull * 1024ull;
constexpr double kMaxLedgerPrice = 100000000.0;
constexpr double kMaxSellRefundPercent = 95.0;
constexpr double kMaxTestDriveFeePercent = 50.0;
constexpr int kLedgerVersion = 1;

constexpr std::array<uint32_t, 64> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline uint32_t Rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

class Sha256Context {
public:
    Sha256Context() {
        Reset();
    }

    void Reset() {
        state_[0] = 0x6a09e667u;
        state_[1] = 0xbb67ae85u;
        state_[2] = 0x3c6ef372u;
        state_[3] = 0xa54ff53au;
        state_[4] = 0x510e527fu;
        state_[5] = 0x9b05688cu;
        state_[6] = 0x1f83d9abu;
        state_[7] = 0x5be0cd19u;
        bitLen_ = 0;
        bufLen_ = 0;
    }

    void Update(const uint8_t* data, size_t len) {
        if (!data || len == 0) {
            return;
        }
        size_t offset = 0;
        if (bufLen_ > 0) {
            const size_t take = (std::min)(len, static_cast<size_t>(64u - bufLen_));
            std::memcpy(buf_.data() + bufLen_, data, take);
            bufLen_ += take;
            offset += take;
            if (bufLen_ == 64u) {
                Compress(buf_.data());
                bitLen_ += 512ull;
                bufLen_ = 0;
            }
        }
        while (offset + 64u <= len) {
            Compress(data + offset);
            bitLen_ += 512ull;
            offset += 64u;
        }
        if (offset < len) {
            const size_t rem = len - offset;
            std::memcpy(buf_.data(), data + offset, rem);
            bufLen_ = rem;
        }
    }

    std::array<uint8_t, 32> Finalize() {
        const uint64_t totalBits = bitLen_ + static_cast<uint64_t>(bufLen_) * 8ull;

        buf_[bufLen_++] = 0x80u;
        if (bufLen_ > 56u) {
            std::memset(buf_.data() + bufLen_, 0, 64u - bufLen_);
            Compress(buf_.data());
            bufLen_ = 0;
        }
        std::memset(buf_.data() + bufLen_, 0, 56u - bufLen_);
        for (int i = 0; i < 8; ++i) {
            buf_[56u + static_cast<size_t>(i)] = static_cast<uint8_t>((totalBits >> (56 - i * 8)) & 0xFFull);
        }
        Compress(buf_.data());

        std::array<uint8_t, 32> digest{};
        for (size_t i = 0; i < 8u; ++i) {
            digest[i * 4u + 0u] = static_cast<uint8_t>((state_[i] >> 24) & 0xFFu);
            digest[i * 4u + 1u] = static_cast<uint8_t>((state_[i] >> 16) & 0xFFu);
            digest[i * 4u + 2u] = static_cast<uint8_t>((state_[i] >> 8) & 0xFFu);
            digest[i * 4u + 3u] = static_cast<uint8_t>(state_[i] & 0xFFu);
        }
        return digest;
    }

private:
    void Compress(const uint8_t block[64]) {
        uint32_t w[64]{};
        for (size_t i = 0; i < 16u; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4u + 0u]) << 24) |
                   (static_cast<uint32_t>(block[i * 4u + 1u]) << 16) |
                   (static_cast<uint32_t>(block[i * 4u + 2u]) << 8) |
                   static_cast<uint32_t>(block[i * 4u + 3u]);
        }
        for (size_t i = 16u; i < 64u; ++i) {
            const uint32_t s0 = Rotr32(w[i - 15u], 7u) ^ Rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
            const uint32_t s1 = Rotr32(w[i - 2u], 17u) ^ Rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10);
            w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
        }

        uint32_t a = state_[0];
        uint32_t b = state_[1];
        uint32_t c = state_[2];
        uint32_t d = state_[3];
        uint32_t e = state_[4];
        uint32_t f = state_[5];
        uint32_t g = state_[6];
        uint32_t h = state_[7];

        for (size_t i = 0; i < 64u; ++i) {
            const uint32_t S1 = Rotr32(e, 6u) ^ Rotr32(e, 11u) ^ Rotr32(e, 25u);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
            const uint32_t S0 = Rotr32(a, 2u) ^ Rotr32(a, 13u) ^ Rotr32(a, 22u);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    uint32_t state_[8]{};
    uint64_t bitLen_ = 0;
    std::array<uint8_t, 64> buf_{};
    size_t bufLen_ = 0;
};

std::string BytesToLowerHex(const uint8_t* bytes, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2u);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(bytes[i] >> 4) & 0xFu]);
        out.push_back(kHex[bytes[i] & 0xFu]);
    }
    return out;
}

bool HexToBytes(std::string_view hex, uint8_t* out, size_t outLen) {
    if (hex.size() != outLen * 2u) {
        return false;
    }
    auto nibble = [](char c, uint8_t& val) -> bool {
        if (c >= '0' && c <= '9') {
            val = static_cast<uint8_t>(c - '0');
            return true;
        }
        if (c >= 'a' && c <= 'f') {
            val = static_cast<uint8_t>(10 + (c - 'a'));
            return true;
        }
        if (c >= 'A' && c <= 'F') {
            val = static_cast<uint8_t>(10 + (c - 'A'));
            return true;
        }
        return false;
    };
    for (size_t i = 0; i < outLen; ++i) {
        uint8_t hi = 0;
        uint8_t lo = 0;
        if (!nibble(hex[i * 2u], hi) || !nibble(hex[i * 2u + 1u], lo)) {
            return false;
        }
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool ConstantTimeEqual32(const std::array<uint8_t, 32>& a, const std::array<uint8_t, 32>& b) {
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < 32u; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0u;
}

bool WideToUtf8(const std::wstring& w, std::string& out) {
    out.clear();
    if (w.empty()) {
        return true;
    }
    if (w.size() > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    const int srcLen = static_cast<int>(w.size());
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), srcLen, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return false;
    }
    out.resize(static_cast<size_t>(needed));
    const int written = WideCharToMultiByte(CP_UTF8, 0, w.data(), srcLen, out.data(), needed, nullptr, nullptr);
    if (written <= 0) {
        out.clear();
        return false;
    }
    out.resize(static_cast<size_t>(written));
    return true;
}

std::string CanonicalizePlayerDir(const std::wstring& playerDir) {
    std::string utf8;
    if (!WideToUtf8(playerDir, utf8)) {
        return {};
    }
    for (char& c : utf8) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    while (!utf8.empty() && utf8.back() == '/') {
        utf8.pop_back();
    }
    return utf8;
}

std::wstring JoinPath(const std::wstring& dir, const std::wstring& child) {
    if (dir.empty()) {
        return child;
    }
    if (child.empty()) {
        return dir;
    }
    const wchar_t last = dir.back();
    if (last == L'\\' || last == L'/') {
        return dir + child;
    }
    return dir + L"\\" + child;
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
                return std::string(line.substr(0, i));
            }
        }
    }
    return std::string(line);
}

bool ParseSimpleQuotedString(std::string_view raw, std::string& out) {
    if (raw.size() < 2) {
        return false;
    }
    if ((raw.front() == '"' && raw.back() == '"') || (raw.front() == '\'' && raw.back() == '\'')) {
        const char quote = raw.front();
        std::string_view inner = raw.substr(1, raw.size() - 2);
        if (inner.find(quote) != std::string_view::npos || inner.find('\\') != std::string_view::npos) {
            return false;
        }
        out.assign(inner);
        return true;
    }
    return false;
}

bool ParseStrictDouble(std::string_view raw, double& out) {
    if (raw.empty()) {
        return false;
    }
    for (char c : raw) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    std::string copy(raw);
    errno = 0;
    char* endPtr = nullptr;
    const double val = std::strtod(copy.c_str(), &endPtr);
    if (endPtr != copy.c_str() + copy.size() || errno == ERANGE || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

bool ParseStrictInt(std::string_view raw, int& out) {
    if (raw.empty()) {
        return false;
    }
    for (char c : raw) {
        if (!std::isdigit(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    std::string copy(raw);
    errno = 0;
    char* endPtr = nullptr;
    const long val = std::strtol(copy.c_str(), &endPtr, 10);
    if (endPtr != copy.c_str() + copy.size() || errno == ERANGE ||
        val < std::numeric_limits<int>::min() || val > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(val);
    return true;
}

std::string FormatPrice2dp(double price) {
    if (!std::isfinite(price) || price < 0.0) {
        price = 0.0;
    } else if (price > kMaxLedgerPrice) {
        price = kMaxLedgerPrice;
    }
    char buf[64]{};
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.2f", price);
    return std::string(buf);
}

std::string BuildCanonicalPayload(
    int version,
    const std::string& profileTag,
    const std::map<std::string, double>& entries
) {
    std::string payload;
    payload.reserve(64 + entries.size() * 48);
    payload.append(std::to_string(version));
    payload.push_back('\n');
    payload.append(profileTag);
    payload.push_back('\n');
    for (const auto& kv : entries) {
        payload.append(kv.first);
        payload.push_back('=');
        payload.append(FormatPrice2dp(kv.second));
        payload.push_back('\n');
    }
    return payload;
}

void DeriveProfileCredentials(
    const std::string& canonicalDir,
    std::string& outProfileTag,
    std::array<uint8_t, 32>& outHmacKey
) {
    const std::string tagInput = "DTME-PROFILE-TAG-v1:" + canonicalDir;
    const std::array<uint8_t, 32> tagHash = Sha256(
        reinterpret_cast<const uint8_t*>(tagInput.data()),
        tagInput.size()
    );
    outProfileTag = BytesToLowerHex(tagHash.data(), 8u);

    const std::string keyInput =
        "DTME-LEDGER-HMAC-KEY-v1:9f3c7a2e4b8d1065e1a94c07b2f8d31e:" + canonicalDir;
    outHmacKey = Sha256(
        reinterpret_cast<const uint8_t*>(keyInput.data()),
        keyInput.size()
    );
}

enum class ReadLedgerResult {
    Ok,
    NotFound,
    TooLarge,
    Error,
};

ReadLedgerResult ReadLedgerFile(const std::wstring& path, std::string& out) {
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
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            return ReadLedgerResult::NotFound;
        }
        return ReadLedgerResult::Error;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(h, &fileSize) || fileSize.QuadPart < 0) {
        CloseHandle(h);
        return ReadLedgerResult::Error;
    }
    if (static_cast<uint64_t>(fileSize.QuadPart) > kMaxLedgerBytes) {
        CloseHandle(h);
        return ReadLedgerResult::TooLarge;
    }

    out.reserve(static_cast<size_t>(fileSize.QuadPart));
    char buf[16384];
    uint64_t totalRead = 0;
    ReadLedgerResult res = ReadLedgerResult::Ok;
    for (;;) {
        DWORD bytesRead = 0;
        if (!ReadFile(h, buf, sizeof(buf), &bytesRead, nullptr)) {
            res = ReadLedgerResult::Error;
            break;
        }
        if (bytesRead == 0) {
            break;
        }
        totalRead += static_cast<uint64_t>(bytesRead);
        if (totalRead > kMaxLedgerBytes) {
            res = ReadLedgerResult::TooLarge;
            break;
        }
        out.append(buf, static_cast<size_t>(bytesRead));
    }

    CloseHandle(h);
    if (res != ReadLedgerResult::Ok) {
        out.clear();
    }
    return res;
}

} // namespace

std::array<uint8_t, 32> Sha256(const uint8_t* data, size_t len) {
    Sha256Context ctx;
    ctx.Update(data, len);
    return ctx.Finalize();
}

std::array<uint8_t, 32> HmacSha256(
    const uint8_t* key,
    size_t keyLen,
    const uint8_t* data,
    size_t dataLen
) {
    std::array<uint8_t, 64> blockKey{};
    if (key && keyLen > 0) {
        if (keyLen > 64u) {
            const std::array<uint8_t, 32> hashed = Sha256(key, keyLen);
            std::memcpy(blockKey.data(), hashed.data(), hashed.size());
        } else {
            std::memcpy(blockKey.data(), key, keyLen);
        }
    }

    std::array<uint8_t, 64> ipad{};
    std::array<uint8_t, 64> opad{};
    for (size_t i = 0; i < 64u; ++i) {
        ipad[i] = static_cast<uint8_t>(blockKey[i] ^ 0x36u);
        opad[i] = static_cast<uint8_t>(blockKey[i] ^ 0x5Cu);
    }

    Sha256Context inner;
    inner.Update(ipad.data(), ipad.size());
    inner.Update(data, dataLen);
    const std::array<uint8_t, 32> innerDigest = inner.Finalize();

    Sha256Context outer;
    outer.Update(opad.data(), opad.size());
    outer.Update(innerDigest.data(), innerDigest.size());
    return outer.Finalize();
}

SellRefundCalc ComputeSellRefund(
    bool hasLedgerPrice,
    double ledgerPaidPrice,
    double currentShopPrice,
    double unscaledBasePrice,
    double refundPercent,
    bool isMultiplayer
) {
    SellRefundCalc res{};
    if (!std::isfinite(currentShopPrice) || currentShopPrice <= 0.0 ||
        !std::isfinite(refundPercent) || refundPercent <= 0.0) {
        return res;
    }

    const double pct = std::clamp(refundPercent, 0.0, kMaxSellRefundPercent);
    double basis = 0.0;
    bool usedLedger = false;

    if (hasLedgerPrice && std::isfinite(ledgerPaidPrice) && ledgerPaidPrice > 0.0) {
        basis = (std::min)(ledgerPaidPrice, kMaxLedgerPrice);
        if (isMultiplayer) {
            basis = (std::min)(basis, currentShopPrice);
        }
        usedLedger = true;
    } else {
        basis = (std::isfinite(unscaledBasePrice) && unscaledBasePrice > 0.0)
            ? (std::min)(currentShopPrice, unscaledBasePrice)
            : currentShopPrice;
        basis = (std::min)(basis, kMaxLedgerPrice);
        usedLedger = false;
    }

    // Divide last: 100 * (29 / 100.0) falls just below 29 in binary64.
    double refund = std::floor((basis * pct) / 100.0);
    if (basis >= 2.0 && refund >= basis) {
        refund = basis - 1.0;
    }
    if (!std::isfinite(refund) || refund < 1.0) {
        res.allowed = false;
        return res;
    }

    res.allowed = true;
    res.basis_price = basis;
    res.refund_amount = refund;
    res.used_ledger = usedLedger;
    return res;
}

double ComputeTestDriveFee(double currentShopPrice, double feePercent) {
    if (!std::isfinite(currentShopPrice) || currentShopPrice <= 0.0 ||
        !std::isfinite(feePercent) || feePercent <= 0.0) {
        return 0.0;
    }
    const double pct = std::clamp(feePercent, 0.0, kMaxTestDriveFeePercent);
    const double raw = (currentShopPrice * pct) / 100.0;
    return std::clamp((std::max)(1.0, std::round(raw)), 1.0, kMaxLedgerPrice);
}

double ChargeTestDriveFee(double* balance, double requested) {
    if (!balance || !std::isfinite(*balance) || *balance <= 0.0 ||
        !std::isfinite(requested) || requested <= 0.0) {
        return 0.0;
    }
    const double before = *balance;
    *balance = (std::max)(0.0, before - requested);
    return (std::min)(requested, before - *balance);
}

bool PurchaseLedger::Load(const std::wstring& playerDir) {
    entries_.clear();
    profile_tag_.clear();
    hmac_key_.fill(0);
    player_dir_.clear();
    loaded_ = false;
    tampered_ = false;

    if (playerDir.empty()) {
        return false;
    }

    const std::string canonicalDir = CanonicalizePlayerDir(playerDir);
    if (canonicalDir.empty()) {
        return false;
    }

    player_dir_ = playerDir;
    DeriveProfileCredentials(canonicalDir, profile_tag_, hmac_key_);

    const std::wstring ledgerPath = JoinPath(player_dir_, L"mod_economy_ledger.toml");
    std::string content;
    const ReadLedgerResult readRes = ReadLedgerFile(ledgerPath, content);
    if (readRes == ReadLedgerResult::NotFound) {
        loaded_ = true;
        tampered_ = false;
        return true;
    }
    if (readRes == ReadLedgerResult::TooLarge) {
        loaded_ = true;
        tampered_ = true;
        return false;
    }
    if (readRes == ReadLedgerResult::Error) {
        loaded_ = false;
        tampered_ = false;
        return false;
    }

    loaded_ = true;

    std::string_view view(content);
    StripUtf8Bom(view);

    enum class Section {
        None,
        Meta,
        Entries,
    };

    Section section = Section::None;
    bool hasVersion = false;
    int parsedVersion = 0;
    bool hasProfileTag = false;
    std::string parsedProfileTag;
    bool hasMac = false;
    std::string parsedMacHex;
    std::map<std::string, double> parsedEntries;

    size_t pos = 0;
    while (pos <= view.size()) {
        const size_t nl = view.find('\n', pos);
        const std::string_view rawLine = (nl == std::string_view::npos)
            ? view.substr(pos)
            : view.substr(pos, nl - pos);
        const std::string line = Trim(StripInlineComment(rawLine));
        if (!line.empty()) {
            if (line.front() == '[') {
                if (line == "[meta]") {
                    section = Section::Meta;
                } else if (line == "[entries]") {
                    section = Section::Entries;
                } else {
                    tampered_ = true;
                    return false;
                }
            } else {
                const size_t eqPos = line.find('=');
                if (eqPos == std::string::npos) {
                    tampered_ = true;
                    return false;
                }
                const std::string key = Trim(std::string_view(line).substr(0, eqPos));
                const std::string val = Trim(std::string_view(line).substr(eqPos + 1));
                if (key.empty() || val.empty()) {
                    tampered_ = true;
                    return false;
                }

                if (section == Section::Meta) {
                    if (key == "version") {
                        if (hasVersion || !ParseStrictInt(val, parsedVersion)) {
                            tampered_ = true;
                            return false;
                        }
                        hasVersion = true;
                    } else if (key == "profile_tag") {
                        if (hasProfileTag || !ParseSimpleQuotedString(val, parsedProfileTag)) {
                            tampered_ = true;
                            return false;
                        }
                        hasProfileTag = true;
                    } else if (key == "mac") {
                        if (hasMac || !ParseSimpleQuotedString(val, parsedMacHex)) {
                            tampered_ = true;
                            return false;
                        }
                        hasMac = true;
                    } else {
                        tampered_ = true;
                        return false;
                    }
                } else if (section == Section::Entries) {
                    if (!IsValidItemId(key)) {
                        tampered_ = true;
                        return false;
                    }
                    double price = 0.0;
                    if (!ParseStrictDouble(val, price) || price <= 0.0 || price > kMaxLedgerPrice) {
                        tampered_ = true;
                        return false;
                    }
                    if (!parsedEntries.emplace(key, price).second) {
                        tampered_ = true;
                        return false;
                    }
                } else {
                    tampered_ = true;
                    return false;
                }
            }
        }

        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }

    if (!hasVersion || parsedVersion != kLedgerVersion ||
        !hasProfileTag || parsedProfileTag != profile_tag_ ||
        !hasMac) {
        tampered_ = true;
        return false;
    }

    std::array<uint8_t, 32> parsedMac{};
    if (!HexToBytes(parsedMacHex, parsedMac.data(), parsedMac.size())) {
        tampered_ = true;
        return false;
    }

    const std::string canonicalPayload = BuildCanonicalPayload(parsedVersion, parsedProfileTag, parsedEntries);
    const std::array<uint8_t, 32> expectedMac = HmacSha256(
        hmac_key_.data(),
        hmac_key_.size(),
        reinterpret_cast<const uint8_t*>(canonicalPayload.data()),
        canonicalPayload.size()
    );

    if (!ConstantTimeEqual32(parsedMac, expectedMac)) {
        tampered_ = true;
        return false;
    }

    entries_ = std::move(parsedEntries);
    tampered_ = false;
    return true;
}

bool PurchaseLedger::Save() const {
    if (!loaded_ || player_dir_.empty() || profile_tag_.empty()) {
        return false;
    }

    const std::string canonicalPayload = BuildCanonicalPayload(kLedgerVersion, profile_tag_, entries_);
    const std::array<uint8_t, 32> mac = HmacSha256(
        hmac_key_.data(),
        hmac_key_.size(),
        reinterpret_cast<const uint8_t*>(canonicalPayload.data()),
        canonicalPayload.size()
    );
    const std::string macHex = BytesToLowerHex(mac.data(), mac.size());

    std::string out;
    out.reserve(256 + entries_.size() * 48);
    out.append("# Dirt Town: Mod Economy - Purchase Ledger (do not edit manually)\n");
    out.append("[meta]\n");
    out.append("version = ");
    out.append(std::to_string(kLedgerVersion));
    out.append("\nprofile_tag = \"");
    out.append(profile_tag_);
    out.append("\"\nmac = \"");
    out.append(macHex);
    out.append("\"\n\n[entries]\n");
    for (const auto& kv : entries_) {
        out.append(kv.first);
        out.append(" = ");
        out.append(FormatPrice2dp(kv.second));
        out.push_back('\n');
    }

    const std::wstring tmpPath = JoinPath(player_dir_, L"mod_economy_ledger.toml.tmp");
    const std::wstring finalPath = JoinPath(player_dir_, L"mod_economy_ledger.toml");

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

    bool writeOk = true;
    size_t offset = 0;
    while (offset < out.size()) {
        const size_t remaining = out.size() - offset;
        const DWORD chunk = static_cast<DWORD>(
            (std::min)(remaining, static_cast<size_t>(std::numeric_limits<DWORD>::max()))
        );
        DWORD written = 0;
        if (!WriteFile(h, out.data() + offset, chunk, &written, nullptr) || written == 0) {
            writeOk = false;
            break;
        }
        offset += static_cast<size_t>(written);
    }

    if (writeOk && !FlushFileBuffers(h)) {
        writeOk = false;
    }
    CloseHandle(h);

    if (!writeOk) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    if (!MoveFileExW(
            tmpPath.c_str(),
            finalPath.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    tampered_ = false;
    return true;
}

void PurchaseLedger::RecordPurchase(const std::string& itemId, double paidPrice) {
    if (!IsValidItemId(itemId) || !std::isfinite(paidPrice) || paidPrice <= 0.0) {
        return;
    }
    double clamped = std::clamp(paidPrice, 1.0, kMaxLedgerPrice);
    clamped = std::round(clamped * 100.0) / 100.0;
    entries_[itemId] = clamped;
}

bool PurchaseLedger::TryGetPaidPrice(const std::string& itemId, double& outPaidPrice) const {
    auto it = entries_.find(itemId);
    if (it == entries_.end()) {
        return false;
    }
    outPaidPrice = it->second;
    return true;
}

bool PurchaseLedger::RemoveEntry(const std::string& itemId) {
    return entries_.erase(itemId) > 0;
}

bool PurchaseLedger::WasTampered() const {
    return tampered_;
}

bool PurchaseLedger::IsLoaded() const {
    return loaded_;
}

size_t PurchaseLedger::EntryCount() const {
    return entries_.size();
}

const std::wstring& PurchaseLedger::PlayerDir() const {
    return player_dir_;
}

} // namespace dtme::ledger
