// CustomLcdDisplay 核心类
//
// 负责：
// - 构造/析构（初始化 RLCD 驱动 + LVGL + 创建 UI）
// - LVGL flush 回调（RGB565 → 1-bit 转换）
// - AI 消息适配（重写小智的 SetChatMessage / SetEmotion / ClearChatMessages）
// - 备忘录功能（加载/刷新备忘录列表）
// - 基类方法重写（UpdateStatusBar / SetTheme）
//
// 其他功能拆分到独立文件：
//   rlcd_driver.cc        - RLCD 硬件驱动
//   weather_ui.cc          - 主界面 UI 布局
//   data_update_task.cc    - 后台数据更新任务

#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <ctime>
#include <utility>
#include <cJSON.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_err.h>
#include "custom_lcd_display.h"
#include "lcd_display.h"
#include "esp_lvgl_port.h"
#include "settings.h"
#include "config.h"
#include "board.h"
#include "application.h"
#include "lvgl_theme.h"
#include "managers/memo_utils.h"
#include "managers/memo_storage.h"
#include "managers/memos_manager.h"
#include "managers/memos_todo.h"

LV_FONT_DECLARE(font_puhui_14_1);
LV_FONT_DECLARE(font_puhui_14_italic);

static const char *TAG = "CustomDisplay";

namespace {

constexpr int kMemoCapacity = 10;
constexpr int kMainTodoMaxLines = 10;  // 主界面显示全部待办（最多 10 条）
constexpr int kMemoLineHeight = 18;    // font_puhui_14_1 行高
constexpr int kMainTodoTopY = 88;
constexpr int kMemoTextX = 44;         // 正文起始 X（复选框 + 优先级符号之后）
constexpr int kMemoTextWidth = 344;    // 正文最大宽度
// Long single-line todo text scrolls at a readable fixed pixel speed instead
// of LVGL's default 10-second cap, which was much too fast for long notes.
constexpr int kTodoMarqueeSpeedPxPerSec = 20;

}  // namespace

// ===== LVGL flush 回调 =====

void CustomLcdDisplay::Lvgl_flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * color_p)
{
    assert(disp != NULL);
    CustomLcdDisplay *self = (CustomLcdDisplay *)lv_display_get_user_data(disp);
    RlcdDriver *rlcd = self->rlcd_;
    uint16_t *buffer = (uint16_t *)color_p;
    for(int y = area->y1; y <= area->y2; y++)
    {
        for(int x = area->x1; x <= area->x2; x++) 
        {
            uint8_t color = (*buffer < 0x7fff) ? ColorBlack : ColorWhite;
            rlcd->RLCD_SetPixel(x, y, color);
            buffer++;
        }
    }
    // Completion is reported asynchronously by the LCD color-done callback.
    // Signalling ready here as well would let LVGL reuse the SPI buffer while
    // the previous full-screen transfer is still in flight.
    rlcd->RLCD_Display();
}

// ===== 构造 / 析构 =====

