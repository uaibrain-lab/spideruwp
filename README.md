# Spider-Man: Web of Shadows UWP — Xbox Series S (experimental)

Projeto independente para investigar um port de **Spider-Man: Web of Shadows (2008, versão Xbox 360)** para **Xbox Series S em Developer Mode / UWP x64**. **Não existe validação de execução do jogo no Xbox nesta base.**

## Descobertas verificadas em 18/11/2026
- `toowasmir/WebOfShadowsRecomp` foi catalogado como recompilação PowerPC -> C++/x64 via ReXGlue com Direct3D 12 e gameplay no Windows; **o repositório original atualmente retorna 404**, então não assumir acesso à fonte upstream.
- https://github.com/lukerb52/WebOfShadowsRecomp é uma cópia acessível, com launcher, hooks, patches e binários Windows. O README menciona CMake/ReXGlue, mas a listagem raiz não contém todos os arquivos para reconstrução independente; auditar antes de incorporar, e **não importar seus executáveis para Git**.
- https://github.com/OldestBen/WOSRECOMP é uma base alternativa XenonRecomp/XenosRecomp; seu README relata uma janela D3D11 e imports de kernel, mas sem a renderização do jogo. Referência de diagnóstico, não port pronto.
- https://github.com/kirbystealer/WebOfShadowsTools contém pesquisa de formatos/engine Treyarch NGL.
- https://github.com/itzjuan612/WiiCompiled-Xbox-UWP demonstra técnicas transferíveis de D3D12, UWP, memória e empacotamento (jogo diferente).
- https://github.com/BBCPrince/UWP-Spider-Launcher é um launcher para **outro jogo** e não comprova nem implementa Web of Shadows.

## Estratégia
1. Auditar a disponibilidade de fonte reconstruível, dependências, licença e builds reais dos projetos anteriores.
2. Priorizar uma base de recompilação Xbox 360 x64 com backend D3D12, **se** a fonte permitir reconstrução reprodutível; nunca tratar releases binárias como fonte modificável.
3. Reusar padrões UWP testados em projetos anteriores apenas com compatibilidade técnica/licenciamento verificados.
4. Passar por gates: bootstrap UWP -> renderização D3D12 -> inicialização do jogo -> gameplay -> memória/FPS/estabilidade.

## Limites
- Nada de ISO, `default.xex`, recursos de jogo, shaders extraídos, saves, chaves, SDKs proprietários ou downloads não autorizados neste repositório.
- Arquivos do jogo fornecidos separadamente pelo usuário a partir de origem legítima; validar Title ID 41560815 e versão antes de qualquer tentativa.
- Não prometer que D3D12 no Windows equivale a compatibilidade UWP; o orçamento de memória é restrito.

**Recompilação (20/12/2026):** toolchain XenonRecomp fixada compila e o pipeline foi comprovado ponta a ponta com código sintético; falta rodar na cópia real. Ver [docs/RECOMP_PIPELINE.md](docs/RECOMP_PIPELINE.md).

Leia [docs/STATE.md](docs/STATE.md), [docs/ROADMAP.md](docs/ROADMAP.md) e [docs/SOURCES.md](docs/SOURCES.md) antes de modificar. Este projeto é **independente** de `uaibrain-lab/gtauwp`.

## Analisar uma cópia local de Xbox 360 (sem importar o jogo para Git)
O arquivo `default.xex` deve ficar **fora do repositório**. Para conferir Title ID, Media ID, entry point, requisitos de imports e hash sem descriptografar, descompactar ou extrair código:

```powershell
python scripts/inspect_xex.py "C:\caminho\privado\default.xex" --expect-media-id 638BF87A --json
python -m unittest discover -s tests -p test_inspect_xex.py -v
```

A revisão inspecionada em 19/11/2026 tinha Title ID `41560815`, Media ID `638BF87A`, 319 imports de xboxkrnl.exe e 120 de xam.xex. Esses metadados **não são um build**, não garantem que a mídia seja suportada pelo upstream nem comprovam execução UWP/Xbox.


## Interface Xbox e Portal LAN (requisito do aplicativo final)
Além da recompilação e do renderizador, o produto final deve ter uma interface própria navegável pelo controle: **Iniciar jogo, Local do jogo, Gerenciador de arquivos, Transferência por rede e Configurações**. Ver [docs/FRONTEND.md](docs/FRONTEND.md) para arquitetura, limitações do Xbox UWP, segurança e gates de aceite.

Já existe um **primeiro shell de código** em `uwp/WosLauncherApp.cpp`, com navegação em `ApplicationData.LocalFolder`, persistência da pasta selecionada e diagnóstico D3D12; o botão Iniciar continua desabilitado enquanto não houver runtime real. Experimento opt-in `-DWOS_BUILD_UWP_LAUNCHER=ON`, alvo `wos_uwp_launcher`. **Não compilado, empacotado ou executado em Xbox**; o portal LAN ainda não foi implementado. O Jadyx serve de referência conceitual, não fonte copiada (GPL-3.0-or-later).
