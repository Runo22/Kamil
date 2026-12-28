#include "core/i18n.h"
#include "core/notes.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;

namespace {

const Moment kNow{make_day(2026, 12, 28), 10 * 60 + 40};  // Monday

Note task(const wchar_t* text, Day due = kNoDay, int time = kNoTime, bool priority = false, NoteState state = NoteState::Todo) {
    Note n;
    n.text = text;
    n.due = due;
    n.time = time;
    n.priority = priority;
    n.state = state;
    return n;
}

const char* kFile =
    "# Yapılacak\r\n"
    "- [/] ! COM port zaman aşımını düzelt #SensorUI @2026-12-28\r\n"
    "      Zaman aşımı 500 ms.\r\n"
    "- [ ] Test planı toplantısı @2026-12-28 14:15\r\n"
    "- [~] Lisans cevabı\r\n"
    "\r\n"
    "Buraya kendi yazdığım bir satır.\r\n"
    "\r\n"
    "# Bilgi notları\r\n"
    "- Flash komutu\r\n"
    "  py D:\\tools\\flash.py --port COM7\r\n"
    "\r\n"
    "    --verify\r\n"
    "\r\n"
    "# Bitti\r\n"
    "- [x] Seri port günlüğünü temizle (2026-12-28 09:12)\r\n";

const Note* named(const std::vector<Note>& notes, const wchar_t* text) {
    for (const auto& n : notes)
        if (n.text == text) return &n;
    return nullptr;
}

std::wstring order(const std::vector<Note>& notes) {
    std::wstring s;
    for (const auto& n : notes) s += (s.empty() ? L"" : L", ") + n.text;
    return s;
}

}  // namespace

TEST(notes_read_file) {
    NoteBook b;
    b.load(kFile);
    const auto notes = b.notes();
    CHECK_EQ(notes.size(), size_t(5));
    const Note* com = named(notes, L"COM port zaman aşımını düzelt");
    CHECK(com != nullptr);
    if (com) {
        CHECK(com->state == NoteState::Doing && com->priority && !com->info);
        CHECK_EQ(com->tag, std::wstring(L"SensorUI"));
        CHECK_EQ(com->due, make_day(2026, 12, 28));
        CHECK_EQ(com->time, kNoTime);
        CHECK_EQ(com->body, std::wstring(L"Zaman aşımı 500 ms."));
        CHECK_EQ(b.line_of(com->id), 2);
    }
    const Note* plan = named(notes, L"Test planı toplantısı");
    CHECK(plan && plan->time == 14 * 60 + 15 && plan->state == NoteState::Todo && !plan->priority);
    const Note* wait = named(notes, L"Lisans cevabı");
    CHECK(wait && wait->state == NoteState::Waiting && wait->due == kNoDay);
    const Note* flash = named(notes, L"Flash komutu");
    CHECK(flash && flash->info);
    CHECK(flash && flash->body == L"py D:\\tools\\flash.py --port COM7\n\n  --verify");
    const Note* done = named(notes, L"Seri port günlüğünü temizle");
    CHECK(done && done->state == NoteState::Done && done->done_day == make_day(2026, 12, 28) && done->done_time == 9 * 60 + 12);
}

TEST(notes_file_stays_as_written) {
    NoteBook b;
    b.load(kFile);
    CHECK_EQ(b.save(), std::string(kFile));
    // LF, BOM, "*" bullets, odd spacing, headings of the user's own: all kept.
    const char* own = "\xEF\xBB\xBFGiriş metni\n\n## Ev\n* [ ]  süt   al  \n+ [X] fatura\n\t- alt madde\n- [link](http://a.b)\n- [a] kutu değil\n---\n";
    b.load(own);
    CHECK_EQ(b.save(), std::string(own));
    CHECK_EQ(b.notes().size(), size_t(3));  // milk, bill, and the link as a plain note
    // Changing one leaves the lines of the others alone.
    auto notes = b.notes();
    const Note* bill = named(notes, L"fatura");
    CHECK(bill && bill->body == L"- alt madde");
    if (bill) {
        Note n = *bill;
        n.priority = true;
        CHECK(b.change(n));
        CHECK(b.save().find("* [ ]  süt   al  \n- [x] ! fatura\n      - alt madde\n") != std::string::npos);
    }
}

