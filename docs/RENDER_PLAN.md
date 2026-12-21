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

## Próximos passos
1. Completar o tradutor: endereçamento relativo duplo, vertex fetch sem declaração.
2. Ligar o shader que a GPU carrega (`IM_LOAD`, endereço do microcódigo) ao container de origem
   (a parte física do container é o microcódigo).
3. Gravar um quadro completo no probe: estado dos registradores, constantes, fetch constants,
   índices, vértices e texturas de cada draw.
4. Reproduzir o quadro em D3D12 (no Linux: vkd3d sobre lavapipe; no CI Windows: D3D12 WARP) e
   comparar a imagem.
5. Levar o renderizador ao host UWP do Xbox.
6. Depois disso: cache de shaders (pré-compilação) e upscaling, como pedido.
