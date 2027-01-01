#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <tuple>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/paths.h"
#include "core/bookmarks.h"
#include "core/remote.h"
#include "core/conan.h"
#include "core/workspaces.h"
#include "core/cmake.h"
#include "core/file_index.h"
#include "core/hotkey.h"
#include "core/item.h"
#include "core/lan.h"
#include "core/notes.h"
#include "core/path_input.h"
#include "core/project_state.h"
#include "core/disk_search.h"
#include "core/search.h"
#include "core/settings.h"
#include "core/text_search.h"
#include "core/version.h"
#include "core/usage.h"
#include "platform/child_process.h"
#include "platform/com_ports.h"
#include "platform/devices.h"
#include "platform/environment.h"
#include "platform/file_dialog.h"
#include "platform/file_watcher.h"
#include "platform/icon_loader.h"
#include "platform/key_hook.h"
#include "platform/net_adapters.h"
#include "platform/net_probe.h"
#include "platform/pc_info.h"
#include "platform/processes.h"
#include "platform/tools.h"
#include "platform/tree_watcher.h"
#include "platform/shell.h"
#include "platform/spell_checker.h"
#include "platform/tray.h"
#include "platform/usb_drives.h"
#include "platform/vs_bridge.h"
#include "ui/spell_window.h"
#include "ui/toast_window.h"
#include "platform/window_focus.h"
#include "providers/apps_provider.h"
#include "providers/repo_provider.h"
#include "ui/console_window.h"
#include "ui/launcher_window.h"
#include "ui/notes_widget.h"

namespace kamil {

// Everything Kamil knows about one CMake project at a given moment (cached briefly).
// What the preview pane shows of a file or folder, read on a background thread.
struct FilePreview {
    std::wstring path;
    ULONGLONG tick = 0;          // GetTickCount64() when read
    bool exists = false;
    bool dir = false;
    uint64_t size = 0;
    FILETIME modified{};
    bool text = false;           // `head` holds the first lines
    bool whole = false;          // the file was read completely (line count known)
    std::wstring head;
    size_t lines = 0;
    size_t folders = 0, files = 0;
    bool truncated = false;      // folder: more entries than were listed
    std::vector<std::pair<std::wstring, bool>> children;  // first entries: name, is folder
};

struct ProjectView {
    std::wstring root;
    std::wstring name;
    std::vector<ConfigurePreset> presets;
    size_t preset = 0;                 // index into presets (valid when !presets.empty())
    bool preset_guessed = false;       // no explicit choice: the most recently configured one
    CodeModel model;
    std::vector<CMakeTarget> executables;
    size_t target = 0;
    std::filesystem::path exe;
    ProjectChoice choice;
    std::wstring com;                  // resolved port, may be empty
    std::wstring com_label;
    std::string args_template;
    std::wstring args;                 // expanded
    std::wstring problem;              // why build/run/debug cannot proceed, empty when ready
    ULONGLONG built_at = 0;            // tick when computed

    const ConfigurePreset* active() const { return presets.empty() ? nullptr : &presets[preset]; }
    std::wstring preset_name() const;
    std::wstring target_name() const;
};

// Reads CMakePresets.json, the codemodel and the serial ports: disk and SetupAPI, so the launcher
// calls it off the UI thread (App::project_view_cached). `choice`: what the user picked for `root`.
ProjectView build_project_view(const std::wstring& root, const ProjectChoice& choice, const std::string& default_args,
                               const std::vector<ComPort>& ports);

// The index a scan built; `scan` is App::file_scan_ of that time.
struct DiskBatch {  // WM_KAMIL_DISK_HITS
    std::shared_ptr<std::atomic<bool>> search;  // which search: its cancel flag
    std::vector<DiskHit> hits;
    DiskProgress progress;
};

struct FilesReady {
    std::shared_ptr<std::atomic<bool>> scan;
    FileIndex index;
    bool more = false;  // without the user's folder, which is still being read
};

struct NotesIo {  // WM_KAMIL_NOTES: notes.md was read or written
    enum class Result { Read, Written, Changed, Failed } result = Result::Read;  // Changed: another program saved it, nothing was written
    std::filesystem::path file;
    bool exists = false;
    bool write = false;
    bool backup = false;  // Written: notes.md.bak was made first
    std::string text;     // Read, Changed: what the file says
    std::string unsaved;  // the first read: notes that could not be written before Kamil closed the last time
    std::wstring error;
};

struct UsbNews {  // WM_KAMIL_USB
    std::vector<UsbDrive> drives;       // those that are plugged in, or the one that was to be removed
    std::optional<EjectResult> result;  // how that went
    bool asked = false;                 // the command waits for them
};

// Whether a remote computer answers (platform/net_probe.h), asked off the UI thread.
struct HostChecked {
    std::wstring host;
    std::optional<HostState> state;
};

// Whether frequently used files still exist, checked off the UI thread.
struct FileState {
    bool exists = false;
    bool is_dir = false;
};
using FileChecks = std::vector<std::pair<std::wstring, FileState>>;

// Target of a Command result that is an answer to copy: a spelling, the meaning of an error code.
inline constexpr std::wstring_view kCopyText = L"copy-text:";

// Expands %VARIABLES% in a path.
std::wstring expand_env(const std::wstring& raw);

class App {
public:
    App();
    ~App();

    // after_install: started by "Kamil: Install / Upgrade" (--after-install), says so instead of "running".
    // install_now: the user agreed already to replace the older Kamil that was running.
    int run(HINSTANCE instance, bool autostart, bool after_install = false, bool install_now = false);

private:
    struct Job;
    static LRESULT CALLBACK wndproc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    bool create_window();
    void ensure_config_files();
    void reload_settings(bool initial);
    void apply_settings(const Settings& s, const std::vector<std::string>& changed, bool initial);
    void report(const LoadResult& r);

    // Settings page (app_settings.cpp)
    SettingsPage settings_page() const;
    void open_settings(const std::string& key = {});
    void change_setting(const SettingRow& row);
    void write_setting(const std::string& key, const std::optional<std::string>& scalar);
    bool commit_settings_text(const std::string& key, std::string patched, const std::string& what);
    void undo_setting();
    void open_setting_in_file(const std::string& key);
    void refresh_settings_page();  // the page shows App's values again (and any error)
    std::string settings_text_;        // settings.yaml as last read or written; the page patches this text
    bool settings_backed_up_ = false;  // settings.yaml.bak is written before the page's first change of a run
    std::shared_ptr<std::atomic<int>> settings_writes_ = std::make_shared<std::atomic<int>>(0);  // writes on the executor
    std::unordered_map<std::string, std::wstring> setting_errors_;  // key -> why the typed value was refused
    // The page's changes in this visit, last on top: the setting and settings.yaml before it.
    std::vector<std::pair<std::string, std::string>> settings_undo_;
    void register_hotkey(const std::string& text);
    void register_spell_hotkey(const std::string& text);  // spell.hotkey
    void register_notes_hotkey(const std::string& text);  // notes.hotkey

