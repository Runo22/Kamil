// This computer: "ip" (its network adapters and their addresses), "path", "pc", "com", "aygıt" and the pages of Windows'
// settings. Everything Windows is asked for is read on a thread of its own; the rows show what is known.

#include <algorithm>
#include <set>
#include <thread>

#include "app/action_item.h"
#include "app/app.h"
#include "core/fuzzy.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"
#include "platform/process.h"

namespace kamil {

namespace {

constexpr wchar_t kNet[] = L"net:";             // + the adapter's {GUID}: key and target of its row
constexpr wchar_t kNetSet[] = L"net-set:";      // action: + ip_setup_text
constexpr wchar_t kPage[] = L"win:";            // + WindowsPage::id
constexpr wchar_t kPathRow[] = L"path-folder:";
constexpr wchar_t kPcRow[] = L"pc:";
constexpr wchar_t kPortRow[] = L"com:";         // + "COM7"
constexpr wchar_t kDeviceRow[] = L"device:";    // + the device in Windows
constexpr wchar_t kLanCommand[] = L"kamil:lan";  // "ip tara" (app_lan.cpp)
constexpr size_t kIpsKept = 5;                  // set-ups used before, for each adapter

struct WindowsPage {
    const wchar_t *id, *title_en, *title_tr, *keywords, *file, *args;
};

// Those that are of use on a computer for work and hard to find, or many clicks away.
constexpr WindowsPage kPages[] = {
    {L"env", L"Environment variables (PATH)", L"Ortam değişkenleri (PATH)", L"path env environment variables ortam degiskenleri sistem yol", L"rundll32.exe", L"sysdm.cpl,EditEnvironmentVariables"},
    {L"network", L"Network connections", L"Ağ bağlantıları", L"ncpa ip ethernet network lan adapter bağdaştırıcı ayar settings", L"control.exe", L"ncpa.cpl"},
    {L"ethernet", L"Ethernet settings", L"Ethernet ayarları", L"ip ag network lan ethernet ayar settings", L"ms-settings:network-ethernet", L""},
    {L"hosts", L"hosts file", L"hosts dosyası", L"hosts dns ip ad name etc", L"notepad.exe", L"%WINDIR%\\System32\\drivers\\etc\\hosts"},
    {L"firewall", L"Windows Firewall", L"Güvenlik duvarı", L"firewall port izin allow guvenlik ayar settings", L"control.exe", L"firewall.cpl"},
    {L"display", L"Display settings", L"Ekran ayarları", L"display screen resolution scale monitor cozunurluk olcek ekran", L"ms-settings:display", L""},
    {L"sound", L"Sound settings", L"Ses ayarları", L"sound audio speaker microphone ses hoparlor mikrofon", L"ms-settings:sound", L""},
    {L"power", L"Power options", L"Güç seçenekleri", L"power sleep plan guc uyku ayar settings", L"control.exe", L"powercfg.cpl"},
    {L"apps", L"Uninstall a program", L"Program kaldır", L"uninstall remove programs features appwiz program ekle kaldir sil", L"control.exe", L"appwiz.cpl"},
    {L"features", L"Windows features", L"Windows özellikleri", L"optional features turn on off ozellik ac kapat hyper-v wsl telnet", L"OptionalFeatures.exe", L""},
    {L"startup", L"Startup apps", L"Başlangıç uygulamaları", L"startup autostart acilis baslangic", L"ms-settings:startupapps", L""},
    {L"clock", L"Date and time", L"Tarih ve saat", L"clock date time zone saat tarih ayar settings", L"control.exe", L"timedate.cpl"},
    {L"keyboard", L"Language and keyboard", L"Dil ve klavye", L"language region keyboard layout dil bolge klavye", L"ms-settings:regionlanguage", L""},
    {L"mouse", L"Mouse settings", L"Fare ayarları", L"mouse pointer speed fare imlec hiz", L"control.exe", L"main.cpl"},
    {L"printers", L"Printers", L"Yazıcılar", L"printer scanner yazici tarayici", L"ms-settings:printers", L""},
    {L"disks", L"Disk management", L"Disk yönetimi", L"diskmgmt partition volume drive letter bolum surucu harfi", L"diskmgmt.msc", L""},
    {L"devices", L"Device Manager", L"Aygıt yöneticisi", L"devmgmt driver aygit surucu yonetici", L"devmgmt.msc", L""},
    {L"rdp", L"Remote Desktop settings", L"Uzak Masaüstü ayarı", L"rdp remote desktop uzak masaustu ayar settings", L"ms-settings:remotedesktop", L""},
    {L"about", L"About this computer", L"Bu bilgisayar hakkında", L"about system info rename sistem bilgi ad degistir", L"ms-settings:about", L""},
};

const WindowsPage* page_of(const Item& item) {
    if (item.target.rfind(kPage, 0) == 0)
        for (const auto& p : kPages)
            if (item.target.compare(std::size(kPage) - 1, std::wstring::npos, p.id) == 0) return &p;
    return nullptr;
}

bool starts(const std::wstring& s, const wchar_t* with) { return s.rfind(with, 0) == 0; }

// The address other computers know it by; 0: it has none.
uint32_t address_of(const NetAdapter& a) {
    for (const auto& x : a.now.addresses)
        if (!is_link_local(x.ip)) return x.ip;
    return 0;
}

std::wstring speed_text(uint64_t bits) {
    if (!bits) return {};
    if (bits >= 1'000'000'000) return std::to_wstring(bits / 1'000'000'000) + (bits % 1'000'000'000 >= 100'000'000 ? L"," + std::to_wstring(bits % 1'000'000'000 / 100'000'000) : L"") + L" Gb/s";
    return std::to_wstring(bits / 1'000'000) + L" Mb/s";
}

// "sabit  ·  /24  ·  ağ geçidi 192.168.1.1"
std::wstring describe(const IpSetup& s, const IpSetup& in_use) {
    std::wstring t = s.automatic ? loc(L"automatic (DHCP)", L"otomatik (DHCP)") : loc(L"set by hand", L"sabit");
    if (!in_use.addresses.empty()) t += L"  ·  /" + std::to_wstring(in_use.addresses.front().prefix);
    if (in_use.gateway) t += L"  ·  " + fmt(loc(L"gateway {}", L"ağ geçidi {}"), ipv4_text(in_use.gateway));
    if (in_use.addresses.size() > 1) t += L"  ·  " + fmt(loc(L"{} addresses", L"{} adres"), std::to_wstring(in_use.addresses.size()));
    return t;
}

std::wstring dns_text(const std::vector<uint32_t>& dns) {
    std::wstring s;
    for (const uint32_t ip : dns) s += (s.empty() ? L"" : L", ") + ipv4_text(ip);
    return s;
}

std::wstring joined(const std::vector<std::wstring>& parts, const wchar_t* with) {
    std::wstring s;
    for (const auto& p : parts)
        if (!p.empty()) s += (s.empty() ? L"" : with) + p;
    return s;
}

// "Silicon Labs CP210x (COM7)" -> without the "(COM7)" that is the title already
std::wstring without_port(std::wstring name, const std::wstring& port) {
    if (const size_t at = name.find(L"(" + port + L")"); at != std::wstring::npos) name.erase(at, port.size() + 2);
    return std::wstring(trim(std::wstring_view(name)));
}

}  // namespace

