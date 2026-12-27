#include "provisioning_config.h"

#include <esp_err.h>
#include <esp_log.h>
#include <nvs.h>
#include <wifi_manager.h>
#include <wifi_provisioning_extension.h>

#include <mutex>
#include <utility>

namespace provisioning {
namespace {

constexpr const char* kTag = "ProvisioningConfig";
constexpr const char* kWeatherNamespace = "weather";
constexpr const char* kMemosNamespace = "memos";
constexpr const char* kWeatherKeyName = "api_key";
constexpr const char* kWeatherHostName = "api_host";
constexpr const char* kMemosUrlName = "base_url";
constexpr const char* kMemosTokenName = "access_token";

std::mutex g_config_mutex;

struct RawValue {
    bool present = false;
    std::string value;
};

struct PairSnapshot {
    RawValue first;
    RawValue second;
};

struct ServiceSnapshot {
    PairSnapshot weather;
    PairSnapshot memos;
};

class ScopedNvs {
public:
    ScopedNvs() = default;
    ScopedNvs(const ScopedNvs&) = delete;
    ScopedNvs& operator=(const ScopedNvs&) = delete;
    ~ScopedNvs() {
        if (handle != 0) nvs_close(handle);
    }

    esp_err_t Open(const char* name, nvs_open_mode_t mode) {
        return nvs_open(name, mode, &handle);
    }

    nvs_handle_t handle = 0;
};

enum class ReadResult {
    Ok,
    Error,
};

ReadResult ReadRawValue(nvs_handle_t handle, const char* key, RawValue* out) {
    out->present = false;
    out->value.clear();
    if (handle == 0) return ReadResult::Ok;

    std::size_t length = 0;
    esp_err_t err = nvs_get_str(handle, key, nullptr, &length);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ReadResult::Ok;
    if (err != ESP_OK || length == 0) {
        ESP_LOGE(kTag, "NVS read failed: %s (%d)", key, static_cast<int>(err));
        return ReadResult::Error;
    }

    std::string value(length, '\0');
    err = nvs_get_str(handle, key, value.data(), &length);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "NVS read failed: %s (%d)", key, static_cast<int>(err));
        return ReadResult::Error;
    }
    while (!value.empty() && value.back() == '\0') value.pop_back();
    out->present = true;
    out->value = std::move(value);
    return ReadResult::Ok;
}

bool ReadNamespace(const char* namespace_name, const char* first_key,
                   const char* second_key, PairSnapshot* snapshot) {
    ScopedNvs nvs;
    esp_err_t err = nvs.Open(namespace_name, NVS_READONLY);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "NVS namespace open failed: %s (%d)", namespace_name,
                 static_cast<int>(err));
        return false;
    }
    return ReadRawValue(nvs.handle, first_key, &snapshot->first) ==
               ReadResult::Ok &&
           ReadRawValue(nvs.handle, second_key, &snapshot->second) ==
               ReadResult::Ok;
}

bool ReadSnapshot(ServiceSnapshot* snapshot, StoredServiceConfig* current) {
    if (!ReadNamespace(kWeatherNamespace, kWeatherKeyName, kWeatherHostName,
                       &snapshot->weather) ||
        !ReadNamespace(kMemosNamespace, kMemosUrlName, kMemosTokenName,
                       &snapshot->memos)) {
        return false;
    }
    current->weather_api_key = snapshot->weather.first.value;
    current->weather_api_host = snapshot->weather.second.value;
    current->memos_base_url = snapshot->memos.first.value;
    current->memos_access_token = snapshot->memos.second.value;
    return true;
}

esp_err_t SetValue(nvs_handle_t handle, const char* key,
                   const std::string& value) {
    return nvs_set_str(handle, key, value.c_str());
}

bool RestorePair(nvs_handle_t handle, const char* first_key,
                 const char* second_key, const PairSnapshot& snapshot) {
    bool ok = true;
    auto restore = [&](const char* key, const RawValue& old) {
        if (old.present) {
            if (SetValue(handle, key, old.value) != ESP_OK) ok = false;
        } else {
            const esp_err_t err = nvs_erase_key(handle, key);
            if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) ok = false;
        }
    };
    restore(first_key, snapshot.first);
    restore(second_key, snapshot.second);
    if (nvs_commit(handle) != ESP_OK) ok = false;
    return ok;
}

bool WritePair(nvs_handle_t handle, const char* first_key,
               const char* second_key, const std::string& first,
               const std::string& second) {
    return SetValue(handle, first_key, first) == ESP_OK &&
           SetValue(handle, second_key, second) == ESP_OK;
}

void SetError(std::string& error_code, const char* code) {
    error_code = code;
}

}  // namespace

