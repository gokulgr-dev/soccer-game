"""Export what Tools/blender_crowd_motion.py needs from the project: the fan mesh, its textures and the X Bot motions.

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_export.py -unattended -nullrhi
Writes Saved/CrowdWork/src/. Reads only; no asset is changed.
"""
import os

import unreal

OUT = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), "CrowdWork", "src")).replace("\\", "/")
MOTIONS = ("SitIdle", "SitClap", "SitAngry", "StandCheer", "StandCheer2", "FistPump", "Victory", "Idle", "Argue", "Point", "Taunt",
           "OffensiveIdle", "StandUp", "GK_Miss")
JOBS = [("/Game/Animations/Mixamo/Source/A_XBot_" + m, "fbx") for m in MOTIONS]
JOBS += [("/Game/Crowd/Dude/SM_DudeFan", "fbx"),
         ("/Game/Crowd/Dude/T_DudeFan_Color", "png"), ("/Game/Crowd/Dude/T_DudeFan_Mask", "png"), ("/Game/Crowd/Dude/T_DudeFan_VatPos", "exr")]


def main():
    os.makedirs(OUT, exist_ok=True)
    for path, ext in JOBS:
        if os.path.exists("%s/%s.%s" % (OUT, path.split("/")[-1], ext)):
            continue  # delete the file to export it again
        asset = unreal.load_asset(path)
        if asset is None:
            unreal.log_error("CROWDEXPORT missing " + path)
            continue
        task = unreal.AssetExportTask()
        task.set_editor_property("object", asset)
        task.set_editor_property("filename", "%s/%s.%s" % (OUT, path.split("/")[-1], ext))
        task.set_editor_property("automated", True)
        task.set_editor_property("prompt", False)
        task.set_editor_property("replace_identical", True)
        if ext == "fbx":
            options = unreal.FbxExportOption()
            options.set_editor_property("collision", False)
            options.set_editor_property("level_of_detail", False)
            task.set_editor_property("options", options)
        done = unreal.Exporter.run_asset_export_task(task)
        size = asset.get_play_length() if isinstance(asset, unreal.AnimSequence) else 0.0
        unreal.log("CROWDEXPORT %s %s %.2fs" % (done, path, size))


main()
