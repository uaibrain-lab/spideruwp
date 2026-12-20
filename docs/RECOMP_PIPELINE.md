# Pipeline de recompilação (XenonRecomp) — Web of Shadows

Atualizado em 2026-12-20. Caminho principal, multiplataforma, que substitui o
`scripts/recompile_local.ps1` (mantido só como histórico; nunca foi executado).

## O que está comprovado (2026-12-20, Ubuntu 24.04, clang 18.1.3)
- `scripts/build_xenon_toolchain.sh <pasta>` baixa o XenonRecomp **fixado em
  `ddd128bcca99fe8bfbb99bea583c972351fa6ace`** (mesmo gitlink auditado no
  OldestBen/WOSRECOMP) com submódulos conferidos por SHA e compila
  XenonAnalyse, XenonRecomp e `wos_config_gen` **fora do repositório**. ~15 s.
- `wos_config_gen` (em `tools/xenon_config/`) carrega a imagem com o
  XenonUtils, aplica XEXP opcional e **encontra sozinho as 8 funções auxiliares**
  (`__savegprlr_14`, `__restgprlr_14`, `__savefpr_14`, `__restfpr_14`,
  `__savevmx_14`, `__restvmx_14`, `__savevmx_64`, `__restvmx_64`) pela sequência
  completa de instruções, não só pela primeira palavra. O README do upstream
  diz que não havia mecanismo para isso. Zero ou mais de uma ocorrência é erro.
- `scripts/recompile_pipeline.py synthetic` gera um ELF PowerPC **sintético**
  (`scripts/make_synthetic_ppc_elf.py`, nenhum byte de jogo), roda
  wos_config_gen → XenonAnalyse → XenonRecomp → compila o C++ gerado → executa
  e confere: retorno do entry point, chamada indireta pela tabela de funções e
  ida e volta de registradores GPR/FPR pela memória guest big-endian.
  Saída: `SYNTHETIC_RECOMP_E2E_OK mappings=238`. Registrado no CTest como
  `wos_synthetic_recomp_e2e` quando `-DWOS_XENON_TOOLCHAIN_DIR` é passado.

## O que NÃO está comprovado
- Nada foi rodado contra o `default.xex` real nesta rodada: a cópia privada não
  está neste ambiente. Compatibilidade da mídia com XenonUtils, unicidade das
  8 funções no binário real e qualidade das jump tables continuam pendentes.
- `longjmp_address`/`setjmp_address` não são detectados; o TOML sai sem eles.
- O C++ gerado do jogo não foi compilado nem ligado; não existe camada de
  kernel/xam (imports) que permita executá-lo. Sem UWP, D3D12 ou Xbox.
- GitHub Actions: todos os jobs deste repositório param antes de começar com
  "recent account payments have failed or your spending limit needs to be
  increased". Nenhum resultado de CI existe até a cobrança ser resolvida.

## Como rodar com a cópia própria (tudo fora do Git)
```bash
scripts/build_xenon_toolchain.sh ~/wos-toolchain
python3 scripts/recompile_pipeline.py synthetic --toolchain ~/wos-toolchain
python3 scripts/recompile_pipeline.py game --toolchain ~/wos-toolchain \
    --xex /privado/default.xex [--xexp /privado/default.xexp] \
    --work /privado/wos-work --compile-check
```
O modo `game`:
1. recusa XEX, XEXP e pasta de trabalho dentro do repositório;
2. confere Title ID `41560815` e o SHA-256 da revisão verificada
   (`3183f0be…479c`); outra revisão só com `--sha256 any`;
3. gera `wos.toml` com caminhos relativos, otimizações desligadas e as 8
   funções; com XEXP, regrava sempre a imagem corrigida (nunca reaproveita uma
   antiga);
4. roda XenonAnalyse **na imagem que será recompilada** (corrigida, se houver);
5. roda XenonRecomp e exige saída nova (falha também em crash: o XenonRecomp
   fixado dá segfault quando a imagem não tem `.pdata`);
6. com `--compile-check`, compila cada `ppc_recomp.*.cpp` em objeto e lista as
   unidades que falharem;
7. grava `pipeline_summary.json` e `pipeline.log` na pasta privada.

## Próximos passos técnicos
1. Rodar o modo `game` com a cópia legítima do usuário e registrar o resumo
   (sem publicar bytes, TOML com endereços do jogo ou C++ gerado).
2. Detectar setjmp/longjmp e revisar as jump tables (o OldestBen relata 33
   switches com fluxo incorreto).
3. Começar a camada de imports (319 de xboxkrnl, 120 de xam) sobre
   `runtime/import_resolver.h` e `runtime/guest_memory.hpp`, até o `_xstart`
   ligar e rodar no Windows x64; depois host UWP e Series S.
