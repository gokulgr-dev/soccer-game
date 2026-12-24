"""P3: put a KickContact notify on the Pass and Shot montages, at the frame the foot meets the ball.

Run in the full editor (compile C++ first so SoccerKickContactNotify exists):
  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/Projects/soccer-game/Tools/ue_kick_notifies.py" -unattended -windowed
Safe to rerun: the old KickContact notifies are removed first. Logs "KICKNOTIFY done" on success.

Contact time = the sample where a foot (ball_l / ball_r) moves fastest relative to the pelvis, so root travel doesn't
count. ASoccerCharacter::OnKickContact then releases the queued ball at that time (SoccerCharacter.cpp QueueKick).
"""
import unreal

POSE, WORLD = unreal.AnimPoseExtensions, unreal.AnimPoseSpaces.WORLD
MONTAGES = "/Game/Characters/Montages"
MESHES = {"Cat": "/Game/Cat_Mdl/2N/body_lod0", "Duck": "/Game/MetaHumans/Duck_MH/Body/SKM_Duck_MH_BodyMesh"}
FEET = ("ball_l", "ball_r")
STEP = 1.0 / 60.0
TRACK = "Kick"


def log(msg):
    unreal.log("KICKNOTIFY " + msg)


def contact_time(seq, mesh):
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    end = seq.get_play_length()
    steps = int(end / STEP)

    def rel(t, foot):
        pose = POSE.get_anim_pose_at_time(seq, t, opts)
        f = POSE.get_bone_pose(pose, foot, WORLD).translation
        p = POSE.get_bone_pose(pose, "pelvis", WORLD).translation
        return unreal.Vector(f.x - p.x, f.y - p.y, f.z - p.z)

    best_t, best_speed, best_foot = 0.0, -1.0, ""
    for foot in FEET:
        prev = rel(0.0, foot)
        for i in range(1, steps + 1):
            t = i * STEP
            cur = rel(t, foot)
            speed = (cur - prev).length() / STEP
            if speed > best_speed:
                best_t, best_speed, best_foot = t, speed, foot
            prev = cur
    return best_t, best_speed, best_foot


def main():
    notify_cls = unreal.SoccerKickContactNotify
    for char, mesh_path in MESHES.items():
        mesh = unreal.load_asset(mesh_path)
        for kind in ("Pass", "Shot") + (("ShotWindup",) if char == "Cat" else ()):
            path = "%s/AM_%s_%s" % (MONTAGES, char, kind)
            montage = unreal.load_asset(path)
            assert montage, "missing " + path
            seq = montage.get_editor_property("slot_anim_tracks")[0].anim_track.anim_segments[0].anim_reference
            t, speed, foot = contact_time(seq, mesh)
            unreal.AnimationLibrary.remove_animation_notify_events_by_name(montage, "KickContact")
            if TRACK not in [str(n) for n in unreal.AnimationLibrary.get_animation_notify_track_names(montage)]:
                unreal.AnimationLibrary.add_animation_notify_track(montage, TRACK)
            unreal.AnimationLibrary.add_animation_notify_event(montage, TRACK, t, notify_cls)
            assert unreal.EditorAssetLibrary.save_loaded_asset(montage, only_if_is_dirty=False), "save failed " + path
            log("%s: contact at %.2fs of %.2fs (%s, %.0f cm/s)" % (path, t, seq.get_play_length(), foot, speed))
    log("done")


main()
