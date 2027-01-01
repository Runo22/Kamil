#include "app/app.h"

#include <commctrl.h>
#include <dbt.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <numeric>
#include <sstream>

#include "../res/resource.h"
#include "kamil_version.h"
#include "app/action_item.h"
#include "core/hotkey.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/help.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "core/units.h"
#include "platform/autostart.h"
#include "platform/install.h"
#include "platform/process.h"
#include "platform/system_theme.h"
#include "providers/path_programs.h"


namespace kamil {

namespace {

constexpr int kHotkeyId = 1;
constexpr int kSpellHotkeyId = 2;   // spell.hotkey
constexpr int kSpellGestureId = 3;  // spell.copy_gesture (posted by the keyboard hook)
constexpr int kNotesHotkeyId = 4;   // notes.hotkey

constexpr UINT_PTR kTimerReloadSettings = 1;
constexpr UINT_PTR kTimerSaveUsage = 2;
constexpr UINT_PTR kTimerRescanApps = 3;
constexpr UINT_PTR kTimerTray = 20;

constexpr UINT kRescanIntervalMs = 30 * 60 * 1000;
constexpr ULONGLONG kFullScanMs = 4 * 60 * 60 * 1000;  // of all searched folders, while they are watched

enum MenuId : UINT {
    IDM_SHOW = 100,
    IDM_SETTINGS_PAGE,
    IDM_ISSUES,
    IDM_JOBS,
    IDM_CANCEL_JOBS,
    IDM_EXIT,
};

// Built-in commands appear in the result list like any other item. Both languages' titles are
// searchable keywords, so "settings" and "ayarlar" find the same command.
struct BuiltinCommand {
    const wchar_t* id;
    const wchar_t* title_en;
    const wchar_t* title_tr;
    const wchar_t* sub_en;
    const wchar_t* sub_tr;
};

constexpr BuiltinCommand kCommands[] = {
    {L"settings-page", L"Kamil: Settings", L"Kamil: Ayarlar", L"Every setting with a switch or a choice; Ctrl+, opens it too",
     L"Her ayar bir anahtar ya da seçimle; Ctrl+, ile de açılır"},
    {L"notes", L"Kamil: Notes", L"Kamil: Notlar", L"Tasks and notes; Ctrl+N opens them too",
     L"Yapılacaklar ve bilgi notları; Ctrl+N ile de açılır"},
    {L"settings", L"Kamil: Edit settings.yaml", L"Kamil: settings.yaml'ı düzenle", L"Opens settings.yaml in the editor", L"settings.yaml dosyasını düzenleyicide açar"},
    {L"config-dir", L"Kamil: Open settings folder", L"Kamil: Ayar klasörünü aç", L"Settings, learning data and cache files",
     L"Ayar, öğrenme ve önbellek dosyalarının bulunduğu klasör"},
    {L"reload", L"Kamil: Reload settings", L"Kamil: Ayarları yeniden yükle", L"Reads settings.yaml again", L"settings.yaml dosyasını yeniden okur"},
    {L"rescan", L"Kamil: Rescan", L"Kamil: Yeniden tara", L"Apps, git repositories and files in the search folders",
     L"Uygulamalar, git depoları ve aranacak klasörlerdeki dosyalar"},
    {L"jobs", L"Kamil: VS jobs", L"Kamil: VS işleri", L"Running and queued Visual Studio jobs; cancel them here",
     L"Çalışan ve sırada bekleyen Visual Studio işleri; buradan iptal edilir"},
    {L"console", L"Kamil: Console", L"Kamil: Konsol", L"Output of programs run by Kamil and of Visual Studio builds; F8 jumps to errors",
     L"Kamil'in çalıştırdığı programların ve Visual Studio build'lerinin çıktısı; F8 hatalara gider"},
    {L"forget", L"Kamil: Forget what was learned", L"Kamil: Öğrenilenleri sıfırla", L"Clears frequently used items and search preferences",
     L"Sık kullanılanlar ve arama tercihleri silinir"},
    {L"vs-diagnose", L"Kamil: Test VS connection", L"Kamil: VS bağlantısını test et",
     L"Report: Visual Studio 2022/2026 instances, Output panes, CMake command names, administrator rights",
     L"Rapor: açık VS 2022/2026 örnekleri, Output bölmeleri, CMake komut adları, yönetici hakları"},
    {L"diagnostics", L"Kamil: Diagnostics", L"Kamil: Tanılama",
     L"Report: version, folders, index, search speed, Visual Studio, crash dumps", L"Rapor: sürüm, klasörler, indeks, arama hızı, Visual Studio, çökme dökümleri"},
    {L"log", L"Kamil: Open log", L"Kamil: Günlüğü aç", L"kamil.log: what Kamil did, especially with Visual Studio",
     L"kamil.log: Kamil'in yaptıkları, özellikle Visual Studio ile"},
    {L"inside", L"Search inside files", L"Dosyaların içinde ara", L"A text in the files of your projects; Ctrl+F on a project searches only there",
     L"Projelerinin dosyalarında bir metin; bir projedeyken Ctrl+F yalnız onda arar"},
    {L"left-out", L"Left out of searches", L"Aramalarda hariç tutulanlar", L"Folders and files that neither the search by name nor the one inside files shows",
     L"Ada göre aramada da dosya içinde aramada da görünmeyen klasör ve dosyalar"},
    {L"kill", L"Close a program", L"Program kapat", L"Lists what runs; or type: kill <name>", L"Çalışanları listeler; ya da yaz: kill <ad>"},
    {L"pc", L"This computer", L"Bu bilgisayar", L"Name, Windows, memory, disks, IP address; or type: pc", L"Ad, Windows, bellek, diskler, IP adresi; kısaca yaz: pc"},
    {L"lan", L"Find boards on the network", L"Ağdaki kartları bul", L"IP addresses of what is connected, what is new on top; or type: ip scan",
     L"Bağlı kart ve bilgisayarların IP'si, yeni takılan en üstte; kısaca yaz: ip tara"},
    {L"devices", L"Plugged-in devices", L"Takılı aygıtlar", L"USB devices and COM ports with VID and PID; or type: com", L"USB aygıtları ve COM portları, VID ve PID ile; kısaca yaz: com"},
    {L"usb", L"Safely remove USB drive", L"USB'yi güvenle çıkar", L"Removes the only one at once; asks when there are several",
     L"Takılı tek USB'yi hemen çıkarır; birden fazlaysa sorar"},
    {L"spell", L"Spell check", L"Yazım denetimi", L"Checks the copied text (English + Turkish)", L"Panodaki metni denetler (English + Türkçe)"},
    {L"help", L"Kamil: Help", L"Kamil: Yardım", L"A short page per feature, with settings.yaml examples to copy",
     L"Her özellik için kısa bir sayfa, kopyalanacak settings.yaml örnekleriyle"},
    {L"settings-example", L"Kamil: Settings examples", L"Kamil: Ayar örnekleri",
     L"Every setting with its explanation (settings.example.yaml, always up to date)", L"Her ayar açıklamasıyla (settings.example.yaml, her zaman güncel)"},
    {L"quit", L"Kamil: Quit", L"Kamil: Çıkış", L"Closes Kamil (the hotkey stops working)", L"Kamil'i kapatır (kısayol devre dışı kalır)"},
};

int64_t now_unix() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool write_if_changed(const std::filesystem::path& path, const std::string& content) {
    std::ifstream in(path, std::ios::binary);
    if (in) {
        std::ostringstream ss;
        ss << in.rdbuf();
        if (ss.str() == content) return true;
    }
    in.close();
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

std::wstring hotkey_display(const std::string& text) { return widen(text); }

std::wstring vs_title(const std::string& which) { return which == "vs2022" ? L"Visual Studio 2022" : L"Visual Studio 2026"; }

}  // namespace

App::App() : store_(builtin_schema()) {}

App::~App() = default;

// ---------------------------------------------------------------------------------------------
// Startup

HICON App::tray_icon() const {
    // Slate on a dark taskbar, ice blue on a light one ("Windows mode", not the apps' mode).
    return tray_icons_[read_system_theme().taskbar_dark ? 0 : 1];
}

int App::run(HINSTANCE instance, bool autostart, bool after_install, bool install_now) {
    instance_ = instance;
    paths_ = resolve_paths();
    set_language(system_language());  // until settings.yaml is read; also the language of a new settings.yaml
    log_open(paths_.cache_dir / "kamil.log");
    log_line("---- Kamil started");

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    if (!create_window()) return 1;
    if (FAILED(LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_KAMIL), LIM_SMALL, &icon_)))
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
    const int tray_ids[2] = {IDI_KAMIL, IDI_KAMIL_LIGHT};
    for (int i = 0; i < 2; ++i)
        if (FAILED(LoadIconMetric(instance_, MAKEINTRESOURCEW(tray_ids[i]), LIM_SMALL, &tray_icons_[i]))) tray_icons_[i] = icon_;
    if (!tray_.create(hwnd_, tray_icon(), L"Kamil")) SetTimer(hwnd_, kTimerTray, 2000, nullptr);
    report_crashes();

    executor_ = std::make_unique<Executor>();
    notes_thread_ = std::make_unique<Executor>();
    icon_loader_ = std::make_unique<IconLoader>(hwnd_);
    git_ = std::make_unique<GitService>(hwnd_);
    vs_ = std::make_unique<VsBridge>(hwnd_);
    project_state_.load(paths_.projects_file());
    {
        const HWND target = hwnd_;
        executor_->post([target] { post_owned(target, WM_KAMIL_TOOLS_READY, new Tools(discover_tools())); });
    }

    LauncherWindow::Callbacks cb;
    cb.query_changed = [this](const std::wstring& q) { run_query(q); };
    cb.activate = [this](const Item& item, LaunchMode mode) { on_activate(item, mode); };
    cb.need_icon = [this](const Item& item, uint32_t size) {
        std::wstring source = item.icon_source;
        if (source.empty()) source = item.kind == ItemKind::Command ? paths_.exe.wstring() : item.target;
        icon_loader_->request(item.icon_cache_key(), source, size);
    };
    cb.copy_item = [this](const Item& item) {
        const std::wstring text = copy_text(item);
        if (copy_to_clipboard(hwnd_, text)) launcher_.flash(fmt(loc(L"Copied: {}", L"Kopyalandı: {}"), text));
        else launcher_.flash(loc(L"Not copied: another program is using the clipboard", L"Kopyalanamadı: panoyu başka bir program kullanıyor"), false);
    };
    cb.actions_for = [this](const Item& item) {
        if (item.kind == ItemKind::Note) return note_actions(item);
        std::vector<Item> list = actions_for(item);
        if (const std::wstring go = dialog_action_name(item); !go.empty()) {
            if (dialog_->kind == FileDialog::Kind::Folder) list.insert(list.begin(), make_action(L"dialog-look", loc(L"Only go there", L"Yalnız oraya git"), {}, kGlyphFolder, loc(L"without choosing it", L"seçmeden")));
            list.insert(list.begin(), make_action(L"dialog-go", go, {}, kGlyphPlay, dialog_->title));
        }
        return list;
    };
    cb.run_action = [this](const Item& parent, const Item& action) { run_action(parent, action.target); };
    cb.own_list = [this](const Item& item) { return own_list(item); };
    cb.footer = [this](const Item* selected, const Item* parent) { return footer_for(selected, parent); };
    cb.quick_action = [this](const Item& item, wchar_t key) { return quick_action(item, key); };
    cb.command_hotkey = [this](uint32_t mods, uint32_t vk, const Item* selected) { return run_command_hotkey(mods, vk, selected); };
    cb.user_shortcuts = [this] {
        std::vector<std::pair<std::wstring, std::vector<std::wstring>>> out;
        for (const UserCommand& c : user_commands_) {
            if (!c.key) continue;
            std::vector<std::wstring> keys;
            const std::wstring text = widen(format_hotkey(*c.key));  // "Ctrl+Alt+B" -> Ctrl Alt B
            for (size_t start = 0; start <= text.size();) {
                const size_t plus = text.find(L'+', start + 1);  // "Ctrl++" keeps the last '+'
                keys.push_back(text.substr(start, plus == std::wstring::npos ? std::wstring::npos : plus - start));
                if (plus == std::wstring::npos) break;
                start = plus + 1;
            }
            out.emplace_back(c.name, std::move(keys));
        }
        return out;
    };
    cb.step_into = [this](const Item& item, const std::wstring& query) { return step_into(item, query); };
    cb.row_info = [this](const Item& item) { return row_info(item); };
    cb.group_actions = [this](const Item& parent, std::vector<Item>& actions) {
        if (parent.kind == ItemKind::Note) return note_action_sections(actions);
        std::wstring preset;  // "Project · x64-debug": said once instead of on every row
        if (parent.kind == ItemKind::Repo)
            if (auto it = projects_.find(parent.path); it != projects_.end() && it->second.active()) preset = it->second.preset_name();
        return group_actions(actions, preset);
    };
    cb.action_keys = [this](const Item& parent, const Item& action) { return action_keys(parent, action); };
    cb.preview = [this](const Item& item) { return preview_for(item); };
    cb.preview_toggled = [this](bool on) { save_ui_state(on); };
    cb.setting_changed = [this](const SettingRow& row) { change_setting(row); };
    cb.setting_reset = [this](const std::string& key) { write_setting(key, std::nullopt); };
    cb.setting_open = [this](const std::string& key) { open_setting_in_file(key); };
    cb.open_settings = [this] { open_settings(); };
    cb.setting_error_seen = [this](const std::string& key) { setting_errors_.erase(key); };
    cb.settings_closed = [this] {
        setting_errors_.clear();
        settings_undo_.clear();
    };
    cb.setting_undo = [this] { undo_setting(); };
    cb.open_notes = [this](NoteTab tab) { launcher_.show_notes(tab); };
    cb.note_add = [this](const NoteDraft& draft, bool info, const std::wstring& body, bool stay, bool page) { on_note_add(draft, info, body, stay, page); };
    cb.note_edited = [this](const Note& note) { on_note_edited(note); };
    cb.note_action = [this](uint64_t id, const std::wstring& action) { note_action(id, action); };
    cb.note_dropped = [this](uint64_t id, uint64_t other, bool after, bool dragged) { on_note_dropped(id, other, after, dragged); };
    cb.note_undo = [this] { undo_notes(); };
    cb.note_kind = [this](bool info) {
        quick_info_ = info;
        run_query(launcher_.query());
    };
    cb.scope = [this](ScopeAction action, const Item* selected) { on_scope(action, selected); };
    cb.hidden = [this] { on_hidden(); };
    cb.chip_closed = [this] { leave_dialog(); };
    cb.run_command = [this](const std::wstring& id) {  // the ⚙ menu: as the same command from the list
        if (id == L"settings-page") {
            open_settings();
            return;
        }
        if (id == L"notes") {
            launcher_.show_notes(NoteTab::Tasks);
            return;
        }
        launcher_.hide();  // an editor, the console or the log opens in front
        run_command(id);
    };
    if (!launcher_.create(instance_, std::move(cb))) {
        MessageBoxW(nullptr, loc(L"The search window could not be created (Direct2D/DirectComposition).",
                                 L"Arama penceresi oluşturulamadı (Direct2D/DirectComposition)."),
                    L"Kamil", MB_ICONERROR);
        return 1;
    }
    launcher_.set_version_text(L"Kamil " + widen(KAMIL_VERSION) + (std::string_view(KAMIL_COMMIT).empty() ? L"" : L" (" + widen(KAMIL_COMMIT) + L")"));

