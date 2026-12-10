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

# SEN-106: gameplay actors in L_Match (never in L_Match_Art: its validate() rejects them).
# Pitch 10500 x 6800 cm centred on the origin, grass at Z 0, goal lines at X = +-5250 (ue_build_match_art.py).
# Cats attack +X. Rerunning replaces every actor labelled GP_*.
# shortcut: 2 Cats and 1 idle Duck for the controls test; SEN-107 spawns the full 5v5 from DA_Formation_2_2.
CAPSULE_Z = 92.0  # ASoccerCharacter capsule half height 90, plus 2 cm clearance
GOAL_DEPTH = 50.0  # ASoccerGoal trigger half depth: its box sits just behind the line
GAMEPLAY = [
    # label, class, location, yaw, properties
    ("GP_Ball", unreal.SoccerBall, (0.0, 0.0, 11.0), 0.0, {}),
    ("GP_Goal_PosX", unreal.SoccerGoal, (5250.0 + GOAL_DEPTH, 0.0, 122.0), 0.0, {"scoring_team": unreal.Team.CAT}),
    ("GP_Goal_NegX", unreal.SoccerGoal, (-5250.0 - GOAL_DEPTH, 0.0, 122.0), 0.0, {"scoring_team": unreal.Team.DUCK}),
    ("GP_Cat_1", "/Game/Characters/Player/BP_Cat_Player", (-150.0, 0.0, CAPSULE_Z), 0.0, {}),
    ("GP_Cat_2", "/Game/Characters/Player/BP_Cat_Player", (-600.0, 1200.0, CAPSULE_Z), 0.0, {}),
    ("GP_Duck_1", "/Game/Characters/Player/BP_Duck_Player", (1500.0, 300.0, CAPSULE_Z), 180.0, {}),
]


def place_gameplay():
    les.load_level(MATCH)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for a in actors.get_all_level_actors():
        if a.get_actor_label().startswith("GP_"):
            actors.destroy_actor(a)
    for label, cls, loc, yaw, props in GAMEPLAY:
        if isinstance(cls, str):
            cls = eal.load_blueprint_class(cls)
        a = actors.spawn_actor_from_class(cls, unreal.Vector(*loc), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
        assert a, "failed to spawn " + label
        a.set_actor_label(label)
        for prop, value in props.items():
            a.set_editor_property(prop, value)
    assert les.save_current_level(), "saving L_Match failed (locked? run: git lfs lock Content/Maps/L_Match.umap)"
    placed = sorted(a.get_actor_label() for a in actors.get_all_level_actors() if a.get_actor_label().startswith("GP_"))
    assert placed == sorted(g[0] for g in GAMEPLAY), "L_Match gameplay actors: %s" % placed
    unreal.log("SETUP_LEVELS gameplay placed: " + ", ".join(placed))


place_gameplay()
