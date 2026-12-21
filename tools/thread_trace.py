"""Diagnosis of the slow ticks of the threaded simd version: which thread held each barrier, and why.

    python tools/thread_trace.py [--threads 6] [--agents 50000,100000,400000] [--runs 5] [--analyze-only]

Runs the bench with --thread-trace and splits the time that slow ticks lose over a median tick by cause:
  late, no work   the last thread to leave the phase had run no task: the barrier waited for nothing
  late, few tasks the last thread arrived late, then still took work
  stuck in task   its longest task took far longer than usual: descheduled (or slowed) while holding work
  other           everything else, serial code between the phases included
Runs are sequential on purpose: two benches at once would disturb each other.
"""

import argparse
import csv
import statistics
from collections import defaultdict
from pathlib import Path

import run_all
import sysinfo

RAW = run_all.ROOT / "results" / "raw" / "thread_trace"
PHASES = ["count", "scatter", "sort+copy", "update"]
CAUSES = ["late, no work", "late, few tasks", "stuck in task", "other"]
SLOW = 1.25  # a tick is slow above this multiple of its run's median


def load(path: Path) -> dict[int, dict]:
    ticks: dict[int, dict] = {}
    with path.open(newline="") as f:
        for r in csv.DictReader(f):
            row = {k: int(v) for k, v in r.items()}
            tick = ticks.setdefault(row["tick"], {"ns": row["tick_ns"], "phases": defaultdict(list)})
            tick["phases"][row["phase"]].append(row)
    return ticks


def analyze(path: Path) -> dict:
    ticks = load(path)
    median = statistics.median(t["ns"] for t in ticks.values())
    phase_ids = sorted(next(iter(ticks.values()))["phases"])
    length = {p: statistics.median(t["phases"][p][0]["phase_end"] - t["phases"][p][0]["phase_begin"]
                                   for t in ticks.values()) for p in phase_ids}
    task = {p: statistics.median(w["longest_task"] for t in ticks.values() for w in t["phases"][p]) for p in phase_ids}
    lost: dict[str, float] = defaultdict(float)
    lost_phase: dict[int, float] = defaultdict(float)
    slow = shared = slept = 0
    no_wait = []  # tick time if each barrier waited only for the threads that ran a task
    for t in ticks.values():
        saved = 0
        for rows in t["phases"].values():
            saved += max(0, rows[0]["phase_end"] - max(w["end"] for w in rows if w["tasks"]))
        no_wait.append(t["ns"] - saved)
        if t["ns"] <= SLOW * median:
            continue
        slow += 1
        slept += any(w["slept"] for rows in t["phases"].values() for w in rows)
        shared += any(len({w["cpu_start"] for w in rows}) < len(rows) for rows in t["phases"].values())
        explained = 0.0
        for p, rows in t["phases"].items():
            extra = rows[0]["phase_end"] - rows[0]["phase_begin"] - length[p]
            if extra <= 0:
                continue
            last = max(rows, key=lambda w: w["end"])
            delay = last["start"] - rows[0]["phase_begin"]
            if last["tasks"] == 0:
                cause = "late, no work"
            elif last["longest_task"] - task[p] > extra / 2:
                cause = "stuck in task"
            elif delay > extra / 2:
                cause = "late, few tasks"
            else:
                cause = "other"
            lost[cause] += extra
            lost_phase[p] += extra
            explained += extra
        lost["other"] += max(0.0, t["ns"] - median - explained)
    return {"ticks": [t["ns"] for t in ticks.values()], "no_wait": no_wait, "slow": slow, "shared": shared,
            "slept": slept, "lost": lost, "lost_phase": lost_phase}


def p99(values: list[int]) -> float:
    ordered = sorted(values)
    return ordered[-(-99 * len(ordered) // 100) - 1] / 1000


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--threads", type=int, default=6)
    parser.add_argument("--agents", default="50000,100000,400000")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--analyze-only", action="store_true", help="reuse the traces already on disk")
    a = parser.parse_args()
    agents = [int(n) for n in a.agents.split(",")]
    _, mask = sysinfo.thread_mask(a.threads) or ("", None)
    if not a.analyze_only:
        RAW.mkdir(parents=True, exist_ok=True)
        print(f"CPU load before measuring: {sysinfo.cpu_load_percent():.1f} %")
        for r in range(a.runs):
            for n in agents:
                warmup, ticks = run_all.step4_ticks(n, False)
                run_all.bench("--impl", "simd", "--threads", a.threads, "--agents", n, "--warmup", warmup, "--ticks",
                              ticks, "--thread-trace", RAW / f"t{a.threads}_n{n}_r{r}.csv", affinity=mask)
    for n in agents:
        runs = [analyze(RAW / f"t{a.threads}_n{n}_r{r}.csv") for r in range(a.runs)]
        ticks = [x for r in runs for x in r["ticks"]]
        no_wait = [x for r in runs for x in r["no_wait"]]
        slow = sum(r["slow"] for r in runs)
        lost = {c: sum(r["lost"][c] for r in runs) for c in CAUSES}
        phase = {p: sum(r["lost_phase"][p] for r in runs) for p in range(len(PHASES))}
        total, phases_total = sum(lost.values()) or 1, sum(phase.values()) or 1
        print(f"\n{n} agents, {a.threads} threads: median {statistics.median(ticks) / 1000:.0f} us, "
              f"p99 {p99(ticks):.0f} us, p99 without waiting for idle threads {p99(no_wait):.0f} us")
        print(f"  slow ticks {slow}/{len(ticks)}; a thread had slept in {sum(r['slept'] for r in runs)}, "
              f"two threads of a phase on one CPU in {sum(r['shared'] for r in runs)}")
        print("  time lost by cause: " + ", ".join(f"{c} {100 * v / total:.0f} %" for c, v in lost.items()))
        print("  time lost by phase: " + ", ".join(f"{PHASES[p]} {100 * v / phases_total:.0f} %"
                                                   for p, v in phase.items()))


if __name__ == "__main__":
    main()
