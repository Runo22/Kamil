// "ip tara": who is in this computer's own networks. Asked only when the user wants it, and again every few seconds while the
// list is open: plug a board in and it turns up on top. What is asked and how is in platform/lan_scan.h.

#include <algorithm>
#include <map>
#include <set>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"
#include "core/when.h"
#include "platform/lan_scan.h"
#include "platform/local_time.h"

namespace kamil {

namespace {

constexpr wchar_t kLanRow[] = L"lan:";        // + card and address: a device of the list
constexpr wchar_t kLanNamed[] = L"lan-known:";  // + card: one that was given a name, in the search by name
constexpr const wchar_t* kLanAgain = L"lan-again";
constexpr UINT kPauseMs = 3000;      // between two rounds
constexpr size_t kRounds = 15;       // a minute and a half, then only when asked
constexpr int64_t kNewSeconds = 3600;  // how long a device counts as new
constexpr size_t kAddresses = 4;     // one card that answers for more is a router that answers for everybody
constexpr size_t kNames = 32;        // computers asked for their name

constexpr const wchar_t* kWords[] = {L"ip tara", L"ip scan", L"ip bul", L"ag tara", L"lan scan", L"scan lan"};

bool starts(const std::wstring& s, const wchar_t* with) { return s.rfind(with, 0) == 0; }

std::optional<std::wstring> lan_text(const std::wstring& query) {
    for (const wchar_t* word : kWords)
        if (auto text = scoped_query(query, word)) return text;
    return std::nullopt;
}

// 169.254.x.x: what Windows takes when nobody gives it an address. There are too many of them to ask, and a board has none.
uint32_t own_address(const NetAdapter& a, int* prefix) {
    for (const auto& x : a.now.addresses)
        if (!is_link_local(x.ip)) {
            *prefix = x.prefix;
            return x.ip;
        }
    return 0;
}

// "bugün 14:05", "dün 14:05", "28 Aralık 14:05"
std::wstring seen_text(int64_t unix_time) {
    const Moment then = local_moment(unix_time), now = local_now();
    const std::wstring day = then.day == now.day ? std::wstring(loc(L"today", L"bugün")) : then.day + 1 == now.day ? std::wstring(loc(L"yesterday", L"dün")) : date_label(then.day, false, now);
    return day + L" " + time_text(then.minute);
}

}  // namespace

bool App::is_lan_query(const std::wstring& query) const { return lan_text(query).has_value(); }

// ---------------------------------------------------------------------------------------------
// Asking

void App::start_lan(const std::wstring& adapter) {
    stop_lan();
    lan_.emplace();
    lan_->cancel = std::make_shared<std::atomic<bool>>(false);
    lan_->adapter = adapter;
    lan_round();
}

void App::stop_lan() {
    KillTimer(hwnd_, kTimerLan);
    if (!lan_) return;
    *lan_->cancel = true;
    lan_.reset();
    if (std::exchange(lan_dirty_, false)) write_ui_state();
}

// All networks once. The adapters are looked at each time: a cable that is plugged in now counts.
void App::lan_round() {
    KillTimer(hwnd_, kTimerLan);
    if (!lan_ || lan_->asking) return;
    lan_->asking = true;
    ++lan_->round;
    in_background([this, cancel = lan_->cancel, only = lan_->adapter, round = lan_->round, target = hwnd_]() -> std::function<void()> {
        const std::vector<NetAdapter> adapters = list_net_adapters();
        std::vector<LanNet> nets;
        for (const NetAdapter& a : adapters) {
            if (only.empty() ? !a.hardware : a.id != only) continue;
            LanNet n;
            n.id = a.id;
            n.name = a.name;
            n.index = a.index;
            n.connected = a.connected;
            n.gateway = a.now.gateway;
            int prefix = 24;
            n.own = own_address(a, &prefix);
            if (n.own && a.connected) {
                n.network = network_text({n.own, prefix});
                if (const auto r = lan_range({n.own, prefix})) n.range = *r;
            }
            nets.push_back(std::move(n));
        }
        post_owned(target, WM_KAMIL_CALL, new std::function<void()>([this, cancel, nets, adapters, round] {
                       if (*cancel || !lan_) return;
                       lan_->nets = nets;
                       for (const LanNet& n : nets)
                           if (n.range.last) lan_->since.emplace(n.id + n.network, round);
                       on_network(adapters);
                       query_again_for_lan();
                   }));
        std::vector<std::thread> threads;
        for (const LanNet& n : nets)
            if (n.range.last)
                threads.emplace_back([this, &n, &cancel, round, target] {
                    ask_lan(n.index, n.own, n.range, *cancel, [&](const LanDevice& d) {
                        post_owned(target, WM_KAMIL_CALL, new std::function<void()>([this, cancel, id = n.id, network = n.network, d, round] {
                                       if (!*cancel && lan_) on_lan_device(id, network, d, round);
                                   }));
                    });
                });
        for (std::thread& t : threads) t.join();
        return [this, cancel, round] {
            if (!*cancel && lan_) on_lan_round(round);
        };
    });
}

void App::on_lan_device(const std::wstring& net, const std::wstring& network, const LanDevice& device, size_t round) {
    const bool never_seen = lan_memory_.saw(device, network, unix_now());
    lan_dirty_ = true;
    auto it = std::find_if(lan_->found.begin(), lan_->found.end(), [&](const LanFound& f) { return f.row.device == device && f.net == net; });
    // Never seen in this network before, or not there when it was asked for the first time: it has just come. So has one
    // that was gone for a while. When the cable of this computer is plugged in, nobody of them is new.
    const bool came = never_seen || (round > lan_->since[net + network] && (it == lan_->found.end() || it->row.gone));
    if (it == lan_->found.end()) {
        LanFound f;
        f.net = net;
        f.row.device = device;
        f.row.maker = maker_of(device.mac);
        lan_->found.push_back(std::move(f));
        it = lan_->found.end() - 1;
        if (lan_->found.size() <= kNames) ask_lan_name(device);
    }
    it->round = round;
    it->row.gone = false;
    if (came) {
        it->row.arrived = unix_now();
        log_line(L"[lan] " + ipv4_text(device.ip) + L" " + mac_text(device.mac) + L" has turned up");
    }
    if (const LanMemory::Entry* e = lan_memory_.find(device.mac); e && !it->row.arrived && e->first && unix_now() - e->first < kNewSeconds) it->row.arrived = e->first;
    if (!lan_->drawing) {  // they come by the dozen
        lan_->drawing = true;
        SetTimer(hwnd_, kTimerLanDraw, 25, nullptr);
    }
}

void App::ask_lan_name(const LanDevice& device) {
    in_background([this, cancel = lan_->cancel, device]() -> std::function<void()> {
        const std::wstring name = lan_host_name(device.ip);
        if (name.empty()) return {};
        return [this, cancel, device, name] {
            if (*cancel || !lan_) return;
            for (LanFound& f : lan_->found)
                if (f.row.device == device) f.row.host = name;
            query_again_for_lan();
        };
    });
}

void App::on_lan_round(size_t round) {
    lan_->asking = false;
    size_t there = 0;
    for (LanFound& f : lan_->found) {
        f.row.gone = f.round != round;
        there += !f.row.gone;
    }
    for (const LanNet& n : lan_->nets)
        if (std::any_of(lan_->found.begin(), lan_->found.end(), [&](const LanFound& f) { return f.net == n.id; })) lan_memory_.looked_through(n.network);
    if (round == 1) {
        std::wstring where;
        for (const LanNet& n : lan_->nets)
            if (!n.network.empty()) where += (where.empty() ? L"" : L", ") + n.network;
        log_line(L"[lan] " + std::to_wstring(there) + L" devices in " + (where.empty() ? L"no network" : where));
    }
    if (round < kRounds) SetTimer(hwnd_, kTimerLan, kPauseMs, nullptr);
    query_again_for_lan();
}

void App::query_again_for_lan() {
    if (lan_) lan_->drawing = false;
    KillTimer(hwnd_, kTimerLanDraw);
    if (!launcher_.visible() || launcher_.in_action_panel() || !is_lan_query(launcher_.query())) return;
    const std::wstring keep = launcher_.moved_key();
    run_query(launcher_.query(), true);
    launcher_.select_key(keep);
}

// ---------------------------------------------------------------------------------------------
// The list

Item App::lan_item(const LanRow& r) const {
    Item it;
    it.kind = ItemKind::Command;
    const std::wstring ip = ipv4_text(r.device.ip);
    it.key = kLanRow + mac_text(r.device.mac) + L" " + ip;
    it.target = std::wstring(kCopyText) + ip;
    it.title = r.name.empty() ? ip : r.name + L": " + ip;
    std::wstring what = r.maker.name;
    if (what.empty() && is_software_mac(r.device.mac)) what = loc(L"address set by its software", L"MAC'i yazılımla verilmiş");
    for (const std::wstring& part : {r.host, what, mac_text(r.device.mac)})
        if (!part.empty()) it.subtitle += (it.subtitle.empty() ? L"" : L"  ·  ") + part;
    it.glyph = r.gateway ? kGlyphNetwork : r.maker.board || (r.maker.name.empty() && is_software_mac(r.device.mac)) ? kGlyphChip : kGlyphComputer;
    it.prepare();
    return it;
}

bool App::lan_query(const std::wstring& query, std::vector<Hit>& hits) {
    const auto text = lan_text(query);
    if (!text) {
        stop_lan();
        return false;
    }
    if (!lan_) start_lan(std::exchange(lan_only_, {}));
    const std::wstring filter = fold(*text);
    system_rows_.clear();
    system_rows_.reserve(lan_->found.size() + 1);  // hits point into it
    lan_rows_.clear();
    std::vector<Hit> rows;
    std::vector<std::wstring> without;  // adapters that have no address yet
    for (const LanNet& n : lan_->nets) {
        if (n.connected && !n.own) without.push_back(n.id);
        std::vector<LanRow> list;
        for (const LanFound& f : lan_->found) {
            if (f.net != n.id) continue;
            LanRow r = f.row;
            r.gateway = n.gateway && r.device.ip == n.gateway;
            if (const LanMemory::Entry* e = lan_memory_.find(r.device.mac)) r.name = e->name;
            list.push_back(std::move(r));
        }
        // A router that answers for every address: one row for it.
        std::map<MacAddress, size_t> times;
        for (const LanRow& r : list) ++times[r.device.mac];
        std::stable_sort(list.begin(), list.end(), [](const LanRow& a, const LanRow& b) { return a.gateway > b.gateway; });
        std::erase_if(list, [&, seen = std::set<MacAddress>()](const LanRow& r) mutable { return times[r.device.mac] > kAddresses && !seen.insert(r.device.mac).second; });
        order_lan(list);
        const size_t all = list.size(), first = rows.size();
        for (LanRow& r : list) {
            Item it = lan_item(r);
            it.completion = query;  // Tab: nothing to complete
            if (const size_t n_of = times[r.device.mac]; n_of > kAddresses) it.subtitle += L"  ·  " + fmt(loc(L"answers for {} addresses", L"{} adrese yanıt veriyor"), std::to_wstring(n_of));
            const std::wstring words = fold(it.title + L" " + it.subtitle);
            const FuzzyMatcher matcher(filter);
            if (std::any_of(matcher.words().begin(), matcher.words().end(), [&](const std::wstring& w) { return words.find(w) == std::wstring::npos; })) continue;
            system_rows_.push_back(std::move(it));
            lan_rows_[system_rows_.back().key] = std::move(r);
            Hit h{&system_rows_.back(), 0, {}};
            if (!matcher.empty()) matcher.match(h.item->title, h.item->title_folded, &h.positions);
            rows.push_back(std::move(h));
        }
        if (rows.size() > first)
            system_sections_.push_back({first, n.name + L"  ·  " + (n.range.part ? ipv4_text(n.range.first & ~255u) + loc(L"/24, the near part of the network", L"/24, ağın yakın bölümü") : n.network),
                                        fmt(loc(L"{} devices", L"{} cihaz"), std::to_wstring(all))});
    }
    if (rows.empty()) {
        const bool connected = std::any_of(lan_->nets.begin(), lan_->nets.end(), [](const LanNet& n) { return n.connected; });
        std::wstring where;
        for (const LanNet& n : lan_->nets)
            if (n.range.last) where += (where.empty() ? L"" : L", ") + ipv4_text(n.range.first) + L" – " + ipv4_text(n.range.last);
        if (!filter.empty() && !lan_->found.empty()) {
            system_title_ = loc(L"None of them is called so", L"Bulunanlarda böyle biri yok");
        } else if (!lan_->nets.empty() && !connected) {
            system_title_ = loc(L"No cable is plugged in", L"Ağ kablosu takılı değil");
            system_hint_ = loc(L"The list fills by itself when it is.", L"Takınca liste kendiliğinden dolar.");
        } else if (!without.empty() && where.empty()) {
            system_title_ = loc(L"This computer has no address in this network", L"Bu bilgisayarın bu ağda adresi yok");
        } else if (lan_->round <= 1) {
            system_title_ = loc(L"Looking…", L"Ağa bakılıyor…");
            system_hint_ = where;
        } else {
            system_title_ = loc(L"Nobody answers", L"Yanıt veren yok");
            system_hint_ = loc(L"A board in another network (192.168.x, 10.0.x) is not seen from here: give this computer an address there, with ip and Enter.",
                               L"Başka ağdaki kart (192.168.x, 10.0.x) buradan görünmez: ip yazıp Enter ile bu bilgisayara o ağdan bir IP ver.");
        }
    }
    // Without an address of its own this computer finds nobody: Enter on the adapter gives it one.
    if (!without.empty() && filter.empty()) {
        const size_t first = rows.size();
        for (const Item& it : items_)
            if (std::any_of(without.begin(), without.end(), [&](const std::wstring& id) { return it.key == L"net:" + id; })) rows.push_back(Hit{&it, 0, {}});
        if (rows.size() > first) system_sections_.push_back({first, loc(L"Give this computer an address first", L"Önce bu bilgisayara bir IP ver"), {}});
    }
    if (!lan_->asking && lan_->round >= kRounds && filter.empty()) {
        Item it;
        it.kind = ItemKind::Command;
        it.key = it.target = kLanAgain;
        it.title = loc(L"Look again", L"Yeniden bak");
        it.glyph = kGlyphRefresh;
        it.prepare();
        system_rows_.push_back(std::move(it));
        rows.push_back(Hit{&system_rows_.back(), 0, {}});
    }
    hits = std::move(rows);
    return true;
}

// Those with a name are found by it: "motor kartı" -> its address, as it was the last time.
void App::add_lan_items(std::vector<Item>& items) const {
    for (const LanMemory::Entry& e : lan_memory_.entries()) {
        if (e.name.empty()) continue;
        Item it;
        it.kind = ItemKind::Command;
        it.key = kLanNamed + mac_text(e.mac);
        it.target = std::wstring(kCopyText) + ipv4_text(e.ip);
        it.title = e.name + L": " + ipv4_text(e.ip);
        it.completion = e.name;
        it.subtitle = fmt(loc(L"seen {}", L"son görülen: {}"), seen_text(e.last));
        if (const MacMaker m = maker_of(e.mac); !m.name.empty()) it.subtitle += L"  ·  " + m.name;
        it.keywords = L"ip kart board cihaz device lan ag " + mac_text(e.mac);
        it.glyph = kGlyphChip;
        it.prepare();
        items.push_back(std::move(it));
    }
}

// ---------------------------------------------------------------------------------------------
// The rows

std::optional<LanDevice> App::lan_device(const Item& item) const {
    if (const auto r = lan_rows_.find(item.key); r != lan_rows_.end() && starts(item.key, kLanRow)) return r->second.device;
    if (starts(item.key, kLanNamed))
        if (const auto mac = parse_mac(std::wstring_view(item.key).substr(std::size(kLanNamed) - 1)))
            if (const LanMemory::Entry* e = lan_memory_.find(*mac)) return LanDevice{e->ip, e->mac};
    return std::nullopt;
}

bool App::activate_lan(const Item& item) {
    if (item.key != kLanAgain) return false;
    start_lan(lan_ ? lan_->adapter : std::wstring());
    query_again_for_lan();
    return true;
}

std::optional<std::vector<Item>> App::lan_actions(const Item& item) const {
    const auto d = lan_device(item);
    if (!d) return std::nullopt;
    const std::wstring ip = ipv4_text(d->ip);
    const LanMemory::Entry* known = lan_memory_.find(d->mac);
    const bool named = known && !known->name.empty();
    std::vector<Item> list;
    list.push_back(make_action(L"lan-copy", loc(L"Copy the IP address", L"IP adresini kopyala"), {}, kGlyphCopy, ip));
    list.push_back(make_action(L"lan-web", loc(L"Open in the browser", L"Tarayıcıda aç"), {}, kGlyphNetwork, L"http://" + ip));
    list.push_back(make_action(L"lan-ping", L"Ping", {}, kGlyphTerminal, L"ping -t " + ip));
    list.push_back(make_action(L"lan-name", named ? loc(L"Rename…", L"Adını değiştir…") : loc(L"Give it a name…", L"Ad ver…"), {}, kGlyphEdit,
                               named ? known->name : std::wstring(loc(L"found by it from then on, whatever its address is", L"sonra bu adla bulunur, IP'si değişse de"))));
    list.push_back(make_action(L"lan-connect", loc(L"Connect…", L"Bağlan…"), {}, kGlyphComputer, loc(L"TeamViewer, Remote Desktop, shared folders", L"TeamViewer, Uzak Masaüstü, paylaşılan klasörler")));
    list.push_back(make_action(L"lan-copy-mac", loc(L"Copy the MAC address", L"MAC adresini kopyala"), {}, kGlyphCopy, mac_text(d->mac)));
    if (named) list.push_back(make_action(L"lan-unname", loc(L"Remove the name", L"Adını kaldır"), {}, kGlyphDelete, known->name));
    return list;
}

bool App::run_lan_action(const Item& parent, const std::wstring& action) {
    if (action == L"lan-of-adapter") {  // of a network card, whatever kind it is
        lan_only_ = parent.target.substr(4);  // "net:"
        stop_lan();
        launcher_.back_to_results();
        launcher_.type(loc(L"ip scan", L"ip tara"));
        return true;
    }
    const auto d = lan_device(parent);
    if (!d || !starts(action, L"lan-")) return false;
    const std::wstring ip = ipv4_text(d->ip);
    if (action == L"lan-copy" || action == L"lan-copy-mac") {
        copy_to_clipboard(hwnd_, action == L"lan-copy" ? ip : mac_text(d->mac));
        launcher_.hide();
    } else if (action == L"lan-web") {
        launcher_.hide();
        run_detached(L"http://" + ip, {}, {}, false, ip);
    } else if (action == L"lan-ping") {
        launcher_.hide();
        run_detached(tools_.cmd.empty() ? std::wstring(L"cmd.exe") : tools_.cmd, L"/k title " + ip + L"& ping -t " + ip, {}, false, L"ping " + ip);
    } else if (action == L"lan-name") {
        const LanMemory::Entry* known = lan_memory_.find(d->mac);
        launcher_.prompt(parent, loc(L"Name, e.g. Motor board", L"Ad, ör. Motor kartı"), known ? known->name : std::wstring(), fmt(loc(L"Name for {}: kept with its MAC address", L"{} için ad: MAC adresiyle hatırlanır"), ip),
                         [this, mac = d->mac](const std::wstring& text) { name_lan_device(mac, std::wstring(trim(std::wstring_view(text)))); });
    } else if (action == L"lan-unname") {
        name_lan_device(d->mac, {});
    } else if (action == L"lan-connect") {
        launcher_.back_to_results();
        launcher_.type(L"ip " + ip);
    }
    return true;
}

void App::name_lan_device(const MacAddress& mac, std::wstring name) {
    log_line(L"[lan] " + mac_text(mac) + (name.empty() ? L" has no name any more" : L" is called " + name));
    lan_memory_.name(mac, std::move(name));
    write_ui_state();
    launcher_.back_to_results();
    rebuild_items();
    run_query(launcher_.query());
}

bool App::lan_row_info(const Item& item, RowInfo& info) const {
    if (item.key == kLanAgain) {
        info.kind = L" ";
        return true;
    }
    if (starts(item.key, kLanNamed)) {
        info.kind = loc(L"Board", L"Kart");
        return true;
    }
    const auto at = lan_rows_.find(item.key);
    if (at == lan_rows_.end()) return false;
    const LanRow& r = at->second;
    if (r.gone) info.tags.push_back({loc(L"○ no answer", L"○ yanıt yok"), RowTag::Tone::Orange});
    else if (r.arrived) info.tags.push_back({loc(L"● new", L"● yeni"), RowTag::Tone::Green});
    info.kind = r.gateway ? loc(L"Gateway", L"Ağ geçidi") : item.glyph == kGlyphChip ? loc(L"Board", L"Kart") : !r.host.empty() ? loc(L"Computer", L"Bilgisayar") : loc(L"Device", L"Cihaz");
    return true;
}

bool App::lan_footer(const Item& item, Footer& f) const {
    using Do = FooterHint::Do;
    if (item.key == kLanAgain) {
        f.hints = {{L"Enter", loc(L"Look again", L"Yeniden bak"), Do::Activate}};
        return true;
    }
    if (!lan_device(item)) return false;
    if (lan_ && starts(item.key, kLanRow)) f.left = lan_->round < kRounds || lan_->asking ? loc(L"Live: what is plugged in now turns up on top", L"Canlı: şimdi takılan en üstte belirir") : L"";
    FooterHint name{L"Alt+A", loc(L"Name it", L"Ad ver"), Do::Quick, L'A'};
    name.button = true;
    f.hints = {{L"Enter", loc(L"Copy the IP", L"IP'yi kopyala"), Do::Activate}, name, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
    return true;
}

bool App::lan_quick_action(const Item& item, wchar_t key) { return key == L'A' && lan_device(item) && run_lan_action(item, L"lan-name"); }

bool App::add_lan_preview(const Item& item, Preview& pv) const {
    const auto d = lan_device(item);
    if (!d) return false;
    auto add = [&](const wchar_t* key, std::wstring value) {
        if (!value.empty()) pv.meta.push_back({key, std::move(value), RowTag::Tone::Normal});
    };
    add(L"IP", ipv4_text(d->ip));
    add(L"MAC", mac_text(d->mac));
    add(loc(L"Maker", L"Üretici"), maker_of(d->mac).name);
    if (is_software_mac(d->mac)) add(L"", loc(L"its software gave it this MAC address", L"bu MAC adresini yazılımı vermiş"));
    if (const auto at = lan_rows_.find(item.key); at != lan_rows_.end()) add(loc(L"Calls itself", L"Kendi adı"), at->second.host);
    if (const LanMemory::Entry* e = lan_memory_.find(d->mac)) {
        add(loc(L"Name", L"Ad"), e->name);
        if (e->first) add(loc(L"First seen", L"İlk görülen"), seen_text(e->first));
        add(loc(L"Last seen", L"Son görülen"), seen_text(e->last));
    }
    return true;
}

}  // namespace kamil
