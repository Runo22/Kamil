#include "platform/pc_info.h"

#include "platform/win.h"

#include <dxgi.h>
#include <lmcons.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <span>

#include "core/i18n.h"
#include "core/smbios.h"
#include "core/text.h"
#include "platform/disks.h"

namespace kamil {

namespace {

std::wstring registry_text(const wchar_t* path, const wchar_t* value) {
    wchar_t buf[256] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, path, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
    return std::wstring(trim(std::wstring_view(buf)));
}

DWORD registry_number(const wchar_t* path, const wchar_t* value) {
    DWORD n = 0, size = sizeof(n);
    RegGetValueW(HKEY_LOCAL_MACHINE, path, value, RRF_RT_REG_DWORD, nullptr, &n, &size);
    return n;
}

std::wstring gigabytes(uint64_t bytes) {  // "31,8 GB", "476 GB", "1,9 TB"
    const bool tb = bytes >= 1000ull << 30;
    const double n = static_cast<double>(bytes) / (tb ? 1099511627776.0 : 1073741824.0);
    wchar_t buf[32];
    swprintf(buf, 32, n < 100 && (tb || n < 99.95) ? L"%.1f" : L"%.0f", n);
    std::wstring s = buf;
    if (s.ends_with(L".0")) s.resize(s.size() - 2);
    if (language() == Lang::Tr) std::replace(s.begin(), s.end(), L'.', L',');
    return s + (tb ? L" TB" : L" GB");
}

std::wstring one_space(std::wstring s) {  // "Intel(R) Core(TM) i7-1185G7 @ 3.00GHz   " -> "Intel Core i7-1185G7 @ 3.00GHz"
    for (const std::wstring_view mark : {std::wstring_view(L"(R)"), std::wstring_view(L"(TM)"), std::wstring_view(L"(r)"), std::wstring_view(L"(tm)"), std::wstring_view(L" CPU")})
        for (size_t at = s.find(mark); at != std::wstring::npos; at = s.find(mark)) s.erase(at, mark.size());
    std::wstring out;
    for (const wchar_t c : s)
        if (c != L' ' || (!out.empty() && out.back() != L' ')) out += c;
    return std::wstring(trim(std::wstring_view(out)));
}

int processor_cores() {
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    std::vector<BYTE> buf(size);
    if (!size || !GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data()), &size)) return 0;
    int cores = 0;
    for (DWORD at = 0; at < size; ++cores) at += std::max<DWORD>(8, reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + at)->Size);
    return cores;
}

SystemProduct system_product() {
    const DWORD provider = 'R' << 24 | 'S' << 16 | 'M' << 8 | 'B';
    std::vector<BYTE> buf(GetSystemFirmwareTable(provider, 0, nullptr, 0));
    if (buf.size() <= 8 || GetSystemFirmwareTable(provider, 0, buf.data(), static_cast<DWORD>(buf.size())) != buf.size()) return {};
    return read_smbios_system(std::span<const uint8_t>(buf).subspan(8));
}

}  // namespace

