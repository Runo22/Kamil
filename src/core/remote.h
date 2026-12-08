#pragma once

// remote: computers you connect to with TeamViewer or Windows Remote Desktop, by IP address,
// computer name or TeamViewer ID. Works offline in the LAN.
//
//   remote:
//     lan: ['192.168.1.']                     # "tw 50" -> 192.168.1.50, "tw 2.50" -> 192.168.2.50
//     devices:
//       - { name: Office, host: 50, keyword: of }          # 192.168.1.50, TeamViewer
//       - { name: Build server, host: buildpc, with: rdp }  # computer name, Remote Desktop
//       - { name: Customer, host: '123 456 789' }          # TeamViewer ID (needs the internet)
//
// Passwords are never in settings.yaml: TeamViewer ones are kept in the Windows Credential Manager
// (generic credential "Kamil:TeamViewer:<host>"); Remote Desktop remembers its own.

#include <string>
#include <string_view>
#include <vector>

#include "core/settings.h"

namespace kamil {

enum class RemoteVia { TeamViewer, Rdp };

struct RemoteDevice {
    std::wstring name;
    std::wstring host;            // IPv4, computer name, or TeamViewer ID (digits only)
    RemoteVia via = RemoteVia::TeamViewer;
    std::wstring keyword_folded;  // typed exactly, puts the device first; empty: none
};

// "123 456 789", "1-650-942-520", "123456789" -> digits; empty when it is not a TeamViewer ID
// (8 to 12 digits after spaces, dashes and dots are dropped; a dotted IPv4 address is not an ID).
std::wstring normalize_teamviewer_id(std::wstring_view text);

// "1650942520" -> "1 650 942 520": groups of three from the right, as TeamViewer shows IDs.
std::wstring format_teamviewer_id(std::wstring_view id);

// A host as shown: TeamViewer IDs grouped, everything else as it is.
std::wstring format_remote_host(const std::wstring& host);
bool is_teamviewer_id(const std::wstring& host);  // digits only, 8 to 12

// "192.168.1.", "192.168.1", "192.168.1.x", "192.168.1.0/24" -> "192.168.1." (1 to 3 octets and a
// dot); empty when it is not a network prefix.
std::wstring normalize_lan_prefix(std::wstring_view text);

// Addresses meant by what was typed: a full IPv4 address or a TeamViewer ID is itself; "50" or
// "2.50" (1 to 3 octets) is completed from each LAN prefix ("192.168.1." + "50", "192.168." + "2.50"),
// in prefix order, without repeats. Anything else (a name) gives nothing.
std::vector<std::wstring> expand_remote_address(std::wstring_view typed, const std::vector<std::wstring>& lan);

// A device's host from settings: an address as above (the first completion), or a computer name
// (letters, digits, '-', '.', '_'). Empty when unusable.
std::wstring normalize_remote_host(std::wstring_view text, const std::vector<std::wstring>& lan);

// Reads remote.devices. Entries without a usable host are dropped and described in `problems`; a
// second entry with the same host is dropped silently. An entry without a name is named by its host.
// Remote Desktop cannot use a TeamViewer ID: such an entry uses TeamViewer.
std::vector<RemoteDevice> parse_remote_devices(const Value::Objects& objects, const std::vector<std::wstring>& lan,
                                               std::vector<std::wstring>* problems);

enum class TeamViewerMode { Control, FileTransfer };

// Arguments for TeamViewer.exe: "-i <host>" [--Password <pw>] [-m fileTransfer].
std::wstring teamviewer_args(const std::wstring& host, TeamViewerMode mode, const std::wstring& password);

// Arguments for mstsc.exe: "/v:<host>" [/f].
std::wstring rdp_args(const std::wstring& host, bool full_screen);

// Name of the Windows credential that holds a device's TeamViewer password.
std::wstring teamviewer_credential_name(const std::wstring& host);

}  // namespace kamil
