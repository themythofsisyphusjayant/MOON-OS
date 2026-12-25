#!/usr/bin/env python3
"""Daily-ten 25 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run:
- lucas L(0)=2,L(1)=1,L(n)=L(n-1)+L(n-2): 2,1,3,4,7,11,18,
  29,47,76,123 -> inputs 0,5,8,10 give 2, 11, 47, 123.
- mersenne M(n)=2^n-1: 2^0-1=0, 2^5-1=31, 2^8-1=255,
  2^10-1=1023 -> inputs 0,5,8,10 give 0, 31, 255, 1023.
- fermat F(n)=2^(2^n)+1: F0=2^1+1=3, F1=2^2+1=5,
  F2=2^4+1=17, F4=2^16+1=65537
  -> inputs 0,1,2,4 give 3, 5, 17, 65537.
- derangement !0=1,!1=0,!n=(n-1)(!(n-1)+!(n-2)): !2=1,!3=2,
  !4=3*(2+1)=9,!5=4*(9+2)=44,!6=5*(44+9)=265,
  !7=6*(265+44)=1854,!8=7*(1854+265)=14833
  -> inputs 0,5,7,8 give 1, 44, 1854, 14833.
- partition p(n): 1,1,2,3,5,7,11,15,22,30,42
  (p5: 5,4+1,3+2,3+1+1,2+2+1,2+1+1+1,1+1+1+1+1 = 7)
  -> inputs 0,5,8,10 give 1, 7, 22, 42.
- stirling2 S(n,k)=k*S(n-1,k)+S(n-1,k-1): S(5,2)=2*7+1=15,
  S(6,3)=3*25+15=90, S(8,4)=4*350+301=1701
  -> (0,0),(5,2),(6,3),(8,4) give 1, 15, 90, 1701.
- eulerian A(n,m)=(n-m)A(n-1,m-1)+(m+1)A(n-1,m), rows
  1 / 1,1 / 1,4,1 / 1,11,11,1 / 1,26,66,26,1 /
  1,57,302,302,57,1 (A(5,2)=3*11+3*11=66,
  A(6,2)=4*26+3*66=302)
  -> (1,0),(4,1),(5,2),(6,2) give 1, 11, 66, 302.
- stern s(0)=0,s(1)=1,s(2n)=s(n),s(2n+1)=s(n)+s(n+1):
  0,1,1,2,1,3,2,3,1,4,3,5 -> inputs 0,5,9,11 give 0,3,4,5.
- hyperfactorial H(n)=prod k^k: H0=1,H2=1*4=4,
  H3=4*27=108,H4=108*256=27648
  -> inputs 0,2,3,4 give 1, 4, 108, 27648.
- octahedral n(2n^2+1)/3: 0, 3*19/3=19, 5*51/3=85,
  7*99/3=231 -> inputs 0,3,5,7 give 0, 19, 85, 231.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261225_os.py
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
    "app_lucas": ("2\n11\n47\n123\n"),
    "app_mersenne": ("0\n31\n255\n1023\n"),
    "app_fermat": ("3\n5\n17\n65537\n"),
    "app_derangement": ("1\n44\n1854\n14833\n"),
    "app_partition": ("1\n7\n22\n42\n"),
    "app_stirling2": ("1\n15\n90\n1701\n"),
    "app_eulerian": ("1\n11\n66\n302\n"),
    "app_stern": ("0\n3\n4\n5\n"),
    "app_hyperfactorial": ("1\n4\n108\n27648\n"),
    "app_octahedral": ("0\n19\n85\n231\n"),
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
                           text=True, cwd=ROOT, env=env, timeout=180,
                           check=False)
    except subprocess.TimeoutExpired:
        check(f"{name} runs", False, "TIMEOUT after 180s")
        return
    check(f"{name} runs rc=0", r.returncode == 0, r.stderr[-200:])
    check(f"{name} exact stdout", r.stdout == expected,
          "" if r.stdout == expected else f"got: {r.stdout!r}")


def main():
    print("daily-ten 25 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
