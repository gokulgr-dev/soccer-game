"""Build the crowd fan from the Dude meshes and bake Vertex Animation Textures (VAT) for Unreal.

  blender -b -P Tools/blender_build_fan.py -- <work_dir> [--preview]

Input : <work_dir>/Dude_static.fbx (Tools/maya_export_dude.py) and the Mixamo FBX files in soccer-game-ref.
Output: <work_dir>/out/
  SM_DudeFan.fbx        one static mesh (decimated, atlas UVs). UV1 holds the VAT vertex index.
  T_DudeFan_Color.png   2048 atlas of the Dude textures (body, shirt, pants, shoes, belt, hair)
  T_DudeFan_Mask.png    R shirt, G pants, B hair, A skin. Used to tint a team look in the material.
  T_DudeFan_VatPos.exr  per vertex, per frame offset from the rest pose in cm (half float, Blender axes)
  vat.json              clip table (start row, frames, fps), texture size, bounds, rest height

Skinning: the Dude is bound to the Mixamo X Bot skeleton, so every Mixamo clip drives it directly.
Weights are solved on the body (finger bones left out) and transferred to the clothes.
"""
import json
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Matrix, Quaternion, Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
WORK = os.path.abspath(ARGS[0])
PREVIEW = "--preview" in ARGS
OUT = os.path.join(WORK, "out")
REF = "C:/Projects/soccer-game-ref"
MIXAMO = REF + "/mixamo"
DUDE_TEX = REF + "/Soccer06_SPLIT_SHOTS/SPLIT_SHOTS/RequiredAssets/EXTRAS/Dude/"
os.makedirs(OUT, exist_ok=True)

FAN_HEIGHT = 1.78            # metres, scaled from the Dude's 4.55 units
SAMPLE_FPS = 24.0
MAX_CLIP_SECONDS = 3.0
LOOP_BLEND_FRAMES = 6
# part name in the Maya export -> (texture, decimate ratio, atlas tile column, atlas tile row, mask channel)
PARTS = {
    "Body_geo": ("Dude_Body_Color.png", 0.075, 0, 0, 3),
    "Shirt_geo": ("Dude_Shirt_Diffuse.png", 0.22, 1, 0, 0),
    "pant_geo": ("Dude_Pants_Diffuse.png", 0.17, 0, 1, 1),
    "Shoes_geo": ("Dude_Shoe_Diffuse.png", 0.07, 1, 1, -1),
    "Belt_geo": ("Dude_Belt_Diffuse.png", 0.12, 0, 2, -1),
    "Hair_geo": ("Dude_HairV02_Color.png", 0.12, 1, 2, 2),
}
ATLAS = 2048
LOD_RATIOS = (0.3, 0.1)  # LOD1 and LOD2 as a fraction of the LOD0 triangles
TILE_W, TILE_H = ATLAS // 2, ATLAS // 3 + 1  # 2 columns x 3 rows; last row is 1px taller to fill the atlas

# name, mixamo file, clip kind. IdleLook is the Sitting Idle with a head turn added on top.
CLIPS = [
    ("IdleA", "X Bot@Sitting Idle.fbx", None),
    ("IdleB", "X Bot@Sitting Idle.fbx", "look"),
    ("Clap", "X Bot@Sitting Clap.fbx", None),
    ("Boo", "X Bot@Sitting Angry.fbx", None),
    ("CheerA", "X Bot@Cheering.fbx", None),
    ("CheerB", "X Bot@Fist Pump.fbx", None),
]
FINGER = ("Thumb", "Index", "Middle", "Ring", "Pinky")


def log(*a):
    print("FAN", *a, flush=True)


def select_only(objs):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]


def clean_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = 30


# ---- meshes --------------------------------------------------------------------------------------------------------
def load_dude():
    bpy.ops.import_scene.fbx(filepath=os.path.join(WORK, "Dude_static.fbx"))
    objs = [o for o in bpy.data.objects if o.type == "MESH"]
    select_only(objs)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    top = max((o.matrix_world @ Vector(c)).z for o in objs for c in o.bound_box)
    body = next(o for o in objs if o.name.startswith("Body_geo"))
    height = max((body.matrix_world @ Vector(c)).z for c in body.bound_box)
    k = FAN_HEIGHT / height
    for o in objs:
        o.scale = (k, k, k)
        o.location = (0, 0, 0)
    select_only(objs)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    log("dude scaled", round(k, 4), "top", round(top * k, 3))
    found = {}
    for key in PARTS:
        match = [o for o in objs if o.name.startswith(key)]
        assert len(match) == 1, "part %s matches %s" % (key, [o.name for o in match])
        found[key] = match[0]
        found[key].name = key
    return found


