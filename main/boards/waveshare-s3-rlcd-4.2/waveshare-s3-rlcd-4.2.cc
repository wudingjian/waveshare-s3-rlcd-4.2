#include <esp_lcd_panel_vendor.h>
#include <driver/i2c_master.h>
#include <driver/spi_common.h>
#include <esp_log.h>
#include <esp_system.h>
#include <string>
#include <ctime>
#include <cctype>
#include <soc/rtc.h>
#include "custom_lcd_display.h"
#include "wifi_board.h"
#include "application.h"
#include "button.h"
#include "config.h"
#include "codecs/box_audio_codec.h"
#include "wifi_station.h"
#include "mcp_server.h"
#include "settings.h"
#include <cJSON.h>
#include "lvgl.h"
#include "managers/sensor_manager.h"
#include "managers/sdcard_manager.h"
#include "managers/pomodoro_manager.h"

// 声明小智字体（用于系统信息显示时临时切换字体大小）
LV_FONT_DECLARE(font_puhui_14_1);
LV_FONT_DECLARE(font_puhui_16_1);
#include "managers/weather_manager.h"
#include "managers/memo_utils.h"
#include "managers/memo_storage.h"
#include "managers/memos_todo_store.h"
#include "managers/memos_manager.h"
#include "managers/provisioning_config.h"

#define TAG "waveshare_rlcd_4_2"

static const char* ResetReasonName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON:   return "power-on";
        case ESP_RST_BROWNOUT:  return "brownout";
        case ESP_RST_PANIC:     return "panic";
        case ESP_RST_INT_WDT:   return "interrupt-watchdog";
        case ESP_RST_TASK_WDT:  return "task-watchdog";
        case ESP_RST_WDT:       return "watchdog";
        case ESP_RST_DEEPSLEEP: return "deep-sleep";
        case ESP_RST_SW:        return "software";
        case ESP_RST_SDIO:      return "sdio";
        default:                return "unknown";
    }
}

class CustomBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_;
    Button boot_button_;
    Button user_button_;  // GPIO18 用户按键
    CustomLcdDisplay *display_;
    adc_oneshot_unit_handle_t adc1_handle;
    adc_cali_handle_t cali_handle;

    void InitializeI2c() {
        // I2C 总线初始化
        // 这条 I2C 总线被多个设备共享：
        // - ES8311 音频解码器
        // - ES7210 音频编码器
        // - SHTC3 温湿度传感器
        // - PCF85063 RTC 时钟
        i2c_master_bus_config_t i2c_bus_cfg = {};
        i2c_bus_cfg.i2c_port = ESP32_I2C_HOST;
        i2c_bus_cfg.sda_io_num = AUDIO_CODEC_I2C_SDA_PIN;
        i2c_bus_cfg.scl_io_num = AUDIO_CODEC_I2C_SCL_PIN;
        i2c_bus_cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        i2c_bus_cfg.glitch_ignore_cnt = 7;
        i2c_bus_cfg.intr_priority = 0;
        i2c_bus_cfg.trans_queue_depth = 0;
        i2c_bus_cfg.flags.enable_internal_pullup = 1;
        ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_cfg, &i2c_bus_));
    }

    void InitializeSensors() {
        // 初始化传感器（使用同一条 I2C 总线）
        SensorManager::getInstance().init(i2c_bus_);
        ESP_LOGI(TAG, "传感器初始化完成");
    }

    void InitializeSdcard() {
        // 初始化 SD 卡（SDMMC 模式，板载 SD 卡槽默认引脚）
        bool ok = SdcardManager::getInstance().init();
        if (ok) {
            ESP_LOGI(TAG, "SD 卡初始化成功");
        } else {
            ESP_LOGW(TAG, "SD 卡初始化失败（可能未插卡），白噪音功能不可用");
        }
    }

    void InitializeButtons() { 
        // BOOT 按钮（GPIO0）- 主要交互按键
        boot_button_.OnClick([this]() {
            if (display_) display_->NotifyUserActivity();  // 记录用户活动
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });

        // USER 按钮（GPIO18）- 辅助功能按键
        user_button_.OnClick([this]() {
            if (display_) display_->NotifyUserActivity();  // 记录用户活动
            if (display_) {
                display_->CycleDisplayMode();
            }
            ESP_LOGI(TAG, "USER 按钮单击：切换主界面/番茄钟页");
        });

        user_button_.OnDoubleClick([this]() {
            if (display_) display_->NotifyUserActivity();  // 记录用户活动
            // 双击：刷新所有数据（天气、传感器、时间）
            if (display_ && display_->IsMemosMode()) {
                MemosManager::getInstance().requestRefreshNow();
                ESP_LOGI(TAG, "USER 按钮双击：强制刷新 Memos");
            }
            RefreshAllData();
        });

        user_button_.OnLongPress([this]() {
            if (display_) display_->NotifyUserActivity();  // 记录用户活动
            // 长按：显示系统信息
            ShowSystemInfo();
        });
    }

    // USER 按钮功能实现
    void ShowSystemInfo() {
        // 显示详细系统信息到 AI 对话区（启用多行滚动）
        char info[512];
        
        // 内存信息
        size_t free_heap = esp_get_free_heap_size();
        size_t total_heap = heap_caps_get_total_size(MALLOC_CAP_8BIT);
        size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        size_t total_psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        
        // CPU 信息
        rtc_cpu_freq_config_t cpu_freq_conf;
        rtc_clk_cpu_freq_get_config(&cpu_freq_conf);
        uint32_t cpu_freq_mhz = cpu_freq_conf.freq_mhz;
        
        // 电池信息
        int battery_level = 0;
        bool charging = false, discharging = false;
        GetBatteryLevel(battery_level, charging, discharging);
        
        // WiFi 信息
        auto& app = Application::GetInstance();
        const char* wifi_status = "未连接";
        if (app.GetDeviceState() != kDeviceStateStarting && 
            app.GetDeviceState() != kDeviceStateWifiConfiguring) {
            wifi_status = "已连接";
        }
        
        // 运行时间
        uint64_t uptime_sec = esp_timer_get_time() / 1000000;
        uint32_t uptime_hours = uptime_sec / 3600;
        uint32_t uptime_mins = (uptime_sec % 3600) / 60;
        
        // 计算百分比
        int heap_percent = (int)(((total_heap - free_heap) * 100.0f) / total_heap);
        int psram_percent = total_psram > 0 ? 
                           (int)(((total_psram - free_psram) * 100.0f) / total_psram) : 0;
        
        // 系统信息用一行动态显示；超过屏宽时由主界面的 AI 单行自动横向滚动
        snprintf(info, sizeof(info),
                 "系统信息  CPU:%luMHz  运行:%luh%lumin  SRAM:%d%%  PSRAM:%d%%  电池:%d%% %s  WiFi:%s",
                 cpu_freq_mhz, uptime_hours, uptime_mins, heap_percent, psram_percent,
                 battery_level, charging ? "充电中" : "放电中", wifi_status);

        if (display_) {
            display_->SetChatMessage("system", info);
        }

        ESP_LOGI(TAG, "系统信息: CPU=%luMHz, 运行=%luh%lumin, SRAM=%d%%, PSRAM=%d%%, 电量=%d%%", 
                 cpu_freq_mhz, uptime_hours, uptime_mins, heap_percent, psram_percent, battery_level);
    }

    void RefreshAllData() {
        ESP_LOGI(TAG, "手动刷新时间与屏幕...");

        // 天气由后台任务按周期自动刷新，这里不阻塞等待网络请求
        // 重新同步 NTP 时间
        SensorManager::getInstance().syncNtpTime();

        // 强制刷新屏幕显示
        if (display_) {
            display_->SetChatMessage("system", "正在刷新数据... 时间已同步，天气后台定时更新");
        }

        ESP_LOGI(TAG, "时间与屏幕刷新完成");
    }

    void InitializeTools() {
        auto& mcp_server = McpServer::GetInstance();
        
        // ===== 系统信息工具 =====
        mcp_server.AddTool("self.system.info",
            "Get device system information (CPU, memory, battery, WiFi status).\n"
            "Use when user asks: '系统信息', 'CPU频率', '内存使用情况', '电量多少', 'system status', 'how much RAM'",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                // 收集系统信息
                size_t free_heap = esp_get_free_heap_size();
                size_t total_heap = heap_caps_get_total_size(MALLOC_CAP_8BIT);
                size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
                size_t total_psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
                
                rtc_cpu_freq_config_t cpu_freq_conf;
                rtc_clk_cpu_freq_get_config(&cpu_freq_conf);
                uint32_t cpu_freq_mhz = cpu_freq_conf.freq_mhz;
                
                int battery_level = 0;
                bool charging = false, discharging = false;
                GetBatteryLevel(battery_level, charging, discharging);
                
                auto& app = Application::GetInstance();
                const char* wifi_status = "未连接";
                if (app.GetDeviceState() != kDeviceStateStarting && 
                    app.GetDeviceState() != kDeviceStateWifiConfiguring) {
                    wifi_status = "已连接";
                }
                
                uint64_t uptime_sec = esp_timer_get_time() / 1000000;
                uint32_t uptime_hours = uptime_sec / 3600;
                uint32_t uptime_mins = (uptime_sec % 3600) / 60;
                
                int heap_percent = (int)(((total_heap - free_heap) * 100.0f) / total_heap);
                int psram_percent = total_psram > 0 ? 
                                   (int)(((total_psram - free_psram) * 100.0f) / total_psram) : 0;
                
                // 格式化为自然语言（AI 容易读出来）
                char info[512];
                snprintf(info, sizeof(info),
                         "系统运行正常。CPU频率%luMHz，已运行%lu小时%lu分钟。"
                         "内存方面，SRAM使用了%dKB，占总量%dKB的%d%%；"
                         "PSRAM使用了%dMB，占总量%dMB的%d%%。"
                         "电池电量%d%%，当前%s。WiFi%s。",
                         cpu_freq_mhz, uptime_hours, uptime_mins,
                         (total_heap - free_heap) / 1024, total_heap / 1024, heap_percent,
                         (total_psram - free_psram) / 1024 / 1024, total_psram / 1024 / 1024, psram_percent,
                         battery_level, charging ? "正在充电" : "使用电池供电",
                         wifi_status);
                
                ESP_LOGI(TAG, "AI查询系统信息");
                return std::string(info);
            });

        // ===== 天气写入工具（由 AI 侧 MCP 查询后回写到设备）=====
        mcp_server.AddTool("self.weather.update",
            "Write current weather and/or pin the city used by automatic updates.\n"
            "Use after AI gets weather from an external source, or when the user wants to fix the weather city.\n"
            "Args:\n"
            "  `city`: City name (e.g. '苏州'). Also pins this city for future automatic updates.\n"
            "  `text`: Optional weather text (e.g. '晴', '多云', '小雨'). Provide together with temp to update current weather.\n"
            "  `temp`: Optional temperature string without unit (e.g. '5', '-2', '26').\n"
            "  If text and temp are both omitted, only the city is pinned and current weather data is unchanged.\n"
            "  `icon`: Optional QWeather icon code (e.g. 100 sunny, 101 cloudy, 104 overcast, 305 light rain)\n"
            "  `humidity`: Optional relative humidity percent (e.g. '58')\n"
            "  `update_time`: Optional time text (e.g. '2026-06-13 19:40')\n"
            "  `board_json`: Optional JSON string for the weather board. Schema:\n"
            "    {\"icon\":\"100\",\"humidity\":\"58\",\"aqi\":\"42\",\"aqi_category\":\"优\",\n"
            "     \"temp_min\":\"22\",\"temp_max\":\"29\",\"wind_dir\":\"东北风\",\"wind_scale\":\"3\",\n"
            "     \"sunrise\":\"05:01\",\"sunset\":\"19:06\",\"alerts\":[\"大风蓝\"],\n"
            "     \"advice\":\"天气平稳，适合轻装出行。\",\n"
            "     \"forecast\":[{\"date\":\"YYYY-MM-DD\",\"text\":\"晴\",\"icon\":\"100\",\"temp_min\":\"22\",\"temp_max\":\"29\",\"humidity\":\"58\",\"wind_dir\":\"东北风\",\"wind_scale\":\"3\",\"sunrise\":\"05:01\",\"sunset\":\"19:06\"}]}\n"
            "    forecast has up to 6 days, starting today; date may be omitted; icon may be omitted to infer from text.\n"
            "    Send 6 days for the pictured weather board; use weather source data, do not invent numbers.",
            PropertyList({
                Property("city", kPropertyTypeString),
                Property("text", kPropertyTypeString, std::string("")),
                Property("temp", kPropertyTypeString, std::string("")),
                Property("icon", kPropertyTypeString, std::string("")),
                Property("humidity", kPropertyTypeString, std::string("")),
                Property("update_time", kPropertyTypeString, std::string("")),
                Property("board_json", kPropertyTypeString, std::string(""))
            }),
            [](const PropertyList& properties) -> ReturnValue {
                auto city = properties["city"].value<std::string>();
                auto text = properties["text"].value<std::string>();
                auto temp = properties["temp"].value<std::string>();
                auto icon = properties["icon"].value<std::string>();
                auto humidity = properties["humidity"].value<std::string>();
                auto update_time = properties["update_time"].value<std::string>();
                auto board_json = properties["board_json"].value<std::string>();

                auto& weather = WeatherManager::getInstance();

                // 仅传 city：只固定城市，不改当前天气数值。
                if (text.empty() && temp.empty()) {
                    std::string normalized = city;
                    size_t begin = 0;
                    size_t end = normalized.size();
                    while (begin < end && std::isspace(static_cast<unsigned char>(normalized[begin]))) ++begin;
                    while (end > begin && std::isspace(static_cast<unsigned char>(normalized[end - 1]))) --end;
                    normalized = normalized.substr(begin, end - begin);
                    std::string lower = normalized;
                    for (char& ch : lower) {
                        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    }
                    if (normalized.empty() || lower == "auto" || lower == "ip" ||
                        lower == "automatic" || lower == "自动" ||
                        lower == "自动定位" || lower == "恢复自动定位") {
                        weather.clearFixedCity();
                        return std::string("已清除固定城市，下次自动更新恢复 IP 定位");
                    }
                    weather.setFixedCity(normalized);
                    if (weather.getFixedCity().empty()) {
                        return std::string("城市名为空，未修改固定城市");
                    }
                    return std::string("已固定天气城市：") + weather.getFixedCity()
                           + "；正在立即更新天气";
                }

                if (city.empty() || text.empty() || temp.empty()) {
                    return std::string("更新当前天气需要同时提供 city/text/temp；仅固定城市请只传 city");
                }

                bool ok = weather.updateFromExternal(city, text, temp, update_time, icon, humidity);
                if (!ok) {
                    return std::string("天气写入失败：请检查 city/text/temp 是否为空");
                }
                bool board_ok = board_json.empty() || weather.updateBoardFromJson(board_json);

                ESP_LOGI(TAG, "AI写入天气成功: %s %s %s°C", city.c_str(), text.c_str(), temp.c_str());
                const std::string fixed_city = weather.getFixedCity();
                if (!board_ok) {
                    return std::string("当前天气已更新并固定城市，但天气看板 JSON 解析失败；请检查 board_json");
                }
                return std::string("天气已更新并固定城市：")
                       + (fixed_city.empty() ? city : fixed_city) + " " + text + " " + temp + "°C"
                       + (board_json.empty() ? "" : "，天气看板已同步")
                       + "；后续自动更新将按该城市定位";
            });

        // ===== 天气城市固定/恢复自动定位工具 =====
        mcp_server.AddTool("self.weather.set_city",
            "Pin or clear the city used by automatic weather updates.\n"
            "Use when user says: '把天气城市固定为南通', '把天气城市改为苏州',\n"
            "'恢复自动定位城市', '城市设为南通'.\n"
            "Passing a city to self.weather.update also pins it automatically.\n"
            "Args:\n"
            "  `city`: City name (e.g. '南通'); use 'auto' or an empty string to restore IP-based geolocation.",
            PropertyList({
                Property("city", kPropertyTypeString)
            }),
            [](const PropertyList& properties) -> ReturnValue {
                auto& weather = WeatherManager::getInstance();
                std::string raw = properties["city"].value<std::string>();
                size_t begin = 0;
                size_t end = raw.size();
                while (begin < end && std::isspace(static_cast<unsigned char>(raw[begin]))) ++begin;
                while (end > begin && std::isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
                std::string city = raw.substr(begin, end - begin);
                std::string lower = city;
                for (char& ch : lower) {
                    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                }
                if (city.empty() || lower == "auto" || lower == "ip" ||
                    lower == "automatic" || lower == "自动" ||
                    lower == "自动定位" || lower == "恢复自动定位") {
                    weather.clearFixedCity();
                    return std::string("已清除固定城市，正在恢复 IP 定位并更新天气");
                }
                weather.setFixedCity(city);
                return std::string("已固定天气城市：") + weather.getFixedCity()
                       + "；正在立即更新天气";
            });
        
        // ===== 配网工具 =====
        mcp_server.AddTool("self.disp.network", "重新配网", PropertyList(),
        [this](const PropertyList&) -> ReturnValue {
            EnterWifiConfigMode();
            return true;
        });

        // ===== 屏幕切换工具（语音可调用）=====
        mcp_server.AddTool(
            "self.disp.switch",
            "Switch display page among the main screen, memos, standalone weather board and pomodoro.\n"
            "Use when user says: '打开主界面', '打开天气页', '打开天气看板', '打开备忘录页', '切换屏幕', '打开番茄钟页面', 'switch screen'.\n"
            "Args:\n"
            "  `mode`: 'toggle' | 'main' | 'weather' | 'memos' | 'board' | 'pomodoro' (default: 'toggle').\n"
            "    'weather' means the compact main screen; 'board' means the 6-day weather detail board.",
            PropertyList({
                Property("mode", kPropertyTypeString, std::string("toggle"))
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                if (!display_) {
                    return std::string("显示器未初始化，暂时无法切换页面");
                }

                auto mode = properties["mode"].value<std::string>();

                // 统一小写判断
                for (auto& ch : mode) {
                    if (ch >= 'A' && ch <= 'Z') {
                        ch = static_cast<char>(ch - 'A' + 'a');
                    }
                }

                display_->NotifyUserActivity();

                if (mode == "toggle") {
                    // Voice/API toggle still switches screens; only the USER
                    // button pages through an overlong memo first.
                    display_->CycleDisplayMode(false);
                } else if (mode == "main" || mode == "weather") {
                    display_->SwitchToWeatherPage();
                } else if (mode == "memos" || mode == "memo") {
                    display_->SwitchToMemosPage();
                } else if (mode == "board" || mode == "weather_board" || mode == "detail") {
                    display_->SwitchToWeatherBoardPage();
                } else if (mode == "pomodoro") {
                    display_->SwitchToPomodoroPage();
                } else {
                    return std::string("参数 mode 无效，请使用 toggle/main/weather/memos/board/pomodoro");
                }

                if (display_->IsMemosMode()) return std::string("已切换到备忘录页");
                if (display_->IsWeatherBoardMode()) return std::string("已切换到天气看板");
                if (display_->IsPomodoroMode()) return std::string("已切换到番茄钟页");
                return std::string("已切换到主界面");
            }
        );

        // ===== 番茄钟工具 =====
        mcp_server.AddTool("self.pomodoro.start",
            "Start a countdown timer with optional white noise from SD card.\n"
            "Use when user says: '开始番茄钟', '专注25分钟', '倒计时10分钟', 'start pomodoro', '番茄工作法'\n"
            "Args:\n"
            "  `minutes`: Countdown duration in minutes (default 25, range 1-120)\n"
            "  `white_noise`: Whether to play white noise from SD card (default true)",
            PropertyList({
                Property("minutes", kPropertyTypeInteger, 1, 120),
                Property("white_noise", kPropertyTypeBoolean)
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                int minutes = 25;
                bool noise = true;
                
                // 安全获取参数（带默认值）
                try { minutes = properties["minutes"].value<int>(); } catch (...) { minutes = 25; }
                try { noise = properties["white_noise"].value<bool>(); } catch (...) { noise = true; }

                if (minutes < 1) minutes = 1;
                if (minutes > 120) minutes = 120;

                auto& pomo = PomodoroManager::getInstance();
                bool ok = pomo.start(minutes, noise);
                
                // 自动切换到番茄钟页面
                if (ok && display_) {
                    display_->NotifyUserActivity();
                    display_->SwitchToPomodoroPage();
                }

                if (ok) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), 
                             "番茄钟已启动：%d 分钟倒计时，白噪音%s",
                             minutes, noise ? "已开启" : "已关闭");
                    return std::string(buf);
                }
                return std::string("番茄钟启动失败");
            });

        mcp_server.AddTool("self.pomodoro.stop",
            "Stop the current Pomodoro timer and white noise.\n"
            "Use when user says: '停止番茄钟', '结束专注', 'stop pomodoro', '不专注了'",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                auto& pomo = PomodoroManager::getInstance();
                if (pomo.getState() == PomodoroManager::IDLE) {
                    return std::string("番茄钟当前没有在运行");
                }
                pomo.stop();
                
                // 切回天气页
                if (display_) {
                    display_->SwitchToWeatherPage();
                }
                return std::string("番茄钟已停止");
            });

        mcp_server.AddTool("self.pomodoro.status",
            "Get current Pomodoro timer status.\n"
            "Use when user asks: '番茄钟状态', '还剩多少时间', '专注了多久', 'pomodoro status'",
            PropertyList(),
            [](const PropertyList&) -> ReturnValue {
                auto& pomo = PomodoroManager::getInstance();
                auto state = pomo.getState();
                if (state == PomodoroManager::IDLE) {
                    return std::string("番茄钟当前未运行。你可以说「开始番茄钟」来启动。");
                }

                char buf[256];
                snprintf(buf, sizeof(buf),
                         "番茄钟状态：%s，剩余 %s，共设定 %d 分钟",
                         pomo.getStateText().c_str(),
                         pomo.getRemainingTimeStr().c_str(),
                         pomo.getMinutes());
                return std::string(buf);
            });

        mcp_server.AddTool("self.pomodoro.pause",
            "Pause or resume the current Pomodoro timer.\n"
            "Use when user says: '暂停番茄钟', '继续番茄钟', 'pause pomodoro', 'resume'",
            PropertyList(),
            [](const PropertyList&) -> ReturnValue {
                auto& pomo = PomodoroManager::getInstance();
                auto state = pomo.getState();
                if (state == PomodoroManager::IDLE) {
                    return std::string("番茄钟当前未运行，无法暂停");
                }
                pomo.togglePause();
                return pomo.getState() == PomodoroManager::PAUSED 
                    ? std::string("番茄钟已暂停") 
                    : std::string("番茄钟已恢复");
            });

        // ===== 备忘录工具（日期提醒、重复提醒、完成态）=====
        // NVS key "items" 存储 JSON 数组：
        // [{"t":"15:00","c":"开会","p":1,"d":"2026-12-28","r":"weekly","w":5}, ...]

        // 添加一条备忘
        mcp_server.AddTool("self.memo.add",
            "Add a memo / reminder / todo item. It persists on the main todo list and survives reboot.\n"
            "Use when user says: '提醒我明天下午3点开会', '每天早上8点提醒我吃药', '每周五下午3点开会', '记住买牛奶'.\n"
            "Args:\n"
            "  `content`: Short memo text (max ~20 Chinese chars for best display)\n"
            "  `time`: Optional time in strict HH:MM 24-hour format (e.g. '07:30', '15:00'). Convert relative times like '5分钟后' before calling.\n"
            "  `date`: Optional date for one-off reminders: YYYY-MM-DD, or natural language such as '今天', '明天', '后天', '下周五', '2月15日'. For a weekly repeat it can infer the weekday and also serves as the start date.\n"
            "  `repeat`: Optional recurrence: 'none' (default), 'daily', 'weekly', 'workday'.\n"
            "  `weekday`: Optional weekday for weekly recurrence: 1=Monday ... 7=Sunday. If omitted, it is derived from date when possible.\n"
            "  `priority`: Optional priority: 0=normal, 1=important, 2=urgent (default 0).\n"
            "Rules:\n"
            "  - One-off reminder with time but no date is scheduled for the next occurrence of that time.\n"
            "  - A date without time triggers at 00:00 on that date.\n"
            "  - Repeating reminders fire at the given time (or 00:00 if time is omitted) on matching days.\n"
            "  - After firing, the todo stays on screen. It is removed only when marked done or explicitly cleared.\n"
            "  - Completed todos show a checked box, italic and strikethrough for the rest of the day. One-off items are removed next day; repeating items reopen for the next cycle.",
            PropertyList({
                Property("content", kPropertyTypeString),
                Property("time", kPropertyTypeString, std::string("")),
                Property("date", kPropertyTypeString, std::string("")),
                Property("repeat", kPropertyTypeString, std::string("none")),
                Property("weekday", kPropertyTypeInteger, 0, 0, 7),
                Property("priority", kPropertyTypeInteger, 0, 0, 2)
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                auto content = properties["content"].value<std::string>();
                auto time_str = properties["time"].value<std::string>();
                auto date_raw = properties["date"].value<std::string>();
                auto repeat_raw = properties["repeat"].value<std::string>();
                int weekday = 0;
                int priority = 0;
                try { weekday = properties["weekday"].value<int>(); } catch (...) { weekday = 0; }
                try { priority = properties["priority"].value<int>(); } catch (...) { priority = 0; }

                if (priority < 0 || priority > 2) priority = 0;
                if (weekday < 0 || weekday > 7) weekday = 0;
                if (content.empty()) {
                    return std::string("备忘内容不能为空");
                }
                if (!memo::IsValidTime(time_str)) {
                    return std::string("时间格式无效：请使用 HH:MM（24小时制），例如 07:30、15:00；不要传“5分钟后”这类自然语言");
                }

                time_t now = time(nullptr);
                struct tm now_tm = {};
                localtime_r(&now, &now_tm);
                std::string date_iso;
                if (!memo::NormalizeDateExpression(date_raw, now_tm, date_iso)) {
                    return std::string("日期格式无效：请使用 YYYY-MM-DD，或“今天/明天/后天/下周五/2月15日”等表达");
                }
                std::string repeat;
                if (!memo::ParseRepeat(repeat_raw, repeat)) {
                    return std::string("重复规则无效：请使用 none、daily、weekly 或 workday");
                }
                if (repeat != "weekly") {
                    weekday = 0;
                } else if (weekday == 0 && !date_iso.empty()) {
                    weekday = memo::WeekdayMon1(date_iso);
                }
                if (repeat == "weekly" && (weekday < 1 || weekday > 7)) {
                    return std::string("每周重复需要 weekday（1=周一 ... 7=周日），或提供 date 以推断星期");
                }
                if (repeat.empty() && date_iso.empty() && !time_str.empty()) {
                    date_iso = memo::NextDateForTime(time_str, now_tm);
                }

                bool added = false;
                int count = 0;
                {
                    std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());
                    std::string json_str = memo::LoadItemsJson();
                    cJSON *arr = cJSON_Parse(json_str.c_str());
                    if (!arr) arr = cJSON_CreateArray();
                    if (!arr) return std::string("备忘存储初始化失败");
                    if (cJSON_GetArraySize(arr) >= 10) {
                        cJSON_Delete(arr);
                        return std::string("备忘已满（最多10条），请先完成或清除一些");
                    }

                    cJSON *item = cJSON_CreateObject();
                    if (!item) {
                        cJSON_Delete(arr);
                        return std::string("备忘录创建失败");
                    }
                    cJSON_AddStringToObject(item, "t", time_str.c_str());
                    cJSON_AddStringToObject(item, "c", content.c_str());
                    cJSON_AddNumberToObject(item, "p", priority);
                    if (!date_iso.empty()) cJSON_AddStringToObject(item, "d", date_iso.c_str());
                    if (!repeat.empty()) cJSON_AddStringToObject(item, "r", repeat.c_str());
                    if (weekday > 0) cJSON_AddNumberToObject(item, "w", weekday);
                    cJSON_AddItemToArray(arr, item);

                    char *new_json = cJSON_PrintUnformatted(arr);
                    if (new_json) {
                        if (memo::SaveItemsJson(new_json)) {
                            count = cJSON_GetArraySize(arr);
                            added = true;
                        }
                        cJSON_free(new_json);
                    }
                    cJSON_Delete(arr);
                }

                if (!added) {
                    return std::string("备忘保存失败");
                }
                if (display_) display_->RefreshMemoDisplay();
                ESP_LOGI(TAG, "备忘已添加: 内容=%s, 时间=%s, 日期=%s, 重复=%s, 星期=%d, 优先级=%d",
                         content.c_str(), time_str.c_str(), date_iso.c_str(),
                         repeat.c_str(), weekday, priority);
                return std::string("已添加备忘: ") + content + "（共" + std::to_string(count) + "条）";
            });

        // 修改指定序号的备忘（未提供的字段保持不变）
        mcp_server.AddTool("self.memo.edit",
            "Edit an existing memo by its 1-based index. Only fields you provide are changed.\n"
            "Args:\n"
            "  `index`: 1-based index of the memo to edit. If unsure, call self.memo.list first.\n"
            "  `content`: New memo text. Omit or pass empty to keep the current content.\n"
            "  `time`: New HH:MM time. Omit to keep; pass an empty string to clear it.\n"
            "  `date`: New date (YYYY-MM-DD or natural language like '明天'/'下周五'/'2月15日'). Omit to keep; pass an empty string to clear it.\n"
            "  `repeat`: 'none', 'daily', 'weekly', or 'workday'. Omit to keep; pass 'none' or an empty string to stop repeating.\n"
            "  `weekday`: 1=Monday ... 7=Sunday for weekly. Omit to keep; pass 0 to clear. If date is available the weekday can be derived.\n"
            "  `priority`: 0=normal, 1=important, 2=urgent. Omit to keep.",
            PropertyList({
                Property("index", kPropertyTypeInteger, 1, 10),
                Property("content", kPropertyTypeString, std::string("")),
                Property("time", kPropertyTypeString, std::string("__keep__")),
                Property("date", kPropertyTypeString, std::string("__keep__")),
                Property("repeat", kPropertyTypeString, std::string("__keep__")),
                Property("weekday", kPropertyTypeInteger, -1, -1, 7),
                Property("priority", kPropertyTypeInteger, -1, -1, 2)
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                int idx = properties["index"].value<int>();
                std::string content;
                std::string time_str;
                std::string date_raw;
                std::string repeat_raw;
                int priority = -1;
                int weekday = -1;
                try { content = properties["content"].value<std::string>(); } catch (...) { content.clear(); }
                try { time_str = properties["time"].value<std::string>(); } catch (...) { time_str = "__keep__"; }
                try { date_raw = properties["date"].value<std::string>(); } catch (...) { date_raw = "__keep__"; }
                try { repeat_raw = properties["repeat"].value<std::string>(); } catch (...) { repeat_raw = "__keep__"; }
                try { priority = properties["priority"].value<int>(); } catch (...) { priority = -1; }
                try { weekday = properties["weekday"].value<int>(); } catch (...) { weekday = -1; }

                const bool change_content = !content.empty();
                const bool change_time = (time_str != "__keep__");
                const bool change_date = (date_raw != "__keep__");
                const bool change_repeat = (repeat_raw != "__keep__");
                const bool change_weekday = (weekday >= 0);
                const bool change_priority = (priority >= 0);
                if (!change_content && !change_time && !change_date && !change_repeat &&
                    !change_weekday && !change_priority) {
                    return std::string("没有需要修改的内容");
                }
                if (change_time && !memo::IsValidTime(time_str)) {
                    return std::string("时间格式无效：请使用 HH:MM（24小时制），例如 07:30、15:00；传空字符串可清除时间");
                }

                time_t now = time(nullptr);
                struct tm now_tm = {};
                localtime_r(&now, &now_tm);
                std::string date_iso;
                if (change_date && !memo::NormalizeDateExpression(date_raw, now_tm, date_iso)) {
                    return std::string("日期格式无效：请使用 YYYY-MM-DD，或“明天/下周五/2月15日”等表达");
                }
                std::string repeat;
                if (change_repeat && !memo::ParseRepeat(repeat_raw, repeat)) {
                    return std::string("重复规则无效：请使用 none、daily、weekly 或 workday");
                }
                if (weekday < -1 || weekday > 7) {
                    return std::string("weekday 参数无效：请使用 1=周一 ... 7=周日，0 表示清除");
                }

                bool edited = false;
                {
                    std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());
                    std::string json_str = memo::LoadItemsJson();
                    cJSON *arr = cJSON_Parse(json_str.c_str());
                    if (!arr || !cJSON_IsArray(arr)) {
                        if (arr) cJSON_Delete(arr);
                        return std::string("备忘列表为空");
                    }
                    int count = cJSON_GetArraySize(arr);
                    if (idx < 1 || idx > count) {
                        cJSON_Delete(arr);
                        return std::string("序号无效，当前共") + std::to_string(count) + "条备忘";
                    }
                    cJSON *item = cJSON_GetArrayItem(arr, idx - 1);

                    std::string final_time = change_time ? time_str : memo::GetString(item, "t");
                    std::string final_date = change_date ? date_iso : memo::GetString(item, "d");
                    std::string final_repeat = change_repeat ? repeat : memo::GetString(item, "r");
                    std::string canonical_repeat;
                    if (!memo::ParseRepeat(final_repeat, canonical_repeat)) {
                        cJSON_Delete(arr);
                        return std::string("当前重复规则无效，请重新指定 repeat");
                    }
                    final_repeat = canonical_repeat;
                    int final_weekday = change_weekday ? weekday : memo::GetInt(item, "w", 0);

                    if (final_repeat != "weekly") {
                        final_weekday = 0;
                    } else if (final_weekday == 0 && !final_date.empty()) {
                        final_weekday = memo::WeekdayMon1(final_date);
                    }
                    if (final_repeat == "weekly" && (final_weekday < 1 || final_weekday > 7)) {
                        cJSON_Delete(arr);
                        return std::string("每周重复需要 weekday（1=周一 ... 7=周日），或提供 date 以推断星期");
                    }
                    if (!memo::IsValidTime(final_time)) {
                        cJSON_Delete(arr);
                        return std::string("当前时间格式无效，请重新指定 time（HH:MM）");
                    }
                    if (!final_date.empty() && !memo::IsValidDate(final_date)) {
                        cJSON_Delete(arr);
                        return std::string("当前日期格式无效，请重新指定 date");
                    }
                    if (final_repeat.empty() &&
                        (change_time || change_date || change_repeat) &&
                        final_date.empty() && !final_time.empty()) {
                        final_date = memo::NextDateForTime(final_time, now_tm);
                    }

                    if (change_content) {
                        cJSON_DeleteItemFromObject(item, "c");
                        cJSON_AddStringToObject(item, "c", content.c_str());
                    }
                    if (change_priority) {
                        cJSON_DeleteItemFromObject(item, "p");
                        cJSON_AddNumberToObject(item, "p", priority);
                    }
                    if (change_time || change_date || change_repeat || change_weekday) {
                        cJSON_DeleteItemFromObject(item, "t");
                        cJSON_AddStringToObject(item, "t", final_time.c_str());
                        cJSON_DeleteItemFromObject(item, "d");
                        if (!final_date.empty()) cJSON_AddStringToObject(item, "d", final_date.c_str());
                        cJSON_DeleteItemFromObject(item, "r");
                        if (!final_repeat.empty()) cJSON_AddStringToObject(item, "r", final_repeat.c_str());
                        cJSON_DeleteItemFromObject(item, "w");
                        if (final_weekday > 0) cJSON_AddNumberToObject(item, "w", final_weekday);
                        cJSON_DeleteItemFromObject(item, "last_fired");
                    }

                    char *new_json = cJSON_PrintUnformatted(arr);
                    if (new_json) {
                        edited = memo::SaveItemsJson(new_json);
                        cJSON_free(new_json);
                    }
                    cJSON_Delete(arr);
                }

                if (!edited) {
                    return std::string("备忘保存失败");
                }
                if (display_) display_->RefreshMemoDisplay();
                ESP_LOGI(TAG, "备忘已修改: 序号=%d", idx);
                return std::string("已修改第") + std::to_string(idx) + "条备忘";
            });

        // 查看所有备忘
        mcp_server.AddTool("self.memo.list",
            "List all memos / reminders / todos on the device, including date, time, repeat rule, priority and completion status.\n"
            "Use when user asks: '我有什么待办', '看看备忘', 'what do I need to do'",
            PropertyList(),
            [](const PropertyList&) -> ReturnValue {
                std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());
                std::string json_str = memo::LoadItemsJson();

                cJSON *arr = cJSON_Parse(json_str.c_str());
                if (!arr || cJSON_GetArraySize(arr) == 0) {
                    if (arr) cJSON_Delete(arr);
                    return std::string("当前没有备忘");
                }

                std::string result = "当前备忘列表:\n";
                int count = cJSON_GetArraySize(arr);
                for (int i = 0; i < count; i++) {
                    cJSON *item = cJSON_GetArrayItem(arr, i);
                    result += std::to_string(i + 1) + ". ";
                    if (memo::IsDone(item)) {
                        result += "[已完成";
                        const std::string done_at = memo::GetString(item, "done_at");
                        if (!done_at.empty()) result += " " + done_at;
                        result += "] ";
                    }
                    result += memo::FormatMemoLine(item);
                    result += "\n";
                }
                cJSON_Delete(arr);
                return result;
            });

        // 标记某条待办为已完成（当天保留完成态，次日一次性项删除、重复项恢复）
        mcp_server.AddTool("self.memo.done",
            "Mark a memo as completed. It shows a checked box, italic and strikethrough until the next day. One-off items are removed next day; repeating items reopen for the next cycle.\n"
            "Use when user says: '第一条做完了', '买牛奶完成了', '完成了开会'\n"
            "Args:\n"
            "  `index`: 1-based index of the memo to complete. If unsure, call self.memo.list first.",
            PropertyList({
                Property("index", kPropertyTypeInteger, 1, 10)
            }),
            [this](const PropertyList& properties) -> ReturnValue {
                int idx = properties["index"].value<int>();

                bool changed = false;
                std::string memo_text;
                std::string done_at;
                bool repeating = false;
                {
                    std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());
                    std::string json_str = memo::LoadItemsJson();

                    cJSON *arr = cJSON_Parse(json_str.c_str());
                    if (!arr || !cJSON_IsArray(arr)) {
                        if (arr) cJSON_Delete(arr);
                        return std::string("备忘列表为空");
                    }

                    int count = cJSON_GetArraySize(arr);
                    if (idx < 1 || idx > count) {
                        cJSON_Delete(arr);
                        return std::string("序号无效，当前共") + std::to_string(count) + "条备忘";
                    }

                    cJSON *item = cJSON_GetArrayItem(arr, idx - 1);
                    memo_text = memo::GetString(item, "c");
                    repeating = memo::IsRepeating(item);
                    if (memo::IsDone(item)) {
                        cJSON_Delete(arr);
                        return std::string("该备忘已经是完成状态: ") + memo_text;
                    }

                    time_t now = time(nullptr);
                    struct tm timeinfo = {};
                    localtime_r(&now, &timeinfo);
                    if (timeinfo.tm_year + 1900 < 2024) {
                        cJSON_Delete(arr);
                        return std::string("系统时间尚未同步，暂时不能标记完成，以免次日清理误删");
                    }
                    char done_at_buf[16] = {};
                    strftime(done_at_buf, sizeof(done_at_buf), "%Y-%m-%d", &timeinfo);
                    done_at = done_at_buf;

                    cJSON_DeleteItemFromObject(item, "done");
                    cJSON_AddBoolToObject(item, "done", true);
                    cJSON_DeleteItemFromObject(item, "done_at");
                    cJSON_AddStringToObject(item, "done_at", done_at_buf);

                    char *new_json = cJSON_PrintUnformatted(arr);
                    if (new_json) {
                        changed = memo::SaveItemsJson(new_json);
                        cJSON_free(new_json);
                    }
                    cJSON_Delete(arr);
                }

                if (!changed) {
                    return std::string("备忘保存失败");
                }
                if (display_) display_->RefreshMemoDisplay();
                ESP_LOGI(TAG, "备忘已标记完成并保留: %s（完成日期 %s）", memo_text.c_str(), done_at.c_str());
                return std::string("已完成: ") + memo_text +
                       (repeating ? "（今天保留删除线，明天恢复未完成继续循环）"
                                  : "（今天保留删除线，明天自动删除）");
            });

        // 清空所有备忘
        mcp_server.AddTool("self.memo.clear",
            "Clear ALL memos / reminders / todos.\n"
            "Use when user says: '清空备忘', '全部删掉', 'clear all memos'",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                int suppressed = 0;
                bool cleared = false;
                {
                    std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());
                    // Remember which automatic todos were explicitly cleared,
                    // so the still-existing Memos source does not recreate
                    // them on the next successful refresh.
                    suppressed = memos_todo_store::RememberClearedAutoItems();
                    cleared = memo::EraseItems();
                }
                if (display_) display_->RefreshMemoDisplay();
                if (!cleared) {
                    ESP_LOGE(TAG, "清除备忘失败：NVS 写入失败");
                    return std::string("清除备忘失败，请稍后重试");
                }
                ESP_LOGI(TAG, "所有备忘已清除（其中 Memos 自动项 %d 条）", suppressed);
                if (suppressed > 0) {
                    return std::string("所有备忘已清除；Memos 中仍存在的自动待办不会再次添加");
                }
                return std::string("所有备忘已清除");
            });
    }

    void InitializeLcdDisplay() {
        spi_display_config_t spi_config = {};
        spi_config.mosi = RLCD_MOSI_PIN;
        spi_config.scl = RLCD_SCK_PIN;
        spi_config.dc = RLCD_DC_PIN;
        spi_config.cs = RLCD_CS_PIN;
        spi_config.rst = RLCD_RST_PIN;
        display_ = new CustomLcdDisplay(NULL, NULL, RLCD_WIDTH, RLCD_HEIGHT,
            DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y,
            DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY, spi_config);
        
        // 启动天气站数据更新任务
        display_->StartDataUpdateTask();
    }

    uint16_t BatterygetVoltage(void) {
        static bool initialized = false;
        static adc_oneshot_unit_handle_t adc_handle;
        static adc_cali_handle_t cali_handle = NULL;
        if (!initialized) {
            adc_oneshot_unit_init_cfg_t init_config = {
                .unit_id = ADC_UNIT_1,
            };
            adc_oneshot_new_unit(&init_config, &adc_handle);
    
            adc_oneshot_chan_cfg_t ch_config = {
                .atten = ADC_ATTEN_DB_12,
                .bitwidth = ADC_BITWIDTH_12,
            };
            adc_oneshot_config_channel(adc_handle, ADC_CHANNEL_3, &ch_config);
    
            adc_cali_curve_fitting_config_t cali_config = {
                .unit_id = ADC_UNIT_1,
                .atten = ADC_ATTEN_DB_12,
                .bitwidth = ADC_BITWIDTH_12,
            };
            if (adc_cali_create_scheme_curve_fitting(&cali_config, &cali_handle) == ESP_OK) {
                initialized = true;
            }
        }

        if (initialized) {
            int raw_value = 0;
            int raw_voltage = 0;
            int voltage = 0;
            adc_oneshot_read(adc_handle, ADC_CHANNEL_3, &raw_value);
            adc_cali_raw_to_voltage(cali_handle, raw_value, &raw_voltage);
            voltage = raw_voltage * 3;  // 分压电阻比例
            return (uint16_t)voltage;
        }
        return 0;
    }

    uint8_t BatterygetPercent() {
        // 静态变量用于指数移动平均（EMA）滤波，消除 ADC 噪声导致的电量漂移
        static float ema_voltage = 0.0f;    // 平滑后的电压值
        static bool ema_initialized = false;
        const float alpha = 0.1f;           // 平滑系数：越小越平滑（0.1 ≈ 约 10 次采样才能跟上真实变化）

        // 采样 10 次取平均（减少瞬时噪声）
        int voltage = 0;
        for (uint8_t i = 0; i < 10; i++) {
            voltage += BatterygetVoltage();
        }
        voltage /= 10;

        // EMA 滤波：new_value = alpha * 当前值 + (1-alpha) * 历史值
        if (!ema_initialized) {
            ema_voltage = (float)voltage;
            ema_initialized = true;
        } else {
            ema_voltage = alpha * (float)voltage + (1.0f - alpha) * ema_voltage;
        }

        int smoothed = (int)(ema_voltage + 0.5f);  // 四舍五入
        // 电压→百分比映射（抛物线拟合）
        int percent = (-1 * smoothed * smoothed + 9016 * smoothed - 19189000) / 10000;
        percent = (percent > 100) ? 100 : (percent < 0) ? 0 : percent;
        return (uint8_t)percent;
    }

public:
    CustomBoard() : boot_button_(BOOT_BUTTON_GPIO), user_button_(USER_BUTTON_GPIO) {    
        const esp_reset_reason_t reset_reason = esp_reset_reason();
        ESP_LOGI(TAG, "复位原因: %s (%d)", ResetReasonName(reset_reason),
                 static_cast<int>(reset_reason));
        provisioning::RegisterProvisioningService();
        InitializeI2c();
        InitializeSensors();  // 在 I2C 初始化后立即初始化传感器
        InitializeSdcard();   // SD 卡初始化（白噪音播放需要）
        InitializeButtons();     
        InitializeTools();
        InitializeLcdDisplay();
    }

    virtual AudioCodec* GetAudioCodec() override {
        static BoxAudioCodec audio_codec(
            i2c_bus_, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            AUDIO_CODEC_PA_PIN, 
            AUDIO_CODEC_ES8311_ADDR, 
            AUDIO_CODEC_ES7210_ADDR, 
            AUDIO_INPUT_REFERENCE);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual bool GetBatteryLevel(int &level, bool& charging, bool& discharging) override {
        charging = false;
        discharging = !charging;
        level = (int)BatterygetPercent();
        return true;
    }
};

DECLARE_BOARD(CustomBoard);
