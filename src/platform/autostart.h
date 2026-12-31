#pragma once

#include <filesystem>

namespace kamil {

// "Start with Windows" for this user: a task of the Task Scheduler that runs at sign-in, or the Run key where tasks are
// not allowed. Leaves a task alone that already starts this exe (it may have been changed or disabled on purpose).
// Slow the first time (it asks a service): not on the UI thread. Needs COM.
bool set_autostart(bool enabled, const std::filesystem::path& exe);

}  // namespace kamil
