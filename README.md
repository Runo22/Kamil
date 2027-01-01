# Kamil

Windows için offline, geliştirici odaklı başlatıcı. Bir kısayolla açılır; uygulamaları, projeleri, dosyaları ve
script'leri yazdıkça bulur, seçimlerinden öğrenir. CMake projelerini Visual Studio'ya **configure / build / debug**
ettirir, çıktıları kendi konsolunda gösterir. İnternet gerektirmez, tek bir `Kamil.exe`'dir.

Arayüz İngilizce ve Türkçe; varsayılan olarak Windows'un görüntü dilini izler (`general.language: auto | en | tr`).
Tasarım ve yol haritası: [`docs/TASARIM.md`](docs/TASARIM.md)

**İçindekiler:**
[Başlarken](#başlarken) ·
[Açma kısayolu](#açma-kısayolu-altspace--winspace) ·
[Arama penceresi](#arama-penceresi) ·
[Dosyaların içinde arama, hariç tutulanlar](#dosyaların-içinde-arama-ctrlf) ·
[Projeler](#projeler-cmake--visual-studio) ·
[Özel komutlar](#özel-komutlar) ·
[Kamil Console](#kamil-console) ·
[Dosyalar ve script'ler](#dosyalar-ve-scriptler) ·
[USB sürücüler](#usb-sürücüler) ·
[Yer imleri](#yer-imleri-searchbookmarks) ·
[Klasörde gezinme](#klasörde-gezinme-) ·
[Dosyayı satırında aç](#dosyayı-satırında-aç-maincpp120) ·
[Bu bilgisayar: IP, PATH, program kapatma, aygıtlar](#bu-bilgisayar-ip-path-kill-pc-com) ·
[Çalışma alanları](#çalışma-alanları-workspaces) ·
[Conan paketleri](#conan-paketleri) ·
[Notlar ve yapılacaklar](#notlar-ve-yapılacaklar-ctrln) ·
[Yazım denetimi](#yazım-denetimi) ·
[Dahili komutlar](#dahili-komutlar) ·
[Ayarlar](#ayarlar) ·
[Sorun giderme](#sorun-giderme) ·
[Geliştirme](#geliştirme)

---

## Başlarken

1. `Kamil.exe`'yi çalıştır (ek DLL gerekmez). Her sürümün exe'si GitHub'daki **Releases** sayfasında hazırdır;
   ara commit'lerin derlemesi de GitHub Actions'taki her başarılı çalıştırmada *Kamil-x64-release* olarak
   indirilebilir. Listenin en üstündeki **Kamil: Kur** onu
   `%LOCALAPPDATA%\Programs\Kamil` klasörüne kopyalar ve oradan başlatır (bkz.
   [Sürümler ve kurulum](#sürümler-ve-kurulum)).
2. Saatin yanında Kamil simgesi belirir ve bir balon açma kısayolunu söyler (varsayılan **`Alt+Space`**).
3. Ayarlar launcher'ın içinde açılır: arama kutusunun sağındaki **⚙** → **Ayarlar**, `Ctrl+,`, *Kamil: Ayarlar* ya da tray menüsü → **Ayarlar…** (bkz.
   [Ayarlar sayfası](#ayarlar-sayfası)). İlk çalıştırmada açıklamalı bir `settings.yaml` da oluşturulur; elle
   düzenlersen kaydettiğin anda uygulanır.
4. Projelerinin bulunması için `dev.project_roots`, dosya/script araması için `search.folders` ayarlarını kendi
   klasörlerine göre düzenle (bkz. [Ayarlar](#ayarlar)).
5. Oturum açılınca kendiliğinden, öteki programlardan önce başlasın istersen: `general.start_with_windows: true`.

Kamil zaten çalışırken `Kamil.exe`'yi tekrar açmak yeni bir kopya başlatmaz, açık olanın penceresini gösterir.

## Açma kısayolu (`Alt+Space` / `Win+Space`)

Kısayol `settings.yaml` içindeki `general.hotkey` ayarıdır; kaydedince hemen değişir:

```yaml
general:
  hotkey: Win+Space     # veya Alt+Space (varsayılan), Ctrl+Space, Ctrl+Alt+K, F12 ...
```

- **`Win+Space`**: Windows bu kısayolu normalde *klavye düzenini değiştirmek* için kullanır. Kamil onu devralır
  (düzen değişmez, Başlat menüsü de açılmaz); düzeni değiştirmek için **`Alt+Shift`** yine çalışır.
  Windows tuşlu kısayollar klavye kancasıyla yakalanır. Bu yüzden **yönetici olarak çalışan bir pencere** (ör. "Run as
  administrator" ile açılmış bir program) öndeyken çalışmazlar; o durumda Kamil'i de yönetici olarak çalıştır ya da
  `Alt+Space` kullan.
- Kısayol başka bir program tarafından alınmışsa (ör. PowerToys Run da `Alt+Space` kullanır) tray balonu uyarır;
  başka bir kısayol seç.
- Tray simgesine tıklamak da pencereyi açıp kapatır.

## Arama penceresi

Yazmaya başla: sonuçlar her tuşta güncellenir. Boş pencerede en sık / son kullandıkların listelenir.

### Tuşlar

| Tuş | İşlev |
|---|---|
| `Enter` | Seçileni aç / çalıştır |
| `Shift+Enter` | Yönetici olarak çalıştır |
| `Ctrl+Enter` | Dosya konumunu Gezgin'de göster (projelerde: klasörü Gezgin'de aç) |
| `Alt+1` … `Alt+9` | Görünen n. sonucu doğrudan aç |
| `↑` `↓`, `Ctrl+J`, fare tekerleği | Sonuçlarda gezin |
| `PgUp` `PgDn`, `Ctrl+Home` `Ctrl+End` | Sayfa sayfa / en başa / en sona |
| `Tab` | Seçili öğenin adını arama kutusuna yaz (tamamla) |
| `\` (metnin sonunda) | Seçili klasöre **göz at**: içindekiler listelenir (bkz. [Klasörde gezinme](#klasörde-gezinme-)) |
| `Ctrl+K` veya metnin sonunda `→` | **Eylem paneli**: seçili öğe için yapılabilecek her şey, pencerenin sağ yarısında; sonuçlar ve seçili satır solda görünür kalır |
| `Esc` veya boş filtrede `←` | Eylem panelinden geri dön; ana listede pencereyi kapat |
| `Ctrl+I` | **Önizleme paneli** aç / kapat (bkz. [Önizleme](#önizleme-ctrli)) |
| `Ctrl+F` | **Dosyaların içinde ara**: seçili projede, klasörde ya da dosyanın projesinde; seçili bir şey yoksa bütün projelerde (bkz. [aşağıda](#dosyaların-içinde-arama-ctrlf)) |
| `Ctrl+N` | **Notlar**: yazı varsa onu yapılacaklara ekler, yoksa notlar sayfasını açar (bkz. [Notlar ve yapılacaklar](#notlar-ve-yapılacaklar-ctrln)) |
| `Ctrl+P` / `Ctrl+Shift+P` | **Tür filtresi**: Tümü → Uygulamalar → Projeler → Dosyalar → Klasörler → Komutlar (geri) |
| `F1` | **Kısayol sayfası**: seçili öğenin tuşları en üstte, sonra hepsi; `Esc` ile geri |
| `Alt` (basılı tut) | Hızlı eylem harflerini ve satır numaralarını (`Alt+1` … `Alt+9`) göster |
| `Ctrl+C` | Metin seçili değilse seçili öğenin yolunu kopyala (uzak cihazda adresini, komutta adını); ne kopyalandığı altta yazar |
| `Ctrl+A` `Ctrl+V` `Ctrl+X`, `Ctrl+Backspace` | Arama kutusunda düzenleme (`Ctrl+←/→` kelime kelime) |
| `Alt+harf` | Seçili öğeye özel hızlı eylem (aşağıdaki tablolar) |
| Kendi kısayolların | `commands:` içindeki `hotkey`'ler (bkz. [Özel komutlar](#özel-komutlar)) |
| `Alt+F4` | Pencereyi kapat |

Fareyle de seçilebilir: tek tık açar, sağ tık eylem panelini getirir. Başka bir yere tıklamak pencereyi kapatır
(`general.hide_on_focus_loss`).

### Dönüşümler

Yazılan ifade bir dönüşümse listenin başında büyük bir kart çıkar; diğer sonuçlar altında listelenmeye devam eder.
`Enter` sonucu kopyalar, `Ctrl+K` diğer karşılıklardan birini, önizleme (`Ctrl+I`) hepsini gösterir. Her şey offline;
para birimi yok.

| Yaz | Sonuç |
|---|---|
| `120 kt`, `120kt to m/s`, `500 fpm`, `60 mph kt` | Hız: kt, km/h, m/s, mph, ft/min |
| `1,5 nm`, `10 km mi`, `35000 ft`, `FL350` | Mesafe / irtifa: NM, km, m, mi, ft, FL |
| `1013 hPa`, `29.92 inHg` | Basınç: hPa (mbar), inHg, kPa |
| `20 C`, `-40 F`, `300 K` | Sıcaklık |
| `180 deg`, `1 rad`, `41.2583 deg dms` | Açı: derece, radyan, miliradyan, DMS |
| `41°15'30"N`, `41.2583N` | Koordinat: DMS ↔ ondalık derece |
| `100 kg`, `250 lb` | Kütle |
| `0x1F`, `0b1011`, `31 hex`, `31 bin` | Sayı tabanları |
| `1733600000` (10 hane, 13 hanede ms), `2024-12-07 12:00` | Unix zamanı ↔ yerel saat (ve UTC) |
| `#FF8800`, `#f80`, `rgb(255, 136, 0)`, `hsl(32, 100%, 50%)` | Renk: örneği, HEX / RGB / HSL; `Ctrl+K`'de `0xRRGGBB` ve Win32 `COLORREF` |
| `12*8+3`, `(1024-16)/4`, `2**10`, `1200 + 20%` | Hesap: `+ - * / %`, parantez, `**` üs, yüzde |
| `0x1F << 3`, `0xFF & ~0x0F` | Bit işlemleri: `<< >> & \| ^ ~`; onaltılık yazılana onaltılık sonuç |

`to`, `in`, `->` yazılabilir ya da hedef birim doğrudan yazılır; yazılmazsa yaygın karşılıklar gösterilir. Ondalık virgül
de olur (`1,5 nm`); sonuç `general.language`'e göre virgülle (tr) ya da noktayla (en) yazılır. `m` metre, `nm` deniz
mili, `mi` kara milidir. Tek başına bir sayı (`2022`) dönüşüm sayılmaz; tür filtresi açıkken kart çıkmaz.

Hesapta `^`, onaltılık/ikilik sayılar ya da bit işlemleri varsa *xor*, yoksa *üs* demektir; kart hangisi olduğunu yazar.
`10-5` ya da `7/24` bir ad da olabileceği için kart çıkar ama ilk sonuç seçili kalır; başına `=` koyarsan (`= 10-5`)
hesap olduğu kesindir. Tam sayılar 64 bit ve kayıpsızdır; `Ctrl+K` onluk, onaltılık, ikilik ve sekizlik karşılığı kopyalar.

### Hata kodları

`err 5`, `hata 0x80070005`, `err -1073741515`: kodun açıklaması, adı ve diğer yazılışı çıkar; `Enter` hepsini kopyalar
(`0x80070005 E_ACCESSDENIED: …`). Win32, HRESULT, NTSTATUS ve küçük sayılarda C'nin `errno` kodları tanınır; açıklama
Windows'un kendisinden gelir. `0x80070005`, `0xC0000135` ya da `-1073741515` gibi bir kod `err` yazmadan da tanınır.

Programların çökerken döndürdüğü kodlar ayrıca sade dille açıklanır (`0xC0000135`: *Gereken bir DLL yok*,
`0xC0000005`: *Erişim ihlali*). Kamil Console'da çalışan bir program böyle bir kodla biterse aynı açıklama çıktının
sonunda ve bildirimde de görünür.

### Ne aranır, nasıl eşleşir

- **Uygulamalar:** Başlat Menüsü ve Store uygulamaları, kendi ikonlarıyla; hemen ardından **PATH'teki programlar**
  (`cmake.exe`, `ping.exe`, `services.msc`).
- **Projeler:** `dev.project_roots` altındaki git depoları ve CMake projeleri (dal adıyla).
- **Dosyalar ve klasörler:** `search.folders`, projelerinin içindekiler ve kullanıcı klasörünün tamamı (Everything
  gerekmez); yeni dosyalar anında görünür. Bunlarda olmayan dosya için *Bütün disklerde ara* çıkar. `build`, `out` gibi
  klasörlerdekiler en sonda gelir (bkz. [Dosyalar ve script'ler](#dosyalar-ve-scriptler)).
- **Yer imleri:** `search.bookmarks` ile kendi adını verdiğin klasör, dosya ve script'ler; gizli klasörler dahil
  (bkz. [Yer imleri](#yer-imleri-searchbookmarks)).
- **Bilinen klasörler:** kullanıcı klasörün, Downloads, Desktop, Documents, Pictures, Music, Videos, AppData Roaming /
  Local / LocalLow, Temp, Program Files (x86), ProgramData, Başlat Menüsü, Startup, SendTo, Windows, OneDrive — Windows'un
  kendi ikonlarıyla. Türkçe adları ve `%appdata%`, `%localappdata%`, `%temp%` gibi yazımlarla da bulunur. `Enter`
  Gezgin'de açar, `Ctrl+K` VS Code / Visual Studio / terminal / yolu kopyala. Kapatmak için `search.known_folders: false`.
- **Dahili komutlar** (`Kamil: …`) ve kendi **özel komutların** (`keyword` ile kısaltılabilir).

Eşleştirme bulanıktır: harflerin sırayla geçmesi yeter, kelime başları ve baş harfler öne çıkar (`ws` → *Windows
Security*, `vsc` → *Visual Studio Code*). Türkçe karakterler katlanır: `calisma` → *Çalışma Planı*. Dahili komutlar iki
dilde de bulunur (`settings` = `ayarlar`, `jobs` = `iptal`).

Birden çok kelimede bazıları **klasörün adı** olabilir: `sensor main` → `sensor\src\main.cpp`. Aynı adlı dosyalarda önce sık
açtığın, sonra yolu en kısa olan gelir. Harfleri ada dağılmış eşleşmeler (`sensorcfg` → `sensor_config.h`) daha iyisi yoksa
gösterilir; *Dosyalar* filtresinde ise her zaman, listenin sonunda.

Kamil seçimlerinden öğrenir: bir yazışta sık seçtiğin sonuç o yazışta en üste çıkar (`search.learning`; veriler sadece
bu bilgisayarda, `usage.tsv`). Sıfırlamak için *Kamil: Forget what was learned*. Takma ad tanımlayabilirsin:
`search.aliases` (ör. `code` → *Visual Studio Code*).

### Dosyaların içinde arama (`Ctrl+F`)

Projeyi, bir klasörünü ya da dosyasını seç, `Ctrl+F`, yaz: satırlar yazdıkça gelir, `Enter` dosyayı **o satırda** açar. Boş pencerede
`Ctrl+F`, tür menüsündeki *Dosyaların içinde* ya da `bul uart_init` bütün projelerde arar. Ada göre hiçbir şey bulunmazsa *Dosyaların
içinde ara* satırı kendiliğinden çıkar.

- Kamil yeniden açılınca ilk satır aynı aramaya, kaldığın satıra döner: sonuçları tek tek dolaşmak için `Kısayol` `Enter` `↓` `Enter` yeter.
- Soldaki etiket nerede arandığını söyler: `Tab` bu projeyle bütün projeler arasında geçer, etikete tıklamak başka proje seçtirir, `×` ya da
  `Esc` ada göre aramaya döner.
- Birden çok sözcük: hepsinin geçtiği satırlar. Tırnak içinde: aynen yazıldığı gibi. `sicaklik`, *Sıcaklık*'ı da bulur.
- `Ctrl+I` satırın çevresini gösterir; `Ctrl+C` `dosya:satır` kopyalar.
- Hiçbir şey indekslenmez, dosyalar o anda okunur: az önce kaydettiğin bulunur. Kod önce, belgeler sonra gelir.

### Aramalarda hariç tutulanlar

Gürültü çıkaran bir sonuç seçiliyken alttaki **Hariç tut** (`Alt+X`): klasörlerini, dosyasını ve türünü, kaç satırı götüreceğiyle listeler;
bir tık onu hariç tutar. Sağ üstteki **Hariç** düğmesi listenin tamamıdır, *En çok satır buralarda* bölümü gürültünün nereden geldiğini
söyler. Yazarak da eklenir: bir ad (`third_party`), tür (`*.map`) ya da tek projenin klasörü (`SensorBoard/Drivers`).

- İşaretli olan **her yerde** hariçtir, ada göre aramada da. İşareti kalkan listede durur: bir dahaki sefere tek tık.
- Hiçbir şey gizlice kaybolmaz: listenin sonunda *Hariç tutulan yerlerde 60 satır daha* yazar, `Enter` gösterir. *Bütün disklerde ara* ise her
  yere bakar.
- Derleme klasörlerine ve `.gitignore`'dakilere bakılmaz; aynı listede bunun, tam sözcüğün ve büyük/küçük harfin de işareti var.
- Ada göre aramada bir dosya ya da klasörde `Ctrl+K` → *Aramalarda hariç tut…*. Liste `hariç` yazınca da gelir.
- `settings.yaml`'da `search.ignore` ve `search.gitignore`. Neden böyle: [alternatifler](docs/arama/METIN_ARAMA.md).

### Klasörde gezinme (`\`)

Seçili sonuç bir klasörse (yer imi, proje, bilinen klasör, aranan klasör) `\` tuşu arama metnini o klasörün yoluyla
değiştirir ve **içindekileri listeler**; gizli olanlar (`.conan`, `.vscode` …) dahil. Önce klasörler, sonra dosyalar.

- `\` yazdıktan sonra yazdıkların listeyi süzer (`C:\Users\tuna\.conan\da`); seçili alt klasörde `\` bir alta iner.
- `Backspace` ile `\` silinince bir üst klasöre dönülür.
- Boşken ilk satır klasörün kendisidir: `Enter` onu Gezgin'de açar. Diğer satırlar normal sonuçlar gibi çalışır
  (`Enter`, `Alt+E`, `Ctrl+K` …); `Tab` tam yolu yazar.
- Yolu doğrudan da yazabilir ya da yapıştırabilirsin: `C:\`, `D:\src\`, `~\.conan\`, `%APPDATA%\Code\`,
  `\\sunucu\paylasim\`. `C:`, `~` veya `%APPDATA%` yazarken basılan `\` yolun parçasıdır, klasöre girmez.
- Liste arka planda okunur; yavaş bir ağ klasörü pencereyi dondurmaz.

### Dosyayı satırında aç (`main.cpp:120`)

Aramaya bir dosya **konumu** yazar ya da yapıştırırsan sonuçlar o dosyalardır ve `Enter` dosyayı **o satırda** açar:

| Yazılan / yapıştırılan | Örnek |
|---|---|
| `dosya:satır[:sütun]` (GCC, Clang, grep) | `main.cpp:120`, `src/core/search.cpp:42:9` |
| `dosya(satır[,sütun])` (MSVC) | `main.cpp(120)`, `C:\src\app\main.cpp(12,5)` |
| Derleyici mesajının tamamı | `C:\src\a.cpp(12): error C2065: 'x': undeclared identifier` |
| Python traceback satırı | `File "C:\tools\flash.py", line 33, in main` |

- Mutlak yol varsa o dosya; göreli yol veya sadece ad varsa son kullanılan projede, projelerde ve aranan klasörlerde
  bu adla bulunan dosyalar. Klasörleri yazılan yola en çok uyan en üstte: başka bir makinenin (ör. CI günlüğündeki
  `D:\a\_work\1\s\src\core\search.cpp(42)`) yolu yerel kopyayı bulur.
- Dosya bir CMake projesindeyse o projeyi açık tutan Visual Studio'da, değilse VS Code'da (`code -g`) açılır.
- Dosyanın bir uzantısı ya da klasörü olmalı; `Kamil: 2` veya `10:30` gibi yazımlar normal arama olarak kalır.

### Kopyalanan yol

Bir yol ya da dosya:satır konumu kopyaladıktan sonraki **2 dakika** içinde Kamil açılırsa o, listenin ilk satırı
olarak gelir (alt satırda *Kopyalandı*): `Enter` klasörü açar, dosyayı açar ya da konumu o satırda açar.

- Tanınanlar: `C:\x\y`, Gezgin'in *Yol olarak kopyala*'sı (`"C:\x y\z.txt"`), `file:///C:/...`, `%USERPROFILE%\...`,
  `~\...`, `\\sunucu\paylasim\...`, derleyici hataları, Python traceback'leri (ilk 20 satırdaki ilk yol).
- Bir kez açılan öneri tekrar gösterilmez. Var olmayan yollar önerilmez; ağ yolları denetlenmeden önerilir.
- Pano yalnızca pencere açılırken ve yeni bir şey kopyalandıysa okunur; parola yöneticilerinin "izlenmesin" diye
  işaretlediği içerik okunmaz. Kapatmak için: `search.clipboard_suggestion: false`.

### Aç / Kaydet penceresinde

Bir program dosya sorarken (*Aç*, *Farklı Kaydet*, *Klasör Seç*) Kamil'i her zamanki gibi aç: pencereyi tanır, adı arama kutusunun başında
durur (`Farklı Kaydet ×`). Bir klasör ya da proje seçince **o pencere oraya gider**; yazdığın dosya adı yerinde kalır.

- Boş listede önce **Gezgin'de açık klasörler**, sonra en çok kullandıkların ve projelerin: çoğu zaman `Alt+Space` `Enter` yeter.
- Dosya seçersen: *Aç* penceresi onu açar, *Kaydet* penceresi klasörüne gider. *Klasör Seç* penceresi seçtiğin klasörle kapanır (yalnız oraya
  gitmek için `Ctrl+K` → *Yalnız oraya git*).
- `×`, `Backspace`: her zamanki Kamil. `Ctrl+Enter` yine Gezgin'de gösterir, `Ctrl+K` bütün eylemleri.
- Windows'un kendi pencereleri içindir; kendi penceresini çizen programlarda olmaz. Yönetici olarak çalışan bir programın penceresine Windows
  başkasını yazdırmaz: Kamil yolu kopyalar, sen yapıştırırsın.

### Açık programı getir

Bazı programların ikinci kopyası açılmasın, açık olanı gelsin istiyorsan onları listeye yaz:

```yaml
apps:
  bring_running: ['Code.exe', 'notepad++.exe', 'TeraTerm*', 'Outlook']   # exe adı ya da uygulama adı, '*' olur
```

Listedeki bir program zaten açıksa `Enter` yeni kopya başlatmaz: açık penceresini **bulunduğun sanal masaüstüne taşır**,
küçültülmüşse açar ve öne getirir; pencere **aynı monitörde ve yerinde** kalır. Açık değilse normal başlatır. Listede
olmayan programlar için de, açıksa `Ctrl+K` → **Bring the running window here** bir kerelik aynı şeyi yapar.

Sanal masaüstü değiştirme Windows 10'un (22H2 dahil) iç arayüzüyle yapılır. Bir Windows sürümünde bu çalışmazsa pencere
yine öne gelir, ama Windows seni onun masaüstüne geçirir; nedeni `kamil.log`'a yazılır.

### Alt bilgi çubuğu

Pencerenin altındaki satır solda seçili öğenin bağlamını sade tutar: `⎇ dal · ⚒ preset` (çakışma varsa o da). VS işi
sürerken yalnızca iş ve süresi görünür; biten iş bir dakika daha başta kalır. Değişiklik sayısı satırın etiketinde,
hedef ve COM port önizlemede ve `Ctrl+K`'da. Sağda birincil eylem ve `Eylemler Ctrl K` durur; ikisine de tıklanabilir. `Alt`'ı basılı tutunca
satırlarda hızlı eylem harfleri (`Alt+B` Build …) ve satır numaraları belirir. Başlıktaki ipucu o an geçerli
tamamlamayı söyler (`Tamamla Tab`, klasörde `Göz at \`).

### Tür filtresi (`Ctrl+P`)

Başlıktaki **Tümü ⌄** düğmesi (veya `Ctrl+P` / `Ctrl+Shift+P`) sonuçları tek türe indirir: uygulamalar, projeler,
dosyalar, klasörler, komutlar. Menüde her türün kaç sonuç verdiği yazar. Pencere her açıldığında **Tümü**'ne döner.

### Önizleme (`Ctrl+I`)

Pencere 920'ye genişler; solda liste, sağda seçili öğenin ayrıntıları: projede dal, değişiklikler, preset, hedef,
COM port; metin dosyasında ilk satırlar (yalnızca ilk 4 KB, arka planda okunur), boyut ve tarih; klasörde içindekiler.
Projede en üstte bir durum şeridi VS işini gösterir: sürüyorsa iş ve süresi, bittiyse sonucu (yeşil başarılı, kırmızı
başarısız), hata/uyarı sayısı, süre, ne zaman bittiği ve ilk hata.
`Ctrl+I` açıp kapatır ve Kamil bunu hatırlar: yeniden başlayınca da son bıraktığınız gibi açılır (`ui-state.tsv`).
`appearance.preview` başlangıç değeridir; bu ayarı değiştirirseniz ayar kazanır.

### Kısayol sayfası (`F1`)

Seçili öğenin kendi tuşları (ör. `Alt+B` Build, `\` Göz at) en üstte, altında Genel / Gezinme / Görünüm. Herhangi
bir şey yazmak, `Esc` ya da `F1` aramaya geri döndürür.

## Projeler (CMake + Visual Studio)

**Proje sayılan klasörler:** `dev.project_roots` altındaki git depoları ve CMake projeleri, ayrıca aramada nereden
bulunursa bulunsun (ör. `search.folders` içinden) bir **CMake proje kökü**: `project(...)` çağıran bir
`CMakeLists.txt` ya da `CMakePresets.json` içeren klasör. Büyük bir projenin `add_subdirectory` parçası olan alt
klasörler proje sayılmaz. Aramada **CMake** yazısıyla görünür; bir klasörün altındaki tüm projelerin her zaman
listelenmesini istersen o klasörü `dev.project_roots`'a ekle.

Kamil derleme yapmaz: komutları **Visual Studio'ya** (2026 veya 2022, `dev.default_vs`) COM üzerinden gönderir, VS
derler, Kamil bitişi izler ve sonucu gösterir. Projeler VS'te **Open Folder** ile açılır.

### Bir CMake projesi seçiliyken

| Tuş | İşlev |
|---|---|
| `Alt+C` | **Configure**: VS'te CMake configure (Generate Cache) |
| `Alt+B` | **Build**: VS'te Build All; çıktı canlı olarak [Kamil Console](#kamil-console)'a akar |
| `Alt+D` | **Debug**: VS'te derle → programı duraklatılmış başlat → VS debugger'ını bağla → devam (`main`'deki breakpoint'ler de tutar) |
| `Alt+R` | **Çalıştır**: son derlenen exe'yi argümanlarla Kamil Console'da başlat. Seçili preset henüz derlenmemişse diğer preset'lerin derlediği exe'ler (en yenisi üstte) listelenir; birini seçip onu çalıştırırsın |
| `Enter` | Klasörü `dev.repo_action` ile aç (varsayılan: Visual Studio) |
| `Ctrl+K` | Eylem paneli |

VS bu klasörü açmamışsa Kamil `devenv "<klasör>"` ile açar ve hazır olmasını bekler (en çok `dev.vs_wait_seconds`,
varsayılan 90 sn). Neyi beklediği alt bilgide yazar ("VS açılıyor", "CMake hazırlanıyor", "VS başka build yapıyor").

### Eylem paneli (`Ctrl+K`)

Eylemler başlıklı bölümler halinde gelir:
- **VS işleri:** çalışan işi iptal et (varsa).
- **Proje:** son build başarısızsa en üstte **İlk hataya git** (dosya, açık olan Visual Studio'da o satırda açılır) ·
  **Configure** · **Build** · **Debug** · **Run** (son build başarısızsa `⚠ eski` uyarısıyla) · **Build klasörünü aç**
  (seçili preset'in `binaryDir`'i, ör. `out\build\x64-debug`) · **Preset** seç · **Hedef** seç (birden çok exe varsa) ·
  **COM port** seç · **Argümanlar** · diğer preset'lerin build'lerini ayrı ayrı çalıştır (seçili preset derlenmemiş,
  hatta configure edilmemiş olsa da; argümanlardaki `{preset}` `{config}` o preset'e göre dolar) · Rebuild · Önbelleği
  silip yeniden yapılandır.
- **Aç:** Visual Studio, VS Code, Gezgin, terminal, Git Bash, Git GUI.
- **Git** ve **Kopyala:** yol, dal adı.

Listede yazarak süzebilirsin; `Tab` tamamlar.

- **Preset:** `CMakePresets.json` okunur. Kamil'de bir preset seçersen, Kamil her Configure / Build / Debug işinden önce
  Visual Studio'nun yapılandırma listesinde de **o preset'i seçer**; böylece VS doğru preset'i derler. VS geçmezse
  sonuç bildiriminde "⚠ … preset'ine geçmedi" yazar. Seçim yapmazsan Kamil VS'te seçili (en son configure edilen)
  preset'i kullanır.
- **Solution (.sln / .slnx):** klasörün kendisinde solution varsa *Open in Visual Studio*'nun hemen altında
  "*X.sln — Visual Studio'da aç*" çıkar (her solution için bir satır). O solution zaten bir VS'te açıksa yeni VS
  açılmaz, o pencere öne gelir. Configure / Build / Debug her zaman Open Folder (CMake) üzerinden çalışır.
- **COM port:** bağlı seri portlar dostu adlarıyla listelenir; port numarası değişse de cihaz VID/PID ile hatırlanır.
- **Argümanlar:** proje başına şablon, ör. `--port {com} --baud 115200`. Yer tutucular: `{com}` `{preset}`
  `{target}` `{config}` `{project}`. Boşsa `dev.default_args` kullanılır.
- Seçimler proje başına hatırlanır (`projects.tsv`).

### Git eylemleri

Git deposu olan her proje, depo ya da klasörün `Ctrl+K` listesinde (git.exe bulunduysa):

| Eylem | Komut | Çıktı |
|---|---|---|
| Git durumu | `git status` | Kamil Console açılır; satırda dal, değişiklik sayısı, ↑ gönderilmemiş / ↓ alınmamış commit |
| Git: dal değiştir… | `git switch <dal>` | Yerel dallar (şu anki ✓ en üstte) ve yerelde olmayan uzak dallar (`origin/x` → izleyen yerel `x` oluşur); sonuç bildirimle |
| Git fetch | `git fetch --all --prune` | bildirim |
| Git pull | `git pull --ff-only` | bildirim; dallar ayrıştıysa git birleştirmez, nedenini söyler |
| Git push | `git push`; hiç gönderilmemiş yeni dalda `git push -u origin <dal>` | bildirim |
| Git geçmişi | `git log --oneline --graph --decorate -30` | Kamil Console |

- Dal listesi `.git` içinden okunur (git.exe beklenmez, worktree'ler dahil). Yeni uzak dallar için önce *Git fetch*.
- Yerel değişiklikler üzerine yazılacaksa git dal değiştirmeyi reddeder; çıktı Kamil Console'dadır (*Run again* `F5`).
- Komut bitince sonuçtaki `⎇ dal` ve alt bilgi çubuğu yenilenir. Çalışma alanlarındaki *dalı değiştir* de aynı yolu
  kullanır.

### VS iş kuyruğu

VS işleri sırayla çalışır; aynı iş ikinci kez sıraya alınmaz. Alt bilgi çalışan işi ve `+N sırada` sayısını gösterir.

- **Kamil: VS jobs** (veya tray menüsü → *VS jobs*): çalışan ve sıradaki işler; `Enter` seçileni iptal eder, çalışan
  build VS'te de durdurulur.
- Tray menüsü → *Cancel all VS jobs*.

Biten build ekranın sağ altında bir bildirim kartı gösterir. Başarısız build'de ilk hata kutuda yazar; **İlk hataya git**
dosyayı VS'te o satırda açar, **Konsolu aç** Kamil Console'u getirir.

## Bildirimler

Kamil bildirimlerini kendi kartlarıyla gösterir: ekranın sağ altında, odağı çalmadan, en fazla dört tane üst üste.
Hata 10, uyarı 7, diğerleri 5 saniye kalır; fare üzerindeyken süre durur. Karta tıklamak (veya sağ tıklamak) onu kapatır.
Windows'un kendi tray balonlarını istersen: `general.notifications: windows` (varsayılan `kamil`).

Küçük hareketler: kartlar sağdan kayarak gelir ve solarak gider, seçim kutusu satırlar arasında kayar, `Ctrl+K` bölmesi
sağdan kayarak açılırken diğer sonuçlar geri çekilir. Hepsi 100–220 ms; `appearance.animations: false` ya da Windows'ta
*Erişilebilirlik → Görsel efektler → Animasyon efektleri* kapalıysa hiçbiri oynamaz.

## Özel komutlar

Kendi komutlarını `settings.yaml` içindeki `commands:` listesine yazarsın. Komutlar **yalnızca Kamil açıkken** çalışır.
Kamil gizliyken hiçbir şey çalıştırmaz; tek global kısayol pencereyi açan `general.hotkey`'dir.

Bir komutu çalıştırmanın üç yolu var:

- Aramaya **adını** yazıp `Enter`.
- `keyword`: aramaya tam bu yazılınca komut en üste gelir (ör. `fl` + `Enter`).
- `hotkey`: Kamil penceresi açıkken basılan kısayol (ör. `Ctrl+Shift+F`). Kamil'in kendi tuşlarından önce bakılır.

```yaml
commands:
  - name: Flash device
    run: 'py D:\tools\flash.py --port {com} --file "{exe}"'   # cmd ile çalışır: | ve && kullanılabilir
    keyword: fl
    hotkey: Ctrl+Shift+F
    console: hidden           # keep (pencere açık kalır) | close | hidden (Kamil Console'a yazar, sonucu bildirir)
  - name: Rebuild
    action: rebuild           # configure | build | rebuild | reconfigure | debug | run | jobs | cancel-jobs
    hotkey: Ctrl+Shift+B
  - name: Log ara
    run: 'findstr /i "{input}" D:\logs\*.log'   # {input} çalıştırılırken sorulur
    dir: 'D:\logs'
    confirm: false            # true: çalıştırmadan önce sor
    admin: false              # true: yönetici olarak
```

- **`action` komutları** (configure, build, debug …) kısayolla çalıştırılınca listede **seçili CMake projesine**
  uygulanır; proje seçili değilse çalışmaz, uyarır. Aramadan adıyla çalıştırılınca son kullanılan projeye uygulanır.
- **`run` komutları**ndaki yer tutucular: `{input}` (sorulur), `{clip}` (pano), `{date}`, `{time}` ve seçili (yoksa son
  kullanılan) projeden `{project}` `{project_dir}` `{preset}` `{target}` `{config}` `{exe}` `{exe_dir}` `{com}` `{args}`.
- Varsayılan olarak hiç komut yoktur.

## Çalışma alanları (`workspaces`)

Bir çalışma alanı, birlikte açtığın projeleri, klasörleri, dosyaları ve uygulamaları tek bir ada bağlar. Aramada adıyla
(veya `keyword` ile) bulunur; `Enter` hepsini açar.

```yaml
workspaces:
  - name: Sensor work
    keyword: sen
    open:
      - path: 'D:\src\sensor'      # CMake projesi: Visual Studio'da
        with: vs                   # default | vs | code | explorer | terminal
        branch: develop            # git: başka daldaysa önce sorulur
      - path: 'D:\src\sensor-lib'
        with: code
        branch: main
      - path: '~\notes\sensor.md'  # dosya: varsayılan uygulamayla
      - item: Tera Term            # uygulama, özel komut ya da yer imi (aramadaki tam adıyla)
```

- `with: default` öğenin `Enter`'da yaptığını yapar (projede `dev.repo_action`, klasörde Gezgin, dosyada aç/çalıştır).
- **Git dalı:** `branch` verilen girdilerin dalı açmadan önce okunur (`.git\HEAD`, git.exe gerekmez; worktree'ler
  dahil). Biri başka daldaysa liste çıkar: *sensor deposunu develop dalına geçir* satırı `git switch develop`'u Kamil
  Console'da çalıştırır (yerel değişiklikler üzerine yazılacaksa git reddeder, çıktı nedenini söyler); *Yine de aç*
  hepsini şu anki dallarıyla açar; `Esc` vazgeçer. Dal değiştikten sonra çalışma alanını yeniden aç.
- `Ctrl+K`: *Hepsini aç* ve girdiler tek tek, her deponun şu anki dalıyla (beklenenden farklıysa ⚠).
- Bulunamayan yollar ve adlar atlanır, bildirimde listelenir. Ağ yollarının dalı okunmaz (pencere donmasın diye).

## Bu bilgisayar (`ip`, `path`, `kill`, `pc`, `com`)

| Yaz | Gelen | `Enter` |
|---|---|---|
| `ip`, `ethernet` | Ağ bağdaştırıcıları, adresleri ve durumları | IP'yi ayarla |
| `ip tara` | Ağdaki kartlar ve bilgisayarlar, yeni takılan en üstte | IP'sini kopyalar |
| `path` | Ortam değişkenleri ve PATH'teki klasörler | Windows'un penceresini / klasörü açar |
| `kill`, `kill sensor`, `kill 8080` | Çalışan programlar; ada, komut satırına ya da dinlediği porta göre | Kapatır |
| `pc` | Ad, Windows, işlemci, bellek, diskler, IP, model ve seri no, ekranlar, açık kalma süresi | Kopyalar (diski açar) |
| `com` | COM portları, VID/PID ile; sürücüsü eksik kartlar | `COM7`'yi kopyalar |
| `aygıt` | Takılı USB aygıtları, portları, sorunlu olanlar en üstte | Özelliklerini açar |

Bir yazışta daha önce seçtiğin sonuç varsa o yine en üstte kalır; bunlar altına gelir.

### IP adresini değiştirmek

`ip` → `Enter`: *Otomatik (DHCP)*, daha önce kullandığın sabit adresler, ya da yenisini yaz ve `Enter`. Windows izin sorar (değişikliği
kendi `netsh`'i yapar), sonucu bir kart söyler; karttaki *Geri al* öncekine döner.

- `ip` `Enter` `Enter` otomatik ile son kullandığın sabit adres arasında gidip gelir.
- `10` yazmak yeter: `192.168.1.` bulunduğun ağdan gelir, ağ geçidi ve DNS de. Uzunu: `10.0.0.5/16 10.0.0.1` (maske ve ağ geçidi isteğe
  bağlı; bilinmeyen bir ağda `/24`, ağ geçidi yok).
- Kart adres çakışmasını (başka bir cihazda var), kablonun takılı olmadığını ve ağın adres vermediğini söyler.
- `Ctrl+C` ya da alt çubuktaki **Kopyala** adresi kopyalar; `Ctrl+I` MAC, DNS, ağ geçidi ve hızı gösterir.
- `remote.devices` varsa `ip` önce onları listeler, bu bilgisayar altta durur (bkz. aşağısı).

### Ağdaki kartlar (`ip tara`)

`ip tara` ya da `ip` listesindeki *Ağdaki kartları bul*: bu bilgisayarın ağında yanıt verenler; IP'si, üreticisi, MAC adresi ve söylüyorsa adı.

- **Liste canlıdır:** açık kaldıkça birkaç saniyede bir yeniden bakar. Kartı tak: en üstte **yeni** diye belirir; çek: **yanıt yok** olur.
  Daha önce hiç görülmemiş bir kart, sonraki açılışta da bir saat boyunca yenidir.
- `Enter` IP'yi kopyalar. **Ad ver** (`Alt+A`) karta ad verir; ad MAC adresiyle saklanır, sonra `motor kartı` yazmak yeter, IP'si değişse bile.
- `Ctrl+K`: tarayıcıda aç, ping, bağlan (TeamViewer, Uzak Masaüstü, klasörler), MAC'i kopyala.
- *MAC'i yazılımla verilmiş*: geliştirilmekte olan kartların çoğu böyledir. Üretici tablosu IEEE listesinden, 144 üretici.
- Kart başka bir ağdaysa (bilgisayar `10.0.0.5`, kart `192.168.1.50`) buradan görünmez: önce `ip` `Enter` ile bu bilgisayara o ağdan bir adres ver.
- Yalnız sorulunca ve yalnız bilgisayarın kendi özel ağında: adres başına tek bir ARP sorusu, yanıt verenlere bir de adları; port denenmez. `/22`'den büyük ağda yalnız
  yakındaki 256 adrese bakılır. VirtualBox, Hyper-V gibi sanal bir ağ için: `ip` → o bağdaştırıcı → *Kartları ve bilgisayarları bul*.

### PATH

- Herhangi bir klasörde `Ctrl+K` → **PATH'e ekle** / **PATH'ten çıkar**; `.exe` dosyasında *Klasörünü PATH'e ekle*. Yönetici gerekmez
  (kullanıcının PATH'i değişir), kartta *Geri al* vardır.
- `path` listesinde artık olmayan klasörler *klasör yok* diye işaretlidir; `path cmake` süzer. İlk satır Windows'un penceresini açar,
  `Shift+Enter` yönetici olarak (sistem değişkenleri için).
- Kamil değişikliği kendisi de izler: Kamil'den açılan terminal ve programlar yeni PATH'i görür.

### Program kapatmak (`kill`)

- Yanıt vermeyenler en üstte, sonra açık pencereler (son kullandığın önce), sonra arka plandakiler. Bir programın süreçleri tek satırdır.
- `Enter` pencerenin X'ine basmak gibidir: program kaydetmeyi sorabilir. Kapanmazsa kart *Zorla kapat* der. `Shift+Enter`, `Alt+X` ya da
  alt çubuktaki **Zorla kapat** beklemeden sonlandırır. Daha yetkili çalışan program için Windows izin sorar.
- `kill explorer` görev çubuğunu ve masaüstünü yeniden başlatır.
- `kapat sensor` da olur. `port` ağda dinleyen programları listeler.
- **Bir dosyayı kim tutuyor?** Dosyada `Ctrl+K` → *Kim kullanıyor?*: kullanan programlar listelenir, seçilen kapatılır.
- **Build, program açık olduğu için düşerse** (`LNK1168`) kart *Kapat ve yeniden derle* düğmesiyle gelir.

### Windows ayarları

Adıyla bulunur: Ağ bağlantıları, Ethernet, hosts dosyası (yönetici olarak açılır), Güvenlik duvarı, Güç seçenekleri, Program kaldır,
Windows özellikleri, Başlangıç uygulamaları, Tarih ve saat, Disk yönetimi, Aygıt yöneticisi, Ekran, Ses, Fare, Dil ve klavye, Yazıcılar,
Uzak Masaüstü, Bu bilgisayar hakkında. Bilgisayarın adını değiştirmek gibi işler de o sayfalardadır.

## Uzak bağlantılar: TeamViewer, Uzak Masaüstü, paylaşılan klasörler (`ip`)

Yerel ağdaki bilgisayarları IP adresi ya da bilgisayar adıyla, **internetsiz** açarsın: TeamViewer ile, Windows Uzak
Masaüstü ile ya da paylaşılan klasörlerini Gezgin'de (`\\192.168.1.50`).

```yaml
remote:
  lan: ['192.168.1.', '10.0.5.']     # son oktet kısaltması
  devices:
    - { name: Ofis, host: 50, keyword: of }               # 192.168.1.50; ilk seferde TeamViewer
    - { name: Build sunucusu, host: buildpc, with: rdp }  # bilgisayar adı; ilk seferde Uzak Masaüstü
    - { name: NAS, host: 20, with: folder }               # ilk seferde \\192.168.1.20 Gezgin'de
```

- `ip` cihazları listeler (en çok kullanılan üstte), `ip ofis` süzer. Tam bir IP adresi (`192.168.1.50`) ya da cihaz
  adı önek olmadan da bulunur. Kayıtlı olmayan bir bilgisayar adı da yazılabilir: `rdp yenipc`.
- **`tw` yazınca TeamViewer bağlantıların** listelenir: `remote.devices`'taki TeamViewer cihazları, daha önce TeamViewer ile
  bağlandığın adresler ve şifresi kayıtlı olanlar. `rdp` de Uzak Masaüstü için aynısını yapar. Adresi yazıp bağlanman yeter
  (`tw 192.168.1.50`), bir dahaki `tw`'de listededir; `Ctrl+K` → *Ad verip kaydet…* onu adıyla `remote.devices`'a yazar,
  *Listeden kaldır* çıkarır.
- Satırın sağında bilgisayarın durumu yazar: **● açık** (Enter'ın kullanacağı yol bağlantı kabul ediyor), **○ yanıt
  vermiyor** (bilgisayar açık ama o yol kapalı; nedeni alt bilgide), **○ ulaşılamıyor**. Kamil bunun için liste açıkken
  yalnızca listelenen bilgisayarların 5938 (TeamViewer), 3389 (Uzak Masaüstü) ve 445 (paylaşım) portlarına bağlanıp
  kapatır; yerel ağ (özel adresler) dışındaki bir adrese hiç bağlanmaz. İstemezsen: `remote.show_state: false`.
- **Enter o adres için en son kullandığın yolu açar** (TeamViewer, Uzak Masaüstü ya da paylaşılan klasörler); satırın
  alt yazısı hangisi olduğunu söyler. İlk seferde `with` kullanılır (varsayılan `teamviewer`). Son seçim adres başına
  bir satır olarak `ui-state.tsv`'de tutulur.
- `Ctrl+K` üç yolu listeler, Enter'ın kullandığı en üstte; ayrıca *Uzak Masaüstü, tam ekran*, *TeamViewer dosya
  aktarımı*, *Adresi kopyala*, *TeamViewer şifresini kaydet… / sil*, *Tüm adreslere tek TeamViewer şifresi…*.
- `tw 50` ya da `tw ofis` her zaman TeamViewer, `rdp 50` her zaman Uzak Masaüstü kullanır (o da son seçim olur).
- **Son oktet:** `remote.lan` önekleriyle `ip 50` → 192.168.1.50 ve 10.0.5.50 (her önek bir satır, ayardaki sırayla),
  `ip 2.50` → 192.168.2.50. Kayıtlı olmayan adresler de böyle açılır; `host: 50` da aynı kuralla tamamlanır (ilk önek).
- **TeamViewer:** `TeamViewer.exe -i <IP>`; TeamViewer ID'leri kullanılmaz. Karşı bilgisayarda TeamViewer →
  Seçenekler → Genel → *Gelen LAN bağlantıları: kabul et* açık olmalı. Şifre sormaması için aşağıya bak.
- **Uzak Masaüstü:** `mstsc /v:<adres>`; karşı bilgisayarda Uzak Masaüstü açık olmalı (Windows Pro). Şifreyi Uzak
  Masaüstü penceresindeki *Beni hatırla* kendisi saklar.
- **Paylaşılan klasörler:** Gezgin `\\<adres>`'i açar ve paylaşımları gösterir; şifre gerekirse Windows sorar ve
  *Kimlik bilgilerimi hatırla* ile kendisi saklar.
- TeamViewer'ın yeri kayıt defterinden (`HKLM\SOFTWARE\TeamViewer`) bulunur.

### TeamViewer'ın şifre sormaması

IP ile (LAN) bağlanırken TeamViewer, iki tarafta da hesaba giriş yapılmış olsa bile şifre sorar: hesaba bağlı şifresiz
erişim (*Easy Access*) yalnız ID ile bağlanınca çalışır, sürüm yükseltmek de bunu değiştirmez. Şifreyi Kamil'e
kaydedersen her bağlantıda TeamViewer'a o verir:

1. **Karşı bilgisayarda** TeamViewer → Ekstralar → Seçenekler: *Genel* → *Gelen LAN bağlantıları: kabul et*;
   *Güvenlik* → **Kişisel şifre** belirle. TeamViewer penceresinde görünen *rastgele* şifre olmaz, her seferinde değişir.
2. **Kamil'de** cihazın üstünde `Ctrl+K` → *TeamViewer şifresini kaydet…* (şifre kayıtlı değilken bağlanınca çıkan
   kartta da aynı düğme var).

- **Her bilgisayarın şifresi farklıysa** her biri için bir kez kaydet: şifre adrese göre saklanır, her bağlantıda o
  bilgisayarın kendi şifresi verilir. `tw` listesinde hangisinin kayıtlı olduğu yazar (*şifre kayıtlı / şifre yok*).
- **Hepsinde aynıysa** bir kez *Tüm adreslere tek TeamViewer şifresi…* yeter: kendi şifresi kayıtlı olmayan her adreste o
  kullanılır.
- Bilgisayarların IP adresi değişiyorsa (DHCP) kayıtlı şifre başka bir bilgisayarda denenir, TeamViewer yine sorar: modemde
  adresi sabitle ya da cihazı adıyla kaydet (`host: ofis-pc`).

- Şifre `settings.yaml`'a ya da başka bir dosyaya asla yazılmaz: Windows'un kendi penceresinde sorulur ve **Windows
  Kimlik Bilgisi Yöneticisi**'nde saklanır (`Kamil:TeamViewer:<adres>`, ortak olan `Kamil:TeamViewer`).
- Bağlanırken TeamViewer'a `--Password` ile verilir (`-` ile başlayan şifre `--PasswordB64` ile).
- **Yine de soruyorsa** önce kayıtlı şifreyi denetle: karşı bilgisayarın kişisel şifresi mi? Doğruysa
  `remote.teamviewer_base64: true` dene (şifre her zaman `--PasswordB64` ile verilir). Hangi şifrenin kullanıldığı
  (şifrenin kendisi değil) günlükte yazar: `[remote] TeamViewer 192.168.1.50, its saved password`.

## Conan paketleri

Conan 1 önbelleğindeki her paket aramada bir sonuçtur (alt satırda sürümleri: *Conan   10.2.1@acme/stable ·
9.1.0@acme/stable*). Paket adıyla bulunur; `conan` yazınca önce (keyword'ü `conan` olan yer imi, sonra) **tüm paketler**
gelir, aynı adlı klasörler altta kalır. `conan fmt` yalnızca paketlerde arar. `Enter`:

| Önbellekte | Açılan klasör |
|---|---|
| Birden çok sürüm (`fmt\9.1.0`, `fmt\10.2.1`) | `data\fmt` — sürümü sen seç |
| Tek sürüm, birden çok user (`boost\1.81.0\acme`, `…\other`) | `data\boost\1.81.0` |
| Tek user, birden çok channel | `data\…\<user>` |
| Tek referans | `data\zlib\1.2.13\acme\stable` (export, package, source …) |

- Klasör `Ctrl+K` ile VS Code, Visual Studio veya terminalde de açılır; `\` ile içindekilere göz atılır.
- Önbellek: `dev.conan_home` boşsa `CONAN_USER_HOME` tanımlıysa `%CONAN_USER_HOME%\.conan`, değilse
  `%USERPROFILE%\.conan`. Paketler `conan.conf` içindeki `[storage] path` neredeyse oradan okunur (varsayılan `./data`).
  Bulunamazsa *Kamil: Diagnostics* raporundaki `Conan:` satırı nereye bakıldığını söyler. Liste açılışta, *Kamil: Rescan* ile ve pencere en son bir dakikadan önce açıldıysa yeniden
  okunur. Kapatmak için `dev.conan: false`.

## Notlar ve yapılacaklar (`Ctrl+N`)

Aklına geleni aramaya yaz: `not kartı yarın 14:30 dene ! #sensor` + `Enter`. Gün, saat, `!` (öncelikli) ve `#proje` cümleden
anlaşılır ve yazarken renklenir; tarih kutusu yoktur. Kelimeler: `not`, `yap`, `note`, `todo` (`notes.keywords`). Aramada karşılığı olmayan bir cümlede
gün, `!` ya da `#proje` varsa `not` yazman da gerekmez: `kartı yarın dene` + `Enter`.

| Yaz | Olan |
|---|---|
| `yarın`, `cumaya kadar`, `haftaya salı`, `hafta sonu`, `ay sonu`, `15 ocak`, `ayın 15'i`, `05.01` | Günü |
| `14:30`, `cuma 14.30`, `saat 3`, `akşam 8'de`, `yarın 5 gibi`, `akşama kadar`, `20 dk sonra` | Saati; vakti gelince kartla hatırlatılır |
| `!` ya da `süt al!` | Öncelikli |
| `#sen` | Proje: `SensorUI`'ye tamamlanır (`PR #45`, `#include`, `#FF8800` proje sayılmaz) |
| `"yarın" kelimesini çevir` | Tırnak içi olduğu gibi kalır |
| `her pazartesi rapor`, `cuma ve cumartesi nöbet`, `1 saat 5 dakika çalıştır` | Tek bir gün ya da saat değildir: metin olduğu gibi kalır |

Bu ekranda `Tab` yapılacak ile **bilgi notu** (adres, komut, ayar) arasında geçer, `Shift+Enter` ekleyip sıradakini bekler. Çok satırlı
bir metin yapıştırılırsa ilk satır başlık olur, gerisi altına yazılır. `Ctrl+N` aramadaki herhangi bir yazıyı işe çevirir. Açık notlar normal
aramada da bulunur. `notes.hotkey` (ör. `Ctrl+Alt+N`) Kamil'i her programdan yeni not için açar.

### Notlar sayfası

Bir şey yazmadan `Ctrl+N` (ya da arama kutusunun yanındaki sayaç; geç kalan varsa kırmızı). Üç sekme: **Yapılacak**, **Bilgi notları**, **Bitti**.
Sırayı Kamil kurar: Geç kaldı · Bugün · **Öncelikli** (tarihsiz ama önemli, senin sıranla) · Sırada · Bu hafta · Haftaya · Daha sonra · Bekliyor.
Üstteki kutu hem ekler hem arar. Seçilen notun bütün metni açılır.

**Fareyle:** soldaki daire bitirir (arama sonuçlarında ve widget'ta da); satırın üstüne gelince sağda öncelik, takvim ve `…` çıkar, bilgi notunda
**kopyala**; sağ tık bütün eylemleri açar; sürüklemek yerini, başka bir başlığın altına bırakmak gününü ya da önceliğini değiştirir.

| Tuş | İşlev |
|---|---|
| `Space` | Bitti; yeniden: geri aç |
| `Enter`, `Alt+E`, `F2` | Yerinde düzenle: gün, saat ve `!` aynı satırda; bilgi notunda `Enter` kopyalar |
| `Alt+D` | Tarih: hazır günler ya da yaz (`3 gün sonra`, `15 ocak 14:30`) |
| `Alt+P` · `Alt+S` | Öncelikli · Sürüyor → Bekliyor → Yapılacak |
| `Ctrl+↑↓` | Yerini değiştir |
| `Tab` · `Ctrl+P` | Sonraki sekme · yalnız geç kalanlar / öncelikliler |
| `Ctrl+C` | Kopyala; *Bitti*'de haftanın listesi (pazartesi: geçen haftanınki), rapora hazır |
| `Ctrl+Z` · `Del` · `Ctrl+K` | Geri al (20 adım) · sil · diğer eylemler |
| `Ctrl+Enter` · `Ctrl+O` | Notta geçen `dosya.cpp:214`'ü aç · `notes.md`'yi bu satırda aç (alt satırlar orada yazılır) |

### Masaüstü widget'ı

İlk nottan sonra masaüstünün sağ üstünde sıradaki işler durur: programların arkasında, `Win+D` ile görünür. Başlığından taşınır,
kenarlarından satır satır boyutlanır (ekranın en çok üçte biri genişliğinde ve üçte ikisi yüksekliğinde), yeri hatırlanır. Daireye tıklamak bitirir, satıra tıklamak notu
açar, `+` yeni iş, sağ tık erteler; başlığa sağ tıkla *Masaüstünde* / *Hep üstte* / *Kapat*. Ayar: `notes.widget: off | desktop | top`.

### `notes.md`

Notlar tek bir Markdown dosyasındadır: `%APPDATA%\Kamil\notes.md` ya da `notes.file` (ör. `'%OneDrive%\notlar.md'`). Kendin de düzenleyebilirsin; Kamil
açıkken kaydettiğin değişiklik hemen görünür, tanımadığı satırlara ve başlıklara dokunmaz. Aynı anda ikiniz de değiştirirseniz ikisi de kalır. Yarım dosya hiç
yazılmaz; her çalışmanın ilk değişikliğinden önce `notes.md.bak` alınır. Dosya yazılamıyorsa (başka programda kilitli, UTF-8 değil, ağ yok) kart bunu
söyler; Kamil o hâlde kapanırsa notlar bir sonraki açılışta geri gelir. Not metinleri günlüğe ve tanılama raporuna yazılmaz.

```markdown
# Yapılacak
- [/] ! COM port zaman aşımını düzelt #SensorUI @2026-12-28
      Zaman aşımı 500 ms, kart 800 ms'de cevap veriyor.
- [ ] Test planı toplantısı @2026-12-28 14:30

# Bilgi notları
- Flash komutu
  py D:\tools\flash.py --port COM7

# Bitti
- [x] Seri port günlüğünü temizle (2026-12-28 09:12)
```

`[ ]` yapılacak, `[/]` sürüyor, `[~]` bekliyor, `[x]` bitti. Tasarım kararları: `docs/notlar/NOTLAR.md`.

## Yazım denetimi

Windows'un kendi yazım denetleyicisiyle (yüklü dil paketlerinin sözlükleri; Kamil'e sözlük eklenmez) İngilizce ve
Türkçe'yi **birlikte** denetler: bir kelime ancak açık dillerin hiçbiri tanımıyorsa hatalıdır.

1. Herhangi bir programda metni seç, **`Ctrl+C`'ye hızlıca iki kez bas** (Ctrl basılı kalabilir) ya da **`Ctrl+C`'yi
   yarım saniye basılı tut**: pencere seçili metinle açılır. Hatalı kelimeler kırmızı, tekrarlanan kelimeler ("the the") mavi dalgalı çizgiyle işaretlidir. Pencereye
   doğrudan da yazabilirsin; yazdıkça denetlenir.
2. Düzelt, sonra `Ctrl+Enter`: düzeltilmiş metin panoya kopyalanır ve geldiğin programa **geri yapıştırılır** (oradaki
   seçimin yerine geçer).

Başka yollar: metni kopyala, sonra Kamil → `spell` (ya da *Yazım denetimi*) + `Enter`; ya da `spell.hotkey` ile kendi
kısayolunu tanımla.

### `Ctrl+C,C`, basılı tutma ve terminaller

- `Ctrl+C` hiçbir zaman engellenmez: program her zamanki gibi kopyalar, Kamil yalnızca ikinci basışı fark eder.
  İkinci basış 0,4 sn içinde olmalı; arada başka bir tuşa basılırsa sayılmaz. `Ctrl+Shift+C` sayılmaz.
- **Terminallerde çalışmaz:** orada iki `Ctrl+C` çalışan programı durdurur (Windows Terminal'de ilki seçimi kopyalar,
  ikincisi programı keser). Konsol pencereleri (cmd, PowerShell, bash) ve Windows Terminal her zaman hariçtir; diğerleri
  `spell.gesture_exclude` listesindedir (exe adları: `mintty.exe` Git Bash, `ttermpro.exe` Tera Term, PuTTY, ConEmu,
  MobaXterm …). VS Code'un içindeki terminal ayırt edilemez: orada `Ctrl+C,C` pencereyi açar (program yine durur).
- **Terminal için kısayol:** `spell.hotkey: Ctrl+Alt+Space` gibi bir kısayol tanımla. Terminalde metni kopyala
  (seç + `Enter` / `Ctrl+Shift+C` / sağ tık), sonra kısayola bas: pencere panodaki metinle açılır. Kısayol her programda
  çalışır.
- **Basılı tutma:** `Ctrl+C`'yi yarım saniye basılı tutmak da açar; bu sürede klavyenin gönderdiği tekrarlar yutulur,
  metin bir kez kopyalanır. Terminallerde tekrarlar eskisi gibi programa gider.
- `spell.copy_gesture`: `both` (varsayılan: ikisi de), `double` (yalnızca iki kez basma), `hold` (yalnızca basılı
  tutma), `off` (kapalı).
- Panoya metin dışında bir şey kopyalandıysa (Gezgin'de dosya, resim) pencere açılmaz.
- Klavye kancasıyla yakalanır: **yönetici olarak çalışan bir program** öndeyken çalışmaz (bkz.
  [Açma kısayolu](#açma-kısayolu-altspace--winspace)).

| Tuş / fare | İşlev |
|---|---|
| Sağ tık, `Ctrl+.`, menü tuşu | Öneriler; altında *Her yerde düzelt*, *Sözlüğe ekle*, *Yoksay* |
| `Tab` | İmleç hatalı kelimedeyse ilk öneriyi uygular (alt çubukta `Tab → öneri` görünür) |
| `F8` / `Shift+F8` | Sonraki / önceki hata |
| `Ctrl+Shift+F` | Her hataya ilk öneriyi uygular (tek `Ctrl+Z` ile geri alınır) |
| `Ctrl+Enter` / `Ctrl+Shift+Enter` | Kopyala ve geri yapıştır / yalnızca kopyala |
| `Esc` | Kapat |

- **Anahtar kelime:** `spell.keywords` (varsayılan `['spell']`). Türkçe de istersen: `keywords: ['spell', 'yaz']`.
- **Diller:** üst çubuktaki çipler (ör. *English*, *Türkçe*) tıklanınca açılıp kapanır; seçim hatırlanır. Sunulan diller
  `spell.languages` ayarıdır (varsayılan `['en-US', 'tr-TR']`; `en-GB`, `de-DE` … eklenebilir); *Sözlüğe ekle* ilk dile yazar. Windows'ta yüklü olmayan bir
  dil "yüklü değil" yazar; tıklanınca Windows'un dil ayarları açılır (Ayarlar > Saat ve dil > Dil > dil ekle).
- **Sözlüğe ekle** kelimeyi Windows'un kişisel sözlüğüne yazar: Windows'un denetleyicisini kullanan diğer programlar da
  tanır. *Yoksay* yalnızca bu oturum için.
- Kod gibi görünenler işaretlenmez: rakam, `_`, `/`, `\`, `@`, `.` içerenler, `camelCase`, `CI` / `API` gibi kısaltmalar.
- İki dil birlikte denetlenince öbür dilde geçerli olan bir yazım hatası yakalanmaz ("önce" yerine "once"): gerekirse
  çiple tek dile geç.
- **Hızlı mod:** aramaya `spell recieved` (ya da kendi anahtar kelimenle `yaz degisiklik`) yazınca öneriler sonuç olarak çıkar, `Enter` kopyalar. Birden çok kelimede
  düzeltilmiş hali gelir.
- Geri yapıştırma `spell.paste_back: false` ile kapatılır (yalnızca kopyalar). Yönetici olarak çalışan bir programa
  Windows yapıştırmaya izin vermez: metin panoda kalır, bildirim söyler.
- *Kamil: Diagnostics* bu bilgisayarda yazım sözlüğü olan dilleri listeler.

## Kamil Console

`Alt+R` ile çalıştırılan programların çıktısı, Visual Studio build'lerinin **Build** bölmesi ve `console: hidden`
komutlar **Kamil Console** penceresinde sekme sekme toplanır. Açmak için: *Kamil: Console* veya **⚙** → *Konsol*.

- Her preset/hedef kendi sekmesinde (`SensorUI [x64-debug]` ve `SensorUI [x64-release]` yan yana). Aynı iş tekrar
  çalışınca biten sekmesi yeniden kullanılır.
- MSVC, GCC/Clang hataları ve Python traceback satırları renklidir; dosya satırına gidilebilir: proje VS'te açıksa
  **VS'te**, değilse **VS Code**'da açılır.
- Build başarısız olursa pencere kendiliğinden açılır ve ilk hata seçili gelir (`dev.console_on_build: on_error |
  always | never`).
- Klavyeden girdi okuyan programlar için `dev.run_in: console` eski davranışa (her çalıştırma kendi konsol
  penceresinde) döner.

| Tuş / fare | İşlev |
|---|---|
| `Ctrl+F` | Çıktıda ara: eşleşmeler işaretlenir, kaç satırda geçtiği yazar (büyük/küçük harf ve Türkçe karakter ayrımı yok) |
| `Enter` / `Shift+Enter`, `F3` / `Shift+F3` | Aramada sonraki / önceki satır; `Esc` aramayı kapatır |
| `F8` / `Shift+F8` | Sonraki / önceki hataya git ve dosyayı o satırda aç |
| Çift tıklama, `Enter` | Seçili satırdaki dosyayı aç |
| `F5`, *Run again* | Aynı çalıştırmayı / build'i tekrarla |
| *Stop* | Kamil'in başlattığı programı durdur (build sekmesinde VS işini iptal et) |
| `Ctrl+C` | Seçili satırları kopyala (seçim yoksa tümünü) |
| `Ctrl+A` | Tümünü seç |
| Tıklama, `Shift+tıklama`, `↑` `↓` (`Shift` ile) | Satır seç / seçimi genişlet |
| `PgUp` `PgDn` `Home` `End`, fare tekerleği | Kaydır (`End` en alta iner ve yeni çıktıyı takip eder) |
| `←` `→`, `Shift+tekerlek` | Uzun satırlarda yatay kaydır |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Sonraki / önceki sekme |
| `Ctrl+W`, orta tıklama, sekmedeki `✕` | Sekmeyi kapat (çalışan program varsa önce sorar) |
| `Esc` | Pencereyi gizle (sekmeler kaybolmaz) |

## Dosyalar ve script'ler

**Nereler aranır?** Hiç ayar yapmadan, bu sırayla:

| Yer | Kapatmak için |
|---|---|
| `search.folders`: ilk kurulumda Masaüstü ve Belgeler; `priority` kadar öne alınır | klasörü listeden çıkar |
| **PATH'teki programlar:** aynı addan birden çok varsa terminalin çalıştırdığı. Konsol programının penceresi çıktısı okunsun diye açık kalır (`scripts.keep_console_open`) | `apps.path_programs: false` |
| **Projelerinin dosyaları** (`dev.project_roots`, ör. GitHub klasörün): listede gördüğün her projenin bütün kaynak dosyaları. Yeni klonlanan ya da silinen depo birkaç saniyede fark edilir | `search.project_files: false` |
| **Kullanıcı klasörünün tamamı:** İndirilenler, OneDrive, kendi açtığın klasörler; `AppData` hariç | `search.user_folder: false` |

Klasörler izlenir: yeni, silinen ve yeniden adlandırılan dosyalar anında güncellenir (PATH ise açılışta, değiştiğinde ve
yarım saatte bir okunur). İndeks diske kaydedilir; Kamil açılır açılmaz arama yapılabilir.

**Dosya bunlarda yoksa: Bütün disklerde ara.** Hiç sonuç çıkmadığında ve *Dosyalar* filtresinde (`Ctrl+P`) listenin sonunda
bu satır vardır; `Enter` o anda bütün sabit diskleri tarar. *Dosyalar* filtresinde hiç sonuç yoksa kendiliğinden başlar.

- Sonuçlar geldikçe listenin sonuna eklenir. Yazdığın kelime adın içinde tek parça ya da en az üç harflik parçalar hâlinde
  geçmeli (`sensorconfig` → `sensor_config.h`); kelimelerden bazıları klasör adı da olabilir.
- Windows, Program Files, AppData, `node_modules` gibi `exclude_dirs` klasörleri ve adı `.` ile başlayanlar en sonda
  taranır. `.git` içine, ağ sürücülerine, USB belleklere ve Windows'un gizlediği kendi klasörlerine bakılmaz.
- Yalnız sen beklerken çalışır: pencere kapanınca ya da yazı değişince durur, arka planda disk taranmaz.
- Bulup açtığın dosyayı Kamil hatırlar, bir dahaki sefere hemen çıkar. Klasörünü kalıcı eklemek için `Ctrl+K` → *Bu
  klasördeki dosyaları da ara* (klasörde: *İçindeki dosyaları da ara*); ayar dosyasını açman gerekmez.

| Sınır | Değer | Ayar |
|---|---|---|
| Listelenen sonuç, *Tümü* | en iyi 50 | `search.max_results` (10–500) |
| Listelenen sonuç, *Dosyalar* filtresi | 500; başlıkta `500 / 1312` gibi toplam yazar | — |
| Bütün disklerde arama | ilk 1000 eşleşmede durur | — |
| Klasör derinliği | `search.folders`'ta `depth`; kullanıcı klasöründe 8, git deposunda ve projede 12 düzey | `depth` |
| İndeksteki dosya | 300.000; dolarsa önce build çıktıları, sonra kullanıcı klasörünün, sonra projelerin en derindeki dosyaları dışarıda kalır | `search.max_files` |

- **Build çıktıları en sonda:** `search.last_dirs` (varsayılan `out`, `build`, `bin`, `obj`, `dist`, `cmake-build-*`)
  klasörlerindeki dosyalar aranır ama diğer bütün sonuçlardan sonra çıkar; sık açtığın bir `.exe` yine yukarı gelir. Obj
  dosyaları ve `CMakeFiles` alınmaz. Adı listede olmayanlar içindekilerden tanınır: `CMakeCache.txt` olan her klasör
  (`build-debug` …) ve Visual Studio'nun `x64\Debug`'ı. Aynı adlar `exclude_dirs`'te de yazılıdır; iki listede de olan
  aranır. Hiç istemiyorsan `last_dirs: []`.
- **Hiç aranmayanlar:** `search.exclude_dirs` (`node_modules`, `__pycache__`, `venv`, `packages` …) ve adı `.` ile
  başlayan klasörler (projelerdeki `.github` ve `.vscode` hariç). `.gitignore`, `.clang-format` gibi dosyalar aranır.
- *Bütün disklerde ara* satırı seçiliyken alt çubukta o ana kadar **nerelerin arandığı** yazar.

```yaml
search:
  folders:
    - path: 'D:\tools\scripts'
      priority: 60
    - path: 'D:\src'
      priority: 20
      depth: 4
      include: ['*.py', '*.pyw', '*.bat', '*.ps1', '*.sh']   # boş: tüm dosyalar
```

| Dosya | `Enter` | `Alt+E` | `Alt+R` | `Ctrl+K` |
|---|---|---|---|---|
| `.bat` `.cmd` | `cmd` ile çalıştırır | düzenle | çalıştır | yönetici olarak, konum, bu klasörde terminal, yolu kopyala |
| `.ps1` | PowerShell (`-ExecutionPolicy Bypass`) ile çalıştırır | düzenle | çalıştır | 〃 |
| `.py` / `.pyw` | `py` / `pyw` (veya `scripts.python`) ile çalıştırır | düzenle | çalıştır | 〃 |
| `.sh` | Git for Windows `bash` ile çalıştırır | düzenle | çalıştır | 〃 |
| `.sln` / `.slnx` | Visual Studio'da açar; zaten açıksa o pencereyi öne getirir | düzenle | — | birlikte aç…, konum, yolu kopyala |
| diğer dosyalar | varsayılan uygulamayla açar | düzenle | — | birlikte aç…, konum, yolu kopyala |
| klasörler | Gezgin'de açar | — | — | VS Code, Visual Studio (Open Folder), klasördeki .sln'ler, terminal |

- `scripts.default_action: edit` → `Enter` düzenler, `Alt+R` çalıştırır.
- `scripts.editor`: `auto` (VS Code varsa o), `code`, `notepad`, `default`.
- `scripts.keep_console_open: false` → script bitince konsol kapanır.

### USB sürücüler

Takılı USB sürücüler (bellek, disk, kart okuyucu) klasör gibi sonuç olur; etiketiyle (`yedek`), markasıyla (`sandisk`) ya da `usb`
yazılınca bulunur.

- **Yeni taktıysan** Kamil'i aç: ilk satırda o durur, `Enter` klasörünü açar. `\` Kamil'in içinde gezer.
- **İşin bitince** `usb` + `Enter` güvenle çıkarır. Aynı yazı, yeni takılmış ve henüz açılmamış bir USB'de önce klasörü getirir.
- Fareyle: satır seçiliyken alt çubuktaki **Çıkar**; sağ tıkta (ya da `Ctrl+K`) terminalde aç, VS Code'da aç, yolu kopyala.

Çekilebilir olunca bir kart söyler. Üzerine hâlâ yazılıyorsa ya da bir program tutuyorsa kart onu da söyler, programın adıyla.
Birden fazla bölümü olan bir disk bütün bölümleriyle birlikte çıkar. Kamil'in izlediği klasörler (`search.folders`) çıkarmayı engellemez.

### Yer imleri (`search.bookmarks`)

Dosya araması adı `.` ile başlayan klasörlere girmez (`%USERPROFILE%\.conan`, `.vscode`, `.ssh` …) ve aynı adlı
klasörleri ayırt etmez (Conan önbelleği mi, projedeki `conan` klasörü mü?). Yer imi bir klasöre, dosyaya ya da
script'e **kendi verdiğin adı** verir; yol nerede olursa olsun aramada çıkar:

```yaml
search:
  bookmarks:
    - name: Conan cache
      path: '%USERPROFILE%\.conan'    # veya '~\.conan'
      keyword: conan                  # tam olarak "conan" yazınca en üstte
    - name: Flash device
      path: 'D:\tools\flash.py'        # script: Enter çalıştırır, Alt+E düzenler
    - path: '~\.conan\profiles'        # ad yoksa klasörün adı: "profiles"
```

- Yer imi, gösterdiği klasör / dosya / script / CMake projesi gibi davranır: `Enter`, `Alt+E`, `Alt+R` ve `Ctrl+K`
  eylemleri (VS Code, Visual Studio, terminal, yolu kopyala …) aynıdır.
- `keyword` tam yazılınca yer imi en üste çıkar, aynı adlı diğer sonuçlar altında kalır. Yer imi kendi adıyla
  (`cc` → *Conan cache*) ve dosya / klasör adıyla da (`.conan`, `flash.py`) bulunur.
- Yer imli bir dosya `search.folders` altında da olsa listede bir kez, yer iminin adıyla görünür; seçimlerden öğrenme
  ortaktır.
- `path` içinde `%ORTAM_DEĞİŞKENİ%` ve baştaki `~` (kullanıcı klasörün) kullanılabilir.
- Var olmayan yollar listelenmez; ayar kaydedilince balon hangilerinin bulunamadığını söyler, *Diagnostics* hepsini
  durumlarıyla gösterir. Ağ yolları (`\\sunucu\paylasim`) yavaş olabileceği için denetlenmez, her zaman listelenir.

## Dahili komutlar

Aramada yazarak bulunur (İngilizce veya Türkçe adıyla):

| Komut | İşlev |
|---|---|
| Kamil: Settings / *Ayarlar* | Launcher'ın içinde ayarlar sayfası; launcher'dayken `Ctrl+,` (bkz. [Ayarlar sayfası](#ayarlar-sayfası)) |
| Kamil: Notes / *Notlar* | Yapılacaklar ve bilgi notları; launcher'dayken `Ctrl+N` |
| Kamil: Edit settings.yaml / *settings.yaml'ı düzenle* | `settings.yaml`'ı düzenleyicide açar |
| Kamil: Open settings folder / *Ayar klasörünü aç* | Ayar, öğrenme ve önbellek dosyalarının klasörü |
| Kamil: Reload settings / *Ayarları yeniden yükle* | `settings.yaml`'ı yeniden okur (normalde kaydedince otomatik) |
| Kamil: Rescan / *Yeniden tara* | Uygulamaları, projeleri ve dosyaları yeniden tarar |
| Search inside files / *Dosyaların içinde ara* | Projelerin dosyalarında metin; kısaca `bul`, bir projede `Ctrl+F` (bkz. [yukarıda](#dosyaların-içinde-arama-ctrlf)) |
| Left out of searches / *Aramalarda hariç tutulanlar* | Ada göre ve dosya içinde aramada görünmeyenler; kısaca `hariç` |
| Find boards on the network / *Ağdaki kartları bul* | Kartların ve bilgisayarların IP'si; kısaca `ip tara` |
| Close a program / *Program kapat* | Çalışan programları listeler; kısaca `kill` (bkz. [Program kapatmak](#program-kapatmak-kill)) |
| This computer / *Bu bilgisayar* | Bilgisayarın özeti; kısaca `pc` |
| Plugged-in devices / *Takılı aygıtlar* | USB aygıtları ve COM portları; kısaca `aygıt`, `com` |
| Safely remove USB drive / *USB'yi güvenle çıkar* | Takılı tek USB'yi hemen çıkarır; birden fazlaysa hangisini (ya da hepsini) sorar (bkz. [USB sürücüler](#usb-sürücüler)) |
| Kamil: VS jobs / *VS işleri* | Çalışan ve sıradaki VS işleri; iptal |
| Kamil: Console / *Konsol* | Kamil Console'u açar |
| Kamil: Forget what was learned / *Öğrenilenleri sıfırla* | Sık kullanılanları ve arama tercihlerini siler |
| Kamil: Test VS connection / *VS bağlantısını test et* | VS kurulumları, açık örnekler, yönetici durumu, CMake komut adları raporu |
| Kamil: Install / Upgrade / *Kur / Güncelle* | Sadece Release build'de ve kurulu kopyadan yeniyse görünür, listenin en başında: bu build'i `%LOCALAPPDATA%\Programs\Kamil` klasörüne kopyalar ve oradan yeniden başlatır |
| Kamil: Diagnostics / *Tanılama* | Sürüm, kurulu kopya, bellek, klasörler, indeks, arama hızı, VS, çökme dökümleri raporu |
| Kamil: Help / *Yardım* | Her özellik için kısa sayfa ve kopyalanacak `settings.yaml` örnekleri (tarayıcıda, internetsiz) |
| Kamil: Settings examples / *Ayar örnekleri* | `settings.example.yaml`: her ayar açıklamasıyla, her sürümde güncel |
| Kamil: Open log / *Günlüğü aç* | `kamil.log` |
| Kamil: Quit / *Çıkış* | Kamil'i kapatır |

**⚙ menüsü** (arama kutusunun sağında; `↑` `↓` `Enter`, `Esc` kapatır): Notlar (`Ctrl+N`) · Ayarlar (`Ctrl+,`) · settings.yaml'ı düzenle ·
Kısayollar (`F1`) · Yardım sayfası · Konsol · Günlük · Yeniden tara · Kamil'den çık; en altta sürüm ve commit.

**Tray menüsü** (simgeye sağ tık) yalnız launcher'a ulaşılamadığında gerekenleri tutar: Kamil'i aç · VS işleri ve tümünü
iptal (iş varsa) · Ayarlar… · ayar sorunları (varsa) · Çıkış. Görev çubuğunun koyu/açık rengine uyar.

## Ayarlar

| Mod | Konum |
|---|---|
| Normal | `%APPDATA%\Kamil\settings.yaml` (önbellek ve günlük: `%LOCALAPPDATA%\Kamil\cache`) |
| Taşınabilir | `Kamil.exe` yanında `data\` klasörü veya `portable.txt` dosyası varsa her şey `data\` altında |

Dosya kaydedildiği anda uygulanır. Kendi `settings.yaml`'ın hiçbir zaman baştan yazılmaz (ayarlar sayfası yalnız değiştirdiğin
satıra dokunur); bu yüzden yeni sürümlerle gelen ayarlar ona kendiliğinden eklenmez: hepsi açıklamalarıyla `settings.example.yaml`'da (*Kamil: Ayar örnekleri*), özellik başına örnekler *Kamil: Yardım*'da.
Yeni bir sürüm ilk açıldığında bunu bir balon hatırlatır. Hatalı değer varsayılanına döner ve tray balonunda satır numarasıyla bildirilir;
YAML sözdizimi bozuksa önceki ayarlar korunur. Her ayarın açıklaması dosyanın içinde yazar. VS Code + YAML eklentisiyle
açarsan `schema\settings.json` sayesinde otomatik tamamlama ve hata gösterimi çalışır. Windows yollarını **tek
tırnakla** yaz: `'D:\src'`.

### Ayarlar sayfası

**⚙** → **Ayarlar**, `Ctrl+,` (launcher açıkken), *Kamil: Ayarlar* ya da tray menüsü → **Ayarlar…** ile launcher'ın içinde açılır. Solda
bölümler, sağda ayarlar, üstte arama: "renk", "terminal", "kısayol" yazınca ilgili ayarlar kalır (Türkçe ek
yumuşaması da bulunur: "renk" → "Vurgu rengi"). Varsayılandan farklı ayarların yanında mavi bir nokta durur. Seçili ayarın açıklaması sığmıyorsa satır uzar ve
açıklamanın tamamı alt satırlarda görünür.

| Tuş | İşlev |
|---|---|
| `↑` `↓`, `PgUp` `PgDn`, tekerlek | Ayarlarda gezin |
| `Tab` / `Shift+Tab` | Sonraki / önceki bölüm |
| `←` `→` | Seçili ayarı değiştir: aç/kapa, önceki/sonraki seçenek, sayıyı azalt/artır (`Shift` ile 10 adım) |
| `Enter` (arama boşken `Space` de) | Aç/kapa ya da sıradaki seçenek; sayı ve metinlerde değer yazma kutusu (`Enter` kaydeder, `Esc` vazgeçer) |
| `Ctrl+Z` | Sayfadaki son değişikliği geri alır (art arda basılırsa öncekileri de); geri alınan ayar seçili gelir. Alt satır neyin geri alınacağını gösterir. Sayfa kapanınca ya da settings.yaml başka yerde değişince geçmiş silinir |
| `Enter` kısayol satırında | **Yeni kısayola bas**: kutu basılı tuşları gösterir, ilk tam kombinasyon kaydedilir (Kamil'in kendi kısayolu da yakalanır, pencere kapanmaz). `Tab` yazarak girmeye geçer (Windows'un kendine ayırdığı `Win+…` kısayolları için), `Del` kısayolu kaldırır, `Esc` vazgeçer |
| `Enter` liste satırında | **Listeyi aç** (klasör, desen, dil listeleri): öğeler satırın altında açılır. `↑` `↓` öğe seçer, `Enter` seçili öğeyi düzenler, `Del` siler, `Ctrl+↑` `↓` taşır; en alttaki **Ekle** satırında ya da liste açıkken yazmaya başlamak yeni öğe ekler. Aynı öğe iki kez eklenmez. `Esc` listeyi kapatır |
| `Del` (arama boşken) | Seçili ayarı varsayılanına döndür (satır dosyadan silinir) |
| `Ctrl+O` | Seçili ayarı `settings.yaml`'da o satırda aç |
| `Esc` | Aramayı temizle; arama boşsa sonuçlara geri dön |

Fareyle de çalışır: anahtara, seçeneğe, `−` `+` düğmelerine ya da renge tıkla; liste öğesini tıklayınca seçilir,
bir daha tıklayınca düzenlenir, `×` siler, **Ekle** yeni öğe yazdırır. Nesne listeleri (komutlar, takma adlar, çalışma
alanları, uzak cihazlar, yer imleri) sayfada "N öğe" olarak görünür; `Enter` onları `settings.yaml`'da açar.

Değişiklik anında uygulanır ve `settings.yaml`'a hemen yazılır: yalnız o ayarın satırı değişir (yoksa bölümünün
altına eklenir), yorumların ve düzenin korunur. Bir liste değişince öğeleri `- öğe` satırları olarak yeniden yazılır
(tek satırlık `[a, b]` yazımı da bu biçime döner); listenin satırındaki yorum kalır, öğelerin arasındaki yorumlar gider. Geçersiz bir değer (ör. tanınmayan kısayol) yazılmaz, satırın
altında kırmızıyla nedeni görünür. Sayfanın bir oturumdaki ilk değişikliğinden önce dosyanın kopyası
`settings.yaml.bak` olarak alınır. Tek satırda süslü parantezle yazılmış bir bölümü (`general: {hotkey: ...}`)
sayfa değiştirmez; o zaman dosyada düzenlemen söylenir.

En çok kullanılanlar:

```yaml
general:
  language: auto            # auto | en | tr
  hotkey: Alt+Space         # Win+Space de olur
  start_with_windows: false
appearance:
  theme: auto               # auto | dark | light
  width: 750                # %100 ölçekte; önizleme açıkken +170
  max_rows: 8
  preview: false            # önizleme paneli açılışta açık (Ctrl+I)
search:
  folders: [...]            # yukarıda
  exclude_apps: ['*uninstall*', '*kaldır*']
  aliases:
    - alias: code
      target: Visual Studio Code
  clipboard_suggestion: true  # kopyalanan yol / konum ilk sonuç olur
  ignore: [third_party, '*.map', SensorBoard/Drivers]  # aramalarda hariç; Hariç menüsü de değiştirir
  gitignore: true           # dosya içinde ararken .gitignore'dakilere ve derleme klasörlerine bakma
  bookmarks:                # yukarıda (Yer imleri)
    - { name: Conan cache, path: '~\.conan', keyword: conan }
dev:
  default_vs: vs2026        # vs2026 | vs2022
  devenv_path: ''           # boş: otomatik (vswhere / standart klasörler)
  project_roots: ['D:\src', 'D:\work']
  repo_action: vs           # projede Enter: vs | code | explorer | terminal
  terminal: wt              # wt | cmd | powershell | git-bash
  default_args: '--port {com} --baud 115200'
  build_before_debug: true
  run_in: kamil             # kamil (Console sekmesi) | console (ayrı pencere)
  console_on_build: on_error
  conan: true               # Conan paketleri aramada
  conan_home: ''            # boş: %CONAN_USER_HOME%\.conan, yoksa %USERPROFILE%\.conan
  vs_wait_seconds: 90
commands: [...]             # yukarıda
workspaces: [...]           # yukarıda (Çalışma alanları)
spell:
  keywords: ['spell']       # yazım denetimini açan kelime(ler), ör. ['spell', 'yaz']
  languages: ['en-US', 'tr-TR']   # yazım denetimi dilleri
  paste_back: true          # Ctrl+Enter geri yapıştırır
  copy_gesture: both        # Ctrl+C,C ya da Ctrl+C basılı tut | double | hold | off
  gesture_exclude: ['WindowsTerminal.exe', 'mintty.exe', 'ttermpro.exe', ...]  # terminaller
  hotkey: ''                # ör. Ctrl+Alt+Space: panodaki metinle açar (terminallerde de)
```

## Sorun giderme

| Sorun | Ne yapmalı |
|---|---|
| Kısayol çalışmıyor | Tray balonu "kullanılıyor" dediyse başka kısayol seç. `Win+…` kısayolları yönetici olarak çalışan bir pencere öndeyken çalışmaz. *Kamil: Diagnostics* kısayolun kayıtlı olup olmadığını gösterir. |
| VS'e gönderilen komut olmuyor | *Kamil: VS jobs* işin neyi beklediğini gösterir; takılan işi oradan iptal et. *Kamil: Test VS connection* raporu ve `kamil.log` ayrıntıyı verir. |
| "Visual Studio … yönetici olarak çalışıyor" | Normal çalışan Kamil, yönetici olarak açılmış VS'i yönetemez (Windows kısıtı). VS'i normal aç ya da Kamil'i de yönetici olarak çalıştır. |
| "Visual Studio bulunamadı" / *Open in Visual Studio* uyarı veriyor | `dev.devenv_path` ile `devenv.exe` yolunu ver. |
| Dosya / script aramada çıkmıyor | `Ctrl+P` ile *Dosyalar*'ı seç: sonuç yoksa bütün diskler taranır. Yine yoksa adı kontrol et; ağ sürücüsü ve USB bellek taranmaz (ağdaki klasörü `search.folders`'a ekle). Hep çıksın diyorsan `Ctrl+K` → *Bu klasördeki dosyaları da ara*. `exclude_dirs` ve `include` ayarlarına da bak |
| Program çıktısı geç geliyor / Türkçe karakterler bozuk | Python'a `PYTHONUNBUFFERED` verilir; diğer programlar çıktıyı kendileri tamponluyor olabilir. Kodlama UTF-8 veya OEM olarak otomatik seçilir. |
| Kamil kapandı | Bir sonraki açılışta balon çıkar; döküm (`crash-*.dmp`) önbellek klasöründedir. *Diagnostics* raporuyla birlikte gönder. |

Kamil'in dosyaları:

| Dosya | Yer | İçerik |
|---|---|---|
| `settings.yaml`, `schema\settings.json` | ayar klasörü | Ayarlar ve editör şeması |
| `usage.tsv`, `projects.tsv`, `last-project.txt` | ayar klasörü | Öğrenme, proje seçimleri, son proje |
| `kamil.log` | önbellek klasörü | Günlük (VS adımları, taramalar, hatalar) |
| `diagnostics.txt`, `vs-connection-report.txt` | önbellek klasörü | Son tanılama raporları |
| `files.bin`, `apps.tsv`, `console-window.txt` | önbellek klasörü | Dosya indeksi, uygulama listesi, konsol penceresi konumu |
| `crash-*.dmp` | önbellek klasörü | Çökme dökümleri (en yeni 5) |

## Geliştirme

### Derleme (Visual Studio 2026)

1. Visual Studio 2026'da **File → Open → Folder** ile repo klasörünü aç.
2. Üst çubuktan preset seç: `x64 Release` (veya `x64 Debug`).
3. **Build → Build All**. Çıktı: `out\build\x64-release\Kamil.exe`

Komut satırından (Developer PowerShell for VS 2026):

```powershell
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release        # çekirdek birim testleri
```

Tek bir `Kamil.exe` üretilir (statik CRT). VS2022 ile de derlenmesi beklenir ama hedef VS2026'dır.

Linux'ta çekirdek testleri, arama hızı ölçümü ve Windows kaynaklarının MinGW ile derleme denetimi yapılabilir:

```sh
cmake --preset linux-tests && cmake --build --preset linux-tests && ctest --preset linux-tests
out/build/linux-tests/kamil_bench          # tuş başı arama süresi (Release derlemesiyle anlamlı)
cmake --preset mingw-check && cmake --build --preset mingw-check
```

### Sürümler ve kurulum

Sürüm, en yakın `vX.Y.Z` git tag'inden gelir; dördüncü sayı o tag'den sonraki commit sayısıdır
(`cmake/version.cmake`). `v2.0.0`'dan 3 commit sonra derlenen exe **2.0.0.3** olur. Sürüm exe'nin özelliklerinde
(Explorer → Özellikler → Ayrıntılar), **Kamil: Tanılama** raporunda ve Yardım sayfasında görünür.

| Tag | İçerik |
|---|---|
| `v1.0.0` | İlk günlük kullanım sürümü: Win+Space, kullanım kılavuzu |
| `v1.1.0` | Visual Studio entegrasyonu: preset seçimi, build, `.sln` açma |
| `v1.2.0` | Yer imleri, klasörde gezinme, Conan, git eylemleri, ikonlar |
| `v1.3.0` | Yazım denetimi, Kamil: Yardım |
| `v2.0.0` | UI v2 |
| `v2.1.0` | Ayarlar sayfası (kısayol yakalama, Ctrl+Z, listeler), ⚙ menüsü, Kamil'in kendi bildirim kartları, uzak bağlantılar, Ctrl+C ile yazım denetimi, yeni ikon, hareketler |
| `v2.2.0` | Dosya araması (projeler, kullanıcı klasörü, bütün diskler), PATH programları, TeamViewer şifreleri ve `tw` listesi, hesap ve hata kodları, konsolda arama |

Yeni sürüm: `git tag -a v2.2.0 -m "..."` ve `git push origin v2.2.0`. Ara commit'ler için tag gerekmez.
Tag push'lanınca `.github/workflows/release.yml` exe'yi MSVC ile derler, testleri çalıştırır, exe'nin sürümünün
tag ile aynı olduğunu (`2.2.0.0`) denetler ve **Kamil 2.2.0** adlı bir GitHub Release açar: `Kamil.exe`,
`Kamil-2.2.0-x64.zip` ve `SHA256SUMS.txt`. Tag'in mesajı sürüm notu olur. Var olan bir tag'i (ör. `v2.1.0`)
yayımlamak ya da release'ini yeniden derlemek için: Actions → **release** → *Run workflow* → tag.

**Gitea'da:** Aynı iş `.gitea/workflows/release.yml` ile kendi Windows runner'ında yapılır. Gitea'ya `vX.Y.Z` tag'i
push'lanınca aynı dosyalarla bir Gitea release'i açılır (Actions → **release** → *Run workflow* de çalışır).
Runner makinesinde gerekenler:

- Git ve Visual Studio 2022/2026 ya da Build Tools: *Desktop development with C++* ve *C++ CMake tools for Windows*.
- `act_runner`, host modunda ve `windows` etiketiyle kayıtlı:
  `act_runner register --instance https://gitea.sirket --token <runner token> --name kamil-win --labels windows:host`,
  ardından `act_runner daemon` (ya da servis olarak).
- Repoda (ya da organizasyonda) Actions açık olmalı.

Workflow hiçbir action indirmez, runner'ın internete ihtiyacı yoktur. Adımlar `cmd` ile çalışır, PowerShell'in
execution policy'si kısıtlı olsa da sorun çıkmaz. İşin kendi token'ı release açamıyorsa repoya yazma izni olan bir
token'ı `RELEASE_TOKEN` secret'ı olarak ekle. Derleme `tools\ci\build-msvc.cmd` ile yapılır; bu dosya herhangi bir
komut isteminden de çalışır (Developer Command Prompt gerekmez). Gitea, `.gitea/workflows` varken `.github/workflows`'u
okumaz; GitHub da `.gitea`'yı okumaz.

**Başka bir bilgisayarda (internetsiz) derlerken** tag'leri de getir: `git pull --tags` ya da `git fetch --tags`.
Sadece yerel git okunur, ağ gerekmez. Tag bulunamazsa (tag'siz ya da sığ klon, `.git` yok) CMake uyarı verir
ve sürüm `cmake/version.cmake` içindeki `KAMIL_FALLBACK_VERSION` olur. Commit, pull ya da yeni tag'den sonra
CMake kendiliğinden yeniden yapılandırılır, sürüm geride kalmaz.

**Kurulum:** Kamil'in kurulu kopyası `%LOCALAPPDATA%\Programs\Kamil\Kamil.exe` konumundadır. Bu, Windows'un
kullanıcı başına kurulan programlar için ayırdığı klasördür (yönetici izni gerekmez); ayarlar yine
`%APPDATA%\Kamil` altında kalır. `out\build\x64-release\Kamil.exe` ya da başka bir yerdeki bir **Release**
build çalıştırıldığında, kurulu kopya yoksa ya da daha eskiyse listenin en başında **Kamil: Kur** / **Kamil:
Güncelle (2.0.0.1 → 2.0.0.3)** görünür. Enter:

1. exe'yi kurulum klasörüne kopyalar (önce `Kamil.exe.new`, sonra yerine taşır; yarım kopya kalmaz),
2. Başlat menüsüne *Kamil* kısayolu ekler,
3. `general.start_with_windows` açıksa Windows açılışını kurulu kopyaya yönlendirir,
4. bu build'i kapatıp kurulu kopyayı başlatır ("Kamil 2.0.0.3 kuruldu" balonu).

**Eski bir Kamil çalışırken** daha yeni bir `Kamil.exe` açılırsa (ör. release'ten indirilen) *Kamil 2.2.0 çalışıyor. 2.2.1
sürümüne güncellensin mi?* diye sorar; **Evet** eskisini kapatır, yenisini kurar ve başlatır. 2.2.0 ve öncesi bunu
sormaz, eskisinin penceresini açar: o sürümlere geçerken önce tepsi simgesinden *Çıkış* yap.

Debug build'ler ve portable mod (exe'nin yanında `data` klasörü) kurulum önermez. Kurulu bir kopya varken
**Windows ile başlat** her zaman ona işaret eder; build klasöründen çalıştırılan bir Kamil bu kaydı kendine
çevirmez. Kayıt, Görev Zamanlayıcı'da oturum açılınca çalışan bir görevdir (*Kamil (kullanıcı adı)*, yönetici izni istemez):
Windows `Run` kaydındaki programları masaüstü oturana kadar bekletir, görevi bekletmez. Bu yüzden Görev Yöneticisi'nin
*Başlangıç* listesinde görünmez; Kamil'in ayarından kapatılır. Görev oluşturulamayan bir bilgisayarda `Run` kaydı kullanılır.

### Proje yapısı

```
src/core/       platform bağımsız çekirdek (bulanık arama, ayarlar, öğrenme, CMake, konsol tamponu) — birim testli
src/platform/   Win32: tray, ikonlar, klasör izleme, klavye kancası, süreçler, VS köprüsü (COM/DTE), çökme dökümü
src/providers/  sonuç kaynakları (uygulamalar, git depoları)
src/ui/         arama penceresi ve Kamil Console (Direct2D)
src/app/        uygulama: ayarların uygulanması, projeler, dosyalar, komutlar, konsol, tanılama
tests/          birim testleri + kamil_bench
tools/          vs-probe.ps1: VS2022/2026 DTE (COM) yeteneklerini ölçer; gen_fluent_icons.py: src/ui/fluent_icons.h;
                gen_icon.py: res/kamil-icon*.png'den res/kamil.ico ve res/kamil-light.ico
third_party/    rapidyaml (MIT); fluentui-system-icons (MIT, eylem ikonlarının path verisi)
```
