# Mudanças

O registro de cada rodada de desenvolvimento, de 18/11 a 22/12/2026, está em [arquivo/CHANGELOG.md](arquivo/CHANGELOG.md).

## 0.8.0 (31/12/2026)
- Launcher (PC e Xbox): quadros por segundo em 30, 60, 90 e 120. Com 90 e 120 o sinal de tela do console vai a 180 e 240 por segundo (o jogo desenha um quadro a cada dois). 90 e 120 são experimentais: entraram a pedido dos usuários e **não foram testados**, por limitações do computador usado para desenvolver. Na primeira vez que a pessoa escolhe um deles, o launcher mostra um aviso (guardado em `fps_told`), e a descrição da opção explica o risco. O peso para a placa de vídeo leva em conta os quadros.
- Risco conhecido: se alguma parte do jogo contar sinais de tela em vez de tempo real, ela corre mais rápido a 90 e 120. O modo de vídeo continua dizendo ao jogo que a tela é de 60 Hz, como já acontecia com 60.
- README: passo a passo para preparar a pasta do jogo e a versão testada. Licença MIT e avisos de terceiros.
- docs: o que vale para a versão atual fica em `docs`; o histórico foi para `docs/arquivo`.
- Pacote do Xbox: versão 0.8.0.0.

## 0.7.0 (24/12/2026)
- Kits de montagem para PC e para Xbox Series.
- Launcher com pasta do jogo, resolução interna de 720p a 4K, filtros e visual mais escuro opcional.
- 60 quadros por segundo e shaders preparados antes de começar.
- No PC: tela cheia, teclado e mouse configuráveis, controle.
