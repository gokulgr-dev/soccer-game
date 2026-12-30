"""The fan's skin weights. The game's mesh has none, but T_DudeFan_VatPos says where every point went in 350 known poses, so they can be solved.

Within 1 cm of the recorded points on average. Slow parts are cached by Tools/blender_crowd_motion.py.
"""
import numpy as np

from crowd_rig import B, BONES, PARENT, Motion, qrot, skin_matrices
from crowd_clips import sample

HIPS_REST = 1.044       # metres, the fit with the smallest error
# motion -> first row in T_DudeFan_VatPos, frames there (24 a second)
RECORDED = {"SitIdle": (0, 72), "SitClap": (146, 72), "SitAngry": (219, 72), "StandCheer": (292, 70), "FistPump": (363, 72)}


def nnls(g, h, top=None):
    """Lawson-Hanson on the normal equations."""
    n = len(h)
    x, act = np.zeros(n), np.zeros(n, bool)
    allowed = np.ones(n, bool) if top is None else np.isin(np.arange(n), top)
    for _ in range(3 * n):
        w = np.where(act | ~allowed, -1, h - g @ x)
        j = w.argmax()
        if w[j] < 1e-5:
            break
        act[j] = True
        while act.any():
            ii = np.flatnonzero(act)
            s = np.zeros(n)
            s[ii] = np.linalg.solve(g[np.ix_(ii, ii)], h[ii])
            if s[ii].min() > 0:
                x = s
                break
            bad = ii[s[ii] <= 0]
            x = x + (x[bad] / (x[bad] - s[bad] + 1e-12)).min() * (s - x)
            act &= x > 1e-9
            x[~act] = 0
    return x


BODY, SHIRT, TROUSERS = (0, 0), (1, 0), (0, 1)          # column and row in the atlas of blender_build_fan.py


def pieces(faces, uvs):
    """The faces of every material, by their place in the atlas."""
    out, loop = {}, 0
    for f in faces:
        u, v = np.mean(uvs[loop:loop + len(f)], axis=0)
        loop += len(f)
        out.setdefault((int(u * 2), int((1 - v) * 3)), []).append(list(f))
    return out


def to_bone(rest, b, point):
    """How far a point is from bone b (m), and the nearest place on it."""
    best = (np.inf, rest[b])
    for end in [rest[c] for c, par in enumerate(PARENT) if par == b] or [rest[b]]:
        way = end - rest[b]
        at = rest[b] + way * np.clip((point - rest[b]) @ way / max(way @ way, 1e-9), 0, 1)
        best = min(best, (np.linalg.norm(at - point), at), key=lambda hit: hit[0])
    return best


def close_bones(rest, point, reach=0.45):
    """The bones that pass within reach (m) of a point: hips, head and toes move alike in these poses, and the solver cannot tell them apart."""
    return np.array([b for b in range(len(BONES)) if to_bone(rest, b, point)[0] < reach])


def smooth(fan, faces, full, passes=2):
    """Even out the weights over each piece of the surface: one point that follows another bone than its neighbours is a hole in the shirt."""
    number = {}
    weld = np.array([number.setdefault(tuple(np.round(p, 5)), len(number)) for p in fan])
    w = np.zeros((len(number), full.shape[1]))
    w[weld] = full                                      # points in the same place have the same weights
    edges = {(weld[a], weld[b]) for f in faces for a in f for b in f if weld[a] != weld[b]}
    a, b = np.array(sorted(edges)).T
    count = np.bincount(a, minlength=len(w))[:, None]
    for _ in range(passes):
        mean = np.zeros_like(w)
        np.add.at(mean, a, w[b])
        w = np.where(count > 0, 0.4 * w + 0.6 * mean / np.maximum(count, 1), w)
    return w[weld]


def solve(rest, fan, faces, uvs, vat, motions):
    """(verts, 4) bone numbers and weights, the mean error of the fit (m), and the same after the clothes were evened out."""
    qs, ts, ps = [], [], []
    for name, (row, frames) in RECORDED.items():
        k = np.arange(0, frames - 6, 4)                 # the last six were blended into the first
        q, t = skin_matrices(rest, sample(motions[name], k * 30 / 24))
        qs.append(q), ts.append(t), ps.append(vat[row + k] + fan)
    q, t, p = np.concatenate(qs), np.concatenate(ts), np.concatenate(ps)
    n = len(BONES)
    full, fit, err = np.zeros((len(fan), n)), np.zeros(len(fan)), np.zeros(len(fan))
    for v in range(len(fan)):
        a = (qrot(q, np.broadcast_to(fan[v], t.shape)) + t).transpose(0, 2, 1).reshape(-1, n)
        b = p[:, v].reshape(-1)
        g, h = a.T @ a + 1e4 + np.eye(n) * 1e-6, a.T @ b + 1e4      # 1e4: the weights add up to one
        full[v] = nnls(g, h, close_bones(rest, fan[v]))
        full[v] /= full[v].sum()
        fit[v] = np.linalg.norm((a @ full[v] - b).reshape(-1, 3), axis=1).mean()
    # A sleeve moves with the arm inside it. With weights of its own it stays behind when the arm goes up, and the arm comes through.
    piece = pieces(faces, uvs)
    full = smooth(fan, faces, full)
    body, shirt = (np.unique(np.concatenate(piece[k])) for k in (BODY, SHIRT))
    for v in shirt:
        on_arm = np.clip((abs(fan[v, 0]) - 0.20) / 0.10, 0, 1)
        if on_arm > 0:
            away = np.linalg.norm(fan[body] - fan[v], axis=1)
            near = np.argsort(away)[:6]
            share = 1 / (away[near] + 0.01)
            full[v] = (1 - on_arm) * full[v] + on_arm * (share[:, None] * full[body[near]]).sum(0) / share.sum()
    idx = np.argsort(-full, axis=1)[:, :4]
    wgt = np.take_along_axis(full, idx, 1)
    wgt /= wgt.sum(1, keepdims=True)
    for v in range(len(fan)):
        a = qrot(q[:, idx[v]], np.broadcast_to(fan[v], (len(q), 4, 3))) + t[:, idx[v]]
        err[v] = np.linalg.norm((a * wgt[v][None, :, None]).sum(1) - p[:, v], axis=1).mean()
    return idx, wgt, fit.mean(), err.mean()
