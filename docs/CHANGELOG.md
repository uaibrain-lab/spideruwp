# CHANGELOG — Spider-Man: Web of Shadows UWP

## 2026-11-18 — Bootstrap de planejamento e pesquisa
- Confirmado repositório privado recém-criado pela pessoa usuária, com acesso de escrita.
- Criados README.md, docs/ROADMAP.md, docs/STATE.md e docs/SOURCES.md.
- Catalogados WebOfShadowsRecomp (original fora do ar), a cópia lukerb52, OldestBen/WOSRECOMP e WebOfShadowsTools.
- Identificado falso positivo BBCPrince/UWP-Spider-Launcher: launcher de outro Spider-Man.
- Listagem da cópia lukerb52 confirma runtime Windows em binários, mas não comprova fonte integral/rebuild.
- Adicionado .gitignore para bloquear arquivos proprietários, saves, binários e segredos.
- Status: pesquisa, **nenhuma compilação ou execução do jogo em Xbox UWP foi realizada.**
- Próximo passo: auditar arquivos src/patches vs. bin/, e selecionar base reconstruível antes de portar.

### Bootstrap de código de segurança (18/11/2026)
- Adicionado scripts/verify_repo.py para conferir documentos obrigatórios e bloquear caminhos proibidos versionados.
- Adicionado tests/test_verify_repo.py para casos permitidos e proibidos.
- Arquivos verificados pela API do GitHub. Testes ainda não executados em checkout local.

## 2026-11-18 — Rodada 1: pesquisa aprofundada e verificação automática
- docs/UPSTREAM_AUDIT.md: inventário dos módulos concretos de lukerb52 e evidência de dependência ausente generated/default/wos_recomp_init.h.
- Comparado OldestBen (CMake, submódulos e MIT limitado ao scaffold) e WebOfShadowsTools (PCPACK/PCAPK; não é engine).
- Corrigido bug do preflight: game_data/ agora é diretório bloqueado (teste existente cobria esse caso).
- Criado .github/workflows/baseline.yml para rodar unit tests e preflight automaticamente no GitHub Actions.
- Nenhum teste de jogo, compilação UWP ou execução no Series S; CI ainda não confirmado.

## 2026-11-18 — Rodada 2: requisitos reais de build e auditoria offline
- docs/OLDESTBEN_BUILD_AUDIT.md: auditados os três CMake, dependências, gitlinks, stack, Win32/D3D11 e pré-requisitos de código gerado.
- scripts/audit_upstream.py: diagnóstico read-only de checkout OldestBen/mirror, com JSON e códigos de saída.
- tests/test_audit_upstream.py: fixtures sintéticas cobrem fonte ausente, submódulos e distinção entre pré-requisito e build comprovado.
- Corrigida a checagem para exigir CMakeLists.txt materializado em cada submódulo, não somente metadados .git.
- Não houve build do jogo, execução do CI confirmada nem teste UWP/Series S nesta rodada.

### Auditoria de GitHub Actions
- Consultada API: runs anteriores concluíram como failure, porém o job não apresentou etapas nem logs disponíveis. Não atribuir falha ao código sem evidência; runner pode nem ter iniciado.
- Run de referência: https://github.com/uaibrain-lab/spideruwp/actions/runs/44346915663

## 2026-11-18 — Rodada 3: precisão de evidências do auditor
- Separado `tooling_checkout_complete` de `source_checkout_complete` no modo OldestBen; sem `ppc/*.cpp`, a árvore de runtime não é completa, mesmo com ferramentas presentes.
- Acrescentado `license_review_complete=false` explicitamente; metadados e arquivos presentes não demonstram licença ou build.
- Expandido teste com fixtures sintéticas para ausência e presença de guest code.
- Alterações enviadas somente a `uaibrain-lab/spideruwp`. Execução de testes/CI, build e hardware ainda não verificados.

