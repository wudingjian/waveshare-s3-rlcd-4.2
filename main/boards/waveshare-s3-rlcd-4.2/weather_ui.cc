// 主界面 —— 双行顶栏 + 待办列表 + 单行 AI
//
// 顶栏（64px 高）：左侧大时间跨两行；右侧第一行：日期 / 星期 / WiFi / 电池 / 百分比；
//                   右侧第二行：城市天气 / 设备温湿度。
// 横线 -> 待办事项 -> 横线 -> 单行 AI。
// 白底黑字、无框格；仅两条横线。

#include "custom_lcd_display.h"
#include <esp_log.h>

LV_FONT_DECLARE(alibaba_puhui_24);
LV_FONT_DECLARE(alibaba_black_64);
LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_14_1);

// 状态图标（白底黑图）
LV_IMAGE_DECLARE(ui_img_wifi);
LV_IMAGE_DECLARE(ui_img_wifi_low);
LV_IMAGE_DECLARE(ui_img_wifi_off);
LV_IMAGE_DECLARE(ui_img_battery_full);
LV_IMAGE_DECLARE(ui_img_battery_medium);
LV_IMAGE_DECLARE(ui_img_battery_low);
LV_IMAGE_DECLARE(ui_img_battery_charging);

static const char *TAG = "WeatherUI";

