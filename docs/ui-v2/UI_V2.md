# Kamil UI v2 — tasarım notu

> Durum: **tasarım / prototip** · Branch: `ui-v2` · Prototip: [`prototype.html`](prototype.html) (tek dosya, internetsiz; Windows'ta Edge ile açılır)
>
> Kod henüz değişmedi. Bu belge prototipte denenen düzeni ve Direct2D çizimine (`src/ui/launcher_window.cpp`) aktarma planını tutar.

## Amaç

Kamil'in mevcut düzenini (arama kutusu, liste, alt bilgi çubuğu, Ctrl+K eylem paneli) koruyarak:

- seçili öğe hakkında daha çok bilgiyi **yeni tuş öğrenmeden** göstermek (önizleme, bağlam ipuçları),
- kısayolları **keşfedilebilir** yapmak (Alt basılı tutma, F1 sayfası, takma ad çipi),
- eylem paneli açıkken **neyin eylemine bakıldığını kaybetmemek**.

Öncelikler değişmedi: Windows 10 22H2 / 11, tamamen offline, tek `Kamil.exe`, H1 (< 15 ms açılış) ve H9 (build→debug ≤ 3 tuş).

Raycast v2'nin düzeni örnek alındı (aynısı değil). Ölçüler Raycast'in kendi arayüz dosyalarından, sadece okunarak çıkarıldı. Bu dosyalar bu Mac'teki kurulumda bulunuyor. Raycast'in hiçbir ayarı değiştirilmedi. Raycast'te olup Kamil'e alınmayanlar: AI / "Pro" rozetleri (offline hedefle çelişir) ve alt çubuğun tamamen kaldırılması (git dalı, preset, çalışan iş bilgisi kaybolurdu).

## Değişiklikler (v1 → v2)

| # | Ne | v1 | v2 |
|---|---|---|---|
| 1 | **Önizleme paneli** | yok | `Ctrl+I` ile açılır/kapanır; pencere 920'ye genişler, solda liste (340), sağda ayrıntı |
| 2 | **Tür filtresi** | sadece anahtar kelimeler (`f`, `conan`…) | başlığın sağında düğme: Tümü / Uygulama / Proje / Dosya / Klasör / Komut; `Ctrl+P` sıradaki, `Ctrl+Shift+P` önceki |
| 3 | **Alt çubuk** | solda bağlam, sağda tuş ipuçları (Alt+B Build, Alt+D Debug, Ctrl+K Diğer) | solda bağlam kalır; sağda **birincil eylem + Eylemler** tek bir hap içinde ("Visual Studio'da aç ↵ │ Eylemler Ctrl K") |
| 4 | **Alt harfleri** | alt çubukta sürekli | `Alt` basılı tutulunca alt çubukta o öğenin tüm Alt harfleri (Configure, Build, Debug, Çalıştır) tıklanabilir olarak çıkar; normalde bağlamın sonunda "Alt kısayollar" ipucu |
| 5 | **Alt+1…9** | her satırda sürekli | sadece `Alt` basılıyken, tür etiketinin yerinde |
| 6 | **Eylem paneli** (`Ctrl+K`) | listeyi değiştirir | sonuçların üstünde yüzen panel (360 genişlik); ayırıcılı bölümler; her tuş ayrı kutuda; arama alanı altta; önizleme açıkken solda, kapalıyken sağda |
| 7 | **Satır** | başlık üstte, alt başlık altta; sağda `Alt+n` | başlık + alt başlık tek satırda; sağda etiketler (dal, değişiklik, preset), **takma ad çipi**, öğe türü |
| 8 | **Seçim** | vurgu renginde %26 dolgu, köşe 6 | nötr %10 ön plan dolgusu, köşe 8; vurgu rengi eşleşen harflerde kalır |
| 9 | **Bölüm başlıkları** | yok | boş aramada "Sık kullanılanlar" (review sonrası; ilk adı "Muhtemelen şimdi"di) / "Son kullanılanlar"; aramada başlık yok; "Sonuçlar" + sayı yalnız dönüşüm kartının altında ya da tür filtresi açıkken (öğrenen sıralama bozulmaz) |
| 10 | **Başlık ipucu** | yok | seçime göre "Tamamla Tab" ya da "Göz at \" (ilk adı "İçine gir"di; argo çağrıştırdığı için değişti); alt çubuktakiler gibi tıklanabilir |
| 11 | **Kapsam çipi** | yok | klasörde gezinirken / girdi isterken başlıkta çip + solda geri oku |
| 12 | **F1 kısayol sayfası** | yok | seçili öğenin kısayolları en üstte, sonra Genel / Gezinme / Görünüm |
| 13 | **Bildirim** | tray balonu | "Yol kopyalandı" gibi kısa sonuçlar alt çubukta 2 sn |
| 14 | **Arka plan işi** | yok | başlığın altında 1 px kayan çizgi (git status, Everything) |
| 15 | **Liste sonu** | kesik | aşağıda sonuç varsa alt kenar solar |

### Yeni kısayollar

Mevcut kısayolların hiçbiri değişmez. Eklenenler (hepsi Kamil'de boşta):

| Tuş | İşlev | Not |
|---|---|---|
| `Ctrl+I` | Önizlemeyi aç/kapa | "info"; tercih kalıcı (`appearance.preview`) |
| `Ctrl+P` / `Ctrl+Shift+P` | Tür filtresi: sıradaki / önceki | Raycast'te açılır seçicinin tuşu da `⌘P`. `Ctrl+T` tarayıcıda denenemediği için prototipte bu seçildi |
| `F1` | Kısayol sayfası | `Esc` ile geri |
| `Ctrl+,` | Ayarlar sayfası | VS Code ve çoğu uygulamadaki tuş; `Esc` ile geri |
| `Alt` (basılı) | Satır numaraları + öğenin Alt harfleri | bırakınca kaybolur |

Tür filtresi pencere her açıldığında **Tümü**'ne döner (aksi halde "neden bulamıyorum" durumu olur). Kullanıcının `commands:` altında aynı tuşa bağladığı bir komut varsa, bugün olduğu gibi o önce çalışır.

## Ölçüler (DIP, %100 ölçek)

| Öğe | Değer |
|---|---|
| Pencere genişliği | 750 (önizleme açıkken 920); `appearance.width` ayarı v2'de varsayılan 750 |
| Pencere köşesi | 10 (Win11'de DWM köşesi) |
| Başlık (arama) | 60 yükseklik, yazı 20, sol ikon 22 |
| Bölüm başlığı | 32 yükseklik, yazı 12.5 normal kalınlık, ikincil renk |
| Satır | 44 yükseklik, yanlardan 8 boşluk, köşe 8, ikon 24, başlık 14 yarı kalın, yol 12,5 (%50 koyu / %55 açık); etiket veya takma ad varsa tür yazısı (Proje, Dosya…) gösterilmez |
| Etiket / takma ad çipi | 20 yükseklik, köşe 4–5, yazı 12; etiket çerçevesiz, %6 (açıkta %5) dolgu |
| Tuş kutusu | 20 yükseklik, en az 20 genişlik, köşe 4, kenar %20 ön plan, yazı 11 yarı kalın |
| Alt çubuk | 44 yükseklik; hap: iç boşluk 2, düğme 30 yükseklik, köşe 7–9; solda 16 uygulama ikonu (koyuda arduvaz, açıkta buz mavisi) |
| Eylem bölmesi (`Ctrl+K`) | pencerenin sağı, arama kutusundan alt çubuğa; önizleme kapalıyken 465 (pencerenin %62'si, en çok 480), açıkken önizlemenin yeri (579). Üstte 42 süzme alanı, satır 34, ikon 18, bölümler arası çizgi iki yandan 16 içeride |
| Önizleme | liste sütunu 340; sağ panel iç boşluk 14/16; kod önizleme 12 px Cascadia Mono / Consolas, en fazla 190 yükseklik, altta solma; proje durum şeridi: köşe 8, solda 3 px durum rengi (başarı yeşil, hata kırmızı, sürüyor vurgu), %10 (açıkta %8) aynı renk dolgu, başlık 13 yarı kalın, özet 12,5, ilk hata Cascadia Mono tek satır |

Renkler (koyu / açık): yüzey `#1F1F1F` / `#F9F9F9`; ikincil metin %62 / %64; üçüncül %40 / %44; ayırıcı %10; seçim %10; üzerine gelme %5. Vurgu rengi `appearance.accent` (varsayılan Windows vurgusu) sadece eşleşen harflerde, etkin filtre düğmesinde ve birincil eylemde (alt çubuktaki `Enter` düğmesi: koyuda %14, açıkta %10 vurgu dolgusu ve eşleşme renginde yazı; bildirim kartının ilk düğmesi).

Uygulama ikonu (`res/kamil-icon.png`, `res/kamil-icon-light.png`; `.ico`'ları `tools/gen_icon.py` üretir): arduvaz tuş gövdesi, mavi kenar, beyaz çift ok; exe, pencere başlıkları, Alt+Tab ve koyu görev çubuğundaki tray bunu kullanır. Açık görev çubuğunda tray ve açık temada alt çubuk aynı ikonun buz mavisi sürümünü (açık gövde, mavi oklar) kullanır; Windows modu değişince tray ikonu kendiliğinden değişir.

Bildirim kartı (`src/ui/toast_window.cpp`): 344 genişlik, sağ alt köşe, 12 kenar boşluğu, kartlar arası 8; solda 3 px durum şeridi, 24 px rozet (başarı yeşil, hata kırmızı, uyarı turuncu, bilgi vurgu); başlık 14 yarı kalın tek satır, metin 12,5 en fazla 3 satır, kod kutusu Cascadia Mono 12 en fazla 4 satır; düğme 28 yükseklik, köşe 5. Birincil düğme koyuda %24 vurgu dolgusu + vurgu kenarı, açıkta düz vurgu + beyaz yazı. ARSS kartı (pencere başlığı "ARSS Notification") aynı köşedeyse kartlar onun 8 üstünden dizilir; ARSS kartı gelince, kayınca ya da kapanınca yaşam sayacı tikinde (200 ms) yeniden dizilir.

Hareket (`appearance.animations` ve Windows'un *Animasyon efektleri* ayarı açıkken; hepsi ease-out kübik): pencere açılışı 90 ms solma + 6 DIP iniş; seçim kutusu 110 ms kayar (6 satırdan uzun atlamalarda, ör. başa sarma veya Page Down, kaymadan yerine geçer); `Ctrl+K` bölmesi 150 ms'de belirip sağdan 12 DIP kayar, seçili satır dışındaki sonuçlar yüzey renginin %45'i (açıkta %40) kadar örtülür; bildirim kartı 220 ms'de sağdan 24 DIP kayarak gelir, 140 ms'de doğrusal solup 12 DIP sağa kayarak gider, diğer kartlar 200 ms'de yeni yerine kayar.

Ayarlar sayfası (`src/ui/launcher_settings.cpp`): arama kutusunun altında solda 184 genişlik bölüm listesi (MDL2 simge + ad; seçili bölümde 3 px vurgu çubuğu ve kayan hap; aramada eşleşme sayısı rozeti), sağda 54 yükseklik ayar satırları ve 36 yükseklik bölüm başlıkları, altta 44 yükseklik şerit (`anahtar · varsayılan`, **Varsayılana dön** `Del`). Seçili satırın açıklaması sığmıyorsa en çok 5 satıra sarılır ve satır 200 ms'de uzar (alttakiler birlikte kayar, gerekirse liste satırı gösterecek kadar kayar); bırakılan satır kırpılarak eski yüksekliğine döner. Kayan yazı seçilmedi: okunması zor. Görünür alan sabit: 7 satır + 1,5 başlık, ekrana sığmazsa küçülür; pencere Yardım gibi yukarı kayar. Kontroller: anahtar 40×20 (vurgu dolgusu, düğme kayar ve büyür), seçenekler kayan haplı bölmeli kontrol (330'dan genişse `‹ ad ›` döndürücü), sayı `− değer +` (sınırda soluk), renk "Oto" + 20 px örnekler, metin kutusu (kısayollar tuş kapakları olarak; `Enter` ile tuş yakalama: kutunun vurgu kenarı 1,1 s'de nefes alır, basılı Ctrl/Alt/Shift/Win kapak olarak görünür, App kendi `WM_HOTKEY`'lerini sayfaya iletir). `Ctrl+Z` sayfanın son değişikliğini geri alır: App her yazımdan önceki settings.yaml metnini saklar (en çok 20), geri almada o metin aynı yoldan yazılır. Metin listeleri (`StringList`/`PathList`/`GlobList`) satırda "N öğe ⌄" kutusu; açılınca satır öğeler kadar uzar (öğe satırı 34, kutu 30, sağda `×`; seçili öğede 1 px vurgu kenarı, düzenlenirken 1,5 px), ok 170 ms'de döner, en altta `+ Ekle`. Liste `core/settings_writer` `set_yaml_list` ile blok liste olarak yazılır. Hareketler: anahtar 170 ms, hap ve bölüm hapı 210 ms, değer kayması 170 ms (sayılar dikey; döndürücüde eski ad yolun yarısında kaybolur, yenisi sonra gelir, üst üste binmez), kaydırma 230 ms, satır uzaması 200 ms, sayfa açılışı 190 ms solma + 12 DIP. Değer tuşa basıldığı anda ekranda değişir; App reddederse eski değer geri kayar ve satırda kırmızı neden çıkar.

Pencere yüksekliği içerikle değişmeye devam eder; **eylem paneli, tür menüsü veya ⚙ menüsü açıkken pencere en az onları sığdıracak kadar uzar** (`panel_h_ = max(içerik, başlık + panel + alt çubuk)`). Prototipte ilk denemede kısa listede panel pencereden taşıyordu.

Eylem bölmesi (2026-12-28, sahibin geri bildirimi: "yerini ve boyutunu özellikle Ctrl+I açıkken beğenmiyorum"): yüzen
panel önizleme açıkken 324'e sıkışıp sol listenin üstüne biniyor, seçili satırı ortasından kesiyor, sağdaki geniş alan ise
boş duruyordu. Artık her zaman sağ bölme:

- Önizleme açıkken ayrıntıların yerine geçer; öğenin adı bölmenin başında aynı yerde kalır, yalnız altı değişir. `Esc`
  ayrıntıları geri getirir.
- Kapalıyken liste solda daralır (adlar yerinden oynamaz, etiketler gizlenir), seçili satır tam görünür. Adı solda görünmeyen
  bir öğenin (ör. tray'den açılan VS işleri) başlığı bölmenin üstünde yazar.
- Yükseklik bütün eylemlere göre bir kez hesaplanır: süzerken pencere zıplamaz, az eylemi olan öğede pencere büyümez.
- Süzme alanı üstte; yazılan ile ilk sonuç yan yana. Seçim listeleri (preset, dal, COM port, VS işleri) de aynı bölmede.
- Notlar sayfasında sekmelerin altında açılır; pencere orada da bütün eylemler sığacak kadar aşağı uzar, liste yerinden oynamaz.

⚙ menüsü (2026-12-10): arama kutusunun en sağında tür düğmesiyle aynı çerçeveli 30×30 düğme (MDL2 E713; üstüne gelince ya da açıkken dolgu), tür düğmesi onun soluna geçer. Menü tür menüsünün aynısı: yükseltilmiş panel, 250 genişlik, 32 satır, ince ayırıcılar, sağda tuş kapakları (Ayarlar `Ctrl ,`, Kısayollar `F1`); fare ve oklar tek vurguyu paylaşır; en altta tam genişlik çizginin altında soluk sürüm satırı (`Kamil 2.0.0.36 (978a872)`, tıklanmaz). Alt çubuktaki preset simgesi ⚙ yerine ⚒ oldu (⚙ artık bu menü). İçerik eskiden tray menüsündeydi; tray menüsü Kamil'i aç / Ayarlar… / Çıkış'a (ve varsa VS işleri, ayar sorunları) indi ve görev çubuğunun rengine göre koyu/açık çizilir (uxtheme'in adsız `SetPreferredAppMode`/`FlushMenuThemes` dışa aktarımları).

## Direct2D'ye aktarım planı

Hepsi `src/ui/launcher_window.{h,cpp}` içinde; `Renderer` değişmez. Sıra:

1. **Ölçüler ve renkler**: `layout()` (başlık 60, satır 44, alt çubuk 44, bölüm başlığı), `update_palette()` (nötr seçim, yeni opaklıklar), `draw_row()` (tek satır başlık+alt başlık, sağda etiket/tür). `Item`'e `kind` zaten var; tür etiketi oradan.
2. **Bölüm başlıkları**: `Hit` listesine çizim tarafında araya giren başlık satırları (seçilemez); `row_at()` ve kaydırma hesapları satır yerine y ofsetine geçer.
3. **Alt çubuk hapı + Alt basılı durumu**: `Footer` yapısına `primary` (etiket) ve `quick` (Alt harfleri) ayrı alanlar; `WM_KEYDOWN/UP VK_MENU` ile `alt_held_`.
4. **Yüzen eylem paneli**: `Mode::Actions` artık ana listeyi değiştirmez; ayrı `action_hits_`, ayrı arama metni (`LineEdit`), panel dikdörtgeni ve kendi `row_at`'ı. En büyük iş bu.
5. **Tür filtresi**: `App::query_changed` içinde `ItemKind` süzgeci; başlıkta düğme + açılır menü.
6. **Önizleme**: `Callbacks::preview(const Item&) -> Preview` (başlık, alt başlık, `{anahtar, değer, renk}` satırları, opsiyonel metin bloğu, opsiyonel liste). Dosya içeriği **arka planda**, ilk ~4 KB, sadece metin dosyaları; UI thread'i asla diske/ağa beklemez (§3.2 kural 8). Proje satırları zaten var olan `repo_context()` / `project_context()` verisinden.
7. **F1 sayfası**: `Mode::Help`; içerik `help.cpp`'deki kısayol listesinden (tek kaynak).

Her adım ayrı commit. Ayrı bir v1/v2 ayarı yok: eski görünüm `master`'da duruyor, v2 bu branch'te onun yerini alır.

Dikkat edilecekler:
- `show_list()` sadece Ctrl+K için değil; preset, hedef, COM port, git dalı ve VS işleri seçim listeleri de onu kullanıyor. Yüzen panel bunları da taşır (satırda alt başlık da gösterilebilmeli).
- Panel açıkken `App` öğe listesini (`items_`) yeniden kurabilir. Panelin arkasında görünen sonuç satırları işaretçi (`Hit::item`) olarak değil, **kopya** olarak tutulmalı.
- `Mode::Input` (prompt) başlıktaki arama kutusunda kalır; kapsam çipi + geri oku eklenir.

**Test**: bu Mac'te Kamil çalıştırılamaz (Win32/Direct2D). Burada: prototip + taşınabilir çekirdek testleri. Windows PC'de: `cmake --preset x64-debug` ile derleme ve gerçek görünüm. GitHub Actions her push'ta `Kamil-x64-release` üretir.

## Sonraki adım: dönüşümler (uygulandı: `src/core/units.cpp`, kart `LauncherWindow::draw_card`)

Para birimi **yok** (offline, kur verisi gerekir). Arama kutusuna yazılan ifade tanınınca listenin başında büyük bir dönüşüm kartı çıkar (prototipte "Dönüşüm" senaryosu); `Enter` sonucu kopyalar, önizlemede tüm karşılıklar listelenir.

**Yer**: `src/core/units.{h,cpp}` — saf C++, Windows'a bağımlı değil, Linux CI'da birim testli. Arama motoruna bir sağlayıcı olarak eklenir.

### Birimler

| Grup | Birimler (yazılış) | Katsayı (tam tanımlı olanlar kesin) |
|---|---|---|
| Hız | `kt` / `knot`, `km/h` / `kmh`, `m/s`, `mph`, `ft/min` / `fpm` | 1 kt = 1.852 km/h = 1852/3600 m/s; 1 mph = 1.609344 km/h; 1 fpm = 0.00508 m/s |
| Mesafe | `nm` / `NM`, `km`, `m`, `mi`, `ft` | 1 NM = 1852 m; 1 mi = 1609.344 m; 1 ft = 0.3048 m |
| İrtifa | `ft`, `m`, `FL` | FL = ft / 100 |
| Açı | `deg` / `°`, `rad`, `mrad` | rad = deg × π / 180 |
| Basınç | `hPa` / `mbar`, `inHg`, `kPa` | 1 inHg = 33.8639 hPa |
| Sıcaklık | `C` / `°C`, `F` / `°F`, `K` | °F = °C × 9/5 + 32; K = °C + 273.15 |
| Kütle | `kg`, `lb` | 1 lb = 0.45359237 kg |
| Koordinat | `41°15'30"N` ↔ `41.2583` | DMS ↔ ondalık derece |
| Sayı | `0x1F`, `0b1011`, `31` | hex / decimal / binary / octal |
| Zaman | `1733600000` (epoch) | Unix zamanı ↔ yerel tarih |

### Yazım kuralları

- `120 kt`, `120kt`, `120 kt m/s`, `120 kt to m/s`, `120 kt in m/s`; Türkçe ondalık virgül de kabul: `1,5 nm`.
- Hedef birim yazılmazsa grubun yaygın karşılıkları gösterilir (kt → km/h, m/s, mph).
- Belirsiz kısaltmalar: `m` = metre (dakika değil), `nm` = deniz mili (nanometre değil), `mi` = kara mili.
- Bir ifade dönüşüm gibi görünse de başka sonuçlar listelenmeye devam eder (kart sadece en üste eklenir).
- Sonuç kopyalanırken ondalık ayırıcı `general.language`'e göre (`tr`: virgül).

## Son adım: agent'larla review

Her şey bitip yeni özellikler de eklenince UI'ı ve özellikleri test eden agent'lar çalıştırılır. Yorumlarına göre
**fazla** olan, **eksik** kalan ve **daha güzel olabilecek** noktalar çıkarılır, sonra birlikte seçilir.

- Tasarım prototiple ya da Raycast'le **birebir aynı olmak zorunda değil**. Özde benzese de Kamil'in kullanımı farklı
  (geliştirici: proje, VS build/debug, COM port, dosya:satır). Raycast, güzel göründüğü için tasarım fikri olarak
  önerildi; review onu da fikir kaynağı olarak incelesin.
- Eski listede **en çok kullanılan öğenin en üstte** olması iyiydi. Yeni düzen (Muhtemelen şimdi / Son kullanılanlar,
  dönüşüm kartı en üstte) ondan daha iyiyse değişebilir; değilse geri dönülür. Review bunu özellikle değerlendirsin.
- `\` ipucunun adı "İçine gir"di; argo çağrıştırdığı için "Göz at" oldu. Başka metinlerde de benzer çağrışım
  varsa review yakalasın.

### Review sonrası yapılanlar (2026-12-08)

Ayrıntılı bulgular: [REVIEW.md](REVIEW.md).

- **Hatalar:** dönüşüm yanlış pozitifleri, kartın seçimi alması (yalnız güçlü eşleşmede), yazarken pencerenin
  zıplaması, önizlemedeyken Ctrl+K paneli, alt klasörlerde sürücü ikonu, `remember_query` filtresi, "… 2022'da aç".
- **UI thread:** boş aramadaki dosya kontrolü ve alt çubuktaki proje bilgisi (preset, hedef, COM) arka planda;
  önizleme en fazla iki okuma iş parçacığı kullanır.
- **Alt ve F1:** Alt ipuçları 200 ms sonra çıkar (hızlı Alt+B'de yanıp sönmez). F1 sayfasında "← Kısayollar" başlığı,
  Ctrl Home End, Ctrl Shift P ve kullanıcının `commands:` kısayolları var. Alt tuşları sayfadan çıkıp çalışır; panelden
  açıldıysa Esc panele döner. Alt çubukta `[F1] kısayollar` ipucu.
- **Görünüm:**
  - Dağınık harf eşleşmeleri (`httpcloud3steam…`) dosya sonuçlarından düşer.
  - Yollarda `~\` kullanılır. Önizleme açıkken dosyanın klasör adı görünür.
  - Eylem panelinde preset bir kez, başlıkta yazar ("Proje · x64-debug").
  - Önizleme ayrıntıları ince çizgilerle ayrılır.
  - Dönüşümlerde birime göre hassasiyet (29,92 inHg, 1013 hPa) ve belirgin ok.
- **Bilerek yapılmayanlar:**
  - `Alt+B Build · Alt+D Debug` alt çubukta hep görünmüyor; Alt basılı tutunca çıkıyor (sahibin kararı).
  - Döviz, ağır akrilik arka plan ve son sorguyu hatırlama eklenmedi.
- **Sonradan eklenenler:**
  - Proje önizlemesi: son VS işi (tür, preset, sonuç, süre, hata/uyarı sayısı, ilk hata `dosya:satır`) ve son 5 commit.
  - Beyaz genel dosya ikonu açık temada hafif bir kutu üstünde, koyu temada biraz soluk.
- **Açık kalanlar** (istenirse):
  - Satırdaki çiplerle alt çubuğun aynı bilgiyi göstermesi.
  - Ortadan kısaltılan yollar.
  - Yeni birimler (bayt, süre).
  - 100% / 150% ölçekte deneme: test ekranı 300%'de kaldı.

## Daha sonra düşünülebilecek özellikler

Hepsi offline ve geliştirici odaklı:

- **Son build hataları**: VS çıktısındaki hata/uyarıların listesi, `Enter` ile `dosya:satır` aç (Console ve satırda açma zaten var).
- **Proje içinde metin arama**: kodda grep; sonuçlar `dosya:satır`.
- **Pano geçmişi**: son kopyalananlar; şifre yöneticilerinden gelenler hariç.
- **Metin parçacıkları (snippets)**: sık yazılan komutlar, COM ayarları, şablonlar.
- TASARIM.md'de planlanıp henüz yazılmayanlar: süreç sonlandırma (`kill`), COM port listesi / takılınca bildirim, LAN paylaşımları.

### Sahibin istekleri (2026-12-08, sıradaki adım adayları)

- **Uzak bağlantılar (`ip`, `tw`, `rdp`)**: yapıldı (2026-12-08). `remote.lan` + `remote.devices`; yerel ağda
  internetsiz, yalnız IP / bilgisayar adı (sahibin isteğiyle TeamViewer ID'si yok). Her IP tek satır; üç yol:
  TeamViewer, Uzak Masaüstü (`mstsc /v:`), paylaşılan klasörler (Gezgin'de UNC yolu). Enter o IP için en son
  kullanılan yolu açar (`ui-state.tsv`, IP başına bir satır; ilk seferde `with`); `Ctrl+K` üç yolu ve ekleri
  listeler. `tw` / `rdp` yolu zorlar; son oktet kısaltması (`ip 50`). Ayrıntı: README "Uzak bağlantılar".
  - Denendi (127.0.0.x ile): Uzak Masaüstü açıldı, paylaşılan klasör açıldı, Enter son yolu hatırladı.
    Denenmedi: TeamViewer'ın IP ile bağlanması ve şifre kaydetme (sahibi deneyecek).
  - TeamViewer şifresi: kayıtlıysa `--Password` ile verilir, TeamViewer'ın şifre penceresi açılmamalı. Kamil başka
    programın penceresine yazmaz.
  - 2026-12-25, "giriş yaptıktan sonra bile şifre soruyor" üzerine: IP/LAN bağlantısında hesapla giriş ya da Easy Access
    şifreyi atlatmaz, sürüm yükseltmek de değiştirmez (TeamViewer topluluk yöneticisi, 2026-02: IP ile katılımsız erişim
    desteklenmiyor). Kaydedilen şifre karşı bilgisayarın **kişisel** şifresi olmalı; rastgele şifre her oturumda değişir.
    Eklendi: bunu söyleyen metinler, kayıtlı şifre yokken bağlanınca *Şifreyi kaydet…* kartı (adres başına bir kez),
    bütün adresler için ortak şifre (`Kamil:TeamViewer`), kayıtlı olmayan adreslere de şifre, `-` ile başlayan şifre için
    `--PasswordB64`, elle denemek için `remote.teamviewer_base64`. TeamViewer yerine komut satırını günlüğe yazan bir
    programla denendi; gerçek TeamViewer ile denenmedi.
  - Durum etiketi (`remote.show_state`, varsayılan açık): 5938 / 3389 / 445'e bağlantı ve ARP, yalnız listelenen özel
    adreslere, liste açıkken, adres başına en çok 20 sn'de bir. TeamViewer'ın LAN'da 5938'i dinlediği topluluk yazılarından biliniyor.
- **Önizlemeyi (Ctrl+I) daha çok kullanılır yapmak**: sahip önizlemeyi kullanışlı buldu.
  - Bugün: `appearance.preview: true` ile her açılışta açık gelir. `Ctrl+I` yalnız Kamil kapanana kadar açıp kapatır,
    seçim kaydedilmez.
  - Seçenek 1 (ucuz): `Ctrl+I`'nın son durumu hatırlansın (küçük bir durum dosyasında, settings.yaml'a
    dokunmadan). Ayar değişirse ayar kazanır.
  - Seçenek 2: `appearance.preview: auto`. Önizleme yalnız işe yarayan öğelerde açılır: proje, metin dosyası,
    klasörde gezinme, dönüşüm. Sorun: seçim değiştikçe pencere genişleyip daralır. Bunu önlemek için `auto` modda
    yer hep ayrılmalı, ya da pencere yalnız aramaya başlanınca bir kez genişlemeli.
  - Seçenek 1 yapıldı (2026-12-08, `ui-state.tsv`). Seçenek 2 bekliyor.
- **Renk seçici**: yalnız maliyetli değilse.
  - Ucuz kısım yapıldı (2026-12-25): `#FF8800` ya da `rgb(255,136,0)` yazınca dönüşüm kartı renkle birlikte HEX / RGB /
    HSL gösterir.
  - Pahalı kısım: ekrandan renk alma. Büyüteçli bir katman pencere, ekran görüntüsü ve monitör başına DPI gerekir.
  - Sahibin zaten bir renk seçici uygulaması var. Ekrandan alma pahalı görünürse yapılmaz.
- **Ayarlar arayüzü**: yapıldı, launcher'ın içinde (aşağıda *Ayarlar sayfası*). Ayrı pencere yapılmadı.

### İnceleme (2026-12-25)

Bütün kod okundu; pencere Wine'da gerçekten çalıştırılarak denendi (Visual Studio, TeamViewer ve gerçek Windows'ta değil).

- **Düzeltilen hatalar:** *Durdur* yalnız `cmd.exe`'yi bitiriyordu, başlattığı program çalışmaya devam ediyordu; *Tekrar
  çalıştır* başka projeye uygulanabiliyordu; `CR CR LF` ile biten seri port satırları boş görünüyordu; projeyi seçmek
  build klasörü oluşturuyordu; Windows'un düşürdüğü klavye kancası geri gelmiyordu; Türkçe arayüzde `0.125 nm` 125 mil
  okunuyordu; uzak cihazda `Ctrl+C` iç adını kopyalıyordu; tarama bitince seçim başa dönüyordu; yanıt vermeyen bir ağ
  klasörü (`dev.project_roots`) yeniden taramada ve çıkışta pencereyi bekletebiliyordu.
- **Eklenenler:** hesap kartı, `err <kod>`, konsolda `Ctrl+F`, çökme kodlarının açıklaması, sağ tıkla eylemler, uzak
  cihazların durumu, yeni dalda ilk `git push`.

### Dosya araması ve `tw` (2026-12-25, sahibin geri bildirimi: "tekil dosya bulma bozulmuş")

Kaybolan dosyaların nedenleri ve yapılanlar:

- Harfleri dağılmış eşleşmeler (2026-12-08'de eklenen kural) dosya sonuçlarından tamamen atılıyordu; tek aday bu olunca
  liste boş kalıyordu. Artık son çare: daha iyisi yoksa, *Dosyalar* filtresinde hep sonda.
- Tür filtresi, bütün türlerin en iyi 50 sonucuna **sonradan** uygulanıyordu; dosya ilk 50'ye giremezse filtre boş kalıyordu.
  Filtre artık aramanın içinde; menüdeki sayılar gerçek eşleşme sayısı, başlıkta "50 / 312".
- Aynı adlı yüzlerce dosyada hangi 50'sinin geleceği rastgeleydi ve öğrenme bundan sonra uygulanıyordu: sık açılanlar hep
  aday, sonra kısa yol önce.
- Tarama sürerken oluşan dosyalar kayboluyordu; değişiklikler artık yeni indekse de uygulanıyor. Yeni klasör taranmadan eklenir.
- `max_files` dolunca sonraki klasörler hiç taranmıyordu; artık bütün klasörler düzey düzey birlikte taranır.
- Sahibin fikri: `out` / `build` içindekiler atılmak yerine en sonda (`search.last_dirs`, `exclude_dirs`'i ezer).
- `tw`: TeamViewer bağlantılarının listesi; daha önce bağlanılan ve şifresi kayıtlı adresler dahil, *Ad verip kaydet…*.
- Aranan dosya GitHub klasöründeki bir depodaydı: projeler listede çıkıyor ama **dosyaları** ancak `search.folders`'a da
  yazılırsa aranıyordu. Artık `dev.project_roots` altındaki projelerin dosyaları ayarsız aranır (`search.project_files`,
  12 düzey, normal dosyaların hemen ardında); proje olmayan komşu klasörler alınmaz. *Tümü* listesinde aynı addan ilk beşi
  öne gelir, sonra diğerleri; yoksa `test`, `main.cpp` listeyi doldurur. Klasörde `Ctrl+K` → *İçindeki dosyaları da ara*.
- Sınırlar yeni değildi (2026-10'dan beri: 50 sonuç, 300.000 dosya); README'de artık tablo hâlinde. *Dosyalar* filtresi 500
  satıra kadar listeler.
- Projeler aranınca build klasörleri de geldi. `build-debug` gibi adlar ve `x64\Debug` listede yoktu; artık içindekilerden
  tanınıyor (`CMakeCache.txt`; `.tlog`), kaynakların yanında yapılandırılmış proje (`CMakeLists.txt` de orada) hariç. İndeks
  sırası: `search.folders`, projeler, build çıktıları; sınır dolarsa sondakiler eksik kalır.
- Yeni proje kontrolü önce adlara bakar (`repo_scan_reaches`), diske ancak gerçekten proje olabilecek bir klasör için: bir
  `npm install` ya da build tarama başlatmaz.
- Proje listesi `CMakeCache.txt`'ye bakmaz: yanlış klasörde çalıştırılmış bir `cmake` projeleri gizlemesin. Yalnız CMake'in
  indirdiği kaynakları (`_deps`) atlar.

## PATH, kullanıcı klasörü ve bütün diskler (2026-12-25)

Beklenen: yazılan ad PATH'te de, herhangi bir klasörde de olsa bulunur. Tasarımda PATH vardı, yapılmamıştı.

- **PATH programları** (`apps.path_programs`, `src/core/programs.h`): *Uygulama* türünde, −8 puanla Başlat menüsünün hemen ardında;
  `Windows` klasöründekiler −28 ile dosyaların da ardında (yüzlerce). Bir programın Başlat menüsündeki adı exe'nin adını
  içeriyorsa tek satır (*Notepad*); içermiyorsa ikisi de kalır, yoksa `cmd` hiçbir şey bulmaz.
- Konsol programı tek başına başlatılınca penceresi hemen kapanıyordu; artık `cmd /K` ile açılır (kabuklar ve
  yorumlayıcılar hariç) ve PATH programları kullanıcı klasöründe başlar.
- **Kullanıcı klasörü** (`search.user_folder`) indeksin son kökü: sınır dolarsa adı verilen klasörlerin ve projelerin yerini almaz.
  `AppData` değişiklikleri pencereye hiç gelmez. İçindeki `search.folders` ve proje kökleri yine kendi izleyicisini alır
  (başka diske bağlantı olabilirler); her değişikliği yalnız bir izleyici bildirir.
- **Bütün disklerde ara** (`src/core/disk_search.h`): indeks değil, o anda tarama. Liste yalnız sonuna eklenerek büyür:
  seçim ve kaydırma yeri korunur, geç gelen daha iyi bir eşleşme `Enter`'ın altındaki satırı değiştirmez.
- Diskten bulunup açılan dosya kullanım kaydından tanınır ve bir daha disk taranmadan çıkar.
- Arka plan yükü: izleyiciler çalışırken bütün klasörler yarım saatte bir değil 4 saatte bir okunur; otomatik yeniden tarama
  diskin zamanının yirmide birini geçmez. Kamil'in kendi yazdıkları değişiklik sayılmaz: taşınabilir kopya aranan bir
  klasördeyse indeksi kaydetmek indeksi değiştiriyor, dosya 30 saniyede bir yeniden yazılıyordu.
- İlk açılışta (ya da ayar değişince) adı verilen klasörler ve projeler önce gelir, kullanıcı klasörünün taranmasını beklemez.
