#!/usr/bin/env python3
"""Daily-ten 29 Nov 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run, from the intended fixed inputs, and each
app was verified individually by the coordinator first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov, unified alone builds
to 3825 words now, so the block stands). Terminal in a window
and the Notes app are already in the tree (kernel_term.fg,
kernel_notes.fg); the standalone lifetime2 kernel passes 5/5
on the model. See coordinator plan
~/workspace/blackmoon-iso/daily-20261129/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261129_os.py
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
    "app_file": ("README.md: ASCII text\n"
                 "photo.png: PNG image data\n"
                 "app.elf: ELF 64-bit LSB executable\n"
                 "data.csv: CSV text\n"
                 "notes.txt: ASCII text\n"
                 "kernel.bin: data\n"
                 "script.fg: Qasida source\n"
                 "archive.tar: POSIX tar archive\n"
                 "8 files, 4 text, 1 image, 1 executable, 1 archive, 1 data\n"
                 "photo.png: PNG image data\n"
                 "missing.xyz: cannot open (No such file or directory)\n"),
    "app_host": ("localhost has address 127.0.0.1\n"
                 "imsec.ac.in has address 103.21.164.5\n"
                 "github.com has address 140.82.121.4\n"
                 "kaggle.com has address 104.18.32.7\n"
                 "uopeople.edu has address 104.26.10.12\n"
                 "example.com has address 93.184.216.34\n"
                 "6 hosts, 1 local, 5 remote\n"
                 "github.com has address 140.82.121.4\n"
                 "nosuch.invalid: Host not found\n"),
    "app_ipcs": ("------ Shared Memory Segments --------\n"
                 "key        shmid      owner      perms      bytes      nattch     status\n"
                 "0x00000000 0          jayant     600        4096       1\n"
                 "0x00001234 1          jayant     644        8192       2\n"
                 "------ Semaphore Arrays --------\n"
                 "key        semid      owner      perms      nsems\n"
                 "0x00005678 0          jayant     600        3\n"
                 "------ Message Queues --------\n"
                 "key        msqid      owner      perms      used-bytes messages\n"
                 "0x00009abc 0          jayant     644        0          0\n"
                 "2 shm, 1 sem, 1 msg\n"),
    "app_lastb": ("root tty1 192.168.1.10 Nov 28 09:14\n"
                  "admin tty2 10.0.0.5 Nov 28 09:31\n"
                  "jayant tty1 192.168.1.20 Nov 28 10:02\n"
                  "root tty3 203.0.113.7 Nov 29 08:47\n"
                  "guest tty2 10.0.0.9 Nov 29 09:05\n"
                  "5 failed logins, 2 root, 1 admin, 1 jayant, 1 guest\n"
                  "root: 2 failed logins\n"
                  "nobody: 0 failed logins\n"),
    "app_ldd": ("\tlibm.so.6 => /lib/x86_64-linux-gnu/libm.so.6 (0x00007f1a2b3c4000)\n"
                "\tlibssl.so.3 => /lib/x86_64-linux-gnu/libssl.so.3 (0x00007f1a2b2a1000)\n"
                "\tlibcrypto.so.3 => /lib/x86_64-linux-gnu/libcrypto.so.3 (0x00007f1a2b0000000)\n"
                "\tlibc.so.6 => /lib/x86_64-linux-gnu/libc.so.6 (0x00007f1a2ac000000)\n"
                "\t/lib64/ld-linux-x86-64.so.2 (0x00007f1a2b3e9000)\n"
                "4 shared libraries, 1 loader\n"
                "libssl.so.3 => /lib/x86_64-linux-gnu/libssl.so.3 (0x00007f1a2b2a1000)\n"
                "libmissing.so.1: not found\n"),
    "app_locate": ("/home/jayant/report.pdf\n"
                   "/home/jayant/report-draft.pdf\n"
                   "2 matches for 'report'\n"
                   "/usr/bin/qasida\n"
                   "1 match for 'qasida'\n"
                   "0 matches for 'zzz'\n"),
    "app_look": ("apple\n"
                 "application\n"
                 "apply\n"
                 "apple-pie\n"
                 "4 lines for 'app'\n"
                 "banana\n"
                 "band\n"
                 "bandwidth\n"
                 "3 lines for 'ban'\n"
                 "0 lines for 'zzz'\n"),
    "app_mktemp": ("/tmp/tmp.48151648\n"
                   "/tmp/qasida-481516.log\n"
                   "build-481516\n"
                   "3 names, 0 collisions\n"
                   "plain.txt\n"
                   "1 unchanged\n"),
    "app_nslookup": ("Server:  8.8.8.8\n"
                     "Address:  8.8.8.8#53\n"
                     "\n"
                     "Non-authoritative answer:\n"
                     "Name:  github.com\n"
                     "Address: 140.82.121.4\n"
                     "\n"
                     "Non-authoritative answer:\n"
                     "Name:  example.com\n"
                     "Address: 93.184.216.34\n"
                     "\n"
                     "** server can't find nosuch.invalid: NXDOMAIN\n"
                     "3 queries, 2 answers, 1 NXDOMAIN\n"),
    "app_sum": ("BSD hello: 36979 1\n"
                "SysV hello: 542 1\n"
                "BSD Qasida: 7276 1\n"
                "SysV Qasida: 605 1\n"
                "BSD empty: 0 0\n"
                "SysV empty: 0 0\n"
                "3 inputs, 6 checksums\n"),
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
    print("daily-ten 29 Nov 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
