// The programs of the Run key start when Explorer has settled, one after the other in no particular order. A task that
// runs at sign-in waits for none of that, so the hotkey works as soon as the desktop is there. For one's own account it
// needs no administrator rights.

#include "platform/autostart.h"

#include "platform/win.h"

#include <sddl.h>
#include <taskschd.h>

#include <string>
#include <vector>

#include "core/log.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kArguments[] = L"--autostart";

class Bstr {
public:
    explicit Bstr(const std::wstring& s) : b_(SysAllocString(s.c_str())) {}
    ~Bstr() { SysFreeString(b_); }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    operator BSTR() const { return b_; }

private:
    BSTR b_;
};

std::wstring escaped(const std::wstring& s) {
    std::wstring out;
    for (const wchar_t c : s) {
        if (c == L'&') out += L"&amp;";
        else if (c == L'<') out += L"&lt;";
        else if (c == L'>') out += L"&gt;";
        else out += c;
    }
    return out;
}

// Other users of the computer have tasks of their own: a name each.
std::wstring task_name() {
    wchar_t user[257] = {};
    DWORD n = 257;
    if (!GetUserNameW(user, &n)) return L"Kamil";
    return std::wstring(L"Kamil (") + user + L")";
}

std::wstring user_sid() {
    std::wstring sid;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return sid;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    wchar_t* text = nullptr;
    if (size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text)) {
        sid = text;
        LocalFree(text);
    }
    CloseHandle(token);
    return sid;
}

ComPtr<ITaskFolder> task_folder(HRESULT* hr) {
    ComPtr<ITaskService> service;
    ComPtr<ITaskFolder> folder;
    *hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(service.GetAddressOf()));
    VARIANT none;
    VariantInit(&none);
    if (SUCCEEDED(*hr)) *hr = service->Connect(none, none, none, none);
    if (SUCCEEDED(*hr)) *hr = service->GetFolder(Bstr(L"\\"), folder.GetAddressOf());
    return folder;
}

HRESULT register_task(const std::filesystem::path& exe) {
    HRESULT hr = S_OK;
    const ComPtr<ITaskFolder> folder = task_folder(&hr);
    if (!folder) return FAILED(hr) ? hr : E_FAIL;
    const std::wstring name = task_name(), command = L"<Command>" + escaped(exe.wstring()) + L"</Command>";
    ComPtr<IRegisteredTask> task;
    if (SUCCEEDED(folder->GetTask(Bstr(name), task.GetAddressOf()))) {
        BSTR xml = nullptr;
        const bool same = SUCCEEDED(task->get_Xml(&xml)) && xml && std::wstring(xml).find(command) != std::wstring::npos;
        SysFreeString(xml);
        if (same) return S_FALSE;
        task.Reset();
    }
    const std::wstring sid = user_sid();
    if (sid.empty()) return E_FAIL;
    // Also on battery, without the limit of three days, at normal priority (tasks run below it otherwise, and so would
    // every program Kamil starts).
    const std::wstring xml = L"<?xml version=\"1.0\"?><Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
                             L"<RegistrationInfo><Description>Kamil: general.start_with_windows</Description></RegistrationInfo>"
                             L"<Triggers><LogonTrigger><UserId>" + sid + L"</UserId></LogonTrigger></Triggers>"
                             L"<Principals><Principal id=\"Author\"><UserId>" + sid + L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
                             L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
                             L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><AllowHardTerminate>false</AllowHardTerminate><ExecutionTimeLimit>PT0S</ExecutionTimeLimit>"
                             L"<Priority>4</Priority></Settings>"
                             L"<Actions Context=\"Author\"><Exec>" + command + L"<Arguments>" + kArguments + L"</Arguments></Exec></Actions></Task>";
    VARIANT none;
    VariantInit(&none);
    return folder->RegisterTask(Bstr(name), Bstr(xml), TASK_CREATE_OR_UPDATE, none, none, TASK_LOGON_INTERACTIVE_TOKEN, none, task.GetAddressOf());
}

void delete_task() {
    // Most users never had one: a look at its file spares the service.
    wchar_t dir[MAX_PATH] = {};
    GetSystemDirectoryW(dir, MAX_PATH);
    if (GetFileAttributesW((std::wstring(dir) + L"\\Tasks\\" + task_name()).c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return;
    HRESULT hr = S_OK;
    if (const ComPtr<ITaskFolder> folder = task_folder(&hr)) folder->DeleteTask(Bstr(task_name()), 0);
}

bool set_run_key(bool enabled, const std::filesystem::path& exe) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    LSTATUS st;
    if (enabled) {
        const std::wstring cmd = L"\"" + exe.wstring() + L"\" " + kArguments;
        st = RegSetValueExW(key, L"Kamil", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()), static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        st = RegDeleteValueW(key, L"Kamil");
        if (st == ERROR_FILE_NOT_FOUND) st = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return st == ERROR_SUCCESS;
}

}  // namespace

bool set_autostart(bool enabled, const std::filesystem::path& exe) {
    if (!enabled) {
        delete_task();
        return set_run_key(false, exe);
    }
    const HRESULT hr = register_task(exe);
    if (hr == S_OK) log_line(L"[autostart] task at sign-in: " + exe.wstring());
    if (SUCCEEDED(hr)) return set_run_key(false, exe);  // one of them only
    log_line(L"[autostart] no task (" + win32_error_message(static_cast<DWORD>(hr)) + L"), the Run key instead");
    return set_run_key(true, exe);
}

}  // namespace kamil