// A file in another encoding: what Kamil does not change keeps its bytes.
TEST(notes_not_utf8) {
    const std::string ansi = "- [ ] \xFE\xF6yle bir i\xFE\r\n\xDDlk sat\xFDr\r\n- [ ] ikinci\r\n      alt sat\xFDr\r\n";
    NoteBook b;
    b.load(ansi);
    CHECK_EQ(b.save(), ansi);
    CHECK_EQ(b.notes().size(), size_t(2));
    b.add(task(L"yeni"));
    CHECK(b.save().find("\xFE\xF6yle bir i\xFE\r\n\xDDlk sat\xFDr\r\n- [ ] ikinci\r\n      alt sat\xFDr\r\n") != std::string::npos);
}

TEST(notes_empty_file) {
    set_language(Lang::Tr);
    NoteBook b;
    b.load("");
    CHECK(b.empty());
    CHECK_EQ(b.save(), std::string());
    b.add(task(L"ilk iş"));
    CHECK_EQ(b.save(), std::string("# Yapılacak\r\n- [ ] ilk iş\r\n"));
    Note info = task(L"bilgi");
    info.info = true;
    info.body = L"satır 1\n\nsatır 2";
    b.add(info);
    b.add(task(L"ikinci iş", make_day(2027, 1, 5), 870, true));
    CHECK_EQ(b.save(), std::string("# Yapılacak\r\n- [ ] ! ikinci iş @2027-01-05 14:30\r\n- [ ] ilk iş\r\n\r\n# Bilgi notları\r\n- bilgi\r\n  satır 1\r\n\r\n  satır 2\r\n"));
    // Finishing moves it to "Bitti", reopening back to the top of the tasks.
    auto notes = b.notes();
    Note first = *named(notes, L"ilk iş");
    first.state = NoteState::Done;
    first.done_day = kNow.day;
    first.done_time = kNow.minute;
    CHECK(b.change(first));
    CHECK_EQ(b.save(), std::string("# Yapılacak\r\n- [ ] ! ikinci iş @2027-01-05 14:30\r\n\r\n# Bilgi notları\r\n- bilgi\r\n  satır 1\r\n\r\n  satır 2\r\n\r\n# Bitti\r\n- [x] ilk iş (2026-12-28 10:40)\r\n"));
    first.state = NoteState::Todo;
    first.done_day = kNoDay;
    first.done_time = kNoTime;
    CHECK(b.change(first));
    CHECK_EQ(order(b.notes()), std::wstring(L"ilk iş, ikinci iş, bilgi"));
    set_language(Lang::En);
}

TEST(notes_round_trip) {
    NoteBook b;
    b.load("");
    std::vector<Note> made;
    made.push_back(task(L"a !b #c d", make_day(2027, 3, 1), 0, true, NoteState::Doing));
    made.back().tag = L"SensorUI";  // the last "#" is the project, however often the file is written
    made.push_back(task(L"yalnız metin"));
    made.push_back(task(L"bekleyen", make_day(2026, 1, 1), kNoTime, false, NoteState::Waiting));
    Note done = task(L"biten (parantezli)", kNoDay, kNoTime, false, NoteState::Done);
    done.done_day = kNow.day;
    done.done_time = 5;
    made.push_back(done);
    Note info = task(L"@kişi için not");
    info.info = true;
    info.tag = L"SensorUI";
    info.body = L"  girintili\nsatır";
    made.push_back(info);
    for (auto& n : made) n.id = b.add(n);
    NoteBook c;
    c.load(b.save(), &b);
    const auto got = c.notes();
    CHECK_EQ(got.size(), made.size());
    for (const auto& n : made) {
        const Note* g = c.find(n.id);
        CHECK(g != nullptr);
        if (!g) continue;
        if (n.info) {
            CHECK_EQ(g->text, n.text);
            CHECK_EQ(g->tag, n.tag);
            CHECK_EQ(g->body, std::wstring(L"  girintili\nsatır"));
        } else {
            CHECK(*g == n);
        }
    }
}

