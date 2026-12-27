"""Moving goal net: /Game/Gameplay/Goal/SM_GoalNet_Soft and M_GoalNet_Soft. ASoccerGoal hides the art map's rigid SM_GoalNet and shows this one.

Same box of strands as Tools/ue_build_match_art.py (goal-local frame: the net runs 200 cm toward -X), but every strand is cut into
15 cm pieces so the material can bend it. The bend is world position offset: two soft bulges, each a centre + radius and a push vector,
written by ASoccerGoal. With both pushes at zero the net is at rest and the component turns the offset off.

Run with the editor CLOSED:  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_build_goal_net.py
Safe to rerun; logs "GOALNET done" on success.
"""
import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
FOLDER = "/Game/Gameplay/Goal"
DEPTH, WIDTH, HEIGHT, POST = 200.0, 732.0, 244.0, 12.0
STRAND, SPACING = 1.6, 15.0

BEND = """
// Held by the posts and the bar at the front, looser at the ground than higher up.
float Free = smoothstep(0.0, 35.0, -P.x) * lerp(0.6, 1.0, saturate(P.z / 50.0));
float D1 = length(P - Hit.xyz) / max(Hit.w, 1.0);
float D2 = length(P - SwayHit.xyz) / max(SwayHit.w, 1.0);
return Free * (Push.xyz * exp(-D1 * D1) + Sway.xyz * exp(-D2 * D2));
"""


def steps(lo, hi):
    n = max(1, int(round((hi - lo) / SPACING)))
    return [lo + (hi - lo) * i / n for i in range(n + 1)]


def build_mesh():
    mesh = unreal.DynamicMesh()

    def strand(centre, size):
        cuts = [max(0, int(round(s / SPACING)) - 1) if s > STRAND else 0 for s in size]
        unreal.GeometryScript_Primitives.append_box(
            mesh, unreal.GeometryScriptPrimitiveOptions(), unreal.Transform(location=unreal.Vector(*centre)),
            size[0], size[1], size[2], cuts[0], cuts[1], cuts[2], unreal.GeometryScriptPrimitiveOriginMode.CENTER)

    ys, zs, xs = steps(-WIDTH / 2, WIDTH / 2), steps(0.0, HEIGHT), steps(-DEPTH, -POST)
    mid, run = -(DEPTH + POST) / 2, DEPTH - POST
    for y in ys:
        strand((-DEPTH, y, HEIGHT / 2), (STRAND, STRAND, HEIGHT))
        strand((mid, y, HEIGHT), (run, STRAND, STRAND))
    for z in zs:
        strand((-DEPTH, 0.0, z), (STRAND, WIDTH, STRAND))
    for x in xs:
        strand((x, 0.0, HEIGHT), (STRAND, WIDTH, STRAND))
    for y in (-WIDTH / 2, WIDTH / 2):
        for x in xs:
            strand((x, y, HEIGHT / 2), (STRAND, STRAND, HEIGHT))
        for z in zs:
            strand((mid, y, z), (run, STRAND, STRAND))

    path = FOLDER + "/SM_GoalNet_Soft"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    options.set_editor_property("enable_recompute_normals", True)
    options.set_editor_property("enable_recompute_tangents", True)
    options.set_editor_property("enable_nanite", False)
    options.set_editor_property("enable_collision", False)
    result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, options)
    return result[0] if isinstance(result, tuple) else result


def build_material():
    path = FOLDER + "/M_GoalNet_Soft"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_GoalNet_Soft", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    colour = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -300, 0)
    colour.set_editor_property("constant", unreal.LinearColor(0.85, 0.85, 0.82, 1.0))  # the art map's M_Net
    MEL.connect_material_property(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 150)
    rough.set_editor_property("r", 0.6)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    bend = MEL.create_material_expression(mat, unreal.MaterialExpressionCustom, -300, 300)
    bend.set_editor_property("code", BEND)
    bend.set_editor_property("description", "Net bend")
    bend.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    names = ["P", "Hit", "Push", "SwayHit", "Sway"]
    inputs = []
    for name in names:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    bend.set_editor_property("inputs", inputs)
    local = MEL.create_material_expression(mat, unreal.MaterialExpressionLocalPosition, -800, 200)
    local.set_editor_property("included_offsets", unreal.PositionIncludedOffsets.EXCLUDE_OFFSETS)
    assert MEL.connect_material_expressions(local, "", bend, "P")
    for i, name in enumerate(names[1:]):
        param = MEL.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -800, 350 + 200 * i)
        param.set_editor_property("parameter_name", name)
        param.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 0.0))
        assert MEL.connect_material_expressions(param, "RGBA", bend, name) or MEL.connect_material_expressions(param, "", bend, name)
    assert MEL.connect_material_property(bend, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    MEL.recompile_material(mat)
    return mat


mesh, material = build_mesh(), build_material()
assert mesh and material, "GOALNET asset creation failed"
mesh.set_material(0, material)
for asset in (material, mesh):
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + asset.get_path_name()
unreal.log("GOALNET done: %d triangles, bounds %s" % (mesh.get_num_triangles(0), mesh.get_bounding_box()))
