#include "providers/path_programs.h"

#include <userenv.h>

#include <filesystem>
#include <thread>

#include "core/item.h"
#include "core/log.h"
#include "core/path_input.h"
#include "core/programs.h"
#include "core/search.h"

namespace kamil {

namespace {

// Behind equally good matches of the Start menu, before the files of projects; and the hundreds of programs that Windows
// has for itself behind everything of the user's.
constexpr int kProgramBonus = -8;
constexpr int kWindowsProgramBonus = -28;

struct PathValues {
    std::wstring path, pathext;
};

PathValues current_path() {
    PathValues v;
    // From the registry, as a program started now gets it: Kamil may be running since before the last change.
    HANDLE token = nullptr;
    void* block = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) {
        if (CreateEnvironmentBlock(&block, token, FALSE)) {
            for (const wchar_t* s = static_cast<const wchar_t*>(block); *s; s += std::wcslen(s) + 1) {
                if (_wcsnicmp(s, L"PATH=", 5) == 0) v.path = s + 5;
                else if (_wcsnicmp(s, L"PATHEXT=", 8) == 0) v.pathext = s + 8;
            }
            DestroyEnvironmentBlock(block);
        }
        CloseHandle(token);
    }
    // The user's own part should be in it already; without it nothing of what the user added would be found. Then what
    // only this process has: started from a prompt that sets up its own PATH. Folders that are there twice do not count.
    std::wstring more(32768, L'\0');
    DWORD bytes = static_cast<DWORD>(more.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, L"Environment", L"Path", RRF_RT_REG_SZ, nullptr, more.data(), &bytes) == ERROR_SUCCESS) v.path += L";" + std::wstring(more.c_str());
    more.assign(32768, L'\0');
    more.resize(GetEnvironmentVariableW(L"PATH", more.data(), static_cast<DWORD>(more.size())));
    v.path += L";" + more;
    return v;
}

bool in_network(const std::wstring& dir) {
    if (is_unc_path(dir)) return true;
    const wchar_t root[] = {dir[0], L':', L'\\', 0};
    return GetDriveTypeW(root) == DRIVE_REMOTE;
}

std::vector<std::wstring> files_in(const std::wstring& dir) {
    std::vector<std::wstring> out;
    WIN32_FIND_DATAW fd;
    const HANDLE find = FindFirstFileExW((dir + (dir.back() == L'\\' ? L"*" : L"\\*")).c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                         FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.emplace_back(fd.cFileName);
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    return out;
}

std::vector<Item> make_items(const std::vector<ProgramFolder>& folders, const std::vector<std::wstring>& extensions) {
    wchar_t windows[MAX_PATH] = L"";
    GetWindowsDirectoryW(windows, MAX_PATH);
    std::vector<Item> items;
    for (std::wstring& path : programs_on_path(folders, extensions)) {
        const std::filesystem::path p(path);
        Item it;
        it.kind = ItemKind::App;
        it.key = std::wstring(kPathProgram) + path;
        it.title = p.filename().wstring();
        it.subtitle = p.parent_path().wstring();
        it.target = path;
        it.bonus = is_in_folder(path, windows) ? kWindowsProgramBonus : kProgramBonus;
        it.strict = true;
        it.path = std::move(path);
        it.prepare();
        items.push_back(std::move(it));
    }
    return items;
}

}  // namespace

void scan_path_programs(HWND target) {
    std::thread([target] {
        const PathValues values = current_path();
        const std::vector<std::wstring> extensions = program_extensions(values.pathext);
        std::vector<ProgramFolder> folders;
        bool network = false;
        for (std::wstring& dir : split_path_list(values.path)) {
            const bool later = in_network(dir);
            network |= later;
            std::vector<std::wstring> files = later ? std::vector<std::wstring>() : files_in(dir);
            folders.push_back({std::move(dir), std::move(files)});
        }
        auto* items = new std::vector<Item>(make_items(folders, extensions));
        log_line("[apps] PATH: " + std::to_string(items->size()) + " programs in " + std::to_string(folders.size()) + " folders");
        post_owned(target, WM_KAMIL_PROGRAMS_READY, items);
        if (!network) return;
        for (auto& f : folders)
            if (in_network(f.dir)) f.files = files_in(f.dir);
        post_owned(target, WM_KAMIL_PROGRAMS_READY, new std::vector<Item>(make_items(folders, extensions)));
    }).detach();
}

}  // namespace kamil
