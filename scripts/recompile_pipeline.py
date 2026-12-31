#!/usr/bin/env python3
"""Cross-platform XenonRecomp pipeline for Spider-Man: Web of Shadows.

Two modes, both writing ONLY to a work folder outside the repository:

  synthetic  Proves the toolchain end to end with a generated ELF that holds
             no game code: wos_config_gen -> XenonAnalyse -> XenonRecomp ->
             host compile -> run (expects SYNTHETIC_RECOMP_E2E_OK).

  game       Runs on the operator's own legal copy: checks the XEX (Title ID,
             and SHA-256 when given), writes the TOML with wos_config_gen
             (applying an optional XEXP), runs XenonAnalyse on the image that
             will be recompiled, runs XenonRecomp, verifies that fresh C++ was
             produced and, with --compile-check, compiles every generated
             translation unit to an object file. It does not link or run the
             game; that needs the kernel/runtime layer (gate G1).

Generated C++ is derived from the game and must never be committed.

Examples:
  python scripts/recompile_pipeline.py synthetic --toolchain /tmp/tc
  python scripts/recompile_pipeline.py game --toolchain /tmp/tc \
      --xex /privado/default.xex --work /privado/wos-work --compile-check
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts"))
from inspect_xex_metadata import inspect_xex  # noqa: E402

TITLE_ID = "41560815"
# Revision inspected privately on 2026-11-19..22 (see docs/arquivo/STATE.md). Other
# revisions may work but must be confirmed explicitly with --sha256 any.
KNOWN_SHA256 = "3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c"
REQUIRED_OUTPUTS = ("ppc_config.h", "ppc_context.h", "ppc_recomp_shared.h", "ppc_func_mapping.cpp")


class PipelineError(RuntimeError):
    pass


def outside_repo(path: Path, what: str) -> Path:
    resolved = path.resolve()
    if resolved == REPO or REPO in resolved.parents:
        raise PipelineError(f"{what} must be outside the repository: {resolved}")
    return resolved


class Toolchain:
    def __init__(self, root: Path):
        build = root / "build"
        self.root = root
        self.analyse = build / "xenonrecomp" / "XenonAnalyse" / exe("XenonAnalyse")
        self.recomp = build / "xenonrecomp" / "XenonRecomp" / exe("XenonRecomp")
        self.config_gen = build / exe("wos_config_gen")
        self.context_header = root / "xenonrecomp" / "XenonUtils" / "ppc_context.h"
        self.simde = root / "xenonrecomp" / "thirdparty" / "simde"
        missing = [p for p in (self.analyse, self.recomp, self.config_gen, self.context_header) if not p.exists()]
        if missing:
            raise PipelineError(
                "toolchain incomplete (run scripts/build_xenon_toolchain.sh): "
                + ", ".join(str(p) for p in missing))


def exe(name: str) -> str:
    return name + (".exe" if os.name == "nt" else "")


def run(cmd, log: Path, cwd: Path = None):
    """Run a tool, keep its output in a private log and fail on any non-zero
    exit, including crashes (XenonRecomp segfaults on some bad inputs)."""
    with log.open("ab") as handle:
        handle.write(("$ " + " ".join(map(str, cmd)) + "\n").encode())
        handle.flush()
        result = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=handle, stderr=subprocess.STDOUT)
    if result.returncode != 0:
        raise PipelineError(f"{Path(str(cmd[0])).name} failed with exit code {result.returncode}; see {log}")


def snapshot(directory: Path):
    return {p.name: (p.stat().st_size, p.stat().st_mtime_ns) for p in directory.glob("*") if p.is_file()}


def require_fresh_output(ppc: Path, before: dict, started_ns: int):
    for name in REQUIRED_OUTPUTS:
        if not (ppc / name).is_file():
            raise PipelineError(f"XenonRecomp produced no {name}")
    units = sorted(ppc.glob("ppc_recomp.*.cpp"))
    if not units:
        raise PipelineError("XenonRecomp produced no ppc_recomp.*.cpp")
    stale = [p.name for p in units if p.stat().st_mtime_ns < started_ns and before.get(p.name) == (p.stat().st_size, p.stat().st_mtime_ns)]
    if stale:
        raise PipelineError("stale generated files from an earlier run: " + ", ".join(stale[:5]))
    return units


def clear_generated(ppc: Path):
    """Remove XenonRecomp outputs (ppc_*.h / ppc_*.cpp) from a work folder."""
    for path in ppc.glob("ppc_*"):
        if path.is_file() and path.suffix in (".h", ".cpp"):
            path.unlink()


def compiler() -> str:
    for candidate in (os.environ.get("CXX"), "clang++", "clang++-18", "clang-cl"):
        if candidate and shutil.which(candidate):
            return candidate
    raise PipelineError("clang++ not found (generated code needs Clang)")


def compile_flags(tc: Toolchain, ppc: Path):
    return ["-std=c++20", "-O1", "-march=x86-64-v3", "-Wno-unused-label", "-Wno-unused-variable",
            "-I", str(ppc), "-I", str(tc.simde)]


def write_switch_placeholder(path: Path):
    # Overwritten by XenonAnalyse; exists first so the TOML path is valid.
    path.write_text("# placeholder, replaced by XenonAnalyse\n", encoding="utf-8")


def switch_escapes(ppc: Path):
    """Map each generated function that has a switch case XenonRecomp could not
    reach (emitted as "// ERROR: 0x<target>" plus a plain return) to the set of
    those targets. Read from the generated code itself, because functions can
    overlap and the log names the switch, not the function that holds it."""
    import re
    impl = re.compile(r"PPC_FUNC_IMPL\(__imp__sub_([0-9A-Fa-f]+)\)")
    err = re.compile(r"^\s*// ERROR: 0x([0-9A-Fa-f]+)\s*$")
    escapes = {}
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        current = None
        with unit.open(encoding="utf-8", errors="replace") as handle:
            for line in handle:
                if "PPC_FUNC_IMPL" in line:
                    m = impl.search(line)
                    current = int(m.group(1), 16) if m else None
                elif "// ERROR: 0x" in line and current is not None:
                    m = err.match(line)
                    if m:
                        escapes.setdefault(current, set()).add(int(m.group(1), 16))
    return escapes


def function_starts(mapping: Path):
    """Function start addresses from XenonRecomp's ppc_func_mapping.cpp."""
    import re
    text = mapping.read_text(encoding="utf-8", errors="replace")
    return sorted({int(m.group(1), 16) for m in re.finditer(r"\{ 0x([0-9A-Fa-f]+), sub_", text)})


