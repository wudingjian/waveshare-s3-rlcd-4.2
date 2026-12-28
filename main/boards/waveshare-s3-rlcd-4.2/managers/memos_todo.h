#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "memos_clock.h"

// Pure planning for the one-way Memos -> local todo mirror. The manager layer
// owns HTTP and NVS access; keeping the decisions here makes addition,
// deletion, deduplication and capacity rules testable on the host.
namespace memos_todo {

constexpr int kImportantPriority = 1;
constexpr int kMaxLocalItems = 10;
// Keep one Memos note useful for scrolling without allowing an arbitrarily
// large note to consume the NVS partition. Truncation is UTF-8 safe and ends
// with an ellipsis; typical multi-line notes fit without truncation.
constexpr std::size_t kMaxContentBytes = 1024;
constexpr std::size_t kMaxSuppressedIds = 64;

struct SourceMemo {
    std::string id;
    std::string text;
    // Same cleaned note, but ordered-list markers such as "1. " are kept.
    // The Memos page still uses `text`, so its multiline presentation is
    // unchanged; todo synchronization can split this representation.
    std::string todo_text;
    bool has_created_time = false;
    std::time_t created_time = 0;
};

struct TodoPart {
    int part = 0;
    std::string content;
};

struct TodoKey {
    std::string source_id;
    int part = 0;
};

struct LocalMirror {
    LocalMirror() = default;
    LocalMirror(std::string source, std::string text, int slot = 0,
                std::string reminder = "")
        : source_id(std::move(source)),
          content(std::move(text)),
          part(slot),
          time(std::move(reminder)) {}

    std::string source_id;
    std::string content;
    int part = 0;
    std::string time;
};

struct NewTodo {
    std::string source_id;
    std::string content;
    std::string date;
    int priority = kImportantPriority;
    int part = 0;
    std::string time;
};

struct ContentUpdate {
    std::string source_id;
    std::string content;
    int part = 0;
    std::string time;
};

struct Plan {
    std::vector<NewTodo> additions;
    std::vector<ContentUpdate> updates;
    std::vector<TodoKey> removals;
    int skipped_for_capacity = 0;
};

inline bool Contains(const std::vector<std::string>& values,
                     const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

inline bool ContainsKey(const std::vector<TodoKey>& values,
                        const TodoKey& value) {
    for (const TodoKey& candidate : values) {
        if (candidate.source_id == value.source_id &&
            candidate.part == value.part) {
            return true;
        }
    }
    return false;
}

// Server-provided names look like "memos/<uid>". Fallback hashes are only
// useful for display/notification identity and cannot be checked for deletion.
inline bool IsUsableSourceId(const std::string& id) {
    if (id.empty() || id.rfind("fallback:", 0) == 0) return false;
    const std::string prefix = "memos/";
    if (id.rfind(prefix, 0) == 0) return id.size() > prefix.size();
    return !id.empty();
}

inline std::string SourceUid(const std::string& id) {
    const std::string prefix = "memos/";
    if (id.rfind(prefix, 0) == 0) return id.substr(prefix.size());
    return id;
}

inline bool BeijingDate(std::time_t epoch, std::string* date) {
    if (!date) return false;
    struct tm value = {};
    if (!memos_clock::ToBeijingTime(epoch, &value)) return false;
    char buffer[16] = {};
    if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &value) == 0) {
        return false;
    }
    *date = buffer;
    return true;
}

inline bool IsUsableCalendarDate(const std::string& date) {
    return date.size() == 10 && date.substr(0, 4) >= "2024";
}

inline bool IsComparableDate(const std::string& date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (int position : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (date[position] < '0' || date[position] > '9') return false;
    }
    return date.substr(0, 4) >= "2024";
}

// Mirrored Memos todos are only for their source day. The main todo refresh
// removes them on the next day even if they were never completed; manual
// todos have no memos_id and are never selected by this rule.
inline bool IsPreviousDayMirror(const std::string& source_id,
                                const std::string& date,
                                const std::string& today) {
    if (!IsUsableSourceId(source_id)) return false;
    if (!IsComparableDate(date) || !IsComparableDate(today)) return false;
    return date < today;
}

