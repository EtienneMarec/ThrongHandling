"""Video of track B1: a day in the village, 24 hours in 40 seconds.

Draws what `throng --village-report --frames-bin` wrote: no window, and nothing here is timed. Needs ffmpeg in the PATH.
"""

from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from city_video import SIZE, VIEW
from door_video import BACKGROUND, DIM, TEXT, font

TICKS_PER_DAY = 24 * 60 * 120
OVERSAMPLE = 2
THERE = 256  # added to the action of those who have arrived
STREET, WALL = (20, 22, 26), (74, 80, 96)
FLOORS = {1: (24, 36, 30), 2: (30, 32, 44), 3: (38, 34, 32), 4: (44, 32, 38)}  # by role: square, home, workshop, tavern
SWATCHES = {2: ("homes", (58, 62, 92)), 3: ("work", (84, 70, 58)), 4: ("taverns", (108, 58, 72)), 1: ("squares", (44, 84, 58))}  # brighter
# Few hues, told apart by everyone; the rest is gray, and washing, which is rare, is drawn larger.
# (name, action, color, radius in pixels of the final image). Actions: sim/village/mind.h.
WALKING = ("walking", None, (176, 182, 196), 1.1)
DOING = [("asleep", 1, (98, 104, 124), 1.1), ("at work", 2, (51, 140, 237), 1.1), ("eating", 3, (231, 102, 36), 1.5),
         ("with others", 4, (0, 168, 136), 1.3), ("washing", 5, (255, 255, 255), 2.4)]


@dataclass
class Day:
    cells: np.ndarray  # (height, width): role, + 128 on walls
    side: float  # m
    frames: np.ndarray  # (frames, people, 3) of uint16


def read_day(path: Path) -> Day:
    people, width, height = (int(v) for v in np.fromfile(path, dtype="<u4", count=3))
    cell = float(np.fromfile(path, dtype="<f4", count=1, offset=12)[0])
    cells = np.fromfile(path, dtype=np.uint8, count=width * height, offset=16).reshape(height, width)
    frames = np.memmap(path, dtype="<u2", mode="r", offset=16 + width * height)
    return Day(cells, width * cell, frames.reshape(-1, people, 3))


def background(day: Day) -> np.ndarray:
    n = VIEW * OVERSAMPLE
    at = np.clip((np.arange(n) + 0.5) / n * day.cells.shape[0], 0, day.cells.shape[0] - 1).astype(int)
    colors = np.zeros((256, 3), np.uint8)
    colors[:] = STREET
    for role, color in FLOORS.items():
        colors[role] = color
    colors[128:] = WALL
    return colors[day.cells[np.ix_(at, at)]]


def groups(frame: np.ndarray) -> list[tuple[str, tuple[int, int, int], float, np.ndarray]]:
    """Name, color, size and members of each group, in drawing order."""
    state = frame[:, 2]
    out = [(name, color, r, state == action + THERE) for name, action, color, r in DOING]
    name, _, color, r = WALKING
    return [*out[:2], (name, color, r, state < THERE), *out[2:]]


def draw_map(day: Day, canvas: np.ndarray, frame: np.ndarray) -> Image.Image:
    canvas = canvas.copy()
    n = canvas.shape[0]
    p = (frame[:, :2].astype(np.float32) * (n / 65535.0)).astype(int)
    for _, color, r, members in groups(frame):
        r *= OVERSAMPLE
        reach = int(np.ceil(r))
        oy, ox = np.mgrid[-reach:reach + 1, -reach:reach + 1]
        disk = ox**2 + oy**2 <= r * r
        x, y = (p[members, 0, None] + ox[disk]).ravel(), (p[members, 1, None] + oy[disk]).ravel()
        canvas[np.clip(y, 0, n - 1), np.clip(x, 0, n - 1)] = color
    return Image.fromarray(canvas).resize((VIEW, VIEW), Image.Resampling.BOX)


def timeline(day: Day, box: tuple[int, int, int, int]) -> Image.Image:
    """What everyone does through the day, stacked; one column per pixel."""
    width, height = box[2] - box[0], box[3] - box[1]
    out = np.zeros((height, width, 3), np.uint8)
    out[:] = BACKGROUND
    people = day.frames.shape[1]
    for x in range(width):
        below = 0
        for _, color, _, members in groups(day.frames[x * len(day.frames) // width]):
            above = below + int(members.sum())
            out[height - round(above * height / people):height - round(below * height / people), x] = color
            below = above
    return Image.fromarray(out)


def day_frames(day: Day, title: str) -> Iterator[Image.Image]:
    canvas = background(day)
    people = day.frames.shape[1]
    bold, big, text, small = font(30, bold=True), font(72, bold=True), font(22), font(18)
    left = SIZE[0] - VIEW
    chart = (32, 520, left - 32, 640)
    stacked = timeline(day, chart)
    for i, frame in enumerate(day.frames):
        img = Image.new("RGB", SIZE, BACKGROUND)
        img.paste(draw_map(day, canvas, frame), (left, 0))
        d = ImageDraw.Draw(img)
        minute = (360 + i * 1440 // len(day.frames)) % 1440
        d.text((32, 26), title, font=bold, fill=TEXT)
        d.text((32, 66), f"{people:,} people decide their own day", font=text, fill=TEXT)
        d.text((32, 100), f"{minute // 60:02}:{minute % 60 // 10 * 10:02}", font=big, fill=TEXT)
        listed = {name: (color, int(members.sum())) for name, color, _, members in groups(frame)}
        for k, name in enumerate(("asleep", "at work", "eating", "with others", "washing", "walking")):
            color, how_many = listed[name]
            y = 212 + 44 * k
            d.ellipse([34, y + 7, 50, y + 23], fill=color)
            d.text((64, y), name, font=text, fill=TEXT)
            d.text((300, y), f"{how_many:,}", font=text, fill=TEXT, anchor="ra")
            d.rectangle([316, y + 9, 316 + round(180 * how_many / people), y + 21], fill=color)
        d.text((32, 490), "The whole day", font=small, fill=DIM)
        img.paste(stacked, chart[:2])
        x = chart[0] + i * (chart[2] - chart[0]) // len(day.frames)
        d.line([x, chart[1] - 5, x, chart[3] + 5], fill=TEXT, width=2)
        for hour in (6, 12, 18, 24, 30):
            at = chart[0] + (hour - 6) * (chart[2] - chart[0]) // 24
            d.text((at, chart[3] + 8), f"{hour % 24}:00", font=small, fill=DIM, anchor="la" if hour == 6 else "ra" if hour == 30 else "ma")
        at = 32
        for name, color in SWATCHES.values():
            d.rectangle([at, 693, at + 14, 707], fill=color)
            d.text((at + 22, 686), name, font=small, fill=DIM)
            at += 44 + round(d.textlength(name, font=small))
        d.text((left - 32, 686), "24 h in 40 s", font=small, fill=DIM, anchor="ra")
        yield img
