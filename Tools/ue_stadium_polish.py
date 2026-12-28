"""SEN-200 polish: fix day-match washout and prove bowl readability without a full rebuild.

Run in editor:
  UnrealEditor.exe SoccerGame.uproject -ExecCmds="py .../Tools/ue_stadium_polish.py" -unattended -windowed
STADIUM_QUIT=1 quits when done. Writes Saved/StadiumPolishReport.txt
"""
import os
import traceback

import unreal

ART = "/Game/Maps/L_Match_Art"
STADIUM_DIR = "/Game/Environments/Stadium"
REPORT = os.path.join(unreal.Paths.project_saved_dir(), "StadiumPolishReport.txt")
LINES = []

LED_EMISSIVE = 0.10
SCORE_EMISSIVE = 0.28
LAMP_EMISSIVE = 0.18
MATCH_BLOOM = 0.04
MATCH_EV = float(os.environ.get("STADIUM_EV", "2.5"))
EXPOSURE_BIAS = float(os.environ.get("STADIUM_EXPOSURE_BIAS", "-1.05"))
SUN_INTENSITY = float(os.environ.get("STADIUM_SUN", "7.5"))


def log(msg):
    line = "POLISH " + str(msg)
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
    map_file = os.path.join(unreal.Paths.project_dir(), "Content", "Maps", "L_Match_Art.umap")
    if os.path.exists(map_file) and not os.access(map_file, os.W_OK):
        fail("L_Match_Art.umap read-only (git lfs lock?)")


def patch_emissive_material(asset_path, scale):
    mat = unreal.EditorAssetLibrary.load_asset(asset_path)
    if not mat:
        log("WARNING missing %s (skip emissive patch)" % asset_path)
        return
    # Find multiply feeding emissive (last multiply on emissive chain).
    exprs = unreal.MaterialEditingLibrary.get_material_expressions(mat)
    changed = False
    for expr in exprs:
        if expr.get_class().get_name() != "MaterialExpressionConstant":
            continue
        try:
            if float(expr.get_editor_property("r")) > 1.5:
                expr.set_editor_property("r", float(scale))
                changed = True
        except Exception:
            pass
    if not changed:
        # Re-wire: set emissive from base sample at low scale
        for expr in exprs:
            if expr.get_class().get_name() == "MaterialExpressionMultiply":
                inputs = unreal.MaterialEditingLibrary.get_material_expression_input_names(expr)
                if "B" in inputs or "b" in [str(x).lower() for x in inputs]:
                    for pin in ("B", "b"):
                        try:
                            consts = [e for e in exprs if e.get_class().get_name() == "MaterialExpressionConstant"]
                            if consts:
                                consts[-1].set_editor_property("r", float(scale))
                                changed = True
                        except Exception:
                            pass
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, False)
    log("material %s emissive scale ~%.2f (changed=%s)" % (asset_path, scale, changed))


def tune_match_post():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "MatchPostProcess":
            continue
        setp(actor, "unbound", True)
        setp(actor, "enabled", True)
        settings = actor.get_editor_property("settings")
        setp(settings, "override_bloom_intensity", True)
        setp(settings, "bloom_intensity", MATCH_BLOOM)
        setp(settings, "override_bloom_threshold", True)
        setp(settings, "bloom_threshold", 2.35)
        setp(settings, "override_auto_exposure_min_brightness", True)
        setp(settings, "auto_exposure_min_brightness", MATCH_EV)
        setp(settings, "override_auto_exposure_max_brightness", True)
        setp(settings, "auto_exposure_max_brightness", MATCH_EV)
        try:
            setp(settings, "override_auto_exposure_bias", True)
            setp(settings, "auto_exposure_bias", EXPOSURE_BIAS)
        except Exception:
            pass
        setp(actor, "settings", settings)
        log("MatchPostProcess bloom=%.2f EV=%.2f bias=%.2f" % (MATCH_BLOOM, MATCH_EV, EXPOSURE_BIAS))
        return
    log("WARNING MatchPostProcess missing")


def disable_night_for_day():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        if not label.startswith("Night_"):
            continue
        actor.set_actor_hidden_in_game(True)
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
            setp(actor, "enabled", False)
            setp(actor, "unbound", False)
        log("day mode: disabled %s" % label)


def show_ground_in_match():
    """Keep the horizon plate under the bowl; hiding it skewed skylight exposure in -game."""
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "Ground":
            continue
        actor.set_actor_hidden_in_game(False)
        for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
            try:
                comp.set_visibility(True, True)
            except Exception:
                pass
        log("Ground visible in-game (bowl walls block the far edge)")
        return
    log("WARNING Ground actor missing")


