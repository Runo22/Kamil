#include "providers/repo_provider.h"

#include "core/text.h"
#include "platform/process.h"

namespace kamil {

void RepoProvider::scan_async(std::vector<std::filesystem::path> roots, RepoScanOptions options, HWND target) {
    Request request{std::move(roots), std::move(options), target};
    {
        std::lock_guard lock(shared_->mutex);
        if (shared_->running) {
            shared_->next = std::move(request);
            return;
        }
        shared_->running = true;
    }
    std::thread([shared = shared_, r = std::move(request)]() mutable {
        while (true) {
            scan(r);
            std::lock_guard lock(shared->mutex);
            if (!shared->next) {
                shared->running = false;
                return;
            }
            r = std::move(*shared->next);
            shared->next.reset();
        }
    }).detach();
}

void RepoProvider::scan(const Request& r) {
    auto* repos = new std::vector<RepoInfo>();
    for (const auto& path : find_repos(r.roots, r.options)) {
        RepoInfo info;
        info.path = path.wstring();
        info.name = path.filename().wstring();
        if (auto git_dir = resolve_git_dir(path)) {
            info.git = true;
            info.branch = read_head(*git_dir).display();
        }
        std::error_code ec;
        info.cmake = std::filesystem::exists(path / "CMakeLists.txt", ec);
        repos->push_back(std::move(info));
    }
    post_owned(r.target, WM_KAMIL_REPOS_READY, repos);
}

GitService::GitService(HWND target) : target_(target), thread_([this] { run(); }) {}

GitService::~GitService() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cv_.notify_one();
    thread_.join();
}

void GitService::configure(std::wstring git_exe, bool run_status) {
    std::lock_guard lock(mutex_);
    git_exe_ = std::move(git_exe);
    run_status_ = run_status;
}

void GitService::request(const std::wstring& repo_path, bool log) {
    {
        std::lock_guard lock(mutex_);
        auto [it, added] = queued_.emplace(repo_path, log);
        it->second = it->second || log;  // queued already: the log is added to that request
        if (!added) return;
        queue_.push_back(repo_path);
    }
    cv_.notify_one();
}

void GitService::run() {
    for (;;) {
        std::wstring path, git;
        bool status = false, log = false;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            path = std::move(queue_.back());  // newest first: the row the user is looking at
            queue_.pop_back();
            if (auto q = queued_.find(path); q != queued_.end()) {
                log = q->second;
                queued_.erase(q);
            }
            git = git_exe_;
            status = run_status_;
        }
        auto* state = new RepoState{path, {}, {}, {}, false, 0};
        if (auto git_dir = resolve_git_dir(path)) state->head = read_head(*git_dir);
        if (status && !git.empty()) {
            // Optional locks off: never compete with a running VS / git GUI for index.lock.
            const std::wstring cmd = quote_arg(git) + L" --no-optional-locks -C " + quote_arg(path) +
                                     L" status --porcelain=v1 -b --untracked-files=normal";
            if (auto r = run_capture(cmd, path, 3000); r && r->exit_code == 0 && !r->timed_out)
                state->status = parse_porcelain_v1(r->output);
        }
        // No git.exe: there are no commits to wait for. The preview would ask again at every drawing, for ever.
        if (log && git.empty()) state->log_valid = true;
        if (log && !git.empty()) {
            const std::wstring cmd = quote_arg(git) + L" --no-optional-locks -C " + quote_arg(path) + L" log -5 --no-color --format=" +
                                     widen(kGitLogFormat);
            if (auto r = run_capture(cmd, path, 3000); r && !r->timed_out) {
                state->commits = parse_git_log(r->output);  // an empty repository has none: still valid
                state->log_valid = r->exit_code == 0 || state->commits.empty();
            }
        }
        state->tick = GetTickCount64();
        post_owned(target_, WM_KAMIL_GIT_STATUS, state);
    }
}

}  // namespace kamil