    create_console();
    usage_.load(paths_.usage_file());
    load_last_project();
    load_ui_state();
    apps_ = AppsProvider::load_cache(paths_.apps_cache_file());

    std::error_code settings_ec;
    const bool existing_user = std::filesystem::exists(paths_.settings_file(), settings_ec);
    ensure_config_files();
    refresh_install_offer();  // before the first rebuild_items (reload_settings)
    reload_settings(true);
    announce_update(existing_user);

    watcher_.start(paths_.config_dir, {L"settings.yaml"}, hwnd_);
    apps_provider_.scan_async(hwnd_);
    look_for_usb(false);
    look_at_network();
    look_at_environment();
    SetTimer(hwnd_, kTimerRescanApps, kRescanIntervalMs, nullptr);

    if (after_install) {
        remove_install_leftovers(paths_.exe);
        notify(fmt(loc(L"Kamil {} installed", L"Kamil {} kuruldu"), widen(KAMIL_VERSION)),
               fmt(loc(L"Running from {}. Press {} to open it.", L"{} konumundan çalışıyor. Açmak için {} tuşlarına basın."),
                   paths_.exe.parent_path().wstring(), hotkey_display(hotkey_text_)),
               Tray::Balloon::Info);
    } else if (install_now && install_offer_) {
        run_install();
    } else if (install_now) {  // the installed one is as new as this one: only an older copy was running
        show_launcher();
    } else if (!autostart && hotkey_ok_ && !crashed_last_time_)
        notify(loc(L"Kamil is running", L"Kamil çalışıyor"),
               fmt(loc(L"Press {} to open it.", L"Açmak için {} tuşlarına basın."), hotkey_display(hotkey_text_)), Tray::Balloon::Info);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (usage_.dirty()) usage_.save(paths_.usage_file());
    UnregisterHotKey(hwnd_, kHotkeyId);
    UnregisterHotKey(hwnd_, kSpellHotkeyId);
    UnregisterHotKey(hwnd_, kNotesHotkeyId);
    hook_main_.clear();
    hook_spell_.clear();
    hook_notes_.clear();
    spell_gesture_ = CopyGestureMode::Off;
    update_key_hook();
    watcher_.stop();
    notes_watcher_.stop();
    widget_.destroy();
    tray_.destroy();
    if (file_scan_) *file_scan_ = true;
    stop_disk_search();
    stop_inside();
    stop_lan();
    save_ignore();
    if (warm_.joinable()) {
        warm_cancel_ = true;
        warm_.join();
    }
    fs_watcher_.stop();
    console_.destroy();
    vs_.reset();
    git_.reset();
    icon_loader_.reset();
    executor_.reset();
    notes_thread_.reset();  // finishes what it has
    flush_notes();
    launcher_.destroy();
    return 0;
}

bool App::create_window() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::wndproc;
    wc.hInstance = instance_;
    wc.lpszClassName = kAppWindowClass;
    if (!RegisterClassExW(&wc)) return false;
    // A hidden top-level window (not message-only) so that it receives TaskbarCreated and
    // WM_SETTINGCHANGE broadcasts.
    hwnd_ = CreateWindowExW(0, kAppWindowClass, L"Kamil", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, instance_, this);
    if (!hwnd_) return false;
    AddClipboardFormatListener(hwnd_);  // WM_CLIPBOARDUPDATE: when a path was copied
    // A laptop with "modern standby" says only to those who ask that it has woken up.
    resume_notice_ = RegisterSuspendResumeNotification(hwnd_, DEVICE_NOTIFY_WINDOW_HANDLE);
    return true;
}

LRESULT CALLBACK App::wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        static_cast<App*>(cs->lpCreateParams)->hwnd_ = hwnd;
    }
    auto* self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------------------------
// Settings

void App::ensure_config_files() {
    const auto& schema = builtin_schema();
    std::error_code ec;
    if (!std::filesystem::exists(paths_.settings_file(), ec)) {
        std::ofstream out(paths_.settings_file(), std::ios::binary);
        const std::string yaml = generate_default_yaml(schema, "./schema/settings.json");
        out.write(yaml.data(), static_cast<std::streamsize>(yaml.size()));
    }
    // Always refresh the JSON Schema so editor completion matches this Kamil version.
    write_if_changed(paths_.schema_file(), generate_json_schema(schema));
    // Every setting with its explanation and examples, for this version: settings.yaml itself is
    // the user's and is never rewritten, so new settings only show up here (and in Kamil: Help).
    write_if_changed(paths_.config_dir / "settings.example.yaml", generate_default_yaml(schema, "./schema/settings.json"));
}

void App::announce_update(bool existing_user) {
    // Once per new build: settings.yaml of an existing user does not get the new settings, so
    // point to where they are described.
    std::string current = std::string(KAMIL_VERSION) + " " + KAMIL_COMMIT;
    const auto file = paths_.config_dir / "last-version.txt";
    std::string previous;
    {
        std::ifstream in(file, std::ios::binary);
        std::getline(in, previous);
    }
    if (trim(std::string_view(previous)) == trim(std::string_view(current))) return;
    std::ofstream(file, std::ios::binary | std::ios::trunc) << current << "\n";
    if (!existing_user) return;  // a new user gets the full settings.yaml anyway
    notify(loc(L"Kamil was updated", L"Kamil güncellendi"),
           loc(L"What each feature does, with settings examples: ⚙ → Help page (or Kamil: Help).",
               L"Özellikler ve ayar örnekleri: ⚙ → Yardım sayfası (ya da Kamil: Yardım)."),
           Tray::Balloon::Info);
}

void App::load_ui_state() {
    std::ifstream in(paths_.ui_state_file(), std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() == 11 && line.compare(0, 8, "preview\t") == 0 && line[9] == '\t') {
            saved_preview_on_ = line[8] == '1';
            saved_preview_setting_ = line[10] == '1';
        } else if (line.compare(0, 7, "widget\t") == 0) {
            WidgetSpot w;
            std::istringstream values(line.substr(7));
            if (values >> w.x >> w.y >> w.width >> w.rows) {
                w.set = true;
                widget_spot_ = w;
            }
        } else if (line.compare(0, 3, "ip\t") == 0) {  // "ip<TAB>{GUID}<TAB>192.168.1.10/24 gw=192.168.1.1", newest first
            const size_t tab = line.find('\t', 3);
            const auto setup = tab == std::string::npos ? std::nullopt : parse_ip_setup(std::string_view(line).substr(tab + 1));
            if (setup && !setup->automatic) ip_used_[widen(line.substr(3, tab - 3))].push_back(*setup);
        } else if (line.compare(0, 4, "lan\t") == 0) {
            lan_memory_.read(std::string_view(line).substr(4));
        } else if (line.compare(0, 7, "ignore\t") == 0) {  // switched off, newest first; what counts is in settings.yaml
            if (const std::wstring p = clean_ignore_pattern(widen(std::string_view(line).substr(7))); !p.empty()) ignore_off_.push_back(p);
        } else if (line.compare(0, 5, "find\t") == 0) {
            const size_t tab = line.find('\t', 5);
            if (tab != std::string::npos) finds_.push_back({line.compare(5, tab - 5, "*") == 0 ? std::wstring() : widen(line.substr(5, tab - 5)), widen(line.substr(tab + 1))});
        } else if (line.compare(0, 7, "inside\t") == 0) {
            inside_case_ = line.find("case") != std::string::npos;
            inside_word_ = line.find("word") != std::string::npos;
        } else if (line.compare(0, 7, "remote\t") == 0) {  // "remote<TAB>host<TAB>tv|rdp|folder": the way used last
            const size_t tab = line.find('\t', 7);
            if (tab == std::string::npos) continue;
            const std::string way = line.substr(tab + 1);
            const std::wstring host = widen(line.substr(7, tab - 7));
            if (host.empty()) continue;
            if (way == "tv") remote_last_[host] = RemoteVia::TeamViewer;
            else if (way == "rdp") remote_last_[host] = RemoteVia::Rdp;
            else if (way == "folder") remote_last_[host] = RemoteVia::Folder;
        }
    }
}

void App::save_ui_state(bool preview_on) {
    saved_preview_on_ = preview_on;
    saved_preview_setting_ = store_.current()->get_bool(keys::kPreview);
    write_ui_state();
}

void App::write_ui_state() {
    std::string text;
    if (saved_preview_on_ >= 0)
        text += std::string("preview\t") + (saved_preview_on_ == 1 ? '1' : '0') + '\t' + (saved_preview_setting_ == 1 ? '1' : '0') + '\n';
    if (widget_spot_.set)
        text += "widget\t" + std::to_string(widget_spot_.x) + '\t' + std::to_string(widget_spot_.y) + '\t' + std::to_string(widget_spot_.width) + '\t' +
                std::to_string(widget_spot_.rows) + '\n';
    for (const auto& [host, via] : remote_last_)
        text += "remote\t" + narrow(host) + '\t' + (via == RemoteVia::Rdp ? "rdp" : via == RemoteVia::Folder ? "folder" : "tv") + '\n';
    for (const auto& [adapter, setups] : ip_used_)
        for (const IpSetup& s : setups) text += "ip\t" + narrow(adapter) + '\t' + ip_setup_text(s) + '\n';
    for (const std::string& l : lan_memory_.lines()) text += "lan\t" + l + '\n';
    for (const std::wstring& p : ignore_off_) text += "ignore\t" + narrow(p) + '\n';
    for (const Find& f : finds_) text += "find\t" + (f.root.empty() ? std::string("*") : narrow(f.root)) + '\t' + narrow(f.text) + '\n';
    if (inside_case_ || inside_word_) text += std::string("inside\t") + (inside_case_ ? "case " : "") + (inside_word_ ? "word" : "") + '\n';
    executor_->post([text = std::move(text), file = paths_.ui_state_file()] {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        auto tmp = file;
        tmp += L".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out << text;
            if (!out) return;
        }
        std::filesystem::rename(tmp, file, ec);
    });
}

void App::reload_settings(bool initial) {
    // The settings page writes the file itself: while that write is on its way, its change
    // notification will bring us back here; a file that equals what was written is no news.
    if (!initial && settings_writes_->load() > 0) {  // look again once it is written
        SetTimer(hwnd_, kTimerReloadSettings, 200, nullptr);
        return;
    }
    std::string text;
    {
        std::ifstream in(paths_.settings_file(), std::ios::binary);
        if (in) {
            std::ostringstream ss;
            ss << in.rdbuf();
            text = ss.str();
        }
    }
    if (!initial && text == settings_text_) return;
    settings_text_ = text;
    settings_undo_.clear();  // edited elsewhere: putting an older text back would lose that edit
    std::string_view body = text;
    if (body.substr(0, 3) == "\xEF\xBB\xBF") body.remove_prefix(3);  // UTF-8 BOM (Notepad)
    const auto before = store_.current();
    LoadResult r = load_settings_text(store_.schema(), body, "settings.yaml");
    // Its problems are told in the language the file itself asks for, also the first time it is read.
    if (const Lang asked = r.parse_failed ? language() : parse_language(r.settings->get_string(keys::kLanguage));
        asked != language() && !r.diagnostics.empty()) {
        const Lang now_used = language();  // apply_settings() has to notice the change
        set_language(asked);
        r = load_settings_text(store_.schema(), body, "settings.yaml");
        set_language(now_used);
    }
    if (!r.parse_failed) store_.replace(r.settings);
    else r.settings = store_.current();
    diagnostics_ = r.diagnostics;
    const auto now = store_.current();
    std::vector<std::string> changed = initial ? std::vector<std::string>{} : now->diff(*before);
    if (initial || !changed.empty()) apply_settings(*now, changed, initial);
    report(r);
    if (launcher_.in_settings()) launcher_.update_settings(settings_page());
}

void App::report(const LoadResult& r) {
    if (r.diagnostics.empty()) return;
    size_t errors = 0;
    for (const auto& d : r.diagnostics) errors += d.severity == Diagnostic::Severity::Error;
    const Diagnostic& first = r.diagnostics.front();
    std::wstring text = widen(first.to_string());
    if (r.diagnostics.size() > 1) text += fmt(loc(L"\n(+{} more)", L"\n(+{} sorun daha)"), std::to_wstring(r.diagnostics.size() - 1));
    for (const auto& d : r.diagnostics) log_line("[settings] " + d.to_string());
    if (r.parse_failed) {
        notify(loc(L"settings.yaml could not be read", L"settings.yaml okunamadı"),
               text + loc(L"\nThe previous settings stay in use.", L"\nÖnceki ayarlar kullanılıyor."), Tray::Balloon::Error);
    } else if (errors) {
        notify(loc(L"Settings error", L"Ayar hatası"), text + loc(L"\nInvalid values were reset to their defaults.", L"\nHatalı değerler varsayılana döndü."),
               Tray::Balloon::Warning);
    } else {
        notify(loc(L"Settings warning", L"Ayar uyarısı"), text, Tray::Balloon::Info);
    }
}