    void set_apps(std::vector<Item> apps);
    void rebuild_items();
    void run_query(const std::wstring& query, bool extended = false);  // extended: only more rows at the end
    bool error_query(const std::wstring& query, std::vector<Hit>& hits);  // "err 5"
    void add_error_hits(uint32_t code, bool asked, std::vector<Hit>& hits);  // in front of `hits`

    void on_activate(const Item& item, LaunchMode mode);
    std::vector<Item> actions_for(const Item& item) const;
    void run_action(const Item& parent, const std::wstring& action);
    Footer footer_for(const Item* selected, const Item* action_parent);
    RowInfo row_info(const Item& item) const;
    static std::vector<ListSection> group_actions(std::vector<Item>& actions, const std::wstring& preset = {});
    std::vector<std::wstring> action_keys(const Item& parent, const Item& action) const;
    std::wstring repo_context(const std::wstring& path);
    void scan_repos();
    void scan_programs();
    std::wstring default_repo_action() const;

    // Files and scripts (app_files.cpp)
    void scan_files();
    void on_files_ready(std::unique_ptr<FilesReady> ready);
    void on_fs_changes(const std::vector<FsChange>& changes);
    void apply_fs_change(const FsChange& change, bool replay, bool* changed, bool* rescan);
    void save_index_cache();

    // Custom commands (app_commands.cpp)
    struct UserCommand {
        std::wstring name, run, action, keyword, hotkey, dir, console;
        std::optional<Hotkey> key;  // parsed `hotkey`: works only inside the Kamil window
        bool admin = false, confirm = false;
    };
    void load_user_commands(const Settings& s);
    // A key pressed in the launcher; runs the command bound to it. `selected` is the selected result.
    bool run_command_hotkey(uint32_t mods, uint32_t vk, const Item* selected);
    void add_user_command_items(std::vector<Item>& items) const;
    // `project`: the CMake project an action applies to (the selected one); nullptr: the project used last.
    void run_user_command(size_t index, const std::wstring* input = nullptr, const std::wstring* project = nullptr);
    // The command called `name`, later: a prompt's answer or the console's Run again. settings.yaml may
    // have changed meanwhile, so it is looked up by name and not by its position in the list.
    void run_user_command_named(const std::wstring& name, const std::wstring& input, const std::wstring& project);
    std::map<std::string, std::string> placeholder_values(const std::wstring& input, const std::wstring& project);
    void set_last_project(const std::wstring& root);
    void load_last_project();
    // Ctrl+I is remembered across runs in ui-state.tsv: "preview<TAB>on<TAB>setting". The saved
    // state is used only while appearance.preview still has the value it had then.
    // ui-state.tsv also keeps the way each remote host was opened last: "remote<TAB>host<TAB>rdp".
    void load_ui_state();
    void save_ui_state(bool preview_on);
    void write_ui_state();  // on the executor
    int saved_preview_on_ = -1, saved_preview_setting_ = -1;
    std::map<std::wstring, RemoteVia> remote_last_;  // host -> the way Enter uses

    // Console (app_console.cpp)
    void create_console();
    void update_console_theme();
    void show_console(bool activate);
    // Runs a program with its output in a console tab. `rerun` repeats it (Run again / F5);
    // with `notify_name` the result is also reported as a notification.
    uint64_t start_in_console(const std::wstring& title, const std::wstring& detail, const std::wstring& root, const std::wstring& exe,
                              const std::wstring& args, const std::wstring& dir, std::function<void()> rerun,
                              const std::wstring& notify_name = {}, std::function<void(bool ok)> on_done = {});
    void on_console_output(const ConsoleOutput& out);
    void on_vs_job_console(const VsEvent& e);
    void open_location(const ConsoleTab& tab, const std::wstring& file, int line);
    void open_in_code(const std::wstring& file, int line, int column = 0);
    void goto_in_vs(const std::wstring& root, const std::wstring& file, int line, int column = 0);

    // Diagnostics (app_diagnostics.cpp)
    void report_crashes();
    void write_diagnostics();
    void write_memory(const std::function<void(std::wstring_view, const std::wstring&)>& line) const;
    void record_query_time(double ms);
    // probe: look whether a folder is a CMake project (false for network paths: never touched on the UI thread).
    Item make_file_item(const std::wstring& path, bool is_dir, bool probe = true) const;
    // `counts`: the number of matches of each type for the filter menu, whatever `filter` and the limit leave out.
    void add_file_hits(const std::wstring& query, TypeFilter filter, bool has_card, std::vector<Hit>& hits, TypeCounts& counts);
    std::wstring searched_places() const;
    // Of the used items (usage_.top) the files that no searched folder has, but that exist: path, is it a folder.
    std::vector<std::pair<std::wstring, bool>> used_files_elsewhere(const std::vector<std::wstring>& keys) const;

    // "Search all disks" (app_disks.cpp)
    struct DiskSearch {
        std::wstring query;                         // as typed, trimmed
        std::shared_ptr<std::atomic<bool>> cancel;  // true: give it up
        std::vector<DiskHit> hits;                  // in the order they came: the list only grows at its end
        DiskProgress progress;
        ULONGLONG shown_at = 0;
    };
    std::optional<DiskSearch> disk_;  // the search for the current query, running or done
    std::vector<Item> disk_items_;    // its rows (hits point into it)
    void start_disk_search();
    void stop_disk_search();
    void on_disk_hits(std::unique_ptr<DiskBatch> batch);
    void add_disk_hits(const std::wstring& query, TypeFilter filter, bool only_notes, std::vector<Hit>& hits, std::vector<ListSection>& sections);
    static bool is_disk_row(const Item& item);  // the row that starts it or says how it is going
    void add_search_folder(const std::wstring& path);

