"""Bring the motion capture out as plain pose data, and bring the finished running loops and celebrations back in (see loco_loops.py).

  LOCO=dump    writes Saved/Loco/poses/<clip>.json + .bin: every body bone's local transform, reference pose first, then each frame
  LOCO=import  reads Saved/Loco/loops.json + .bin, writes /Game/Animations/Locomotion/AS_<Char>_<Loop> and Celebrations/AS_<Char>_<Cheer>, and lays out
               BS_<Char>_Locomotion again: rows at 0 (ready stance), 150 (walk), 380 (run) and 600 cm/s (sprint), a direction every 45 deg.
               The loops are made at those speeds on the ground, so AnimSpeedScale on the two player Blueprints becomes 1.
  LOCO=slide   reads Saved/Loco/slide.json + .bin, writes AS_<Char>_Slide and AS_Duck_Flinch, makes the slide and hit-by-ball montages, and sets them on the player Blueprints
  LOCO=falls   reads Saved/Loco/falls.json + .bin, writes AS_<Char>_{Fall,Lie,Up}{Front,Back} and their montages, and sets them on the player Blueprints
Editor closed:
  set LOCO=dump && UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_loco_clips.py -unattended -nullrhi
Logs "LOCO done".
"""
import array
import json
import os
import stat

import unreal

POSE, LOCAL = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.LOCAL
EAL = unreal.EditorAssetLibrary
MESH = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"}
DATA = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "Loco")
OUT = "/Game/Animations/Locomotion"
CHEERS = "/Game/Animations/Celebrations"
MIXAMO = "/Game/Animations/Mixamo/"
CLIPS = {  # all off the Duck, whose retarget is clean; the Cat's walk is only for its reference pose
    "Cat": [MIXAMO + "Locomotion/AS_Cat_Walk"],
    "Duck": [MIXAMO + "Locomotion/AS_Duck_" + c for c in ("Walk", "Jog", "Sprint", "StrafeL", "JogBack", "JogBackDiag2", "OffensiveIdle")]
    + [MIXAMO + "Combat/AS_Duck_SlideTackle", MIXAMO + "Combat/AS_Duck_HitFront"]
    + [MIXAMO + "Combat/AS_Duck_" + c for c in ("Trip", "FallenIdle", "StandUp", "ShoulderHitFall", "WrithingInPain", "GetUp")] + [MIXAMO + "Celebrations/AS_Duck_Victory", MIXAMO + "Crowd/AS_Duck_StandCheer",
       "/Game/Animations/03_AA_Soccer_Player_Celebration_04_Anim"],
}
ROWS = {150.0: "Walk", 380.0: "Run", 600.0: "Sprint"}
RING = {-180.0: "B", -135.0: "BL", -90.0: "L90", -45.0: "L45", 0.0: "", 45.0: "R45", 90.0: "R90", 135.0: "BR", 180.0: "B"}


def log(msg):
    unreal.log("LOCO " + msg)


def make_writable(path):
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)


def save(asset):
    path = asset.get_path_name().split(".")[0]
    make_writable(path)
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed " + path


def dump():
    os.makedirs(DATA + "/poses", exist_ok=True)
    for ch, mesh_path in MESH.items():
        mesh = unreal.load_asset(mesh_path)
        tree = unreal.SkeletonModifier()
        assert tree.set_skeletal_mesh(mesh)
        bones = [str(b) for b in tree.get_all_bone_names()]
        parents = [str(tree.get_parent_name(b)) for b in bones]
        opts = unreal.AnimPoseEvaluationOptions()
        opts.optional_skeletal_mesh = mesh
        for clip in CLIPS[ch]:
            anim = unreal.load_asset(clip)
            frames, length = unreal.AnimationLibrary.get_num_frames(anim), anim.get_play_length()
            out = array.array("f")
            for i in range(-1, frames + 1):
                pose = POSE.get_anim_pose_at_time(anim, min(length, max(i, 0) * length / frames), opts)
                for b in bones:
                    t = POSE.get_ref_bone_pose(pose, b, LOCAL) if i < 0 else POSE.get_bone_pose(pose, b, LOCAL)
                    out.extend((t.translation.x, t.translation.y, t.translation.z, t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w))
            with open("%s/poses/%s.bin" % (DATA, anim.get_name()), "wb") as f:
                out.tofile(f)
            with open("%s/poses/%s.json" % (DATA, anim.get_name()), "w") as f:
                json.dump({"char": ch, "bones": bones, "parents": parents, "frames": frames + 1, "length": length}, f)
            log("dumped %s, %d frames, %d bones" % (anim.get_name(), frames + 1, len(bones)))


