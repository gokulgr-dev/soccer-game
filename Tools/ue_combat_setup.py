"""SEN-112: combat montages from the Mixamo clips, set on the player Blueprints.

Run headless with the editor CLOSED, after building the C++ (needs the ASoccerCharacter combat montage properties and SoccerImpactNotify):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_combat_setup.py

Safe to rerun. FullBody montages with Inertialization blends, like ue_keeper_dive_setup.build_montage.
Stand-ins until SEN-111 (Maya batch 2): flying kick = Mixamo FlyingKick, fall = FallBack, lie = FallenIdle, get-up = GetUp,
stomp = the Pass montage, head kick = the Shot montage (the existing Maya/Mixamo kick clips).
Adds a SoccerImpactNotify at 45% of the flying kick, and a MotionWarping window (warp target AttackTarget) over its first 40%.
To swap a clip: delete the AM_*.uasset with the editor closed, change CLIPS and rerun.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MONTAGES = "/Game/Characters/Montages"
COMBAT = "/Game/Animations/Mixamo/Combat"
CLIPS = {  # property on ASoccerCharacter: (montage name suffix, Mixamo clip suffix)
    "flying_kick_montage": ("FlyingKick", "FlyingKick"),
    "hit_fall_montage": ("HitFall", "FallBack"),
    "fallen_idle_montage": ("FallenIdle", "FallenIdle"),
    "get_up_montage": ("GetUp", "GetUp"),
}
EXISTING = {"stomp_montage": "Pass", "head_kick_montage": "Shot"}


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


def add_kick_notifies(m):
    """Impact at 45% and a MotionWarping window over the first 40% of the flying kick."""
    lib = unreal.AnimationLibrary
    length = m.get_editor_property("sequence_length")
    if "Combat" in [str(n) for n in lib.get_animation_notify_track_names(m)]:
        lib.remove_animation_notify_events_by_track(m, "Combat")  # rerun: start clean
    else:
        lib.add_animation_notify_track(m, "Combat")
    lib.add_animation_notify_event(m, "Combat", length * 0.45, unreal.SoccerImpactNotify)
    state = lib.add_animation_notify_state_event(m, "Combat", 0.0, length * 0.4, unreal.AnimNotifyState_MotionWarping)
    warp = unreal.new_object(unreal.RootMotionModifier_SkewWarp, outer=state)
    warp.set_editor_property("warp_target_name", "AttackTarget")
    state.set_editor_property("root_motion_modifier", warp)
    save(m)


for char in ("Cat", "Duck"):
    montages = {prop: build_montage("AM_%s_%s" % (char, name), "%s/AS_%s_%s" % (COMBAT, char, clip))
                for prop, (name, clip) in CLIPS.items()}
    add_kick_notifies(montages["flying_kick_montage"])
    for prop, kind in EXISTING.items():
        montages[prop] = unreal.load_asset("%s/AM_%s_%s" % (MONTAGES, char, kind))
        assert montages[prop], "missing AM_%s_%s" % (char, kind)
    bp_path = "/Game/Characters/Player/BP_%s_Player" % char
    bp = unreal.load_asset(bp_path)
    cdo = unreal.get_default_object(bp.generated_class())
    for prop, m in montages.items():
        cdo.set_editor_property(prop, m)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    for prop, m in montages.items():
        assert cdo.get_editor_property(prop) == m, "%s.%s not set" % (bp_path, prop)
    save(bp)
    unreal.log("SEN112 %s combat montages set: %s" % (char, ", ".join(m.get_name() for m in montages.values())))
unreal.log("SEN112 combat setup done")
