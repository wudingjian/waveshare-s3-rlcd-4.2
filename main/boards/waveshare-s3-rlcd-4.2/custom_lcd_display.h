#ifndef __CUSTOM_LCD_DISPLAY_H__
#define __CUSTOM_LCD_DISPLAY_H__

#include <atomic>
#include <string>
#include <driver/gpio.h>
#include "lcd_display.h"
#include "rlcd_driver.h"
#include "managers/sensor_manager.h"
#include "managers/weather_manager.h"

// 主界面 + 备忘录 + 天气看板 + 番茄钟（400x300, 1-bit 单色 RLCD）
//
// 主界面（白底黑字、无框格，仅两条横线）：
//   双行顶栏 64px：左侧大时间跨两行；右侧第一行 日期/星期/WiFi/电池/百分比，
//                   右侧第二行 城市天气/设备温湿度
//   横线 / 待办事项（未完成 + 已完成删除线，隔日清理） / 横线 / 单行 AI
//
// 代码拆分为多个文件：
//   rlcd_driver.h/cc      - RLCD 硬件驱动层（SPI、像素映射、初始化命令）
//   weather_ui.cc          - 主界面 UI 布局（SetupWeatherUI）
//   memos_ui.cc            - 远端 Memos 只读备忘录页（SetupMemosUI）
//   weather_board_ui.cc    - 独立天气看板 UI（SetupWeatherBoardUI）
//   pomodoro_ui.cc         - 番茄钟 UI 布局（SetupPomodoroUI）
//   data_update_task.cc    - 后台数据更新任务（时间/天气/传感器/电池/WiFi/AI状态/番茄钟）
//   custom_lcd_display.cc  - 核心类（构造/析构/AI适配/备忘录/基类重写）
class CustomLcdDisplay : public LcdDisplay {
private:
    enum DisplayMode {
        MODE_WEATHER = 0,
        MODE_WEATHER_BOARD = 1,
        MODE_POMODORO = 2,
        MODE_MEMOS = 3,
    };
    DisplayMode display_mode_ = MODE_WEATHER;

    // RLCD 硬件驱动（独立模块，负责 SPI 通信和像素操作）
    RlcdDriver *rlcd_ = nullptr;
    lv_obj_t *weather_page_ = nullptr;
    lv_obj_t *weather_board_page_ = nullptr;
    lv_obj_t *pomodoro_page_ = nullptr;
    lv_obj_t *memos_page_ = nullptr;

    // ===== 双行顶栏 =====
    lv_obj_t *time_label_ = nullptr;        // 大时间，跨两行
    lv_obj_t *date_num_label_ = nullptr;    // 日期 "12月27日"
    lv_obj_t *day_label_ = nullptr;         // 中文星期 "周六"
    lv_obj_t *weather_label_ = nullptr;     // 城市天气预报
    lv_obj_t *sensor_label_ = nullptr;      // 设备温湿度

    // ===== 主界面待办 =====
    lv_obj_t *memo_title_label_ = nullptr;   // 待办标题
    lv_obj_t *memo_empty_label_ = nullptr;   // 空列表提示
    // 每条待办一行：复选框 / 勾选线 / 优先级符号 / 正文（已完成用斜体）/ 手工删除线
    lv_obj_t *memo_row_box_[10] = {};
    lv_obj_t *memo_row_check_[10] = {};
    lv_obj_t *memo_row_priority_[10] = {};
    lv_obj_t *memo_row_text_[10] = {};
    lv_obj_t *memo_row_text_shadow_[10] = {};  // 重复项的第二遍文字，用于仿粗体
    lv_obj_t *memo_row_strike_[10] = {};
    bool memo_row_scroll_[10] = {};  // 只在主界面且未完成、未被截断时滚动

    // ===== 远端 Memos 只读页 =====
    static constexpr int kMemosCardCount = 3;
    lv_obj_t *memos_title_label_ = nullptr;
    lv_obj_t *memos_status_label_ = nullptr;
    lv_obj_t *memos_content_ = nullptr;
    lv_obj_t *memos_empty_label_ = nullptr;
    lv_obj_t *memos_card_[kMemosCardCount] = {};
    lv_obj_t *memos_card_label_[kMemosCardCount] = {};
    lv_obj_t *memos_content_spacer_ = nullptr;
    std::string memos_status_base_;
    uint32_t memos_page_height_ = 0;
    uint32_t memos_page_count_ = 0;
    uint32_t memos_page_index_ = 0;

    // ===== 单行 AI 对话 =====
    lv_obj_t *chat_status_label_ = nullptr; // AI 单行文字（长内容横向滚动）
    // ===== 番茄钟 UI 组件 =====
    lv_obj_t *pomo_state_label_ = nullptr;       // 状态文字（"专注中"/"休息中"/"已暂停"）
    lv_obj_t *pomo_countdown_label_ = nullptr;   // 大号倒计时 "25:00"
    lv_obj_t *pomo_progress_bar_ = nullptr;      // 进度条
    lv_obj_t *pomo_info_label_ = nullptr;        // 设定信息（"25分钟 专注 / 5分钟 休息"）
    lv_obj_t *pomo_time_label_ = nullptr;        // 顶部时钟
    lv_obj_t *pomo_sensor_label_ = nullptr;      // 顶部温湿度
    lv_obj_t *pomo_chat_status_label_ = nullptr; // AI 状态文字
    lv_obj_t *pomo_emotion_label_ = nullptr;     // 情绪文字
    lv_obj_t *pomo_emotion_img_ = nullptr;       // 表情图片
    lv_obj_t *pomo_wifi_icon_img_ = nullptr;     // 状态栏 WiFi 图标
    lv_obj_t *pomo_battery_icon_img_ = nullptr;  // 状态栏电池图标
    lv_obj_t *pomo_battery_pct_label_ = nullptr; // 状态栏电量文字