void App::apply_settings(const Settings& s, const std::vector<std::string>& changed, bool initial) {
    auto touched = [&](std::string_view prefix) {
        if (initial) return true;
        for (const auto& k : changed)
            if (k.compare(0, prefix.size(), prefix) == 0) return true;
        return false;
    };

    const Lang lang = parse_language(s.get_string(keys::kLanguage));
    const bool language_changed = lang != language();
    set_language(lang);
    if (touched(keys::kHotkey)) register_hotkey(s.get_string(keys::kHotkey));
    if (touched(keys::kCommands) || touched(keys::kHotkey)) load_user_commands(s);
    if (touched(keys::kSpellHotkey) || touched(keys::kHotkey)) register_spell_hotkey(s.get_string(keys::kSpellHotkey));
    if (touched(keys::kNotesHotkey) || touched(keys::kHotkey)) register_notes_hotkey(s.get_string(keys::kNotesHotkey));
    if (touched(keys::kSpellGesture) || touched(keys::kSpellGestureExclude)) {
        spell_gesture_ = parse_copy_gesture(s.get_string(keys::kSpellGesture)).value_or(CopyGestureMode::Both);
        gesture_exclude_.clear();
        for (const auto& g : s.get_list(keys::kSpellGestureExclude)) gesture_exclude_.push_back(fold(widen(g)));
        update_key_hook();
    }
    // The installed copy when there is one: a build run from its build folder does not take over.
    if (touched(keys::kStartWithWindows) && !paths_.portable)
        executor_->post([on = s.get_bool(keys::kStartWithWindows), exe = autostart_exe()] { set_autostart(on, exe); });

    LauncherStyle style;
    style.width = static_cast<int>(s.get_int(keys::kWidth));
    style.max_rows = static_cast<int>(s.get_int(keys::kMaxRows));
    style.font_size = static_cast<int>(s.get_int(keys::kFontSize));
    style.position = static_cast<int>(s.get_int(keys::kPosition));
    style.animations = s.get_bool(keys::kAnimations);
    toasts_.set_animations(style.animations);
    style.remember_query = s.get_bool(keys::kRememberQuery);
    style.hide_on_focus_loss = s.get_bool(keys::kHideOnFocusLoss);
    style.theme = s.get_string(keys::kTheme);
    style.accent = s.get_string(keys::kAccent);
    style.footer = s.get_bool(keys::kFooter);
    style.preview = s.get_bool(keys::kPreview);
    launcher_.apply_style(style);
    if (initial && saved_preview_on_ >= 0 && saved_preview_setting_ == int(style.preview)) launcher_.set_preview(saved_preview_on_ == 1);
    if (touched("appearance")) update_console_theme();

    search_options_.limit = static_cast<size_t>(s.get_int(keys::kMaxResults));
    search_options_.frequent_when_empty = s.get_bool(keys::kShowFrequent);
    search_options_.learning = s.get_bool(keys::kLearning);
    search_options_.aliases.clear();
    for (const auto& obj : s.get_objects(keys::kAliases)) {
        const Value* a = obj.find("alias");
        const Value* t = obj.find("target");
        if (a && t) search_options_.aliases.push_back({fold(trim(std::wstring_view(widen(a->as_string())))),
                                                       fold(trim(std::wstring_view(widen(t->as_string()))))});
    }
    for (const auto& c : user_commands_)  // a command's keyword works like an alias for its name
        if (!c.keyword.empty()) search_options_.aliases.push_back({fold(trim(std::wstring_view(c.keyword))), fold(c.name)});
    bookmarks_ = parse_bookmarks(s.get_objects(keys::kBookmarks), expand_env(L"%USERPROFILE%"), expand_env);
    for (const auto& b : bookmarks_)  // so does a bookmark's keyword
        if (!b.keyword_folded.empty()) search_options_.aliases.push_back({b.keyword_folded, fold(b.name)});
    if (initial || touched(keys::kBookmarks)) check_bookmarks(!initial);
    load_workspaces(s, !initial && touched(keys::kWorkspaces));
    for (const auto& w : workspaces_)  // and a workspace's
        if (!w.keyword_folded.empty()) search_options_.aliases.push_back({w.keyword_folded, fold(w.name)});
    load_remote(s, !initial && touched("remote"));
    for (const auto& d : remote_)  // and a remote device's
        if (!d.keyword_folded.empty()) search_options_.aliases.push_back({d.keyword_folded, fold(d.name)});
    for (const auto& k : s.get_list(keys::kSpellKeywords)) {  // and Spell check's
        const std::wstring keyword = fold(trim(std::wstring_view(widen(k))));
        if (!keyword.empty()) search_options_.aliases.push_back({keyword, fold(std::wstring_view(loc(L"Spell check", L"Yazım denetimi")))});
    }
    if (initial || touched(keys::kConan)) scan_conan();
    if (!initial && touched("spell") && spell_) {
        rebuild_spell_session();
        if (spell_window_.visible()) spell_window_.set_chips(spell_chips());
    }
    search_options_.folder_boosts.clear();
    for (const auto& obj : s.get_objects(keys::kFolderPriority)) {
        const Value* p = obj.find("path");
        const Value* prio = obj.find("priority");
        if (!p || !prio) continue;
        const std::wstring raw = widen(p->as_string());
        std::wstring expanded(32768, L'\0');
        const DWORD n = ExpandEnvironmentStringsW(raw.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
        expanded.resize(n > 0 && n <= expanded.size() ? n - 1 : 0);
        search_options_.folder_boosts.push_back({normalize_folder(expanded.empty() ? raw : expanded), static_cast<int>(prio->as_int())});
    }
    for (const auto& obj : s.get_objects(keys::kSearchFolders)) {
        const Value* p = obj.find("path");
        const Value* prio = obj.find("priority");
        if (p && prio && prio->as_int() != 0)
            search_options_.folder_boosts.push_back({normalize_folder(expand_env(widen(p->as_string()))), static_cast<int>(prio->as_int())});
    }
    if (initial || touched(keys::kSearchFolders) || touched(keys::kFolderPriority) || touched(keys::kExcludeDirs) || touched(keys::kLastDirs) ||
        touched(keys::kMaxFiles) || touched(keys::kProjectFiles) || touched(keys::kProjectRoots) || touched(keys::kScanDepth) ||
        touched(keys::kScanExclude) || touched(keys::kHomeFolder))
        scan_files();
    if (initial || touched(keys::kPathPrograms)) scan_programs();
    usage_.set_half_life_days(static_cast<double>(s.get_int(keys::kLearningHalfLife)) / 86'400'000.0);

    exclude_patterns_.clear();
    for (const auto& g : s.get_list(keys::kExcludeApps)) exclude_patterns_.push_back(fold(widen(g)));
    bring_running_patterns_.clear();
    for (const auto& g : s.get_list(keys::kBringRunning)) bring_running_patterns_.push_back(fold(widen(g)));
    if (git_) git_->configure(tools_.git, s.get_bool(keys::kGitStatus));
    if (touched(keys::kProjectRoots) || touched(keys::kScanDepth) || touched(keys::kScanExclude)) scan_repos();
    if (!initial && touched(keys::kDevenvPath)) {
        const HWND target = hwnd_;
        const std::wstring devenv = expand_env(widen(s.get_string(keys::kDevenvPath)));
        executor_->post([target, devenv] { post_owned(target, WM_KAMIL_TOOLS_READY, new Tools(discover_tools(devenv))); });
    }
    if (language_changed) {
        invalidate_project({});
        if (hotkey_ok_) tray_.set_tooltip(L"Kamil — " + hotkey_display(hotkey_text_));
        else register_hotkey(s.get_string(keys::kHotkey));  // re-sends its message in the new language
    }
    if (touched("notes") || touched("appearance") || language_changed) load_notes_settings(s, initial);
    if (touched(keys::kIgnore) || touched(keys::kGitignore)) load_ignore(s);
    rebuild_items();
}

bool App::update_key_hook() {
    std::vector<KeyHook::Binding> bindings = hook_main_;
    bindings.insert(bindings.end(), hook_spell_.begin(), hook_spell_.end());
    bindings.insert(bindings.end(), hook_notes_.begin(), hook_notes_.end());
    KeyHook::Copy copy;
    copy.mode = spell_gesture_;
    copy.id = kSpellGestureId;
    copy.allowed = [exclude = gesture_exclude_] { return gesture_allowed(GetForegroundWindow(), exclude); };
    const bool ok = key_hook_.set(std::move(bindings), std::move(copy), hwnd_);
    if (!ok) log_line("[hotkey] keyboard hook could not be installed");
    return ok;
}

void App::register_hotkey(const std::string& text) {
    UnregisterHotKey(hwnd_, kHotkeyId);
    hotkey_ok_ = false;
    hotkey_text_ = text;
    hook_main_.clear();
    const auto hk = parse_hotkey(text);
    if (!hk) {  // already reported by validation
        update_key_hook();
        return;
    }
    // Win+...: Windows owns most of these (Win+Space = keyboard layout), so they are taken over
    // with the keyboard hook instead of RegisterHotKey.
    const bool via_hook = (hk->mods & kModWin) != 0;
    bool ok = false;
    if (via_hook) {
        hook_main_.push_back({hk->mods, hk->vk, static_cast<WPARAM>(kHotkeyId)});
        ok = update_key_hook();
    } else {
        update_key_hook();  // drops a previous Win+... binding
        ok = RegisterHotKey(hwnd_, kHotkeyId, hk->mods | MOD_NOREPEAT, hk->vk) != FALSE;
    }
    if (ok) {
        hotkey_ok_ = true;
        tray_.set_tooltip(L"Kamil — " + hotkey_display(text));
        return;
    }
    log_line("[app] hotkey " + text + " is taken");
    tray_.set_tooltip(loc(L"Kamil — hotkey unavailable", L"Kamil — kısayol kullanılamıyor"));
    notify(loc(L"Hotkey could not be registered", L"Kısayol kaydedilemedi"),
           fmt(loc(L"{} is used by another application (e.g. PowerToys Run).\nChange it in the tray menu: Settings… → Hotkey.",
                   L"{} başka bir uygulama tarafından kullanılıyor (ör. PowerToys Run).\nTray menüsünden değiştirin: Ayarlar… → Ana kısayol."),
               hotkey_display(text)),
           Tray::Balloon::Error);
}

void App::register_spell_hotkey(const std::string& text) {
    UnregisterHotKey(hwnd_, kSpellHotkeyId);
    hook_spell_.clear();
    spell_hotkey_ok_ = false;
    spell_hotkey_text_ = text;
    const auto hk = text.empty() ? std::nullopt : parse_hotkey(text);
    const auto main = parse_hotkey(hotkey_text_);
    if (hk && main && *hk == *main) {
        log_line("[spell] spell.hotkey is the same as general.hotkey, ignored");
        notify(loc(L"Spell check hotkey", L"Yazım denetimi kısayolu"),
               fmt(loc(L"{} already opens Kamil (general.hotkey): choose another spell.hotkey.",
                       L"{} zaten Kamil'i açıyor (general.hotkey): spell.hotkey için başka bir kısayol seç."),
                   hotkey_display(text)),
               Tray::Balloon::Warning);
        update_key_hook();
        return;
    }
    if (!hk) {  // none, or already reported by validation
        update_key_hook();
        return;
    }
    bool ok = false;
    if (hk->mods & kModWin) {
        hook_spell_.push_back({hk->mods, hk->vk, static_cast<WPARAM>(kSpellHotkeyId)});
        ok = update_key_hook();
    } else {
        update_key_hook();
        ok = RegisterHotKey(hwnd_, kSpellHotkeyId, hk->mods | MOD_NOREPEAT, hk->vk) != FALSE;
    }
    if (ok) {
        spell_hotkey_ok_ = true;
        return;
    }
    log_line("[spell] hotkey " + text + " is taken");
    notify(loc(L"Hotkey could not be registered", L"Kısayol kaydedilemedi"),
           fmt(loc(L"{} (spell.hotkey) is used by another application.", L"{} (spell.hotkey) başka bir uygulama tarafından kullanılıyor."),
               hotkey_display(text)),
           Tray::Balloon::Error);
}

// notes.hotkey: Kamil opens with "not " typed.
void App::register_notes_hotkey(const std::string& text) {
    UnregisterHotKey(hwnd_, kNotesHotkeyId);
    hook_notes_.clear();
    notes_hotkey_text_ = text;
    notes_hotkey_ok_ = false;
    const auto hk = text.empty() ? std::nullopt : parse_hotkey(text);
    const auto main = parse_hotkey(hotkey_text_), spell = spell_hotkey_text_.empty() ? std::nullopt : parse_hotkey(spell_hotkey_text_);
    const bool taken = hk && ((main && *hk == *main) || (spell && *hk == *spell));
    if (hk && !taken && (hk->mods & kModWin)) {
        hook_notes_.push_back({hk->mods, hk->vk, static_cast<WPARAM>(kNotesHotkeyId)});
        notes_hotkey_ok_ = update_key_hook();
    } else {
        update_key_hook();
        if (hk && !taken) notes_hotkey_ok_ = RegisterHotKey(hwnd_, kNotesHotkeyId, hk->mods | MOD_NOREPEAT, hk->vk) != FALSE;
    }
    if (!hk || notes_hotkey_ok_) return;
    log_line("[notes] hotkey " + text + " is taken");
    notify(loc(L"Hotkey could not be registered", L"Kısayol kaydedilemedi"),
           fmt(taken ? loc(L"{} (notes.hotkey) is another hotkey of Kamil already.", L"{} (notes.hotkey) Kamil'in başka bir kısayolu.")
                     : loc(L"{} (notes.hotkey) is used by another application.", L"{} (notes.hotkey) başka bir uygulama tarafından kullanılıyor."),
               hotkey_display(text)),
           Tray::Balloon::Error);
}

// ---------------------------------------------------------------------------------------------
// Items and search

void App::set_apps(std::vector<Item> apps) {
    apps_ = std::move(apps);
    AppsProvider::save_cache(paths_.apps_cache_file(), apps_);
    rebuild_items();
}

void App::rebuild_items() {
    std::vector<Item> items;
    items.reserve(apps_.size() + std::size(kCommands));
    for (const auto& c : kCommands) {
        Item it;
        it.kind = ItemKind::Command;
        it.key = std::wstring(L"kamil:") + c.id;
        it.target = c.id;
        const bool tr = language() == Lang::Tr;
        it.title = tr ? c.title_tr : c.title_en;
        it.subtitle = tr ? c.sub_tr : c.sub_en;
        // The other language's title as a search keyword ("ayarlar" also finds "Edit settings").
        it.keywords = tr ? c.title_en : c.title_tr;
        if (it.target == L"jobs") it.keywords += L" queue cancel kuyruk sıra iptal";
        if (it.target == L"notes") {
            it.keywords += L" tasks todo reminder yapılacaklar görev iş hatırlatma";
            it.glyph = kGlyphNotes;
        }
        if (it.target == L"left-out") {
            it.keywords += L" ignore exclude hariç yoksay gitignore filtre filter";
            it.glyph = kGlyphIgnore;
        }
        if (it.target == L"inside") {
            it.keywords += L" grep bul find text metin içerik content kod code ctrl+f";
            it.glyph = kGlyphInside;
        }
        if (it.target == L"kill") {
            it.keywords += L" kill kapat sonlandır bitir görev yöneticisi task manager end process süreç program çalışan running port";
            it.glyph = kGlyphEnd;
        }
        if (it.target == L"pc") {
            it.keywords += L" pc bilgisayar computer sistem bilgisi system info ram bellek memory disk cpu işlemci seri no";
            it.glyph = kGlyphComputer;
        }
        if (it.target == L"lan") {
            it.keywords += L" ip tara scan ağ ag network lan ethernet kart board cihaz device bilgisayar computer adres address arp ping mac bul find";
            it.glyph = kGlyphChip;
        }
        if (it.target == L"devices") {
            it.keywords += L" aygıt device usb com port seri serial kart board vid pid sürücü driver";
            it.glyph = kGlyphDevice;
        }
        if (it.target == L"usb") {
            it.keywords += L" usb çıkar kaldır sök bellek eject unplug stick";  // not "flash": that is for the boards
            it.glyph = kGlyphUsb;
        }
        if (it.target == L"spell") {
            it.keywords += L" yazim imla spelling typo";
            it.glyph = kGlyphSpell;
            // "Checks the copied text; or type: spell <word>" with the first keyword of the settings.
            const auto kw = store_.current()->get_list(keys::kSpellKeywords);
            const std::wstring first = kw.empty() ? std::wstring() : std::wstring(trim(std::wstring_view(widen(kw.front()))));
            it.subtitle = first.empty() ? std::wstring(loc(L"Checks the copied text (English + Turkish)", L"Panodaki metni denetler (English + Türkçe)"))
                                        : fmt(loc(L"Checks the copied text; or type: {} <word>", L"Panodaki metni denetler; ya da yaz: {} <kelime>"), first);
        }
        it.prepare();
        items.push_back(std::move(it));
    }
    make_install_item();
    if (install_item_) items.push_back(*install_item_);  // also found by "kur", "upgrade", ...
    add_user_command_items(items);
    add_usb_items(items);
    add_system_items(items);
    if (store_.current()->get_bool(keys::kKnownFolders)) add_known_folder_items(items);
    add_bookmark_items(items);
    add_conan_items(items);
    add_workspace_items(items);
    add_remote_items(items);
    for (const auto& repo : repos_) {
        Item it;
        it.kind = ItemKind::Repo;
        it.key = L"repo:" + repo.path;
        it.title = repo.name;
        it.subtitle = repo.path;  // branch, changes and preset are tags at the right end of the row (row_info)
        it.target = repo.path;
        it.path = repo.path;
        it.icon_source = repo.path;  // the folder's own shell icon
        it.prepare();
        items.push_back(std::move(it));
    }
    for (const auto& app : apps_) {
        bool excluded = false;
        for (const auto& pattern : exclude_patterns_) {
            if (glob_match(pattern, app.title_folded)) {
                excluded = true;
                break;
            }
        }
        if (!excluded) items.push_back(app);
    }
    // The programs of PATH, except those the Start menu has under the same name ("Notepad" for notepad.exe). Another name
    // for the same program does not count: "cmd" does not find "Command Prompt".
    std::unordered_multimap<std::wstring_view, const Item*> app_files;
    for (const auto& app : apps_)
        if (!app.path_folded.empty()) app_files.emplace(app.path_folded, &app);
    for (const auto& p : programs_) {
        const std::wstring_view name = std::wstring_view(p.title_folded).substr(0, p.title_folded.rfind(L'.'));
        const auto [from, to] = app_files.equal_range(p.path_folded);
        if (std::any_of(from, to, [&](const auto& app) { return app.second->title_folded.find(name) != std::wstring::npos; })) continue;
        if (std::any_of(exclude_patterns_.begin(), exclude_patterns_.end(), [&](const auto& pattern) { return glob_match(pattern, p.title_folded); })) continue;
        items.push_back(p);
    }
    const std::wstring keep = launcher_.moved_key();  // read before items_ changes: it points into it
    items_ = std::move(items);
    run_query(launcher_.query());  // the launcher holds pointers into items_: refresh them now
    launcher_.select_key(keep);
}

namespace {

// Seconds east of UTC at a Unix time, daylight saving included (Windows time zone settings).
long local_utc_offset(int64_t unix_seconds) {
    ULARGE_INTEGER u{};
    u.QuadPart = static_cast<ULONGLONG>(unix_seconds + 11644473600LL) * 10000000ULL;
    FILETIME ft{u.LowPart, u.HighPart};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return 0;
    FILETIME lf{};
    if (!SystemTimeToFileTime(&local, &lf)) return 0;
    ULARGE_INTEGER l{};
    l.LowPart = lf.dwLowDateTime;
    l.HighPart = lf.dwHighDateTime;
    return static_cast<long>((static_cast<LONGLONG>(l.QuadPart) - static_cast<LONGLONG>(u.QuadPart)) / 10000000LL);
}

}  // namespace

void App::scan_programs() {
    if (store_.current()->get_bool(keys::kPathPrograms)) {
        scan_path_programs(hwnd_);
    } else if (!programs_.empty()) {
        programs_.clear();
        rebuild_items();
    }
}

void App::run_query(const std::wstring& query, bool extended) {
    if (inside_query(query)) return;
    LARGE_INTEGER t0, t1, freq;
    QueryPerformanceCounter(&t0);
    search_options_.now_unix = now_unix();
    remote_listed_.clear();  // remote_query() fills it
    system_sections_.clear();
    system_hint_.clear();
    system_title_.clear();
    if (lan_ && !is_lan_query(query)) stop_lan();
    std::vector<Hit> hits;
    std::vector<Hit> weak;  // found by words that are not shown: after everything else
    bool plain_search = false, only_notes = false;
    const bool empty_query = trim(std::wstring_view(query)).empty();
    if (note_query(query, hits)) {  // "not kartı yarın dene": nothing else is searched
        stop_disk_search();
        KillTimer(hwnd_, kTimerDiskSearch);
        launcher_.set_type_counts({});
        launcher_.set_empty_hint({});
        launcher_.set_results(std::move(hits), {}, std::nullopt, extended);
        return;
    }
    const TypeFilter filter = launcher_.type_filter();
    TypeCounts counts{};
    std::optional<Conversion> card;
    // "main.cpp:120" opens a file at a line; "C:\x\" lists a folder; otherwise the normal search.
    if (!spell_query(query, hits) && !location_query(query, hits) && !browse_query(query, hits)) {
        if (!error_query(query, hits) && !remote_query(query, hits) && !conan_query(query, hits) && !system_query(query, hits)) {
            // "120 kt", "0x1F", "1733600000": a conversion card above the results (only under "All").
            if (filter == TypeFilter::All) {
                ConversionOptions options;
                options.decimal_comma = language() == Lang::Tr;
                options.utc_offset = &local_utc_offset;
                card = convert(query, options);
            }
            // The type filter (Ctrl+P) is part of the search, so that it finds as much as "All" does.
            SearchOptions options = search_options_;
            if (dialog_ && empty_query && filter == TypeFilter::All) options.kinds = kind_bit(ItemKind::Folder) | kind_bit(ItemKind::Repo) | kind_bit(ItemKind::File);
            if (filter != TypeFilter::All) {
                options.kinds = 0;
                for (const ItemKind k : {ItemKind::App, ItemKind::File, ItemKind::Folder, ItemKind::Command, ItemKind::Repo})
                    if (type_filter_of(k) == filter) options.kinds |= kind_bit(k);
            }
            KindCounts kinds{};
            hits = search(items_, query, usage_, options, &kinds);
            for (size_t k = 0; k < kinds.size(); ++k) counts[static_cast<size_t>(type_filter_of(static_cast<ItemKind>(k)))] += kinds[k];
            if (!empty_query) weak = take_weak_hits(query, hits);
            add_file_hits(query, filter, card.has_value(), hits, counts);
            plain_search = true;
            if (filter == TypeFilter::All) only_notes = add_note_hits(query, hits) == hits.size() && !hits.empty();
        }
        if (empty_query) {
            add_usb_hits(hits);
            add_clipboard_hit(hits);
        } else if (plain_search) {
            order_usb_hits(hits);
            order_system_hits(query, hits);
        }
        if (plain_search && !dialog_) add_install_hit(hits);
        if (dialog_ && !empty_query) order_for_dialog(hits);
        if (plain_search && looks_like_error_code(query)) add_error_hits(*parse_error_code(query), false, hits);
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&freq);
    if (!query.empty()) record_query_time(static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart));

    // The lists that are not a search by name ("ip", "C:\\x\\") are counted and filtered as they are.
    if (!plain_search) {
        for (const auto& h : hits) ++counts[static_cast<size_t>(type_filter_of(h.item->kind))];
    }
    if (filter != TypeFilter::All) std::erase_if(hits, [&](const Hit& h) { return type_filter_of(h.item->kind) != filter; });
    counts[0] = std::accumulate(counts.begin() + 1, counts.end(), size_t{0});
    launcher_.set_type_counts(counts);
    launcher_.set_empty_hint(plain_search && !empty_query && (filter == TypeFilter::File || filter == TypeFilter::Folder) ? searched_places() : system_hint_, system_title_);

    if (card) {
        Item it;
        it.kind = ItemKind::Conversion;
        it.key = L"convert:";
        it.title = card->input;
        it.subtitle = card->input_name;
        it.target = card->copy;
        it.completion = card->result;
        it.glyph = 0xE8AB;  // MDL2 Switch
        // What the user picked before for this text stays first: the card does not take the selection.
        if (card->strong && !hits.empty() && usage_.affinity(fold(trim(std::wstring_view(query))), hits.front().item->key, now_unix()) > 0)
            card->strong = false;
        conv_item_ = std::move(it);
        conv_ = card;
        hits.insert(hits.begin(), Hit{&*conv_item_, 0, {}});
    }

    // Headings: the empty list is "most likely now" + "recently used"; a search is one "Results"
    // group in the learned order (grouping by kind would undo the ranking).
    std::vector<ListSection> sections;
    if (empty_query) {
        size_t start = 0;
        if (dialog_ && filter == TypeFilter::All) start = add_dialog_hits(hits, sections);
        else if (filter == TypeFilter::All)
            if (const Item* last = last_inside_row()) {
                hits.insert(hits.begin(), Hit{last, 0, {}});
                sections.push_back({start, loc(L"Your last search inside files", L"Dosya içinde son arama")});
                ++start;
            }
        if (hits.size() > start && install_item_ && hits[start].item == &*install_item_) {
            sections.push_back({start, loc(L"New build", L"Yeni build")});
            ++start;
        }
        if (hits.size() > start && clip_item_ && hits[start].item == &*clip_item_) {
            sections.push_back({start, loc(L"Copied path", L"Kopyalanan yol")});
            ++start;
        }
        if (const size_t usb = usb_hits_first(hits, start)) {
            sections.push_back({start, loc(L"Plugged in", L"Takılan USB")});
            start += usb;
        }
        const size_t split = order_recent(hits, usage_, start, 5);
        if (split > start) sections.push_back({start, loc(L"Frequently used", L"Sık kullanılanlar")});
        if (split < hits.size()) sections.push_back({split, loc(L"Recently used", L"Son kullanılanlar")});
        if (dialog_ && filter == TypeFilter::All) add_dialog_projects(hits, sections);
    } else if (!hits.empty()) {
        const size_t first = card ? 1 : 0;
        if (card) sections.push_back({0, card->calculation ? loc(L"Calculation", L"Hesap") : loc(L"Conversion", L"Dönüşüm")});
        const std::wstring title = filter == TypeFilter::All ? std::wstring(loc(L"Results", L"Sonuçlar")) : std::wstring(type_filter_name(filter));
        // A plain search needs no heading: only below the card, or with the filter's name and count.
        if (hits.size() > first && (card || filter != TypeFilter::All)) {
            const size_t shown = hits.size() - first, found = filter == TypeFilter::All ? shown : counts[static_cast<size_t>(filter)];
            sections.push_back({first, title, std::to_wstring(shown) + (found > shown ? L" / " + std::to_wstring(found) : L"")});  // "50 / 312"
        }
    }
    if (filter == TypeFilter::All && !system_sections_.empty()) sections = std::move(system_sections_);
    const size_t found = hits.size();
    // After the results: what all disks have, or the offer to look there.
    const std::wstring text(trim(std::wstring_view(query)));
    if (disk_ && disk_->query != text) stop_disk_search();
    const bool nothing_found = hits.empty() || only_notes;
    if (plain_search && !empty_query && (filter == TypeFilter::All || filter == TypeFilter::File || filter == TypeFilter::Folder))
        add_disk_hits(text, filter, only_notes, hits, sections);
    else KillTimer(hwnd_, kTimerDiskSearch);
    if (plain_search && filter == TypeFilter::All && text.size() >= 3 && !disk_ && hits.size() == 1 && is_disk_row(*hits.front().item)) add_note_fallback(text, hits);
    if (plain_search && !empty_query) add_inside_rows(text, filter, nothing_found, names_left_out_, hits);
    if (!weak.empty()) {
        hits.insert(hits.begin() + static_cast<std::ptrdiff_t>(std::min(found, hits.size())), std::make_move_iterator(weak.begin()), std::make_move_iterator(weak.end()));
        for (ListSection& s : sections)
            if (s.first >= found && s.first > 0) s.first += weak.size();
    }
    launcher_.set_results(std::move(hits), std::move(sections), std::move(card), extended);
}

