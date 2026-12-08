#pragma once

// The installed copy of Kamil: %LOCALAPPDATA%\Programs\Kamil\Kamil.exe (per user, no administrator
// rights; FOLDERID_UserProgramFiles, where per-user installers also put programs). A Release
// build run from anywhere else offers "Kamil: Install / Upgrade" (app_install.cpp).

#include <filesystem>
#include <optional>
#include <string>

#include "core/version.h"
#include "platform/win.h"

namespace kamil {

std::filesystem::path installed_exe_path();

// The FILEVERSION of an exe; nullopt when the file is missing or has no version resource.
std::optional<Version> exe_file_version(const std::filesystem::path& exe);

// True when both paths name the same existing file.
bool same_file(const std::filesystem::path& a, const std::filesystem::path& b);

// Copies `source` to `target` without leaving a half-written target: copy to "Kamil.exe.new", then
// rename over. A running target (it cannot be overwritten, but can be renamed) is moved aside to
// "Kamil.exe.old" first. Returns an error text, empty on success.
std::wstring install_exe(const std::filesystem::path& source, const std::filesystem::path& target);

// "Kamil.exe.new" / "Kamil.exe.old" left behind by install_exe.
void remove_install_leftovers(const std::filesystem::path& target);

// Start menu → Kamil (per user). Returns an error text, empty on success. Needs COM.
std::wstring create_start_menu_shortcut(const std::filesystem::path& exe);

// Starts the installed Kamil with "--after-install <this process id>": it waits until this
// process has exited (single instance) and then says that it was installed.
std::wstring start_after_install(const std::filesystem::path& exe);

}  // namespace kamil
