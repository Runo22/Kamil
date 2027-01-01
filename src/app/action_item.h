#pragma once

#include <string>

#include "core/item.h"

namespace kamil {

// Icons of results without a program icon. Each code is drawn as its Fluent UI System Icon in a
// category colour (src/ui/fluent_icons.h); codes not listed there fall back to the font: Segoe MDL2
// Assets for private-use code points, Segoe UI Symbol for the rest. See LauncherWindow::draw_row.
inline constexpr wchar_t kGlyphCopy = 0xE8C8;      // MDL2 Copy
inline constexpr wchar_t kGlyphFolder = 0xE8B7;    // MDL2 Folder
inline constexpr wchar_t kGlyphAdmin = 0xE7EF;     // MDL2 Admin
inline constexpr wchar_t kGlyphTerminal = 0xE756;  // MDL2 CommandPrompt
inline constexpr wchar_t kGlyphPlay = 0xE768;      // MDL2 Play
inline constexpr wchar_t kGlyphEdit = 0xE70F;      // MDL2 Edit
inline constexpr wchar_t kGlyphRefresh = 0xE72C;   // MDL2 Refresh
inline constexpr wchar_t kGlyphPreset = 0xE713;    // MDL2 Setting (gear)
inline constexpr wchar_t kGlyphCheck = 0xE73E;     // MDL2 CheckMark
inline constexpr wchar_t kGlyphCancel = 0xE711;    // MDL2 Cancel
inline constexpr wchar_t kGlyphInfo = 0xE946;      // MDL2 Info
inline constexpr wchar_t kGlyphList = 0xE8FD;      // MDL2 BulletedList (git status)
inline constexpr wchar_t kGlyphSync = 0xE895;      // MDL2 Sync (git fetch)
inline constexpr wchar_t kGlyphDownload = 0xE896;  // MDL2 Download (git pull)
inline constexpr wchar_t kGlyphUpload = 0xE898;    // MDL2 Upload (git push)
inline constexpr wchar_t kGlyphHistory = 0xE81C;   // MDL2 History (git log)
inline constexpr wchar_t kGlyphBox = 0xE7B8;       // MDL2 Package (Conan package)
inline constexpr wchar_t kGlyphApps = 0xE71D;      // MDL2 AllApps (workspace)
inline constexpr wchar_t kGlyphSpell = 0xE8D2;     // spell check (text_grammar_checkmark)
inline constexpr wchar_t kGlyphNotes = 0xE9D5;     // the notes page
inline constexpr wchar_t kGlyphNote = 0xE70B;      // a plain note
inline constexpr wchar_t kGlyphTodo = 0xEA3A;
inline constexpr wchar_t kGlyphDoing = 0xF16A;
inline constexpr wchar_t kGlyphWaiting = 0xE769;
inline constexpr wchar_t kGlyphDone = 0xE930;
inline constexpr wchar_t kGlyphFlag = 0xE7C1;
inline constexpr wchar_t kGlyphCalendar = 0xE787;
inline constexpr wchar_t kGlyphClock = 0xE823;
inline constexpr wchar_t kGlyphNoDate = 0xE8BF;
inline constexpr wchar_t kGlyphTag = 0xE8EC;
inline constexpr wchar_t kGlyphDelete = 0xE74D;
inline constexpr wchar_t kGlyphAdd = 0xE710;
inline constexpr wchar_t kGlyphUsb = 0xE88E;
inline constexpr wchar_t kGlyphNetwork = 0xE839;
inline constexpr wchar_t kGlyphComputer = 0xE977;
inline constexpr wchar_t kGlyphChip = 0xE950;
inline constexpr wchar_t kGlyphMemory = 0xEEA0;
inline constexpr wchar_t kGlyphDisk = 0xEDA2;
inline constexpr wchar_t kGlyphScreen = 0xE7F4;
inline constexpr wchar_t kGlyphDevice = 0xECF0;
inline constexpr wchar_t kGlyphVariables = 0xE943;
inline constexpr wchar_t kGlyphPathAdd = 0xE8F4;
inline constexpr wchar_t kGlyphLock = 0xE72E;
inline constexpr wchar_t kGlyphEnd = 0xEA39;
inline constexpr wchar_t kGlyphOn = 0xE73A;         // an option, a pattern that is left out
inline constexpr wchar_t kGlyphOff = 0xE739;
inline constexpr wchar_t kGlyphIgnore = 0xE7B3;
inline constexpr wchar_t kGlyphInside = 0xE773;     // search inside files
inline constexpr wchar_t kGlyphBranch = 0x2387;    // ⎇ (Segoe UI Symbol)
inline constexpr wchar_t kGlyphTarget = 0x25CE;    // ◎ (Segoe UI Symbol)
inline constexpr wchar_t kGlyphSerial = 0x21C4;    // ⇄ (Segoe UI Symbol)

// An entry of the action panel / a pick list. Entries with the same program share one icon
// cache slot (the key is derived from the icon source).
inline Item make_action(std::wstring id, std::wstring title, std::wstring icon_source, wchar_t glyph, std::wstring subtitle = {}) {
    Item a;
    a.kind = ItemKind::Action;
    a.target = std::move(id);
    a.key = L"action:" + (icon_source.empty() ? a.target : icon_source);
    a.title = std::move(title);
    a.subtitle = std::move(subtitle);
    a.icon_source = std::move(icon_source);
    a.glyph = glyph;
    return a;
}

}  // namespace kamil
