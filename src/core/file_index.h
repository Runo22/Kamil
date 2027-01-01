#pragma once

// Compact in-memory index of files and folders under the configured search folders.
//
// Items for apps and repos are full `Item` objects, but there can be hundreds of thousands of
// files, so they live here as small fixed records plus shared string pools (24 bytes + name, and
// 60 bytes + path for each folder). Searching returns entry ids; only the few visible results become Items.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/fuzzy.h"
#include "core/ignore.h"

namespace kamil {

// What is taken from a root. The roots are read in this order and build outputs (IndexOptions::last_dirs) after all of
// them: when max_entries is reached, what was asked for least is missing.
enum class RootKind : uint8_t {
    Folder,    // search.folders: everything, max_depth levels deep
    Projects,  // dev.project_roots: only what lies in a project (a folder with .git or CMakeLists.txt); max_depth says
               // how many levels down projects are looked for
    Home,      // the user's folder: everything
};

struct IndexRoot {
    std::filesystem::path path;
    int bonus = 0;         // added to the score of everything below it (folder priority)
    size_t max_depth = 6;
    std::vector<std::wstring> include = {};  // folded globs for file names; empty = every file
    RootKind kind = RootKind::Folder;
    std::vector<std::wstring> skip = {};  // folded globs for names directly in the root that are left out (AppData)
};

// A folder that is watched with everything below it.
struct WatchedFolder {
    std::filesystem::path path;
    std::vector<std::wstring> skip;   // IndexRoot::skip
    std::vector<std::wstring> inner;  // watched folders below it: relative to it, folded
    // Whether a change of this name (relative to `path`) counts. Not in what is skipped, where something is written all the
    // time, nor in a folder with a watch of its own: that one reports it.
    bool reports(std::wstring_view name) const;
};
// One for each root. Also for a root in another one: it may be a link to another disk, and the outer watch sees nothing of
// what happens there.
std::vector<WatchedFolder> watched_folders(const std::vector<IndexRoot>& roots);

struct IndexOptions {
    std::vector<std::wstring> exclude_dirs;  // folded globs matched against directory names: not entered
    // Build outputs ("out", "build"): entered after everything else and listed after everything else. They
    // win over exclude_dirs. What only a compiler reads (.obj, CMakeFiles) is left out below them. Those of any
    // other name ("build-debug", "x64\\Debug") are known by what CMake and MSBuild leave in them.
    std::vector<std::wstring> last_dirs;
    std::vector<std::wstring> project_exclude;  // not entered while looking for projects (dev.scan_exclude)
    size_t project_depth = 12;  // levels below the folder of a git repository, whatever its root's depth is
    size_t max_entries = 300'000;
    size_t max_last = 100'000;  // of these, below last_dirs
};

class FileIndex {
public:
    FileIndex() = default;
    FileIndex(FileIndex&&) = default;
    FileIndex& operator=(FileIndex&&) = default;
    FileIndex(const FileIndex&) = delete;  // tens of megabytes: never by accident
    FileIndex& operator=(const FileIndex&) = delete;

    // Walks the roots of a kind level by level, all of them at the same time: when max_entries cuts it short, the
    // deepest folders are missing and not a whole root. `cancel` may abort a long scan (the partial index is
    // returned).
    static FileIndex build(const std::vector<IndexRoot>& roots, const IndexOptions& options,
                           const std::atomic<bool>* cancel = nullptr);

    // An index of the given paths without touching the disk (benchmarks and tests). Paths are
    // "dir\\name"; every distinct dir must be listed before its files.
    static FileIndex from_paths(const std::vector<std::wstring>& paths, const IndexRoot& root, const IndexOptions& options = {});

    size_t size() const { return entries_.size() - removed_; }  // live entries
    size_t memory() const;                                      // bytes
    bool truncated() const { return truncated_; }               // max_entries was reached before the last folder
    const std::vector<IndexRoot>& roots() const { return roots_; }

