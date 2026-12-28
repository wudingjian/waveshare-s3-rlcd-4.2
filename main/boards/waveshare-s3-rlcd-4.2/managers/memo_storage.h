#pragma once

#include <nvs.h>

#include <cstddef>
#include <string>

// The todo JSON can become larger than an NVS string allows (4000 bytes,
// including its terminator). Store it as a blob instead. The 16 KB NVS
// partition in this project still bounds the value well below the NVS-wide
// 508 KB blob limit; every write reports failure instead of aborting.
//
// Older firmware stored the same JSON under the string key "items". Loads
// still fall back to it, and a successful blob write removes that stale copy.
namespace memo {

constexpr const char* kItemsBlobKey = "items_blob";
constexpr const char* kLegacyItemsKey = "items";
constexpr std::size_t kMaxItemsJsonBytes = 10000;

inline std::string LoadItemsJson() {
    nvs_handle_t handle = 0;
    if (nvs_open("memo", NVS_READONLY, &handle) != ESP_OK) return "";

    std::size_t length = 0;
    esp_err_t err = nvs_get_blob(handle, kItemsBlobKey, nullptr, &length);
    if (err == ESP_OK) {
        std::string value;
        value.resize(length);
        err = nvs_get_blob(handle, kItemsBlobKey, value.data(), &length);
        nvs_close(handle);
        if (err == ESP_OK) return value;
        return "";
    }

    length = 0;
    err = nvs_get_str(handle, kLegacyItemsKey, nullptr, &length);
    if (err != ESP_OK || length == 0) {
        nvs_close(handle);
        return "";
    }
    std::string value;
    value.resize(length);
    err = nvs_get_str(handle, kLegacyItemsKey, value.data(), &length);
    nvs_close(handle);
    if (err != ESP_OK) return "";
    while (!value.empty() && value.back() == '\0') value.pop_back();
    return value;
}

inline bool SaveItemsJson(const std::string& json) {
    if (json.empty() || json.size() > kMaxItemsJsonBytes) return false;

    nvs_handle_t handle = 0;
    if (nvs_open("memo", NVS_READWRITE, &handle) != ESP_OK) return false;
    esp_err_t err = nvs_set_blob(handle, kItemsBlobKey, json.data(), json.size());
    if (err == ESP_OK) {
        const esp_err_t erase_err = nvs_erase_key(handle, kLegacyItemsKey);
        if (erase_err != ESP_OK && erase_err != ESP_ERR_NVS_NOT_FOUND) {
            err = erase_err;
        }
    }
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK;
}

inline bool EraseItems() {
    nvs_handle_t handle = 0;
    if (nvs_open("memo", NVS_READWRITE, &handle) != ESP_OK) return false;
    esp_err_t err = nvs_erase_key(handle, kItemsBlobKey);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) {
        const esp_err_t legacy_err = nvs_erase_key(handle, kLegacyItemsKey);
        if (legacy_err != ESP_OK && legacy_err != ESP_ERR_NVS_NOT_FOUND) {
            err = legacy_err;
        }
    }
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK;
}

}  // namespace memo