void App::in_background(std::function<std::function<void()>()> work) {
    std::thread([target = hwnd_, work = std::move(work)] {
        if (auto then = work()) post_owned(target, WM_KAMIL_CALL, new std::function<void()>(std::move(then)));
    }).detach();
}

// After something that was asked in the background has come: the list again, if it is about one of these words. The
// selection stays.
void App::query_again_for(std::initializer_list<const wchar_t*> words) {
    if (!launcher_.visible() || launcher_.in_action_panel()) return;
    if (std::none_of(words.begin(), words.end(), [&](const wchar_t* w) { return scoped_query(launcher_.query(), w).has_value(); })) return;
    const std::wstring keep = launcher_.moved_key();
    run_query(launcher_.query());
    launcher_.select_key(keep);
}

// The rows of a word such as "path", then what a search for the text finds. What was picked for this very text before stays
// on top, and so does what was given it as its keyword.
void App::lead_with(std::vector<Hit> rows, const std::wstring& query, std::vector<Hit>& hits) {
    std::vector<Hit> found = search(items_, query, usage_, search_options_);
    TypeCounts counts{};  // counted from the list
    add_file_hits(query, TypeFilter::All, false, found, counts);
    const std::wstring typed = fold(trim(std::wstring_view(query)));
    std::vector<Hit> top, rest;
    for (Hit& h : found) {
        const std::wstring& key = h.item->key;
        if (key == L"kamil:kill" || key == L"kamil:pc" || key == L"kamil:devices") continue;  // that is what is shown
        if (h.scattered || std::any_of(rows.begin(), rows.end(), [&](const Hit& r) { return r.item->key == key; })) continue;
        (h.score >= 100'000 || usage_.affinity(typed, key, search_options_.now_unix) > 0 ? top : rest).push_back(std::move(h));
    }
    system_top_ = top.size();
    hits = std::move(top);
    for (auto* list : {&rows, &rest})
        for (Hit& h : *list) hits.push_back(std::move(h));
}

// ---------------------------------------------------------------------------------------------
// The network adapters

void App::look_at_network() {
    if (network_running_) return;
    network_running_ = true;
    in_background([this] {
        return [this, list = list_net_adapters()] { on_network(list); };
    });
}

void App::on_network(const std::vector<NetAdapter>& adapters) {
    network_running_ = false;
    network_at_ = GetTickCount64();
    if (adapters == adapters_) return;
    adapters_ = adapters;
    bool kept = false;
    for (const NetAdapter& a : adapters_)
        if (!a.set.automatic && a.hardware) kept |= remember_ip(a.id, a.set);  // the way back from "Automatic"
    if (kept) write_ui_state();
    rebuild_items();
}

// Newest first. False: it was the newest already.
bool App::remember_ip(const std::wstring& adapter, const IpSetup& setup) {
    std::vector<IpSetup>& used = ip_used_[adapter];
    if (setup.automatic || (!used.empty() && used.front() == setup)) return false;
    // The same address with another gateway is what it is now.
    std::erase_if(used, [&](const IpSetup& s) { return s.addresses == setup.addresses; });
    used.insert(used.begin(), setup);
    if (used.size() > kIpsKept) used.resize(kIpsKept);
    return true;
}

const NetAdapter* App::adapter_of(const std::wstring& target) const {
    if (starts(target, kNet))
        for (const NetAdapter& a : adapters_)
            if (target.compare(std::size(kNet) - 1, std::wstring::npos, a.id) == 0) return &a;
    return nullptr;
}

void App::add_system_items(std::vector<Item>& items) const {
    for (const NetAdapter& a : adapters_) {
        if (!a.hardware && !a.connected) continue;
        const uint32_t ip = address_of(a);
        Item it;
        it.kind = ItemKind::Command;
        it.key = it.target = kNet + a.id;
        it.glyph = kGlyphNetwork;
        it.title = ip ? a.name + L": " + ipv4_text(ip) : a.name;
        it.completion = a.name;
        if (a.duplicate) it.subtitle = loc(L"another computer has this address", L"bu adres ağda başka bir cihazda var");
        else if (a.connected && !ip) it.subtitle = loc(L"the network gives no address: set one by hand", L"ağ adres vermiyor: sabit IP yaz");
        else it.subtitle = describe(a.set, ip ? a.now : IpSetup{});
        it.keywords = L"ip ethernet ag ağ network lan adapter bagdastirici ipconfig adres address ayar settings dhcp statik static sabit mac " + a.device;
        it.prepare();
        items.push_back(std::move(it));
    }
    add_lan_items(items);
    for (const WindowsPage& p : kPages) {
        Item it;
        it.kind = ItemKind::Command;
        it.key = it.target = std::wstring(kPage) + p.id;
        it.glyph = std::wstring_view(p.id) == L"env" ? kGlyphVariables : kGlyphPreset;
        it.title = loc(p.title_en, p.title_tr);
        it.keywords = std::wstring(loc(p.title_tr, p.title_en)) + L" " + p.keywords;
        it.bonus = -6;  // behind an equally good match among what is the user's own
        it.strict = true;
        it.prepare();
        items.push_back(std::move(it));
    }
}

namespace {

constexpr std::wstring_view kNetWords[] = {L"ip", L"ethernet", L"eth", L"ag", L"network", L"lan", L"ipconfig", L"ip adresi", L"ip ayari", L"ip address"};
bool is_net_word(const std::wstring& typed) { return std::find(std::begin(kNetWords), std::end(kNetWords), typed) != std::end(kNetWords); }

}  // namespace

// This computer's rows and pages have words that are not shown ("hoparlör" for the sound settings). Found by such a word
// they come behind everything else, and nothing that is done when a search finds little is left out because of them.
std::vector<Hit> App::take_weak_hits(const std::wstring& query, std::vector<Hit>& hits) const {
    const std::wstring typed = fold(trim(std::wstring_view(query)));
    std::vector<Hit> weak;
    if (is_net_word(typed)) return weak;
    std::erase_if(hits, [&](Hit& h) {
        const std::wstring& key = h.item->key;
        const bool own = starts(key, kNet) || starts(key, kPage) || key == L"kamil:kill" || key == L"kamil:pc" || key == L"kamil:devices";
        if (!own || !(h.positions.empty() || h.scattered) || h.score >= 100'000 || usage_.affinity(typed, key, search_options_.now_unix) > 0) return false;
        weak.push_back(std::move(h));
        return true;
    });
    return weak;
}

// The adapters in their own order, the one in use first; and for "ip" or "ethernet" on top, whatever else has these letters.
void App::order_system_hits(const std::wstring& query, std::vector<Hit>& hits) {
    auto in_their_order = [&] {
        std::vector<size_t> places;
        std::vector<Hit> nets;
        for (size_t i = 0; i < hits.size(); ++i)
            if (starts(hits[i].item->key, kNet)) {
                places.push_back(i);
                nets.push_back(std::move(hits[i]));
            }
        std::sort(nets.begin(), nets.end(), [](const Hit& a, const Hit& b) { return a.item < b.item; });  // as in items_
        for (size_t i = 0; i < places.size(); ++i) hits[places[i]] = std::move(nets[i]);
    };
    in_their_order();
    const std::wstring typed = fold(trim(std::wstring_view(query)));
    if (!is_net_word(typed)) return;
    if (GetTickCount64() - network_at_ > 3000) look_at_network();
    // Among hundreds of programs with an "i" and a "p" they may not have made it into the list.
    for (const Item& it : items_)
        if ((starts(it.key, kNet) || it.key == kLanCommand || it.key == L"win:network" || it.key == L"win:ethernet") && std::none_of(hits.begin(), hits.end(), [&](const Hit& h) { return h.item == &it; }))
            hits.push_back(Hit{&it, 0, {}});
    auto place = [&](const Hit& h) {
        const std::wstring& key = h.item->key;
        if (starts(key, kNet)) return 1;  // not by what was picked: the one with the cable
        if (key == kLanCommand) return 2;
        return h.score >= 100'000 || usage_.affinity(typed, key, search_options_.now_unix) > 0 ? 0 : key == L"win:network" || key == L"win:ethernet" ? 3 : 4;
    };
    in_their_order();
    std::stable_sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) { return place(a) < place(b); });
}

