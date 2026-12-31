# Kamil Notlar: tasarım notu

> Durum: **uygulandı** (2026-12-28) · Kullanımı: README, *Notlar ve yapılacaklar* · Ön çalışmanın prototipi:
> [`prototype.html`](prototype.html) (tek dosya, internetsiz). Prototipten sonra değişenler [aşağıda](#prototipten-sonra-değişenler).
> Gerçek Windows'ta denendi: Win+D (2026-12-31, aşağıda). Denenmeyenler: gerçek uyku, sanal masaüstleri, farklı ölçekli iki ekran.

## Karar

Yapılacaklar listelerini bıraktıran şey, notu yazmanın zahmetidir. Kamil o zahmeti zaten kaldırmış durumda:
tek kısayolla açılıyor, klavye hazır, tepside sürekli çalışıyor.

- **Uygun:** internetsiz, tek exe, tek düz dosya. Gereken parçaların çoğu var: launcher içinde sayfa (Ayarlar), satır içi
  düzenleme, `Ctrl+K` paneli, bildirim kartları, dosya izleme, `spell` / `ip` gibi anahtar kelimeler.
- **Farkı:** projeleri, dosya:satır konumlarını ve Türkçe yazımı biliyor. Genel bir not programı bunları bilmez.
- **Sınırı:** iş takip sistemine dönüşmemeli. Neyin bilerek yapılmayacağı [aşağıda](#bilerek-yapılmayacaklar).

Tasarımı belirleyen gözlem: **işlerin çoğuna tarih yazılmayacak.** Bu yüzden tarih kutusu ve takvim yok, tarihsiz işler
ilk sekmede bugünün hemen altında durur, tarih gerektiğinde cümlenin içinden anlaşılır.

## Prototipten sonra değişenler

Sahibin geri bildirimi (2026-12-28): *"bazen tarihsiz sadece öncelikli işler de ekleyeceğim, sırasını yaparken bakacağım şeyler"*,
*"widget taşınabilir, boyutlandırılabilir olsun, tüm sayfa kaplamasın"*, *"verdiğim yönergelerin dışına da çıkabilirsin"*.

- **Öncelikli kendi başlığını aldı:** tarihi olmayan öncelikli işler *Bugün*'ün hemen altında, *Sırada*'nın üstünde durur ve sırasını
  yalnız sen verirsin. Diğer başlıklarda öncelik sırayı artık etkilemez, yalnız işaretlenir: iki ayrı kural aynı listede kafa karıştırıyordu.
- **Fareyle sürükleme:** satırlar açılıp notun ineceği yeri gösterir. Başka bir başlığın altına bırakılan iş oranın anlamını alır
  (Bugün: günü bugün; Öncelikli: öncelikli ve tarihsiz; Bu hafta ve sonrası: yanına bırakıldığı işin günü; Bekliyor: bekliyor).
- **Widget boyutlanır:** kenarlarından, yükseklik satır satır. En çok ekran genişliğinin üçte biri, yüksekliğinin üçte ikisi. Ekran
  kenarına yapışır, yeri ve boyu hatırlanır, ekran değişince içeri alınır. `notes.widget_rows` ayarına gerek kalmadı. İlk nottan önce
  hiç görünmez.
- **Widget `ID2D1HwndRenderTarget` ile çizilir** (bildirim kartları gibi): ikinci bir D3D cihazı açmaz, launcher'ınkine de bağlı değildir.
- **`#` ile yazılan her şey proje değil:** `PR #45`, `#include`, `#FF8800` metinde kalır. Birden çok `#` varsa sonuncusu projedir; dosyada
  da orada durur, böylece her kayıtta yer değiştirmez.
- **Notların kendi dosya iş parçacığı var:** yavaş açılan bir program ya da ağ klasörü notun kaydını bekletmez.
- **Eklenen notun onayı:** widget'ta görünüyorsa orada parlar, değilse *Geri al* düğmeli küçük bir kart çıkar.
- **Kapanan pencerede yarım kalan yazı** bir sonraki açılışta notlar sayfasında durur.

## Kullanım turundan sonra değişenler

Sahibin isteği (2026-12-28): *"Klavyeyi de çok kullanmayı sevmiyorum … en fazla kısa yolunu yapmayı seviyorum, çok aşırı kısaltıp anlamsız
yollar da yapmadan"*. Yeni tuş eklenmedi; var olan yollardan adım çıkarıldı:

- **`not` demeden:** aramada karşılığı olmayan cümlede gün, saat, `!` ya da `#proje` varsa *Yapılacaklara ekle* ilk satırdır, `Enter` ekler.
  Satır ne anladığını yazar (*Yarın, Salı · Öncelikli*). Rakamla yazılmış tarih (`rapor 2026-12-28`) bir dosya adı olabilir: orada disk araması önde kalır.
- **Söylendiği gibi saat:** `akşam 8'de`, `cuma 14.30`, `5 gibi`, `akşama kadar`; `öğlen 1` 13:00, `gece 12` gece yarısı, `3:30` öğleden sonra.
- **Daire her yerde bitirir:** arama sonucundaki işin dairesi de.
- **Bilgi notu tek tıkla kopyalanır:** satırın üstüne gelince *kopyala* düğmesi.
- **Seçilen notun bütün metni okunur:** uzun başlık en çok altı satıra, uzun komut kendi satırlarına sarılır.
- **Fareyle değiştirince liste yerinde kalır,** klavyeyle değiştirince seçim notu izler: sıradaki tıklama oradaki satır, sıradaki tuş o not içindir.
- **Eylemler sığar:** notlar sayfasında da pencere bütün eylemleri gösterecek kadar aşağı uzar; *Sil* üst sıralardadır.
- **Ayarlar'dan `Esc`** notlardan gelindiyse oraya döner. Widget'a tıklamak yarım kalan yazıyı silmez.

## Kullanım

| Ne | Nasıl |
|---|---|
| Hızlı not | `Alt+Space`, `not kartı yarın 14:30 dene ! #sen`, `Enter`. Eklenir, pencere kapanır. `Shift+Enter` ekleyip açık bırakır. Gün, `!` ya da `#proje` geçen ve aramada karşılığı olmayan cümlede `not` gerekmez |
| Yazdığını nota çevir | Aramaya ne yazdıysan `Ctrl+N` |
| Notlar sayfası | `Ctrl+N` (arama boşken), *Kamil: Notlar*, arama kutusunun yanındaki sayaç ya da widget |
| Sayfada tek kutu | Yazdıkça hem süzer hem ekler. Yazılan bir notta aynen geçiyorsa o seçilir, geçmiyorsa **ekle** satırı |
| Düzenleme | `Enter`: satır, yazıldığı dille açılır (`kartı dene yarın 14:30 ! #SensorUI`). Ayrı form yok |
| Normal arama | Açık notlar da sonuçlarda çıkar; hiçbir şey bulunamazsa *Yapılacaklara ekle* önerilir |
| Projede | `Ctrl+K` → *Not ekle…*, *Açık işler*; önizlemede projenin ilk üç işi. Notta geçen `dosya:satır` `Ctrl+Enter` ile açılır |

**İki tür kayıt var.** *Yapılacak*: kutusu olan iş. *Bilgi notu*: kutusuz adres, komut, toplantı notu; `Enter` kopyalar.
`not` varsayılan olarak yapılacak ekler, `Tab` bilgi notuna çevirir. (Snippet yöneticisi TASARIM §11.3'te kapsam dışı; bu
onun yerine geçmiyor, yalnız notun içeriği kopyalanabiliyor.)

**`not defteri`** Not Defteri'ni açmaya devam eder: yazılanın tamamıyla başlayan bir program varsa o önde ve seçili kalır,
ekleme kartı altında durur.

## Sayfa

**Sekmeler:** Yapılacak · Bilgi notları · Bitti. Ayarlar sayfasındaki kayan haplı seçiciyle, `Tab` / `Shift+Tab` ile geçilir.
Prototipteki *Zamana göre* seçeneği (Bugün · Yaklaşan · Tümü) yapılmadı: tarihsiz işler varsayılan sekmede görünmezdi.

**Sıra kendiliğinden kurulur:**

| Başlık | Ne girer |
|---|---|
| Geç kaldı | günü ya da saati geçmiş |
| Bugün | bugünün işleri; *Sürüyor* olan işler tarihi ne olursa olsun burada ve en üstte |
| Öncelikli | tarihi olmayan öncelikliler, senin sıranla |
| Sırada | tarihi olmayan diğerleri |
| Bu hafta, Haftaya, Daha sonra | ileri tarihliler (hafta pazartesi başlar) |
| Bekliyor | başkasını ya da bir parçayı bekleyenler; günü gelince yukarı döner |

Tarihli başlıklarda sırayı gün ve saat, diğerlerinde sen belirlersin (`Ctrl+↑` `↓` ya da sürükleyerek). Yeni not kendi başlığının üstüne gelir.

**Durumlar:** Yapılacak ○ · Sürüyor ◐ · Bekliyor · Bitti ✓. *Öncelikli* bir işarettir, *Geç kaldı* hesaplanır; ikisi de durum
değildir. Hiçbirini kullanmak zorunlu değil.

**Bitirme:** `Space` ya da daireye tıklama. Üstü çizilir, yaklaşık bir saniye yerinde durur, sonra Bitti'ye geçer; bu arada
yanlış basış görülür. `Ctrl+Z` son 20 değişikliği geri alır, silme onay sormaz.

**Bitti:** gününe göre dizilir, üstte son yedi günün çubukları. `Ctrl+C` haftanın listesini kopyalar; pazartesi günü geçen
haftanınkini, çünkü haftalık rapor genelde o gün yazılır.

### Tuşlar

| Tuş | İşlev |
|---|---|
| `Space` (kutu boşken) | Bitti / geri aç |
| `Enter`, `Alt+E`, `F2` | Düzenle (bilgi notunda `Enter` kopyalar) |
| `Alt+D` | Tarih: Bugün, Yarın, Hafta sonu, Haftaya, Ay sonu ya da yazarak (`3 gün sonra`) |
| `Alt+P` / `Alt+S` | Öncelikli / sıradaki durum (sürüyor, bekliyor) |
| `Ctrl+P` | Süz: geç kalan, öncelikli, hepsi |
| `Ctrl+↑` `↓` | Sırasını değiştir |
| `Del`, `Ctrl+Z`, `Ctrl+C`, `Ctrl+K` | Sil, geri al, kopyala, bütün eylemler |
| `Ctrl+Enter`, `Ctrl+O` | Notta geçen `dosya:satır`'ı aç, `notes.md`'yi bu satırda aç |

`Ctrl+N` dışındakiler yalnız bu sayfada geçerli ve başka sayfalardaki anlamlarıyla uyumlu: `Tab` ve `Ctrl+↑` `↓`
Ayarlar'daki gibi, `Alt+harf` ve `Ctrl+K` sonuçlardaki gibi. Tarayıcı `Ctrl+N`'i kendine ayırdığı için prototipte `Alt+N`.

## Yazım dili

Aynı yazım arama kutusunda, satır düzenlemede ve dosyada geçerlidir. Tanınan söz yazarken renklenir ve metinden çıkarılır.

| Yazılan | Anlaşılan |
|---|---|
| `yarın`, `öbür gün`, `cuma`, `cumaya kadar`, `haftaya salı`, `hafta sonu`, `ay sonu` | gün |
| `3 gün sonra`, `iki hafta sonra`, `20 dk sonra` | şimdiye göre |
| `15 ocak`, `15 ocağa kadar`, `ayın 15'i`, `05.01`, `2027-01-15` | kesin gün |
| `14:30`, `saat 3`, `yarın 9'da`, `akşam 8'de`, `cuma 14.30`, `5 gibi`, `cuma sabahı` | saat; tek başına saat bugündür, geçtiyse yarın. `bugün 9'da` öğleden sonra yazıldıysa 21:00 |
| `gece 12`, `gece 2` | o günü izleyen gece: ertesi günün 00:00'ı, 02:00'si |
| tek başına `!`, cümlenin başında ya da sonunda bitişik (`süt al!`) | öncelikli |
| `#sen` | proje; Kamil'in bildiği projelerden tamamlanır (`SensorUI`). Adında boşluk olan `Motor Kart` klasörü `#Motor-Kart` yazılır |

- Gün cümlenin ortasında da bulunur, çünkü Türkçede orada durur: `Ahmet'i yarın ara` → *Ahmet'i ara*, Yarın.
- **Gün sayılmaz:** `yarınki toplantı`, `pazar araştırması`, `Ocak raporu`, `Python 3.10`, `main.cpp:120`, `192.168.1.50`,
  `dikkat! kart sıcak`. Süreler ve tekrarlar da: `1 saat 5 dakika`, `her pazartesi`, `cuma ve cumartesi`; metin eksilmeden kalır. Bir kelimeyi
  olduğu gibi bırakmak için tırnak: `"yarın" kelimesini çevir`.
- Bilgi notunda gün aranmaz: `kargo yarın gelir` bir iş değildir.
- İngilizce karşılıkları da tanınır (`tomorrow`, `next friday`, `in 3 days`).

Kurallar birim testli (`tests/test_when.cpp`, `tests/test_notes.cpp`); dosya okuma ve yazma ayrıca rastgele metinlerle ve bellek
denetimiyle denendi: içerik hiç bozulmadı.

## Dosya: `notes.md`

`%APPDATA%\Kamil\notes.md` (taşınabilir modda `data\`). VS Code'da da düzenlenir, kaydedince Kamil okur.

```markdown
# Yapılacak
- [/] ! COM port zaman aşımını düzelt #SensorUI @2026-12-28
      Zaman aşımı 500 ms, kart 800 ms'de cevap veriyor.
- [ ] Test planı toplantısı @2026-12-28 14:15
- [~] Kalibrasyon sonuçlarını karşılaştır

# Bilgi notları
- Flash komutu
      py D:\tools\flash.py --port COM7 --baud 115200 --verify

# Bitti
- [x] Seri port günlüğünü temizle #SensorUI (2026-12-28 09:12)
```

`[ ]` yapılacak, `[/]` sürüyor, `[~]` bekliyor, `[x]` bitti. İçeriden girintili satırlar notun devamıdır.

- Tanınmayan satırlar ve başlıklar korunur; Kamil yalnız değişen notun satırlarını yazar (`settings_writer` ilkesi).
- Yazma: arka planda, geçici dosya + `MoveFileEx`. Dosya bu arada dışarıda değiştiyse o hâli okunur, değişiklik onun üstüne
  uygulanır. Oturumdaki ilk yazmadan önce `notes.md.bak`.
- Not metni günlüğe (`kamil.log`), tanılama raporuna ya da öğrenme kaydına (`usage.tsv`) yazılmaz.
- İlk aşamada notun alt satırları çok satırlı yapıştırarak ya da *Dosyada aç* ile yazılır. Kamil içinde çok satırlı düzenleme
  gerekirse sonra (kendi çizdiğimiz kutu, orta büyüklükte iş).

## Hatırlatma

Saati olan iş vakti gelince mevcut bildirim kartıyla çıkar: **Bitti** ve **10 dk ertele**. Odağı almaz.

- Tek zamanlayıcı en yakın işe kurulur; bekleyen iş yoksa hiç çalışmaz (H4: boştayken %0 CPU).
- Bilgisayar uykudayken kaçan hatırlatma uyanınca gösterilir (`WM_POWERBROADCAST`, saat değişince `WM_TIMECHANGE`). *Modern
  Standby* kullanan dizüstüler bunu yalnız kayıt olana söyler: `RegisterSuspendResumeNotification`.
- Kart 3 dakika durur, ama yalnız bilgisayarın başında biri varken geçen süre sayılır (son 30 saniyede fare ya da klavye). Öğle
  arasında ya da bilgisayar gece kendiliğinden uyandığında gelen kart dönene kadar bekler.
- Kamil başlamadan önce vakti geçmiş işler için kart çıkmaz, yazıldığında saati geçmiş olanlar için de; uyku sonrası en çok üç kart.
- Kart kaçırılırsa iş *Geç kaldı*'ya geçer; sayaç ve widget kırmızı gösterir.

## Masaüstü widget'ı

Listenin ilk satırları (varsayılan altı), aynı sırayla (*Bekliyor* hariç). Daireye tıklayınca biter, metne tıklayınca sayfa o notta açılır, **+** Kamil'i `not `
yazılı açar (widget'ta ayrı yazı kutusu yok). Başlığından taşınır, yeri `ui-state.tsv`'de tutulur.

| Yol | Sonuç |
|---|---|
| Windows 11 Widget panosu | **Olmaz.** Win32 için yalnız paketli uygulama kabul ediyor; tek exe hedefiyle ve birincil hedefin Windows 10 olmasıyla çelişir |
| Kendi penceremiz, masaüstü seviyesinde | **Varsayılan.** Programların arkasında durur, göz almaz |
| Kendi penceremiz, hep üstte | Aynı pencerenin ayarı (`notes.widget: top`). Tam ekran bir program çalışırken kendini gizler |

- **Win+D:** Windows bir pencereyi bundan muaf tutmaya izin vermiyor, ama Rainmeter'ın *On Desktop* konumu görünür kalmayı
  başarıyor. Yol: masaüstü normalde bütün pencerelerin altındadır. En alta konan görünmez bir pencere onun altında kalmışsa masaüstü
  yukarı kaldırılmış demektir; widget da onunla kaldırılır, bir program öne gelince geri iner. Durum değişince `kamil.log`'a bir
  satır düşer.
- **Ne zaman bakılır:** öndeki pencere değişince ya da bir pencere küçülünce, animasyonlar sürebildiği için birkaç kez. Masaüstü zaten
  öndeyken Win+D'ye basılırsa Windows 11 bunların ikisini de bildirmez (ilk sürümde widget bu yüzden kayboluyordu); yalnız
  pencerelerin sırasının değiştiğini söyler (`EVENT_OBJECT_REORDER`). Bu olay her menüde geldiğinden yalnız masaüstü öndeyken dinlenir.
- **Denendi:** GitHub'ın Windows makinelerindeki gerçek masaüstünde (`tools/desktop`), Windows 10 kabuğu (20348), Windows 11 24H2
  (26100) ve 25H2 (26200): açık pencere yokken, masaüstüne tıklanmışken, art arda üç kez, görev çubuğunun ucundan, tam boy bir programın
  üstünde, sekiz program ve animasyonlarla, duvar kâğıdını canlandıran programların böldüğü masaüstünde.
- **Risk:** yeni Windows sürümleri bunu bozabilir. Aynı deneme elle de koşar (GitHub → Actions → **desktop** → *Run workflow*);
  olmazsa *hep üstte* kalır.
- **Yük:** yalnız değişince çizilir. Zamanlayıcısı yalnız masaüstü kaldırılmışken çalışır (saniyede bir).

## Kodda yeri

| Dosya | İçerik |
|---|---|
| `src/core/when.*` | Gün ve saat okuma, gün adları; Windows'suz, birim testli |
| `src/core/notes.*` | Not modeli, yazılanı okuma, başlıklar ve sıra, `notes.md` okuma / yazma; birim testli |
| `src/app/app_notes.cpp` | Dosya (kendi iş parçacığı), geri alma, `not …` sorgusu, eylemler, hatırlatma, widget'ın bağlanması |
| `src/ui/launcher_notes.cpp` | Notlar sayfası: liste, sekmeler, satır içi düzenleme, sürükleme |
| `src/ui/notes_widget.*` | Masaüstü penceresi |
| `src/ui/note_art.*` | Durum daireleri ve küçük simgeler; sayfa ve widget ortak kullanır |

**Ayarlar** (*Notlar* bölümü): `notes.keywords`, `notes.widget` (`off | desktop | top`), `notes.reminders`, `notes.hotkey`, `notes.file`.

**Değişiklikler nasıl güvende:** her değişiklik bir işlev olarak saklanır ve dosyaya yazılana kadar bekler. Dosya bu arada başka bir
programda değiştiyse yeni hâli okunur ve bekleyen değişiklikler onun üstünde yeniden çalıştırılır; notlar içeriklerinden tanınıp
kimliklerini korur. Karşılaştırma, dosyanın **son bilinen** hâliyle yapılır: ekrandaki hâlde silinmiş ya da adı değişmiş not dosyada bulunamazdı.
*Geri al* da yalnız o değişikliği geri çevirir (`NoteBook::revert`), arada dışarıda yazılan kalır. Kapanışta bekleyen bir şey kaldıysa beklemeden
yazılır; dosya almıyorsa notlar `notes.unsaved.md`'ye konur ve bir sonraki açılışta eksik olanlar eklenir.

## Bilerek yapılmayacaklar

Alt görevler, kişi atama, etiket renkleri, takvim ızgarası, pano (kanban) görünümü, bulut ya da telefon eşitlemesi. Pano dar
pencereye sığmıyor ve klavyeyle listeden yavaş; diğerleri *sade* ve *internetsiz* hedefleriyle çelişiyor.

## Sonra eklenebilecekler

- **Koddaki TODO'lar:** projelerdeki `TODO` / `FIXME` satırları ayrı bir listede, `Enter` o satırı açar. Kaynak dosyalar zaten
  indekste; en değerli aday bu.
- **Nottan git dalı:** *COM port zaman aşımını düzelt* → `fix/com-port-zaman-asimi`.
- **Kopyalanan satırı bağla:** `main.cpp:120` kopyalandıktan sonra yazılan not o satırı hatırlar (kopyalanan yol önerisinin devamı).
- **Cihaz takılınca hatırlat:** COM cihazı VID/PID ile zaten tanınıyor; o cihaza bağlı not, kart takılınca çıkar.
- **Tekrarlayan işler:** `her pazartesi rapor`. Bugün gün sayılmaz, cümle olduğu gibi kalır.
- **Sabah özeti:** günün ilk açılışında tek kart.

## Kaynaklar

- "For Win32 apps, only packaged apps are currently supported":
  [Widget provider package manifest](https://learn.microsoft.com/en-us/windows/apps/develop/widgets/widget-provider-manifest)
- Win+D'den muafiyet yok (2011):
  [How do I make a window remain visible even when the user selects Show Desktop?](https://devblogs.microsoft.com/oldnewthing/20110617-00/?p=10403)
- *On Desktop* konumu Win+D'de görünür, normal pencerelerin arkasında:
  [Rainmeter, Skin sections](https://docs.rainmeter.net/manual/settings/skin-sections/)
