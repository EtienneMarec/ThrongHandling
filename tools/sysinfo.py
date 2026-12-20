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


def collect(repo: str) -> dict:
    return {
        "date": dt.datetime.now().isoformat(timespec="seconds"),
        "cpu": _cpu_name(),
        "logical_cpus": os.cpu_count(),
        "os": platform.platform(),
        "python": platform.python_version(),
        "on_ac_power": _on_ac_power(),
        "cpu_load_before_percent": round(load, 1) if (load := cpu_load_percent()) is not None else None,
        "power_scheme": _power_scheme(),
        "power_mode_on_ac": _power_overlay(),
        "git_commit": _run(["git", "-C", repo, "rev-parse", "--short", "HEAD"]),
        "git_dirty": bool(_run(["git", "-C", repo, "status", "--porcelain", "--untracked-files=no"])),
    }


if __name__ == "__main__":
    import json

    print(json.dumps(collect("."), indent=2))
