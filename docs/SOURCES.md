# Projetos usados

Atualizado em 31/12/2026. As pesquisas de novembro sobre outras recompilações estão em [arquivo/SOURCES.md](arquivo/SOURCES.md), [arquivo/UPSTREAM_AUDIT.md](arquivo/UPSTREAM_AUDIT.md) e [arquivo/OLDESTBEN_BUILD_AUDIT.md](arquivo/OLDESTBEN_BUILD_AUDIT.md).

| Projeto | Versão fixada | Onde |
|---|---|---|
| [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) | `ddd128bcca99fe8bfbb99bea583c972351fa6ace` e submódulos conferidos por SHA | `scripts/build_xenon_toolchain.sh` |
| [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) | `70a084c2392378818a4da4086e8e3420b4c3ea8d`, com `tools/render/xenosrecomp-wos.patch` | `.github/workflows/baseline.yml`, `tools/render/build_*.sh` |
| [FFmpeg](https://ffmpeg.org) | 7.1.1 (código-fonte publicado nas releases) | `tools/audio/build_xma_codec.sh` |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | o do SDK do Windows | `tools/host/package_uwp.ps1`, kit de PC |

Licenças: [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).
