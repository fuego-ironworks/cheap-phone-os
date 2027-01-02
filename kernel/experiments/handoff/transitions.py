"""Distinguish a sampled transition from a complete frame or foreign pixels."""
from struct import iter_unpack


def scan_runs(pixels, old, new):
    """Count runs of old/new RGB triples on pixels where the frames differ."""
    if len(old) != len(new) or len(old) != len(pixels) or len(pixels) % 3:
        raise ValueError("different pixel geometry")
    previous, runs = None, 0
    triples = [iter_unpack("3s", frame) for frame in (pixels, old, new)]
    for (actual,), (a,), (b,) in zip(*triples):
        if actual != a and actual != b:
            return 0
        if a != b and (actual == a) != previous:
            previous = actual == a
            runs += 1
    return runs


def classify(path, references, mode, final):
    header = b"P6\n720 1280\n255\n"
    data = path.read_bytes()
    if not data.startswith(header) or len(data) != len(header) + 720 * 1280 * 3:
        raise RuntimeError(f"{path} has unexpected format or dimensions")
    pairs = [("a1", "flat")]
    if mode == "drop":
        pairs.extend([("flat", "expired"), ("expired", final)])
    else:
        pairs.extend([("flat", "tilted"), ("flat", final), ("tilted", final)])
    for left, right in pairs:
        runs = scan_runs(data[len(header):], references[left][len(header):],
                         references[right][len(header):])
        if runs >= 2:
            print(f"{path} contains a mixture of {left} and {right}, {runs} runs")
            return runs
    raise RuntimeError(f"{path} cannot be explained by any single expected transition")
