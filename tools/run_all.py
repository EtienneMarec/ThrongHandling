"""Rebuilds, tests, measures and plots everything: the one command of the project.

    python tools/run_all.py            full run (Release, AC power required)
    python tools/run_all.py --quick    short run to check the pipeline; its numbers are not results

Outputs:
    results/raw/                       per-tick CSVs (not versioned)
    results/<experiment>/              summary CSV, determinism report, machine info (versioned)
    results/figures/                   PNG figures (versioned)
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import plot
import stats
import sysinfo

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "vs2022"
EXE = BUILD / "bin" / "Release" / ("throng.exe" if sys.platform == "win32" else "throng")
RESULTS = ROOT / "results"
RAW = RESULTS / "raw"
FIGURES = RESULTS / "figures"

BUDGET_US = 4000.0  # AI budget per tick, see README
MAX_IDLE_LOAD = 10.0  # whole-machine CPU load (%) above which the machine is too busy to measure


def run(cmd: list[str], **kw) -> subprocess.CompletedProcess:
    print("$", " ".join(str(c) for c in cmd), flush=True)
    return subprocess.run([str(c) for c in cmd], check=True, cwd=ROOT, **kw)


AFFINITY = sysinfo.performance_cpu_mask()


def headless(*args: str | int) -> tuple[int, str]:
    """Runs the bench pinned to the performance cores (see sysinfo.performance_cpu_mask)."""
    cmd = [str(c) for c in (EXE, "--headless", *args)]
    print("$", " ".join(cmd), flush=True)
    proc = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, text=True)
    if AFFINITY is not None and sys.platform == "win32":
        # Set right after start: the scenario build and the warm-up ticks come before any timed tick.
        import ctypes

        handle = ctypes.windll.kernel32.OpenProcess(0x0200 | 0x0400, False, proc.pid)  # SET_INFORMATION | QUERY
        ok = handle and ctypes.windll.kernel32.SetProcessAffinityMask(handle, ctypes.c_size_t(AFFINITY))
        if handle:
            ctypes.windll.kernel32.CloseHandle(handle)
        if not ok:
            proc.kill()
            raise RuntimeError("could not pin the bench to the performance cores")
    out, _ = proc.communicate()
    return proc.returncode, out.strip()


def bench(*args: str | int) -> str:
    code, out = headless(*args)
    print("  ", out, flush=True)
    if code != 0:
        raise RuntimeError(f"bench failed with exit code {code}")
    return out


def build_and_test() -> None:
    run(["cmake", "--preset", "vs2022"])
    run(["cmake", "--build", "--preset", "release", "--", "-m", "-v:minimal"])
    run(["ctest", "--preset", "release"])


# --------------------------------------------------------------------------------------------
# Step 0: bench pipeline on the drift placeholder.
# --------------------------------------------------------------------------------------------


def step0_determinism(raw: Path) -> list[dict]:
    """Same seed twice -> same fingerprint at every tick; another seed -> a different state."""
    checks = []
    common = ["--impl", "drift", "--agents", 20000, "--warmup", 0, "--ticks", 1000, "--hash-every", 1]
    a, b, c = raw / "det_seed1_a.csv", raw / "det_seed1_b.csv", raw / "det_seed2.csv"
    bench(*common, "--seed", 1, "--ticks-csv", a)
    bench(*common, "--seed", 1, "--ticks-csv", b)
    bench(*common, "--seed", 2, "--ticks-csv", c)
    _, fa = stats.read_tick_csv(a)
    _, fb = stats.read_tick_csv(b)
    _, fc = stats.read_tick_csv(c)
    checks.append({
        "check": "drift, 20000 agents, seed 1 run twice: fingerprint equal at every tick (1000 ticks)",
        "passed": fa == fb and all(fa),
        "detail": f"final {fa[-1]} / {fb[-1]}",
    })
    checks.append({
        "check": "drift, 20000 agents, seed 1 vs seed 2: final fingerprints differ",
        "passed": fa[-1] != fc[-1],
        "detail": f"final {fa[-1]} / {fc[-1]}",
    })
    _, out = headless("--impl", "drift", "--compare-with", "drift", "--agents", 20000, "--warmup", 0, "--ticks", 1000)
    checks.append({
        "check": "compare mode, drift vs drift, every tick, field by field",
        "passed": out.startswith("IDENTICAL"),
        "detail": out,
    })
    return checks


def step0_sweep(raw: Path, quick: bool) -> list[dict]:
    agents = [1000, 16000, 256000] if quick else [1000, 4000, 16000, 64000, 256000, 1024000, 4096000]
    runs = 2 if quick else 5
    ticks, warmup = (200, 60) if quick else (600, 120)

    # Interleave: every run goes through all agent counts, in a rotated order, so that slow drift
    # of the machine (heat, background work) spreads over all points instead of hitting one.
    for r in range(runs):
        order = agents[r % len(agents):] + agents[: r % len(agents)]
        for n in order:
            bench("--impl", "drift", "--agents", n, "--seed", 1, "--warmup", warmup, "--ticks", ticks,
                  "--ticks-csv", raw / f"drift_n{n}_r{r}.csv", "--summary-csv", raw / "runs.csv",
                  "--label", f"run{r}")

    per_run = list(csv.DictReader((raw / "runs.csv").open(newline="")))
    rows = []
    for n in agents:
        pooled: list[int] = []
        for r in range(runs):
            ns, _ = stats.read_tick_csv(raw / f"drift_n{n}_r{r}.csv")
            pooled += ns
        s = stats.tick_stats(pooled)
        mine = [row for row in per_run if int(row["agents"]) == n]
        medians = [float(row["median_us"]) for row in mine]
        fps = {row["final_fingerprint"] for row in mine}
        rows.append({
            "impl": "drift",
            "agents": n,
            "runs": runs,
            "ticks_per_run": ticks,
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


def write_csv(path: Path, rows: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def step0(info: dict, quick: bool, valid: bool) -> bool:
    raw = RAW / "step0"
    shutil.rmtree(raw, ignore_errors=True)
    raw.mkdir(parents=True)
    out_dir = RESULTS / "step0"
    out_dir.mkdir(parents=True, exist_ok=True)

    checks = step0_determinism(raw)
    rows = step0_sweep(raw, quick)
    checks.append({
        "check": "sweep: same final fingerprint in every run of each agent count",
        "passed": all(r["final_fingerprint"] != "MISMATCH" for r in rows),
        "detail": f"{len(rows)} agent counts",
    })

    largest, crossing = stats.budget_crossing([(r["agents"], r["p99_us"]) for r in rows], BUDGET_US)
    write_csv(out_dir / "summary.csv", rows)
    (out_dir / "machine.json").write_text(json.dumps(info, indent=2) + "\n")

    lines = ["# Step 0: bench pipeline (drift placeholder)", ""]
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
              "", "The drift placeholder does no AI work; it only validates the pipeline.", ""]
    (out_dir / "report.md").write_text("\n".join(lines))

    plot.tick_time_vs_agents(
        rows, "drift", BUDGET_US,
        title="Step 0 · drift placeholder: tick time vs agents",
        subtitle=f"1 thread on a P-core · {rows[0]['runs']} runs × {rows[0]['ticks_per_run']} ticks per point · "
                 f"{short_cpu(info['cpu'])}" + ("" if valid else "\nNOT A RESULT: pipeline check (quick, battery or busy)"),
        out=FIGURES / "step0_drift.png",
    )
    return all(c["passed"] for c in checks)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--quick", action="store_true", help="short run to check the pipeline")
    parser.add_argument("--skip-build", action="store_true", help="reuse the current Release build")
    parser.add_argument("--allow-battery", action="store_true", help="measure even on battery (not a result)")
    parser.add_argument("--allow-busy", action="store_true", help="measure even if the machine is busy (not a result)")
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
    ok = step0(info, args.quick, valid)
    print("ALL CHECKS PASSED" if ok else "SOME CHECKS FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
