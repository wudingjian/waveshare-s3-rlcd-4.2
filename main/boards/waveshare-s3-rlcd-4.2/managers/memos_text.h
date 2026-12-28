#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace memos_text {

namespace detail {

inline bool is_ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

inline bool is_ascii_digit(unsigned char c) {
    return c >= '0' && c <= '9';
}

inline bool is_ascii_alnum(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

inline bool is_ascii_punctuation(unsigned char c) {
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') ||
           (c >= '[' && c <= '`') || (c >= '{' && c <= '~');
}

inline void replace_all(std::string& text, const char* from, const char* to) {
    if (!from || !to || from[0] == '\0') return;
    const std::string needle(from);
    const std::string replacement(to);
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        text.replace(pos, needle.size(), replacement);
        pos += replacement.size();
    }
}

inline std::string decode_entities(const std::string& input) {
    std::string text = input;
    replace_all(text, "&nbsp;", " ");
    replace_all(text, "&lt;", "<");
    replace_all(text, "&gt;", ">");
    replace_all(text, "&quot;", "\"");
    replace_all(text, "&#39;", "'");
    replace_all(text, "&#x27;", "'");
    replace_all(text, "&mdash;", "\xE2\x80\x94");
    replace_all(text, "&ndash;", "\xE2\x80\x93");
    replace_all(text, "&hellip;", "\xE2\x80\xA6");
    // Keep this last so an encoded entity such as &amp;lt; becomes &lt;.
    replace_all(text, "&amp;", "&");
    return text;
}

inline std::size_t find_matching(const std::string& text, std::size_t open, char open_ch, char close_ch) {
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\\' && i + 1 < text.size()) {
            ++i;
            continue;
        }
        if (c == static_cast<unsigned char>(open_ch)) {
            ++depth;
        } else if (c == static_cast<unsigned char>(close_ch)) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string::npos;
}

inline bool is_horizontal_rule(const std::string& line) {
    char marker = 0;
    int count = 0;
    for (unsigned char c : line) {
        if (c == ' ' || c == '\t') continue;
        if (c != '-' && c != '*' && c != '_') return false;
        if (marker == 0) marker = static_cast<char>(c);
        if (static_cast<char>(c) != marker) return false;
        ++count;
    }
    return count >= 3;
}

