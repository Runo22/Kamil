// CMake projects: presets, targets, run arguments, COM ports, and build / debug through Visual
// Studio. Kamil never builds by itself: build-like actions are sent to VS over COM (VsBridge).

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cwchar>

#include "app/action_item.h"
#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "platform/process.h"

namespace kamil {

namespace {

constexpr ULONGLONG kProjectCacheMs = 4000;
constexpr wchar_t kGlyphWarning = 0xE7BA;  // MDL2 Warning

std::optional<std::string> env_lookup(std::string_view name) {
    const std::wstring w = widen(name);
    wchar_t buf[4096];
    const DWORD n = GetEnvironmentVariableW(w.c_str(), buf, 4096);
    if (n == 0 || n >= 4096) return std::nullopt;
    return narrow(std::wstring_view(buf, n));
}

std::wstring ago(const std::filesystem::path& file) {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(file, ec);
    if (ec) return {};
    const auto age = std::filesystem::file_time_type::clock::now() - t;
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(age).count();
    if (minutes < 1) return loc(L"built just now", L"az önce derlendi");
    if (minutes < 60) return fmt(loc(L"built {} min ago", L"{} dk önce derlendi"), std::to_wstring(minutes));
    if (minutes < 24 * 60) return fmt(loc(L"built {} h ago", L"{} sa önce derlendi"), std::to_wstring(minutes / 60));
    return fmt(loc(L"built {} days ago", L"{} gün önce derlendi"), std::to_wstring(minutes / (24 * 60)));
}

bool file_exists(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec);
}

// Folders under out/build act as presets for CMake projects without a CMakePresets.json
// (Visual Studio's CMakeSettings.json default layout: out/build/x64-Debug).
std::vector<ConfigurePreset> build_dirs_as_presets(const std::filesystem::path& root) {
    std::vector<ConfigurePreset> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(root / "out" / "build", ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        ConfigurePreset p;
        p.name = narrow(it->path().filename().wstring());
        p.binary_dir = it->path();
        out.push_back(std::move(p));
    }
    return out;
}

std::filesystem::path first_exe(const CMakeTarget& t) {
    for (const auto& a : t.artifacts) {
        std::wstring ext = a.extension().wstring();
        for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
        if (ext == L".exe") return a;
    }
    return t.artifacts.empty() ? std::filesystem::path() : t.artifacts.front();
}

// The run arguments of `tmpl` for one preset's build of one target.
std::wstring expand_args(const std::string& tmpl, const std::wstring& com, const std::string& preset, const std::string& target,
                         const std::string& config, const std::wstring& project) {
    const std::map<std::string, std::string> values{
        {"com", narrow(com)}, {"preset", preset}, {"target", target}, {"config", config}, {"project", narrow(project)}};
    return widen(expand_placeholders(tmpl, values));
}

// A program built by a preset other than the selected one.
struct OtherBuild {
    std::wstring preset;
    std::wstring target;
    std::filesystem::path exe;
    std::filesystem::file_time_type built;
};

// The programs the other presets have built, newest first: they still run while the selected preset
// is not built, or not even configured. Only the selected target's; when the selected preset has no
// target list yet, the remembered target's, and failing that every program.
std::vector<OtherBuild> other_builds(const ProjectView& v) {
    std::vector<OtherBuild> all;
    for (size_t i = 0; i < v.presets.size(); ++i) {
        if (i == v.preset) continue;
        for (const auto& t : read_codemodel(v.presets[i].binary_dir).targets) {
            if (t.type != "EXECUTABLE") continue;
            const auto exe = first_exe(t);
            if (!file_exists(exe)) continue;
            std::error_code ec;
            const auto built = std::filesystem::last_write_time(exe, ec);
            all.push_back({widen(v.presets[i].name), widen(t.name), exe, ec ? std::filesystem::file_time_type{} : built});
        }
    }
    const bool known = !v.executables.empty();
    const std::string wanted = known ? narrow(v.target_name()) : v.choice.target;
    std::vector<OtherBuild> out;
    for (const auto& b : all)
        if (wanted.empty() || iequals_ascii(narrow(b.target), wanted)) out.push_back(b);
    if (out.empty() && !known) out = std::move(all);
    std::stable_sort(out.begin(), out.end(), [](const OtherBuild& a, const OtherBuild& b) { return a.built > b.built; });
    return out;
}

// The selected preset's program cannot run but another preset's can: Run offers those instead.
bool offer_other_builds(const ProjectView& v) {
    return !file_exists(v.exe) && (v.problem.empty() || v.executables.empty()) && !v.presets.empty();
}

}  // namespace

std::wstring ProjectView::preset_name() const { return active() ? widen(active()->name) : std::wstring(); }
std::wstring ProjectView::target_name() const {
    return target < executables.size() ? widen(executables[target].name) : std::wstring();
}

bool App::is_project(const std::wstring& root) const {
    for (const auto& r : repos_)
        if (r.path == root) return r.cmake;
    // Found some other way (file search, a folder outside dev.project_roots): a CMake project root
    // is a project all the same.
    return is_cmake_dir(root);
}

bool App::is_cmake_dir(const std::wstring& dir) const {
    if (dir.empty()) return false;
    auto it = cmake_dirs_.find(dir);
    if (it == cmake_dirs_.end()) it = cmake_dirs_.emplace(dir, is_cmake_project_root(dir)).first;
    return it->second;
}

std::string App::vs_choice() const { return store_.current()->get_string(keys::kDefaultVs); }

const std::vector<ComPort>& App::com_ports() {
    if (com_ports_stale_) {
        com_ports_ = list_com_ports();
        com_ports_stale_ = false;
    }
    return com_ports_;
}

void App::invalidate_project(const std::wstring& root) {
    projects_invalidated_at_ = GetTickCount64();  // a background build started before this is dropped
    if (root.empty()) project_pending_.clear();
    else project_pending_.erase(root);
    if (root.empty()) projects_.clear();
    else projects_.erase(root);
}

