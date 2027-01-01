#include "core/help.h"

#include <vector>

namespace kamil {

namespace {

const HelpTopic kTopics[] = {
    {"start", "Getting started", "Başlarken",
     R"(Press `Alt+Space` (`general.hotkey`) and type: apps, projects, files, folders and commands appear as you type.
- `Enter` opens, `Shift+Enter` runs as administrator, `Ctrl+Enter` shows the file in Explorer.
- `Ctrl+K` (or `→` at the end of the text): everything you can do with the selected result.
- `Tab` completes the name, `Alt+1` … `Alt+9` open a visible result, `Esc` closes.
- Kamil learns: what you pick for a text comes first next time.)",
     R"(`Alt+Space` (`general.hotkey`) ile aç ve yaz: uygulamalar, projeler, dosyalar, klasörler ve komutlar yazdıkça gelir.
- `Enter` açar, `Shift+Enter` yönetici olarak çalıştırır, `Ctrl+Enter` dosyayı Gezgin'de gösterir.
- `Ctrl+K` (ya da metnin sonunda `→`): seçili sonuçla yapılabilecek her şey.
- `Tab` adı tamamlar, `Alt+1` … `Alt+9` görünen sonucu açar, `Esc` kapatır.
- Kamil öğrenir: bir yazışta seçtiğin sonuç sonraki sefer en üste gelir.)",
     R"(general:
  hotkey: Alt+Space        # Win+Space, Ctrl+Space, F12 ...
  language: auto           # auto | en | tr
appearance:
  theme: auto              # auto | dark | light
  max_rows: 8
)"},
    {"settings", "Settings", "Ayarlar",
     R"(`Ctrl+,` (or **⚙** → Settings) opens the settings page: every setting with a switch or a choice, `Ctrl+Z` undoes, the search at the top finds one.
- It writes to `settings.yaml`, which you can also edit yourself (**⚙** → Edit settings.yaml, `Ctrl+O` on a setting); it applies the moment you save.
- A wrong value is reported in a balloon with its line number; the rest keeps working.
- Write Windows paths in **single quotes**: `'D:\src'`.
- **Kamil: Settings examples** opens `settings.example.yaml`: every setting with its explanation, always up to date (your own `settings.yaml` is never rewritten, so new settings are not added to it).
- Copy only what you change into `settings.yaml`; everything else keeps its default.)",
     R"(`Ctrl+,` (ya da **⚙** → Ayarlar) ayarlar sayfasını açar: her ayar bir anahtar ya da seçimle, `Ctrl+Z` geri alır, üstteki arama ayarı bulur.
- Sayfa `settings.yaml`'a yazar; dosyayı kendin de düzenleyebilirsin (**⚙** → settings.yaml'ı düzenle, bir ayarda `Ctrl+O`), kaydettiğin anda uygulanır.
- Hatalı değer, satır numarasıyla balonda bildirilir; gerisi çalışmaya devam eder.
- Windows yollarını **tek tırnakla** yaz: `'D:\src'`.
- **Kamil: Ayar örnekleri** `settings.example.yaml`'ı açar: her ayar açıklamasıyla, her zaman güncel (kendi `settings.yaml`'ın yeniden yazılmaz, yeni ayarlar ona eklenmez).
- `settings.yaml`'a yalnızca değiştirdiğini kopyala; gerisi varsayılanında kalır.)",
     nullptr},
    {"files", "Files, folders and bookmarks", "Dosyalar, klasörler ve yer imleri",
     R"(Found without any setting: programs of PATH, the files of your projects and your whole user folder (not AppData). `search.folders` adds others and moves them up. Scripts run with `Enter` (`Alt+E` edits).
- Nothing found: **Search all disks** looks everywhere at once. With `Ctrl+P` on **Files** it starts by itself, or is the last row.
- To add a folder for good: `Ctrl+K` on it → **Search its files too**.
- Words may also be folder names: `sensor main` finds `sensor\src\main.cpp`. Build outputs (`search.last_dirs`: out, build …) come last.
- **Bookmarks** give any folder or file a name, hidden folders too (`~\.conan`); the `keyword` puts it first.
- **Aliases**: typing the alias exactly puts that app first.
- **USB drives**: plug one in and open Kamil: it is the first row, `Enter` opens it. When you are done, `usb` + `Enter` removes it safely (with several it asks which); a card says when you can unplug it.)",
     R"(Ayar yapmadan bulunur: PATH'teki programlar, projelerinin dosyaları ve kullanıcı klasörünün tamamı (AppData hariç). `search.folders` başka klasörler ekler ve öne alır. Script'ler `Enter` ile çalışır (`Alt+E` düzenler).