def boundary_overrides(escapes: dict, starts: list, previous: dict = None) -> dict:
    """Merge the pieces XenonRecomp split a switch function into.

    XenonRecomp ends a function found by analysis at its first bctr, so the
    case blocks after it become separate "functions" and every case that lands
    there is emitted as a plain return (the function silently returns garbage).
    For each function with such a switch, the real function runs from its
    start (or the piece holding a lower case target) to the end of the piece
    holding the highest case target; that range is written back as an
    explicit [main].functions entry. Returns {start: size}, merged with (and
    never smaller than) previous."""
    import bisect
    result = dict(previous or {})
    for func, targets in escapes.items():
        lo, hi = min(func, *targets), max(targets)
        start = func
        if lo < func:
            i = bisect.bisect_right(starts, lo) - 1
            start = starts[i] if i >= 0 else lo
        j = bisect.bisect_right(starts, hi)
        end = starts[j] if j < len(starts) else hi + 4
        end = max(end, start + result.get(start, 0))
        # Fold earlier overrides that now lie inside this range into it.
        for s in [s for s in result if start < s < end]:
            end = max(end, s + result.pop(s))
        result[start] = end - start
    return result


def narrow_switch_index(ppc: Path) -> int:
    """Make each generated jump-table switch use the low 32 bits of its index.

    The PowerPC code bounds the index with a 32-bit compare (cmplwi) and
    builds the table offset from the low word, but XenonRecomp emits
    `switch (ctx.rN.u64)` with an unreachable default. A 64-bit rlwinm whose
    mask wraps keeps a copy of the low word in the high word, so the u64 value
    is out of range and the host jump table is read out of bounds (seen as a
    crash in sub_826BCCE0). Returns the number of switches rewritten."""
    import re
    pattern = re.compile(r"switch \(((?:ctx\.)?r\d+)\.u64\) \{")
    total = 0
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        text = unit.read_text(encoding="utf-8", errors="replace")
        new, n = pattern.subn(r"switch (\1.u32) {", text)
        if n:
            unit.write_text(new, encoding="utf-8")
            total += n
    return total