// A todo is one line. Newlines and runs of ASCII whitespace become one space;
// non-ASCII bytes are copied untouched so CJK text is never misclassified.
inline std::string CompactTodoText(
    const std::string& text, std::size_t max_bytes = kMaxContentBytes) {
    std::string compact;
    compact.reserve(text.size());
    bool pending_space = false;
    for (unsigned char ch : text) {
        const bool ascii_space = ch == ' ' || ch == '\t' || ch == '\n' ||
                                 ch == '\r' || ch == '\f' || ch == '\v';
        if (ascii_space) {
            if (!compact.empty()) pending_space = true;
            continue;
        }
        if (pending_space) {
            compact.push_back(' ');
            pending_space = false;
        }
        compact.push_back(static_cast<char>(ch));
    }
    if (compact.size() <= max_bytes) return compact;

    static constexpr unsigned char kContinuationMask = 0xC0;
    static constexpr unsigned char kContinuationBits = 0x80;
    static constexpr std::size_t kEllipsisBytes = 3;
    if (max_bytes <= kEllipsisBytes) return compact.substr(0, max_bytes);

    std::size_t cut = max_bytes - kEllipsisBytes;
    // Never split a UTF-8 code point: back up to its leading byte.
    while (cut > 0 &&
           (static_cast<unsigned char>(compact[cut]) & kContinuationMask) ==
               kContinuationBits) {
        --cut;
    }
    while (cut > 0 && compact[cut - 1] == ' ') --cut;
    std::string truncated = compact.substr(0, cut);
    truncated += "\xE2\x80\xA6";
    return truncated;
}

inline bool IsTruncatedAutoContent(const std::string& content) {
    if (content.size() < 3) return false;
    // UTF-8 boundary backing and trimming a trailing space can make the
    // truncated result a few bytes shorter than the nominal limit.
    return content.size() >= kMaxContentBytes - 4 &&
           content.compare(content.size() - 3, 3, "\xE2\x80\xA6") == 0;
}

inline bool IsSourceFromToday(const SourceMemo& source, std::time_t now_epoch) {
    if (!source.has_created_time) return false;
    std::string source_date;
    std::string today;
    if (!BeijingDate(source.created_time, &source_date) ||
        !BeijingDate(now_epoch, &today)) {
        return false;
    }
    return IsUsableCalendarDate(source_date) &&
           IsUsableCalendarDate(today) && source_date == today;
}

