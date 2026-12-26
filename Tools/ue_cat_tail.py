"""Give the Cat's tail its own motion: run USoccerTailAnimInstance on the tail part of BP_Cat_Player.

The tail hung rigidly off the hips. The client's cat_tail_ABP (tail physics) was tried: the tail falls limp in a run, while the playblast's
streams straight back. That ABP is also set on the mesh itself as its post-process blueprint: it runs after the part's own anim class
and puts the rest pose back over it, so it is switched off on this part. A part with its own anim class is left out of Leader Pose (ASoccerCharacter::OnConstruction).
Editor closed: UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_cat_tail.py -unattended -nullrhi
Safe to rerun. Logs "TAIL done".
"""
import os
import stat

import unreal

BP = "/Game/Characters/Player/BP_Cat_Player"
SUBOBJ = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary

bp = unreal.load_asset(BP)
tail_class = unreal.SoccerTailAnimInstance.static_class()
found = 0
for handle in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp):
    data = SUBOBJ.k2_find_subobject_data_from_handle(handle)
    comp = SDL.get_object(data) if SDL.is_component(data) else None
    if isinstance(comp, unreal.SkeletalMeshComponent) and comp.get_skeletal_mesh_asset() and comp.get_skeletal_mesh_asset().get_name() == "cat_tail_fur":
        comp.set_editor_property("animation_mode", unreal.AnimationMode.ANIMATION_BLUEPRINT)
        comp.set_editor_property("anim_class", tail_class)
        comp.set_editor_property("disable_post_process_blueprint", True)
        body = comp.get_editor_property("body_instance")
        body.set_editor_property("simulate_physics", False)  # it has no collision, so it never simulated: only a warning for every Cat in the log
        comp.set_editor_property("body_instance", body)
        found += 1
        unreal.log("TAIL %s on %s, socket %s, %s" % (tail_class.get_name(), SDL.get_variable_name(data), comp.get_attach_socket_name(), comp.get_relative_transform()))
assert found, "no cat_tail_fur part on " + BP
unreal.BlueprintEditorLibrary.compile_blueprint(bp)
f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), BP[len("/Game/"):] + ".uasset")
os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)
assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False), "save failed: " + BP
unreal.log("TAIL done")