def guard_division(ppc: Path) -> int:
    """Make generated integer divisions total, as PowerPC divides are.

    divw/divwu/divd/divdu never trap on PowerPC (dividing by zero, or the most
    negative value by -1, gives an undefined value), but XenonRecomp emits a
    plain C++ `/`, which raises SIGFPE on x64 (seen in the game's audio code,
    sub_829F7F80). Division by zero now yields 0 and the overflow case yields
    the dividend. Returns the number of divisions rewritten."""
    import re
    reg = r"((?:ctx\.)?r\d+)"
    rules = [
        (re.compile(rf"{reg}\.s32 = {reg}\.s32 / {reg}\.s32;"),
         r"\1.s32 = \3.s32 == 0 ? 0 : (\3.s32 == -1 ? int32_t(0u - uint32_t(\2.s32)) : \2.s32 / \3.s32);"),
        (re.compile(rf"{reg}\.u32 = {reg}\.u32 / {reg}\.u32;"),
         r"\1.u32 = \3.u32 == 0 ? 0u : \2.u32 / \3.u32;"),
        (re.compile(rf"{reg}\.s64 = {reg}\.s64 / {reg}\.s64;"),
         r"\1.s64 = \3.s64 == 0 ? 0 : (\3.s64 == -1 ? int64_t(0ull - uint64_t(\2.s64)) : \2.s64 / \3.s64);"),
        (re.compile(rf"{reg}\.u64 = {reg}\.u64 / {reg}\.u64;"),
         r"\1.u64 = \3.u64 == 0 ? 0ull : \2.u64 / \3.u64;"),
    ]
    total = 0
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        text = unit.read_text(encoding="utf-8", errors="replace")
        changed = 0
        for pattern, replacement in rules:
            text, n = pattern.subn(replacement, text)
            changed += n
        if changed:
            unit.write_text(text, encoding="utf-8")
            total += changed
    return total


def fallthrough_tails(ppc: Path) -> int:
    """Let a function that ends on a conditional return fall into the next one.

    XenonRecomp can end a function at a conditional return (bdzlr, beqlr, ...)
    and start a new "function" right after it, so the C++ body ends with
    `if (...) return;` and silently returns when the PowerPC code would run on
    into the next instructions. The game's memset (sub_82B25FE0) was split this
    way: it stored only the first of the last 2 or 3 bytes, so small bitsets
    started with garbage and the sound code's variation picker ran past its
    table and wrote over live sound objects. Each such body now ends with a
    tail call of the function that follows it. Returns the number patched."""
    import re
    impl = re.compile(r"^PPC_FUNC_IMPL\(__imp__sub_([0-9A-Fa-f]+)\) \{$")
    starts = function_starts(ppc / "ppc_func_mapping.cpp")
    nexts = {a: b for a, b in zip(starts, starts[1:])}
    total = 0
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        lines = unit.read_text(encoding="utf-8", errors="replace").split("\n")
        out, current, last, changed = [], None, None, 0
        for line in lines:
            m = impl.match(line)
            if m:
                current, last = int(m.group(1), 16), None
            elif current is not None and line == "}":
                nxt = nexts.get(current)
                if last is not None and re.match(r"if \(.*\) return;$", last) and nxt is not None:
                    out.append(f"\t// falls through into the next function")
                    out.append(f"\tsub_{nxt:08X}(ctx, base);")
                    out.append("\treturn;")
                    changed += 1
                current = None
            elif current is not None:
                stripped = line.strip()
                if stripped and not stripped.startswith("//") and not stripped.endswith(":"):
                    last = stripped
            out.append(line)
        if changed:
            unit.write_text("\n".join(out), encoding="utf-8")
            total += changed
    return total