WeatherServiceConfig LoadWeatherServiceConfig() {
    std::lock_guard<std::mutex> lock(g_config_mutex);
    ServiceSnapshot snapshot;
    StoredServiceConfig current;
    if (!ReadSnapshot(&snapshot, &current)) return {};

    const StoredServiceConfig clean = SanitizeStoredWeather(
        current.weather_api_key, current.weather_api_host);
    WeatherServiceConfig result;
    result.api_key = clean.weather_api_key;
    result.api_host = clean.weather_api_host;
    return result;
}

MemosServiceConfig LoadMemosServiceConfig() {
    std::lock_guard<std::mutex> lock(g_config_mutex);
    ServiceSnapshot snapshot;
    StoredServiceConfig current;
    if (!ReadSnapshot(&snapshot, &current)) return {};

    const StoredServiceConfig clean =
        SanitizeStoredMemos(current.memos_base_url, current.memos_access_token);
    MemosServiceConfig result;
    result.base_url = clean.memos_base_url;
    result.access_token = clean.memos_access_token;
    return result;
}

bool ApplyServiceUpdate(const ServiceUpdate& update, UpdateStage stage,
                        std::string& error_code) {
    error_code.clear();
    std::lock_guard<std::mutex> lock(g_config_mutex);

    ServiceSnapshot snapshot;
    StoredServiceConfig current;
    if (!ReadSnapshot(&snapshot, &current)) {
        SetError(error_code, "storage_failed");
        return false;
    }

    const ValidationOutcome outcome = ValidateServiceUpdate(update, current);
    if (!outcome.ok) {
        SetError(error_code, outcome.error_code);
        return false;
    }
    if (stage == UpdateStage::Validate) return true;

    const bool update_weather = outcome.config.update_weather;
    const bool update_memos = outcome.config.update_memos;
    if (!update_weather && !update_memos) return true;

    ScopedNvs weather_nvs;
    ScopedNvs memos_nvs;
    if (update_weather) {
        const esp_err_t err = weather_nvs.Open(kWeatherNamespace, NVS_READWRITE);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "NVS open failed: weather (%d)", static_cast<int>(err));
            SetError(error_code, "storage_failed");
            return false;
        }
    }
    if (update_memos) {
        const esp_err_t err = memos_nvs.Open(kMemosNamespace, NVS_READWRITE);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "NVS open failed: memos (%d)", static_cast<int>(err));
            SetError(error_code, "storage_failed");
            return false;
        }
    }

    bool weather_touched = false;
    bool memos_touched = false;
    const auto rollback = [&]() {
        bool restored = true;
        if (weather_touched) {
            restored = RestorePair(weather_nvs.handle, kWeatherKeyName,
                                   kWeatherHostName, snapshot.weather) &&
                       restored;
        }
        if (memos_touched) {
            restored = RestorePair(memos_nvs.handle, kMemosUrlName,
                                   kMemosTokenName, snapshot.memos) &&
                       restored;
        }
        return restored;
    };

    if (update_weather) {
        weather_touched = true;
        if (!WritePair(weather_nvs.handle, kWeatherKeyName, kWeatherHostName,
                       outcome.config.weather_api_key,
                       outcome.config.weather_api_host)) {
            rollback();
            SetError(error_code, "storage_failed");
            return false;
        }
    }
    if (update_memos) {
        memos_touched = true;
        if (!WritePair(memos_nvs.handle, kMemosUrlName, kMemosTokenName,
                       outcome.config.memos_base_url,
                       outcome.config.memos_access_token)) {
            rollback();
            SetError(error_code, "storage_failed");
            return false;
        }
    }

    if (weather_touched && nvs_commit(weather_nvs.handle) != ESP_OK) {
        rollback();
        SetError(error_code, "storage_failed");
        return false;
    }
    if (memos_touched && nvs_commit(memos_nvs.handle) != ESP_OK) {
        rollback();
        SetError(error_code, "storage_failed");
        return false;
    }

    ESP_LOGI(kTag, "Provisioning service configuration saved: weather=%d memos=%d",
             update_weather ? 1 : 0, update_memos ? 1 : 0);
    return true;
}

void RegisterProvisioningService() {
    WifiManager::GetInstance().SetProvisioningPolicy(
        [](const WifiProvisioningFields& fields, WifiProvisioningAction action,
           std::string& error_code) {
            ServiceUpdate update;
            update.weather_api_key = fields.weather_api_key;
            update.weather_api_host = fields.weather_api_host;
            update.memos_base_url = fields.memos_base_url;
            update.memos_access_token = fields.memos_access_token;
            return ApplyServiceUpdate(
                update,
                action == WifiProvisioningAction::Validate
                    ? UpdateStage::Validate
                    : UpdateStage::Save,
                error_code);
        },
        true);
}

}  // namespace provisioning
