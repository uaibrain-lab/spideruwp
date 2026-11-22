# Interface Xbox e transferência — requisito permanente

**Escopo:** Spider-Man: Web of Shadows (Xbox 360) em Xbox Series S UWP x64, não outro jogo Spider-Man. Este documento define uma parte obrigatória do produto final, sem desviar a prioridade da recompilação PPC e do runtime real.

## Origem do requisito
- Uma interface parecida, em organização e ergonomia, com o launcher de GoW III usado pelo usuário.
- Uma área de transferência e gerenciamento inspirada no **conceito** do Jadyx Portal e gerenciador de arquivos.
- O jogo é **um único título**, não há necessidade de biblioteca multi-jogos ou de firmware/keys de Switch.

## Tela inicial e ações exigidas
1. **Iniciar jogo**: só fica habilitado após validar dados necessários, runtime recompilado e pré-requisitos de inicialização; nunca chamar um smoke test D3D12 como se fosse boot do jogo.
2. **Local do jogo**: escolher dentre locais efetivamente autorizados e acessíveis ao AppContainer; persistir a escolha entre reinicializações.
3. **Gerenciador de arquivos**: navegar por pastas permitidas, consultar arquivos e espaço livre; próxima fase: importar/copiar, mover, renomear, excluir com confirmação, verificar integridade e mostrar progresso.
4. **Transferência pela rede (Portal LAN)**: iniciar/parar servidor sob demanda e mostrar endereço acessível no navegador do PC/celular. Prioridade para envio de arquivos grandes por streaming, upload retomável, validação e importação atômica.
5. **Configurações e diagnósticos**: pasta atual, orçamento de memória observado, teste D3D12/ROV, logs, controle e estado do runtime; interface com foco de controle e feedback legível numa TV.

