# SPDX-License-Identifier: MIT
# Monta o Spider UWP a partir da SUA copia do jogo. Nada do jogo vem neste kit, e o
# que sai daqui contem codigo do jogo: e so para voce, nao distribua.
param([string]$Jogo = '', [ValidateSet('pc', 'xbox')][string]$Alvo = '', [string]$Msys = 'C:\msys64',
      [string]$Trabalho = "$PSScriptRoot\trabalho", [switch]$Sim)
$ErrorActionPreference = 'Stop'
$kit = $PSScriptRoot
if (-not $Alvo) { $Alvo = (Get-Content "$kit\alvo.txt" -TotalCount 1).Trim() }
function Parar([string]$texto) { Write-Host "`n$texto" -ForegroundColor Yellow; exit 1 }

if (-not $Jogo) {
  Add-Type -AssemblyName System.Windows.Forms
  $d = New-Object System.Windows.Forms.FolderBrowserDialog
  $d.Description = 'Pasta da sua copia do jogo (a que tem default.xex, sound e packs)'
  if ($d.ShowDialog() -ne 'OK') { Parar 'Nenhuma pasta escolhida.' }
  $Jogo = $d.SelectedPath
}
$xex = Join-Path $Jogo 'default.xex'
if (-not (Test-Path -LiteralPath $xex -PathType Leaf)) { Parar "Nao achei default.xex em $Jogo" }
if ((Get-FileHash -LiteralPath $xex -Algorithm SHA256).Hash -ne '3183F0BEAB0DF589137DA4430DE4AC6716D281FD732B7C6B71D153140ADD479C') {
  Parar 'Este default.xex e de outra versao do jogo. O kit so conhece a do Media ID 638BF87A.'
}
$livre = (Get-Item $kit).PSDrive.Free / 1GB
if ($livre -and $livre -lt 6) { Parar ('Faltam uns 6 GB livres nesta unidade (ha {0:n1} GB).' -f $livre) }

$bash = "$Msys\usr\bin\bash.exe"
if (-not (Test-Path $bash)) { Parar "Instale antes o MSYS2 (https://www.msys2.org) em $Msys e rode de novo." }
$env:MSYSTEM = 'CLANG64'; $env:CHERE_INVOKING = '1'
$falta = @('clang', 'ld.lld', 'cmake', 'ninja', 'python') | Where-Object { -not (Test-Path "$Msys\clang64\bin\$_.exe") }
if ($falta) {
  Write-Host "Faltam no MSYS2: $($falta -join ', ')"
  if (-not $Sim -and (Read-Host 'Instalar agora? (s/n)') -ne 's') { exit 1 }
  $p = 'clang', 'lld', 'cmake', 'ninja', 'python' | ForEach-Object { "mingw-w64-clang-x86_64-$_" }
  & $bash -lc "pacman -S --needed --noconfirm $($p -join ' ')"
  if ($LASTEXITCODE) { Parar 'O pacman nao conseguiu instalar.' }
}
$winrt = ''
if ($Alvo -eq 'xbox') {
  $winrt = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\Include\10.*\cppwinrt' -Directory -ErrorAction SilentlyContinue |
    Sort-Object FullName | Select-Object -Last 1 -ExpandProperty FullName
  if (-not $winrt) { Parar 'Instale antes o SDK do Windows 10/11 (https://developer.microsoft.com/windows/downloads/windows-sdk/).' }
}

& $bash -l "$kit\fonte\tools\kit\montar.sh" $kit $Trabalho $xex $Alvo $winrt
if ($LASTEXITCODE) { Parar "Nao terminou. O registro esta em $Trabalho\montar.log" }

Write-Host "`n== 5/5 Juntando os arquivos"
if ($Alvo -eq 'pc') {
  $saida = "$kit\SpiderUWP-PC"
  New-Item -ItemType Directory -Force "$saida\shader-cache" | Out-Null
  Copy-Item "$Trabalho\pc\wos_play.exe" "$saida\SpiderUWP.exe" -Force
  Copy-Item "$kit\lib\dxcompiler.dll" $saida -Force
  Copy-Item "$kit\lib\rectlist_gs.dxil" "$saida\shader-cache" -Force
  Write-Host "`nPronto: $saida\SpiderUWP.exe" -ForegroundColor Green
} else {
  $env:PATH = "$Msys\clang64\bin;$env:PATH"
  $saida = "$kit\SpiderUWP-Xbox"
  & "$kit\fonte\tools\host\package_uwp.ps1" -Exe "$Trabalho\xbox\wos_play_uwp.exe" -Game $Jogo -Out $saida -Shaders "$kit\lib" -Pack
  Write-Host "`nPronto: $saida.msix (instale pelo Device Portal do Xbox em modo desenvolvedor)" -ForegroundColor Green
}
Write-Host 'O que foi montado contem codigo do jogo: use com a sua copia e nao distribua.'
