"""SEN-150: keeper dive montages from the Mixamo GK_DiveSave clips, set on the player Blueprints.

Run ue_keeper_setup.py after it: that one puts the better, mirrored dive on the left.

Run headless with the editor CLOSED, after building the C++ (needs ASoccerCharacter::DiveLeftMontage / DiveRightMontage):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_keeper_dive_setup.py

Safe to rerun. Montages are FullBody with Inertialization blends, like the others (ue_anim_bp_setup.build_montage).
Clip direction, measured from the root bone: GK_DiveSave travels to the body's left, GK_DiveSave2 to its right
(same on Cat and Duck). ASoccerAIController::ActKeeper picks by which side of the body the dive goes.
To swap a clip: delete the AM_*_GK_Dive*.uasset with the editor closed, change CLIPS and rerun.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MONTAGES = "/Game/Characters/Montages"
CLIPS = {  # property on ASoccerCharacter: (montage name suffix, Mixamo clip suffix)
    "dive_left_montage": ("GK_DiveLeft", "GK_DiveSave"),
    "dive_right_montage": ("GK_DiveRight", "GK_DiveSave2"),
}


def save(asset):
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + asset.get_path_name()


def build_montage(name, source, slot="FullBody"):
    seq = unreal.load_asset(source)
    assert seq, "missing clip " + source
    path = "%s/%s" % (MONTAGES, name)
    if EAL.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", seq)
        f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
        m = ASSET_TOOLS.create_asset(name, MONTAGES, unreal.AnimMontage, f)
    assert m.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == seq, \
        "%s plays another clip: delete it (editor closed) and rerun" % path
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]  # array items are copies: edit, then write the item and the array back
    track.set_editor_property("slot_name", slot)
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    assert str(m.get_editor_property("slot_anim_tracks")[0].slot_name) == slot, name
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


for char in ("Cat", "Duck"):
    montages = {prop: build_montage("AM_%s_%s" % (char, name), "/Game/Animations/Mixamo/Goalkeeper/AS_%s_%s" % (char, clip))
                for prop, (name, clip) in CLIPS.items()}
    bp_path = "/Game/Characters/Player/BP_%s_Player" % char
    bp = unreal.load_asset(bp_path)
    cdo = unreal.get_default_object(bp.generated_class())
    for prop, m in montages.items():
        cdo.set_editor_property(prop, m)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for prop, m in montages.items():
        assert cdo.get_editor_property(prop) == m, "%s.%s not set" % (bp_path, prop)
    save(bp)
    unreal.log("SEN150 %s dive montages set: %s" % (char, ", ".join(m.get_name() for m in montages.values())))
unreal.log("SEN150 keeper dive setup done")
