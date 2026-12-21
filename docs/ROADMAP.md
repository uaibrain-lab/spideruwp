# Roadmap técnico — Spider-Man: Web of Shadows UWP (18/11/2026)
Status: PLANEJADO; nenhuma compilação ou execução de Web of Shadows em Xbox Series S foi verificada neste repositório.

## G0 — Pesquisa da base realmente reconstruível (PRIORIDADE MÁXIMA)
- [x] Inspecionar estaticamente a árvore pública de https://github.com/lukerb52/WebOfShadowsRecomp (espelho do recompilador). Mapear arquivos de fonte presentes, binários, licenças, partes ausentes e métodos de build **sem executar binários não auditados**.
- [ ] Verificar histórico/desaparecimento de toowasmir/WebOfShadowsRecomp: 404 no GitHub em 18/11/2026; não presumir código-fonte integral publicamente acessível.
- [x] Examinar README, LICENSE, .gitmodules e raiz de https://github.com/OldestBen/WOSRECOMP (XenonRecomp/XenosRecomp) e explicar sua maturidade: runtime com imports e janela D3D11, não rendering do jogo.
- [x] Examinar README e raiz de https://github.com/kirbystealer/WebOfShadowsTools para formatos e engine Treyarch NGL; distinguir ferramentas de port.
- [ ] Auditar origem, revisão exata, licenças e permissões de qualquer código candidato.
- [ ] Mapear exigências de ReXGlue e D3D12/ROV; documentar bibliotecas Windows não compatíveis com UWP.
**Gate:** escolher upstream cujo código reconstruível e legalmente reutilizável exista. Se fonte essencial estiver ausente, registrar BLOQUEADO; não substituir por simples launcher de binário Windows.

## G1 — Compilação do baseline no Windows x64
- [ ] Reproduzir build de uma base com fonte completa antes de portá-la para UWP.
- [ ] Rodar teste mínimo sem arquivos comerciais para confirmar startup de runtime e logs.
- [ ] Somente com arquivos próprios compatíveis (Title ID 41560815), verificar progressos de intro/menu/GP.
**Gate:** build documentado com SHA exato, dependências e logs; sem base reconstruível não prosseguir.

## G2 — Host Xbox UWP x64
- [ ] Criar build AppContainer mínimo; revisar CRT/WinRT, APIs bloqueadas, threads, filesystem, controle e APPX.
- [ ] Aplicar correções já conhecidas do WiiCompiled-Xbox-UWP (stdout, pipeline cache, DXC, memória) somente após confirmar pertinência.
- [ ] Modo Game, memória real aferida em Series S; USB somente para assets read-only e saves no app data.
**Gate:** runtime sobe no Xbox e produz logs, sem declarar execução do jogo.

## G3 — D3D12 / Xenos em hardware real
- [ ] Apresentação de frame de teste, Direct3D12 device recovery, shaders DXIL e PSO com cache limitado.
- [ ] Validar exigência ROV da emulação Xenos e limites do driver do Series S.
**Gate:** frames e métricas no Series S, não apenas demo de desktop.

## G4 — Inicialização de Web of Shadows
- [ ] Conectar recompilação legalmente obtida do XEX ao runtime; importações, mounts e conteúdos de disco.
- [ ] Menu, FMVs, input, áudio, fluxo de assets e save.
**Gate:** intro e menu reais funcionando no console.

## G5 — Jogo funcional e desempenho
- [ ] Swing de Manhattan, troca de trajes, combate, IA, colisão, missões, progressão e salvar/carregar.
- [ ] Diagnóstico de uso de memória e GPU; escala 720p->1080p por medição, FPS consistente, controle e suspensão.
**Gate:** sessão prolongada de jogo, sem bloqueios e com logs.

## G6 — Instalador e documentação
- [ ] Validar mídia legalmente obtida; nunca redistribuir XEX/assets/shaders.
- [ ] Pipeline host de build e assinatura APPX; atualização preservando saves.
- [ ] Relatório de requisitos, bugs, compatibilidade e evidências de teste.
**Gate:** usuário consegue reproduzir instalação, sem serviços pagos.

## Disciplina operacional horária
Ler docs/STATE.md e docs/SOURCES.md; não misturar este projeto com GTA IV, GoW III ou Marvel's Spider-Man Remastered. Atualizar docs/STATE.md e docs/CHANGELOG.md após cada rodada com evidências e bloqueios. Não marcar nenhuma etapa como concluída por alegações de upstream sem reprodução local real.

## Evidência da rodada 1
Ver docs/UPSTREAM_AUDIT.md para inventário de arquivos e conclusões. G0 **não aprovado**: falta fonte completa/licença do mirror principal e reprodução de build. Workflow de baseline adicionado; execução pendente de confirmação.

## Evidência da rodada 2 — CMake e auditoria de pré-requisitos (18/11/2026)
- [x] Auditar CMake de topo e projetos standalone OldestBen: o topo **só compila ferramentas**; o host standalone exige código PPC gerado e não pode ser construído de checkout limpo. Ver docs/OLDESTBEN_BUILD_AUDIT.md.
- [x] Identificar gitlinks de submódulos XenonRecomp, XenosRecomp e extract-xiso, incluindo SHAs da árvore pública.
- [x] Criar scripts/audit_upstream.py e testes com fixtures sintéticas, sem ler jogo nem executar binários.
- [ ] Executar os testes de CI e verificar o resultado do workflow; **a execução ainda não foi comprovada nesta rodada**.
- [ ] Compilar as ferramentas OldestBen em clone descartável com Clang 18+ e patches fixados, guardar logs e hashes.
- [ ] Construir host UWP x64 mínimo e medir D3D12/ROV no Xbox real.
G0 segue **NÃO APROVADO**: pré-requisitos documentados não são build reproduzido, licença completa nem port do jogo.

## Rodada 3 — gate de tooling separado de runtime (18/11/2026)
- [x] Corrigir o falso positivo de completude no auditor OldestBen: submódulos presentes autorizam somente checagem de tooling; código PPC gerado continua exigido para indicar árvore de runtime aparentemente completa.
- [x] Ampliar fixture sintética para ambos os estados e preservar `game_build_proven=false`.
- [ ] Executar testes em checkout real e recuperar logs CI; não considerar teste escrito como teste executado.
- [ ] Verificar licenças de dependências transitivas antes de reutilizar código.
- [ ] Produzir e testar host AppContainer x64 + D3D12 em SDK público e console real, com métricas de memória.
**G0/G1 continuam bloqueados** por falta de fonte guest integral/licenças e prova de build.