- Bulunamadıysa **Bütün disklerde ara** her yere bakar. `Ctrl+P` ile **Dosyalar** seçiliyken kendiliğinden başlar ya da son satırdır.
- Bir klasörü kalıcı eklemek için üstünde `Ctrl+K` → **İçindeki dosyaları da ara**.
- Kelimeler klasör adı da olabilir: `sensor main`, `sensor\src\main.cpp`'yi bulur. Build çıktıları (`search.last_dirs`: out, build …) en sonda gelir.
- **Yer imleri** herhangi bir klasöre ya da dosyaya ad verir, gizli klasörlere de (`~\.conan`); `keyword` onu en üste getirir.
- **Takma adlar**: takma ad tam yazılınca o uygulama en üste gelir.
- **USB sürücüler**: takıp Kamil'i aç: ilk satırda durur, `Enter` açar. İşin bitince `usb` + `Enter` güvenle çıkarır (birden fazlaysa sorar); çekebileceğini bir kart söyler.)",
     R"(search:
  folders:
    - path: 'D:\tools\scripts'
      priority: 60
    - path: 'D:\src'
      depth: 4
      include: ['*.py', '*.bat', '*.ps1']
  bookmarks:
    - name: Conan cache
      path: '~\.conan'
      keyword: conan
  aliases:
    - alias: code
      target: Visual Studio Code
)"},
    {"inside", "Search inside files", "Dosyaların içinde arama",
     R"(`Ctrl+F` looks for a text in the files of a project: select the project, a folder or a file of it first. With nothing selected, or typed as `bul uart_init`, it looks into all projects.
- The lines come while you type, code before documents. `Enter` opens the file at that line. When Kamil opens again, its first row takes you back to the other lines.
- `Tab` goes from this project to all of them and back; a click on the name at the left picks another one. × or `Esc` goes back to the search by name.
- Several words: lines that have all of them. In quotation marks: exactly as it is written.
- **Leave out** at the bottom (`Alt+X`): the folder, the file or the type of the selected line goes from the results with one click. The button at the top right has the whole list. What is ticked there is left out everywhere, by name too, until you take the tick away; then it stays in the list for the next time.
- Nothing is lost unseen: the last row says how many lines there are in what is left out, `Enter` shows them.
- Build folders and what `.gitignore` names are not looked into; the same list has a tick for that, for whole words and for upper and lower case.)",
     R"(`Ctrl+F` bir metni projenin dosyalarında arar: önce projeyi, bir klasörünü ya da dosyasını seç. Seçili bir şey yokken ya da `bul uart_init` yazınca bütün projelerde arar.
- Satırlar yazdıkça gelir, kod belgelerden öncedir. `Enter` dosyayı o satırda açar. Kamil'i yeniden açtığında ilk satır seni öteki sonuçlara geri götürür.
- `Tab` bu projeyle bütün projeler arasında gidip gelir; soldaki ada tıklayınca başka proje seçilir. × ya da `Esc` ada göre aramaya döner.
- Birden çok sözcük: hepsinin geçtiği satırlar. Tırnak içinde: aynen yazıldığı gibi.
- Alttaki **Hariç tut** (`Alt+X`): seçili satırın klasörü, dosyası ya da türü tek tıkla sonuçlardan çıkar. Listenin tamamı sağ üstteki düğmede: orada işaretli olan her yerde, ada göre aramada da hariç kalır; işaretini kaldırırsan sonraki sefer için listede durur.
- Hiçbir şey gizlice kaybolmaz: son satır, hariç tutulan yerlerde kaç satır olduğunu söyler, `Enter` gösterir.
- Derleme klasörlerine ve `.gitignore`'dakilere bakılmaz; aynı listede bunun, tam sözcüğün ve büyük/küçük harfin de işareti var.)",
     R"(search:
  ignore: ['third_party', '*.map', 'SensorBoard/Drivers']
  gitignore: true
)"},
    {"dialog", "In windows for opening and saving", "Aç / Kaydet penceresinde",
     R"(While a program asks for a file (*Open*, *Save As*, *Select Folder*), open Kamil as always: it knows that window, its name stands before the search.
- First come the folders that are open in Explorer, then those you use most and your projects. `Enter` or a click, and the window goes there; the file name you typed stays.
- A file in an *Open* window is opened at once; in a *Save* window it leads to its folder. *Select Folder* takes the folder and closes; `Ctrl+K` has *Only go there*.
- × beside the name (or `Backspace`): Kamil as it always is.
- Not for programs with windows of their own. Into the window of a program that runs as administrator nobody else may type: Kamil copies the path then.)",
     R"(Bir program dosya sorarken (*Aç*, *Farklı Kaydet*, *Klasör Seç*) Kamil'i her zamanki gibi aç: o pencereyi tanır, adı aramanın başında durur.
