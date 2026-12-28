// 天气看板 —— 独立全屏页
//
// 400x300 白底黑字、无卡片边框。内容参考 wickenzh/ESP32-S3-RLCD-4.2：
// 顶部状态栏（设备温湿度、日期、时间、WiFi/电量）+ 分隔线
// 左侧当前天气与今日温度范围
// 右侧 6 日预报（星期/日期、天气图标、天气文字、最低/最高温）
// 下方 AQI、湿度、风力、日出日落、预警、出行建议和穿衣建议

#include "custom_lcd_display.h"
#include "managers/weather_advice.h"

#include <esp_log.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

LV_FONT_DECLARE(alibaba_puhui_16);
LV_FONT_DECLARE(alibaba_puhui_24);
LV_FONT_DECLARE(alibaba_puhui_48);
LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_14_1);
LV_FONT_DECLARE(qweather_icons_36);

LV_IMAGE_DECLARE(ui_img_wifi);
LV_IMAGE_DECLARE(ui_img_wifi_off);
LV_IMAGE_DECLARE(ui_img_battery_full);
LV_IMAGE_DECLARE(ui_img_battery_medium);
LV_IMAGE_DECLARE(ui_img_battery_low);
LV_IMAGE_DECLARE(ui_img_battery_charging);

static const char *TAG = "WeatherBoardUI";

namespace {

constexpr int kForecastCardX[kWeatherForecastDays] = {138, 180, 222, 264, 306, 348};

struct ForecastCardWidgets {
    lv_obj_t *date = nullptr;
    lv_obj_t *icon = nullptr;
    lv_obj_t *text = nullptr;
    lv_obj_t *range = nullptr;
};

struct WeatherBoardWidgets {
    lv_obj_t *page = nullptr;

    // 顶栏
    lv_obj_t *date_label = nullptr;
    lv_obj_t *summary_label = nullptr;
    lv_obj_t *time_label = nullptr;
    lv_obj_t *wifi_img = nullptr;
    lv_obj_t *battery_img = nullptr;
    lv_obj_t *battery_pct_label = nullptr;

    // 当前天气
    lv_obj_t *city_label = nullptr;
    lv_obj_t *temp_label = nullptr;
    lv_obj_t *unit_label = nullptr;
    lv_obj_t *current_icon_label = nullptr;
    lv_obj_t *current_text_label = nullptr;
    lv_obj_t *today_range_label = nullptr;

    // 6 日预报
    ForecastCardWidgets cards[kWeatherForecastDays];

    // 详情
    lv_obj_t *air_label = nullptr;
    lv_obj_t *humidity_label = nullptr;
    lv_obj_t *wind_label = nullptr;
    lv_obj_t *sunrise_label = nullptr;
    lv_obj_t *sunset_label = nullptr;
    lv_obj_t *sun_countdown_label = nullptr;
    lv_obj_t *alert_label = nullptr;
    lv_obj_t *advice_label = nullptr;
    lv_obj_t *clothing_label = nullptr;
};

WeatherBoardWidgets s_wb;

struct WeatherBoardRefreshCache {
    uint32_t data_version = UINT32_MAX;
    time_t minute_bucket = -1;
    float temperature = -1000.0f;
    float humidity = -1000.0f;
    bool initialized = false;
};

WeatherBoardRefreshCache s_cache;

const char *kWeekdaysZh[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};

void SetLabelText(lv_obj_t *label, const char *text) {
    if (!label || !text) return;
    const char *current = lv_label_get_text(label);
    if (current && strcmp(current, text) == 0) return;
    lv_label_set_text(label, text);
}

lv_obj_t *CreateLabel(lv_obj_t *parent, int x, int y, int width, int height,
                      const lv_font_t *font, lv_text_align_t align,
                      lv_label_long_mode_t long_mode, const char *text) {
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_black(), 0);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_long_mode(label, long_mode);
    lv_label_set_text(label, text ? text : "");
    return label;
}