std::vector<PcFact> pc_facts() {
    using What = PcFact::What;
    std::vector<PcFact> out;
    auto add = [&](What what, std::wstring text, std::wstring more = {}) -> PcFact& {
        out.push_back({what, std::move(text), std::move(more), {}, false});
        return out.back();
    };
    {
        wchar_t name[256] = {}, user[UNLEN + 1] = {};
        DWORD n = 256, u = UNLEN + 1;
        GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &n);
        GetUserNameW(user, &u);
        add(What::Name, name, *user ? fmt(loc(L"user {}", L"kullanıcı {}"), user) : std::wstring());
    }
    {
        const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
        std::wstring product = registry_text(key, L"ProductName"), version = registry_text(key, L"DisplayVersion");
        const std::wstring build = registry_text(key, L"CurrentBuildNumber");
        if (version.empty()) version = registry_text(key, L"ReleaseId");
        // Windows 11 still calls itself 10 there.
        if (std::wcstoul(build.c_str(), nullptr, 10) >= 22000)
            if (const size_t at = product.find(L"Windows 10"); at != std::wstring::npos) product.replace(at, 10, L"Windows 11");
        add(What::Windows, product + (version.empty() ? L"" : L" " + version), build + L"." + std::to_wstring(registry_number(key, L"UBR")));
    }
    {
        SystemProduct p = system_product();
        const wchar_t* key = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
        std::wstring maker = widen(p.maker), model = widen(p.model);
        if (maker.empty()) maker = registry_text(key, L"SystemManufacturer");
        if (model.empty()) model = registry_text(key, L"SystemProductName");
        if (!model.empty()) add(What::Model, fold(model).rfind(fold(maker), 0) == 0 ? model : maker + L" " + model, p.serial.empty() ? std::wstring() : fmt(loc(L"serial number {}", L"seri no {}"), widen(p.serial)));
    }
    {
        const std::wstring name = one_space(registry_text(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString"));
        const int cores = processor_cores();
        const int threads = static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
        if (!name.empty()) add(What::Processor, name, fmt(loc(L"{} cores, {} threads", L"{} çekirdek, {} iş parçacığı"), std::to_wstring(cores ? cores : threads), std::to_wstring(threads)));
    }
    {
        MEMORYSTATUSEX m{};
        m.dwLength = sizeof(m);
        if (GlobalMemoryStatusEx(&m))
            add(What::Memory, fmt(loc(L"{} of {} in use", L"{} / {} kullanılıyor"), gigabytes(m.ullTotalPhys - m.ullAvailPhys), gigabytes(m.ullTotalPhys)),
                fmt(loc(L"{} free", L"{} boş"), gigabytes(m.ullAvailPhys)))
                .low = m.dwMemoryLoad >= 90;
    }
    for (const std::wstring& root : fixed_drives()) {
        ULARGE_INTEGER free{}, total{};
        if (!GetDiskFreeSpaceExW(root.c_str(), &free, &total, nullptr) || !total.QuadPart) continue;
        wchar_t label[MAX_PATH + 1] = {};
        GetVolumeInformationW(root.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0);
        PcFact& f = add(What::Disk, fmt(loc(L"{} {} free", L"{} {} boş"), root.substr(0, 2), gigabytes(free.QuadPart)), fmt(loc(L"of {}", L"toplam {}"), gigabytes(total.QuadPart)) + (*label ? L"  ·  " + std::wstring(label) : std::wstring()));
        f.folder = root;
        f.low = free.QuadPart < total.QuadPart / 20;
    }
    if (ComPtr<IDXGIFactory1> factory; SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i) {
            DXGI_ADAPTER_DESC1 d{};
            adapter->GetDesc1(&d);
            adapter.Reset();
            const std::wstring name = one_space(d.Description);
            const bool known = std::any_of(out.begin(), out.end(), [&](const PcFact& f) { return f.what == What::Graphics && f.text == name; });
            const bool drawn = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || (d.VendorId == 0x1414 && d.DeviceId == 0x8C);  // "Microsoft Basic Render Driver"
            if (!drawn && !known) add(What::Graphics, name, d.DedicatedVideoMemory >= 512ull << 20 ? gigabytes(d.DedicatedVideoMemory) : std::wstring());
        }
    }
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (!GetMonitorInfoW(monitor, &info) || !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) return TRUE;
            UINT dx = 96, dy = 96;
            if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy))) dx = 96;
            PcFact f;
            f.what = What::Screen;
            f.text = std::to_wstring(mode.dmPelsWidth) + L" × " + std::to_wstring(mode.dmPelsHeight);
            if (mode.dmDisplayFrequency > 1) f.text += L", " + std::to_wstring(mode.dmDisplayFrequency) + L" Hz";
            f.more = fmt(loc(L"scale {}%", L"ölçek %{}"), std::to_wstring(MulDiv(static_cast<int>(dx), 100, 96)));
            reinterpret_cast<std::vector<PcFact>*>(lp)->push_back(std::move(f));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    {
        const ULONGLONG minutes = GetTickCount64() / 60'000, hours = minutes / 60, days = hours / 24;
        const std::wstring text = days    ? fmt(loc(L"On for {} days {} hours", L"{} gün {} saattir açık"), std::to_wstring(days), std::to_wstring(hours % 24))
                                  : hours ? fmt(loc(L"On for {} hours {} minutes", L"{} saat {} dakikadır açık"), std::to_wstring(hours), std::to_wstring(minutes % 60))
                                          : fmt(loc(L"On for {} minutes", L"{} dakikadır açık"), std::to_wstring(minutes));
        FILETIME now{}, local{};
        GetSystemTimeAsFileTime(&now);
        const uint64_t then = (static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime) - GetTickCount64() * 10'000;
        const FILETIME start{static_cast<DWORD>(then), static_cast<DWORD>(then >> 32)};
        SYSTEMTIME st{};
        FileTimeToLocalFileTime(&start, &local);
        FileTimeToSystemTime(&local, &st);
        wchar_t since[40];
        swprintf(since, 40, L"%02u.%02u.%04u %02u:%02u", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute);
        add(What::Running, text, fmt(loc(L"since {}", L"{} tarihinden beri"), since));
    }
    return out;
}

}  // namespace kamil
