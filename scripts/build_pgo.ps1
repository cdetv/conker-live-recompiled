#Requires -Version 7
<#
.SYNOPSIS
    The profile-guided conker.exe (to-do 488): an instrumented build, a scripted training, the optimised link.

.DESCRIPTION
    Everything in build-pgo\ (its own folder; the day-to-day build\ is never touched):
      gen    configure CONKER_LTCG=ON CONKER_PGO=GEN, build: a slow conker.exe that counts what runs
      train  scripts\test\performance\pgo_train.py plays the routes (nobody at the pad), one .pgc each in build-pgo\pgo\
      use    CONKER_PGO=USE: links conker.exe again, laid out by that profile
    Every step stops on its first fault: a training route that did not get to its end, or a link that found no
    profile, never gives an exe. The instrumented exe and pgort140.dll never ship.
    About 35-40 minutes in all. Report and numbers: docs\research\compiler-test-488.md.

.PARAMETER Stage
    all (default), or one of gen, train, use.

.EXAMPLE
    pwsh scripts\build_pgo.ps1
    pwsh scripts\build_pgo.ps1 -Stage train -Routes field,bots
#>
param(
    [ValidateSet('all', 'gen', 'train', 'use')][string]$Stage = 'all',
    [string]$BuildDir = 'build-pgo',
    [string]$Routes = 'soak,war,bots,field,beach',
    [int]$Jobs = 2,             # training games at a time
    [int]$Parallel = 8,         # compile steps at a time
    [string]$GameDir = ''
)
$ErrorActionPreference = 'Stop'
$Repo  = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'pogo_mark.ps1')
$Dir   = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $Repo $BuildDir }
$Rel   = Join-Path $Dir 'Release'
$Pgo   = Join-Path $Dir 'pgo'
$Logs  = Join-Path $Repo '_work\pgo\build'
New-Item -ItemType Directory -Force $Logs, $Pgo | Out-Null
$Stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
if (-not $GameDir) {
    $m = Select-String -Path (Join-Path $Repo 'build\CMakeCache.txt') -Pattern '^CONKER_GAME_DIR:[A-Z]+=(.+)$' -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($m) { $GameDir = $m.Matches[0].Groups[1].Value } else { throw 'Pass -GameDir (build\ is not configured)' }
}
$VsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$VsPath  = & $VsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $VsPath) { throw 'Visual Studio with the C++ tools was not found' }

function Invoke-Build([string]$Mode) {
    # VsDevCmd only works inside cmd.exe: a .cmd file keeps the quoting simple (as package_release.ps1 does)
    $Log = Join-Path $Logs "${Mode}_$Stamp.log"
    $Cmd = Join-Path ([IO.Path]::GetTempPath()) "conker_pgo_$PID.cmd"
    Set-Content -LiteralPath $Cmd -Encoding ascii -Value @(
        '@echo off'
        "call `"$VsPath\Common7\Tools\VsDevCmd.bat`" -arch=x64 -no_logo || exit /b 1"
        "cmake -S `"$Repo`" -B `"$Dir`" -G `"Ninja Multi-Config`" -DCONKER_GAME_DIR=`"$GameDir`" -DCONKER_LTCG=ON -DCONKER_PGO=$Mode || exit /b 1"
        "cmake --build `"$Dir`" --config Release -j $Parallel"
    )
    $t = Get-Date
    try { cmd.exe /d /c $Cmd *> $Log } finally { Remove-Item -LiteralPath $Cmd }
    if ($LASTEXITCODE -ne 0) { Get-Content $Log -Tail 25 | Write-Host; throw "the $Mode build failed (exit code $LASTEXITCODE): $Log" }
    Write-Host ("PGO {0}: {1:N0} s, conker.exe {2:N1} MB" -f $Mode, ((Get-Date) - $t).TotalSeconds, ((Get-Item "$Rel\conker.exe").Length / 1MB))
    $Log
}

if ($Stage -in 'all', 'gen') {
    # An old profile must not be merged into this build's: every .pgc belongs to one build's objects
    Get-ChildItem $Pgo -Filter 'conker*.pg?' | Remove-Item -Force -Confirm:$false
    Remove-Item "$Rel\conker.exe" -Force -ErrorAction SilentlyContinue      # so the link runs even if nothing changed
    Invoke-Build 'GEN' | Out-Null
    if (-not (Test-Path "$Pgo\conker.pgd")) { throw "the instrumented link wrote no $Pgo\conker.pgd" }
}
if ($Stage -in 'all', 'train') {
    $Link = (Select-String -Path (Join-Path $Dir 'CMakeCache.txt') -Pattern '^CMAKE_LINKER:[A-Z]+=(.+)$').Matches[0].Groups[1].Value
    $t = Get-Date
    & "$Repo\.venv\Scripts\python.exe" -u "$Repo\scripts\test\performance\pgo_train.py" $Rel $Pgo --tools (Split-Path $Link) --routes $Routes --jobs $Jobs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'a training route failed: no profile, no PGO build' }
    Write-Host ("PGO training: {0:N0} s" -f ((Get-Date) - $t).TotalSeconds)
}
if ($Stage -in 'all', 'use') {
    if (-not (Get-ChildItem $Pgo -Filter 'conker!*.pgc') -and -not (Test-Path "$Pgo\conker.pgd")) { throw "no profile in $Pgo" }
    Remove-Item "$Rel\conker.exe" -Force -ErrorAction SilentlyContinue
    $Before = (Get-Item "$Pgo\conker.pgd").LastWriteTime
    Invoke-Build 'USE' | Out-Null
    # The link writes the training's .pgc files into the .pgd, and marks the exe as laid out by a profile
    if ((Get-Item "$Pgo\conker.pgd").LastWriteTime -le $Before) { throw "the link did not take the training's profile into $Pgo\conker.pgd" }
    $Mark = Get-PogoMark "$Rel\conker.exe"
    if ($Mark -ne 'PGU') { throw "conker.exe is not a profile-guided build (mark '$Mark')" }
    Write-Host "PGO build ready: $Rel\conker.exe"
}
