#!/usr/bin/env python3
"""Daily-ten 24 Dec 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run:
- sylvester s(0)=2, s(n+1)=s(n)*(s(n)-1)+1: 2, 2*1+1=3,
  3*2+1=7, 7*6+1=43 -> inputs 0,1,2,3 give 2, 3, 7, 43.
- leonardo L(0)=L(1)=1, L(n)=L(n-1)+L(n-2)+1: 1,1,3,5,9,
  15 (=9+5+1),25,41,67 (=41+25+1),109,177 (=109+67+1)
  -> inputs 0,5,8,10 give 1, 15, 67, 177.
- narayana N(0)=0,N(1)=N(2)=1, N(n)=N(n-1)+N(n-3):
  N3=1+0=1,N4=1+1=2,N5=2+1=3,N6=3+1=4,N7=4+2=6,
  N8=6+3=9,N9=9+4=13,N10=13+6=19,N11=19+9=28,
  N12=28+13=41 -> inputs 0,6,9,12 give 0, 4, 13, 41.
- motzkin M(0)=M(1)=1, (n+2)M(n)=(2n+1)M(n-1)+3(n-1)M(n-2):
  M2=(5+3)/4=2,M3=(7*2+6)/5=4,M4=(9*4+9*2)/6=9,
  M5=(11*9+12*4)/7=147/7=21,M6=(13*21+15*9)/8=51,
  M7=(15*51+18*21)/9=127,M8=(17*127+21*51)/10=323,
  M9=(19*323+24*127)/11=835,
  M10=(21*835+27*323)/12=26256/12=2188
  -> inputs 0,5,8,10 give 1, 21, 323, 2188.
- catalan C(0)=1, C(n+1)=C(n)*2*(2n+1)/(n+2):
  1,1,2,5,14,42,132,429,1430,4862,16796
  (e.g. C5=14*2*9/6=42, C8=429*2*15/9=1430,
  C10=4862*2*19/11=16796)
  -> inputs 0,5,8,10 give 1, 42, 1430, 16796.
- bell B(0)=1, B(n+1)=sum C(n,k)B(k): B1=1,B2=1+1=2,
  B3=1+2+2=5,B4=1+3+6+5=15,B5=1+4+12+20+15=52,
  B6=1+5+20+50+75+52=203,
  B7=1+6+30+100+225+312+203=877,
  B8=1+7+42+175+525+1092+1421+877=4140,
  B9=1+8+56+280+1050+2912+5684+7016+4140=21147
  -> inputs 0,5,7,9 give 1, 52, 877, 21147.
- involution a(0)=a(1)=1, a(n)=a(n-1)+(n-1)a(n-2):
  a2=2,a3=4,a4=10,a5=10+4*4=26,a6=26+5*10=76,
  a7=76+6*26=232,a8=232+7*76=764,a9=764+8*232=2620,
  a10=2620+9*764=9496
  -> inputs 0,5,8,10 give 1, 26, 764, 9496.
- telephone T(n)=T(n-1)+(n-1)T(n-2), T(0)=T(1)=1 (same
  recurrence as involution): 1,1,2,4,10,26,76,232,764,2620
  -> inputs 1,6,7,9 give 1, 76, 232, 2620.
- fubini a(0)=1, a(n)=sum_{k<n} C(n,k)a(k): a1=1,
  a2=1+2=3,a3=1+3+9=13,a4=1+4+18+52=75,
  a5=1+5+30+130+375=541,
  a6=1+6+45+260+1125+3246=4683
  -> inputs 0,3,5,6 give 1, 13, 541, 4683.
- centralbinomial C(2n,n), step C(2i,i)=C(2i-2,i-1)*2*(2i-1)/i:
  1,2,6,20,70,252 (=70*2*9/5),924,3432,12870,48620,
  184756 (=48620*2*19/10)
  -> inputs 0,5,8,10 give 1, 252, 12870, 184756.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it remains BLOCKED — the
adopted kernel builds to 4319 words, over the Python big32
model's 4096-word instruction memory.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261224_os.py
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
    "app_sylvester": ("2\n3\n7\n43\n"),
    "app_leonardo": ("1\n15\n67\n177\n"),
    "app_narayana": ("0\n4\n13\n41\n"),
    "app_motzkin": ("1\n21\n323\n2188\n"),
    "app_catalan": ("1\n42\n1430\n16796\n"),
    "app_bell": ("1\n52\n877\n21147\n"),
    "app_involution": ("1\n26\n764\n9496\n"),
    "app_telephone": ("1\n76\n232\n2620\n"),
    "app_fubini": ("1\n13\n541\n4683\n"),
    "app_centralbinomial": ("1\n252\n12870\n184756\n"),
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
    print("daily-ten 24 Dec 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
