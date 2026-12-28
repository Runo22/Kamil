#include "core/i18n.h"
#include "core/notes.h"
#include "core/text.h"
#include "core/when.h"
#include "test.h"

using namespace kamil;

namespace {

const std::vector<std::wstring> kProjects = {L"SensorUI", L"Flight-Model", L"Kamil"};
const Moment kMonday{make_day(2026, 12, 28), 10 * 60 + 40};  // a Monday, 10:40

// "text | day time ! #tag" as it was understood.
std::wstring understood(const wchar_t* typed, Moment now = kMonday) {
    const NoteDraft d = read_note(typed, now, kProjects);
    std::wstring s = d.text + L" |";
    if (d.due != kNoDay) s += L" " + iso_day(d.due);
    if (d.time != kNoTime) s += L" " + time_text(d.time);
    if (d.priority) s += L" !";
    if (!d.tag.empty()) s += L" #" + d.tag;
    return s;
}

void check(const wchar_t* typed, const wchar_t* expected, Moment now = kMonday) {
    const std::wstring got = understood(typed, now);
    if (got != expected) {
        std::printf("  FAIL \"%s\"\n       got      %s\n       expected %s\n", narrow(typed).c_str(), narrow(got).c_str(), narrow(expected).c_str());
        ++kt::failures();
    }
}

}  // namespace

TEST(when_calendar) {
    CHECK_EQ(make_day(1970, 1, 1), 0);
    CHECK_EQ(weekday(make_day(2026, 12, 28)), 0);
    CHECK_EQ(weekday(make_day(2027, 1, 3)), 6);
    CHECK_EQ(make_day(2026, 2, 29), kNoDay);
    CHECK(make_day(2028, 2, 29) != kNoDay);
    CHECK_EQ(make_day(2026, 13, 1), kNoDay);
    const CivilDay c = civil(make_day(2027, 1, 15));
    CHECK(c.year == 2027 && c.month == 1 && c.day == 15);
    CHECK_EQ(iso_day(make_day(2027, 1, 5)), std::wstring(L"2027-01-05"));
    CHECK(parse_iso_day(L"2027-01-05") == std::optional<Day>(make_day(2027, 1, 5)));
    CHECK(!parse_iso_day(L"2027-1-05"));
    CHECK(!parse_iso_day(L"2027-02-30"));
    CHECK(!parse_iso_day(L"2027-01-05 "));
    CHECK(parse_clock(L"09:05") == std::optional<int>(545));
    CHECK(!parse_clock(L"24:00"));
    CHECK(!parse_clock(L"9:05"));
}

