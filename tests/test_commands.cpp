#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "commands.hpp"
#include "csv.hpp"

using csvsift::Counts;
using csvsift::Reader;
using csvsift::Row;
using csvsift::Writer;

namespace {

struct Result {
    std::string text;
    Counts counts;
};

// Runs a command on `input` the way the tool does: same delimiter and byte order mark out.
Result run(const std::string& input, const std::function<Counts(Reader&, Writer&)>& command) {
    std::istringstream in(input);
    Reader reader(in);
    std::ostringstream out;
    Writer writer(out, reader.delimiter(), reader.had_bom());
    const Counts counts = command(reader, writer);
    return {out.str(), counts};
}

std::string stats_of(const std::string& input) {
    std::istringstream in(input);
    Reader reader(in);
    std::ostringstream out;
    csvsift::stats(reader, out);
    return out.str();
}

Result dedupe(const std::string& input, const std::vector<std::string>& by = {}, bool loose = false) {
    return run(input, [&](Reader& r, Writer& w) { return csvsift::dedupe(r, w, by, loose); });
}

Result filter(const std::string& input, const std::vector<std::string>& conditions, bool any = false) {
    return run(input, [&](Reader& r, Writer& w) { return csvsift::filter(r, w, conditions, any); });
}

Result count(const std::string& input, const std::vector<std::string>& by, bool loose = false,
             std::size_t top = 0) {
    return run(input, [&](Reader& r, Writer& w) { return csvsift::count(r, w, by, loose, top); });
}

const std::string kSales =
    "id,city,amount,date\n"
    "1,Amman,1500,2024-01-10\n"
    "2,إربد,\"1,250.50\",2024-02-01\n"
    "3,عمّان,٧٥٠,2024-02-15\n"
    "4,Aqaba,N/A,2024-03-01\n"
    "5,  amman ,99.5,2024-03-20\n";

}  // namespace

TEST(find_column_by_name_loosely_or_by_number) {
    const Row header{"Order ID", "  Total Amount", "المدينة"};
    CHECK_EQ(csvsift::find_column(header, "Order ID"), 0u);
    CHECK_EQ(csvsift::find_column(header, "total amount"), 1u);
    CHECK_EQ(csvsift::find_column(header, "المدينه"), 2u);
    CHECK_EQ(csvsift::find_column(header, "3"), 2u);
    CHECK_THROWS(csvsift::find_column(header, "4"));
    try {
        csvsift::find_column(header, "price");
        CHECK(false);
    } catch (const csvsift::Error& e) {
        CHECK_EQ(std::string(e.what()), "there is no column 'price'. The columns are: Order ID,   Total Amount, المدينة");
    }
    CHECK_THROWS(csvsift::find_column(Row{"Name", "name "}, "NAME"));  // two loose matches
}

TEST(dedupe_keeps_the_first_of_each_repeated_row) {
    const Result r = dedupe("id,name\n1,a\n2,b\n1,a\n2,b\n3,a\n");
    CHECK_EQ(r.text, "id,name\r\n1,a\r\n2,b\r\n3,a\r\n");
    CHECK_EQ(r.counts.rows_in, 5u);
    CHECK_EQ(r.counts.rows_out, 3u);
}

TEST(dedupe_by_some_columns) {
    const Result r = dedupe("id,phone,name\n1,0791,Sara\n2,0792,Omar\n3,0791,Sara K\n", {"phone"});
    CHECK_EQ(r.text, "id,phone,name\r\n1,0791,Sara\r\n2,0792,Omar\r\n");
}

TEST(dedupe_loose_ignores_case_spaces_and_arabic_spelling) {
    const std::string input = "city\nAmman\n amman \nالأردن\nالاردن\nAqaba\n";
    CHECK_EQ(dedupe(input).counts.rows_out, 5u);
    CHECK_EQ(dedupe(input, {}, true).text, "city\r\nAmman\r\nالأردن\r\nAqaba\r\n");
}

TEST(dedupe_never_confuses_rows_that_join_to_the_same_text) {
    const Result r = dedupe("a,b\nab,c\na,bc\n");
    CHECK_EQ(r.counts.rows_out, 2u);
}

