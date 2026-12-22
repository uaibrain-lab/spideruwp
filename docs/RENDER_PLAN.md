# Desenho de verdade: Xenos → Direct3D 12

Escolha do usuário (21/12/2026): começar o desenho real. Este documento registra o plano e o que
já foi comprovado. Nada aqui contém dados do jogo; shaders extraídos e HLSL gerado ficam só na
pasta privada.

## Base escolhida para os shaders
- **XenosRecomp** (`hedge-dev/XenosRecomp`, MIT, commit `70a084c2392378818a4da4086e8e3420b4c3ea8d`):
  converte containers de shader do Xbox 360 em HLSL. Usamos só o recompilador
  (`shader_recompiler.cpp`), compilado do fonte com `fmt` em modo header-only; o DXC pré-compilado
  do submódulo `dxc-bin` **não** é executado.
- Os shaders do jogo estão nesse formato: o boot probe ganhou `WOS_DUMP_SHADERS=dir`
  (`tools/boot_probe/shader_dump.cpp`), que procura containers (`flags & 0xFFFFFF00 == 0x102A1100`)
  na memória do jogo e grava cada um uma vez.

## Primeiro resultado (21/12/2026, cópia própria do usuário)
- 1.300 containers distintos na memória depois de chegar à cidade.
- 893 (69%) viram HLSL sem erro.
- 305 param em instruções ALU com endereçamento relativo nas duas constantes
  (`const0Relative && const1Relative`, não implementado no XenosRecomp).
- 101 param em vertex fetch de um elemento que a declaração de vértices não lista.

## Modo WOS do tradutor (21/12/2026)
`tools/render/xenosrecomp-wos.patch` (aplicar sobre o commit acima) liga, com `-DWOS_RECOMP`, um modo
que não depende da tabela de constantes nem da declaração de vértices:
- todas as constantes ALU vêm de um vetor `C(i)` (256 float4 por estágio); acesso relativo vira
  `C(n + a0)` / `C(n + aL)`; constantes literais do shader (`def`) continuam locais;
- vertex fetch vira `wos_vfetch(...)`, que lê os vértices direto da memória da GPU (512 MB como
  `ByteAddressBuffer`) com a fetch constant, o formato e a troca de bytes certos;
- texturas e samplers ligam pelo slot de fetch (`s0`..`s31`), bool constants por índice
  (`wos_bool(n)`), loop constants `i0`..`i31`, 64 registradores;
- export para um interpolador que o shader não declara vai para `wosDiscard`.
`tools/render/wos_xenos_common.hlsli` define tudo isso (layout de bindings no topo do arquivo).
`tools/render/xenos_hlsl.cpp` aceita um container ou microcódigo puro (`--ucode vs|ps`), embrulhando o
microcódigo num container com interpoladores genéricos (export i do VS = entrada i do PS = TEXCOORDi).
Compilar: `tools/render/build_xenos_hlsl.sh <checkout do XenosRecomp com o patch> <saída>`.

Resultados com a cópia do usuário:
- containers achados na memória: 1.299 de 1.300 traduzem (antes 893); 842 compilam para DXIL. Os
  outros parecem ser cabeçalhos cuja parte física (microcódigo) não está logo depois deles na
  memória, então o scanner pegou lixo; por isso o caminho principal passou a ser o microcódigo
  real que a GPU recebe.
- **quadro da cidade gravado** (frame 5658): 1.317 draws, 44 shaders, 34 pares VS/PS, 56,5 MB de
  memória. **Os 44 shaders viram HLSL e compilam para DXIL (D3D12) e SPIR-V (Vulkan)** com o DXC
  compilado do fonte (`microsoft/DirectXShaderCompiler` 9c9779de).
- Alvos do quadro: 1280x720 com MSAA 4x na EDRAM (formato de cor 2_10_10_10_FLOAT_AS_16_16_16_16,
  profundidade 24/8), mais alvos menores (pós-processamento). Primitivas: quad list (744),
  triangle strip (270), point list (192), rectangle list (73), triangle list (38).

