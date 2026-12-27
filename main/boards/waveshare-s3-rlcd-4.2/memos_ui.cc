// 远端 Memos 只读备忘录页面
//
// 页面内容来自 MemosManager 的内存缓存，仅显示清理后的纯文本。
// 网络访问和认证都在 MemosManager 中完成，这里只负责 LVGL 展示。
// 最新一条优先完整显示；一屏放不下时按屏幕行高分页，剩余空间依次显示
// 后续条目。分页以整页高度滚动并补齐底部空白，避免相邻页重复文字。

#include "custom_lcd_display.h"
#include "managers/memos_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

LV_FONT_DECLARE(font_puhui_16_1);
LV_FONT_DECLARE(font_puhui_14_1);

namespace {

constexpr int kMemosContentTop = 56;
constexpr int kMemosContentBottomMargin = 8;
constexpr int kMemosSideMargin = 12;
constexpr int kMemosContentWidth = 400 - kMemosSideMargin * 2;

void SetBlackStyle(lv_obj_t* obj, const lv_font_t* font) {
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_black(), 0);
}

std::string FormatPublishedTime(const MemosManager::Item& item) {
    if (!item.has_created_time) return "发布时间未知";

    struct tm local_time = {};
    if (!localtime_r(&item.created_time, &local_time)) return "发布时间未知";

    // Local time fields are validated by the platform, but leave enough room
    // for the compiler's widest integer expansion of each format directive.
    char formatted[96] = {};
    std::snprintf(formatted, sizeof(formatted), "发布于 %04d-%02d-%02d %02d:%02d",
                  local_time.tm_year + 1900, local_time.tm_mon + 1,
                  local_time.tm_mday, local_time.tm_hour, local_time.tm_min);
    return formatted;
}

std::string BuildMemosDocument(const std::vector<MemosManager::Item>& items) {
    std::size_t total = 0;
    for (const MemosManager::Item& item : items) total += item.text.size() + 32;
    if (items.size() > 1) total += (items.size() - 1) * 2;

    std::string document;
    document.reserve(total);
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) document += "\n\n";
        document += FormatPublishedTime(items[i]);
        document += "\n";
        document += items[i].text;
    }
    return document;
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
    lv_obj_set_width(memos_status_label_, 250);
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

    memos_content_label_ = lv_label_create(memos_content_);
    SetBlackStyle(memos_content_label_, &font_puhui_16_1);
    lv_obj_set_pos(memos_content_label_, 0, 0);
    lv_obj_set_width(memos_content_label_, kMemosContentWidth);
    lv_obj_set_height(memos_content_label_, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(memos_content_label_, 0, 0);
    lv_label_set_long_mode(memos_content_label_, LV_LABEL_LONG_WRAP);
    lv_label_set_text(memos_content_label_, "");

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
        !memos_content_label_ || !memos_content_spacer_) {
        return;
    }

    memos_status_base_.clear();

    const bool has_items = !snapshot.items.empty();
    char status[64] = {};
    bool show_empty = false;

    auto format_updated = [&snapshot](char* out, std::size_t out_size) {
        if (snapshot.last_success >= 1700000000) {
            struct tm local_time = {};
            localtime_r(&snapshot.last_success, &local_time);
            std::snprintf(out, out_size, "更新于 %02d:%02d",
                          local_time.tm_hour, local_time.tm_min);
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

    if (!has_items) {
        memos_page_count_ = 0;
        memos_page_index_ = 0;
        lv_label_set_text(memos_content_label_, show_empty ? "暂无备忘录" : "");
        lv_obj_set_height(memos_content_spacer_, 0);
        lv_obj_update_layout(memos_content_);
        ShowMemosPageLocked();
        return;
    }

    const std::string document = BuildMemosDocument(snapshot.items);
    lv_label_set_text(memos_content_label_, document.c_str());
    lv_obj_update_layout(memos_content_label_);
    int content_height = lv_obj_get_height(memos_content_label_);
    if (content_height < 0) content_height = 0;

    const int page_height = static_cast<int>(memos_page_height_);
    const uint32_t pages =
        content_height == 0 ? 0
                            : static_cast<uint32_t>(
                                  (content_height + page_height - 1) / page_height);
    memos_page_count_ = pages;
    if (memos_page_count_ == 0) {
        memos_page_index_ = 0;
    } else if (memos_page_index_ >= memos_page_count_) {
        memos_page_index_ = memos_page_count_ - 1;
    }

    const int total_height =
        pages == 0 ? 0 : static_cast<int>(pages) * page_height;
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
