"""Build the walk, run and sprint loops of both teams, and their celebrations, from the Mixamo motion capture, which loops cleanly and runs straight.

The capture is read off the Duck's retargeted clips as joint rotations away from the reference pose, and those go onto either body: the
engine's own retarget makes the short-legged Cat stoop. Then:
  - the forward gaits are averaged with their own mirror image half a cycle later, so no body leans or lifts one leg more than the other;
  - each foot keeps the captured path, and only the time and length of its contact change, so it moves back at exactly the ground speed;
  - the leg is solved to reach it. When it is too short the heel lifts first, then the hips come down.
All loops start at left mid-stance, so the blend space mixes them in step.

Needs numpy; Blender's own Python has it, no Blender scene is used:
  "C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" Tools/loco_loops.py [name filter ...]
"loco_loops.py slide" makes only the slide tackles and the flinch when a ball hits him; bring those in with LOCO=slide.
Before: ue_loco_clips.py with LOCO=dump. After: ue_loco_clips.py with LOCO=import. A filter only prints, it writes nothing.
Units: mesh units inside, game cm and cm/s in the tables (the Cat is shown at 2.2x). Mesh space: +Y forward, -X the character's right.
"""
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Saved", "Loco")
SCALE = {"Cat": 2.2, "Duck": 1.0}  # Root component scale in the player Blueprints
FPS = 60
X, Y, Z = np.eye(3)

SPEED = {"Walk": 150, "Run": 380, "Sprint": 600}
# secs: two steps. duty: the part of it a foot is down. Both are a person's at the same speed for his size (Froude number).
# jog: how much of the pose comes from the jog, the rest from the fast run. trunk: mean forward lean, deg. lift: times the captured foot height.
# apart: each foot this far out from the captured line, cm. armout: deg.
GAIT = {
    ("Cat", "Walk"): dict(secs=.70, duty=.56, trunk=-1, lift=1., apart=5, armout=8),
    ("Cat", "Run"): dict(secs=.54, duty=.27, trunk=1, jog=.35, lift=1.05, apart=5, armout=8),
    ("Cat", "Sprint"): dict(secs=.47, duty=.20, trunk=4, jog=0., lift=1.15, apart=4, armout=6),
    ("Duck", "Walk"): dict(secs=.90, duty=.58, trunk=3, lift=1., apart=2, armout=0),
    ("Duck", "Run"): dict(secs=.62, duty=.30, trunk=9, jog=.35, lift=1., apart=2, armout=0),
    ("Duck", "Sprint"): dict(secs=.51, duty=.22, trunk=15, jog=0., lift=1.05, apart=1, armout=0),
}
STAND = (268, 48)  # first frame and length of the ready stance in AS_Duck_OffensiveIdle
CHEERS = {  # celebrations: clip and seconds
    "Cat_CheerRun": ("03_AA_Soccer_Player_Celebration_04_Anim", 0, None),
    "Duck_CheerRun": ("03_AA_Soccer_Player_Celebration_04_Anim", 0, None),
    "Cat_CheerArms": ("AS_Duck_Victory", .5, 3.6),  # without the bow before it and the standing about after it
    "Cat_Cheer1": ("AS_Duck_StandCheer", 0, None),
    "Duck_CheerArms": ("AS_Duck_Victory", .5, 3.6),
    "Duck_Cheer1": ("AS_Duck_StandCheer", 0, None),
}
FIT = {"Cat": dict(up=3, apart=5, trunk=6, spread=40, bow=18), "Duck": dict(spread=25, bow=25)}  # see carry
SLIDE = {"Cat": dict(hips=24, fit=dict(apart=3, bow=42, spread=55)), "Duck": dict(hips=22, fit=dict(bow=48, spread=55))}  # hips: this high at least, cm
# Falling, lying and getting up have to belong together: on his front, or on his back. (clip, from s, to s)
FALLS = {"Front": (("Trip", 0., 1.6), ("FallenIdle", 0., 1.5), ("StandUp", 0., 1.667)), "Back": (("ShoulderHitFall", .35, 2.0), ("WrithingInPain", 0., 5.667), ("GetUp", 0., 2.2))}
FLESH = {"pelvis": 16, "spine_03": 18, "spine_05": 18, "upperarm_l": 8, "upperarm_r": 8, "calf_l": 6, "calf_r": 6, "thigh_l": 10, "thigh_r": 10}  # cm from the bone to the grass
HEADS = {"Cat": (((0, 3, 24), 30), ((3, 1, 40), 32)), "Duck": (((0, 2, 30), 30), ((0, 40, 18), 9))}  # balls that hold the head, the hat or the beak: the middle from the head bone when he stands, and the radius, cm
SIDE = ((-90, "L90", "StrafeL"), (90, "R90", "StrafeL"), (180, "B", "JogBack"), (-135, "BL", "JogBackDiag2"), (135, "BR", "JogBackDiag2"))  # right = the left one mirrored
STRETCH = .985  # a leg is never straighter than this


# --- rotations: quaternions xyzw, the last axis ---
def qmul(a, b):
    ax, ay, az, aw = np.moveaxis(np.asarray(a, float), -1, 0)
    bx, by, bz, bw = np.moveaxis(np.asarray(b, float), -1, 0)
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)


def qinv(q):
    return np.asarray(q) * np.array([-1, -1, -1, 1.0])


def qrot(q, v):
    q, v = np.asarray(q, float), np.asarray(v, float)
    t = 2 * np.cross(q[..., :3], v)
    return v + q[..., 3:4] * t + np.cross(q[..., :3], t)


def qnorm(q):
    return q / np.linalg.norm(q, axis=-1, keepdims=True)


def qaxis(axis, deg):
    r = np.radians(np.asarray(deg, float)) / 2
    return np.concatenate([np.sin(r)[..., None] * axis, np.cos(r)[..., None]], -1)


def qbetween(a, b):
    a, b = (v / np.linalg.norm(v, axis=-1, keepdims=True) for v in (a, b))
    return qnorm(np.concatenate([np.cross(a, b), 1 + (a * b).sum(-1, keepdims=True)], -1))


def nlerp(a, b, t):
    return qnorm(a * (1 - t) + b * np.where((a * b).sum(-1, keepdims=True) < 0, -1, 1) * t)


def upright(up, most):
    """The turn that brings each up vector back to within most deg of straight up; a small tip is left alone."""
    up = up / np.linalg.norm(up, axis=1, keepdims=True)
    tip = np.arccos(np.clip(up[:, 2:], -1, 1))
    less = np.radians(most) * np.tanh(tip / np.radians(most))
    return qbetween(up, np.sin(less) / np.maximum(np.sin(tip), 1e-6) * up * [1, 1, 0] + np.cos(less) * Z)