## Gravação de quadro (WCAP1)
`tools/boot_probe/wcap.h` define o formato; o probe grava com `WOS_CAPTURE_FILE=arquivo` e
`WOS_CAPTURE_FRAME=n` ou `WOS_CAPTURE_AFTER=segundos`. O arquivo tem os registradores do início do
quadro, cada draw (mudanças de registrador, draw initiator, buffer de índices, shaders do `IM_LOAD`)
e a memória que eles leem (microcódigo, índices, vértices, texturas). `tools/render/wcap.py info|shaders`
lê o arquivo. Uma gravação contém dados do jogo: fica só na pasta privada.

## Tiling preditivo (descoberto no quadro gravado)
A cena 1280x720 com MSAA 4x não cabe nos 10 MB de EDRAM, então o D3D do Xbox 360 desenha a tela em
3 faixas (linhas 0–256, 256–512, 512–720), repetindo os comandos com `SET_BIN_SELECT` e pacotes
predicados (bit 0 do cabeçalho type-3), e faz um resolve por faixa. `pm4.h` agora honra
`SET_BIN_MASK`/`SET_BIN_SELECT` para estado de render, draws, `INTERRUPT` e `WAIT_REG_MEM` (o callback
do fim do quadro roda só na primeira faixa; rodá-lo nas 3 repetia o quadro na fila e travava o
carregamento depois do New Game). Escrita em memória, fences, swap e IB continuam sempre rodando:
honrar a predicação em todos fez o jogo cair 4 de 4 vezes ~80 s depois (chamadas indiretas para lixo
ao carregar a fase). `WOS_PM4_NO_PREDICATION=1` desliga tudo.
Cada draw vem predicado com a máscara das faixas que ele toca, que o D3D calcula com os extents
que a GPU escreve no `EVENT_WRITE_EXT` (opcode 0x5A) durante a primeira faixa; o probe informa
tela inteira, então todo draw roda em todas as faixas.

## Reprodutor (Linux, Vulkan)
`tools/render/wcap_replay.cpp` desenha uma gravação com Vulkan (lavapipe serve) e grava o último
resolve do quadro como PNG; `tools/render/compile_capture_shaders.sh` prepara os shaders da gravação
(HLSL → SPIR-V e DXIL) e o geometry shader de rectangle list (`wos_rectlist_gs.hlsl`). Modela hoje:
EDRAM como alvos do host por base/pitch/formato (sem MSAA), resolves como cópias para texturas pela
endereço de destino (com clear de cor/profundidade), quad list, rectangle list, viewport, blend,
máscara de cor, profundidade, teste alfa, texturas 2D (8888/DXT ou vindas de resolve). Falta: point
sprites, stencil, MSAA, gama, texturas 1D/3D/cubo e formatos float, mips, resolve de profundidade.
Opções de depuração: `--dump dir`, `--stop N`, `WOS_REPLAY_DEBUG_PS`, `WOS_REPLAY_EXPOSURE`,
`WOS_REPLAY_STATS`, `WOS_REPLAY_NO_ALPHA_TEST`, `WOS_REPLAY_DEBUG_DEPTH`.

## Próximos passos
1. Reproduzir o quadro gravado: EDRAM (alvos 1280x720 MSAA 4x e os pequenos), resolves
   (cópia da EDRAM para a memória, que vira textura do passo seguinte), estados de blend,
   profundidade e rasterização, viewport, e as primitivas que o D3D12 não tem (quad list,
   rectangle list, point list com tamanho) convertidas em triângulos.
2. Primeiro alvo de teste no Linux com Vulkan (lavapipe), usando o SPIR-V do mesmo HLSL; o backend
   D3D12 do Xbox usa o DXIL do mesmo HLSL e o mesmo layout de bindings.
3. Comparar a imagem com o que o jogo mostra (as texturas já conferidas em PNG ajudam).
4. Levar o renderizador ao host UWP do Xbox.
5. Depois disso: cache de shaders (pré-compilação) e upscaling, como pedido.

