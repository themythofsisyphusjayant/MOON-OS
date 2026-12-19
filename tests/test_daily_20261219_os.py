#!/usr/bin/env python3
"""Daily-ten 19 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (heptadecagonal 1, 17, 155, 685;
octadecagonal 1, 18, 165, 730; tenth powers 1, 1024, 59049,
1048576; tons 0, 1, 2, 10; feet 0, 1, 2, 10; barrels
0, 1, 2, 10; years 0, 1, 2, 10; olympiads 0, 1, 2, 10;
hundredweight 0, 1, 2, 10; gills 0, 1, 2, 10).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261219_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {
    "app_heptadecagonal": ("1\n17\n155\n685\n"),
    "app_octadecagonal": ("1\n18\n165\n730\n"),
    "app_tenthpower": ("1\n1024\n59049\n1048576\n"),
    "app_tons": ("0\n1\n2\n10\n"),
    "app_feet": ("0\n1\n2\n10\n"),
    "app_barrels": ("0\n1\n2\n10\n"),
    "app_years": ("0\n1\n2\n10\n"),
    "app_olympiads": ("0\n1\n2\n10\n"),
    "app_hundredweight": ("0\n1\n2\n10\n"),
    "app_gills": ("0\n1\n2\n10\n"),
}



def check(name, cond, detail=""):
    print(f"  {'PASS' if cond else 'FAIL'} {name} {detail}")
    if not cond:
        FAILURES.append(name)


def run_one(name, expected, env_extra):
    path = os.path.join(ROOT, "examples", "os", name + ".fg")
    env = dict(os.environ)
    env.update(env_extra)
    try:
        r = subprocess.run(FORGE + ["run", path], capture_output=True,
                           text=True, cwd=ROOT, env=env, timeout=180)
    except subprocess.TimeoutExpired:
        check(f"{name} runs", False, "TIMEOUT after 180s")
        return
    check(f"{name} runs rc=0", r.returncode == 0, r.stderr[-200:])
    check(f"{name} exact stdout", r.stdout == expected,
          "" if r.stdout == expected else f"got: {r.stdout!r}")


def main():
    print("daily-ten 19 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
