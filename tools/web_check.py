"""Same state in WebAssembly as in the native program? Compares the final fingerprint of several versions.

Needs both builds: the native one, and build/web-headless (see "In a web page" in README.md). Node comes with Emscripten.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NATIVE = [str(ROOT / "build/vs2022/bin/Release/throng.exe")]
WEB = [shutil.which("node") or "node", str(ROOT / "build/web-headless/bin/throng.js")]
LEVELS = ["--crowd-routes", "--lod-near", "40", "--lod-middle", "80", "--lod-far", "80"]
CASES = [  # version, agents, ticks, options
    ("naive", 1000, 300, []),
    ("grid", 5000, 300, []),
    ("soa", 5000, 300, []),
    ("simd", 5000, 600, []),
    ("city-flow-simd", 5000, 600, []),
    ("city-hpa-simd", 2000, 600, []),
    ("city-flow-orca", 2000, 600, ["--crowd-routes"]),
    ("city-flow-orca-simd", 2000, 900, ["--crowd-routes"]),
    ("city-flow-orca-simd", 10000, 900, LEVELS),
    ("avoid-rvo", 300, 300, ["--scene", "door-both-ways"]),
]


def fingerprint(program: list[str], case: tuple[str, int, int, list[str]]) -> str:
    impl, agents, ticks, options = case
    done = subprocess.run([*program, "--headless", "--impl", impl, "--agents", str(agents), "--seed", "1", "--warmup", "0",
                           "--ticks", str(ticks), *options], capture_output=True, text=True)
    found = re.search(r"fingerprint=(\w+)", done.stdout)
    return found.group(1) if found else f"failed: {(done.stderr or done.stdout).strip()[-200:]}"


def main() -> int:
    with ThreadPoolExecutor(max_workers=4) as pool:
        native = list(pool.map(lambda c: fingerprint(NATIVE, c), CASES))
        web = list(pool.map(lambda c: fingerprint(WEB, c), CASES))
    same = True
    for (impl, agents, ticks, _), a, b in zip(CASES, native, web):
        ok = a == b and not a.startswith("failed")
        same &= ok
        print(f"{'SAME' if ok else 'DIFFERENT'}  {impl}, {agents} agents, {ticks} ticks: {a} / {b}")
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
