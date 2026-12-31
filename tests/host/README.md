# Host validation tests

These tests run without ESP-IDF and need a C++17 host compiler only. They are
kept in the repository as regression tests for the board-level logic and are
not included in firmware images or release packages.

- `provisioning_validation_test.cpp` covers credential fields, URL/host rules,
  NVS merge semantics, and the rule that changing an endpoint needs a new
  secret.
- `memos_text_test.cpp` covers Markdown-to-plain-text cleanup, including
  preserved single-line breaks for multi-line memos.
- `memos_time_test.cpp` covers Memos RFC 3339 `createTime` parsing,
  fractional seconds, numeric timezone offsets, and invalid dates.
- `memos_clock_test.cpp` verifies Memos display times are always converted to
  Beijing time (UTC+8), including a UTC-to-next-day rollover.
- `memos_visibility_test.cpp` verifies PUBLIC and VISIBILITY_PUBLIC are filtered
  while PRIVATE and PROTECTED remain eligible for display.
- `memos_tracker_test.cpp` covers new-entry detection: silent first baseline,
  no alerts for unchanged/edited/re-entering old entries, and single alerts for
  newly created entries (including same-second and initially empty cases).
- `memos_todo_test.cpp` covers numbered Memos splitting, explicit time
  extraction, daily automatic-todo sync and expiry, and the rules that control
  todo row rebuilding and scrolling.
- `weather_advice_test.cpp` covers clothing advice from the forecast
  temperature range, weather condition, and wind.

From the repository root, run all tests with:

```bash
for source in tests/host/*_test.cpp; do
  name=$(basename "$source" .cpp)
  g++ -std=c++17 -Wall -Wextra -Werror \
    -I main/boards/waveshare-s3-rlcd-4.2/managers \
    "$source" -o "/tmp/$name"
  "/tmp/$name"
done
```

NVS persistence and the HTTP flow are verified on the device.
