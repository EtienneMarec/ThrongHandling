"""Figures. Static PNGs on a light background.

Colors follow the entity, never its rank: each implementation keeps the same categorical
slot in every figure. Palette: validated default categorical slots (light mode).
"""

from __future__ import annotations

from pathlib import Path

import numpy as np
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
    # The same crowd on the graphics card
    "1 thread": "#f2a600",
    "6 threads": "#6a4ce2",
    "laptop card": "#257de0",
    "integrated chip": "#f47230",
    # The same crowd in Mass Entity
    "no engine": "#6a4ce2",
    "Mass, sorted grid": "#f47230",
    "positions copied": "#00b894",
    "Mass, hash grid": "#257de0",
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
    lift: dict[str, float] | None = None,
) -> None:
    """p99 tick time against agent count, one line per implementation, in its fixed SERIES color.

    `lift` moves a name up by some points, where it would hide another line.
    """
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
        ax.annotate(impl, (n[-1], p99[-1]), xytext=(8, (lift or {}).get(impl, 0)), textcoords="offset points", color=TEXT_PRIMARY,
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
    ideal_label_t = min(top_t, top_v * 1.16 / ideal_per_thread)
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
        above = y > float(np.interp(x, t, v))  # on the side of the point away from the curve
        ax.annotate(f"{value}: {name}", (x, y), xytext=(0, 10 if above else -10), textcoords="offset points", ha="center",
                    va="bottom" if above else "top",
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


def agents_in_budget(rows: list[tuple[str, float | None, float | None]], title: str, subtitle: str, out: Path) -> None:
    """Agents that fit in the budget, one row per version: (name, on 1 thread, on 6 threads), None if not measured.

    Dots, not bars: on a log scale the length of a bar means nothing.
    """
    one, six = PATH_SERIES["A*"], PATH_SERIES["HPA*"]  # the first two slots, validated together
    fig, ax = plt.subplots(figsize=(9, 1.6 + 0.5 * len(rows)), dpi=150)
    ax.set_xscale("log")
    ax.xaxis.grid(True, which="major", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right", "left"):
        ax.spines[side].set_visible(False)
    ax.spines["bottom"].set_color(REFERENCE)
    ax.tick_params(colors=TEXT_SECONDARY, labelsize=9, length=0)
    ax.minorticks_off()
    ax.xaxis.set_major_formatter(FuncFormatter(_agents_label))
    for y, (_, a, b) in enumerate(rows):
        if a and b:
            ax.plot([a, b], [y, y], color=GRID, linewidth=2, zorder=1, solid_capstyle="round")
        for value, color, dx, align in ((a, one, -9 if b else 9, "right" if b else "left"), (b, six, 9, "left")):
            if value:
                ax.plot([value], [y], marker="o", markersize=9, color=color, markeredgecolor="white", markeredgewidth=1.5, zorder=2)
                ax.annotate(f"{value:,.0f}" if value < 10_000 else _agents_value(value), (value, y), xytext=(dx, 0), textcoords="offset points", ha=align, va="center",
                            color=TEXT_PRIMARY, fontsize=9)
    ax.set_yticks(range(len(rows)), [name for name, _, _ in rows])
    for label in ax.get_yticklabels():
        label.set_color(TEXT_PRIMARY)
    ax.set_ylim(len(rows) - 0.5, -0.5)
    values = [v for _, a, b in rows for v in (a, b) if v]
    ax.set_xlim(min(values) / 1.6, max(values) * 2)
    ax.set_xlabel("agents with p99 tick time ≤ 4 ms (log scale)", color=TEXT_SECONDARY, fontsize=10)
    handles = [plt.Line2D([], [], linestyle="none", marker="o", markersize=8, color=c, label=t)
               for c, t in ((one, "1 thread"), (six, "6 threads"))]
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9, x=0)
    ax.legend(handles=handles, loc="upper right", frameon=False, fontsize=9, labelcolor=TEXT_PRIMARY)
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def world_ticks(rows: list[tuple[str, float, float, float]], budget_us: float, title: str, subtitle: str, out: Path) -> None:
    """One row per world: median, p99 and longest tick on the same line, light to dark, against the budget."""
    shades = (("median", "#9cc3f0"), ("p99", "#257de0"), ("longest", "#0b2f5c"))
    fig, ax = plt.subplots(figsize=(9, 1.9 + 0.5 * len(rows)), dpi=150)
    ax.xaxis.grid(True, which="major", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right", "left"):
        ax.spines[side].set_visible(False)
    ax.spines["bottom"].set_color(REFERENCE)
    ax.tick_params(colors=TEXT_SECONDARY, labelsize=9, length=0)
    ax.axvline(budget_us / 1000, color=REFERENCE, linewidth=1.2, linestyle=(0, (4, 3)))
    ax.text(budget_us / 1000 - 0.05, -0.62, f"budget {budget_us / 1000:g} ms", color=TEXT_SECONDARY, fontsize=9, ha="right", va="center")
    for y, (_, *times) in enumerate(rows):
        ax.plot([times[0] / 1000, times[-1] / 1000], [y, y], color=GRID, linewidth=2, zorder=1)
        for value, (_, shade) in zip(times, shades):
            ax.plot([value / 1000], [y], marker="o", markersize=9, color=shade, markeredgecolor="white", markeredgewidth=1.5, zorder=2)
            ax.annotate(f"{value / 1000:.2f}", (value / 1000, y), xytext=(0, 9), textcoords="offset points", ha="center", color=TEXT_PRIMARY, fontsize=8)
    ax.set_yticks(range(len(rows)), [row[0] for row in rows])
    for label in ax.get_yticklabels():
        label.set_color(TEXT_PRIMARY)
    ax.set_ylim(len(rows) - 0.5, -0.9)
    ax.set_xlim(0, None)
    ax.set_xlabel("time of a tick (ms)", color=TEXT_SECONDARY, fontsize=10)
    handles = [plt.Line2D([], [], linestyle="none", marker="o", markersize=8, color=shade, label=name) for name, shade in shades]
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    fig.text(0.02, 0.86, subtitle, ha="left", color=TEXT_SECONDARY, fontsize=9)
    fig.legend(handles=handles, loc="upper right", bbox_to_anchor=(0.99, 0.99), frameon=False, fontsize=9, labelcolor=TEXT_PRIMARY, ncols=3)
    fig.tight_layout(rect=(0, 0, 1, 0.92))
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def rumor_curves(series: dict[str, tuple[np.ndarray, np.ndarray]], title: str, subtitle: str, out: Path) -> None:
    """Track B4: people who know against the hours since the event, one line per setting, named at its right end."""
    fig, ax = plt.subplots(figsize=(8.6, 5), dpi=150)
    colors = ("#257de0", "#f47230", "#00b894", "#f2a600", "#6a4ce2")
    ends = []
    for color, (name, (hours, known)) in zip(colors, series.items()):
        ax.plot(hours, known, color=color, linewidth=2)
        ends.append([known[-1], known[-1], name, color])
    top = max(e[0] for e in ends)
    ends.sort(key=lambda e: e[0])
    for below, above in zip(ends, ends[1:]):  # names never overlap
        above[1] = max(above[1], below[1] + 0.05 * top)
    for value, y, name, color in ends:
        ax.annotate(f"{name}: {value:.0f}", (hours[-1], value), xytext=(hours[-1] * 1.02, y), textcoords="data", color=TEXT_PRIMARY, fontsize=9, va="center")
    ax.grid(True, axis="y", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(REFERENCE)
    ax.tick_params(colors=TEXT_SECONDARY, labelsize=9)
    ax.set_xlim(0, hours[-1])
    ax.set_xticks(range(0, int(hours[-1]) + 1, 6))
    ax.set_ylim(0, None)
    ax.set_xlabel("Hours since the event", color=TEXT_SECONDARY, fontsize=10)
    ax.set_ylabel("People who know", color=TEXT_SECONDARY, fontsize=10)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    ax.set_title(subtitle, loc="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout()
    fig.subplots_adjust(right=0.68)
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def village_prices(prices: dict[str, np.ndarray], title: str, subtitle: str, out: Path) -> None:
    """Track B5: one panel per good, [village, day]; every village in gray, their mean on top."""
    fig, axes = plt.subplots(2, 3, figsize=(9, 5.2), dpi=150, sharex=True)
    for ax, (good, table) in zip(axes.flat, prices.items()):
        days = np.arange(1, table.shape[1] + 1)
        for village in table:
            ax.plot(days, village, color="#c4c4c4", linewidth=0.8)
        ax.plot(days, table.mean(axis=0), color="#257de0", linewidth=2)
        ax.set_title(good, loc="left", color=TEXT_PRIMARY, fontsize=10)
        ax.grid(True, axis="y", color=GRID, linewidth=0.8)
        ax.set_axisbelow(True)
        for side in ("top", "right"):
            ax.spines[side].set_visible(False)
        for side in ("left", "bottom"):
            ax.spines[side].set_color(REFERENCE)
        ax.tick_params(colors=TEXT_SECONDARY, labelsize=8)
        ax.yaxis.set_major_formatter(FuncFormatter(lambda v, _pos: f"{v:,.0f}"))
        ax.set_xlim(1, table.shape[1])
        ax.set_ylim(0, None)
    for ax in axes[1]:
        ax.set_xlabel("Day", color=TEXT_SECONDARY, fontsize=9)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    fig.text(0.02, 0.92, subtitle, ha="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout(rect=(0, 0, 1, 0.93))
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def sense_curves(rows: list[dict], title: str, subtitle: str, out: Path) -> None:
    """Track B2: reaction time (top) and share never noticed (bottom) against the budget of rays, near the player and elsewhere."""
    orders = {"deadline": ("most urgent first", "#257de0"), "nearest": ("nearest to the player first", "#f47230"), "by id": ("order of the numbers", "#00b894")}
    fig, axes = plt.subplots(2, 2, figsize=(9, 5.6), dpi=150, sharex=True, sharey="row")
    for col, (where, name) in enumerate((("near", "Within 40 m of the player"), ("far", "Elsewhere"))):
        for row, (key, scale) in enumerate(((f"{where}_s", 1.0), (f"{where}_missed", 100.0))):
            ax = axes[row][col]
            for order, (label, color) in orders.items():
                mine = sorted((r for r in rows if r["order"] == order), key=lambda r: r["budget"])
                values = np.array([r[key] * scale for r in mine], dtype=float)
                if row == 0 and (values > 5).any():  # far above the others: said in words, not drawn
                    beyond = [r["budget"] for r, v in zip(mine, values) if v > 5]
                    ax.text(0.98, 0.42, f"{label}: {values[values > 5].min():.0f} to {values.max():.0f} s\nup to {max(beyond):,} rays, not drawn", transform=ax.transAxes, ha="right",
                            color=TEXT_SECONDARY, fontsize=8)
                    values[values > 5] = np.nan
                ax.plot([r["budget"] for r in mine], values, color=color, linewidth=2, marker="o", markersize=5, label=label, clip_on=False, zorder=3)
            ax.set_xscale("log")
            ax.set_xticks(sorted({r["budget"] for r in rows}))
            ax.xaxis.set_major_formatter(FuncFormatter(lambda v, _pos: f"{v:,.0f}"))
            ax.minorticks_off()
            ax.set_ylim(0, None)
            ax.grid(True, axis="y", color=GRID, linewidth=0.8)
            ax.set_axisbelow(True)
            for side in ("top", "right"):
                ax.spines[side].set_visible(False)
            for side in ("left", "bottom"):
                ax.spines[side].set_color(REFERENCE)
            ax.tick_params(colors=TEXT_SECONDARY, labelsize=8)
        axes[0][col].set_title(name, loc="left", color=TEXT_PRIMARY, fontsize=10)
        axes[1][col].set_xlabel("Rays allowed per tick", color=TEXT_SECONDARY, fontsize=9)
    axes[0][0].set_ylabel("Time to notice, p95 (s)", color=TEXT_SECONDARY, fontsize=9)
    axes[1][0].set_ylabel("Never noticed (%)", color=TEXT_SECONDARY, fontsize=9)
    axes[0][1].legend(frameon=False, fontsize=8, labelcolor=TEXT_PRIMARY)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    fig.text(0.02, 0.92, subtitle, ha="left", color=TEXT_SECONDARY, fontsize=9)
    fig.tight_layout(rect=(0, 0, 1, 0.93))
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)


def stroll_maps(maps: dict[str, np.ndarray], names: dict[str, str], title: str, subtitle: str, out: Path) -> None:
    """Track C5: one map per version, the same scale for all: the share of the people in each square, white to blue."""
    cmap = matplotlib.colors.LinearSegmentedColormap.from_list("presence", ["#ffffff", "#257de0", "#0b2f5c"])
    top = float(np.percentile(maps["astar"], 99.5))
    fig, axes = plt.subplots(3, 3, figsize=(9, 10.6), dpi=150)
    for ax, (name, table) in zip(axes.flat, maps.items()):
        ax.imshow(table, cmap=cmap, vmin=0, vmax=top, interpolation="nearest")
        ax.set_title(name, loc="left", color=TEXT_PRIMARY, fontsize=10, pad=16)
        ax.text(0, 1.015, names[name], transform=ax.transAxes, color=TEXT_SECONDARY, fontsize=8)
        ax.set_xticks([])
        ax.set_yticks([])
        for spine in ax.spines.values():
            spine.set_color(GRID)
    fig.suptitle(title, x=0.02, ha="left", color=TEXT_PRIMARY, fontsize=12, fontweight="bold")
    fig.text(0.02, 0.95, subtitle, ha="left", color=TEXT_SECONDARY, fontsize=9)
    fig.subplots_adjust(left=0.02, right=0.98, top=0.88, bottom=0.02, wspace=0.06, hspace=0.2)
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out)
    plt.close(fig)
