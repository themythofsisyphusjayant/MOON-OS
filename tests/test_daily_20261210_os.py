#!/usr/bin/env python3
"""Daily-ten 10 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (cubes 8, 27, 125, -8; squares 16, 81, 49, 0;
absolute values 5, 5, 0, 123; Fahrenheit 32, 212, 68, -40;
minutes 90, 120, 45, 195; weeks/days pairs 1/0, 1/3, 4/0, 0/6;
profits 20, -20, 100, 0; speeds 50, 50, 22 truncated, 60;
circumferences 44, 88, 44/7=6 truncated, 0; month days 31, 28,
30, 31).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261210_os.py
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
    "app_cube": ("8\n27\n125\n-8\n"),
    "app_square": ("16\n81\n49\n0\n"),
    "app_absval": ("5\n5\n0\n123\n"),
    "app_fahr": ("32\n212\n68\n-40\n"),
    "app_totalmin": ("90\n120\n45\n195\n"),
    "app_weeks": ("1\n0\n1\n3\n4\n0\n0\n6\n"),
    "app_profit": ("20\n-20\n100\n0\n"),
    "app_speed": ("50\n50\n22\n60\n"),
    "app_circum": ("44\n88\n6\n0\n"),
    "app_monthdays": ("31\n28\n30\n31\n"),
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
    print("daily-ten 10 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
