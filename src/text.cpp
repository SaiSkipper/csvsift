#include "text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <system_error>
#include <utility>

namespace csvsift::text {

namespace {

unsigned char byte(char c) { return static_cast<unsigned char>(c); }

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_ascii_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }

// True when s[i] and s[i + 1] are the bytes a and b (one two-byte UTF-8 character).
bool pair_at(std::string_view s, std::size_t i, unsigned char a, unsigned char b) {
    return i + 1 < s.size() && byte(s[i]) == a && byte(s[i + 1]) == b;
}

// The length of the space character at s[i] (ASCII whitespace or U+00A0 no-break space), or 0.
std::size_t space_at(std::string_view s, std::size_t i) {
    if (is_ascii_space(s[i])) {
        return 1;
    }
    return pair_at(s, i, 0xC2, 0xA0) ? 2 : 0;
}

// The length of an invisible mark at s[i] that clean() drops, or 0: U+200B zero-width space,
// U+200E/U+200F direction marks, U+202A-U+202E and U+2066-U+2069 direction controls and
// U+FEFF byte order mark. All are three bytes in UTF-8.
std::size_t invisible_at(std::string_view s, std::size_t i) {
    if (i + 2 >= s.size()) {
        return 0;
    }
    const unsigned char b0 = byte(s[i]);
    const unsigned char b1 = byte(s[i + 1]);
    const unsigned char b2 = byte(s[i + 2]);
    if (b0 == 0xEF && b1 == 0xBB && b2 == 0xBF) {
        return 3;
    }
    if (b0 == 0xE2 && b1 == 0x80 && (b2 == 0x8B || b2 == 0x8E || b2 == 0x8F || (b2 >= 0xAA && b2 <= 0xAE))) {
        return 3;
    }
    if (b0 == 0xE2 && b1 == 0x81 && b2 >= 0xA6 && b2 <= 0xA9) {
        return 3;
    }
    return 0;
}

// The ASCII digit for the Arabic-Indic digit at s[i] (U+0660-U+0669 or U+06F0-U+06F9), or 0.
char arabic_digit_at(std::string_view s, std::size_t i) {
    if (i + 1 >= s.size()) {
        return 0;
    }
    const unsigned char b0 = byte(s[i]);
    const unsigned char b1 = byte(s[i + 1]);
    if (b0 == 0xD9 && b1 >= 0xA0 && b1 <= 0xA9) {
        return static_cast<char>('0' + (b1 - 0xA0));
    }
    if (b0 == 0xDB && b1 >= 0xB0 && b1 <= 0xB9) {
        return static_cast<char>('0' + (b1 - 0xB0));
    }
    return 0;
}

// Removes thousands separators: "1,250,000.5" becomes "1250000.5". Returns false when the
// commas are not every three digits, because "1,5" may mean one and a half.
bool drop_thousands(std::string& s) {
    const std::size_t dot = s.find('.');
    const std::size_t int_end = dot == std::string::npos ? s.size() : dot;
    if (s.find(',', int_end) != std::string::npos) {
        return false;
    }
    std::size_t group = 0;  // characters since the last comma
    bool after_comma = false;
    for (std::size_t i = 0; i < int_end; ++i) {
        if (s[i] != ',') {
            ++group;
            continue;
        }
        if (group == 0 || group > 3 || (after_comma && group != 3)) {
            return false;
        }
        after_comma = true;
        group = 0;
    }
    if (!after_comma || group != 3) {
        return false;
    }
    s.erase(std::remove(s.begin(), s.end(), ','), s.end());
    return true;
}

// "-1234567.5" -> "-1,234,567.5"
std::string group_thousands(std::string s) {
    const std::size_t begin = (!s.empty() && s[0] == '-') ? 1 : 0;
    std::size_t end = s.find('.');
    if (end == std::string::npos) {
        end = s.size();
    }
    for (std::size_t i = end; i > begin + 3; i -= 3) {
        s.insert(i - 3, 1, ',');
    }
    return s;
}

}  // namespace

std::string_view trim(std::string_view s) {
    std::size_t begin = 0;
    while (begin < s.size()) {
        const std::size_t n = space_at(s, begin);
        if (n == 0) {
            break;
        }
        begin += n;
    }
    std::size_t end = s.size();
    while (end > begin) {
        if (is_ascii_space(s[end - 1])) {
            --end;
        } else if (end - begin >= 2 && byte(s[end - 2]) == 0xC2 && byte(s[end - 1]) == 0xA0) {
            end -= 2;
        } else {
            break;
        }
    }
    return s.substr(begin, end - begin);
}

