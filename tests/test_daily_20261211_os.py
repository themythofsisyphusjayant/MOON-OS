#!/usr/bin/env python3
"""Daily-ten 11 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (perimeters 14, 20, 22, 14; Celsius 0, 100,
20, -40; grams 1000, 2000, 0, 15000; centimetres 100, 500, 0,
2300; hours 24, 48, 168, 720; dozen/remainder pairs 1/0, 2/1,
0/0, 3/1; remainders 1, 0, 1, 2; digit counts 1, 1, 2, 5;
even sums 0, 6, 30, 110; odd sums 1, 9, 25, 100).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261211_os.py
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
    "app_perimeter": ("14\n20\n22\n14\n"),
    "app_celsius": ("0\n100\n20\n-40\n"),
    "app_grams": ("1000\n2000\n0\n15000\n"),
    "app_centimetres": ("100\n500\n0\n2300\n"),
    "app_totalhours": ("24\n48\n168\n720\n"),
    "app_dozens": ("1\n0\n2\n1\n0\n0\n3\n1\n"),
    "app_modval": ("1\n0\n1\n2\n"),
    "app_digitcount": ("1\n1\n2\n5\n"),
    "app_evensum": ("0\n6\n30\n110\n"),
    "app_oddsum": ("1\n9\n25\n100\n"),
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
    print("daily-ten 11 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
