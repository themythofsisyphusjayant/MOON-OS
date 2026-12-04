#!/usr/bin/env python3
"""Daily-ten 4 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (digital roots by repeated digit sums,
happy chains 19 -> 82 -> 68 -> 100 -> 1 and 7 -> 49 -> 97 -> 130
-> 10 -> 1, Harshad divisibility 18/9, 1729/19 = 91, automorphic
squares 25/36/625/5776, Goldbach smallest-prime pairs, totients
by coprime counts, Morse by the standard table, Pig Latin by the
first-letter rule, word counts by spaces + 1, 7x and 12x tables),
and each app was verified individually by the worker first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261204_os.py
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
    "app_digital-root": ("2\n6\n9\n0\n7\n1\n"),
    "app_happy": ("true\ntrue\nfalse\ntrue\ntrue\nfalse\n"),
    "app_harshad": ("true\nfalse\ntrue\ntrue\ntrue\nfalse\n"),
    "app_automorphic": ("true\ntrue\ntrue\ntrue\nfalse\nfalse\n"),
    "app_goldbach": ("3\n7\n5\n7\n3\n17\n5\n23\n2\n2\n3\n97\n"),
    "app_euler-totient": ("1\n6\n4\n4\n6\n8\n"),
    "app_morse": ("... --- ...\n.... ..\n--.- .- ... .. -.. .-\n"
                  ".- -... -.-.\n"),
    "app_piglatin": ("ellohay\nappleway\nasidaqay\ntringsay\norldway\n"),
    "app_wordcount": ("2\n1\n4\n0\n5\n"),
    "app_mult-table": ("7\n14\n21\n28\n35\n12\n24\n36\n48\n"),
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
    print("daily-ten 4 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
