#!/usr/bin/env python3
"""Daily-ten 18 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (pentadecagonal 1, 15, 135, 595;
hexadecagonal 1, 16, 145, 640; ninth powers 1, 512, 19683,
262144; gallons 0, 1, 2, 10; quarts 0, 1, 2, 10; firkins
0, 1, 2, 10; hogsheads 0, 1, 2, 10; yards 0, 1, 2, 10;
miles 0, 1, 2, 10; pounds 0, 1, 2, 10).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261218_os.py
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
    "app_pentadecagonal": ("1\n15\n135\n595\n"),
    "app_hexadecagonal": ("1\n16\n145\n640\n"),
    "app_ninthpower": ("1\n512\n19683\n262144\n"),
    "app_gallons": ("0\n1\n2\n10\n"),
    "app_quarts": ("0\n1\n2\n10\n"),
    "app_firkins": ("0\n1\n2\n10\n"),
    "app_hogsheads": ("0\n1\n2\n10\n"),
    "app_yards": ("0\n1\n2\n10\n"),
    "app_miles": ("0\n1\n2\n10\n"),
    "app_pounds": ("0\n1\n2\n10\n"),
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
    print("daily-ten 18 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
