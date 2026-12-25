#pragma once

// remote: computers you connect to with TeamViewer or Windows Remote Desktop, by IP address,
// computer name, offline in the LAN (no TeamViewer IDs, no internet).
//
//   remote:
//     lan: ['192.168.1.']                     # "tw 50" -> 192.168.1.50, "tw 2.50" -> 192.168.2.50
//     devices:
//       - { name: Office, host: 50, keyword: of }          # 192.168.1.50, TeamViewer
//       - { name: Build server, host: buildpc, with: rdp }  # computer name, Remote Desktop
//       - { name: NAS, host: 20, with: folder }            # \\192.168.1.20 in Explorer
//
// Passwords are never in settings.yaml: TeamViewer ones are kept in the Windows Credential Manager
// (generic credentials "Kamil:TeamViewer:<host>", and "Kamil:TeamViewer" for every host that has none
// of its own); Remote Desktop remembers its own.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/settings.h"

namespace kamil {

enum class RemoteVia { TeamViewer, Rdp, Folder };  // Folder: the shared folders, \\host in Explorer

struct RemoteDevice {
    std::wstring name;
    std::wstring host;            // IPv4 address or computer name
    RemoteVia via = RemoteVia::TeamViewer;  // what Enter uses until another way was used for this host
    std::wstring keyword_folded;  // typed exactly, puts the device first; empty: none
};

// "192.168.1.", "192.168.1", "192.168.1.x", "192.168.1.0/24" -> "192.168.1." (1 to 3 octets and a
// dot); empty when it is not a network prefix.
std::wstring normalize_lan_prefix(std::wstring_view text);

// Addresses meant by what was typed: a full IPv4 address is itself; "50" or
// "2.50" (1 to 3 octets) is completed from each LAN prefix ("192.168.1." + "50", "192.168." + "2.50"),
// in prefix order, without repeats. Anything else (a name) gives nothing.
std::vector<std::wstring> expand_remote_address(std::wstring_view typed, const std::vector<std::wstring>& lan);

// Addresses of private networks (10.x, 172.16-31.x, 192.168.x, link-local, 100.64-127.x of VPNs) and of this
// computer, in host byte order. Kamil connects to no other one before Enter is pressed.
bool is_private_address(uint32_t ipv4);

// Letters, digits, '-', '.', '_', with at least one letter: "buildpc", "nas-2.local".
bool is_computer_name(std::wstring_view s);

// A device's host from settings: an address as above (the first completion), or a computer name.
// Empty when unusable.
std::wstring normalize_remote_host(std::wstring_view text, const std::vector<std::wstring>& lan);

// Reads remote.devices. Entries without a usable host are dropped and described in `problems`; a
// second entry with the same host is dropped silently. An entry without a name is named by its host.
std::vector<RemoteDevice> parse_remote_devices(const Value::Objects& objects, const std::vector<std::wstring>& lan,
                                               std::vector<std::wstring>* problems);

enum class TeamViewerMode { Control, FileTransfer };

// Arguments for TeamViewer.exe: "-i <host>" [--Password <pw>] [-m fileTransfer]. `base64`: the password
// as --PasswordB64 (its UTF-8 bytes in Base64) instead. So is one that starts with '-', which would be
// read as the next option.
std::wstring teamviewer_args(const std::wstring& host, TeamViewerMode mode, const std::wstring& password, bool base64 = false);

// Arguments for mstsc.exe: "/v:<host>" [/f].
std::wstring rdp_args(const std::wstring& host, bool full_screen);

// "\\192.168.1.50": the host's shared folders, opened in Explorer.
std::wstring remote_share_path(const std::wstring& host);

// Name of the Windows credential that holds a host's TeamViewer password; an empty host: the password
// for every host that has none of its own.
std::wstring teamviewer_credential_name(const std::wstring& host);

}  // namespace kamil
