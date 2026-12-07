# Windows'taki kodlama asistanı oturumu için başlangıç mesajı

Aşağıdaki bloğu Windows PC'de, Kamil klasöründe açılan kodlama asistanı oturumuna olduğu gibi yapıştır.

```text
Kamil'in UI v2'sini uygulayacağız. Benimle Türkçe konuş.

Hazırlık:
- git fetch && git checkout ui-v2  (Mac'te hazırlanan tasarım bu branch'te)
- Önce şunları oku: docs/ui-v2/UI_V2.md (ölçüler, renkler, kısayollar, aktarım planı ve dikkat edilecekler),
  docs/TASARIM.md (hedefler: H1 < 15 ms açılış, offline, tek exe), README.md (mevcut kısayollar).
- docs/ui-v2/prototype.html hedef görünüm: tek dosya, internetsiz. Edge'de aç, üstteki senaryo düğmeleriyle
  her durumu gör. Kamil'in çizimi buna benzemeli (birebir piksel değil, düzen ve ölçüler).

Kurallar:
- Öncelik Windows 10 22H2 / 11 ve tamamen offline çalışma. Yeni bağımlılık ya da ağ çağrısı ekleme.
- Mevcut kısayolların hepsi aynen çalışmaya devam etmeli. Kullanıcının settings.yaml'daki komut kısayolları
  Kamil'in kendi tuşlarından önce gelir (bugünkü gibi).
- Yeni tuşlar: Ctrl+I önizleme, Ctrl+P / Ctrl+Shift+P tür filtresi, F1 kısayol sayfası, Alt basılı tutma.
- Arayüz metinleri loc(İngilizce, Türkçe) ile; yeni ayar varsa settings_schema.cpp'ye ekle (ör. appearance.preview),
  settings.example.yaml ve README'deki ilgili bölümleri güncelle.
- UI thread'i diske ya da ağ yoluna asla beklemez: önizlemedeki dosya içeriği arka planda okunur
  (sadece metin dosyaları, ilk ~4 KB).

Sıra (UI_V2.md'deki "Direct2D'ye aktarım planı"), her adım ayrı commit:
1. Ölçüler, renkler, satır çizimi (tek satır başlık + alt başlık, sağda etiketler / takma ad / tür), nötr seçim
2. Bölüm başlıkları ("Muhtemelen şimdi", "Son kullanılanlar", "Sonuçlar" + sayı)
3. Alt çubuk: solda bağlam, sağda "birincil eylem ↵ │ Eylemler Ctrl K" hapı; Alt basılıyken Alt harfleri ve
   satır numaraları; başlıkta bağlam ipucu (Tamamla Tab / İçine gir \)
4. Yüzen eylem paneli (Ctrl+K ve show_list() ile açılan bütün seçim listeleri); panel açıkken pencere onu
   sığdıracak kadar uzar
5. Tür filtresi (başlıkta düğme + menü; pencere her açıldığında "Tümü"ne döner)
6. Önizleme paneli (Ctrl+I; pencere 920'ye genişler, solda liste 340)
7. F1 kısayol sayfası

Her adımdan sonra:
- cmake --preset x64-debug && cmake --build --preset x64-debug && ctest --preset x64-debug
- Kamil.exe'yi çalıştır (çalışan eski Kamil varsa önce onu kapat), pencereyi aç ve ekran görüntüsü alarak
  prototiple karşılaştır: koyu ve açık tema, %100 ve %150 ölçek.
- Neyi değiştirdiğini ve ekranda ne gördüğünü kısaca yaz, sonra bir sonraki adıma geç.

Bunlar bitince ayrı commit'lerle sonraki adım: UI_V2.md'deki "Sonraki adım: dönüşümler" (havacılık birimleri,
sayı ve epoch dönüşümü; para birimi yok). Saf C++ olarak src/core/units.{h,cpp}, birim testleriyle
(Linux CI'da da koşar), sonra arama sonuçlarının başında dönüşüm kartı.

Push etmeden önce bana sor.
```
