"""The material of the grass a slide throws up (ASoccerTurf): /Game/Effects/M_TurfBit, two-sided, a little lighter or darker from blade to blade.

Editor closed; run again after changing the colours:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_turf_setup.py -unattended -nullrhi
Logs "TURF done".
"""
import os
import stat

import unreal

PATH, NAME = "/Game/Effects", "M_TurfBit"
DARK, LIGHT = unreal.LinearColor(.06, .2, .02), unreal.LinearColor(.22, .4, .07)
EAL, MEL = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary

if EAL.does_asset_exist(PATH + "/" + NAME):
    # ASoccerTurf holds it: its nodes cannot be deleted, only changed.
    mat = unreal.load_asset(PATH + "/" + NAME)
    file = unreal.Paths.project_content_dir() + "Effects/" + NAME + ".uasset"
    os.chmod(file, stat.S_IWRITE)  # LFS keeps it read-only
    mix = MEL.get_material_property_input_node(mat, unreal.MaterialProperty.MP_BASE_COLOR)
    dark, light = MEL.get_inputs_for_material_expression(mat, mix)[:2]
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", True)
    MEL.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    dark, light = (MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, y) for y in (0, 200))
    each = MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceRandom, -600, 400)
    mix = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, 0)
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 300)
    rough.set_editor_property("r", .8)
    for a, pin in ((dark, "A"), (light, "B"), (each, "Alpha")):
        assert MEL.connect_material_expressions(a, "", mix, pin), pin
    assert MEL.connect_material_property(mix, "", unreal.MaterialProperty.MP_BASE_COLOR)
    assert MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
dark.set_editor_property("constant", DARK)
light.set_editor_property("constant", LIGHT)
MEL.recompile_material(mat)
assert EAL.save_loaded_asset(mat, only_if_is_dirty=False)
unreal.log("TURF done")
