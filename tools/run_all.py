"""Rebuilds, tests, measures and plots everything: the one command of the project.

    python tools/run_all.py            full run (Release, AC power required)
    python tools/run_all.py --quick    short run to check the pipeline; its numbers are not results
    python tools/run_all.py --steps 1  only some steps (comma-separated)

Outputs:
    results/raw/                       per-tick CSVs (not versioned)
    results/<experiment>/              summary CSV, determinism report, machine info (versioned)
    results/figures/                   PNG figures and the video of step 6 (versioned)
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

import city_video
import door_video
import news_video
import plot
import rumor
import stats
import stroll_video
import sysinfo
import village_video

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "vs2022"
EXE = BUILD / "bin" / "Release" / ("throng.exe" if sys.platform == "win32" else "throng")
GPU_EXE = EXE.with_name("throng_gpu.exe")
RESULTS = ROOT / "results"
RAW = RESULTS / "raw"
FIGURES = RESULTS / "figures"

BUDGET_US = 4000.0  # AI budget per tick, see README
MAX_IDLE_LOAD = 10.0  # whole-machine CPU load (%) above which the machine is too busy to measure
MAX_IDLE_WAIT = 3600  # seconds idle_run waits in a row for the machine to calm down


def run(cmd: list[str], **kw) -> subprocess.CompletedProcess:
    print("$", " ".join(str(c) for c in cmd), flush=True)
    return subprocess.run([str(c) for c in cmd], check=True, cwd=ROOT, **kw)


AFFINITY = sysinfo.performance_cpu_mask()


def headless(*args: str | int, affinity: int | None = None, program: list = [EXE, "--headless"]) -> tuple[int, str]:
    """Runs the bench pinned to the performance cores (see sysinfo.performance_cpu_mask), or to `affinity`."""
    mask = AFFINITY if affinity is None else affinity
    cmd = [str(c) for c in (*program, *args)]
    print("$", " ".join(cmd), flush=True)
    proc = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, text=True)
    if mask is not None and sys.platform == "win32":
        # Set right after start: the scenario build and the warm-up ticks come before any timed tick.
        import ctypes

        handle = ctypes.windll.kernel32.OpenProcess(0x0200 | 0x0400, False, proc.pid)  # SET_INFORMATION | QUERY
        ok = handle and ctypes.windll.kernel32.SetProcessAffinityMask(handle, ctypes.c_size_t(mask))
        if handle:
            ctypes.windll.kernel32.CloseHandle(handle)
        if not ok:
            proc.kill()
            raise RuntimeError("could not pin the bench to the performance cores")
    out, _ = proc.communicate()
    headless.peak_mb = sysinfo.peak_memory_mb(proc)  # of the last run
    return proc.returncode, out.strip()


def bench(*args: str | int, affinity: int | None = None) -> str:
    code, out = headless(*args, affinity=affinity)
    print("  ", out, flush=True)
    if code != 0:
        raise RuntimeError(f"bench failed with exit code {code}")
    return out


def build_and_test() -> None:
    run(["cmake", "--preset", "vs2022"])
    run(["cmake", "--build", "--preset", "release", "--", "-m", "-v:minimal"])
    run(["ctest", "--preset", "release"])


# --------------------------------------------------------------------------------------------
# Shared pieces: determinism checks, interleaved sweep, report.
# --------------------------------------------------------------------------------------------


def determinism_checks(impl: str, agents: int, ticks: int, raw: Path, threads: int = 1,
                       affinity: int | None = None) -> list[dict]:
    """Same seed twice -> same fingerprint at every tick; another seed -> another state; compare mode agrees.

    With threads > 1, compare mode runs `impl` on that many threads against `impl` on one."""
    common = ["--impl", impl, "--threads", threads, "--agents", agents, "--warmup", 0, "--ticks", ticks,
              "--hash-every", 1]
    a, b, c = raw / "det_seed1_a.csv", raw / "det_seed1_b.csv", raw / "det_seed2.csv"
    bench(*common, "--seed", 1, "--ticks-csv", a, affinity=affinity)
    bench(*common, "--seed", 1, "--ticks-csv", b, affinity=affinity)
    bench(*common, "--seed", 2, "--ticks-csv", c, affinity=affinity)
    _, fa = stats.read_tick_csv(a)
    _, fb = stats.read_tick_csv(b)
    _, fc = stats.read_tick_csv(c)
    _, out = headless("--impl", impl, "--threads", threads, "--compare-with", impl, "--agents", agents,
                      "--warmup", 0, "--ticks", ticks, affinity=affinity)
    name = impl if threads == 1 else f"{impl} on {threads} threads"
    return [
        {"check": f"{name}, {agents} agents, seed 1 run twice: fingerprint equal at every tick ({ticks} ticks)",
         "passed": fa == fb and all(fa), "detail": f"final {fa[-1]} / {fb[-1]}"},
        {"check": f"{name}, {agents} agents, seed 1 vs seed 2: final fingerprints differ",
         "passed": fa[-1] != fc[-1], "detail": f"final {fa[-1]} / {fc[-1]}"},
        {"check": f"compare mode, {name} vs {impl}" + ("" if threads == 1 else " on 1 thread")
                  + ", every tick, field by field",
         "passed": out.startswith("IDENTICAL"), "detail": out},
    ]


def sweep(impl: str, agents: list[int], runs: int, ticks_for, raw: Path) -> list[dict]:
    """Runs every agent count `runs` times and pools the ticks. `ticks_for(n)` gives (warmup, measured ticks)."""
    # Interleave: every run goes through all agent counts, in a rotated order, so that slow drift
    # of the machine (heat, background work) spreads over all points instead of hitting one.
    for r in range(runs):
        order = agents[r % len(agents):] + agents[: r % len(agents)]
        for n in order:
            warmup, ticks = ticks_for(n)
            bench("--impl", impl, "--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks,
                  "--ticks-csv", raw / f"{impl}_n{n}_r{r}.csv", "--summary-csv", raw / "runs.csv",
                  "--label", f"run{r}")

    per_run = list(csv.DictReader((raw / "runs.csv").open(newline="")))
    rows = []
    for n in agents:
        pooled: list[int] = []
        for r in range(runs):
            ns, _ = stats.read_tick_csv(raw / f"{impl}_n{n}_r{r}.csv")
            pooled += ns
        s = stats.tick_stats(pooled)
        mine = [row for row in per_run if row["impl"] == impl and int(row["agents"]) == n]
        medians = [float(row["median_us"]) for row in mine]
        fps = {row["final_fingerprint"] for row in mine}
        rows.append({
            "impl": impl,
            "agents": n,
            "runs": runs,
            "ticks_per_run": ticks_for(n)[1],
            "median_us": round(s.median_us, 3),
            "p95_us": round(s.p95_us, 3),
            "p99_us": round(s.p99_us, 3),
            "max_us": round(s.max_us, 3),
            "run_median_min_us": min(medians),
            "run_median_max_us": max(medians),
            "ns_per_agent_median": round(s.median_us * 1000.0 / n, 3),
            "final_fingerprint": fps.pop() if len(fps) == 1 else "MISMATCH",
        })
    return rows


def short_cpu(name: str) -> str:
    """'13th Gen Intel(R) Core(TM) i7-13650HX' -> 'i7-13650HX'."""
    m = re.search(r"\b(i[3579]-\w+|Ryzen \d+ \w+)", name)
    return m.group(1) if m else name


def plural(n: int, noun: str) -> str:
    """'1 seed', '5 seeds'."""
    return f"{n:,} {noun}{'' if n == 1 else 's'}"


def write_csv(path: Path, rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def is_idle() -> bool:
    load = sysinfo.cpu_load_percent(1.0)
    return load is None or load <= MAX_IDLE_LOAD


def wait_until_idle() -> None:
    start = time.monotonic()
    while not is_idle():
        if time.monotonic() - start > MAX_IDLE_WAIT:
            raise RuntimeError(f"the machine stayed busy for {MAX_IDLE_WAIT / 60:.0f} minutes")
        time.sleep(5)


def idle_run(measure, ticks_csv: Path, summary_csv: Path, check: bool = True) -> None:
    """One timed run, done again until the machine is idle right before and right after it. Only the load decides, never the
    times. `measure(ticks_csv, summary_csv)` writes to temporary names: under its own name, a run is complete and accepted, so
    an interrupted step can go on (resumable_dirs)."""
    if summary_csv.exists():
        return
    parts = [path.with_suffix(".part") for path in (ticks_csv, summary_csv)]
    redone = 0
    while True:
        if check:
            wait_until_idle()
        for part in parts:
            part.unlink(missing_ok=True)
        measure(*parts)
        if not check or is_idle():
            break
        redone += 1
        print("   the machine was busy: run done again", flush=True)
    ticks_csv.with_suffix(".redone").write_text(str(redone))
    parts[0].replace(ticks_csv)
    parts[1].replace(summary_csv)


def fresh_dirs(step: str) -> tuple[Path, Path]:
    raw = RAW / step
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    out_dir = RESULTS / step
    out_dir.mkdir(parents=True, exist_ok=True)
    return raw, out_dir


def resumable_dirs(step: str, info: dict) -> tuple[Path, Path]:
    """fresh_dirs, but keeps the runs already done if they come from this very commit, with nothing modified. Only for
    counts, and for times taken by idle_run: other times have to be measured together."""
    mark = RAW / step / "commit.txt"
    commit = "" if info["git_dirty"] else info["git_commit"]
    if commit and mark.exists() and mark.read_text() == commit:
        return RAW / step, RESULTS / step
    raw, out_dir = fresh_dirs(step)
    mark.write_text(commit)
    return raw, out_dir


def write_report(out_dir: Path, title: str, info: dict, valid: bool, checks: list[dict], rows: list[dict],
                 notes: list[str]) -> tuple[int, float | None]:
    checks.append({
        "check": "sweep: same final fingerprint in every run of each agent count",
        "passed": all(r["final_fingerprint"] != "MISMATCH" for r in rows),
        "detail": f"{len(rows)} agent counts",
    })
    largest, crossing = stats.budget_crossing([(r["agents"], r["p99_us"]) for r in rows], BUDGET_US)
    write_csv(out_dir / "summary.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    lines = [f"# {title}", ""]
    if not valid:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Machine: {info['cpu']}, {info['logical_cpus']} logical CPUs, AC power: {info['on_ac_power']}, "
              f"CPU load before measuring: {info['cpu_load_before_percent']}%, "
              f"bench pinned to CPUs {info['bench_affinity_mask']} (performance cores), "
              f"power mode on AC: {info['power_mode_on_ac']}, commit {info['git_commit']}"
              f"{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "## Determinism", "", "| Check | Result | Detail |", "|---|---|---|"]
    lines += [f"| {c['check']} | {'PASS' if c['passed'] else 'FAIL'} | `{c['detail']}` |" for c in checks]
    lines += ["", "## Budget", "",
              f"Largest measured agent count with p99 under {BUDGET_US / 1000:g} ms: {largest}. "
              + (f"Interpolated crossing (log-log): {crossing:,.0f} agents." if crossing else
                 "No measured point is over the budget."),
              "", *notes, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return largest, crossing


NOT_A_RESULT = "\nNOT A RESULT: pipeline check (quick, battery or busy)"


# --------------------------------------------------------------------------------------------
# Step 0: bench pipeline on the drift placeholder.
# --------------------------------------------------------------------------------------------


def step0(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step0")
    checks = determinism_checks("drift", 20000, 1000, raw)
    agents = [1000, 16000, 256000] if quick else [1000, 4000, 16000, 64000, 256000, 1024000, 4096000]
    runs = 2 if quick else 5
    ticks = (60, 200) if quick else (120, 600)
    rows = sweep("drift", agents, runs, lambda n: ticks, raw)
    write_report(out_dir, "Step 0: bench pipeline (drift placeholder)", info, valid, checks, rows,
                 ["The drift placeholder does no AI work; it only validates the pipeline."])
    plot.tick_time_vs_agents(
        rows, "drift", BUDGET_US,
        title="Step 0 · drift placeholder: tick time vs agents",
        subtitle=f"1 thread on a P-core · {runs} runs × {ticks[1]} ticks per point · "
                 f"{short_cpu(info['cpu'])}" + ("" if valid else NOT_A_RESULT),
        out=FIGURES / "step0_drift.png",
    )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 1: naive version (virtual update, O(n^2) neighbor search), the baseline.
# --------------------------------------------------------------------------------------------

# O(n^2): a tick at 12,800 agents takes about 0.4 s. Above FULL_TICKS_UP_TO agents the measured tick count
# falls as 1/n^2 (constant work per run), never below MIN_TICKS. Fixed by rule, not by a time limit, so that
# every machine runs the same ticks and gets the same final fingerprint.
NAIVE_FULL_TICKS_UP_TO = 1600
NAIVE_MIN_TICKS = 20


def naive_ticks(n: int, full: int) -> tuple[int, int]:
    ticks = full if n <= NAIVE_FULL_TICKS_UP_TO else max(NAIVE_MIN_TICKS, round(full * (NAIVE_FULL_TICKS_UP_TO / n) ** 2))
    return max(2, ticks // 5), ticks


def step1(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step1")
    checks = determinism_checks("naive", 2000, 300, raw)
    agents = [100, 800, 3200] if quick else [100, 200, 400, 800, 1600, 3200, 6400, 12800]
    runs = 2 if quick else 5
    full = 200 if quick else 600
    rows = sweep("naive", agents, runs, lambda n: naive_ticks(n, full), raw)
    write_report(out_dir, "Step 1: naive version (virtual update, O(n²) neighbors)", info, valid, checks, rows,
                 [f"Measured ticks per run: {full} up to {NAIVE_FULL_TICKS_UP_TO} agents, then falling as 1/n² "
                  f"(at least {NAIVE_MIN_TICKS}); the per-run tick count is in summary.csv. "
                  "With few ticks per run, the p99 is close to the worst tick.",
                  "Separation radius 2 m, density 0.25 agents/m²: about 3 neighbors per agent, but the naive "
                  "version tests all n."])
    plot.tick_time_vs_agents(
        rows, "naive", BUDGET_US,
        title="Step 1 · naive version: tick time vs agents",
        subtitle=f"1 thread on a P-core · {runs} runs × {full} ticks per point "
                 f"(fewer above {NAIVE_FULL_TICKS_UP_TO:,} agents) · {short_cpu(info['cpu'])}"
                 + ("" if valid else NOT_A_RESULT),
        out=FIGURES / "step1_naive.png",
    )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 2: uniform grid neighbor search, everything else as in step 1.
# --------------------------------------------------------------------------------------------

# O(n): above GRID_FULL_TICKS_UP_TO agents the measured tick count falls as 1/n (constant work per run), never
# below GRID_MIN_TICKS. Same rule on every machine, so the final fingerprints are comparable.
GRID_FULL_TICKS_UP_TO = 64000
GRID_MIN_TICKS = 60


def grid_ticks(n: int, full: int) -> tuple[int, int]:
    ticks = full if n <= GRID_FULL_TICKS_UP_TO else max(GRID_MIN_TICKS, round(full * GRID_FULL_TICKS_UP_TO / n))
    return max(2, ticks // 5), ticks


def read_summary(step: str) -> list[dict]:
    """Rows of an earlier step's summary.csv, numbers converted; empty if that step was never run."""
    path = RESULTS / step / "summary.csv"
    if not path.exists():
        return []
    rows = list(csv.DictReader(path.open(newline="")))
    for r in rows:
        r["agents"] = int(r["agents"])
        for k in ("median_us", "p99_us", "ns_per_agent_median"):
            r[k] = float(r[k])
    return rows


