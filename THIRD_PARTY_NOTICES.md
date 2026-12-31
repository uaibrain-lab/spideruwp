# Avisos de terceiros

O código deste repositório está sob a licença MIT (arquivo [LICENSE](LICENSE)), com uma exceção: `tools/audio/wos_xma_codec.c` está sob LGPL 2.1 ou posterior, porque inclui um arquivo do FFmpeg ao ser compilado.

Nenhuma das licenças abaixo, nem a deste projeto, cobre o jogo. O programa que o kit monta contém código do jogo convertido e é só para uso próprio, com a sua cópia.

O repositório não guarda cópia dos projetos abaixo: os scripts e o CI baixam cada um na versão indicada. Os kits das releases levam os textos de licença na pasta `licencas`.

| Projeto | Para que serve aqui | Licença |
|---|---|---|
| [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) | converte o código PowerPC do `default.xex` em C++ | MIT |
| [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) | traduz os shaders do Xbox 360 (com o patch `tools/render/xenosrecomp-wos.patch`); `tools/render/wos_xenos_common.hlsli` vem do `shader_common.h` dele | MIT |
| [{fmt}](https://github.com/fmtlib/fmt) | usado pelo XenosRecomp | MIT |
| [FFmpeg](https://ffmpeg.org) 7.1.1 | só o decodificador WMA Pro/XMA, em `libwos_xma.a` (`tools/audio/build_xma_codec.sh`) | [LGPL 2.1 ou posterior](https://ffmpeg.org/legal.html) |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | compila os shaders traduzidos (`dxcompiler.dll`) | [University of Illinois/NCSA (LLVM Release License)](https://github.com/microsoft/DirectXShaderCompiler/blob/main/LICENSE.TXT) |
| [SDK do Windows](https://developer.microsoft.com/windows/downloads/windows-sdk/) | `d3dcompiler_47.dll`, `makeappx` e `signtool` no pacote do Xbox | termos da Microsoft para o SDK |

O XenonRecomp vai nos kits como código-fonte, com os submódulos dele, cada um com o próprio arquivo de licença em `xenonrecomp/thirdparty`: {fmt} (MIT), libmspack (LGPL 2.1), SIMDe (MIT), tiny-AES-c (Unlicense), toml++ (MIT) e xxHash (BSD 2-Clause). O programa montado na máquina da pessoa liga o XenonUtils do XenonRecomp (que usa parte desses submódulos) e o SIMDe.

Sobre o FFmpeg: quem recebe o programa montado pode trocar o decodificador por outra versão do FFmpeg recompilando `libwos_xma.a` com `tools/audio/build_xma_codec.sh` e montando de novo.

## XenonRecomp

```
MIT License

Copyright (c) 2025 hedge-dev and contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

- The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

- THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## XenosRecomp

```
MIT License

Copyright (c) 2025 hedge-dev and contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

- The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

- THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## {fmt}

```
Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```