def load_armature():
    bpy.ops.import_scene.fbx(filepath=os.path.join(MIXAMO, "X Bot.fbx"))
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    for o in list(bpy.data.objects):
        if o.type == "MESH" and o.name not in PARTS and not any(o.name.startswith(k) for k in PARTS):
            bpy.data.objects.remove(o, do_unlink=True)
    select_only([arm])
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    arm.name = "FanRig"
    log("armature bones", len(arm.data.bones), "head top", round(arm.data.bones["mixamorig:HeadTop_End"].tail_local.z, 3))
    return arm


def decimate(obj, ratio):
    select_only([obj])
    mod = obj.modifiers.new("dec", "DECIMATE")
    mod.ratio = ratio
    bpy.ops.object.modifier_apply(modifier=mod.name)


def inflate(obj, metres):
    """Decimation pulls clothing inside the body. Push it back out along the normals."""
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.normal_update()
    for v in bm.verts:
        v.co += v.normal * metres
    bm.to_mesh(obj.data)
    bm.free()


def solve_weights(arm, parts):  # arm: the rig with its arms lowered to the mesh
    """Heat weights on a body copy that keeps the body shape (finger bones excluded), then transfer to every part."""
    body = parts["Body_geo"]
    hi = body.copy()
    hi.data = body.data.copy()
    hi.name = "BodyHi"
    bpy.context.collection.objects.link(hi)
    decimate(hi, 0.3)
    # a solve armature without fingers so the hands stay rigid
    solve = arm.copy()
    solve.data = arm.data.copy()
    bpy.context.collection.objects.link(solve)
    select_only([solve])
    bpy.ops.object.mode_set(mode="EDIT")
    for eb in list(solve.data.edit_bones):
        if any(f in eb.name for f in FINGER):
            solve.data.edit_bones.remove(eb)
    bpy.ops.object.mode_set(mode="OBJECT")
    select_only([hi, solve])
    bpy.context.view_layer.objects.active = solve
    bpy.ops.object.parent_set(type="ARMATURE_AUTO")
    groups = {g.name for g in hi.vertex_groups}
    log("heat groups", len(groups), "of", len([b for b in solve.data.bones]))
    assert len(groups) > 20, "heat weighting produced too few groups"
    for name, obj in parts.items():
        if name == "Hair_geo":
            continue
        for g in list(obj.vertex_groups):
            obj.vertex_groups.remove(g)
        for g in hi.vertex_groups:
            obj.vertex_groups.new(name=g.name)
        select_only([hi, obj])
        bpy.context.view_layer.objects.active = obj
        mod = obj.modifiers.new("xfer", "DATA_TRANSFER")
        mod.object = hi
        mod.use_vert_data = True
        mod.data_types_verts = {"VGROUP_WEIGHTS"}
        mod.vert_mapping = "POLYINTERP_NEAREST"
        bpy.ops.object.modifier_apply(modifier=mod.name)
    hair = parts["Hair_geo"]
    for g in list(hair.vertex_groups):
        hair.vertex_groups.remove(g)
    vg = hair.vertex_groups.new(name="mixamorig:Head")
    vg.add(list(range(len(hair.data.vertices))), 1.0, "REPLACE")
    bpy.data.objects.remove(hi, do_unlink=True)
    bpy.data.objects.remove(solve, do_unlink=True)


def join_and_bind(arm, parts):
    objs = list(parts.values())
    select_only(objs)
    bpy.ops.object.join()
    fan = bpy.context.view_layer.objects.active
    fan.name = "SM_DudeFan"
    select_only([fan])
    bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)
    for g in arm.data.bones:
        if g.name not in fan.vertex_groups:
            fan.vertex_groups.new(name=g.name)
    mod = fan.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    fan.parent = arm
    return fan


# ---- A-pose -> T-pose ----------------------------------------------------------------------------------------------
def arm_drop_angles(body):
    """The Dude is modelled with his arms hanging down; X Bot (the Mixamo rig) is in a T-pose. Measure the drop per side (radians)."""
    pts = np.array([(v.co.x, v.co.z) for v in body.data.vertices])
    out = {}
    for sign in (1, -1):
        side = pts[(pts[:, 0] * sign > 0.30) & (pts[:, 0] * sign < 0.75)]
        slope = np.polyfit(side[:, 0] * sign, side[:, 1], 1)[0]  # z per metre of arm length
        out[sign] = -math.atan(slope)
    log("arm drop angle (deg)", {k: round(math.degrees(v), 1) for k, v in out.items()})
    return out