def strict_reservations(ppc: Path) -> int:
    """Route lwarx/ldarx and stwcx./stdcx. through WOS_LWARX/WOS_STWCX.

    XenonRecomp emits a reservation as a plain load and the conditional store
    as a compare-and-swap on the loaded value. A compare-and-swap succeeds when
    another thread changed the word and changed it back in between (ABA), which
    a PowerPC reservation never allows; lock-free lists such as the game's job
    queue then lose entries. The macros (tools/boot_probe/wos_mmio.h) also
    check that no other conditional store hit the address since the load.
    Returns the number of loads and stores rewritten."""
    import re
    addr = r"base \+ ((?:ctx\.)?r\d+\.u32)"
    rules = [
        (re.compile(rf"ctx\.reserved\.u32 = \*\(uint32_t\*\)\({addr}\);"),
         r"ctx.reserved.u32 = WOS_LWARX32(base, \1);"),
        (re.compile(rf"ctx\.reserved\.u64 = \*\(uint64_t\*\)\({addr}\);"),
         r"ctx.reserved.u64 = WOS_LWARX64(base, \1);"),
        (re.compile(rf"__sync_bool_compare_and_swap\(reinterpret_cast<uint32_t\*>\({addr}\), "
                    r"ctx\.reserved\.s32, (__builtin_bswap32\([^;]*\))\);"),
         r"WOS_STWCX32(base, \1, ctx.reserved.s32, \2);"),
        (re.compile(rf"__sync_bool_compare_and_swap\(reinterpret_cast<uint64_t\*>\({addr}\), "
                    r"ctx\.reserved\.s64, (__builtin_bswap64\([^;]*\))\);"),
         r"WOS_STWCX64(base, \1, ctx.reserved.s64, \2);"),
    ]
    total = 0
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        text = unit.read_text(encoding="utf-8", errors="replace")
        changed = 0
        for pattern, replacement in rules:
            text, n = pattern.subn(replacement, text)
            changed += n
        if changed:
            unit.write_text(text, encoding="utf-8")
            total += changed
    return total


VMX_EXT_HEADER = REPO / "tools" / "recomp_support" / "wos_vmx_ext.h"

# Instructions XenonRecomp drops without emitting code (the comment with the
# disassembly is followed directly by the next instruction's comment).
def _dropped_op_code(mnemonic: str, ops: list):
    v = lambda r: f"ctx.{r}"
    base = mnemonic.rstrip(".")
    record = mnemonic.endswith(".")
    if base == "vrfip128" and len(ops) == 2:
        return f"wos_vmx::vrfip128({v(ops[0])}, {v(ops[1])});"
    if base in ("vcmpgtsw", "vcmpgtsh") and len(ops) == 3:
        code = f"wos_vmx::{base}({v(ops[0])}, {v(ops[1])}, {v(ops[2])});"
        if record:
            code += f" wos_vmx::set_cr6(ctx.cr6, {v(ops[0])});"
        return code
    if base in ("vslh", "vsrh", "vsrah") and len(ops) == 3 and not record:
        return f"wos_vmx::{base}({v(ops[0])}, {v(ops[1])}, {v(ops[2])});"
    if base in ("vnor", "vnor128") and len(ops) == 3 and not record:
        return f"wos_vmx::vnor({v(ops[0])}, {v(ops[1])}, {v(ops[2])});"
    if base in ("vsel", "vsel128") and len(ops) == 4 and not record:
        return f"wos_vmx::vsel({v(ops[0])}, {v(ops[1])}, {v(ops[2])}, {v(ops[3])});"
    if base == "vspltish" and len(ops) == 2 and not record:
        return f"wos_vmx::vspltish({v(ops[0])}, {int(ops[1], 0)});"
    if base == "vcfpuxws128" and len(ops) == 3 and not record:
        return f"wos_vmx::vcfpuxws({v(ops[0])}, {v(ops[1])}, {int(ops[2], 0)});"
    if mnemonic in ("lwsync", "eieio") and ops == [""]:
        return "wos_vmx::lwsync();"
    if mnemonic == "sync" and ops == [""]:
        return "wos_vmx::sync();"
    if base == "frsqrte" and len(ops) == 2 and not record:
        return f"{v(ops[0])}.f64 = 1.0 / std::sqrt({v(ops[1])}.f64);"
    return None


def fill_dropped_ops(text: str):
    """Insert code after disassembly comments that XenonRecomp left empty.
    Returns (text, {mnemonic: count})."""
    import re
    lines = text.split("\n")
    out, counts = [], {}
    comment = re.compile(r"^\t// ([a-z0-9.]+) ?(\S*)\s*$")
    for i, line in enumerate(lines):
        out.append(line)
        m = comment.match(line)
        if not m:
            continue
        nxt = lines[i + 1] if i + 1 < len(lines) else ""
        if not (nxt.startswith("\t// ") or nxt.startswith("loc_") or nxt == "}"):
            continue
        code = _dropped_op_code(m.group(1), m.group(2).split(","))
        if code:
            out.append("\t" + code)
            counts[m.group(1)] = counts.get(m.group(1), 0) + 1
    return "\n".join(out), counts