def patch_lamp_material_emissive(scale):
    mat = unreal.EditorAssetLibrary.load_asset(STADIUM_DIR + "/M_FloodlightLamp")
    if not mat:
        log("WARNING M_FloodlightLamp missing")
        return
    changed = False
    for expr in unreal.MaterialEditingLibrary.get_material_expressions(mat):
        if expr.get_class().get_name() != "MaterialExpressionConstant":
            continue
        try:
            if float(expr.get_editor_property("r")) > 0.15:
                expr.set_editor_property("r", float(scale))
                changed = True
        except Exception:
            pass
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, False)
    log("M_FloodlightLamp emissive scale ~%.2f (changed=%s)" % (scale, changed))


def tune_day_sun_and_sky():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        label = actor.get_actor_label()
        if label == "Sun":
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp:
                setp(comp, "intensity", SUN_INTENSITY)
                log("Sun intensity %.1f" % SUN_INTENSITY)
        elif label == "SkyLight":
            comp = actor.get_component_by_class(unreal.SkyLightComponent)
            if comp:
                setp(comp, "intensity", 0.82)
                log("SkyLight intensity 0.82")
        elif label == "VolumetricClouds":
            actor.set_actor_hidden_in_game(True)
            for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
                try:
                    comp.set_visibility(False, True)
                except Exception:
                    pass
            log("VolumetricClouds hidden in-game (match haze from HeightFog only)")


def recapture_skylight():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "SkyLight":
            continue
        comp = actor.get_component_by_class(unreal.SkyLightComponent)
        if comp:
            try:
                comp.recapture_sky()
                log("SkyLight recaptured")
            except Exception as exc:
                log("SkyLight recapture: %s" % exc)
        return


def soften_height_fog():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() != "HeightFog":
            continue
        comp = actor.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if not comp:
            continue
        setp(comp, "fog_density", 0.012)
        setp(comp, "start_distance", 28000.0)
        setp(comp, "fog_inscattering_luminance", unreal.LinearColor(0.42, 0.48, 0.55, 1.0))
        log("HeightFog density 0.012 start 28 km")


def set_day_mode():
    disable_night_for_day()
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() == "Sun":
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp:
                setp(comp, "intensity", 10.0)
                comp.set_visibility(True)
                try:
                    comp.set_editor_property("affects_world", True)
                except Exception:
                    pass
        if actor.get_actor_label() == "Stadium_Mode":
            eas.destroy_actor(actor)


def set_night_mode():
    """Stored in-map night rig for captures; day match uses set_day_mode()."""
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    set_day_mode()
    for actor in eas.get_all_level_actors():
        if actor.get_actor_label() == "Sun":
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp:
                setp(comp, "intensity", 0.35)
        if actor.get_actor_label() == "Night_Moon":
            actor.set_actor_hidden_in_game(False)
            comp = actor.get_component_by_class(unreal.DirectionalLightComponent)
            if comp:
                comp.set_visibility(True)
                setp(comp, "intensity", 0.12)
                try:
                    comp.set_editor_property("affects_world", True)
                except Exception:
                    pass
        if actor.get_actor_label().startswith("Night_Flood_"):
            actor.set_actor_hidden_in_game(False)
            comp = actor.get_component_by_class(unreal.SpotLightComponent)
            if comp:
                comp.set_visibility(True)
                setp(comp, "intensity", 45000.0)
                try:
                    comp.set_editor_property("affects_world", True)
                except Exception:
                    pass
        if actor.get_actor_label() == "Night_PostProcess":
            actor.set_actor_hidden_in_game(False)
            setp(actor, "enabled", True)
            setp(actor, "unbound", True)
    log("night mode actors enabled (re-run with STADIUM_DAY=1 to revert before save)")


def capture_night_still():
    set_night_mode()
    try:
        unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(
            unreal.Vector(-4200.0, -3200.0, 1100.0),
            unreal.Rotator(pitch=-18.0, yaw=42.0, roll=0.0),
        )
    except Exception as exc:
        log("viewport camera: %s" % exc)
    out = os.path.join(unreal.Paths.project_saved_dir(), "StadiumShots", "STADIUM_night_editor.png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    unreal.AutomationLibrary.take_high_res_screenshot(1920, 1080, out)
    log("night editor shot %s" % out)
    set_day_mode()


def main():
    load_art()
    mode = os.environ.get("STADIUM_MODE", "day").lower()
    log("start mode=%s" % mode)
    patch_emissive_material(STADIUM_DIR + "/M_LedBoard", LED_EMISSIVE)
    patch_emissive_material(STADIUM_DIR + "/M_Scoreboard", SCORE_EMISSIVE)
    patch_lamp_material_emissive(LAMP_EMISSIVE)
    tune_match_post()
    show_ground_in_match()
    soften_height_fog()
    tune_day_sun_and_sky()
    recapture_skylight()
    if os.environ.get("STADIUM_CAPTURE_NIGHT") == "1":
        capture_night_still()
    elif mode == "night":
        set_night_mode()
    else:
        set_day_mode()
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level():
        fail("save failed")
    log("POLISH_OK")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
    if os.environ.get("STADIUM_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(
            unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(), "QUIT_EDITOR"
        )