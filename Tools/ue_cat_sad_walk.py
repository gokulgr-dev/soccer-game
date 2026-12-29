"""AS_Cat_SadWalk: the sad walk (sent off, or a goal conceded) with the cat's head hanging instead of its body folding flat.

The cat's neck and head point forward at rest already. The Mixamo clip turns spine and head as far as the duck's, and on the cat that adds up
to a right angle. This copy keeps a share of those turns, bone by bone, and AM_Cat_WalkOff plays it. The duck keeps the original.
Run headless with the editor CLOSED: UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_cat_sad_walk.py
Safe to rerun, it always starts from the Mixamo clip; it logs "SADWALK done" on success.
"""
import math
import os
import stat

import unreal

EAL, POSE, LOCAL, WORLD = unreal.EditorAssetLibrary, unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.LOCAL, unreal.AnimPoseSpaces.WORLD
SOURCE, FOLDER, NAME = "/Game/Animations/Mixamo/Referee/AS_Cat_WalkOff", "/Game/Animations/Locomotion", "AS_Cat_SadWalk"
MONTAGE = "/Game/Characters/Montages/AM_Cat_WalkOff"
KEEP = {"spine_02": 0.3, "spine_03": 0.3, "spine_04": 0.3, "spine_05": 0.3, "neck_01": 0.5, "head": 0.8}  # share of the turn away from the rest pose


def save(asset):
    path = asset.get_path_name().split(".")[0]
    f = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()), path[len("/Game/"):] + ".uasset")
    if os.path.exists(f):
        os.chmod(f, os.stat(f).st_mode | stat.S_IWRITE)
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed " + path


def lean(anim, time):
    """Degrees from upright, neck to head."""
    pose = POSE.get_anim_pose_at_time(anim, time, options)
    up = POSE.get_bone_pose(pose, "head", WORLD).translation - POSE.get_bone_pose(pose, "neck_01", WORLD).translation
    return math.degrees(math.acos(up.z / up.length()))


options = unreal.AnimPoseEvaluationOptions()
options.optional_skeletal_mesh = unreal.load_asset("/Game/Cat_Mdl/2N/body_lod0")
source = unreal.load_asset(SOURCE)
assert source, "missing " + SOURCE
path = "%s/%s" % (FOLDER, NAME)
clip = unreal.load_asset(path) if EAL.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().duplicate_asset(NAME, FOLDER, source)
frames, length = unreal.AnimationLibrary.get_num_frames(source), source.get_play_length()
assert unreal.AnimationLibrary.get_num_frames(clip) == frames, "delete %s with the editor closed and rerun" % path

keys = {bone: ([], []) for bone in KEEP}
for i in range(frames + 1):
    time = min(length, i * length / frames)
    raw, posed = POSE.get_anim_pose_at_time(source, time, unreal.AnimPoseEvaluationOptions()), POSE.get_anim_pose_at_time(source, time, options)
    for bone, keep in KEEP.items():
        rest = POSE.get_ref_bone_pose(posed, bone, LOCAL).rotation
        keys[bone][0].append(POSE.get_bone_pose(raw, bone, LOCAL).translation)
        keys[bone][1].append(unreal.MathLibrary.quat_slerp(rest, POSE.get_bone_pose(posed, bone, LOCAL).rotation, keep))
control = clip.controller
control.open_bracket("sad walk")
for bone, (places, turns) in keys.items():
    assert control.set_bone_track_keys(bone, places, turns, [unreal.Vector(1, 1, 1)] * len(places)), bone
control.close_bracket()
before, after = lean(source, length / 2), lean(clip, length / 2)
assert after < before - 10.0, "the head hangs as far as before: %.0f and %.0f degrees" % (before, after)
save(clip)

montage = unreal.load_asset(MONTAGE)
tracks = montage.get_editor_property("slot_anim_tracks")
track = tracks[0]
segments = track.anim_track.anim_segments
segment = segments[0]
segment.set_editor_property("anim_reference", clip)
segments[0] = segment
inner = track.anim_track
inner.set_editor_property("anim_segments", segments)
track.set_editor_property("anim_track", inner)
tracks[0] = track
montage.set_editor_property("slot_anim_tracks", tracks)
assert montage.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference == clip, "the montage plays another clip"
save(montage)
unreal.log("SADWALK done, neck to head %.0f degrees from upright, was %.0f" % (after, before))
