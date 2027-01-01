#include "core/ignore.h"

#include <algorithm>
#include <optional>

#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kSlash = L'\\';

bool has_wildcard(std::wstring_view s) { return s.find_first_of(L"*?[\\") != std::wstring_view::npos; }

// '*', '?', "[a-z]", "[!a]" and "\x" within one part of a path.
bool part_matches(std::wstring_view p, std::wstring_view t) {
    size_t i = 0, j = 0, star = std::wstring_view::npos, mark = 0;
    auto one = [&](size_t& at, wchar_t c) -> bool {  // the pattern's next character; `at` moves behind it when it fits
        if (at >= p.size()) return false;
        if (p[at] == L'?') return ++at, true;
        if (p[at] == L'\\' && at + 1 < p.size()) return p[at + 1] == c ? (at += 2, true) : false;
        if (p[at] == L'[') {
            size_t k = at + 1;
            const bool no = k < p.size() && (p[k] == L'!' || p[k] == L'^');
            if (no) ++k;
            bool in = false;
            const size_t first = k;
            for (; k < p.size() && (p[k] != L']' || k == first); ++k) {
                if (p[k] == L'\\' && k + 1 < p.size()) ++k;
                const wchar_t low = p[k];
                wchar_t high = low;
                if (k + 2 < p.size() && p[k + 1] == L'-' && p[k + 2] != L']') high = p[k += 2];
                in |= c >= low && c <= high;
            }
            if (k < p.size()) return in != no ? (at = k + 1, true) : false;
        }
        return p[at] == c ? (++at, true) : false;
    };
    while (j < t.size()) {
        if (i < p.size() && p[i] == L'*') {
            star = ++i;
            mark = j;
        } else if (one(i, t[j])) {
            ++j;
        } else if (star != std::wstring_view::npos) {
            i = star;
            j = ++mark;
        } else {
            return false;
        }
    }
    while (i < p.size() && p[i] == L'*') ++i;
    return i == p.size();
}

bool parts_match(const std::vector<std::wstring>& parts, size_t at, std::wstring_view path) {
    for (;; ++at) {
        if (at == parts.size()) return path.empty();
        if (parts[at] == L"**") {
            if (at + 1 == parts.size()) return !path.empty();  // "x/**": what is in x, not x itself
            for (;;) {
                if (parts_match(parts, at + 1, path)) return true;
                const size_t slash = path.find(kSlash);
                if (slash == std::wstring_view::npos) return false;
                path.remove_prefix(slash + 1);
            }
        }
        if (path.empty()) return false;
        const size_t slash = path.find(kSlash);
        if (!part_matches(parts[at], path.substr(0, slash))) return false;
        path = slash == std::wstring_view::npos ? std::wstring_view() : path.substr(slash + 1);
    }
}

std::vector<std::wstring> split(std::wstring_view s, wchar_t at) {
    std::vector<std::wstring> out;
    for (size_t from = 0; from <= s.size();) {
        const size_t to = std::min(s.find(at, from), s.size());
        if (to > from) out.emplace_back(s.substr(from, to - from));
        from = to + 1;
    }
    return out;
}

}  // namespace

std::wstring clean_ignore_pattern(std::wstring_view typed) {
    std::wstring s(trim(typed));
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    std::replace(s.begin(), s.end(), L'/', kSlash);
    std::vector<std::wstring> parts = split(s, kSlash);
    std::erase_if(parts, [](const std::wstring& p) { return p == L"." || trim(std::wstring_view(p)).empty(); });
    auto all = [](const std::wstring& p) { return p == L"**" || p == L"*" || p == L"*.*"; };
    while (!parts.empty() && all(parts.front())) parts.erase(parts.begin());
    while (!parts.empty() && all(parts.back())) parts.pop_back();
    std::wstring out;
    for (const std::wstring& p : parts) out += (out.empty() ? L"" : L"/") + p;
    return out;
}

IgnoreRules::IgnoreRules(const std::vector<std::wstring>& patterns) {
    for (const std::wstring& typed : patterns)
        if (std::vector<std::wstring> parts = split(fold(clean_ignore_pattern(typed)), L'/'); !parts.empty()) {
            paths_ |= parts.size() > 1;
            rules_.push_back(std::move(parts));
        }
}

