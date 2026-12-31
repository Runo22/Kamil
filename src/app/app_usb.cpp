// USB drives. Each volume is a result that opens as a folder, under its name, its letter or "usb"; one that was plugged in
// just now is there as soon as Kamil opens. "Safely remove USB drive" takes the only one at once and asks with several.
// What Windows shows as a small message in the corner, or as a dialog that does not say who is in the way, is a card here.

#include <algorithm>
#include <cwctype>
#include <thread>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kUsbAction[] = L"usb:";  // "usb:2", "usb:all"
constexpr wchar_t kUsbRow[] = L"usb-drive:";  // the key of a volume's row: + the device, and the letter when it has several
constexpr wchar_t kUsbCommand[] = L"kamil:usb";
constexpr UINT kSlowLookMs = 350, kSlowEjectMs = 1500;
constexpr wchar_t kWaitingCard[] = L"usb-waiting";
constexpr int kWaitingCardSeconds = 1800;  // the result closes it; this is for a Windows that never answers
constexpr ULONGLONG kNewMs = 180'000;  // as long is one "plugged in just now", unless it was opened
constexpr ULONGLONG kWakingMs = 20'000;

std::wstring joined(const std::vector<std::wstring>& parts) {
    std::wstring s;
    for (const auto& p : parts) s += (s.empty() ? L"" : L", ") + p;
    return s;
}

std::wstring letters(const UsbDrive& d) {
    std::wstring s;
    for (const auto& v : d.volumes) s += (s.empty() ? L"" : L", ") + v.letter;
    return s;
}

// As in Explorer: "YEDEK (E:)", and the name of the device when it has no label.
std::wstring volume_title(const UsbDrive& d, const UsbVolume& v) { return (v.label.empty() ? d.name : v.label) + L" (" + v.letter + L")"; }
std::wstring drive_title(const UsbDrive& d) { return d.volumes.size() == 1 ? volume_title(d, d.volumes.front()) : d.name + L" (" + letters(d) + L")"; }

std::wstring volume_key(const UsbDrive& d, const UsbVolume& v) { return kUsbRow + d.id + (d.volumes.size() > 1 ? L"|" + v.letter : std::wstring()); }

