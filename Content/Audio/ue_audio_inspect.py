"""Inspect audio assets and blueprint compile state without PIE."""
import sys

sys.path.insert(0, r"C:\Users\Asmita\Desktop\SoccerGamev1\soccer-game\Content\Audio")
import ue_audio_setup as audio

import unreal


def inspect():
    bp = unreal.load_asset("/Game/Audio/BP_AudioDirector")
    audio.compile_ok(bp, "inspect")
    crowd = unreal.load_asset("/Game/Audio/Mix/SC_Crowd")
    sfx = unreal.load_asset("/Game/Audio/Mix/SC_SFX")
    master = unreal.load_asset("/Game/Audio/Mix/SC_Master")
    for label, asset in (("master", master), ("sfx", sfx), ("crowd", crowd)):
        props = asset.get_editor_property("properties")
        vol = props.get_editor_property("volume")
        parent = asset.get_editor_property("parent_class")
        audio.log("%s volume %.2f parent %s" % (label, vol, parent.get_name() if parent else "none"))
    for name in ("SM_WhistleDuckShort", "SM_WhistleDuckLong"):
        mix = unreal.load_asset("/Game/Audio/Mix/%s" % name)
        audio.log(
            "%s duration %.2f fade in %.2f fade out %.2f"
            % (
                name,
                mix.get_editor_property("duration"),
                mix.get_editor_property("fade_in_time"),
                mix.get_editor_property("fade_out_time"),
            )
        )
        adj = mix.get_editor_property("sound_class_effects")[0]
        audio.log("%s crowd adjuster %.2f" % (name, adj.get_editor_property("volume_adjuster")))
    att = unreal.load_asset("/Game/Audio/Mix/ATT_Player")
    try:
        audio.log("ATT_Player extents %s" % (att.get_editor_property("attenuation_shape_extents"),))
    except Exception as exc:
        audio.log("ATT_Player extents unavailable %s" % exc)
    for name, func in (("AN_MS_Kick", "PlayKick"), ("AN_MS_Pass", "PlayPass"), ("AN_MS_Fall", "PlayFall")):
        notify = unreal.load_asset("/Game/Audio/Notifies/%s" % name)
        audio.compile_ok(notify, name)
        audio.log("notify %s ok -> %s" % (name, func))
    if audio.BEL.find_graph(bp, "BindCrowdWhenReady") is None:
        audio.log("WARNING BindCrowdWhenReady missing")
    else:
        audio.log("BindCrowdWhenReady present")
    audio.log("saved inspect only")


if __name__ == "__main__":
    inspect()