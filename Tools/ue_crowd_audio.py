"""Imports the crowd sounds of Tools/crowd_audio.py and gives them to BP_AudioDirector (lock that asset first: git lfs lock).
CROWD_WAV is the folder crowd_audio.py wrote to. Run in the editor's python commandlet.

The waves play directly: the MS_Crowd* MetaSounds are one channel and stop after a few seconds, so the crowd sat in the middle and was cut off.
"""
import os

import unreal

WAVES = "/Game/Audio/Waves"
CROWD = unreal.load_asset("/Game/Audio/Mix/SC_Crowd")
LIMIT = unreal.load_asset("/Game/Audio/Mix/SCC_Crowd")


def wave(name, loop):
    task = unreal.AssetImportTask()
    for key, value in dict(filename=os.path.join(os.environ["CROWD_WAV"], name + ".wav"), destination_path=WAVES,
                           destination_name=name, automated=True, replace_existing=True).items():
        task.set_editor_property(key, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    asset = unreal.load_asset("%s/%s" % (WAVES, name))
    asset.set_editor_property("looping", loop)
    asset.set_editor_property("sound_class_object", CROWD)
    if loop:
        asset.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
    asset.set_editor_property("concurrency_set", [LIMIT] if name == "SW_CrowdBoos" else [])  # nothing cuts a goal roar short
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    unreal.log("CROWD %s %.1f s, %d channels, loop %s" % (name, asset.get_editor_property("duration"), asset.get_editor_property("num_channels"), loop))
    return asset


calm, _, roar, boos = wave("SW_CrowdCalm", True), wave("SW_CrowdAttack", True), wave("SW_CrowdRoar", False), wave("SW_CrowdBoos", False)

director = unreal.load_asset("/Game/Audio/BP_AudioDirector")
defaults = unreal.get_default_object(director.generated_class())
defaults.set_editor_property("RoarSound", roar)
defaults.set_editor_property("BooSound", boos)
parts = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
library = unreal.SubobjectDataBlueprintFunctionLibrary
beds = {library.get_object(parts.k2_find_subobject_data_from_handle(h)) for h in parts.k2_gather_subobject_data_for_blueprint(director)}
beds = [b for b in beds if isinstance(b, unreal.AudioComponent) and b.get_name().startswith("CrowdBed")]
assert len(beds) == 1, beds
beds[0].set_editor_property("sound", calm)
beds[0].set_editor_property("volume_multiplier", 1.0)
unreal.BlueprintEditorLibrary.compile_blueprint(director)
assert unreal.EditorAssetLibrary.save_loaded_asset(director, False)
unreal.log("CROWD saved, bed %s x %.2f" % (beds[0].get_editor_property("sound").get_name(), beds[0].get_editor_property("volume_multiplier")))
