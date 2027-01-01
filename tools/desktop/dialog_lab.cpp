// The windows in which programs ask for a file, and what src/platform/file_dialog.cpp does with them. dialog_lab.exe
//   show <kind> <folder> <name> <out>   opens one and writes what was chosen; kinds: open save folder old tree
//   tree                                the parts of the one in front
//   trace <folder>                      types the folder and presses the button, then says what changes and when
//   try <way> <folder>                  other ways to make it go there: hidden click keys replace notify
//   where                               what it shows
//   go <folder> | look <folder> | file <file>   what Kamil does; look: without choosing the folder
//   explorer                            the folders that are open in Explorer
#include "platform/win.h"

#include <commdlg.h>
#include <shlobj.h>

#include <cstdio>

#include "core/text.h"
#include "platform/file_dialog.h"

using namespace kamil;

namespace {

void print(const std::wstring& s) {
    printf("%s\n", narrow(s).c_str());
    fflush(stdout);
}

std::wstring text_of(HWND w) {
    wchar_t b[1024]{};
    DWORD_PTR r = 0;
    SendMessageTimeoutW(w, WM_GETTEXT, 1024, reinterpret_cast<LPARAM>(b), SMTO_ABORTIFHUNG, 500, &r);
    return b;
}

std::wstring class_of(HWND w) {
    wchar_t b[128]{};
    GetClassNameW(w, b, 128);
    return b;
}

HWND front_dialog() {
    HWND w = GetForegroundWindow();
    if (class_of(w) == L"#32770") return w;
    print(L"  in front: " + class_of(w) + L" \"" + text_of(w) + L"\"");
    for (w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT))
        if (IsWindowVisible(w) && class_of(w) == L"#32770") return w;
    return nullptr;
}

UINT_PTR CALLBACK hook(HWND, UINT, WPARAM, LPARAM) { return 0; }

std::wstring choose(const std::wstring& kind, const std::wstring& folder, const std::wstring& name) {
    if (kind == L"old") {
        wchar_t file[MAX_PATH]{};
        wcscpy_s(file, name.c_str());
        OPENFILENAMEW o{sizeof(o)};
        o.lpstrFilter = L"Text\0*.txt\0All\0*.*\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        o.lpstrInitialDir = folder.c_str();
        o.Flags = OFN_EXPLORER | OFN_ENABLEHOOK | OFN_ENABLESIZING;  // a hook gives the looks of Windows XP
        o.lpfnHook = hook;
        return GetSaveFileNameW(&o) ? file : L"(cancelled)";
    }
    if (kind == L"tree") {
        BROWSEINFOW b{};
        b.lpszTitle = L"Choose a folder";
        b.ulFlags = BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
        wchar_t path[MAX_PATH]{};
        PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&b);
        return id && SHGetPathFromIDListW(id, path) ? path : L"(cancelled)";
    }
    ComPtr<IFileDialog> d;
    if (kind == L"save") CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d));
    else CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&d));
    if (!d) return L"(no dialog)";
    const COMDLG_FILTERSPEC types[] = {{L"Text", L"*.txt"}, {L"All", L"*.*"}};
    DWORD options = 0;
    d->GetOptions(&options);
    if (kind == L"folder") d->SetOptions(options | FOS_PICKFOLDERS);
    else d->SetFileTypes(2, types);
    ComPtr<IShellItem> start;
    if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&start)))) d->SetFolder(start.Get());
    if (!name.empty()) d->SetFileName(name.c_str());
    if (d->Show(nullptr) != S_OK) return L"(cancelled)";
    ComPtr<IShellItem> chosen;
    wchar_t* path = nullptr;
    if (FAILED(d->GetResult(&chosen)) || FAILED(chosen->GetDisplayName(SIGDN_FILESYSPATH, &path))) return L"(no path)";
    const std::wstring result = path;
    CoTaskMemFree(path);
    return result;
}

