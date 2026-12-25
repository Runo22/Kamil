#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/git.h"
#include "platform/win.h"

namespace kamil {

struct RepoInfo {
    std::wstring path;
    std::wstring name;
    std::string branch;  // from HEAD, no git.exe needed
    bool git = false;
    bool cmake = false;  // has CMakeLists.txt (a buildable project)
};

struct RepoState {
    std::wstring path;
    GitHead head;
    GitStatus status;  // valid only when git.exe ran successfully
    std::vector<GitCommit> commits;  // last few, when asked for (the preview)
    bool log_valid = false;
    uint64_t tick = 0; // GetTickCount64() when measured
};

// Finds git repositories below the project roots on a background thread. A root in the network that does
// not answer holds a scan up for a minute: neither the window nor quitting waits for it.
class RepoProvider {
public:
    // Posts WM_KAMIL_REPOS_READY with a heap-allocated std::vector<RepoInfo>. While a scan runs, only the
    // latest request waits for its end.
    void scan_async(std::vector<std::filesystem::path> roots, RepoScanOptions options, HWND target);

private:
    struct Request {
        std::vector<std::filesystem::path> roots;
        RepoScanOptions options;
        HWND target = nullptr;
    };
    struct Shared {  // outlives this object while a scan runs
        std::mutex mutex;
        bool running = false;
        std::optional<Request> next;
    };
    static void scan(const Request& r);
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
};

// Reads HEAD and runs `git status` for repositories on demand (the selected one), one at a time.
class GitService {
public:
    explicit GitService(HWND target);
    ~GitService();
    GitService(const GitService&) = delete;
    GitService& operator=(const GitService&) = delete;

    void configure(std::wstring git_exe, bool run_status);
    // Posts WM_KAMIL_GIT_STATUS with a RepoState*. `log`: also the last commits (the preview).
    void request(const std::wstring& repo_path, bool log = false);

private:
    void run();

    HWND target_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::wstring> queue_;
    std::unordered_map<std::wstring, bool> queued_;  // path -> with the log
    std::wstring git_exe_;
    bool run_status_ = true;
    bool stop_ = false;
    std::thread thread_;
};

}  // namespace kamil
