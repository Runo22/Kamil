#include "platform/processes.h"

// winsock2.h has to come before windows.h
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>

#include <dwmapi.h>
#include <psapi.h>
#include <restartmanager.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "platform/process.h"
#include "platform/win.h"

namespace kamil {

namespace {

struct Handle {
    HANDLE h = nullptr;
    explicit Handle(HANDLE handle) : h(handle) {}
    Handle(Handle&& o) noexcept : h(std::exchange(o.h, nullptr)) {}
    Handle& operator=(Handle&& o) noexcept {
        std::swap(h, o.h);
        return *this;
    }
    ~Handle() {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};

uint64_t started_at(HANDLE process) {
    FILETIME created{}, a{}, b{}, c{};
    if (!GetProcessTimes(process, &created, &a, &b, &c)) return 0;
    return static_cast<uint64_t>(created.dwHighDateTime) << 32 | created.dwLowDateTime;
}

std::wstring image_path(HANDLE process) {
    std::wstring path(32768, L'\0');
    DWORD n = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &n)) return {};
    path.resize(n);
    return path;
}

// As the Task Manager counts it where Windows says so, else close to it.
uint64_t private_memory(HANDLE process) {
    struct Counters {  // PROCESS_MEMORY_COUNTERS_EX2, Windows 10 22H2 and later
        PROCESS_MEMORY_COUNTERS_EX ex;
        SIZE_T private_working_set;
        ULONG64 shared_commit;
    } c{};
    c.ex.cb = sizeof(c);
    if (K32GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c)) && c.private_working_set) return c.private_working_set;
    c = {};
    c.ex.cb = sizeof(c.ex);
    if (!K32GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&c), sizeof(c.ex))) return 0;
    return std::min(c.ex.PrivateUsage, c.ex.WorkingSetSize);
}

std::wstring arguments_of(HANDLE process) {
    using Query = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    constexpr ULONG kCommandLine = 60;  // ProcessCommandLineInformation, Windows 8.1 and later: what the Task Manager shows
    ULONG size = 0;
    if (!query) return {};
    query(process, kCommandLine, nullptr, 0, &size);
    if (size < sizeof(UNICODE_STRING) || size > 256 * 1024) return {};
    std::vector<BYTE> buf(size);
    if (query(process, kCommandLine, buf.data(), size, &size) < 0) return {};
    const auto* text = reinterpret_cast<const UNICODE_STRING*>(buf.data());
    if (!text->Buffer) return {};
    std::wstring_view line(text->Buffer, text->Length / sizeof(wchar_t));
    // Without the program itself.
    size_t at = 0;
    if (line.starts_with(L'"')) at = std::min(line.find(L'"', 1), line.size() - 1) + 1;
    else at = std::min(line.find(L' '), line.size());
    line.remove_prefix(at);
    while (!line.empty() && line.front() == L' ') line.remove_prefix(1);
    return std::wstring(line);
}

bool is_critical(HANDLE process) {  // Windows stops when it ends
    using Query = BOOL(WINAPI*)(HANDLE, PBOOL);
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsProcessCritical")));
    BOOL critical = FALSE;
    return query && query(process, &critical) && critical;
}

// The process a window is of. A Store app's window belongs to a program of Windows that draws its frame.
DWORD process_of(HWND window) {
    DWORD pid = 0;
    wchar_t cls[32] = {};
    GetClassNameW(window, cls, 32);
    if (std::wstring_view(cls) == L"ApplicationFrameWindow")
        if (const HWND inner = FindWindowExW(window, nullptr, L"Windows.UI.Core.CoreWindow", nullptr)) window = inner;
    GetWindowThreadProcessId(window, &pid);
    return pid;
}

struct ProgramWindow {
    HWND hwnd;
    DWORD pid;
};

// What a user calls the window of a program, from front to back; minimized ones and those of other virtual desktops too.
std::vector<ProgramWindow> program_windows() {
    std::vector<ProgramWindow> out;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || GetWindowTextLengthW(hwnd) == 0) return TRUE;
            if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
            DWORD cloaked = 0;  // a Store app that Windows keeps in the background; by the shell: on another desktop
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) && (cloaked & ~2u /* DWM_CLOAKED_SHELL */)) return TRUE;
            wchar_t cls[32] = {};
            GetClassNameW(hwnd, cls, 32);
            if (cloaked && std::wstring_view(cls) == L"ApplicationFrameWindow") return TRUE;
            if (std::wstring_view(cls) == L"Progman") return TRUE;  // the desktop
            // The keyboard of the screen, the Start menu ...: "visible", but nobody sees it. A Store app has an ApplicationFrameWindow.
            if (std::wstring_view(cls) == L"Windows.UI.Core.CoreWindow") return TRUE;
            reinterpret_cast<std::vector<ProgramWindow>*>(lp)->push_back({hwnd, process_of(hwnd)});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    return out;
}

std::wstring title_of(HWND window) {
    wchar_t text[256];
    return std::wstring(text, static_cast<size_t>(std::max(0, GetWindowTextW(window, text, 256))));
}

