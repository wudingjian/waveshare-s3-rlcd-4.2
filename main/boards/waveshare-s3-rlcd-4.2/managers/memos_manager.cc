#include "memos_manager.h"

#include "application.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "memos_text.h"
#include "memos_time.h"
#include "memos_todo.h"
#include "memos_todo_store.h"
#include "memos_visibility.h"
#include "wifi_manager.h"
#include "../secret_config.h"
#include "provisioning_config.h"

#include <cstdio>
#include <cstring>
#include <utility>

#ifndef MEMOS_FETCH_LIMIT
#define MEMOS_FETCH_LIMIT 5
#endif
#ifndef MEMOS_REFRESH_MINUTES
#define MEMOS_REFRESH_MINUTES 10
#endif

namespace {

constexpr const char* kTag = "MemosManager";
constexpr std::size_t kMaxResponseBytes = 64U * 1024U;
constexpr uint32_t kInitialFetchDelayMs = 10U * 1000U;
constexpr uint32_t kNetworkRetryMs = 60U * 1000U;
constexpr uint32_t kNoNetworkPollMs = 5U * 1000U;
constexpr uint32_t kNotIdlePollMs = 1000U;

std::string FallbackMemoId(const std::string& text, bool has_created_time,
                           std::time_t created_time) {
    uint64_t hash = 1469598103934665603ULL;
    for (unsigned char ch : text) {
        hash ^= ch;
        hash *= 1099511628211ULL;
    }
    char suffix[48] = {};
    if (has_created_time) {
        std::snprintf(suffix, sizeof(suffix), ":%lld",
                      static_cast<long long>(created_time));
    }
    return "fallback:" + std::to_string(hash) + suffix;
}

struct ResponseContext {
    std::string body;
    bool too_large = false;
};

esp_err_t HttpEventHandler(esp_http_client_event_t* event) {
    if (!event || event->event_id != HTTP_EVENT_ON_DATA || !event->data || event->data_len <= 0) {
        return ESP_OK;
    }
    auto* context = static_cast<ResponseContext*>(event->user_data);
    if (!context) return ESP_OK;

    const std::size_t chunk = static_cast<std::size_t>(event->data_len);
    if (context->body.size() + chunk > kMaxResponseBytes) {
        context->too_large = true;
        return ESP_OK;
    }
    context->body.append(static_cast<const char*>(event->data), chunk);
    return ESP_OK;
}

struct ParsedMemo {
    std::string id;
    bool stable_id = false;
    bool is_public = false;
    bool has_content = false;
    std::string text;
    std::string todo_text;
    bool has_created_time = false;
    std::time_t created_time = 0;
};

bool ParseMemoObject(cJSON* memo, ParsedMemo* output) {
    if (!output || !memo || !cJSON_IsObject(memo)) return false;
    ParsedMemo parsed;

    cJSON* name = cJSON_GetObjectItemCaseSensitive(memo, "name");
    if (cJSON_IsString(name) && name->valuestring && name->valuestring[0] != '\0') {
        parsed.id = name->valuestring;
        parsed.stable_id = true;
    }
    cJSON* visibility =
        cJSON_GetObjectItemCaseSensitive(memo, "visibility");
    if (cJSON_IsString(visibility) && visibility->valuestring) {
        parsed.is_public =
            memos_visibility::IsPublicVisibility(visibility->valuestring);
    }
    cJSON* content = cJSON_GetObjectItemCaseSensitive(memo, "content");
    if (cJSON_IsString(content) && content->valuestring) {
        parsed.has_content = true;
        parsed.text = memos_text::MarkdownToPlainText(content->valuestring);
        parsed.todo_text =
            memos_text::MarkdownToPlainText(content->valuestring, true);
    }
    cJSON* created = cJSON_GetObjectItemCaseSensitive(memo, "createTime");
    if (cJSON_IsString(created) && created->valuestring) {
        std::time_t created_time = 0;
        if (memos_time::ParseRfc3339(created->valuestring, &created_time)) {
            parsed.has_created_time = true;
            parsed.created_time = created_time;
        }
    }
    if (!parsed.stable_id) {
        parsed.id = FallbackMemoId(parsed.text, parsed.has_created_time,
                                   parsed.created_time);
    }
    *output = std::move(parsed);
    return true;
}

std::string UrlEncodeSegment(const std::string& value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(value.size());
    for (unsigned char ch : value) {
        const bool unreserved =
            (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~';
        if (unreserved) {
            encoded.push_back(static_cast<char>(ch));
        } else {
            encoded.push_back('%');
            encoded.push_back(kHex[ch >> 4]);
            encoded.push_back(kHex[ch & 0x0F]);
        }
    }
    return encoded;
}

struct HttpGetOutcome {
    esp_err_t perform_result = ESP_FAIL;
    int status_code = 0;
    bool too_large = false;
    std::string body;
};

HttpGetOutcome HttpGet(const std::string& url, const std::string& token) {
    HttpGetOutcome outcome;
    ResponseContext context;
    context.body.reserve(4096);

    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.event_handler = HttpEventHandler;
    config.user_data = &context;
    config.timeout_ms = 10000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.disable_auto_redirect = true;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        outcome.perform_result = ESP_ERR_NO_MEM;
        return outcome;
    }

    const std::string authorization = "Bearer " + token;
    bool header_error = false;
    header_error |=
        esp_http_client_set_header(client, "Authorization", authorization.c_str()) != ESP_OK;
    header_error |=
        esp_http_client_set_header(client, "Accept", "application/json") != ESP_OK;
    header_error |=
        esp_http_client_set_header(client, "User-Agent", "ESP32-RLCD-Memos/1.0") != ESP_OK;
    if (header_error) {
        esp_http_client_cleanup(client);
        outcome.perform_result = ESP_FAIL;
        return outcome;
    }

    outcome.perform_result = esp_http_client_perform(client);
    outcome.status_code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    outcome.too_large = context.too_large;
    outcome.body = std::move(context.body);
    return outcome;
}

}  // namespace

