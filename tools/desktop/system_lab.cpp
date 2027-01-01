// Tries what Kamil asks Windows about the computer (src/platform) on a real one. system_lab.exe
//   net                        the adapters
//   set <adapter> <address> .. gives it one address after the other, says what came of each, and puts back what was there;
//                              "=10.0.0.5/24 dns=1.1.1.1,8.8.8.8", "=auto": as in ui-state.tsv
//   path                       the folders of PATH
//   follow                     a variable is changed meanwhile: does this process take it over?
//   ps [text]                  the programs that run
//   who <file>                 who has it open
//   end <text> [force]         closes the first one found
//   pc | devices | ports
//   lan <adapter> [rounds]     who is in its network, asked several times
#include "platform/win.h"

#include <atomic>
#include <cstdio>
#include <mutex>

#include "core/i18n.h"
#include "core/text.h"
#include "platform/com_ports.h"
#include "platform/devices.h"
#include "platform/environment.h"
#include "platform/lan_scan.h"
#include "platform/net_adapters.h"
#include "platform/pc_info.h"
#include "platform/processes.h"

using namespace kamil;

namespace {

void print(const std::wstring& s) {
    const std::string b = narrow(s);
    printf("%s\n", b.c_str());
    fflush(stdout);
}

void lan(const std::wstring& adapter, int rounds) {
    for (const NetAdapter& a : list_net_adapters()) {
        if (a.name.find(adapter) == std::wstring::npos || a.now.addresses.empty()) continue;
        const auto r = lan_range(a.now.addresses.front());
        print(L"  " + a.name + L" " + network_text(a.now.addresses.front()) + (r ? L": " + ipv4_text(r->first) + L" - " + ipv4_text(r->last) + (r->part ? L" (a part)" : L"") : L": nobody to ask"));
        for (int i = 0; r && i < rounds; ++i) {
            if (i) Sleep(3000);
            const std::atomic<bool> go_on = false;
            std::mutex m;
            std::vector<std::pair<LanDevice, ULONGLONG>> found;
            const ULONGLONG t = GetTickCount64();
            ask_lan(a.index, a.now.addresses.front().ip, *r, go_on, [&](const LanDevice& d) {
                const std::lock_guard l(m);
                found.emplace_back(d, GetTickCount64() - t);
            });
            print(L"  round " + std::to_wstring(i + 1) + L": " + std::to_wstring(found.size()) + L" in " + std::to_wstring(GetTickCount64() - t) + L" ms");
            for (size_t k = 0; k < found.size() && k < 6; ++k) {
                const ULONGLONG n = GetTickCount64();
                const std::wstring name = lan_host_name(found[k].first.ip);
                print(L"    " + ipv4_text(found[k].first.ip) + L" " + mac_text(found[k].first.mac) + L" " + maker_of(found[k].first.mac).name + L" after " + std::to_wstring(found[k].second) + L" ms, name \"" + name + L"\" " +
                      std::to_wstring(GetTickCount64() - n) + L" ms");
            }
        }
    }
}

std::wstring setup(const IpSetup& s) { return widen(ip_setup_text(s)); }

void net() {
    for (const NetAdapter& a : list_net_adapters())
        print(L"  " + a.name + L" [" + a.device + L"] index " + std::to_wstring(a.index) + (a.hardware ? L", hardware" : L", virtual") + (a.wifi ? L", wifi" : L"") +
              (a.connected ? L", connected, " + std::to_wstring(a.speed / 1'000'000) + L" Mb/s" : L", not connected") + L"\n      set: " + setup(a.set) + L"\n      now: " + setup(a.now));
}

void row(const RunningProgram& r) {
    std::wstring ports;
    for (const uint16_t p : r.ports) ports += L" " + std::to_wstring(p);
    print(L"  " + r.title + L" x" + std::to_wstring(r.processes.size()) + L"  " + std::to_wstring(r.memory >> 20) + L" MB" + (r.front >= 0 ? L"  window \"" + r.window + L"\"" : L"") +
          (r.main().arguments.empty() ? L"" : L"  arguments: " + r.main().arguments.substr(0, 60)) + (ports.empty() ? L"" : L"  ports" + ports) + (r.denied ? L"  [admin]" : L"") +
          (r.hung ? L"  [hung]" : L""));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring what = argc > 1 ? argv[1] : L"";
    const std::wstring arg = argc > 2 ? argv[2] : L"", arg2 = argc > 3 ? argv[3] : L"";
    LARGE_INTEGER from, to, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&from);
    auto ms = [&] {
        QueryPerformanceCounter(&to);
        return std::to_wstring((to.QuadPart - from.QuadPart) * 1000 / freq.QuadPart) + L" ms";
    };
    if (what == L"net") {
        net();
        print(L"  " + ms());
    } else if (what == L"lan") {
        lan(arg, arg2.empty() ? 1 : _wtoi(arg2.c_str()));
    } else if (what == L"set") {
        for (const NetAdapter& a : list_net_adapters()) {
            if (a.name != arg) continue;
            std::vector<IpSetup> steps;
            for (int i = 3; i < argc; ++i) {
                const std::wstring text = argv[i];
                const auto wanted = text.starts_with(L"=") ? parse_ip_setup(narrow(text.substr(1))) : read_ip_setup(text, {a.now, a.set});
                if (!wanted) return print(L"  not understood"), 1;
                steps.push_back(*wanted);
            }
            steps.push_back(a.set);
            for (const IpSetup& s : steps) {
                NetAdapter before = a;
                for (const NetAdapter& b : list_net_adapters())
                    if (b.id == a.id) before = b;
                for (const auto& c : netsh_commands(a.index, before.set, s)) print(L"  netsh " + c);
                std::wstring error;
                const NetChange r = change_ip_setup(before, s, &error);
                print(std::wstring(L"  -> ") + (r == NetChange::Done ? L"done" : r == NetChange::Cancelled ? L"cancelled" : L"failed ") + error + L"  " + ms());
                Sleep(2500);
                net();
            }
        }
    } else if (what == L"path") {
        for (const PathFolder& f : read_path_folders()) print((f.user ? L"  user    " : L"  system  ") + f.folder + (f.exists ? L"" : L"   MISSING") + (f.entry != f.folder ? L"   (" + f.entry + L")" : L""));
        print(L"  " + ms());
    } else if (what == L"follow") {
        follow_environment();
        const std::wstring before = read_user_path(), with = path_with(before, L"C:\\KamilLab\\bin");
        const std::wstring error = write_user_path(before, with);
        follow_environment();
        std::wstring now(32768, L'\0');
        now.resize(GetEnvironmentVariableW(L"PATH", now.data(), 32768));
        print(L"  written: " + (error.empty() ? std::wstring(L"yes") : error) + L", this process has it: " + (now.find(L"C:\\KamilLab\\bin") != std::wstring::npos ? L"yes" : L"NO"));
        write_user_path(with, before);
        follow_environment();
        now.assign(32768, L'\0');
        now.resize(GetEnvironmentVariableW(L"PATH", now.data(), 32768));
        print(std::wstring(L"  put back: ") + (read_user_path() == before ? L"yes" : L"NO") + L", gone here: " + (now.find(L"C:\\KamilLab\\bin") == std::wstring::npos ? L"yes" : L"NO") + L"  " + ms());
    } else if (what == L"ps" || what == L"end") {
        const auto processes = list_processes();
        const std::wstring took = ms();
        const auto all = running_programs(processes);
        const auto found = find_programs(all, arg);
        print(L"  " + std::to_wstring(processes.size()) + L" processes, " + std::to_wstring(all.size()) + L" programs, " + std::to_wstring(found.size()) + L" found, " + took);
        for (size_t i = 0; i < found.size() && i < 25; ++i) row(all[found[i].program]);
        if (what == L"end" && !found.empty()) {
            QueryPerformanceCounter(&from);
            const EndResult r = end_processes(all[found.front().program].processes, arg2 == L"force", 3000);
            print(std::wstring(L"  -> ") + (r == EndResult::Ended ? L"ended" : r == EndResult::StillThere ? L"still there" : L"denied") + L"  " + ms());
        }
    } else if (what == L"who") {
        const auto users = who_uses({arg});
        print(L"  " + std::to_wstring(users.size()) + L" use " + arg + L"  " + ms());
        for (const auto& r : running_programs(users)) row(r);
    } else if (what == L"pc") {
        for (const PcFact& f : pc_facts()) print(L"  " + f.text + L"   [" + f.more + L"]" + (f.low ? L"  LOW" : L""));
        print(L"  " + ms());
    } else if (what == L"devices") {
        for (const Device& d : list_devices()) {
            std::wstring s = L"  " + d.name + L"  " + d.usb_id;
            for (const auto& p : d.ports) s += L"  " + p;
            if (d.problem) s += L"  problem " + std::to_wstring(d.problem) + L" " + device_problem_text(d.problem);
            if (d.input) s += L"  [input]";
            for (const auto& p : d.parts) s += L"\n      " + p;
            print(s);
        }
        print(L"  " + ms());
    } else if (what == L"ports") {
        for (const ComPort& p : list_com_ports()) print(L"  " + p.port + L"  " + p.friendly_name + L"  " + p.hwid + L"  " + p.id);
        print(L"  " + ms());
    }
    return 0;
}