    // 图片图标（不能用基类的 label，因为我们用 lv_image 而不是 Font Awesome 文字）
    lv_obj_t *wifi_icon_img_ = nullptr;
    lv_obj_t *battery_icon_img_ = nullptr;
    lv_obj_t *battery_pct_label_ = nullptr;  // 电池百分比文字

    // 数据更新任务句柄
    TaskHandle_t update_task_handle_ = nullptr;
    
    // 系统信息滚动标志（为 true 时暂停 DataUpdateTask 更新，避免锁竞争）
    std::atomic<bool> showing_system_info_{false};
    
    // 省电模式：5 分钟无活动后降低刷新频率（1秒 → 5秒）
    std::atomic<bool> power_saving_{false};     // 是否处于省电模式
    uint32_t last_activity_ms_ = 0;             // 上次用户活动的时间（tick 毫秒）
    static const uint32_t IDLE_TIMEOUT_MS = 5 * 60 * 1000;  // 5 分钟无活动进入省电
    static const int NORMAL_REFRESH_MS = 1000;  // 正常刷新间隔 1 秒
    static const int SAVING_REFRESH_MS = 5000;  // 省电刷新间隔 5 秒
    
    // 上次更新的值（用于避免不必要的 UI 刷新）
    int last_min_ = -1;
    time_t last_valid_epoch_ = 0;  // NTP 同步后记录正确的 epoch，用于检测时间被外部篡改
    float last_temp_ = -99.0f;
    float last_humi_ = -99.0f;

    // LVGL flush 回调（将 RGB565 转换为 1-bit 并刷新到 RLCD）
    static void Lvgl_flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * color_p);

    // UI 创建（实现在 weather_ui.cc / weather_board_ui.cc / pomodoro_ui.cc）
    void SetupWeatherUI();
    void SetupWeatherBoardUI();
    void SetupPomodoroUI();
    void SetupMemosUI();
    void ApplyDisplayMode();
    void RefreshWeatherBoardInternal();
    void UpdateWeatherBoardStatusIcons(const void* wifi_src, const void* battery_src,
                                      const char* battery_pct);
    
    // 备忘录
    void LoadMemoFromNvs();   // 从 NVS 加载备忘录到 UI
    
    // 数据更新任务（实现在 data_update_task.cc）
    static void DataUpdateTask(void *arg);

public:
    CustomLcdDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                  int width, int height, int offset_x, int offset_y,
                  bool mirror_x, bool mirror_y, bool swap_xy, spi_display_config_t spiconfig, spi_host_device_t spi_host = SPI3_HOST);
    ~CustomLcdDisplay();

    // 获取 RLCD 驱动（供外部调用硬件方法，如对比度调节）
    RlcdDriver* rlcd() const { return rlcd_; }
    
    // 获取 AI 对话标签（供 CustomBoard 设置滚动模式显示系统信息等）
    lv_obj_t* GetChatStatusLabel() const { return chat_status_label_; }
    
    // 系统信息滚动控制（供 CustomBoard 设置标志，避免 DataUpdateTask 锁竞争）
    void SetShowingSystemInfo(bool showing) { showing_system_info_ = showing; }
    
    // 省电模式：记录用户活动，唤醒省电模式
    void NotifyUserActivity();
    bool IsPowerSaving() const { return power_saving_; }
    
    // 重写小智的 AI 显示方法，适配到左下角卡片
    virtual void SetChatMessage(const char* role, const char* content) override;
    virtual void SetEmotion(const char* emotion) override;
    virtual void ClearChatMessages() override;
    // 基类会把状态/通知显示在左上角，这里统一改到底部单行栏
    virtual void SetStatus(const char* status) override;
    virtual void ShowNotification(const char* notification, int duration_ms = 3000) override;
    virtual void ShowNotification(const std::string& notification, int duration_ms = 3000) override;
    
    // 重写状态栏更新（我们用图片图标，不用 Font Awesome 文字）
    virtual void UpdateStatusBar(bool update_all = false) override;
    
    // 重写主题切换（RLCD 单色屏不需要主题切换，避免基类操作不存在的控件导致崩溃）
    virtual void SetTheme(Theme* theme) override;
    virtual void SwitchToWeatherPage() override;

    // 天气看板（独立页）
    void RefreshWeatherBoard();       // 自动获取锁
    void SwitchToWeatherBoardPage();
    bool IsWeatherBoardMode() const { return display_mode_ == MODE_WEATHER_BOARD; }

    // 启动数据更新任务（需要在网络连接后调用）
    void StartDataUpdateTask();
    
    // 刷新主界面待办列表（从 NVS 读取后格式化显示）
    void RefreshMemoDisplay();           // 自动获取锁（外部调用用这个）
    void RefreshMemoDisplayInternal();   // 不获取锁（已持锁时用这个，避免死锁）
    void RefreshMemosDisplay();          // 刷新远端 Memos 只读页
    void ShowMemosPageLocked();
    void UpdateMemosStatusLocked();
    void CycleDisplayMode(bool advance_memos_pages = true);
    bool IsMemosMode() const { return display_mode_ == MODE_MEMOS; }
    void SwitchToMemosPage();
    bool IsPomodoroMode() const { return display_mode_ == MODE_POMODORO; }
    void SwitchToPomodoroPage();

    // 番茄钟 UI 更新方法
    void UpdatePomodoroDisplay(const char* state_text, const char* countdown_text,
                               int progress_permille, const char* info_text);
};

#endif
