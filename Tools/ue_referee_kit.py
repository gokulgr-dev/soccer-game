"""SEN-119 part 1: put the referee kit on the Cheetah's garment slot.

Decorations_MT is the patterned suit over the arms, torso, thighs and shins; Body_MT is the skin/fur under it and Other_MT the hands.
MI_Referee_Shirt (Asmita, black with yellow trim) renders almost all gold on this mesh: M_Referee_Outfit builds its trim from a
fresnel term, which is near 1 on the suit's thin shell. So the suit gets MI_Referee_Kit_Cheetah, the same material with the trim dimmed
(TRIM) so the suit stays black with a yellow edge glow. MI_Referee_Shorts and MI_Referee_Socks stay unused: no separate slots on the Cheetah.
Run in the editor: UnrealEditor.exe SoccerGame.uproject -ExecCmds="py C:/Projects/soccer-game/Tools/ue_referee_kit.py,Quit" -windowed -unattended
"""
import os

import unreal as u

MESH = "/Game/Imported/Maya/Cheetah/Cheetah_SKM"
DIR = "/Game/Props/Referee"
TRIM = float(os.environ.get("KIT_TRIM", "0.12"))  # fraction of Asmita's trim colour

shirt = u.load_asset(DIR + "/MI_Referee_Shirt")
mesh = u.load_asset(MESH)
assert mesh and shirt, "Cheetah mesh or MI_Referee_Shirt missing"
path = DIR + "/MI_Referee_Kit_Cheetah"
kit = u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else u.AssetToolsHelpers.get_asset_tools().create_asset(
    "MI_Referee_Kit_Cheetah", DIR, u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
MEL = u.MaterialEditingLibrary
MEL.set_material_instance_parent(kit, shirt.parent)
base = [p.parameter_value for p in shirt.vector_parameter_values if str(p.parameter_info.name) == "BaseColor"][0]
trim = [p.parameter_value for p in shirt.vector_parameter_values if str(p.parameter_info.name) == "TrimColor"][0]
MEL.set_material_instance_vector_parameter_value(kit, "BaseColor", base)
MEL.set_material_instance_vector_parameter_value(kit, "TrimColor", u.LinearColor(trim.r * TRIM, trim.g * TRIM, trim.b * TRIM, 1))
MEL.set_material_instance_scalar_parameter_value(kit, "Roughness", [p.parameter_value for p in shirt.scalar_parameter_values][0])
assert u.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False), "could not save " + path
slots = mesh.get_editor_property("materials")
for i, slot in enumerate(slots):
    if str(slot.material_slot_name) == "Decorations_MT":
        slot.set_editor_property("material_interface", kit)
        slots[i] = slot  # array items are copies: write them back
mesh.set_editor_property("materials", slots)
mesh.modify()
assert u.EditorAssetLibrary.save_asset(MESH, only_if_is_dirty=False), "could not save " + MESH  # fails silently on a read-only file
u.log("REFKIT trim x%.2f %s" % (TRIM, [(str(s.material_slot_name), s.material_interface.get_name()) for s in mesh.get_editor_property("materials")]))