def patch_vmx_traps(ppc: Path) -> dict:
    """Replace the __builtin_debugtrap() XenonRecomp emits for instructions it
    does not translate: vpkd3d128, vupkd3d128 and vrfip128 become calls into
    tools/recomp_support/wos_vmx_ext.h (copied next to the generated code) and
    blrl becomes an indirect call through LR. Also fills in instructions it
    drops silently (vrfip128, vcmpgtsw., vsel128, ... see fill_dropped_ops).
    Returns counts per instruction; traps for anything else are left alone
    (and counted as "other")."""
    import re
    rules = [
        ("vpkd3d128", re.compile(r"(\t// vpkd3d128 v(\d+),v(\d+),(\d+),(\d+),(\d+)\n(?:\t[^\n]*Flush[^\n]*\n)?)\t?__builtin_debugtrap\(\);"),
         r"\1\twos_vmx::vpkd3d128(ctx.v\2, ctx.v\3, \4, \5, \6);"),
        ("vupkd3d128", re.compile(r"(\t// vupkd3d128 v(\d+),v(\d+),(\d+)\n(?:\t[^\n]*Flush[^\n]*\n)?)\t?__builtin_debugtrap\(\);"),
         r"\1\twos_vmx::vupkd3d128(ctx.v\2, ctx.v\3, \4);"),
        ("vrfip128", re.compile(r"(\t// vrfip128 v(\d+),v(\d+)\n(?:\t[^\n]*Flush[^\n]*\n)?)\t?__builtin_debugtrap\(\);"),
         r"\1\twos_vmx::vrfip128(ctx.v\2, ctx.v\3);"),
        ("blrl", re.compile(r"(\t// blrl \n)\t?__builtin_debugtrap\(\);"),
         r"\1\tPPC_CALL_INDIRECT_FUNC(uint32_t(ctx.lr));"),
    ]
    counts = {name: 0 for name, _, _ in rules}
    counts["other"] = 0
    include = '#include "wos_vmx_ext.h"\n'
    for unit in sorted(ppc.glob("ppc_recomp.*.cpp")):
        text = unit.read_text(encoding="utf-8", errors="replace")
        changed = 0
        for name, pattern, replacement in rules:
            text, n = pattern.subn(replacement, text)
            counts[name] += n
            changed += n
        counts["other"] += text.count("__builtin_debugtrap")
        text, dropped = fill_dropped_ops(text)
        for name, n in dropped.items():
            counts["dropped " + name] = counts.get("dropped " + name, 0) + n
            changed += n
        if changed:
            if include not in text:
                lines = text.split("\n")
                at = next((i + 1 for i, line in enumerate(lines) if line.startswith("#include")), 0)
                lines.insert(at, include.rstrip("\n"))
                text = "\n".join(lines)
            unit.write_text(text, encoding="utf-8")
    if any(v for k, v in counts.items() if k != "other"):
        shutil.copyfile(VMX_EXT_HEADER, ppc / "wos_vmx_ext.h")
    return counts


def write_function_overrides(toml: Path, overrides: dict):
    """Append explicit function bounds to the generated TOML's [main] table
    (the only table wos_config_gen writes). Replaces an earlier block."""
    marker = "# switch function bounds (recompile_pipeline.py)"
    text = toml.read_text(encoding="utf-8")
    text = text.split("\n" + marker)[0].rstrip("\n") + "\n"
    if overrides:
        rows = ",\n".join(f"    {{ address = 0x{a:08X}, size = 0x{s:X} }}" for a, s in sorted(overrides.items()))
        text += f"\n{marker}\nfunctions = [\n{rows}\n]\n"
    toml.write_text(text, encoding="utf-8")


def synthetic(args) -> dict:
    tc = Toolchain(Path(args.toolchain).resolve())
    work = outside_repo(Path(args.work or (tc.root / "synthetic-e2e")), "work dir")
    if work.exists():
        shutil.rmtree(work)
    ppc = work / "ppc"
    ppc.mkdir(parents=True)
    log = work / "pipeline.log"
    elf = work / "synthetic.elf"
    run([sys.executable, REPO / "scripts" / "make_synthetic_ppc_elf.py", elf], log)
    switch = work / "switch_tables.toml"
    run([tc.analyse, elf, switch], log)
    toml = work / "synthetic.toml"
    run([tc.config_gen, "--xex", elf, "--ppc-out", ppc, "--switch-tables", switch, "--out", toml], log)
    started = time.time_ns()
    run([tc.recomp, toml, tc.context_header], log)
    units = require_fresh_output(ppc, {}, started)
    host = work / exe("synthetic_host")
    run([compiler(), *compile_flags(tc, ppc), *units, ppc / "ppc_func_mapping.cpp",
         REPO / "tools" / "xenon_config" / "e2e" / "synthetic_host_main.cpp", "-o", host], log)
    out = subprocess.run([str(host)], capture_output=True, text=True)
    if out.returncode != 0 or "SYNTHETIC_RECOMP_E2E_OK" not in out.stdout:
        raise PipelineError(f"synthetic host failed: {out.stdout}{out.stderr}")
    return {"mode": "synthetic", "result": out.stdout.strip(), "units": len(units), "work": str(work)}


