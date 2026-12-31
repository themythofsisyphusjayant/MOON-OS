#!/usr/bin/env python3
"""Daily-ten 31 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- isemirp([13, 11, 17, 19]) = [1, 0, 1, 0].
- istwinprime([11, 13, 17, 19]) = [1, 0, 1, 0].
- issexyprime([5, 7, 13, 19]) = [1, 1, 1, 0].
- isharshad([18, 19, 21, 25]) = [1, 0, 1, 0].
- isautomorphic([5, 6, 7, 25]) = [1, 1, 0, 1].
- isneon([9, 8, 1, 2]) = [1, 0, 1, 0].
- isspy([22, 23, 1124, 111]) = [1, 0, 1, 0].
- isduck([101, 111, 100, 123]) = [1, 0, 1, 0].
- ispronic([12, 14, 20, 25]) = [1, 0, 1, 0].
- isfactorialnumber([24, 25, 120, 100]) = [1, 0, 1, 0].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261231_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_isemirp': '1\n0\n1\n0\n', 'app_istwinprime': '1\n0\n1\n0\n', 'app_issexyprime': '1\n1\n1\n0\n', 'app_isharshad': '1\n0\n1\n0\n', 'app_isautomorphic': '1\n1\n0\n1\n', 'app_isneon': '1\n0\n1\n0\n', 'app_isspy': '1\n0\n1\n0\n', 'app_isduck': '1\n0\n1\n0\n', 'app_ispronic': '1\n0\n1\n0\n', 'app_isfactorialnumber': '1\n0\n1\n0\n'}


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
    print("daily-ten 31 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
