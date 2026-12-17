"""Export the Dude fan as a static T-pose FBX (UVs, one material per part) for the crowd.

  mayapy maya_export_dude.py <Dude_Rig_Beta_V_8_Low.ma> <out_dir> [--inspect]

The Dude's own rig is a custom stretch rig, so only the visible skinned meshes are exported (the rig is dropped).
Blender re-skins the result to a Mixamo skeleton (Tools/blender_build_fan.py).
"""
import os
import sys

import maya.standalone

maya.standalone.initialize()
import maya.cmds as mc

src, out = sys.argv[1], sys.argv[2]
mc.loadPlugin("fbxmaya", quiet=True)
mc.file(src, open=True, force=True, ignoreVersion=True, prompt=False)
SKIP = ("teeth", "tongue", "eye", "cornea", "brows", "_drv", "ctrl", "control", "lattice", "proxy", "cage")

parts = []
for shape in mc.ls(type="mesh", long=True, noIntermediate=True):
    if not mc.getAttr(shape + ".visibility"):
        continue
    xf = mc.listRelatives(shape, parent=True, fullPath=True)[0]
    if any(k in xf.lower() for k in SKIP) or not (mc.ls(mc.listHistory(shape) or [], type="skinCluster")):
        continue
    parts.append((xf, mc.polyEvaluate(shape, triangle=True), mc.polyEvaluate(shape, vertex=True)))

print("PARTS", len(parts))
for xf, t, v in parts:
    bb = mc.exactWorldBoundingBox(xf)
    print("PART %s tris=%s verts=%s bbox_y=%.1f..%.1f" % (xf.split("|")[-1], t, v, bb[1], bb[4]))
if "--inspect" in sys.argv:
    sys.exit(0)

os.makedirs(out, exist_ok=True)
dups = []
for xf, _t, _v in parts:
    d = mc.duplicate(xf, returnRootsOnly=True)[0]
    if mc.listRelatives(d, parent=True):
        d = mc.parent(d, world=True)[0]
    for a in ("tx", "ty", "tz", "rx", "ry", "rz", "sx", "sy", "sz", "v"):
        mc.setAttr("%s.%s" % (d, a), lock=False)
    mc.delete(d, constructionHistory=True)
    mc.makeIdentity(d, apply=True, translate=True, rotate=True, scale=True)
    dups.append(d)
mc.select(dups, replace=True)
path = os.path.join(out, "Dude_static.fbx").replace("\\", "/")
mc.FBXResetExport()
mc.FBXExportUpAxis("y")
mc.file(path, force=True, options="v=0", type="FBX export", exportSelected=True)
print("WROTE", path)
