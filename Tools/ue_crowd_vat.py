"""Import the baked Dude crowd fan (Tools/blender_build_fan.py output) and build the VAT material.

  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_vat.py -unattended
  (set CROWD_WORK to the Blender output folder; default Saved/CrowdWork/out)

Creates /Game/Crowd/Dude/{SM_DudeFan, T_DudeFan_Color, T_DudeFan_Mask, T_DudeFan_VatPos, M_CrowdFan_VAT}.
The material plays the clip a fan is in from per-instance custom data, written by ASoccerCrowdSection:
  0 phase seconds, 1 mood change time, 2 previous clip, 3 current clip, 4 team 0..3, 5 look 0..15
"""
import json
import os
import traceback

import unreal

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
DIR = "/Game/Crowd/Dude"
WORK = os.environ.get("CROWD_WORK") or os.path.join(unreal.Paths.project_saved_dir(), "CrowdWork", "out")
BLEND_SECONDS = 0.45
# Blender offset -> Unreal local offset: the FBX import mirrors Y (checked in game, SEN-178).
AXIS_HLSL = os.environ.get("CROWD_AXIS", "float3(o.x, -o.y, o.z)")
LINES = []


def log(msg):
    text = "CROWDVAT " + str(msg)
    LINES.append(text)
    unreal.log(text)
    with open(os.path.join(unreal.Paths.project_saved_dir(), "CrowdVat.log"), "w", encoding="utf-8") as handle:
        handle.write("\n".join(LINES) + "\n")


def fail(msg):
    log("ERROR " + msg)
    raise RuntimeError(msg)


def task_for(path, dest_name):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", DIR)
    task.set_editor_property("destination_name", dest_name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    return task


def import_all():
    tasks = []
    mesh_task = task_for(os.path.join(WORK, "SM_DudeFan.fbx"), "SM_DudeFan")
    ui = unreal.FbxImportUI()
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_as_skeletal", False)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    ui.static_mesh_import_data.set_editor_property("combine_meshes", True)
    ui.static_mesh_import_data.set_editor_property("generate_lightmap_u_vs", False)
    ui.static_mesh_import_data.set_editor_property("auto_generate_collision", False)
    mesh_task.set_editor_property("options", ui)
    tasks.append(mesh_task)
    for level in (1, 2):
        lod_task = task_for(os.path.join(WORK, "SM_DudeFan_LOD%d.fbx" % level), "SM_DudeFan_LOD%d" % level)
        lod_task.set_editor_property("options", ui)
        tasks.append(lod_task)
    for name in ("T_DudeFan_Color", "T_DudeFan_Mask", "T_DudeFan_VatPos"):
        ext = ".exr" if name.endswith("VatPos") else ".png"
        tasks.append(task_for(os.path.join(WORK, name + ext), name))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for t in tasks:
        log("imported %s -> %s" % (os.path.basename(str(t.get_editor_property("filename"))), list(t.get_editor_property("imported_object_paths"))))


def setup_assets():
    mesh = unreal.load_asset(DIR + "/SM_DudeFan")
    if mesh is None:
        fail("SM_DudeFan did not import")
    lib = unreal.EditorStaticMeshLibrary
    GS = unreal.GeometryScript_AssetUtils
    temp_paths = []
    for level in (1, 2):
        temp = unreal.load_asset("%s/SM_DudeFan_LOD%d" % (DIR, level))
        read_opts = unreal.GeometryScriptCopyMeshFromAssetOptions()
        read_lod = unreal.GeometryScriptMeshReadLOD()
        dyn, outcome = GS.copy_mesh_from_static_mesh(temp, unreal.DynamicMesh(), read_opts, read_lod)
        write_opts = unreal.GeometryScriptCopyMeshToAssetOptions()
        write_opts.set_editor_property("enable_recompute_normals", False)
        write_opts.set_editor_property("enable_recompute_tangents", False)
        write_opts.set_editor_property("replace_materials", False)
        write_lod = unreal.GeometryScriptMeshWriteLOD()
        write_lod.set_editor_property("lod_index", level)
        _mesh, outcome = GS.copy_mesh_to_static_mesh(dyn, mesh, write_opts, write_lod)
        log("LOD%d written %s" % (level, outcome))
        temp_paths.append("%s/SM_DudeFan_LOD%d" % (DIR, level))
    lods = 3
    for lod in range(3):
        settings = lib.get_lod_build_settings(mesh, lod)
        settings.set_editor_property("use_full_precision_u_vs", True)
        settings.set_editor_property("recompute_normals", False)
        lib.set_lod_build_settings(mesh, lod, settings)
    try:
        lib.set_lod_screen_sizes(mesh, [0.25, 0.08, 0.025])
    except Exception as exc:
        log("screen sizes not set (%s)" % exc)
    log("mesh LODs requested %d, triangles per LOD %s" % (lods, [mesh.get_num_triangles(i) for i in range(3)]))
    EAL.save_loaded_asset(mesh, False)
    for temp_path in temp_paths:  # the LOD sources were only needed to feed GeometryScript
        EAL.delete_asset(temp_path)
    mesh.set_editor_property("positive_bounds_extension", unreal.Vector(150, 150, 150))
    mesh.set_editor_property("negative_bounds_extension", unreal.Vector(150, 150, 150))
    mesh.set_editor_property("allow_cpu_access", False)
    box = mesh.get_bounds()
    log("mesh bounds origin=%s extent=%s" % (box.origin, box.box_extent))
    EAL.save_loaded_asset(mesh, False)

    color = unreal.load_asset(DIR + "/T_DudeFan_Color")
    mask = unreal.load_asset(DIR + "/T_DudeFan_Mask")
    vat = unreal.load_asset(DIR + "/T_DudeFan_VatPos")
    for tex in (color, mask):
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    color.set_editor_property("srgb", True)
    mask.set_editor_property("srgb", False)
    vat.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_HDR)
    vat.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    vat.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
    vat.set_editor_property("srgb", False)
    vat.set_editor_property("never_stream", True)
    for tex in (color, mask, vat):
        EAL.save_loaded_asset(tex, False)
    log("vat texture %dx%d" % (vat.blueprint_get_size_x(), vat.blueprint_get_size_y()))
    return mesh, color, mask, vat


