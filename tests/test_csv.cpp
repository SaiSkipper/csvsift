#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "csv.hpp"

using csvsift::Reader;
using csvsift::Row;
using csvsift::Writer;

namespace {

std::vector<Row> read_all(const std::string& text, char delimiter = 0) {
    std::istringstream in(text);
    Reader reader(in, delimiter);
    std::vector<Row> rows;
    Row row;
    while (reader.next(row)) {
        rows.push_back(row);
    }
    return rows;
}

std::string write_all(const std::vector<Row>& rows, char delimiter = ',') {
    std::ostringstream out;
    Writer writer(out, delimiter);
    for (const Row& row : rows) {
        writer.write(row);
    }
    return out.str();
}

}  // namespace

TEST(reads_plain_rows) {
    const auto rows = read_all("name,city\nSara,Amman\nOmar,Irbid\n");
    CHECK_EQ(rows, (std::vector<Row>{{"name", "city"}, {"Sara", "Amman"}, {"Omar", "Irbid"}}));
}

TEST(reads_quoted_fields_with_commas_quotes_and_line_breaks) {
    const auto rows = read_all("name,note\n\"Smith, J\",\"said \"\"hi\"\"\nthen left\"\n");
    CHECK_EQ(rows.size(), 2u);
    CHECK_EQ(rows[1], (Row{"Smith, J", "said \"hi\"\nthen left"}));
}

TEST(reads_every_kind_of_line_end_and_a_missing_last_one) {
    CHECK_EQ(read_all("a,b\r\n1,2\r\n"), (std::vector<Row>{{"a", "b"}, {"1", "2"}}));
    CHECK_EQ(read_all("a,b\r1,2\r"), (std::vector<Row>{{"a", "b"}, {"1", "2"}}));
    CHECK_EQ(read_all("a,b\n1,2"), (std::vector<Row>{{"a", "b"}, {"1", "2"}}));
}

TEST(keeps_empty_fields) {
    CHECK_EQ(read_all("a,,c\n,,\nx,y,\n"), (std::vector<Row>{{"a", "", "c"}, {"", "", ""}, {"x", "y", ""}}));
}

TEST(skips_blank_lines_but_not_a_quoted_empty_field) {
    CHECK_EQ(read_all("a\n\n\r\n1\n\"\"\n"), (std::vector<Row>{{"a"}, {"1"}, {""}}));
}

TEST(skips_a_byte_order_mark_and_remembers_it) {
    std::istringstream in("\xEF\xBB\xBFid,name\n1,x\n");
    Reader reader(in);
    Row row;
    CHECK(reader.next(row));
    CHECK_EQ(row, (Row{"id", "name"}));
    CHECK(reader.had_bom());
}

TEST(keeps_arabic_text_as_it_is) {
    const auto rows = read_all("الاسم,المدينة\nسارة,عمّان\n");
    CHECK_EQ(rows[1], (Row{"سارة", "عمّان"}));
}

TEST(keeps_a_stray_quote_inside_an_unquoted_field) {
    CHECK_EQ(read_all("size\n15\" screen\n")[1], (Row{"15\" screen"}));
}

TEST(finds_the_delimiter_from_the_first_line) {
    CHECK_EQ(csvsift::sniff_delimiter("a;b;c\n1,5;2;3"), ';');
    CHECK_EQ(csvsift::sniff_delimiter("a\tb\tc\n"), '\t');
    CHECK_EQ(csvsift::sniff_delimiter("a|b\n"), '|');
    CHECK_EQ(csvsift::sniff_delimiter("\"x,y,z\";b\n"), ';');  // commas inside quotes don't count
    CHECK_EQ(csvsift::sniff_delimiter("single\n"), ',');
    CHECK_EQ(read_all("a;b\n1,5;2\n")[1], (Row{"1,5", "2"}));
}

TEST(an_unclosed_quote_is_an_error_with_its_line) {
    std::istringstream in("a,b\n1,2\n3,\"never closed\n");
    Reader reader(in);
    Row row;
    reader.next(row);
    reader.next(row);
    try {
        reader.next(row);
        CHECK(false);
    } catch (const csvsift::Error& e) {
        CHECK_EQ(std::string(e.what()), "line 3: a quoted field is never closed");
    }
}