MemosManager& MemosManager::getInstance() {
    static MemosManager instance;
    return instance;
}

MemosManager::MemosManager() {
    const provisioning::MemosServiceConfig config =
        provisioning::LoadMemosServiceConfig();
    base_url_ = config.base_url;
    while (!base_url_.empty() && base_url_.back() == '/') base_url_.pop_back();
    token_ = config.access_token;

    int fetch_limit = MEMOS_FETCH_LIMIT;
    if (fetch_limit < 1) fetch_limit = 1;
    if (fetch_limit > 5) fetch_limit = 5;
    fetch_limit_ = fetch_limit;

    int refresh_minutes = MEMOS_REFRESH_MINUTES;
    if (refresh_minutes < 1) refresh_minutes = 1;
    refresh_interval_ms_ = static_cast<uint32_t>(refresh_minutes) * 60U * 1000U;

    const bool configured = config.configured();
    snapshot_.state = configured ? State::LOADING : State::NOT_CONFIGURED;
    snapshot_.version = 1;
}

uint32_t MemosManager::getVersion() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.version;
}

uint32_t MemosManager::getTodoVersion() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return todo_version_;
}

MemosManager::Snapshot MemosManager::getSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

std::vector<MemosManager::Item> MemosManager::takeNewItems() {
    std::vector<Item> items;
    std::lock_guard<std::mutex> lock(mutex_);
    items.swap(pending_new_items_);
    return items;
}

void MemosManager::start() {
    bool expected = false;
    if (!started_.compare_exchange_strong(expected, true)) return;

    bool not_configured = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        not_configured = snapshot_.state == State::NOT_CONFIGURED;
    }
    if (not_configured) {
        started_.store(false);
        ESP_LOGW(kTag, "Memos 未配置（请通过设备配网页设置地址和访问令牌）");
        return;
    }

    TaskHandle_t handle = nullptr;
    BaseType_t result = xTaskCreate(AutoRefreshTask, "memos_refresh", 8192, this, 1, &handle);
    if (result != pdPASS) {
        started_.store(false);
        task_handle_.store(nullptr);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.state = State::NETWORK_ERROR;
            snapshot_.version++;
        }
        ESP_LOGE(kTag, "Memos 后台任务创建失败");
        return;
    }
    task_handle_.store(handle);
    ESP_LOGI(kTag, "Memos 后台刷新已启动，最多 %d 条，间隔 %lu 分钟",
             fetch_limit_, static_cast<unsigned long>(refresh_interval_ms_ / 60000U));
}

