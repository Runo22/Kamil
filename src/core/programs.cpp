#include "core/programs.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "core/path_input.h"
#include "core/search.h"
#include "core/text.h"

namespace kamil {

std::vector<std::wstring> split_path_list(std::wstring_view list) {
    std::vector<std::wstring> out;
    std::unordered_set<std::wstring> seen;
    std::wstring entry;
    bool quoted = false;
    auto finish = [&] {
        std::wstring dir(trim(std::wstring_view(entry)));
        while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
        if (is_absolute_path(dir) && seen.insert(normalize_folder(dir)).second) out.push_back(std::move(dir));
        entry.clear();
    };
    for (const wchar_t c : list) {
        if (c == L'"') quoted = !quoted;  // a folder with a ';' in its name is quoted
        else if (c == L';' && !quoted) finish();
        else entry += c;
    }
    finish();
    return out;
}

std::vector<std::wstring> program_extensions(std::wstring_view pathext) {
    static constexpr std::wstring_view kStarted[] = {L".com", L".exe", L".bat", L".cmd", L".vbs", L".msc", L".py", L".pyw"};
    static constexpr std::wstring_view kAlways[] = {L".ps1", L".cpl"};
    std::vector<std::wstring> out;
    auto add = [&](std::wstring_view ext) {
        if (std::find(out.begin(), out.end(), ext) == out.end()) out.emplace_back(ext);
    };
    const std::wstring folded = fold(pathext);
    for (size_t at = 0; at < folded.size();) {
        const size_t end = std::min(folded.find(L';', at), folded.size());
        const std::wstring_view ext = trim(std::wstring_view(folded).substr(at, end - at));
        if (std::find(std::begin(kStarted), std::end(kStarted), ext) != std::end(kStarted)) add(ext);
        at = end + 1;
    }
    if (out.empty())
        for (const auto ext : {L".com", L".exe", L".bat", L".cmd", L".vbs", L".msc"}) add(ext);
    for (const auto ext : kAlways) add(ext);
    return out;
}

std::vector<std::wstring> programs_on_path(const std::vector<ProgramFolder>& folders, const std::vector<std::wstring>& extensions) {
    std::vector<std::wstring> out;
    std::unordered_set<std::wstring> known;  // names an earlier folder has
    for (const auto& folder : folders) {
        struct Best {
            size_t extension = 0, file = 0;
        };
        std::unordered_map<std::wstring, Best> best;
        for (size_t i = 0; i < folder.files.size(); ++i) {
            std::wstring name = fold(folder.files[i]);
            const size_t dot = name.rfind(L'.');
            if (dot == std::wstring::npos || dot == 0) continue;
            const auto ext = std::find(extensions.begin(), extensions.end(), std::wstring_view(name).substr(dot));
            if (ext == extensions.end()) continue;
            if (*ext != L".msc" && *ext != L".cpl") name.resize(dot);
            if (known.contains(name)) continue;
            const Best found{static_cast<size_t>(ext - extensions.begin()), i};
            const auto [it, added] = best.emplace(std::move(name), found);
            if (!added && found.extension < it->second.extension) it->second = found;
        }
        std::vector<size_t> files;
        for (auto& [name, b] : best) {
            files.push_back(b.file);
            known.insert(name);
        }
        std::sort(files.begin(), files.end());
        const std::wstring_view separator = folder.dir.empty() || folder.dir.back() == L'\\' ? L"" : L"\\";
        for (const size_t i : files) out.push_back(folder.dir + std::wstring(separator) + folder.files[i]);
    }
    return out;
}

}  // namespace kamil
