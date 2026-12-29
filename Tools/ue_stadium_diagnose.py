"""Diagnose SEN-200 washout and disable night lights for the day match."""
import os
import traceback

import unreal

ART = "/Game/Maps/L_Match_Art"
REPORT = os.path.join(unreal.Paths.project_saved_dir(), "StadiumDiagnose.txt")
LINES = []


def log(msg):
    LINES.append(str(msg))
    unreal.log("STADIUMDIAG " + str(msg))
    with open(REPORT, "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def bounds(actor):
    result = actor.get_actor_bounds(False)
    origin, extent = (result[0], result[1]) if isinstance(result, tuple) else (result.origin, result.box_extent)
    return "origin=(%.1f,%.1f,%.1f) extent=(%.1f,%.1f,%.1f)" % (origin.x, origin.y, origin.z, extent.x, extent.y, extent.z)


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not les.load_level(ART):
        raise RuntimeError("load failed")
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        cls = actor.get_class().get_name()
        extra = ""
        if isinstance(actor, unreal.DirectionalLight):
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            extra = " intensity=%s hidden=%s vis=%s" % (
                comp.get_editor_property("intensity") if comp else "?",
                actor.is_hidden_ed(),
                comp.is_visible() if comp else "?",
            )
        elif isinstance(actor, unreal.SpotLight):
            comp = actor.get_component_by_class(unreal.SpotLightComponent)
            extra = " intensity=%s hidden=%s" % (comp.get_editor_property("intensity") if comp else "?", actor.is_hidden_ed())
        elif isinstance(actor, unreal.PostProcessVolume):
            extra = " unbound=%s enabled=%s hidden=%s" % (
                actor.get_editor_property("unbound"),
                actor.get_editor_property("enabled"),
                actor.is_hidden_ed(),
            )
        elif isinstance(actor, unreal.StaticMeshActor):
            extra = " " + bounds(actor)
            mesh = actor.static_mesh_component.static_mesh
            extra += " mesh=%s" % (mesh.get_name() if mesh else None)
        if label.startswith(("Stadium_", "Night_", "LED_", "CrowdFill_", "Sun", "Sky", "Match", "Pitch", "Ground", "Stands", "Flood")):
            log("%s [%s]%s" % (label, cls, extra))

        # Day match: night rig must not light the scene.
        if label.startswith("Night_"):
            actor.set_actor_hidden_in_game(True)
            actor.set_is_temporarily_hidden_in_editor(True)
            for comp in actor.get_components_by_class(unreal.LightComponent):
                comp.set_visibility(False)
                try:
                    comp.set_editor_property("intensity", 0.0)
                except Exception:
                    pass
                try:
                    comp.set_editor_property("affects_world", False)
                except Exception:
                    pass
            if isinstance(actor, unreal.PostProcessVolume):
                actor.set_editor_property("enabled", False)
                actor.set_editor_property("unbound", False)

    saved = les.save_current_level()
    log("saved %s" % saved)
    log("DIAG_OK")


try:
    main()
except Exception:
    log(traceback.format_exc())
if os.environ.get("STADIUM_QUIT") == "1":
    unreal.SystemLibrary.execute_console_command(
        unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR"
    )