void MemosManager::requestRefreshIfDue() {
    TaskHandle_t handle = task_handle_.load();
    if (!handle) return;

    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (snapshot_.state == State::NOT_CONFIGURED) return;
        if (snapshot_.state == State::LOADING && snapshot_.last_attempt > 0) return;

        const time_t now = time(nullptr);
        const time_t interval = static_cast<time_t>(refresh_interval_ms_ / 1000U);
        if (snapshot_.last_attempt == 0 ||
            now - snapshot_.last_attempt >= interval) {
            notify = true;
        }
    }
    if (notify) xTaskNotifyGive(handle);
}

void MemosManager::requestRefreshNow() {
    TaskHandle_t handle = task_handle_.load();
    if (!handle) return;

    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (snapshot_.state == State::NOT_CONFIGURED) return;
        if (snapshot_.state == State::LOADING && snapshot_.last_attempt > 0) {
            return;
        }
        notify = true;
    }
    if (notify) xTaskNotifyGive(handle);
}

void MemosManager::AutoRefreshTask(void* arg) {
    auto* self = static_cast<MemosManager*>(arg);
    uint32_t wait_ms = kInitialFetchDelayMs;

    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));

        while (!WifiManager::GetInstance().IsConnected() ||
               Application::GetInstance().GetDeviceState() != kDeviceStateIdle) {
            vTaskDelay(pdMS_TO_TICKS(WifiManager::GetInstance().IsConnected()
                                         ? kNotIdlePollMs
                                         : kNoNetworkPollMs));
        }

        self->fetch();
        self->SyncTodos();

        State state = State::NETWORK_ERROR;
        {
            std::lock_guard<std::mutex> lock(self->mutex_);
            state = self->snapshot_.state;
        }
        if (state == State::OK || state == State::EMPTY || state == State::AUTH_ERROR) {
            wait_ms = self->refresh_interval_ms_;
        } else {
            wait_ms = kNetworkRetryMs;
        }

        // Discard notifications sent while a request was already in progress.
        ulTaskNotifyTake(pdTRUE, 0);
    }
}

