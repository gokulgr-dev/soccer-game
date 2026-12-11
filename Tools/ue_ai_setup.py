"""SEN-107: create /Game/Gameplay/AI/DA_Formation_2_2 (keeper, 2 defenders, 2 forwards).
Run headless: UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_ai_setup.py
The USoccerFormation defaults already are the 2-2, so the asset only exists to be tuned in the editor.
"""
import unreal

PATH = "/Game/Gameplay/AI"
NAME = "DA_Formation_2_2"
eal = unreal.EditorAssetLibrary

if not eal.does_asset_exist(PATH + "/" + NAME):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    asset = tools.create_asset(NAME, PATH, unreal.SoccerFormation, unreal.DataAssetFactory())
    assert asset, "failed to create " + NAME
    assert eal.save_asset(PATH + "/" + NAME), "failed to save " + NAME
asset = eal.load_asset(PATH + "/" + NAME)
assert len(asset.get_editor_property("slots")) == 5, "DA_Formation_2_2 should have 5 slots"
unreal.log("AI_SETUP done: " + PATH + "/" + NAME)
