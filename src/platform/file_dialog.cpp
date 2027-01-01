#include "platform/file_dialog.h"

#include <exdisp.h>
#include <oleauto.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>

#include "core/text.h"

namespace kamil {

namespace {

// Numbers of the controls since Windows 95 (dlgs.h); the windows of today still have them.
constexpr int kNameCombo = 0x47C, kNameEdit = 0x480, kFolderCombo = 0x471;
constexpr UINT kAnswerMs = 500;
constexpr DWORD kGoMs = 4000;  // a folder on a sleeping disk or in the network

std::wstring class_of(HWND w) {
    wchar_t name[128]{};
    GetClassNameW(w, name, 128);
    return name;
}

// The first one below `parent`, at any depth, that can be seen.
HWND below(HWND parent, const wchar_t* cls) {
    struct Look {
        const wchar_t* cls;
        HWND found;
    } look{cls, nullptr};
    EnumChildWindows(
        parent,
        [](HWND w, LPARAM lp) -> BOOL {
            auto& l = *reinterpret_cast<Look*>(lp);
            if (!IsWindowVisible(w) || class_of(w) != l.cls) return TRUE;
            l.found = w;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&look));
    return look.found;
}

// Sends and does not wait for a program that hangs.
bool ask(HWND w, UINT message, WPARAM wp, LPARAM lp, DWORD_PTR* answer = nullptr) {
    DWORD_PTR result = 0;
    const bool ok = SendMessageTimeoutW(w, message, wp, lp, SMTO_ABORTIFHUNG, kAnswerMs, &result) != 0;
    if (answer) *answer = result;
    return ok;
}

std::wstring text_of(HWND w) {
    DWORD_PTR size = 0;
    if (!ask(w, WM_GETTEXTLENGTH, 0, 0, &size) || size == 0) return {};
    std::wstring s(std::min<size_t>(size, 32767) + 1, L'\0');
    DWORD_PTR got = 0;
    if (!ask(w, WM_GETTEXT, s.size(), reinterpret_cast<LPARAM>(s.data()), &got)) return {};
    s.resize(std::min<size_t>(got, s.size()));
    return s;
}

bool set_text(HWND w, const std::wstring& text) { return ask(w, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str())); }

bool press_ok(const FileDialog& d) {
    return PostMessageW(d.window, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(d.window, IDOK))) != FALSE;
}

}  // namespace

std::optional<FileDialog> file_dialog_of(HWND window) {
    if (!window || class_of(window) != L"#32770" || !IsWindowVisible(window) || !IsWindowEnabled(window)) return std::nullopt;
    const bool modern = below(window, L"DUIViewWndClassName") != nullptr;
    if (!modern && !below(window, L"SHELLDLL_DefView")) return std::nullopt;
    FileDialog d;
    d.window = window;
    d.modern = modern;
    if (const HWND combo = GetDlgItem(window, kNameCombo); combo && IsWindowVisible(combo)) {
        d.name = below(combo, L"Edit");
        d.kind = modern ? FileDialog::Kind::Open : FileDialog::Kind::Save;  // the old ones do not say which one they are
    } else if (const HWND in_view = modern ? below(window, L"FloatNotifySink") : nullptr) {
        d.name = below(in_view, L"Edit");
        d.kind = FileDialog::Kind::Save;
    } else if (const HWND edit = GetDlgItem(window, kNameEdit); edit && IsWindowVisible(edit)) {
        d.name = edit;
        d.kind = modern ? FileDialog::Kind::Folder : FileDialog::Kind::Save;
    }
    if (!d.name) return std::nullopt;
    wchar_t title[256]{};
    GetWindowTextW(window, title, 256);  // of a window of another program: what Windows knows, it is not asked
    d.title = title;
    return d;
}

std::wstring dialog_place(const FileDialog& dialog) {
    // "Adres: C:\Users\x\Belgeler"; the word is in the language of Windows.
    const HWND bar = below(dialog.window, L"Breadcrumb Parent");
    const HWND tools = bar ? FindWindowExW(bar, nullptr, L"ToolbarWindow32", nullptr) : nullptr;
    const std::wstring text = tools ? text_of(tools) : std::wstring();
    const size_t colon = text.find(L": ");
    return colon == std::wstring::npos ? text : text.substr(colon + 2);
}

