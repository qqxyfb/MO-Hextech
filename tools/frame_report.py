"""Summarize MOExperience frame windows without confusing message time with elapsed ms."""
import argparse
import re
from pathlib import Path

FIELDS = re.compile(r"\b(\w+)=(\d+)")
STAGES = ("mapPass", "aftermap", "mapUI", "msg", "frameGap", "dCLD")


def windows(lines):
    for line in lines:
        if not line.startswith("perf: ms="):
            continue
        row = {}
        for name, value in FIELDS.findall(line):
            # A later 'ms=us/count' is a separate prepare-stage measurement.
            row.setdefault(name, int(value))
        if row.get("ms") and row.get("f") and "gt50ms" in row:
            yield row


def summarize(rows):
    frames = sum(r["f"] for r in rows)
    if not frames:
        raise ValueError("No complete frame windows in range. Check [Log] Perf and --skip.")
    elapsed = sum(r["ms"] for r in rows)
    slow = sum(r["gt50ms"] for r in rows)
    result = dict(windows=len(rows), frames=frames, elapsed_ms=elapsed,
                  fps=frames * 1000 / elapsed, gt50ms=slow, slow_pct=100 * slow / frames)
    # A missing stage may indicate an older build or FPS-only logging.
    for stage in STAGES:
        if all(stage in r for r in rows):
            result[stage + "_ms"] = sum(r[stage] * r["f"] for r in rows) / frames / 1000
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, nargs="+")
    parser.add_argument("--skip", type=int, default=2, help="ignore initial windows (default 2)")
    parser.add_argument("--take", type=int, help="number of subsequent windows")
    args = parser.parse_args()
    if args.skip < 0 or (args.take is not None and args.take < 1):
        parser.error("Expected --skip >= 0 and --take >= 1")
    for path in args.log:
        try:
            with path.open(encoding="utf-8-sig", errors="replace") as stream:
                rows = list(windows(stream))[args.skip:]
            summary = summarize(rows[:args.take])
        except (OSError, ValueError) as exc:
            parser.error(f"{path}: {exc}")
        print(path, " ".join(f"{k}={v:.3f}" if isinstance(v, float) else f"{k}={v}"
                             for k, v in summary.items()))


if __name__ == "__main__":
    main()