TEST(filter_compares_numbers_as_numbers_in_any_script) {
    const Result r = filter(kSales, {"amount>=750"});
    CHECK_EQ(r.text, "id,city,amount,date\r\n1,Amman,1500,2024-01-10\r\n2,إربد,\"1,250.50\",2024-02-01\r\n3,عمّان,٧٥٠,2024-02-15\r\n");
    CHECK_EQ(r.counts.rows_in, 5u);
    CHECK_EQ(r.counts.rows_out, 3u);
}

TEST(filter_never_passes_text_through_a_number_test) {
    CHECK_EQ(filter(kSales, {"amount>0"}).counts.rows_out, 4u);   // not the N/A row
    CHECK_EQ(filter(kSales, {"amount<0"}).counts.rows_out, 0u);
    CHECK_EQ(filter(kSales, {"amount!=1500"}).counts.rows_out, 4u);  // N/A is not 1500
}

TEST(filter_matches_text_loosely) {
    CHECK_EQ(filter(kSales, {"city=amman"}).counts.rows_out, 2u);  // "Amman" and "  amman "
    CHECK_EQ(filter(kSales, {"city=عمان"}).counts.rows_out, 1u);
    CHECK_EQ(filter(kSales, {"city==Aqaba"}).counts.rows_out, 1u);
    CHECK_EQ(filter(kSales, {"city~MAN"}).counts.rows_out, 2u);
    CHECK_EQ(filter(kSales, {"city!=amman"}).counts.rows_out, 3u);
}

TEST(filter_orders_dates_written_year_first) {
    CHECK_EQ(filter(kSales, {"date>=2024-02-15"}).counts.rows_out, 3u);
    CHECK_EQ(filter(kSales, {"date<2024-02-01"}).counts.rows_out, 1u);
}

TEST(filter_needs_all_conditions_or_any_one) {
    CHECK_EQ(filter(kSales, {"city=amman", "amount>1000"}).counts.rows_out, 1u);
    CHECK_EQ(filter(kSales, {"city=Aqaba", "amount>1000"}, true).counts.rows_out, 3u);
}

TEST(filter_explains_a_condition_it_cannot_read) {
    CHECK_THROWS(filter(kSales, {"amount 100"}));
    CHECK_THROWS(filter(kSales, {">100"}));
    CHECK_THROWS(filter(kSales, {"amount!100"}));
    CHECK_THROWS(filter(kSales, {"price>100"}));
}

TEST(count_lists_each_value_most_common_first) {
    const Result r = count("city,amount\nAqaba,1\nAmman,2\nIrbid,3\nAmman,4\nIrbid,5\nAmman,6\n", {"city"});
    CHECK_EQ(r.text, "city,count,share\r\nAmman,3,50.0%\r\nIrbid,2,33.3%\r\nAqaba,1,16.7%\r\n");
    CHECK_EQ(r.counts.rows_in, 6u);
    CHECK_EQ(r.counts.rows_out, 3u);
    CHECK_EQ(r.counts.distinct, 3u);
}

TEST(count_keeps_first_seen_order_for_equal_counts) {
    const Result r = count("c\nb\na\nb\na\n", {"c"});
    CHECK_EQ(r.text, "c,count,share\r\nb,2,50.0%\r\na,2,50.0%\r\n");
}

TEST(count_loose_groups_spellings_under_the_first_seen) {
    const std::string input = "city\nAmman\n amman \nالأردن\nالاردن\nAMMAN\n";
    CHECK_EQ(count(input, {"city"}).counts.distinct, 5u);
    CHECK_EQ(count(input, {"city"}, true).text, "city,count,share\r\nAmman,3,60.0%\r\nالأردن,2,40.0%\r\n");
}

TEST(count_by_several_columns_and_top) {
    const std::string input = "city,type\nAmman,a\nAmman,b\nAmman,a\nIrbid,a\n";
    const Result r = count(input, {"city", "type"}, false, 1);
    CHECK_EQ(r.text, "city,type,count,share\r\nAmman,a,2,50.0%\r\n");
    CHECK_EQ(r.counts.rows_out, 1u);
    CHECK_EQ(r.counts.distinct, 3u);
}

