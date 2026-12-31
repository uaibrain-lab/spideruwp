# Auditoria de build — OldestBen/WOSRECOMP (18/11/2026, rodada 2)

**Método:** leitura de arquivos públicos e árvore GitHub; nenhum binário, jogo ou compilação executados. Referência da árvore do branch `claude/spiderman-web-shadows-recompile-ad7kn5`: Git tree `a222acf1420bff13cfb122bf531200364a5bb6c9`. Fixar commit completo antes de integrar código.

## Descoberta decisiva: o CMake raiz NÃO compila o jogo

- [CMakeLists.txt (raiz)](https://github.com/OldestBen/WOSRECOMP/blob/claude/spiderman-web-shadows-recompile-ad7kn5/CMakeLists.txt) declara apenas `add_subdirectory(tools/XenonRecomp)` e `add_subdirectory(tools/XenosRecomp)`. O próprio comentário diz que `WoSRecompLib` e `WoSRecomp` **não são targets do CMake raiz**. Logo, executar `cmake --build` no topo não demonstra que o runtime do jogo compilou.
- [WoSRecomp/CMakeLists.txt](https://github.com/OldestBen/WOSRECOMP/blob/claude/spiderman-web-shadows-recompile-ad7kn5/WoSRecomp/CMakeLists.txt) é projeto **standalone**. Ele inclui `XenonUtils`, `WoSRecompLib`, fontes explícitas de kernel e `gpu/present.cpp`; em Windows vincula `dbghelp`, `d3d11` e `dxgi`. O comentário alerta que stubs fracos podem permitir link aparentemente bem-sucedido apesar de imports ausentes.
- [WoSRecompLib/CMakeLists.txt](https://github.com/OldestBen/WOSRECOMP/blob/claude/spiderman-web-shadows-recompile-ad7kn5/WoSRecompLib/CMakeLists.txt) usa `file(GLOB ... ppc/*.cpp)`; se não houver código gerado, retorna **sem criar o target**. Consequentemente o CMake standalone do host falha explicitamente com `WoSRecompLib produced no target`. Esse comportamento é correto: evita falsa aprovação.
- `WoSRecomp/kernel/imports_generated.cpp` também é derivado da tabela de imports do XEX e opcional no checkout; sua ausência ativa um fallback sem tracing completo. Não distribuir nem gerar a partir de arquivo comercial dentro do CI.
- O host tem reserva de stack de **256 MiB** (não necessariamente commit), usa `-march=sandybridge` e a apresentação atual é D3D11, **não D3D12/ROV**. São incompatibilidades/risco a revisar antes de UWP, não correções já realizadas.

## Submódulos fixados na árvore pública

| Caminho | Gitlink SHA |
|---|---|
| `tools/XenonRecomp` | `ddd128bcca99fe8bfbb99bea583c972351fa6ace` |
| `tools/XenosRecomp` | `990d03b28a27b50277ee5d8d942e1c5f873869d1` |
| `tools/extract-xiso` | `b72e5b60d598ec6df80534cda19cdcd4361aa18c` |

Fontes: [árvore GitHub](https://github.com/OldestBen/WOSRECOMP/tree/claude/spiderman-web-shadows-recompile-ad7kn5) e [.gitmodules](https://github.com/OldestBen/WOSRECOMP/blob/claude/spiderman-web-shadows-recompile-ad7kn5/.gitmodules). O script `tools/build_tools.sh` aplica patches locais aos submódulos; um build reproduzível requer esses patches, os gitlinks e toolchain Clang 18+ (e llvm-lib no caminho clang-cl/Windows). O script pode restaurar alterações locais nos submódulos; trabalhar em clone descartável e preservar diffs.

## Plano de experimentos, com critérios honestos

1. **Tools-only:** clone recursivo do SHA fixado, Clang 18+, CMake 3.20+; aplicar patches documentados, compilar XenonRecomp/XenosRecomp; guardar versões, log e checksums. Não envolve dados do jogo. **Ainda não executado.**
2. **Host sem jogo:** testar configuração standalone `WoSRecomp/` e confirmar erro esperado `WoSRecompLib produced no target` sem código gerado. Não tratar como falha inesperada. **Ainda não executado.**
3. **Host com dados próprios:** gerar código PPC localmente, sem publicar o output, compilar e validar o fluxo Win32 D3D11. **Bloqueado por ausência de dados do jogo neste ambiente.**
4. **UWP:** criar prova mínima separada de AppContainer x64 + D3D12 + logging, depois avaliar migração de Win32/D3D11 e do guest runtime. **Não iniciado.**
5. **Hardware:** somente execução em Series S real pode aprovar inicialização, memória e gráficos. **Não iniciado.**

## Automatização desta rodada

- `scripts/audit_upstream.py`: auditoria local *somente leitura* dos pré-requisitos da árvore OldestBen e do mirror, sem executar upstream ou ler arquivos comerciais. Saída JSON opcional; exit code 2 quando faltar pré-requisito.
- `tests/test_audit_upstream.py`: fixtures sintéticas testam arquivos ausentes, gitlinks materializados, ausência de código gerado e a distinção entre pré-requisitos presentes e build provado.
- Mesmo quando `prerequisites_present=true`, `game_build_proven=false` e `uwp_build_proven=false` por design. O script **não** concede aprovação do gate G0 nem do G1.

**Conclusão:** a base OldestBen oferece fonte de runtime auditável e uma cadeia de ferramentas definida, mas não uma recompilação de Web of Shadows pronta para UWP. A fonte mais avançada do espelho lukerb52 segue incompleta/sem licença inequívoca para incorporação.
