#!/usr/bin/env python3
"""Daily-ten 22 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (icositrigonal 1, 23, 215, 955;
icositetragonal 1, 24, 225, 1000; thirteenth powers 1, 8192,
1594323, 67108864; centeredhexagonal 1, 7, 61, 271;
starnumber 1, 13, 121, 541; tetrahedral 1, 4, 35, 220;
squarepyramidal 1, 5, 55, 385; decagrams/hectolitres/
kilolitres each 0, 1, 2, 10 for inputs just below, at, twice,
and ten times the unit divisor).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261222_os.py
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
    "app_icositrigonal": ("1\n23\n215\n955\n"),
    "app_icositetragonal": ("1\n24\n225\n1000\n"),
    "app_thirteenthpower": ("1\n8192\n1594323\n67108864\n"),
    "app_centeredhexagonal": ("1\n7\n61\n271\n"),
    "app_starnumber": ("1\n13\n121\n541\n"),
    "app_tetrahedral": ("1\n4\n35\n220\n"),
    "app_squarepyramidal": ("1\n5\n55\n385\n"),
    "app_decagrams": ("0\n1\n2\n10\n"),
    "app_hectolitres": ("0\n1\n2\n10\n"),
    "app_kilolitres": ("0\n1\n2\n10\n"),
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
    print("daily-ten 22 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