## Desenho ao vivo e cache de shaders (2026-12-21)

O probe grava um quadro WCAP1 a cada `WOS_LIVE_EVERY` segundos em `WOS_LIVE_DIR`, e
`tools/render/wos_live.py` desenha cada um assim que ele aparece:

    WOS_LIVE_DIR=live WOS_LIVE_EVERY=8 ./wos_boot_probe default.xex 320 4000000000
    python3 tools/render/wos_live.py live shader-cache frames xenos_hlsl_wos dxc wcap_replay

O cache (`shader-cache/`, privado) guarda por shader (microcódigo + estágio + interpoladores) o
HLSL, o SPIR-V e o DXIL. Cada shader é traduzido uma vez; os quadros seguintes só reutilizam. O
mesmo cache serve de pré-carregamento para o build UWP, que vai usar o DXIL no Direct3D 12.

## Desenho contínuo no Windows (wos_play, 2026-12-21)

- `tools/render/wos_d3d12_renderer.{h,cpp}`: `D3D12Renderer`, o reprodutor D3D12 transformado num
  desenhista que vive enquanto o jogo roda. Guarda de um quadro para o outro o que o console guarda
  (alvos da EDRAM, cópia da memória do console na GPU, texturas decodificadas, resolves) e só
  descarta uma textura quando o bloco de memória dela muda. `present()` desenha o quadro na janela
  mantendo a proporção.
- Shaders: `ShaderCache` procura o DXIL pelo microcódigo (mesma chave do `wos_live.py`). Um shader
  que ainda não está no cache vai para `shader-cache/pending/`, e
  `wos_live.py --pending shader-cache xenos_hlsl dxc` traduz esses no PC para a próxima vez.
  No Windows sem clang: `CXX="g++ -static" tools/render/build_xenos_hlsl.sh` (MinGW) e
  `wos_live.py --pending shader-cache xenos_hlsl.exe dxc.exe --dxil-only` com o DXC do Windows SDK.
- Quadros sem arquivo: com um "sink" instalado (`tools/boot_probe/wos_frames.h`) a thread da GPU
  grava cada quadro na memória e entrega ao host; um bloco só entra no quadro se mudou desde a
  última entrega, e o host lê o resto direto da memória do console. Medido aqui: 30 quadros por
  segundo gravados, cerca de 0,4 MB por quadro (eram 50 a 200 MB e 1 quadro por segundo antes de
  comparar só os registradores escritos e ler cada bloco uma vez).
- `tools/host/wos_play_win32.cpp`: o jogo numa janela do Windows. O código recompilado roda nas
  threads dele, o desenho numa thread própria; se o desenho atrasa, o jogo não espera (os quadros
  do meio não são gravados). Controle por XInput ou teclado. Montado por `tools/boot_probe`
  (CMake, alvo `wos_play`, só Windows), então só no PC de quem tem a cópia do jogo.
- CI: `wos_play_test` passa uma captura sintética pelo mesmo caminho (janela, swap chain, WARP) e
  confere a imagem.
- Xbox/UWP: `tools/host/wos_play_uwp.cpp` (C++/WinRT, para o clang-cl montar junto com o código
  recompilado): CoreWindow, controle por Windows.Gaming.Input, arquivos do jogo em
  `LocalState\game`, shaders em `LocalState\shader-cache`, registro em
  `LocalState\wos_play_log.txt`. O CI compila a versão sem o jogo (`wos_play_uwp_test`); nada é
  empacotado.
- `wos_play.exe` também sai daqui por clang com alvo mingw (`--target=x86_64-w64-mingw32`, lld),
  com o código do jogo privado; VirtualAlloc2/MapViewOfFile3 são procurados em kernelbase.dll na
  hora, sem biblioteca de importação.
- Falta: rodar `wos_play` com o jogo num PC, montar a versão UWP com o código do jogo (no PC da
  pessoa usuária, Visual Studio + clang-cl) e o desempenho de decodificar texturas na CPU.
