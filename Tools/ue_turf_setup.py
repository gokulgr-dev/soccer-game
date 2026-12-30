"""The material of the grass a slide throws up (ASoccerTurf): /Game/Effects/M_TurfBit, two-sided, a little lighter or darker from blade to blade.

Editor closed; safe to rerun:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_turf_setup.py -unattended -nullrhi
Logs "TURF done".
"""
import unreal

PATH, NAME = "/Game/Effects", "M_TurfBit"
EAL, MEL = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary
if EAL.does_asset_exist(PATH + "/" + NAME):
    mat = unreal.load_asset(PATH + "/" + NAME)
    MEL.delete_all_material_expressions(mat)
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("two_sided", True)
MEL.set_material_usage(mat, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
dark, light = (MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -600, y) for y in (0, 200))
dark.set_editor_property("constant", unreal.LinearColor(.035, .11, .012))
light.set_editor_property("constant", unreal.LinearColor(.16, .27, .05))
each = MEL.create_material_expression(mat, unreal.MaterialExpressionPerInstanceRandom, -600, 400)
mix = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, 0)
rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 300)
rough.set_editor_property("r", .8)
for a, pin in ((dark, "A"), (light, "B"), (each, "Alpha")):
    assert MEL.connect_material_expressions(a, "", mix, pin), pin
assert MEL.connect_material_property(mix, "", unreal.MaterialProperty.MP_BASE_COLOR)
assert MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
MEL.recompile_material(mat)
assert EAL.save_loaded_asset(mat, only_if_is_dirty=False)
unreal.log("TURF done")
