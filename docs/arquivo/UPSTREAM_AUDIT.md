# Auditoria de reconstruibilidade de upstream — 18/11/2026

## Método
Consultas somente de leitura às árvores de conteúdo GitHub e arquivos-fonte individuais. Nenhum executável baixado ou executado, nenhuma ISO ou arquivo do jogo usado. **Não foi executado build.** Este é um inventário estático, não uma prova de completude de todos os arquivos.

## lukerb52/WebOfShadowsRecomp (main)
Fonte: https://github.com/lukerb52/WebOfShadowsRecomp

Raiz: README.md, launcher.py, src/, patches/, bin/, game/, assets/, tools/, logs/, arquivos de configuração, WoS_Launcher.exe e wrappers .bat. **CMakeLists.txt ausente na raiz** da listagem consultada.

Subárvore src/:
- main.cpp (206 bytes)
- wos_recomp_app.h (16.238 bytes)
- hooks/: diagnostic_sentinel.h, frame_generation.h, hash_table_hooks.h, indirect_call_hooks.h, perf_monitor.h
- stubs/: unregistered_func_handler.h

Subárvore bin/:
- wos_recomp.exe (57.019.392 bytes)
- rexruntime.dll (9.930.240 bytes)
- rexgpu-xenos.dll (2.725.376 bytes)
- recomp_config.json

Subárvore patches/: context.h, intrinsics.h. tools/: extract-xiso.exe.

**Evidência crítica:** src/main.cpp inclui `generated/default/wos_recomp_init.h` e `wos_recomp_app.h`. A árvore publicada não lista `generated/`, e o app inclui cabeçalhos ReXGlue `rex/*` (por exemplo rex/rex_app.h, rex/ui/window.h) que não aparecem como fonte no inventário da raiz. A árvore também não contém CMakeLists.txt de topo. Portanto **não há prova de que o espelho permita recompilar o binário de 57 MB a partir do checkout**. Não deduzir que a ausência de código gerado seja falha legal: código derivado do XEX pode ter de ser gerado localmente pelo titular dos arquivos.

**Portabilidade UWP:** `wos_recomp_app.h` usa `LoadLibraryA("rexgpu-xenos.dll")`, `HMODULE`, `atexit`, `std::filesystem::canonical`, `SDL`, drivers `mnk` e `xinput`, e fallback de caminho absoluto `C:/Users/.../OneDrive/Desktop/reComp/game`. Isso é evidência de pressupostos Win32/desktop e caminho não portátil; não basta empacotar binário x64 como APPX. Substituir por API/loader apropriado a AppContainer somente após avaliar runtime completo. A compatibilidade de `LoadPackagedLibrary`, plugins, SDL e caminhos de dados precisa ser testada em UWP real.

**Licença:** não consta arquivo LICENSE na listagem da raiz consultada. O README descreve projeto não comercial, mas isso não é licença permissiva inequívoca. **Não copiar código do espelho para spideruwp antes de esclarecer licença.**

## OldestBen/WOSRECOMP (branch claude/spiderman-web-shadows-recompile-ad7kn5)
Fonte: https://github.com/OldestBen/WOSRECOMP

A raiz contém CMakeLists.txt, .gitmodules, LICENSE.md, WoSRecomp/, WoSRecompLib/, patches/, tools/, docs/ e PROGRESS.md. .gitmodules declara XenonRecomp, XenosRecomp e extract-xiso. LICENSE.md concede MIT **somente ao scaffold original**, não a dados ou código recompilado do jogo; submódulos têm licenças próprias. README afirma código PPC recompilado e runtime inicial, mas sem renderização real do jogo (janela D3D11 com padrão gerado), além de defeitos conhecidos de control flow.

**Decisão provisória:** esta é uma candidata melhor para experimentos de compilação *sem arquivos comerciais*, pois tem CMakeLists e licença do scaffold identificáveis. Ainda não comprovamos clone recursivo, toolchain, build sem jogo, compatibilidade UWP ou licenças de todas as dependências. Não marcar G0 como aprovado.

## kirbystealer/WebOfShadowsTools
Fonte: https://github.com/kirbystealer/WebOfShadowsTools
Raiz com README.md, imhex/, notes/, python/ e .gitignore. README descreve PCPACK contendo PCAPK (meshes, animações, esqueletos, texturas), formatos e engine Treyarch NGL. **Ferramentas de engenharia de formatos, não runtime de jogo.** Não importar arquivos extraídos ou exemplos que contenham conteúdo proprietário sem auditoria.

## Próxima decisão técnica
1. Auditar CMakeLists.txt e configuração do OldestBen, SHAs reais dos submódulos e dependências.
2. Separar alvo host UWP *sem jogo* do runtime recompilado e produzir prova de build mínima em Windows.
3. Não usar DLLs/EXEs do mirror como base de port; não tratar documentação de Windows como evidência de Xbox.
4. Só iniciar port do engine após fonte íntegra e licenciamento suficientes.
