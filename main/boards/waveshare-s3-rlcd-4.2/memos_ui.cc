// 远端 Memos 只读备忘录页面
//
// 页面内容来自 MemosManager 的内存缓存，仅显示清理后的纯文本。
// 网络访问和认证都在 MemosManager 中完成，这里只负责 LVGL 展示。
// 最多显示最近 3 条；每条放在独立的虚线框内，框间保留一个空行。最新一条
// 优先完整显示，一屏放不下时按屏幕行高分页并补齐底部空白，避免重复文字。
// 所有时间固定按北京时间（UTC+8）展示，不依赖设备当前时区设置。

#include "custom_lcd_display.h"
#include "managers/memos_manager.h"
#include "managers/memos_clock.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_14_1);

namespace {

constexpr int kMemosContentTop = 56;
constexpr int kMemosContentBottomMargin = 8;
constexpr int kMemosSideMargin = 12;
constexpr int kMemosContentWidth = 400 - kMemosSideMargin * 2;
constexpr int kMemosCardSidePadding = 6;
constexpr int kMemosCardLabelWidth =
    kMemosContentWidth - kMemosCardSidePadding * 2;
constexpr int kMemosVisibleCount = 3;

void SetBlackStyle(lv_obj_t* obj, const lv_font_t* font) {
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_black(), 0);
}

// Draw a 1-pixel dashed outline inside the card rectangle. The drawn lines
// are decorative and do not interfere with the label's wrapped text.
void DrawDashedMemoFrame(lv_event_t* event) {
    lv_obj_t* card = lv_event_get_target_obj(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    if (!card || !layer) return;

    lv_area_t coords;
    lv_obj_get_coords(card, &coords);

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.base.layer = layer;
    line.color = lv_color_black();
    line.width = 1;
    line.dash_width = 4;
    line.dash_gap = 3;
    line.opa = LV_OPA_COVER;

    auto draw_side = [&](lv_coord_t x1, lv_coord_t y1,
                         lv_coord_t x2, lv_coord_t y2) {
        line.p1.x = x1;
        line.p1.y = y1;
        line.p2.x = x2;
        line.p2.y = y2;
        lv_draw_line(layer, &line);
    };
    draw_side(coords.x1, coords.y1, coords.x2, coords.y1);
    draw_side(coords.x2, coords.y1, coords.x2, coords.y2);
    draw_side(coords.x2, coords.y2, coords.x1, coords.y2);
    draw_side(coords.x1, coords.y2, coords.x1, coords.y1);
}

std::string FormatPublishedTime(const MemosManager::Item& item) {
    if (!item.has_created_time) return "时间未知";

    struct tm beijing = {};
    if (!memos_clock::ToBeijingTime(item.created_time, &beijing)) {
        return "时间未知";
    }

    // Local time fields are validated by the platform, but leave enough room
    // for the compiler's widest integer expansion of each format directive.
    char formatted[96] = {};
    std::snprintf(formatted, sizeof(formatted), "%04d-%02d-%02d %02d:%02d",
                  beijing.tm_year + 1900, beijing.tm_mon + 1,
                  beijing.tm_mday, beijing.tm_hour, beijing.tm_min);
    return formatted;
}

}  // namespace