// The ports on which something is waited for, by process. Of UDP not those that Windows hands out to whoever asks.
std::unordered_map<DWORD, std::vector<uint16_t>> listening_ports() {
    std::unordered_map<DWORD, std::vector<uint16_t>> out;
    std::vector<BYTE> buf;
    auto add = [&](DWORD pid, DWORD port) {
        auto& ports = out[pid];
        const uint16_t p = ntohs(static_cast<u_short>(port));
        if (std::find(ports.begin(), ports.end(), p) == ports.end()) ports.push_back(p);
    };
    auto read = [&](auto ask) {
        DWORD size = 0;
        for (int i = 0; i < 4 && ask(static_cast<void*>(buf.empty() ? nullptr : buf.data()), &size) == ERROR_INSUFFICIENT_BUFFER; ++i) buf.assign(size + 4096, 0), size = static_cast<DWORD>(buf.size());
        return !buf.empty() && ask(buf.data(), &size) == NO_ERROR;
    };
    for (const ULONG family : {ULONG(AF_INET), ULONG(AF_INET6)}) {
        buf.clear();
        if (read([&](void* b, DWORD* n) { return GetExtendedTcpTable(b, n, FALSE, family, TCP_TABLE_OWNER_PID_LISTENER, 0); })) {
            if (family == AF_INET) {
                const auto* t = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
                for (DWORD i = 0; i < t->dwNumEntries; ++i) add(t->table[i].dwOwningPid, t->table[i].dwLocalPort);
            } else {
                const auto* t = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(buf.data());
                for (DWORD i = 0; i < t->dwNumEntries; ++i) add(t->table[i].dwOwningPid, t->table[i].dwLocalPort);
            }
        }
        buf.clear();
        if (read([&](void* b, DWORD* n) { return GetExtendedUdpTable(b, n, FALSE, family, UDP_TABLE_OWNER_PID, 0); })) {
            auto fixed = [](DWORD port) { return ntohs(static_cast<u_short>(port)) < 49152; };
            if (family == AF_INET) {
                const auto* t = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buf.data());
                for (DWORD i = 0; i < t->dwNumEntries; ++i)
                    if (fixed(t->table[i].dwLocalPort)) add(t->table[i].dwOwningPid, t->table[i].dwLocalPort);
            } else {
                const auto* t = reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(buf.data());
                for (DWORD i = 0; i < t->dwNumEntries; ++i)
                    if (fixed(t->table[i].dwLocalPort)) add(t->table[i].dwOwningPid, t->table[i].dwLocalPort);
            }
        }
    }
    return out;
}

}  // namespace

