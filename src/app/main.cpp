#include <cwchar>
#include <fstream>
#include <iterator>

#include "app/app.h"
#include "core/i18n.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "kamil_version.h"
#include "platform/crash.h"
#include "platform/install.h"
#include "platform/win.h"

namespace {

// A newer Kamil.exe was started (from Downloads, a build folder) while an older one runs, which is always so with "Start
// with Windows". Opening the old one, as for any second start, would show the old version and no upgrade. Asks, and closes
// the old one; true: this one goes on and installs itself.
bool take_over() {
#ifdef NDEBUG
    using namespace kamil;
    const Paths paths = resolve_paths();
    if (paths.portable) return false;
    const Version mine{{KAMIL_VERSION_MAJOR, KAMIL_VERSION_MINOR, KAMIL_VERSION_PATCH, KAMIL_VERSION_BUILD}};
    const auto running = running_kamil(kAppWindowClass);
    if (!running || running->exe.empty() || running->version.value_or(Version{}) >= mine) return false;

    set_language(system_language());
    if (std::ifstream in(paths.settings_file(), std::ios::binary); in) {
        const std::string yaml((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        set_language(parse_language(load_settings_text(builtin_schema(), yaml).settings->get_string(keys::kLanguage)));
    }
    const std::wstring now = widen(mine.to_string());
    const std::wstring old = running->version ? widen(running->version->to_string()) : std::wstring(loc(L"(old)", L"(eski)"));
    const std::wstring question = fmt(loc(L"Kamil {} is running. Upgrade it to {}?", L"Kamil {} çalışıyor. {} sürümüne güncellensin mi?"), old, now);
    if (MessageBoxW(nullptr, question.c_str(), L"Kamil", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES) return false;
    if (close_kamil(*running, 15000)) return true;
    MessageBoxW(nullptr,
                fmt(loc(L"Kamil {} did not close. Quit it from its icon in the notification area, then start this one again.",
                        L"Kamil {} kapanmadı. Bildirim alanındaki simgesinden Çıkış'ı seç, sonra bunu yeniden başlat."),
                    old).c_str(),
                L"Kamil", MB_ICONWARNING | MB_SETFOREGROUND);
#endif
    return false;
}

}  // namespace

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

    // One Kamil per user session: a second start just opens the launcher of the running one, unless this one is newer.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\Kamil.SingleInstance");
    const bool running = GetLastError() == ERROR_ALREADY_EXISTS;
    const bool upgrade = running && !autostart && !after_install_arg && take_over();
    if (upgrade && mutex) WaitForSingleObject(mutex, 5000);  // the old one had it
    if (running && !upgrade) {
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
        rc = app.run(instance, autostart, after_install_arg != nullptr, upgrade);
    }

    OleUninitialize();
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return rc;
}
