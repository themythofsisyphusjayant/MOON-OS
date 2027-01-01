#!/usr/bin/env python3
"""Daily-ten 1 Jan 2027 - OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- ispalindromicprime([131, 11, 121, 103]) = [1, 1, 0, 0].
- ischenprime([5, 7, 43, 47]) = [1, 1, 0, 1].
- istrimorphic([4, 5, 7, 9]) = [1, 1, 0, 1].
- isdudeney([512, 4913, 5832, 100]) = [1, 1, 1, 0].
- ismunchausen([1, 3435, 2, 10]) = [1, 1, 0, 0].
- isbetrothed([48, 75, 220, 6]) = [1, 1, 0, 0].
- isprimorial([2, 6, 30, 10]) = [1, 1, 1, 0].
- issuperperfect([2, 4, 16, 6]) = [1, 1, 1, 0].
- ismultiperfect([120, 6, 672, 28]) = [1, 0, 1, 0].
- isamicable([220, 284, 6, 25]) = [1, 1, 0, 0].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20270101_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_ispalindromicprime': '1\n1\n0\n0\n', 'app_ischenprime': '1\n1\n0\n1\n', 'app_istrimorphic': '1\n1\n0\n1\n', 'app_isdudeney': '1\n1\n1\n0\n', 'app_ismunchausen': '1\n1\n0\n0\n', 'app_isbetrothed': '1\n1\n0\n0\n', 'app_isprimorial': '1\n1\n1\n0\n', 'app_issuperperfect': '1\n1\n1\n0\n', 'app_ismultiperfect': '1\n0\n1\n0\n', 'app_isamicable': '1\n1\n0\n0\n'}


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
    print("daily-ten 1 Jan 2027 - OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
