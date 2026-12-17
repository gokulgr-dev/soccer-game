"""Compile BP_AudioDirector from disk in a fresh commandlet (no editor dirty state)."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    audio.log("loaded %s" % bp.get_path_name())
    audio.BEL.compile_blueprint(bp)
    audio.log("compile status %s" % bp.get_editor_property("status"))


if __name__ == "__main__":
    main()