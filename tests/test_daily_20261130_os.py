#!/usr/bin/env python3
"""Daily-ten 30 Nov 2026 — OS track (10 native apps).

Runs each app under `forge.py run` with BOTH compilers (hosted
default + QASIDA_COMPILER=python) and compares stdout to the
expected transcript exactly. Expected values were hand-computed
BEFORE the first run (md5/sha256 via Python hashlib; readlink /
whereis / mknod device numbers against the real system; the
rest from fixed tables), and each app was verified individually
by the coordinator first.

The OS-chain kernel slice (lifetime allocator v2 into the
unified kernel) is NOT in this file: it is BLOCKED — the adopted
kernel builds to 4319 words, over the Python big32 model's
4096-word instruction memory (measured 20 Nov 2026;
kernel_unified.fg unchanged since 19 Nov, unified alone builds
to 3825 words now, so the block stands). Terminal in a window
and the Notes app are already in the tree (kernel_term.fg,
kernel_notes.fg); the standalone lifetime2 kernel passes 5/5
on the model. See coordinator plan
~/workspace/blackmoon-iso/daily-20261130/PLAN.md.

Compiler resolution (see README.md): $FORGE_PY (a forge.py
checkout) or the default ~/workspace/forge-v2/forge.py.

Usage:
  python3 tests/test_daily_20261130_os.py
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
    "app_md5sum": ("d41d8cd98f00b204e9800998ecf8427e  (empty)\n"
                   "900150983cd24fb0d6963f7d28e17f72  abc\n"
                   "5d41402abc4b2a76b9719d911017c592  hello\n"
                   "eec209a58785fb2936b81684ee6df691  Qasida\n"
                   "9e107d9d372bb6826bd81d3542a419d6  The quick brown fox jumps over the lazy dog\n"
                   "5 inputs, 5 checksums\n"),
    "app_sha256sum": ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  (empty)\n"
                      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  abc\n"
                      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824  hello\n"
                      "71e13c172020d75eda47b3c01a335c3760acb003eb2850a8a3bd48d806006334  Qasida\n"
                      "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592  The quick brown fox jumps over the lazy dog\n"
                      "5 inputs, 5 checksums\n"),
    "app_readlink": ("dash\n"
                     "python3.12\n"
                     "gcc-13\n"
                     "/etc/alternatives/awk\n"
                     "/etc/alternatives/editor\n"
                     "readlink: /bin/cat: not a symbolic link\n"
                     "5 links resolved, 1 error\n"),
    "app_realpath": ("/home/user/docs/report.txt\n"
                     "/home/user/docs/notes.txt\n"
                     "/etc/passwd\n"
                     "/usr/lib/x86_64-linux-gnu\n"
                     "/a/d\n"
                     "/home/user/relative/file.txt\n"
                     "6 paths resolved\n"),
    "app_whereis": ("ls: /usr/bin/ls /usr/share/man/man1/ls.1.gz\n"
                    "cat: /usr/bin/cat /usr/share/man/man1/cat.1.gz\n"
                    "gcc: /usr/bin/gcc /usr/share/man/man1/gcc.1.gz\n"
                    "python3: /usr/bin/python3 /usr/share/man/man1/python3.1.gz\n"
                    "grep: /usr/bin/grep /usr/share/man/man1/grep.1.gz\n"
                    "5 commands located\n"
                    "nosuchcmd123:\n"),
    "app_install": ("install: src/app.bin -> /usr/local/bin/app.bin (mode 0755)\n"
                    "install: src/app.conf -> /etc/app/app.conf (mode 0644)\n"
                    "install: src/helper.sh -> /usr/local/bin/helper.sh (mode 0755)\n"
                    "install: src/data.txt -> /usr/share/app/data.txt (mode 0644)\n"
                    "install: src/secret.key -> /etc/app/secret.key (mode 0600)\n"
                    "5 files installed\n"),
    "app_mkfifo": ("mkfifo: created /tmp/pipe-a (mode 0644)\n"
                   "mkfifo: created /tmp/pipe-b (mode 0600)\n"
                   "mkfifo: created /var/run/app.pipe (mode 0644)\n"
                   "mkfifo: created /home/user/data.fifo (mode 0666)\n"
                   "mkfifo: /tmp/pipe-a: File exists\n"
                   "4 fifos created, 1 error\n"),
    "app_mknod": ("mknod: created /dev/null (c 1, 3)\n"
                  "mknod: created /dev/zero (c 1, 5)\n"
                  "mknod: created /dev/urandom (c 1, 9)\n"
                  "mknod: created /dev/tty (c 5, 0)\n"
                  "mknod: created /dev/loop0 (b 7, 0)\n"
                  "mknod: /dev/bogus: invalid device type 'x'\n"
                  "5 nodes created, 1 error\n"),
    "app_passwd": ("root P 45 0 99999 7 -1\n"
                   "jayant P 12 0 90 7 -1\n"
                   "guest L 200 0 99999 7 -1\n"
                   "nobody NP 0 0 99999 7 -1\n"
                   "daemon L 365 0 99999 7 -1\n"
                   "5 accounts: 2 usable, 2 locked, 1 no password\n"
                   "passwd: user 'nosuchuser' does not exist\n"),
    "app_chsh": ("chsh: changed shell for root to /bin/bash\n"
                 "chsh: changed shell for jayant to /bin/zsh\n"
                 "chsh: /bin/false: not listed in /etc/shells\n"
                 "chsh: /bin/nonexistent-shell: not listed in /etc/shells\n"
                 "chsh: /usr/bin/fish: not listed in /etc/shells\n"
                 "2 shells changed, 3 errors\n"),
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
    print("daily-ten 30 Nov 2026 — OS track (10 apps x 2 compilers)")
    for name, expected in EXPECTED.items():
        print(f"{name} (hosted):")
        run_one(name, expected, {})
        print(f"{name} (python):")
        run_one(name, expected, {"QASIDA_COMPILER": "python"})
    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
