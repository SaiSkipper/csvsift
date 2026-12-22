#include "cli.hpp"

#include <charconv>
#include <exception>
#include <filesystem>
#include <fstream>
#include <new>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include "commands.hpp"
#include "csv.hpp"
#include "text.hpp"

#ifndef CSVSIFT_VERSION
#define CSVSIFT_VERSION "dev"
#endif

namespace csvsift {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view kUsage = R"(csvsift: clean, check and cut CSV files of any size.

  csvsift stats  FILE                          a health check of every column
  csvsift clean  FILE [--latin-digits]         tidy spaces, drop empty rows
  csvsift dedupe FILE [--by COLUMNS] [--loose] remove repeated rows
  csvsift filter FILE --where CONDITION...     keep matching rows
                      [--any]
  csvsift select FILE --columns COLUMNS        keep some columns, in this order
  csvsift count  FILE --by COLUMNS [--loose]   how often each value appears, most common first
                      [--top N]

  FILE                 a CSV file, or - to read standard input
  -o, --output OUT     write the result to OUT instead of standard output
  -d, --delimiter D    the input's delimiter: , ; | or tab (found from the first line if not given)
  --by COLUMNS         dedupe: compare only these columns; count: the columns to count. e.g. --by "Name,Phone"
  --loose              compare ignoring case, extra spaces and Arabic spelling variants (أ/ا, ة/ه, ى/ي)
  --top N              count: only the N most common values
  --where CONDITION    COLUMN op VALUE, op one of = != > >= < <= ~ (contains), e.g. --where "Amount>100"
                       Give it more than once to need all of them, or add --any to need one.
  --latin-digits       write Arabic-Indic digits (٠١٢ ...) as 0-9
  -h, --help           show this
  --version            show the version

Columns can be named loosely ("total amount" finds "Total Amount") or by number (1 = first).
The output keeps the input's delimiter, and its UTF-8 byte order mark and Excel "sep=" line if it had them.
Exit codes: 0 done, 1 a problem with the data or a file, 2 a wrong command line.
)";

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Command {
    std::string name;
    std::string file;
    std::string output;
    char delimiter = 0;
    std::vector<std::string> by;
    std::vector<std::string> where;
    std::vector<std::string> columns;
    bool any = false;
    bool loose = false;
    bool latin_digits = false;
    std::size_t top = 0;
};

std::vector<std::string> split_list(const std::string& list) {
    std::vector<std::string> items;
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = list.find(',', start);
        const std::string_view item = text::trim(std::string_view(list).substr(start, comma - start));
        if (!item.empty()) {
            items.emplace_back(item);
        }
        if (comma == std::string::npos) {
            return items;
        }
        start = comma + 1;
    }
}

char parse_delimiter(const std::string& d) {
    if (d == "," || d == ";" || d == "|") {
        return d[0];
    }
    if (d == "tab" || d == "\\t" || d == "\t") {
        return '\t';
    }
    throw UsageError("the delimiter must be , ; | or tab, not '" + d + "'");
}

std::size_t parse_top(const std::string& n) {
    std::size_t top = 0;
    const char* last = n.data() + n.size();
    const auto [stop, error] = std::from_chars(n.data(), last, top);
    if (n.empty() || error != std::errc{} || stop != last || top == 0) {
        throw UsageError("--top needs a whole number above 0, not '" + n + "'");
    }
    return top;
}

Command parse(const std::vector<std::string>& args) {
    if (args.empty()) {
        throw UsageError("say what to do: stats, clean, dedupe, filter, select or count");
    }
    Command c;
    c.name = args[0];
    if (c.name != "stats" && c.name != "clean" && c.name != "dedupe" && c.name != "filter" && c.name != "select" &&
        c.name != "count") {
        throw UsageError("there is no command '" + c.name + "'; use stats, clean, dedupe, filter, select or count");
    }
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        const auto value = [&]() -> const std::string& {
            if (i + 1 >= args.size()) {
                throw UsageError(a + " needs a value after it");
            }
            return args[++i];
        };
        if (a == "-o" || a == "--output") {
            c.output = value();
        } else if (a == "-d" || a == "--delimiter") {
            c.delimiter = parse_delimiter(value());
        } else if (a == "--by" && (c.name == "dedupe" || c.name == "count")) {
            for (std::string& column : split_list(value())) {
                c.by.push_back(std::move(column));
            }
        } else if (a == "--loose" && (c.name == "dedupe" || c.name == "count")) {
            c.loose = true;
        } else if (a == "--top" && c.name == "count") {
            c.top = parse_top(value());
        } else if (a == "--where" && c.name == "filter") {
            c.where.push_back(value());
        } else if (a == "--any" && c.name == "filter") {
            c.any = true;
        } else if (a == "--columns" && c.name == "select") {
            for (std::string& column : split_list(value())) {
                c.columns.push_back(std::move(column));
            }
        } else if (a == "--latin-digits" && c.name == "clean") {
            c.latin_digits = true;
        } else if (a.size() > 1 && a[0] == '-') {
            throw UsageError("'" + c.name + "' has no option " + a);
        } else if (c.file.empty()) {
            c.file = a;
        } else {
            throw UsageError("one input file at a time; got '" + c.file + "' and '" + a + "'");
        }
    }
    if (c.file.empty()) {
        throw UsageError("give the input file, or - to read standard input");
    }
    if (c.name == "filter" && c.where.empty()) {
        throw UsageError("filter needs at least one --where, like --where \"Amount>100\"");
    }
    if (c.name == "count" && c.by.empty()) {
        throw UsageError("count needs --by, like --by \"City\"");
    }
    if (c.name == "select" && c.columns.empty()) {
        throw UsageError("select needs --columns, like --columns \"Name,Phone\"");
    }
    return c;
}

