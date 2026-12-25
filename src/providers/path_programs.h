#pragma once

// The programs in the folders of PATH as search results ("cmake.exe", "ipconfig.exe", "services.msc").

#include <string_view>

#include "platform/win.h"

namespace kamil {

inline constexpr std::wstring_view kPathProgram = L"path:";  // start of their keys

// Lists them on a thread of its own and posts WM_KAMIL_PROGRAMS_READY with a std::vector<Item> to `target`. PATH is read
// as a program started now would get it. Folders in the network come in a second message: they may take long.
void scan_path_programs(HWND target);

}  // namespace kamil
