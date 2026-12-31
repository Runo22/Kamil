# Kamil'e eklenebilecekler

> 2026-12-31'de benzer başlatıcılar ve araçlar tarandı: Raycast mağazası (kurulum sayılarıyla), Flow Launcher'ın yaklaşık 236 eklentisi,
> PowerToys ile Command Palette'in 122 eklentisi, Listary, DevToys, Alfred, Fluent Search, Ditto, espanso. Kamil'de olanlar ve
> [bilinçli olarak yapılmayacaklar](TASARIM.md#113-bilinçli-olarak-yapılmayacaklar) elendi.

**Ölçüt:** internetsiz çalışır, C++/CMake ve kartlarla geçen günde işe yarar, yazmadan ya da bir iki kelimeyle biter, tek exe'yi ve
boştaki sıfır yükü bozmaz. Büyüklük: K küçük, O orta.

## Yapıldı (2026-12-31)

USB sürücüler; `kill`, dosyayı kim kullanıyor, `LNK1168` kartı, `port`; `ip` ile IP değiştirme; `path`; `pc`, `com`, `aygıt`; Windows ayar
sayfaları. Anlatımı: [README](../README.md#bu-bilgisayar-ip-path-kill-pc-com).

Kullanıcı eledi: Bluetooth ve indirilenler (PC internetsiz), kilitle ve uyut (`Win+L` var).

## Sırada, bu sırayla

| # | Ne | Kamil'de nasıl olur | Neden | İş |
|---|---|---|---|---|
| 1 | **COM port takılınca kart** | *COM7 takıldı, CP2102N*, düğmesi *Kopyala*. Yeni takılan kart Kamil açılınca ilk satır | Yalnız bunun için yazılmış ayrı araçlar var (PopCom, poe_folk). Kart ve port listesi artık hazır | K |
| 2 | **COM7'yi kim tutuyor?** | `com` satırında `Ctrl+K` → *Kim kullanıyor?* → kapat. Aynı yol *bu klasörü kim tutuyor?* için de çalışır | *Access denied*'ın ilacı; bugün ayrı araç (Process Explorer) öneriliyor. Yolu belgelenmemiş bir Windows arayüzü, ayrı bir süreçte çalıştırılıp denenmeli | O |
| 3 | **Kartın IP'sini bul** | `ip tara`: bu ağda yanıt verenler, MAC adresi ve üreticisiyle; `Enter` kopyalar | IP'si bilinmeyen kart için; Angry IP Scanner'ın yaptığı işin küçüğü. Yalnız kendi ağında ve istenince | K-O |
| 4 | **Aç / Kaydet penceresinde Kamil** | Bir programda *Aç* ya da *Farklı kaydet* açıkken Kamil'den klasör seçince o pencere oraya gider | En çok fare tıklamasını kısaltan iş. Listary'nin öne çıkan özelliği; özel pencere kullanan programlarda çalışmaz | O |
| 5 | **Projede metin ara** | Projede `Ctrl+K` → *İçinde ara*; sonuç `dosya:satır`, `Enter` satırı açar | Flow *GrepFlow*. VS Code kuruluysa onun `rg.exe`'siyle | O |
| 6 | **Uyanık tut** | Uzun test ya da flash sürerken bilgisayar uyumaz: *build bitene kadar*, *kapatana kadar* | Raycast *Coffee* 176 bin; PowerToys *Awake* | K |
| 7 | **Kopyalanan baytlar** | `01 02 FF` kopyalıysa C dizisi, CRC-16/32, toplam; JSON ise biçimlendir | DevToys *Smart Detection*; Raycast *Format JSON* 113 bin | O |
| 8 | **Koddaki TODO'lar** | Projelerdeki `TODO` / `FIXME` satırları notların yanında bir liste ([Notlar belgesinden](notlar/NOTLAR.md#sonra-eklenebilecekler)) | Bizim fikrimiz | O |
| 9 | **Açık pencereye geç** | Program adını yazınca açık penceresi de sonuçtur | PowerToys ve Fluent Search'te var. `kill` listesinde *Penceresini öne getir* şimdiden var | K |

**Neden bu sıra:** 1-3 kart ve seri portla çalışanın sık yaşadığı şeyler; taranan listelerde bunlara rastlanmadı. 4 her programda yarar.
5 ve 8 VS Code'da da yapılabiliyor. Küçükler: pencereyi üstte tut (PowerToys *Always On Top*), ekrandan renk al (Raycast'te ikinci sırada, 726 bin;
işin arayüz çizimi değilse az lazım olur).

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
- COM portu kim tutuyor: <https://industry.panasonic.com/global/en/products/motor/fa-motor/ac-servo/panaterm-v7/note>, <https://aggsoft.com/serial-port-monitor/com-port-errors.htm>
- Ağ taraması: <https://github.com/angryip/ipscan>
- `LNK1168`: <https://learn.microsoft.com/en-us/cpp/error-messages/tool-errors/linker-tools-error-lnk1168>; bir dosyayı kimin tuttuğunu bulmak: <https://devblogs.microsoft.com/oldnewthing/20120217-00/?p=8283>
- netsh ve ayar sayfaları: <https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/netsh-interface>, <https://learn.microsoft.com/en-us/windows/apps/develop/launch/launch-settings>
- OCR sınırı: <https://learn.microsoft.com/uwp/api/windows.media.ocr>
