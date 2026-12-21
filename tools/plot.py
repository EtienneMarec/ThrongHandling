"""Figures. Static PNGs on a light background.

Colors follow the entity, never its rank: each implementation keeps the same categorical
slot in every figure. Palette: validated default categorical slots (light mode).
"""

from __future__ import annotations

from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.ticker import FuncFormatter  # noqa: E402

TEXT_PRIMARY = "#191919"
TEXT_SECONDARY = "#666666"
GRID = "#e6e6e6"
REFERENCE = "#8c8c8c"

# Fixed slot per implementation, in the order they appear in the project.
SERIES = {
    "drift": "#257de0",
    "naive": "#257de0",
    "grid": "#f47230",
    "soa": "#00b894",
    "simd": "#f2a600",
    "parallel": "#6a4ce2",
}
# Step 5 path methods: their own family, the first three slots (validated for any pair).
PATH_SERIES = {
    "A*": "#257de0",
    "HPA*": "#f47230",
    "flow field": "#00b894",
}
MEDIAN_DASH = (0, (5, 3))  # median drawn dashed in the series color, p99 solid: color stays the version's


def _agents_value(n: float) -> str:
    """Data label for a measured agent count: 3 significant digits ('333,684' -> '334k')."""
    return _agents_label(float(f"{n:.3g}"))


def _agents_label(n: float, _pos=None) -> str:
    if n >= 1_000_000:
        return f"{n / 1_000_000:g}M"
    if n >= 1_000:
        return f"{n / 1_000:g}k"
    return f"{n:g}"


def _ms_label(us: float, _pos=None) -> str:
    ms = us / 1000.0
    return f"{ms:g} ms" if ms >= 1 else f"{ms * 1000:g} µs"


