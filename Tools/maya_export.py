"""Bake AdvancedSkeleton deform joints from a Maya shot and export FBX for Unreal.

Usage (headless):
  mayapy maya_export.py <shot.mb> <out_dir> [--only <namespace substring>] [--rigs <ns>,<ns>]   (animation)
  mayapy maya_export.py <rig.mb>  <out_dir> --mesh                           (skeleton, from the rig file: neutral pose)

Writes <out_dir>/<Char>/<SHOT>_<Char>[_r<tag>].fbx (animation; _r<tag> only when the shot holds several rigs of that
character, tag = the namespace's trailing number, '0' if none), or <Char>_SKM.fbx with --mesh
(skeleton + a stand-in box, needed once per rig to create the UE skeleton / IK Rig).

The rig's own joints can sit under scaled groups (the Duck's DeformationSystem is 5.8x) and
use segment-scale compensation, neither of which survives FBX -> UE. So we export a clean
copy: unscaled joints with the same names under a 'root' joint at the origin, constrained
to the originals and baked. The source scene is never saved.
"""
import json
import os
import re
import sys

import maya.standalone

maya.standalone.initialize()
import maya.cmds as mc
import maya.mel as mel


def rigs():
    """(namespace, DeformationSystem group) for every AdvancedSkeleton rig in the scene."""
    out = []
    for d in mc.ls("DeformationSystem", "*:DeformationSystem", "*:*:DeformationSystem", long=True) or []:
        if d.split("|")[-1].rpartition(":")[2] != "DeformationSystem":  # skip e.g. FaceDeformationSystem
            continue
        out.append((d.split("|")[-1].rpartition(":")[0] or "root", d))
    return out


CHARACTERS = (("cat", "Cat"), ("duck", "Duck"), ("chee", "Cheetah"), ("husband", "Husband"))


def character(name):
    """Map a namespace or rig file name to the character it is (several cats in a shot share one skeleton)."""
    low = name.lower()
    return next((c for key, c in CHARACTERS if key in low), name.split(":")[-1])


def rig_tag(ns):
    """Stable id of one rig among its character's rigs in a shot: the namespace's trailing number ('Ready_Duck_v3' -> '3'), '0' if none."""
    m = re.search(r"(\d+)$", ns)
    return m.group(1) if m else "0"


def body_length(joints):
    """World length of the bone chain Head_M -> Root_M. Pose-independent, so it measures how big the rig is in this scene."""
    by_name = {j.split("|")[-1].rpartition(":")[2]: j for j in joints}
    node, total = by_name["Head_M"], 0.0
    while node.split("|")[-1].rpartition(":")[2] != "Root_M":
        parent = mc.listRelatives(node, parent=True, fullPath=True)[0]
        a, b = (mc.xform(n, q=True, worldSpace=True, translation=True) for n in (node, parent))
        total += sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5
        node = parent
    return total


def clean_skeleton(grp):
    """Unscaled copy of grp's joints under a new 'root' joint, each parent-constrained to its original.

    Also returns the rig's body length in this scene (shots scale rigs ~5x relative to the rig files).
    """
    joints = sorted(mc.listRelatives(grp, allDescendents=True, type="joint", fullPath=True) or [], key=lambda j: j.count("|"))
    length = body_length(joints)
    mc.select(clear=True)
    root = mc.joint(name="root", position=(0, 0, 0))
    copies, constraints = {}, []
    for j in joints:
        parent = (mc.listRelatives(j, parent=True, fullPath=True) or [None])[0]
        mc.select(copies.get(parent, root), replace=True)
        c = mc.joint(name=j.split("|")[-1].rpartition(":")[2])
        mc.xform(c, worldSpace=True, translation=mc.xform(j, q=True, worldSpace=True, translation=True))
        mc.xform(c, worldSpace=True, rotation=mc.xform(j, q=True, worldSpace=True, rotation=True))
        copies[j] = mc.ls(c, long=True)[0]
        constraints += mc.parentConstraint(j, c, maintainOffset=False)
    return root, list(copies.values()), constraints, length


def fbx_settings(bake, start, end):
    mel.eval("FBXResetExport")
    mel.eval("FBXExportUpAxis y")
    mel.eval("FBXExportConvertUnitString cm")
    mel.eval("FBXExportInputConnections -v false")
    mel.eval("FBXExportConstraints -v false")
    mel.eval("FBXExportSkins -v true")
    mel.eval("FBXExportShapes -v false")
    mel.eval("FBXExportBakeComplexAnimation -v %s" % ("true" if bake else "false"))
    mel.eval("FBXExportBakeComplexStart -v %d" % start)
    mel.eval("FBXExportBakeComplexEnd -v %d" % end)


