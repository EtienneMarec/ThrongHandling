"""Video of track B3: one piece of news, from the people who saw it to everyone who heard of it.

Draws what `throng --talk-report --frames-bin --talk-log` wrote: no window, and nothing here is timed. Needs ffmpeg in the PATH.
"""

from __future__ import annotations

import csv
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from city_video import SIZE, VIEW
from door_video import BACKGROUND, DIM, TEXT, font
from village_video import OVERSAMPLE, Day, background

TICKS_PER_MINUTE = 120
START_MINUTE = 240  # tick 0 is 4:00
FIRST_TICK = 120 * TICKS_PER_MINUTE  # of the recording: 6:00
UNAWARE, KNOWS, NEWLY = (84, 90, 106), (240, 180, 60), (255, 255, 255)
KINDS = ("", "A fight", "A theft", "A quarrel", "Something lost", "A birth", "An accident", "A song")
SIGHT = 10.0  # m, kSightRadius in talk_events.h
FLASH_MINUTES = 6  # how long someone who just heard it stays white


@dataclass
class News:
    event: int
    tick: int
    kind: int
    where: tuple[float, float]  # m
    knows: dict[int, int] = field(default_factory=dict)  # person: tick when they saw it or first heard it
    saw: int = 0
    told: list[tuple[int, int, int, str]] = field(default_factory=list)  # tick, speaker, listener, words


def read_log(path: Path) -> list[News]:
    out: list[News] = []
    with path.open(newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            event, tick = int(r["event"]), int(r["tick"])
            if r["what"] == "event":
                assert event == len(out)
                out.append(News(event, tick, int(r["kind"]), (float(r["x_m"]), float(r["y_m"]))))
            elif r["what"] == "saw":
                out[event].knows[int(r["a"])] = tick
                out[event].saw += 1
            else:
                out[event].told.append((tick, int(r["a"]), int(r["b"]), r["text"]))
                out[event].knows.setdefault(int(r["b"]), tick)
    return out


def clock(tick: int) -> str:
    minute = (START_MINUTE + tick // TICKS_PER_MINUTE) % 1440
    return f"{minute // 60:02}:{minute % 60:02}"


def wrap(d: ImageDraw.ImageDraw, text: str, f, width: int) -> list[str]:
    lines = [""]
    for word in text.split():
        longer = f"{lines[-1]} {word}".strip()
        if d.textlength(longer, font=f) > width and lines[-1]:
            lines.append(word)
        else:
            lines[-1] = longer
    return lines


def news_frames(day: Day, news: News, every: int, first: int, count: int, step: int) -> Iterator[Image.Image]:
    """`count` images from the recorded frame `first`, one every `step` frames; a frame was recorded every `every` ticks."""
    canvas0 = background(day)
    n = canvas0.shape[0]
    people = day.frames.shape[1]
    since = np.full(people, np.iinfo(np.int64).max)
    for person, tick in news.knows.items():
        since[person] = tick
    order = np.sort(since[since < np.iinfo(np.int64).max])
    bold, big, text, small, words = font(30, bold=True), font(72, bold=True), font(22), font(18), font(24)
    left = SIZE[0] - VIEW
    chart = (32, 520, left - 32, 640)
    ticks = [FIRST_TICK + (first + k * step) * every for k in range(count)]
    most = max(1, int((order <= ticks[-1]).sum()))
    curve = [(chart[0] + k * (chart[2] - chart[0]) / count, chart[3] - (chart[3] - chart[1]) * int((order <= t).sum()) / most) for k, t in enumerate(ticks)]

    def disks(canvas: np.ndarray, p: np.ndarray, color, r: float) -> None:
        reach = int(np.ceil(r))
        oy, ox = np.mgrid[-reach:reach + 1, -reach:reach + 1]
        disk = ox**2 + oy**2 <= r * r
        canvas[np.clip((p[:, 1, None] + oy[disk]).ravel(), 0, n - 1), np.clip((p[:, 0, None] + ox[disk]).ravel(), 0, n - 1)] = color

    for k, tick in enumerate(ticks):
        frame = day.frames[first + k * step]
        p = (frame[:, :2].astype(np.float32) * (n / 65535.0)).astype(int)
        canvas = canvas0.copy()
        knows = since <= tick
        fresh = knows & (since > tick - FLASH_MINUTES * TICKS_PER_MINUTE)
        disks(canvas, p[~knows], UNAWARE, 1.1 * OVERSAMPLE)
        disks(canvas, p[knows & ~fresh], KNOWS, 2.2 * OVERSAMPLE)
        disks(canvas, p[fresh], NEWLY, 3.2 * OVERSAMPLE)
        village = Image.fromarray(canvas).resize((VIEW, VIEW), Image.Resampling.BOX)
        if tick >= news.tick:  # where it happened, and as far as one could see it
            x, y = (v / day.side * VIEW for v in news.where)
            r = SIGHT / day.side * VIEW
            ImageDraw.Draw(village).ellipse([x - r, y - r, x + r, y + r], outline=KNOWS, width=2)
        img = Image.new("RGB", SIZE, BACKGROUND)
        img.paste(village, (left, 0))
        d = ImageDraw.Draw(img)
        d.text((32, 26), "From mouth to mouth", font=bold, fill=TEXT)
        d.text((32, 66), f"{people:,} people, one piece of news", font=text, fill=TEXT)
        d.text((32, 100), clock(tick), font=big, fill=TEXT)
        if tick >= news.tick:
            d.text((32, 200), f"{KINDS[news.kind]}, at {clock(news.tick)}: seen by {news.saw}", font=text, fill=TEXT)
            d.text((32, 232), f"{int(knows.sum()):,} people know", font=bold, fill=KNOWS)
            last = [t for t in news.told if t[0] <= tick]
            if last:
                d.text((32, 292), f"Told {len(last):,} times. The last one, at {clock(last[-1][0])}:", font=small, fill=DIM)
                for i, line in enumerate(wrap(d, f"“{last[-1][3]}”", words, left - 64)[:4]):
                    d.text((32, 322 + 34 * i), line, font=words, fill=TEXT)
        d.text((32, 490), f"People who know, up to {most:,}", font=small, fill=DIM)
        d.line([chart[0], chart[3], chart[2], chart[3]], fill=DIM, width=1)
        if k > 0:
            d.line(curve[: k + 1], fill=KNOWS, width=3, joint="curve")
        d.text((chart[0], chart[3] + 8), clock(ticks[0]), font=small, fill=DIM)
        d.text((chart[2], chart[3] + 8), clock(ticks[-1]), font=small, fill=DIM, anchor="ra")
        at = 32
        for name, color in (("does not know", UNAWARE), ("knows", KNOWS), ("just heard it", NEWLY)):
            d.ellipse([at, 692, at + 14, 706], fill=color)
            d.text((at + 22, 685), name, font=small, fill=DIM)
            at += 44 + round(d.textlength(name, font=small))
        yield img