void tree(HWND parent, int depth) {
    for (HWND w = GetWindow(parent, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (!IsWindowVisible(w)) continue;
        RECT r{};
        GetWindowRect(w, &r);
        print(std::wstring(static_cast<size_t>(depth) * 2, L' ') + class_of(w) + L" #" + std::to_wstring(GetDlgCtrlID(w)) + L" \"" + text_of(w).substr(0, 80) + L"\" " + std::to_wstring(r.right - r.left) + L"x" +
              std::to_wstring(r.bottom - r.top));
        tree(w, depth + 1);
    }
}

const wchar_t* answer(DialogAnswer a) { return a == DialogAnswer::Done ? L"done" : a == DialogAnswer::NotAllowed ? L"not allowed" : a == DialogAnswer::Gone ? L"gone" : L"silent"; }

HWND find(HWND parent, const wchar_t* cls, bool hidden_too) {
    struct Look {
        const wchar_t* cls;
        bool hidden_too;
        HWND found;
    } look{cls, hidden_too, nullptr};
    EnumChildWindows(
        parent,
        [](HWND w, LPARAM lp) -> BOOL {
            auto& l = *reinterpret_cast<Look*>(lp);
            if ((!l.hidden_too && !IsWindowVisible(w)) || class_of(w) != l.cls) return TRUE;
            l.found = w;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&look));
    return look.found;
}

std::wstring focus_of(HWND w) {
    GUITHREADINFO g{sizeof(g)};
    if (!GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &g)) return L"?";
    return class_of(g.hwndFocus) + L" #" + std::to_wstring(GetDlgCtrlID(g.hwndFocus));
}

// What changes, and when.
void watch(const FileDialog& d, DWORD ms) {
    const ULONGLONG t = GetTickCount64();
    std::wstring last;
    while (GetTickCount64() - t < ms) {
        const std::wstring now = L"place \"" + dialog_place(d) + L"\", name \"" + text_of(d.name) + L"\", focus " + focus_of(d.window) + (IsWindow(d.window) ? IsWindowEnabled(d.window) ? L"" : L", ASKS SOMETHING" : L", closed");
        if (now != last) print(L"    " + std::to_wstring(GetTickCount64() - t) + L" ms: " + now);
        last = now;
        Sleep(10);
    }
}

void key(WORD vk, bool up) {
    INPUT i{};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &i, sizeof(i));
}

void attempt(const FileDialog& d, const std::wstring& way, const std::wstring& folder) {
    const LPARAM text = reinterpret_cast<LPARAM>(folder.c_str());
    const HWND ok = GetDlgItem(d.window, IDOK), band = find(d.window, L"Address Band Root", true);
    auto press = [&] { PostMessageW(d.window, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(ok)); };
    if (way == L"replace") {
        SendMessageW(d.name, EM_SETSEL, 0, -1);
        SendMessageW(d.name, EM_REPLACESEL, TRUE, text);
        press();
    } else if (way == L"notify") {
        SendMessageW(d.name, WM_SETTEXT, 0, text);
        const HWND combo = GetParent(d.name);
        SendMessageW(GetParent(combo), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(combo), CBN_EDITCHANGE), reinterpret_cast<LPARAM>(combo));
        press();
    } else {
        HWND edit = band ? find(band, L"Edit", true) : nullptr;
        print(L"    the address bar " + std::wstring(edit ? IsWindowVisible(edit) ? L"has a box" : L"has a hidden box" : L"has no box") + L", focus " + focus_of(d.window));
        if (way == L"click") {
            const HWND crumbs = find(band, L"ToolbarWindow32", false);
            RECT r{};
            GetClientRect(crumbs, &r);
            const LPARAM at = MAKELPARAM(r.right - 4, r.bottom / 2);
            PostMessageW(crumbs, WM_LBUTTONDOWN, MK_LBUTTON, at);
            PostMessageW(crumbs, WM_LBUTTONUP, 0, at);
        } else if (way == L"keys") {
            SetForegroundWindow(d.window);
            Sleep(60);
            key(VK_CONTROL, false), key('L', false), key('L', true), key(VK_CONTROL, true);
        }
        const ULONGLONG t = GetTickCount64();
        for (edit = nullptr; GetTickCount64() - t < 1000; Sleep(5)) {
            edit = band ? find(band, L"Edit", way == L"hidden") : nullptr;
            if (edit) break;
        }
        if (!edit) return print(L"    no box to type in"), watch(d, 300);
        print(L"    the box is there after " + std::to_wstring(GetTickCount64() - t) + L" ms: \"" + text_of(edit) + L"\", focus " + focus_of(d.window));
        SendMessageW(edit, WM_SETTEXT, 0, text);
        PostMessageW(edit, WM_KEYDOWN, VK_RETURN, 0x001C0001);
        PostMessageW(edit, WM_KEYUP, VK_RETURN, 0xC01C0001);
    }
    watch(d, 1500);
    PostMessageW(d.window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(d.name), TRUE);
    Sleep(150);
    print(L"    the name again: focus " + focus_of(d.window) + L", name \"" + text_of(d.name) + L"\"");
}

