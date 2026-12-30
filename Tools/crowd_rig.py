"""The crowd fan as a skeleton in numpy, for Tools/blender_crowd_motion.py (run inside Blender, which brings numpy).

Space: metres, Blender axes (X = the fan's left, -Y = the way he faces, Z = up). A bone's rotation is the turn away from the T-pose,
so in the T-pose every rotation is the identity and "turn about X" means the same for every bone.
"""
import glob
import json
import math
import os

import bpy
import numpy as np
from mathutils import Matrix

BONES = ["Hips", "Spine", "Spine1", "Spine2", "Neck", "Head",
         "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder", "RightArm", "RightForeArm", "RightHand",
         "LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase"]
PARENT = [-1, 0, 1, 2, 3, 4, 3, 6, 7, 8, 3, 10, 11, 12, 0, 14, 15, 16, 0, 18, 19, 20]
B = {n: i for i, n in enumerate(BONES)}
MIRROR = [B[n.replace("Left", "#").replace("Right", "Left").replace("#", "Right")] for n in BONES]


# ---- quaternions (w, x, y, z), any leading shape ---------------------------------------------------------------------
def qmul(a, b):
    aw, ax, ay, az = np.moveaxis(a, -1, 0)
    bw, bx, by, bz = np.moveaxis(b, -1, 0)
    return np.stack([aw * bw - ax * bx - ay * by - az * bz, aw * bx + ax * bw + ay * bz - az * by,
                     aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw], -1)


def qinv(q):
    return q * np.array([1.0, -1.0, -1.0, -1.0])


def qrot(q, v):
    u = q[..., 1:]
    c = 2.0 * np.cross(u, v)
    return v + q[..., :1] * c + np.cross(u, c)


def axis(ax, degrees):
    """A turn about an axis; degrees may be an array over frames."""
    a = np.radians(np.asarray(degrees, dtype=float)) * 0.5
    v = {"x": (1, 0, 0), "y": (0, 1, 0), "z": (0, 0, 1)}.get(ax, ax) if isinstance(ax, str) else ax
    v = np.asarray(v, dtype=float)
    v = v / np.linalg.norm(v, axis=-1, keepdims=True)
    return np.concatenate([np.cos(a)[..., None], np.sin(a)[..., None] * v], -1)


def qnorm(q):
    return q / np.linalg.norm(q, axis=-1, keepdims=True)


def slerp(a, b, w):
    w = np.asarray(w, dtype=float)
    d = np.sum(a * b, -1)
    b = np.where(d[..., None] < 0, -b, b)
    d = np.clip(np.abs(d), 0, 1)
    th = np.arccos(d)
    s = np.sin(th)
    small = s < 1e-5
    s = np.where(small, 1, s)
    wa = np.where(small, 1 - w, np.sin((1 - w) * th) / s)
    wb = np.where(small, w, np.sin(w * th) / s)
    return qnorm(a * wa[..., None] + b * wb[..., None])


def from_to(a, b):
    """The shortest turn that takes direction a to direction b."""
    a = a / np.linalg.norm(a, axis=-1, keepdims=True)
    b = b / np.linalg.norm(b, axis=-1, keepdims=True)
    w = 1 + np.sum(a * b, -1, keepdims=True)
    return qnorm(np.concatenate([np.maximum(w, 1e-6), np.cross(a, b)], -1))


def mat_to_q(m):
    """Rotation matrices (n, 3, 3) to quaternions, kept on one side so they can be blended."""
    out = np.array([tuple(Matrix(x.tolist()).to_quaternion()) for x in m.reshape(-1, 3, 3)]).reshape(m.shape[:-2] + (4,))
    return out


def continuous(q):
    q = q.copy()
    for f in range(1, len(q)):
        flip = np.sum(q[f] * q[f - 1], -1) < 0
        q[f][flip] *= -1
    return q


# ---- the rig ---------------------------------------------------------------------------------------------------------
class Motion:
    """hips: (frames, 3). local: (frames, bones, 4), each bone's turn relative to its parent."""

    def __init__(self, hips, local):
        self.hips = np.asarray(hips, dtype=float)
        self.local = np.asarray(local, dtype=float)

    def __len__(self):
        return len(self.hips)

    def copy(self):
        return Motion(self.hips.copy(), self.local.copy())