ProjectView build_project_view(const std::wstring& root, const ProjectChoice& choice, const std::string& default_args,
                               const std::vector<ComPort>& ports) {
    ProjectView v;
    v.root = root;
    v.name = std::filesystem::path(root).filename().wstring();
    v.choice = choice;
    v.built_at = GetTickCount64();

    PresetsResult presets = load_cmake_presets(root, env_lookup);
    v.presets = std::move(presets.presets);
    if (v.presets.empty()) v.presets = build_dirs_as_presets(root);
    if (v.presets.empty()) {
        v.problem = presets.errors.empty() ? std::wstring(loc(L"No CMakePresets.json, and the project was not configured in VS yet",
                                                             L"CMakePresets.json yok ve proje henüz VS'te configure edilmemiş"))
                                           : fmt(loc(L"CMakePresets.json could not be read: {}", L"CMakePresets.json okunamadı: {}"),
                                                 widen(presets.errors.front()));
        return v;
    }

    v.preset_guessed = true;
    if (auto g = guess_active_preset(v.presets)) v.preset = *g;
    for (size_t i = 0; i < v.presets.size(); ++i) {
        if (v.presets[i].name == v.choice.preset) {
            v.preset = i;
            v.preset_guessed = false;
        }
    }

    const auto& bin = v.presets[v.preset].binary_dir;
    // So the next configure produces the target list for Kamil too. Not for a preset that was never
    // configured: looking at a project must not create folders in it (submit_vs asks then).
    if (is_configured(bin)) write_codemodel_query(bin);
    v.model = read_codemodel(bin);
    for (const auto& t : v.model.targets)
        if (t.type == "EXECUTABLE") v.executables.push_back(t);
    if (v.executables.empty()) {
        v.problem = v.model.valid ? std::wstring(loc(L"The project has no executable target", L"Projede çalıştırılabilir hedef yok"))
                                  : fmt(loc(L"No target list yet: configure this preset in VS first ({})",
                                            L"Hedef listesi yok: önce VS'te bu preset ile configure edin ({})"),
                                        widen(v.model.error));
    } else {
        const std::string wanted = v.choice.target.empty() ? narrow(v.name) : v.choice.target;
        for (size_t i = 0; i < v.executables.size(); ++i)
            if (iequals_ascii(v.executables[i].name, wanted)) v.target = i;
        v.exe = first_exe(v.executables[v.target]);
    }

    // COM port: the remembered port, else the same device under a new number, else the only port.
    const std::wstring want_port = widen(v.choice.com_port), want_hwid = widen(v.choice.com_hwid);
    const ComPort* port = nullptr;
    for (const auto& p : ports)
        if (!want_port.empty() && p.port == want_port && (want_hwid.empty() || p.hwid.empty() || p.hwid == want_hwid)) port = &p;
    if (!port && !want_hwid.empty())
        for (const auto& p : ports)
            if (p.hwid == want_hwid) port = &p;
    if (!port && want_port.empty() && ports.size() == 1) port = &ports.front();
    if (port) {
        v.com = port->port;
        v.com_label = port->friendly_name.empty() ? port->port : port->friendly_name;
    }

    v.args_template = v.choice.args.empty() ? default_args : v.choice.args;
    v.args = expand_args(v.args_template, v.com, narrow(v.preset_name()), narrow(v.target_name()), v.model.configuration, v.name);
    if (v.problem.empty() && v.args_template.find("{com}") != std::string::npos && v.com.empty())
        v.problem = ports.empty() ? loc(L"The arguments need {com} but no serial port is connected", L"Argümanlar {com} istiyor ama bağlı seri port yok")
                                  : loc(L"No COM port selected", L"COM port seçilmedi");
    return v;
}

const ProjectView& App::project_view(const std::wstring& root, bool fresh) {
    auto it = projects_.find(root);
    if (it != projects_.end() && !fresh && GetTickCount64() - it->second.built_at < kProjectCacheMs) return it->second;
    return projects_[root] = build_project_view(root, project_state_.get(root), store_.current()->get_string(keys::kDefaultArgs), com_ports());
}

const ProjectView* App::project_view_cached(const std::wstring& root) {
    const ULONGLONG now = GetTickCount64();
    auto it = projects_.find(root);
    const bool fresh = it != projects_.end() && now - it->second.built_at < kProjectCacheMs;
    if (!fresh) {
        auto pending = project_pending_.find(root);
        if (pending == project_pending_.end() || now - pending->second > 30'000) {  // a hung disk gets another try later
            project_pending_[root] = now;
            const HWND target = hwnd_;
            std::thread([target, root, choice = project_state_.get(root), args = store_.current()->get_string(keys::kDefaultArgs)] {
                post_owned(target, WM_KAMIL_PROJECT_READY, new ProjectView(build_project_view(root, choice, args, list_com_ports())));
            }).detach();
        }
    }
    return it == projects_.end() ? nullptr : &it->second;
}

void App::on_project_ready(std::unique_ptr<ProjectView> view) {
    project_pending_.erase(view->root);
    auto it = projects_.find(view->root);
    if (it != projects_.end() && it->second.built_at > view->built_at) return;  // built since, on the UI thread
    if (view->built_at < projects_invalidated_at_) return;                     // presets or codemodel changed since
    // The choice may have changed while it was read (preset picked in the panel): read it again then.
    const ProjectChoice now = project_state_.get(view->root);
    const ProjectChoice& was = view->choice;
    if (was.preset != now.preset || was.target != now.target || was.args != now.args || was.com_port != now.com_port) return;
    projects_[view->root] = std::move(*view);
    if (launcher_.visible()) launcher_.refresh_footer();
}

