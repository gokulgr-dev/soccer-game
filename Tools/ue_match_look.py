"""SEN-202: afternoon broadcast sky and post in L_Match_Art (run after ue_stadium_polish.py).

  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py .../Tools/ue_match_look.py" -unattended -windowed
LOOK_QUIT=1 quits when done. Report: Saved/MatchLookReport.txt
"""
import os
import traceback

import unreal

ART = "/Game/Maps/L_Match_Art"
REPORT = os.path.join(unreal.Paths.project_saved_dir(), "MatchLookReport.txt")
LINES = []
HALF = 3100.0
WID = 1950.0


def log(msg):
    line = "LOOK " + str(msg)
    LINES.append(line)
    unreal.log(line)
    with open(REPORT, "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def fail(msg):
    log("ERROR " + msg)
    raise RuntimeError(msg)


def setp(obj, name, value):
    for attempt in (name, name[2:] if name.startswith("b_") else name, name[1:] if name.startswith("b") else name):
        try:
            obj.set_editor_property(attempt, value)
            return
        except Exception:
            pass
    fail("set %s failed on %s" % (name, obj))


def load_art():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if les.is_in_play_in_editor():
        les.editor_request_end_play()
    if not les.load_level(ART):
        fail("could not load " + ART)


def tune_afternoon_sun():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "Sun":
            continue
        actor.set_actor_rotation(unreal.Rotator(pitch=-42.0, yaw=-28.0, roll=0.0), False)
        comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
        if comp:
            setp(comp, "intensity", 7.5)
            try:
                setp(comp, "use_temperature", True)
                setp(comp, "temperature", 4800.0)
            except Exception:
                pass
            setp(comp, "light_source_angle", 1.2)
        log("Sun: late-afternoon yaw -28 pitch -42")
        return
    log("WARNING Sun missing")


def tune_sky_and_fog():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        if label == "SkyLight":
            comp = actor.get_component_by_class(unreal.SkyLightComponent)
            if comp:
                setp(comp, "intensity", 0.95)
                try:
                    comp.recapture_sky()
                    log("SkyLight recaptured (HDRI slot still TBD — atmosphere + capture for now)")
                except Exception as exc:
                    log("SkyLight recapture: %s" % exc)
        elif label == "HeightFog":
            comp = actor.get_component_by_class(unreal.ExponentialHeightFogComponent)
            if comp:
                setp(comp, "fog_density", 0.010)
                setp(comp, "start_distance", 32000.0)
                setp(comp, "fog_inscattering_luminance", unreal.LinearColor(0.55, 0.58, 0.62, 1.0))
                log("HeightFog tuned for broadcast haze")
        elif label == "SkyAtmosphere":
            actor.set_actor_hidden_in_game(False)


def main():
    load_art()
    tune_afternoon_sun()
    tune_sky_and_fog()
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level():
        fail("save L_Match_Art failed")
    log("LOOK_OK")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
    if os.environ.get("LOOK_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR")