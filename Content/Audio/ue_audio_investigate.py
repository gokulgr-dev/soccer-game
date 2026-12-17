"""Investigate BP_AudioDirector disk vs editor state (no saves)."""
import os
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal

PROJECT = r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game"
DISK = os.path.join(PROJECT, "Content", "Audio", "BP_AudioDirector.uasset")


def main():
    if os.path.isfile(DISK):
        st = os.stat(DISK)
        audio.log("disk path %s" % DISK)
        audio.log("disk bytes %s mtime %s" % (st.st_size, st.st_mtime))
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    try:
        audio.log("editor status %s" % bp.get_editor_property("status"))
    except Exception as exc:
        audio.log("status unreadable %s" % exc)
    try:
        dirty = unreal.EditorAssetLibrary.delete_loaded_asset  # noop check
        audio.log("package %s" % bp.get_outermost().get_name())
    except Exception as exc:
        audio.log("package %s" % exc)
    modes = [m for m in dir(unreal) if "Reload" in m or "reload" in m.lower()]
    audio.log("reload symbols %s" % modes)
    if hasattr(unreal, "ReloadPackagesInteractionMode"):
        audio.log("modes %s" % list(unreal.ReloadPackagesInteractionMode))


if __name__ == "__main__":
    main()