"""P2: match the animation play rate to the arcade run/sprint speeds, so the feet don't slide.

The blend space's fastest clip is the Duck sprint (407.7 cm/s). ASoccerCharacter::SprintSpeed is faster, so every gait
plays SprintSpeed / 407.7 times faster: BP AnimSpeedScale = (per-character base from ue_anim_bp_setup.py) * that ratio.
Keep SPRINT_SPEED equal to ASoccerCharacter::SprintSpeed. Safe to rerun (it sets absolute values).

  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/Projects/soccer-game/Tools/ue_speed_retune.py" -unattended -windowed
Logs "SPEEDRETUNE done".
"""
import unreal

SPRINT_SPEED = 600.0
RUN_SPEED = 380.0
CHARS = ("Cat", "Duck")
GAMEPLAY_REFERENCE = "Duck"


def sample_speed(char, clip):
    bs = unreal.load_asset("/Game/Characters/Locomotion/BS_%s_Locomotion" % char)
    for s in bs.get_editor_property("sample_data"):
        a, v = s.get_editor_property("animation"), s.get_editor_property("sample_value")
        if a and a.get_name() == "AS_%s_%s" % (char, clip) and abs(v.x) < 1.0:
            return v.y
    raise RuntimeError("no %s %s sample" % (char, clip))


ref = {c: sample_speed(GAMEPLAY_REFERENCE, c) for c in ("Jog", "Sprint")}
boost = SPRINT_SPEED / ref["Sprint"]
for char in CHARS:
    base = (ref["Jog"] / sample_speed(char, "Jog") + ref["Sprint"] / sample_speed(char, "Sprint")) / 2.0
    path = "/Game/Characters/Player/BP_%s_Player" % char
    bp = unreal.load_asset(path)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("anim_speed_scale", base * boost)
    cdo.set_editor_property("run_speed", RUN_SPEED)
    cdo.set_editor_property("sprint_speed", SPRINT_SPEED)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False), "save failed " + path
    unreal.log("SPEEDRETUNE %s base=%.3f boost=%.3f -> AnimSpeedScale=%.3f run=%.0f sprint=%.0f" % (
        char, base, boost, base * boost, RUN_SPEED, SPRINT_SPEED))
unreal.log("SPEEDRETUNE done")