TEST(counts_lines_inside_quoted_fields) {
    std::istringstream in("a\n\"one\ntwo\"\nb\n");
    Reader reader(in);
    Row row;
    reader.next(row);
    reader.next(row);
    CHECK_EQ(reader.line(), 2u);
    reader.next(row);
    CHECK_EQ(reader.line(), 4u);
}

// Fields cross the 1 MiB block boundary at many different points, including between the
// two quotes of "" and between \r and \n.
TEST(fields_split_across_read_blocks_come_out_whole) {
    std::string text;
    const int rows = 120'000;
    for (int i = 0; i < rows; ++i) {
        text += std::to_string(i) + ",\"say \"\"hi\"\", ok\",tail\r\n";
    }
    std::istringstream in(text);
    Reader reader(in);
    Row row;
    int count = 0;
    bool all_right = true;
    while (reader.next(row)) {
        all_right = all_right && row == Row{std::to_string(count), "say \"hi\", ok", "tail"};
        ++count;
    }
    CHECK_EQ(count, rows);
    CHECK(all_right);
}

TEST(writer_quotes_only_what_needs_it) {
    CHECK_EQ(write_all({{"a", "b c", "d,e", "say \"hi\"", "two\nlines"}}),
             "a,b c,\"d,e\",\"say \"\"hi\"\"\",\"two\nlines\"\r\n");
    CHECK_EQ(write_all({{"a;b", "c,d"}}, ';'), "\"a;b\";c,d\r\n");
}

TEST(writer_keeps_a_lone_empty_field) {
    CHECK_EQ(write_all({{""}}), "\"\"\r\n");
    CHECK_EQ(read_all(write_all({{"x"}, {""}, {"y"}})), (std::vector<Row>{{"x"}, {""}, {"y"}}));
}

TEST(writer_can_start_with_a_byte_order_mark) {
    std::ostringstream out;
    Writer writer(out, ',', true);
    writer.write({"x"});
    CHECK_EQ(out.str(), "\xEF\xBB\xBFx\r\n");
}

TEST(what_is_written_reads_back_the_same) {
    const std::vector<Row> rows{{"id", "note"}, {"1", "a, \"b\"\r\nc"}, {"2", ""}, {"3", "عربي"}};
    CHECK_EQ(read_all(write_all(rows)), rows);
}

TEST(refuses_utf16_files_with_a_clear_message) {
    for (const std::string& start : {std::string("\xFF\xFE", 2), std::string("\xFE\xFF", 2)}) {
        std::istringstream in(start + std::string("a\0,\0b\0", 6));
        try {
            Reader reader(in);
            CHECK(false);
        } catch (const csvsift::Error& e) {
            CHECK(std::string(e.what()).find("CSV UTF-8") != std::string::npos);
        }
    }
}

TEST(reads_excels_sep_line_as_the_delimiter_not_as_data) {
    std::istringstream in("\xEF\xBB\xBFsep=;\r\nname;amount\r\nSara;1,5\r\n");
    Reader reader(in);
    Row row;
    CHECK(reader.next(row));
    CHECK_EQ(row, (Row{"name", "amount"}));
    CHECK_EQ(reader.line(), 2u);
    CHECK(reader.next(row));
    CHECK_EQ(row, (Row{"Sara", "1,5"}));
    CHECK_EQ(reader.delimiter(), ';');
    CHECK(reader.had_sep_line());
    CHECK(reader.had_bom());
}

TEST(a_first_line_that_only_looks_like_a_sep_line_is_data) {
    CHECK_EQ(read_all("sep=x\n1\n"), (std::vector<Row>{{"sep=x"}, {"1"}}));
    CHECK_EQ(read_all("sep=;a\n1\n")[0], (Row{"sep=", "a"}));
}

TEST(writer_writes_a_sep_line) {
    std::ostringstream out;
    Writer writer(out, ';');
    writer.write_sep_line();
    writer.write({"a", "b"});
    CHECK_EQ(out.str(), "sep=;\r\na;b\r\n");
}

TEST(finds_the_delimiter_after_blank_lines_and_stray_quotes) {
    CHECK_EQ(csvsift::sniff_delimiter("\n\r\na;b\n1;2\n"), ';');
    CHECK_EQ(csvsift::sniff_delimiter("Size 5\" x,y;b;c\n"), ';');  // a quote inside a field is only text
    CHECK_EQ(csvsift::sniff_delimiter("\"a;\"\";;\",b\n"), ',');
}
