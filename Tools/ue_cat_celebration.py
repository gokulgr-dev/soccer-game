"""AM_Cat_Celebrate_Front: the cat's goal celebration with its face to the camera, from the client's SH03 (run toward camera, arms out).

AM_Cat_Celebration comes from SH33, a close-up from the side: the head points 55 to 68 degrees away from where the cat stands for the whole
clip, so it looks past the goal camera. This one stays within 26 degrees, chin level. No longer played: ue_celebrations.py replaced it.
Run headless with the editor CLOSED: UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_cat_celebration.py
Safe to rerun; it logs "CATCELEB done" on success.
"""
import unreal

EAL = unreal.EditorAssetLibrary
FOLDER, NAME = "/Game/Gameplay/Goal", "AM_Cat_Celebrate_Front"
seq = unreal.load_asset("/Game/Animations/Maya/Cat/AS_Cat_Celebrate_01_RM")
assert seq, "missing clip"
if EAL.does_asset_exist("%s/%s" % (FOLDER, NAME)):
    montage = unreal.load_asset("%s/%s" % (FOLDER, NAME))
else:
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property("source_animation", seq)
    factory.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
    montage = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.AnimMontage, factory)
tracks = montage.get_editor_property("slot_anim_tracks")
track = tracks[0]
track.set_editor_property("slot_name", "FullBody")
tracks[0] = track
montage.set_editor_property("slot_anim_tracks", tracks)
montage.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
montage.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
assert EAL.save_loaded_asset(montage, only_if_is_dirty=False), "save failed"
unreal.log("CATCELEB done, %.2f s" % montage.get_play_length())
