"""The video of track C5: passers-by who search for no path, because they walk with a group or behind somebody.

Draws the positions written by `throng --stroll-report --frames-bin`: no window, and nothing here is timed. Needs ffmpeg in the PATH.
"""

from __future__ import annotations

from collections.abc import Iterator
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from city_video import FLOOR, OVERSAMPLE, SIZE, VIEW, WALL
from door_video import BACKGROUND, DIM, RADIUS, TEXT, font

ALONE, GROUP, BEHIND = (196, 202, 216), (240, 180, 60), (80, 170, 250)
HALF = 32.0  # m, half of the side of what is shown
NOBODY = 0x7FFF


def read(path: Path) -> tuple[np.ndarray, float, np.ndarray]:
    """The walls, the side of the city (m), and x, y, leader of everybody in every frame."""
    people, width, height = (int(v) for v in np.fromfile(path, dtype="<u4", count=3))
    cell = float(np.fromfile(path, dtype="<f4", count=1, offset=12)[0])
    walls = np.fromfile(path, dtype=np.uint8, count=width * height, offset=16).reshape(height, width) != 0
    return walls, width * cell, np.memmap(path, dtype="<u2", mode="r", offset=16 + width * height).reshape(-1, people, 3)


def busiest(p: np.ndarray, link: np.ndarray, side: float) -> np.ndarray:
    """Where the most people walk behind somebody or in a group, in one frame."""
    linked = p[(link & 0x7FFF) != NOBODY]
    n = int(side / HALF)
    count, xs, ys = np.histogram2d(linked[:, 0], linked[:, 1], bins=n, range=((0, side), (0, side)))
    x, y = np.unravel_index(np.argmax(count), count.shape)
    middle = np.array([(xs[x] + xs[x + 1]) / 2, (ys[y] + ys[y + 1]) / 2])
    return np.clip(middle, HALF, side - HALF)


def draw(walls: np.ndarray, side: float, p: np.ndarray, link: np.ndarray, low: np.ndarray) -> Image.Image:
    n = VIEW * OVERSAMPLE
    k = n / (2 * HALF)  # pixels per meter
    at = (np.arange(n) + 0.5) / k
    cx, cy = (np.clip((at + low[a]) * (walls.shape[0] / side), 0, walls.shape[0] - 1).astype(int) for a in (0, 1))
    img = Image.fromarray(np.where(walls[np.ix_(cy, cx)][..., None], np.uint8(WALL), np.uint8(FLOOR)))
    d = ImageDraw.Draw(img)
    q = (p - low) * k
    leader, member = link & 0x7FFF, (link & 0x8000) != 0
    first = np.zeros(len(p), bool)  # the one a group walks with
    first[leader[member]] = True
    seen = ((q > -2 * k) & (q < n + 2 * k)).all(axis=1)
    for i in np.flatnonzero(seen & (leader != NOBODY)):
        color = GROUP if member[i] else BEHIND
        d.line([tuple(q[i]), tuple(q[leader[i]])], fill=color, width=3)
    r = RADIUS * k
    for i in np.flatnonzero(seen):
        x, y = q[i]
        color = GROUP if member[i] or first[i] else BEHIND if leader[i] != NOBODY else ALONE
        d.ellipse([x - r, y - r, x + r, y + r], fill=color)
    return img.resize((VIEW, VIEW), Image.Resampling.BOX)


def frames(path: Path, searches: tuple[float, float]) -> Iterator[Image.Image]:
    """`searches`: per person per minute, with a search for each trip, then with groups, followers and stored paths. Real time."""
    walls, side, film = read(path)
    scale = side / 65535.0
    half_way = film[len(film) // 2]
    low = busiest(half_way[:, :2] * scale, half_way[:, 2], side) - HALF
    title, big, text, small = font(30, bold=True), font(64, bold=True), font(22), font(18)
    for frame in film:
        p, link = frame[:, :2].astype(np.float32) * scale, frame[:, 2]
        member = (link & 0x8000) != 0
        together = int(member.sum()) + len(np.unique(link[member]))
        behind = int(((link != NOBODY) & ~member).sum())
        img = Image.new("RGB", SIZE, BACKGROUND)
        img.paste(draw(walls, side, p, link, low), (SIZE[0] - VIEW, 0))
        d = ImageDraw.Draw(img)
        d.text((32, 30), "Passers-by", font=title, fill=TEXT)
        d.text((32, 100), f"{searches[0] / searches[1]:.0f} times fewer", font=big, fill=TEXT)
        d.text((32, 190), f"searches for a path: {searches[1]:.3f} per person", font=text, fill=TEXT)
        d.text((32, 220), f"per minute, instead of {searches[0]:.3f}", font=text, fill=TEXT)
        for n, (color, who, what) in enumerate(((GROUP, f"in a group: {together:,}", "one searches for all of them"), (BEHIND, f"behind a stranger: {behind:,}", "no search, until the ways part"),
                                                (ALONE, f"alone: {len(p) - together - behind:,}", "a stored path when there is one"))):
            y = 330 + 74 * n
            d.ellipse([34, y + 6, 50, y + 22], fill=color)
            d.text((64, y), who, font=text, fill=TEXT)
            d.text((64, y + 28), what, font=small, fill=DIM)
        d.text((32, 628), f"{len(p):,} people in the city; a square of {2 * HALF:.0f} m is shown.", font=small, fill=DIM)
        d.text((32, 652), "Drawn from recorded positions, in real time.", font=small, fill=DIM)
        d.text((32, 676), "Searches counted over 5 minutes and 5 seeds.", font=small, fill=DIM)
        yield img
