# Dosyaların içinde arama ve "Hariç" listesi

> 2027-01-01. İstek: projelerde metin araması; her yerde geçen bir *ignore* listesi, son kullanılan birkaçını hatırlaması, belki
> ayrı bir menüyle düzenlenmesi. "Alternatifleri değerlendir, en kullanışlı yöntemi bulmaya çalışalım." Ölçüt: az klavye, internetsiz
> bilgisayar, C++/CMake ve kart yazılımı projeleri (bol `Drivers`, `Middlewares`).

## Karar

**Tek liste, tek menü, çoğunlukla tek tıkla dolar.** Menüde işaretli olan her aramada hariç kalır (bu, istenen *global ignore*);
işareti kalkan listede durur (bu, istenen *hatırlama*). Desen yazmak gerekmez: gürültü çıkaran sonucun klasörü, adı ya da türü menüde
hazır gelir, yanında kaç satırı götüreceği yazar. Aynı liste ada göre aramada da geçer. Hariç kalan hiçbir şey gizlice kaybolmaz:
listenin sonunda *Hariç tutulan yerlerde 60 satır daha* yazar.

## Değerlendirilen yollar

| Yol | Kimde var | İyi yanı | Neden o değil |
|---|---|---|---|
| Arama kutusuna yazmak: `uart -Drivers` | Sublime (`-klasör/*`), Visual Studio (`!`) | Yeni düğme istemez | Her aramada yeniden yazılır; kodda `-` ve `!` zaten geçer. Sublime kullanıcıları kalıcısını istiyor [1] |
| Her aramanın kendi "hariç" kutusu | VS Code, Visual Studio | Esnek | Desen dili bilmek ister (`**/Drivers/**`), kutu her pencerede ayrıdır, yanlışlıkla dolu kalınca sonuç eksik çıkar. VS Code 1.73 sonuçların sağ tık menüsüne *Exclude Folder from Search*'i ekledi [2]: iyi fikir, buraya da alındı |
| Yalnız ayar dosyası | ripgrep (`.ignore`, `.rgignore`) | Kalıcı, projeyle taşınır | Aramanın ortasında dosya açıp düzenlemek gerekir [3] |
| Adı olan kümeler (*kod*, *sürücülerle*) | JetBrains (*Scopes*) | Birden çok alışkanlığa uyar | Önce küme kurulur, sonra seçilir; iki adım ve yönetilecek bir şey daha. Kullanıcıları projeden bağımsız varsayılan istiyor [4] |
| Son N listeyi hatırlamak | Visual Studio arama metinlerinin son 20'sini saklar [5] | Yazmaktan kurtarır | Birbirine benzeyen uzun satırlar arasından seçmek gerekir; hangisinde ne vardı okunmaz |
| **Tek liste, işaretlerle** | (bunların birleşimi) | Son kullanılanlar tek tek durur ve tek tıkla açılıp kapanır; desen yazılmaz | Seçilen |

"Son birkaç farklı ignore" isteği bu yüzden son *listeler* değil, son *desenler* olarak çözüldü: kapatılan 15 desene kadar hatırlanır,
her biri kendi satırında. Aramaya göre birini açıp kapatmak bir tıktır ve sonuç aynı anda değişir (yeniden taranmaz).

## Nasıl çalışır

- **Giriş:** projede, klasörde ya da dosyada `Ctrl+F` (yalnız orada arar); boş pencerede `Ctrl+F`, tür menüsünde *Dosyaların içinde*,
  *Dosyaların içinde ara* komutu ya da `bul uart_init` (bütün projeler). Ada göre hiçbir şey bulunmazsa satırı kendiliğinden çıkar.
- **Sonuç:** her satırda dosya, satır numarası ve satırın kendisi. `Enter` o satırda açar (projeyi açık tutan Visual Studio, yoksa VS
  Code). Kamil yeniden açılınca ilk satır aynı aramaya, kalınan satıra döner.
