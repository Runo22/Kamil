#pragma once

// "Bring the running window here": find the main window of an already running program and show
// it on the current virtual desktop, in front, without moving it to another monitor.

#include <string>
#include <string_view>

#include "platform/win.h"

namespace kamil {

// The most recently used top-level window of a running program whose exe file name is
// `exe_name` (e.g. "Code.exe", case-insensitive). nullptr when it is not running or has no window.
HWND find_program_window(std::wstring_view exe_name);

// Moves `hwnd` to the current virtual desktop if it is on another one, restores it if minimized
// and makes it the foreground window. Its monitor and position stay as they are. `note`
// receives what could not be done (e.g. the virtual desktop could not be changed).
bool bring_window_here(HWND hwnd, std::wstring* note);

// SetForegroundWindow, and when Windows refuses it (Kamil does not own the last input) once more
// after a synthetic Alt press, which gives Kamil that right.
void force_foreground(HWND hwnd);

// The Start menu, the search, the notifications: while one of them is open Windows gives the keyboard to no other window.
// On Windows 10 and 11 (2026-12-31) none of these helped: asking again and again, an Alt press, an empty mouse event, the
// input queue of the other thread, SwitchToThisWindow, minimizing and restoring, no foreground lock, a click. Escape
// closes them, sometimes only the second one (the first empties the search).
bool is_windows_flyout(HWND hwnd);

void press_key(WORD vk);

// The exe file name of the program that owns `hwnd`, lower case ("windowsterminal.exe").
std::wstring window_exe_name(HWND hwnd);

// A console (cmd, PowerShell, bash ... in conhost) or Windows Terminal window: there Ctrl+C
// stops the running program.
bool is_console_window(HWND hwnd);

// Target of a .lnk shortcut (empty if it is not a file system shortcut).
std::wstring shortcut_target(const std::wstring& lnk);

}  // namespace kamil
