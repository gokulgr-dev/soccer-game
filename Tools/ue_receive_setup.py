"""First touch: AM_<Char>_Receive from the Mixamo Receive clips, set as ReceiveMontage on the player Blueprints.

Run headless with the editor CLOSED, after building the C++ (needs ASoccerCharacter::ReceiveMontage):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_receive_setup.py
Safe to rerun. The left foot is up for the ball from 1.0 to 1.4 s; ASoccerCharacter::TickReceive plays only the part around it.
"""
import unreal

EAL = unreal.EditorAssetLibrary
LIB = unreal.AnimationLibrary
MONTAGES = "/Game/Characters/Montages"
CONTACT = 1.1  # s, measured: the foot is up and furthest forward

for char in ("Cat", "Duck"):
    name = "AM_%s_Receive" % char
    path = "%s/%s" % (MONTAGES, name)
    if not EAL.does_asset_exist(path):
        clip = unreal.load_asset("/Game/Animations/Mixamo/Ball/AS_%s_Receive" % char)
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("source_animation", clip)
        factory.set_editor_property("target_skeleton", clip.get_editor_property("skeleton"))
        unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, MONTAGES, unreal.AnimMontage, factory)
    montage = unreal.load_asset(path)
    tracks = montage.get_editor_property("slot_anim_tracks")
    track = tracks[0]  # array items are copies: edit, then write the item and the array back
    track.set_editor_property("slot_name", "FullBody")
    tracks[0] = track
    montage.set_editor_property("slot_anim_tracks", tracks)
    montage.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    montage.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    LIB.remove_animation_notify_events_by_name(montage, "KickContact")
    if "Kick" not in [str(n) for n in LIB.get_animation_notify_track_names(montage)]:
        LIB.add_animation_notify_track(montage, "Kick")
    LIB.add_animation_notify_event(montage, "Kick", CONTACT, unreal.SoccerKickContactNotify)
    assert EAL.save_loaded_asset(montage, only_if_is_dirty=False), "save failed " + path

    bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % char)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("receive_montage", montage)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert cdo.get_editor_property("receive_montage") == montage, "receive_montage not set on " + char
    assert EAL.save_loaded_asset(bp, only_if_is_dirty=False), "save failed BP_%s_Player" % char
    unreal.log("RECEIVE %s contact %.2f s" % (name, CONTACT))
unreal.log("RECEIVE setup done")