def smooth(x, a=0., b=1.):
    x = np.clip((x - a) / (b - a), 0, 1)
    return x * x * (3 - 2 * x)


def along(w, a):
    return w.reshape((-1,) + (1,) * (a.ndim - 1))


def fk(t, q, par):
    T, Q = np.empty_like(t), np.empty_like(q)
    for i, p in enumerate(par):
        T[:, i] = t[:, i] if p < 0 else T[:, p] + qrot(Q[:, p], t[:, i])
        Q[:, i] = q[:, i] if p < 0 else qmul(Q[:, p], q[:, i])
    return T, Q


class Shot:
    """A dumped clip, facing +Y, with its travel taken out."""

    def __init__(self, name):
        with open("%s/poses/%s.json" % (DATA, name)) as f:
            j = json.load(f)
        self.char, self.bones, n = j["char"], j["bones"], len(j["bones"])  # char: the body the clip was dumped on
        self.k, self.fps, self.last = SCALE[self.char], (j["frames"] - 1) / j["length"], j["frames"] - 1
        self.ix = {b: i for i, b in enumerate(self.bones)}
        self.par = [self.ix.get(p, -1) for p in j["parents"]]
        assert all(p < i for i, p in enumerate(self.par)), "parents must come first"
        a = np.fromfile("%s/poses/%s.bin" % (DATA, name), np.float32).reshape(-1, n, 7).astype(float)
        self.ref_t, self.ref_q = a[0, :, :3], qnorm(a[0, :, 3:])
        self.lt, self.lq = a[1:, :, :3], qnorm(a[1:, :, 3:])
        self.root, self.pel = self.ix["root"], self.ix["pelvis"]
        self.pt = self.lt[:, self.root] + qrot(self.lq[:, self.root], self.lt[:, self.pel])
        self.pq = qmul(self.lq[:, self.root], self.lq[:, self.pel])
        self.wrap = True
        self.vel = (self.pt[-1] - self.pt[0]) / (self.last / self.fps) * np.array([1, 1, 0.])

    def at(self, f):
        """(pelvis position without travel, pelvis rotation, local translations, local rotations) at fractional frames f."""
        f = np.clip(np.mod(f, self.last) if self.wrap else f, 0, self.last)
        i = np.minimum(f.astype(int), self.last - 1)
        lin = lambda a: a[i] * (1 - along(f - i, a)) + a[i + 1] * along(f - i, a)
        rot = lambda a: nlerp(a[i], a[i + 1], along(f - i, a))
        return lin(self.pt) - self.vel * (f / self.fps)[:, None], rot(self.pq), lin(self.lt), rot(self.lq)

    def cycle(self, start, length, n, blend=.45):
        """n + 1 samples of one closed cycle: its last part blends into the end of the cycle before it."""
        p = np.arange(n + 1) / n
        now = self.at(start + p * length)
        if self.wrap:
            return [a.copy() for a in now]
        before, w = self.at(start + p * length - length), smooth(p, 1 - blend, 1.)
        for pt in (now[0], before[0]):  # the shot speeds up and slows down: each cycle on its own steady speed
            pt -= np.outer(p, (pt[-1] - pt[0]) * np.array([1, 1, 0.])) + pt[0] * np.array([1, 1, 0.])
        return [a * (1 - along(w, a)) + b * along(w, a) if a.shape[-1] == 3 else nlerp(a, b, along(w, a)) for a, b in zip(now, before)]


def solve_leg(T, Q, q, ix, par, side, ankle, foot_q):
    """Two-bone IK: writes the local rotations q of one leg so its ankle reaches `ankle` with rotation foot_q. Returns the reached ankle."""
    th, ca, fo = (ix[b + "_" + side] for b in ("thigh", "calf", "foot"))
    hip, knee, old = T[:, th], T[:, ca], T[:, fo]
    l1, l2 = np.linalg.norm(knee - hip, axis=1), np.linalg.norm(old - knee, axis=1)
    d = ankle - hip
    dist = np.linalg.norm(d, axis=1)
    u, dist = d / dist[:, None], np.minimum(dist, (l1 + l2) * .992)
    flat = lambda v: v - u * (v * u).sum(1, keepdims=True)
    pole, ahead = flat(knee - hip), flat(np.broadcast_to(Y, u.shape))
    ahead = ahead / np.linalg.norm(ahead, axis=1, keepdims=True)
    # The knee always bends forward: once the foot has moved, the shot's own knee can lie behind the new hip-to-ankle line.
    pole = pole + ahead * np.maximum(.2 * l1 - (pole * ahead).sum(1), 0)[:, None]
    pole /= np.linalg.norm(pole, axis=1, keepdims=True)
    c = np.clip((l1 ** 2 + dist ** 2 - l2 ** 2) / (2 * l1 * dist), -1, 1)
    new_knee, reached = hip + u * (l1 * c)[:, None] + pole * (l1 * np.sqrt(1 - c ** 2))[:, None], hip + u * dist[:, None]
    r1 = qbetween(knee - hip, new_knee - hip)
    q1 = qmul(r1, Q[:, th])
    r2 = qbetween(qrot(r1, old - knee), reached - new_knee)
    q2 = qmul(r2, qmul(r1, Q[:, ca]))
    q[:, th], q[:, ca], q[:, fo] = qmul(qinv(Q[:, par[th]]), q1), qmul(qinv(q1), q2), qmul(qinv(q2), foot_q)
    return reached


def face_ahead(shot, lt, lq, keep):
    """The shots look at the ball or at another player, once every cycle: a loop would shake its head. Keeps only this part of the look aside."""
    ix, par = shot.ix, shot.par
    Q, ref_Q = fk(lt, lq, par)[1], fk(shot.ref_t[None], shot.ref_q[None], par)[1][0]
    neck, head = ix["neck_01"], ix["head"]
    v = qrot(Q[:, head], qrot(qinv(ref_Q[head]), Y))
    aside = np.degrees(np.arctan2(-v[:, 0], v[:, 1]))
    half, full = qaxis(Z, -aside * (1 - keep) / 2), qaxis(Z, -aside * (1 - keep))
    lq[:, neck] = qmul(qinv(Q[:, par[neck]]), qmul(half, Q[:, neck]))
    lq[:, head] = qmul(qinv(qmul(half, Q[:, par[head]])), qmul(full, Q[:, head]))