## Restrição real de Xbox UWP
- **Microsoft Learn**: cenários de `FolderPicker` não são suportados em Xbox UWP: https://learn.microsoft.com/en-us/uwp/extension-sdks/uwp-limitations-on-xbox .
- No desktop UWP há `FolderPicker` / `FutureAccessList`, mas usar `FolderPicker` como **único caminho** de configuração impediria a experiência no Xbox.
- A primeira implementação só navega a árvore `ApplicationData.Current.LocalFolder`, que é de propriedade do aplicativo. Guarda a seleção em `StorageApplicationPermissions.FutureAccessList`. Não assume acesso arbitrário a `D:\`, USB, unidade óptica ou compartilhamentos de rede: tais fontes exigem análise específica de permissões e testes reais no Xbox.
- Futuros arquivos enviados por portal devem ser salvos numa área temporária **dentro do AppContainer**, validados e movidos para a pasta escolhida somente depois de completos; isso deve funcionar sem `FolderPicker` nem SDK proprietário.

## Referência técnica: Jadyx
- Repositório acessível: https://github.com/JulianDr14/jadyx
- README descreve **Settings > File manager > Jadyx Portal > Start portal**, acesso por browser na LAN, código de pareamento temporário, limite de tentativas e upload com integridade.
- Arquivos inspecionados: `src/jadyx/storage/network_portal.cpp`, `network_portal.h` e `src/jadyx/library/portal_library.cpp`.
- **Licença declarada nos arquivos inspecionados: GPL-3.0-or-later**. A implementação no Spider UWP deve ser escrita de forma independente; **não copiar** trechos, assets, CSS, interface ou dependências sem revisão jurídica e compatibilidade de licença. Sem chaves de Switch, firmware ou formatos Nintendo.

## Portal LAN — etapas que exigem implementação
- [ ] Servidor HTTP local UWP com capabilities de rede apropriadas, start/stop explícitos, porta e IP reais (não presumidos), somente na LAN.
- [ ] Pareamento por código aleatório de uso único, expiração breve, limitação de tentativas, status e possibilidade de revogar sessões; não logar códigos em produção.
- [ ] Upload por chunks com tamanho máximo configurável e backpressure, hash SHA-256, limpeza de temporários após erro, arquivo final via rename atômico; impedir traversal `..`, symlinks/reparse points, paths absolutos, sobrescrita implícita e arquivos fora da pasta autorizada.
- [ ] Transferências grandes (~5 GiB) sem carregar tudo na RAM; arquivos do usuário não podem ser adicionados ao Git, incluídos no pacote APPX ou enviados para serviços externos.
- [ ] Confirmação para ações destrutivas, relatório de espaço disponível e mensagens de erro claras para o Xbox e navegador.
- [ ] Teste manual em rede local PC/celular + Xbox Series S em Developer Mode. O comportamento de localhost do desktop não é evidência de rede no console.

## Implementado nesta rodada (19/11/2026)
- `uwp/WosLauncherApp.cpp` — **código experimental, ainda não compilado/testado em WindowsStore**: tela XAML construída em código C++/CX, foco de controle, botão Iniciar jogo **desabilitado**, criação de `WebOfShadows` no LocalFolder, navegador de pastas e arquivos próprios, persistência de seleção, botão de teste D3D12 com diagnóstico.
- `CMakeLists.txt`: alvo opt-in `WOS_BUILD_UWP_LAUNCHER=ON` / `wos_uwp_launcher` separado do host sem interface.
- GitHub Actions: job WindowsStore x64 para compilar esse novo alvo; **a existência do job não prova compilação**.
- **Ainda não implementado:** portal LAN real, upload, importação, múltiplas origens USB, cópia/movimentação, remoção, APPX, boot do jogo ou execução em hardware.

## Gates de aceite
- [ ] Compilar e empacotar launcher UWP x64 com SDK público; conferir APPX no Series S.
- [ ] Com controle do Xbox, navegar por pastas autorizadas, selecionar e reabrir a mesma pasta após encerrar/reiniciar.
- [ ] Transferir legalmente um arquivo de teste **sintético** de 5 GiB por LAN com progresso, checksum e falha/reinício, sem exceder RAM. Não é necessário distribuir assets do jogo para demonstrar isso.
- [ ] Somente então habilitar Iniciar jogo mediante integração PPC/ReXGlue e validação de assets legítimos. Nenhuma alegação de gameplay até teste real.

## 2026-11-19 — Agente Files: validação de nomes LAN
- Implementados `uwp/files/safe_filename.h` e `uwp/files/safe_filename_test.cpp`, validador C++17 puro para nomes de arquivo individuais, recusando separadores, traversal, caracteres de controle, nomes de dispositivos Windows, sufixos problemáticos e UTF-16 surrogate. Sem dados de jogos ou dependências pagas.
- CMake registra teste portátil sob BUILD_TESTING; execução sugerida: `cmake -S . -B build-files -DBUILD_TESTING=ON && cmake --build build-files && ctest --test-dir build-files --output-on-failure` (em Windows multi-config usar `-C Debug`). **Testes e compilação não foram executados nesta rodada**; somente código e integração publicados no GitHub.
- Este é um filtro preliminar, NÃO um servidor HTTP nem uma prova de segurança completa. Próximo: verificar diretórios reais e reparse points no momento de abrir, limitar upload e integrar a validação ao handler de escrita; depois implementar streaming/pareamento. Não habilitar início de jogo.

## Files agent — 19/11/2026: upload range gate
- Added `uwp/files/upload_range.h`: pure C++17 validator for strictly sequential resumable upload chunks, maximum 4 MiB per request, uint64 offsets/totals (>5 GiB), overflow, zero-length, overrun and already-completed uploads. No game data.
- Extended existing filename regression binary to cover chunk cases. Spider UWP also replaces `assert` with always-active `CHECK` so Release/NDEBUG cannot silently bypass tests.
- GitHub commits confirm publication, **not execution**: no CTest or WindowsStore x64 build run in this agent environment. Validation is not yet wired to an HTTP handler; no LAN server, authentication, file I/O, disk quota, reparse-point checks, streaming or Xbox deployment claimed.
- Next: implement authenticated handler + staging file with safe open/append and atomic promotion, wire this validator before writes, execute CTest and hardware tests.

## Files agent — 19/11/2026: portable upload session state
- Added a standalone C++17 `upload_session.h` and `upload_session_test.cpp` under the project's own UWP files tree. A state machine binds a validated single filename to a declared 64-bit total (maximum 64 GiB), checks sequential chunk offsets, advances committed bytes **only when the caller explicitly confirms a durable write**, and rejects premature/double finalization, replays and invalid sizes. Existing 4 MiB chunk limit is reused.
- Registered a dedicated CTest executable in CMake. **Executed locally in a Linux C++17 test harness with g++ -std=c++17 -Wall -Wextra -Werror: PASS** (using copies of existing upload_range.h and safe_filename.h). GitHub Actions/WindowsStore x64 compilation and CTest in a checkout are **not verified**.
- This is **NOT** an HTTP portal or filesystem write path. It holds state only in memory; no resume across restarts, authentication, hashing, staging, atomic rename, storage containment, symlink/reparse protection, AppContainer I/O, Xbox packaging or gameplay is claimed. Next: implement a safe staging-file adapter with durable writes and crash recovery, then authenticated LAN transport and Xbox tests.


## 20/11/2026 — gravação de staging portátil (protótipo)
- Novo `uwp/files/staging_file.h` conecta a sessão de upload a um arquivo temporário, grava blocos sequenciais e impede finalização incompleta; teste `staging_file_test.cpp` verifica bytes e rejeição de caminho preexistente.
- GCC C++17 Linux: teste isolado equivalente executado com sucesso (`STAGING_FILE_TEST_OK`); **não é CTest do checkout GitHub**.
- **Não conectar a tráfego LAN não confiável:** verificação de caminho seguida de abertura possui janela TOCTOU, flush de C++ não é fsync, não há contenção de diretório nem promoção atômica, SHA-256, autenticação ou recuperação. Próxima prioridade: adaptador Windows/UWP com handle exclusivo, proteção reparse, flush durável e rename seguro.


## Files agent — 20/11/2026: pairing gate portátil (não é servidor LAN)
- Criado `uwp/files/pairing_gate.h` e teste sintético `pairing_gate_test.cpp`; alvo CTest registrado em CMake.
- Estado de pareamento de um cliente: código de uso único, expiração de até 5 minutos, máximo de cinco tentativas, token de sessão de 32 dígitos hexadecimais, comparação sem retorno antecipado por byte, revogação e rejeição de relógio retrocedendo. A autorização de cada requisição é responsabilidade do futuro handler HTTP.
- **Teste efetivamente executado** em cópia local do código: `g++ -std=c++17 -Wall -Wextra -Werror -O2 pairing_gate_test.cpp -o test && ./test` => `PAIRING_GATE_TEST_OK`. Não é checkout completo do GitHub, nem build WindowsStore x64.
- **Segurança:** o construtor apenas valida o FORMATO dos segredos; não gera aleatoriedade nem mede entropia. O adaptador UWP deverá gerar códigos/tokens usando CSPRNG do SO (por exemplo BCryptGenRandom), proteger a entrega do token, limitar requisições por IP/tempo e não registrar segredos. Não expor o servidor HTTP antes disso; LAN HTTP sem TLS não garante sigilo contra observadores da rede.
- Pendentes: listener HTTP, autenticação por requisição, filesystem Windows/UWP com criação exclusiva, prevenção de reparse, SHA-256, persistência/retomada, promoção atômica, UX e validação Xbox. Botão de iniciar jogo continua bloqueado.

## Files agent — 2026-11-20: bounded HTTP upload header preflight
- Added `uwp/files/http_upload_preflight.h` and synthetic regression test; exact PUT /upload HTTP/1.1, max 8192-byte header, explicit Content-Length/offset/total, duplicate detection, uint64 overflow rejection, and existing 4 MiB sequential chunk gate. Rejects Transfer-Encoding, unknown headers and ambiguous framing. CTest target registered.
- A similar strict-parser prototype was compiled and executed with Linux GCC C++17 (-Wall -Wextra -Werror), yielding HTTP_UPLOAD_HEADERS_TEST_OK. **The exact committed implementation and its CTest target have not yet been executed**; WindowsStore x64 and Series S untested.
- Not an HTTP server: no socket listener, authentication, request-body consumption, SHA-256, durable staging or AppContainer path containment. Do not expose to untrusted LAN traffic until these layers exist. Launch remains disabled until game runtime integration.

## Files agent — 20/11/2026: fail-closed upload promotion gate
- Added `src/uwp/files/upload_commit_gate.h` and regression test to both projects independently; CMake/CTest target added. Policy rejects zero total, incomplete byte count, missing/mismatched SHA-256 evidence, missing durable flush and unverified destination before promotion. Includes >5 GiB and UINT64_MAX synthetic cases.
- Executed standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test locally: `UPLOAD_COMMIT_GATE_OK`. **Not** a full repository checkout/CTest, WindowsStore build or Xbox test.
- This is a pure policy gate, **not** a SHA-256 implementation, filesystem adapter, atomic rename, HTTP listener or proof of verified evidence. Do not trust booleans supplied by clients; only the server-side trusted storage/hash adapter may populate them. Next: integrate SHA-256 + durable Windows/UWP handles, reparse-safe containment and atomic promotion, then LAN listener.


## Files — 2026-11-20: SHA-256 incremental portátil
- Adicionados `src/uwp/files/sha256_stream.h` e `sha256_stream_test.cpp`, C++17 sem dependências; processamento em blocos de 64 bytes, sem armazenar o arquivo em memória. Recusa ponteiro nulo com comprimento positivo, overflow do comprimento SHA-256 em bits e reutilização após `finish`.
- Teste **executado localmente** em Linux com GCC: `g++ -std=c++17 -O2 -Wall -Wextra -Werror sha256_stream_test.cpp -o sha256_test && ./sha256_test` => `SHA256_STREAM_TEST_OK`. Vetores oficiais: vazio, abc em dois chunks e 1 milhão de letras a. O teste local foi feito antes da publicação usando o mesmo conteúdo-fonte, mas não é CTest do checkout GitHub.
- CMake/CTest registrado. **Pendente**: CTest integral, MSVC/WindowsStore x64, integração a arquivo de staging real, hash esperado confiável, persistência de retomada, fsync/FlushFileBuffers, reparse-safe rename, HTTP autenticado e validação no Series S. O hash isolado não autoriza promover uploads nem habilitar gameplay.

## Files agent — 2026-11-20: staged-file SHA-256 verification
- Added `src/uwp/files/verify_staged_file.h` and a synthetic regression test. A closed staging file is read in bounded 64 KiB chunks, hashed server-side with the existing incremental SHA-256, and compared against a supplied expected digest and exact uint64 byte count. Missing, truncated, oversized and mismatched files fail closed. CMake/CTest target registered.
- GitHub source publication confirmed; **CTest, MSVC/WindowsStore x64 and Xbox execution NOT performed in this round**. The test source has not been executed yet.
- The expected digest must come from an authenticated trusted transfer manifest, not untrusted claims. This verifier does not secure path opening, prevent reparse-point races, guarantee durable writes, perform atomic rename or provide HTTP. Never expose it as a secure LAN upload path without a Windows handle-based adapter.
- Next: execute full checkout CTest, use handle-based WindowsStore storage with exclusive creation/reparse checks and FlushFileBuffers, then integrate trusted digest verification with the promotion gate.

## Files agent — 2026-11-20: sequential upload offset guard
- Added `src/uwp/files/upload_offset_guard.h` and `tests/upload_offset_guard_test.cpp`: bounded 4 MiB sequential chunks, rejects offset mismatch, invalid sizes, overflow and writes beyond declared total; covers synthetic 6 GiB upload.
- Standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test passed: `UPLOAD_OFFSET_GUARD_OK`. This was a reconstructed local source test, not repository CTest or WindowsStore x64.
- This guard is **not** an HTTP server or a storage lock: production must serialize writes, derive persisted offset from trusted disk metadata, and verify authenticated session, SHA-256, durable flush, reparse-safe containment and atomic promotion before enabling LAN uploads.
- Next: run integrated CTest, implement handle-based Windows/UWP staging and authenticated listener. No Xbox gameplay evidence.

## Frontend/files — 2026-11-20: strict upload path lexical gate
- Added `src/uwp/files/upload_path_guard.h` and `tests/test_upload_path_guard.cpp`: ASCII relative paths only; rejects dot segments, reserved Windows devices, controls, separators and overlong segments.
- Registered `upload_path_guard` in CTest. Standalone reconstructed GCC C++17 -O2 -Wall -Wextra -Werror test: `UPLOAD_PATH_GUARD_OK`. Full checkout CTest, WindowsStore x64 and Xbox NOT tested.
- Lexical filtering is NOT sufficient against symlink/reparse races. HTTP not integrated. Next: handle-based AppContainer containment, authenticated streaming staging and verified atomic promotion. Start Game remains disabled pending runtime integration.


## Files agent — 2026-11-20: Windows handle-backed staging prototype
- Added `src/uwp/files/windows_durable_stage.h`: `CreateFile2(CREATE_NEW)` with exclusive sharing, direct handle write, offset/size checks and `FlushFileBuffers` before advancing the committed byte count. It rejects a reparse-point/directory target after opening.
- **Published only, not compiled or executed** with MSVC/WindowsStore x64 or on Xbox. No CMake target yet; header is not wired to the HTTP endpoint.
- **Not safe for untrusted LAN input**: caller must supply a trusted app-owned absolute staging path; parent-directory reparse races, authenticated sessions, restart recovery, SHA-256 promotion and atomic rename remain unimplemented. A partial write or flush failure requires abandoning/quarantining the staging file; never retry as if unchanged. Never use this as proof of a working portal or game runtime.
- Next: WindowsStore compilation smoke, handle-based containment of each parent, failure-injection tests, persistent offset recovery, authenticated upload handler and trusted hash/promotion.

## Files — 2026-11-20: fail-closed durable staging
- `src/uwp/files/windows_durable_stage.h` now permanently poisons the session after an OS file-size, seek, write or flush failure, closes its handle, and rejects further writes/finalization; one object cannot be reopened after a successful create. This prevents blindly retrying after a partial write or failed durable flush.
- Source change published through GitHub; **no MSVC/WindowsStore build, CTest, failure-injection execution or Xbox validation performed**. Invalid input alone does not poison an otherwise healthy session.
- This does **not** remove the partial staging file, guarantee parent-directory containment, implement authenticated HTTP, recover across process restart or provide atomic promotion. The owner must quarantine/delete failed staging objects; never expose to untrusted LAN yet.
- Next: WindowsStore compilation and injected partial-write/flush-failure tests, handle-based parent containment, trusted SHA-256 verification and atomic promotion.


### Frontend/files — 2026-11-20: exact-length durable staging close
- `src/uwp/files/windows_durable_stage.h`: `flush_and_close(expected_total)` now rejects incomplete transfers, re-reads the persisted file length from the Windows handle, flushes and checks `CloseHandle` before reporting completion. `expected_total` must come from an authenticated server-side manifest. A length mismatch remains appendable; an I/O failure poisons the stage.
- Code published via GitHub; **no MSVC/WindowsStore x64 build, CTest or Xbox test performed in this round**. Existing callers must migrate from zero-argument `flush_and_close()` before enabling the adapter.
- This is NOT verified promotion: SHA-256, parent-directory reparse-safe containment, atomic rename, authenticated HTTP listener, cleanup and recovery remain blocked. Do not enable Play without actual game runtime integration.


## Files — 2026-11-20: integridade calculada no mesmo handle (fase integrada)
- Novo `src/uwp/files/verify_open_stage.h`: leitor SHA-256 genérico de até 64 KiB por bloco sobre um **handle já aberto e bloqueado**, conferindo tamanho exato, EOF, digest e leituras parciais. Nenhuma reabertura por pathname; um leitor com erro, bytes extras, truncamento ou digest divergente é rejeitado.
- `src/uwp/files/windows_durable_stage.h`: `verify_and_close(expected_total, expected_sha256)` agora verifica o conteúdo pelo mesmo `HANDLE` exclusivo usado para escrita, depois executa `FlushFileBuffers` e `CloseHandle`. Erro de leitura/integração ou digest incorreto contamina definitivamente o stage. `verified_for_promotion()` só é verdadeiro após essa sequência. O método legado `flush_and_close(total)` não comprova hash nem sinaliza promoção verificada.
- `src/uwp/files/windows_stage_compile.cpp` incluído nos alvos WindowsStore/UWP; teste nativo Windows em `windows_durable_stage_test.cpp` incluído no CMake. **Compilação WindowsStore e execução do teste nativo ainda não foram realizadas**.
- Testes de `verify_open_stage_test.cpp` executados em cópia local exata do código portátil com GCC C++17/CTest Debug 1/1, Release 1/1 e ASan/UBSan OK; inclui 200 KiB com leituras parciais, corrupções, truncamento e total sintético de 6 GiB sem alocar tal volume. A suíte total dos repositórios não foi executada.
- **NÃO é portal funcional:** pasta de origem deve ser previamente confiável e própria do aplicativo; ancestral com reparse point, troca de pathname após fechamento, rename atômico, autenticação, recuperação pós-crash, certificado de origem do digest e teste real Xbox seguem PENDENTES. Não promover arquivos usando somente o indicador booleano de integridade.

## Files agent — 2026-11-20: gerenciador, pré-validação de ações
- `src/uwp/files/file_action_gate.h` e teste C++17 isolado: recusa caminhos relativos com traversal, separadores Windows, caracteres perigosos, destino existente, movimentação de pasta para seu descendente e exclusão/movimentação sem confirmação; CTest registrado.
- Fixture equivalente executada em Linux com GCC `-std=c++17 -Wall -Wextra -Werror -O2`: `FILE_ACTION_GATE_OK`. Código publicado no GitHub; **CTest do checkout, MSVC/WindowsStore e Xbox não executados**.
- Política somente lexical; ainda não cobre nomes reservados Windows, Unicode normalizado, symlinks/reparse, TOCTOU ou I/O. **Não conectar diretamente a input LAN**. Próximo: substituir validação lexical por resolução segura sob handles de pasta autorizados e ligar à interface de controle. Iniciar jogo continua desabilitado.


### Files agent — 2026-11-20: Windows filename collision hardening
- Updated `src/uwp/files/file_action_gate.h` to reject reserved Windows device basenames (CON/PRN/AUX/NUL/COM1-9/LPT1-9, including extensions) and case-insensitive source/destination aliases or directory self-descendants. Regression cases added in `file_action_gate_test.cpp`.
- Executed reconstructed local equivalent on Linux: `g++ -std=c++17 -Wall -Wextra -Werror -O2 file_action_gate_test.cpp -o test && ./test` => `FILE_ACTION_GATE_OK`. **Exact GitHub commit not built**, nor WindowsStore x64/Series S tested.
- This remains a lexical gate, not an AppContainer-safe filesystem implementation: Unicode/case-folding, reparse points, TOCTOU, handle confinement and safe rename still require Windows/UWP integration. No game boot enabled.


## Files agent — 2026-11-20: upload quota accounting
- Added portable `src/uwp/files/upload_quota.h` and `upload_quota_test.cpp` for uint64 total reservation/release, >5 GiB, zero/overflow and capacity-change rejection. CTest target registered.
- Standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror` test passed (`UPLOAD_QUOTA_OK`); **not** a full checkout/CTest, MSVC WindowsStore or Xbox run.
- This is a single-threaded accounting primitive, not real disk-space probing or quota enforcement. HTTP handlers must synchronize it, reserve before opening staging, release on cancel/failure, reconcile disk usage after restart and subtract a free-space safety margin. No LAN server or runtime integration claimed.