## 2026-11-18 — Rodada 4: falso positivo de completude de código guest
- Auditor OldestBen agora informa guest_source_candidates_detected quando encontra ppc/*.cpp, mas não considera a árvore integralmente completa sem manifesto e build reproduzível.
- Fixture sintética ajustada para impedir regressão. Testes não executados nesta rodada; CI e hardware não validados.

## 2026-11-18 — Rodada 5: correção de sintaxe e regressão de teste
- Removidas sequências literais `\n` acidentalmente inseridas no código Python do auditor, que causavam erro de sintaxe.
- Atualizado teste OldestBen para exigir `source_checkout_complete=false` mesmo com um arquivo PPC candidato; o indicador de candidatos permanece verdadeiro.
- Commits f018a17 e 2045fad publicados somente em spideruwp. Sem confirmação de execução dos testes, CI ou hardware nesta rodada.

## 2026-11-18 — Rodada 6: auditoria do mirror sem falso positivo
- `audit_upstream.py` agora informa `mirror_file_candidates_present` sem afirmar fonte integral, mesmo com CMake e header gerado; `source_checkout_complete=false` até prova independente.
- Teste sintético correspondente reforçado; arquivos publicados somente em spideruwp.
- Testes locais, CI, build e Series S não verificados nesta rodada; G0 permanece bloqueado.

## 2026-11-18 — Rodada 7: preflight em diretórios aninhados
- Corrigido `scripts/verify_repo.py` para bloquear diretórios sensíveis em qualquer profundidade do caminho versionado, não somente na raiz.
- Acrescentados testes de regressão para `vendor/game/`, `third_party/generated/`, `src/cache/` e caminhos Windows; nomes benignos permanecem permitidos.
- Commits de código 497e7e8 e testes dda0f1f; testes ainda não executados, CI e Xbox não validados.

## 2026-11-18 — Rodada 8: symlinks
- Auditor offline agora recusa pré-requisitos e arquivos PPC vinculados simbolicamente, evitando falsos positivos de fonte.
- Acrescentados testes para CMake e guest.cpp com symlinks.
- Commits 413e1cd e 0e3811a; sem execução de testes/CI confirmada, build ou hardware nesta rodada.

## 2026-11-18 — Rodada 9: symlinks versionados
- Preflight consulta modos do índice Git e rejeita links simbólicos versionados com nomes aparentemente permitidos.
- Parser testável e testes sintéticos adicionados (commits 479629e, d88d829, ee36425).
- Execução de testes e CI não confirmada; sem build UWP ou gameplay.

## 2026-11-18 — runtime guest memory
- Added a standalone C++17 PowerPC big-endian guest memory primitive and executable regression test.
- Verified locally with g++ -Wall -Wextra -Werror and AddressSanitizer/UndefinedBehaviorSanitizer: GUEST_MEMORY_TEST_OK.
- No game code, commercial assets, UWP build, or Xbox gameplay was involved.

## 2026-11-18 — Rodada 11: backing externo do runtime
- GuestMemory suporta buffer externo emprestado para evitar duplicação da memória guest; data(), copy_out() e memmove em cópias sobrepostas.
- Testes estendidos para zero-copy, coerência com buffer externo, overlap e falhas por ponteiro nulo.
- Compilação/teste C++17 Linux x64 com GCC, -Wall -Wextra -Werror e ASan/UBSan: GUEST_MEMORY_TEST_OK.
- Nenhum código recompilado do jogo foi executado; nenhuma compilação UWP, D3D12 ou validação no Xbox.

## 2026-11-18 — Rodada 12
- Novo runtime/recomp_dispatch.hpp e teste: mapeamento e execução de função C++ com ABI de assinatura equivalente ao ReXGlue, memória guest big-endian compartilhada.
- Publicado no GitHub; testes não executados nesta rodada, nenhuma execução do jogo/UWP comprovada.

## 2026-11-19 — Rodada 13: instalação atômica de funções PPC
- RecompDispatch agora valida um lote inteiro antes de registrar funções; uma entrada inválida não deixa mappings anteriores instalados parcialmente.
- Testes de regressão para duplicatas, ponteiro nulo e lote válido com execução sintética.
- Commits de código publicados em spideruwp; testes ainda não executados, sem integração ReXGlue real ou gameplay.

## 2026-11-19 — Rodada 14: targets CMake executáveis
- Criado CMakeLists.txt raiz para compilar os dois testes C++17 de runtime e executá-los via CTest em toolchains GCC/Clang/MSVC, sem dependências comerciais.
- Commit ec5ab3d; testes não executados nesta rodada. Não é build do jogo nem validação UWP/Xbox.

## 2026-11-19 — Rodada 15: bounds de memória guest
- Corrigido overflow no cálculo de limites para transferências com tamanho SIZE_MAX em GuestMemory::offset.
- Adicionadas regressões copy_in/copy_out; commits fabae1e e 8281464.
- Teste mínimo C++17 equivalente compilado/executado em Linux x64 com GCC/UBSan: OFFSET_OVERFLOW_TEST_OK; CTest completo ainda não executado.
- Sem integração ReXGlue, build UWP, D3D12 ou teste de gameplay em hardware.

## 2026-11-19 — Rodada 16: proteção contra sentinela antecipada
- `RecompDispatch::register_mappings` rejeita tabelas com entradas após `{0,nullptr}`, evitando descarte silencioso de funções PPC.
- Teste de regressão adicionado; implementação equivalente testada isoladamente com GCC C++17/UBSan (`DISPATCH_SENTINEL_TEST_OK`). Suíte completa não executada.
- Nenhum código recompilado de Web of Shadows, UWP ou gameplay testado.

## 2026-11-19 — Rodada 17: correção de sintaxe no teste de dispatch
- Removidas sequências literais `\\n` que haviam corrompido o código de `runtime/recomp_dispatch_test.cpp` na regressão de sentinela.
- Commits 7502a22 e 3ee0747; compilação/CTest ainda não executados, sem promoção dos gates de runtime ou Xbox.

## 2026-11-19 — Rodada 18: rejeição de endereço PPC zero
- Corrigido registro de funções PPC no endereço zero em `runtime/recomp_dispatch.hpp`, evitando ambiguidade com a sentinela da tabela gerada.
- Acrescentadas regressões para registro unitário e lote atômico em `runtime/recomp_dispatch_test.cpp`.
- Publicado em spideruwp; compilação/CTest e integração com runtime real não verificadas nesta rodada.

## 2026-11-19 — Rodada 19: regressões executáveis em Release
- Corrigido CMake para impedir que NDEBUG desative assert() nos testes de memória e dispatcher em builds Release; adicionados guards de compilação nos dois testes.
- Commits b9b5eb2, 5a74819, b43dbf3; somente spideruwp.
- Não foi possível clonar repositório privado no container (falha DNS de github.com); CMake/CTest e MSVC não executados. Nenhum runtime Web of Shadows, UWP, D3D12 ou Xbox testado.

## Rodada 20 — integridade de sentinelas (19/11/2026)
- Corrigido harness de despacho para rejeitar duas sentinelas `{0, nullptr}` no mesmo lote, sem instalar parcialmente as funções anteriores.
- Acrescentado teste de regressão para sentinela duplicada; alteração publicada, mas compilação/CTest **não executados** nesta rodada (clone do GitHub indisponível por DNS no container).
- Pesquisa: mirrors conhecidos continuam sem prova nova de fonte integral licenciada e build reproduzível; nenhuma integração real ReXGlue, UWP x64, D3D12 ou hardware comprovada.
- Próximo trabalho prioritário: obter checkout compilável, executar CMake/CTest Debug+Release, reproduzir build de runtime ReXGlue e testar AppContainer no Xbox com evidências. G0/G1 bloqueados.

## 2026-11-19 — Rodada 21: testes nativos no CI
- Commit 33d18ac adiciona três combinações de build/CTest host-only ao workflow existente: Linux Debug, Linux Release e Windows Release (MSVC).
- Os testes C++ de memória guest e dispatch passam a ser executados automaticamente quando os runners funcionarem; **nenhum resultado de job foi confirmado nesta rodada**.
- G0/G1 não avançaram: sem código guest integral e licença/build reproduzível; sem execução UWP/D3D12/Series S. Nenhuma alteração em gtauwp.

## 2026-11-19 — Rodada 22: probe D3D12/ROV
- Novo `runtime/d3d12_rov_probe.cpp` usa DXGI/D3D12 do SDK público para testar criação de device de hardware e ROV.
- Alvo CMake opcional `WOS_BUILD_D3D12_PROBE=ON`; não interfere nos testes host Linux.
- Não compilado nem executado; nenhuma evidência UWP, Xbox, renderização de Web of Shadows ou gameplay. G0–G3 não aprovados.

## 2026-11-19 — Rodada 23: enumeração DXGI segura
- Corrigido loop do probe D3D12 para interromper com `DXGI_ENUM_FAILED` diante de falha HRESULT inesperada de `EnumAdapters1`, em vez de continuar indefinidamente; `ComPtr` do adaptador é limpo antes de cada consulta.
- Commit `97c9184`; código publicado somente em spideruwp. Build e execução do probe ainda não comprovados, sem teste UWP ou Series S.
- Rechecados metadados de cinco projetos upstream; nenhuma evidência nova de rebuild integral/licenciado do jogo.

## 2026-11-19 — Rodada 24: CI de compilação D3D12
- Adicionado job Windows `d3d12-probe-build` ao GitHub Actions para compilar `wos_d3d12_rov_probe` com Windows SDK público (commit `2c23246`).
- Não executa o probe em runner hospedado, pois esse resultado não representa UWP/Series S. Logs do job ainda não confirmados; nenhuma prova de build UWP, ROV em hardware ou gameplay.

## 2026-11-19 — Rodada 25: memória gráfica observável
- O probe D3D12 passa a informar identificação do adaptador, memória dedicada/compartilhada e, se disponível, budget/usage DXGI LOCAL via IDXGIAdapter3.
- O orçamento reportado não é quota estática do Xbox nem prova de compatibilidade AppContainer. Implementação publicada no commit `84b3639`; build/execução Windows e teste Xbox ainda não comprovados.
- Nenhum arquivo comercial, SDK proprietário ou alteração em gtauwp.

## 2026-11-19 — Rodada 26: correção dos logs DXGI
- Corrigidas cinco strings de diagnóstico de GPU/orçamento que imprimiam `\\n` literalmente em vez de quebrar a linha (`fcfc14f`).
- Código publicado; sem compilação Windows, logs de CI ou execução em UWP/Xbox comprovados nesta rodada. Nenhuma promoção de gates.

## 2026-11-19 — Rodada 27: submissão real D3D12
- Adicionado runtime/d3d12_execution_smoke.cpp com device de hardware, command queue, command list, ExecuteCommandLists, Signal e fence wait com timeout de 10 s.
- Adicionado alvo CMake opt-in WOS_BUILD_D3D12_EXECUTION_SMOKE.
- Código publicado; sem compilação ou execução comprovada em Windows/UWP/Xbox. Não é renderização nem gameplay.

## 2026-11-19 — Rodada 28: GPU readback
- O smoke D3D12 agora testa transferência real de dados pela GPU entre heaps UPLOAD, DEFAULT e READBACK, incluindo barrier e validação de 256 bytes após fence.
- Workflow Windows compila o novo alvo junto ao probe ROV. Commits ad7f2f0 e 48200d2.
- Fonte publicada; build e execução não confirmados. Nenhum teste Xbox, renderização ou gameplay.

## 2026-11-19 — Rodada 29: renderização offscreen D3D12
- Novo teste de clear RGBA8 em render target 16x16, cópia texture->readback e verificação pixel a pixel após fence. Commit 8a8afed.
- Sem assets comerciais, sem SDK proprietário, sem modificação de gtauwp.
- Fonte publicada; build MSVC, execução GPU, UWP e Series S ainda não comprovados. Não é gameplay nem apresentação de frames.

## 2026-11-19 — Rodada 30: host UWP inicial
- Criado uwp/WosProbeApp.cpp com CoreApplication/IFrameworkView e chamada direta ao smoke D3D12, sem launcher de binário Windows nem arquivos comerciais.
- Smoke agora exporta função reutilizável e diagnostica remoção de dispositivo em erros de GPU; main desktop preservado.
- Alvo CMake WindowsStore/MSVC C++/CX opcional. Código publicado, **sem compilação, pacote, deploy ou execução UWP/Series S comprovados**.
- Fonte integral/licença/build de Web of Shadows e integração ReXGlue ainda bloqueiam execução do jogo.

## 2026-11-19 — Rodada 31: correção de sintaxe C++ e build WindowsStore
- Corrigidos três tokens literais de escape indevidos no smoke D3D12 que impediam parsing/compilação.
- Adicionado job CI `uwp-host-compile` (WindowsStore, Visual Studio 2022, x64) para compilar o host CoreApplication real sem jogo ou dados comerciais.
- Commits 42f08c7 e df573f3. Publicação verificada; CI, compilação MSVC/UWP, instalação e execução em hardware ainda não confirmados. G0–G3 não promovidos.

## 2026-11-19 — Rodada 32: diagnósticos gráficos observáveis no UWP
- Smoke D3D12 agora registra suporte ROV, orçamento/uso DXGI LOCAL, falhas e êxito do readback no debugger por `OutputDebugStringA`, com stdout opcional.
- Corrigidos escapes de newline/NUL e ausência de stdout no host AppContainer durante a implementação.
- Alterações publicadas somente em spideruwp; **não compiladas nem executadas** no Windows/UWP/Series S nesta rodada. Sem evidência de gameplay.

## 2026-11-19 — Rodada 33: sincronização GPU compatível com UWP
- Substituída espera de fence por WaitForSingleObjectEx com timeout de 10 s, e adicionado GetDeviceRemovedReason ao log de falha de espera.
- Reconsultadas as famílias de repositórios upstream; nenhum build integral do jogo foi demonstrado.
- Alteração publicada no spideruwp; build WindowsStore, CI e execução no Xbox ainda não confirmados.

## 2026-11-19 — UWP event creation / diagnostics
- Substituído `CreateEventW` por `CreateEventExW` no teste de fence D3D12, usando direitos mínimos de espera e sinalização.
- Compilação do host UWP não acessa `stdout`; diagnósticos continuam em `OutputDebugStringA`.
- Commit `2f29193`; alteração não compilada nem executada em WindowsStore/Series S nesta rodada. Nenhum arquivo comercial incluído.


## 2026-11-19 — Rodada 34: arquivo Xbox 360 real analisado sem publicação
- `default.xex` de Web of Shadows entregue no chat foi lido **apenas no ambiente de trabalho**, com formato XEX2, Title ID `41560815` e Media ID `638BF87A` confirmados.
- Identificados entry point `0x82B15E38`, imagem base `0x82000000`, 16 MiB de imagem declarada, stack 320 KiB, **439 entradas de importação** (319 xboxkrnl.exe, 120 xam.xex) e metadados de compressão basic/criptografia.
- Criados e publicados leitor de cabeçalho `scripts/inspect_xex.py` e 8 regressões sintéticas em `tests/test_inspect_xex.py`; todos os 8 testes passaram na execução local, assim como a leitura da mídia fornecida. Nenhum byte comercial, chave, executável ou asset foi versionado.
- **Não** houve descompressão/descriptografia, código PowerPC convertido em C++, build do runtime original, compilação UWP nem execução em Series S. Próximo gate: carregamento e recompilação real com toolchain e runtime licenciados.


## 2026-11-19 — Rodada 35: primeiro launcher XAML UWP e requisito do portal
- Registrado como requisito permanente: tela jogável com seleção persistente de localização, gerenciador de arquivos, transferência LAN e configurações, inspirada na experiência GoW III UWP/Jadyx mas sem copiar código.
- `uwp/WosLauncherApp.cpp`: shell **experimental** UWP C++/CX XAML, com criação e navegação no armazenamento privado do app, seleção por `FutureAccessList`, arquivos listados, botão de teste D3D12 e Iniciar jogo desabilitado enquanto não há runtime real.
- `CMakeLists.txt`: target opt-in `wos_uwp_launcher`; workflow `baseline.yml`: job de build WindowsStore x64 para o launcher.
- `docs/FRONTEND.md`: requisito funcional, estratégia LAN e controles de segurança; Microsoft registra que FolderPicker não funciona no Xbox UWP. Código do Jadyx consultado sob GPL-3.0-or-later; nada copiado.
- **Código publicado, mas não compilado nem executado em UWP/Xbox; portal LAN e movimentação de arquivos ainda não implementados.** Sem gameplay, arquivos comerciais ou mudanças em gtauwp.


## 2026-11-19 — Rodada 36: gate de imports por ordinal
- Criado `scripts/check_import_coverage.py` com relatório por biblioteca, contagem de ordinais efetivamente implementados e código de saída 0/1/2 (completo/incompleto/erro). Uma contagem agregada não é aceita como evidência de função implementada.
- Criado `tests/test_import_coverage.py` com oito testes sintéticos. Testes/CI ainda não executados nesta rodada. Nenhum material comercial versionado; sem afirmação de boot ou gameplay.

## 2026-11-19 — Agente Files: validação de nomes LAN
- Implementados `uwp/files/safe_filename.h` e `uwp/files/safe_filename_test.cpp`, validador C++17 puro para nomes de arquivo individuais, recusando separadores, traversal, caracteres de controle, nomes de dispositivos Windows, sufixos problemáticos e UTF-16 surrogate. Sem dados de jogos ou dependências pagas.
- CMake registra teste portátil sob BUILD_TESTING; execução sugerida: `cmake -S . -B build-files -DBUILD_TESTING=ON && cmake --build build-files && ctest --test-dir build-files --output-on-failure` (em Windows multi-config usar `-C Debug`). **Testes e compilação não foram executados nesta rodada**; somente código e integração publicados no GitHub.
- Este é um filtro preliminar, NÃO um servidor HTTP nem uma prova de segurança completa. Próximo: verificar diretórios reais e reparse points no momento de abrir, limitar upload e integrar a validação ao handler de escrita; depois implementar streaming/pareamento. Não habilitar início de jogo.

## 2026-11-19 — Rodada 37: validação estrita do manifesto
- `scripts/check_import_coverage.py`: rejeição fail-closed de duplicação case-insensitive de bibliotecas, duplicação de ordinais suportados, tipos inválidos e ordinais fora de 0..65535; quatro testes sintéticos adicionados.
- Commits de código/testes publicados; **testes não executados nesta rodada**. Nenhum jogo executado, sem conteúdo comercial e sem alteração em gtauwp.

## Files agent — 19/11/2026: upload range gate
- Added `uwp/files/upload_range.h`: pure C++17 validator for strictly sequential resumable upload chunks, maximum 4 MiB per request, uint64 offsets/totals (>5 GiB), overflow, zero-length, overrun and already-completed uploads. No game data.
- Extended existing filename regression binary to cover chunk cases. Spider UWP also replaces `assert` with always-active `CHECK` so Release/NDEBUG cannot silently bypass tests.
- GitHub commits confirm publication, **not execution**: no CTest or WindowsStore x64 build run in this agent environment. Validation is not yet wired to an HTTP handler; no LAN server, authentication, file I/O, disk quota, reparse-point checks, streaming or Xbox deployment claimed.
- Next: implement authenticated handler + staging file with safe open/append and atomic promotion, wire this validator before writes, execute CTest and hardware tests.

## 2026-11-19 — Rodada 38: integridade de metadados de imports
- Criado `scripts/verify_import_metadata.py` para validar identidade e consistência do JSON do XEX antes de cruzar imports com bindings; oito testes sintéticos adicionados. Apenas metadados; nenhum arquivo do jogo.
- Publicação GitHub confirmada; testes não executados nesta rodada. Nenhum gameplay, pacote APPX ou compilação UWP comprovados.

## Files agent — 19/11/2026: portable upload session state
- Added a standalone C++17 `upload_session.h` and `upload_session_test.cpp` under the project's own UWP files tree. A state machine binds a validated single filename to a declared 64-bit total (maximum 64 GiB), checks sequential chunk offsets, advances committed bytes **only when the caller explicitly confirms a durable write**, and rejects premature/double finalization, replays and invalid sizes. Existing 4 MiB chunk limit is reused.
- Registered a dedicated CTest executable in CMake. **Executed locally in a Linux C++17 test harness with g++ -std=c++17 -Wall -Wextra -Werror: PASS** (using copies of existing upload_range.h and safe_filename.h). GitHub Actions/WindowsStore x64 compilation and CTest in a checkout are **not verified**.
- This is **NOT** an HTTP portal or filesystem write path. It holds state only in memory; no resume across restarts, authentication, hashing, staging, atomic rename, storage containment, symlink/reparse protection, AppContainer I/O, Xbox packaging or gameplay is claimed. Next: implement a safe staging-file adapter with durable writes and crash recovery, then authenticated LAN transport and Xbox tests.


## Rodada 39 — despachante real de ordinais, sem stubs (20/11/2026)
- Implementado `runtime/import_resolver.h`: registro de ponteiros de funções nativas por par (biblioteca Xbox 360 normalizada, ordinal de 16 bits); resolução por ordinal, rejeição de duplicatas e nomes inválidos, ausência de fallback silencioso, congelamento do registro antes de iniciar o guest e checagem conservadora de cobertura. Isso é **código de runtime**, mas ainda não implementa nenhuma API de xboxkrnl/xam.
- Adicionado `runtime/import_resolver_test.cpp` cobrindo resolução, dispatch, duplicatas, nomes malformados, imports ausentes e imutabilidade; registrado no CMake/CTest como `wos_import_resolver`.
- Commits: `76188cb`, `d73a8ea`, `e622f42`, `26738b7`. **Não foi executada compilação ou CTest nesta rodada**; o teste deve passar em CI antes de ser considerado validado.
- Próxima ação prática: conectar o mapa real de ordinais do XEX fornecido localmente à tabela de implementações verificadas, adicionar adaptadores de ABI PPC para chamadas reais e executar o host WindowsStore x64. Não tratar o registry vazio como compatibilidade nem criar stubs que falsifiquem cobertura. Fonte completa de recompilação, build do jogo e testes no Series S continuam pendentes.


## 2026-11-20 — Files staging prototype
- Added `uwp/files/staging_file.h` and `staging_file_test.cpp`, CTest target. Isolated Linux GCC C++17 synthetic test passed; production UWP/LAN security and crash durability remain unimplemented.

## 2026-11-20 — runtime: registro de importações em lote
- `ImportResolver::register_batch` valida todo o conjunto de bindings antes de publicar, rejeita duplicatas case-insensitive e conflitos preexistentes e preserva estado em falha.
- Testes sintéticos de atomicidade e freeze adicionados. Commits `1fbb538`, `387b4b9`.
- Publicado no GitHub; **sem build/CTest ou teste Xbox comprovado nesta rodada**. Não há APIs Xbox implementadas nem gameplay. Nenhum conteúdo comercial ou alteração em gtauwp.


## Files agent — 20/11/2026: pairing gate portátil (não é servidor LAN)
- Criado `uwp/files/pairing_gate.h` e teste sintético `pairing_gate_test.cpp`; alvo CTest registrado em CMake.
- Estado de pareamento de um cliente: código de uso único, expiração de até 5 minutos, máximo de cinco tentativas, token de sessão de 32 dígitos hexadecimais, comparação sem retorno antecipado por byte, revogação e rejeição de relógio retrocedendo. A autorização de cada requisição é responsabilidade do futuro handler HTTP.
- **Teste efetivamente executado** em cópia local do código: `g++ -std=c++17 -Wall -Wextra -Werror -O2 pairing_gate_test.cpp -o test && ./test` => `PAIRING_GATE_TEST_OK`. Não é checkout completo do GitHub, nem build WindowsStore x64.
- **Segurança:** o construtor apenas valida o FORMATO dos segredos; não gera aleatoriedade nem mede entropia. O adaptador UWP deverá gerar códigos/tokens usando CSPRNG do SO (por exemplo BCryptGenRandom), proteger a entrega do token, limitar requisições por IP/tempo e não registrar segredos. Não expor o servidor HTTP antes disso; LAN HTTP sem TLS não garante sigilo contra observadores da rede.
- Pendentes: listener HTTP, autenticação por requisição, filesystem Windows/UWP com criação exclusiva, prevenção de reparse, SHA-256, persistência/retomada, promoção atômica, UX e validação Xbox. Botão de iniciar jogo continua bloqueado.

## 2026-11-20 — relatório nativo de imports ausentes
- Adicionado `ImportResolver::missing_imports` para enumerar imports não resolvidos por biblioteca e ordinal, com deduplicação case-insensitive e fail-closed para nomes inválidos; `covers` usa o mesmo mecanismo.
- Adicionados testes de regressão; commits `09d00b7`, `4ef0e39`, `bea97f0`. Publicação verificada pelo GitHub; execução dos testes, compilação UWP e hardware não verificadas.

## Files agent — 2026-11-20: bounded HTTP upload header preflight
- Added `uwp/files/http_upload_preflight.h` and synthetic regression test; exact PUT /upload HTTP/1.1, max 8192-byte header, explicit Content-Length/offset/total, duplicate detection, uint64 overflow rejection, and existing 4 MiB sequential chunk gate. Rejects Transfer-Encoding, unknown headers and ambiguous framing. CTest target registered.
- A similar strict-parser prototype was compiled and executed with Linux GCC C++17 (-Wall -Wextra -Werror), yielding HTTP_UPLOAD_HEADERS_TEST_OK. **The exact committed implementation and its CTest target have not yet been executed**; WindowsStore x64 and Series S untested.
- Not an HTTP server: no socket listener, authentication, request-body consumption, SHA-256, durable staging or AppContainer path containment. Do not expose to untrusted LAN traffic until these layers exist. Launch remains disabled until game runtime integration.

## 2026-11-20 — HTTP framing regression
- Reject early CRLFCRLF with trailing header injection, duplicate Host/Authorization/Connection, and missing Host in the standalone upload preflight; regression tests added. Commits 6ff6008, 166d5b1. Not executed in this run; no server or game runtime validated.

## Files agent — 20/11/2026: fail-closed upload promotion gate
- Added `src/uwp/files/upload_commit_gate.h` and regression test to both projects independently; CMake/CTest target added. Policy rejects zero total, incomplete byte count, missing/mismatched SHA-256 evidence, missing durable flush and unverified destination before promotion. Includes >5 GiB and UINT64_MAX synthetic cases.
- Executed standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test locally: `UPLOAD_COMMIT_GATE_OK`. **Not** a full repository checkout/CTest, WindowsStore build or Xbox test.
- This is a pure policy gate, **not** a SHA-256 implementation, filesystem adapter, atomic rename, HTTP listener or proof of verified evidence. Do not trust booleans supplied by clients; only the server-side trusted storage/hash adapter may populate them. Next: integrate SHA-256 + durable Windows/UWP handles, reparse-safe containment and atomic promotion, then LAN listener.

## 2026-11-20 — missing import inventory consistency
- `runtime/import_resolver.h`: repeated invalid library/ordinal requirements now appear once in missing-import inventory, without being considered implemented.
- `runtime/import_resolver_test.cpp`: added repeated invalid import regression.
- GitHub commits `7c98bc0`, `837650d`; tests not executed in this run, no runtime/game/UWP build or hardware proof.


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

## 2026-11-20 — runtime import manifest validation
- `runtime/import_resolver.h`: fail closed on repeated case-normalized required imports during `freeze_if_complete`.
- `runtime/import_resolver_test.cpp`: regression for duplicate manifest and non-frozen state.
- Published changes; CMake/CTest, UWP x64, hardware and gameplay not tested in this round.

## Files agent — 2026-11-20: sequential upload offset guard
- Added `src/uwp/files/upload_offset_guard.h` and `tests/upload_offset_guard_test.cpp`: bounded 4 MiB sequential chunks, rejects offset mismatch, invalid sizes, overflow and writes beyond declared total; covers synthetic 6 GiB upload.
- Standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test passed: `UPLOAD_OFFSET_GUARD_OK`. This was a reconstructed local source test, not repository CTest or WindowsStore x64.
- This guard is **not** an HTTP server or a storage lock: production must serialize writes, derive persisted offset from trusted disk metadata, and verify authenticated session, SHA-256, durable flush, reparse-safe containment and atomic promotion before enabling LAN uploads.
- Next: run integrated CTest, implement handle-based Windows/UWP staging and authenticated listener. No Xbox gameplay evidence.

## 2026-11-20 — Release test correctness
- Upload offset regression now uses unconditional checks rather than `assert`, so Release CTest cannot silently skip assertions (`f1e5c68`).
- Import resolver test target explicitly undefines `NDEBUG` (`c625e3a`); its existing checks already run unconditionally.
- Tests not executed this round; no Xbox or game runtime validation.

## Frontend/files — 2026-11-20: strict upload path lexical gate
- Added `src/uwp/files/upload_path_guard.h` and `tests/test_upload_path_guard.cpp`: ASCII relative paths only; rejects dot segments, reserved Windows devices, controls, separators and overlong segments.
- Registered `upload_path_guard` in CTest. Standalone reconstructed GCC C++17 -O2 -Wall -Wextra -Werror test: `UPLOAD_PATH_GUARD_OK`. Full checkout CTest, WindowsStore x64 and Xbox NOT tested.
- Lexical filtering is NOT sufficient against symlink/reparse races. HTTP not integrated. Next: handle-based AppContainer containment, authenticated streaming staging and verified atomic promotion. Start Game remains disabled pending runtime integration.

## 2026-11-20 — probe ROV multi-GPU
- Alterado runtime/d3d12_rov_probe.cpp: varredura de hardware prioriza device com ROV e preserva fallback para relatório negativo. Commits 57930a6 e 2613203.
- Sem build ou execução verificados; não há demonstração de UWP, Xbox ou gameplay.


## Files agent — 2026-11-20: Windows handle-backed staging prototype
- Added `src/uwp/files/windows_durable_stage.h`: `CreateFile2(CREATE_NEW)` with exclusive sharing, direct handle write, offset/size checks and `FlushFileBuffers` before advancing the committed byte count. It rejects a reparse-point/directory target after opening.
- **Published only, not compiled or executed** with MSVC/WindowsStore x64 or on Xbox. No CMake target yet; header is not wired to the HTTP endpoint.
- **Not safe for untrusted LAN input**: caller must supply a trusted app-owned absolute staging path; parent-directory reparse races, authenticated sessions, restart recovery, SHA-256 promotion and atomic rename remain unimplemented. A partial write or flush failure requires abandoning/quarantining the staging file; never retry as if unchanged. Never use this as proof of a working portal or game runtime.
- Next: WindowsStore compilation smoke, handle-based containment of each parent, failure-injection tests, persistent offset recovery, authenticated upload handler and trusted hash/promotion.

## 2026-11-20 — GPU execution probe adapter choice
- Updated `runtime/d3d12_execution_smoke.cpp` to prefer a ROV-capable hardware adapter, with a first-D3D12-device fallback for diagnostics. The selected adapter is also used for the memory-budget query and actual command submission.
- Commit `5e6ca0d`. Source edit verified via GitHub; Windows SDK build, CTest, GPU execution and Xbox Series S tests not run. No gameplay claims.

## Files — 2026-11-20: fail-closed durable staging
- `src/uwp/files/windows_durable_stage.h` now permanently poisons the session after an OS file-size, seek, write or flush failure, closes its handle, and rejects further writes/finalization; one object cannot be reopened after a successful create. This prevents blindly retrying after a partial write or failed durable flush.
- Source change published through GitHub; **no MSVC/WindowsStore build, CTest, failure-injection execution or Xbox validation performed**. Invalid input alone does not poison an otherwise healthy session.
- This does **not** remove the partial staging file, guarantee parent-directory containment, implement authenticated HTTP, recover across process restart or provide atomic promotion. The owner must quarantine/delete failed staging objects; never expose to untrusted LAN yet.
- Next: WindowsStore compilation and injected partial-write/flush-failure tests, handle-based parent containment, trusted SHA-256 verification and atomic promotion.

## 2026-11-20 — Telemetria de orçamento D3D12
- Probe DXGI agora informa headroom saturado e estado over-budget sem underflow unsigned (commit `7c6c36f`).
- Código publicado; build WindowsStore, execução D3D12 e hardware não testados. Não há prova de gameplay.


### Frontend/files — 2026-11-20: exact-length durable staging close
- `src/uwp/files/windows_durable_stage.h`: `flush_and_close(expected_total)` now rejects incomplete transfers, re-reads the persisted file length from the Windows handle, flushes and checks `CloseHandle` before reporting completion. `expected_total` must come from an authenticated server-side manifest. A length mismatch remains appendable; an I/O failure poisons the stage.
- Code published via GitHub; **no MSVC/WindowsStore x64 build, CTest or Xbox test performed in this round**. Existing callers must migrate from zero-argument `flush_and_close()` before enabling the adapter.
- This is NOT verified promotion: SHA-256, parent-directory reparse-safe containment, atomic rename, authenticated HTTP listener, cleanup and recovery remain blocked. Do not enable Play without actual game runtime integration.


## 2026-11-20 — Files: SHA-256 e close no mesmo HANDLE
- Publicados `verify_open_stage.h` (streaming 64 KiB, truncamento/extra/digest), `verify_open_stage_test.cpp` (inclui 200 KiB real), `windows_durable_stage_test.cpp`, `windows_stage_compile.cpp`; CMake/CTest integrado.
- `windows_durable_stage.h` ganhou `verify_and_close(total,digest)` que verifica pelo HANDLE original e, após flush/close, marca `verified_for_promotion()`. Hash divergente/falha de leitura poison da sessão; fechamento antigo não permite a marcação.
- GCC C++17: CTest Debug 1/1, Release 1/1, ASan/UBSan `VERIFY_OPEN_STAGE_TEST_OK` no **workspace isolado**. Nenhuma compilação Windows/MSVC, execução WindowsStore, pacote Xbox nem portal HTTP de ponta a ponta foi verificada.
- Continua pendente ancestry segura, contenção por handle, digest de origem confiável, rename atômico e testes Xbox. Não modificar runtime do jogo ou incluir arquivos comerciais.

## 2026-11-20 — regressão de limite PPC de 32 bits
- Acrescentado teste para último endereço guest `0xffffffff` com backing externo e operações de 16 bits/cópia que ultrapassam o fim do espaço de endereçamento (commit `8b45a9c`).
- Teste não executado nesta rodada; não houve build do jogo, UWP ou execução no Xbox. Apenas `uaibrain-lab/spideruwp` foi alterado.

- 2026-11-20 Files: file_action_gate.h, file_action_gate_test.cpp e alvo CTest adicionados; teste equivalente GCC C++17 passou isoladamente. Sem integração UWP/HTTP.

## 2026-11-20 — ponteiro guest verificado
- `runtime/guest_memory.hpp`: nova tradução zero-copy de endereço PPC 32-bit para ponteiro host, rejeitando intervalos fora da região emprestada.
- `runtime/guest_memory_test.cpp`: regressões de alias, const, span vazio, overflow e fronteira `0xffffffff`.
- Commits `00d5514` e `2d52693`. **Sem execução de CTest ou compilação MSVC/UWP**: DNS impediu clone privado no container. Não é integração ReXGlue nem execução de Web of Shadows.

## 2026-11-20
- Added guarded Windows PowerShell entrypoint scripts/recompile_local.ps1 for private user-owned XEX; SHA-256 gate, prerequisite checks and opt-in XenonRecomp command. Not run against game media; no generated code or runtime build claimed.


### Files agent — 2026-11-20: Windows filename collision hardening
- Updated `src/uwp/files/file_action_gate.h` to reject reserved Windows device basenames (CON/PRN/AUX/NUL/COM1-9/LPT1-9, including extensions) and case-insensitive source/destination aliases or directory self-descendants. Regression cases added in `file_action_gate_test.cpp`.
- Executed reconstructed local equivalent on Linux: `g++ -std=c++17 -Wall -Wextra -Werror -O2 file_action_gate_test.cpp -o test && ./test` => `FILE_ACTION_GATE_OK`. **Exact GitHub commit not built**, nor WindowsStore x64/Series S tested.
- This remains a lexical gate, not an AppContainer-safe filesystem implementation: Unicode/case-folding, reparse points, TOCTOU, handle confinement and safe rename still require Windows/UWP integration. No game boot enabled.

## 2026-11-20 — recompilation pipeline
- Fixed recompile_local.ps1 to actually invoke XenonAnalyse, verify TOML [main] paths against the SHA-verified user XEX, and require private output paths outside repository (2efab52). Not executed with PowerShell or upstream toolchain in this run; no generated C++ or game boot.


## Files agent — 2026-11-20: upload quota accounting
- Added portable `src/uwp/files/upload_quota.h` and `upload_quota_test.cpp` for uint64 total reservation/release, >5 GiB, zero/overflow and capacity-change rejection. CTest target registered.
- Standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror` test passed (`UPLOAD_QUOTA_OK`); **not** a full checkout/CTest, MSVC WindowsStore or Xbox run.
- This is a single-threaded accounting primitive, not real disk-space probing or quota enforcement. HTTP handlers must synchronize it, reserve before opening staging, release on cancel/failure, reconcile disk usage after restart and subtract a free-space safety margin. No LAN server or runtime integration claimed.

## 2026-11-20 — XEXP-aware recompilation preflight
- 602a926: fail-closed preflight prevents XenonAnalyse from analyzing the unpatched XEX when XenonRecomp would compile a patched image. Not yet run under PowerShell or against the toolchain.


## Files agent — 2026-11-20: scoped upload quota lease
- Added `src/uwp/files/upload_quota_lease.h` and `upload_quota_lease_test.cpp` plus CTest registration. Move-only RAII reservation releases quota on scope exit, cancellation/reset and move-assignment, preventing leaks in ordinary error paths; synthetic 6 GiB reservation covered.
- Compiled and ran equivalent standalone C++17 source with Linux GCC `-O2 -Wall -Wextra -Werror`: `UPLOAD_QUOTA_LEASE_OK`. Not a checkout-wide CTest, WindowsStore x64 build, or Xbox test.
- Caller must serialize access and ensure quota outlives leases. Not integrated into HTTP/storage; no actual disk-space measurement, persistent crash recovery, LAN service, or game execution. Next: safe handle-based staging and trusted disk budget accounting.

## 2026-11-20 — XEXP regex fix
- Fixed PowerShell regex to actually detect `patch_file_path` in `[main]`; reject orphan `patched_file_path`. Commits `680d44d`, `c75be82`. Verified statically only, no PowerShell runtime available. Confirmed private XEX SHA-256 locally; no codegen or gameplay claim.


## Files agent — 2026-11-20: concurrent reservation budget
- Added `src/uwp/files/concurrent_upload_budget.h` and independent regression `concurrent_upload_budget_test.cpp`. Mutex serializes capacity/reservation updates; move-only leases release reservations on scope exit; shared ownership prevents use-after-free when the budget owner is destroyed before a lease. 64-bit synthetic 6 GiB and UINT64_MAX boundaries, capacity shrink and 12-thread contention are covered in test source.
- Registered CMake/CTest target with Threads::Threads. **Source and CMake published to GitHub; test execution, integrated CTest, WindowsStore x64 build and Xbox validation NOT performed in this run.** This is per-process accounting only, not actual filesystem free-space enforcement or crash recovery.
- Next: trusted free-space probing with reserve margin; wire reservation to durable staging, cancellation and HTTP sessions; reconcile persisted staged files on startup. Keep Start Game disabled until real game runtime.

### 2026-11-20 16:24 BRT
- `e5d981c`: bootstrap da imagem XEXP via XenonRecomp antes da análise de jump tables; comportamento baseado no README upstream, ainda sem execução em PowerShell ou codegen real.


## Files agent — 2026-11-20: trusted disk free-space policy
- Added `src/uwp/files/disk_budget_policy.h` and `disk_budget_policy_test.cpp`; registered dedicated CTest target. Computes a conservative new-upload capacity from trusted volume free bytes, minimum reserve and percentage reserve with overflow-safe uint64 arithmetic. Existing staging is already reflected in free bytes and is not double-counted.
- **Executed standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror`: `DISK_BUDGET_POLICY_OK`.** This was a local source-equivalent test, NOT checkout-wide CTest, WindowsStore x64 or Xbox execution.
- Not integrated with a real UWP free-space API, active leases or HTTP handlers. Must query actual free bytes immediately before reservation and reconcile staged files on restart; concurrent writes and other apps can still consume space. No gameplay enabled.

## 2026-11-20 — XEXP image freshness
- 3686c65: refuse stale patched XEX before jump-table analysis; verified private source XEX SHA-256 locally, no commercial payload committed. PowerShell and actual XenonRecomp codegen remain untested/unavailable.


## Files agent — 20/11/2026: volume capacity probe
- Adicionados `volume_budget_probe.h` e teste C++17, com leitura de espaço disponível no diretório de staging fornecido e aplicação da margem de segurança; CMake/CTest registrado.
- GCC Linux standalone equivalente: `VOLUME_BUDGET_PROBE_OK`. Sem CTest do checkout, WindowsStore x64, Xbox ou portal HTTP.

## 2026-11-20 — verificação de saída
- 8a5ab10: recusa declarar CODEGEN_COMPLETED se C++ pré-existente não foi criado ou alterado nesta execução; conferidas assinaturas de CLI upstream. Ainda sem execução PowerShell/codegen real.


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


- 2026-11-20 (files): add fail-closed upload recovery reconciliation and synthetic CTest fixture; source committed, test execution pending, no LAN/Xbox claim.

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

## 2026-11-21 — Files: LAN token codec
- Added C++17 `lan_token_codec.h` using Windows CNG `BCryptGenRandom` (no insecure RNG fallback), 256-bit lowercase-hex encoding and strict fail-closed decoding.
- Added standalone regression test and CMake/CTest target; **tests not executed in this run**. WindowsStore x64, Xbox hardware, HTTP integration and gameplay remain unverified.


### 2026-11-21 — FRONTEND/FILES: primeiro fluxo integrado de gerenciador Xbox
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

## 2026-11-21 — diagnóstico de processamento XEX
- Confirmado no código upstream XenonUtils o suporte implementado para criptografia normal e compressão básica XEX2; evita pressupor necessidade de extrator separado. SHA-256 da mídia privada conferido novamente. Nenhuma execução de ferramenta de recompilação, geração C++, build ou teste de hardware realizada.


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

- 2026-11-21 Files: `recovery_plan.h` + teste C++17/CTest; política conservadora de recuperação de uploads interrompidos. Teste isolado GCC 17 PASS; CTest integrado, MSVC e Xbox não executados.

## 2026-11-21 — Files: validação de Content-Range retomável
- Adicionados `src/uwp/files/content_range.h` e `content_range_test.cpp`; CMake registra alvo CTest independente.
- Teste isolado Linux GCC C++17 com warnings como erros, ASan e UBSan: `CONTENT_RANGE_TEST_OK` (sem assets comerciais).
- Rejeita range malformado, overflow uint64, total divergente, offset não sequencial e corpo acima de 4 MiB; suporta valores superiores a 5 GiB.
- **Não** é servidor HTTP, escrita durável, build UWP ou teste Xbox. Integração de rede/staging permanece pendente.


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

## 21/11/2026
- Adicionado verificador de metadados XEX2 (`scripts/inspect_xex_metadata.py`) e testes sintéticos, para conferir identidade da mídia antes da recompilação privada.
- Hash, Title ID e Media ID da mídia materializada conferidos em container; sem extração, codegen ou compilação do jogo. Git HTTPS indisponível por DNS.


## Files agent — 2026-11-21: cancelamento cooperativo do pump
- `src/uwp/files/upload_chunk_pump.h`: callback opcional de cancelamento verificado antes de cada leitura e antes de cada gravação; novo resultado `PumpResult::cancelled`. A assinatura anterior permanece compatível.
- `upload_chunk_pump_test.cpp`: regressões para cancelamento antes do I/O, entre blocos e entre leitura/gravação; CMake já registra o teste existente.
- **Código e testes publicados, execução ainda não comprovada nesta rodada.** Não há listener LAN nem integração de cancelamento ao socket/arquivo; em falhas/cancelamento o adaptador futuro deve truncar/descartar o chunk parcial antes de permitir retomada, pois o pump não desfaz gravações.
- Próximo: adaptador de staging UWP com handles exclusivos, flush durável, rollback e cancelamento coordenado; depois handler HTTP autenticado e validação WindowsStore x64/Series S.

## Files agent — 2026-11-21: atomic chunk transaction contract
- Added `src/uwp/files/upload_chunk_transaction.h` and regression test: accepts only the expected durable offset, pumps at most 4 MiB with 64 KiB memory, publishes progress only after complete success, and invokes rollback on read/write/cancel failures. A failed rollback is explicitly quarantined via `rollback_failed`; callers must not resume.
- CMake/CTest target: `wos_upload_chunk_transaction`. Publication is not evidence of compilation; WindowsStore x64, AppContainer, actual storage truncation/fsync, authenticated HTTP and Series S remain unverified.
- Next: implement an AppContainer StorageFile adapter with verified truncate + flush semantics and test interruption/restart; keep LAN listener and Start Game disabled until their independent gates pass.

## Spider runtime — 2026-11-21: XEX execution-info overlap validation
- Prevented metadata parser from accepting an execution-info offset pointing into the optional-header directory; added three synthetic regression cases. Isolated Python regression passed and private original XEX identity revalidated. No XenonRecomp build/codegen or Xbox execution.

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
- Added `relative_path_gate.h` and synthetic `relative_path_gate_test.cpp` for bounded UTF-16 relative paths (16 components, 2048 units), rejecting traversal, empty segments, Windows device names and separators. Portable GCC test with a simplified local name-validator stub passed; exact repository dependency and CTest/WindowsStore builds remain unverified. Not wired to LAN/filesystem.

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


## 2026-12-20 — toolchain e pipeline de recompilação
- Corrigidos `scripts/verify_repo.py` (tab literal), fixture de `test_inspect_xex_metadata.py` e expectativa de `upload_chunk_pump_test.cpp`; suítes locais passam pela primeira vez.
- Novo `scripts/build_xenon_toolchain.sh` (XenonRecomp `ddd128b` fixado, clang 18).
- Novo `tools/xenon_config/` (`wos_config_gen`, scanner das funções auxiliares, emissor TOML e testes).
- Novos `scripts/make_synthetic_ppc_elf.py`, `scripts/recompile_pipeline.py` e `tests/test_recompile_pipeline.py`; teste CTest opcional `wos_synthetic_recomp_e2e`.
- Workflow: job `xenon-toolchain-e2e`; jobs Windows/UWP corrigidos e CI todo verde (run 50689736543).
- Documento `docs/RECOMP_PIPELINE.md`.


## 2026-12-20 — primeira recompilação real e boot probe
- Pipeline: limpa saídas antes do XenonRecomp; `--compile-check` paralelo; novo modo `boot-probe`.
- Novos `scripts/gen_import_stubs.py` e `tools/boot_probe/` (host Linux, kernel mínimo com 20 imports, relatório de onde o boot para).
- Host sintético e boot probe semeiam o FPSCR com `loadFromHost()`.
- Boot probe: `kernel_objects.cpp` (threads, eventos, semáforos, mutex, esperas, seções críticas, SetThreadName), `kernel_files.cpp` (arquivos somente leitura via `WOS_GAME_DIR`), `DbgPrint`/`_vsnprintf`, `VdIsHSIOTrainingSucceeded`.
- Boot probe: GPU mínima (`pm4.h` + teste `wos_pm4`, `pm4_runner.cpp`, `kernel_gpu.cpp`, `wos_mmio.h`), PCR com thread atual, diagnóstico de chamada indireta para ponteiro nulo.
- Boot probe: APCs de conclusão de I/O entregues em esperas alertáveis, evento de leitura sinalizado, estatística de leituras por arquivo.

## 2026-12-21 — Limites das funções com switch
- Causa do ponteiro nulo de `ARG_FROM_STATE`: o XenonRecomp encerrava funções sem `.pdata` no primeiro `bctr` e gerava os casos do switch como `return`, então funções como sub_823EC5A0 devolviam lixo e o compilador do script de IA (SLIM) perdia nomes de estados.
- `scripts/recompile_pipeline.py game` agora lê o código gerado, une os pedaços de cada função com caso fora dela e grava `functions = [...]` no TOML, repetindo até zerar (122 funções, 0 switches para fora). `--keep-switch-splits` desliga.
- Testes novos em `tests/test_recompile_pipeline.py`; duplicata de `ImportStubTests` removida.
- Boot: passa do script de IA sem crash e pede `D:\packs\globaltext_ENGLISH.XEPACK`. Nada do jogo entrou no Git.

## 2026-12-21 — Primeira troca de quadro
- Boot probe: `VdSwap` (pacote PM4_XE_SWAP no ring), `VdGetSystemCommandBuffer`, `VdGetCurrentDisplayInformation`, `VdSetDisplayMode`, `VdInitializeScalerCommandBuffer`, `VdPersistDisplay` e `RtlFillMemoryUlong`.
- Com `GLOBALTEXT_ENGLISH.XEPACK` (cópia própria, fora do Git): 75 draws, 1 quadro apresentado; o próximo arquivo pedido é `D:\packs\spidermanlogo.XEPACK`.
- Com `SPIDERMANLOGO.XEPACK` (cópia própria): 179 draws, 3 quadros; próximo arquivo pedido `D:\packs\MEGACITY.XEPACK`.

## 2026-12-21 — Sincronização CPU/GPU e a cidade
- `pm4.h`: espelho dos registradores SCRATCH na memória, interrupção por máscara de CPUs, histograma de opcodes desconhecidos e detalhe da última espera expirada; testes novos em `pm4_test.cpp`.
- `kernel_gpu.cpp`: registradores por MMIO compartilhados com o CP, tratador de interrupção com o número de CPU (PCR+0x10C), status de vblank (0x1951) ligado a cada vblank, contagem de registradores acessados.
- `scripts/recompile_pipeline.py game`: `switch` dos jump tables passa a usar os 32 bits baixos do índice (512 switches); teste novo.
- Com MEGACITY e 17 blocos da cidade (cópia própria, fora do Git), o jogo fica no laço lendo o controle, ~10.500 draws e 121 quadros, sem crash.

## 2026-12-21 — Quadros capturados, som ligado e fim do falso "disco sujo"
- Boot probe: captura de quadros (`xenos_texture.h`, game-agnóstico: fetch constants, endereço tiled do Xenos, DXT1/3/5 e formatos simples, PNG). `WOS_DUMP_FRAMES` + `WOS_DUMP_DIR` gravam texturas de cada quadro e uma folha de contato. Vista a tela de carregamento (arte do Homem-Aranha, texto "LOADING").
- PM4: `SET_CONSTANT`/`SET_CONSTANT2`/`SET_SHADER_CONSTANTS`/`LOAD_ALU_CONSTANT` e opcodes sem efeito na GPU nula; ganchos de draw e swap.
- Novo `kernel_audio.cpp`: driver de áudio nulo (callback a cada 5,33 ms, quadros aceitos e descartados).
- `XamNotifyCreateListener` devolve um handle real (com 0 o som se desligava e a fila de mensagens enchia).
- Threads recebem o número do processador da máscara de criação e de `KeSetAffinityThread` (PCR+0x10C); o motor de som junta um worker por núcleo numa barreira e travava com todos no CPU 0.
- `RtlUnicodeToMultiByteN`/`RtlMultiByteToUnicodeN` implementados: o jogo monta nomes de arquivo em UTF-16 e o stub deixava lixo da pilha no nome, o carregador assíncrono falhava e o jogo mostrava o erro de disco sujo.
- `NtReadFileScatter`, `RootDirectory` em `OBJECT_ATTRIBUTES`, rastro de leituras por arquivo; `WOS_TRACE_OPEN`, `WOS_TRACE_ODD_OPENS` e `WOS_TRACE_IMPORT` mostram a cadeia de chamadas do jogo.
- Pipeline: divisões inteiras protegidas (PPC não gera exceção em divisão por zero, x64 sim; 2271 divisões) e saída do boot probe lida com `errors="replace"`.
- Estado: o carregamento termina e o jogo pede os bancos de som (`init.bnk`, `common*.bnk`) dentro de `sound\soundsrc_rvb.pck`; sem o conteúdo real desse arquivo fica na tela de carregamento. Nada do jogo entrou no Git.

## 2026-12-21 — Bancos de som, controle simulado e instruções VMX
- Com os primeiros 239 MB de `sound\soundsrc_rvb.pck` (cópia própria, fora do Git) o jogo lê o índice e todos os bancos de som.
- Boot probe: controle simulado (`WOS_PRESS_BUTTONS="start@50,a@60"`), perfil local conectado (`XamUserGetSigninState`, `XamUserGetXUID`, `XamUserGetName`, `XamUserReadProfileSettings`), fila de notificações (`XNotifyGetNext`, `XamShowSigninUI`), `XMACreateContext`.
- START na primeira tela abre o menu (ícones dos botões); o segundo START começa um jogo novo e carrega `ACT3` e `ACT3_MIDNIGHT`.
- Pipeline: `patch_vmx_traps` troca os `__builtin_debugtrap()` do XenonRecomp (`vpkd3d128`, `vupkd3d128`, `blrl`) e preenche instruções que ele pulava sem gerar código (`vrfip128`, `vcmpgtsw.`, `vcmpgtsh`, `vsel128`, `vslh`/`vsrh`/`vsrah`, `vspltish`, `vnor128`, `vcfpuxws128`, `frsqrte`) com `tools/recomp_support/wos_vmx_ext.h`. No jogo: 22 travas e 238 instruções.
- `WOS_TRACE_READS=n` e `WOS_GPU_WATCH=1` (estado do processador de comandos a cada 5 s).
- Estado: depois de carregar a fase, a CPU espera marcadores da GPU que estão em buffers de comando ainda não enviados à fila; a investigar.

## 2026-12-21 — Memória física com duas janelas e a cidade desenhada
- Boot probe: 0xA0000000 e 0xC0000000 agora são a mesma memória física (memfd compartilhado). O Direct3D do jogo escrevia buffers de comando por uma janela e o worker lia pela outra; com isso a GPU parava logo depois de carregar a primeira fase.
- Barreiras: `lwsync`/`eieio` viram barreira do compilador e `sync` barreira completa (1.873 que o XenonRecomp deixava sem código).
- `XamShowDeviceSelectorUI` (escolhe o HD) e `XamShowMessageBoxUI` (responde o botão em foco, texto no log) completam o XOVERLAPPED.
- Resultado: depois do START, numa das execuções a GPU desenha a cidade (1.316 draws, 36 texturas por quadro: prédios, árvores, céu), estável por 300 s a ~30 quadros/s. Outra execução parou numa tela de 247 draws; o tempo dos botões simulados ainda muda o caminho.
- Roadmap: cache de shaders e upscaling, pedidos para depois do desenho real.

## 2026-12-21 — Caminho até a cidade mais repetível
- PM4: um pacote publicado só em parte no ring espera o resto (o read pointer não passa mais do write pointer). Antes o rptr gravado na memória passava do wptr, o driver achava o ring cheio e esperava espaço para sempre. Teste novo em `pm4_test.cpp`.
- `XamAlloc`, `XamContentGetDeviceData` (HD de 20 GB), `XamContentCreateEnumerator`/`XamEnumerate` (sem saves), `XamCreateEnumeratorHandle`/`XamGetPrivateEnumStructureFromHandle`.
- Com START, START: 2 de 3 execuções chegam na cidade em 200 s; a terceira ainda estava na tela LOADING (o tempo de carga varia).
- Spin locks (`KfAcquireSpinLock`, `KeAcquireSpinLockAtRaisedIrql` e liberações) e IRQL por thread implementados: os stubs deixavam duas threads no código do ring do driver ao mesmo tempo.
- Com isso 3 de 4 execuções passam do carregamento; numa delas, depois de ~200 s, o quadro tem 3.982 draws e 209 texturas, entre elas os uniformes vermelho e preto do Homem-Aranha, ruas e prédios (o personagem na cidade).

## 2026-12-21 — Início do desenho de verdade
- Plano em `docs/RENDER_PLAN.md`. Base dos shaders: XenosRecomp (MIT), só o recompilador para HLSL.
- Boot probe: `WOS_DUMP_SHADERS` grava os containers de shader da memória do jogo (1.300 distintos); 893 viram HLSL.

## 2026-12-21 — Quadro gravado e shaders do quadro compilando para D3D12
- PM4: `IM_LOAD`/`IM_LOAD_IMMEDIATE` passam a registrar o microcódigo de VS/PS; `DRAW_INDX`/`DRAW_INDX_2`
  expõem draw initiator e buffer de índices. Testes sintéticos novos em `pm4_test.cpp`.
- Formato WCAP1 (`tools/boot_probe/wcap.h`, teste `wcap_test.cpp`) e gravação no probe
  (`WOS_CAPTURE_FILE` + `WOS_CAPTURE_FRAME`/`WOS_CAPTURE_AFTER`); leitor `tools/render/wcap.py` com testes.
- Modo WOS do XenosRecomp (`tools/render/xenosrecomp-wos.patch`), cabeçalho `wos_xenos_common.hlsli`
  e ferramenta `xenos_hlsl` (container ou microcódigo puro).
- Com a cópia do usuário: quadro da cidade gravado (1.317 draws, 44 shaders); os 44 shaders viram
  DXIL e SPIR-V com o DXC compilado do fonte. Imagem ainda não desenhada (falta EDRAM/resolve).

## 2026-12-21 — Tiling preditivo, reprodutor Vulkan e queda no carregamento
- `pm4.h`: `SET_BIN_MASK`/`SET_BIN_SELECT` e pacotes predicados (estado de render e draws); pacotes
  visíveis à CPU sempre rodam (honrar neles derrubava o jogo ao carregar a fase).
- Som: `XAudioGetVoiceCategoryVolumeChangeMask`/`XAudioGetVoiceCategoryVolume` agora escrevem a saída
  (o stub genérico deixava lixo na máscara, e o motor de som chamava callbacks inválidos).
- Probe: chamada indireta para endereço sem função mostra alvo, retorno e registradores
  (`WOS_MISS_DUMP=n` despeja a memória apontada por rN); queda por ponteiro nulo mostra quem chamou.
- `tools/render/wcap_replay.cpp` + `compile_capture_shaders.sh` + `wos_rectlist_gs.hlsl`: reprodutor
  Vulkan de quadros gravados (primeira imagem ainda escura; ver docs/RENDER_PLAN.md).
- CI: job novo compila o XenosRecomp com o patch WOS e o reprodutor (sem dados do jogo).

## 2026-12-21 — Desenho em Direct3D 12
- `tools/render/wcap_replay_d3d12.cpp`: a mesma reprodução de quadros em Direct3D 12, a API do host
  UWP do Xbox, com o modelo de ligações de `wos_xenos_common.hlsli` (b0 constantes do estágio, b1
  WosState, t0 memória do console, tabelas de texturas e samplers), PSOs em cache, resolves como
  cópias (as faixas da tela nas suas linhas), profundidade como textura R32, leques convertidos em
  listas e o eixo y do Direct3D. Opção CMake `WOS_BUILD_REPLAY_D3D12`.
- `tools/render/replay_smoke.py`: quadro sintético (sem arquivos do jogo) com shaders escritos à mão;
  o CI desenha com WARP (rasterizador por software da Microsoft) e confere a cor do resultado. A
  versão Vulkan passa no mesmo teste aqui.
- `replay_common.h`: formato da captura, registradores e o bloco de constantes, comuns às duas versões.

## 2026-12-21 — Desenho ao vivo e pré-carregamento de shaders
- `WOS_LIVE_DIR=dir` (+ `WOS_LIVE_EVERY=segundos`, padrão 10): o probe grava um quadro inteiro a
  cada intervalo enquanto o jogo roda (`live_<quadro>.wcap`), e pula quando 2 quadros ainda esperam.
- `tools/render/wos_live.py`: desenha cada quadro gravado assim que aparece (wcap_replay) e guarda
  os shaders num cache por microcódigo: cada shader é traduzido para HLSL e compilado para SPIR-V
  (Vulkan) e DXIL (Direct3D 12) uma única vez. É o pré-carregamento de shaders: a próxima rodada,
  e depois o build UWP, já começam com eles prontos. Na primeira rodada: título, "PRESS START" e a
  tela de carregamento, 24 quadros, cerca de 2 s por quadro desenhado.
- `wcap::Writer` pode gravar um quadro depois do outro (reabrir zera ids, memória e contagens).

## 2026-12-21 — Primeiro quadro completo e faixas da tela
- `EVENT_WRITE_EXT` é o opcode 0x5A (0x59 é `EVENT_WRITE_CFL`): sem os extents, o D3D só desenhava
  a faixa de cima da tela; agora a GPU informa tela inteira e os draws rodam em todas as faixas.
- Interrupções da GPU e o vblank só entram num processador sem thread em IRQL ≥ DISPATCH (como no
  console) e chegam por fila em thread própria: o handler de vblank lia um callback trocado pela
  metade e o jogo caía ao carregar a fase.
- TLS estática por thread: o compilador do jogo acessa `__declspec(thread)` pelo ponteiro em PCR+0,
  que estava zerado, então todas as threads usavam o endereço 0 como TLS e corrompiam o estado umas
  das outras (quedas aleatórias ao carregar a cidade). Agora cada thread recebe uma cópia do modelo
  do cabeçalho TLS do XEX (64 slots, 16 bytes). Com isso o jogo roda a cidade por minutos.
- Interrupções da GPU voltam a rodar na thread do processador de comandos (a fila em thread própria
  fica em `WOS_ASYNC_IRQ=1`); chamada indireta para fora do código recompilado agora é nomeada.
- `WOS_GUARD_NULL=1` protege os primeiros 64 KB como no console, e a falha lista a cadeia de chamadas.
- Reprodutor: formatos de EDRAM com os mesmos bits (2_10_10_10_FLOAT e o AS_16_16_16_16, 8888 e
  8888_GAMMA) usam o mesmo alvo, e cada faixa da tela é copiada para as suas linhas da textura
  final (o endereço de destino desce a cada faixa). Com isso o primeiro quadro de jogo sai inteiro,
  com o ajuste de luz e a dica na tela.
- `wos_vfetch`: depois da troca de endian, o primeiro componente de um vértice fica nos bits baixos
  (byte baixo no 8888), como no console; o shader desfaz com o swizzle (dados 8in32 saem como
  y, x, w, z). Com isso posições compactadas, pesos e cores ficam certos: o Homem-Aranha sai inteiro
  e animado, a rua e o parque aparecem no lugar certo e a tela de carregamento mostra a faixa e o
  ícone do botão.
- `NtPulseEvent` libera as threads que já esperavam (antes ligava e desligava o evento na hora, e
  quem esperava podia perder o aviso). `WOS_TRACE_IMPORT_SKIP=n` pula as n primeiras chamadas.
- Em aberto: em parte das rodadas a tela de carregamento do ACT3 não sai (o jogo não lê o controle
  nela); em outras a cidade é desenhada por trás dela. As leituras de arquivo são iguais nos dois casos.
  Na trava, uma thread de jobs carrega recursos esperando cercas da GPU uma a uma (o ritmo de 30
  quadros por segundo está certo).
- `lwarx`/`stwcx.` estritos: o pipeline reescreve as reservas para `WOS_LWARX*`/`WOS_STWCX*`
  (`tools/boot_probe/reservation.cpp`), e a escrita condicional só vale se nenhuma outra escrita
  condicional tocou o endereço desde a leitura (um compare-and-swap aceitava o caso ABA).
- `mftb` passa a contar a 50 MHz (a frequência que `KeQueryPerformanceFrequency` informa) em vez do
  TSC do PC: o jogo mede com ele a fase do vblank ao apresentar um quadro e os tempos de espera.
- Reprodutor: resolve de profundidade (mapas de sombra, profundidade para passes seguintes) vira
  textura R32F; `xenos_hlsl` não emite mais busca de vértice sem componentes buscados (dois shaders
  de vértice falhavam ao compilar).
- Reprodutor: alvos com altura planejada pelo quadro todo, duas passadas (texturas que o quadro lê
  antes de resolver), `--stop`, dump dos alvos. Primeiro quadro completo correto: tela de dica de
  carregamento com texto; prédios da cidade com texturas e janelas acesas em quadro de fundo.

## 2026-12-21 — Console simulado no Windows (memória, falhas, tempo limite)
- `tools/boot_probe/guest_memory.{h,cpp}`: os 4 GB do console e os espelhos em 0xA0000000/0xC0000000
  agora também no Windows (VirtualAlloc2 + MapViewOfFile3 sobre placeholders; variantes FromApp no
  UWP). Teste `wos_guest_space` roda no Linux e no Windows do CI.
- `boot_probe_main.cpp`: no Windows, falhas vêm de um vectored exception handler (endereço do console
  quando cai na memória dele) e o tempo limite é uma thread; o caminho Linux (sinais, `alarm`) fica
  como estava. `kernel_files.cpp` não usa mais `strcasestr`.
- Todos os arquivos do probe passam a compilar com mingw-w64 contra o código gerado (o código do jogo
  continua privado, então o executável Windows só é montado no PC da pessoa usuária).

## 2026-12-21 — Desenho contínuo e janela no Windows
- `D3D12Renderer` (`tools/render/wos_d3d12_renderer.*`): desenhista D3D12 que mantém estado entre
  quadros, cache de shaders pelo microcódigo com fila `pending/`, `present()` com proporção mantida.
  `wcap_replay_d3d12` passa a usá-lo (`--cache`, `--repeat`, `--present`).
- Probe: entrega de quadros em memória a um host (`wos_frames.h`), só registradores escritos e só
  blocos que mudaram; 30 quadros por segundo gravados (0,4 MB cada). `WOS_SINK_TEST=1` mede isso.
- Controle: `XamInputGetState` lê o controle do host (botões, gatilhos e analógicos), mais os
  apertos programados de `WOS_PRESS_BUTTONS`.
- `tools/host/wos_play_win32.cpp` (alvo `wos_play` em `tools/boot_probe`): o jogo numa janela do
  Windows. CI: `wos_play_test` (sem o jogo) no WARP, verde. Ainda não rodado com o jogo.
- `wos_live.py --pending`: traduz os shaders que o host encontrou pela primeira vez.
- `tools/host/wos_play_common.h` (fila de quadros e laço de desenho comuns) e
  `tools/host/wos_play_uwp.cpp` (Xbox/UWP: CoreWindow, Windows.Gaming.Input, pasta LocalState).
  CI compila `wos_play_uwp_test`, sem empacotar.
- Windows: VirtualAlloc2/MapViewOfFile3 procurados em kernelbase.dll; falhas pelo filtro de exceção
  não tratada (drivers tratam as próprias).


## 2026-12-22 — Carregamento depois do New Game
- Causa do travamento no carregamento (e, no Windows, logo após o New Game): o callback do D3D que fecha
  cada quadro (escreve um scratch, `INTERRUPT`, espera a CPU zerar) é predicado para a primeira faixa
  da tela. O probe rodava o `INTERRUPT` nas 3 faixas, a CPU enfileirava o mesmo quadro 3 vezes, as
  cópias reescreviam uma fence antiga (0x13A7 voltando a 0x13A3) e a tarefa 45 do jogo esperava para
  sempre. Agora `INTERRUPT` e `WAIT_REG_MEM` seguem as faixas (`WOS_PM4_IRQ_ALL_BINS=1` volta ao antigo).
  Com isso o carregamento roda a 15 quadros/s e a fila da GPU não acumula.
- Esperas da GPU giram com `yield` antes de dormir: dormir 100 µs por consulta custava um tick do
  agendador por callback (até 15,6 ms no Windows).
- Diagnóstico: `WOS_RING_LOG=1` (fences que voltam, buffers indiretos mais repetidos, duração das
  esperas, interrupções predicadas), `WOS_RING_DUMP=pasta` (grava ring e buffers quando uma fence
  volta), `WOS_PEEK`/`WOS_PEEK_TABLE`, `WOS_XMA_WATCH`, `WOS_SINK_TEST=2` (consumidor lento).
- Próxima parada no Linux: o jogo pede `L08X1.XEPACK` e `Act1_Prelude_Intro.XEPACK`, que não estão na
  cópia de teste, e espera por eles.
- Segunda parada no carregamento (tela "Loading" com dica, no PC do usuário e aqui): o ouvinte de
  notificações do sistema de som pede só a área do music player e só tira as notificações dessa área.
  O probe entregava a ele também as de sign-in (área do sistema), que ficavam na fila e deixavam o evento
  sempre sinalizado; a thread que também esvazia a fila de comandos de som girava nele para sempre, a
  fila enchia e a linha principal esperava vaga. Agora cada ouvinte recebe só as áreas que pediu
  (bits 25..30 do id). Aqui o carregamento segue sem travar por 200 s, esperando só pacotes que faltam
  na cópia de teste.
- Primeira cena de jogo no PC do usuário (22c/22d): o Homem-Aranha balançando na cidade, a 1–2 quadros/s,
  com partes pretas (centenas de draws sem shader) e o programa fechando sozinho depois de uns 100 s sem
  linha no registro. 110 shaders novos da pasta `pending` dele traduzidos (0 falhas).
- `wos_play` mede onde vai o tempo de cada quadro (leitura, memória, texturas decodificadas na CPU,
  draws, espera da GPU, apresentação) e a memória em uso, e o registro ganha uma linha para qualquer
  exceção não tratada e para `std::terminate`.
- Registro do pacote 22e: 0 draws sem shader; o tempo de cada quadro da cidade vai para gravar os draws
  (0,1 a 3,6 s) e copiar memória (~150 ms). Causa principal nos draws: o cache de shaders calculava o
  SHA-1 do microcódigo e lia o arquivo `.dxil` do disco para cada shader de cada quadro. Agora lembra
  por microcódigo. O hash dos blocos de memória passou a ler 8 bytes por vez. O registro mostra também
  quantos MB de memória mudaram por quadro.
- O fechamento foi uma chamada indireta do sistema de som (0x82A1C2E0) para um objeto cuja tabela de
  métodos aponta para 0xB5B28FE8, que não é código; ainda sem reprodução aqui.
- Fechamento depois de ~90 s no primeiro nível: reproduzido aqui com os pacotes ACT1_PRELUDE_INTRO e OUTRO
  que o usuário mandou (2 de 2 tentativas, também num núcleo só). Sempre na thread que processa os
  comandos de som (82A32418 → 82A1F810), com objetos da faixa 0xB5B4xxxx cuja tabela de métodos virou um
  ponteiro de lista livre do heap: um objeto de som usado depois de liberado.
- Corrigido no caminho: `NtFreeVirtualMemory` com MEM_DECOMMIT agora zera as páginas (o jogo devolve e
  pede de novo os mesmos endereços, e no console elas voltam zeradas). Não resolveu o fechamento sozinho.
- Descartado: a placa de vídeo emulada só escreve nas páginas de fences, scratch e extents
  (`WOS_GPU_WRITES=1` lista as páginas); chamar o callback de áudio como DPC trava o boot (o callback espera
  outros objetos, então roda numa thread).
- Diagnóstico novo: pilha da thread na falha de chamada indireta, `WOS_VM_LOG=1`.
- Causa do fechamento achada e corrigida: o `memset` do jogo (sub_82B25FE0) foi cortado em três pela
  recompilação, porque termina num retorno condicional (`bdzlr`) e o XenonRecomp começou uma "função" nova
  logo depois. Com 2 ou 3 bytes no fim, só o primeiro era zerado. Os bitsets do sorteio de variações de
  som (2 bytes para até 8 variações) começavam com lixo do heap, o sorteio marcava todas as variações como
  indisponíveis, andava muito além da tabela e escrevia bits por cima de vozes de som vivas; a voz
  destruída depois chamava um ponteiro estragado. O pipeline agora faz toda função que termina num
  retorno condicional continuar na função seguinte (`fallthrough_tails`, 2 casos no jogo, os dois no
  memset). Aqui o primeiro nível rodou 580 s (17.373 quadros) sem fechar, contra ~90 s antes.
- Ferramentas de depuração do heap de som: `WOS_HEAP_WATCH=1` (alocações, sobreposições, campos das vozes,
  sorteio de variações) e, só num build com `-DWOS_STORE_WATCH`, um vigia de escritas que aponta a função
  que escreveu num campo vigiado.

### Teste do 22g no PC e tradução de shaders no Windows (22/12/2026)
- 22g no PC: depois do New Game a fase carrega e não fecha mais por falha. A rodada ainda acabou com
  `IMPORT BUDGET EXHAUSTED`: o `wos_play` herdava do probe o limite de 2.000.000 chamadas a imports sem
  implementação, e o jogo chama `NtYieldExecution` (era stub) milhões de vezes enquanto espera outras threads.
  Agora `NtYieldExecution` cede o processador de verdade, e os hosts (`wos_play`, UWP) passam limite 0
  (sem limite). O probe continua com 2.000.000 por padrão.
- Medido no PC na fase: menos de 2 quadros por segundo; o tempo vai no renderizador D3D12 do host (cerca de
  60 ms comparando e enviando ~150 MB de memória por quadro, 100 a 500 ms gravando ~2.500 draws, 50 a 250 ms
  esperando a GPU).
- `xenos_hlsl` compila com o g++ do MinGW (Strawberry): o patch do XenosRecomp dá nome às três structs
  anônimas em unions locais, que o GCC recusa. `wos_live.py --pending ... --dxil-only` traduz com o DXC do
  Windows SDK, que não tem SPIR-V. Testado no PC com os 172 shaders do `pending`: 172 traduzidos, nenhum erro.

## 0.8.0 (31/12/2026)
- Launcher (PC e Xbox): quadros por segundo agora em 30, 60, 90 e 120. Com 90 e 120 o sinal de tela do
  console vai a 180 e 240 por segundo (o jogo desenha um quadro a cada dois). 90 e 120 são experimentais:
  entraram a pedido dos usuários e **não foram testados**, por limitações do computador usado para
  desenvolver. Na primeira vez que a pessoa escolhe um deles, o launcher mostra um aviso (guardado em
  `fps_told`), e a descrição da opção explica o risco. O peso para a placa de vídeo leva em conta os quadros.
- Risco conhecido: se alguma parte do jogo contar sinais de tela em vez de tempo real, ela corre mais rápido
  a 90 e 120. O modo de vídeo continua dizendo ao jogo que a tela é de 60 Hz, como já acontecia com 60.
- README: passo a passo para preparar a pasta do jogo e a versão testada; licença MIT e avisos de terceiros.
- Pacote do Xbox: versão 0.8.0.0.
