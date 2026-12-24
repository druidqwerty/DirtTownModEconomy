#pragma once
#include <string>

namespace dtme::log {

void Init(const std::wstring& logPath);
void SetDebugEnabled(bool enabled);
void Write(const char* level, const char* fmt, ...);
void Info(const char* fmt, ...);
void Warn(const char* fmt, ...);
void Error(const char* fmt, ...);
void Debug(const char* fmt, ...);
void Shutdown(bool processTerminating);

} // namespace dtme::log
