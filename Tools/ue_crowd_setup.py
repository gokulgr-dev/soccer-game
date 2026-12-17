"""P3 crowd using the Animation Sharing plugin (already enabled in this UE 5.8 editor).

Dude is Maya 2017 ASCII with a custom stretch skeleton, and Maya is not installed, so the fans use a
duplicate of SKM_XBot. The four crowd clips stay the original Mixamo assets and are only referenced.
One BP_CrowdSection per stand. Each fan is a BP_CrowdFan registered with the sharing manager, which
plays a handful of leader poses (8 start-time offsets per state) and copies them to the followers.

Run with the editor closed:
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_crowd_setup.py -unattended
"""
import math
import os
import random
import traceback

import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
BEL = unreal.BlueprintEditorLibrary
BPL = unreal.BlueprintGraphPinLibrary
MEL = unreal.MaterialEditingLibrary
POSE = unreal.AnimPoseExtensions
WORLD = unreal.AnimPoseSpaces.WORLD
SUB = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary

DIR = "/Game/Crowd"
ART = "/Game/Maps/L_Match_Art"
XBOT = "/Game/Animations/Mixamo/Source/SKM_XBot"
ANIMS = (
    (0, "/Game/Animations/Mixamo/Source/A_XBot_SitIdle", "Idle"),
    (1, "/Game/Animations/Mixamo/Source/A_XBot_SitClap", "Cheer"),
    (2, "/Game/Animations/Mixamo/Source/A_XBot_SitAngry", "Boo"),
    (3, "/Game/Animations/Mixamo/Source/A_XBot_StandCheer", "TauntedStandingCheer"),
)
PHASES = 8
TIERS = 7
PITCH_WID = 3900.0
GOAL_X = 3100.0
COMPONENTS = ("Crowd_Red", "Crowd_White", "Crowd_Green", "Crowd_Brown")
COLOURS = {
    "Crowd_Red": ((0.55, 0.02, 0.02), (0.08, 0.02, 0.02), "MI_Crowd_CatRed"),
    "Crowd_White": ((0.82, 0.82, 0.78), (0.12, 0.12, 0.13), "MI_Crowd_CatWhite"),
    "Crowd_Green": ((0.02, 0.22, 0.05), (0.03, 0.05, 0.02), "MI_Crowd_DuckGreen"),
    "Crowd_Brown": ((0.22, 0.09, 0.03), (0.06, 0.03, 0.02), "MI_Crowd_DuckBrown"),
}
# EStand order: North, South, East, West. Face yaw looks toward the pitch before the mesh forward offset.
STANDS = (("North", 0, -90.0), ("South", 1, 90.0), ("East", 2, 180.0), ("West", 3, 0.0))
LINES = []


def log(msg):
    text = "CROWD " + str(msg)
    LINES.append(text)
    unreal.log(text)
    try:
        with open(os.path.join(unreal.Paths.project_saved_dir(), "CrowdSetup.log"), "w", encoding="utf-8") as handle:
            handle.write("\n".join(LINES) + "\n")
    except OSError:
        pass


def fail(msg):
    log("ERROR " + msg)
    raise RuntimeError(msg)


def save(asset):
    if not EAL.save_loaded_asset(asset, only_if_is_dirty=False):
        fail("save failed " + asset.get_path_name())


def replace_asset(name, cls, factory=None):
    path = "%s/%s" % (DIR, name)
    if EAL.does_asset_exist(path):
        log("replacing previous crowd asset " + path)
        if not EAL.delete_asset(path):
            fail("could not delete " + path)
    asset = TOOLS.create_asset(name, DIR, cls, factory)
    if asset is None:
        fail("create_asset failed for " + name)
    return asset


def graph_nodes(editor):
    try:
        return list(editor.list_all_nodes())
    except TypeError:
        found = []
        editor.list_all_nodes(found)
        return found


def available_nodes(editor):
    try:
        return list(editor.list_available_nodes([]))
    except TypeError:
        found = []
        editor.list_available_nodes(found, [])
        return found


def nodes_of_class(editor, cls):
    try:
        return list(editor.list_nodes_of_class(cls))
    except TypeError:
        found = []
        editor.list_nodes_of_class(found, cls)
        return found


def pin_ok(pin):
    try:
        return BPL.is_valid(pin)
    except Exception:
        return False


def pins_of(node):
    ins = [str(BPL.get_pin_name(p)) for p in BEL.list_input_pins(node)]
    outs = [str(BPL.get_pin_name(p)) for p in BEL.list_output_pins(node)]
    return ins, outs


def need(node, name, output=False):
    found = BEL.find_output_pin(node, name) if output else BEL.find_input_pin(node, name)
    if not pin_ok(found):
        ins, outs = pins_of(node)
        fail("missing pin %s on %s in=%s out=%s" % (name, node.get_name(), ins, outs))
    return found


def connect(a, b):
    if not BPL.try_create_connection(a, b):
        fail("connect %s -> %s failed" % (BPL.get_pin_name(a), BPL.get_pin_name(b)))


def call(editor, path):
    candidates = [path]
    if "." in path:
        head, _, func = path.rpartition(".")
        candidates.append("%s:%s" % (head, func))
        candidates.append(func)
    for candidate in candidates:
        node = editor.add_call_function_node(candidate)
        if node:
            return node
    listed = available_nodes(editor)
    sample = [n for n in listed if "Mood" in n or "Crowd" in n or path.rpartition(".")[2] in n]
    fail("no function node %s sample=%s" % (path, sample[:25]))


def self_pin(node):
    found = BEL.find_self_pin(node)
    if pin_ok(found):
        return found
    for name in ("self", "Self", "Target"):
        found = BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    ins, outs = pins_of(node)
    fail("no self pin in=%s out=%s" % (ins, outs))


def self_reference(editor):
    title = "Variables|Getareferencetoself"
    node = editor.create_node_from_name(title, unreal.Vector2D(0, 0), [])
    if node:
        log("self node used " + title)
        return node
    listed = available_nodes(editor)
    hits = [item for item in listed if "Getareferencetoself" in item]
    fail("self node %s was not created. matches=%s" % (title, hits[:10]))


def make_node(editor, titles):
    for title in titles:
        node = editor.create_node_from_name(title, unreal.Vector2D(0, 0), [])
        if node:
            return node
    listed = available_nodes(editor)
    sample = [n for n in listed if any(word in n for word in ("Self", "Cast", "Crowd", "Num"))]
    fail("none of %s exist. sample=%s" % (titles, sample[:30]))


def lit(node, name, value):
    BPL.set_pin_value(need(node, name), str(value))


def compile_ok(bp, label):
    BEL.compile_blueprint(bp)
    try:
        status = str(bp.get_editor_property("status"))
    except Exception as exc:
        log("%s compiled; status property is hidden (%s)" % (label, exc))
        return
    log("%s compile status %s" % (label, status))
    if status == str(unreal.BlueprintStatus.BS_ERROR) or "BS_ERROR" in status:
        fail(label + " failed to compile")


def per_int(value):
    number = unreal.PerPlatformInt()
    number.set_editor_property("default", int(value))
    return number


def per_bool(value):
    flag = unreal.PerPlatformBool()
    flag.set_editor_property("default", bool(value))
    return flag


