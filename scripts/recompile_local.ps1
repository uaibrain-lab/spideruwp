# Windows-only, opt-in recompilation of a privately held XEX.
# XenonAnalyse and XenonRecomp are distinct upstream executables.
[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$Xex,
 [Parameter(Mandatory=$true)][string]$XenonAnalyse,
 [Parameter(Mandatory=$true)][string]$XenonRecomp,
 [Parameter(Mandatory=$true)][string]$PpcContext,
 [Parameter(Mandatory=$true)][string]$Config,
 [string]$ExpectedSha256 = "3183f0beab0df589137da4430de4ac6716d281fd732b7c6b71d153140add479c",
 [switch]$Run
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
foreach ($p in @($Xex,$XenonAnalyse,$XenonRecomp,$PpcContext,$Config)) {
 if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { throw "Missing input: $p" }
}
$Xex = (Resolve-Path -LiteralPath $Xex).Path
$XenonAnalyse = (Resolve-Path -LiteralPath $XenonAnalyse).Path
$XenonRecomp = (Resolve-Path -LiteralPath $XenonRecomp).Path
$PpcContext = (Resolve-Path -LiteralPath $PpcContext).Path
$Config = (Resolve-Path -LiteralPath $Config).Path
$hash = (Get-FileHash -LiteralPath $Xex -Algorithm SHA256).Hash.ToLowerInvariant()
if ($ExpectedSha256 -and $hash -ne $ExpectedSha256.ToLowerInvariant()) {
 throw "XEX hash mismatch. Expected $ExpectedSha256; got $hash. Do not reuse version-specific addresses."
}
$root = Split-Path -Parent $Config
$cfg = Get-Content -LiteralPath $Config -Raw
# Upstream XenonRecomp TOML has [main] paths relative to the config directory.
$main = [regex]::Match($cfg, '(?ms)^\s*\[main\]\s*$\s*(.*?)(?=^\s*\[|\z)')
if (-not $main.Success) { throw 'TOML missing [main] section' }
function Get-MainPath([string]$key) {
 $m = [regex]::Match($main.Groups[1].Value, '(?m)^\s*' + [regex]::Escape($key) + '\s*=\s*"([^"\r\n]+)"\s*(?:#.*)?$')
 if (-not $m.Success) { throw "TOML [main] missing quoted path: $key" }
 return [IO.Path]::GetFullPath((Join-Path $root $m.Groups[1].Value))
}
$configXex = Get-MainPath 'file_path'
$switchFile = Get-MainPath 'switch_table_file_path'
$outDir = Get-MainPath 'out_directory_path'
if (-not [string]::Equals($configXex, $Xex, [StringComparison]::OrdinalIgnoreCase)) {
 throw "TOML file_path does not match the SHA-verified XEX. Config: $configXex; input: $Xex"
}
# XenonRecomp applies an optional XEXP patch and can write patched_file_path.
# XenonAnalyse must analyze the SAME image that XenonRecomp recompiles.
$hasPatch = [regex]::IsMatch($main.Groups[1].Value, '(?m)^\s*patch_file_path\s*=')
$analysisXex = $Xex
$needsPatchBootstrap = $false
if ($hasPatch) {
 $patchFile = Get-MainPath 'patch_file_path'
 $patchedXex = Get-MainPath 'patched_file_path'
 if (-not (Test-Path -LiteralPath $patchFile -PathType Leaf)) { throw "Configured XEXP patch missing: $patchFile" }
 if (-not (Test-Path -LiteralPath $patchedXex -PathType Leaf)) {
  # XenonRecomp upstream creates patched_file_path automatically on first invocation.
  # Its initial codegen may fail without switch tables; only the patched XEX is needed here.
  $needsPatchBootstrap = $true
 } else {
  # A previously generated patched image can silently become stale if the source
  # XEX or XEXP is replaced. Never analyse one build and recompile another.
  $patchedTime = (Get-Item -LiteralPath $patchedXex).LastWriteTimeUtc
  $xexTime = (Get-Item -LiteralPath $Xex).LastWriteTimeUtc
  $patchTime = (Get-Item -LiteralPath $patchFile).LastWriteTimeUtc
  if ($patchedTime -lt $xexTime -or $patchedTime -lt $patchTime) {
   throw "Stale patched XEX: $patchedXex predates its XEX/XEXP inputs. Regenerate it using the same verified media and update before running analysis."
  }
 }
 $analysisXex = $patchedXex
}
# Reject ambiguous configurations: patch_file_path without patched_file_path is unsupported.
if (-not $hasPatch -and [regex]::IsMatch($main.Groups[1].Value, '(?m)^\s*patched_file_path\s*=')) {
 throw 'TOML has patched_file_path without patch_file_path; refuse ambiguous analysis target.'
}
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$privatePaths = @($Xex,$analysisXex,$switchFile,$outDir)
if ($hasPatch) { $privatePaths += $patchFile }
foreach ($path in $privatePaths) {
 $relative = [IO.Path]::GetFullPath($path)
 if ($relative.StartsWith($repoRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -or
     [string]::Equals($relative, $repoRoot, [StringComparison]::OrdinalIgnoreCase)) {
  throw "Private input/output must be outside the Git repository: $relative"
 }
}
Write-Host "Verified XEX SHA256: $hash"
if ($needsPatchBootstrap) { Write-Host "XEXP bootstrap required: XenonRecomp must create $patchedXex before XenonAnalyse." }
Write-Host "XenonAnalyse: $XenonAnalyse `"$analysisXex`" `"$switchFile`""
Write-Host "XenonRecomp: $XenonRecomp `"$Config`" `"$PpcContext`""
Write-Host "Output C++ directory: $outDir"
if (-not $Run) { Write-Host 'DRY RUN ONLY. Add -Run to execute both upstream tools.'; return }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $switchFile) | Out-Null
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
Push-Location $root
try {
 if ($needsPatchBootstrap) {
  $bootstrapStarted = [DateTime]::UtcNow.AddSeconds(-2)
  & $XenonRecomp $Config $PpcContext
  $bootstrapExit = $LASTEXITCODE
  if (-not (Test-Path -LiteralPath $patchedXex -PathType Leaf)) {
   throw "XEXP bootstrap failed (exit $bootstrapExit): XenonRecomp did not create patched XEX $patchedXex. Check upstream patching support/configuration."
  }
  # A failed initial codegen may still produce the patch, but an existing or
  # truncated file is not evidence that the current invocation produced it.
  $patchedInfo = Get-Item -LiteralPath $patchedXex
  if ($patchedInfo.Length -lt 4 -or $patchedInfo.LastWriteTimeUtc -lt $bootstrapStarted) {
   throw "XEXP bootstrap produced no fresh, nonempty patched XEX: $patchedXex"
  }
  $patchedStream = [IO.File]::OpenRead($patchedXex)
  try {
   $magic = New-Object byte[] 4
   if ($patchedStream.Read($magic, 0, 4) -ne 4 -or [Text.Encoding]::ASCII.GetString($magic) -ne 'XEX2') {
    throw "XEXP bootstrap output lacks XEX2 signature: $patchedXex"
   }
  } finally { $patchedStream.Dispose() }
  Write-Host "XEXP_BOOTSTRAP_OK: fresh XEX2 patch output; initial codegen exit=$bootstrapExit (not counted as completed)."
 }
 # Record the switch table before analysis. A zero exit code plus an old table
 # must not be mistaken for fresh jump-table analysis of this XEX version.
 $switchBefore = $null
 if (Test-Path -LiteralPath $switchFile -PathType Leaf) {
  $oldSwitch = Get-Item -LiteralPath $switchFile
  $switchBefore = "$($oldSwitch.Length):$($oldSwitch.LastWriteTimeUtc.Ticks)"
 }
 & $XenonAnalyse $analysisXex $switchFile
 if ($LASTEXITCODE -ne 0) { throw "XenonAnalyse failed: exit $LASTEXITCODE" }
 if (-not (Test-Path -LiteralPath $switchFile -PathType Leaf)) { throw "XenonAnalyse did not create $switchFile" }
 $newSwitch = Get-Item -LiteralPath $switchFile
 if ($newSwitch.Length -eq 0) { throw "XenonAnalyse generated an empty switch table: $switchFile" }
 $switchAfter = "$($newSwitch.Length):$($newSwitch.LastWriteTimeUtc.Ticks)"
 if ($null -ne $switchBefore -and $switchBefore -eq $switchAfter) {
  throw "XenonAnalyse exited successfully but switch table was not refreshed: $switchFile"
 }
 Write-Host "SWITCH_ANALYSIS_COMPLETED: $($newSwitch.Length) bytes (not yet proof of correct jump targets)."
 # A successful exit code alone is insufficient: XenonRecomp may leave pre-existing
 # output untouched. Require at least one newly created or modified C++ file.
 $before = @{}
 Get-ChildItem -LiteralPath $outDir -Filter '*.cpp' -File -Recurse -ErrorAction SilentlyContinue | ForEach-Object {
  $before[$_.FullName] = "$($_.Length):$($_.LastWriteTimeUtc.Ticks)"
 }
 & $XenonRecomp $Config $PpcContext
 if ($LASTEXITCODE -ne 0) { throw "XenonRecomp failed: exit $LASTEXITCODE" }
 $generated = @(Get-ChildItem -LiteralPath $outDir -Filter '*.cpp' -File -Recurse -ErrorAction SilentlyContinue)
 if ($generated.Count -eq 0) { throw "XenonRecomp returned success but generated no C++ in $outDir" }
 $changed = @($generated | Where-Object {
  $fingerprint = "$($_.Length):$($_.LastWriteTimeUtc.Ticks)"
  -not $before.ContainsKey($_.FullName) -or $before[$_.FullName] -ne $fingerprint
 })
 if ($changed.Count -eq 0) { throw "XenonRecomp exited successfully but no C++ files changed; refusing to report stale output as new codegen." }
 Write-Host "CODEGEN_COMPLETED: $($generated.Count) C++ files; $($changed.Count) created/updated in this invocation (not yet compiled, linked or boot-tested)."
} finally { Pop-Location }
