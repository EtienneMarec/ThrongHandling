"""Machine and settings recorded next to every measurement.

OS-specific code is fine here: the tools are not part of the simulation.
"""

from __future__ import annotations

import ctypes
import datetime as dt
import os
import platform
import subprocess
import sys


def _run(cmd: list[str]) -> str:
    try:
        return subprocess.run(cmd, capture_output=True, text=True, check=False).stdout.strip()
    except OSError:
        return ""


def _cpu_name() -> str:
    if sys.platform == "win32":
        import winreg

        try:
            key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0")
            return winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
        except OSError:
            pass
    return platform.processor()


def _on_ac_power() -> bool | None:
    if sys.platform != "win32":
        return None

    class SystemPowerStatus(ctypes.Structure):
        _fields_ = [
            ("ACLineStatus", ctypes.c_ubyte),
            ("BatteryFlag", ctypes.c_ubyte),
            ("BatteryLifePercent", ctypes.c_ubyte),
            ("SystemStatusFlag", ctypes.c_ubyte),
            ("BatteryLifeTime", ctypes.c_ulong),
            ("BatteryFullLifeTime", ctypes.c_ulong),
        ]

    status = SystemPowerStatus()
    if not ctypes.windll.kernel32.GetSystemPowerStatus(ctypes.byref(status)):
        return None
    return {0: False, 1: True}.get(status.ACLineStatus)


def _power_scheme() -> str:
    if sys.platform != "win32":
        return ""
    out = _run(["powercfg", "/getactivescheme"])
    # "... GUID: 381b...  (Balanced)": keep only the GUID and the name, whatever the OS language.
    parts = out.split(":", 1)
    return parts[1].strip() if len(parts) == 2 else out


def _power_overlay() -> str:
    """Windows 'power mode' slider (Best performance, ...), as a GUID."""
    if sys.platform != "win32":
        return ""
    import winreg

    names = {
        "961cc777-2547-4f9d-8174-7d86181b8a7a": "best power efficiency",
        "00000000-0000-0000-0000-000000000000": "balanced",
        "ded574b5-45a0-4f42-8737-46345c09c238": "best performance",
    }
    try:
        key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\Power\User\PowerSchemes")
        guid = winreg.QueryValueEx(key, "ActiveOverlayAcPowerScheme")[0]
        return names.get(guid.lower(), guid)
    except OSError:
        return ""


def cpu_load_percent(seconds: float = 2.0) -> float | None:
    """Whole-machine CPU load over `seconds`, from GetSystemTimes (Windows only).

    Other programs share the L3 cache and the memory bus with the bench: a busy machine makes
    tick times noisy (docs/journal.md, 2026-12-20), so measurements require an idle machine.
    """
    if sys.platform != "win32":
        return None
    import time

    def times() -> tuple[int, int, int]:
        idle, kernel, user = (ctypes.c_ulonglong() for _ in range(3))
        ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))
        return idle.value, kernel.value, user.value  # kernel time includes idle time

    i0, k0, u0 = times()
    time.sleep(seconds)
    i1, k1, u1 = times()
    total = (k1 - k0) + (u1 - u0)
    return 100.0 * (1.0 - (i1 - i0) / total) if total else None


def cpu_sets() -> list[tuple[int, int, int]] | None:
    """(logical CPU index, core index, efficiency class) of every logical CPU of processor group 0.

    Reads GetSystemCpuSetInformation (Windows 10+). Returns None elsewhere or on failure.
    """
    if sys.platform != "win32":
        return None
    kernel32 = ctypes.windll.kernel32
    needed = ctypes.c_ulong(0)
    kernel32.GetSystemCpuSetInformation(None, 0, ctypes.byref(needed), None, 0)
    if needed.value == 0:
        return None
    buf = ctypes.create_string_buffer(needed.value)
    if not kernel32.GetSystemCpuSetInformation(buf, needed, ctypes.byref(needed), None, 0):
        return None
    raw = buf.raw
    cpus: list[tuple[int, int, int]] = []
    offset = 0
    while offset < needed.value:
        size = int.from_bytes(raw[offset:offset + 4], "little")
        kind = int.from_bytes(raw[offset + 4:offset + 8], "little")
        group = int.from_bytes(raw[offset + 12:offset + 14], "little")
        if kind == 0 and group == 0:  # CpuSetInformation, processor group 0
            cpus.append((raw[offset + 14], raw[offset + 15], raw[offset + 18]))
        if size == 0:
            break
        offset += size
    return cpus or None