// "err 5", "hata 0x80070005": only what the code means.
bool App::error_query(const std::wstring& query, std::vector<Hit>& hits) {
    auto rest = scoped_query(query, L"err");
    if (!rest) rest = scoped_query(query, L"hata");
    const auto code = rest ? parse_error_code(*rest) : std::nullopt;
    if (!code) return false;  // "err log" is an ordinary search
    add_error_hits(*code, true, hits);
    return true;
}

void App::add_error_hits(uint32_t code, bool asked, std::vector<Hit>& hits) {
    error_items_.clear();
    const std::vector<ErrorMeaning> meanings = error_meanings(code);
    error_items_.reserve(meanings.size());  // hits point into it
    wchar_t hex[16];
    swprintf(hex, 16, L"0x%08X", code);
    for (const ErrorMeaning& m : meanings) {
        const std::wstring text = m.hint.empty() ? error_code_text(m.kind, m.code) : m.hint;
        if (text.empty() && m.name.empty() && !asked) continue;  // 0x80001234 may be an address
        const bool decimal = m.kind == ErrorMeaning::Kind::Win32 || m.kind == ErrorMeaning::Kind::Errno;
        const std::wstring number = decimal ? std::to_wstring(m.code) : std::wstring(hex);
        Item it;
        it.kind = ItemKind::Command;
        it.key = std::wstring(L"error:") + error_kind_name(m.kind) + L":" + number;
        it.title = !text.empty() ? text : !m.name.empty() ? m.name : loc(L"Windows has no text for this code", L"Windows'ta bu kodun açıklaması yok");
        it.subtitle = std::wstring(error_kind_name(m.kind)) + L" " + number;
        // The same error in its other form: the HRESULT of a Win32 code, the number an exit code is shown as.
        if (m.kind == ErrorMeaning::Kind::Win32 && m.code) it.subtitle += L"  ·  0x8007" + std::wstring(hex + 6);
        if (m.kind == ErrorMeaning::Kind::NtStatus) it.subtitle += L"  ·  " + std::to_wstring(static_cast<int32_t>(m.code));
        if (!m.name.empty()) it.subtitle += L"  ·  " + m.name;
        it.target = std::wstring(kCopyText) + number + (m.name.empty() ? L"" : L" " + m.name) + (text.empty() ? L"" : L": " + text);
        it.glyph = 0xE783;  // MDL2 Error
        it.prepare();
        error_items_.push_back(std::move(it));
    }
    for (size_t i = 0; i < error_items_.size(); ++i) hits.insert(hits.begin() + static_cast<std::ptrdiff_t>(i), Hit{&error_items_[i], 0, {}});
}

