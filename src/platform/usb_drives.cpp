#include "platform/usb_drives.h"

#include "platform/win.h"

#include <cfgmgr32.h>
#include <setupapi.h>
#include <winevt.h>
#include <winioctl.h>

#include <algorithm>
#include <cwctype>
#include <optional>

#ifndef KAMIL_USB_DEVICE  // tools/desktop/usb_lab.cpp has another one: its computers have no USB
#define KAMIL_USB_DEVICE L"USB\\VID_"
#endif

namespace kamil {

namespace {

// GUID_DEVINTERFACE_DISK (ntddstor.h)
const GUID kDiskInterface = {0x53F56307, 0xB6BF, 0x11D0, {0x94, 0xF2, 0x00, 0xA0, 0xC9, 0x1E, 0xFB, 0x8B}};

class File {
public:
    File(const std::wstring& path, DWORD access)
        : h_(CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr)) {}
    ~File() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    explicit operator bool() const { return h_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return h_; }

private:
    HANDLE h_;
};

// Which disk a volume or a disk handle belongs to.
std::optional<DWORD> disk_number(const File& f) {
    STORAGE_DEVICE_NUMBER n{};
    DWORD got = 0;
    if (!f || !DeviceIoControl(f.get(), IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &n, sizeof(n), &got, nullptr) || n.DeviceType != FILE_DEVICE_DISK) return std::nullopt;
    return n.DeviceNumber;
}

std::wstring device_id(DEVINST dev) {
    wchar_t id[MAX_DEVICE_ID_LEN] = {};
    if (CM_Get_Device_IDW(dev, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return {};
    std::wstring s = id;
    for (auto& c : s) c = static_cast<wchar_t>(std::towupper(c));
    return s;
}

// What is pulled out of the socket: the nearest "USB\VID_..." above the disk; of a device with several functions
// ("&MI_00") the whole. A disk on another bus, or one that is built in, has none.
std::wstring usb_device_of(DEVINST dev) {
    for (int depth = 0; depth < 12; ++depth) {
        const std::wstring id = device_id(dev);
        if (id.rfind(KAMIL_USB_DEVICE, 0) == 0 && id.find(L"&MI_") == std::wstring::npos) {
            DWORD capabilities = 0;
            ULONG size = sizeof(capabilities);
            if (CM_Get_DevNode_Registry_PropertyW(dev, CM_DRP_CAPABILITIES, nullptr, &capabilities, &size, 0) == CR_SUCCESS && !(capabilities & CM_DEVCAP_REMOVABLE)) return {};
            return id;
        }
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, dev, 0) != CR_SUCCESS) return {};
        dev = parent;
    }
    return {};
}

std::wstring disk_name(HDEVINFO set, SP_DEVINFO_DATA* dev) {
    wchar_t buf[256] = {};
    for (const DWORD property : {static_cast<DWORD>(SPDRP_FRIENDLYNAME), static_cast<DWORD>(SPDRP_DEVICEDESC)}) {
        if (!SetupDiGetDeviceRegistryPropertyW(set, dev, property, nullptr, reinterpret_cast<BYTE*>(buf), sizeof(buf) - sizeof(wchar_t), nullptr) || !*buf) continue;
        std::wstring s = buf;  // "SanDisk Ultra USB Device"
        const std::wstring_view tail = L" USB Device";
        if (s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0) s.resize(s.size() - tail.size());
        std::wstring out;  // several spaces stand in some of them
        for (const wchar_t c : s)
            if (c != L' ' || (!out.empty() && out.back() != L' ')) out += c;
        while (!out.empty() && out.back() == L' ') out.pop_back();
        if (!out.empty()) return out;
    }
    return L"USB";
}

// "Visual Studio Code" for Code.exe, "Code" for a program that does not say what it is.
std::wstring program_name(const std::wstring& exe) {
    std::wstring name = exe.substr(exe.find_last_of(L'\\') + 1);
    if (const size_t dot = name.rfind(L'.'); dot != std::wstring::npos && dot > 0) name.resize(dot);
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &handle);
    std::vector<BYTE> info(size);
    if (!size || !GetFileVersionInfoW(exe.c_str(), 0, size, info.data())) return name;
    struct Language {
        WORD language, codepage;
    }* language = nullptr;
    UINT bytes = 0;
    if (!VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&language), &bytes) || bytes < sizeof(Language)) return name;
    wchar_t key[64];
    swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", language->language, language->codepage);
    wchar_t* text = nullptr;
    if (VerQueryValueW(info.data(), key, reinterpret_cast<void**>(&text), &bytes) && bytes > 1 && *text) name.assign(text, wcsnlen(text, bytes));
    return name;
}

