"""Times csvsift and pandas on the same jobs and prints a Markdown table.

    python bench.py PATH/TO/csvsift DATA.csv

Linux only: peak memory comes from the resource module. Each job runs three times and the
fastest run counts. Both tools must agree on how many rows each job keeps.
"""

import os
import subprocess
import sys
import tempfile

JOBS = {
    "stats": (
        ["stats", "{data}"],
        "import pandas as pd; df = pd.read_csv(r'{data}'); df.describe(include='all'); df.nunique()",
    ),
    "dedupe": (
        ["dedupe", "{data}", "-o", "{out}"],
        ("import pandas as pd; pd.read_csv(r'{data}', dtype=str, keep_default_na=False)"
        ".drop_duplicates().to_csv(r'{out}', index=False)"),
    ),
    "filter amount>5000": (
        ["filter", "{data}", "--where", "amount>5000", "-o", "{out}"],
        "import pandas as pd; df = pd.read_csv(r'{data}'); df[df['amount'] > 5000].to_csv(r'{out}', index=False)",
    ),
    "select 3 columns": (
        ["select", "{data}", "--columns", "order_id,city,amount", "-o", "{out}"],
        ("import pandas as pd; pd.read_csv(r'{data}', usecols=['order_id', 'city', 'amount'], dtype=str,"
        " keep_default_na=False).to_csv(r'{out}', index=False)"),
    ),
}

# Runs a command as the only child of a fresh Python, so RUSAGE_CHILDREN is that command alone.
PROBE = (
    "import resource, subprocess, sys, time; start = time.perf_counter(); "
    "subprocess.run(sys.argv[1:], check=True, stdout=subprocess.DEVNULL); "
    "print(time.perf_counter() - start, resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss)"
)


def measure(command: list[str]) -> tuple[float, float]:
    """Fastest of three runs in seconds, and the peak memory in MiB."""
    best, peak = float("inf"), 0.0
    for _ in range(3):
        result = subprocess.run([sys.executable, "-c", PROBE, *command], check=True, capture_output=True, text=True)
        seconds, kib = result.stdout.split()
        best = min(best, float(seconds))
        peak = max(peak, int(kib) / 1024)
    return best, peak


def count_rows(path: str) -> int:
    with open(path, encoding="utf-8", newline="") as f:
        return sum(1 for _ in f) - 1


def main() -> None:
    tool, data = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    size_mb = os.path.getsize(data) / 1e6
    print(f"File: {count_rows(data):,} rows, {size_mb:.0f} MB. Fastest of 3 runs; peak memory in MiB.\n")
    print("| job | csvsift | pandas | csvsift memory | pandas memory | rows kept |")
    print("|---|---:|---:|---:|---:|---|")
    with tempfile.TemporaryDirectory() as folder:
        for job, (args, code) in JOBS.items():
            ours_out, theirs_out = os.path.join(folder, "ours.csv"), os.path.join(folder, "theirs.csv")
            ours = [tool, *(a.format(data=data, out=ours_out) for a in args)]
            theirs = [sys.executable, "-c", code.format(data=data, out=theirs_out)]
            ours_time, ours_mem = measure(ours)
            theirs_time, theirs_mem = measure(theirs)
            kept = "-"
            if "{out}" in args:
                a, b = count_rows(ours_out), count_rows(theirs_out)
                if a != b:
                    sys.exit(f"{job}: csvsift kept {a:,} rows but pandas kept {b:,}")
                kept = f"{a:,} (same)"
            print(
                f"| {job} | {ours_time:.2f} s | {theirs_time:.2f} s | {ours_mem:.0f} | {theirs_mem:.0f} | {kept} |"
            )


if __name__ == "__main__":
    main()
