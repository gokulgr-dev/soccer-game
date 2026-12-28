"""Build the walk, run and sprint loops of both teams from the client's shots (playblast SH01, SH14, SH18, SH38).

One stride cycle is cut from a shot and closed by blending its end into the cycle before it. Then each foot is planted: through its
contact it moves back at exactly the ground speed, and the leg is solved to reach it (the heel lifts, then the hips crouch, when the
leg is too short). Trunk style (bounce, waddle, lean, arms) is added on top. Sideways and backward loops use the Mixamo strafes, which
the client's shots do not have. All loops start at left mid-stance, so the blend space mixes them in step.

Needs numpy; Blender's own Python has it, no Blender scene is used:
  "C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" Tools/loco_loops.py [name filter ...]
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
CYCLE = {"Cat": {"Walk": .66, "Run": .54, "Sprint": .47}, "Duck": {"Walk": .84, "Run": .62, "Sprint": .52}}  # s per two steps
# shot, frames its travel is measured over, first frame and length of the cycle, style
FORWARD = {
    ("Cat", "Walk"): ("AS_Cat_Walk", None, 0, None, dict(hop=1.8, arms=1.5, lean=-3, roll=3.5, sway=1.6, pump=20, twist=9, high=1.35, armout=5, look=3)),
    ("Cat", "Run"): ("AS_Cat_SH14_Cat_r1", (12, 38), 26, 12, dict(bob=1.2, hop=4, arms=1.35, lean=-7, look=2, pump=18, twist=9, high=1.2, reach=1.35, elbow=20)),
    ("Cat", "Sprint"): ("AS_Cat_SH01_Cat_r0", (287, 332), 287, 22, dict(reach=1.35, hop=4., lean=-35, look=-6, pump=8, twist=9, high=1.15, elbow=8)),
    ("Duck", "Walk"): ("AS_Duck_SH38_Duck", (28, 58), 30, 28, dict(roll=7, sway=5, armout=12, arms=1.3, hop=1.6, width=2, pump=22, twist=10, high=1.25, elbow=24, lean=3)),
    ("Duck", "Run"): ("AS_Duck_SH18_Duck", (21, 90), 45, 11.5, dict(roll=5, sway=3, armout=-2, arms=.55, elbow=52, hop=2.5, width=1, bob=.6, reach=1.15, twist=7, pump=8, high=.95)),
    ("Duck", "Sprint"): ("AS_Duck_SH18_Duck", (21, 90), 57, 11.3, dict(reach=1.2, lean=3, look=10, roll=4, sway=2, armout=-2, arms=.6, elbow=48, hop=3, width=0, bob=.7, twist=8, pump=10)),
}
STAND = (268, 48)  # first frame and length of the ready stance in AS_<Char>_OffensiveIdle
SIDE = ((-90, "L90", "StrafeL"), (90, "R90", "StrafeR"), (180, "B", "JogBack"), (-135, "BL", "JogBackDiag2"), (135, "BR", "JogBackDiag"))
SIDE_STYLE = {"Cat": dict(roll=2, sway=1.5), "Duck": dict(roll=6, sway=4, armout=10, width=2)}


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
    """A dumped clip with its travel taken out. span: frames whose travel sets the forward direction (None = already facing +Y)."""

    def __init__(self, name, span=None):
        with open("%s/poses/%s.json" % (DATA, name)) as f:
            j = json.load(f)
        self.char, self.bones, n = j["char"], j["bones"], len(j["bones"])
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
        self.wrap = span is None
        i0, i1 = span or (0, self.last)
        if span:
            d = self.pt[i1] - self.pt[i0]
            turn = qaxis(Z, 90 - np.degrees(np.arctan2(d[1], d[0])))
            self.pt, self.pq = qrot(turn, self.pt), qmul(turn, self.pq)
        self.vel = (self.pt[i1] - self.pt[i0]) / ((i1 - i0) / self.fps) * np.array([1, 1, 0.])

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
    u, dist = d / dist[:, None], np.minimum(dist, (l1 + l2) * .9985)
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


def build(shot, start, length, speed, secs, head=0., turn=False, duty=.3, drop=0., reach=1., bob=1., hop=0., roll=0., sway=0.,
          width=0., lean=0., look=0., arms=1., armout=0., elbow=0., aside=.2,
          pump=0., twist=0., high=1.):
    """One loop. head: travel direction, deg, + = right. turn: the hips face the travel and the chest stays forward.
    duty: part of the cycle a foot is down. drop, hop, sway, width: cm. roll, lean, look (head up), armout, elbow (more bend): deg. reach, bob, arms, aside (looking sideways): times the shot's own.
    pump: the arms swing this many deg more from the shoulder, against the legs. twist: the shoulders turn with them, the hips the other way, deg. high: times the shot's own foot lift."""
    k, ix, par, n = shot.k, shot.ix, shot.par, 2 * int(round(secs * FPS / 2))  # even: the engine resamples to 30 fps
    pt, pq, lt, lq = shot.cycle(start, length or shot.last, n)
    mean = pt[:-1].mean(0)  # the capsule moves steadily: keep only part of the shot's own surge and sway
    pt = np.stack([(pt[:, 0] - mean[0]) * .5, (pt[:, 1] - mean[1]) * .3, mean[2] + (pt[:, 2] - mean[2]) * bob], 1)
    if turn:
        pt, pq = qrot(qaxis(Z, head), pt), qmul(qaxis(Z, head), pq)
    lt[:, shot.root], lq[:, shot.root] = 0, shot.lq[0, shot.root]

    def pose():
        lq[:, shot.pel] = qmul(qinv(lq[:, shot.root]), pq)
        lt[:, shot.pel] = qrot(qinv(lq[:, shot.root]), pt)
        return fk(lt, lq, par)

    def turn_bone(bone, axis, deg):  # with everything on it, about a component-space axis
        i = ix[bone]
        Q = pose()[1]
        lq[:, i] = qmul(qinv(Q[:, par[i]]), qmul(qaxis(axis, np.broadcast_to(deg, (n + 1,))), Q[:, i]))

    T, Q = pose()
    hips = pt.copy()  # before style, so the style does not move the feet
    ref_T, ref_Q = (a[0] for a in fk(shot.ref_t[None], shot.ref_q[None], par))
    floor = ref_T[ix["ball_l"]][2]
    ahead = np.array([-np.sin(np.radians(head)), np.cos(np.radians(head)), 0.])

    # Mid-stance: a low foot passing under the hips on its way back. The two feet are about half a cycle apart.
    score = {}
    for s in "lr":
        ball = T[:, ix["ball_" + s]]
        y, z = (ball - pt) @ ahead, ball[:, 2]
        score[s] = ((z - z.min()) / max(np.ptp(z), 1e-3) + .6 * np.abs(y) / max(np.ptp(y), 1e-3) + 2. * (np.gradient(y) > 0))[:-1]
    _, a, b = min((score["l"][i] + score["r"][j % n], i, j % n) for i in range(n) for j in range(i + int(np.ceil(.43 * n)), i + int(.57 * n) + 1))
    mid, phase = {"l": a, "r": b}, np.arange(n + 1) / n
    step = 2 * np.pi * (phase - a / n)  # 0 at left mid-stance, pi at right
    left = np.cos(step)

    if roll or sway:  # hips drop over the standing foot, shoulders stay level
        pt[:, 0] += left * sway / k
        pq = qmul(qaxis(Y, left * roll), pq)
        for bone in ("spine_01", "spine_03", "spine_05"):
            turn_bone(bone, Y, -left * roll * .55)
    swing = np.sin(step)  # 1 = the left arm is in front, and the right foot
    if twist:
        pq = qmul(qaxis(Z, -swing * twist * .5), pq)
        for bone in ("spine_01", "spine_03", "spine_05"):
            turn_bone(bone, Z, swing * twist * .5)
        turn_bone("neck_01", Z, -swing * twist)
    if turn:
        for bone in ("spine_01", "spine_02", "spine_03", "spine_04"):
            turn_bone(bone, Z, -head / 4)
    pt[:, 2] -= (hop * np.cos(2 * step) + drop) / k
    if lean:
        turn_bone("spine_01", X, -lean * .6)
        turn_bone("spine_03", X, -lean * .4)
    if look:
        turn_bone("neck_01", X, look * .5)
        turn_bone("head", X, look * .5)
    if armout:
        turn_bone("upperarm_l", Y, -armout)
        turn_bone("upperarm_r", Y, armout)
    if arms != 1.:  # a wider swing about each joint's mean
        for bone in ("upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r"):
            q = lq[:, ix[bone]]
            q = q * np.where((q * q[0]).sum(1, keepdims=True) < 0, -1, 1)
            m = qnorm(q[:-1].mean(0))
            d = qmul(qinv(m), q)
            d = d * np.where(d[:, 3:4] < 0, -1, 1)
            angle = 2 * np.arccos(np.clip(d[:, 3], -1, 1))
            axis = d[:, :3] / np.maximum(np.linalg.norm(d[:, :3], axis=1, keepdims=True), 1e-6)
            lq[:, ix[bone]] = qmul(m, np.concatenate([np.sin(angle * arms / 2)[:, None] * axis, np.cos(angle * arms / 2)[:, None]], 1))

    if pump:  # the forearm follows on: it folds in front and hangs behind
        for s, way in (("l", swing), ("r", -swing)):
            turn_bone("upperarm_" + s, X, way * pump)
            turn_bone("lowerarm_" + s, X, np.maximum(way, 0) * pump * .6)

    if elbow:  # the retarget to the Duck's longer arm straightens its elbow
        T = pose()[0]
        for s in "lr":
            upper, fore = T[:, ix["lowerarm_" + s]] - T[:, ix["upperarm_" + s]], T[:, ix["hand_" + s]] - T[:, ix["lowerarm_" + s]]
            hinge = np.cross(upper, fore)
            turn_bone("lowerarm_" + s, hinge / np.linalg.norm(hinge, axis=1, keepdims=True), elbow)
    pose()
    face_ahead(shot, lt, lq, aside)

    half, miss, tilt, down = duty * secs / 2, 0., 0., {}
    for s, out in (("l", 1), ("r", -1)):
        fo, ba, th, ca = (ix[b + "_" + s] for b in ("foot", "ball", "thigh", "calf"))
        shot_q = Q[:, fo]
        ankle_from_ball = qrot(qinv(shot_q), T[:, fo] - T[:, ba])
        ball = T[:, ba] - hips * np.array([1, 1, 0.])
        ball = ball + np.outer((ball @ ahead) * (reach - 1), ahead)
        ball[:, 0] += out * width / k
        ball[:, 2] = floor + (ball[:, 2] - floor) * np.where(ball[:, 2] > floor, high, 1.)
        rel = (phase * secs - mid[s] / n * secs + secs / 2) % secs - secs / 2  # s from this foot's mid-stance
        w = 1 - smooth(np.abs(rel), half, half + (secs / 2 - half) * .75)
        under = ball[mid[s]]
        hip = T[mid[s], th] - hips[mid[s]]
        line = under - ahead * (under @ ahead) + ahead * (hip @ ahead + 2. / k) - ahead * (speed / k * np.clip(rel, -1.35 * half, 1.35 * half))[:, None]
        line[:, 2] = floor
        ball = ball * (1 - w[:, None]) + line * w[:, None]
        ball[:, 2] = np.maximum(ball[:, 2], floor + (1 - w) * (.16 if k > 1 else .8))
        # Sole flat through the contact, keeping the shot's toe-out.
        toe = qrot(shot_q[mid[s]], qrot(qinv(ref_Q[fo]), Y))
        sole = qmul(qaxis(Z, np.clip(np.degrees(np.arctan2(-toe[0], toe[1])), -35, 35)), ref_Q[fo])
        foot_q = nlerp(shot_q, np.broadcast_to(sole, shot_q.shape), (1 - smooth(np.abs(rel + half * .15), half * .55, half * 1.25))[:, None])
        # Out of reach: lift the heel about the ball of the foot until the leg gets there.
        T2, Q2 = pose()
        leg = np.linalg.norm(T2[:, ca] - T2[:, th], axis=1) + np.linalg.norm(T2[:, fo] - T2[:, ca], axis=1)
        across, lift = np.cross(ahead, Z), np.zeros(n + 1)
        for i in range(n + 1):
            for lift[i] in np.arange(0, 80, 2.):
                if np.linalg.norm(ball[i] + qrot(qmul(qaxis(across, -lift[i]), foot_q[i]), ankle_from_ball[i]) - T2[i, th]) <= leg[i] * .99:
                    break
        lift = np.maximum(lift, np.convolve(np.r_[lift[-3:-1], lift, lift[1:3]], np.array([1, 2, 3, 2, 1.]) / 9, "valid"))
        foot_q = qmul(qaxis(across, -lift), foot_q)
        ankle = ball + qrot(foot_q, ankle_from_ball)
        got = solve_leg(T2, Q2, lq, ix, par, s, ankle, foot_q)
        down[s] = np.abs(rel) <= half
        miss = max(miss, np.linalg.norm(got - ankle, axis=1)[down[s]].max() * k)
        tilt = max(tilt, lift[down[s]].max())

    order = np.r_[np.arange(mid["l"], n), np.arange(0, mid["l"] + 1)]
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