    // Kamil over a window for opening or saving a file (app_dialog.cpp)
    std::optional<FileDialog> dialog_;
    std::vector<std::wstring> dialog_folders_;  // open in Explorer
    std::vector<Item> dialog_rows_;             // hits point into it
    void look_at_dialog();
    void leave_dialog();
    size_t add_dialog_hits(std::vector<Hit>& hits, std::vector<ListSection>& sections);
    void add_dialog_projects(std::vector<Hit>& hits, std::vector<ListSection>& sections);
    void order_for_dialog(std::vector<Hit>& hits) const;
    std::wstring dialog_action_name(const Item& item) const;
    bool go_in_dialog(const Item& item, bool choose = true);
    void on_dialog_answer(const FileDialog& d, const std::wstring& path, DialogAnswer answer);

    // "ip tara" (app_lan.cpp): who is in this computer's own networks. Asked when the list is opened, and again while it is open.
    struct LanNet {
        std::wstring id, name;  // of the adapter
        std::wstring network;   // "192.168.1.0/24"
        uint32_t index = 0, own = 0, gateway = 0;
        bool connected = false;
        LanRange range;         // last 0: nobody is asked
    };
    struct LanFound {
        std::wstring net;  // LanNet::id
        LanRow row;
        size_t round = 0;  // in which it answered last
    };
    struct LanSearch {
        std::wstring adapter;  // only this one; empty: all that are hardware
        std::shared_ptr<std::atomic<bool>> cancel;
        std::vector<LanNet> nets;
        std::vector<LanFound> found;
        std::map<std::wstring, size_t> since;  // by network: the round in which it was asked for the first time
        size_t round = 0;
        bool asking = false, drawing = false;
    };
    std::optional<LanSearch> lan_;
    std::wstring lan_only_;                 // for the next one
    LanMemory lan_memory_;                  // ui-state.tsv: "lan<TAB>..."
    bool lan_dirty_ = false;
    std::map<std::wstring, LanRow> lan_rows_;  // by key, of the list
    bool is_lan_query(const std::wstring& query) const;
    bool lan_query(const std::wstring& query, std::vector<Hit>& hits);
    void query_again_for_lan();
    void start_lan(const std::wstring& adapter);
    void stop_lan();
    void lan_round();
    void on_lan_device(const std::wstring& net, const std::wstring& network, const LanDevice& device, size_t round);
    void on_lan_round(size_t round);
    void ask_lan_name(const LanDevice& device);
    void name_lan_device(const MacAddress& mac, std::wstring name);
    Item lan_item(const LanRow& row) const;
    void add_lan_items(std::vector<Item>& items) const;
    std::optional<LanDevice> lan_device(const Item& item) const;
    bool activate_lan(const Item& item);
    std::optional<std::vector<Item>> lan_actions(const Item& item) const;
    bool run_lan_action(const Item& parent, const std::wstring& action);
    bool lan_row_info(const Item& item, RowInfo& info) const;
    bool lan_footer(const Item& item, Footer& f) const;
    bool lan_quick_action(const Item& item, wchar_t key);
    bool add_lan_preview(const Item& item, Preview& pv) const;

    // "Search inside" (app_inside.cpp): a text in the files of one place, or the name of one, without what is left out.
    struct InsidePlace {
        std::wstring root, label;  // root empty: all projects
    };
    struct InsideSearch {
        InsidePlace place;
        std::wstring back_query, back_key;          // where Esc leads
        std::wstring asked, text;                   // typed; what the files below were searched for
        std::shared_ptr<std::atomic<bool>> cancel;  // of the search that is running
        std::vector<TextSearchRequest::Root> roots;
        std::vector<TextFile> files;
        std::vector<std::pair<std::wstring, size_t>> folded;  // their paths as IgnoreRules wants them, and where the parts begin that count
        std::vector<TextName> names;
        size_t read = 0, large = 0;
        bool main_done = false, done = false, full = false;
        bool waiting = false;       // the first lines of a new search have not come yet: `files` are those of the one before
        bool stale = false;         // an option was changed: the same text again
        bool show_ignored = false;  // for this text
        size_t lines = 0, in_files = 0, hidden_lines = 0;  // as listed
        std::wstring keep;          // the row to select when the lines are there
        std::wstring opened;        // the line that was opened last
        ULONGLONG opened_at = 0, started = 0;
        std::vector<Item> rows;     // hits point into it
        std::set<std::wstring> twice;  // names that several of the files have, folded: their folders are named as well
    };
    std::optional<InsideSearch> inside_, last_inside_;
    struct Find {
        std::wstring root, text;
    };
    std::vector<Find> finds_;  // newest first; ui-state.tsv: "find<TAB>root or *<TAB>text"
    std::optional<Item> last_row_;
    std::vector<Item> inside_items_;
    std::wstring show_hidden_for_;  // the search by name shows what is left out for this text
    size_t names_left_out_ = 0;     // by the last search by name
    bool inside_case_ = false, inside_word_ = false;
    static bool is_inside_row(const Item& item);
    InsidePlace all_projects() const;
    InsidePlace inside_place(const Item& item) const;
    std::vector<TextSearchRequest::Root> inside_roots() const;
    SearchScope inside_scope() const;
    void enter_inside(InsidePlace place, std::wstring text);
    void leave_inside();
    void on_hidden();
    void on_scope(ScopeAction action, const Item* selected);
    void show_places();
    bool inside_query(const std::wstring& query);
    void start_inside();
    void stop_inside();
    void on_inside(const std::shared_ptr<std::atomic<bool>>& search, TextBatch& batch);
    void show_inside(bool extended);
    void select_inside(const std::wstring& key);
    void show_earlier_finds();
    void remember_find();
    const Item* last_inside_row();
    void add_inside_rows(const std::wstring& query, TypeFilter filter, bool nothing, size_t ignored, std::vector<Hit>& hits);
    bool activate_inside(const Item& item, LaunchMode mode);
    std::optional<std::vector<Item>> inside_actions(const Item& item) const;
    bool run_inside_action(const Item& parent, const std::wstring& action);
    bool inside_footer(const Item& item, Footer& f) const;
    bool inside_row_info(const Item& item, RowInfo& info) const;
    struct AroundWanted {
        std::wstring key, path;
        int line = 0;
    };
    struct Around {
        std::wstring key;
        PreviewCode code;
    };
    std::vector<Around> around_;  // the lines around hits, for the preview
    AroundWanted around_next_;
    bool around_busy_ = false;
    bool add_inside_preview(const Item& item, Preview& pv);
    void read_around();
    // What is left out of both searches: search.ignore, and what is remembered of it (ui-state.tsv: "ignore<TAB>pattern")
    std::vector<std::wstring> ignore_on_, ignore_off_;
    IgnoreRules ignore_rules_;  // of ignore_on_
    bool gitignore_ = true, ignore_dirty_ = false;
    struct LeftOutRow {
        std::wstring pattern, what;
    };
    struct LeftOutPart {
        std::wstring title;
        std::vector<LeftOutRow> rows;
    };
    std::vector<LeftOutPart> left_out_;  // the open list
    void load_ignore(const Settings& s);
    void apply_ignore();
    void save_ignore();
    void show_left_out(const Item* from);
    std::vector<LeftOutRow> left_out_choices(const std::wstring& path, size_t from, bool is_dir) const;
    std::vector<LeftOutRow> most_lines() const;
    std::vector<LeftOutRow> library_folders() const;
    std::pair<std::vector<Item>, std::vector<ListSection>> left_out_items() const;
    void change_left_out(const std::wstring& action);

