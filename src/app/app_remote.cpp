// Remote connections (settings: remote): TeamViewer, Windows Remote Desktop and the shared folders
// (\\host in Explorer) by IP address or computer name, offline in the LAN. "ip" / "tw" / "rdp" list the
// devices, "ip 50" completes the address from remote.lan. Enter uses the way used last for that host.
// TeamViewer passwords live in the Windows Credential Manager only.

#include <windows.h>
#include <wincred.h>

#include <algorithm>
#include <filesystem>
#include <thread>

#include "app/action_item.h"
#include "app/app.h"
#include "core/fuzzy.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/search.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "platform/process.h"
#include "platform/shell.h"
#include "platform/win.h"

namespace kamil {

namespace {

constexpr wchar_t kRemotePrefix[] = L"remote:";  // target: "remote:<tv|rdp|folder|auto>:<host>"; key: "remote:<host>"
constexpr wchar_t kGlyphLock = 0xE72E;           // MDL2 Lock
constexpr wchar_t kGlyphDelete = 0xE74D;         // MDL2 Delete
constexpr wchar_t kGlyphFiles = 0xE8B7;          // MDL2 Folder
constexpr wchar_t kGlyphFullScreen = 0xE740;     // MDL2 FullScreen

std::wstring find_teamviewer_exe() {
    for (const DWORD view : {DWORD(RRF_SUBKEY_WOW6464KEY), DWORD(RRF_SUBKEY_WOW6432KEY)}) {
        wchar_t dir[MAX_PATH];
        DWORD size = sizeof(dir);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\TeamViewer", L"InstallationDirectory", RRF_RT_REG_SZ | view, nullptr, dir, &size) ==
                ERROR_SUCCESS &&
            dir[0])
            return (std::filesystem::path(dir) / L"TeamViewer.exe").wstring();
    }
    wchar_t pf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH);
    return n && n < MAX_PATH ? (std::filesystem::path(pf) / L"TeamViewer" / L"TeamViewer.exe").wstring() : std::wstring();
}

std::wstring mstsc_exe() {
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    return n && n < MAX_PATH ? (std::filesystem::path(dir) / L"mstsc.exe").wstring() : L"mstsc.exe";
}

std::wstring windows_file(const wchar_t* name) {
    wchar_t dir[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    return n && n < MAX_PATH ? (std::filesystem::path(dir) / name).wstring() : std::wstring(name);
}

const wchar_t* way_name(RemoteVia via) {
    return via == RemoteVia::Rdp      ? loc(L"Remote Desktop", L"Uzak Masaüstü")
           : via == RemoteVia::Folder ? loc(L"Shared folders", L"Paylaşılan klasörler")
                                      : L"TeamViewer";
}

const wchar_t* way_code(RemoteVia via) { return via == RemoteVia::Rdp ? L"rdp" : via == RemoteVia::Folder ? L"folder" : L"tv"; }

// The program's own icon: TeamViewer, Remote Desktop, or a folder.
void set_way_icon(Item& it, RemoteVia via, const std::wstring& teamviewer_exe) {
    if (via == RemoteVia::Rdp) {
        it.icon_source = mstsc_exe();
        it.icon_key = L"icon:mstsc";
    } else if (via == RemoteVia::Folder) {
        it.icon_source = windows_file(L"");  // any local folder: the generic folder icon
        it.icon_key = L"icon:folder";
    } else {
        it.icon_source = teamviewer_exe;
        it.icon_key = L"icon:teamviewer";
    }
}

// The saved TeamViewer password of a host; empty when there is none.
std::wstring read_password(const std::wstring& host) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(teamviewer_credential_name(host).c_str(), CRED_TYPE_GENERIC, 0, &cred)) return {};
    std::wstring pw(reinterpret_cast<const wchar_t*>(cred->CredentialBlob), cred->CredentialBlobSize / sizeof(wchar_t));
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return pw;
}

bool has_password(const std::wstring& host) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(teamviewer_credential_name(host).c_str(), CRED_TYPE_GENERIC, 0, &cred)) return false;
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return true;
}

void post_note(HWND hwnd, Notification::Level level, std::wstring title, std::wstring text) {
    post_owned(hwnd, WM_KAMIL_NOTIFY, new Notification{level, std::move(title), std::move(text)});
}

}  // namespace

