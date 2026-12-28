#pragma once

#include <cstddef>
#include <string>

// Memos exposes visibility as a JSON enum string, normally PUBLIC or PRIVATE
// (newer versions may also use PROTECTED). Public memos must never reach the
// display cache or new-entry notification tracker.
namespace memos_visibility {

inline bool EqualsIgnoreCase(const std::string& value, const char* expected) {
    if (!expected) return false;
    std::size_t i = 0;
    for (; i < value.size() && expected[i] != '\0'; ++i) {
        unsigned char actual = static_cast<unsigned char>(value[i]);
        unsigned char wanted = static_cast<unsigned char>(expected[i]);
        if (actual >= 'A' && actual <= 'Z') actual = actual - 'A' + 'a';
        if (wanted >= 'A' && wanted <= 'Z') wanted = wanted - 'A' + 'a';
        if (actual != wanted) return false;
    }
    return i == value.size() && expected[i] == '\0';
}

inline bool IsPublicVisibility(const std::string& visibility) {
    return EqualsIgnoreCase(visibility, "PUBLIC") ||
           EqualsIgnoreCase(visibility, "VISIBILITY_PUBLIC");
}

}  // namespace memos_visibility