class Capture:
    """One cycle of a Mixamo clip off the Duck: per phase, how far every bone is turned from the reference pose, and where the hips and feet are."""

    def __init__(self, clip, head, n):
        s = Shot("AS_Duck_" + clip)
        self.head, self.n, self.secs = head, n, s.last / s.fps
        self.ahead = np.array([-np.sin(np.radians(head)), np.cos(np.radians(head)), 0.])
        p = np.arange(n) / n
        pt, pq, lt, lq = s.at(p * s.last)
        lt[:, s.root], lq[:, s.root], lt[:, s.pel], lq[:, s.pel] = 0, [0, 0, 0, 1], pt, pq
        T, Q = fk(lt, lq, s.par)
        rT, rQ = (a[0] for a in fk(s.ref_t[None], s.ref_q[None], s.par))
        ix, self.bones = s.ix, s.bones
        self.leg = np.linalg.norm(rT[ix["thigh_l"]] - rT[ix["calf_l"]]) + np.linalg.norm(rT[ix["calf_l"]] - rT[ix["foot_l"]])
        self.turn = qmul(Q, qinv(rQ))
        centre = np.array([T[:, s.pel, 0].mean(), T[:, s.pel, 1].mean(), 0.])
        self.hips = T[:, s.pel] - centre - rT[s.pel] * Z
        self.ball = {b: T[:, ix["ball_" + b]] - centre - rT[ix["ball_" + b]] * Z for b in "lr"}
        if head > 0 or head % 180 == 0:
            flip = np.array([-1., 1, 1])
            other = [ix[b[:-1] + {"l": "r", "r": "l"}[b[-1]]] if b[-2:] in ("_l", "_r") else i for i, b in enumerate(s.bones)]
            turn, hips, l, r = self.turn[:, other] * np.array([1., -1, -1, 1]), self.hips * flip, self.ball["r"] * flip, self.ball["l"] * flip
            if head % 180:
                self.turn, self.hips, self.ball = turn, hips, {"l": l, "r": r}
            else:  # straight on or back: the mean of it and its mirror image half a cycle later
                later = lambda a: np.roll(a, n // 2, 0)
                self.turn, self.hips, l = nlerp(self.turn, later(turn), .5), (self.hips + later(hips)) / 2, (self.ball["l"] + later(l)) / 2
                self.ball = {"l": l, "r": later(l) * flip}
        self.contact = {b: self.find_contact(self.ball[b], np.linalg.norm(s.vel) * self.secs) for b in "lr"}
        # The feet land as far ahead of the hips as they leave behind them, on average.
        mid = np.mean([sample(self.ball[b], self.contact[b][0] + np.array([-.5, .5]) * self.contact[b][1]).mean(0) @ self.ahead for b in "lr"])
        if head:
            self.ball = {b: v - mid * self.ahead for b, v in self.ball.items()}
        for b in "lr":  # the capture's floor
            self.ball[b] = self.ball[b] - Z * np.interp(self.contact[b][0] % 1, np.arange(n + 1) / n, np.r_[self.ball[b][:, 2], self.ball[b][:1, 2]])

    def find_contact(self, ball, travel):
        """(phase of its middle, share of the cycle) of the longest stretch in which the foot stands still on the ground."""
        y = ball @ self.ahead
        speed = (np.roll(y, -1) - np.roll(y, 1)) * self.n / 2 + travel  # over the ground, per cycle
        z = ball[:, 2]
        still = (np.abs(speed) < .45 * travel) & (z < z.min() + max(.3 * np.ptp(z), 4.))
        best, run = (0, 0), 0
        for i in range(2 * self.n):
            run = run + 1 if still[i % self.n] else 0
            if self.n > run > best[0]:
                best = run, i
        run, end = best
        assert run > .1 * self.n, "no foot contact found"
        return ((end - run / 2 + .5) / self.n) % 1, run / self.n


def sample(a, p):
    """A cycle of vectors or rotations at phases p."""
    f = np.mod(p, 1) * len(a)
    i = f.astype(int) % len(a)
    b, w = a[(i + 1) % len(a)], along(f - f.astype(int), a[i])
    return a[i] * (1 - w) + b * w if a.shape[-1] == 3 else nlerp(a[i], b, w)


def mix(a, b, w):
    """Two captures of the same direction, in step: the left feet are down together. w = the share of a."""
    for c in (a, b):  # left mid-stance to phase 0
        off = c.contact["l"][0]
        q = np.arange(c.n) / c.n + off
        c.turn, c.hips, c.ball = sample(c.turn, q), sample(c.hips, q), {s: sample(v, q) for s, v in c.ball.items()}
        c.contact = {s: ((m - off) % 1, d) for s, (m, d) in c.contact.items()}
    if w <= 0:
        return b
    if w >= 1:
        return a
    b.turn = nlerp(b.turn, a.turn, w)
    b.hips = b.hips * (1 - w) + a.hips * w
    b.ball = {s: b.ball[s] * (1 - w) + a.ball[s] * w for s in "lr"}
    b.contact = {s: (b.contact[s][0], b.contact[s][1] * (1 - w) + a.contact[s][1] * w) for s in "lr"}
    return b


DRIVEN = ("pelvis", "spine_", "neck_01", "head", "clavicle_", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "hand_", "pinky_", "ring_",
          "thumb_", "middle_", "index_", "thigh_l", "thigh_r", "calf_l", "calf_r", "foot_", "ball_")


def fit_body(body):
    """The limbs hang differently in the two reference poses: per bone, the turn that brings this body's own to the Duck's direction."""
    ix, base = body.ix, Shot("AS_Duck_Walk")
    rT, dT = (fk(s.ref_t[None], s.ref_q[None], s.par)[0][0] for s in (body, base))
    same = np.tile([0., 0, 0, 1], (len(body.bones), 1))
    if body.char != "Duck":
        for s in "lr":
            for bone, tip in (("upperarm_", "lowerarm_"), ("lowerarm_", "hand_"), ("thigh_", "calf_"), ("calf_", "foot_")):
                same[ix[bone + s]] = qbetween(rT[ix[tip + s]] - rT[ix[bone + s]], dT[ix[tip + s]] - dT[ix[bone + s]])
            same[ix["hand_" + s]] = same[ix["lowerarm_" + s]]
            toes, want = ((a[ix["ball_" + s]] - a[ix["foot_" + s]]) * [1, 1, 0] for a in (rT, dT))
            same[ix["foot_" + s]] = same[ix["ball_" + s]] = qbetween(toes, want)
    return same


def carry(char, clip, t0=0., t1=None, up=0., apart=0., trunk=0., spread=0., bow=0.):
    """A clip that is not a loop, from the Duck to another body, seconds t0 to t1: the same turns, the feet where the capture has them for his size.
    up: hips this much higher, cm. trunk: this much less forward lean, deg. spread: a raised arm goes this far out, deg: straight up, it hides
    the face, or the head hides it.
    bow: trunk and head never tip further than this, deg: the fist pump throws a big head and hat over to one side. The clip's travel stays on the root bone."""
    s, body = Shot(clip), Shot("AS_%s_Walk" % char)
    ix, par, k = body.ix, body.par, body.k
    s.wrap = False
    t1 = t1 or s.last / s.fps
    n = int(round((t1 - t0) * FPS / 2)) * 2
    f = np.clip(np.linspace(t0, t1, n + 1) * s.fps, 0, s.last)
    i = np.minimum(f.astype(int), s.last - 1)
    w = f - i
    lt, lq = s.lt[i] * (1 - along(w, s.lt)) + s.lt[i + 1] * along(w, s.lt), nlerp(s.lq[i], s.lq[i + 1], along(w, s.lq))
    root = lt[:, s.root].copy()
    lt[:, s.root] = 0
    T, Q = fk(lt, lq, s.par)
    sT, sQ = (a[0] for a in fk(s.ref_t[None], s.ref_q[None], s.par))
    rT, rQ = (a[0] for a in fk(body.ref_t[None], body.ref_q[None], par))
    leg = lambda a: sum(np.linalg.norm(a[ix[p]] - a[ix[q]]) for p, q in (("thigh_l", "calf_l"), ("calf_l", "foot_l")))
    size, same = leg(rT) / leg(sT), fit_body(body)
    turn = qmul(Q, qinv(sQ))
    ot, oq = np.repeat(body.ref_t[None], n + 1, 0), np.repeat(body.ref_q[None], n + 1, 0)
    R = np.empty((n + 1, len(par), 4))
    for b, p in enumerate(par):
        if body.bones[b].startswith(DRIVEN) and not body.bones[b].endswith(("_out", "_in")):
            R[:, b] = qmul(turn[:, b], qmul(same[b], rQ[b]))
            oq[:, b] = qmul(qinv(R[:, p]), R[:, b])
        else:
            R[:, b] = oq[:, b] if p < 0 else qmul(R[:, p], oq[:, b])
    hips = (T[:, s.pel] - sT[s.pel]) * size + rT[body.pel] + Z * up / k
    ot[:, body.pel] = qrot(qinv(oq[:, body.root]), hips - ot[:, body.root])
    if trunk:
        for bone in ("spine_01", "spine_02", "spine_03", "spine_04"):
            b, Q2 = ix[bone], fk(ot, oq, par)[1]
            oq[:, b] = qmul(qinv(Q2[:, par[b]]), qmul(qaxis(X, trunk / 4), Q2[:, b]))
        b, Q2 = ix["neck_01"], fk(ot, oq, par)[1]
        oq[:, b] = qmul(qinv(Q2[:, par[b]]), qmul(qaxis(X, -trunk), Q2[:, b]))
    if bow:
        T2 = fk(ot, oq, par)[0]
        back = upright(T2[:, ix["neck_01"]] - T2[:, body.pel], bow)
        for bone, share in (("pelvis", .6), ("spine_01", .1), ("spine_02", .1), ("spine_03", .1), ("spine_04", .1)):
            b, Q2 = ix[bone], fk(ot, oq, par)[1]
            part = nlerp(np.broadcast_to([0., 0, 0, 1], back.shape), back, share)
            oq[:, b] = qmul(qinv(Q2[:, par[b]]), qmul(part, Q2[:, b]))
        b, Q2 = ix["head"], fk(ot, oq, par)[1]
        crown = qrot(qmul(Q2[:, b], qinv(rQ[b])), np.broadcast_to(Z, (n + 1, 3)))
        oq[:, b] = qmul(qinv(Q2[:, par[b]]), qmul(upright(crown, bow), Q2[:, b]))
    for side, out in (("l", 1), ("r", -1)) if spread else ():
        b, elbow = ix["upperarm_" + side], ix["lowerarm_" + side]
        T2, Q2 = fk(ot, oq, par)
        arm = T2[:, elbow] - T2[:, b]
        raised = smooth(arm[:, 2] / np.linalg.norm(arm, axis=1), -.2, .8)
        oq[:, b] = qmul(qinv(Q2[:, par[b]]), qmul(qaxis(Y, out * spread * raised), Q2[:, b]))
    for side, out in (("l", 1), ("r", -1)):
        fo, ba, th, ca = (ix[b + "_" + side] for b in ("foot", "ball", "thigh", "calf"))
        ball = (T[:, ba] - sT[ba] * Z) * size + rT[ba] * Z + X * out * apart / k
        ball[:, 2] = np.maximum(ball[:, 2], rT[ba][2])
        T2, Q2 = fk(ot, oq, par)
        ankle_from_ball, foot_q = qrot(qinv(rQ[fo]), rT[fo] - rT[ba]), Q2[:, fo].copy()
        solve_leg(T2, Q2, oq, ix, par, side, ball + qrot(foot_q, ankle_from_ball), foot_q)
    ot[:, body.root] = (root - root[0]) * size
    for j in range(1, n + 1):
        oq[j][(oq[j] * oq[j - 1]).sum(-1) < 0] *= -1
    return dict(t=ot, q=oq)


def slide(char):
    """The captured slide tackle, feet first, with the chest up on the back arm: in the capture he lies right down, and a big head and hat go into the grass."""
    out, body = carry(char, "AS_Duck_SlideTackle", **SLIDE[char]["fit"]), Shot("AS_%s_Walk" % char)
    ix, par, lt, lq, low = body.ix, body.par, out["t"], out["q"], SLIDE[char]["hips"] / body.k
    T, Q = fk(lt, lq, par)
    feet = {s: (T[:, ix["foot_" + s]].copy(), Q[:, ix["foot_" + s]].copy()) for s in "lr"}
    z = T[:, body.pel, 2]
    up = np.logaddexp(0, (low - z) * body.k / 2) * 2 / body.k  # he sits on the grass, not in it
    lt[:, body.pel] += qrot(qinv(Q[:, body.root]), np.outer(up, Z))
    for s in "lr":
        solve_leg(*fk(lt, lq, par), lq, ix, par, s, *feet[s])
    for s in "lr":  # a hand that would go into the ground stands on it
        arm, hand = ix["upperarm_" + s], ix["hand_" + s]
        for _ in range(4):
            T, Q = fk(lt, lq, par)
            reach, tips = T[:, hand] - T[:, arm], [i for i, b in enumerate(body.bones) if b.startswith(("hand_" + s, "middle_03_" + s, "index_03_" + s, "thumb_03_" + s))]
            need = np.maximum(3 / body.k - T[:, tips, 2].min(1), 0)
            length = np.linalg.norm(reach, axis=1)
            flat = reach * [1, 1, 0]
            flat /= np.maximum(np.linalg.norm(flat, axis=1, keepdims=True), 1e-6)
            high = np.clip(reach[:, 2] + need, -length, length)
            want = flat * np.sqrt(np.maximum(length ** 2 - high ** 2, 0))[:, None] + np.outer(high, Z)
            turn = np.where(need[:, None] > 0, qbetween(reach, want), [0., 0, 0, 1])
            lq[:, arm] = qmul(qinv(Q[:, par[arm]]), qmul(turn, Q[:, arm]))
    for j in range(1, len(lq)):
        lq[j][(lq[j] * lq[j - 1]).sum(-1) < 0] *= -1
    return out


def chain(char, way):
    """A fall, the lying loop and the getting up, one body from the first frame to the last: the hips stay over the root, every clip starts in the pose and
    the heading the one before it ends in, and no part of him is in the grass. He turns back to where he looked while he gets up."""
    body = Shot("AS_%s_Walk" % char)
    ix, par, k, pel, root = body.ix, body.par, body.k, body.pel, body.root
    made = [carry(char, "AS_Duck_" + clip, t0, t1) for clip, t0, t1 in FALLS[way]]

    def heading(o, f):
        T = fk(o["t"][[f]], o["q"][[f]], par)[0][0]
        d = T[ix["neck_01"]] - T[pel]
        return np.degrees(np.arctan2(-d[0], d[1]))

    turned = 0.
    for n, o in enumerate(made):
        t, q = o["t"], o["q"]
        frames, p = len(t), np.arange(len(t)) / (len(t) - 1)
        if n:
            turned = (turned + heading(made[0], -1) - heading(o, 0) + 180) % 360 - 180 if n == 1 else (heading(made[1], 0) - heading(o, 0) + 180) % 360 - 180
            T, Q = fk(t, q, par)
            spin = qaxis(Z, turned * (1 - smooth(p, .25, .95) if n == 2 else np.ones(frames)))
            t[:, pel] = qrot(qinv(q[:, root]), qrot(spin, T[:, pel] - t[:, root] * [1, 1, 0]))  # about the root, which stands under him
            q[:, pel] = qmul(qinv(q[:, root]), qmul(spin, Q[:, pel]))
        # The root goes where the hips go, without their shake; what is left of the way between them stays small.
        T = fk(t, q, par)[0]
        path = T[:, pel] * [1, 1, 0]
        w = np.hanning(9) / np.hanning(9).sum()
        soft = np.stack([np.convolve(np.pad(path[:, i], 4, "edge"), w, "valid") for i in range(3)], 1)
        soft -= soft[0]
        t[:, root] = soft
        t[:, pel] = qrot(qinv(q[:, root]), T[:, pel] - soft - path[0])
    fall, lie, up = made
    for o, near, pose in ((fall, smooth(np.arange(len(fall["t"])) / FPS, (len(fall["t"]) - 1) / FPS - .4, (len(fall["t"]) - 1) / FPS), 0),
                          (up, 1 - smooth(np.arange(len(up["t"])) / FPS, 0, .4), 0)):  # into the lying pose, and out of it
        keep = o["t"][:, root].copy()
        o["t"] = o["t"] * (1 - along(near, o["t"])) + lie["t"][[pose]] * along(near, o["t"])
        o["q"] = nlerp(o["q"], np.broadcast_to(lie["q"][[pose]], o["q"].shape), along(near, o["q"]))
        o["t"][:, root] = keep
    rQ = fk(body.ref_t[None], body.ref_q[None], par)[1][0]
    w = np.hanning(9) / np.hanning(9).sum()

    def soften(need):  # never less than it was, and without a corner
        return np.maximum(need, np.convolve(np.pad(np.maximum.reduce([np.roll(np.pad(need, 3, "edge"), i) for i in (-2, -1, 0, 1, 2)])[3:-3], 4, "edge"), w, "valid"))

    def head_low(o):
        T, Q = fk(o["t"], o["q"], par)
        turn = qmul(Q[:, ix["head"]], qinv(rQ[ix["head"]]))
        at = np.stack([T[:, ix["head"]] + qrot(turn, np.array(middle) / k) for middle, _ in HEADS[char]])
        low = np.stack([ball / k - a[:, 2] for a, (_, ball) in zip(at, HEADS[char])])
        worst = low.argmax(0), np.arange(len(T))
        return T, Q, at[worst], np.maximum(low[worst], 0)

    for o in made:
        T, Q = fk(o["t"], o["q"], par)
        need = soften(np.maximum(np.max([r / k - T[:, ix[b], 2] for b, r in FLESH.items() if b in ix], 0), 0))
        o["t"][:, pel] += qrot(qinv(Q[:, root]), np.outer(need, Z))
        bent = np.zeros(len(need))
        for _ in range(6):  # he keeps his head up: the neck bends first, and only what is left lifts the body
            for bone in ("neck_01", "head"):
                T, Q, at, low = head_low(o)
                b = ix[bone]
                arm = at - T[:, b]
                axis = np.cross(arm, Z)
                axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-6)
                deg = np.minimum(np.degrees(low / np.maximum(np.linalg.norm(arm * [1, 1, 0], axis=1), 8 / k)), np.maximum(55 - bent, 0)) / 2
                deg = np.convolve(np.pad(deg, 4, "edge"), w, "valid")
                bent += deg
                half = np.radians(deg)[:, None] / 2
                o["q"][:, b] = qmul(qinv(Q[:, par[b]]), qmul(np.concatenate([axis * np.sin(half), np.cos(half)], 1), Q[:, b]))
        rest = soften(head_low(o)[3])
        o["t"][:, pel] += qrot(qinv(Q[:, root]), np.outer(rest, Z))
        o["lift"], o["bent"] = (need + rest).max() * k, bent.max()
        for s in "lr":  # a hand that would go into the ground lies on it
            arm, hand = ix["upperarm_" + s], ix["hand_" + s]
            tips = [i for i, b in enumerate(body.bones) if b.startswith(("hand_" + s, "middle_03_" + s, "index_03_" + s, "thumb_03_" + s, "lowerarm_" + s))]
            for _ in range(5):
                T, Q = fk(o["t"], o["q"], par)
                reach = T[:, hand] - T[:, arm]
                under = np.maximum(3 / k - T[:, tips, 2].min(1), 0)
                length = np.linalg.norm(reach, axis=1)
                flat = reach * [1, 1, 0]
                flat /= np.maximum(np.linalg.norm(flat, axis=1, keepdims=True), 1e-6)
                high = np.clip(reach[:, 2] + under, -length, length)
                want = flat * np.sqrt(np.maximum(length ** 2 - high ** 2, 0))[:, None] + np.outer(high, Z)
                turn = np.where(under[:, None] > 0, qbetween(reach, want), [0., 0, 0, 1])
                o["q"][:, arm] = qmul(qinv(Q[:, par[arm]]), qmul(turn, Q[:, arm]))
        for j in range(1, len(o["q"])):
            o["q"][j][(o["q"][j] * o["q"][j - 1]).sum(-1) < 0] *= -1
    # The joins, as the game will play them: hips and head in the same place.
    ends = [fk(o["t"], o["q"], par)[0] - o["t"][:, [root]] for o in made]
    for a, b in ((ends[0][-1], ends[1][0]), (ends[1][0], ends[2][0])):
        jump = max(np.linalg.norm(a[ix[n]] - b[ix[n]]) * k for n in ("pelvis", "head", "foot_l", "foot_r"))
        assert jump < 12, (char, way, "the clips do not join", jump)
    return made


