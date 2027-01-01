#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/line_edit.h"
#include "core/notes.h"
#include "core/search.h"
#include "core/units.h"
#include "platform/icon_loader.h"
#include "platform/shell.h"
#include "ui/note_art.h"
#include "ui/renderer.h"

namespace kamil {

struct LauncherStyle {
    int width = 750;          // DIPs
    int max_rows = 8;
    int font_size = 14;       // DIPs, result titles
    int position = 22;        // top edge, percent of the work area height
    bool animations = true;
    bool remember_query = false;
    bool hide_on_focus_loss = true;
    bool footer = true;
    bool preview = false;     // preview pane at the right (Ctrl+I); the window widens by 170
    std::string theme = "auto";   // auto | dark | light
    std::string accent = "auto";  // auto | #rrggbb
};

// A key hint in the footer, drawn as a keycap chip plus a label ("[Alt+B] Build"). Clicking it
// does what the key does.
struct FooterHint {
    enum class Do { None, Activate, Actions, Back, Complete, Quick, Key };
    std::wstring key;    // "Alt+B", "Enter", "Ctrl+K"
    std::wstring label;  // "Build"
    Do action = Do::None;
    wchar_t letter = 0;  // Do::Quick: the Alt+letter passed to quick_action
    bool button = false;  // Do::Quick: a button of its own as well, not only while Alt is held
    // Do::Key: a click does what this key does.
    WPARAM vk = 0;
    bool ctrl = false, shift = false, alt = false;
};

// Extra information drawn at the right end of a result row: tags (branch, changes, preset) and the
// user's alias for it. The item kind ("Project", "File" ...) is drawn by the launcher itself.
struct RowTag {
    enum class Tone { Normal, Green, Orange };
    std::wstring text;
    Tone tone = Tone::Normal;
};

struct RowInfo {
    std::wstring kind;  // instead of the name of the item's kind: "USB" and not "Folder"
    std::vector<RowTag> tags;
    std::wstring alias;  // search.aliases entry that opens this item, shown as a chip
};

// A heading drawn above the result `first` ("Frequently used", "Results  12"). Not selectable.
struct ListSection {
    size_t first = 0;
    std::wstring title;
    std::wstring note;  // right-aligned, e.g. the number of results
};

// Preview pane (Ctrl+I): details of the selected result. The launcher draws the item's own icon,
// title and subtitle; App supplies the rest from what it already knows (file contents are read
// in the background, so a first call may come without them).
struct PreviewMeta {
    std::wstring key, value;
    RowTag::Tone tone = RowTag::Tone::Normal;
};
struct PreviewLine {
    std::wstring mono;  // commit hash ...
    std::wstring text;
    std::wstring note;  // right-aligned, dimmed
    wchar_t glyph = 0;  // Segoe MDL2 icon, e.g. folder / document
};
// A strip at the top of a project's preview: the VS job running now, or the last one that
// finished, readable at a glance (Stitch review: "pass / fail in half a second").
struct PreviewStatus {
    enum class State { None, Running, Success, Failure, Cancelled };
    State state = State::None;
    std::wstring title;   // "Build x64-debug failed"
    std::wstring detail;  // "1 error · 0 warnings · 3 s · today 19:10"
    std::wstring code;    // the first error, in the monospaced font
};
struct PreviewCode {  // the lines of a file around one that was found
    int first = 0;                    // number of lines[0]
    int line = 0;                     // the one that was found
    std::vector<std::wstring> lines;
    std::vector<uint16_t> positions;  // of what was found in it
};
struct Preview {
    PreviewStatus status;
    std::optional<PreviewCode> around;
    std::wstring code;                 // first lines of a text file
    std::vector<PreviewMeta> meta;     // "Details"
    std::wstring list_title;           // "Contents" ...
    std::vector<PreviewLine> list;
    std::wstring note;                 // dimmed line at the end ("Loading…")
};

// Type filter in the search header (Ctrl+P / Ctrl+Shift+P): narrows the results to one kind.
// Back to All every time the window opens.
enum class TypeFilter : uint8_t { All, App, Project, File, Folder, Command };
inline constexpr size_t kTypeFilters = 6;
using TypeCounts = std::array<size_t, kTypeFilters>;  // results per filter, All first

inline TypeFilter type_filter_of(ItemKind kind) {
    switch (kind) {
        case ItemKind::App: return TypeFilter::App;
        case ItemKind::Repo: return TypeFilter::Project;
        case ItemKind::File: return TypeFilter::File;
        case ItemKind::Folder: return TypeFilter::Folder;
        default: return TypeFilter::Command;
    }
}
const wchar_t* type_filter_name(TypeFilter filter);

// "Search inside": the search box looks into the files of one place and not for names. A chip at the left says where, a
// button at the right what is left out.
struct SearchScope {
    std::wstring label;        // "sensor", "All projects"
    std::wstring placeholder;
    std::wstring other;        // what Tab does: "All projects"; empty: nothing
    bool other_of_row = false;  // ... and only with a file selected: "Only its project"
    std::wstring ignore;       // the button: "Left out 3"
    bool ignoring = false;     // something is left out
};
enum class ScopeAction { Enter, Leave, Switch, Pick, Ignore };  // Ctrl+F; Esc, ×; Tab; the chip; the button, Alt+X

// A list as drawn: section headings and rows, with their offset from the top of the list.
struct LauncherEntry {
    int hit = -1;      // row: index into the hits
    int section = -1;  // heading: index into the sections
    float y = 0, h = 0;
};

// Settings page (Kamil: Settings), drawn in place of the results. App builds it from the schema;
// the launcher draws a control per row, animates it and reports what the user changed. It knows
// nothing about settings.yaml.
struct SettingRow {
    enum class Control {
        Toggle,  // on / off switch
        Choice,  // segmented control (a cycler when the labels do not fit)
        Number,  // − value +
        Color,   // "auto" and colour swatches
        Text,    // a value typed in place: hotkeys, paths, commands
        List,    // a list of texts (folders, patterns): opens below the row, items edited in place
        File,    // lists of objects: opened in settings.yaml
    };
    std::string key;                    // "appearance.theme"
    size_t section = 0;                 // index into SettingsPage::sections
    std::wstring title, description;
    Control control = Control::Text;
    bool on = false;                    // Toggle
    std::vector<std::wstring> choices;  // Choice: labels; Color: "auto" first, then "#rrggbb"
    size_t choice = 0;                  // Choice, Color
    int64_t number = 0, min = 0, max = 0, step = 1;  // Number
    std::wstring text;                  // Text: the value as written; List, File: a summary ("3 entries")
    std::vector<std::wstring> items;    // List
    std::wstring placeholder;           // Text: shown dimmed when the value is empty ("found automatically")
    bool keycaps = false;               // Text: a hotkey, drawn as key caps ("Alt" "Space")
    std::wstring default_text;          // the default as shown ("Auto", "750", "Alt+Space")
    bool modified = false;              // differs from the default: a dot before the title
    std::wstring note;                  // when a change takes effect, if not at once ("after a restart")
    std::wstring error;                 // why the last typed value was rejected
};
struct SettingsSection {
    std::wstring title;
    wchar_t glyph = 0;  // Segoe MDL2 Assets
};
struct SettingsPage {
    std::vector<SettingsSection> sections;
    std::vector<SettingRow> rows;  // ordered by section
    std::wstring undo;             // title of the setting Ctrl+Z puts back; empty: nothing to undo
};

struct Footer {
    bool all = false;                // every hint is a button (the notes page); else Enter and one more
    std::wstring left;               // context: git branch and preset, or the running job
    std::vector<FooterHint> hints;   // most important first; trailing ones are dropped when space runs out
    bool quiet = false;              // a job is running: no "[Alt] shortcuts" hint beside it
};

// Notes: App owns them and the file they are in. The launcher shows them and tells App what the user does.
struct NotesView {
    std::vector<Note> notes;             // in the order of the file
    std::vector<HeldTask> held;          // finished a moment ago: still in their place, struck through
    bool is_held(uint64_t id) const {
        for (const HeldTask& h : held)
            if (h.before.id == id) return true;
        return false;
    }
    const Note* find(uint64_t id) const {
        for (const Note& n : notes)
            if (n.id == id) return &n;
        return nullptr;
    }
    std::vector<std::wstring> projects;  // names that "#pro" completes to
    bool can_undo = false;
    std::wstring error;                  // notes.md could not be read
};
enum class NoteTab : uint8_t { Tasks, Info, Done };

// A quick note typed into the search ("not kartı yarın dene"): what Enter adds, drawn as a card.
struct NoteCard {
    NoteDraft draft;
    bool info = false;
    size_t offset = 0;  // where the note begins in the search text, after "not "
};
inline constexpr std::wstring_view kNewNoteKey = L"note:new";  // Item::key of the card

class LauncherWindow {
public:
    struct Callbacks {
        std::function<void(const std::wstring& query)> query_changed;
        std::function<void(const Item& item, LaunchMode mode)> activate;
        std::function<void(const Item& item, uint32_t size_px)> need_icon;
        std::function<void(const Item& item)> copy_item;
        // Action panel (Ctrl+K): the actions of an item, and running one of them.
        std::function<std::vector<Item>(const Item& item)> actions_for;
        std::function<void(const Item& item, const Item& action)> run_action;
        // An item with a list of its own in place of its actions (show_list): true when App has shown it.
        std::function<bool(const Item& item)> own_list;
        // Footer text for the selected item (nullptr when nothing is selected).
        std::function<Footer(const Item* selected, const Item* action_parent)> footer;
        // Alt+letter on a result (D = debug, B = build, R = run). Returns true if handled.
        std::function<bool(const Item& item, wchar_t key)> quick_action;
        // Keys of the user's commands (kMod* + virtual key), checked before Kamil's own keys.
        // `selected` is the selected result (nullptr if none). Returns true if a command ran.
        std::function<bool(uint32_t mods, uint32_t vk, const Item* selected)> command_hotkey;
        // '\' typed at the end of the search: the new search text to step into the selected folder
        // (unchanged: swallow the key), or nullopt to type the '\'.
        std::function<std::optional<std::wstring>(const Item& selected, const std::wstring& query)> step_into;
        // Tags and alias of a result row. Called while drawing: must not touch the disk.
        std::function<RowInfo(const Item& item)> row_info;
        // Action panel: groups `actions` in place (stable) and returns their headings ("Open", "Git" ...).
        std::function<std::vector<ListSection>(const Item& parent, std::vector<Item>& actions)> group_actions;
        // Keys that run an action directly from the results ("Alt" "B"), drawn at the right of its row.
        std::function<std::vector<std::wstring>(const Item& parent, const Item& action)> action_keys;
        // Preview pane of a result. Called while drawing: must not touch the disk.
        std::function<Preview(const Item& item)> preview;
        // Ctrl+I turned the preview pane on or off.
        std::function<void(bool on)> preview_toggled;
        // F1 page: the user's command keys (settings.yaml → commands: hotkey), label and key caps.
        std::function<std::vector<std::pair<std::wstring, std::vector<std::wstring>>>()> user_shortcuts;
        // Settings page: the user changed a value (`row` holds the new state), reset one to its
        // default, or wants settings.yaml at a setting ("" = the top of the file). App answers a
        // change with update_settings().
        std::function<void(const SettingRow& row)> setting_changed;
        std::function<void(const std::string& key)> setting_reset;
        std::function<void(const std::string& key)> setting_open;
        // Settings page closed (Esc): App puts the results back.
        std::function<void()> settings_closed;
        // Ctrl+, : open the settings page.
        std::function<void()> open_settings;
        // The user closed the edit box of a refused value: App forgets that error.
        std::function<void(const std::string& key)> setting_error_seen;
        std::function<void()> setting_undo;  // Ctrl+Z: the page's last change goes back
        // Notes. App changes them and answers with set_notes().
        std::function<void(NoteTab tab)> open_notes;  // the button in the header, Ctrl+N with nothing typed
        // Enter on the card. `stay`: Shift+Enter, the window stays open for the next one. `page`: from the notes page.
        std::function<void(const NoteDraft& draft, bool info, const std::wstring& body, bool stay, bool page)> note_add;
        std::function<void(const Note& note)> note_edited;                                 // the text, day, priority or project was typed anew
        std::function<void(uint64_t id, const std::wstring& action)> note_action;          // "note-done", "note-day" ...: as in its Ctrl+K list
        std::function<void(uint64_t id, uint64_t other, bool after, bool dragged)> note_dropped;  // beside another one: Ctrl+Up / Down, or dragged
        std::function<void()> note_undo;
        std::function<void(bool info)> note_kind;  // Tab on the card: task or plain note
        std::function<void(const std::wstring& id)> run_command;  // a command of the ⚙ menu ("settings-page", "quit")
        std::function<void(ScopeAction action, const Item* selected)> scope;
        std::function<void()> hidden;  // the window has closed
        std::function<void()> chip_closed;  // the × of set_chip(), or Backspace before it
    };

