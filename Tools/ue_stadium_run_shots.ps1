<#
SEN-200: capture day stadium stills in a real -game window. Requires polish already applied.
Writes Saved/Screenshots/WindowsEditor/CROWD_STADIUM_*.png
#>
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
$Proj = Join-Path $Root 'SoccerGame.uproject'
$UE = Join-Path $env:USERPROFILE 'Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$shots = @(
  @{ name = 'broadcast_side'; cmd = 'Soccer.CrowdLook -4800 -3000 1050 0 200 100 Idle STADIUM_broadcast_side' }
  @{ name = 'south_stands'; cmd = 'Soccer.CrowdLook 0 -2600 650 0 -600 280 Idle STADIUM_south_stands' }
  @{ name = 'east_goal'; cmd = 'Soccer.CrowdLook 5200 0 850 0 0 120 Idle STADIUM_east_goal' }
  @{ name = 'corner_ne'; cmd = 'Soccer.CrowdLook 3600 2800 520 0 0 80 Idle STADIUM_corner_ne' }
  @{ name = 'high_endline'; cmd = 'Soccer.CrowdLook 0 -2300 520 0 800 180 Idle STADIUM_high_endline' }
)
foreach ($s in $shots) {
  Write-Host "SHOT $($s.name)"
  $p = Start-Process -FilePath $UE -ArgumentList "`"$Proj`" /Game/Maps/L_Match -game -windowed -ResX=1920 -ResY=1080 -ForceRes -nosplash -ExecCmds=`"$($s.cmd)`"" -PassThru -Wait
  if ($p.ExitCode -ne 0) { throw "exit $($p.ExitCode) on $($s.name)" }
}
Write-Host 'STADIUM SHOTS DONE'