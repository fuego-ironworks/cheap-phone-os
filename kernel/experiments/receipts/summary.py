"""Recalculate the pilot from guest timestamps. No QEMU run or physical estimate."""
import csv
import itertools
from pathlib import Path
from statistics import median


def summarize(path):
    groups = {}
    seen = set()
    with path.open() as f:
        for row in csv.DictReader(f, delimiter="\t"):
            first = row.pop("first")
            values = {k: int(v) for k, v in row.items()}
            key = first, values["synthetic_delay_ms"], values["overlap"]
            trial = key + (values["round"],)
            if trial in seen:
                raise ValueError(f"duplicate trial {trial}")
            seen.add(trial)
            origin = values["pid1_ns"]
            worker = values["worker_ns"]
            loading, loaded = values["load_ns"], values["loaded_ns"]
            commit, touch = values["program_commit_ns"], values["input_ready_ns"]
            swipe, home = values["home_swipe_ns"], values["home_commit_ns"]
            if not (0 < origin <= worker <= loading - key[1]*1000000 and
                    loading <= loaded and loading <= touch and
                    (key[2] or loaded <= commit) and
                    origin <= commit and max(commit, touch) <= swipe <= home):
                raise ValueError(f"inconsistent timing {trial}")
            groups.setdefault(key, []).append((commit-origin, touch-origin,
                                               max(commit, touch)-origin, home-swipe))
    expected = set(itertools.product(("accelerometer", "fastchat", "material-files"),
                                     (0, 210), (0, 1), range(4)))
    if seen != expected:
        raise ValueError(f"unmatched trial set {seen ^ expected}")
    for key, rows in sorted(groups.items()):
        yield (*key, *(f"{median(column)/1e6:.3f}" for column in zip(*rows)))


if __name__ == "__main__":
    print("program delay_ms overlap commit_ms input_ms both_ms swipe_to_home_ms")
    for record in summarize(Path(__file__).with_name("input-2027-01-01.tsv")):
        print(*record)
