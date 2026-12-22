#include "csv.hpp"

#include <algorithm>
#include <array>

namespace csvsift {

namespace {
constexpr std::size_t kBufferSize = std::size_t{1} << 20;  // read 1 MiB at a time
}

Reader::Reader(std::istream& in, char delimiter) : in_(in), buffer_(kBufferSize) {
    fill();
    const auto byte = [this](std::size_t i) { return static_cast<unsigned char>(buffer_[i]); };
    if (end_ >= 2 && ((byte(0) == 0xFF && byte(1) == 0xFE) || (byte(0) == 0xFE && byte(1) == 0xFF))) {
        throw Error("the file is UTF-16 text (Excel's \"Unicode Text\"); save it as \"CSV UTF-8\" and try again");
    }
    if (end_ >= 3 && byte(0) == 0xEF && byte(1) == 0xBB && byte(2) == 0xBF) {
        pos_ = 3;
        had_bom_ = true;
    }
    char hinted = 0;
    if (end_ - pos_ >= 5 && std::string_view(buffer_.data() + pos_, 4) == "sep=") {
        const char d = buffer_[pos_ + 4];
        const std::size_t after = pos_ + 5;
        const bool line_ends = after == end_ || buffer_[after] == '\n' || buffer_[after] == '\r';
        if (line_ends && (d == ',' || d == ';' || d == '\t' || d == '|')) {
            hinted = d;
            had_sep_line_ = true;
            pos_ = after;
            if (pos_ < end_ && buffer_[pos_] == '\r') {
                ++pos_;
            }
            if (pos_ < end_ && buffer_[pos_] == '\n') {
                ++pos_;
            }
            line_ = 2;
        }
    }
    if (delimiter != 0) {
        delimiter_ = delimiter;
    } else if (hinted != 0) {
        delimiter_ = hinted;
    } else {
        delimiter_ = sniff_delimiter(std::string_view(buffer_.data() + pos_, end_ - pos_));
    }
}

// Replaces the buffer with the next block of input. Only called once the buffer is used up.
bool Reader::fill() {
    in_.read(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
    if (in_.bad()) {  // not the same as the end: what was read so far is only part of the data
        throw Error("can't read the input: it is a folder, or reading it failed halfway");
    }
    end_ = static_cast<std::size_t>(in_.gcount());
    pos_ = 0;
    return end_ > 0;
}

// The next byte without taking it, or -1 at the end of the input.
int Reader::peek() {
    if (pos_ == end_ && !fill()) {
        return -1;
    }
    return static_cast<unsigned char>(buffer_[pos_]);
}

bool Reader::next(Row& row) {
    for (;;) {
        if (peek() < 0) {
            return false;
        }
        record_line_ = line_;
        std::size_t count = 0;
        bool quoted = false;
        for (;;) {
            if (count == row.size()) {
                row.emplace_back();
            }
            std::string& field = row[count++];
            field.clear();
            if (peek() == '"') {
                ++pos_;
                quoted = true;
                read_quoted(field);
            } else {
                read_plain(field);
            }
            // read_plain stops only at the delimiter, a line break or the end of the input.
            const int c = peek();
            if (c < 0) {
                break;
            }
            ++pos_;
            if (c == static_cast<unsigned char>(delimiter_)) {
                continue;
            }
            if (c == '\r' && peek() == '\n') {
                ++pos_;
            }
            ++line_;
            break;
        }
        row.resize(count);
        if (count == 1 && row[0].empty() && !quoted) {
            continue;  // a blank line
        }
        return true;
    }
}

// Appends bytes up to the next delimiter or line break. Scans the buffer directly instead
// of going byte by byte through peek(), which is what makes the reader fast.
void Reader::read_plain(std::string& field) {
    const char delimiter = delimiter_;
    for (;;) {
        if (pos_ == end_ && !fill()) {
            return;
        }
        const char* begin = buffer_.data() + pos_;
        const char* end = buffer_.data() + end_;
        const char* p = begin;
        while (p != end && *p != delimiter && *p != '\n' && *p != '\r') {
            ++p;
        }
        field.append(begin, p);
        pos_ += static_cast<std::size_t>(p - begin);
        if (p != end) {
            return;
        }
    }
}

// Called after the opening quote. Appends everything up to the closing quote, turning ""
// into ", then any text between the closing quote and the delimiter.
void Reader::read_quoted(std::string& field) {
    for (;;) {
        if (pos_ == end_ && !fill()) {
            throw Error("line " + std::to_string(record_line_) + ": a quoted field is never closed");
        }
        const char* begin = buffer_.data() + pos_;
        const char* end = buffer_.data() + end_;
        const char* p = begin;
        while (p != end && *p != '"') {
            if (*p == '\n') {
                ++line_;
            }
            ++p;
        }
        field.append(begin, p);
        pos_ += static_cast<std::size_t>(p - begin);
        if (p == end) {
            continue;
        }
        ++pos_;  // the quote
        if (peek() == '"') {
            ++pos_;
            field.push_back('"');
            continue;
        }
        break;
    }
    read_plain(field);
}

char sniff_delimiter(std::string_view sample) {
    constexpr std::array<char, 4> candidates{',', ';', '\t', '|'};
    std::array<std::size_t, 4> counts{};
    sample.remove_prefix(std::min(sample.find_first_not_of("\r\n"), sample.size()));
    bool quoted = false;
    bool field_start = true;  // only here does a quote open a quoted field, as in Reader
    for (const char c : sample) {
        if (quoted) {
            quoted = c != '"';  // a doubled quote closes and opens again at once
            field_start = !quoted;
            continue;
        }
        if (c == '"' && field_start) {
            quoted = true;
            continue;
        }
        if (c == '\n' || c == '\r') {
            break;
        }
        field_start = false;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            if (c == candidates[i]) {
                ++counts[i];
                field_start = true;
            }
        }
    }
    std::size_t best = 0;
    for (std::size_t i = 1; i < counts.size(); ++i) {
        if (counts[i] > counts[best]) {
            best = i;
        }
    }
    return candidates[best];
}

Writer::Writer(std::ostream& out, char delimiter, bool bom) : out_(out), delimiter_(delimiter) {
    if (bom) {
        out_.write("\xEF\xBB\xBF", 3);
    }
}

void Writer::write(const Row& row) {
    line_.clear();
    if (row.size() == 1 && row[0].empty()) {
        line_ = "\"\"";  // an unquoted empty line would read back as a blank line and vanish
    } else {
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i > 0) {
                line_.push_back(delimiter_);
            }
            put_field(row[i]);
        }
    }
    line_ += "\r\n";
    if (!out_.write(line_.data(), static_cast<std::streamsize>(line_.size()))) {
        throw Error(kCannotWrite);
    }
}

void Writer::write_sep_line() {
    const char line[] = {'s', 'e', 'p', '=', delimiter_, '\r', '\n'};
    out_.write(line, sizeof line);
}

void Writer::put_field(std::string_view field) {
    const char special[] = {delimiter_, '"', '\n', '\r'};
    if (field.find_first_of(std::string_view(special, sizeof special)) == std::string_view::npos) {
        line_ += field;
        return;
    }
    line_.push_back('"');
    for (const char c : field) {
        if (c == '"') {
            line_.push_back('"');
        }
        line_.push_back(c);
    }
    line_.push_back('"');
}

}  // namespace csvsift
