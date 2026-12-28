#include "memos_todo.h"
#include "memos_time.h"

#include <ctime>
#include <iostream>
#include <string>
#include <vector>

using memos_todo::LocalMirror;
using memos_todo::SourceMemo;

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

std::time_t Epoch(const char* rfc3339) {
    std::time_t value = 0;
    if (!memos_time::ParseRfc3339(rfc3339, &value)) {
        std::cerr << "Invalid test timestamp: " << rfc3339 << "\n";
        ++failures;
    }
    return value;
}

SourceMemo Source(const char* id, const char* text, const char* created) {
    SourceMemo source;
    source.id = id;
    source.text = text;
    source.has_created_time = true;
    source.created_time = Epoch(created);
    return source;
}

}  // namespace

int main() {
    {
        Expect(memos_todo::CompactTodoText("  三\n餐\t张 三  ") == "三 餐 张 三",
               "single-line conversion preserves CJK characters");
        Expect(memos_todo::CompactTodoText("a\r\n\r\nb") == "a b",
               "line breaks and repeated ASCII whitespace collapse to one space");
        Expect(memos_todo::CompactTodoText("", 12).empty(),
               "empty memo text stays empty");
        const std::string four = "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89"
                                 "\xE5\x9B\x9B";
        const std::string truncated = memos_todo::CompactTodoText(four, 9);
        Expect(truncated == "\xE4\xB8\x80\xE4\xBA\x8C\xE2\x80\xA6",
               "truncation cuts on a UTF-8 code point and adds an ellipsis");
        Expect(truncated.size() <= 9, "truncated todo respects its byte limit");
        const std::string moderate(200, 'x');
        Expect(memos_todo::CompactTodoText(moderate) == moderate,
               "a 200-byte single-line note is kept in full for scrolling");
        const std::string over_limit(memos_todo::kMaxContentBytes + 1, 'x');
        const std::string clipped = memos_todo::CompactTodoText(over_limit);
        Expect(clipped.size() == memos_todo::kMaxContentBytes &&
                   clipped.compare(clipped.size() - 3, 3,
                                   "\xE2\x80\xA6") == 0,
               "over-limit text ends with an ellipsis at the storage bound");
    }
    {
        const SourceMemo source =
            Source("memos/today", "buy milk", "2026-12-27T16:30:00Z");
        const std::time_t same_beijing_day = Epoch("2026-12-28T04:00:00Z");
        Expect(memos_todo::IsSourceFromToday(source, same_beijing_day),
               "UTC timestamps are compared by Beijing calendar day");
        Expect(!memos_todo::IsSourceFromToday(
                   source, Epoch("2026-12-28T16:00:00Z")),
               "a new Beijing day excludes the previous day's source");
        Expect(!memos_todo::IsSourceFromToday(source, 0),
               "an unsynchronized clock cannot add a source as today's");

        SourceMemo without_time;
        without_time.id = "memos/no-time";
        without_time.text = "unknown date";
        Expect(!memos_todo::IsSourceFromToday(without_time, same_beijing_day),
               "a source without createTime is never treated as today's");
    }
    {
        const SourceMemo source =
            Source("memos/today", "first line\nsecond line",
                   "2026-12-27T16:30:00Z");
        const memos_todo::Plan plan = memos_todo::BuildPlan(
            {source}, {}, 0, {}, {}, Epoch("2026-12-28T04:00:00Z"));
        Expect(plan.additions.size() == 1,
               "a new source created today is added as a todo");
        if (plan.additions.size() == 1) {
            const memos_todo::NewTodo& todo = plan.additions[0];
            Expect(todo.source_id == "memos/today",
                   "the automatic todo keeps the Memos resource name");
            Expect(todo.content == "first line second line",
                   "the automatic todo uses compact plain text");
            Expect(todo.date == "2026-12-28",
                   "the todo date is the source's Beijing date");
            Expect(todo.priority == memos_todo::kImportantPriority,
                   "the automatic todo is marked important");
        }
        Expect(plan.updates.empty(), "a new source has no existing todo to update");
        Expect(plan.removals.empty(), "a new source has no existing todo to remove");
    }
    {
        const memos_todo::Plan plan = memos_todo::BuildPlan(
            {Source("memos/old", "yesterday", "2026-12-26T16:30:00Z")}, {}, 0,
            {}, {}, Epoch("2026-12-28T04:00:00Z"));
        Expect(plan.additions.empty(),
               "an older source entering the window is not added as today's todo");
    }
    {
        const SourceMemo source =
            Source("memos/a", "new\ncontent", "2026-12-27T16:30:00Z");
        const memos_todo::Plan changed = memos_todo::BuildPlan(
            {source}, {{"memos/a", "old content"}}, 1, {}, {},
            Epoch("2026-12-28T04:00:00Z"));
        Expect(changed.additions.empty(),
               "an already mirrored source is not added twice");
        Expect(changed.updates.size() == 1 &&
                   changed.updates[0].source_id == "memos/a" &&
                   changed.updates[0].content == "new content",
               "edited source text updates its automatic todo");

        const memos_todo::Plan unchanged = memos_todo::BuildPlan(
            {source}, {{"memos/a", "new content"}}, 1, {}, {},
            Epoch("2026-12-28T04:00:00Z"));
        Expect(unchanged.updates.empty(),
               "unchanged source text does not rewrite the todo");

        const memos_todo::Plan old_source = memos_todo::BuildPlan(
            {Source("memos/a", "updated", "2026-12-25T16:30:00Z")},
            {{"memos/a", "older local text"}}, 1, {}, {},
            Epoch("2026-12-28T04:00:00Z"));
        Expect(old_source.updates.size() == 1 && old_source.additions.empty(),
               "existing mirrors still follow edits after their day has passed");
    }
    {
        const SourceMemo current =
            Source("memos/a", "a", "2026-12-27T16:30:00Z");
        const std::vector<std::string> missing =
            memos_todo::MissingForConfirmation(
                {current},
                {{"memos/a", "a"},
                 {"memos/outside-window", "b"},
                 {"fallback:123", "c"},
                 {"memos/outside-window", "b"}});
        Expect(missing ==
                   std::vector<std::string>{"memos/outside-window"},
               "only usable automatic mirrors outside the current window need checking");
        Expect(memos_todo::SourceUid("memos/abc") == "abc" &&
                   memos_todo::SourceUid("abc") == "abc",
               "resource names normalize to bare ids for detail requests");
        Expect(!memos_todo::IsUsableSourceId("fallback:123") &&
                   memos_todo::IsUsableSourceId("memos/abc"),
               "fallback notification ids are never used for synchronization");
    }
    {
        Expect(memos_todo::IsPreviousDayMirror(
                   "memos/today", "2026-12-27", "2026-12-28"),
               "an automatic todo from yesterday expires on the next day");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "memos/today", "2026-12-28", "2026-12-28"),
               "today's automatic todo is kept");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "memos/today", "2026-12-29", "2026-12-28"),
               "a future local date is not expired");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "", "2026-12-27", "2026-12-28"),
               "manual todos without a Memos source never expire automatically");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "fallback:123", "2026-12-27", "2026-12-28"),
               "fallback ids cannot trigger date-based deletion");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "memos/today", "bad-date", "2026-12-28"),
               "malformed dates are not treated as expired");
        Expect(!memos_todo::IsPreviousDayMirror(
                   "memos/today", "2026-12-27", "1970-01-01"),
               "an unsynchronized clock does not delete automatic todos");
    }
    {
        const SourceMemo source =
            Source("memos/a", "new text", "2026-12-27T16:30:00Z");
        const memos_todo::Plan removed = memos_todo::BuildPlan(
            {source}, {{"memos/a", "old text"}}, 1, {}, {"memos/a"},
            Epoch("2026-12-28T04:00:00Z"));
        Expect(removed.removals == std::vector<std::string>{"memos/a"} &&
                   removed.updates.empty() && removed.additions.empty(),
               "a confirmed upstream removal wins over update and add");
    }
    {
        const SourceMemo source =
            Source("memos/today", "todays task", "2026-12-27T16:30:00Z");
        const std::time_t now = Epoch("2026-12-28T04:00:00Z");
        const memos_todo::Plan full = memos_todo::BuildPlan(
            {source}, {}, memos_todo::kMaxLocalItems, {}, {}, now);
        Expect(full.additions.empty() && full.skipped_for_capacity == 1,
               "automatic additions never evict or exceed the ten-item limit");

        const memos_todo::Plan one_slot = memos_todo::BuildPlan(
            {source}, {}, memos_todo::kMaxLocalItems - 1, {}, {}, now);
        Expect(one_slot.additions.size() == 1 &&
                   one_slot.skipped_for_capacity == 0,
               "the last free local slot is used by an automatic todo");

        const memos_todo::Plan after_removal = memos_todo::BuildPlan(
            {source}, {{"memos/gone", "old"}}, memos_todo::kMaxLocalItems,
            {}, {"memos/gone"}, now);
        Expect(after_removal.removals.size() == 1 &&
                   after_removal.additions.size() == 1,
               "a removal frees a slot for the same synchronization pass");
    }
    {
        const memos_todo::Plan plan = memos_todo::BuildPlan(
            {Source("memos/today", "task", "2026-12-27T16:30:00Z")}, {}, 0,
            {"memos/today"}, {}, Epoch("2026-12-28T04:00:00Z"));
        Expect(plan.additions.empty(),
               "an entry cleared locally is not immediately re-added");

        const memos_todo::Plan not_cleared = memos_todo::BuildPlan(
            {Source("memos/new", "task", "2026-12-27T16:30:00Z")}, {}, 0,
            {"memos/today"}, {}, Epoch("2026-12-28T04:00:00Z"));
        Expect(not_cleared.additions.size() == 1,
               "local suppression of one memo does not suppress new memos");
    }
    {
        const memos_todo::Plan duplicates = memos_todo::BuildPlan(
            {Source("memos/a", "task", "2026-12-27T16:30:00Z"),
             Source("memos/a", "task", "2026-12-27T16:30:00Z")},
            {}, 0, {}, {}, Epoch("2026-12-28T04:00:00Z"));
        Expect(duplicates.additions.size() == 1,
               "duplicate API entries produce only one automatic todo");
    }

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