def fk(rest, m):
    """World turns and joint places of every bone."""
    n = len(m)
    q = np.zeros((n, len(BONES), 4))
    p = np.zeros((n, len(BONES), 3))
    for b, par in enumerate(PARENT):
        if par < 0:
            q[:, b], p[:, b] = m.local[:, b], m.hips
        else:
            q[:, b] = qmul(q[:, par], m.local[:, b])
            p[:, b] = p[:, par] + qrot(q[:, par], np.broadcast_to(rest[b] - rest[par], (n, 3)))
    return q, p


def load_motion(path, fps=30.0):
    """Read an X Bot FBX exported from Unreal: rest joints, and the motion at 30 frames a second."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.fps = int(fps)
    bpy.ops.import_scene.fbx(filepath=path)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    act = arm.animation_data.action
    # The hips became the armature object. In the T-pose they are upright: FBX is Y up in cm, Blender Z up in metres.
    up = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1))) @ Matrix.Scale(0.01, 4)
    rest_m = {"Hips": up}
    for n in BONES[1:]:
        rest_m[n] = up @ arm.data.bones[n].matrix_local
    rest = np.array([list(rest_m[n].translation) for n in BONES])
    inv = [np.linalg.inv(np.array(rest_m[n].to_3x3().normalized())) for n in BONES]
    start, end = act.frame_range
    n = int(round(end - start)) + 1
    rot = np.zeros((n, len(BONES), 3, 3))
    hips = np.zeros((n, 3))
    for f in range(n):
        sc.frame_set(int(start) + f)
        w = arm.matrix_world
        hips[f] = w.translation
        for b, name in enumerate(BONES):
            mw = w if b == 0 else w @ arm.pose.bones[name].matrix
            rot[f, b] = np.array(mw.to_3x3().normalized()) @ inv[b]
    q = continuous(mat_to_q(rot))
    local = q.copy()
    for b, par in enumerate(PARENT):
        if par >= 0:
            local[:, b] = qmul(qinv(q[:, par]), q[:, b])
    return rest, Motion(hips, continuous(local))


# ---- the fan mesh ----------------------------------------------------------------------------------------------------
def load_fan(src):
    """The fan of the game: rest places and faces, numbered the way UV1 numbers them."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=src + "/SM_DudeFan.fbx")
    obs = [o for o in bpy.data.objects if o.type == "MESH"]
    ob = max(obs, key=lambda o: len(o.data.vertices))
    me = ob.data
    mw = np.array(ob.matrix_world)
    co = np.empty(len(me.vertices) * 3)
    me.vertices.foreach_get("co", co)
    co = co.reshape(-1, 3) @ mw[:3, :3].T + mw[:3, 3]
    uv1 = me.uv_layers[1].data
    uv0 = me.uv_layers[0].data
    idx = np.full(len(me.vertices), -1)
    loops = []
    for l in me.loops:
        u, v = uv1[l.index].uv
        i = int(round(u * 64)) + 64 * int(round(v * 64))
        idx[l.vertex_index] = i
        loops.append((i, tuple(uv0[l.index].uv)))
    n = idx.max() + 1
    rest = np.full((n, 3), np.nan)
    rest[idx[idx >= 0]] = co[idx >= 0]
    assert not np.isnan(rest).any(), "some VAT columns have no vertex"
    faces = [[loops[k][0] for k in p.loop_indices] for p in me.polygons]
    uvs = [loops[k][1] for p in me.polygons for k in p.loop_indices]
    return rest, faces, uvs


def load_vat(src):
    img = bpy.data.images.load(src + "/T_DudeFan_VatPos.exr")
    w, h = img.size
    px = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(px)
    return px.reshape(h, w, 4)[::-1, :, :3].astype(float) * 0.01


def skin_matrices(rest, m):
    q, p = fk(rest, m)
    return q, p - qrot(q, np.broadcast_to(rest, p.shape))


def deform(points, idx, wgt, q, t):
    """Skin points (v, 3) by bones idx (v, 4) and weights wgt for one frame: q (b, 4), t (b, 3)."""
    out = np.zeros_like(points)
    for k in range(idx.shape[1]):
        out += wgt[:, k:k + 1] * (qrot(q[idx[:, k]], points) + t[idx[:, k]])
    return out
