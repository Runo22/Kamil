#include "core/text_search.h"

#include <map>

#include "core/text.h"
#include "test.h"

using namespace kamil;

namespace {

// Files by path; folders are what the paths say.
struct Disk {
    std::map<std::wstring, std::string> files;

    TextSource source() const {
        return {[this](const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry) {
                    std::map<std::wstring, bool> seen;
                    for (const auto& [path, content] : files)
                        if (path.starts_with(dir + L"\\")) {
                            const std::wstring rest = path.substr(dir.size() + 1);
                            const size_t slash = rest.find(L'\\');
                            seen[rest.substr(0, slash)] = slash != std::wstring::npos;
                        }
                    for (const auto& [name, is_dir] : seen) entry({name, is_dir, false, is_dir ? 0 : files.at(dir + L"\\" + name).size()});
                },
                [this](const std::wstring& path, uint64_t max, std::string& bytes) {
                    const auto at = files.find(path);
                    if (at == files.end()) return TextSource::Read::Failed;
                    if (at->second.size() > max) return TextSource::Read::Large;
                    bytes = at->second;
                    return TextSource::Read::Ok;
                }};
    }
};

struct Result {
    std::vector<TextFile> files;
    std::vector<TextName> names;
    TextBatch last;

    // "uart.c:3 2 | main.c:1!" : file, lines; '!': ignored
    std::string text() const {
        std::string s;
        for (const TextFile& f : files) {
            s += (s.empty() ? "" : " | ") + narrow(f.path.substr(f.path.rfind(L'\\') + 1)) + ":";
            for (size_t i = 0; i < f.hits.size(); ++i) s += (i ? "," : "") + std::to_string(f.hits[i].line);
            if (f.ignored) s += "!";
        }
        return s;
    }
};

Result find(const Disk& disk, TextSearchRequest r) {
    Result out;
    const std::atomic<bool> cancel{false};
    search_text(r, disk.source(), cancel, [&](TextBatch&& b) {
        for (TextFile& f : b.files) out.files.push_back(std::move(f));
        out.names = b.names;
        out.last = std::move(b);
    });
    return out;
}

TextSearchRequest ask(std::wstring text, std::vector<std::wstring> ignore = {}) {
    TextSearchRequest r;
    r.text = std::move(text);
    r.roots = {{L"D:\\src\\sensor"}};
    r.skip = {L"build", L"node_modules"};
    r.ignore = IgnoreRules(ignore);
    return r;
}

Disk sensor() {
    Disk d;
    const std::wstring p = L"D:\\src\\sensor\\";
    d.files[p + L".git\\HEAD"] = "uart_init";
    d.files[p + L".gitignore"] = "*.log\ngenerated/\n";
    d.files[p + L"README.md"] = "# Sensor\n\n`uart_init` is called once.\n";
    d.files[p + L"main.c"] = "int main(void)\n{\n\tuart_init(&huart2, 115200);\n}\n";
    d.files[p + L"src\\uart.c"] = "#include \"uart.h\"\n\nvoid uart_init(UART *u, int baud)\n{\n    UART_Init(u);   // UART_INIT\n}\n";
    d.files[p + L"src\\uart.h"] = "void uart_init(UART *u, int baud);\n";
    d.files[p + L"Middlewares\\Third_Party\\lib\\uart.c"] = "void uart_init(void);\n";
    d.files[p + L"run.log"] = "uart_init\n";
    d.files[p + L"generated\\uart_gen.c"] = "uart_init\n";
    d.files[p + L"build\\main.map"] = "uart_init\n";
    d.files[p + L"out2\\CMakeCache.txt"] = "uart_init\n";
    d.files[p + L"out2\\x.c"] = "uart_init\n";
    d.files[p + L"logo.png"] = std::string("\x89PNG\0uart_init", 14);
    return d;
}

}  // namespace

TEST(text_search_code_first_then_the_rest) {
    const Result r = find(sensor(), ask(L"uart_init"));
    // The order of the folders, files before the folders beside them; documents after all code.
    CHECK_EQ(r.text(), std::string("main.c:3 | uart.c:1 | uart.c:3,5 | uart.h:1 | README.md:3"));
    CHECK(r.last.done && r.last.main_done && !r.last.full);
    const TextHit& h = r.files[0].hits[0];
    CHECK_EQ(h.text, std::wstring(L"uart_init(&huart2, 115200);"));  // without the tab
    CHECK_EQ(h.column, 2);
    CHECK((h.positions == std::vector<uint16_t>{0, 1, 2, 3, 4, 5, 6, 7, 8}));
    CHECK_EQ(r.files[2].hits[1].positions.size(), 18u);  // twice in one line: one row
}