    bool projects_touched(const FsChange& change) const;
    void run_detached(std::wstring exe, std::wstring args, std::wstring dir, bool admin, std::wstring title, const wchar_t* verb = nullptr,
                      bool keep_console = false);
    std::wstring python_for(bool windowed) const;
    void run_script(const Item& item, bool admin);
    void edit_file(const Item& item);
    void open_file(const Item& item, LaunchMode mode);
    std::vector<Item> file_actions(const Item& item) const;
    void add_known_folder_items(std::vector<Item>& items) const;
    void add_bookmark_items(std::vector<Item>& items) const;

    // Paths typed or pasted into the search (app_files.cpp): browsing a folder, file:line locations,
    // the copied path as first result.
    std::wstring home_dir() const;
    bool may_block(const std::wstring& path) const;  // network path: not touched on the UI thread
    bool browse_query(const std::wstring& query, std::vector<Hit>& hits);
    bool location_query(const std::wstring& query, std::vector<Hit>& hits);
    void add_clipboard_hit(std::vector<Hit>& hits);

    // "Kamil: Install / Upgrade" (app_install.cpp): a Release build that is not the installed copy
    // and is newer than it (or nothing is installed) offers to copy itself to %LOCALAPPDATA%\Programs\Kamil.
    void refresh_install_offer();  // reads the installed exe's version: at startup and after installing
    void make_install_item();      // install_item_ from install_offer_, in the UI language (rebuild_items)
    void add_install_hit(std::vector<Hit>& hits);
    void run_install();
    std::filesystem::path autostart_exe() const;  // the installed copy when there is one
    std::optional<std::wstring> step_into(const Item& item, const std::wstring& query) const;
    void start_listing(const std::wstring& dir);
    void on_dir_listed(std::unique_ptr<DirListing> listing);
    // Preview pane (Ctrl+I): built from what is known; files and folders are read in the background.
    Preview preview_for(const Item& item);
    void on_file_preview(std::unique_ptr<FilePreview> preview);
    void open_at_line(const std::wstring& file, int line, int column);

    // Conan cache and workspaces (app_workspaces.cpp)
    struct ConanScan {
        std::wstring data_dir;
        std::vector<ConanPackage> packages;
    };
    void scan_conan();
    void on_conan_scanned(std::unique_ptr<ConanScan> scan);
    void add_conan_items(std::vector<Item>& items) const;
    // "conan": packages right after keyword matches (bookmarks), then the rest; "conan fmt": only
    // packages matching "fmt". False when the query is not about Conan.
    bool conan_query(const std::wstring& query, std::vector<Hit>& hits);
    void load_workspaces(const Settings& s, bool report);
    void add_workspace_items(std::vector<Item>& items) const;
    const Workspace* workspace_of(const Item& item) const;  // nullptr: not a workspace result
    void open_workspace(const Item& item, bool check_branches);
    void open_workspace_entry(const WorkspaceEntry& e, std::vector<std::wstring>& missing);
    std::vector<Item> workspace_actions(const Item& item) const;
    bool run_workspace_action(const Item& item, const std::wstring& action);

    // Remote connections (remote:), app_remote.cpp: TeamViewer, Remote Desktop, shared folders
    void load_remote(const Settings& s, bool report);
    RemoteVia remote_way(const std::wstring& host) const;  // what Enter uses: the way used last, else `with`
    // `forced`: "tw" / "rdp" rows; none: the way used last.
    Item make_remote_item(const std::wstring& host, const std::wstring& name, std::optional<RemoteVia> forced, bool saved) const;
    std::vector<std::wstring> known_hosts(std::optional<RemoteVia> via, const std::vector<std::wstring>& with_password) const;
    void save_remote_device(const std::wstring& host, const std::wstring& name);
    void add_remote_items(std::vector<Item>& items) const;
    bool remote_of(const Item& item, RemoteVia* via, std::wstring* host) const;  // false: not a remote result
    const RemoteDevice* remote_device(const std::wstring& host) const;
    bool remote_query(const std::wstring& query, std::vector<Hit>& hits);  // "ip 50", "tw", "rdp ofis", "192.168.1.50"
    // Whether the listed computers answer (remote.show_state): asked on threads a moment after the list
    // of "ip" appears, shown as a tag of the row.
    void check_hosts_soon();
    void check_listed_hosts();
    void on_host_checked(const HostChecked& checked);
    const HostState* host_state(const std::wstring& host) const;  // nullptr: not known (any more)
    static RowTag remote_tag(RemoteVia via, const HostState& state);
    std::wstring remote_footer(const Item& item) const;  // why Enter may not get through, else the subtitle
    void add_remote_preview(const Item& item, Preview& pv) const;  // address and state
    std::vector<Item> remote_actions(const Item& item) const;
    bool run_remote_action(const Item& item, const std::wstring& action);
    void connect_remote(const Item& item);
    void open_remote(const std::wstring& host, RemoteVia via);  // and remembers the way
    void remember_remote_way(const std::wstring& host, RemoteVia via);
    void open_remote_folder(const std::wstring& host);
    void connect_teamviewer(const std::wstring& host, TeamViewerMode mode);
    void connect_rdp(const std::wstring& host, bool full_screen);
    void offer_teamviewer_password(const std::wstring& host);
    void ask_teamviewer_password(const std::wstring& host, const std::wstring& name);
    void before_show();  // refreshes what may have changed while the window was closed

