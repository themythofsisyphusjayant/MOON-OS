#!/usr/bin/env python3
"""Daily-ten 26 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run:
- recaman 0,1,3,6,2,7,13,20,12,21 -> 0,5,7,9 give 0,7,20,21.
- aliquot s(1)=0, s(6)=6, s(12)=16, s(28)=28.
- centeredtriangular 3n(n-1)/2+1: 1,2,3,5 give 1,4,10,31.
- icosahedral n(5n^2-5n+2)/2: 0,2,3,4 give 0,12,48,124.
- dodecahedral n(3n-1)(3n-2)/2: 0,2,3,4 give 0,20,84,220.
- cuboctahedral (10n^3-15n^2+11n-3)/3: 1,2,3,4 give 1,13,55,147.
- truncatedoctahedral 16n^3-33n^2+24n-6: 1,2,3,4 give
  1,38,201,586.
- stellaoctangula n(2n^2-1): 0,2,3,5 give 0,14,51,245.
- eulerzigzag 1,1,1,2,5,16,61: 0,3,5,6 give 1,2,16,61.
- primepi pi(0)=0, pi(10)=4, pi(50)=15, pi(100)=25.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) remains BLOCKED — 4319 words over the Python
big32 model's 4096-word instruction memory.

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261226_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_recaman': '0\n7\n20\n21\n', 'app_aliquot': '0\n6\n16\n28\n', 'app_centeredtriangular': '1\n4\n10\n31\n', 'app_icosahedral': '0\n12\n48\n124\n', 'app_dodecahedral': '0\n20\n84\n220\n', 'app_cuboctahedral': '1\n13\n55\n147\n', 'app_truncatedoctahedral': '1\n38\n201\n586\n', 'app_stellaoctangula': '0\n14\n51\n245\n', 'app_eulerzigzag': '1\n2\n16\n61\n', 'app_primepi': '0\n4\n15\n25\n'}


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
                           text=True, cwd=ROOT, env=env, timeout=180,
                           check=False)
    except subprocess.TimeoutExpired:
        check(f"{name} runs", False, "TIMEOUT after 180s")
        return
    check(f"{name} runs rc=0", r.returncode == 0, r.stderr[-200:])
    check(f"{name} exact stdout", r.stdout == expected,
          "" if r.stdout == expected else f"got: {r.stdout!r}")


def main():
    print("daily-ten 26 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
