#!/usr/bin/env python3
"""Daily-ten 29 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- isdeficient([6, 8, 12, 1]) = [0, 1, 0, 1].
- issemiprime([4, 6, 12, 7]) = [1, 1, 0, 0].
- issphenic([30, 12, 42, 7]) = [1, 0, 1, 0].
- nthprime([1, 6, 10, 25]) = [2, 13, 29, 97].
- sumprimes([0, 10, 20, 100]) = [0, 17, 77, 1060].
- ispoweroftwo([1, 16, 18, 1024]) = [1, 1, 0, 1].
- iskrishnamurthy([145, 146, 40585, 10]) = [1, 0, 1, 0].
- issmithnumber([22, 27, 10, 58]) = [1, 1, 0, 1].
- isevil([0, 1, 3, 7]) = [1, 0, 1, 0].
- ispernicious([1, 3, 7, 15]) = [0, 1, 1, 0].

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261229_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_isdeficient': '0\n1\n0\n1\n', 'app_issemiprime': '1\n1\n0\n0\n', 'app_issphenic': '1\n0\n1\n0\n', 'app_nthprime': '2\n13\n29\n97\n', 'app_sumprimes': '0\n17\n77\n1060\n', 'app_ispoweroftwo': '1\n1\n0\n1\n', 'app_iskrishnamurthy': '1\n0\n1\n0\n', 'app_issmithnumber': '1\n1\n0\n1\n', 'app_isevil': '1\n0\n1\n0\n', 'app_ispernicious': '0\n1\n1\n0\n'}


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
    print("daily-ten 29 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
