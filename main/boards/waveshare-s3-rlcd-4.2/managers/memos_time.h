#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <string>

// Parsing helper for the RFC 3339 timestamps returned by Memos 0.26+/26.x
// (for example "2026-12-28T00:15:00Z"). No ESP-IDF dependency so it can be
// unit-tested on the host.
namespace memos_time {

namespace detail {

inline bool Digit(const std::string& value, std::size_t position) {
    return position < value.size() && value[position] >= '0' &&
           value[position] <= '9';
}

inline int Number(const std::string& value, std::size_t position,
                  std::size_t count) {
    int result = 0;
    for (std::size_t i = 0; i < count; ++i) {
        result = result * 10 + (value[position + i] - '0');
    }
    return result;
}

inline bool IsLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

inline int DaysInMonth(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30,
                                31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && IsLeapYear(year)) return 29;
    return kDays[month - 1];
}

// Days since 1970-01-01 for a proleptic Gregorian date.
inline int64_t DaysFromCivil(int year, int month, int day) {
    const int64_t y = static_cast<int64_t>(year) -
                      (month <= 2 ? 1 : 0);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned month_adjusted =
        static_cast<unsigned>(month > 2 ? month - 3 : month + 9);
    const unsigned doy =
        (153u * month_adjusted + 2u) / 5u + static_cast<unsigned>(day) - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

}  // namespace detail

inline bool ParseRfc3339(const std::string& value, std::time_t* output) {
    if (!output || value.size() < 20) return false;
    for (std::size_t i : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u,
                          11u, 12u, 14u, 15u, 17u, 18u}) {
        if (!detail::Digit(value, i)) return false;
    }
    if (value[4] != '-' || value[7] != '-' ||
        !(value[10] == 'T' || value[10] == 't')) {
        return false;
    }
    if (value[13] != ':' || value[16] != ':') return false;

    const int year = detail::Number(value, 0, 4);
    const int month = detail::Number(value, 5, 2);
    const int day = detail::Number(value, 8, 2);
    const int hour = detail::Number(value, 11, 2);
    const int minute = detail::Number(value, 14, 2);
    const int second = detail::Number(value, 17, 2);
    if (month < 1 || month > 12 || day < 1 ||
        day > detail::DaysInMonth(year, month) ||
        hour > 23 || minute > 59 || second > 59) {
        return false;
    }

    std::size_t position = 19;
    if (position < value.size() && value[position] == '.') {
        ++position;
        const std::size_t begin = position;
        while (position < value.size() && detail::Digit(value, position)) {
            ++position;
        }
        if (position == begin) return false;
    }

    int offset_seconds = 0;
    if (position < value.size() &&
        (value[position] == 'Z' || value[position] == 'z')) {
        ++position;
    } else if (position < value.size() &&
               (value[position] == '+' || value[position] == '-')) {
        const bool positive = value[position] == '+';
        ++position;
        if (position + 2 > value.size() ||
            !detail::Digit(value, position) ||
            !detail::Digit(value, position + 1)) {
            return false;
        }
        const int offset_hour = detail::Number(value, position, 2);
        position += 2;
        if (position < value.size() && value[position] == ':') ++position;
        if (position + 2 > value.size() ||
            !detail::Digit(value, position) ||
            !detail::Digit(value, position + 1)) {
            return false;
        }
        const int offset_minute = detail::Number(value, position, 2);
        position += 2;
        if (offset_hour > 14 || offset_minute > 59) return false;
        offset_seconds = (offset_hour * 60 + offset_minute) * 60;
        if (positive) offset_seconds = -offset_seconds;
    } else {
        return false;
    }
    if (position != value.size()) return false;

    const int64_t days = detail::DaysFromCivil(year, month, day);
    int64_t epoch = days * 86400 +
                    hour * 3600 + minute * 60 + second + offset_seconds;
    if (epoch < 0) return false;
    *output = static_cast<std::time_t>(epoch);
    return true;
}

}  // namespace memos_time
