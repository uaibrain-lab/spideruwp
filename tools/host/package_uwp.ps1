# SPDX-License-Identifier: MIT
# Makes the app folder of wos_play_uwp and, with -Register, installs it on this PC
# from that folder (Windows developer mode). With -Pack, makes and signs an .msix
# for the Xbox Device Portal. The game stays out of it (the start screen finds it on
# a USB drive) unless -WithGame puts it in. The translated shaders come from the
# user's own game: the package is private and never goes into Git.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Game, [Parameter(Mandatory)][string]$Out,
      [string]$Shaders = "$Game\shader-cache", [switch]$Register, [switch]$Pack, [switch]$WithGame)
$Out = $Out.TrimEnd("\")
$ErrorActionPreference = 'Stop'
$repo = Resolve-Path "$PSScriptRoot\..\.."
$kits = 'C:\Program Files (x86)\Windows Kits\10'
New-Item -ItemType Directory -Force $Out, "$Out\shader-cache" | Out-Null
Copy-Item $Exe "$Out\wos_play_uwp.exe" -Force
Copy-Item "$repo\uwp\PlayAppxManifest.xml" "$Out\AppxManifest.xml" -Force
Copy-Item "$kits\Redist\D3D\x64\d3dcompiler_47.dll" $Out -Force
# Compiles the shaders the package does not have yet, while the game runs.
$dxc = Get-ChildItem "$kits\bin\10.*\x64\dxcompiler.dll" | Sort-Object FullName | Select-Object -Last 1
Copy-Item $dxc.FullName $Out -Force
python "$repo\scripts\generate_launcher_assets.py" "$Out\Assets"
# Shaders of an earlier version are of no use to this one.
Get-ChildItem "$Out\shader-cache" -Filter *.dxil | Where-Object { $_.Name -notlike '*.4.dxil' -and $_.Name -ne 'rectlist_gs.dxil' } | Remove-Item
robocopy $Shaders "$Out\shader-cache" *.4.dxil rectlist_gs.dxil pipelines.txt /NJH /NJS /NDL /NFL /NP | Out-Null
if ($WithGame) {
  foreach ($d in 'movies', 'sound', 'packs') { robocopy "$Game\$d" "$Out\game\$d" /E /NJH /NJS /NDL /NFL /NP | Out-Null }
  robocopy $Game "$Out\game" default.xex *.toc *.ini *.xzp *.bin /NJH /NJS /NDL /NFL /NP | Out-Null
} elseif (Test-Path "$Out\game") {
  throw "$Out\game holds a game: pass -WithGame, or use another folder"
}
if ($Register) {
  Add-AppxPackage -Register "$Out\AppxManifest.xml" -ForceApplicationShutdown
  Get-AppxPackage SpiderUWP.Play | Select-Object PackageFamilyName, InstallLocation
}
if ($Pack) {
  $bin = (Get-ChildItem "$kits\bin\10.*\x64\makeappx.exe" | Sort-Object FullName | Select-Object -Last 1).DirectoryName
  $msix = "$Out.msix"
  & "$bin\makeappx.exe" pack /o /d $Out /p $msix | Select-Object -Last 2
  if ($LASTEXITCODE) { throw 'makeappx failed' }
  # A throwaway test certificate: Dev Mode takes any signature.
  $cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=SpiderUWPDev' -KeyUsage DigitalSignature `
    -CertStoreLocation Cert:\CurrentUser\My -TextExtension '2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}'
  try {
    & "$bin\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint $msix
    if ($LASTEXITCODE) { throw 'signtool failed' }
    Export-Certificate -Cert $cert -FilePath "$Out.cer" | Out-Null
  } finally { Remove-Item "Cert:\CurrentUser\My\$($cert.Thumbprint)" -DeleteKey }
  Get-Item $msix | Select-Object FullName, Length
}