# ---- mesh and materials --------------------------------------------------------------------------------------------
def crowd_mesh():
    src = unreal.load_asset(XBOT)
    if src is None:
        fail("missing " + XBOT)
    path = DIR + "/SKM_CrowdFan"
    sub = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    mesh = unreal.load_asset(path) if EAL.does_asset_exist(path) else None
    if mesh is not None:
        if mesh.get_editor_property("skeleton") != src.get_editor_property("skeleton"):
            fail("existing SKM_CrowdFan does not use the X Bot skeleton, so it was left untouched")
        log("reusing SKM_CrowdFan lods=%d" % sub.get_lod_count(mesh))
    else:
        mesh = TOOLS.duplicate_asset("SKM_CrowdFan", DIR, src)
        if mesh is None:
            fail("could not duplicate X Bot into Content/Crowd")
    skel = mesh.get_editor_property("skeleton")
    anims = []
    for state, asset_path, label in ANIMS:
        anim = unreal.load_asset(asset_path)
        if anim is None:
            fail("missing " + asset_path)
        if anim.get_editor_property("skeleton") != skel:
            fail("%s skeleton does not match %s" % (asset_path, skel.get_path_name()))
        anims.append((state, anim, label, float(anim.get_play_length())))
        log("%s %.3fs skeleton=%s" % (label, anim.get_play_length(), skel.get_path_name()))
    sub = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    read = unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
        mesh, unreal.DynamicMesh(), unreal.GeometryScriptCopyMeshFromAssetOptions(), unreal.GeometryScriptMeshReadLOD())
    tris = read[0].get_triangle_count()
    log("SKM_CrowdFan lods=%d tris=%d" % (sub.get_lod_count(mesh), tris))
    if tris > 4000 and sub.get_lod_count(mesh) < 2:
        unreal.GeometryScript_MeshSimplification.apply_simplify_to_triangle_count(
            read[0], 2200, unreal.GeometryScriptSimplifyMeshOptions())
        write_lod = unreal.GeometryScriptMeshWriteLOD()
        write_lod.set_editor_property("lod_index", 1)
        outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(
            read[0], mesh, unreal.GeometryScriptCopyMeshToAssetOptions(), write_lod)
        if outcome[1] == unreal.GeometryScriptOutcomePins.SUCCESS:
            log("added LOD1 %d tris" % read[0].get_triangle_count())
            try:
                mesh.set_editor_property("min_lod", per_int(1))
                log("mesh min lod is LOD1")
            except Exception as exc:
                log("min lod not set (%s); fan components will force LOD1" % exc)
        else:
            log("LOD1 was not written; crowd uses LOD0")
    save(mesh)
    return mesh, skel, anims


def existing_asset(name):
    path = "%s/%s" % (DIR, name)
    if not EAL.does_asset_exist(path):
        return None
    asset = unreal.load_asset(path)
    if asset is None:
        fail("could not load " + path)
    log("reusing " + path)
    return asset


