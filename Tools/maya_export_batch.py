"""Export every shot in Tools/maya_batch1.json, only the rigs it needs, then check each clip's source FBX exists.

Usage:  mayapy Tools/maya_export_batch.py [--jobs 4] [SH01 SH07 ...]     (default: every shot with a rig)

Runs maya_export.py once per shot (several shots in parallel, each in its own mayapy process).
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SHOTS_DIR = "C:/Projects/soccer-game-ref/Soccer06_SPLIT_SHOTS/SPLIT_SHOTS"
OUT = os.path.join(ROOT, "Exports", "Anim")


def main():
    args = sys.argv[1:]
    jobs = int(args[args.index("--jobs") + 1]) if "--jobs" in args else 4
    wanted = [a for a in args if a.startswith("SH")]
    clips = json.load(open(os.path.join(HERE, "maya_batch1.json")))["clips"]

    rigs = {}
    for c in clips:
        if c["rig"] and (not wanted or c["shot"] in wanted):
            rigs.setdefault(c["shot"], set()).add(c["rig"])

    def run(shot):
        mb = "%s/Soccer06_%s.mb" % (SHOTS_DIR, shot)
        cmd = [sys.executable, os.path.join(HERE, "maya_export.py"), mb, OUT, "--rigs", ",".join(sorted(rigs[shot]))]
        p = subprocess.run(cmd, capture_output=True, text=True)
        lines = [l for l in p.stdout.splitlines() if l.startswith("EXPORTED")]
        print("%s: %d exported, exit %d" % (shot, len(lines), p.returncode), flush=True)
        for l in lines:
            print("  " + l, flush=True)
        if p.returncode:
            print(p.stderr[-2000:], flush=True)
        return p.returncode

    with ThreadPoolExecutor(jobs) as pool:
        failed = [s for s, rc in zip(sorted(rigs), pool.map(run, sorted(rigs))) if rc]

    missing = [c["src"] for c in clips if (not wanted or c["shot"] in wanted)
               and not os.path.exists(os.path.join(OUT, c["char"], c["src"] + ".fbx"))]
    print("FAILED shots: %s" % (failed or "none"))
    print("MISSING sources: %s" % (sorted(set(missing)) or "none"))
    sys.exit(1 if failed or missing else 0)


main()