def lower_arms(arm, drops):
    """A copy of the rig with both arm chains rotated down to match the mesh, so heat weighting finds the bones inside the arms."""
    a = arm.copy()
    a.data = arm.data.copy()
    a.name = "FanRigA"
    bpy.context.collection.objects.link(a)
    select_only([a])
    bpy.ops.object.mode_set(mode="EDIT")
    for side in ("Left", "Right"):
        top = a.data.edit_bones["mixamorig:%sArm" % side]
        sign = 1 if top.head.x > 0 else -1
        pivot = top.head.copy()
        rot = Matrix.Translation(pivot) @ Matrix.Rotation(sign * drops[sign], 4, "Y") @ Matrix.Translation(-pivot)
        chain = [top] + list(top.children_recursive)
        for eb in chain:
            eb.transform(rot, scale=False, roll=True)
    bpy.ops.object.mode_set(mode="OBJECT")
    return a


def raise_to_tpose(parts, lowered, arm):
    """Pose the lowered rig back onto the T-pose rig and bake that deformation into every part, giving a T-pose Dude."""
    select_only([lowered])
    bpy.ops.object.mode_set(mode="POSE")
    bpy.context.view_layer.update()
    for side in ("Left", "Right"):
        top = lowered.pose.bones["mixamorig:%sArm" % side]
        for pb in [top] + list(top.children_recursive):  # parents first
            pb.matrix = arm.data.bones[pb.name].matrix_local.copy()
            bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode="OBJECT")
    for name, obj in parts.items():
        if name == "Hair_geo":
            continue
        mod = obj.modifiers.new("tpose", "ARMATURE")
        mod.object = lowered
        select_only([obj])
        bpy.ops.object.modifier_apply(modifier=mod.name)


# ---- atlas ---------------------------------------------------------------------------------------------------------
def build_atlas(parts):
    atlas = np.zeros((ATLAS, ATLAS, 4), dtype=np.float32)
    mask = np.zeros((ATLAS, ATLAS, 4), dtype=np.float32)
    atlas[..., 3] = 1.0
    for key, (tex, _ratio, col, row, channel) in PARTS.items():
        img = bpy.data.images.load(DUDE_TEX + tex)
        img.scale(TILE_W, TILE_H)
        px = np.array(img.pixels[:], dtype=np.float32).reshape(TILE_H, TILE_W, 4)
        y0 = row * (ATLAS // 3)
        x0 = col * TILE_W
        by0 = ATLAS - y0 - TILE_H  # numpy row 0 is the bottom of a Blender image
        atlas[by0:by0 + TILE_H, x0:x0 + TILE_W, :3] = px[..., :3]
        if channel >= 0:
            mask[by0:by0 + TILE_H, x0:x0 + TILE_W, channel] = 1.0
        bpy.data.images.remove(img)
        obj = parts[key]
        uv = obj.data.uv_layers.active.data
        # Blender image row 0 is the bottom. Tile row 0 sits at the top of the atlas.
        v_top = 1.0 - (y0 / ATLAS)
        v_bot = 1.0 - ((y0 + TILE_H) / ATLAS)
        for loop in uv:
            u = min(max(loop.uv[0], 0.0), 1.0)
            v = min(max(loop.uv[1], 0.0), 1.0)
            loop.uv = ((x0 + u * TILE_W) / ATLAS, v_bot + v * (v_top - v_bot))
    for name, data, space in (("T_DudeFan_Color", atlas, "sRGB"), ("T_DudeFan_Mask", mask, "Non-Color")):
        im = bpy.data.images.new(name, ATLAS, ATLAS, alpha=True)
        im.colorspace_settings.name = space
        im.pixels.foreach_set(data.ravel())
        im.filepath_raw = os.path.join(OUT, name + ".png")
        im.file_format = "PNG"
        im.save()
    return bpy.data.images["T_DudeFan_Color"]


def material_for_preview(fan, image):
    mat = bpy.data.materials.new("FanAtlas")
    mat.use_nodes = True
    tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
    tex.image = image
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    fan.data.materials.clear()
    fan.data.materials.append(mat)


# ---- animation -----------------------------------------------------------------------------------------------------
def load_action(file_name, clip):
    before = set(bpy.data.actions)
    before_obj = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=os.path.join(MIXAMO, file_name))
    new = [a for a in bpy.data.actions if a not in before]
    assert new, "no action in " + file_name
    action = max(new, key=lambda a: a.frame_range[1] - a.frame_range[0])
    action.name = "A_" + clip
    action.use_fake_user = True
    scale_locations(action)
    for o in set(bpy.data.objects) - before_obj:
        bpy.data.objects.remove(o, do_unlink=True)
    return action


