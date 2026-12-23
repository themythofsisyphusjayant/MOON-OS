#!/usr/bin/env python3
"""Daily-ten 23 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (lazycaterer 1, 4, 16, 56; cakenumber 1, 8,
26, 176; jacobsthal 0, 11, 341, 10923; pell 0, 29, 408, 2378;
tribonacci 0, 13, 81, 504; perrin 3, 7, 17, 51; padovan 1, 5,
12, 37; primorial 2, 30, 2310, 30030; doublefactorial 1, 15,
945, 3840; subfactorial 1, 9, 265, 1854).

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261223_os.py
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
    "app_lazycaterer": ("1\n4\n16\n56\n"),
    "app_cakenumber": ("1\n8\n26\n176\n"),
    "app_jacobsthal": ("0\n11\n341\n10923\n"),
    "app_pell": ("0\n29\n408\n2378\n"),
    "app_tribonacci": ("0\n13\n81\n504\n"),
    "app_perrin": ("3\n7\n17\n51\n"),
    "app_padovan": ("1\n5\n12\n37\n"),
    "app_primorial": ("2\n30\n2310\n30030\n"),
    "app_doublefactorial": ("1\n15\n945\n3840\n"),
    "app_subfactorial": ("1\n9\n265\n1854\n"),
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
    print("daily-ten 23 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