- Önce Gezgin'de açık klasörler, sonra en çok kullandıkların ve projelerin gelir. `Enter` ya da bir tık: pencere oraya gider, yazdığın dosya adı kalır.
- *Aç* penceresinde seçilen dosya hemen açılır; *Kaydet* penceresinde o dosyanın klasörüne gidilir. *Klasör Seç* seçtiğin klasörle kapanır; yalnız gitmek için `Ctrl+K` → *Yalnız oraya git*.
- Adın yanındaki × (ya da `Backspace`): her zamanki Kamil.
- Kendi penceresini kullanan programlarda olmaz. Yönetici olarak çalışan programın penceresine başka program yazamaz: Kamil o zaman yolu kopyalar.)",
     nullptr},
    {"browse", "Browse into a folder", "Klasörde gezinme",
     R"(With a folder selected, press `\`: its contents are listed (hidden ones too). Typing filters, `\` on a sub folder goes deeper, `Backspace` goes back up.
- You can also type or paste a path: `C:\`, `~\.conan\`, `%APPDATA%\`.)",
     R"(Bir klasör seçiliyken `\`'a bas: içindekiler listelenir (gizliler de). Yazdıkça süzülür, alt klasörde `\` bir alta iner, `Backspace` bir üste çıkar.
- Yolu doğrudan yazabilir ya da yapıştırabilirsin: `C:\`, `~\.conan\`, `%APPDATA%\`.)",
     nullptr},
    {"lines", "Open a file at a line", "Dosyayı satırında aç",
     R"(Type or paste `main.cpp:120`, `a.cpp(12,5)` or a whole compiler error / Python traceback line: `Enter` opens the file at that line (in the Visual Studio that has the project open, otherwise VS Code).
- A path or location you **copied** in the last 2 minutes is the first result when Kamil opens.
- In **Kamil Console**, double-click an error line (or `Enter`, `F8`) to jump to it.)",
     R"(`main.cpp:120`, `a.cpp(12,5)` ya da bir derleyici hatası / Python traceback satırını yaz veya yapıştır: `Enter` dosyayı o satırda açar (proje VS'te açıksa VS'te, değilse VS Code'da).
- Son 2 dakikada **kopyaladığın** bir yol ya da konum, Kamil açılınca ilk sonuçtur.
- **Kamil Console**'da hata satırına çift tıkla (ya da `Enter`, `F8`): o satıra gider.)",
     R"(search:
  clipboard_suggestion: true
)"},
    {"convert", "Conversions, calculations, error codes", "Dönüşümler, hesap, hata kodları",
     R"(Typed into the search, the answer is a card at the top; `Enter` copies it, `Ctrl+K` its other forms.
- Units: `120 kt`, `10 km mi`, `FL350`, `1013 hPa`, `20 C`, `41°15'30"N`; time: `1733600000`, `2024-12-07 12:00`; colors: `#FF8800`, `rgb(255, 136, 0)`.
- Calculations: `12*8+3`, `(1024-16)/4`, `2**10`, `1200 + 20%`; `=` in front says that `= 10-5` is one.
- Bits and bases: `0x1F`, `31 hex`, `0x1F << 3`, `0xFF & ~0x0F`; `^` is xor there and a power elsewhere.
- Error codes: `err 5`, `err 0x80070005`, or paste `0xC0000135` or `-1073741515`: Windows' text, the name and, for crashes, what it usually means.)",
     R"(Aramaya yazılınca cevap en üstte bir kart olur; `Enter` kopyalar, `Ctrl+K` diğer karşılıklarını.
- Birimler: `120 kt`, `10 km mi`, `FL350`, `1013 hPa`, `20 C`, `41°15'30"N`; zaman: `1733600000`, `2024-12-07 12:00`; renk: `#FF8800`, `rgb(255, 136, 0)`.
- Hesap: `12*8+3`, `(1024-16)/4`, `2**10`, `1200 + 20%`; baştaki `=`, `= 10-5`'in hesap olduğunu söyler.
- Bitler ve tabanlar: `0x1F`, `31 hex`, `0x1F << 3`, `0xFF & ~0x0F`; `^` orada xor, başka yerde üstür.
- Hata kodları: `err 5`, `hata 0x80070005` ya da yapıştırılan `0xC0000135`, `-1073741515`: Windows'un açıklaması, adı ve çökmelerde genelde ne demek olduğu.)", nullptr},
    {"projects", "CMake projects and Visual Studio", "CMake projeleri ve Visual Studio",
     R"(Git repositories and CMake projects under `dev.project_roots` are results; `Ctrl+K` on one: Configure, Build, Debug, Run, presets, targets, COM port.
- Quick keys on a project: `Alt+B` build, `Alt+D` debug, `Alt+R` run, `Alt+C` configure.
- Their output is in the Kamil Console: `F8` next error, `Ctrl+F` find, `F5` run again.
- **Kamil: VS jobs** lists and cancels running Visual Studio jobs.)",
     R"(`dev.project_roots` altındaki git depoları ve CMake projeleri sonuç olarak çıkar; birinde `Ctrl+K`: Configure, Build, Debug, Run, preset'ler, hedefler, COM port.
- Projede hızlı tuşlar: `Alt+B` build, `Alt+D` debug, `Alt+R` çalıştır, `Alt+C` configure.
- Çıktıları Kamil Console'dadır: `F8` sonraki hata, `Ctrl+F` ara, `F5` tekrar çalıştır.
- **Kamil: VS işleri** çalışan Visual Studio işlerini listeler ve iptal eder.)",
     R"(dev:
  project_roots: ['D:\src', 'D:\work']
  default_vs: vs2026         # vs2026 | vs2022
  repo_action: vs            # Enter on a project: vs | code | explorer | terminal
  default_args: '--port {com} --baud 115200'
)"},
    {"git", "Git", "Git",
     R"(`Ctrl+K` on a repository, then type `git`: status, switch branch, fetch, pull (`--ff-only`), push, log.
- Status and log open in Kamil Console; the others report with a notification.
- The branch and changes of the selected project are shown in the footer.)",
     R"(Bir depoda `Ctrl+K`, sonra `git` yaz: durum, dal değiştir, fetch, pull (`--ff-only`), push, geçmiş.
- Durum ve geçmiş Kamil Console'da açılır; diğerleri sonucu bildirimle söyler.
- Seçili projenin dalı ve değişiklikleri alt çubukta görünür.)",
     nullptr},
    {"workspaces", "Workspaces", "Çalışma alanları",
     R"(One name opens several projects, folders, files and apps. An entry with a `branch` is checked first: if the repository is on another branch, Kamil offers to switch it.
- `Ctrl+K` on a workspace lists its entries with their current branches.)",
     R"(Tek bir ad birden çok proje, klasör, dosya ve uygulamayı açar. `branch` verilen girdi önce denetlenir: depo başka daldaysa Kamil dalı değiştirmeyi önerir.