void App::warm_projects() {
    std::vector<std::wstring> roots;
    for (const auto& r : repos_)
        if (r.cmake) roots.push_back(r.path);
    if (warm_.joinable()) {
        warm_cancel_ = true;
        warm_.join();
    }
    warm_cancel_ = false;
    if (roots.empty()) return;
    warm_ = std::thread([this, roots = std::move(roots)] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const ULONGLONG start = GetTickCount64();
        size_t models = 0;
        for (const auto& root : roots) {
            PresetsResult presets = load_cmake_presets(root, env_lookup);
            if (presets.presets.empty()) presets.presets = build_dirs_as_presets(root);
            for (const auto& p : presets.presets) {
                if (warm_cancel_) return;
                models += read_codemodel(p.binary_dir).valid;  // fills the codemodel cache
            }
        }
        warm_ms_ = GetTickCount64() - start;
        log_line("[projects] warmed " + std::to_string(roots.size()) + " projects, " + std::to_string(models) + " codemodels in " +
                 std::to_string(warm_ms_) + " ms");
    });
}

std::wstring App::job_title(const Job& job) const {
    std::wstring title = vs_job_verb(job.kind);
    if (!job.label.empty()) title += L" " + job.label;
    const std::wstring project = std::filesystem::path(job.root).filename().wstring();
    if (!project.empty()) title += L" — " + project;
    return title;
}

std::wstring App::job_status() const {
    for (const auto& j : jobs_) {
        if (!j.running) continue;
        const ULONGLONG s = (GetTickCount64() - j.started) / 1000;
        wchar_t clock[16];
        swprintf(clock, 16, L"%llu:%02llu", s / 60, s % 60);
        std::wstring out = L"⚒ " + (j.text.empty() ? job_title(j) : j.text) + L"  " + clock;
        if (jobs_.size() > 1) out += fmt(loc(L"   +{} queued", L"   +{} sırada"), std::to_wstring(jobs_.size() - 1));
        return out;
    }
    if (!jobs_.empty()) return fmt(loc(L"⚒ {} queued", L"⚒ {} işi sırada"), std::to_wstring(jobs_.size()));
    if (last_job_.finished && GetTickCount64() - last_job_.finished < 60'000) {
        const size_t nl = last_job_.text.find(L'\n');
        return nl == std::wstring::npos ? last_job_.text : last_job_.text.substr(0, nl);
    }
    return {};
}

std::wstring App::project_context(const std::wstring& root) {
    const ProjectView* view = project_view_cached(root);  // drawn with the footer: no disk here
    if (!view) return {};
    const ProjectView& v = *view;
    // The preset only: the target and COM port are in the preview and in Ctrl+K.
    return v.active() ? L"⚒ " + v.preset_name() : std::wstring();  // ⚒ build preset (⚙ is the settings menu)
}

// ---------------------------------------------------------------------------------------------
// Job list: visible queue with cancel

std::vector<Item> App::job_actions(const std::wstring& root) const {
    std::vector<Item> items;
    const ULONGLONG now = GetTickCount64();
    for (const auto& j : jobs_) {
        if (!root.empty() && j.root != root) continue;
        std::wstring sub;
        if (j.cancelling) {
            sub = loc(L"Cancelling…", L"İptal ediliyor…");
        } else if (j.running) {
            const ULONGLONG s = (now - j.started) / 1000;
            wchar_t clock[16];
            swprintf(clock, 16, L"%llu:%02llu", s / 60, s % 60);
            sub = fmt(loc(L"Running {}", L"Sürüyor {}"), clock) + (j.text.empty() ? std::wstring() : L"     " + j.text);
        } else {
            sub = loc(L"Queued: starts when the job before it finishes", L"Sırada: önceki iş bitince başlar");
        }
        items.push_back(make_action(L"cancel-job:" + std::to_wstring(j.id), fmt(loc(L"Cancel {}", L"İptal et: {}"), job_title(j)), {},
                                    kGlyphCancel, sub));
    }
    return items;
}

void App::show_jobs() {
    Item parent;
    parent.kind = ItemKind::Command;
    parent.key = L"kamil:jobs";
    parent.target = L"jobs";
    parent.title = loc(L"Kamil: VS jobs", L"Kamil: VS işleri");
    std::vector<Item> items = job_actions({});
    if (items.size() > 1)
        items.push_back(make_action(L"cancel-all-jobs", loc(L"Cancel all", L"Tümünü iptal et"), {}, kGlyphCancel,
                                    fmt(loc(L"{} jobs", L"{} iş"), std::to_wstring(items.size()))));
    if (items.empty()) {
        std::wstring sub = last_job_.text;
        if (const size_t nl = sub.find(L'\n'); nl != std::wstring::npos) sub.resize(nl);
        items.push_back(make_action(L"jobs-none", loc(L"No Visual Studio jobs running or queued", L"Çalışan ya da sırada bekleyen VS işi yok"), {}, kGlyphCheck,
                                    sub.empty() ? std::wstring() : fmt(loc(L"Last: {}", L"Son: {}"), sub)));
    }
    items.push_back(make_action(L"open-log", loc(L"Open the log", L"Günlüğü aç"), {}, kGlyphInfo, log_file().wstring()));
    if (!launcher_.visible()) launcher_.show();
    launcher_.show_list(parent, std::move(items), loc(L"VS jobs: Enter cancels the selected job", L"VS işleri: Enter seçili işi iptal eder"));
}

void App::cancel_job(uint64_t id) {
    for (auto& j : jobs_) {
        if (j.id != id) continue;
        if (vs_->cancel(id) && j.running) j.cancelling = true;
    }
    launcher_.refresh_footer();
}

