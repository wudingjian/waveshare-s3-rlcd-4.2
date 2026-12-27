#pragma once

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <string>
#include <vector>

// Tracks successful Memos refreshes without any ESP-IDF dependency so the
// "new item" decision can be unit-tested on the host.
//
// The list request is ordered by create_time descending and only returns the
// newest few entries. Newness is therefore based on a creation-time high-water
// mark plus a bounded ID history:
//   * the first successful refresh establishes a baseline and is never "new";
//   * unchanged or edited entries keep their ID and do not alert;
//   * an older item re-entering the top window after a deletion is not new
//     because its creation time is below the high-water mark;
//   * entries created at or after the last observed newest time are new when
//     their ID has not been seen recently (equality also catches several new
//     entries published within the same second).
namespace memos_tracker {

struct Entry {
    std::string id;
    bool has_created_time = false;
    std::time_t created_time = 0;
};

class Tracker {
public:
    // Returns indices in `current` (newest-first API order) that represent
    // newly created memos since the previous successful observation.
    std::vector<std::size_t> Observe(const std::vector<Entry>& current) {
        if (!baseline_established_) {
            for (const Entry& entry : current) {
                if (!entry.id.empty() && !IsSeen(entry.id)) Remember(entry.id);
                if (entry.has_created_time && entry.created_time > high_water_) {
                    high_water_ = entry.created_time;
                }
            }
            baseline_established_ = true;
            return {};
        }

        const std::time_t baseline_high_water = high_water_;
        std::vector<std::size_t> new_indices;
        for (std::size_t i = 0; i < current.size(); ++i) {
            const Entry& entry = current[i];
            const bool known = entry.id.empty() || IsSeen(entry.id);
            bool is_new = false;
            if (!known) {
                is_new = !entry.has_created_time ||
                         entry.created_time >= baseline_high_water;
            }
            if (is_new) new_indices.push_back(i);
            if (!known) Remember(entry.id);
            if (entry.has_created_time && entry.created_time > high_water_) {
                high_water_ = entry.created_time;
            }
        }
        return new_indices;
    }

private:
    static constexpr std::size_t kMaxRememberedIds = 64;

    bool IsSeen(const std::string& id) const {
        return std::find(seen_ids_.begin(), seen_ids_.end(), id) !=
               seen_ids_.end();
    }

    void Remember(const std::string& id) {
        if (seen_ids_.size() >= kMaxRememberedIds) {
            seen_ids_.erase(seen_ids_.begin());
        }
        seen_ids_.push_back(id);
    }

    std::vector<std::string> seen_ids_;
    std::time_t high_water_ = 0;
    bool baseline_established_ = false;
};

}  // namespace memos_tracker