    bool create(HINSTANCE instance, Callbacks callbacks);
    void destroy();

    void apply_style(const LauncherStyle& style);
    // The remembered Ctrl+I state of the last run; call while the window is hidden.
    void set_preview(bool on) {
        preview_on_ = on;
        layout();
    }
    // `card`: a conversion drawn as a large card in place of the first hit (ItemKind::Conversion).
    // `extended`: the list shown so far with more rows at its end; the selection and the scroll position stay.
    void set_results(std::vector<Hit> hits, std::vector<ListSection> sections = {}, std::optional<Conversion> card = std::nullopt,
                     bool extended = false);
    void on_icon(const IconResult& icon);
    void on_system_theme_changed();
    void clear_icons();

    void show();
    void hide();
    void toggle() { visible() ? hide() : show(); }
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    HWND hwnd() const { return hwnd_; }
    // GetTickCount64() of the last hide, used to ignore the tray click that caused the hide.
    uint64_t hidden_at() const { return hidden_at_; }
    const std::wstring& query() const { return edit_.text(); }
    TypeFilter type_filter() const { return type_filter_; }
    // A second line under "No results", e.g. which folders were searched, and other words for the first; call before set_results().
    void set_empty_hint(std::wstring text, std::wstring title = {}) {
        empty_hint_ = std::move(text);
        empty_title_ = std::move(title);
    }
    void type(std::wstring text, size_t caret = std::wstring::npos);  // as if it was typed into the empty search
    // Number of results per type, shown in the filter menu; call before set_results().
    void set_type_counts(const TypeCounts& counts) { type_counts_ = counts; }
    void set_version_text(std::wstring text) { version_text_ = std::move(text); }  // "Kamil 2.1.0.40 (1a2b3c4)": the ⚙ menu's last line
    bool in_action_panel() const { return mode_ != Mode::Results; }
    size_t selected_index() const { return selected_; }
    bool has_results() const { return !hits_.empty(); }
    // The key of the row the user moved to (empty while the first row is selected), and selecting it
    // again after the same search was refreshed: a scan that ends must not move the selection.
    std::wstring moved_key() const;
    void select_key(const std::wstring& key);
    // A short message in place of the footer's context ("Copied: C:\\src"). `undo`: with a button for Ctrl+Z.
    void flash(std::wstring text, bool ok = true, bool undo = false);
    // The item whose action panel / pick list is open, or nullptr.
    const Item* action_parent() const { return mode_ == Mode::Actions && visible() ? &action_parent_ : nullptr; }

