"""The crowd's motions, built on the X Bot (Mixamo) motions the project already ships. See Tools/blender_crowd_motion.py.

Every seated clip keeps the same seat and the same feet, and every standing clip stands on those feet, so a fan can go from any clip to
any other through SitToStand and StandToSit without sliding.
"""
import numpy as np

from crowd_rig import B, BONES, MIRROR, PARENT, Motion, axis, fk, from_to, qinv, qmul, qnorm, qrot, slerp

FPS = 30
LEGS = [B[n] for n in ("LeftUpLeg", "LeftLeg", "LeftFoot", "LeftToeBase", "RightUpLeg", "RightLeg", "RightFoot", "RightToeBase")]
UPPER = [b for b in range(1, len(BONES)) if b not in LEGS]
ARMS = [b for b in range(len(BONES)) if any(k in BONES[b] for k in ("Shoulder", "Arm", "Hand"))]


def smooth(x, a=0.0, b=1.0):
    x = np.clip((np.asarray(x, dtype=float) - a) / (b - a), 0, 1)
    return x * x * x * (x * (6 * x - 15) + 10)


def bump(n, at, rise, hold, fall):
    """0, up to 1 and back to 0 over frames: something a fan does once in a loop. Wraps round the end of the loop."""
    f = (np.arange(n) - at) % n
    return smooth(f / rise) * (1 - smooth((f - rise - hold) / fall))


def wander(n, amp, seed, lo=1, hi=4):
    """Slow, seamless drifting."""
    r = np.random.default_rng(seed)
    t = np.arange(n) / n * 2 * np.pi
    ks = np.arange(lo, hi + 1)
    a = r.normal(size=len(ks)) / ks ** 0.7
    x = sum(ai * np.sin(k * t + p) for ai, k, p in zip(a, ks, r.uniform(0, 2 * np.pi, len(ks))))
    return amp * x / max(np.abs(x).max(), 1e-6)


def blend(a, b, w):
    w = np.broadcast_to(np.asarray(w, dtype=float), (len(a),))
    return Motion(a.hips * (1 - w[:, None]) + b.hips * w[:, None], slerp(a.local, b.local, w[:, None]))


def cut(m, i, j):
    return Motion(m.hips[i:j], m.local[i:j])


def sample(m, f):
    f = np.clip(np.asarray(f, dtype=float), 0, len(m) - 1)
    i = np.minimum(f.astype(int), len(m) - 2)
    return blend(Motion(m.hips[i], m.local[i]), Motion(m.hips[i + 1], m.local[i + 1]), f - i)


def cyc(m, n, speed=1.0, start=0.0):
    """n frames of a loop whose last frame repeats its first, at about this speed, ending where it began."""
    period = len(m) - 1
    turns = max(1, round(n * speed / period))
    return sample(m, (start + np.arange(n) * turns * period / n) % period)


def loop(m, i, j, over=10):
    """Frames i to j as a loop: the end melts into the frames before i. The last frame repeats the first."""
    a = cut(m, i, j).copy()
    w = smooth((np.arange(over) + 1) / over)
    a_end = blend(cut(a, len(a) - over, len(a)), cut(m, i - over, i), w)
    a.hips[-over:], a.local[-over:] = a_end.hips, a_end.local
    return Motion(np.concatenate([a.hips, a.hips[:1]]), np.concatenate([a.local, a.local[:1]]))


def mirrored(m):
    q = m.local[:, MIRROR] * np.array([1, 1, -1, -1])
    return Motion(m.hips * np.array([-1, 1, 1]), q)


def turn(m, bone, *turns):
    """Add turns (axis, degrees over frames) in the parent's space."""
    for ax, deg in turns:
        d = np.broadcast_to(np.asarray(deg, dtype=float), (len(m),))
        m.local[:, B[bone]] = qmul(axis(ax, d), m.local[:, B[bone]])
    return m


def spine(m, x=0.0, y=0.0, z=0.0):
    """Bend the back a third at each joint. x leans forward, y leans to his right, z turns to his left."""
    for b in ("Spine", "Spine1", "Spine2"):
        turn(m, b, ("x", np.asarray(x) / 3), ("y", np.asarray(y) / 3), ("z", np.asarray(z) / 3))
    return m


def look(m, yaw=0.0, nod=0.0, tilt=0.0):
    """The head: yaw to his left, nod down, tilt. The neck takes a third."""
    for b, k in (("Neck", 0.35), ("Head", 0.65)):
        turn(m, b, ("y", np.asarray(tilt) * k), ("x", np.asarray(nod) * k), ("z", np.asarray(yaw) * k))
    return m


