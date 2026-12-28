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
        // Plain text for todo splitting. Unlike the display text, ordered
        // list markers such as "1. " are kept so a numbered sequence can be
        // turned into separate todo rows without changing the Memos page.
        std::string todo_text;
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
    void requestRefreshNow();
    Snapshot getSnapshot() const;
    uint32_t getVersion() const;
    uint32_t getTodoVersion() const;
    std::vector<Item> takeNewItems();

private:
    MemosManager();
    MemosManager(const MemosManager&) = delete;
    MemosManager& operator=(const MemosManager&) = delete;

    static void AutoRefreshTask(void* arg);
    void fetch();
    void SyncTodos();

    struct MemoLookup {
        enum class Result { FOUND, MISSING, UNKNOWN };
        Result result = Result::UNKNOWN;
        Item item;
        bool eligible = false;
    };

    struct SyncJob {
        bool pending = false;
        std::vector<Item> items;
        std::vector<std::string> raw_ids;
        bool raw_list_empty = false;
        std::time_t now_epoch = 0;
    };

    MemoLookup LookupMemo(const std::string& id) const;

    mutable std::mutex mutex_;
    Snapshot snapshot_;
    std::vector<Item> pending_new_items_;
    SyncJob sync_job_;
    uint32_t todo_version_ = 1;
    memos_tracker::Tracker tracker_;
    std::string base_url_;
    std::string token_;
    int fetch_limit_ = 5;
    uint32_t refresh_interval_ms_ = 10U * 60U * 1000U;
    std::atomic<TaskHandle_t> task_handle_{nullptr};
    std::atomic<bool> started_{false};
};