std::vector<ProcessInfo> list_processes() {
    std::vector<ProcessInfo> out;
    const Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot) return out;
    std::unordered_map<DWORD, std::pair<int, HWND>> windows;
    const std::vector<ProgramWindow> list = program_windows();
    for (size_t i = 0; i < list.size(); ++i) windows.emplace(list[i].pid, std::pair(static_cast<int>(i), list[i].hwnd));  // keeps the one in front
    const auto ports = listening_ports();
    wchar_t windows_dir[MAX_PATH] = {};
    const UINT dir_size = GetWindowsDirectoryW(windows_dir, MAX_PATH);
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snapshot.h, &e); ok; ok = Process32NextW(snapshot.h, &e)) {
        if (e.th32ProcessID <= 4 || e.th32ProcessID == GetCurrentProcessId() || is_vital_process(e.szExeFile)) continue;
        ProcessInfo p;
        p.pid = e.th32ProcessID;
        p.parent = e.th32ParentProcessID;
        p.name = e.szExeFile;
        p.denied = !Handle(OpenProcess(PROCESS_TERMINATE, FALSE, p.pid));
        if (const Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid)); h) {
            if (is_critical(h.h)) continue;
            p.started = started_at(h.h);
            p.path = image_path(h.h);
            p.memory = private_memory(h.h);
            p.arguments = arguments_of(h.h);
        }
        p.of_windows = p.path.empty() || (dir_size && p.path.size() > dir_size && p.path[dir_size] == L'\\' && _wcsnicmp(p.path.c_str(), windows_dir, dir_size) == 0);
        if (const auto w = windows.find(p.pid); w != windows.end()) {
            p.front = w->second.first;
            p.window = title_of(w->second.second);
            p.hung = IsHungAppWindow(w->second.second);
        }
        if (const auto w = ports.find(p.pid); w != ports.end()) p.ports = w->second;
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<ProcessInfo> who_uses(const std::vector<std::wstring>& files) {
    std::vector<ProcessInfo> out;
    if (files.empty()) return out;
    static const HMODULE dll = LoadLibraryExW(L"rstrtmgr.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);  // seldom needed: not at the start of Kamil
    if (!dll) return out;
    const auto start = reinterpret_cast<decltype(&RmStartSession)>(reinterpret_cast<void*>(GetProcAddress(dll, "RmStartSession")));
    const auto end = reinterpret_cast<decltype(&RmEndSession)>(reinterpret_cast<void*>(GetProcAddress(dll, "RmEndSession")));
    const auto add = reinterpret_cast<decltype(&RmRegisterResources)>(reinterpret_cast<void*>(GetProcAddress(dll, "RmRegisterResources")));
    const auto get = reinterpret_cast<decltype(&RmGetList)>(reinterpret_cast<void*>(GetProcAddress(dll, "RmGetList")));
    if (!start || !end || !add || !get) return out;

    DWORD session = 0;
    wchar_t key[CCH_RM_SESSION_KEY + 1] = {};
    if (start(&session, 0, key) != ERROR_SUCCESS) return out;
    std::vector<LPCWSTR> names;
    for (const auto& f : files) names.push_back(f.c_str());
    std::vector<RM_PROCESS_INFO> found;
    if (add(session, static_cast<UINT>(names.size()), names.data(), 0, nullptr, 0, nullptr) == ERROR_SUCCESS) {
        UINT needed = 0, count = 0;
        DWORD reasons = 0;
        DWORD r = get(session, &needed, &count, nullptr, &reasons);
        for (int i = 0; i < 4 && r == ERROR_MORE_DATA; ++i) {  // there may be more of them by now
            found.resize(needed + 8);
            count = static_cast<UINT>(found.size());
            r = get(session, &needed, &count, found.data(), &reasons);
        }
        found.resize(r == ERROR_SUCCESS ? std::min<size_t>(count, found.size()) : 0);
    }
    end(session);
    if (found.empty()) return out;
    for (ProcessInfo& p : list_processes())
        if (std::any_of(found.begin(), found.end(), [&](const RM_PROCESS_INFO& f) { return f.Process.dwProcessId == p.pid; })) out.push_back(std::move(p));
    return out;
}

HWND window_of(const std::vector<ProcessInfo>& processes) {
    for (const ProgramWindow& w : program_windows())
        if (std::any_of(processes.begin(), processes.end(), [&](const ProcessInfo& p) { return p.pid == w.pid; })) return w.hwnd;
    return nullptr;
}

namespace {

// Those of them that still run; the number of one that has ended may be that of another process by now.
std::vector<Handle> open_all(const std::vector<ProcessInfo>& processes, DWORD access, bool* denied) {
    std::vector<Handle> out;
    for (const ProcessInfo& p : processes) {
        Handle h(OpenProcess(access | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid));
        if (!h) {
            if (GetLastError() == ERROR_ACCESS_DENIED && denied) *denied = true;
            continue;
        }
        if (!p.started || started_at(h.h) == p.started) out.push_back(std::move(h));
    }
    return out;
}

bool all_ended(const std::vector<Handle>& handles, ULONGLONG deadline) {
    for (const Handle& h : handles) {
        const ULONGLONG now = GetTickCount64();
        if (WaitForSingleObject(h.h, now < deadline ? static_cast<DWORD>(deadline - now) : 0) != WAIT_OBJECT_0) return false;
    }
    return true;
}

}  // namespace

EndResult end_processes(const std::vector<ProcessInfo>& processes, bool force, uint32_t wait_ms) {
    bool denied = false;
    const std::vector<Handle> open = open_all(processes, PROCESS_TERMINATE, &denied);
    if (denied) return EndResult::Denied;
    if (open.empty()) return EndResult::Ended;
    if (!force) {
        bool asked = false;
        for (const ProgramWindow& w : program_windows()) {
            if (std::none_of(processes.begin(), processes.end(), [&](const ProcessInfo& p) { return p.pid == w.pid; })) continue;
            if (IsHungAppWindow(w.hwnd)) {
                force = true;
                break;
            }
            asked |= PostMessageW(w.hwnd, WM_CLOSE, 0, 0) != FALSE;
        }
        if (!asked) force = true;
    }
    if (force)
        for (const Handle& h : open) TerminateProcess(h.h, 1);
    return all_ended(open, GetTickCount64() + wait_ms) ? EndResult::Ended : EndResult::StillThere;
}

bool restart_shell(const std::vector<ProcessInfo>& processes) {
    if (end_processes(processes, true, 5000) != EndResult::Ended) return false;
    // Windows starts it again by itself, unless that was switched off.
    for (int i = 0; i < 40; ++i) {
        if (GetShellWindow()) return true;
        if (i == 15) {
            wchar_t dir[MAX_PATH];
            const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW((std::wstring(dir, n < MAX_PATH ? n : 0) + L"\\explorer.exe").c_str(), nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
        Sleep(200);
    }
    return false;
}

EndResult end_as_admin(const std::vector<ProcessInfo>& processes) {
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    std::wstring args = L"/F";
    for (const ProcessInfo& p : processes) args += L" /PID " + std::to_wstring(p.pid);
    const AdminResult r = run_as_admin(std::wstring(dir, n < MAX_PATH ? n : 0) + L"\\taskkill.exe", args, 15'000);
    if (r.cancelled) return EndResult::Cancelled;
    return all_ended(open_all(processes, 0, nullptr), GetTickCount64() + 2000) ? EndResult::Ended : EndResult::StillThere;
}

}  // namespace kamil
