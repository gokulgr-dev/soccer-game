import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def main():
    audio.log([m for m in dir(unreal.BlueprintEditorLibrary) if "node" in m.lower() or "remove" in m.lower() or "delete" in m.lower()])


if __name__ == "__main__":
    main()