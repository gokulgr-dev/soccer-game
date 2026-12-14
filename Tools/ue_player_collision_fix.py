"""SEN-150: only the capsule (and the engine's CharacterMesh0) may collide on BP_Cat_Player / BP_Duck_Player.

Why: BP_Cat_Player carried a Cat-Whiskers StaticMeshComponent on BlockAllDynamic with collision on. It deflected the ball
and blocked other players' capsules, so whichever team used the Cat Blueprint won about 3 in 4 goals (soaks with the
Blueprints swapped between teams followed the Blueprint, not the side of the pitch). The Duck has no such part.

Run headless with the editor CLOSED:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_player_collision_fix.py
Safe to rerun: parts already on NoCollision are left alone. Needs the .uasset files unlocked for you (git lfs lock).
"""
import unreal

EAL = unreal.EditorAssetLibrary
SUBOBJ = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary
KEEP = ("CapsuleComponent", "Mesh")  # the capsule is the collision body; Mesh is CharacterMesh0 (query only, no mesh asset)

for char in ("Cat", "Duck"):
    path = "/Game/Characters/Player/BP_%s_Player" % char
    bp = unreal.load_asset(path)
    changed = []
    for h in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp):
        d = SUBOBJ.k2_find_subobject_data_from_handle(h)
        if not SDL.is_component(d):
            continue
        comp = SDL.get_object(d)
        name = str(SDL.get_variable_name(d))
        if not isinstance(comp, unreal.PrimitiveComponent) or name in KEEP:
            continue
        if comp.get_collision_enabled() != unreal.CollisionEnabled.NO_COLLISION:
            comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            changed.append(name)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert EAL.save_loaded_asset(bp, only_if_is_dirty=False), "save failed: " + path
    unreal.log("SEN150 %s collision off on %d parts: %s" % (char, len(changed), sorted(set(changed))))
unreal.log("SEN150 player collision fix done")