## Files agent — 2026-11-20: scoped upload quota lease
- Added `src/uwp/files/upload_quota_lease.h` and `upload_quota_lease_test.cpp` plus CTest registration. Move-only RAII reservation releases quota on scope exit, cancellation/reset and move-assignment, preventing leaks in ordinary error paths; synthetic 6 GiB reservation covered.
- Compiled and ran equivalent standalone C++17 source with Linux GCC `-O2 -Wall -Wextra -Werror`: `UPLOAD_QUOTA_LEASE_OK`. Not a checkout-wide CTest, WindowsStore x64 build, or Xbox test.
- Caller must serialize access and ensure quota outlives leases. Not integrated into HTTP/storage; no actual disk-space measurement, persistent crash recovery, LAN service, or game execution. Next: safe handle-based staging and trusted disk budget accounting.


## Files agent — 2026-11-20: concurrent reservation budget
- Added `src/uwp/files/concurrent_upload_budget.h` and independent regression `concurrent_upload_budget_test.cpp`. Mutex serializes capacity/reservation updates; move-only leases release reservations on scope exit; shared ownership prevents use-after-free when the budget owner is destroyed before a lease. 64-bit synthetic 6 GiB and UINT64_MAX boundaries, capacity shrink and 12-thread contention are covered in test source.
- Registered CMake/CTest target with Threads::Threads. **Source and CMake published to GitHub; test execution, integrated CTest, WindowsStore x64 build and Xbox validation NOT performed in this run.** This is per-process accounting only, not actual filesystem free-space enforcement or crash recovery.
- Next: trusted free-space probing with reserve margin; wire reservation to durable staging, cancellation and HTTP sessions; reconcile persisted staged files on startup. Keep Start Game disabled until real game runtime.


