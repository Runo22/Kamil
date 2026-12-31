#pragma once

// The environment variables of Windows: the folders of PATH, one more or less in the user's own, and keeping Kamil's own
// variables as those of a program that is started now.

#include <functional>
#include <string>
#include <vector>

#include "core/environment.h"

namespace kamil {

struct PathFolder {
    std::wstring entry;   // as it is written: "%JAVA_HOME%\bin"
    std::wstring folder;  // with its variables filled in
    bool user = false;    // of the user's own PATH; else of the computer's, which takes an administrator
    bool exists = true;   // a folder in the network is not asked

    bool operator==(const PathFolder&) const = default;
};

// In the order in which Windows looks: the computer's, then the user's. Asks the disks: not for the UI thread.
std::vector<PathFolder> read_path_folders();

// The user's PATH as it is written in the registry.
std::wstring read_user_path();
// `value` without a folder, whichever way it is written there.
std::wstring user_path_without(const std::wstring& value, const std::wstring& folder);
// Writes it when it still is `expected`, and tells the other programs: not for the UI thread, which is one of those that
// are told. Returns an error text; empty: done.
std::wstring write_user_path(const std::wstring& expected, const std::wstring& value);

// Kamil may run for weeks, and what it starts gets its variables: takes over what was changed in Windows since the last
// call. The first call only looks. Any thread.
void follow_environment();
// The variables a program that is started now gets; empty when Windows does not say.
Environment current_environment();

}  // namespace kamil
