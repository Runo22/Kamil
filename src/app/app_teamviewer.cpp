// TeamViewer devices (settings: teamviewer): "tw" lists them, Enter connects, Ctrl+K has file
// transfer, copy ID and the password. Passwords live in the Windows Credential Manager only.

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

constexpr wchar_t kTeamViewerPrefix[] = L"tw:";
constexpr wchar_t kGlyphConnect = 0xE703;  // MDL2 Connect
constexpr wchar_t kGlyphLock = 0xE72E;     // MDL2 Lock
constexpr wchar_t kGlyphDelete = 0xE74D;   // MDL2 Delete
constexpr wchar_t kGlyphFiles = 0xE8B7;    // MDL2 Folder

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

// The saved password of a device; empty when there is none.
std::wstring read_password(const std::wstring& id) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(teamviewer_credential_name(id).c_str(), CRED_TYPE_GENERIC, 0, &cred)) return {};
    std::wstring pw(reinterpret_cast<const wchar_t*>(cred->CredentialBlob), cred->CredentialBlobSize / sizeof(wchar_t));
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return pw;
}

bool has_password(const std::wstring& id) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(teamviewer_credential_name(id).c_str(), CRED_TYPE_GENERIC, 0, &cred)) return false;
    SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    CredFree(cred);
    return true;
}

void post_note(HWND hwnd, Notification::Level level, std::wstring title, std::wstring text) {
    post_owned(hwnd, WM_KAMIL_NOTIFY, new Notification{level, std::move(title), std::move(text)});
}

}  // namespace

void App::load_teamviewer(const Settings& s, bool report) {
    std::vector<std::wstring> problems;
    teamviewer_ = parse_teamviewer(s.get_objects(keys::kTeamViewer), &problems);
    for (const auto& p : problems) log_line(L"[teamviewer] " + p);
    if (report && !problems.empty())
        notify(loc(L"TeamViewer entry skipped", L"TeamViewer girdisi atlandı"), problems.front(), Tray::Balloon::Warning);
    if (teamviewer_exe_.empty()) teamviewer_exe_ = find_teamviewer_exe();  // a registry read, no disk
}

Item App::make_teamviewer_item(const std::wstring& id, const std::wstring& name) const {
    Item it;
    it.kind = ItemKind::Command;
    it.key = kTeamViewerPrefix + id;
    it.target = kTeamViewerPrefix + id;
    it.title = name;
    it.subtitle = L"TeamViewer   " + format_teamviewer_id(id);
    it.keywords = L"teamviewer tw " + id;
    it.icon_source = teamviewer_exe_;
    it.icon_key = L"icon:teamviewer";
    it.glyph = kGlyphConnect;
    it.prepare();
    return it;
}

void App::add_teamviewer_items(std::vector<Item>& items) const {
    for (const auto& d : teamviewer_) items.push_back(make_teamviewer_item(d.id, d.name));
}

std::wstring App::teamviewer_id_of(const Item& item) const {
    if (item.kind != ItemKind::Command || item.target.rfind(kTeamViewerPrefix, 0) != 0) return {};
    return item.target.substr(std::size(kTeamViewerPrefix) - 1);
}

const TeamViewerDevice* App::teamviewer_device(const std::wstring& id) const {
    for (const auto& d : teamviewer_)
        if (d.id == id) return &d;
    return nullptr;
}

bool App::teamviewer_query(const std::wstring& query, std::vector<Hit>& hits) {
    const auto rest = scoped_query(query, L"tw");
    if (!rest) return false;
    const std::wstring typed_id = normalize_teamviewer_id(*rest);
    if (teamviewer_.empty() && typed_id.empty()) return false;  // "tw" means nothing else here
    const FuzzyMatcher matcher(*rest);
    for (const auto& it : items_) {
        if (teamviewer_id_of(it).empty()) continue;
        Hit h{&it, 0, {}};
        if (!matcher.empty()) {
            if (!typed_id.empty() && teamviewer_id_of(it) == typed_id) {
                h.score = 1'000'000;
            } else {
                auto score = matcher.match(it.title, it.title_folded, &h.positions);
                if (!score) continue;
                h.score = *score;
            }
        }
        hits.push_back(std::move(h));
    }
    // Most used first, then by name; with a filter: best match first.
    const int64_t now = search_options_.now_unix;
    std::stable_sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) {
        if (!matcher.empty() && a.score != b.score) return hit_better(a, b);
        const double ua = usage_.frecency(a.item->key, now), ub = usage_.frecency(b.item->key, now);
        if (ua != ub) return ua > ub;
        return a.item->title_folded < b.item->title_folded;
    });
    // "tw 123 456 789": an ID that is not saved can be connected to as well.
    tw_adhoc_item_.reset();
    if (!typed_id.empty() && !teamviewer_device(typed_id)) {
        tw_adhoc_item_ = make_teamviewer_item(typed_id, fmt(loc(L"Connect to {}", L"{} cihazına bağlan"), format_teamviewer_id(typed_id)));
        hits.insert(hits.begin(), Hit{&*tw_adhoc_item_, 0, {}});
    }
    return true;
}