// "ip" lists the remote computers; this one's own addresses come after them.
void App::add_own_adapters(const std::wstring& text, std::vector<Hit>& hits) {
    if (GetTickCount64() - network_at_ > 3000) look_at_network();
    const FuzzyMatcher matcher(text);
    const size_t before = hits.size();
    for (const Item& it : items_) {
        if (!starts(it.key, kNet)) continue;
        Hit h{&it, 0, {}};
        if (std::any_of(matcher.words().begin(), matcher.words().end(), [&](const std::wstring& w) { return it.title_folded.find(w) == std::wstring::npos; })) continue;
        if (!matcher.empty()) matcher.match(it.title, it.title_folded, &h.positions);
        hits.push_back(std::move(h));
    }
    if (matcher.empty())
        for (const Item& it : items_)
            if (it.key == kLanCommand) hits.push_back(Hit{&it, 0, {}});
    if (hits.size() > before) system_sections_.push_back({before, loc(L"This computer", L"Bu bilgisayar"), {}});
}

bool App::own_list(const Item& item) {
    if (!adapter_of(item.target)) return false;
    show_network(item);
    return true;
}

void App::show_network(const Item& row) {
    const NetAdapter* a = adapter_of(row.target);
    if (!a) return;
    const Item item = row;
    const uint32_t ip = address_of(*a);
    std::vector<Item> list;
    std::vector<ListSection> sections;
    sections.push_back({0, loc(L"IP address", L"IP adresi"), {}});
    list.push_back(make_action(std::wstring(kNetSet) + L"auto", loc(L"Automatic (DHCP)", L"Otomatik (DHCP)"), {}, a->set.automatic ? kGlyphCheck : kGlyphNetwork,
                               a->set.automatic && ip ? ipv4_text(ip) : loc(L"the network gives the address", L"adresi ağ verir")));
    auto add = [&](const IpSetup& s, bool now) {
        list.push_back(make_action(kNetSet + widen(ip_setup_text(s)), ipv4_text(s.addresses.front().ip), {}, now ? kGlyphCheck : kGlyphNetwork, describe(s, s)));
    };
    if (!a->set.automatic) add(a->set, true);
    if (const auto used = ip_used_.find(a->id); used != ip_used_.end())
        for (const IpSetup& s : used->second)
            if (s != a->set && !s.addresses.empty()) add(s, false);
    const size_t other = a->set.automatic && list.size() > 1 ? 1 : 0;  // Enter changes between the two that are in use
    if (ip && a->connected) {
        sections.push_back({list.size(), loc(L"In this network", L"Bu ağda"), {}});
        list.push_back(make_action(L"lan-of-adapter", loc(L"Find boards and computers", L"Kartları ve bilgisayarları bul"), {}, kGlyphChip, loc(L"their IP addresses", L"IP adresleri")));
    }
    sections.push_back({list.size(), loc(L"Copy", L"Kopyala"), {}});
    if (ip) list.push_back(make_action(L"net-copy", loc(L"Copy the IP address", L"IP adresini kopyala"), {}, kGlyphCopy, ipv4_text(ip)));
    list.push_back(make_action(L"net-copy-all", loc(L"Copy all of it", L"Hepsini kopyala"), {}, kGlyphCopy, loc(L"mask, gateway, DNS, MAC", L"maske, ağ geçidi, DNS, MAC")));
    sections.push_back({list.size(), L"Windows", {}});
    for (const auto& page : kPages)
        if (const std::wstring_view id = page.id; id == L"network" || id == L"ethernet") list.push_back(make_action(std::wstring(kPage) + page.id, loc(page.title_en, page.title_tr), {}, kGlyphPreset));
    launcher_.show_list(item, std::move(list), loc(L"Type an address to set: 192.168.1.10", L"Sabit IP yaz: 192.168.1.10"), std::move(sections),
                        [this, target = item.target](const std::wstring& text) -> std::optional<Item> {
                            const NetAdapter* now = adapter_of(target);
                            if (!now) return std::nullopt;
                            std::vector<IpSetup> known{now->now, now->set};
                            if (const auto used = ip_used_.find(now->id); used != ip_used_.end()) known.insert(known.end(), used->second.begin(), used->second.end());
                            const auto s = read_ip_setup(text, known);
                            if (!s) return std::nullopt;
                            const std::wstring dns = s->dns.empty() ? std::wstring() : L"  ·  DNS " + ipv4_text(s->dns.front());
                            return make_action(kNetSet + widen(ip_setup_text(*s)), ipv4_text(s->addresses.front().ip), {}, kGlyphNetwork, describe(*s, *s) + dns);
                        },
                        other);
}