def performance_cpu_mask() -> int | None:
    """Affinity mask of the logical CPUs of the highest efficiency class (the P-cores on a hybrid CPU).

    Left free, Windows ran the bench on efficient cores in most runs, 2.3x slower
    (docs/journal.md, 2026-12-20), so the bench is pinned to these CPUs.
    """
    cpus = cpu_sets()
    if not cpus:
        return None
    best = max(c for _, _, c in cpus)
    mask = 0
    for index, _, cls in cpus:
        if cls == best:
            mask |= 1 << index
    return mask


def thread_tiers() -> list[tuple[str, int]] | None:
    """Affinity masks for multi-thread runs, smallest first: (description, mask).

    1. one logical CPU per P-core (no two threads share a core);
    2. the same plus one logical CPU per E-core;
    3. every logical CPU (the second hyperthread of each P-core too).
    A run with T threads uses the first tier with at least T CPUs, so threads fill the P-cores first, then the
    E-cores, then the hyperthreads; Windows places the threads inside the mask.
    """
    cpus = cpu_sets()
    if not cpus:
        return None
    best = max(c for _, _, c in cpus)
    first_per_core: dict[int, int] = {}
    for index, core, _ in sorted(cpus):
        first_per_core.setdefault(core, index)
    p_first = [i for core, i in first_per_core.items() if any(c == best for j, k, c in cpus if k == core)]
    others = [i for core, i in first_per_core.items() if i not in p_first]
    to_mask = lambda ids: sum(1 << i for i in ids)  # noqa: E731
    tiers = [(f"{len(p_first)} P-cores, one thread per core", to_mask(p_first))]
    if others:
        tiers.append((f"{len(p_first)} P-cores and {len(others)} E-cores, one thread per core",
                      to_mask(p_first + others)))
    all_ids = [i for i, _, _ in cpus]
    if len(all_ids) > len(p_first) + len(others):
        tiers.append((f"all {len(all_ids)} logical CPUs (hyperthreads too)", to_mask(all_ids)))
    return tiers


def thread_mask(threads: int) -> tuple[str, int] | None:
    """The tier of thread_tiers() for a run with `threads` threads (the largest tier if none is big enough)."""
    tiers = thread_tiers()
    if not tiers:
        return None
    for desc, mask in tiers:
        if bin(mask).count("1") >= threads:
            return desc, mask
    return tiers[-1]


def peak_memory_mb(process) -> float | None:
    """The most memory a finished subprocess.Popen has held in RAM."""
    if sys.platform != "win32":
        return None
    import ctypes
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                    *[(name, ctypes.c_size_t) for name in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage",
                                                           "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")]]

    counters = Counters(cb=ctypes.sizeof(Counters))
    ok = ctypes.windll.psapi.GetProcessMemoryInfo(wintypes.HANDLE(int(process._handle)), ctypes.byref(counters), counters.cb)
    return counters.PeakWorkingSetSize / 2**20 if ok else None


def collect(repo: str) -> dict:
    return {
        "date": dt.datetime.now().isoformat(timespec="seconds"),
        "cpu": _cpu_name(),
        "logical_cpus": os.cpu_count(),
        "os": platform.platform(),
        "python": platform.python_version(),
        "on_ac_power": _on_ac_power(),
        "cpu_load_before_percent": round(load, 1) if (load := cpu_load_percent()) is not None else None,
        "bench_affinity_mask": hex(m) if (m := performance_cpu_mask()) is not None else None,
        "power_scheme": _power_scheme(),
        "power_mode_on_ac": _power_overlay(),
        "git_commit": _run(["git", "-C", repo, "rev-parse", "--short", "HEAD"]),
        "git_dirty": bool(_run(["git", "-C", repo, "status", "--porcelain", "--untracked-files=no"])),
    }


if __name__ == "__main__":
    import json

    print(json.dumps(collect("."), indent=2))
