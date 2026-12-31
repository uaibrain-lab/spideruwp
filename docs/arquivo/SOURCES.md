# Fontes técnicas — Spider-Man: Web of Shadows UWP
Pesquisa em 18/11/2026. Priorizar fonte original e reprodutibilidade de build, não afirmações de releases.

## Recompilação mais avançada — original indisponível
- https://github.com/toowasmir/WebOfShadowsRecomp — atualmente HTTP 404.
- Catálogo histórico: https://recompendium.com/en/recomp/spider-man-web-of-shadows/
- O catálogo e README de mirror relatam recompilação Xbox 360->Windows x64 via ReXGlue, 18.622+ funções, Direct3D12/ROV, gameplay, saves, versão 2.0.4 de outubro 2026.
- Não foi comprovada uma árvore integral reconstruível nem licença de todos os componentes.

## Cópia acessível
- https://github.com/lukerb52/WebOfShadowsRecomp
- Confirmado via GitHub: README, launcher Python, src, patches, executáveis e DLLs distribuídos.
- Não constou CMakeLists.txt na listagem da raiz verificada, apesar de README indicar CMake. Auditar árvore interna e arquivos necessários; não importar/executar binários sem revisão.
- Versão Xbox 360 com Title ID 41560815, ISO ou pasta extraída própria. Não comitar os dados.
- A dependência de AVX2+FMA3 no desktop não demonstra que UWP compilará.

## Segunda base, estágio mais inicial
- https://github.com/OldestBen/WOSRECOMP — XenonRecomp/XenosRecomp, 85 imports, janela D3D11, sem renderização real; problemas de controle de fluxo documentados.
- https://github.com/kirbystealer/WebOfShadowsTools — pesquisa em formatos de arquivo / motor Treyarch NGL.
- https://github.com/Algerianportslab/Spider-man-Web-Of-Shadows-Wii-Recompile-Project — alegação de progresso Android/iOS da versão Wii; README informa fonte privada. Não é substituto da versão 360.

## Precedentes UWP (outros jogos)
- https://github.com/itzjuan612/WiiCompiled-Xbox-UWP — correções práticas D3D12/DXC, AppContainer, cache/memória, modo Game.
- https://github.com/Cosmo/gow3_xbox — launcher de outro jogo com UWP.

## Falso positivo: Spider-Man diferente
- https://github.com/BBCPrince/UWP-Spider-Launcher — projeto de launcher para outro título Spider-Man, com versões Steam 3.0618/4.0630. Não é port de Web of Shadows.

## Alternativa PC, por ora secundária
- https://www.pcgamingwiki.com/wiki/Spider-Man:_Web_of_Shadows — versão PC usa Direct3D9 x86 legado. Um processo UWP x64 não carrega naturalmente executável x86/Win32 de desktop.
- Escolher código recompilado x64 com fontes completas antes de considerar uma camada x86/Win32 maior.

## Perguntas que desbloqueiam desenvolvimento
1. Qual fonte contém tudo para reproduzir build de runtime e renderer?
2. Licenças reais de cada arquivo e biblioteca?
3. Que partes do D3D12/ROV de ReXGlue dependem de APIs não-UWP?
4. Como fornecer jogos e gerar código localmente sem redistribuir materiais protegidos?
5. O consumo de memória / GPU cabe no Series S UWP em modo Game?

## Auditoria detalhada — 18/11/2026
Consultar [UPSTREAM_AUDIT.md](UPSTREAM_AUDIT.md): lista de arquivos de lukerb52, include ausente do código gerado, dependências desktop, licença não localizada, licença MIT limitada do OldestBen e notas de formatos PCPACK/PCAPK.


## Referências do formato XEX2 e evidência local (19/11/2026)
- Definição de cabeçalhos e constantes: https://github.com/hedge-dev/XenonRecomp/blob/main/XenonUtils/xex.h ; documentação independente: https://reverseengineering.wiki/index.php/Format:XEX2_(Xbox_360_executable).
- Material de ferramentas do OldestBen em branch experimental: https://github.com/OldestBen/WOSRECOMP/blob/claude/spiderman-web-shadows-recompile-ad7kn5/docs/01-getting-started.md ; descreve `xex_info`, XenonAnalyse e XenonRecomp, mas **não** é prova de recompilação completa nem da versão de mídia recebida.
- Com base exclusivamente no cabeçalho da cópia legítima fornecida pelo usuário nesta conversa: Title ID `41560815`, Media ID `638BF87A`, SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`, 439 imports. Apenas metadados/texto/hash no Git, sem payload.
- ReXGlue SDK: https://github.com/rexglue/rexglue-sdk . Deve ser integrado com build e licença verificados, não confundido com o dispatcher sintético existente.
