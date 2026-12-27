#include "memos_time.h"

#include <iostream>
#include <string>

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

bool Parses(const std::string& text, std::time_t expected) {
    std::time_t actual = 0;
    return memos_time::ParseRfc3339(text, &actual) && actual == expected;
}

}  // namespace

int main() {
    constexpr std::time_t kReference = 1798416900;
    Expect(Parses("2026-12-28T00:15:00Z", kReference), "UTC timestamp");
    Expect(Parses("2026-12-28t00:15:00z", kReference), "lowercase UTC markers");
    Expect(Parses("2026-12-28T00:15:00.987654321Z", kReference),
           "fractional seconds");
    Expect(Parses("2026-12-28T08:15:00+08:00", kReference),
           "positive numeric offset");
    Expect(Parses("2026-12-27T18:45:00-05:30", kReference),
           "negative numeric offset");
    Expect(Parses("2024-02-29T12:34:56Z", 1709210096), "leap day");
    Expect(Parses("1970-01-01T00:00:00Z", 0), "Unix epoch");

    std::time_t parsed = 0;
    Expect(!memos_time::ParseRfc3339("", &parsed), "empty timestamp");
    Expect(!memos_time::ParseRfc3339("2026-12-28T00:15:00", &parsed),
           "missing timezone");
    Expect(!memos_time::ParseRfc3339("2026-02-30T00:15:00Z", &parsed),
           "invalid month day");
    Expect(!memos_time::ParseRfc3339("2025-02-29T00:15:00Z", &parsed),
           "non-leap February 29");
    Expect(!memos_time::ParseRfc3339("2026-12-28T24:15:00Z", &parsed),
           "invalid hour");
    Expect(!memos_time::ParseRfc3339("2026-12-28T00:15:00.Z", &parsed),
           "empty fractional seconds");
    Expect(!memos_time::ParseRfc3339("2026-12-28T00:15:00+25:00", &parsed),
           "invalid offset");
    Expect(!memos_time::ParseRfc3339("2026-12-28T00:15:00Zextra", &parsed),
           "trailing data");
    Expect(!memos_time::ParseRfc3339("2026-12-28T00:15:00Z", nullptr),
           "null output");

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