void App::load_remote(const Settings& s, bool report) {
    remote_lan_.clear();
    std::vector<std::wstring> problems;
    for (const auto& p : s.get_list(keys::kRemoteLan)) {
        const std::wstring prefix = normalize_lan_prefix(widen(p));
        if (prefix.empty()) problems.push_back(L"remote.lan: '" + widen(p) + L"' is not a network prefix such as '192.168.1.'");
        else if (std::find(remote_lan_.begin(), remote_lan_.end(), prefix) == remote_lan_.end()) remote_lan_.push_back(prefix);
    }
    remote_ = parse_remote_devices(s.get_objects(keys::kRemoteDevices), remote_lan_, &problems);
    for (const auto& p : problems) log_line(L"[remote] " + p);
    if (report && !problems.empty())
        notify(loc(L"Remote device skipped", L"Uzak cihaz atlandı"), problems.front(), Tray::Balloon::Warning);
    if (teamviewer_exe_.empty()) teamviewer_exe_ = find_teamviewer_exe();  // a registry read, no disk
}

RemoteVia App::remote_way(const std::wstring& host) const {
    if (auto it = remote_last_.find(host); it != remote_last_.end()) return it->second;
    if (const RemoteDevice* d = remote_device(host)) return d->via;
    return RemoteVia::TeamViewer;
}

Item App::make_remote_item(const std::wstring& host, const std::wstring& name, std::optional<RemoteVia> forced, bool saved) const {
    const RemoteVia via = forced ? *forced : remote_way(host);
    Item it;
    it.kind = ItemKind::Command;
    it.key = kRemotePrefix + host;
    it.target = std::wstring(kRemotePrefix) + (forced ? way_code(*forced) : L"auto") + L":" + host;
    it.title = name;
    it.subtitle = std::wstring(way_name(via)) + L"   " + (via == RemoteVia::Folder ? remote_share_path(host) : host) +
                  (saved ? L"" : std::wstring(L"   ·  ") + loc(L"not in remote.devices", L"remote.devices'ta yok"));
    it.keywords = L"remote uzak ip teamviewer tw rdp mstsc " + host;
    set_way_icon(it, via, teamviewer_exe_);
    it.prepare();
    return it;
}

void App::add_remote_items(std::vector<Item>& items) const {
    for (const auto& d : remote_) items.push_back(make_remote_item(d.host, d.name, std::nullopt, true));
}

bool App::remote_of(const Item& item, RemoteVia* via, std::wstring* host) const {
    if (item.kind != ItemKind::Command || item.target.rfind(kRemotePrefix, 0) != 0) return false;
    const std::wstring_view rest = std::wstring_view(item.target).substr(std::size(kRemotePrefix) - 1);
    const size_t colon = rest.find(L':');
    if (colon == std::wstring_view::npos) return false;
    const std::wstring h(rest.substr(colon + 1));
    if (via) {
        const std::wstring_view code = rest.substr(0, colon);
        *via = code == L"tv" ? RemoteVia::TeamViewer : code == L"rdp" ? RemoteVia::Rdp : code == L"folder" ? RemoteVia::Folder : remote_way(h);
    }
    if (host) *host = h;
    return true;
}

const RemoteDevice* App::remote_device(const std::wstring& host) const {
    for (const auto& d : remote_)
        if (d.host == host) return &d;
    return nullptr;
}

