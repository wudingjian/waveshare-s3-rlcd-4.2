#pragma once

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string>

// Clothing advice for the weather board. It only uses values already present
// in the daily forecast, so no additional network request or credential is
// needed. Kept free of LVGL/ESP-IDF dependencies for host tests.
namespace weather_advice {

struct ClothingInput {
    bool has_temperature_range = false;
    int temp_min = 0;
    int temp_max = 0;
    int wind_scale = 0;
    std::string weather_text;
};

inline bool ParseTemperature(const std::string& text, int* temperature) {
    if (!temperature || text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || value < -100 || value > 100) {
        return false;
    }
    while (*end == ' ' || *end == '\t') ++end;
    if (*end != '\0') return false;
    *temperature = static_cast<int>(value);
    return true;
}

inline int MaxWindScale(const std::string& text) {
    int maximum = 0;
    const char* position = text.c_str();
    while (*position != '\0') {
        if (*position < '0' || *position > '9') {
            ++position;
            continue;
        }
        char* end = nullptr;
        const long value = std::strtol(position, &end, 10);
        if (end == position) {
            ++position;
            continue;
        }
        if (value >= 0 && value <= 17 && value > maximum) {
            maximum = static_cast<int>(value);
        }
        position = end;
    }
    return maximum;
}

inline std::string ClothingAdvice(const ClothingInput& input) {
    if (!input.has_temperature_range) return "";

    const int high = input.temp_max;
    const int low = input.temp_min;
    std::string advice;
    if (high <= 0) {
        advice = "厚羽绒服、帽子手套";
    } else if (high <= 5) {
        advice = "羽绒服或厚棉服";
    } else if (high <= 10) {
        advice = "厚外套内搭毛衣";
    } else if (high <= 15) {
        advice = "夹克或薄羽绒";
    } else if (high <= 20) {
        advice = "长袖衬衫或卫衣";
    } else if (high <= 25) {
        advice = "长袖衬衫或薄上衣";
    } else if (high <= 30) {
        advice = "短袖或薄款衣裤";
    } else {
        advice = "轻薄透气短袖";
    }

    if (high > 0 && high - low >= 10) {
        advice += "，早晚加件外套";
    }
    if (input.wind_scale >= 6) {
        advice += "，注意防风";
    }
    if (input.weather_text.find("雪") != std::string::npos) {
        advice += "，注意防滑";
    }
    return advice;
}

}  // namespace weather_advice
