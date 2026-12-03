#!/usr/bin/env python3
"""Daily-ten 3 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (Armstrong cubes, lcm via gcd, Collatz step
counts — 27 takes 111 steps, FizzBuzz 1..15, primes to 30 by trial
division, Pascal rows 0..5 by the binomial recurrence, ROT13 and
Atbash by letter rank, Luhn totals 70/71/50/51/60, ISBN-10 weighted
sums 132/133/253/254/88), and each app was verified individually
by the worker first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261203_os.py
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
    "app_armstrong": ("true\ntrue\ntrue\ntrue\ntrue\ntrue\nfalse\n"
                      "false\n"),
    "app_lcm": ("12\n35\n36\n42\n9\n8\n"),
    "app_collatz": ("8\n111\n0\n16\n9\n"),
    "app_fizzbuzz": ("1\n2\nfizz\n4\nbuzz\nfizz\n7\n8\nfizz\nbuzz\n"
                     "11\nfizz\n13\n14\nfizzbuzz\n"),
    "app_sieve": ("2\n3\n5\n7\n11\n13\n17\n19\n23\n29\n10\n"),
    "app_pascal": ("0\n1\n1\n1\n1\n2\n1\n2\n1\n3\n1\n3\n3\n1\n4\n"
                   "1\n4\n6\n4\n1\n5\n1\n5\n10\n10\n5\n1\n"),
    "app_rot13": ("uryyb\ndnfvqn\nhello\nnopklm\n"),
    "app_atbash": ("svool\njzhrwz\nzyx\nabc\n"),
    "app_luhn": ("true\nfalse\ntrue\nfalse\ntrue\n"),
    "app_isbn": ("true\nfalse\ntrue\nfalse\ntrue\n"),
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
    print("daily-ten 3 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
