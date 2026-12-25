#include "core/git.h"

#include <algorithm>
#include <charconv>
#include <set>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/search.h"
#include "core/text.h"

namespace kamil {

namespace fs = std::filesystem;

namespace {

std::string read_small_file(const fs::path& p, size_t limit = 4096) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::string s(limit, '\0');
    in.read(s.data(), static_cast<std::streamsize>(limit));
    s.resize(static_cast<size_t>(in.gcount()));
    return s;
}

int parse_int(std::string_view s) {
    int v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

}  // namespace

std::optional<fs::path> resolve_git_dir(const fs::path& worktree) {
    std::error_code ec;
    const fs::path dot_git = worktree / ".git";
    const auto st = fs::status(dot_git, ec);
    if (ec) return std::nullopt;
    if (fs::is_directory(st)) return dot_git;
    if (!fs::is_regular_file(st)) return std::nullopt;
    const std::string content = read_small_file(dot_git);
    constexpr std::string_view kPrefix = "gitdir:";
    std::string_view line = trim(std::string_view(content));
    if (line.substr(0, kPrefix.size()) != kPrefix) return std::nullopt;
    line = trim(line.substr(kPrefix.size()));
    if (const auto nl = line.find_first_of("\r\n"); nl != std::string_view::npos) line = trim(line.substr(0, nl));
    fs::path dir = fs::path(widen(line));
    if (dir.is_relative()) dir = worktree / dir;
    return dir.lexically_normal();
}

GitHead parse_head(std::string_view content) {
    GitHead h;
    std::string_view line = trim(content);
    if (const auto nl = line.find_first_of("\r\n"); nl != std::string_view::npos) line = trim(line.substr(0, nl));
    constexpr std::string_view kRef = "ref:";
    if (line.substr(0, kRef.size()) == kRef) {
        std::string_view ref = trim(line.substr(kRef.size()));
        constexpr std::string_view kHeads = "refs/heads/";
        if (ref.substr(0, kHeads.size()) == kHeads) ref.remove_prefix(kHeads.size());
        h.branch = std::string(ref);
        h.valid = !h.branch.empty();
        return h;
    }
    if (line.size() >= 7) {
        bool hex = true;
        for (char c : line) hex &= (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (hex) {
            h.detached = std::string(line.substr(0, 7));
            h.valid = true;
        }
    }
    return h;
}

GitHead read_head(const fs::path& git_dir) { return parse_head(read_small_file(git_dir / "HEAD", 512)); }

GitBranches list_branches(const fs::path& git_dir) {
    GitBranches out;
    // A worktree keeps its own HEAD but shares the refs of the main repository.
    fs::path common = git_dir;
    if (const std::string c = std::string(trim(std::string_view(read_small_file(git_dir / "commondir", 1024)))); !c.empty()) {
        std::string_view line = c;
        if (const auto nl = line.find_first_of("\r\n"); nl != std::string_view::npos) line = trim(line.substr(0, nl));
        fs::path dir = fs::path(widen(line));
        common = (dir.is_relative() ? git_dir / dir : dir).lexically_normal();
    }
    std::set<std::string> local, remote;
    auto add = [&](std::string_view ref) {
        constexpr std::string_view kHeads = "refs/heads/", kRemotes = "refs/remotes/";
        if (ref.substr(0, kHeads.size()) == kHeads) {
            ref.remove_prefix(kHeads.size());
            if (!ref.empty()) local.emplace(ref);
        } else if (ref.substr(0, kRemotes.size()) == kRemotes) {
            ref.remove_prefix(kRemotes.size());
            const auto slash = ref.find('/');
            if (slash == std::string_view::npos || slash + 1 >= ref.size() || ref.substr(slash + 1) == "HEAD") return;
            remote.emplace(ref);
        }
    };
    // Loose refs: one file per ref under refs/heads and refs/remotes.
    for (const char* top : {"refs/heads", "refs/remotes"}) {
        std::error_code ec;
        const fs::path base = common / "refs";
        fs::recursive_directory_iterator it(common / top, fs::directory_options::skip_permission_denied, ec);
        if (ec) continue;
        for (; it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            const std::string rel = narrow(it->path().lexically_relative(base).generic_wstring());
            if (rel.size() > 5 && rel.compare(rel.size() - 5, 5, ".lock") == 0) continue;
            add("refs/" + rel);
        }
    }
    // packed-refs: "<sha> refs/heads/x" lines ('#' header, '^' peeled tags).
    const std::string packed = read_small_file(common / "packed-refs", 16u << 20);
    size_t start = 0;
    while (start < packed.size()) {
        size_t end = packed.find('\n', start);
        if (end == std::string::npos) end = packed.size();
        std::string_view line = trim(std::string_view(packed).substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == '^') continue;
        const auto sp = line.find(' ');
        if (sp != std::string_view::npos) add(trim(line.substr(sp + 1)));
    }
    out.local.assign(local.begin(), local.end());
    out.remote.assign(remote.begin(), remote.end());
    return out;
}

std::string push_remote(const GitBranches& branches) {
    for (const auto& r : branches.remote)
        if (r.rfind("origin/", 0) == 0) return "origin";
    return branches.remote.empty() ? "origin" : branches.remote.front().substr(0, branches.remote.front().find('/'));
}

bool never_pushed(const GitStatus& status) { return status.valid && !status.branch.empty() && status.upstream.empty(); }

std::vector<std::string> remote_only_branches(const GitBranches& b) {
    std::vector<std::string> out;
    std::set<std::string> seen(b.local.begin(), b.local.end());
    for (const auto& r : b.remote) {
        const std::string name = r.substr(r.find('/') + 1);
        if (seen.insert(name).second) out.push_back(r);
    }
    return out;
}

GitStatus parse_porcelain_v1(std::string_view out) {
    GitStatus s;
    s.valid = true;
    std::istringstream in{std::string(out)};
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 2) continue;
        if (line.rfind("## ", 0) == 0) {
            // "## main...origin/main [ahead 1, behind 2]", "## HEAD (no branch)", "## No commits yet on main"
            std::string_view h = std::string_view(line).substr(3);
            constexpr std::string_view kNoCommits = "No commits yet on ";
            if (h.substr(0, kNoCommits.size()) == kNoCommits) {
                s.branch = std::string(h.substr(kNoCommits.size()));
                continue;
            }
            std::string_view tracking;
            if (const auto br = h.find(" ["); br != std::string_view::npos) {
                tracking = h.substr(br + 2);
                h = h.substr(0, br);
            }
            if (const auto dots = h.find("..."); dots != std::string_view::npos) {
                s.upstream = std::string(h.substr(dots + 3));
                h = h.substr(0, dots);
            }
            s.branch = h == "HEAD (no branch)" ? std::string() : std::string(h);
            if (const auto a = tracking.find("ahead "); a != std::string_view::npos) s.ahead = parse_int(tracking.substr(a + 6));
            if (const auto b = tracking.find("behind "); b != std::string_view::npos) s.behind = parse_int(tracking.substr(b + 7));
            continue;
        }
        const char x = line[0], y = line[1];
        if (x == '?' && y == '?') {
            ++s.untracked;
        } else if (x == 'U' || y == 'U' || (x == 'A' && y == 'A') || (x == 'D' && y == 'D')) {
            ++s.conflicts;
        } else {
            if (x != ' ' && x != '!') ++s.staged;
            if (y != ' ' && y != '!') ++s.modified;
        }
    }
    return s;
}

