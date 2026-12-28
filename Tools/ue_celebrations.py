"""Goal celebrations of both teams from clean motion capture, set on the two player Blueprints.

CheerRun is the client's 03_AA_Soccer_Player_Celebration_04_Anim (a run with the arms up, a fist pump, arms wide): it plays with its travel, as CelebrationRunMontage.
CheerArms and Cheer1 are done on the spot. All come from loco_loops.py: the engine's retarget makes the Cat stoop, the Cat's clips from the
shots run leaning to one side, and the Duck's hands would cover its eyes.
Run headless with the editor CLOSED, after ue_loco_clips.py with LOCO=import:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_celebrations.py -unattended -nullrhi
Safe to rerun; it logs "CHEER done".
"""
import os
import stat

import unreal

EAL, ANIMS, OUT = unreal.EditorAssetLibrary, "/Game/Animations/", "/Game/Characters/Montages"


def save(asset):
    path = asset.get_path_name().split(".")[0]
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed " + path


def montage(name, clip):
    seq, path = unreal.load_asset(ANIMS + clip), "%s/%s" % (OUT, name)
    assert seq, "missing " + clip
    if EAL.does_asset_exist(path):
        m = unreal.load_asset(path)
    else:
        f = unreal.AnimMontageFactory()
        f.set_editor_property("source_animation", seq)
        f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
        m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, OUT, unreal.AnimMontage, f)
    tracks = m.get_editor_property("slot_anim_tracks")
    track = tracks[0]
    assert track.anim_track.anim_segments[0].anim_reference == seq, name + " plays another clip"
    assert abs(m.get_play_length() - seq.get_play_length()) < .02, name + ": the clip has another length now, delete the montage and run this again"
    track.set_editor_property("slot_name", "FullBody")
    tracks[0] = track
    m.set_editor_property("slot_anim_tracks", tracks)
    m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
    m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
    save(m)
    return m


for char in ("Cat", "Duck"):
    clips = {n: "Celebrations/AS_%s_%s" % (char, n) for n in ("CheerRun", "CheerArms", "Cheer1")}
    made = {n: montage("AM_%s_%s" % (char, n), clip) for n, clip in clips.items()}
    seq = unreal.load_asset(ANIMS + clips["CheerRun"])
    assert unreal.AnimationLibrary.is_root_motion_enabled(seq), char + " CheerRun has no root motion"
    bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % char)
    cdo = unreal.get_default_object(bp.generated_class())
    spot = [made[n] for n in ("CheerArms", "Cheer1")]
    cdo.set_editor_property("celebration_run_montage", made["CheerRun"])
    cdo.set_editor_property("celebration_montages", spot)
    cdo.set_editor_property("celebration_montage", spot[0])
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert unreal.get_default_object(bp.generated_class()).get_editor_property("celebration_run_montage") == made["CheerRun"]
    save(bp)
    unreal.log("CHEER %s: %s" % (char, ", ".join("%s %.1fs" % (n, m.get_play_length()) for n, m in made.items())))
unreal.log("CHEER done")
