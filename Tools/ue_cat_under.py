"""The bust of the Cat's MetaHuman head, which sits inside his jacket, turns jacket-white: in a dive or a slide its pink skin came through the cloth.
Above the collar nothing changes. Makes copies of the face's skin material in /Game/Characters/Player and sets them on BP_Cat_Player only.

Editor closed; run again after changing the numbers:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=<repo>/Tools/ue_cat_under.py -unattended -nullrhi
Logs "UNDER done".
"""
import os
import stat

import unreal

SKIN, MASTER = "/Game/MetaHumans/Cat_MH1/Face/Materials/MI_Face_Skin_Baked_LOD0", "/Game/MetaHumans/Common/Lookdev_UHM/Skin/Materials/M_skin_unified_baked"
PATH = "/Game/Characters/Player"
MINE, INST, BP = PATH + "/M_Cat_FaceSkin", PATH + "/MI_Cat_FaceSkin", PATH + "/BP_Cat_Player"
INSIDE = "return 1.0 - smoothstep(49.0, 50.5, P.z);"  # of the standing body, in the mesh's own units: the bust starts at 40, the collar ends at 53
EAL, MEL, MP = unreal.EditorAssetLibrary, unreal.MaterialEditingLibrary, unreal.MaterialProperty
SUBOBJ, SDL = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem), unreal.SubobjectDataBlueprintFunctionLibrary

for asset in (MINE, INST, BP):  # LFS keeps them read-only
    file = unreal.Paths.project_content_dir() + asset.replace("/Game/", "") + ".uasset"
    if os.path.exists(file):
        os.chmod(file, stat.S_IWRITE)

if EAL.does_asset_exist(MINE):
    mat = unreal.load_asset(MINE)
    where = MEL.get_inputs_for_material_expression(mat, MEL.get_material_property_input_node(mat, MP.MP_MATERIAL_ATTRIBUTES))[2]
else:
    mat = EAL.duplicate_asset(MASTER, MINE)
    skin = MEL.get_material_property_input_node(mat, MP.MP_MATERIAL_ATTRIBUTES)
    make = lambda kind, x, y: MEL.create_material_expression(mat, kind, x, y)
    here, carry, where = make(unreal.MaterialExpressionPreSkinnedPosition, 200, 900), make(unreal.MaterialExpressionVertexInterpolator, 400, 900), make(unreal.MaterialExpressionCustom, 600, 900)
    white, rough, cloth = make(unreal.MaterialExpressionConstant3Vector, 200, 600), make(unreal.MaterialExpressionConstant, 200, 750), make(unreal.MaterialExpressionMakeMaterialAttributes, 500, 600)
    mix = make(unreal.MaterialExpressionBlendMaterialAttributes, 850, 600)
    white.set_editor_property("constant", unreal.LinearColor(.8, .8, .8))
    rough.set_editor_property("r", .8)
    p = unreal.CustomInput()
    p.set_editor_property("input_name", "P")
    where.set_editor_property("inputs", [p])
    where.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    for a, b, pin in ((here, carry, ""), (carry, where, "P"), (white, cloth, "BaseColor"), (rough, cloth, "Roughness"), (skin, mix, "A"), (cloth, mix, "B"), (where, mix, "Alpha")):
        assert MEL.connect_material_expressions(a, "", b, pin), (a.get_name(), b.get_name())
    assert MEL.connect_material_property(mix, "", MP.MP_MATERIAL_ATTRIBUTES)
where.set_editor_property("code", INSIDE)
MEL.recompile_material(mat)
assert EAL.save_loaded_asset(mat, only_if_is_dirty=False)

inst = unreal.load_asset(INST) if EAL.does_asset_exist(INST) else EAL.duplicate_asset(SKIN, INST)
assert unreal.load_asset(SKIN).get_editor_property("parent").get_path_name().startswith(MASTER + "."), "his skin has another parent now"
MEL.set_material_instance_parent(inst, mat)
MEL.update_material_instance(inst)
assert EAL.save_loaded_asset(inst, only_if_is_dirty=False)

bp = unreal.load_asset(BP)
face = next(o for o in (SDL.get_object(SUBOBJ.k2_find_subobject_data_from_handle(h)) for h in SUBOBJ.k2_gather_subobject_data_for_blueprint(bp))
            if isinstance(o, unreal.SkeletalMeshComponent) and o.get_name().startswith("Face_GEN"))
slot = next(i for i, m in enumerate(face.get_editor_property("skeletal_mesh_asset").get_editor_property("materials"))
            if m.get_editor_property("material_interface").get_path_name().startswith(SKIN + "."))
over = list(face.get_editor_property("override_materials"))
over += [None] * (slot + 1 - len(over))
over[slot] = inst
face.set_editor_property("override_materials", over)
unreal.BlueprintEditorLibrary.compile_blueprint(bp)
assert EAL.save_loaded_asset(bp, only_if_is_dirty=False)
unreal.log("UNDER slot %d is now %s" % (slot, face.get_material(slot).get_name()))
unreal.log("UNDER done")
