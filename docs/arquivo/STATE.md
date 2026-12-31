# STATE — Spider-Man: Web of Shadows UWP
Última atualização: 2026-12-21
Status geral: **JOGO RECOMPILADO, COMPILADO E LIGADO NO LINUX x64; BOOT LÊ O PACOTE DO JOGO E ENTRA NO LAÇO PRINCIPAL SEM CRASH, CARREGA A CIDADE, PASSA PELO TÍTULO E MENU COM CONTROLE SIMULADO, CARREGA A PRIMEIRA FASE E DESENHA A CIDADE COM O HOMEM-ARANHA (~4.000 DRAWS POR QUADRO, TEXTURAS CAPTURADAS; QUADRO GRAVADO E SEUS 44 SHADERS COMPILANDO PARA D3D12; DESENHO AINDA NÃO RENDERIZADO EM TELA); NENHUM PORT UWP VALIDADO**. Ver [RECOMP_PIPELINE.md](../RECOMP_PIPELINE.md).

## Achados concretos
- Repositório privado `uaibrain-lab/spideruwp` existe em `main`; docs de bootstrap em andamento.
- Recompilação Xbox 360 -> Windows x64 via ReXGlue atribuída a `toowasmir/WebOfShadowsRecomp`, com D3D12 e gameplay de PC descritos pelo autor/catálogos. Original não está acessível no GitHub (404 em 18/11).
- Cópia `lukerb52/WebOfShadowsRecomp` está acessível e documenta x64, ReXGlue, 18.622+ funções, D3D12, AVX2+FMA3. A listagem de raiz mostra executáveis e componentes binários; não confirma árvore completa de build do engine. Evitar executar/importar binários externos sem revisão.
- `OldestBen/WOSRECOMP` acessível; README informa janela D3D11, 85 imports, carregamento parcial de assets, mas sem apresentar jogo.
- `kirbystealer/WebOfShadowsTools` traz engenharia de formatos/engine Treyarch NGL.
- `BBCPrince/UWP-Spider-Launcher` é voltado a um jogo Spider-Man de geração posterior; **não** demonstrou Web of Shadows.
- `WiiCompiled-Xbox-UWP` demonstra técnicas transferíveis para um jogo de arquitetura semelhante, não valida este.
- Para a abordagem ReXGlue, o jogo exige recursos da versão Xbox 360 (Title ID 41560815) externos ao repositório; a versão PC usa D3D9 e binário legado, não é substituto plug-and-play.

## Gates
G0 Pesquisa/fonte completa/legality: EM ANDAMENTO
G1 Build baseline x64 PC: NÃO INICIADO
G2 Host Xbox UWP: NÃO INICIADO
G3 Render D3D12: NÃO INICIADO
G4 Bootstrap do jogo: NÃO INICIADO
G5 Gameplay/desempenho: NÃO INICIADO
G6 Instalação: NÃO INICIADO

## Bloqueadores
- Maior risco atual: ausência de fonte integral disponível para a recompilação de PC mais avançada.
- O código x64/Windows não tem teste UWP; importações, D3D12, ROV, shader APIs e memória exigem auditoria.
- Nenhuma ISO nem jogo proprietário foi importado; correto para a fase atual.
- Não foi feito build nem teste em Xbox desta base.

## Próximo trabalho autônomo
1. Mapear arquivos concretos `src/`, `patches/`, libs/binaries e licenças em `lukerb52/WebOfShadowsRecomp`; registrar lista de arquivos de build faltantes.
2. Mapear build real e gaps do `OldestBen/WOSRECOMP`; escolher uma fonte reconstruível.
3. Analisar interfaces ReXGlue, D3D12 e padrões UWP documentados no WiiCompiled; preparar um host mínimo sem código de jogo.
4. Documentar evidências e bloquear decisões sem prova; atualizar docs/CHANGELOG.md após mudanças.

## Regras de handoff
- Consultar este STATE, o ROADMAP, SOURCES e últimos commits antes de cada mudança.
- Cada conclusão precisa de comando/teste/artefato verificável; não atribuir resultados de Windows ao Series S.
- Trabalho exclusivo em `uaibrain-lab/spideruwp`; NÃO modificar gtauwp.
- Não redistribuir mídia, executáveis comerciais, chaves, saves, SDK proprietários ou material protegido derivado.

## Bootstrap de código de segurança (18/11/2026)
- scripts/verify_repo.py: verificador local sem dependências; verifica presença de documentos e nomes versionados proibidos.
- tests/test_verify_repo.py: testes unitários sobre identificação de caminhos sensíveis.
- Código e testes **publicados e conferidos no GitHub**, mas execução dos testes ainda **NÃO verificada** nesta rodada; primeira tarefa da próxima execução: executar python -m unittest discover -s tests -v e python scripts/verify_repo.py num checkout local, registrar resultado.
- Ainda **não existe binário jogável, compilação UWP ou teste do jogo** neste repositório.

## Rodada 1 — auditoria estática e CI (18/11/2026)
- Criado docs/UPSTREAM_AUDIT.md: listagem concreta de src/, hooks/, stubs/, patches/ e bin/ do espelho lukerb52; main.cpp requer generated/default/wos_recomp_init.h, ausente da árvore publicada; não há CMakeLists.txt na raiz nem LICENSE explícita na listagem. **Rebuild do espelho NÃO demonstrado.**
- OldestBen/WOSRECOMP possui CMakeLists.txt, .gitmodules e LICENSE.md MIT para scaffold; ainda sem gameplay/rendering e sem build local reproduzido. **Candidato para próximos testes de build sem jogo.**
- Corrigido scripts/verify_repo.py: bloquear game_data/ (um caso já esperado nos testes). Commit 09dc1c0.
- Criado workflow .github/workflows/baseline.yml para unittest e verificação de arquivos, sem serviços pagos. **Status de execução do workflow não confirmado nesta rodada**.
- Nenhum código proprietário, DLL ou executável de terceiros foi copiado para spideruwp.
- Próxima ação: conferir resultado do workflow e analisar CMakeLists, submódulos e dependências do OldestBen, depois construir um host UWP x64 mínimo sem o jogo.