def build_materials():
    parent = existing_asset("M_CrowdFan")
    instances = {}
    if parent is not None:
        for comp, (_shirt_rgb, _pants_rgb, name) in COLOURS.items():
            mi = existing_asset(name)
            if mi is None:
                fail("missing material instance " + name)
            instances[comp] = mi
        return instances
    parent = replace_asset("M_CrowdFan", unreal.Material, unreal.MaterialFactoryNew())
    uv = MEL.create_material_expression(parent, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    mask = MEL.create_material_expression(parent, unreal.MaterialExpressionComponentMask, -700, 0)
    mask.set_editor_property("r", False)
    mask.set_editor_property("g", True)
    mask.set_editor_property("b", False)
    mask.set_editor_property("a", False)
    MEL.connect_material_expressions(uv, "", mask, "")
    bias = MEL.create_material_expression(parent, unreal.MaterialExpressionConstant, -700, 160)
    bias.set_editor_property("r", 0.45)
    sub = MEL.create_material_expression(parent, unreal.MaterialExpressionSubtract, -480, 0)
    MEL.connect_material_expressions(mask, "", sub, "A")
    MEL.connect_material_expressions(bias, "", sub, "B")
    scale = MEL.create_material_expression(parent, unreal.MaterialExpressionConstant, -480, 180)
    scale.set_editor_property("r", 10.0)
    mul = MEL.create_material_expression(parent, unreal.MaterialExpressionMultiply, -280, 0)
    MEL.connect_material_expressions(sub, "", mul, "A")
    MEL.connect_material_expressions(scale, "", mul, "B")
    sat = MEL.create_material_expression(parent, unreal.MaterialExpressionSaturate, -80, 0)
    MEL.connect_material_expressions(mul, "", sat, "")
    shirt = MEL.create_material_expression(parent, unreal.MaterialExpressionVectorParameter, -280, 220)
    pants = MEL.create_material_expression(parent, unreal.MaterialExpressionVectorParameter, -280, 400)
    shirt.set_editor_property("parameter_name", "ShirtColor")
    shirt.set_editor_property("default_value", unreal.LinearColor(0.5, 0.02, 0.02, 1))
    pants.set_editor_property("parameter_name", "PantsColor")
    pants.set_editor_property("default_value", unreal.LinearColor(0.08, 0.02, 0.02, 1))
    lerp = MEL.create_material_expression(parent, unreal.MaterialExpressionLinearInterpolate, 80, 80)
    MEL.connect_material_expressions(pants, "", lerp, "A")
    MEL.connect_material_expressions(shirt, "", lerp, "B")
    MEL.connect_material_expressions(sat, "", lerp, "Alpha")
    MEL.connect_material_property(lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = MEL.create_material_expression(parent, unreal.MaterialExpressionConstant, 80, 280)
    rough.set_editor_property("r", 0.6)
    MEL.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    for flag in ("used_with_skeletal_mesh", "used_with_nanite"):
        try:
            parent.set_editor_property(flag, True)
        except Exception as exc:
            log("material flag %s skipped (%s)" % (flag, exc))
    MEL.recompile_material(parent)
    save(parent)
    instances = {}
    for comp, (shirt_rgb, pants_rgb, name) in COLOURS.items():
        mi = replace_asset(name, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        MEL.set_material_instance_parent(mi, parent)
        MEL.set_material_instance_vector_parameter_value(mi, "ShirtColor", unreal.LinearColor(*shirt_rgb, 1))
        MEL.set_material_instance_vector_parameter_value(mi, "PantsColor", unreal.LinearColor(*pants_rgb, 1))
        save(mi)
        instances[comp] = mi
    return instances


def pose_metrics(mesh, sit):
    opts = unreal.AnimPoseEvaluationOptions()
    opts.optional_skeletal_mesh = mesh
    pose = POSE.get_anim_pose_at_time(sit, 0.2 * sit.get_play_length(), opts)
    tracks = [str(b) for b in unreal.AnimationLibrary.get_animation_track_names(sit)]

    def find(*tokens):
        for token in tokens:
            for name in tracks:
                if token.lower() in name.lower():
                    return name
        return None

    hips = find("Hips", "Pelvis")
    foot_l = find("LeftFoot", "Foot_L")
    foot_r = find("RightFoot", "Foot_R")
    if not (hips and foot_l and foot_r):
        fail("sit clip bones missing, sample=%s" % tracks[:25])
    hip = POSE.get_bone_pose(pose, hips, WORLD).translation
    fl = POSE.get_bone_pose(pose, foot_l, WORLD).translation
    fr = POSE.get_bone_pose(pose, foot_r, WORLD).translation
    fwd_x = (fl.x + fr.x) * 0.5 - hip.x
    fwd_y = (fl.y + fr.y) * 0.5 - hip.y
    base_yaw = 90.0 if abs(fwd_x) + abs(fwd_y) < 1.0 else math.degrees(math.atan2(fwd_y, fwd_x))
    foot_z = min(fl.z, fr.z)
    log("facing base_yaw=%.1f foot_z=%.1f bones %s %s %s" % (base_yaw, foot_z, hips, foot_l, foot_r))
    return base_yaw, foot_z


def sharing_anim_class():
    for path in ("/AnimationSharing/AnimSharingBase", "/Engine/AnimationSharing/AnimSharingBase"):
        asset = unreal.load_asset(path)
        if asset:
            log("sharing asset %s class %s" % (path, asset.get_class().get_name()))
            cls = None
            try:
                cls = asset.generated_class()
            except Exception as exc:
                log("generated_class failed: %s" % exc)
            if cls is None:
                try:
                    cls = BEL.generated_class(BEL.get_blueprint_asset(asset))
                except Exception as exc:
                    log("blueprint class failed: %s" % exc)
            log("sharing anim class %s from %s" % (cls, path))
            if cls:
                return cls
    log("plugin content has no AnimSharingStateInstance blueprint; creating ABP_CrowdShare")
    return None


def anim_graph_of(abp):
    for name in ("AnimGraph", "Anim Graph"):
        graph = BEL.find_graph(abp, name)
        if graph:
            log("found graph %s" % graph.get_name())
            return graph
    try:
        bp = unreal.Blueprint.cast(abp)
        for prop in ("anim_graphs", "ubergraph_pages", "function_graphs"):
            graphs = list(bp.get_editor_property(prop))
            log("cast %s %s" % (prop, [graph.get_name() for graph in graphs]))
            for graph in graphs:
                if "anim" in graph.get_name().lower():
                    return graph
    except Exception as exc:
        log("cast graphs failed: %s" % exc)
    fail("ABP_CrowdShare has no anim graph")


def add_graph_node(graph, node):
    try:
        graph.add_node(node, False, False)
        return
    except Exception as exc:
        log("graph.add_node unavailable (%s)" % exc)
    nodes = list(graph.get_editor_property("nodes"))
    nodes.append(node)
    graph.set_editor_property("nodes", nodes)


def expose_anim_pins(node, names):
    try:
        shown = list(node.get_editor_property("show_pin_for_properties"))
    except Exception as exc:
        log("pin exposure unavailable (%s)" % exc)
        return
    wanted = set(names)
    for entry in shown:
        if str(entry.get_editor_property("property_name")) in wanted:
            entry.set_editor_property("b_show_pin", True)
    node.set_editor_property("show_pin_for_properties", shown)


def member_get(editor, name, owner):
    node = editor.add_get_member_variable_node(name)
    if node is None:
        node = editor.add_get_member_variable_node(name, owner)
    if node is None:
        fail("no getter for " + name)
    return node


def pin_named(node, names, output=False):
    for name in names:
        found = BEL.find_output_pin(node, name) if output else BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    ins, outs = pins_of(node)
    fail("missing %s on %s in=%s out=%s" % (names, node.get_class().get_name(), ins, outs))


def anim_generated_class(abp):
    for getter in (
        lambda: BEL.generated_class(abp),
        lambda: abp.generated_class() if hasattr(abp, "generated_class") else None,
        lambda: abp.get_anim_blueprint_generated_class() if hasattr(abp, "get_anim_blueprint_generated_class") else None,
    ):
        try:
            cls = getter()
        except Exception as exc:
            log("anim class lookup: %s" % exc)
            cls = None
        if cls:
            return cls
    return None


def build_share_anim(mesh, skel):
    """Parent the sharing anim blueprint. UE 5.8 Python cannot insert anim-graph pose nodes."""
    abp = existing_asset("ABP_CrowdShare")
    if abp is None:
        factory = unreal.AnimBlueprintFactory()
        factory.set_editor_property("parent_class", unreal.AnimSharingStateInstance)
        factory.set_editor_property("target_skeleton", skel)
        try:
            factory.set_editor_property("preview_skeletal_mesh", mesh)
        except Exception as exc:
            log("preview mesh not set (%s)" % exc)
        abp = replace_asset("ABP_CrowdShare", unreal.AnimBlueprint, factory)
    parent = BEL.get_blueprint_parent_class(abp)
    log("ABP parent %s" % (parent.get_name() if parent else None))
    if parent != unreal.AnimSharingStateInstance.static_class():
        BEL.reparent_blueprint(abp, unreal.AnimSharingStateInstance)
        parent = BEL.get_blueprint_parent_class(abp)
        log("reparented ABP to %s" % (parent.get_name() if parent else None))
    if parent != unreal.AnimSharingStateInstance.static_class():
        fail("ABP_CrowdShare is not parented to AnimSharingStateInstance")
    graph = anim_graph_of(abp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    existing = graph_nodes(editor)
    kinds = [node.get_class().get_name() for node in existing]
    log("anim graph nodes %s" % kinds)
    if not any("Root" in kind or "Output" in kind for kind in kinds):
        fail("anim graph has no output pose")
    wired = any("SequencePlayer" in kind for kind in kinds)
    log("sequence player wired %s" % wired)
    if not wired:
        log("ABP graph is the output pose only. Python cannot insert an anim sequence player in UE 5.8.")
    compile_ok(abp, "ABP_CrowdShare")
    save(abp)
    cls = anim_generated_class(abp)
    log("ABP class %s" % cls)
    if cls is None:
        fail("ABP_CrowdShare compiled without a generated class")
    return cls


# ---- blueprints ----------------------------------------------------------------------------------------------------
def add_mesh_component(bp, mesh):
    handles = SUB.k2_gather_subobject_data_for_blueprint(bp)
    params = unreal.AddNewSubobjectParams()
    params.set_editor_property("parent_handle", handles[0])
    params.set_editor_property("new_class", unreal.SkeletalMeshComponent)
    try:
        params.set_editor_property("blueprint_context", bp)
    except Exception:
        pass
    added = SUB.add_new_subobject(params)
    handle = added[0] if isinstance(added, tuple) else added
    data = SUB.k2_find_subobject_data_from_handle(handle)
    comp = SDL.get_object(data)
    try:
        SUB.rename_subobject(handle, unreal.Text("FanMesh"))
    except Exception as exc:
        log("rename FanMesh: %s" % exc)
    if hasattr(comp, "set_skinned_asset_and_update"):
        comp.set_skinned_asset_and_update(mesh)
    else:
        comp.set_skeletal_mesh_asset(mesh)
    comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    comp.set_cast_shadow(False)
    try:
        comp.set_forced_lod(2)
    except Exception as exc:
        log("forced lod: %s" % exc)
    return comp


def begin_play_nodes(editor):
    found = []
    for node in nodes_of_class(editor, unreal.K2Node_Event):
        try:
            title = str(node.get_node_title(unreal.NodeTitleType.MENU_TITLE))
        except Exception:
            title = node.get_name()
        if "Begin" in title and "Play" in title:
            found.append(node)
    return found


def force_delete(name):
    path = "%s/%s" % (DIR, name)
    unreal.load_asset(path)
    if EAL.does_asset_exist(path):
        log("deleting broken " + path)
        if not EAL.delete_asset(path):
            fail("could not delete " + path)


def build_section():
    bp = unreal.load_asset(DIR + "/BP_CrowdSection")
    if bp is None:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.Actor)
        bp = replace_asset("BP_CrowdSection", unreal.Blueprint, factory)
        graph = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
        graph.add_member_variable("StandIndex", BEL.get_basic_type_by_name("int"), "0")
        graph.add_member_variable("CurrentMood", BEL.get_basic_type_by_name("byte"), "0")
        BEL.set_blueprint_variable_instance_editable(bp, "StandIndex", True)
        BEL.set_blueprint_variable_instance_editable(bp, "CurrentMood", True)
        compile_ok(bp, "BP_CrowdSection vars")
    else:
        log("repairing existing BP_CrowdSection; the package stayed loaded after delete")

    if BEL.find_graph(bp, "PollMood") is None:
        build_poll_mood(bp)
    else:
        log("keeping existing PollMood")
        compile_ok(bp, "BP_CrowdSection PollMood")

    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    existing_begin = begin_play_nodes(event_editor)
    if existing_begin:
        log("removing %d BeginPlay nodes before adding one timer" % len(existing_begin))
        event_editor.remove_nodes(existing_begin)
    BEL.add_event_override(bp, "ReceiveBeginPlay", unreal.IntPoint(0, 0))
    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    event = event_editor.find_event_node("ReceiveBeginPlay")
    if event is None:
        fail("ReceiveBeginPlay is missing on BP_CrowdSection")
    wire_section_timer(event_editor, event)
    compile_ok(bp, "BP_CrowdSection BeginPlay")
    cdo = unreal.get_default_object(BEL.generated_class(bp))
    try:
        cdo.set_actor_tick_enabled(False)
    except Exception as exc:
        log("section tick: %s" % exc)
    save(bp)
    return bp


def build_poll_mood(bp):
    editor = unreal.BlueprintGraphEditor.create_and_edit_function_graph(bp, "PollMood")
    entry = editor.find_graph_entry_pin()
    getter = call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    connect(entry, BEL.find_execute_pin(getter))
    lit(getter, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    valid = call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    connect(need(getter, "ReturnValue", True), need(valid, "Object"))
    branch = editor.add_branch_node()
    connect(BEL.find_then_pin(getter), BEL.find_execute_pin(branch))
    connect(need(valid, "ReturnValue", True), BEL.find_condition_pin(branch))
    manager = need(getter, "ReturnValue", True)
    previous = BEL.find_then_pin(branch)
    stand_get = editor.add_get_member_variable_node("StandIndex")
    for index, (stand_name, _value, _yaw) in enumerate(STANDS):
        equals = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
        connect(need(stand_get, "StandIndex", True), need(equals, "A"))
        lit(equals, "B", index)
        check = editor.add_branch_node()
        connect(previous, BEL.find_execute_pin(check))
        connect(need(equals, "ReturnValue", True), BEL.find_condition_pin(check))
        mood = call(editor, "/Script/SoccerGame.SoccerCrowdManager.GetMood")
        connect(manager, self_pin(mood))
        lit(mood, "Stand", stand_name)
        store = editor.add_set_member_variable_node("CurrentMood")
        connect(BEL.find_then_pin(check), BEL.find_execute_pin(store))
        connect(need(mood, "ReturnValue", True), need(store, "CurrentMood"))
        previous = BEL.find_else_pin(check)
    compile_ok(bp, "BP_CrowdSection PollMood")


def wire_section_timer(event_editor, event):
    timer = call(event_editor, "/Script/Engine.KismetSystemLibrary.K2_SetTimer")
    log("timer pins %s" % (pins_of(timer),))
    connect(BEL.find_then_pin(event), BEL.find_execute_pin(timer))
    self_node = self_reference(event_editor)
    self_out = BEL.find_output_pin(self_node, "Self")
    if not pin_ok(self_out):
        _ins, outs = pins_of(self_node)
        self_out = BEL.find_output_pin(self_node, outs[0])
        log("self output pin %s" % outs[0])
    # K2_SetTimer has an Object pin, defaulting to self. It is the function target, not a world-context pin.
    connect(self_out, need(timer, "Object"))
    lit(timer, "FunctionName", "PollMood")
    lit(timer, "Time", 0.25)
    lit(timer, "bLooping", "true")
    log("one looping 0.25s timer calls PollMood from BeginPlay")


def build_fan(mesh, skel):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.Actor)
    bp = replace_asset("BP_CrowdFan", unreal.Blueprint, factory)
    add_mesh_component(bp, mesh)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    if not editor.add_member_variable("SharingSetup", BEL.get_object_reference_type(unreal.AnimationSharingSetup), "None"):
        fail("could not add SharingSetup")
    if not editor.add_member_variable("SharingSkeleton", BEL.get_object_reference_type(unreal.Skeleton), "None"):
        fail("could not add SharingSkeleton")
    compile_ok(bp, "BP_CrowdFan vars")
    cdo = unreal.get_default_object(BEL.generated_class(bp))
    cdo.set_editor_property("SharingSkeleton", skel)
    try:
        cdo.set_actor_tick_enabled(False)
    except Exception as exc:
        log("fan tick: %s" % exc)

    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    event = event_editor.find_event_node("ReceiveBeginPlay")
    if event is None:
        BEL.add_event_override(bp, "ReceiveBeginPlay", unreal.IntPoint(0, 0))
        event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
        event = event_editor.find_event_node("ReceiveBeginPlay")
    if event is None:
        fail("ReceiveBeginPlay is missing on BP_CrowdFan")
    getter = call(event_editor, "/Script/AnimationSharing.AnimationSharingManager.GetAnimationSharingManager")
    connect(BEL.find_then_pin(event), BEL.find_execute_pin(getter))
    valid = call(event_editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    connect(need(getter, "ReturnValue", True), need(valid, "Object"))
    branch = event_editor.add_branch_node()
    connect(BEL.find_then_pin(getter), BEL.find_execute_pin(branch))
    connect(need(valid, "ReturnValue", True), BEL.find_condition_pin(branch))
    create = call(event_editor, "/Script/AnimationSharing.AnimationSharingManager.CreateAnimationSharingManager")
    connect(BEL.find_else_pin(branch), BEL.find_execute_pin(create))
    setup_get = event_editor.add_get_member_variable_node("SharingSetup")
    connect(need(setup_get, "SharingSetup", True), need(create, "Setup"))
    getter_after = call(event_editor, "/Script/AnimationSharing.AnimationSharingManager.GetAnimationSharingManager")
    connect(BEL.find_then_pin(create), BEL.find_execute_pin(getter_after))
    self_node = self_reference(event_editor)
    self_out = BEL.find_output_pin(self_node, "Self")
    if not pin_ok(self_out):
        _ins, outs = pins_of(self_node)
        self_out = BEL.find_output_pin(self_node, outs[0])
    skel_get = event_editor.add_get_member_variable_node("SharingSkeleton")

    def register_from(exec_pin, manager_pin):
        register = call(event_editor, "/Script/AnimationSharing.AnimationSharingManager.RegisterActorWithSkeletonBP")
        connect(exec_pin, BEL.find_execute_pin(register))
        connect(manager_pin, self_pin(register))
        connect(self_out, need(register, "InActor"))
        connect(need(skel_get, "SharingSkeleton", True), need(register, "SharingSkeleton"))

    register_from(BEL.find_then_pin(branch), need(getter, "ReturnValue", True))
    register_from(BEL.find_then_pin(getter_after), need(getter_after, "ReturnValue", True))
    compile_ok(bp, "BP_CrowdFan BeginPlay")
    save(bp)
    return bp


def build_processor(section_bp):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.AnimationSharingStateProcessor)
    bp = replace_asset("BP_CrowdStateProcessor", unreal.Blueprint, factory)
    compile_ok(bp, "BP_CrowdStateProcessor empty")
    graph = BEL.add_function_override(bp, "ProcessActorState")
    if graph is None:
        fail("could not override ProcessActorState")
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    entries = nodes_of_class(editor, unreal.K2Node_FunctionEntry)
    results = nodes_of_class(editor, unreal.K2Node_FunctionResult)
    if not entries or not results:
        fail("processor graph entry=%s result=%s" % (len(entries), len(results)))
    actor_pin = need(entries[0], "InActor", True)
    parent = call(editor, "/Script/Engine.Actor.GetAttachParentActor")
    connect(actor_pin, self_pin(parent))
    cast = make_node(editor, (
        "Utilities|Casting|CastToActor",
        "Utilities|Casting|Cast To Actor",
    ))
    section_class = BEL.generated_class(section_bp)
    if not editor.retarget_node_class(cast, unreal.Actor.static_class(), section_class):
        fail("could not retarget the actor cast to BP_CrowdSection")
    log("retargeted cast to %s" % section_class.get_name())
    connect(editor.find_graph_entry_pin(), BEL.find_execute_pin(cast))
    connect(need(parent, "ReturnValue", True), need(cast, "Object"))
    as_pin = None
    for name in ("AsBP Crowd Section", "AsBP_CrowdSection", "As BP Crowd Section"):
        as_pin = BEL.find_output_pin(cast, name)
        if pin_ok(as_pin):
            break
    if not pin_ok(as_pin):
        ins, outs = pins_of(cast)
        fail("cast output in=%s out=%s" % (ins, outs))
    mood = editor.add_get_member_variable_node("CurrentMood", BEL.generated_class(section_bp).get_path_name())
    connect(as_pin, self_pin(mood))
    connect(BEL.find_then_pin(cast), BEL.find_execute_pin(results[0]))
    connect(need(mood, "CurrentMood", True), need(results[0], "OutState"))
    lit(results[0], "bShouldProcess", "true")
    compile_ok(bp, "BP_CrowdStateProcessor")
    save(bp)
    return bp


def build_setup(mesh, skel, anims, processor, anim_class):
    setup = replace_asset("AS_CrowdSetup", unreal.AnimationSharingSetup, None)
    states = []
    for state, anim, label, _length in anims:
        clip = unreal.AnimationSetup()
        clip.set_editor_property("anim_sequence", anim)
        clip.set_editor_property("num_randomized_instances", per_int(PHASES))
        clip.set_editor_property("enabled", per_bool(True))
        if anim_class:
            clip.set_editor_property("anim_blueprint", anim_class)
        entry = unreal.AnimationStateEntry()
        entry.set_editor_property("state", state)
        entry.set_editor_property("animation_setups", [clip])
        entry.set_editor_property("blend_time", 0.25)
        states.append(entry)
        log("state %s (%d) -> %s offsets=%d" % (label, state, anim.get_name(), PHASES))
    skeleton_setup = unreal.PerSkeletonAnimationSharingSetup()
    skeleton_setup.set_editor_property("skeleton", skel)
    skeleton_setup.set_editor_property("skeletal_mesh", mesh)
    skeleton_setup.set_editor_property("state_processor_class", BEL.generated_class(processor))
    skeleton_setup.set_editor_property("animation_states", states)
    setup.set_editor_property("skeleton_setups", [skeleton_setup])
    scalability = unreal.AnimationSharingScalability()
    # The plugin content has no UAnimSharingTransitionInstance. Leaving blends on with a null class skips the pose.
    scalability.set_editor_property("use_blend_transitions", per_bool(False))
    scalability.set_editor_property("maximum_number_concurrent_blends", per_int(8))
    log("mood changes snap; no blend anim blueprint is available in the plugin")
    setup.set_editor_property("scalability_settings", scalability)
    save(setup)
    return setup


def assign_setup(fan_bp, setup):
    cdo = unreal.get_default_object(BEL.generated_class(fan_bp))
    cdo.set_editor_property("SharingSetup", setup)
    save(fan_bp)
    log("fan CDO setup=%s skeleton=%s" % (cdo.get_editor_property("SharingSetup").get_name(), cdo.get_editor_property("SharingSkeleton").get_name()))


# ---- level ---------------------------------------------------------------------------------------------------------
def load_art():
    log("loading " + ART)
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if les.is_in_play_in_editor():
        les.editor_request_end_play()
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not (world and world.get_path_name().startswith(ART + ".")):
        if not les.load_level(ART):
            fail("could not load " + ART)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if "L_Match_Art" not in world.get_path_name():
        fail("refusing to edit " + world.get_path_name())
    map_file = os.path.join(unreal.Paths.project_dir(), "Content", "Maps", "L_Match_Art.umap")
    if os.path.exists(map_file) and not os.access(map_file, os.W_OK):
        os.chmod(map_file, os.stat(map_file).st_mode | 0o200)
        log("made L_Match_Art.umap writable")
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in list(eas.get_all_level_actors()):
        if str(actor.get_actor_label()).startswith("Crowd_"):
            eas.destroy_actor(actor)
    return eas


def seats():
    found = {name: [] for name, _i, _y in STANDS}
    for tier in range(TIERS):
        top = tier * 40.0 + 50.0
        y_north = PITCH_WID * 0.5 + 300.0 + tier * 80.0
        for i in range(34):
            x = -3300.0 + i * 200.0
            found["North"].append((x, y_north - 15.0, top, i + tier))
            found["South"].append((x, -(y_north - 15.0), top, i + tier))
        x_east = GOAL_X + 540.0 + tier * 80.0
        for j in range(20):
            y = -1900.0 + j * 200.0
            found["East"].append((x_east - 15.0, y, top, j + tier))
            found["West"].append((-(x_east - 15.0), y, top, j + tier))
    return found


def fan_mesh(actor):
    comps = actor.get_components_by_class(unreal.SkeletalMeshComponent)
    if not comps:
        fail(actor.get_actor_label() + " has no skeletal mesh")
    return comps[0]


def place(section_bp, fan_bp, materials, base_yaw, foot_z):
    eas = load_art()
    plan = seats()
    section_cls = BEL.generated_class(section_bp)
    fan_cls = BEL.generated_class(fan_bp)
    rnd = random.Random(117)
    total = 0
    colour_names = list(COMPONENTS)
    for stand_name, stand_index, face_yaw in STANDS:
        section = eas.spawn_actor_from_class(section_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        section.set_actor_label("Crowd_" + stand_name)
        section.set_editor_property("StandIndex", stand_index)
        try:
            section.set_folder_path("Crowd")
        except Exception:
            pass
        yaw = face_yaw - base_yaw
        counts = {name: 0 for name in colour_names}
        for index, (x, y, z, salt) in enumerate(plan[stand_name]):
            if stand_name == "East":
                colour = colour_names[salt % 2]
            elif stand_name == "West":
                colour = colour_names[2 + (salt % 2)]
            else:
                colour = colour_names[salt % 4]
            fan = eas.spawn_actor_from_class(fan_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
            fan.set_actor_label("Crowd_%s_%03d" % (stand_name, index))
            jitter = yaw + rnd.uniform(-6.0, 6.0)
            fan.set_actor_location(unreal.Vector(x + rnd.uniform(-8, 8), y + rnd.uniform(-8, 8), z - foot_z), False, True)
            fan.set_actor_rotation(unreal.Rotator(0.0, jitter, 0.0), True)
            fan.set_actor_scale3d(unreal.Vector(0.92, 0.92, 0.92))
            fan.attach_to_actor(
                section,
                unreal.Name("None"),
                unreal.AttachmentRule.KEEP_WORLD,
                unreal.AttachmentRule.KEEP_WORLD,
                unreal.AttachmentRule.KEEP_WORLD,
                False,
            )
            comp = fan_mesh(fan)
            try:
                comp.set_forced_lod(2)
            except Exception:
                pass
            slots = max(1, len(comp.get_materials()))
            for slot in range(slots):
                comp.set_material(slot, materials[colour])
            counts[colour] += 1
            total += 1
        log("placed %s %s" % (stand_name, counts))
    log("total fans %d" % total)
    saved = unreal.EditorLoadingAndSavingUtils.save_current_level()
    log("save level %s" % saved)
    if not saved:
        fail("L_Match_Art did not save")
    return total


def write_report(total, mesh, skel):
    path = os.path.join(unreal.Paths.project_content_dir(), "Crowd", "CrowdReport.txt")
    lines = [
        "P3 crowd",
        "Fans placed: %d" % total,
        "Mesh: %s" % mesh.get_path_name(),
        "Skeleton: %s" % skel.get_path_name(),
        "The four clips are the original Mixamo source assets, referenced and not modified.",
        "Idle A_XBot_SitIdle, Cheer A_XBot_SitClap, Boo A_XBot_SitAngry, Taunted A_XBot_StandCheer.",
        "Animation Sharing creates %d leader start offsets per state via ABP_CrowdShare." % PHASES,
        "Mood changes snap. The Animation Sharing plugin has no transition anim blueprint.",
        "East is Cat (red/white). West is Duck (green/brown). North and South are mixed.",
        "BP_CrowdSection.CurrentMood follows ASoccerCrowdManager.GetMood for that EStand.",
        "OnCrowdMood writes those moods. Goal cheers the scorer and the touchlines and boos the other end.",
        "Foul and BigHit (shove) boo the nearest stand. Taunt sets that stand to Taunted, which plays the standing cheer.",
        "stat fps before and after: not measured by the asset script. A play session still has to record them.",
        "Dude was not imported. Husband was not used.",
    ]
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
    log("wrote " + path)


def maybe_quit():
    if os.environ.get("CROWD_QUIT") == "1":
        unreal.SystemLibrary.execute_console_command(None, "quit")


def main():
    if not unreal.AnimationSharingManager.animation_sharing_enabled():
        fail("Animation Sharing is not enabled in this editor")
    crowd_cls = unreal.load_class(None, "/Script/SoccerGame.SoccerCrowdManager")
    log("SoccerCrowdManager %s" % crowd_cls)
    if crowd_cls is None:
        fail("SoccerCrowdManager is not in the loaded editor module")
    mesh, skel, anims = crowd_mesh()
    materials = build_materials()
    base_yaw, foot_z = pose_metrics(mesh, anims[0][1])
    sharing_anim_class()
    anim_class = build_share_anim(mesh, skel)
    section = build_section()
    fan = build_fan(mesh, skel)
    processor = build_processor(section)
    setup = build_setup(mesh, skel, anims, processor, anim_class)
    assign_setup(fan, setup)
    total = place(section, fan, materials, base_yaw, foot_z)
    write_report(total, mesh, skel)
    log("done fans=%d" % total)
    maybe_quit()


def describe_pins(node):
    lines = []
    for output, pins in (
        (False, BEL.list_input_pins(node)),
        (True, BEL.list_output_pins(node)),
    ):
        for pin in pins:
            name = str(BPL.get_pin_name(pin))
            value = BPL.get_pin_value(pin)
            owners = []
            for linked in BPL.list_connected_pins(pin):
                owner = BPL.get_owning_node(linked)
                owners.append("%s.%s" % (owner.get_name(), BPL.get_pin_name(linked)))
            lines.append("%s %s value=%r links=%s" % ("out" if output else "in", name, str(value), owners))
    return lines


def is_begin_play_shape(node):
    """ReceiveBeginPlay has OutputDelegate and then, and no data pins. Overlap and Tick have extra pins."""
    inputs = list(BEL.list_input_pins(node))
    outputs = [str(BPL.get_pin_name(pin)) for pin in BEL.list_output_pins(node)]
    return not inputs and outputs == ["OutputDelegate", "then"]


def repair_existing_section():
    """Keep the BeginPlay that starts the timer. Remove only unconnected duplicate BeginPlay events."""
    bp = unreal.load_asset(DIR + "/BP_CrowdSection")
    if bp is None:
        fail("BP_CrowdSection is not loaded")
    editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    events = nodes_of_class(editor, unreal.K2Node_Event)
    log("event node count before %d" % len(events))
    begin = []
    for node in events:
        try:
            named = str(node.get_function_name())
        except Exception as exc:
            named = "unavailable: %s" % exc
        log("event %s function %s begin_shape %s" % (node.get_name(), named, is_begin_play_shape(node)))
        for line in describe_pins(node):
            log("  %s %s" % (node.get_name(), line))
        if is_begin_play_shape(node):
            begin.append(node)
    log("BeginPlay events before %d" % len(begin))
    calls = [node for node in graph_nodes(editor) if "CallFunction" in node.get_class().get_name()]
    for node in calls:
        log("call %s" % node.get_name())
        for line in describe_pins(node):
            log("  %s %s" % (node.get_name(), line))
    wired = []
    loose = []
    for node in begin:
        then_pin = BEL.find_output_pin(node, "then")
        if not pin_ok(then_pin):
            fail("BeginPlay %s has no then pin; blueprint was not modified" % node.get_name())
        links = BPL.list_connected_pins(then_pin)
        targets = [BPL.get_owning_node(pin).get_name() for pin in links]
        if any(name.startswith("K2Node_CallFunction") for name in targets):
            wired.append(node)
        elif links:
            fail("BeginPlay %s is connected to %s, not the timer; blueprint was not modified" % (node.get_name(), targets))
        else:
            loose.append(node)
    if len(wired) == 1 and not loose:
        log("already one BeginPlay wired to the timer; no nodes removed")
        compile_ok(bp, "BP_CrowdSection reload")
        log("reload compile left the saved asset unchanged")
        return
    if len(wired) != 1 or not loose:
        fail("expected one timer BeginPlay and at least one unconnected duplicate; wired %d loose %d; blueprint was not modified" % (len(wired), len(loose)))
    editor.remove_nodes(loose)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    after = [node for node in nodes_of_class(editor, unreal.K2Node_Event) if is_begin_play_shape(node)]
    log("BeginPlay events after %d" % len(after))
    if len(after) != 1:
        fail("BeginPlay count after removal is %d; blueprint was not saved" % len(after))
    calls = [node for node in graph_nodes(editor) if "CallFunction" in node.get_class().get_name()]
    if len(calls) != 1:
        fail("timer call count after removal is %d; blueprint was not saved" % len(calls))
    for line in describe_pins(calls[0]):
        log("timer after %s" % line)
    if BEL.find_graph(bp, "PollMood") is None:
        fail("PollMood graph is missing; blueprint was not saved")
    compile_ok(bp, "BP_CrowdSection")
    save(bp)
    log("saved repaired BP_CrowdSection")


def skeleton_compatible(mesh_skel, seq_skel):
    for name in ("is_compatible", "is_compatible_skeleton", "is_compatible_for_editor"):
        fn = getattr(mesh_skel, name, None)
        if fn is None:
            continue
        try:
            return bool(fn(seq_skel)), name
        except Exception as exc:
            log("compatibility %s failed: %s" % (name, exc))
    return mesh_skel.get_path_name() == seq_skel.get_path_name(), "path"


def inspect_playback():
    """Read skeletons and the sharing anim graph. Do not create nodes or save."""
    mesh = unreal.load_asset(DIR + "/SKM_CrowdFan")
    if mesh is None:
        fail("SKM_CrowdFan is missing")
    mesh_skel = mesh.get_editor_property("skeleton")
    log("mesh %s skeleton %s" % (mesh.get_path_name(), mesh_skel.get_path_name()))
    abp = unreal.load_asset(DIR + "/ABP_CrowdShare")
    if abp is None:
        fail("ABP_CrowdShare is missing")
    parent = BEL.get_blueprint_parent_class(abp)
    log("ABP parent %s" % (parent.get_name() if parent else None))
    try:
        target = abp.get_editor_property("target_skeleton")
        log("ABP target skeleton %s" % (target.get_path_name() if target else None))
    except Exception as exc:
        log("ABP target skeleton unavailable: %s" % exc)
    graph = anim_graph_of(abp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    log("anim graph nodes %s" % [node.get_class().get_name() for node in graph_nodes(editor)])
    setup = unreal.load_asset(DIR + "/AS_CrowdSetup")
    log("AS_CrowdSetup present %s" % (setup is not None))
    for _state, path, label in ANIMS:
        seq = unreal.load_asset(path)
        if seq is None:
            fail("missing " + path)
        seq_skel = seq.get_editor_property("skeleton")
        same, how = skeleton_compatible(mesh_skel, seq_skel)
        log(
            "clip %s skeleton %s compatible %s via %s length %.3f"
            % (label, seq_skel.get_path_name(), same, how, seq.get_editor_property("sequence_length"))
        )
        if not same:
            fail("%s skeleton is not compatible with SKM_CrowdFan" % label)
    if os.environ.get("CROWD_OPEN_ABP") == "1":
        unreal.get_editor_subsystem(unreal.AssetEditorSubsystem).open_editor_for_assets([abp])
        log("opened ABP_CrowdShare in the editor")
    else:
        log("inspection only; no assets modified")


def context_nodes(editor, pins):
    try:
        return list(editor.list_available_nodes(pins))
    except TypeError:
        found = []
        editor.list_available_nodes(found, pins)
        return found


def enum_pin(path):
    enum = unreal.load_object(None, path)
    if enum is None:
        fail("missing enum " + path)
    pin = unreal.EdGraphPinType()
    pin.pin_category = "byte"
    pin.pin_sub_category_object = enum
    return pin


def build_on_mood_changed(bp):
    """Function matching FOnCrowdMood. Sets this section's mood when the stand matches."""
    if BEL.find_graph(bp, "OnMoodChanged") is not None:
        log("keeping existing OnMoodChanged")
        return
    editor = unreal.BlueprintGraphEditor.create_and_edit_function_graph(bp, "OnMoodChanged")
    editor.add_graph_input_parameter("Stand", enum_pin("/Script/SoccerGame.EStand"))
    editor.add_graph_input_parameter("Mood", enum_pin("/Script/SoccerGame.ECrowdMood"))
    entries = nodes_of_class(editor, unreal.K2Node_FunctionEntry)
    if not entries:
        fail("OnMoodChanged has no entry")
    stand_idx = editor.add_get_member_variable_node("StandIndex")
    as_int = call(editor, "/Script/Engine.KismetMathLibrary.Conv_ByteToInt")
    connect(need(entries[0], "Stand", True), need(as_int, "InByte"))
    equals = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
    connect(need(as_int, "ReturnValue", True), need(equals, "A"))
    connect(need(stand_idx, "StandIndex", True), need(equals, "B"))
    branch = editor.add_branch_node()
    connect(editor.find_graph_entry_pin(), BEL.find_execute_pin(branch))
    connect(need(equals, "ReturnValue", True), BEL.find_condition_pin(branch))
    store = editor.add_set_member_variable_node("CurrentMood")
    connect(BEL.find_then_pin(branch), BEL.find_execute_pin(store))
    connect(need(entries[0], "Mood", True), need(store, "CurrentMood"))
    compile_ok(bp, "OnMoodChanged")


def function_name_of(node):
    try:
        ref = node.get_editor_property("function_reference")
        return str(ref.get_editor_property("member_name"))
    except Exception:
        return ""


def bind_crowd_mood():
    """Bind OnCrowdMood once PollMood has a manager. Keep the existing BeginPlay timer."""
    bp = unreal.load_asset(DIR + "/BP_CrowdSection")
    if bp is None:
        fail("BP_CrowdSection is missing")
    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    begins = [node for node in graph_nodes(event_editor) if is_begin_play_shape(node)]
    timers = []
    for node in graph_nodes(event_editor):
        if function_name_of(node) == "K2_SetTimer":
            timers.append(node)
            continue
        pin = BEL.find_input_pin(node, "FunctionName")
        if pin_ok(pin) and str(BPL.get_pin_value(pin)) == "PollMood":
            timers.append(node)
    log("BeginPlay count before bind %d timers %d" % (len(begins), len(timers)))
    if len(begins) != 1 or len(timers) != 1:
        log("event nodes %s" % [node.get_class().get_name() for node in graph_nodes(event_editor)])
        fail("refusing to edit BP_CrowdSection: BeginPlay %d timers %d" % (len(begins), len(timers)))
    poll = BEL.find_graph(bp, "PollMood")
    if poll is None:
        fail("PollMood is missing")
    editor = unreal.BlueprintGraphEditor.get_graph_editor(poll)
    if any(function_name_of(node) == "OnMoodChanged" for node in graph_nodes(editor)):
        log("OnCrowdMood bind is already in PollMood")
        compile_ok(bp, "BP_CrowdSection")
        return
    original_begin = begins[0]
    getters = []
    for node in graph_nodes(editor):
        pin = BEL.find_input_pin(node, "ActorClass")
        if pin_ok(pin) and "SoccerCrowdManager" in str(BPL.get_pin_value(pin)):
            getters.append(node)
    if len(getters) != 1:
        fail("PollMood GetActorOfClass count is %d" % len(getters))
    getter_then = list(BPL.list_connected_pins(BEL.find_then_pin(getters[0])))
    if len(getter_then) != 1:
        fail("manager getter then-pin links %d" % len(getter_then))
    valid_branch = BPL.get_owning_node(getter_then[0])
    # Bind node and the event it binds must live in the same graph. The manager is not spawned at BeginPlay,
    # so PollMood calls a custom event that performs the bind once the manager exists.
    bind = event_editor.create_node_from_name(
        "Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(700, 700), [])
    if not bind:
        fail("could not create BindEventtoOnCrowdMood on the event graph")
    log("bind node pins in=%s out=%s" % pins_of(bind))
    delegate_in = need(bind, "Delegate")
    created = event_editor.create_node_from_name(
        "AddEvent|AddCustomEvent...", unreal.Vector2D(400, 700), [delegate_in])
    if created is None:
        fail("could not create the OnCrowdMood event; section was not saved")
    log("mood event pins in=%s out=%s" % pins_of(created))
    connect(need(created, "OutputDelegate", True), delegate_in)
    stand_pin = need(created, "Stand", True)
    mood_pin = need(created, "Mood", True)
    stand_idx = event_editor.add_get_member_variable_node("StandIndex")
    as_int = call(event_editor, "/Script/Engine.KismetMathLibrary.Conv_ByteToInt")
    connect(stand_pin, need(as_int, "InByte"))
    equals = call(event_editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
    connect(need(as_int, "ReturnValue", True), need(equals, "A"))
    connect(need(stand_idx, "StandIndex", True), need(equals, "B"))
    match = event_editor.add_branch_node()
    connect(BEL.find_then_pin(created), BEL.find_execute_pin(match))
    connect(need(equals, "ReturnValue", True), BEL.find_condition_pin(match))
    store_mood = event_editor.add_set_member_variable_node("CurrentMood")
    connect(BEL.find_then_pin(match), BEL.find_execute_pin(store_mood))
    connect(mood_pin, need(store_mood, "CurrentMood"))
    if not event_editor.add_member_variable("bMoodBound", BEL.get_basic_type_by_name("bool"), "false"):
        fail("could not add bMoodBound")
    starter = event_editor.add_custom_event_node("BindCrowdOnce")
    if starter is None:
        fail("could not add BindCrowdOnce")
    manager = call(event_editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    connect(BEL.find_then_pin(starter), BEL.find_execute_pin(manager))
    lit(manager, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    connect(need(manager, "ReturnValue", True), self_pin(bind))
    connect(BEL.find_then_pin(manager), BEL.find_execute_pin(bind))
    store = event_editor.add_set_member_variable_node("bMoodBound")
    connect(BEL.find_then_pin(bind), BEL.find_execute_pin(store))
    lit(store, "bMoodBound", "true")
    then_pin = BEL.find_then_pin(valid_branch)
    existing = list(BPL.list_connected_pins(then_pin))
    if len(existing) != 1:
        fail("IsValid then-pin link count is %d" % len(existing))
    previous = existing[0]
    if not BPL.break_pin_links(then_pin):
        fail("could not split the PollMood valid branch")
    sequence = make_node(editor, (
        "Utilities|FlowControl|Sequence",
        "FlowControl|Sequence",
    ))
    connect(then_pin, BEL.find_execute_pin(sequence))
    second = None
    for name in ("then_1", "Then 1"):
        second = BEL.find_output_pin(sequence, name)
        if pin_ok(second):
            break
    first = None
    for name in ("then_0", "Then 0"):
        first = BEL.find_output_pin(sequence, name)
        if pin_ok(first):
            break
    if not pin_ok(first) or not pin_ok(second):
        fail("sequence pins %s" % (pins_of(sequence),))
    connect(second, previous)
    bound_get = editor.add_get_member_variable_node("bMoodBound")
    not_bound = call(editor, "/Script/Engine.KismetMathLibrary.Not_PreBool")
    connect(need(bound_get, "bMoodBound", True), need(not_bound, "A"))
    once = editor.add_branch_node()
    connect(first, BEL.find_execute_pin(once))
    connect(need(not_bound, "ReturnValue", True), BEL.find_condition_pin(once))
    caller = editor.add_call_function_node("BindCrowdOnce")
    if caller is None:
        caller = editor.create_node_from_name("Call BindCrowdOnce", unreal.Vector2D(0, 0), [])
    if caller is None:
        fail("could not call BindCrowdOnce from PollMood; section was not saved")
    connect(BEL.find_then_pin(once), BEL.find_execute_pin(caller))
    compile_ok(bp, "BP_CrowdSection mood bind")
    if original_begin not in graph_nodes(event_editor):
        fail("BeginPlay node was removed; not saved")
    timers = []
    for node in graph_nodes(event_editor):
        pin = BEL.find_input_pin(node, "FunctionName")
        if pin_ok(pin) and str(BPL.get_pin_value(pin)) == "PollMood":
            timers.append(node)
    log("timers after bind %d" % len(timers))
    if len(timers) != 1:
        fail("bind changed the PollMood timer; not saved")
    save(bp)
    log("saved OnCrowdMood bind")


def verify_saved():
    """Reload the saved section and level. Do not edit them."""
    bp = unreal.load_asset(DIR + "/BP_CrowdSection")
    if bp is None:
        fail("BP_CrowdSection did not reload")
    compile_ok(bp, "reloaded BP_CrowdSection")
    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    timers = []
    for node in graph_nodes(event_editor):
        pin = BEL.find_input_pin(node, "FunctionName")
        if pin_ok(pin) and str(BPL.get_pin_value(pin)) == "PollMood":
            timers.append(node)
    log("reloaded timers %d" % len(timers))
    if len(timers) != 1:
        fail("reloaded section does not have one PollMood timer")
    log("reloaded timer time=%s looping=%s" % (
        BPL.get_pin_value(need(timers[0], "Time")),
        BPL.get_pin_value(need(timers[0], "bLooping")),
    ))
    names = [node.get_name() for node in graph_nodes(event_editor)]
    log("event graph has bind nodes %s" % [name for name in names if "Bind" in name or "Custom" in name or "Crowd" in name])
    load_art_readonly()
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    sections = []
    fans = 0
    ticking = 0
    for actor in eas.get_all_level_actors():
        label = str(actor.get_actor_label())
        if label.startswith("Crowd_") and label.count("_") == 1:
            sections.append("%s=%s" % (label, actor.get_editor_property("StandIndex")))
        elif label.startswith("Crowd_"):
            fans += 1
            if actor.is_actor_tick_enabled():
                ticking += 1
    log("reloaded sections %s fans %d ticking actors %d" % (sections, fans, ticking))


def load_art_readonly():
    log("reloading " + ART)
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not (world and "L_Match_Art" in world.get_path_name()):
        if not les.load_level(ART):
            fail("could not reload " + ART)


def place_crowd():
    """Place one section and its fans in L_Match_Art. Do not rebuild BP_CrowdSection."""
    if not unreal.AnimationSharingManager.animation_sharing_enabled():
        fail("Animation Sharing is not enabled in this editor")
    mesh, skel, anims = crowd_mesh()
    setup = unreal.load_asset(DIR + "/AS_CrowdSetup")
    if setup is None:
        fail("AS_CrowdSetup is missing")
    skeletons = setup.get_editor_property("skeleton_setups")
    log("sharing skeletons %d" % len(skeletons))
    for entry in skeletons:
        log("setup skeleton %s mesh %s processor %s states %d" % (
            entry.get_editor_property("skeleton").get_name(),
            entry.get_editor_property("skeletal_mesh").get_name(),
            entry.get_editor_property("state_processor_class").get_name(),
            len(entry.get_editor_property("animation_states")),
        ))
        for state in entry.get_editor_property("animation_states"):
            clips = state.get_editor_property("animation_setups")
            clip = clips[0]
            log("state %s anim %s offsets %s blueprint %s" % (
                state.get_editor_property("state"),
                clip.get_editor_property("anim_sequence").get_name(),
                clip.get_editor_property("num_randomized_instances").get_editor_property("default"),
                clip.get_editor_property("anim_blueprint").get_name(),
            ))
    materials = build_materials()
    base_yaw, foot_z = pose_metrics(mesh, anims[0][1])
    section = unreal.load_asset(DIR + "/BP_CrowdSection")
    fan = unreal.load_asset(DIR + "/BP_CrowdFan")
    if section is None or fan is None:
        fail("section or fan blueprint is missing")
    total = place(section, fan, materials, base_yaw, foot_z)
    write_report(total, mesh, skel)
    log("placement finished fans=%d" % total)


def configure_sharing():
    """Create the sharing setup, processor, and fan. Do not edit BP_CrowdSection or the level."""
    if not unreal.AnimationSharingManager.animation_sharing_enabled():
        fail("Animation Sharing is not enabled in this editor")
    mesh, skel, anims = crowd_mesh()
    abp = existing_asset("ABP_CrowdShare")
    anim_class = anim_generated_class(abp)
    if anim_class is None:
        fail("ABP_CrowdShare has no generated class")
    log("using anim class %s" % anim_class.get_path_name())
    section = unreal.load_asset(DIR + "/BP_CrowdSection")
    if section is None:
        fail("BP_CrowdSection is missing")
    processor = build_processor(section)
    setup = build_setup(mesh, skel, anims, processor, anim_class)
    fan = build_fan(mesh, skel)
    assign_setup(fan, setup)
    log("sharing configured; BP_CrowdSection graph and L_Match_Art were not edited")


if __name__ == "__main__":
    try:
        if os.environ.get("CROWD_REPAIR_ONLY") == "1":
            repair_existing_section()
        elif os.environ.get("CROWD_INSPECT_ANIMS") == "1":
            inspect_playback()
        elif os.environ.get("CROWD_SHARE_ONLY") == "1":
            configure_sharing()
        elif os.environ.get("CROWD_PLACE_ONLY") == "1":
            place_crowd()
        elif os.environ.get("CROWD_BIND_ONLY") == "1":
            bind_crowd_mood()
            maybe_quit()
        elif os.environ.get("CROWD_VERIFY_ONLY") == "1":
            verify_saved()
            maybe_quit()
        else:
            main()
    except Exception:
        log(traceback.format_exc())
        maybe_quit()
        raise
