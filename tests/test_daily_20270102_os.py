#!/usr/bin/env python3
"""Daily-ten 2 Jan 2027 - OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- issafeprime([7, 11, 13, 23]) = [1, 1, 0, 1].
- isbalancedprime([5, 53, 7, 11]) = [1, 1, 0, 0].
- isstrongprime([11, 17, 5, 7]) = [1, 1, 0, 0].
- issuperprime([3, 11, 7, 13]) = [1, 1, 0, 0].
- isrighttruncatableprime([239, 293, 27, 251]) = [1, 1, 0, 0].
- islefttruncatableprime([317, 113, 131, 239]) = [1, 1, 0, 0].
- isfactorialprime([7, 23, 719, 11]) = [1, 1, 1, 0].
- isprimorialprime([7, 29, 31, 11]) = [1, 1, 1, 0].
- isrefactorable([9, 18, 10, 14]) = [1, 1, 0, 0].
- iszuckerman([12, 24, 14, 26]) = [1, 1, 0, 0].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20270102_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_issafeprime': '1\n1\n0\n1\n', 'app_isbalancedprime': '1\n1\n0\n0\n', 'app_isstrongprime': '1\n1\n0\n0\n', 'app_issuperprime': '1\n1\n0\n0\n', 'app_isrighttruncatableprime': '1\n1\n0\n0\n', 'app_islefttruncatableprime': '1\n1\n0\n0\n', 'app_isfactorialprime': '1\n1\n1\n0\n', 'app_isprimorialprime': '1\n1\n1\n0\n', 'app_isrefactorable': '1\n1\n0\n0\n', 'app_iszuckerman': '1\n1\n0\n0\n'}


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
    print("daily-ten 2 Jan 2027 - OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
