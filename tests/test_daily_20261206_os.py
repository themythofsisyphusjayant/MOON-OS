#!/usr/bin/env python3
"""Daily-ten 6 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (max3 of triples incl. negatives; powers
2^10=1024, 3^4=81, 5^0=1, 10^3=1000; integer square roots
16->4, 25->5, 2->1, 100->10, 50->7, 0->0; triangle areas
b*h/2 with 81/2 truncated to 40; circle area/circumference
with pi=314/100; tip totals bill+bill*pct/100; letter grades
95/82/71/63/40/100; tax slabs 0/7500/32500/112500; rock-
paper-scissors rounds 0=rock, 1=paper, 2=scissors; guessing
hints against the fixed secret 42), and each app was verified
individually by the worker first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov). See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261206_os.py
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
    "app_max3": ("7\n9\n-1\n0\n"),
    "app_power": ("1024\n81\n1\n1000\n"),
    "app_sqrt": ("4\n5\n1\n10\n7\n0\n"),
    "app_triangle": ("6\n25\n7\n40\n"),
    "app_circle": ("3\n6\n12\n12\n78\n31\n314\n62\n"),
    "app_tip": ("1150\n600\n275\n80\n"),
    "app_grade": ("A\nB\nC\nD\nF\nA\n"),
    "app_tax": ("0\n7500\n32500\n112500\n"),
    "app_rock-paper-scissors": ("draw\np1\np1\np1\np2\np2\n"),
    "app_guessing": ("low\nhigh\ncorrect\nlow\nhigh\ncorrect\n"),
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
    print("daily-ten 6 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
