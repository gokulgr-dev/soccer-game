"""Hide bowl/roof to see whether they cause the washout. STADIUM_HIDE=bowl,roof,leds,crowd,night"""
import os
import traceback
import unreal

ART = "/Game/Maps/L_Match_Art"
HIDE = [part.strip() for part in os.environ.get("STADIUM_HIDE", "").split(",") if part.strip()]
REPORT = os.path.join(unreal.Paths.project_saved_dir(), "StadiumHideTest.txt")


def log(msg):
    unreal.log("STADIUMHIDE " + str(msg))
    with open(REPORT, "a", encoding="utf-8") as handle:
        handle.write(str(msg) + "\n")


def match(label):
    if "bowl" in HIDE and label == "Stadium_Bowl":
        return True
    if "roof" in HIDE and label == "Stadium_Roof":
        return True
    if "leds" in HIDE and label.startswith("LED_"):
        return True
    if "crowd" in HIDE and (label.startswith("CrowdFill_") or label.startswith("Stadium_Seats_")):
        return True
    if "night" in HIDE and label.startswith("Night_"):
        return True
    if "allnew" in HIDE and label.startswith(("Stadium_", "Night_", "LED_", "CrowdFill_")):
        return True
    return False


def main():
    open(REPORT, "w", encoding="utf-8").write("hide %s\n" % HIDE)
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    les.load_level(ART)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    pp = None
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        if label == "MatchPostProcess":
            pp = actor
        hidden = match(label)
        if label.startswith(("Stadium_", "Night_", "LED_", "CrowdFill_")):
            actor.set_actor_hidden_in_game(hidden)
            try:
                actor.set_is_temporarily_hidden_in_editor(hidden)
            except Exception:
                pass
            log("%s hidden=%s" % (label, hidden))
    if pp:
        settings = pp.get_editor_property("settings")
        log("PP bloom=%s min=%s max=%s method=%s" % (
            settings.get_editor_property("bloom_intensity"),
            settings.get_editor_property("auto_exposure_min_brightness"),
            settings.get_editor_property("auto_exposure_max_brightness"),
            settings.get_editor_property("auto_exposure_method"),
        ))
    pitch = None
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() == "Pitch":
            mat = actor.static_mesh_component.get_material(0)
            log("Pitch material %s" % (mat.get_path_name() if mat else None))
        if actor.get_actor_label() == "Stadium_Bowl":
            mat = actor.static_mesh_component.get_material(0)
            log("Bowl material %s" % (mat.get_path_name() if mat else None))
        if actor.get_actor_label() == "Sun":
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            log("Sun intensity %s" % comp.get_editor_property("intensity"))
        if actor.get_actor_label() == "SkyLight":
            comp = actor.get_component_by_class(unreal.SkyLightComponent)
            log("SkyLight intensity %s" % comp.get_editor_property("intensity"))
    log("saved %s" % les.save_current_level())
    log("HIDE_OK")


try:
    main()
except Exception:
    log(traceback.format_exc())
if os.environ.get("STADIUM_QUIT") == "1":
    unreal.SystemLibrary.execute_console_command(
        unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR"
    )
