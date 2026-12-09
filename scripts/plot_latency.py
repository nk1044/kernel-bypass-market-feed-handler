#!/usr/bin/env python3
"""
Turns a run_bench.sh result directory into a results table and charts.

    python3 scripts/plot_latency.py results/<host>/<timestamp>

Writes into that directory:
    summary.md          median-run table per receive path (markdown)
    latency_cdf.png     wire-to-book latency CDF, one line per path (log x axis)
    percentiles.png     p50 / p99 / p99.9 per path, as grouped bars

Needs matplotlib (pip install matplotlib). Without it, only summary.md is written.
"""

import csv
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def load_results(directory: Path):
    rows = []
    with open(directory / "results.csv") as f:
        for row in csv.DictReader(f):
            rows.append(row)
    return rows


def number(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return float("nan")


def median_runs(rows):
    """For each (path, threads), the run with the median wire p99."""
    groups = defaultdict(list)
    for row in rows:
        groups[(row["path"], row["threads"])].append(row)

    chosen = {}
    for key, runs in groups.items():
        runs.sort(key=lambda r: number(r["wire_p99"]))
        chosen[key] = runs[len(runs) // 2]
        # spread of p99 across runs, to show how stable the result is
        p99s = [number(r["wire_p99"]) for r in runs]
        chosen[key]["p99_spread"] = f"{min(p99s):.0f}-{max(p99s):.0f}"
    return chosen


def write_summary(directory: Path, chosen):
    lines = [
        "| Path | Threads | p50 (ns) | p99 (ns) | p99.9 (ns) | Max (ns) | p99 spread | M msgs/s | Gaps |",
        "|------|---------|----------|----------|------------|----------|------------|----------|------|",
    ]
    for (path, threads), r in sorted(chosen.items()):
        lines.append(
            f"| {path} | {threads} | {r['wire_p50']} | {r['wire_p99']} | {r['wire_p999']} | "
            f"{r['wire_max']} | {r['p99_spread']} | {r['throughput_mps']} | {r['gaps']} |"
        )
    text = "Wire-to-book latency, median run of each configuration.\n\n" + "\n".join(lines) + "\n"
    (directory / "summary.md").write_text(text)
    print(text)


def read_samples(csv_path: Path):
    values = []
    with open(csv_path) as f:
        next(f, None)  # header
        for line in f:
            line = line.strip()
            if line:
                values.append(int(line))
    values.sort()
    return values


def plot(directory: Path, chosen):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("matplotlib not installed: skipping charts")
        return

    # 1. CDF of wire-to-book latency
    fig, ax = plt.subplots(figsize=(9, 5.5))
    for (path, threads), r in sorted(chosen.items()):
        tag = f"{path}_t{threads}_r{r['run']}"
        samples = read_samples(directory / tag / "wire_latency.csv")
        if not samples:
            continue
        n = len(samples)
        ys = [(i + 1) / n for i in range(n)]
        ax.plot([s / 1000 for s in samples], ys, label=f"{path} ({threads}T)")
    ax.set_xscale("log")
    ax.set_xlabel("wire-to-book latency (µs, log scale)")
    ax.set_ylabel("fraction of messages")
    ax.set_title("Wire-to-book latency by receive path")
    ax.grid(True, which="both", alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(directory / "latency_cdf.png", dpi=150)

    # 2. Percentile bars
    labels = [f"{p}\n{t}T" for (p, t) in sorted(chosen)]
    percentiles = [("wire_p50", "p50"), ("wire_p99", "p99"), ("wire_p999", "p99.9")]
    width = 0.25
    fig, ax = plt.subplots(figsize=(10, 5.5))
    for i, (column, name) in enumerate(percentiles):
        values = [number(chosen[key][column]) / 1000 for key in sorted(chosen)]
        ax.bar([x + i * width for x in range(len(labels))], values, width, label=name)
    ax.set_xticks([x + width for x in range(len(labels))])
    ax.set_xticklabels(labels)
    ax.set_ylabel("latency (µs)")
    ax.set_yscale("log")
    ax.set_title("Wire-to-book latency percentiles")
    ax.legend()
    ax.grid(True, axis="y", alpha=0.3)
    fig.tight_layout()
    fig.savefig(directory / "percentiles.png", dpi=150)
    print(f"charts: {directory / 'latency_cdf.png'}, {directory / 'percentiles.png'}")


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(1)

    directory = Path(sys.argv[1])
    rows = load_results(directory)
    if not rows:
        print("results.csv is empty")
        sys.exit(1)

    chosen = median_runs(rows)
    write_summary(directory, chosen)
    plot(directory, chosen)


if __name__ == "__main__":
    main()
