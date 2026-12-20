"""Writes a sales file for the speed comparison.

    python make_data.py ROWS OUT.csv

About 5% of the rows repeat an earlier order, so dedupe has something to find. City names
are in English and Arabic. The same seed gives the same file every time.
"""

import csv
import random
import sys
from datetime import date, timedelta

CITIES = ["Amman", "Irbid", "Zarqa", "Aqaba", "Madaba", "عمّان", "إربد", "الزرقاء", "العقبة", "مادبا"]
PRODUCTS = ["Laptop", "Monitor", "Keyboard", "Mouse", "Desk", "Chair", "Printer", "Router"]


def main() -> None:
    rows, path = int(sys.argv[1]), sys.argv[2]
    rng = random.Random(7)
    start = date(2024, 1, 1)
    recent: list[list[str]] = []
    with open(path, "w", newline="", encoding="utf-8") as f:
        out = csv.writer(f)
        out.writerow(["order_id", "date", "city", "product", "quantity", "unit_price", "amount"])
        for i in range(rows):
            if recent and rng.random() < 0.05:
                out.writerow(rng.choice(recent))
                continue
            quantity = rng.randint(1, 20)
            price = round(rng.uniform(5, 1500), 2)
            row = [
                str(100000 + i),
                (start + timedelta(days=rng.randrange(366))).isoformat(),
                rng.choice(CITIES),
                rng.choice(PRODUCTS),
                str(quantity),
                f"{price:.2f}",
                f"{quantity * price:.2f}",
            ]
            out.writerow(row)
            recent.append(row)
            if len(recent) > 1000:
                recent.pop(0)


if __name__ == "__main__":
    main()