def fit(shot, start, length, speed, secs, walk, **style):
    """The longest ground contact, then the least crouch, that the leg can hold without missing the ground. A deep crouch is the last resort."""
    for deep in (False, True):
        for duty in ((.6, .56, .52, .48, .44, .4, .36, .3) if walk else (.36, .32, .28, .25, .22, .19, .16)):
            for drop in range(4, 9) if deep else range(4):
                out = build(shot, start, length, speed, secs, duty=duty, drop=drop, **style)
                if out["miss"] < .4 and out["tilt"] <= (60 if walk else 50):
                    return out, duty, drop
    raise SystemExit("no foot contact fits: %s" % style)


def table():
    for (char, gait), (clip, span, start, length, style) in FORWARD.items():
        for head, suffix in ((0, ""), (-45, "L45"), (45, "R45")):
            yield char, gait, suffix, clip, span, start, length, CYCLE[char][gait], dict(style, head=head, turn=bool(head))
        for head, suffix, clip in SIDE if gait != "Sprint" else ():
            walk = gait == "Walk"
            style = dict(SIDE_STYLE[char], head=head, reach=1. if walk else 1.3, hop=1.5)
            secs = CYCLE[char][gait] * (1. if walk else .92)
            if walk and char == "Duck" and suffix == "B":
                secs *= .85  # a full-length step back is longer than the Duck's leg
            yield char, gait, suffix, "AS_%s_%s" % (char, clip), None, 0, None, secs, style