bool App::run_job_action(const Item& parent, const std::wstring& action) {
    if (action.rfind(L"cancel-job:", 0) == 0) {
        cancel_job(std::wcstoull(action.c_str() + 11, nullptr, 10));
    } else if (action == L"cancel-all-jobs") {
        std::vector<uint64_t> ids;
        for (const auto& j : jobs_) ids.push_back(j.id);
        for (auto it = ids.rbegin(); it != ids.rend(); ++it) cancel_job(*it);  // queued ones first, so none starts meanwhile
    } else if (action == L"jobs-none") {
        launcher_.hide();
        return true;
    } else if (action == L"open-log") {
        launcher_.hide();
        const auto file = log_file();
        executor_->post([file] { open_in_editor(file); });
        return true;
    } else {
        return false;
    }
    if (parent.target == L"jobs") show_jobs();
    else if (!parent.key.empty() && launcher_.visible()) launcher_.reopen_actions(parent);
    return true;
}

void App::update_job_timer() {
    if (!jobs_.empty()) SetTimer(hwnd_, 4 /* job clock */, 1000, nullptr);
    else KillTimer(hwnd_, 4);
    std::wstring tip = L"Kamil — ";
    const std::wstring status = job_status();
    tray_.set_tooltip(tip + (jobs_.empty() || status.empty() ? widen(hotkey_text_) : status.substr(0, 100)));
}

// ---------------------------------------------------------------------------------------------
// Actions

std::vector<Item> App::project_actions(const Item& repo) {
    std::vector<Item> list = job_actions(repo.path);  // running / queued jobs of this project first: cancel
    // After a failed build: its first error, one Enter away.
    if (auto j = project_jobs_.find(repo.path); j != project_jobs_.end() && !j->second.ok && !j->second.error_file.empty())
        list.push_back(make_action(L"proj-goto-error", loc(L"Go to the first error", L"İlk hataya git"), {}, kGlyphWarning, j->second.first_error));
    const ProjectView& v = project_view(repo.path, true);
    const std::wstring vs_label = vs_choice() == "vs2022" ? L"VS 2022" : L"VS 2026";
    const std::wstring& devenv = tools_.devenv(vs_choice());
    const std::wstring preset = v.preset_name();
    const std::wstring target = v.target_name();
    const std::wstring problem = v.problem.empty() ? std::wstring() : L"⚠ " + v.problem;
    // Subtitles: "<what happens>     <arguments>", separated by space, not by dots. The preset is in
    // the section heading ("Project · x64-debug"); only runs of other presets name theirs.
    auto sub = [&](std::initializer_list<std::wstring> parts) {
        std::wstring out;
        for (const auto& p : parts) {
            if (p.empty()) continue;
            if (!out.empty()) out += L"     ";
            out += p;
        }
        return out;
    };

    list.push_back(make_action(L"proj-configure", L"Configure", {}, kGlyphRefresh,
                               fmt(loc(L"CMake configure in {}", L"{}'da CMake configure"), vs_label)));
    list.push_back(make_action(L"proj-build", L"Build", devenv, kGlyphPlay, vs_label + L" Build All"));
    list.push_back(make_action(L"proj-debug", L"Debug " + target, devenv, kGlyphPlay,
                               !problem.empty() ? problem
                                                : sub({store_.current()->get_bool(keys::kBuildBeforeDebug)
                                                           ? fmt(loc(L"build in {} → start → attach", L"{}'da derle → başlat → bağlan"), vs_label)
                                                           : fmt(loc(L"start → attach {}", L"başlat → {} bağlan"), vs_label),
                                                       v.args})));
    // The last build of this preset failed: the program that runs is an older one.
    std::wstring stale;
    if (auto j = project_jobs_.find(repo.path); j != project_jobs_.end() && !j->second.ok && !j->second.cancelled &&
                                                (j->second.kind == VsJob::Kind::Build || j->second.kind == VsJob::Kind::Rebuild) &&
                                                j->second.label == preset && file_exists(v.exe))
        stale = loc(L"⚠ old: build failed", L"⚠ eski: build başarısız");
    // Builds of the other presets: run them side by side, or instead while this preset is not built.
    const std::vector<OtherBuild> others = other_builds(v);
    const bool offer_others = offer_other_builds(v) && !others.empty();
    auto run_title = [&](const std::wstring& t) { return t.empty() ? std::wstring(loc(L"Run", L"Çalıştır")) : fmt(loc(L"Run {}", L"Çalıştır {}"), t); };
    list.push_back(make_action(L"proj-run", run_title(target), file_exists(v.exe) ? v.exe.wstring() : std::wstring(), kGlyphPlay,
                               offer_others ? fmt(loc(L"not built for {}: pick another preset's build", L"{} için derlenmemiş: başka preset'in build'ini seç"),
                                                  preset)
                               : !problem.empty() ? problem
                                                  : sub({stale, file_exists(v.exe) ? ago(v.exe) : std::wstring(loc(L"not built", L"derlenmemiş")), v.args})));
    if (const ConfigurePreset* a = v.active()) {
        // "out\build\x64-debug" rather than the whole path: the end is what tells presets apart.
        std::wstring shown = a->binary_dir.lexically_relative(repo.path).wstring();
        if (shown.empty() || shown.rfind(L"..", 0) == 0) shown = a->binary_dir.wstring();
        const bool exists = is_configured(a->binary_dir);
        list.push_back(make_action(L"proj-outdir", loc(L"Open build folder", L"Build klasörünü aç"), {}, kGlyphFolder,
                                   sub({exists ? std::wstring() : std::wstring(loc(L"not configured yet", L"henüz configure edilmemiş")), shown})));
    }
    list.push_back(make_action(L"pick-preset", L"Preset: " + (preset.empty() ? L"—" : preset), {}, kGlyphPreset,
                               fmt(v.preset_guessed ? loc(L"{} presets, the one configured last in VS", L"{} preset, VS'te son configure edilen")
                                                    : loc(L"{} presets, chosen in Kamil: selected in VS before each job", L"{} preset, Kamil'de seçilen: her işten önce VS'te seçilir"),
                                   std::to_wstring(v.presets.size()))));
    if (v.executables.size() > 1)
        list.push_back(make_action(L"pick-target", fmt(loc(L"Target: {}", L"Hedef: {}"), target), {}, kGlyphTarget,
                                   fmt(loc(L"{} executable targets", L"{} çalıştırılabilir hedef"), std::to_wstring(v.executables.size()))));
    list.push_back(make_action(L"pick-com", L"COM port: " + (v.com.empty() ? L"—" : v.com), {}, kGlyphSerial,
                               v.com.empty() ? fmt(loc(L"{} ports connected", L"{} port bağlı"), std::to_wstring(com_ports().size())) : v.com_label));
    list.push_back(make_action(L"edit-args", fmt(loc(L"Arguments: {}", L"Argümanlar: {}"), v.args_template.empty() ? std::wstring(L"—") : widen(v.args_template)),
                               {}, kGlyphEdit,
                               v.args.empty() ? std::wstring(loc(L"{com}, {preset}, {target}, {config} can be used", L"{com}, {preset}, {target}, {config} kullanılabilir"))
                                              : L"→ " + v.args));

    for (const auto& b : others)
        list.push_back(make_action(L"proj-run:" + b.preset + L"|" + b.target, run_title(b.target), b.exe.wstring(), kGlyphPlay,
                                   sub({b.preset, ago(b.exe)})));
    list.push_back(make_action(L"proj-rebuild", L"Rebuild", devenv, kGlyphRefresh, vs_label + L" Rebuild All"));
    list.push_back(make_action(L"proj-reconfigure", loc(L"Delete cache and reconfigure", L"Önbelleği sil ve yeniden yapılandır"), {}, kGlyphRefresh,
                               vs_label + L" Delete Cache and Reconfigure"));
    return list;
}