void MemosManager::fetch() {
    const time_t attempt = time(nullptr);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.last_attempt = attempt;
        snapshot_.state = State::LOADING;
        snapshot_.version++;
        sync_job_.pending = false;
    }

    std::string url = base_url_;
    char query[96] = {};
    std::snprintf(query, sizeof(query),
                  "/api/memos?pageSize=%d&orderBy=create_time%%20desc", fetch_limit_);
    url += query;

    HttpGetOutcome response = HttpGet(url, token_);
    const esp_err_t perform_result = response.perform_result;
    const int status_code = response.status_code;

    if (perform_result != ESP_OK) {
        ESP_LOGW(kTag, "Memos 请求失败: %s (HTTP %d)",
                 esp_err_to_name(perform_result), status_code);
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.http_status = status_code;
        snapshot_.state = response.too_large ? State::RESPONSE_TOO_LARGE : State::NETWORK_ERROR;
        snapshot_.version++;
        return;
    }

    auto fail = [&](State state) {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.http_status = status_code;
        snapshot_.state = state;
        snapshot_.version++;
    };

    if (status_code == 401 || status_code == 403) {
        fail(State::AUTH_ERROR);
        ESP_LOGW(kTag, "Memos 认证失败 (HTTP %d)", status_code);
        return;
    }
    if (status_code != 200) {
        fail(State::SERVER_ERROR);
        ESP_LOGW(kTag, "Memos 服务返回 HTTP %d", status_code);
        return;
    }
    if (response.too_large) {
        fail(State::RESPONSE_TOO_LARGE);
        ESP_LOGW(kTag, "Memos 响应超过 %u 字节上限", static_cast<unsigned>(kMaxResponseBytes));
        return;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        fail(State::PARSE_ERROR);
        ESP_LOGW(kTag, "Memos 响应不是有效 JSON");
        return;
    }

    cJSON* memos = cJSON_GetObjectItemCaseSensitive(root, "memos");
    if (!cJSON_IsArray(memos)) {
        cJSON_Delete(root);
        fail(State::PARSE_ERROR);
        ESP_LOGW(kTag, "Memos 响应缺少 memos 数组");
        return;
    }

    std::vector<Item> items;
    std::vector<std::string> raw_ids;
    items.reserve(static_cast<std::size_t>(fetch_limit_));
    const int count = cJSON_GetArraySize(memos);
    for (int i = 0; i < count; ++i) {
        cJSON* memo = cJSON_GetArrayItem(memos, i);
        ParsedMemo parsed;
        if (!ParseMemoObject(memo, &parsed)) continue;
        if (parsed.stable_id) raw_ids.push_back(parsed.id);
        if (static_cast<int>(items.size()) >= fetch_limit_) continue;
        if (parsed.is_public || !parsed.has_content || parsed.text.empty()) {
            continue;
        }
        Item item;
        item.id = parsed.id;
        item.text = std::move(parsed.text);
        item.todo_text = std::move(parsed.todo_text);
        item.has_created_time = parsed.has_created_time;
        item.created_time = parsed.created_time;
        items.push_back(std::move(item));
    }
    const bool raw_list_empty = count == 0;
    cJSON_Delete(root);
    const time_t success_epoch = time(nullptr);
    const uint32_t success_uptime_ms =
        static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
    const std::size_t item_count = items.size();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<memos_tracker::Entry> observed;
        observed.reserve(items.size());
        for (const Item& item : items) {
            memos_tracker::Entry entry;
            entry.id = item.id;
            entry.has_created_time = item.has_created_time;
            entry.created_time = item.created_time;
            observed.push_back(std::move(entry));
        }
        const std::vector<std::size_t> new_indices = tracker_.Observe(observed);
        for (std::size_t index : new_indices) {
            if (index < items.size()) {
                pending_new_items_.push_back(items[index]);
            }
        }
        snapshot_.items = std::move(items);
        snapshot_.state = snapshot_.items.empty() ? State::EMPTY : State::OK;
        snapshot_.last_success = success_epoch;
        snapshot_.last_success_uptime_ms = success_uptime_ms;
        snapshot_.http_status = status_code;
        sync_job_.items = snapshot_.items;
        sync_job_.raw_ids = std::move(raw_ids);
        sync_job_.raw_list_empty = raw_list_empty;
        sync_job_.now_epoch = success_epoch;
        sync_job_.pending = true;
        snapshot_.version++;
    }
    ESP_LOGI(kTag, "Memos 刷新成功: %u 条",
             static_cast<unsigned>(item_count));
}

MemosManager::MemoLookup MemosManager::LookupMemo(
    const std::string& id) const {
    MemoLookup lookup;
    if (!memos_todo::IsUsableSourceId(id)) return lookup;
    const std::string uid = memos_todo::SourceUid(id);
    if (uid.empty()) return lookup;

    const std::string url =
        base_url_ + "/api/memos/" + UrlEncodeSegment(uid);
    HttpGetOutcome response = HttpGet(url, token_);
    if (response.perform_result != ESP_OK) {
        ESP_LOGW(kTag, "Memos 单条查询失败: %s (HTTP %d)",
                 esp_err_to_name(response.perform_result),
                 response.status_code);
        return lookup;
    }
    if (response.status_code == 404) {
        lookup.result = MemoLookup::Result::MISSING;
        return lookup;
    }
    if (response.status_code != 200) {
        ESP_LOGW(kTag, "Memos 单条查询返回 HTTP %d", response.status_code);
        return lookup;
    }
    if (response.too_large) {
        ESP_LOGW(kTag, "Memos 单条响应超过 %u 字节上限",
                 static_cast<unsigned>(kMaxResponseBytes));
        return lookup;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        ESP_LOGW(kTag, "Memos 单条响应不是有效 JSON");
        return lookup;
    }
    ParsedMemo parsed;
    const bool valid = ParseMemoObject(root, &parsed);
    cJSON_Delete(root);
    if (!valid || !parsed.stable_id ||
        (parsed.id != id &&
         memos_todo::SourceUid(parsed.id) != memos_todo::SourceUid(id))) {
        ESP_LOGW(kTag, "Memos 单条响应缺少可验证的资源名称");
        return lookup;
    }

    lookup.result = MemoLookup::Result::FOUND;
    // Keep the identifier shape already stored in NVS. The resource is still
    // the same memo when the server returns the canonical "memos/<uid>" form.
    lookup.item.id = id;
    lookup.item.text = std::move(parsed.text);
    lookup.item.todo_text = std::move(parsed.todo_text);
    lookup.item.has_created_time = parsed.has_created_time;
    lookup.item.created_time = parsed.created_time;
    lookup.eligible = !parsed.is_public && parsed.has_content &&
                      !lookup.item.text.empty();
    return lookup;
}

