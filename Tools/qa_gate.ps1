<#
SEN-207: one command that says whether the build is good. Close the editor first, and don't use the PC while the match runs.

  powershell -ExecutionPolicy Bypass -File Tools\qa_gate.ps1 [-MatchSeconds 60] [-SkipBuild]

Builds the editor target, runs every SoccerGame automation test, then plays an AI match in a real -game window and checks the
log, the kick releases, the frame times and the movement-shake counts. Exits 0 if every check passes, 1 if any fails.
Logs and the summary go to Saved\QA\<time>.
#>
param([int]$MatchSeconds = 60, [switch]$SkipBuild, [string]$Engine = "$env:USERPROFILE\Epic Games\UE_5.8\Engine")

$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
$Project = Join-Path $Root 'SoccerGame.uproject'
$Out = Join-Path $Root ("Saved\QA\" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Force $Out | Out-Null
$Checks = New-Object System.Collections.ArrayList

# Limits. Frame times: SEN-186. Timer releases: SEN-187.
# Shake, per player-minute: SEN-184 asks for 80% under the baseline, which was 27 flips, 26 toggles, 2.5 jumps and 1.8 jerks
# (two 60 s matches at 1080p on 2026-12-23). Jumps and jerks are rare, so use a longer -MatchSeconds to judge those two.
$MinFps = 60; $MaxP99 = 20; $MaxWorst = 50
$MaxShake = @{ flips = 5.4; toggles = 5.2; jumps = 0.5; jerks = 0.4 }

function Add-Check([string]$Name, [bool]$Pass, [string]$Detail) {
    [void]$Checks.Add([pscustomobject]@{ Result = $(if ($Pass) { 'PASS' } else { 'FAIL' }); Check = $Name; Detail = $Detail })
}

function Complete-Gate {
    $failed = @($Checks | Where-Object { $_.Result -eq 'FAIL' }).Count
    $text = ($Checks | Format-Table -AutoSize -Wrap | Out-String -Width 160).Trim()
    $text += "`r`n`r`n" + $(if ($failed) { "QA GATE: FAIL ($failed of $($Checks.Count) checks)" } else { "QA GATE: PASS ($($Checks.Count) checks)" }) + $(if ($SkipBuild) { ' - BUILD SKIPPED' })
    $text | Out-File (Join-Path $Out 'summary.txt') -Encoding utf8
    Write-Host "`r`n$text`r`nLogs: $Out"
    exit [int]($failed -gt 0)
}

# Runs a program, stopping it (and only it) if it hangs. Returns the exit code, or $null after a timeout.
function Invoke-Stage([string]$Exe, [string]$Arguments, [int]$TimeoutSeconds) {
    $p = Start-Process $Exe -ArgumentList $Arguments -PassThru -WindowStyle Hidden
    $null = $p.Handle # Windows PowerShell loses ExitCode without this
    if (-not $p.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $p.Id -Force; return $null }
    return $p.ExitCode
}

# The capture groups of the first line that matches, as strings; $null if no line does.
function Get-Match($Lines, [string]$Pattern) {
    $hit = $Lines | Select-String $Pattern | Select-Object -First 1
    if ($hit) { return ,@($hit.Matches[0].Groups | Select-Object -Skip 1 | ForEach-Object { $_.Value }) }
}

# A clock that was moved back makes UnrealBuildTool skip changed files and report "up to date".
$dll = Join-Path $Root 'Binaries\Win64\UnrealEditor-SoccerGame.dll'
if ((Test-Path $dll) -and (Get-Item $dll).LastWriteTime -gt (Get-Date).AddMinutes(1)) {
    Add-Check 'Clock' $false 'The game DLL is dated in the future: fix the Windows clock, then rebuild'
    Complete-Gate
}

if ($SkipBuild) {
    Write-Host 'BUILD SKIPPED: this checks the last build, not the current source.'
} else {
    Write-Host 'Building...'
    $log = Join-Path $Out 'build.log'
    & "$Engine\Build\BatchFiles\Build.bat" SoccerGameEditor Win64 Development "-Project=$Project" -WaitMutex > $log
    $ok = $LASTEXITCODE -eq 0
    Add-Check 'Build' $ok $(if ($ok) { 'SoccerGameEditor Development' } else { "see $log" })
    if (-not $ok) { Complete-Gate }
}

Write-Host 'Running the automation tests...'
$log = Join-Path $Out 'tests.log'
$code = Invoke-Stage "$Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "`"$Project`" -ExecCmds=`"Automation RunTests SoccerGame;Quit`" -unattended -nopause -nullrhi -nosplash -abslog=`"$log`"" 600
$text = if (Test-Path $log) { Get-Content $log } else { @() }
$m = Get-Match $text 'Found (\d+) automation tests'
$found = if ($m) { [int]$m[0] } else { 0 }
$passed = @($text | Select-String 'Test Completed\. Result=\{Success\}').Count
Add-Check 'Tests' ($found -gt 0 -and $passed -eq $found -and $code -eq 0) "$passed of $found passed, exit code $code"

Write-Host "Playing an AI match for $MatchSeconds s..."
$log = Join-Path $Out 'match.log'
# -DisablePython: the editor's AI toolsets log Python errors in -game; no packaged build has them.
$code = Invoke-Stage "$Engine\Binaries\Win64\UnrealEditor.exe" "`"$Project`" -game -windowed -ForceRes -ResX=1920 -ResY=1080 -nosplash -DisablePython -abslog=`"$log`" -ExecCmds=`"SoccerDebugAIMatch,SoccerDebugPerf $MatchSeconds`"" ($MatchSeconds + 240)
$text = if (Test-Path $log) { Get-Content $log } else { @() }

$finished = $code -eq 0 -and @($text | Select-String 'SoccerDebugAIMatch: started').Count -gt 0 -and @($text | Select-String 'SoccerDebugPerf jitter over').Count -gt 0 # the last line it logs
Add-Check 'Match finished' $finished "exit code $code"

# LogScript warnings are Blueprint runtime errors ("Accessed None"), so the log check fails on them too.
$errors = @($text | Select-String '^(\[[^\]]*\])*\s*\w+: (Error|Fatal):|LogScript: Warning:|^Fatal error' | ForEach-Object { $_.Line -replace '^(\[[^\]]*\])+', '' } | Group-Object)
$warnings = @($text | Select-String '^(\[[^\]]*\])*\s*\w+: Warning:').Count
Add-Check 'Log errors' ($finished -and $errors.Count -eq 0) ("$($errors.Count) different errors, $warnings warnings" + $(if ($errors.Count) { ". First: " + $errors[0].Name }))

if ($finished) {
    $releases = @($text | Select-String 'KickContact: .* released the ball').Count
    $timer = @($text | Select-String 'KickContact: .* released by the timer').Count
    Add-Check 'Kick contact' ($releases -gt 0 -and $timer -eq 0) "$timer of $releases kicks released by the timer"

    $view = (Get-Match $text 'SoccerDebugPerf viewport (\d+x\d+ at \d+%)')[0]
    $gpu = Get-Match $text 'LogRHI:\s+Name: (.+)'
    Add-Check 'Resolution' ($view -eq '1920x1080 at 100%') "$view on $gpu"
    $fps = [double](Get-Match $text 'SoccerDebugPerf avg fps ([\d.]+)')[0]
    $m = Get-Match $text 'SoccerDebugPerf frame\s+avg\s+[\d.]+ ms\s+p99\s+([\d.]+) ms\s+worst\s+([\d.]+) ms'
    $p99 = [double]$m[0]; $worst = [double]$m[1]
    Add-Check 'Average fps' ($fps -ge $MinFps) "$fps (needs $MinFps)"
    Add-Check 'Frame p99' ($p99 -le $MaxP99) "$p99 ms (limit $MaxP99)"
    Add-Check 'Worst hitch' ($worst -le $MaxWorst) "$worst ms (limit $MaxWorst)"

    $m = Get-Match $text 'jitter over (\d+) player-seconds: flips (\d+)\s+toggles (\d+)\s+jumps (\d+)\s+jerks (\d+)'
    $minutes = [double]$m[0] / 60
    # Ten players, less goals and stoppages. A match stuck in kickoff or a stoppage would otherwise look perfectly smooth.
    $played = [double]$m[0] / (10 * $MatchSeconds)
    Add-Check 'Time in play' ($played -ge 0.4) ("{0:P0} of player time (needs 40%)" -f $played)
    $i = 1
    foreach ($kind in 'flips', 'toggles', 'jumps', 'jerks') {
        $count = [int]$m[$i++]
        $rate = if ($minutes) { [math]::Round($count / $minutes, 2) } else { 0 }
        Add-Check "Shake: $kind" ($minutes -gt 0 -and $rate -le $MaxShake[$kind]) "$rate per player-minute (limit $($MaxShake[$kind])), $count in all"
    }
}
Complete-Gate
