// What Windows really does with windows on the desktop when Win+D is pressed. Runs on a machine with a desktop (GitHub's
// Windows runners have one): opens small windows that are fixed to the desktop in different ways, presses Win+D, and
// writes down which of them can still be seen. desktop_lab.exe OUTDIR [class of another window to watch] [-many]
// -many: with the animations of a normal computer and eight programs open. -wallpaper: with the desktop split in two, as
// programs that animate the wallpaper leave it. -focus: Win+D while the desktop is in front already, twice in a row, from
// the taskbar, over a maximized program. -who NAME: writes how this process was started, into OUTDIR\who-NAME.txt.
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <exdisp.h>
#include <objidl.h>
#include <psapi.h>
#include <shldisp.h>
#include <tlhelp32.h>
#include <gdiplus.h>

#include <atomic>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")

namespace {

std::wstring g_out;
std::wstring g_watch;
bool g_many = false, g_wallpaper = false, g_focus = false;
ULONGLONG g_t0 = 0;
std::mutex g_log;
FILE* g_file = nullptr;

void say(const wchar_t* f, ...) {
    wchar_t b[2048];
    va_list a;
    va_start(a, f);
    _vsnwprintf_s(b, _TRUNCATE, f, a);
    va_end(a);
    char u[6144];
    WideCharToMultiByte(CP_UTF8, 0, b, -1, u, sizeof(u), nullptr, nullptr);
    std::lock_guard l(g_log);
    std::printf("%6llu  %s\n", GetTickCount64() - g_t0, u);
    std::fflush(stdout);
    if (g_file) std::fprintf(g_file, "%6llu  %s\n", GetTickCount64() - g_t0, u), std::fflush(g_file);
}

std::wstring cls(HWND h) {
    wchar_t c[128] = {};
    if (h) GetClassNameW(h, c, 128);
    return c;
}
std::wstring title(HWND h) {
    wchar_t c[64] = {};
    InternalGetWindowText(h, c, 64);
    return c;
}
std::wstring exe_of(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    std::wstring name = std::to_wstring(pid);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t f[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, f, &n)) {
            const std::wstring s(f, n);
            name = s.substr(s.find_last_of(L'\\') + 1);
        }
        CloseHandle(p);
    }
    return name;
}
int cloaked(HWND h) {
    DWORD c = 0;
    DwmGetWindowAttribute(h, 14 /* DWMWA_CLOAKED */, &c, sizeof(c));
    return static_cast<int>(c);
}

HWND progman() { return GetShellWindow(); }
HWND def_view(HWND* host = nullptr) {
    if (HWND v = FindWindowExW(progman(), nullptr, L"SHELLDLL_DefView", nullptr)) {
        if (host) *host = progman();
        return v;
    }
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"WorkerW", nullptr)) != nullptr;)
        if (HWND v = FindWindowExW(w, nullptr, L"SHELLDLL_DefView", nullptr)) {
            if (host) *host = w;
            return v;
        }
    if (host) *host = nullptr;
    return nullptr;
}

// ---- the windows that are tried

enum class Fix { None, OwnerProgman, OwnerHost, ChildProgman, ChildView, Topmost, Veto, Base, ToolOff };
struct Try {
    wchar_t id;
    const wchar_t* what;
    Fix fix;
    HWND hwnd = nullptr;
    COLORREF color = 0;
    int x = 0, y = 0;
};
std::vector<Try> g_tries = {
    {L'A', L"bottom, tool window (as the widget today, without its handling)", Fix::None},
    {L'B', L"owner: Progman", Fix::OwnerProgman},
    {L'C', L"owner: the window with the icons", Fix::OwnerHost},
    {L'D', L"child of Progman", Fix::ChildProgman},
    {L'E', L"child of SHELLDLL_DefView", Fix::ChildView},
    {L'F', L"topmost", Fix::Topmost},
    {L'G', L"bottom, refuses to be moved away or minimized", Fix::Veto},
    {L'H', L"bottom, no WS_EX_TOOLWINDOW", Fix::ToolOff},
    {L'I', L"hidden base at the bottom (to notice that the desktop is above it)", Fix::Base},
};