namespace {

// The control that gets what is typed in that window.
HWND focus_in(HWND window) {
    GUITHREADINFO info{sizeof(info)};
    return GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) ? info.hwndFocus : nullptr;
}

template <typename F>
bool wait_until(DWORD ms, F&& done) {
    const DWORD start = GetTickCount();
    while (!done()) {
        if (GetTickCount() - start > ms) return false;
        Sleep(10);
    }
    return true;
}

bool closed(const FileDialog& d) { return !IsWindow(d.window) || !IsWindowVisible(d.window); }

// Kamil has just closed: until that window is in front again it does nothing of what it is told.
void wait_for_front(const FileDialog& d) {
    wait_until(600, [&] { return GetForegroundWindow() == d.window; });
}

// What its button does depends on where the keyboard is: in the list it opens what is selected there.
void keyboard_to_name(const FileDialog& d) {
    wait_for_front(d);
    if (focus_in(d.window) == d.name) return;
    PostMessageW(d.window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(d.name), TRUE);
    wait_until(600, [&] { return focus_in(d.window) == d.name; });
}

// By the address bar, as one does it by hand: a click on its empty end, the folder, Enter. What is typed as the name stays,
// and Enter saves nothing there. Only when that box has the keyboard: else the window takes Enter for its button "Save".
// The name box is no way for "Save As": it shows a text that another program puts there, but the window goes by what the user
// typed, and its button saves the file under the old name in the old folder. Both seen on Windows 10 and 11, 2027-01-01.
DialogAnswer go_by_address(const FileDialog& d, const std::wstring& folder) {
    wait_for_front(d);
    const HWND band = below(d.window, L"Address Band Root"), bar = band ? below(band, L"Breadcrumb Parent") : nullptr;
    const HWND crumbs = bar ? below(bar, L"ToolbarWindow32") : nullptr;
    if (!crumbs) return DialogAnswer::Silent;
    RECT r{};
    GetClientRect(crumbs, &r);
    const LPARAM at = MAKELPARAM(r.right - 4, r.bottom / 2);
    SetLastError(0);
    if (!PostMessageW(crumbs, WM_LBUTTONDOWN, MK_LBUTTON, at)) return GetLastError() == ERROR_ACCESS_DENIED ? DialogAnswer::NotAllowed : DialogAnswer::Silent;
    PostMessageW(crumbs, WM_LBUTTONUP, 0, at);
    HWND box = nullptr;
    auto ready = [&] { return (box = below(band, L"Edit")) != nullptr && focus_in(d.window) == box; };
    if (!wait_until(1500, ready) || !set_text(box, folder) || text_of(box) != folder || !ready()) return closed(d) ? DialogAnswer::Gone : DialogAnswer::Silent;
    PostMessageW(box, WM_KEYDOWN, VK_RETURN, 0x001C0001);
    PostMessageW(box, WM_KEYUP, VK_RETURN, static_cast<LPARAM>(0xC01C0001));
    // The box gives way to the folder's name when it is shown, and the keyboard goes to the list: then back to the name.
    const bool there = wait_until(kGoMs, [&] { return closed(d) || (!below(band, L"Edit") && focus_in(d.window) != box); });
    if (closed(d)) return DialogAnswer::Gone;
    PostMessageW(d.window, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(d.name), TRUE);
    return there ? DialogAnswer::Done : DialogAnswer::Silent;
}

// It shows this folder. The old ones have only its name, above the list.
bool shows(const FileDialog& d, std::wstring folder) {
    while (folder.size() > 3 && folder.ends_with(L'\\')) folder.pop_back();
    if (d.modern) return fold(dialog_place(d)) == fold(folder);
    const HWND above = GetDlgItem(d.window, kFolderCombo);
    return above && fold(text_of(above)) == fold(folder.substr(folder.rfind(L'\\') + 1));
}