namespace detail {

inline bool ParseNumberedLine(const std::string& line, int* ordinal) {
    if (!ordinal) return false;
    std::size_t position = 0;
    while (position < line.size() &&
           (line[position] == ' ' || line[position] == '\t')) {
        ++position;
    }
    int value = 0;
    int digits = 0;
    while (position < line.size() && line[position] >= '0' &&
           line[position] <= '9' && digits < 3) {
        value = value * 10 + (line[position] - '0');
        ++position;
        ++digits;
    }
    if (digits == 0 || digits > 2 || value < 1) return false;
    if (position >= line.size()) return false;

    std::size_t delimiter_bytes = 0;
    if (line[position] == '.' || line[position] == ')') {
        delimiter_bytes = 1;
    } else {
        static const char* const kDelimiters[] = {
            "\xE3\x80\x82",  // 。
            "\xE3\x80\x81",  // 、
            "\xEF\xBC\x89",  // ）
            "\xEF\xBC\x8E",  // ．
        };
        for (const char* delimiter : kDelimiters) {
            const std::size_t length = std::strlen(delimiter);
            if (line.compare(position, length, delimiter) == 0) {
                delimiter_bytes = length;
                break;
            }
        }
    }
    if (delimiter_bytes == 0) return false;
    position += delimiter_bytes;
    while (position < line.size() &&
           (line[position] == ' ' || line[position] == '\t')) {
        ++position;
    }
    if (position >= line.size()) return false;
    *ordinal = value;
    return true;
}

inline bool AsciiDigit(char value) {
    return value >= '0' && value <= '9';
}

enum class DayPeriod {
    NONE,
    MORNING,
    NOON,
    AFTERNOON,
    EVENING,
};

inline void FindPeriodBefore(const std::string& text,
                             std::size_t digit_start,
                             DayPeriod* period,
                             std::size_t* period_start) {
    std::size_t end = digit_start;
    while (end > 0 && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    struct PeriodWord {
        const char* text;
        DayPeriod period;
    };
    static const PeriodWord kPeriods[] = {
        {"凌晨", DayPeriod::MORNING},
        {"早上", DayPeriod::MORNING},
        {"早晨", DayPeriod::MORNING},
        {"上午", DayPeriod::MORNING},
        {"中午", DayPeriod::NOON},
        {"下午", DayPeriod::AFTERNOON},
        {"傍晚", DayPeriod::AFTERNOON},
        {"晚上", DayPeriod::EVENING},
        {"夜里", DayPeriod::EVENING},
        {"夜间", DayPeriod::EVENING},
        {"午夜", DayPeriod::EVENING},
    };
    for (const PeriodWord& word : kPeriods) {
        const std::size_t length = std::strlen(word.text);
        if (end >= length &&
            text.compare(end - length, length, word.text) == 0) {
            *period = word.period;
            *period_start = end - length;
            return;
        }
    }
    *period = DayPeriod::NONE;
    *period_start = digit_start;
}

inline bool AdjustPeriodHour(int hour, DayPeriod period, int* adjusted) {
    if (!adjusted || hour < 0 || hour > 23) return false;
    int result = hour;
    switch (period) {
        case DayPeriod::NONE:
            break;
        case DayPeriod::MORNING:
            if (hour == 12) result = 0;
            break;
        case DayPeriod::NOON:
            if (hour >= 1 && hour <= 3) result = hour + 12;
            break;
        case DayPeriod::AFTERNOON:
            if (hour < 12) result = hour + 12;
            break;
        case DayPeriod::EVENING:
            if (hour == 12 || hour == 0) {
                result = 0;
            } else if (hour < 12) {
                result = hour + 12;
            }
            break;
    }
    if (result < 0 || result > 23) return false;
    *adjusted = result;
    return true;
}

}  // namespace detail

// Extracts only explicit clock times (HH:MM or Chinese hour markers such as
// "下午5点" / "晚上8点半"). Bare numbers, durations and dates are ignored.
// The first explicit time in the todo text wins.
inline bool ExtractTodoTime(const std::string& text, std::string* output) {
    if (!output) return false;
    bool found = false;
    std::size_t best_start = std::string::npos;
    int best_hour = 0;
    int best_minute = 0;

    auto consider = [&](std::size_t start, int hour, int minute,
                        detail::DayPeriod period) {
        int adjusted = hour;
        if (!detail::AdjustPeriodHour(hour, period, &adjusted) ||
            minute < 0 || minute > 59) {
            return;
        }
        if (!found || start < best_start) {
            found = true;
            best_start = start;
            best_hour = adjusted;
            best_minute = minute;
        }
    };

    static const char* const kFullWidthColon = "\xEF\xBC\x9A";
    for (std::size_t position = 0; position < text.size(); ++position) {
        std::size_t colon_length = 0;
        if (text[position] == ':') {
            colon_length = 1;
        } else if (text.compare(position, std::strlen(kFullWidthColon),
                                kFullWidthColon) == 0) {
            colon_length = std::strlen(kFullWidthColon);
        }
        if (colon_length == 0) continue;

        std::size_t hour_start = position;
        int hour_digits = 0;
        int hour = 0;
        while (hour_start > 0 && detail::AsciiDigit(text[hour_start - 1]) &&
               hour_digits < 2) {
            --hour_start;
            ++hour_digits;
        }
        if (hour_digits == 0 ||
            (hour_start > 0 && detail::AsciiDigit(text[hour_start - 1]))) {
            continue;
        }
        for (std::size_t i = hour_start; i < position; ++i) {
            hour = hour * 10 + (text[i] - '0');
        }
        const std::size_t minute_start = position + colon_length;
        if (minute_start + 1 >= text.size() ||
            (minute_start + 2 < text.size() &&
             detail::AsciiDigit(text[minute_start + 2]))) {
            continue;
        }
        if (!detail::AsciiDigit(text[minute_start]) ||
            !detail::AsciiDigit(text[minute_start + 1])) {
            continue;
        }
        const int minute = (text[minute_start] - '0') * 10 +
                           (text[minute_start + 1] - '0');
        if (hour > 23 || minute > 59) continue;
        detail::DayPeriod period = detail::DayPeriod::NONE;
        std::size_t period_start = hour_start;
        detail::FindPeriodBefore(text, hour_start, &period, &period_start);
        consider(period_start, hour, minute, period);
    }

    static const char* const kHourMarkers[] = {
        "\xE7\x82\xB9",  // 点
        "\xE6\x97\xB6",  // 时
    };
    for (const char* marker : kHourMarkers) {
        const std::size_t marker_length = std::strlen(marker);
        std::size_t token = text.find(marker);
        while (token != std::string::npos) {
            std::size_t hour_end = token;
            while (hour_end > 0 &&
                   (text[hour_end - 1] == ' ' || text[hour_end - 1] == '\t')) {
                --hour_end;
            }
            std::size_t hour_start = hour_end;
            int hour_digits = 0;
            int hour = 0;
            while (hour_start > 0 && detail::AsciiDigit(text[hour_start - 1]) &&
                   hour_digits < 2) {
                --hour_start;
                ++hour_digits;
            }
            if (hour_digits == 0 ||
                (hour_start > 0 &&
                 detail::AsciiDigit(text[hour_start - 1]))) {
                token = text.find(marker, token + marker_length);
                continue;
            }
            std::size_t prefix_end = hour_start;
            while (prefix_end > 0 &&
                   (text[prefix_end - 1] == ' ' ||
                    text[prefix_end - 1] == '\t')) {
                --prefix_end;
            }
            static const char* const kOrdinalPrefix = "\xE7\xAC\xAC";  // 第
            if (prefix_end >= std::strlen(kOrdinalPrefix) &&
                text.compare(prefix_end - std::strlen(kOrdinalPrefix),
                             std::strlen(kOrdinalPrefix),
                             kOrdinalPrefix) == 0) {
                token = text.find(marker, token + marker_length);
                continue;
            }
            for (std::size_t i = hour_start; i < hour_end; ++i) {
                hour = hour * 10 + (text[i] - '0');
            }
            if (hour > 23) {
                token = text.find(marker, token + marker_length);
                continue;
            }

            const std::size_t after = token + marker_length;
            int minute = 0;
            bool valid_minute = true;
            if (text.compare(after, 3, "\xE5\x8D\x8A") == 0) {  // 半
                minute = 30;
            } else if (text.compare(after, 6, "\xE4\xB8\x80\xE5\x88\xBB") ==
                       0) {  // 一刻
                minute = 15;
            } else if (after < text.size() &&
                       detail::AsciiDigit(text[after])) {
                std::size_t minute_end = after;
                int digits = 0;
                while (minute_end < text.size() &&
                       detail::AsciiDigit(text[minute_end]) && digits < 2) {
                    minute = minute * 10 + (text[minute_end] - '0');
                    ++minute_end;
                    ++digits;
                }
                if (digits == 0 ||
                    (minute_end < text.size() &&
                     detail::AsciiDigit(text[minute_end])) ||
                    minute > 59) {
                    valid_minute = false;
                }
            }
            if (!valid_minute) {
                token = text.find(marker, token + marker_length);
                continue;
            }

            detail::DayPeriod period = detail::DayPeriod::NONE;
            std::size_t period_start = hour_start;
            detail::FindPeriodBefore(text, hour_start, &period, &period_start);
            consider(period_start, hour, minute, period);
            token = text.find(marker, token + marker_length);
        }
    }

    if (!found) return false;
    char formatted[8] = {};
    std::snprintf(formatted, sizeof(formatted), "%02d:%02d",
                  best_hour, best_minute);
    *output = formatted;
    return true;
}

// A Memos note may be a numbered assignment list. In that case each numbered
// line becomes its own todo, while every non-numbered line is combined into
// one leading todo. A lone date-like "12.28 ..." line is not treated as a
// series. Numbering is retained inside each numbered todo.
inline std::vector<TodoPart> SplitSourceParts(const SourceMemo& source) {
    const std::string& text =
        source.todo_text.empty() ? source.text : source.todo_text;

    std::vector<std::string> lines;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }

