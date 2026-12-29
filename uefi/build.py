#!/usr/bin/env python3
"""Build MOON-OS x86_64 UEFI BOOTX64.EFI + bootable FAT32 EFI disk image.

Uses Qasida 2.4.0 (forge_lang) in freestanding mode to compile
uefi/kernel_core.fg -> x86_64 object code, links it with the thin
UEFI PE32+ bootstrap + macOS GOP desktop (uefi/loader.c), verifies
the PE32+ machine-code headers, and builds moonos_uefi.img.
"""
import hashlib
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(HERE, "out")


def compile_qasida_freestanding(fg_path, c_out, rename_entry=None):
    from forge_lang.parser import parse
    from forge_lang.checker import check
    from forge_lang.infer import infer_types
    from forge_lang.codegen import generate
    import re

    src = open(fg_path, "r", encoding="utf-8").read()
    prog = parse(src)
    types = check(prog, freestanding=True)
    if types is None:
        types = infer_types(prog)
    c_code = generate(prog, types, mode="fast", freestanding=True)
    # In freestanding mode Qasida marks user functions `static` — export q_* symbols
    # so loader.c can call them directly.
    c_code = c_code.replace("static long long q_", "long long q_")
    c_code = c_code.replace("static int64_t q_", "int64_t q_")
    c_code = c_code.replace("static void q_", "void q_")
    c_code = c_code.replace("static bool q_", "bool q_")
    if rename_entry:
        c_code = re.sub(r"long long qasida_main\(void\)", f"long long {rename_entry}_main(void)", c_code)
        c_code = c_code.replace("qasida_main()", f"{rename_entry}_main()")
        c_code = c_code.replace("_start", f"{rename_entry}_start")
        c_code = c_code.replace("forge_fail", f"{rename_entry}_fail")
        c_code = c_code.replace("forge_panic", f"{rename_entry}_panic")
        c_code = c_code.replace("forge_crash", f"{rename_entry}_crash")
        c_code = c_code.replace("forge_assert", f"{rename_entry}_assert")
    with open(c_out, "w", encoding="utf-8") as f:
        f.write(c_code)
    print(f"[QASIDA] {os.path.basename(fg_path)} -> {c_out} ({len(c_code)} bytes)")


def verify_pe32_plus(efi_path):
    data = open(efi_path, "rb").read()
    assert data[:2] == b"MZ", "Missing MZ header"
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe_off:pe_off + 4] == b"PE\x00\x00", "Missing PE signature"
    machine, n_secs, _, _, _, opt_sz, chars = struct.unpack_from("<HHIIIHH", data, pe_off + 4)
    assert machine == 0x8664, f"Expected AMD64 (0x8664), got 0x{machine:04X}"
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    assert magic == 0x020B, f"Expected PE32+ (0x020B), got 0x{magic:04X}"
    entry_rva = struct.unpack_from("<I", data, opt_off + 16)[0]
    subsystem = struct.unpack_from("<H", data, opt_off + 68)[0]
    assert subsystem == 10, f"Expected EFI_APPLICATION (10), got {subsystem}"
    sha = hashlib.sha256(data).hexdigest()

    secs = []
    sec_off = opt_off + opt_sz
    for i in range(n_secs):
        name = data[sec_off:sec_off + 8].rstrip(b"\x00").decode("ascii", "replace")
        vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", data, sec_off + 8)
        secs.append((name, vaddr, vsize, rsize))
        sec_off += 40

    report = [
        "MOON-OS x86_64 UEFI PE32+ Machine-Code Verification",
        "===================================================",
        f"Binary:     {efi_path}",
        f"Size:       {len(data)} bytes ({len(data)/1024:.1f} KB)",
        f"SHA-256:    {sha}",
        f"Machine:    0x{machine:04X} (x86_64 / AMD64 — Intel & AMD compatible)",
        f"Format:     PE32+ (0x{magic:04X})",
        f"Subsystem:  {subsystem} (EFI_APPLICATION)",
        f"Entry RVA:  0x{entry_rva:08X}",
        f"Sections ({n_secs}):",
    ]
    for name, vaddr, vsize, rsize in secs:
        report.append(f"  {name:<10} VA=0x{vaddr:08X}  VirtSize={vsize:7d}  RawSize={rsize:7d}")
    text = "\n".join(report) + "\n"
    open(os.path.join(OUT, "pe_verify.txt"), "w").write(text)
    print(text)
    return sha


