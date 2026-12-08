#pragma once

// teamviewer: saved TeamViewer devices, connected to from the search ("tw office").
//
//   teamviewer:
//     - { name: Office, id: '123 456 789', keyword: of }
//     - { name: Test bench, id: 987654321 }
//
// Passwords are never in settings.yaml: Kamil keeps them in the Windows Credential Manager
// (generic credential "Kamil:TeamViewer:<id>"), see app_teamviewer.cpp.

#include <string>
#include <string_view>
#include <vector>

#include "core/settings.h"

namespace kamil {

struct TeamViewerDevice {
    std::wstring name;
    std::wstring id;              // digits only
    std::wstring keyword_folded;  // typed exactly, puts the device first; empty: none
};

// "123 456 789", "1-650-942-520", "123456789" -> digits; empty when it is not a TeamViewer ID
// (8 to 12 digits after spaces, dashes and dots are dropped).
std::wstring normalize_teamviewer_id(std::wstring_view text);

// "1650942520" -> "1 650 942 520": groups of three from the right, as TeamViewer shows IDs.
std::wstring format_teamviewer_id(std::wstring_view id);

// Reads the teamviewer objects. Entries without a valid id are dropped and described in `problems`;
// a second entry with the same id is dropped silently. An entry without a name is named by its id.
std::vector<TeamViewerDevice> parse_teamviewer(const Value::Objects& objects, std::vector<std::wstring>* problems);

enum class TeamViewerMode { Control, FileTransfer };

// Arguments for TeamViewer.exe: "-i <id>" [--Password <pw>] [-m fileTransfer].
std::wstring teamviewer_args(const std::wstring& id, TeamViewerMode mode, const std::wstring& password);

// Name of the Windows credential that holds a device's password.
std::wstring teamviewer_credential_name(const std::wstring& id);

}  // namespace kamil