void CustomLcdDisplay::SetupWeatherUI() {
    DisplayLockGuard lock(this);

    lv_obj_t *root = lv_screen_active();
    lv_obj_set_style_bg_color(root, lv_color_black(), 0);
    weather_page_ = lv_obj_create(root);
    lv_obj_set_size(weather_page_, 400, 300);
    lv_obj_set_pos(weather_page_, 0, 0);
    lv_obj_set_style_bg_color(weather_page_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(weather_page_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(weather_page_, 0, 0);
    lv_obj_set_style_pad_all(weather_page_, 0, 0);
    lv_obj_set_style_radius(weather_page_, 0, 0);
    lv_obj_remove_flag(weather_page_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *screen = weather_page_;

    const lv_font_t *font_ai   = &font_puhui_16_1;
    const lv_font_t *font_sm   = &font_puhui_14_1;

    // ===== 顶栏（双行，高64px；左右成组、边缘对齐）=====
    const int top_bar_h = 64;
    lv_obj_t *top_bar = lv_obj_create(screen);
    lv_obj_set_pos(top_bar, 0, 0);
    lv_obj_set_size(top_bar, 400, top_bar_h);
    lv_obj_set_style_bg_opa(top_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top_bar, 0, 0);
    lv_obj_set_style_radius(top_bar, 0, 0);
    lv_obj_set_style_pad_all(top_bar, 0, 0);
    lv_obj_remove_flag(top_bar, LV_OBJ_FLAG_SCROLLABLE);

    // 左侧：大时间，垂直居中，跨顶栏两行高度
    time_label_ = lv_label_create(top_bar);
    lv_obj_set_style_text_font(time_label_, &alibaba_black_64, 0);
    lv_obj_set_style_text_color(time_label_, lv_color_black(), 0);
    lv_obj_set_style_text_letter_space(time_label_, 0, 0);
    lv_obj_align(time_label_, LV_ALIGN_LEFT_MID, 8, 0);
    lv_label_set_text(time_label_, "00:00");

    // 右侧两行共用相同的左右边界：x=194 到 x=392（右边距 8px）
    const int right_x = 194;
    const int right_w = 198;
    const int row1_y = 7;   // 24px 高 → 7..30
    const int row2_y = 39;  // 18px 高 → 39..56，上下留白对称

    // 第一行左侧组：日期 + 星期
    lv_obj_t *top_row1 = lv_obj_create(top_bar);
    lv_obj_set_pos(top_row1, right_x, row1_y);
    lv_obj_set_size(top_row1, right_w, 24);
    lv_obj_set_style_bg_opa(top_row1, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top_row1, 0, 0);
    lv_obj_set_style_radius(top_row1, 0, 0);
    lv_obj_set_style_pad_all(top_row1, 0, 0);
    lv_obj_remove_flag(top_row1, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(top_row1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row1, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *date_group = lv_obj_create(top_row1);
    lv_obj_set_size(date_group, LV_SIZE_CONTENT, 24);
    lv_obj_set_style_bg_opa(date_group, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(date_group, 0, 0);
    lv_obj_set_style_radius(date_group, 0, 0);
    lv_obj_set_style_pad_all(date_group, 0, 0);
    lv_obj_set_style_pad_column(date_group, 5, 0);
    lv_obj_remove_flag(date_group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(date_group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(date_group, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    date_num_label_ = lv_label_create(date_group);
    lv_obj_set_style_text_font(date_num_label_, font_sm, 0);
    lv_obj_set_style_text_color(date_num_label_, lv_color_black(), 0);
    lv_label_set_text(date_num_label_, "--月--日");

    day_label_ = lv_label_create(date_group);
    lv_obj_set_style_text_font(day_label_, font_sm, 0);
    lv_obj_set_style_text_color(day_label_, lv_color_black(), 0);
    lv_label_set_text(day_label_, "---");

    // 第一行右侧组：WiFi 图标 + 电池图标 + 百分比
    lv_obj_t *status_group = lv_obj_create(top_row1);
    // WiFi(24) + 间距(2) + 电池(24) + 间距(2) + 百分比(约36) = 约88px。
    // 固定分组宽度，避免嵌套 flex 在自动宽度阶段把图片算成 0px。
    lv_obj_set_size(status_group, 90, 24);
    lv_obj_set_style_bg_opa(status_group, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(status_group, 0, 0);
    lv_obj_set_style_radius(status_group, 0, 0);
    lv_obj_set_style_pad_all(status_group, 0, 0);
    lv_obj_set_style_pad_column(status_group, 2, 0);
    lv_obj_remove_flag(status_group, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(status_group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_group, LV_FLEX_ALIGN_END,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    wifi_icon_img_ = lv_image_create(status_group);
    lv_obj_set_size(wifi_icon_img_, 24, 24);
    lv_image_set_src(wifi_icon_img_, &ui_img_wifi_off);

    battery_icon_img_ = lv_image_create(status_group);
    lv_obj_set_size(battery_icon_img_, 24, 24);
    lv_image_set_src(battery_icon_img_, &ui_img_battery_full);

    battery_pct_label_ = lv_label_create(status_group);
    lv_obj_set_style_text_font(battery_pct_label_, font_sm, 0);
    lv_obj_set_style_text_color(battery_pct_label_, lv_color_black(), 0);
    lv_label_set_text(battery_pct_label_, "---%");

    // 第二行：左侧城市天气预报，右侧设备温湿度，左右边缘与上一行对齐
    lv_obj_t *top_row2 = lv_obj_create(top_bar);
    lv_obj_set_pos(top_row2, right_x, row2_y);
    lv_obj_set_size(top_row2, right_w, 18);
    lv_obj_set_style_bg_opa(top_row2, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top_row2, 0, 0);
    lv_obj_set_style_radius(top_row2, 0, 0);
    lv_obj_set_style_pad_all(top_row2, 0, 0);
    lv_obj_remove_flag(top_row2, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(top_row2, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_row2, LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    weather_label_ = lv_label_create(top_row2);
    lv_obj_set_style_text_font(weather_label_, font_sm, 0);
    lv_obj_set_style_text_color(weather_label_, lv_color_black(), 0);
    lv_label_set_text(weather_label_, "-- --°C");

    sensor_label_ = lv_label_create(top_row2);
    lv_obj_set_style_text_font(sensor_label_, font_sm, 0);
    lv_obj_set_style_text_color(sensor_label_, lv_color_black(), 0);
    lv_label_set_text(sensor_label_, "--.-°C --.-%");

    // ===== 顶栏下方横线 =====
    lv_obj_t *top_line = lv_obj_create(screen);
    lv_obj_set_pos(top_line, 8, top_bar_h);
    lv_obj_set_size(top_line, 384, 1);
    lv_obj_set_style_bg_color(top_line, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(top_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(top_line, 0, 0);
    lv_obj_set_style_radius(top_line, 0, 0);
    lv_obj_remove_flag(top_line, LV_OBJ_FLAG_SCROLLABLE);

    // ===== 待办事项 =====
    memo_title_label_ = lv_label_create(screen);
    lv_obj_set_style_text_font(memo_title_label_, font_ai, 0);
    lv_obj_set_style_text_color(memo_title_label_, lv_color_black(), 0);
    lv_obj_set_pos(memo_title_label_, 12, 68);
    lv_label_set_text(memo_title_label_, "待办事项");

    // 空列表提示
    memo_empty_label_ = lv_label_create(screen);
    lv_obj_set_style_text_font(memo_empty_label_, font_sm, 0);
    lv_obj_set_style_text_color(memo_empty_label_, lv_color_black(), 0);
    lv_obj_set_pos(memo_empty_label_, 12, 88);
    lv_obj_set_width(memo_empty_label_, 376);
    lv_label_set_text(memo_empty_label_, "暂无待办");
    lv_obj_add_flag(memo_empty_label_, LV_OBJ_FLAG_HIDDEN);

    // 勾选标记的三个点（相对于勾选线控件）
    static lv_point_precise_t memo_check_points[] = {
        {0, 4}, {2, 6}, {7, 1}
    };

    for (int i = 0; i < 10; ++i) {
        // 方框：所有待办项都显示，已完成项另叠加勾选线
        memo_row_box_[i] = lv_label_create(screen);
        lv_obj_set_style_text_font(memo_row_box_[i], font_sm, 0);
        lv_obj_set_style_text_color(memo_row_box_[i], lv_color_black(), 0);
        lv_obj_set_pos(memo_row_box_[i], 12, 88);
        lv_obj_set_width(memo_row_box_[i], 14);
        lv_obj_set_height(memo_row_box_[i], 18);
        lv_label_set_long_mode(memo_row_box_[i], LV_LABEL_LONG_CLIP);
        lv_label_set_text(memo_row_box_[i], "□");
        lv_obj_add_flag(memo_row_box_[i], LV_OBJ_FLAG_HIDDEN);

        // 勾选线只画在方框内部，未完成时隐藏
        memo_row_check_[i] = lv_line_create(screen);
        lv_obj_set_pos(memo_row_check_[i], 15, 93);
        lv_obj_set_size(memo_row_check_[i], 8, 8);
        lv_obj_set_style_pad_all(memo_row_check_[i], 0, 0);
        lv_obj_set_style_bg_opa(memo_row_check_[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(memo_row_check_[i], 0, 0);
        lv_obj_set_style_line_width(memo_row_check_[i], 2, 0);
        lv_obj_set_style_line_color(memo_row_check_[i], lv_color_black(), 0);
        lv_obj_set_style_line_opa(memo_row_check_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_line_rounded(memo_row_check_[i], true, 0);
        lv_obj_remove_flag(memo_row_check_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(memo_row_check_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_line_set_points(memo_row_check_[i], memo_check_points, 3);
        lv_obj_add_flag(memo_row_check_[i], LV_OBJ_FLAG_HIDDEN);

        // 优先级符号：！紧急 / ★重要；普通项不显示优先级符号
        memo_row_priority_[i] = lv_label_create(screen);
        lv_obj_set_style_text_font(memo_row_priority_[i], font_sm, 0);
        lv_obj_set_style_text_color(memo_row_priority_[i], lv_color_black(), 0);
        lv_obj_set_style_text_align(memo_row_priority_[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(memo_row_priority_[i], 27, 88);
        lv_obj_set_width(memo_row_priority_[i], 16);
        lv_obj_set_height(memo_row_priority_[i], 18);
        lv_label_set_long_mode(memo_row_priority_[i], LV_LABEL_LONG_CLIP);
        lv_label_set_text(memo_row_priority_[i], "");
        lv_obj_add_flag(memo_row_priority_[i], LV_OBJ_FLAG_HIDDEN);

        // 待办正文（已完成项在刷新时切换为斜体，重复项切换为粗体）
        memo_row_text_[i] = lv_label_create(screen);
        lv_obj_set_style_text_font(memo_row_text_[i], font_sm, 0);
        lv_obj_set_style_text_color(memo_row_text_[i], lv_color_black(), 0);
        lv_obj_set_style_text_align(memo_row_text_[i], LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(memo_row_text_[i], 44, 88);
        lv_obj_set_width(memo_row_text_[i], 344);
        lv_obj_set_height(memo_row_text_[i], 18);
        // Todo rows stay one line. Text that does not fit scrolls inside
        // the fixed-width label instead of being clipped.
        lv_label_set_long_mode(memo_row_text_[i], LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_label_set_text(memo_row_text_[i], "");
        lv_obj_add_flag(memo_row_text_[i], LV_OBJ_FLAG_HIDDEN);

        // 重复项的第二遍文字：右移 1px，形成仿粗体（不额外占用字库）
        memo_row_text_shadow_[i] = lv_label_create(screen);
        lv_obj_set_style_text_font(memo_row_text_shadow_[i], font_sm, 0);
        lv_obj_set_style_text_color(memo_row_text_shadow_[i], lv_color_black(), 0);
        lv_obj_set_style_text_align(memo_row_text_shadow_[i], LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_pos(memo_row_text_shadow_[i], 45, 88);
        lv_obj_set_width(memo_row_text_shadow_[i], 344);
        lv_obj_set_height(memo_row_text_shadow_[i], 18);
        lv_label_set_long_mode(memo_row_text_shadow_[i], LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_label_set_text(memo_row_text_shadow_[i], "");
        lv_obj_add_flag(memo_row_text_shadow_[i], LV_OBJ_FLAG_HIDDEN);

        // 已完成项的手工删除线（避免 1bpp 字体装饰不可见）
        memo_row_strike_[i] = lv_obj_create(screen);
        lv_obj_remove_style_all(memo_row_strike_[i]);
        lv_obj_set_style_bg_color(memo_row_strike_[i], lv_color_black(), 0);
        lv_obj_set_style_bg_opa(memo_row_strike_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(memo_row_strike_[i], 0, 0);
        lv_obj_set_style_radius(memo_row_strike_[i], 0, 0);
        lv_obj_set_size(memo_row_strike_[i], 1, 2);
        lv_obj_set_pos(memo_row_strike_[i], 44, 97);
        lv_obj_remove_flag(memo_row_strike_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(memo_row_strike_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(memo_row_strike_[i], LV_OBJ_FLAG_HIDDEN);
    }

    // ===== 待办与 AI 之间的第二条横线 =====
    lv_obj_t *bottom_line = lv_obj_create(screen);
    lv_obj_set_pos(bottom_line, 8, 270);
    lv_obj_set_size(bottom_line, 384, 1);
    lv_obj_set_style_bg_color(bottom_line, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bottom_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bottom_line, 0, 0);
    lv_obj_set_style_radius(bottom_line, 0, 0);
    lv_obj_remove_flag(bottom_line, LV_OBJ_FLAG_SCROLLABLE);

    // ===== 单行 AI 对话（高20px，长文本横向循环滚动）=====
    chat_status_label_ = lv_label_create(screen);
    lv_obj_set_style_text_font(chat_status_label_, font_ai, 0);
    lv_obj_set_style_text_color(chat_status_label_, lv_color_black(), 0);
    lv_obj_set_style_text_align(chat_status_label_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(chat_status_label_, 12, 274);
    lv_obj_set_width(chat_status_label_, 376);
    lv_obj_set_height(chat_status_label_, 20);
    lv_obj_set_style_text_line_space(chat_status_label_, 0, 0);
    lv_label_set_long_mode(chat_status_label_, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_label_set_text(chat_status_label_, "AI：待命");

    // 给基类创建隐藏的占位控件（防止基类方法空指针崩溃）
    // SetTheme / UpdateStatusBar 等方法会操作这些成员变量，
    // 必须给它们赋值合法的 LVGL 对象
    
    // container_ 是 SetTheme 必须操作的（设置背景图/颜色），
    // 创建一个隐藏的全屏容器
    container_ = lv_obj_create(screen);
    lv_obj_set_size(container_, 1, 1);
    lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);

    network_label_ = lv_label_create(screen);
    lv_label_set_text(network_label_, "");
    lv_obj_add_flag(network_label_, LV_OBJ_FLAG_HIDDEN);
    
    battery_label_ = lv_label_create(screen);
    lv_label_set_text(battery_label_, "");
    lv_obj_add_flag(battery_label_, LV_OBJ_FLAG_HIDDEN);
    
    status_label_ = lv_label_create(screen);
    lv_label_set_text(status_label_, "");
    lv_obj_add_flag(status_label_, LV_OBJ_FLAG_HIDDEN);

    notification_label_ = lv_label_create(screen);
    lv_label_set_text(notification_label_, "");
    lv_obj_add_flag(notification_label_, LV_OBJ_FLAG_HIDDEN);
    
    mute_label_ = lv_label_create(screen);
    lv_label_set_text(mute_label_, "");
    lv_obj_add_flag(mute_label_, LV_OBJ_FLAG_HIDDEN);
    
    low_battery_popup_ = lv_obj_create(screen);
    lv_obj_set_scrollbar_mode(low_battery_popup_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_size(low_battery_popup_, 320, 42);
    lv_obj_align(low_battery_popup_, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(low_battery_popup_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(low_battery_popup_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(low_battery_popup_, 2, 0);
    lv_obj_set_style_border_color(low_battery_popup_, lv_color_black(), 0);
    lv_obj_set_style_radius(low_battery_popup_, 12, 0);
    lv_obj_set_style_pad_all(low_battery_popup_, 6, 0);
    lv_obj_remove_flag(low_battery_popup_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(low_battery_popup_, LV_OBJ_FLAG_HIDDEN);
    low_battery_label_ = lv_label_create(low_battery_popup_);
    lv_obj_set_style_text_font(low_battery_label_, font_ai, 0);
    lv_obj_set_style_text_color(low_battery_label_, lv_color_black(), 0);
    lv_obj_set_style_text_align(low_battery_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(low_battery_label_, 300);
    lv_obj_center(low_battery_label_);
    lv_label_set_text(low_battery_label_, "电量低，请尽快充电");
    
    // emoji 相关（SetEmotion 基类方法会用到）
    emoji_label_ = lv_label_create(screen);
    lv_label_set_text(emoji_label_, "");
    lv_obj_add_flag(emoji_label_, LV_OBJ_FLAG_HIDDEN);
    
    emoji_image_ = lv_img_create(screen);
    lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);

    // chat_message_label_ 指向我们的 AI 状态标签（让基类方法能更新它）
    chat_message_label_ = chat_status_label_;

    ESP_LOGI(TAG, "天气站 UI 创建完成");
}
