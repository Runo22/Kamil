#pragma once

#include <cstdint>

struct HWND__;  // windows.h's HWND, without including it here

namespace kamil {

struct SystemTheme {
    bool apps_dark = true;
    bool taskbar_dark = true;  // "Windows mode": taskbar, Start, tray
    uint32_t accent_rgb = 0x0078D4;  // 0xRRGGBB
};

SystemTheme read_system_theme();
bool is_windows11();

// Popup menus (TrackPopupMenu) owned by `owner` drawn dark or light. Uses uxtheme's unnamed
// exports (SetPreferredAppMode, AllowDarkModeForWindow, FlushMenuThemes) as Explorer does; does
// nothing where they are missing.
void use_dark_menus(::HWND__* owner, bool dark);
void use_default_menus(::HWND__* owner);  // undoes use_dark_menus

}  // namespace kamil
