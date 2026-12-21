# csvsift design

## Why

Office data arrives as CSV exports: sales from a shop system, contacts from a CRM, bank
statements. They are often too big for Excel (it stops at 1,048,576 rows), slow in pandas
(a 1 GB file needs several GB of memory), and messy: stray spaces, duplicate rows, numbers
written with Arabic digits, rows with a missing cell. csvsift does the common clean-up jobs
from the command line, on files of any size, in one pass and a small, fixed amount of memory.

## Goals

- Six jobs: `stats` (a health check of every column), `clean`, `dedupe`, `filter`, `select`,
  `count` (how often each value appears).
- Any file size: read in 1 MiB blocks, one row at a time. Only `dedupe` and `count` keep something
  per distinct row or value (the keys they have seen), and `stats` stops counting distinct values
  at 100,000.
- Real-world CSV: RFC 4180 quoting, `\n`, `\r\n` or `\r` line ends, a UTF-8 byte order mark,
  `,` `;` tab or `|` as the delimiter (found from the first line).
- Arabic as a first-class case: Arabic-Indic digits and separators read as numbers
  (`١٬٢٥٠٫٧٥` = 1250.75), loose matching that treats `أ إ آ` as `ا`, `ة` as `ه`, `ى` as `ي`,
  and Arabic file names on Windows.
- Safe output: the result is written to `OUT.part` and renamed at the end, so a failed run
  never leaves half a file, and the input can't be overwritten while it is being read.

## Non-goals

- No SQL, joins, sorting or spreadsheets. Those need the whole file in memory; pandas or a
  database does them better.
- No outside libraries. The standard library is enough, and the build stays one CMake call.

## Approaches considered

1. **Read the whole file into memory, then work on it.** Simplest code, but memory grows with
   the file, which is the problem this tool exists to avoid.
2. **Memory-map the file.** Fast, but platform-specific code, no standard input, and the
   operating system still has to page in the whole file.
3. **Stream it in blocks with a small state machine (chosen).** Works the same on every
   platform and on standard input, reads into a fixed 1 MiB buffer however big the file is, and scanning a
   block for the next delimiter is as fast as the disk can deliver.

## Shape of the code

- `csv.hpp` — `Reader` (streaming parser) and `Writer` (RFC 4180 quoting).
- `text.hpp` — cell tidying, loose folding for comparisons, number reading.
- `commands.hpp` — the six jobs, each taking a `Reader` and a `Writer`, so tests run them on
  strings.
- `cli.hpp` — `run_cli(args, stdin, stdout, stderr)`: the whole command line, testable in the
  same process. `main.cpp` only adds the Windows-specific setup.

Exit codes: 0 done, 1 a problem with the data or a file, 2 a wrong command line.