// Which programs refused to let the device go: Windows writes that down in the System log, one event 225 of Kernel-PnP
// for each program and attempt. Only those of this session when there are any: nobody can close a service.
std::vector<std::wstring> programs_that_refused(const std::wstring& device) {
    std::vector<std::wstring> mine, others;
    const HMODULE dll = LoadLibraryExW(L"wevtapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);  // needed here only
    if (!dll) return mine;
    const auto load = [dll]<typename F>(F*& f, const char* name) { return (f = reinterpret_cast<F*>(reinterpret_cast<void*>(GetProcAddress(dll, name)))) != nullptr; };
    decltype(EvtQuery)* query = nullptr;
    decltype(EvtNext)* next = nullptr;
    decltype(EvtRender)* render = nullptr;
    decltype(EvtCreateRenderContext)* create = nullptr;
    decltype(EvtClose)* close = nullptr;
    if (!load(query, "EvtQuery") || !load(next, "EvtNext") || !load(render, "EvtRender") || !load(create, "EvtCreateRenderContext") || !load(close, "EvtClose")) return mine;
    LPCWSTR values[] = {L"Event/EventData/Data[@Name='ProcessId']", L"Event/EventData/Data[@Name='ProcessName']", L"Event/EventData/Data[@Name='DeviceInstance']"};
    const EVT_HANDLE context = create(3, values, EvtRenderContextValues);
    const EVT_HANDLE found = query(nullptr, L"System", L"*[System[Provider[@Name='Microsoft-Windows-Kernel-PnP'] and EventID=225 and TimeCreated[timediff(@SystemTime) <= 5000]]]",
                                   EvtQueryChannelPath | EvtQueryReverseDirection);
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    EVT_HANDLE event = nullptr;
    DWORD n = 0;
    for (int i = 0; context && found && i < 200 && next(found, 1, &event, 500, 0, &n) && n; ++i) {
        std::vector<EVT_VARIANT> v(256);  // the texts are behind the three values
        DWORD used = 0, count = 0;
        const bool ok = render(context, event, EvtRenderEventValues, static_cast<DWORD>(v.size() * sizeof(EVT_VARIANT)), v.data(), &used, &count) && count == 3 &&
                        v[0].Type == EvtVarTypeUInt32 && v[1].Type == EvtVarTypeString && v[2].Type == EvtVarTypeString;
        close(event);
        const DWORD pid = ok ? v[0].UInt32Val : 0;
        if (pid <= 4 || _wcsicmp(v[2].StringVal, device.c_str()) != 0) continue;
        std::wstring name = program_name(L"\\\\?\\GLOBALROOT" + std::wstring(v[1].StringVal));  // "\Device\HarddiskVolume3\Windows\..."
        DWORD of = 0;
        auto& list = ProcessIdToSessionId(pid, &of) && of == session ? mine : others;
        if (std::find(list.begin(), list.end(), name) == list.end()) list.push_back(std::move(name));
    }
    if (found) close(found);
    if (context) close(context);
    FreeLibrary(dll);
    return mine.empty() ? others : mine;
}

}  // namespace

