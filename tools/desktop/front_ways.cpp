#include "front_ways.h"

#include <cstdio>
#include <string>

#include "platform/win.h"
#include "platform/window_focus.h"

namespace kamil {

namespace {

// Of ten ways only Escape worked (2026-12-31, Windows 10 and 11): asking again and again, Alt, an empty mouse event, the
// input of the other thread, SwitchToThisWindow, minimizing, no foreground lock, even a click did not.
constexpr const wchar_t* kWays[] = {L"plain", L"escape", L"escape, focus", L"escape by timer"};
int g_way = -1, g_ticks = 0, g_tries = 0;
ULONGLONG g_since = 0;
std::wstring g_log;

void note(const std::wstring& s) { g_log += L" " + s + L"@" + std::to_wstring(GetTickCount64() - g_since); }

std::wstring who(HWND hwnd) {
    wchar_t cls[80] = {};
    if (hwnd) GetClassNameW(hwnd, cls, 80);
    return window_exe_name(hwnd) + L"/" + cls;
}

void go(HWND hwnd) {
    const HWND front = GetForegroundWindow();
    SetForegroundWindow(hwnd);
    if (g_way == 0 || GetForegroundWindow() == hwnd) return;
    if (g_way == 3) {
        g_tries = 0;
        SetTimer(hwnd, 2, 25, nullptr);
        return;
    }
    for (int i = 0; i < 40 && GetForegroundWindow() != hwnd; ++i) {
        if (i % 10 == 0 && GetForegroundWindow() == front) press_key(VK_ESCAPE);
        Sleep(20);
        SetForegroundWindow(hwnd);
    }
    if (g_way == 2) SetFocus(hwnd);
}

LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ACTIVATE: note(LOWORD(wp) ? L"ACTIVE" : L"inactive(" + who(reinterpret_cast<HWND>(lp)) + L")"); break;
        case WM_SETFOCUS: note(L"FOCUS"); break;
        case WM_KILLFOCUS: note(L"nofocus"); break;
        case WM_KEYDOWN: note(L"key" + std::to_wstring(wp)); break;
        case WM_SYSKEYDOWN: note(L"syskey" + std::to_wstring(wp)); break;
        case WM_HOTKEY: {
            KillTimer(hwnd, 1);
            KillTimer(hwnd, 2);
            g_way = (g_way + 1) % static_cast<int>(std::size(kWays));
            g_ticks = 0;
            g_log.clear();
            g_since = GetTickCount64();
            const std::wstring front = who(GetForegroundWindow());
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            go(hwnd);
            wprintf(L"  %-16ls in front %ls", kWays[g_way], front.c_str());
            wprintf(L" -> %ls (%llu ms)", GetForegroundWindow() == hwnd ? L"THERE" : L"no", GetTickCount64() - g_since);
            SetTimer(hwnd, 1, 500, nullptr);
            return 0;
        }
        case WM_CHAR: note(std::wstring(L"CHAR ") + static_cast<wchar_t>(wp > 32 ? wp : L'?')); return 0;
        case WM_TIMER:
            if (wp == 2) {
                if (GetForegroundWindow() != hwnd && is_windows_flyout(GetForegroundWindow())) {
                    if (g_tries++ % 8 == 0) press_key(VK_ESCAPE), note(L"esc");
                } else {
                    SetForegroundWindow(hwnd);
                }
                if (GetForegroundWindow() == hwnd || g_tries > 40) KillTimer(hwnd, 2), SetFocus(hwnd), note(L"done");
                return 0;
            }
            if (++g_ticks == 1) wprintf(L", after 500 ms %ls", GetForegroundWindow() == hwnd ? L"THERE" : (L"no: " + who(GetForegroundWindow())).c_str());
            if (g_ticks < 4) return 0;
            KillTimer(hwnd, 1);
            wprintf(L"\n     %ls\n", g_log.c_str());
            fflush(stdout);
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            const HDC dc = BeginPaint(hwnd, &ps);
            TextOutW(dc, 20, 20, kWays[g_way < 0 ? 0 : g_way], lstrlenW(kWays[g_way < 0 ? 0 : g_way]));
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int try_ways_to_the_front() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = &proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Kamil.FrontWays";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    const int w = GetSystemMetrics(SM_CXSCREEN);
    const HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"front", WS_POPUP, w / 2 - 100, 160, 500, 200, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, SW_HIDE);  // the first call takes what the starting program asked for
    if (!hwnd || !RegisterHotKey(hwnd, 1, MOD_CONTROL | MOD_ALT, 'J')) return 1;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

}  // namespace kamil
