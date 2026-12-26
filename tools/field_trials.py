# SPDX-License-Identifier: GPL-3.0-or-later
"""Create blank moderated trial forms and summarize complete observations."""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path

GROUPS = {"Beginner": 12, "Meitei Mayek": 4, "Bengali": 4, "Hindi": 4, "Production": 6}
COMMON = ("Open the three Seed Swap formats", "Change the headline across the set",
          "Save, close and reopen the linked book", "Export a proof without its square layout")
TYPING = ("Type a local invitation with an email and a phone number",
          "Correct a word, undo, export and compare text in a PDF reader")
TASKS = {
    "Beginner": ("Place a photo and recover shadow detail", "Undo one campaign change on a single layout"),
    "Production": ("Inspect the review archive and identify missing searchable text",
                   "Prepare a press candidate and check bleed and output intent")
}
FIELDS = ("group", "participant", "task", "system", "scale", "seconds", "result", "silent_loss", "notes")


def plan():
    for group, count in GROUPS.items():
        for number in range(1, count + 1):
            for task in COMMON + TASKS.get(group, TYPING):
                yield group, str(number), task


def score(rows):
    missing = set(plan())
    counts = {group: Counter() for group in GROUPS}
    for row in rows:
        item = tuple(row[key] for key in FIELDS[:3])
        if item not in missing:
            raise ValueError(f"Unexpected or duplicate observation {item}")
        missing.remove(item)
        outcome = row["result"]
        if not outcome and not row["silent_loss"]:
            continue
        if outcome not in ("solo", "help", "failed") or row["silent_loss"] not in ("yes", "no"):
            raise ValueError(f"Invalid result or loss flag {item}")
        if not row["system"].strip() or not row["scale"].strip() or int(row["seconds"]) <= 0:
            raise ValueError(f"Missing environment or time {item}")
        c = counts[item[0]]
        c[outcome] += 1
        c["silent_losses"] += int(row["silent_loss"] == "yes")
        c["observed"] += 1
    solo = sum(c["solo"] for c in counts.values())
    n = sum(c["observed"] for c in counts.values())
    losses = sum(c["silent_losses"] for c in counts.values())
    expected = len(list(plan()))
    return dict(groups=counts, observed=n, expected=expected, silent_losses=losses,
                solo_percent=round(100*solo/n, 2) if n else None,
                target_met=n == expected and not losses and solo/n >= .95)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["create", "score"])
    parser.add_argument("file", type=Path)
    args = parser.parse_args()
    if args.mode == "create":
        with args.file.open("x", newline="", encoding="utf-8-sig") as f:
            w = csv.writer(f)
            w.writerow(FIELDS)
            for item in plan():
                w.writerow((*item, *[""]*6))
    else:
        with args.file.open(encoding="utf-8-sig", newline="") as f:
            print(json.dumps(score(csv.DictReader(f)), indent=2, ensure_ascii=False))