def _style(ax) -> None:
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.grid(True, which="major", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(REFERENCE)
    ax.tick_params(colors=TEXT_SECONDARY, labelsize=9)
    ax.minorticks_off()
    ax.xaxis.set_major_formatter(FuncFormatter(_agents_label))
    ax.yaxis.set_major_formatter(FuncFormatter(_ms_label))


def tick_time_vs_agents(
    rows: list[dict],
    impl: str,
    budget_us: float,
    title: str,
    subtitle: str,
    out: Path,
) -> None:
    """Median and p99 tick time against agent count for one implementation."""
    rows = sorted(rows, key=lambda r: r["agents"])
    n = [r["agents"] for r in rows]
    med = [r["median_us"] for r in rows]
    p99 = [r["p99_us"] for r in rows]

    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    _style(ax)
    ax.axhline(budget_us, color=REFERENCE, linewidth=1.2, linestyle=(0, (4, 3)))
    ax.text(n[0], budget_us * 1.08, f"budget {budget_us / 1000:g} ms", color=TEXT_SECONDARY, fontsize=9)

    color = SERIES.get(impl, "#257de0")
    ax.plot(n, p99, color=color, linewidth=2, marker="o", markersize=6, markeredgecolor="white", markeredgewidth=1.5)
    ax.plot(n, med, color=color, linewidth=1.6, linestyle=MEDIAN_DASH, marker="o", markersize=5,
            markeredgecolor="white", markeredgewidth=1.2)
    # Direct labels at the line ends instead of a legend.
    label_box = {"boxstyle": "square,pad=0.15", "facecolor": "white", "edgecolor": "none"}
    ax.annotate("p99", (n[-1], p99[-1]), xytext=(8, 4), textcoords="offset points", color=TEXT_PRIMARY, fontsize=9,
                bbox=label_box)
    ax.annotate("median", (n[-1], med[-1]), xytext=(8, -10), textcoords="offset points", color=TEXT_PRIMARY,
                fontsize=9, bbox=label_box)

    ax.set_xlabel("agents", color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel("simulation time per tick", color=TEXT_SECONDARY, fontsize=10)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def p99_vs_agents(
    series: dict[str, list[dict]],
    budget_us: float,
    title: str,
    subtitle: str,
    out: Path,
) -> None:
    """p99 tick time against agent count, one line per implementation, in its fixed SERIES color."""
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    _style(ax)
    first = min(r["agents"] for rows in series.values() for r in rows)
    ax.axhline(budget_us, color=REFERENCE, linewidth=1.2, linestyle=(0, (4, 3)))
    ax.text(first, budget_us * 1.08, f"budget {budget_us / 1000:g} ms", color=TEXT_SECONDARY, fontsize=9)

    label_box = {"boxstyle": "square,pad=0.15", "facecolor": "white", "edgecolor": "none"}
    for impl, rows in series.items():
        rows = sorted(rows, key=lambda r: r["agents"])
        n = [r["agents"] for r in rows]
        p99 = [r["p99_us"] for r in rows]
        color = SERIES.get(impl, "#257de0")
        ax.plot(n, p99, color=color, linewidth=2, marker="o", markersize=6, markeredgecolor="white",
                markeredgewidth=1.5)
        ax.annotate(impl, (n[-1], p99[-1]), xytext=(8, 0), textcoords="offset points", color=TEXT_PRIMARY,
                    fontsize=9, va="center", bbox=label_box)

    ax.set_xlabel("agents", color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel("p99 simulation time per tick", color=TEXT_SECONDARY, fontsize=10)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def ns_per_agent_vs_agents(series: dict[str, list[dict]], title: str, subtitle: str, out: Path) -> None:
    """Median tick time per agent against agent count: flat means the cost per agent does not depend on n."""
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    _style(ax)
    ax.set_yscale("linear")
    ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _p: f"{v:g} ns"))
    label_box = {"boxstyle": "square,pad=0.15", "facecolor": "white", "edgecolor": "none"}
    top = 0.0
    for impl, rows in series.items():
        rows = sorted(rows, key=lambda r: r["agents"])
        n = [r["agents"] for r in rows]
        ns = [float(r["ns_per_agent_median"]) for r in rows]
        top = max(top, *ns)
        ax.plot(n, ns, color=SERIES.get(impl, "#257de0"), linewidth=2, marker="o", markersize=6,
                markeredgecolor="white", markeredgewidth=1.5)
        ax.annotate(impl, (n[-1], ns[-1]), xytext=(8, 0), textcoords="offset points", color=TEXT_PRIMARY,
                    fontsize=9, va="center", bbox=label_box)
    ax.set_ylim(0, top * 1.1)
    ax.set_xlabel("agents", color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel("median time per agent per tick", color=TEXT_SECONDARY, fontsize=10)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def versus_threads(
    points: list[tuple[int, float]],
    extra: list[tuple[int, float, str]],
    ideal_per_thread: float,
    ylabel: str,
    yfmt: str,
    title: str,
    subtitle: str,
    out: Path,
) -> None:
    """One measure against thread count, with the ideal (1-thread value x threads) as a reference line.

    `extra` points (another placement of the threads) are drawn as hollow markers with their own label.
    """
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    ax.grid(True, which="major", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(REFERENCE)
    ax.tick_params(colors=TEXT_SECONDARY, labelsize=9)
    if yfmt == "agents":
        ax.yaxis.set_major_formatter(FuncFormatter(_agents_label))
    else:
        ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _p: f"{v:g}×"))

    t = [p[0] for p in points]
    v = [p[1] for p in points]
    top_t = max(t + [e[0] for e in extra])
    top_v = max(v + [e[1] for e in extra])
    ideal_t = [1, top_t]
    ideal_v = [ideal_per_thread * x for x in ideal_t]
    ax.plot(ideal_t, ideal_v, color=REFERENCE, linewidth=1.2, linestyle=(0, (4, 3)))
    label_box = {"boxstyle": "square,pad=0.15", "facecolor": "white", "edgecolor": "none"}
    # Label the ideal line where it is still inside the plot.
    ideal_label_t = min(top_t, top_v * 1.05 / ideal_per_thread)
    ax.annotate("ideal: 1 thread × threads", (ideal_label_t, ideal_per_thread * ideal_label_t), xytext=(8, -2),
                textcoords="offset points", ha="left", va="center", color=TEXT_SECONDARY, fontsize=9,
                bbox=label_box)

    color = SERIES["parallel"]
    ax.plot(t, v, color=color, linewidth=2, marker="o", markersize=6, markeredgecolor="white", markeredgewidth=1.5)
    for x, y in zip(t, v):
        text = _agents_value(y) if yfmt == "agents" else f"{y:.2f}×"
        ax.annotate(text, (x, y), xytext=(0, -14), textcoords="offset points", ha="center", color=TEXT_PRIMARY,
                    fontsize=8, bbox=label_box)
    for x, y, name in extra:
        ax.plot([x], [y], linestyle="none", marker="o", markersize=7, markerfacecolor="white", markeredgecolor=color,
                markeredgewidth=2)
        value = _agents_value(y) if yfmt == "agents" else f"{y:.2f}×"
        ax.annotate(f"{value}: {name}", (x, y), xytext=(0, -16), textcoords="offset points", ha="center",
                    color=TEXT_PRIMARY, fontsize=8, bbox=label_box)

    ax.set_xlim(0, top_t + 1)
    ax.set_ylim(0, top_v * 1.25)
    ax.set_xticks(sorted(set(t + [e[0] for e in extra])))
    ax.set_xlabel("threads", color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel(ylabel, color=TEXT_SECONDARY, fontsize=10)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9, wrap=True)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def lines(
    series: dict[str, list[tuple[float, float]]],
    colors: dict[str, str],
    xlabel: str,
    ylabel: str,
    xfmt,
    yfmt,
    title: str,
    subtitle: str,
    out: Path,
    note: str | None = None,
) -> None:
    """Log-log lines, one per series, named at their right end (no legend)."""
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    _style(ax)
    ax.xaxis.set_major_formatter(FuncFormatter(xfmt))
    ax.yaxis.set_major_formatter(FuncFormatter(yfmt))
    label_box = {"boxstyle": "square,pad=0.15", "facecolor": "white", "edgecolor": "none"}
    xs = sorted({x for pts in series.values() for x, _ in pts})
    ax.set_xticks(xs)
    for name, pts in series.items():
        pts = sorted(pts)
        x = [p[0] for p in pts]
        y = [p[1] for p in pts]
        ax.plot(x, y, color=colors.get(name, "#257de0"), linewidth=2, marker="o", markersize=6,
                markeredgecolor="white", markeredgewidth=1.5)
        ax.annotate(name, (x[-1], y[-1]), xytext=(8, 0), textcoords="offset points", color=TEXT_PRIMARY,
                    fontsize=9, va="center", bbox=label_box)
    ax.set_xlim(xs[0] / 1.3, xs[-1] * 1.9)
    ax.set_xlabel(xlabel, color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel(ylabel, color=TEXT_SECONDARY, fontsize=10)
    import textwrap

    if note:
        ax.text(0.0, -0.16, "\n".join(textwrap.wrap(note, 120)), transform=ax.transAxes, color=TEXT_SECONDARY,
                fontsize=8, va="top")
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    wrapped = "\n".join(line for part in subtitle.split("\n") for line in textwrap.wrap(part, 105))
    ax.set_title(wrapped, loc="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)
