#!/usr/bin/env python3
"""Daily-ten 13 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (millilitres 1000, 2000, 0, 7000; metres
1000, 3000, 0, 12000; multiples-of-5 counts 0, 1, 4, 10;
fourth powers 1, 16, 81, 256; doublings 1, 2, 32, 1024;
triangular 1, 10, 55, 5050; days 365, 730, 0, 3650; hours
24, 168, 0, 720; full weeks 1, 2, 2, 0; digit products
6, 0, 81, 7).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261213_os.py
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
    "app_millilitres": ("1000\n2000\n0\n7000\n"),
    "app_metres": ("1000\n3000\n0\n12000\n"),
    "app_mult5count": ("0\n1\n4\n10\n"),
    "app_fourthpower": ("1\n16\n81\n256\n"),
    "app_doublings": ("1\n2\n32\n1024\n"),
    "app_triangular": ("1\n10\n55\n5050\n"),
    "app_daysinyears": ("365\n730\n0\n3650\n"),
    "app_hoursindays": ("24\n168\n0\n720\n"),
    "app_fullweeks": ("1\n2\n2\n0\n"),
    "app_productdigits": ("6\n0\n81\n7\n"),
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
    print("daily-ten 13 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