bool App::quick_action(const Item& item, wchar_t key) {
    if (inside_ && key == L'X') {
        show_left_out(&item);
        return true;
    }
    if (item.code && key == L'E') return activate_inside(item, LaunchMode::Normal);
    if (system_quick_action(item, key)) return true;
    if (item.kind == ItemKind::File || item.kind == ItemKind::Folder) {
        if (key == L'X' && usb_of(item)) return run_usb_action(item, L"usb-eject");
        if (key == L'E') {
            edit_file(item);
            return true;
        }
        if (key == L'R' && item.kind == ItemKind::File) {
            run_script(item, false);
            return true;
        }
        return false;
    }
    if (item.kind != ItemKind::Repo || !is_project(item.path)) return false;
    switch (key) {
        case L'C': return run_project_action(item, L"proj-configure");
        case L'D': return run_project_action(item, L"proj-debug");
        case L'B': return run_project_action(item, L"proj-build");
        case L'R': return run_project_action(item, L"proj-run");
        default: return false;
    }
}

bool App::run_project_action(const Item& repo, const std::wstring& action) {
    set_last_project(repo.path);
    auto choice = project_state_.get(repo.path);
    auto save_choice = [&] {
        project_state_.set(repo.path, choice);
        project_state_.save(paths_.projects_file());
        invalidate_project(repo.path);
    };

    if (action == L"proj-debug" || action == L"proj-build" || action == L"proj-rebuild" || action == L"proj-configure" ||
        action == L"proj-reconfigure") {
        const ProjectView& v = project_view(repo.path, true);
        if (action == L"proj-debug" && !v.problem.empty()) {
            notify(loc(L"Debug could not start", L"Debug başlatılamadı"), v.problem, Tray::Balloon::Warning);
            if (v.problem.find(L"COM") != std::wstring::npos) run_project_action(repo, L"pick-com");
            return true;
        }
        const VsJob::Kind kind = action == L"proj-debug"       ? VsJob::Kind::Debug
                                 : action == L"proj-build"     ? VsJob::Kind::Build
                                 : action == L"proj-rebuild"   ? VsJob::Kind::Rebuild
                                 : action == L"proj-configure" ? VsJob::Kind::Configure
                                                               : VsJob::Kind::Reconfigure;
        launcher_.hide();
        submit_vs(kind, repo);
        return true;
    }
    if (action == L"proj-run") {
        // Not built for the selected preset: a list of what the other presets have built, if anything.
        const ProjectView& v = project_view(repo.path, true);
        if (offer_other_builds(v)) {
            if (const auto others = other_builds(v); !others.empty()) {
                std::vector<Item> items;
                for (const auto& b : others) {
                    Item it = make_action(L"proj-run:" + b.preset + L"|" + b.target, fmt(loc(L"Run {}", L"Çalıştır {}"), b.target), b.exe.wstring(),
                                          kGlyphPlay, b.preset + L"     " + ago(b.exe));
                    it.completion = b.preset;
                    items.push_back(std::move(it));
                }
                const std::wstring what = v.target_name().empty() ? v.name : v.target_name();
                launcher_.show_list(repo, std::move(items),
                                    fmt(loc(L"{} is not built for {}: run another preset's build", L"{}, {} için derlenmemiş: başka preset'in build'ini çalıştır"),
                                        what, v.preset_name()));
                return true;
            }
        }
        launcher_.hide();
        run_project_exe(repo, {}, {});
        return true;
    }
    if (action == L"proj-goto-error") {
        auto j = project_jobs_.find(repo.path);
        if (j == project_jobs_.end() || j->second.error_file.empty()) return true;
        launcher_.hide();
        open_at_line(j->second.error_file, j->second.error_line, 0);
        return true;
    }
    if (action == L"proj-outdir") {
        const ProjectView& v = project_view(repo.path, true);
        if (!v.active()) return true;
        const std::filesystem::path dir = v.active()->binary_dir;
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) {
            notify(loc(L"No build folder yet", L"Build klasörü henüz yok"),
                   fmt(loc(L"{}\nConfigure the preset in VS with Alt+C.", L"{}\nPreset'i Alt+C ile VS'te configure edin."), dir.wstring()),
                   Tray::Balloon::Warning);
            return true;
        }
        launcher_.hide();
        run_detached(tools_.explorer, quote_arg(dir.wstring()), dir.wstring(), false, dir.filename().wstring());
        return true;
    }
    if (action.rfind(L"proj-run:", 0) == 0) {  // proj-run:<preset>|<target> (a target name has no '|')
        const std::wstring value = action.substr(9);
        const size_t bar = value.rfind(L'|');
        launcher_.hide();
        run_project_exe(repo, value.substr(0, bar), bar == std::wstring::npos ? std::wstring() : value.substr(bar + 1));
        return true;
    }

    if (action == L"pick-preset") {
        const ProjectView& v = project_view(repo.path, true);
        std::vector<Item> items;
        for (size_t i = 0; i < v.presets.size(); ++i) {
            const auto& p = v.presets[i];
            std::wstring sub = p.binary_dir.wstring();
            if (!p.display_name.empty()) sub = widen(p.display_name) + L"   " + sub;
            Item it = make_action(L"set-preset:" + widen(p.name), widen(p.name), {}, i == v.preset ? kGlyphCheck : kGlyphPreset, sub);
            it.completion = widen(p.name);
            items.push_back(std::move(it));
        }
        launcher_.show_list(repo, std::move(items), fmt(loc(L"Pick a preset (Tab completes) — {}", L"Preset seç (Tab tamamlar) — {}"), repo.title));
        return true;
    }
    if (action == L"pick-target") {
        const ProjectView& v = project_view(repo.path, true);
        std::vector<Item> items;
        for (size_t i = 0; i < v.executables.size(); ++i) {
            const auto exe = first_exe(v.executables[i]);
            Item it = make_action(L"set-target:" + widen(v.executables[i].name), widen(v.executables[i].name),
                                  file_exists(exe) ? exe.wstring() : std::wstring(), i == v.target ? kGlyphCheck : kGlyphTarget, exe.wstring());
            it.completion = it.title;
            items.push_back(std::move(it));
        }
        launcher_.show_list(repo, std::move(items), fmt(loc(L"Pick a target — {}", L"Hedef seç — {}"), repo.title));
        return true;
    }
    if (action == L"pick-com") {
        com_ports_stale_ = true;
        const ProjectView& v = project_view(repo.path, true);
        std::vector<Item> items;
        for (const auto& p : com_ports()) {
            std::wstring sub = p.friendly_name;
            if (!p.manufacturer.empty()) sub += L" — " + p.manufacturer;
            if (!p.hwid.empty()) sub += L"   " + p.hwid;
            Item it = make_action(L"set-com:" + p.port + L"|" + p.hwid, p.port, {}, p.port == v.com ? kGlyphCheck : kGlyphSerial, sub);
            it.completion = p.port;
            items.push_back(std::move(it));
        }
        items.push_back(make_action(L"set-com:|", loc(L"No COM port", L"COM port kullanma"), {}, kGlyphSerial,
                                    loc(L"{com} stays empty in the arguments", L"Argümanlarda {com} boş kalır")));
        launcher_.show_list(repo, std::move(items), fmt(loc(L"Pick a COM port — {}", L"COM port seç — {}"), repo.title));
        return true;
    }
    if (action == L"edit-args") {
        const ProjectView& v = project_view(repo.path, true);
        const std::wstring root = repo.path;
        const Item parent = repo;
        launcher_.prompt(repo, loc(L"Program arguments", L"Program argümanları"), widen(v.args_template),
                         loc(L"Placeholders {com} {preset} {target} {config} {project}; empty uses dev.default_args",
                             L"{com} {preset} {target} {config} {project} yer tutucuları; boş bırakılırsa dev.default_args"),
                         [this, root, parent](const std::wstring& text) {
                             auto c = project_state_.get(root);
                             c.args = narrow(trim(std::wstring_view(text)));
                             project_state_.set(root, c);
                             project_state_.save(paths_.projects_file());
                             invalidate_project(root);
                             launcher_.reopen_actions(parent);
                         });
        return true;
    }
    if (action.rfind(L"set-preset:", 0) == 0) {
        choice.preset = narrow(action.substr(11));
        save_choice();
        launcher_.reopen_actions(repo);
        return true;
    }
    if (action.rfind(L"set-target:", 0) == 0) {
        choice.target = narrow(action.substr(11));
        save_choice();
        launcher_.reopen_actions(repo);
        return true;
    }
    if (action.rfind(L"set-com:", 0) == 0) {
        const std::wstring value = action.substr(8);
        const size_t bar = value.find(L'|');
        choice.com_port = narrow(value.substr(0, bar));
        choice.com_hwid = bar == std::wstring::npos ? std::string() : narrow(value.substr(bar + 1));
        save_choice();
        launcher_.reopen_actions(repo);
        return true;
    }
    return false;
}

