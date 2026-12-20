#pragma once

#include <cstddef>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "csv.hpp"

// The five jobs. Each reads the header and then every row from a Reader, so the same code
// runs on a 10 GB file, on standard input and on a string in a test.
namespace csvsift {

// Finds a column by name: exactly, then loosely (see text::fold), then by its number
// (1 is the first). Throws Error listing the columns there are.
std::size_t find_column(const Row& header, std::string_view name);

struct Counts {
    std::size_t rows_in = 0;   // data rows read, the header not counted
    std::size_t rows_out = 0;  // data rows written
    std::size_t ragged = 0;    // rows with a different number of fields than the header
};

// Prints a health check of every column: how many cells are filled and distinct, whether
// the values are numbers, and the min, max, sum and mean of the numbers in each column.
// For a column that mixes numbers and text, names the first cell that isn't a number.
void stats(Reader& in, std::ostream& out);

// Tidies every cell (see text::clean), pads short rows to the header's width and drops
// rows left empty.
Counts clean(Reader& in, Writer& out, bool latin_digits);

// Keeps the first of each set of equal rows. `by` limits the comparison to some columns;
// `loose` compares folded values (see text::fold) instead of the exact text.
Counts dedupe(Reader& in, Writer& out, const std::vector<std::string>& by, bool loose);

// Keeps the rows that meet every condition, or any one of them with `any`. A condition is
// "column op value", op one of = != > >= < <= and ~ (contains). Numbers compare as numbers,
// other text compares loosely for = != ~ and as text for the others (which orders dates
// written 2024-03-01 correctly). A cell that isn't a number never passes a number test.
Counts filter(Reader& in, Writer& out, const std::vector<std::string>& conditions, bool any);

// Writes only the named columns, in the order given.
Counts select(Reader& in, Writer& out, const std::vector<std::string>& columns);

}  // namespace csvsift
