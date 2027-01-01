param(
    [string]$Exe = "$env:USERPROFILE\Desktop\bloop\bloop.exe",
    [string]$Out = (Join-Path (Split-Path -Parent $PSScriptRoot) "docs")
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path $Exe)) { throw "Bloop executable not found: $Exe" }
New-Item -ItemType Directory -Force $Out | Out-Null
$outFull = (Resolve-Path $Out).Path
$tmp = Join-Path $env:TEMP "bloop-shot-$PID"
New-Item -ItemType Directory -Force $tmp | Out-Null
try {
    $copy = Join-Path $tmp "bloop.exe"
    Copy-Item $Exe $copy -Force
    $arg = '--shot-dir ' + $outFull.Replace('\', '/').Replace(' ', '%20')
    $p = Start-Process -FilePath $copy -ArgumentList $arg -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "Headless screenshot capture failed rc=$($p.ExitCode)" }
} finally {
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
}
foreach ($name in @('screenshot.png', 'about.png')) {
    $f = Join-Path $outFull $name
    if (-not (Test-Path $f)) { throw "Missing capture: $f" }
    $h = (Get-FileHash $f -Algorithm SHA256).Hash
    Write-Output "$name $((Get-Item $f).Length) $h"
}