def flinch(char):
    """The arms of the captured hit to the chest; ASoccerCharacter::Stagger rocks the trunk. Not for the Cat: arms in front of his chest squeeze the jacket
    until the skin comes through it, so he stumbles with his arms out (Stagger)."""
    out, body = carry(char, "AS_Duck_HitFront", t1=1.3), Shot("AS_%s_Walk" % char)
    for i, bone in enumerate(body.bones):
        if bone.startswith(("spine_", "neck_", "head", "clavicle_")):
            out["q"][:, i] = body.ref_q[i]
    return out


def write(name, made):
    with open("%s/%s.bin" % (DATA, name), "wb") as f:
        for _, _, out in made:
            np.concatenate([out["t"], out["q"]], -1).astype(np.float32).tofile(f)
    with open("%s/%s.json" % (DATA, name), "w") as f:
        json.dump([dict(name=n, char=s.char, bones=s.bones, frames=len(o["t"]) - 1, fps=FPS) for n, s, o in made], f)
    print("wrote %d clips" % len(made))


def build(char, cap, speed, secs, duty, trunk, lift=1., apart=0., armout=0., turn=0., drop=0.):
    """One loop. turn: the hips and legs face this way, deg, + = right, and the chest stays forward. drop: the hips this much lower, cm."""
    body = Shot("AS_%s_Walk" % char)
    k, ix, par, n = body.k, body.ix, body.par, 2 * int(round(secs * FPS / 2))  # even: the engine resamples to 30 fps
    rT, rQ = (a[0] for a in fk(body.ref_t[None], body.ref_q[None], par))
    size = sum(np.linalg.norm(rT[ix[a]] - rT[ix[b]]) for a, b in (("thigh_l", "calf_l"), ("calf_l", "foot_l"))) / cap.leg
    phase = np.arange(n + 1) / n
    same, drive = fit_body(body), [i for i, b in enumerate(body.bones) if b.startswith(DRIVEN) and not b.endswith(("_out", "_in"))]
    face = qaxis(Z, turn)
    legs = {ix[b + s]: s for b in ("thigh_", "calf_", "foot_", "ball_") for s in "lr"}

    def swing_phase(s):
        """This loop's phase -> the capture's phase of foot s, through a longer or shorter contact, without a jerk where it lands and leaves."""
        mid, had = cap.contact[s]
        r = np.mod(phase - mid + .5, 1) - .5  # from mid-stance
        down = np.abs(r) <= duty / 2
        u = np.where(down, 0, (np.mod(r, 1) - duty / 2) / (1 - duty))  # 0 leaves .. 1 lands
        m = np.clip((1 - duty) * had / (duty * (1 - had)), .3, 2.6)
        u = u * (m + u * (3 - 3 * m + u * (2 * m - 2)))
        return down, r, u, np.where(down, mid + r * had / duty, mid + had / 2 + u * (1 - had))

    lt, lq = np.repeat(body.ref_t[None], n + 1, 0), np.repeat(body.ref_q[None], n + 1, 0)
    lt[:, body.root], lq[:, body.root] = 0, body.lq[0, body.root]
    Q, moved = np.empty((n + 1, len(par), 4)), {s: swing_phase(s) for s in "lr"}
    turns = sample(cap.turn, phase)
    of_leg = {s: sample(cap.turn, moved[s][3]) for s in "lr"}
    for i, p in enumerate(par):  # the bones the capture does not drive keep their place on their parent
        if i in drive:
            t = of_leg[legs[i]][:, i] if i in legs else turns[:, i]
            Q[:, i] = qmul(t, qmul(same[i], rQ[i]))
            if turn and (i in legs or i == body.pel):
                Q[:, i] = qmul(face, Q[:, i])
            lq[:, i] = qmul(qinv(Q[:, p]), Q[:, i])
        else:
            Q[:, i] = lq[:, i] if p < 0 else qmul(Q[:, p], lq[:, i])
    hips = sample(cap.hips, phase) * size * [.6, .4, 1]  # the capsule moves steadily: only part of the surge and sway
    if turn:
        hips = qrot(face, hips)
    hips[:, 2] += rT[body.pel][2] - drop / k
    lt[:, body.pel] = qrot(qinv(lq[:, body.root]), hips)

    def turn_bone(bone, axis, deg):  # with everything on it, about a component-space axis
        i, Q = ix[bone], fk(lt, lq, par)[1]
        lq[:, i] = qmul(qinv(Q[:, par[i]]), qmul(qaxis(axis, np.broadcast_to(deg, (n + 1,))), Q[:, i]))

    spine = ("spine_01", "spine_02", "spine_03", "spine_04")
    for _ in range(3):  # upright on average, and leaning forward by trunk
        T = fk(lt, lq, par)[0]
        up = (T[:-1, ix["neck_01"]] - T[:-1, ix["pelvis"]]).mean(0)
        rest = rT[ix["neck_01"]] - rT[ix["pelvis"]]
        fwd = trunk - np.degrees(np.arctan2(up[1], up[2]) - np.arctan2(rest[1], rest[2]))
        side = np.degrees(np.arctan2(up[0], up[2]))
        for bone in spine:
            turn_bone(bone, X, -fwd / 4)
            turn_bone(bone, Y, -side / 4)
    if armout:
        turn_bone("upperarm_l", Y, -armout)
        turn_bone("upperarm_r", Y, armout)
    # The head looks ahead: level, straight, and only a little of the body's motion left in it.
    Q = fk(lt, lq, par)[1]
    level = rQ[ix["head"]]
    want = nlerp(np.broadcast_to(level, Q[:, ix["head"]].shape), Q[:, ix["head"]], .3)
    lq[:, ix["neck_01"]] = qmul(qinv(Q[:, par[ix["neck_01"]]]), nlerp(Q[:, ix["neck_01"]], np.broadcast_to(rQ[ix["neck_01"]], want.shape), .5))
    Q = fk(lt, lq, par)[1]
    lq[:, ix["head"]] = qmul(qinv(Q[:, par[ix["head"]]]), want)

    ahead = qrot(face, cap.ahead) if turn else cap.ahead
    across, step, miss, tilt, down = np.cross(ahead, Z), speed * secs * duty / k, 0., 0., {}
    for s, out in (("l", 1), ("r", -1)):
        fo, ba, th, ca = (ix[b + "_" + s] for b in ("foot", "ball", "thigh", "calf"))
        on, r, u, src = moved[s]
        mid, had = cap.contact[s]
        path = sample(cap.ball[s], src) * size
        leave, land = ((sample(cap.ball[s], np.array([mid + e * had / 2]))[0] * size) @ cap.ahead for e in (1, -1))
        y = path @ cap.ahead
        centre = (leave + land) / 2
        # The capture's swing, stretched to join the two ends of this contact.
        y = np.where(on, centre - r / duty * step, centre + (y - centre) * step / max(land - leave, 1e-3))
        grow = step / max(land - leave, 1e-3)
        over = np.where(on, 0, y - np.clip(y, centre - step / 2, centre + step / 2))
        y = y - over + over / max(grow, 1.)  # past the contact it reaches no further than the capture
        side = path - np.outer(path @ cap.ahead, cap.ahead)
        level = np.where(on, 0, np.maximum(path[:, 2], 0) * lift * np.minimum(1, np.minimum(u, 1 - u) / .08))
        ball = side * [1, 1, 0] + np.outer(y, cap.ahead)
        if turn:
            ball = qrot(face, ball)
        ball = ball + (qrot(face, X) if turn else X) * out * apart / k + Z * (rT[ba][2] + level)[:, None]
        T, Q = fk(lt, lq, par)
        foot_q = Q[:, fo].copy()
        flat = qmul(face, qmul(same[fo], rQ[fo])) if turn else qmul(same[fo], rQ[fo])
        flat_w = np.where(on, np.clip(1 - np.abs(r / duty + .1) / .3, 0, 1), 0)  # the sole is flat through the middle of the contact
        foot_q = nlerp(foot_q, np.broadcast_to(flat, foot_q.shape), smooth(flat_w)[:, None])
        ankle_from_ball = qrot(qinv(rQ[fo]), rT[fo] - rT[ba])
        # Out of reach: lift the heel about the ball of the foot until the leg gets there.
        leg = np.linalg.norm(rT[ca] - rT[th]) + np.linalg.norm(rT[fo] - rT[ca])
        lifts = np.arange(0, 70, 1.)
        far = np.linalg.norm(ball + qrot(qmul(qaxis(across, -lifts)[:, None], foot_q), ankle_from_ball) - T[:, th], axis=-1) > leg * STRETCH
        heel = lifts[np.where(far.all(0), -1, far.argmin(0))]
        heel = np.maximum(heel, np.convolve(np.r_[heel[-4:-1], heel, heel[1:4]], np.array([1, 2, 3, 4, 3, 2, 1.]) / 16, "valid"))
        foot_q = qmul(qaxis(across, -heel), foot_q)
        ankle = ball + qrot(foot_q, ankle_from_ball)
        got = solve_leg(T, Q, lq, ix, par, s, ankle, foot_q)
        # The toes stay on the grass while the heel is up.
        T, Q = fk(lt, lq, par)
        toe_flat = qmul(face, qmul(same[ba], rQ[ba])) if turn else qmul(same[ba], rQ[ba])
        toe = nlerp(Q[:, ba], np.broadcast_to(toe_flat, foot_q.shape), np.where(on, smooth(np.minimum(r / duty + .5, .5 - r / duty) / .12), 0)[:, None])
        lq[:, ba] = qmul(qinv(Q[:, fo]), toe)
        down[s], miss, tilt = on, max(miss, np.linalg.norm(got - ankle, axis=1).max() * k), max(tilt, heel.max())
    start = int(round(cap.contact["l"][0] * n)) % n
    order = np.r_[np.arange(start, n), np.arange(0, start + 1)]
    lt, lq = lt[order], lq[order]
    for i in range(1, n + 1):
        lq[i][(lq[i] * lq[i - 1]).sum(-1) < 0] *= -1
    lt[-1], lq[-1] = lt[0], lq[0]
    T = fk(lt, lq, par)[0]
    slip = []
    for s in "lr":
        ball = T[:-1, ix["ball_" + s]] * k
        back = -((np.roll(ball, -1, 0) - np.roll(ball, 1, 0)) / 2 * n / secs) @ ahead
        slip.append(back[down[s][order[:-1]]].mean() / speed)
    return dict(t=lt, q=lq, miss=miss, tilt=tilt, slip=slip, hips=T[:, ix["pelvis"]] * k)


