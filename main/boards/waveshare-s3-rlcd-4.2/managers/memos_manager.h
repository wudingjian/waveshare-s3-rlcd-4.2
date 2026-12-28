#pragma once

#include <atomic>
#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "memos_tracker.h"

class MemosManager {
public:
    enum class State {
        NOT_CONFIGURED,
        LOADING,
        OK,
        EMPTY,
        NETWORK_ERROR,
        AUTH_ERROR,
        SERVER_ERROR,
        PARSE_ERROR,
        RESPONSE_TOO_LARGE,
    };

    struct Item {
        std::string id;
        std::string text;
        bool has_created_time = false;
        std::time_t created_time = 0;
    };

    struct Snapshot {
        State state = State::NOT_CONFIGURED;
        std::vector<Item> items;
        uint32_t version = 0;
        time_t last_success = 0;
        uint32_t last_success_uptime_ms = 0;
        time_t last_attempt = 0;
        int http_status = 0;
    };

    static MemosManager& getInstance();

    void start();
    void requestRefreshIfDue();
    Snapshot getSnapshot() const;
    uint32_t getVersion() const;
    std::vector<Item> takeNewItems();

private:
    MemosManager();
    MemosManager(const MemosManager&) = delete;
    MemosManager& operator=(const MemosManager&) = delete;

    static void AutoRefreshTask(void* arg);
    void fetch();

    mutable std::mutex mutex_;
    Snapshot snapshot_;
    std::vector<Item> pending_new_items_;
    memos_tracker::Tracker tracker_;
    std::string base_url_;
    std::string token_;
    int fetch_limit_ = 5;
    uint32_t refresh_interval_ms_ = 10U * 60U * 1000U;
    std::atomic<TaskHandle_t> task_handle_{nullptr};
    std::atomic<bool> started_{false};
};
