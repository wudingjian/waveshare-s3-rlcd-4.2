#include "memos_manager.h"

#include "application.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "memos_text.h"
#include "memos_time.h"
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
    }

    std::string url = base_url_;
    char query[96] = {};
    std::snprintf(query, sizeof(query),
                  "/api/memos?pageSize=%d&orderBy=create_time%%20desc", fetch_limit_);
    url += query;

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
        ESP_LOGW(kTag, "Memos HTTP 客户端初始化失败");
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.state = State::NETWORK_ERROR;
        snapshot_.version++;
        return;
    }

    const std::string authorization = "Bearer " + token_;
    bool header_error = false;
    header_error |= esp_http_client_set_header(client, "Authorization", authorization.c_str()) != ESP_OK;
    header_error |= esp_http_client_set_header(client, "Accept", "application/json") != ESP_OK;
    header_error |= esp_http_client_set_header(client, "User-Agent", "ESP32-RLCD-Memos/1.0") != ESP_OK;
    if (header_error) {
        esp_http_client_cleanup(client);
        ESP_LOGW(kTag, "Memos 请求头设置失败");
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.state = State::NETWORK_ERROR;
        snapshot_.version++;
        return;
    }

    const esp_err_t perform_result = esp_http_client_perform(client);
    const int status_code = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (perform_result != ESP_OK) {
        ESP_LOGW(kTag, "Memos 请求失败: %s (HTTP %d)",
                 esp_err_to_name(perform_result), status_code);
        std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.http_status = status_code;
        snapshot_.state = context.too_large ? State::RESPONSE_TOO_LARGE : State::NETWORK_ERROR;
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
    if (context.too_large) {
        fail(State::RESPONSE_TOO_LARGE);
        ESP_LOGW(kTag, "Memos 响应超过 %u 字节上限", static_cast<unsigned>(kMaxResponseBytes));
        return;
    }

    cJSON* root = cJSON_Parse(context.body.c_str());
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
    items.reserve(static_cast<std::size_t>(fetch_limit_));
    const int count = cJSON_GetArraySize(memos);
    for (int i = 0; i < count && static_cast<int>(items.size()) < fetch_limit_; ++i) {
        cJSON* memo = cJSON_GetArrayItem(memos, i);
        if (!memo || !cJSON_IsObject(memo)) continue;
        cJSON* visibility =
            cJSON_GetObjectItemCaseSensitive(memo, "visibility");
        if (cJSON_IsString(visibility) && visibility->valuestring &&
            memos_visibility::IsPublicVisibility(visibility->valuestring)) {
            continue;
        }
        cJSON* content = cJSON_GetObjectItemCaseSensitive(memo, "content");
        if (!cJSON_IsString(content) || !content->valuestring) continue;

        std::string plain = memos_text::MarkdownToPlainText(content->valuestring);
        if (plain.empty()) continue;
        Item item;
        item.text = std::move(plain);
        cJSON* name = cJSON_GetObjectItemCaseSensitive(memo, "name");
        if (cJSON_IsString(name) && name->valuestring) {
            item.id = name->valuestring;
        }
        cJSON* created = cJSON_GetObjectItemCaseSensitive(memo, "createTime");
        if (cJSON_IsString(created) && created->valuestring) {
            std::time_t created_time = 0;
            if (memos_time::ParseRfc3339(created->valuestring, &created_time)) {
                item.has_created_time = true;
                item.created_time = created_time;
            }
        }
        if (item.id.empty()) {
            item.id = FallbackMemoId(item.text, item.has_created_time,
                                     item.created_time);
        }
        items.push_back(std::move(item));
    }
    cJSON_Delete(root);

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
        snapshot_.last_success = time(nullptr);
        snapshot_.last_success_uptime_ms =
            static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
        snapshot_.http_status = status_code;
        snapshot_.version++;
    }
    ESP_LOGI(kTag, "Memos 刷新成功: %u 条",
             static_cast<unsigned>(getSnapshot().items.size()));
}