def build_fat_image(efi_path, img_path):
    # Create a 64 MB FAT32 EFI System Partition image (superfloppy / mtools compatible with QEMU OVMF & USB)
    size_mb = 64
    with open(img_path, "wb") as f:
        f.truncate(size_mb * 1024 * 1024)
    subprocess.run(["mkfs.vfat", "-F", "32", "-n", "MOONOS", img_path], check=True)
    subprocess.run(["mmd", "-i", img_path, "::/EFI"], check=True)
    subprocess.run(["mmd", "-i", img_path, "::/EFI/BOOT"], check=True)
    subprocess.run(["mcopy", "-i", img_path, efi_path, "::/EFI/BOOT/BOOTX64.EFI"], check=True)
    print(f"[IMAGE] {img_path} ({size_mb} MB FAT32, /EFI/BOOT/BOOTX64.EFI)")


def main():
    os.makedirs(OUT, exist_ok=True)
    q_fg = os.path.join(HERE, "kernel_core.fg")
    q_c = os.path.join(OUT, "qasida_kernel.c")
    q_obj = os.path.join(OUT, "qasida_kernel.obj")
    bc_fg = os.path.join(HERE, "bitchat.fg")
    bc_c = os.path.join(OUT, "bitchat.c")
    bc_obj = os.path.join(OUT, "bitchat.obj")
    sc_fg = os.path.join(HERE, "security.fg")
    sc_c = os.path.join(OUT, "security.c")
    sc_obj = os.path.join(OUT, "security.obj")
    ed_fg = os.path.join(HERE, "ed25519.fg")
    ed_c = os.path.join(OUT, "ed25519.c")
    ed_obj = os.path.join(OUT, "ed25519.obj")
    ax_fg = os.path.join(HERE, "apps_extra.fg")
    ax_c = os.path.join(OUT, "apps_extra.c")
    ax_obj = os.path.join(OUT, "apps_extra.obj")
    p2_fg = os.path.join(HERE, "apps_pack2.fg")
    p2_c = os.path.join(OUT, "apps_pack2.c")
    p2_obj = os.path.join(OUT, "apps_pack2.obj")
    p3_fg = os.path.join(HERE, "apps_pack3.fg")
    p3_c = os.path.join(OUT, "apps_pack3.c")
    p3_obj = os.path.join(OUT, "apps_pack3.obj")
    p4_fg = os.path.join(HERE, "apps_pack4.fg")
    p4_c = os.path.join(OUT, "apps_pack4.c")
    p4_obj = os.path.join(OUT, "apps_pack4.obj")
    p5_fg = os.path.join(HERE, "apps_pack5.fg")
    p5_c = os.path.join(OUT, "apps_pack5.c")
    p5_obj = os.path.join(OUT, "apps_pack5.obj")
    dq_fg = os.path.join(HERE, "desktop_qasida.fg")
    dq_c = os.path.join(OUT, "desktop_qasida.c")
    dq_obj = os.path.join(OUT, "desktop_qasida.obj")
    qs_fg = os.path.join(HERE, "qasida_sys.fg")
    qs_c = os.path.join(OUT, "qasida_sys.c")
    qs_obj = os.path.join(OUT, "qasida_sys.obj")
    qg_fg = os.path.join(HERE, "qasida_gfx.fg")
    qg_c = os.path.join(OUT, "qasida_gfx.c")
    qg_obj = os.path.join(OUT, "qasida_gfx.obj")
    qc_fg = os.path.join(HERE, "qasida_calendar.fg")
    qc_c = os.path.join(OUT, "qasida_calendar.c")
    qc_obj = os.path.join(OUT, "qasida_calendar.obj")
    qn_fg = os.path.join(HERE, "qasida_net.fg")
    qn_c = os.path.join(OUT, "qasida_net.c")
    qn_obj = os.path.join(OUT, "qasida_net.obj")
    qx_fg = os.path.join(HERE, "qasida_x509.fg")
    qx_c = os.path.join(OUT, "qasida_x509.c")
    qx_obj = os.path.join(OUT, "qasida_x509.obj")
    qa_fg = os.path.join(HERE, "qasida_audio.fg")
    qa_c = os.path.join(OUT, "qasida_audio.c")
    qa_obj = os.path.join(OUT, "qasida_audio.obj")
    qm_fg = os.path.join(HERE, "qasida_media.fg")
    qm_c = os.path.join(OUT, "qasida_media.c")
    qm_obj = os.path.join(OUT, "qasida_media.obj")
    qp_fg = os.path.join(HERE, "qasida_p256.fg")
    qp_c = os.path.join(OUT, "qasida_p256.c")
    qp_obj = os.path.join(OUT, "qasida_p256.obj")
    l_c = os.path.join(HERE, "loader.c")
    l_obj = os.path.join(OUT, "loader.obj")
    efi = os.path.join(OUT, "BOOTX64.EFI")
    img = os.path.join(OUT, "moonos_uefi.img")

    compile_qasida_freestanding(q_fg, q_c)
    compile_qasida_freestanding(bc_fg, bc_c, rename_entry="bc")
    compile_qasida_freestanding(sc_fg, sc_c, rename_entry="sc")
    compile_qasida_freestanding(ed_fg, ed_c, rename_entry="ed")
    compile_qasida_freestanding(ax_fg, ax_c, rename_entry="ax")
    compile_qasida_freestanding(p2_fg, p2_c, rename_entry="p2")
    compile_qasida_freestanding(p3_fg, p3_c, rename_entry="p3")
    compile_qasida_freestanding(p4_fg, p4_c, rename_entry="p4")
    compile_qasida_freestanding(p5_fg, p5_c, rename_entry="p5")
    compile_qasida_freestanding(dq_fg, dq_c, rename_entry="dq")
    compile_qasida_freestanding(qs_fg, qs_c, rename_entry="qs")
    compile_qasida_freestanding(qg_fg, qg_c, rename_entry="qg")
    compile_qasida_freestanding(qc_fg, qc_c, rename_entry="qc")
    compile_qasida_freestanding(qn_fg, qn_c, rename_entry="qn")
    compile_qasida_freestanding(qx_fg, qx_c, rename_entry="qx")
    compile_qasida_freestanding(qa_fg, qa_c, rename_entry="qa")
    compile_qasida_freestanding(qm_fg, qm_c, rename_entry="qm")
    compile_qasida_freestanding(qp_fg, qp_c, rename_entry="qp")

    cflags = [
        "clang",
        "-target", "x86_64-unknown-windows",
        "-ffreestanding",
        "-fno-stack-protector",
        "-mno-red-zone",
        "-mno-stack-arg-probe",
        "-fno-builtin",
        "-mno-mmx", "-mno-sse", "-mno-sse2",
        "-O2",
        "-Wall", "-Wno-unused-function", "-Wno-unused-parameter",
        "-Wno-pointer-sign", "-Wno-parentheses-equality",
        "-Wno-void-pointer-to-int-cast",
    ]
    subprocess.run(cflags + ["-c", q_c, "-o", q_obj], check=True)
    subprocess.run(cflags + ["-c", bc_c, "-o", bc_obj], check=True)
    subprocess.run(cflags + ["-c", sc_c, "-o", sc_obj], check=True)
    subprocess.run(cflags + ["-c", ed_c, "-o", ed_obj], check=True)
    subprocess.run(cflags + ["-c", ax_c, "-o", ax_obj], check=True)
    subprocess.run(cflags + ["-c", p2_c, "-o", p2_obj], check=True)
    subprocess.run(cflags + ["-c", p3_c, "-o", p3_obj], check=True)
    subprocess.run(cflags + ["-c", p4_c, "-o", p4_obj], check=True)
    subprocess.run(cflags + ["-c", p5_c, "-o", p5_obj], check=True)
    subprocess.run(cflags + ["-c", dq_c, "-o", dq_obj], check=True)
    subprocess.run(cflags + ["-c", qs_c, "-o", qs_obj], check=True)
    subprocess.run(cflags + ["-c", qg_c, "-o", qg_obj], check=True)
    subprocess.run(cflags + ["-c", qc_c, "-o", qc_obj], check=True)
    subprocess.run(cflags + ["-c", qn_c, "-o", qn_obj], check=True)
    subprocess.run(cflags + ["-c", qx_c, "-o", qx_obj], check=True)
    subprocess.run(cflags + ["-c", qa_c, "-o", qa_obj], check=True)
    subprocess.run(cflags + ["-c", qm_c, "-o", qm_obj], check=True)
    subprocess.run(cflags + ["-c", qp_c, "-o", qp_obj], check=True)
    subprocess.run(cflags + ["-c", l_c, "-o", l_obj], check=True)

    subprocess.run([
        "lld-link",
        "/subsystem:efi_application",
        "/entry:efi_main",
        "/nodefaultlib",
        f"/out:{efi}",
        l_obj,
        q_obj,
        bc_obj,
        sc_obj,
        ed_obj,
        ax_obj,
        p2_obj,
        p3_obj,
        p4_obj,
        p5_obj,
        dq_obj,
        qs_obj,
        qg_obj,
        qc_obj,
        qn_obj,
        qx_obj,
        qa_obj,
        qm_obj,
        qp_obj,
    ], check=True)

    verify_pe32_plus(efi)
    build_fat_image(efi, img)


if __name__ == "__main__":
    main()