def balance(char, out):
    """How even the two sides are, in game cm and deg: what a player sees as a tilted body or one leg lifted higher."""
    s = Shot("AS_%s_Walk" % char)
    T = fk(out["t"], out["q"], s.par)[0][:-1] * s.k
    at = lambda b: T[:, s.ix[b]]
    up, sh = at("neck_01") - at("pelvis"), at("upperarm_l") - at("upperarm_r")
    side = np.degrees(np.arctan2(up[:, 0], up[:, 2]))
    level = np.degrees(np.arctan2(sh[:, 2], np.abs(sh[:, 0])))
    high = [at("foot_" + b)[:, 2].max() for b in "lr"]
    wide = [np.abs(at("ball_" + b)[:, 0]).max() for b in "lr"]
    return dict(tilt=side.mean(), sway=np.abs(side - side.mean()).max(), shoulders=level.mean(), high=high, wide=wide)


def stand(shot, start, length):
    """The ready stance: a quiet stretch of the Mixamo offensive idle (head up, knees soft), closed, with both feet nailed down."""
    n = 2 * int(round(length / shot.fps * FPS / 2))
    shot.wrap = False
    pt, pq, lt, lq = shot.cycle(start, length, n)
    pt[:, :2] -= pt[:-1, :2].mean(0)
    pt[:, 2] *= .97  # soft knees, and room for both feet to reach
    lt[:, shot.root], lq[:, shot.root] = 0, shot.lq[0, shot.root]
    lt[:, shot.pel], lq[:, shot.pel] = pt, pq
    face_ahead(shot, lt, lq, .4)
    ref_T = fk(shot.ref_t[None], shot.ref_q[None], shot.par)[0][0]
    miss = 0.
    for s in "lr":
        T, Q = fk(lt, lq, shot.par)
        foot = shot.ix["foot_" + s]
        ankle = np.broadcast_to(T[:-1, foot].mean(0) * np.array([1, 1, 0.]) + ref_T[foot] * Z, T[:, foot].shape)
        got = solve_leg(T, Q, lq, shot.ix, shot.par, s, ankle, np.broadcast_to(qnorm(Q[:1, foot]), Q[:, foot].shape))
        miss = max(miss, np.linalg.norm(got - ankle, axis=1).max() * shot.k)
    for i in range(1, n + 1):
        lq[i][(lq[i] * lq[i - 1]).sum(-1) < 0] *= -1
    lt[-1], lq[-1] = lt[0], lq[0]
    assert miss < .5, "the ready stance lifts a foot by %.1f cm" % miss
    return dict(t=lt, q=lq)


