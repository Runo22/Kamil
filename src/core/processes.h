#pragma once

// The programs that run, for "kill": processes put together as the user sees them (a browser is one program and not thirty
// processes), in the order in which they are wanted, and found by what is typed. platform/processes.h asks Windows and ends them.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/item.h"

namespace kamil {

struct ProcessInfo {
    uint32_t pid = 0, parent = 0;
    uint64_t started = 0;      // FILETIME: tells it from a later process with the same number
    std::wstring name;         // "Code.exe"
    std::wstring path;         // empty: Windows does not say
    std::wstring arguments;    // of its command line, without the program
    std::wstring window;       // the title of its window used last; empty: it has none
    int front = -1;            // place of that window from front to back; -1: none
    uint64_t memory = 0;
    std::vector<uint16_t> ports;  // on which it listens
    bool hung = false;         // its window does not answer
    bool denied = false;       // ending it takes an administrator
    bool of_windows = false;   // in the folder of Windows
};

// A process with those of the same file that it started. Two that were started on their own are two programs: closing one
// Python script leaves the other alone. But the shell of Windows is one: folder windows often have a process of their own.
struct RunningProgram {
    std::vector<ProcessInfo> processes;  // the first one started the others
    std::wstring title;                  // the name of its file, until the caller knows a better one
    std::wstring window;                 // of all of them the one used last
    int front = -1;
    uint64_t memory = 0;
    std::vector<uint16_t> ports;
    bool hung = false, denied = false;

    const ProcessInfo& main() const { return processes.front(); }
};

// Those that do not answer first; then those with a window, the one used last on top; then the others, the one started last
// on top.
std::vector<RunningProgram> running_programs(std::vector<ProcessInfo> processes);

// The names that the Start menu has for them: "Visual Studio Code" for Code.exe. Not the name of an entry that starts the
// file with arguments (pythonw.exe is not "IDLE"), and none when it has several ("x64 Native Tools Command Prompt").
void name_programs(std::vector<RunningProgram>& programs, const std::vector<Item>& apps);

struct ProgramMatch {
    size_t program = 0;               // index
    std::vector<uint16_t> positions;  // in its title
};
// What `query` finds, best first: the name, what the program calls itself in the title of its window, the arguments
// ("flash.py"), a number as the port it listens on or as its process number. Without a query all but what Windows runs in
// the background for itself, and its shell.
std::vector<ProgramMatch> find_programs(const std::vector<RunningProgram>& programs, std::wstring_view query);

// "Visual Studio Code" of "main.cpp - sensor - Visual Studio Code": the rest is what is open in it. An editor that has the
// project of a program open must not be closed in place of the program.
std::wstring_view own_name(std::wstring_view window_title);

// The taskbar, the desktop and the folder windows: ending it starts it anew.
bool is_shell_process(std::wstring_view name);

// Windows does not go on without these, or not as before: they are never offered.
bool is_vital_process(std::wstring_view name);

}  // namespace kamil
