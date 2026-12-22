"""The 30-second video: the city with the measured number of agents, then the door of step 6.

Draws the positions written by `throng --frames-bin`: no window, and nothing here is timed. Needs ffmpeg in the PATH.
"""

from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from door_video import BACKGROUND, DIM, FPS, RADIUS, TEXT, font

SIZE = (1280, 720)
VIEW = 720  # the city is drawn in a square on the right
OVERSAMPLE = 2
FLOOR, WALL = (24, 26, 30), (62, 68, 84)
NEAR, MIDDLE, FAR = (240, 180, 60), (80, 170, 250), (196, 202, 216)  # by level of detail


@dataclass
class Recording:
    walls: np.ndarray  # (height, width) of bool
    side: float  # m
    frames: np.ndarray  # (frames, agents, 2) of uint16, in 1/65535 of the side

    def positions(self, i: int) -> np.ndarray:
        return self.frames[i].astype(np.float32) * (self.side / 65535.0)


def read_recording(path: Path) -> Recording:
    agents, width, height = (int(v) for v in np.fromfile(path, dtype="<u4", count=3))
    cell = float(np.fromfile(path, dtype="<f4", count=1, offset=12)[0])
    walls = np.fromfile(path, dtype=np.uint8, count=width * height, offset=16).reshape(height, width) != 0
    frames = np.memmap(path, dtype="<u2", mode="r", offset=16 + width * height)
    return Recording(walls, width * cell, frames.reshape(-1, agents, 2))


def draw_city(rec: Recording, p: np.ndarray, half: float, near: float, middle: float) -> Image.Image:
    """The square of half side `half` meters around the camera, which stands in the middle of the city."""
    n = VIEW * OVERSAMPLE
    k = n / (2 * half)  # pixels per meter
    low = rec.side / 2 - half
    cells = np.clip(((np.arange(n) + 0.5) / k + low) * (rec.walls.shape[0] / rec.side), 0, rec.walls.shape[0] - 1).astype(int)
    fade = min(1.0, 0.45 + 0.55 * 60.0 / half)  # from far away the walls step back behind the agents
    wall = [round(f + (w - f) * fade) for w, f in zip(WALL, FLOOR)]
    canvas = np.where(rec.walls[np.ix_(cells, cells)][..., None], np.uint8(wall), np.uint8(FLOOR))

    r = max(RADIUS * k, 1.0)  # pixels: from far away agents are drawn larger than they are, or they would fade out
    reach = int(np.ceil(r))
    oy, ox = np.mgrid[-reach:reach + 1, -reach:reach + 1]
    disk = ox**2 + oy**2 <= r * r
    oy, ox = oy[disk], ox[disk]
    q = ((p - low) * k).astype(int)
    seen = ((q >= -reach) & (q < n + reach)).all(axis=1)
    q, away = q[seen], np.linalg.norm(p[seen] - rec.side / 2, axis=1)
    for chosen, color in ((away > middle, FAR), ((away > near) & (away <= middle), MIDDLE), (away <= near, NEAR)):
        x, y = (q[chosen, 0, None] + ox).ravel(), (q[chosen, 1, None] + oy).ravel()
        inside = (x >= 0) & (x < n) & (y >= 0) & (y < n)
        canvas[y[inside], x[inside]] = color
    return Image.fromarray(canvas).resize((VIEW, VIEW), Image.Resampling.BOX)


def city_frames(rec: Recording, near: float, middle: float, p99_ms: float, seconds: float) -> Iterator[Image.Image]:
    """Starts close to the camera, then moves back until the whole city is in view. Real time."""
    count = round(seconds * FPS)
    agents = rec.frames.shape[1]
    title, big, text, small = font(30, bold=True), font(64, bold=True), font(22), font(18)
    for i in range(count):
        p = rec.positions(i)
        t = np.clip((i / count - 0.22) / 0.48, 0.0, 1.0)
        t = t * t * (3 - 2 * t)
        start = 30.0
        half = start * (rec.side / 2 / start) ** t
        img = Image.new("RGB", SIZE, BACKGROUND)
        img.paste(draw_city(rec, p, half, near, middle), (SIZE[0] - VIEW, 0))
        d = ImageDraw.Draw(img)
        d.text((32, 30), "ThrongHandling", font=title, fill=TEXT)
        d.text((32, 100), f"{agents:,}", font=big, fill=TEXT)
        d.text((32, 178), "agents find their way in one city", font=text, fill=TEXT)
        d.text((32, 232), f"{p99_ms:.1f} ms", font=big, fill=TEXT)
        d.text((32, 310), "at most in 99 % of the ticks, all AI included:", font=text, fill=TEXT)
        d.text((32, 340), "60 ticks/s, budget 4 ms, 6 threads", font=text, fill=TEXT)
        away = np.linalg.norm(p - rec.side / 2, axis=1)
        groups = ((NEAR, f"up to {near:g} m", int((away <= near).sum()), "avoid each other (ORCA), every tick"),
                  (MIDDLE, f"up to {middle:g} m", int(((away > near) & (away <= middle)).sum()), "same, every 4 ticks"),
                  (FAR, "farther", int((away > middle).sum()), "follow the route, others ignored"))
        for n, (color, where, how_many, what) in enumerate(groups):
            y = 424 + 62 * n
            d.ellipse([34, y + 6, 50, y + 22], fill=color)
            d.text((64, y), f"{where}: {how_many:,}", font=text, fill=TEXT)
            d.text((64, y + 28), what, font=small, fill=DIM)
        d.text((32, 628), "Distance to the camera, in the middle of the city.", font=small, fill=DIM)
        d.text((32, 652), "Drawn from recorded positions, in real time.", font=small, fill=DIM)
        d.text((32, 676), "Tick times measured apart, without recording.", font=small, fill=DIM)
        yield img


def fit(img: Image.Image) -> Image.Image:
    """The image inside a video frame, borders in the background color."""
    k = min(SIZE[0] / img.width, SIZE[1] / img.height)
    img = img.resize((round(img.width * k), round(img.height * k)), Image.Resampling.LANCZOS)
    out = Image.new("RGB", SIZE, BACKGROUND)
    out.paste(img, ((SIZE[0] - img.width) // 2, (SIZE[1] - img.height) // 2))
    return out