void state(const FileDialog& d) {
    static const wchar_t* const kinds[] = {L"open", L"save", L"folder"};
    print(std::wstring(L"  ") + kinds[static_cast<int>(d.kind)] + L" \"" + d.title + L"\", place \"" + dialog_place(d) + L"\", name \"" + text_of(d.name) + L"\"");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDPIAware();
    const std::wstring what = argc > 1 ? argv[1] : L"";
    if (what == L"show" && argc > 5) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const std::wstring chosen = choose(argv[2], argv[3], argv[4]);
        if (FILE* f = _wfopen(argv[5], L"wb")) {
            fputs(narrow(chosen).c_str(), f);
            fclose(f);
        }
        return 0;
    }
    if (what == L"explorer") {
        const ULONGLONG t = GetTickCount64();
        const auto folders = explorer_folders();
        for (const auto& f : folders) print(L"  " + f);
        print(L"  " + std::to_wstring(GetTickCount64() - t) + L" ms");
        return 0;
    }
    const HWND w = front_dialog();
    if (!w) return print(L"  no dialog"), 1;
    if (what == L"tree") {
        print(L"  \"" + text_of(w) + L"\"");
        tree(w, 2);
        return 0;
    }
    LARGE_INTEGER a{}, b{}, f{};
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    const auto d = file_dialog_of(w);
    QueryPerformanceCounter(&b);
    if (!d) return print(L"  not a window for files"), 1;
    print(L"  recognised in " + std::to_wstring((b.QuadPart - a.QuadPart) * 1'000'000 / f.QuadPart) + L" us");
    state(*d);
    if (what == L"trace" && argc > 2) {
        const std::wstring path = argv[2];
        SendMessageW(d->name, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(path.c_str()));
        PostMessageW(w, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(w, IDOK)));
        const ULONGLONG t = GetTickCount64();
        std::wstring place, name;
        while (GetTickCount64() - t < 2500) {
            const std::wstring p = dialog_place(*d), n = text_of(d->name);
            if (p != place || n != name) print(L"  " + std::to_wstring(GetTickCount64() - t) + L" ms: place \"" + p + L"\", name \"" + n + L"\"" + (IsWindow(w) ? L"" : L", closed"));
            place = p, name = n;
            Sleep(10);
        }
    } else if (what == L"try" && argc > 3) {
        attempt(*d, argv[2], argv[3]);
    } else if ((what == L"go" || what == L"look" || what == L"file") && argc > 2) {
        const ULONGLONG t = GetTickCount64();
        const DialogAnswer r = what == L"file" ? dialog_open(*d, argv[2]) : dialog_go_to(*d, argv[2], what == L"go");
        print(std::wstring(L"  ") + answer(r) + L" in " + std::to_wstring(GetTickCount64() - t) + L" ms");
        Sleep(300);
        if (IsWindow(w)) state(*d);
        else print(L"  closed");
    }
    return 0;
}
