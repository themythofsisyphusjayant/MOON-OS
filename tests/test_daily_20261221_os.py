#!/usr/bin/env python3
"""Daily-ten 21 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (icosihenagonal 1, 21, 195, 865;
icosidigonal 1, 22, 205, 910; twelfth powers 1, 4096, 531441,
16777216; seconds/hours/kilometres/millimetres/centilitres/
decilitres/hectograms each 0, 1, 2, 10 for inputs just below,
at, twice, and ten times the unit divisor).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261221_os.py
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
    "app_icosihenagonal": ("1\n21\n195\n865\n"),
    "app_icosidigonal": ("1\n22\n205\n910\n"),
    "app_twelfthpower": ("1\n4096\n531441\n16777216\n"),
    "app_seconds": ("0\n1\n2\n10\n"),
    "app_hours": ("0\n1\n2\n10\n"),
    "app_kilometres": ("0\n1\n2\n10\n"),
    "app_millimetres": ("0\n1\n2\n10\n"),
    "app_centilitres": ("0\n1\n2\n10\n"),
    "app_decilitres": ("0\n1\n2\n10\n"),
    "app_hectograms": ("0\n1\n2\n10\n"),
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
    print("daily-ten 21 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
