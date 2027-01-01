#include "core/file_index.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <system_error>
#include <thread>

#include "core/git.h"
#include "core/text.h"

namespace kamil {

namespace fs = std::filesystem;

namespace {

constexpr int kScriptBonus = 12;
constexpr int kDirPenalty = 4;      // on equal names the runnable file comes first
constexpr int kLastPenalty = 100;   // a build output: after everything else, but one that is often used comes back up
constexpr int kFolderLetter = 12;   // for each letter of a word that is in the folders and not in the name

std::wstring_view extension_of(std::wstring_view name) {
    const size_t dot = name.rfind(L'.');
    return dot == std::wstring_view::npos || dot == 0 ? std::wstring_view() : name.substr(dot);
}

bool matches_any(const std::vector<std::wstring>& globs, std::wstring_view folded) {
    return std::any_of(globs.begin(), globs.end(), [&](const std::wstring& g) { return glob_match(g, folded); });
}

// Hidden folders, temporary files and what Windows itself keeps in every folder. A file whose name starts
// with a dot (.gitignore, .clang-format) is an ordinary one.
bool always_skipped(std::wstring_view folded, bool is_dir) {
    return folded.empty() || folded[0] == L'$' || folded[0] == L'~' || (is_dir && folded[0] == L'.') || folded == L"desktop.ini" ||
           folded == L"thumbs.db";
}

// ... except these in a project, where they are written by hand: workflows, tasks.json. (The one in the user's
// folder holds the extensions of VS Code.)
bool project_dot_dir(std::wstring_view folded) {
    return folded == L".github" || folded == L".gitlab" || folded == L".gitea" || folded == L".vscode";
}

// Left out below a build folder: thousands of files that only the compiler and the linker read.
bool compiler_dir(std::wstring_view folded) { return folded == L"cmakefiles" || folded.ends_with(L".tlog") || folded.ends_with(L".dir"); }
bool compiler_file(std::wstring_view folded) {
    static constexpr std::wstring_view kExt[] = {L".obj",  L".o",   L".d",   L".tlog", L".lastbuildstate", L".ilk",
                                                 L".idb",  L".pch", L".iobj", L".ipdb"};
    return folded.starts_with(L".ninja_") || std::find(std::begin(kExt), std::end(kExt), extension_of(folded)) != std::end(kExt);
}

// Map key of a folder: folded, backslashes, no trailing separator.
std::wstring dir_key(std::wstring_view path) {
    std::wstring out = fold(path);
    for (auto& c : out)
        if (c == L'/') c = L'\\';
    while (out.size() > 1 && out.back() == L'\\') out.pop_back();
    return out;
}

// The index lives as long as Kamil: once it is large it grows by an eighth and not by half, so that little of it is empty.
template <typename T>
void make_room(std::vector<T>& v, size_t more) {
    if (v.capacity() - v.size() < more) v.reserve(v.size() + more + (v.size() * sizeof(T) < 500'000 ? v.size() : v.size() / 8) + 64);
}

bool is_below(std::wstring_view key, std::wstring_view root) {  // or the root itself; both as dir_key()
    return key.starts_with(root) && (key.size() == root.size() || key[root.size()] == L'\\');
}

// Splits "C:\a\b.txt" into ("C:\a", "b.txt").
std::pair<std::wstring_view, std::wstring_view> split_path(std::wstring_view path) {
    while (path.size() > 1 && (path.back() == L'\\' || path.back() == L'/')) path.remove_suffix(1);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring_view::npos) return {std::wstring_view(), path};
    return {path.substr(0, slash), path.substr(slash + 1)};
}

}  // namespace

bool WatchedFolder::reports(std::wstring_view name) const {
    const std::wstring folded = fold(name);
    if (matches_any(skip, std::wstring_view(folded).substr(0, folded.find(L'\\')))) return false;
    return std::none_of(inner.begin(), inner.end(), [&](const std::wstring& w) { return folded.size() > w.size() && is_below(folded, w); });
}

std::vector<WatchedFolder> watched_folders(const std::vector<IndexRoot>& roots) {
    std::vector<WatchedFolder> out;
    std::vector<std::wstring> keys;
    for (const auto& r : roots) {
        std::wstring key = dir_key(r.path.wstring());
        const auto same = std::find(keys.begin(), keys.end(), key);
        if (same == keys.end()) {
            out.push_back({r.path, r.skip, {}});
            keys.push_back(std::move(key));
        } else if (r.skip.empty()) {
            out[static_cast<size_t>(same - keys.begin())].skip.clear();  // the same folder twice: for the root that needs more
        }
    }
    for (size_t o = 0; o < out.size(); ++o)
        for (const std::wstring& key : keys)
            if (key.size() > keys[o].size() && is_below(key, keys[o])) out[o].inner.push_back(key.substr(keys[o].size() + 1));
    return out;
}

bool is_script_extension(std::wstring_view ext) {
    static constexpr std::wstring_view kExt[] = {L".bat", L".cmd", L".ps1", L".py", L".pyw", L".sh", L".exe", L".lnk", L".vbs", L".js"};
    return std::find(std::begin(kExt), std::end(kExt), ext) != std::end(kExt);
}

void FileIndex::add(uint32_t dir, std::wstring_view name, bool is_dir, int bonus, bool last) {
    if (name.size() > 0xFFFF) return;
    Entry e{};
    e.name_off = static_cast<uint32_t>(names_.size());
    e.name_len = static_cast<uint16_t>(name.size());
    e.dir = dir;
    e.bonus = static_cast<int8_t>(std::clamp(bonus, -100, 100));
    make_room(names_, name.size());
    names_.insert(names_.end(), name.begin(), name.end());
    const std::wstring_view folded = fold_name(e);
    e.mask = char_mask(folded);
    if (is_dir) e.flags |= kDir;
    else if (is_script_extension(extension_of(folded))) e.flags |= kScript;
    if (last) e.flags |= kLast;
    attach(e);
}

std::wstring_view FileIndex::fold_name(Entry& e) {
    const wchar_t* name = names_.data() + e.name_off;
    size_t same = 0;
    while (same < e.name_len && fold_char(name[same]) == name[same]) ++same;
    if (same == e.name_len) {
        e.flags |= kPlain;
        return {name, e.name_len};
    }
    e.folded_off = static_cast<uint32_t>(folded_.size());
    make_room(folded_, e.name_len);
    folded_.insert(folded_.end(), name, name + e.name_len);
    wchar_t* folded = folded_.data() + e.folded_off;
    for (size_t i = same; i < e.name_len; ++i) folded[i] = fold_char(folded[i]);
    return {folded, e.name_len};
}

void FileIndex::attach(const Entry& e) {
    const uint32_t id = static_cast<uint32_t>(entries_.size());
    make_room(entries_, 1);
    entries_.push_back(e);
    Dir& d = dirs_[e.dir];
    if (d.count == 0) d.first = id;
    if (d.first + d.count == id) ++d.count;
    else extra_[e.dir].push_back(id);
}

size_t FileIndex::slot_of(std::wstring_view k) const {
    const size_t mask = dir_slots_.size() - 1;
    size_t i = std::hash<std::wstring_view>{}(k) & mask;
    while (dir_slots_[i] && key(dir_slots_[i] - 1) != k) i = (i + 1) & mask;
    return i;
}

void FileIndex::set_path(Dir& d, std::wstring_view path, std::wstring_view k) {
    if (d.len != path.size()) {
        d.text = static_cast<uint32_t>(dir_paths_.size());
        d.len = static_cast<uint32_t>(path.size());
        for (auto* pool : {&dir_paths_, &dir_keys_}) {
            make_room(*pool, path.size());
            pool->resize(pool->size() + path.size());
        }
    }
    std::copy(path.begin(), path.end(), dir_paths_.begin() + d.text);
    d.key_len = static_cast<uint32_t>(k.size());
    std::copy(k.begin(), k.end(), dir_keys_.begin() + d.text);
}

uint32_t FileIndex::add_dir(std::wstring_view path, uint16_t root, bool last, size_t left) {
    if ((dirs_.size() + 1) * 4 > dir_slots_.size() * 3) {
        dir_slots_.assign(std::max<size_t>(64, dir_slots_.size() * 2), 0);
        for (uint32_t d = 0; d < dirs_.size(); ++d) dir_slots_[slot_of(key(d))] = d + 1;
    }
    const std::wstring k = dir_key(path);
    uint32_t& slot = dir_slots_[slot_of(k)];
    if (!slot) {  // else: it was removed before and is back
        make_room(dirs_, 1);
        dirs_.emplace_back();
        slot = static_cast<uint32_t>(dirs_.size());
    }
    Dir& d = dirs_[slot - 1];
    set_path(d, path, k);
    d.gone = false;
    d.root = root;
    d.last = last;
    d.left = static_cast<uint8_t>(std::min<size_t>(left, 255));
    if (!ignore_.empty()) {
        ignored_dirs_.resize(dirs_.size());
        ignored_dirs_[slot - 1] = dir_ignored(slot - 1);
    }
    return slot - 1;
}

bool FileIndex::dir_ignored(uint32_t d) const {
    return ignore_.covers(key(d), dir_key(roots_[dirs_[d].root].path.wstring()).size() + 1);  // what is above the root says nothing
}

void FileIndex::set_ignore(IgnoreRules rules) {
    ignore_ = std::move(rules);
    ignored_dirs_.clear();
    if (!ignore_.empty()) {
        ignored_dirs_.resize(dirs_.size());
        for (uint32_t d = 0; d < dirs_.size(); ++d) ignored_dirs_[d] = dir_ignored(d);
    }
}

std::vector<FileIndex::NamedFolder> FileIndex::folders_named(std::span<const std::wstring_view> globs) const {
    std::map<std::wstring, NamedFolder, std::less<>> found;
    for (uint32_t d = 0; d < dirs_.size(); ++d) {
        const Dir& dir = dirs_[d];
        if (dir.gone || dir.last) continue;
        const std::wstring_view folded = key(d), path = dir_path(d);
        for (size_t at = dir_key(roots_[dir.root].path.wstring()).size() + 1; at < folded.size();) {
            const size_t end = std::min(folded.find(L'\\', at), folded.size());
            const std::wstring_view name = folded.substr(at, end - at);
            if (std::any_of(globs.begin(), globs.end(), [&](std::wstring_view g) { return glob_match(g, name); })) {
                auto it = found.find(name);
                if (it == found.end()) it = found.emplace(name, NamedFolder{std::wstring(path.substr(at, end - at)), 0}).first;
                for_each_child(d, [&](uint32_t e) { it->second.files += !is_dir(e); });
                break;
            }
            at = end + 1;
        }
    }
    std::vector<NamedFolder> out;
    for (auto& [name, folder] : found) out.push_back(std::move(folder));
    std::stable_sort(out.begin(), out.end(), [](const NamedFolder& a, const NamedFolder& b) { return a.files > b.files; });
    return out;
}

bool FileIndex::ignored(uint32_t e) const {
    if (ignore_.empty()) return false;
    const Entry& x = entries_[e];
    if (ignored_dirs_[x.dir]) return true;
    if (!ignore_.has_paths()) return ignore_.names(folded_name(e), 0);
    std::wstring path(key(x.dir));
    path += L'\\';
    const size_t name = path.size();
    path += folded_name(e);
    return ignore_.names(path, name);
}

std::optional<uint32_t> FileIndex::dir_id(std::wstring_view path) const {
    if (dir_slots_.empty()) return std::nullopt;
    const uint32_t id = dir_slots_[slot_of(dir_key(path))];
    if (!id || dirs_[id - 1].gone) return std::nullopt;
    return id - 1;
}

FileIndex FileIndex::build(const std::vector<IndexRoot>& roots, const IndexOptions& opt, const std::atomic<bool>* cancel) {
    FileIndex index;
    index.roots_ = roots;
    index.exclude_dirs_ = opt.exclude_dirs;
    index.last_dirs_ = opt.last_dirs;
    struct Pending {
        fs::path dir;
        uint16_t root;
        size_t left;      // how many more levels are entered below it
        bool in_project;
        bool top;         // the root itself: asked for by its path, whatever it holds
    };
    struct Child {
        fs::path path;
        std::wstring name, folded;
        bool is_dir;
    };
    // One kind after the other: what does not fit any more is what was asked for least.
    std::array<std::deque<Pending>, 4> queues;  // by RootKind, and the build outputs
    auto& last = queues.back();
    for (size_t r = 0; r < roots.size(); ++r) {
        const IndexRoot& root = roots[r];
        if (root.max_depth)
            queues[static_cast<size_t>(root.kind)].push_back(
                {root.path, static_cast<uint16_t>(r), root.max_depth - (root.kind == RootKind::Projects ? 0 : 1), false, true});
    }
    size_t last_entries = 0;
    for (;;) {
        const auto waiting = std::find_if(queues.begin(), queues.end(), [](const auto& q) { return !q.empty(); });
        if (waiting == queues.end() || (cancel && cancel->load())) return index;
        auto& queue = *waiting;
        const bool in_last = &queue == &last;
        if (index.entries_.size() >= opt.max_entries) {
            index.truncated_ = !in_last;
            return index;
        }
        if (in_last && last_entries >= opt.max_last) return index;
        Pending cur = std::move(queue.front());
        queue.pop_front();
        const IndexRoot& root = roots[cur.root];
        const bool only_projects = root.kind == RootKind::Projects;
        // One search folder inside another: the inner one was here first (level by level). Only what its include
        // patterns or its depth left out is new. On the way to the projects every folder counts.
        std::wstring path = cur.dir.wstring();
        const auto known = index.dir_id(path);
        const IndexRoot* first = known ? &roots[index.dirs_[*known].root] : nullptr;
        if (first && first->include.empty() && cur.left <= index.dirs_[*known].left && (cur.in_project || !only_projects)) continue;

        std::error_code ec;
        fs::directory_iterator it(cur.dir, ec);
        if (ec) {
            // The names older programs know ("My Music", "Belgelerim") are links that nobody may enter: no results.
            const auto e = ec == std::errc::permission_denied ? index.find_entry(path) : std::nullopt;
            if (e) index.drop(*e);
            continue;
        }
        std::vector<Child> children;
        bool git = false, cmake = false, cmake_cache = false, msbuild = false, vcxproj = false;
        for (; it != fs::directory_iterator(); it.increment(ec)) {
            if (ec) break;
            Child c;
            c.path = it->path();
            c.name = c.path.filename().wstring();
            c.folded = fold(c.name);
            std::error_code e2;
            c.is_dir = it->is_directory(e2) && !it->is_symlink(e2);
            git |= c.folded == L".git";
            cmake |= !c.is_dir && c.folded == L"cmakelists.txt";
            cmake_cache |= !c.is_dir && c.folded == L"cmakecache.txt";
            msbuild |= c.folded.ends_with(L".tlog");
            vcxproj |= !c.is_dir && c.folded.ends_with(L".vcxproj");
            if (cur.top && matches_any(root.skip, c.folded)) continue;
            if (!always_skipped(c.folded, c.is_dir) || (c.is_dir && project_dot_dir(c.folded))) children.push_back(std::move(c));
        }
        const bool project = cur.in_project || git || (cmake && only_projects);
        if (only_projects && !project) {  // on the way to the projects: exactly as find_repos() looks for them
            for (const Child& c : children)
                if (c.is_dir && cur.left > 0 && !repo_scan_skips(c.folded, opt.project_exclude))
                    queue.push_back({c.path, cur.root, cur.left - 1, false, false});
            continue;
        }
        // A build folder that last_dirs does not know by name. Not one that has the sources as well.
        if (!in_last && !cur.top && !cmake && (cmake_cache || (msbuild && !vcxproj))) {
            const auto e = index.find_entry(path);  // the folder's own name was added before it was opened
            if (!opt.last_dirs.empty()) {
                if (e) index.entries_[*e].flags |= kLast;
                last.push_back(std::move(cur));
            } else if (e) {
                index.drop(*e);  // build outputs are not searched at all
            }
            continue;
        }
        if (project && !cur.in_project && !in_last) {
            cur.in_project = true;
            cur.left = std::max(cur.left, opt.project_depth);  // source trees are deep
        }
        if (!cur.in_project) std::erase_if(children, [](const Child& c) { return c.is_dir && project_dot_dir(c.folded); });

        const uint32_t dir = known ? *known : index.add_dir(path, cur.root, in_last, cur.left);
        if (known) index.dirs_[dir].left = static_cast<uint8_t>(std::max<size_t>(index.dirs_[dir].left, std::min<size_t>(cur.left, 255)));
        const size_t before = index.entries_.size();
        for (const Child& c : children) {
            if (c.is_dir) {
                const auto last_dir = index.enters(c.folded, in_last);
                if (!last_dir) continue;
                if (!first) index.add(dir, c.name, true, root.bonus, *last_dir);
                if (cur.left > 0) (*last_dir ? last : queues[static_cast<size_t>(root.kind)]).push_back({c.path, cur.root, cur.left - 1, cur.in_project, false});
            } else {
                if (in_last && compiler_file(c.folded)) continue;
                if (!root.include.empty() && !matches_any(root.include, c.folded)) continue;
                if (first && (first->include.empty() || matches_any(first->include, c.folded))) continue;
                index.add(dir, c.name, false, root.bonus, in_last);
            }
        }
        if (in_last) last_entries += index.entries_.size() - before;
    }
}

std::optional<bool> FileIndex::enters(std::wstring_view folded, bool below_last) const {
    if (matches_any(last_dirs_, folded)) return true;
    if (matches_any(exclude_dirs_, folded) || (below_last && compiler_dir(folded))) return std::nullopt;
    return below_last;
}

size_t FileIndex::memory() const {
    return (names_.capacity() + folded_.capacity() + dir_paths_.capacity() + dir_keys_.capacity()) * sizeof(wchar_t) + entries_.capacity() * sizeof(Entry) +
           dirs_.capacity() * sizeof(Dir) + dir_slots_.capacity() * sizeof(uint32_t);
}

std::wstring_view FileIndex::name(uint32_t e) const { return {names_.data() + entries_[e].name_off, entries_[e].name_len}; }

std::wstring_view FileIndex::folded_name(uint32_t e) const {
    const Entry& x = entries_[e];
    return {x.flags & kPlain ? names_.data() + x.name_off : folded_.data() + x.folded_off, x.name_len};
}

std::wstring FileIndex::path(uint32_t e) const {
    std::wstring p(dir(e));
    if (!p.empty() && p.back() != L'\\' && p.back() != L'/') p.push_back(static_cast<wchar_t>(fs::path::preferred_separator));
    p.append(name(e));
    return p;
}

// ---------------------------------------------------------------------------------------------
// Search

struct FileIndex::Words {
    struct Word {
        std::wstring text;
        uint64_t mask;
        FuzzyMatcher matcher;
    };
    std::vector<Word> words;            // empty: a single word, folders do not count
    std::vector<uint16_t> in_dir;       // by folder: bit w: word w is in its path; kKnown once looked at
    std::vector<size_t> tail;           // by root: where its own folder name starts in the keys
    std::vector<uint16_t> positions;    // scratch
    static constexpr uint16_t kKnown = 0x8000;

