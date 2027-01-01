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
constexpr int kNameCombo = 0x47C, kNameEdit = 0x480;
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

DialogAnswer dialog_go_to(const FileDialog& d, const std::wstring& folder) {
    if (!IsWindow(d.window)) return DialogAnswer::Gone;
    const DWORD attributes = GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) return DialogAnswer::Gone;
    // "Save As" shows what is typed for it here but goes by what the user typed: with its button pressed it would save the file
    // under the old name in the old folder (seen on Windows 10 and 11, 2027-01-01). Never press it.
    if (d.modern && d.kind == FileDialog::Kind::Save) return DialogAnswer::Silent;
    const std::wstring typed = text_of(d.name);
    SetLastError(0);
    const std::wstring path = d.kind == FileDialog::Kind::Folder || folder.ends_with(L'\\') ? folder : folder + L"\\";
    if (!set_text(d.name, path)) return GetLastError() == ERROR_ACCESS_DENIED ? DialogAnswer::NotAllowed : DialogAnswer::Silent;
    if (text_of(d.name) != path) return DialogAnswer::Silent;
    if (!press_ok(d)) return DialogAnswer::NotAllowed;
    const DWORD start = GetTickCount();
    if (d.kind == FileDialog::Kind::Folder) {
        while (IsWindow(d.window) && IsWindowVisible(d.window) && GetTickCount() - start < kGoMs) Sleep(15);
        return IsWindow(d.window) && IsWindowVisible(d.window) ? DialogAnswer::Silent : DialogAnswer::Done;
    }
    // The box is emptied when the folder is shown; then the name can come back.
    std::wstring now = path;
    while (IsWindow(d.window) && now == path && GetTickCount() - start < kGoMs) {
        Sleep(15);
        now = text_of(d.name);
    }
    if (!IsWindow(d.window)) return DialogAnswer::Gone;
    set_text(d.name, typed);
    const size_t dot = typed.rfind(L'.');
    ask(d.name, EM_SETSEL, 0, static_cast<LPARAM>(dot == std::wstring::npos || dot == 0 ? typed.size() : dot));
    return now == path ? DialogAnswer::Silent : DialogAnswer::Done;
}

DialogAnswer dialog_open(const FileDialog& d, const std::wstring& file) {
    if (!IsWindow(d.window) || GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) return DialogAnswer::Gone;
    SetLastError(0);
    if (!set_text(d.name, file)) return GetLastError() == ERROR_ACCESS_DENIED ? DialogAnswer::NotAllowed : DialogAnswer::Silent;
    if (text_of(d.name) != file) return DialogAnswer::Silent;
    if (!press_ok(d)) return DialogAnswer::NotAllowed;
    const DWORD start = GetTickCount();
    while (IsWindow(d.window) && IsWindowVisible(d.window) && GetTickCount() - start < kGoMs) Sleep(15);
    return IsWindow(d.window) && IsWindowVisible(d.window) ? DialogAnswer::Silent : DialogAnswer::Done;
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