void App::run_project_exe(const Item& repo, const std::wstring& preset_override, const std::wstring& target_override) {
    const ProjectView& v = project_view(repo.path, true);
    std::filesystem::path exe = v.exe;
    std::wstring preset = v.preset_name();
    std::wstring target = v.target_name();
    std::wstring args = v.args;
    if (!preset_override.empty()) {
        // Another preset's build: its own program, and the arguments expanded for that preset.
        const std::string wanted = narrow(target_override.empty() ? target : target_override);
        exe.clear();
        for (const auto& p : v.presets) {
            if (widen(p.name) != preset_override) continue;
            const CodeModel model = read_codemodel(p.binary_dir);
            for (const auto& t : model.targets) {
                if (t.type != "EXECUTABLE" || !iequals_ascii(t.name, wanted)) continue;
                exe = first_exe(t);
                target = widen(t.name);
                args = expand_args(v.args_template, v.com, p.name, t.name, model.configuration, v.name);
            }
        }
        preset = preset_override;
        if (exe.empty()) {
            notify(loc(L"Could not run", L"Çalıştırılamadı"),
                   fmt(loc(L"The {} preset has no build of {}.", L"{} preset'inde {} derlenmemiş."), preset, widen(wanted)), Tray::Balloon::Warning);
            return;
        }
    }
    // The selected preset's problems stop its own program only; a missing COM port stops every run.
    const bool com_problem = v.problem.find(L"COM") != std::wstring::npos;
    if (!v.problem.empty() && ((preset_override.empty() && v.executables.empty()) || com_problem)) {
        notify(loc(L"Could not run", L"Çalıştırılamadı"), v.problem, Tray::Balloon::Warning);
        return;
    }
    if (!file_exists(exe)) {
        notify(loc(L"Could not run", L"Çalıştırılamadı"),
               fmt(loc(L"Not built yet: {}\nBuild it in VS with Alt+B.", L"Henüz derlenmemiş: {}\nAlt+B ile VS'te derleyin."), exe.wstring()),
               Tray::Balloon::Warning);
        return;
    }
    const std::wstring label = target + L" [" + preset + L"]" + (v.com.empty() ? L"" : L" " + v.com);
    if (store_.current()->get_string(keys::kRunIn) == "kamil") {
        const Item repo_copy = repo;
        const std::wstring preset_copy = preset_override, target_copy = target_override;
        start_in_console(label, exe.wstring() + L"  " + args, repo.path, exe.wstring(), args, exe.parent_path().wstring(),
                         [this, repo_copy, preset_copy, target_copy] { run_project_exe(repo_copy, preset_copy, target_copy); });
        show_console(true);
        return;
    }
    std::wstring error;
    auto proc = launch_process(exe.wstring(), args, exe.parent_path().wstring(), L"Kamil ▸ " + label, false, &error);
    if (!proc) {
        notify(fmt(loc(L"{} could not be started", L"{} başlatılamadı"), target), error, Tray::Balloon::Error);
        return;
    }
    CloseHandle(static_cast<HANDLE>(proc->thread));
    CloseHandle(static_cast<HANDLE>(proc->process));
}

