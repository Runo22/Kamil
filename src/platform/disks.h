#pragma once

// The disks as the searches need them: for a name on all of them (core/disk_search.h), for a text in files (core/text_search.h).

#include <functional>
#include <string>
#include <vector>

#include "core/disk_search.h"
#include "core/text_search.h"

namespace kamil {

// The fixed drives ("C:\", "D:\"). No network, no USB stick, no optical drive: asking those may take seconds.
std::vector<std::wstring> fixed_drives();

// What a folder holds, without what Windows hides as its own (System Volume Information, the recycle bin, the old
// folder names that are links). A folder that may not be opened is empty.
void list_folder(const std::wstring& dir, const std::function<void(const FolderEntry&)>& entry);

TextSource disk_text_source();

}  // namespace kamil
