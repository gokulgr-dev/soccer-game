"""The people in the stands, built from the one man of SM_DudeFan, for Tools/blender_crowd_people.py (run inside Blender).

He had a bent left arm, no eyes, a whole naked body under his clothes and the back of a bodybuilder. The right half of him is mirrored,
the hidden body goes, he gets eyes, brows and the proportions of a man, and every person is a set of numbers and parts on top of that.
Space: metres, Blender axes, T-pose, as in crowd_rig.py. The joints never move, so every motion fits every person.
"""
import math

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from crowd_rig import B, BONES
from crowd_skin import BODY, SHIRT, TROUSERS, pieces

SHOES, HAIR, BELT = (1, 1), (1, 2), (0, 2)
# What a face is; M_CrowdFan (ue_crowd_motion.py) colours by this number.
SKIN, CLOTH, LEGS, SHOE, LEATHER, LOCKS, WHITE, IRIS, PUPIL, CAP, SCARF, LIPS = range(12)
OF_PIECE = {BODY: SKIN, SHIRT: CLOTH, TROUSERS: LEGS, SHOES: SHOE, BELT: LEATHER, HAIR: LOCKS}
ARM_Y, ARM_Z = 0.076, 1.441                              # the arms are straight along x here

# belly, chest, arm and leg are thickness; head, wide, jaw and nose shape the face
PEOPLE = [
    dict(name="Quiff", hair="quiff"),
    dict(name="Crop", hair="crop", beard="stubble", wide=1.06, jaw=1.08, chest=1.04, arm=1.04),
    dict(name="CapMan", hair="cap", nose=0.85, belly=0.035, chest=1.05, sleeve=False),
    dict(name="Beard", hair="crop", beard="full", wide=1.05, belly=0.06, chest=1.08, arm=1.08, leg=1.06, sleeve=True),
    dict(name="LongHair", woman=True, hair="long", nose=0.62, jaw=0.86),
    dict(name="Ponytail", woman=True, hair="tail", nose=0.68, jaw=0.90, wide=0.97, sleeve=True, scarf=True),
    dict(name="BaldMan", hair="bald", beard="full", wide=1.08, jaw=1.06, belly=0.075, chest=1.10, arm=1.08, leg=1.08, scarf=True),
    dict(name="Beanie", hair="beanie", beard="stubble", nose=0.9, wide=0.98, sleeve=True, chest=0.95, arm=0.95),
    dict(name="Curly", hair="curly", nose=0.92, wide=1.02, chest=0.93, arm=0.92, leg=0.95),
    dict(name="WomanCap", woman=True, hair="capwoman", nose=0.65, jaw=0.88, sleeve=True),
    dict(name="ScarfMan", hair="crop", nose=1.05, wide=0.95, jaw=0.94, chest=0.96, sleeve=True, scarf=True),
    dict(name="Bob", woman=True, hair="bob", nose=0.6, jaw=0.88, wide=1.04, belly=0.02, chest=1.05, arm=1.05, leg=1.05),
]


