"""SEN-106: Enhanced Input assets for the player controls, and the selection ring material.

Run headless with the editor CLOSED:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_controls_setup.py

Safe to rerun: actions and the mapping context are rewritten in place, not duplicated.
ASoccerPlayerController loads these by path (/Game/Input/...), so don't rename them.

  Action               Type    Keyboard  Gamepad
  IA_Move              Axis2D  WASD / arrows   left stick (radial dead zone)
  IA_Sprint            Bool    Shift     RT
  IA_Walk              Bool    Left Ctrl  - (tilt the stick a little)
  IA_Pass              Bool    E         A (face bottom)
  IA_Shoot             Bool    Space     B (face right), hold to charge
  IA_Tackle            Bool    Q         X (face left)
  IA_AggressiveTackle  Bool    F         Y (face top), Phase 3 (SEN-112)
  IA_Switch            Bool    Tab       LB
  IA_Taunt             Bool    T         R3, Phase 3 (SEN-114), only near a touchline
  IA_Look              Axis2D  Mouse     -
  IA_LookStick         Axis2D  -         right stick (radial dead zone)
  IA_Camera            Bool    C         D-pad up, behind the player or broadcast

IA_Move's X is right and Y is forward (away from the camera), the usual Enhanced Input layout.
M_PlayerRing (Content/Gameplay): deferred decal, an emissive yellow ring for ASoccerCharacter::SelectionRing.
"""
import unreal

EAL = unreal.EditorAssetLibrary
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
INPUT = "/Game/Input"
GAMEPLAY = "/Game/Gameplay"

ACTIONS = {
    # name: (value type, [(key, modifiers)])  modifiers: "neg" (negate), "swz" (swap X/Y), "dz" (radial dead zone)
    "IA_Move": (unreal.InputActionValueType.AXIS2D, [
        ("D", []), ("A", ["neg"]), ("W", ["swz"]), ("S", ["swz", "neg"]),
        ("Right", []), ("Left", ["neg"]), ("Up", ["swz"]), ("Down", ["swz", "neg"]),
        ("Gamepad_Left2D", ["dz"]),
    ]),
    "IA_Sprint": (unreal.InputActionValueType.BOOLEAN, [("LeftShift", []), ("Gamepad_RightTrigger", [])]),
    "IA_Walk": (unreal.InputActionValueType.BOOLEAN, [("LeftControl", [])]),
    "IA_Pass": (unreal.InputActionValueType.BOOLEAN, [("E", []), ("Gamepad_FaceButton_Bottom", [])]),
    "IA_Shoot": (unreal.InputActionValueType.BOOLEAN, [("SpaceBar", []), ("Gamepad_FaceButton_Right", [])]),
    "IA_Tackle": (unreal.InputActionValueType.BOOLEAN, [("Q", []), ("Gamepad_FaceButton_Left", [])]),
    "IA_AggressiveTackle": (unreal.InputActionValueType.BOOLEAN, [("F", []), ("Gamepad_FaceButton_Top", [])]),
    "IA_Switch": (unreal.InputActionValueType.BOOLEAN, [("Tab", []), ("Gamepad_LeftShoulder", [])]),
    "IA_Taunt": (unreal.InputActionValueType.BOOLEAN, [("T", []), ("Gamepad_RightThumbstick", [])]),
    "IA_Look": (unreal.InputActionValueType.AXIS2D, [("Mouse2D", [])]),
    "IA_LookStick": (unreal.InputActionValueType.AXIS2D, [("Gamepad_Right2D", ["dz"])]),
    "IA_Camera": (unreal.InputActionValueType.BOOLEAN, [("C", []), ("Gamepad_DPad_Up", [])]),
}


def save(asset):
    assert EAL.save_loaded_asset(asset, only_if_is_dirty=False), "save failed: " + asset.get_path_name()


def get_or_create(name, path, cls, factory):
    full = "%s/%s" % (path, name)
    if EAL.does_asset_exist(full):
        return unreal.load_asset(full)
    return ASSET_TOOLS.create_asset(name, path, cls, factory)


def modifier(kind, outer):
    if kind == "neg":
        return unreal.new_object(unreal.InputModifierNegate, outer)
    if kind == "swz":
        m = unreal.new_object(unreal.InputModifierSwizzleAxis, outer)
        m.set_editor_property("order", unreal.InputAxisSwizzle.YXZ)
        return m
    if kind == "dz":
        m = unreal.new_object(unreal.InputModifierDeadZone, outer)
        m.set_editor_property("lower_threshold", 0.2)
        m.set_editor_property("type", unreal.DeadZoneType.RADIAL)
        return m
    raise ValueError(kind)