LRESULT CALLBACK try_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const auto i = static_cast<size_t>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (i && i <= g_tries.size()) {
        Try& t = g_tries[i - 1];
        if (m == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            HBRUSH b = CreateSolidBrush(t.color);
            FillRect(dc, &r, b);
            DeleteObject(b);
            SetBkMode(dc, TRANSPARENT);
            DrawTextW(dc, &t.id, 1, &r, DT_LEFT | DT_TOP);
            EndPaint(h, &ps);
            return 0;
        }
        if (m == WM_WINDOWPOSCHANGING || m == WM_WINDOWPOSCHANGED) {
            auto* p = reinterpret_cast<WINDOWPOS*>(l);
            if (m == WM_WINDOWPOSCHANGING) say(L"      %c POSCHANGING after=%p (%s) x=%d y=%d cx=%d cy=%d flags=%04x", t.id, p->hwndInsertAfter, cls(p->hwndInsertAfter).c_str(), p->x, p->y, p->cx, p->cy, p->flags);
            if (m == WM_WINDOWPOSCHANGING && t.fix == Fix::Veto && p->x == -32000) p->flags |= SWP_NOMOVE | SWP_NOSIZE;
        }
        if (m == WM_SYSCOMMAND || m == WM_SHOWWINDOW || m == WM_SIZE || m == WM_ACTIVATE || m == WM_STYLECHANGING) say(L"      %c msg %04x w=%llx l=%llx", t.id, m, static_cast<unsigned long long>(w), static_cast<unsigned long long>(l));
    }
    return DefWindowProcW(h, m, w, l);
}

void make_tries() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = &try_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Lab.Try";
    RegisterClassW(&wc);
    const COLORREF colors[] = {RGB(220, 40, 40), RGB(40, 160, 60), RGB(50, 90, 220), RGB(230, 150, 20), RGB(150, 60, 200), RGB(0, 170, 190), RGB(230, 90, 160), RGB(120, 120, 40), RGB(90, 90, 90)};
    HWND host = nullptr;
    HWND view = def_view(&host);
    const int sw = GetSystemMetrics(SM_CXSCREEN);
    for (size_t i = 0; i < g_tries.size(); ++i) {
        Try& t = g_tries[i];
        if (!g_watch.empty() && t.fix != Fix::Base) continue;  // they would cover the window that is watched
        t.color = colors[i];
        t.x = sw - 460 + static_cast<int>(i % 3) * 145;
        t.y = 30 + static_cast<int>(i / 3) * 100;
        const bool child = t.fix == Fix::ChildProgman || t.fix == Fix::ChildView;
        const DWORD ex = (t.fix == Fix::ToolOff ? 0u : WS_EX_TOOLWINDOW) | WS_EX_NOACTIVATE | (t.fix == Fix::Topmost ? WS_EX_TOPMOST : 0u);
        HWND parent = t.fix == Fix::ChildProgman ? progman() : t.fix == Fix::ChildView ? view : nullptr;
        t.hwnd = CreateWindowExW(ex, L"Lab.Try", (std::wstring(L"try ") + t.id).c_str(), child ? WS_CHILD : WS_POPUP, t.x, t.y, 130, 85, parent, nullptr, wc.hInstance, nullptr);
        if (!t.hwnd) {
            say(L"%c could not be created: %lu", t.id, GetLastError());
            continue;
        }
        SetWindowLongPtrW(t.hwnd, GWLP_USERDATA, static_cast<LONG_PTR>(i + 1));
        if (t.fix == Fix::OwnerProgman || t.fix == Fix::OwnerHost) {
            SetLastError(0);
            SetWindowLongPtrW(t.hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(t.fix == Fix::OwnerProgman ? progman() : host));
            say(L"%c owner set, error %lu, owner now %s", t.id, GetLastError(), cls(GetWindow(t.hwnd, GW_OWNER)).c_str());
        }
        if (t.fix != Fix::Base) ShowWindow(t.hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(t.hwnd, t.fix == Fix::Topmost ? HWND_TOPMOST : child ? HWND_TOP : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        UpdateWindow(t.hwnd);
    }
}

void pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        const ULONGLONG now = GetTickCount64();
        if (now >= end) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT);
    }
}

// ---- looking

