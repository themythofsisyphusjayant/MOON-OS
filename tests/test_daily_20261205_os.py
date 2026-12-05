#!/usr/bin/env python3
"""Daily-ten 5 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (digit sums 123->6, 9875->29, 2026->10;
neon squares 9->81->9, 5->25->7; spy sum=product 1124->8=8,
13->4 vs 3; duck zero digits 102/2020/10/100 true, 123/5 false;
pronic k(k+1) 0/2/6/12/20 true, 7 false; sunny n+1 square
3/8/15/24/0 true, 7 false; disarium 89->8+81, 135->1+9+125,
175->1+49+125, 518->5+1+512, 100->1, 42->20; emirp reversals
13->31, 17->71, 37->73 prime, 23->32, 11 same, 19->91=7*13;
twin-prime pairs up to n; swaps printed b-then-a), and each app
was verified individually by the worker first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261205_os.py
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
    "app_sum-digits": ("6\n29\n1\n0\n10\n10\n"),
    "app_neon": ("true\ntrue\nfalse\nfalse\ntrue\nfalse\n"),
    "app_spy": ("true\ntrue\ntrue\nfalse\ntrue\ntrue\n"),
    "app_duck": ("true\ntrue\nfalse\ntrue\nfalse\ntrue\n"),
    "app_pronic": ("true\ntrue\ntrue\ntrue\ntrue\nfalse\n"),
    "app_sunny": ("true\ntrue\ntrue\ntrue\nfalse\ntrue\n"),
    "app_disarium": ("true\ntrue\ntrue\ntrue\nfalse\nfalse\n"),
    "app_emirp": ("true\ntrue\nfalse\nfalse\ntrue\nfalse\n"),
    "app_twin-primes": ("3\n5\n3\n5\n5\n7\n3\n5\n5\n7\n11\n13\n17\n19\n"
                        "3\n5\n5\n7\n3\n5\n5\n7\n"),
    "app_swap": ("7\n3\n20\n10\n5\n0\n9\n-1\n42\n42\n"),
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
    print("daily-ten 5 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
