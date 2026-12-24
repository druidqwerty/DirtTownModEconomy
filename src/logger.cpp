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
std::atomic<bool> g_csReady{false};
std::atomic<bool> g_debugEnabled{false};
HANDLE g_file = INVALID_HANDLE_VALUE;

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
    if (!g_csReady.load(std::memory_order_acquire) || !fmt) {
        return;
    }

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
    if (msgLen < 0) {
        msgLen = static_cast<int>(std::strlen(msg));
    }

    std::string line;
    line.reserve(static_cast<size_t>(hdrLen) + static_cast<size_t>(msgLen) + 2);
    line.append(header, static_cast<size_t>(hdrLen));
    line.append(msg, static_cast<size_t>(msgLen));
    line.push_back('\n');

    const bool flushNow = (std::strcmp(safeLevel, "ERROR") == 0);

    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) {
        WriteAllLocked(line.data(), line.size());
        if (flushNow) {
            FlushFileBuffers(g_file);
        }
    }
    LeaveCriticalSection(&g_cs);
}

} // namespace

void Init(const std::wstring& logPath) {
    static LONG s_initGuard = 0;
    while (!g_csReady.load(std::memory_order_acquire)) {
        if (InterlockedCompareExchange(&s_initGuard, 1, 0) == 0) {
            if (!g_csReady.load(std::memory_order_relaxed)) {
                InitializeCriticalSection(&g_cs);
                g_csReady.store(true, std::memory_order_release);
            }
            InterlockedExchange(&s_initGuard, 0);
            break;
        }
        Sleep(0);
    }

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
    LeaveCriticalSection(&g_cs);

    Info("Logger initialized (pid=%lu)", static_cast<unsigned long>(GetCurrentProcessId()));

    EnterCriticalSection(&g_cs);
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
    }
    LeaveCriticalSection(&g_cs);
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
    if (!g_csReady.load(std::memory_order_acquire)) {
        return;
    }

    if (processTerminating) {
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
    if (g_file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_file);
        CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }
    LeaveCriticalSection(&g_cs);

    g_csReady.store(false, std::memory_order_release);
    DeleteCriticalSection(&g_cs);
}

} // namespace dtme::log
