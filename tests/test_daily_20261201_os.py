#!/usr/bin/env python3
"""Daily-ten 1 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (gcd/lcm by Euclid, fib/primes by hand,
Caesar/Roman/binary by table, leap years by the Gregorian rule,
bubble-sort swaps hand-counted at 9, dice LCG cross-checked
with Python's integer arithmetic, BMI by integer math), and
each app was verified individually by the worker first. One
correction made during verification: binary(100) is 1100100,
not the 11000100 first written in the app comment — the program
was right, the comment was wrong, and the comment was fixed.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261201_os.py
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
    "app_gcd": ("48\n18\n6\n144\n"
                "100\n35\n5\n700\n"
                "17\n13\n1\n221\n"
                "270\n192\n6\n8640\n"),
    "app_fib": ("0\n1\n1\n2\n3\n5\n8\n13\n21\n34\n55\n89\n"
                "144\n233\n377\n986\n"),
    "app_prime": ("2\n3\n5\n7\n11\n13\n17\n19\n23\n29\n31\n37\n"
                  "41\n43\n47\n15\n"),
    "app_caesar": ("khoor\ntdvlgd\nabc\n"),
    "app_roman": ("2026\nMMXXVI\n1994\nMCMXCIV\n58\nLVIII\n"
                  "9\nIX\n4\nIV\n"),
    "app_leap": ("2000\n2004\n2008\n2012\n2016\n2020\n2024\n7\n"
                 "1900\n0\n2000\n1\n2100\n0\n2024\n1\n2023\n0\n"),
    "app_binary": ("42\n101010\n255\n11111111\n13\n1101\n"
                   "100\n1100100\n1\n1\n0\n0\n"),
    "app_bubble": ("11\n12\n22\n25\n64\n90\n9\n"),
    "app_dice": ("4\n3\n6\n5\n2\n20\n"),
    "app_bmi": ("70\n175\n228\nnormal\n"
                "90\n180\n277\noverweight\n"
                "55\n160\n214\nnormal\n"
                "45\n170\n155\nunderweight\n"),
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
    print("daily-ten 1 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
