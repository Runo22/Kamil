// Kamil over the window in which a program asks for a file ("Save As"): what is picked is where that window goes, and the
// empty list has what one usually wants there, first the folders that are open in Explorer. platform/file_dialog.h does it.

#include <algorithm>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr size_t kOpenFolders = 5, kEnough = 6;  // rows from Explorer; with fewer in the whole list the projects fill it up

bool is_place(const Item& item) { return !item.path.empty() && !item.code && (item.kind == ItemKind::Folder || item.kind == ItemKind::Repo || item.kind == ItemKind::File); }

// Kamil was opened from the tray: the taskbar is in front, and below it the window one comes from.
HWND below_the_taskbar() {
    for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        RECT r{};
        wchar_t cls[32]{};
        GetClassNameW(w, cls, 32);
        if (pid != GetCurrentProcessId() && IsWindowVisible(w) && !IsIconic(w) && GetWindowRect(w, &r) && !IsRectEmpty(&r) && !(GetWindowLongPtrW(w, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && std::wstring_view(cls) != L"Shell_TrayWnd") return w;
    }
    return nullptr;
}

}  // namespace

// Kamil opens: is there one in front?
void App::look_at_dialog() {
    const bool was = dialog_.has_value();
    dialog_ = file_dialog_of(foreground_before_ ? foreground_before_ : below_the_taskbar());
    dialog_folders_.clear();
    launcher_.set_chip(dialog_ ? dialog_->title : std::wstring(), loc(L"Folder, project or file…", L"Klasör, proje ya da dosya…"));
    if (!dialog_) {
        if (was) run_query(launcher_.query());
        return;
    }
    log_line(L"[dialog] " + window_exe_name(dialog_->window) + L": " + dialog_->title);
    run_query(launcher_.query());
    in_background([this, d = *dialog_]() -> std::function<void()> {
        std::vector<std::wstring> folders = explorer_folders();
        const std::wstring here = normalize_folder(dialog_place(d));  // it is there already
        std::erase_if(folders, [&](const std::wstring& f) { return normalize_folder(f) == here; });
        if (folders.empty()) return {};
        return [this, d, folders] {
            if (!dialog_ || dialog_->window != d.window) return;
            dialog_folders_ = folders;
            if (!launcher_.visible() || launcher_.in_action_panel() || !trim(std::wstring_view(launcher_.query())).empty()) return;
            const std::wstring keep = launcher_.moved_key();
            run_query(launcher_.query());
            launcher_.select_key(keep);
        };
    });
}

void App::leave_dialog() {
    if (!dialog_) return;
    dialog_.reset();
    dialog_folders_.clear();
    launcher_.set_chip({}, {});
    run_query(launcher_.query());
}

// The empty list: only what has a place, on top what is open in Explorer. Returns how many rows that are.
size_t App::add_dialog_hits(std::vector<Hit>& hits, std::vector<ListSection>& sections) {
    std::erase_if(hits, [&](const Hit& h) { return !is_place(*h.item) || (h.item->kind == ItemKind::File && dialog_->kind != FileDialog::Kind::Open); });
    dialog_rows_.clear();
    dialog_rows_.reserve(kOpenFolders + repos_.size());  // hits point into it
    std::vector<Hit> open;
    for (const std::wstring& f : dialog_folders_) {
        if (open.size() == kOpenFolders) break;
        const std::wstring key = normalize_folder(f);
        std::erase_if(hits, [&](const Hit& h) { return normalize_folder(h.item->path) == key; });
        dialog_rows_.push_back(make_file_item(f, true, true));
        dialog_rows_.back().prepare();
        open.push_back(Hit{&dialog_rows_.back(), 0, {}});
    }
    if (!open.empty()) sections.push_back({0, loc(L"Open in Explorer", L"Gezgin'de açık"), {}});
    hits.insert(hits.begin(), std::make_move_iterator(open.begin()), std::make_move_iterator(open.end()));
    return open.size();
}

// Too few of them yet: the projects.
void App::add_dialog_projects(std::vector<Hit>& hits, std::vector<ListSection>& sections) {
    if (hits.size() >= kEnough) return;
    const size_t first = hits.size();
    for (const Item& it : items_) {
        if (hits.size() >= first + kEnough) break;
        if (it.kind != ItemKind::Repo || std::any_of(hits.begin(), hits.end(), [&](const Hit& h) { return normalize_folder(h.item->path) == normalize_folder(it.path); })) continue;
        hits.push_back(Hit{&it, 0, {}});
    }
    if (hits.size() > first) sections.push_back({first, loc(L"Projects", L"Projeler"), {}});
}

// What a search finds, with what has a place first.
void App::order_for_dialog(std::vector<Hit>& hits) const {
    auto part = [&](const Hit& h) { return !is_place(*h.item) ? 2 : h.item->kind == ItemKind::File && dialog_->kind != FileDialog::Kind::Open ? 1 : 0; };
    std::stable_sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) { return part(a) < part(b); });
}

// "Buraya git", "Bu klasörü seç", "Klasörüne git", "Orada aç"; empty: that item has no place.
std::wstring App::dialog_action_name(const Item& item) const {
    if (!dialog_ || !is_place(item)) return {};
    const bool choose = dialog_->kind == FileDialog::Kind::Folder;
    if (item.kind != ItemKind::File) return choose ? loc(L"Choose this folder", L"Bu klasörü seç") : loc(L"Go there", L"Buraya git");
    if (dialog_->kind == FileDialog::Kind::Open) return loc(L"Open this file", L"Bu dosyayı aç");
    return choose ? loc(L"Choose its folder", L"Klasörünü seç") : loc(L"Go to its folder", L"Klasörüne git");
}

bool App::go_in_dialog(const Item& item, bool choose) {
    if (dialog_action_name(item).empty()) return false;
    const FileDialog d = *dialog_;
    const bool open = item.kind == ItemKind::File && d.kind == FileDialog::Kind::Open;
    const std::wstring path = item.kind == ItemKind::File && !open ? item.path.substr(0, item.path.find_last_of(L"\\/")) : item.path;
    launcher_.hide();
    SetForegroundWindow(d.window);
    in_background([this, d, path, open, choose] {
        return [this, d, path, a = open ? dialog_open(d, path) : dialog_go_to(d, path, choose)] { on_dialog_answer(d, path, a); };
    });
    return true;
}

void App::on_dialog_answer(const FileDialog& d, const std::wstring& path, DialogAnswer answer) {
    log_line(L"[dialog] " + d.title + L" -> " + path + (answer == DialogAnswer::Done ? L"" : answer == DialogAnswer::NotAllowed ? L": not allowed" : answer == DialogAnswer::Gone ? L": gone" : L": no reaction"));
    if (answer == DialogAnswer::Done || (answer == DialogAnswer::Gone && !IsWindow(d.window))) return;
    ToastSpec card;
    card.level = ToastSpec::Level::Warning;
    if (answer == DialogAnswer::Gone) {
        card.title = loc(L"The folder is not there any more", L"Klasör artık yok");
        card.text = path;
    } else {
        copy_to_clipboard(hwnd_, path);
        card.title = answer == DialogAnswer::NotAllowed ? loc(L"That window belongs to an administrator's program", L"O pencere yönetici olarak çalışan bir programın")
                                                        : loc(L"The window did not go there", L"Pencere o klasöre gitmedi");
        card.text = loc(L"The path is copied: paste it there with Ctrl+V.", L"Yol kopyalandı: oraya Ctrl+V ile yapıştır.");
    }
    notify(std::move(card));
}

}  // namespace kamil
