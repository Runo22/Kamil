#include "core/processes.h"
#include "test.h"

using namespace kamil;

namespace {

ProcessInfo process(uint32_t pid, uint32_t parent, uint64_t started, std::wstring path, std::wstring window = {}, int front = -1) {
    ProcessInfo p;
    p.pid = pid;
    p.parent = parent;
    p.started = started;
    p.name = path.substr(path.rfind(L'\\') + 1);
    p.of_windows = path.starts_with(L"C:\\Windows");
    p.path = std::move(path);
    p.window = std::move(window);
    p.front = front;
    p.memory = 10;
    return p;
}

std::vector<std::wstring> titles(const std::vector<RunningProgram>& all, std::wstring_view query) {
    std::vector<std::wstring> out;
    for (const auto& m : find_programs(all, query)) out.push_back(all[m.program].title + L"/" + std::to_wstring(all[m.program].main().pid));
    return out;
}

std::vector<RunningProgram> desk() {
    std::vector<ProcessInfo> all{
        process(100, 4, 10, L"C:\\Windows\\explorer.exe", L"src", 5),
        process(200, 100, 20, L"C:\\Code\\Code.exe", L"main.cpp - sensor - Visual Studio Code", 1),
        process(201, 200, 21, L"C:\\Code\\Code.exe"),
        process(202, 201, 22, L"C:\\Code\\Code.exe"),
        process(300, 100, 30, L"C:\\Windows\\System32\\cmd.exe", L"flash", 2),
        process(301, 300, 31, L"C:\\Python\\python.exe"),
        process(302, 300, 32, L"C:\\Python\\python.exe"),
        process(400, 200, 40, L"D:\\src\\sensor\\build\\SensorUI.exe", L"Sensor 2.1", 0),
        process(500, 4, 5, L"C:\\Windows\\System32\\RuntimeBroker.exe"),
        process(600, 100, 15, L"C:\\Tools\\OneDrive.exe"),
    };
    all[5].arguments = L"flash.py --port COM7";
    all[6].arguments = L"-m http.server 8080";
    all[6].ports = {8080, 5005};
    return running_programs(std::move(all));
}

}  // namespace

TEST(processes_as_programs) {
    const auto all = desk();
    CHECK_EQ(all.size(), 8u);
    // The window in front first, then those without one, the newest on top.
    CHECK((titles(all, L"") == std::vector<std::wstring>{L"SensorUI.exe/400", L"Code.exe/200", L"cmd.exe/300", L"python.exe/302", L"python.exe/301", L"OneDrive.exe/600"}));
    CHECK_EQ(all[1].processes.size(), 3u);  // one editor, whatever it consists of
    CHECK_EQ(all[1].memory, 30u);
    CHECK_EQ(all[1].window, std::wstring(L"main.cpp - sensor - Visual Studio Code"));
    CHECK_EQ(all[4].processes.size(), 1u);  // two scripts of one prompt are two programs
}

TEST(processes_of_the_shell_are_one_program) {
    // A folder that another program opened has an Explorer of its own; "kill explorer" is about the taskbar.
    const auto all = running_programs({
        process(700, 800, 50, L"C:\\Windows\\explorer.exe", L"Temp (D:)", 0),
        process(100, 4, 10, L"C:\\Windows\\explorer.exe"),
        process(710, 100, 60, L"C:\\Tools\\putty.exe", L"COM7 - PuTTY", 1),
        process(800, 4, 5, L"C:\\Windows\\System32\\svchost.exe"),
    });
    CHECK_EQ(all.size(), 3u);
    CHECK((titles(all, L"explorer") == std::vector<std::wstring>{L"explorer.exe/100"}));
    const auto& shell = all[find_programs(all, L"explorer").front().program];
    CHECK_EQ(shell.processes.size(), 2u);
    CHECK_EQ(shell.window, std::wstring(L"Temp (D:)"));
    CHECK((titles(all, L"") == std::vector<std::wstring>{L"putty.exe/710"}));  // not offered unasked
}

