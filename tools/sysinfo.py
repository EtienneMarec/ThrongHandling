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


def performance_cpu_mask() -> int | None:
    """Affinity mask of the logical CPUs of the highest efficiency class (the P-cores on a hybrid CPU).

    Reads GetSystemCpuSetInformation (Windows 10+). Returns None elsewhere or on failure.
    Left free, Windows ran the bench on efficient cores in most runs, 2.3x slower
    (docs/journal.md, 2026-12-20), so the bench is pinned to these CPUs.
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
    cpus: list[tuple[int, int]] = []  # (logical index, efficiency class)
    offset = 0
    while offset < needed.value:
        size = int.from_bytes(raw[offset:offset + 4], "little")
        kind = int.from_bytes(raw[offset + 4:offset + 8], "little")
        group = int.from_bytes(raw[offset + 12:offset + 14], "little")
        if kind == 0 and group == 0:  # CpuSetInformation, processor group 0
            cpus.append((raw[offset + 14], raw[offset + 18]))
        if size == 0:
            break
        offset += size
    if not cpus:
        return None
    best = max(c for _, c in cpus)
    mask = 0
    for index, cls in cpus:
        if cls == best:
            mask |= 1 << index
    return mask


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