void App::set_ip(const std::wstring& target, const IpSetup& to) {
    const NetAdapter* found = adapter_of(target);
    if (!found) return;
    const NetAdapter before = *found;
    if (before.set == to) {
        launcher_.flash(loc(L"It is set like this already", L"Zaten böyle ayarlı"));
        return;
    }
    AllowSetForegroundWindow(ASFW_ANY);
    launcher_.hide();
    log_line(L"[net] " + before.name + L": " + widen(ip_setup_text(before.set)) + L" -> " + widen(ip_setup_text(to)));
    in_background([this, before, to, target]() -> std::function<void()> {
        std::wstring error;
        const NetChange r = change_ip_setup(before, to, &error);
        std::vector<NetAdapter> all;
        NetAdapter now = before;
        // The address is there a moment later; from the network it may take seconds, and Windows looks whether somebody has it.
        for (int i = 0; r == NetChange::Done && i < 32; ++i) {
            Sleep(250);
            all = list_net_adapters();
            for (const NetAdapter& a : all)
                if (a.id == before.id) now = a;
            if (now.set.automatic == to.automatic && (!now.connected || now.duplicate || (address_of(now) && !now.checking))) break;
        }
        return [=, this] {
            if (r == NetChange::Done) {
                bool kept = remember_ip(before.id, before.set);
                kept |= remember_ip(before.id, to);
                if (kept) write_ui_state();
                on_network(all);
            }
            on_ip_set(target, before, to, now, r, error);
        };
    });
}

void App::on_ip_set(const std::wstring& target, const NetAdapter& before, const IpSetup& to, const NetAdapter& now, NetChange result, const std::wstring& error) {
    if (result == NetChange::Cancelled) return;
    const bool as_wanted = result == NetChange::Done && now.set.automatic == to.automatic && (to.automatic || now.set.addresses == to.addresses);
    log_line(L"[net] " + before.name + (as_wanted ? L" is " : L" was not changed, it is ") + widen(ip_setup_text(now.set)) + (error.empty() ? L"" : L": " + error));
    ToastSpec card;
    if (!as_wanted) {
        card.level = ToastSpec::Level::Error;
        card.title = fmt(loc(L"{}: the address was not changed", L"{}: IP değiştirilemedi"), before.name);
        card.text = error.empty() ? std::wstring(loc(L"Windows did not take it.", L"Windows kabul etmedi.")) : error;
        card.buttons.push_back({loc(L"Network connections", L"Ağ bağlantıları"), [this] { open_windows_page(L"network", false); }});
        notify(std::move(card));
        return;
    }
    const uint32_t ip = address_of(now);
    card.title = ip ? now.name + L": " + ipv4_text(ip) : now.name;
    card.text = describe(now.set, ip ? now.now : IpSetup{});
    card.level = ToastSpec::Level::Success;
    if (now.duplicate) {
        card.level = ToastSpec::Level::Warning;
        card.text = loc(L"Another computer in the network has this address: choose another one.", L"Bu adres ağda başka bir cihazda var: başka bir adres seç.");
    } else if (!now.connected) {
        card.level = ToastSpec::Level::Info;
        card.text += L"\n" + std::wstring(loc(L"No cable is plugged in: it counts once there is one.", L"Kablo takılı değil: takılınca geçerli olur."));
    } else if (!ip) {
        card.level = ToastSpec::Level::Warning;
        card.text = loc(L"The network gives no address: nothing that hands them out (DHCP) is there.", L"Ağ adres vermiyor: adres dağıtan bir şey (DHCP) yok.");
    }
    card.buttons.push_back({loc(L"Undo", L"Geri al"), [this, target, before] { set_ip(target, before.set); }});
    card.seconds = 10;
    notify(std::move(card));
}

// ---------------------------------------------------------------------------------------------
// PATH

void App::look_at_environment() {
    in_background([this] {
        follow_environment();  // what Kamil starts from now on has it
        return [this, folders = read_path_folders()] {
            path_folders_ = folders;
            path_twice_.clear();
            std::set<std::wstring> seen;
            for (const PathFolder& f : path_folders_) path_twice_.push_back(!seen.insert(normalize_folder(f.folder)).second);
            query_again_for({L"path"});
        };
    });
}

bool App::in_path(const std::wstring& folder, bool* user) const {
    const std::wstring wanted = normalize_folder(folder);
    for (const PathFolder& f : path_folders_)
        if (normalize_folder(f.folder) == wanted) {
            if (user) *user = f.user;
            return true;
        }
    return false;
}