## Files agent — 2026-11-20: trusted disk free-space policy
- Added `src/uwp/files/disk_budget_policy.h` and `disk_budget_policy_test.cpp`; registered dedicated CTest target. Computes a conservative new-upload capacity from trusted volume free bytes, minimum reserve and percentage reserve with overflow-safe uint64 arithmetic. Existing staging is already reflected in free bytes and is not double-counted.
- **Executed standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror`: `DISK_BUDGET_POLICY_OK`.** This was a local source-equivalent test, NOT checkout-wide CTest, WindowsStore x64 or Xbox execution.
- Not integrated with a real UWP free-space API, active leases or HTTP handlers. Must query actual free bytes immediately before reservation and reconcile staged files on restart; concurrent writes and other apps can still consume space. No gameplay enabled.

## Files agent — 20/11/2026: consulta real de espaço em volume
- Novo `src/uwp/files/volume_budget_probe.h` usa `std::filesystem::space` sobre diretório de staging autorizado e aplica `disk_budget_policy.h`; recusa caminho vazio, diretório inexistente e symlink no componente final.
- Teste `volume_budget_probe_test.cpp` registrado no CTest. GCC C++17 Linux: teste isolado equivalente executado, `VOLUME_BUDGET_PROBE_OK`. Não é teste do checkout publicado nem build WindowsStore.
- Não é reserva atômica, não impede troca de ancestrais/reparse points, nem garante suporte `std::filesystem` em UWP Xbox. Integrar à quota concorrente e verificar acesso por handle Windows antes de expor LAN.


## Files agent — 20/11/2026: admissão integrada de upload
- Implementados `src/uwp/files/upload_admission.h` e teste independente `upload_admission_test.cpp`, com alvo CTest. A admissão consulta o volume de staging autorizado a cada solicitação, aplica margem de segurança e contabiliza leases concorrentes; falha fechada quando o probe falha ou a capacidade cai abaixo das reservas existentes.
- Publicação no GitHub confirmada. **Novo teste ainda não executado em checkout**, nem compilado com WindowsStore x64 ou Xbox. Executar CTest antes de habilitar funcionalidade.
- Limites importantes: snapshots do filesystem não reservam blocos físicos; leases representam bytes pendentes, sem rastreamento do que já foi efetivamente gravado; processos externos, writes concorrentes, crash recovery, symlinks ancestrais e contenção por handles continuam não resolvidos. Não expor o Portal LAN.
- Próximo: integrar quota a escrita durável real e rastrear bytes pendentes/gravados, reconciliar staging após crash e validar APIs AppContainer. Iniciar jogo continua desabilitado.


## Files agent — 2026-11-20: durable progress quota release
- Added `ConcurrentUploadBudget::Lease::release_written(uint64_t)` to both independent projects. Only a trusted storage adapter may call it after a successful durable flush; it atomically decreases the lease and aggregate outstanding quota, so subsequent free-volume snapshots do not double-count bytes already on disk. Zero, excessive and post-reset calls fail without mutation.
- Added `src/uwp/files/upload_durable_progress_test.cpp` and CMake/CTest target. Standalone equivalent GCC C++17 `-O2 -Wall -Wextra -Werror -pthread` test passed locally (`PROGRESS_LEASE_OK`). **Committed test target not executed in checkout; WindowsStore x64 and Xbox not tested.**
- Remaining: connect the method to trusted Windows/UWP durable staging (FlushFileBuffers), enforce handle-based reparse-safe containment, cross-process accounting, recovery and HTTP authenticated session. Never treat client-reported offsets as durable evidence. Portal LAN and Start Game remain disabled.

## Files agent — 2026-11-20: durable upload progress accounting
- Added `src/uwp/files/durable_upload_progress.h` and `tests/durable_upload_progress_test.cpp`; registered CTest. A move-only quota lease now tracks a sequential durable-byte offset, rejects out-of-order/zero/overflow acknowledgments and releases pending reservation only when the trusted caller explicitly acknowledges durable storage. Synthetic regression covers 6 GiB, cancellation and invalid leases.
- **Code published; test execution not verified in this run.** This component cannot verify that a caller really flushed data. Do not connect directly to untrusted HTTP input. Still missing Windows AppContainer handle-based durable writes, authenticated LAN server, restart reconciliation, atomic promotion, WindowsStore x64 build and Series S testing. Gameplay remains disabled.


## 2026-11-20 — upload crash recovery policy
- Added independent C++17 `upload_recovery_policy.h` and regression fixture. Reconcile only an authenticated manifest against a verified, locked staging handle and its actual size; mismatch fails closed. Does not perform secure open, manifest authentication, cleanup, or recovery I/O.
- CTest target registered; execution pending. No WindowsStore x64/Xbox validation or LAN exposure.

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

## 2026-11-21 — LAN bearer token codec
- Added `src/uwp/files/lan_token_codec.h`: strict 64-character lowercase hex encode/decode for 256-bit session tokens, clearing outputs on malformed input. On Windows, `generate()` uses system CNG `BCryptGenRandom` and fails closed; non-Windows deliberately cannot generate production secrets. Link `bcrypt` when compiling a Windows consumer. Token values must never enter logs, URLs or persistent settings.
- Added `tests/lan_token_codec_test.cpp` and a dedicated CTest target. Code committed, **test execution not confirmed**; WindowsStore x64 and Xbox remain untested. No HTTP server/session integration yet.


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

### 2026-11-21 — Validação HTTP Content-Range
`src/uwp/files/content_range.h` analisa estritamente `bytes first-last/total` em uint64 e recusa overflow, wildcard, formato ambíguo, offsets fora da sequência e divergência entre tamanho do corpo e range anunciado. `content_range_test.cpp` foi compilado e executado isoladamente em Linux GCC C++17 com `-Wall -Wextra -Werror -O2 -fsanitize=address,undefined`: `CONTENT_RANGE_TEST_OK`. Alvo CTest adicionado; **não executado no checkout integral nem em WindowsStore**. Ainda falta integrar ao listener autenticado e ao staging. Nenhuma transferência LAN real comprovada.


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


## Files agent — 2026-11-21: cancelamento cooperativo do pump
- `src/uwp/files/upload_chunk_pump.h`: callback opcional de cancelamento verificado antes de cada leitura e antes de cada gravação; novo resultado `PumpResult::cancelled`. A assinatura anterior permanece compatível.
- `upload_chunk_pump_test.cpp`: regressões para cancelamento antes do I/O, entre blocos e entre leitura/gravação; CMake já registra o teste existente.
- **Código e testes publicados, execução ainda não comprovada nesta rodada.** Não há listener LAN nem integração de cancelamento ao socket/arquivo; em falhas/cancelamento o adaptador futuro deve truncar/descartar o chunk parcial antes de permitir retomada, pois o pump não desfaz gravações.
- Próximo: adaptador de staging UWP com handles exclusivos, flush durável, rollback e cancelamento coordenado; depois handler HTTP autenticado e validação WindowsStore x64/Series S.

## Files agent — 2026-11-21: atomic chunk transaction contract
- Added `src/uwp/files/upload_chunk_transaction.h` and regression test: accepts only the expected durable offset, pumps at most 4 MiB with 64 KiB memory, publishes progress only after complete success, and invokes rollback on read/write/cancel failures. A failed rollback is explicitly quarantined via `rollback_failed`; callers must not resume.
- CMake/CTest target: `wos_upload_chunk_transaction`. Publication is not evidence of compilation; WindowsStore x64, AppContainer, actual storage truncation/fsync, authenticated HTTP and Series S remain unverified.
- Next: implement an AppContainer StorageFile adapter with verified truncate + flush semantics and test interruption/restart; keep LAN listener and Start Game disabled until their independent gates pass.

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


## 2026-11-22 — Integração futura com launcher universal
- Criado `integration/game_manifest.v1.json`, manifesto específico deste jogo para catálogo independente do runtime. A entrada mantém `launch_enabled=false` e importação desabilitada até validação real da mídia e integração de runtime UWP.
- A arquitetura desejada passou a ser **launcher universal separado**, com biblioteca, gerenciador de arquivos, Portal LAN e catálogo de compatibilidade compartilhados. Este repositório mantém somente dados/adaptadores específicos do jogo; evitar ampliar a UI duplicada daqui em diante.
- Atualização do catálogo pode ser por dados assinados/verificados; atualização do pacote UWP não deve ser anunciada como automática até comprovar uma API de instalação autorizada no Xbox Developer Mode.
- Evidência: manifesto publicado no GitHub; **nenhum build, CTest, instalação, gameplay ou teste no console executado nesta rodada**. Próximo: contrato de integração versionado, testes de schema e launcher central quando houver repositório próprio autorizado.
