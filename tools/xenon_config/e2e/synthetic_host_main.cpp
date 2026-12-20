// SPDX-License-Identifier: MIT
// Runs C++ that XenonRecomp generated from scripts/make_synthetic_ppc_elf.py
// (synthetic code only, no game). Proves the whole Linux pipeline:
// wos_config_gen -> XenonAnalyse -> XenonRecomp -> host compile -> execution,
// including the register save/restore helpers found by the scanner, guest
// memory accesses through `base` and the indirect-call function table.
#include "ppc_recomp_shared.h"

#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    std::exit(1);
  }
}

static std::uint64_t load_be64(const std::uint8_t* base, std::uint32_t addr) {
  std::uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v = (v << 8) | base[addr + i];
  return v;
}

int main() {
  // Same layout as the upstream runtimes: 4 GiB guest space followed by the
  // function table PPC_LOOKUP_FUNC indexes. MAP_NORESERVE keeps it lazy.
  const std::size_t table = PPC_CODE_SIZE * 2 + sizeof(void*);
  const std::size_t total = PPC_MEMORY_SIZE + table;
  void* mem = mmap(nullptr, total, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  check(mem != MAP_FAILED, "reserve guest memory");
  auto* base = static_cast<std::uint8_t*>(mem);
  check((reinterpret_cast<std::uintptr_t>(base) & 0x1F) == 0, "base aligned");

  std::size_t mapped = 0;
  for (const PPCFuncMapping* m = PPCFuncMappings; m->host; ++m, ++mapped) {
    check(m->guest >= PPC_CODE_BASE && m->guest < PPC_CODE_BASE + PPC_CODE_SIZE,
          "mapping inside code");
    PPC_LOOKUP_FUNC(base, m->guest) = m->host;
  }
  check(mapped > 2, "mappings present");

  PPCContext ctx{};
  // Seed the cached MXCSR from the host. A zero csr would make the first
  // enableFlushMode() write MXCSR with every FP exception unmasked (SIGFPE).
  ctx.fpscr.loadFromHost();

  // 1. Entry point: li r3,0 ; addi r3,r3,40 ; addi r3,r3,2 ; blr
  _xstart(ctx, base);
  check(ctx.r3.u64 == 42, "_xstart returns 42");

  // 2. Indirect call through the function table: add r3,r3,r4
  ctx.r3.u64 = 40;
  ctx.r4.u64 = 2;
  PPCFunc* add = PPC_LOOKUP_FUNC(base, 0x82000010u);
  check(add == &sub_82000010, "table lookup");
  add(ctx, base);
  check(ctx.r3.u64 == 42, "indirect add");

  // 3. __savegprlr_14 / __restgprlr_14 round trip through guest memory.
  PPCRegister PPCContext::*gpr[] = {
      &PPCContext::r14, &PPCContext::r15, &PPCContext::r16, &PPCContext::r17,
      &PPCContext::r18, &PPCContext::r19, &PPCContext::r20, &PPCContext::r21,
      &PPCContext::r22, &PPCContext::r23, &PPCContext::r24, &PPCContext::r25,
      &PPCContext::r26, &PPCContext::r27, &PPCContext::r28, &PPCContext::r29,
      &PPCContext::r30, &PPCContext::r31};
  const std::uint32_t sp = 0x70000000u;
  ctx.r1.u64 = sp;
  ctx.r12.u64 = 0x82000004u;  // pretend LR value moved to r12 by a prologue
  for (int i = 0; i < 18; ++i) (ctx.*gpr[i]).u64 = 0x0102030405060700ull + i;
  __savegprlr_14(ctx, base);
  check(load_be64(base, sp - 0x98) == 0x0102030405060700ull, "r14 stored BE");
  check(load_be64(base, sp - 0x10) == 0x0102030405060711ull, "r31 stored BE");
  for (int i = 0; i < 18; ++i) (ctx.*gpr[i]).u64 = 0;
  ctx.r12.u64 = 0;
  __restgprlr_14(ctx, base);
  for (int i = 0; i < 18; ++i)
    check((ctx.*gpr[i]).u64 == 0x0102030405060700ull + i, "gpr restored");
  check(ctx.lr == 0x82000004u, "lr restored from saved r12");

  // 4. __savefpr_14 / __restfpr_14 round trip (base pointer in r12).
  PPCRegister PPCContext::*fpr[] = {
      &PPCContext::f14, &PPCContext::f15, &PPCContext::f16, &PPCContext::f17,
      &PPCContext::f18, &PPCContext::f19, &PPCContext::f20, &PPCContext::f21,
      &PPCContext::f22, &PPCContext::f23, &PPCContext::f24, &PPCContext::f25,
      &PPCContext::f26, &PPCContext::f27, &PPCContext::f28, &PPCContext::f29,
      &PPCContext::f30, &PPCContext::f31};
  ctx.r12.u64 = sp - 0x200;
  for (int i = 0; i < 18; ++i) (ctx.*fpr[i]).f64 = 1.5 * (i + 1);
  __savefpr_14(ctx, base);
  for (int i = 0; i < 18; ++i) (ctx.*fpr[i]).f64 = 0.0;
  __restfpr_14(ctx, base);
  for (int i = 0; i < 18; ++i)
    check((ctx.*fpr[i]).f64 == 1.5 * (i + 1), "fpr restored");

  munmap(mem, total);
  std::printf("SYNTHETIC_RECOMP_E2E_OK mappings=%zu\n", mapped);
  return 0;
}