TEST(when_turkish) {
    // The day stands in the middle of a Turkish sentence.
    check(L"Ahmet'i yarın ara", L"Ahmet'i ara | 2026-12-29");
    check(L"kartı yarın 14:30 dene ! #sen", L"kartı dene | 2026-12-29 14:30 ! #SensorUI");
    check(L"raporu cumaya kadar bitir", L"raporu bitir | 2027-01-01");
    check(L"raporu cuma gönder", L"raporu gönder | 2027-01-01");
    check(L"toplantı haftaya salı 14:30", L"toplantı | 2027-01-05 14:30");
    check(L"Ahmet'i 3 gün sonra ara", L"Ahmet'i ara | 2026-12-31");
    check(L"lisansı yenile 15 ocak !", L"lisansı yenile | 2027-01-15 !");
    check(L"lisansı 15 ocağa kadar yenile", L"lisansı yenile | 2027-01-15");
    check(L"bugün süt al", L"süt al | 2026-12-28");
    check(L"yarına kadar teklif ver", L"teklif ver | 2026-12-29");
    check(L"öbür gün dişçi 9:30", L"dişçi | 2026-12-30 09:30");
    check(L"haftaya kabloları sipariş et", L"kabloları sipariş et | 2027-01-04");
    check(L"gelecek hafta çarşamba sunum", L"sunum | 2027-01-06");
    check(L"önümüzdeki cuma sunum", L"sunum | 2027-01-01");
    check(L"hafta sonu yedek al", L"yedek al | 2027-01-02");
    check(L"ay sonuna kadar fatura", L"fatura | 2026-12-31");
    check(L"ayın 15'ine kadar ödeme", L"ödeme | 2027-01-15");
    check(L"ayın 30'unda ödeme", L"ödeme | 2026-12-30");
    check(L"bu hafta dokümanı bitir", L"dokümanı bitir | 2027-01-01");
    check(L"yarın akşam 8'de Mehmet'i ara", L"Mehmet'i ara | 2026-12-29 20:00");
    check(L"cuma 3'te toplantı", L"toplantı | 2027-01-01 15:00");
    check(L"cuma sabahı çıkış", L"çıkış | 2027-01-01 09:00");
    check(L"bu akşam ekmek al", L"ekmek al | 2026-12-28 18:00");
    check(L"20 dk sonra çay", L"çay | 2026-12-28 11:00");
    check(L"20dk sonra çay", L"çay | 2026-12-28 11:00");
    check(L"yarım saat sonra fırını kapat", L"fırını kapat | 2026-12-28 11:10");
    check(L"iki hafta sonra kontrol", L"kontrol | 2027-01-11");
    check(L"saat 3 toplantı", L"toplantı | 2026-12-28 15:00");
    check(L"09:00 toplantı", L"toplantı | 2026-12-29 09:00");  // it has passed today
    check(L"2027-02-10 teslim", L"teslim | 2027-02-10");
    check(L"teslim 10.02.2027", L"teslim | 2027-02-10");
    check(L"teslim 05.01", L"teslim | 2027-01-05");
    check(L"mayıs raporunu yarın yaz", L"mayıs raporunu yaz | 2026-12-29");
    check(L"on kabloyu cuma gönder", L"on kabloyu gönder | 2027-01-01");
    check(L"pazartesi rapor yaz", L"rapor yaz | 2027-01-04");  // said on a Monday
    check(L"sunumu bitir pazar", L"sunumu bitir | 2027-01-03");
    check(L"pazar günü yürüyüş", L"yürüyüş | 2027-01-03");
    check(L"sunumu bitir pazar ! #sen", L"sunumu bitir | 2027-01-03 ! #SensorUI");
    check(L"sunumu bitir pazar!", L"sunumu bitir | 2027-01-03 !");
    check(L"saat 14.30 toplantı", L"toplantı | 2026-12-28 14:30");
    check(L"yarın 14.30'da toplantı", L"toplantı | 2026-12-29 14:30");
    check(L"saat 10.12 toplantı", L"toplantı | 2026-12-29 10:12");
    check(L"yarın 9'da çıkış", L"çıkış | 2026-12-29 09:00");
    check(L"yarın 9da çıkış", L"çıkış | 2026-12-29 09:00");
    check(L"2 saat sonra kahve", L"kahve | 2026-12-28 12:40");
    check(L"10 dakika içinde cevap ver", L"cevap ver | 2026-12-28 10:50");
    check(L"bir ay sonra kontrol", L"kontrol | 2027-01-28");
    check(L"Cuma'ya sunum", L"sunum | 2027-01-01");
    check(L"Cuma\u2019ya sunum", L"sunum | 2027-01-01");
    check(L"31.12.2026 kapanış", L"kapanış | 2026-12-31");
    check(L"YARIN İZMİR'İ ARA", L"İZMİR'İ ARA | 2026-12-29");
    check(L"raporu gönder yarın!", L"raporu gönder | 2026-12-29 !");
    check(L"kartı dene (yarın)", L"kartı dene | 2026-12-29");
    check(L"kartı yarın, olmazsa öbür hafta dene", L"kartı olmazsa öbür hafta dene | 2026-12-29");
    check(L"yarın: rapor", L"rapor | 2026-12-29");
}