void App::change_path(const std::wstring& folder, bool add) {
    launcher_.hide();
    in_background([this, folder, add]() -> std::function<void()> {
        const std::wstring before = read_user_path(), after = add ? path_with(before, folder) : user_path_without(before, folder);
        const std::wstring error = write_user_path(before, after);
        log_line(L"[path] " + folder + (add ? L" added" : L" taken out") + (error.empty() ? L"" : L": " + error));
        return [=, this] {
            ToastSpec card;
            card.text = folder;
            if (!error.empty()) {
                card.level = ToastSpec::Level::Error;
                card.title = loc(L"PATH was not changed", L"PATH değiştirilemedi");
                card.text += L"\n" + error;
            } else {
                card.level = ToastSpec::Level::Success;
                card.title = add ? loc(L"Added to PATH", L"PATH'e eklendi") : loc(L"Taken out of PATH", L"PATH'ten çıkarıldı");
                card.text += L"\n" + std::wstring(loc(L"For programs that are started from now on.", L"Bundan sonra açılan programlar için geçerli."));
                card.buttons.push_back({loc(L"Undo", L"Geri al"), [this, folder, add, before, after] {
                                            in_background([=, this]() -> std::function<void()> {
                                                const std::wstring e = write_user_path(after, before);  // not when it was changed meanwhile
                                                return [=, this] {
                                                    if (e.empty()) notify(loc(L"PATH is as it was before", L"PATH eski hâlinde"), folder, Tray::Balloon::Info);
                                                    else change_path(folder, !add);
                                                };
                                            });
                                        }});
                card.seconds = 8;
            }
            notify(std::move(card));
        };
    });
}

// ---------------------------------------------------------------------------------------------
// The lists

void App::open_windows_page(const std::wstring& id, bool admin) {
    for (const WindowsPage& p : kPages) {
        if (id != p.id) continue;
        launcher_.hide();
        // The hosts file can be read by everybody and written by an administrator only.
        run_detached(p.file, expand_env(p.args), {}, admin || id == L"hosts", loc(p.title_en, p.title_tr));
    }
}

// What a device lets one set is in its properties, and Windows shows them to an administrator only.
void App::open_device(const std::wstring& id) {
    launcher_.hide();
    run_detached(L"rundll32.exe", L"devmgr.dll,DeviceProperties_RunDLL /DeviceID " + quote_arg(id), {}, true, loc(L"Device properties", L"Aygıt özellikleri"));
}

bool App::system_query(const std::wstring& query, std::vector<Hit>& hits) {
    if (launcher_.type_filter() != TypeFilter::All) return false;
    if (lan_query(query, hits)) return true;
    if (const auto text = scoped_query(query, L"path")) return path_query(query, *text, hits);
    for (const wchar_t* word : {L"pc", L"bu bilgisayar", L"this computer"})
        if (const auto text = scoped_query(query, word); text && text->empty()) return pc_query(query, hits);
    if (const auto text = scoped_query(query, L"com")) return device_query(query, *text, true, hits);
    for (const wchar_t* word : {L"aygit", L"aygitlar", L"device", L"devices"})
        if (const auto text = scoped_query(query, word)) return device_query(query, *text, false, hits);
    return process_query(query, hits);
}

bool App::path_query(const std::wstring& query, const std::wstring& text, std::vector<Hit>& hits) {
    if (path_folders_.empty()) return false;  // not read yet
    system_rows_.clear();
    system_rows_.reserve(path_folders_.size());  // hits point into it
    std::vector<Hit> rows;
    if (text.empty())
        for (const Item& it : items_)
            if (it.key == L"win:env") rows.push_back(Hit{&it, 0, {}});
    const FuzzyMatcher matcher(text);
    for (size_t i = 0; i < path_folders_.size(); ++i) {
        const PathFolder& f = path_folders_[i];
        Item it = make_file_item(f.folder, true, false);
        it.key = kPathRow + std::to_wstring(i);
        it.title = f.folder;
        it.subtitle = f.entry == f.folder ? std::wstring() : f.entry;
        it.completion = f.folder;
        it.prepare();
        Hit h{nullptr, 0, {}};
        if (!matcher.empty()) {
            if (std::any_of(matcher.words().begin(), matcher.words().end(), [&](const std::wstring& w) { return it.title_folded.find(w) == std::wstring::npos; })) continue;
            if (!matcher.match(it.title, it.title_folded, &h.positions)) continue;
        }
        system_rows_.push_back(std::move(it));
        h.item = &system_rows_.back();
        rows.push_back(std::move(h));
    }
    if (rows.empty()) return false;
    lead_with(std::move(rows), query, hits);
    return true;
}

// The window opens: what "com" and "pc" show is asked for now, so that it is there when they are typed.
void App::look_ahead() {
    if (GetTickCount64() - network_at_ > 2000) look_at_network();
    if (devices_stale_) look_at_devices();
    if (pc_.empty()) look_at_pc();
}

void App::look_at_pc() {
    if (pc_running_) return;
    pc_running_ = true;
    in_background([this] {
        return [this, facts = pc_facts()] {
            pc_running_ = false;
            pc_at_ = GetTickCount64();
            pc_ = facts;
            query_again_for({L"pc", L"bu bilgisayar", L"this computer"});
        };
    });
}

