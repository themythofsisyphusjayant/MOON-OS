#!/usr/bin/env python3
"""Daily-ten 15 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed BEFORE the first run (heptagonal 1, 7, 55, 235; octagonal 1, 8, 65, 280; centuries 0, 1, 5, 20; millennia 0, 1, 2, 10; reams 0, 500, 1000, 5000; quires 0, 24, 48, 240; stones 0, 1, 2, 10; furlongs 0, 1, 2, 10; leagues 0, 1, 2, 10; sixth powers 1, 64, 729, 4096).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261215_os.py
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
    "app_heptagonal": ("1\n7\n55\n235\n"),
    "app_octagonal": ("1\n8\n65\n280\n"),
    "app_centuries": ("0\n1\n5\n20\n"),
    "app_millennia": ("0\n1\n2\n10\n"),
    "app_reams": ("0\n500\n1000\n5000\n"),
    "app_quires": ("0\n24\n48\n240\n"),
    "app_stones": ("0\n1\n2\n10\n"),
    "app_furlongs": ("0\n1\n2\n10\n"),
    "app_leagues": ("0\n1\n2\n10\n"),
    "app_sixthpower": ("1\n64\n729\n4096\n"),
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
    print("daily-ten 15 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