// As it is said: the hour with its part of the day, or only roughly.
TEST(when_hours) {
    const Moment noon{make_day(2026, 12, 28), 12 * 60}, four{make_day(2026, 12, 28), 16 * 60}, late{make_day(2026, 12, 28), 19 * 60}, night{make_day(2026, 12, 28), 60};
    check(L"yarın öğlen 1'de toplantı", L"toplantı | 2026-12-29 13:00");
    check(L"yarın öğle 12'de yemek", L"yemek | 2026-12-29 12:00");
    check(L"bu gece 12'de yedek al", L"yedek al | 2026-12-29 00:00");
    check(L"bu gece 11'de yedek al", L"yedek al | 2026-12-28 23:00");
    check(L"yarın gece 2'de güncelle", L"güncelle | 2026-12-30 02:00");  // the night that follows tomorrow
    check(L"bu gece 3'te güncelle", L"güncelle | 2026-12-28 03:00", night);
    check(L"cuma gece 12'de yayınla", L"yayınla | 2027-01-02 00:00");
    check(L"yarın akşam 8:30 maç", L"maç | 2026-12-29 20:30");
    check(L"yarın sabah 7.30 uçuş", L"uçuş | 2026-12-29 07:30");
    check(L"yarın gece yarısı yedek", L"gece yarısı yedek | 2026-12-29");
    // Without a day: the next one.
    check(L"akşam 8'de ara", L"ara | 2026-12-28 20:00");
    check(L"akşam 8 gibi ara", L"ara | 2026-12-28 20:00");
    check(L"sabah 9'da mail at", L"mail at | 2026-12-29 09:00");
    check(L"gece 11'de kapat", L"kapat | 2026-12-28 23:00");
    check(L"akşama ekmek al", L"ekmek al | 2026-12-28 18:00");
    check(L"akşama kadar bitir", L"bitir | 2026-12-28 18:00");
    check(L"akşama kadar bitir", L"bitir | 2026-12-28", late);  // it is evening already
    check(L"bu akşam ekmek al", L"ekmek al | 2026-12-28", late);
    check(L"sabaha kadar yetiştir", L"yetiştir | 2026-12-29 09:00");
    // Roughly.
    check(L"saat 5 gibi ara", L"ara | 2026-12-28 17:00");
    check(L"yarın 5 gibi ara", L"ara | 2026-12-29 17:00");
    check(L"yarın 14:30 civarı ara", L"ara | 2026-12-29 14:30");
    // With a dot, as Turkish writes it; versions and dates are none.
    check(L"perşembe 14.30 toplantı", L"toplantı | 2026-12-31 14:30");
    check(L"yarın 9.30 toplantı", L"toplantı | 2026-12-29 09:30");
    check(L"15 ocak 10.00 demo", L"demo | 2027-01-15 10:00");
    check(L"cuma 3.10 python dene", L"3.10 python dene | 2027-01-01");
    check(L"cuma 12.10 sürümünü çıkar", L"12.10 sürümünü çıkar | 2027-01-01");
    check(L"cuma 10.12.0.4 adresini dene", L"10.12.0.4 adresini dene | 2027-01-01");
    // Nobody means the night with "3:30"; "03:30" says it.
    check(L"yarın 3:30 toplantı", L"toplantı | 2026-12-29 15:30");
    check(L"yarın 03:30 yedek", L"yedek | 2026-12-29 03:30");
    check(L"yarın 6:30 uçuş", L"uçuş | 2026-12-29 06:30");
    // An hour of today that has passed is the evening's.
    check(L"bugün 9'da çık", L"çık | 2026-12-28 21:00", four);
    check(L"bugün 9'da çık", L"çık | 2026-12-28 21:00", noon);
    check(L"bugün 11'de çık", L"çık | 2026-12-28 11:00");
}

TEST(when_english) {
    check(L"call Bob tomorrow", L"call Bob | 2026-12-29");
    check(L"review next friday", L"review | 2027-01-08");
    check(L"send report by friday", L"send report | 2027-01-01");
    check(L"call Bob on monday at 14:30", L"call Bob | 2027-01-04 14:30");
    check(L"call Bob in 3 days", L"call Bob | 2026-12-31");
    check(L"fix it next week", L"fix it | 2027-01-04");
    check(L"tea in 20 minutes", L"tea | 2026-12-28 11:00");
    check(L"backup 5 january", L"backup | 2027-01-05");
}

TEST(when_not_a_day) {
    for (const wchar_t* s : {L"hafta sonuçlarını derle", L"31 şubat deneme", L"IP 10.0.0.5, port 5938", L"pazar araştırması yap", L"pazara gidip meyve al",
                             L"yarınki toplantı için slayt", L"bugünkü logları incele", L"Python 3.10 sürümüne geç", L"main.cpp:120 satırına bak",
                             L"main.cpp:12:30 hatası", L"192.168.1.50 cihazını dene", L"10.12.0.4 adresini dene", L"\"yarın\" kelimesini çevir", L"yarın",
                             L"dikkat! kart sıcak", L"C# derleyicisini güncelle", L"Ocak raporunu yaz", L"v2.1 yayınla", L"5 kt hız testi",
                             L"Mart hedeflerini gözden geçir", L"aynı hatayı tekrar dene", L"salıncak tamir", L"cumartesiye kadar", L"C:\\yarın\\cuma.txt sil",
                             L"feature/cuma dalını birleştir", L"bir ayarı değiştir", L"iki saatlik iş", L"on", L"", L"  ",
                             // How long, not when.
                             L"motoru 1 saat 5 dakika çalıştır", L"testi 2 saat 30 dakika koştur", L"24 saat 7 gün log al", L"saat 5 dakika kaç saniye", L"iki saat 15 dk bekle",
                             // Again and again, or on several days: no task of one day, and no word is lost.
                             L"her pazartesi rapor", L"her gün 14:30 yedek al", L"her sabah 9'da ilaç", L"cuma ve cumartesi nöbet", L"her hafta cuma rapor",
                             L"akşam yemeği hazırla", L"sabah raporu şablonu", L"gece modunu ekle", L"akşam 5 kişi gelecek"})
        check(s, (std::wstring(trim(s)) + L" |").c_str());
}

