"""Replace the Animation Sharing crowd in L_Match_Art with four ASoccerCrowdSection actors (SEN-178).

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_place.py -unattended
Run Tools/ue_crowd_vat.py first (it makes SM_DudeFan and M_CrowdFan_VAT). Env: CROWD_YAW = MeshYawOffset for every section.
"""
import os
import traceback

import unreal

ART = "/Game/Maps/L_Match_Art"
DIR = "/Game/Crowd"
OLD = ("ABP_CrowdShare", "AS_CrowdSetup", "BP_CrowdFan", "BP_CrowdSection", "BP_CrowdStateProcessor", "SKM_CrowdFan",
       "M_CrowdFan", "MI_Crowd_CatRed", "MI_Crowd_CatWhite", "MI_Crowd_DuckBrown", "MI_Crowd_DuckGreen")
STANDS = ("North", "South", "East", "West")
YAW = float(os.environ.get("CROWD_YAW", "-90"))
LOG = os.path.join(unreal.Paths.project_saved_dir(), "CrowdPlace.log")
LINES = []


def log(msg):
    LINES.append("CROWDPLACE " + str(msg))
    unreal.log(LINES[-1])
    with open(LOG, "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def stand_enum(name):
    enum = getattr(unreal, "Stand", None) or getattr(unreal, "EStand")
    return getattr(enum, name.upper())


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not les.load_level(ART):
        raise RuntimeError("could not load " + ART)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    if any(str(a.get_actor_label()) == "CrowdFill_Bowl" for a in eas.get_all_level_actors()):
        raise RuntimeError("the bowl has fans already, and ASoccerCrowdManager seats the crowd there: sections would double it")
    removed = 0
    for actor in list(eas.get_all_level_actors()):
        if str(actor.get_actor_label()).startswith("Crowd_"):
            eas.destroy_actor(actor)
            removed += 1
    log("removed old crowd actors: %d" % removed)
    mesh = unreal.load_asset("/Game/Gameplay/Crowd/SM_Fan_Quiff")
    mat = unreal.load_asset("/Game/Gameplay/Crowd/M_CrowdFan")
    if mesh is None or mat is None:
        raise RuntimeError("run the steps of Tools/blender_crowd_motion.py first")
    map_file = os.path.join(unreal.Paths.project_dir(), "Content", "Maps", "L_Match_Art.umap")
    if os.path.exists(map_file) and not os.access(map_file, os.W_OK):
        os.chmod(map_file, os.stat(map_file).st_mode | 0o200)
    for name in STANDS:
        section = eas.spawn_actor_from_class(unreal.SoccerCrowdSection, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        section.set_actor_label("Crowd_" + name)
        section.set_editor_property("Stand", stand_enum(name))
        section.set_editor_property("FanMesh", mesh)
        section.set_editor_property("FanMaterial", mat)
        section.set_editor_property("MeshYawOffset", YAW)
        try:
            section.set_folder_path("Crowd")
        except Exception:
            pass
        section.rebuild()
        log("placed %s fans=%d" % (name, section.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent)[0].get_instance_count()))
    if not unreal.EditorLoadingAndSavingUtils.save_current_level():
        raise RuntimeError("L_Match_Art did not save")
    for old in OLD:
        path = "%s/%s" % (DIR, old)
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            unreal.load_asset(path)
            log("delete %s %s" % (path, unreal.EditorAssetLibrary.delete_asset(path)))
    for stale in ("CrowdReport.txt",):
        path = os.path.join(unreal.Paths.project_content_dir(), "Crowd", stale)
        if os.path.exists(path):
            os.remove(path)
    log("done")


try:
    main()
except Exception:
    log(traceback.format_exc())
    raise
finally:
    if os.environ.get("CROWD_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(None, "quit")
