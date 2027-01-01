// Remote connections (settings: remote): TeamViewer, Windows Remote Desktop and the shared folders
// (\\host in Explorer) by IP address or computer name, offline in the LAN. "ip" / "tw" / "rdp" list the
// devices, "ip 50" completes the address from remote.lan. Enter uses the way used last for that host.
// TeamViewer passwords live in the Windows Credential Manager only. The rows of "ip" also say whether the
// computer answers (platform/net_probe.h, on threads of their own).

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
#include "core/settings_writer.h"
#include "core/text.h"
#include "platform/process.h"
#include "platform/shell.h"
#include "platform/win.h"

namespace kamil {

namespace {

constexpr wchar_t kRemotePrefix[] = L"remote:";  // target: "remote:<tv|rdp|folder|auto>:<host>"; key: "remote:<host>"
constexpr wchar_t kGlyphFiles = 0xE8B7;          // MDL2 Folder
constexpr wchar_t kGlyphFullScreen = 0xE740;     // MDL2 FullScreen
constexpr UINT kCheckDelayMs = 350;              // after the last key: "ip 5" on the way to "ip 50" is not asked
constexpr ULONGLONG kCheckFreshMs = 20'000;      // asked again when older
constexpr ULONGLONG kCheckShownMs = 60'000;      // not shown when older
constexpr size_t kChecksAtOnce = 16;             // rows of one list that are asked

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

bool way_open(const HostState& s, RemoteVia via) {
    return via == RemoteVia::Rdp ? s.rdp : via == RemoteVia::Folder ? s.folders : s.teamviewer;
}

// Why connecting may not work, for the footer; empty when that way is open.
std::wstring way_problem(const HostState& s, RemoteVia via) {
    if (way_open(s, via)) return {};
    if (!s.up) return loc(L"No answer: switched off, asleep or in another network?", L"Yanıt yok: kapalı, uykuda ya da başka bir ağda olabilir");
    if (via == RemoteVia::Rdp) return loc(L"Remote Desktop does not answer: is it switched on there?", L"Uzak Masaüstü yanıt vermiyor: orada açık mı?");
    if (via == RemoteVia::Folder) return loc(L"File sharing does not answer: is it switched on there?", L"Dosya paylaşımı yanıt vermiyor: orada açık mı?");
    return loc(L"TeamViewer does not answer: running there, LAN connections accepted?",
               L"TeamViewer yanıt vermiyor: çalışıyor mu, gelen LAN bağlantıları açık mı?");
}

// The TeamViewer password saved for a host (empty host: the one for every host without its own);
// empty when there is none.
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

// The hosts that have a password of their own.
std::vector<std::wstring> hosts_with_password() {
    std::vector<std::wstring> out;
    const std::wstring prefix = teamviewer_credential_name(L"x").substr(0, teamviewer_credential_name(L"x").size() - 1);  // "Kamil:TeamViewer:"
    DWORD count = 0;
    PCREDENTIALW* creds = nullptr;
    if (!CredEnumerateW((prefix + L"*").c_str(), 0, &count, &creds)) return out;
    for (DWORD i = 0; i < count; ++i) {
        const std::wstring name = creds[i]->TargetName ? creds[i]->TargetName : L"";
        if (creds[i]->Type == CRED_TYPE_GENERIC && name.size() > prefix.size() && name.compare(0, prefix.size(), prefix) == 0)
            out.push_back(name.substr(prefix.size()));
        SecureZeroMemory(creds[i]->CredentialBlob, creds[i]->CredentialBlobSize);
    }
    CredFree(creds);
    return out;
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
    it.subtitle = way_name(via);
    if (via == RemoteVia::Folder) it.subtitle += L"   " + remote_share_path(host);
    else if (saved) it.subtitle += L"   " + host;  // else the title is the address
    if (!saved) it.subtitle += remote_last_.count(host) ? loc(L"   ·  used before", L"   ·  önceden bağlanıldı") : loc(L"   ·  not saved", L"   ·  kayıtlı değil");
    it.keywords = L"remote uzak ip teamviewer tw rdp mstsc " + host;
    set_way_icon(it, via, teamviewer_exe_);
    it.prepare();
    return it;
}

// Addresses that are known although they are no saved devices: opened before (in that way), or with a
// saved TeamViewer password.
std::vector<std::wstring> App::known_hosts(std::optional<RemoteVia> via, const std::vector<std::wstring>& with_password) const {
    std::vector<std::wstring> out;
    auto add = [&](const std::wstring& host) {
        if (!remote_device(host) && std::find(out.begin(), out.end(), host) == out.end()) out.push_back(host);
    };
    for (const auto& [host, last] : remote_last_)
        if (!via || last == *via) add(host);
    if (!via || *via == RemoteVia::TeamViewer)
        for (const auto& host : with_password) add(host);
    return out;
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

const HostState* App::host_state(const std::wstring& host) const {
    const auto it = host_checks_.find(host);
    if (it == host_checks_.end() || !it->second.state || GetTickCount64() - it->second.at > kCheckShownMs) return nullptr;
    return &*it->second.state;
}

RowTag App::remote_tag(RemoteVia via, const HostState& state) {
    if (way_open(state, via)) return {loc(L"● online", L"● açık"), RowTag::Tone::Green};
    if (state.up) return {loc(L"○ not answering", L"○ yanıt vermiyor"), RowTag::Tone::Orange};
    return {loc(L"○ unreachable", L"○ ulaşılamıyor"), RowTag::Tone::Normal};
}

std::wstring App::remote_footer(const Item& item) const {
    RemoteVia via;
    std::wstring host;
    if (!remote_of(item, &via, &host)) return item.subtitle;
    const HostState* state = host_state(host);
    const std::wstring problem = state ? way_problem(*state, via) : std::wstring();
    return problem.empty() ? item.subtitle : problem;
}

void App::add_remote_preview(const Item& item, Preview& pv) const {
    std::wstring host;
    if (!remote_of(item, nullptr, &host)) return;
    pv.meta.push_back({loc(L"Address", L"Adres"), host});
    const HostState* state = host_state(host);
    if (!state) return;
    for (const RemoteVia w : {RemoteVia::TeamViewer, RemoteVia::Rdp, RemoteVia::Folder}) {
        const bool open = way_open(*state, w);
        pv.meta.push_back({way_name(w), open ? loc(L"online", L"açık") : loc(L"not answering", L"yanıt vermiyor"),
                           open ? RowTag::Tone::Green : RowTag::Tone::Normal});
    }
}

void App::check_hosts_soon() {
    if (!remote_listed_.empty()) SetTimer(hwnd_, kTimerRemoteCheck, kCheckDelayMs, nullptr);
}

void App::check_listed_hosts() {
    KillTimer(hwnd_, kTimerRemoteCheck);
    if (remote_listed_.empty() || !launcher_.visible() || !store_.current()->get_bool(keys::kRemoteShowState)) return;
    SetTimer(hwnd_, kTimerRemoteCheck, static_cast<UINT>(kCheckFreshMs) + 3'500, nullptr);  // again while the list stays open: a computer may be starting
    const ULONGLONG now = GetTickCount64();
    for (const auto& host : remote_listed_) {
        HostCheck& c = host_checks_[host];
        if (c.running || (c.at && now - c.at < kCheckFreshMs)) continue;
        c.running = true;
        const HWND hwnd = hwnd_;
        std::thread([hwnd, host] { post_owned(hwnd, WM_KAMIL_HOST_CHECKED, new HostChecked{host, probe_host(host)}); }).detach();
    }
}

void App::on_host_checked(const HostChecked& checked) {
    host_checks_[checked.host] = HostCheck{checked.state, GetTickCount64(), false};
    if (launcher_.visible()) launcher_.refresh_footer();  // redraws the rows too
}

bool App::remote_query(const std::wstring& query, std::vector<Hit>& hits) {
    if (is_lan_query(query)) return false;  // "ip tara": no computer of that name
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
    const std::vector<std::wstring> with_password = hosts_with_password();
    const std::vector<std::wstring> known = known_hosts(forced, with_password);
    if (remote_.empty() && remote_lan_.empty() && known.empty() && addresses.empty()) {
        // "tw" says how to start when TeamViewer is installed; "ip ..." is an ordinary search then.
        const bool installed = std::any_of(apps_.begin(), apps_.end(), [](const Item& a) { return a.title_folded.rfind(L"teamviewer", 0) == 0; });
        if (forced != RemoteVia::TeamViewer || !rest->empty() || !installed) return false;
    }

    remote_scoped_.clear();
    remote_scoped_.reserve(remote_.size() + known.size() + addresses.size() + 1);  // hits point into it
    const FuzzyMatcher matcher(*rest);
    std::vector<Hit> found;
    const bool shared = has_password({});
    auto add = [&](const std::wstring& host, const std::wstring& name, bool saved) {
        remote_scoped_.push_back(make_remote_item(host, name, forced, saved));
        Item& it = remote_scoped_.back();
        // Every computer may have a password of its own: which ones are still missing here?
        if ((forced ? *forced : remote_way(host)) == RemoteVia::TeamViewer)
            it.subtitle += std::find(with_password.begin(), with_password.end(), host) != with_password.end() ? loc(L"   ·  password saved", L"   ·  şifre kayıtlı")
                           : shared                                                                         ? loc(L"   ·  shared password", L"   ·  ortak şifre")
                                                                                                            : loc(L"   ·  no password yet", L"   ·  şifre yok");
        Hit h{&it, 0, {}};
        if (!matcher.empty()) {
            if (std::find(addresses.begin(), addresses.end(), host) != addresses.end()) h.score = 1'000'000;  // "ip 50": that device
            else if (auto score = matcher.match(it.title, it.title_folded, &h.positions)) h.score = *score;
            else if (auto by_host = matcher.match(host, fold(host))) h.score = *by_host;  // "ip 192.168"
            else return;
        }
        found.push_back(std::move(h));
    };
    // "tw" alone lists the TeamViewer connections: a device that is opened in another way needs its name
    // ("tw nas"), or there is no other.
    auto of_this_way = [&](const RemoteDevice& d) { return !forced || d.via == *forced || remote_way(d.host) == *forced; };
    const bool only_these = matcher.empty() && (!known.empty() || std::any_of(remote_.begin(), remote_.end(), of_this_way));
    for (const auto& d : remote_)
        if (!only_these || of_this_way(d)) add(d.host, d.name, true);
    for (const auto& host : known) add(host, host, false);
    // Any other address can be opened as well, and a computer name no device goes by.
    int order = 0;  // in remote.lan order
    for (const auto& a : addresses) {
        if (remote_device(a) || std::find(known.begin(), known.end(), a) != known.end()) continue;
        remote_scoped_.push_back(make_remote_item(a, a, forced, false));
        found.push_back(Hit{&remote_scoped_.back(), 500'000 - order++, {}});
    }
    // Not "ip eth": that is this computer's own adapter.
    const bool own = std::any_of(adapters_.begin(), adapters_.end(), [&](const NetAdapter& a) { return !forced && fold(a.name).rfind(fold(*rest), 0) == 0; });
    if (found.empty() && is_computer_name(*rest) && !own) {
        const std::wstring name = fold(*rest);  // Windows ignores the case of computer names
        remote_scoped_.push_back(make_remote_item(name, name, forced, false));
        found.push_back(Hit{&remote_scoped_.back(), 0, {}});
    }
    if (found.empty() && rest->empty()) {
        Item it;
        it.kind = ItemKind::Command;
        it.key = L"hint:remote";
        it.target = L"remote-devices";
        it.title = loc(L"No connection saved yet", L"Henüz kayıtlı bağlantı yok");
        it.subtitle = loc(L"type an address: tw 192.168.1.50  ·  Enter: remote.devices in settings.yaml", L"adres yaz: tw 192.168.1.50  ·  Enter: settings.yaml'da remote.devices");
        set_way_icon(it, forced.value_or(RemoteVia::TeamViewer), teamviewer_exe_);
        it.prepare();
        remote_scoped_.push_back(std::move(it));
        found.push_back(Hit{&remote_scoped_.back(), 0, {}});
    }
    const int64_t now = search_options_.now_unix;
    std::stable_sort(found.begin(), found.end(), [&](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        const double ua = usage_.frecency(a.item->key, now), ub = usage_.frecency(b.item->key, now);
        if (ua != ub) return ua > ub;
        return a.item->title_folded < b.item->title_folded;
    });
    // Asked whether they answer: saved devices and typed addresses. A name still being typed is not looked up.
    for (const Hit& h : found) {
        if (remote_listed_.size() == kChecksAtOnce) break;
        std::wstring host;
        if (remote_of(*h.item, nullptr, &host) && (remote_device(host) || !is_computer_name(host))) remote_listed_.push_back(std::move(host));
    }
    check_hosts_soon();
    hits = std::move(found);
    if (const auto text = scoped_query(query, L"ip")) add_own_adapters(*text, hits);
    return true;
}

std::vector<Item> App::remote_actions(const Item& item) const {
    std::vector<Item> list;
    RemoteVia via;
    std::wstring host;
    if (!remote_of(item, &via, &host)) return list;
    const bool own = has_password(host), shared = has_password({});
    const HostState* state = host_state(host);
    // The three ways, the one Enter uses first. The panel is narrow: the state in place of the address.
    auto way_action = [&](RemoteVia w) {
        const std::wstring where = !state || !state->up ? (w == RemoteVia::Folder ? remote_share_path(host) : host)
                                   : way_open(*state, w) ? std::wstring(loc(L"online", L"açık"))
                                                         : std::wstring(loc(L"not answering", L"yanıt vermiyor"));
        Item a;
        if (w == RemoteVia::TeamViewer)
            a = make_action(L"remote-tv", L"TeamViewer", {}, 0,
                            fmt(own      ? loc(L"{}  ·  password saved", L"{}  ·  şifre kayıtlı")
                                : shared ? loc(L"{}  ·  shared password saved", L"{}  ·  ortak şifre kayıtlı")
                                         : loc(L"{}  ·  asks for the password", L"{}  ·  şifre sorar"),
                                where));
        else if (w == RemoteVia::Rdp)
            a = make_action(L"remote-rdp", loc(L"Remote Desktop", L"Uzak Masaüstü"), {}, 0,
                            fmt(loc(L"{}  ·  'Remember me' keeps the password", L"{}  ·  şifreyi 'Beni hatırla' saklar"), where));
        else
            a = make_action(L"remote-folder", loc(L"Shared folders", L"Paylaşılan klasörler"), {}, 0, fmt(loc(L"{}  ·  in Explorer", L"{}  ·  Gezgin'de"), where));
        set_way_icon(a, w, teamviewer_exe_);
        if (w == via) a.subtitle += L"  ·  Enter";
        return a;
    };
    const Item save = own ? make_action(L"remote-save-pw", loc(L"Change TeamViewer password…", L"TeamViewer şifresini değiştir…"), {}, kGlyphLock)
                          : make_action(L"remote-save-pw", loc(L"Save TeamViewer password…", L"TeamViewer şifresini kaydet…"), {}, kGlyphLock,
                                        shared ? loc(L"only this address", L"yalnız bu adres") : loc(L"so it stops asking", L"artık sormasın"));
    list.push_back(way_action(via));
    for (const RemoteVia w : {RemoteVia::TeamViewer, RemoteVia::Rdp, RemoteVia::Folder})
        if (w != via) list.push_back(way_action(w));
    if (!own && !shared) list.push_back(save);  // near the top while TeamViewer still asks
    list.push_back(make_action(L"remote-rdp-full", loc(L"Remote Desktop, full screen", L"Uzak Masaüstü, tam ekran"), {}, kGlyphFullScreen, host));
    list.push_back(make_action(L"remote-files", loc(L"TeamViewer file transfer", L"TeamViewer dosya aktarımı"), {}, kGlyphFiles, host));
    list.push_back(make_action(L"remote-copy", loc(L"Copy address", L"Adresi kopyala"), {}, kGlyphCopy, host));
    if (!remote_device(host)) {
        list.push_back(make_action(L"remote-name", loc(L"Save with a name…", L"Ad verip kaydet…"), {}, kGlyphEdit, L"remote.devices"));
        if (remote_last_.count(host)) list.push_back(make_action(L"remote-forget", loc(L"Remove from the list", L"Listeden kaldır"), {}, kGlyphDelete, host));
    }
    if (own || shared) list.push_back(save);
    // The shared password: for every address that has none of its own.
    list.push_back(make_action(L"remote-save-pw-all", shared ? loc(L"Change the shared TeamViewer password…", L"Ortak TeamViewer şifresini değiştir…")
                                                             : loc(L"One TeamViewer password for all addresses…", L"Tüm adreslere tek TeamViewer şifresi…"),
                               {}, kGlyphLock));
    if (own) list.push_back(make_action(L"remote-delete-pw", loc(L"Delete saved TeamViewer password", L"Kayıtlı TeamViewer şifresini sil"), {}, kGlyphDelete));
    if (shared) list.push_back(make_action(L"remote-delete-pw-all", loc(L"Delete the shared TeamViewer password", L"Ortak TeamViewer şifresini sil"), {}, kGlyphDelete));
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
    } else if (action == L"remote-name") {
        launcher_.prompt(item, loc(L"Name, e.g. Office", L"Ad, ör. Ofis"), {},
                         fmt(loc(L"Name for {}; Enter saves it in remote.devices (settings.yaml)", L"{} için ad; Enter remote.devices'a kaydeder (settings.yaml)"), host),
                         [this, host](const std::wstring& text) { save_remote_device(host, std::wstring(trim(std::wstring_view(text)))); });
    } else if (action == L"remote-forget") {
        remote_last_.erase(host);
        write_ui_state();
        usage_.forget(item.key);
        schedule_usage_save();
        launcher_.back_to_results();
    } else if (action == L"remote-save-pw") {
        // Hidden first: the launcher is topmost and would cover the dialog. Kamil got the last key
        // press, so the dialog may still take the foreground.
        launcher_.hide();
        ask_teamviewer_password(host, name);
    } else if (action == L"remote-save-pw-all") {
        launcher_.hide();
        ask_teamviewer_password({}, L"TeamViewer");
    } else if (action == L"remote-delete-pw" || action == L"remote-delete-pw-all") {
        launcher_.hide();
        const bool all = action == L"remote-delete-pw-all";
        if (CredDeleteW(teamviewer_credential_name(all ? std::wstring() : host).c_str(), CRED_TYPE_GENERIC, 0))
            notify(all ? std::wstring(L"TeamViewer") : name, loc(L"The saved TeamViewer password was deleted.", L"Kayıtlı TeamViewer şifresi silindi."),
                   Tray::Balloon::Info);
    }
    return true;
}

// Adds an address that was typed or used before to remote.devices, in place: the rest of settings.yaml stays.
void App::save_remote_device(const std::wstring& host, const std::wstring& name) {
    if (name.empty()) return;  // the prompt stays open
    std::vector<std::pair<std::string, Value>> fields{{"name", narrow(name)}, {"host", narrow(host)}};
    if (const RemoteVia via = remote_way(host); via != RemoteVia::TeamViewer) fields.push_back({"with", via == RemoteVia::Rdp ? "rdp" : "folder"});
    const auto patched = add_yaml_object(settings_text_, keys::kRemoteDevices, fields);
    if (!patched) {  // "devices: [{…}]"
        notify(name, loc(L"remote.devices is written on one line: add the device there by hand.", L"remote.devices tek satırda yazılmış: cihazı oraya elle ekle."),
               Tray::Balloon::Warning);
        open_setting_in_file(keys::kRemoteDevices);
        return;
    }
    if (!commit_settings_text(keys::kRemoteDevices, *patched, std::string(keys::kRemoteDevices) + " + " + narrow(name))) {
        const auto error = setting_errors_.find(keys::kRemoteDevices);
        notify(name, error == setting_errors_.end() ? std::wstring() : error->second, Tray::Balloon::Warning);
    }
    launcher_.back_to_results();  // now with its name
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
    const bool base64 = store_.current()->get_bool(keys::kRemoteTeamViewerBase64);
    HWND hwnd = hwnd_;
    // The credential read and the process start stay off the UI thread.
    executor_->post([exe, host, mode, base64, hwnd] {
        std::error_code ec;
        if (exe.empty() || !std::filesystem::exists(exe, ec)) {
            post_note(hwnd, Notification::Level::Warning, L"TeamViewer",
                      loc(L"TeamViewer.exe was not found. Is TeamViewer installed?", L"TeamViewer.exe bulunamadı. TeamViewer kurulu mu?"));
            return;
        }
        std::wstring password = read_password(host);
        const bool own = !password.empty();
        if (!own) password = read_password({});
        const bool known = !password.empty();
        // Says which password was used, never the password.
        log_line(L"[remote] TeamViewer " + host + (mode == TeamViewerMode::FileTransfer ? L" (file transfer)" : L"") +
                 (own ? L", its saved password" : known ? L", the password for all addresses" : L", no saved password") +
                 (known && base64 ? L" (Base64)" : L"") + L", with " + exe);
        std::wstring args = teamviewer_args(host, mode, password, base64);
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
        if (!known) post_owned(hwnd, WM_KAMIL_ASK_PASSWORD, new std::wstring(host));
    });
}

// TeamViewer is asking for a password Kamil does not have: offers to keep it, once for each host
// while Kamil runs.
void App::offer_teamviewer_password(const std::wstring& host) {
    if (!password_offered_.insert(host).second) return;
    const RemoteDevice* d = remote_device(host);
    const std::wstring name = d ? d->name : host;
    ToastSpec spec;
    spec.title = name;
    spec.text = loc(L"TeamViewer asks for the password every time. If Kamil keeps the other computer's personal password, it connects without asking.",
                    L"TeamViewer şifreyi her seferinde sorar. Karşı bilgisayarın kişisel şifresini Kamil'e kaydedersen sormadan bağlanır.");
    if (!kamil_notifications()) spec.text += loc(L" (Ctrl+K → Save TeamViewer password…)", L" (Ctrl+K → TeamViewer şifresini kaydet…)");
    spec.seconds = 20;  // TeamViewer's own window comes first
    spec.buttons.push_back({loc(L"Save password…", L"Şifreyi kaydet…"), [this, host, name] { ask_teamviewer_password(host, name); }});
    notify(std::move(spec));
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

// `host` empty: the password for every address that has none of its own.
void App::ask_teamviewer_password(const std::wstring& host, const std::wstring& name) {
    HWND hwnd = hwnd_;
    // The Windows dialog waits for the user: on its own thread so Kamil keeps running.
    std::thread([host, name, hwnd] {
        const std::wstring message =
            (host.empty()   ? std::wstring(loc(L"TeamViewer password for every address without one of its own.",
                                               L"Kendi şifresi kayıtlı olmayan bütün adresler için TeamViewer şifresi."))
             : name == host ? fmt(loc(L"TeamViewer password of {}.", L"{} için TeamViewer şifresi."), host)
                            : fmt(loc(L"TeamViewer password of {} ({}).", L"{} ({}) için TeamViewer şifresi."), name, host)) +
            loc(L" Use the personal password, set on that computer in TeamViewer → Options → Security: the random one shown in its window changes "
                L"every time. Kept in the Windows Credential Manager.",
                L" O bilgisayarda TeamViewer → Seçenekler → Güvenlik'te belirlenen kişisel şifreyi yaz: penceresinde görünen rastgele şifre her "
                L"seferinde değişir. Windows Kimlik Bilgisi Yöneticisi'nde saklanır.");
        CREDUI_INFOW ui{};
        ui.cbSize = sizeof(ui);
        ui.pszCaptionText = L"Kamil · TeamViewer";
        ui.pszMessageText = message.c_str();
        // The user name field shows the host; only the password matters.
        std::wstring user = host.empty() ? std::wstring(L"TeamViewer") : host;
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
        const std::wstring comment = host.empty() ? std::wstring(L"Kamil: TeamViewer") : L"Kamil: TeamViewer " + name;
        CREDENTIALW c{};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = const_cast<wchar_t*>(target.c_str());
        c.UserName = user.data();
        c.Comment = const_cast<wchar_t*>(comment.c_str());
        c.CredentialBlob = reinterpret_cast<BYTE*>(pw);
        c.CredentialBlobSize = static_cast<DWORD>(len * sizeof(wchar_t));
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;
        const BOOL written = CredWriteW(&c, 0);
        SecureZeroMemory(pw, sizeof(pw));
        if (written)
            post_note(hwnd, Notification::Level::Info, name,
                      loc(L"Password saved. If TeamViewer still asks, it is not that computer's personal password.",
                          L"Şifre kaydedildi. TeamViewer yine sorarsa bu, o bilgisayarın kişisel şifresi değildir."));
        else
            post_note(hwnd, Notification::Level::Warning, name, loc(L"The password could not be saved.", L"Şifre kaydedilemedi."));
    }).detach();
}

}  // namespace kamil