bool App::remote_query(const std::wstring& query, std::vector<Hit>& hits) {
    // "ip 50": the way used last; "tw 50" / "rdp 50": that way; a whole IP address alone: like "ip".
    std::optional<RemoteVia> forced;
    std::optional<std::wstring> rest = scoped_query(query, L"ip");
    if (!rest) {
        if ((rest = scoped_query(query, L"tw"))) forced = RemoteVia::TeamViewer;
        else if ((rest = scoped_query(query, L"rdp"))) forced = RemoteVia::Rdp;
    }
    if (!rest) {
        const auto whole = expand_remote_address(query, {});
        if (whole.empty()) return false;
        rest = std::wstring(trim(std::wstring_view(query)));
    }
    const std::vector<std::wstring> addresses = expand_remote_address(*rest, remote_lan_);
    if (remote_.empty() && addresses.empty()) return false;  // the prefix means nothing else here

    remote_scoped_.clear();
    remote_scoped_.reserve(remote_.size() + addresses.size());  // hits point into it
    const FuzzyMatcher matcher(*rest);
    std::vector<Hit> found;
    for (const auto& d : remote_) {
        remote_scoped_.push_back(make_remote_item(d.host, d.name, forced, true));
        const Item& it = remote_scoped_.back();
        Hit h{&it, 0, {}};
        if (!matcher.empty()) {
            if (std::find(addresses.begin(), addresses.end(), d.host) != addresses.end()) h.score = 1'000'000;  // "ip 50": that device
            else if (auto score = matcher.match(it.title, it.title_folded, &h.positions)) h.score = *score;
            else if (auto by_host = matcher.match(d.host, fold(d.host))) h.score = *by_host;  // "ip 192.168"
            else continue;
        }
        found.push_back(std::move(h));
    }
    // Addresses that are not saved devices can be opened as well.
    int order = 0;  // in remote.lan order
    for (const auto& a : addresses) {
        if (remote_device(a)) continue;
        remote_scoped_.push_back(make_remote_item(a, a, forced, false));
        found.push_back(Hit{&remote_scoped_.back(), 500'000 - order++, {}});
    }
    const int64_t now = search_options_.now_unix;
    std::stable_sort(found.begin(), found.end(), [&](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        const double ua = usage_.frecency(a.item->key, now), ub = usage_.frecency(b.item->key, now);
        if (ua != ub) return ua > ub;
        return a.item->title_folded < b.item->title_folded;
    });
    hits = std::move(found);
    return true;
}

std::vector<Item> App::remote_actions(const Item& item) const {
    std::vector<Item> list;
    RemoteVia via;
    std::wstring host;
    if (!remote_of(item, &via, &host)) return list;
    const bool saved = remote_device(host) != nullptr;
    const bool pw = saved && has_password(host);
    // The three ways, the one Enter uses first.
    auto way_action = [&](RemoteVia w) {
        Item a;
        if (w == RemoteVia::TeamViewer)
            a = make_action(L"remote-tv", loc(L"TeamViewer", L"TeamViewer"), {}, 0,
                            pw ? fmt(loc(L"{}  ·  password saved", L"{}  ·  şifre kayıtlı"), host)
                               : fmt(loc(L"{}  ·  TeamViewer asks for the password", L"{}  ·  şifreyi TeamViewer sorar"), host));
        else if (w == RemoteVia::Rdp)
            a = make_action(L"remote-rdp", loc(L"Remote Desktop", L"Uzak Masaüstü"), {}, 0,
                            fmt(loc(L"{}  ·  'Remember me' keeps the password", L"{}  ·  şifreyi 'Beni hatırla' saklar"), host));
        else
            a = make_action(L"remote-folder", loc(L"Shared folders", L"Paylaşılan klasörler"), {}, 0,
                            fmt(loc(L"{}  ·  in Explorer", L"{}  ·  Gezgin'de"), remote_share_path(host)));
        set_way_icon(a, w, teamviewer_exe_);
        if (w == via) a.subtitle += loc(L"  ·  Enter", L"  ·  Enter");
        return a;
    };
    list.push_back(way_action(via));
    for (const RemoteVia w : {RemoteVia::TeamViewer, RemoteVia::Rdp, RemoteVia::Folder})
        if (w != via) list.push_back(way_action(w));
    list.push_back(make_action(L"remote-rdp-full", loc(L"Remote Desktop, full screen", L"Uzak Masaüstü, tam ekran"), {}, kGlyphFullScreen, host));
    list.push_back(make_action(L"remote-files", loc(L"TeamViewer file transfer", L"TeamViewer dosya aktarımı"), {}, kGlyphFiles, host));
    list.push_back(make_action(L"remote-copy", loc(L"Copy address", L"Adresi kopyala"), {}, kGlyphCopy, host));
    if (saved) {
        list.push_back(make_action(L"remote-save-pw", pw ? loc(L"Change TeamViewer password…", L"TeamViewer şifresini değiştir…")
                                                         : loc(L"Save TeamViewer password…", L"TeamViewer şifresini kaydet…"),
                                   {}, kGlyphLock, loc(L"Kept in the Windows Credential Manager", L"Windows Kimlik Bilgisi Yöneticisi'nde saklanır")));
        if (pw) list.push_back(make_action(L"remote-delete-pw", loc(L"Delete saved TeamViewer password", L"Kayıtlı TeamViewer şifresini sil"), {}, kGlyphDelete));
    }
    return list;
}

bool App::run_remote_action(const Item& item, const std::wstring& action) {
    if (action.rfind(L"remote-", 0) != 0) return false;
    std::wstring host;
    if (!remote_of(item, nullptr, &host)) return true;
    const RemoteDevice* d = remote_device(host);
    const std::wstring name = d ? d->name : host;
    if (action == L"remote-tv") {
        open_remote(host, RemoteVia::TeamViewer);
    } else if (action == L"remote-rdp") {
        open_remote(host, RemoteVia::Rdp);
    } else if (action == L"remote-folder") {
        open_remote(host, RemoteVia::Folder);
    } else if (action == L"remote-rdp-full") {
        launcher_.hide();
        remember_remote_way(host, RemoteVia::Rdp);
        connect_rdp(host, true);
    } else if (action == L"remote-files") {
        launcher_.hide();
        connect_teamviewer(host, TeamViewerMode::FileTransfer);
    } else if (action == L"remote-copy") {
        copy_to_clipboard(hwnd_, host);
        launcher_.hide();
    } else if (action == L"remote-save-pw") {
        // Hidden first: the launcher is topmost and would cover the dialog. Kamil got the last key
        // press, so the dialog may still take the foreground.
        launcher_.hide();
        ask_teamviewer_password(host, name);
    } else if (action == L"remote-delete-pw") {
        launcher_.hide();
        if (CredDeleteW(teamviewer_credential_name(host).c_str(), CRED_TYPE_GENERIC, 0))
            notify(name, loc(L"The saved TeamViewer password was deleted.", L"Kayıtlı TeamViewer şifresi silindi."), Tray::Balloon::Info);
    }
    return true;
}

void App::connect_remote(const Item& item) {
    RemoteVia via;
    std::wstring host;
    if (remote_of(item, &via, &host)) open_remote(host, via);
}

void App::open_remote(const std::wstring& host, RemoteVia via) {
    launcher_.hide();
    remember_remote_way(host, via);
    if (via == RemoteVia::Rdp) connect_rdp(host, false);
    else if (via == RemoteVia::Folder) open_remote_folder(host);
    else connect_teamviewer(host, TeamViewerMode::Control);
}

void App::remember_remote_way(const std::wstring& host, RemoteVia via) {
    if (auto it = remote_last_.find(host); it != remote_last_.end() && it->second == via) return;
    remote_last_[host] = via;
    write_ui_state();
    // The search rows say what Enter does: refresh this host's row in place (hits keep their pointers).
    for (auto& it : items_)
        if (it.key == kRemotePrefix + host)
            if (const RemoteDevice* d = remote_device(host)) it = make_remote_item(host, d->name, std::nullopt, true);
}

void App::open_remote_folder(const std::wstring& host) {
    const std::wstring exe = windows_file(L"explorer.exe");
    const std::wstring share = remote_share_path(host);
    HWND hwnd = hwnd_;
    log_line(L"[remote] shared folders " + share);
    // Explorer itself waits for the network and asks for a password when the share needs one.
    executor_->post([exe, share, hwnd] {
        std::wstring error;
        auto p = launch_process(exe, quote_arg(share), {}, {}, false, &error);
        if (!p) {
            post_note(hwnd, Notification::Level::Warning, share, error);
            return;
        }
        CloseHandle(p->thread);
        CloseHandle(p->process);
    });
}

void App::connect_teamviewer(const std::wstring& host, TeamViewerMode mode) {
    const std::wstring exe = teamviewer_exe_;
    HWND hwnd = hwnd_;
    log_line(L"[remote] TeamViewer " + host + (mode == TeamViewerMode::FileTransfer ? L" (file transfer)" : L"") + L" with " + exe);
    // The credential read and the process start stay off the UI thread.
    executor_->post([exe, host, mode, hwnd] {
        std::error_code ec;
        if (exe.empty() || !std::filesystem::exists(exe, ec)) {
            post_note(hwnd, Notification::Level::Warning, L"TeamViewer",
                      loc(L"TeamViewer.exe was not found. Is TeamViewer installed?", L"TeamViewer.exe bulunamadı. TeamViewer kurulu mu?"));
            return;
        }
        std::wstring password = read_password(host);
        std::wstring args = teamviewer_args(host, mode, password);
        std::wstring error;
        auto p = launch_process(exe, args, std::filesystem::path(exe).parent_path().wstring(), {}, false, &error);
        SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
        SecureZeroMemory(args.data(), args.size() * sizeof(wchar_t));
        if (!p) {
            post_note(hwnd, Notification::Level::Warning, L"TeamViewer", error);
            return;
        }
        CloseHandle(p->thread);
        CloseHandle(p->process);
    });
}

void App::connect_rdp(const std::wstring& host, bool full_screen) {
    const std::wstring exe = mstsc_exe();
    HWND hwnd = hwnd_;
    log_line(L"[remote] Remote Desktop " + host + (full_screen ? L" (full screen)" : L""));
    executor_->post([exe, host, full_screen, hwnd] {
        std::wstring error;
        auto p = launch_process(exe, rdp_args(host, full_screen), {}, {}, false, &error);
        if (!p) {
            post_note(hwnd, Notification::Level::Warning, loc(L"Remote Desktop", L"Uzak Masaüstü"), error);
            return;
        }
        CloseHandle(p->thread);
        CloseHandle(p->process);
    });
}

void App::ask_teamviewer_password(const std::wstring& host, const std::wstring& name) {
    HWND hwnd = hwnd_;
    // The Windows dialog waits for the user: on its own thread so Kamil keeps running.
    std::thread([host, name, hwnd] {
        const std::wstring message = fmt(loc(L"TeamViewer password for {} ({}). Kamil keeps it in the Windows Credential Manager.",
                                             L"{} ({}) için TeamViewer şifresi. Kamil bunu Windows Kimlik Bilgisi Yöneticisi'nde saklar."),
                                         name, host);
        CREDUI_INFOW ui{};
        ui.cbSize = sizeof(ui);
        ui.pszCaptionText = L"Kamil · TeamViewer";
        ui.pszMessageText = message.c_str();
        // The user name field shows the host; only the password matters.
        std::wstring user = host;
        DWORD in_size = 0;
        CredPackAuthenticationBufferW(0, user.data(), const_cast<wchar_t*>(L""), nullptr, &in_size);
        std::vector<BYTE> in(in_size);
        if (!CredPackAuthenticationBufferW(0, user.data(), const_cast<wchar_t*>(L""), in.data(), &in_size)) in.clear();
        ULONG package = 0;
        void* out = nullptr;
        ULONG out_size = 0;
        BOOL save = FALSE;
        const DWORD r = CredUIPromptForWindowsCredentialsW(&ui, 0, &package, in.empty() ? nullptr : in.data(), static_cast<ULONG>(in.size()), &out,
                                                           &out_size, &save, CREDUIWIN_GENERIC);
        if (r != ERROR_SUCCESS || !out) return;  // cancelled
        wchar_t got_user[CREDUI_MAX_USERNAME_LENGTH + 1], domain[CREDUI_MAX_DOMAIN_TARGET_LENGTH + 1], pw[CREDUI_MAX_PASSWORD_LENGTH + 1];
        DWORD user_len = static_cast<DWORD>(std::size(got_user)), domain_len = static_cast<DWORD>(std::size(domain)),
              pw_len = static_cast<DWORD>(std::size(pw));
        const BOOL ok = CredUnPackAuthenticationBufferW(0, out, out_size, got_user, &user_len, domain, &domain_len, pw, &pw_len);
        SecureZeroMemory(out, out_size);
        CoTaskMemFree(out);
        if (!ok) return;
        const size_t len = wcsnlen(pw, std::size(pw));
        if (len == 0) {
            SecureZeroMemory(pw, sizeof(pw));
            return;
        }
        const std::wstring target = teamviewer_credential_name(host);
        const std::wstring comment = L"Kamil: TeamViewer " + name;
        CREDENTIALW c{};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = const_cast<wchar_t*>(target.c_str());
        c.UserName = const_cast<wchar_t*>(host.c_str());
        c.Comment = const_cast<wchar_t*>(comment.c_str());
        c.CredentialBlob = reinterpret_cast<BYTE*>(pw);
        c.CredentialBlobSize = static_cast<DWORD>(len * sizeof(wchar_t));
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;
        const BOOL written = CredWriteW(&c, 0);
        SecureZeroMemory(pw, sizeof(pw));
        if (written)
            post_note(hwnd, Notification::Level::Info, name,
                      loc(L"Password saved. TeamViewer now connects without asking.", L"Şifre kaydedildi. TeamViewer artık sormadan bağlanır."));
        else
            post_note(hwnd, Notification::Level::Warning, name, loc(L"The password could not be saved.", L"Şifre kaydedilemedi."));
    }).detach();
}

}  // namespace kamil
