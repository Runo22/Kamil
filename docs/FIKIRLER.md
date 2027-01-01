# Kamil'e eklenebilecekler

> 2026-12-31'de benzer başlatıcılar ve araçlar tarandı: Raycast mağazası (kurulum sayılarıyla), Flow Launcher'ın yaklaşık 236 eklentisi,
> PowerToys ile Command Palette'in 122 eklentisi, Listary, DevToys, Alfred, Fluent Search, Ditto, espanso. Kamil'de olanlar ve
> [bilinçli olarak yapılmayacaklar](TASARIM.md#113-bilinçli-olarak-yapılmayacaklar) elendi.

**Ölçüt:** internetsiz çalışır, C++/CMake ve kartlarla geçen günde işe yarar, yazmadan ya da bir iki kelimeyle biter, tek exe'yi ve
boştaki sıfır yükü bozmaz. Büyüklük: K küçük, O orta.

## Yapıldı

**2026-12-31:** USB sürücüler; `kill`, dosyayı kim kullanıyor, `LNK1168` kartı, `port`; `ip` ile IP değiştirme; `path`; `pc`, `com`, `aygıt`;
Windows ayar sayfaları. Anlatımı: [README](../README.md#bu-bilgisayar-ip-path-kill-pc-com).

**2027-01-01:** kartın IP'sini bulmak ([`ip tara`](../README.md#ağdaki-kartlar-ip-tara)),
[Aç / Kaydet penceresinde Kamil](../README.md#aç--kaydet-penceresinde), [dosyaların içinde arama ve hariç tutulanlar](arama/METIN_ARAMA.md).

Kullanıcı eledi: Bluetooth ve indirilenler (PC internetsiz), kilitle ve uyut (`Win+L` var).

## Sırada, bu sırayla

| # | Ne | Kamil'de nasıl olur | Neden | İş |
|---|---|---|---|---|
| 1 | **Koddaki TODO'lar** | Projelerdeki `TODO` / `FIXME` satırları notların yanında bir liste ([Notlar belgesinden](notlar/NOTLAR.md#sonra-eklenebilecekler)) | Metin araması artık hazır: aynı motor, aynı *Hariç* listesi | K |
| 2 | **Uyanık tut** | Uzun test ya da flash sürerken bilgisayar uyumaz: *build bitene kadar*, *kapatana kadar* | Raycast *Coffee* 176 bin; PowerToys *Awake* | K |
| 3 | **Açık pencereye geç** | Program adını yazınca açık penceresi de sonuçtur | PowerToys ve Fluent Search'te var. `kill` listesinde *Penceresini öne getir* şimdiden var | K |
| 4 | **Kopyalanan baytlar** | `01 02 FF` kopyalıysa C dizisi, CRC-16/32, toplam; JSON ise biçimlendir | DevToys *Smart Detection*; Raycast *Format JSON* 113 bin | O |
| 5 | **COM port takılınca kart** | *COM7 takıldı, CP2102N*, düğmesi *Kopyala*. Yeni takılan kart Kamil açılınca ilk satır | Kullanıcı "çok port kullanmam" dedi: ihtiyaç doğarsa | K |
| 6 | **COM7'yi kim tutuyor?** | `com` satırında `Ctrl+K` → *Kim kullanıyor?* → kapat | *Access denied*'ın ilacı; aynı nedenle sona kaldı. Yolu belgelenmemiş bir Windows arayüzü, ayrı bir süreçte denenmeli | O |

Küçükler: pencereyi üstte tut (PowerToys *Always On Top*), ekrandan renk al (Raycast'te ikinci sırada, 726 bin; işin arayüz çizimi değilse
az lazım olur).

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