- Çalışma alanında `Ctrl+K` girdileri şu anki dallarıyla listeler.)",
     R"(workspaces:
  - name: Sensor work
    keyword: sen
    open:
      - { path: 'D:\src\sensor', with: vs, branch: develop }
      - { path: 'D:\src\sensor-lib', with: code }
      - { item: Tera Term }
)"},
    {"conan", "Conan packages", "Conan paketleri",
     R"(Packages in the Conan 1 cache are results: type a package name, `conan` (all packages first) or `conan fmt` (only packages).
- `Enter` opens the package folder when it has several versions, otherwise the folder with export, package, source.)",
     R"(Conan 1 önbelleğindeki paketler sonuç olarak çıkar: paket adını, `conan` (önce tüm paketler) ya da `conan fmt` (yalnızca paketler) yaz.
- `Enter`, paketin birden çok sürümü varsa paket klasörünü, yoksa export, package, source klasörünü açar.)",
     R"(dev:
  conan: true
  conan_home: ''             # empty: %CONAN_USER_HOME%\.conan, else %USERPROFILE%\.conan
)"},
    {"computer", "This computer: IP address, PATH, closing programs, devices", "Bu bilgisayar: IP, PATH, program kapatma, aygıtlar",
     R"(- `ip`: the network adapters and their addresses. `Enter`, then pick one used before or type a new one: `10` is enough in a network you are in, `10.0.0.5/16 10.0.0.1` says all. Windows asks for permission; the card can undo it. `ip` `Enter` `Enter` goes back and forth between automatic (DHCP) and the last address set by hand.
- `ip scan` (or **Find boards on the network** in the `ip` list): who is in this computer's network, with address, maker and MAC. While it is open it looks again every few seconds: a board you plug in now turns up on top as **new**. `Enter` copies its address, `Alt+A` gives it a name; typing the name is enough from then on, even when its address has changed. Nobody is asked while the list is closed.
- `path`: the environment variables and the folders of PATH. On any folder `Ctrl+K` → **Add to PATH**.
- `kill`: what runs. `Enter` closes a program as its X does, `Shift+Enter` ends it at once. `kill 8080` finds the one that listens on a port, `kill explorer` restarts the taskbar.
- A file that cannot be deleted or written: `Ctrl+K` on it → **Who is using it?** A build that fails because its program runs (`LNK1168`) offers to close it and build again.
- `pc`: name, Windows, memory, disks, serial number. `com`: the COM ports, `Enter` copies one. `devices`: what is plugged in, a board without its driver on top.
- Pages of Windows' settings are found by their name: network connections, hosts file, firewall, disk management …)",
     R"(- `ip`: ağ bağdaştırıcıları ve adresleri. `Enter`, sonra önce kullandığın bir adresi seç ya da yenisini yaz: bulunduğun ağda `10` yeter, `10.0.0.5/16 10.0.0.1` hepsini söyler. Windows izin sorar; karttan geri alınır. `ip` `Enter` `Enter` otomatik (DHCP) ile son sabit adres arasında gidip gelir.
- `ip tara` (ya da `ip` listesindeki **Ağdaki kartları bul**): bu bilgisayarın ağında kimler var; IP'si, üreticisi ve MAC adresiyle. Açık kaldıkça birkaç saniyede bir yeniden bakar: şimdi taktığın kart en üstte **yeni** diye belirir. `Enter` IP'sini kopyalar, `Alt+A` karta ad verir; sonra adını yazman yeter, IP'si değişse bile. Liste kapalıyken ağa bir şey sorulmaz.
- `path`: ortam değişkenleri ve PATH'teki klasörler. Herhangi bir klasörde `Ctrl+K` → **PATH'e ekle**.
- `kill`: çalışan programlar. `Enter` X'ine basmış gibi kapatır, `Shift+Enter` zorla. `kill 8080` o portu dinleyeni bulur, `kill explorer` görev çubuğunu yeniden başlatır.
- Silinemeyen ya da yazılamayan dosya: üstünde `Ctrl+K` → **Kim kullanıyor?** Programı açık olduğu için düşen build (`LNK1168`) kapatıp yeniden derlemeyi önerir.
- `pc`: ad, Windows, bellek, diskler, seri no. `com`: COM portları, `Enter` kopyalar. `aygıt`: takılı olanlar, sürücüsü eksik kart en üstte.
- Windows ayar sayfaları adıyla bulunur: ağ bağlantıları, hosts dosyası, güvenlik duvarı, disk yönetimi …)",
     nullptr},
    {"remote", "Remote connections: TeamViewer, Remote Desktop, shared folders", "Uzak bağlantılar: TeamViewer, Uzak Masaüstü, paylaşılan klasörler",
     R"(Computers in your LAN by IP address or name, offline. `ip` lists them, `ip office` filters, a whole IP address or the name alone finds them too.
- `Enter` opens the way you used last for that address: TeamViewer, Remote Desktop or the shared folders (`\\192.168.1.50` in Explorer). `Ctrl+K` lists all three, plus full screen, file transfer, copy the address and the TeamViewer password.
- With `remote.lan`, the last octet is enough: `ip 50` is 192.168.1.50, `ip 2.50` is 192.168.2.50 (one result per prefix), also for addresses that are not saved.
- `tw` lists the TeamViewer connections: saved devices and every address you connected to before; `Ctrl+K` → **Save with a name…** keeps one. `rdp` does the same for Remote Desktop.
- `tw 50` always uses TeamViewer, `rdp 50` Remote Desktop, also with a computer name that is not saved: `rdp newpc`.
- The rows say whether the computer answers: *online*, *not answering* (it is on, but that way is closed) or *unreachable*. Kamil asks only the listed computers; `remote.show_state: false` turns it off.
- **TeamViewer asks for the password by IP even when you are signed in.** So that it does not: on the other computer accept *Incoming LAN connections* and set a **personal password** (Options → Security; the random one in its window changes every time), then `Ctrl+K` → **Save TeamViewer password…** here. Every address keeps its own password; one for all of them is possible too.
- Passwords are never in `settings.yaml`: Kamil asks in a Windows dialog and keeps them in the Windows Credential Manager; Remote Desktop and Explorer keep their own.
- TeamViewer still asks? Check that the saved one is that computer's personal password, then try `remote.teamviewer_base64: true`.)",
     R"(Yerel ağdaki bilgisayarlara IP adresi ya da adla, internetsiz. `ip` listeler, `ip ofis` süzer; tam bir IP adresi ya da yalnız adı da bulur.
- `Enter` o adres için en son kullandığınız yolu açar: TeamViewer, Uzak Masaüstü ya da paylaşılan klasörler (Gezgin'de `\\192.168.1.50`). `Ctrl+K` üçünü de listeler; ayrıca tam ekran, dosya aktarımı, adresi kopyala ve TeamViewer şifresi.
- `remote.lan` varsa son oktet yeter: `ip 50` 192.168.1.50, `ip 2.50` 192.168.2.50 olur (her önek için bir sonuç); kayıtlı olmayan adresler için de.
- `tw` TeamViewer bağlantılarını listeler: kayıtlı cihazlar ve daha önce bağlandığınız her adres; `Ctrl+K` → **Ad verip kaydet…** birini saklar. `rdp` Uzak Masaüstü için aynısını yapar.
- `tw 50` her zaman TeamViewer, `rdp 50` Uzak Masaüstü kullanır; kayıtlı olmayan bir bilgisayar adıyla da: `rdp yenipc`.
- Satırlar bilgisayarın durumunu gösterir: *açık*, *yanıt vermiyor* (açık ama o yol kapalı) ya da *ulaşılamıyor*. Kamil yalnızca listelenen bilgisayarlara sorar; `remote.show_state: false` kapatır.
- **IP ile bağlanınca TeamViewer, hesaba giriş yapılmış olsa da şifre sorar.** Sormaması için karşı bilgisayarda *Gelen LAN bağlantıları: kabul et* seçili olsun ve bir **kişisel şifre** belirleyin (Seçenekler → Güvenlik; penceresindeki rastgele şifre her seferinde değişir), sonra burada `Ctrl+K` → **TeamViewer şifresini kaydet…**. Her adresin şifresi ayrı saklanır; hepsi için tek bir şifre de kaydedilebilir.
- Şifre `settings.yaml`'a asla yazılmaz: bir Windows penceresinde sorulur ve Windows Kimlik Bilgisi Yöneticisi'nde saklanır; Uzak Masaüstü ve Gezgin kendininkini saklar.
- TeamViewer yine soruyorsa kayıtlı şifrenin o bilgisayarın kişisel şifresi olduğuna bakın, sonra `remote.teamviewer_base64: true` deneyin.)",
     R"(remote:
  lan: ['192.168.1.', '10.0.5.']
  devices:
    - { name: Office, host: 50, keyword: of }          # 192.168.1.50, TeamViewer first
    - { name: Build server, host: buildpc, with: rdp }  # computer name, Remote Desktop first
    - { name: NAS, host: 20, with: folder }             # \\192.168.1.20 in Explorer first
)"},
    {"commands", "Your own commands", "Kendi komutların",
     R"(Commands you define are results like any other; `keyword` puts one first, `hotkey` runs it while Kamil is open.
- Placeholders: `{input}` (asked), `{clip}`, `{project}`, `{preset}`, `{exe}`, `{com}` …; `console: hidden` shows the result as a notification.)",
     R"(Tanımladığın komutlar diğer sonuçlar gibi çıkar; `keyword` en üste getirir, `hotkey` Kamil açıkken çalıştırır.