    // Spell check (app_spell.cpp)
    void open_spell(std::wstring text);
    bool spell_query(const std::wstring& query, std::vector<Hit>& hits);  // "yaz <words>"
    void ensure_spell();
    void rebuild_spell_session();
    std::vector<SpellLanguageChip> spell_chips();
    void spell_done(const std::wstring& text, bool paste_back);
    void paste_back_now();
    void remember_foreground();  // the window Kamil is opened over (where Ctrl+Enter pastes back)
    void spell_from_hotkey();                        // spell.hotkey: the clipboard as it is
    void spell_from_gesture(DWORD clipboard_seq);    // Ctrl+C twice / held: waits for the copy
    void spell_gesture_tick();
    // May the copy gesture work over this window? Not over Kamil's own windows and terminals.
    // Runs on the keyboard hook's thread.
    static bool gesture_allowed(HWND foreground, const std::vector<std::wstring>& exclude);
    void announce_update(bool existing_user);  // once per new build: "see Kamil: Help"

    // Notes (app_notes.cpp): the notes page, quick notes, reminders and the widget, all in notes.md
    void load_notes_settings(const Settings& s, bool initial);
    void read_notes();
    void write_notes();
    void on_notes_io(std::unique_ptr<NotesIo> r);
    void keep_unsaved_notes();
    void flush_notes();
    void watch_notes();
    void refresh_notes();  // the window opens: what could not be read, written or watched is tried again
    // Every change can be undone; `run` may run again on what another program wrote meanwhile.
    void change_notes(std::wstring label, std::function<void(NoteBook&)> run);
    void undo_notes();
    void notes_changed();
    uint64_t add_note(const NoteDraft& draft, bool info, const std::wstring& body);
    void on_note_add(const NoteDraft& draft, bool info, const std::wstring& body, bool stay, bool page);
    void on_note_edited(const Note& note);
    void on_note_dropped(uint64_t id, uint64_t other, bool after, bool dragged);
    void delete_note(uint64_t id);
    void finish_note(uint64_t id);
    void note_action(uint64_t id, const std::wstring& action);
    void show_note_days(uint64_t id);
    void open_note(uint64_t id);
    void quick_note(const std::wstring& project = {});  // the search with "not " typed
    std::vector<const Note*> project_notes(const std::wstring& project, const std::vector<Note>& notes) const;  // its open tasks
    std::optional<FileLocation> note_location(const Note& note) const;  // "serial_port.cpp:214" written in it
    void open_note_location(const Note& note);
    bool note_query(const std::wstring& query, std::vector<Hit>& hits);  // "not kartı yarın dene"
    size_t add_note_hits(const std::wstring& query, std::vector<Hit>& hits);  // how many
    void add_note_fallback(const std::wstring& text, std::vector<Hit>& hits);
    bool activate_note(const Item& item);
    std::vector<Item> note_actions(const Item& item) const;
    static std::vector<ListSection> note_action_sections(const std::vector<Item>& actions);
    std::vector<std::wstring> note_action_keys(const Item& parent, const std::wstring& action) const;
    bool run_note_action(const Item& parent, const std::wstring& action);
    Footer note_footer(const Item& item) const;
    RowInfo note_row_info(const Item& item) const;
    void add_note_preview(const Item& item, Preview& pv) const;
    // Tasks whose time has come show a card; the lists are regrouped when a task becomes late and at midnight.
    void notes_tick();
    void schedule_notes_tick();
    void remind_due();  // the cards up to now, before the notes change: a time that has passed when it is set gets none
    void remind(const Note& note);
    void update_widget();  // notes.widget: created with the first note
    void widget_look();
    void widget_menu(uint64_t id, POINT at);
    const NotesView& notes_view() const { return launcher_.notes_view(); }

    // Git actions in Ctrl+K of repositories and git folders (app_git.cpp)
    void add_git_actions(const std::wstring& path, std::vector<Item>& list) const;
    bool run_git_action(const Item& parent, const std::wstring& action);
    void run_git(const std::wstring& repo, const std::wstring& args, bool show_output);
    // "push", or "push -u origin <branch>" for a branch that was never pushed: git refuses the short form.
    std::wstring push_args(const std::wstring& repo) const;
    void after_git(const std::wstring& repo);  // the branch / status shown may have changed
    void check_bookmarks(bool notify_missing);  // logs (and reports) bookmarks whose path does not exist

    // Running programs (apps.bring_running)
    std::wstring exe_of(const Item& item) const;          // the program an app / .exe / .lnk item starts
    bool wants_running_window(const Item& item) const;    // listed in apps.bring_running
    HWND running_window(const Item& item) const;
    bool bring_running(const Item& item);                 // false: not running
    bool run_file_action(const Item& item, const std::wstring& action);
    void add_solution_actions(const std::wstring& dir, std::vector<Item>& list) const;  // "Open X.sln in VS"
    void open_solution(const std::wstring& sln);  // brings the VS that has it open, else starts devenv

    // Projects (app_projects.cpp)
    const ProjectView& project_view(const std::wstring& root, bool fresh = false);
    // While drawing: the last known view (nullptr if none yet); a stale one is rebuilt in the background.
    const ProjectView* project_view_cached(const std::wstring& root);
    void on_project_ready(std::unique_ptr<ProjectView> view);
    void invalidate_project(const std::wstring& root);
    std::vector<Item> project_actions(const Item& repo);
    bool run_project_action(const Item& repo, const std::wstring& action);
    bool quick_action(const Item& item, wchar_t key);
    std::wstring project_context(const std::wstring& root);
    void submit_vs(VsJob::Kind kind, const Item& repo);
    // The selected preset's program, or with `preset_override` another preset's build of
    // `target_override` (empty: the selected target).
    void run_project_exe(const Item& repo, const std::wstring& preset_override, const std::wstring& target_override);
    void on_vs_event(const VsEvent& e);
    const std::vector<ComPort>& com_ports();
    std::wstring job_status() const;
    std::wstring job_title(const Job& job) const;
    void show_jobs();

