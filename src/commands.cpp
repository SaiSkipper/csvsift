#include "commands.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

#include "text.hpp"

namespace csvsift {

namespace {

Row read_header(Reader& in) {
    Row header;
    if (!in.next(header)) {
        throw Error("the input is empty: there is not even a header line");
    }
    return header;
}

// The cell in column i, or an empty one when the row is too short.
const std::string& cell(const Row& row, std::size_t i) {
    static const std::string empty;
    return i < row.size() ? row[i] : empty;
}

std::string column_name(const Row& header, std::size_t i) {
    if (text::trim(header[i]).empty()) {
        return "(column " + std::to_string(i + 1) + ")";
    }
    return header[i];
}

std::string list_columns(const Row& header) {
    std::string names;
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (i > 0) {
            names += ", ";
        }
        names += column_name(header, i);
    }
    return names;
}

std::vector<std::size_t> find_columns(const Row& header, const std::vector<std::string>& names) {
    std::vector<std::size_t> found;
    found.reserve(names.size());
    for (const std::string& name : names) {
        found.push_back(find_column(header, name));
    }
    return found;
}

// Adds one field to a row key as its length and then its bytes, so that "ab","c" and
// "a","bc" can never be mistaken for each other.
void add_to_key(std::string& key, const std::string& part) {
    const std::size_t size = part.size();
    char size_bytes[sizeof size];
    std::memcpy(size_bytes, &size, sizeof size);
    key.append(size_bytes, sizeof size);
    key += part;
}

void count_ragged(const Row& row, const Row& header, Counts& counts) {
    ++counts.rows_in;
    if (row.size() != header.size()) {
        ++counts.ragged;
    }
}

// ---- stats ----

// Distinct values are counted exactly up to this many per column, then shown as "100,000+",
// so memory stays bounded however big the file is.
constexpr std::size_t kDistinctLimit = 100'000;

struct ColumnStats {
    std::size_t filled = 0;
    std::size_t numbers = 0;  // filled cells that read as numbers
    double min = 0;
    double max = 0;
    double sum = 0;
    std::unordered_set<std::string> distinct;
    bool too_many = false;
    std::string example;  // the first filled cell that isn't a number
    std::size_t example_line = 0;
};

void add_value(ColumnStats& c, const std::string& value, std::size_t line) {
    if (text::trim(value).empty()) {
        return;
    }
    ++c.filled;
    if (!c.too_many) {
        if (c.distinct.size() < kDistinctLimit) {
            c.distinct.insert(value);
        } else if (c.distinct.count(value) == 0) {
            c.too_many = true;
            std::unordered_set<std::string>().swap(c.distinct);  // give the memory back
        }
    }
    if (const std::optional<double> x = text::parse_number(value)) {
        if (c.numbers == 0) {
            c.min = c.max = *x;
        } else {
            c.min = std::min(c.min, *x);
            c.max = std::max(c.max, *x);
        }
        c.sum += *x;
        ++c.numbers;
    } else if (c.example_line == 0) {
        c.example = value;
        c.example_line = line;
    }
}

std::string type_of(const ColumnStats& c) {
    if (c.filled == 0) {
        return "empty";
    }
    if (c.numbers == c.filled) {
        return "number";
    }
    return c.numbers == 0 ? "text" : "mixed";
}

std::string delimiter_name(char d) {
    switch (d) {
        case ',':
            return "comma";
        case ';':
            return "semicolon";
        case '\t':
            return "tab";
        case '|':
            return "pipe";
        default:
            return std::string("'") + d + "'";
    }
}

// Prints rows as aligned columns. The first and fifth columns (names and types) are
// left-aligned, the numbers right-aligned.
void print_table(const std::vector<Row>& table, std::ostream& out) {
    std::vector<std::size_t> widths;
    for (const Row& row : table) {
        widths.resize(std::max(widths.size(), row.size()), 0);
        for (std::size_t i = 0; i < row.size(); ++i) {
            widths[i] = std::max(widths[i], text::width(row[i]));
        }
    }
    for (const Row& row : table) {
        std::string line;
        for (std::size_t i = 0; i < row.size(); ++i) {
            const std::size_t pad = widths[i] - text::width(row[i]);
            const bool left = i == 0 || i == 4;
            if (i > 0) {
                line += "  ";
            }
            if (!left) {
                line.append(pad, ' ');
            }
            line += row[i];
            if (left && i + 1 < row.size()) {
                line.append(pad, ' ');
            }
        }
        out << line << '\n';
    }
}

// ---- filter ----

enum class Op { Equal, NotEqual, Less, LessOrEqual, Greater, GreaterOrEqual, Contains };

struct Condition {
    std::size_t column = 0;
    Op op = Op::Equal;
    std::string value;    // as written
    std::string tidy;     // cleaned, for ordering text
    std::string folded;   // folded, for = != ~
    std::optional<double> number;
    bool code = false;  // digits that name something, like 007 or a card number, not an amount
};

// Codes are compared digit by digit: a double keeps about 15 digits, and has no leading zeros.
bool is_code(const std::string& folded) {
    const bool digits = std::all_of(folded.begin(), folded.end(), [](char c) { return c >= '0' && c <= '9'; });
    return digits && (folded.size() > 15 || (folded.size() > 1 && folded[0] == '0'));
}

Condition parse_condition(const Row& header, const std::string& written) {
    const std::size_t at = written.find_first_of("=!<>~");
    const auto bad = [&written] {
        return Error("can't read the condition '" + written + "'. Write it like Amount>100 or City=Amman");
    };
    if (at == std::string::npos || at == 0) {
        throw bad();
    }
    const bool equals_next = at + 1 < written.size() && written[at + 1] == '=';
    Condition c;
    std::size_t length = equals_next ? 2 : 1;
    switch (written[at]) {
        case '=':
            c.op = Op::Equal;  // = and == both work
            break;
        case '~':
            c.op = Op::Contains;
            length = 1;
            break;
        case '!':
            if (!equals_next) {
                throw bad();
            }
            c.op = Op::NotEqual;
            break;
        case '<':
            c.op = equals_next ? Op::LessOrEqual : Op::Less;
            break;
        default:  // '>'
            c.op = equals_next ? Op::GreaterOrEqual : Op::Greater;
            break;
    }
    c.column = find_column(header, text::trim(std::string_view(written).substr(0, at)));
    c.value = std::string(text::trim(std::string_view(written).substr(at + length)));
    c.tidy = text::clean(c.value);
    c.folded = text::fold(c.value);
    c.number = text::parse_number(c.value);
    c.code = is_code(c.folded);
    return c;
}

template <class T>
bool compare(Op op, const T& a, const T& b) {
    switch (op) {
        case Op::Equal:
            return a == b;
        case Op::NotEqual:
            return !(a == b);
        case Op::Less:
            return a < b;
        case Op::LessOrEqual:
            return !(b < a);
        case Op::Greater:
            return b < a;
        case Op::GreaterOrEqual:
            return !(a < b);
        case Op::Contains:
            break;
    }
    return false;
}

bool matches(const Condition& c, const Row& row) {
    const std::string& value = cell(row, c.column);
    if (c.op == Op::Contains) {
        return text::fold(value).find(c.folded) != std::string::npos;
    }
    const bool equality = c.op == Op::Equal || c.op == Op::NotEqual;
    if (c.number && !(c.code && equality)) {
        const std::optional<double> x = text::parse_number(value);
        if (!x) {
            return c.op == Op::NotEqual;  // "N/A" is not 100, and it is not more or less than 100
        }
        return compare(c.op, *x, *c.number);
    }
    if (equality) {
        return compare(c.op, text::fold(value), c.folded);
    }
    return compare(c.op, text::clean(value), c.tidy);
}

}  // namespace