def action_fcurves(action):
    if hasattr(action, "fcurves") and len(action.fcurves):
        return list(action.fcurves)
    found = []
    for layer in action.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                found.extend(bag.fcurves)
    return found


def scale_locations(action):
    """The armature was applied from 0.01 scale, so Mixamo's cm translation keys must become metres."""
    n = 0
    for fc in action_fcurves(action):
        if fc.data_path.endswith(".location"):
            for kp in fc.keyframe_points:
                kp.co[1] *= 0.01
                kp.handle_left[1] *= 0.01
                kp.handle_right[1] *= 0.01
            fc.update()
            n += 1
    log("scaled", n, "location curves of", action.name)


def look_tweak(arm, t):
    """Add a restrained glance to the idle loop without the pronounced crowd-wide head tilt."""
    spin = math.sin(t / 3.0 * 2 * math.pi)
    for name, amount in (("mixamorig:Neck", 0.10), ("mixamorig:Head", 0.16)):
        pb = arm.pose.bones[name]
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = pb.rotation_quaternion @ Euler((0, 0, spin * amount), "XYZ").to_quaternion()
    pb = arm.pose.bones["mixamorig:Spine1"]
    pb.rotation_mode = "QUATERNION"
    pb.rotation_quaternion = pb.rotation_quaternion @ Euler((0.05 * spin, 0, 0), "XYZ").to_quaternion()


def sample_clip(arm, fan, action, kind, rest):
    """Per-frame vertex offsets from the rest pose (cm), shape (frames, verts, 3)."""
    if arm.animation_data is None:
        arm.animation_data_create()
    arm.animation_data.action = action
    start, end = action.frame_range
    seconds = min((end - start) / bpy.context.scene.render.fps, MAX_CLIP_SECONDS)
    frames = max(8, int(round(seconds * SAMPLE_FPS)))
    deps = bpy.context.evaluated_depsgraph_get()
    out = np.zeros((frames, len(rest), 3), dtype=np.float32)
    for k in range(frames):
        t = k / SAMPLE_FPS
        f = start + t * bpy.context.scene.render.fps
        bpy.context.scene.frame_set(int(math.floor(f)), subframe=f - math.floor(f))
        if kind == "look":
            look_tweak(arm, t)
        bpy.context.view_layer.update()
        deps = bpy.context.evaluated_depsgraph_get()
        ev = fan.evaluated_get(deps)
        me = ev.to_mesh()
        pos = np.empty(len(me.vertices) * 3, dtype=np.float32)
        me.vertices.foreach_get("co", pos)
        ev.to_mesh_clear()
        out[k] = pos.reshape(-1, 3) * 100.0 - rest * 100.0
    # blend the last frames into the first so the loop does not pop
    for i in range(LOOP_BLEND_FRAMES):
        w = (i + 1) / LOOP_BLEND_FRAMES
        w = w * w * (3 - 2 * w)
        k = frames - LOOP_BLEND_FRAMES + i
        out[k] = out[k] * (1 - w) + out[0] * w
    return out, frames


def reset_pose(arm):
    for pb in arm.pose.bones:
        pb.rotation_mode = "QUATERNION"
        pb.location = (0, 0, 0)
        pb.rotation_quaternion = Quaternion((1, 0, 0, 0))
        pb.scale = (1, 1, 1)


