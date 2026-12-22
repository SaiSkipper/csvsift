# csvsift

[![ci](https://github.com/SaiSkipper/csvsift/actions/workflows/ci.yml/badge.svg)](https://github.com/SaiSkipper/csvsift/actions/workflows/ci.yml)

Clean, check and cut CSV files of any size from the command line. One small C++20 program
with no dependencies. It reads the file once, keeps memory low however big the file is, and
handles Arabic as well as English.

Exports from shop systems, CRMs and banks are often too big for Excel, which stops at
1,048,576 rows. pandas loads the whole file into memory. And the data is messy: stray
spaces, repeated rows, numbers written with Arabic digits, rows with a missing cell.
csvsift does the usual clean-up jobs, one command each.

| command | what it does |
|---|---|
| `stats` | a health check of every column: filled, empty, distinct values, numbers or text, min / max / sum / mean, and the first cell that breaks a number column |
| `clean` | trims cells, turns runs of spaces and line breaks into one space, removes invisible marks, drops empty rows, pads short rows; `--latin-digits` writes ٠١٢ as 012 and ١٬٢٥٠٫٧٥ as 1,250.75 |
| `dedupe` | keeps the first of each repeated row, comparing whole rows or `--by` some columns; `--loose` ignores case, extra spaces and Arabic spelling variants (أ/ا, ة/ه, ى/ي) |
| `filter` | keeps rows that meet conditions like `--where "amount>500"` or `--where "city=عمان"` |
| `select` | keeps some columns, in the order given |
| `count` | how often each value of a column appears, most common first, with its share; `--loose` groups spellings of the same value, `--top N` keeps the N most common |

## Examples

[`examples/sales.csv`](examples/sales.csv) has ten orders with typical problems:

```text
order_id,date,city,customer,amount
1001,2024-03-01,Amman,Sara Khalil,"1,250.00"
1002,2024-03-01,إربد,عمر حداد,٧٥٠
1003,2024-03-02, Amman ,Lina  Saleh,320.5
1002,2024-03-01,إربد,عمر حداد,٧٥٠
1004,2024-03-03,العقبة,Yazan Odeh,N/A
...
```

The health check reads `1,250.00` and `٧٥٠` as numbers and points at the cell that isn't one:

```text
$ csvsift stats examples/sales.csv
rows: 10   columns: 5   delimiter: comma

column    filled  empty  distinct  type      min       max       sum     mean
order_id      10      0         8  number  1,001     1,008    10,041  1,004.1
date          10      0         6  text
city          10      0         8  text
customer      10      0         8  text
amount         9      1         7  mixed   320.5  2,100.75  6,886.75   860.84

amount: 8 of 9 values are numbers; "N/A" on line 6 is not.
```

Remove repeated orders, including one that differs only by extra spaces:

```text
$ csvsift dedupe examples/sales.csv --loose -o orders.csv
csvsift: kept 8 of 10 rows; removed 2 repeated
```

Big orders from Amman, however the city was typed:

```text
$ csvsift filter examples/sales.csv --where "city=amman" --where "amount>500"
order_id,date,city,customer,amount
1001,2024-03-01,Amman,Sara Khalil,"1,250.00"
1005,2024-03-03,amman,Sara Khalil,980
csvsift: kept 2 of 10 rows
```

How many orders came from each city, counting `Amman`, ` Amman ` and `amman` as one:

```text
$ csvsift count examples/sales.csv --by city --loose
city,count,share
Amman,4,40.0%
إربد,2,20.0%
العقبة,1,10.0%
الزرقاء,1,10.0%
مادبا,1,10.0%
Irbid,1,10.0%
csvsift: counted 10 rows: 6 different values
```

A command reads standard input when the file is `-` and writes standard output without `-o`,
so commands chain:

```sh
csvsift clean export.csv --latin-digits | csvsift dedupe - --by "phone" -o contacts.csv
```

Run `csvsift --help` for every option.

## Speed

1,000,000 sales rows (53 MB), the same jobs done by csvsift and by pandas with
[`bench/bench.py`](bench/bench.py). Both kept exactly the same rows in every job. Measured on
a GitHub Actions Ubuntu runner, fastest of three runs:

| job | csvsift | pandas | csvsift memory | pandas memory |
|---|---:|---:|---:|---:|
| stats | 0.34 s | 0.76 s | 24 MB | 209 MB |
| dedupe | 1.00 s | 2.24 s | 179 MB | 433 MB |
| filter `amount>5000` | 0.27 s | 1.23 s | 11 MB | 209 MB |
| select 3 columns | 0.35 s | 0.94 s | 11 MB | 211 MB |

`filter`, `select` and `clean` keep only the current row in memory, so their memory doesn't
grow with the file. `dedupe` has to remember each distinct row it has seen, `count` each
distinct value, and `stats` counts distinct values exactly up to 100,000 per column. To measure it again: Actions → ci →
Run workflow, with the benchmark box ticked.

## Build

You need CMake 3.20 or newer and a C++20 compiler. CI builds with GCC on Ubuntu and with
MSVC on Windows.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

The program is `build/csvsift` (`build\Release\csvsift.exe` on Windows). Every CI run also
keeps the built program for Linux and Windows for 30 days: open the run under Actions and
download it from Artifacts.

## How it works

- **Streaming.** [`Reader`](src/csv.hpp) reads 1 MiB at a time and hands out one row at a
  time, reusing the same strings. It scans each block for the next delimiter instead of going
  byte by byte, which is where the speed comes from.
- **Real-world CSV.** Quoted fields may hold commas, line breaks and doubled quotes
  (RFC 4180). Lines may end in `\n`, `\r\n` or `\r`. A UTF-8 byte order mark and Excel's `sep=;`
  first line are understood and written back, so Excel still shows Arabic correctly and splits
  the columns right. UTF-16 files (Excel's "Unicode Text") are refused with a message saying
  to save them as CSV UTF-8, instead of being read as garbage. The delimiter (`,` `;` tab `|`) is found
  from the first line, so files that Excel saved with `;` (its default in many countries) work too.
- **Numbers as people write them.** `1,250.75`, `-3.5` and `١٬٢٥٠٫٧٥` are numbers. `1,5`,
  `N/A` and `$5` are not, and a text cell never passes a number test such as `amount>0`.
  Codes are not amounts: `id=007` doesn't match 7, and two 20-digit account numbers that differ
  in the last digit are different.
- **Safe output.** The result goes to `OUT.part`, which is renamed to `OUT` only once it is
  complete. csvsift refuses to write over the file it is reading, and a full disk or input that
  breaks off halfway is an error, never a short result that looks whole.
- **Exit codes** for scripts: 0 done, 1 a problem with the data or a file, 2 a wrong command
  line.

## Tests

74 tests cover the parser (including fields that cross the 1 MiB block boundary), the
number and Arabic text rules, every command, and the whole command line run in the same
process, Arabic file names included. CI builds with warnings as errors on GCC and MSVC, runs
the tests under AddressSanitizer and UndefinedBehaviorSanitizer, and runs the examples above
with the real program. The tests use a small harness in [`tests/check.hpp`](tests/check.hpp),
so nothing needs downloading.

## Layout

| path | what's there |
|---|---|
| `src/csv.hpp` | `Reader` and `Writer` |
| `src/text.hpp` | cell tidying, loose matching, reading numbers |
| `src/commands.hpp` | the six commands, each working on a `Reader` and a `Writer` |
| `src/cli.hpp` | the command line, as a function the tests can call |
| `src/main.cpp` | `main()`, plus UTF-8 arguments and binary standard streams on Windows |
| `docs/design.md` | why it's built this way, and what it doesn't try to do |

## License

MIT
