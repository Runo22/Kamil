// "kill": the programs that run, closing one, who has a file open, and the build that fails because its program runs.
// Closing asks a program as the X of its window does, so that it can save; what does not go is ended when the user says so.

#include <algorithm>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/text.h"

namespace kamil {

namespace {

constexpr wchar_t kProgram[] = L"proc:";  // + the process number of its first process: key and target of its row
constexpr ULONGLONG kFreshMs = 1500;

std::wstring megabytes(uint64_t bytes) {
    if (bytes >= 1000ull << 20) {
        const uint64_t tenths = bytes * 10 >> 30;
        return std::to_wstring(tenths / 10) + (language() == Lang::Tr ? L"," : L".") + std::to_wstring(tenths % 10) + L" GB";
    }
    return std::to_wstring(std::max<uint64_t>(1, bytes >> 20)) + L" MB";
}

std::wstring folder_of(const std::wstring& path) { return std::filesystem::path(path).parent_path().wstring(); }

std::wstring port_list(const std::vector<uint16_t>& ports, size_t most) {
    std::wstring s;
    for (size_t i = 0; i < std::min(most, ports.size()); ++i) s += (i ? L", " : L"") + std::to_wstring(ports[i]);
    return ports.size() > most ? s + L"…" : s;
}

}  // namespace

void App::look_at_programs() {
    if (programs_asking_) return;
    programs_asking_ = true;
    in_background([this] {
        return [this, list = running_programs(list_processes())] {
            programs_asking_ = false;
            programs_at_ = GetTickCount64();
            running_ = list;
            name_programs(running_);
            query_again_for({L"kill", L"kapat", L"port"});
        };
    });
}

// "Visual Studio Code" and not "Code.exe", where the Start menu knows it.
void App::name_programs(std::vector<RunningProgram>& programs) const {
    std::unordered_map<std::wstring_view, const Item*> by_path;
    for (const Item& app : apps_)
        if (!app.path_folded.empty()) by_path.emplace(app.path_folded, &app);
    for (RunningProgram& r : programs)
        if (const auto app = by_path.find(fold(r.main().path)); app != by_path.end()) r.title = app->second->title;
}

const RunningProgram* App::running_program(const Item& item) const {
    if (item.target.rfind(kProgram, 0) != 0) return nullptr;
    const uint32_t pid = std::wcstoul(item.target.c_str() + std::size(kProgram) - 1, nullptr, 10);
    for (const RunningProgram& r : running_)
        if (r.main().pid == pid) return &r;
    return nullptr;
}

bool App::process_query(const std::wstring& query, std::vector<Hit>& hits) {
    std::optional<std::wstring> text;
    for (const wchar_t* word : {L"kill", L"kapat"})
        if (!text) text = scoped_query(query, word);
    const bool by_port = !text;
    if (by_port) text = scoped_query(query, L"port");
    if (!text) return false;
    if (GetTickCount64() - programs_at_ > kFreshMs) look_at_programs();
    if (running_.empty()) return false;  // the first time they come a moment later

    std::vector<ProgramMatch> found = find_programs(running_, *text);
    if (by_port) {
        const uint32_t number = std::wcstoul(text->c_str(), nullptr, 10);
        std::erase_if(found, [&](const ProgramMatch& m) {
            const auto& ports = running_[m.program].ports;
            return ports.empty() || (number && std::find(ports.begin(), ports.end(), number) == ports.end());
        });
    }
    system_rows_.clear();
    system_rows_.reserve(found.size());  // hits point into it
    std::vector<Hit> rows;
    size_t windows = 0;
    for (ProgramMatch& m : found) {
        if (rows.size() == search_options_.limit) break;
        const RunningProgram& r = running_[m.program];
        Item it;
        it.kind = ItemKind::Command;
        it.key = it.target = kProgram + std::to_wstring(r.main().pid);
        it.title = r.title;
        it.path = r.main().path;
        it.subtitle = !r.window.empty() ? r.window : !r.main().arguments.empty() ? r.main().arguments : folder_of(r.main().path);
        it.completion = L"kill " + r.title;
        it.icon_source = r.main().path;
        it.icon_key = L"program:" + fold(r.main().path);
        if (r.main().path.empty()) it.glyph = kGlyphEnd;
        it.prepare();
        system_rows_.push_back(std::move(it));
        rows.push_back(Hit{&system_rows_.back(), 0, std::move(m.positions)});
        windows += r.front >= 0;
    }
    if (rows.empty() && text->empty()) return false;
    if (rows.empty()) system_hint_ = by_port ? loc(L"No program listens on that port", L"O portu dinleyen program yok") : loc(L"No program that runs is called so", L"Çalışan programlarda böyle biri yok");
    const size_t shown = rows.size();
    lead_with(std::move(rows), query, hits);
    if (text->empty() && !by_port) {
        if (windows) system_sections_.push_back({system_top_, loc(L"Open programs", L"Açık programlar"), {}});
        if (windows < shown) system_sections_.push_back({system_top_ + windows, loc(L"In the background", L"Arka planda"), {}});
        if (system_top_ + shown < hits.size()) system_sections_.push_back({system_top_ + shown, loc(L"Results", L"Sonuçlar"), {}});
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Closing

void App::end_program(const RunningProgram& program, bool force) {
    launcher_.hide();
    if (is_shell_process(program.main().name)) {
        log_line("[kill] the shell starts anew");
        in_background([this, program] {
            return [this, program, back = restart_shell(program.processes)] {
                programs_at_ = 0;
                if (back) notify(loc(L"The taskbar and the desktop are started anew", L"Görev çubuğu ve masaüstü yeniden başladı"), {}, Tray::Balloon::Info);
                else notify(loc(L"Explorer did not start again", L"Gezgin yeniden başlamadı"), loc(L"Ctrl+Shift+Esc, Run new task: explorer", L"Ctrl+Shift+Esc, Yeni görev çalıştır: explorer"), Tray::Balloon::Warning);
            };
        });
        return;
    }
    log_line(L"[kill] " + program.title + L" (" + std::to_wstring(program.main().pid) + L", " + std::to_wstring(program.processes.size()) + L" processes)" + (force ? L", at once" : L""));
    in_background([this, program, force] {
        return [this, program, force, r = end_processes(program.processes, force, 4000)] { on_program_ended(program, r, force); };
    });
}

void App::on_program_ended(const RunningProgram& program, EndResult result, bool force) {
    programs_at_ = 0;
    ToastSpec card;
    switch (result) {
        case EndResult::Cancelled: return;
        case EndResult::Ended:
            card.level = ToastSpec::Level::Success;
            card.title = fmt(loc(L"{} is closed", L"{} kapandı"), program.title);
            card.seconds = 3;
            break;
        case EndResult::StillThere:
            card.level = ToastSpec::Level::Warning;
            card.title = fmt(loc(L"{} is still running", L"{} hâlâ çalışıyor"), program.title);
            card.text = force ? loc(L"Windows could not end it.", L"Windows onu sonlandıramadı.")
                              : loc(L"It may be asking whether to save, or it goes on in the background.", L"Kaydetmeyi soruyor ya da arka planda çalışmayı sürdürüyor olabilir.");
            if (!force) card.buttons.push_back({loc(L"End it now", L"Zorla kapat"), [this, program] { end_program(program, true); }});
            card.seconds = 12;
            break;
        case EndResult::Denied:
            card.level = ToastSpec::Level::Warning;
            card.title = fmt(loc(L"{} runs with more rights", L"{} daha yetkili çalışıyor"), program.title);
            card.text = loc(L"Only an administrator can close it. What is not saved is lost.", L"Onu yalnız yönetici kapatabilir. Kaydedilmeyenler kaybolur.");
            card.buttons.push_back({loc(L"Close as administrator", L"Yönetici olarak kapat"), [this, program] {
                                        in_background([this, program] {
                                            return [this, program, r = end_as_admin(program.processes)] { on_program_ended(program, r, true); };
                                        });
                                    }});
            card.seconds = 12;
            break;
    }
    log_line(L"[kill] " + program.title + (result == EndResult::Ended ? L" has ended" : result == EndResult::Denied ? L": access denied" : L" is still there"));
    notify(std::move(card));
}

// All that runs from the file of a search result. Another program may have a file of the same name (python.exe of another
// project): then the list asks which one.
void App::close_app(const Item& item) {
    const std::wstring path = fold(exe_of(item)), name = path.substr(path.rfind(L'\\') + 1);
    if (name.empty()) return;
    launcher_.hide();
    in_background([this, path, name, title = item.title]() -> std::function<void()> {
        RunningProgram all, others;  // several copies of it are closed together
        for (ProcessInfo& p : list_processes())
            if (fold(p.name) == name) (fold(p.path) == path ? all : others).processes.push_back(std::move(p));
        if (all.processes.empty() && !others.processes.empty())
            return [this, name] {
                show_launcher();
                launcher_.type(L"kill " + name.substr(0, name.rfind(L'.')));
            };
        if (all.processes.empty()) return [this, title] { notify(title, loc(L"It is not running any more.", L"Artık çalışmıyor."), Tray::Balloon::Info); };
        all.title = title;
        return [this, all, r = end_processes(all.processes, false, 4000)] { on_program_ended(all, r, false); };
    });
}

// ---------------------------------------------------------------------------------------------
// Who has a file open

void App::ask_who_uses(const Item& item) {
    launcher_.flash(loc(L"Looking…", L"Bakılıyor…"));
    in_background([this, item] {
        return [this, item, list = running_programs(who_uses({item.path}))] {
            users_ = list;
            name_programs(users_);
            if (!launcher_.visible()) return;
            if (users_.empty()) {
                launcher_.flash(fmt(loc(L"No program has {} open", L"{} dosyasını kullanan program yok"), item.title));
                return;
            }
            std::vector<Item> rows;
            for (size_t i = 0; i < users_.size(); ++i) {
                const RunningProgram& r = users_[i];
                rows.push_back(make_action(L"end-user:" + std::to_wstring(i), fmt(loc(L"Close {}", L"{} programını kapat"), r.title), r.main().path, kGlyphEnd,
                                           !r.window.empty() ? r.window : !r.main().arguments.empty() ? r.main().arguments : folder_of(r.main().path)));
            }
            launcher_.show_list(item, std::move(rows), loc(L"These have it open", L"Bunlar kullanıyor"));
        };
    });
}

// The linker could not write the program because it runs (LNK1168): says who it is and offers what one does then.
void App::report_locked_build(const std::wstring& root, const std::wstring& file, VsJob::Kind kind, ToastSpec card) {
    in_background([this, root, file, kind, card]() -> std::function<void()> {
        return [this, root, file, kind, card, users = running_programs(who_uses({file}))]() mutable {
            name_programs(users);
            const std::wstring name = std::filesystem::path(file).filename().wstring();
            auto again = [this, root, kind] {
                Item repo;
                repo.kind = ItemKind::Repo;
                repo.key = L"repo:" + root;
                repo.title = std::filesystem::path(root).filename().wstring();
                repo.path = repo.target = root;
                submit_vs(kind, repo);
            };
            const bool debug = kind == VsJob::Kind::Debug;
            std::wstring who;
            RunningProgram all;  // of several copies all are in the way
            all.title = name;
            for (const RunningProgram& r : users) {
                if (who.find(r.title) == std::wstring::npos) who += (who.empty() ? L"" : L", ") + r.title;
                all.processes.insert(all.processes.end(), r.processes.begin(), r.processes.end());
            }
            ToastSpec::Button first;
            if (users.empty()) {
                card.text = fmt(loc(L"{} was in use for a moment, by a virus scanner perhaps.", L"{} bir an kullanımdaydı; virüs tarayıcı olabilir."), name);
                first = {debug ? loc(L"Try again", L"Yeniden dene") : loc(L"Build again", L"Yeniden derle"), again};
            } else {
                card.text = fold(who) == fold(name) ? fmt(loc(L"{} is still running, so it could not be written.", L"{} açık kaldığı için yazılamadı."), name)
                                                    : fmt(loc(L"{} could not be written, it is open in {}.", L"{} yazılamadı, kullanan: {}."), name, who);
                first = {debug ? loc(L"Close it and try again", L"Kapat ve yeniden dene") : loc(L"Close it and build", L"Kapat ve yeniden derle"), [this, all, again] {
                             in_background([this, all, again] {
                                 // A moment for a clean end, then without one: that is what the button says.
                                 EndResult r = end_processes(all.processes, false, 1500);
                                 if (r == EndResult::StillThere) r = end_processes(all.processes, true, 3000);
                                 return [this, all, again, r] {
                                     if (r == EndResult::Ended) again();
                                     else on_program_ended(all, r, true);
                                 };
                             });
                         }};
            }
            card.buttons.insert(card.buttons.begin(), std::move(first));
            if (card.buttons.size() > 2) card.buttons.resize(2);
            log_line(L"[kill] " + file + L" could not be written, used by " + (who.empty() ? L"nobody" : who));
            notify(std::move(card));
        };
    });
}

// ---------------------------------------------------------------------------------------------
// The rows

bool App::activate_process(const Item& item, LaunchMode mode) {
    const RunningProgram* r = running_program(item);
    if (!r) return false;
    if (mode == LaunchMode::OpenLocation) return run_process_action(item, L"location");
    end_program(RunningProgram(*r), mode == LaunchMode::Admin);
    return true;
}

std::optional<std::vector<Item>> App::process_actions(const Item& item) const {
    const RunningProgram* r = running_program(item);
    if (!r) return std::nullopt;
    std::vector<Item> list;
    if (is_shell_process(r->main().name)) {
        list.push_back(make_action(L"prog-close", loc(L"Start it anew", L"Yeniden başlat"), {}, kGlyphRefresh, loc(L"taskbar, desktop, folder windows", L"görev çubuğu, masaüstü, klasör pencereleri")));
    } else {
        list.push_back(make_action(L"prog-close", loc(L"Close", L"Kapat"), {}, kGlyphEnd, loc(L"asks whether to save, as its X does", L"X'ine basılmış gibi; kaydetmeyi sorabilir")));
        list.push_back(make_action(L"prog-end", loc(L"End it now", L"Zorla kapat"), {}, kGlyphEnd, loc(L"what is not saved is lost", L"kaydedilmeyenler kaybolur")));
    }
    const size_t copies = static_cast<size_t>(std::count_if(running_.begin(), running_.end(), [&](const RunningProgram& o) { return fold(o.main().path) == fold(r->main().path); }));
    if (copies > 1 && !r->main().path.empty())
        list.push_back(make_action(L"prog-all", fmt(loc(L"Close all {} copies", L"{} kopyanın hepsini kapat"), std::to_wstring(copies)), {}, kGlyphEnd, r->main().name));
    if (r->front >= 0) list.push_back(make_action(L"prog-show", loc(L"Bring its window to the front", L"Penceresini öne getir"), {}, kGlyphApps, r->window));
    if (!r->main().path.empty()) {
        list.push_back(make_action(L"location", loc(L"Show file location", L"Dosya konumunu göster"), tools_.explorer, 0, folder_of(r->main().path)));
        list.push_back(make_action(L"copy-path", loc(L"Copy path", L"Yolu kopyala"), {}, kGlyphCopy, r->main().path));
    }
    list.push_back(make_action(L"copy-pid", loc(L"Copy its process number", L"Süreç numarasını kopyala"), {}, kGlyphCopy, std::to_wstring(r->main().pid)));
    return list;
}

bool App::run_process_action(const Item& parent, const std::wstring& action) {
    if (action == L"app-close") {
        close_app(parent);
        return true;
    }
    if (action == L"who-uses") {
        ask_who_uses(parent);
        return true;
    }
    if (action.rfind(L"end-user:", 0) == 0) {
        const size_t i = std::wcstoul(action.c_str() + 9, nullptr, 10);
        if (i < users_.size()) end_program(users_[i], false);
        return true;
    }
    const RunningProgram* found = running_program(parent);
    if (!found) return false;
    const RunningProgram r = *found;
    if (action == L"prog-close" || action == L"prog-end") {
        end_program(r, action == L"prog-end");
    } else if (action == L"prog-all") {
        RunningProgram all;
        all.title = r.title;
        for (const RunningProgram& o : running_)
            if (fold(o.main().path) == fold(r.main().path)) all.processes.insert(all.processes.end(), o.processes.begin(), o.processes.end());
        end_program(all, false);
    } else if (action == L"prog-show") {
        launcher_.hide();
        if (const HWND w = window_of(r.processes)) bring_window_here(w, nullptr);
    } else if (action == L"copy-pid") {
        copy_to_clipboard(hwnd_, std::to_wstring(r.main().pid));
        launcher_.hide();
    } else if (action == L"copy-path") {
        copy_to_clipboard(hwnd_, r.main().path);
        launcher_.hide();
    } else if (action == L"location") {
        Item file;
        file.kind = ItemKind::File;
        file.title = r.title;
        file.path = file.target = r.main().path;
        open_file(file, LaunchMode::OpenLocation);
    }
    return true;
}

bool App::process_row_info(const Item& item, RowInfo& info) const {
    const RunningProgram* r = running_program(item);
    if (!r) return false;
    if (r->hung) info.tags.push_back({loc(L"not responding", L"yanıt vermiyor"), RowTag::Tone::Orange});
    if (!r->ports.empty()) info.tags.push_back({fmt(loc(L"port {}", L"port {}"), port_list(r->ports, 2))});
    info.tags.push_back({megabytes(r->memory)});
    return true;
}

bool App::process_footer(const Item& item, Footer& f) const {
    using Do = FooterHint::Do;
    const RunningProgram* r = running_program(item);
    if (!r) return false;
    f.left = r->main().path;
    if (is_shell_process(r->main().name)) {
        f.hints = {{L"Enter", loc(L"Start it anew", L"Yeniden başlat"), Do::Activate}, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
        return true;
    }
    FooterHint now{L"Alt+X", loc(L"End it now", L"Zorla kapat"), Do::Quick, L'X'};
    now.button = true;
    f.hints = {{L"Enter", loc(L"Close", L"Kapat"), Do::Activate}, now, {L"Ctrl+K", loc(L"Actions", L"Eylemler"), Do::Actions}};
    return true;
}

bool App::add_process_preview(const Item& item, Preview& pv) const {
    const RunningProgram* r = running_program(item);
    if (!r) return false;
    auto add = [&](const wchar_t* key, std::wstring value) {
        if (!value.empty()) pv.meta.push_back({key, std::move(value), RowTag::Tone::Normal});
    };
    add(loc(L"Window", L"Pencere"), r->window);
    add(loc(L"Memory", L"Bellek"), megabytes(r->memory));
    add(loc(L"Processes", L"Süreç"), r->processes.size() > 1 ? fmt(loc(L"{} (first: {})", L"{} (ilki: {})"), std::to_wstring(r->processes.size()), std::to_wstring(r->main().pid)) : std::to_wstring(r->main().pid));
    add(L"Port", port_list(r->ports, 12));
    add(loc(L"Arguments", L"Argümanlar"), r->main().arguments);
    add(loc(L"Path", L"Yol"), r->main().path);
    return true;
}

}  // namespace kamil
