#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

namespace dtme::log {
namespace {

CRITICAL_SECTION g_cs{};
INIT_ONCE g_csOnce = INIT_ONCE_STATIC_INIT;
std::atomic<bool> g_acceptingLogs{false};
std::atomic<bool> g_debugEnabled{false};
HANDLE g_file = INVALID_HANDLE_VALUE;

BOOL CALLBACK InitCriticalSectionOnce(PINIT_ONCE /*initOnce*/, PVOID /*param*/, PVOID* /*context*/) {
    InitializeCriticalSection(&g_cs);
    return TRUE;
}

void EnsureCriticalSection() {
    InitOnceExecuteOnce(&g_csOnce, InitCriticalSectionOnce, nullptr, nullptr);
}

void EnsureParentDirectories(const std::wstring& filePath) {
    size_t lastSep = filePath.find_last_of(L"\\/");
    if (lastSep == std::wstring::npos || lastSep == 0) {
        return;
    }

    std::wstring dir = filePath.substr(0, lastSep);
    if (dir.empty()) {
        return;
    }

    for (size_t i = 0; i < dir.size(); ++i) {
        if ((dir[i] == L'\\' || dir[i] == L'/') && i > 0) {
            if (i == 2 && dir[1] == L':') {
                continue;
            }
            if (i <= 2 && dir[0] == L'\\' && dir[1] == L'\\') {
                continue;
            }
            wchar_t saved = dir[i];
            dir[i] = L'\0';
            CreateDirectoryW(dir.c_str(), nullptr);
            dir[i] = saved;
        }
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

void WriteAllLocked(const char* data, size_t len) {
    if (g_file == INVALID_HANDLE_VALUE || !data || len == 0) {
        return;
    }
    size_t offset = 0;
    while (offset < len) {
        size_t remaining = len - offset;
        DWORD chunk = remaining > static_cast<size_t>(MAXDWORD)
            ? MAXDWORD
            : static_cast<DWORD>(remaining);
        DWORD written = 0;
        if (!WriteFile(g_file, data + offset, chunk, &written, nullptr) || written == 0) {
            break;
        }
        offset += static_cast<size_t>(written);
    }
}

void WriteV(const char* level, const char* fmt, va_list args) {
    if (!g_acceptingLogs.load(std::memory_order_acquire) || !fmt) {
        return;
    }

    EnsureCriticalSection();

    const char* safeLevel = (level && level[0] != '\0') ? level : "INFO";

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char header[64]{};
    int hdrLen = _snprintf_s(
        header,
        sizeof(header),
        _TRUNCATE,
        "[%02u:%02u:%02u.%03u] [%-5.5s] ",
        static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute),
        static_cast<unsigned>(st.wSecond),
        static_cast<unsigned>(st.wMilliseconds),
        safeLevel
    );
    if (hdrLen < 0) {
        hdrLen = 0;
    }

    char msg[2048]{};
    int msgLen = _vsnprintf_s(msg, sizeof(msg), _TRUNCATE, fmt, args);
    const bool truncated = (msgLen < 0);
    if (truncated) {
        msgLen = static_cast<int>(std::strlen(msg));
    }

    static constexpr char kTruncatedMarker[] = "...[truncated]";
    constexpr size_t kTruncatedMarkerLen = sizeof(kTruncatedMarker) - 1;

    std::string line;
    line.reserve(
        static_cast<size_t>(hdrLen) +
        static_cast<size_t>(msgLen) +
        (truncated ? kTruncatedMarkerLen : 0u) +
        2u
    );
    line.append(header, static_cast<size_t>(hdrLen));
    line.append(msg, static_cast<size_t>(msgLen));
    if (truncated) {
        line.append(kTruncatedMarker, kTruncatedMarkerLen);
    }
    line.push_back('\n');

    const bool flushNow = (std::strcmp(safeLevel, "DEBUG") != 0);

    EnterCriticalSection(&g_cs);
    if (g_acceptingLogs.load(std::memory_order_relaxed) && g_file != INVALID_HANDLE_VALUE) {
        WriteAllLocked(line.data(), line.size());
        if (flushNow) {
            FlushFileBuffers(g_file);
        }
    }
    LeaveCriticalSection(&g_cs);
}

} // namespace

void Init(const std::wstring& logPath) {
    EnsureCriticalSection();

    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    if (!logPath.empty()) {
        EnsureParentDirectories(logPath);
        g_file = CreateFileW(
            logPath.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
    }
    const bool ready = (g_file != INVALID_HANDLE_VALUE);
    g_acceptingLogs.store(ready, std::memory_order_release);
    LeaveCriticalSection(&g_cs);

    if (ready) {
        Info("Logger initialized (pid=%lu)", static_cast<unsigned long>(GetCurrentProcessId()));
    }
}

void SetDebugEnabled(bool enabled) {
    g_debugEnabled.store(enabled, std::memory_order_relaxed);
}

void Write(const char* level, const char* fmt, ...) {
    if (!fmt) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    WriteV(level, fmt, args);
    va_end(args);
}

void Info(const char* fmt, ...) {
    if (!fmt) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    WriteV("INFO", fmt, args);
    va_end(args);
}

void Warn(const char* fmt, ...) {
    if (!fmt) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    WriteV("WARN", fmt, args);
    va_end(args);
}

void Error(const char* fmt, ...) {
    if (!fmt) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    WriteV("ERROR", fmt, args);
    va_end(args);
}

void Debug(const char* fmt, ...) {
    if (!fmt || !g_debugEnabled.load(std::memory_order_relaxed)) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    WriteV("DEBUG", fmt, args);
    va_end(args);
}

void Shutdown(bool processTerminating) {
    if (!g_acceptingLogs.load(std::memory_order_acquire)) {
        return;
    }

    EnsureCriticalSection();

    if (processTerminating) {
        g_acceptingLogs.store(false, std::memory_order_release);
        if (TryEnterCriticalSection(&g_cs)) {
            if (g_file != INVALID_HANDLE_VALUE) {
                FlushFileBuffers(g_file);
                CloseHandle(g_file);
                g_file = INVALID_HANDLE_VALUE;
            }
            LeaveCriticalSection(&g_cs);
        }
        return;
    }

    Info("Logger shutdown");

    EnterCriticalSection(&g_cs);
    g_acceptingLogs.store(false, std::memory_order_release);
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    LeaveCriticalSection(&g_cs);
}

} // namespace dtme::log
