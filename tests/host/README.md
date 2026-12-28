# Host validation tests

These tests run without ESP-IDF and need a C++17 host compiler only:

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

From the repository root:

```bash
g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/provisioning_validation_test.cpp \
  -o /tmp/provisioning_validation_test
/tmp/provisioning_validation_test

g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/memos_text_test.cpp \
  -o /tmp/memos_text_test
/tmp/memos_text_test

g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/memos_time_test.cpp \
  -o /tmp/memos_time_test
/tmp/memos_time_test

g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/memos_clock_test.cpp \
  -o /tmp/memos_clock_test
/tmp/memos_clock_test

g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/memos_visibility_test.cpp \
  -o /tmp/memos_visibility_test
/tmp/memos_visibility_test

g++ -std=c++17 -Wall -Wextra -Werror \
  -I main/boards/waveshare-s3-rlcd-4.2/managers \
  tests/host/memos_tracker_test.cpp \
  -o /tmp/memos_tracker_test
/tmp/memos_tracker_test
```

NVS persistence and the HTTP flow are verified on the device.
