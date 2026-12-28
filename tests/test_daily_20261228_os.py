#!/usr/bin/env python3
"""Daily-ten 28 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- carmichael([1, 8, 15, 100]) = [1, 2, 4, 20].
- squarefree([1, 6, 12, 30]) = [1, 1, 0, 1].
- largestprimefactor([1, 12, 100, 97]) = [1, 3, 5, 97].
- smallestprimefactor([1, 12, 35, 97]) = [1, 2, 5, 97].
- nextprime([1, 10, 11, 100]) = [2, 11, 13, 101].
- prevprime([2, 3, 10, 100]) = [0, 2, 7, 97].
- divisorsumsq([1, 6, 12, 10]) = [1, 50, 210, 130].
- divisorproduct([1, 6, 12, 7]) = [1, 36, 1728, 7].
- isabundant([12, 28, 6, 18]) = [1, 0, 0, 1].
- isperfect([6, 28, 12, 496]) = [1, 1, 0, 1].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261228_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_carmichael': '1\n2\n4\n20\n', 'app_squarefree': '1\n1\n0\n1\n', 'app_largestprimefactor': '1\n3\n5\n97\n', 'app_smallestprimefactor': '1\n2\n5\n97\n', 'app_nextprime': '2\n11\n13\n101\n', 'app_prevprime': '0\n2\n7\n97\n', 'app_divisorsumsq': '1\n50\n210\n130\n', 'app_divisorproduct': '1\n36\n1728\n7\n', 'app_isabundant': '1\n0\n0\n1\n', 'app_isperfect': '1\n1\n0\n1\n'}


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
    print("daily-ten 28 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
