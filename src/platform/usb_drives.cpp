#include "platform/usb_drives.h"

#include "platform/win.h"

#include <cfgmgr32.h>
#include <setupapi.h>
#include <winioctl.h>
#include <winternl.h>

#include <algorithm>
#include <cwctype>
#include <optional>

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
        if (id.rfind(L"USB\\VID_", 0) == 0 && id.find(L"&MI_") == std::wstring::npos) {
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

// The processes that have a file open on this volume, as far as Windows tells.
std::vector<std::wstring> programs_on(const std::wstring& volume) {
    struct ProcessIds {  // FILE_PROCESS_IDS_USING_FILE_INFORMATION
        ULONG count;
        ULONG_PTR ids[255];
    };
    using Query = NTSTATUS(NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
    std::vector<std::wstring> names;
    const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile")));
    if (!query) return names;
    for (const std::wstring& path : {L"\\\\.\\" + volume, volume + L"\\"}) {
        const File f(path, FILE_READ_ATTRIBUTES);
        ProcessIds ids{};
        IO_STATUS_BLOCK io{};
        if (!f || query(f.get(), &io, &ids, sizeof(ids), 47 /* FileProcessIdsUsingFileInformation */) < 0) continue;
        for (ULONG i = 0; i < std::min<ULONG>(ids.count, 255); ++i) {
            const DWORD pid = static_cast<DWORD>(ids.ids[i]);
            if (pid <= 4 || pid == GetCurrentProcessId()) continue;
            const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!p) continue;
            wchar_t file[MAX_PATH] = {};
            DWORD n = MAX_PATH;
            if (QueryFullProcessImageNameW(p, 0, file, &n)) {
                const std::wstring name = program_name(std::wstring(file, n));
                if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
            }
            CloseHandle(p);
        }
    }
    return names;
}

}  // namespace

std::vector<UsbDrive> list_usb_drives() {
    DWORD old_mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);  // a card reader without a card: no message box
    struct Volume {
        DWORD disk = 0;
        std::wstring letter, label;
        uint64_t size = 0, free = 0;
    };
    std::vector<Volume> volumes;
    wchar_t windows[MAX_PATH] = {};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(letters & (1u << i))) continue;
        Volume v;
        v.letter = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":";
        const std::wstring root = v.letter + L"\\";
        const UINT type = GetDriveTypeW(root.c_str());  // a USB hard disk is a "fixed" one
        if ((type != DRIVE_REMOVABLE && type != DRIVE_FIXED) || std::towupper(windows[0]) == L'A' + i) continue;
        const auto disk = disk_number(File(L"\\\\.\\" + v.letter, 0));
        if (!disk) continue;
        wchar_t label[MAX_PATH + 1] = {};
        if (!GetVolumeInformationW(root.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0) && GetLastError() == ERROR_NOT_READY) continue;  // no card in it
        v.label = label;
        ULARGE_INTEGER size{}, free{};
        if (GetDiskFreeSpaceExW(root.c_str(), nullptr, &size, &free)) v.size = size.QuadPart, v.free = free.QuadPart;
        v.disk = *disk;
        volumes.push_back(std::move(v));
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
        const auto disk = disk_number(File(detail->DevicePath, 0));
        if (!disk || std::none_of(volumes.begin(), volumes.end(), [&](const Volume& v) { return v.disk == *disk; })) continue;
        const std::wstring id = usb_device_of(dev.DevInst);
        if (id.empty()) continue;
        auto drive = std::find_if(drives.begin(), drives.end(), [&](const UsbDrive& d) { return d.id == id; });
        if (drive == drives.end()) {
            drives.push_back({id, disk_name(set, &dev), {}, {}, 0, 0});
            drive = drives.end() - 1;
        }
        for (const Volume& v : volumes) {
            if (v.disk != *disk) continue;
            if (drive->label.empty()) drive->label = v.label;
            drive->volumes.push_back(v.letter);
            drive->size += v.size;
            drive->free += v.free;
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
        if (veto == PNP_VetoInsufficientRights || cr == CR_ACCESS_DENIED) break;
    }
    r.detail = L"CONFIGRET " + std::to_wstring(cr) + L", veto " + std::to_wstring(static_cast<int>(veto)) + L" " + who;
    if (veto == PNP_VetoInsufficientRights || cr == CR_ACCESS_DENIED) {
        r.status = EjectResult::Status::Denied;
    } else if (cr == CR_REMOVE_VETOED || veto != PNP_VetoTypeUnknown) {
        r.status = EjectResult::Status::InUse;
        for (const std::wstring& v : drive.volumes)
            for (std::wstring& p : programs_on(v))
                if (std::find(r.programs.begin(), r.programs.end(), p) == r.programs.end()) r.programs.push_back(std::move(p));
    }
    return r;
}

}  // namespace kamil