TEST(text_search_what_is_ignored_comes_last) {
    const Result r = find(sensor(), ask(L"uart_init", {L"Third_Party", L"*.md"}));
    CHECK_EQ(r.text(), std::string("main.c:3 | uart.c:3,5 | uart.h:1 | README.md:3! | uart.c:1!"));
    TextSearchRequest all = ask(L"uart_init", {L"sensor"});
    CHECK_EQ(find(sensor(), all).files.front().ignored, false);  // the folder itself was asked for
    all.roots.front().one_of_many = true;
    CHECK_EQ(find(sensor(), all).files.front().ignored, true);
}

TEST(text_search_gitignore) {
    TextSearchRequest r = ask(L"uart_init");
    r.gitignore = false;
    // Build folders of CMake, too; `skip` is another matter.
    CHECK_EQ(find(sensor(), r).text(), std::string("main.c:3 | uart_gen.c:1 | uart.c:1 | x.c:1 | uart.c:3,5 | uart.h:1 | README.md:3 | run.log:1 | CMakeCache.txt:1"));
    // A folder in the repository: what the .gitignore above it says is still true.
    Disk d = sensor();
    d.files[L"D:\\src\\sensor\\src\\x.log"] = "uart_init";
    r = ask(L"uart_init");
    r.roots = {{L"D:\\src\\sensor\\src"}};
    CHECK_EQ(find(d, r).text(), std::string("uart.c:3,5 | uart.h:1"));
    // Not in another repository below it.
    d.files[L"D:\\src\\sensor\\sub\\.git"] = "gitdir: x";
    d.files[L"D:\\src\\sensor\\sub\\a.log"] = "uart_init";
    CHECK(find(d, ask(L"uart_init")).text().find("a.log:1") != std::string::npos);
}

TEST(text_search_words_when_the_phrase_is_nowhere) {
    Disk d;
    d.files[L"D:\\src\\sensor\\a.c"] = "set baud of the uart\nuart baud\nbaud\n";
    const Result r = find(d, ask(L"uart baud"));
    CHECK_EQ(r.files.size(), 1u);
    CHECK_EQ(r.files[0].hits.size(), 2u);
    CHECK(!r.files[0].hits[0].phrase);
    CHECK_EQ(r.files[0].hits[0].positions.size(), 8u);
    CHECK(r.files[0].hits[1].phrase);
    CHECK_EQ(find(d, ask(L"\"uart baud\"")).text(), std::string("a.c:2"));
    CHECK_EQ(find(d, ask(L"  baud ")).text(), std::string("a.c:1,2,3"));
    CHECK(find(d, ask(L"  ")).files.empty());
}

TEST(text_search_case_and_whole_words) {
    Disk d;
    d.files[L"D:\\src\\sensor\\a.c"] = "Uart uart2\nuart\nmy_uart\n(uart)\n";
    TextSearchRequest r = ask(L"uart");
    CHECK_EQ(find(d, r).text(), std::string("a.c:1,2,3,4"));
    r.whole_word = true;
    CHECK_EQ(find(d, r).text(), std::string("a.c:1,2,4"));
    r.match_case = true;
    CHECK_EQ(find(d, r).text(), std::string("a.c:2,4"));
    r.text = L"Uart";
    r.whole_word = false;
    CHECK_EQ(find(d, r).text(), std::string("a.c:1"));
    r.text = L"(uart)";
    r.whole_word = true;
    CHECK_EQ(find(d, r).text(), std::string("a.c:4"));
}