void dump(const wchar_t* label) {
    say(L"---- windows from top to bottom: %s", label);
    int i = 0;
    for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT), ++i) {
        const std::wstring c = cls(h);
        const bool known = c == L"Progman" || c == L"WorkerW" || c.rfind(L"Lab.", 0) == 0 || c.rfind(L"Kamil", 0) == 0 || c == L"Shell_TrayWnd";
        if (!IsWindowVisible(h) && !known) continue;
        RECT r;
        GetWindowRect(h, &r);
        const auto ex = static_cast<unsigned>(GetWindowLongW(h, GWL_EXSTYLE)), st = static_cast<unsigned>(GetWindowLongW(h, GWL_STYLE));
        say(L"%4d %p %-26s %-22.22s %-16.16s vis=%d icon=%d cloak=%d top=%d [%ld %ld %ld %ld] st=%08x ex=%08x owner=%s%s", i, h, c.c_str(), title(h).c_str(), exe_of(h).c_str(), IsWindowVisible(h) != 0,
            IsIconic(h) != 0, cloaked(h), (ex & WS_EX_TOPMOST) != 0, r.left, r.top, r.right, r.bottom, st, ex, cls(GetWindow(h, GW_OWNER)).c_str(), FindWindowExW(h, nullptr, L"SHELLDLL_DefView", nullptr) ? L" <- icons" : L"");
    }
    say(L"     children of Progman:");
    for (HWND h = GetTopWindow(progman()); h; h = GetWindow(h, GW_HWNDNEXT)) say(L"       %p %s \"%s\" vis=%d", h, cls(h).c_str(), title(h).c_str(), IsWindowVisible(h) != 0);
}

COLORREF pixel(int x, int y) {
    HDC dc = GetDC(nullptr);
    const COLORREF c = GetPixel(dc, x, y);
    ReleaseDC(nullptr, dc);
    return c;
}
bool near_color(COLORREF a, COLORREF b) { return abs(GetRValue(a) - GetRValue(b)) + abs(GetGValue(a) - GetGValue(b)) + abs(GetBValue(a) - GetBValue(b)) < 24; }

bool below(HWND upper, HWND lower) {  // `lower` comes after `upper` in the z-order
    for (HWND h = upper; h; h = GetWindow(h, GW_HWNDNEXT))
        if (h == lower) return true;
    return false;
}

