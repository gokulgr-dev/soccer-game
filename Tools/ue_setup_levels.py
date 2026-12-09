"""SEN-97: create L_Match (Gokul, persistent) with L_Match_Art (Asmita, art sublevel, Always Loaded).
Run inside the UE editor, or headless:
UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_setup_levels.py
"""
import unreal

ART = "/Game/Maps/L_Match_Art"
MATCH = "/Game/Maps/L_Match"

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eal = unreal.EditorAssetLibrary

if not eal.does_asset_exist(ART):
    les.new_level(ART)
    les.save_current_level()

if not eal.does_asset_exist(MATCH):
    les.new_level(MATCH)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    unreal.EditorLevelUtils.add_level_to_world(world, ART, unreal.LevelStreamingAlwaysLoaded)
    les.save_all_dirty_levels()

unreal.log("SETUP_LEVELS done: " + MATCH + " streams " + ART)