def ease(x, a, b):
    t = np.clip((np.asarray(x, dtype=float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


# ---- meshes as Blender objects: the face's material number says what it is, the vertex groups are the bones --------------
def make(name, points, faces, what, weights=None, uvs=None):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(p) for p in points], [], [list(map(int, f)) for f in faces])
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    for n in range(12):
        me.materials.append(bpy.data.materials.get("W%02d" % n) or bpy.data.materials.new("W%02d" % n))
    me.polygons.foreach_set("material_index", np.broadcast_to(np.asarray(what, dtype=np.int32), len(me.polygons)).copy())
    layer = me.uv_layers.new(name="UV")
    if uvs is not None:
        layer.data.foreach_set("uv", np.asarray(uvs, dtype=np.float32).ravel())
    elif np.ndim(what) == 0 and what == LOCKS:
        layer.data.foreach_set("uv", np.tile([PLAIN + 0.5, 0.5], len(me.loops)).astype(np.float32))
    for n in BONES:
        ob.vertex_groups.new(name=n)
    if weights is not None:
        set_weights(ob, weights)
    return ob


def set_weights(ob, w):
    everyone = list(range(len(ob.data.vertices)))
    for b, group in enumerate(ob.vertex_groups):
        group.remove(everyone)
        for v in np.flatnonzero(w[:, b] > 1e-4):
            group.add([int(v)], float(w[v, b]), "REPLACE")


def get_weights(ob):
    w = np.zeros((len(ob.data.vertices), len(BONES)))
    for v in ob.data.vertices:
        for g in v.groups:
            w[v.index, g.group] = g.weight
    return w / np.maximum(w.sum(1, keepdims=True), 1e-9)


def places(ob):
    p = np.empty(len(ob.data.vertices) * 3)
    ob.data.vertices.foreach_get("co", p)
    return p.reshape(-1, 3)


def put(ob, p):
    ob.data.vertices.foreach_set("co", np.asarray(p, dtype=np.float32).ravel())
    ob.data.update()


def normals(ob):
    n = np.empty(len(ob.data.vertices) * 3)
    ob.data.vertex_normals.foreach_get("vector", n)
    return n.reshape(-1, 3)


def apply(ob, kind, **props):
    bpy.context.view_layer.objects.active = ob
    m = ob.modifiers.new("m", kind)
    for k, v in props.items():
        setattr(m, k, v)
    bpy.ops.object.modifier_apply(modifier=m.name)


def edit(ob, work):
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    work(bm)
    bm.to_mesh(ob.data)
    bm.free()
    ob.data.update()


def drop_faces(ob, gone):
    """gone: a test on the middle of a face."""
    edit(ob, lambda bm: (bmesh.ops.delete(bm, geom=[f for f in bm.faces if gone(f.calc_center_median())], context="FACES")))


def copy(ob, name):
    new = ob.copy()
    new.data = ob.data.copy()
    new.name = name
    bpy.context.scene.collection.objects.link(new)
    return new


def join(parts, name):
    bpy.ops.object.select_all(action="DESELECT")
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    parts[0].name = name
    return parts[0]


def recolour(ob, what):
    ob.data.polygons.foreach_set("material_index", np.full(len(ob.data.polygons), what, dtype=np.int32))


# ---- the base --------------------------------------------------------------------------------------------------------
def base(fan, faces, uvs, idx, wgt):
    """The parts of the man, symmetrical, welded and rounded: {what: object}."""
    full = np.zeros((len(fan), len(BONES)))
    np.put_along_axis(full, idx, wgt, 1)
    loop_at = np.cumsum([0] + [len(f) for f in faces])
    where = {}
    for i, f in enumerate(faces):
        u, v = np.mean(uvs[loop_at[i]:loop_at[i + 1]], axis=0)
        where.setdefault((int(u * 2), int((1 - v) * 3)), []).append(i)
    parts = {}
    for piece, mine in where.items():
        used = np.unique(np.concatenate([faces[i] for i in mine]))
        new = {v: k for k, v in enumerate(used)}
        ob = make("P%d%d" % piece, fan[used], [[new[v] for v in faces[i]] for i in mine], OF_PIECE[piece], full[used],
                  [uvs[k] for i in mine for k in range(loop_at[i], loop_at[i + 1])])
        edit(ob, lambda bm: bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-4))
        parts[OF_PIECE[piece]] = ob
    for what in (SKIN, CLOTH, LEGS, SHOE):
        # keep his right half (x < 0), the good arm
        apply(parts[what], "MIRROR", use_axis=(True, False, False), use_bisect_axis=(True, False, False), use_bisect_flip_axis=(True, False, False),
              use_clip=True, merge_threshold=0.002, use_mirror_vertex_groups=True)
        p = places(parts[what])
        assert abs(p[:, 0].min() + p[:, 0].max()) < 0.01, "not symmetrical"

    cloth = parts[CLOTH]
    edit(cloth, lambda bm: [bmesh.ops.smooth_vert(bm, verts=[v for v in bm.verts if not v.is_boundary], factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True) for _ in range(5)])
    for what in (SKIN, CLOTH):
        edit(parts[what], lambda bm: bmesh.ops.join_triangles(bm, faces=bm.faces, angle_face_threshold=0.7, angle_shape_threshold=0.9))
    # The body only where it can be seen, with a few centimetres into the collar and the sleeves.
    drop_faces(parts[SKIN], lambda c: not (abs(c.x) > 0.345 or (c.z > 1.40 and abs(c.x) < 0.20)))
    return parts


def under_cloth(skin, cloth):
    """What lies under the shirt goes in a little, so it stays there when he moves."""
    tree = BVHTree.FromPolygons([v.co for v in cloth.data.vertices], [list(f.vertices) for f in cloth.data.polygons])
    p, n = places(skin), normals(skin)
    for i in range(len(p)):
        if tree.ray_cast(Vector(p[i]) - Vector(n[i]) * 0.02, Vector(n[i]), 0.08)[0] is not None:
            p[i] -= n[i] * 0.014
    p[:, 2] -= 0.026 * ease(np.abs(p[:, 0]), 0.075, 0.115) * (np.abs(p[:, 0]) < 0.3)     # the shoulders beside the collar
    put(skin, p)