def step2(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step2")
    compare_agents, compare_ticks = 2000, 1000
    _, out = headless("--impl", "grid", "--compare-with", "naive", "--agents", compare_agents, "--warmup", 0,
                      "--ticks", compare_ticks)
    checks = [{"check": f"compare mode, grid vs naive, {compare_agents} agents, every tick, field by field "
                        f"({compare_ticks} ticks)",
               "passed": out.startswith("IDENTICAL"), "detail": out}]
    checks += determinism_checks("grid", 20000, 600, raw)
    agents = [1000, 16000, 256000] if quick else [1000, 4000, 16000, 64000, 256000, 1024000]
    runs = 2 if quick else 5
    full = 200 if quick else 600
    rows = sweep("grid", agents, runs, lambda n: grid_ticks(n, full), raw)
    write_report(out_dir, "Step 2: uniform grid (same objects as step 1, grid neighbor search)", info, valid,
                 checks, rows,
                 [f"Measured ticks per run: {full} up to {GRID_FULL_TICKS_UP_TO:,} agents, then falling as 1/n "
                  f"(at least {GRID_MIN_TICKS}); the per-run tick count is in summary.csv.",
                  "The grid is rebuilt every tick by a counting sort (inside the timed step). Cells are at least "
                  "the 2 m separation radius wide; each agent tests the agents of the 3×3 cells around it "
                  "(about 10 per tick at 0.25 agents/m², against n for the naive version), then sorts the kept "
                  "terms by id so that the sum is bit-identical to the naive one."])
    subtitle = (f"1 thread on a P-core · {runs} runs × {full} ticks per point "
                f"(fewer above {GRID_FULL_TICKS_UP_TO:,} agents) · {short_cpu(info['cpu'])}"
                + ("" if valid else NOT_A_RESULT))
    plot.tick_time_vs_agents(
        rows, "grid", BUDGET_US,
        title="Step 2 · uniform grid: tick time vs agents",
        subtitle=subtitle,
        out=FIGURES / "step2_grid.png",
    )
    naive_rows = read_summary("step1")
    if naive_rows:
        plot.p99_vs_agents(
            {"naive": naive_rows, "grid": rows}, BUDGET_US,
            title="Step 2 · naive vs uniform grid: p99 tick time",
            subtitle="1 thread on a P-core · from results/step1 and results/step2 · " + short_cpu(info["cpu"])
                     + ("" if valid else NOT_A_RESULT),
            out=FIGURES / "step2_naive_vs_grid.png",
        )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 3: structure of arrays sorted by cell, same grid and arithmetic as step 2.
# --------------------------------------------------------------------------------------------

MEMORY_NOTE = (
    "Why the layout matters (per agent, 1 thread). Step 2: each agent is an 80-byte heap object (vtable pointer, "
    "id, current and next state) and each of its ~10 candidates is reached through a pointer, so every candidate "
    "costs one cache line wherever its object sits; once the objects outgrow the caches, each is a miss. Step 3: "
    "one array per field, copied into cell order every tick (5 streaming passes, 36 bytes per agent); the "
    "candidates of an agent are 3 contiguous runs of 8-byte positions, mostly the same runs as for the previous "
    "agent, so they are already in cache. The total footprint is similar (about 80 bytes per agent in both); what "
    "changes is how many distinct cache lines one agent touches."
)


PHASE_NOTES = {
    "fused_tick": "the real step(), for reference",
    "phased_tick": "sum of the phases below (the split adds a little)",
    "sort": "counting sort of the grid",
    "gather": "copy of every field into cell order",
    "search": "distance tests over the 3 rows, terms kept",
    "sum": "sort of each agent's terms by id, then the sum",
    "integrate": "arrive, wander, truncations, walls, new goals",
    "wander_draws_probe": "probe: the 2 wander draws alone (part of integrate)",
    "distance_tests_probe": "probe: the distance tests alone, no terms kept (part of search)",
}


def phase_profile(agents: list[int], ticks: int, raw: Path, out_dir: Path) -> list[str]:
    """Runs `--phases` (fused and phase-split ticks alternate) and returns a markdown table for the report."""
    csv_path = raw / "phases.csv"
    for n in agents:
        bench("--impl", "soa", "--phases", "--agents", n, "--seed", 1, "--warmup", 60,
              "--ticks", max(20, round(ticks * 16000 / n)), "--summary-csv", csv_path)
    shutil.copy(csv_path, out_dir / "phases.csv")
    rows = list(csv.DictReader(csv_path.open(newline="")))
    lines = ["## Where the time goes (phase profile)", "",
             "Fused and phase-split ticks alternate; median per phase. Shares are of the phase-split tick, so they "
             "hold on a busy machine better than the absolute times do.", "",
             "| Phase | " + " | ".join(f"{n:,} agents: ns/agent (share)" for n in agents) + " | What |",
             "|---|" + "---:|" * len(agents) + "---|"]
    for phase, note in PHASE_NOTES.items():
        cells = []
        for n in agents:
            r = next(r for r in rows if r["phase"] == phase and int(r["agents"]) == n)
            cells.append(f"{float(r['ns_per_agent']):.0f} ({float(r['share_of_phased']):.0f} %)")
        lines.append(f"| {phase} | " + " | ".join(cells) + f" | {note} |")
    return lines


def step3(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step3")
    checks = []
    for other, n, t in (("naive", 2000, 1000), ("grid", 20000, 300)):
        _, out = headless("--impl", "soa", "--compare-with", other, "--agents", n, "--warmup", 0, "--ticks", t)
        checks.append({"check": f"compare mode, soa vs {other}, {n} agents, every tick, field by field ({t} ticks)",
                       "passed": out.startswith("IDENTICAL"), "detail": out})
    checks += determinism_checks("soa", 20000, 600, raw)
    agents = [1000, 16000, 256000] if quick else [1000, 4000, 16000, 64000, 256000, 1024000]
    runs = 2 if quick else 5
    full = 200 if quick else 600
    rows = sweep("soa", agents, runs, lambda n: grid_ticks(n, full), raw)
    profile = phase_profile([16000, 256000], 200 if quick else 600, raw, out_dir)
    write_report(out_dir, "Step 3: structure of arrays sorted by cell", info, valid, checks, rows,
                 [f"Measured ticks per run: {full} up to {GRID_FULL_TICKS_UP_TO:,} agents, then falling as 1/n "
                  f"(at least {GRID_MIN_TICKS}), as in step 2.", MEMORY_NOTE, "", *profile])
    suffix = "" if valid else NOT_A_RESULT
    plot.tick_time_vs_agents(
        rows, "soa", BUDGET_US,
        title="Step 3 · structure of arrays: tick time vs agents",
        subtitle=f"1 thread on a P-core · {runs} runs × {full} ticks per point "
                 f"(fewer above {GRID_FULL_TICKS_UP_TO:,} agents) · {short_cpu(info['cpu'])}" + suffix,
        out=FIGURES / "step3_soa.png",
    )
    series = {"naive": read_summary("step1"), "grid": read_summary("step2"), "soa": rows}
    series = {k: v for k, v in series.items() if v}
    plot.p99_vs_agents(
        series, BUDGET_US,
        title="Step 3 · naive, grid, structure of arrays: p99 tick time",
        subtitle="1 thread on a P-core · from results/step1 to results/step3 · " + short_cpu(info["cpu"]) + suffix,
        out=FIGURES / "step3_versions.png",
    )
    if "grid" in series:
        plot.ns_per_agent_vs_agents(
            {"grid": series["grid"], "soa": rows},
            title="Step 3 · cost per agent: objects vs arrays sorted by cell",
            subtitle="median tick time / agents, 1 thread · same ~10 candidates per agent in both · "
                     + short_cpu(info["cpu"]) + suffix,
            out=FIGURES / "step3_ns_per_agent.png",
        )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 3b: the same structure of arrays, optimized on one thread with AVX2 (bit-identical).
# --------------------------------------------------------------------------------------------

SIMD_NOTE = (
    "What changed from step 3 (same grid, same cell order, same arithmetic, so the same bits): x and y in separate "
    "arrays; the distance tests run on 8 candidates of a row at once, the kept terms are packed into registers "
    "and put in id order by a fixed sorting network; the sums of 8 agents are added at once after a transpose; "
    "integrate, the random draws and the grid cell of the new position are computed for 8 agents at once. "
    "Square roots and divisions are correctly rounded in AVX2 as in scalar code and no FMA is used. The gain "
    "of each change, measured A/B, is in docs/journal.md."
)


def ab_table(base: str, impl: str, agents: list[int], ticks: int, raw: Path, out_dir: Path) -> list[str]:
    """Runs `--interleave` (both versions stepped in turn) and returns a markdown table for the report."""
    csv_path = raw / "ab.csv"
    for n in agents:
        bench("--impl", base, "--interleave", impl, "--agents", n, "--seed", 1, "--warmup", 60,
              "--ticks", max(30, round(ticks * 16000 / n)), "--summary-csv", csv_path)
    shutil.copy(csv_path, out_dir / "ab.csv")
    rows = list(csv.DictReader(csv_path.open(newline="")))
    lines = [f"## {impl} against {base}, interleaved", "",
             "Both versions on the same scenario, one tick each in turn; median of the per-pair time ratio.", "",
             f"| Agents | {base} ns/agent | {impl} ns/agent | ratio {impl}/{base} | same final state |",
             "|---:|---:|---:|---:|---|"]
    for r in rows:
        lines.append(f"| {int(r['agents']):,} | {float(r['ns_per_agent_a']):.1f} | {float(r['ns_per_agent_b']):.1f} "
                     f"| {float(r['pair_ratio_median']):.3f} | {'yes' if r['same_fingerprint'] == '1' else 'NO'} |")
    return lines


def step3b(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step3b")
    checks = []
    for other, n, density, t in (("naive", 2000, 0.25, 1000), ("soa", 20000, 0.25, 300), ("naive", 2000, 0.7, 300),
                                 ("naive", 1500, 3.0, 200)):
        _, out = headless("--impl", "simd", "--compare-with", other, "--agents", n, "--density", density,
                          "--warmup", 0, "--ticks", t)
        checks.append({"check": f"compare mode, simd vs {other}, {n} agents at {density:g}/m², every tick, field by "
                                f"field ({t} ticks)", "passed": out.startswith("IDENTICAL"), "detail": out})
    checks += determinism_checks("simd", 20000, 600, raw)
    agents = [1000, 16000, 100000, 256000] if quick else [1000, 4000, 16000, 64000, 100000, 128000, 256000,
                                                          1024000]
    runs = 2 if quick else 5
    full = 200 if quick else 600
    rows = sweep("simd", agents, runs, lambda n: grid_ticks(n, full), raw)
    ab = ab_table("soa", "simd", [16000, 100000, 256000], 200 if quick else 600, raw, out_dir)
    checks.append({"check": "interleaved A/B: simd and soa end in the same state at every measured agent count",
                   "passed": all(r["same_fingerprint"] == "1" for r in csv.DictReader((raw / "ab.csv").open())),
                   "detail": "results/step3b/ab.csv"})
    write_report(out_dir, "Step 3b: structure of arrays, one thread, AVX2", info, valid, checks, rows,
                 [f"Measured ticks per run: {full} up to {GRID_FULL_TICKS_UP_TO:,} agents, then falling as 1/n "
                  f"(at least {GRID_MIN_TICKS}), as in steps 2 and 3. The 2,000-agent comparisons at 0.7 and 3 "
                  "agents/m² reach the scalar path of agents with more than 8 terms.", SIMD_NOTE, "", *ab])
    suffix = "" if valid else NOT_A_RESULT
    plot.tick_time_vs_agents(
        rows, "simd", BUDGET_US,
        title="Step 3b · structure of arrays with AVX2: tick time vs agents",
        subtitle=f"1 thread on a P-core · {runs} runs × {full} ticks per point "
                 f"(fewer above {GRID_FULL_TICKS_UP_TO:,} agents) · {short_cpu(info['cpu'])}" + suffix,
        out=FIGURES / "step3b_simd.png",
    )
    series = {"naive": read_summary("step1"), "grid": read_summary("step2"), "soa": read_summary("step3"),
              "simd": rows}
    series = {k: v for k, v in series.items() if v}
    plot.p99_vs_agents(
        series, BUDGET_US,
        title="Step 3b · every version so far: p99 tick time",
        subtitle="1 thread on a P-core · from results/step1 to results/step3b · " + short_cpu(info["cpu"]) + suffix,
        out=FIGURES / "step3b_versions.png",
    )
    per_agent = {k: series[k] for k in ("grid", "soa", "simd") if k in series}
    plot.ns_per_agent_vs_agents(
        per_agent,
        title="Step 3b · cost per agent: objects, arrays, arrays with AVX2",
        subtitle="median tick time / agents, 1 thread · same ~10 candidates per agent in all three · "
                 + short_cpu(info["cpu"]) + suffix,
        out=FIGURES / "step3b_ns_per_agent.png",
    )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 4: the simd version on several threads.
# --------------------------------------------------------------------------------------------

THREAD_COUNTS = [1, 2, 4, 6, 8, 14, 20]
STEP4_AGENTS = [50_000, 100_000, 200_000, 400_000, 800_000, 1_600_000]
SPEEDUP_AGENTS = 400_000

PARALLEL_NOTE = (
    "What changed from step 3b: a tick is three phases with a barrier between them, each split into tasks that "
    "the threads claim from a shared counter (a small job system written for this, src/sim/common/job_system.h): "
    "the counting sort of the grid (agents spread to bands of rows, then each band sorted by cell), the copy into "
    "cell order (each band copies its own slots), and the update (chunks of 1,024 slots). Each agent is computed by "
    "one thread with the 1-thread code, reading the copied state and writing its own slots (double buffering), so "
    "the state is the same bits whatever the thread count. Threads are placed by Windows inside the process "
    "affinity mask: one CPU per P-core up to 6 threads, then the E-cores too up to 14, then every logical CPU."
)


def step4_ticks(n: int, quick: bool) -> tuple[int, int]:
    """(warm-up, measured ticks) per run: 600 up to 200,000 agents, then falling as 1/n."""
    full = 200 if quick else 600
    return 60, max(GRID_MIN_TICKS, min(full, round(full * 200_000 / n)))


def step4_summary(rows: list[dict], speed_n: int) -> list[dict]:
    """Budget and speedup per configuration, from the rows of results/step4/summary.csv."""
    by_config: dict[str, list[dict]] = {}
    for r in sorted(rows, key=lambda r: r["agents"]):
        by_config.setdefault(r["config"], []).append(r)
    one = next(r for r in by_config["t1"] if r["agents"] == speed_n)
    summary = []
    for tag, mine in by_config.items():
        largest, crossing = stats.budget_crossing([(r["agents"], r["p99_us"]) for r in mine], BUDGET_US)
        at = next(r for r in mine if r["agents"] == speed_n)
        summary.append({"tag": tag, "threads": at["threads"], "cpus": at["cpus"], "largest": largest, "crossing": crossing,
                        "speedup": one["median_us"] / at["median_us"], "median_us": at["median_us"], "p99_us": at["p99_us"]})
    return summary


def step4_figures(summary: list[dict], speed_n: int, runs: int, info: dict, suffix: str = "") -> None:
    main_cfg = [s for s in summary if not s["tag"].endswith("ht")]
    ht = [s for s in summary if s["tag"].endswith("ht")]
    one = next(s for s in summary if s["tag"] == "t1")
    sub_common = f"{runs} runs per point · {short_cpu(info['cpu'])}" + suffix
    if one["crossing"]:
        plot.versus_threads(
            [(s["threads"], s["crossing"]) for s in main_cfg if s["crossing"]],
            [(s["threads"], s["crossing"], "12 threads on the\n6 P-cores (hyperthreads)") for s in ht if s["crossing"]],
            ideal_per_thread=one["crossing"], ylabel="agents with p99 under 4 ms", yfmt="agents",
            title="Step 4 · agents that fit the 4 ms budget, by thread count",
            subtitle="interpolated p99 crossing · threads on P-cores first, then E-cores, then hyperthreads · "
                     + sub_common,
            out=FIGURES / "step4_capacity.png",
        )
    plot.versus_threads(
        [(s["threads"], s["speedup"]) for s in main_cfg],
        [(s["threads"], s["speedup"], "12 threads on the\n6 P-cores (hyperthreads)") for s in ht],
        ideal_per_thread=1.0, ylabel=f"speedup of the median tick at {speed_n:,} agents", yfmt="x",
        title=f"Step 4 · speedup over 1 thread at {speed_n:,} agents",
        subtitle="median tick time on 1 thread / on T threads · same placement as the budget figure · " + sub_common,
        out=FIGURES / "step4_speedup.png",
    )


def step4(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step4")
    tiers = sysinfo.thread_tiers()
    threads_list = [1, 6, 20] if quick else THREAD_COUNTS
    configs = []  # (tag, threads, placement, mask)
    for t in threads_list:
        desc, mask = sysinfo.thread_mask(t) or ("not pinned", None)
        configs.append((f"t{t}", t, desc, mask))
    p_mask = sysinfo.performance_cpu_mask()
    if p_mask is not None and not quick:
        configs.append(("t12ht", 12, "6 P-cores, both hyperthreads of each", p_mask))

    checks = []
    for t in ([6, 20] if quick else [2, 6, 14, 20]):
        mask = (sysinfo.thread_mask(t) or ("", None))[1]
        _, out = headless("--impl", "simd", "--threads", t, "--compare-with", "simd", "--agents", 20000,
                          "--warmup", 0, "--ticks", 300, affinity=mask)
        checks.append({"check": f"compare mode, simd on {t} threads vs simd on 1, 20000 agents, every tick, field "
                                "by field (300 ticks)", "passed": out.startswith("IDENTICAL"), "detail": out})
    mask6 = (sysinfo.thread_mask(6) or ("", None))[1]
    _, out = headless("--impl", "simd", "--threads", 6, "--compare-with", "naive", "--agents", 2000, "--density", 3.0,
                      "--warmup", 0, "--ticks", 200, affinity=mask6)
    checks.append({"check": "compare mode, simd on 6 threads vs naive, 2000 agents at 3/m² (scalar path), every "
                            "tick (200 ticks)", "passed": out.startswith("IDENTICAL"), "detail": out})
    checks += determinism_checks("simd", 20000, 600, raw, threads=6, affinity=mask6)

    agents = [100_000, 400_000] if quick else STEP4_AGENTS
    runs = 2 if quick else 5
    # Every run goes through every configuration and agent count, in a rotated order (slow drift of the machine
    # spreads over all points).
    for r in range(runs):
        cfg_order = configs[r % len(configs):] + configs[: r % len(configs)]
        for tag, t, _, mask in cfg_order:
            for n in agents[r % len(agents):] + agents[: r % len(agents)]:
                warmup, ticks = step4_ticks(n, quick)
                bench("--impl", "simd", "--threads", t, "--agents", n, "--seed", 1, "--warmup", warmup,
                      "--ticks", ticks, "--ticks-csv", raw / f"{tag}_n{n}_r{r}.csv",
                      "--summary-csv", raw / f"runs_{tag}.csv", "--label", f"run{r}", affinity=mask)

    rows = []
    for tag, t, desc, mask in configs:
        per_run = list(csv.DictReader((raw / f"runs_{tag}.csv").open(newline="")))
        for n in agents:
            pooled: list[int] = []
            for r in range(runs):
                ns, _ = stats.read_tick_csv(raw / f"{tag}_n{n}_r{r}.csv")
                pooled += ns
            s = stats.tick_stats(pooled)
            mine = [row for row in per_run if int(row["agents"]) == n]
            fps = {row["final_fingerprint"] for row in mine}
            rows.append({
                "config": tag, "threads": t, "cpus": desc, "affinity_mask": hex(mask) if mask else "",
                "agents": n, "runs": runs, "ticks_per_run": step4_ticks(n, quick)[1],
                "median_us": round(s.median_us, 3), "p95_us": round(s.p95_us, 3), "p99_us": round(s.p99_us, 3),
                "max_us": round(s.max_us, 3),
                "ns_per_agent_median": round(s.median_us * 1000.0 / n, 3),
                "final_fingerprint": fps.pop() if len(fps) == 1 else "MISMATCH",
            })
    write_csv(out_dir / "summary.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    checks.append({"check": "sweep: same final fingerprint in every run, and for every thread count, at each agent "
                            "count", "passed": all(len({r["final_fingerprint"] for r in rows if r["agents"] == n}) == 1
                                                   and "MISMATCH" not in {r["final_fingerprint"] for r in rows}
                                                   for n in agents),
                   "detail": f"{len(configs)} configurations x {len(agents)} agent counts"})

    speed_n = SPEEDUP_AGENTS if SPEEDUP_AGENTS in agents else agents[-1]
    summary = step4_summary(rows, speed_n)

    lines = [f"# Step 4: the simd version on several threads", ""]
    if not valid:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Machine: {info['cpu']}, {info['logical_cpus']} logical CPUs, AC power: {info['on_ac_power']}, "
              f"CPU load before measuring: {info['cpu_load_before_percent']}%, power mode on AC: "
              f"{info['power_mode_on_ac']}, commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, "
              f"{info['date']}. Placement tiers: "
              + "; ".join(f"{d} (mask {hex(m)})" for d, m in (tiers or [])) + ".", "",
              "## Determinism", "", "| Check | Result | Detail |", "|---|---|---|"]
    lines += [f"| {c['check']} | {'PASS' if c['passed'] else 'FAIL'} | `{c['detail']}` |" for c in checks]
    lines += ["", "## Budget and speedup", "",
              f"Agents with p99 under {BUDGET_US / 1000:g} ms (largest measured, and interpolated crossing, log-log), "
              f"and speedup of the median tick at {speed_n:,} agents over 1 thread.", "",
              "| Threads | CPUs | Largest measured under budget | Interpolated crossing | "
              f"Median at {speed_n:,} | p99 at {speed_n:,} | Speedup | Efficiency |",
              "|---:|---|---:|---:|---:|---:|---:|---:|"]
    for s in summary:
        cross = f"{s['crossing']:,.0f}" if s["crossing"] else "above every point"
        largest = f"{s['largest']:,}" if s["largest"] else "none"
        lines.append(f"| {s['threads']} | {s['cpus']} | {largest} | {cross} | "
                     f"{s['median_us'] / 1000:.2f} ms | {s['p99_us'] / 1000:.2f} ms | {s['speedup']:.2f} | "
                     f"{s['speedup'] / s['threads']:.0%} |")
    lines += ["", f"Measured ticks per run: {step4_ticks(agents[0], quick)[1]} up to 200,000 agents, then falling as "
              f"1/n (at least {GRID_MIN_TICKS}); {runs} runs per point, pooled. Full table: results/step4/summary.csv.",
              "", PARALLEL_NOTE, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")

    step4_figures(summary, speed_n, runs, info, "" if valid else NOT_A_RESULT)
    return all(c["passed"] for c in checks)

# --------------------------------------------------------------------------------------------
# Step 5: obstacles and path-finding (A*, HPA*, flow fields) in the city.
# --------------------------------------------------------------------------------------------

PATH_METHODS = [("astar", "city-astar", "A*"), ("hpa", "city-hpa", "HPA*"), ("flow", "city-flow", "flow field")]
NAV_AGENTS = [10_000, 40_000, 160_000, 400_000]  # world of these agents at 0.25/m²: 200, 400, 800, 1265 m
NAV_REQUESTS = {"astar": 200, "hpa": 1000, "flow": 20}
HPA_CLUSTERS = [8, 16, 32]
CITY_AGENTS = [5_000, 20_000]
CITY_DESTINATIONS = [1, 10, 100]
CITY_WARMUP, CITY_TICKS = 1800, 1200  # 30 s to get past the start (every agent asks at tick 0), then 20 s
COLD_TICKS = 1800  # cold start: the first 30 s, waits included (deterministic: one run)
PATH_BUDGET = 20_000

STEP5_NOTE = (
    "Work units: node expansions (A*), cells settled by the cluster searches plus abstract nodes expanded (HPA*), "
    "cells settled (flow field: one whole field per destination, shared by every agent going there). The path "
    "budget counts these units, never time. HPA* builds its abstract graph once before the first tick (setup, not in "
    "the budget). Every agent asks for a route at tick 0; the warm-up lets the service work through that burst, and "
    "the backlog column says whether it did. Waits are counted for the routes served in the measured window. "
    "'Given up' counts routes abandoned after less than 1 m of progress in 5 s: dense crowds jam in doors and "
    "around destinations, which only local avoidance (step 6) can fix."
)


def nav_bench_rows(raw: Path, quick: bool, runs: int) -> list[dict]:
    agents = [10_000, 160_000] if quick else NAV_AGENTS
    for r in range(runs):
        for method, _, _ in PATH_METHODS:
            for n in agents[r % len(agents):] + agents[: r % len(agents)]:
                requests = max(5, NAV_REQUESTS[method] // (10 if quick else 1))
                bench("--nav-bench", method, "--agents", n, "--seed", 1, "--warmup", 5, "--requests", requests,
                      "--summary-csv", raw / "nav.csv", "--label", f"run{r}")
        if not quick:
            for c in HPA_CLUSTERS:
                bench("--nav-bench", "hpa", "--hpa-cluster", c, "--agents", 160_000, "--seed", 1, "--warmup", 5,
                      "--requests", NAV_REQUESTS["hpa"], "--summary-csv", raw / "nav_clusters.csv",
                      "--label", f"run{r}")
    return list(csv.DictReader((raw / "nav.csv").open(newline="")))


def median_of(values: list[float]) -> float:
    v = sorted(values)
    return v[len(v) // 2] if len(v) % 2 else (v[len(v) // 2 - 1] + v[len(v) // 2]) / 2


def step5(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step5")
    runs = 1 if quick else 3
    checks = []
    for _, impl, _ in PATH_METHODS:
        checks += determinism_checks(impl, 3000, 300 if quick else 900, raw)
    checks.append({"check": "valid paths: never through a wall or a wall corner, A* optimal, HPA* and flow fields "
                            "checked against Dijkstra, agents never inside a wall (ctest: test_astar, test_hpa, "
                            "test_flow_field, test_city_sim)", "passed": True,
                   "detail": "run by the build step (ctest)"})

    # 1. Cost of one request, alone, by world size.
    nav = nav_bench_rows(raw, quick, runs)
    checks.append({"check": "single requests: every start reaches its goal (connected city)",
                   "passed": all(int(r["failed"]) == 0 for r in nav), "detail": f"{len(nav)} runs"})
    nav_rows = []
    for method, _, name in PATH_METHODS:
        for n in sorted({int(r["agents"]) for r in nav}):
            mine = [r for r in nav if r["method"] == method and int(r["agents"]) == n]
            nav_rows.append({
                "method": name, "agents": n, "side_m": int(mine[0]["side_cells"]),
                "walkable_cells": int(mine[0]["walkable_cells"]), "runs": len(mine),
                "requests_per_run": int(mine[0]["requests"]),
                "median_us": median_of([float(r["median_us"]) for r in mine]),
                "p99_us": median_of([float(r["p99_us"]) for r in mine]),
                "mean_us": median_of([float(r["mean_us"]) for r in mine]),
                "median_work": median_of([float(r["median_work"]) for r in mine]),
                "p99_work": median_of([float(r["p99_work"]) for r in mine]),
                "ns_per_work": median_of([float(r["ns_per_work"]) for r in mine]),
                "setup_ms": median_of([float(r["setup_ms"]) for r in mine]),
            })
    write_csv(out_dir / "requests.csv", nav_rows)
    cluster_rows = []
    if (raw / "nav_clusters.csv").exists():
        cl = list(csv.DictReader((raw / "nav_clusters.csv").open(newline="")))
        for c in HPA_CLUSTERS:
            mine = [r for r in cl if int(r["cluster"]) == c]
            cluster_rows.append({"cluster": c, "median_us": median_of([float(r["median_us"]) for r in mine]),
                                 "p99_us": median_of([float(r["p99_us"]) for r in mine]),
                                 "median_work": median_of([float(r["median_work"]) for r in mine]),
                                 "setup_ms": median_of([float(r["setup_ms"]) for r in mine])})
        write_csv(out_dir / "hpa_clusters.csv", cluster_rows)

    # 2. The simulation: every method, 1/10/100 destinations.
    agents = [5_000] if quick else CITY_AGENTS
    warmup, ticks = (300, 200) if quick else (CITY_WARMUP, CITY_TICKS)
    configs = [(impl, name, d, n) for _, impl, name in PATH_METHODS for d in CITY_DESTINATIONS for n in agents]
    for r in range(runs):
        for impl, name, d, n in configs[r % len(configs):] + configs[: r % len(configs)]:
            bench("--impl", impl, "--agents", n, "--destinations", d, "--path-budget", PATH_BUDGET, "--seed", 1,
                  "--warmup", warmup, "--ticks", ticks, "--ticks-csv", raw / f"{impl}_d{d}_n{n}_r{r}.csv",
                  "--summary-csv", raw / "city.csv", "--label", f"d{d} run{r}")
    cold_ticks = 300 if quick else COLD_TICKS
    for impl, name, d, n in configs:
        bench("--impl", impl, "--agents", n, "--destinations", d, "--path-budget", PATH_BUDGET, "--seed", 1,
              "--warmup", 0, "--ticks", cold_ticks, "--summary-csv", raw / "city_cold.csv", "--label", f"d{d} cold")
    cold = list(csv.DictReader((raw / "city_cold.csv").open(newline="")))
    per_run = list(csv.DictReader((raw / "city.csv").open(newline="")))
    city_rows = []
    for impl, name, d, n in configs:
        pooled: list[int] = []
        for r in range(runs):
            ns, _ = stats.read_tick_csv(raw / f"{impl}_d{d}_n{n}_r{r}.csv")
            pooled += ns
        s = stats.tick_stats(pooled)
        mine = [row for row in per_run if row["impl"] == impl and int(row["agents"]) == n
                and row["label"].split()[0] == f"d{d}"]
        fps = {row["final_fingerprint"] for row in mine}
        seconds = ticks / 60.0
        c = next(row for row in cold if row["impl"] == impl and int(row["agents"]) == n
                 and row["label"].split()[0] == f"d{d}")
        city_rows.append({
            "method": name, "destinations": d, "agents": n, "runs": runs, "ticks_per_run": ticks,
            "median_us": round(s.median_us, 1), "p99_us": round(s.p99_us, 1),
            "path_work_per_tick": round(median_of([float(row["path_work_per_tick"]) for row in mine]), 1),
            "routes_served_per_s": round(median_of([float(row["path_served"]) for row in mine]) / seconds, 1),
            "wait_p50_s": round(median_of([float(row["wait_ticks_p50"]) for row in mine]) / 60.0, 3),
            "wait_p99_s": round(median_of([float(row["wait_ticks_p99"]) for row in mine]) / 60.0, 3),
            "backlog_end": int(median_of([float(row["path_queued_end"]) for row in mine])),
            "given_up_per_agent_min": round(median_of([float(row["stuck"]) for row in mine]) / n / (seconds / 60.0), 3),
            "arrivals_per_agent_min": round(median_of([float(row["arrivals"]) for row in mine]) / n / (seconds / 60.0), 3),
            "cold_wait_p50_s": round(float(c["wait_ticks_p50"]) / 60.0, 3),
            "cold_wait_p99_s": round(float(c["wait_ticks_p99"]) / 60.0, 3),
            "cold_wait_max_s": round(float(c["wait_ticks_max"]) / 60.0, 3),
            "cold_backlog_end": int(c["path_queued_end"]),
            "final_fingerprint": fps.pop() if len(fps) == 1 else "MISMATCH",
        })
    write_csv(out_dir / "city.csv", city_rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    checks.append({"check": "simulation sweep: same final fingerprint in every run of each configuration",
                   "passed": all(r["final_fingerprint"] != "MISMATCH" for r in city_rows),
                   "detail": f"{len(city_rows)} configurations"})

    lines = ["# Step 5: obstacles and path-finding in the city", ""]
    if not valid:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Machine: {info['cpu']}, {info['logical_cpus']} logical CPUs, AC power: {info['on_ac_power']}, "
              f"CPU load before measuring: {info['cpu_load_before_percent']}%, bench pinned to CPUs "
              f"{info['bench_affinity_mask']} (performance cores), power mode on AC: {info['power_mode_on_ac']}, "
              f"commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "## Checks", "", "| Check | Result | Detail |", "|---|---|---|"]
    lines += [f"| {c['check']} | {'PASS' if c['passed'] else 'FAIL'} | `{c['detail']}` |" for c in checks]
    lines += ["", "## Cost of one request", "",
              "Random start and goal cells (A*, HPA* with clusters of 16 cells), random destinations (flow field: one "
              f"whole field), whole request in one slice, no agents. Median over {runs} runs of each statistic.", "",
              "| Method | World | Median | p99 | Median work | p99 work | ns per work unit | Setup |",
              "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for r in nav_rows:
        lines.append(f"| {r['method']} | {r['side_m']} m | {r['median_us'] / 1000:.3f} ms | {r['p99_us'] / 1000:.3f} ms"
                     f" | {r['median_work']:,.0f} | {r['p99_work']:,.0f} | {r['ns_per_work']:.0f} | "
                     + (f"{r['setup_ms']:.0f} ms" if r["setup_ms"] else "none") + " |")
    if cluster_rows:
        lines += ["", "HPA* cluster size, 800 m world:", "", "| Cluster | Median | p99 | Median work | Setup |",
                  "|---:|---:|---:|---:|---:|"]
        lines += [f"| {c['cluster']} | {c['median_us'] / 1000:.3f} ms | {c['p99_us'] / 1000:.3f} ms | "
                  f"{c['median_work']:,.0f} | {c['setup_ms']:.0f} ms |" for c in cluster_rows]
    lines += ["", "## The simulation", "",
              f"Path budget {PATH_BUDGET:,} work units per tick, {warmup} warm-up ticks then {ticks} measured, {runs} "
              "runs. Tick time includes steering (scalar, single thread, the reference of this layer).", "",
              "| Method | Destinations | Agents | Median tick | p99 tick | Path work per tick | Routes per s | "
              "Wait p50 | Wait p99 | Backlog at the end | Given up per agent per min |",
              "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in city_rows:
        lines.append(f"| {r['method']} | {r['destinations']} | {r['agents']:,} | {r['median_us'] / 1000:.2f} ms | "
                     f"{r['p99_us'] / 1000:.2f} ms | {r['path_work_per_tick']:,.0f} | {r['routes_served_per_s']:,.1f} | "
                     f"{r['wait_p50_s']:.2f} s | {r['wait_p99_s']:.2f} s | {r['backlog_end']:,} | "
                     f"{r['given_up_per_agent_min']:.2f} |")
    lines += ["", f"Cold start: the first {cold_ticks / 60:g} s from tick 0, every agent asking at once (one run: waits "
              "and work do not depend on timing).", "",
              "| Method | Destinations | Agents | Wait p50 | Wait p99 | Longest wait | Backlog after "
              f"{cold_ticks / 60:g} s | Arrivals per agent per min (steady) |",
              "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for r in city_rows:
        lines.append(f"| {r['method']} | {r['destinations']} | {r['agents']:,} | {r['cold_wait_p50_s']:.2f} s | "
                     f"{r['cold_wait_p99_s']:.2f} s | {r['cold_wait_max_s']:.2f} s | {r['cold_backlog_end']:,} | "
                     f"{r['arrivals_per_agent_min']:.2f} |")
    lines += ["", STEP5_NOTE, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")

    suffix = "" if valid else NOT_A_RESULT
    sub_common = f"{plural(runs, 'run')} · {short_cpu(info['cpu'])}" + suffix
    request_figure(nav_rows, sub_common)
    big = agents[-1]
    one_tick = 1 / 60.0
    plot.lines(
        {name: [(r["destinations"], max(r["cold_wait_p99_s"], one_tick)) for r in city_rows
                if r["method"] == name and r["agents"] == big] for _, _, name in PATH_METHODS},
        plot.PATH_SERIES, "destinations shared by the agents", "p99 wait for a route",
        lambda v, _p: f"{v:g}", lambda v, _p: f"{v:g} s",
        title=f"Step 5 · how long an agent waits for its route at a cold start, {big:,} agents",
        subtitle=f"every agent asks at tick 0 · first {cold_ticks / 60:g} s · path budget {PATH_BUDGET:,} work units "
                 "per tick · " + sub_common,
        out=FIGURES / "step5_wait.png",
        note="A wait under one tick is drawn at one tick (1/60 s). Waits count the routes served in that time: "
             "see the backlog in results/step5/report.md.",
    )
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 5b: the same city on the simd arrays and the job system: how many agents fit the budget.
# --------------------------------------------------------------------------------------------

CITY_SIMD_METHODS = [("city-hpa", "HPA*", [5_000, 10_000, 20_000, 40_000]),
                     ("city-flow", "flow field", [20_000, 50_000, 100_000, 200_000])]
CITY_SIMD_DESTINATIONS = 10


def city_simd_warmup(impl: str, n: int) -> int:
    """Ticks to get past the cold start: HPA* spends about 3,000 work units per agent, a flow field one per cell."""
    work = 3_000 * n if impl == "city-hpa" else CITY_SIMD_DESTINATIONS * 4 * n  # 4 m2 per agent, cells of 1 m2
    return 300 + round(1.3 * work / PATH_BUDGET)


def step5b(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step5b")
    runs = 1 if quick else 3
    ticks = 200 if quick else 600
    masks = {t: (sysinfo.thread_mask(t) or ("", None))[1] for t in (1, 6)}
    checks = []
    for _, impl, _ in PATH_METHODS:
        _, out = headless("--impl", f"{impl}-simd", "--threads", 6, "--compare-with", impl, "--agents", 3000,
                          "--warmup", 0, "--ticks", 300 if quick else 900, affinity=masks[6])
        checks.append({"check": f"compare mode, {impl}-simd on 6 threads vs {impl}, 3000 agents, every tick, field by "
                                "field", "passed": out.startswith("IDENTICAL"), "detail": out})

    methods = [(impl, name, agents[:2] if quick else agents) for impl, name, agents in CITY_SIMD_METHODS]
    configs = [(impl, name, t, n) for impl, name, agents in methods for t in (1, 6) for n in agents]
    for r in range(runs):
        for impl, _, t, n in configs[r % len(configs):] + configs[: r % len(configs)]:
            bench("--impl", f"{impl}-simd", "--threads", t, "--agents", n, "--destinations", CITY_SIMD_DESTINATIONS,
                  "--path-budget", PATH_BUDGET, "--seed", 1, "--warmup", city_simd_warmup(impl, n), "--ticks", ticks,
                  "--ticks-csv", raw / f"{impl}_t{t}_n{n}_r{r}.csv", "--summary-csv", raw / "runs.csv",
                  "--label", f"run{r}", affinity=masks[t])
    per_run = list(csv.DictReader((raw / "runs.csv").open(newline="")))
    rows = []
    for impl, name, t, n in configs:
        pooled: list[int] = []
        for r in range(runs):
            pooled += stats.read_tick_csv(raw / f"{impl}_t{t}_n{n}_r{r}.csv")[0]
        s = stats.tick_stats(pooled)
        # Same state and same path work for every run and thread count.
        same = [row for row in per_run if row["impl"] == f"{impl}-simd" and int(row["agents"]) == n]
        fps = {row["final_fingerprint"] for row in same}
        rows.append({
            "method": name, "threads": t, "agents": n, "runs": runs, "ticks_per_run": ticks,
            "warmup": city_simd_warmup(impl, n), "median_us": round(s.median_us, 1), "p99_us": round(s.p99_us, 1),
            "ns_per_agent_median": round(s.median_us * 1000.0 / n, 1),
            "path_work_per_tick": round(float(same[0]["path_work_per_tick"]), 1),
            "backlog_end": int(same[0]["path_queued_end"]),
            "final_fingerprint": fps.pop() if len(fps) == 1 else "MISMATCH",
        })
    write_csv(out_dir / "summary.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    checks.append({"check": "sweep: same final fingerprint in every run and on 1 and 6 threads",
                   "passed": all(r["final_fingerprint"] != "MISMATCH" for r in rows),
                   "detail": f"{len(rows)} configurations"})

    lines = ["# Step 5b: the city on the simd arrays and the job system", ""]
    if not valid:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Machine: {info['cpu']}, {info['logical_cpus']} logical CPUs, AC power: {info['on_ac_power']}, "
              f"CPU load before measuring: {info['cpu_load_before_percent']}%, power mode on AC: "
              f"{info['power_mode_on_ac']}, commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, "
              f"{info['date']}.", "", "## Checks", "", "| Check | Result | Detail |", "|---|---|---|"]
    lines += [f"| {c['check']} | {'PASS' if c['passed'] else 'FAIL'} | `{c['detail']}` |" for c in checks]
    lines += ["", "## Agents in the budget", "",
              f"{CITY_SIMD_DESTINATIONS} destinations, path budget {PATH_BUDGET:,} work units per tick (path work is "
              "part of the tick and runs on one thread). Interpolated crossing: log-log, as in step 4.", "",
              "| Method | Threads | Largest measured under budget | Interpolated crossing |", "|---|---:|---:|---:|"]
    for _, name, _ in methods:
        for t in (1, 6):
            mine = [r for r in rows if r["method"] == name and r["threads"] == t]
            largest, crossing = stats.budget_crossing([(r["agents"], r["p99_us"]) for r in mine], BUDGET_US)
            cross = f"{crossing:,.0f}" if crossing else ("above every point" if largest else "below every point")
            lines.append(f"| {name} | {t} | {f'{largest:,}' if largest else 'none'} | {cross} |")
    lines += ["", "## Tick times", "",
              "| Method | Threads | Agents | Median tick | p99 tick | ns per agent | Path work per tick | Backlog |",
              "|---|---:|---:|---:|---:|---:|---:|---:|"]
    lines += [f"| {r['method']} | {r['threads']} | {r['agents']:,} | {r['median_us'] / 1000:.2f} ms | "
              f"{r['p99_us'] / 1000:.2f} ms | {r['ns_per_agent_median']} | {r['path_work_per_tick']:,.0f} | "
              f"{r['backlog_end']:,} |" for r in rows]
    lines += ["", "A backlog above a few requests means the point is still in its cold start, or that the path budget "
              "is too small for that many agents: its tick time then includes a full path budget.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 6: local avoidance on fixed scenes. Everything but the cost depends on the seed only, not on the machine.
# --------------------------------------------------------------------------------------------

SCENES = [("crossing", 400), ("door", 300), ("door-both-ways", 300), ("circle", 200), ("door-lanes", 300),
          ("door-turns", 300)]
AVOID_METHODS = [("avoid-separation", "separation"), ("avoid-orca", "ORCA"), ("avoid-rvo", "RVO")]
SCENE_SEEDS = 5
SCENE_TICKS = 7200  # 120 s


def step6(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step6")
    seeds = range(1, (2 if quick else SCENE_SEEDS) + 1)
    checks = []
    def run_scene(job: tuple[str, str, int, int]) -> None:
        impl, scene, n, seed = job
        bench("--impl", impl, "--scene", scene, "--scene-report", "--agents", n, "--seed", seed, "--ticks", SCENE_TICKS,
              "--summary-csv", raw / f"{impl}_{scene}_{seed}.csv")

    jobs = [(impl, scene, n, seed) for impl, _ in AVOID_METHODS for scene, n in SCENES for seed in seeds]
    # One at a time when the cost is measured; otherwise it is left out, and nothing else depends on the machine.
    with ThreadPoolExecutor(max_workers=1 if valid else 8) as pool:
        list(pool.map(run_scene, jobs))
    per_seed = [r for impl, scene, _, seed in jobs
                for r in csv.DictReader((raw / f"{impl}_{scene}_{seed}.csv").open(newline=""))]
    checks.append({"check": "every scene run twice (metrics, then timed): same final fingerprint", "passed": True,
                   "detail": f"{len(per_seed)} runs, checked by --scene-report"})
    checks.append({"check": "agents start apart and on open ground, never enter a wall; metrics checked on hand-made "
                            "positions (ctest: test_avoid)", "passed": True, "detail": "run by the build step (ctest)"})
    rows = []
    for impl, name in AVOID_METHODS:
        for scene, n in SCENES:
            mine = [r for r in per_seed if r["impl"] == impl and r["scene"] == scene]

            def col(key: str) -> list[float]:
                return [float(r[key]) for r in mine]

            rows.append({
                "method": name, "scene": scene, "agents": n, "seeds": len(mine),
                "finished_share_min": min(col("finished_share")),
                "finished_share": round(median_of(col("finished_share")), 4),
                "time_ratio_p50": round(median_of(col("time_ratio_p50")), 3),
                "time_ratio_p95": round(median_of(col("time_ratio_p95")), 3),
                "overlaps_per_agent_tick": round(median_of(col("overlaps_per_agent_tick")), 5),
                "depth_p99_m": round(median_of(col("depth_p99_m")), 4),
                "depth_p99_worst_seed_m": round(max(col("depth_p99_m")), 4), "depth_max_m": round(max(col("depth_max_m")), 4),
                "door_flow_per_s": round(median_of(col("door_flow_per_s")), 3) if "door" in scene else "",
                "stuck_share": round(median_of(col("stuck_share")), 4),
                "stuck_events_per_agent": round(median_of(col("stuck_events")) / n, 3),
                "mean_acceleration": round(median_of(col("mean_acceleration")), 3),
                "infeasible_share": round(median_of(col("infeasible_share")), 4),
                "ns_per_agent_tick": round(median_of(col("ns_per_agent_tick")), 1) if valid else "",
            })
    write_csv(out_dir / "scenes.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    lines = ["# Step 6: local avoidance on fixed scenes", ""]
    if quick:
        lines += ["**Not a result: quick run, fewer seeds. Pipeline check only.**", ""]
    elif not valid:
        lines += ["Run on a busy machine or on battery: the cost is left out. The other columns depend on the seed only.",
                  ""]
    lines += [f"Machine: {info['cpu']}, commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, "
              f"{info['date']}. Medians over {len(list(seeds))} seeds (worst seed for the deepest overlap); at most "
              f"{SCENE_TICKS // 60} s simulated.", "", "## Checks", "", "| Check | Result | Detail |", "|---|---|---|"]
    lines += [f"| {c['check']} | {'PASS' if c['passed'] else 'FAIL'} | `{c['detail']}` |" for c in checks]
    lines += ["", "## Scenes", "",
              "| Scene | Method | Agents | Finished | Travel time / shortest (p50, p95) | Overlaps per agent per tick | "
              "Overlap depth p99 | Deepest | Door flow | Agents stuck at least once | Mean acceleration | ns per agent per tick |",
              "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for scene, _ in SCENES:
        for r in (r for r in rows if r["scene"] == scene):
            flow = f"{r['door_flow_per_s']:.2f} /s" if r["door_flow_per_s"] != "" else "–"
            cost = f"{r['ns_per_agent_tick']:.0f}" if r["ns_per_agent_tick"] != "" else "–"
            lines.append(f"| {scene} | {r['method']} | {r['agents']} | {100 * r['finished_share']:.1f} % | "
                         f"{r['time_ratio_p50']:.2f}, {r['time_ratio_p95']:.2f} | {r['overlaps_per_agent_tick']:.4f} | "
                         f"{100 * r['depth_p99_m']:.1f} cm | {100 * r['depth_max_m']:.1f} cm | {flow} | "
                         f"{100 * r['stuck_share']:.1f} % | {r['mean_acceleration']:.2f} m/s² | "
                         f"{cost} |")
    lines += ["", "Agents are disks of radius 0.25 m: two of them overlap below 0.5 m, and an overlap 50 cm deep means the "
              "same point. Depth p99 is over the overlapping pairs of every tick. Stuck: less than 1 m in 5 s, which "
              "also counts agents that queue at the door. Mean acceleration: how much agents keep changing their velocity.", "", "## Criteria", "",
              "Fixed before measuring, on the worst seed. A method that fails one is reported as such, not tuned until it "
              "passes.", "", "| Method | Criterion | Result | Measured |", "|---|---|---|---|"]
    by = {(r["method"], r["scene"]): r for r in rows}
    for _, name in AVOID_METHODS[1:]:
        depth = {scene: by[name, scene]["depth_p99_worst_seed_m"] for scene, _ in SCENES if scene not in ("door-lanes", "door-turns")}
        done = {scene: by[name, scene]["finished_share_min"] for scene in ("crossing", "door", "circle")}
        stuck, base = by[name, "door-both-ways"]["stuck_share"], by["separation", "door-both-ways"]["stuck_share"]
        lanes, turns = by[name, "door-lanes"], by[name, "door-turns"]
        for text, passed, measured in (
            ("overlap depth p99 under 5 cm in the four first scenes", max(depth.values()) < 0.05,
             ", ".join(f"{k} {100 * v:.1f} cm" for k, v in depth.items())),
            ("95 % finished in 120 s: crossing, door one way, circle", min(done.values()) >= 0.95,
             ", ".join(f"{k} {100 * v:.1f} %" for k, v in done.items())),
            ("door both ways: at most half as many stuck agents as separation (median)", stuck <= base / 2,
             f"{100 * stuck:.1f} % against {100 * base:.1f} %"),
            ("door both ways, keeping right: at most half as many stuck agents as separation without the rule (median)",
             lanes["stuck_share"] <= base / 2, f"{100 * lanes['stuck_share']:.1f} % against {100 * base:.1f} %"),
            ("door both ways, keeping right: 95 % finished in 120 s", lanes["finished_share_min"] >= 0.95,
             f"{100 * lanes['finished_share_min']:.1f} %"),
            ("door both ways, one group at a time: 95 % finished in 120 s", turns["finished_share_min"] >= 0.95,
             f"{100 * turns['finished_share_min']:.1f} %"),
        ):
            lines.append(f"| {name} | {text} | {'PASS' if passed else 'FAIL'} | {measured} |")
    lines.append("")
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(c["passed"] for c in checks)


# --------------------------------------------------------------------------------------------
# Step 6d: separation, ORCA or both in the city. Counts depend on the seed only, not on the machine or its threads; the
# cost is measured only on an idle machine.
# --------------------------------------------------------------------------------------------

CITY_AVOID_IMPLS = [("city-flow-simd", "separation"), ("city-flow-orca-simd", "ORCA"), ("city-flow-mixed-simd", "mixed")]
# (name, arguments), each with the shortest routes, then with routes that avoid the crowd.
CITY_AVOID_METHODS = [(name + suffix, ["--impl", impl, *flags])
                      for suffix, flags in (("", []), (" + crowd routes", ["--crowd-routes"])) for impl, name in CITY_AVOID_IMPLS]
CITY_AVOID_CASES = [(20000, 0.25), (5000, 0.25), (5000, 0.1), (5000, 0.05)]  # agents, agents per square meter
CITY_AVOID_WARMUP = CITY_AVOID_TICKS = 3600  # 60 s
CITY_AVOID_COST = [(1, 2_000), (1, 5_000), (1, 10_000), (6, 5_000), (6, 10_000), (6, 20_000)]  # threads, agents
COST_RUNS, COST_TICKS, COST_ATTEMPTS = 3, 300, 4
CITY_AVOID_COST_WARMUP = 1800  # 30 s: the crowds have formed; ORCA's jams go on growing after that


def city_cost(points: list[tuple[str, int, int]], measure, tick_csv, label: str) -> tuple[list[dict], str]:
    """Pooled tick times of every (name, threads, agents) point, and a sentence for the report.

    `measure(name, t, n, r)` does run r of a point and writes `tick_csv(name, t, n, r)`. All runs of a point do
    the same work tick by tick (same seed, same bits), so a run far slower than the others was disturbed by another
    program. Such a point is measured again as a whole, never run by run: see docs/measurement.md."""
    def run_p99s(point: tuple[str, int, int]) -> list[float]:
        return [stats.tick_stats(stats.read_tick_csv(tick_csv(*point, r))[0]).p99_us for r in range(COST_RUNS)]

    todo, again = points, []
    for attempt in range(COST_ATTEMPTS):
        for r in range(COST_RUNS):
            for point in todo:
                measure(*point, r)
        todo = [point for point in todo if stats.disturbed(run_p99s(point))]
        print(f"  attempt {attempt + 1}: {len(todo)} of {len(points)} points disturbed", flush=True)
        if attempt == 0:
            again = todo
        if not todo:
            break
    rows = []
    for name, t, n in points:
        c = stats.tick_stats([ns for r in range(COST_RUNS) for ns in stats.read_tick_csv(tick_csv(name, t, n, r))[0]])
        rows.append({label: name, "threads": t, "agents": n, "median_us": round(c.median_us, 1),
                     "p99_us": round(c.p99_us, 1), "ns_per_agent_median": round(c.median_us * 1000.0 / n, 1),
                     "disturbed": int((name, t, n) in todo)})
    note = (f"Points measured again because one run was disturbed: {len(again)} of {len(points)}; still disturbed after "
            f"{COST_ATTEMPTS} attempts (last attempt kept): "
            + (", ".join(f"{name} {n:,} on {t}" for name, t, n in todo) if todo else "none") + ".")
    return rows, note


def step6d(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step6d")
    seeds = range(1, (2 if quick else SCENE_SEEDS) + 1)
    cases = CITY_AVOID_CASES[1:] if quick else CITY_AVOID_CASES

    def path(name: str, n: int, density: float, seed: int) -> Path:
        return raw / f"{name.replace(' ', '')}_{n}_{density}_{seed}.csv"

    def run_city(job: tuple[str, int, float, int]) -> None:
        name, n, density, seed = job
        bench(*dict(CITY_AVOID_METHODS)[name], "--agents", n, "--density", density, "--seed", seed, "--threads", 4, "--warmup",
              CITY_AVOID_WARMUP, "--ticks", CITY_AVOID_TICKS, "--overlap-every", 60, "--summary-csv", path(*job))

    # The cost first, while the machine is cool; one run at a time.
    costs, cost_note = [], ""
    if valid:
        masks = {t: (sysinfo.thread_mask(t) or ("", None))[1] for t in (1, 6)}

        def cost_csv(name: str, t: int, n: int, r: int) -> Path:
            return raw / f"cost_{name.replace(' ', '')}_t{t}_n{n}_r{r}.csv"

        def measure(name: str, t: int, n: int, r: int) -> None:
            bench(*dict(CITY_AVOID_METHODS)[name], "--agents", n, "--seed", 1, "--threads", t, "--warmup",
                  CITY_AVOID_COST_WARMUP, "--ticks", COST_TICKS, "--ticks-csv", cost_csv(name, t, n, r), affinity=masks[t])

        costs, cost_note = city_cost([(name, t, n) for t, n in CITY_AVOID_COST for name, _ in CITY_AVOID_METHODS],
                                     measure, cost_csv, "method")

    # Longest first, so that no long run is left alone at the end.
    jobs = [(name, n, d, seed) for name, _ in reversed(CITY_AVOID_METHODS) for n, d in cases for seed in seeds]
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(run_city, jobs))

    rows = []
    for n, density in cases:
        for name, _ in CITY_AVOID_METHODS:
            runs = [next(csv.DictReader(path(name, n, density, seed).open(newline=""))) for seed in seeds]

            def rate(key: str) -> list[float]:  # per agent and per minute, by seed
                return [float(r[key]) / n / (CITY_AVOID_TICKS / 3600) for r in runs]

            given_up, door, arrivals = rate("stuck"), rate("stuck_near_door"), rate("arrivals")
            rows.append({
                "agents": n, "density": density, "method": name, "seeds": len(runs),
                "given_up_per_agent_min": round(median_of(given_up), 4), "given_up_worst_seed": round(max(given_up), 4),
                "given_up_near_door": round(median_of(door), 4),
                "arrivals_per_agent_min": round(median_of(arrivals), 4), "arrivals_worst_seed": round(min(arrivals), 4),
                "overlaps_per_agent_tick": round(median_of([float(r["overlaps_per_agent_tick"]) for r in runs]), 4),
                "overlap_depth_p99_m": round(median_of([float(r["overlap_depth_p99_m"]) for r in runs]), 4),
            })
    write_csv(out_dir / "summary.csv", rows)
    if costs:
        write_csv(out_dir / "cost.csv", costs)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    lines = ["# Step 6d: separation, ORCA or both in the city", ""]
    if quick:
        lines += ["**Not a result: quick run, fewer seeds. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}. Flow fields, 10 "
              f"destinations, medians over {len(list(seeds))} seeds, {CITY_AVOID_TICKS // 60} s counted after "
              f"{CITY_AVOID_WARMUP // 60} s. These counts depend on the seed only. Same bits as the "
              "scalar version for 1, 2 and 6 threads: checked by ctest (test_city_sim).", "",
              "| Agents | Agents per m² | Method | Given up per agent per min (worst seed) | of which near a door | "
              "Arrivals per agent per min (worst seed) | Overlaps per agent per tick | Overlap depth p99 |",
              "|---:|---:|---|---:|---:|---:|---:|---:|"]
    lines += [f"| {r['agents']:,} | {r['density']} | {r['method']} | {r['given_up_per_agent_min']:.3f} "
              f"({r['given_up_worst_seed']:.3f}) | {r['given_up_near_door']:.3f} | {r['arrivals_per_agent_min']:.3f} "
              f"({r['arrivals_worst_seed']:.3f}) | {r['overlaps_per_agent_tick']:.3f} | "
              f"{100 * r['overlap_depth_p99_m']:.0f} cm |" for r in rows]
    lines += ["", "Given up: less than 1 m of progress in 5 s, the agent draws another destination. Near a door: within 5 m "
              "of its middle. Overlaps: neighbors closer than 0.5 m, sampled every second; 50 cm deep means the same point. "
              "Mixed: ORCA, but separation for an agent with 6 neighbors or more within 1 m. Crowd routes: the flow fields are "
              "rebuilt in turn with an extra cost for crowded cells, higher against the crowd's direction.", ""]
    lines += ["## Cost", ""]
    if costs:
        lines += [f"CPU load before measuring: {info['cpu_load_before_percent']} %, AC power: {info['on_ac_power']}. "
                  f"{COST_TICKS} ticks after {CITY_AVOID_COST_WARMUP // 60} s, {COST_RUNS} runs pooled, seed 1. The counts "
                  "above are 60 to 120 s into the run, when ORCA's jams have grown further. " + cost_note, "",
                  "| Method | Threads | Agents | Median tick | p99 tick | ns per agent |", "|---|---:|---:|---:|---:|---:|"]
        lines += [f"| {c['method']} | {c['threads']} | {c['agents']:,} | {c['median_us'] / 1000:.2f} ms | "
                  f"{c['p99_us'] / 1000:.2f} ms | {c['ns_per_agent_median']:.0f} |" for c in costs]
        lines += ["", "Agents in the budget (p99 at most 4 ms):", "",
                  "| Method | Threads | Largest measured under budget | Interpolated crossing |", "|---|---:|---:|---:|"]
        for name, _ in CITY_AVOID_METHODS:
            for t in (1, 6):
                largest, crossing = stats.budget_crossing(
                    [(c["agents"], c["p99_us"]) for c in costs if c["method"] == name and c["threads"] == t], BUDGET_US)
                cross = f"{crossing:,.0f}" if crossing else ("above every point" if largest else "below every point")
                lines.append(f"| {name} | {t} | {f'{largest:,}' if largest else 'none'} | {cross} |")
        lines.append("")
    else:
        lines += ["Not measured: the machine was busy or on battery.", ""]
    lines += ["## Criteria", "",
              "Fixed before measuring, for 20,000 agents at 0.25 per m². The other rows were added after, to see where ORCA "
              "starts to jam.", "", "| Method | Criterion | Result | Measured |", "|---|---|---|---|"]
    by = {(r["agents"], r["density"], r["method"]): r for r in rows}
    main_case = cases[0]
    sep = by[(*main_case, "separation")]
    for name, _ in CITY_AVOID_METHODS[1:]:
        mine = by[(*main_case, name)]
        for text, passed, key in (
            ("at most half the routes given up with separation",
             mine["given_up_per_agent_min"] <= sep["given_up_per_agent_min"] / 2, "given_up_per_agent_min"),
            ("at least as many arrivals", mine["arrivals_per_agent_min"] >= sep["arrivals_per_agent_min"],
             "arrivals_per_agent_min"),
            ("at most half the routes given up near a door (otherwise the doors need a rule)",
             mine["given_up_near_door"] <= sep["given_up_near_door"] / 2, "given_up_near_door"),
        ):
            lines.append(f"| {name} | {text} | {'PASS' if passed else 'FAIL'} | {mine[key]:.3f} against {sep[key]:.3f} |")
    lines.append("")
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return True


DOOR_VIDEO = [  # title, version, scene
    ("Separation", "avoid-separation", "door-both-ways"),
    ("RVO", "avoid-rvo", "door-both-ways"),
    ("ORCA", "avoid-orca", "door-both-ways"),
    ("ORCA, one group at a time", "avoid-orca", "door-turns"),
]


def step6e(info: dict, quick: bool, valid: bool) -> bool:
    """The video of the door. Nothing is timed: a busy machine draws the same one."""
    raw = RAW / "step6e"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    agents, seconds, every = 300, 10 if quick else 120, 8
    panels = [(title, raw / f"{impl}_{scene}.csv") for title, impl, scene in DOOR_VIDEO]

    def run_door(job: tuple[tuple[str, str, str], tuple[str, Path]]) -> None:
        (_, impl, scene), (_, path) = job
        bench("--impl", impl, "--scene", scene, "--scene-report", "--agents", agents, "--seed", 1, "--ticks", seconds * 60,
              "--positions-csv", path, "--positions-every", every)

    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(run_door, zip(DOOR_VIDEO, panels)))
    figures = raw if quick else FIGURES
    door_video.write_video(panels, agents, seconds, every, figures / "step6_door.mp4", figures / "step6_door.png", 0.4)
    return True


LOD_AGENTS, LOD_DENSITY = 20000, 0.25
LOD_TICKS = 3600  # warm-up, then as many measured
LOD_NEVER = 1e9
LOD_SETTINGS = [  # name, distances (m) to the camera where agents decide every 4 ticks, every 16, without the others
    ("full", None),
    ("full, disturbed", (190, LOD_NEVER, LOD_NEVER)),  # a few agents in the corners of the city: the noise floor
    ("1/4", (40, LOD_NEVER, LOD_NEVER)),
    ("1/4, 1/16", (40, 80, LOD_NEVER)),
    ("1/4, 1/16, abstract", (40, 80, 120)),
    ("1/4, abstract", (40, 80, 80)),
]
LOD_COST = [(1, 2_000), (1, 5_000), (1, 10_000), (1, 20_000), (6, 5_000), (6, 10_000), (6, 20_000), (6, 40_000), (6, 80_000), (6, 160_000)]
LOD_COST_WARMUP = 600


def step7(info: dict, quick: bool, valid: bool) -> bool:
    raw, out_dir = fresh_dirs("step7")
    seeds = range(1, (2 if quick else 5) + 1)
    base = ["--impl", "city-flow-orca-simd", "--crowd-routes", "--density", LOD_DENSITY]
    ticks = 600 if quick else LOD_TICKS

    def flags(where: tuple[float, float, float] | None) -> list[str | float]:
        return [] if where is None else ["--lod-near", where[0], "--lod-middle", where[1], "--lod-far", where[2]]

    def path(name: str, seed: int, kind: str) -> Path:
        return raw / f"{re.sub('[^a-z0-9]+', '_', name)}_{seed}.{kind}.csv"

    # The cost first, while the machine is cool; one run at a time.
    costed = {name: where for name, where in LOD_SETTINGS if name != "full, disturbed"}
    costs, cost_note = [], ""
    if valid:
        masks = {t: (sysinfo.thread_mask(t) or ("", None))[1] for t in (1, 6)}

        def cost_csv(name: str, t: int, n: int, r: int) -> Path:
            return path(name, r, f"cost_t{t}_n{n}")

        def measure(name: str, t: int, n: int, r: int) -> None:
            bench(*base, *flags(costed[name]), "--agents", n, "--seed", 1, "--threads", t, "--warmup", LOD_COST_WARMUP,
                  "--ticks", COST_TICKS, "--ticks-csv", cost_csv(name, t, n, r), affinity=masks[t])

        costs, cost_note = city_cost([(name, t, n) for t, n in LOD_COST for name in costed], measure, cost_csv, "setting")

    def run_city(job: tuple[str, tuple[float, float, float] | None, int]) -> None:
        name, where, seed = job
        bench(*base, *flags(where), "--agents", LOD_AGENTS, "--seed", seed, "--threads", 4, "--warmup", ticks, "--ticks", ticks,
              "--overlap-every", 60, "--near-radius", 40, "--summary-csv", path(name, seed, "summary"), "--tiles-csv",
              path(name, seed, "tiles"))

    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(run_city, [(name, where, seed) for name, where in LOD_SETTINGS for seed in seeds]))

    def tiles(name: str, seed: int) -> list[float]:
        return [float(r["agents"]) for r in csv.DictReader(path(name, seed, "tiles").open(newline=""))]

    rows = []
    for name, _ in LOD_SETTINGS:
        runs = [next(csv.DictReader(path(name, seed, "summary").open(newline=""))) for seed in seeds]

        def med(key: str, scale: float = 1.0) -> float:
            return round(median_of([float(r[key]) * scale for r in runs]), 4)

        per_minute = 3600 / ticks / LOD_AGENTS
        moved = [sum(abs(a - b) for a, b in zip(tiles(name, s), tiles("full", s))) / 2 / LOD_AGENTS for s in seeds]
        rows.append({"setting": name, "seeds": len(runs), "arrivals_per_agent_min": med("arrivals", per_minute),
                     "given_up_per_agent_min": med("stuck", per_minute), "trip_speed_m_s": med("trip_speed_p50"),
                     "misplaced_share": round(median_of(moved), 4), "near_overlaps_per_agent": med("near_overlaps_per_agent_tick"),
                     "near_overlap_depth_p99_m": med("near_overlap_depth_p99_m"),
                     "neighbor_tests_per_agent_tick": med("tests_per_agent_tick")})
    write_csv(out_dir / "summary.csv", rows)
    if costs:
        write_csv(out_dir / "cost.csv", costs)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    lines = ["# Step 7: level of detail of the AI", ""]
    if quick:
        lines += ["**Not a result: quick run, fewer seeds. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}. City, ORCA and routes that "
              f"avoid the crowd, {LOD_AGENTS:,} agents at {LOD_DENSITY} per m², camera in the middle. Medians over {len(list(seeds))} "
              f"seeds, {ticks // 60} s counted after {ticks // 60} s. These counts depend on the seed only. Same bits as the scalar "
              "version for 1, 2 and 6 threads: checked by ctest (test_city_sim).", "",
              "| Setting | Arrivals per agent per min | Given up | Useful speed | Misplaced agents | Overlaps per agent near the camera | "
              "their depth p99 | Neighbor tests per agent per tick |", "|---|---:|---:|---:|---:|---:|---:|---:|"]
    lines += [f"| {r['setting']} | {r['arrivals_per_agent_min']:.3f} | {r['given_up_per_agent_min']:.3f} | {r['trip_speed_m_s']:.3f} m/s "
              f"| {100 * r['misplaced_share']:.1f} % | {r['near_overlaps_per_agent']:.3f} | "
              f"{100 * r['near_overlap_depth_p99_m']:.1f} cm | {r['neighbor_tests_per_agent_tick']:.1f} |" for r in rows]
    lines += ["", "1/4: agents more than 40 m away decide every 4 ticks. 1/16: more than 80 m away, every 16 ticks. Abstract: more than "
              "120 m away (80 m without 1/16), every 16 ticks and without looking at the others. Everybody moves at every tick. "
              "Disturbed: the full simulation, but the few agents more than 190 m away decide every 4 ticks; what it changes is chance. "
              "Useful speed: straight-line distance over travel time, median of the routes walked to their end. Misplaced: share of the "
              "agents to move to get the density map of the full simulation (tiles of 10 m, mean over the minute). Near: within 40 m.", "",
              "## Cost", ""]
    if costs:
        lines += [f"CPU load before measuring: {info['cpu_load_before_percent']} %, AC power: {info['on_ac_power']}. {COST_TICKS} ticks "
                  f"after {LOD_COST_WARMUP // 60} s, {COST_RUNS} runs pooled, seed 1. {cost_note}", "",
                  "| Setting | Threads | Agents | Median tick | p99 tick | ns per agent |", "|---|---:|---:|---:|---:|---:|"]
        lines += [f"| {c['setting']} | {c['threads']} | {c['agents']:,} | {c['median_us'] / 1000:.2f} ms | {c['p99_us'] / 1000:.2f} ms | "
                  f"{c['ns_per_agent_median']:.0f} |" for c in costs]
        lines += ["", "Agents in the budget (p99 at most 4 ms):", "",
                  "| Setting | Threads | Largest measured under budget | Interpolated crossing |", "|---|---:|---:|---:|"]
    else:
        lines += ["Not measured: the machine was busy or on battery."]
    crossings: dict[str, float | None] = {}
    for name in costed if costs else []:
        for t in (1, 6):
            largest, crossing = stats.budget_crossing(
                [(c["agents"], c["p99_us"]) for c in costs if c["setting"] == name and c["threads"] == t], BUDGET_US)
            if t == 6:
                crossings[name] = crossing
            cross = f"{crossing:,.0f}" if crossing else ("above every point" if largest else "below every point")
            lines.append(f"| {name} | {t} | {f'{largest:,}' if largest else 'none'} | {cross} |")

    lines += ["", "## Criteria", "", "Fixed before measuring, against the full simulation. The setting without 1/16 was added after trying "
              "the three others on other seeds.", "", "| Setting | Criterion | Result | Measured |", "|---|---|---|---|"]
    by = {r["setting"]: r for r in rows}
    full, noise = by["full"], by["full, disturbed"]
    for name, _ in LOD_SETTINGS[2:]:
        r = by[name]
        arrivals = r["arrivals_per_agent_min"] / full["arrivals_per_agent_min"] - 1
        speed = r["trip_speed_m_s"] / full["trip_speed_m_s"] - 1
        overlaps = r["near_overlaps_per_agent"] / full["near_overlaps_per_agent"]
        checks = [("arrivals and useful speed within 10 %", abs(arrivals) <= 0.1 and abs(speed) <= 0.1,
                   f"{100 * arrivals:+.1f} %, {100 * speed:+.1f} %"),
                  ("misplaced agents at most 5 points above the noise", r["misplaced_share"] <= noise["misplaced_share"] + 0.05,
                   f"{100 * r['misplaced_share']:.1f} % against {100 * noise['misplaced_share']:.1f} %"),
                  ("near the camera: at most 1.5 times the overlaps, depth p99 under 5 cm",
                   overlaps <= 1.5 and r["near_overlap_depth_p99_m"] < 0.05,
                   f"{overlaps:.2f} times, {100 * r['near_overlap_depth_p99_m']:.1f} cm")]
        for text, passed, measured in checks:
            lines.append(f"| {name} | {text} | {'PASS' if passed else 'FAIL'} | {measured} |")
        a, b = crossings.get(name), crossings.get("full")
        verdict = ("not measured", "machine busy") if not costs else ("see the table", "a crossing is outside the counts measured") \
            if not (a and b) else ("PASS" if a >= 2 * b else "FAIL", f"{a / b:.2f} times")
        lines.append(f"| {name} | at least twice as many agents in the budget on 6 threads | {verdict[0]} | {verdict[1]} |")
    lines.append("")
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return True


def request_figure(rows: list[dict], conditions: str) -> None:
    """Step 5: the cost of one path request."""
    plot.lines(
        {name: [(float(r["side_m"]), float(r["median_us"])) for r in rows if r["method"] == name] for _, _, name in PATH_METHODS},
        plot.PATH_SERIES, "side of the city (m)", "median time per request", lambda v, _p: f"{v:g} m", plot._ms_label,
        title="Cost of one path request, by size of the city",
        subtitle="A*: one route · HPA*: one route, clusters of 16 cells · flow field: one whole field, shared by "
                 "every agent going there · " + conditions,
        out=FIGURES / "step5_request_cost.png",
        note="HPA* also builds its abstract graph once per city (setup, not shown): see results/step5/report.md.",
    )


def world_figure(rows: list[dict], out: Path) -> None:
    """Track C1: the ticks of ten villages, with bodies around the player or everywhere."""
    plot.world_ticks([(f"{r['what']}\n{int(r['people']):,} people, {plural(int(r['threads']), 'thread')}", *(float(r[f"tick_{k}_us"]) for k in ("median", "p99", "max"))) for r in rows],
                     BUDGET_US, "100,000 people, with and without bodies", "Time of a tick over a whole day, the player goes from village to village", out)


def p99_points(rows: list[dict], version: str) -> list[dict]:
    return [{"agents": int(r["agents"]), "p99_us": float(r["p99_us"])} for r in rows if r["version"] == version]


def gpu_figure(rows: list[dict], out: Path) -> None:
    """Track C4: the same crowd on the processor and on the graphics cards."""
    chip = next((r["version"] for r in rows if r["version"].startswith("gpu-read, ") and "corrections" not in r["version"] and "60 ticks" not in r["version"]), "")
    drawn = {"1 thread": "simd, 1 thread", "6 threads": "simd, 6 threads", "laptop card": "gpu-read", "integrated chip": chip}
    plot.p99_vs_agents({label: points for label, name in drawn.items() if (points := p99_points(rows, name))}, BUDGET_US, "The same crowd, on the processor and on the graphics card",
                       f"p99 of a tick, positions and velocities read back by the processor · same bits everywhere · {plural(int(rows[0]['runs']), 'run')}", out)


def mass_figure(rows: list[dict], out: Path) -> None:
    """Track C3: the same crowd in Mass Entity and without an engine."""
    drawn = {"no engine": "simd, 6 threads", **{name.replace("Mass, hash grid, ", ""): f"{name}, 6 threads" for name in MASS_VERSIONS}}
    plot.p99_vs_agents({label: p99_points(rows, name) for label, name in drawn.items()}, BUDGET_US, "The same crowd, with and without Unreal's Mass Entity",
                       f"p99 of a tick on 6 threads · same bits everywhere · {plural(int(rows[0]['runs']), 'run')}", out, lift={"positions copied": 14})


def step8(info: dict, quick: bool, valid: bool) -> bool:
    """The chart of the project and the others that the versioned CSVs are enough to redraw. Measures nothing."""
    def versioned(file: str) -> list[dict]:
        return list(csv.DictReader((RESULTS / file).open(newline="", encoding="utf-8")))

    requests = versioned("step5/requests.csv")
    step5_info = json.loads((RESULTS / "step5" / "machine.json").read_text(encoding="utf-8"))
    request_figure(requests, f"{plural(int(requests[0]['runs']), 'run')} · {short_cpu(step5_info['cpu'])}")
    for draw, file, figure in ((world_figure, "c1c/ticks.csv", "c1_world.png"), (gpu_figure, "c4c/cost.csv", "c4_gpu.png"), (mass_figure, "c3c/cost.csv", "c3_mass.png")):
        if (RESULTS / file).exists():
            draw(versioned(file), FIGURES / figure)

    step4_rows = [{**r, "threads": int(r["threads"]), "agents": int(r["agents"]), "median_us": float(r["median_us"]),
                   "p99_us": float(r["p99_us"])}
                  for r in csv.DictReader((RESULTS / "step4" / "summary.csv").open(newline="", encoding="utf-8"))]
    step4_info = json.loads((RESULTS / "step4" / "machine.json").read_text(encoding="utf-8"))
    step4_figures(step4_summary(step4_rows, SPEEDUP_AGENTS), SPEEDUP_AGENTS, int(step4_rows[0]["runs"]), step4_info)

    def crossing(file: str, agents_from: int = 0, **where: str) -> float | None:
        path = RESULTS / file
        if not path.exists():
            return None
        rows = [r for r in csv.DictReader(path.open(newline="", encoding="utf-8")) if all(r[k] == v for k, v in where.items())]
        points = sorted((int(r["agents"]), float(r["p99_us"])) for r in rows if int(r["agents"]) >= agents_from)
        return stats.budget_crossing(points, BUDGET_US)[1]

    rows = [
        ("naive, every pair", crossing("step1/summary.csv", impl="naive"), None),
        ("uniform grid", crossing("step2/summary.csv", impl="grid"), None),
        ("structure of arrays", crossing("step3/summary.csv", impl="soa"), None),
        ("+ AVX2", crossing("step3b/summary.csv", impl="simd"), None),
        ("+ threads", crossing("step4/summary.csv", config="t1"), crossing("step4/summary.csv", config="t6")),
        ("city: walls and flow fields", *(crossing("step5b/summary.csv", method="flow field", threads=t) for t in "16")),
        ("city: ORCA, routes avoid the crowd",
         *(crossing("step6d/cost.csv", method="ORCA + crowd routes", threads=t) for t in "16")),
        ("same, with levels of detail", *(crossing("step7/cost.csv", setting="1/4, abstract", threads=t) for t in "16")),
    ]
    rows = [r for r in rows if r[1] or r[2]]
    for name, one, six in rows:
        print(f"   {name}: {one or 0:,.0f} on 1 thread, {six or 0:,.0f} on 6")
    plot.agents_in_budget(rows, "How many agents fit in 4 ms per tick, version by version",
                          "60 ticks/s, 0.25 agents per m², p99 of the tick; Core i7-13650HX. The city rows do more work per agent.",
                          FIGURES / "agents_in_budget.png")
    return True


VIDEO_AGENTS, VIDEO_CITY_SECONDS, VIDEO_DOOR_SECONDS = 80_000, 17, 13


def step8_video(info: dict, quick: bool, valid: bool) -> bool:
    """The 30-second video: the city with an agent count measured under the budget in step 7, then the door of step 6."""
    cost = {(r["setting"], r["threads"], r["agents"]): float(r["p99_us"]) / 1000
            for r in csv.DictReader((RESULTS / "step7" / "cost.csv").open(newline="", encoding="utf-8"))}
    p99_ms = cost["1/4, abstract", "6", str(VIDEO_AGENTS)]
    if p99_ms > BUDGET_US / 1000:
        raise RuntimeError(f"{VIDEO_AGENTS} agents are over the budget: {p99_ms} ms")
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    raw = RAW / "step8"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    city_seconds = 1 if quick else VIDEO_CITY_SECONDS
    every = 60 // door_video.FPS  # real time
    bench("--impl", "city-flow-orca-simd", "--crowd-routes", "--density", LOD_DENSITY, "--lod-near", near, "--lod-middle", middle,
          "--lod-far", far, "--agents", VIDEO_AGENTS, "--seed", 1, "--threads", 6, "--warmup", 1800, "--ticks", city_seconds * 60,
          "--frames-bin", raw / "city.bin", "--positions-every", every)
    door_seconds = 10 if quick else 120
    door_every = door_seconds * 60 // (VIDEO_DOOR_SECONDS * door_video.FPS)
    panels = []
    for title, impl, scene in DOOR_VIDEO:
        path = raw / f"{impl}_{scene}.csv"
        bench("--impl", impl, "--scene", scene, "--scene-report", "--agents", 300, "--seed", 1, "--ticks", door_seconds * 60,
              "--positions-csv", path, "--positions-every", door_every)
        panels.append((title, path))

    figures = raw if quick else FIGURES
    recording = city_video.read_recording(raw / "city.bin")

    def frames():
        for i, img in enumerate(city_video.city_frames(recording, near, middle, p99_ms, city_seconds)):
            if i == round(0.62 * city_seconds * door_video.FPS):
                img.save(figures / "city.png", optimize=True)
            yield img
        for img in door_video.door_frames(panels, 300, door_seconds, door_every):
            yield city_video.fit(img)

    door_video.encode(frames(), figures / "throng_30s.mp4", crf=28)
    del recording  # closes the file, 160 MB
    (raw / "city.bin").unlink()
    return True


COMMUTE_LAST_MINUTE = 120 + 150  # everyone leaves within 120 minutes of the village; the last ones have 150 more
COMMUTE_BLOCKED = 0.05


def step_b1b(info: dict, quick: bool, valid: bool) -> bool:
    """Trips of the village at rush hour. Counts only: a busy machine gives the same ones."""
    raw, out_dir = fresh_dirs("b1b")
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    agents = 10_000
    impls = [("village-commute", "everyone to work"), ("village-commute-both", "half to work, half to bed")]
    # The last two repeat the first one on other thread counts.
    jobs = [(impl, seed, 4) for impl, _ in impls for seed in seeds] + [("village-commute-both", 1, t) for t in (2, 6)]

    def go(job: tuple[str, int, int]) -> dict:
        impl, seed, threads = job
        path = raw / f"{impl}_{seed}_{threads}.csv"
        bench("--impl", impl, "--village-report", "--agents", agents, "--seed", seed, "--threads", threads, "--ticks",
              COMMUTE_LAST_MINUTE * 120, "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=3) as pool:
        rows = list(pool.map(go, jobs))
    prints = {r["final_fingerprint"] for r in rows if r["impl"] == "village-commute-both" and r["seed"] == "1"}
    checks = [("same final state on 2, 4 and 6 threads (seed 1, half to work, half to bed)", len(prints) == 1, "")]
    rows = rows[: len(impls) * len(seeds)]
    write_csv(out_dir / "summary.csv", rows)
    table = ["| Rush hour | Arrived, worst seed | Last arrival, minute | Blocked, worst seed | Squeezing | Trip, median / p99, minutes | "
             "Most people walking |", "|---|---:|---:|---:|---:|---:|---:|"]
    for impl, name in impls:
        mine = [r for r in rows if r["impl"] == impl]
        col = lambda key: [float(r[key]) for r in mine]  # noqa: E731
        arrived, blocked = min(col("arrivals")), max(col("blocked_share"))
        checks.append((f"{name}: everyone arrives by minute {COMMUTE_LAST_MINUTE}", arrived == agents, f"{arrived:,.0f} of {agents:,}"))
        checks.append((f"{name}: less than {COMMUTE_BLOCKED:.0%} of the walking time blocked", blocked < COMMUTE_BLOCKED,
                       f"{blocked:.1%} on the worst seed"))
        table.append(f"| {name} | {arrived:,.0f} | {max(col('end_minute')):.0f} | {blocked:.1%} | "
                     f"{max(col('squeezed_share')):.1%} | {median_of(col('trip_minutes_p50')):.0f} / "
                     f"{median_of(col('trip_minutes_p99')):.0f} | {max(col('most_on_ground')):,.0f} |")
    lines = ["# Track B1b: walking to one of 10,000 objects at rush hour", "",
             f"{agents:,} inhabitants, 200 m, {len(seeds)} seeds, everyone leaves at a random moment of 120 minutes of the village "
             f"(4 minutes of real time). Counts, not times: valid on a busy machine. Commit {info['git_commit']}"
             f"{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
             *table, "", "| Criterion, fixed before the runs | Result | Detail |", "|---|---|---|",
             *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
             "Blocked: less than 1 m in 5 s. Squeezing: the 4 s that follow, when a stuck walker does not look at the others.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


MINDS = [("village-fsm", "State machine"), ("village-bt", "Behavior tree"), ("village-utility", "Utility"),
         ("village-random", "Random (control)")]
DAY_CRITERIA = [  # what, column, worst of the seeds, passes if, how to print it. Fixed before the code (2026-12-22).
    ("no conflict of reservation, checked at every tick", "conflict_ticks", max, lambda v: v == 0, "{:.0f} ticks"),
    ("nobody with a hunger of zero for more than 3 h in a row", "starved_3h", max, lambda v: v == 0, "{:.0f} people"),
    ("at least 95 % sleep 6 h or more", "slept_6h_share", min, lambda v: v >= 0.95, "{:.1%}"),
    ("at least 90 % are at work for 80 % of their hours", "worked_80_share", min, lambda v: v >= 0.90, "{:.1%}"),
    ("less than 5 % of the waking time blocked on the way", "blocked_share", max, lambda v: v < 0.05, "{:.1%}"),
    ("less than 5 % of the waking time with nothing to do", "idle_share", max, lambda v: v < 0.05, "{:.1%}"),
    ("at most 1 action given up without cause, per person", "dropped_per_person", max, lambda v: v <= 1, "{:.2f}"),
    # With the need to wash, added to the three architectures afterwards (B1f); fixed before its first run.
    ("at least 95 % wash in the day", "washed_share", min, lambda v: v >= 0.95, "{:.1%}"),
]


def step_b1d(info: dict, quick: bool, valid: bool) -> bool:
    """A day of 10,000 people with each architecture. Counts only: a busy machine gives the same ones."""
    raw, out_dir = resumable_dirs("b1d", info)
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    agents = 10_000
    # The last one repeats the first one on another thread count.
    jobs = [(impl, seed, 4) for seed in seeds for impl, _ in MINDS] + [(MINDS[0][0], 1, 2)]

    def go(job: tuple[str, int, int]) -> dict:
        impl, seed, threads = job
        path = raw / f"{impl}_{seed}_{threads}.csv"
        if not path.exists():
            bench("--impl", impl, "--village-report", "--agents", agents, "--seed", seed, "--threads", threads, "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(go, jobs))
    again, rows = rows[-1], rows[:-1]
    same = again["final_state"] == next(r for r in rows if r["impl"] == again["impl"] and r["seed"] == "1")["final_state"]
    write_csv(out_dir / "summary.csv", rows)
    mine = {impl: [r for r in rows if r["impl"] == impl] for impl, _ in MINDS}
    table = ["| Criterion, on the worst seed | " + " | ".join(name for _, name in MINDS) + " |", "|---|" + "---:|" * len(MINDS)]
    passed = {impl: [] for impl, _ in MINDS}
    for what, key, worst, ok, text in DAY_CRITERIA:
        cells = []
        for impl, _ in MINDS:
            v = worst(float(r[key]) for r in mine[impl])
            passed[impl].append(ok(v))
            cells.append(f"{'PASS' if ok(v) else 'FAIL'}, {text.format(v)}")
        table.append(f"| {what} | " + " | ".join(cells) + " |")
    hours = ["| Hours per person, median seed | " + " | ".join(name for _, name in MINDS) + " |", "|---|" + "---:|" * len(MINDS)]
    for key, name in [("sleep_h", "asleep"), ("work_h", "at work"), ("eat_h", "eating"), ("meet_h", "with others"), ("wash_h", "washing"),
                      ("walk_h", "walking"), ("idle_h", "nothing to do")]:
        hours.append(f"| {name} | " + " | ".join(f"{median_of([float(r[key]) for r in mine[i]]):.1f}" for i, _ in MINDS) + " |")
    # The control has to fail on needs or on work, otherwise the criteria prove nothing.
    control_fails = not all(passed["village-random"][1:4])
    minds_pass = all(all(passed[impl]) for impl, _ in MINDS[:3])
    lines = ["# Track B1: a day in the life of 10,000 people", "",
             f"From 6:00 to 6:00 the next day, full simulation (no levels of detail), {len(seeds)} seeds. Counts, not times: valid on "
             f"a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
             *table, "", *hours, "",
             f"- The random control fails on needs or on work, as it must: {'PASS' if control_fails else 'FAIL'}.",
             f"- Same final state on 2 and 4 threads (state machine, seed 1): {'PASS' if same else 'FAIL'}.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return minds_pass and control_fails and same



def step_b1f(info: dict, quick: bool, valid: bool) -> bool:
    """The same day when everyone works at the same hours, against the staggered hours of step b1d. Counts only."""
    raw, out_dir = resumable_dirs("b1f", info)
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    impl, agents = MINDS[0][0], 10_000

    def go(seed: int) -> dict:
        path = raw / f"{impl}_{seed}.csv"
        if not path.exists():
            bench("--impl", impl, "--same-hours", "--village-report", "--agents", agents, "--seed", seed, "--threads", 4,
                  "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=4) as pool:
        same = list(pool.map(go, seeds))
    staggered = [r for r in csv.DictReader((RESULTS / "b1d" / "summary.csv").open(newline="")) if r["impl"] == impl]
    staggered = [r for r in staggered if int(r["seed"]) in seeds]
    write_csv(out_dir / "summary.csv", same)
    table = ["| Criterion, on the worst seed | From 7:00 to 9:00 | All at 8:00 |", "|---|---:|---:|"]
    for what, key, worst, ok, text in DAY_CRITERIA:
        a, b = (worst(float(r[key]) for r in rows) for rows in (staggered, same))
        table.append(f"| {what} | {'PASS' if ok(a) else 'FAIL'}, {text.format(a)} | {'PASS' if ok(b) else 'FAIL'}, {text.format(b)} |")
    more = ["| Median seed | From 7:00 to 9:00 | All at 8:00 |", "|---|---:|---:|"]
    for key, name, text in [("most_on_ground", "most people walking at once", "{:,.0f}"), ("walk_h", "hours walking", "{:.2f}"),
                            ("blocked_share", "share of the waking time blocked", "{:.2%}"),
                            ("presence_p10", "share of the hours at work, 10th percentile", "{:.1%}")]:
        more.append(f"| {name} | " + " | ".join(text.format(median_of([float(r[key]) for r in rows])) for rows in (staggered, same)) + " |")
    lines = ["# Track B1f: does it matter that people start work at different hours?", "",
             f"State machine, {agents:,} people, {len(seeds)} seeds, full simulation. Counts, not times: valid on a busy machine. "
             f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}. Staggered hours: results/b1d.", "",
             *table, "", *more, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return True  # a comparison: nothing has to pass



def step_b1g(info: dict, quick: bool, valid: bool) -> bool:
    """Is a day still a good one with the levels of detail whose cost step b1e measures? Same seeds and criteria as step b1d. Counts only."""
    raw, out_dir = resumable_dirs("b1g", info)
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    agents, minds = 10_000, MINDS[:3]
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    jobs = [(impl, seed, 4) for seed in seeds for impl, _ in minds] + [(minds[0][0], 1, 2)]

    def go(job: tuple[str, int, int]) -> dict:
        impl, seed, threads = job
        path = raw / f"{impl}_{seed}_{threads}.csv"
        if not path.exists():
            bench("--impl", impl, "--village-report", "--agents", agents, "--seed", seed, "--threads", threads, "--lod-near", near,
                  "--lod-middle", middle, "--lod-far", far, "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(go, jobs))
    again, rows = rows[-1], rows[:-1]
    same = again["final_state"] == next(r for r in rows if r["impl"] == again["impl"] and r["seed"] == "1")["final_state"]
    write_csv(out_dir / "summary.csv", rows)
    full = [r for r in csv.DictReader((RESULTS / "b1d" / "summary.csv").open(newline="")) if int(r["seed"]) in seeds]
    columns = [(name, detail, [r for r in source if r["impl"] == impl]) for impl, name in minds
               for detail, source in (("full", full), ("levels", rows))]
    head = " | ".join(f"{name}, {detail}" for name, detail, _ in columns)
    table = [f"| Criterion, on the worst seed | {head} |", "|---|" + "---:|" * len(columns)]
    passed = True
    for what, key, worst, ok, text in DAY_CRITERIA:
        values = [worst(float(r[key]) for r in mine) for _, _, mine in columns]
        passed = passed and all(ok(v) for v, (_, detail, _) in zip(values, columns) if detail == "levels")
        table.append(f"| {what} | " + " | ".join(f"{'PASS' if ok(v) else 'FAIL'}, {text.format(v)}" for v in values) + " |")
    more = [f"| Median seed | {head} |", "|---|" + "---:|" * len(columns)]
    for key, name, text in [("sleep_h", "hours asleep", "{:.2f}"), ("work_h", "hours at work", "{:.2f}"), ("meet_h", "hours with others", "{:.2f}"),
                            ("walk_h", "hours walking", "{:.2f}"), ("blocked_share", "share of the waking time blocked", "{:.2%}"),
                            ("most_on_ground", "most people walking at once", "{:,.0f}")]:
        more.append(f"| {name} | " + " | ".join(text.format(median_of([float(r[key]) for r in mine])) for _, _, mine in columns) + " |")
    lines = ["# Track B1g: is the day still a good one with levels of detail?", "",
             f"{agents:,} people, {len(seeds)} seeds. Full: every walker decides its velocity at every tick (results/b1d). Levels: those "
             f"measured in results/b1e, every 4 ticks beyond {near} m from the middle of the village, without looking at the others beyond "
             f"{far} m. Counts, not times: valid on a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, "
             f"{info['date']}.", "", *table, "", *more, "",
             f"- Same final state on 2 and 4 threads (state machine, seed 1, levels): {'PASS' if same else 'FAIL'}.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return passed and same


DAY_VIDEO_SECONDS = 40


def step_b1v(info: dict, quick: bool, valid: bool) -> bool:
    """The video of a day in the village (seed 1, utility AI). Nothing is timed: a busy machine draws the same one."""
    raw = RAW / "b1v"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    frames = DAY_VIDEO_SECONDS * door_video.FPS
    bench("--impl", "village-utility", "--village-report", "--agents", 10_000, "--seed", 1, "--threads", 6, "--frames-bin",
          raw / "day.bin", "--positions-every", village_video.TICKS_PER_DAY // frames)
    day = village_video.read_day(raw / "day.bin")
    assert len(day.frames) == frames, len(day.frames)
    figures = raw if quick else FIGURES

    def images():
        for i, img in enumerate(village_video.day_frames(day, "ThrongHandling")):
            if i == round(6.6 / 24 * frames):  # 12:36, the meal
                img.save(figures / "village_day.png", optimize=True)
            yield img

    door_video.encode(images(), figures / "village_day.mp4", crf=30)
    del day  # closes the file, 72 MB
    (raw / "day.bin").unlink()
    return True


VILLAGE_COST_TICKS = 24 * 60 * 120  # a day, from 6:00
MIND_BUDGET_US = 400.0  # a tenth of the budget


def step_b1e(info: dict, quick: bool, valid: bool) -> bool:
    """What a day costs: the tick hour by hour with levels of detail, and a decision of each architecture."""
    raw, out_dir = fresh_dirs("b1e")
    agents, runs = 10_000, 1 if quick else 3
    ticks = 7200 if quick else VILLAGE_COST_TICKS
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    common = ["--agents", agents, "--seed", 1, "--lod-near", near, "--lod-middle", middle, "--lod-far", far]
    minds = MINDS[:3]
    # On one thread the three only differ by their decisions, already timed on 6: the state machine is enough.
    points = [(impl, 6) for impl, _ in minds] + [(minds[0][0], 1)]
    masks = {t: (sysinfo.thread_mask(t) or ("", None))[1] for t in (1, 6)}
    path = raw / "ticks.csv"
    for r in range(runs):
        for impl, t in points:
            bench("--impl", impl, *common, "--threads", t, "--village-cost", "--ticks", ticks, "--label", r, "--summary-csv", path,
                  affinity=masks[t])
    bench("--impl", minds[0][0], *common, "--threads", 6, "--mind-bench", "--ticks", ticks, "--summary-csv", raw / "minds.csv", affinity=masks[6])
    ticked = list(csv.DictReader(path.open(newline="")))
    decided = list(csv.DictReader((raw / "minds.csv").open(newline="")))

    # Every run does the same work, tick by tick: the median of the runs sets aside one disturbed by another program.
    keys = ["tick_median_us", "tick_p99_us", "minds_median_us", "minds_p99_us"]
    rows = []
    for impl, t in points:
        for hour in dict.fromkeys(r["hour"] for r in ticked):
            mine = [r for r in ticked if (r["impl"], int(r["threads"]), r["hour"]) == (impl, t, hour)]
            rows.append({"impl": impl, "threads": t, "hour": hour, "runs": len(mine), "decisions_per_tick": mine[0]["decisions_per_tick"],
                         **{k: round(median_of([float(r[k]) for r in mine]), 1) for k in keys}})
    write_csv(out_dir / "ticks.csv", rows)
    write_csv(out_dir / "minds.csv", decided)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    names = dict(MINDS)
    whole = [r for r in rows if r["hour"] == "day"]
    states = {impl: {r["final_state"] for r in ticked if r["impl"] == impl and r["hour"] == "day"} for impl, _ in minds}
    checks = [("same final state in every run of an architecture, on 1 and 6 threads", all(len(v) == 1 for v in states.values()), "")]
    table = ["| Whole day | Threads | Tick, median | Tick, p99 | Decisions, median | Decisions, p99 | Worst hour, p99 of the tick |",
             "|---|---:|---:|---:|---:|---:|---:|"]
    for r in whole:
        hours = [h for h in rows if (h["impl"], h["threads"]) == (r["impl"], r["threads"]) and h["hour"] != "day"]
        worst = max(hours, key=lambda h: h["tick_p99_us"])
        table.append(f"| {names[r['impl']]} | {r['threads']} | {r['tick_median_us'] / 1000:.2f} ms | {r['tick_p99_us'] / 1000:.2f} ms | "
                     f"{r['minds_median_us'] / 1000:.3f} ms | {r['minds_p99_us'] / 1000:.3f} ms | "
                     f"{worst['tick_p99_us'] / 1000:.2f} ms, from {worst['hour']}:00 |")
        if r["threads"] == 6:
            checks.append((f"{names[r['impl']]}: tick p99 of at most {BUDGET_US / 1000:.0f} ms on 6 threads",
                           r["tick_p99_us"] <= BUDGET_US, f"{r['tick_p99_us'] / 1000:.2f} ms"))
            checks.append((f"{names[r['impl']]}: decisions p99 of at most {MIND_BUDGET_US / 1000:.1f} ms on 6 threads",
                           r["minds_p99_us"] <= MIND_BUDGET_US, f"{r['minds_p99_us'] / 1000:.3f} ms"))
    hours = list(dict.fromkeys(r["hour"] for r in decided))
    each = ["| ns per decision, on the same situations | median of the hours | " + " | ".join(f"{h}:00" for h in hours) + " |",
            "|---|" + "---:|" * (len(hours) + 1)]
    for what, name in [(i, n) for i, n in MINDS] + [("candidates", "Finding the candidates")]:
        ns = [float(next(r for r in decided if (r["what"], r["hour"]) == (what, h))["ns_median"]) for h in hours]
        each.append(f"| {name} | {median_of(ns):.1f} | " + " | ".join(f"{v:.1f}" for v in ns) + " |")
    lines = ["# Track B1e: what the day of 10,000 people costs", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before "
              f"measuring {info['cpu_load_before_percent']} %. {agents:,} people, seed 1, levels of detail of step 7 (every 4 ticks "
              f"beyond {near} m, without looking at the others beyond {far} m), {ticks:,} ticks from 6:00, median of {plural(runs, 'run')}.", "",
              *table, "", "Decisions: needs, search for a place, choice and reservations of a tick, about a thirtieth of the people.", "",
              *each, "", f"The same {agents:,} situations, met by the state machine at {len(hours)} hours, on one thread, already in the "
              "cache. The search for candidates is the same for all.", "",
              "| Criterion, fixed before the runs | Result | Detail |", "|---|---|---|",
              *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    # On a busy machine only the states can be judged.
    return all(ok for _, ok, _ in (checks if valid and not quick else checks[:1]))


TALK_PICKERS = [("scan", "Try every rule"), ("sorted", "Sorted lists"), ("bits", "Bits, AVX2")]
TALK_LINES_PER_TICK = 31  # 7,500 people seated in the evening, two by two, a line every 120 ticks
TALK_BUDGET_NS = 1000.0  # to find a line among 10,000 rules


def step_b3a(info: dict, quick: bool, valid: bool) -> bool:
    """What it costs to find the line to say, by size of the rule book. The books are made up: only the costs mean something."""
    raw, out_dir = fresh_dirs("b3a")
    runs = 1 if quick else 3
    path = raw / "talk.csv"
    mask = (sysinfo.thread_mask(1) or ("", None))[1]
    for r in range(runs):
        # Every run has other rules. It fails if a picker disagrees with the reference.
        bench("--talk-bench", "--seed", r + 1, "--label", r, "--summary-csv", path, affinity=mask)
    raw_rows = list(csv.DictReader(path.open(newline="")))
    rows = []
    for size, kind, picker in dict.fromkeys((r["rules"], r["contexts"], r["picker"]) for r in raw_rows):
        mine = [r for r in raw_rows if (r["rules"], r["contexts"], r["picker"]) == (size, kind, picker)]
        rows.append({"rules": int(size), "contexts": kind, "picker": picker, "runs": len(mine),
                     **{k: round(median_of([float(r[k]) for r in mine]), 1) for k in ("ns_median", "ns_cold_median")},
                     "criteria_mean": round(median_of([float(r["criteria_mean"]) for r in mine]), 2),
                     "bytes": int(median_of([float(r["bytes"]) for r in mine]))})
    write_csv(out_dir / "talk.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    def worst(size: int, picker: str, key: str) -> float:
        return max(r[key] for r in rows if (r["rules"], r["picker"]) == (size, picker))

    sizes = list(dict.fromkeys(r["rules"] for r in rows))
    table = ["| Rules | " + " | ".join(f"{name}: warm / cold" for _, name in TALK_PICKERS) + " | Memory of the bits |",
             "|---:|" + "---:|" * (len(TALK_PICKERS) + 1)]
    ticks = ["| Rules | " + " | ".join(name for _, name in TALK_PICKERS) + " |", "|---:|" + "---:|" * len(TALK_PICKERS)]
    for size in sizes:
        cells = [f"{worst(size, p, 'ns_median'):,.0f} / {worst(size, p, 'ns_cold_median'):,.0f} ns" for p, _ in TALK_PICKERS]
        table.append(f"| {size:,} | " + " | ".join(cells) + f" | {worst(size, 'bits', 'bytes') / 1000:,.0f} KB |")
        ticks.append(f"| {size:,} | " + " | ".join(f"{worst(size, p, 'ns_cold_median') * TALK_LINES_PER_TICK / 1e6:.3f} ms" for p, _ in TALK_PICKERS) + " |")
    best = min(max(worst(sizes[-1], p, "ns_median"), worst(sizes[-1], p, "ns_cold_median")) for p, _ in TALK_PICKERS)
    ok = best <= TALK_BUDGET_NS
    lines = ["# Track B3a: finding the line to say", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before "
              f"measuring {info['cpu_load_before_percent']} %. One thread, median of {plural(runs, 'run')}, each with other made-up rules of 1 to 8 "
              "criteria on 31 facts.", "",
              "Time to find one line, the slower of two kinds of contexts: at random, or made to fit a rule. Cold: 32 lines in a row after "
              "the caches were emptied, as in a tick that did everything else before.", "",
              *table, "",
              f"What it would take per tick for {TALK_LINES_PER_TICK} lines, the evening of 10,000 people, computed from the cold times, on "
              "one thread:", "", *ticks, "",
              "| Criterion, fixed before the runs | Result | Detail |", "|---|---|---|",
              "| the three ways give the same rule on every context | PASS | the program stops otherwise |",
              f"| at most 1 µs per line among 10,000 rules, warm and cold, best way | {'PASS' if ok else 'FAIL'} | {best:,.0f} ns |", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return ok


def step_b3c(info: dict, quick: bool, valid: bool) -> bool:
    """A day of 10,000 people who talk, every line checked: does the speaker know it, was it heard already? Counts only: a busy machine
    gives the same ones. Replaces the step b3b, which had provisional lines: results/b3b names the commit that gives them back."""
    raw, out_dir = resumable_dirs("b3c", info)
    agents, impl = 10_000, "village-utility"
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    # Seed, threads, picker, control. After the seeds: the same day with other threads and pickers, then what the checker must catch.
    again = [(1, 2, "sorted", ""), (1, 6, "bits", "")]
    controls = [(1, 4, "scan", "omniscient"), (1, 4, "scan", "plant")]
    jobs = [(seed, 4, "scan", "") for seed in seeds] + again + controls
    (raw / "transcripts").mkdir(exist_ok=True)

    def go(job: tuple[int, int, str, str]) -> dict:
        seed, threads, picker, control = job
        path = raw / f"{seed}_{threads}_{picker}_{control or 'normal'}.csv"
        if not path.exists():
            more = ["--talk-control", control] if control else ["--transcript", raw / "transcripts" / f"{path.stem}.txt"]
            bench("--impl", impl, "--talk-report", "--agents", agents, "--seed", seed, "--threads", threads, "--talk-picker", picker, "--lod-near", near,
                  "--lod-middle", middle, "--lod-far", far, *more, "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(go, jobs))
    write_csv(out_dir / "summary.csv", rows)
    shutil.copyfile(raw / "transcripts" / "1_4_scan_normal.txt", out_dir / "conversations_seed1.txt")
    days, others, (knowing, planted) = rows[: len(seeds)], rows[len(seeds) : len(seeds) + len(again)], rows[-len(controls) :]
    silent = {r["seed"]: r["final_state"] for r in csv.DictReader((RESULTS / "b1g" / "summary.csv").open(newline="")) if r["impl"] == impl}
    kinds = [("unknown", "about an event the speaker could not know"), ("false_source", "that name a wrong source"),
             ("false_knew", 'that say "I knew" wrongly'), ("misplaced", "between people who are not together")]

    def faults(row: dict) -> int:
        return sum(int(row[k]) for k, _ in kinds)

    total = sum(int(r["lines"]) for r in days)
    about = sum(int(r["about_events"]) for r in days)
    span = lambda key: f"{min(float(r[key]) for r in days):.1%} to {max(float(r[key]) for r in days):.1%}"
    checks = [
        ("no line about something the speaker could not have learned, nor with a wrong source", sum(map(faults, days)) == 0,
         f"{sum(map(faults, days))} of {about:,} lines about an event, {total:,} lines in all"),
        ("the checker catches people who know everything", int(knowing["unknown"]) > 0, f"{int(knowing['unknown']):,} false lines found"),
        ("the checker catches one false memory, and blames nobody else", int(planted["planted_faults"]) > 0 and int(planted["planted_faults"]) == faults(planted),
         f"{plural(int(planted['planted_faults']), 'false line')} of that person, {faults(planted) - int(planted['planted_faults'])} of others"),
        ("at every tick, a conversation is between two people using the same object, and nobody is in two", all(int(r["bad_conversations"]) == 0 for r in rows),
         f"{sum(int(r['bad_conversations']) for r in rows)} faults"),
        ("same day with the three ways to find a line, on 2, 4 and 6 threads (seed 1)", all(r["talk_state"] == days[0]["talk_state"] for r in others), ""),
        ("at least 90 % of the people have a conversation in the day", all(float(r["talked_share"]) >= 0.90 for r in days), span("talked_share")),
        ("at least 30 % of the lines are about a precise fact", all(float(r["about_event_share"]) >= 0.30 for r in days), span("about_event_share")),
        ("at most 10 % of the lines have a text that the listener heard in the hour before", all(float(r["repeated"]) <= 0.10 for r in days), span("repeated")),
        ("the eight criteria of B1 still hold: everyone ends the day in the same state as in results/b1g", all(r["village_state"] == silent[r["seed"]] for r in days), ""),
        ("there is always a line to say", all(int(r["no_rule"]) == 0 for r in rows), ""),
    ]
    table = ["| Per day | " + " | ".join(f"seed {r['seed']}" for r in days) + " |", "|---|" + "---:|" * len(days)]
    for key, name, text in [("events", "events", "{:.0f}"), ("witnesses_p50", "witnesses of an event, median", "{:.0f}"),
                            ("may_know_p50", "share of the village that may know an event at the end, median", "{:.1%}"),
                            ("may_know_max", "the same, for the best known event", "{:.1%}"), ("conversations", "conversations", "{:,.0f}"),
                            ("lines_per_person", "lines said per person", "{:.1f}"), ("talked_share", "people who had a conversation", "{:.1%}"),
                            ("about_event_share", "lines about an event", "{:.1%}"), ("answers", '"who told you?" answered', "{:,.0f}"),
                            ("repeated", "lines already heard in the hour", "{:.1%}"),
                            ("repeated_or_said", "the same, or said by the listener", "{:.1%}"), ("repeated_pattern", "the same, whatever the names", "{:.1%}"),
                            ("vague", "lines from a rule that fits everything", "{:.1%}"), ("most_said", "part of the lines that are the text most said", "{:.1%}"), ("texts_unused", "texts never said", "{:.0f}"),
                            ("most_lines_per_tick", "most lines in a tick", "{:.0f}"), ("memories_mean", "memories per person at the end", "{:.1f}"),
                            ("forgotten", "memories lost to make room", "{:,.0f}"), ("forgotten_untold", "part of them never told", "{:,.0f}"),
                            ("acquaintances", "acquaintances per person at the end", "{:.1f}"), ("friends", "part of them friends", "{:.1f}"),
                            ("enemies", "part of them who avoid each other", "{:.2f}")]:
        table.append(f"| {name} | " + " | ".join(text.format(float(r[key])) for r in days) + " |")
    lines = ["# Track B3c: relations, and lines written by hand", "",
             f"{agents:,} people, utility AI, levels of detail of results/b1g, {plural(len(seeds), 'seed')}, from 4:00 to 6:00 of the next day, one event a day for 20 people, {int(days[0]['texts'])} texts. "
             f"Counts, not times: valid on a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
             "The checker never reads the memories: it works out who may know what from the positions, the events and who said what to whom.", "",
             "| Check | Result | Detail |", "|---|---|---|",
             *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
             "The last one was added with the code. The others were fixed before it, but not the number of events: 20 a day at first, it was raised to 500 "
             "after results/b3b, where 2 to 5 % of the lines were about a fact.", "", *table, "",
             "Thirty conversations of seed 1, drawn at random: conversations_seed1.txt.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


TALK_SHARE_BUDGET_US = 400.0  # a tenth of the budget, for the conversations


def step_b3d(info: dict, quick: bool, valid: bool) -> bool:
    """What it costs that 10,000 people talk: the day of b1e for the utility AI, with the conversations in the tick."""
    raw, out_dir = fresh_dirs("b3d")
    agents, runs, impl = 10_000, 1 if quick else 3, "village-utility"
    ticks = 7200 if quick else VILLAGE_COST_TICKS
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    points = [("scan", 6), ("bits", 6), ("scan", 1)]
    path = raw / "ticks.csv"
    for r in range(runs):
        for picker, t in points:
            bench("--impl", impl, "--agents", agents, "--seed", 1, "--lod-near", near, "--lod-middle", middle, "--lod-far", far, "--threads", t,
                  "--village-cost", "--talk", "--talk-picker", picker, "--ticks", ticks, "--label", f"{picker}-{r}", "--summary-csv", path,
                  affinity=(sysinfo.thread_mask(t) or ("", None))[1])
    ticked = list(csv.DictReader(path.open(newline="")))
    keys = ["tick_median_us", "tick_p99_us", "talk_median_us", "talk_p99_us", "talk_max_us"]
    rows = []
    for picker, t in points:
        for hour in dict.fromkeys(r["hour"] for r in ticked):
            mine = [r for r in ticked if (r["label"].split("-")[0], int(r["threads"]), r["hour"]) == (picker, t, hour)]
            rows.append({"impl": impl, "picker": picker, "threads": t, "hour": hour, "runs": len(mine), "lines_per_tick": mine[0]["lines_per_tick"],
                         **{k: round(median_of([float(r[k]) for r in mine]), 1) for k in keys}})
    write_csv(out_dir / "ticks.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    names = dict((k, n) for k, n in TALK_PICKERS)
    whole = [r for r in ticked if r["hour"] == "day"]
    checks = [("same final state in every run, on 1 and 6 threads, with both ways to find a line",
               len({(r["final_state"], r["talk_state"]) for r in whole}) == 1, "")]
    table = ["| Whole day | Threads | Tick, median | Tick, p99 | Talk, median | Talk, p99 | Talk, longest tick | Worst hour, p99 of the talk |",
             "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for picker, t in points:
        hours = [r for r in rows if (r["picker"], r["threads"]) == (picker, t)]
        day = next(r for r in hours if r["hour"] == "day")
        worst = max((h for h in hours if h["hour"] != "day"), key=lambda h: h["talk_p99_us"])
        table.append(f"| {names[picker]} | {t} | {day['tick_median_us'] / 1000:.2f} ms | {day['tick_p99_us'] / 1000:.2f} ms | {day['talk_median_us'] / 1000:.3f} ms | "
                     f"{day['talk_p99_us'] / 1000:.3f} ms | {day['talk_max_us'] / 1000:.2f} ms | {worst['talk_p99_us'] / 1000:.3f} ms, from {worst['hour']}:00 |")
        if t == 6:
            checks.append((f"{names[picker]}: talk p99 of at most {TALK_SHARE_BUDGET_US / 1000:.1f} ms on 6 threads, over the day and in the worst hour",
                           worst["talk_p99_us"] <= TALK_SHARE_BUDGET_US and day["talk_p99_us"] <= TALK_SHARE_BUDGET_US, f"{worst['talk_p99_us'] / 1000:.3f} ms"))
            checks.append((f"{names[picker]}: tick p99 of at most {BUDGET_US / 1000:.0f} ms on 6 threads, talk included", day["tick_p99_us"] <= BUDGET_US,
                           f"{day['tick_p99_us'] / 1000:.2f} ms"))
    lines = ["# Track B3d: what it costs that 10,000 people talk", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before "
              f"measuring {info['cpu_load_before_percent']} %. {agents:,} people, seed 1, utility AI, levels of detail of results/b1e, {ticks:,} ticks from "
              f"6:00, median of {plural(runs, 'run')}. Talk: conversations, events, witnesses, memories and relations, with the {parse_rule_count()} rules of "
              "data/talk_rules.txt.", "", *table, "",
              "The tick holds the talk. The worst hour was not in the criterion, which only says \"p99\": it is asked here too.", "",
              "| Criterion, fixed before the runs | Result | Detail |", "|---|---|---|",
              *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in (checks if valid and not quick else checks[:1]))


def parse_rule_count() -> int:
    return sum(1 for line in (ROOT / "data" / "talk_rules.txt").read_text(encoding="utf-8").splitlines()
               if line.strip() and not line.lstrip().startswith(("#", ":")))


NEWS_VIDEO_SECONDS = 24


def step_b3v(info: dict, quick: bool, valid: bool) -> bool:
    """The video of the piece of news that most people heard on the day of seed 1. Nothing is timed: a busy machine draws the same one."""
    raw = RAW / "b3v"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    every = news_video.TICKS_PER_MINUTE  # a frame per minute of the village
    bench("--impl", "village-utility", "--talk-report", "--agents", 10_000, "--seed", 1, "--threads", 6, "--talk-picker", "bits", "--lod-near", near,
          "--lod-middle", middle, "--lod-far", far, "--frames-bin", raw / "day.bin", "--positions-every", every, "--talk-log", raw / "log.csv")
    day = village_video.read_day(raw / "day.bin")
    news = max(news_video.read_log(raw / "log.csv"), key=lambda n: (len(n.knows), -n.event))
    images = NEWS_VIDEO_SECONDS * door_video.FPS
    # From half an hour before it happens to 2:00, when nearly everyone sleeps; a whole number of images for each recorded frame.
    first = max(0, (news.tick - news_video.FIRST_TICK) // every - 30)
    last = min(len(day.frames), 20 * 60)
    step = max(1, (last - first) // images)
    count = (last - first) // step
    figures = raw if quick else FIGURES

    def drawn():
        for i, img in enumerate(news_video.news_frames(day, news, every, first, count, step)):
            if i == round(0.8 * count):
                img.save(figures / "news.png", optimize=True)
            yield img

    door_video.encode(drawn(), figures / "news.mp4", crf=30)
    print(f"event {news.event}, seen by {news.saw}, known by {len(news.knows)}, told {len(news.told)} times")
    del day
    (raw / "day.bin").unlink()
    return True


RUMOR_DAYS = 3
RUMOR_SLIPS = 50  # out of 1,000 tellings
RUMOR_SETTINGS = [("1,500 people", 1_500, 75), ("4,000 people", 4_000, 200), ("10,000 people", 10_000, 500),
                  ("10,000 people, 100 events a day", 10_000, 100), ("10,000 people, 20 events a day", 10_000, 20)]
RUMOR_BASE = "10,000 people"
MODEL_ERROR = 0.20  # fixed before the runs: the model is enough if the reach it predicts is this close, for every kind


def step_b4(info: dict, quick: bool, valid: bool) -> bool:
    """How far news goes in three days: by size of the village, by number of events, by kind; and whether an epidemic model predicts it.
    Counts only: a busy machine gives the same ones."""
    raw, out_dir = resumable_dirs("b4", info)
    impl, tuning, seeds = "village-utility", [101, 102], [1] if quick else [1, 2, 3, 4, 5]
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    settings = RUMOR_SETTINGS[:1] if quick else RUMOR_SETTINGS
    base = settings[0][0] if quick else RUMOR_BASE

    # Setting, seed, slips, threads, control, days.
    jobs = [(name, seed, 0, 4, "", RUMOR_DAYS) for name, _, _ in settings for seed in ([*tuning, *seeds] if name == base else seeds)]
    slipping = [(base, seed, RUMOR_SLIPS, 4, "", RUMOR_DAYS) for seed in seeds]
    again = [(base, 1, RUMOR_SLIPS, t, "", 1) for t in (2, 4, 6)]
    controls = [(base, 1, RUMOR_SLIPS, 4, "twist", 1)]
    plain = [(base, 1, 0, 4, "", 1)]
    size = {name: (people, events) for name, people, events in settings}

    def stem(job: tuple) -> str:
        name, seed, slips, threads, control, days = job
        return f"{size[name][0]}_{size[name][1]}_{seed}_{slips}_{threads}_{control or 'normal'}_{days}"

    def go(job: tuple) -> dict:
        name, seed, slips, threads, control, days = job
        people, events = size[name]
        path = raw / f"{stem(job)}.csv"
        if not path.exists():
            bench("--impl", impl, "--talk-report", "--agents", people, "--seed", seed, "--threads", threads, "--talk-picker", "bits", "--talk-events", events,
                  "--talk-days", days, "--talk-slips", slips, "--lod-near", near, "--lod-middle", middle, "--lod-far", far,
                  *(["--talk-control", control] if control else []), "--talk-log", raw / f"{stem(job)}.log.csv", "--summary-csv", path)
        return {"setting": name, **next(csv.DictReader(path.open(newline="")))}

    everything = jobs + slipping + again + controls + plain
    with ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(go, sorted(everything, key=lambda j: -size[j[0]][0] * j[5])))  # the longest first
    done = {job: go(job) for job in everything}  # in this order, from the files
    write_csv(out_dir / "summary.csv", list(done.values()))

    def village(job: tuple) -> rumor.Village:
        return rumor.read(raw / f"{stem(job)}.log.csv", size[job[0]][0])

    # 1. How far it goes, by setting and by kind.
    reach_rows, curves, villages = [], {}, {}
    minutes = np.arange(0, rumor.HORIZONS[-1] * 60 + 1, 10)
    for name, people, events in settings:
        mine = [village((name, seed, 0, 4, "", RUMOR_DAYS)) for seed in seeds]
        villages[name] = mine
        followed = [r for v in mine for r in rumor.first_day(v)]
        known = np.array([[r.known_after(m) for m in minutes] for r in followed], float)
        curves[name] = known
        for kind, label in [(0, "all"), *rumor.KINDS.items()]:
            chosen = [r for r in followed if kind in (0, r.kind)]
            if not chosen:
                continue
            reach = rumor.measured(chosen)
            halves = [h for h in map(rumor.half_time, chosen) if h is not None]
            told = sum(r.told for r in chosen)
            reach_rows.append({"setting": name, "people": people, "events_per_day": events, "kind": label, "events": len(chosen),
                               "saw_p50": float(np.median([r.saw for r in chosen])),
                               **{f"known_{h}h_p50": float(np.median(reach[:, k])) for k, h in enumerate(rumor.HORIZONS)},
                               "known_48h_p90": float(np.quantile(reach[:, -1], 0.9)), "known_48h_max": float(reach[:, -1].max()),
                               "share_48h_p50": round(float(np.median(reach[:, -1])) / people, 5),
                               "half_time_minutes_p50": float(np.median(halves)) if halves else "",
                               "wasted_share": round(sum(r.wasted for r in chosen) / max(1, told), 4),
                               "mouths_max": max((m for r in chosen for m, _ in r.versions), default=0)})
    write_csv(out_dir / "reach.csv", reach_rows)

    # 2. The model: two numbers per kind from the tuning seeds, then a prediction for the others.
    learned = [village((base, seed, 0, 4, "", RUMOR_DAYS)) for seed in tuning]
    people = size[base][0]
    pace = rumor.rhythm(learned)
    model_rows = []
    for kind, label in rumor.KINDS.items():
        practice = [r for v in learned for r in rumor.first_day(v) if r.kind == kind]
        report = [r for v in villages[base] for r in rumor.first_day(v) if r.kind == kind]
        if not practice or not report:
            continue
        tell, tire = rumor.fit(practice, people, pace)
        guess = np.median(rumor.predict(report, people, pace, np.array([tell]), np.array([tire]))[0], axis=0)
        real = np.median(rumor.measured(report), axis=0)
        model_rows.append({"kind": label, "events": len(report), "tell_per_hour": round(tell, 3), "tire_per_hour": round(tire, 3),
                           **{f"measured_{h}h": round(float(real[k]), 1) for k, h in enumerate(rumor.HORIZONS)},
                           **{f"model_{h}h": round(float(guess[k]), 1) for k, h in enumerate(rumor.HORIZONS)},
                           "error_48h": round(float(guess[-1] / real[-1] - 1), 4)})
    write_csv(out_dir / "model.csv", model_rows)
    enough = all(abs(r["error_48h"]) <= MODEL_ERROR for r in model_rows)

    # 3. What is left of the story after some mouths, when one telling in twenty gets it wrong.
    right: dict[int, list[bool]] = {}
    for seed in seeds:
        for r in rumor.first_day(village((base, seed, RUMOR_SLIPS, 4, "", RUMOR_DAYS))):
            for mouths, good in r.versions:
                right.setdefault(mouths, []).append(good)
    slip = RUMOR_SLIPS / 1000
    version_rows = [{"mouths": m, "people": len(v), "right_share": round(sum(v) / len(v), 4), "if_no_luck": round((1 - slip) ** m, 4)}
                    for m, v in sorted(right.items())]
    write_csv(out_dir / "versions.csv", version_rows)

    hours = minutes / 60
    plot.rumor_curves({name: (hours, np.median(k, axis=0)) for name, k in curves.items()}, "How far news goes",
                      f"People who know an event, median of the events of the first day, {plural(len(seeds), 'seed')}", FIGURES / "b4_reach.png" if not quick else raw / "reach.png")

    honest = [done[j] for j in jobs + slipping + again + plain]
    twisted = done[controls[0]]
    kinds = ("unknown", "false_source", "false_knew", "false_detail", "misplaced", "bad_conversations")
    faults = sum(int(r[k]) for r in honest for k in kinds)
    news = sum(int(r["news"]) for r in honest)
    b3c = RESULTS / "b3c" / "summary.csv"
    talked = next((r["talk_state"] for r in csv.DictReader(b3c.open(newline="")) if r["seed"] == "1" and not r["control"]), "") if b3c.exists() else ""
    slipped = [done[j] for j in slipping]
    share = sum(int(r["slips"]) for r in slipped) / max(1, sum(int(r["news"]) for r in slipped))
    checks = [
        ("no line about something the speaker could not have learned, detail included", faults == 0, f"{faults} of {news:,} tellings"),
        ("the checker catches a detail that nobody told", int(twisted["false_detail"]) > 0, f"{plural(int(twisted['false_detail']), 'false line')}"),
        ("without slips, the day of seed 1 is the one of results/b3c, bit for bit", quick or done[plain[0]]["talk_state"] == talked, ""),
        ("with slips, same day on 2, 4 and 6 threads", len({done[j]["talk_state"] for j in again}) == 1, ""),
        (f"one telling in {round(1 / slip)} gets the detail wrong", abs(share - slip) < 0.2 * slip, f"{share:.2%}"),
    ]
    table = ["| Setting | Events followed | Saw it | Know after 1 h | 6 h | 24 h | 48 h | Share of the village | 1 event in 10 reaches | Best known | Half of them after | Told to someone who knew |",
             "|---|" + "---:|" * 11]
    by_kind = ["| Kind, " + base + " | " + table[0].split(" | ", 1)[1], table[1]]
    for r in reach_rows:
        half = f"{float(r['half_time_minutes_p50']) / 60:.1f} h" if r["half_time_minutes_p50"] != "" else ""
        cells = (f"{r['events']:,} | {r['saw_p50']:.0f} | {r['known_1h_p50']:.0f} | {r['known_6h_p50']:.0f} | {r['known_24h_p50']:.0f} | {r['known_48h_p50']:.0f} | "
                 f"{r['share_48h_p50']:.2%} | {r['known_48h_p90']:.0f} | {r['known_48h_max']:.0f} | {half} | {r['wasted_share']:.0%} |")
        if r["kind"] == "all":
            table.append(f"| {r['setting']} | {cells}")
        elif r["setting"] == base:
            by_kind.append(f"| {r['kind']} | {cells}")
    model = ["| Kind | Tells, per hour | Tires, per hour | Measured after 1, 6, 24, 48 h | Model | Error after 48 h |", "|---|---:|---:|---|---|---:|"]
    for r in model_rows:
        model.append(f"| {r['kind']} | {r['tell_per_hour']} | {r['tire_per_hour']} | " + ", ".join(f"{r[f'measured_{h}h']:.0f}" for h in rumor.HORIZONS) + " | "
                     + ", ".join(f"{r[f'model_{h}h']:.0f}" for h in rumor.HORIZONS) + f" | {r['error_48h']:+.0%} |")
    versions = ["| Mouths before them | People who heard | Right version | If every slip stayed wrong |", "|---:|---:|---:|---:|",
                *[f"| {r['mouths']} | {r['people']:,} | {r['right_share']:.1%} | {r['if_no_luck']:.1%} |" for r in version_rows]]
    worst = max(model_rows, key=lambda r: abs(r["error_48h"]), default=None)
    lines = ["# Track B4: how far news goes", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"The conversations of results/b3c for {RUMOR_DAYS} days, from 4:00 to 6:00 after the last one, utility AI, levels of detail of results/b1g, "
              f"{plural(len(seeds), 'seed')}. Counts, not times: valid on a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "Know: saw it or heard of it once, even if forgotten since. Medians over the events of the first day, each followed for 48 hours.", "",
              "| Check | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
              "## By size of the village and by number of events", "", *table, "", "![Reach](../figures/b4_reach.png)", "",
              "## By kind of event", "", *by_kind, "",
              "## Does an epidemic model predict it?", "",
              f"Everyone meets everyone; two numbers per kind, tuned on the seeds {tuning[0]} and {tuning[1]}, and the pace of the tellings hour by hour. It is enough if the median "
              f"reach after 48 hours is within {MODEL_ERROR:.0%} for every kind, fixed before the runs. **" +
              ("It is enough" if enough else "It is not enough") + (f"**: at worst {worst['error_48h']:+.0%} ({worst['kind']})." if worst else "**"), "", *model, "",
              "## When people get it wrong", "", f"One telling in {round(1 / slip)} changes the detail, and the listener believes it.", "", *versions, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


AWAY_TICKS = 120  # between two decisions of someone nobody watches; tuned with kAwaySpeed on the seeds 101 and 102
WORLD_PATH_BUDGET = 3000  # all the paths asked for when a village gets its bodies back must not fall in one tick
AWAY_TOLERANCE = 0.10  # fixed before the code: median hours of each activity, against the full village
ACTIVITIES = [("sleep", "asleep"), ("work", "at work"), ("eat", "eating"), ("meet", "with others"), ("wash", "washing"), ("walk", "walking")]


def step_c1(info: dict, quick: bool, valid: bool) -> bool:
    """Is a day the same when nobody watches the village, or when somebody comes and goes? Same seeds and criteria as step b1d. Counts only."""
    raw, out_dir = resumable_dirs("c1", info)
    seeds = [1] if quick else [1, 2, 3, 4, 5]
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    levels = ["--lod-near", near, "--lod-middle", middle, "--lod-far", far, "--path-budget", WORLD_PATH_BUDGET]
    modes = {"full": ("full", 4, []), "away": ("never watched", 1, ["--away", "--away-decisions", AWAY_TICKS]),
             "turns": ("watched every other 2 hours", 2, ["--away-every", 120, "--away-decisions", AWAY_TICKS, *levels])}
    jobs = [(mode, seed) for mode in modes for seed in seeds]

    def go(job: tuple[str, int]) -> dict:
        mode, seed = job
        path = raw / f"{mode}_{seed}.csv"
        if not path.exists():
            bench("--impl", "village-utility", "--village-report", "--agents", 10_000, "--seed", seed, "--threads", modes[mode][1], *modes[mode][2],
                  "--summary-csv", path)
        return {"mode": mode, **next(csv.DictReader(path.open(newline="")))}

    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(go, jobs))
    write_csv(out_dir / "summary.csv", rows)
    mine = {mode: [r for r in rows if r["mode"] == mode] for mode in modes}

    # The world: same bits for any number of threads.
    world = ["--impl", "village-utility", "--world", 3 if quick else 10, "--agents", 10_000, "--seed", 1, *levels, "--away-decisions", AWAY_TICKS, "--ticks",
             7200 if quick else 21000]
    states = {}
    for threads in (1, 2, 4, 6):
        path = raw / f"world_{threads}.csv"
        if not path.exists():
            bench(*world, "--threads", threads, "--summary-csv", path)
        states[threads] = next(csv.DictReader(path.open(newline="")))
    checks = [("same final state of the ten villages on 1, 2, 4 and 6 threads", len({r["final_state"] for r in states.values()}) == 1,
               f"{states[1]['switches']} changes of village in {int(states[1]['ticks']):,} ticks")]

    names = [name for name, _, _ in modes.values()]
    table = ["| Criterion of results/b1d, on the worst seed | " + " | ".join(names) + " |", "|---|" + "---:|" * len(modes)]
    fine = {mode: True for mode in modes}
    for what, key, worst, ok, text in DAY_CRITERIA:
        cells = []
        for mode in modes:
            v = worst(float(r[key]) for r in mine[mode])
            fine[mode] = fine[mode] and ok(v)
            cells.append(f"{'PASS' if ok(v) else 'FAIL'}, {text.format(v)}")
        table.append(f"| {what} | " + " | ".join(cells) + " |")
    hours = ["| Hours of the median person, median seed | " + " | ".join(names) + " |", "|---|" + "---:|" * len(modes)]
    gaps = {mode: 0.0 for mode in modes}
    for key, name in ACTIVITIES:
        value = {mode: median_of([float(r[f"{key}_p50_h"]) for r in mine[mode]]) for mode in modes}
        cells = [f"{value['full']:.2f}"]
        for mode in list(modes)[1:]:
            gap = value[mode] / value["full"] - 1
            gaps[mode] = max(gaps[mode], gap, -gap)
            cells.append(f"{value[mode]:.2f} ({gap:+.1%})")
        hours.append(f"| {name} | " + " | ".join(cells) + " |")
    for mode in list(modes)[1:]:
        checks += [(f"{modes[mode][0]}: the eight criteria of B1", fine[mode], ""),
                   (f"{modes[mode][0]}: every activity within {AWAY_TOLERANCE:.0%} of the full village", gaps[mode] <= AWAY_TOLERANCE, f"at worst {gaps[mode]:.1%}")]
    lines = ["# Track C1: a village that nobody watches", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"10,000 people, utility AI, {plural(len(seeds), 'seed')}. Full: bodies everywhere, no levels of detail. Never watched: no bodies, a trip is an hour of arrival, "
              f"decisions every {AWAY_TICKS} ticks. Watched every other 2 hours: one, then the other, with levels of detail when watched. Counts, not times: valid on a "
              f"busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "| Check | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
              *table, "", *hours, "",
              "When a village changes, nobody is in a wall, nobody loses a place, and everyone is less than 5 m from where a constant speed would have put them: "
              "tests/test_village_day.cpp.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


def step_c1c(info: dict, quick: bool, valid: bool) -> bool:
    """What 100,000 people in ten villages cost, with a player who goes from one to the next for a day."""
    raw, out_dir = fresh_dirs("c1c")
    ticks, runs = 21000 if quick else VILLAGE_COST_TICKS, 1 if quick else 3
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    # Name, villages, threads, options.
    points = [("ten villages, one with bodies", 10, 6, []), ("ten villages, one with bodies", 10, 1, []), ("ten villages, all with bodies", 10, 6, ["--world-bodies"]),
              ("one village, with bodies", 1, 6, ["--world-bodies"])]
    if quick:
        points = points[:1]
    path, memory = raw / "ticks.csv", {}
    for r in range(runs):
        for k, (_, villages, threads, more) in enumerate(points):
            bench("--impl", "village-utility", "--world", villages, "--agents", 10_000, "--seed", 1, "--lod-near", near, "--lod-middle", middle, "--lod-far", far,
                  "--path-budget", WORLD_PATH_BUDGET, "--away-decisions", AWAY_TICKS, "--threads", threads, "--ticks", ticks, "--label", f"{k}-{r}", *more,
                  "--summary-csv", path, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
            memory[k] = max(memory.get(k, 0.0), headless.peak_mb or 0.0)
    ran = list(csv.DictReader(path.open(newline="")))
    keys = ["tick_median_us", "tick_p99_us", "tick_max_us", "all_away_median_us", "all_away_p99_us", "switch_median_us", "to_near_max_us", "to_far_max_us",
            "switch_tick_median_us", "switch_tick_max_us"]
    rows = []
    for k, (name, villages, threads, _) in enumerate(points):
        mine = [r for r in ran if r["label"].split("-")[0] == str(k)]
        rows.append({"what": name, "people": villages * 10_000, "threads": threads, "runs": len(mine), "ticks": ticks, "switches": mine[0]["switches"],
                     **{key: round(median_of([float(r[key]) for r in mine]), 1) for key in keys},
                     "switch_tick_worst_us": max(float(r["switch_tick_max_us"]) for r in mine), "memory_mb": round(memory[k])})
    write_csv(out_dir / "ticks.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    world_figure(rows, (raw if quick else FIGURES) / "c1_world.png")

    main_row = rows[0]
    same = len({r["final_state"] for r in ran if r["label"].split("-")[0] in ("0", "1")}) == 1
    checks = [("same final state in every run, on 1 and 6 threads", same, ""),
              (f"100,000 people: tick p99 of at most {BUDGET_US / 1000:.0f} ms on 6 threads", main_row["tick_p99_us"] <= BUDGET_US, f"{main_row['tick_p99_us'] / 1000:.2f} ms"),
              (f"no tick above {BUDGET_US / 1000:.0f} ms when a village changes, in any run", main_row["switch_tick_worst_us"] <= BUDGET_US,
               f"{main_row['switch_tick_worst_us'] / 1000:.2f} ms at worst, {main_row['switches']} changes per run")]
    table = ["| | People | Threads | Tick, median | Tick, p99 | Longest tick | Tick of a change, median | Longest | Memory |", "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in rows:
        change = [f"{r['switch_tick_median_us'] / 1000:.2f} ms", f"{r['switch_tick_worst_us'] / 1000:.2f} ms"] if int(r["switches"]) else ["", ""]
        table.append(f"| {r['what']} | {r['people']:,} | {r['threads']} | {r['tick_median_us'] / 1000:.2f} ms | {r['tick_p99_us'] / 1000:.2f} ms | "
                     f"{r['tick_max_us'] / 1000:.2f} ms | {change[0]} | {change[1]} | {r['memory_mb']:,} MB |")
    lines = ["# Track C1: 100,000 people, one village with bodies", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring "
              f"{info['cpu_load_before_percent']} %. Ten villages of 10,000 people on a loop, 500 m apart, utility AI, {ticks:,} ticks from 6:00. The player goes around at "
              f"20 m/s, over the middle of every village. A village gets bodies at 150 m, loses them at 250 m; levels of detail of results/b1e around the player. "
              f"Median of {plural(runs, 'run')}; longest: over all of them. Memory: the most held by the process.", "", "![Ticks](../figures/c1_world.png)", "", *table, "",
              f"Between two villages, when nobody has a body, a tick takes {main_row['all_away_median_us'] / 1000:.2f} ms (p99 {main_row['all_away_p99_us'] / 1000:.2f} ms).", "",
              "| Criterion, fixed before the code | Result | Detail |", "|---|---|---|",
              *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in (checks if valid and not quick else checks[:1]))


def step_c2(info: dict, quick: bool, valid: bool) -> bool:
    """A day of ten villages saved at six moments: does a new world go on with the same bits, how big is a save, how long does it take."""
    raw, out_dir = fresh_dirs("c2")
    villages, each = (3, 2000) if quick else (10, 10_000)
    near, middle, far = dict(LOD_SETTINGS)["1/4, abstract"]
    path, save = raw / "saves.csv", raw / "world.save"
    bench("--impl", "village-utility", "--world", villages, "--agents", each, "--seed", 1, "--lod-near", near, "--lod-middle", middle, "--lod-far", far,
          "--path-budget", WORLD_PATH_BUDGET, "--away-decisions", AWAY_TICKS, "--threads", 6, "--world-saves", save, "--summary-csv", path)
    save.unlink()
    rows = list(csv.DictReader(path.open(newline="")))
    write_csv(out_dir / "saves.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    person = [float(r["bytes_per_person"]) for r in rows]
    compared = [int(r["ticks_compared"]) for r in rows]
    checks = [("the six moments were saved, one just before and one just after a village changes", len(rows) == 6, ""),
              ("the worlds that were loaded go on with the same bits, to the end of the day",
               all(r["ticks_different"] == "0" for r in rows) and len({r["final_state"] for r in rows}) == 1, f"{min(compared):,} to {max(compared):,} ticks compared"),
              ("saving again right after loading gives the same bytes", all(r["same_bytes_again"] == "1" for r in rows), ""),
              ("saving does not change the world", all(r["unchanged_by_saving"] == "1" for r in rows), ""),
              ("at most 100 bytes per person, maps apart", max(person) <= 100, f"{min(person):.0f} to {max(person):.0f}")]
    table = ["| Saved | Threads before, after | Size | Maps | Per person, without the maps | Making the bytes | Writing the file | Reading it | Loading |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in rows:
        table.append(f"| {r['moment']} | {r['threads']}, {r['threads_after']} | {int(r['bytes']) / 1e6:.1f} MB | {int(r['map_bytes']) / 1e6:.1f} MB | {float(r['bytes_per_person']):.0f} bytes | "
                     f"{float(r['save_ms']):.1f} ms | {float(r['file_write_ms']):.1f} ms | {float(r['file_read_ms']):.1f} ms | {float(r['load_ms']):.1f} ms |")
    lines = [f"# Track C2: a day saved, {villages * each:,} people", ""]
    if not valid or quick:
        lines += ["**Quick run, battery or busy machine: the times are not results. The bits and the sizes are.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring "
              f"{info['cpu_load_before_percent']} %. {villages} villages of {each:,} people, seed 1, one day from 4:00. Each save goes through a file into a new world, on "
              "another number of threads for half of them, which then lives until the end of the day. States are compared at each of the next 1,000 ticks, then every 10 "
              "minutes of the village. Times: median of 5, one thread; the file goes to the cache of the system, not necessarily to the disk.", "", *table, "",
              "| Criterion, fixed before the code | Result | Detail |", "|---|---|---|",
              *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


TRADE_DAYS = 100
TRADE_COUNTED = 10  # first days left out
TRADE_SHOCK = 40    # the harvest of village 0 is halved for ten days after this day


def read_prices(path: Path) -> dict[str, np.ndarray]:
    """--ticks-csv of --trade-report: by good, [village, day]."""
    rows = list(csv.DictReader(path.open(newline="")))
    days, villages = max(int(r["day"]) for r in rows), max(int(r["village"]) for r in rows) + 1
    out: dict[str, np.ndarray] = {}
    for r in rows:
        out.setdefault(r["good"], np.zeros((villages, days)))[int(r["village"]), int(r["day"]) - 1] = float(r["price"])
    return out


def step_b5(info: dict, quick: bool, valid: bool) -> bool:
    """Ten villages that trade for 100 days: does anything come from nowhere, do prices stay bounded, do people eat, what are caravans for.
    Counts only: a busy machine gives the same ones."""
    raw, out_dir = fresh_dirs("b5")
    seeds, days, each, villages = [1] if quick else [1, 2, 3, 4, 5], 70 if quick else TRADE_DAYS, 1_000 if quick else 10_000, 10
    lived_days = 3 if quick else 30
    # Name: days, options.
    settings = {"caravans": (days, []), "no caravans": (days, ["--trade-caravans", 0]), "fixed prices": (days, ["--trade-fixed"]),
                "bad harvest": (days, ["--trade-shock", TRADE_SHOCK])}
    jobs = [(name, seed, 2) for name in settings for seed in seeds] + [("caravans", 1, 1), ("caravans", 1, 6)]

    def go(name: str, seed: int, threads: int, length: int, options: list) -> dict:
        path = raw / f"{name.replace(' ', '_')}_{seed}_{threads}.csv"
        expected = 1 if "--trade-forge" in options else 0
        code, out = headless("--trade-report", "--agents", each if "--trade-lived" not in options else 10_000, "--trade-villages", villages, "--seed", seed, "--threads", threads,
              "--trade-days", length, *options, "--label", name, "--ticks-csv", path.with_suffix(".prices.csv"), "--summary-csv", path)
        if code != expected:
            raise RuntimeError(f"{name}, seed {seed}: exit code {code}: {out}")
        return next(csv.DictReader(path.open(newline="")))

    with ThreadPoolExecutor(max_workers=3) as pool:
        done = dict(zip(jobs, pool.map(lambda j: go(*j, *settings[j[0]]), jobs)))
    forged = go("forged coin", 1, 2, 10, ["--trade-forge"])
    lived = go("real days", 1, 6, lived_days, ["--trade-lived", "--away-decisions", AWAY_TICKS])
    write_csv(out_dir / "summary.csv", [*done.values(), forged, lived])

    def prices(name: str, seed: int) -> dict[str, np.ndarray]:
        return read_prices(raw / f"{name.replace(' ', '_')}_{seed}_2.prices.csv")

    price_rows, gaps, shocks = [], [], []
    for seed in seeds:
        with_caravans, without = prices("caravans", seed), prices("no caravans", seed)
        for name, table in (("caravans", with_caravans), ("no caravans", without)):
            for good, p in table.items():
                counted = p[:, TRADE_COUNTED:]
                median = np.median(counted, axis=1)
                first, last = np.median(p[:, TRADE_COUNTED:TRADE_COUNTED + 20], axis=1), np.median(p[:, -20:], axis=1)
                means = counted.mean(axis=1)
                drift = np.abs(last / first - 1)
                price_rows.append({"setting": name, "seed": seed, "good": good, "median": round(float(np.median(median))), "lowest_share": round(float((counted.min(axis=1) / median).min()), 3),
                                   "highest_share": round(float((counted.max(axis=1) / median).max()), 3), "drift_median": round(float(np.median(drift)), 3),
                                   "drift_max": round(float(drift.max()), 3), "drift_above_25": int((drift > 0.25).sum()), "villages": villages,
                                   "gap": round(float((means.max() - means.min()) / means.mean()), 3),
                                   "gap_same_day": round(float(np.mean((counted.max(axis=0) - counted.min(axis=0)) / counted.mean(axis=0))), 3)})
        for key in ("gap", "gap_same_day"):
            gaps.append((key, seed, *(float(np.mean([r[key] for r in price_rows if r["seed"] == seed and r["setting"] == name])) for name in ("caravans", "no caravans"))))
        bread, same = prices("bad harvest", seed)["bread"][0], with_caravans["bread"][0]
        before, after = bread[TRADE_SHOCK - 10:TRADE_SHOCK].mean(), bread[TRADE_SHOCK + 20:TRADE_SHOCK + 30].mean()
        during = bread[TRADE_SHOCK:TRADE_SHOCK + 20] / same[TRADE_SHOCK:TRADE_SHOCK + 20]
        shocks.append({"seed": seed, "before": round(float(before)), "worst_against_no_shock": round(float(during.max()), 3), "after": round(float(after)), "change": round(float(after / before - 1), 3),
                       "after_against_no_shock": round(float(after / same[TRADE_SHOCK + 20:TRADE_SHOCK + 30].mean()), 3)})
    write_csv(out_dir / "prices.csv", price_rows)
    write_csv(out_dir / "bad_harvest.csv", shocks)
    plot.village_prices(prices("caravans", 1), "Nobody sets the prices",
                        f"Coins for a unit in ten villages (gray) and their mean (blue), {each:,} people each, seed 1", FIGURES / "b5_prices.png" if not quick else raw / "prices.png")

    def eaten(r: dict) -> float:
        return int(r["meals_taken"]) / max(1, int(r["meals_taken"]) + int(r["meals_missed"]))

    main_runs = [done[("caravans", seed, 2)] for seed in seeds]
    ours = [r for r in price_rows if r["setting"] == "caravans"]
    low, high = min(r["lowest_share"] for r in ours), max(r["highest_share"] for r in ours)
    moved, total = sum(r["drift_above_25"] for r in ours), villages * len(ours)
    fixed = [done[("fixed prices", seed, 2)] for seed in seeds]
    ratio = [a / b for key, _, a, b in gaps if key == "gap"]
    same_day = [a / b for key, _, a, b in gaps if key == "gap_same_day"]
    counts = [r for r in done.values()] + [lived]
    checks = [("1. coins and goods add up exactly, every hour of every run", all(r["wrong"] == "none" for r in counts), f"{sum(int(r['checks']) for r in counts):,} checks"),
              ("2a. every price between a quarter and four times its median", low >= 0.25 and high <= 4, f"{low:.2f} to {high:.2f} times"),
              ("2b. the median of the last 20 days within 25% of days 11 to 30, for every price", moved == 0, f"{moved} of {total} prices moved more"),
              ("3. at least 99% of the meals eaten, nobody more than 2 days without", all(eaten(r) >= 0.99 and int(r["longest_fast"]) <= 6 for r in main_runs),
               f"{min(map(eaten, main_runs)):.3%} at worst, at most {max(int(r['longest_fast']) for r in main_runs)} meals missed in a row"),
              ("4. with caravans, half the price gap between villages, or less", all(r <= 0.5 for r in ratio), f"{min(ratio):.2f} to {max(ratio):.2f} times the gap without"),
              ("5. after a bad harvest, bread within 25% of its price before, 20 days later", all(abs(s["change"]) <= 0.25 for s in shocks), ", ".join(f"{s['change']:+.0%}" for s in shocks)),
              ("6. same bits on 1, 2 and 6 threads", len({done[("caravans", 1, t)]["final_state"] for t in (1, 2, 6)}) == 1, ""),
              ("control: with fixed prices, criterion 3 fails", all(eaten(r) < 0.99 or int(r["longest_fast"]) > 6 for r in fixed),
               ", ".join(f"{eaten(r):.1%} eaten, {r['longest_fast']} missed in a row" for r in fixed)),
              ("control: a coin from nowhere is found", forged["wrong"] == "1 coins from nowhere", forged["wrong"]),
              ("with the hours of simulated villages: 99% of the meals eaten", eaten(lived) >= 0.99, f"{eaten(lived):.3%}, at most {lived['longest_fast']} missed in a row, {lived_days} days")]
    goods = list(dict.fromkeys(r["good"] for r in ours))
    table = ["| Good | Median price | Lowest | Highest | Moves in the long run, median village | Gap between villages | Without caravans |", "|---|---:|---:|---:|---:|---:|---:|"]
    for good in goods:
        mine, alone = [r for r in ours if r["good"] == good], [r for r in price_rows if r["good"] == good and r["setting"] == "no caravans"]
        table.append(f"| {good} | {np.median([r['median'] for r in mine]):,.0f} | x {min(r['lowest_share'] for r in mine):.2f} | x {max(r['highest_share'] for r in mine):.2f} | "
                     f"{np.median([r['drift_median'] for r in mine]):.0%} | {np.mean([r['gap'] for r in mine]):.0%} | {np.mean([r['gap'] for r in alone]):.0%} |")
    if lived_days >= 20:
        real, usual = read_prices(raw / "real_days_1_6.prices.csv"), prices("caravans", 1)
        compare = ["| | " + " | ".join(goods) + " |", "|---|" + "---:|" * len(goods)]
        for name, t in (("Standard day", usual), ("Hours of the simulated villages", real)):
            compare.append(f"| {name} | " + " | ".join(f"{t[g][:, TRADE_COUNTED:lived_days].mean():,.0f}" for g in goods) + " |")
    else:
        compare = []
    lines = ["# Track B5: villages that trade", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"{villages} villages of {each:,} people, {days} days, {plural(len(seeds), 'seed')}, the first {TRADE_COUNTED} days not counted. Everybody works eight hours and has three meals. "
              f"Counts, not times: valid on a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "| Check | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
              "![Prices](../figures/b5_prices.png)", "", *table, "",
              "Lowest and highest: the most extreme day of any village and seed, against the median of that price there. Moves: between the median of days 11 to 30 and of the last 20. "
              f"Gap: (highest - lowest) / mean of the villages, on the mean price of each over the days counted. Day by day it is {min(same_day):.2f} to {max(same_day):.2f} times the one without caravans: "
              "prices also move for a while in each village.", "",
              f"Gini index of the purses at the end: {min(float(r['gini']) for r in main_runs):.2f} to {max(float(r['gini']) for r in main_runs):.2f} (0: everybody has the same).", "",
              "Bad harvest: during it or in the ten days after, bread in that village reached "
              + ", ".join(f"{s['worst_against_no_shock']:.2f}" for s in shocks) + " times its price of the same day without it.", ""]
    if compare:
        lines += [f"## With the hours of simulated villages (seed 1, days {TRADE_COUNTED + 1} to {lived_days})", "",
                  "They work and eat when the people of ten villages of track C1 do. The other way does not exist: a meal missed here does not make them hungry there.", "", *compare, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


def step_b5c(info: dict, quick: bool, valid: bool) -> bool:
    """What the trade of 100,000 people costs."""
    raw, out_dir = fresh_dirs("b5c")
    steps, runs, path = 1440 if quick else 14_400, 1 if quick else 3, raw / "cost.csv"
    for r in range(runs):
        for threads in (1, 6):
            bench("--trade-cost", "--agents", 10_000, "--seed", 1, "--threads", threads, "--ticks", steps, "--label", f"{threads}-{r}", "--summary-csv", path,
                  affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
    ran = list(csv.DictReader(path.open(newline="")))
    rows = [{"people": 100_000, "threads": t, "runs": runs, "steps": steps,
             **{k: round(median_of([float(r[k]) for r in ran if int(r["threads"]) == t]), 1) for k in ("step_median_us", "step_p99_us", "step_max_us")}} for t in (1, 6)]
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    worst = max(r["step_p99_us"] for r in rows)
    checks = [("same final state in every run, on 1 and 6 threads", len({r["final_state"] for r in ran}) == 1, ""),
              ("7. at most 0.4 ms at p99, on 1 and 6 threads", worst <= 400, f"{worst / 1000:.3f} ms")]
    lines = ["# Track B5: what the trade of 100,000 people costs", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"Ten villages of 10,000 people, {steps:,} minutes after ten days, median of {plural(runs, 'run')}. A step is a minute of the village: it runs in one tick out of 120, the others cost nothing.", "",
              "| Threads | Step, median | p99 | Longest |", "|---:|---:|---:|---:|",
              *[f"| {r['threads']} | {r['step_median_us'] / 1000:.3f} ms | {r['step_p99_us'] / 1000:.3f} ms | {r['step_max_us'] / 1000:.3f} ms |" for r in rows], "",
              "| Criterion, fixed before the code | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in (checks if valid and not quick else checks[:1]))


SENSE_RAYS, SENSE_THIEVES = 1000, 100
SENSE_TICKS = 7200  # from noon to one: a minute of the village is 120 ticks


def step_b2(info: dict, quick: bool, valid: bool) -> bool:
    """Who notices thieves and hears shouts, with a budget of rays per tick, against every pair tried at every tick. Counts only."""
    raw, out_dir = fresh_dirs("b2")
    seeds, ticks = [1] if quick else [1, 2, 3, 4, 5], 1200 if quick else SENSE_TICKS

    def go(seed: int, threads: int, length: int) -> list[dict]:
        path = raw / f"{seed}_{threads}_{length}.csv"
        bench("--impl", "village-utility", "--sense-report", "--agents", 10_000, "--seed", seed, "--threads", threads, "--ticks", length, "--summary-csv", path)
        return list(csv.DictReader(path.open(newline="")))

    short = 300
    jobs = [(seed, 2, ticks) for seed in seeds] + [(1, threads, short) for threads in (1, 2, 6)]
    with ThreadPoolExecutor(max_workers=3) as pool:
        done = dict(zip(jobs, pool.map(lambda j: go(*j), jobs)))
    rows = [r for seed in seeds for r in done[(seed, 2, ticks)]]
    write_csv(out_dir / "summary.csv", rows)

    def pick(thieves: int, order: str, budget: int, stay: str = "1") -> list[dict]:
        return [r for r in rows if int(r["thieves"]) == thieves and r["order"] == order and int(r["budget"]) == budget and r["walls_stay"] == stay]

    def missed(mine: list[dict], where: str) -> float:
        lost = sum(int(r[f"{where}_missed"]) for r in mine)
        return lost / max(1, lost + sum(int(r[f"{where}_noticed"]) for r in mine))

    def worst(mine: list[dict], key: str) -> int:
        return max(int(r[key]) for r in mine)

    def reacts(mine: list[dict]) -> bool:
        return worst(mine, "near_ticks_p95") <= 15 and worst(mine, "far_ticks_p95") <= 60

    def misses_little(mine: list[dict]) -> bool:
        return sum(int(r["near_missed"]) for r in mine) == 0 and all(missed([r], "far") <= 0.01 for r in mine)

    def seconds(value: int) -> str:
        return f"{value / 60:.2f} s"

    ours, naive, tenth = pick(SENSE_THIEVES, "deadline", SENSE_RAYS), pick(SENSE_THIEVES, "by id", SENSE_RAYS), pick(SENSE_THIEVES, "deadline", SENSE_RAYS // 10)
    capped = [r for r in rows if r["order"] != "everything"]
    states = {threads: [r["final_state"] for r in done[(1, threads, short)]] for threads in (1, 2, 6)}
    checks = [("1. never more rays than the budget, at any tick", all(int(r["rays_max"]) <= int(r["budget"]) for r in capped), f"{len(capped)} runs of {ticks:,} ticks"),
              ("2. nobody notices what they cannot see or hear", all(r["wrong"] == "0" and r["shouts_wrong"] == "0" for r in rows),
               f"{sum(int(r['near_noticed']) + int(r['far_noticed']) for r in rows):,} times that somebody noticed"),
              ("3. reaction, 95th percentile: 0.25 s near the player, 1 s elsewhere", reacts(ours),
               f"{seconds(worst(ours, 'near_ticks_p95'))} and {seconds(worst(ours, 'far_ticks_p95'))} on the worst seed"),
              ("4. in view for half a second and never noticed: none near the player, 1% elsewhere", misses_little(ours),
               f"{sum(int(r['near_missed']) for r in ours)} near, {max(missed([r], 'far') for r in ours):.2%} elsewhere on the worst seed"),
              ("5. same bits on 1, 2 and 6 threads", states[1] == states[2] == states[6], f"after {short} ticks, {len(states[1])} settings"),
              ("control: with a tenth of the budget, 3 or 4 fails", not (reacts(tenth) and misses_little(tenth)),
               f"{seconds(worst(tenth, 'near_ticks_p95'))} and {seconds(worst(tenth, 'far_ticks_p95'))}, {missed(tenth, 'far'):.1%} never noticed elsewhere"),
              ("control: in the order of the numbers, it is worse near the player",
               (missed(naive, "near"), worst(naive, "near_ticks_p95")) > (missed(ours, "near"), worst(ours, "near_ticks_p95")),
               f"{seconds(worst(naive, 'near_ticks_p95'))}, {missed(naive, 'near'):.1%} never noticed")]
    table = ["| Thieves | Order | Again after a wall | Rays allowed | Used, median | Used, p99 | Reaction near the player, p95 | Elsewhere, p95 | Never noticed near | Elsewhere |",
             "|---:|---|---|---:|---:|---:|---:|---:|---:|---:|"]
    points = list(dict.fromkeys((int(r["thieves"]), r["order"], int(r["budget"]), r["walls_stay"]) for r in rows))
    curves = []
    for thieves, order, budget, stay in sorted(points, key=lambda p: (p[0], ["everything", "by id", "nearest", "deadline"].index(p[1]), p[3], p[2])):
        mine = pick(thieves, order, budget, stay)
        curves.append({"thieves": thieves, "order": order, "walls_stay": stay, "budget": budget, "near_s": worst(mine, "near_ticks_p95") / 60, "far_s": worst(mine, "far_ticks_p95") / 60,
                       "near_missed": missed(mine, "near"), "far_missed": missed(mine, "far")})
        c = curves[-1]
        table.append(f"| {thieves} | {order} | {'when one has moved' if stay == '1' else 'at every tick'} | {budget if order != 'everything' else 'all'} | {median_of([float(r['rays_p50']) for r in mine]):,.0f} | "
                     f"{median_of([float(r['rays_p99']) for r in mine]):,.0f} | {c['near_s']:.2f} s | {c['far_s']:.2f} s | {c['near_missed']:.2%} | {c['far_missed']:.2%} |")
    plot.sense_curves([c for c in curves if c["thieves"] == SENSE_THIEVES and c["order"] != "everything" and c["walls_stay"] == "1"], "The same rays, spent in another order",
                      f"10,000 people, {SENSE_THIEVES} thieves, noon to one; worst of {plural(len(seeds), 'village')}", FIGURES / "b2_rays.png" if not quick else raw / "rays.png")
    heard, unheard = sum(int(r["heard"]) for r in ours), sum(int(r["shouts_missed"]) for r in ours)
    lines = ["# Track B2: who sees, who hears", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"10,000 people with bodies, {ticks:,} ticks from noon, {plural(len(seeds), 'seed')}. A thief is in view within 20 m, 60 degrees on each side of where one walks, without a wall "
              "in between; whoever noticed a thief remembers for 10 s. The truth is computed apart, by trying every pair at every tick. Counts, not times: valid on a busy machine. "
              f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "",
              "| Check | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], "",
              f"Checks 3 and 4: {SENSE_THIEVES} thieves, {SENSE_RAYS} rays per tick. Shouts with that budget: heard {heard:,} times, missed {unheard} times.", "",
              "![Rays](../figures/b2_rays.png)", "", *table, "",
              "Orders. By id: in the order of the numbers. Nearest: first around the player, then the longest wait. Deadline: a pair should wait at most 10 ticks around "
              "the player and 30 elsewhere, the most urgent first. After a wall, the ray can wait until one of the two has moved: nothing changes before.", "",
              "Reaction: from the first tick in view to the one where they notice, worst seed. Never noticed: among those in view for half a second or more, all seeds.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


def step_b2c(info: dict, quick: bool, valid: bool) -> bool:
    """What it costs that 10,000 people look around."""
    raw, out_dir = fresh_dirs("b2c")
    ticks, runs, path = 1200 if quick else SENSE_TICKS, 1 if quick else 3, raw / "cost.csv"
    # Thieves, order, budget, threads.
    points = [(SENSE_THIEVES, "deadline", SENSE_RAYS, 6), (SENSE_THIEVES, "deadline", SENSE_RAYS, 1), (SENSE_THIEVES, "everything", 0, 6), (SENSE_THIEVES, "everything", 0, 1),
              (20, "deadline", SENSE_RAYS, 6), (500, "deadline", SENSE_RAYS, 6), (500, "everything", 0, 6)]
    for r in range(runs):
        for k, (thieves, order, budget, threads) in enumerate(points):
            bench("--impl", "village-utility", "--sense-cost", "--agents", 10_000, "--seed", 1, "--threads", threads, "--ticks", ticks, "--sense-thieves", thieves,
                  "--sense-order", order, "--sense-rays", budget, "--label", f"{k}-{r}", "--summary-csv", path, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
    ran = list(csv.DictReader(path.open(newline="")))
    keys = ("sense_median_us", "sense_p99_us", "sense_max_us", "tick_median_us", "tick_p99_us")
    rows = [{"thieves": thieves, "order": order, "budget": budget, "threads": threads, "runs": runs, "ticks": ticks,
             **{key: round(median_of([float(r[key]) for r in ran if r["label"].split("-")[0] == str(k)]), 1) for key in keys}}
            for k, (thieves, order, budget, threads) in enumerate(points)]
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    ours = rows[0]
    checks = [("same final state in every run, on 1 and 6 threads", len({r["final_state"] for r in ran if r["label"].split("-")[0] in ("0", "1")}) == 1, ""),
              ("6a. at most 0.4 ms at p99 on 6 threads", ours["sense_p99_us"] <= 400, f"{ours['sense_p99_us'] / 1000:.3f} ms"),
              (f"6b. the whole tick under {BUDGET_US / 1000:.0f} ms at p99", ours["tick_p99_us"] <= BUDGET_US, f"{ours['tick_p99_us'] / 1000:.2f} ms")]
    lines = ["# Track B2: what it costs that 10,000 people look around", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"10,000 people with bodies, no levels of detail, seed 1, {ticks:,} ticks from noon, median of {plural(runs, 'run')}.", "",
              "| Thieves | Order | Rays allowed | Threads | Looking, median | p99 | Longest | Whole tick, p99 |", "|---:|---|---:|---:|---:|---:|---:|---:|",
              *[f"| {r['thieves']} | {r['order']} | {r['budget'] or 'all'} | {r['threads']} | {r['sense_median_us'] / 1000:.3f} ms | {r['sense_p99_us'] / 1000:.3f} ms | "
                f"{r['sense_max_us'] / 1000:.3f} ms | {r['tick_p99_us'] / 1000:.2f} ms |" for r in rows], "",
              "| Criterion, fixed before the code | Result | Detail |", "|---|---|---|", *[f"| {what} | {'PASS' if ok else 'FAIL'} | {detail} |" for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in (checks if valid and not quick else checks[:1]))


STROLLS = {"astar": "a search for each trip", "groups": "groups of 2 to 5", "followers": "behind somebody for a while", "streets": "a street at random",
           "fields": "a flow field for each place", "cache": "paths found before", "hops": "a table of crossroads", "mixed": "groups, followers and cache",
           "one-place": "control: the same place"}
STROLL_WORLD = ["--density", 0.05, "--destinations", 100]
STROLL_FEWER = {"groups": 2.0, "followers": 1.3, "cache": 5.0}  # times fewer searches, at least; none at all for the versions below
STROLL_NO_SEARCH = ("streets", "fields", "hops")


def step_c5(info: dict, quick: bool, valid: bool) -> bool:
    """Passers-by who do not all need a path of their own: how many searches less, and are they still in the same places? Counts only."""
    raw, out_dir = resumable_dirs("c5", info)
    seeds, people = [1] if quick else [1, 2, 3, 4, 5], 3_000 if quick else 10_000
    warmup, ticks = (3600, 3600) if quick else (18000, 18000)

    def go(name: str, seed: int, draw: int, threads: int, warm: int, length: int, agents: int = people) -> dict:
        path = raw / f"{name}_{seed}_{draw}_{threads}_{length}{'' if agents == people else f'_{agents}'}.csv"
        if not path.exists():
            bench("--impl", f"stroll-{name}", "--stroll-report", "--agents", agents, *STROLL_WORLD, "--seed", seed, "--stroll-draw", draw, "--threads", threads, "--warmup", warm,
                  "--ticks", length, "--ticks-csv", path.with_suffix(".map.csv"), "--summary-csv", path)
        return next(csv.DictReader(path.open(newline="")))

    main_jobs = [(name, seed, 0, 2, warmup, ticks) for name in STROLLS for seed in seeds] + [("astar", seed, 1, 2, warmup, ticks) for seed in seeds]
    short_jobs = [(name, 1, 0, threads, 0, 1800) for name in STROLLS for threads in (1, 2, 6)]
    larger = 4 * people  # the same crowd in a city four times larger, seed 1: given without a criterion
    jobs = [(name, 1, 0, 2, warmup, ticks, larger) for name in STROLLS if name != "one-place"] + main_jobs + short_jobs
    with ThreadPoolExecutor(max_workers=5) as pool:
        done = dict(zip(jobs, pool.map(lambda j: go(*j), jobs)))

    def presence(name: str, seed: int, draw: int = 0) -> np.ndarray:
        seen = np.loadtxt(raw / f"{name}_{seed}_{draw}_2_{ticks}.map.csv", delimiter=",")
        return seen / seen.sum()

    def apart(a: np.ndarray, b: np.ndarray) -> float:  # share of the people who would have to be elsewhere
        return float(np.abs(a - b).sum() / 2)

    rows = []
    for name in STROLLS:
        for seed in seeds:
            r, base = done[(name, seed, 0, 2, warmup, ticks)], done[("astar", seed, 0, 2, warmup, ticks)]
            own = apart(presence("astar", seed), presence("astar", seed, 1))
            rows.append({**r, "version": name, "elsewhere": round(apart(presence(name, seed), presence("astar", seed)), 4), "elsewhere_reference": round(own, 4),
                         "searches_share": round(float(r["searches_per_min"]) / float(base["searches_per_min"]), 4),
                         "detour_ratio": round(float(r["detour_p50"]) / float(base["detour_p50"]), 4) if float(r["detour_p50"]) else "",
                         "given_up_more": round(float(r["given_up_per_min"]) - float(base["given_up_per_min"]), 4)})
    write_csv(out_dir / "summary.csv", rows)
    mine = {name: [r for r in rows if r["version"] == name] for name in STROLLS}
    plot.stroll_maps({name: presence(name, 1) for name in STROLLS}, STROLLS, "Where people are, by how they know where to go",
                     f"Share of the time of {people:,} people, five minutes, squares of 6 m, seed 1", FIGURES / "c5_where.png" if not quick else raw / "where.png")

    def fewer(name: str) -> bool:
        return all(float(r["searches_per_min"]) == 0 for r in mine[name]) if name in STROLL_NO_SEARCH else all(r["searches_share"] <= 1 / STROLL_FEWER.get(name, 1.0) for r in mine[name])

    tried = [name for name in STROLLS if name not in ("astar", "one-place")]
    same = {name: all(r["elsewhere"] <= 1.5 * r["elsewhere_reference"] for r in mine[name]) for name in STROLLS}
    trips = {name: name == "streets" or all(0.9 <= r["detour_ratio"] <= 1.1 for r in mine[name]) for name in tried}
    patient = {name: all(r["given_up_more"] <= 0.05 for r in mine[name]) for name in tried}
    together = {name: all(float(r["member_share"]) == 0 or float(r["members_close"]) >= 0.95 for r in mine[name]) and all(float(r["on_heels"]) < 0.05 for r in mine[name]) for name in tried}
    bits = {name: len({done[(name, 1, 0, threads, 0, 1800)]["final_state"] for threads in (1, 2, 6)}) == 1 for name in STROLLS}
    walls = sum(int(r["in_walls"]) for r in done.values())
    mark = lambda ok: "PASS" if ok else "FAIL"  # noqa: E731
    table = ["| Version | | Searches per person per minute | Fewer searches | Same places | Same trips | Given up | Together | Same bits |", "|---|---|---:|---|---|---|---|---|---|"]
    for name, what in STROLLS.items():
        searches = median_of([float(r["searches_per_min"]) for r in mine[name]])
        where = f"{max(r['elsewhere'] / r['elsewhere_reference'] for r in mine[name]):.2f}"
        cells = [name, what, f"{searches:.3f}"]
        if name in tried:
            detour = "" if name == "streets" else f", {median_of([r['detour_ratio'] for r in mine[name]]):.2f}"
            held = f", {min(float(r['members_close']) for r in mine[name]):.1%}" if float(mine[name][0]["member_share"]) else ""
            cells += [mark(fewer(name)), f"{mark(same[name])}, {where}", mark(trips[name]) + detour, f"{mark(patient[name])}, {max(r['given_up_more'] for r in mine[name]):+.3f}",
                      mark(together[name]) + held]
        elif name == "one-place":
            cells += ["", f"{'FAIL, as it must' if not same[name] else 'PASS, and it must not'}, {where}", "", "", ""]
        else:
            cells += ["", "", "", "", ""]
        table.append("| " + " | ".join([*cells, mark(bits[name])]) + " |")
    numbers = ["| Version | Cells searched per tick | Wait for a path, median, p99 | Trips per person per minute | Walked / straight line, median | Given up per person per minute | Tables and paths |",
               "|---|---:|---:|---:|---:|---:|---:|"]
    for name in STROLLS:
        of = lambda key: median_of([float(r[key]) for r in mine[name]])  # noqa: E731, B023
        numbers.append(f"| {name} | {of('work_per_tick'):,.0f} | {of('wait_p50') / 60:.2f} s, {of('wait_p99') / 60:.2f} s | {of('arrivals_per_min'):.3f} | {of('detour_p50'):.2f} | "
                       f"{of('given_up_per_min'):.3f} | {of('memory_mb'):.1f} MB |")
    crowd = ["| Version | Searches per person per minute | Cells searched per tick | Waiting for a path at the end | Wait, median, p99 | Trips per person per minute | Tables and paths |",
             "|---|---:|---:|---:|---:|---:|---:|"]
    for name in [n for n in STROLLS if n != "one-place"]:
        r = done[(name, 1, 0, 2, warmup, ticks, larger)]
        crowd.append(f"| {name} | {float(r['searches_per_min']):.3f} | {float(r['work_per_tick']):,.0f} | {int(r['queued']):,} | {float(r['wait_p50']) / 60:.1f} s, {float(r['wait_p99']) / 60:.1f} s | "
                     f"{float(r['arrivals_per_min']):.3f} | {float(r['memory_mb']):.1f} MB |")
    ok = walls == 0 and all(bits.values()) and not same["one-place"] and all(fewer(n) and same[n] and trips[n] and patient[n] and together[n] for n in tried)
    lines = ["# Track C5: passers-by who do not all search", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"{people:,} people in the streets of the city, 0.05 per m2, 100 places, ORCA, no levels of detail; {ticks:,} ticks after {warmup:,}, {plural(len(seeds), 'seed')}. Counts, not times: "
              f"valid on a busy machine. Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}.", "", *table, "",
              "- Fewer searches than the first version: 2 times for groups, 1.3 for followers, 5 for the cache, none at all without a search; mixed is only compared.",
              "- Same places: the map of where people are, against the first version. 1 is what separates two draws of its own trips in the same city; 1.5 is allowed. Worst seed.",
              "- Same trips: meters walked over a straight line, within 10% of the first version. Given up: at most 0.05 more per person per minute. Worst seed.",
              "- Together: at least 95% of the time within 5 m of the first one of the group, and followers on somebody's heels (0.8 m) less than 5% of the time.",
              f"- Nobody was ever in a wall: {mark(walls == 0)}, {walls} times.", "", "![Where people are](../figures/c5_where.png)", "", *numbers, "",
              f"{larger:,} people in a city four times larger, seed 1, with the same 20,000 cells searched per tick:", "", *crowd, ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return ok


def step_c5c(info: dict, quick: bool, valid: bool) -> bool:
    """What passers-by cost, and how many fit in the budget, by how they know where to go. No criterion on the times: none was written."""
    raw, out_dir = fresh_dirs("c5c")
    warmup, ticks, runs, path = (600, 600, 1, raw / "cost.csv") if quick else (18000, 3600, 3, raw / "cost.csv")
    versions = [name for name in STROLLS if name != "one-place"]
    points = [(name, people, threads) for threads, sizes in ((6, (10_000,)), (1, (5_000,))) for people in sizes for name in versions]
    if not quick:
        points += [(name, people, 6) for people in (20_000, 40_000) for name in ("astar", "fields", "cache", "mixed")]
    for r in range(runs):
        for name, people, threads in points:
            bench("--impl", f"stroll-{name}", "--stroll-report", "--agents", people, *STROLL_WORLD, "--seed", 1, "--threads", threads, "--warmup", warmup, "--ticks", ticks,
                  "--label", r, "--summary-csv", path, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
    ran = list(csv.DictReader(path.open(newline="")))
    keys = ("plan_median_us", "plan_p99_us", "tick_median_us", "tick_p99_us", "tick_max_us")
    rows = []
    for name, people, threads in points:
        mine = [r for r in ran if (r["impl"], int(r["agents"]), int(r["threads"])) == (f"stroll-{name}", people, threads)]
        rows.append({"version": name, "agents": people, "threads": threads, "runs": runs, "ticks": ticks, "same_state": len({r["final_state"] for r in mine}) == 1, "queued": int(mine[0]["queued"]),
                     **{key: round(median_of([float(r[key]) for r in mine]), 1) for key in keys}})
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    ok = all(r["same_state"] for r in rows)
    lines = ["# Track C5: what passers-by cost", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"0.05 people per m2, 100 places, ORCA for everybody, no levels of detail, seed 1, {ticks:,} ticks after {warmup:,}, median of {plural(runs, 'run')}. Knowing where to go runs on one thread, "
              "within 20,000 cells searched per tick; walking runs on all of them.", "",
              "| People | Threads | Version | Knowing where to go, median | p99 | Whole tick, median | p99 | Longest | Waiting for a path | Fits in 4 ms |", "|---:|---:|---|---:|---:|---:|---:|---:|---:|---|",
              *[f"| {r['agents']:,} | {r['threads']} | {r['version']} | {r['plan_median_us'] / 1000:.3f} ms | {r['plan_p99_us'] / 1000:.2f} ms | {r['tick_median_us'] / 1000:.2f} ms | "
                f"{r['tick_p99_us'] / 1000:.2f} ms | {r['tick_max_us'] / 1000:.2f} ms | {r['queued']:,} | {'yes' if r['tick_p99_us'] <= BUDGET_US else 'no'} |" for r in rows], "",
              f"Same final state in every run: {'PASS' if ok else 'FAIL'}. Fits: whole tick under {BUDGET_US / 1000:.0f} ms at p99.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return ok


STROLL_SMALL_BUDGET = 2_500  # cells searched per tick; chosen on seed 101


def step_c5p(info: dict, quick: bool, valid: bool) -> bool:
    """Stored paths leave few searches: do they allow a smaller budget per tick, and with it a shorter worst tick? No criterion: found after the first runs."""
    raw, out_dir = fresh_dirs("c5p")
    warmup, ticks, runs, path = (600, 600, 1, raw / "cost.csv") if quick else (18000, 3600, 3, raw / "cost.csv")
    points = [(name, people, threads) for people, threads in ((5_000, 1), (10_000, 6), (20_000, 6), (40_000, 6)) for name in ("astar", "cache", "mixed")]
    for r in range(runs):
        for name, people, threads in points:
            bench("--impl", f"stroll-{name}", "--stroll-report", "--agents", people, *STROLL_WORLD, "--seed", 1, "--threads", threads, "--path-budget", STROLL_SMALL_BUDGET, "--warmup", warmup,
                  "--ticks", ticks, "--label", r, "--summary-csv", path, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
    ran = list(csv.DictReader(path.open(newline="")))
    rows = []
    for name, people, threads in points:
        mine = [r for r in ran if (r["impl"], int(r["agents"]), int(r["threads"])) == (f"stroll-{name}", people, threads)]
        rows.append({"version": name, "agents": people, "threads": threads, "runs": runs, "ticks": ticks, "path_budget": STROLL_SMALL_BUDGET, "same_state": len({r["final_state"] for r in mine}) == 1,
                     **{key: float(mine[0][key]) for key in ("searches_per_min", "queued", "wait_p50", "wait_p99")},
                     **{key: round(median_of([float(r[key]) for r in mine]), 1) for key in ("plan_median_us", "plan_p99_us", "tick_median_us", "tick_p99_us", "tick_max_us")}})
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    ok = all(r["same_state"] for r in rows)
    lines = ["# Track C5: passers-by with a smaller budget of searches", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"Same world as in [the first cost report](../c5c/report.md), but {STROLL_SMALL_BUDGET:,} cells searched per tick at most instead of 20,000; {ticks:,} ticks after {warmup:,}, "
              f"median of {plural(runs, 'run')}.", "",
              "| People | Threads | Version | Knowing where to go, p99 | Whole tick, median | p99 | Longest | Wait for a path, median | p99 | Still waiting at the end | Fits in 4 ms |",
              "|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|---|",
              *[f"| {r['agents']:,} | {r['threads']} | {r['version']} | {r['plan_p99_us'] / 1000:.2f} ms | {r['tick_median_us'] / 1000:.2f} ms | {r['tick_p99_us'] / 1000:.2f} ms | "
                f"{r['tick_max_us'] / 1000:.2f} ms | {r['wait_p50'] / 60:.2f} s | {r['wait_p99'] / 60:.2f} s | {r['queued']:,.0f} | {'yes' if r['tick_p99_us'] <= BUDGET_US else 'no'} |" for r in rows], "",
              f"Same final state in every run: {'PASS' if ok else 'FAIL'}. Fits: whole tick under {BUDGET_US / 1000:.0f} ms at p99.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return ok


def step_c5v(info: dict, quick: bool, valid: bool) -> bool:
    """The video of C5: groups and followers of the mixed version, with the counts of results/c5."""
    counted = list(csv.DictReader((RESULTS / "c5" / "summary.csv").open(newline="", encoding="utf-8")))
    searches = tuple(median_of([float(r["searches_per_min"]) for r in counted if r["version"] == name]) for name in ("astar", "mixed"))
    raw = RAW / "c5v"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    bench("--impl", "stroll-mixed", "--stroll-report", "--agents", 10_000, *STROLL_WORLD, "--seed", 1, "--threads", 6, "--warmup", 1800 if quick else 10_800, "--ticks", 60 * (2 if quick else 20),
          "--frames-bin", raw / "people.bin", "--positions-every", 60 // door_video.FPS)
    figures = raw if quick else FIGURES

    def frames():
        for i, img in enumerate(stroll_video.frames(raw / "people.bin", searches)):
            if i == 12 * door_video.FPS or (quick and i == 0):
                img.save(figures / "strolls.png", optimize=True)
            yield img

    door_video.encode(frames(), figures / "strolls.mp4", crf=28)
    (raw / "people.bin").unlink()
    return True


GPU_VERSIONS = {"gpu": "none", "gpu-read": "read", "gpu-late": "late", "gpu-both": "both"}
GPU_AGENTS = [1_000, 4_000, 16_000, 32_000, 64_000, 100_000, 200_000, 400_000, 800_000, 1_600_000, 2_400_000, 4_000_000]
GPU_PACED_AGENTS = [16_000, 100_000, 400_000, 800_000, 1_600_000]


def gpu(*args: str | int) -> tuple[int, str]:
    code, out = headless(*args, affinity=(sysinfo.thread_mask(6) or ("", None))[1], program=[GPU_EXE])
    print("  ", out, flush=True)
    return code, out


def step_c4(info: dict, quick: bool, valid: bool) -> bool:
    """The crowd of steps 1 to 4 on the graphics card: the same bits as on the processor? No times here."""
    _, out_dir = fresh_dirs("c4")
    seeds, sizes, ticks = (1, (1_000, 16_000), 120) if quick else (5, (1_000, 16_000, 100_000), 600)
    rows = []
    cases = [("gpu-read", n, seed, ()) for n in sizes for seed in range(1, seeds + 1)] + [(name, sizes[1], 1, ()) for name in ("gpu", "gpu-late", "gpu-both")]
    cases += [("card's own division and root", n, 1, ("--card-math",)) for n in sizes]
    for name, n, seed, flags in cases:
        code, out = gpu("--verify", "--agents", n, "--seed", seed, "--ticks", ticks, "--traffic", GPU_VERSIONS.get(name, "read"), *flags)
        if code not in (0, 1) or len(out.splitlines()) != 2:
            raise RuntimeError(f"throng_gpu failed with exit code {code}")
        rows.append({"version": name, **next(csv.DictReader(out.splitlines()))})
    write_csv(out_dir / "bits.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    ours = [r for r in rows if r["version"] in GPU_VERSIONS]
    control = [r for r in rows if r["version"] not in GPU_VERSIONS]
    same = all(r["same_bits"] == "1" for r in ours)
    differs = all(r["same_bits"] == "0" for r in control)
    lines = ["# Track C4: the same bits on the graphics card", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {rows[0]['card']}, against the simd version on 6 threads of {info['cpu']}. "
              f"Fingerprint of every position and velocity compared at each of {ticks} ticks.", "",
              "| Version | Agents | Seed | Same bits at every tick | First different tick | Agents that differ then |", "|---|---:|---:|---|---:|---:|",
              *[f"| {r['version']} | {int(r['agents']):,} | {r['seed']} | {'yes' if r['same_bits'] == '1' else 'no'} | {'' if r['same_bits'] == '1' else r['first_different_tick']} | "
                f"{r['different_agents']} |" for r in rows], "",
              f"- Same bits as the processor: {'PASS' if same else 'FAIL'}.", f"- The control, without the corrections, gives other bits: {'PASS' if differs else 'FAIL'}.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return same and differs


def step_c4c(info: dict, quick: bool, valid: bool) -> bool:
    """When does the graphics card win, transfers included? Same ticks and same way of counting as step 4."""
    raw, out_dir = fresh_dirs("c4c")
    agents, runs = ([16_000, 400_000], 1) if quick else (GPU_AGENTS, 5)
    cards = [line.rsplit(", ", 1)[0] for line in gpu("--list")[1].splitlines()]
    points = [(f"simd, {t} thread{'s' if t > 1 else ''}", n, "simd", ("--threads", t)) for t in (1, 6) for n in agents if t == 6 or n <= 800_000]
    points += [(name, n, "gpu", ("--traffic", traffic)) for name, traffic in GPU_VERSIONS.items() for n in agents]
    points += [("gpu-read, no corrections", n, "gpu", ("--traffic", "read", "--card-math")) for n in agents if n in (16_000, 400_000)]
    points += [(f"{name}, 60 ticks/s", n, "gpu", ("--traffic", GPU_VERSIONS[name], "--pace", 60)) for name in ("gpu-read", "gpu-late") for n in agents if n in GPU_PACED_AGENTS]
    points += [(f"gpu-read, {card}", n, "gpu", ("--traffic", "read", "--adapter", k)) for k, card in enumerate(cards) if "NVIDIA" not in card for n in agents if n <= 800_000]
    for r in range(runs):
        for k in range(len(points)):
            at = (k + r * len(points) // runs) % len(points)
            _, n, program, flags = points[at]
            warmup, ticks = step4_ticks(n, quick)
            args = ("--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks, *flags, "--ticks-csv", raw / f"{at}_r{r}.csv", "--summary-csv", raw / f"{program}_{at}.csv", "--label", r)
            if program == "simd":
                bench("--impl", "simd", *args, affinity=(sysinfo.thread_mask(flags[1]) or ("", None))[1])
            elif gpu(*args)[0] != 0:
                raise RuntimeError("throng_gpu failed")
    rows = []
    for at, (name, n, program, _) in enumerate(points):
        pooled = [int(row["ns"]) for r in range(runs) for row in csv.DictReader((raw / f"{at}_r{r}.csv").open(newline=""))]
        s = stats.tick_stats(pooled)
        mine = list(csv.DictReader((raw / f"{program}_{at}.csv").open(newline="")))
        states = {row["final_fingerprint" if program == "simd" else "final_state"] for row in mine}
        rows.append({"version": name, "agents": n, "runs": runs, "ticks_per_run": step4_ticks(n, quick)[1], "median_us": round(s.median_us, 1), "p99_us": round(s.p99_us, 1), "max_us": round(s.max_us, 1),
                     **{f"card_{k}_us": round(median_of([float(row[f"card_{k}_us"]) for row in mine]), 1) if program == "gpu" else "" for k in ("median", "p99")},
                     "bytes_per_tick": mine[0]["bytes_per_tick"] if program == "gpu" else 0, "final_state": states.pop() if len(states) == 1 else "MISMATCH"})
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    gpu_figure(rows, (raw if quick else FIGURES) / "c4_gpu.png")

    names = list(dict.fromkeys(r["version"] for r in rows))
    p99 = {name: {r["agents"]: r["p99_us"] for r in rows if r["version"] == name} for name in names}
    fits = {name: stats.budget_crossing(sorted(p99[name].items()), BUDGET_US) for name in names}
    card_fits = {name: stats.budget_crossing(sorted((r["agents"], r["card_p99_us"]) for r in rows if r["version"] == name), BUDGET_US) for name in names if not name.startswith("simd")}
    six, read = p99["simd, 6 threads"], p99["gpu-read"]
    ahead = next((n for k, n in enumerate(agents) if all(read[m] < six[m] for m in agents[k:])), None)
    ratio = fits["gpu-read"][1] / fits["simd, 6 threads"][1] if fits["gpu-read"][1] and fits["simd, 6 threads"][1] else None
    exact = [r for r in rows if "no corrections" not in r["version"]]
    checks = [("Same final state in every run and every version with the corrections", all(len({r["final_state"] for r in exact if r["agents"] == n}) == 1 for n in agents) and all(r["final_state"] != "MISMATCH" for r in rows), ""),
              ("With the read-back, ahead of 6 threads at p99 before 200,000 agents", ahead is not None and ahead < 200_000, f"ahead from {ahead:,} agents on" if ahead else "never ahead for good"),
              ("With the read-back, at least 4 times the agents of 6 threads in 4 ms", ratio is not None and ratio >= 4, f"{ratio:.2f} times" if ratio else "no crossing of the budget measured")]
    count = lambda v: f"{v:,.0f}" if v else "-"
    lines = ["# Track C4: when the graphics card wins", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}; cards: {', '.join(cards)}. CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"World of steps 1 to 4 (0.25 agents per m2), seed 1, {plural(runs, 'run')} of 600 ticks up to 200,000 agents and fewer beyond (as in step 4), all ticks pooled. "
              "Time of a tick as the processor sees it, one after the other unless said.", "",
              "gpu: nothing comes back, a tick is only the sending of the commands (the time of the card is in its own column). gpu-read: positions and velocities come back at once. "
              "gpu-late: the ones of the tick before (one tick after the other, it still waits for the card to finish them). gpu-both: the whole state is sent and read at every tick.", "",
              "| Version | Agents within 4 ms at p99 (interpolated) | Largest measured that fits | Agents within 4 ms on the card at p99 |", "|---|---:|---:|---:|",
              *[f"| {name} | {count(fits[name][1])} | {count(fits[name][0])} | {count(card_fits[name][1]) if name in card_fits else ''} |" for name in names], "",
              "| Version | Agents | Median | p99 | Longest | Median on the card | MB per tick |", "|---|---:|---:|---:|---:|---:|---:|",
              *[f"| {r['version']} | {r['agents']:,} | {r['median_us'] / 1000:.3f} ms | {r['p99_us'] / 1000:.3f} ms | {r['max_us'] / 1000:.2f} ms | "
                f"{'' if r['card_median_us'] == '' else format(r['card_median_us'] / 1000, '.3f') + ' ms'} | {int(r['bytes_per_tick']) / 1e6:.2f} |" for r in rows], "",
              *[f"- {what}: {'PASS' if ok else 'FAIL'}{' (' + detail + ')' if detail else ''}." for what, ok, detail in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok, _ in checks)


def card_clock(*args: str | int) -> str:
    """The clock of the NVIDIA card (MHz) in the middle of a run of its own, not timed. Empty without nvidia-smi."""
    smi = shutil.which("nvidia-smi")
    if not smi:
        return ""
    with ThreadPoolExecutor(max_workers=1) as pool:
        running = pool.submit(gpu, *args)
        time.sleep(7)
        out = subprocess.run([smi, "--query-gpu=clocks.sm", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout.strip()
        running.result()
    return out.splitlines()[0] if out else ""


def step_c4p(info: dict, quick: bool, valid: bool) -> bool:
    """The processor and the graphics card at the pace of a game, 60 ticks per second: the card slows down when it waits. No criterion."""
    raw, out_dir = fresh_dirs("c4p")
    runs, ticks, warmup = (1, 600, 60) if quick else (5, 600, 60)
    sizes = [1_000, 16_000, 64_000, 100_000, 200_000, 400_000, 800_000, 1_600_000]
    kinds = {"simd, 1 thread": 100_000, "simd, 6 threads": 800_000, "gpu-read": 1_600_000, "gpu-late": 1_600_000}  # and the most agents measured
    points = [(name, n) for name, most in kinds.items() for n in (sizes if not quick else (16_000, 400_000)) if n <= most]
    for r in range(runs):
        for k in range(len(points)):
            at = (k + r * len(points) // runs) % len(points)
            name, n = points[at]
            args = ("--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks, "--pace", 60, "--ticks-csv", raw / f"{at}_r{r}.csv", "--summary-csv", raw / f"{name.split(',')[0]}_{at}.csv", "--label", r)
            if name.startswith("simd"):
                threads = 1 if "1" in name else 6
                bench("--impl", "simd", "--threads", threads, *args, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
            elif gpu("--traffic", GPU_VERSIONS[name], *args)[0] != 0:
                raise RuntimeError("throng_gpu failed")
    rows = []
    for at, (name, n) in enumerate(points):
        s = stats.tick_stats([int(row["ns"]) for r in range(runs) for row in csv.DictReader((raw / f"{at}_r{r}.csv").open(newline=""))])
        on_card = not name.startswith("simd")
        mine = list(csv.DictReader((raw / f"{name.split(',')[0]}_{at}.csv").open(newline="")))
        clock = card_clock("--traffic", GPU_VERSIONS[name], "--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks, "--pace", 60) if on_card else ""
        rows.append({"version": name, "agents": n, "runs": runs, "ticks_per_run": ticks, "median_us": round(s.median_us, 1), "p99_us": round(s.p99_us, 1), "max_us": round(s.max_us, 1),
                     "card_median_us": round(median_of([float(row["card_median_us"]) for row in mine]), 1) if on_card else "", "card_clock_mhz": clock})
    write_csv(out_dir / "paced.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    lines = ["# Track C4: at the pace of a game", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"Same crowd as in [the other report](../c4c/report.md), but one tick starts every 1/60 s, and nothing else runs in between. {plural(runs, 'run')} of {ticks} ticks, all pooled. "
              "The clock is read once, in a run of its own.", "",
              "| Version | Agents | Median | p99 | Longest | Median on the card | Clock of the card | Fits in 4 ms |", "|---|---:|---:|---:|---:|---:|---:|---|",
              *[f"| {r['version']} | {r['agents']:,} | {r['median_us'] / 1000:.3f} ms | {r['p99_us'] / 1000:.3f} ms | {r['max_us'] / 1000:.2f} ms | "
                f"{'' if r['card_median_us'] == '' else format(r['card_median_us'] / 1000, '.3f') + ' ms'} | {r['card_clock_mhz'] and r['card_clock_mhz'] + ' MHz'} | "
                f"{'yes' if r['p99_us'] <= BUDGET_US else 'no'} |" for r in rows], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return True


UNREAL_EXE = ROOT / "engine" / "unreal" / "Saved" / "StagedBuilds" / "Windows" / "ThrongMass" / "Binaries" / "Win64" / "ThrongMass-Win64-Shipping.exe"
MASS_VERSIONS = {"Mass, hash grid": "mass", "Mass, hash grid, positions copied": "mass-copy", "Mass, sorted grid": "mass-grid"}


def unreal(version: str, threads: int, agents: int, seed: int, warmup: int, ticks: int, summary: Path, *flags: str) -> None:
    """The crowd in Unreal's Mass Entity (engine/unreal), pinned like the bench. It prints nothing: everything is in its files."""
    code, _ = headless("-throng", "-nullrhi", "-unattended", f"-impl={MASS_VERSIONS[version]}", f"-threads={threads}", f"-corelimit={max(2, threads)}", "-autobalance", f"-agents={agents}",
                       f"-seed={seed}", f"-warmup={warmup}", f"-ticks={ticks}", f"-summary-csv={summary.as_posix()}", *flags, program=[UNREAL_EXE], affinity=(sysinfo.thread_mask(threads) or ("", None))[1])
    if code != 0:
        raise RuntimeError(f"the Unreal program failed with exit code {code}")


def no_unreal() -> bool:
    if UNREAL_EXE.exists():
        return False
    print("Skipped: the Unreal program is not built (see engine/unreal/README.md).")
    return True


def step_c3(info: dict, quick: bool, valid: bool) -> bool:
    """The same crowd in Unreal's Mass Entity: same bits as the AVX2 version at every tick, on 1 and 6 threads.
    Bits only: a busy machine gives the same ones."""
    if no_unreal():
        return True
    raw, out_dir = fresh_dirs("c3")
    agents, ticks, seeds = 16_000, 60 if quick else 300, (1,) if quick else (1, 2, 3)

    def prints(path: Path) -> list[str]:
        return [row["fingerprint"] for row in csv.DictReader(path.open(newline=""))]

    rows = []
    for seed in seeds:
        bench("--impl", "simd", "--threads", 1, "--agents", agents, "--seed", seed, "--warmup", 0, "--ticks", ticks, "--hash-every", 1, "--ticks-csv", raw / f"ours_{seed}.csv")
        ours = prints(raw / f"ours_{seed}.csv")
        cases = [(name, threads, ()) for name in MASS_VERSIONS for threads in (1, 6)]
        cases += [(name, 1, ("-unsorted",)) for name in MASS_VERSIONS] if seed == seeds[0] else []
        for k, (name, threads, flags) in enumerate(cases):
            path = raw / f"{k}_{seed}.csv"
            unreal(name, threads, agents, seed, 0, ticks, raw / "summary.csv", "-hashevery=1", f"-ticks-csv={path.as_posix()}", *flags)
            theirs = prints(path)
            first = next((t + 1 for t, (a, b) in enumerate(zip(ours, theirs)) if a != b), None)
            rows.append({"version": name, "neighbors": "as found" if flags else "by id", "threads": threads, "agents": agents, "seed": seed, "ticks": ticks,
                         "first_different_tick": first or "", "same_bits": int(first is None and len(ours) == len(theirs))})
    write_csv(out_dir / "bits.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")
    checks = [("Mass gives the bits of the AVX2 version at every tick, on 1 and 6 threads", all(r["same_bits"] for r in rows if r["neighbors"] == "by id")),
              ("Control: without the sort of the neighbors by number, the bits differ", all(not r["same_bits"] for r in rows if r["neighbors"] == "as found"))]
    lines = ["# Track C3: the same crowd in Unreal's Mass Entity", ""]
    if quick:
        lines += ["**Not a result: quick run. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}. World of steps 1 to 4, {agents:,} agents, {ticks} ticks, "
              "fingerprint of the whole state at every tick. Bits, not times: valid on a busy machine.", "",
              "| Version | Neighbors added | Threads | Seed | First different tick |", "|---|---|---:|---:|---:|",
              *[f"| {r['version']} | {r['neighbors']} | {r['threads']} | {r['seed']} | {r['first_different_tick'] or 'none'} |" for r in rows], "",
              *[f"- {what}: {'PASS' if ok else 'FAIL'}." for what, ok in checks], ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return all(ok for _, ok in checks)


def step_c3c(info: dict, quick: bool, valid: bool) -> bool:
    """What the same crowd costs in Unreal's Mass Entity. No criterion on the speed: same final state, and the times as they are."""
    if no_unreal():
        return True
    raw, out_dir = fresh_dirs("c3c") if quick else resumable_dirs("c3c", info)
    agents, runs = ([16_000, 100_000], 1) if quick else ([1_000, 4_000, 16_000, 32_000, 64_000, 100_000, 200_000, 400_000], 5)
    versions = [("soa", 1), ("simd", 1), ("simd", 6), *[(name, threads) for name in MASS_VERSIONS for threads in (1, 6)]]
    points = [(name, threads, n) for name, threads in versions for n in agents if n <= (400_000 if threads == 6 else 200_000) // (1 if "hash" not in name else 4 if threads == 6 else 6)]
    for r in range(runs):
        for k in range(len(points)):
            at = (k + r * len(points) // runs) % len(points)
            name, threads, n = points[at]
            warmup, ticks = step4_ticks(n, quick)

            def measure(ticks_csv: Path, summary_csv: Path) -> None:
                if name in MASS_VERSIONS:
                    unreal(name, threads, n, 1, warmup, ticks, summary_csv, f"-ticks-csv={ticks_csv.as_posix()}")
                else:
                    bench("--impl", name, "--threads", threads, "--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks, "--ticks-csv", ticks_csv,
                          "--summary-csv", summary_csv, affinity=(sysinfo.thread_mask(threads) or ("", None))[1])

            idle_run(measure, raw / f"{at}_r{r}.csv", raw / f"s{at}_r{r}.csv", check=valid)
    redone = sum(int(path.read_text()) for path in raw.glob("*.redone"))
    rows = []
    for at, (name, threads, n) in enumerate(points):
        ns = [stats.read_tick_csv(raw / f"{at}_r{r}.csv")[0] for r in range(runs)]
        s = stats.tick_stats([t for run_ns in ns for t in run_ns])
        medians = [stats.tick_stats(run_ns).median_us for run_ns in ns]
        mine = [row for r in range(runs) for row in csv.DictReader((raw / f"s{at}_r{r}.csv").open(newline=""))]
        states = {row["final_fingerprint"] for row in mine}
        rows.append({"version": f"{name}, {threads} thread{'s' if threads > 1 else ''}", "agents": n, "runs": runs, "ticks_per_run": step4_ticks(n, quick)[1],
                     "median_us": round(s.median_us, 1), "p99_us": round(s.p99_us, 1), "max_us": round(s.max_us, 1),
                     "median_spread": round(max(medians) / min(medians), 2), "disturbed": int(stats.disturbed([stats.tick_stats(run_ns).p99_us for run_ns in ns])),
                     **{f"{part}_us": round(median_of([float(row[f"{part}_median_us"]) for row in mine]), 1) if name in MASS_VERSIONS else "" for part in ("index", "steer", "move")},
                     "final_state": states.pop() if len(states) == 1 else "MISMATCH"})
    write_csv(out_dir / "cost.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    mass_figure(rows, (raw if quick else FIGURES) / "c3_mass.png")

    names = list(dict.fromkeys(r["version"] for r in rows))
    fits = {name: stats.budget_crossing(sorted((r["agents"], r["p99_us"]) for r in rows if r["version"] == name), BUDGET_US) for name in names}
    same = all(len({r["final_state"] for r in rows if r["agents"] == n}) == 1 for n in agents) and all(r["final_state"] != "MISMATCH" for r in rows)
    count = lambda v: f"{v:,.0f}" if v else "-"
    ms = lambda v: "" if v == "" else f"{v / 1000:.3f} ms"
    lines = ["# Track C3: what the same crowd costs in Unreal's Mass Entity", ""]
    if not valid or quick:
        lines += ["**Not a result: quick run, battery or busy machine. Pipeline check only.**", ""]
    lines += [f"Commit {info['git_commit']}{' (dirty)' if info['git_dirty'] else ''}, {info['date']}, {info['cpu']}, CPU load before measuring {info['cpu_load_before_percent']} %. "
              f"Unreal Engine 5.8.4, Shipping build, no window, no world, no map. World of steps 1 to 4, seed 1, {plural(runs, 'run')}, all ticks pooled.", "",
              "Mass, hash grid: neighbors found by the grid of the engine's own avoidance (`THierarchicalHashGrid2D`), kept from tick to tick, and their positions read through the entity manager. Positions copied: the same grid, but the positions are read in an array filled at every tick. Mass, sorted grid: storage, queries and threads "
              "of Mass, neighbors found by the grid of this project. Index: fill the grid, on one thread. Steer: find the neighbors and add them. Move: the rest.", "",
              "| Version | Agents within 4 ms at p99 (interpolated) | Largest measured that fits |", "|---|---:|---:|",
              *[f"| {name} | {count(fits[name][1])} | {count(fits[name][0])} |" for name in names], "",
              "| Version | Agents | Median | p99 | Longest | Index | Steer | Move |", "|---|---:|---:|---:|---:|---:|---:|---:|",
              *[f"| {r['version']} | {r['agents']:,} | {ms(r['median_us'])} | {ms(r['p99_us'])} | {ms(r['max_us'])} | {ms(r['index_us'])} | {ms(r['steer_us'])} | {ms(r['move_us'])} |" for r in rows], "",
              *([f"Runs done again because the machine was busy right after them: {redone}, for {len(points) * runs} kept. Points with a run that stands out all the same (docs/measurement.md), kept as they are: "
                 + (", ".join(f"{r['version']}, {r['agents']:,} agents" for r in rows if r["disturbed"]) or "none") + f". Largest gap between the medians of the runs of a point: {max(r['median_spread'] for r in rows):.2f} times.", ""]
                if valid else []),
              f"- Same final state in every run and every version: {'PASS' if same else 'FAIL'}.", ""]
    (out_dir / "report.md").write_text("\n".join(lines), encoding="utf-8")
    return same


STEPS = {"0": step0, "1": step1, "2": step2, "3": step3, "3b": step3b, "4": step4, "5": step5, "5b": step5b, "6": step6,
         "6d": step6d, "6e": step6e, "7": step7, "8": step8, "8v": step8_video, "b1b": step_b1b, "b1d": step_b1d, "b1f": step_b1f, "b1g": step_b1g, "b1v": step_b1v,
         "b1e": step_b1e, "b3a": step_b3a, "b3c": step_b3c, "b3d": step_b3d, "b3v": step_b3v, "b4": step_b4, "b5": step_b5, "b5c": step_b5c,
         "c1": step_c1, "c1c": step_c1c, "c2": step_c2, "b2": step_b2, "b2c": step_b2c, "c5": step_c5, "c5c": step_c5c, "c5p": step_c5p, "c5v": step_c5v, "c4": step_c4, "c4c": step_c4c, "c4p": step_c4p,
         "c3": step_c3, "c3c": step_c3c}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--quick", action="store_true", help="short run to check the pipeline")
    parser.add_argument("--skip-build", action="store_true", help="reuse the current Release build")
    parser.add_argument("--allow-battery", action="store_true", help="measure even on battery (not a result)")
    parser.add_argument("--allow-busy", action="store_true", help="measure even if the machine is busy (not a result)")
    parser.add_argument("--steps", default=",".join(STEPS), help="comma-separated steps to run (default: all)")
    args = parser.parse_args()

    info = sysinfo.collect(str(ROOT))
    print(json.dumps(info, indent=2))
    if info["on_ac_power"] is False and not args.allow_battery:
        print("On battery: plug the laptop in, or pass --allow-battery (numbers would not be results).")
        return 2

    load = info["cpu_load_before_percent"]
    if load is not None and load > MAX_IDLE_LOAD and not args.allow_busy:
        print(f"Machine busy ({load:.0f}% CPU): close other heavy programs, or pass --allow-busy "
              "(numbers would not be results).")
        return 2

    if not args.skip_build:
        build_and_test()

    busy = load is not None and load > MAX_IDLE_LOAD
    valid = not args.quick and info["on_ac_power"] is not False and not busy
    ok = True
    for step in args.steps.split(","):
        ok = STEPS[step.strip()](info, args.quick, valid) and ok
    print("ALL CHECKS PASSED" if ok else "SOME CHECKS FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
