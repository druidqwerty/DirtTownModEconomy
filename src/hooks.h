#pragma once
#include <cstdint>
#include <string>

namespace dtme::hooks {

bool Install(uintptr_t moduleBase, const std::wstring& dllDir);
void Shutdown(bool processTerminating);

} // namespace dtme::hooks