// Paths arrive as UTF-8. On Windows a std::string path would be read in the old code page,
// which breaks Arabic file names, so go through u8string.
fs::path to_path(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

void report(const Command& c, const Counts& n, std::ostream& err) {
    const std::string read = text::format_count(n.rows_in);
    const std::string written = text::format_count(n.rows_out);
    if (c.name == "dedupe") {
        err << "csvsift: kept " << written << " of " << read << " rows; removed "
            << text::format_count(n.rows_in - n.rows_out) << " repeated\n";
    } else if (c.name == "filter") {
        err << "csvsift: kept " << written << " of " << read << " rows\n";
    } else if (c.name == "select") {
        err << "csvsift: wrote " << written << " rows\n";
    } else if (c.name == "count") {
        err << "csvsift: counted " << read << " rows: " << text::format_count(n.distinct) << " different values";
        if (n.rows_out < n.distinct) {
            err << "; showing the top " << written;
        }
        err << '\n';
    } else {
        err << "csvsift: cleaned " << read << " rows";
        if (n.rows_in != n.rows_out) {
            err << "; dropped " << text::format_count(n.rows_in - n.rows_out) << " that were empty";
        }
        err << '\n';
    }
    if (n.ragged > 0) {
        err << "csvsift: note: " << text::format_count(n.ragged)
            << " rows have a different number of fields than the header";
        if (c.name == "clean") {
            err << "; short ones were padded with empty cells";
        }
        err << '\n';
    }
}

// Runs the command and makes sure everything reached `out`. Returns the counts to report; stats
// has none.
std::optional<Counts> execute(const Command& c, Reader& reader, std::ostream& out) {
    const auto finish = [&out] {
        if (!out.flush()) {
            throw Error(kCannotWrite);
        }
    };
    if (c.name == "stats") {
        stats(reader, out);
        finish();
        return std::nullopt;
    }
    Writer writer(out, reader.delimiter(), reader.had_bom());
    if (reader.had_sep_line()) {
        writer.write_sep_line();
    }
    Counts counts;
    if (c.name == "clean") {
        counts = clean(reader, writer, c.latin_digits);
    } else if (c.name == "dedupe") {
        counts = dedupe(reader, writer, c.by, c.loose);
    } else if (c.name == "filter") {
        counts = filter(reader, writer, c.where, c.any);
    } else if (c.name == "count") {
        counts = count(reader, writer, c.by, c.loose, c.top);
    } else {
        counts = select(reader, writer, c.columns);
    }
    finish();
    return counts;
}

void run(const Command& c, std::istream& in, std::ostream& out, std::ostream& err) {
    std::ifstream file;
    std::istream* source = &in;
    if (c.file != "-") {
        file.open(to_path(c.file), std::ios::binary);
        if (!file) {
            throw Error("can't open '" + c.file + "'");
        }
        source = &file;
    }
    if (c.output.empty()) {
        Reader reader(*source, c.delimiter);
        if (const std::optional<Counts> counts = execute(c, reader, out)) {
            report(c, *counts, err);
        }
        return;
    }

    // Write next to the target and rename at the end: a run that fails halfway never leaves
    // half a file, and an existing file is only replaced by a complete one.
    const fs::path target = to_path(c.output);
    std::error_code ignored;
    if (c.file != "-" && fs::equivalent(target, to_path(c.file), ignored)) {
        throw Error("'" + c.output + "' is the input file; write the result to another file");
    }
    fs::path part = target;
    part += ".part";
    if (c.file != "-" && fs::equivalent(part, to_path(c.file), ignored)) {
        throw Error("'" + c.file + "' has the name csvsift writes to before it is done with '" + c.output +
                    "'; rename it, or choose another output");
    }
    std::optional<Counts> counts;
    try {
        std::ofstream sink(part, std::ios::binary | std::ios::trunc);
        if (!sink) {
            throw Error("can't write '" + c.output + "'");
        }
        Reader reader(*source, c.delimiter);
        counts = execute(c, reader, sink);
        sink.close();
        if (sink.fail()) {
            throw Error("couldn't finish writing '" + c.output + "'; is the disk full?");
        }
    } catch (...) {
        fs::remove(part, ignored);
        throw;
    }
    file.close();
    std::error_code error;
    fs::rename(part, target, error);
    if (error) {
        fs::remove(part, ignored);
        throw Error("can't replace '" + c.output + "': " + error.message());
    }
    if (counts) {
        report(c, *counts, err);
    }
}

}  // namespace

int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out, std::ostream& err) {
    if (!args.empty() && args[0] == "help") {
        out << kUsage;
        return 0;
    }
    for (const std::string& a : args) {
        if (a == "-h" || a == "--help") {
            out << kUsage;
            return 0;
        }
        if (a == "--version") {
            out << "csvsift " << CSVSIFT_VERSION << '\n';
            return 0;
        }
    }
    try {
        run(parse(args), in, out, err);
        return 0;
    } catch (const UsageError& e) {
        err << "csvsift: " << e.what() << "\nRun 'csvsift --help' to see how to use it.\n";
        return 2;
    } catch (const std::bad_alloc&) {
        err << "csvsift: ran out of memory\n";
        return 1;
    } catch (const std::exception& e) {
        err << "csvsift: " << e.what() << '\n';
        return 1;
    }
}

}  // namespace csvsift