CustomLcdDisplay::CustomLcdDisplay(esp_lcd_panel_io_handle_t panel_io,
    esp_lcd_panel_handle_t panel,
    int width, int height, int offset_x, int offset_y,
    bool mirror_x, bool mirror_y, bool swap_xy,
    spi_display_config_t spiconfig,
    spi_host_device_t spi_host) : LcdDisplay(panel_io, panel, width, height)
{
    // 1. 初始化 RLCD 硬件驱动
    rlcd_ = new RlcdDriver(spiconfig, width, height, spi_host);

    // 2. 初始化 LVGL
    ESP_LOGI(TAG, "初始化 LVGL");
    lv_init();
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 2;
    // 100 ms is enough for the 20 px/s todo marquee (2 px steps) and halves
    // the CPU/RLCD redraw rate compared with the former 20 Hz UI tick.
    port_cfg.timer_period_ms = 100;
    lvgl_port_init(&port_cfg);
    lvgl_port_lock(0);

    int transfer = width * height;
    display_ = lv_display_create(width, height);
    lv_display_set_flush_cb(display_, Lvgl_flush_cb);
    lv_display_set_user_data(display_, this);
    size_t lvgl_buffer_size = LV_COLOR_FORMAT_GET_SIZE(LV_COLOR_FORMAT_RGB565) * transfer;
    uint8_t *lvgl_buffer1 = (uint8_t *)heap_caps_malloc(lvgl_buffer_size, MALLOC_CAP_SPIRAM);
    assert(lvgl_buffer1);
    lv_display_set_buffers(display_, lvgl_buffer1, NULL, lvgl_buffer_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    rlcd_->SetColorDoneCallback(
        [](void *user_ctx) {
            auto *self = static_cast<CustomLcdDisplay *>(user_ctx);
            if (self && self->display_) lv_disp_flush_ready(self->display_);
        },
        this);

    // 3. 初始化 RLCD 屏幕
    ESP_LOGI(TAG, "初始化 RLCD 屏幕");
    rlcd_->RLCD_Init();

    lvgl_port_unlock();
    if (display_ == nullptr) {
        ESP_LOGE(TAG, "显示初始化失败");
        return;
    }

    // 4. 创建主界面 + 备忘录 + 天气看板 + 番茄钟页 UI
    ESP_LOGI(TAG, "创建主界面 + 备忘录 + 天气看板 + 番茄钟页 UI");
    SetupWeatherUI();
    SetupMemosUI();
    SetupWeatherBoardUI();
    SetupPomodoroUI();
    // 告诉显示框架：当前自定义 UI 已经初始化完成
    // 否则基类的 SetStatus/ShowNotification 会一直误判为“UI 未准备好”
    setup_ui_called_ = true;
    ApplyDisplayMode();

    // 5. 启动时从 NVS 加载上次保存的备忘录
    LoadMemoFromNvs();
}

CustomLcdDisplay::~CustomLcdDisplay() {
    if (update_task_handle_) {
        vTaskDelete(update_task_handle_);
    }
    delete rlcd_;
}

// ===== 备忘录功能 =====

void CustomLcdDisplay::LoadMemoFromNvs() {
    // 直接调用 RefreshMemoDisplay 从 NVS 读取并更新 UI
    RefreshMemoDisplay();
}

// 内部版本：不获取锁（调用者必须已持有 DisplayLock）
void CustomLcdDisplay::RefreshMemoDisplayInternal() {
    if (!memo_title_label_ && !memo_empty_label_ && !memo_row_text_[0]) return;
    std::lock_guard<std::recursive_mutex> memo_lock(memo::Mutex());

    auto hide_rows = [this]() {
        for (int i = 0; i < kMainTodoMaxLines; ++i) {
            memo_row_scroll_[i] = false;
            if (memo_row_box_[i]) {
                lv_obj_add_flag(memo_row_box_[i], LV_OBJ_FLAG_HIDDEN);
            }
            if (memo_row_check_[i]) {
                lv_obj_add_flag(memo_row_check_[i], LV_OBJ_FLAG_HIDDEN);
            }
            if (memo_row_priority_[i]) {
                lv_label_set_text(memo_row_priority_[i], "");
                lv_obj_add_flag(memo_row_priority_[i], LV_OBJ_FLAG_HIDDEN);
            }
            if (memo_row_text_[i]) {
                lv_label_set_text(memo_row_text_[i], "");
                lv_obj_add_flag(memo_row_text_[i], LV_OBJ_FLAG_HIDDEN);
            }
            if (memo_row_text_shadow_[i]) {
                lv_label_set_text(memo_row_text_shadow_[i], "");
                lv_obj_add_flag(memo_row_text_shadow_[i], LV_OBJ_FLAG_HIDDEN);
            }
            if (memo_row_strike_[i]) {
                lv_obj_add_flag(memo_row_strike_[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    };

    auto show_empty = [this, &hide_rows]() {
        if (memo_title_label_) lv_label_set_text(memo_title_label_, "待办事项");
        hide_rows();
        if (memo_empty_label_) {
            lv_obj_remove_flag(memo_empty_label_, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(memo_empty_label_, "暂无待办");
            lv_obj_set_y(memo_empty_label_, kMainTodoTopY);
        }
    };

    // 从 NVS 读取 JSON 数组
    std::string json_str = memo::LoadItemsJson();

    if (json_str.empty()) {
        show_empty();
        return;
    }

    cJSON *arr = cJSON_Parse(json_str.c_str());
    if (!arr || !cJSON_IsArray(arr)) {
        if (arr) cJSON_Delete(arr);
        show_empty();
        return;
    }

    // 次日处理已完成：一次性项删除；重复项恢复为未完成，继续下一周期。
    std::string today = memo::TodayString();
    bool changed = false;
    int stored_count = cJSON_GetArraySize(arr);
    for (int i = stored_count - 1; i >= 0; i--) {
        cJSON *item = cJSON_GetArrayItem(arr, i);
        if (memos_todo::IsPreviousDayMirror(
                memo::GetString(item, "memos_id"),
                memo::GetString(item, "d"), today)) {
            cJSON_DeleteItemFromArray(arr, i);
            changed = true;
            continue;
        }
        if (memo::IsExpiredCompleted(item, today)) {
            if (memo::IsRepeating(item)) {
                memo::ReopenRepeating(item);
                changed = true;
                ESP_LOGI(TAG, "重复待办已恢复为未完成: %s", memo::GetString(item, "c").c_str());
            } else {
                cJSON_DeleteItemFromArray(arr, i);
                changed = true;
            }
        }
    }
    if (changed) {
        char *new_json = cJSON_PrintUnformatted(arr);
        if (!new_json || !memo::SaveItemsJson(new_json)) {
            ESP_LOGE(TAG, "保存跨日待办清理结果失败");
        }
        if (new_json) cJSON_free(new_json);
        ESP_LOGI(TAG, "已清理昨日待办（过期 Memos 自动项删除；已完成一次性项删除，重复项恢复）");
    }

    int count = cJSON_GetArraySize(arr);
    if (count <= 0) {
        cJSON_Delete(arr);
        show_empty();
        return;
    }

    struct MemoRow {
        std::string text;
        int priority = 0;
        bool repeating = false;
        bool done = false;
        bool scroll = false;
    };
    std::vector<MemoRow> active_rows;
    std::vector<MemoRow> completed_rows;
    active_rows.reserve(count);
    completed_rows.reserve(count);
    for (int i = 0; i < count; i++) {
        cJSON *item = cJSON_GetArrayItem(arr, i);
        if (!item) continue;
        MemoRow row;
        row.text = memo::UiMemoContentText(item, today);
        row.priority = memo::GetInt(item, "p", 0);
        row.repeating = memo::IsRepeating(item);
        row.done = memo::IsDone(item);
        const std::string stored_content = memo::GetString(item, "c");
        const bool automatic = !memo::GetString(item, "memos_id").empty();
        const bool truncated =
            automatic && memos_todo::IsTruncatedAutoContent(stored_content);
        row.scroll = !row.done && !truncated;
        if (row.done) {
            completed_rows.push_back(std::move(row));
        } else {
            active_rows.push_back(std::move(row));
        }
    }
    cJSON_Delete(arr);

    const int active_total = static_cast<int>(active_rows.size());
    const int completed_total = static_cast<int>(completed_rows.size());

    // 主界面是唯一的待办列表：最多 10 行全部展示；两组都存在时至少为已完成保留 1 行
    int main_active = 0;
    int main_completed = 0;
    if (active_total > 0 && completed_total > 0) {
        main_active = (active_total < kMainTodoMaxLines - 1) ? active_total : kMainTodoMaxLines - 1;
        int remaining = kMainTodoMaxLines - main_active;
        main_completed = (completed_total < remaining) ? completed_total : remaining;
    } else if (active_total > 0) {
        main_active = (active_total < kMainTodoMaxLines) ? active_total : kMainTodoMaxLines;
    } else {
        main_completed = (completed_total < kMainTodoMaxLines) ? completed_total : kMainTodoMaxLines;
    }

    hide_rows();
    if (memo_empty_label_) {
        lv_obj_add_flag(memo_empty_label_, LV_OBJ_FLAG_HIDDEN);
    }

    auto show_row = [this](int row_index, const MemoRow &row) {
        if (row_index < 0 || row_index >= kMainTodoMaxLines) return;
        const int y = kMainTodoTopY + row_index * kMemoLineHeight;

        if (memo_row_box_[row_index]) {
            lv_obj_set_y(memo_row_box_[row_index], y);
            lv_obj_remove_flag(memo_row_box_[row_index], LV_OBJ_FLAG_HIDDEN);
        }
        if (memo_row_check_[row_index]) {
            lv_obj_set_pos(memo_row_check_[row_index], 15, y + 5);
            if (row.done) {
                lv_obj_remove_flag(memo_row_check_[row_index], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(memo_row_check_[row_index], LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (memo_row_priority_[row_index]) {
            const char* priority_symbol = memo::PrioritySymbol(row.priority);
            lv_label_set_text(memo_row_priority_[row_index], priority_symbol);
            lv_obj_set_y(memo_row_priority_[row_index], y);
            if (priority_symbol[0] != '\0') {
                lv_obj_remove_flag(memo_row_priority_[row_index], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(memo_row_priority_[row_index], LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (memo_row_text_[row_index]) {
            memo_row_scroll_[row_index] = row.scroll;
            const lv_label_long_mode_t row_mode =
                (display_mode_ == MODE_WEATHER && row.scroll)
                    ? LV_LABEL_LONG_SCROLL_CIRCULAR
                    : LV_LABEL_LONG_CLIP;
            const lv_font_t *font = row.done ? &font_puhui_14_italic : &font_puhui_14_1;
            const int letter_space = lv_obj_get_style_text_letter_space(
                memo_row_text_[row_index], LV_PART_MAIN);
            lv_point_t text_size = {};
            lv_text_get_size(&text_size, row.text.c_str(), font, letter_space, 0,
                             LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            uint32_t scroll_duration_ms = 0;
            if (row.scroll && text_size.x > kMemoTextWidth) {
                // Add a small gap so the wrapped-around text is also readable.
                const uint64_t scroll_distance =
                    static_cast<uint64_t>(text_size.x + 30);
                scroll_duration_ms = static_cast<uint32_t>(
                    scroll_distance * 1000U /
                    static_cast<uint64_t>(kTodoMarqueeSpeedPxPerSec));
            }
            lv_obj_set_style_text_font(memo_row_text_[row_index], font, 0);
            lv_label_set_long_mode(memo_row_text_[row_index], row_mode);
            if (scroll_duration_ms > 0) {
                lv_obj_set_style_anim_duration(
                    memo_row_text_[row_index], scroll_duration_ms, 0);
            }
            lv_label_set_text(memo_row_text_[row_index], row.text.c_str());
            lv_obj_set_y(memo_row_text_[row_index], y);
            lv_obj_remove_flag(memo_row_text_[row_index], LV_OBJ_FLAG_HIDDEN);

            if (memo_row_text_shadow_[row_index]) {
                if (row.repeating) {
                    lv_obj_set_style_text_font(memo_row_text_shadow_[row_index], font, 0);
                    lv_label_set_long_mode(memo_row_text_shadow_[row_index],
                                           row_mode);
                    if (scroll_duration_ms > 0) {
                        lv_obj_set_style_anim_duration(
                            memo_row_text_shadow_[row_index],
                            scroll_duration_ms, 0);
                    }
                    lv_label_set_text(memo_row_text_shadow_[row_index], row.text.c_str());
                    lv_obj_set_y(memo_row_text_shadow_[row_index], y);
                    lv_obj_remove_flag(memo_row_text_shadow_[row_index], LV_OBJ_FLAG_HIDDEN);
                } else {
                    lv_label_set_long_mode(memo_row_text_shadow_[row_index],
                                           LV_LABEL_LONG_CLIP);
                    lv_label_set_text(memo_row_text_shadow_[row_index], "");
                    lv_obj_add_flag(memo_row_text_shadow_[row_index], LV_OBJ_FLAG_HIDDEN);
                }
            }

            if (memo_row_strike_[row_index]) {
                if (row.done) {
                    int width = text_size.x + 3;
                    if (width < 4) width = 4;
                    if (width > kMemoTextWidth) width = kMemoTextWidth;
                    lv_obj_set_width(memo_row_strike_[row_index], width);
                    lv_obj_set_pos(memo_row_strike_[row_index], kMemoTextX, y + 9);
                    lv_obj_remove_flag(memo_row_strike_[row_index], LV_OBJ_FLAG_HIDDEN);
                } else {
                    lv_obj_add_flag(memo_row_strike_[row_index], LV_OBJ_FLAG_HIDDEN);
                }
            }
        }
    };

    int display_row = 0;
    for (int i = 0; i < main_active; ++i) {
        show_row(display_row++, active_rows[i]);
    }
    for (int i = 0; i < main_completed; ++i) {
        show_row(display_row++, completed_rows[i]);
    }

    ESP_LOGI(TAG, "待办已刷新：共 %d 条（未完成 %d，已完成 %d）", count, active_total, completed_total);
}

// 外部版本：自动获取锁（供 MCP 工具等外部调用）
void CustomLcdDisplay::RefreshMemoDisplay() {
    DisplayLockGuard lock(this);
    RefreshMemoDisplayInternal();
}

// ===== AI 消息适配（主界面只显示一行，长内容横向循环滚动）=====

void CustomLcdDisplay::SetChatMessage(const char* role, const char* content) {
    DisplayLockGuard lock(this);
    if (chat_status_label_ == nullptr) return;
    if (!content || strlen(content) == 0) return;

    // 停止旧的滚动状态，恢复 DataUpdateTask 对状态的更新
    lv_anim_delete(chat_status_label_, nullptr);
    SetShowingSystemInfo(false);

    // 统一成单行文本：换行替换为空格，再加固定前缀
    std::string line = "AI：";
    for (const char* p = content; *p != '\0'; ++p) {
        if (*p == '\n' || *p == '\r') {
            line += ' ';
        } else {
            line += *p;
        }
    }

    lv_label_set_long_mode(chat_status_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text(chat_status_label_, line.c_str());

    // 番茄钟页同步显示 AI 文案（该页仍为多行布局）
    if (pomo_chat_status_label_) {
        lv_label_set_long_mode(pomo_chat_status_label_, LV_LABEL_LONG_WRAP);
        lv_label_set_text(pomo_chat_status_label_, content);
    }
}

void CustomLcdDisplay::SetEmotion(const char* emotion) {
    DisplayLockGuard lock(this);
    
    // 1. 更新左侧文字（完整映射小智所有 21 种表情 + 额外状态）
    const char* text = "待命";
    if (strcmp(emotion, "neutral") == 0)         text = "待命";
    else if (strcmp(emotion, "happy") == 0)      text = "开心";
    else if (strcmp(emotion, "laughing") == 0)   text = "大笑";
    else if (strcmp(emotion, "funny") == 0)      text = "搞笑";
    else if (strcmp(emotion, "sad") == 0)        text = "难过";
    else if (strcmp(emotion, "angry") == 0)      text = "生气";
    else if (strcmp(emotion, "crying") == 0)     text = "哭泣";
    else if (strcmp(emotion, "loving") == 0)     text = "喜爱";
    else if (strcmp(emotion, "embarrassed") == 0) text = "害羞";
    else if (strcmp(emotion, "surprised") == 0)  text = "惊讶";
    else if (strcmp(emotion, "shocked") == 0)    text = "震惊";
    else if (strcmp(emotion, "thinking") == 0)   text = "思考";
    else if (strcmp(emotion, "winking") == 0)    text = "眨眼";
    else if (strcmp(emotion, "cool") == 0)       text = "耍酷";
    else if (strcmp(emotion, "relaxed") == 0)    text = "放松";
    else if (strcmp(emotion, "delicious") == 0)  text = "好吃";
    else if (strcmp(emotion, "kissy") == 0)      text = "亲亲";
    else if (strcmp(emotion, "confident") == 0)  text = "自信";
    else if (strcmp(emotion, "sleepy") == 0)     text = "犯困";
    else if (strcmp(emotion, "silly") == 0)      text = "调皮";
    else if (strcmp(emotion, "confused") == 0)   text = "困惑";
    // 额外状态
    else if (strcmp(emotion, "fear") == 0)       text = "害怕";
    else if (strcmp(emotion, "disgusted") == 0)  text = "嫌弃";
    else if (strcmp(emotion, "microchip_ai") == 0) text = "就绪";
    // 未知情绪也显示中文，不显示英文原文
    else                                         text = "待命";
    
    if (pomo_emotion_label_) {
        lv_label_set_text(pomo_emotion_label_, text);
    }
    
    // 2. 尝试加载小智自带的 emoji 图片（番茄钟页）
    if (current_theme_) {
        auto emoji_collection = static_cast<LvglTheme*>(current_theme_)->emoji_collection();
        auto image = emoji_collection ? emoji_collection->GetEmojiImage(emotion) : nullptr;
        bool has_image = (image && !image->IsGif());
        
        // 番茄钟页 emoji
        if (pomo_emotion_img_) {
            if (has_image) {
                lv_image_set_src(pomo_emotion_img_, image->image_dsc());
                lv_obj_remove_flag(pomo_emotion_img_, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(pomo_emotion_img_, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
}

void CustomLcdDisplay::SetStatus(const char* status) {
    if (!status) return;
    DisplayLockGuard lock(this);
    // 基类会把状态标签显示在左上角；隐藏占位控件并改到底部单行栏。
    if (notification_timer_) esp_timer_stop(notification_timer_);
    if (status_label_) lv_obj_add_flag(status_label_, LV_OBJ_FLAG_HIDDEN);
    if (notification_label_) lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
    if (!chat_status_label_ || status[0] == '\0') return;
    // 说话状态由对话文字占用底部栏，避免覆盖 AI 回复。
    if (Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking) return;
    SetShowingSystemInfo(false);
    lv_anim_delete(chat_status_label_, nullptr);
    lv_label_set_long_mode(chat_status_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    std::string line = "AI：";
    line += status;
    lv_label_set_text(chat_status_label_, line.c_str());
}

void CustomLcdDisplay::ShowNotification(const char* notification, int duration_ms) {
    (void)duration_ms;
    if (!notification) return;
    DisplayLockGuard lock(this);
    // 基类的通知标签也会出现在左上角；这里同样改到底部单行栏。
    if (notification_timer_) esp_timer_stop(notification_timer_);
    if (status_label_) lv_obj_add_flag(status_label_, LV_OBJ_FLAG_HIDDEN);
    if (notification_label_) lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
    if (!chat_status_label_ || notification[0] == '\0') return;
    SetShowingSystemInfo(false);
    lv_anim_delete(chat_status_label_, nullptr);
    lv_label_set_long_mode(chat_status_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    std::string line = "AI：";
    line += notification;
    lv_label_set_text(chat_status_label_, line.c_str());
}

void CustomLcdDisplay::ShowNotification(const std::string& notification, int duration_ms) {
    ShowNotification(notification.c_str(), duration_ms);
}

void CustomLcdDisplay::ClearChatMessages() {
    DisplayLockGuard lock(this);
    if (chat_status_label_) {
        lv_label_set_long_mode(chat_status_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_label_set_text(chat_status_label_, "AI：待命");
    }
    if (pomo_chat_status_label_) lv_label_set_text(pomo_chat_status_label_, "");
    // 表情不清除，保持常驻
}

// ===== 重写状态栏更新（禁用基类的 Font Awesome 文字更新）=====

void CustomLcdDisplay::UpdateStatusBar(bool update_all) {
    // 不调用基类实现！
    // 基类会尝试用 lv_label_set_text 更新 network_label_ 和 battery_label_，
    // 但那些是隐藏的占位标签。我们自己的图片图标由 DataUpdateTask 管理。
}

// ===== 重写主题切换 =====

void CustomLcdDisplay::SetTheme(Theme* theme) {
    // RLCD 是 1-bit 单色屏，只有黑白两色，不需要主题切换。
    // 基类的 SetTheme 会操作 container_、content_、top_bar_ 等控件，
    // 我们的天气站 UI 没有创建这些，直接跳过避免崩溃。
    
    // 但需要保存 theme 指针，SetEmotion 需要用它来加载 emoji 图片
    current_theme_ = theme;
    ESP_LOGI(TAG, "RLCD 单色屏，跳过主题切换（已保存 theme 指针）");
}

void CustomLcdDisplay::ApplyDisplayMode() {
    // 先隐藏所有页面
    if (weather_page_) lv_obj_add_flag(weather_page_, LV_OBJ_FLAG_HIDDEN);
    if (memos_page_) lv_obj_add_flag(memos_page_, LV_OBJ_FLAG_HIDDEN);
    if (weather_board_page_) lv_obj_add_flag(weather_board_page_, LV_OBJ_FLAG_HIDDEN);
    if (pomodoro_page_) lv_obj_add_flag(pomodoro_page_, LV_OBJ_FLAG_HIDDEN);

    // 显示当前页面
    switch (display_mode_) {
        case MODE_WEATHER:
            if (weather_page_) lv_obj_remove_flag(weather_page_, LV_OBJ_FLAG_HIDDEN);
            break;
        case MODE_MEMOS:
            if (memos_page_) lv_obj_remove_flag(memos_page_, LV_OBJ_FLAG_HIDDEN);
            break;
        case MODE_WEATHER_BOARD:
            if (weather_board_page_) lv_obj_remove_flag(weather_board_page_, LV_OBJ_FLAG_HIDDEN);
            break;
        case MODE_POMODORO:
            if (pomodoro_page_) lv_obj_remove_flag(pomodoro_page_, LV_OBJ_FLAG_HIDDEN);
            break;
    }

    // A scrolling label invalidates its area on every LVGL tick. RLCD refresh
    // sends the full screen over SPI, so keep the marquee active only while
    // the main screen is actually visible, and only for unfinished items that
    // were not truncated at the storage limit.
    for (int i = 0; i < kMemoCapacity; ++i) {
        const bool scroll = display_mode_ == MODE_WEATHER &&
                            memo_row_scroll_[i];
        const lv_label_long_mode_t todo_marquee_mode =
            scroll ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_CLIP;
        if (memo_row_text_[i]) {
            lv_label_set_long_mode(memo_row_text_[i], todo_marquee_mode);
        }
        if (memo_row_text_shadow_[i]) {
            lv_label_set_long_mode(memo_row_text_shadow_[i],
                                   todo_marquee_mode);
        }
    }
}

void CustomLcdDisplay::CycleDisplayMode(bool advance_memos_pages) {
    DisplayLockGuard lock(this);
    if (advance_memos_pages && display_mode_ == MODE_MEMOS &&
        memos_page_count_ > 1 && memos_page_index_ + 1 < memos_page_count_) {
        ++memos_page_index_;
        ShowMemosPageLocked();
        ESP_LOGI(TAG, "备忘录翻页: %lu/%lu",
                 static_cast<unsigned long>(memos_page_index_ + 1),
                 static_cast<unsigned long>(memos_page_count_));
        return;
    }

    // 四页循环：主界面 → 备忘录 → 天气看板 → 番茄钟 → 主界面
    switch (display_mode_) {
        case MODE_WEATHER:       display_mode_ = MODE_MEMOS; break;
        case MODE_MEMOS:         display_mode_ = MODE_WEATHER_BOARD; break;
        case MODE_WEATHER_BOARD: display_mode_ = MODE_POMODORO; break;
        case MODE_POMODORO:      display_mode_ = MODE_WEATHER; break;
    }
    ApplyDisplayMode();
    if (display_mode_ == MODE_MEMOS) {
        memos_page_index_ = 0;
        ShowMemosPageLocked();
        MemosManager::getInstance().requestRefreshIfDue();
    }
    const char* name = "未知";
    switch (display_mode_) {
        case MODE_WEATHER:       name = "主界面"; break;
        case MODE_MEMOS:         name = "备忘录"; break;
        case MODE_WEATHER_BOARD: name = "天气看板"; break;
        case MODE_POMODORO:      name = "番茄钟"; break;
    }
    ESP_LOGI(TAG, "页面切换: %s", name);
}

void CustomLcdDisplay::SwitchToWeatherPage() {
    DisplayLockGuard lock(this);
    if (display_mode_ != MODE_WEATHER) {
        display_mode_ = MODE_WEATHER;
        ApplyDisplayMode();
        ESP_LOGI(TAG, "自动切换到天气页");
    }
}

void CustomLcdDisplay::SwitchToMemosPage() {
    DisplayLockGuard lock(this);
    if (display_mode_ != MODE_MEMOS) {
        display_mode_ = MODE_MEMOS;
        ApplyDisplayMode();
        memos_page_index_ = 0;
        ShowMemosPageLocked();
        MemosManager::getInstance().requestRefreshIfDue();
        ESP_LOGI(TAG, "自动切换到备忘录页");
    }
}

void CustomLcdDisplay::SwitchToWeatherBoardPage() {
    DisplayLockGuard lock(this);
    if (display_mode_ != MODE_WEATHER_BOARD) {
        display_mode_ = MODE_WEATHER_BOARD;
        ApplyDisplayMode();
        RefreshWeatherBoardInternal();
        ESP_LOGI(TAG, "自动切换到天气看板");
    }
}

void CustomLcdDisplay::RefreshWeatherBoard() {
    DisplayLockGuard lock(this);
    RefreshWeatherBoardInternal();
}

// ===== 番茄钟页面方法 =====

void CustomLcdDisplay::SwitchToPomodoroPage() {
    DisplayLockGuard lock(this);
    if (display_mode_ != MODE_POMODORO) {
        display_mode_ = MODE_POMODORO;
        ApplyDisplayMode();
        ESP_LOGI(TAG, "自动切换到番茄钟页");
    }
}

void CustomLcdDisplay::UpdatePomodoroDisplay(const char* state_text, const char* countdown_text,
                                              int progress_permille, const char* info_text) {
    DisplayLockGuard lock(this);
    if (pomo_state_label_ && state_text) {
        lv_label_set_text(pomo_state_label_, state_text);
    }
    if (pomo_countdown_label_ && countdown_text) {
        lv_label_set_text(pomo_countdown_label_, countdown_text);
    }
    if (pomo_progress_bar_) {
        lv_bar_set_value(pomo_progress_bar_, progress_permille, LV_ANIM_OFF);
    }
    if (pomo_info_label_ && info_text) {
        lv_label_set_text(pomo_info_label_, info_text);
    }
}

// ===== 省电模式 =====

void CustomLcdDisplay::NotifyUserActivity() {
    last_activity_ms_ = xTaskGetTickCount() * portTICK_PERIOD_MS;
    if (power_saving_) {
        power_saving_ = false;
        ESP_LOGI(TAG, "用户活动检测到，退出省电模式");
    }
}