bool App::pc_query(const std::wstring& query, std::vector<Hit>& hits) {
    if (GetTickCount64() - pc_at_ > 5000 || pc_.empty()) look_at_pc();
    if (GetTickCount64() - network_at_ > 3000) look_at_network();
    if (pc_.empty()) return false;
    using What = PcFact::What;
    std::vector<Hit> rows;
    system_rows_.clear();
    system_rows_.reserve(pc_.size() + 1);  // hits point into it
    std::wstring all;
    auto add = [&](What what) {
        for (size_t i = 0; i < pc_.size(); ++i) {
            const PcFact& f = pc_[i];
            if (f.what != what) continue;
            all += (all.empty() ? L"" : L"\r\n") + f.text + (f.more.empty() ? L"" : L"  (" + f.more + L")");
            Item it;
            if (f.folder.empty()) {
                it.kind = ItemKind::Command;
                it.target = std::wstring(kCopyText) + f.text;
            } else {
                it.kind = ItemKind::Folder;
                it.path = it.target = f.folder;
            }
            it.key = kPcRow + std::to_wstring(i);
            it.title = f.text;
            it.subtitle = f.more;
            it.glyph = what == What::Processor ? kGlyphChip : what == What::Memory ? kGlyphMemory : what == What::Disk ? kGlyphDisk : what == What::Graphics || what == What::Screen ? kGlyphScreen
                       : what == What::Running ? kGlyphClock : what == What::Windows ? kGlyphApps : kGlyphComputer;
            it.prepare();
            system_rows_.push_back(std::move(it));
            rows.push_back(Hit{&system_rows_.back(), 0, {}});
        }
    };
    for (const What what : {What::Name, What::Windows, What::Processor, What::Memory, What::Disk}) add(what);
    for (const NetAdapter& a : adapters_)  // their own rows: Enter sets the address
        for (const Item& it : items_)
            if (it.key == kNet + a.id && a.connected && a.hardware) {
                rows.push_back(Hit{&it, 0, {}});
                all += L"\r\n" + it.title + L"  (" + it.subtitle + L", MAC " + a.mac + L")";
            }
    for (const What what : {What::Model, What::Graphics, What::Screen, What::Running}) add(what);
    Item it;
    it.kind = ItemKind::Command;
    it.key = std::wstring(kPcRow) + L"all";
    it.title = loc(L"Copy all of it", L"Hepsini kopyala");
    it.target = std::wstring(kCopyText) + all;
    it.glyph = kGlyphCopy;
    it.prepare();
    system_rows_.push_back(std::move(it));
    rows.push_back(Hit{&system_rows_.back(), 0, {}});
    lead_with(std::move(rows), query, hits);
    return true;
}

void App::look_at_devices() {
    if (devices_running_) return;
    devices_running_ = true;
    devices_stale_ = false;
    in_background([this] {
        return [this, list = list_devices(), ports = list_com_ports()] {
            devices_running_ = false;
            devices_known_ = true;
            devices_ = list;
            port_list_ = ports;
            query_again_for({L"com", L"aygit", L"aygitlar", L"device", L"devices"});
        };
    });
}

bool App::device_query(const std::wstring& query, const std::wstring& text, bool ports, std::vector<Hit>& hits) {
    if (devices_stale_) look_at_devices();
    if (!devices_known_) return false;
    const FuzzyMatcher matcher(text);
    std::vector<Hit> rows;
    system_rows_.clear();
    system_rows_.reserve(port_list_.size() + devices_.size() + 1);  // hits point into it
    auto add = [&](Item it) {
        it.kind = ItemKind::Command;
        it.prepare();
        Hit h{nullptr, 0, {}};
        const std::wstring all = fold(it.title + L" " + it.subtitle);
        if (std::any_of(matcher.words().begin(), matcher.words().end(), [&](const std::wstring& w) { return all.find(w) == std::wstring::npos; })) return;
        if (!matcher.empty()) matcher.match(it.title, it.title_folded, &h.positions);
        system_rows_.push_back(std::move(it));
        h.item = &system_rows_.back();
        rows.push_back(std::move(h));
    };
    if (ports)
        for (const ComPort& p : port_list_) {
            Item it;
            it.key = kPortRow + p.port;
            it.target = std::wstring(kCopyText) + p.port;
            it.title = p.port;
            it.subtitle = joined({without_port(p.friendly_name, p.port), p.hwid}, L"  ·  ");
            it.glyph = kGlyphSerial;
            add(std::move(it));
        }
    for (const Device& d : devices_) {
        if (ports && !d.problem) continue;  // a port that is missing may be a board without its driver
        Item it;
        it.key = it.target = kDeviceRow + d.id;
        it.title = d.name;
        it.subtitle = joined({joined(d.ports, L", "), d.usb_id, d.maker}, L"  ·  ");
        if (d.usb_id.empty() && d.maker.empty()) it.subtitle = d.id.substr(0, d.id.rfind(L'\\'));  // what one looks for to find its driver
        it.glyph = kGlyphDevice;
        add(std::move(it));
    }
    if (rows.empty() && text.empty()) {
        Item it;
        it.key = L"hint:ports";
        it.title = ports ? loc(L"No COM port", L"COM port yok") : loc(L"Nothing is plugged in", L"Takılı aygıt yok");
        it.subtitle = ports ? loc(L"no board with a serial port is plugged in", L"seri portlu bir kart takılı değil") : L"";
        it.target = std::wstring(kPage) + L"devices";
        it.glyph = ports ? kGlyphSerial : kGlyphDevice;
        add(std::move(it));
    }
    if (rows.empty()) return false;
    if (!ports && text.empty())
        for (const Item& it : items_)
            if (it.key == L"win:devices") rows.push_back(Hit{&it, 0, {}});
    lead_with(std::move(rows), query, hits);
    return true;
}

// ---------------------------------------------------------------------------------------------
// The rows

// Rows that are there for this moment only: nothing is learned from picking one.
bool App::is_passing_row(const Item& item) {
    for (const wchar_t* k : {kPathRow, kPcRow, kPortRow, kDeviceRow, L"proc:", L"lan:"})
        if (starts(item.key, k)) return true;
    return false;
}

bool App::activate_system(const Item& item, LaunchMode mode) {
    if (activate_lan(item)) return true;
    if (adapter_of(item.target)) {
        show_network(item);
        return true;
    }
    if (const WindowsPage* page = page_of(item)) {
        open_windows_page(page->id, mode == LaunchMode::Admin);
        return true;
    }
    if (starts(item.key, kDeviceRow)) {
        open_device(item.target.substr(std::size(kDeviceRow) - 1));
        return true;
    }
    if (starts(item.key, kPathRow)) {
        const size_t i = std::wcstoul(item.key.c_str() + std::size(kPathRow) - 1, nullptr, 10);
        if (i < path_folders_.size() && !path_folders_[i].exists) {
            launcher_.flash(loc(L"This folder does not exist", L"Bu klasör yok"), false);
            return true;
        }
        return false;  // opens as any folder
    }
    return activate_process(item, mode);
}