// ---------------------------------------------------------------------------------------------
// Actions

void App::on_activate(const Item& item, LaunchMode mode) {
    if (activate_inside(item, mode)) return;
    usb_opened(item);
    if (activate_note(item)) return;
    if (is_disk_row(item)) {
        if (!disk_) start_disk_search();  // else it only says how the search is going
        return;
    }
    if (item.kind == ItemKind::Conversion) {  // Enter copies the result
        copy_to_clipboard(hwnd_, item.target);
        launcher_.hide();
        return;
    }
    if (search_options_.learning && item.key.rfind(L"spell:", 0) != 0 && item.key.rfind(L"error:", 0) != 0 &&
        item.key.rfind(L"hint:", 0) != 0 && !is_passing_row(item)) {  // answers are not learned
        usage_.record(item.key, fold(trim(std::wstring_view(launcher_.query()))), now_unix());
        schedule_usage_save();
    }
    if (mode == LaunchMode::Normal && go_in_dialog(item)) return;
    if (workspace_of(item)) {
        open_workspace(item, true);
        return;
    }
    if (remote_of(item, nullptr, nullptr)) {
        connect_remote(item);
        return;
    }
    if (activate_system(item, mode)) return;
    if (item.kind == ItemKind::Command) {
        if (item.target == L"jobs") {  // a list inside the launcher: stay open
            show_jobs();
            return;
        }
        if (item.target == L"settings-page") {  // a page inside the launcher
            open_settings();
            return;
        }
        if (item.target == L"usb") {  // may ask which one
            remove_usb();
            return;
        }
        if (item.target == L"notes") {
            launcher_.show_notes(NoteTab::Tasks);
            return;
        }
        if (item.target == L"inside") {
            enter_inside(all_projects(), {});
            return;
        }
        if (item.target == L"left-out") {
            show_left_out(nullptr);
            return;
        }
        if (item.target == L"lan") {
            launcher_.type(loc(L"ip scan", L"ip tara"));
            return;
        }
        if (item.target == L"kill" || item.target == L"pc" || item.target == L"devices") {  // the list, as if its word was typed
            launcher_.type(item.target == L"kill" ? L"kill " : item.target == L"pc" ? L"pc" : loc(L"devices", L"aygıt"));
            return;
        }
        if (item.target.rfind(L"user:", 0) == 0) {  // may ask for {input} in the launcher
            run_user_command(std::wcstoul(item.target.c_str() + 5, nullptr, 10));
            return;
        }
        launcher_.hide();
        run_command(item.target);
        return;
    }
    if (clip_item_ && item.key == clip_item_->key) clip_used_ = true;  // suggested once is enough
    if (item.kind == ItemKind::File && item.line > 0 && mode == LaunchMode::Normal) {
        launcher_.hide();
        open_at_line(item.path, item.line, item.column);
        return;
    }
    if (item.kind == ItemKind::Repo) {
        if (is_project(item.path)) set_last_project(item.path);
        const std::wstring action = mode == LaunchMode::OpenLocation ? L"explorer" : default_repo_action();
        run_action(item, action);
        return;
    }
    // Programs listed in apps.bring_running: the running window comes here instead of a second copy.
    if (mode == LaunchMode::Normal && (item.kind == ItemKind::App || item.kind == ItemKind::File) && wants_running_window(item) &&
        bring_running(item))
        return;
    if (item.kind == ItemKind::File || item.kind == ItemKind::Folder) {
        open_file(item, mode);
        return;
    }
    if (item.key.starts_with(kPathProgram) && mode != LaunchMode::OpenLocation) {
        run_script(item, mode == LaunchMode::Admin);
        return;
    }
    AllowSetForegroundWindow(ASFW_ANY);  // let the launched program take the foreground
    launcher_.hide();
    const HWND target = hwnd_;
    executor_->post([item, mode, target] {
        const std::wstring err = launch_item(item, mode);
        if (!err.empty())
            post_owned(target, WM_KAMIL_NOTIFY,
                       new Notification{Notification::Level::Error, fmt(loc(L"{} could not be opened", L"{} açılamadı"), item.title), err});
    });
}

std::wstring App::copy_text(const Item& item) const {
    std::wstring host;
    if (item.code) return item.path + L":" + std::to_wstring(item.line);  // pasted into Kamil it opens there
    if (remote_of(item, nullptr, &host)) return host;
    if (const std::wstring text = system_copy_text(item); !text.empty()) return text;
    if (!item.path.empty()) return item.path;
    if (item.kind == ItemKind::Command || item.kind == ItemKind::Note) return item.title;  // its target is an internal id ("user:0")
    return item.target;
}

void App::show_launcher() {
    if (!launcher_.visible()) {
        remember_foreground();
        before_show();
        look_at_dialog();
    }
    launcher_.show();
}