TEST(count_shows_empty_cells_and_short_rows_as_empty) {
    const Result r = count("a,b\n1,x\n2\n3,\n", {"b"});
    CHECK_EQ(r.text, "b,count,share\r\n,2,66.7%\r\nx,1,33.3%\r\n");
    CHECK_EQ(r.counts.ragged, 1u);
}

TEST(count_needs_a_column) {
    CHECK_THROWS(count("a\n1\n", {}));
    CHECK_THROWS(count("a\n1\n", {"b"}));
}

TEST(select_picks_columns_in_the_given_order) {
    const Result r = run("a,b,c\n1,2,3\n4,5\n", [](Reader& in, Writer& out) {
        return csvsift::select(in, out, {"c", "A"});
    });
    CHECK_EQ(r.text, "c,a\r\n3,1\r\n,4\r\n");
    CHECK_EQ(r.counts.ragged, 1u);
}

TEST(clean_tidies_cells_pads_short_rows_and_drops_empty_ones) {
    const Result r = run(" name , phone ,city\n  Sara  K ,٠٧٩١,Amman\n , \nOmar\n", [](Reader& in, Writer& out) {
        return csvsift::clean(in, out, true);
    });
    CHECK_EQ(r.text, "name,phone,city\r\nSara K,0791,Amman\r\nOmar,,\r\n");
    CHECK_EQ(r.counts.rows_in, 3u);
    CHECK_EQ(r.counts.rows_out, 2u);
    CHECK_EQ(r.counts.ragged, 2u);
}

TEST(output_keeps_the_input_delimiter_and_byte_order_mark) {
    const Result r = dedupe("\xEF\xBB\xBF" "a;b\n1;x,y\n1;x,y\n");
    CHECK_EQ(r.text, "\xEF\xBB\xBF" "a;b\r\n1;x,y\r\n");
}

TEST(stats_describes_every_column) {
    const std::string report = stats_of(kSales);
    CHECK(report.find("rows: 5   columns: 4   delimiter: comma") != std::string::npos);
    CHECK(report.find("amount: 4 of 5 values are numbers; \"N/A\" on line 5 is not.") != std::string::npos);
    CHECK(report.find("mixed   99.5  1,500  3,600   900") != std::string::npos);  // the numbers of a mixed column
    CHECK(report.find("text") != std::string::npos);
}

TEST(stats_gives_min_max_sum_and_mean_of_number_columns) {
    const std::string report = stats_of("id,amount\n1,10\n2,\"1,000\"\n3,٥\n4,\n");
    // column, filled, empty, distinct, type, min, max, sum, mean
    CHECK(report.find("amount       3      1         3  number    5  1,000  1,015  338.33") != std::string::npos);
    if (report.find("338.33") == std::string::npos) {
        std::cerr << report;
    }
}

TEST(stats_reports_rows_with_missing_fields) {
    const std::string report = stats_of("a,b\n1,2\n3\n4,5\n6,7,8\n");
    CHECK(report.find("rows with a different number of fields than the header: 2 (the first on line 3)") !=
          std::string::npos);
}

TEST(an_empty_input_is_an_error) {
    CHECK_THROWS(stats_of(""));
    CHECK_THROWS(dedupe("\n\n"));
}

TEST(filter_compares_codes_digit_by_digit) {
    // A double can't tell these two apart, and 007 is not 7.
    const std::string cards = "id\n41111111111111111112\n41111111111111111113\n";
    CHECK_EQ(filter(cards, {"id=41111111111111111113"}).text, "id\r\n41111111111111111113\r\n");
    CHECK_EQ(filter(cards, {"id!=41111111111111111113"}).text, "id\r\n41111111111111111112\r\n");
    CHECK_EQ(filter("id\n007\n7\n٠٠٧\n", {"id=007"}).text, "id\r\n007\r\n٠٠٧\r\n");
    CHECK_EQ(filter("n\n5\n5.0\n0.5\n", {"n=5"}).text, "n\r\n5\r\n5.0\r\n");
    CHECK_EQ(filter("n\n.5\n0.50\n0\n", {"n=0.5"}).text, "n\r\n.5\r\n0.50\r\n");
    CHECK_EQ(filter("n\n0\n0.0\n1\n", {"n=0"}).text, "n\r\n0\r\n0.0\r\n");
}