TEST(notes_are_written_tidy) {
    NoteBook b;
    b.load("");
    CHECK_EQ(b.add(task(L"  \n ")), uint64_t(0));
    Note n = task(L" iki\nsatır  ");
    n.info = true;
    n.body = L"\n\n  a\r\n\nb\n\n";
    n.id = b.add(n);
    CHECK(b.save().find("- iki satır\r\n    a\r\n\r\n  b\r\n") != std::string::npos);
    NoteBook c;
    c.load(b.save(), &b);
    CHECK(c.find(n.id) && c.find(n.id)->body == L"  a\n\nb");
    CHECK_EQ(c.save(), b.save());
    n.text = L"  ";
    CHECK(!b.change(n));
}

TEST(notes_keep_their_ids) {
    NoteBook a;
    a.load("- [ ] bir\n- [ ] iki\n- [ ] iki\n- [ ] üç\n");
    const auto before = a.notes();
    NoteBook b;
    b.load("- [ ] yeni\n- [x] iki\n- [ ] iki\n- [ ] ! üç @2027-01-01\n", &a);
    const auto after = b.notes();
    CHECK_EQ(after.size(), size_t(4));
    CHECK(after[0].id != before[0].id && after[0].id > before[3].id);
    CHECK_EQ(after[2].id, before[1].id);  // unchanged: found first
    CHECK_EQ(after[1].id, before[2].id);  // the other one with this text
    CHECK_EQ(after[3].id, before[3].id);  // its day changed
}

TEST(notes_order_and_place) {
    NoteBook b;
    b.load("- [ ] a\n- [ ] b\n- [ ] c\n");
    const auto n = b.notes();
    CHECK(b.place(n[2].id, n[0].id, false));
    CHECK_EQ(order(b.notes()), std::wstring(L"c, a, b"));
    CHECK(b.place(n[2].id, n[1].id, true));
    CHECK_EQ(order(b.notes()), std::wstring(L"a, b, c"));
    CHECK(!b.place(n[2].id, n[2].id, true));
    CHECK(!b.place(n[2].id, 999, true));
    CHECK(b.remove(n[1].id));
    CHECK(!b.remove(n[1].id));
    CHECK_EQ(order(b.notes()), std::wstring(L"a, c"));
    CHECK(b.find(n[1].id) == nullptr);
}

TEST(notes_sections) {
    set_language(Lang::Tr);
    const Day d = kNow.day;
    const std::vector<Note> notes = {
        task(L"sonra", d + 30),
        task(L"tarihsiz 1"),
        task(L"öncelikli 1", kNoDay, kNoTime, true),
        task(L"geç", d - 2),
        task(L"saati geçti", d, 600),
        task(L"akşam", d, 1200),
        task(L"gün boyu", d),
        task(L"öğlen", d, 720),
        task(L"sürüyor", kNoDay, kNoTime, false, NoteState::Doing),
        task(L"bekliyor", kNoDay, kNoTime, false, NoteState::Waiting),
        task(L"günü geldi", d - 1, kNoTime, false, NoteState::Waiting),
        task(L"cuma", d + 4),
        task(L"yarın öncelikli", d + 1, kNoTime, true),
        task(L"haftaya", d + 8),
        task(L"tarihsiz 2"),
        task(L"öncelikli 2", kNoDay, kNoTime, true),
        task(L"bitti", d, kNoTime, false, NoteState::Done),
    };
    std::wstring s;
    for (const auto& sec : note_sections(notes, kNow)) {
        s += std::wstring(note_group_name(sec.group)) + L":";
        for (const size_t i : sec.notes) s += L" " + notes[i].text + L";";
        s += L"\n";
    }
    CHECK_EQ(s, std::wstring(L"Geç kaldı: geç; günü geldi; saati geçti;\n"
                             L"Bugün: sürüyor; öğlen; akşam; gün boyu;\n"
                             L"Öncelikli: öncelikli 1; öncelikli 2;\n"
                             L"Sırada: tarihsiz 1; tarihsiz 2;\n"
                             L"Bu hafta: yarın öncelikli; cuma;\n"
                             L"Haftaya: haftaya;\n"
                             L"Daha sonra: sonra;\n"
                             L"Bekliyor: bekliyor;\n"));
    set_language(Lang::En);
}