    struct Candidate {
        std::size_t line = 0;
        int ordinal = 0;
    };
    std::vector<Candidate> candidates;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        int ordinal = 0;
        if (detail::ParseNumberedLine(lines[i], &ordinal)) {
            candidates.push_back({i, ordinal});
        }
    }

    std::vector<bool> numbered(lines.size(), false);
    bool found_series = false;
    std::size_t i = 0;
    while (i < candidates.size()) {
        std::size_t run_end = i + 1;
        while (run_end < candidates.size() &&
               candidates[run_end].ordinal ==
                   candidates[run_end - 1].ordinal + 1) {
            ++run_end;
        }
        const std::size_t run_length = run_end - i;
        if (run_length >= 2 ||
            (run_length == 1 && candidates[i].ordinal == 1)) {
            for (std::size_t n = i; n < run_end; ++n) {
                numbered[candidates[n].line] = true;
            }
            found_series = true;
        }
        i = run_end;
    }

    if (!found_series) {
        const std::string content = CompactTodoText(text);
        if (content.empty()) return {};
        return {{0, content}};
    }

    std::string other_lines;
    for (std::size_t line = 0; line < lines.size(); ++line) {
        if (numbered[line]) continue;
        if (CompactTodoText(lines[line]).empty()) continue;
        if (!other_lines.empty()) other_lines.push_back('\n');
        other_lines += lines[line];
    }

    std::vector<TodoPart> parts;
    const std::string combined = CompactTodoText(other_lines);
    if (!combined.empty()) {
        parts.push_back({0, combined});
    }
    for (std::size_t line = 0; line < lines.size(); ++line) {
        if (!numbered[line]) continue;
        const std::string content = CompactTodoText(lines[line]);
        if (content.empty()) continue;
        parts.push_back(
            {static_cast<int>(parts.size()), content});
    }
    return parts;
}