def custom_node(material, code, inputs, x, y, output="float3"):
    node = MEL.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("code", code)
    node.set_editor_property("description", "CrowdFan")
    node.set_editor_property("output_type", {"float3": unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                                             "float4": unreal.CustomMaterialOutputType.CMOT_FLOAT4}[output])
    ins = []
    for name in inputs:
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", name)
        ins.append(entry)
    node.set_editor_property("inputs", ins)
    return node


def instance_data(material, index, x, y):
    node = MEL.create_material_expression(material, unreal.MaterialExpressionPerInstanceCustomData, x, y)
    node.set_editor_property("data_index", index)
    node.set_editor_property("const_default_value", 0.0 if index != 1 else -100.0)
    return node


def vat_code(meta):
    clips = meta["clips"]
    starts = ", ".join(str(c["start"]) for c in clips)
    frames = ", ".join(str(c["frames"]) for c in clips)
    return """
const int Start[%(n)d] = { %(starts)s };
const int Frames[%(n)d] = { %(frames)s };
const float Fps = %(fps).1f;
int vert = (int)round(VertexUV.x * 64.0) + (int)round((1.0 - VertexUV.y) * 64.0) * 64; // Unreal flips V on FBX import
float blend = saturate((Now - Changed) / %(blend).3f);
float3 o = 0;
for (int k = 0; k < 2; k++)
{
    int clip = (int)round(k == 0 ? Cur : Prev);
    clip = clamp(clip, 0, %(last)d);
    float w = k == 0 ? blend : 1.0 - blend;
    if (w <= 0.0) { continue; }
    float n = Frames[clip];
    float t = Now + Phase; // one shared clock: the outgoing clip must not jump when the mood changes
    float fr = fmod(max(t, 0.0) * Fps, n);
    int f0 = (int)floor(fr);
    int f1 = (f0 + 1) %% (int)n;
    float a = fr - f0;
    float3 p0 = Vat.Load(int3(vert, Start[clip] + f0, 0)).xyz;
    float3 p1 = Vat.Load(int3(vert, Start[clip] + f1, 0)).xyz;
    o += lerp(p0, p1, a) * w;
}
return %(axis)s;
""" % {"n": len(clips), "starts": starts, "frames": frames, "fps": meta["sample_fps"], "verts": meta["verts"],
       "blend": BLEND_SECONDS, "last": len(clips) - 1, "axis": AXIS_HLSL}


TINT_CODE = """
// teams: 0 Cat red, 1 Cat white, 2 Duck green, 3 Duck brown
const float3 Shirt[4] = { float3(0.62, 0.03, 0.04), float3(0.92, 0.92, 0.88), float3(0.03, 0.30, 0.08), float3(0.30, 0.13, 0.04) };
const float3 Pants[4] = { float3(0.10, 0.03, 0.03), float3(0.16, 0.16, 0.18), float3(0.05, 0.08, 0.04), float3(0.10, 0.06, 0.04) };
const float3 Hair[4]  = { float3(0.05, 0.035, 0.03), float3(0.16, 0.09, 0.05), float3(0.55, 0.40, 0.18), float3(0.40, 0.14, 0.06) };
const float3 Skin[4]  = { float3(1.10, 1.06, 1.04), float3(0.92, 0.82, 0.74), float3(0.70, 0.55, 0.45), float3(0.52, 0.40, 0.34) };
int team = clamp((int)round(Team), 0, 3);
int look = clamp((int)round(Look), 0, 15);
float luma = dot(Base.rgb, float3(0.3, 0.59, 0.11));
float3 c = Base.rgb;
c = lerp(c, luma * 2.0 * Shirt[team], Mask.r);
c = lerp(c, luma * 2.0 * Pants[team], Mask.g);
c = lerp(c, luma * 3.0 * Hair[look / 4], Mask.b);
c = lerp(c, c * Skin[look % 4], Mask.a);
return c;
"""


