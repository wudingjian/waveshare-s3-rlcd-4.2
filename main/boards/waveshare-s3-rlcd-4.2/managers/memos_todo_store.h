#pragma once

#include "memo_utils.h"
#include "memo_storage.h"
#include "memos_todo.h"

#include <cJSON.h>
#include <settings.h>

#include <string>
#include <utility>
#include <vector>

// NVS glue for the Memos -> todo mirror. The memo mutex is always acquired
// here, so manual MCP edits/clears and background reconciliation cannot
// interleave a read-modify-write cycle.
namespace memos_todo_store {

constexpr const char* kSuppressedKey = "memos_skip";

struct ApplyResult {
    bool changed = false;
    bool storage_error = false;
    int added = 0;
    int updated = 0;
    int removed = 0;
    int skipped_for_capacity = 0;
};

inline bool Contains(const std::vector<std::string>& values,
                     const std::string& value) {
    for (const std::string& candidate : values) {
        if (candidate == value) return true;
    }
    return false;
}

inline std::vector<std::string> LoadSuppressedLocked() {
    std::vector<std::string> suppressed;
    Settings reader("memo", false);
    const std::string json = reader.GetString(kSuppressedKey, "");
    if (json.empty()) return suppressed;

    cJSON* array = cJSON_Parse(json.c_str());
    if (!array || !cJSON_IsArray(array)) {
        if (array) cJSON_Delete(array);
        return suppressed;
    }
    const int count = cJSON_GetArraySize(array);
    for (int i = 0; i < count; ++i) {
        cJSON* value = cJSON_GetArrayItem(array, i);
        if (!cJSON_IsString(value) || !value->valuestring) continue;
        const std::string id = value->valuestring;
        if (!memos_todo::IsUsableSourceId(id) || Contains(suppressed, id)) {
            continue;
        }
        suppressed.push_back(id);
    }
    cJSON_Delete(array);
    if (suppressed.size() > memos_todo::kMaxSuppressedIds) {
        suppressed.erase(
            suppressed.begin(),
            suppressed.begin() +
                static_cast<std::ptrdiff_t>(
                    suppressed.size() - memos_todo::kMaxSuppressedIds));
    }
    return suppressed;
}

inline bool SaveSuppressedLocked(const std::vector<std::string>& ids) {
    Settings writer("memo", true);
    if (ids.empty()) {
        writer.EraseKey(kSuppressedKey);
        return true;
    }

    cJSON* array = cJSON_CreateArray();
    if (!array) return false;
    for (const std::string& id : ids) {
        cJSON* value = cJSON_CreateString(id.c_str());
        if (!value) {
            cJSON_Delete(array);
            return false;
        }
        cJSON_AddItemToArray(array, value);
    }
    char* json = cJSON_PrintUnformatted(array);
    cJSON_Delete(array);
    if (!json) return false;
    {
        Settings writer("memo", true);
        writer.SetString(kSuppressedKey, json);
    }
    cJSON_free(json);
    return true;
}

inline int RememberClearedAutoItems() {
    std::lock_guard<std::recursive_mutex> lock(memo::Mutex());

    const std::string json = memo::LoadItemsJson();
    if (json.empty()) return 0;
    cJSON* array = cJSON_Parse(json.c_str());
    if (!array || !cJSON_IsArray(array)) {
        if (array) cJSON_Delete(array);
        return 0;
    }

    std::vector<std::string> ids;
    const int count = cJSON_GetArraySize(array);
    for (int i = 0; i < count; ++i) {
        cJSON* item = cJSON_GetArrayItem(array, i);
        const std::string id = memo::GetString(item, "memos_id");
        if (memos_todo::IsUsableSourceId(id) && !Contains(ids, id)) {
            ids.push_back(id);
        }
    }
    cJSON_Delete(array);
    if (ids.empty()) return 0;

    std::vector<std::string> suppressed = LoadSuppressedLocked();
    for (const std::string& id : ids) {
        if (Contains(suppressed, id)) continue;
        if (suppressed.size() >= memos_todo::kMaxSuppressedIds) {
            suppressed.erase(suppressed.begin());
        }
        suppressed.push_back(id);
    }
    if (!SaveSuppressedLocked(suppressed)) return 0;
    return static_cast<int>(ids.size());
}

inline std::vector<memos_todo::LocalMirror> ReadMirrors() {
    std::lock_guard<std::recursive_mutex> lock(memo::Mutex());
    std::vector<memos_todo::LocalMirror> mirrors;

    const std::string json = memo::LoadItemsJson();
    if (json.empty()) return mirrors;
    cJSON* array = cJSON_Parse(json.c_str());
    if (!array || !cJSON_IsArray(array)) {
        if (array) cJSON_Delete(array);
        return mirrors;
    }
    const int count = cJSON_GetArraySize(array);
    for (int i = 0; i < count; ++i) {
        cJSON* item = cJSON_GetArrayItem(array, i);
        const std::string id = memo::GetString(item, "memos_id");
        if (!memos_todo::IsUsableSourceId(id)) continue;
        memos_todo::LocalMirror mirror;
        mirror.source_id = id;
        mirror.content = memo::GetString(item, "c");
        mirror.part = memo::GetInt(item, "memos_part", 0);
        mirror.time = memo::GetString(item, "t");
        mirrors.push_back(std::move(mirror));
    }
    cJSON_Delete(array);
    return mirrors;
}

inline ApplyResult Reconcile(
    const std::vector<memos_todo::SourceMemo>& current,
    const std::vector<std::string>& removed_ids,
    std::time_t now_epoch) {
    std::lock_guard<std::recursive_mutex> lock(memo::Mutex());
    ApplyResult result;

    const std::string json = memo::LoadItemsJson();
    cJSON* array = nullptr;
    if (json.empty()) {
        array = cJSON_CreateArray();
    } else {
        array = cJSON_Parse(json.c_str());
    }
    if (!array || !cJSON_IsArray(array)) {
        if (array) cJSON_Delete(array);
        result.storage_error = true;
        return result;
    }

    std::vector<memos_todo::LocalMirror> mirrors;
    const int total = cJSON_GetArraySize(array);
    for (int i = 0; i < total; ++i) {
        cJSON* item = cJSON_GetArrayItem(array, i);
        const std::string id = memo::GetString(item, "memos_id");
        if (!memos_todo::IsUsableSourceId(id)) continue;
        mirrors.push_back({id, memo::GetString(item, "c"),
                           memo::GetInt(item, "memos_part", 0),
                           memo::GetString(item, "t")});
    }
    const std::vector<std::string> suppressed = LoadSuppressedLocked();
    const memos_todo::Plan plan = memos_todo::BuildPlan(
        current, mirrors, total, suppressed, removed_ids, now_epoch);
    result.skipped_for_capacity = plan.skipped_for_capacity;

    // Remove first so capacity freed in this pass is available to new items.
    for (int i = cJSON_GetArraySize(array) - 1; i >= 0; --i) {
        cJSON* item = cJSON_GetArrayItem(array, i);
        const std::string id = memo::GetString(item, "memos_id");
        const memos_todo::TodoKey key{
            id, memo::GetInt(item, "memos_part", 0)};
        if (!memos_todo::IsUsableSourceId(id) ||
            !memos_todo::ContainsKey(plan.removals, key)) {
            continue;
        }
        cJSON_DeleteItemFromArray(array, i);
        ++result.removed;
    }

    for (const memos_todo::ContentUpdate& update : plan.updates) {
        cJSON* item = nullptr;
        const int count = cJSON_GetArraySize(array);
        for (int i = 0; i < count; ++i) {
            cJSON* candidate = cJSON_GetArrayItem(array, i);
            if (memo::GetString(candidate, "memos_id") == update.source_id &&
                memo::GetInt(candidate, "memos_part", 0) == update.part) {
                item = candidate;
                break;
            }
        }
        if (!item) continue;
        cJSON_DeleteItemFromObject(item, "c");
        if (!cJSON_AddStringToObject(item, "c", update.content.c_str())) {
            result.storage_error = true;
            break;
        }
        cJSON_DeleteItemFromObject(item, "t");
        if (!update.time.empty() &&
            !cJSON_AddStringToObject(item, "t", update.time.c_str())) {
            result.storage_error = true;
            break;
        }
        ++result.updated;
    }

    if (!result.storage_error) {
        for (const memos_todo::NewTodo& addition : plan.additions) {
            cJSON* item = cJSON_CreateObject();
            if (!item ||
                !cJSON_AddStringToObject(item, "c", addition.content.c_str()) ||
                !cJSON_AddStringToObject(item, "d", addition.date.c_str()) ||
                !cJSON_AddNumberToObject(item, "p", addition.priority) ||
                !cJSON_AddNumberToObject(item, "memos_part", addition.part) ||
                !cJSON_AddStringToObject(item, "memos_id",
                                         addition.source_id.c_str())) {
                if (item) cJSON_Delete(item);
                result.storage_error = true;
                break;
            }
            if (!addition.time.empty() &&
                !cJSON_AddStringToObject(item, "t", addition.time.c_str())) {
                cJSON_Delete(item);
                result.storage_error = true;
                break;
            }
            // All-day means no "t" field; timed Memos parts carry an explicit
            // HH:MM reminder/auto-completion time.
            cJSON_AddItemToArray(array, item);
            ++result.added;
        }
    }

    if (result.storage_error) {
        cJSON_Delete(array);
        result = ApplyResult{};
        result.storage_error = true;
        result.skipped_for_capacity = plan.skipped_for_capacity;
        return result;
    }
    if (result.added == 0 && result.updated == 0 && result.removed == 0) {
        cJSON_Delete(array);
        return result;
    }

    char* new_json = cJSON_PrintUnformatted(array);
    if (!new_json) {
        cJSON_Delete(array);
        result = ApplyResult{};
        result.storage_error = true;
        result.skipped_for_capacity = plan.skipped_for_capacity;
        return result;
    }
    const bool saved = memo::SaveItemsJson(new_json);
    cJSON_free(new_json);
    cJSON_Delete(array);
    if (!saved) {
        result = ApplyResult{};
        result.storage_error = true;
        result.skipped_for_capacity = plan.skipped_for_capacity;
        return result;
    }
    result.changed = true;
    return result;
}

}  // namespace memos_todo_store