bool IgnoreRules::names(std::wstring_view path, size_t name) const {
    for (const auto& rule : rules_) {
        size_t begin = name, end = path.size(), part = rule.size();
        for (;;) {
            const std::wstring& glob = rule[--part];
            const std::wstring_view text = path.substr(begin, end - begin);
            // ".map": the files of that type, or what is called so (".vs").
            const bool type = part + 1 == rule.size() && glob.size() > 1 && glob.front() == L'.' && text.ends_with(glob);
            if (!type && !glob_match(glob, text)) break;
            if (part == 0) return true;
            if (begin < 2) break;  // no folder above it
            end = begin - 1;
            const size_t slash = path.rfind(kSlash, end - 1);
            begin = slash == std::wstring_view::npos ? 0 : slash + 1;
        }
    }
    return false;
}

bool IgnoreRules::covers(std::wstring_view path, size_t from) const {
    if (rules_.empty()) return false;
    while (from < path.size()) {
        const size_t end = std::min(path.find(kSlash, from), path.size());
        if (names(path.substr(0, end), from)) return true;
        from = end + 1;
    }
    return false;
}

GitIgnore GitIgnore::parse(std::string_view text) {
    GitIgnore out;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        std::wstring line = fold(widen(text.substr(0, end)));
        text.remove_prefix(std::min(end + 1, text.size()));
        while (!line.empty() && (line.back() == L'\r' || line.back() == L'\t' || (line.back() == L' ' && !line.ends_with(L"\\ ")))) line.pop_back();
        if (line.empty() || line.front() == L'#') continue;
        Rule rule;
        if (line.front() == L'!') {
            rule.keep = true;
            line.erase(0, 1);
        } else if (line.starts_with(L"\\#") || line.starts_with(L"\\!")) {
            line.erase(0, 1);
        }
        while (!line.empty() && line.back() == L'/') {
            rule.dir_only = true;
            line.pop_back();
        }
        if (line.empty()) continue;
        rule.anywhere = line.find(L'/') == std::wstring::npos;
        rule.parts = split(line, L'/');
        if (rule.parts.empty()) continue;
        // "**/x" is x at any depth.
        if (rule.parts.size() == 2 && rule.parts.front() == L"**" && rule.parts.back() != L"**") {
            rule.parts.erase(rule.parts.begin());
            rule.anywhere = true;
        }
        const uint32_t index = static_cast<uint32_t>(out.rules_.size());
        const std::wstring& name = rule.parts.front();
        if (rule.anywhere && !has_wildcard(name)) out.names_[name].push_back(index);
        else if (rule.anywhere && name.size() > 2 && name.starts_with(L"*.") && !has_wildcard(std::wstring_view(name).substr(2)) && name.find(L'.', 2) == std::wstring::npos)
            out.extensions_[name.substr(2)].push_back(index);
        else out.others_.push_back(index);
        out.rules_.push_back(std::move(rule));
    }
    return out;
}

bool GitIgnore::fits(const Rule& rule, std::wstring_view path, std::wstring_view name, bool is_dir) const {
    if (rule.dir_only && !is_dir) return false;
    return rule.anywhere ? part_matches(rule.parts.front(), name) : parts_match(rule.parts, 0, path);
}

GitIgnore::Says GitIgnore::match(std::wstring_view path, bool is_dir) const {
    const std::wstring_view name = path.substr(path.rfind(kSlash) + 1);
    std::optional<uint32_t> last;
    auto take = [&](const std::unordered_map<std::wstring, std::vector<uint32_t>>& map, std::wstring_view key) {
        if (map.empty()) return;
        const auto at = map.find(std::wstring(key));
        if (at == map.end()) return;
        for (const uint32_t i : at->second)
            if ((!last || i > *last) && (!rules_[i].dir_only || is_dir)) last = i;
    };
    take(names_, name);
    if (const size_t dot = name.rfind(L'.'); dot != std::wstring_view::npos) take(extensions_, name.substr(dot + 1));
    for (size_t k = others_.size(); k-- > 0 && (!last || others_[k] > *last);)
        if (fits(rules_[others_[k]], path, name, is_dir)) {
            last = others_[k];
            break;
        }
    return !last ? Says::Nothing : rules_[*last].keep ? Says::Keep : Says::Ignore;
}

}  // namespace kamil
