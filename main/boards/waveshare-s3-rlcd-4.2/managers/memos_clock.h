#pragma once

#include <ctime>

// Memos times are shown in Beijing time (UTC+8) regardless of the device's
// current TZ environment. China has no daylight-saving transitions.
namespace memos_clock {

constexpr int kBeijingOffsetSeconds = 8 * 60 * 60;

inline bool ToBeijingTime(std::time_t epoch, struct tm* out) {
    if (!out) return false;
    const std::time_t shifted =
        epoch + static_cast<std::time_t>(kBeijingOffsetSeconds);
    return gmtime_r(&shifted, out) != nullptr;
}

}  // namespace memos_clock