    // Shows `items` as a pickable list for `parent` in the action pane at the right; the results stay
    // visible at the left.
    // `typed`: turns the filter text into a row of its own, shown first ("3 gün sonra" in the list of days).
    using TypedRow = std::function<std::optional<Item>(const std::wstring& text)>;
    // `selected`: the row that Enter takes at first.
    void show_list(const Item& parent, std::vector<Item> items, std::wstring placeholder, std::vector<ListSection> sections = {}, TypedRow typed = {}, size_t selected = 0);
    // New rows for the list that is open: one of them was switched on or off. The scroll position stays, and the selection,
    // or the row `select` (its target) has it.
    void update_list(std::vector<Item> items, std::vector<ListSection> sections, const std::wstring& select = {});
    // Re-opens the action panel of `parent` (e.g. after a choice was made in a list).
    void reopen_actions(const Item& parent);
    // Lets the user edit one line of text; Enter calls `done`, Esc returns to the results.
    void prompt(const Item& parent, std::wstring placeholder, std::wstring initial, std::wstring help,
                std::function<void(const std::wstring&)> done);
    void back_to_results() { close_actions(); }  // from a panel, a list or a prompt
    void refresh_footer();  // re-query the footer (e.g. git status arrived)
    void set_scope(std::optional<SearchScope> scope);  // call before type()
    bool scoped() const { return scope_.has_value(); }
    // Before the text, without a place to search in: what Enter is for now ("Save As"), and what to type. Empty: nothing.
    void set_chip(std::wstring label, std::wstring placeholder);

