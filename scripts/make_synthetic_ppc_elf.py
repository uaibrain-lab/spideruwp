#!/usr/bin/env python3
"""Write a tiny big-endian PowerPC ELF32 made only of synthetic code.

It exercises the recompilation pipeline (wos_config_gen -> XenonAnalyse ->
XenonRecomp -> host compile -> run) without any game file. The code is
generated from PowerPC encodings here; nothing is copied from a game.

Layout (base 0x82000000):
  _start      li r3,0 ; addi r3,r3,40 ; addi r3,r3,2 ; blr   (r3 == 42)
  add_args    add r3,r3,r4 ; blr                               (r3 = r3 + r4)
  then the eight register save/restore helpers XenonRecomp requires.
Prints a JSON summary with the expected helper addresses.
"""
import argparse
import json
import struct
from pathlib import Path

BASE = 0x82000000
BLR = 0x4E800020


def d_form(op, rt, ra, disp):
    return (op << 26) | (rt << 21) | (ra << 16) | (disp & 0xFFFF)


def li(rt, imm):
    return d_form(14, rt, 0, imm)


def addi(rt, ra, imm):
    return d_form(14, rt, ra, imm)


def gpr(save):
    words = [d_form(62 if save else 58, 14 + i, 1, -0x98 + 8 * i) for i in range(18)]
    if save:
        words += [d_form(36, 12, 1, -8), BLR]
    else:
        words += [d_form(32, 12, 1, -8), 0x7D8803A6, BLR]
    return words


def fpr(save):
    words = [d_form(54 if save else 50, 14 + i, 12, -0x90 + 8 * i) for i in range(18)]
    return words + [BLR]


def vmx14(save):
    xo = 231 if save else 103
    words = []
    for i in range(18):
        words.append(li(11, -0x120 + 0x10 * i))
        words.append((31 << 26) | ((14 + i) << 21) | (11 << 16) | (12 << 11) | (xo << 1))
    return words + [BLR]


def vmx64(save):
    op = 0x100B61CB if save else 0x100B60CB
    words = []
    for i in range(64):
        reg = 64 + i
        words.append(li(11, -0x400 + 0x10 * i))
        words.append((op & ~((31 << 21) | 0xC)) | ((reg & 31) << 21) | (((reg >> 5) & 3) << 2))
    return words + [BLR]


def build_text():
    words = []
    symbols = {}

    def emit(name, seq):
        symbols[name] = BASE + 4 * len(words)
        words.extend(seq)

    emit("_start", [li(3, 0), addi(3, 3, 40), addi(3, 3, 2), BLR])
    emit("add_args", [(31 << 26) | (3 << 21) | (3 << 16) | (4 << 11) | (266 << 1), BLR])
    emit("restgprlr_14_address", gpr(False))
    emit("savegprlr_14_address", gpr(True))
    emit("restfpr_14_address", fpr(False))
    emit("savefpr_14_address", fpr(True))
    emit("restvmx_14_address", vmx14(False))
    emit("savevmx_14_address", vmx14(True))
    emit("restvmx_64_address", vmx64(False))
    emit("savevmx_64_address", vmx64(True))
    return b"".join(struct.pack(">I", w) for w in words), symbols


def build_pdata(symbols):
    """XenonRecomp requires a .pdata (IMAGE_CE_RUNTIME_FUNCTION) section."""
    entries = []
    for name, length in (("_start", 4), ("add_args", 2)):
        # Data bitfield: PrologLength:8, FunctionLength:22 (in words), ...
        entries.append(struct.pack(">II", symbols[name], length << 8))
    return b"".join(entries)


def build_elf():
    text, symbols = build_text()
    pdata = build_pdata(symbols)
    shstr = b"\0.text\0.shstrtab\0.pdata\0"
    ehsize, phsize, shsize = 52, 32, 40
    text_off = 0x100
    pdata_off = text_off + len(text)
    pdata_addr = BASE + len(text)
    shstr_off = pdata_off + len(pdata)
    sh_off = (shstr_off + len(shstr) + 3) & ~3
    out = bytearray(sh_off + 4 * shsize)
    ident = b"\x7fELF" + bytes([1, 2, 1]) + bytes(9)  # ELF32, big-endian, v1
    struct.pack_into(">16sHHIIIIIHHHHHH", out, 0, ident, 2, 20, 1, symbols["_start"],
                     ehsize, sh_off, 0, ehsize, phsize, 1, shsize, 4, 2)
    load_size = len(text) + len(pdata)
    struct.pack_into(">IIIIIIII", out, ehsize, 1, text_off, BASE, BASE, load_size, load_size, 5, 4)
    out[text_off:text_off + len(text)] = text
    out[pdata_off:pdata_off + len(pdata)] = pdata
    out[shstr_off:shstr_off + len(shstr)] = shstr
    # [0] null, [1] .text (ALLOC|EXECINSTR), [2] .shstrtab, [3] .pdata (ALLOC)
    struct.pack_into(">IIIIIIIIII", out, sh_off + shsize, 1, 1, 6, BASE, text_off, len(text), 0, 0, 4, 0)
    struct.pack_into(">IIIIIIIIII", out, sh_off + 2 * shsize, 7, 3, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0)
    struct.pack_into(">IIIIIIIIII", out, sh_off + 3 * shsize, 17, 1, 2, pdata_addr, pdata_off, len(pdata), 0, 0, 4, 0)
    return bytes(out), symbols


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", help="Where to write the synthetic ELF")
    args = parser.parse_args()
    data, symbols = build_elf()
    Path(args.output).write_bytes(data)
    print(json.dumps({k: f"0x{v:08X}" for k, v in symbols.items()}, indent=2))


if __name__ == "__main__":
    main()