void App::submit_vs(VsJob::Kind kind, const Item& repo) {
    for (const auto& j : jobs_) {
        if (j.root == repo.path && j.kind == kind && !j.running) {
            notify(fmt(loc(L"{} is already queued", L"{} zaten sırada"), job_title(j)),
                   loc(L"\"Kamil: VS jobs\" shows the queue and cancels jobs.", L"\"Kamil: VS işleri\" sırayı gösterir ve iş iptal eder."),
                   Tray::Balloon::Info);
            return;
        }
    }
    const ProjectView& v = project_view(repo.path, true);
    const auto s = store_.current();
    VsJob job;
    job.kind = kind;
    job.folder = repo.path;
    job.devenv = tools_.devenv(vs_choice());
    // The wanted version, unless only the other one is installed (Tools::devenv falls back).
    job.dte_version = vs_choice() == "vs2022" ? L"17.0" : L"18.0";
    if (!job.devenv.empty()) job.dte_version = job.devenv == tools_.devenv_2022 ? L"17.0" : L"18.0";
    job.label = v.preset_name();
    // VS configures this folder now. A guessed preset that was never configured may not be VS's own.
    if (v.active() && (!v.preset_guessed || is_configured(v.active()->binary_dir))) write_codemodel_query(v.active()->binary_dir);
    job.wait_ms = static_cast<uint32_t>(s->get_int(keys::kVsWaitSeconds) * 1000);
    job.build_first = s->get_bool(keys::kBuildBeforeDebug);
    job.exe = v.exe.wstring();
    job.args = v.args;
    job.cwd = v.exe.parent_path().wstring();
    job.console_title = L"Kamil ▸ " + v.target_name() + L" [" + v.preset_name() + L"]" + (v.com.empty() ? L"" : L" " + v.com);
    job.configure_command = widen(s->get_string(keys::kVsConfigureCommand));
    job.reconfigure_command = widen(s->get_string(keys::kVsReconfigureCommand));
    // A preset chosen in Kamil is selected in Visual Studio before the job; without a choice Kamil
    // follows whatever VS has selected.
    if (!v.preset_guessed && v.active()) {
        job.preset = v.preset_name();
        job.preset_display = widen(v.active()->display_name);
        for (const auto& p : v.presets) {
            job.preset_names.push_back(widen(p.name));
            if (!p.display_name.empty()) job.preset_names.push_back(widen(p.display_name));
        }
    }
    Job entry;
    entry.kind = kind;
    entry.root = repo.path;
    entry.label = job.label;
    entry.queued = GetTickCount64();
    const size_t ahead = jobs_.size();
    entry.id = vs_->submit(std::move(job));
    entry.text = fmt(loc(L"{}: waiting in the queue…", L"{}: sırada bekliyor…"), job_title(entry));
    log_line(L"[app] queued #" + std::to_wstring(entry.id) + L" " + job_title(entry));
    if (ahead > 0)
        notify(fmt(loc(L"{} queued", L"{} sıraya alındı"), job_title(entry)),
               fmt(loc(L"{} job(s) ahead. \"Kamil: VS jobs\" shows the queue and cancels jobs.",
                       L"Önünde {} iş var. \"Kamil: VS işleri\" sırayı gösterir ve iş iptal eder."),
                   std::to_wstring(ahead)),
               Tray::Balloon::Info);
    jobs_.push_back(std::move(entry));
    update_job_timer();
}

// Ninja prints paths relative to the build folder when the compiler got them so.
std::wstring App::in_build_folder(const std::wstring& root, const std::wstring& file) {
    std::filesystem::path p(file);
    if (p.is_relative()) {
        const ProjectView* v = project_view_cached(root);
        p = (v && v->active() ? v->active()->binary_dir : std::filesystem::path(root)) / p;
    }
    return p.lexically_normal().make_preferred().wstring();
}

