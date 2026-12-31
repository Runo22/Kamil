#pragma once

// The environment variables, PATH above all: adding a folder and taking one out without touching the rest, and what a
// running process has to change in its own after they were changed in Windows. platform/environment.h reads and writes them.

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kamil {

// One entry of a PATH value as it is written there: "%JAVA_HOME%\bin", with the quotes if it has some.
std::vector<std::wstring> path_entries(std::wstring_view value);
// Without its quotes and the separators at its end; folders are the same when these are, in any case.
std::wstring path_entry_folder(std::wstring_view entry);

// `value` with `folder` as its last entry.
std::wstring path_with(std::wstring_view value, std::wstring_view folder);
// `value` without the entries at these places (of path_entries).
std::wstring path_without(std::wstring_view value, const std::vector<size_t>& places);

using Environment = std::map<std::wstring, std::wstring>;  // names in capitals: Windows does not tell them apart

// What a process that runs has to change to be as one that is started now. `before`, `after`: what Windows gives a new
// program, then and now; `own`: what the process has. A variable it was started with a value of its own keeps it, and a
// PATH of its own gets the folders that came and loses those that went. No value: the variable is gone.
std::vector<std::pair<std::wstring, std::optional<std::wstring>>> environment_changes(const Environment& before, const Environment& after, const Environment& own);

}  // namespace kamil