static bool skipped(std::wstring_view folded, const RepoScanOptions& opt) {  // a folder name
    return folded.empty() || folded[0] == L'.' || folded[0] == L'$' ||
           std::any_of(opt.exclude.begin(), opt.exclude.end(), [&](const std::wstring& pattern) { return glob_match(pattern, folded); });
}

bool repo_scan_reaches(std::wstring_view dir, const std::vector<fs::path>& roots, const RepoScanOptions& opt) {
    return std::any_of(roots.begin(), roots.end(), [&](const fs::path& r) {
        const std::wstring root = normalize_folder(r.wstring());
        if (!is_in_folder(dir, root)) return false;
        const std::wstring key = normalize_folder(dir);
        size_t depth = 0;
        for (size_t at = std::min(root.size() + 1, key.size()); at < key.size(); ++depth) {
            const size_t end = std::min(key.find(L'\\', at), key.size());
            if (skipped(std::wstring_view(key).substr(at, end - at), opt)) return false;
            at = end + 1;
        }
        return depth <= opt.max_depth;
    });
}

std::vector<fs::path> find_repos(const std::vector<fs::path>& roots, const RepoScanOptions& opt) {
    std::vector<fs::path> repos;
    struct Pending {
        fs::path dir;
        size_t depth;
    };
    for (const auto& root : roots) {
        std::vector<Pending> stack{{root, 0}};
        while (!stack.empty() && repos.size() < opt.max_repos) {
            Pending cur = std::move(stack.back());
            stack.pop_back();
            std::error_code ec;
            if (fs::exists(cur.dir / ".git", ec) || (opt.include_cmake_roots && fs::exists(cur.dir / "CMakeLists.txt", ec))) {
                repos.push_back(cur.dir);
                continue;
            }
            if (cur.depth >= opt.max_depth || fs::exists(cur.dir / "CMakeCache.txt", ec)) continue;
            fs::directory_iterator it(cur.dir, fs::directory_options::skip_permission_denied, ec);
            if (ec) continue;
            std::vector<fs::path> children;
            for (; it != fs::directory_iterator(); it.increment(ec)) {
                if (ec) break;
                std::error_code e2;
                if (!it->is_directory(e2) || it->is_symlink(e2)) continue;
                if (!skipped(fold(it->path().filename().wstring()), opt)) children.push_back(it->path());
            }
            // Reverse so that the stack visits children in directory order.
            for (auto c = children.rbegin(); c != children.rend(); ++c) stack.push_back({*c, cur.depth + 1});
        }
    }
    return repos;
}

std::vector<GitCommit> parse_git_log(std::string_view output) {
    std::vector<GitCommit> out;
    while (!output.empty()) {
        const size_t nl = output.find('\n');
        std::string_view line = output.substr(0, nl);
        output = nl == std::string_view::npos ? std::string_view() : output.substr(nl + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const size_t t1 = line.find('\t');
        const size_t t2 = t1 == std::string_view::npos ? t1 : line.find('\t', t1 + 1);
        if (t1 == 0 || t2 == std::string_view::npos) continue;
        GitCommit c;
        c.hash = std::string(line.substr(0, t1));
        for (const char ch : line.substr(t1 + 1, t2 - t1 - 1)) {
            if (ch < '0' || ch > '9') {
                c.time = -1;
                break;
            }
            c.time = c.time * 10 + (ch - '0');
        }
        if (c.time <= 0) continue;
        c.subject = std::string(line.substr(t2 + 1));
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace kamil