    // Incremental updates from a directory watcher. A file or folder is added only when its folder is part
    // of the index (so excluded folders and the depth limit keep working) and its name passes the
    // root's include globs. Returns whether the index changed.
    bool add_file(std::wstring_view path);
    bool add_folder(std::wstring_view path);  // without its contents
    bool remove(std::wstring_view path);      // a folder: with everything below it
    // Whether a new entry of this name could be added at all, without touching the disk: its folder is in
    // the index and the name is not one that is always left out.
    bool wants(std::wstring_view path) const;
    // True when `path` is a folder of the index whose contents are listed in it.
    bool is_indexed_dir(std::wstring_view path) const;
    // ... and it is a build output or below one (IndexOptions::last_dirs).
    bool is_last_dir(std::wstring_view path) const;
    // True when `path` lies under one of the roots (changes there are relevant at all).
    bool under_root(std::wstring_view path) const;
    // The entry of a full path (folded compare), if it is in the index: no disk access.
    std::optional<uint32_t> lookup(std::wstring_view path) const { return find_entry(path); }

    // What the user does not want to see (search.ignore). It stays in the index: switched off again, it is there at once.
    void set_ignore(IgnoreRules rules);
    bool ignored(uint32_t e) const;
    // Folders of these names (folded globs) and how many files are below them, most first. Of one in another only the outer
    // one, of the same name in several places the sum.
    struct NamedFolder {
        std::wstring name;
        size_t files = 0;
    };
    std::vector<NamedFolder> folders_named(std::span<const std::wstring_view> globs) const;

    // Disk cache: the index is shown right after start, before the rescan finishes. The hash of
    // roots + options is stored; a cache built with other settings is not loaded.
    static uint64_t config_hash(const std::vector<IndexRoot>& roots, const IndexOptions& options);
    std::string serialize(uint64_t config_hash) const;
    static std::optional<FileIndex> deserialize(std::string_view data, uint64_t config_hash, const std::vector<IndexRoot>& roots,
                                                const IndexOptions& options);

    struct Match {
        uint32_t entry = 0;
        int score = 0;
        bool scattered = false;  // letters picked from all over the name (FuzzyMatcher::scattered): a last resort
    };
    // Narrowing while typing: a query that extends the previous one can only match entries the
    // previous one matched, so only those are searched again. Not across the start of another word: it may
    // be the file's name, while the words so far are its folder ("sensor m").
    struct SearchState {
        std::wstring query;  // folded query of `matched`
        size_t words = 0;
        uint64_t generation = 0;
        std::vector<uint32_t> matched;
    };
    enum class Want { All, Files, Folders };
    struct Totals {  // every match, also those beyond the limit; scattered ones are not counted
        size_t files = 0, folders = 0;
        size_t ignored = 0;  // of those that were asked for, left out by set_ignore()
    };
    // Best `limit` entries for the query: fuzzy score on the name + folder priority + a small bonus for
    // runnable scripts. Of several words some may be in the folders above instead ("sensor main" finds
    // sensor\main.cpp). Sorted best first, then the shorter name, then the shorter path; scattered matches
    // come last. Large indexes are searched on several threads.
    std::vector<Match> search(const FuzzyMatcher& matcher, size_t limit, SearchState* state = nullptr, Want want = Want::All,
                              Totals* totals = nullptr, bool with_ignored = false) const;
    // The same for some entries only, unsorted: files that are used often must not get lost among many of
    // their name.
    std::vector<Match> match(const FuzzyMatcher& matcher, std::span<const uint32_t> entries) const;