- Yer tutucular: `{input}` (sorulur), `{clip}`, `{project}`, `{preset}`, `{exe}`, `{com}` …; `console: hidden` sonucu bildirimle gösterir.)",
     R"(commands:
  - name: Flash device
    run: 'py D:\tools\flash.py --port {com} --file "{exe}"'
    keyword: fl
    hotkey: Ctrl+Shift+F
    console: hidden
)"},
    {"notes", "Notes and tasks", "Notlar ve yapılacaklar",
     R"(Type `note try the board tomorrow 14:30 !` in the search and press `Enter`: it is one of your tasks. The day, the time, `!` (priority) and `#project` are read from the sentence, there is no date field.
- A sentence that finds nothing and has a day, `!` or a `#project` in it needs no `note` before it: `try the board tomorrow` and `Enter`. `Ctrl+N` turns any text in the search into a task.
- `Tab` makes it a plain note (an address, a command), `Shift+Enter` adds it and waits for the next one.
- `Ctrl+N` with nothing typed opens the notes: late, today, **priority** (without a day, in your order), next up, then the coming days. The same field adds and searches.
- `Space` finishes, `Enter` edits in place, `Alt+D` offers days or takes a typed one (`in 3 days`), `Ctrl+Z` undoes.
- With the mouse: the circle finishes a task, here, in the search results and in the widget; the buttons at the end of a row set the priority and the day or copy a note; the right button shows everything. Drag a task to give it another place; under another heading it takes that day or priority.
- The widget shows the next tasks on the desktop: move it by its head, resize it at its edges, put a task off with the right button. `notes.widget: top` keeps it above the programs.
- A task with a time shows a card when it is due. Everything is in `notes.md`: edit it yourself if you like, Kamil keeps what it does not know. When it cannot be written, the notes wait and come back at the next start.)",
     R"(Aramaya `not kartı yarın 14:30 dene !` yazıp `Enter`'a bas: yapılacaklarına eklenir. Gün, saat, `!` (öncelikli) ve `#proje` cümleden anlaşılır, tarih kutusu yoktur.
