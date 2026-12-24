"""SEN-208: put the MetaSound notifies on the montages the match really plays.

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_audio_notifies.py -unattended
Safe to rerun: the "Audio" notify track is rebuilt. Rerun after ue_kick_notifies.py (contact times may move) and after
Content/Audio/ue_audio_setup.py (it recreates the notify classes).

Kick and pass fire where the montage's KickContact notify is, so sound and ball leave together. Fall times are the frame
the hips and head reach the ground, sampled from the clips. Knockdowns play HitFromKickMaya (HitFall is only the
fallback); the Cat's HitFromKickMaya ends before touching down, so it sounds just before the lying pose takes over.
"""
import os
import stat

import unreal

MONTAGES = "/Game/Characters/Montages"
TRACK = "Audio"
FALLS = {
    "AM_Cat_HitFall": 2.25,
    "AM_Duck_HitFall": 2.15,
    "AM_Cat_HitFromKickMaya": 1.35,
    "AM_Duck_HitFromKickMaya": 1.80,
}
LIB = unreal.AnimationLibrary


def contact_time(montage):
    for event in LIB.get_animation_notify_events(montage):
        if isinstance(event.notify, unreal.SoccerKickContactNotify):
            return LIB.get_anim_notify_event_trigger_time(event)
    raise RuntimeError("no KickContact on %s: run Tools/ue_kick_notifies.py" % montage.get_name())


def add(name, cue, time=None):
    montage = unreal.load_asset("%s/%s" % (MONTAGES, name))
    assert montage, "missing " + name
    time = contact_time(montage) if time is None else time
    notify = unreal.load_class(None, "/Game/Audio/Notifies/AN_MS_%s.AN_MS_%s_C" % (cue, cue))
    assert notify, "missing AN_MS_" + cue
    path = os.path.join(unreal.Paths.project_content_dir(), "Characters", "Montages", name + ".uasset")
    os.chmod(path, os.stat(path).st_mode | stat.S_IWRITE)  # LFS lockable files are checked out read-only
    if TRACK in [str(n) for n in LIB.get_animation_notify_track_names(montage)]:
        LIB.remove_animation_notify_events_by_track(montage, TRACK)
    else:
        LIB.add_animation_notify_track(montage, TRACK)
    assert LIB.add_animation_notify_event(montage, TRACK, time, notify), "notify not added to " + name
    # The montages blend out by inertialization, which removes them the moment the blend-out triggers: trigger it at the end,
    # or a sped-up kick is cut before foot contact and no later notify ever fires.
    montage.set_editor_property("blend_out_trigger_time", 0.0)
    assert unreal.EditorAssetLibrary.save_loaded_asset(montage, only_if_is_dirty=False), "save failed " + name
    unreal.log("AUDIONOTIFY %s: %s at %.3fs" % (name, cue, time))


for side in ("Cat", "Duck"):
    add("AM_%s_Shot" % side, "Kick")
    add("AM_%s_Pass" % side, "Pass")
add("AM_Cat_ShotWindup", "Kick")
for name, time in FALLS.items():
    add(name, "Fall", time)
unreal.log("AUDIONOTIFY done")
