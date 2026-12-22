#pragma once

#include <cstddef>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace csvsift {

using Row = std::vector<std::string>;

// A problem with the input data or a file. The command line tool prints it and exits with 1.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr const char* kCannotWrite = "couldn't write the result; is the disk full?";

// Reads CSV records one at a time, so a file of any size needs only a small, fixed buffer.
//
// It follows RFC 4180: a field in double quotes may hold the delimiter, line breaks and
// doubled quotes (""), and lines may end in \n, \r\n or \r. Where Excel is lenient, so is
// this: a stray quote inside an unquoted field is kept as text. A UTF-8 byte order mark at
// the start is skipped, so is Excel's "sep=;" line, and blank lines are ignored.
// UTF-16 files are refused with a clear message instead of being read as garbage.
class Reader {
public:
    // A delimiter of 0 means: look at the first line and pick ',' ';' tab or '|'.
    explicit Reader(std::istream& in, char delimiter = 0);

    // Reads the next record into `row`, reusing its strings to avoid new allocations.
    // Returns false at the end of the input. Throws Error if a quoted field is never closed or
    // the input can't be read.
    bool next(Row& row);

    char delimiter() const { return delimiter_; }
    bool had_bom() const { return had_bom_; }
    // True when the file started with Excel's "sep=;" line, which names the delimiter.
    bool had_sep_line() const { return had_sep_line_; }
    // The line the last record started on, counting from 1.
    std::size_t line() const { return record_line_; }

private:
    bool fill();
    int peek();
    void read_plain(std::string& field);
    void read_quoted(std::string& field);

    std::istream& in_;
    std::vector<char> buffer_;
    std::size_t pos_ = 0;  // next byte to read in buffer_
    std::size_t end_ = 0;  // bytes of buffer_ that hold data
    std::size_t line_ = 1;
    std::size_t record_line_ = 0;
    char delimiter_ = ',';
    bool had_bom_ = false;
    bool had_sep_line_ = false;
};

// The delimiter (',' ';' tab or '|') that appears most often in the first record of
// `sample`, not counting those inside quotes. ',' when there is none. Blank lines before it are
// skipped, as Reader does.
char sniff_delimiter(std::string_view sample);

// Writes records with RFC 4180 quoting and \r\n line ends.
class Writer {
public:
    // With `bom`, starts the output with a UTF-8 byte order mark, which Excel needs to show
    // Arabic text correctly.
    explicit Writer(std::ostream& out, char delimiter = ',', bool bom = false);
    // Throws Error when the output takes no more, so a full disk stops the run.
    void write(const Row& row);
    // Writes Excel's "sep=X" line, which makes Excel split on this delimiter whatever its settings.
    void write_sep_line();

private:
    void put_field(std::string_view field);

    std::ostream& out_;
    std::string line_;
    char delimiter_;
};

}  // namespace csvsift