TEST(when_week_edges) {
    const Moment sun{make_day(2027, 1, 3), 720}, sat{make_day(2027, 1, 2), 720}, fri{make_day(2027, 1, 1), 720};
    check(L"yarın dene", L"dene | 2027-01-04", sun);
    check(L"haftaya dene", L"dene | 2027-01-04", sun);
    check(L"hafta sonu dene", L"dene | 2027-01-03", sun);
    check(L"hafta sonu dene", L"dene | 2027-01-02", sat);
    check(L"cuma dene", L"dene | 2027-01-08", fri);
    check(L"bu cuma dene", L"dene | 2027-01-01", fri);
    check(L"bu hafta dene", L"dene | 2027-01-03", sat);
    check(L"20 dk sonra dene", L"dene | 2027-01-04 00:10", Moment{make_day(2027, 1, 3), 1430});  // over midnight
    check(L"bir ay sonra dene", L"dene | 2027-02-28", Moment{make_day(2027, 1, 31), 600});       // no 31 February
}

// The text of the edit field gives the same note again.
TEST(when_round_trip) {
    set_language(Lang::Tr);
    for (const wchar_t* raw : {L"kartı yarın 14:30 dene ! #sen", L"lisansı yenile 15 ocak !", L"raporu cuma gönder", L"bugün süt al", L"ahmet 26.12.2026",
                               L"uzak iş 2028-03-01", L"toplantı haftaya salı 14:30", L"sunum pazar", L"sunum pazar 14:30 !", L"tarihsiz iş !"}) {
        for (const Lang lang : {Lang::Tr, Lang::En}) {
            set_language(lang);
            const NoteDraft a = read_note(raw, kMonday, kProjects);
            Note n;
            n.text = a.text;
            n.priority = a.priority;
            n.tag = a.tag;
            n.due = a.due;
            n.time = a.time;
            const std::wstring words = note_words(n, kMonday);
            check(words.c_str(), understood(raw).c_str());
        }
    }
    set_language(Lang::En);
}

TEST(when_labels) {
    set_language(Lang::Tr);
    auto longer = [](const wchar_t* typed) {
        const NoteDraft d = read_note(typed, kMonday, {});
        return due_label_long(d.due, d.time, kMonday);
    };
    CHECK_EQ(longer(L"x yarın"), std::wstring(L"Yarın, Salı"));
    CHECK_EQ(longer(L"x cuma"), std::wstring(L"Cuma, 1 Ocak"));
    CHECK_EQ(longer(L"x haftaya salı 14:30"), std::wstring(L"Haftaya Salı, 5 Ocak 14:30"));
    CHECK_EQ(longer(L"x 15 ocak"), std::wstring(L"15 Ocak Cuma"));
    CHECK_EQ(longer(L"x bugün"), std::wstring(L"Bugün"));
    CHECK_EQ(longer(L"x 1 eylül 2027"), std::wstring(L"1 Eylül 2027 Çarşamba"));

    const Day today = kMonday.day;
    CHECK_EQ(due_label(today, kNoTime, kMonday), std::wstring(L"Bugün"));
    CHECK_EQ(due_label(today, 870, kMonday), std::wstring(L"14:30"));
    CHECK_EQ(due_label(today + 1, 870, kMonday), std::wstring(L"Yarın 14:30"));
    CHECK_EQ(due_label(today + 4, kNoTime, kMonday), std::wstring(L"Cuma"));
    CHECK_EQ(due_label(today + 7, kNoTime, kMonday), std::wstring(L"4 Ocak"));
    CHECK_EQ(due_label(today - 1, kNoTime, kMonday), std::wstring(L"Dün"));
    CHECK_EQ(due_label(today - 2, kNoTime, kMonday), std::wstring(L"2 gün geç"));
    CHECK_EQ(due_label(kNoDay, kNoTime, kMonday), std::wstring());
    set_language(Lang::En);
    CHECK_EQ(due_label(today + 1, kNoTime, kMonday), std::wstring(L"Tomorrow"));
}
