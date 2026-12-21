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

## Execução na cópia real (2026-12-20, mídia do usuário, SHA-256 3183f0be…479c)
- `game`: XenonUtils carregou o XEX (base 0x82000000, entrada 0x82B15E38); as 8
  funções auxiliares foram achadas **uma vez cada**; XenonAnalyse achou 498 jump
  tables; XenonRecomp gerou **79.140 funções em 310 arquivos C++ (188 MB)** em
  ~13 s. `--compile-check`: **os 310 compilam** com clang 18 -O1 (3 min, 4 núcleos).
- Avisos do XenonRecomp: 123 switches pulavam para fora da função (corrigido em
  21/12, ver abaixo) e 265 instruções não
  reconhecidas em 258 endereços, que hoje **somem do código gerado** — principalmente
  `vrfip128` (145), `vcmpgtsw.` (39), `bso` (23), `vcmpgtsh` (18).
- `boot-probe`: o C++ gerado **liga** com stubs para os imports e o `_xstart`
  roda. O kernel mínimo do probe (`tools/boot_probe/kernel_*.cpp`, 64 imports)
  agora tem memória, TLS por thread, **threads reais**, eventos, semáforos,
  mutex, esperas com timeout, seções críticas, arquivos somente leitura e
  `DbgPrint`. Resultado (20/12, noite): o jogo cria e roda **8 threads** (o
  próprio jogo as nomeia "JQ worker 0" a "JQ worker 4" e "Game Master"),
  procura `D:\game_shared.ini`, passa pela inicialização da GPU e fica
  esperando a GPU consumir o ring buffer de comandos.
- GPU mínima (20/12, 21h): `tools/boot_probe/pm4.h` interpreta os pacotes PM4 do
  ring buffer (registradores, escritas de memória, fences de evento, esperas,
  buffers indiretos, interrupções; desenhos só contados), numa thread de GPU
  acordada pelas escritas em CP_RB_WPTR (capturadas via `PPC_MM_STORE_U32`,
  `wos_mmio.h`), e o vsync chama o callback do jogo a 60 Hz. O jogo **passa da
  espera da GPU**: 106 pacotes, 24 draws, 6 fences, 12 threads, controle
  (XamInputGetState), áudio (XAudio) e notificações. Ele então procura os
  arquivos do disco (`D:\amalga.toc`, `D:\sound\soundsrc_rvb.pck`...), não acha,
  chama `XamShowDirtyDiscErrorUI` e cai numa chamada indireta para um ponteiro
  nulo. O próximo bloqueio são os arquivos do disco.
- Arquivos do disco (21/12, 00h30): com `game_shared.ini`, `amalga.toc` e
  `packs/GAME.XEPACK` da cópia própria em `WOS_GAME_DIR`, o aviso de disco sumiu.
  A leitura do pacote é assíncrona (estilo ReadFileEx): o kernel do probe agora
  enfileira a conclusão como APC (o bit 0 do ponteiro da rotina é uma flag) e a
  entrega nas esperas alertáveis. O jogo lê o `GAME.XEPACK` inteiro (14,5 MB em
  28 leituras), entra no laço principal e cai numa chamada para um ponteiro
  nulo: a busca do tratador de estado `ARG_FROM_STATE` (sub_82404DB8) não acha
  registro e o resultado é chamado sem checagem (sub_82405D10).
- Causa achada (21/12): **funções com switch cortadas ao meio pelo XenonRecomp**.
  Quando uma função não tem entrada no `.pdata`, a análise dele termina a função
  no primeiro `bctr`; os blocos dos casos viram "funções" separadas e cada caso
  é gerado como um `return` simples, com o resultado errado. Exemplo: sub_823EC5A0
  ("este espaço de nomes aceita nome de variável?") sempre devolvia 0, então o
  compilador do script de IA do jogo (SLIM) registrava `slim_metastate all(...)`
  com nome automático ("slim_metastate-0001"); depois `&all` virava ponteiro nulo,
  o argumento sumia da regra `slim_rule("use_left_weapon", &all, NULL, ...)` e o
  `NULL` caía no lugar do estado de origem.
- Correção no pipeline (`game`): depois de cada XenonRecomp, o script lê no
  código gerado cada função com caso `// ERROR: 0x...`, une os pedaços até o fim
  do pedaço que tem o caso mais alto e grava `functions = [...]` no TOML; repete
  até não sobrar nenhum (3 rodadas, ~15 s). Resultado: **122 funções corrigidas,
  0 switches para fora da função** (78.479 funções). `--keep-switch-splits`
  desliga isso para diagnóstico.
