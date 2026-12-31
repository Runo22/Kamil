#pragma once

// Windows' processes for "kill" (core/processes.h): what runs, who has a file open, and ending them. All of it takes some
// milliseconds or more: not for the UI thread.

#include <cstdint>
#include <string>
#include <vector>

#include "core/processes.h"

struct HWND__;  // windows.h's HWND, without including it here

namespace kamil {

// Without Kamil itself and what Windows does not run without.
std::vector<ProcessInfo> list_processes();

// The programs that have one of these files open or run from it (Restart Manager); folders are not asked.
std::vector<ProcessInfo> who_uses(const std::vector<std::wstring>& files);

enum class EndResult { Ended, StillThere, Denied, Cancelled };  // Denied: it runs with more rights than Kamil; Cancelled: the user said no
// Asks the windows of a program to close, as their X does: it may save or ask first. One without a window, or that does not
// answer, is ended at once, and so is any with `force`: what was not saved is lost. Waits until it is gone, up to `wait_ms`.
EndResult end_processes(const std::vector<ProcessInfo>& processes, bool force, uint32_t wait_ms);
// The same with an administrator's rights, for which Windows asks.
EndResult end_as_admin(const std::vector<ProcessInfo>& processes);

// The taskbar, the desktop and the folder windows end and come back. False: they do not.
bool restart_shell(const std::vector<ProcessInfo>& processes);

// The program's own window, the one used last; nullptr: it has none.
::HWND__* window_of(const std::vector<ProcessInfo>& processes);

}  // namespace kamil
