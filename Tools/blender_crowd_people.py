"""Build the people of the stands and their seat (after step 2 of Tools/blender_crowd_motion.py, which solves the skin).

  blender -b --factory-startup -P Tools/blender_crowd_people.py [-- --preview]
Writes Saved/CrowdWork/out/people/SM_Fan_<name>_LOD<n>.fbx, SM_FanSeat_LOD<n>.fbx and people.json; Tools/ue_crowd_people.py brings them in.
Every point carries what M_CrowdFan needs, so it reads nothing but the bones:
  UV0 the picture (a shirt: where on the shirt)   UV1 bones: a + 32 b, c + 32 d   UV2 weights a, b   UV3 weight c, what he is made of
  vertex colour R how open the place is (soft shadow)
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
import numpy as np

from crowd_people import PEOPLE, SMALL, apply, base, cloth_uv, copy, drop_crumbs, drop_kinds, get_weights, person, seat, shade
from crowd_rig import load_fan

WORK = os.path.join(os.path.dirname(HERE), "Saved", "CrowdWork").replace("\\", "/")
OUT = WORK + "/out/people"
TRIANGLES = (9000, 2600, 800, 240)


def pack(ob):
    me, w = ob.data, get_weights(ob)
    assert (w.sum(1) > 0.99).all(), ob.name + ": a point without a bone"
    idx = np.argsort(-w, axis=1, kind="stable")[:, :4]
    wgt = np.take_along_axis(w, idx, 1)
    wgt /= wgt.sum(1, keepdims=True)
    point = np.empty(len(me.loops), dtype=np.int32)
    me.loops.foreach_get("vertex_index", point)
    kind = np.empty(len(me.loops))
    for p in me.polygons:
        kind[p.loop_start:p.loop_start + p.loop_total] = p.material_index
    for name, u, v in (("Bones", idx[point, 0] + 32 * idx[point, 1], idx[point, 2] + 32 * idx[point, 3]), ("Weights", wgt[point, 0], wgt[point, 1]), ("Rest", wgt[point, 2], kind)):
        layer = me.uv_layers.new(name=name)
        layer.data.foreach_set("uv", np.stack([u, v], 1).astype(np.float32).ravel())
    open_ = me.color_attributes.new("Open", "FLOAT_COLOR", "POINT")
    s = shade(ob)
    open_.data.foreach_set("color", np.stack([s, s, s, np.ones_like(s)], 1).astype(np.float32).ravel())
    me.uv_layers.active_index = 0


def write(ob, path):
    ob.data.materials.clear()
    for p in ob.data.polygons:
        p.material_index = 0
    ob.data.materials.append(bpy.data.materials.get("Fan") or bpy.data.materials.new("Fan"))
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={"MESH"}, use_mesh_modifiers=False, mesh_smooth_type="FACE",
                             colors_type="LINEAR", add_leaf_bones=False, bake_anim=False, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE", use_tspace=False)


def main():
    os.makedirs(OUT, exist_ok=True)
    fan, faces, uvs = load_fan(WORK + "/src")
    skin = np.load(WORK + "/skin.npz")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    parts = base(fan, faces, uvs, skin["idx"], skin["wgt"])
    counts = {}
    todo = [("SM_Fan_" + who["name"], lambda who=who: person(parts, who), TRIANGLES) for who in PEOPLE] + [("SM_FanSeat", seat, (10000, 90))]
    for name, build, sizes in todo:
        whole = build()
        for lod, most in enumerate(sizes):
            ob = copy(whole, "%s_LOD%d" % (name, lod))
            if lod > 1:
                drop_kinds(ob, SMALL)
                drop_crumbs(ob, 0.05 if lod == 2 else 0.09)
            apply(ob, "TRIANGULATE")
            if len(ob.data.polygons) > most:
                apply(ob, "DECIMATE", ratio=most / len(ob.data.polygons), use_collapse_triangulate=True)
            if name != "SM_FanSeat":
                cloth_uv(ob)
            pack(ob)
            counts["%s_LOD%d" % (name, lod)] = len(ob.data.polygons)
            write(ob, "%s/%s_LOD%d.fbx" % (OUT, name, lod))
        print("PEOPLE", name, [counts["%s_LOD%d" % (name, lod)] for lod in range(len(sizes))])
    with open(OUT + "/people.json", "w", encoding="utf-8") as handle:
        json.dump(dict(people=[who["name"] for who in PEOPLE], lods=len(TRIANGLES), triangles=counts), handle, indent=1)


main()
