// "Kamil: Install / Upgrade": a Release build run from its build folder (or anywhere but the
// installed copy) copies itself to %LOCALAPPDATA%\Programs\Kamil and continues from there.
// Debug builds never offer it: the installed Kamil is always a Release build.

#include <algorithm>

#include "app/app.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/settings_schema.h"
#include "core/text.h"
#include "core/version.h"
#include "kamil_version.h"
#include "platform/autostart.h"
#include "platform/install.h"
#include "platform/shell.h"

namespace kamil {

namespace {

constexpr wchar_t kInstallKey[] = L"kamil:install";

Version this_version() { return Version{{KAMIL_VERSION_MAJOR, KAMIL_VERSION_MINOR, KAMIL_VERSION_PATCH, KAMIL_VERSION_BUILD}}; }

}  // namespace

std::filesystem::path App::autostart_exe() const {
    if (paths_.portable) return paths_.exe;
    const auto installed = installed_exe_path();
    std::error_code ec;
    return !installed.empty() && std::filesystem::is_regular_file(installed, ec) ? installed : paths_.exe;
}

void App::refresh_install_offer() {
    install_offer_.reset();
#ifdef NDEBUG
    if (paths_.portable) return;  // a portable Kamil keeps its data next to itself: it is not installed
    const auto installed = installed_exe_path();
    if (installed.empty() || same_file(paths_.exe, installed)) return;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(installed, ec)) {
        install_offer_ = InstallOffer{};
        return;
    }
    // A copy without a version resource is older than any versioned build.
    const Version old = exe_file_version(installed).value_or(Version{});
    if (old < this_version()) install_offer_ = InstallOffer{true, old};
#endif
}

void App::make_install_item() {
    install_item_.reset();
    if (!install_offer_) return;
    const std::wstring now = widen(this_version().to_string());
    const std::wstring folder = installed_exe_path().parent_path().wstring();
    Item it;
    it.kind = ItemKind::Command;
    it.key = kInstallKey;
    it.target = L"install";
    if (install_offer_->upgrade) {
        it.title = fmt(loc(L"Kamil: Upgrade {} → {}", L"Kamil: Güncelle ({} → {})"), widen(install_offer_->installed.to_string()), now);
        it.subtitle = fmt(loc(L"Replaces the installed Kamil in {} with this build and restarts it",
                              L"{} içindeki kurulu Kamil'i bu build ile değiştirir ve yeniden başlatır"),
                          folder);
    } else {
        it.title = fmt(loc(L"Kamil: Install {}", L"Kamil: Kur ({})"), now);
        it.subtitle = fmt(loc(L"Copies this build to {}, adds it to the Start menu and starts it from there",
                              L"Bu build'i {} klasörüne kopyalar, Başlat menüsüne ekler ve oradan başlatır"),
                          folder);
    }
    it.keywords = L"install upgrade update kur güncelle yükle kurulum sürüm version";
    it.prepare();
    install_item_ = std::move(it);
}

void App::add_install_hit(std::vector<Hit>& hits) {
    if (!install_item_) return;
    const bool empty_query = trim(std::wstring_view(launcher_.query())).empty();
    const auto found = std::find_if(hits.begin(), hits.end(), [](const Hit& h) { return h.item->key == kInstallKey; });
    // The empty list always starts with it; a search shows it first when it matches at all.
    if (!empty_query && found == hits.end()) return;
    Hit hit{&*install_item_, 2'000'000, {}};
    if (found != hits.end()) {
        hit.positions = found->positions;
        hits.erase(found);
    }
    hits.insert(hits.begin(), std::move(hit));
    if (hits.size() > search_options_.limit) hits.resize(search_options_.limit);
}

void App::run_install() {
    launcher_.hide();
    const auto installed = installed_exe_path();
    const std::wstring version = widen(this_version().to_string());
    log_line(L"[install] " + paths_.exe.wstring() + L" -> " + installed.wstring() + L" (" + version + L")");

    if (const std::wstring err = install_exe(paths_.exe, installed); !err.empty()) {
        log_line(L"[install] failed: " + err);
        notify(loc(L"Kamil could not be installed", L"Kamil kurulamadı"), err, Tray::Balloon::Error);
        return;
    }
    if (const std::wstring err = create_start_menu_shortcut(installed); !err.empty()) log_line(L"[install] shortcut: " + err);
    // "Start with Windows" follows the installed copy, not this build folder.
    if (store_.current()->get_bool(keys::kStartWithWindows)) set_autostart(true, installed);

    if (const std::wstring err = start_after_install(installed); !err.empty()) {
        log_line(L"[install] " + err);
        refresh_install_offer();
        rebuild_items();
        notify(fmt(loc(L"Kamil {} installed", L"Kamil {} kuruldu"), version),
               fmt(loc(L"It could not be started: {}\nStart it from the Start menu after Kamil: Quit.",
                       L"Başlatılamadı: {}\nKamil: Çıkış'tan sonra Başlat menüsünden açın."),
                   err),
               Tray::Balloon::Warning);
        return;
    }
    DestroyWindow(hwnd_);  // the installed copy waits for this process to exit (--after-install)
}

}  // namespace kamil