inline std::string trim_ascii(const std::string& text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && is_ascii_space(static_cast<unsigned char>(text[start]))) ++start;
    while (end > start && is_ascii_space(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

inline std::string strip_block_markdown(
    const std::string& input, bool preserve_ordered_lists = false) {
    std::string out;
    out.reserve(input.size());
    bool in_fence = false;
    std::size_t pos = 0;

    while (pos < input.size()) {
        std::size_t eol = input.find('\n', pos);
        if (eol == std::string::npos) eol = input.size();
        std::string line = input.substr(pos, eol - pos);
        pos = (eol == input.size()) ? input.size() : eol + 1;

        line = trim_ascii(line);
        if (line.empty()) continue;

        const bool fence = line.size() >= 3 &&
                           (line.compare(0, 3, "```") == 0 || line.compare(0, 3, "~~~") == 0);
        if (fence) {
            in_fence = !in_fence;
            continue;
        }
        if (in_fence) {
            out += line;
            out.push_back('\n');
            continue;
        }
        if (is_horizontal_rule(line)) continue;

        std::size_t p = 0;
        bool heading = false;
        while (p < line.size()) {
            while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
            if (p >= line.size()) break;

            if (line[p] == '>') {
                ++p;
                continue;
            }

            if (line[p] == '#' && !heading) {
                std::size_t n = 0;
                while (p + n < line.size() && line[p + n] == '#') ++n;
                if (n >= 1 && n <= 6 &&
                    (p + n == line.size() || line[p + n] == ' ' || line[p + n] == '\t')) {
                    p += n;
                    heading = true;
                    continue;
                }
            }

            if ((line[p] == '-' || line[p] == '*' || line[p] == '+') &&
                p + 1 < line.size() && (line[p + 1] == ' ' || line[p + 1] == '\t')) {
                p += 2;
                continue;
            }

            if (is_ascii_digit(static_cast<unsigned char>(line[p]))) {
                std::size_t q = p;
                while (q < line.size() && is_ascii_digit(static_cast<unsigned char>(line[q]))) ++q;
                if (q < line.size() && (line[q] == '.' || line[q] == ')') &&
                    q + 1 < line.size() && (line[q + 1] == ' ' || line[q + 1] == '\t')) {
                    if (preserve_ordered_lists) break;
                    p = q + 2;
                    continue;
                }
            }

            if (line[p] == '[' && p + 2 < line.size() &&
                (line[p + 1] == ' ' || line[p + 1] == 'x' || line[p + 1] == 'X') &&
                line[p + 2] == ']') {
                p += 3;
                if (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
                continue;
            }

            break;
        }

        line = trim_ascii(line.substr(p));
        if (heading) {
            std::size_t end = line.size();
            while (end > 0 && line[end - 1] == '#') --end;
            if (end > 0 && (line[end - 1] == ' ' || line[end - 1] == '\t')) {
                line = trim_ascii(line.substr(0, end));
            } else if (end == 0) {
                line.clear();
            }
        }
        if (!line.empty()) {
            out += line;
            out.push_back('\n');
        }
    }
    return out;
}

inline std::string inline_parse(const std::string& text, int depth);

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline bool decode_utf8(const std::string& text, std::size_t pos, uint32_t& cp, std::size_t& next) {
    if (pos >= text.size()) return false;
    const unsigned char c0 = static_cast<unsigned char>(text[pos]);
    if (c0 < 0x80) {
        cp = c0;
        next = pos + 1;
        return true;
    }
    int extra = 0;
    uint32_t value = 0;
    if ((c0 & 0xE0) == 0xC0) {
        cp = c0 & 0x1F;
        extra = 1;
    } else if ((c0 & 0xF0) == 0xE0) {
        cp = c0 & 0x0F;
        extra = 2;
    } else if ((c0 & 0xF8) == 0xF0) {
        cp = c0 & 0x07;
        extra = 3;
    } else {
        return false;
    }
    if (pos + static_cast<std::size_t>(extra) >= text.size()) return false;
    value = cp;
    for (int i = 1; i <= extra; ++i) {
        const unsigned char ci = static_cast<unsigned char>(text[pos + i]);
        if ((ci & 0xC0) != 0x80) return false;
        value = (value << 6) | (ci & 0x3F);
    }
    cp = value;
    next = pos + static_cast<std::size_t>(extra) + 1;
    return true;
}

inline bool is_unicode_space(uint32_t cp) {
    if (cp == 0x00A0 || cp == 0x1680 || cp == 0x2028 || cp == 0x2029 ||
        cp == 0x202F || cp == 0x205F || cp == 0x3000) {
        return true;
    }
    return cp >= 0x2000 && cp <= 0x200A;
}

inline bool should_drop(uint32_t cp) {
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) return true;
    if (cp > 0xFFFF) return true;  // non-BMP, including color emoji
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x20E3 || cp == 0xFE0E || cp == 0xFE0F ||
        cp == 0xFEFF || cp == 0xFFFD) {
        return true;
    }
    if ((cp >= 0x200E && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) ||
        (cp >= 0x2060 && cp <= 0x206F)) {
        return true;
    }
    // Common symbol / emoji blocks that the 1-bit Puhui fonts do not cover.
    if ((cp >= 0x2600 && cp <= 0x27BF) || (cp >= 0x2B00 && cp <= 0x2BFF)) return true;
    return false;
}

inline std::string normalize_and_filter(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    bool pending_space = false;
    unsigned pending_newlines = 0;
    std::size_t i = 0;
    while (i < input.size()) {
        uint32_t cp = 0;
        std::size_t next = i;
        if (!decode_utf8(input, i, cp, next)) {
            ++i;
            continue;
        }
        // Preserve explicit line breaks so a memo can use multiple lines.
        // Collapse runs of whitespace within a line and keep at most one
        // blank line between paragraphs.
        if (cp == '\n') {
            pending_space = false;
            if (!out.empty() && pending_newlines < 2) ++pending_newlines;
            i = next;
            continue;
        }
        // Only inspect the low byte as ASCII whitespace for actual ASCII
        // code points. CJK characters such as "三" (U+4E09, low byte 0x09)
        // and "张" (U+5F20, low byte 0x20) must not be mistaken for tabs or
        // spaces and silently removed.
        if ((cp <= 0x7F &&
             is_ascii_space(static_cast<unsigned char>(cp))) ||
            is_unicode_space(cp)) {
            pending_space = true;
            i = next;
            continue;
        }
        if (should_drop(cp)) {
            i = next;
            continue;
        }
        if (pending_newlines > 0) {
            out.append(pending_newlines, '\n');
            pending_newlines = 0;
        } else if (pending_space && !out.empty()) {
            out.push_back(' ');
        }
        pending_space = false;
        append_utf8(out, cp);
        i = next;
    }
    return out;
}

inline std::string inline_parse(const std::string& text, int depth) {
    std::string out;
    out.reserve(text.size());

    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);

        if (c == '\\' && i + 1 < text.size() &&
            is_ascii_punctuation(static_cast<unsigned char>(text[i + 1]))) {
            out.push_back(text[i + 1]);
            i += 2;
            continue;
        }

        if (c == '!' && i + 1 < text.size() && text[i + 1] == '[') {
            const std::size_t close = find_matching(text, i + 1, '[', ']');
            if (close != std::string::npos && close + 1 < text.size() && text[close + 1] == '(') {
                const std::size_t end = find_matching(text, close + 1, '(', ')');
                if (end != std::string::npos) {
                    // Images and attachments are intentionally not displayed.
                    out.push_back(' ');
                    i = end + 1;
                    continue;
                }
            }
            out.push_back('!');
            ++i;
            continue;
        }

        if (c == '[') {
            const std::size_t close = find_matching(text, i, '[', ']');
            if (close != std::string::npos && close + 1 < text.size() && text[close + 1] == '(') {
                const std::size_t end = find_matching(text, close + 1, '(', ')');
                if (end != std::string::npos) {
                    const std::string label = text.substr(i + 1, close - i - 1);
                    if (depth < 4) {
                        out += inline_parse(label, depth + 1);
                    } else {
                        out += label;
                    }
                    i = end + 1;
                    continue;
                }
            }
            out.push_back('[');
            ++i;
            continue;
        }

        if (c == '`') {
            std::size_t ticks = 1;
            while (i + ticks < text.size() && text[i + ticks] == '`') ++ticks;
            std::size_t j = i + ticks;
            std::size_t end = std::string::npos;
            while (j < text.size()) {
                if (text[j] == '`') {
                    std::size_t run = 1;
                    while (j + run < text.size() && text[j + run] == '`') ++run;
                    if (run == ticks) {
                        end = j;
                        break;
                    }
                    j += run;
                } else {
                    ++j;
                }
            }
            if (end != std::string::npos) {
                out.append(text, i + ticks, end - (i + ticks));
                i = end + ticks;
                continue;
            }
        }

        if (c == '<') {
            if (text.compare(i, 4, "<!--") == 0) {
                const std::size_t end = text.find("-->", i + 4);
                if (end != std::string::npos) {
                    i = end + 3;
                    continue;
                }
            }
            const std::size_t close = text.find('>', i + 1);
            if (close != std::string::npos) {
                const std::string inner = text.substr(i + 1, close - i - 1);
                if (inner.compare(0, 7, "http://") == 0 || inner.compare(0, 8, "https://") == 0) {
                    // Autolinks carry no separate visible label; omit the URL.
                    out.push_back(' ');
                    i = close + 1;
                    continue;
                }
                if (inner.compare(0, 7, "mailto:") == 0) {
                    out += inner.substr(7);
                    i = close + 1;
                    continue;
                }
                if (!inner.empty() && inner.find('@') != std::string::npos &&
                    inner.find(' ') == std::string::npos && inner.find('<') == std::string::npos) {
                    out += inner;
                    i = close + 1;
                    continue;
                }
                if (!inner.empty() &&
                    (is_ascii_alnum(static_cast<unsigned char>(inner[0])) ||
                     inner[0] == '/' || inner[0] == '!' || inner[0] == '?')) {
                    if (inner == "br" || inner == "br/" || inner == "/br") {
                        out.push_back('\n');
                    }
                    i = close + 1;
                    continue;
                }
            }
        }

        if (c == '*' || c == '_' || c == '~') {
            std::size_t run = 1;
            while (i + run < text.size() && text[i + run] == static_cast<char>(c)) ++run;
            const unsigned char prev = (i > 0) ? static_cast<unsigned char>(text[i - 1]) : ' ';
            const unsigned char next = (i + run < text.size())
                                           ? static_cast<unsigned char>(text[i + run])
                                           : ' ';
            if (!(is_ascii_alnum(prev) && is_ascii_alnum(next))) {
                i += run;
                continue;
            }
            out.append(text, i, run);
            i += run;
            continue;
        }

        out.push_back(static_cast<char>(c));
        ++i;
    }
    return out;
}

}  // namespace detail

inline std::string MarkdownToPlainText(
    const std::string& input, bool preserve_ordered_lists = false) {
    std::string clean;
    clean.reserve(input.size());
    for (char c : input) {
        if (c == '\r' || c == '\0') continue;
        clean.push_back(c);
    }
    std::string blocks =
        detail::strip_block_markdown(clean, preserve_ordered_lists);
    std::string inline_text = detail::inline_parse(blocks, 0);
    std::string decoded = detail::decode_entities(inline_text);
    return detail::normalize_and_filter(decoded);
}

}  // namespace memos_text
