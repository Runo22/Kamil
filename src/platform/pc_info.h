#pragma once

// What one is asked about a computer: its name, Windows, the processor, how much memory and disk is free.

#include <string>
#include <vector>

namespace kamil {

struct PcFact {
    enum class What { Name, Windows, Model, Processor, Memory, Disk, Graphics, Screen, Running };
    What what = What::Name;
    std::wstring text;    // "Windows 10 Pro 22H2", in the language of the UI
    std::wstring more;    // "19045.5011"
    std::wstring folder;  // Disk: "C:\"
    bool low = false;     // Disk, Memory: hardly anything is left
};

// Asks the disks and the graphics driver: not for the UI thread.
std::vector<PcFact> pc_facts();

}  // namespace kamil
