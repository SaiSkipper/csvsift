#include <string>

#include "check.hpp"
#include "text.hpp"

namespace text = csvsift::text;

TEST(trim_removes_spaces_line_breaks_and_no_break_spaces) {
    CHECK_EQ(text::trim("  a b \t\r\n"), "a b");
    CHECK_EQ(text::trim("\xC2\xA0x\xC2\xA0"), "x");
    CHECK_EQ(text::trim("   "), "");
}

TEST(clean_tidies_spaces_and_drops_invisible_marks) {
    CHECK_EQ(text::clean("  Amman \t  city \n"), "Amman city");
    CHECK_EQ(text::clean("\xE2\x80\x8F" "عمان\xE2\x80\x8B"), "عمان");  // right-to-left mark, zero-width space
    CHECK_EQ(text::clean("a\xC2\xA0\xC2\xA0" "b"), "a b");
    CHECK_EQ(text::clean(""), "");
}

TEST(clean_can_write_arabic_digits_as_latin) {
    CHECK_EQ(text::clean("٠٧٩١٢٣٤٥٦٧", true), "0791234567");
    CHECK_EQ(text::clean("۱۲۳", true), "123");
    CHECK_EQ(text::clean("٠٧٩", false), "٠٧٩");
}

TEST(fold_matches_case_spaces_and_arabic_spelling) {
    CHECK_EQ(text::fold("  Total   Amount "), text::fold("total amount"));
    CHECK_EQ(text::fold("الأردن"), text::fold("الاردن"));
    CHECK_EQ(text::fold("إربد"), "اربد");
    CHECK_EQ(text::fold("مدينة"), "مدينه");
    CHECK_EQ(text::fold("مستشفى"), "مستشفي");
    CHECK_EQ(text::fold("عمّان"), "عمان");     // shadda
    CHECK_EQ(text::fold("مـــدرسة"), "مدرسه");  // tatweel
    CHECK(text::fold("Amman") != text::fold("Aqaba"));
}

TEST(parse_number_reads_plain_and_grouped_numbers) {
    CHECK_EQ(text::parse_number("1250"), 1250.0);
    CHECK_EQ(text::parse_number(" -3.5 "), -3.5);
    CHECK_EQ(text::parse_number("+2"), 2.0);
    CHECK_EQ(text::parse_number(".5"), 0.5);
    CHECK_EQ(text::parse_number("1,250.75"), 1250.75);
    CHECK_EQ(text::parse_number("1,000,000"), 1000000.0);
    CHECK_EQ(text::parse_number("1e3"), 1000.0);
}

TEST(parse_number_reads_arabic_digits_and_separators) {
    CHECK_EQ(text::parse_number("١٢٥٠"), 1250.0);
    CHECK_EQ(text::parse_number("١٬٢٥٠٫٧٥"), 1250.75);
    CHECK_EQ(text::parse_number("-٣٫٥"), -3.5);
    CHECK_EQ(text::parse_number("۱۲"), 12.0);
}

TEST(parse_number_rejects_what_is_not_clearly_a_number) {
    for (const char* bad : {"", "  ", "N/A", "-", "+", "--5", "1,5", "12,34,567", "1,000.5,0", "1.2.3", "$5", "5$",
                            "0x10", "inf", "-inf", "nan", "e5", "1e999", "12abc", "١٢ج"}) {
        if (text::parse_number(bad)) {
            check::fail(__FILE__, __LINE__, std::string("read \"") + bad + "\" as a number");
        }
    }
}

TEST(width_counts_characters_not_bytes) {
    CHECK_EQ(text::width("abc"), 3u);
    CHECK_EQ(text::width("عمان"), 4u);
    CHECK_EQ(text::width(""), 0u);
}

TEST(numbers_are_shown_with_thousands_separators) {
    CHECK_EQ(text::format_number(1234567.5), "1,234,567.5");
    CHECK_EQ(text::format_number(1000), "1,000");
    CHECK_EQ(text::format_number(-1234.567), "-1,234.57");
    CHECK_EQ(text::format_number(999), "999");
    CHECK_EQ(text::format_number(0.25), "0.25");
    CHECK_EQ(text::format_number(-0.001), "0");
    CHECK_EQ(text::format_count(0), "0");
    CHECK_EQ(text::format_count(1234567), "1,234,567");
}

TEST(width_gives_vowel_marks_no_room) {
    CHECK_EQ(text::width("عمّان"), 4u);   // shadda
    CHECK_EQ(text::width("مَدرَسة"), 5u);  // fatha twice
    CHECK_EQ(text::width("e\xCC\x81"), 1u);  // e + combining acute accent
}

TEST(clean_writes_arabic_number_separators_as_latin_too) {
    CHECK_EQ(text::clean("١٬٢٥٠٫٧٥", true), "1,250.75");
    CHECK_EQ(text::clean("١٬٢٥٠٫٧٥"), "١٬٢٥٠٫٧٥");
    CHECK_EQ(text::clean("أ٫ب ٥٫", true), "أ٫ب 5٫");  // only between digits
}