TEST(notes_done) {
    set_language(Lang::Tr);
    auto done = [](const wchar_t* text, Day day, int time, const wchar_t* tag = L"") {
        Note n = task(text, kNoDay, kNoTime, false, NoteState::Done);
        n.done_day = day;
        n.done_time = time;
        n.tag = tag;
        return n;
    };
    const Day d = kNow.day;
    const std::vector<Note> notes = {done(L"eski", d - 20, 60), done(L"cuma işi", d - 3, 600, L"Kamil"), done(L"bugün", d, 550), done(L"perşembe işi", d - 4, 60), done(L"zamansız", kNoDay, kNoTime)};
    std::wstring s;
    for (const size_t i : done_notes(notes)) s += notes[i].text + L";";
    CHECK_EQ(s, std::wstring(L"bugün;cuma işi;perşembe işi;eski;zamansız;"));
    const DoneReport monday = done_report(notes, kNow);
    CHECK(monday.last_week);
    CHECK_EQ(monday.count, size_t(2));
    CHECK_EQ(monday.text, std::wstring(L"Geçen hafta bitenler (21 Aralık – 27 Aralık)\n- perşembe işi\n- cuma işi (Kamil)"));
    const DoneReport tuesday = done_report(notes, Moment{d + 1, 600});
    CHECK(!tuesday.last_week);
    CHECK_EQ(tuesday.count, size_t(1));
    set_language(Lang::En);
}

// A task that was just finished is shown in its place, also when the one above it was finished right before it.
TEST(notes_held) {
    NoteBook b;
    b.load("- [ ] a\n- [ ] b\n- [ ] c\n- [ ] d\n");
    std::vector<HeldTask> held;
    auto finish = [&](const wchar_t* text) {
        const auto notes = b.notes();
        for (size_t i = 0; i < notes.size(); ++i)
            if (notes[i].text == text) {
                held.push_back({notes[i], i ? notes[i - 1].id : 0});
                Note n = notes[i];
                n.state = NoteState::Done;
                b.change(n);
            }
    };
    finish(L"b");
    finish(L"c");
    CHECK_EQ(order(b.notes()), std::wstring(L"a, d, c, b"));
    const auto shown = with_held(b.notes(), held);
    CHECK_EQ(order(shown), std::wstring(L"a, b, c, d"));
    CHECK(shown[1].state == NoteState::Todo && shown[2].state == NoteState::Todo);
    finish(L"a");
    CHECK_EQ(order(with_held(b.notes(), held)), std::wstring(L"a, b, c, d"));
}

TEST(notes_match) {
    Note n = task(L"COM port zaman aşımını düzelt");
    n.tag = L"SensorUI";
    n.body = L"Zaman aşımı 500 ms.";
    CHECK(note_matches(n, L""));
    CHECK(note_matches(n, L"asimi com"));
    CHECK(note_matches(n, L"500"));
    CHECK(note_matches(n, L"#sen port"));
    CHECK(!note_matches(n, L"com kablo"));
}

