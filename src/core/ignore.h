#pragma once

// What a search leaves out. Two sources: the user's own list, and the .gitignore files of the projects.

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kamil {

// The user's list (search.ignore), as it is typed and clicked together: "third_party" is a folder or file of that name,
// wherever it is, "*.map" and ".map" are files, "sensor/Drivers" is that folder in sensor. '*' and '?', any case, either slash.
class IgnoreRules {
public:
    IgnoreRules() = default;
    explicit IgnoreRules(const std::vector<std::wstring>& patterns);
    bool empty() const noexcept { return rules_.empty(); }
    // Whether a rule names this very entry. `path`: whole and folded, with '\\'; `name`: where its last part begins.
    bool names(std::wstring_view path, size_t name) const;
    bool has_paths() const noexcept { return paths_; }  // some look at the folders above as well: names() needs the whole path
    // ... or a folder that it lies in. Only the parts from `from` on count: where the user keeps the projects is no rule's business.
    bool covers(std::wstring_view path, size_t from) const;

private:
    std::vector<std::vector<std::wstring>> rules_;  // folded globs, one for each part of the path, the entry's own last
    bool paths_ = false;
};

// A pattern as it is kept: "  ./third_party/ " -> "third_party", "docs/**" -> "docs". Empty: it says nothing, or everything ("*").
std::wstring clean_ignore_pattern(std::wstring_view typed);

// One .gitignore file: the last line that fits decides, "!" takes back, a '/' inside ties it to the file's folder.
class GitIgnore {
public:
    static GitIgnore parse(std::string_view text);
    bool empty() const noexcept { return rules_.empty(); }
    enum class Says : uint8_t { Nothing, Ignore, Keep };
    // `path`: of the entry below the folder of the file, folded, with '\\'.
    Says match(std::wstring_view path, bool is_dir) const;

private:
    struct Rule {
        std::vector<std::wstring> parts;  // "**": any number of folders
        bool keep = false, dir_only = false, anywhere = false;  // anywhere: one part, at any depth
    };
    bool fits(const Rule& rule, std::wstring_view path, std::wstring_view name, bool is_dir) const;
    std::vector<Rule> rules_;
    // Most lines are a plain name or an extension: looked up instead of tried one by one. Indexes into rules_.
    std::unordered_map<std::wstring, std::vector<uint32_t>> names_, extensions_;
    std::vector<uint32_t> others_;
};

}  // namespace kamil
