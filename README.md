# Spider UWP — Spider-Man: Web of Shadows no PC e no Xbox Series

Recompilação estática da versão de Xbox 360 (2008) para Windows (Direct3D 12) e para o Xbox Series em modo desenvolvedor (UWP). Não é emulação: o programa do console vira código nativo, na máquina de quem tem o jogo.

**Este projeto não distribui o jogo.** Nem aqui nem nas releases há código, shaders, texturas, sons ou vídeos dele. Cada pessoa fornece os arquivos da própria cópia.

## Estado (0.8, experimental)
- Abre, carrega e é jogável no PC. No Xbox Series S já rodou em testes; as versões 0.7 e 0.8 ainda não foram testadas no console.
- 60 quadros por segundo sem mudar a velocidade do jogo. Meta: 1080p/60 estável no Series S.
- 90 e 120 quadros por segundo, **experimentais**: entraram a pedido dos usuários e não foram testados, por limitações do computador usado para desenvolver. Só fazem diferença numa tela de 90 ou 120 Hz; se algo correr rápido demais, volte para 60.
- Resolução interna de 720p a 4K, bordas lisas, filtro de texturas e um visual mais escuro opcional.
- Launcher no PC e no Xbox: pasta do jogo, opções de imagem, preparo dos shaders antes de começar.
- PC: tela cheia, teclado e mouse configuráveis, controle.
- Ainda não foi jogado do começo ao fim.

## Como usar
Nas [releases](../../releases) há um kit para cada alvo. Ele não traz nada do jogo: monta o programa no seu PC a partir dos arquivos da sua cópia.