def shape(p, who, head_only=False):
    """The proportions of one person."""
    p = p.copy()
    woman = who.get("woman", False)
    x, y, z = p[:, 0].copy(), p[:, 1].copy(), p[:, 2].copy()
    side = np.abs(x)
    # head and face
    chin = ease(-y, 0.02, 0.07)                          # the chin hangs lower than the nape
    h = ease(z, 1.545 - 0.050 * chin, 1.60 - 0.070 * chin) * (side < 0.2)
    big = (1.13 if woman else 1.14) * who.get("head", 1.0)
    jaw = (1 - ease(z, 1.56, 1.65)) * h
    front = ease(-y, 0.02, 0.09)
    nose = np.exp(-(x / 0.017) ** 2) * ease(-y, 0.104, 0.118) * ease(z, 1.598, 1.612) * (1 - ease(z, 1.655, 1.68)) * h
    y += nose * 0.024 * (1.0 - who.get("nose", 1.0) * 0.72)
    z += nose * 0.004 * (1.0 - who.get("nose", 1.0))
    x *= 1 + h * (1.16 * who.get("wide", 1.0) - 1) * (1 - 0.25 * front * h)
    x *= 1 + jaw * (who.get("jaw", 1.0) - 1)
    z += jaw * front * (0.012 if woman else 0.004)
    x, y, z = x * (1 + h * (big - 1)), 0.0 + y * (1 + h * (big - 1)) + h * 0.004, z + h * (z - 1.585) * (big - 1)
    if not head_only:
        body = 1 - ease(z, 1.50, 1.545)
        arm = ease(side, 0.20, 0.31) * body
        neck = ease(z, 1.45, 1.49) * (1 - ease(z, 1.56, 1.62)) * (side < 0.12)
        slim = 0.84 if woman else 1.0
        x *= 1 + neck * (0.86 * slim - 1) * 0.9
        if woman:                                        # narrower shoulders; the elbows and hands stay where the motions want them
            x -= np.sign(x) * 0.022 * ease(side, 0.10, 0.17) * (1 - ease(side, 0.30, 0.55)) * ease(z, 1.30, 1.40) * body
        # arms, about their bone; the hands stay
        thick = (0.70 if woman else 0.84) * who.get("arm", 1.0)
        thick = 1 + (thick - 1) * arm * (1 - 0.75 * ease(side, 0.66, 0.74))
        y, z = np.where(arm > 0, ARM_Y + (y - ARM_Y) * thick, y), np.where(arm > 0, ARM_Z + (z - ARM_Z) * thick, z)
        # trunk: no wings under the arms, a waist or a belly
        trunk = (1 - arm) * (1 - ease(z, 1.36, 1.44)) * ease(z, 0.90, 0.98)
        chest = who.get("chest", 1.0) * (0.60 if woman else 0.68)
        wide = np.interp(z, [0.95, 1.05, 1.13, 1.22, 1.33], [1.0, 0.98, 0.86, chest * 1.04, chest]) if woman else np.interp(z, [0.95, 1.05, 1.13, 1.22, 1.33], [1.0, 1.02, 0.92, chest * 1.10, chest])
        x *= 1 + trunk * (wide - 1)
        y = np.where(trunk > 0, y + trunk * (0.80 if woman else 0.88 - 0.0) * (y - 0.02) - trunk * (y - 0.02), y)
        round_ = np.exp(-((z - 1.09) / 0.095) ** 2) * trunk
        y -= round_ * who.get("belly", 0.0) * ease(-y, -0.02, 0.10)
        x *= 1 + round_ * who.get("belly", 0.0) * 2.6
        if woman:
            for s in (-1, 1):
                y -= 0.034 * np.exp(-((x - s * 0.064) / 0.050) ** 2 - ((z - 1.262) / 0.052) ** 2) * ease(-y, 0.0, 0.07) * (1 - arm)
        # legs, about their bone
        leg = 1 - ease(z, 0.90, 0.98)
        t = 1 + leg * ease(z, 0.10, 0.16) * ((0.94 if woman else 0.98) * who.get("leg", 1.0) - 1)
        cx = np.sign(x) * 0.082
        x, y = np.where(leg > 0, cx + (x - cx) * t, x), np.where(leg > 0, 0.012 + (y - 0.012) * t, y)
        hips = np.exp(-((z - 0.93) / 0.075) ** 2)
        x *= 1 + hips * (0.10 if woman else 0.0) + hips * who.get("belly", 0.0) * 0.8
    return np.stack([x, y, z], 1)


# ---- parts made for one person -----------------------------------------------------------------------------------------
def solid(rows, close=False):
    """Faces of a grid of points, rows of equal length; close: each row is a ring."""
    r, c = len(rows), len(rows[0])
    faces = [[i * c + j, i * c + (j + 1) % c, (i + 1) * c + (j + 1) % c, (i + 1) * c + j] for i in range(r - 1) for j in range(c if close else c - 1)]
    return np.concatenate(rows), faces


FALLS, BEARD, STUBBLE, PLAIN = 2, 3, 4, 5                # the picture has no room for new hair: U beyond it says how to draw it


