"""Rebuild the locomotion blend spaces on a regular grid and build their runtime triangulation.

Two faults made the characters slide across the pitch in a frozen pose:
1. Samples set from Python (ue_anim_bp_setup.py) were stored but the blend space's triangulation was never built, so at
   runtime GetSamplesFromBlendInput returned nothing and the blend space output the reference pose.
   SoccerEditorLibrary.RebuildBlendSpace runs ValidateSampleData + ResampleData.
2. The diagonal jog samples sat at their own measured speeds, so their edge cut across the forward Walk/Jog/Sprint line and
   forward running blended JogDiag + JogDiag2 + Sprint. The layout here is a grid: every direction of the jog ring sits at the
   same speed (the forward Jog's), the sprint row is the forward Sprint repeated at +-45, and idle fills y = 0.

  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/.../Tools/ue_fix_blendspace.py" -unattended -windowed -nosplash -log
Log markers: BSFIX <char> ..., BSFIX done
"""
import unreal

# direction (deg, + is right) -> clip, for the jog ring
JOG_RING = {
    -180.0: "JogBack", -135.0: "JogBackDiag2", -90.0: "StrafeL", -45.0: "JogDiag2", 0.0: "Jog",
    45.0: "JogDiag", 90.0: "StrafeR", 135.0: "JogBackDiag", 180.0: "JogBack",
}
SPRINT_DIRS = (-45.0, 0.0, 45.0)
IDLE_DIRS = (-180.0, -135.0, -90.0, -45.0, 0.0, 45.0, 90.0, 135.0, 180.0)


def sample(anim, x, y):
    s = unreal.BlendSample()
    s.set_editor_property("animation", anim)
    s.set_editor_property("sample_value", unreal.Vector(x, y, 0.0))
    s.set_editor_property("rate_scale", 1.0)
    return s


for ch in ("Cat", "Duck"):
    bs = unreal.load_asset("/Game/Characters/Locomotion/BS_%s_Locomotion" % ch)
    clip = {}
    speed = {}
    for s in bs.get_editor_property("sample_data"):
        a = s.get_editor_property("animation")
        name = a.get_name().replace("AS_%s_" % ch, "")
        clip[name] = a
        v = s.get_editor_property("sample_value")
        if abs(v.x) < 1.0:  # forward line: keep the measured Jog and Sprint speeds
            speed[name] = max(speed.get(name, 0.0), v.y)
    jog, sprint = speed["Jog"], speed["Sprint"]
    samples = [sample(clip["Idle"], x, 0.0) for x in IDLE_DIRS]
    samples += [sample(clip[name], x, jog) for x, name in sorted(JOG_RING.items())]
    samples += [sample(clip["Sprint"], x, sprint) for x in SPRINT_DIRS]
    bs.set_editor_property("sample_data", samples)
    count = unreal.SoccerEditorLibrary.rebuild_blend_space(bs)
    unreal.EditorAssetLibrary.save_loaded_asset(bs, only_if_is_dirty=False)
    unreal.log("BSFIX %s: %d samples (jog %.1f, sprint %.1f), grid centre resolves %d samples" % (ch, len(samples), jog, sprint, count))
unreal.log("BSFIX done")