    // This computer (app_system.cpp): its network adapters, PATH, what it is made of, what is plugged in, Windows' settings.
    // `work` runs on a thread of its own and must not touch App; what it returns runs on the UI thread.
    void in_background(std::function<std::function<void()>()> work);
    void query_again_for(std::initializer_list<const wchar_t*> words);
    void look_ahead();
    void lead_with(std::vector<Hit> rows, const std::wstring& query, std::vector<Hit>& hits);
    void add_system_items(std::vector<Item>& items) const;
    void order_system_hits(const std::wstring& query, std::vector<Hit>& hits);  // "ip": the adapters first
    std::vector<Hit> take_weak_hits(const std::wstring& query, std::vector<Hit>& hits) const;
    void add_own_adapters(const std::wstring& text, std::vector<Hit>& hits);
    bool system_query(const std::wstring& query, std::vector<Hit>& hits);       // "path", "pc", "com", "aygıt", "kill"
    bool path_query(const std::wstring& query, const std::wstring& text, std::vector<Hit>& hits);
    bool pc_query(const std::wstring& query, std::vector<Hit>& hits);
    bool device_query(const std::wstring& query, const std::wstring& text, bool ports, std::vector<Hit>& hits);
    void look_at_network();
    void on_network(const std::vector<NetAdapter>& adapters);
    void look_at_environment();
    void look_at_pc();
    void look_at_devices();
    const NetAdapter* adapter_of(const std::wstring& target) const;
    bool remember_ip(const std::wstring& adapter, const IpSetup& setup);
    bool own_list(const Item& item);  // Ctrl+K on it: a list of its own
    void show_network(const Item& item);
    void set_ip(const std::wstring& target, const IpSetup& to);
    void on_ip_set(const std::wstring& target, const NetAdapter& before, const IpSetup& to, const NetAdapter& now, NetChange result, const std::wstring& error);
    bool in_path(const std::wstring& folder, bool* user = nullptr) const;
    void change_path(const std::wstring& folder, bool add);
    void open_windows_page(const std::wstring& id, bool admin);
    void open_device(const std::wstring& id);
    static bool is_passing_row(const Item& item);  // of a list that is made anew each time: nothing is learned from it
    bool activate_system(const Item& item, LaunchMode mode);
    std::optional<std::vector<Item>> system_actions(const Item& item) const;
    bool run_system_action(const Item& parent, const std::wstring& action);
    std::wstring system_copy_text(const Item& item) const;
    bool system_row_info(const Item& item, RowInfo& info) const;
    bool system_footer(const Item& item, Footer& f) const;
    bool system_quick_action(const Item& item, wchar_t key);
    bool add_system_preview(const Item& item, Preview& pv) const;
    std::vector<NetAdapter> adapters_;
    ULONGLONG network_at_ = 0, pc_at_ = 0;
    bool network_running_ = false, pc_running_ = false, devices_running_ = false;
    bool devices_known_ = false, devices_stale_ = true;
    std::map<std::wstring, std::vector<IpSetup>> ip_used_;  // by adapter, newest first; ui-state.tsv: "ip<TAB>{GUID}<TAB>192.168.1.10/24"
    std::vector<PathFolder> path_folders_;
    std::vector<bool> path_twice_;               // that folder is in it before already
    std::vector<PcFact> pc_;
    std::vector<Device> devices_;
    std::vector<ComPort> port_list_;
    std::vector<Item> system_rows_;              // of the present list (hits point into it)
    std::vector<ListSection> system_sections_;   // its headings
    size_t system_top_ = 0;                      // rows above it: picked for this text before
    std::wstring system_hint_, system_title_;                   // under "No results"

    // The programs that run (app_processes.cpp): "kill", who has a file open, the build that fails because its program runs
    void look_at_programs();
    const RunningProgram* running_program(const Item& item) const;
    bool process_query(const std::wstring& query, std::vector<Hit>& hits);
    void end_program(const RunningProgram& program, bool force);
    void on_program_ended(const RunningProgram& program, EndResult result, bool force);
    bool can_close(const Item& item) const;
    void close_app(const Item& item);
    void ask_who_uses(const Item& item);
    void report_locked_build(const std::wstring& root, const std::wstring& file, VsJob::Kind kind, ToastSpec card);
    std::wstring in_build_folder(const std::wstring& root, const std::wstring& file);
    bool activate_process(const Item& item, LaunchMode mode);
    std::optional<std::vector<Item>> process_actions(const Item& item) const;
    bool run_process_action(const Item& parent, const std::wstring& action);
    bool process_row_info(const Item& item, RowInfo& info) const;
    bool process_footer(const Item& item, Footer& f) const;
    bool add_process_preview(const Item& item, Preview& pv) const;
    std::vector<RunningProgram> running_;
    ULONGLONG programs_at_ = 0;
    bool programs_asking_ = false;
    std::vector<RunningProgram> users_;          // of the file that was asked about

    // USB drives (app_usb.cpp): each volume is a result that opens as a folder; "Safely remove USB drive"
    void look_for_usb(bool asked);
    void on_usb_list(std::vector<UsbDrive> drives);
    void add_usb_items(std::vector<Item>& items) const;
    void add_usb_hits(std::vector<Hit>& hits) const;    // the empty list: one that was plugged in just now comes first
    size_t usb_hits_first(const std::vector<Hit>& hits, size_t from) const;  // how many of those there are
    void order_usb_hits(std::vector<Hit>& hits) const;  // "usb": open it or remove it, whatever is next
    const UsbDrive* usb_of(const Item& item) const;     // of a volume's row
    bool usb_is_new(const UsbDrive& drive) const;
    void usb_opened(const Item& item);  // it, or something on it: not "plugged in just now" any more
    std::vector<Item> usb_actions(const Item& item) const;
    void remove_usb();                            // the only one at once, else it asks which
    void on_usb(std::unique_ptr<UsbNews> news);
    void on_usb_slow();                           // kTimerUsbSlow: tells what is waited for
    void ask_which_usb();
    void eject_usb(std::vector<UsbDrive> drives);
    bool run_usb_action(const Item& parent, const std::wstring& action);
    std::vector<UsbDrive> usb_drives_;            // that are plugged in
    bool usb_listed_ = false;                     // once: what was there when Kamil started is nothing new
    std::unordered_map<std::wstring, ULONGLONG> usb_new_;  // by id: since when, until it is opened
    ULONGLONG woken_at_ = 0;                      // the computer: Windows finds all drives anew then
    bool usb_looking_ = false, usb_asked_here_ = false;  // for the drives; the command was picked in the launcher
    std::vector<UsbDrive> usb_leaving_;           // being removed now, one after the other
    bool usb_watches_off_ = false;                // Kamil let go of folders there: they are watched again afterwards
    void cancel_job(uint64_t id);
    std::vector<Item> job_actions(const std::wstring& root) const;
    bool run_job_action(const Item& parent, const std::wstring& action);
    void update_job_timer();
    void warm_projects();
    bool is_project(const std::wstring& root) const;
    bool is_cmake_dir(const std::wstring& dir) const;  // cached is_cmake_project_root
    std::string vs_choice() const;
    void run_command(const std::wstring& id);
    std::wstring copy_text(const Item& item) const;  // Ctrl+C on a result: its path, address or name
    void show_launcher();                            // from the tray menu or a second start
    void toggle_from_tray();
    void show_tray_menu(POINT at);
    void notify(const std::wstring& title, const std::wstring& text, Tray::Balloon kind);
    void notify(ToastSpec spec);  // Kamil's card, or the Windows balloon when general.notifications is windows
    bool kamil_notifications() const;
    void schedule_usage_save();

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HPOWERNOTIFY resume_notice_ = nullptr;
    HICON icon_ = nullptr;           // window icons
    HICON tray_icons_[2] = {};       // tray: [0] dark taskbar (IDI_KAMIL), [1] light taskbar (IDI_KAMIL_LIGHT)
    HICON tray_icon() const;
    Paths paths_;