std::size_t find_column(const Row& header, std::string_view name) {
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (header[i] == name) {
            return i;
        }
    }
    const std::string wanted = text::fold(name);
    std::optional<std::size_t> found;
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (text::fold(header[i]) == wanted) {
            if (found) {
                throw Error("more than one column is called '" + std::string(name) + "': " + column_name(header, *found) +
                            " and " + column_name(header, i));
            }
            found = i;
        }
    }
    if (found) {
        return *found;
    }
    if (!name.empty()) {
        std::size_t number = 0;
        const char* last = name.data() + name.size();
        const auto [stop, error] = std::from_chars(name.data(), last, number);
        if (error == std::errc{} && stop == last && number >= 1 && number <= header.size()) {
            return number - 1;
        }
    }
    throw Error("there is no column '" + std::string(name) + "'. The columns are: " + list_columns(header));
}

void stats(Reader& in, std::ostream& out) {
    const Row header = read_header(in);
    std::vector<ColumnStats> columns(header.size());
    std::size_t rows = 0;
    std::size_t ragged = 0;
    std::size_t first_ragged_line = 0;
    Row row;
    while (in.next(row)) {
        ++rows;
        if (row.size() != header.size() && ragged++ == 0) {
            first_ragged_line = in.line();
        }
        const std::size_t n = std::min(row.size(), header.size());
        for (std::size_t i = 0; i < n; ++i) {
            add_value(columns[i], row[i], in.line());
        }
    }

    out << "rows: " << text::format_count(rows) << "   columns: " << text::format_count(header.size())
        << "   delimiter: " << delimiter_name(in.delimiter()) << '\n';
    if (ragged > 0) {
        out << "rows with a different number of fields than the header: " << text::format_count(ragged)
            << " (the first on line " << first_ragged_line << ")\n";
    }
    out << '\n';

    std::vector<Row> table{{"column", "filled", "empty", "distinct", "type", "min", "max", "sum", "mean"}};
    for (std::size_t i = 0; i < header.size(); ++i) {
        const ColumnStats& c = columns[i];
        const std::string type = type_of(c);
        Row line{column_name(header, i), text::format_count(c.filled), text::format_count(rows - c.filled),
                 c.too_many ? text::format_count(kDistinctLimit) + "+" : text::format_count(c.distinct.size()), type};
        if (c.numbers > 0) {  // "mixed" columns too: the note below names the cell that isn't a number
            line.push_back(text::format_number(c.min));
            line.push_back(text::format_number(c.max));
            line.push_back(text::format_number(c.sum));
            line.push_back(text::format_number(c.sum / static_cast<double>(c.numbers)));
        }
        table.push_back(std::move(line));
    }
    print_table(table, out);

    bool first_note = true;
    for (std::size_t i = 0; i < header.size(); ++i) {
        const ColumnStats& c = columns[i];
        if (type_of(c) != "mixed") {
            continue;
        }
        if (first_note) {
            out << '\n';
            first_note = false;
        }
        out << column_name(header, i) << ": " << text::format_count(c.numbers) << " of "
            << text::format_count(c.filled) << " values are numbers; \"" << c.example << "\" on line "
            << c.example_line << " is not.\n";
    }
}