void status(const wchar_t* label) {
    std::wstring s;
    for (const Try& t : g_tries) {
        if (!t.hwnd || t.fix == Fix::Base) continue;
        const bool seen = near_color(pixel(t.x + 65, t.y + 60), t.color);
        s += std::wstring(1, t.id) + (seen ? L"+" : L"-") + (IsIconic(t.hwnd) ? L"(min)" : !IsWindowVisible(t.hwnd) ? L"(hid)" : L"") + L" ";
    }
    HWND host = nullptr;
    def_view(&host);
    const HWND base = g_tries.back().hwnd;
    std::wstring other;
    if (!g_watch.empty())
        if (HWND w = FindWindowW(g_watch.c_str(), nullptr)) {
            RECT r;
            GetWindowRect(w, &r);
            int hit = 0, all = 0;
            for (int gx = 1; gx < 6; ++gx)
                for (int gy = 1; gy < 6; ++gy, ++all) hit += WindowFromPoint({r.left + (r.right - r.left) * gx / 6, r.top + (r.bottom - r.top) * gy / 6}) == w;
            other = L" | " + g_watch + L" vis=" + std::to_wstring(IsWindowVisible(w) != 0) + L" min=" + std::to_wstring(IsIconic(w) != 0) + L" cloak=" + std::to_wstring(cloaked(w)) + L" top=" +
                    std::to_wstring((GetWindowLongW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) + L" uncovered=" + std::to_wstring(hit) + L"/" + std::to_wstring(all) + L" y=" + std::to_wstring(r.top);
        }
    say(L"%-26s seen: %s | icons in %s, desktop above base: host=%d progman=%d | front: %s%s", label, s.c_str(), cls(host).c_str(), below(host, base), below(progman(), base), cls(GetForegroundWindow()).c_str(),
        other.c_str());
}

int g_shots = 0;
void shot(const wchar_t* name) {
    using namespace Gdiplus;
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, screen, 0, 0, SRCCOPY | CAPTUREBLT);
    SelectObject(mem, old);
    {
        Bitmap image(bmp, nullptr);
        CLSID png;
        CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
        wchar_t f[MAX_PATH];
        swprintf_s(f, L"%s\\%02d-%s.png", g_out.c_str(), ++g_shots, name);
        image.Save(f, &png, nullptr);
    }
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

const wchar_t* event_name(DWORD e) {
    switch (e) {
        case EVENT_SYSTEM_FOREGROUND: return L"FOREGROUND";
        case EVENT_SYSTEM_MINIMIZESTART: return L"MINIMIZESTART";
        case EVENT_SYSTEM_MINIMIZEEND: return L"MINIMIZEEND";
        case EVENT_OBJECT_SHOW: return L"SHOW";
        case EVENT_OBJECT_HIDE: return L"HIDE";
        case EVENT_OBJECT_REORDER: return L"REORDER";
        case EVENT_OBJECT_PARENTCHANGE: return L"PARENTCHANGE";
        case EVENT_OBJECT_CREATE: return L"CREATE";
        case EVENT_OBJECT_DESTROY: return L"DESTROY";
        case 0x8017: return L"CLOAKED";
        case 0x8018: return L"UNCLOAKED";
        default: return nullptr;
    }
}
void CALLBACK on_event(HWINEVENTHOOK, DWORD e, HWND h, LONG object, LONG child, DWORD, DWORD) {
    const wchar_t* n = event_name(e);
    if (n && g_focus && object == OBJID_CLIENT && e == EVENT_OBJECT_REORDER) say(L"   event REORDER (client)  %p %s (%s)", h, cls(h).c_str(), exe_of(h).c_str());
    if (!n || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    const std::wstring c = cls(h);
    if (g_focus && exe_of(h) == L"explorer.exe" && GetAncestor(h, GA_ROOT) == h) {
        say(L"   event %-13s %p %s (explorer.exe)", n, h, c.c_str());
        return;
    }
    const bool desk = c == L"Progman" || c == L"WorkerW" || c == L"SHELLDLL_DefView" || c.rfind(L"Lab.", 0) == 0 || c.rfind(L"Kamil", 0) == 0 || h == GetDesktopWindow();
    if (e == EVENT_SYSTEM_FOREGROUND || desk) say(L"   event %-13s %p %s (%s)", n, h, c.c_str(), exe_of(h).c_str());
}

// ---- doing

void keys(std::initializer_list<WORD> ks) {
    std::vector<INPUT> v;
    for (WORD k : ks) {
        INPUT i{};
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = k;
        v.push_back(i);
    }
    for (auto it = std::rbegin(ks); it != std::rend(ks); ++it) {
        INPUT i{};
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = *it;
        i.ki.dwFlags = KEYEVENTF_KEYUP;
        v.push_back(i);
    }
    const UINT n = SendInput(static_cast<UINT>(v.size()), v.data(), sizeof(INPUT));
    if (n != v.size()) say(L"SendInput: %u of %u, error %lu", n, static_cast<unsigned>(v.size()), GetLastError());
}

void follow(const wchar_t* label) {  // how it goes on after a key
    for (const DWORD ms : {60u, 120u, 200u, 400u, 800u}) {
        pump(ms);
        status(label);
    }
}

void click(int x, int y) {
    SetCursorPos(x, y);
    pump(60);
    INPUT i[2]{};
    i[0].type = i[1].type = INPUT_MOUSE;
    i[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    i[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, i, sizeof(INPUT));
}

HWND app_window(const wchar_t* name, int x, int y) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = &DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Lab.App";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(0, L"Lab.App", name, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, y, 420, 300, nullptr, nullptr, wc.hInstance, nullptr);
    return h;
}

void toggle_desktop() {
    IShellDispatch4* shell = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_Shell, nullptr, CLSCTX_SERVER, __uuidof(IShellDispatch4), reinterpret_cast<void**>(&shell)))) {
        say(L"ToggleDesktop: %08lx", static_cast<unsigned long>(shell->ToggleDesktop()));
        shell->Release();
    }
}

void about() {
    typedef LONG(WINAPI * Rtl)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{sizeof(v)};
    if (auto f = reinterpret_cast<Rtl>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))) f(&v);
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    wchar_t station[64] = {}, desk[64] = {};
    GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, station, sizeof(station), nullptr);
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desk, sizeof(desk), nullptr);
    DWORD ubr = 0, size = sizeof(ubr);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", RRF_RT_REG_DWORD, nullptr, &ubr, &size);
    ANIMATIONINFO ai{sizeof(ai)};
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0);
    say(L"Windows %lu.%lu.%lu.%lu, session %lu, %s\\%s, screen %dx%d, minimize animation %d, shell window %p (%s)", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber, ubr, session, station, desk,
        GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), ai.iMinAnimate, progman(), cls(progman()).c_str());
}

