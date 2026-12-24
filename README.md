# Spider UWP — Spider-Man: Web of Shadows no PC e no Xbox Series

Recompilação estática da versão de Xbox 360 (2008) para Windows (Direct3D 12) e para o Xbox Series em modo desenvolvedor (UWP). Não é emulação: o programa do console vira código nativo, na máquina de quem tem o jogo.

**Este projeto não distribui o jogo.** Nem aqui nem nas releases há código, shaders, texturas, sons ou vídeos dele. Cada pessoa fornece os arquivos da própria cópia.

## Estado (0.7, experimental)
- Abre, carrega e é jogável no PC. No Xbox Series S já rodou em testes; a versão 0.7 ainda não foi testada no console.
- 60 quadros por segundo sem mudar a velocidade do jogo. Meta: 1080p/60 estável no Series S.
- Resolução interna de 720p a 4K, bordas lisas, filtro de texturas e um visual mais escuro opcional.
- Launcher no PC e no Xbox: pasta do jogo, opções de imagem, preparo dos shaders antes de começar.
- PC: tela cheia, teclado e mouse configuráveis, controle.
- Ainda não foi jogado do começo ao fim.

## Como usar
Nas [releases](../../releases) há um kit para cada alvo. Ele monta o programa no seu PC a partir do seu `default.xex`:

1. Tenha a sua cópia extraída em uma pasta com `default.xex`, `sound`, `packs` e `movies` (Title ID `41560815`, Media ID `638BF87A`).
2. Instale o [MSYS2](https://www.msys2.org). Para o Xbox, também o SDK do Windows.
3. Extraia o kit, abra `MONTAR.bat` e escolha a pasta do jogo.

O resultado contém código do jogo convertido: é para uso próprio, não distribua.

## No repositório
- `tools/boot_probe`: o que o jogo espera do sistema do console (memória, threads, arquivos, som, comandos de vídeo).
- `tools/render`: o vídeo do console em Direct3D 12 e a tradução dos shaders.
- `tools/host`: os programas de PC e de Xbox, e o launcher.
- `scripts`: a recompilação. `tools/kit`: os kits das releases.
- `docs`: diário e notas técnicas. Comece por [RECOMP_PIPELINE](docs/RECOMP_PIPELINE.md); parte delas é antiga.

`python scripts/verify_repo.py` confere que nada do jogo entrou no Git.

## Usa
[XenonRecomp](https://github.com/hedge-dev/XenonRecomp) e [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (MIT), [FFmpeg](https://ffmpeg.org) (LGPL, só o decodificador XMA), [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler).

Projeto independente, sem ligação com Activision, Marvel, Treyarch, Shaba ou Microsoft.
