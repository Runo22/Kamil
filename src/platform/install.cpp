#include "platform/install.h"

#include <shlobj.h>
#include <shobjidl.h>

#include <vector>

namespace kamil {

namespace {

std::filesystem::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::filesystem::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw))) result = raw;
    CoTaskMemFree(raw);
    return result;
}

std::filesystem::path with_suffix(const std::filesystem::path& p, const wchar_t* suffix) { return p.wstring() + suffix; }

std::wstring last_error(const wchar_t* what, const std::filesystem::path& path) {
    const DWORD err = GetLastError();
    return std::wstring(what) + L" " + path.wstring() + L": " + win32_error_message(err);
}

}  // namespace

std::filesystem::path installed_exe_path() {
    std::filesystem::path programs = known_folder(FOLDERID_UserProgramFiles);  // %LOCALAPPDATA%\Programs
    if (programs.empty()) {
        const std::filesystem::path local = known_folder(FOLDERID_LocalAppData);
        if (local.empty()) return {};
        programs = local / L"Programs";
    }
    return programs / L"Kamil" / L"Kamil.exe";
}

std::optional<Version> exe_file_version(const std::filesystem::path& exe) {
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &handle);
    if (size == 0) return std::nullopt;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) return std::nullopt;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info || len < sizeof(VS_FIXEDFILEINFO))
        return std::nullopt;
    return Version::from_file_version(info->dwFileVersionMS, info->dwFileVersionLS);
}

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    return std::filesystem::equivalent(a, b, ec) && !ec;
}

std::wstring install_exe(const std::filesystem::path& source, const std::filesystem::path& target) {
    if (target.empty()) return L"%LOCALAPPDATA%\\Programs could not be found";
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) return L"Could not create " + target.parent_path().wstring() + L": " + std::filesystem::path(ec.message()).wstring();

    const auto fresh = with_suffix(target, L".new");
    const auto old = with_suffix(target, L".old");
    if (!CopyFileW(source.c_str(), fresh.c_str(), FALSE)) return last_error(L"Could not copy to", fresh);

    constexpr DWORD kMove = MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH;
    if (MoveFileExW(fresh.c_str(), target.c_str(), kMove)) return {};

    // The target is in use (another Kamil runs from there): a running exe can still be renamed.
    DeleteFileW(old.c_str());
    if (!MoveFileExW(target.c_str(), old.c_str(), kMove)) {
        std::wstring err = last_error(L"Could not replace", target);
        DeleteFileW(fresh.c_str());
        return err;
    }
    if (!MoveFileExW(fresh.c_str(), target.c_str(), kMove)) {
        std::wstring err = last_error(L"Could not replace", target);
        MoveFileExW(old.c_str(), target.c_str(), kMove);  // put the previous version back
        DeleteFileW(fresh.c_str());
        return err;
    }
    return {};
}

void remove_install_leftovers(const std::filesystem::path& target) {
    DeleteFileW(with_suffix(target, L".new").c_str());
    DeleteFileW(with_suffix(target, L".old").c_str());
}

std::wstring create_start_menu_shortcut(const std::filesystem::path& exe) {
    const std::filesystem::path programs = known_folder(FOLDERID_Programs);  // %APPDATA%\Microsoft\Windows\Start Menu\Programs
    if (programs.empty()) return L"Start menu folder not found";
    const std::filesystem::path lnk = programs / L"Kamil.lnk";

    ComPtr<IShellLinkW> link;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (FAILED(hr)) return L"IShellLink: " + win32_error_message(static_cast<DWORD>(hr));
    link->SetPath(exe.c_str());
    link->SetWorkingDirectory(exe.parent_path().c_str());
    link->SetIconLocation(exe.c_str(), 0);
    link->SetDescription(L"Kamil");
    ComPtr<IPersistFile> file;
    hr = link.As(&file);
    if (SUCCEEDED(hr)) hr = file->Save(lnk.c_str(), TRUE);
    if (FAILED(hr)) return L"Could not save " + lnk.wstring() + L": " + win32_error_message(static_cast<DWORD>(hr));
    return {};
}

std::wstring start_after_install(const std::filesystem::path& exe) {
    std::wstring cmd = L"\"" + exe.wstring() + L"\" --after-install " + std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring dir = exe.parent_path().wstring();
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi))
        return last_error(L"Could not start", exe);
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

std::optional<RunningKamil> running_kamil(const wchar_t* window_class) {
    RunningKamil r;
    r.window = FindWindowW(window_class, nullptr);
    if (!r.window) return std::nullopt;
    GetWindowThreadProcessId(r.window, &r.pid);
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, r.pid)) {
        std::wstring path(32768, L'\0');
        DWORD size = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &size)) r.exe = path.substr(0, size);
        CloseHandle(process);
    }
    if (!r.exe.empty()) r.version = exe_file_version(r.exe);
    return r;
}

bool close_kamil(const RunningKamil& running, DWORD timeout_ms) {
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, running.pid);
    if (!process) return false;
    // Its main window is hidden and has no close button: WM_CLOSE only ever comes from here (or the Task Manager) and
    // ends the message loop, after which everything is saved.
    const bool gone = PostMessageW(running.window, WM_CLOSE, 0, 0) && WaitForSingleObject(process, timeout_ms) == WAIT_OBJECT_0;
    CloseHandle(process);
    return gone;
}

}  // namespace kamil