    SettingsStore store_;
    std::vector<Diagnostic> diagnostics_;
    std::string hotkey_text_;
    bool hotkey_ok_ = false;

    UsageStore usage_;
    SearchOptions search_options_;
    std::vector<std::wstring> exclude_patterns_;  // folded globs
    std::vector<std::wstring> bring_running_patterns_;  // folded globs (apps.bring_running)

    std::vector<Item> apps_;
    std::vector<RepoInfo> repos_;
    std::unordered_map<std::wstring, ProjectView> projects_;
    mutable std::unordered_map<std::wstring, bool> cmake_dirs_;  // folder -> is a CMake project root
    std::unordered_map<std::wstring, ULONGLONG> project_pending_;  // root -> tick of the background build
    ULONGLONG projects_invalidated_at_ = 0;
    ProjectStateStore project_state_;
    std::vector<ComPort> com_ports_;
    bool com_ports_stale_ = true;
    std::unique_ptr<VsBridge> vs_;
    // Visual Studio jobs: queued and running, in submit order (the bridge runs them one by one).
    struct Job {
        uint64_t id = 0;
        VsJob::Kind kind = VsJob::Kind::Build;
        std::wstring root;
        std::wstring label;   // preset
        std::wstring text;    // latest progress line
        bool running = false;
        bool cancelling = false;
        ULONGLONG queued = 0;
        ULONGLONG started = 0;
    };
    std::vector<Job> jobs_;
    struct LastJob {
        std::wstring text;
        ULONGLONG finished = 0;
        bool ok = false;
    } last_job_;
    // The last finished VS job of each project (by root), for its preview. Not saved.
    struct ProjectJob {
        VsJob::Kind kind = VsJob::Kind::Build;
        std::wstring label;  // preset
        bool ok = false, cancelled = false;
        int64_t finished = 0;  // Unix seconds
        ULONGLONG ms = 0;      // how long it ran
        int errors = 0, warnings = 0;
        std::wstring first_error;  // "main.cpp:12  C2065 'x': undeclared identifier"
        std::wstring error_file;   // where first_error is, absolute; empty when unknown
        int error_line = 0;
    };
    std::unordered_map<std::wstring, ProjectJob> project_jobs_;
    std::unordered_map<std::wstring, RepoState> repo_states_;
    Tools tools_;
    bool tools_ready_ = false;
    std::vector<Item> items_;  // commands + filtered apps; LauncherWindow keeps pointers into it
    std::vector<Item> programs_;  // apps.path_programs: the programs of PATH
    std::unique_ptr<FileIndex> file_index_;
    FileIndex::SearchState file_search_;  // previous keystroke's matches (narrowing while typing)
    std::vector<Item> query_items_;  // file results of the current query (the launcher points into it)
    std::shared_ptr<std::atomic<bool>> file_scan_;  // the running scan (nullptr: none); true: give it up
    bool file_scan_again_ = false;                  // something it may have missed: scan once more
    std::vector<FsChange> fs_during_scan_;          // changes since it started
    std::vector<std::filesystem::path> project_roots_;  // dev.project_roots, as of the last scan_repos()
    RepoScanOptions project_scan_;
    bool projects_changed_ = false;  // a project came or went: look for them again
    ULONGLONG files_scanned_at_ = 0;
    ULONGLONG files_scan_ms_ = 0;      // duration of the last full scan
    uint64_t index_hash_ = 0;          // settings the current file index was built for
    std::vector<std::filesystem::path> index_roots_;  // the folders searched
    size_t index_watches_ = 0;                        // different ones, each with its own watch
    TreeWatcher fs_watcher_;           // keeps file_index_ current between scans
    enum : UINT_PTR { kTimerFileRescan = 5, kTimerSaveIndex = 6, kTimerPasteBack = 7, kTimerSpellGesture = 8, kTimerRemoteCheck = 9,
                      kTimerDiskSearch = 10, kTimerReadNotes = 11, kTimerNotesHold = 12, kTimerNotes = 13, kTimerUsbSlow = 14, kTimerUsbChange = 15, kTimerInside = 16, kTimerIgnore = 17, kTimerLan = 18, kTimerLanDraw = 19 };
    std::vector<float> query_ms_;      // recent search times (ring buffer), for Diagnostics
    size_t query_next_ = 0;
    std::atomic<ULONGLONG> warm_ms_{0};  // written by the warm thread
    bool crashed_last_time_ = false;
    std::vector<UserCommand> user_commands_;
    std::vector<Bookmark> bookmarks_;  // search.bookmarks
    struct Listed {
        std::shared_ptr<const DirListing> listing;
        ULONGLONG at = 0;  // GetTickCount64() when it was listed
    };
    std::vector<Listed> browse_cache_;          // folders listed last ("C:\x\" typed), newest first
    std::wstring browse_pending_;               // folded folder being listed in the background
    std::unordered_map<std::wstring, FilePreview> file_previews_;  // by path; refreshed when older than 10 s
    std::unordered_map<std::wstring, ULONGLONG> preview_pending_;  // path -> tick of the request
    std::wstring preview_next_;                 // waits for a free reader (only the latest request)
    size_t preview_reads() const;               // reads running (not hung)
    void start_preview_read(const std::wstring& path);
    std::unordered_map<std::wstring, FileState> file_states_;  // frequent files (empty search), by path
    ULONGLONG file_check_started_ = 0;          // tick of the running check, 0: none
    void check_frequent_files(std::vector<std::wstring> paths);
    void on_files_checked(std::unique_ptr<FileChecks> checks);
    ULONGLONG clip_changed_at_ = 0;             // last WM_CLIPBOARDUPDATE
    bool clip_dirty_ = false, clip_used_ = false;
    std::optional<Item> clip_item_;             // the copied path as a result
    struct InstallOffer {
        bool upgrade = false;  // a Kamil is installed (older than this build)
        Version installed;
    };
    std::optional<InstallOffer> install_offer_;
    std::optional<Item> install_item_;          // "Kamil: Install / Upgrade", first in the list when offered
    std::vector<Item> error_items_;             // "err 5", "0xC0000135": what the code means
    std::optional<Item> conv_item_;             // "120 kt": the conversion card's item (ItemKind::Conversion)
    std::optional<Conversion> conv_;            // ... and what it shows (preview, Ctrl+K copies)
    std::vector<ConanPackage> conan_;           // dev.conan: packages of the Conan cache
    std::wstring conan_data_;
    ULONGLONG conan_scanned_at_ = 0;
    bool conan_scanning_ = false;
    std::vector<Workspace> workspaces_;
    std::vector<std::wstring> remote_lan_;  // remote.lan, normalized: "192.168.1."
    std::vector<RemoteDevice> remote_;      // remote.devices
    std::wstring teamviewer_exe_;           // from the registry; may not exist
    std::vector<Item> remote_scoped_;       // "ip ..." / "tw ..." / "rdp ..." results (hits point here)
    std::vector<std::wstring> remote_listed_;  // ... and their hosts, first rows only
    struct HostCheck {
        std::optional<HostState> state;  // empty: none yet, or not a LAN address
        ULONGLONG at = 0;                // GetTickCount64() of the answer
        bool running = false;
    };
    std::unordered_map<std::wstring, HostCheck> host_checks_;
    std::set<std::wstring> password_offered_;  // hosts whose "Save password" card was shown
    std::unique_ptr<WindowsSpell> spell_;
    SpellSession spell_session_;
    SpellWindow spell_window_;
    bool spell_window_ok_ = false;
    Toasts toasts_;
    bool toasts_ok_ = false;
    std::vector<std::wstring> spell_active_;  // languages switched on in the window (spell-languages.txt)
    HWND foreground_before_ = nullptr;        // the window Kamil was opened over
    HWND spell_target_ = nullptr;             // where the spell window pastes back
    CopyGestureMode spell_gesture_ = CopyGestureMode::Off;  // spell.copy_gesture
    std::vector<std::wstring> gesture_exclude_;              // spell.gesture_exclude, folded
    struct {
        DWORD seq = 0;           // clipboard sequence number when the gesture was complete
        ULONGLONG since = 0;
        bool copied = false;     // the clipboard has changed since
    } spell_wait_;
    std::string spell_hotkey_text_;
    bool spell_hotkey_ok_ = false;
    std::wstring last_project_;  // CMake project acted on last: target of action commands

