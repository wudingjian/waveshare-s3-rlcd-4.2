#pragma once

#include <cstdint>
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

// Reconstruct the wall-clock time of a past successful refresh from the
// current wall clock and elapsed monotonic uptime. This keeps "updated at"
// correct when NTP calibrates the system clock after the first Memos refresh.
inline std::time_t RefreshEpochAt(std::time_t now_epoch,
                                 uint32_t success_uptime_ms,
                                 uint32_t now_uptime_ms) {
    if (success_uptime_ms == 0 || now_epoch <= 0) return 0;
    const uint32_t age_seconds =
        (now_uptime_ms - success_uptime_ms) / 1000U;
    if (static_cast<uint64_t>(age_seconds) >=
        static_cast<uint64_t>(now_epoch)) {
        return 0;
    }
    return now_epoch - static_cast<std::time_t>(age_seconds);
}

}  // namespace memos_clock