- Com a correção, o jogo passa do script de IA, continua o laço principal (2,4
  milhões de fences, 3.600 vblanks em 60 s) e pede o próximo pacote,
  `D:\packs\globaltext_ENGLISH.XEPACK`, que não está aqui. Sem crash.
- Pacote de textos (21/12, manhã): com `packs/GLOBALTEXT_ENGLISH.XEPACK` (216 KB,
  cópia própria) o jogo lê os textos, chega a 75 draws e faz a **primeira troca
  de quadro**: `VdSwap`, `VdGetCurrentDisplayInformation`, `VdSetDisplayMode`,
  `VdInitializeScalerCommandBuffer`, `VdPersistDisplay` e `RtlFillMemoryUlong`
  agora são implementados no probe (o `VdSwap` grava o pacote PM4_XE_SWAP no
  espaço reservado no ring, e o interpretador conta 1 quadro apresentado). Em
  seguida pede `D:\packs\spidermanlogo.XEPACK`, que não está aqui. Sem crash.
- Pacote do logo (21/12, manhã): com `packs/SPIDERMANLOGO.XEPACK` (4 KB) o jogo
  chega a 179 draws e **3 quadros apresentados**, lê notificações do sistema
  (`XNotifyGetNext`) e pede `D:\packs\MEGACITY.XEPACK` (a cidade), que não está
  aqui. Sem crash.
- Cidade (21/12, manhã): com `packs/MEGACITY.XEPACK` (71 MB, enviado em partes
  ZIP e conferido pelo CRC) o jogo lê o pacote inteiro e trava esperando a GPU.
  Quatro correções, todas no probe ou no pipeline:
  1. **Fences por registrador scratch** (`pm4.h`): o D3D do jogo marca o fim de
     cada lote escrevendo SCRATCH_REG0..7, e o CP espelha esses valores na
     memória (SCRATCH_ADDR, bits de SCRATCH_UMSK). Sem o espelho a CPU esperava
     para sempre (sub_82ABA260).
  2. **Interrupção por CPU**: o pacote INTERRUPT traz uma máscara de CPUs; o
     tratador do jogo roda uma vez por CPU e limpa o bit dela (PCR+0x10C) no
     contador que a GPU espera. Agora `kernel_gpu.cpp` chama o tratador com o
     número de CPU certo.
  3. **Status de vblank** (registrador 0x1951, bit 0): o tratador de vblank só
     libera as trocas de quadro pendentes (e o contador SCRATCH_REG1 que a GPU
     espera) com esse bit ligado; o jogo lê com um load comum.
  4. **Switch com índice de 64 bits** (pipeline): o XenonRecomp gera
     `switch (ctx.rN.u64)` mas o PowerPC limita o índice com `cmplwi` de 32 bits;
     um `rlwinm` com máscara que dá a volta deixa lixo na metade alta e o host
     lia a tabela fora do limite (crash em sub_826BCCE0). `game` agora troca os
     512 switches para `.u32`.
  Os registradores da GPU acessados por MMIO passaram a usar o mesmo arquivo de
  registradores do CP, e o relatório lista registradores lidos/escritos, opcodes
  PM4 desconhecidos e a última espera da GPU que expirou.
- Blocos da cidade: depois o jogo pede `CH_SPIDERMAN_RVB` e blocos da grade
  (`P05X1`, `L17`, `Q06`, `Q07`, `P18`, `P20`...), um por vez. Com 17 deles
  (baixados da pasta do Drive do usuário, cópia própria, fora do Git) ele
  **para de pedir arquivos e fica no laço lendo o controle** (1.036 chamadas de
  `XamInputGetState` em 60 s), com ~10.500 draws e 121 quadros apresentados, sem
  crash. O desenho ainda só é contado; nada aparece na tela.
- Achado: o jogo registra o write-back do read pointer com o próprio bloco +
  0x3C e espera fences escritas pela GPU no início do bloco; por isso só o read
  pointer não bastava e foi preciso executar os pacotes.
- Com `VdIsHSIOTrainingSucceeded` stubado em 0 o jogo imprimia "D3D: GPU
  initialization (HSIO training) has failed so no graphics will render"; agora
  retorna 1.
- Os arquivos do disco não estão neste ambiente. O probe lê, somente leitura, a
  pasta apontada por `WOS_GAME_DIR` (a extração do disco da cópia própria, fora
  do Git) e lista cada caminho pedido, encontrado ou não.
- Achado de integração: o host precisa chamar `ctx.fpscr.loadFromHost()` antes do
  `_xstart`; com `csr` zerado o primeiro `enableFlushMode()` desmascara todas as
  exceções de ponto flutuante e o processo morre com SIGFPE.

## O que NÃO está comprovado
- O comportamento das instruções não reconhecidas (os switches foram corrigidos
  pelo limite da função; o fluxo de cada caso não foi conferido um a um).