def check_xex(path: Path, expected_sha256: str) -> dict:
    meta = inspect_xex(path)
    if meta["title_id"] != TITLE_ID:
        raise PipelineError(f"Title ID {meta['title_id']} is not Web of Shadows ({TITLE_ID})")
    if expected_sha256 != "any" and meta["sha256"].lower() != expected_sha256.lower():
        raise PipelineError(
            "XEX SHA-256 differs from the verified revision; pass --sha256 any to accept "
            f"another revision knowingly (got {meta['sha256']})")
    return meta


def game(args) -> dict:
    tc = Toolchain(Path(args.toolchain).resolve())
    xex = outside_repo(Path(args.xex), "XEX")
    xexp = outside_repo(Path(args.xexp), "XEXP") if args.xexp else None
    work = outside_repo(Path(args.work), "work dir")
    meta = check_xex(xex, args.sha256)
    ppc = work / "ppc"
    ppc.mkdir(parents=True, exist_ok=True)
    log = work / "pipeline.log"
    switch = work / "wos_switch_tables.toml"
    toml = work / "wos.toml"
    write_switch_placeholder(switch)

    gen = [tc.config_gen, "--xex", xex, "--ppc-out", ppc, "--switch-tables", switch, "--out", toml]
    patched = None
    if xexp:
        patched = work / "default_patched.xex"
        gen += ["--xexp", xexp, "--patched", patched]
    run(gen, log)

    # Jump tables must come from the image that is actually recompiled.
    analysed = patched or xex
    run([tc.analyse, analysed, switch], log)

    # XenonRecomp skips files whose content is unchanged, so an earlier run's
    # output would look stale or, worse, be mistaken for this run's. Clear it.
    # A switch whose cases XenonRecomp put outside the function means it cut
    # the function short; give it explicit bounds and recompile (a merge can
    # expose another split switch, so repeat a few times).
    overrides = {}
    for attempt in range(6):
        clear_generated(ppc)
        before = snapshot(ppc)
        started = time.time_ns()
        run([tc.recomp, toml, tc.context_header], log)
        units = require_fresh_output(ppc, before, started)
        escapes = switch_escapes(ppc)
        if not escapes or args.keep_switch_splits or attempt == 5:
            break
        merged = boundary_overrides(escapes, function_starts(ppc / "ppc_func_mapping.cpp"), overrides)
        if merged == overrides:
            break
        overrides = merged
        write_function_overrides(toml, overrides)

    narrowed = narrow_switch_index(ppc)
    guarded = guard_division(ppc)
    reserved = strict_reservations(ppc)
    vmx = patch_vmx_traps(ppc)
    tails = fallthrough_tails(ppc)

    summary = {
        "mode": "game", "title_id": meta["title_id"], "media_id": meta["media_id"],
        "xex_sha256": meta["sha256"], "xexp": bool(xexp), "units": len(units),
        "generated_bytes": sum(p.stat().st_size for p in units),
        "switch_tables": switch.read_text(encoding="utf-8", errors="replace").count("[[switch]]"),
        "switch_bound_overrides": len(overrides), "switches_still_escaping": len(escapes),
        "switch_index_narrowed": narrowed, "divisions_guarded": guarded, "reservations_strict": reserved,
        "vmx_traps_patched": vmx, "fallthrough_tails": tails,
        "work": str(work), "compiled": False,
    }
    if args.compile_check:
        objs = work / "obj"
        objs.mkdir(exist_ok=True)
        cxx = compiler()
        flags = compile_flags(tc, ppc)
        def build(unit):
            return unit, subprocess.run([cxx, *flags, "-c", str(unit), "-o", str(objs / (unit.stem + ".o"))],
                                        capture_output=True, text=True)

        failures = []
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            for unit, result in pool.map(build, units):
                if result.returncode != 0:
                    failures.append(unit.name)
                    with log.open("a", encoding="utf-8") as handle:
                        handle.write(f"compile {unit.name}:\n{result.stderr}\n")
        summary["compiled"] = not failures
        summary["compile_failures"] = failures
        if failures:
            raise PipelineError(f"{len(failures)} generated units failed to compile; see {log}")
    (work / "pipeline_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary


def boot_probe(args) -> dict:
    """Link the private generated C++ with import stubs and run _xstart."""
    tc = Toolchain(Path(args.toolchain).resolve())
    xex = outside_repo(Path(args.xex), "XEX")
    work = outside_repo(Path(args.work), "work dir")
    check_xex(xex, args.sha256)
    ppc = work / "ppc"
    if not (ppc / "ppc_recomp_shared.h").is_file():
        raise PipelineError("run the 'game' mode first: no generated code in " + str(ppc))
    log = work / "pipeline.log"
    stubs = work / "wos_import_stubs.cpp"
    kernel = sorted((REPO / "tools" / "boot_probe").glob("kernel_*.cpp"))
    run([sys.executable, REPO / "scripts" / "gen_import_stubs.py", ppc / "ppc_recomp_shared.h", stubs,
         "--implemented", *kernel], log)
    build = work / "probe-build"
    run(["cmake", "-S", REPO / "tools" / "boot_probe", "-B", build, "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=-O1",
         "-DCMAKE_C_COMPILER=clang", f"-DCMAKE_CXX_COMPILER={compiler()}",
         f"-DWOS_XENONRECOMP_ROOT={tc.root / 'xenonrecomp'}", f"-DWOS_PPC_DIR={ppc}",
         f"-DWOS_IMPORT_STUBS={stubs}"], log)
    run(["cmake", "--build", build, "--parallel", str(args.jobs)], log)
    # The report can quote guest strings that are not UTF-8 (bad paths).
    result = subprocess.run([str(build / exe("wos_boot_probe")), str(xex), str(args.timeout)],
                            capture_output=True, text=True, errors="replace", timeout=args.timeout + 60)
    report = result.stdout + result.stderr
    (work / "boot_probe.txt").write_text(report, encoding="utf-8")
    outcome = next((line.strip("= ").strip() for line in report.splitlines()
                    if line.startswith("=== WOS_BOOT_PROBE")), "no report")
    return {"mode": "boot-probe", "exit_code": result.returncode, "outcome": outcome,
            "report": str(work / "boot_probe.txt")}


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="mode", required=True)
    s = sub.add_parser("synthetic", help="toolchain proof with synthetic code only")
    s.add_argument("--toolchain", required=True, help="work dir of build_xenon_toolchain.sh")
    s.add_argument("--work", help="output folder (default <toolchain>/synthetic-e2e)")
    g = sub.add_parser("game", help="run on the operator's private copy")
    g.add_argument("--toolchain", required=True)
    g.add_argument("--xex", required=True, help="private default.xex, outside Git")
    g.add_argument("--xexp", help="optional title update default.xexp")
    g.add_argument("--work", required=True, help="private output folder, outside Git")
    g.add_argument("--sha256", default=KNOWN_SHA256, help="expected XEX SHA-256, or 'any'")
    g.add_argument("--compile-check", action="store_true", help="compile each generated unit")
    g.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="parallel compiles")
    g.add_argument("--keep-switch-splits", action="store_true",
                   help="do not merge functions XenonRecomp split at a switch (diagnostics)")
    b = sub.add_parser("boot-probe", help="link generated code with import stubs and run _xstart (Linux)")
    b.add_argument("--toolchain", required=True)
    b.add_argument("--xex", required=True)
    b.add_argument("--work", required=True, help="same work folder as the 'game' run")
    b.add_argument("--sha256", default=KNOWN_SHA256)
    b.add_argument("--timeout", type=int, default=20, help="seconds before the probe reports")
    b.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    args = parser.parse_args(argv)
    try:
        modes = {"synthetic": synthetic, "game": game, "boot-probe": boot_probe}
        summary = modes[args.mode](args)
    except (PipelineError, ValueError, OSError) as exc:
        print(f"PIPELINE_FAILED: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(summary, indent=2))
    print("PIPELINE_OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
