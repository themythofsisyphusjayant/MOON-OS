#!/usr/bin/env python3
"""End-to-end test for Step 1: hierarchical RAMFS + interactive Qasida shell.

Builds examples/os/kernel_ramfs_shell.fg freestanding for big32 (RV32IMAC,
100% Qasida, zero C loader), verifies the assembled machine-code .hex fits
inside big32's 4096-word (16 KB) instruction memory, runs it on tools/model.py,
and checks the exact UART transcript, halt state, and DMEM inode/block state.
"""
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def _qasida_cmd():
    found = shutil.which("qasida")
    if found:
        return [found]
    env = os.environ.get("QASIDA_BIN")
    if env:
        return [sys.executable, env] if env.endswith(".py") else [env]
    raise SystemExit(
        "qasida compiler not found: `pip install qasida` or set "
        "QASIDA_BIN to a qasida binary / forge.py path (see README.md).")


QASIDA = _qasida_cmd()
MODEL = os.path.join(ROOT, "tools", "model.py")
SRC = "examples/os/kernel_ramfs_shell.fg"
FAILURES = []

SESSION = (
    "HELP\n"
    "PWD\n"
    "LS\n"
    "MKDIR docs\n"
    "MKDIR docs\n"
    "mkdir notes\n"
    "CD docs\n"
    "PWD\n"
    "MKDIR sub\n"
    "WRITE hello.txt Hello from MOON-OS\n"
    "CAT hello.txt\n"
    "LS\n"
    "WRITE hello.txt Updated!\n"
    "CAT hello.txt\n"
    "CD sub\n"
    "PWD\n"
    "WRITE note.txt Deep file\n"
    "CD ..\n"
    "PWD\n"
    "RM sub\n"
    "CD sub\n"
    "RM note.txt\n"
    "CD ..\n"
    "RM sub\n"
    "STAT\n"
    "CD /\n"
    "WRITE reuse.txt Block reused\n"
    "STAT\n"
    "CAT missing.txt\n"
    "CD missing\n"
    "CD reuse.txt\n"
    "CAT docs\n"
    "BADCMD\n"
    "LS\n"
    "QUIT\n"
)

EXPECTED = (
    "MOON-OS RAMFS\n"
    "/> HELP\n"
    "LS CD CAT WRITE RM MKDIR PWD STAT HELP QUIT\n"
    "/> PWD\n"
    "/\n"
    "/> LS\n"
    "(empty)\n"
    "/> MKDIR docs\n"
    "OK\n"
    "/> MKDIR docs\n"
    "ERR:EXIST\n"
    "/> mkdir notes\n"
    "OK\n"
    "/> CD docs\n"
    "/docs> PWD\n"
    "/docs\n"
    "/docs> MKDIR sub\n"
    "OK\n"
    "/docs> WRITE hello.txt Hello from MOON-OS\n"
    "OK\n"
    "/docs> CAT hello.txt\n"
    "Hello from MOON-OS\n"
    "/docs> LS\n"
    "D sub\n"
    "F hello.txt 18\n"
    "/docs> WRITE hello.txt Updated!\n"
    "OK\n"
    "/docs> CAT hello.txt\n"
    "Updated!\n"
    "/docs> CD sub\n"
    "/docs/sub> PWD\n"
    "/docs/sub\n"
    "/docs/sub> WRITE note.txt Deep file\n"
    "OK\n"
    "/docs/sub> CD ..\n"
    "/docs> PWD\n"
    "/docs\n"
    "/docs> RM sub\n"
    "ERR:NOTEMPTY\n"
    "/docs> CD sub\n"
    "/docs/sub> RM note.txt\n"
    "OK\n"
    "/docs/sub> CD ..\n"
    "/docs> RM sub\n"
    "OK\n"
    "/docs> STAT\n"
    "I:4/32 B:1/32 F:1\n"
    "/docs> CD /\n"
    "/> WRITE reuse.txt Block reused\n"
    "OK\n"
    "/> STAT\n"
    "I:5/32 B:2/32 F:0\n"
    "/> CAT missing.txt\n"
    "ERR:NOENT\n"
    "/> CD missing\n"
    "ERR:NOENT\n"
    "/> CD reuse.txt\n"
    "ERR:NOTDIR\n"
    "/> CAT docs\n"
    "ERR:ISDIR\n"
    "/> BADCMD\n"
    "ERR:CMD\n"
    "/> LS\n"
    "D docs\n"
    "D notes\n"
    "F reuse.txt 12\n"
    "/> QUIT\n"
    "BYE\n"
)


def check(name, cond, detail=""):
    print(f"  {'PASS' if cond else 'FAIL'} {name} {detail}")
    if not cond:
        FAILURES.append(name)


def word(dmem, a):
    return (dmem[a] | (dmem[a + 1] << 8) |
            (dmem[a + 2] << 16) | (dmem[a + 3] << 24))


def main():
    print("Step 1: RAMFS + interactive Qasida shell (big32 model)")
    with tempfile.TemporaryDirectory() as td:
        out = os.path.join(td, "kernel_ramfs_shell")
        r = subprocess.run(
            QASIDA + ["build", "--target", "big32", "--freestanding",
                      "-o", out, SRC],
            capture_output=True, text=True, cwd=ROOT)
        check("builds freestanding big32", r.returncode == 0, r.stderr[-300:])
        hex_path = out + ".hex"
        if not os.path.exists(hex_path):
            print("FAIL missing .hex (set BIG32_DIR)")
            return 1
        lines = [ln.strip() for ln in open(hex_path) if ln.strip()]
        valid_hex = all(re.fullmatch(r"[0-9a-fA-F]{8}", ln) for ln in lines)
        check("machine-code .hex valid 32-bit words", valid_hex, f"({len(lines)} words)")
        check("fits big32 4096-word IMEM", 0 < len(lines) <= 4096,
              f"({len(lines)}/4096 words, {4096 - len(lines)} free)")

        spec = importlib.util.spec_from_file_location("big32model", MODEL)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        res = mod.run(hex_path, input_bytes=SESSION.encode("ascii"))
        uart = res["uart"].decode("utf-8", "replace")
        check("halts cleanly", res["halted"] is True)
        if uart != EXPECTED:
            check("exact transcript", False, f"got len={len(uart)} exp len={len(EXPECTED)}")
            print("--- DIFF (first mismatch) ---")
            for i, (a, b) in enumerate(zip(EXPECTED.splitlines(), uart.splitlines())):
                if a != b:
                    print(f"line {i+1}: exp={a!r} got={b!r}")
                    break
            print("--- FULL UART ---")
            print(uart)
        else:
            check("exact transcript", True, f"({len(uart.splitlines())} lines)")

        d = res["dmem"]
        check("cwd back at root (0)", word(d, 0x8000) == 0)
        check("free-list head empty (0xFFFFFFFF)", word(d, 0x8004) == 0xFFFFFFFF)
        check("bump block count == 2 (block reclaimed & reused)", word(d, 0x8008) == 2,
              str(word(d, 0x8008)))
        used_inodes = sum(1 for i in range(32) if word(d, 0x8200 + i * 32) != 0)
        check("active inodes == 5 (/, docs, notes, hello.txt, reuse.txt)",
              used_inodes == 5, str(used_inodes))

    print(f"\n{len(FAILURES)} failure(s): {FAILURES}")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