std::optional<std::vector<Item>> App::system_actions(const Item& item) const {
    if (auto of_lan = lan_actions(item)) return of_lan;
    std::vector<Item> list;
    if (page_of(item)) {
        list.push_back(make_action(L"open", loc(L"Open", L"Aç"), {}, kGlyphPreset));
        if (item.target == L"win:env")
            list.push_back(make_action(L"admin", loc(L"Open as administrator", L"Yönetici olarak aç"), {}, kGlyphAdmin, loc(L"changes the computer's variables too", L"sistem değişkenleri de değişir")));
        return list;
    }
    if (starts(item.key, kPortRow)) {
        const std::wstring port = item.key.substr(std::size(kPortRow) - 1);
        list.push_back(make_action(L"copy-port:" + port, fmt(loc(L"Copy {}", L"{} kopyala"), port), {}, kGlyphCopy));
        for (const ComPort& p : port_list_) {
            if (p.port != port) continue;
            if (!p.id.empty()) list.push_back(make_action(L"device-open:" + p.id, loc(L"Properties", L"Özellikler"), {}, kGlyphDevice, loc(L"port number, driver", L"port numarası, sürücü")));
            if (!p.hwid.empty()) list.push_back(make_action(L"copy-port:" + p.hwid, loc(L"Copy VID and PID", L"VID ve PID'yi kopyala"), {}, kGlyphCopy, p.hwid));
        }
        list.push_back(make_action(std::wstring(kPage) + L"devices", loc(L"Device Manager", L"Aygıt yöneticisi"), {}, kGlyphPreset));
        return list;
    }
    if (starts(item.key, kDeviceRow)) {
        for (const Device& d : devices_) {
            if (item.key != kDeviceRow + d.id) continue;
            list.push_back(make_action(L"device-open:" + (d.trouble_id.empty() ? d.id : d.trouble_id), loc(L"Properties", L"Özellikler"), {}, kGlyphDevice, d.problem ? fmt(loc(L"code {}: {}", L"kod {}: {}"), std::to_wstring(d.problem), device_problem_text(d.problem)) : std::wstring(loc(L"driver, port number", L"sürücü, port numarası"))));
            for (const auto& p : d.ports) list.push_back(make_action(L"copy-port:" + p, fmt(loc(L"Copy {}", L"{} kopyala"), p), {}, kGlyphCopy));
            if (!d.usb_id.empty()) list.push_back(make_action(L"copy-port:" + d.usb_id, loc(L"Copy VID and PID", L"VID ve PID'yi kopyala"), {}, kGlyphCopy, d.usb_id));
            list.push_back(make_action(L"copy-port:" + d.name, loc(L"Copy the name", L"Adını kopyala"), {}, kGlyphCopy, d.name));
        }
        list.push_back(make_action(std::wstring(kPage) + L"devices", loc(L"Device Manager", L"Aygıt yöneticisi"), {}, kGlyphPreset));
        return list;
    }
    return process_actions(item);
}

bool App::run_system_action(const Item& parent, const std::wstring& action) {
    if (run_lan_action(parent, action)) return true;
    if (starts(action, kNetSet)) {
        if (const auto to = parse_ip_setup(narrow(action.substr(std::size(kNetSet) - 1)))) set_ip(parent.target, *to);
        return true;
    }
    if (starts(action, kPage)) {
        open_windows_page(action.substr(std::size(kPage) - 1), false);
        return true;
    }
    if (starts(action, L"device-open:")) {
        open_device(action.substr(12));
        return true;
    }
    if (starts(action, L"copy-port:")) {
        copy_to_clipboard(hwnd_, action.substr(10));
        launcher_.hide();
        return true;
    }
    if (action == L"net-copy" || action == L"net-copy-all") {
        const NetAdapter* a = adapter_of(parent.target);
        if (!a) return true;
        std::wstring text = ipv4_text(address_of(*a));
        if (action == L"net-copy-all") {
            text = a->name + L" (" + a->device + L")";
            for (const auto& x : a->now.addresses) text += L"\r\nIP: " + ipv4_text(x.ip) + loc(L"\r\nMask: ", L"\r\nMaske: ") + ipv4_text(ipv4_mask(x.prefix));
            if (a->now.gateway) text += loc(L"\r\nGateway: ", L"\r\nAğ geçidi: ") + ipv4_text(a->now.gateway);
            if (!a->now.dns.empty()) text += L"\r\nDNS: " + dns_text(a->now.dns);
            text += L"\r\nMAC: " + a->mac + L"\r\nDHCP: " + (a->set.automatic ? loc(L"yes", L"evet") : loc(L"no", L"hayır"));
        }
        copy_to_clipboard(hwnd_, text);
        launcher_.hide();
        return true;
    }
    if (action == L"path-add" || action == L"path-remove") {
        const std::wstring folder = parent.kind == ItemKind::File ? std::filesystem::path(parent.path).parent_path().wstring() : parent.path;
        change_path(folder, action == L"path-add");
        return true;
    }
    return run_process_action(parent, action);
}

std::wstring App::system_copy_text(const Item& item) const {
    if (const NetAdapter* a = adapter_of(item.target)) return address_of(*a) ? ipv4_text(address_of(*a)) : a->name;
    if (starts(item.key, kPortRow)) return item.title;
    if (item.kind == ItemKind::Command && starts(item.target, std::wstring(kCopyText).c_str())) return item.target.substr(kCopyText.size());
    return {};
}

