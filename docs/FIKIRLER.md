# Kamil'e eklenebilecekler

> 2026-12-31'de benzer başlatıcılar ve araçlar tarandı: Raycast mağazası (kurulum sayılarıyla), Flow Launcher'ın yaklaşık 236 eklentisi,
> PowerToys ile Command Palette'in 122 eklentisi, Listary, DevToys, Alfred, Fluent Search, Ditto, espanso. Kamil'de olanlar ve
> [bilinçli olarak yapılmayacaklar](TASARIM.md#113-bilinçli-olarak-yapılmayacaklar) elendi. Hiçbiri henüz kararlaştırılmadı.

**Ölçüt:** internetsiz çalışır, C++/CMake ve COM portlu günlük işte her gün işe yarar, yazmadan ya da bir iki kelimeyle biter, tek
exe'yi ve boştaki sıfır yükü bozmaz. Büyüklük: K küçük, O orta.

## Önerilenler, sırayla

| # | Ne | Kamil'de nasıl olur | Kim kullanıyor | İş |
|---|---|---|---|---|
| 1 | **Takılanı kapat, kilitleyeni bul** | `kapat debugger` programı kapatır. Dosyada `Ctrl+K` → *Kim kullanıyor?*. Build `LNK1168` ile düşünce kartta: *Uygulama.exe açık → Kapat ve yeniden derle*. `port 8080` portu tutanı gösterir | *Kill Process* Raycast'in en çok kurulan eklentisi (yaklaşık 895 bin); Flow'da yerleşik; PowerToys'ta *File Locksmith*. Microsoft `LNK1168` için ayrı bir araç (Handle, Process Explorer) öneriyor | K-O |
| 2 | **COM port takılınca haber** | Kart: *COM7 takıldı, USB Serial (CP210x)*, düğmeleri *Kopyala* ve *Terminalde aç*. `com` yazınca hangi port hangi cihaz | Yalnız bunun için yazılmış birkaç ayrı araç var (Serial Port Notifier, PopCom, poe_folk). Flow ve Command Palette listelerinde karşılığına rastlamadık | K |
| 3 | **Windows ayarları ve sistem komutları** | `aygıt yöneticisi`, `bluetooth`, `ses`, `ortam değişkenleri` o sayfayı açar; `kilitle`, `uyut`, `yeniden başlat` (onaylı), geri dönüşümü boşalt | Flow ve PowerToys'ta yerleşik | K |
| 4 | **Aç / Kaydet penceresinde Kamil** | Bir programda *Aç* ya da *Farklı kaydet* açıkken Kamil'den proje ya da klasör seçince o pencere oraya gider | Listary'nin öne çıkardığı özellik; QuickSwitch (AutoHotkey) ve Flow'un *DirQuickJump*'ı aynı işi yapıyor | O |
| 5 | **Yeni indirilen ilk satırda** | İndirme bitince Kamil'i aç: *Yeni indirilen: firmware_v2.zip*, `Enter` açar. Kopyalanan yol ve takılan USB ile aynı yer | Raycast *Downloads Manager* 94 bin; Command Palette *Downloads* | K |
| 6 | **Açık pencereye geç** | `sensor` yazınca açık Visual Studio penceresi de sonuçtur; `Enter` onu öne getirir | PowerToys, Flow (*Window Walker*) ve Fluent Search'te yerleşik | O |
| 7 | **Kopyalanana göre öneri** | JSON kopyalandıysa *biçimlendir*, base64 ise *çöz*, `01 02 FF` ise C dizisi, CRC ve toplam; dosyada SHA-256 | DevToys'un *Smart Detection*'ı; Raycast *Format JSON* 113 bin | O |
| 8 | **Uyanık tut** | Uzun test ya da flash sürerken bilgisayar uyumaz: *1 saat*, *build bitene kadar*, *kapatana kadar* | Raycast *Coffee* 176 bin; PowerToys *Awake*; Flow *Caffeine* | K |
| 9 | **Projede metin ara** | Projede `Ctrl+K` → *İçinde ara*; sonuç `dosya:satır`, `Enter` satırı açar. VS Code kuruluysa onun `rg.exe`'siyle | Flow *GrepFlow* | O |
| 10 | **Koddaki TODO'lar** | Projelerdeki `TODO` / `FIXME` satırları notların yanında bir liste ([Notlar belgesinden](notlar/NOTLAR.md#sonra-eklenebilecekler)) | Bizim fikrimiz | O |

**Neden bu sıra:** 1, 2 ve 3 belgelenmiş Windows arayüzleriyle küçük işler ve Kamil'de zaten olan parçalara oturuyor (VS build
çıktısı, COM port listesi, kartlar). 4 en çok fare tıklamasını kısaltan iş, ama özel pencere kullanan programlarda çalışmaz. 9'da
`rg.exe`'nin yeri VS Code sürümüne göre değişiyor.

**Sonraya:** *COM7'yi hangi program tutuyor* çok işe yarardı, ama bulduğumuz tek yol belgelenmemiş bir Windows arayüzü ve
çoğu durumda yönetici izni istiyor. Küçükler: pencereyi üstte tut (PowerToys *Always On Top*), ekrandan renk al
(Raycast'te ikinci sırada, 726 bin; işin arayüz çizimi değilse az lazım olur).

## Bakıldı, olmasın

| Konu | Neden |
|---|---|
| Yapay zekâ, çeviri, web araması, Spotify, döviz, hava durumu | İnternet ister |
| Pano geçmişi, yazarken metin genişletme (Ditto, espanso) | `Win+V` var; sık kullanılan komut ve metinler bilgi notunda durur, `Enter` kopyalar |
| Ekrandan metin oku (OCR) | Windows'un OCR arayüzü paketlenmemiş programı resmen desteklemiyor; Kamil tek exe |
| Zamanlayıcı, pomodoro | `not çay 20 dk sonra` aynı işi yapıyor |
| Eklenti mağazası | Sadelik ve internetsizlik hedefiyle çelişir |

## Kaynaklar

- Raycast, en çok kurulanlar: <https://www.raycast.com/store/popular>
- Flow Launcher eklentileri: <https://flowlauncher.com/plugins>
- PowerToys araçları: <https://learn.microsoft.com/windows/powertoys/>, Command Palette eklentileri: <https://microsoft.github.io/CmdPal-Extensions/>
- Listary: <https://www.listary.com/>, *Quick Save & Open*: <https://www.listary.com/feature/quick-save-and-open>, QuickSwitch: <https://github.com/gepruts/QuickSwitch>
- DevToys: <https://devtoys.app/>, Fluent Search: <https://fluentsearch.net/>, Ditto: <https://github.com/sabrogden/Ditto>, espanso: <https://espanso.org/>
- COM port habercileri: <https://www.tomshardware.com/how-to/detect-com-port-windows-serial-port-notifier>, <https://github.com/avishorp/PopCom>, <https://github.com/lime45/poe_folk>
- `LNK1168`: <https://learn.microsoft.com/en-us/cpp/error-messages/tool-errors/linker-tools-error-lnk1168>; bir dosyayı kimin tuttuğunu bulmak: <https://devblogs.microsoft.com/oldnewthing/20120217-00/?p=8283>
- OCR sınırı: <https://learn.microsoft.com/uwp/api/windows.media.ocr>
