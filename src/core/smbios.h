#pragma once

// The maker, model and serial number of a computer in the tables of its firmware (SMBIOS, structure type 1).

#include <cstdint>
#include <span>
#include <string>

namespace kamil {

struct SystemProduct {
    std::string maker, model, serial;  // empty: not there, or a placeholder ("To be filled by O.E.M.")
};

// `tables`: the structures one after the other, as GetSystemFirmwareTable gives them behind its header of 8 bytes.
SystemProduct read_smbios_system(std::span<const uint8_t> tables);

}  // namespace kamil