void MemosManager::SyncTodos() {
    SyncJob job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!sync_job_.pending) return;
        job = std::move(sync_job_);
        sync_job_ = SyncJob{};
    }

    std::vector<memos_todo::SourceMemo> current;
    current.reserve(job.items.size());
    for (const Item& item : job.items) {
        if (!memos_todo::IsUsableSourceId(item.id) || item.text.empty()) {
            continue;
        }
        memos_todo::SourceMemo source;
        source.id = item.id;
        source.text = item.text;
        source.todo_text = item.todo_text;
        source.has_created_time = item.has_created_time;
        source.created_time = item.created_time;
        current.push_back(std::move(source));
    }

    const std::vector<memos_todo::LocalMirror> mirrors =
        memos_todo_store::ReadMirrors();
    const std::vector<std::string> candidates =
        memos_todo::MissingForConfirmation(current, mirrors);
    std::vector<memos_todo::SourceMemo> effective = current;
    std::vector<std::string> removed;

    if (!candidates.empty()) {
        if (job.raw_list_empty) {
            // A successful unfiltered list with zero entries means the account
            // has no memos, so no per-item lookup is needed for confirmation.
            removed = candidates;
        } else {
            std::string control;
            for (const std::string& id : job.raw_ids) {
                if (memos_todo::IsUsableSourceId(id) &&
                    !memos_todo::Contains(candidates, id)) {
                    control = id;
                    break;
                }
            }
            if (control.empty()) {
                for (const std::string& id : job.raw_ids) {
                    if (memos_todo::IsUsableSourceId(id)) {
                        control = id;
                        break;
                    }
                }
            }

            if (control.empty()) {
                ESP_LOGW(kTag,
                         "Memos 自动待办: 最近列表没有可验证的单条记录，本次不删除");
            } else {
                // The same detail endpoint must successfully return a record
                // from the just-fetched list. This prevents an unsupported or
                // wrongly formed detail URL from turning every 404 into a
                // false deletion.
                const MemoLookup control_lookup = LookupMemo(control);
                if (control_lookup.result != MemoLookup::Result::FOUND) {
                    ESP_LOGW(kTag,
                             "Memos 单条查询校验失败，本次不同步删除自动待办");
                } else {
                    for (const std::string& candidate : candidates) {
                        const MemoLookup lookup =
                            candidate == control
                                ? control_lookup
                                : LookupMemo(candidate);
                        if (lookup.result == MemoLookup::Result::MISSING) {
                            removed.push_back(candidate);
                        } else if (lookup.result == MemoLookup::Result::FOUND) {
                            if (!lookup.eligible) {
                                removed.push_back(candidate);
                                continue;
                            }
                            memos_todo::SourceMemo source;
                            source.id = candidate;
                            source.text = lookup.item.text;
                            source.todo_text = lookup.item.todo_text;
                            source.has_created_time =
                                lookup.item.has_created_time;
                            source.created_time = lookup.item.created_time;
                            effective.push_back(std::move(source));
                        }
                    }
                }
            }
        }
    }

    const memos_todo_store::ApplyResult result =
        memos_todo_store::Reconcile(effective, removed, job.now_epoch);
    if (result.storage_error) {
        ESP_LOGE(kTag, "Memos 自动待办同步失败：本地待办存储无法读写");
        return;
    }
    if (result.skipped_for_capacity > 0) {
        ESP_LOGW(kTag, "Memos 自动待办: 本地待办已满，跳过 %d 条",
                 result.skipped_for_capacity);
    }
    if (!result.changed) return;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.version++;
        ++todo_version_;
    }
    ESP_LOGI(kTag, "Memos 自动待办已同步: 新增 %d，更新 %d，删除 %d",
             result.added, result.updated, result.removed);
}