    // Settings page in place of the results (opens the window if needed); `key` is selected.
    void show_settings(SettingsPage page, const std::string& key = {});
    // A new page after a change or a reload of settings.yaml; the selection and scroll stay.
    void update_settings(SettingsPage page, const std::string& select = {});
    // A hotkey row waits for keys: App hands it the combos it owns (RegisterHotKey eats them).
    bool capturing_hotkey() const { return mode_ == Mode::Settings && st_.capturing; }
    void capture_hotkey(uint32_t mods, uint32_t vk);
    bool in_settings() const { return mode_ == Mode::Settings && visible(); }

    // Notes page in place of the results (opens the window if needed); `select`: a note's id.
    void show_notes(NoteTab tab, uint64_t select = 0);
    void set_notes(NotesView view);         // shown now or the next time the page opens
    void edit_note(uint64_t id);            // its line becomes a text field
    void search_notes(std::wstring text);   // as if it was typed on the page
    void glow_note(uint64_t id);            // lights up for a moment: it was added or changed
    bool in_notes() const { return notes_page_ && visible(); }
    NoteTab note_tab() const { return nt_.tab; }
    const NotesView& notes_view() const { return nt_.view; }
    void set_note_card(std::optional<NoteCard> card) { note_card_ = std::move(card); }  // call before set_results()

private:
    struct Palette {
        D2D1_COLOR_F surface, raised, border, accent, accent_tint, text, text_secondary, text_tertiary, text_path, red, divider, selection, hover, fill, accent_text, caret,
            text_selection, green, orange;
        float shadow_alpha;
    };
    struct Icon {
        ComPtr<ID2D1Bitmap1> bitmap;
        uint64_t generation = 0;
        uint32_t size = 0;
        std::vector<uint32_t> pixels;
        bool failed = false;
        bool pale = false;  // mostly white (generic document): a tile in the light theme, dimmed in the dark
    };

    // Help: the F1 key list; Settings, Notes: pages in place of the results. The action pane (Actions) also opens over the notes.
    enum class Mode { Results, Actions, Input, Help, Settings, Notes };

    static LRESULT CALLBACK wndproc(HWND, UINT, WPARAM, LPARAM);
    void open_actions();
    void enter_overlay();  // keeps copies of the results shown behind the panel / prompt
    void close_actions();
    void filter_actions();
    void complete();
    void draw_footer(ID2D1DeviceContext* dc);
    // Key boxes ("Ctrl" "K") from `x`; returns the right edge.
    float draw_keys(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::vector<std::wstring>& keys, float x, float mid,
                    bool prominent);
    float keys_width(const std::vector<std::wstring>& keys);
    void set_alt_held(bool held);
    std::wstring header_hint(std::vector<std::wstring>* keys) const;  // "Complete" + Tab, "Browse" + '\'
    FooterHint header_click_;            // what a click on it does; Do::None: it is not shown
    D2D1_RECT_F header_click_at_{};
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    bool on_key(WPARAM vk, bool alt);
    void on_char(wchar_t ch);
    void text_changed();
    LineEdit& active_edit();  // the panel's filter while it is open, else the search box
    void move_selection(int delta, bool wrap = true);
    void ensure_visible();
    void activate(size_t index, LaunchMode mode);
    LaunchMode mode_from_keyboard() const;