def table():
    for (char, gait), style in GAIT.items():
        for head, suffix in ((0, ""), (-45, "L45"), (45, "R45")):
            yield char, gait, suffix, None, 0, dict(style, turn=head)
        for head, suffix, clip in SIDE if gait != "Sprint" else ():
            run = gait == "Run"
            yield char, gait, suffix, clip, head, dict(secs=style["secs"] * (.92 if run else .85), duty=.27 if run else .5, trunk=style["trunk"] * .6,
                                                       apart=style["apart"], armout=style["armout"])


def make(row):
    char, gait, suffix, clip, head, style = row
    style, n = dict(style), 120
    jog = style.pop("jog", 0.)
    if clip:
        cap = Capture(clip, head, n)
        cap = mix(cap, cap, 1.)
    elif gait == "Walk":
        cap = Capture("Walk", 0, n)
        cap = mix(cap, cap, 1.)
    else:
        cap = mix(Capture("Jog", 0, n), Capture("Sprint", 0, n), jog)
    for drop in range(-6, 9):  # as tall as the leg can reach the ground with
        out = build(char, cap, SPEED[gait], drop=drop, **style)
        if out["miss"] < .5 and out["tilt"] <= (30 if gait == "Walk" else 24):
            return out, drop
    raise SystemExit("%s %s%s: the leg does not reach, off by %.1f cm, heel %.0f deg" % (char, gait, suffix, out["miss"], out["tilt"]))