- Aramada karşılığı olmayan bir cümlede gün, `!` ya da `#proje` varsa `not` yazman gerekmez: `kartı yarın dene` ve `Enter`. `Ctrl+N` aramadaki herhangi bir yazıyı işe çevirir.
- `Tab` onu bilgi notu yapar (adres, komut), `Shift+Enter` ekleyip sıradakini bekler.
- Bir şey yazmadan `Ctrl+N` notları açar: geç kalan, bugün, **öncelikli** (tarihsiz, senin sıranla), sırada, sonra gelecek günler. Aynı kutu hem ekler hem arar.
- `Space` bitirir, `Enter` yerinde düzenler, `Alt+D` gün önerir ya da yazdığını anlar (`3 gün sonra`), `Ctrl+Z` geri alır.
- Fareyle: daire işi bitirir (burada, arama sonuçlarında ve widget'ta); satır sonundaki düğmeler önceliği ve günü değiştirir ya da bilgi notunu kopyalar; sağ tık bütün eylemleri açar. Bir işi sürükleyip yerini değiştir; başka bir başlığın altına bırakınca o günü ya da önceliği alır.
- Widget sıradaki işleri masaüstünde gösterir: başlığından taşınır, kenarlarından boyutlanır, sağ tık erteler. `notes.widget: top` onu programların üstünde tutar.
- Saati olan iş, vakti gelince kartla hatırlatılır. Hepsi `notes.md`'dedir: istersen kendin düzenle, Kamil tanımadığı satırlara dokunmaz. Dosya yazılamıyorsa notlar bekler, bir sonraki açılışta geri gelir.)",
     R"(notes:
  keywords: ['not', 'yap', 'note', 'todo']
  widget: desktop        # off | desktop | top
  reminders: true
  hotkey: Ctrl+Alt+N     # opens Kamil ready for a note, from any program
  file: ''               # e.g. '%OneDrive%\notes.md'; empty: in Kamil's settings folder
)"},
    {"spell", "Spell check", "Yazım denetimi",
     R"(Select a text and press `Ctrl+C` twice quickly or hold it down (or copy it, open Kamil, type `spell` and `Enter`): mistakes are underlined in English and Turkish at once (Windows' own dictionaries).
- Not in terminals (there two `Ctrl+C` stop the program): copy, then press `spell.hotkey` (e.g. `Ctrl+Alt+Space`).
- Right click or `Ctrl+.`: suggestions. `Tab` applies the first, `F8` next mistake, `Ctrl+Shift+F` fixes all.
- `Ctrl+Enter` copies the text and pastes it back into the program you came from.
- `spell recieved` in the search lists suggestions right away.)",
     R"(Metni seç ve `Ctrl+C`'ye hızlıca iki kez bas ya da basılı tut (ya da kopyala, Kamil'i aç, `spell` yaz ve `Enter`): hatalar İngilizce ve Türkçe birlikte işaretlenir (Windows'un kendi sözlükleri).
- Terminallerde çalışmaz (orada iki `Ctrl+C` programı durdurur): kopyala, sonra `spell.hotkey`'e bas (ör. `Ctrl+Alt+Space`).
- Sağ tık ya da `Ctrl+.`: öneriler. `Tab` ilkini uygular, `F8` sonraki hata, `Ctrl+Shift+F` hepsini düzeltir.
- `Ctrl+Enter` metni kopyalar ve geldiğin programa geri yapıştırır.
- Aramada `spell recieved` önerileri doğrudan listeler.)",
     R"(spell:
  keywords: ['spell', 'yaz']
  languages: ['en-US', 'tr-TR']
  paste_back: true
  copy_gesture: both     # both | double | hold | off
  hotkey: Ctrl+Alt+Space
)"},
    {"apps", "Apps", "Uygulamalar",
     R"(Programs in `apps.bring_running` are not started twice: `Enter` brings the running window to the current desktop.
- `search.exclude_apps` hides apps by name.)",
     R"(`apps.bring_running` listesindeki programlar ikinci kez açılmaz: `Enter` açık pencereyi bulunduğun masaüstüne getirir.
- `search.exclude_apps` uygulamaları adıyla gizler.)",
     R"(apps:
  bring_running: ['Code.exe', 'TeraTerm*', 'Outlook']
search:
  exclude_apps: ['*uninstall*']
)"},
    {"trouble", "When something does not work", "Bir şey çalışmazsa",
     R"(**Kamil: Diagnostics** shows what Kamil found: folders, index, Visual Studio, Conan cache, spell check languages.
- **Kamil: Open log** opens `kamil.log`; send it together with a screenshot.
- **Kamil: Rescan** reads apps, projects and files again.)",
     R"(**Kamil: Tanılama** Kamil'in bulduklarını gösterir: klasörler, indeks, Visual Studio, Conan önbelleği, yazım denetimi dilleri.
- **Kamil: Günlüğü aç** `kamil.log`'u açar; ekran görüntüsüyle birlikte gönder.
- **Kamil: Yeniden tara** uygulamaları, projeleri ve dosyaları yeniden okur.)",
     nullptr},
};

