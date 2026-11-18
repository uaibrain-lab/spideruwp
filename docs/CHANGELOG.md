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