lv_obj_t *CreateLine(lv_obj_t *parent, int x, int y, int width, int height) {
    lv_obj_t *line = lv_obj_create(parent);
    lv_obj_set_pos(line, x, y);
    lv_obj_set_size(line, width, height);
    lv_obj_set_style_bg_color(line, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_radius(line, 0, 0);
    lv_obj_set_style_pad_all(line, 0, 0);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_SCROLLABLE);
    return line;
}

std::string Utf8FromCodepoint(uint32_t cp) {
    std::string out;
    if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

const char *InferWeatherIconCode(const std::string &text) {
    if (text.find("雷") != std::string::npos) return "302";
    if (text.find("冰雹") != std::string::npos) return "304";
    if (text.find("雨夹雪") != std::string::npos) return "404";
    if (text.find("冻雨") != std::string::npos) return "313";
    if (text.find("暴雪") != std::string::npos) return "403";
    if (text.find("大雪") != std::string::npos) return "402";
    if (text.find("中雪") != std::string::npos) return "401";
    if (text.find("雪") != std::string::npos) return "400";
    if (text.find("暴雨") != std::string::npos) return "308";
    if (text.find("大雨") != std::string::npos) return "307";
    if (text.find("中雨") != std::string::npos) return "306";
    if (text.find("阵雨") != std::string::npos) return "300";
    if (text.find("雨") != std::string::npos) return "305";
    if (text.find("雾") != std::string::npos) return "501";
    if (text.find("霾") != std::string::npos) return "502";
    if (text.find("沙") != std::string::npos || text.find("尘") != std::string::npos) return "507";
    if (text.find("阴") != std::string::npos) return "104";
    if (text.find("多云") != std::string::npos) return "101";
    if (text.find("晴") != std::string::npos) return "100";
    return "999";
}

std::string ResolveWeatherIconCode(const std::string &provided,
                                   const std::string &text) {
    if (!provided.empty()) {
        char *end = nullptr;
        long code = strtol(provided.c_str(), &end, 10);
        if (end != provided.c_str() && code > 0) return provided;
    }
    return InferWeatherIconCode(text);
}

uint32_t WeatherIconCodepoint(const std::string &code) {
    if (code.empty()) return 0xF146;
    const int icon = atoi(code.c_str());
    if (icon >= 100 && icon <= 104) return 0xF101 + (icon - 100);
    if (icon >= 150 && icon <= 153) return 0xF106 + (icon - 150);
    if (icon >= 300 && icon <= 318) return 0xF10A + (icon - 300);
    if (icon >= 350 && icon <= 351) return 0xF11D + (icon - 350);
    if (icon == 399) return 0xF11F;
    if (icon >= 400 && icon <= 410) return 0xF120 + (icon - 400);
    if (icon >= 456 && icon <= 457) return 0xF12B + (icon - 456);
    if (icon == 499) return 0xF12D;
    if (icon >= 500 && icon <= 504) return 0xF12E + (icon - 500);
    if (icon >= 507 && icon <= 515) return 0xF133 + (icon - 507);
    if (icon >= 800 && icon <= 807) return 0xF13C + (icon - 800);
    if (icon == 900) return 0xF144;
    if (icon == 901) return 0xF145;
    if (icon == 9999) return 0xF1CB;
    return 0xF146;
}

std::string WeatherIconGlyph(const std::string &code) {
    return Utf8FromCodepoint(WeatherIconCodepoint(code));
}

std::string FormatForecastDate(const std::string &date) {
    int year = 0, month = 0, day = 0;
    if (sscanf(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3) {
        return "--\n--";
    }
    struct tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_isdst = -1;
    time_t epoch = mktime(&value);
    if (epoch <= 0) return "--\n--";
    localtime_r(&epoch, &value);
    if (value.tm_wday < 0 || value.tm_wday > 6) return "--\n--";
    char buf[40];
    snprintf(buf, sizeof(buf), "%s\n%d", kWeekdaysZh[value.tm_wday], day);
    return buf;
}

std::string FormatTempRange(const WeatherForecastDay *day) {
    const std::string low = day && !day->temp_min.empty() ? day->temp_min : "--";
    const std::string high = day && !day->temp_max.empty() ? day->temp_max : "--";
    return low + "/" + high;
}

std::string FormatTodayRange(const WeatherForecastDay *today,
                             const WeatherBoardData &board) {
    std::string low = today && !today->temp_min.empty() ? today->temp_min : board.temp_min;
    std::string high = today && !today->temp_max.empty() ? today->temp_max : board.temp_max;
    if (low.empty()) low = "--";
    if (high.empty()) high = "--";
    return "今日 " + low + "/" + high + "°C";
}

std::string FirstNonEmpty(const std::string &a, const std::string &b,
                          const std::string &c = std::string()) {
    if (!a.empty()) return a;
    if (!b.empty()) return b;
    return c;
}

std::string FormatAlertLine(const WeatherBoardData &board) {
    if (board.alert_count <= 0) return "预警 --";
    std::string line = "预警 ";
    int shown = 0;
    for (int i = 0; i < 3; ++i) {
        if (board.alerts[i].empty()) continue;
        if (shown > 0) line += " / ";
        line += board.alerts[i];
        ++shown;
    }
    if (shown == 0) return "预警 --";
    return line;
}

std::string StripPollutionSuffix(std::string category) {
    const std::string suffix = "污染";
    if (category.size() > suffix.size() &&
        category.compare(category.size() - suffix.size(), suffix.size(), suffix) == 0) {
        category.resize(category.size() - suffix.size());
    }
    return category;
}

std::string FormatAirLine(const WeatherBoardData &board) {
    if (board.aqi.empty()) return "AQI --";
    std::string line = "AQI " + board.aqi;
    if (!board.aqi_category.empty()) {
        line += " " + StripPollutionSuffix(board.aqi_category);
    }
    return line;
}

std::string BuildAdvice(const WeatherForecastDay &today) {
    const std::string &text = today.text;
    if (text.find("雷") != std::string::npos ||
        text.find("雹") != std::string::npos) {
        return "今日有雷雨，出门请带伞。";
    }
    if (text.find("大雨") != std::string::npos ||
        text.find("暴雨") != std::string::npos) {
        return "降雨偏强，出门带伞并注意路面湿滑。";
    }
    if (text.find("冻雨") != std::string::npos) {
        return "今日有冻雨，小心路面结冰。";
    }
    if (text.find("雪") != std::string::npos) {
        return "今日有降雪，注意保暖防滑。";
    }
    if (text.find("雨") != std::string::npos) {
        return "今日有雨，出门建议带伞。";
    }
    if (text.find("雾") != std::string::npos) {
        return "今日有雾，出行注意能见度。";
    }
    if (text.find("霾") != std::string::npos ||
        text.find("沙") != std::string::npos ||
        text.find("尘") != std::string::npos) {
        return "空气有霾或沙尘，减少户外停留。";
    }
    const int wind_scale = weather_advice::MaxWindScale(today.wind_scale);
    if (wind_scale >= 6) return "风力较大，注意高空坠物。";

    const int temp_max = atoi(today.temp_max.c_str());
    const int temp_min = atoi(today.temp_min.c_str());
    const int humidity = atoi(today.humidity.c_str());
    if (temp_max >= 30 && humidity >= 70) return "天气闷热，注意防暑补水。";
    if (temp_max >= 30) return "天气较热，注意防晒补水。";
    if (temp_min <= 0) return "气温接近或低于冰点，注意防寒防滑。";
    if (temp_min <= 8) return "气温偏低，出门请注意保暖。";
    if (humidity > 0 && humidity <= 30) return "空气干燥，注意补水润唇。";
    if (humidity >= 85) return "空气潮湿，衣物注意防潮。";
    if (temp_max - temp_min >= 10) return "早晚温差大，建议备件外套。";
    return "天气平稳，适合轻装出行。";
}

bool ParseClockMinutes(const std::string &text, int *minutes) {
    int hour = 0, minute = 0;
    if (sscanf(text.c_str(), "%d:%d", &hour, &minute) != 2) return false;
    if (hour < 0 || hour >= 24 || minute < 0 || minute >= 60) return false;
    *minutes = hour * 60 + minute;
    return true;
}

std::string FormatSunCountdown(const struct tm &local,
                               const std::string &sunrise,
                               const std::string &sunset,
                               const std::string &tomorrow_sunrise) {
    int sunrise_min = 0, sunset_min = 0, tomorrow_min = 0;
    if (!ParseClockMinutes(sunrise, &sunrise_min) ||
        !ParseClockMinutes(sunset, &sunset_min)) {
        return "距日落 --:--";
    }
    const int now_min = local.tm_hour * 60 + local.tm_min;
    int target = sunset_min;
    const char *name = "日落";
    if (now_min < sunrise_min) {
        target = sunrise_min;
        name = "日出";
    } else if (now_min >= sunset_min) {
        name = "日出";
        if (ParseClockMinutes(tomorrow_sunrise, &tomorrow_min)) {
            target = 24 * 60 + tomorrow_min;
        } else {
            target = 24 * 60 + sunrise_min;
        }
    }
    int remaining = target - now_min;
    if (remaining < 0) return "距日落 --:--";
    char buf[40];
    snprintf(buf, sizeof(buf), "距%s %02d:%02d", name, remaining / 60, remaining % 60);
    return buf;
}

void BuildHeader(lv_obj_t *page) {
    s_wb.battery_img = lv_image_create(page);
    lv_obj_set_size(s_wb.battery_img, 24, 24);
    lv_image_set_src(s_wb.battery_img, &ui_img_battery_full);
    lv_obj_set_pos(s_wb.battery_img, 20, 14);

    s_wb.wifi_img = lv_image_create(page);
    lv_obj_set_size(s_wb.wifi_img, 24, 24);
    lv_image_set_src(s_wb.wifi_img, &ui_img_wifi_off);
    lv_obj_set_pos(s_wb.wifi_img, 50, 14);

    s_wb.battery_pct_label = CreateLabel(page, 80, 17, 46, 24, &font_puhui_14_1,
                                         LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "---%");

    s_wb.date_label = CreateLabel(page, 198, 4, 182, 24, &font_puhui_16_1,
                                  LV_TEXT_ALIGN_RIGHT, LV_LABEL_LONG_CLIP,
                                  "----/--/-- / 星期-");
    s_wb.summary_label = CreateLabel(page, 210, 29, 98, 20, &font_puhui_16_1,
                                     LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "--°C --%");
    s_wb.time_label = CreateLabel(page, 318, 29, 62, 20, &font_puhui_16_1,
                                  LV_TEXT_ALIGN_RIGHT, LV_LABEL_LONG_CLIP, "--:--");

    CreateLine(page, 0, 52, 400, 2);
}

void BuildCurrentPanel(lv_obj_t *page) {
    s_wb.city_label = CreateLabel(page, 20, 66, 135, 28, &font_puhui_16_1,
                                  LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "等待数据");
    s_wb.temp_label = CreateLabel(page, 20, 86, 88, 54, &alibaba_puhui_48,
                                  LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "--");
    s_wb.unit_label = CreateLabel(page, 86, 96, 38, 32, &alibaba_puhui_24,
                                  LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "°C");
    s_wb.current_icon_label = CreateLabel(page, 20, 138, 42, 40, &qweather_icons_36,
                                          LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_CLIP,
                                          "");
    lv_label_set_text(s_wb.current_icon_label, WeatherIconGlyph("999").c_str());
    s_wb.current_text_label = CreateLabel(page, 62, 150, 92, 24, &font_puhui_16_1,
                                          LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "--");
    s_wb.today_range_label = CreateLabel(page, 20, 179, 134, 22, &font_puhui_16_1,
                                         LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                         "今日 --/--°C");
}

void BuildForecastCards(lv_obj_t *page) {
    for (int i = 0; i < kWeatherForecastDays; ++i) {
        const int x = kForecastCardX[i];

        s_wb.cards[i].date = CreateLabel(page, x, 66, 34, 34, &font_puhui_14_1,
                                         LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_WRAP,
                                         "--\n--");
        lv_obj_set_style_text_line_space(s_wb.cards[i].date, -2, 0);

        s_wb.cards[i].icon = CreateLabel(page, x, 100, 34, 38, &qweather_icons_36,
                                        LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_CLIP, "");
        lv_label_set_text(s_wb.cards[i].icon, WeatherIconGlyph("999").c_str());

        s_wb.cards[i].text = CreateLabel(page, x, 138, 34, 34, &font_puhui_14_1,
                                        LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_WRAP, "--");
        lv_obj_set_style_text_line_space(s_wb.cards[i].text, -2, 0);

        s_wb.cards[i].range = CreateLabel(page, x - 2, 172, 38, 18, &font_puhui_14_1,
                                         LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_CLIP,
                                         "--/--");
    }
}

void BuildDetailPanel(lv_obj_t *page) {
    CreateLine(page, 20, 196, 360, 2);

    s_wb.air_label = CreateLabel(page, 20, 202, 110, 22, &font_puhui_16_1,
                                 LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "AQI --");
    s_wb.humidity_label = CreateLabel(page, 148, 202, 86, 22, &font_puhui_16_1,
                                      LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                      "湿度 --%");
    s_wb.wind_label = CreateLabel(page, 277, 202, 123, 22, &font_puhui_16_1,
                                  LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP, "-- --级");
    s_wb.sunrise_label = CreateLabel(page, 20, 224, 110, 22, &font_puhui_16_1,
                                     LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                     "日出 --:--");
    s_wb.sunset_label = CreateLabel(page, 148, 224, 98, 22, &font_puhui_16_1,
                                    LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                    "日落 --:--");
    s_wb.sun_countdown_label = CreateLabel(page, 277, 224, 123, 22, &font_puhui_16_1,
                                           LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                           "距日落 --:--");
    s_wb.alert_label = CreateLabel(page, 20, 246, 360, 18, &font_puhui_14_1,
                                   LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                   "预警 --");
    s_wb.advice_label = CreateLabel(page, 20, 264, 360, 18, &font_puhui_14_1,
                                    LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                    "等待更多天气数据");
    s_wb.clothing_label = CreateLabel(page, 20, 282, 360, 18, &font_puhui_14_1,
                                      LV_TEXT_ALIGN_LEFT, LV_LABEL_LONG_CLIP,
                                      "穿衣 等待天气数据");
}

}  // namespace

void CustomLcdDisplay::SetupWeatherBoardUI() {
    DisplayLockGuard lock(this);
    if (weather_board_page_) return;

    lv_obj_t *root = lv_screen_active();
    weather_board_page_ = lv_obj_create(root);
    lv_obj_set_size(weather_board_page_, 400, 300);
    lv_obj_set_pos(weather_board_page_, 0, 0);
    lv_obj_set_style_bg_color(weather_board_page_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(weather_board_page_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(weather_board_page_, 0, 0);
    lv_obj_set_style_pad_all(weather_board_page_, 0, 0);
    lv_obj_set_style_radius(weather_board_page_, 0, 0);
    lv_obj_remove_flag(weather_board_page_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(weather_board_page_, LV_OBJ_FLAG_HIDDEN);

    s_wb = WeatherBoardWidgets{};
    s_wb.page = weather_board_page_;
    s_cache = WeatherBoardRefreshCache{};

    BuildHeader(weather_board_page_);
    BuildCurrentPanel(weather_board_page_);
    BuildForecastCards(weather_board_page_);
    BuildDetailPanel(weather_board_page_);

    ESP_LOGI(TAG, "天气看板 UI 创建完成");
}

void CustomLcdDisplay::RefreshWeatherBoardInternal() {
    if (!weather_board_page_ || !s_wb.page) return;

    time_t now = time(nullptr);
    struct tm local = {};
    localtime_r(&now, &local);
    const time_t minute_bucket = now / 60;
    SensorData sensor = SensorManager::getInstance().getTempHumidity();
    const uint32_t data_version = WeatherManager::getInstance().getDataVersion();

    const bool first = !s_cache.initialized;
    const bool minute_changed = first || minute_bucket != s_cache.minute_bucket;
    const bool sensor_changed = first || (sensor.valid &&
        (std::fabs(sensor.temperature - s_cache.temperature) > 0.05f ||
         std::fabs(sensor.humidity - s_cache.humidity) > 0.5f));
    const bool weather_changed = first || data_version != s_cache.data_version;
    if (!first && !minute_changed && !sensor_changed && !weather_changed) return;

    if (minute_changed) {
        char time_buf[16];
        snprintf(time_buf, sizeof(time_buf), "%02d:%02d", local.tm_hour, local.tm_min);
        SetLabelText(s_wb.time_label, time_buf);

        char date_buf[64];
        snprintf(date_buf, sizeof(date_buf), "%04d/%02d/%02d / %s",
                 local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 kWeekdaysZh[(local.tm_wday + 7) % 7]);
        SetLabelText(s_wb.date_label, date_buf);
    }

    if (sensor.valid && (first || sensor_changed)) {
        char sensor_buf[32];
        snprintf(sensor_buf, sizeof(sensor_buf), "%.0f°C %.0f%%",
                 sensor.temperature, sensor.humidity);
        SetLabelText(s_wb.summary_label, sensor_buf);
        s_cache.temperature = sensor.temperature;
        s_cache.humidity = sensor.humidity;
    }

    if (minute_changed || weather_changed) {
        static WeatherData weather;
        static WeatherBoardData board;
        weather = WeatherManager::getInstance().getLatestData();
        board = WeatherManager::getInstance().getBoardData();
        const WeatherForecastDay *today =
            (board.forecast_count > 0 && board.forecast[0].valid) ? &board.forecast[0] : nullptr;

        std::string city = weather.valid ? weather.city : std::string("等待数据");
        if (city.empty()) city = "--";
        SetLabelText(s_wb.city_label, city.c_str());

        std::string temp = weather.valid ? weather.temp : std::string("--");
        if (temp.empty()) temp = "--";
        SetLabelText(s_wb.temp_label, temp.c_str());

        std::string current_text = weather.valid ? weather.text : std::string("等待同步");
        if (current_text.empty()) current_text = "--";
        SetLabelText(s_wb.current_text_label, current_text.c_str());

        const std::string provided_icon = !board.icon.empty() ? board.icon : weather.icon;
        std::string current_icon_code = ResolveWeatherIconCode(provided_icon, weather.text);
        SetLabelText(s_wb.current_icon_label, WeatherIconGlyph(current_icon_code).c_str());

        std::string today_range = FormatTodayRange(today, board);
        SetLabelText(s_wb.today_range_label, today_range.c_str());

        for (int i = 0; i < kWeatherForecastDays; ++i) {
            const WeatherForecastDay *day =
                (i < board.forecast_count && board.forecast[i].valid) ? &board.forecast[i] : nullptr;
            if (day) {
                const std::string date_line = FormatForecastDate(day->date);
                SetLabelText(s_wb.cards[i].date, date_line.c_str());
                const std::string icon_code = ResolveWeatherIconCode(day->icon, day->text);
                SetLabelText(s_wb.cards[i].icon, WeatherIconGlyph(icon_code).c_str());
                SetLabelText(s_wb.cards[i].text,
                             day->text.empty() ? "--" : day->text.c_str());
                const std::string range = FormatTempRange(day);
                SetLabelText(s_wb.cards[i].range, range.c_str());
            } else {
                SetLabelText(s_wb.cards[i].date, "--\n--");
                SetLabelText(s_wb.cards[i].icon, WeatherIconGlyph("999").c_str());
                SetLabelText(s_wb.cards[i].text, "--");
                SetLabelText(s_wb.cards[i].range, "--/--");
            }
        }

        SetLabelText(s_wb.air_label, FormatAirLine(board).c_str());

        const std::string humidity = FirstNonEmpty(
            today ? today->humidity : std::string(),
            board.humidity,
            weather.humidity);
        const std::string humidity_line = humidity.empty() ? "湿度 --%" : "湿度 " + humidity + "%";
        SetLabelText(s_wb.humidity_label, humidity_line.c_str());

        const std::string wind_dir = FirstNonEmpty(
            today ? today->wind_dir : std::string(), board.wind_dir);
        const std::string wind_scale = FirstNonEmpty(
            today ? today->wind_scale : std::string(), board.wind_scale);
        const std::string wind_line = (wind_dir.empty() ? "--" : wind_dir) + " " +
                                      (wind_scale.empty() ? "--" : wind_scale) + "级";
        SetLabelText(s_wb.wind_label, wind_line.c_str());

        const std::string sunrise = FirstNonEmpty(
            today ? today->sunrise : std::string(), board.sunrise);
        const std::string sunset = FirstNonEmpty(
            today ? today->sunset : std::string(), board.sunset);
        const std::string tomorrow_sunrise =
            (board.forecast_count > 1 && board.forecast[1].valid)
                ? board.forecast[1].sunrise
                : std::string();
        const std::string sunrise_line =
            sunrise.empty() ? "日出 --:--" : "日出 " + sunrise;
        const std::string sunset_line =
            sunset.empty() ? "日落 --:--" : "日落 " + sunset;
        SetLabelText(s_wb.sunrise_label, sunrise_line.c_str());
        SetLabelText(s_wb.sunset_label, sunset_line.c_str());
        SetLabelText(s_wb.sun_countdown_label,
                     FormatSunCountdown(local, sunrise, sunset, tomorrow_sunrise).c_str());

        SetLabelText(s_wb.alert_label, FormatAlertLine(board).c_str());
        std::string advice = "等待更多天气数据";
        if (!board.advice.empty()) {
            advice = board.advice;
        } else if (today) {
            advice = BuildAdvice(*today);
        }
        SetLabelText(s_wb.advice_label, advice.c_str());

        const std::string clothing_low_text = FirstNonEmpty(
            today ? today->temp_min : std::string(), board.temp_min);
        const std::string clothing_high_text = FirstNonEmpty(
            today ? today->temp_max : std::string(), board.temp_max);
        int clothing_low = 0;
        int clothing_high = 0;
        weather_advice::ClothingInput clothing_input;
        clothing_input.has_temperature_range =
            weather_advice::ParseTemperature(clothing_low_text, &clothing_low) &&
            weather_advice::ParseTemperature(clothing_high_text, &clothing_high);
        clothing_input.temp_min = clothing_low;
        clothing_input.temp_max = clothing_high;
        clothing_input.wind_scale = weather_advice::MaxWindScale(wind_scale);
        clothing_input.weather_text =
            FirstNonEmpty(today ? today->text : std::string(), weather.text);
        const std::string clothing = weather_advice::ClothingAdvice(clothing_input);
        const std::string clothing_line =
            clothing.empty() ? "穿衣 等待天气数据" : "穿衣 " + clothing;
        SetLabelText(s_wb.clothing_label, clothing_line.c_str());
    }

    s_cache.data_version = data_version;
    s_cache.minute_bucket = minute_bucket;
    s_cache.initialized = true;
}

void CustomLcdDisplay::UpdateWeatherBoardStatusIcons(const void *wifi_src,
                                                      const void *battery_src,
                                                      const char *battery_pct) {
    if (wifi_src && s_wb.wifi_img) lv_image_set_src(s_wb.wifi_img, wifi_src);
    if (battery_src && s_wb.battery_img) lv_image_set_src(s_wb.battery_img, battery_src);
    if (battery_pct && s_wb.battery_pct_label) {
        SetLabelText(s_wb.battery_pct_label, battery_pct);
    }
}