## Rodada 2 — auditoria CMake e tooling offline (18/11/2026)
- Analisados arquivos reais OldestBen: CMakeLists.txt raiz só constrói XenonRecomp/XenosRecomp; WoSRecomp/CMakeLists.txt é standalone e exige WoSRecompLib; WoSRecompLib/CMakeLists.txt retorna sem target quando ppc/*.cpp não existe. **Um build das ferramentas NÃO é build do jogo.**
- O host OldestBen vincula d3d11/dxgi/dbghelp em Windows e reserva stack de 256 MiB. Necessita portabilidade AppContainer e medição; D3D12/ROV não implementado nessa base.
- Git tree auditada: a222acf1420bff13cfb122bf531200364a5bb6c9; gitlinks XenonRecomp ddd128bcca99fe8bfbb99bea583c972351fa6ace, XenosRecomp 990d03b28a27b50277ee5d8d942e1c5f873869d1, extract-xiso b72e5b60d598ec6df80534cda19cdcd4361aa18c.
- Criados scripts/audit_upstream.py e tests/test_audit_upstream.py, auditoria de pré-requisitos offline e testes de fixtures sintéticas. O script não concede prova de build UWP/gameplay; somente avalia árvore local.
- Ver docs/OLDESTBEN_BUILD_AUDIT.md. Código publicado no GitHub; **testes locais e resultado do GitHub Actions ainda não confirmados**.
- **Próxima ação:** verificar execução do CI, corrigir falhas se existirem; tentar build somente de ferramentas com toolchain pinada em clone descartável; implementar prova host UWP sem código comercial. Nenhum teste Series S realizado.

## Verificação de CI — rodada 2 (18/11/2026)
- GitHub Actions consultado por API: workflow `Repository safety and unit tests` criado, mas execuções anteriores (ex. run 44346915663, commit 6356773) concluíram com `failure`.
- O job `baseline` retornou `steps: null`/lista vazia e `logs_url: null`; download de logs respondeu 404 BlobNotFound. **Não há evidência de que os comandos Python chegaram a executar**. Causa exata ainda não identificada (possível indisponibilidade/limitação do runner ou configuração da conta; não afirmar que seja erro de teste).
- A última execução da rodada (run 44346933236) estava `queued` na consulta. Conferir seu estado antes de alterar testes.
- Link: https://github.com/uaibrain-lab/spideruwp/actions/runs/44346915663

## Rodada 3 — semântica dos gates de auditoria (18/11/2026)
- Corrigido `scripts/audit_upstream.py`: um checkout OldestBen com submódulos e CMake, mas sem `WoSRecompLib/ppc/*.cpp`, agora reporta `tooling_checkout_complete=true` e `source_checkout_complete=false`. `prerequisites_present` no modo OldestBen significa **somente tooling**, não runtime. Campo `license_review_complete=false` impede interpretação de autorização legal automática.
- Teste sintético ampliado para cobrir a distinção e a presença de código guest sem confundir com build comprovado.
- Evidência: commit de alteração publicado no GitHub; **não houve execução local de testes, compilação, execução de jogo ou hardware nesta rodada**. CI permanece sem diagnóstico conclusivo; não marcar G0/G1 como aprovados.
- Próximo: executar `python -m unittest discover -s tests -v` e `python scripts/verify_repo.py` em checkout; obter logs reais do runner e validar host UWP mínimo no Windows com SDK público.

## Rodada 4 — gate conservador e checagem do commit (18/11/2026)
- Inspecionados README, ROADMAP, STATE, SOURCES, CHANGELOG, auditor e testes na branch main; último commit antes da rodada: bd8103529d45ec6a3563167c7e75ba346e3c3eb9.
- Corrigida inferência excessiva: um único arquivo WoSRecompLib/ppc/*.cpp não comprova completude de todo o código recompilado. O auditor agora mantém source_checkout_complete=false para OldestBen até existir manifesto e build reproduzível; guest_source_candidates_detected informa apenas detecção.
- Atualizada fixture sintética para essa semântica. A consulta de runs de workflow associadas ao commit bd81035 retornou lista vazia (endpoint limitado a eventos pull_request), portanto NÃO comprova CI bem-sucedido nem ausência de execuções push.
- Não houve execução local de testes, compilação, nem teste em hardware nesta rodada. G0 continua bloqueado. Próximo: manifestar fontes esperadas, testar ferramentas isoladas e confirmar CI pela interface Actions.

## Rodada 5 — correção de sintaxe e teste contraditório (18/11/2026)
- Revisão direta dos arquivos atuais no GitHub revelou sequências literais `\n` dentro de `scripts/audit_upstream.py` após comentários, produzindo erro de sintaxe Python e impedindo a importação do módulo. Substituídas por quebras de linha reais (commit f018a17).
- `tests/test_audit_upstream.py` ainda exigia `source_checkout_complete=true` para um único `ppc/guest.cpp`, contradizendo o gate conservador da rodada 4. Corrigido para exigir `false` e `guest_source_candidates_detected=true` (commit 2045fad).
- Correções publicadas; **execução real dos testes e CI ainda não confirmada**. Próximo passo: rodar `python -m unittest discover -s tests -v`, `python scripts/verify_repo.py`, inspecionar workflow e reproduzir build das ferramentas em ambiente apropriado. G0 não aprovado; nenhum runtime UWP ou gameplay testado.

## Rodada 6 — semântica conservadora do mirror (18/11/2026)
- Inspecionados novamente README, ROADMAP, STATE, SOURCES, CHANGELOG, auditor, testes e workflow na branch main.
- `scripts/audit_upstream.py` agora distingue `mirror_file_candidates_present` de `source_checkout_complete`. Mesmo que CMake, headers e `generated/default/wos_recomp_init.h` existam, a completude continua `false` sem manifesto, licenças e build reproduzível. O código de saída zero no mirror significa apenas presença de candidatos, não build.
- Atualizado teste sintético para exigir explicitamente `source_checkout_complete=false` com arquivos candidatos presentes.
- Alterações publicadas no GitHub; testes Python/CI, build x64, UWP/D3D12 e hardware **não foram executados nesta rodada**. G0 segue bloqueado.
- Próximo: executar testes em checkout local, conferir logs reais de CI, definir manifesto de completude e verificar fontes/licenças upstream.

## Rodada 7 — caminhos aninhados no preflight (18/11/2026)
- Revisado o código atual do GitHub. O verificador de arquivos bloqueava diretórios sensíveis apenas na raiz: `vendor/game/`, `third_party/generated/` e `src/cache/` podiam escapar à checagem quando os arquivos tinham extensões não bloqueadas.
- Corrigido `scripts/verify_repo.py` para examinar componentes de diretórios em qualquer profundidade, inclusive caminhos Windows normalizados; acrescentados testes para caminhos aninhados e nomes benignos semelhantes.
- Commits 497e7e8 e dda0f1f. **Testes não executados nesta rodada; correção ainda depende de validação do CI.**
- G0 bloqueado; nenhuma prova de build de runtime, D3D12 UWP ou gameplay em hardware. Próximo: executar testes reais e obter logs do CI, auditar licenças e fonte reconstruível.

## Rodada 8 — auditoria de symlinks (18/11/2026)
- Corrigido scripts/audit_upstream.py para recusar symlinks em arquivos e diretórios de pré-requisitos e candidatos PPC, inclusive conteúdo externo ao checkout.
- Testes sintéticos adicionados para CMake e guest.cpp; commits 413e1cd e 0e3811a.
- Publicado no GitHub; testes locais/CI NÃO executados nem comprovados nesta rodada. Sem prova de build, licença ou gameplay.
- Próximo: executar unittest e preflight, investigar CI, auditar licenças/submódulos e provar host UWP x64/D3D12 em hardware.

## Rodada 9 — índice Git e symlinks (18/11/2026)
- Revisados README, ROADMAP, STATE, SOURCES, CHANGELOG, scripts e testes na main.
- Lacuna corrigida: o preflight analisava apenas nomes versionados, sem detectar symlinks (modo Git 120000) com nomes benignos. Agora usa git ls-files --stage -z e rejeita symlinks versionados.
- Parser isolado e testes para modos, nomes com espaços e entradas inválidas. Commits 479629e, d88d829 e ee36425.
- Testes locais e CI NÃO executados/confirmados nesta rodada; próximo: executar testes em checkout e investigar logs de runner. G0 bloqueado, sem build UWP ou teste Xbox.

## Rodada 10 — primeiro componente de runtime compilado (18/11/2026)
- Adicionados runtime/guest_memory.hpp e runtime/guest_memory_test.cpp: memória guest PowerPC big-endian com leituras/escritas 8/16/32/64 bits, cópia de bytes e checagem de limites de endereço de 32 bits.
- **Teste executado de verdade em Linux x64:** g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer guest_memory_test.cpp -o guest_memory_test && ./guest_memory_test; saída GUEST_MEMORY_TEST_OK.
- Isso é um componente de suporte testado, NÃO código recompilado do jogo, NÃO emulação MMU completa e NÃO prova de UWP ou Xbox. Próximo passo: adaptar a interface a uma árvore real de recompilação e executar o entrypoint sem dados comerciais.

## Rodada 11 — zero-copy guest backing (18/11/2026)
- runtime/guest_memory.hpp aceita memória externa emprestada (sem alocar/copiá-la), expõe data() e copy_out(), e usa memmove para cópias sobrepostas. A memória externa deve permanecer viva durante a utilização do adaptador; cópia/movimentação da classe foram desabilitadas para evitar ponteiros internos inválidos.
- runtime/guest_memory_test.cpp valida backing compartilhado, escrita big-endian, leitura externa, cópia sobreposta, limites e ponteiros nulos.
- Teste C++17 executado localmente em Linux x64 com g++ -Wall -Wextra -Werror -fsanitize=address,undefined: GUEST_MEMORY_TEST_OK. A compilação foi feita em cópia local equivalente ao código publicado; CI remoto e UWP não foram validados.
- Bloqueio central permanece: integrar com interface concreta de runtime recompilado e obter fontes completas/licenciadas; nenhuma execução de Web of Shadows.

## Rodada 12 — interface de dispatch de código recompilado (18/11/2026)
- Adicionados runtime/recomp_dispatch.hpp e runtime/recomp_dispatch_test.cpp. Harness C++17 com assinatura de função compatível com ReXGlue (PPCContext&, uint8_t*), tabela guest-address -> função nativa, sentinel e chamada real de função sintética usando backing de GuestMemory.
- A documentação oficial ReXGlue confirma assinatura e mapeamento PPCFuncMappings: https://github.com/rexglue/rexglue-sdk/wiki/Generated-Code-Structure e https://github.com/rexglue/rexglue-sdk/wiki/Kernel-State-%26-Objects.
- Arquivos publicados; execução local/CI deste novo teste NÃO confirmada. Não há código de Web of Shadows no harness nem compatibilidade com o mapeamento de 4 GiB do SDK comprovada.
- Próximo: compilar harness e integrar diretamente ao SDK ReXGlue com fonte legítima, sem duplicar o dispatcher de produção.

## Rodada 13 — instalação atômica do dispatch (19/11/2026)
- Corrigido runtime/recomp_dispatch.hpp: lotes de mapeamento PPC são validados integralmente antes de serem publicados. Endereços duplicados, desalinhados ou funções nulas não deixam tabelas parcialmente registradas.
- Testes de regressão adicionados em runtime/recomp_dispatch_test.cpp para lote com duplicata tardia, função nula, duplicata interna e lote válido seguido de execução.
- Código publicado; **compilação e execução destes testes ainda não verificadas** nesta rodada. Nenhuma fonte guest Web of Shadows, build UWP, D3D12 ou teste Xbox foi demonstrado. Próxima prioridade: executar o teste C++ e integrar dispatcher real do ReXGlue, não expandir harness sintético.

## Rodada 14 — CMake para testes executáveis (19/11/2026)
- Criado CMakeLists.txt raiz com targets C++17 wos_guest_memory_test e wos_recomp_dispatch_test e registro CTest, flags estritas GCC/Clang/MSVC. Commit ec5ab3d.
- Comandos de reprodução: `cmake -S . -B build -DBUILD_TESTING=ON && cmake --build build && ctest --test-dir build --output-on-failure`.
- Esta rodada NÃO executou compilação/CTest; arquivo de build publicado, execução pendente em runner local/CI. Nenhum código do jogo compilado, nem validação UWP/D3D12/Xbox. Próximo: executar CTest e conectar dispatcher real do ReXGlue.

## Rodada 15 — limite de transferência guest (19/11/2026)
- Corrigido overflow potencial em GuestMemory::offset: o cálculo usa `length > size_ - delta` após validar delta, evitando soma com SIZE_MAX que poderia contornar o bounds check.
- Adicionados testes de regressão para copy_in/copy_out com SIZE_MAX. Commits fabae1e e 8281464.
- Teste C++17 reduzido reproduzindo a mesma condição de limite foi compilado e executado em Linux x64 com GCC, -Wall -Wextra -Werror e UBSan: OFFSET_OVERFLOW_TEST_OK. **A suíte integral do repositório e o CTest ainda não foram executados nesta rodada**.
- Próximo passo técnico prioritário: build e integração do dispatcher verdadeiro do ReXGlue com uma base de fonte integral e licenciada; não ampliar indefinidamente harness sintético. Nenhum teste UWP/D3D12/Xbox ou execução do jogo.

## Rodada 16 — sentinela do dispatcher (19/11/2026)
- Corrigido `runtime/recomp_dispatch.hpp`: sentinela PPC `{0,nullptr}` no meio de um lote não descarta silenciosamente entradas posteriores; agora falha sem instalar mapeamentos parciais.
- Regressão adicionada em `runtime/recomp_dispatch_test.cpp`; prova isolada equivalente compilada e executada com GCC C++17, `-Wall -Wextra -Werror -fsanitize=undefined`: `DISPATCH_SENTINEL_TEST_OK`.
- **Não foi executada a suíte CMake/CTest completa**: checkout privado não estava acessível por rede no ambiente de compilação. O teste isolado não prova a integração com ReXGlue.
- Bloqueio principal inalterado: falta fonte integral de Web of Shadows com licença e build reproduzível; sem UWP, D3D12 ou gameplay no Xbox.

## Rodada 17 — correção do teste C++ no repositório (19/11/2026)
- Leitura direta de README, ROADMAP, STATE, SOURCES, CMake e fontes C++ na branch main.
- Identificado defeito concreto em `runtime/recomp_dispatch_test.cpp`: sequências literais `\\n` inseridas no meio do código C++, tornando o teste inválido para compilação. Corrigido em commits 7502a22 e 3ee0747.
- Correção confirmada por nova leitura do arquivo no GitHub, mas compilação CMake/CTest ainda não executada nesta rodada; não declarar testes aprovados.
- G0/G1 permanecem bloqueados: sem fonte integral/licenciada e build reproduzível do runtime Web of Shadows. Sem UWP/D3D12/Series S comprovados.
- Próximo: executar CMake/CTest completo e integrar SDK ReXGlue verdadeiro, evitando ampliar o dispatcher sintético.

## 2026-11-19 — Rodada 18: endereço PPC zero reservado
- `runtime/recomp_dispatch.hpp` rejeita função com endereço guest zero, tanto no registro unitário quanto em lotes atômicos; zero permanece reservado à sentinela `{0,nullptr}`.
- Testes de regressão acrescentados para ambos os caminhos e ausência de publicação parcial.
- Commits 58d9480 e 63b5d03 publicados apenas em spideruwp. Código ainda não compilado nesta rodada; nenhuma prova de runtime ReXGlue real, Web of Shadows, UWP ou Xbox.
- Próxima ação prioritária: executar CMake/CTest integral em checkout com compilador e integrar SDK ReXGlue real; não ampliar o harness sintético sem necessidade.

## Rodada 19 — 2026-11-19: confiabilidade dos testes Release
- CMake agora passa /UNDEBUG (MSVC) ou -UNDEBUG (GCC/Clang) aos executáveis de teste; os dois testes rejeitam compilação com NDEBUG definido. Antes, builds Release desabilitavam todos os assert(), tornando falsos positivos possíveis.
- Commits de código b9b5eb2, 5a74819 e b43dbf3 publicados em spideruwp.
- Clone privado via container falhou por DNS (github.com não resolvido); compilação CMake/CTest integral NÃO executada, nem validada em MSVC. Não confundir publicação com teste aprovado.
- Próxima prioridade: executar CMake/CTest Debug e Release em checkout real; depois integrar ReXGlue real e validar fonte/licença/build. G0/G1 ainda bloqueados; nenhuma prova UWP, D3D12 ou gameplay.

## Rodada 20 — integridade de sentinelas (19/11/2026)
- Corrigido harness de despacho para rejeitar duas sentinelas `{0, nullptr}` no mesmo lote, sem instalar parcialmente as funções anteriores.
- Acrescentado teste de regressão para sentinela duplicada; alteração publicada, mas compilação/CTest **não executados** nesta rodada (clone do GitHub indisponível por DNS no container).
- Pesquisa: mirrors conhecidos continuam sem prova nova de fonte integral licenciada e build reproduzível; nenhuma integração real ReXGlue, UWP x64, D3D12 ou hardware comprovada.
- Próximo trabalho prioritário: obter checkout compilável, executar CMake/CTest Debug+Release, reproduzir build de runtime ReXGlue e testar AppContainer no Xbox com evidências. G0/G1 bloqueados.

## 2026-11-19 — Rodada 21: CI nativo C++17 multiplataforma
- Revisados README, ROADMAP, STATE, SOURCES, CMake, dispatcher, testes e workflow no GitHub.
- Commit 33d18ac adicionou ao GitHub Actions a compilação e execução CTest de ambos os testes C++17 em Linux Debug, Linux Release e Windows Release (MSVC); execução ainda não comprovada por logs. Workflow anterior só executava testes Python e preflight.
- Isso valida apenas primitivas host-only, não ReXGlue real nem Web of Shadows. Nenhuma fonte guest completa, licença integral, build UWP x64, D3D12 ou gameplay em hardware foi comprovado. G0/G1 permanecem bloqueados.
- Próximo: obter resultado e logs reais do CI; corrigir eventuais falhas. Depois compilar ReXGlue verdadeiro com dependências legalmente reutilizáveis, sem duplicar o dispatcher sintético.

## Rodada 22 — prova instrumental D3D12 (19/11/2026)
- Criado `runtime/d3d12_rov_probe.cpp`, que enumera adaptadores DXGI de hardware, cria um device D3D12 e consulta `D3D12_FEATURE_D3D12_OPTIONS.ROVsSupported` usando Windows SDK público. Retorna erro se não houver device/ROV.
- CMake inclui alvo opcional `WOS_BUILD_D3D12_PROBE` (desligado por padrão). Comandos em Windows: `cmake -S . -B build -DWOS_BUILD_D3D12_PROBE=ON`; `cmake --build build --config Release`; `build\\Release\\wos_d3d12_rov_probe.exe` (caminho varia conforme gerador).
- **Ainda não compilado nem executado em Windows ou Xbox**. Probe Win32 não comprova UWP; para gate G3, portar a invocação a um host AppContainer e medir em Series S real.
- CI: consulta de runs associadas ao commit 33d18ac retornou vazia (endpoint filtrado a PRs); run histórico 44346915663 continua com job failure sem steps/logs. Nenhum teste CI foi declarado aprovado.
- Container sem resolução DNS de github.com: `git ls-remote` falhou. G0/G1/G2/G3 não aprovados. Não foram importados assets, SDK proprietário ou binários de terceiros.

## Rodada 23 — tratamento de erro DXGI (19/11/2026)
- Corrigido `runtime/d3d12_rov_probe.cpp`: `EnumAdapters1` agora diferencia fim normal (`DXGI_ERROR_NOT_FOUND`) de outros erros HRESULT, retornando falha explícita `DXGI_ENUM_FAILED` e reiniciando o `ComPtr` antes de cada iteração.
- Commit de código: `97c9184`. A correção evita continuar a enumeração com um erro DXGI não terminal; **a compilação e execução do probe ainda não foram verificadas**.
- Reconsultados metadados GitHub de `lukerb52/WebOfShadowsRecomp`, `OldestBen/WOSRECOMP`, `rexglue/rexglue-sdk`, `kirbystealer/WebOfShadowsTools` e `itzjuan612/WiiCompiled-Xbox-UWP`: repositórios encontrados, sem nova prova de fonte integral licenciada/build reproduzível do jogo.
- Próximo: compilar o probe com SDK público Windows e validar em UWP/AppContainer real; integrar runtime ReXGlue de verdade somente após revisão de fonte/licença. G0–G3 continuam bloqueados.

## Rodada 24 — CI de compilação do probe D3D12 (19/11/2026)
- Revisados README, ROADMAP, STATE, SOURCES, CMake e workflow na branch main.
- Commit `2c23246` acrescentou job Windows `d3d12-probe-build` que configura CMake com `BUILD_TESTING=OFF` e `WOS_BUILD_D3D12_PROBE=ON`, compilando com Windows SDK público. Não executa o probe no runner: GPU/ROV do runner não representam o Xbox.
- **Execução do novo job ainda não confirmada**; publicação do workflow não prova build. Nenhuma medição UWP/AppContainer, ROV ou memória no Series S.
- G0/G1 seguem bloqueados pela falta de fonte guest integral, licença verificável e build real do jogo. Próximo: conferir logs do CI, corrigir compilação se necessário, portar probe para host UWP x64 e validar em hardware.

## Rodada 25 — telemetria DXGI (19/11/2026)
- `runtime/d3d12_rov_probe.cpp` agora registra VendorId, DeviceId, memória de vídeo dedicada/compartilhada e, quando IDXGIAdapter3 permite, orçamento e uso LOCAL via QueryVideoMemoryInfo. Falhas opcionais do orçamento são informadas sem mascarar o gate ROV.
- Commit de implementação `84b3639`. **Compilação Windows e execução do probe ainda não confirmadas**; o orçamento DXGI é dinâmico e específico do processo, não equivale à quota de memória UWP no Series S.
- G0/G1/G2/G3 continuam bloqueados: faltam fonte guest integral licenciada, build ReXGlue reproduzível, host UWP e teste em hardware.
- Próximo: validar build Windows no CI; executar no Xbox UWP real, registrando logs de ROV e memória; integrar runtime verdadeiro sem assets comerciais.

## Rodada 26 — saída de telemetria DXGI (19/11/2026)
- Corrigidas cinco sequências `\\n` literais nas mensagens de diagnóstico de adaptador/orçamento DXGI; agora cada registro termina em quebra de linha real. Commit `fcfc14f`.
- Revisados README, ROADMAP, STATE, SOURCES e CMake na branch principal. A correção foi publicada, mas **não há compilação Windows, logs de CI ou execução no Xbox comprovados nesta rodada**.
- Próximo: obter logs reais do job Windows, testar probe em UWP x64 no Series S e verificar fonte integral/licença/build de ReXGlue e Web of Shadows; G0–G3 permanecem bloqueados.

## Rodada 27 — submissão de comandos D3D12 (19/11/2026)
- Adicionado runtime/d3d12_execution_smoke.cpp: cria device D3D12 de hardware, fila DIRECT, allocator, command list, submete e espera fence com timeout de 10 s.
- CMake oferece WOS_BUILD_D3D12_EXECUTION_SMOKE=ON para build Windows SDK público. Executar em Windows: cmake -S . -B build -DWOS_BUILD_D3D12_EXECUTION_SMOKE=ON && cmake --build build --config Release --target wos_d3d12_execution_smoke.
- Fonte publicada no GitHub; compilação e execução Windows/UWP/Xbox ainda NÃO verificadas. Lista vazia de comandos confirma apenas submissão e sincronização, não renderização.
- Próximo avanço: compilar em MSVC, testar submissão em hardware e evoluir para frame offscreen/host UWP. Prioridade paralela: fonte recompilada real e integração ReXGlue. G0/G1/G2/G3 não promovidos.

## Rodada 28 — transferência GPU real por D3D12 (19/11/2026)
- Código `runtime/d3d12_execution_smoke.cpp` agora registra upload de 256 bytes com padrão determinístico, copia para heap DEFAULT, faz barrier COPY_DEST->COPY_SOURCE, copia ao heap READBACK e confere byte a byte após o fence. Isso é uma operação GPU verificável, não apenas command list vazia.
- CI Windows foi configurado para compilar os dois probes D3D12 (ROV e readback), sem executá-los no runner sem GPU representativa.
- Commits de código: ad7f2f0 e 48200d2. **Build MSVC, execução em GPU, UWP e Xbox NÃO verificados**. Sem renderização, frame, runtime ReXGlue integrado ou gameplay.
- Próximo: confirmar CI por logs reais; executar readback em Windows; criar host AppContainer UWP x64 e testar no Series S. G0/G1 bloqueados por fonte completa/licenças; G2/G3 sem validação.

## Rodada 29 — render target offscreen e validação de pixels (19/11/2026)
- Implementado em runtime/d3d12_execution_smoke.cpp um render target 16x16 RGBA8 no heap DEFAULT, RTV, ClearRenderTargetView vermelho opaco, barreira RENDER_TARGET->COPY_SOURCE, CopyTextureRegion com footprint calculado por GetCopyableFootprints e leitura de todos os pixels no heap READBACK.
- O programa agora requer tanto D3D12_GPU_READBACK_OK (buffer) quanto D3D12_OFFSCREEN_CLEAR_OK (texture). O teste de textura exercita uma operação gráfica real, mas NÃO apresenta frame em tela, nem demonstra runtime do jogo.
- Commit de implementação: 8a8afed. Código publicado; build MSVC/execução em GPU/host UWP/Series S não verificados. O job Windows existente compila o alvo, mas resultado não foi confirmado.
- Próximo: obter logs de compilação, corrigir erros reais, executar no Windows e construir host UWP AppContainer x64; confirmar capacidade ROV/memória no Series S. G0/G1 continuam bloqueados por fonte integral licenciável de Web of Shadows/ReXGlue; G2/G3 não aprovados.

## Rodada 30 — host UWP CoreApplication experimental (19/11/2026)
- Criado uwp/WosProbeApp.cpp: implementação C++/CX de IFrameworkView/IFrameworkViewSource, loop CoreWindow e chamada direta ao teste D3D12 de command queue, buffer readback e render target offscreen. O resultado é sinalizado via OutputDebugStringW.
- Extraído wos_d3d12_execution_smoke() do main desktop, mantendo main como wrapper opcional; em falhas de fence/readback são impressos códigos de device removal.
- Adicionado alvo CMake opt-in WOS_BUILD_UWP_PROBE_HOST, exigindo WindowsStore + MSVC /ZW e SDK público, vinculado a windowsapp/d3d12/dxgi. Comando proposto em Windows com Visual Studio e SDK: cmake -S . -B build-uwp -G "Visual Studio 17 2022" -A x64 -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0 -DWOS_BUILD_UWP_PROBE_HOST=ON -DBUILD_TESTING=OFF; cmake --build build-uwp --config Release --target wos_uwp_probe.
- **NÃO compilado, empacotado, implantado ou executado**. O SDK C++/CX, gerador WindowsStore, manifesto e requisitos de empacotamento precisam ser validados em Windows; possíveis APIs não permitidas em AppContainer permanecem risco. Nem build Windows desktop confirmado. Não marcar G2/G3 concluídos.
- G0/G1 seguem bloqueados: mirrors e OldestBen não fornecem fonte guest integral + licença/build de Web of Shadows comprovados. ReXGlue verdadeiro ainda não integrado. Não confundir smoke host com execução do jogo.
- Próximo: compilar o host UWP com MSVC/SDK público, corrigir erros concretos, gerar pacote assinável e executar em Series S para coletar ROV, orçamento e resultado do readback; priorizar integração real ReXGlue quando houver fonte verificável.

## Rodada 31 — desbloqueio de compilação D3D12 e gate UWP (19/11/2026)
- Inspecionados novamente README, ROADMAP, STATE, SOURCES, CMake, host CoreApplication, smoke D3D12 e workflow na branch main.
- Detectados três defeitos reais de fonte em runtime/d3d12_execution_smoke.cpp: token literal `\\n` após comentário antes da definição da função e duas ocorrências de `\\n` fora de string nas mensagens de mismatch; esses tokens impediam parsing C++/compilação MSVC. Corrigidos no commit 42f08c7.
- Workflow agora possui job `uwp-host-compile` que configura gerador Visual Studio 2022 WindowsStore x64 e compila `wos_uwp_probe` sem executar ou instalar. Commit df573f3.
- Evidência desta rodada: commits de correção e workflow publicados via GitHub; NÃO houve confirmação de conclusão de jobs nem compilação UWP/MSVC, empacotamento, hardware ou gameplay. O job pode revelar novos problemas de toolchain/manifesto.
- G0/G1 bloqueados por fonte integral/licenças do jogo; G2/G3 continuam sem validação. Próximo: obter resultado do job, corrigir erros concretos, criar manifesto de pacote, testar AppContainer no Series S e integrar ReXGlue real somente com fonte legítima verificável.

## Rodada 32 — telemetria D3D12 visível no host UWP (19/11/2026)
- Atualizado `runtime/d3d12_execution_smoke.cpp`: o mesmo dispositivo/adapter usados no teste de GPU agora consultam `D3D12_FEATURE_D3D12_OPTIONS` (ROV) e `IDXGIAdapter3::QueryVideoMemoryInfo` (budget/usage LOCAL). O resultado, erros HRESULT, mismatch e sucesso de readback são espelhados via `OutputDebugStringA`, permitindo observação no debugger AppContainer mesmo sem stdout. `stdout` é opcional.
- Commits de implementação/correção: `5c7e193`, `46f3cdb`, `ff8f8d8`, `f33158a`. Foi corrigida imediatamente a codificação de escapes de C++ introduzida na primeira edição; código final revisado textualmente pela API GitHub.
- **Validação:** publicação no GitHub confirmada; NÃO houve compilação MSVC/UWP, execução em GPU/Series S ou leitura de logs de hardware. DXGI LOCAL não representa quota estática UWP. O teste de GPU ainda não é renderer do jogo. G0–G3 não aprovados.
- **Próximo:** confirmar compilação WindowsStore e compatibilidade `OutputDebugStringA`/DXGI em AppContainer, instalar pacote assinado no Series S, coletar ROV, budget, readback e pixels. ReXGlue/fonte guest integral seguem bloqueios para Web of Shadows.

## Rodada 33 — espera de fence compatível com AppContainer (19/11/2026)
- Releitura de README, STATE, ROADMAP, SOURCES, CMake, workflow e host UWP na main.
- Alterado runtime/d3d12_execution_smoke.cpp para usar WaitForSingleObjectEx com timeout explícito de 10 s em vez de WaitForSingleObject, e acrescentado GetDeviceRemovedReason no diagnóstico de timeout/falha de espera. Commit ed723d0.
- Busca GitHub de WebOfShadowsRecomp, WOSRECOMP, ReXGlue, WebOfShadowsTools e WiiCompiled-Xbox-UWP realizada; busca de nomes não demonstra integridade, licença ou build reproduzível. Nenhuma nova fonte integral comprovada.
- Publicação confirmada; **não** há compilação WindowsStore, logs de CI, execução D3D12 em GPU nem teste Series S confirmados nesta rodada. G0–G3 não promovidos.
- Próximo: obter log real do job WindowsStore, corrigir erro de compilação se existir, empacotar host UWP e executar no Xbox; continuar auditoria de licença e fonte completa do ReXGlue/guest.

## 2026-11-19 — UWP event handle and diagnostic isolation
- `runtime/d3d12_execution_smoke.cpp`: trocado `CreateEventW` por `CreateEventExW` com direitos `EVENT_MODIFY_STATE | SYNCHRONIZE`, visando APIs disponíveis no AppContainer. O caminho UWP deixa de referenciar `stdout`, mantendo `OutputDebugStringA`.
- Commit de código: `2f29193`. Alteração revisada estaticamente; **MSVC WindowsStore, pacote APPX e execução no Series S não foram testados nesta rodada**. Nenhum gate de gameplay avançou.
- Bloqueio prioritário: obter logs reais do build WindowsStore x64 e fonte completa/licenciável de Web of Shadows; arquivos de ISO/XEX do usuário devem permanecer locais e fora do Git.


## Rodada 34 — primeiro XEX real identificado, sem importar o jogo (19/11/2026)
- Arquivo **fornecido pelo usuário nesta conversa**: `default.xex` da cópia de Xbox 360, analisado **localmente** no ambiente temporário, **não** adicionado ao GitHub.
- Formato XEX2 big-endian; 14.528.512 bytes; SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`; Title ID `41560815`; Media ID `638BF87A`; versão/base `00000001`; região `FFFFFFFF`; disco 1/1.
- Entry point `0x82B15E38`, image base `0x82000000`, imagem declarada de 16.777.216 bytes e stack declarada de 327.680 bytes. **A imagem declarada não equivale à RAM total necessária ao jogo.**
- O cabeçalho de formato indica **encryption=1** e **compression=1 (basic)**. Esta rodada **não** descriptografou/descompactou o conteúdo, executou PowerPC nem gerou C++.
- Dependências de imports identificadas sem ler código de jogo: `xboxkrnl.exe` 319 entradas e `xam.xex` 120 entradas, total **439**. Bibliotecas estáticas declaradas: XAUD, XMP, XONLINE, D3D9, D3DX9, XNET, XBOXKRNL, XAPILIB, LIBCPMT, XGRAPHC. Esses nomes não são DLLs Windows automaticamente portáveis; requerem mapeamento real Xbox 360 no runtime.
- Criados `scripts/inspect_xex.py` (somente leitura, metadados e hash; sem extrair código/keys) e `tests/test_inspect_xex.py` (fixtures inteiramente sintéticas). **Executados neste ambiente antes da publicação:** `python -m unittest discover -s tests -p test_inspect_xex.py -v` -> 8 testes OK; `python scripts/inspect_xex.py <caminho-local>/default.xex --expect-media-id 638BF87A --json` -> 439 imports, metadados acima e SHA-256 conferido. A suíte Python e CTest completos, compilação Windows e Xbox não foram executados.
- Para reproduzir localmente, mantenha `default.xex` fora do repositório e rode `python scripts/inspect_xex.py "C:/caminho/privado/default.xex" --expect-media-id 638BF87A --json`; o script rejeita Title ID diferente de `41560815` por padrão.
- **Próximo trabalho realmente desbloqueável:** reproduzir carregamento/análise desta revisão de XEX em XenonRecomp/ReXGlue, fixar configuração de endereços/TOC/imports e demonstrar geração de C++ e build x64 em ambiente local adequado. A fonte integral/licença de upstream, a compatibilidade com o XEX desta mídia e qualquer prova UWP/Series S continuam pendentes. Não publicar executável, memória de jogo, códigos extraídos, chaves ou assets.


## Rodada 35 — UI de controle e file manager inicial (19/11/2026)
- Requisito explícito do usuário: interface como o GoW III UWP para **escolher local do jogo, iniciar e configurar**, e inspiração de **Jadyx Portal / gerenciador de arquivos** para transferências pela LAN.
- Confirmado pela documentação oficial Microsoft: **cenários de FolderPicker não são suportados no Xbox UWP**; implementações que dependem só do seletor padrão falhariam no console. Fontes: https://learn.microsoft.com/en-us/uwp/extension-sdks/uwp-limitations-on-xbox ; https://learn.microsoft.com/en-us/windows/uwp/files/file-access-permissions .
- Inspecionado `JulianDr14/jadyx`: README documenta portal HTTP com IP local e código de pareamento, 5 minutos de validade e limitação de tentativas; fontes inspecionadas `src/jadyx/storage/network_portal.cpp`, `network_portal.h` e `src/jadyx/library/portal_library.cpp` declaram **GPL-3.0-or-later**. Não foi copiado código, conteúdo visual ou dependência do Jadyx para Spider UWP.
- Publicado código experimental próprio `uwp/WosLauncherApp.cpp`: launcher UWP XAML C++/CX com texto e botões para localizar jogo e arquivos, navegação somente no `ApplicationData.Current.LocalFolder`, criação da pasta `WebOfShadows`, escolha persistida por `FutureAccessList`, listagem de arquivos e diagnóstico D3D12 reaproveitando o smoke existente. O botão Iniciar fica **desabilitado** até o código do jogo estar integrado.
- Publicados alvo opt-in `wos_uwp_launcher` (CMake) e job WindowsStore x64 `uwp-launcher-compile` no workflow. **Nenhuma compilação MSVC WindowsStore, empacotamento APPX, execução Series S nem portal HTTP funcional foi comprovado nesta rodada.**
- Portal LAN, upload de 5 GiB por streaming, importação, acesso USB, cópia/movimentação/remoção e lançamento de gameplay continuam **PENDENTES**, não foram simulados ou afirmados implementados.
- Próximos passos: conseguir logs de compilação e erros reais do alvo UWP, fechar empacotamento/manifesto, criar servidor LAN seguro dentro do AppContainer, testar com arquivo sintético e só então conectar a pasta escolhida ao runtime ReXGlue real. Não tocar em gtauwp.


## Rodada 36 — gate de cobertura real de imports (19/11/2026)
- Implementado `scripts/check_import_coverage.py`: compara metadados JSON de imports a um manifesto explícito de ordinais implementados pelo runtime. Não infere suporte a partir de nomes de DLL ou contagens; sem lista de ordinais, a cobertura verificada permanece zero. `tests/test_import_coverage.py` adiciona oito casos sintéticos de cobertura, rejeição de entradas inválidas e códigos de saída. **Testes ainda não executados nesta rodada**; aguardam CI.
- Uso: `python scripts/inspect_xex.py <XEX_LOCAL> --json > metadata.json` e `python scripts/check_import_coverage.py metadata.json bindings.json --json`. Formato do manifesto: `{ "libraries": { "xboxkrnl.exe": { "ordinals": [1, 2] } } }`. O inspector atual fornece somente contagens, portanto este gate corretamente retorna zero até haver extração legítima de ordinais e bindings implementados.
- Não houve integração de ReXGlue, recompilação de código do jogo, build WindowsStore ou execução Xbox. Próximo avanço: gerar ordinais de importação de forma verificável a partir de toolchain legítima e mapear funções concretas do runtime, com testes.

## 2026-11-19 — Agente Files: validação de nomes LAN
- Implementados `uwp/files/safe_filename.h` e `uwp/files/safe_filename_test.cpp`, validador C++17 puro para nomes de arquivo individuais, recusando separadores, traversal, caracteres de controle, nomes de dispositivos Windows, sufixos problemáticos e UTF-16 surrogate. Sem dados de jogos ou dependências pagas.
- CMake registra teste portátil sob BUILD_TESTING; execução sugerida: `cmake -S . -B build-files -DBUILD_TESTING=ON && cmake --build build-files && ctest --test-dir build-files --output-on-failure` (em Windows multi-config usar `-C Debug`). **Testes e compilação não foram executados nesta rodada**; somente código e integração publicados no GitHub.
- Este é um filtro preliminar, NÃO um servidor HTTP nem uma prova de segurança completa. Próximo: verificar diretórios reais e reparse points no momento de abrir, limitar upload e integrar a validação ao handler de escrita; depois implementar streaming/pareamento. Não habilitar início de jogo.

## Rodada 37 — manifesto de importações fail-closed (19/11/2026)
- Endurecido `scripts/check_import_coverage.py`: rejeita nomes duplicados de biblioteca no manifesto ignorando caixa, ordinais implementados duplicados, entradas inválidas mesmo em bibliotecas não utilizadas e ordinais fora de 0..65535. Evita que ordem de chaves JSON altere artificialmente a cobertura reportada.
- Quatro testes sintéticos novos em `tests/test_import_coverage.py`. **Publicados, mas não executados nesta rodada**; CI pendente. Nenhum dado comercial usado.
- Continua sem prova de cobertura real: metadata do XEX ainda não contém ordinais individuais e o manifesto de bindings não está conectado a funções comprovadamente implementadas. Nenhum runtime PPC, gameplay, build UWP ou execução Xbox comprovado.

## Files agent — 19/11/2026: upload range gate
- Added `uwp/files/upload_range.h`: pure C++17 validator for strictly sequential resumable upload chunks, maximum 4 MiB per request, uint64 offsets/totals (>5 GiB), overflow, zero-length, overrun and already-completed uploads. No game data.
- Extended existing filename regression binary to cover chunk cases. Spider UWP also replaces `assert` with always-active `CHECK` so Release/NDEBUG cannot silently bypass tests.
- GitHub commits confirm publication, **not execution**: no CTest or WindowsStore x64 build run in this agent environment. Validation is not yet wired to an HTTP handler; no LAN server, authentication, file I/O, disk quota, reparse-point checks, streaming or Xbox deployment claimed.
- Next: implement authenticated handler + staging file with safe open/append and atomic promotion, wire this validator before writes, execute CTest and hardware tests.

## Rodada 38 — gate de proveniência de metadados (19/11/2026)
- Criado `scripts/verify_import_metadata.py`: confere formato XEX2, Title ID 41560815, Media ID opcional, SHA-256 hexadecimal, nomes únicos de bibliotecas, contagens inteiras e total consistente antes da comparação de cobertura. Não lê nem publica XEX; trabalha apenas sobre JSON local.
- Criados oito testes sintéticos em `tests/test_verify_import_metadata.py`. Código e testes publicados no GitHub, **execução da suíte e build UWP ainda não verificados**.
- Uso: `python scripts/verify_import_metadata.py metadata.json --expect-media-id 638BF87A`. A ferramenta não demonstra que os ordinais estão implementados, nem geração de código PPC, link ou gameplay.
- Próximo passo de impacto: extrair legalmente mapa ordinal completo no ambiente local e compilar runtime guest com símbolos reais, então validar WindowsStore x64 e GPU no Xbox.

## Files agent — 19/11/2026: portable upload session state
- Added a standalone C++17 `upload_session.h` and `upload_session_test.cpp` under the project's own UWP files tree. A state machine binds a validated single filename to a declared 64-bit total (maximum 64 GiB), checks sequential chunk offsets, advances committed bytes **only when the caller explicitly confirms a durable write**, and rejects premature/double finalization, replays and invalid sizes. Existing 4 MiB chunk limit is reused.
- Registered a dedicated CTest executable in CMake. **Executed locally in a Linux C++17 test harness with g++ -std=c++17 -Wall -Wextra -Werror: PASS** (using copies of existing upload_range.h and safe_filename.h). GitHub Actions/WindowsStore x64 compilation and CTest in a checkout are **not verified**.
- This is **NOT** an HTTP portal or filesystem write path. It holds state only in memory; no resume across restarts, authentication, hashing, staging, atomic rename, storage containment, symlink/reparse protection, AppContainer I/O, Xbox packaging or gameplay is claimed. Next: implement a safe staging-file adapter with durable writes and crash recovery, then authenticated LAN transport and Xbox tests.


## Rodada 39 — despachante real de ordinais, sem stubs (20/11/2026)
- Implementado `runtime/import_resolver.h`: registro de ponteiros de funções nativas por par (biblioteca Xbox 360 normalizada, ordinal de 16 bits); resolução por ordinal, rejeição de duplicatas e nomes inválidos, ausência de fallback silencioso, congelamento do registro antes de iniciar o guest e checagem conservadora de cobertura. Isso é **código de runtime**, mas ainda não implementa nenhuma API de xboxkrnl/xam.
- Adicionado `runtime/import_resolver_test.cpp` cobrindo resolução, dispatch, duplicatas, nomes malformados, imports ausentes e imutabilidade; registrado no CMake/CTest como `wos_import_resolver`.
- Commits: `76188cb`, `d73a8ea`, `e622f42`, `26738b7`. **Não foi executada compilação ou CTest nesta rodada**; o teste deve passar em CI antes de ser considerado validado.
- Próxima ação prática: conectar o mapa real de ordinais do XEX fornecido localmente à tabela de implementações verificadas, adicionar adaptadores de ABI PPC para chamadas reais e executar o host WindowsStore x64. Não tratar o registry vazio como compatibilidade nem criar stubs que falsifiquem cobertura. Fonte completa de recompilação, build do jogo e testes no Series S continuam pendentes.


## Agente Files — 20/11/2026
- Protótipo de escrita em staging integrado à sessão de upload em `uwp/files/staging_file.h`, com teste portátil e alvo CTest. Compilação e execução local isolada GCC C++17: `STAGING_FILE_TEST_OK`. Não testado WindowsStore x64, Xbox ou em checkout completo. **Não seguro para expor como servidor LAN** (TOCTOU, ausência de fsync e atomicidade).

## 2026-11-20 — registro atômico de imports
- `runtime/import_resolver.h` agora aceita lotes de bindings por biblioteca/ordinal, valida duplicatas normalizadas, conflitos com bindings existentes, nomes inválidos e ponteiros nulos antes de publicar; falhas não deixam registros parciais. Commit `1fbb538`.
- Regressões adicionadas em `runtime/import_resolver_test.cpp` para lotes inválidos, publicação válida e congelamento. Commit `387b4b9`.
- Código publicado; **compilação CMake/CTest e WindowsStore x64 não executadas nesta rodada**. Ainda faltam bindings reais de xboxkrnl/xam, mapa por ordinal, ABI ReXGlue e código recompilado integral/licenciado. Sem execução de jogo ou hardware.


## Files agent — 20/11/2026: pairing gate portátil (não é servidor LAN)
- Criado `uwp/files/pairing_gate.h` e teste sintético `pairing_gate_test.cpp`; alvo CTest registrado em CMake.
- Estado de pareamento de um cliente: código de uso único, expiração de até 5 minutos, máximo de cinco tentativas, token de sessão de 32 dígitos hexadecimais, comparação sem retorno antecipado por byte, revogação e rejeição de relógio retrocedendo. A autorização de cada requisição é responsabilidade do futuro handler HTTP.
- **Teste efetivamente executado** em cópia local do código: `g++ -std=c++17 -Wall -Wextra -Werror -O2 pairing_gate_test.cpp -o test && ./test` => `PAIRING_GATE_TEST_OK`. Não é checkout completo do GitHub, nem build WindowsStore x64.
- **Segurança:** o construtor apenas valida o FORMATO dos segredos; não gera aleatoriedade nem mede entropia. O adaptador UWP deverá gerar códigos/tokens usando CSPRNG do SO (por exemplo BCryptGenRandom), proteger a entrega do token, limitar requisições por IP/tempo e não registrar segredos. Não expor o servidor HTTP antes disso; LAN HTTP sem TLS não garante sigilo contra observadores da rede.
- Pendentes: listener HTTP, autenticação por requisição, filesystem Windows/UWP com criação exclusiva, prevenção de reparse, SHA-256, persistência/retomada, promoção atômica, UX e validação Xbox. Botão de iniciar jogo continua bloqueado.

## 2026-11-20 — inventário de ordinais ausentes
- `runtime/import_resolver.h` agora expõe `missing_imports`, que retorna pares biblioteca/ordinal não resolvidos, deduplica nomes normalizados e conserva entradas de biblioteca inválida como faltantes. `covers` utiliza esse inventário sem aprovar lista vazia.
- Regressões sintéticas adicionadas em `runtime/import_resolver_test.cpp`; commits `09d00b7`, `4ef0e39`, `bea97f0`. **Não houve compilação/CTest nesta rodada**; verificar no CI/checkout.
- O recurso não cria bindings reais. Ordinais individuais do XEX, fonte completa licenciada, build WindowsStore x64, D3D12 em hardware e gameplay seguem sem comprovação.

## Files agent — 2026-11-20: bounded HTTP upload header preflight
- Added `uwp/files/http_upload_preflight.h` and synthetic regression test; exact PUT /upload HTTP/1.1, max 8192-byte header, explicit Content-Length/offset/total, duplicate detection, uint64 overflow rejection, and existing 4 MiB sequential chunk gate. Rejects Transfer-Encoding, unknown headers and ambiguous framing. CTest target registered.
- A similar strict-parser prototype was compiled and executed with Linux GCC C++17 (-Wall -Wextra -Werror), yielding HTTP_UPLOAD_HEADERS_TEST_OK. **The exact committed implementation and its CTest target have not yet been executed**; WindowsStore x64 and Series S untested.
- Not an HTTP server: no socket listener, authentication, request-body consumption, SHA-256, durable staging or AppContainer path containment. Do not expose to untrusted LAN traffic until these layers exist. Launch remains disabled until game runtime integration.

## 2026-11-20 — HTTP framing hardening
- `http_upload_preflight.h`: rejects premature blank lines with trailing injected headers; requires one Host header and rejects duplicate Host, Authorization and Connection headers. Tests added in `http_upload_preflight_test.cpp`.
- Published only to spideruwp (6ff6008, 166d5b1). **Not compiled or executed in this run**; no HTTP listener, authenticated transport, UWP build, or Xbox gameplay demonstrated.

## Files agent — 20/11/2026: fail-closed upload promotion gate
- Added `src/uwp/files/upload_commit_gate.h` and regression test to both projects independently; CMake/CTest target added. Policy rejects zero total, incomplete byte count, missing/mismatched SHA-256 evidence, missing durable flush and unverified destination before promotion. Includes >5 GiB and UINT64_MAX synthetic cases.
- Executed standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test locally: `UPLOAD_COMMIT_GATE_OK`. **Not** a full repository checkout/CTest, WindowsStore build or Xbox test.
- This is a pure policy gate, **not** a SHA-256 implementation, filesystem adapter, atomic rename, HTTP listener or proof of verified evidence. Do not trust booleans supplied by clients; only the server-side trusted storage/hash adapter may populate them. Next: integrate SHA-256 + durable Windows/UWP handles, reparse-safe containment and atomic promotion, then LAN listener.

## 2026-11-20 — import coverage regression
- `ImportResolver::missing_imports` now deduplicates repeated invalid library/ordinal keys as well as valid normalized keys; invalid entries still remain missing and never count as coverage.
- Regression added for repeated `bad/path` import. Commits `7c98bc0`, `837650d`.
- Source updated via GitHub; CMake/CTest and UWP/Series S hardware **not executed in this run**. No new evidence of complete licensed guest source or reproducible Web of Shadows build; G0/G1 remain blocked.


## Files — 2026-11-20: SHA-256 incremental portátil
- Adicionados `src/uwp/files/sha256_stream.h` e `sha256_stream_test.cpp`, C++17 sem dependências; processamento em blocos de 64 bytes, sem armazenar o arquivo em memória. Recusa ponteiro nulo com comprimento positivo, overflow do comprimento SHA-256 em bits e reutilização após `finish`.
- Teste **executado localmente** em Linux com GCC: `g++ -std=c++17 -O2 -Wall -Wextra -Werror sha256_stream_test.cpp -o sha256_test && ./sha256_test` => `SHA256_STREAM_TEST_OK`. Vetores oficiais: vazio, abc em dois chunks e 1 milhão de letras a. O teste local foi feito antes da publicação usando o mesmo conteúdo-fonte, mas não é CTest do checkout GitHub.
- CMake/CTest registrado. **Pendente**: CTest integral, MSVC/WindowsStore x64, integração a arquivo de staging real, hash esperado confiável, persistência de retomada, fsync/FlushFileBuffers, reparse-safe rename, HTTP autenticado e validação no Series S. O hash isolado não autoriza promover uploads nem habilitar gameplay.

## 2026-11-20 — Manifest-gated import freeze (runtime)
- Added `ImportResolver::freeze_if_complete(required)` to reject empty, missing, invalid or already-frozen import manifests before locking the registry; preserved existing `freeze()` API for compatibility.
- Added regression assertions for failed and successful freeze. Commits `09e97f4` and `4c25b65` (spideruwp only).
- **Tests not executed**: private repository clone unavailable in container (DNS); GitHub commits are not evidence of build success. The caller must supply a genuinely complete independently verified XEX import manifest; this API does not establish its completeness.
- Next: run CMake/CTest Debug and Release on a real checkout, audit source/licensing and ReXGlue ABI, then prove WindowsStore x64/D3D12 on hardware. No gameplay or Xbox runtime validation.

## Files agent — 2026-11-20: staged-file SHA-256 verification
- Added `src/uwp/files/verify_staged_file.h` and a synthetic regression test. A closed staging file is read in bounded 64 KiB chunks, hashed server-side with the existing incremental SHA-256, and compared against a supplied expected digest and exact uint64 byte count. Missing, truncated, oversized and mismatched files fail closed. CMake/CTest target registered.
- GitHub source publication confirmed; **CTest, MSVC/WindowsStore x64 and Xbox execution NOT performed in this round**. The test source has not been executed yet.
- The expected digest must come from an authenticated trusted transfer manifest, not untrusted claims. This verifier does not secure path opening, prevent reparse-point races, guarantee durable writes, perform atomic rename or provide HTTP. Never expose it as a secure LAN upload path without a Windows handle-based adapter.
- Next: execute full checkout CTest, use handle-based WindowsStore storage with exclusive creation/reparse checks and FlushFileBuffers, then integrate trusted digest verification with the promotion gate.

## 2026-11-20 — manifesto de imports sem duplicatas
- `ImportResolver::freeze_if_complete` agora rejeita ordinais repetidos após normalização de caixa, inclusive quando todos os ordinais estão implementados. O estado permanece mutável em caso de falha.
- Regressão adicionada em `runtime/import_resolver_test.cpp`. Commits `6d3bc822` e `02585f4e`.
- **Teste não executado nesta rodada**: alteração confirmada pelo GitHub, mas não há log de CMake/CTest ou compilação WindowsStore x64. A integridade e completude do manifesto real de Web of Shadows continuam sem prova; G0–G4 bloqueados.

## Files agent — 2026-11-20: sequential upload offset guard
- Added `src/uwp/files/upload_offset_guard.h` and `tests/upload_offset_guard_test.cpp`: bounded 4 MiB sequential chunks, rejects offset mismatch, invalid sizes, overflow and writes beyond declared total; covers synthetic 6 GiB upload.
- Standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test passed: `UPLOAD_OFFSET_GUARD_OK`. This was a reconstructed local source test, not repository CTest or WindowsStore x64.
- This guard is **not** an HTTP server or a storage lock: production must serialize writes, derive persisted offset from trusted disk metadata, and verify authenticated session, SHA-256, durable flush, reparse-safe containment and atomic promotion before enabling LAN uploads.
- Next: run integrated CTest, implement handle-based Windows/UWP staging and authenticated listener. No Xbox gameplay evidence.

## 2026-11-20 — Testes Release com verificação ativa
- `tests/upload_offset_guard_test.cpp`: substituídos `assert` por checagens executáveis em Release (`NDEBUG`), evitando falsos positivos quando CTest roda com otimizações.
- `CMakeLists.txt`: flags `/UNDEBUG` e `-UNDEBUG` no alvo import resolver (defesa adicional; este teste já usa `check`).
- Commits `c625e3a`, `f1e5c68`; mudanças exclusivamente em spideruwp. **Compilação/CTest ainda não executados nesta rodada**; nenhuma prova de UWP, D3D12 no Series S ou gameplay.
- Próximo: executar CTest Debug/Release em checkout íntegro; priorizar fontes guest completas e build WindowsStore x64 reproduzível.

## Frontend/files — 2026-11-20: strict upload path lexical gate
- Added `src/uwp/files/upload_path_guard.h` and `tests/test_upload_path_guard.cpp`: ASCII relative paths only; rejects dot segments, reserved Windows devices, controls, separators and overlong segments.
- Registered `upload_path_guard` in CTest. Standalone reconstructed GCC C++17 -O2 -Wall -Wextra -Werror test: `UPLOAD_PATH_GUARD_OK`. Full checkout CTest, WindowsStore x64 and Xbox NOT tested.
- Lexical filtering is NOT sufficient against symlink/reparse races. HTTP not integrated. Next: handle-based AppContainer containment, authenticated streaming staging and verified atomic promotion. Start Game remains disabled pending runtime integration.

## 2026-11-20 — D3D12 multi-adapter probe
- O probe host D3D12 agora percorre adaptadores de hardware para priorizar um com ROV, preservando o primeiro device válido para diagnóstico se nenhum suportar ROV (commits 57930a6, 2613203).
- Código publicado, **não compilado ou executado** nesta rodada. Não é evidência de suporte WindowsStore x64 nem Series S.
- G0/G1 seguem bloqueados por ausência de fonte guest integral licenciada e build reproduzível. Próximo: compilar probe com SDK público, validar seleção multi-GPU, depois medir no console.


## Files agent — 2026-11-20: Windows handle-backed staging prototype
- Added `src/uwp/files/windows_durable_stage.h`: `CreateFile2(CREATE_NEW)` with exclusive sharing, direct handle write, offset/size checks and `FlushFileBuffers` before advancing the committed byte count. It rejects a reparse-point/directory target after opening.
- **Published only, not compiled or executed** with MSVC/WindowsStore x64 or on Xbox. No CMake target yet; header is not wired to the HTTP endpoint.
- **Not safe for untrusted LAN input**: caller must supply a trusted app-owned absolute staging path; parent-directory reparse races, authenticated sessions, restart recovery, SHA-256 promotion and atomic rename remain unimplemented. A partial write or flush failure requires abandoning/quarantining the staging file; never retry as if unchanged. Never use this as proof of a working portal or game runtime.
- Next: WindowsStore compilation smoke, handle-based containment of each parent, failure-injection tests, persistent offset recovery, authenticated upload handler and trusted hash/promotion.

## 2026-11-20 — D3D12 execution smoke adapter selection
- `runtime/d3d12_execution_smoke.cpp` now searches hardware adapters for ROV support before falling back to the first D3D12-capable adapter; GPU submission and memory-budget reporting use the selected adapter. Commit `5e6ca0d`.
- Source-level change only: no MSVC/WindowsStore build, CTest, GPU execution, or Series S evidence in this round. Missing rebuildable licensed game source remains the main gate.

## Files — 2026-11-20: fail-closed durable staging
- `src/uwp/files/windows_durable_stage.h` now permanently poisons the session after an OS file-size, seek, write or flush failure, closes its handle, and rejects further writes/finalization; one object cannot be reopened after a successful create. This prevents blindly retrying after a partial write or failed durable flush.
- Source change published through GitHub; **no MSVC/WindowsStore build, CTest, failure-injection execution or Xbox validation performed**. Invalid input alone does not poison an otherwise healthy session.
- This does **not** remove the partial staging file, guarantee parent-directory containment, implement authenticated HTTP, recover across process restart or provide atomic promotion. The owner must quarantine/delete failed staging objects; never expose to untrusted LAN yet.
- Next: WindowsStore compilation and injected partial-write/flush-failure tests, handle-based parent containment, trusted SHA-256 verification and atomic promotion.

## 2026-11-20 — DXGI headroom diagnóstico
- `runtime/d3d12_rov_probe.cpp` agora informa headroom saturado em zero e indicador de orçamento excedido, evitando underflow quando CurrentUsage > Budget (commit `7c6c36f`).
- Alteração publicada, **sem compilação MSVC/WindowsStore nem execução em GPU/Xbox** nesta rodada. Orçamento DXGI é dinâmico e não equivale à cota UWP do console. G0/G1 e gameplay continuam não comprovados.


### Frontend/files — 2026-11-20: exact-length durable staging close
- `src/uwp/files/windows_durable_stage.h`: `flush_and_close(expected_total)` now rejects incomplete transfers, re-reads the persisted file length from the Windows handle, flushes and checks `CloseHandle` before reporting completion. `expected_total` must come from an authenticated server-side manifest. A length mismatch remains appendable; an I/O failure poisons the stage.
- Code published via GitHub; **no MSVC/WindowsStore x64 build, CTest or Xbox test performed in this round**. Existing callers must migrate from zero-argument `flush_and_close()` before enabling the adapter.
- This is NOT verified promotion: SHA-256, parent-directory reparse-safe containment, atomic rename, authenticated HTTP listener, cleanup and recovery remain blocked. Do not enable Play without actual game runtime integration.


## Files — 2026-11-20: verificação SHA-256 real no handle de staging
- Adicionados `verify_open_stage.h`, seu teste de arquivo temporário, `windows_durable_stage_test.cpp` e `windows_stage_compile.cpp`. `DurableStage::verify_and_close` lê o mesmo handle exclusivo, verifica hash/tamanho, força flush e fecha, sem reabrir caminho para calcular o hash. `verified_for_promotion()` não é marcado por `flush_and_close` legado.
- Alvos CMake para teste portátil e teste nativo Windows; unidade de compilação WindowsStore conectada aos hosts UWP existentes. **Não** há pacote, execução WindowsStore nem hardware testado.
- **Testes realizados nesta rodada:** no ambiente Linux isolado, GCC C++17 e CTest Debug 1/1, Release 1/1, ASan/UBSan `VERIFY_OPEN_STAGE_TEST_OK`. Casos: digest correto, alterado, incompleto, bytes extras, tamanho zero, erros de leitura, read overrun, tamanho declarado de 6 GiB sem alocação correspondente, leitura real de 200 KiB em blocos 4093 bytes. Os testes do código Windows foram apenas publicados; compilação com MSVC/Windows SDK não realizada.
- Limitações: sem listener HTTP autenticado, pasta ancestral protegida por handles, verificação de identidade antes da promoção, rename atômico nem retomada persistente. `verified_for_promotion()` é apenas evidência de tamanho/hash no estágio atual, NÃO uma autorização independente para mover conteúdo para o jogo. Sem gameplay.

## 20/11/2026 — limite superior da memória guest
- Adicionadas regressões de endereço final `0xffffffff` com backing externo e rejeição de leitura/cópia que atravessa o limite de 32 bits (commit `8b45a9c`).
- Alteração publicada; **não foi executada compilação/CTest nesta rodada**. Sem evidência nova de fonte integral/licenciada, build do jogo, UWP x64, D3D12 ou teste no Series S. G0–G5 permanecem não aprovados.
- Próximo: executar CMake/CTest em checkout completo e obter build real de ReXGlue com código guest integral antes de alegar runtime do jogo.

## Files agent — 2026-11-20: gerenciador, pré-validação de ações
- `src/uwp/files/file_action_gate.h` e teste C++17 isolado: recusa caminhos relativos com traversal, separadores Windows, caracteres perigosos, destino existente, movimentação de pasta para seu descendente e exclusão/movimentação sem confirmação; CTest registrado.
- Fixture equivalente executada em Linux com GCC `-std=c++17 -Wall -Wextra -Werror -O2`: `FILE_ACTION_GATE_OK`. Código publicado no GitHub; **CTest do checkout, MSVC/WindowsStore e Xbox não executados**.
- Política somente lexical; ainda não cobre nomes reservados Windows, Unicode normalizado, symlinks/reparse, TOCTOU ou I/O. **Não conectar diretamente a input LAN**. Próximo: substituir validação lexical por resolução segura sob handles de pasta autorizados e ligar à interface de controle. Iniciar jogo continua desabilitado.

## 2026-11-20 — tradução de endereço PPC sem cópia
- `GuestMemory::translate(addr, length)` agora expõe ponteiro para backing já existente, com overload const e verificação de limites antes da aritmética. Commits `00d5514` e `2d52693` adicionam regressões de alias, overflow, one-past-end vazio e endereço `0xffffffff`.
- **Código publicado, testes novos não compilados/executados nesta rodada:** clone privado indisponível no container (DNS de github.com). Não afirmar CTest aprovado.
- O ponteiro é emprestado; não há MMU, proteção de páginas, sincronização de threads nem integração com dispatcher real. Próximo: CMake/CTest Debug+Release e MSVC, depois conexão com memória efetiva do ReXGlue e build do jogo reconstruível/licenciado.
- G0–G5 não aprovados; nenhuma execução UWP/D3D12/Series S ou gameplay demonstrada.

## Rodada 20/11 — caminho de recompilação do XEX
- Adicionado scripts/recompile_local.ps1: preflight SHA-256 para a mídia anteriormente identificada e invocação opt-in do XenonRecomp; nenhuma mídia é incluída no Git.
- Atenção: script não gera automaticamente configuração WoS, jump tables ou binário jogável. XenonAnalyse, XenonRecomp, ppc_context.h e TOML completo devem ser fornecidos pelo operador. Parâmetro OutputDir é apenas proteção básica; revisar caminhos TOML antes da execução.
- Sem arquivo default.xex acessível nesta sessão; NÃO houve execução do recompiler, compilação de C++ gerado ou teste UWP/Xbox. Próximo: análise e codegen reais com mídia local e toolchain verificada.


### Files agent — 2026-11-20: Windows filename collision hardening
- Updated `src/uwp/files/file_action_gate.h` to reject reserved Windows device basenames (CON/PRN/AUX/NUL/COM1-9/LPT1-9, including extensions) and case-insensitive source/destination aliases or directory self-descendants. Regression cases added in `file_action_gate_test.cpp`.
- Executed reconstructed local equivalent on Linux: `g++ -std=c++17 -Wall -Wextra -Werror -O2 file_action_gate_test.cpp -o test && ./test` => `FILE_ACTION_GATE_OK`. **Exact GitHub commit not built**, nor WindowsStore x64/Series S tested.
- This remains a lexical gate, not an AppContainer-safe filesystem implementation: Unicode/case-folding, reparse points, TOCTOU, handle confinement and safe rename still require Windows/UWP integration. No game boot enabled.

## 2026-11-20 — XEX real recuperado; correção de pipeline
- Biblioteca materializada em container privado: default.xex 14.528.512 bytes; SHA-256 3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c; XEX2, PE data offset 0x3000, entry 0x82B15E38, image base 0x82000000. Não enviar payload ao Git.
- Commit 2efab52 corrige scripts/recompile_local.ps1: executa XenonAnalyse de verdade antes do XenonRecomp, resolve paths [main] e bloqueia output dentro do repo. Código ainda NÃO executado em PowerShell; nenhum C++ gerado nesta rodada.
- Ambiente Linux disponível tem git/cmake/g++, mas não XenonAnalyse/XenonRecomp e DNS GitHub indisponível no shell; GitHub connector permite editar fonte, mas não baixar/compilar toda a toolchain automaticamente. Próximo gate: compilar upstream em Windows/Clang e rodar o pipeline local contra o XEX verificado.


## Files agent — 2026-11-20: upload quota accounting
- Added portable `src/uwp/files/upload_quota.h` and `upload_quota_test.cpp` for uint64 total reservation/release, >5 GiB, zero/overflow and capacity-change rejection. CTest target registered.
- Standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror` test passed (`UPLOAD_QUOTA_OK`); **not** a full checkout/CTest, MSVC WindowsStore or Xbox run.
- This is a single-threaded accounting primitive, not real disk-space probing or quota enforcement. HTTP handlers must synchronize it, reserve before opening staging, release on cancel/failure, reconcile disk usage after restart and subtract a free-space safety margin. No LAN server or runtime integration claimed.

## 2026-11-20 — proteção de versão do XEX durante análise
- Verificado localmente o XEX privado da Biblioteca: SHA-256 3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c, Title ID 41560815, Media ID 638BF87A.
- Commit 602a926: `scripts/recompile_local.ps1` detecta `patch_file_path`/`patched_file_path` e impede análise de jump tables do XEX base quando o recompiler usaria uma imagem corrigida por XEXP. Falha explicitamente se a imagem corrigida ainda não foi produzida.
- Verificação estática de código; PowerShell, XenonAnalyse, XenonRecomp, C++ gerado e UWP **não executados**. Falta toolchain Clang 18+ com submódulos, config WoS completa e eventual imagem XEX corrigida.


## Files agent — 2026-11-20: scoped upload quota lease
- Added `src/uwp/files/upload_quota_lease.h` and `upload_quota_lease_test.cpp` plus CTest registration. Move-only RAII reservation releases quota on scope exit, cancellation/reset and move-assignment, preventing leaks in ordinary error paths; synthetic 6 GiB reservation covered.
- Compiled and ran equivalent standalone C++17 source with Linux GCC `-O2 -Wall -Wextra -Werror`: `UPLOAD_QUOTA_LEASE_OK`. Not a checkout-wide CTest, WindowsStore x64 build, or Xbox test.
- Caller must serialize access and ensure quota outlives leases. Not integrated into HTTP/storage; no actual disk-space measurement, persistent crash recovery, LAN service, or game execution. Next: safe handle-based staging and trusted disk budget accounting.

## 2026-11-20 — correção de bloqueio XEXP e validação da toolchain
- SHA-256 da cópia privada `/default.xex` conferido no container: `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`. Não publicado.
- Corrigida expressão regular PowerShell que buscava `patch_file_path` com `\\s` literal, deixando de reconhecer XEXP. O gate agora usa `\s` corretamente e rejeita `patched_file_path` isolado. Commits `680d44d` e `c75be82`.
- Verificado upstream hedge-dev/XenonRecomp: README confirma XenonAnalyse XEX→TOML, XenonRecomp TOML+ppc_context.h→C++, dependência de runtime e Clang 18+. OldestBen/WOSRECOMP relata 33 switch sites com fluxo incorreto e ausência de renderização real.
- Ambiente observado: Clang 17, sem pwsh, sem XenonAnalyse/XenonRecomp; git remoto via terminal falha DNS. PowerShell, análise e codegen NÃO executados; correção revisada estaticamente. Próximo gate: toolchain Clang 18+ e ferramentas executáveis, config específica e correção de fluxo dos switches.


## Files agent — 2026-11-20: concurrent reservation budget
- Added `src/uwp/files/concurrent_upload_budget.h` and independent regression `concurrent_upload_budget_test.cpp`. Mutex serializes capacity/reservation updates; move-only leases release reservations on scope exit; shared ownership prevents use-after-free when the budget owner is destroyed before a lease. 64-bit synthetic 6 GiB and UINT64_MAX boundaries, capacity shrink and 12-thread contention are covered in test source.
- Registered CMake/CTest target with Threads::Threads. **Source and CMake published to GitHub; test execution, integrated CTest, WindowsStore x64 build and Xbox validation NOT performed in this run.** This is per-process accounting only, not actual filesystem free-space enforcement or crash recovery.
- Next: trusted free-space probing with reserve margin; wire reservation to durable staging, cancellation and HTTP sessions; reconcile persisted staged files on startup. Keep Start Game disabled until real game runtime.

### 2026-11-20 16:24 BRT — XEXP bootstrap
- `scripts/recompile_local.ps1` agora invoca XenonRecomp uma vez para produzir `patched_file_path` quando XEXP existe e arquivo patched ainda não existe; só depois executa XenonAnalyse na imagem patched e faz a recompilação definitiva. A invocação preliminar pode retornar erro de codegen, mas deve criar patched XEX; saída não é contada como codegen concluído. Commit `e5d981c`.
- Revisão upstream: README hedge-dev/XenonRecomp declara criação automática de patched_file_path; mirror lukerb52/WebOfShadowsRecomp tree/main não contém fonte C++ gerada nem CMakeLists na árvore consultada; não confundir `bin/wos_recomp.exe` com fonte.
- SHA256 do XEX privado revalidado localmente: `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`, Title ID `41560815`, Media ID `638BF87A`. Ferramentas XenonAnalyse/Recomp ainda ausentes; sem codegen real ou teste PowerShell. O script é não validado no Windows.


## Files agent — 2026-11-20: trusted disk free-space policy
- Added `src/uwp/files/disk_budget_policy.h` and `disk_budget_policy_test.cpp`; registered dedicated CTest target. Computes a conservative new-upload capacity from trusted volume free bytes, minimum reserve and percentage reserve with overflow-safe uint64 arithmetic. Existing staging is already reflected in free bytes and is not double-counted.
- **Executed standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror`: `DISK_BUDGET_POLICY_OK`.** This was a local source-equivalent test, NOT checkout-wide CTest, WindowsStore x64 or Xbox execution.
- Not integrated with a real UWP free-space API, active leases or HTTP handlers. Must query actual free bytes immediately before reservation and reconcile staged files on restart; concurrent writes and other apps can still consume space. No gameplay enabled.

## 20/11/2026 — checagem de mídia e consistência XEXP
- SHA-256 do XEX privado verificado novamente em container: 3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c (14.528.512 bytes; XEX2). Nenhum payload versionado.
- Commit 3686c65: scripts/recompile_local.ps1 agora bloqueia imagem patched_file_path mais antiga que o XEX ou XEXP de origem; evita analisar uma imagem de atualização obsoleta.
- Limite: verificação por timestamp é necessária, mas não suficiente para provar identidade do patch; PowerShell não disponível para teste nesta rodada. XenonAnalyse/XenonRecomp não estão instalados; sem C++ gerado, build de runtime ou boot de jogo.
- Próxima prioridade: obter toolchain Clang 18+ e XenonRecomp/XenonAnalyse reproduzíveis; analisar imagem PPC real e validar codegen, sem mexer no frontend.


### Files agent — 20/11/2026
Consulta de espaço físico por `std::filesystem::space` adicionada com política de margem, teste isolado GCC C++17 aprovado. CTest integrado e WindowsStore/Xbox pendentes. Nenhuma operação LAN ou gameplay habilitada.

## Rodada 20/11 — verificação de saída real
- Commit 8a5ab10: scripts/recompile_local.ps1 agora registra tamanho/mtime dos C++ existentes antes da execução final do XenonRecomp e exige pelo menos um arquivo novo/modificado; evita falso positivo de codegen sobre saída antiga.
- Conferidos upstream hedge-dev/XenonRecomp README, XenonAnalyse/main.cpp e XenonRecomp/main.cpp: assinaturas de CLI [XEX, TOML] e [TOML, PPC header] correspondem ao script. O upstream afirma expressamente que não fornece runtime.
- Ambiente Linux: clang++/cmake/git presentes, pwsh ausente; git ls-remote falhou por DNS. XEX local já materializado, mas não foi executado codegen nem compilação. A alteração PowerShell permanece não testada em Windows.


## Files agent — 20/11/2026: admissão integrada de upload
- Implementados `src/uwp/files/upload_admission.h` e teste independente `upload_admission_test.cpp`, com alvo CTest. A admissão consulta o volume de staging autorizado a cada solicitação, aplica margem de segurança e contabiliza leases concorrentes; falha fechada quando o probe falha ou a capacidade cai abaixo das reservas existentes.
- Publicação no GitHub confirmada. **Novo teste ainda não executado em checkout**, nem compilado com WindowsStore x64 ou Xbox. Executar CTest antes de habilitar funcionalidade.
- Limites importantes: snapshots do filesystem não reservam blocos físicos; leases representam bytes pendentes, sem rastreamento do que já foi efetivamente gravado; processos externos, writes concorrentes, crash recovery, symlinks ancestrais e contenção por handles continuam não resolvidos. Não expor o Portal LAN.
- Próximo: integrar quota a escrita durável real e rastrear bytes pendentes/gravados, reconciliar staging após crash e validar APIs AppContainer. Iniciar jogo continua desabilitado.


## 20/11/2026 — validação de tabela de saltos (f86ebb2)
- `scripts/recompile_local.ps1` agora rejeita tabela de saltos vazia ou não atualizada por XenonAnalyse e mantém XEXP privado fora do Git, evitando falso positivo de análise e vazamento acidental.
- XEX original revalidado localmente: 14.528.512 bytes, XEX2, Title ID `41560815`, Media ID `638BF87A`, SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`.
- Limitação: sem PowerShell nem binários XenonAnalyse/XenonRecomp neste ambiente; script alterado não foi executado em Windows; nenhum C++ do jogo gerado/compilado ou boot comprovado.
- Próximo gate: obter toolchain open source compilada e imagem PPC utilizável, executar análise+codegen em host apropriado e compilar C++ gerado fora do Git.


## Files agent — 2026-11-20: durable progress quota release
- Added `ConcurrentUploadBudget::Lease::release_written(uint64_t)` to both independent projects. Only a trusted storage adapter may call it after a successful durable flush; it atomically decreases the lease and aggregate outstanding quota, so subsequent free-volume snapshots do not double-count bytes already on disk. Zero, excessive and post-reset calls fail without mutation.
- Added `src/uwp/files/upload_durable_progress_test.cpp` and CMake/CTest target. Standalone equivalent GCC C++17 `-O2 -Wall -Wextra -Werror -pthread` test passed locally (`PROGRESS_LEASE_OK`). **Committed test target not executed in checkout; WindowsStore x64 and Xbox not tested.**
- Remaining: connect the method to trusted Windows/UWP durable staging (FlushFileBuffers), enforce handle-based reparse-safe containment, cross-process accounting, recovery and HTTP authenticated session. Never treat client-reported offsets as durable evidence. Portal LAN and Start Game remain disabled.

## Files agent — 2026-11-20: durable upload progress accounting
- Added `src/uwp/files/durable_upload_progress.h` and `tests/durable_upload_progress_test.cpp`; registered CTest. A move-only quota lease now tracks a sequential durable-byte offset, rejects out-of-order/zero/overflow acknowledgments and releases pending reservation only when the trusted caller explicitly acknowledges durable storage. Synthetic regression covers 6 GiB, cancellation and invalid leases.
- **Code published; test execution not verified in this run.** This component cannot verify that a caller really flushed data. Do not connect directly to untrusted HTTP input. Still missing Windows AppContainer handle-based durable writes, authenticated LAN server, restart reconciliation, atomic promotion, WindowsStore x64 build and Series S testing. Gameplay remains disabled.


## Files agent — 2026-11-20: recovery reconciliation
- Published `src/uwp/files/upload_recovery_policy.h` and `tests/upload_recovery_policy_test.cpp`, CTest registration. Fail-closed decision for mismatched manifest durable offset vs trusted staging size, missing authentication/handle verification and invalid totals; >5 GiB synthetic fixture. Tests not executed in this round.
- Next: secure Windows/UWP handle-based staging, authenticated persistent manifests, recovery cleanup, CTest and Xbox validation. No LAN listener/gameplay enabled.

## Frontend/files — 2026-11-20: single-use LAN pairing gate
- Added `src/uwp/files/lan_pairing_gate.h` and `tests/lan_pairing_gate_test.cpp`; registered CTest target. A mutex serializes attempts; pairing expires at a caller-provided monotonic deadline, revokes after bounded failed attempts, and accepts a valid 256-bit token only once. Token comparison checks all bytes; the caller must generate the token using a platform CSPRNG and never log it.
- Published to GitHub; **the exact test has NOT been compiled or executed in this round**. No WindowsStore x64, Xbox or HTTP listener test. This is an isolated pairing policy, not an authenticated HTTP server. The caller must enforce per-IP throttling, session authorization, secure monotonic time, and no untrusted input paths before exposing LAN endpoints.
- Next: compile/execute full CTest, integrate platform CSPRNG and a revocable HTTP session with request size/time limits, then handle-safe staging and SHA-256 promotion. Game start remains disabled.


### Files agent — 2026-11-20: LAN pairing hardening
- `lan_pairing_gate.h`: reject all-zero secret, pairing lifetime above 300000 ms, and authentication timestamps earlier than issuance; fail closed and revoke on clock rollback. Regression cases added in `tests/lan_pairing_gate_test.cpp`.
- GitHub source commits published; tests **not executed in this round**. No claim of WindowsStore x64 build, Xbox deployment, secure random generation, HTTP listener or gameplay. Next: OS CSPRNG integration and authenticated request/session layer.


### Files agent — 2026-11-21: revocable LAN session gate
- Added `src/uwp/files/lan_session_gate.h` and `tests/lan_session_gate_test.cpp`: in-memory single-token authorization with 1-hour maximum TTL, monotonic-time rollback rejection, constant-work token comparison, expiry and explicit revocation. No secrets or game assets committed.
- Code published but the exact test was **not executed** in this run. No HTTP listener, CSPRNG integration, UWP build or Xbox hardware validation. Do not expose a LAN endpoint yet; game launch remains disabled.
- Next: register test in CMake, execute CTest, integrate OS CSPRNG and enforce per-request authentication in an actual AppContainer listener.

## Files update — 2026-11-21
- Added independent LAN token codec with CNG-backed 256-bit generation on Windows, strict hex parsing and regression test registration. No WindowsStore build or Xbox validation yet. No HTTP listener; do not expose portal or enable game launch.


## 2026-11-21 — FRONTEND/FILES: primeiro fluxo integrado de gerenciador Xbox
- Código: `uwp/WosLauncherApp.cpp` (commit `199470b`); CMake: `f568756`.
- O shell XAML existente agora permite criar subpastas dentro de ApplicationData.LocalFolder, navegar de volta e renomear/excluir itens enumerados por StorageFolder com ContentDialog de confirmação. Nomes novos passam por validação UTF-8 estrita e file_action_gate.h; nenhuma rota absoluta fornecida pelo cliente é usada.
- Teste EXECUTADO nesta rodada: reprodução local fiel de `file_action_gate.h` e `file_action_gate_test.cpp` com GCC 14.2 Linux, `-std=c++17 -O2 -Wall -Wextra -Werror`, resultado `FILE_ACTION_GATE_OK`. **Não foi CTest executado a partir do checkout GitHub**, nem compilação do novo código XAML.
- **Sem prova de compilação ou execução WindowsStore x64, pacote APPX ou hardware Xbox.** Portal LAN desabilitado; Iniciar jogo desabilitado; nenhuma operação de jogo, runtime, shader, PPC ou D3D12 modificada. As ações têm efeito apenas quando o launcher for compilado/instalado e recebem objetos StorageFolder/IStorageItem do armazenamento próprio do AppContainer.
- Próximos passos: Compilar o launcher /ZW em WindowsStore x64, testar foco e ContentDialog com controle no Series S, adicionar copiar/mover, gerenciamento de espaço e portal LAN somente após proteção segura contra reparse points.


### 2026-11-21 — Layout APPX separado para launcher (FRONTEND/FILES)
- O launcher Xbox XAML tem agora um **layout APPX unsigned próprio**, gerado no build opt-in `-DWOS_BUILD_UWP_LAUNCHER=ON`, independente do host gráfico e com identidade `SpiderUWP.FileLauncher`. Manifesto `uwp/LauncherAppxManifest.xml`, assets PNG geométricos sem conteúdo de jogo e verificador `scripts/verify_launcher_layout.py` (commit de CMake `d6332a7`).
- O verificador falha fechado para conteúdo não permitido, symlinks, executável PE não AMD64, identidade/EntryPoint incorretos, PNGs inválidos e arquivos inesperados. O alvo CTest `spideruwp_launcher_layout_synthetic` utiliza PE x64 sintético e casos negativos (commit de teste corrigido `314da4f`). **Teste publicado, ainda não executado em checkout autenticado.**
- Teste executado nesta rodada: duas reproduções locais Linux do `file_action_gate_test.cpp` de cada projeto, GCC C++17 com `-O2 -Wall -Wextra -Werror`: `FILE_ACTION_GATE_OK`. Não prova compilação C++/CX, binário WindowsStore, assinatura APPX ou instalação no Xbox Series S.
- **Bloqueios:** revisar no Windows/MSVC o AppxManifest e o EntryPoint, compilar/empacotar com SDK público, provar foco/controle e StorageFolder no Series S; somente depois conectar operações seguras de copiar/mover e transferência HTTP LAN. Não habilitar o jogo nem confundir probe D3D12 com gameplay. O layout é unsigned; não há APPX instalável assinado nem Portal LAN ativo.


### 2026-11-21 — Gerenciador local: copiar/mover por capacidades StorageFile
- Implementação `uwp/WosLauncherApp.cpp` em commit `f5c82d127`: selecionar um `StorageFile` enumerado pelo AppContainer, navegar até outra pasta da própria árvore local, copiar com `CopyAsync` ou mover com `MoveAsync` após confirmação em `ContentDialog`. Ambos usam `NameCollisionOption::FailIfExists`; arquivos não são sobrescritos. A origem não é fornecida como string por HTTP.
- Operações condicionadas ao launcher opt-in `-DWOS_BUILD_UWP_LAUNCHER=ON`, **sem execução comprovada no WindowsStore x64/Xbox**. Não existem barra de progresso granular, pausa/cancelamento, hash, resume >5 GiB ou isolamento seguro contra reparse points ancestrais; não usar como Portal LAN e não aceitar caminhos remotos. A validação do SDK e do console é o próximo gate.
- As ações são restritas a objetos `StorageFolder`/`StorageFile` obtidos por navegação pela pasta privada do app; o botão Iniciar jogo e o Portal LAN permanecem desabilitados.


## Frontend/files — 2026-11-21: reserva de espaço para staging
- Adicionados `src/uwp/files/staging_space_gate.h` e `staging_space_gate_test.cpp`: política de admissão de uploads baseada em espaço livre, reservas simultâneas, quota, uso e margem de segurança; aritmética por subtração evita overflow de uint64, incluindo arquivos maiores que 5 GiB.
- Código publicado; **compilação, CTest do checkout, WindowsStore x64 e Series S não verificados nesta rodada**. O teste fonte é uma regressão sintética ainda pendente de execução.
- O futuro servidor deve obter dados confiáveis do sistema de arquivos, reservar espaço atomicamente sob lock entre sessões e atualizar reservas em cancelamento/recuperação; este gate isolado não aloca disco, não faz autenticação, não implementa listener nem garante ausência de corridas.
- Próximo: ligar ao adaptador de staging com reservas sincronizadas, compilar em WindowsStore e executar testes de falha/concorrência. Botão Iniciar jogo permanece bloqueado.


## Frontend/files — 2026-11-21: orçamento de transferências em andamento
- `src/uwp/files/inflight_budget.h` implementa contabilidade sincronizada por identificador, rejeitando duplicatas, excesso de limite e liberações repetidas; teste concorrente sintético `inflight_budget_test.cpp` registrado no CTest.
- Publicado no GitHub, mas **não compilado nem executado nesta rodada**. É limite de bytes em andamento dentro de um processo, NÃO reserva física de disco, staging persistente, servidor HTTP, proteção de caminhos ou garantia de segurança em reinício. Integração com adaptador real e validação MSVC/WindowsStore x64/Series S continuam pendentes. Iniciar jogo permanece desabilitado.

## Verificação técnica de 21/11/2026 — XEX retail/basic
- `default.xex` rematerializado da Biblioteca e SHA-256 conferido localmente: `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c` (14.528.512 bytes). Metadados anteriores: Title ID `41560815`, Media ID `638BF87A`; não houve nova extração de código.
- **Bloqueio de extração separado reavaliado:** código-fonte `hedge-dev/XenonRecomp/XenonUtils/xex.cpp` contém rotina de descriptografia `XEX_ENCRYPTION_NORMAL` (AES-CBC) e expansão `XEX_COMPRESSION_BASIC`, exatamente as categorias indicadas pelo cabeçalho desta mídia. Portanto o upstream tem caminho de leitura interno para essa combinação; não é obrigatório exigir um `xextool` externo antes de testar XenonAnalyse. Compatibilidade efetiva desta mídia permanece NÃO TESTADA.
- `git ls-remote` ao upstream falhou por DNS no ambiente Linux; `XenonAnalyse` e `XenonRecomp` ausentes. Nenhum C++ guest gerado, nenhum build/link ou teste Xbox. Próximo passo é obter fontes/dependências do upstream, compilar XenonUtils/Analyse/Recomp e executar análise/codegen privados com logs, sem publicar bytes do jogo.


## Frontend/files — 2026-11-21: synchronized staging admission
- Added `src/uwp/files/upload_reservations.h` and `tests/upload_reservations_test.cpp`, plus CTest registration. Atomic in-process admission combines trusted free-space/quota snapshot with per-session reservations under one mutex. Covers duplicate IDs, limits, release and 16-thread contention.
- **Published, not compiled or run in this round.** No WindowsStore x64, Xbox, LAN listener or gameplay validation. Snapshots must be server-derived and refreshed; this is not a durable disk reservation or a protection against other processes/writers, restarts, reparse points or TOCTOU. Keep LAN and Start Game disabled.


## Files agent — 2026-11-21: durable quota reconciliation
- `UploadReservations::confirm_durable(id, bytes)` now atomically reduces the reserved *remaining* bytes only after a trusted storage adapter reports durable progress. Zero, unknown IDs, over-acknowledgement and reuse of a completed-but-not-released ID fail closed. Explicit `release(id)` is still required after completion/cancellation.
- Extended `tests/upload_reservations_test.cpp` with boundary and duplicate cases. Code and tests published via GitHub API; **no CMake/CTest or WindowsStore x64 execution verified in this round**.
- Still an in-process accounting primitive, **not** physical disk reservation, crash recovery, HTTP listener, SHA-256 verification or Xbox validation. Next: wire into real UWP durable staging writes, refresh volume snapshots and test concurrent cancellation/restarts. Launch game remains disabled.


## Files agent — 2026-11-21: synchronized cancellation / remaining quota
- `src/uwp/files/upload_reservations.h` now provides `remaining_for` (read under mutex) and `cancel` (atomic release and outstanding-byte report). `tests/upload_reservations_test.cpp` covers completed-but-active IDs, unknown IDs, cancellation idempotence and quota release.
- GitHub publication verified; **new tests not executed** in this run. These methods manage only in-memory accounting: the storage adapter must independently cancel writes, close handles, remove staging safely and reconcile trusted disk snapshots; neither method proves durable recovery after restart. No LAN server or WindowsStore x64/Xbox validation. Start Game remains disabled.

## Files — 2026-11-21: plano de recuperação fail-closed
- `src/uwp/files/recovery_plan.h` e teste sintético: rejeitam metadados não autenticados, arquivos fora do diretório autorizado, handles não exclusivos, tamanhos inconsistentes e tails não confirmados. Só permitem retomar offsets duráveis exatos; upload completo requer verificação de hash antes da promoção. Teste isolado GCC C++17 `-Wall -Wextra -Werror -O2`: `RECOVERY_PLAN_TEST_OK`. CMake/CTest registrado, mas suíte integrada, MSVC WindowsStore e Xbox não executados. Ainda não há leitura de metadados persistentes, truncamento seguro ou integração com servidor LAN; não habilitar portal ou jogo.

### Files agent — 2026-11-21
Publicado validador portátil de cabeçalho HTTP Content-Range para upload retomável, incluindo offsets de 64 bits (>5 GiB), corpo máximo de 4 MiB, rejeição de overflow e ranges inconsistentes. Teste **isolado** GCC C++17 + ASan/UBSan passou (`CONTENT_RANGE_TEST_OK`); CTest do repositório, WindowsStore x64 e Xbox **não executados**. Parser ainda não ligado ao servidor HTTP ou disco. Não habilitar Portal LAN nem Iniciar jogo.


## Files agent — 2026-11-21: HTTP framing gate
- `src/uwp/files/http_request_limits.h` rejects missing/invalid/overflow Content-Length, duplicate Content-Length, Transfer-Encoding conflicts, zero-size bodies and chunks exceeding 4 MiB. `http_request_limits_test.cpp` adds boundary regressions.
- Isolated C++17 GCC test executed with `-Wall -Wextra -Werror -O2 -fsanitize=address,undefined`: `HTTP_REQUEST_LIMITS_TEST_OK`. No integrated CTest, WindowsStore x64, Xbox or HTTP listener tested.
- Security boundary remains incomplete: HTTP header parser must detect duplicates and Transfer-Encoding before calling the gate; request-body streaming, authenticated session, durable staging, SHA-256 and atomic promotion are not connected. Portal LAN stays disabled; Start Game stays disabled.


### Files/frontend — 2026-11-21: composed upload chunk preflight
- Added `src/uwp/files/upload_chunk_gate.h` and `upload_chunk_gate_test.cpp`, combining the existing strict Content-Length framing gate with the HTTP Content-Range parser and sequential durable offset check. Rejects transfer encoding, duplicate length, inconsistent range/total, oversized chunks and uint64 overflow; accepts synthetic >5 GiB totals without allocating data. The output remains unchanged on failure.
- Registered `wos_upload_chunk_gate` in CMake/CTest. Source and test committed through GitHub; **compilation/CTest not executed in this round**. No claim of WindowsStore x64, Xbox validation, HTTP listener, durable file writes or gameplay.
- Next: wire this pure preflight behind authenticated LAN request handling, then implement Windows/UWP staging with exclusive handles, flush, SHA-256, reparse checks, atomic promotion and recovery. Keep Start Game disabled until real game runtime integration.


## Files — 2026-11-21: bounded chunk pump
- Added `src/uwp/files/upload_chunk_pump.h` and synthetic regression; registered `wos_upload_chunk_pump` CTest target. Pump caps per-read buffer at 64 KiB, validates 4 MiB chunk ceiling and 64-bit range, rejects short reads and failed durable-write callbacks. Caller owns authentication, serialization, disk handles, durability and progress persistence.
- **Publication only:** no compiler/CTest/WindowsStore x64/Xbox execution verified this round. No HTTP listener or LAN upload enabled. Next: integrate with trusted storage adapter and authenticated transport; verify CTest and durable disk semantics before exposure.

## 21/11/2026 — verificação privada de metadados XEX2
- Adicionado `scripts/inspect_xex_metadata.py` e fixture sintética `tests/test_inspect_xex_metadata.py`; parser lê somente cabeçalho, SHA-256, Title ID e Media ID, sem extrair código.
- Mídia da Biblioteca rematerializada e conferida localmente: 14.528.512 bytes, SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`, Title ID `41560815`, Media ID `638BF87A`, 15 cabeçalhos opcionais.
- Validação independente da lógica do parser executada no container; suíte nova ainda não executada no checkout. Git HTTPS para github.com continua falhando por DNS. XenonAnalyse/XenonRecomp não compilados; nenhum C++ de jogo gerado ou compilado; nenhuma prova UWP/Xbox. Próximo gate: obter toolchain íntegra, executar análise/codegen privados e compilar saída.


## Files agent — 2026-11-21: cancelamento cooperativo do pump
- `src/uwp/files/upload_chunk_pump.h`: callback opcional de cancelamento verificado antes de cada leitura e antes de cada gravação; novo resultado `PumpResult::cancelled`. A assinatura anterior permanece compatível.
- `upload_chunk_pump_test.cpp`: regressões para cancelamento antes do I/O, entre blocos e entre leitura/gravação; CMake já registra o teste existente.
- **Código e testes publicados, execução ainda não comprovada nesta rodada.** Não há listener LAN nem integração de cancelamento ao socket/arquivo; em falhas/cancelamento o adaptador futuro deve truncar/descartar o chunk parcial antes de permitir retomada, pois o pump não desfaz gravações.
- Próximo: adaptador de staging UWP com handles exclusivos, flush durável, rollback e cancelamento coordenado; depois handler HTTP autenticado e validação WindowsStore x64/Series S.

## Files agent — 2026-11-21: atomic chunk transaction contract
- Added `src/uwp/files/upload_chunk_transaction.h` and regression test: accepts only the expected durable offset, pumps at most 4 MiB with 64 KiB memory, publishes progress only after complete success, and invokes rollback on read/write/cancel failures. A failed rollback is explicitly quarantined via `rollback_failed`; callers must not resume.
- CMake/CTest target: `wos_upload_chunk_transaction`. Publication is not evidence of compilation; WindowsStore x64, AppContainer, actual storage truncation/fsync, authenticated HTTP and Series S remain unverified.
- Next: implement an AppContainer StorageFile adapter with verified truncate + flush semantics and test interruption/restart; keep LAN listener and Start Game disabled until their independent gates pass.

## 2026-11-21 — XEX header bounds gate
- `inspect_xex_metadata.py` now rejects execution-info pointers overlapping the optional-header directory; synthetic offsets 24, 28 and 31 rejected in isolated local Python check (`OVERLAP_REGRESSION_OK`). Original private XEX inspected successfully with SHA-256 3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c, Title ID 41560815, Media ID 638BF87A. New repository unittest published but not executed as full checkout suite.
- Git HTTPS upstream checkout remains blocked by DNS in container. No XenonAnalyse/XenonRecomp build, PPC C++ codegen, UWP runtime, or hardware boot achieved. Do not publish XEX or generated game code.

## Files agent — 2026-11-21: Windows HANDLE staging adapter
- Added `src/uwp/files/win_staging_handle.h` and Windows-only smoke test. Borrowed, exclusively owned Windows file HANDLE: verify regular/non-reparse file, exact EOF, bounded append, FlushFileBuffers, durable truncate rollback. No user-controlled path is opened by this adapter.
- Windows-only CMake/CTest smoke is registered; **not compiled or run**. No WindowsStore x64 or Series S proof. This is a storage primitive, not a complete upload handler.
- Next: AppContainer-authorized root opening with no reparse traversal, lifetime ownership/locking, HTTP session integration, SHA-256 and crash-safe promotion. Launch remains disabled.

## Files — 2026-11-21: staging transaction bridge
- Added `src/uwp/files/staging_transaction_bridge.h` and `staging_transaction_bridge_test.cpp` to connect the bounded upload transaction to an exclusive durable staging handle; refuses mismatched file size, rolls back failed writes, and distinguishes rollback failure requiring quarantine.
- Isolated Linux GCC C++17 mock test passed (`STAGING_TRANSACTION_BRIDGE_TEST_OK`) using a locally reconstructed transaction dependency; **the exact GitHub checkout, CTest, MSVC WindowsStore x64 and Xbox have not been tested**. Test source is not yet registered in CMake.
- Next: register CTest, validate with real WindowsStore handles, secure root containment and exclusive ownership, persist offsets, then authenticated HTTP handler. Portal LAN and game launch remain disabled.

### 2026-11-21 — CTest bridge registration (frontend/files)
- Registered `wos_staging_transaction_bridge` in root CMake with C++17 and strict warnings, using the existing `src/uwp/files/staging_transaction_bridge_test.cpp` and in-memory fake storage.
- Commit 4768e713; **registration only**: no CMake configure/build/CTest run verified in this round, no WindowsStore x64 or Xbox validation. No HTTP listener or game runtime enabled.
- Next: execute the real checkout CMake/CTest target, then integrate the bridge with authorized staging handles and durable metadata before LAN exposure.

## Files agent — 2026-11-21: post-write staging size invariant
- `staging_transaction_bridge.h` now re-reads staging size after a reported successful chunk and rejects mismatches or failed size queries; attempts durable rollback and never advertises the new offset on mismatch.
- Extended `staging_transaction_bridge_test.cpp` with simulated false size acknowledgement and rollback failure. **Tests not executed in this round**; WindowsStore x64 and Xbox unverified.
- Remaining: authenticated HTTP listener, real AppContainer path containment, durable metadata recovery, SHA-256 verification and atomic promotion. Portal unavailable; launch remains disabled.

## Files agent — 2026-11-21: rollback verification hardening
- `staging_transaction_bridge.h` now reads back staging size after any reported successful rollback, both after a failed chunk and after a post-write size mismatch. A storage adapter falsely reporting truncation success returns `rollback_failed` instead of permitting resume.
- `staging_transaction_bridge_test.cpp` adds regression cases for a lying rollback adapter on both failure paths. Tests are committed but **not executed** in this round; no WindowsStore x64 or Xbox verification.
- Next: run real checkout CTest and Windows handle tests; quarantine failed transactions, implement authenticated HTTP transport and durable recovery. Portal LAN and game launch remain disabled.

## Files — 2026-11-21: trusted quarantine marker recovery gate
- `src/uwp/files/upload_recovery_policy.h`: recovery now rejects an already-quarantined upload even if the persisted offset and staging size match. Optional parameter defaults to false for existing callers; the future persistent recovery coordinator MUST supply the trusted marker state and must not rely on that default.
- Added `src/uwp/files/upload_recovery_policy_test.cpp` and a dedicated CTest target. Local Linux GCC C++17 -Wall -Wextra -Werror -O2 test with reconstructed equivalent source: `UPLOAD_RECOVERY_QUARANTINE_OK`. The published checkout CTest, WindowsStore x64 and Series S have NOT been executed.
- Remaining blocker: persist and authenticate the quarantine marker atomically, wire it into actual restart recovery, implement safe AppContainer storage/HTTP authentication; no LAN server or gameplay enabled.

## Files — 2026-11-21: Windows persistent quarantine marker (experimental)
- Added `src/uwp/files/windows_quarantine_marker.h`: exclusive `CreateFile2(CREATE_NEW)` writes a one-byte server-side quarantine marker and flushes via `FlushFileBuffers`; read distinguishes absent/present/error, checks size and rejects reparse marker handles. Only explicit absence permits recovery. Paths MUST originate from a validated private AppContainer staging directory, never HTTP input; ancestor reparse checks and concurrency serialization are still missing.
- Added `tests/windows_quarantine_marker_test.cpp`, registered as Windows-only CTest target. **Not compiled or executed with Windows SDK, MSVC, WindowsStore x64 or Series S**. No HTTP listener or end-to-end upload integration. On marker write failure the caller MUST block recovery, not silently resume. `Iniciar jogo` remains disabled until real runtime integration.
- Next: connect rollback failure to marker creation, validate trusted staging directory handles, test Windows UWP API availability and crash/restart recovery, then authenticated HTTP integration.

## Files agent — 2026-11-21: quarantine transaction integration
- Added `src/uwp/files/quarantined_staging_write.h` and regression test, registered with CTest. Rejects uploads if quarantine marker is present or unreadable; on rollback failure invokes marker persistence and never publishes progress. The marker adapter is injected, not yet wired to Windows marker or HTTP.
- GitHub publication is verified; integrated checkout CTest, MSVC WindowsStore x64 and Xbox execution are **not verified**. Failures to persist quarantine require the caller to abort the session and prevent recovery; no automatic recovery is implemented.
- Next: connect trusted per-session marker path to `windows_quarantine_marker.h`, serialize writes, verify storage directory containment, and test crash/restart before enabling LAN.


## Files agent — 2026-11-21: Windows quarantine transaction adapter
- Added `src/uwp/files/windows_quarantined_staging_bridge.h`: Windows-only wiring of trusted persistent marker read/create to existing quarantined transactional staging writer; fails closed on empty marker path and on marker read errors. No game runtime changes.
- Source published via GitHub; **not compiled or run with Windows SDK, CTest, or Xbox**. Still requires trusted path construction, directory/reparse validation, exclusive handle ownership, and a real HTTP handler. No LAN endpoint enabled; launch stays disabled.


## Files agent — 2026-11-21: quarantine marker handle consistency
- `src/uwp/files/windows_quarantine_marker.h` now opens the marker once and checks attributes and exact size on the opened handle before reading `Q`, eliminating the earlier path-attributes-then-open TOCTOU window. The read handle does not share delete/write; missing parent, sharing and permission failures reject recovery. Change committed independently for spideruwp.
- **No MSVC/WindowsStore x64 compile, CTest or Xbox hardware execution in this round.** Parent path containment, concurrency serialization and authenticated LAN transport remain required. Launcher start stays disabled until genuine game runtime integration.


## Files — 2026-11-22: verificação do marcador recém-criado
- `src/uwp/files/windows_quarantine_marker.h`: criação exclusiva agora solicita handle de leitura e gravação; após `FlushFileBuffers`, valida atributos (não diretório/reparse), tamanho exato de 1 byte e conteúdo `Q` pelo **mesmo handle**, antes de informar sucesso. Marcador parcial/inválido permanece bloqueando recuperação.
- Commit de código: d78fb0ae36ead52dbae209daa3ae2f021ca7a363. Verificação de publicação via GitHub; **nenhuma compilação/CTest/MSVC/Series S executada nesta rodada**.
- Limites: ancestrais ainda exigem validação contra reparse points, serialização por sessão, abertura segura dentro do AppContainer e integração HTTP. Não há Portal LAN funcional nem gameplay.


## Files agent — 2026-11-22: final-component reparse hardening
- Updated Windows quarantine marker read to open the final reparse entry itself (FILE_FLAG_OPEN_REPARSE_POINT), preventing a symlink to a valid 'Q' file from being accepted through implicit traversal. Existing handle-based attribute and one-byte validation remains in place.
- GitHub source change published; **not compiled or executed** in this run. Ancestor reparse containment, trusted AppContainer root, concurrency, WindowsStore x64 and Xbox tests remain pending. No HTTP server or gameplay is claimed.


## Files agent — 2026-11-22: Windows quarantine regression expansion
- Expanded `tests/windows_quarantine_marker_test.cpp` to reject modified marker bytes, oversized markers, directories, and (where Windows permits creating them) symbolic links to valid markers. Existing valid-marker and idempotent-create checks retained.
- Windows-only CTest target already registered; **no Windows/MSVC or Xbox execution performed**. These are regression cases, not proof of pass. Parent-directory reparse validation and race-free containment remain open; LAN listener and gameplay still unavailable.
- Next: run Windows CTest, fix any portability errors, and implement handle-based trusted-root containment before exposing file writes to LAN clients.


## Files agent — 2026-11-22: quarantine ancestor preflight
- `src/uwp/files/windows_quarantine_marker.h` now rejects marker reads/writes if any existing ancestor under a drive-rooted path cannot be opened as a real directory or is a reparse point. The check fails closed on access errors; the marker itself continues to be checked by handle.
- This is **not atomic directory containment**: ancestors can still be replaced between checks and opens. Before enabling untrusted LAN requests, use an AppContainer-owned private root, per-upload serialization, and handle-relative containment or equivalent guarantees.
- GitHub source updated; **no MSVC/WindowsStore x64 build, CTest, or Xbox execution in this run**. The portal and game launch remain disabled. Next: add Windows junction/symlink ancestor regressions, compile in WindowsStore, then connect authenticated HTTP storage.


### Files agent — 2026-11-22: ancestor regression coverage
- Extended `tests/windows_quarantine_marker_test.cpp` with missing-parent fail-closed checks and conditional directory-symlink ancestor checks for read and persist. Test scenarios added, **not executed** (Windows/MSVC/CTest/Xbox unavailable here). Symlink case runs only if Windows permits link creation.
- Security gate remains blocked: parent preflight is not atomic handle-relative containment; do not expose LAN writes to untrusted clients. Next: Windows CTest and durable handle-bound containment, then authenticated HTTP transport. Game start remains disabled.


### Files agent — 2026-11-22: lexical quarantine path gate
- Added `quarantine_path_lexically_safe` and enforced it in `quarantine_parent_preflight`: rejects dot/dot-dot components, empty segments, trailing dots/spaces, ADS colons, invalid Win32 characters, and non-drive-absolute paths before marker reads/creation.
- Extended `tests/windows_quarantine_marker_test.cpp` with rejection cases; **tests added, not executed** (no Windows/MSVC/Series S build in this run). GitHub commits are publication evidence only.
- Still **not safe to expose to untrusted LAN uploads**: no atomic handle-relative directory containment, AppContainer-backed end-to-end transfer or Xbox verification. Next: Windows CTest, handle-relative containment, authenticated streaming server. Launch-game remains disabled.

## 2026-11-22 — Files: relative path gate
- Novo `relative_path_gate.h` + teste sintético `relative_path_gate_test.cpp`: valida componentes UTF-16 de caminhos relativos, limite de 16 níveis/2048 unidades, sem acesso ao filesystem. Publicado no GitHub; teste GCC C++17 executado com stub simplificado de `safe_filename.h` (`RELATIVE_PATH_GATE_TEST_OK`), portanto **não valida o header exato do repositório**, CTest ou UWP. Não está conectado ao portal LAN; falta contenção por handles e integração real. Iniciar jogo permanece bloqueado.

## Frontend/files — 2026-11-22: Win32 device aliases
- Hardened `safe_filename.h` against `CONIN$`, `CONOUT$`, and the Windows-reserved superscript COM/LPT digits ¹, ², ³, including names with extensions. The relative-path gate inherits this protection through `validate_name`.
- Added `tests/win32_device_alias_test.cpp` and registered `win32_device_alias` in CTest. Source and CMake integration published; **CTest, WindowsStore x64 and Xbox Series S not executed in this run**.
- Next: run the repository's real CTest build on a supported host, validate WindowsStore SDK compatibility, and implement handle-based containment for untrusted LAN paths. Lexical checks alone do not authorize network uploads; Portal LAN remains unavailable and Start Game disabled pending the respective runtime.

## Files — 2026-11-22: proteção contra nomes bidirecionais falsificados
- `safe_filename.h` agora recusa controles Unicode de direção (U+061C, U+200E/U+200F, U+202A–U+202E, U+2066–U+2069) antes de nomes serem exibidos/aceitos na interface e no futuro Portal LAN; `tests/win32_device_alias_test.cpp` cobre rejeição e nome comum permitido. O teste já está registrado no CTest existente.
- Código e teste publicados no GitHub, mas **nenhuma compilação nem execução CTest nesta rodada**; não há evidência WindowsStore x64/Series S. Filtro lexical não substitui contenção por handles, proteção de reparse points nem autenticação HTTP. Portal LAN não operacional; Iniciar jogo desabilitado até runtime real.


## Files agent — 2026-11-22: canonical HTTP path boundary
- Added `http_path_gate.h` and `http_path_gate_test.cpp` in the repository's own files module. Strict ASCII-only canonical relative URL path gate rejects percent encoding (including double encoding), query/fragment, backslash, non-ASCII and traversal before any filesystem access. The validated output is cleared on rejection.
- Source and regression cases committed independently. **No compiler, CTest, WindowsStore x64 or Xbox execution verified in this run.** This is not a live HTTP handler, authorization, or handle-based containment. Do not expose LAN uploads until these are integrated and tested.

## 2026-11-22 — XEXP bootstrap validation (runtime/recompilation)
- `scripts/recompile_local.ps1` now rejects a bootstrap patch output that is not freshly written, is shorter than four bytes, or lacks the XEX2 signature before passing it to XenonAnalyse. Commit `050f592607effe897ab99dfad8abcd23c38fa2e1`.
- Private Library XEX rematerialized and SHA-256 verified (`3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`). Direct Git HTTPS to XenonRecomp still fails DNS; PowerShell unavailable in Linux container, so the script change is **not execution-tested**. No XenonAnalyse, generated PPC C++, linked game, UWP build or Xbox boot proven.
- Next: acquire open toolchain via a working environment, run real XEX patch/analysis/codegen privately, compile resulting C++ without publishing game bytes. No change to frontend or gtauwp.


## 2026-11-22 — Integração futura com launcher universal
- Criado `integration/game_manifest.v1.json`, manifesto específico deste jogo para catálogo independente do runtime. A entrada mantém `launch_enabled=false` e importação desabilitada até validação real da mídia e integração de runtime UWP.
- A arquitetura desejada passou a ser **launcher universal separado**, com biblioteca, gerenciador de arquivos, Portal LAN e catálogo de compatibilidade compartilhados. Este repositório mantém somente dados/adaptadores específicos do jogo; evitar ampliar a UI duplicada daqui em diante.
- Atualização do catálogo pode ser por dados assinados/verificados; atualização do pacote UWP não deve ser anunciada como automática até comprovar uma API de instalação autorizada no Xbox Developer Mode.
- Evidência: manifesto publicado no GitHub; **nenhum build, CTest, instalação, gameplay ou teste no console executado nesta rodada**. Próximo: contrato de integração versionado, testes de schema e launcher central quando houver repositório próprio autorizado.


## 2026-12-20 — toolchain XenonRecomp compilada e pipeline ponta a ponta (sintético)
- **Primeira execução real das suítes locais:** havia 3 defeitos. `verify_repo.py` dividia as linhas do `git ls-files` por `\\t` literal e rejeitava todos os arquivos; a fixture de sobreposição do `inspect_xex_metadata` sobrescrevia a própria entrada; `upload_chunk_pump_test` esperava uma leitura a mais do que o contrato. Corrigidos. Resultado: 57 testes Python OK; CTest 42/42 em Debug e Release (GCC 13), 41/41 com ASan+UBSan.
- **CI nunca executou nada:** as anotações dos jobs dizem que não iniciaram por falha de pagamento/limite de gastos da conta GitHub. Isso explica as falhas "sem steps" registradas desde 18/11. Só o dono da conta resolve.
- XenonRecomp fixado em `ddd128b` (submódulos conferidos por SHA) compilado com clang 18 por `scripts/build_xenon_toolchain.sh`, fora do repo.
- `tools/xenon_config/wos_config_gen`: detecção automática das 8 funções auxiliares de registradores, emissão do TOML `[main]` e aplicação de XEXP. Testes sintéticos `wos_ppc_helper_scan` e `wos_xenon_toml` (o teste achou e corrigiu um erro de limite no fim da região).
- `scripts/recompile_pipeline.py synthetic`: ELF PowerPC sintético recompilado pelo XenonRecomp, compilado e **executado** no host Linux x64 (`SYNTHETIC_RECOMP_E2E_OK mappings=238`), incluindo save/restore de GPR/FPR pela memória guest e chamada indireta. Achado: o XenonRecomp fixado dá segfault sem seção `.pdata`; o pipeline trata crash como falha.
- **CI verde pela primeira vez (run 50689736543, 20/12):** os 8 jobs passaram, inclusive Windows MSVC (44 testes), host UWP x64, launcher UWP XAML e `xenon-toolchain-e2e`. Correções: C++17 global, `windows.h` antes de `bcrypt.h`, teste de staging que apagava arquivo aberto, runner `windows-2022` e `-D` entre aspas no PowerShell, `collection.h` no launcher. Compilar no runner não é teste no Xbox.
- **Não executado:** o modo `game` contra o `default.xex` real (cópia privada ausente neste ambiente), compilação/ligação do C++ do jogo, imports do kernel, UWP e Xbox. G0–G6 não promovidos.
- Próximo: rodar `recompile_pipeline.py game --compile-check` na cópia legítima e registrar o resumo; depois setjmp/longjmp, jump tables e camada de imports.


## 2026-12-20 — recompilação real e primeiro boot (Linux x64)
- O usuário enviou a cópia própria do `default.xex` (mesmo SHA-256 verificado). Nada dela, nem do C++ gerado, foi para o Git.
- 79.140 funções / 310 arquivos C++ gerados; **todos compilam**; o executável **liga** com stubs dos 214 imports; `_xstart` roda até inicializar a GPU (detalhes em RECOMP_PIPELINE.md).
- Corrigido no pipeline: o XenonRecomp não regrava arquivos iguais, então a checagem de "arquivo antigo" acusava tudo numa segunda execução; agora a pasta de saída é limpa antes.
- Corrigido no host: `ctx.fpscr.loadFromHost()` antes do `_xstart` (sem isso, SIGFPE).
- Gate G1 (build x64) atingido **no Linux, sem kernel real**; G1 no Windows, G2–G6 não iniciados.

- Rodada seguinte (mesma noite): kernel do probe com threads reais e sincronização; o jogo roda 8 threads, pede `D:\game_shared.ini` (precisa dos arquivos do disco) e espera a GPU consumir o ring buffer. Próximo gate: GPU mínima (ring buffer + vsync).
- GPU mínima (PM4 + vsync): o boot passa da GPU, envia 24 draws, inicia controle e áudio, procura `D:\amalga.toc` e pacotes de som, mostra o erro de disco sujo e cai num ponteiro nulo. Próximo: arquivos do disco.
- 21/12: com `game_shared.ini`, `amalga.toc` e `GAME.XEPACK` (cópia própria, fora do Git) e conclusão de I/O por APC, o jogo lê o pacote inteiro, entra no laço principal e cai ao chamar o tratador não registrado `ARG_FROM_STATE`. Som (1,39 GB) ausente.
- 21/12 (madrugada): causa do ponteiro nulo achada: o XenonRecomp cortava funções com switch no primeiro `bctr` e gerava os casos como `return`. O pipeline agora une os pedaços e grava `functions = [...]` no TOML (122 funções, 0 switches para fora). O jogo passa do script de IA e pede `D:\packs\globaltext_ENGLISH.XEPACK`.
- 21/12 (manhã): com `GLOBALTEXT_ENGLISH.XEPACK` o jogo lê os textos, faz 75 draws e a primeira troca de quadro (VdSwap e chamadas de display implementadas no probe). Pede `D:\packs\spidermanlogo.XEPACK`.
- 21/12 (manhã): com `SPIDERMANLOGO.XEPACK`, 179 draws e 3 quadros; o jogo pede `D:\packs\MEGACITY.XEPACK`.
- 21/12 (manhã): MEGACITY + 17 blocos da cidade. Corrigidos fences por SCRATCH_REG, interrupção por CPU, status de vblank e switch com índice de 64 bits (512 switches). O jogo para de pedir arquivos e fica lendo o controle; ~10.500 draws e 121 quadros em 60 s, sem crash.