// Mirrors absent from the current top window may simply have rolled out of it.
// The caller checks each of these IDs before removing anything.
inline std::vector<std::string> MissingForConfirmation(
    const std::vector<SourceMemo>& current,
    const std::vector<LocalMirror>& local) {
    std::vector<SourceMemo> effective;
    for (const SourceMemo& source : current) {
        if (!IsUsableSourceId(source.id)) continue;
        effective.push_back(source);
    }
    std::vector<std::string> missing;
    for (const LocalMirror& mirror : local) {
        if (!IsUsableSourceId(mirror.source_id)) continue;
        bool found = false;
        for (const SourceMemo& source : effective) {
            if (source.id == mirror.source_id) {
                found = true;
                break;
            }
        }
        if (!found && !Contains(missing, mirror.source_id)) {
            missing.push_back(mirror.source_id);
        }
    }
    return missing;
}

inline Plan BuildPlan(const std::vector<SourceMemo>& current,
                      const std::vector<LocalMirror>& local,
                      int total_local_items,
                      const std::vector<std::string>& suppressed,
                      const std::vector<std::string>& removed_ids,
                      std::time_t now_epoch) {
    Plan plan;
    if (total_local_items < 0) total_local_items = 0;

    auto find_source = [&](const std::string& source_id)
        -> const SourceMemo* {
        for (const SourceMemo& source : current) {
            if (IsUsableSourceId(source.id) && source.id == source_id) {
                return &source;
            }
        }
        return nullptr;
    };
    auto find_part = [](const std::vector<TodoPart>& parts, int part)
        -> const TodoPart* {
        for (const TodoPart& candidate : parts) {
            if (candidate.part == part) return &candidate;
        }
        return nullptr;
    };

    int removed_mirror_count = 0;
    std::vector<LocalMirror> remaining_local;
    for (const LocalMirror& mirror : local) {
        if (!IsUsableSourceId(mirror.source_id)) {
            remaining_local.push_back(mirror);
            continue;
        }
        bool remove = Contains(removed_ids, mirror.source_id);
        if (!remove) {
            const SourceMemo* source = find_source(mirror.source_id);
            if (source) {
                const std::vector<TodoPart> parts =
                    SplitSourceParts(*source);
                const TodoPart* desired = find_part(parts, mirror.part);
                if (!desired || desired->content.empty()) {
                    remove = true;
                }
            }
        }
        if (remove) {
            const TodoKey key{mirror.source_id, mirror.part};
            if (!ContainsKey(plan.removals, key)) {
                plan.removals.push_back(key);
            }
            ++removed_mirror_count;
        } else {
            remaining_local.push_back(mirror);
        }
    }

    // Existing parts follow the source slot's text and explicit time,
    // regardless of the source date. Manual content edits are overwritten.
    std::vector<TodoKey> updated_keys;
    for (const LocalMirror& mirror : remaining_local) {
        if (!IsUsableSourceId(mirror.source_id)) continue;
        const SourceMemo* source = find_source(mirror.source_id);
        if (!source) continue;
        const std::vector<TodoPart> parts = SplitSourceParts(*source);
        const TodoPart* desired = find_part(parts, mirror.part);
        if (!desired) continue;
        std::string time;
        ExtractTodoTime(desired->content, &time);
        const TodoKey key{mirror.source_id, mirror.part};
        if (ContainsKey(updated_keys, key)) continue;
        if (desired->content != mirror.content ||
            time != mirror.time) {
            plan.updates.push_back(
                {mirror.source_id, desired->content, mirror.part, time});
            updated_keys.push_back(key);
        }
    }

    int remaining = total_local_items - removed_mirror_count;
    if (remaining < 0) remaining = 0;

    std::vector<TodoKey> existing_keys;
    for (const LocalMirror& mirror : remaining_local) {
        if (!IsUsableSourceId(mirror.source_id)) continue;
        const TodoKey key{mirror.source_id, mirror.part};
        if (!ContainsKey(existing_keys, key)) {
            existing_keys.push_back(key);
        }
    }
    std::vector<TodoKey> added_keys;
    for (const SourceMemo& source : current) {
        if (!IsUsableSourceId(source.id)) continue;
        if (Contains(removed_ids, source.id)) continue;
        if (Contains(suppressed, source.id)) continue;
        if (!IsSourceFromToday(source, now_epoch)) continue;

        const std::vector<TodoPart> parts = SplitSourceParts(source);
        if (parts.empty()) continue;
        std::string date;
        if (!BeijingDate(source.created_time, &date) ||
            !IsUsableCalendarDate(date)) {
            continue;
        }

        for (const TodoPart& part : parts) {
            if (part.content.empty()) continue;
            const TodoKey key{source.id, part.part};
            if (ContainsKey(existing_keys, key) ||
                ContainsKey(added_keys, key)) {
                continue;
            }
            if (remaining >= kMaxLocalItems) {
                ++plan.skipped_for_capacity;
                continue;
            }
            std::string time;
            ExtractTodoTime(part.content, &time);
            plan.additions.push_back(
                {source.id, part.content, date, kImportantPriority,
                 part.part, time});
            added_keys.push_back(key);
            ++remaining;
        }
    }
    return plan;
}

}  // namespace memos_todo
