"""SEN-200 -game review stills via Soccer.CrowdLook (quits after each shot).

  UnrealEditor.exe SoccerGame.uproject /Game/Maps/L_Match -game -windowed -ResX=1920 -ResY=1080 -ForceRes
    -ExecCmds="Soccer.StadiumShots" -nosplash
Implemented in this script by registering a console command through Python at editor startup won't work in -game.
Use sequential launches instead (ue_stadium_run_shots.ps1).
"""
# This file documents cameras; runner is Tools/ue_stadium_run_shots.ps1

CAMERAS = (
    ("broadcast_side", -5500.0, -4200.0, 1350.0, 0.0, 0.0, 120.0),
    ("south_stands", 0.0, -2600.0, 650.0, 0.0, -600.0, 280.0),
    ("east_goal", 5200.0, 0.0, 850.0, 0.0, 0.0, 120.0),
    ("corner_ne", 3600.0, 2800.0, 520.0, 0.0, 0.0, 80.0),
    ("high_endline", 0.0, -7000.0, 2200.0, 0.0, 0.0, 400.0),
)