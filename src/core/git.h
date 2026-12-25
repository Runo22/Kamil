#pragma once

// Platform independent git helpers. Reading HEAD needs no git.exe, so the branch of every repo
// is known instantly; the working tree status comes from `git status --porcelain=v1 -b`.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kamil {

struct GitHead {
    std::string branch;    // "main"; empty when detached
    std::string detached;  // short commit id when detached
    bool valid = false;

    std::string display() const { return !branch.empty() ? branch : detached.empty() ? std::string() : detached; }
};

struct GitStatus {
    bool valid = false;
    std::string branch;
    std::string upstream;
    int ahead = 0;
    int behind = 0;
    int staged = 0;
    int modified = 0;
    int untracked = 0;
    int conflicts = 0;

    int changes() const { return staged + modified + untracked + conflicts; }
};

// Accepts a work tree; follows a ".git" file ("gitdir: ...") used by worktrees and submodules.
std::optional<std::filesystem::path> resolve_git_dir(const std::filesystem::path& worktree);
GitHead parse_head(std::string_view head_file_content);
GitHead read_head(const std::filesystem::path& git_dir);

// Branches of a repository, read from refs/ and packed-refs (no git.exe). A worktree's git dir
// is followed to the common dir ("commondir" file). Local: "main", "feature/x"; remote:
// "origin/main" (the remotes' HEAD symbolic refs are left out). Both sorted, no duplicates.
struct GitBranches {
    std::vector<std::string> local;
    std::vector<std::string> remote;
};
GitBranches list_branches(const std::filesystem::path& git_dir);

// The remote a new branch is pushed to: "origin", or the first one when there is no "origin".
std::string push_remote(const GitBranches& branches);
// On a branch without an upstream: a plain "git push" refuses it.
bool never_pushed(const GitStatus& status);

// Remote branches without a local branch of the same name ("origin/feature/y" when there is no
// "feature/y"): `git switch feature/y` creates the local branch tracking it.
std::vector<std::string> remote_only_branches(const GitBranches& b);

// Parses `git status --porcelain=v1 -b` output.
GitStatus parse_porcelain_v1(std::string_view output);

struct GitCommit {
    std::string hash;     // abbreviated
    int64_t time = 0;     // committer date, Unix seconds
    std::string subject;  // UTF-8
};
// The format both sides agree on: hash, committer time and subject separated by tabs.
inline constexpr const char* kGitLogFormat = "%h%x09%ct%x09%s";
// Parses `git log --format=<kGitLogFormat>` output; malformed lines are skipped.
std::vector<GitCommit> parse_git_log(std::string_view output);

struct RepoScanOptions {
    size_t max_depth = 4;
    std::vector<std::wstring> exclude;  // folded glob patterns matched against directory names
    size_t max_repos = 2000;
    bool include_cmake_roots = false;  // also stop at (and return) folders with a CMakeLists.txt
};

// Folder names that are not entered while looking for repositories: hidden ones, those of `exclude` and CMake's _deps, where
// FetchContent keeps copies of other projects.
bool repo_scan_skips(std::wstring_view folded_name, const std::vector<std::wstring>& exclude);
// Finds git work trees (and optionally CMake project roots) below the roots. Does not descend into a found repository (nested
// repositories and submodules are not listed separately).
std::vector<std::filesystem::path> find_repos(const std::vector<std::filesystem::path>& roots, const RepoScanOptions& opt);
// Whether find_repos() looks at this folder at all: not deeper than it goes, nor below a name it skips. For a folder that
// has just appeared; compares names only, without touching the disk.
bool repo_scan_reaches(std::wstring_view dir, const std::vector<std::filesystem::path>& roots, const RepoScanOptions& opt);

}  // namespace kamil
