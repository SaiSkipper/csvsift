#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "cli.hpp"

namespace fs = std::filesystem;

namespace {

struct Run {
    int code;
    std::string out;
    std::string err;
};

Run cli(const std::vector<std::string>& args, const std::string& input = "") {
    std::istringstream in(input);
    std::ostringstream out;
    std::ostringstream err;
    const int code = csvsift::run_cli(args, in, out, err);
    return {code, out.str(), err.str()};
}

std::string utf8(const fs::path& path) {
    const std::u8string s = path.u8string();
    std::string bytes;
    for (const char8_t c : s) {
        bytes.push_back(static_cast<char>(c));
    }
    return bytes;
}

// A fresh folder for one test, deleted when the test ends.
struct Folder {
    fs::path path;
    Folder() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("csvsift-test-" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

void write_file(const fs::path& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
}

std::string read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

}  // namespace

TEST(version_and_help) {
    const Run version = cli({"--version"});
    CHECK_EQ(version.code, 0);
    CHECK(contains(version.out, "csvsift "));
    const Run help = cli({"--help"});
    CHECK_EQ(help.code, 0);
    CHECK(contains(help.out, "csvsift dedupe FILE"));
}

TEST(a_wrong_command_line_exits_with_2_and_says_why) {
    CHECK_EQ(cli({}).code, 2);
    CHECK_EQ(cli({"sort", "x.csv"}).code, 2);
    CHECK_EQ(cli({"stats"}).code, 2);
    CHECK_EQ(cli({"stats", "a.csv", "b.csv"}).code, 2);
    CHECK_EQ(cli({"clean", "a.csv", "--loose"}).code, 2);
    CHECK_EQ(cli({"filter", "a.csv"}).code, 2);
    CHECK_EQ(cli({"select", "a.csv"}).code, 2);
    CHECK_EQ(cli({"count", "a.csv"}).code, 2);
    CHECK_EQ(cli({"count", "a.csv", "--by", "x", "--top", "0"}).code, 2);
    CHECK_EQ(cli({"count", "a.csv", "--by", "x", "--top", "five"}).code, 2);
    CHECK_EQ(cli({"filter", "a.csv", "--where", "a=1", "--top", "3"}).code, 2);
    CHECK_EQ(cli({"stats", "a.csv", "-o"}).code, 2);
    CHECK_EQ(cli({"stats", "a.csv", "-d", "x"}).code, 2);
    const Run r = cli({"filter", "a.csv"});
    CHECK(contains(r.err, "filter needs at least one --where"));
    CHECK(contains(r.err, "csvsift --help"));
}

TEST(a_missing_file_exits_with_1) {
    const Run r = cli({"stats", "no-such-file.csv"});
    CHECK_EQ(r.code, 1);
    CHECK_EQ(r.err, "csvsift: can't open 'no-such-file.csv'\n");
}

TEST(reads_standard_input_and_writes_standard_output) {
    const Run r = cli({"dedupe", "-"}, "a,b\n1,2\n1,2\n");
    CHECK_EQ(r.code, 0);
    CHECK_EQ(r.out, "a,b\r\n1,2\r\n");
    CHECK_EQ(r.err, "csvsift: kept 1 of 2 rows; removed 1 repeated\n");
}

TEST(a_given_delimiter_wins_over_the_guess) {
    const Run r = cli({"select", "-", "--columns", "a;b", "-d", "tab"}, "a;b\tc\n1\t2\n");
    CHECK_EQ(r.code, 0);
    CHECK_EQ(r.out, "a;b\r\n1\r\n");
}

TEST(writes_the_output_file_whole_and_leaves_nothing_else) {
    Folder folder;
    const fs::path input = folder.path / "in.csv";
    const fs::path output = folder.path / "out.csv";
    write_file(input, "id,name\n1, Sara \n");
    const Run r = cli({"clean", utf8(input), "-o", utf8(output)});
    CHECK_EQ(r.code, 0);
    CHECK_EQ(read_file(output), "id,name\r\n1,Sara\r\n");
    CHECK(!fs::exists(folder.path / "out.csv.part"));
    CHECK_EQ(r.out, "");
}

TEST(a_failed_run_leaves_no_output_file) {
    Folder folder;
    const fs::path input = folder.path / "in.csv";
    const fs::path output = folder.path / "out.csv";
    write_file(input, "id,name\n1,x\n");
    const Run r = cli({"select", utf8(input), "--columns", "price", "-o", utf8(output)});
    CHECK_EQ(r.code, 1);
    CHECK(contains(r.err, "there is no column 'price'"));
    CHECK(!fs::exists(output));
    CHECK(!fs::exists(folder.path / "out.csv.part"));
}

TEST(refuses_to_write_over_its_own_input) {
    Folder folder;
    const fs::path input = folder.path / "data.csv";
    write_file(input, "a\n1\n1\n");
    const Run r = cli({"dedupe", utf8(input), "-o", utf8(input)});
    CHECK_EQ(r.code, 1);
    CHECK(contains(r.err, "is the input file"));
    CHECK_EQ(read_file(input), "a\n1\n1\n");
}

TEST(opens_files_with_arabic_names) {
    Folder folder;
    const fs::path input = folder.path / fs::path(u8"مبيعات.csv");
    const fs::path output = folder.path / fs::path(u8"نظيف.csv");
    write_file(input, "المدينة,المبلغ\nعمان,٥٠٠\nعمان,٥٠٠\n");
    const Run r = cli({"dedupe", utf8(input), "-o", utf8(output)});
    CHECK_EQ(r.code, 0);
    CHECK_EQ(read_file(output), "المدينة,المبلغ\r\nعمان,٥٠٠\r\n");
}

TEST(stats_on_a_file) {
    Folder folder;
    const fs::path input = folder.path / "sales.csv";
    write_file(input, "id;amount\n1;10\n2;20\n");
    const Run r = cli({"stats", utf8(input)});
    CHECK_EQ(r.code, 0);
    CHECK(contains(r.out, "rows: 2   columns: 2   delimiter: semicolon"));
}

TEST(the_word_help_as_a_value_is_just_a_value) {
    const Run r = cli({"select", "-", "--columns", "help"}, "help,x\n1,2\n");
    CHECK_EQ(r.code, 0);
    CHECK_EQ(r.out, "help\r\n1\r\n");
    CHECK(contains(cli({"help"}).out, "csvsift stats"));
}

TEST(keeps_excels_sep_line_in_the_output) {
    const Run r = cli({"dedupe", "-"}, "sep=;\na;b\n1;2\n1;2\n");
    CHECK_EQ(r.code, 0);
    CHECK_EQ(r.out, "sep=;\r\na;b\r\n1;2\r\n");
}

TEST(a_utf16_file_exits_with_1_and_leaves_no_output) {
    Folder folder;
    const fs::path input = folder.path / "unicode.txt";
    const fs::path output = folder.path / "out.csv";
    write_file(input, std::string("\xFF\xFE" "a\0", 4));
    const Run r = cli({"clean", utf8(input), "-o", utf8(output)});
    CHECK_EQ(r.code, 1);
    CHECK(contains(r.err, "UTF-16"));
    CHECK(!fs::exists(output));
    CHECK(!fs::exists(folder.path / "out.csv.part"));
}

TEST(count_from_standard_input) {
    const Run r = cli({"count", "-", "--by", "city", "--top", "1"}, "city\nAmman\nIrbid\nAmman\n");
    CHECK_EQ(r.code, 0);
    CHECK_EQ(r.out, "city,count,share\r\nAmman,2,66.7%\r\n");
    CHECK_EQ(r.err, "csvsift: counted 3 rows: 2 different values; showing the top 1\n");
}

namespace {

// Takes `room` bytes and then fails, like a disk that fills up.
class FullDisk : public std::streambuf {
public:
    explicit FullDisk(std::size_t room) : room_(room) {}

protected:
    int_type overflow(int_type c) override {
        if (room_ == 0) {
            return traits_type::eof();
        }
        --room_;
        return traits_type::not_eof(c);
    }

private:
    std::size_t room_;
};

// Hands out `text` and then fails, like a drive that is pulled out halfway.
class BrokenDrive : public std::streambuf {
public:
    explicit BrokenDrive(std::string text) : text_(std::move(text)) { setg(text_.data(), text_.data(), text_.data() + text_.size()); }

protected:
    int_type underflow() override { throw std::runtime_error("read error"); }

private:
    std::string text_;
};

}  // namespace

TEST(output_that_cannot_be_written_exits_with_1) {
    for (const std::string command : {"clean", "stats"}) {
        std::istringstream in("a,b\n1,2\n3,4\n");
        FullDisk disk(8);
        std::ostream out(&disk);
        std::ostringstream err;
        CHECK_EQ(csvsift::run_cli({command, "-"}, in, out, err), 1);
        CHECK_EQ(err.str(), "csvsift: couldn't write the result; is the disk full?\n");
    }
}

TEST(input_that_stops_halfway_is_not_taken_for_the_end) {
    Folder folder;
    const fs::path output = folder.path / "out.csv";
    BrokenDrive drive("a,b\n1,2\n");
    std::istream in(&drive);
    std::ostringstream out;
    std::ostringstream err;
    CHECK_EQ(csvsift::run_cli({"clean", "-", "-o", utf8(output)}, in, out, err), 1);
    CHECK(contains(err.str(), "can't read the input"));
    CHECK(!fs::exists(output));
}

TEST(never_uses_its_input_as_the_temporary_file) {
    Folder folder;
    const fs::path input = folder.path / "out.csv.part";
    write_file(input, "a\n1\n");
    const Run r = cli({"clean", utf8(input), "-o", utf8(folder.path / "out.csv")});
    CHECK_EQ(r.code, 1);
    CHECK(contains(r.err, "out.csv.part"));
    CHECK_EQ(read_file(input), "a\n1\n");
}
