"""Track B4: how far a piece of news goes, from the log of `throng --talk-report --talk-log`, and the simplest model that could tell."""

from __future__ import annotations

import csv
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

TICKS_PER_MINUTE = 120
MINUTES_PER_DAY = 1440
KINDS = {1: "fight", 2: "theft", 3: "quarrel", 4: "lost thing", 5: "birth", 6: "accident", 7: "song"}
HORIZONS = (1, 6, 24, 48)  # hours after the event
STEP = 5  # minutes of the village, in the model


@dataclass
class Rumor:
    minute: int  # since 4:00 of the first day
    kind: int
    saw: int = 0
    heard: list[int] = field(default_factory=list)  # minutes after the event when somebody first heard of it
    told: int = 0  # times
    wasted: int = 0  # part of them, to someone who had seen it or heard of it
    versions: list[tuple[int, bool]] = field(default_factory=list)  # for those who heard: mouths before them, right version

    def known_after(self, minutes: float) -> int:
        return self.saw + int(np.searchsorted(self.heard, minutes, side="right"))


@dataclass
class Village:
    people: int
    rumors: list[Rumor]
    tellings: np.ndarray  # by minute since 4:00 of the first day


def read(path: Path, people: int) -> Village:
    rumors: list[Rumor] = []
    details: list[int] = []
    knows: list[dict[int, tuple[int, int]]] = []  # by event, by person: mouths, version
    tellings: list[int] = []
    with path.open(newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            event, minute, a = int(r["event"]), int(r["tick"]) // TICKS_PER_MINUTE, int(r["a"])
            if r["what"] == "event":
                rumors.append(Rumor(minute, int(r["kind"])))
                details.append(int(r["detail"]))
                knows.append({})
                continue
            rumor, known = rumors[event], knows[event]
            if r["what"] == "saw":
                rumor.saw += 1
                known[a] = (0, details[event])
                continue
            listener, said = int(r["b"]), int(r["detail"])
            tellings.append(minute)
            rumor.told += 1
            if listener in known:
                rumor.wasted += 1
                continue
            mouths = int(r["mouths"])
            known[listener] = (mouths, said)
            rumor.heard.append(minute - rumor.minute)
            rumor.versions.append((mouths, said == details[event]))
    return Village(people, rumors, np.bincount(tellings, minlength=1))


def first_day(v: Village) -> list[Rumor]:
    """The events followed for at least 48 hours."""
    end = len(v.tellings)
    return [r for r in v.rumors if r.minute < MINUTES_PER_DAY - 240 and r.minute + HORIZONS[-1] * 60 <= end + 60]


def half_time(r: Rumor) -> float | None:
    """Minutes until half of those who will ever hear of it have. None if nobody does."""
    return float(np.median(r.heard)) if r.heard else None


def rhythm(villages: list[Village]) -> np.ndarray:
    """How much people tell in each STEP of the day from 4:00, 1 on average."""
    total = np.zeros(MINUTES_PER_DAY // STEP)
    for v in villages:
        for minute in range(MINUTES_PER_DAY, len(v.tellings)):  # the first day starts without any news
            total[minute % MINUTES_PER_DAY // STEP] += v.tellings[minute] / v.people
    return total / total.mean()


def predict(rumors: list[Rumor], people: int, pace: np.ndarray, tell: np.ndarray, tire: np.ndarray, hours: int = HORIZONS[-1]) -> np.ndarray:
    """People who know after each horizon: [setting, rumor, horizon]. Everyone meets everyone. Per hour of average talk, someone who
    tells it tells it to `tell` people and stops with the rate `tire`."""
    start = np.array([r.minute // STEP for r in rumors])
    saw = np.array([float(r.saw) for r in rumors])
    telling = np.repeat(saw[None, :], len(tell), axis=0)
    know = telling.copy()
    out = np.zeros((len(tell), len(rumors), len(HORIZONS)))
    dt = STEP / 60
    for k in range(hours * 60 // STEP + 1):
        for h, horizon in enumerate(HORIZONS):
            if k == horizon * 60 // STEP:
                out[:, :, h] = know
        c = pace[(start + k) % len(pace)][None, :] * dt
        fresh = tell[:, None] * c * telling * (1 - know / people)
        telling = np.maximum(0.0, telling + fresh - np.minimum(1.0, tire[:, None] * c) * telling)
        know = np.minimum(people, know + fresh)
    return out


def measured(rumors: list[Rumor]) -> np.ndarray:
    return np.array([[r.known_after(h * 60) for h in HORIZONS] for r in rumors], float)


def fit(rumors: list[Rumor], people: int, pace: np.ndarray) -> tuple[float, float]:
    """The two numbers whose median curve is the closest, in ratio, at the four horizons. Three grids, each finer."""
    target = np.log(np.median(measured(rumors), axis=0))
    tell, tire, wide = 0.3, 0.3, 30.0
    for _ in range(4):
        a, b = np.meshgrid(tell * np.geomspace(1 / wide, wide, 25), tire * np.geomspace(1 / wide, wide, 25))
        a, b = a.ravel(), b.ravel()
        error = ((np.log(np.maximum(1e-9, np.median(predict(rumors, people, pace, a, b), axis=1))) - target) ** 2).sum(axis=1)
        best = int(np.argmin(error))
        tell, tire, wide = float(a[best]), float(b[best]), wide ** 0.35
    return tell, tire
