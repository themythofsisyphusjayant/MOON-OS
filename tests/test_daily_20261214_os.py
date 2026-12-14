#!/usr/bin/env python3
"""Daily-ten 14 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (pentagonal 1, 5, 35, 145; hexagonal
1, 6, 45, 190; decades 0, 1, 5, 10; fortnights 0, 1, 2, 10;
quarters 0, 1, 4, 8; scores 0, 1, 2, 5; gross 0, 1, 2, 10;
baker's dozens 0, 13, 26, 130; leap approx 0, 1, 25, 100;
fifth powers 1, 32, 243, 1024).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261214_os.py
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
    "app_pentagonal": ("1\n5\n35\n145\n"),
    "app_hexagonal": ("1\n6\n45\n190\n"),
    "app_decades": ("0\n1\n5\n10\n"),
    "app_fortnights": ("0\n1\n2\n10\n"),
    "app_quarters": ("0\n1\n4\n8\n"),
    "app_scores": ("0\n1\n2\n5\n"),
    "app_gross": ("0\n1\n2\n10\n"),
    "app_bakersdozen": ("0\n13\n26\n130\n"),
    "app_leapapprox": ("0\n1\n25\n100\n"),
    "app_fifthpower": ("1\n32\n243\n1024\n"),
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
    print("daily-ten 14 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