def build_material(meta, color, mask, vat):
    path = DIR + "/M_CrowdFan_VAT"
    # The level references the material, so edit it in place instead of deleting it.
    mat = unreal.load_asset(path) if EAL.does_asset_exist(path) else None
    if mat is None:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_CrowdFan_VAT", DIR, unreal.Material, unreal.MaterialFactoryNew())
    else:
        MEL.delete_all_material_expressions(mat)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("max_world_position_offset_displacement", 250.0)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    time_node = MEL.create_material_expression(mat, unreal.MaterialExpressionTime, -1800, 0)
    time_node.set_editor_property("ignore_pause", False)  # same clock as C++ Now() (world time)
    uv1 = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1800, 200)
    uv1.set_editor_property("coordinate_index", 1)
    mask_u = MEL.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1600, 200)
    mask_u.set_editor_property("r", True)
    MEL.connect_material_expressions(uv1, "", mask_u, "")
    vat_obj = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureObject, -1800, 400)
    vat_obj.set_editor_property("texture", vat)
    vat_obj.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    data = [instance_data(mat, i, -1800, 600 + i * 90) for i in range(6)]
    code = vat_code(meta)
    node = custom_node(mat, code, ["Vat", "VertexUV", "Now", "Phase", "Changed", "Prev", "Cur"], -1200, 200)
    for name, src in (("Vat", vat_obj), ("VertexUV", uv1), ("Now", time_node), ("Phase", data[0]),
                      ("Changed", data[1]), ("Prev", data[2]), ("Cur", data[3])):
        MEL.connect_material_expressions(src, "", node, name)
    to_world = MEL.create_material_expression(mat, unreal.MaterialExpressionTransform, -900, 200)
    to_world.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL)
    to_world.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    MEL.connect_material_expressions(node, "", to_world, "")
    MEL.connect_material_property(to_world, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    tex_c = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1200, -400)
    tex_c.set_editor_property("parameter_name", "Color")
    tex_c.set_editor_property("texture", color)
    tex_m = MEL.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1200, -150)
    tex_m.set_editor_property("parameter_name", "Mask")
    tex_m.set_editor_property("texture", mask)
    tex_m.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    tint = custom_node(mat, TINT_CODE, ["Base", "Mask", "Team", "Look"], -700, -300)
    MEL.connect_material_expressions(tex_c, "RGB", tint, "Base")
    MEL.connect_material_expressions(tex_m, "RGBA", tint, "Mask")
    # Mask needs all four channels, so use the RGBA output through a float4 pin
    tint.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    MEL.connect_material_expressions(data[4], "", tint, "Team")
    MEL.connect_material_expressions(data[5], "", tint, "Look")
    MEL.connect_material_property(tint, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 0)
    rough.set_editor_property("r", 0.7)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    debug = os.environ.get("CROWD_DEBUG", "")
    if debug == "idx":
        probe = custom_node(mat, "int v = (int)round(UV.x * 64.0) + (int)round((1.0 - UV.y) * 64.0) * 64; return float3(frac(v / 512.0), frac(v / 64.0), v / 3751.0);", ["UV"], -900, 600)
        MEL.connect_material_expressions(uv1, "", probe, "UV")
        MEL.connect_material_property(probe, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(mat)
    EAL.save_loaded_asset(mat, False)
    log("material built")
    return mat


def main():
    if not EAL.does_directory_exist(DIR):
        EAL.make_directory(DIR)
    with open(os.path.join(WORK, "vat.json"), encoding="utf-8") as handle:
        meta = json.load(handle)
    import_all()
    mesh, color, mask, vat = setup_assets()
    if vat.blueprint_get_size_x() != meta["verts"]:
        fail("VAT width %d does not match mesh verts %d" % (vat.blueprint_get_size_x(), meta["verts"]))
    build_material(meta, color, mask, vat)
    log("done")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
        raise
    finally:
        if os.environ.get("CROWD_QUIT") == "1":
            unreal.SystemLibrary.execute_console_command(None, "quit")