std::vector<Item> App::teamviewer_actions(const Item& item) const {
    std::vector<Item> list;
    const std::wstring id = teamviewer_id_of(item);
    if (id.empty()) return list;
    const bool saved = teamviewer_device(id) != nullptr;
    const bool pw = saved && has_password(id);
    const std::wstring shown = format_teamviewer_id(id);
    Item connect = make_action(L"tw-connect", loc(L"Connect", L"Bağlan"), {}, kGlyphConnect,
                               pw ? fmt(loc(L"{}  ·  password saved", L"{}  ·  şifre kayıtlı"), shown)
                                  : fmt(loc(L"{}  ·  TeamViewer asks for the password", L"{}  ·  şifreyi TeamViewer sorar"), shown));
    connect.key = item.key;  // the TeamViewer icon
    connect.icon_source = item.icon_source;
    connect.icon_key = item.icon_key;
    list.push_back(std::move(connect));
    list.push_back(make_action(L"tw-files", loc(L"File transfer", L"Dosya aktarımı"), {}, kGlyphFiles, shown));
    list.push_back(make_action(L"tw-copy-id", loc(L"Copy ID", L"ID'yi kopyala"), {}, kGlyphCopy, shown));
    if (saved) {
        list.push_back(make_action(L"tw-save-pw", pw ? loc(L"Change password…", L"Şifreyi değiştir…") : loc(L"Save password…", L"Şifreyi kaydet…"), {},
                                   kGlyphLock, loc(L"Kept in the Windows Credential Manager", L"Windows Kimlik Bilgisi Yöneticisi'nde saklanır")));
        if (pw) list.push_back(make_action(L"tw-delete-pw", loc(L"Delete saved password", L"Kayıtlı şifreyi sil"), {}, kGlyphDelete));
    }
    return list;
}

bool App::run_teamviewer_action(const Item& item, const std::wstring& action) {
    if (action.rfind(L"tw-", 0) != 0) return false;
    const std::wstring id = teamviewer_id_of(item);
    if (id.empty()) return true;
    const TeamViewerDevice* d = teamviewer_device(id);
    const std::wstring name = d ? d->name : format_teamviewer_id(id);
    if (action == L"tw-connect" || action == L"tw-files") {
        launcher_.hide();
        connect_teamviewer(id, action == L"tw-files" ? TeamViewerMode::FileTransfer : TeamViewerMode::Control);
    } else if (action == L"tw-copy-id") {
        copy_to_clipboard(hwnd_, id);
        launcher_.hide();
    } else if (action == L"tw-save-pw") {
        // Hidden first: the launcher is topmost and would cover the dialog. Kamil got the last key
        // press, so the dialog may still take the foreground.
        launcher_.hide();
        ask_teamviewer_password(id, name);
    } else if (action == L"tw-delete-pw") {
        launcher_.hide();
        if (CredDeleteW(teamviewer_credential_name(id).c_str(), CRED_TYPE_GENERIC, 0))
            notify(name, loc(L"The saved TeamViewer password was deleted.", L"Kayıtlı TeamViewer şifresi silindi."), Tray::Balloon::Info);
    }
    return true;
}

void App::connect_teamviewer(const std::wstring& id, TeamViewerMode mode) {
    const std::wstring exe = teamviewer_exe_;
    log_line(L"[teamviewer] connect " + id + (mode == TeamViewerMode::FileTransfer ? L" (file transfer)" : L"") + L" with " + exe);
    HWND hwnd = hwnd_;
    // The credential read and the process start stay off the UI thread.
    executor_->post([exe, id, mode, hwnd] {
        std::error_code ec;
        if (exe.empty() || !std::filesystem::exists(exe, ec)) {
            post_note(hwnd, Notification::Level::Warning, L"TeamViewer",
                      loc(L"TeamViewer.exe was not found. Is TeamViewer installed?", L"TeamViewer.exe bulunamadı. TeamViewer kurulu mu?"));
            return;
        }
        std::wstring password = read_password(id);
        std::wstring args = teamviewer_args(id, mode, password);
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

void App::ask_teamviewer_password(const std::wstring& id, const std::wstring& name) {
    HWND hwnd = hwnd_;
    // The Windows dialog waits for the user: on its own thread so Kamil keeps running.
    std::thread([id, name, hwnd] {
        const std::wstring message = fmt(loc(L"TeamViewer password for {} ({}). Kamil keeps it in the Windows Credential Manager.",
                                             L"{} ({}) için TeamViewer şifresi. Kamil bunu Windows Kimlik Bilgisi Yöneticisi'nde saklar."),
                                         name, format_teamviewer_id(id));
        CREDUI_INFOW ui{};
        ui.cbSize = sizeof(ui);
        ui.pszCaptionText = L"Kamil · TeamViewer";
        ui.pszMessageText = message.c_str();
        // The user name field shows the ID; only the password matters.
        std::wstring user = format_teamviewer_id(id);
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
        const std::wstring target = teamviewer_credential_name(id);
        const std::wstring comment = L"Kamil: TeamViewer " + name;
        CREDENTIALW c{};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = const_cast<wchar_t*>(target.c_str());
        c.UserName = const_cast<wchar_t*>(id.c_str());
        c.Comment = const_cast<wchar_t*>(comment.c_str());
        c.CredentialBlob = reinterpret_cast<BYTE*>(pw);
        c.CredentialBlobSize = static_cast<DWORD>(len * sizeof(wchar_t));
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;
        const BOOL written = CredWriteW(&c, 0);
        SecureZeroMemory(pw, sizeof(pw));
        if (written)
            post_note(hwnd, Notification::Level::Info, name,
                      loc(L"Password saved. Enter now connects without asking.", L"Şifre kaydedildi. Enter artık sormadan bağlanır."));
        else
            post_note(hwnd, Notification::Level::Warning, name, loc(L"The password could not be saved.", L"Şifre kaydedilemedi."));
    }).detach();
}

}  // namespace kamil