def bake(arm, fan):
    rest_mesh = fan.data
    rest = np.empty(len(rest_mesh.vertices) * 3, dtype=np.float32)
    rest_mesh.vertices.foreach_get("co", rest)
    rest = rest.reshape(-1, 3)
    verts = len(rest)
    assert verts <= 4096, "VAT texture is limited to 4096 vertices, mesh has %d" % verts
    clips, rows = [], []
    cursor = 0
    for name, file_name, kind in CLIPS:
        action = load_action(file_name, name) if file_name not in [c["file"] for c in clips] else None
        if action is None:
            action = next(a for a in bpy.data.actions if a.name == "A_" + next(c["name"] for c in clips if c["file"] == file_name))
        reset_pose(arm)
        data, frames = sample_clip(arm, fan, action, kind, rest)
        peak = np.abs(data).max()
        log("clip", name, "frames", frames, "max offset cm", round(float(peak), 1))
        clips.append({"name": name, "file": file_name, "start": cursor, "frames": frames, "fps": SAMPLE_FPS})
        rows.append(data)
        cursor += frames + 1                       # 1 spare row so bilinear filtering never mixes clips
        rows.append(np.repeat(data[-1:], 1, axis=0))
    pos = np.concatenate(rows, axis=0)
    height = len(pos)
    lo, hi = float(pos.min()), float(pos.max())
    log("vat texture", verts, "x", height, "range cm", round(lo, 1), round(hi, 1))
    img = bpy.data.images.new("T_DudeFan_VatPos", verts, height, alpha=True, float_buffer=True)
    img.colorspace_settings.name = "Non-Color"
    px = np.zeros((height, verts, 4), dtype=np.float32)
    px[..., :3] = pos
    px[..., 3] = 1.0
    px = px[::-1]                                  # file row 0 is the top. UE v = (row + 0.5) / height
    img.pixels.foreach_set(px.ravel())
    img.filepath_raw = os.path.join(OUT, "T_DudeFan_VatPos.exr")
    img.file_format = "OPEN_EXR"
    img.use_half_precision = True
    img.save()
    meta = {"verts": verts, "rows": height, "clips": [{k: v for k, v in c.items() if k != "file"} for c in clips],
            "sample_fps": SAMPLE_FPS, "fan_height_cm": FAN_HEIGHT * 100, "range_cm": [lo, hi],
            "rest_min_m": rest.min(axis=0).tolist(), "rest_max_m": rest.max(axis=0).tolist()}
    with open(os.path.join(OUT, "vat.json"), "w") as handle:
        json.dump(meta, handle, indent=1)
    return rest