void CustomLcdDisplay::SetupMemosUI() {
    DisplayLockGuard lock(this);

    lv_obj_t* root = lv_screen_active();
    memos_page_ = lv_obj_create(root);
    lv_obj_set_size(memos_page_, 400, 300);
    lv_obj_set_pos(memos_page_, 0, 0);
    lv_obj_set_style_bg_color(memos_page_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(memos_page_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(memos_page_, 0, 0);
    lv_obj_set_style_pad_all(memos_page_, 0, 0);
    lv_obj_set_style_radius(memos_page_, 0, 0);
    lv_obj_remove_flag(memos_page_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(memos_page_, LV_OBJ_FLAG_HIDDEN);

    memos_title_label_ = lv_label_create(memos_page_);
    SetBlackStyle(memos_title_label_, &font_puhui_16_1);
    lv_obj_set_pos(memos_title_label_, 12, 12);
    lv_label_set_text(memos_title_label_, "备忘录");

    memos_status_label_ = lv_label_create(memos_page_);
    SetBlackStyle(memos_status_label_, &font_puhui_14_1);
    lv_obj_set_width(memos_status_label_, 300);
    lv_obj_set_style_text_align(memos_status_label_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(memos_status_label_, LV_LABEL_LONG_DOT);
    lv_obj_align(memos_status_label_, LV_ALIGN_TOP_RIGHT, -12, 15);
    lv_label_set_text(memos_status_label_, "加载中...");
    memos_status_base_ = "加载中...";

    lv_obj_t* rule = lv_obj_create(memos_page_);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 8, 46);
    lv_obj_set_size(rule, 384, 1);
    lv_obj_set_style_bg_color(rule, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(rule, 0, 0);
    lv_obj_set_style_radius(rule, 0, 0);
    lv_obj_remove_flag(rule, LV_OBJ_FLAG_SCROLLABLE);

    const int line_height = lv_font_get_line_height(&font_puhui_16_1);
    const int available_height =
        300 - kMemosContentTop - kMemosContentBottomMargin;
    int visible_lines = line_height > 0 ? available_height / line_height : 1;
    if (visible_lines < 1) visible_lines = 1;
    memos_page_height_ =
        static_cast<uint32_t>(visible_lines * line_height);

    memos_content_ = lv_obj_create(memos_page_);
    lv_obj_set_pos(memos_content_, kMemosSideMargin, kMemosContentTop);
    lv_obj_set_size(memos_content_, kMemosContentWidth,
                    static_cast<int>(memos_page_height_));
    lv_obj_set_style_bg_opa(memos_content_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(memos_content_, 0, 0);
    lv_obj_set_style_pad_all(memos_content_, 0, 0);
    lv_obj_set_style_radius(memos_content_, 0, 0);
    lv_obj_set_style_shadow_width(memos_content_, 0, 0);
    lv_obj_add_flag(memos_content_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(memos_content_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(memos_content_, LV_SCROLLBAR_MODE_OFF);

    memos_empty_label_ = lv_label_create(memos_content_);
    SetBlackStyle(memos_empty_label_, &font_puhui_16_1);
    lv_obj_set_pos(memos_empty_label_, 0, 0);
    lv_obj_set_width(memos_empty_label_, kMemosContentWidth);
    lv_obj_set_height(memos_empty_label_, LV_SIZE_CONTENT);
    lv_label_set_text(memos_empty_label_, "暂无备忘录");
    lv_obj_add_flag(memos_empty_label_, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < kMemosCardCount; ++i) {
        memos_card_[i] = lv_obj_create(memos_content_);
        lv_obj_set_pos(memos_card_[i], 0, 0);
        lv_obj_set_size(memos_card_[i], kMemosContentWidth, 0);
        lv_obj_set_style_bg_opa(memos_card_[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(memos_card_[i], 0, 0);
        lv_obj_set_style_pad_all(memos_card_[i], 0, 0);
        lv_obj_set_style_radius(memos_card_[i], 0, 0);
        lv_obj_set_style_shadow_width(memos_card_[i], 0, 0);
        lv_obj_remove_flag(memos_card_[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(memos_card_[i], DrawDashedMemoFrame,
                            LV_EVENT_DRAW_MAIN_END, nullptr);

        memos_card_label_[i] = lv_label_create(memos_card_[i]);
        SetBlackStyle(memos_card_label_[i], &font_puhui_16_1);
        // Keep text on the same vertical line grid as the page height. The
        // outer frame uses the line box itself, so scrolling by whole lines
        // can never cut through half a glyph.
        lv_obj_set_pos(memos_card_label_[i], kMemosCardSidePadding, 0);
        lv_obj_set_width(memos_card_label_[i], kMemosCardLabelWidth);
        lv_obj_set_height(memos_card_label_[i], LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(memos_card_label_[i], 0, 0);
        lv_label_set_long_mode(memos_card_label_[i], LV_LABEL_LONG_WRAP);
        lv_label_set_text(memos_card_label_[i], "");
        lv_obj_add_flag(memos_card_label_[i], LV_OBJ_FLAG_HIDDEN);
    }

    // A transparent spacer lets the last scroll page contain its real
    // remainder without forcing the previous page to repeat lines.
    memos_content_spacer_ = lv_obj_create(memos_content_);
    lv_obj_remove_style_all(memos_content_spacer_);
    lv_obj_set_pos(memos_content_spacer_, 0, 0);
    lv_obj_set_size(memos_content_spacer_, 1, 0);
    lv_obj_remove_flag(memos_content_spacer_, LV_OBJ_FLAG_SCROLLABLE);
}

void CustomLcdDisplay::UpdateMemosStatusLocked() {
    if (!memos_status_label_) return;

    char status[112] = {};
    if (memos_page_count_ > 1) {
        std::snprintf(status, sizeof(status), "%lu/%lu · %s",
                      static_cast<unsigned long>(memos_page_index_ + 1),
                      static_cast<unsigned long>(memos_page_count_),
                      memos_status_base_.c_str());
    } else {
        std::snprintf(status, sizeof(status), "%s", memos_status_base_.c_str());
    }
    lv_label_set_text(memos_status_label_, status);
}

void CustomLcdDisplay::ShowMemosPageLocked() {
    if (!memos_content_) return;

    if (memos_page_count_ == 0) {
        memos_page_index_ = 0;
        lv_obj_scroll_to_y(memos_content_, 0, LV_ANIM_OFF);
        UpdateMemosStatusLocked();
        return;
    }

    if (memos_page_index_ >= memos_page_count_) {
        memos_page_index_ = memos_page_count_ - 1;
    }
    lv_obj_scroll_to_y(
        memos_content_,
        static_cast<lv_coord_t>(memos_page_index_ * memos_page_height_),
        LV_ANIM_OFF);
    UpdateMemosStatusLocked();
}

void CustomLcdDisplay::RefreshMemosDisplay() {
    const MemosManager::Snapshot snapshot = MemosManager::getInstance().getSnapshot();
    DisplayLockGuard lock(this);

    if (!memos_page_ || !memos_status_label_ || !memos_content_ ||
        !memos_content_spacer_ || !memos_empty_label_ || !memos_card_[0] ||
        !memos_card_label_[0]) {
        return;
    }

    memos_status_base_.clear();

    const std::size_t visible_count =
        std::min<std::size_t>(snapshot.items.size(), kMemosVisibleCount);
    const bool has_items = visible_count > 0;
    char status[64] = {};
    bool show_empty = false;

    // The title time is the last successful refresh in Beijing time, never
    // the last attempt or the device's local timezone rendering.
    auto format_updated = [&snapshot](char* out, std::size_t out_size) {
        time_t shown_success = snapshot.last_success;
        if (snapshot.last_success_uptime_ms != 0 &&
            snapshot.last_success >= 1700000000) {
            const uint32_t now_uptime_ms = static_cast<uint32_t>(
                xTaskGetTickCount() * portTICK_PERIOD_MS);
            const time_t corrected = memos_clock::RefreshEpochAt(
                time(nullptr), snapshot.last_success_uptime_ms,
                now_uptime_ms);
            if (corrected >= 1700000000) shown_success = corrected;
        }
        struct tm beijing = {};
        if (shown_success >= 1700000000 &&
            memos_clock::ToBeijingTime(shown_success, &beijing)) {
            std::snprintf(out, out_size, "更新于 %02d:%02d",
                          beijing.tm_hour, beijing.tm_min);
        } else {
            std::snprintf(out, out_size, "已更新");
        }
    };

    using State = MemosManager::State;
    switch (snapshot.state) {
        case State::NOT_CONFIGURED:
            std::snprintf(status, sizeof(status), "未配置 Token");
            break;
        case State::LOADING:
            std::snprintf(status, sizeof(status), "%s", has_items ? "同步中..." : "加载中...");
            break;
        case State::OK:
            format_updated(status, sizeof(status));
            break;
        case State::EMPTY:
            format_updated(status, sizeof(status));
            show_empty = true;
            break;
        case State::AUTH_ERROR:
            std::snprintf(status, sizeof(status), "Token 无效");
            break;
        case State::NETWORK_ERROR:
            std::snprintf(status, sizeof(status), "%s", has_items ? "更新失败" : "网络错误");
            break;
        case State::SERVER_ERROR:
            std::snprintf(status, sizeof(status), "%s", has_items ? "更新失败" : "服务器错误");
            break;
        case State::PARSE_ERROR:
            std::snprintf(status, sizeof(status), "%s", has_items ? "更新失败" : "数据错误");
            break;
        case State::RESPONSE_TOO_LARGE:
            std::snprintf(status, sizeof(status), "%s", has_items ? "更新失败" : "响应过大");
            break;
    }
    memos_status_base_ = status;

    for (int i = 0; i < kMemosCardCount; ++i) {
        if (memos_card_[i]) lv_obj_add_flag(memos_card_[i], LV_OBJ_FLAG_HIDDEN);
        if (memos_card_label_[i]) {
            lv_label_set_text(memos_card_label_[i], "");
            lv_obj_add_flag(memos_card_label_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_add_flag(memos_empty_label_, LV_OBJ_FLAG_HIDDEN);

    if (!has_items) {
        memos_page_count_ = 0;
        memos_page_index_ = 0;
        if (show_empty) {
            lv_obj_remove_flag(memos_empty_label_, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_set_height(memos_content_spacer_, 0);
        lv_obj_update_layout(memos_content_);
        ShowMemosPageLocked();
        return;
    }

    const int line_height = lv_font_get_line_height(&font_puhui_16_1);
    int content_height = 0;
    for (std::size_t i = 0; i < visible_count; ++i) {
        const MemosManager::Item& item = snapshot.items[i];

        const std::string time_text = FormatPublishedTime(item);
        const std::string card_text = time_text + "\n" + item.text;

        lv_obj_remove_flag(memos_card_[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(memos_card_label_[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(memos_card_[i], 0, content_height);
        lv_obj_set_size(memos_card_[i], kMemosContentWidth, 1);
        lv_label_set_text(memos_card_label_[i], card_text.c_str());
        lv_obj_update_layout(memos_card_label_[i]);
        int label_height = lv_obj_get_height(memos_card_label_[i]);
        if (label_height < 0) label_height = 0;
        const int line_count =
            line_height > 0
                ? (label_height + line_height - 1) / line_height
                : 1;
        const int card_height = std::max(1, line_count) * line_height;
        lv_obj_set_height(memos_card_[i],
                          static_cast<lv_coord_t>(card_height));
        content_height += card_height;
        if (i + 1 < visible_count) content_height += line_height;
    }

    memos_page_count_ =
        content_height == 0
            ? 0
            : static_cast<uint32_t>(
                  (content_height + static_cast<int>(memos_page_height_) - 1) /
                  static_cast<int>(memos_page_height_));
    if (memos_page_count_ == 0) {
        memos_page_index_ = 0;
    } else if (memos_page_index_ >= memos_page_count_) {
        memos_page_index_ = memos_page_count_ - 1;
    }

    const int total_height =
        memos_page_count_ == 0
            ? 0
            : static_cast<int>(memos_page_count_) *
                  static_cast<int>(memos_page_height_);
    const int spacer_height = total_height > content_height
                                  ? total_height - content_height
                                  : 0;
    lv_obj_set_pos(memos_content_spacer_, 0,
                   static_cast<lv_coord_t>(content_height));
    lv_obj_set_height(memos_content_spacer_,
                      static_cast<lv_coord_t>(spacer_height));
    lv_obj_update_layout(memos_content_);
    ShowMemosPageLocked();
}