// By the name box: types the folder there and presses the button. Not for "Save As" of today, see above.
DialogAnswer go_by_name(const FileDialog& d, const std::wstring& folder) {
    keyboard_to_name(d);
    const std::wstring typed = text_of(d.name), path = folder.ends_with(L'\\') ? folder : folder + L"\\";
    SetLastError(0);
    if (!set_text(d.name, path)) return GetLastError() == ERROR_ACCESS_DENIED ? DialogAnswer::NotAllowed : DialogAnswer::Silent;
    if (text_of(d.name) != path) return DialogAnswer::Silent;
    if (!press_ok(d)) return DialogAnswer::NotAllowed;
    // The box is emptied when the folder is shown; not when it was shown already.
    const DWORD start = GetTickCount();
    const bool there = wait_until(kGoMs, [&] { return closed(d) || text_of(d.name) != path || (GetTickCount() - start > 300 && shows(d, folder)); });
    if (closed(d)) return d.kind == FileDialog::Kind::Folder ? DialogAnswer::Done : DialogAnswer::Gone;
    if (d.kind == FileDialog::Kind::Folder) return there ? DialogAnswer::Done : DialogAnswer::Silent;
    set_text(d.name, typed);
    const size_t dot = typed.rfind(L'.');
    ask(d.name, EM_SETSEL, 0, static_cast<LPARAM>(dot == std::wstring::npos || dot == 0 ? typed.size() : dot));
    return there ? DialogAnswer::Done : DialogAnswer::Silent;
}

}  // namespace

DialogAnswer dialog_go_to(const FileDialog& d, const std::wstring& folder, bool choose) {
    if (!IsWindow(d.window)) return DialogAnswer::Gone;
    const DWORD attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return DialogAnswer::Gone;
    DialogAnswer answer = d.modern ? go_by_address(d, folder) : go_by_name(d, folder);
    if (answer == DialogAnswer::Silent && d.modern && d.kind != FileDialog::Kind::Save && !closed(d)) answer = go_by_name(d, folder);
    if (answer == DialogAnswer::Done && choose && d.kind == FileDialog::Kind::Folder && !closed(d)) {
        press_ok(d);
        wait_until(kGoMs, [&] { return closed(d); });  // if not, the folder is there to be chosen by hand
    }
    return answer;
}

DialogAnswer dialog_open(const FileDialog& d, const std::wstring& file) {
    if (!IsWindow(d.window) || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return DialogAnswer::Gone;
    keyboard_to_name(d);
    SetLastError(0);
    if (!set_text(d.name, file)) return GetLastError() == ERROR_ACCESS_DENIED ? DialogAnswer::NotAllowed : DialogAnswer::Silent;
    if (text_of(d.name) != file) return DialogAnswer::Silent;
    if (!press_ok(d)) return DialogAnswer::NotAllowed;
    return wait_until(kGoMs, [&] { return closed(d); }) ? DialogAnswer::Done : DialogAnswer::Silent;
}

std::vector<std::wstring> explorer_folders() {
    std::vector<std::wstring> folders;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    {
        ComPtr<IShellWindows> windows;
        long count = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows)))) windows->get_Count(&count);
        std::vector<std::pair<HWND, std::wstring>> open;
        for (long i = 0; i < count; ++i) {
            VARIANT index;
            VariantInit(&index);
            index.vt = VT_I4;
            index.lVal = i;
            ComPtr<IDispatch> item;
            ComPtr<IWebBrowserApp> browser;
            if (FAILED(windows->Item(index, &item)) || !item || FAILED(item.As(&browser))) continue;
            SHANDLE_PTR handle = 0;
            BSTR url = nullptr;
            wchar_t path[MAX_PATH * 4]{};
            DWORD size = static_cast<DWORD>(std::size(path));
            if (SUCCEEDED(browser->get_HWND(&handle)) && SUCCEEDED(browser->get_LocationURL(&url)) && url && SUCCEEDED(PathCreateFromUrlW(url, path, &size, 0)) && path[0])
                open.emplace_back(reinterpret_cast<HWND>(handle), path);
            SysFreeString(url);
        }
        // From the top of the pile down.
        for (HWND w = GetTopWindow(nullptr); w && !open.empty(); w = GetWindow(w, GW_HWNDNEXT))
            for (const auto& [window, path] : open)
                if (window == w && std::none_of(folders.begin(), folders.end(), [&](const std::wstring& f) { return fold(f) == fold(path); })) folders.push_back(path);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return folders;
}

}  // namespace kamil
