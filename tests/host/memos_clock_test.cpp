#include "memos_clock.h"

#include <ctime>
#include <iostream>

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

}  // namespace

int main() {
    struct tm beijing = {};
    Expect(memos_clock::ToBeijingTime(1798390680, &beijing),
           "UTC epoch converts to Beijing time");
    Expect(beijing.tm_year + 1900 == 2026 && beijing.tm_mon + 1 == 12 &&
               beijing.tm_mday == 28 && beijing.tm_hour == 0 &&
               beijing.tm_min == 58,
           "UTC 16:58 becomes Beijing 00:58 on the next day");

    Expect(memos_clock::ToBeijingTime(1798416900, &beijing),
           "second UTC epoch converts");
    Expect(beijing.tm_year + 1900 == 2026 && beijing.tm_mon + 1 == 12 &&
               beijing.tm_mday == 28 && beijing.tm_hour == 8 &&
               beijing.tm_min == 15,
           "UTC 00:15 becomes Beijing 08:15");

    Expect(!memos_clock::ToBeijingTime(1798416900, nullptr),
           "null output is rejected");

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
