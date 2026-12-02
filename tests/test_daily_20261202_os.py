#!/usr/bin/env python3
"""Daily-ten 2 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (factorials by iteration, palindromes by
digit reversal / mirrored characters, anagrams by letter counts,
temperature and interest by integer math, quadratic roots from
the discriminant with an integer square root, the 2x2 matrix
product by hand, string reversal, vowel counts, Hanoi moves
2^n-1 plus the 7 printed moves for 3 disks), and each app was
verified individually by the worker first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261202_os.py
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
    "app_factorial": ("1\n1\n2\n6\n24\n120\n720\n5040\n40320\n362880\n"
                      "3628800\n4037914\n"),
    "app_palindrome": ("true\nfalse\ntrue\nfalse\ntrue\nfalse\ntrue\n"
                       "true\n"),
    "app_anagram": ("true\nfalse\ntrue\nfalse\ntrue\n"),
    "app_temp": ("32\n212\n-40\n98\n0\n100\n-40\n36\n"),
    "app_interest": ("1000\n1200\n11025\n1025\n1331\n331\n"),
    "app_quadratic": ("1\n2\n1\n1\n3\n2\n16\n2\n-2\n0\n-1\n-4\n"),
    "app_matrix": ("6\n8\n10\n12\n19\n22\n43\n50\n1\n3\n2\n4\n-2\n"),
    "app_reverse": ("olleh\nadisaq\na\n\n"),
    "app_vowel": ("2\n3\n0\n5\n0\n"),
    "app_hanoi": ("1\n3\n7\n15\n31\nA->C\nA->B\nC->B\nA->C\nB->A\n"
                  "B->C\nA->C\n"),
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
    print("daily-ten 2 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