    std::wstring_view name(uint32_t e) const;
    std::wstring_view folded_name(uint32_t e) const;
    std::wstring_view dir(uint32_t e) const { return dir_path(entries_[e].dir); }
    std::wstring path(uint32_t e) const;
    bool is_dir(uint32_t e) const { return entries_[e].flags & kDir; }
    bool is_script(uint32_t e) const { return entries_[e].flags & kScript; }
    bool is_last(uint32_t e) const { return entries_[e].flags & kLast; }
    int bonus(uint32_t e) const { return entries_[e].bonus; }

private:
    enum : uint8_t { kDir = 1, kScript = 2, kRemoved = 4, kLast = 8, kPlain = 16 /* not in the cache file */ };
    struct Entry {
        uint32_t name_off;
        uint32_t folded_off;  // kPlain: the name has no capital letters and is its own folded form
        uint32_t dir;
        uint16_t name_len;
        uint8_t flags;
        int8_t bonus;
        uint64_t mask;
    };
    struct Words;  // the query's words, and which of them each folder has

    void add(uint32_t dir, std::wstring_view name, bool is_dir, int bonus, bool last);
    std::wstring_view fold_name(Entry& e);
    void attach(const Entry& e);
    uint32_t add_dir(std::wstring_view path, uint16_t root, bool last, size_t left);
    std::optional<uint32_t> find_entry(std::wstring_view path) const;
    std::optional<uint32_t> dir_id(std::wstring_view path) const;
    template <typename F>
    void for_each_child(uint32_t dir, F&& f) const;
    // `hidden`: it matches, but only with a number torn apart.
    std::optional<Match> score(const FuzzyMatcher& matcher, Words& words, uint32_t entry, bool* hidden) const;
    // Whether a folder of this name is part of the index: nullopt: no, true: listed last.
    std::optional<bool> enters(std::wstring_view folded_name, bool below_last) const;
    // The root that takes a file of this name in this folder; nullptr: none does.
    const IndexRoot* accepting_root(std::wstring_view dir, std::wstring_view folded_name) const;
    bool left_out(uint32_t dir, std::wstring_view folded_name) const;  // IndexRoot::skip
    void drop(uint32_t e);                                             // a live entry

    std::vector<wchar_t> names_;   // original names, back to back
    std::vector<wchar_t> folded_;  // folded names, of those that differ
    std::vector<Entry> entries_;
    struct Dir {
        uint32_t text = 0;              // its path in dir_paths_, its key (dir_key) at the same place in dir_keys_
        uint32_t len = 0, key_len = 0;
        uint32_t first = 0, count = 0;  // its entries that lie together (a scan adds a folder at a time)
        uint16_t root = 0;
        bool last = false;
        bool gone = false;              // removed since the scan
        uint8_t left = 0;               // how many levels below it belong to the index
    };
    std::vector<Dir> dirs_;
    std::vector<wchar_t> dir_paths_, dir_keys_;
    std::vector<uint32_t> dir_slots_;  // a hash table of the keys: id + 1, 0: free; its size is a power of two
    std::wstring_view dir_path(uint32_t d) const { return {dir_paths_.data() + dirs_[d].text, dirs_[d].len}; }
    std::wstring_view key(uint32_t d) const { return {dir_keys_.data() + dirs_[d].text, dirs_[d].key_len}; }
    size_t slot_of(std::wstring_view key) const;  // where it is, or the free place for it
    void set_path(Dir& d, std::wstring_view path, std::wstring_view key);
    std::unordered_map<uint32_t, std::vector<uint32_t>> extra_;     // entries of a folder that were added later
    std::vector<IndexRoot> roots_;
    std::vector<std::wstring> exclude_dirs_, last_dirs_;
    IgnoreRules ignore_;
    std::vector<uint8_t> ignored_dirs_;  // by folder: it, or one above it
    bool dir_ignored(uint32_t dir) const;
    size_t removed_ = 0;
    static uint64_t new_generation();
    uint64_t generation_ = new_generation();  // changes whenever the entries change (invalidates SearchState)
    bool truncated_ = false;
};

// Extensions Kamil runs directly (Enter = run, Alt+E = edit).
bool is_script_extension(std::wstring_view ext_folded);

}  // namespace kamil
