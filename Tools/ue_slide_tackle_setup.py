"""Slide-tackle montages from the Mixamo slide clips, set as SlideTackleMontage on the player Blueprints.

Run headless with the editor CLOSED, after building the C++ (needs ASoccerCharacter::SlideTackleMontage):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_slide_tackle_setup.py
Safe to rerun. FullBody montage with Inertialization blends, like ue_combat_setup.build_montage.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MONTAGES = "/Game/Characters/Montages"
COMBAT = "/Game/Animations/Mixamo/Combat"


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
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]
    track.set_editor_property("slot_name", slot)
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


for char in ("Cat", "Duck"):
    m = build_montage("AM_%s_SlideTackle" % char, "%s/AS_%s_SlideTackle" % (COMBAT, char))
    bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % char)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("slide_tackle_montage", m)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert cdo.get_editor_property("slide_tackle_montage") == m, "slide_tackle_montage not set on " + char
    save(bp)
    unreal.log("SLIDE %s montage %s len %.2fs" % (char, m.get_name(), m.get_editor_property("sequence_length")))
unreal.log("SLIDE setup done")
