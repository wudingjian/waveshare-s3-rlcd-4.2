#include "memos_tracker.h"

#include <ctime>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using memos_tracker::Entry;
using memos_tracker::Tracker;

namespace {

int failures = 0;
int checks = 0;

void Expect(bool condition, const char* name) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

Entry Timed(std::string id, std::time_t created) {
    Entry entry;
    entry.id = std::move(id);
    entry.has_created_time = true;
    entry.created_time = created;
    return entry;
}

}  // namespace

int main() {
    {
        Tracker tracker;
        Expect(tracker.Observe({Timed("a", 100), Timed("b", 90)}).empty(),
               "first refresh establishes a silent baseline");
        Expect(tracker.Observe({Timed("a", 100), Timed("b", 90)}).empty(),
               "unchanged entries produce no notification");
        Expect(tracker.Observe({Timed("c", 110), Timed("a", 100),
                                Timed("b", 90)}) ==
                   std::vector<std::size_t>{0},
               "a newly created newest entry is reported");
    }
    {
        Tracker tracker;
        tracker.Observe({Timed("a", 100), Timed("b", 90), Timed("c", 80)});
        Expect(tracker.Observe({Timed("a", 100), Timed("b", 90)}).empty(),
               "removing an old entry is not new");
        Expect(tracker.Observe({Timed("a", 100), Timed("b", 90),
                                Timed("c", 80)}).empty(),
               "a previously seen old entry re-entering the window is not new");
    }
    {
        Tracker tracker;
        tracker.Observe({Timed("a", 100)});
        Expect(tracker.Observe({Timed("a", 100), Timed("same-second", 100)}) ==
                   std::vector<std::size_t>{1},
               "same-second new entry is reported when its id is unseen");
        Expect(tracker.Observe({Timed("a", 100), Timed("same-second", 100)})
                   .empty(),
               "same-second entry is reported only once");
    }
    {
        Tracker tracker;
        Expect(tracker.Observe({}).empty(),
               "first successful empty refresh establishes a baseline");
        Expect(tracker.Observe({Timed("first", 50)}) ==
                   std::vector<std::size_t>{0},
               "entry after an initially empty list is new");
    }
    {
        Tracker tracker;
        tracker.Observe({Timed("a", 100)});
        Entry no_time;
        no_time.id = "no-time";
        Expect(tracker.Observe({no_time, Timed("a", 100)}) ==
                   std::vector<std::size_t>{0},
               "new entry without timestamp is reported");
        Expect(tracker.Observe({no_time, Timed("a", 100)}).empty(),
               "entry without timestamp is reported only once");
    }
    {
        Tracker tracker;
        tracker.Observe({Timed("a", 100), Timed("b", 90)});
        Expect(tracker.Observe({Timed("a", 100), Timed("old", 89)}).empty(),
               "previously unseen but older backfill is not a new memo");
        Expect(tracker.Observe({Timed("later", 101), Timed("a", 100)}) ==
                   std::vector<std::size_t>{0},
               "later new memo after backfill is reported");
    }
    {
        Tracker tracker;
        tracker.Observe({Timed("a", 100)});
        std::vector<Entry> no_ids;
        no_ids.push_back(Entry{});
        Expect(tracker.Observe(no_ids).empty(),
               "entry without a usable id never triggers a notification");
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