def write_loop(name, char, bones, frames, fps, data):
    out = CHEERS if "Cheer" in name else OUT
    path = "%s/AS_%s" % (out, name)
    anim = unreal.load_asset(path) if EAL.does_asset_exist(path) else None
    if anim is None:
        # A copy of this character's own clip, for its retarget source: without it the engine rescales the bones from the human-sized skeleton.
        anim = unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset("AS_" + name, out, unreal.load_asset("/Game/Animations/Mixamo/Locomotion/AS_%s_Jog" % char))
    unreal.AnimationLibrary.set_root_motion_enabled(anim, name.endswith(("CheerRun", "Slide", "FallFront", "FallBack", "UpFront", "UpBack")))
    ctl, n, one = anim.controller, len(bones), unreal.Vector(1, 1, 1)
    ctl.open_bracket("locomotion loop")
    ctl.set_frame_rate(unreal.FrameRate(fps, 1))
    ctl.set_number_of_frames(unreal.FrameNumber(frames))
    have = set(str(b) for b in unreal.AnimationLibrary.get_animation_track_names(anim))
    for i, bone in enumerate(bones):
        keys = [data[(f * n + i) * 7:(f * n + i) * 7 + 7] for f in range(frames + 1)]
        if bone not in have:
            ctl.add_bone_curve(bone)
        assert ctl.set_bone_track_keys(bone, [unreal.Vector(*k[:3]) for k in keys], [unreal.Quat(*k[3:]) for k in keys], [one] * len(keys)), (name, bone)
    ctl.close_bracket()
    assert abs(anim.get_play_length() - frames / fps) < 1e-3, (name, anim.get_play_length(), frames / fps)
    # Read it back as the game will: a wrong retarget source or a lost track shows up here.
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = unreal.load_asset(MESH[char])
    for f in (0, frames // 2):
        pose = POSE.get_anim_pose_at_time(anim, f / fps, opts)
        for i, bone in enumerate(bones):
            t = POSE.get_bone_pose(pose, bone, LOCAL).translation
            k = data[(f * n + i) * 7:(f * n + i) * 7 + 3]
            assert (t - unreal.Vector(*k)).length() < 0.1, (name, bone, "read back", t, "wanted", list(k))
    save(anim)
    log("wrote %s, %.2f s" % (path, anim.get_play_length()))


def sample(anim, x, y):
    s = unreal.BlendSample()
    s.set_editor_property("animation", anim)
    s.set_editor_property("sample_value", unreal.Vector(x, y, 0.0))
    s.set_editor_property("rate_scale", 1.0)
    return s


def write_all(name):
    with open("%s/%s.json" % (DATA, name)) as f:
        table = json.load(f)
    with open("%s/%s.bin" % (DATA, name), "rb") as f:
        for c in table:
            data = array.array("f")
            data.fromfile(f, (c["frames"] + 1) * len(c["bones"]) * 7)
            write_loop(c["name"], c["char"], c["bones"], c["frames"], c["fps"], data)


def import_slides():
    write_all("slide")
    make_montages([(ch, *row) for ch in MESH for row in (
        ("Slide", OUT + "/AS_%s_Slide", "FullBody", "slide_tackle_montage", None), ("HitByBall", OUT + "/AS_%s_Flinch", "UpperBody", "hit_by_ball_montage", .75)) if (ch, row[0]) != ("Cat", "HitByBall")])  # the last one: only so many seconds of it, then it blends out


def import_falls():
    write_all("falls")
    make_montages([(ch, part + way, OUT + "/AS_%s_" + part + way, "FullBody", "%s_%s_montage" % (part.lower(), way.lower()), None) for ch in MESH for part in ("Fall", "Lie", "Up") for way in ("Front", "Back")])


def make_montages(rows):
    for ch, move, clip, slot, prop, first in rows:
        seq, name, folder = unreal.load_asset(clip % ch), "AM_%s_%s" % (ch, move), "/Game/Characters/Montages"
        m = unreal.load_asset(folder + "/" + name) if EAL.does_asset_exist(folder + "/" + name) else None
        if m is None:
            f = unreal.AnimMontageFactory()
            f.set_editor_property("source_animation", seq)
            f.set_editor_property("target_skeleton", seq.get_editor_property("skeleton"))
            m = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.AnimMontage, f)
        tracks = m.get_editor_property("slot_anim_tracks")
        track = tracks[0]
        assert track.anim_track.anim_segments[0].anim_reference == seq, "%s plays another clip: delete it (editor closed) and rerun" % name
        track.set_editor_property("slot_name", slot)
        tracks[0] = track
        m.set_editor_property("slot_anim_tracks", tracks)
        m.set_editor_property("blend_mode_in", unreal.MontageBlendMode.INERTIALIZATION)
        m.set_editor_property("blend_mode_out", unreal.MontageBlendMode.INERTIALIZATION)
        if first:
            m.set_editor_property("blend_out_trigger_time", m.get_play_length() - first)
            fade = m.get_editor_property("blend_out")
            fade.set_editor_property("blend_time", .4)
            m.set_editor_property("blend_out", fade)
        save(m)
        bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % ch)
        unreal.get_default_object(bp.generated_class()).set_editor_property(prop, m)
        save(bp)
        log("%s: %.2f s, on the Blueprint" % (name, m.get_play_length()))


def import_loops():
    write_all("loops")
    for ch in MESH:
        bs = unreal.load_asset("/Game/Characters/Locomotion/BS_%s_Locomotion" % ch)
        clip = lambda n: unreal.load_asset("%s/AS_%s_%s" % (OUT, ch, n))
        samples = [sample(clip("Stand"), x, 0.0) for x in RING]
        for y, gait in ROWS.items():
            samples += [sample(clip(gait + sfx), x, y) for x, sfx in RING.items() if gait != "Sprint" or abs(x) < 46.0]
        params = list(bs.get_editor_property("blend_parameters"))
        params[1].set_editor_property("max", 600.0)
        params[1].set_editor_property("grid_num", 12)
        bs.set_editor_property("blend_parameters", params)
        bs.set_editor_property("sample_data", samples)
        found = unreal.SoccerEditorLibrary.rebuild_blend_space(bs)
        assert found > 0, "blend space did not build"
        save(bs)
        bp = unreal.load_asset("/Game/Characters/Player/BP_%s_Player" % ch)
        unreal.get_default_object(bp.generated_class()).set_editor_property("anim_speed_scale", 1.0)
        save(bp)
        log("BS_%s_Locomotion: %d samples" % (ch, len(samples)))


JOBS = {"dump": dump, "import": import_loops, "slide": import_slides, "falls": import_falls}  # import overwrites clips and Blueprints, so it has to be asked for
assert os.environ.get("LOCO") in JOBS, "set LOCO to dump, import, slide or falls"
JOBS[os.environ["LOCO"]]()
log("done")
