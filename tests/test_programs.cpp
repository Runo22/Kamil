#include "core/programs.h"
#include "test.h"

using namespace kamil;

TEST(programs_split_path_list) {
    const auto dirs = split_path_list(L"C:\\Windows\\System32;;C:\\Program Files\\Git\\cmd\\; \"D:\\a;b\\bin\" ;c:\\windows\\system32\\;%JAVA_HOME%\\bin;.;\\\\server\\tools;C:\\");
    CHECK_EQ(dirs.size(), 5u);
    if (dirs.size() != 5) return;
    CHECK(dirs[0] == L"C:\\Windows\\System32" && dirs[1] == L"C:\\Program Files\\Git\\cmd");  // each once, no separator at the end
    CHECK(dirs[2] == L"D:\\a;b\\bin");                                                          // quoted
    CHECK(dirs[3] == L"\\\\server\\tools" && dirs[4] == L"C:\\");
    CHECK(split_path_list(L"").empty());
}

TEST(programs_extensions) {
    const auto usual = program_extensions(L".COM;.EXE;.BAT;.CMD;.VBS;.VBE;.JS;.JSE;.WSF;.WSH;.MSC;.PY");
    CHECK(usual == (std::vector<std::wstring>{L".com", L".exe", L".bat", L".cmd", L".vbs", L".msc", L".py", L".ps1", L".cpl"}));  // no .js: that opens an editor
    const auto none = program_extensions(L"");
    CHECK(!none.empty() && none.front() == L".com" && none.back() == L".cpl");
}

TEST(programs_on_path_as_a_terminal_finds_them) {
    const auto ext = program_extensions(L".COM;.EXE;.BAT;.CMD;.MSC");
    const auto list = programs_on_path(
        {
            {L"C:\\Python312", {L"python.exe", L"python312.dll", L"README.txt"}},
            {L"C:\\npm", {L"tsc", L"tsc.cmd", L"tsc.ps1", L"Activate.ps1"}},
            {L"C:\\Windows\\System32", {L"services.exe", L"services.msc", L"PYTHON.EXE", L"ncpa.cpl", L"more.com", L"more.exe"}},
            {L"C:\\", {L"tool.bat"}},
        },
        ext);
    auto has = [&](const wchar_t* path) { return std::find(list.begin(), list.end(), path) != list.end(); };
    CHECK(has(L"C:\\Python312\\python.exe") && !has(L"C:\\Windows\\System32\\PYTHON.EXE"));  // the first folder wins
    CHECK(has(L"C:\\npm\\tsc.cmd") && !has(L"C:\\npm\\tsc.ps1") && has(L"C:\\npm\\Activate.ps1"));  // the extension that is started
    CHECK(has(L"C:\\Windows\\System32\\more.com") && !has(L"C:\\Windows\\System32\\more.exe"));
    CHECK(has(L"C:\\Windows\\System32\\services.exe") && has(L"C:\\Windows\\System32\\services.msc") && has(L"C:\\Windows\\System32\\ncpa.cpl"));
    CHECK(has(L"C:\\tool.bat"));
    CHECK_EQ(list.size(), 8u);  // no libraries, no texts
}
