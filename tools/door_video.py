"""Video of step 6: the same two groups at the same door, once per method, side by side.

Draws the positions written by `throng --scene-report --positions-csv`: no window, and nothing here is timed.
Needs ffmpeg in the PATH.
"""

from __future__ import annotations

import csv
import shutil
import subprocess
from collections import defaultdict
from collections.abc import Iterable, Iterator
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

TICKS_PER_SECOND = 60
FPS = 30
RADIUS = 0.25  # m, kAgentRadius
DEEP = 0.05  # m; the overlap depth allowed at p99 by the criteria of step 6
# The scene, in meters (sim/avoid/scene.h): two rooms of 20 x 20 m, a wall with a door 2 m wide.
WIDTH, HEIGHT = 43.0, 22.0
WALL_X, DOOR_LOW, DOOR_HIGH = 21.0, 10.0, 12.0

PIXELS_PER_METER = 22  # even panel sizes, as the video format wants
OVERSAMPLE = 2
TITLE, GAP, FOOTER = 58, 8, 40

BACKGROUND, FLOOR, WALL = (14, 16, 20), (24, 26, 30), (70, 76, 92)
TEXT, DIM = (236, 238, 242), (160, 166, 180)
EAST, WEST, OVERLAP = (240, 180, 60), (80, 170, 250), (255, 70, 90)

Frame = tuple[np.ndarray, np.ndarray]  # positions (n, 2), directions (n)


def read_positions(path: Path) -> dict[int, Frame]:
    rows: dict[int, list[tuple[float, float, float]]] = defaultdict(list)
    with path.open(newline="") as f:
        for r in csv.DictReader(f):
            rows[int(r["tick"])].append((float(r["x_m"]), float(r["y_m"]), float(r["direction"])))
    return {t: (np.array(v)[:, :2], np.array(v)[:, 2]) for t, v in rows.items()}


def overlapping(p: np.ndarray) -> np.ndarray:
    """Which agents overlap another one by more than DEEP."""
    apart = np.linalg.norm(p[:, None] - p[None, :], axis=2)
    np.fill_diagonal(apart, np.inf)
    return apart.min(axis=1) < 2 * RADIUS - DEEP


def font(size: int, bold: bool = False) -> ImageFont.ImageFont:
    for name in (("segoeuib.ttf", "DejaVuSans-Bold.ttf") if bold else ("segoeui.ttf", "DejaVuSans.ttf")):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


def draw_scene(frame: Frame | None) -> Image.Image:
    k = PIXELS_PER_METER * OVERSAMPLE
    img = Image.new("RGB", (round(WIDTH * k), round(HEIGHT * k)), FLOOR)
    d = ImageDraw.Draw(img)

    def box(x0: float, y0: float, x1: float, y1: float) -> None:
        d.rectangle([x0 * k, y0 * k, x1 * k - 1, y1 * k - 1], fill=WALL)

    box(0, 0, WIDTH, 1), box(0, HEIGHT - 1, WIDTH, HEIGHT), box(0, 0, 1, HEIGHT), box(WIDTH - 1, 0, WIDTH, HEIGHT)
    box(WALL_X, 0, WALL_X + 1, DOOR_LOW), box(WALL_X, DOOR_HIGH, WALL_X + 1, HEIGHT)
    if frame is not None:
        p, direction = frame
        for (x, y), way, bad in zip(p, direction, overlapping(p)):
            color = OVERLAP if bad else EAST if way > 0 else WEST
            d.ellipse([(x - RADIUS) * k, (y - RADIUS) * k, (x + RADIUS) * k, (y + RADIUS) * k], fill=color)
    return img.resize((img.width // OVERSAMPLE, img.height // OVERSAMPLE), Image.Resampling.LANCZOS)


def encode(frames: Iterable[Image.Image], out: Path, crf: int = 30) -> None:
    """Writes images of one size as an H.264 video at FPS."""
    if shutil.which("ffmpeg") is None:
        raise RuntimeError("ffmpeg not found in the PATH")
    out.parent.mkdir(parents=True, exist_ok=True)
    encoder = None
    for img in frames:
        if encoder is None:
            encoder = subprocess.Popen(
                ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{img.width}x{img.height}",
                 "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "slow", "-crf", str(crf), "-pix_fmt", "yuv420p",
                 "-movflags", "+faststart", str(out)], stdin=subprocess.PIPE)
        assert encoder.stdin is not None
        encoder.stdin.write(img.tobytes())
    if encoder is None or encoder.stdin is None:
        raise RuntimeError("no frame to encode")
    encoder.stdin.close()
    if encoder.wait() != 0:
        raise RuntimeError("ffmpeg failed")


def door_frames(panels: list[tuple[str, Path]], agents: int, seconds: int, every: int) -> Iterator[Image.Image]:
    """One image every `every` ticks. Panels (title, positions file), two per row."""
    data = [(title, read_positions(path)) for title, path in panels]
    pw, ph = round(WIDTH * PIXELS_PER_METER), round(HEIGHT * PIXELS_PER_METER)
    rows = (len(data) + 1) // 2
    size = (2 * pw + 3 * GAP, rows * (ph + TITLE) + GAP + FOOTER)
    speed = every * FPS / TICKS_PER_SECOND
    big, small = font(26, bold=True), font(21)
    for tick in range(0, seconds * TICKS_PER_SECOND + 1, every):
        img = Image.new("RGB", size, BACKGROUND)
        d = ImageDraw.Draw(img)
        for n, (title, frames) in enumerate(data):
            x, y = GAP + (n % 2) * (pw + GAP), GAP + (n // 2) * (ph + TITLE)
            frame = frames.get(tick)
            arrived = agents - (len(frame[0]) if frame else 0)
            d.text((x + 4, y + 8), title, font=big, fill=TEXT)
            d.text((x + pw - 4, y + 12), f"{arrived} of {agents} arrived", font=small, fill=TEXT, anchor="ra")
            img.paste(draw_scene(frame), (x, y + TITLE - GAP))
        foot = size[1] - FOOTER + 6
        d.text((GAP + 4, foot), f"{tick / TICKS_PER_SECOND:.0f} s, shown {speed:g} times faster", font=small, fill=TEXT)
        d.text((size[0] - GAP - 4, foot), "red: overlaps another agent by more than 5 cm", font=small, fill=OVERLAP, anchor="ra")
        yield img


def write_video(panels: list[tuple[str, Path]], agents: int, seconds: int, every: int, out: Path,
                still: Path | None = None, still_at: float = 0.5) -> None:
    """`still`: also save the frame at that share of the video."""
    last = seconds * TICKS_PER_SECOND // every

    def frames() -> Iterator[Image.Image]:
        for i, img in enumerate(door_frames(panels, agents, seconds, every)):
            if still is not None and i == round(still_at * last):
                still.parent.mkdir(parents=True, exist_ok=True)
                img.save(still, optimize=True)
            yield img

    encode(frames(), out)