def main():
    want, made = sys.argv[1:], []
    if want == ["slide"]:
        write("slide", [("%s_Slide" % c, Shot("AS_%s_Walk" % c), slide(c)) for c in SLIDE] + [("Duck_Flinch", Shot("AS_Duck_Walk"), flinch("Duck"))])
        return
    if want == ["falls"]:
        for c in SLIDE:
            for way in FALLS:
                for name, o in zip(("Fall", "Lie", "Up"), chain(c, way)):
                    made.append(("%s_%s%s" % (c, name, way), Shot("AS_%s_Walk" % c), o))
                    print("%s_%s%s %.2f s, goes %.0f cm, lifted %.0f cm and the neck bent %.0f deg at most" % (c, name, way, (len(o["t"]) - 1) / FPS, np.linalg.norm(o["t"][-1, 0] - o["t"][0, 0]) * made[-1][1].k, o["lift"], o["bent"]))
        write("falls", made)
        return
    rows = [r for r in table() if not want or any(w in "%s_%s%s" % r[:3] for w in want)]
    with ProcessPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
        results = list(pool.map(make, rows))
    shots = {c: Shot("AS_%s_Walk" % c) for c in SCALE}
    for (char, gait, suffix, clip, head, style), (out, drop) in zip(rows, results):
        name, b = "%s_%s%s" % (char, gait, suffix), balance(char, out)
        print("%-16s %.2f s, crouch %d cm, heel %2.0f, foot at %.2f / %.2f of ground speed | tilt %.1f sway %.1f shoulders %.1f, feet up %.0f / %.0f, out %.0f / %.0f" % (
            name, style["secs"], drop, out["tilt"], *out["slip"], b["tilt"], b["sway"], b["shoulders"], *b["high"], *b["wide"]), flush=True)
        assert all(.85 < s < 1.1 for s in out["slip"]), (name, out["slip"])
        assert np.abs(out["hips"][:, :2]).max() < 15, (name, "hips leave the capsule", np.abs(out["hips"][:, :2]).max(0))
        assert abs(b["tilt"]) < 1.5, (name, "leans to one side", b)
        if not suffix:
            assert abs(b["shoulders"]) < 2 and abs(b["high"][0] - b["high"][1]) < 2 and abs(b["wide"][0] - b["wide"][1]) < 3, (name, "one side differs", b)
        made.append((name, shots[char], out))
    if want:
        return
    idle = Shot("AS_Duck_OffensiveIdle")
    made.append(("Duck_Stand", idle, stand(idle, *STAND)))
    pose = carry("Cat", "AS_Duck_OffensiveIdle", **dict(FIT["Cat"], apart=3, trunk=12))
    cat = Shot("AS_Cat_Walk")
    cat.lt, cat.lq, cat.fps, cat.last = pose["t"], pose["q"], FPS, len(pose["t"]) - 1
    cat.pt, cat.pq = cat.lt[:, cat.root] + qrot(cat.lq[:, cat.root], cat.lt[:, cat.pel]), qmul(cat.lq[:, cat.root], cat.lq[:, cat.pel])
    cat.vel = np.zeros(3)
    made.append(("Cat_Stand", cat, stand(cat, *(x * FPS / 30 for x in STAND))))
    for name, (clip, t0, t1) in CHEERS.items():
        char = name.split("_")[0]
        made.append((name, shots[char], carry(char, clip, t0, t1, **FIT[char])))
    write("loops", made)


if __name__ == "__main__":
    main()