Counts clean(Reader& in, Writer& out, bool latin_digits) {
    Row header = read_header(in);
    for (std::string& name : header) {
        name = text::clean(name, latin_digits);
    }
    out.write(header);
    Counts counts;
    Row row;
    while (in.next(row)) {
        count_ragged(row, header, counts);
        if (row.size() < header.size()) {
            row.resize(header.size());
        }
        bool filled = false;
        for (std::string& value : row) {
            value = text::clean(value, latin_digits);
            filled = filled || !value.empty();
        }
        if (filled) {
            out.write(row);
            ++counts.rows_out;
        }
    }
    return counts;
}

Counts dedupe(Reader& in, Writer& out, const std::vector<std::string>& by, bool loose) {
    const Row header = read_header(in);
    const std::vector<std::size_t> keys = find_columns(header, by);
    out.write(header);

    std::string key;
    const auto add = [&key, loose](const std::string& value) {
        if (loose) {
            add_to_key(key, text::fold(value));
        } else {
            add_to_key(key, value);
        }
    };

    std::unordered_set<std::string> seen;
    Counts counts;
    Row row;
    while (in.next(row)) {
        count_ragged(row, header, counts);
        key.clear();
        if (keys.empty()) {
            for (const std::string& value : row) {
                add(value);
            }
        } else {
            for (const std::size_t k : keys) {
                add(cell(row, k));
            }
        }
        if (seen.insert(key).second) {
            out.write(row);
            ++counts.rows_out;
        }
    }
    return counts;
}

