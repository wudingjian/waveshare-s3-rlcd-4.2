#include "memos_visibility.h"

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

}  // namespace

int main() {
    Expect(memos_visibility::IsPublicVisibility("PUBLIC"),
           "PUBLIC is filtered");
    Expect(memos_visibility::IsPublicVisibility("public"),
           "public lowercase is filtered");
    Expect(memos_visibility::IsPublicVisibility("PuBlIc"),
           "mixed-case public is filtered");
    Expect(memos_visibility::IsPublicVisibility("VISIBILITY_PUBLIC"),
           "protobuf-prefixed public enum is filtered");
    Expect(!memos_visibility::IsPublicVisibility("PRIVATE"),
           "PRIVATE remains visible");
    Expect(!memos_visibility::IsPublicVisibility("PROTECTED"),
           "PROTECTED remains visible");
    Expect(!memos_visibility::IsPublicVisibility(""),
           "missing visibility is not treated as public");
    Expect(!memos_visibility::IsPublicVisibility("PUBLICITY"),
           "public prefix in another value is not filtered");
    Expect(!memos_visibility::IsPublicVisibility("NOT_PUBLIC"),
           "negative non-public label is not filtered");

    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