## Rodada 4 — completude de guest source (18/11/2026)
- [x] Impedir que um único arquivo ppc/*.cpp marque o runtime OldestBen como completo; detecção parcial separada de completude.
- [ ] Definir manifesto verificável de arquivos guest gerados (origem legal, contagens, hashes não comerciais) antes de permitir source_checkout_complete=true.
- [ ] Executar unittest e verificar CI por logs de jobs efetivamente iniciados; consulta de runs associadas ao commit mais recente não foi conclusiva.
- [ ] Provar toolchain e host UWP/D3D12 em ambiente adequado; nenhuma prova de jogo ou Series S ainda.

## Rodada 5 — desbloqueio dos testes Python (18/11/2026)
- [x] Corrigir sequências literais `\n` que tornavam `scripts/audit_upstream.py` sintaticamente inválido.
- [x] Corrigir asserção obsoleta no teste sintético que confundia um arquivo guest com fonte integral.
- [ ] Confirmar execução do unittest/CI e corrigir eventuais falhas adicionais com logs.
- [ ] Prosseguir com verificação de fontes/licenças e build isolado do tooling; **não avançar gates de runtime sem evidência**.

## Rodada 6 — eliminar falso positivo no mirror (18/11/2026)
- [x] Separar presença de candidatos (`mirror_file_candidates_present`) de completude de fonte (`source_checkout_complete=false`) mesmo quando CMake e header gerado estão presentes.
- [x] Ajustar teste sintético para proibir aprovação de fonte por simples presença de arquivos.
- [ ] Executar unittest e preflight em checkout e confirmar CI por logs; não inferir sucesso da existência de testes.
- [ ] Definir manifesto de integridade do runtime e licenças verificadas; reproduzir build isolado.
- [ ] Provar host UWP x64 e D3D12 em hardware, medindo memória. **Nenhum gate promovido.**

## Rodada 7 — segurança de caminhos versionados (18/11/2026)
- [x] Impedir que arquivos em diretórios sensíveis aninhados escapem ao preflight por estarem fora da raiz.
- [x] Adicionar testes de regressão para caminhos aninhados, barras Windows e nomes benignos.
- [ ] Executar os testes e confirmar CI com logs; **nenhum teste foi executado nesta rodada**.
- [ ] Continuar auditoria de fonte/licença e prova de build UWP/D3D12. G0 não aprovado.

## Rodada 8 — links simbólicos (18/11/2026)
- [x] Rejeitar symlinks nos pré-requisitos e código guest do auditor offline.
- [x] Adicionar testes sintéticos de regressão.
- [ ] Executar testes no checkout e verificar logs do CI.
- [ ] Reproduzir tooling e licenças; validar UWP x64/D3D12 no Xbox. G0 não aprovado.

## Rodada 9 — preflight do índice Git (18/11/2026)
- [x] Rejeitar symlinks versionados pelo modo Git 120000, independentemente de extensão.
- [x] Cobrir parser do índice Git com testes sintéticos.
- [ ] Executar testes reais e recuperar logs de CI.
- [ ] Provar fonte integral/licenças/build, host UWP x64 e D3D12 em hardware; G0 não aprovado.

## Rodada 10 — desenvolvimento prático de runtime (18/11/2026)
- [x] Implementar e executar teste nativo de memória guest PowerPC big-endian, com ASan/UBSan e checagem de bounds, em Linux x64.
- [ ] Integrar adaptador de memória a interfaces reais de recompilação, sem duplicar memória do backend escolhido.
- [ ] Compilar e inicializar entrypoint de runtime real, com dependências legítimas, antes de novos scaffolds UWP.
- Nenhuma promoção de gate G0/G1: o componente isolado não executa Web of Shadows.

## Rodada 11 — memória externa sem duplicação (18/11/2026)
- [x] Adaptar GuestMemory para usar backing de memória já alocado pelo futuro runtime, com copy_out e cópia sobreposta segura.
- [x] Compilar e executar testes C++17 com ASan/UBSan no Linux x64 (GUEST_MEMORY_TEST_OK).
- [ ] Conectar ao modelo real de endereçamento/segmentos do runtime escolhido; não alocar uma segunda cópia de RAM guest.
- [ ] Reproduzir compilação e inicialização do runtime de Web of Shadows; G0/G1 seguem bloqueados por fontes e licenças incompletas.

## Rodada 12 — dispatch PPC x64 (18/11/2026)
- [x] Implementar harness nativo com assinatura ReXGlue PPCContext&/uint8_t*, mapeamento por endereço guest e chamada de função sintética que modifica memória big-endian.
- [ ] Compilar/executar o harness em Linux x64 e Windows x64; ainda não comprovado.
- [ ] Substituir o harness pela integração com FunctionDispatcher real do ReXGlue SDK, validando ponteiro de base e layout de memória; evitar duas tabelas no runtime final.
- [ ] Obter código gerado completo e licenciável de Web of Shadows; G0/G1 não aprovados.

## Rodada 13 — integridade do mapeamento PPC (19/11/2026)
- [x] Instalação atômica de lote de funções no harness, evitando estado parcial diante de entrada inválida.
- [x] Casos de regressão de duplicatas e funções nulas adicionados.
- [ ] Compilar e executar os testes C++17; validar com dispatcher e PPCContext reais do ReXGlue SDK.
- [ ] Obter runtime completo reconstruível de Web of Shadows. G0/G1 permanecem bloqueados.

## Rodada 14 — build verificável de componentes (19/11/2026)
- [x] Criar CMake C++17 multiplataforma com alvos de testes de memória e dispatch e CTest.
- [ ] Executar `cmake -S . -B build -DBUILD_TESTING=ON`, `cmake --build build` e `ctest --test-dir build --output-on-failure` em ambiente real, guardar logs.
- [ ] Integrar ao ReXGlue verdadeiro e obter fontes integrais de Web of Shadows; nenhum gate de jogo/UWP promovido.

## Rodada 15 — bounds sem overflow (19/11/2026)
- [x] Corrigir cálculo de limite da memória guest para comprimento SIZE_MAX sem overflow e acrescentar regressões.
- [x] Executar teste C++17 reduzido com GCC/UBSan: OFFSET_OVERFLOW_TEST_OK.
- [ ] Executar a suíte completa via CMake/CTest em checkout real e validar regressões em Windows x64.
- [ ] Prioridade: compilar SDK ReXGlue real e identificar um runtime Web of Shadows integral/licenciado antes de qualquer alegação de integração do jogo. G0/G1 bloqueados.

## Rodada 16 — correção executável do dispatch (19/11/2026)
- [x] Rejeitar sentinela não terminal em tabela de funções PPC; impedir perda silenciosa de funções e publicação parcial.
- [x] Executar teste isolado equivalente C++17/UBSan em Linux x64 (`DISPATCH_SENTINEL_TEST_OK`).
- [ ] Executar CMake/CTest completo em checkout real; integrar dispatcher do SDK ReXGlue, sem manter implementação paralela na produção.
- [ ] Obter fonte integral e licença verificável de Web of Shadows; validar build x64 antes de UWP/D3D12.

## Rodada 17 — desbloqueio do teste de dispatch (19/11/2026)
- [x] Corrigir `\\n` literais no teste C++ de sentinela, que impediam compilação do arquivo completo.
- [ ] Executar CMake/CTest completo com logs de compilação; correção publicada não equivale a teste executado.
- [ ] Compilar integração real ReXGlue e obter fonte íntegra licenciável de Web of Shadows; G0/G1 não aprovados.

## Rodada 18 — reserva de endereço PPC zero (19/11/2026)
- [x] Impedir registro de função PPC em endereço zero (sentinela da tabela) e adicionar regressões de atomicidade.
- [ ] Compilar/executar CMake/CTest completo em checkout real; os testes novos ainda não foram executados.
- [ ] Integrar dispatcher verdadeiro do ReXGlue e obter código-fonte integral/licenciado de Web of Shadows. G0/G1 bloqueados.

## Rodada 19 — assert efetivo em builds Release (19/11/2026)
- [x] Impedir testes C++ com assert() silenciosamente desabilitado por NDEBUG em Release (CMake e guards de compilação).
- [ ] Executar CMake/CTest em Debug e Release com GCC/Clang/MSVC, registrar logs; acesso ao clone privado via container bloqueado por DNS nesta rodada.
- [ ] Conectar runtime ReXGlue real, demonstrar fonte íntegra/licenças/build x64, depois UWP x64 e D3D12 em hardware. Nenhum gate promovido.

## Rodada 20 — integridade de sentinelas (19/11/2026)
- Corrigido harness de despacho para rejeitar duas sentinelas `{0, nullptr}` no mesmo lote, sem instalar parcialmente as funções anteriores.
- Acrescentado teste de regressão para sentinela duplicada; alteração publicada, mas compilação/CTest **não executados** nesta rodada (clone do GitHub indisponível por DNS no container).
- Pesquisa: mirrors conhecidos continuam sem prova nova de fonte integral licenciada e build reproduzível; nenhuma integração real ReXGlue, UWP x64, D3D12 ou hardware comprovada.
- Próximo trabalho prioritário: obter checkout compilável, executar CMake/CTest Debug+Release, reproduzir build de runtime ReXGlue e testar AppContainer no Xbox com evidências. G0/G1 bloqueados.

## Rodada 21 — execução automatizada dos testes C++ (19/11/2026)
- [x] Integrar CMake/CTest ao workflow GitHub Actions com matriz Linux Debug/Release e Windows Release (MSVC), sem arquivos comerciais.
- [ ] Verificar jobs iniciados e logs, não considerar a existência do workflow como teste aprovado.
- [ ] Demonstrar build reproduzível de ReXGlue real e árvore guest integral/licenciada; G0/G1 bloqueados.
- [ ] Validar host UWP x64, D3D12/ROV e memória no Xbox Series S real, sem inferir gameplay.

## Rodada 22 — instrumentação real de D3D12/ROV (19/11/2026)
- [x] Adicionar probe C++ nativo com Windows SDK público para device de hardware D3D12 e suporte ROV, com opção CMake desligada por padrão.
- [ ] Compilar e executar em Windows x64 com logs do adaptador e resultado ROV; código publicado não é teste executado.
- [ ] Integrar probe a um host UWP AppContainer real e executar em Xbox Series S, medindo memória e capabilities; **não extrapolar de Win32 para UWP**.
- [ ] Obter fonte integral/licenciada de runtime Web of Shadows e reproduzir build; G0/G1 continuam bloqueados.

## Rodada 23 — DXGI probe robusto (19/11/2026)
- [x] Tratar HRESULT de enumeração DXGI diferente de `DXGI_ERROR_NOT_FOUND` como erro explícito; limpar adapter a cada tentativa.
- [ ] Compilar/executar o probe em Windows x64 e no host UWP Xbox, registrar adapter, suporte ROV e memória; nenhuma evidência de hardware até aqui.
- [ ] Reproduzir build de runtime ReXGlue e confirmar fontes integrais/licenças do jogo antes de elevar G0/G1.

## Rodada 24 — build de probe Windows no CI (19/11/2026)
- [x] Configurar job Windows isolado para compilar o probe D3D12/ROV com SDK público, sem executá-lo em runner sem GPU representativa.
- [ ] Verificar execução e logs do job; a presença do workflow não comprova compilação.
- [ ] Validar device, ROV e orçamento de memória no host UWP x64 e Xbox Series S reais.
- [ ] Reproduzir runtime ReXGlue e verificar fontes guest completas/licenças antes de G0/G1.

## Rodada 25 — diagnóstico de memória GPU (19/11/2026)
- [x] Instrumentar probe D3D12 com identificação de adaptador e QueryVideoMemoryInfo (budget/usage LOCAL), sem assumir quota Xbox.
- [ ] Comprovar compilação Windows pelo CI e executar probe em AppContainer UWP no Xbox Series S com logs reais.
- [ ] Demonstrar build integral/licenciado de Web of Shadows/ReXGlue e inicialização real; nenhum gate promovido.

## Rodada 26 — correção da legibilidade de logs (19/11/2026)
- [x] Corrigir cinco terminadores `\\n` literais na telemetria DXGI para que os registros sejam separados por linhas reais.
- [ ] Verificar execução do CI Windows e obter logs de compilação; não marcar como aprovado sem execução.
- [ ] Validar host UWP x64, D3D12/ROV e orçamento de memória em Xbox Series S real.
- [ ] Reproduzir build do runtime verdadeiro e verificar fonte integral e licenças antes de promover G0/G1.

## Rodada 27 — execução gráfica, não apenas detecção
- [x] Implementar submissão de command list D3D12 de hardware e confirmação por fence com timeout, sem arquivos do jogo.
- [ ] Compilar o alvo wos_d3d12_execution_smoke com MSVC e executar em hardware Windows.
- [ ] Produzir e verificar um frame offscreen real e integrar o teste ao AppContainer UWP x64; somente teste no Series S comprova capacidade do console.
- [ ] Integrar código recompilado real com ReXGlue; ausência de fonte completa ainda bloqueia inicialização do jogo.

## Rodada 28 — cópia e leitura GPU
- [x] Gravar upload buffer, copiar pela GPU ao heap DEFAULT e readback, com resource barrier, fence e verificação byte a byte.
- [x] Adicionar compilação do teste de readback ao job Windows SDK.
- [ ] Obter logs reais do job Windows e executar o teste numa GPU D3D12; não confundir compilação com execução.
- [ ] Implementar render target offscreen e host UWP x64, testar no Xbox; integrar ReXGlue somente com fonte íntegra/licença validada.

## Rodada 29 — frame offscreen (19/11/2026)
- [x] Implementar ClearRenderTargetView em textura 16x16 RGBA8 e verificar pixels por CopyTextureRegion/readback após fence.
- [ ] Confirmar compilação MSVC do alvo atualizado e execução com D3D12_OFFSCREEN_CLEAR_OK em GPU de hardware.
- [ ] Criar host AppContainer UWP x64, executar diagnóstico no Xbox Series S, verificar ROV, orçamento de memória e apresentação real em swapchain.
- [ ] Integrar ReXGlue com código fonte íntegro, licença verificada e build reproduzível; testes gráficos isolados não substituem runtime de Web of Shadows.

## Rodada 30 — caminho de execução AppContainer
- [x] Criar fonte experimental CoreApplication/IFrameworkView em C++/CX que chama o mesmo teste D3D12 desktop e reporta resultado via debugger.
- [x] Disponibilizar target CMake WindowsStore x64 opt-in, sem dados do jogo.
- [ ] Compilar o target com Visual Studio + Windows SDK público e corrigir erros de C++/CX, link e compatibilidade AppContainer.
- [ ] Gerar manifesto/pacote UWP assinável, instalar em Series S Developer Mode, executar e guardar logs de GPU/ROV/memória.
- [ ] Integrar ReXGlue verdadeiro com fonte licenciada e recompilação íntegra de Web of Shadows; G0/G1 permanecem bloqueados.

## Rodada 31 — correção de build e verificação WindowsStore
- [x] Remover tokens de escape inseridos fora de strings no smoke D3D12 que quebravam a sintaxe C++.
- [x] Criar job de compilação UWP x64 WindowsStore com MSVC/Windows SDK público, além do job D3D12 desktop.
- [ ] Obter logs e resultado dos dois jobs Windows; corrigir falhas comprovadas e gerar pacote APPX/MSIX instalável.
- [ ] Executar em Series S Developer Mode e registrar resultados de GPU/readback, ROV e orçamento de memória.
- [ ] Reproduzir fonte guest integral e runtime ReXGlue licenciado; nenhuma aprovação de gate do jogo.

## Rodada 32 — diagnóstico unificado em AppContainer (19/11/2026)
- [x] Consultar ROV e budget LOCAL no mesmo adapter do smoke GPU, e enviar logs de resultados/falhas para OutputDebugStringA no host UWP.
- [ ] Compilar em MSVC WindowsStore e confirmar que as APIs usadas são permitidas; código publicado não comprova build.
- [ ] Empacotar, instalar e executar em Xbox Series S; guardar logs reais de ROV, budget, readback e offscreen clear.
- [ ] Compilar ReXGlue real e integrar fonte guest reconstruível com licença verificada antes de alegar execução do jogo.

## Rodada 33 — fence UWP e diagnóstico de falha
- [x] Usar espera de fence com timeout via WaitForSingleObjectEx e registrar motivo de remoção do dispositivo em caso de falha.
- [ ] Comprovar compilação WindowsStore x64 e gerar pacote UWP instalável.
- [ ] Executar o smoke D3D12 no Series S e registrar ROV, memória, readback e clear offscreen.
- [ ] Obter runtime ReXGlue e guest source integrais, licenciados e com build reproduzível; sem isso o jogo permanece bloqueado.

## Correção AppContainer — 19/11/2026
- [x] Substituir criação de evento Win32 desktop por `CreateEventExW` e eliminar acesso a `stdout` no caminho compilado para UWP.
- [ ] Confirmar compilação MSVC WindowsStore x64 e link do host no CI; corrigir falhas usando logs reais.
- [ ] Empacotar APPX e validar instalação/diagnóstico no Xbox Series S.
- [ ] Reconstruir fonte integral de Web of Shadows legalmente utilizável e conectar runtime real; teste D3D12 sintético não prova gameplay.


## Rodada 34 — evidência de XEX real e primeiro perfil de importações (19/11/2026)
- [x] Inspecionar localmente `default.xex` **fornecido pelo usuário** e confirmar XEX2, Title ID `41560815`, Media ID `638BF87A`, imagem/stack, entry point, compressão/criptografia e bibliotecas requeridas. **Nenhum byte do jogo foi enviado ao GitHub.**
- [x] Identificar 439 importações Xbox 360 (319 xboxkrnl.exe, 120 xam.xex), sem confundir bibliotecas estáticas como D3D9/D3DX9 com APIs Windows Desktop.
- [x] Implementar `scripts/inspect_xex.py` e 8 testes sintéticos; testes executados localmente e inspeção do arquivo real confirmada.
- [ ] Reproduzir a extração e análise legítima do código PowerPC dessa revisão do XEX usando XenonRecomp ou ReXGlue: verificar dependências, configuração de endereços, regiões de memória e se a versão/Media ID é suportada. Não executar conteúdo protegido em serviço externo nem versioná-lo.
- [ ] Provar **geração de C++ e build** do código guest, com licenças verificadas e logs; uma análise de cabeçalho não aprova G0/G1.
- [ ] Compilar WindowsStore x64, gerar APPX e testar no Series S; ROV/VRAM/D3D12 e gameplay continuam sem prova em hardware.


## Rodada 35 — launcher visível e transferência local obrigatória (19/11/2026)
- [x] Adicionar `docs/FRONTEND.md` como requisito permanente de UX: jogar, escolher local, gerenciar arquivos, portal LAN e configurações; inspirado conceitualmente no GoW III UWP e no Jadyx.
- [x] Verificar na documentação Microsoft que `FolderPicker` não é suportado em Xbox UWP; navegar inicialmente apenas `ApplicationData.LocalFolder` e usar `FutureAccessList` para persistir seleção.
- [x] Publicar `uwp/WosLauncherApp.cpp` com tela XAML independente, navegador de pastas/arquivos privados, seleção persistente, botão de diagnóstico D3D12 e **Iniciar jogo desabilitado até runtime real**. Novo target CMake opt-in e job de compilação WindowsStore x64.
- [ ] **Compilar** MSVC WindowsStore x64 e corrigir erros observados, gerar manifesto/pacote APPX e testar navegação de controle, seleção e persistência em Series S. Código e job criados **não são prova de compilação**.
- [ ] Implementar servidor HTTP LAN próprio no UWP, sem cópia de código GPL do Jadyx, com pairing, upload de arquivos grandes por streaming, checksums, quotas, limites de memória, path safety, cancelamento, e testes reais de rede.
- [ ] Implementar cópia/movimentação/remoção com confirmação e suporte a fontes de mídia realmente acessíveis em Xbox UWP. Não presumir `FolderPicker`, acesso a `D:\` ou USB.
- [ ] Conectar botão **Iniciar jogo** ao carregador real PPC/ReXGlue, somente após validações; sem fonte recompilável e testes de hardware G0–G5 permanecem bloqueados.


## Rodada 36 — gate de cobertura de imports (19/11/2026)
- [x] Criar verificador de cobertura por ordinal e testes sintéticos, sem falso positivo por mera contagem de imports (`scripts/check_import_coverage.py`).
- [ ] Executar testes novos no CI e corrigir qualquer falha observada.
- [ ] Obter mapa de ordinais por biblioteca da revisão legítima do XEX, sem enviar o executável ou dados proprietários ao repositório.
- [ ] Integrar manifesto gerado a partir de funções realmente implementadas no runtime; a cobertura zero atual é intencional e não prova compatibilidade.
- [ ] Recompilar código guest, ligar ao runtime x64, compilar WindowsStore e validar em hardware.

## 2026-11-19 — Agente Files: validação de nomes LAN
- Implementados `uwp/files/safe_filename.h` e `uwp/files/safe_filename_test.cpp`, validador C++17 puro para nomes de arquivo individuais, recusando separadores, traversal, caracteres de controle, nomes de dispositivos Windows, sufixos problemáticos e UTF-16 surrogate. Sem dados de jogos ou dependências pagas.
- CMake registra teste portátil sob BUILD_TESTING; execução sugerida: `cmake -S . -B build-files -DBUILD_TESTING=ON && cmake --build build-files && ctest --test-dir build-files --output-on-failure` (em Windows multi-config usar `-C Debug`). **Testes e compilação não foram executados nesta rodada**; somente código e integração publicados no GitHub.
- Este é um filtro preliminar, NÃO um servidor HTTP nem uma prova de segurança completa. Próximo: verificar diretórios reais e reparse points no momento de abrir, limitar upload e integrar a validação ao handler de escrita; depois implementar streaming/pareamento. Não habilitar início de jogo.

## Rodada 37 — rigor do gate de imports (19/11/2026)
- [x] Rejeitar duplicações case-insensitive de bibliotecas no manifesto, ordinais suportados duplicados, tipos inválidos e ordinais fora do intervalo de 16 bits.
- [x] Adicionar quatro testes sintéticos de regressão.
- [ ] Executar testes no CI e corrigir falhas reais; validar extração legítima dos ordinais e ligação com símbolos de runtime implementados.
- [ ] Comprovar geração C++ guest, link WindowsStore x64, D3D12/ROV e execução em Series S com evidência de hardware.

## Files agent — 19/11/2026: upload range gate
- Added `uwp/files/upload_range.h`: pure C++17 validator for strictly sequential resumable upload chunks, maximum 4 MiB per request, uint64 offsets/totals (>5 GiB), overflow, zero-length, overrun and already-completed uploads. No game data.
- Extended existing filename regression binary to cover chunk cases. Spider UWP also replaces `assert` with always-active `CHECK` so Release/NDEBUG cannot silently bypass tests.
- GitHub commits confirm publication, **not execution**: no CTest or WindowsStore x64 build run in this agent environment. Validation is not yet wired to an HTTP handler; no LAN server, authentication, file I/O, disk quota, reparse-point checks, streaming or Xbox deployment claimed.
- Next: implement authenticated handler + staging file with safe open/append and atomic promotion, wire this validator before writes, execute CTest and hardware tests.

## Rodada 38 — validação prévia de inventário (19/11/2026)
- [x] Adicionar validador de proveniência e consistência para JSON de importações de XEX2 com oito testes sintéticos.
- [ ] Executar testes no CI e obter mapa de ordinais real, não apenas totais por biblioteca.
- [ ] Compilar guest/runtime completo e host WindowsStore x64; validar D3D12, orçamento de memória e execução em hardware.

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
- [x] Protótipo portátil de escrita em arquivo temporário com teste sintético local.
- [ ] Substituir abertura std::ofstream por criação exclusiva e segura com handles UWP, rejeição reparse e diretório confinado; FlushFileBuffers, recuperação e promoção atômica.
- [ ] Integrar autenticação/HTTP, SHA-256, arquivos >5 GiB e teste no Xbox. Nenhum desses gates foi aprovado.

## 2026-11-20 — registro atômico de imports
- [x] Implementar instalação atômica de lotes de bindings de importação no resolver portátil, com regressões para conflitos e rollback.
- [ ] Executar CMake/CTest no checkout e compilar WindowsStore x64; verificar logs antes de declarar aprovação.
- [ ] Substituir bindings sintéticos por ordinais reais do XEX e funções verificadas com ABI compatível com o SDK ReXGlue.
- [ ] Reproduzir build de fonte completa e licenciada do jogo. G0/G1/G2/G3 seguem não aprovados.


## Files agent — 20/11/2026: pairing gate portátil (não é servidor LAN)
- Criado `uwp/files/pairing_gate.h` e teste sintético `pairing_gate_test.cpp`; alvo CTest registrado em CMake.
- Estado de pareamento de um cliente: código de uso único, expiração de até 5 minutos, máximo de cinco tentativas, token de sessão de 32 dígitos hexadecimais, comparação sem retorno antecipado por byte, revogação e rejeição de relógio retrocedendo. A autorização de cada requisição é responsabilidade do futuro handler HTTP.
- **Teste efetivamente executado** em cópia local do código: `g++ -std=c++17 -Wall -Wextra -Werror -O2 pairing_gate_test.cpp -o test && ./test` => `PAIRING_GATE_TEST_OK`. Não é checkout completo do GitHub, nem build WindowsStore x64.
- **Segurança:** o construtor apenas valida o FORMATO dos segredos; não gera aleatoriedade nem mede entropia. O adaptador UWP deverá gerar códigos/tokens usando CSPRNG do SO (por exemplo BCryptGenRandom), proteger a entrega do token, limitar requisições por IP/tempo e não registrar segredos. Não expor o servidor HTTP antes disso; LAN HTTP sem TLS não garante sigilo contra observadores da rede.
- Pendentes: listener HTTP, autenticação por requisição, filesystem Windows/UWP com criação exclusiva, prevenção de reparse, SHA-256, persistência/retomada, promoção atômica, UX e validação Xbox. Botão de iniciar jogo continua bloqueado.

## 2026-11-20 — inventário de imports não resolvidos
- [x] Adicionar API nativa de relatório exato de ordinais ausentes ao resolver, com regressões para normalização, duplicatas e entradas inválidas.
- [ ] Executar CMake/CTest Debug e Release e corrigir falhas comprovadas.
- [ ] Extrair mapa ordinal real localmente e conectar apenas funções xboxkrnl/xam efetivamente implementadas.
- [ ] Reproduzir build de código guest completo/licenciado e validar host WindowsStore x64, D3D12 e Series S. G0/G1 permanecem bloqueados.

## Files agent — 2026-11-20: bounded HTTP upload header preflight
- Added `uwp/files/http_upload_preflight.h` and synthetic regression test; exact PUT /upload HTTP/1.1, max 8192-byte header, explicit Content-Length/offset/total, duplicate detection, uint64 overflow rejection, and existing 4 MiB sequential chunk gate. Rejects Transfer-Encoding, unknown headers and ambiguous framing. CTest target registered.
- A similar strict-parser prototype was compiled and executed with Linux GCC C++17 (-Wall -Wextra -Werror), yielding HTTP_UPLOAD_HEADERS_TEST_OK. **The exact committed implementation and its CTest target have not yet been executed**; WindowsStore x64 and Series S untested.
- Not an HTTP server: no socket listener, authentication, request-body consumption, SHA-256, durable staging or AppContainer path containment. Do not expose to untrusted LAN traffic until these layers exist. Launch remains disabled until game runtime integration.

## 2026-11-20 — HTTP request-framing regression
- [x] Harden upload preflight against premature header termination and duplicate routing/authentication headers; add regression cases.
- [ ] Run exact committed CMake/CTest target on Linux and MSVC, then integrate with bounded socket parser and session authentication; do not expose listener before path containment and durable staging.
- [ ] Validate complete licensed game source/build, WindowsStore x64, D3D12 and Series S runtime. Gates unchanged.

## Files agent — 20/11/2026: fail-closed upload promotion gate
- Added `src/uwp/files/upload_commit_gate.h` and regression test to both projects independently; CMake/CTest target added. Policy rejects zero total, incomplete byte count, missing/mismatched SHA-256 evidence, missing durable flush and unverified destination before promotion. Includes >5 GiB and UINT64_MAX synthetic cases.
- Executed standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test locally: `UPLOAD_COMMIT_GATE_OK`. **Not** a full repository checkout/CTest, WindowsStore build or Xbox test.
- This is a pure policy gate, **not** a SHA-256 implementation, filesystem adapter, atomic rename, HTTP listener or proof of verified evidence. Do not trust booleans supplied by clients; only the server-side trusted storage/hash adapter may populate them. Next: integrate SHA-256 + durable Windows/UWP handles, reparse-safe containment and atomic promotion, then LAN listener.

## 2026-11-20 — missing import inventory
- [x] Deduplicate identical invalid library/ordinal requirements without hiding their missing status; regression committed.
- [ ] Run exact repository CMake/CTest Debug+Release on a real checkout and WindowsStore x64 compile.
- [ ] Integrate verified genuine ordinal manifest and actual xboxkrnl/xam implementations only after obtaining complete, licensed, reproducible guest source.
- [ ] Verify D3D12/ROV and memory budget on Series S hardware. No gameplay claim.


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

## 2026-11-20 — validação de manifesto de imports
- [x] Rejeitar duplicatas normalizadas no gate de congelamento do ImportResolver; regressão adicionada.
- [ ] Executar CMake/CTest Debug e Release e registrar logs, incluindo Windows MSVC.
- [ ] Obter manifesto integral autenticado do executável legalmente fornecido, verificar licenças e integrar ao dispatcher real ReXGlue.
- [ ] Comprovar build WindowsStore x64, D3D12 e execução no Series S; nenhum gate de gameplay aprovado.

## Files agent — 2026-11-20: sequential upload offset guard
- Added `src/uwp/files/upload_offset_guard.h` and `tests/upload_offset_guard_test.cpp`: bounded 4 MiB sequential chunks, rejects offset mismatch, invalid sizes, overflow and writes beyond declared total; covers synthetic 6 GiB upload.
- Standalone GCC C++17 `-O2 -Wall -Wextra -Werror` test passed: `UPLOAD_OFFSET_GUARD_OK`. This was a reconstructed local source test, not repository CTest or WindowsStore x64.
- This guard is **not** an HTTP server or a storage lock: production must serialize writes, derive persisted offset from trusted disk metadata, and verify authenticated session, SHA-256, durable flush, reparse-safe containment and atomic promotion before enabling LAN uploads.
- Next: run integrated CTest, implement handle-based Windows/UWP staging and authenticated listener. No Xbox gameplay evidence.

## 2026-11-20 — Regressões confiáveis em Release
- [x] Remover `assert` dependente de `NDEBUG` de `upload_offset_guard_test.cpp`; teste não pode aprovar sem verificar condições.
- [ ] Executar CMake/CTest Debug e Release e coletar logs; validar compilação WindowsStore x64 em SDK público.
- [ ] Demonstrar árvore integral/licenciada e build reproduzível do guest Web of Shadows antes de promover gates de runtime/gameplay.

## Frontend/files — 2026-11-20: strict upload path lexical gate
- Added `src/uwp/files/upload_path_guard.h` and `tests/test_upload_path_guard.cpp`: ASCII relative paths only; rejects dot segments, reserved Windows devices, controls, separators and overlong segments.
- Registered `upload_path_guard` in CTest. Standalone reconstructed GCC C++17 -O2 -Wall -Wextra -Werror test: `UPLOAD_PATH_GUARD_OK`. Full checkout CTest, WindowsStore x64 and Xbox NOT tested.
- Lexical filtering is NOT sufficient against symlink/reparse races. HTTP not integrated. Next: handle-based AppContainer containment, authenticated streaming staging and verified atomic promotion. Start Game remains disabled pending runtime integration.

## 2026-11-20 — seleção de adaptador ROV
- [x] Atualizar probe D3D12 para procurar ROV em todos os adaptadores de hardware, sem confundir primeiro device D3D12 com único candidato.
- [ ] Compilar e testar em Windows com adaptadores múltiplos e em WindowsStore x64; nenhuma execução comprovada nesta rodada.
- [ ] Reproduzir fonte integral e runtime Web of Shadows licenciado antes de qualquer promoção de G0/G1/G4.


## Files agent — 2026-11-20: Windows handle-backed staging prototype
- Added `src/uwp/files/windows_durable_stage.h`: `CreateFile2(CREATE_NEW)` with exclusive sharing, direct handle write, offset/size checks and `FlushFileBuffers` before advancing the committed byte count. It rejects a reparse-point/directory target after opening.
- **Published only, not compiled or executed** with MSVC/WindowsStore x64 or on Xbox. No CMake target yet; header is not wired to the HTTP endpoint.
- **Not safe for untrusted LAN input**: caller must supply a trusted app-owned absolute staging path; parent-directory reparse races, authenticated sessions, restart recovery, SHA-256 promotion and atomic rename remain unimplemented. A partial write or flush failure requires abandoning/quarantining the staging file; never retry as if unchanged. Never use this as proof of a working portal or game runtime.
- Next: WindowsStore compilation smoke, handle-based containment of each parent, failure-injection tests, persistent offset recovery, authenticated upload handler and trusted hash/promotion.

## 2026-11-20 — D3D12 execution adapter consistency
- [x] Prefer a hardware adapter reporting ROV in the actual GPU execution smoke, retaining first D3D12 hardware fallback for diagnostics.
- [ ] Compile with public Windows SDK and execute on multi-adapter Windows hardware; then WindowsStore x64 and Series S. No hardware execution demonstrated.
- [ ] Obtain licensed complete source tree and reproducible game build; G0/G1 remain blocked.

## Files — 2026-11-20: fail-closed durable staging
- `src/uwp/files/windows_durable_stage.h` now permanently poisons the session after an OS file-size, seek, write or flush failure, closes its handle, and rejects further writes/finalization; one object cannot be reopened after a successful create. This prevents blindly retrying after a partial write or failed durable flush.
- Source change published through GitHub; **no MSVC/WindowsStore build, CTest, failure-injection execution or Xbox validation performed**. Invalid input alone does not poison an otherwise healthy session.
- This does **not** remove the partial staging file, guarantee parent-directory containment, implement authenticated HTTP, recover across process restart or provide atomic promotion. The owner must quarantine/delete failed staging objects; never expose to untrusted LAN yet.
- Next: WindowsStore compilation and injected partial-write/flush-failure tests, handle-based parent containment, trusted SHA-256 verification and atomic promotion.

## Diagnóstico de orçamento DXGI — 20/11/2026
- [x] Calcular headroom sem underflow e sinalizar CurrentUsage acima do Budget no probe D3D12.
- [ ] Compilar e executar o probe com Windows SDK e validar saída real; medir orçamento e pressão de memória no AppContainer do Series S.
- [ ] Obter fontes completas licenciadas e build reproduzível do runtime real antes de declarar execução de Web of Shadows.


### Frontend/files — 2026-11-20: exact-length durable staging close
- `src/uwp/files/windows_durable_stage.h`: `flush_and_close(expected_total)` now rejects incomplete transfers, re-reads the persisted file length from the Windows handle, flushes and checks `CloseHandle` before reporting completion. `expected_total` must come from an authenticated server-side manifest. A length mismatch remains appendable; an I/O failure poisons the stage.
- Code published via GitHub; **no MSVC/WindowsStore x64 build, CTest or Xbox test performed in this round**. Existing callers must migrate from zero-argument `flush_and_close()` before enabling the adapter.
- This is NOT verified promotion: SHA-256, parent-directory reparse-safe containment, atomic rename, authenticated HTTP listener, cleanup and recovery remain blocked. Do not enable Play without actual game runtime integration.


## Files — 2026-11-20: verificação integrada sobre HANDLE original
- [x] Implementar SHA-256 de streaming sobre o arquivo já aberto e validar comprimento exato, corrupção, truncamento, bytes extras e erros de leitura.
- [x] Conectar `DurableStage::verify_and_close` ao handle exclusivo existente; somente após digest/flush/close sinalizar `verified_for_promotion`, enquanto `flush_and_close` legado NÃO sinaliza verificação.
- [x] Executar regressão portátil real com GCC C++17: CTest Debug e Release 1/1 em ambos e ASan/UBSan OK no ambiente local isolado; 200 KiB real e total sintético de 6 GiB.
- [x] Publicar teste nativo Windows e compilação do adaptador pelos alvos WindowsStore existentes; **execução/compilação reais Windows/MSVC pendentes**.
- [ ] Executar testes completos nos checkouts reais e compilar em MSVC nativo e WindowsStore x64; corrigir problemas observados.
- [ ] Provar diretório raiz próprio e ancestry sem reparse/race via handles; só então mover o stage verificado com operação de publicação atômica e sem sobrescrita.
- [ ] Conectar HTTP autenticado/pairing, rotas com bounds, recuperação de uploads e testes LAN de arquivos grandes; validar no Xbox Series S.
- O botão de jogar deve ficar desativado até runtime **do respectivo jogo** estar comprovadamente integrado.

## 20/11/2026 — teste de endereço extremo
- [x] Adicionar regressões para acesso ao último byte do espaço PPC de 32 bits e rejeitar operações que ultrapassem o limite.
- [ ] Executar CMake/CTest (Debug/Release) e verificar o novo teste em compilador real; commit não é evidência de execução.
- [ ] Comprovar fonte completa, licença e build do runtime Web of Shadows; validar UWP/D3D12 no Series S. Gates continuam bloqueados.

- [x] Adicionar política lexical portátil para operações do gerenciador e teste CTest; [ ] conectar à UI e a operações de filesystem com handles seguros.

## 2026-11-20 — adapter de tradução PPC (sem runtime de jogo)
- [x] Adicionar tradução de endereço guest para ponteiro host com bounds e backing emprestado; testar no código-fonte os casos de alias, limites e overflow.
- [ ] **Executar** CMake/CTest Debug+Release e MSVC e preservar logs. Fonte publicada não equivale a teste aprovado.
- [ ] Substituir adaptador experimental por integração validada com ReXGlue real e código guest completo, cuja origem/licença e build reproduzível precisam ser comprovados.
- [ ] Medir memória real e D3D12/ROV em WindowsStore x64 e Xbox Series S. G0–G5 seguem bloqueados.

## Rodada 20/11 — preparação de recompilação local
- [x] Adicionar scripts/recompile_local.ps1 com verificação SHA-256 do XEX, pré-requisitos e execução explícita do XenonRecomp com -Run.
- [ ] Executar XenonAnalyse e produzir TOML de jump tables específico da mídia; configurar corretamente caminhos TOML.
- [ ] Executar XenonRecomp com o XEX do usuário e compilar C++ gerado. Sem XEX montado nesta sessão, não houve recompilação.


### Files agent — 2026-11-20: Windows filename collision hardening
- Updated `src/uwp/files/file_action_gate.h` to reject reserved Windows device basenames (CON/PRN/AUX/NUL/COM1-9/LPT1-9, including extensions) and case-insensitive source/destination aliases or directory self-descendants. Regression cases added in `file_action_gate_test.cpp`.
- Executed reconstructed local equivalent on Linux: `g++ -std=c++17 -Wall -Wextra -Werror -O2 file_action_gate_test.cpp -o test && ./test` => `FILE_ACTION_GATE_OK`. **Exact GitHub commit not built**, nor WindowsStore x64/Series S tested.
- This remains a lexical gate, not an AppContainer-safe filesystem implementation: Unicode/case-folding, reparse points, TOCTOU, handle confinement and safe rename still require Windows/UWP integration. No game boot enabled.

## 2026-11-20 — gate real de codegen
- [x] Materializar o XEX do usuário da Biblioteca e verificar SHA-256 no ambiente isolado.
- [x] Corrigir script para executar análise de jump tables antes de recompilar; exigir caminhos privados externos ao repositório.
- [ ] Compilar XenonAnalyse/XenonRecomp do upstream com Clang, gerar WoS_switch_tables.toml e código PPC C++ com configuração específica da versão 638BF87A; compilar e integrar runtime. Sem evidência de codegen até aqui.


## Files agent — 2026-11-20: upload quota accounting
- Added portable `src/uwp/files/upload_quota.h` and `upload_quota_test.cpp` for uint64 total reservation/release, >5 GiB, zero/overflow and capacity-change rejection. CTest target registered.
- Standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror` test passed (`UPLOAD_QUOTA_OK`); **not** a full checkout/CTest, MSVC WindowsStore or Xbox run.
- This is a single-threaded accounting primitive, not real disk-space probing or quota enforcement. HTTP handlers must synchronize it, reserve before opening staging, release on cancel/failure, reconcile disk usage after restart and subtract a free-space safety margin. No LAN server or runtime integration claimed.

## 2026-11-20 — integridade do pipeline de recompilação
- [x] Conferir no arquivo real os IDs 41560815/638BF87A e hash SHA-256 conhecido.
- [x] Impedir uso de jump tables da imagem base quando `patch_file_path` aponta para XEXP; exigir `patched_file_path` pré-gerado antes de analisar.
- [ ] Gerar imagem corrigida localmente caso XEXP seja necessário; completar configuração de funções de save/restore PPC, compilar XenonRecomp/Analyse Clang 18+, executar codegen e compilar C++ real.


## Files agent — 2026-11-20: scoped upload quota lease
- Added `src/uwp/files/upload_quota_lease.h` and `upload_quota_lease_test.cpp` plus CTest registration. Move-only RAII reservation releases quota on scope exit, cancellation/reset and move-assignment, preventing leaks in ordinary error paths; synthetic 6 GiB reservation covered.
- Compiled and ran equivalent standalone C++17 source with Linux GCC `-O2 -Wall -Wextra -Werror`: `UPLOAD_QUOTA_LEASE_OK`. Not a checkout-wide CTest, WindowsStore x64 build, or Xbox test.
- Caller must serialize access and ensure quota outlives leases. Not integrated into HTTP/storage; no actual disk-space measurement, persistent crash recovery, LAN service, or game execution. Next: safe handle-based staging and trusted disk budget accounting.

## Gate imediato 20/11
- [x] Corrigir detecção de `patch_file_path` na proteção de análise XEXP (commit `c75be82`).
- [ ] Validar script em PowerShell 5.1 e gerar jump tables reais com XenonAnalyse.
- [ ] Compilar XenonRecomp com Clang 18+ e gerar/compilar C++ real da mídia privada.
- [ ] Validar 33 switch sites potencialmente incorretos antes de considerar boot funcional (referência OldestBen/WOSRECOMP).


## Files agent — 2026-11-20: concurrent reservation budget
- Added `src/uwp/files/concurrent_upload_budget.h` and independent regression `concurrent_upload_budget_test.cpp`. Mutex serializes capacity/reservation updates; move-only leases release reservations on scope exit; shared ownership prevents use-after-free when the budget owner is destroyed before a lease. 64-bit synthetic 6 GiB and UINT64_MAX boundaries, capacity shrink and 12-thread contention are covered in test source.
- Registered CMake/CTest target with Threads::Threads. **Source and CMake published to GitHub; test execution, integrated CTest, WindowsStore x64 build and Xbox validation NOT performed in this run.** This is per-process accounting only, not actual filesystem free-space enforcement or crash recovery.
- Next: trusted free-space probing with reserve margin; wire reservation to durable staging, cancellation and HTTP sessions; reconcile persisted staged files on startup. Keep Start Game disabled until real game runtime.

### 2026-11-20 — próxima prova
- [x] Ajustar ordem XEXP: upstream XenonRecomp gera patched_file_path, XenonAnalyse recebe a mesma imagem que será recompilada (`e5d981c`).
- [ ] Validar PowerShell em Windows com toolchain upstream, configurar WoS TOML real e gerar/compilar C++ a partir do XEX privado; não marcar gate completo sem logs.


## Files agent — 2026-11-20: trusted disk free-space policy
- Added `src/uwp/files/disk_budget_policy.h` and `disk_budget_policy_test.cpp`; registered dedicated CTest target. Computes a conservative new-upload capacity from trusted volume free bytes, minimum reserve and percentage reserve with overflow-safe uint64 arithmetic. Existing staging is already reflected in free bytes and is not double-counted.
- **Executed standalone Linux GCC C++17 `-O2 -Wall -Wextra -Werror`: `DISK_BUDGET_POLICY_OK`.** This was a local source-equivalent test, NOT checkout-wide CTest, WindowsStore x64 or Xbox execution.
- Not integrated with a real UWP free-space API, active leases or HTTP handlers. Must query actual free bytes immediately before reservation and reconcile staged files on restart; concurrent writes and other apps can still consume space. No gameplay enabled.

## 20/11/2026 — integridade da imagem recompilada
- [x] Bloquear uso de patched_file_path obsoleto em relação ao XEX/XEXP de origem (commit 3686c65).
- [ ] Validar script PowerShell no Windows com ferramentas reais; sem teste nesta rodada.
- [ ] Compilar XenonAnalyse/XenonRecomp Clang 18+ e gerar C++ real da versão 41560815 / 638BF87A.


### Files agent — 20/11/2026
- [x] Implementar consulta portátil de espaço livre de staging e teste sintético/temporário isolado.
- [ ] Validar build WindowsStore x64 e acesso AppContainer; proteger toda cadeia de diretórios por handles contra reparse e TOCTOU.
- [ ] Conectar probe ao orçamento concorrente, staging durável e Portal LAN autenticado.

## Verificação de codegen — 20/11
- [x] Bloquear falso positivo quando XenonRecomp retorna zero sem criar/alterar C++ (8a5ab10).
- [ ] Executar PowerShell em Windows com XenonRecomp/XenonAnalyse compilados e TOML validado; registrar arquivos gerados e compilar unidades reais.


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


## Files recovery policy — 2026-11-20
- [x] Add portable fail-closed reconciliation for persisted upload offsets and trusted staging-file size.
- [ ] Execute integrated CTest and WindowsStore x64 build; implement authenticated manifest storage and reparse-safe handle locking before recovery is enabled.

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

## Files agent next gates (2026-11-21)
- [x] Add strict LAN bearer-token codec and CNG generator source with portable parser tests (tests registered, execution pending).
- [ ] Compile WindowsStore x64 with public SDK and validate CNG availability in AppContainer; run CTest.
- [ ] Wire secure token generation to pairing/session lifecycle and HTTP authentication; prevent tokens in logs/URLs.
- [ ] Integrate authenticated streaming/staging with safe handles, crash recovery and SHA-256.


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

## Evidência 21/11/2026 — caminho interno XEX
- [x] Verificar no código-fonte de XenonUtils a presença dos caminhos `XEX_ENCRYPTION_NORMAL` e `XEX_COMPRESSION_BASIC`; a combinação do cabeçalho da mídia está implementada em `xex.cpp`.
- [ ] **Executar** esse caminho com o XEX privado e confirmar que a imagem PowerPC é válida; inspeção de fonte não prova execução.
- [ ] Construir XenonAnalyse/XenonRecomp e executar codegen/compilação real; ambiente atual não resolve github.com pelo terminal.
- G0/G1 continuam bloqueados; nenhum gameplay, UWP ou hardware comprovado.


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

- [ ] Integrar `src/uwp/files/recovery_plan.h` ao adaptador de staging Windows/UWP com metadados autenticados, contenção real, handle exclusivo e recuperação durável; depois validar em Series S.

### Files / Portal LAN — Content-Range (21/11/2026)
- [x] Parser estrito de Content-Range e validação de offset sequencial, total declarado e corpo <= 4 MiB; teste portátil isolado com GCC/ASan/UBSan passou.
- [ ] Conectar parser ao servidor HTTP autenticado e ao staging durável; validar bytes efetivamente recebidos, hash e recuperação.
- [ ] Executar CTest integral, WindowsStore x64 e teste LAN no Series S.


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

## 21/11/2026 — identidade da mídia antes de codegen
- [x] Implementar leitor de cabeçalho XEX2 e teste sintético para SHA-256/Title ID/Media ID, sem extrair conteúdo comercial.
- [x] Verificar no XEX privado: SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c`, Title ID `41560815`, Media ID `638BF87A`.
- [ ] Executar suíte do repositório, obter XenonAnalyse/XenonRecomp e realizar codegen real + compilação local. Nenhum gate de jogo promovido.


## Files agent — 2026-11-21: cancelamento cooperativo do pump
- `src/uwp/files/upload_chunk_pump.h`: callback opcional de cancelamento verificado antes de cada leitura e antes de cada gravação; novo resultado `PumpResult::cancelled`. A assinatura anterior permanece compatível.
- `upload_chunk_pump_test.cpp`: regressões para cancelamento antes do I/O, entre blocos e entre leitura/gravação; CMake já registra o teste existente.
- **Código e testes publicados, execução ainda não comprovada nesta rodada.** Não há listener LAN nem integração de cancelamento ao socket/arquivo; em falhas/cancelamento o adaptador futuro deve truncar/descartar o chunk parcial antes de permitir retomada, pois o pump não desfaz gravações.
- Próximo: adaptador de staging UWP com handles exclusivos, flush durável, rollback e cancelamento coordenado; depois handler HTTP autenticado e validação WindowsStore x64/Series S.

## Files agent — 2026-11-21: atomic chunk transaction contract
- Added `src/uwp/files/upload_chunk_transaction.h` and regression test: accepts only the expected durable offset, pumps at most 4 MiB with 64 KiB memory, publishes progress only after complete success, and invokes rollback on read/write/cancel failures. A failed rollback is explicitly quarantined via `rollback_failed`; callers must not resume.
- CMake/CTest target: `wos_upload_chunk_transaction`. Publication is not evidence of compilation; WindowsStore x64, AppContainer, actual storage truncation/fsync, authenticated HTTP and Series S remain unverified.
- Next: implement an AppContainer StorageFile adapter with verified truncate + flush semantics and test interruption/restart; keep LAN listener and Start Game disabled until their independent gates pass.

## 2026-11-21 — XEX metadata validation
- [x] Reject overlapping execution-info pointer into optional-header directory and add synthetic regressions; isolated regression executed locally.
- [ ] Highest priority: obtain and compile open XenonAnalyse/XenonRecomp tools, privately process verified XEX, generate and compile PPC-derived C++ with logs. GitHub HTTPS DNS unavailable in container; no codegen yet.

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

- [ ] Files: integrar `relative_path_gate.h` no futuro handler de operações, com contenção por handles e testes reais AppContainer; gate lexical isolado não autoriza acesso a disco.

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

## Pedidos do usuário para depois do desenho real (21/12/2026)
Entram quando o jogo estiver desenhando de verdade (Xenos → D3D12), não antes:
- **Pré-carregamento/cache de shaders**: traduzir e compilar os shaders do jogo antes de usá-los (e guardar o resultado entre sessões), para não travar na primeira vez que um efeito aparece.
- **Upscaling de resolução**: render interno acima de 1280x720 e/ou upscaler na saída para a TV do Series S.
