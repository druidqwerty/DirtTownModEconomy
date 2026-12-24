#include "hooks.h"
#include "logger.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <cwchar>
#include <string>

namespace {

bool g_started = false;
std::atomic<bool> g_stopping{false};

bool IsTargetGameProcess() {
    wchar_t exePath[1024]{};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
    if (len == 0 || len >= static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0]))) {
        return false;
    }

    const wchar_t* base = exePath;
    for (const wchar_t* p = exePath; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            base = p + 1;
        }
    }
    return _wcsicmp(base, L"dirttown.exe") == 0;
}

std::wstring GetModuleDirectory(HMODULE hModule) {
    std::wstring path(512, L'\0');
    for (;;) {
        const DWORD written = GetModuleFileNameW(hModule, path.data(), static_cast<DWORD>(path.size()));
        if (written == 0) {
            return {};
        }
        if (written < path.size()) {
            path.resize(static_cast<size_t>(written));
            break;
        }
        if (path.size() >= 32768) {
            return {};
        }
        path.resize(path.size() * 2);
    }

    const size_t sep = path.find_last_of(L"\\/");
    if (sep == std::wstring::npos) {
        return {};
    }
    return path.substr(0, sep);
}

DWORD WINAPI WorkerProc(LPVOID param) {
    if (g_stopping.load(std::memory_order_acquire)) {
        return 0;
    }

    HMODULE selfMod = reinterpret_cast<HMODULE>(param);
    const std::wstring dllDir = GetModuleDirectory(selfMod);
    if (dllDir.empty() || g_stopping.load(std::memory_order_acquire)) {
        return 0;
    }

    dtme::log::Init(dllDir + L"\\dirttown_mod_economy.log");
    dtme::log::Info("Dirt Town Mod Economy proxy initialized");

    if (g_stopping.load(std::memory_order_acquire)) {
        return 0;
    }

    const uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    dtme::hooks::Install(moduleBase, dllDir);
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReason, LPVOID lpReserved) {
    switch (ulReason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        if (IsTargetGameProcess()) {
            HMODULE pinnedMod = nullptr;
            (void)GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&DllMain),
                &pinnedMod
            );
            (void)pinnedMod;

            g_stopping.store(false, std::memory_order_release);
            g_started = true;
            HANDLE hThread = CreateThread(nullptr, 0, WorkerProc, hModule, 0, nullptr);
            if (hThread) {
                CloseHandle(hThread);
            } else {
                g_started = false;
            }
        }
        break;
    case DLL_PROCESS_DETACH:
        g_stopping.store(true, std::memory_order_release);
        if (g_started) {
            const bool processTerminating = (lpReserved != nullptr);
            dtme::hooks::Shutdown(processTerminating);
            dtme::log::Shutdown(processTerminating);
            g_started = false;
        }
        break;
    default:
        break;
    }
    return TRUE;
}
