# Estado — Spider UWP 0.8

Atualizado em 31/12/2026. O que vale para a versão atual. O diário completo do desenvolvimento, até 22/12/2026, está em [arquivo/STATE.md](arquivo/STATE.md).

## O que funciona
- **PC (Windows, Direct3D 12):** abre, carrega e é jogável. Launcher com pasta do jogo, resolução interna de 720p a 4K, bordas lisas, filtro de texturas, visual mais escuro opcional, tela cheia, teclado e mouse configuráveis e controle.
- **Quadros por segundo:** 30 e 60, sem mudar a velocidade do jogo. 90 e 120 entraram na 0.8 como experimentais e não foram testados.
- **Xbox Series (UWP, modo desenvolvedor):** já rodou em testes. O kit monta e assina o `.msix`; as versões 0.7 e 0.8 ainda não foram testadas no console.
- **Shaders:** traduzidos do jogo na hora e guardados; nas próximas vezes carregam antes de o jogo abrir.
- **Som:** XMA decodificado com o FFmpeg (só o decodificador WMA Pro/XMA).

## O que ainda não foi feito
- O jogo não foi jogado do começo ao fim.
- 90 e 120 quadros: falta testar numa tela de 90/120 Hz se física, animações e balanço na teia continuam na velocidade certa.
- Só a versão de disco com Media ID `638BF87A` é aceita (veja o README).

## Como o programa é montado
O kit de cada release leva o código deste repositório, o XenonRecomp fixado e as bibliotecas já compiladas (tradutor de shaders e decodificador XMA). Na máquina da pessoa, `tools/kit/montar.ps1` confere o `default.xex`, converte o código PowerPC em C++ ([RECOMP_PIPELINE](RECOMP_PIPELINE.md)) e compila o programa com o Clang do MSYS2. O desenho segue o [RENDER_PLAN](RENDER_PLAN.md).

## Regras
- Nada do jogo entra no Git nem nos kits: `python scripts/verify_repo.py` e `tools/kit/confere_kit.py` conferem.
- Testes de PC não valem como testes do Xbox Series S.
