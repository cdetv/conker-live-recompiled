# To-do 408: one-minute trials of stress_d3dcompile.exe (build.cmd puts it in _work\c408) per mode, counting the
# crashed ones. Modes: nolock (preprocess + compile, no lock), nopre (compile only, no lock), lock, lockall, procs (the
# control for bad RAM, 2026-12-09: -Threads processes of one thread each, no lock: the same load as nolock without two
# threads in one compiler; a trial counts as crashed when any of its processes did). 2026-12-09 on the faulty RAM:
# nolock 3 of 4, procs 4 of 4 (13 of 40 processes), the toolkit's lock 2 of 4: the RAM, not threads (to-do 408).
# With the new RAM: nolock and procs with no crash = the RAM is fine.
#   pwsh -File tests\d3dcompile_threads\trials.ps1 [-Modes nolock,lock] [-Trials 4] [-Seconds 60] [-Threads 10]
#        [-Keys <a ps_setups.bin>] [-Exe <another stress_d3dcompile.exe, e.g. beside the SDK's d3dcompiler_47.dll>]
param([string[]]$Modes = @('nolock', 'lockall'), [int]$Trials = 4, [int]$Seconds = 60, [int]$Threads = 10,
    [string]$Keys = '', [string]$Exe = '')
$Modes = @($Modes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Out = Join-Path $Repo '_work\c408'
if (-not $Exe) { $Exe = Join-Path $Out 'stress_d3dcompile.exe' }
if (-not $Keys) { $Keys = Join-Path $Repo '_work\mp6\save_b\shader_cache\ps_setups.bin' }
foreach ($m in $Modes) {
    $crash = 0
    for ($t = 1; $t -le $Trials; $t++) {
        if ($m -eq 'procs') {
            $ps = @(for ($k = 1; $k -le $Threads; $k++) {
                Start-Process -FilePath $Exe -ArgumentList @('1', "$Seconds", "keys=$Keys", 'pre') -NoNewWindow -PassThru `
                    -RedirectStandardOutput (Join-Path $Out "trial_procs_${t}_$k.txt")
            })
            $bad = 0; $done = 0
            foreach ($p in $ps) {
                $p.WaitForExit(($Seconds + 120) * 1000) | Out-Null
                if ($p.ExitCode -ne 0) { $bad++ }
                $l = (Get-Content (Join-Path $Out "trial_procs_${t}_$($ps.IndexOf($p) + 1).txt") |
                    Select-String -Pattern '^done: (\d+)' | Select-Object -Last 1)
                if ($l) { $done += [int]$l.Matches[0].Groups[1].Value }
            }
            if ($bad) { $crash++ }
            "procs trial {0}: {1} of {2} processes crashed, {3} compiles in the others" -f $t, $bad, $Threads, $done
            continue
        }
        $a = @("$Threads", "$Seconds", "keys=$Keys")
        if ($m -ne 'nopre') { $a += 'pre' }
        if ($m -notin 'nolock', 'nopre') { $a += $m }
        $txt = Join-Path $Out "trial_${m}_$t.txt"
        $p = Start-Process -FilePath $Exe -ArgumentList $a -NoNewWindow -PassThru -RedirectStandardOutput $txt
        $p.WaitForExit(($Seconds + 120) * 1000) | Out-Null
        $last = (Get-Content $txt | Select-String -Pattern 'compiles' | Select-Object -Last 1).Line
        if ($p.ExitCode -ne 0) { $crash++ }
        "{0} trial {1}: exit 0x{2:X} {3}" -f $m, $t, $p.ExitCode, $last
    }
    "== $m : $crash of $Trials trials crashed"
}