void App::run_command(const std::wstring& id) {
    if (id == L"install") {
        run_install();
        return;
    }
    if (id == L"spell") {
        open_spell(read_clipboard_text(hwnd_));
        return;
    }
    if (id == L"remote-devices") {
        open_setting_in_file(keys::kRemoteDevices);
        return;
    }
    if (id.rfind(kCopyText, 0) == 0) {
        copy_to_clipboard(hwnd_, id.substr(kCopyText.size()));
        return;
    }
    if (id.rfind(L"spell-open:", 0) == 0) {
        open_spell(id.substr(11));
        return;
    }
    if (id.rfind(L"user:", 0) == 0) {
        run_user_command(std::wcstoul(id.c_str() + 5, nullptr, 10));
        return;
    }
    if (id == L"settings") {
        ensure_config_files();
        const auto file = paths_.settings_file();
        executor_->post([file] { open_in_editor(file); });
    } else if (id == L"config-dir") {
        const auto dir = paths_.config_dir;
        executor_->post([dir] { open_folder(dir); });
    } else if (id == L"reload") {
        reload_settings(false);
        if (diagnostics_.empty())
            notify(loc(L"Settings loaded", L"Ayarlar yüklendi"), loc(L"settings.yaml was read without problems.", L"settings.yaml sorunsuz okundu."),
                   Tray::Balloon::Info);
    } else if (id == L"rescan") {
        apps_provider_.scan_async(hwnd_);
        scan_repos();
        scan_files();
        scan_conan();
    } else if (id == L"forget") {
        if (MessageBoxW(hwnd_,
                        loc(L"Forget all learned favourites and search preferences?", L"Öğrenilen tüm sık kullanılanlar ve arama tercihleri silinsin mi?"),
                        L"Kamil",
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
            usage_.clear();
            usage_.save(paths_.usage_file());
        }
    } else if (id == L"vs-diagnose") {
        VsJob job;
        job.kind = VsJob::Kind::Diagnose;
        job.report_file = paths_.vs_report_file();
        job.tools_report = tools_ready_ ? tools_.report : std::wstring(L"(tools are still being discovered)\n");
        vs_->submit(std::move(job));
        notify(loc(L"Testing the VS connection", L"VS bağlantısı test ediliyor"),
               loc(L"The report opens in a few seconds.", L"Rapor birkaç saniye içinde açılacak."), Tray::Balloon::Info);
    } else if (id == L"settings-page") {
        open_settings();
    } else if (id == L"notes") {
        launcher_.show_notes(NoteTab::Tasks);
    } else if (id == L"usb") {
        remove_usb();
    } else if (id == L"jobs") {
        show_jobs();
    } else if (id == L"console") {
        show_console(true);
    } else if (id == L"diagnostics") {
        write_diagnostics();
    } else if (id == L"help") {
        const auto file = paths_.cache_dir / "help.html";
        std::string version = KAMIL_VERSION;
        if (*KAMIL_COMMIT) version += std::string(" (") + KAMIL_COMMIT + ")";
        write_if_changed(file, help_html(language() == Lang::Tr, version));
        launcher_.hide();
        executor_->post([file] { ShellExecuteW(nullptr, L"open", file.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
    } else if (id == L"settings-example") {
        ensure_config_files();
        const auto file = paths_.config_dir / "settings.example.yaml";
        launcher_.hide();
        executor_->post([file] { open_in_editor(file); });
    } else if (id == L"log") {
        const auto file = log_file();
        executor_->post([file] { open_in_editor(file); });
    } else if (id == L"quit") {
        DestroyWindow(hwnd_);
    }
}

// ---------------------------------------------------------------------------------------------
// Repositories, actions, footer

void App::scan_repos() {
    const auto s = store_.current();
    project_roots_.clear();
    for (const auto& r : s->get_list(keys::kProjectRoots)) {
        const std::wstring raw = widen(r);
        std::wstring expanded(32768, L'\0');
        const DWORD n = ExpandEnvironmentStringsW(raw.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
        expanded.resize(n > 0 && n <= expanded.size() ? n - 1 : 0);
        project_roots_.emplace_back(expanded.empty() ? raw : expanded);
    }
    project_scan_ = {};
    project_scan_.max_depth = static_cast<size_t>(s->get_int(keys::kScanDepth));
    project_scan_.include_cmake_roots = true;
    for (const auto& g : s->get_list(keys::kScanExclude)) project_scan_.exclude.push_back(fold(widen(g)));
    if (project_roots_.empty()) {
        if (!repos_.empty()) {
            repos_.clear();
            rebuild_items();
        }
        return;
    }
    repo_provider_.scan_async(project_roots_, project_scan_, hwnd_);
}

std::wstring App::default_repo_action() const {
    const std::string a = store_.current()->get_string(keys::kRepoAction);
    if (a == "code") return L"code";
    if (a == "explorer") return L"explorer";
    if (a == "terminal") return L"terminal";
    return L"vs";
}

std::vector<ListSection> App::group_actions(std::vector<Item>& actions, const std::wstring& preset) {
    // Groups in the order they first appear; the actions keep their order inside a group.
    auto group_of = [](const std::wstring& t) {
        auto starts = [&](const wchar_t* p) { return t.rfind(p, 0) == 0; };
        if (starts(L"cancel-job:") || t == L"cancel-all-jobs" || t == L"jobs-none") return 0;
        if (starts(L"proj-") || starts(L"pick-") || starts(L"set-") || t == L"edit-args") return 1;
        if (starts(L"git-") && t != L"git-bash" && t != L"git-gui") return 2;
        if (starts(L"copy-") || t == L"file-copy") return 3;
        if (starts(L"note-")) return 5;
        if (starts(L"prog-") || t == L"app-close") return 6;
        return 4;
    };
    static constexpr int kGroups = 7;
    std::vector<int> order;
    std::vector<std::vector<Item>> groups(kGroups);
    for (auto& a : actions) {
        const int g = group_of(a.target);
        if (groups[static_cast<size_t>(g)].empty()) order.push_back(g);
        groups[static_cast<size_t>(g)].push_back(std::move(a));
    }
    actions.clear();
    std::vector<ListSection> sections;
    for (const int g : order) {
        static const wchar_t* const en[kGroups] = {L"Jobs", L"Project", L"Git", L"Copy", L"Open", L"Notes", L"Program"};
        static const wchar_t* const tr[kGroups] = {L"VS işleri", L"Proje", L"Git", L"Kopyala", L"Aç", L"Notlar", L"Program"};
        std::wstring title = loc(en[g], tr[g]);
        if (g == 1 && !preset.empty()) title += L" · " + preset;
        sections.push_back(ListSection{actions.size(), std::move(title), {}});
        for (auto& a : groups[static_cast<size_t>(g)]) actions.push_back(std::move(a));
    }
    if (sections.size() < 2) sections.clear();  // one group needs no heading
    return sections;
}

std::vector<std::wstring> App::action_keys(const Item& parent, const Item& action) const {
    const std::wstring& t = action.target;
    if (parent.kind == ItemKind::Note) return note_action_keys(parent, t);
    const std::wstring enter = L"↵";
    if (t == L"inside") return {L"Ctrl", L"F"};
    if (t == L"dialog-go") return {enter};
    if (!dialog_action_name(parent).empty() && (t == L"open" || t == L"file-open" || t == default_repo_action())) return {};  // Enter is for that window now
    if (parent.code) {
        if (t == L"inside-open") return {enter};
        if (t == L"inside-leave-out") return {L"Alt", L"X"};
    }
    if (parent.kind == ItemKind::Repo) {
        if (t == default_repo_action()) return {enter};
        if (t == L"explorer") return {L"Ctrl", enter};
        if (t == L"proj-configure") return {L"Alt", L"C"};
        if (t == L"proj-build") return {L"Alt", L"B"};
        if (t == L"proj-debug") return {L"Alt", L"D"};
        if (t == L"proj-run") return {L"Alt", L"R"};
        if (t == L"copy-path") return {L"Ctrl", L"C"};
        return {};
    }
    if (parent.kind == ItemKind::File) {
        const bool edit_first = store_.current()->get_string(keys::kScriptAction) == "edit";
        if (t == L"file-open") return {enter};
        if (t == L"file-run") return edit_first ? std::vector<std::wstring>{L"Alt", L"R"} : std::vector<std::wstring>{enter};
        if (t == L"file-edit") {
            std::wstring ext = std::filesystem::path(parent.path).extension().wstring();
            for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
            const bool has_run = is_script_extension(ext);
            return has_run && edit_first ? std::vector<std::wstring>{enter} : std::vector<std::wstring>{L"Alt", L"E"};
        }
        if (t == L"file-admin") return {L"Shift", enter};
        if (t == L"file-location") return {L"Ctrl", enter};
        if (t == L"file-copy") return {L"Ctrl", L"C"};
        return {};
    }
    if (parent.kind == ItemKind::Folder) {
        if (t == L"dir-open") return {enter};
        if (t == L"file-copy") return {L"Ctrl", L"C"};
        return {};
    }
    if (t == L"open" || t == L"run" || t == L"prog-close") return {enter};
    if (t == L"admin" || t == L"prog-end") return {L"Shift", enter};
    if (t == L"location") return {L"Ctrl", enter};
    if (t == L"copy-path") return {L"Ctrl", L"C"};
    return {};
}

std::vector<Item> App::actions_for(const Item& item) const {
    if (auto own = inside_actions(item)) return std::move(*own);
    if (auto own = system_actions(item)) return std::move(*own);
    std::vector<Item> actions;
    const std::string vs = store_.current()->get_string(keys::kDefaultVs);
    switch (item.kind) {
        case ItemKind::Repo: {
            const bool project = is_project(item.path);
            std::vector<Item> project_list;
            if (project) project_list = const_cast<App*>(this)->project_actions(item);
            const std::wstring& devenv = tools_.devenv(vs);
            const std::wstring other_vs = vs == "vs2022" ? tools_.devenv_2026 : tools_.devenv_2022;
            std::vector<Item> list;
            // Always offered: when Visual Studio was not found, the subtitle says why.
            list.push_back(make_action(L"vs", fmt(loc(L"Open in {}", L"{} ile aç"), vs_title(!devenv.empty() && devenv == tools_.devenv_2022 ? "vs2022" : (devenv.empty() ? vs : "vs2026"))),
                                       devenv, kGlyphFolder,
                                       devenv.empty() ? std::wstring(loc(L"⚠ Visual Studio not found: set dev.devenv_path, or see Kamil: Test VS connection",
                                                                         L"⚠ Visual Studio bulunamadı: dev.devenv_path ayarlayın ya da Kamil: VS bağlantısını test et"))
                                                      : L"Open Folder (CMake)"));
            if (!other_vs.empty() && other_vs != devenv)
                list.push_back(make_action(L"vs-other", fmt(loc(L"Open in {}", L"{} ile aç"), vs_title(other_vs == tools_.devenv_2022 ? "vs2022" : "vs2026")),
                                           other_vs, 0, L"Open Folder (CMake)"));
            add_solution_actions(item.path, list);
            if (!tools_.code.empty()) list.push_back(make_action(L"code", loc(L"Open in VS Code", L"VS Code'da aç"), tools_.code, 0));
            list.push_back(make_action(L"explorer", loc(L"Open in Explorer", L"Gezgin'de aç"), tools_.explorer, 0));
            const std::string term = store_.current()->get_string(keys::kTerminal);
            const bool use_wt = term == "wt" && !tools_.wt.empty();
            const bool use_bash = term == "git-bash" && !tools_.git_bash.empty();
            const std::wstring term_exe = use_wt     ? tools_.wt
                                          : use_bash ? tools_.git_bash
                                          : term == "powershell" ? tools_.powershell
                                                                 : tools_.cmd;
            const wchar_t* term_name = use_wt ? L"Windows Terminal" : use_bash ? L"Git Bash" : term == "powershell" ? L"PowerShell" : loc(L"Command Prompt", L"Komut İstemi");
            list.push_back(make_action(L"terminal", loc(L"Open in terminal", L"Terminalde aç"), term_exe, kGlyphTerminal, term_name));
            list.push_back(make_action(L"inside", loc(L"Search inside…", L"İçinde ara…"), {}, kGlyphInside, loc(L"text and file names", L"metin ve dosya adı")));
            add_git_actions(item.path, list);
            if (!tools_.git_bash.empty()) list.push_back(make_action(L"git-bash", loc(L"Open in Git Bash", L"Git Bash'te aç"), tools_.git_bash, 0));
            if (!tools_.git_gui.empty()) list.push_back(make_action(L"git-gui", L"Git GUI", tools_.git_gui, 0));
            {  // the notes of this project
                const std::vector<Note> notes = notes_.notes();
                const auto open = project_notes(item.title, notes);
                list.push_back(make_action(L"note-new", loc(L"Add a note…", L"Not ekle…"), {}, kGlyphAdd, L"#" + item.title));
                if (!open.empty())
                    list.push_back(make_action(L"note-list", fmt(loc(L"Open tasks: {}", L"Açık işler: {}"), std::to_wstring(open.size())), {}, kGlyphNotes, open.front()->text));
            }
            list.push_back(make_action(L"copy-path", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, item.path));
            list.push_back(make_action(L"copy-branch", loc(L"Copy branch name", L"Dal adını kopyala"), {}, kGlyphBranch));
            // The default Enter action first.
            const std::wstring def = default_repo_action();
            std::vector<Item> sorted;
            for (auto& a : list)
                if (a.target == def) sorted.push_back(a);
            for (auto& a : list)
                if (a.target != def) sorted.push_back(std::move(a));
            if (project) {
                // Jobs to cancel, Configure, Build, Debug, Run, then the editors (VS, solutions, VS Code), then the rest.
                auto editor = [](const Item& a) { return a.target == L"vs" || a.target == L"code" || a.target.rfind(L"vs-sln:", 0) == 0; };
                size_t head = 0;
                while (head < project_list.size() && project_list[head].target.rfind(L"cancel-job:", 0) == 0) ++head;
                head = std::min(project_list.size(), head + 4);  // Configure, Build, Debug, Run
                for (size_t i = 0; i < head; ++i) actions.push_back(std::move(project_list[i]));
                for (auto& a : sorted)
                    if (editor(a)) actions.push_back(a);
                for (size_t i = head; i < project_list.size(); ++i) actions.push_back(std::move(project_list[i]));
                for (auto& a : sorted)
                    if (!editor(a)) actions.push_back(std::move(a));
            } else {
                for (auto& a : sorted) actions.push_back(std::move(a));
            }
            break;
        }
        case ItemKind::Conversion:
            if (conv_)
                for (const auto& [unit, value] : conv_->table)
                    actions.push_back(make_action(L"copy-value:" + value, fmt(loc(L"Copy: {}", L"Kopyala: {}"), value), {}, kGlyphCopy, unit));
            break;
        case ItemKind::Command:
            if (workspace_of(item)) {
                actions = workspace_actions(item);
                break;
            }
            if (remote_of(item, nullptr, nullptr)) {
                actions = remote_actions(item);
                break;
            }
            if (item.target.rfind(kCopyText, 0) == 0) actions.push_back(make_action(L"run", loc(L"Copy", L"Kopyala"), {}, kGlyphCopy, item.target.substr(kCopyText.size())));
            else actions.push_back(make_action(L"run", loc(L"Run", L"Çalıştır"), {}, kGlyphPlay, item.subtitle));
            break;
        case ItemKind::File:
        case ItemKind::Folder:
            if (usb_of(item)) {
                actions = usb_actions(item);
                break;
            }
            actions = file_actions(item);
            if (item.kind == ItemKind::Folder) add_git_actions(item.path, actions);
            break;
        default: {
            if (running_window(item)) {
                Item bring = make_action(L"bring-running", loc(L"Bring the running window here", L"Açık pencereyi buraya getir"), {}, 0,
                                         loc(L"Current virtual desktop, same monitor", L"Bulunduğun sanal masaüstü, aynı monitör"));
                bring.key = item.key;
                bring.icon_source = item.icon_source;
                actions.push_back(std::move(bring));
            }
            Item open = make_action(L"open", loc(L"Open", L"Aç"), item.target, 0);
            open.key = item.key;  // reuse the item's own icon
            actions.push_back(std::move(open));
            if (can_close(item)) actions.push_back(make_action(L"app-close", loc(L"Close", L"Kapat"), {}, kGlyphEnd, loc(L"it is running", L"çalışıyor")));
            actions.push_back(make_action(L"admin", loc(L"Run as administrator", L"Yönetici olarak çalıştır"), {}, kGlyphAdmin));
            if (!item.path.empty()) {
                actions.push_back(make_action(L"location", loc(L"Show file location", L"Dosya konumunu göster"), {}, kGlyphFolder, item.path));
                actions.push_back(make_action(L"copy-path", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, item.path));
            }
            break;
        }
    }
    return actions;
}

void App::run_action(const Item& parent, const std::wstring& action) {
    if (action == L"dialog-go" || action == L"dialog-look") {
        go_in_dialog(parent, action == L"dialog-go");
        return;
    }
    if (run_inside_action(parent, action)) return;
    usb_opened(parent);
    if (is_disk_row(parent)) {
        launcher_.back_to_results();
        if (!disk_) start_disk_search();
        return;
    }
    if (run_note_action(parent, action)) return;
    if (run_usb_action(parent, action)) return;
    if (run_system_action(parent, action)) return;
    if (parent.kind == ItemKind::Conversion) {  // Ctrl+K on the card: copy one of the equivalents
        if (action.rfind(L"copy-value:", 0) == 0) copy_to_clipboard(hwnd_, action.substr(11));
        launcher_.hide();
        return;
    }
    if (search_options_.learning && !parent.key.empty() && !is_passing_row(parent)) {  // no key: a file's folder, the file itself was recorded
        usage_.record(parent.key, {}, now_unix());
        schedule_usage_save();
    }
    if (run_job_action(parent, action)) return;
    if (run_git_action(parent, action)) return;
    if (action == L"bring-running") {
        if (!bring_running(parent))
            notify(parent.title, loc(L"It is not running any more.", L"Artık çalışmıyor."), Tray::Balloon::Info);
        return;
    }
    if (run_workspace_action(parent, action)) return;
    if (run_remote_action(parent, action)) return;
    if (parent.kind == ItemKind::Command) {
        launcher_.hide();
        run_command(parent.target);
        return;
    }
    if (action.rfind(L"vs-sln:", 0) == 0) {
        open_solution(action.substr(7));
        return;
    }
    if (run_file_action(parent, action)) return;
    if (parent.kind == ItemKind::Repo && run_project_action(parent, action)) return;
    if (action == L"copy-path") {
        copy_to_clipboard(hwnd_, parent.path.empty() ? parent.target : parent.path);
        launcher_.hide();
        return;
    }
    if (action == L"copy-branch") {
        auto it = repo_states_.find(parent.path);
        std::string branch = it != repo_states_.end() ? it->second.head.display() : std::string();
        if (branch.empty())
            for (const auto& r : repos_)
                if (r.path == parent.path) branch = r.branch;
        copy_to_clipboard(hwnd_, widen(branch));
        launcher_.hide();
        return;
    }
    if (parent.kind != ItemKind::Repo) {
        const LaunchMode mode = action == L"admin" ? LaunchMode::Admin : action == L"location" ? LaunchMode::OpenLocation : LaunchMode::Normal;
        on_activate(parent, mode);
        return;
    }

    // Repository actions: build the program + arguments, then start it off the UI thread.
    const std::wstring& dir = parent.path;
    const std::string vs = store_.current()->get_string(keys::kDefaultVs);
    std::wstring exe, args;
    if (action == L"vs" || action == L"vs-other") {
        exe = action == L"vs" ? tools_.devenv(vs) : (vs == "vs2022" ? tools_.devenv_2026 : tools_.devenv_2022);
        args = quote_arg(dir);
        if (exe.empty()) {
            notify(loc(L"Visual Studio not found", L"Visual Studio bulunamadı"),
                   loc(L"Neither vswhere nor the standard install folders have Visual Studio 2022/2026. Set dev.devenv_path in settings.yaml.",
                       L"vswhere ve standart kurulum klasörlerinde Visual Studio 2022/2026 yok. settings.yaml → dev.devenv_path ile yolu verin."),
                   Tray::Balloon::Warning);
            return;
        }
    } else if (action == L"code") {
        exe = tools_.code;
        args = quote_arg(dir);
    } else if (action == L"explorer") {
        exe = tools_.explorer;
        args = quote_arg(dir);
    } else if (action == L"git-bash") {
        exe = tools_.git_bash;
        args = L"--cd=" + quote_arg(dir);
    } else if (action == L"git-gui") {
        exe = tools_.git_gui;
    } else if (action == L"terminal") {
        const std::string term = store_.current()->get_string(keys::kTerminal);
        if (term == "wt" && !tools_.wt.empty()) {
            exe = tools_.wt;
            args = L"-d " + quote_arg(dir);
        } else if (term == "git-bash" && !tools_.git_bash.empty()) {
            exe = tools_.git_bash;
            args = L"--cd=" + quote_arg(dir);
        } else if (term == "powershell") {
            exe = tools_.powershell;
            args = L"-NoExit";
        } else {
            exe = tools_.cmd;
            args = L"/K";
        }
    }
    if (exe.empty()) {
        notify(loc(L"Program not found", L"Program bulunamadı"),
               loc(L"The program this action needs was not found on this computer.", L"Bu eylem için gereken program bu bilgisayarda bulunamadı."),
               Tray::Balloon::Warning);
        return;
    }
    AllowSetForegroundWindow(ASFW_ANY);
    launcher_.hide();
    const HWND target = hwnd_;
    const std::wstring title = parent.title;
    log_line(L"[app] " + action + L": " + exe + L" " + args + L"  (in " + dir + L")");
    // A terminal that fails to start falls back to cmd in the same folder.
    const std::wstring fallback = action == L"terminal" && exe != tools_.cmd ? tools_.cmd : std::wstring();
    executor_->post([exe, args, dir, title, target, fallback] {
        std::wstring err = run_program(exe, args, dir);
        if (!err.empty() && !fallback.empty()) {
            log_line(L"[app] terminal failed (" + err + L"), using cmd");
            err = run_program(fallback, L"/K", dir);
        }
        if (!err.empty())
            post_owned(target, WM_KAMIL_NOTIFY, new Notification{Notification::Level::Error, fmt(loc(L"{} could not be opened", L"{} açılamadı"), title), err});
    });
}

std::wstring App::repo_context(const std::wstring& path) {
    const bool git = std::any_of(repos_.begin(), repos_.end(), [&](const RepoInfo& r) { return r.path == path && r.git; });
    if (!git) return {};
    auto it = repo_states_.find(path);
    const bool fresh = it != repo_states_.end() && GetTickCount64() - it->second.tick < 5000;
    if (!fresh && git_) git_->request(path);
    std::string branch;
    if (it != repo_states_.end()) branch = it->second.head.display();
    if (branch.empty())
        for (const auto& r : repos_)
            if (r.path == path) branch = r.branch;
    // The footer stays calm (Stitch review): the branch, and conflicts when there are any. Changes,
    // ahead / behind are on the row's tags and in the preview.
    std::wstring out = branch.empty() ? std::wstring() : L"⎇ " + widen(branch);
    if (it != repo_states_.end() && it->second.status.valid && it->second.status.conflicts)
        out += fmt(loc(L"  ·  ⚠ {} conflicts", L"  ·  ⚠ {} çakışma"), std::to_wstring(it->second.status.conflicts));
    return out;
}

RowInfo App::row_info(const Item& item) const {
    if (item.kind == ItemKind::Note) return note_row_info(item);
    RowInfo info;
    if (inside_row_info(item, info) || system_row_info(item, info)) return info;
    if (usb_of(item)) info.kind = L"USB";
    // Only what is already known: drawing never starts git or reads presets from disk.
    if (item.kind == ItemKind::Repo) {
        std::string branch;
        const RepoState* state = nullptr;
        if (auto it = repo_states_.find(item.path); it != repo_states_.end()) {
            state = &it->second;
            branch = state->head.display();
        }
        if (branch.empty())
            for (const auto& r : repos_)
                if (r.path == item.path) branch = r.branch;
        if (!branch.empty()) info.tags.push_back({L"⎇ " + widen(branch)});
        if (state && state->status.valid) {
            const int changes = state->status.changes();
            if (changes) info.tags.push_back({L"±" + std::to_wstring(changes), RowTag::Tone::Orange});
            else info.tags.push_back({L"✓", RowTag::Tone::Green});
        }
        std::wstring preset;
        if (auto it = projects_.find(item.path); it != projects_.end() && it->second.active()) preset = it->second.preset_name();
        else preset = widen(project_state_.get(item.path).preset);
        if (!preset.empty()) info.tags.push_back({L"⚒ " + preset});  // ⚒ preset, ◎ target: as in the footer
    } else if (RemoteVia via; item.kind == ItemKind::Command) {
        std::wstring host;
        if (remote_of(item, &via, &host))
            if (const HostState* state = host_state(host)) info.tags.push_back(remote_tag(via, *state));
    }
    for (const auto& a : search_options_.aliases)
        if (!a.alias_folded.empty() && a.target_folded == item.title_folded) {
            info.alias = a.alias_folded;
            break;
        }
    return info;
}

Footer App::footer_for(const Item* selected, const Item* parent) {
    using Do = FooterHint::Do;
    Footer f;
    // A running (or just finished) VS job is always shown first: "⚒ Build x64-debug running… 0:12".
    const std::wstring job = job_status();
    // While a job runs it is all the left side shows; a finished one stays a minute before the context.
    auto with_job = [&](std::wstring context) {
        if (job.empty()) return context;
        if (!jobs_.empty()) return job;
        return context.empty() ? job : job + L"      " + context;
    };
    f.quiet = !jobs_.empty();  // no "Alt shortcuts" hint beside a running job
    auto repo_line = [&](const Item& repo) {  // "⎇ master  ·  ⚒ x64-debug"
        std::wstring line = repo_context(repo.path);
        if (is_project(repo.path)) {
            const std::wstring project = project_context(repo.path);
            if (!project.empty()) line += (line.empty() ? L"" : L"  ·  ") + project;
        }
        return line;
    };
    // v2 footer: the Enter hint is the primary button, Ctrl+K "Actions" the second one; Alt+letter
    // hints appear while Alt is held.
    const FooterHint more{L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions};
    if (parent && parent->key == L"inside:left-out") {
        f.left = parent->title;
        f.hints = {{L"Enter", loc(L"Switch", L"Değiştir"), Do::Activate}, {L"Esc", loc(L"Done", L"Tamam"), Do::Back}};
        return f;
    }
    if (parent) {
        f.left = with_job(parent->kind == ItemKind::Repo ? parent->title + L"     " + repo_line(*parent) : parent->code ? parent->subtitle + L":" + std::to_wstring(parent->line) : parent->title);
        f.hints = {{L"Enter", parent->target == L"jobs" ? loc(L"Cancel job", L"İşi iptal et") : parent->target == L"usb" ? loc(L"Remove", L"Çıkar") : loc(L"Select", L"Seç"), Do::Activate},
                   {L"Esc", loc(L"Back", L"Geri"), Do::Back}};
        return f;
    }
    if (!selected) {
        f.left = with_job({});
        f.hints = {{L"Esc", inside_ ? loc(L"Back", L"Geri") : loc(L"Close", L"Kapat"), Do::Back}};
        return f;
    }
    if (selected->kind == ItemKind::Note) return note_footer(*selected);
    if (inside_footer(*selected, f)) return f;
    if (const std::wstring go = dialog_action_name(*selected); !go.empty()) {
        f.left = with_job(selected->path);
        f.hints = {{L"Enter", go, Do::Activate}, more};
        return f;
    }
    if (system_footer(*selected, f)) {
        f.left = with_job(f.left);
        return f;
    }
    switch (selected->kind) {
        case ItemKind::Repo: {
            f.left = with_job(repo_line(*selected));
            const std::wstring def = default_repo_action();
            const std::wstring what = def == L"code"       ? std::wstring(loc(L"Open in VS Code", L"VS Code'da aç"))
                                      : def == L"explorer" ? std::wstring(loc(L"Open in Explorer", L"Gezgin'de aç"))
                                      : def == L"terminal" ? std::wstring(loc(L"Open in terminal", L"Terminalde aç"))
                                                           : std::wstring(loc(L"Open in Visual Studio", L"Visual Studio'da aç"));
            f.hints = {{L"Enter", what, Do::Activate}, more};
            if (is_project(selected->path))
                f.hints.insert(f.hints.end(), {{L"Alt+C", L"Configure", Do::Quick, L'C'},
                                               {L"Alt+B", L"Build", Do::Quick, L'B'},
                                               {L"Alt+D", L"Debug", Do::Quick, L'D'},
                                               {L"Alt+R", loc(L"Run", L"Çalıştır"), Do::Quick, L'R'}});
            break;
        }
        case ItemKind::Conversion:
            f.left = with_job(conv_ && !conv_->result_note.empty() ? conv_->result + L"  ·  " + conv_->result_note : std::wstring());
            f.hints = {{L"Enter", loc(L"Copy result", L"Sonucu kopyala"), Do::Activate}, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
            break;
        case ItemKind::Command:
            if (is_disk_row(*selected)) {
                f.left = with_job(disk_ ? std::wstring() : searched_places());
                f.hints = {disk_ ? FooterHint{L"Esc", loc(L"Close", L"Kapat"), Do::Back} : FooterHint{L"Enter", loc(L"Search", L"Ara"), Do::Activate}};
                break;
            }
            f.left = with_job(selected->subtitle);
            if (workspace_of(*selected)) f.hints = {{L"Enter", loc(L"Open all", L"Hepsini aç"), Do::Activate}, more};
            else if (RemoteVia via; remote_of(*selected, &via, nullptr)) {
                f.left = with_job(remote_footer(*selected));
                f.hints = {{L"Enter", via == RemoteVia::Folder ? loc(L"Open", L"Aç") : loc(L"Connect", L"Bağlan"), Do::Activate},
                           {L"Ctrl+K", loc(L"Other ways", L"Diğer yollar"), Do::Actions}};
            }
            else f.hints = {{L"Enter", selected->target.rfind(kCopyText, 0) == 0 ? loc(L"Copy", L"Kopyala") : loc(L"Run", L"Çalıştır"), Do::Activate}, more};
            break;
        case ItemKind::File: {
            f.left = with_job(selected->subtitle);
            if (selected->line > 0) {
                f.hints = {{L"Enter", fmt(loc(L"Open at line {}", L"{}. satırda aç"), std::to_wstring(selected->line)), Do::Activate}, more};
                break;
            }
            std::wstring ext = std::filesystem::path(selected->path).extension().wstring();
            for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
            if (!is_script_extension(ext))
                f.hints = {{L"Enter", loc(L"Open", L"Aç"), Do::Activate}, {L"Alt+E", loc(L"Edit", L"Düzenle"), Do::Quick, L'E'}, more};
            else if (store_.current()->get_string(keys::kScriptAction) == "edit")
                f.hints = {{L"Enter", loc(L"Edit", L"Düzenle"), Do::Activate}, {L"Alt+R", loc(L"Run", L"Çalıştır"), Do::Quick, L'R'}, more};
            else
                f.hints = {{L"Enter", loc(L"Run", L"Çalıştır"), Do::Activate}, {L"Alt+E", loc(L"Edit", L"Düzenle"), Do::Quick, L'E'}, more};
            break;
        }
        case ItemKind::Folder:
            f.left = with_job(selected->subtitle);
            f.hints = {{L"Enter", loc(L"Open in Explorer", L"Gezgin'de aç"), Do::Activate}, more};
            if (usb_of(*selected)) {
                FooterHint out{L"Alt+X", loc(L"Remove", L"Çıkar"), Do::Quick, L'X'};
                out.button = true;
                f.hints.insert(f.hints.begin() + 1, std::move(out));
            }
            break;
        default:
            f.left = with_job(selected->path);
            f.hints = {{L"Enter", loc(L"Open", L"Aç"), Do::Activate}, more};
            break;
    }
    return f;
}

void App::toggle_from_tray() {
    // Clicking the tray icon first deactivates the launcher (which hides it); do not reopen it.
    if (!launcher_.visible() && GetTickCount64() - launcher_.hidden_at() < 300) return;
    if (!launcher_.visible()) {
        remember_foreground();
        before_show();
    }
    launcher_.toggle();
}

void App::show_tray_menu(POINT at) {
    HMENU menu = CreatePopupMenu();
    const std::wstring open = std::wstring(loc(L"Open Kamil\t", L"Kamil'i aç\t")) + hotkey_display(hotkey_text_);
    AppendMenuW(menu, MF_STRING, IDM_SHOW, open.c_str());
    SetMenuDefaultItem(menu, IDM_SHOW, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    std::wstring jobs;
    if (!jobs_.empty()) {
        jobs = fmt(loc(L"VS jobs: {} (show / cancel)…", L"VS işleri: {} (göster / iptal)…"), std::to_wstring(jobs_.size()));
        AppendMenuW(menu, MF_STRING, IDM_JOBS, jobs.c_str());
        AppendMenuW(menu, MF_STRING, IDM_CANCEL_JOBS, loc(L"Cancel all VS jobs", L"Tüm VS işlerini iptal et"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    // The rest (settings.yaml, console, log, help, rescan) is in the launcher's ⚙ menu: the tray
    // keeps what is needed when the launcher cannot be reached.
    AppendMenuW(menu, MF_STRING, IDM_SETTINGS_PAGE, loc(L"Settings…", L"Ayarlar…"));
    std::wstring issues;
    if (!diagnostics_.empty()) {
        issues = fmt(loc(L"Settings problems: {} (first: line {})", L"Ayar sorunları: {} (ilki: satır {})"), std::to_wstring(diagnostics_.size()),
                     std::to_wstring(diagnostics_.front().line));
        AppendMenuW(menu, MF_STRING, IDM_ISSUES, issues.c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, loc(L"Quit", L"Çıkış"));

    use_dark_menus(hwnd_, read_system_theme().taskbar_dark);  // as the taskbar's own menus
    SetForegroundWindow(hwnd_);  // required for the menu to close when clicking elsewhere
    const UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, at.x, at.y, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    use_default_menus(hwnd_);  // the spell window's menus keep their own look

    switch (cmd) {
        case IDM_SHOW: show_launcher(); break;
        case IDM_SETTINGS_PAGE: open_settings(); break;
        case IDM_ISSUES: run_command(L"settings"); break;
        case IDM_JOBS: show_jobs(); break;
        case IDM_CANCEL_JOBS: {
            Item none;
            run_job_action(none, L"cancel-all-jobs");
            break;
        }
        case IDM_EXIT: run_command(L"quit"); break;
        default: break;
    }
}

bool App::kamil_notifications() const { return toasts_ok_ && store_.current()->get_string(keys::kNotifications) != "windows"; }

void App::notify(const std::wstring& title, const std::wstring& text, Tray::Balloon kind) {
    ToastSpec spec;
    spec.level = kind == Tray::Balloon::Error ? ToastSpec::Level::Error : kind == Tray::Balloon::Warning ? ToastSpec::Level::Warning : ToastSpec::Level::Info;
    spec.title = title;
    // "✓ Build x64-debug succeeded" / "✗ …": the card's badge says it.
    if (title.rfind(L"✓ ", 0) == 0) {
        spec.level = ToastSpec::Level::Success;
        spec.title = title.substr(2);
    } else if (title.rfind(L"✗ ", 0) == 0) {
        spec.level = ToastSpec::Level::Error;
        spec.title = title.substr(2);
    }
    spec.text = text;
    notify(std::move(spec));
}

void App::notify(ToastSpec spec) {
    if (!kamil_notifications()) {
        const Tray::Balloon kind = spec.level == ToastSpec::Level::Error ? Tray::Balloon::Error
                                   : spec.level == ToastSpec::Level::Warning ? Tray::Balloon::Warning
                                                                             : Tray::Balloon::Info;
        std::wstring text = spec.text;
        if (!spec.code.empty()) text += (text.empty() ? L"" : L"\n") + spec.code;
        tray_.balloon(spec.level == ToastSpec::Level::Success ? L"✓ " + spec.title : spec.title, text, kind);
        return;
    }
    toasts_.show(std::move(spec));
}

void App::schedule_usage_save() { SetTimer(hwnd_, kTimerSaveUsage, 3000, nullptr); }

// ---------------------------------------------------------------------------------------------
// Messages

LRESULT App::handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == Tray::taskbar_created_message() && msg != 0) {
        if (tray_.recreate()) KillTimer(hwnd_, kTimerTray);
        else SetTimer(hwnd_, kTimerTray, 2000, nullptr);
        return 0;
    }
    switch (msg) {
        case WM_HOTKEY:
            // The settings page waits for a new hotkey: Kamil's own ones are that combo, not their action.
            if (launcher_.capturing_hotkey() && (wp == kHotkeyId || wp == kSpellHotkeyId || wp == kNotesHotkeyId)) {
                if (const auto hk = parse_hotkey(wp == kHotkeyId ? hotkey_text_ : wp == kSpellHotkeyId ? spell_hotkey_text_ : notes_hotkey_text_))
                    launcher_.capture_hotkey(hk->mods, hk->vk);
                return 0;
            }
            if (wp == kHotkeyId) {
                // Folders that cannot be watched (e.g. some network shares): rescan when the window opens.
                if (!launcher_.visible() && fs_watcher_.watched() < index_watches_ && GetTickCount64() - files_scanned_at_ > 120'000) scan_files();
                if (!launcher_.visible()) {
                    remember_foreground();
                    before_show();
                    look_at_dialog();
                }
                launcher_.toggle();
            } else if (wp == kSpellHotkeyId) {
                spell_from_hotkey();
            } else if (wp == kNotesHotkeyId) {
                quick_note();
            } else if (wp == kSpellGestureId) {
                spell_from_gesture(static_cast<DWORD>(lp));
            }
            return 0;
        case WM_KAMIL_SHOW:
            show_launcher();
            return 0;
        case WM_KAMIL_TRAY:
            switch (LOWORD(lp)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    toggle_from_tray();
                    break;
                case WM_CONTEXTMENU:
                    show_tray_menu(POINT{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
                    break;
                default:
                    break;
            }
            return 0;
        case WM_KAMIL_APPS_READY: {
            std::unique_ptr<std::vector<Item>> apps(reinterpret_cast<std::vector<Item>*>(lp));
            // An empty result usually means the shell was not ready yet (early autostart): keep the cache.
            if (!apps->empty() || apps_.empty()) set_apps(std::move(*apps));
            return 0;
        }
        case WM_KAMIL_PROGRAMS_READY: {
            std::unique_ptr<std::vector<Item>> programs(reinterpret_cast<std::vector<Item>*>(lp));
            if (!store_.current()->get_bool(keys::kPathPrograms)) return 0;  // turned off meanwhile
            programs_ = std::move(*programs);
            rebuild_items();
            return 0;
        }
        case WM_KAMIL_DISK_HITS:
            on_disk_hits(std::unique_ptr<DiskBatch>(reinterpret_cast<DiskBatch*>(lp)));
            return 0;
        case WM_KAMIL_ICON_READY: {
            std::unique_ptr<IconResult> icon(reinterpret_cast<IconResult*>(lp));
            launcher_.on_icon(*icon);
            return 0;
        }
        case WM_KAMIL_TOOLS_READY: {
            std::unique_ptr<Tools> tools(reinterpret_cast<Tools*>(lp));
            const std::wstring override_path = expand_env(widen(store_.current()->get_string(keys::kDevenvPath)));
            if (!override_path.empty() && tools->report.find(L"dev.devenv_path") == std::wstring::npos) {
                // The startup discovery ran before the settings were read: redo it with the override.
                const HWND target = hwnd_;
                executor_->post([target, override_path] { post_owned(target, WM_KAMIL_TOOLS_READY, new Tools(discover_tools(override_path))); });
            }
            tools_ = std::move(*tools);
            tools_ready_ = true;
            log_line(L"[tools]\n" + tools_.report);
            invalidate_project({});
            rebuild_items();  // command icons come from the tools (devenv)
            if (git_) git_->configure(tools_.git, store_.current()->get_bool(keys::kGitStatus));
            return 0;
        }
        case WM_KAMIL_REPOS_READY: {
            std::unique_ptr<std::vector<RepoInfo>> repos(reinterpret_cast<std::vector<RepoInfo>*>(lp));
            repos_ = std::move(*repos);
            rebuild_items();
            notes_changed();  // "#sen" completes to the projects
            warm_projects();  // safe in the action panel too: it owns copies of what it shows
            return 0;
        }
        case WM_KAMIL_GIT_STATUS: {
            std::unique_ptr<RepoState> state(reinterpret_cast<RepoState*>(lp));
            std::wstring path = state->path;
            RepoState& slot = repo_states_[path];
            if (!state->log_valid && slot.log_valid) {  // a status-only refresh keeps the commits read before
                state->commits = std::move(slot.commits);
                state->log_valid = true;
            }
            slot = std::move(*state);
            launcher_.refresh_footer();
            return 0;
        }
        case WM_KAMIL_FILES_READY:
            on_files_ready(std::unique_ptr<FilesReady>(reinterpret_cast<FilesReady*>(lp)));
            return 0;
        case WM_KAMIL_CONSOLE: {
            std::unique_ptr<ConsoleOutput> out(reinterpret_cast<ConsoleOutput*>(lp));
            on_console_output(*out);
            return 0;
        }
        case WM_KAMIL_FS_CHANGES: {
            std::unique_ptr<std::vector<FsChange>> changes(reinterpret_cast<std::vector<FsChange>*>(lp));
            // What Kamil writes itself is no news. A portable copy may lie in a searched folder: saving the index would
            // change the index, which would be saved again, for ever.
            std::erase_if(*changes, [this](const FsChange& c) {
                return c.type != FsChange::Type::Overflow && (is_in_folder(c.path, paths_.config_dir.native()) || is_in_folder(c.path, paths_.cache_dir.native()));
            });
            if (!changes->empty()) on_fs_changes(*changes);
            return 0;
        }
        case WM_KAMIL_VS_EVENT: {
            std::unique_ptr<VsEvent> e(reinterpret_cast<VsEvent*>(lp));
            on_vs_event(*e);
            return 0;
        }
        case WM_DEVICECHANGE:
            com_ports_stale_ = devices_stale_ = true;  // a serial adapter may have been plugged in or out
            invalidate_project({});
            if (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE) {
                const auto* what = reinterpret_cast<const DEV_BROADCAST_HDR*>(lp);
                if (!what || what->dbch_devicetype == DBT_DEVTYP_VOLUME) SetTimer(hwnd_, kTimerUsbChange, 600, nullptr);  // several come at once
            }
            return TRUE;
        case WM_KAMIL_FILE_CHANGED:
            SetTimer(hwnd_, wp == 1 ? kTimerReadNotes : kTimerReloadSettings, 200, nullptr);  // editors write in several steps
            return 0;
        case WM_KAMIL_USB:
            on_usb(std::unique_ptr<UsbNews>(reinterpret_cast<UsbNews*>(lp)));
            return 0;
        case WM_KAMIL_CALL: {
            std::unique_ptr<std::function<void()>> call(reinterpret_cast<std::function<void()>*>(lp));
            (*call)();
            return 0;
        }
        case WM_KAMIL_NOTES:
            on_notes_io(std::unique_ptr<NotesIo>(reinterpret_cast<NotesIo*>(lp)));
            return 0;
        case WM_KAMIL_NOTIFY: {
            std::unique_ptr<Notification> n(reinterpret_cast<Notification*>(lp));
            notify(n->title, n->text,
                   n->level == Notification::Level::Error     ? Tray::Balloon::Error
                   : n->level == Notification::Level::Warning ? Tray::Balloon::Warning
                                                              : Tray::Balloon::Info);
            return 0;
        }
        case WM_KAMIL_HOST_CHECKED: {
            std::unique_ptr<HostChecked> checked(reinterpret_cast<HostChecked*>(lp));
            on_host_checked(*checked);
            return 0;
        }
        case WM_KAMIL_ASK_PASSWORD: {
            std::unique_ptr<std::wstring> host(reinterpret_cast<std::wstring*>(lp));
            offer_teamviewer_password(*host);
            return 0;
        }
        case WM_TIMER:
            if (wp == kTimerSpellGesture) {
                spell_gesture_tick();
            } else if (wp == kTimerRemoteCheck) {
                check_listed_hosts();
            } else if (wp == kTimerPasteBack) {
                paste_back_now();
            } else if (wp == kTimerReloadSettings) {
                KillTimer(hwnd_, kTimerReloadSettings);
                reload_settings(false);
            } else if (wp == kTimerReadNotes) {
                KillTimer(hwnd_, kTimerReadNotes);
                read_notes();
            } else if (wp == kTimerNotes) {
                notes_tick();
            } else if (wp == kTimerTray) {  // at sign-in there may be no taskbar yet, or one that is too busy to answer
                if (tray_.recreate() || ++tray_tries_ >= 60) {
                    log_line("[tray] " + std::string(tray_tries_ >= 60 ? "no taskbar takes the icon" : "the icon is there now"));
                    tray_tries_ = 0;
                    KillTimer(hwnd_, kTimerTray);
                }
            } else if (wp == kTimerUsbChange) {
                if (!usb_leaving_.empty()) return 0;  // while one is being removed nothing is opened on the others: again in a moment
                KillTimer(hwnd_, kTimerUsbChange);
                look_for_usb(false);
            } else if (wp == kTimerUsbSlow) {
                on_usb_slow();
            } else if (wp == kTimerNotesHold) {  // a finished task leaves its place
                KillTimer(hwnd_, kTimerNotesHold);
                notes_changed();
                if (!notes_held_.empty()) SetTimer(hwnd_, kTimerNotesHold, 120, nullptr);
            } else if (wp == kTimerSaveUsage) {
                KillTimer(hwnd_, kTimerSaveUsage);
                usage_.save(paths_.usage_file());
            } else if (wp == 4) {  // job clock in the footer
                launcher_.refresh_footer();
            } else if (wp == kTimerFileRescan) {
                if (projects_changed_) {
                    projects_changed_ = false;
                    scan_repos();
                }
                // At most one automatic rescan per 30 s, and none that would keep the disk busy for more than a
                // twentieth of the time: a build writing into a search folder asks for one again and again.
                const ULONGLONG since = GetTickCount64() - files_scanned_at_, pause = std::max<ULONGLONG>(30'000, files_scan_ms_ * 20);
                if (since < pause) {
                    SetTimer(hwnd_, kTimerFileRescan, static_cast<UINT>(pause - since), nullptr);
                } else {
                    KillTimer(hwnd_, kTimerFileRescan);
                    scan_files();
                }
            } else if (wp == kTimerSaveIndex) {
                KillTimer(hwnd_, kTimerSaveIndex);
                save_index_cache();
            } else if (wp == kTimerDiskSearch) {
                KillTimer(hwnd_, kTimerDiskSearch);
                if (launcher_.visible() && !launcher_.in_action_panel() && !disk_) start_disk_search();
            } else if (wp == kTimerInside) {
                start_inside();
            } else if (wp == kTimerLan) {
                if (launcher_.visible() && lan_) lan_round();
                else stop_lan();
            } else if (wp == kTimerLanDraw) {
                query_again_for_lan();
            } else if (wp == kTimerIgnore) {
                save_ignore();
            } else if (wp == kTimerRescanApps) {
                apps_provider_.scan_async(hwnd_);
                scan_programs();
                scan_repos();
                // The watches keep the index current; all folders are read again only now and then, or when one of them
                // cannot be watched.
                if (fs_watcher_.watched() < index_watches_ || GetTickCount64() - files_scanned_at_ > kFullScanMs) scan_files();
                scan_conan();
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (lp && std::wstring_view(reinterpret_cast<const wchar_t*>(lp)) == L"ImmersiveColorSet") {
                tray_.set_icon(tray_icon());  // the taskbar may have switched between dark and light
                launcher_.on_system_theme_changed();
                update_console_theme();
            }
            if (lp && std::wstring_view(reinterpret_cast<const wchar_t*>(lp)) == L"Environment") {  // PATH may have changed
                look_at_environment();
                scan_programs();
            }
            return 0;
        case WM_DWMCOLORIZATIONCOLORCHANGED:  // accent color changed
            launcher_.on_system_theme_changed();
            update_console_theme();
            return 0;
        case WM_TIMECHANGE:
            notes_tick();
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
                woken_at_ = GetTickCount64();
                notes_tick();  // what came due while the computer slept
            }
            return TRUE;
        case WM_ENDSESSION:
            if (wp) flush_notes();
            if (wp && usage_.dirty()) usage_.save(paths_.usage_file());
            return 0;
        case WM_CLIPBOARDUPDATE:
            clip_changed_at_ = GetTickCount64();  // read only when the window opens
            clip_dirty_ = true;
            return 0;
        case WM_KAMIL_CONAN_READY:
            on_conan_scanned(std::unique_ptr<ConanScan>(reinterpret_cast<ConanScan*>(lp)));
            return 0;
        case WM_KAMIL_PREVIEW_READY:
            on_file_preview(std::unique_ptr<FilePreview>(reinterpret_cast<FilePreview*>(lp)));
            return 0;
        case WM_KAMIL_PROJECT_READY:
            on_project_ready(std::unique_ptr<ProjectView>(reinterpret_cast<ProjectView*>(lp)));
            return 0;
        case WM_KAMIL_FILES_CHECKED:
            on_files_checked(std::unique_ptr<FileChecks>(reinterpret_cast<FileChecks*>(lp)));
            return 0;
        case WM_KAMIL_DIR_LISTED:
            on_dir_listed(std::unique_ptr<DirListing>(reinterpret_cast<DirListing*>(lp)));
            return 0;
        case WM_DESTROY:
            RemoveClipboardFormatListener(hwnd_);
            if (resume_notice_) UnregisterSuspendResumeNotification(resume_notice_);
            resume_notice_ = nullptr;
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace kamil
