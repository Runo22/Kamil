#pragma once

// The programs of PATH: what a terminal starts when only their name is typed. Text work only; the folders are listed by
// the caller.

#include <string>
#include <string_view>
#include <vector>

namespace kamil {

// The folders of a PATH value in its order: quotes and closing separators removed, each folder once. Entries that are not
// a full path are left out ("%JAVA_HOME%\bin" of a variable that does not exist, ".").
std::vector<std::wstring> split_path_list(std::wstring_view list);

// Of the extensions in a PATHEXT value those that start something, folded and in its order; then what Windows opens by its
// full name although PATHEXT does not have it: PowerShell scripts and Control Panel items. Empty: Windows' own order.
std::vector<std::wstring> program_extensions(std::wstring_view pathext);

struct ProgramFolder {
    std::wstring dir;
    std::vector<std::wstring> files;  // names, without the path
};

// The full path of every program, one for each name: the first folder that has it wins and in a folder the first extension,
// so "python" is the one that a terminal starts. Consoles of Windows (services.msc, ncpa.cpl) are known by their full name:
// services.exe is something else.
std::vector<std::wstring> programs_on_path(const std::vector<ProgramFolder>& folders, const std::vector<std::wstring>& extensions);

}  // namespace kamil
