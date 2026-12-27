#pragma once
#include <stdint.h>
#include <string>
#include "esp_http_client.h"

constexpr int kWeatherForecastDays = 6;

// 实时天气
struct WeatherData {
    std::string city;     // 城市名
    std::string temp;     // 温度（字符串）
    std::string text;     // 天气描述（如"晴"、"多云"）
    std::string icon;     // 和风天气图标代码（可选）
    std::string humidity; // 相对湿度（可选）
    std::string update_time;
    bool valid = false;
};

// 天气看板单日预报
struct WeatherForecastDay {
    std::string date;        // YYYY-MM-DD
    std::string text;        // 天气文字
    std::string icon;        // 和风天气图标代码
    std::string temp_min;
    std::string temp_max;
    std::string humidity;
    std::string wind_dir;
    std::string wind_scale;
    std::string sunrise;     // HH:MM
    std::string sunset;      // HH:MM
    bool valid = false;
};

// 独立天气看板使用的扩展数据；由和风天气自动拉取，也可由 AI 通过 MCP 写入
struct WeatherBoardData {
    std::string icon;
    std::string humidity;
    std::string temp_min;
    std::string temp_max;
    std::string aqi;
    std::string aqi_category;
    std::string wind_dir;
    std::string wind_scale;
    std::string sunrise;
    std::string sunset;
    std::string advice;
    std::string alerts[3];
    int alert_count = 0;
    WeatherForecastDay forecast[kWeatherForecastDays];
    int forecast_count = 0;
    bool valid = false;
};

// 天气管理器：通过和风天气 API 获取天气数据
// 流程：IP 定位城市 → 实时天气 / 7 日预报 / 空气质量 / 预警
// 同时保存 AI 通过 MCP 下发的天气看板扩展数据。
class WeatherManager {
public:
    static WeatherManager& getInstance();

    // 更新天气数据（包含定位+天气请求，耗时较长，应在后台任务中调用）
    // 返回 true 表示更新成功，false 表示失败（网络错误等）
    bool update();

    // 启动后台定时刷新任务（默认 30 分钟，WiFi 未连接时每 60 秒检查）
    void startAutoRefresh(uint32_t interval_ms = 30UL * 60UL * 1000UL);
    // 立即唤醒天气任务刷新（不阻塞调用方）
    void requestRefresh();

    // 获取最新天气数据（直接读取缓存）
    // 即使网络断开，也能返回上次成功获取的数据
    WeatherData getLatestData() { return latest_data_; }
    WeatherBoardData getBoardData() { return board_data_; }
    uint32_t getDataVersion() const { return data_version_; }

    // 设置 API 密钥和主机（从配置中读取）
    void setApiConfig(const char* key, const char* host);

    // 通过外部工具（如 MCP）直接写入实时天气
    bool updateFromExternal(const std::string& city,
                            const std::string& weather_text,
                            const std::string& temperature,
                            const std::string& update_time = "",
                            const std::string& icon = "",
                            const std::string& humidity = "");

    // 通过 MCP 写入天气看板详情与多日预报（JSON 字符串）
    bool updateBoardFromJson(const std::string& json_text);

    // 固定自动刷新使用的城市（持久化到 NVS）；清除后恢复 IP 自动定位
    void setFixedCity(const std::string& city, bool refresh = true);
    void clearFixedCity();
    std::string getFixedCity() const { return fixed_city_; }

private:
    WeatherManager();
    WeatherData latest_data_;
    WeatherBoardData board_data_;
    uint32_t data_version_ = 0;

    // API 配置
    std::string api_key_;
    std::string api_host_;
    std::string fixed_city_;
    uint32_t refresh_interval_ms_ = 30UL * 60UL * 1000UL;

    static esp_err_t http_event_handler(esp_http_client_event_t *evt);
    static void AutoRefreshTask(void *arg);
    const char* httpGetJson(const char* stage, const char* url, int timeout_ms);
    bool parseWeatherJson(const char* json_data);
};