// The desktop may be in front before Win+D: then no other window comes there, and Windows does not say that one did.
void focus_steps() {
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    const int free_x = sw / 2 + 60, free_y = sh - 130;  // where only the desktop is
    const auto win_d = [](const wchar_t* label) {
        say(L"==== %s", label);
        keys({VK_LWIN, 'D'});
        follow(label);
        shot(L"focus");
    };
    const auto launcher = [] {
        if (!FindWindowW(L"Kamil.AppWindow", nullptr)) return;
        const auto visible = [] {
            HWND l = FindWindowW(L"Kamil.Launcher", nullptr);
            return l && IsWindowVisible(l);
        };
        keys({VK_CONTROL, VK_MENU, 'K'});  // general.hotkey of the lab
        pump(700);
        say(L"launcher by its hotkey: %s, front %s", visible() ? L"open" : L"NOT OPEN", cls(GetForegroundWindow()).c_str());
        keys({'N'});
        keys({'O'});
        pump(400);
        shot(L"launcher");
        keys({VK_ESCAPE});
        pump(500);
        say(L"launcher after Escape: %s", visible() ? L"STILL OPEN" : L"closed");
    };
    keys({VK_LWIN, 'M'});
    pump(1300);
    click(free_x, free_y);
    pump(600);
    dump(L"1 nothing open, the desktop clicked");
    status(L"1 nothing open");
    win_d(L"1 Win+D, nothing open");
    dump(L"1 Win+D, nothing open");
    win_d(L"1 Win+D once more");
    launcher();
    status(L"2 launcher used");
    win_d(L"2 Win+D after the launcher");
    launcher();  // over the shown desktop
    win_d(L"2 Win+D once more");

    HWND app = app_window(L"a program", 60, 120);
    SetForegroundWindow(app);
    pump(600);
    click(free_x, free_y);
    pump(600);
    status(L"3 program, desktop clicked");
    win_d(L"3 Win+D, desktop clicked");
    dump(L"3 Win+D, desktop clicked");
    click(free_x, free_y);
    pump(500);
    status(L"3 clicked while shown");
    win_d(L"3 Win+D once more");

    SetForegroundWindow(app);
    pump(400);
    say(L"==== 4 three times in a row");
    for (int i = 0; i < 3; ++i) {
        keys({VK_LWIN, 'D'});
        pump(90);
    }
    follow(L"4 three times in a row");
    keys({VK_LWIN, 'D'});
    pump(1200);

    SetForegroundWindow(app);
    pump(400);
    say(L"==== 5 the corner of the taskbar");
    click(sw - 2, sh - 6);
    follow(L"5 corner of the taskbar");
    shot(L"corner");
    click(sw - 2, sh - 6);
    follow(L"5 corner once more");

    say(L"==== 7 the launcher stays above the widget");
    if (FindWindowW(L"Kamil.AppWindow", nullptr)) {
        keys({VK_CONTROL, VK_MENU, 'K'});
        pump(900);
        keys({VK_LWIN, 'D'});
        pump(900);
        HWND l = FindWindowW(L"Kamil.Launcher", nullptr), n = FindWindowW(L"Kamil.NotesWidget", nullptr);
        if (l && IsWindowVisible(l) && n) say(L"launcher above the widget: %s", below(l, n) ? L"yes" : L"NO");
        shot(L"launcher");
        keys({VK_ESCAPE});
        pump(300);
        keys({VK_LWIN, 'D'});
        pump(900);
    }

    ShowWindow(app, SW_MAXIMIZE);
    SetForegroundWindow(app);
    pump(700);
    status(L"6 maximized program");
    win_d(L"6 Win+D over it");
    win_d(L"6 Win+D once more");
}

