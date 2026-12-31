// "Safely remove USB drive": the only one at once, with several it asks which. What Windows shows as a small message in the
// corner, or as a dialog that does not say who is in the way, is a card here.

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
constexpr UINT kSlowLookMs = 350, kSlowEjectMs = 1500;

std::wstring joined(const std::vector<std::wstring>& parts) {
    std::wstring s;
    for (const auto& p : parts) s += (s.empty() ? L"" : L", ") + p;
    return s;
}

std::wstring drive_title(const UsbDrive& d) { return d.name + L" (" + joined(d.volumes) + L")"; }

std::wstring gigabytes(uint64_t bytes) {  // "14,9 GB", "953 MB"
    const bool gb = bytes >= 1'000'000'000;
    const uint64_t tenths = bytes / (gb ? 107'374'182 : 104'858);
    std::wstring s = std::to_wstring(tenths / 10);
    if (tenths < 1000 && tenths % 10) s += (language() == Lang::Tr ? L"," : L".") + std::to_wstring(tenths % 10);
    return s + (gb ? L" GB" : L" MB");
}

bool stands_on(const std::filesystem::path& path, const UsbDrive& d) {
    const std::wstring p = path.wstring();
    return p.size() >= 2 && std::any_of(d.volumes.begin(), d.volumes.end(), [&](const std::wstring& v) { return std::towupper(p[0]) == std::towupper(v[0]) && p[1] == L':'; });
}

}  // namespace

void App::remove_usb() {
    if (usb_looking_ || usb_left_) {
        launcher_.flash(usb_looking_ ? loc(L"Looking for USB drives…", L"USB sürücülere bakılıyor…") : loc(L"One is being removed already", L"Zaten biri çıkarılıyor"));
        return;
    }
    usb_looking_ = true;
    usb_asked_here_ = launcher_.visible();
    SetTimer(hwnd_, kTimerUsbSlow, kSlowLookMs, nullptr);  // a disk that sleeps has to wake up first
    std::thread([target = hwnd_] { post_owned(target, WM_KAMIL_USB, new UsbNews{list_usb_drives(), std::nullopt}); }).detach();
}

void App::on_usb_slow() {
    KillTimer(hwnd_, kTimerUsbSlow);
    if (usb_looking_)
        launcher_.flash(loc(L"Looking for USB drives…", L"USB sürücülere bakılıyor…"));
    else if (usb_left_)
        notify(loc(L"Finishing what is being written…", L"Yazılanlar tamamlanıyor…"), loc(L"Do not unplug the USB drive yet.", L"USB'yi henüz çekme, bitince haber veririm."), Tray::Balloon::Info);
}

void App::on_usb(std::unique_ptr<UsbNews> news) {
    if (!news->result) {
        KillTimer(hwnd_, kTimerUsbSlow);
        usb_looking_ = false;
        usb_drives_ = std::move(news->drives);
        log_line("[usb] " + std::to_string(usb_drives_.size()) + " drives");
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
    if (usb_left_ && --usb_left_ == 0) {
        KillTimer(hwnd_, kTimerUsbSlow);
        if (std::exchange(usb_watches_off_, false)) {
            scan_files();
            watch_notes();
        }
    }
    const std::wstring name = drive_title(drive), failed = loc(L"The USB drive could not be removed", L"USB çıkarılamadı");
    ToastSpec card;
    switch (r.status) {
        case EjectResult::Status::Done:
            card.level = ToastSpec::Level::Success;
            card.title = loc(L"You can unplug the USB drive", L"USB'yi çekebilirsin");
            card.text = name;
            break;
        case EjectResult::Status::Gone:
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
    log_line(L"[usb] " + joined(drive.volumes) + (r.status == EjectResult::Status::Done ? L" removed" : L" not removed: " + r.detail));
    notify(std::move(card));
}

void App::ask_which_usb() {
    std::vector<Item> list;
    for (size_t i = 0; i < usb_drives_.size(); ++i) {
        const UsbDrive& d = usb_drives_[i];
        const std::wstring space = d.size ? fmt(loc(L"{}, {} free", L"{}, {} boş"), gigabytes(d.size), gigabytes(d.free)) : std::wstring();
        list.push_back(make_action(kUsbAction + std::to_wstring(i), drive_title(d), {}, kGlyphUsb, d.label + (d.label.empty() || space.empty() ? L"" : L"  ·  ") + space));
    }
    list.push_back(make_action(std::wstring(kUsbAction) + L"all", loc(L"Remove all of them", L"Hepsini çıkar"), {}, kGlyphUsb,
                               fmt(loc(L"{} drives", L"{} sürücü"), std::to_wstring(usb_drives_.size()))));
    Item parent;
    parent.kind = ItemKind::Command;
    parent.key = L"kamil:usb";
    parent.target = L"usb";
    parent.title = loc(L"Safely remove USB drive", L"USB'yi güvenle çıkar");
    if (!launcher_.visible()) launcher_.show();
    launcher_.flash({});  // "Looking for…"
    launcher_.show_list(parent, std::move(list), loc(L"Which one?", L"Hangisi çıkarılsın?"));
}

void App::eject_usb(std::vector<UsbDrive> drives) {
    if (usb_left_) return;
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
    usb_left_ = drives.size();
    SetTimer(hwnd_, kTimerUsbSlow, kSlowEjectMs, nullptr);
    std::thread([target = hwnd_, drives = std::move(drives), wait = usb_watches_off_] {
        if (wait) Sleep(400);  // the threads that watch close their folders on their own time
        for (const UsbDrive& d : drives) post_owned(target, WM_KAMIL_USB, new UsbNews{{d}, eject_usb_drive(d)});
    }).detach();
}

bool App::run_usb_action(const std::wstring& action) {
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