std::wstring gigabytes(uint64_t bytes) {  // "14,9 GB", "953 MB"
    const bool gb = bytes >= 1'000'000'000;
    const uint64_t tenths = bytes / (gb ? 107'374'182 : 104'858);
    std::wstring s = std::to_wstring(tenths / 10);
    if (tenths < 1000 && tenths % 10) s += (language() == Lang::Tr ? L"," : L".") + std::to_wstring(tenths % 10);
    return s + (gb ? L" GB" : L" MB");
}

bool stands_on(const std::filesystem::path& path, const UsbDrive& d) {
    const std::wstring p = path.wstring();
    return p.size() >= 2 && std::any_of(d.volumes.begin(), d.volumes.end(), [&](const UsbVolume& v) { return std::towupper(p[0]) == std::towupper(v.letter[0]) && p[1] == L':'; });
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The drives as results

void App::look_for_usb(bool asked) {
    std::thread([target = hwnd_, asked] { post_owned(target, WM_KAMIL_USB, new UsbNews{list_usb_drives(), std::nullopt, asked}); }).detach();
}

void App::on_usb_list(std::vector<UsbDrive> drives) {
    auto same = [](const UsbDrive& a, const UsbDrive& b) {
        return a.id == b.id && std::equal(a.volumes.begin(), a.volumes.end(), b.volumes.begin(), b.volumes.end(), [](const UsbVolume& x, const UsbVolume& y) {
                   return x.letter == y.letter && x.label == y.label && x.size == y.size && x.free == y.free;
               });
    };
    const bool changed = !std::equal(drives.begin(), drives.end(), usb_drives_.begin(), usb_drives_.end(), same);
    const bool waking = woken_at_ && GetTickCount64() - woken_at_ < kWakingMs;
    for (const UsbDrive& d : drives)
        if (usb_listed_ && !waking && std::none_of(usb_drives_.begin(), usb_drives_.end(), [&](const UsbDrive& known) { return known.id == d.id; })) usb_new_[d.id] = GetTickCount64();
    std::erase_if(usb_new_, [&](const auto& n) { return std::none_of(drives.begin(), drives.end(), [&](const UsbDrive& d) { return d.id == n.first; }); });
    usb_listed_ = true;
    usb_drives_ = std::move(drives);
    if (!changed) return;
    log_line("[usb] " + std::to_string(usb_drives_.size()) + " drives");
    rebuild_items();
}

bool App::usb_is_new(const UsbDrive& drive) const {
    const auto n = usb_new_.find(drive.id);
    return n != usb_new_.end() && GetTickCount64() - n->second < kNewMs;
}

void App::usb_opened(const Item& item) {
    if (usb_new_.empty() || item.path.empty()) return;
    for (const UsbDrive& d : usb_drives_)
        if (stands_on(item.path, d)) usb_new_.erase(d.id);
}

const UsbDrive* App::usb_of(const Item& item) const {
    if (item.key.rfind(kUsbRow, 0) != 0) return nullptr;
    for (const UsbDrive& d : usb_drives_)
        for (const UsbVolume& v : d.volumes)
            if (item.key == volume_key(d, v)) return &d;
    return nullptr;
}

void App::add_usb_items(std::vector<Item>& items) const {
    for (const UsbDrive& d : usb_drives_)
        for (const UsbVolume& v : d.volumes) {
            Item it;
            it.kind = ItemKind::Folder;
            it.key = volume_key(d, v);
            it.title = volume_title(d, v);
            it.subtitle = (v.label.empty() ? std::wstring(loc(L"USB drive", L"USB sürücü")) : d.name) + (v.size ? L"  ·  " + gigabytes(v.size) : std::wstring());
            it.path = it.target = v.letter + L"\\";
            it.glyph = kGlyphUsb;  // not the drive's own icon: nothing is read from it for a row
            it.completion = it.path;
            it.keywords = L"usb bellek disk drive sürücü stick " + d.name;  // not "flash": that is for the boards
            it.prepare();
            items.push_back(std::move(it));
        }
}

// The empty list starts with a drive that was plugged in just now, until it is opened: Enter opens it.
void App::add_usb_hits(std::vector<Hit>& hits) const {
    if (usb_drives_.empty()) std::erase_if(hits, [](const Hit& h) { return h.item->key == kUsbCommand; });  // nothing to remove
    size_t at = 0;
    for (const Item& it : items_) {
        const UsbDrive* d = usb_of(it);
        if (!d || !usb_is_new(*d)) continue;
        std::erase_if(hits, [&](const Hit& h) { return h.item == &it; });
        hits.insert(hits.begin() + static_cast<std::ptrdiff_t>(std::min(at++, hits.size())), Hit{&it, 900'000, {}});
    }
    if (hits.size() > search_options_.limit) hits.resize(search_options_.limit);
}

size_t App::usb_hits_first(const std::vector<Hit>& hits, size_t from) const {
    size_t n = 0;
    while (from + n < hits.size()) {
        const UsbDrive* d = usb_of(*hits[from + n].item);
        if (!d || !usb_is_new(*d)) break;
        ++n;
    }
    return n;
}

// "usb" finds the drives and the command to remove them alike, and what was picked last time would come first: always the
// wrong one, as they take turns. So it goes by what is next: a drive that was plugged in just now is opened, then removed.
void App::order_usb_hits(std::vector<Hit>& hits) const {
    std::vector<size_t> places;
    std::vector<Hit> to_open, command, others;
    for (size_t i = 0; i < hits.size(); ++i) {
        const UsbDrive* d = usb_of(*hits[i].item);
        if (!d && hits[i].item->key != kUsbCommand) continue;
        places.push_back(i);
        (!d ? command : usb_is_new(*d) ? to_open : others).push_back(std::move(hits[i]));
    }
    size_t at = 0;
    for (auto* list : {&to_open, &command, &others}) {
        if (!command.empty()) std::sort(list->begin(), list->end(), [](const Hit& a, const Hit& b) { return a.item->path < b.item->path; });  // "usb": E:, F:
        for (Hit& h : *list) hits[places[at++]] = std::move(h);
    }
}

std::vector<Item> App::usb_actions(const Item& item) const {
    const UsbDrive* d = usb_of(item);
    std::vector<Item> list;
    list.push_back(make_action(L"dir-open", loc(L"Open in Explorer", L"Gezgin'de aç"), tools_.explorer, 0));
    list.push_back(make_action(L"usb-eject", loc(L"Safely remove", L"Güvenle çıkar"), {}, kGlyphUsb, d && d->volumes.size() > 1 ? fmt(loc(L"{} together", L"{} birlikte"), letters(*d)) : std::wstring()));
    list.push_back(make_action(L"file-terminal", loc(L"Open in terminal", L"Terminalde aç"), {}, kGlyphTerminal, item.path));
    if (!tools_.code.empty()) list.push_back(make_action(L"dir-code", loc(L"Open in VS Code", L"VS Code'da aç"), tools_.code, 0));
    list.push_back(make_action(L"file-copy", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, item.path));
    return list;
}

// ---------------------------------------------------------------------------------------------
// Removing one

void App::remove_usb() {
    if (usb_looking_ || !usb_leaving_.empty()) {
        launcher_.flash(usb_looking_ ? loc(L"Looking for USB drives…", L"USB sürücülere bakılıyor…") : loc(L"One is being removed already", L"Zaten biri çıkarılıyor"));
        return;
    }
    usb_looking_ = true;
    usb_asked_here_ = launcher_.visible();
    SetTimer(hwnd_, kTimerUsbSlow, kSlowLookMs, nullptr);  // a disk that sleeps has to wake up first
    look_for_usb(true);
}

void App::on_usb_slow() {
    KillTimer(hwnd_, kTimerUsbSlow);
    if (usb_looking_) {
        launcher_.flash(loc(L"Looking for USB drives…", L"USB sürücülere bakılıyor…"));
    } else if (!usb_leaving_.empty()) {
        ToastSpec card;
        card.topic = kWaitingCard;
        card.seconds = kWaitingCardSeconds;
        card.title = loc(L"Finishing what is being written…", L"Yazılanlar tamamlanıyor…");
        card.text = fmt(loc(L"{}: do not unplug it yet, Kamil tells you when.", L"{}: henüz çekme, bitince haber veririm."), drive_title(usb_leaving_.front()));
        notify(std::move(card));
    }
}

void App::on_usb(std::unique_ptr<UsbNews> news) {
    if (!news->result) {
        on_usb_list(std::move(news->drives));
        if (!news->asked) return;
        KillTimer(hwnd_, kTimerUsbSlow);
        usb_looking_ = false;
        if (usb_drives_.empty()) {
            const wchar_t* none = loc(L"No USB drive is plugged in", L"Takılı USB sürücü yok");
            if (launcher_.visible()) launcher_.flash(none, false);
            else notify(none, {}, Tray::Balloon::Info);
        } else if (usb_drives_.size() == 1) {
            launcher_.hide();
            eject_usb(usb_drives_);
        } else if (launcher_.visible() || !usb_asked_here_) {  // else: Esc meanwhile
            ask_which_usb();
        }
        return;
    }

    const UsbDrive drive = std::move(news->drives.front());
    const EjectResult& r = *news->result;
    toasts_.close_topic(kWaitingCard);  // this result takes its place
    if (!usb_leaving_.empty()) usb_leaving_.erase(usb_leaving_.begin());
    if (!usb_leaving_.empty()) {
        SetTimer(hwnd_, kTimerUsbSlow, kSlowEjectMs, nullptr);  // the next one
    } else {
        KillTimer(hwnd_, kTimerUsbSlow);
        if (std::exchange(usb_watches_off_, false)) {
            scan_files();
            watch_notes();
        }
    }
    const std::wstring name = drive_title(drive), failed = loc(L"The USB drive could not be removed", L"USB çıkarılamadı");
    ToastSpec card;
    switch (r.status) {
        case EjectResult::Status::Done: {
            std::vector<UsbDrive> left = usb_drives_;  // Windows says so too, a moment later
            std::erase_if(left, [&](const UsbDrive& d) { return d.id == drive.id; });
            on_usb_list(std::move(left));
            card.level = ToastSpec::Level::Success;
            card.title = loc(L"You can unplug the USB drive", L"USB'yi çekebilirsin");
            card.text = name;
            break;
        }
        case EjectResult::Status::Gone:
            look_for_usb(false);
            card.level = ToastSpec::Level::Info;
            card.title = loc(L"The USB drive is not plugged in any more", L"USB zaten takılı değil");
            card.text = name;
            break;
        case EjectResult::Status::InUse:
            card.level = ToastSpec::Level::Warning;
            card.title = loc(L"The USB drive is in use", L"USB kullanımda, çıkarılamadı");
            card.text = r.programs.empty() ? fmt(loc(L"Something is still open on {}. Close it, then try again.", L"{} üzerinde açık bir şey var. Kapatıp yeniden dene."), name)
                                           : fmt(loc(L"Open on {}: {}. Close it, then try again.", L"{} üzerinde açık: {}. Kapatıp yeniden dene."), name, joined(r.programs));
            card.buttons.push_back({loc(L"Try again", L"Yeniden dene"), [this, drive] { eject_usb({drive}); }});
            break;
        case EjectResult::Status::Denied:
            card.level = ToastSpec::Level::Error;
            card.title = failed;
            card.text = fmt(loc(L"{}: Windows does not allow it for this user.", L"{}: Windows bu kullanıcıya izin vermiyor."), name);
            break;
        case EjectResult::Status::Failed:
            card.level = ToastSpec::Level::Error;
            card.title = failed;
            card.text = fmt(loc(L"{}: try the USB icon next to the clock.", L"{}: saatin yanındaki USB simgesinden dene."), name);
            break;
    }
    log_line(L"[usb] " + letters(drive) + (r.status == EjectResult::Status::Done ? L" removed" : L" not removed: " + r.detail));
    notify(std::move(card));
}

void App::ask_which_usb() {
    std::vector<Item> list;
    for (size_t i = 0; i < usb_drives_.size(); ++i) {
        const UsbDrive& d = usb_drives_[i];
        const std::wstring title = drive_title(d);
        uint64_t size = 0, free = 0;
        for (const UsbVolume& v : d.volumes) size += v.size, free += v.free;
        std::wstring sub = title.rfind(d.name, 0) == 0 ? std::wstring() : d.name;
        if (size) sub += (sub.empty() ? L"" : L"  ·  ") + fmt(loc(L"{}, {} free", L"{}, {} boş"), gigabytes(size), gigabytes(free));
        list.push_back(make_action(kUsbAction + std::to_wstring(i), title, {}, kGlyphUsb, sub));
    }
    list.push_back(make_action(std::wstring(kUsbAction) + L"all", loc(L"Remove all of them", L"Hepsini çıkar"), {}, kGlyphUsb,
                               fmt(loc(L"{} drives", L"{} sürücü"), std::to_wstring(usb_drives_.size()))));
    Item parent;
    parent.kind = ItemKind::Command;
    parent.key = kUsbCommand;
    parent.target = L"usb";
    parent.title = loc(L"Safely remove USB drive", L"USB'yi güvenle çıkar");
    if (!launcher_.visible()) launcher_.show();
    launcher_.flash({});  // "Looking for…"
    launcher_.show_list(parent, std::move(list), loc(L"Which one?", L"Hangisi çıkarılsın?"));
}

void App::eject_usb(std::vector<UsbDrive> drives) {
    if (!usb_leaving_.empty()) return;
    // Kamil must not be what holds on to it: its own folder, the folders it watches there.
    std::erase_if(drives, [&](const UsbDrive& d) {
        if (!stands_on(paths_.exe, d)) return false;
        notify(loc(L"Kamil itself runs from this USB drive", L"Kamil bu USB'den çalışıyor"),
               fmt(loc(L"{}: quit Kamil first (Kamil: Quit), then unplug it.", L"{}: önce Kamil'i kapat (Kamil: Çıkış), sonra çek."), drive_title(d)), Tray::Balloon::Warning);
        return true;
    });
    if (drives.empty()) return;
    std::error_code ec;
    const auto here = std::filesystem::current_path(ec);
    for (const UsbDrive& d : drives) {
        if (stands_on(here, d)) std::filesystem::current_path(paths_.exe.parent_path(), ec);
        if (stands_on(notes_file_, d) || std::any_of(index_roots_.begin(), index_roots_.end(), [&](const auto& root) { return stands_on(root, d); })) usb_watches_off_ = true;
    }
    if (usb_watches_off_) {
        fs_watcher_.stop();
        notes_watcher_.stop();
    }
    usb_leaving_ = drives;
    SetTimer(hwnd_, kTimerUsbSlow, kSlowEjectMs, nullptr);
    std::thread([target = hwnd_, drives = std::move(drives), wait = usb_watches_off_] {
        if (wait) Sleep(400);  // the threads that watch close their folders on their own time
        for (const UsbDrive& d : drives) post_owned(target, WM_KAMIL_USB, new UsbNews{{d}, eject_usb_drive(d)});
    }).detach();
}

bool App::run_usb_action(const Item& parent, const std::wstring& action) {
    if (action == L"usb-eject") {
        const UsbDrive* d = usb_of(parent);
        launcher_.hide();
        if (d) eject_usb({*d});
        return true;
    }
    if (action.rfind(kUsbAction, 0) != 0) return false;
    launcher_.hide();
    const std::wstring which = action.substr(std::size(kUsbAction) - 1);
    if (which == L"all") {
        eject_usb(usb_drives_);
    } else if (const size_t i = std::wcstoul(which.c_str(), nullptr, 10); i < usb_drives_.size()) {
        eject_usb({usb_drives_[i]});
    }
    return true;
}

}  // namespace kamil