def set_world(m, q, bone, want):
    """Give a bone a world turn; its children keep their local turns."""
    b = B[bone]
    m.local[:, b] = qnorm(qmul(qinv(q[:, PARENT[b]]), want)) if PARENT[b] >= 0 else want


def reach(rest, m, bones, target, hint=None, w=1.0, end=None):
    """Two-bone reach: the third bone goes to target, the middle joint stays on the side of hint (a point), else where it was."""
    a, b, c = (B[n] for n in bones)
    q, p = fk(rest, m)
    l1, l2 = np.linalg.norm(rest[b] - rest[a]), np.linalg.norm(rest[c] - rest[b])
    w = np.broadcast_to(np.asarray(w, dtype=float), (len(m),))[:, None]
    target = p[:, c] * (1 - w) + np.broadcast_to(target, p[:, c].shape) * w
    d = target - p[:, a]
    dist = np.linalg.norm(d, axis=1, keepdims=True)
    d = d / dist
    r = np.clip(dist, abs(l1 - l2) + 0.01, (l1 + l2) * 0.998)
    side = p[:, b] - p[:, a]
    if hint is not None:
        side = side * (1 - w) + (np.broadcast_to(hint, side.shape) - p[:, a]) * w
    side = side - d * np.sum(side * d, 1, keepdims=True)
    side = side / np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-6)
    cos = (l1 ** 2 + r ** 2 - l2 ** 2) / (2 * l1 * r)
    knee = p[:, a] + l1 * (d * cos + side * np.sqrt(np.maximum(1 - cos ** 2, 0)))
    tip = p[:, a] + d * r
    qa = qmul(from_to(p[:, b] - p[:, a], knee - p[:, a]), q[:, a])
    set_world(m, q, bones[0], qa)
    q2, p2 = fk(rest, m)
    qb = qmul(from_to(p2[:, c] - p2[:, b], tip - p2[:, b]), q2[:, b])
    set_world(m, q2, bones[1], qb)
    q3, _ = fk(rest, m)
    set_world(m, q3, bones[2], q[:, c] if end is None else end)
    return m


def legs(rest, m, feet, lift=None, point=None):
    """Put both ankles on feet = {side: (place, world turn)}. lift (m) and point (degrees, toes down) are for a jump."""
    for side, (at, facing) in feet.items():
        tgt = np.broadcast_to(at, (len(m), 3)).copy()
        end = np.broadcast_to(facing, (len(m), 4))
        if lift is not None:
            tgt[:, 2] += lift
        if point is not None:
            end = qmul(axis("x", np.asarray(point)), end)  # toes sink: a turn about his left-right axis
        reach(rest, m, (side + "UpLeg", side + "Leg", side + "Foot"), tgt, end=end)
    return m


def breathe(m, seed, n_breaths):
    n = len(m)
    b = np.sin(np.arange(n) / n * 2 * np.pi * n_breaths + seed)
    turn(m, "Spine1", ("x", -0.9 * b))
    turn(m, "Spine2", ("x", -1.1 * b))
    for s, k in (("Left", 1), ("Right", -1)):
        turn(m, s + "Shoulder", ("y", -k * 1.3 * b))
    return m


def alive(m, seed, much=1.0):
    """What keeps a seated or standing man from being a statue: breath, small shifts of weight, a restless head."""
    n = len(m)
    breathe(m, seed, max(2, round(n / FPS / 3.6)))
    spine(m, wander(n, 2.6 * much, seed + 1), wander(n, 2.0 * much, seed + 2), wander(n, 3.0 * much, seed + 3))
    look(m, wander(n, 7 * much, seed + 4, 2, 6), wander(n, 3.0 * much, seed + 5, 2, 6), wander(n, 2.0 * much, seed + 6, 1, 4))
    return m