// Nothing the user wrote as a task is left out of the list, and what a note says does not become its day.
TEST(notes_odd_lines) {
    NoteBook b;
    b.load("- [ ] #ev\n- [ ] @2027-01-05\n- [ ] !\n- [ ] rapor @2027-01-05 @2027-02-01 09:30\n");
    const auto n = b.notes();
    CHECK_EQ(n.size(), size_t(4));
    if (n.size() != 4) return;
    CHECK(n[0].text == L"#ev" && n[0].tag.empty());
    CHECK(n[1].text == L"@2027-01-05" && n[1].due == kNoDay);
    CHECK(n[2].text == L"!" && !n[2].priority);
    CHECK(n[3].text == L"rapor @2027-01-05" && n[3].due == make_day(2027, 2, 1) && n[3].time == 570);
    const Note friday = task(L"cuma toplantısını hazırla", kNow.day + 1, 870, true);
    const NoteDraft again = read_note(note_words(friday, kNow), kNow, {});
    CHECK(again.due == friday.due && again.time == friday.time && again.priority && again.text == friday.text);
}

TEST(notes_typed) {
    const std::vector<std::wstring> projects = {L"SensorHub", L"SensorUI", L"Kamil"};
    CHECK_EQ(read_note(L"x #sensorui", kNow, projects).tag, std::wstring(L"SensorUI"));
    CHECK_EQ(read_note(L"x #sen", kNow, projects).tag, std::wstring(L"SensorHub"));
    CHECK_EQ(read_note(L"x #ev", kNow, projects).tag, std::wstring(L"ev"));
    CHECK_EQ(read_note(L"#kamil", kNow, projects).text, std::wstring());
    CHECK_EQ(read_note(L"kartı dene #kam, sonra bak", kNow, projects).tag, std::wstring(L"Kamil"));
    CHECK_EQ(read_note(L"kartı dene #kam, sonra bak", kNow, projects).text, std::wstring(L"kartı dene sonra bak"));
    for (const wchar_t* s : {L"PR #45 incele", L"#include sırasını düzelt", L"butonu #FF8800 yap", L"#f80 dene", L"C# sürümü", L"a # b"}) {
        const NoteDraft none = read_note(s, kNow, projects);
        CHECK(none.tag.empty() && none.text == s);
    }
    CHECK_EQ(read_note(L"PR #45 incele #kam", kNow, projects).text, std::wstring(L"PR #45 incele"));
    const NoteDraft at = read_note(L"x @2027-01-05 14:30", kNow, projects);  // as in the file
    CHECK(at.text == L"x" && at.due == make_day(2027, 1, 5) && at.time == 870);
    CHECK(read_note(L"x @yarın", kNow, projects).due == kNow.day + 1);
    CHECK(read_note(L"ali@yarin.com yaz", kNow, projects).due == kNoDay);
    const NoteDraft info = read_note(L"yarın sorulacaklar ! #kam", kNow, projects, true);
    CHECK_EQ(info.text, std::wstring(L"yarın sorulacaklar !"));
    CHECK(info.tag == L"Kamil" && info.due == kNoDay && !info.priority);
    // The ranges to colour, in order.
    const NoteDraft d = read_note(L"kartı yarın 14:30 dene ! #sen", kNow, projects);
    CHECK_EQ(d.spans.size(), size_t(4));
    if (d.spans.size() == 4) {
        CHECK(d.spans[0].kind == NoteSpan::Kind::Day && d.spans[0].begin == 6 && d.spans[0].end == 11);
        CHECK(d.spans[1].kind == NoteSpan::Kind::Time && d.spans[1].begin == 12 && d.spans[1].end == 17);
        CHECK(d.spans[2].kind == NoteSpan::Kind::Priority && d.spans[3].kind == NoteSpan::Kind::Tag);
    }
}