### O que você precisa
- **A sua cópia do jogo**, de Xbox 360, extraída em uma pasta. Só serve a versão testada (Media ID `638BF87A`); o kit confere antes de começar. Como preparar: [Preparar a pasta do jogo](#preparar-a-pasta-do-jogo).
- Um PC com Windows 10/11 de 64 bits, 16 GB de memória e uns 6 GB livres.
- [MSYS2](https://www.msys2.org) instalado em `C:\msys64` (a pasta padrão). O kit oferece instalar o compilador nele.

### Preparar a pasta do jogo
O kit não lê disco, ISO nem pacote: ele precisa dos arquivos do jogo soltos numa pasta comum do Windows. Faça isso uma vez só; a mesma pasta serve para o PC e para o Xbox.

**Versão testada**

| | |
|---|---|
| Jogo | Spider-Man: Web of Shadows, Xbox 360, disco (2008) |
| Title ID | `41560815` |
| Media ID | `638BF87A` (disco 1 de 1, código de região `FFFFFFFF`) |
| `default.xex` | 14.528.512 bytes, SHA-256 `3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c` |
| Textos | inglês (`packs\globaltext_ENGLISH.XEPACK`) |
| Atualização (TU) | não usada: o kit usa só o `default.xex` do disco |

O kit compara o SHA-256 do `default.xex` com o da tabela. Se for diferente, ele para com a mensagem "Este default.xex é de outra versão do jogo". Outras versões (de outra região, de Games on Demand ou com o `default.xex` modificado) não são aceitas por enquanto.

**1. De onde vem a cópia**

Use só o seu próprio jogo: o seu disco, ou uma cópia que você mesmo fez dele. Este projeto não indica onde baixar o jogo e não aceita pedidos disso. Dependendo do que você tem, o ponto de partida é um destes:

- **Uma pasta já extraída** (por exemplo, copiada do HD de um Xbox 360 desbloqueado): pule para o passo 3.
- **Uma imagem `.iso` do seu disco**: siga o passo 2.
- **Um pacote Games on Demand (GOD)**, aquela pasta com um arquivo de nome comprido sem extensão e uma pasta `<nome>.data`: converta antes para `.iso` com o [GOD2ISO](https://github.com/raburton/god2iso/releases/latest) e siga o passo 2. Uma cópia GOD pode ter outro `default.xex`; se tiver, o kit avisa.

Quem tem um Xbox 360 desbloqueado (RGH/JTAG) pode copiar o disco direto para uma pasta pelo próprio console, com o **DVD Extract** do FreeStyle Dash ou o **Disc Ripper** do Aurora, e passar a pasta para o PC por FTP (com o [FileZilla](https://filezilla-project.org), por exemplo). Quem só tem o disco e um PC precisa de um leitor com firmware próprio para isso; o [guia do Redump](https://wiki.redump.info/index.php?title=Microsoft_Xbox_and_Xbox_360_Dumping_Guide) explica. Instalar o disco no HD de um Xbox 360 comum não serve: o que fica lá é um pacote preso ao console.

**2. Extrair a ISO (Windows)**

Qualquer um destes programas gratuitos e de código aberto faz isso:

- **[extract-xiso](https://github.com/XboxDev/extract-xiso/releases)** (linha de comando). Baixe o `.zip` de Windows da última release, extraia, e no Prompt de Comando, dentro da pasta dele, rode:
  ```
  extract-xiso.exe -d "D:\Jogos\WebOfShadows" "D:\Imagens\WebOfShadows.iso"
  ```
  O primeiro caminho é a pasta que vai ser criada; o segundo, a sua ISO. Espere aparecer o resumo com o número de arquivos extraídos.
- **[XisoGUI](https://github.com/TheRealNextria/XisoGUI/releases)**, uma janela por cima do extract-xiso para quem não quer usar o Prompt: extraia o `.zip`, abra o programa, adicione a ISO em **Add files...**, escolha a pasta de saída e clique em **Run**.
- **[xdvdfs](https://github.com/antangelo/xdvdfs/releases)**, outra opção de linha de comando: `xdvdfs unpack "D:\Imagens\WebOfShadows.iso" "D:\Jogos\WebOfShadows"`.

Precisa de uns 8 GB livres na unidade de destino (um disco de Xbox 360 tem até uns 7 GB; só a pasta `sound` passa de 1,3 GB).

**3. Como a pasta deve ficar**

Abrindo a pasta do jogo, você vê os arquivos direto, sem outra pasta no meio:

```
D:\Jogos\WebOfShadows\
├── default.xex
├── game_shared.ini
├── amalga.toc
├── movies\
├── packs\        (MEGACITY.XEPACK, globaltext_ENGLISH.XEPACK e outros)
├── sound\
└── (outros arquivos do disco: deixe todos)
```

Se a ISO tinha uma pasta `$SystemUpdate`, ela não é do jogo e pode ser apagada. Não renomeie nem mova nada lá dentro.

**4. Conferir a versão antes de montar**

No PowerShell (botão direito no menu Iniciar > Terminal):

```
Get-FileHash "D:\Jogos\WebOfShadows\default.xex" -Algorithm SHA256
```

O resultado tem de ser `3183F0BEAB0DF589137DA4430DE4AC6716D281FD732B7C6B71D153140ADD479C`. Em **Propriedades** do arquivo, o tamanho tem de ser 14.528.512 bytes. Se você tiver Python, `python scripts\inspect_xex.py "D:\Jogos\WebOfShadows\default.xex" --expect-media-id 638BF87A` (deste repositório) mostra o Title ID e o Media ID.

**Erros comuns**
- **Pasta dentro de pasta** (`WebOfShadows\WebOfShadows\default.xex`): escolha a pasta de dentro, a que tem o `default.xex`.
- **Extração pela metade** (faltam `sound`, `packs` ou `movies`, ou o programa parou com erro): apague a pasta e extraia de novo, com espaço livre suficiente. O launcher só reconhece a pasta se achar `default.xex`, `sound` e `packs`.
- **Caminho com acentos ou muito longo** (`C:\Users\João\Área de Trabalho\...`): use algo curto e simples, como `D:\Jogos\WebOfShadows`.
- **`default.xex` de outra versão**: confira a tabela acima. O kit não aplica atualizações (TU) nem aceita um `default.xex` trocado.
- **No Xbox**: copie a pasta inteira para o pendrive, na raiz ou até duas pastas abaixo (ex.: `E:\Jogos\WebOfShadows`). É até aí que o launcher procura.

### PC
Precisa também de uma placa de vídeo com DirectX 12.

1. Baixe `SpiderUWP-0.8.0-kit-pc.zip` e extraia em uma pasta de caminho curto e sem acentos (ex.: `D:\SpiderKit`).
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

5. Baixe `SpiderUWP-0.8.0-kit-xbox.zip` e extraia em uma pasta de caminho curto e sem acentos.
6. Abra `MONTAR.bat` e escolha a pasta do jogo. No fim sai o arquivo `SpiderUWP-Xbox.msix`.

**Instalar e jogar**

7. No navegador do PC, abra o endereço do Device Portal. O aviso de certificado é esperado.
8. Em **Settings**, marque **Treat UWP apps as games by default**. Sem isso o console dá só 1 GB de memória ao programa, em vez de 5 GB, e o jogo não cabe.
9. Na página inicial do portal, adicione e instale o `SpiderUWP-Xbox.msix`.
10. Copie a pasta do jogo para o pendrive (NTFS ou exFAT), conecte no Xbox, abra o Spider UWP e escolha a pasta.

Atualizar o app mantém os saves; desinstalar apaga.

### Se algo der errado
- **"Este default.xex é de outra versão do jogo"**: a sua cópia não é a do Media ID `638BF87A`, a única aceita por enquanto. Veja [Preparar a pasta do jogo](#preparar-a-pasta-do-jogo).
- **A montagem parou**: o motivo está em `trabalho\montar.log`, na pasta do kit, ou na própria janela. Rodar `MONTAR.bat` de novo continua de onde parou.
- **Travadinhas no começo**: na primeira vez que cada cena aparece os shaders são traduzidos na hora. Eles ficam guardados e carregam antes do jogo nas próximas vezes.

**O programa montado contém código do jogo convertido: é para uso próprio, com a sua cópia. Não distribua.**

## No repositório
- `tools/boot_probe`: o que o jogo espera do sistema do console (memória, threads, arquivos, som, comandos de vídeo).
- `tools/render`: o vídeo do console em Direct3D 12 e a tradução dos shaders.
- `tools/host`: os programas de PC e de Xbox, e o launcher.
- `scripts`: a recompilação. `tools/kit`: os kits das releases.
- `docs`: o [estado](docs/STATE.md) da versão atual, as [mudanças](docs/CHANGELOG.md), a [recompilação](docs/RECOMP_PIPELINE.md) e o [desenho](docs/RENDER_PLAN.md). O diário antigo está em `docs/arquivo`.

`python scripts/verify_repo.py` confere que nada do jogo entrou no Git.

## Usa
[XenonRecomp](https://github.com/hedge-dev/XenonRecomp) e [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (MIT), [FFmpeg](https://ffmpeg.org) (LGPL, só o decodificador XMA), [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler).

## Licença
O código deste repositório é MIT ([LICENSE](LICENSE)), menos `tools/audio/wos_xma_codec.c`, que é LGPL 2.1 ou posterior. Os avisos dos projetos usados estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Nenhuma dessas licenças cobre o jogo.

Projeto independente, sem ligação com Activision, Marvel, Treyarch, Shaba ou Microsoft.
