#include "core/processes.h"

#include <algorithm>
#include <optional>
#include <unordered_map>

#include "core/fuzzy.h"
#include "core/i18n.h"
#include "core/text.h"

namespace kamil {

std::vector<RunningProgram> running_programs(std::vector<ProcessInfo> processes) {
    std::unordered_map<uint32_t, size_t> by_pid;
    for (size_t i = 0; i < processes.size(); ++i) by_pid[processes[i].pid] = i;
    std::vector<std::wstring> files;
    files.reserve(processes.size());
    for (const ProcessInfo& p : processes) files.push_back(fold(p.path.empty() ? p.name : p.path));

    // Up to the first one of the same file. A parent that is younger is another process that got the number of the real one.
    std::optional<size_t> shell;  // its oldest process: the one with the taskbar
    for (size_t i = 0; i < processes.size(); ++i)
        if (is_shell_process(processes[i].name) && (!shell || processes[i].started < processes[*shell].started)) shell = i;
    auto root_of = [&](size_t i) {
        if (is_shell_process(processes[i].name)) return *shell;
        for (size_t steps = 0; steps < processes.size(); ++steps) {
            const auto up = by_pid.find(processes[i].parent);
            if (up == by_pid.end() || up->second == i || files[up->second] != files[i] || processes[up->second].started > processes[i].started) break;
            i = up->second;
        }
        return i;
    };
    std::unordered_map<size_t, size_t> program_of;  // root -> index in `out`
    std::vector<RunningProgram> out;
    std::vector<size_t> roots(processes.size());
    for (size_t i = 0; i < processes.size(); ++i) roots[i] = root_of(i);
    for (size_t i = 0; i < processes.size(); ++i)
        if (roots[i] == i) {
            program_of[i] = out.size();
            out.emplace_back().processes.push_back(processes[i]);
        }
    for (size_t i = 0; i < processes.size(); ++i)
        if (roots[i] != i) out[program_of[roots[i]]].processes.push_back(std::move(processes[i]));

    for (RunningProgram& r : out) {
        r.title = r.main().name;
        for (const ProcessInfo& p : r.processes) {
            r.memory += p.memory;
            r.hung |= p.hung;
            r.denied |= p.denied;
            for (const uint16_t port : p.ports)
                if (std::find(r.ports.begin(), r.ports.end(), port) == r.ports.end()) r.ports.push_back(port);
            if (p.front >= 0 && (r.front < 0 || p.front < r.front)) {
                r.front = p.front;
                r.window = p.window;
            }
        }
        std::sort(r.ports.begin(), r.ports.end());
    }
    std::stable_sort(out.begin(), out.end(), [](const RunningProgram& a, const RunningProgram& b) {
        if (a.hung != b.hung) return a.hung;
        if ((a.front >= 0) != (b.front >= 0)) return a.front >= 0;
        if (a.front >= 0) return a.front < b.front;
        return a.main().started > b.main().started;
    });
    return out;
}

void name_programs(std::vector<RunningProgram>& programs, const std::vector<Item>& apps) {
    std::unordered_map<std::wstring_view, const Item*> names;  // by file; nullptr: several
    for (const Item& app : apps) {
        if (app.path_folded.empty() || app.with_arguments) continue;
        const auto [at, first] = names.emplace(app.path_folded, &app);
        if (!first && at->second && at->second->title_folded != app.title_folded) at->second = nullptr;
    }
    for (RunningProgram& r : programs) {
        if (is_shell_process(r.main().name)) r.title = loc(L"Windows Explorer", L"Windows Gezgini");
        else if (const auto app = names.find(fold(r.main().path)); app != names.end() && app->second) r.title = app->second->title;
    }
}

std::vector<ProgramMatch> find_programs(const std::vector<RunningProgram>& programs, std::wstring_view query) {
    std::vector<ProgramMatch> out;
    const FuzzyMatcher matcher(query);
    if (matcher.empty()) {
        for (size_t i = 0; i < programs.size(); ++i)
            if (programs[i].hung || (programs[i].front >= 0 && !is_shell_process(programs[i].main().name)) || !programs[i].main().of_windows) out.push_back({i, {}});
        return out;
    }
    const std::wstring_view typed = trim(query);
    uint64_t number = 0;
    const bool numeric = typed.size() <= 10 && std::all_of(typed.begin(), typed.end(), [&](wchar_t c) {
        number = number * 10 + static_cast<uint64_t>(c - L'0');
        return c >= L'0' && c <= L'9';
    });
    std::vector<std::pair<int, ProgramMatch>> found;
    // Letters from all over a name are no match here: what is found gets closed. Each word is there in one piece, or it is
    // the first letters of the words ("vsc").
    auto match = [&](const std::wstring& text, std::vector<uint16_t>* positions) -> std::optional<int> {
        const std::wstring folded = fold(text);
        std::wstring initials;
        for (size_t i = 0; i < folded.size(); ++i)
            if (!is_separator(folded[i]) && (i == 0 || is_separator(folded[i - 1]))) initials += folded[i];
        for (const std::wstring& w : matcher.words())
            if (folded.find(w) == std::wstring::npos && initials.find(w) == std::wstring::npos) return std::nullopt;
        return matcher.match(text, folded, positions);
    };
    for (size_t i = 0; i < programs.size(); ++i) {
        const RunningProgram& r = programs[i];
        ProgramMatch m{i, {}};
        int score = 0;
        const bool port = numeric && std::find(r.ports.begin(), r.ports.end(), number) != r.ports.end();
        const bool pid = numeric && std::any_of(r.processes.begin(), r.processes.end(), [&](const ProcessInfo& p) { return p.pid == number; });
        if (port || pid) score = port ? 2'000'000 : 1'900'000;
        else if (const auto by_title = match(r.title, &m.positions)) score = 1'000'000 + *by_title;
        else if (const auto by_name = match(r.main().name, nullptr)) score = 1'000'000 + *by_name;  // "code" for Visual Studio Code
        else if (const auto by_window = numeric ? std::nullopt : match(std::wstring(own_name(r.window)), nullptr)) score = 500'000 + *by_window;  // "80" is not port 8080
        else if (const auto by_arguments = numeric ? std::nullopt : match(r.main().arguments, nullptr)) score = *by_arguments;
        else continue;
        found.emplace_back(score, std::move(m));
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (auto& f : found) out.push_back(std::move(f.second));
    return out;
}

std::wstring_view own_name(std::wstring_view title) {
    size_t at = 0;
    for (const std::wstring_view between : {std::wstring_view(L" - "), std::wstring_view(L" \u2013 "), std::wstring_view(L" \u2014 ")})
        if (const size_t p = title.rfind(between); p != std::wstring_view::npos) at = std::max(at, p + between.size());
    return trim(title.substr(at)).empty() ? title : trim(title.substr(at));
}

bool is_shell_process(std::wstring_view name) { return fold(name) == L"explorer.exe"; }

bool is_vital_process(std::wstring_view name) {
    static constexpr std::wstring_view kVital[] = {
        L"system", L"registry", L"secure system", L"memory compression", L"smss.exe", L"csrss.exe", L"wininit.exe", L"winlogon.exe", L"services.exe", L"lsass.exe", L"lsaiso.exe",
        L"svchost.exe", L"dwm.exe", L"fontdrvhost.exe", L"sihost.exe", L"conhost.exe", L"logonui.exe", L"audiodg.exe", L"system idle process"};
    const std::wstring folded = fold(name);
    return name.empty() || std::find(std::begin(kVital), std::end(kVital), folded) != std::end(kVital);
}

}  // namespace kamil