- `longjmp_address`/`setjmp_address` não são detectados; o TOML sai sem eles.
- O C++ gerado do jogo não foi compilado nem ligado; não existe camada de
  kernel/xam (imports) que permita executá-lo. Sem UWP, D3D12 ou Xbox.
- GitHub Actions ficou bloqueado por cobrança até 22/11; em 20/12 voltou a
  rodar e todos os 8 jobs passaram (run 50689736543), inclusive
  `xenon-toolchain-e2e`.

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

## Boot probe
```bash
python3 scripts/recompile_pipeline.py boot-probe --toolchain ~/wos-toolchain \
    --xex /privado/default.xex --work /privado/wos-work
```
Gera stubs (`scripts/gen_import_stubs.py`), compila `tools/boot_probe/` com o C++
privado e grava `boot_probe.txt` na pasta privada: imports implementados usados,
imports stubados alcançados em ordem e onde parou (timeout, falha ou caminho fatal
como KeBugCheck).

Variáveis de ambiente do probe (rodando `wos_boot_probe <xex> [segundos] [orçamento de imports]` direto):
- `WOS_GAME_DIR`: pasta com os arquivos do disco (cópia própria, fora do Git).
- `WOS_DUMP_DIR` + `WOS_DUMP_FRAMES=200,600,...`: grava, por quadro listado (e no último),
  `frameNNNNN.txt` com as texturas usadas, um PNG por textura e `frameNNNNN_sheet.png`.
- `WOS_TRACE_IMPORT=<nome>`: cadeia de chamadas do jogo nas primeiras chamadas a um import stubado
  (`WOS_TRACE_IMPORT_SKIP=n` pula as n primeiras, para ver um laço mais tarde).
- `WOS_PRESS_BUTTONS="start@50,a@60"`: aperta botões do controle 0 por meio segundo nesses segundos.
- `WOS_CAPTURE_FILE=arquivo` + `WOS_CAPTURE_FRAME=n` ou `WOS_CAPTURE_AFTER=segundos`: grava um quadro
  inteiro no formato WCAP1 (`tools/boot_probe/wcap.h`, leitor `tools/render/wcap.py`). Arquivo privado.
- `WOS_DUMP_SHADERS=dir` (+ `WOS_DUMP_SHADERS_AT=segundos`, padrão 120): grava os containers de shader
  que estão na memória (privado; ver `docs/RENDER_PLAN.md`).
- `WOS_TRACE_READS=n`: guarda as n primeiras leituras de cada arquivo no relatório (padrão 8).
- `WOS_PM4_NO_PREDICATION=1`: ignora o tiling predicado (roda todo pacote em toda faixa).
- `WOS_TRACE_BINS=segundos`: lista SET_BIN_* e os pacotes tipo 3 de um quadro nesse instante.
- `WOS_ASYNC_IRQ=1`: entrega as interrupções da GPU de uma fila em thread própria (o padrão é na
  thread do processador de comandos; com a fila o jogo cai ao carregar a cidade).
- `WOS_STALL_REGS=1`: o relatório de threads paradas também lista os registradores de cada thread do
  jogo e, quando r29/r31 parece o device do D3D, a cerca (fence) concluída e a emitida.
- `WOS_VBLANK_HZ=n`: muda a frequência do vblank (padrão 60), só para teste de ritmo.
- `WOS_GUARD_NULL=1`: os primeiros 64 KB ficam sem acesso, como no console; a falha lista a cadeia.
- `WOS_GPU_WATCH=1`: a cada 5 s, quadros, draws, rptr/wptr e a espera em curso do processador de comandos.
- `WOS_TRACE_OPEN=<trecho>` e `WOS_TRACE_ODD_OPENS=1`: cadeia de chamadas de aberturas de arquivo
  com esse trecho no nome ou com bytes não imprimíveis.

## Próximos passos técnicos
1. Descobrir por que, depois de carregar a primeira fase, buffers de comando com marcadores
   (fences) ficam fora da fila da GPU (um worker de D3D fica num laço do interpretador de
   comandos); depois os vídeos `attract.bik` se pedidos.
2. Depois: desenho de verdade (Xenos → D3D12), que hoje é só contado.
3. Conferir as instruções VMX preenchidas por `patch_vmx_traps` contra hardware ou Xenia (ordem dos tipos D3D raros).
4. Detectar setjmp/longjmp e revisar as jump tables (o OldestBen relata 33
   switches com fluxo incorreto).
5. Levar a camada de imports para Windows x64 e depois para o host UWP; a GPU
   (Vd*/Xenos → D3D12) é o maior bloco depois disso.