    // Notes
    struct NoteChange {
        std::function<void(NoteBook&)> run;
        bool whole = false;  // puts a whole state there: not done on a file that another program changed
    };
    struct HeldNote : HeldTask {
        ULONGLONG until = 0;  // GetTickCount64()
    };
    struct NoteUndo {
        std::wstring label;
        NoteBook before, after;
    };
    NoteBook notes_;
    std::filesystem::path notes_file_;
    struct {
        bool loaded = false, writing = false, backed_up = false;
        bool failed = false;              // the user was told
        bool moved = false;               // notes.file changed: the next read is of another file
        bool vanished = false;            // it was missing or empty at the last look: looked at once more
        bool watched = false;
        std::string disk;                 // the file as last read or written
        std::string sent_text;            // what is being written
        NoteBook base, sent_book;         // the same as notes: changes are done again on top of a file that was changed,
                                          // where a deleted or renamed note is found as it was
        bool kept = false;                // notes.unsaved.md holds what waits: it goes once that is written
        bool kept_read = false;           // the one of the last time was looked at
        size_t sent = 0;                  // ... and how many of the changes it holds
        std::vector<NoteChange> waiting;  // not in the file yet
    } notes_io_;
    std::wstring notes_error_;
    std::vector<NoteUndo> notes_undo_;
    std::vector<HeldNote> notes_held_;
    std::vector<std::wstring> note_keywords_;  // folded
    std::vector<Item> note_items_;             // the open notes, for the search (hits point into it)
    std::optional<Item> note_card_item_;       // "not …": the card's item, or the row that offers to add what was typed
    bool quick_info_ = false;                  // Tab: the quick note is a plain note
    FileWatcher notes_watcher_;
    std::unique_ptr<Executor> notes_thread_;   // its own: a program that starts slowly must not hold up a note
    std::string notes_hotkey_text_;
    bool notes_hotkey_ok_ = false;
    Moment notes_checked_{};                   // reminders up to this minute were shown
    NotesWidget widget_;
    bool widget_ok_ = false;
    WidgetSpot widget_spot_;                   // ui-state.tsv: "widget<TAB>x<TAB>y<TAB>width<TAB>rows"

    // Hotkeys with the Windows key go through a keyboard hook (Windows reserves many of them).
    KeyHook key_hook_;
    std::vector<KeyHook::Binding> hook_main_;
    std::vector<KeyHook::Binding> hook_spell_;  // spell.hotkey when it has the Windows key
    std::vector<KeyHook::Binding> hook_notes_;  // ... and notes.hotkey
    bool update_key_hook();

    ConsoleWindow console_;
    struct ConsoleRun {
        std::unique_ptr<ChildProcess> proc;  // programs Kamil started for the tab
        std::function<void()> rerun;
        uint64_t vs_job = 0;                 // build tabs: the VS job behind it (Stop cancels it)
        std::wstring notify_name;
        std::function<void(bool ok)> on_done;  // after the program exited
    };
    std::unordered_map<uint64_t, ConsoleRun> console_runs_;  // by tab id
    std::unordered_map<uint64_t, uint64_t> job_tabs_;        // VS job id -> tab id
    std::unordered_map<uint64_t, std::tuple<std::wstring, int, int>> pending_goto_;  // GoTo job -> file, line, column
    std::unordered_map<uint64_t, std::wstring> pending_solution_;             // OpenSolution job -> .sln
    std::thread warm_;  // pre-reads CMake presets and File API replies so Ctrl+K opens instantly
    std::atomic<bool> warm_cancel_{false};

    LauncherWindow launcher_;
    Tray tray_;
    int tray_tries_ = 0;
    FileWatcher watcher_;
    AppsProvider apps_provider_;
    RepoProvider repo_provider_;
    std::unique_ptr<GitService> git_;
    std::unique_ptr<IconLoader> icon_loader_;
    std::unique_ptr<Executor> executor_;
};

}  // namespace kamil
