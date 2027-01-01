#pragma once

// Kamil over the window in which a program asks for a file ("Open", "Save As", "Select Folder"): the folder that is picked
// in Kamil is where that window goes. Only the windows of Windows itself; some programs have their own.

#include <optional>
#include <string>
#include <vector>

#include "platform/win.h"

namespace kamil {

struct FileDialog {
    enum class Kind { Open, Save, Folder };
    Kind kind = Kind::Save;
    HWND window = nullptr;
    HWND name = nullptr;  // the box with the file name
    bool modern = true;   // since Windows Vista; else with the looks of Windows XP, and then `kind` is Save
    std::wstring title;   // "Farklı Kaydet"
};

// Cheap, and asks that program nothing: it is looked at each time Kamil opens.
std::optional<FileDialog> file_dialog_of(HWND window);

enum class DialogAnswer {
    Done,
    NotAllowed,  // the program runs as administrator: Windows lets no other one type into its windows
    Gone,        // closed meanwhile, or the folder is not there any more
    Silent,      // it did not do what it was told
};
// These wait for that program: not on the UI thread.
// Shows the folder; a name that was typed already stays. `choose`, Kind::Folder: that is the choice, the window closes.
DialogAnswer dialog_go_to(const FileDialog& dialog, const std::wstring& folder, bool choose);
// Kind::Open: this file, the window closes.
DialogAnswer dialog_open(const FileDialog& dialog, const std::wstring& file);
// The folder that it shows now, or the name of a place that is no folder ("Bu bilgisayar"); empty: it does not say.
std::wstring dialog_place(const FileDialog& dialog);

// The folders that are open in Explorer, the one used last first. Asks Explorer: not on the UI thread.
std::vector<std::wstring> explorer_folders();

}  // namespace kamil
