"""SEN-114: confrontation, celebration and taunt montages from the Mixamo clips, set on the player and referee Blueprints.

Run headless with the editor CLOSED, after building the C++ (needs the ASoccerCharacter confrontation montage properties):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_confrontation_setup.py
If that crashes (see the local-tooling note), run it in the full editor like ue_kick_notifies.py.

Safe to rerun; it logs "SEN114 confrontation setup done" on success. FullBody montages with Inertialization blends.
Stand-ins until SEN-111 (Maya batch 2) / SEN-101 (celebrations) land:
  argue = Mixamo Argue, shove = the existing Barge montage, referee stumble = ShovedBack, walk-off = WalkOff (sad walk),
  taunt = Taunt, celebrations = the existing AM_*_Celebration + Victory + FistPump (the hugger picks from the same list).
The referee is a BP_Cat_Player copy, so it gets the Cat montages.
To swap a clip: delete the AM_*.uasset with the editor closed, change CLIPS and rerun.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MONTAGES = "/Game/Characters/Montages"
ANIMS = "/Game/Animations/Mixamo"
CLIPS = {  # property on ASoccerCharacter: (montage name suffix, folder under Mixamo, clip suffix)
    "argue_montage": ("Argue", "Referee", "Argue"),
    "shoved_back_montage": ("ShovedBack", "Referee", "ShovedBack"),
    "walk_off_montage": ("WalkOff", "Referee", "WalkOff"),
    "taunt_montage": ("Taunt", "Celebrations", "Taunt"),
}
CELEBRATION_CLIPS = [("Victory", "Victory"), ("FistPump", "FistPump")]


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
    track = tracks[0]
    track.set_editor_property("slot_name", slot)
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


def set_props(bp_path, props, listed):
    bp = unreal.load_asset(bp_path)
    assert bp, "missing " + bp_path
    cdo = unreal.get_default_object(bp.generated_class())
    for prop, value in props.items():
        cdo.set_editor_property(prop, value)
    for prop, values in listed.items():
        cdo.set_editor_property(prop, values)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for prop, value in props.items():
        assert cdo.get_editor_property(prop) == value, "%s.%s not set" % (bp_path, prop)
    for prop, values in listed.items():
        assert len(cdo.get_editor_property(prop)) == len(values), "%s.%s not set" % (bp_path, prop)
    save(bp)


for char in ("Cat", "Duck"):
    props = {prop: build_montage("AM_%s_%s" % (char, name), "%s/%s/AS_%s_%s" % (ANIMS, folder, char, clip))
             for prop, (name, folder, clip) in CLIPS.items()}
    barge = unreal.load_asset("%s/AM_%s_Barge" % (MONTAGES, char))
    assert barge, "missing AM_%s_Barge" % char
    props["shove_montage"] = barge
    celebrations = [unreal.load_asset("%s/AM_%s_Celebration" % (MONTAGES, char))]
    assert celebrations[0], "missing AM_%s_Celebration" % char
    for name, clip in CELEBRATION_CLIPS:
        celebrations.append(build_montage("AM_%s_%s" % (char, name), "%s/Celebrations/AS_%s_%s" % (ANIMS, char, clip)))
    set_props("/Game/Characters/Player/BP_%s_Player" % char, props, {"celebration_montages": celebrations})
    unreal.log("SEN114 %s montages set: %s" % (char, ", ".join(m.get_name() for m in list(props.values()) + celebrations)))
    if char == "Cat":  # the referee is a Cat BP copy: it argues and stumbles with the Cat clips
        set_props("/Game/Characters/Referee/BP_Referee", {k: props[k] for k in ("argue_montage", "shoved_back_montage")}, {})
unreal.log("SEN114 confrontation setup done")