Counts filter(Reader& in, Writer& out, const std::vector<std::string>& conditions, bool any) {
    const Row header = read_header(in);
    std::vector<Condition> tests;
    tests.reserve(conditions.size());
    for (const std::string& written : conditions) {
        tests.push_back(parse_condition(header, written));
    }
    out.write(header);
    Counts counts;
    Row row;
    while (in.next(row)) {
        count_ragged(row, header, counts);
        const auto passes = [&row](const Condition& c) { return matches(c, row); };
        const bool keep = any ? std::any_of(tests.begin(), tests.end(), passes)
                              : std::all_of(tests.begin(), tests.end(), passes);
        if (keep) {
            out.write(row);
            ++counts.rows_out;
        }
    }
    return counts;
}

Counts count(Reader& in, Writer& out, const std::vector<std::string>& by, bool loose, std::size_t top) {
    const Row header = read_header(in);
    if (by.empty()) {
        throw Error("count needs the columns to count, like --by \"City\"");
    }
    const std::vector<std::size_t> keys = find_columns(header, by);

    struct Group {
        Row values;  // as first seen
        std::size_t rows = 0;
    };
    std::vector<Group> groups;
    std::unordered_map<std::string, std::size_t> index;  // key -> position in groups
    Counts counts;
    std::string key;
    Row row;
    while (in.next(row)) {
        count_ragged(row, header, counts);
        key.clear();
        for (const std::size_t k : keys) {
            const std::string& value = cell(row, k);
            if (loose) {
                add_to_key(key, text::fold(value));
            } else {
                add_to_key(key, value);
            }
        }
        const auto [at, added] = index.try_emplace(key, groups.size());
        if (added) {
            Row values;
            values.reserve(keys.size());
            for (const std::size_t k : keys) {
                values.push_back(cell(row, k));
            }
            groups.push_back({std::move(values), 0});
        }
        ++groups[at->second].rows;
    }
    std::unordered_map<std::string, std::size_t>().swap(index);
    std::stable_sort(groups.begin(), groups.end(),
                     [](const Group& a, const Group& b) { return a.rows > b.rows; });

    Row line;
    for (const std::size_t k : keys) {
        line.push_back(header[k]);
    }
    line.push_back("count");
    line.push_back("share");
    out.write(line);
    counts.distinct = groups.size();
    const std::size_t shown = top == 0 ? groups.size() : std::min(top, groups.size());
    for (std::size_t g = 0; g < shown; ++g) {
        line = groups[g].values;
        line.push_back(std::to_string(groups[g].rows));
        char share[32];
        std::snprintf(share, sizeof share, "%.1f%%",
                      100.0 * static_cast<double>(groups[g].rows) / static_cast<double>(counts.rows_in));
        line.push_back(share);
        out.write(line);
        ++counts.rows_out;
    }
    return counts;
}

Counts select(Reader& in, Writer& out, const std::vector<std::string>& columns) {
    const Row header = read_header(in);
    const std::vector<std::size_t> picked = find_columns(header, columns);
    Row line(picked.size());
    for (std::size_t k = 0; k < picked.size(); ++k) {
        line[k] = header[picked[k]];
    }
    out.write(line);
    Counts counts;
    Row row;
    while (in.next(row)) {
        count_ragged(row, header, counts);
        for (std::size_t k = 0; k < picked.size(); ++k) {
            line[k] = cell(row, picked[k]);
        }
        out.write(line);
        ++counts.rows_out;
    }
    return counts;
}

}  // namespace csvsift
