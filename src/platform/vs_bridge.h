#pragma once

// Drives Visual Studio 2022/2026 over COM (DTE) for CMake "Open Folder" projects:
// find or open the instance that has the project folder open, trigger Build/Configure,
// wait for the build to finish and read its errors, and debug by "launch suspended + attach".
//
// All COM calls run on one dedicated STA thread; jobs are queued and results are posted to the
// application window as WM_KAMIL_VS_EVENT (lParam: VsEvent*). Every wait is bounded by
// VsJob::wait_ms and can be cancelled; the connection test runs on its own thread so that it
// also works while a job is stuck.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/cmake.h"
#include "platform/win.h"

namespace kamil {

struct VsJob {
    enum class Kind { Build, Rebuild, Clean, Configure, Reconfigure, Debug, Diagnose, GoTo, OpenSolution };
    Kind kind = Kind::Build;
    std::wstring folder;       // project root (Open Folder)
    std::wstring devenv;       // devenv.exe of the wanted version
    std::wstring dte_version;  // "18.0" (VS 2026) / "17.0" (VS 2022)
    std::wstring label;        // shown in progress texts, e.g. "x64-debug"
    // Configure preset chosen in Kamil: Visual Studio is switched to it before the job (empty:
    // keep whatever VS has selected). The drop-down shows the display name when there is one.
    std::wstring preset, preset_display;
    std::vector<std::wstring> preset_names;  // every preset's name and display name: finds the drop-down
    uint32_t wait_ms = 90'000; // longest wait for VS to start or to enable a command

    // Debug
    bool build_first = true;
    std::wstring exe, args, cwd, console_title;

    // Command names for Configure / Reconfigure; empty: discover from the DTE command table.
    std::wstring configure_command, reconfigure_command;

    // GoTo: open a file at a line in the instance that has `folder` open (never opens a new one).
    // OpenSolution: bring the instance that has the .sln `file` open to the front (ok = false: none has).
    std::wstring file;
    int line = 0, column = 0;

    // Diagnose
    std::filesystem::path report_file;
    std::wstring tools_report;  // how devenv.exe was found
};

struct VsEvent {
    enum class Type { Started, Progress, Output, Finished };  // Output: new Build pane text
    Type type = Type::Progress;
    uint64_t job = 0;
    VsJob::Kind kind = VsJob::Kind::Build;
    std::wstring text;    // progress / result line
    bool ok = false;
    bool cancelled = false;
    BuildSummary build;   // for build-like jobs
    std::filesystem::path report;
};

const wchar_t* vs_job_verb(VsJob::Kind kind);  // "Build", "Debug", ... (VS terms, not translated)

class VsBridge {
public:
    explicit VsBridge(HWND target);
    ~VsBridge();
    VsBridge(const VsBridge&) = delete;
    VsBridge& operator=(const VsBridge&) = delete;

    uint64_t submit(VsJob job);
    // A queued job is dropped at once; a running one stops at its next wait (a running build is
    // also cancelled in VS). Either way a Finished event with cancelled = true follows.
    bool cancel(uint64_t id);

private:
    void run();

    HWND target_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::pair<uint64_t, VsJob>> queue_;
    uint64_t next_id_ = 1;
    uint64_t running_id_ = 0;
    std::atomic<uint64_t> cancel_id_{0};
    bool stop_ = false;
    std::vector<std::thread> side_threads_;  // connection tests
    std::thread thread_;
};

}  // namespace kamil
