# Kamil Notlar: tasarım notu

> Durum: **öneri ve prototip, kod yazılmadı** (2026-12-28) · Prototip: [`prototype.html`](prototype.html) (tek dosya,
> internetsiz; Windows'ta Edge ile açılır, telefonda da çalışır)

## Karar

**Yapalım.** Yapılacaklar listelerini bıraktıran şey, notu yazmanın zahmetidir. Kamil o zahmeti zaten kaldırmış durumda:
tek kısayolla açılıyor, klavye hazır, tepside sürekli çalışıyor.

- **Uygun:** internetsiz, tek exe, tek düz dosya. Gereken parçaların çoğu var: launcher içinde sayfa (Ayarlar), satır içi
  düzenleme, `Ctrl+K` paneli, bildirim kartları, dosya izleme, `spell` / `ip` gibi anahtar kelimeler.
- **Farkı:** projeleri, dosya:satır konumlarını ve Türkçe yazımı biliyor. Genel bir not programı bunları bilmez.
- **Sınırı:** iş takip sistemine dönüşmemeli. Neyin bilerek yapılmayacağı [aşağıda](#bilerek-yapılmayacaklar).

Tasarımı belirleyen gözlem: **işlerin çoğuna tarih yazılmayacak.** Bu yüzden tarih kutusu ve takvim yok, tarihsiz işler
ilk sekmede bugünün hemen altında durur, tarih gerektiğinde cümlenin içinden anlaşılır.

## Kullanım

| Ne | Nasıl |
|---|---|
| Hızlı not | `Alt+Space`, `not kartı yarın 14:30 dene ! #sen`, `Enter`. Eklenir, pencere kapanır. `Shift+Enter` ekleyip açık bırakır |
| Yazdığını nota çevir | Aramaya ne yazdıysan `Ctrl+N` |
| Notlar sayfası | `Ctrl+N` (arama boşken), `not` + `Enter`, arama kutusunun yanındaki sayaç ya da widget |
| Sayfada tek kutu | Yazdıkça hem süzer hem ekler. Yazılan bir notta aynen geçiyorsa o seçilir, geçmiyorsa **ekle** satırı |
| Düzenleme | `Enter`: satır, yazıldığı dille açılır (`kartı dene yarın 14:30 ! #SensorUI`). Ayrı form yok |
| Normal arama | Açık notlar da sonuçlarda çıkar; hiçbir şey bulunamazsa *Not olarak ekle* önerilir |

**İki tür kayıt var.** *Yapılacak*: kutusu olan iş. *Bilgi notu*: kutusuz adres, komut, toplantı notu; `Enter` kopyalar.
`not` varsayılan olarak yapılacak ekler, `Tab` bilgi notuna çevirir. (Snippet yöneticisi TASARIM §11.3'te kapsam dışı; bu
onun yerine geçmiyor, yalnız notun içeriği kopyalanabiliyor.)

**`not defteri`** Not Defteri'ni açmaya devam eder: yazılanın tamamıyla başlayan bir program varsa o önde ve seçili kalır,
ekleme kartı altında durur.

## Sayfa

**Sekmeler:** Yapılacak · Bilgi notları · Bitti. Ayarlar sayfasındaki kayan haplı seçiciyle, `Tab` / `Shift+Tab` ile geçilir.
Prototipte *Zamana göre* seçeneği de var (Bugün · Yaklaşan · Tümü · Bilgi notları · Bitti). Önerilmiyor: tarihsiz işler
varsayılan sekmede görünmez.

**Sıra kendiliğinden kurulur:**

| Başlık | Ne girer |
|---|---|
| Geç kaldı | günü ya da saati geçmiş |
| Bugün | bugünün işleri; *Sürüyor* olan işler tarihi ne olursa olsun burada ve en üstte |
| Sırada | tarihi olmayanlar |
| Bu hafta, Haftaya, Daha sonra | ileri tarihliler (hafta pazartesi başlar) |
| Bekliyor | başkasını ya da bir parçayı bekleyenler; günü gelince yukarı döner |

Başlık içinde önce öncelikliler, sonra saat, sonra elle verilen sıra (`Ctrl+↑` `↓`). Yeni not kendi başlığının üstüne gelir.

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

`Ctrl+N` bugün boşta. Diğerleri yalnız bu sayfada geçerli ve başka sayfalardaki anlamlarıyla uyumlu: `Tab` ve `Ctrl+↑` `↓`
Ayarlar'daki gibi, `Alt+harf` ve `Ctrl+K` sonuçlardaki gibi. Tarayıcı `Ctrl+N`'i kendine ayırdığı için prototipte `Alt+N`.

## Yazım dili

Aynı yazım arama kutusunda, satır düzenlemede ve dosyada geçerlidir. Tanınan söz yazarken renklenir ve metinden çıkarılır.

| Yazılan | Anlaşılan |
|---|---|
| `yarın`, `öbür gün`, `cuma`, `cumaya kadar`, `haftaya salı`, `hafta sonu`, `ay sonu` | gün |
| `3 gün sonra`, `iki hafta sonra`, `20 dk sonra` | şimdiye göre |
| `15 ocak`, `15 ocağa kadar`, `ayın 15'i`, `05.01`, `2027-01-15` | kesin gün |
| `14:30`, `saat 3`, `yarın 9'da`, `yarın akşam 8'de`, `cuma sabahı` | saat; tek başına saat bugündür, geçtiyse yarın |
| tek başına `!` | öncelikli |
| `#sen` | proje; Kamil'in bildiği projelerden tamamlanır (`SensorUI`) |

- Gün cümlenin ortasında da bulunur, çünkü Türkçede orada durur: `Ahmet'i yarın ara` → *Ahmet'i ara*, Yarın.
- **Gün sayılmaz:** `yarınki toplantı`, `pazar araştırması`, `Ocak raporu`, `Python 3.10`, `main.cpp:120`, `192.168.1.50`,
  `dikkat!`. Bir kelimeyi olduğu gibi bırakmak için tırnak: `"yarın" kelimesini çevir`.
- Bilgi notunda gün aranmaz: `kargo yarın gelir` bir iş değildir.
- İngilizce karşılıkları da tanınır (`tomorrow`, `next friday`, `in 3 days`).

Kurallar prototipte 94 örnekle denendi (ilk 88'i üç saat diliminde). Aynı örnekler C++ birim testi olur.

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
- Bilgisayar uykudayken kaçan hatırlatma uyanınca gösterilir (`WM_POWERBROADCAST`, saat değişince `WM_TIMECHANGE`).
- Kart kaçırılırsa iş *Geç kaldı*'ya geçer; sayaç ve widget kırmızı gösterir.

## Masaüstü widget'ı

Listenin ilk altı satırı, aynı sırayla (*Bekliyor* hariç). Daireye tıklayınca biter, metne tıklayınca sayfa o notta açılır, **+** Kamil'i `not `
yazılı açar (widget'ta ayrı yazı kutusu yok). Başlığından taşınır, yeri `ui-state.tsv`'de tutulur.

| Yol | Sonuç |
|---|---|
| Windows 11 Widget panosu | **Olmaz.** Win32 için yalnız paketli uygulama kabul ediyor; tek exe hedefiyle ve birincil hedefin Windows 10 olmasıyla çelişir |
| Kendi penceremiz, masaüstü seviyesinde | **Öneri.** Programların arkasında durur, göz almaz |
| Kendi penceremiz, hep üstte | Aynı pencerenin ayarı. Tek ekranda yer kaplar; isteyen seçer |

- **Win+D:** Windows bir pencereyi bundan muaf tutmaya izin vermiyor, ama Rainmeter'ın *On Desktop* konumu görünür kalmayı
  başarıyor. Denenecek yol: masaüstü öne gelince (`EVENT_SYSTEM_FOREGROUND`) pencereyi yeniden sıralamak.
- **Risk:** yeni Windows sürümleri bunu bozabilir. Rainmeter forumunda Windows 11 24H2 için bir düzeltmeden söz ediliyor
  (arama özetinden; sayfanın kendisi okunamadı, doğrulanmadı). Gerçek Windows'ta denenmeden bitti sayılmaz; olmazsa *hep
  üstte* kalır.
- **Yük:** yalnız değişince çizilir. `Renderer` kendi D3D cihazını açıyor; widget ikincisini açmaz, launcher'ınkini paylaşır
  (H4: 40 MB altı).

## Kodda yeri

| Parça | Var olan | Yeni |
|---|---|---|
| Yazım dili, sıra, dosya | `fold()`, `trim()` | `src/core/when.*`, `src/core/notes.*`; Windows'suz, birim testli |
| Hızlı not | `scoped_query`, dönüşüm kartının seçim kuralı | `src/app/app_notes.cpp`: `not …` sorgusu, kaydetme, geri alma |
| Sayfa | `Mode::Settings` kalıbı: `Motion`, `Glide`, satır içi `LineEdit`, haplı seçici | `Mode::Notes`, `src/ui/launcher_notes.cpp`; haplı seçici ortak işleve çıkar |
| Renklenen yazı | `draw_line_edit` zaten `IDWriteTextLayout` kullanıyor | aralıklara `SetDrawingEffect` |
| Tarih seçimi, eylemler | `show_list` / yüzen panel | süzgece yazılanı güne çeviren satır (`filter_actions`) |
| Dosya izleme | `FileWatcher` | hangi dosyanın değiştiğini de bildirmeli (bugün yalnız `settings.yaml`) |
| Hatırlatma | `Toasts` (düğmeler, `seconds`) | en yakın işe kurulan zamanlayıcı |
| Arama sonuçları, `Ctrl+P` | `ItemKind`, `TypeFilter` | `Note` türü |
| Simgeler | `tools/gen_fluent_icons.py` | bayrak, takvim, saat, not, daireler |

**Ayarlar** (*Notlar* bölümü): `notes.keywords` (`['not', 'yap', 'note', 'todo']`), `notes.file` (boş: ayar klasörü),
`notes.reminders`, `notes.widget` (`off | desktop | top`), `notes.widget_rows`, `notes.hotkey` (boş; istenirse her programda
hızlı notu açar, `spell.hotkey` gibi).

## Aşamalar

Her aşama kendi başına kullanılır; beğenilmezse orada durulur.

| Aşama | İçerik | Büyüklük |
|---|---|---|
| **1. Not ve liste** | yazım dili ve dosya (testleriyle), hızlı not, sayfa, sayaç, ayarlar, yardım ve F1 | B |
| **2. Hatırlatma ve projeler** | saati gelen iş için kart; projede `Ctrl+K` → *Not ekle*, *Notlar*; önizlemede projenin açık notları; `dosya:satır` geçen notta `Ctrl+Enter` o satırı açar | O |
| **3. Widget** | masaüstü penceresi, Win+D, birden çok ekran ve ölçek | O |

Widget sona kaldı, çünkü ilk iki aşamayı değiştirmiyor ve değeri listenin kullanılmasına bağlı.

**Nerede denenebilir:** yazım dili ve dosya Linux'ta birim testiyle; sayfa ve kartlar Wine'da; Win+D, sanal masaüstleri ve
uyku yalnız gerçek Windows'ta.

## Senden beklenen

1. 1. aşamaya başlayalım mı?
2. Sekmeler: **türe göre** (öneri) mi, zamana göre mi?
3. Widget: **masaüstünde** (öneri) mi, hep üstte mi, şimdilik olmasın mı?

## Bilerek yapılmayacaklar

Alt görevler, kişi atama, etiket renkleri, takvim ızgarası, pano (kanban) görünümü, bulut ya da telefon eşitlemesi. Pano dar
pencereye sığmıyor ve klavyeyle listeden yavaş; diğerleri *sade* ve *internetsiz* hedefleriyle çelişiyor.

## Sonra eklenebilecekler

- **Koddaki TODO'lar:** projelerdeki `TODO` / `FIXME` satırları ayrı bir listede, `Enter` o satırı açar. Kaynak dosyalar zaten
  indekste; en değerli aday bu.
- **Nottan git dalı:** *COM port zaman aşımını düzelt* → `fix/com-port-zaman-asimi`.
- **Kopyalanan satırı bağla:** `main.cpp:120` kopyalandıktan sonra yazılan not o satırı hatırlar (kopyalanan yol önerisinin devamı).
- **Cihaz takılınca hatırlat:** COM cihazı VID/PID ile zaten tanınıyor; o cihaza bağlı not, kart takılınca çıkar.
- **Tekrarlayan işler:** `her pazartesi rapor`.
- **Sabah özeti:** günün ilk açılışında tek kart.

## Kaynaklar

- "For Win32 apps, only packaged apps are currently supported":
  [Widget provider package manifest](https://learn.microsoft.com/en-us/windows/apps/develop/widgets/widget-provider-manifest)
- Win+D'den muafiyet yok (2011):
  [How do I make a window remain visible even when the user selects Show Desktop?](https://devblogs.microsoft.com/oldnewthing/20110617-00/?p=10403)
- *On Desktop* konumu Win+D'de görünür, normal pencerelerin arkasında:
  [Rainmeter, Skin sections](https://docs.rainmeter.net/manual/settings/skin-sections/)
