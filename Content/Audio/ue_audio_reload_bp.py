import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    path = "/Game/Audio/BP_AudioDirector"
    try:
        unreal.EditorAssetLibrary.reload_asset(path)
        audio.log("reloaded %s" % path)
    except Exception as exc:
        audio.log("reload failed: %s" % exc)
    bp = unreal.load_asset(path)
    audio.compile_ok(bp, "after reload")


if __name__ == "__main__":
    main()