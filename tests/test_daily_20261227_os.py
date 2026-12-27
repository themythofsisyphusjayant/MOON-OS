#!/usr/bin/env python3
"""Daily-ten 27 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were computed by
an independent Python reference BEFORE the first run:
- mobius mu(1)=1, mu(2)=-1, mu(6)=1, mu(30)=-1.
- liouville lambda(1)=1, lambda(2)=-1, lambda(4)=1, lambda(12)=-1.
- primeomega omega(1)=0, omega(12)=2, omega(30)=3, omega(64)=1.
- bigomega Omega(1)=0, Omega(12)=3, Omega(64)=6, Omega(72)=5.
- sopfr(1)=0, sopfr(12)=7, sopfr(30)=10, sopfr(100)=14.
- radical rad(1)=1, rad(12)=6, rad(72)=6, rad(100)=10.
- jordantotient J2(1)=1, J2(2)=3, J2(6)=24, J2(12)=96.
- dedekindpsi psi(1)=1, psi(2)=3, psi(6)=12, psi(12)=24.
- divisorcount d(1)=1, d(12)=6, d(36)=9, d(100)=9.
- divisorsum sigma(1)=1, sigma(6)=12, sigma(12)=28, sigma(28)=56.

Compiler resolution: $FORGE_PY or ~/workspace/forge-v2/forge.py.
Usage: python3 tests/test_daily_20261227_os.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FORGE_PY = os.environ.get(
    "FORGE_PY", os.path.expanduser("~/workspace/forge-v2/forge.py"))
FORGE = [sys.executable, FORGE_PY]
FAILURES = []

EXPECTED = {'app_mobius': '1\n-1\n1\n-1\n', 'app_liouville': '1\n-1\n1\n-1\n', 'app_primeomega': '0\n2\n3\n1\n', 'app_bigomega': '0\n3\n6\n5\n', 'app_sopfr': '0\n7\n10\n14\n', 'app_radical': '1\n6\n6\n10\n', 'app_jordantotient': '1\n3\n24\n96\n', 'app_dedekindpsi': '1\n3\n12\n24\n', 'app_divisorcount': '1\n6\n9\n9\n', 'app_divisorsum': '1\n12\n28\n56\n'}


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
    print("daily-ten 27 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
