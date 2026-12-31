#include "core/environment.h"
#include "test.h"

using namespace kamil;

TEST(path_entries_as_written) {
    CHECK((path_entries(L"C:\\Windows;%JAVA_HOME%\\bin;;\"D:\\a;b\\bin\"; ;C:\\x\\;") == std::vector<std::wstring>{L"C:\\Windows", L"%JAVA_HOME%\\bin", L"\"D:\\a;b\\bin\"", L"C:\\x\\"}));
    CHECK(path_entries(L"").empty());
    CHECK_EQ(path_entry_folder(L" \"D:\\a;b\\bin\\\" "), std::wstring(L"D:\\a;b\\bin"));
    CHECK_EQ(path_entry_folder(L"C:\\x\\"), std::wstring(L"C:\\x"));
    CHECK_EQ(path_entry_folder(L"C:\\"), std::wstring(L"C:\\"));
}

TEST(path_changes_one_entry_only) {
    CHECK_EQ(path_with(L"", L"D:\\tools"), std::wstring(L"D:\\tools"));
    CHECK_EQ(path_with(L"%USERPROFILE%\\bin;C:\\x\\", L"D:\\tools"), std::wstring(L"%USERPROFILE%\\bin;C:\\x\\;D:\\tools"));
    CHECK_EQ(path_with(L"C:\\x;;", L"D:\\tools"), std::wstring(L"C:\\x;D:\\tools"));  // no empty entry in the middle
    CHECK_EQ(path_with(L"C:\\x", L"D:\\a;b"), std::wstring(L"C:\\x;\"D:\\a;b\""));
    CHECK_EQ(path_without(L"C:\\x;%A%\\bin;\"D:\\a;b\"", {1}), std::wstring(L"C:\\x;\"D:\\a;b\""));
    CHECK_EQ(path_without(L"C:\\x;D:\\y;C:\\X\\", {0, 2}), std::wstring(L"D:\\y"));
    CHECK_EQ(path_without(L"C:\\x", {0}), std::wstring());
}

TEST(environment_of_a_running_process) {
    using Changes = std::vector<std::pair<std::wstring, std::optional<std::wstring>>>;
    const Environment before{{L"PATH", L"C:\\Windows;C:\\old"}, {L"JAVA_HOME", L"C:\\jdk17"}, {L"GONE", L"1"}, {L"TEMP", L"C:\\t"}};
    const Environment after{{L"PATH", L"C:\\Windows;D:\\new"}, {L"JAVA_HOME", L"C:\\jdk21"}, {L"ADDED", L"2"}, {L"TEMP", L"C:\\t"}};
    // Started by Windows: it follows everything.
    CHECK((environment_changes(before, after, before) ==
           Changes{{L"ADDED", L"2"}, {L"JAVA_HOME", L"C:\\jdk21"}, {L"PATH", L"C:\\Windows;D:\\new"}, {L"GONE", std::nullopt}}));
    CHECK(environment_changes(before, before, before).empty());
    // Started from a prompt with values of its own: they stay, and its PATH takes over the difference.
    Environment own = before;
    own[L"JAVA_HOME"] = L"E:\\my-jdk";
    own[L"GONE"] = L"mine";
    own[L"TEMP"] = L"E:\\t";
    own[L"PATH"] = L"C:\\VS\\bin;C:\\Windows\\;c:\\OLD";
    CHECK((environment_changes(before, after, own) == Changes{{L"ADDED", L"2"}, {L"PATH", L"C:\\VS\\bin;C:\\Windows\\;D:\\new"}}));
    CHECK(environment_changes(before, before, own).empty());
    // It has the new folder already: nothing to do.
    own[L"PATH"] = L"C:\\VS\\bin;C:\\Windows;D:\\new";
    CHECK((environment_changes(before, after, own) == Changes{{L"ADDED", L"2"}}));
}