void escape_into(std::string& out, std::string_view s) {
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c;
        }
    }
}

// `code` and **bold** inside an already escaped line.
std::string inline_markup(std::string_view line) {
    std::string escaped;
    escape_into(escaped, line);
    std::string out;
    bool code = false, bold = false;
    for (size_t i = 0; i < escaped.size(); ++i) {
        if (escaped[i] == '`') {
            out += code ? "</code>" : "<code>";
            code = !code;
        } else if (!code && escaped.compare(i, 2, "**") == 0) {
            out += bold ? "</b>" : "<b>";
            bold = !bold;
            ++i;
        } else {
            out += escaped[i];
        }
    }
    if (code) out += "</code>";
    if (bold) out += "</b>";
    return out;
}

std::string body_html(std::string_view body) {
    std::string out;
    bool list = false;
    size_t start = 0;
    while (start <= body.size()) {
        size_t end = body.find('\n', start);
        if (end == std::string_view::npos) end = body.size();
        const std::string_view line = body.substr(start, end - start);
        start = end + 1;
        if (line.empty()) {
            if (end == body.size()) break;
            continue;
        }
        if (line.substr(0, 2) == "- ") {
            if (!list) out += "<ul>";
            list = true;
            out += "<li>" + inline_markup(line.substr(2)) + "</li>";
        } else {
            if (list) out += "</ul>";
            list = false;
            out += "<p>" + inline_markup(line) + "</p>";
        }
        if (end == body.size()) break;
    }
    if (list) out += "</ul>";
    return out;
}

}  // namespace

std::span<const HelpTopic> help_topics() { return kTopics; }

namespace {

constexpr ShortcutGroup kShortcutGroups[] = {
    {"General", "Genel"},
    {"Moving around", "Gezinme"},
    {"View", "Görünüm"},
    {"Notes page", "Notlar sayfası"},
};

constexpr Shortcut kShortcuts[] = {
    {0, "Open / run", "Aç / çalıştır", "↵"},
    {0, "Run as administrator", "Yönetici olarak çalıştır", "Shift ↵"},
    {0, "Show its location", "Konumunu göster", "Ctrl ↵"},
    {0, "Actions", "Eylemler", "Ctrl K"},
    {0, "Copy the path", "Yolu kopyala", "Ctrl C"},
    {0, "Complete", "Tamamla", "Tab"},
    {0, "Notes; a typed text becomes a task", "Notlar; yazılanı işe çevirir", "Ctrl N"},
    {0, "Search inside files", "Dosyaların içinde ara", "Ctrl F"},
    {0, "… leave something out", "… bir şeyi hariç tut", "Alt X"},
    {0, "Back / close", "Geri / kapat", "Esc"},
    {1, "Select a row", "Satır seç", "↑ ↓"},
    {1, "Open the n-th row", "n. satırı aç", "Alt 1…9"},
    {1, "Page up / down", "Sayfa yukarı / aşağı", "PgUp PgDn"},
    {1, "First / last", "Başa / sona", "Ctrl Home End"},
    {1, "Browse a folder", "Klasöre göz at", "\\"},
    {1, "Actions (cursor at the end)", "Eylemler (imleç sondayken)", "→"},
    {2, "Preview", "Önizleme", "Ctrl I"},
    {2, "Type filter", "Tür filtresi", "Ctrl P"},
    {2, "Previous type", "Önceki tür", "Ctrl Shift P"},
    {2, "Settings", "Ayarlar", "Ctrl ,"},
    {2, "Show the Alt keys (hold)", "Alt tuşlarını göster (basılı tut)", "Alt"},
    {2, "This page", "Bu sayfa", "F1"},
    {3, "Done / open again", "Bitti / geri aç", "Space"},
    {3, "Edit; copy a plain note", "Düzenle; bilgi notunu kopyala", "↵"},
    {3, "Day", "Tarih", "Alt D"},
    {3, "Priority", "Öncelikli", "Alt P"},
    {3, "Doing, waiting, to do", "Sürüyor, bekliyor, yapılacak", "Alt S"},
    {3, "Everything else", "Diğer eylemler", "Ctrl K"},
    {3, "Move it in the list", "Sırasını değiştir", "Ctrl ↑ ↓"},
    {3, "Next tab", "Sonraki sekme", "Tab"},
    {3, "Only late, only priority", "Yalnız geç kalan, öncelikli", "Ctrl P"},
    {3, "Copy; under Done the week", "Kopyala; Bitti'de haftayı", "Ctrl C"},
    {3, "Undo", "Geri al", "Ctrl Z"},
    {3, "Delete", "Sil", "Del"},
    {3, "Open notes.md at this line", "notes.md'yi bu satırda aç", "Ctrl O"},
    {3, "Back", "Geri", "Esc"},
};

}  // namespace

std::span<const ShortcutGroup> shortcut_groups() { return kShortcutGroups; }
std::span<const Shortcut> shortcuts() { return kShortcuts; }

