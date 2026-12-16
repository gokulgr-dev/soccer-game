"""Procedural cheetah coat for the Body slot (the real Body_MT_Base_color.png was never delivered, see ASSETS.md).

Tan base with black rosette-ish spots from a Voronoi noise on the mesh UVs (so the spots stay on the skin when it animates).
MI_Cheetah_Body is re-parented to it. Replace by the real texture when David/Asmita deliver it: put the texture in a
TextureSampleParameter2D 'BaseColor' on this material, or point MI_Cheetah_Body back at M_Referee_Flat.

Run: UnrealEditor-Cmd SoccerGame.uproject -run=pythonscript -script=Tools/ue_cheetah_fur.py
"""
import unreal

EAL, MEL = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary
CH = "/Game/Characters/Referee/Cheetah"
MDIR = CH + "/Materials"
PATH = MDIR + "/M_Cheetah_Fur"
E = unreal


def node(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def param(mat, cls, name, value, x, y):
    n = node(mat, cls, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", value)
    return n


if EAL.does_asset_exist(PATH):
    EAL.delete_asset(PATH)
mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_Cheetah_Fur", MDIR, unreal.Material, unreal.MaterialFactoryNew())
base = param(mat, E.MaterialExpressionVectorParameter, "Color", E.LinearColor(0.60, 0.30, 0.05, 1), -1200, -200)
spot = param(mat, E.MaterialExpressionVectorParameter, "SpotColor", E.LinearColor(0.02, 0.015, 0.01, 1), -1200, 0)
scale = param(mat, E.MaterialExpressionScalarParameter, "SpotScale", 60.0, -1200, 200)
thr = param(mat, E.MaterialExpressionScalarParameter, "SpotThreshold", 0.78, -1200, 320)
rough = param(mat, E.MaterialExpressionScalarParameter, "Roughness", 0.8, -1200, 440)

uv = node(mat, E.MaterialExpressionTextureCoordinate, -1200, 600)
uv_scaled = node(mat, E.MaterialExpressionMultiply, -1000, 600)
MEL.connect_material_expressions(uv, "", uv_scaled, "A")
MEL.connect_material_expressions(scale, "", uv_scaled, "B")
zero = node(mat, E.MaterialExpressionConstant, -1000, 700)
zero.set_editor_property("r", 0.0)
pos = node(mat, E.MaterialExpressionAppendVector, -800, 640)
MEL.connect_material_expressions(uv_scaled, "", pos, "A")
MEL.connect_material_expressions(zero, "", pos, "B")
noise = node(mat, E.MaterialExpressionNoise, -600, 640)
noise.set_editor_property("noise_function", [getattr(E.NoiseFunction, n) for n in dir(E.NoiseFunction) if "VORONOI" in n.upper()][0])
noise.set_editor_property("scale", 1.0)
noise.set_editor_property("output_min", 0.0)
noise.set_editor_property("output_max", 1.0)
noise.set_editor_property("turbulence", False)
MEL.connect_material_expressions(pos, "", noise, "Position")
# spots where the noise is above the threshold: saturate((noise - thr) * 40)
sub = node(mat, E.MaterialExpressionSubtract, -400, 640)
MEL.connect_material_expressions(noise, "", sub, "A")
MEL.connect_material_expressions(thr, "", sub, "B")
gain = node(mat, E.MaterialExpressionMultiply, -250, 640)
MEL.connect_material_expressions(sub, "", gain, "A")
gain.set_editor_property("const_b", 40.0)
sat = node(mat, E.MaterialExpressionSaturate, -100, 640)
MEL.connect_material_expressions(gain, "", sat, "")
lerp = node(mat, E.MaterialExpressionLinearInterpolate, 100, 200)
MEL.connect_material_expressions(base, "", lerp, "A")
MEL.connect_material_expressions(spot, "", lerp, "B")
MEL.connect_material_expressions(sat, "", lerp, "Alpha")
MEL.connect_material_property(lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)
MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
mat.set_editor_property("used_with_skeletal_mesh", True)
MEL.recompile_material(mat)
assert EAL.save_loaded_asset(mat, only_if_is_dirty=False)

mi = unreal.load_asset(MDIR + "/MI_Cheetah_Body")
MEL.set_material_instance_parent(mi, mat)
assert EAL.save_loaded_asset(mi, only_if_is_dirty=False)
assert mi.get_editor_property("parent") == mat
unreal.log("CHEETAH fur ok: MI_Cheetah_Body -> M_Cheetah_Fur")