- **Nerede:** soldaki etiket (*SensorBoard ×*). `Tab` bu projeyle bütün projeler arasında geçer, etikete tıklamak başka proje seçtirir.
- **Hariç:** alt çubuktaki *Hariç tut* (`Alt+X`) seçili satırın klasörlerini, dosyasını ve türünü; sağ üstteki düğme (*Hariç 2*) listenin
  tamamını ve en çok satırın nereden geldiğini gösterir. Henüz arama yapılmadıysa projelerde bulunan bilinen kütüphane klasörlerini
  (`third_party`, `Middlewares`, `CMSIS` …) dosya sayılarıyla önerir.
- **Aynı listede üç seçenek:** derleme klasörlerine ve `.gitignore`'dakilere bakma (açık gelir), yalnız tam sözcük, büyük/küçük harf.
- **Desen:** bir ad (`third_party`), tür (`*.map`) ya da iki parça (`SensorBoard/Drivers`). `src`, `Drivers` gibi her projede olan adlarda
  menü üst klasörü de ekler: yalnız o projeninki gider.
- **Nerede durur:** işaretliler `settings.yaml`'da (`search.ignore`), hatırlananlar `ui-state.tsv`'de.

## Motor

`src/core/text_search.h`. İndeks yok: proje sorulunca okunur; az önce kaydedilen bulunur, arka planda çalışan bir şey yoktur (H4) ve
yanında `rg.exe` taşımaya gerek kalmaz (H5, tek exe). Kod dosyaları belgelerden, onlar da hariç tutulanlardan önce okunur: ilk satırlar hep
işe yarayacak olanlardır. UTF-8, UTF-16 ve eski Türkçe Windows (1254) dosyaları aynı okunur; `sicaklik`, *Sıcaklık*'ı bulur.
8 MB'tan büyük dosyalara ve ikili türlere bakılmaz. Sınır 2000 satır, dosya başına 100.

**Karşılaştırıldı:** rastgele üretilen 1000 klasör ağacında ve `.gitignore`'da `git`'in yok saymadığı dosyaların tam olarak aynısına baktı;
`ripgrep`'in bulduğu satırların hepsini buldu (fazlası: harf katlaması ve sözcüklerin ayrı ayrı geçtiği satırlar).

**Hız** (gerçek Windows'ta, `C:\vcpkg` klasöründe ölçüldü; 2027-01-01):

| | Windows 10 kabuğu, koruma kapalı | Windows 11 ARM, Defender açık |
|---|---|---|
| İlk arama, dosyalar diskten ilk kez okunurken | 3.646 dosya 2,8 sn | 3.526 dosya 4,5 sn |
| Sonraki arama | 3.887 dosya 0,27 sn | 3.839 dosya 0,38 sn |
| Bütün proje, 14.741 dosya | 1,9 sn | 4,2 sn |

**Bellek** (Windows 10 kabuğu, Görev Yöneticisi'nin saydığı): ada göre aramadan sonra 23 MB, 3.600 dosyalık metin aramasından sonra 27 MB,
önizleme paneli de açılınca 34 MB. 14.741 dosyalık aramadan sonra da 34 MB: aradıkça büyümez (hedef 40 MB).

İlk satırlar bitmesini beklemeden gelir. Birkaç yüz dosyalık bir proje ilk seferde de göz açıp kapayıncaya kadar biter.

## Kaynaklar

1. Sublime, kalıcı hariç tutma isteği: <https://forum.sublimetext.com/t/permanent-exclude-filter-in-preferences-sublime-settings/15222>
2. VS Code 1.73, *Exclude Folder from Search*: <https://code.visualstudio.com/updates/v1_73>
3. ripgrep kılavuzu, otomatik süzme: <https://github.com/BurntSushi/ripgrep/blob/master/GUIDE.md>
4. JetBrains, projeden bağımsız hariç tutma isteği: <https://intellij-support.jetbrains.com/hc/en-us/community/posts/206702725/comments/206536609>
5. Visual Studio, *Find in Files*: <https://learn.microsoft.com/en-us/visualstudio/ide/find-in-files>