    Words(const FuzzyMatcher& matcher, const FileIndex& index) {
        const auto& all = matcher.words();
        if (all.size() < 2 || all.size() > 8) return;
        for (const auto& w : all) words.push_back({w, char_mask(w), FuzzyMatcher(w)});
        in_dir.resize(index.dirs_.size());
        for (const auto& r : index.roots_) {
            const std::wstring key = dir_key(r.path.wstring());
            const size_t slash = key.rfind(L'\\');
            tail.push_back(slash == std::wstring::npos ? 0 : slash + 1);
        }
    }

    // A short word only at the start of a part of the path: "s" is somewhere in nearly every one.
    static bool has(std::wstring_view path, std::wstring_view word) {
        for (size_t at = path.find(word); at != std::wstring_view::npos; at = path.find(word, at + 1))
            if (word.size() >= 3 || at == 0 || is_separator(path[at - 1])) return true;
        return false;
    }

    uint16_t in_folder(const FileIndex& index, uint32_t dir) {
        uint16_t& bits = in_dir[dir];
        if (bits & kKnown) return bits;
        const std::wstring_view key = index.key(dir), path = key.substr(std::min(tail[index.dirs_[dir].root], key.size()));
        bits = kKnown;
        for (size_t w = 0; w < words.size(); ++w)
            if (has(path, words[w].text)) bits = static_cast<uint16_t>(bits | 1u << w);
        return bits;
    }
};

std::optional<FileIndex::Match> FileIndex::score(const FuzzyMatcher& matcher, Words& words, uint32_t i, bool* hidden) const {
    const Entry& e = entries_[i];
    if (e.flags & kRemoved) return std::nullopt;
    const std::wstring_view original = name(i), folded = folded_name(i);
    std::optional<int> best;
    bool scattered = false;
    *hidden = false;
    if ((e.mask & matcher.mask()) == matcher.mask() && (best = matcher.match(original, folded, &words.positions)))
        scattered = matcher.scattered(original, folded, words.positions);
    if ((!best || scattered) && !words.words.empty()) {
        // Some words in the name, the others in the folders above it.
        const uint16_t in_folder = words.in_folder(*this, e.dir);
        int sum = 0;
        size_t in_name = 0, w = 0;
        for (; w < words.words.size(); ++w) {
            const Words::Word& word = words.words[w];
            if ((e.mask & word.mask) == word.mask && folded.find(word.text) != std::wstring_view::npos) {
                sum += word.matcher.match(original, folded).value_or(0);
                ++in_name;
            } else if (in_folder >> w & 1) {
                sum += static_cast<int>(word.text.size()) * kFolderLetter;
            } else {
                break;
            }
        }
        if (w == words.words.size() && in_name) {
            best = sum;
            scattered = false;
        }
    }
    if (!best) return std::nullopt;
    if (scattered && !matcher.numbers_whole(folded)) *hidden = true;  // "120" from 1 and 20 is never meant
    Match m{i, *best + e.bonus, scattered};
    if (e.flags & kScript) m.score += kScriptBonus;
    if (e.flags & kDir) m.score -= kDirPenalty;
    if (e.flags & kLast) m.score -= kLastPenalty;
    return m;
}

std::vector<FileIndex::Match> FileIndex::match(const FuzzyMatcher& matcher, std::span<const uint32_t> entries) const {
    std::vector<Match> out;
    if (matcher.empty()) return out;
    Words words(matcher, *this);
    for (const uint32_t i : entries) {
        bool hidden = false;
        if (const auto m = score(matcher, words, i, &hidden); m && !hidden) out.push_back(*m);
    }
    return out;
}

std::vector<FileIndex::Match> FileIndex::search(const FuzzyMatcher& matcher, size_t limit, SearchState* state, Want want,
                                                Totals* totals, bool with_ignored) const {
    std::vector<Match> matches;
    if (matcher.empty()) return matches;
    const std::wstring& query = matcher.folded_query();
    // Two letters are only looked for at the start of a folder's words, three anywhere in them.
    const bool narrow = state && state->generation == generation_ && !state->query.empty() && query.starts_with(state->query) &&
                        state->words == matcher.words().size() &&
                        (state->words == 1 || query == state->query || state->query.size() - (state->query.rfind(L' ') + 1) >= 3);
    const size_t count = narrow ? state->matched.size() : entries_.size();
    auto entry_at = [&](size_t i) { return narrow ? state->matched[i] : static_cast<uint32_t>(i); };

    struct Part {
        std::vector<Match> matches;
        std::vector<uint32_t> hidden;  // not shown, but a longer query may match them ("12" -> "12a")
        size_t ignored = 0;
    };
    const bool leave_out = !ignore_.empty() && !with_ignored;
    auto scan = [&](const FuzzyMatcher& m, size_t from, size_t to, Part& out) {
        Words words(m, *this);
        for (size_t k = from; k < to; ++k) {
            const uint32_t i = entry_at(k);
            if (words.words.empty() && (entries_[i].mask & m.mask()) != m.mask()) continue;
            bool hidden = false;
            const auto hit = score(m, words, i, &hidden);
            if (!hit) continue;
            if (!hidden && leave_out && ignored(i)) {
                hidden = true;
                if (!hit->scattered && (want == Want::All || is_dir(i) == (want == Want::Folders))) ++out.ignored;
            }
            if (hidden) out.hidden.push_back(i);
            else out.matches.push_back(*hit);
        }
    };
    constexpr size_t kParallelMin = 8000;  // below this, starting threads costs more than it saves
    const size_t threads = count < kParallelMin ? 1 : std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8);
    std::vector<Part> parts(threads);
    if (threads == 1) {
        scan(matcher, 0, count, parts[0]);
    } else {
        // Each thread gets its own matcher (it keeps scratch buffers) and a contiguous slice.
        std::vector<std::thread> pool;
        const size_t step = (count + threads - 1) / threads;
        for (size_t t = 1; t < threads; ++t)
            pool.emplace_back([&, t] { scan(FuzzyMatcher(query), std::min(count, t * step), std::min(count, (t + 1) * step), parts[t]); });
        scan(matcher, 0, std::min(count, step), parts[0]);
        for (auto& th : pool) th.join();
    }
    if (state) {
        std::vector<uint32_t> matched;
        for (const auto& p : parts) {
            for (const auto& m : p.matches) matched.push_back(m.entry);
            matched.insert(matched.end(), p.hidden.begin(), p.hidden.end());
        }
        state->matched = std::move(matched);
        state->query = query;
        state->words = matcher.words().size();
        state->generation = generation_;
    }
    if (threads == 1) matches = std::move(parts[0].matches);
    else
        for (auto& p : parts) matches.insert(matches.end(), p.matches.begin(), p.matches.end());

