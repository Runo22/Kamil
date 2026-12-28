// The settings page (Kamil: Settings): the launcher draws it, App builds it from the schema and
// writes every change into settings.yaml in place (core/settings_writer.h), so the user's
// comments and layout stay. A change is applied from memory at once; the file is written on the
// executor thread.

#include <windows.h>

#include <fstream>
#include <sstream>

#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/settings_writer.h"
#include "core/text.h"
#include "platform/win.h"

namespace kamil {

namespace {

// Section glyphs (Segoe MDL2 Assets), in the order of the schema.
struct SectionLook {
    const char* prefix;
    wchar_t glyph;
};
constexpr SectionLook kSections[] = {
    {"general", L''},  {"appearance", L''}, {"search", L''}, {"scripts", L''},
    {"dev", L''},      {"apps", L''},       {"remote", L''}, {"notes", L''}, {"spell", L''},
    {"", L''},  // top-level lists: commands, workspaces
};

// The Windows 11 accent palette's first colours, offered as swatches after "Auto".
const wchar_t* const kSwatches[] = {L"#0078d4", L"#0063b1", L"#8764b8", L"#e3008c", L"#d13438", L"#ca5010", L"#498205", L"#038387"};

std::string section_of(const std::string& key) {
    const size_t dot = key.find('.');
    return dot == std::string::npos ? std::string() : key.substr(0, dot);
}

// Steps of ← → for the number settings (Shift: ten steps).
int64_t step_of(const std::string& key) {
    if (key == "appearance.width" || key == "search.max_results") return 10;
    if (key == "search.max_files") return 10000;
    if (key == "dev.vs_wait_seconds") return 5;
    return 1;
}

std::wstring count_text(size_t n) {
    if (n == 0) return loc(L"Empty", L"Boş");
    return fmt(loc(L"{} entries", L"{} öğe"), std::to_wstring(n));
}

size_t list_size(const Value& v) {
    if (std::holds_alternative<Value::List>(v.data)) return v.as_list().size();
    if (std::holds_alternative<Value::Objects>(v.data)) return v.as_objects().size();
    return 0;
}

std::wstring value_text(const SettingDef& def, const Value& v) {
    switch (def.kind) {
        case Kind::Bool: return std::holds_alternative<bool>(v.data) && v.as_bool() ? loc(L"On", L"Açık") : loc(L"Off", L"Kapalı");
        case Kind::Int: return std::holds_alternative<int64_t>(v.data) ? std::to_wstring(v.as_int()) : std::wstring();
        case Kind::Duration: return std::holds_alternative<int64_t>(v.data) ? widen(format_duration(v.as_int())) : std::wstring();
        case Kind::Enum:
            return std::holds_alternative<std::string>(v.data) ? widen(choice_title(def, v.as_string())) : std::wstring();
        case Kind::Color:
            if (std::holds_alternative<std::string>(v.data) && v.as_string() != "auto") return widen(v.as_string());
            return loc(L"Auto", L"Otomatik");
        case Kind::Float: return std::holds_alternative<double>(v.data) ? widen(yaml_scalar(Kind::Float, v)) : std::wstring();
        case Kind::StringList:
        case Kind::PathList:
        case Kind::GlobList:
        case Kind::ObjectList: return count_text(list_size(v));
        default: {
            const std::string s = std::holds_alternative<std::string>(v.data) ? v.as_string() : std::string();
            return s.empty() ? std::wstring(loc(L"empty", L"boş")) : widen(s);
        }
    }
}

}  // namespace

SettingsPage App::settings_page() const {
    SettingsPage page;
    const Schema& schema = store_.schema();
    const auto now = store_.current();
    std::vector<std::string> prefixes;
    auto section_index = [&](const std::string& prefix) {
        for (size_t i = 0; i < prefixes.size(); ++i)
            if (prefixes[i] == prefix) return i;
        prefixes.push_back(prefix);
        SettingsSection sec;
        if (prefix.empty()) {
            sec.title = loc(L"Commands and workspaces", L"Komutlar ve çalışma alanları");
        } else {
            sec.title = widen(std::string(schema.section_title(prefix)));
            if (sec.title.empty()) sec.title = widen(prefix);
        }
        for (const auto& look : kSections)
            if (prefix == look.prefix) sec.glyph = look.glyph;
        page.sections.push_back(std::move(sec));
        return prefixes.size() - 1;
    };
    for (const auto& def : schema.all()) {
        SettingRow row;
        row.key = def.key;
        row.section = section_index(section_of(def.key));
        row.title = widen(setting_title(def));
        row.description = widen(setting_description(def));
        const Value& v = now->get(def.key);
        row.modified = !(v == def.def);
        row.default_text = value_text(def, def.def);
        if (std::holds_alternative<Value::List>(def.def.data) && !def.def.as_list().empty()) {  // the items themselves
            row.default_text.clear();
            for (const auto& item : def.def.as_list()) row.default_text += (row.default_text.empty() ? L"" : L", ") + widen(item);
        }
        switch (def.apply) {
            case Apply::Restart: row.note = loc(L"Takes effect after Kamil restarts", L"Kamil yeniden başlayınca uygulanır"); break;
            case Apply::Reindex: row.note = loc(L"The search folders are scanned again", L"Arama klasörleri yeniden taranır"); break;
            default: break;
        }
        switch (def.kind) {
            case Kind::Bool:
                row.control = SettingRow::Control::Toggle;
                row.on = std::holds_alternative<bool>(v.data) && v.as_bool();
                break;
            case Kind::Enum:
                row.control = SettingRow::Control::Choice;
                for (size_t i = 0; i < def.choices.size(); ++i) {
                    row.choices.push_back(widen(choice_title(def, def.choices[i])));
                    if (std::holds_alternative<std::string>(v.data) && v.as_string() == def.choices[i]) row.choice = i;
                }
                break;
            case Kind::Int:
                row.control = SettingRow::Control::Number;
                row.number = std::holds_alternative<int64_t>(v.data) ? v.as_int() : 0;
                row.min = def.min;
                row.max = def.max;
                row.step = step_of(def.key);
                break;
            case Kind::Color: {
                row.control = SettingRow::Control::Color;
                row.choices.push_back(loc(L"Auto", L"Oto"));
                for (const wchar_t* sw : kSwatches) row.choices.push_back(sw);
                const std::wstring cur = std::holds_alternative<std::string>(v.data) ? widen(v.as_string()) : std::wstring(L"auto");
                if (cur != L"auto") {
                    auto it = std::find(row.choices.begin() + 1, row.choices.end(), cur);
                    if (it == row.choices.end()) {  // the user's own colour joins the swatches
                        row.choices.push_back(cur);
                        it = row.choices.end() - 1;
                    }
                    row.choice = static_cast<size_t>(it - row.choices.begin());
                }
                break;
            }
            case Kind::Hotkey:
                row.control = SettingRow::Control::Text;
                row.keycaps = true;
                row.text = std::holds_alternative<std::string>(v.data) ? widen(v.as_string()) : std::wstring();
                row.placeholder = loc(L"None", L"Yok");
                break;
            case Kind::String:
            case Kind::Path:
                row.control = SettingRow::Control::Text;
                row.text = std::holds_alternative<std::string>(v.data) ? widen(v.as_string()) : std::wstring();
                row.placeholder = loc(L"Empty", L"Boş");
                break;
            case Kind::Duration:
            case Kind::Float:
                row.control = SettingRow::Control::Text;
                row.text = value_text(def, v);
                break;
            case Kind::StringList:
            case Kind::PathList:
            case Kind::GlobList:
                row.control = SettingRow::Control::List;
                row.text = count_text(list_size(v));
                if (std::holds_alternative<Value::List>(v.data))
                    for (const auto& item : v.as_list()) row.items.push_back(widen(item));
                row.placeholder = def.kind == Kind::PathList   ? loc(L"A folder, e.g. C:\\Projects", L"Bir klasör, örn. C:\\Projeler")
                                  : def.kind == Kind::GlobList ? loc(L"A pattern, e.g. *.tmp", L"Bir desen, örn. *.tmp")
                                                               : loc(L"A new entry", L"Yeni öğe");
                break;
            default:  // lists of objects: edited in the file
                row.control = SettingRow::Control::File;
                row.text = count_text(list_size(v));
                break;
        }
        if (const auto it = setting_errors_.find(def.key); it != setting_errors_.end()) row.error = it->second;
        page.rows.push_back(std::move(row));
    }
    // The schema keeps a section's keys together, except the top-level lists: group by section.
    std::stable_sort(page.rows.begin(), page.rows.end(), [](const SettingRow& a, const SettingRow& b) { return a.section < b.section; });
    if (!settings_undo_.empty())
        for (const auto& r : page.rows)
            if (r.key == settings_undo_.back().first) page.undo = r.title;
    return page;
}

void App::open_settings(const std::string& key) {
    setting_errors_.clear();
    launcher_.show_settings(settings_page(), key);
}

void App::refresh_settings_page() {
    if (launcher_.in_settings()) launcher_.update_settings(settings_page());
}

void App::change_setting(const SettingRow& row) {
    const SettingDef* def = store_.schema().find(row.key);
    if (!def) return;
    setting_errors_.erase(row.key);
    std::string scalar;
    switch (row.control) {
        case SettingRow::Control::Toggle: scalar = row.on ? "true" : "false"; break;
        case SettingRow::Control::Choice:
            if (row.choice >= def->choices.size()) {
                refresh_settings_page();  // the page already shows the row's new value: put it back
                return;
            }
            scalar = yaml_scalar(Kind::Enum, Value(def->choices[row.choice]));
            break;
        case SettingRow::Control::Number: scalar = std::to_string(row.number); break;
        case SettingRow::Control::Color:
            scalar = row.choice == 0 || row.choice >= row.choices.size() ? std::string("auto")
                                                                           : yaml_scalar(Kind::Color, Value(narrow(row.choices[row.choice])));
            break;
        case SettingRow::Control::Text: {
            const std::string text = narrow(trim(row.text));
            if (def->kind == Kind::Duration || def->kind == Kind::Float) {
                scalar = text;  // the loader checks it (30s, 2d, 1.5)
            } else {
                scalar = yaml_scalar(def->kind, Value(text));
            }
            break;
        }
        case SettingRow::Control::List: {
            std::vector<std::string> items;
            for (const auto& item : row.items)
                if (const std::string t = narrow(trim(item)); !t.empty()) items.push_back(t);
            const Value now = store_.current()->get(row.key);
            if (std::holds_alternative<Value::List>(now.data) && now.as_list() == items) {
                refresh_settings_page();
                return;
            }
            const std::optional<std::string> patched = set_yaml_list(settings_text_, row.key, items);
            if (!patched) {
                setting_errors_[row.key] = loc(L"Its section is written on one line ({...}): change it in settings.yaml (Ctrl+O)",
                                               L"Bölümü tek satırda ({...}) yazılmış: settings.yaml'da değiştirin (Ctrl+O)");
                refresh_settings_page();
                return;
            }
            std::string before = settings_text_;
            if (commit_settings_text(row.key, *patched, row.key + " = " + std::to_string(items.size()) + " items")) {
                settings_undo_.push_back({row.key, std::move(before)});
                if (settings_undo_.size() > 20) settings_undo_.erase(settings_undo_.begin());
            }
            refresh_settings_page();
            return;
        }
        case SettingRow::Control::File: refresh_settings_page(); return;
    }
    // Enter on an unchanged value: nothing to write (and no default added to the file).
    if (scalar == yaml_scalar(def->kind, store_.current()->get(row.key))) {
        refresh_settings_page();
        return;
    }
    write_setting(row.key, scalar);
}

void App::write_setting(const std::string& key, const std::optional<std::string>& scalar) {
    const SettingDef* def = store_.schema().find(key);
    // Lists of objects are edited in the file: the page never removes them (their whole block and
    // the comments in it would go). Text lists can go back to their default (Ctrl+Z brings them back).
    if (!def || def->kind == Kind::ObjectList) {
        refresh_settings_page();
        return;
    }
    const std::optional<std::string> patched = set_yaml_scalar(settings_text_, key, scalar);
    if (!patched) {
        setting_errors_[key] = loc(L"Its section is written on one line ({...}): change it in settings.yaml (Ctrl+O)",
                                   L"Bölümü tek satırda ({...}) yazılmış: settings.yaml'da değiştirin (Ctrl+O)");
        refresh_settings_page();
        return;
    }
    std::string before = settings_text_;
    if (!commit_settings_text(key, *patched, key + (scalar ? " = " + *scalar : std::string(" reset")))) return;
    settings_undo_.push_back({key, std::move(before)});
    if (settings_undo_.size() > 20) settings_undo_.erase(settings_undo_.begin());
    refresh_settings_page();
}

void App::undo_setting() {
    if (settings_undo_.empty()) return;
    auto [key, text] = std::move(settings_undo_.back());
    settings_undo_.pop_back();
    commit_settings_text(key, std::move(text), key + " undone");
    if (launcher_.in_settings()) launcher_.update_settings(settings_page(), key);  // the setting that went back is selected
}

// Checks `patched` (all of settings.yaml), applies it and writes it. False: refused, the reason
// is on the row of `key`.
bool App::commit_settings_text(const std::string& key, std::string patched, const std::string& what) {
    std::string_view body = patched;
    if (body.substr(0, 3) == "\xEF\xBB\xBF") body.remove_prefix(3);
    LoadResult r = load_settings_text(store_.schema(), body, "settings.yaml");
    // Refused: a syntax error, or an error on this very setting (other errors were there before).
    std::wstring problem;
    if (r.parse_failed) {
        problem = r.diagnostics.empty() ? std::wstring(loc(L"Not valid YAML", L"Geçerli YAML değil")) : widen(r.diagnostics.front().message);
    } else {
        for (const auto& d : r.diagnostics)
            if (d.severity == Diagnostic::Severity::Error && (d.key == key || d.key.rfind(key + "[", 0) == 0)) {
                problem = widen(d.message);
                break;
            }
    }
    if (!problem.empty()) {
        setting_errors_[key] = problem;
        refresh_settings_page();
        return false;
    }
    setting_errors_.erase(key);

    // Applied from memory at once; the file follows on the executor thread.
    std::string base = std::move(settings_text_);
    settings_text_ = patched;
    const auto before = store_.current();
    store_.replace(r.settings);
    diagnostics_ = r.diagnostics;
    const auto now = store_.current();
    const std::vector<std::string> changed = now->diff(*before);
    if (!changed.empty()) apply_settings(*now, changed, false);
    log_line("[settings] page: " + what);
    if (key == "general.hotkey" && !hotkey_ok_)
        setting_errors_[key] = loc(L"Saved, but another program uses this key: choose another one",
                                   L"Kaydedildi ama bu tuşu başka bir program kullanıyor: başka bir tuş seçin");
    if (key == "notes.hotkey" && !notes_hotkey_text_.empty() && !notes_hotkey_ok_)
        setting_errors_[key] = loc(L"Saved, but this key could not be registered: choose another one",
                                   L"Kaydedildi ama bu tuş kaydedilemedi: başka bir tuş seçin");
    if (key == "spell.hotkey" && !spell_hotkey_text_.empty() && !spell_hotkey_ok_)
        setting_errors_[key] = loc(L"Saved, but this key could not be registered: choose another one",
                                   L"Kaydedildi ama bu tuş kaydedilemedi: başka bir tuş seçin");

    const std::filesystem::path file = paths_.settings_file();
    const bool backup = !settings_backed_up_;
    settings_backed_up_ = true;
    auto writes = settings_writes_;
    ++*writes;
    executor_->post([file, base = std::move(base), text = std::move(patched), backup, writes, target = hwnd_] {
        // The file must still be what the page changed: an edit saved in an editor meanwhile wins
        // (the page's change is dropped and the file is read again).
        std::string on_disk;
        {
            std::ifstream in(file, std::ios::binary);
            if (in) {
                std::ostringstream ss;
                ss << in.rdbuf();
                on_disk = ss.str();
            }
        }
        bool ok = true;
        if (on_disk != base) {
            log_line("[settings] settings.yaml changed outside the page; its change is not written");
            post_owned(target, WM_KAMIL_NOTIFY,
                       new Notification{Notification::Level::Warning, loc(L"settings.yaml changed meanwhile", L"settings.yaml bu arada değişti"),
                                        loc(L"The file was saved elsewhere; the settings page's last change was not written.",
                                            L"Dosya başka yerde kaydedildi; ayarlar sayfasındaki son değişiklik yazılmadı.")});
        } else {
            std::error_code ec;
            if (backup) std::filesystem::copy_file(file, file.wstring() + L".bak", std::filesystem::copy_options::overwrite_existing, ec);
            // Written next to it and moved over it: an editor or a crash never sees half a file.
            const std::filesystem::path tmp = file.wstring() + L".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out.write(text.data(), static_cast<std::streamsize>(text.size()));
                ok = static_cast<bool>(out);
            }
            if (ok) ok = MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
            if (!ok) {
                log_line("[settings] could not write " + narrow(file.wstring()));
                post_owned(target, WM_KAMIL_NOTIFY,
                           new Notification{Notification::Level::Error, loc(L"settings.yaml could not be written", L"settings.yaml yazılamadı"),
                                            file.wstring()});
            }
        }
        --*writes;
        // Not written: memory goes back to what the file says.
        if (!ok || on_disk != base) PostMessageW(target, WM_KAMIL_FILE_CHANGED, 0, 0);
    });
    return true;
}

void App::open_setting_in_file(const std::string& key) {
    ensure_config_files();
    const int line = key.empty() ? 0 : store_.current()->line(key);
    const std::wstring file = paths_.settings_file().wstring();
    if (line > 0) {
        launcher_.hide();
        open_at_line(file, line, 1);
    } else {
        launcher_.hide();
        executor_->post([file] { open_in_editor(file); });
    }
}

}  // namespace kamil