def write_vat_uv(fan, verts):
    """UV1 = (index % 64, index // 64) / 64. Both are exact in half-float UVs, so the material rebuilds the index without precision loss."""
    me = fan.data
    layer = me.uv_layers.new(name="VatIndex")
    for loop in me.loops:
        i = loop.vertex_index
        layer.data[loop.index].uv = ((i % 64) / 64.0, (i // 64) / 64.0)


def atlas_tile(u, v):
    return min(int(u * 2), 1) + 2 * min(int((1.0 - v) * 3), 2)


def make_lods(fan, rest, verts):
    """LOD1/LOD2: decimated copies. Each LOD vertex reads the VAT column of the nearest LOD0 vertex of the same atlas tile
    (same body part), so one texture animates every LOD."""
    from mathutils.kdtree import KDTree
    uv0 = fan.data.uv_layers[0].data
    trees = {}
    per_tile = {}
    for loop in fan.data.loops:
        per_tile.setdefault(atlas_tile(*uv0[loop.index].uv), set()).add(loop.vertex_index)
    for tile, ids in per_tile.items():
        tree = KDTree(len(ids))
        order = sorted(ids)
        for n, vid in enumerate(order):
            tree.insert(Vector(rest[vid]), n)
        tree.balance()
        trees[tile] = (tree, order)
    lods = []
    for level, ratio in ((1, LOD_RATIOS[0]), (2, LOD_RATIOS[1])):
        dup = fan.copy()
        dup.data = fan.data.copy()
        bpy.context.collection.objects.link(dup)
        for m in list(dup.modifiers):
            dup.modifiers.remove(m)
        dup.parent = None
        for g in list(dup.vertex_groups):
            dup.vertex_groups.remove(g)
        select_only([dup])
        mod = dup.modifiers.new("dec", "DECIMATE")
        mod.ratio = ratio
        mod.delimit = {"UV", "MATERIAL"}
        bpy.ops.object.modifier_apply(modifier=mod.name)
        dup.name = "SM_DudeFan_LOD%d" % level
        me = dup.data
        uvs = me.uv_layers[0].data
        while len(me.uv_layers) > 1:  # decimation interpolated the inherited index channel into garbage; rebuild it as UV1
            me.uv_layers.remove(me.uv_layers[1])
        layer = me.uv_layers.new(name="VatIndex")
        for loop in me.loops:
            tree, order = trees[atlas_tile(*uvs[loop.index].uv)]
            _co, n, _d = tree.find(me.vertices[loop.vertex_index].co)
            i = order[n]
            layer.data[loop.index].uv = ((i % 64) / 64.0, (i // 64) / 64.0)
        log("LOD%d" % level, "tris", sum(len(p.vertices) - 2 for p in me.polygons), "verts", len(me.vertices))
        lods.append(dup)
    return lods


def export_static(fan, lods):
    mod = fan.modifiers.get("Armature")
    if mod:
        fan.modifiers.remove(mod)
    fan.parent = None
    for g in list(fan.vertex_groups):
        fan.vertex_groups.remove(g)
    # UE only reads LOD groups that Maya writes, so each LOD is its own FBX and the import script attaches it with import_lod.
    for obj, name in [(fan, "SM_DudeFan.fbx")] + [(lod, "SM_DudeFan_LOD%d.fbx" % (i + 1)) for i, lod in enumerate(lods)]:
        select_only([obj])
        path = os.path.join(OUT, name)
        bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, global_scale=1.0,
                                 apply_scale_options="FBX_SCALE_NONE", object_types={"MESH"}, add_leaf_bones=False,
                                 mesh_smooth_type="FACE", use_tspace=False)
        log("wrote", path, "tris", sum(len(p.vertices) - 2 for p in obj.data.polygons))


# ---- preview -------------------------------------------------------------------------------------------------------
def render_preview(arm, fan, rest_meta):
    """Contact sheet: one frame of each clip in the real skinned mesh, so poses and sit height can be checked by eye."""
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.display.shading.light = "STUDIO"
    sc.display.shading.color_type = "TEXTURE"
    sc.render.resolution_x, sc.render.resolution_y = 480, 640
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    bpy.context.collection.objects.link(cam)
    sc.camera = cam
    cam.location = (0, -5.2, 1.1)
    cam.rotation_euler = (math.radians(90), 0, 0)
    cam.data.lens = 40
    for name, file_name, kind in CLIPS:
        action = next(a for a in bpy.data.actions if a.name == "A_" + (name if kind is None else next(n for n, f, k in CLIPS if f == file_name and k is None)))
        reset_pose(arm)
        arm.animation_data.action = action
        for tag, frac in (("a", 0.25), ("b", 0.6)):
            start, end = action.frame_range
            f = start + (end - start) * frac
            sc.frame_set(int(f))
            if kind == "look":
                look_tweak(arm, frac * 3.0)
            bpy.context.view_layer.update()
            for view, loc, rot in (("", (0, -5.2, 1.1), (90, 0, 0)), ("_close", (0.0, -2.4, 0.75), (90, 0, 0)),
                                   ("_side", (2.4, 0.0, 0.75), (90, 0, 90))):
                cam.location = loc
                cam.rotation_euler = tuple(math.radians(a) for a in rot)
                sc.render.filepath = os.path.join(OUT, "preview_%s_%s%s.png" % (name, tag, view))
                bpy.ops.render.render(write_still=True)
    # rest pose
    reset_pose(arm)
    arm.animation_data.action = None
    sc.render.filepath = os.path.join(OUT, "preview_rest.png")
    bpy.ops.render.render(write_still=True)


def main():
    clean_scene()
    parts = load_dude()
    arm = load_armature()
    drops = arm_drop_angles(parts["Body_geo"])  # before decimation, while the arms still have their shape
    for key, (_tex, ratio, _c, _r, _m) in PARTS.items():
        decimate(parts[key], ratio)
    for key, grow in (("pant_geo", 0.009), ("Shirt_geo", 0.011), ("Shoes_geo", 0.004), ("Belt_geo", 0.004)):
        inflate(parts[key], grow)
    image = build_atlas(parts)
    lowered = lower_arms(arm, drops)
    solve_weights(lowered, parts)
    raise_to_tpose(parts, lowered, arm)
    bpy.data.objects.remove(lowered, do_unlink=True)
    fan = join_and_bind(arm, parts)
    material_for_preview(fan, image)
    tris = sum(len(p.vertices) - 2 for p in fan.data.polygons)
    log("fan tris", tris, "verts", len(fan.data.vertices))
    rest = bake(arm, fan)
    if PREVIEW:
        render_preview(arm, fan, None)
    write_vat_uv(fan, len(rest))
    lods = make_lods(fan, rest, len(rest))
    export_static(fan, lods)
    log("done")


main()
