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
Nas [releases](../../releases) há um kit para cada alvo. Ele não traz nada do jogo: monta o programa no seu PC a partir dos arquivos da sua cópia.

### O que você precisa
- **A sua cópia do jogo**, de Xbox 360, já extraída em uma pasta com `default.xex`, `sound`, `packs` e `movies`. Só serve a versão Title ID `41560815`, Media ID `638BF87A`; o kit confere antes de começar.
- Um PC com Windows 10/11 de 64 bits, 16 GB de memória e uns 6 GB livres.
- [MSYS2](https://www.msys2.org) instalado em `C:\msys64` (a pasta padrão). O kit oferece instalar o compilador nele.

### PC
Precisa também de uma placa de vídeo com DirectX 12.

1. Baixe `SpiderUWP-0.7.0-kit-pc.zip` e extraia em uma pasta de caminho curto e sem acentos (ex.: `D:\SpiderKit`).
2. Abra `MONTAR.bat` e escolha a pasta do jogo. Se ele perguntar se pode instalar o compilador, responda `s`.
3. Espere a montagem: de 5 a 10 minutos em um PC rápido.
4. Abra `SpiderUWP-PC\SpiderUWP.exe`, escolha a pasta do jogo, ajuste a imagem e comece.

Para mudar de lugar, leve a pasta `SpiderUWP-PC` inteira. Configurações e saves ficam em `%LOCALAPPDATA%\spideruwp`.

**Controles:** um controle de Xbox funciona direto. No teclado (dá para trocar tudo no launcher):

| Ação | Tecla |
|---|---|
| Andar | W A S D |
| Câmera | mouse |
| Pular / confirmar | Espaço |
| Atacar / ação | botão esquerdo |
| Balançar na teia (segurar) | botão direito |
| Web-Strike | C |
| Atirar teia / voltar | Z |
| Bloquear / andar na parede | Q |
| Correr na parede | E |
| Sentido aranha (segurar) / mirar (tocar) | Tab |
| Trocar de traje | Caps Lock |
| Mapa / pausar | M / Esc |
| Tela cheia | F11 ou Alt+Enter |

### Xbox Series
Precisa também do [SDK do Windows](https://developer.microsoft.com/windows/downloads/windows-sdk/) no PC, do console em modo desenvolvedor e de um pendrive.

**Preparar o console (uma vez só)**
1. No Xbox, instale o app **Xbox Dev Mode** pela loja e abra-o. Ele mostra um código.
2. Com uma conta de desenvolvedor da Microsoft, digite o código em [partner.microsoft.com/xboxconfig/devices](https://partner.microsoft.com/xboxconfig/devices).
3. No app, escolha **Switch and restart**. O console reinicia no modo desenvolvedor ([guia da Microsoft](https://learn.microsoft.com/windows/uwp/xbox-apps/devkit-activation)).
4. No Dev Home, em **Remote Access Settings**, ligue o **Xbox Device Portal** e crie usuário e senha. O endereço aparece na tela inicial do Dev Home.

**Montar no PC**

5. Baixe `SpiderUWP-0.7.0-kit-xbox.zip` e extraia em uma pasta de caminho curto e sem acentos.
6. Abra `MONTAR.bat` e escolha a pasta do jogo. No fim sai o arquivo `SpiderUWP-Xbox.msix`.

**Instalar e jogar**

7. No navegador do PC, abra o endereço do Device Portal. O aviso de certificado é esperado.
8. Em **Settings**, marque **Treat UWP apps as games by default**. Sem isso o console dá só 1 GB de memória ao programa, em vez de 5 GB, e o jogo não cabe.
9. Na página inicial do portal, adicione e instale o `SpiderUWP-Xbox.msix`.
10. Copie a pasta do jogo para o pendrive (NTFS ou exFAT), conecte no Xbox, abra o Spider UWP e escolha a pasta.

Atualizar o app mantém os saves; desinstalar apaga.

### Se algo der errado
- **"Este default.xex é de outra versão do jogo"**: a sua cópia não é a do Media ID `638BF87A`, a única aceita por enquanto.
- **A montagem parou**: o motivo está em `trabalho\montar.log`, na pasta do kit, ou na própria janela. Rodar `MONTAR.bat` de novo continua de onde parou.
- **Travadinhas no começo**: na primeira vez que cada cena aparece os shaders são traduzidos na hora. Eles ficam guardados e carregam antes do jogo nas próximas vezes.

**O programa montado contém código do jogo convertido: é para uso próprio, com a sua cópia. Não distribua.**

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
