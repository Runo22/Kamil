#include "front_ways.h"

#include <cstdio>
#include <string>

#include "platform/win.h"
#include "platform/window_focus.h"

namespace kamil {

namespace {

constexpr const wchar_t* kWays[] = {L"plain", L"alt", L"empty mouse event", L"attach", L"switch", L"minimize", L"no lock timeout", L"escape", L"click", L"again and again"};
int g_way = -1, g_chars = 0, g_ticks = 0;
ULONGLONG g_since = 0;

void keys(WORD vk) {
    INPUT in[2]{};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = vk;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

void go(HWND hwnd) {
    const HWND front = GetForegroundWindow();
    switch (g_way) {
        case 0: SetForegroundWindow(hwnd); break;
        case 1:
            keys(VK_MENU);
            SetForegroundWindow(hwnd);
            break;
        case 2: {
            INPUT in{};
            in.type = INPUT_MOUSE;
            SendInput(1, &in, sizeof(INPUT));
            SetForegroundWindow(hwnd);
            break;
        }
        case 3: {
            const DWORD other = GetWindowThreadProcessId(front, nullptr), own = GetCurrentThreadId();
            const BOOL ok = AttachThreadInput(own, other, TRUE);
            BringWindowToTop(hwnd);
            SetForegroundWindow(hwnd);
            SetFocus(hwnd);
            if (ok) AttachThreadInput(own, other, FALSE);
            break;
        }
        case 4: SwitchToThisWindow(hwnd, TRUE); break;
        case 5:
            ShowWindow(hwnd, SW_MINIMIZE);
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
            break;
        case 6: {
            DWORD was = 0;
            SystemParametersInfoW(SPI_GETFOREGROUNDLOCKTIMEOUT, 0, &was, 0);
            const BOOL ok = SystemParametersInfoW(SPI_SETFOREGROUNDLOCKTIMEOUT, 0, nullptr, SPIF_SENDCHANGE);
            wprintf(L"  (timeout was %lu, set: %d)", was, ok);
            SetForegroundWindow(hwnd);
            if (ok) SystemParametersInfoW(SPI_SETFOREGROUNDLOCKTIMEOUT, 0, reinterpret_cast<void*>(static_cast<ULONG_PTR>(was)), SPIF_SENDCHANGE);
            break;
        }
        case 7:
            for (int i = 0; i < 40 && GetForegroundWindow() != hwnd; ++i) {
                if (i % 10 == 0 && GetForegroundWindow() == front) keys(VK_ESCAPE);
                Sleep(20);
                SetForegroundWindow(hwnd);
            }
            break;
        case 8: {
            RECT r{};
            GetWindowRect(hwnd, &r);
            POINT at{};
            GetCursorPos(&at);
            SetCursorPos((r.left + r.right) / 2, (r.top + r.bottom) / 2);
            INPUT in[2]{};
            in[0].type = in[1].type = INPUT_MOUSE;
            in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, in, sizeof(INPUT));
            SetCursorPos(at.x, at.y);
            break;
        }
        case 9:
            for (int i = 0; i < 40 && GetForegroundWindow() != hwnd; ++i) {
                SetForegroundWindow(hwnd);
                Sleep(20);
            }
            break;
    }
}

LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_HOTKEY: {
            KillTimer(hwnd, 1);
            g_way = (g_way + 1) % static_cast<int>(std::size(kWays));
            g_chars = g_ticks = 0;
            wprintf(L"  %-18ls in front %-28ls", kWays[g_way], window_exe_name(GetForegroundWindow()).c_str());
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            g_since = GetTickCount64();
            go(hwnd);
            wprintf(L" -> %ls (%llu ms)", GetForegroundWindow() == hwnd ? L"THERE" : L"no", GetTickCount64() - g_since);
            SetTimer(hwnd, 1, 500, nullptr);
            return 0;
        }
        case WM_CHAR:
            if (wp > 32) ++g_chars;
            return 0;
        case WM_TIMER:
            if (++g_ticks == 1) wprintf(L", after 500 ms %ls", GetForegroundWindow() == hwnd ? L"THERE" : (L"no: " + window_exe_name(GetForegroundWindow())).c_str());
            if (g_ticks < 3) return 0;
            KillTimer(hwnd, 1);
            wprintf(L", typed here: %d\n", g_chars);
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
