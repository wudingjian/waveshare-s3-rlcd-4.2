// 备忘录共享规则：时间/日期解析、重复提醒判断、显示格式与 NVS 访问保护。
#pragma once

#include <cJSON.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>

namespace memo {

// MCP 工具、提醒任务和界面刷新可能同时读写 NVS 中的 items。
// 使用递归锁，保证同一任务里的 Read->Write 操作不会被其他任务插入覆盖。
inline std::recursive_mutex& Mutex() {
    static std::recursive_mutex mutex;
    return mutex;
}

inline std::string Trim(std::string value) {
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return value.substr(begin, end - begin);
}

inline std::string LowerAscii(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

inline std::string GetString(cJSON* item, const char* key) {
    if (!item) return "";
    cJSON* value = cJSON_GetObjectItem(item, key);
    if (value && cJSON_IsString(value) && value->valuestring) return value->valuestring;
    return "";
}

inline int GetInt(cJSON* item, const char* key, int fallback = 0) {
    if (!item) return fallback;
    cJSON* value = cJSON_GetObjectItem(item, key);
    if (value && cJSON_IsNumber(value)) return value->valueint;
    return fallback;
}

inline bool IsDone(cJSON* item) {
    if (!item) return false;
    cJSON* done = cJSON_GetObjectItem(item, "done");
    if (done) {
        if (cJSON_IsBool(done)) return cJSON_IsTrue(done);
        if (cJSON_IsNumber(done)) return done->valuedouble != 0;
        if (cJSON_IsString(done) && done->valuestring) {
            const std::string value = done->valuestring;
            return value == "true" || value == "1";
        }
        return false;
    }
    // 兼容只写入完成日期、没有 done 字段的旧数据。
    cJSON* done_at = cJSON_GetObjectItem(item, "done_at");
    return cJSON_IsString(done_at) && done_at->valuestring && done_at->valuestring[0] != '\0';
}

inline bool IsValidTime(const std::string& time_str) {
    if (time_str.empty()) return true;
    if (time_str.size() != 5 || time_str[2] != ':') return false;
    for (int i : {0, 1, 3, 4}) {
        if (time_str[i] < '0' || time_str[i] > '9') return false;
    }
    const int hour = (time_str[0] - '0') * 10 + (time_str[1] - '0');
    const int minute = (time_str[3] - '0') * 10 + (time_str[4] - '0');
    return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

inline std::string DateString(const struct tm& value) {
    char buf[16] = {};
    strftime(buf, sizeof(buf), "%Y-%m-%d", &value);
    return buf;
}

inline std::string TimeString(const struct tm& value) {
    char buf[8] = {};
    snprintf(buf, sizeof(buf), "%02d:%02d", value.tm_hour, value.tm_min);
    return buf;
}

inline std::string TodayString() {
    time_t now = time(nullptr);
    struct tm value = {};
    localtime_r(&now, &value);
    return DateString(value);
}

inline bool MakeDate(int year, int month, int day, struct tm& out) {
    if (year < 2000 || year > 2100 || month < 1 || month > 12 || day < 1 || day > 31) {
        return false;
    }
    struct tm value = {};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = 12;
    value.tm_isdst = -1;
    time_t epoch = mktime(&value);
    if (epoch <= 0) return false;
    struct tm checked = {};
    localtime_r(&epoch, &checked);
    if (checked.tm_year != year - 1900 || checked.tm_mon != month - 1 ||
        checked.tm_mday != day) {
        return false;
    }
    out = checked;
    return true;
}

inline bool IsValidDate(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (int i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (date[i] < '0' || date[i] > '9') return false;
    }
    int year = atoi(date.substr(0, 4).c_str());
    int month = atoi(date.substr(5, 2).c_str());
    int day = atoi(date.substr(8, 2).c_str());
    struct tm value = {};
    return MakeDate(year, month, day, value);
}

inline bool ShiftDays(const struct tm& base, int days, struct tm& out) {
    struct tm value = base;
    value.tm_mday += days;
    value.tm_hour = 12;
    value.tm_min = 0;
    value.tm_sec = 0;
    value.tm_isdst = -1;
    time_t epoch = mktime(&value);
    if (epoch <= 0) return false;
    localtime_r(&epoch, &out);
    return true;
}

inline int WeekdayMon1(const struct tm& value) {
    return value.tm_wday == 0 ? 7 : value.tm_wday;
}

inline int WeekdayMon1(const std::string& date) {
    if (!IsValidDate(date)) return 0;
    int year = atoi(date.substr(0, 4).c_str());
    int month = atoi(date.substr(5, 2).c_str());
    int day = atoi(date.substr(8, 2).c_str());
    struct tm value = {};
    if (!MakeDate(year, month, day, value)) return 0;
    return WeekdayMon1(value);
}

inline std::string WeekdayName(int weekday_mon1) {
    static const char* names[] = {"", "一", "二", "三", "四", "五", "六", "日"};
    if (weekday_mon1 < 1 || weekday_mon1 > 7) return "";
    return names[weekday_mon1];
}

// 返回规范化后的重复规则：空、daily、weekly、workday。失败返回 false。
inline bool ParseRepeat(const std::string& raw, std::string& canonical) {
    std::string value = LowerAscii(Trim(raw));
    if (value.empty() || value == "none" || value == "once" || value == "single" ||
        value == "不重复" || value == "单次") {
        canonical.clear();
        return true;
    }
    if (value == "daily" || value == "每天" || value == "每日" || value == "everyday") {
        canonical = "daily";
        return true;
    }
    if (value == "weekly" || value == "每周" || value == "每星期" || value == "每礼拜") {
        canonical = "weekly";
        return true;
    }
    if (value == "workday" || value == "workdays" || value == "weekday" ||
        value == "weekdays" || value == "工作日" || value == "每个工作日") {
        canonical = "workday";
        return true;
    }
    canonical.clear();
    return false;
}

inline int ParseWeekdayChar(const std::string& text, size_t& consumed) {
    if (text.empty()) return 0;
    static const char* names[] = {"", "一", "二", "三", "四", "五", "六", "日"};
    for (int i = 1; i <= 7; ++i) {
        if (text.rfind(names[i], 0) == 0) {
            consumed = strlen(names[i]);
            return i;
        }
    }
    if (text.rfind("天", 0) == 0) {
        consumed = strlen("天");
        return 7;
    }
    if (text[0] >= '1' && text[0] <= '7') {
        consumed = 1;
        return text[0] - '0';
    }
    return 0;
}

// 支持 YYYY-MM-DD、今天/明天/后天/大后天、N天后、N周后、
// 周X/星期X/礼拜X（可带本周/下周/下下周）、M月D日/号、YYYY年M月D日。
inline bool NormalizeDateExpression(const std::string& raw,
                                    const struct tm& now,
                                    std::string& out) {
    const std::string value = Trim(raw);
    out.clear();
    if (value.empty()) return true;
    if (IsValidDate(value)) {
        out = value;
        return true;
    }

    const std::string today = DateString(now);
    if (value == "今天" || value == "今日" || value == "today") {
        out = today;
        return true;
    }
    if (value == "明天" || value == "明日" || value == "tomorrow") {
        struct tm shifted = {};
        if (!ShiftDays(now, 1, shifted)) return false;
        out = DateString(shifted);
        return true;
    }
    if (value == "后天") {
        struct tm shifted = {};
        if (!ShiftDays(now, 2, shifted)) return false;
        out = DateString(shifted);
        return true;
    }
    if (value == "大后天") {
        struct tm shifted = {};
        if (!ShiftDays(now, 3, shifted)) return false;
        out = DateString(shifted);
        return true;
    }

    int days = 0;
    int consumed = 0;
    if (sscanf(value.c_str(), "%d天后%n", &days, &consumed) == 1 &&
        consumed == static_cast<int>(value.size()) && days >= 0 && days <= 3660) {
        struct tm shifted = {};
        if (!ShiftDays(now, days, shifted)) return false;
        out = DateString(shifted);
        return true;
    }
    if (sscanf(value.c_str(), "%d周后%n", &days, &consumed) == 1 &&
        consumed == static_cast<int>(value.size()) && days >= 0 && days <= 520) {
        struct tm shifted = {};
        if (!ShiftDays(now, days * 7, shifted)) return false;
        out = DateString(shifted);
        return true;
    }

    int year = 0, month = 0, day = 0;
    if ((sscanf(value.c_str(), "%d年%d月%d日%n", &year, &month, &day, &consumed) == 3 ||
         sscanf(value.c_str(), "%d年%d月%d号%n", &year, &month, &day, &consumed) == 3) &&
        consumed == static_cast<int>(value.size())) {
        struct tm parsed = {};
        if (!MakeDate(year, month, day, parsed)) return false;
        out = DateString(parsed);
        return true;
    }

    int month_only = 0, day_only = 0;
    if ((sscanf(value.c_str(), "%d月%d日%n", &month_only, &day_only, &consumed) == 2 ||
         sscanf(value.c_str(), "%d月%d号%n", &month_only, &day_only, &consumed) == 2) &&
        consumed == static_cast<int>(value.size())) {
        int candidate_year = now.tm_year + 1900;
        struct tm candidate = {};
        if (!MakeDate(candidate_year, month_only, day_only, candidate)) return false;
        if (DateString(candidate) < today) {
            if (!MakeDate(candidate_year + 1, month_only, day_only, candidate)) return false;
        }
        out = DateString(candidate);
        return true;
    }

    static const char* tokens[] = {"星期", "礼拜", "周"};
    for (const char* token : tokens) {
        const size_t pos = value.find(token);
        if (pos == std::string::npos) continue;
        const std::string prefix = Trim(value.substr(0, pos));
        const std::string rest = value.substr(pos + strlen(token));
        size_t weekday_len = 0;
        const int weekday = ParseWeekdayChar(rest, weekday_len);
        if (weekday < 1 || weekday > 7 || weekday_len != rest.size()) return false;
        int week_offset = 0;
        bool explicit_week = false;
        if (prefix.empty()) {
            week_offset = 0;
        } else if (prefix == "本" || prefix == "这" || prefix == "这个") {
            week_offset = 0;
            explicit_week = true;
        } else if (prefix == "下" || prefix == "下个") {
            week_offset = 7;
            explicit_week = true;
        } else if (prefix == "下下") {
            week_offset = 14;
            explicit_week = true;
        } else {
            return false;
        }
        struct tm monday = {};
        if (!ShiftDays(now, -(WeekdayMon1(now) - 1), monday)) return false;
        struct tm candidate = {};
        if (!ShiftDays(monday, week_offset + weekday - 1, candidate)) return false;
        if ((!explicit_week || week_offset == 0) && DateString(candidate) < today) {
            if (!ShiftDays(candidate, 7, candidate)) return false;
        }
        out = DateString(candidate);
        return true;
    }

    return false;
}

inline std::string NextDateForTime(const std::string& time_str, const struct tm& now) {
    struct tm shifted = {};
    if (!ShiftDays(now, 1, shifted)) return "";
    const std::string current = TimeString(now);
    if (time_str > current) return DateString(now);
    return DateString(shifted);
}

inline bool IsExpiredCompleted(cJSON* item, const std::string& today) {
    if (!IsDone(item)) return false;
    cJSON* done_at = cJSON_GetObjectItem(item, "done_at");
    if (!done_at || !cJSON_IsString(done_at) || !done_at->valuestring) return false;
    const std::string completed = done_at->valuestring;
    if (!IsValidDate(completed)) return false;
    // 时钟未同步时写入的 1970 日期不能当作“昨天”清理。
    if (completed.substr(0, 4) < "2024" || today.size() != 10 || today.substr(0, 4) < "2024") {
        return false;
    }
    return completed < today;
}

inline std::string DescribeSchedule(cJSON* item) {
    if (!item) return "";
    const std::string time_str = GetString(item, "t");
    const std::string date_str = GetString(item, "d");
    std::string repeat_raw;
    ParseRepeat(GetString(item, "r"), repeat_raw);
    const std::string repeat = repeat_raw;
    std::string label;
    if (!repeat.empty()) {
        if (repeat == "daily") {
            label = "每日";
        } else if (repeat == "workday") {
            label = "工作日";
        } else if (repeat == "weekly") {
            int weekday = GetInt(item, "w", 0);
            if ((weekday < 1 || weekday > 7) && !date_str.empty()) {
                weekday = WeekdayMon1(date_str);
            }
            label = "每周" + WeekdayName(weekday);
        }
        if (!time_str.empty()) {
            if (!label.empty()) label += " ";
            label += time_str;
        }
        return label;
    }
    if (!date_str.empty()) label = date_str;
    if (!time_str.empty()) {
        if (!label.empty()) label += " ";
        label += time_str;
    }
    return label;
}

inline const char* PrioritySymbol(int priority) {
    if (priority >= 2) {
        return "！";
    }
    if (priority == 1) {
        return "★";
    }
    return "";
}

inline bool IsRepeating(cJSON* item) {
    std::string repeat;
    return ParseRepeat(GetString(item, "r"), repeat) && !repeat.empty();
}

inline std::string MemoContentText(cJSON* item) {
    const std::string content = GetString(item, "c");
    const std::string schedule = DescribeSchedule(item);
    if (IsRepeating(item)) {
        return schedule.empty() ? content : content + "（" + schedule + "）";
    }
    return schedule.empty() ? content : schedule + " " + content;
}

inline std::string UiMemoContentText(cJSON* item, const std::string& today) {
    if (!item) return "";
    const std::string content = GetString(item, "c");
    const std::string time_str = GetString(item, "t");
    const std::string date_str = GetString(item, "d");
    if (IsRepeating(item)) {
        std::string result = content;
        const std::string schedule = DescribeSchedule(item);
        if (!schedule.empty()) {
            result += "（" + schedule + "）";
        }
        if (!date_str.empty() && date_str != today) {
            result = date_str + " " + result;
        }
        return result;
    }

    // 当天到期的待办不显示日期；跨日（日期不是今天）才在行首显示日期。
    std::string prefix;
    if (!date_str.empty() && date_str != today) {
        prefix = date_str;
    }
    if (!time_str.empty()) {
        if (!prefix.empty()) prefix += ' ';
        prefix += time_str;
    }
    return prefix.empty() ? content : prefix + " " + content;
}

inline std::string FormatMemoLine(cJSON* item) {
    std::string line = PrioritySymbol(GetInt(item, "p", 0));
    if (!line.empty()) {
        line += ' ';
    }
    line += MemoContentText(item);
    return line;
}

inline bool IsDue(cJSON* item, const struct tm& now) {
    if (!item || IsDone(item)) return false;
    const std::string time_str = GetString(item, "t");
    const std::string date_str = GetString(item, "d");
    const std::string last_fired = GetString(item, "last_fired");
    std::string repeat;
    if (!ParseRepeat(GetString(item, "r"), repeat)) return false;
    if (!IsValidTime(time_str)) return false;
    if (!date_str.empty() && !IsValidDate(date_str)) return false;

    const bool time_matches = time_str.empty()
                                  ? (now.tm_hour == 0 && now.tm_min == 0)
                                  : (TimeString(now) == time_str);
    if (!time_matches) return false;

    const std::string today = DateString(now);
    if (!last_fired.empty() && last_fired == today) return false;

    if (!repeat.empty()) {
        if (!date_str.empty() && today < date_str) return false;
        if (repeat == "daily") return true;
        if (repeat == "weekly") {
            int weekday = GetInt(item, "w", 0);
            if ((weekday < 1 || weekday > 7) && !date_str.empty()) {
                weekday = WeekdayMon1(date_str);
            }
            return weekday >= 1 && weekday <= 7 && WeekdayMon1(now) == weekday;
        }
        if (repeat == "workday") {
            const int weekday = WeekdayMon1(now);
            return weekday >= 1 && weekday <= 5;
        }
        return false;
    }

    if (date_str.empty() && time_str.empty()) return false;
    if (date_str.empty()) {
        // 旧版本只保存 HH:MM；首次触发后会把当天日期写回 d，避免次日重复。
        return true;
    }
    return date_str == today;
}

inline void MarkFired(cJSON* item, const struct tm& now) {
    if (!item) return;
    const std::string today = DateString(now);
    // 到点后自动标记完成：界面据此显示勾选框、斜体、删除线并移到列表末尾。
    cJSON_DeleteItemFromObject(item, "done");
    cJSON_AddBoolToObject(item, "done", true);
    cJSON_DeleteItemFromObject(item, "done_at");
    cJSON_AddStringToObject(item, "done_at", today.c_str());
    cJSON_DeleteItemFromObject(item, "last_fired");
    cJSON_AddStringToObject(item, "last_fired", today.c_str());

    std::string repeat;
    ParseRepeat(GetString(item, "r"), repeat);
    if (repeat.empty() && GetString(item, "d").empty()) {
        cJSON_DeleteItemFromObject(item, "d");
        cJSON_AddStringToObject(item, "d", today.c_str());
    }
}

inline void ReopenRepeating(cJSON* item) {
    if (!item) return;
    // 重复提醒只把“当天这一次”视为已完成；次日恢复为未完成，继续下一周期。
    cJSON_DeleteItemFromObject(item, "done");
    cJSON_DeleteItemFromObject(item, "done_at");
    cJSON_DeleteItemFromObject(item, "last_fired");
}

}  // namespace memo