def build(rest, src):
    """name -> (Motion, info), in the order of ASoccerCrowdSection::EClip. kind: sit, stand or move. look: how much the head follows the ball."""
    idle = src["SitIdle"]
    q0, p0 = fk(rest, cut(idle, 0, 1))
    seat = idle.hips[0].copy()
    feet = {s: (p0[0, B[s + "Foot"]], q0[0, B[s + "Foot"]]) for s in ("Left", "Right")}
    for at, _ in feet.values():
        at[1] += 0.07                                  # tucked in: a row of the stand is only 80 cm deep
    mid = (feet["Left"][0] + feet["Right"][0]) / 2
    out = {}

    def hand(m, side, at, elbow, w=1.0, end=None):
        return reach(rest, m, (side + "Arm", side + "ForeArm", side + "Hand"), at, elbow, w, end)

    def sit(m, dx=0.0, dy=0.0, dz=0.0):
        """The hips go to the shared seat, the feet to the shared places."""
        m.hips = seat + (m.hips - m.hips.mean(0)) * 0.6 + np.stack(np.broadcast_arrays(dx, dy, dz, np.zeros(len(m)))[:3], 1)
        return m

    def along_forearm(m, side, toward, frame=None):
        """The hand points along toward (world, or the space of the turns in frame) without twisting off the forearm."""
        q, p = fk(rest, m)
        arm = q[:, B[side + "ForeArm"]]
        now = p[:, B[side + "Hand"]] - p[:, B[side + "ForeArm"]]
        want = np.broadcast_to(np.asarray(toward, dtype=float), now.shape)
        set_world(m, q, side + "Hand", qmul(from_to(now, want if frame is None else qrot(frame, want)), arm))
        return m

    def hands_with(m, base):
        """Keep the hands where they rest on the body in base while the back moves."""
        _, p = fk(rest, base)
        for s in ("Left", "Right"):
            hand(m, s, p[:, B[s + "Hand"]], p[:, B[s + "ForeArm"]])
        return m

    # ---- seated ------------------------------------------------------------------------------------------------------
    def watch(n, seed):
        base = sit(cyc(idle, n))
        m = alive(base.copy(), seed)
        shift = bump(n, n * 0.55, 16, 40, 22)          # sits up once, then settles
        spine(m, -7 * shift, 3 * shift, 0)
        look(m, 0, 4 * shift, 0)
        sit(m, 0.012 * shift + wander(n, 0.006, seed + 9), 0, 0.012 * shift)
        hands_with(m, base)
        return legs(rest, m, feet)

    out["SitWatch"] = (watch(300, 11), dict(kind="sit", look=1.0))

    def lean(n, seed):
        m = sit(cyc(idle, n))
        turn(m, "Hips", ("x", 14))
        spine(m, 24 + wander(n, 2.0, seed), wander(n, 2.0, seed + 1), wander(n, 3.0, seed + 2))
        breathe(m, seed, 3)
        up = bump(n, n * 0.4, 12, 34, 20)              # lifts his head and chest to see better
        spine(m, -9 * up)
        look(m, wander(n, 8, seed + 3, 2, 6), -30 + wander(n, 3, seed + 4, 2, 5) + 5 * up, wander(n, 2, seed + 5))
        rub = np.sin(np.arange(n) / n * 2 * np.pi * 9) * bump(n, n * 0.05, 14, 60, 14)
        for s, k in (("Left", 1), ("Right", -1)):
            at = np.stack([np.full(n, k * 0.085), -0.515 - 0.012 * k * rub, 0.655 + 0.012 * k * rub + 0.03 * up], 1)
            hand(m, s, at, np.array([k * 0.42, -0.30, 0.55]))
            along_forearm(m, s, (-k * 0.25, -0.75, -0.55))
        return legs(rest, m, feet)

    out["SitLean"] = (lean(270, 23), dict(kind="sit", look=0.9))

    def folded(n, seed):
        m = sit(cyc(idle, n))
        turn(m, "Hips", ("x", -5))
        spine(m, -7 + wander(n, 1.6, seed), wander(n, 2.0, seed + 1), wander(n, 3.5, seed + 2))
        breathe(m, seed, 3)
        shake = np.sin(np.arange(n) / FPS * 2 * np.pi * 1.5) * bump(n, n * 0.62, 10, 30, 14)  # shakes his head at a bad pass
        look(m, wander(n, 9, seed + 3, 2, 5) + 13 * shake, 2 + wander(n, 3, seed + 4, 2, 5), wander(n, 2, seed + 5))
        q, p = fk(rest, m)
        c, qc = p[:, B["Spine2"]], q[:, B["Spine2"]]    # the arms lie on the chest, so they move with it
        for s, k, dz, dy in (("Left", 1, -0.150, -0.265), ("Right", -1, -0.190, -0.215)):
            at = c + qrot(qc, np.broadcast_to([-k * 0.055, dy, dz], c.shape))
            el = c + qrot(qc, np.broadcast_to([k * 0.50, -0.02, -0.40], c.shape))
            hand(m, s, at, el)
            along_forearm(m, s, (-k * 1.0, 0.55, -0.12), qc)
        return legs(rest, m, feet)

    out["SitFolded"] = (folded(285, 37), dict(kind="sit", look=0.9))

    def talk(n, seed):
        base = sit(cyc(idle, n))
        m = alive(base.copy(), seed, 0.8)
        t = bump(n, 20, 22, 150, 26)                   # turns to the man on his left, talks, turns back
        say = np.sin(np.arange(n) / FPS * 2 * np.pi * 1.1)
        spine(m, 3 * t, 0, 17 * t)
        look(m, 38 * t, 4 * t * say, 5 * t)
        hands_with(m, base)
        beat = t * (0.55 + 0.45 * np.sin(np.arange(n) / FPS * 2 * np.pi * 0.85))
        at = np.array([-0.10, -0.40, 0.74]) + np.stack([0.05 * beat, -0.05 * beat, 0.13 * beat], 1)
        hand(m, "Right", at, np.array([-0.34, 0.10, 0.45]), smooth(t))
        return legs(rest, m, feet)

    out["SitTalk"] = (talk(255, 41), dict(kind="sit", look=0.15))
    out["SitTalkR"] = (legs(rest, mirrored(out["SitTalk"][0]), feet), dict(kind="sit", look=0.15))

    m = sit(cut(src["SitClap"], 0, 196).copy())
    out["SitClap"] = (legs(rest, look(spine(m, wander(196, 3, 51)), wander(196, 6, 52, 2, 5)), feet), dict(kind="sit", look=0.5))
    m = sit(cut(src["SitAngry"], 0, 101).copy())
    out["SitAngry"] = (legs(rest, spine(m, wander(101, 2, 53)), feet), dict(kind="sit", look=0.4))
    out["SitAngryR"] = (legs(rest, mirrored(out["SitAngry"][0]), feet), dict(kind="sit", look=0.4))

    def despair(n, seed):
        m = sit(cyc(idle, n))
        turn(m, "Hips", ("x", 6))
        spine(m, 13 + wander(n, 2.5, seed), wander(n, 2.0, seed + 1), wander(n, 2.0, seed + 2))
        breathe(m, seed, 3)
        shake = np.sin(np.arange(n) / FPS * 2 * np.pi * 0.9) * bump(n, n * 0.25, 14, 50, 18)
        look(m, 12 * shake, 14 + wander(n, 3, seed + 3), wander(n, 2, seed + 4))
        q, p = fk(rest, m)
        c, qc = p[:, B["Head"]], q[:, B["Head"]]
        for s, k in (("Left", 1), ("Right", -1)):
            at = c + qrot(qc, np.broadcast_to([k * 0.175, -0.02, 0.125], c.shape))
            hand(m, s, at, c + qrot(qc, np.broadcast_to([k * 0.50, -0.22, -0.10], c.shape)))
            along_forearm(m, s, (-k * 0.85, 0.10, 0.42), qc)   # the palm lies on the hair
        return legs(rest, m, feet)

    out["SitDespair"] = (despair(180, 61), dict(kind="sit", look=0.0))

    # ---- standing ----------------------------------------------------------------------------------------------------
    stand = src["Idle"]

    def on_feet(m):
        """Stand over the shared feet."""
        _, p = fk(rest, m)
        own = (p[:, B["LeftFoot"]] + p[:, B["RightFoot"]]).mean(0) / 2
        m.hips = m.hips + np.array([mid[0] - own[0], mid[1] - own[1], 0])
        m.hips[:, 2] = np.minimum(m.hips[:, 2] + max(0.0, 1.022 - m.hips[:, 2].mean()), 1.03)  # straight legs, within their reach
        return m

    n = 100                                             # five jumps
    jump = on_feet(cyc(loop(src["StandCheer"], 13, 87, 10), n, 0.8))
    air, ground, g = 10, 10, 9.81                       # frames in the air and on the ground
    f = np.arange(n) % (air + ground)
    ta, tg = air / FPS, ground / FPS
    x = f / FPS
    up = np.where(f < air, g / 2 * x * (ta - x), 0.0)
    dip = np.where(f >= air, -(g * ta / 2) * tg / np.pi * np.sin(np.pi * np.clip((f - air) / ground, 0, 1)), 0.0)
    jump.hips[:, 2] = 1.02 + up + dip
    crouch = -dip / max(-dip.min(), 1e-6)
    spine(jump, 13 * crouch - 4)
    look(jump, wander(n, 8, 71), -6 * crouch, wander(n, 5, 72))
    n_t = np.clip(up / up.max(), 0, 1)
    out["CheerJump"] = (legs(rest, jump, feet, lift=up * 0.92 + 0.02 * n_t, point=30 * n_t), dict(kind="stand", look=0.0))

    n = 148
    wave = on_feet(cyc(loop(src["StandCheer"], 13, 87, 10), n))
    spine(wave, wander(n, 5, 73), wander(n, 6, 74), wander(n, 9, 75))
    look(wave, wander(n, 14, 76), wander(n, 6, 77))
    wave.hips += np.stack([wander(n, 0.035, 78), wander(n, 0.02, 79), wander(n, 0.012, 80) - 0.012], 1)
    out["CheerArms"] = (legs(rest, wave, feet), dict(kind="stand", look=0.1))

    m = on_feet(cut(src["Victory"], 0, 136).copy())
    out["CheerVictory"] = (legs(rest, look(m, wander(136, 8, 81)), feet), dict(kind="stand", look=0.1))
    m = on_feet(cut(src["FistPump"], 0, 115).copy())
    out["CheerFist"] = (legs(rest, look(m, wander(115, 8, 82)), feet), dict(kind="stand", look=0.2))

    clap = loop(src["SitClap"], 31, 121, 10)
    n = 180
    m = on_feet(cyc(stand, n))
    m.local[:, UPPER] = cyc(clap, n).local[:, UPPER]
    spine(m, wander(n, 4, 83) + 3, wander(n, 4, 84), wander(n, 7, 85))
    look(m, wander(n, 9, 86), wander(n, 4, 87))
    m.hips += np.stack([wander(n, 0.03, 88), wander(n, 0.015, 89), wander(n, 0.01, 90) - 0.01], 1)
    out["StandClap"] = (legs(rest, m, feet), dict(kind="stand", look=0.6))

    n = 101
    m = on_feet(cyc(stand, n))
    m.local[:, UPPER] = cut(src["SitAngry"], 0, 101).local[:, UPPER]
    arms_down = cyc(stand, n)
    rest_w = bump(n, 12, 14, 62, 18)                    # his hands lie in his lap in the source: hang them instead
    m = Motion(m.hips, np.where(np.isin(np.arange(len(BONES)), ARMS)[None, :, None],
                                slerp(arms_down.local, m.local, rest_w[:, None]), m.local))
    out["StandAngry"] = (legs(rest, spine(m, 5 + wander(n, 3, 91)), feet), dict(kind="stand", look=0.4))

    # ---- between sitting and standing --------------------------------------------------------------------------------
    sit0, up0 = cut(out["SitWatch"][0], 0, 1), legs(rest, on_feet(cut(stand, 0, 1).copy()), feet)

    def rise(n, down):
        t = np.arange(n) / (n - 1)
        s = 1 - t if down else t
        one = np.zeros(n, dtype=int)
        m = blend(Motion(sit0.hips[one], sit0.local[one]), Motion(up0.hips[one], up0.local[one]), smooth(s, 0.25, 0.95))
        fwd, high = smooth(s, 0.05, 0.72), smooth(s, 0.30, 1.0)
        a, b = sit0.hips[0], up0.hips[0]
        m.hips = np.stack([a[0] + (b[0] - a[0]) * fwd, a[1] + (b[1] - a[1]) * fwd, a[2] + (b[2] - a[2]) * high], 1)
        fold = np.sin(np.pi * np.clip(s / 0.92, 0, 1) ** 0.85) ** 2    # the nose goes over the toes before the seat is left
        turn(m, "Hips", ("x", (20 if not down else 24) * fold))
        spine(m, (22 if not down else 18) * fold)
        look(m, 0, -26 * fold)
        arms = smooth(s, 0.35, 0.9)[:, None]
        m.local[:, ARMS] = slerp(np.repeat(sit0.local[:, ARMS], n, 0), np.repeat(up0.local[:, ARMS], n, 0), arms)
        _, p = fk(rest, m)
        for side, k in (("Left", 1), ("Right", -1)):   # the hands push off the knees
            knee = np.array([k * 0.17, -0.45, 0.60])
            hand(m, side, knee, np.array([k * 0.45, -0.05, 0.75]), smooth(s, 0.02, 0.22) * (1 - smooth(s, 0.42, 0.68)))
        return legs(rest, m, feet)

    out["SitToStand"] = (rise(33, False), dict(kind="move", look=0.3))
    out["StandToSit"] = (rise(42, True), dict(kind="move", look=0.5))
    return out