def make(row):
    char, gait, suffix, clip, span, start, length, secs, style = row
    shot = Shot(clip, span)
    return (shot,) + fit(shot, start, length, SPEED[gait], secs, gait == "Walk", **style)


def main():
    want, made = sys.argv[1:], []
    rows = [r for r in table() if not want or any(w in "%s_%s%s" % r[:3] for w in want)]
    with ProcessPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
        results = list(pool.map(make, rows))
    for (char, gait, suffix, clip, span, start, length, secs, style), (shot, out, duty, drop) in zip(rows, results):
        name = "%s_%s%s" % (char, gait, suffix)
        assert all(.85 < s < 1.1 for s in out["slip"]), (name, out["slip"])
        assert np.abs(out["hips"][:, :2]).max() < 15, (name, "hips leave the capsule", np.abs(out["hips"][:, :2]).max(0))
        print("%-16s %.2f s, foot down %.0f%%, crouch %d cm, planted foot at %.2f / %.2f of ground speed, hips %.0f..%.0f cm high" % (
            name, secs, duty * 100, drop, *out["slip"], out["hips"][:, 2].min(), out["hips"][:, 2].max()), flush=True)
        made.append((name, shot, out))
    if want:
        return
    for char in SCALE:
        shot = Shot("AS_%s_OffensiveIdle" % char)
        made.append((char + "_Stand", shot, stand(shot, *STAND)))
    with open(DATA + "/loops.bin", "wb") as f:
        for _, _, out in made:
            np.concatenate([out["t"], out["q"]], -1).astype(np.float32).tofile(f)
    with open(DATA + "/loops.json", "w") as f:
        json.dump([dict(name=n, char=s.char, bones=s.bones, frames=len(o["t"]) - 1, fps=FPS) for n, s, o in made], f)
    print("wrote %d loops" % len(made))


if __name__ == "__main__":
    main()
