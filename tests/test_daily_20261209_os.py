#!/usr/bin/env python3
"""Daily-ten 9 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (averages (10+20+30)/3=20, (1+2+3)/3=2,
(5+5+4)/3=4 truncated, (-3+0+3)/3=0; signs positive/negative/
zero; discounts 1000-100=900, 500-100=400, 999-99=900, 200-0=200;
day names 0=Sun, 3=Wed, 6=Sat, 10%7=3=Wed; parity incl. 0 and -3;
min/max pairs incl. equal and negatives; sums 1, 15, 55, 5050;
miles km*621/1000 truncated; rectangle area/perimeter pairs;
percentages 25, 25, 75, 700/8=87 truncated).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261209_os.py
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
    "app_average": ("20\n2\n4\n0\n"),
    "app_posneg": ("positive\nnegative\nzero\npositive\n"),
    "app_discount": ("900\n400\n900\n200\n"),
    "app_dayofweek": ("Sun\nWed\nSat\nWed\n"),
    "app_oddeven": ("odd\neven\neven\nodd\n"),
    "app_minmax": ("3\n7\n2\n9\n5\n5\n-5\n-1\n"),
    "app_sumn": ("1\n15\n55\n5050\n"),
    "app_km2miles": ("0\n6\n62\n31\n"),
    "app_rectangle": ("12\n14\n25\n20\n20\n24\n7\n16\n"),
    "app_percentage": ("25\n25\n75\n87\n"),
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
    print("daily-ten 9 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