bool App::system_row_info(const Item& item, RowInfo& info) const {
    if (lan_row_info(item, info)) return true;
    if (const NetAdapter* a = adapter_of(item.target)) {
        if (a->duplicate) info.tags.push_back({loc(L"○ address in use", L"○ adres çakışıyor"), RowTag::Tone::Orange});
        else if (!a->connected) info.tags.push_back({a->wifi ? loc(L"○ not connected", L"○ bağlı değil") : loc(L"○ no cable", L"○ kablo yok")});
        else if (!address_of(*a)) info.tags.push_back({loc(L"○ no address", L"○ adres yok"), RowTag::Tone::Orange});
        else info.tags.push_back({loc(L"● connected", L"● bağlı"), RowTag::Tone::Green});
        return true;
    }
    if (page_of(item)) {
        info.kind = L"Windows";
        return true;
    }
    if (starts(item.key, kPathRow)) {
        const size_t i = std::wcstoul(item.key.c_str() + std::size(kPathRow) - 1, nullptr, 10);
        if (i >= path_folders_.size()) return true;
        info.kind = path_folders_[i].user ? loc(L"User", L"Kullanıcı") : loc(L"System", L"Sistem");
        if (!path_folders_[i].exists) info.tags.push_back({loc(L"no such folder", L"klasör yok"), RowTag::Tone::Orange});
        else if (path_twice_[i]) info.tags.push_back({loc(L"twice", L"iki kez")});
        return true;
    }
    if (starts(item.key, kPcRow)) {
        const size_t i = std::wcstoul(item.key.c_str() + std::size(kPcRow) - 1, nullptr, 10);
        if (item.key.ends_with(L"all") || i >= pc_.size()) {
            info.kind = L" ";
            return true;
        }
        static const wchar_t* const en[] = {L"Name", L"Windows", L"Model", L"Processor", L"Memory", L"Disk", L"Graphics", L"Screen", L"Uptime"};
        static const wchar_t* const tr[] = {L"Ad", L"Windows", L"Model", L"İşlemci", L"Bellek", L"Disk", L"Ekran kartı", L"Ekran", L"Açık kalma"};
        info.kind = loc(en[static_cast<size_t>(pc_[i].what)], tr[static_cast<size_t>(pc_[i].what)]);
        if (pc_[i].low) info.tags.push_back({pc_[i].what == PcFact::What::Disk ? loc(L"almost full", L"dolmak üzere") : loc(L"almost used up", L"bitmek üzere"), RowTag::Tone::Orange});
        return true;
    }
    if (starts(item.key, kPortRow)) {
        info.kind = loc(L"COM port", L"COM portu");
        return true;
    }
    if (starts(item.key, kDeviceRow)) {
        info.kind = loc(L"Device", L"Aygıt");
        for (const Device& d : devices_)
            if (d.problem && item.key == kDeviceRow + d.id) info.tags.push_back({device_problem_text(d.problem), RowTag::Tone::Orange});
        return true;
    }
    return process_row_info(item, info);
}

bool App::system_footer(const Item& item, Footer& f) const {
    if (lan_footer(item, f)) return true;
    using Do = FooterHint::Do;
    const FooterHint more{L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions};
    auto button = [](const wchar_t* key, const wchar_t* label, wchar_t letter) {
        FooterHint h{key, label, Do::Quick, letter};
        h.button = true;
        return h;
    };
    if (const NetAdapter* a = adapter_of(item.target)) {
        f.left = a->device;
        f.hints = {{L"Enter", loc(L"Set the IP address", L"IP'yi ayarla"), Do::Activate}};
        if (address_of(*a)) f.hints.push_back(button(L"Alt+C", loc(L"Copy", L"Kopyala"), L'C'));
        return true;
    }
    if (page_of(item)) {
        f.left = item.target == L"win:env" ? loc(L"Shift+Enter: as administrator, for the computer's variables", L"Shift+Enter: yönetici olarak, sistem değişkenleri için") : L"";
        f.hints = {{L"Enter", loc(L"Open", L"Aç"), Do::Activate}, more};
        return true;
    }
    if (starts(item.key, kDeviceRow)) {
        f.left = item.subtitle;
        f.hints = {{L"Enter", loc(L"Properties", L"Özellikler"), Do::Activate}, more};
        return true;
    }
    return process_footer(item, f);
}

bool App::system_quick_action(const Item& item, wchar_t key) {
    if (lan_quick_action(item, key)) return true;
    if (const NetAdapter* a = adapter_of(item.target); a && key == L'C' && address_of(*a)) {
        const std::wstring ip = ipv4_text(address_of(*a));
        if (copy_to_clipboard(hwnd_, ip)) launcher_.flash(fmt(loc(L"Copied: {}", L"Kopyalandı: {}"), ip));
        return true;
    }
    if (const RunningProgram* r = running_program(item); r && key == L'X') {
        end_program(RunningProgram(*r), true);
        return true;
    }
    return false;
}

bool App::add_system_preview(const Item& item, Preview& pv) const {
    if (add_lan_preview(item, pv)) return true;
    auto add = [&](const wchar_t* key, std::wstring value) {
        if (!value.empty()) pv.meta.push_back({key, std::move(value), RowTag::Tone::Normal});
    };
    if (const NetAdapter* a = adapter_of(item.target)) {
        for (const auto& x : a->now.addresses) {
            add(L"IP", ipv4_text(x.ip));
            add(loc(L"Mask", L"Maske"), ipv4_text(ipv4_mask(x.prefix)));
        }
        add(loc(L"How", L"Nasıl"), a->set.automatic ? loc(L"automatic (DHCP)", L"otomatik (DHCP)") : loc(L"set by hand", L"sabit"));
        if (a->now.gateway) add(loc(L"Gateway", L"Ağ geçidi"), ipv4_text(a->now.gateway));
        add(L"DNS", dns_text(a->now.dns));
        add(L"MAC", a->mac);
        add(loc(L"Speed", L"Hız"), speed_text(a->speed));
        add(loc(L"Device", L"Aygıt"), a->device);
        return true;
    }
    if (starts(item.key, kDeviceRow)) {
        for (const Device& d : devices_) {
            if (item.key != kDeviceRow + d.id) continue;
            if (d.problem) pv.meta.push_back({loc(L"Problem", L"Sorun"), fmt(loc(L"code {}: {}", L"kod {}: {}"), std::to_wstring(d.problem), device_problem_text(d.problem)), RowTag::Tone::Orange});
            add(L"COM", joined(d.ports, L", "));
            add(L"USB", d.usb_id);
            add(loc(L"Maker", L"Üretici"), d.maker);
            if (!d.parts.empty()) pv.list_title = loc(L"In Windows", L"Windows'ta");
            for (const auto& p : d.parts) pv.list.push_back({{}, p, {}, 0});
        }
        return true;
    }
    return add_process_preview(item, pv);
}

}  // namespace kamil