def main():
    args = sys.argv[1:]
    shot, out_dir = args[0], args[1]
    with_mesh = "--mesh" in args
    only = args[args.index("--only") + 1] if "--only" in args else None
    rig_filter = set(args[args.index("--rigs") + 1].split(",")) if "--rigs" in args else None

    mc.loadPlugin("fbxmaya", quiet=True)
    # Shots reference the rigs. Batch Maya does not load those references unless asked, and the
    # source files stay untouched (this open is never saved).
    mc.file(shot, open=True, force=True, ignoreVersion=True, prompt=False, loadReferenceDepth="all")
    start = mc.playbackOptions(q=True, min=True)
    end = mc.playbackOptions(q=True, max=True)
    shot_name = os.path.splitext(os.path.basename(shot))[0].replace("Soccer06_", "")

    found = rigs()
    if not found:
        sys.exit("No AdvancedSkeleton DeformationSystem found in " + shot)

    count = {}
    for ns, _ in found:
        count[character(ns)] = count.get(character(ns), 0) + 1
    tags = {}
    for ns, _ in found:
        tags.setdefault(character(ns), []).append(rig_tag(ns))
    if not with_mesh and any(len(t) != len(set(t)) for t in tags.values()):
        sys.exit("ambiguous rig tags (two namespaces end in the same number): %s" % tags)
    if rig_filter and not rig_filter <= {ns for ns, _ in found}:
        sys.exit("--rigs names not found in %s: %s" % (shot, sorted(rig_filter - {ns for ns, _ in found})))

    for ns, grp in found:
        if only and only not in ns:
            continue
        if rig_filter and ns not in rig_filter:
            continue
        rig = character(os.path.basename(shot) if with_mesh else ns)
        mc.currentTime(start)
        root, joints, constraints, length = clean_skeleton(grp)
        dst_dir = os.path.join(out_dir, rig)
        rig_info = os.path.join(os.path.dirname(os.path.abspath(out_dir)), "Rigs", rig, rig + "_SKM.json")
        if with_mesh:
            scale = 1.0
        elif os.path.exists(rig_info):
            scale = length / json.load(open(rig_info))["body_length"]
        else:
            sys.exit("Export the %s rig first (--mesh from its rig file): missing %s" % (rig, rig_info))
        sel = [root] + joints
        if with_mesh:
            # UE needs geometry to create a skeleton; weight a small box fully to 'root'.
            box = mc.polyCube(name="SkeletonCarrier", width=10, height=10, depth=10)[0]
            mc.skinCluster(root, box, toSelectedBones=True)
            sel.append(box)
        else:
            mc.bakeResults(sel, t=(start, end), simulation=True, preserveOutsideKeys=False,
                           sparseAnimCurveBake=False, minimizeRotation=True)
        mc.delete(constraints)
        if abs(scale - 1) > 1e-3:
            # Back to rig units, so every shot matches the rig file's skeleton whatever scale it was animated at.
            if with_mesh:
                for j in joints:
                    mc.setAttr(j + ".translate", *[v / scale for v in mc.getAttr(j + ".translate")[0]])
            else:
                mc.scaleKey(joints, attribute=["translateX", "translateY", "translateZ"], valueScale=1 / scale, valuePivot=0)
        mc.select(sel, replace=True)
        fbx_settings(not with_mesh, start, end)

        os.makedirs(dst_dir, exist_ok=True)
        if with_mesh:
            json.dump({"body_length": length}, open(rig_info, "w"))
        suffix = "_r%s" % rig_tag(ns) if count[character(ns)] > 1 and not with_mesh else ""
        name = "%s_SKM.fbx" % rig if with_mesh else "%s_%s%s.fbx" % (shot_name, rig, suffix)
        dst = os.path.join(dst_dir, name).replace("\\", "/")
        mel.eval('FBXExport -f "%s" -s' % dst)
        assert os.path.getsize(dst) > 0, dst
        print("EXPORTED %s (%s) joints=%d frames=%d-%d scene_scale=%.2f pelvis_height=%.1f -> %s" % (
            rig, ns, len(joints), start, end, scale, mc.xform(joints[0], q=True, worldSpace=True, translation=True)[1], dst))
        mc.delete(sel)


main()
