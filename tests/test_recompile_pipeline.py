import os
import struct
import sys
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))

import make_synthetic_ppc_elf as elfgen  # noqa: E402
import recompile_pipeline as pipe  # noqa: E402


def fake_xex(path: Path, title_id: str):
    blob = bytearray(88)
    blob[:4] = b"XEX2"
    struct.pack_into(">I", blob, 20, 1)
    struct.pack_into(">II", blob, 24, 0x00040006, 64)
    blob[64:68] = bytes.fromhex("638BF87A")
    blob[76:80] = bytes.fromhex(title_id)
    path.write_bytes(bytes(blob))


class GuardTests(unittest.TestCase):
    def test_paths_inside_repo_rejected(self):
        with self.assertRaises(pipe.PipelineError):
            pipe.outside_repo(ROOT / "work", "work dir")
        with self.assertRaises(pipe.PipelineError):
            pipe.outside_repo(ROOT, "work dir")
        with tempfile.TemporaryDirectory() as temp:
            self.assertEqual(pipe.outside_repo(Path(temp), "work dir"), Path(temp).resolve())

    def test_title_and_hash_checks(self):
        with tempfile.TemporaryDirectory() as temp:
            other = Path(temp) / "other.xex"
            fake_xex(other, "4D5307E6")
            with self.assertRaisesRegex(pipe.PipelineError, "not Web of Shadows"):
                pipe.check_xex(other, "any")
            wos = Path(temp) / "wos.xex"
            fake_xex(wos, pipe.TITLE_ID)
            with self.assertRaisesRegex(pipe.PipelineError, "SHA-256 differs"):
                pipe.check_xex(wos, pipe.KNOWN_SHA256)
            self.assertEqual(pipe.check_xex(wos, "any")["title_id"], pipe.TITLE_ID)

    def test_tool_failure_and_crash_are_errors(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / "log.txt"
            pipe.run([sys.executable, "-c", "print('ok')"], log)
            with self.assertRaisesRegex(pipe.PipelineError, "exit code 3"):
                pipe.run([sys.executable, "-c", "import sys; sys.exit(3)"], log)
            if os.name != "nt":
                with self.assertRaisesRegex(pipe.PipelineError, "exit code -11"):
                    pipe.run([sys.executable, "-c", "import os, signal; os.kill(os.getpid(), signal.SIGSEGV)"], log)
            self.assertIn("$ ", log.read_text())

    def test_fresh_output_required(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            with self.assertRaisesRegex(pipe.PipelineError, "no ppc_config.h"):
                pipe.require_fresh_output(ppc, {}, 0)
            for name in pipe.REQUIRED_OUTPUTS:
                (ppc / name).write_text("x")
            with self.assertRaisesRegex(pipe.PipelineError, "no ppc_recomp"):
                pipe.require_fresh_output(ppc, {}, 0)
            unit = ppc / "ppc_recomp.0.cpp"
            unit.write_text("old")
            before = pipe.snapshot(ppc)
            with self.assertRaisesRegex(pipe.PipelineError, "stale"):
                pipe.require_fresh_output(ppc, before, time.time_ns() + 10**12)
            unit.write_text("new contents")
            self.assertEqual(len(pipe.require_fresh_output(ppc, before, 0)), 1)

    def test_clear_generated_only_touches_outputs(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            for name in ("ppc_recomp.0.cpp", "ppc_config.h", "notes.txt", "ppc_data.bin"):
                (ppc / name).write_text("x")
            pipe.clear_generated(ppc)
            self.assertEqual(sorted(p.name for p in ppc.iterdir()), ["notes.txt", "ppc_data.bin"])

    def test_incomplete_toolchain(self):
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaisesRegex(pipe.PipelineError, "toolchain incomplete"):
                pipe.Toolchain(Path(temp))


class SyntheticElfTests(unittest.TestCase):
    def test_layout(self):
        data, symbols = elfgen.build_elf()
        self.assertEqual(data[:6], b"\x7fELF\x01\x02")  # ELF32, big-endian
        self.assertEqual(struct.unpack_from(">H", data, 18)[0], 20)  # EM_PPC
        self.assertEqual(struct.unpack_from(">I", data, 24)[0], symbols["_start"])
        self.assertEqual(symbols["_start"], elfgen.BASE)
        for key in ("restgprlr_14_address", "savegprlr_14_address", "restfpr_14_address",
                    "savefpr_14_address", "restvmx_14_address", "savevmx_14_address",
                    "restvmx_64_address", "savevmx_64_address"):
            self.assertEqual(symbols[key] % 4, 0)
        self.assertIn(b".pdata", data)
        self.assertEqual(elfgen.build_elf()[0], data)  # deterministic

    def test_documented_first_words(self):
        # Byte patterns documented in the upstream XenonRecomp README.
        self.assertEqual(elfgen.gpr(False)[0], 0xE9C1FF68)
        self.assertEqual(elfgen.gpr(True)[0], 0xF9C1FF68)
        self.assertEqual(elfgen.fpr(False)[0], 0xC9CCFF70)
        self.assertEqual(elfgen.fpr(True)[0], 0xD9CCFF70)
        self.assertEqual(elfgen.vmx14(False)[:2], [0x3960FEE0, 0x7DCB60CE])
        self.assertEqual(elfgen.vmx14(True)[:2], [0x3960FEE0, 0x7DCB61CE])
        self.assertEqual(elfgen.vmx64(False)[:2], [0x3960FC00, 0x100B60CB])
        self.assertEqual(elfgen.vmx64(True)[:2], [0x3960FC00, 0x100B61CB])



class ImportStubTests(unittest.TestCase):
    def test_names_and_skip(self):
        import gen_import_stubs as gen
        header = "\n".join([
            "PPC_EXTERN_FUNC(sub_82000000);",
            "PPC_EXTERN_FUNC(__imp__NtClose);",
            "PPC_EXTERN_FUNC(__imp__KeTlsAlloc);",
            "PPC_EXTERN_FUNC(__imp__NtClose);",
        ])
        self.assertEqual(gen.import_names(header), ["NtClose", "KeTlsAlloc"])
        with tempfile.TemporaryDirectory() as temp:
            impl = Path(temp) / "k.cpp"
            impl.write_text("WOS_IMPORT(KeTlsAlloc) { }\n")
            self.assertEqual(gen.implemented_names([impl]), {"KeTlsAlloc"})
        text = gen.render(["NtClose"])
        self.assertIn("PPC_FUNC(__imp__NtClose) { wos_import_called(0, ctx, base); }", text)
        self.assertNotIn("PPC_FUNC_IMPL", text)  # imports have C++ linkage
        self.assertIn("kWosImportCount = 1", text)


class SwitchBoundaryTests(unittest.TestCase):
    def test_escapes_read_from_generated_code(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            (ppc / "ppc_recomp.0.cpp").write_text("\n".join([
                "PPC_FUNC_IMPL(__imp__sub_823EC5A0) {",
                "\tswitch (ctx.r11.u64) {",
                "\tcase 0:",
                "\t\t// ERROR: 0x823EC604",
                "\t\treturn;",
                "\tcase 1:",
                "\t\t// ERROR: 0x823EC5FC",
                "}",
                "PPC_FUNC_IMPL(__imp__sub_823EC5C8) {",
                "\t// li r3,1",
                "}",
            ]))
            self.assertEqual(pipe.switch_escapes(ppc), {0x823EC5A0: {0x823EC604, 0x823EC5FC}})

    def test_function_starts(self):
        with tempfile.TemporaryDirectory() as temp:
            mapping = Path(temp) / "ppc_func_mapping.cpp"
            mapping.write_text("\t{ 0x823EC5C8, sub_823EC5C8 },\n\t{ 0x823EC5A0, sub_823EC5A0 },\n")
            self.assertEqual(pipe.function_starts(mapping), [0x823EC5A0, 0x823EC5C8])

    def test_pieces_merged_up_to_the_last_target(self):
        starts = [0x823EC59C, 0x823EC5A0, 0x823EC5C8, 0x823EC604, 0x823EC60C, 0x823EC610]
        got = pipe.boundary_overrides({0x823EC5A0: {0x823EC604, 0x823EC5FC}}, starts)
        self.assertEqual(got, {0x823EC5A0: 0x823EC60C - 0x823EC5A0})

    def test_lower_target_and_previous_overrides(self):
        starts = [0x1000, 0x1040, 0x1080, 0x10C0, 0x1100]
        # A case below the function start pulls the start back to its piece.
        self.assertEqual(pipe.boundary_overrides({0x1080: {0x1050, 0x1090}}, starts), {0x1040: 0x80})
        # An earlier override inside the new range is folded into it, and an
        # override never shrinks.
        previous = {0x1080: 0x60}
        got = pipe.boundary_overrides({0x1040: {0x1088}}, starts, previous)
        self.assertEqual(got, {0x1040: 0xA0})
        self.assertEqual(pipe.boundary_overrides({0x1040: {0x1044}}, starts, {0x1040: 0x80}), {0x1040: 0x80})

    def test_overrides_written_into_main_table(self):
        with tempfile.TemporaryDirectory() as temp:
            toml = Path(temp) / "wos.toml"
            toml.write_text("[main]\nfile_path = \"x\"\n")
            pipe.write_function_overrides(toml, {0x823EC5A0: 0x6C})
            pipe.write_function_overrides(toml, {0x823EC5A0: 0x6C, 0x82000000: 0x10})
            text = toml.read_text()
            self.assertEqual(text.count("functions = ["), 1)
            self.assertIn("{ address = 0x823EC5A0, size = 0x6C }", text)
            self.assertIn("{ address = 0x82000000, size = 0x10 }", text)
            self.assertTrue(text.startswith("[main]\nfile_path"))
            try:
                import tomllib
            except ImportError:
                return
            data = tomllib.loads(text)
            self.assertEqual(len(data["main"]["functions"]), 2)


class SwitchIndexTests(unittest.TestCase):
    def test_switch_index_narrowed_to_low_word(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            unit = ppc / "ppc_recomp.3.cpp"
            unit.write_text("\tswitch (ctx.r11.u64) {\n\tswitch (r30.u64) {\n\tctx.r11.u64 = 1;\n")
            (ppc / "ppc_config.h").write_text("switch (ctx.r3.u64) {\n")  # not a recomp unit
            self.assertEqual(pipe.narrow_switch_index(ppc), 2)
            text = unit.read_text()
            self.assertIn("switch (ctx.r11.u32) {", text)
            self.assertIn("switch (r30.u32) {", text)
            self.assertIn("ctx.r11.u64 = 1;", text)
            self.assertEqual(pipe.narrow_switch_index(ppc), 0)  # idempotent


class DivisionGuardTests(unittest.TestCase):
    def test_divisions_cannot_trap(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            unit = ppc / "ppc_recomp.0.cpp"
            unit.write_text("\n".join([
                "\tctx.r11.s32 = ctx.r10.s32 / ctx.r9.s32;",
                "\tctx.r3.u32 = ctx.r3.u32 / ctx.r4.u32;",
                "\tctx.r5.s64 = ctx.r6.s64 / ctx.r7.s64;",
                "\tctx.r8.u64 = ctx.r8.u64 / ctx.r9.u64;",
                "\tctx.f1.f64 = ctx.f2.f64 / ctx.f3.f64;",
            ]))
            self.assertEqual(pipe.guard_division(ppc), 4)
            text = unit.read_text()
            self.assertIn("ctx.r11.s32 = ctx.r9.s32 == 0 ? 0 : (ctx.r9.s32 == -1 ? "
                          "int32_t(0u - uint32_t(ctx.r10.s32)) : ctx.r10.s32 / ctx.r9.s32);", text)
            self.assertIn("ctx.r3.u32 = ctx.r4.u32 == 0 ? 0u : ctx.r3.u32 / ctx.r4.u32;", text)
            self.assertIn("ctx.r8.u64 = ctx.r9.u64 == 0 ? 0ull : ctx.r8.u64 / ctx.r9.u64;", text)
            self.assertIn("ctx.f1.f64 = ctx.f2.f64 / ctx.f3.f64;", text)  # floats untouched
            self.assertEqual(pipe.guard_division(ppc), 0)


class FallthroughTailTests(unittest.TestCase):
    def test_conditional_return_at_the_end_falls_into_the_next_function(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            (ppc / "ppc_func_mapping.cpp").write_text(
                "{ 0x82B25FE0, sub_82B25FE0 },\n{ 0x82B26070, sub_82B26070 },\n{ 0x82B26078, sub_82B26078 },\n")
            unit = ppc / "ppc_recomp.0.cpp"
            unit.write_text("\n".join([
                "PPC_FUNC_IMPL(__imp__sub_82B25FE0) {",
                "\tPPC_FUNC_PROLOGUE();",
                "\t// bdzlr- ",
                "\t--ctx.ctr.u64;",
                "\tif (ctx.ctr.u32 == 0) return;",
                "}",
                "",
                "PPC_FUNC_IMPL(__imp__sub_82B26070) {",
                "\tPPC_FUNC_PROLOGUE();",
                "\tif (ctx.ctr.u32 == 0) return;",
                "}",
                "",
                "PPC_FUNC_IMPL(__imp__sub_82B26078) {",
                "\tPPC_FUNC_PROLOGUE();",
                "\t// blr ",
                "\treturn;",
                "}",
            ]))
            self.assertEqual(pipe.fallthrough_tails(ppc), 2)
            text = unit.read_text()
            self.assertIn("if (ctx.ctr.u32 == 0) return;\n\t// falls through into the next function\n"
                          "\tsub_82B26070(ctx, base);\n\treturn;\n}", text)
            self.assertIn("\tsub_82B26078(ctx, base);\n\treturn;\n}", text)
            self.assertEqual(text.count("falls through"), 2)  # the plain return is untouched
            self.assertEqual(pipe.fallthrough_tails(ppc), 0)


class VmxPatchTests(unittest.TestCase):
    def test_traps_and_dropped_ops_become_code(self):
        with tempfile.TemporaryDirectory() as temp:
            ppc = Path(temp)
            unit = ppc / "ppc_recomp.0.cpp"
            unit.write_text("\n".join([
                '#include "ppc_recomp_shared.h"',
                "PPC_FUNC_IMPL(__imp__sub_82000000) {",
                "\t// vpkd3d128 v57,v63,3,1,3",
                "\tctx.fpscr.enableFlushModeUnconditional();",
                "\t__builtin_debugtrap();",
                "\t// vupkd3d128 v63,v0,20",
                "\t__builtin_debugtrap();",
                "\t// blrl ",
                "__builtin_debugtrap();",
                "\t// vrfip128 v41,v42",
                "\t// vcmpgtsw. v12,v13,v0",
                "\t// beq cr6,0x82000040",
                "\tif (ctx.cr6.eq) goto loc_82000040;",
                "\t// vsel128 v41,v32,v33,v41",
                "loc_82000040:",
                "\t// vspltish v0,-2",
                "\t// frsqrte f13,f0",
                "\t// lwsync ",
                "\t// sync ",
                "\t// nop ",
                "}",
            ]))
            counts = pipe.patch_vmx_traps(ppc)
            text = unit.read_text()
            self.assertEqual(counts["vpkd3d128"], 1)
            self.assertEqual(counts["vupkd3d128"], 1)
            self.assertEqual(counts["blrl"], 1)
            self.assertEqual(counts["other"], 0)
            self.assertNotIn("__builtin_debugtrap", text)
            self.assertIn("wos_vmx::vpkd3d128(ctx.v57, ctx.v63, 3, 1, 3);", text)
            self.assertIn("wos_vmx::vupkd3d128(ctx.v63, ctx.v0, 20);", text)
            self.assertIn("PPC_CALL_INDIRECT_FUNC(uint32_t(ctx.lr));", text)
            self.assertIn("wos_vmx::vrfip128(ctx.v41, ctx.v42);", text)
            self.assertIn("wos_vmx::vcmpgtsw(ctx.v12, ctx.v13, ctx.v0); wos_vmx::set_cr6(ctx.cr6, ctx.v12);", text)
            self.assertIn("wos_vmx::vsel(ctx.v41, ctx.v32, ctx.v33, ctx.v41);", text)
            self.assertIn("wos_vmx::vspltish(ctx.v0, -2);", text)
            self.assertIn("ctx.f13.f64 = 1.0 / std::sqrt(ctx.f0.f64);", text)
            self.assertIn("\t// lwsync \n\twos_vmx::lwsync();", text)
            self.assertIn("\t// sync \n\twos_vmx::sync();", text)
            self.assertIn("\t// nop \n}", text)
            self.assertIn('#include "wos_vmx_ext.h"', text)
            self.assertTrue((ppc / "wos_vmx_ext.h").is_file())
            # The beq comment keeps its own code and gets nothing added.
            self.assertEqual(text.count("goto loc_82000040"), 1)
            again = pipe.patch_vmx_traps(ppc)  # idempotent
            self.assertEqual(sum(v for v in again.values()), 0)
            self.assertEqual(unit.read_text(), text)


if __name__ == "__main__":
    unittest.main()
