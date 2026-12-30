"""Bake the motions of the crowd fans (issue: fans sat like statues and tilted their heads together).

  1. UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_export.py -unattended -nullrhi
  2. blender -b --factory-startup -P Tools/blender_crowd_motion.py [-- --preview]
  3. blender -b --factory-startup -P Tools/blender_crowd_people.py
  4. UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_motion.py -unattended
  5. UnrealEditor.exe SoccerGame.uproject -nullrhi -nosplash -unattended -nosound -ExecCmds="py C:/Projects/soccer-game/Tools/ue_crowd_people.py"

Reads Saved/CrowdWork/src, writes Saved/CrowdWork/out:
  T_CrowdBones.exr   two texels per bone (turn as xyzw, then place in cm) by one row per frame, 30 a second, Unreal axes
  crowd_motion.json  the clip table, in the order of ASoccerCrowdSection::EClip, and the joints at rest
and Saved/CrowdWork/skin.npz, the weights Tools/blender_crowd_people.py builds the people on.
Bones, not points: long clips stay small, the light follows the body, and the head can turn to the ball.
"""
import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
import numpy as np

from crowd_clips import FPS, build
from crowd_preview import Stage
from crowd_rig import B, BONES, PARENT, fk, load_fan, load_motion, load_vat, skin_matrices
from crowd_skin import HIPS_REST, solve

WORK = os.path.join(os.path.dirname(HERE), "Saved", "CrowdWork").replace("\\", "/")
SRC, OUT = WORK + "/src", WORK + "/out"


def save_exr(name, data):
    """data: (rows, columns, 4), row 0 at the top of the picture."""
    h, w = data.shape[:2]
    img = bpy.data.images.new(name, w, h, alpha=True, float_buffer=True)
    img.colorspace_settings.name = "Non-Color"
    img.alpha_mode = "CHANNEL_PACKED"
    img.pixels.foreach_set(data[::-1].astype(np.float32).ravel())
    img.filepath_raw, img.file_format, img.use_half_precision = "%s/%s.exr" % (OUT, name), "OPEN_EXR", False
    img.save()


def check(rest, name, m, info):
    """What the eye would catch: a loop that jumps, feet that slide, a hand faster than a hand."""
    _, p = fk(rest, m)
    v = np.linalg.norm(np.diff(p, axis=0), axis=-1) * FPS
    feet = [B["LeftFoot"], B["RightFoot"]]
    slide = np.ptp(p[:, feet, :2], axis=0).max() * 100
    seam = np.linalg.norm(p[0] - p[-1], axis=-1).max() * FPS if info["kind"] != "move" else 0.0
    print("CROWD %-13s %-5s %4d frames, fastest joint %.1f m/s, over the seam %.1f m/s, feet slide %.1f cm" % (name, info["kind"], len(m), v.max(), seam, slide))
    assert slide < 0.5, name + ": the feet slide"
    assert seam <= v.max() * 1.25 + 0.05, name + ": the loop jumps"


def main():
    os.makedirs(OUT, exist_ok=True)
    motions = {}
    for path in sorted(glob.glob(SRC + "/A_XBot_*.fbx")):
        rest, motions[os.path.basename(path)[7:-4]] = load_motion(path)
    rest = rest + np.array([0, 0, HIPS_REST])
    fan, faces, uvs = load_fan(SRC)
    cache = WORK + "/skin.npz"
    sources = [SRC + "/" + n for n in os.listdir(SRC)] + [HERE + "/crowd_skin.py"]
    if os.path.exists(cache) and os.path.getmtime(cache) > max(map(os.path.getmtime, sources)):
        c = np.load(cache)
        idx, wgt = c["idx"], c["wgt"]
    else:
        idx, wgt, fit, err = solve(rest, fan, faces, uvs, load_vat(SRC), motions)
        print("CROWD skin solved, %.2f cm off on average, %.2f cm once the clothes are evened out" % (fit * 100, err * 100))
        assert fit < 0.012, "the skin does not fit the recorded poses"
        np.savez(cache, idx=idx, wgt=wgt)
    clips = build(rest, motions)

    rows, table, at = [], [], 0
    flip = np.array([1, -1, 1])                          # Unreal's Y is Blender's -Y
    for name, (m, info) in clips.items():
        check(rest, name, m, info)
        q, t = skin_matrices(rest, m)
        for f in range(1, len(q)):                       # neighbours on one side, so the shader can mix them
            q[f][np.sum(q[f] * q[f - 1], -1) < 0] *= -1
        block = np.zeros((len(m), len(BONES) * 2, 4))
        block[:, 0::2] = np.stack([-q[..., 1], q[..., 2], -q[..., 3], q[..., 0]], -1)
        block[:, 1::2, :3] = t * 100 * flip
        block[:, 1::2, 3] = 1
        rows.append(block)
        table.append(dict(name=name, start=at, frames=len(m), **info))
        at += len(m)
    save_exr("T_CrowdBones", np.concatenate(rows))
    joint = lambda n: (rest[B[n]] * 100 * flip).round(3).tolist()
    with open(OUT + "/crowd_motion.json", "w", encoding="utf-8") as handle:
        json.dump(dict(fps=FPS, rows=at, joints=[(rest[b] * 100 * flip).round(3).tolist() + [PARENT[b]] for b in range(len(BONES))], neck=B["Neck"], first_leg=B["LeftUpLeg"], head=B["Head"], neck_joint=joint("Neck"), head_joint=joint("Head"), clips=table), handle, indent=1)
    print("CROWD baked %d clips, %d rows, %.0f s of motion" % (len(table), at, at / FPS))

    if "--preview" in sys.argv:
        stage = Stage(fan, faces, uvs, idx, wgt, SRC, (230, 290))
        for name, (m, info) in clips.items():
            q, t = skin_matrices(rest, m)
            sheet = []
            for yaw in (-20, 75):
                stage.view(yaw, (0, -0.15, 0.72) if info["kind"] == "sit" else (0, -0.2, 1.05), 2.6 if info["kind"] == "sit" else 4.0)
                sheet.append([stage.shot(q[f], t[f], OUT + "/_shot.png") for f in np.linspace(0, len(m) - 1, 8).astype(int)])
            Stage.sheet(sheet, "%s/preview_%s.png" % (OUT, name))


main()