def strands(faces, columns, rows, kind):
    """UVs for hair on a grid: U round the head, V along the strand."""
    out = []
    for f in faces:
        js = [v % columns for v in f]
        wraps = max(js) == columns - 1 and min(js) == 0 and len(f) == 4
        out += [(kind + 0.999 * (columns if wraps and j == 0 else j) / columns, min((v // columns) / rows, 1.0)) for v, j in zip(f, js)]
    return out


def on_bone(count, *shares):
    w = np.zeros((count, len(BONES)))
    for bone, share in shares:
        w[:, B[bone]] = share
    return w


def eyes():
    out = []
    for s in (-1, 1):
        mid = np.array([s * 0.0295, -0.0795, 1.6700])
        look = np.array([s * 0.04, -1.0, 0.0]) / math.hypot(0.04, 1.0)
        right = np.cross(look, [0, 0, 1])
        right /= np.linalg.norm(right)
        up = np.cross(right, look)
        rings, r = [], 0.0190
        for a in (0.0, 0.16, 0.42, 0.75, 1.15, 1.55):
            rings.append(np.array([mid + r * (math.cos(a) * look + math.sin(a) * (math.cos(t) * right + math.sin(t) * up)) for t in np.linspace(0, 2 * math.pi, 14, endpoint=False)]))
        p, f = solid(rings, True)
        what = np.repeat([PUPIL, PUPIL, IRIS, WHITE, WHITE], 14)
        what[14:28] = IRIS
        out.append(make("Eye", p, f, what, on_bone(len(p), ("Head", 1))))
        for low, high in ((17, 80), (-24, -75)):          # the lids
            grid = [np.array([mid + (r + (0.0011 if i == 0 else 0.0008)) * (math.cos(math.radians(e)) * (math.cos(t) * look + math.sin(t) * right) + math.sin(math.radians(e)) * up)
                              for t in np.radians(np.linspace(-78, 78, 11))]) for i, e in enumerate(np.linspace(low, high, 4))]
            grid.insert(0, grid[0] - look * 0.002)
            p, f = solid(grid)
            out.append(make("Lid", p, f if low < 0 else [q[::-1] for q in f], SKIN, on_bone(len(p), ("Head", 1)), [(0.10, 0.80)] * (4 * len(f))))
    return out


class Head:
    """The head of the base as a surface, to lay hair, brows and hats on."""

    def __init__(self, skin):
        self.tree = BVHTree.FromPolygons([v.co for v in skin.data.vertices], [list(f.vertices) for f in skin.data.polygons if all(skin.data.vertices[v].co.z > 1.53 for v in f.vertices)])
        self.mid = np.array([0.0, -0.02, 1.665])

    def out(self, way):
        """The surface seen from the middle of the head, that way."""
        way = np.asarray(way, dtype=float)
        way = way / np.linalg.norm(way)
        hit = self.tree.ray_cast(Vector(self.mid + way * 0.4), Vector(-way), 0.45)[0]
        return np.array(hit) if hit is not None else self.mid + way * 0.075

    def shell(self, edge, lift, name, what, turns=30, rows=9, lumps=0.0, seed=3, uv=False):
        """A cap over the skull. edge(angle): how low (degrees above the horizon) it comes, angle 0 in front; lift(angle, k): how far off
        the skin (m), k 0 at the top and 1 at the edge. It closes onto the skin."""
        rng = np.random.default_rng(seed)
        bump = rng.uniform(-1, 1, (rows + 2, turns))
        grid = []
        for i in range(rows + 1):
            k, ring = i / rows, []
            for j in range(turns):
                a = 2 * math.pi * j / turns
                e = math.radians(89.0 + (edge(a) - 89.0) * k)
                way = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
                ring.append(self.out(way) + way * (lift(a, k) + lumps * bump[i, j] * (1 if i else 0)))
            grid.append(np.array(ring))
        inner = []
        for j in range(turns):
            a = 2 * math.pi * j / turns
            e = math.radians(edge(a) + 2)
            way = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
            inner.append(self.out(way) - way * 0.006)
        p, f = solid(grid + [np.array(inner)], True)
        f.append(list(range(turns))[::-1])
        f = [q[::-1] for q in f]
        return make(name, p, f, what, on_bone(len(p), ("Head", 1)), strands(f, turns, rows, FALLS))


def hairline(a, low_back=-38.0, front=41.0, side=8.0):
    """Degrees above the middle of the head: forehead, temples and sideburns, nape."""
    a = abs((a + math.pi) % (2 * math.pi) - math.pi)
    d = math.degrees(a)
    line = float(np.interp(d, [0, 28, 48, 66, 78, 92, 104, 125, 180], [front, front + 1, front - 8, side, -6, 4, 0, -26, low_back]))
    return line + 1.6 * math.sin(d * 0.21 + 1.0) + 1.0 * math.sin(d * 0.47)


def brows(head, woman):
    out = []
    for s in (-1, 1):
        rows = []
        for k in np.linspace(0, 1, 6):
            x = s * (0.011 + 0.040 * k)
            z = 1.6905 + 0.0060 * math.sin(k * 2.4) - 0.004 * k * k
            half = (0.0030 if woman else 0.0046) * (1 - 0.65 * k ** 2)
            hits = [head.tree.ray_cast(Vector((x, -0.4, z + d)), Vector((0, 1, 0)), 0.5)[0] for d in (-half, 0, half)]
            if any(h is None for h in hits):
                continue
            low, mid, high = (np.array(h) for h in hits)
            rows.append(np.array([low + [0, 0.002, 0], low + [0, -0.0022, 0], mid + [0, -0.0042, 0], high + [0, -0.0022, 0], high + [0, 0.002, 0]]))
        p, f = solid(rows)
        out.append(make("Brow", p, f if s > 0 else [q[::-1] for q in f], LOCKS, on_bone(len(p), ("Head", 1))))
    return out


def lips(skin):
    """The mouth is only a line in the picture on his face: colour the points around it."""
    p = places(skin)
    for f in skin.data.polygons:
        c = p[list(f.vertices)].mean(0)
        if f.material_index == SKIN and abs(c[0]) < 0.021 and 1.5795 < c[2] < 1.5975 and c[1] < -0.09:
            f.material_index = LIPS


def beard(head, full):
    """From ear to ear under the mouth, and a moustache."""
    rows = []
    turns = np.radians(np.linspace(-96, 96, 25))
    for i, k in enumerate(np.linspace(0, 1, 8)):
        ring = []
        for a in turns:
            d = abs(math.degrees(a))
            top = float(np.interp(d, [0, 9, 14, 20, 34, 60, 80, 96], [-44, -44, -42, -34, -33, -22, -6, 6]))
            low = float(np.interp(d, [0, 30, 60, 96], [-63, -61, -50, -26]))
            e = math.radians(top + (low - top) * k)
            way = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
            thick = 0.0008 + math.sin(math.pi * min(1, 0.12 + k * 0.9)) * (0.011 if full else 0.0016) * (1 - (d / 100) ** 4)
            ring.append(head.out(way) + way * (thick if 0 < i < 7 else -0.002))
        rows.append(np.array(ring))
    p, f = solid(rows)
    f = [q[::-1] for q in f]
    out = [make("Beard", p, f, LOCKS, on_bone(len(p), ("Head", 1)), strands(f, len(turns), 7, BEARD if full else STUBBLE))]
    rows = []
    for x in np.linspace(-0.027, 0.027, 9):
        z = 1.6015 - 0.006 * (abs(x) / 0.027) ** 1.6
        half, ring = 0.0050 * (1 - 0.5 * (abs(x) / 0.027) ** 2), []
        for d, lift in ((-1, 0.002), (-0.9, -0.002), (0, -0.0062 if full else -0.0022), (0.9, -0.002), (1, 0.002)):
            hit = head.tree.ray_cast(Vector((x, -0.4, z + half * d)), Vector((0, 1, 0)), 0.5)[0]
            ring.append(np.array(hit if hit is not None else (x, -0.1, z)) + [0, lift, 0])
        rows.append(np.array(ring))
    p, f = solid(rows)
    out.append(make("Moustache", p, f, LOCKS, on_bone(len(p), ("Head", 1)), [((PLAIN if full else STUBBLE) + 0.5, 0.5)] * (4 * len(f))))
    return out


def hang(head, start, length, spread, rows=8, turns=19, thick=0.018):
    """Long hair from the sides and the back of the head down to the shoulders, in front of nothing and behind the ears."""
    angles = np.radians(np.linspace(start, 360 - start, turns))
    outer, inner = [], []
    for i in range(rows + 1):
        k = i / rows
        root = ease(k, 0.0, 0.22)
        a_ring, b_ring = [], []
        for j, a in enumerate(angles):
            e = math.radians(30 - 30 * min(k * 2.2, 1))
            way = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
            at = head.out(way) if k < 0.45 else head.out(np.array([way[0], way[1], 0.0]))
            flat = np.array([way[0], way[1], 0]) / max(math.hypot(way[0], way[1]), 1e-6)
            z = 1.715 - length * k
            r = math.hypot(at[0], at[1] + 0.02) if k < 0.45 else math.hypot(*(head.out(flat)[:2] - head.mid[:2]))
            r = max(r, 0.074) + thick * root * (0.35 + 0.65 * math.sin(math.pi * min(0.15 + k * 0.75, 1))) + spread * k * k + 0.0035 * math.sin(j * 2.1 + 3 * k)
            tip = 0.012 * math.cos(j * 1.7) * k * k
            p = np.array([0, -0.02, 0]) + flat * r + np.array([0, 0, z + tip])
            a_ring.append(p)
            b_ring.append(p - flat * thick * (0.75 if i < rows else 0.4))
        outer.append(np.array(a_ring)), inner.append(np.array(b_ring))
    rows_ = outer + inner[::-1]
    p, f = solid(rows_)
    z = p[:, 2]
    w = on_bone(len(p), ("Head", 1))
    low = 1 - ease(z, 1.47, 1.60)
    w[:, B["Head"]] = 1 - 0.75 * low
    w[:, B["Neck"]] = 0.35 * low
    w[:, B["Spine2"]] = 0.40 * low
    return make("Hang", p, f, LOCKS, w, [(u, 0.75 * v) for u, v in strands(f, turns, len(rows_) - 1, FALLS)])


def ball(mid, size, what, bone, squeeze=(1, 1, 1), turns=12, rows=7, lumps=0.0):
    rng = np.random.default_rng(5)
    rings = []
    for i in range(rows + 1):
        e = math.pi * i / rows
        rings.append(np.array([np.array(mid) + size * (1 + lumps * rng.uniform(-1, 1)) * np.array(squeeze) * [math.sin(e) * math.cos(t), math.sin(e) * math.sin(t), math.cos(e)] for t in np.linspace(0, 2 * math.pi, turns, endpoint=False)]))
    p, f = solid(rings, True)
    return make("Ball", p, [q[::-1] for q in f], what, on_bone(len(p), (bone, 1)))


def visor():
    rows = []
    for depth, drop in ((0.0, 0.004), (0.4, 0.004), (0.8, -0.002), (1.0, -0.008)):
        ring = []
        for a in np.radians(np.linspace(-50, 50, 13)):
            r = 0.088 + depth * 0.066 * math.cos(a * 1.35) ** 0.7
            ring.append([math.sin(a) * r * 0.92, -0.018 - math.cos(a) * r * 1.10, 1.716 + drop - 0.012 * (math.sin(a) ** 2) * 1.2])
        rows.append(np.array(ring))
    under = [r - [0, 0, 0.005] for r in rows[::-1]]
    p, f = solid(rows + under)
    return make("Visor", p, [q[::-1] for q in f], CAP, on_bone(len(p), ("Head", 1)))


def hair(head, skin, parts, style):
    puff = lambda top, edge: (lambda a, k: top + (edge - top) * k ** 2)
    if style == "quiff":
        return [copy(parts[LOCKS], "Hair")]
    if style == "bald":
        return []
    if style == "crop":
        return [head.shell(hairline, lambda a, k: 0.012 + 0.010 * max(0, math.cos(a)) * (1 - k) * k * 3 - 0.0115 * k ** 4, "Hair", LOCKS, lumps=0.0010)]
    if style == "curly":
        return [head.shell(hairline, puff(0.040, 0.012), "Hair", LOCKS, turns=36, rows=11, lumps=0.0062)]
    if style in ("cap", "capwoman", "beanie"):
        under = head.shell(hairline, lambda a, k: 0.0045 - 0.003 * k, "Hair", LOCKS)
        flat = lambda a: float(np.interp(abs(math.degrees((a + math.pi) % (2 * math.pi) - math.pi)), [0, 60, 100, 180], [31, 26, 18, 4] if style != "beanie" else [27, 20, 12, 0]))
        if style == "beanie":
            hat = head.shell(flat, lambda a, k: 0.026 - 0.013 * k + (0.006 if k > 0.72 else 0), "Hat", CAP, rows=11)
            return [under, hat, ball((0, 0.0, 1.806), 0.026, SCARF, "Head", lumps=0.10)]
        hat = head.shell(flat, lambda a, k: 0.020 - 0.010 * k ** 2, "Hat", CAP)
        out = [under, hat, visor()]
        if style == "capwoman":
            out.append(hang(head, 98, 0.24, 0.020))
        return out
    if style == "long":
        return [head.shell(lambda a: hairline(a, -10, 44, 12), puff(0.020, 0.006), "Hair", LOCKS, lumps=0.0012), hang(head, 74, 0.31, 0.030)]
    if style == "bob":
        return [head.shell(lambda a: hairline(a, -10, 30, 12), puff(0.022, 0.008), "Hair", LOCKS, lumps=0.0012), hang(head, 66, 0.185, 0.016, thick=0.022)]
    if style == "tail":
        rows = []
        for i, k in enumerate(np.linspace(0, 1, 9)):
            mid = np.array([0, 0.088 + 0.062 * math.sin(k * 2.0), 1.725 - 0.21 * k + 0.02 * math.sin(k * 3)])
            r = 0.0045 + 0.024 * math.sin(math.pi * min(1, 0.10 + 0.86 * k)) ** 0.8
            rows.append(np.array([mid + r * np.array([math.cos(t), math.sin(t) * 0.8, 0.25 * math.sin(t)]) for t in np.linspace(0, 2 * math.pi, 10, endpoint=False)]))
        p, f = solid(rows, True)
        f = [q[::-1] for q in f]
        tail = make("Tail", p, f, LOCKS, on_bone(len(p), ("Head", 1)), [(u, 0.75 * v) for u, v in strands(f, 10, 8, FALLS)])
        return [head.shell(lambda a: hairline(a, -34, 40, 10), puff(0.011, 0.004), "Hair", LOCKS, lumps=0.0008), tail]
    raise ValueError(style)


def long_sleeves(skin, cloth):
    """A jumper: the arm inside, a little wider, down to the wrist. The hem of the shirt goes under it."""
    ob = copy(skin, "Sleeves")
    drop_faces(ob, lambda c: not 0.345 < abs(c.x) < 0.700)
    p, n = places(ob), normals(ob)
    k = np.abs(p[:, 0])
    fold = 0.0016 * np.sin(k * 95 + p[:, 2] * 40)
    put(ob, p + n * (0.0135 - 0.003 * ease(k, 0.5, 0.68) + fold)[:, None])
    recolour(ob, CLOTH)
    q = places(cloth)
    s = ease(np.abs(q[:, 0]), 0.33, 0.40)
    q[:, 1:] = q[:, 1:] + (np.array([ARM_Y, ARM_Z]) - q[:, 1:]) * (0.22 * s)[:, None]
    put(cloth, q)
    drop_faces(skin, lambda c: 0.30 < abs(c.x) < 0.675)
    return ob


def scarf(cloth):
    """Round the neck, with two ends down the chest."""
    tree = BVHTree.FromPolygons([v.co for v in cloth.data.vertices], [list(f.vertices) for f in cloth.data.polygons])
    rows, uv = [], []
    for a in np.linspace(0, 2 * math.pi, 25):
        mid = np.array([math.sin(a) * 0.092, 0.040 - math.cos(a) * 0.098, 1.497 - 0.030 * math.cos(a)])
        way = np.array([math.sin(a), -math.cos(a), 0.0])
        rows.append(np.array([mid + way * 0.020 * math.cos(t) + np.array([0, 0, 0.034]) * math.sin(t) for t in np.linspace(0, 2 * math.pi, 9)]))
        uv.append([(a / (2 * math.pi) * 0.9, 0.5)] * 9)
    p, f = solid(rows)
    flat = np.concatenate(uv)
    ring = make("Scarf", p, f, SCARF, on_bone(len(p), ("Spine2", 0.6), ("Neck", 0.4)), [flat[v] for q in f for v in q])
    out = [ring]
    for s, length in ((-1, 0.30), (1, 0.24)):
        rows, uv = [], []
        for k in np.linspace(0, 1, 9):
            z, x = 1.455 - length * k, s * (0.034 + 0.020 * k)
            row, back = [], []
            for d in np.linspace(-0.034, 0.034, 4):
                hit = tree.ray_cast(Vector((x + d, -0.6, z)), Vector((0, 1, 0)), 0.8)[0]
                y = hit.y if hit is not None else -0.11
                row.append([x + d, y - 0.016, z]), back.append([x + d, y - 0.004, z])
            rows.append(np.array(row + back[::-1] + row[:1]))
            uv.append([(k * 0.33 + 0.1, 0.5)] * 9)
        p, f = solid(rows)
        flat = np.concatenate(uv)
        w = on_bone(len(p), ("Spine2", 1))
        low = 1 - ease(p[:, 2], 1.20, 1.36)
        w[:, B["Spine2"]], w[:, B["Spine1"]] = 1 - low, low
        out.append(make("ScarfEnd", p, f, SCARF, w, [flat[v] for q in f for v in q]))
    return out


def cloth_uv(ob):
    """A shirt is coloured by where a point is on it: u = 0.5 + x / 2, v = z / 2."""
    p, uv = places(ob), ob.data.uv_layers[0].data
    for poly in ob.data.polygons:
        if poly.material_index == CLOTH:
            for k in poly.loop_indices:
                v = p[ob.data.loops[k].vertex_index]
                uv[k].uv = (0.5 + v[0] / 2, v[2] / 2)


def person(parts, who):
    """One person, whole, as one object."""
    skin, cloth, legs, shoe, belt = (copy(parts[k], who["name"] + str(k)) for k in (SKIN, CLOTH, LEGS, SHOE, LEATHER))
    under_cloth(skin, cloth)
    for ob in (skin, cloth):
        apply(ob, "SUBSURF", levels=1, render_levels=1, subdivision_type="CATMULL_CLARK", boundary_smooth="PRESERVE_CORNERS")
    lips(skin)
    head = Head(skin)
    # what sits on the head is made on the plain head, and takes its shape along with it
    top = eyes() + brows(head, who.get("woman", False)) + hair(head, skin, parts, who["hair"])
    if who.get("beard"):
        top += beard(head, who["beard"] == "full")
    for ob in [skin, cloth, legs, belt] + top:
        put(ob, shape(places(ob), who, ob in top and ob.name.startswith("Hang") is False))
    cloth_uv(cloth)
    more = []
    if who.get("sleeve"):
        more.append(long_sleeves(skin, cloth))
        cloth_uv(more[0])
    if who.get("scarf"):
        more += scarf(cloth)
    ob = join([skin, cloth, legs, shoe, belt] + top + more, who["name"])
    for p in ob.data.polygons:
        p.use_smooth = True
    return ob


def shade(ob, rays=28, reach=0.16, seed=1):
    """How open each point is (0..1): the dark under a chin, in a sleeve, between the legs."""
    rng = np.random.default_rng(seed)
    way = rng.normal(size=(rays, 3))
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    p, n = places(ob), normals(ob)
    tree = BVHTree.FromPolygons(p.tolist(), [list(f.vertices) for f in ob.data.polygons])
    out = np.ones(len(p))
    for i in range(len(p)):
        lit = total = 0.0
        for d in way:
            c = d @ n[i]
            if c <= 0.05:
                continue
            total += c
            hit = tree.ray_cast(Vector(p[i] + n[i] * 0.003), Vector(d), reach)
            lit += c * (1.0 if hit[0] is None else (hit[3] / reach) ** 0.7 * 0.8)
        out[i] = lit / max(total, 1e-6)
    return out


def seat():
    """A moulded stadium seat: pan and back in one shell with a rolled edge, on a bracket that stands on the step. Origin on the step,
    under the middle of the pan; it faces -Y like the fans."""
    line = [(-0.205, 0.405), (-0.215, 0.428), (-0.190, 0.442), (-0.10, 0.432), (0.02, 0.420), (0.11, 0.424), (0.165, 0.452), (0.192, 0.52), (0.212, 0.62), (0.228, 0.735), (0.236, 0.775), (0.250, 0.770)]
    rows = []
    for i, (y, z) in enumerate(line):
        back = ease(i, 5, 8)
        half = 0.225 - 0.030 * float(ease(i, 8, 11)) - (0.02 if i == 0 else 0)
        row = []
        for u in np.linspace(-1, 1, 11):
            curl = abs(u) ** 4
            row.append([u * half, y - curl * 0.050 * back, z + curl * 0.026 * (1 - back) - curl * (0.05 * float(ease(i, 9, 11)))])
        rows.append(np.array(row))
    n = 0.012
    under = [r + ([0, 0, -n] if i < 5 else [0, n, -n * 0.4]) for i, r in enumerate(rows)][::-1]
    ring = [np.concatenate([a, b[::-1]]) for a, b in zip(rows, under[::-1])]
    p, f = solid(ring, True)
    parts = [make("Seat", p, f, CLOTH, on_bone(len(p), ("Hips", 1)))]
    for lo, hi in (((-0.030, -0.12, 0.385), (0.030, 0.17, 0.412)), ((-0.026, 0.06, 0.0), (0.026, 0.115, 0.39)), ((-0.075, 0.02, 0.0), (0.075, 0.155, 0.012))):
        c = np.array([[(lo, hi)[(k >> a) & 1][a] for a in range(3)] for k in range(8)])
        parts.append(make("Leg", c, [[0, 2, 3, 1], [4, 5, 7, 6], [0, 1, 5, 4], [2, 6, 7, 3], [0, 4, 6, 2], [1, 3, 7, 5]], SHOE, on_bone(8, ("Hips", 1))))
    ob = join(parts, "Seat")
    edit(ob, lambda bm: bmesh.ops.recalc_face_normals(bm, faces=bm.faces))
    for q in ob.data.polygons:
        q.use_smooth = q.material_index == CLOTH
    return ob


SMALL = (IRIS, PUPIL)                                    # too small to see from afar


def drop_kinds(ob, kinds):
    edit(ob, lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index in kinds], context="FACES"))


def drop_crumbs(ob, size):
    """Laces, belt loops and buttons: loose parts smaller than size (m)."""
    def work(bm):
        seen, gone = set(), []
        for v in bm.verts:
            if v in seen:
                continue
            part, todo = [], [v]
            seen.add(v)
            while todo:
                u = todo.pop()
                part.append(u)
                for e in u.link_edges:
                    w = e.other_vert(u)
                    if w not in seen:
                        seen.add(w), todo.append(w)
            p = np.array([u.co for u in part])
            if np.ptp(p, axis=0).max() < size:
                gone += part
        bmesh.ops.delete(bm, geom=gone, context="VERTS")
    edit(ob, work)