TEST(text_search_turkish_in_every_encoding) {
    Disk d;
    const std::wstring p = L"D:\\src\\sensor\\";
    d.files[p + L"a.c"] = "// \xC5\x9E" "amand\xC4\xB1ra s\xC4\xB1" "cakl\xC4\xB1\xC4\x9F\xC4\xB1\nx\n// SICAKLIK\n";   // UTF-8
    d.files[p + L"b.c"] = "\xEF\xBB\xBF" "s\xC4\xB1" "cakl\xC4\xB1k\n";                                                     // with a mark
    d.files[p + L"c.c"] = "// s\xFD" "cakl\xFDk \xDE\n";                                                                    // Windows-1254
    d.files[p + L"d.rc"] = std::string("\xFF\xFEs\0\x31\x01" "c\0a\0k\0l\0\x31\x01k\0\n\0", 20);                             // UTF-16
    d.files[p + L"e.bin2"] = std::string("sicaklik\0sicaklik", 17);
    for (const wchar_t* text : {L"sicakli", L"sıcaklı", L"SICAKLI"}) CHECK_EQ(find(d, ask(text)).text(), std::string("a.c:1,3 | b.c:1 | c.c:1 | d.rc:1"));
    const Result r = find(d, ask(L"sicaklik"));
    CHECK_EQ(r.text(), std::string("a.c:3 | b.c:1 | c.c:1 | d.rc:1"));
    CHECK_EQ(r.files[2].hits[0].text, std::wstring(L"// sıcaklık Ş"));
    CHECK_EQ(r.files[2].hits[0].column, 4);
    TextSearchRequest exact = ask(L"sıcaklık");
    exact.match_case = true;
    CHECK_EQ(find(d, exact).text(), std::string("b.c:1 | c.c:1 | d.rc:1"));
}

TEST(text_search_names_of_files) {
    const Result r = find(sensor(), ask(L"uart", {L"Third_Party"}));
    CHECK_EQ(r.names.size(), 2u);
    if (r.names.size() == 2) CHECK(r.names[0].path.ends_with(L"src\\uart.c") && r.names[1].path.ends_with(L"src\\uart.h"));
}

TEST(text_search_limits) {
    Disk d;
    std::string many;
    for (int i = 0; i < 150; ++i) many += "x = 1;\n";
    for (int i = 0; i < 30; ++i) d.files[L"D:\\src\\sensor\\" + std::to_wstring(100 + i) + L".c"] = many;
    d.files[L"D:\\src\\sensor\\big.c"] = std::string(5000, 'x');
    TextSearchRequest r = ask(L"x = 1");
    r.max_bytes = 4000;
    r.limit = 250;
    const Result got = find(d, r);
    CHECK(got.last.full && got.last.done);
    size_t lines = 0;
    for (const TextFile& f : got.files) lines += f.hits.size();
    CHECK_EQ(lines, 250u);
    CHECK_EQ(got.files[0].hits.size(), 100u);
    CHECK_EQ(got.files[0].lines, 150u);
    CHECK_EQ(got.last.large, 1u);
    // A long line is cut so that the match is seen.
    d.files.clear();
    d.files[L"D:\\src\\sensor\\min.js"] = std::string(3000, 'a') + " needle " + std::string(3000, 'b');
    const Result cut = find(d, ask(L"needle"));
    CHECK_EQ(cut.files.size(), 1u);
    const TextHit& h = cut.files[0].hits[0];
    CHECK_EQ(h.column, 3002);
    CHECK(h.text.size() <= 260 && h.text.front() == L'…');
    CHECK_EQ(h.text.substr(h.positions.front(), 6), std::wstring(L"needle"));
}

TEST(text_search_folding_keeps_the_lines) {
    std::string folded;
    CHECK(fold_utf8("ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`@ 0123456789 {|}~\n", folded));
    CHECK_EQ(folded, std::string("abcdefghijklmnopqrstuvwxyz[\\]^_`@ 0123456789 {|}~\n"));
    CHECK(fold_utf8(narrow(L"İIıi ŞşĞğ ÜÖÇ Ωω Жж €"), folded));
    CHECK_EQ(folded, narrow(fold(L"İIıi ŞşĞğ ÜÖÇ Ωω Жж €")));
    CHECK(!fold_utf8("\xFF", folded));
    CHECK(!fold_utf8("abc\xC5", folded));
    int first = 0;
    const auto lines = lines_around("1\r\n2\r\n3\n\t4\n5\n6", 4, 1, 1, &first);
    CHECK_EQ(first, 3);
    CHECK((lines == std::vector<std::wstring>{L"3", L"    4", L"5"}));
}
