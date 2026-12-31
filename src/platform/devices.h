#pragma once

// What is plugged into this computer (core/devices.h).

#include <string>
#include <vector>

#include "core/devices.h"

namespace kamil {

// Takes a tenth of a second: not for the UI thread.
std::vector<Device> list_devices();

// "The driver is not installed", for the codes one meets; empty for the others.
std::wstring device_problem_text(unsigned long problem);

}  // namespace kamil