std::vector<UsbDrive> list_usb_drives() {
    DWORD old_mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);  // a card reader without a card: no message box
    // Which disk each letter is on. Nothing here touches the disks: one inside the computer may be asleep.
    struct Volume {
        std::wstring letter;
        DWORD disk;
    };
    std::vector<Volume> volumes;
    wchar_t windows[MAX_PATH] = {};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const auto system = disk_number(File(L"\\\\.\\" + std::wstring(windows, 2), 0));  // Windows may run from a USB disk itself
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(letters & (1u << i))) continue;
        const std::wstring letter = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":";
        const UINT type = GetDriveTypeW((letter + L"\\").c_str());  // a USB hard disk is a "fixed" one
        if (type != DRIVE_REMOVABLE && type != DRIVE_FIXED) continue;
        if (const auto disk = disk_number(File(L"\\\\.\\" + letter, 0)); disk && disk != system) volumes.push_back({letter, *disk});
    }
    std::vector<UsbDrive> drives;
    const HDEVINFO set = volumes.empty() ? INVALID_HANDLE_VALUE : SetupDiGetClassDevsW(&kDiskInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA face{};
    face.cbSize = sizeof(face);
    for (DWORD i = 0; set != INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(set, nullptr, &kDiskInterface, i, &face); ++i) {
        BYTE buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 1024 * sizeof(wchar_t)] = {};
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer);
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof(dev);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &face, detail, sizeof(buffer), nullptr, &dev)) continue;
        const std::wstring id = usb_device_of(dev.DevInst);
        const auto disk = id.empty() ? std::nullopt : disk_number(File(detail->DevicePath, 0));
        if (!disk) continue;
        for (const Volume& v : volumes) {
            if (v.disk != *disk) continue;
            const std::wstring root = v.letter + L"\\";
            wchar_t label[MAX_PATH + 1] = {};
            if (!GetVolumeInformationW(root.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0) && GetLastError() == ERROR_NOT_READY) continue;  // no card in it
            auto drive = std::find_if(drives.begin(), drives.end(), [&](const UsbDrive& d) { return d.id == id; });
            if (drive == drives.end()) drive = drives.insert(drives.end(), {id, disk_name(set, &dev), {}, {}, 0, 0});
            if (drive->label.empty()) drive->label = label;
            drive->volumes.push_back(v.letter);
            ULARGE_INTEGER size{}, free{};
            if (GetDiskFreeSpaceExW(root.c_str(), nullptr, &size, &free)) drive->size += size.QuadPart, drive->free += free.QuadPart;
        }
    }
    if (set != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set);
    SetThreadErrorMode(old_mode, nullptr);
    std::sort(drives.begin(), drives.end(), [](const UsbDrive& a, const UsbDrive& b) { return a.volumes.front() < b.volumes.front(); });
    return drives;
}

EjectResult eject_usb_drive(const UsbDrive& drive) {
    EjectResult r;
    std::wstring id = drive.id;
    DEVINST dev = 0;
    if (CM_Locate_DevNodeW(&dev, id.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
        r.status = EjectResult::Status::Gone;
        return r;
    }
    PNP_VETO_TYPE veto = PNP_VetoTypeUnknown;
    wchar_t who[MAX_PATH] = {};
    CONFIGRET cr = CR_FAILURE;
    for (int attempt = 0; attempt < 4; ++attempt) {  // a virus scanner or the preview of Explorer lets go after a moment
        if (attempt) Sleep(350);
        veto = PNP_VetoTypeUnknown;
        *who = 0;
        cr = CM_Request_Device_EjectW(dev, &veto, who, MAX_PATH, 0);  // with a place for the answer Windows shows no message
        if (cr == CR_SUCCESS && veto == PNP_VetoTypeUnknown) {
            r.status = EjectResult::Status::Done;
            return r;
        }
        if (veto == PNP_VetoInsufficientRights || veto == PNP_VetoIllegalDeviceRequest || cr == CR_ACCESS_DENIED) break;
    }
    r.detail = L"CONFIGRET " + std::to_wstring(cr) + L", veto " + std::to_wstring(static_cast<int>(veto)) + L" " + who;
    switch (veto) {
        case PNP_VetoInsufficientRights: r.status = EjectResult::Status::Denied; break;
        case PNP_VetoAlreadyRemoved: r.status = EjectResult::Status::Gone; break;
        case PNP_VetoTypeUnknown: r.status = cr == CR_ACCESS_DENIED ? EjectResult::Status::Denied : EjectResult::Status::Failed; break;
        case PNP_VetoIllegalDeviceRequest:
        case PNP_VetoInsufficientPower:
        case PNP_VetoNonDisableable: break;  // it cannot be removed at all
        default:
            r.status = EjectResult::Status::InUse;
            for (int wait = 0; wait < 4 && r.programs.empty(); ++wait) {  // it takes a moment until they are in the log
                Sleep(100);
                r.programs = programs_that_refused(drive.id);
            }
    }
    return r;
}

}  // namespace kamil
