#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// Text helpers for UTF-8 cells. Arabic gets the same care as English: Arabic-Indic digits,
// Arabic number separators and the common spelling variants of Arabic letters.
namespace csvsift::text {

// Removes spaces, tabs, line breaks and no-break spaces from both ends.
std::string_view trim(std::string_view s);

// Tidies one cell: trims it, turns every run of spaces, tabs and line breaks into one space,
// and drops invisible marks (zero-width space, left-to-right and right-to-left marks, byte
// order marks). With latin_digits, Arabic-Indic digits (٠-٩ and ۰-۹) become 0-9,
// and the Arabic separators in a number (٬ ٫) become , and .
std::string clean(std::string_view s, bool latin_digits = false);

// A form for comparing names and values loosely: cleaned, Latin letters in lower case,
// Arabic أ إ آ written as ا, ة as ه, ى as ي, tatweel and short vowel marks removed, Arabic
// digits as 0-9. "  Total Amount" and "total amount" fold to the same text, and so do
// "الأردن" and "الاردن".
std::string fold(std::string_view s);

// Reads a number written like 1250, -3.5, 1,250.75, 1e6 or ١٬٢٥٠٫٧٥. Returns nothing for
// anything else, including an empty cell, "N/A", "1,5" (ambiguous), "inf" and "nan".
std::optional<double> parse_number(std::string_view s);

// Width in a terminal: one per character, not per byte; vowel marks such as the shadda in
// عمّان take none.
std::size_t width(std::string_view s);

// 1234567.5 -> "1,234,567.5", with at most two decimals.
std::string format_number(double value);

// 1234567 -> "1,234,567".
std::string format_count(std::size_t n);

}  // namespace csvsift::text
