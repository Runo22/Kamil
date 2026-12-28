#pragma once

#include "core/when.h"
#include "platform/win.h"

namespace kamil {

// The day and the minute now, in the computer's time zone.
inline Moment local_now() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return {make_day(t.wYear, t.wMonth, t.wDay), t.wHour * 60 + t.wMinute};
}

}  // namespace kamil
