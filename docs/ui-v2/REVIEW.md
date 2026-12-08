# UI v2 review (agent'lar, 2026-12-08)

Üç agent çalıştı:
- **Görsel:** ekran görüntüleri, prototip ve Raycast'ten fikirler.
- **Özellik/UX:** kod ve belgeler.
- **Elle test:** Kamil'i gerçekten kullandı.

Aynı bulgular birleştirildi. **HATA** işaretliler yanlış çalışan şeyler, diğerleri öneri. Seçim birlikte yapılacak.

## 1. Yüksek öncelik

| # | Bulgu | Kaynak | Öneri |
|---|---|---|---|
| 1 | **HATA** Dönüşüm yanlış pozitifleri: `w11`, `s3`, `e2`, `n1` → koordinat; `4k`, `5 k`, `20 c` → sıcaklık; `5 mb` → hPa; her 10/13 haneli sayı (telefon, sipariş no) → Unix zamanı; `35,000 ft` → 35 ft | UX, test | Harfle başlayan tam sayı koordinat olmasın. Koordinat için `°`, ondalık ya da boşluk şart olsun. `k`/`c`/`f` yalnız boşlukla ya da `°` ile kabul edilsin; `mb` kalksın (`mbar` kalsın). Çıplak 10/13 hane "zayıf eşleşme" sayılsın. Virgül/noktadan sonra 3 hane gelirse binlik ayırıcı sayılsın ya da kart çıkmasın. |
| 2 | Dönüşüm kartı seçimi alıyor: öğrenilmiş ilk sonuç 2. sıraya düşüyor; Enter ve Alt+1 başka iş yapıyor (Alt numaraları 2'den başlıyor) | UX, test | Kart seçili gelsin yalnız güçlü eşleşmede (hedef birim, `0x`, tarih, çok harfli birim) ve bu yazış için öğrenilmiş bir seçim yoksa. Diğer durumlarda kart görünsün ama seçim ilk sonuçta kalsın. |
| 3 | **HATA** Yazarken pencerenin üst kenarı zıplıyor: boş 351 px, kısa liste 389 px, kart 195 px, F1 381 px. Neden: F1 için eklenen "çalışma alanına sığdır" kaydırması | test | Üst kenar sabit kalsın. Sığmazsa içerik kaydırılsın ya da sıkıştırılsın; pencere yalnız F1'de yukarı kaysın. |
| 4 | **HATA** Önizleme açıkken Ctrl+K paneli önizlemenin üstüne taşıyor; etiketlerin ilk harfleri kesiliyor ("lgiler", "onum") | test | Panel genişliği `min(360, list_w - 16)` olsun. |
| 5 | Kart ve gerçek sonuçlar dağınık harf eşleşmeleriyle (`AC_180626…`, `httpswww…`, `desktop.ini`) doluyor | görsel, test | Dosya sonuçlarına en düşük puan / en fazla boşluk sınırı konsun. Kart varken yalnız güçlü eşleşmeler gösterilsin. Gizli/sistem dosyaları aşağı insin. |
| 6 | UI thread diske ve ağa gidiyor: boş aramada (her açılışta) 50 dosya için `filesystem::status`; alt çubuk çizilirken `project_view` CMakePresets/codemodel okuyor | UX | Var mı kontrolü ve `project_view` arka planda yapılsın; çizim yalnız bellekten okusun (H1 < 15 ms). |
| 7 | Klasörde gezinirken alt klasörler bir ekran görüntüsünde sürücü ikonuyla çıktı (09); test agent'ı "normal" gördü | görsel | İkon önbellek anahtarı ve ikon yüklenmeden önceki yer tutucu kontrol edilsin. |

## 2. Orta öncelik

**Sıralama ve bölümler**
- "Muhtemelen şimdi" bir tahmin vaat ediyor ama sıralama sadece sık kullanıma bakıyor. 6. satırdan sonrası son kullanıma göre diziliyor.
  - Öneri: tek başlık "Sık kullanılanlar" (ya da başlık yok), sıra baştan sona sık kullanıma göre.
- Her aramada çıkan "Sonuçlar N" başlığı bilgi vermiyor.
  - Öneri: sadece kart varken ya da filtre açıkken gösterilsin.

**Yollar**
- Yollar her satırda ve önizlemede üç kez tam yazılıyor.
  - Öneri: `~\` kısaltması, ortadan kısaltma; klasörde gezinirken üst klasör alt başlıkta yazılmasın.
- Önizleme açıkken aynı adlı iki satır (README.md) ayırt edilemiyor.
  - Öneri: dar sütunda klasör adı eklensin.

**Eylem paneli**
- `x64-debug` her satırda tekrar ediyor.
- İkinci sütun hizasız ve erken kesiliyor.
- Bölümler eksik.
  - Öneri: "Derle ve çalıştır / Ayarlar / Dosya" bölümleri; panel başlığında öğe adı ve preset.

**Proje**
- Proje önizlemesinin yarısı boş.
  - Öneri: son VS işinin sonucu, süresi ve ilk hata `dosya:satır`; son 3–5 commit; değişen dosyalar (`pv.list` hazır).
- CMake projesi seçiliyken `Alt+B Build · Alt+D Debug` alt çubukta hep görünsün. Bu Kamil'in en ayırt edici özelliği; v2'de yalnız Alt basılıyken çıkıyor.

**F1 sayfası**
- Eksik tuşlar: `Ctrl+End`, `Ctrl+Shift+P`, `Ctrl+J`, düzenleme tuşları. Kullanıcının `commands:` kısayolları da yok; Kamil tuşunu ezenler işaretlenmeli.
- "F1: kısayollar" ipucu pratikte hiç görünmüyor.
- F1 açıkken Alt+harf yutuluyor.
- Panel → F1 → Esc panele dönmüyor.
- Başlıkta "← Kısayollar" yok.

**Dönüşüm kartı**
- Ctrl+K'nin anlamı değişiyor ("Diğerini kopyala"); "Eylemler" kalsın.
- Sağ tarafın altında da birim adı olsun.
- Hassasiyet birime göre olsun: inHg 2, hPa 0 basamak.
- Ok daha belirgin olsun.
- `ft/min` README'de var ama kt için gösterilmiyor.
- Enter yalnız sayıyı kopyalıyor (bilinçli; birim istenir mi?).

**Önizleme**
- Zebra dolgu yerine ince ayırıcı; tek blokta "Bilgiler" başlığı gereksiz.
- Kodda uzun satırlar keskin kesiliyor.
- "İçindekiler" listesinin son satırı yarım kalıyor.
- "Sonuç yok"ta pencere küçülmüyor.
- Ok basılı tutulunca her dosya için `detach` thread açılıyor.
  - Öneri: tek işçi, yalnız son istek okunsun.

**İkonlar**
- Dosya ikonu koyuda çok parlak, açıkta görünmüyor.
  - Öneri: uzantı ikonu ya da ikincil renkte Fluent dış hat.

**Türkçe metinler**

| Şu an | Öneri |
|---|---|
| "Visual Studio 2022'da aç" (**HATA**, ek uyumu) | "… 2022'de aç" ya da "… ile aç" |
| Muhtemelen şimdi | Sık kullanılanlar |
| Diğerini kopyala / Ctrl+K başkasını | Eylemler / Ctrl+K diğer değerler |
| "222,24 kopyala" | Kopyala: 222,24 |
| Değiştirilme | Son değişiklik |
| Uzak ↑11 ↓0 | 11 gönderilecek · 0 alınacak |
| İçerik + İçindekiler (aynı panelde) | tek ad |
| Bilgiler | Ayrıntılar |
| sıradaki tür | sonraki tür |
| Yönetici olarak | Yönetici olarak çalıştır |
| Son kullanım: hiç | Hiç kullanılmadı |
| Sayfa | Sayfa yukarı / aşağı |

Agent'lar argo çağrışımlı başka bir metin bulmadı; "Göz at" Windows'un "Gözat"ı ile de tutarlı.

## 3. Düşük öncelik

- **HATA** `remember_query: true` iken filtre "Tümü"ne dönüyor ama liste eski filtreyle kalıyor (ayar varsayılanda kapalı).
- "Göz at \" ipucu "Bu klasör" satırında ve yol zaten `\` ile bitmişken de çıkıyor.
- "Tamamla Tab" ipucu her aramada çıkıyor, gürültü yapıyor.
- Hızlı Alt+B'de Alt ipuçları bir an çıkıp kayboluyor; yaklaşık 200 ms gecikme olsun.
- `layout()` her tuşta yardım bloklarını sıfırdan kuruyor.
- Alt çubuk hapı ağır, `↵` işareti küçük.
- Eylem panelinde üç farklı ikon stili var.
- Uzun dal çipi sondan kesiliyor.
- Satırdaki çiplerle alt çubuk aynı bilgiyi gösteriyor.
- Dönüşüm sonucu üç yerde birden görünüyor.
- Calculator satırında "Uygulama" iki kez yazıyor.
- README'deki Ctrl+K sırası gerçeğiyle uyuşmuyor.
- Filtre menüsünden fareyle seçince liste seçimi imlecin altında kalıyor.
- Tür filtresinde "Projeler" önce gelsin mi?
- Yeni birim fikirleri: bayt (KB/KiB…), süre, `0x..` için int8/16/32 ve ASCII.

## Not: "en çok kullanılan en üstte" mi, yeni düzen mi?

İki agent aynı sonuca vardı:
- **Boş pencerede eski ilke bozulmamış.** İlk 5 satır hâlâ sık kullanıma göre ve Kamil projesi ilk satırda. Sorun sadece başlık adı ("Muhtemelen şimdi") ve 6. satırdan sonraki son kullanım sırası.
- **Asıl gerileme aramada.** Dönüşüm kartı seçimi alıyor; yanlış pozitiflerle (`w11`, `4k`, 10 haneli numaralar) birleşince kas hafızası bozuluyor.

Öneri: ilk ve seçili satır her durumda öğrenilmiş ya da en çok kullanılan öğe olsun (madde 1-2). Kart yalnız güçlü eşleşmede seçimi alsın.

## Raycast'ten

**Alınabilir:**
- Alt görünümlerde başlıkta geri oku ve başlık (F1, klasör, preset/COM seçimi).
- Eylem panelinin en üstünde öğe adı; ↵ ve Ctrl+↵ hep ilk iki satırda.
- Önizlemede yalın anahtar–değer satırları ve ince ayırıcılar.
- Sonuç yokken yedek eylemler: "Everything'de ara", "Projede metin ara".
- "Kopyalandı: 222,24 km/h" gibi geçici bildirim.

**Alınmamalı:**
- AI/Pro/mağaza rozetleri.
- Alt çubuğu kaldırmak.
- Döviz çevirisi.
- ⌘ ⌥ simgeleri.
- Ağır akrilik arka plan (H1 ve Win10).
- Detay görünümünün listenin yerini alması (Kamil'deki yan yana düzen daha iyi).
- Son sorguyu hatırlamak.