    if (totals) {
        *totals = {};
        for (const auto& p : parts) totals->ignored += p.ignored;
        for (const auto& m : matches)
            if (!m.scattered) ++(is_dir(m.entry) ? totals->folders : totals->files);
    }
    if (want != Want::All) std::erase_if(matches, [&](const Match& m) { return is_dir(m.entry) != (want == Want::Folders); });

    auto better = [this](const Match& a, const Match& b) {
        if (a.scattered != b.scattered) return b.scattered;
        if (a.score != b.score) return a.score > b.score;
        const Entry &x = entries_[a.entry], &y = entries_[b.entry];
        if (x.name_len != y.name_len) return x.name_len < y.name_len;
        // The same name in many folders: the shorter path first, then by name.
        const uint32_t dx = dirs_[x.dir].len, dy = dirs_[y.dir].len;
        if (dx != dy) return dx < dy;
        if (x.dir != y.dir) return dir_path(x.dir) < dir_path(y.dir);
        return a.entry < b.entry;
    };
    if (matches.size() > limit) {
        std::nth_element(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(limit), matches.end(), better);
        matches.resize(limit);
    }
    std::sort(matches.begin(), matches.end(), better);
    return matches;
}

FileIndex FileIndex::from_paths(const std::vector<std::wstring>& paths, const IndexRoot& root, const IndexOptions& options) {
    FileIndex index;
    index.roots_ = {root};
    index.exclude_dirs_ = options.exclude_dirs;
    index.last_dirs_ = options.last_dirs;
    index.add_dir(root.path.wstring(), 0, false, root.max_depth);
    const std::wstring root_key = dir_key(root.path.wstring());
    for (const auto& p : paths) {
        const auto [dir, name] = split_path(p);
        auto id = index.dir_id(dir);
        if (!id) {
            bool last = false;  // a build folder anywhere between the root and the file
            for (std::wstring_view rest = dir; dir_key(rest).size() > root_key.size() && !last; rest = split_path(rest).first)
                last = matches_any(options.last_dirs, fold(split_path(rest).second));
            id = index.add_dir(dir, 0, last, root.max_depth);
        }
        index.add(*id, name, false, root.bonus, index.dirs_[*id].last);
    }
    return index;
}

// ---------------------------------------------------------------------------------------------
// Incremental updates

template <typename F>
void FileIndex::for_each_child(uint32_t dir, F&& f) const {
    const Dir& d = dirs_[dir];
    for (uint32_t i = d.first; i < d.first + d.count; ++i)
        if (!(entries_[i].flags & kRemoved)) f(i);
    if (const auto it = extra_.find(dir); it != extra_.end())
        for (const uint32_t i : it->second)
            if (!(entries_[i].flags & kRemoved)) f(i);
}

std::optional<uint32_t> FileIndex::find_entry(std::wstring_view path) const {
    const auto [dir, name] = split_path(path);
    const auto id = dir_id(dir);
    if (!id || name.empty()) return std::nullopt;
    const std::wstring folded = fold(name);
    std::optional<uint32_t> found;
    for_each_child(*id, [&](uint32_t i) {
        if (!found && folded_name(i) == folded) found = i;
    });
    return found;
}

uint64_t FileIndex::new_generation() {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
}

const IndexRoot* FileIndex::accepting_root(std::wstring_view dir, std::wstring_view folded_name) const {
    const std::wstring key = dir_key(dir);
    const IndexRoot* best = nullptr;
    size_t best_len = 0;
    for (const auto& r : roots_) {
        const std::wstring root = dir_key(r.path.wstring());
        if (!is_below(key, root) || (best && root.size() <= best_len)) continue;
        if (!r.include.empty() && !matches_any(r.include, folded_name)) continue;
        best = &r;
        best_len = root.size();
    }
    return best;
}

bool FileIndex::left_out(uint32_t dir, std::wstring_view folded_name) const {
    const IndexRoot& root = roots_[dirs_[dir].root];
    return !root.skip.empty() && matches_any(root.skip, folded_name) && key(dir) == dir_key(root.path.wstring());
}

bool FileIndex::wants(std::wstring_view path) const {
    const auto [dir, name] = split_path(path);
    const auto id = dir_id(dir);
    if (!id || name.empty()) return false;
    const std::wstring folded = fold(name);
    if (always_skipped(folded, false) || left_out(*id, folded)) return false;
    return !dirs_[*id].last || !(compiler_file(folded) || compiler_dir(folded));
}

bool FileIndex::add_file(std::wstring_view path) {
    if (!wants(path) || find_entry(path)) return false;
    const auto [dir, name] = split_path(path);
    const uint32_t id = *dir_id(dir);
    const IndexRoot* root = accepting_root(dir, fold(name));
    if (!root) return false;
    add(id, name, false, root->bonus, dirs_[id].last);
    generation_ = new_generation();
    return true;
}

bool FileIndex::add_folder(std::wstring_view path) {
    while (path.size() > 1 && (path.back() == L'\\' || path.back() == L'/')) path.remove_suffix(1);
    const auto [dir, name] = split_path(path);
    const auto parent = dir_id(dir);
    const std::wstring folded = fold(name);
    if (!parent || always_skipped(folded, true) || left_out(*parent, folded) || find_entry(path)) return false;
    const auto last = enters(folded, dirs_[*parent].last);
    if (!last) return false;
    const uint16_t root_id = dirs_[*parent].root;
    const IndexRoot& root = roots_[root_id];
    add(*parent, name, true, root.bonus, *last);
    if (const size_t left = dirs_[*parent].left; left > 0) add_dir(path, root_id, *last, left - 1);
    generation_ = new_generation();
    return true;
}

void FileIndex::drop(uint32_t e) {
    entries_[e].flags |= kRemoved;
    ++removed_;
}

bool FileIndex::remove(std::wstring_view path) {
    const size_t before = removed_;
    if (const auto e = find_entry(path)) drop(*e);
    if (const auto id = dir_id(path)) {
        // Deleting a tree reports its files and folders one by one, moving it only the top folder.
        bool folders = false;
        for_each_child(*id, [&](uint32_t i) { folders |= is_dir(i); });
        const std::wstring_view top = key(*id);
        for (uint32_t d = folders ? 0 : *id; d < (folders ? dirs_.size() : *id + 1); ++d) {
            if (dirs_[d].gone || !is_below(key(d), top)) continue;
            for_each_child(d, [this](uint32_t i) { drop(i); });
            dirs_[d].gone = true;
        }
    }
    if (removed_ == before) return false;
    generation_ = new_generation();
    return true;
}

bool FileIndex::is_indexed_dir(std::wstring_view path) const { return dir_id(path).has_value(); }

bool FileIndex::is_last_dir(std::wstring_view path) const {
    const auto id = dir_id(path);
    return id && dirs_[*id].last;
}

bool FileIndex::under_root(std::wstring_view path) const {
    const std::wstring key = dir_key(path);
    return std::any_of(roots_.begin(), roots_.end(), [&](const IndexRoot& r) { return is_below(key, dir_key(r.path.wstring())); });
}

// ---------------------------------------------------------------------------------------------
// Disk cache

namespace {

constexpr uint32_t kMagic = 0x4946'4D4B;  // "KMFI"
constexpr uint32_t kVersion = 3;

uint64_t fnv(uint64_t h, const void* data, size_t n) {
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

class Writer {
public:
    template <class T>
    void put(const T& v) {
        out.append(reinterpret_cast<const char*>(&v), sizeof(T));
    }
    void put_wstr(std::wstring_view s) {
        put(static_cast<uint32_t>(s.size()));
        out.append(reinterpret_cast<const char*>(s.data()), s.size() * sizeof(wchar_t));
    }
    std::string out;
};

class Reader {
public:
    explicit Reader(std::string_view d) : data(d) {}
    template <class T>
    bool get(T* v) {
        if (data.size() - pos < sizeof(T)) return false;
        std::memcpy(v, data.data() + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }
    template <class S>  // std::wstring, or std::vector<wchar_t>
    bool get_wstr(S* s) {
        uint32_t n = 0;
        if (!get(&n) || (data.size() - pos) / sizeof(wchar_t) < n) return false;
        s->resize(n);
        if (n) std::memcpy(s->data(), data.data() + pos, n * sizeof(wchar_t));
        pos += n * sizeof(wchar_t);
        return true;
    }
    std::string_view data;
    size_t pos = 0;
};

}  // namespace

uint64_t FileIndex::config_hash(const std::vector<IndexRoot>& roots, const IndexOptions& options) {
    uint64_t h = 1469598103934665603ull;
    auto add_str = [&](std::wstring_view s) {
        h = fnv(h, s.data(), s.size() * sizeof(wchar_t));
        h = fnv(h, "|", 1);
    };
    for (const auto& r : roots) {
        add_str(r.path.wstring());
        h = fnv(h, &r.bonus, sizeof(r.bonus));
        h = fnv(h, &r.max_depth, sizeof(r.max_depth));
        h = fnv(h, &r.kind, sizeof(r.kind));
        for (const auto& g : r.include) add_str(g);
        add_str(L"#");
        for (const auto& g : r.skip) add_str(g);
        add_str(L"#");
    }
    for (const auto& g : options.exclude_dirs) add_str(g);
    add_str(L"#");
    for (const auto& g : options.last_dirs) add_str(g);
    add_str(L"#");
    for (const auto& g : options.project_exclude) add_str(g);
    h = fnv(h, &options.max_entries, sizeof(options.max_entries));
    h = fnv(h, &options.max_last, sizeof(options.max_last));
    h = fnv(h, &options.project_depth, sizeof(options.project_depth));
    const uint32_t wchar_size = sizeof(wchar_t);
    return fnv(h, &wchar_size, sizeof(wchar_size));
}

std::string FileIndex::serialize(uint64_t hash) const {
    Writer w;
    w.put(kMagic);
    w.put(kVersion);
    w.put(hash);
    w.put(static_cast<uint8_t>(truncated_));
    w.put(static_cast<uint32_t>(dirs_.size()));
    for (size_t i = 0; i < dirs_.size(); ++i) {
        w.put_wstr(dir_path(static_cast<uint32_t>(i)));
        w.put(dirs_[i].root);
        w.put(static_cast<uint8_t>((dirs_[i].last ? 1 : 0) | (dirs_[i].gone ? 2 : 0)));
        w.put(dirs_[i].left);
    }
    w.put_wstr({names_.data(), names_.size()});
    uint32_t live = 0;
    for (const auto& e : entries_) live += !(e.flags & kRemoved);
    w.put(live);
    for (const auto& e : entries_) {
        if (e.flags & kRemoved) continue;
        w.put(e.name_off);
        w.put(e.name_len);
        w.put(static_cast<uint8_t>(e.flags & ~kPlain));
        w.put(e.bonus);
        w.put(e.dir);
    }
    return std::move(w.out);
}

std::optional<FileIndex> FileIndex::deserialize(std::string_view data, uint64_t hash, const std::vector<IndexRoot>& roots,
                                                const IndexOptions& options) {
    Reader r(data);
    uint32_t magic = 0, version = 0, dirs = 0, count = 0;
    uint64_t stored_hash = 0;
    uint8_t truncated = 0;
    if (!r.get(&magic) || magic != kMagic || !r.get(&version) || version != kVersion || !r.get(&stored_hash) || stored_hash != hash ||
        !r.get(&truncated) || !r.get(&dirs))
        return std::nullopt;
    FileIndex index;
    index.roots_ = roots;
    index.exclude_dirs_ = options.exclude_dirs;
    index.last_dirs_ = options.last_dirs;
    index.truncated_ = truncated != 0;
    for (uint32_t i = 0; i < dirs; ++i) {
        std::wstring dir;
        uint16_t root = 0;
        uint8_t flags = 0, left = 0;
        if (!r.get_wstr(&dir) || !r.get(&root) || !r.get(&flags) || !r.get(&left) || root >= roots.size()) return std::nullopt;
        if (index.add_dir(dir, root, flags & 1, left) != i) return std::nullopt;  // twice the same folder
        index.dirs_[i].gone = flags & 2;
    }
    if (!r.get_wstr(&index.names_) || !r.get(&count)) return std::nullopt;
    index.entries_.reserve(std::min<size_t>(count, data.size() / 12));  // 12 bytes each, unless it is damaged
    for (uint32_t i = 0; i < count; ++i) {
        Entry e{};
        if (!r.get(&e.name_off) || !r.get(&e.name_len) || !r.get(&e.flags) || !r.get(&e.bonus) || !r.get(&e.dir)) return std::nullopt;
        if (e.dir >= dirs || static_cast<size_t>(e.name_off) + e.name_len > index.names_.size()) return std::nullopt;
        e.flags &= static_cast<uint8_t>(~kPlain);
        e.mask = char_mask(index.fold_name(e));
        index.attach(e);
    }
    return index;
}

}  // namespace kamil
