"""Bake AdvancedSkeleton deform joints from a Maya shot and export FBX for Unreal.

Usage (headless):
  mayapy maya_export.py <shot.mb> <out_dir> [--mesh] [--only <namespace substring>]

Writes <out_dir>/<Rig>/<SHOT>_<Rig>.fbx (skeleton only), or <Rig>_SKM.fbx with --mesh
(skinned meshes + skeleton, needed once per rig to create the UE skeleton / IK Rig).
The source scene is never saved.
"""
import os
import sys

import maya.standalone

maya.standalone.initialize()
import maya.cmds as mc
import maya.mel as mel


def rigs():
    """(namespace, DeformationSystem group) for every AdvancedSkeleton rig in the scene."""
    out = []
    for d in mc.ls("*DeformationSystem", "*:DeformationSystem", "*:*:DeformationSystem", long=True) or []:
        short = d.split("|")[-1]
        out.append((short.rpartition(":")[0] or "root", d))
    return out


def skinned_meshes(joints):
    js = set(mc.ls(joints, long=True))
    meshes = set()
    for sc in mc.ls(type="skinCluster") or []:
        if js.intersection(mc.ls(mc.skinCluster(sc, q=True, influence=True) or [], long=True)):
            for g in mc.skinCluster(sc, q=True, geometry=True) or []:
                meshes.update(mc.listRelatives(g, parent=True, fullPath=True) or [])
    return sorted(meshes)


def main():
    args = sys.argv[1:]
    shot, out_dir = args[0], args[1]
    with_mesh = "--mesh" in args
    only = args[args.index("--only") + 1] if "--only" in args else None

    mc.loadPlugin("fbxmaya", quiet=True)
    mc.file(shot, open=True, force=True, ignoreVersion=True, prompt=False)
    start = mc.playbackOptions(q=True, min=True)
    end = mc.playbackOptions(q=True, max=True)
    shot_name = os.path.splitext(os.path.basename(shot))[0].replace("Soccer06_", "")

    found = rigs()
    if not found:
        sys.exit("No AdvancedSkeleton DeformationSystem found in " + shot)

    for ns, grp in found:
        if only and only not in ns:
            continue
        joints = mc.listRelatives(grp, allDescendents=True, type="joint", fullPath=True) or []
        rig = ns.split(":")[-1]
        if not with_mesh:
            # Bake control-driven motion onto the deform joints (FBX export skips constraints).
            mc.bakeResults(joints, t=(start, end), simulation=True, preserveOutsideKeys=False,
                           sparseAnimCurveBake=False, minimizeRotation=True)
        sel = joints + (skinned_meshes(joints) if with_mesh else [])
        mc.select(sel, replace=True)

        mel.eval("FBXResetExport")
        mel.eval("FBXExportUpAxis y")
        mel.eval("FBXExportConvertUnitString cm")
        mel.eval("FBXExportInputConnections -v false")
        mel.eval("FBXExportConstraints -v false")
        mel.eval("FBXExportSkins -v %s" % ("true" if with_mesh else "false"))
        mel.eval("FBXExportShapes -v %s" % ("true" if with_mesh else "false"))
        mel.eval("FBXExportBakeComplexAnimation -v %s" % ("false" if with_mesh else "true"))
        mel.eval("FBXExportBakeComplexStart -v %d" % start)
        mel.eval("FBXExportBakeComplexEnd -v %d" % end)

        dst_dir = os.path.join(out_dir, rig)
        os.makedirs(dst_dir, exist_ok=True)
        name = "%s_SKM.fbx" % rig if with_mesh else "%s_%s.fbx" % (shot_name, rig)
        dst = os.path.join(dst_dir, name).replace("\\", "/")
        mel.eval('FBXExport -f "%s" -s' % dst)
        assert os.path.getsize(dst) > 0, dst
        print("EXPORTED %s joints=%d frames=%d-%d -> %s" % (rig, len(joints), start, end, dst))


main()
