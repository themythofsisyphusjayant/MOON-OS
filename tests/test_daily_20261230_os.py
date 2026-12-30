#!/usr/bin/env python3
"""Daily-ten 30 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- isodious([1, 3, 7, 15]) = [1, 0, 1, 0].
- iskaprekar([45, 55, 99, 10]) = [1, 1, 1, 0].
- iskeith([197, 19, 20, 742]) = [1, 1, 0, 1].
- ishumble([49, 77, 100, 121]) = [1, 0, 1, 0].
- isperfectpower([64, 36, 72, 81]) = [1, 1, 0, 1].
- iscircularprime([197, 191, 113, 101]) = [1, 0, 1, 0].
- issophiegermain([11, 13, 23, 7]) = [1, 0, 1, 0].
- iscousinprime([3, 7, 11, 13]) = [1, 1, 0, 1].
- isadditiveprime([23, 29, 31, 43]) = [1, 1, 0, 1].
- issquaretriangular([36, 1225, 100, 15]) = [1, 1, 0, 0].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261230_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_isodious': '1\n0\n1\n0\n', 'app_iskaprekar': '1\n1\n1\n0\n', 'app_iskeith': '1\n1\n0\n1\n', 'app_ishumble': '1\n0\n1\n0\n', 'app_isperfectpower': '1\n1\n0\n1\n', 'app_iscircularprime': '1\n0\n1\n0\n', 'app_issophiegermain': '1\n0\n1\n0\n', 'app_iscousinprime': '1\n1\n0\n1\n', 'app_isadditiveprime': '1\n1\n0\n1\n', 'app_issquaretriangular': '1\n1\n0\n0\n'}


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
    print("daily-ten 30 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
