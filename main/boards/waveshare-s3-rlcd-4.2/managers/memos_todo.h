#pragma once

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <initializer_list>
#include <string>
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
    bool has_created_time = false;
    std::time_t created_time = 0;
};

struct LocalMirror {
    std::string source_id;
    std::string content;
};

struct NewTodo {
    std::string source_id;
    std::string content;
    std::string date;
    int priority = kImportantPriority;
};

struct ContentUpdate {
    std::string source_id;
    std::string content;
};

struct Plan {
    std::vector<NewTodo> additions;
    std::vector<ContentUpdate> updates;
    std::vector<std::string> removals;
    int skipped_for_capacity = 0;
};

inline bool Contains(const std::vector<std::string>& values,
                     const std::string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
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

    std::vector<std::string> local_ids;
    std::vector<std::string> unique_removed;
    for (const LocalMirror& mirror : local) {
        if (!IsUsableSourceId(mirror.source_id)) continue;
        if (Contains(local_ids, mirror.source_id)) continue;
        local_ids.push_back(mirror.source_id);
        if (Contains(removed_ids, mirror.source_id)) {
            unique_removed.push_back(mirror.source_id);
        }
    }

    std::vector<LocalMirror> remaining_local;
    for (const LocalMirror& mirror : local) {
        if (IsUsableSourceId(mirror.source_id) &&
            Contains(unique_removed, mirror.source_id)) {
            continue;
        }
        remaining_local.push_back(mirror);
    }
    plan.removals = unique_removed;

    // Existing mirrors follow the source text, regardless of the source date.
    std::vector<std::string> updated_ids;
    for (const LocalMirror& mirror : remaining_local) {
        if (!IsUsableSourceId(mirror.source_id)) continue;
        if (Contains(updated_ids, mirror.source_id)) continue;
        for (const SourceMemo& source : current) {
            if (!IsUsableSourceId(source.id) ||
                source.id != mirror.source_id) {
                continue;
            }
            const std::string content = CompactTodoText(source.text);
            if (!content.empty() && content != mirror.content) {
                plan.updates.push_back({source.id, content});
                updated_ids.push_back(source.id);
            }
            break;
        }
    }

    std::vector<std::string> mapped_ids = local_ids;
    for (const std::string& removed : unique_removed) {
        mapped_ids.erase(
            std::remove(mapped_ids.begin(), mapped_ids.end(), removed),
            mapped_ids.end());
    }

    int remaining = total_local_items -
                    static_cast<int>(unique_removed.size());
    if (remaining < 0) remaining = 0;

    for (const SourceMemo& source : current) {
        if (!IsUsableSourceId(source.id)) continue;
        if (Contains(unique_removed, source.id)) continue;
        if (Contains(mapped_ids, source.id)) continue;
        if (Contains(suppressed, source.id)) continue;
        if (!IsSourceFromToday(source, now_epoch)) continue;

        const std::string content = CompactTodoText(source.text);
        if (content.empty()) continue;
        std::string date;
        if (!BeijingDate(source.created_time, &date) ||
            !IsUsableCalendarDate(date)) {
            continue;
        }

        mapped_ids.push_back(source.id);
        if (remaining >= kMaxLocalItems) {
            ++plan.skipped_for_capacity;
            continue;
        }
        plan.additions.push_back(
            {source.id, content, date, kImportantPriority});
        ++remaining;
    }
    return plan;
}

}  // namespace memos_todo