std::string help_html(bool tr, std::string_view version) {
    std::string toc, sections;
    {  // Keys of the search window, from the same list as the F1 page.
        const char* title = tr ? "Arama penceresinin tuşları" : "Search window keys";
        toc += "<a href=\"#keys\">";
        escape_into(toc, title);
        toc += "</a>";
        sections += "<section id=\"keys\"><h2>";
        escape_into(sections, title);
        sections += "</h2>";
        for (size_t g = 0; g < std::size(kShortcutGroups); ++g) {
            sections += "<h3>";
            escape_into(sections, tr ? kShortcutGroups[g].title_tr : kShortcutGroups[g].title_en);
            sections += "</h3><table class=\"keys\">";
            for (const auto& k : kShortcuts) {
                if (k.group != g) continue;
                sections += "<tr><td>";
                escape_into(sections, tr ? k.label_tr : k.label_en);
                sections += "</td><td>";
                std::string_view keys = k.keys;
                while (!keys.empty()) {
                    const size_t sp = keys.find(' ');
                    sections += "<kbd>";
                    escape_into(sections, keys.substr(0, sp));
                    sections += "</kbd>";
                    keys = sp == std::string_view::npos ? std::string_view() : keys.substr(sp + 1);
                }
                sections += "</td></tr>";
            }
            sections += "</table>";
        }
        sections += "</section>";
    }
    for (const auto& t : kTopics) {
        const char* title = tr ? t.title_tr : t.title_en;
        toc += std::string("<a href=\"#") + t.id + "\">";
        escape_into(toc, title);
        toc += "</a>";
        sections += std::string("<section id=\"") + t.id + "\"><h2>";
        escape_into(sections, title);
        sections += "</h2>" + body_html(tr ? t.body_tr : t.body_en);
        if (t.yaml) {
            sections += "<div class=\"ex\"><div class=\"exbar\"><span>settings.yaml</span><button onclick=\"cp(this)\">";
            sections += tr ? "Kopyala" : "Copy";
            sections += "</button></div><pre>";
            escape_into(sections, t.yaml);
            sections += "</pre></div>";
        }
        sections += "</section>";
    }
    std::string page = R"(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kamil — )";
    page += tr ? "Yardım" : "Help";
    page += R"(</title><style>
:root{--bg:#f6f5f3;--card:#fff;--text:#1d1f22;--muted:#6b7078;--line:#e4e1dc;--code:#f0eeea;--accent:#2f6fdb}
@media (prefers-color-scheme:dark){:root{--bg:#1b1d21;--card:#24272c;--text:#e6e8eb;--muted:#9aa1aa;--line:#33373d;--code:#2c3036;--accent:#6ea0ff}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:15px/1.55 "Segoe UI",system-ui,sans-serif}
header{position:sticky;top:0;background:var(--bg);border-bottom:1px solid var(--line);padding:14px 24px;display:flex;gap:16px;align-items:center;z-index:1}
header h1{font-size:19px;margin:0;font-weight:600}header .v{color:var(--muted);font-size:13px}
header input{margin-left:auto;width:280px;max-width:45vw;padding:7px 11px;border-radius:8px;border:1px solid var(--line);background:var(--card);color:var(--text);font:inherit}
.wrap{display:flex;max-width:1100px;margin:0 auto;gap:28px;padding:20px 24px 60px}
nav{flex:none;width:210px;position:sticky;top:76px;align-self:flex-start;display:flex;flex-direction:column;gap:2px}
nav a{color:var(--muted);text-decoration:none;padding:5px 10px;border-radius:7px;font-size:14px}nav a:hover{background:var(--card);color:var(--text)}
main{flex:1;min-width:0;display:flex;flex-direction:column;gap:16px}
table.keys{border-collapse:collapse;width:100%}table.keys td{padding:4px 0}table.keys td:last-child{text-align:right;white-space:nowrap}kbd{font:12px ui-monospace,Consolas,monospace;border:1px solid var(--line);border-radius:4px;padding:1px 6px;margin-left:3px}h3{font-size:13px;font-weight:600;margin:14px 0 4px}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px 20px;scroll-margin-top:80px}
h2{font-size:17px;margin:0 0 6px}p{margin:6px 0}ul{margin:6px 0;padding-left:20px}li{margin:3px 0}
code{background:var(--code);padding:1px 5px;border-radius:5px;font:13px Consolas,"Cascadia Mono",monospace}
.ex{margin-top:10px;border:1px solid var(--line);border-radius:9px;overflow:hidden}
.exbar{display:flex;justify-content:space-between;align-items:center;padding:5px 10px;background:var(--code);color:var(--muted);font-size:12.5px}
.exbar button{border:1px solid var(--line);background:var(--card);color:var(--text);border-radius:6px;padding:2px 10px;font:inherit;cursor:pointer}
pre{margin:0;padding:10px 14px;overflow:auto;font:13px/1.5 Consolas,"Cascadia Mono",monospace}
.hide{display:none}@media (max-width:760px){nav{display:none}}
</style></head><body><header><h1>Kamil — )";
    page += tr ? "Yardım" : "Help";
    page += "</h1><span class=\"v\">";
    escape_into(page, version);
    page += "</span><input id=\"q\" placeholder=\"";
    page += tr ? "Ara…" : "Search…";
    page += "\" autofocus></header><div class=\"wrap\"><nav>" + toc + "</nav><main>" + sections + "</main></div>";
    page += R"(<script>
function cp(b){const t=b.closest('.ex').querySelector('pre').innerText;navigator.clipboard.writeText(t).then(()=>{const o=b.textContent;b.textContent='✓';setTimeout(()=>b.textContent=o,1200)})}
document.getElementById('q').addEventListener('input',e=>{const q=e.target.value.toLowerCase();document.querySelectorAll('section').forEach(s=>{const hit=!q||s.innerText.toLowerCase().includes(q);s.classList.toggle('hide',!hit);const a=document.querySelector('nav a[href="#'+s.id+'"]');if(a)a.classList.toggle('hide',!hit)})})
</script></body></html>
)";
    return page;
}

}  // namespace kamil
