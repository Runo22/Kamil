#include "core/environment.h"

#include <algorithm>

#include "core/search.h"
#include "core/text.h"

namespace kamil {

std::vector<std::wstring> path_entries(std::wstring_view value) {
    std::vector<std::wstring> out;
    std::wstring entry;
    bool quoted = false;
    auto finish = [&] {
        if (!trim(std::wstring_view(entry)).empty()) out.push_back(entry);  // ";;"
        entry.clear();
    };
    for (const wchar_t c : value) {
        if (c == L'"') quoted = !quoted;  // a folder with a ';' in its name
        if (c == L';' && !quoted) finish();
        else entry += c;
    }
    finish();
    return out;
}

std::wstring path_entry_folder(std::wstring_view entry) {
    std::wstring dir;
    for (const wchar_t c : trim(entry))
        if (c != L'"') dir += c;
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    return dir;
}

namespace {

std::wstring join(const std::vector<std::wstring>& entries) {
    std::wstring out;
    for (const auto& e : entries) out += (out.empty() ? L"" : L";") + e;
    return out;
}

bool has(const std::vector<std::wstring>& entries, const std::wstring& entry) {
    const std::wstring folder = normalize_folder(path_entry_folder(entry));
    return std::any_of(entries.begin(), entries.end(), [&](const std::wstring& e) { return normalize_folder(path_entry_folder(e)) == folder; });
}

}  // namespace

std::wstring path_with(std::wstring_view value, std::wstring_view folder) {
    std::wstring out(value);
    while (!out.empty() && (out.back() == L';' || out.back() == L' ')) out.pop_back();
    if (!out.empty()) out += L';';
    const bool quote = folder.find(L';') != std::wstring_view::npos;
    out += quote ? L"\"" + std::wstring(folder) + L"\"" : std::wstring(folder);
    return out;
}

std::wstring path_without(std::wstring_view value, const std::vector<size_t>& places) {
    std::vector<std::wstring> entries = path_entries(value), keep;
    for (size_t i = 0; i < entries.size(); ++i)
        if (std::find(places.begin(), places.end(), i) == places.end()) keep.push_back(std::move(entries[i]));
    return join(keep);
}

std::vector<std::pair<std::wstring, std::optional<std::wstring>>> environment_changes(const Environment& before, const Environment& after, const Environment& own) {
    std::vector<std::pair<std::wstring, std::optional<std::wstring>>> out;
    auto value = [](const Environment& e, const std::wstring& name) -> const std::wstring* {
        const auto it = e.find(name);
        return it == e.end() ? nullptr : &it->second;
    };
    for (const auto& [name, now] : after) {
        const std::wstring* mine = value(own, name);
        const std::wstring* then = value(before, name);
        if (mine && *mine == now) continue;
        if (then && *then == now) continue;  // nobody changed it: the process has its own, or was started without it
        if (!mine || (then && *mine == *then)) {
            out.emplace_back(name, now);
        } else if (name == L"PATH") {
            const std::vector<std::wstring> old_entries = path_entries(then ? *then : std::wstring()), new_entries = path_entries(now);
            std::vector<std::wstring> entries = path_entries(*mine);
            std::erase_if(entries, [&](const std::wstring& e) { return has(old_entries, e) && !has(new_entries, e); });
            for (const auto& e : new_entries)
                if (!has(old_entries, e) && !has(entries, e)) entries.push_back(e);
            if (std::wstring joined = join(entries); joined != *mine) out.emplace_back(name, std::move(joined));
        }
    }
    for (const auto& [name, then] : before) {
        const std::wstring* mine = value(own, name);
        if (!value(after, name) && mine && *mine == then) out.emplace_back(name, std::nullopt);
    }
    return out;
}

}  // namespace kamil