void App::on_vs_event(const VsEvent& e) {
    if (e.kind == VsJob::Kind::GoTo) {
        auto it = pending_goto_.find(e.job);
        if (it == pending_goto_.end()) return;
        const auto [file, line, column] = it->second;
        pending_goto_.erase(it);
        if (!e.ok) open_in_code(file, line, column);  // no Visual Studio has the project open
        return;
    }
    if (e.kind == VsJob::Kind::OpenSolution) {
        auto it = pending_solution_.find(e.job);
        if (it == pending_solution_.end()) return;
        const std::wstring sln = it->second;
        pending_solution_.erase(it);
        if (e.ok) return;  // already open: brought to the front
        const std::wstring& devenv = tools_.devenv(vs_choice());
        const std::wstring dir = std::filesystem::path(sln).parent_path().wstring();
        const std::wstring title = std::filesystem::path(sln).filename().wstring();
        if (devenv.empty()) run_detached(sln, {}, dir, false, title);  // the .sln file association
        else run_detached(devenv, quote_arg(sln), dir, false, title);
        return;
    }
    on_vs_job_console(e);
    if (e.type == VsEvent::Type::Output) return;
    if (e.kind == VsJob::Kind::Diagnose) {
        if (e.type != VsEvent::Type::Finished) return;
        if (e.ok) {
            const auto file = e.report;
            executor_->post([file] { open_in_editor(file); });
        } else {
            notify(loc(L"VS connection test", L"VS bağlantı testi"), e.text, Tray::Balloon::Error);
        }
        return;
    }
    auto it = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.id == e.job; });
    const bool showing_jobs = launcher_.action_parent() && launcher_.action_parent()->target == L"jobs";
    if (e.type == VsEvent::Type::Started) {
        if (it != jobs_.end()) {
            it->running = true;
            it->started = GetTickCount64();
        }
        if (showing_jobs) show_jobs();
        update_job_timer();
        launcher_.refresh_footer();
        return;
    }
    if (e.type == VsEvent::Type::Progress) {
        if (it != jobs_.end()) it->text = e.text;
        update_job_timer();
        launcher_.refresh_footer();
        return;
    }
    const bool was_running = it != jobs_.end() && it->running;
    std::wstring root;
    if (it != jobs_.end()) {
        root = it->root;
        ProjectJob& pj = project_jobs_[root];
        pj = ProjectJob{e.kind, it->label, e.ok, e.cancelled, std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(),
                        it->started ? GetTickCount64() - it->started : 0,
                        e.build.errors, e.build.warnings, {}};
        for (const auto& issue : e.build.issues) {
            if (!issue.error) continue;
            std::wstring where = std::filesystem::path(widen(issue.file)).filename().wstring();
            if (issue.line > 0) where += L":" + std::to_wstring(issue.line);
            pj.first_error = where + (where.empty() ? L"" : L"  ") + widen(issue.code) + (issue.code.empty() ? L"" : L" ") + widen(issue.message);
            // Of the linker there is no place to go to: "LINK", "main.obj".
            if (issue.line > 0 && !issue.file.empty()) {
                pj.error_file = in_build_folder(root, widen(issue.file));
                pj.error_line = issue.line;
            }
            break;
        }
        jobs_.erase(it);
    }
    last_job_ = LastJob{e.text, GetTickCount64(), e.ok};
    invalidate_project(root);
    if (e.kind == VsJob::Kind::Configure || e.kind == VsJob::Kind::Reconfigure) warm_projects();
    update_job_timer();
    // A queued job cancelled from the list needs no balloon: the list already shows it.
    if (!e.cancelled || was_running) {
        const size_t nl = e.text.find(L'\n');
        const std::wstring head = nl == std::wstring::npos ? e.text : e.text.substr(0, nl);
        const std::wstring rest = nl == std::wstring::npos ? std::wstring() : e.text.substr(nl + 1);
        const bool build = e.kind == VsJob::Kind::Build || e.kind == VsJob::Kind::Rebuild;
        auto pj = project_jobs_.find(root);
        // "✗ Build x64-debug başarısız — 1 hata, 0 uyarı, 1 sn": the title up to the dash, the
        // counts on the line below, so the title is not cut off.
        std::wstring title = head.rfind(L"✗ ", 0) == 0 || head.rfind(L"✓ ", 0) == 0 ? head.substr(2) : head;
        std::wstring counts;
        if (const size_t dash = title.find(L" — "); dash != std::wstring::npos) {
            counts = title.substr(dash + 3);
            title.resize(dash);
        }
        const bool locked = !e.build.locked.empty();  // Debug builds first
        if ((build || locked) && !e.ok && !e.cancelled && pj != project_jobs_.end()) {
            // A failed build: the first error in a box, and the two things one does next.
            ToastSpec spec;
            spec.level = ToastSpec::Level::Error;
            spec.title = title;
            spec.text = counts;
            spec.code = rest;
            if (!pj->second.error_file.empty()) {
                const std::wstring file = pj->second.error_file;
                const int line = pj->second.error_line;
                spec.buttons.push_back({loc(L"Go to error", L"İlk hataya git"), [this, file, line] { open_at_line(file, line, 0); }});
            }
            spec.buttons.push_back({loc(L"Open console", L"Konsolu aç"), [this] { show_console(true); }});
            if (locked) report_locked_build(root, in_build_folder(root, widen(e.build.locked)), e.kind, std::move(spec));
            else notify(std::move(spec));
        } else if (!counts.empty()) {
            ToastSpec spec;
            spec.level = e.cancelled ? ToastSpec::Level::Warning
                         : e.ok      ? ToastSpec::Level::Success
                                     : ToastSpec::Level::Error;
            spec.title = title;
            spec.text = rest.empty() ? counts : counts + L"\n" + rest;
            notify(std::move(spec));
        } else {
            notify(head, rest, e.ok || e.cancelled ? Tray::Balloon::Info : Tray::Balloon::Error);
        }
    }
    if (showing_jobs) show_jobs();
    launcher_.refresh_footer();
}

}  // namespace kamil
