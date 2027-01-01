#include "core/ignore.h"
#include "core/text.h"
#include "test.h"

using namespace kamil;

namespace {

bool covered(const IgnoreRules& rules, std::wstring_view path, size_t from = 7) {  // below "D:\src\"
    return rules.covers(fold(path), from);
}

// 'i': ignored, 'k': taken back, '-': nothing said
char says(const GitIgnore& g, std::wstring_view path, bool is_dir = false) {
    const auto s = g.match(fold(path), is_dir);
    return s == GitIgnore::Says::Ignore ? 'i' : s == GitIgnore::Says::Keep ? 'k' : '-';
}

}  // namespace

TEST(ignore_patterns_as_they_are_typed) {
    CHECK_EQ(clean_ignore_pattern(L"  ./third_party/ "), std::wstring(L"third_party"));
    CHECK_EQ(clean_ignore_pattern(L"sensor\\Drivers\\"), std::wstring(L"sensor/Drivers"));
    CHECK_EQ(clean_ignore_pattern(L"**/docs/**"), std::wstring(L"docs"));
    CHECK_EQ(clean_ignore_pattern(L"\"my docs\""), std::wstring(L"my docs"));
    CHECK_EQ(clean_ignore_pattern(L"*.map"), std::wstring(L"*.map"));
    for (const wchar_t* all : {L"", L"  ", L"*", L"**", L"*.*", L"/", L"./*"}) CHECK(clean_ignore_pattern(all).empty());
}

TEST(ignore_rules_name_a_folder_or_a_file_anywhere) {
    const IgnoreRules rules({L"third_party", L"*.map", L"sensor/Drivers", L".lst", L"test_*"});
    CHECK(covered(rules, L"D:\\src\\sensor\\Third_Party\\freertos\\tasks.c"));
    CHECK(covered(rules, L"D:\\src\\sensor\\out.MAP"));
    CHECK(covered(rules, L"D:\\src\\sensor\\drivers\\hal.c"));
    CHECK(!covered(rules, L"D:\\src\\motor\\drivers\\hal.c"));  // another project's own
    CHECK(!covered(rules, L"D:\\src\\sensor\\src\\drivers\\hal.c"));
    CHECK(covered(rules, L"D:\\src\\sensor\\build\\main.lst"));
    CHECK(covered(rules, L"D:\\src\\sensor\\.lst\\x.c"));
    CHECK(covered(rules, L"D:\\src\\sensor\\test_uart.cpp"));
    CHECK(!covered(rules, L"D:\\src\\sensor\\src\\uart_test.cpp"));
    CHECK(!covered(rules, L"D:\\src\\sensor\\src\\third_party.c"));  // a whole name, not a part of one
    // Above the place where the search begins nothing counts.
    CHECK(!covered(IgnoreRules({L"src"}), L"D:\\src\\sensor\\main.c"));
    CHECK(covered(IgnoreRules({L"src"}), L"D:\\src\\sensor\\src\\main.c"));
    CHECK(covered(IgnoreRules({L"sensor"}), L"D:\\src\\sensor\\main.c"));       // all projects: this one is left out
    CHECK(!covered(IgnoreRules({L"sensor"}), L"D:\\src\\sensor\\main.c", 14));  // in the project itself it says nothing
    CHECK(covered(IgnoreRules({L"sensor/drivers"}), L"D:\\src\\sensor\\drivers\\hal.c", 14));
    CHECK(!covered(IgnoreRules({L"*", L""}), L"D:\\src\\sensor\\main.c"));
    CHECK(IgnoreRules({L"*"}).empty());
}

TEST(gitignore_lines) {
    const GitIgnore g = GitIgnore::parse("\xEF\xBB\xBF# built\r\n"
                                         "build/\r\n"
                                         "*.o\n"
                                         "!keep.o\n"
                                         "/logs\n"
                                         "docs/*.pdf\n"
                                         "a/**/b\n"
                                         "**/gen\n"
                                         "data/**\n"
                                         "\\#odd\n"
                                         "[Dd]ebug/\n"
                                         "trailing   \n"
                                         "*.tar.gz\n"
                                         "\n");
    CHECK_EQ(says(g, L"build", true), 'i');
    CHECK_EQ(says(g, L"src\\build", true), 'i');
    CHECK_EQ(says(g, L"build"), '-');  // a file of that name
    CHECK_EQ(says(g, L"src\\uart.o"), 'i');
    CHECK_EQ(says(g, L"src\\keep.o"), 'k');
    CHECK_EQ(says(g, L"logs", true), 'i');
    CHECK_EQ(says(g, L"src\\logs", true), '-');  // only beside the file
    CHECK_EQ(says(g, L"docs\\a.pdf"), 'i');
    CHECK_EQ(says(g, L"docs\\old\\a.pdf"), '-');
    CHECK_EQ(says(g, L"a\\b"), 'i');
    CHECK_EQ(says(g, L"a\\x\\y\\b"), 'i');
    CHECK_EQ(says(g, L"c\\a\\b"), '-');
    CHECK_EQ(says(g, L"x\\y\\gen", true), 'i');
    CHECK_EQ(says(g, L"data", true), '-');
    CHECK_EQ(says(g, L"data\\x.bin"), 'i');
    CHECK_EQ(says(g, L"#odd"), 'i');
    CHECK_EQ(says(g, L"DEBUG", true), 'i');
    CHECK_EQ(says(g, L"trailing"), 'i');
    CHECK_EQ(says(g, L"x.tar.gz"), 'i');
    CHECK_EQ(says(g, L"main.c"), '-');
    CHECK(GitIgnore::parse("# nothing\n\n").empty());
}

TEST(gitignore_the_last_line_decides) {
    const GitIgnore g = GitIgnore::parse("*.cfg\n!app.cfg\napp.cfg\n*\n!*.c\n!*/\n");
    CHECK_EQ(says(g, L"app.cfg"), 'i');
    CHECK_EQ(says(g, L"main.c"), 'k');
    CHECK_EQ(says(g, L"src", true), 'k');
    CHECK_EQ(says(g, L"notes.txt"), 'i');
}