// What a program that is started at sign-in hands on to all that it starts itself.
int who(const std::wstring& name) {
    _wfopen_s(&g_file, (g_out + L"\\who-" + name + L".txt").c_str(), L"wb");
    wchar_t dir[MAX_PATH] = {};
    GetCurrentDirectoryW(MAX_PATH, dir);
    BOOL in_job = FALSE;
    IsProcessInJob(GetCurrentProcess(), nullptr, &in_job);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
    if (in_job) {
        QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &limits, sizeof(limits), nullptr);
        QueryInformationJobObject(nullptr, JobObjectBasicUIRestrictions, &ui, sizeof(ui), nullptr);
    }
    const auto put = [](const std::wstring& line) {
        std::string u(line.size() * 3 + 2, 0);
        u.resize(WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), u.data(), static_cast<int>(u.size()), nullptr, nullptr));
        fprintf(g_file, "%s\n", u.c_str());
    };
    wchar_t b[256];
    swprintf_s(b, L"priority %lx, in a job %d, its limits %lx, ui %lx", GetPriorityClass(GetCurrentProcess()), in_job, limits.BasicLimitInformation.LimitFlags, ui.UIRestrictionsClass);
    put(b);
    put(std::wstring(L"folder ") + dir);
    wchar_t* env = GetEnvironmentStringsW();
    for (const wchar_t* e = env; *e; e += wcslen(e) + 1) put(std::wstring(L"env ") + e);
    FreeEnvironmentStringsW(env);
    fclose(g_file);
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    g_t0 = GetTickCount64();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_out = argc > 1 ? argv[1] : L".";
    if (argc > 3 && !wcscmp(argv[2], L"-who")) return who(argv[3]);
    for (int i = 2; i < argc; ++i) {
        if (!wcscmp(argv[i], L"-many")) g_many = true;
        else if (!wcscmp(argv[i], L"-wallpaper")) g_wallpaper = true;
        else if (!wcscmp(argv[i], L"-focus")) g_focus = true;
        else g_watch = argv[i];
    }
    CreateDirectoryW(g_out.c_str(), nullptr);
    _wfopen_s(&g_file, (g_out + L"\\log.txt").c_str(), L"wb");
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    about();
    if (!progman()) {
        say(L"no shell: starting explorer.exe");
        ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
        for (int i = 0; i < 60 && !progman(); ++i) Sleep(500);
        Sleep(4000);
        about();
    }
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, nullptr, &on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_OBJECT_CREATE, 0x8018, nullptr, &on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    shot(L"before");
    if (g_many) {
        ANIMATIONINFO ai{sizeof(ai), TRUE};
        SystemParametersInfoW(SPI_SETANIMATION, sizeof(ai), &ai, SPIF_SENDCHANGE);
        SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, reinterpret_cast<void*>(TRUE), SPIF_SENDCHANGE);
        SystemParametersInfoW(SPI_SETUIEFFECTS, 0, reinterpret_cast<void*>(TRUE), SPIF_SENDCHANGE);
        for (int i = 0; i < 7; ++i) app_window(L"one of many", 20 + 35 * i, 60 + 30 * i);
        about();
    }
    if (g_wallpaper) {
        DWORD_PTR r = 0;
        SendMessageTimeoutW(progman(), 0x052C, 0xD, 0, SMTO_NORMAL, 2000, &r);
        SendMessageTimeoutW(progman(), 0x052C, 0xD, 1, SMTO_NORMAL, 2000, &r);
        pump(800);
        dump(L"the desktop split in two");
    }
    if (g_focus) {
        make_tries();
        pump(600);
        focus_steps();
        Gdiplus::GdiplusShutdown(token);
        return 0;
    }
    HWND app = app_window(L"a program", 60, 120);
    SetForegroundWindow(app);
    pump(600);
    make_tries();
    pump(800);
    dump(L"start");
    status(L"start");
    shot(L"start");

    say(L"==== Win+D");
    keys({VK_LWIN, 'D'});
    follow(L"after Win+D");
    dump(L"after Win+D");
    shot(L"win-d");
    say(L"==== Win+D again");
    keys({VK_LWIN, 'D'});
    follow(L"after the second Win+D");
    dump(L"after the second Win+D");
    shot(L"win-d-again");

    say(L"==== Win+D, then a program comes to the front");
    keys({VK_LWIN, 'D'});
    pump(1500);
    status(L"desktop is shown");
    HWND second = app_window(L"another program", 160, 220);
    SetForegroundWindow(second);
    follow(L"program in front");
    shot(L"program-in-front");
    dump(L"program in front");

    say(L"==== the button at the end of the taskbar (ToggleDesktop)");
    toggle_desktop();
    follow(L"after ToggleDesktop");
    shot(L"toggle");
    toggle_desktop();
    follow(L"after ToggleDesktop again");

    say(L"==== Win+M");
    keys({VK_LWIN, 'M'});
    follow(L"after Win+M");
    shot(L"win-m");
    dump(L"end");
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