    void update_dpi(float dpi);
    void create_text_formats();
    void update_palette();
    void layout();
    int window_y() const;  // its top on the screen, for its present height
    void place_window();
    void render();
    void draw_row(ID2D1DeviceContext* dc, size_t index, float y);
    void draw_code_row(ID2D1DeviceContext* dc, size_t index, float y);  // Item::code
    void draw_card(ID2D1DeviceContext* dc, size_t index, float y);
    // The note that Enter would add; `tint`: its box is the selected one.
    void draw_note_card(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const NoteCard& card, const std::wstring& body, float left, float right, float y,
                        bool selected);
    float draw_note_chips(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const NoteDraft& draft, size_t body_lines, float x, float right, float top);
    NoteColors note_colors() const;
    void draw_section(ID2D1DeviceContext* dc, const ListSection& section, float y);
    bool draw_panel(ID2D1DeviceContext* dc, double now);  // true: the selection still glides
    float item_head(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const Item& item, float left, float y, float width);
    // Beside the preview or the action pane the rows of the narrow list are short: icon and title.
    bool split() const { return preview_on_ || mode_ == Mode::Actions; }
    bool preview_shown() const { return preview_on_ && !notes_page_; }
    void draw_raised(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, D2D1_RECT_F rect);  // shadow, surface, border
    void draw_fade(ID2D1DeviceContext* dc, D2D1_RECT_F rect, D2D1_COLOR_F color);
    float draw_type_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid);  // returns its left edge
    void draw_type_menu(ID2D1DeviceContext* dc);
    float draw_scope_chip(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::wstring& label, float left, float mid);  // returns its right edge
    float draw_ignore_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid);  // returns its left edge
    enum class ScopePart : uint8_t { None, Chip, Close, Ignore };
    ScopePart scope_part_at(int x_px, int y_px) const;
    void scope_action(ScopeAction action);
    static Item code_head(const Item& item);  // a line that was found, by its place: "uart.c:48"
    // The ⚙ button at the right of the search box and its menu: Kamil's own commands (what the
    // tray menu used to hold), drawn like the type menu.
    float draw_gear_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid);  // returns its left edge
    void draw_app_menu(ID2D1DeviceContext* dc);
    void set_app_menu(bool open);
    void run_app_menu(int row);
    float app_menu_height() const;
    int app_menu_row_at(int x_px, int y_px) const;  // -1: not on a command
    bool on_gear_button(int x_px, int y_px) const;
    void set_type_filter(TypeFilter filter);
    void cycle_type_filter(int delta);
    void set_type_menu(bool open);
    void toggle_preview();
    struct HelpRow {
        std::wstring label;
        std::vector<std::wstring> keys;
        bool context = false;  // a key of the selected result
    };
    struct HelpBlock {
        std::wstring title;
        std::vector<HelpRow> rows;
    };
    std::vector<HelpBlock> build_help(const Item* selected);
    struct HelpMetrics {
        float heading_top, heading_h, heading_gap, row_h, row_gap;
    };
    HelpMetrics help_metrics(bool compact) const;
    float help_height(const std::vector<HelpBlock>& blocks, size_t extra_rows = 0, bool compact = false) const;
    void enter_help();
    void leave_help();
    void draw_help(ID2D1DeviceContext* dc, float top);
    void draw_preview(ID2D1DeviceContext* dc, float top, float bottom);
    bool empty_notice() const;  // "No results" row instead of the list
    void draw_icon(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const Item& item, float x, float y, float size);
    // `marks`: the words of a note that were understood, in the accent colour; `quiet`: that many characters at the
    // start step back (the "not " of a quick note).
    void draw_line_edit(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const LineEdit& edit, float* scroll, IDWriteTextFormat* format,
                        D2D1_RECT_F box, const std::wstring& placeholder, bool focused, const std::vector<NoteSpan>* marks = nullptr, size_t quiet = 0);
    size_t first_visible_row() const;
    size_t first_numbered_row() const;     // hit index of the topmost fully visible row
    // Draws a rounded "chip" with `text` ending at `right`; returns its left edge.
    float draw_chip(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, const std::wstring& text, IDWriteTextFormat* format,
                    float right, float mid, D2D1_COLOR_F fill, D2D1_COLOR_F color, float pad, float radius, float max_w = 0.f);
    ID2D1Bitmap1* icon_for(const Item& item);
    ID2D1StrokeStyle* round_cap();  // device independent, created once
    ID2D1PathGeometry* icon_geometry(wchar_t glyph, float* view, uint32_t* rgb);  // nullptr: no Fluent icon
    int row_at(int x_px, int y_px) const;
    int panel_row_at(int x_px, int y_px) const;
    int type_menu_row_at(int x_px, int y_px) const;  // -1: not on a row
    bool on_type_button(int x_px, int y_px) const;
    bool in_panel(int x_px, int y_px) const;
    int hint_at(int x_px, int y_px) const;
    void run_hint(const FooterHint& hint);
    void restart_caret();

    float px(float dip) const { return dip * dpi_ / 96.f; }
    float s(float v) const { return v * static_cast<float>(style_.font_size) / 14.f; }

    HWND hwnd_ = nullptr;
    Callbacks cb_;
    LauncherStyle style_;
    Renderer renderer_;
    std::unordered_map<wchar_t, ComPtr<ID2D1PathGeometry>> icon_geometry_;
    ComPtr<ID2D1StrokeStyle> round_cap_;  // Fluent icons, by glyph code
    float dpi_ = 96.f;
    Palette pal_{};
    bool dark_ = true;

    ComPtr<IDWriteTextFormat> fmt_input_, fmt_title_, fmt_subtitle_, fmt_hint_, fmt_letter_, fmt_glyph_, fmt_symbol_, fmt_footer_, fmt_key_,
        fmt_kind_, fmt_tag_, fmt_alias_, fmt_action_, fmt_pv_title_, fmt_code_, fmt_card_, fmt_card_small_;
    ComPtr<IDWriteInlineObject> ellipsis_title_, ellipsis_subtitle_;

    LineEdit edit_;
    float input_scroll_ = 0.f;
    bool caret_on_ = true;

    Mode mode_ = Mode::Results;
    Item action_parent_;               // item whose actions are shown
    std::wstring placeholder_;         // filter hint of the panel / search box hint in Input mode
    std::function<void(const std::wstring&)> input_done_;
    std::wstring saved_query_;         // search text restored when leaving the action panel
    size_t saved_selected_ = 0;
    float saved_scroll_ = 0;
    // While the panel or a prompt is open App may rebuild its items: the results shown behind it
    // are copies, and hits_ point into these.
    std::vector<Item> backdrop_items_;
    std::vector<Hit> backdrop_hits_;
    std::vector<ListSection> backdrop_sections_;
    std::vector<Item> prompt_items_;   // Input mode: the "Press Enter to save" row

    // Action pane (Ctrl+K and every pick list): the right side of the window, between search box and footer.
    struct ActionPanel {
        std::vector<Item> items;
        std::vector<ListSection> sections;      // of `items`
        std::vector<Hit> hits;                  // filtered, pointing into `items`
        std::vector<ListSection> hit_sections;  // only while the filter is empty
        std::vector<LauncherEntry> entries;
        std::vector<size_t> row_entry;
        size_t selected = 0;
        float scroll_y = 0, content_h = 0, view_h = 0;
        float row_h = 34.f, filter_h = 42.f;
        float head_h = 0;    // the item's name above the filter; 0: its row at the left says it
        LineEdit edit;
        float edit_scroll = 0;
        D2D1_RECT_F rect{};  // DIPs, window coordinates
        float list_top = 0;
    };
    ActionPanel ap_;
    TypedRow typed_row_;               // of the open list
    std::optional<Item> typed_item_;   // what it made of the filter text

    // The selection box glides to the newly selected row instead of jumping (appearance.animations).
    // Positions are in list coordinates (before scrolling); a new list starts without a glide.
    struct Glide {
        bool valid = false;
        size_t index = 0;
        float from = 0, to = 0;
        double start = 0;
        // Where to draw the box for row `index` whose top is `target`; *moving: draw again soon.
        float at(size_t index, float target, float row_h, bool animate, double now, bool* moving);
    };
    Glide sel_glide_, ap_glide_;
    bool glide_drawn_ = false;        // render() drew the selection box; draw_row must not
    double actions_opened_at_ = 0;    // the action pane fades and slides in
    bool motion() const;              // appearance.animations and Windows' "Animation effects"

    std::vector<HelpBlock> help_blocks_;  // Mode::Help
    std::optional<Conversion> card_;      // drawn for the ItemKind::Conversion hit
    std::optional<NoteCard> note_card_;   // ... for the kNewNoteKey hit
    size_t card_row_ = 0;                 // the hit drawn as a card
    float card_h_ = 0;                    // 0: none
    bool help_compact_ = false;           // tighter rows when the page would not fit the screen
    std::wstring help_item_title_;
    std::wstring home_;  // %USERPROFILE%: shown as ~ in the paths of the rows
    std::wstring short_path(const std::wstring& text) const;
    bool help_from_actions_ = false;  // F1 opened over the action panel: Esc goes back to it
    bool preview_on_ = false;      // the pane is shown (style_.preview at start, Ctrl+I toggles)
    float list_w_ = 0;             // width of the result list: panel_w_, less beside the preview or the action pane

    TypeFilter type_filter_ = TypeFilter::All;
    TypeCounts type_counts_{};
    std::wstring empty_hint_, empty_title_;
    std::optional<SearchScope> scope_;
    std::wstring scope_query_;  // what was typed, while the notes page is open
    std::wstring chip_, chip_placeholder_;
    D2D1_RECT_F scope_chip_{}, scope_close_{}, ignore_button_{};  // DIPs, as last drawn
    ScopePart scope_hover_ = ScopePart::None;
    bool app_menu_open_ = false;
    int app_menu_sel_ = -1;      // highlighted command (keyboard or mouse); -1: none
    bool gear_hover_ = false;
    bool app_menu_mouse_ = false;
    std::wstring version_text_;  // the mouse is on one of its commands (hand cursor)
    D2D1_RECT_F gear_button_{};  // DIPs, as last drawn (empty when hidden)
    D2D1_RECT_F app_menu_{};     // DIPs, computed by layout()
    bool type_menu_open_ = false;
    int type_menu_hover_ = -1;
    bool type_button_hover_ = false;
    D2D1_RECT_F type_button_{};  // DIPs, as last drawn (empty when hidden)
    D2D1_RECT_F type_menu_{};    // DIPs, computed by layout()
    Footer footer_;

    std::vector<Hit> hits_;
    std::vector<ListSection> sections_;
    std::vector<LauncherEntry> entries_;
    std::vector<size_t> row_entry_;  // hit index -> entries_ index
    size_t selected_ = 0;
    float scroll_y_ = 0;             // DIPs scrolled from the top of the list
    float content_h_ = 0;            // height of all entries
    float view_h_ = 0;               // visible list height (without padding)

    // Layout (DIPs), computed by layout().
    float margin_ = 18.f, panel_w_ = 720.f, panel_h_ = 56.f, input_h_ = 56.f, row_h_ = 48.f, pad_ = 6.f, footer_h_ = 0.f,
          section_h_ = 32.f;
    size_t visible_rows_ = 0;
    POINT origin_px_{};  // top-left of the window, physical pixels
    RECT work_px_{};     // work area of the monitor the window opened on

    uint64_t hidden_at_ = 0;
    POINT last_mouse_{};
    std::vector<std::pair<D2D1_RECT_F, FooterHint>> clickables_;  // DIPs: footer buttons and Alt+letter keys as drawn
    bool alt_held_ = false;
    void take_keyboard();  // after show()
    void wait_for_keyboard();
    int front_ticks_ = 0;  // of kFrontTimer, and those of them after which Escape could be sent
    int front_closing_ = 0;
    bool key_repeat_ = false;    // the key is held down: it finishes or deletes one note, not one after the other
    int wheel_ = 0;              // wheel movement not yet worth a row (touchpads send small steps)
    std::wstring flash_;         // shown at the left of the footer for a moment
    bool flash_ok_ = true, flash_undo_ = false;
    int hover_hint_ = -1;
    bool hover_armed_ = false;

    std::unordered_map<std::wstring, Icon> icons_;
    // The app's own icon (res/kamil.ico) for the footer, at the device pixel size it is drawn at.
    ComPtr<ID2D1Bitmap1> logo_;
    uint64_t logo_generation_ = 0;
    UINT logo_px_ = 0;
    bool logo_dark_ = true;
    ID2D1Bitmap1* app_logo(UINT size_px);
    std::unordered_set<std::wstring> icon_pending_;

    // ---- Settings page (launcher_settings.cpp)
    struct Motion {  // one animated value: from -> to, eased over `ms`
        float from = 0, to = 0;
        double start = 0;
        float at(double now, double ms, bool* moving) const;
        void go(float target, double now, double ms, bool animate);  // starts from where it is now
    };
    struct SettingHit {  // a clickable part as last drawn (DIPs, window coordinates)
        enum class Part { Rail, Row, Toggle, Segment, Prev, Next, Minus, Plus, Swatch, Value, Open, Reset, Item, Remove, Add };
        D2D1_RECT_F rect{};
        Part part = Part::Row;
        size_t index = 0;  // Rail: section; others: index into st_.rows
        size_t value = 0;  // Segment, Swatch: the choice; Item, Remove: the list item
    };
    struct Roll {  // a value that changes rolls: the old text slides out, the new one in
        std::wstring shown, old_text;
        int64_t shown_value = 0;
        int dir = 0;  // +1: the new value comes from below / the right
        double start = 0;
    };
    struct SettingsState {
        SettingsPage page;
        std::vector<size_t> rows;            // shown: indexes into page.rows (all, or the search matches)
        std::vector<ListSection> headings;   // section headings; `first` indexes `rows`
        std::vector<size_t> heading_section; // section of each heading
        std::vector<size_t> section_counts;  // matches per section while searching
        std::vector<LauncherEntry> entries;       // as drawn: base_entries plus the grown rows
        std::vector<LauncherEntry> base_entries;  // every row one line high
        float base_content_h = 0;
        std::unordered_map<std::string, Motion> grow;  // per key: extra height while its description wraps
        std::vector<size_t> row_entry;
        size_t selected = 0;                 // index into `rows`
        int hover = -1;                      // row under the mouse
        int rail_hover = -1;
        Motion scroll;                       // scroll position glides to its target
        float content_h = 0, view_h = 0, row_h = 52, heading_h = 34, rail_w = 180, strip_h = 72;
        bool editing = false;                // a Text / Number row's value is being typed
        bool capturing = false;              // a hotkey row waits for the keys to be pressed
        bool list_open = false;              // the selected List row shows its items
        size_t list_sel = 0;                 // the item in it (items.size(): the "Add" line); also what `editing` types
        bool list_follow = false;            // scroll so the item shows (set by the keys, done by the drawing)
        double capture_start = 0;
        LineEdit edit;
        float edit_scroll = 0;
        std::unordered_map<std::string, Motion> knobs;  // per key: toggle 0..1, choice / swatch position
        std::unordered_map<std::string, Roll> rolls;  // per key: Number values and cycler labels
        Motion rail;                         // the rail's selection pill (section index)
        Glide sel;
        double opened_at = 0;
        bool from_notes = false;             // opened over the notes page: Esc goes back there
        std::optional<SettingRow> pending;   // a number being stepped: sent once the key rests
        float list_w = 0;                    // width of the settings list (narrow windows)
        bool mouse_in = false;               // last mouse position, for hover after scrolling
        float mouse_x = 0, mouse_y = 0;
        std::vector<SettingHit> hits;
        bool hand = false;                   // the mouse is over a clickable part
    };
    SettingsState st_;
    ComPtr<IDWriteTextFormat> fmt_rail_glyph_, fmt_set_title_, fmt_set_desc_, fmt_set_value_, fmt_set_heading_;

    void enter_settings(SettingsPage page, const std::string& key);
    void leave_settings();
    void settings_filter(const std::string& keep_key = {});  // rebuilds st_.rows for the search text
    void settings_layout(float avail_h);
    void settings_apply_grow(double now, bool* moving);  // the selected row's wrapped description
    void settings_flush();                     // sends a pending (stepped) number now
    D2D1_COLOR_F accent_fg() const;            // accent for small marks (lighter on dark)
    void settings_hover();                     // hover and hand cursor from the last mouse position
    void settings_formats();
    bool settings_key(WPARAM vk, bool alt, bool ctrl, bool shift);
    bool settings_char(wchar_t ch);
    void settings_mouse_move(int x_px, int y_px);
    void settings_click(int x_px, int y_px);
    void settings_wheel(int delta);
    void settings_select(size_t index, bool scroll = true);
    void settings_scroll_to(float y);
    void settings_step(int delta, bool big);  // ← →: the selected control's value
    void settings_activate();                 // Enter / Space / click on the value
    void settings_commit_edit();
    // List rows: the items open below the row.
    float settings_list_height(const SettingRow& row) const;
    void settings_list_edit(size_t item, std::wstring text, bool select_all);
    void settings_list_change(std::vector<std::wstring> items, size_t select);
    void draw_setting_list(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, const SettingRow& row, float left, float right,
                           float top, const D2D1_RECT_F& clip);
    void settings_send(SettingRow row);       // a changed row to App, with its animation started
    void settings_footer();
    SettingRow* settings_row(size_t index);   // index into st_.rows
    size_t settings_section_of_selection() const;
    void draw_settings(ID2D1DeviceContext* dc, float top, float bottom, double now, bool* moving);
    float draw_setting_control(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, const SettingRow& row, float right,
                               float mid, double now, bool* moving);  // returns its left edge

    // ---- Notes page (launcher_notes.cpp)
    struct NoteRow {
        enum class Kind : uint8_t { Note, Card, Empty, Week };
        Kind kind = Kind::Note;
        Note note;
        NoteGroup group = NoteGroup::Next;
        bool held = false;  // finished a moment ago
    };
    struct NoteHit {  // a clickable part as last drawn (DIPs, window coordinates)
        enum class Part : uint8_t { Back, Tab, Filter, Row, Mark, Flag, Day, Copy, More };
        D2D1_RECT_F rect{};
        Part part = Part::Row;
        size_t index = 0;  // the tab, the filter or the row
    };
    enum class NoteFilter : uint8_t { None, Late, Priority };
    struct NotesState {
        NotesView view;
        Moment now;
        NoteTab tab = NoteTab::Tasks;
        NoteFilter filter = NoteFilter::None;
        std::optional<NoteCard> card;           // of the typed text
        std::wstring body;                      // further lines, pasted
        std::wstring draft, draft_body;         // typed but not added when the window closed
        std::vector<NoteRow> rows;
        std::vector<ListSection> headings;      // `first` indexes `rows`
        int late_heading = -1;                  // drawn red
        std::vector<LauncherEntry> entries, base_entries;  // as drawn: with the selected note opened
        std::vector<size_t> row_entry;
        size_t selected = 0;
        uint64_t selected_id = 0;               // the selection follows its note, not the row number
        size_t tab_counts[3] = {};
        size_t late = 0, priority = 0;          // open tasks, for the filter buttons
        uint64_t editing = 0;
        LineEdit edit;
        float edit_scroll = 0;
        NoteDraft edit_draft;
        // Motion
        Motion scroll, tab_x, tab_w;
        std::unordered_map<uint64_t, Motion> grow;    // extra height of the note that is open
        std::unordered_map<uint64_t, Motion> offset;  // a note that moved glides from where it was
        std::unordered_map<uint64_t, float> last_y;
        std::unordered_map<uint64_t, double> since;   // when it came into the list: fades in
        Glide sel;
        uint64_t sel_id = 0;                          // the note the selection box was drawn on
        bool still = true;                            // a new list: nothing glides
        double opened_at = 0, tab_at = 0;
        uint64_t glow = 0;
        double glow_at = 0;
        float content_h = 0, base_content_h = 0, view_h = 0, tabs_h = 48;
        // Mouse
        std::vector<NoteHit> hits;
        bool mouse_in = false, hand = false;
        bool by_mouse = false;                        // the last thing done was a click: the list stays where it is
        float mouse_x = 0, mouse_y = 0;
        int hover = -1;                               // row under the mouse
        std::optional<NoteHit> hover_part;
        uint64_t press = 0;                           // the mouse button went down on this note
        float press_y = 0, grab = 0;                  // ... and where in its row
        bool dragging = false;
        uint64_t drop = 0;                            // the note it would be put beside
        bool drop_after = false;
        std::vector<Motion> shift;                    // of the entries: the gap where a dragged note would land
    };
    NotesState nt_;
    NoteArt art_;
    bool notes_page_ = false;  // the notes page is open, also while the action pane is over it

    void enter_notes(NoteTab tab, uint64_t select);
    void leave_notes(bool keep_draft = false);  // back to the search
    void notes_reset();                       // forgets the page's state (the window closes, or the page does)
    void notes_keep_draft();                  // puts what is typed aside and empties the field
    void notes_build(bool typed = false);     // rebuilds the rows; `typed`: the text changed, the best match is selected
    void notes_layout(float avail_h);
    void notes_apply_grow(double now, bool* moving);
    void notes_refresh();                     // rows, window and picture
    void notes_scroll_to(float y);
    void notes_select(size_t index, bool scroll = true);
    void notes_set_tab(NoteTab tab);
    void notes_set_filter(NoteFilter filter);
    void notes_activate(bool stay);           // Enter
    void notes_commit_edit(bool keep);        // keep: false on Esc
    void notes_text_changed();
    void notes_paste(LineEdit& edit);
    bool notes_key(WPARAM vk, bool alt, bool ctrl, bool shift);
    bool notes_char(wchar_t ch);
    void notes_mouse_move(int x_px, int y_px);
    void notes_hover();
    void notes_press(int x_px, int y_px);
    void notes_release(int x_px, int y_px);
    void notes_wheel(int delta);
    const NoteHit* note_hit_at(float x, float y) const;
    const Note* selected_note() const;
    void notes_footer();
    void draw_notes(ID2D1DeviceContext* dc, float top, float bottom, double now, bool* moving);
    void draw_note_row(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, size_t index, float y, float h, double now, bool* moving);
    float draw_notes_button(ID2D1DeviceContext* dc, ID2D1SolidColorBrush* brush, float right, float mid);  // in the header of the search
    bool on_notes_button(int x_px, int y_px) const;
    uint64_t mark_at(int x_px, int y_px) const;  // the task in the results whose circle is there: a click finishes it
    D2D1_RECT_F notes_button_{};
    bool notes_button_hover_ = false;
    uint64_t mark_hover_ = 0;   // the task in the results whose circle is under the mouse
    // The selected note opens: its whole text on as many lines as it takes, and its further lines below.
    struct NoteLayout {
        ComPtr<IDWriteTextLayout> title, body;  // title: only when it does not fit on one line
        float title_extra = 0, body_h = 0;      // what they add to the row
        size_t more = 0;                        // lines of the body that are not shown
    };
    NoteLayout note_layout(const NoteRow& row) const;
    float note_open_height(const NoteRow& row) const;
    std::wstring note_when(const NoteRow& row) const;  // the day or time at the right of a row
};

}  // namespace kamil