def build_input():
    actions = {}
    for name, (value_type, _) in ACTIONS.items():
        a = get_or_create(name, INPUT, unreal.InputAction, unreal.InputAction_Factory())
        a.set_editor_property("value_type", value_type)
        save(a)
        actions[name] = a

    imc = get_or_create("IMC_Soccer", INPUT, unreal.InputMappingContext, unreal.InputMappingContext_Factory())
    mappings = []
    for name, (_, keys) in ACTIONS.items():
        for key_name, mods in keys:
            m = unreal.EnhancedActionKeyMapping()
            m.set_editor_property("action", actions[name])
            key = unreal.Key()
            key.import_text(key_name)
            assert key.export_text() == key_name, "unknown key " + key_name
            m.set_editor_property("key", key)
            m.set_editor_property("modifiers", [modifier(k, imc) for k in mods])
            mappings.append(m)
    # 5.7+ keeps the mappings in DefaultKeyMappings (the old Mappings array is deprecated).
    data = imc.get_editor_property("default_key_mappings")
    data.set_editor_property("mappings", mappings)
    imc.set_editor_property("default_key_mappings", data)
    save(imc)

    got = imc.get_editor_property("default_key_mappings").get_editor_property("mappings")
    assert len(got) == len(mappings), "IMC_Soccer kept %d of %d mappings" % (len(got), len(mappings))
    for m in got:
        assert m.get_editor_property("action") is not None, "mapping without an action"
        assert m.get_editor_property("key").export_text() not in ("", "None"), "mapping without a key"
    unreal.log("SEN106 IMC_Soccer: %d mappings for %d actions" % (len(got), len(actions)))


def build_ring():
    if EAL.does_asset_exist(GAMEPLAY + "/M_PlayerRing"):
        return  # built once; rebuilding it crashes UnrealEditor-Cmd (MaterialEditor) and the ring never changes
    f = unreal.MaterialFactoryNew()
    mat = get_or_create("M_PlayerRing", GAMEPLAY, unreal.Material, f)
    MEL.delete_all_material_expressions(mat)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

    def node(cls, x, y):
        return MEL.create_material_expression(mat, cls, x, y)

    # Opacity = saturate(1 - |distance(uv, 0.5) - 0.42| * 20): a ring about 0.1 UV wide near the decal's edge.
    uv = node(unreal.MaterialExpressionTextureCoordinate, -900, 0)
    centre = node(unreal.MaterialExpressionConstant2Vector, -900, 150)
    centre.set_editor_property("r", 0.5)
    centre.set_editor_property("g", 0.5)
    dist = node(unreal.MaterialExpressionDistance, -700, 50)
    MEL.connect_material_expressions(uv, "", dist, "A")
    MEL.connect_material_expressions(centre, "", dist, "B")
    sub = node(unreal.MaterialExpressionSubtract, -550, 50)
    sub.set_editor_property("const_b", 0.42)
    MEL.connect_material_expressions(dist, "", sub, "A")
    ab = node(unreal.MaterialExpressionAbs, -400, 50)
    MEL.connect_material_expressions(sub, "", ab, "")
    mul = node(unreal.MaterialExpressionMultiply, -250, 50)
    mul.set_editor_property("const_b", 20.0)
    MEL.connect_material_expressions(ab, "", mul, "A")
    inv = node(unreal.MaterialExpressionOneMinus, -100, 50)
    MEL.connect_material_expressions(mul, "", inv, "")
    sat = node(unreal.MaterialExpressionSaturate, 50, 50)
    MEL.connect_material_expressions(inv, "", sat, "")
    MEL.connect_material_property(sat, "", unreal.MaterialProperty.MP_OPACITY)

    colour = node(unreal.MaterialExpressionConstant3Vector, -250, -200)
    colour.set_editor_property("constant", unreal.LinearColor(1.0, 0.8, 0.1, 1.0))
    glow = node(unreal.MaterialExpressionMultiply, 50, -200)
    glow.set_editor_property("const_b", 4.0)
    MEL.connect_material_expressions(colour, "", glow, "A")
    MEL.connect_material_property(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)
    MEL.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    MEL.recompile_material(mat)
    save(mat)
    assert MEL.get_num_material_expressions(mat) == 10, "M_PlayerRing graph incomplete"
    unreal.log("SEN106 M_PlayerRing built")


build_input()
build_ring()
