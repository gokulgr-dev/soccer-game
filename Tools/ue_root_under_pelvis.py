"""Put the root bone right under the hips in the clips that carry a player along the ground (slide, dives, falls, get-up).

The Mixamo retarget leaves the hips up to 46 cm (Cat) from the root in these clips. Root motion moves the capsule, so the body
slid off its capsule and jumped back when the clip ended. Here the hips' horizontal path moves onto the root, frame by frame; the
pose on screen does not change. Edits the clips in place, because the montages already point at them. Safe to rerun.
Rerun it after ue_mixamo_retarget.py, which rebuilds these clips. Editor closed:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_root_under_pelvis.py -unattended -nullrhi
Logs "ROOTFIX done".
"""
import math
import os
import stat

import unreal

POSE, WORLD, LOCAL = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD, unreal.AnimPoseSpaces.LOCAL
MESH = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"}
CLIPS = ("Combat/AS_%s_SlideTackle", "Goalkeeper/AS_%s_GK_DiveSave", "Goalkeeper/AS_%s_GK_DiveSave2", "Combat/AS_%s_FallBack",
         "Combat/AS_%s_FallenIdle", "Combat/AS_%s_GetUp", "Combat/AS_%s_StandUp", "Referee/AS_%s_ShovedBack")


def make_writable(path):
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)


def worst(anim, opts, count):
    out = 0.0
    for i in range(count + 1):
        pose = POSE.get_anim_pose_at_time(anim, min(anim.get_play_length() * i / count, anim.get_play_length()), opts)
        p, r = (POSE.get_bone_pose(pose, b, WORLD).translation for b in ("pelvis", "root"))
        out = max(out, math.hypot(p.x - r.x, p.y - r.y))
    return out


for char, mesh in MESH.items():
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = unreal.load_asset(mesh)
    for clip in CLIPS:
        anim = unreal.load_asset("/Game/Animations/Mixamo/" + clip % char)
        frames = unreal.AnimationLibrary.get_num_frames(anim)
        before = worst(anim, opts, frames)
        root_keys, pelvis_keys = [], []
        for i in range(frames + 1):
            pose = POSE.get_anim_pose_at_time(anim, min(anim.get_play_length() * i / frames, anim.get_play_length()), opts)
            root, pelvis = POSE.get_bone_pose(pose, "root", WORLD), POSE.get_bone_pose(pose, "pelvis", WORLD)
            new_root = unreal.Transform(unreal.Vector(pelvis.translation.x, pelvis.translation.y, root.translation.z), root.rotation.rotator(), root.scale3d)
            local = pelvis.make_relative(new_root)
            root_keys.append((new_root.translation, new_root.rotation, new_root.scale3d))
            pelvis_keys.append((local.translation, local.rotation, local.scale3d))
        ctl = anim.controller
        ctl.open_bracket("root under the hips")
        for bone, keys in (("root", root_keys), ("pelvis", pelvis_keys)):
            assert ctl.set_bone_track_keys(bone, [k[0] for k in keys], [k[1] for k in keys], [k[2] for k in keys]), (anim.get_name(), bone)
        ctl.close_bracket()
        after = worst(anim, opts, frames)
        assert after < 0.5, "%s still %.1f cm off" % (anim.get_name(), after)
        make_writable("/Game/Animations/Mixamo/" + clip % char)
        assert unreal.EditorAssetLibrary.save_loaded_asset(anim, only_if_is_dirty=False), "save failed " + anim.get_path_name()
        unreal.log("ROOTFIX %s: hips %.1f -> %.1f cm from the root (mesh units)" % (anim.get_name(), before, after))
unreal.log("ROOTFIX done")
