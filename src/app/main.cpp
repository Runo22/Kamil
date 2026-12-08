#include <cwchar>

#include "app/app.h"
#include "platform/crash.h"
#include "platform/win.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR cmd_line, int) {
    const bool autostart = cmd_line && std::wcsstr(cmd_line, L"--autostart") != nullptr;

    // Started by "Kamil: Install / Upgrade" of another Kamil: wait until that one has closed and
    // released the single instance mutex below.
    const wchar_t* after_install_arg = cmd_line ? std::wcsstr(cmd_line, L"--after-install") : nullptr;
    if (after_install_arg) {
        const DWORD pid = std::wcstoul(after_install_arg + std::wcslen(L"--after-install"), nullptr, 10);
        if (HANDLE previous = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr) {
            WaitForSingleObject(previous, 15000);
            CloseHandle(previous);
        }
    }

    // One Kamil per user session: a second start just opens the launcher of the running one.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Kamil.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(kamil::kAppWindowClass, nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(existing, &pid);
            AllowSetForegroundWindow(pid);
            if (!autostart) PostMessageW(existing, kamil::WM_KAMIL_SHOW, 0, 0);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    kamil::install_crash_handler(kamil::resolve_paths().cache_dir);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // also set in the manifest
    if (FAILED(OleInitialize(nullptr))) return 1;  // STA + clipboard

    int rc = 0;
    {
        kamil::App app;
        rc = app.run(instance, autostart, after_install_arg != nullptr);
    }

    OleUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return rc;
}