std::string clean(std::string_view s, bool latin_digits) {
    std::string out;
    out.reserve(s.size());
    bool pending_space = false;  // a space to write before the next visible character
    std::size_t i = 0;
    while (i < s.size()) {
        if (const std::size_t n = space_at(s, i); n > 0) {
            pending_space = !out.empty();
            i += n;
            continue;
        }
        if (const std::size_t n = invisible_at(s, i); n > 0) {
            i += n;
            continue;
        }
        if (pending_space) {
            out.push_back(' ');
            pending_space = false;
        }
        if (latin_digits) {
            if (const char digit = arabic_digit_at(s, i); digit != 0) {
                out.push_back(digit);
                i += 2;
                continue;
            }
            const bool decimal = pair_at(s, i, 0xD9, 0xAB);
            if ((decimal || pair_at(s, i, 0xD9, 0xAC)) && !out.empty() && is_digit(out.back()) && i + 2 < s.size() &&
                (is_digit(s[i + 2]) || arabic_digit_at(s, i + 2) != 0)) {
                out.push_back(decimal ? '.' : ',');
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

std::string fold(std::string_view s) {
    const std::string tidy = clean(s, true);
    std::string out;
    out.reserve(tidy.size());
    std::size_t i = 0;
    while (i < tidy.size()) {
        const unsigned char b0 = byte(tidy[i]);
        if (b0 >= 'A' && b0 <= 'Z') {
            out.push_back(static_cast<char>(b0 - 'A' + 'a'));
            ++i;
            continue;
        }
        if (i + 1 < tidy.size()) {
            const unsigned char b1 = byte(tidy[i + 1]);
            if (b0 == 0xD8 && (b1 == 0xA2 || b1 == 0xA3 || b1 == 0xA5)) {
                out += "\xD8\xA7";  // آ أ إ -> ا
                i += 2;
                continue;
            }
            if (b0 == 0xD8 && b1 == 0xA9) {
                out += "\xD9\x87";  // ة -> ه
                i += 2;
                continue;
            }
            if (b0 == 0xD9 && b1 == 0x89) {
                out += "\xD9\x8A";  // ى -> ي
                i += 2;
                continue;
            }
            if (b0 == 0xD9 && (b1 == 0x80 || (b1 >= 0x8B && b1 <= 0x92))) {
                i += 2;  // tatweel and short vowel marks
                continue;
            }
        }
        out.push_back(tidy[i]);
        ++i;
    }
    return out;
}

std::optional<double> parse_number(std::string_view s) {
    std::string_view t = trim(s);
    bool negative = false;
    if (!t.empty() && (t[0] == '-' || t[0] == '+')) {
        negative = t[0] == '-';
        t.remove_prefix(1);
    }
    if (t.empty()) {
        return std::nullopt;
    }

    // Most cells are plain ASCII numbers; only the others need copying and converting.
    std::string converted;
    const bool plain = std::none_of(t.begin(), t.end(), [](char c) { return c == ',' || byte(c) >= 0x80; });
    if (!plain) {
        converted.reserve(t.size());
        std::size_t i = 0;
        while (i < t.size()) {
            if (const char digit = arabic_digit_at(t, i); digit != 0) {
                converted.push_back(digit);
                i += 2;
            } else if (pair_at(t, i, 0xD9, 0xAB)) {  // ٫ Arabic decimal separator
                converted.push_back('.');
                i += 2;
            } else if (pair_at(t, i, 0xD9, 0xAC)) {  // ٬ Arabic thousands separator
                converted.push_back(',');
                i += 2;
            } else {
                converted.push_back(t[i]);
                ++i;
            }
        }
        if (converted.find(',') != std::string::npos && !drop_thousands(converted)) {
            return std::nullopt;
        }
        t = converted;
    }

    // from_chars would also take "inf", "nan" and "1e5"; only the last is a number here.
    if (t.empty() || !(is_digit(t[0]) || t[0] == '.')) {
        return std::nullopt;
    }
    double value = 0;
    const char* last = t.data() + t.size();
    const auto [stop, error] = std::from_chars(t.data(), last, value);
    if (error != std::errc{} || stop != last || !std::isfinite(value)) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

std::size_t width(std::string_view s) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char b0 = byte(s[i]);
        if ((b0 & 0xC0) == 0x80) {
            continue;  // UTF-8 continuation bytes (10xxxxxx) belong to the character before
        }
        const unsigned char b1 = i + 1 < s.size() ? byte(s[i + 1]) : 0;
        // Marks drawn on the letter before take no room: U+0300-U+036F, and the Arabic
        // short vowels, shadda and sukun U+064B-U+065F and superscript alef U+0670.
        const bool combining = (b0 == 0xCC && b1 >= 0x80) || (b0 == 0xCD && b1 >= 0x80 && b1 <= 0xAF) ||
                               (b0 == 0xD9 && ((b1 >= 0x8B && b1 <= 0x9F) || b1 == 0xB0));
        if (!combining) {
            ++n;
        }
    }
    return n;
}

std::string format_number(double value) {
    char buffer[64];
    if (std::fabs(value) >= 1e15) {
        std::snprintf(buffer, sizeof buffer, "%.6g", value);
        return buffer;
    }
    std::snprintf(buffer, sizeof buffer, "%.2f", value);
    std::string s = buffer;
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    if (s == "-0") {
        s = "0";
    }
    return group_thousands(std::move(s));
}

std::string format_count(std::size_t n) { return group_thousands(std::to_string(n)); }

}  // namespace csvsift::text
