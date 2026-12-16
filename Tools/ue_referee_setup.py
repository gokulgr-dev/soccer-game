"""SEN-113: the referee's assets: DA_FoulRules, AM_Referee_ShowCard (with the CardShow notify) and BP_Referee.

Run headless with the editor CLOSED, after building the C++ (needs ASoccerReferee, USoccerFoulRules, USoccerCardShowNotify):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_referee_setup.py
If that crashes (see the local-tooling note), run it in the full editor like ue_kick_notifies.py.

Safe to rerun; it logs "SEN113 referee setup done" on success.
Stand-ins until SEN-111 / SEN-119 land (tracked on the Linear issue):
  * card clip   = Mixamo Point (AS_Cat_Point)  -> the Cheetah SH11 / SH29-31 clips
  * referee body = BP_Cat_Player copy          -> Cheetah mesh + kit material
UPDATE: both are done for the body. BP_Referee is now built on the real Cheetah mesh by Tools/ue_cheetah_mesh.py,
ue_cheetah_referee.py and ue_cheetah_blueprint.py; this script only creates DA_FoulRules and a first BP on a clean project.
To swap the clip: delete AM_Referee_ShowCard.uasset with the editor closed, change CLIP, rerun.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
RULES_DIR = "/Game/Gameplay/Rules"
REF_DIR = "/Game/Characters/Referee"
CLIP = "/Game/Animations/Mixamo/Referee/AS_Cat_Point"
SOURCE_BP = "/Game/Characters/Player/BP_Cat_Player"
NOTIFY_TRACK = "Card"
RAISE_FRACTION = 0.4  # same as ASoccerReferee's fallback: the arm is up at 40% of the clip


def save(asset):
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + asset.get_path_name()


def make_rules():
    path = RULES_DIR + "/DA_FoulRules"
    if EAL.does_asset_exist(path):
        return unreal.load_asset(path)
    rules = ASSET_TOOLS.create_asset("DA_FoulRules", RULES_DIR, unreal.SoccerFoulRules, unreal.DataAssetFactory())
    assert rules, "could not create " + path
    save(rules)  # the class defaults are the issue's rules; tune the values in the editor
    return rules


def make_montage():
    seq = unreal.load_asset(CLIP)
    assert seq, "missing clip " + CLIP
    path = REF_DIR + "/AM_Referee_ShowCard"
    if EAL.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", seq)
        f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
        m = ASSET_TOOLS.create_asset("AM_Referee_ShowCard", REF_DIR, unreal.AnimMontage, f)
    assert m.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == seq, \
        path + " plays another clip: delete it (editor closed) and rerun"
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]  # array items are copies: edit, then write the item and the array back
    track.set_editor_property("slot_name", "FullBody")
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    unreal.AnimationLibrary.remove_animation_notify_events_by_name(m, "CardShow")
    if NOTIFY_TRACK not in [str(n) for n in unreal.AnimationLibrary.get_animation_notify_track_names(m)]:
        unreal.AnimationLibrary.add_animation_notify_track(m, NOTIFY_TRACK)
    at = seq.get_play_length() * RAISE_FRACTION
    unreal.AnimationLibrary.add_animation_notify_event(m, NOTIFY_TRACK, at, unreal.SoccerCardShowNotify)
    save(m)
    unreal.log("SEN113 card montage: %.2fs clip, CardShow at %.2fs" % (seq.get_play_length(), at))
    return m


def make_blueprint(montage):
    path = REF_DIR + "/BP_Referee"
    if EAL.does_asset_exist(path):
        # BP_Referee is the Cheetah now (Tools/ue_cheetah_*.py). Rerunning this would put the stand-in montage back on it.
        unreal.log("SEN113 %s exists (built by ue_cheetah_blueprint.py): left alone" % path)
        return
    bp = EAL.duplicate_asset(SOURCE_BP, path)
    assert bp, "could not create " + path
    if not isinstance(unreal.get_default_object(bp.generated_class()), unreal.SoccerReferee):
        unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.SoccerReferee)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("card_montage", montage)
    cdo.set_editor_property("ai_forced_lod", 1)  # a duplicated BP keeps the player's value; the card cut gets close
    cdo.set_editor_property("hide_groom_on_ai", False)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert cdo.get_editor_property("card_montage") == montage, path + ".card_montage not set"
    assert cdo.get_editor_property("is_referee") is True, path + " is not a referee"
    save(bp)
    unreal.log("SEN113 %s ready" % path)


make_rules()
make_blueprint(make_montage())
unreal.log("SEN113 referee setup done")
