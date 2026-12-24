"""Give the Cat a shot with a real wind-up: AM_Cat_ShotWindup from the Mixamo Shot clip, set as BP_Cat_Player's ShotMontage.

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_shot_windup.py -unattended
Then run ue_kick_notifies.py and ue_audio_notifies.py. The Maya clip in AM_Cat_Shot meets the ball 0.15 s in, with no
wind-up to show; AM_Cat_Shot stays as the Cat's head kick. Safe to rerun.
"""
import unreal

EAL = unreal.EditorAssetLibrary
FOLDER, NAME = "/Game/Characters/Montages", "AM_Cat_ShotWindup"

path = "%s/%s" % (FOLDER, NAME)
if not EAL.does_asset_exist(path):
    clip = unreal.load_asset("/Game/Animations/Mixamo/Ball/AS_Cat_Shot")
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property("source_animation", clip)
    factory.set_editor_property("target_skeleton", clip.get_editor_property("skeleton"))
    unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.AnimMontage, factory)
montage = unreal.load_asset(path)
tracks = montage.get_editor_property("slot_anim_tracks")
track = tracks[0]  # array items are copies: edit, then write the item and the array back
track.set_editor_property("slot_name", "FullBody")
tracks[0] = track
montage.set_editor_property("slot_anim_tracks", tracks)
montage.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
montage.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
assert EAL.save_loaded_asset(montage, only_if_is_dirty=False), "save failed " + path

bp = unreal.load_asset("/Game/Characters/Player/BP_Cat_Player")
unreal.get_default_object(bp.generated_class()).set_editor_property("shot_montage", montage)
assert EAL.save_loaded_asset(bp, only_if_is_dirty=False), "save failed BP_Cat_Player"
unreal.log("SHOTWINDUP done")
