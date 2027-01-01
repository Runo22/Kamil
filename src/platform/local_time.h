#pragma once

#include <ctime>

#include "core/when.h"
#include "platform/win.h"

namespace kamil {

// The day and the minute now, in the computer's time zone.
inline Moment local_now() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return {make_day(t.wYear, t.wMonth, t.wDay), t.wHour * 60 + t.wMinute};
}

// Seconds since 1970, as they are kept in files; and the same in the computer's time zone.
inline int64_t unix_now() { return static_cast<int64_t>(_time64(nullptr)); }
inline Moment local_moment(int64_t unix_time) {
    const __time64_t t = unix_time;
    tm local{};
    if (_localtime64_s(&local, &t) != 0) return {};
    return {make_day(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday), local.tm_hour * 60 + local.tm_min};
}

}  // namespace kamil
