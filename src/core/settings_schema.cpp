#include "core/settings_schema.h"

#include "core/i18n.h"

namespace kamil {

namespace {

// A user visible text in both languages.
struct T {
    const char* en;
    const char* tr;
};

SettingDef def(std::string key, Kind kind, Value value, T title, T description = {"", ""}) {
    SettingDef d;
    d.key = std::move(key);
    d.kind = kind;
    d.def = std::move(value);
    d.title = title.en;
    d.title_tr = title.tr;
    d.description = description.en;
    d.description_tr = description.tr;
    return d;
}

SettingDef ranged(std::string key, int64_t value, int64_t min, int64_t max, T title, T description = {"", ""}) {
    SettingDef d = def(std::move(key), Kind::Int, Value(value), title, description);
    d.min = min;
    d.max = max;
    return d;
}

SettingDef choice(std::string key, std::vector<std::string> choices, std::string value, T title, T description = {"", ""}) {
    SettingDef d = def(std::move(key), Kind::Enum, Value(std::move(value)), title, description);
    d.choices = std::move(choices);
    return d;
}

SettingDef field(std::string name, Kind kind, Value value, T description, bool required = false) {
    SettingDef d = def(std::move(name), kind, std::move(value), {"", ""}, description);
    d.required = required;
    return d;
}

// Labels of Enum choices for the settings page: key, value, English, Turkish.
struct ChoiceTitle {
    const char* key;
    const char* value;
    T title;
};
const ChoiceTitle kChoiceTitles[] = {
    {keys::kLanguage, "auto", {"Auto", "Otomatik"}},
    {keys::kLanguage, "en", {"English", "English"}},
    {keys::kLanguage, "tr", {"Türkçe", "Türkçe"}},
    {keys::kNotifications, "kamil", {"Kamil", "Kamil"}},
    {keys::kNotifications, "windows", {"Windows", "Windows"}},
    {keys::kTheme, "auto", {"Auto", "Otomatik"}},
    {keys::kTheme, "dark", {"Dark", "Koyu"}},
    {keys::kTheme, "light", {"Light", "Açık"}},
    {keys::kScriptAction, "run", {"Run", "Çalıştır"}},
    {keys::kScriptAction, "edit", {"Edit", "Düzenle"}},
    {keys::kScriptEditor, "auto", {"Auto", "Otomatik"}},
    {keys::kScriptEditor, "code", {"VS Code", "VS Code"}},
    {keys::kScriptEditor, "notepad", {"Notepad", "Not Defteri"}},
    {keys::kScriptEditor, "default", {"File type", "Dosya türü"}},
    {keys::kDefaultVs, "vs2026", {"VS 2026", "VS 2026"}},
    {keys::kDefaultVs, "vs2022", {"VS 2022", "VS 2022"}},
    {keys::kRepoAction, "vs", {"Visual Studio", "Visual Studio"}},
    {keys::kRepoAction, "code", {"VS Code", "VS Code"}},
    {keys::kRepoAction, "explorer", {"Explorer", "Gezgin"}},
    {keys::kRepoAction, "terminal", {"Terminal", "Terminal"}},
    {keys::kTerminal, "wt", {"Windows Terminal", "Windows Terminal"}},
    {keys::kTerminal, "cmd", {"cmd", "cmd"}},
    {keys::kTerminal, "powershell", {"PowerShell", "PowerShell"}},
    {keys::kTerminal, "git-bash", {"Git Bash", "Git Bash"}},
    {keys::kRunIn, "kamil", {"Kamil Console", "Kamil Console"}},
    {keys::kRunIn, "console", {"Own window", "Kendi penceresi"}},
    {keys::kConsoleOnBuild, "on_error", {"On error", "Hatada"}},
    {keys::kConsoleOnBuild, "always", {"Always", "Her zaman"}},
    {keys::kConsoleOnBuild, "never", {"Never", "Hiç"}},
    {keys::kNotesWidget, "off", {"Off", "Kapalı"}},
    {keys::kNotesWidget, "desktop", {"Desktop", "Masaüstü"}},
    {keys::kNotesWidget, "top", {"On top", "Hep üstte"}},
    {keys::kSpellGesture, "both", {"Both", "İkisi"}},
    {keys::kSpellGesture, "double", {"Double", "Çift"}},
    {keys::kSpellGesture, "hold", {"Hold", "Basılı"}},
    {keys::kSpellGesture, "off", {"Off", "Kapalı"}},
};

Schema build() {
    Schema s;

    s.set_section_title("general", "General", "Genel");
    s.add(choice(keys::kLanguage, {"auto", "en", "tr"}, "auto", {"Language", "Dil"},
                 {"auto: follows the Windows display language", "auto: Windows görüntü dilini izler"}));
    {
        auto d = def(keys::kHotkey, Kind::Hotkey, "Alt+Space", {"Hotkey", "Ana kısayol"},
                     {"Global hotkey that shows and hides Kamil. Examples: Alt+Space, Ctrl+Space, Win+Space (Kamil takes it over from "
                      "the keyboard layout switch; Alt+Shift still switches layouts)",
                      "Kamil'i açıp kapatan global kısayol. Örnek: Alt+Space, Ctrl+Space, Win+Space (Kamil bunu klavye düzeni "
                      "değiştirmeden devralır; düzen Alt+Shift ile yine değişir)"});
        d.apply = Apply::Hotkey;
        s.add(std::move(d));
    }
    s.add(def(keys::kStartWithWindows, Kind::Bool, false, {"Start with Windows", "Windows ile başlat"},
              {"Start Kamil in the background when you sign in, before the other programs", "Oturum açılınca Kamil arka planda, öteki programlardan önce başlasın"}));
    s.add(def(keys::kRememberQuery, Kind::Bool, false, {"Remember last search", "Son aramayı hatırla"},
              {"Show the last search (selected) when the window opens again", "Pencere yeniden açıldığında son yazılan metin seçili olarak gelsin"}));
    s.add(def(keys::kHideOnFocusLoss, Kind::Bool, true, {"Hide on focus loss", "Odak kaybolunca gizle"},
              {"Close Kamil when another window is clicked", "Başka bir pencereye tıklanınca Kamil kapansın"}));
    s.add(choice(keys::kNotifications, {"kamil", "windows"}, "kamil", {"Notifications", "Bildirimler"},
                 {"kamil: Kamil's own cards above the tray, with buttons (go to the first error, open the console); windows: the "
                  "Windows notification",
                  "kamil: tray'in üstünde Kamil'in kendi kartları, düğmeleriyle (ilk hataya git, konsolu aç); windows: Windows "
                  "bildirimi"}));

    s.set_section_title("appearance", "Appearance", "Görünüm");
    s.add(choice(keys::kTheme, {"auto", "dark", "light"}, "auto", {"Theme", "Tema"},
                 {"auto: follows the Windows app theme", "auto: Windows uygulama temasını izler"}));
    s.add(def(keys::kAccent, Kind::Color, "auto", {"Accent color", "Vurgu rengi"},
              {"auto: Windows accent color, or #RRGGBB (selection and matched letters)",
               "auto: Windows vurgu rengi; ya da #RRGGBB (seçim ve eşleşen harfler)"}));
    s.add(ranged(keys::kWidth, 750, 480, 1400, {"Window width", "Pencere genişliği"}, {"Pixels at 100% scale", "%100 ölçekte piksel"}));
    s.add(ranged(keys::kMaxRows, 8, 3, 16, {"Visible rows", "Görünen satır sayısı"}));
    s.add(ranged(keys::kFontSize, 14, 11, 22, {"Font size", "Yazı boyutu"},
                 {"Size of result titles (pixels at 100%); other text scales with it",
                  "Sonuç başlıklarının boyutu (%100 ölçekte piksel); diğer metinler orantılı"}));
    s.add(ranged(keys::kPosition, 22, 0, 70, {"Vertical position", "Dikey konum"},
                 {"Top edge of the window, in percent of the screen height", "Pencerenin üst kenarı, ekran yüksekliğinin yüzdesi olarak"}));
    s.add(def(keys::kAnimations, Kind::Bool, true, {"Animations", "Animasyonlar"}, {"Short motion: the window fading in, the selection gliding between rows, the action panel and notifications sliding in", "Kısa hareketler: pencerenin açılışta belirmesi, seçimin satırlar arasında kayması, eylem paneli ve bildirimlerin kayarak gelmesi"}));
    s.add(def(keys::kFooter, Kind::Bool, true, {"Footer bar", "Alt bilgi çubuğu"},
              {"Context of the selected item (git branch, changes, path, running job) and key hints",
               "Seçili öğenin bağlamı (git dalı, değişiklikler, yol, çalışan iş) ve tuş ipuçları"}));
    s.add(def(keys::kPreview, Kind::Bool, false, {"Preview pane", "Önizleme paneli"},
              {"Details of the selected result at the right (the window widens by 170); Ctrl+I turns it on and off and is remembered until this setting changes",
               "Seçili sonucun ayrıntıları sağda (pencere 170 genişler); Ctrl+I açıp kapatır, bu ayar değişene kadar hatırlanır"}));

    s.set_section_title("search", "Search", "Arama");
    s.add(ranged(keys::kMaxResults, 50, 10, 500, {"Maximum results", "En fazla sonuç"},
                 {"Number of results ranked and listed per search", "Bir aramada sıralanıp listelenecek sonuç sayısı"}));
    s.add(def(keys::kShowFrequent, Kind::Bool, true, {"Frequent items when empty", "Boş aramada sık kullanılanlar"},
              {"List the most frequently / recently used items when the search box is empty",
               "Pencere boşken en sık/son kullandıklarını listele"}));
    s.add(def(keys::kExcludeApps, Kind::GlobList, Value::List{"*uninstall*", "*kaldır*"}, {"Hidden apps", "Gizlenecek uygulamalar"},
              {"Apps whose names match these patterns are not listed ('*' and '?'; case and accent insensitive)",
               "Bu desenlere uyan uygulama adları listelenmez ('*' ve '?' kullanılabilir, büyük/küçük harf ve Türkçe karakter duyarsız)"}));
    {
        Object code;
        code.fields = {{"alias", Value("code")}, {"target", Value("Visual Studio Code")}};
        auto d = def(keys::kAliases, Kind::ObjectList, Value::Objects{code}, {"Aliases", "Takma adlar"},
                     {"Typing an alias exactly puts its target app first", "Takma ad tam olarak yazılınca hedef uygulama en üste gelir"});
        d.fields.push_back(field("alias", Kind::String, "", {"notepad", "not defteri"}, true));
        d.fields.push_back(field("target", Kind::String, "", {"Notepad", "Notepad"}, true));
        s.add(std::move(d));
    }
    {
        auto folder = [](const char* path, int64_t priority, int64_t depth) {
            Object o;
            o.fields = {{"path", Value(path)}, {"priority", Value(priority)}, {"depth", Value(depth)}, {"include", Value(Value::List{})}};
            return o;
        };
        auto d = def(keys::kSearchFolders, Kind::ObjectList,
                     Value::Objects{folder("%USERPROFILE%\\Desktop", 20, 3), folder("%USERPROFILE%\\Documents", 0, 5)},
                     {"Search folders", "Aranacak klasörler"},
                     {"Files and folders here (scripts included) appear in search, moved up by 'priority'. A git repository in "
                      "them is searched to its end, whatever 'depth' says. "
                      "Scripts (.bat .cmd .ps1 .py .pyw .sh .exe): Enter runs, Alt+E edits",
                      "Bu klasörlerdeki dosya ve klasörler (script'ler dahil) aramada çıkar ve 'priority' kadar öne alınır. İçlerindeki "
                      "bir git deposu 'depth' ne olursa olsun sonuna kadar aranır. "
                      "Script'lerde (.bat .cmd .ps1 .py .pyw .sh .exe) Enter çalıştırır, Alt+E düzenler"});
        d.fields.push_back(field("path", Kind::Path, "", {"'D:\\tools' (%ENVIRONMENT_VARIABLES% allowed)", "'D:\\tools' (%ORTAM_DEĞİŞKENİ% kullanılabilir)"}, true));
        SettingDef prio = field("priority", Kind::Int, 40, {"-100..100: boost (typical match scores are 50-300)", "-100..100: öne alma puanı (tipik eşleşme puanı 50-300)"});
        prio.min = -100;
        prio.max = 100;
        d.fields.push_back(std::move(prio));
        SettingDef depth = field("depth", Kind::Int, 6, {"1..20: how many folder levels down", "1..20: kaç klasör alta inilsin"});
        depth.min = 1;
        depth.max = 20;
        d.fields.push_back(std::move(depth));
        d.fields.push_back(field("include", Kind::GlobList, Value::List{},
                                 {"only these patterns, e.g. ['*.py', '*.bat']; empty: all files",
                                  "sadece bu desenler, örn. ['*.py', '*.bat']; boş: tüm dosyalar"}));
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kProjectFiles, Kind::Bool, true, {"Files of projects", "Proje dosyaları"},
                     {"Source code is found too: the files of every project under dev.project_roots, just behind those of search.folders. "
                      "Off: only search.folders are searched",
                      "Kaynak kodlar da bulunur: dev.project_roots altındaki bütün projelerin dosyaları, search.folders'takilerin hemen "
                      "ardından. Kapalı: yalnız search.folders aranır"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kHomeFolder, Kind::Bool, true, {"Whole user folder", "Kullanıcı klasörünün tamamı"},
                     {"Everything in your user folder is found (Downloads, OneDrive, folders of your own), except AppData; after the results "
                      "of search.folders and the projects. Off: only those are searched",
                      "Kullanıcı klasöründeki her şey bulunur (İndirilenler, OneDrive, kendi açtığın klasörler), AppData hariç; "
                      "search.folders'takilerin ve projelerin ardından. Kapalı: yalnız onlar aranır"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kExcludeDirs, Kind::GlobList,
                     Value::List{"node_modules", "__pycache__", "venv", "out", "build", "bin", "obj", "packages", "dist"},
                     {"Skipped folders", "Aranmayacak klasörler"},
                     {"Folder names (patterns) not entered while indexing, except those that last_dirs has too; names starting with '.' "
                      "are always skipped, except .github and .vscode in a project",
                      "Dosya indekslenirken taranmayacak klasör adları (desen), last_dirs'te de olanlar dışında; '.' ile başlayanlar "
                      "zaten atlanır (projelerdeki .github ve .vscode hariç)"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kLastDirs, Kind::GlobList, Value::List{"out", "build", "bin", "obj", "dist", "cmake-build-*"},
                     {"Folders listed last", "En sonda çıkan klasörler"},
                     {"Folder names (patterns) whose files come after all other results: build outputs. They are searched although "
                      "exclude_dirs has the same names; object files and CMakeFiles are left out. Build folders of CMake and Visual "
                      "Studio are recognised under any name. []: they are not searched at all",
                      "Dosyaları diğer bütün sonuçlardan sonra çıkan klasör adları (desen): build çıktıları. exclude_dirs'te de yazılı "
                      "oldukları hâlde aranırlar; obj dosyaları ve CMakeFiles alınmaz. CMake ve Visual Studio'nun build klasörleri adı "
                      "ne olursa olsun tanınır. []: hiç aranmazlar"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    s.add(def(keys::kIgnore, Kind::GlobList, Value::List{}, {"Left out of searches", "Aramalarda hariç tutulanlar"},
              {"Folders and files that the search by name and the search inside files do not show: a name (third_party), a type (*.map), a "
               "folder of one project (sensor/Drivers). The list behind the button Left out changes it, too; what is switched off there is "
               "remembered",
               "Ada göre aramada ve dosyaların içinde aramada gösterilmeyen klasör ve dosyalar: ad (third_party), tür (*.map), tek bir "
               "projenin klasörü (sensor/Drivers). Arama penceresindeki Hariç menüsü de bunu değiştirir; orada işareti kaldırılan hatırlanır"}));
    s.add(def(keys::kGitignore, Kind::Bool, true, {"Inside files: follow .gitignore", "Dosya içinde: .gitignore'a uy"},
              {"The search inside files looks neither into what the .gitignore files of a project name nor into build folders (last_dirs)",
               "Dosyaların içinde ararken projenin .gitignore dosyalarındakilere ve derleme klasörlerine (last_dirs) bakılmaz"}));
    {
        auto d = ranged(keys::kMaxFiles, 300000, 1000, 2000000, {"Maximum files", "En fazla dosya"},
                        {"Upper limit of the index (memory: ~100 bytes per file)", "İndeksin üst sınırı (bellek: ~100 bayt/dosya)"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kFolderPriority, Kind::ObjectList, Value::Objects{}, {"Folder priority", "Klasör önceliği"},
                     {"Results under these folders move up (a negative value pushes them down) and the folders are searched too "
                      "(depth 6). Prefer search.folders; the longest matching folder wins",
                      "Bu klasörlerin altındaki sonuçlar yukarı taşınır (eksi değer aşağı iter) ve bu klasörler de dosya aramasına "
                      "eklenir (derinlik 6). Yeni kurulumlarda search.folders kullanın; en uzun eşleşen klasör geçerlidir"});
        d.fields.push_back(field("path", Kind::Path, "", {"'D:\\src\\main-project'", "'D:\\src\\ana-proje'"}, true));
        SettingDef prio = field("priority", Kind::Int, 50, {"-100..100 (default 50)", "-100..100 (varsayılan 50)"});
        prio.min = -100;
        prio.max = 100;
        d.fields.push_back(std::move(prio));
        s.add(std::move(d));
    }
    s.add(def(keys::kLearning, Kind::Bool, true, {"Learn from choices", "Seçimlerden öğren"},
              {"Remembers what you pick for which search and ranks accordingly (data stays on this computer)",
               "Hangi aramada neyi seçtiğini hatırlayıp sıralamayı buna göre düzenler (veriler sadece bu bilgisayarda)"}));
    {
        s.add(def(keys::kKnownFolders, Kind::Bool, true, {"Known folders", "Bilinen klasörler"},
                  {"Your user folder, Downloads, Desktop, Documents, AppData Roaming / Local / LocalLow, Temp, Program Files, ProgramData, "
                   "Start Menu, Startup ... in the search, with their own icons (also found as %appdata%, %temp% ...)",
                   "Kullanıcı klasörün, İndirilenler, Masaüstü, Belgeler, AppData Roaming / Local / LocalLow, Temp, Program Files, "
                   "ProgramData, Başlat Menüsü, Başlangıç ... aramada kendi ikonlarıyla (%appdata%, %temp% ... diye de bulunur)"}));
    }
    {
        auto d = def(keys::kBookmarks, Kind::ObjectList, Value::Objects{}, {"Bookmarks", "Yer imleri"},
                     {"Folders, files and scripts under a name of your own, from anywhere, hidden folders included (the file search skips "
                      "names starting with '.'). They work like any other folder / file / script result: Enter opens or runs, Ctrl+K "
                      "lists the rest. Typing the 'keyword' exactly puts the bookmark first",
                      "Kendi verdiğin adla klasörler, dosyalar ve script'ler; her yerden, gizli klasörler dahil (dosya araması '.' ile "
                      "başlayan adlara girmez). Diğer klasör / dosya / script sonuçları gibi çalışır: Enter açar veya çalıştırır, Ctrl+K "
                      "gerisini listeler. 'keyword' tam olarak yazılınca yer imi en üste gelir"});
        d.fields.push_back(field("name", Kind::String, "", {"Shown in the search, e.g. 'Conan cache'; empty: the folder / file name",
                                                          "Aramada görünen ad, ör. 'Conan önbelleği'; boş: klasör / dosya adı"}));
        d.fields.push_back(field("path", Kind::Path, "",
                                 {"'%USERPROFILE%\\.conan' or '~\\.conan' (%ENVIRONMENT_VARIABLES% and ~ allowed)",
                                  "'%USERPROFILE%\\.conan' veya '~\\.conan' (%ORTAM_DEĞİŞKENİ% ve ~ kullanılabilir)"},
                                 true));
        d.fields.push_back(field("keyword", Kind::String, "", {"Typed exactly in the search, it puts this bookmark first, e.g. 'conan'",
                                                             "Aramaya tam olarak yazılınca bu yer imini en üste getirir, ör. 'conan'"}));
        s.add(std::move(d));
    }
    s.add(def(keys::kClipboardSuggestion, Kind::Bool, true, {"Suggest the copied path", "Kopyalanan yolu öner"},
              {"A path or file:line location copied in the last 2 minutes is the first result when Kamil opens (Enter opens "
               "it; locations open at the line)",
               "Son 2 dakikada kopyalanan bir yol ya da dosya:satır konumu, Kamil açılınca ilk sonuç olur (Enter açar; konumlar "
               "o satırda açılır)"}));
    {
        auto d = def(keys::kLearningHalfLife, Kind::Duration, Value(int64_t{14} * 86'400'000), {"Learning half-life", "Öğrenme yarı ömrü"},
                     {"Time after which a choice counts half as much", "Bir seçimin etkisinin yarıya inme süresi"});
        d.min = 86'400'000;
        d.max = int64_t{365} * 86'400'000;
        s.add(std::move(d));
    }

    s.set_section_title("scripts", "Scripts and files", "Script'ler ve dosyalar");
    s.add(choice(keys::kScriptAction, {"run", "edit"}, "run", {"Enter on a script", "Script'te Enter"},
                 {"run: runs it (Alt+E edits) · edit: edits it (Alt+R runs)", "run: çalıştırır (Alt+E düzenler) · edit: düzenler (Alt+R çalıştırır)"}));
    s.add(choice(keys::kScriptEditor, {"auto", "code", "notepad", "default"}, "auto", {"Editor", "Düzenleyici"},
                 {"auto: VS Code if installed, otherwise Notepad · default: the file type's 'Edit' command",
                  "auto: VS Code varsa o, yoksa Not Defteri · default: dosya türünün 'Düzenle' komutu"}));
    s.add(def(keys::kKeepConsole, Kind::Bool, true, {"Keep console open", "Konsol açık kalsın"},
              {"Keep the window of .bat/.cmd/.ps1/.py/.sh and of console programs open after they end (to read the output)",
               ".bat/.cmd/.ps1/.py/.sh ya da konsol programı bitince pencere kapanmasın (çıktıyı görmek için)"}));
    s.add(def(keys::kPython, Kind::Path, "", {"Python interpreter", "Python yorumlayıcısı"},
              {"Empty: py launcher (py.exe / pyw.exe), else python on PATH. Example: 'D:\\venvs\\tools\\Scripts\\python.exe'",
               "Boş: py launcher (py.exe / pyw.exe), yoksa PATH'teki python. Örnek: 'D:\\venvs\\tools\\Scripts\\python.exe'"}));

    s.set_section_title("dev", "Development", "Geliştirme");
    s.add(choice(keys::kDefaultVs, {"vs2026", "vs2022"}, "vs2026", {"Default Visual Studio", "Varsayılan Visual Studio"},
                 {"Version that receives build/debug commands and opens folders",
                  "Build/debug komutlarının gönderileceği ve klasörlerin açılacağı sürüm"}));
    s.add(def(keys::kDevenvPath, Kind::Path, "", {"devenv.exe path", "devenv.exe yolu"},
              {"Empty: found automatically (vswhere, then the standard install folders). Set it if Visual Studio is installed somewhere unusual",
               "Boş: otomatik bulunur (vswhere, sonra standart kurulum klasörleri). Visual Studio alışılmadık bir yerdeyse yolu verin"}));
    {
        auto d = def(keys::kProjectRoots, Kind::PathList, Value::List{"%USERPROFILE%\\source\\repos"}, {"Project roots", "Proje kökleri"},
                     {"Git repositories and CMake projects are searched below these folders. Example: ['D:\\src', 'D:\\work']",
                      "Git depoları ve CMake projeleri bu klasörlerin altında aranır. Örnek: ['D:\\src', 'D:\\work']"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = ranged(keys::kScanDepth, 4, 1, 8, {"Scan depth", "Tarama derinliği"},
                        {"How many folder levels below the project roots", "Proje köklerinin kaç klasör altına inilsin"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kScanExclude, Kind::GlobList, Value::List{"node_modules", "out", "build", "bin", "obj", "__pycache__", "venv", "packages"},
                     {"Skipped folders", "Taranmayacak klasörler"},
                     {"Folder names (patterns) not entered while looking for repositories", "Depo ararken taranmayacak klasör adları (desen)"});
        d.apply = Apply::Reindex;
        s.add(std::move(d));
    }
    s.add(choice(keys::kRepoAction, {"vs", "code", "explorer", "terminal"}, "vs", {"Enter on a repository", "Depoda Enter"},
                 {"Visual Studio (Open Folder), VS Code, Explorer or a terminal", "Visual Studio (Open Folder), VS Code, Gezgin veya terminal"}));
    s.add(choice(keys::kTerminal, {"wt", "cmd", "powershell", "git-bash"}, "wt", {"Terminal", "Terminal"},
                 {"Program used by 'Open in terminal' (cmd if Windows Terminal is missing)", "'Terminalde aç' eyleminin kullanacağı program (wt yoksa cmd)"}));
    s.add(def(keys::kGitStatus, Kind::Bool, true, {"Show git status", "Git durumunu göster"},
              {"Changes and ahead/behind of the selected repository (runs git.exe)", "Seçili deponun değişiklik sayısı ve ahead/behind bilgisi (git.exe çalıştırılır)"}));
    s.add(def(keys::kBuildBeforeDebug, Kind::Bool, true, {"Build before debug", "Debug öncesi derle"},
              {"Debug first runs Build All in VS; on success it starts the program and attaches the debugger",
               "Debug komutu önce VS'te Build All çalıştırır, başarılıysa programı başlatıp debugger'ı bağlar"}));
    s.add(def(keys::kDefaultArgs, Kind::String, "", {"Default program arguments", "Varsayılan program argümanları"},
              {"Used when a project has no arguments of its own. Placeholders {com} {preset} {target} {config} {project}. Example: --port {com} --baud 115200",
               "Projede argüman girilmemişse kullanılır. {com} {preset} {target} {config} {project} yer tutucuları. Örnek: --port {com} --baud 115200"}));
    s.add(def(keys::kVsConfigureCommand, Kind::String, "", {"VS configure command", "VS configure komutu"},
              {"Empty: found in the VS command table. If not found, copy the name from the 'Kamil: Test VS connection' report",
               "Boş: VS komut tablosundan otomatik bulunur. Bulunamazsa 'Kamil: VS bağlantısını test et' raporundaki adı yazın"}));
    s.add(def(keys::kVsReconfigureCommand, Kind::String, "", {"VS delete cache + reconfigure command", "VS önbelleği sil + yeniden yapılandır komutu"},
              {"Empty: found automatically (a command containing DeleteCache)", "Boş: otomatik bulunur (adında DeleteCache geçen komut)"}));
    {
        s.add(choice(keys::kRunIn, {"kamil", "console"}, "kamil", {"Where programs run", "Programlar nerede çalışsın"},
                     {"kamil: output in a tab of the Kamil Console (errors clickable, Run again, Stop) | console: their own console window "
                      "(use it for programs that read keyboard input)",
                      "kamil: çıktı Kamil Console'da bir sekmede (hatalar tıklanabilir, Tekrar çalıştır, Durdur) | console: kendi konsol "
                      "penceresinde (klavyeden girdi okuyan programlar için)"}));
        s.add(choice(keys::kConsoleOnBuild, {"on_error", "always", "never"}, "on_error", {"Show the console for builds", "Build'de konsolu göster"},
                     {"The Build output of Visual Studio is always collected in a console tab; on_error shows the window when a build "
                      "fails", "Visual Studio'nun Build çıktısı her zaman bir konsol sekmesinde toplanır; on_error pencereyi build "
                      "başarısız olunca gösterir"}));
    }
    {
        auto d = ranged(keys::kVsWaitSeconds, 90, 5, 600, {"VS wait limit", "VS bekleme sınırı"},
                        {"Seconds Kamil waits for Visual Studio to start, or to enable a command (e.g. while CMake is generating), before giving up. Waiting jobs can be cancelled from 'Kamil: VS jobs'",
                         "Visual Studio açılana ya da bir komutu etkinleştirene kadar (ör. CMake hazırlanırken) en çok kaç saniye beklensin. Bekleyen işler 'Kamil: VS işleri' ile iptal edilebilir"});
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kConan, Kind::Bool, true, {"Conan packages", "Conan paketleri"},
                     {"Packages in the Conan 1 cache appear in the search (also found by typing 'conan'). Enter opens the package "
                      "folder when it has several versions (or users / channels), otherwise the folder with export, package, "
                      "source ...",
                      "Conan 1 önbelleğindeki paketler aramada çıkar ('conan' yazınca da bulunur). Enter, paketin birden çok sürümü "
                      "(ya da user / channel'ı) varsa paket klasörünü, yoksa export, package, source ... klasörünü açar"});
        s.add(std::move(d));
    }
    s.add(def(keys::kConanHome, Kind::Path, "", {"Conan home", "Conan klasörü"},
              {"The .conan folder; empty: %CONAN_USER_HOME%\\.conan when that variable is set, else %USERPROFILE%\\.conan",
               ".conan klasörü; boş: CONAN_USER_HOME tanımlıysa %CONAN_USER_HOME%\\.conan, değilse %USERPROFILE%\\.conan"}));
    s.set_section_title("spell", "Spell check", "Yazım denetimi");
    s.add(def(keys::kSpellKeywords, Kind::StringList, Value::List{"spell"}, {"Keywords", "Anahtar kelimeler"},
              {"Typed exactly in the search, a keyword puts Spell check first (Enter opens the window with the copied text); "
               "followed by words, it suggests corrections right in the list ('spell recieved'). Example: ['spell', 'yaz']",
               "Aramaya tam yazılınca Yazım denetimi'ni en üste getirir (Enter pencereyi panodaki metinle açar); ardından kelime "
               "yazılınca düzeltmeleri doğrudan listede önerir ('spell recieved'). Örnek: ['spell', 'yaz']"}));
    s.add(def(keys::kSpellLanguages, Kind::StringList, Value::List{"en-US", "tr-TR"}, {"Languages", "Diller"},
              {"Languages offered in the spell check window (language tags: tr-TR, en-US, en-GB, de-DE ...), checked together: a word "
               "is wrong only when none of the active ones knows it; the first one gets the words added to the dictionary. The chips "
               "in the window switch them on and off. The dictionaries "
               "are Windows' own: Settings > Time & language > Language",
               "Yazım denetimi penceresinde sunulan diller (dil etiketleri: tr-TR, en-US, en-GB, de-DE ...), birlikte denetlenir: bir "
               "kelime ancak açık dillerin hiçbiri tanımıyorsa hatalıdır; sözlüğe eklenen kelimeler ilk dile yazılır. Penceredeki "
               "çipler dilleri açıp kapatır. Sözlükler "
               "Windows'un kendisinindir: Ayarlar > Saat ve dil > Dil"}));
    s.add(def(keys::kSpellPasteBack, Kind::Bool, true, {"Paste back", "Geri yapıştır"},
              {"Ctrl+Enter copies the corrected text and pastes it into the program Kamil was opened over (it replaces the "
               "selection there); false: only copies",
               "Ctrl+Enter düzeltilmiş metni kopyalar ve Kamil'in üzerinde açıldığı programa yapıştırır (oradaki seçimin yerine "
               "geçer); false: yalnızca kopyalar"}));
    s.add(choice(keys::kSpellGesture, {"both", "double", "hold", "off"}, "both", {"Copy gesture", "Kopyalama hareketi"},
                 {"Opens Spell check with the selected text from any program. double: Ctrl+C twice quickly (Ctrl may stay "
                  "down); hold: keep Ctrl+C down for half a second; both: either of them; off. Ctrl+C still copies as usual. "
                  "Not in terminals (see gesture_exclude)",
                 "Herhangi bir programda seçili metinle Yazım denetimi'ni açar. double: Ctrl+C'ye hızlıca iki kez (Ctrl basılı "
                  "kalabilir); hold: Ctrl+C'yi yarım saniye basılı tut; both: ikisi de; off: kapalı. Ctrl+C yine her zamanki "
                  "gibi kopyalar. Terminallerde çalışmaz (bkz. gesture_exclude)"}));
    s.add(def(keys::kSpellGestureExclude, Kind::GlobList,
              Value::List{"WindowsTerminal.exe", "mintty.exe", "ConEmu*.exe", "putty.exe", "kitty*.exe", "alacritty.exe",
                          "wezterm*.exe", "Tabby.exe", "MobaXterm*.exe", "ttermpro.exe"},
              {"Gesture: excluded programs", "Hareketin çalışmadığı programlar"},
              {"Exe names ('*' allowed) where the copy gesture does nothing: in terminals two Ctrl+C stop the running program. "
               "Console windows (cmd, PowerShell, bash) are always excluded; there copy, then use spell.hotkey",
               "Kopyalama hareketinin bir şey yapmadığı programlar, exe adları ('*' kullanılabilir): terminalde iki Ctrl+C "
               "çalışan programı durdurur. Konsol pencereleri (cmd, PowerShell, bash) her zaman hariçtir; orada kopyala, sonra "
               "spell.hotkey kullan"}));
    s.add(def(keys::kSpellHotkey, Kind::Hotkey, "", {"Hotkey", "Kısayol"},
              {"Global hotkey that opens Spell check with the copied text, also in terminals. Empty: none. Example: "
               "Ctrl+Alt+Space",
               "Yazım denetimi'ni panodaki metinle açan global kısayol; terminallerde de çalışır. Boş: yok. Örnek: "
               "Ctrl+Alt+Space"}));
    s.set_section_title("notes", "Notes", "Notlar");
    s.add(def(keys::kNoteKeywords, Kind::StringList, Value::List{"not", "yap", "note", "todo"}, {"Keywords", "Anahtar kelimeler"},
              {"Words that add a note from the search: 'note try the board tomorrow 14:30 !'. The day, the time, ! (priority) and #project are "
               "read from the sentence; Tab switches between a task and a plain note, Shift+Enter adds it and waits for the next one",
               "Aramadan not ekleyen kelimeler: 'not kartı yarın 14:30 dene !'. Gün, saat, ! (öncelikli) ve #proje cümleden anlaşılır; Tab "
               "yapılacak ile bilgi notu arasında geçer, Shift+Enter ekler ve sıradakini bekler"}));
    s.add(choice(keys::kNotesWidget, {"off", "desktop", "top"}, "desktop", {"Desktop widget", "Masaüstü widget'ı"},
                 {"The next tasks on the desktop, in a small window you can move and resize. desktop: behind the programs, there when the desktop "
                  "shows; top: always on top of them; off: none. It appears once there is a note",
                  "Sıradaki işler masaüstünde, taşınıp boyutlandırılabilen küçük bir pencerede. desktop: programların arkasında, masaüstü "
                  "görününce orada; top: hep üstte; off: yok. İlk nottan sonra görünür"}));
    s.add(def(keys::kNotesReminders, Kind::Bool, true, {"Reminders", "Hatırlatma"},
              {"A task with a time shows a card when it is due, with Done and 10 minutes later",
               "Saati olan iş, vakti gelince bir kartla hatırlatılır; kartta Bitti ve 10 dakika ertele vardır"}));
    s.add(def(keys::kNotesHotkey, Kind::Hotkey, "", {"Hotkey", "Kısayol"},
              {"Global hotkey that opens Kamil ready for a new note, from any program. Empty: none. Example: Ctrl+Alt+N",
               "Kamil'i herhangi bir programdan yeni not için açan global kısayol. Boş: yok. Örnek: Ctrl+Alt+N"}));
    s.add(def(keys::kNotesFile, Kind::Path, "", {"File", "Dosya"},
              {"The Markdown file with the notes. Empty: notes.md in Kamil's settings folder. It can be in a synchronized folder "
               "(e.g. '%OneDrive%\\notes.md') and edited by hand; Kamil keeps what it does not know",
               "Notların durduğu Markdown dosyası. Boş: Kamil'in ayar klasöründeki notes.md. Eşitlenen bir klasörde olabilir (ör. "
               "'%OneDrive%\\notlar.md') ve elle düzenlenebilir; Kamil tanımadığı satırlara dokunmaz"}));
    s.set_section_title("apps", "Applications", "Uygulamalar");
    s.add(def(keys::kBringRunning, Kind::GlobList, Value::List{}, {"Bring the running window", "Açık pencereyi getir"},
              {"Programs that are not started a second time: when one is already running, Enter brings its window to the front on "
               "the current virtual desktop (restored if minimized, on the same monitor). Exe names or app names, '*' allowed. "
               "Example: ['Code.exe', 'notepad++.exe', 'TeraTerm*', 'Outlook']",
               "İkinci kez başlatılmayacak programlar: zaten açıksa Enter penceresini bulunduğun sanal masaüstüne taşıyıp öne getirir "
               "(küçültülmüşse açar, monitörü değişmez). Exe adları ya da uygulama adları, '*' kullanılabilir. Örnek: ['Code.exe', "
               "'notepad++.exe', 'TeraTerm*', 'Outlook']"}));
    s.add(def(keys::kPathPrograms, Kind::Bool, true, {"Programs of PATH", "PATH'teki programlar"},
              {"Programs in the folders of PATH are found by their name (cmake.exe, ping.exe, services.msc ...). Of several with the same "
               "name the one that a terminal starts. They come just behind the applications of the Start menu",
               "PATH klasörlerindeki programlar adlarıyla bulunur (cmake.exe, ping.exe, services.msc ...). Aynı addan birden çok varsa "
               "terminalin çalıştırdığı çıkar. Başlat menüsündeki uygulamaların hemen ardından gelirler"}));
    s.set_section_title("remote", "Remote connections", "Uzak bağlantılar");
    s.add(def(keys::kRemoteLan, Kind::StringList, Value::List{}, {"LAN prefixes", "Yerel ağ önekleri"},
              {"Network prefixes of your LAN, e.g. ['192.168.1.', '10.0.5.']. Then 'tw 50' or 'rdp 50' means 192.168.1.50 (one "
               "result per prefix) and 'tw 2.50' means 192.168.2.50; a device's host can be just '50'",
               "Yerel ağınızın önekleri, ör. ['192.168.1.', '10.0.5.']. Böylece 'tw 50' ya da 'rdp 50' 192.168.1.50 demektir (her "
               "önek için bir sonuç), 'tw 2.50' 192.168.2.50; bir cihazın host'u yalnızca '50' olabilir"}));
    s.add(def(keys::kRemoteShowState, Kind::Bool, true, {"Show whether computers answer", "Bilgisayarların durumunu göster"},
              {"The rows of 'ip', 'tw' and 'rdp' say whether the computer answers. While they are listed Kamil opens and closes a "
               "connection to TeamViewer's port (5938), Remote Desktop's (3389) and file sharing's (445) on those computers only, never "
               "outside private networks; off: nothing is sent before you press Enter",
               "'ip', 'tw' ve 'rdp' satırları bilgisayarın yanıt verip vermediğini gösterir. Liste açıkken Kamil yalnızca o bilgisayarların "
               "TeamViewer (5938), Uzak Masaüstü (3389) ve dosya paylaşımı (445) portlarına bağlanıp kapatır, yerel ağ dışına asla çıkmaz; "
               "kapalı: Enter'a basmadan hiçbir şey gönderilmez"}));
    s.add(def(keys::kRemoteTeamViewerBase64, Kind::Bool, false, {"TeamViewer password as Base64", "TeamViewer şifresi Base64 ile"},
              {"How TeamViewer gets the password saved in Kamil. off: --Password, on: --PasswordB64. Try the other one if TeamViewer still "
               "asks although the saved password is the other computer's personal password",
               "Kamil'de kayıtlı şifre TeamViewer'a nasıl verilir. kapalı: --Password, açık: --PasswordB64. Kayıtlı şifre karşı bilgisayarın "
               "kişisel şifresi olduğu hâlde TeamViewer yine soruyorsa diğerini deneyin"}));
    {
        auto d = def(keys::kRemoteDevices, Kind::ObjectList, Value::Objects{}, {"Remote devices", "Uzak cihazlar"},
                     {"Computers you open with TeamViewer, Windows Remote Desktop or as shared folders, offline in the LAN by IP "
                      "address or computer name (no TeamViewer IDs). 'ip' lists them, 'ip office' filters, 'ip 50' opens any "
                      "address, and a whole IP address or the name finds them in the normal search too; 'tw' and 'rdp' list "
                      "the TeamViewer / Remote Desktop ones, 'tw office' opens it that way. Enter uses the way used last for that host; Ctrl+K: all three ways, file "
                      "transfer, full screen, copy the address, the "
                      "TeamViewer password. Passwords are never written here: TeamViewer's are kept in the Windows Credential "
                      "Manager ('Save password' asks in a Windows dialog), Remote Desktop remembers its own ('Remember me'). "
                      "TeamViewer by IP needs 'Incoming LAN connections: accept' on the other computer, and the saved password must be "
                      "its personal password (the random one changes)",
                      "TeamViewer, Windows Uzak Masaüstü ya da paylaşılan klasör olarak açtığınız bilgisayarlar; yerel ağda internetsiz, "
                      "IP adresi ya da bilgisayar adıyla (TeamViewer ID'si yok). 'ip' listeler, 'ip ofis' süzer, 'ip 50' herhangi bir "
                      "adresi açar; tam bir IP adresi ya da ad normal aramada da bulur; 'tw' ve 'rdp' TeamViewer / Uzak Masaüstü "
                      "olanları listeler, 'tw ofis' o yolla açar. Enter o host için en son kullanılan yolu kullanır; Ctrl+K: üç yol, dosya aktarımı, tam "
                      "ekran, adresi kopyala, TeamViewer şifresi. "
                      "Şifre buraya asla yazılmaz: TeamViewer'ınki Windows Kimlik Bilgisi Yöneticisi'nde saklanır ('Şifreyi kaydet' "
                      "bir Windows penceresinde sorar), Uzak Masaüstü kendininkini hatırlar ('Beni hatırla'). IP ile TeamViewer "
                      "için karşı bilgisayarda 'Gelen LAN bağlantıları: kabul et' açık olmalı, kaydedilen şifre de onun kişisel şifresi "
                      "olmalı (rastgele olan değişir)"});
        d.fields.push_back(field("name", Kind::String, "", {"Shown in the search, e.g. 'Office'; empty: the host",
                                                          "Aramada görünen ad, ör. 'Ofis'; boş: host"}));
        d.fields.push_back(field("host", Kind::String, "",
                                 {"IP address ('192.168.1.50', or '50' with remote.lan) or computer name ('buildpc')",
                                  "IP adresi ('192.168.1.50', ya da remote.lan ile '50') ya da bilgisayar adı ('buildpc')"},
                                 true));
        {
            SettingDef with = field("with", Kind::Enum, "teamviewer",
                                    {"What Enter uses first: teamviewer | rdp (Windows Remote Desktop) | folder (the shared folders, "
                                     "\\\\host in Explorer). After that Enter uses the way you used last for this host; Ctrl+K lists all three",
                                     "Enter ilk seferde neyle açar: teamviewer | rdp (Windows Uzak Masaüstü) | folder (paylaşılan klasörler, "
                                     "Gezgin'de \\\\host). Sonra Enter bu host için en son kullandığınız yolu kullanır; Ctrl+K üçünü de listeler"});
            with.choices = {"teamviewer", "rdp", "folder"};
            d.fields.push_back(std::move(with));
        }
        d.fields.push_back(field("keyword", Kind::String, "", {"Typed exactly, it puts the device first, e.g. 'of'",
                                                             "Tam olarak yazılınca cihazı en üste getirir, ör. 'of'"}));
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kCommands, Kind::ObjectList, Value::Objects{}, {"Custom commands", "Özel komutlar"},
                     {"Your own commands, used inside the Kamil window: found by name or by their 'keyword' in the search, and run with "
                      "their 'hotkey' while Kamil is open (Kamil never runs them while it is hidden). Either 'run' a command line or do an "
                      "'action' on the selected CMake project (from the search: the project used last). Placeholders in run/dir: {input} "
                      "(asked when run), {clip}, {date}, {time}, {project}, {project_dir}, {preset}, {target}, {config}, {exe}, {exe_dir}, "
                      "{com}, {args}",
                      "Kamil penceresinde kullanılan kendi komutlarınız: aramada adıyla ya da 'keyword' ile bulunur, Kamil açıkken "
                      "'hotkey' ile çalışır (Kamil gizliyken asla çalıştırılmaz). Ya 'run' ile bir komut satırı çalıştırır ya da seçili "
                      "CMake projesinde bir 'action' yapar (aramadan çalıştırılınca: son kullanılan proje). run/dir içinde yer tutucular: "
                      "{input} (çalışırken sorulur), {clip}, {date}, {time}, {project}, {project_dir}, {preset}, {target}, {config}, {exe}, "
                      "{exe_dir}, {com}, {args}"});
        d.fields.push_back(field("name", Kind::String, "", {"Shown in the search, e.g. 'Flash device'", "Aramada görünen ad, ör. 'Cihazı flashla'"}, true));
        d.fields.push_back(field("run", Kind::String, "",
                                 {"Command line, run through cmd (pipes and && work), e.g. 'py D:\\tools\\flash.py --port {com}'",
                                  "cmd ile çalışan komut satırı (| ve && çalışır), ör. 'py D:\\tools\\flash.py --port {com}'"}));
        {
            SettingDef a = field("action", Kind::Enum, "none",
                                 {"Instead of 'run': configure | build | rebuild | reconfigure | debug | run (on the project used last), "
                                  "jobs (VS job list), cancel-jobs",
                                  "'run' yerine: configure | build | rebuild | reconfigure | debug | run (son kullanılan projede), "
                                  "jobs (VS iş listesi), cancel-jobs"});
            a.choices = {"none", "configure", "build", "rebuild", "reconfigure", "debug", "run", "jobs", "cancel-jobs"};
            d.fields.push_back(std::move(a));
        }
        d.fields.push_back(field("keyword", Kind::String, "", {"Typed exactly in the search, it puts this command first, e.g. 'fl'",
                                                             "Aramaya tam olarak yazılınca bu komutu en üste getirir, ör. 'fl'"}));
        d.fields.push_back(field("hotkey", Kind::Hotkey, "",
                                 {"Shortcut inside the Kamil window (works only while Kamil is open), e.g. Ctrl+Shift+F; empty: none",
                                  "Kamil penceresi içindeki kısayol (yalnızca Kamil açıkken çalışır), ör. Ctrl+Shift+F; boş: yok"}));
        d.fields.push_back(field("dir", Kind::Path, "", {"Working folder; empty: the project folder, else your user folder",
                                                         "Çalışma klasörü; boş: proje klasörü, yoksa kullanıcı klasörü"}));
        {
            SettingDef c = field("console", Kind::Enum, "keep",
                                 {"keep: console stays open | close: closes when done | hidden: no window, result as notification",
                                  "keep: konsol açık kalır | close: bitince kapanır | hidden: pencere yok, sonuç bildirimle"});
            c.choices = {"keep", "close", "hidden"};
            d.fields.push_back(std::move(c));
        }
        d.fields.push_back(field("admin", Kind::Bool, false, {"Run as administrator", "Yönetici olarak çalıştır"}));
        d.fields.push_back(field("confirm", Kind::Bool, false, {"Ask before running", "Çalıştırmadan önce sor"}));
        s.add(std::move(d));
    }
    {
        auto d = def(keys::kWorkspaces, Kind::ObjectList, Value::Objects{}, {"Workspaces", "Çalışma alanları"},
                     {"One name opens projects, folders, files and apps together. A git repository with a 'branch' is checked "
                      "first: when it is on another branch Kamil asks (switch it, or open anyway). Ctrl+K lists the entries with "
                      "their branches",
                      "Tek bir ad projeleri, klasörleri, dosyaları ve uygulamaları birlikte açar. 'branch' verilen git deposu önce "
                      "denetlenir: başka bir daldaysa Kamil sorar (dalı değiştir ya da yine de aç). Ctrl+K girdileri dallarıyla "
                      "listeler"});
        d.fields.push_back(field("name", Kind::String, "", {"Shown in the search, e.g. 'Sensor work'", "Aramada görünen ad, ör. 'Sensör işi'"}, true));
        d.fields.push_back(field("keyword", Kind::String, "", {"Typed exactly, it puts the workspace first, e.g. 'sen'",
                                                             "Tam olarak yazılınca çalışma alanını en üste getirir, ör. 'sen'"}));
        SettingDef open = field("open", Kind::ObjectList, Value::Objects{},
                                {"What to open: '- { path: ..., with: ..., branch: ... }' or '- { item: Tera Term }'",
                                 "Açılacaklar: '- { path: ..., with: ..., branch: ... }' ya da '- { item: Tera Term }'"},
                                true);
        open.fields.push_back(field("path", Kind::Path, "", {"Project, folder or file, e.g. 'D:\\src\\sensor' (%VARS% and ~ allowed)",
                                                           "Proje, klasör ya da dosya, ör. 'D:\\src\\sensor' (%DEĞİŞKEN% ve ~ olur)"}));
        open.fields.push_back(field("item", Kind::String, "", {"Instead of 'path': a search result by its exact name (app, command, bookmark)",
                                                             "'path' yerine: tam adıyla bir arama sonucu (uygulama, komut, yer imi)"}));
        {
            SettingDef with = field("with", Kind::Enum, "default",
                                    {"default (as Enter does) | vs | code | explorer | terminal",
                                     "default (Enter ne yapıyorsa) | vs | code | explorer | terminal"});
            with.choices = {"default", "vs", "code", "explorer", "terminal"};
            open.fields.push_back(std::move(with));
        }
        open.fields.push_back(field("branch", Kind::String, "", {"Git branch the repository should be on, e.g. develop",
                                                               "Deponun olması gereken git dalı, ör. develop"}));
        d.fields.push_back(std::move(open));
        s.add(std::move(d));
    }
    return s;
}

}  // namespace

std::string choice_title(const SettingDef& def, const std::string& value) {
    for (const auto& c : kChoiceTitles)
        if (def.key == c.key && value == c.value) return language() == Lang::Tr ? c.title.tr : c.title.en;
    return value;
}

const Schema& builtin_schema() {
    static const Schema schema = build();
    return schema;
}

}  // namespace kamil