TEST(processes_and_the_names_of_the_start_menu) {
    auto entry = [](std::wstring title, std::wstring path, bool with_arguments = false) {
        Item it;
        it.title = std::move(title);
        it.path = std::move(path);
        it.with_arguments = with_arguments;
        it.prepare();
        return it;
    };
    std::vector<RunningProgram> all = desk();
    all.push_back(running_programs({process(900, 100, 70, L"C:\\Python\\pythonw.exe")}).front());
    all.push_back(running_programs({process(901, 100, 71, L"C:\\Windows\\System32\\mmc.exe")}).front());
    name_programs(all, {
        entry(L"Visual Studio Code", L"C:\\Code\\Code.exe"),
        entry(L"Visual Studio Code", L"c:\\code\\code.exe"),  // of the user and of all users
        entry(L"Komut İstemi", L"C:\\Windows\\System32\\cmd.exe"),
        entry(L"x64 Native Tools Command Prompt", L"C:\\Windows\\System32\\cmd.exe", true),
        entry(L"IDLE (Python 3.12)", L"C:\\Python\\pythonw.exe", true),
        entry(L"Windows Software Development Kit", L"C:\\Windows\\explorer.exe"),
        entry(L"Olay Görüntüleyicisi", L"C:\\Windows\\System32\\mmc.exe"),
        entry(L"Hizmetler", L"C:\\Windows\\System32\\mmc.exe"),
        entry(L"Hesap Makinesi", L""),
    });
    auto title = [&](uint32_t pid) {
        for (const RunningProgram& r : all)
            if (r.main().pid == pid) return r.title;
        return std::wstring();
    };
    CHECK_EQ(title(200), std::wstring(L"Visual Studio Code"));
    CHECK_EQ(title(300), std::wstring(L"Komut İstemi"));
    CHECK_EQ(title(900), std::wstring(L"pythonw.exe"));
    CHECK_EQ(title(901), std::wstring(L"mmc.exe"));  // one of the two, nobody knows which
    CHECK_EQ(title(400), std::wstring(L"SensorUI.exe"));
    CHECK(title(100) == L"Windows Explorer" || title(100) == L"Windows Gezgini");
}

TEST(processes_that_do_not_answer) {
    std::vector<ProcessInfo> all{process(1, 0, 1, L"C:\\a.exe", L"a", 0), process(2, 0, 2, L"C:\\b.exe", L"b", 1), process(3, 0, 3, L"C:\\c.exe")};
    all[1].hung = true;
    CHECK((titles(running_programs(std::move(all)), L"") == std::vector<std::wstring>{L"b.exe/2", L"a.exe/1", L"c.exe/3"}));
}

TEST(processes_found) {
    auto all = desk();
    CHECK((titles(all, L"studio") == std::vector<std::wstring>{L"Code.exe/200"}));  // what it calls itself
    all[1].title = L"Visual Studio Code";
    CHECK((titles(all, L"sensor") == std::vector<std::wstring>{L"SensorUI.exe/400"}));  // not the editor that has "sensor" open
    CHECK((titles(all, L"explorer") == std::vector<std::wstring>{L"explorer.exe/100"}));  // the shell: only when asked for
    CHECK((titles(all, L"code") == std::vector<std::wstring>{L"Visual Studio Code/200"}));
    CHECK((titles(all, L"flash") == std::vector<std::wstring>{L"cmd.exe/300", L"python.exe/301"}));  // a window, then arguments
    CHECK((titles(all, L"runtime") == std::vector<std::wstring>{L"RuntimeBroker.exe/500"}));  // of Windows: only when asked for
    CHECK((titles(all, L"8080") == std::vector<std::wstring>{L"python.exe/302"}));
    CHECK((titles(all, L"5005") == std::vector<std::wstring>{L"python.exe/302"}));
    CHECK((titles(all, L"400") == std::vector<std::wstring>{L"SensorUI.exe/400"}));
    CHECK(titles(all, L"80").empty());
    CHECK((titles(all, L"vsc") == std::vector<std::wstring>{L"Visual Studio Code/200"}));
    CHECK((titles(all, L"vis cod") == std::vector<std::wstring>{L"Visual Studio Code/200"}));
    CHECK(titles(all, L"sxe").empty());  // letters from all over a name
    CHECK(titles(all, L"onrive").empty());
    CHECK(titles(all, L"nothing").empty());
}

TEST(processes_own_name) {
    CHECK(own_name(L"main.cpp - sensor - Visual Studio Code") == L"Visual Studio Code");
    CHECK(own_name(L"COM5 - Tera Term VT") == L"Tera Term VT");
    CHECK(own_name(L"Sayfa \u2014 Mozilla Firefox") == L"Mozilla Firefox");
    CHECK(own_name(L"Sensor 2.1") == L"Sensor 2.1");
    CHECK(own_name(L"x - ") == L"x - ");
    CHECK(own_name(L"").empty());
}

TEST(processes_with_a_number_used_again) {
    // 700 was started by a 200 that is gone; the 200 of today is younger. And a circle must not hang.
    const auto all = running_programs({process(200, 9, 50, L"C:\\a\\x.exe"), process(700, 200, 40, L"C:\\a\\x.exe"), process(801, 802, 1, L"C:\\b.exe"), process(802, 801, 1, L"C:\\b.exe")});
    CHECK((titles(all, L"x.exe") == std::vector<std::wstring>{L"x.exe/200", L"x.exe/700"}));
    CHECK(running_programs({}).empty());
}

TEST(processes_windows_needs) {
    CHECK(is_vital_process(L"csrss.exe"));
    CHECK(is_vital_process(L"System"));
    CHECK(is_vital_process(L"DWM.exe"));
    CHECK(is_vital_process(L""));
    CHECK(!is_vital_process(L"explorer.exe"));
    CHECK(!is_vital_process(L"notepad.exe"));
}
