"""P3 audio: import CC0 sources, build MetaSounds, mix, and BP_AudioDirector.

Run with the editor closed (does not save maps):
  UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Content/Audio/ue_audio_setup.py -unattended -nosplash -stdout

Assets stay under /Game/Audio. L_Match_Art is not edited.
"""
import os
import shutil
import traceback

import unreal

EAL = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
BEL = unreal.BlueprintEditorLibrary
BPL = unreal.BlueprintGraphPinLibrary
SUB = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
SDL = unreal.SubobjectDataBlueprintFunctionLibrary

ROOT = "/Game/Audio"
WAVES = ROOT + "/Waves"
META = ROOT + "/MetaSounds"
MIX = ROOT + "/Mix"
NOTIFY = ROOT + "/Notifies"
PROJECT = os.path.normpath(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
SOURCE = os.path.join(PROJECT, "Content", "Audio", "Source")
KENNEY = os.path.join(SOURCE, "kenney-impact", "Audio")
LINES = []


def log(msg):
    text = "AUDIO " + str(msg)
    LINES.append(text)
    unreal.log(text)
    try:
        path = os.path.join(unreal.Paths.project_saved_dir(), "AudioSetup.log")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write("\n".join(LINES) + "\n")
    except OSError:
        pass


def fail(msg):
    log("ERROR " + str(msg))
    raise RuntimeError(msg)


def save(asset):
    if not EAL.save_loaded_asset(asset, only_if_is_dirty=False):
        fail("save failed " + asset.get_path_name())


def ensure_dir(path):
    if not EAL.does_directory_exist(path):
        EAL.make_directory(path)


def pin_ok(pin):
    try:
        return bool(pin) and BPL.is_valid(pin)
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


def find_pin(node, names, output=False):
    for name in names:
        found = BEL.find_output_pin(node, name) if output else BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    return None


def connect(a, b):
    if not BPL.try_create_connection(a, b):
        fail("connect %s -> %s failed" % (BPL.get_pin_name(a), BPL.get_pin_name(b)))


def lit(node, name, value):
    BPL.set_pin_value(need(node, name), str(value))


def graph_nodes(editor):
    try:
        return list(editor.list_all_nodes())
    except TypeError:
        found = []
        editor.list_all_nodes(found)
        return found


def nodes_of_class(editor, cls):
    try:
        return list(editor.list_nodes_of_class(cls))
    except TypeError:
        found = []
        editor.list_nodes_of_class(found, cls)
        return found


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
    fail("no function node " + path)


def self_reference(editor):
    node = editor.create_node_from_name("Variables|Getareferencetoself", unreal.Vector2D(0, 0), [])
    if node:
        return node
    fail("could not create a self reference")


def self_pin(node):
    found = BEL.find_self_pin(node)
    if pin_ok(found):
        return found
    for name in ("self", "Self", "Target", "WorldContextObject"):
        found = BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    ins, outs = pins_of(node)
    fail("no self pin in=%s out=%s" % (ins, outs))


def compile_ok(bp, label):
    BEL.compile_blueprint(bp)
    try:
        status = str(bp.get_editor_property("status"))
    except Exception as exc:
        log("%s compiled; status hidden (%s)" % (label, exc))
        return
    log("%s compile status %s" % (label, status))
    if "BS_ERROR" in status or status.endswith("BS_ERROR"):
        fail(label + " failed to compile")


def delete_asset(path):
    name = path.rsplit("/", 1)[-1]
    object_path = path if "." in path else "%s.%s" % (path, name)
    loaded = unreal.load_asset(object_path)
    if loaded is None:
        loaded = unreal.load_asset(path)
    if loaded is not None:
        try:
            removed = unreal.EditorAssetLibrary.delete_loaded_asset(loaded)
            log("delete_loaded_asset %s -> %s" % (object_path, removed))
        except Exception as exc:
            log("delete_loaded_asset %s: %s" % (object_path, exc))
    for candidate in (object_path, path):
        try:
            if EAL.does_asset_exist(candidate):
                log("delete_asset %s -> %s" % (candidate, EAL.delete_asset(candidate)))
        except Exception as exc:
            log("delete_asset %s: %s" % (candidate, exc))
    relative = path[len("/Game/"):] if path.startswith("/Game/") else None
    if relative:
        disk = os.path.join(PROJECT, "Content", relative.replace("/", os.sep) + ".uasset")
        if os.path.isfile(disk):
            log("removing package file " + disk)
            os.remove(disk)
    try:
        unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(["/Game/Audio"], True)
    except Exception as exc:
        log("audio rescan: %s" % exc)
    if unreal.load_asset(object_path) is not None or (relative and os.path.isfile(os.path.join(PROJECT, "Content", relative.replace("/", os.sep) + ".uasset"))):
        fail("asset still present after delete " + path)


def create_asset(name, folder, cls):
    path = "%s/%s" % (folder, name)
    existing = unreal.load_asset(path)
    if existing is not None:
        if not EAL.delete_asset(path):
            log("reusing existing " + path)
            return existing
    asset = TOOLS.create_asset(name, folder, cls, None)
    if asset is None:
        asset = unreal.load_asset(path)
    if asset is None:
        fail("create_asset failed " + path)
    return asset


def duration_of(wave):
    try:
        return float(wave.get_editor_property("duration"))
    except Exception:
        return 0.0


def import_wave(disk_name, asset_name):
    src = disk_name if os.path.isabs(disk_name) else os.path.join(SOURCE, disk_name)
    src = os.path.normpath(src)
    if not os.path.isfile(src):
        fail("missing source " + src)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", src)
    task.set_editor_property("destination_path", WAVES)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    task.set_editor_property("replace_existing", True)
    TOOLS.import_asset_tasks([task])
    asset = unreal.load_asset("%s/%s" % (WAVES, asset_name))
    if asset is None:
        imported = list(task.get_editor_property("imported_object_paths"))
        log("import paths %s" % imported)
        if imported:
            asset = unreal.load_asset(imported[0])
    if asset is None:
        fail("import failed " + asset_name)
    log("imported %s duration %.2fs" % (asset.get_path_name(), duration_of(asset)))
    return asset


def copy_kenney(filename, dest_name):
    src = os.path.join(KENNEY, filename)
    dest = os.path.join(SOURCE, dest_name)
    if not os.path.isfile(src):
        fail("missing kenney file " + src)
    shutil.copyfile(src, dest)
    return dest_name


# ---- mix -----------------------------------------------------------------------------------------------------------
def set_props(obj, **values):
    for key, value in values.items():
        obj.set_editor_property(key, value)


def make_sound_class(name, parent, volume):
    asset = create_asset(name, MIX, unreal.SoundClass)
    if parent is not None:
        try:
            asset.set_editor_property("parent_class", parent)
        except Exception as exc:
            log("parent_class property rejected (%s); linking through ChildClasses" % exc)
            children = list(parent.get_editor_property("child_classes"))
            children.append(asset)
            parent.set_editor_property("child_classes", children)
            save(parent)
    props = asset.get_editor_property("properties")
    props.set_editor_property("volume", float(volume))
    props.set_editor_property("pitch", 1.0)
    asset.set_editor_property("properties", props)
    save(asset)
    log("sound class %s volume %.2f parent %s" % (name, volume, parent.get_name() if parent else "none"))
    return asset


def make_mix(name, sound_class, volume, fade_in, duration, fade_out):
    asset = create_asset(name, MIX, unreal.SoundMix)
    adjuster = unreal.SoundClassAdjuster()
    adjuster.set_editor_property("sound_class_object", sound_class)
    adjuster.set_editor_property("volume_adjuster", float(volume))
    adjuster.set_editor_property("pitch_adjuster", 1.0)
    asset.set_editor_property("sound_class_effects", [adjuster])
    asset.set_editor_property("fade_in_time", float(fade_in))
    asset.set_editor_property("duration", float(duration))
    asset.set_editor_property("fade_out_time", float(fade_out))
    asset.set_editor_property("initial_delay", 0.0)
    save(asset)
    log("mix %s ducks to %.2f for %.2fs" % (name, volume, duration))
    return asset


def make_concurrency(name, max_count, retrigger, volume_scale):
    asset = create_asset(name, MIX, unreal.SoundConcurrency)
    settings = asset.get_editor_property("concurrency")
    for key, value in (
        ("max_count", int(max_count)),
        ("retrigger_time", float(retrigger)),
        ("volume_scale", float(volume_scale)),
    ):
        try:
            settings.set_editor_property(key, value)
        except Exception as exc:
            log("concurrency %s.%s skipped (%s)" % (name, key, exc))
    for rule_name in ("STOP_OLDEST", "StopOldest"):
        rule = getattr(unreal.MaxConcurrentResolutionRule, rule_name, None)
        if rule is None:
            continue
        try:
            settings.set_editor_property("resolution_rule", rule)
            break
        except Exception as exc:
            log("concurrency rule skipped (%s)" % exc)
    asset.set_editor_property("concurrency", settings)
    save(asset)
    log("concurrency %s max %d retrigger %.2f" % (name, max_count, retrigger))
    return asset


def make_attenuation():
    asset = create_asset("ATT_Player", MIX, unreal.SoundAttenuation)
    settings = asset.get_editor_property("attenuation")
    for key, value in (
        ("b_attenuate", True),
        ("b_spatialize", True),
        ("attenuation_shape_extents", unreal.Vector(350.0, 0.0, 0.0)),
        ("falloff_distance", 2800.0),
    ):
        try:
            settings.set_editor_property(key, value)
        except Exception as exc:
            log("attenuation %s skipped (%s)" % (key, exc))
    try:
        settings.set_editor_property("attenuation_shape", unreal.AttenuationShape.SPHERE)
    except Exception as exc:
        log("attenuation shape left default (%s)" % exc)
    asset.set_editor_property("attenuation", settings)
    save(asset)
    log("attenuation ATT_Player inner 350 falloff 2800")
    return asset


def assign_playback(wave, sound_class, concurrency, attenuation):
    wave.set_editor_property("sound_class_object", sound_class)
    if concurrency is not None:
        assigned = False
        last_error = None
        for value in ({concurrency}, [concurrency]):
            try:
                wave.set_editor_property("concurrency_set", value)
                assigned = True
                break
            except Exception as exc:
                last_error = exc
        if not assigned:
            log("concurrency set failed on %s (%s)" % (wave.get_name(), last_error))
    if attenuation is not None:
        wave.set_editor_property("attenuation_settings", attenuation)
    else:
        try:
            wave.set_editor_property("attenuation_settings", None)
        except Exception:
            pass
    save(wave)


# ---- metasound -----------------------------------------------------------------------------------------------------
def first(value):
    if isinstance(value, tuple):
        return value[0]
    return value


def last_result(value):
    if isinstance(value, tuple) and len(value) > 1:
        return value[-1]
    return value


def succeeded(value):
    text = str(last_result(value))
    return "Fail" not in text and "Failed" not in text


def class_name(namespace, name, variant=""):
    item = unreal.MetasoundFrontendClassName()
    item.set_editor_property("namespace", namespace)
    item.set_editor_property("name", name)
    item.set_editor_property("variant", variant)
    return item


def node_is_real(builder, handle):
    if not handle:
        return False
    text = str(handle)
    if "00000000000000000000000000000000" in text or "Fail" in text:
        return False
    try:
        found = builder.find_node_inputs(handle)
    except Exception:
        return True
    items = first(found) if isinstance(found, tuple) else found
    try:
        return len(list(items)) > 0
    except Exception:
        return True


def add_ms_node(builder, candidates):
    errors = []
    for namespace, name, variant in candidates:
        classname = class_name(namespace, name, variant)
        made = None
        error = None
        for args in ((classname,), (classname, 1)):
            try:
                made = builder.add_node_by_class_name(*args)
                break
            except TypeError as exc:
                error = exc
        if made is None:
            errors.append("%s:%s:%s %s" % (namespace, name, variant, error))
            continue
        handle = first(made)
        if node_is_real(builder, handle) and succeeded(made):
            log("node %s.%s.%s" % (namespace, name, variant or "-"))
            return handle
        errors.append("%s:%s:%s -> %s" % (namespace, name, variant, made))
    fail("node not found %s" % errors[:8])


def node_input(builder, node, names):
    for name in names:
        found = builder.find_node_input_by_name(node, name)
        handle = first(found)
        if handle and succeeded(found):
            return handle, name
    fail("input %s missing" % (names,))


def node_output(builder, node, names):
    for name in names:
        found = builder.find_node_output_by_name(node, name)
        handle = first(found)
        if handle and succeeded(found):
            return handle, name
    fail("output %s missing" % (names,))


def connect_ms(builder, output_handle, input_handle):
    made = builder.connect_nodes(output_handle, input_handle)
    if not succeeded(made):
        fail("metasound connect failed %s" % (made,))


def float_literal(subsystem, value):
    return first(subsystem.create_float_meta_sound_literal(float(value)))


def object_literal(subsystem, obj):
    return first(subsystem.create_object_meta_sound_literal(obj))


def int_literal(subsystem, value):
    return first(subsystem.create_int_meta_sound_literal(int(value)))


def object_array_literal(subsystem, objects):
    return first(subsystem.create_object_array_meta_sound_literal(list(objects)))


def set_input_literal(builder, node, names, literal):
    handle, used = node_input(builder, node, names)
    made = builder.set_node_input_default(handle, literal)
    if not succeeded(made):
        fail("default %s failed %s" % (used, made))
    return used


def connect_variations(builder, subsystem, on_play, first_player, waves):
    try:
        random_node = add_ms_node(builder, (
            ("UE", "Random Get", "WaveAsset"),
            ("UE", "Random Get", "WaveAsset:Array"),
            ("UE", "Random Get", "Object"),
            ("UE", "Array Random Get", "WaveAsset"),
            ("MetasoundFrontend", "Random Get", "WaveAsset"),
        ))
    except RuntimeError as exc:
        log("wave-array random is unavailable, using an integer picker (%s)" % exc)
        return connect_indexed_variations(builder, subsystem, on_play, first_player, waves)
    set_input_literal(builder, random_node, ("In Array", "Array", "Input"), object_array_literal(subsystem, waves))
    connect_ms(builder, on_play, node_input(builder, random_node, ("Next", "Trigger"))[0])
    on_next, _ = node_output(builder, random_node, ("On Next", "OnNext", "Trigger"))
    connect_ms(builder, on_next, node_input(builder, first_player, ("Play",))[0])
    value, _ = node_output(builder, random_node, ("Value", "Element", "Out"))
    connect_ms(builder, value, node_input(builder, first_player, ("Wave Asset", "Wave", "Sound Wave"))[0])
    return [first_player]


def connect_indexed_variations(builder, subsystem, on_play, first_player, waves):
    random_int = add_ms_node(builder, (
        ("UE", "RandomInt32", ""),
        ("UE", "Random (Int)", ""),
        ("UE", "RandomInt", ""),
    ))
    set_input_literal(builder, random_int, ("Min",), int_literal(subsystem, 0))
    set_input_literal(builder, random_int, ("Max",), int_literal(subsystem, len(waves) - 1))
    connect_ms(builder, on_play, node_input(builder, random_int, ("Next", "Trigger"))[0])
    on_next, _ = node_output(builder, random_int, ("On Next", "OnNext"))
    value, _ = node_output(builder, random_int, ("Value", "Out"))
    players = []
    for index, wave in enumerate(waves):
        player = first_player if index == 0 else add_ms_node(builder, (
            ("UE", "Wave Player", "Mono"),
            ("UE", "Wave Player", ""),
        ))
        set_input_literal(builder, player, ("Wave Asset", "Wave", "Sound Wave"), object_literal(subsystem, wave))
        compare = add_ms_node(builder, (
            ("UE", "Trigger Compare", "Int32"),
            ("UE", "TriggerCompare", "Int32"),
            ("UE", "Equal", "Int32"),
        ))
        set_input_literal(builder, compare, ("B", "Equals", "Input"), int_literal(subsystem, index))
        connect_ms(builder, value, node_input(builder, compare, ("A", "Input A", "Value"))[0])
        connect_ms(builder, on_next, node_input(builder, compare, ("Compare", "In", "Trigger"))[0])
        passed, _ = node_output(builder, compare, ("True", "On True", "Output"))
        connect_ms(builder, passed, node_input(builder, player, ("Play",))[0])
        players.append(player)
    return players


def mix_players(builder, players):
    mixed = players[0]
    for other in players[1:]:
        add = add_ms_node(builder, (
            ("UE", "Add", "Audio"),
            ("UE", "Add", "Mono"),
            ("UE", "Mixer", "Audio"),
        ))
        left, _ = node_output(builder, mixed, ("Out Mono", "Mono Out", "Audio", "Out"))
        right, _ = node_output(builder, other, ("Out Mono", "Mono Out", "Audio", "Out"))
        connect_ms(builder, left, node_input(builder, add, ("A", "In", "Audio A", "Left"))[0])
        connect_ms(builder, right, node_input(builder, add, ("B", "Audio B", "Right"))[0])
        mixed = add
    return mixed


def add_wave_input(builder, subsystem, player, default_wave):
    literal = object_literal(subsystem, default_wave)
    made = None
    errors = []
    for data_type in ("WaveAsset", "SoundWave", "Object"):
        try:
            made = builder.add_graph_input_node("Wave", data_type, literal, False)
        except Exception as exc:
            errors.append("%s: %s" % (data_type, exc))
            made = None
            continue
        if made is not None and succeeded(made):
            break
        errors.append("%s -> %s" % (data_type, made))
        made = None
    if made is None:
        fail("could not add Wave input %s" % errors)
    # AddGraphInputNode returns the input's output pin, not a node handle.
    log("wave input type resolved for %s" % default_wave.get_name())
    wave_in, _ = node_input(builder, player, ("Wave Asset", "Wave", "Sound Wave"))
    connect_ms(builder, first(made), wave_in)


def build_metasound(name, waves, loop, stop_after, sound_class, concurrency, attenuation):
    subsystem = unreal.get_engine_subsystem(unreal.MetaSoundBuilderSubsystem)
    editor = unreal.get_editor_subsystem(unreal.MetaSoundEditorSubsystem)
    if editor is None:
        fail("MetaSound editor subsystem is unavailable")
    builder_name = unreal.Name("Build_" + name)
    try:
        subsystem.unregister_source_builder(builder_name)
    except Exception:
        pass
    made = subsystem.create_source_builder(
        builder_name,
        unreal.MetaSoundOutputAudioFormat.MONO,
        not loop,
    )
    if isinstance(made, tuple):
        log("create %s tuple %s" % (name, [type(item).__name__ for item in made]))
    else:
        log("create %s -> %s" % (name, type(made).__name__))
    if not isinstance(made, tuple) or len(made) < 4:
        fail("unexpected create_source_builder result %s" % (made,))
    builder = made[0]
    on_play = made[1]
    audio_outs = made[3]
    if not succeeded(made):
        fail("create_source_builder failed %s" % (made,))
    if not audio_outs:
        fail(name + " has no audio output")

    wave_node = add_ms_node(builder, (
        ("UE", "Wave Player", "Mono"),
        ("UE", "Wave Player", ""),
        ("UE", "WavePlayer", "Mono"),
        ("MetasoundStandardNodes", "Wave Player", "Mono"),
    ))
    players = [wave_node]
    connect_ms(builder, on_play, node_input(builder, wave_node, ("Play",))[0])
    if len(waves) == 1:
        set_input_literal(builder, wave_node, ("Wave Asset", "Wave", "Sound Wave"), object_literal(subsystem, waves[0]))
    else:
        # UE 5.8 does not register the array-random WaveAsset node, so the
        # variation is a runtime Wave input. BP_AudioDirector picks one of the
        # source waves and sets this input before playback.
        add_wave_input(builder, subsystem, wave_node, waves[0])

    if loop:
        set_loop_bool(builder, wave_node, subsystem)
    if stop_after:
        delay = add_ms_node(builder, (
            ("UE", "Trigger Delay", ""),
            ("UE", "Delay", "Trigger"),
            ("MetasoundStandardNodes", "Trigger Delay", ""),
        ))
        set_input_literal(builder, delay, ("Delay Time", "Time", "Duration"), float_literal(subsystem, float(stop_after)))
        connect_ms(builder, on_play, node_input(builder, delay, ("In", "Trigger", "Start"))[0])
        delayed, _ = node_output(builder, delay, ("Out", "On Trigger", "Finished"))
        for player in players:
            connect_ms(builder, delayed, node_input(builder, player, ("Stop",))[0])

    mixed = mix_players(builder, players)
    audio, audio_name = node_output(builder, mixed, ("Out Mono", "Mono Out", "Audio", "Out"))
    connect_ms(builder, audio, audio_outs[0])
    log("%s audio pin %s stop %s" % (name, audio_name, stop_after))

    delete_asset("%s/%s" % (META, name))
    built = editor.build_to_asset(builder, "SoccerGame", name, META)
    asset = first(built)
    if asset is None or not succeeded(built):
        fail("build_to_asset %s failed %s" % (name, built))
    # The interface wrapper may be the source itself.
    source = asset
    if not isinstance(source, unreal.Object):
        source = unreal.load_asset("%s/%s" % (META, name))
    source = unreal.load_asset("%s/%s" % (META, name))
    if source is None:
        fail("built metasound did not load " + name)
    assign_playback(source, sound_class, concurrency, attenuation)
    log("built %s class %s" % (source.get_path_name(), source.get_class().get_name()))
    return source


def set_loop_bool(builder, node, subsystem):
    literal = first(subsystem.create_bool_meta_sound_literal(True))
    set_input_literal(builder, node, ("Loop", "bLoop"), literal)


# ---- blueprint -----------------------------------------------------------------------------------------------------
def basic(name):
    return BEL.get_basic_type_by_name(name)


def vector_type():
    return BEL.get_struct_type(unreal.Vector.static_struct())


def object_pin(cls):
    return BEL.get_object_reference_type(cls)


def add_var(editor, bp, name, pin_type, default, editable=True):
    if not editor.add_member_variable(name, pin_type, str(default)):
        fail("could not add variable " + name)
    if editable:
        BEL.set_blueprint_variable_instance_editable(bp, name, True)


def fn(bp, name):
    existing = BEL.find_graph(bp, name)
    if existing is not None:
        return unreal.BlueprintGraphEditor.get_graph_editor(existing)
    return unreal.BlueprintGraphEditor.create_and_edit_function_graph(bp, name)


def entry_of(editor):
    entries = nodes_of_class(editor, unreal.K2Node_FunctionEntry)
    if not entries:
        events = nodes_of_class(editor, unreal.K2Node_Event)
        if events:
            return events[0]
        fail("function has no entry")
    return entries[0]


def result_of(editor):
    nodes = nodes_of_class(editor, unreal.K2Node_FunctionResult)
    if not nodes:
        fail("function has no result node")
    return nodes[0]


def then_pin(node):
    for name in ("then", "Then", "execute"):
        found = BEL.find_output_pin(node, name)
        if pin_ok(found):
            return found
    found = BEL.find_then_pin(node)
    if pin_ok(found):
        return found
    ins, outs = pins_of(node)
    fail("no then pin in=%s out=%s" % (ins, outs))


def exec_pin(node):
    found = BEL.find_execute_pin(node)
    if pin_ok(found):
        return found
    for name in ("execute", "Execute"):
        found = BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    ins, outs = pins_of(node)
    fail("no exec pin in=%s out=%s" % (ins, outs))


def getter(editor, name):
    node = editor.add_get_member_variable_node(name)
    if node is None:
        fail("no getter " + name)
    return node


def setter(editor, name):
    node = editor.add_set_member_variable_node(name)
    if node is None:
        fail("no setter " + name)
    return node


def compare_byte(editor, value_pin, number):
    node = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_ByteByte")
    connect(value_pin, need(node, "A"))
    lit(node, "B", str(int(number)))
    return need(node, "ReturnValue", True)


def branch(editor, exec_from, condition):
    node = editor.add_branch_node()
    connect(exec_from, exec_pin(node))
    connect(condition, BEL.find_condition_pin(node))
    return node


def time_now(editor):
    node = call(editor, "/Script/Engine.GameplayStatics.GetTimeSeconds")
    connect(need(self_reference(editor), "Self", True) if False else self_pin(node), self_pin(node))
    # self_pin already is the world context. Connect a self reference into it.
    return node


def find_target_pin(node):
    found = BEL.find_self_pin(node)
    if pin_ok(found):
        return found
    for name in ("self", "Self", "Target", "WorldContextObject"):
        found = BEL.find_input_pin(node, name)
        if pin_ok(found):
            return found
    return None


def connect_self(editor, node, required=False):
    """World context is implicit on actor graphs in this editor. Component calls still have a target pin."""
    target = find_target_pin(node)
    if target is None:
        return
    ref = self_reference(editor)
    source = need(ref, "Self", True) if pin_ok(BEL.find_output_pin(ref, "Self")) else need(ref, "self", True)
    connect(source, target)


def push_mix(editor, entry, exec_from):
    mix_valid = call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    connect(need(entry, "DuckMix", True), need(mix_valid, "Object"))
    after = branch(editor, exec_from, need(mix_valid, "ReturnValue", True))
    push = call(editor, "/Script/Engine.GameplayStatics.PushSoundMixModifier")
    connect_self(editor, push, required=False)
    connect(need(entry, "DuckMix", True), need(push, "InSoundMixModifier"))
    connect(then_pin(after), exec_pin(push))


def drive_oneshot(editor, entry, exec_from, component_pin, volume_pin):
    """Configure a pooled component before Play so the Wave input is already set."""
    set_sound = call(editor, "/Script/Engine.AudioComponent.SetSound")
    connect(component_pin, self_pin(set_sound))
    connect(exec_from, exec_pin(set_sound))
    connect(need(entry, "Sound", True), need(set_sound, "NewSound"))
    set_wave = call(editor, "/Script/Engine.AudioComponent.SetWaveParameter")
    connect(component_pin, self_pin(set_wave))
    connect(then_pin(set_sound), exec_pin(set_wave))
    lit(set_wave, "InName", "Wave")
    connect(need(entry, "Wave", True), need(set_wave, "InWave"))
    move = call(editor, "/Script/Engine.SceneComponent.K2_SetWorldLocation")
    connect(component_pin, self_pin(move))
    connect(then_pin(set_wave), exec_pin(move))
    connect(need(entry, "Location", True), need(move, "NewLocation"))
    lit(move, "bSweep", "false")
    lit(move, "bTeleport", "true")
    attenuate = call(editor, "/Script/Engine.AudioComponent.SetAttenuationSettings")
    connect(component_pin, self_pin(attenuate))
    connect(then_pin(move), exec_pin(attenuate))
    connect(need(getter(editor, "PlayerAttenuation"), "PlayerAttenuation", True), need(attenuate, "InAttenuationSettings"))
    volume = call(editor, "/Script/Engine.AudioComponent.SetVolumeMultiplier")
    connect(component_pin, self_pin(volume))
    connect(then_pin(attenuate), exec_pin(volume))
    connect(volume_pin, need(volume, "NewVolumeMultiplier"))
    play = call(editor, "/Script/Engine.AudioComponent.Play")
    connect(component_pin, self_pin(play))
    connect(then_pin(volume), exec_pin(play))
    return then_pin(play)


def build_play_cue(bp):
    editor = fn(bp, "PlayCue")
    editor.add_graph_input_parameter("Sound", object_pin(unreal.SoundBase))
    editor.add_graph_input_parameter("Location", vector_type())
    editor.add_graph_input_parameter("bPositional", basic("bool"))
    editor.add_graph_input_parameter("bCrowd", basic("bool"))
    editor.add_graph_input_parameter("DuckMix", object_pin(unreal.SoundMix))
    editor.add_graph_input_parameter("Wave", object_pin(unreal.SoundWave))
    entry = entry_of(editor)
    valid = call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    connect(need(entry, "Sound", True), need(valid, "Object"))
    gate = branch(editor, then_pin(entry), need(valid, "ReturnValue", True))
    select = call(editor, "/Script/Engine.KismetMathLibrary.SelectFloat")
    connect(need(entry, "bCrowd", True), need(select, "bPickA"))
    connect(need(getter(editor, "CrowdVolume"), "CrowdVolume", True), need(select, "A"))
    connect(need(getter(editor, "SFXVolume"), "SFXVolume", True), need(select, "B"))
    volume_pin = need(select, "ReturnValue", True)
    # SpawnSound always starts immediately, so a Wave override has to go through a
    # component that is configured before Play. Other cues use the spawn nodes.
    wave_valid = call(editor, "/Script/Engine.KismetSystemLibrary.IsValid")
    connect(need(entry, "Wave", True), need(wave_valid, "Object"))
    varied = branch(editor, then_pin(gate), need(wave_valid, "ReturnValue", True))
    current = getter(editor, "NextSlot")
    plus = call(editor, "/Script/Engine.KismetMathLibrary.Add_IntInt")
    connect(need(current, "NextSlot", True), need(plus, "A"))
    lit(plus, "B", "1")
    wrapped = call(editor, "/Script/Engine.KismetMathLibrary.Percent_IntInt")
    connect(need(plus, "ReturnValue", True), need(wrapped, "A"))
    lit(wrapped, "B", "4")
    store = setter(editor, "NextSlot")
    connect(then_pin(varied), exec_pin(store))
    connect(need(wrapped, "ReturnValue", True), need(store, "NextSlot"))
    pending = then_pin(store)
    slots = ("OneShot0", "OneShot1", "OneShot2", "OneShot3")
    for index, slot_name in enumerate(slots):
        if index < len(slots) - 1:
            same = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
            connect(need(current, "NextSlot", True), need(same, "A"))
            lit(same, "B", str(index))
            chosen = branch(editor, pending, need(same, "ReturnValue", True))
            taken = then_pin(chosen)
            pending = BEL.find_else_pin(chosen)
        else:
            taken = pending
        component = getter(editor, slot_name)
        finished = drive_oneshot(
            editor, entry, taken, need(component, slot_name, True), volume_pin,
        )
        push_mix(editor, entry, finished)
    where = branch(editor, BEL.find_else_pin(varied), need(entry, "bPositional", True))
    at = call(editor, "/Script/Engine.GameplayStatics.SpawnSoundAtLocation")
    flat = call(editor, "/Script/Engine.GameplayStatics.SpawnSound2D")
    connect(then_pin(where), exec_pin(at))
    connect(BEL.find_else_pin(where), exec_pin(flat))
    for node in (at, flat):
        connect_self(editor, node, required=False)
        connect(need(entry, "Sound", True), need(node, "Sound"))
        connect(volume_pin, need(node, "VolumeMultiplier"))
        lit(node, "PitchMultiplier", "1.0")
    connect(need(entry, "Location", True), need(at, "Location"))
    connect(need(getter(editor, "PlayerAttenuation"), "PlayerAttenuation", True), need(at, "AttenuationSettings"))
    push_mix(editor, entry, then_pin(at))
    push_mix(editor, entry, then_pin(flat))
    log("PlayCue graph nodes %d" % len(graph_nodes(editor)))


def queue_positional(editor, exec_from, sound_var, location_pin, wave_var=None):
    play = call(editor, "PlayCue")
    connect_self(editor, play)
    connect(exec_from, exec_pin(play))
    connect(need(getter(editor, sound_var), sound_var, True), need(play, "Sound"))
    connect(location_pin, need(play, "Location"))
    lit(play, "bPositional", "true")
    lit(play, "bCrowd", "false")
    if wave_var:
        connect(need(getter(editor, wave_var), wave_var, True), need(play, "Wave"))
    return play


def build_positional_api(bp, function_name, sound_var, retrigger_var, wave_vars=None):
    editor = fn(bp, function_name)
    editor.add_graph_input_parameter("Location", vector_type())
    entry = entry_of(editor)
    now = call(editor, "/Script/Engine.GameplayStatics.GetTimeSeconds")
    connect_self(editor, now)
    last = getter(editor, retrigger_var)
    delta = call(editor, "/Script/Engine.KismetMathLibrary.Subtract_DoubleDouble")
    connect(need(now, "ReturnValue", True), need(delta, "A"))
    connect(need(last, retrigger_var, True), need(delta, "B"))
    window = getter(editor, "MinRetriggerSeconds")
    recent = call(editor, "/Script/Engine.KismetMathLibrary.Less_DoubleDouble")
    connect(need(delta, "ReturnValue", True), need(recent, "A"))
    connect(need(window, "MinRetriggerSeconds", True), need(recent, "B"))
    gate = branch(editor, then_pin(entry), need(recent, "ReturnValue", True))
    store = setter(editor, retrigger_var)
    connect(BEL.find_else_pin(gate), exec_pin(store))
    connect(need(now, "ReturnValue", True), need(store, retrigger_var))
    location = need(entry, "Location", True)
    if not wave_vars:
        queue_positional(editor, then_pin(store), sound_var, location)
    else:
        # MetaSound has no registered WaveAsset random node in this engine.
        # Pick one of the three source waves and pass it as the Wave input.
        rolled = call(editor, "/Script/Engine.KismetMathLibrary.RandomIntegerInRange")
        lit(rolled, "Min", "0")
        lit(rolled, "Max", "2")
        is_first = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
        connect(need(rolled, "ReturnValue", True), need(is_first, "A"))
        lit(is_first, "B", "0")
        first_gate = branch(editor, then_pin(store), need(is_first, "ReturnValue", True))
        queue_positional(editor, then_pin(first_gate), sound_var, location, wave_vars[0])
        is_second = call(editor, "/Script/Engine.KismetMathLibrary.EqualEqual_IntInt")
        connect(need(rolled, "ReturnValue", True), need(is_second, "A"))
        lit(is_second, "B", "1")
        second_gate = branch(editor, BEL.find_else_pin(first_gate), need(is_second, "ReturnValue", True))
        queue_positional(editor, then_pin(second_gate), sound_var, location, wave_vars[1])
        queue_positional(editor, BEL.find_else_pin(second_gate), sound_var, location, wave_vars[2])
    log("function %s" % function_name)


def build_event_handlers(bp):
    editor = fn(bp, "HandleMatchEvent")
    editor.add_graph_input_parameter("Event", basic("byte"))
    editor.add_graph_input_parameter("Location", vector_type())
    entry = entry_of(editor)
    whistle = branch(editor, then_pin(entry), compare_byte(editor, need(entry, "Event", True), 4))
    timer = call(editor, "/Script/Engine.KismetSystemLibrary.K2_SetTimer")
    connect_self(editor, timer)
    connect(then_pin(whistle), exec_pin(timer))
    lit(timer, "FunctionName", "ResolveShortWhistle")
    lit(timer, "Time", "0.05")
    lit(timer, "bLooping", "false")
    pending = setter(editor, "bShortWhistlePending")
    connect(then_pin(timer), exec_pin(pending))
    lit(pending, "bShortWhistlePending", "true")
    hit = branch(editor, BEL.find_else_pin(whistle), compare_byte(editor, need(entry, "Event", True), 5))
    play_hit = call(editor, "PlayBodyHit")
    connect_self(editor, play_hit)
    connect(then_pin(hit), exec_pin(play_hit))
    connect(need(entry, "Location", True), need(play_hit, "Location"))
    foul = branch(editor, BEL.find_else_pin(hit), compare_byte(editor, need(entry, "Event", True), 1))
    boo = call(editor, "PlayCrowdBoo")
    connect_self(editor, boo)
    connect(then_pin(foul), exec_pin(boo))
    card = branch(editor, BEL.find_else_pin(foul), compare_byte(editor, need(entry, "Event", True), 2))
    connect(then_pin(card), exec_pin(boo))
    log("HandleMatchEvent")

    phase = fn(bp, "HandlePhase")
    phase.add_graph_input_parameter("Phase", basic("byte"))
    pentry = entry_of(phase)
    half = branch(phase, then_pin(pentry), compare_byte(phase, need(pentry, "Phase", True), 2))
    full = branch(phase, BEL.find_else_pin(half), compare_byte(phase, need(pentry, "Phase", True), 3))
    clear = setter(phase, "bShortWhistlePending")
    connect(then_pin(half), exec_pin(clear))
    lit(clear, "bShortWhistlePending", "false")
    long = call(phase, "PlayWhistleLong")
    connect_self(phase, long)
    connect(then_pin(clear), exec_pin(long))
    clear2 = setter(phase, "bShortWhistlePending")
    connect(then_pin(full), exec_pin(clear2))
    lit(clear2, "bShortWhistlePending", "false")
    long2 = call(phase, "PlayWhistleLong")
    connect_self(phase, long2)
    connect(then_pin(clear2), exec_pin(long2))
    log("HandlePhase")

    score = fn(bp, "HandleScore")
    score.add_graph_input_parameter("Cats", basic("int"))
    score.add_graph_input_parameter("Ducks", basic("int"))
    sentry = entry_of(score)
    cats_gt = call(score, "/Script/Engine.KismetMathLibrary.Greater_IntInt")
    connect(need(sentry, "Cats", True), need(cats_gt, "A"))
    connect(need(getter(score, "LastCats"), "LastCats", True), need(cats_gt, "B"))
    ducks_gt = call(score, "/Script/Engine.KismetMathLibrary.Greater_IntInt")
    connect(need(sentry, "Ducks", True), need(ducks_gt, "A"))
    connect(need(getter(score, "LastDucks"), "LastDucks", True), need(ducks_gt, "B"))
    either = call(score, "/Script/Engine.KismetMathLibrary.BooleanOR")
    connect(need(cats_gt, "ReturnValue", True), need(either, "A"))
    connect(need(ducks_gt, "ReturnValue", True), need(either, "B"))
    goal = branch(score, then_pin(sentry), need(either, "ReturnValue", True))
    roar = call(score, "PlayGoalRoar")
    connect_self(score, roar)
    connect(then_pin(goal), exec_pin(roar))
    now = call(score, "/Script/Engine.GameplayStatics.GetTimeSeconds")
    connect_self(score, now)
    stamp = setter(score, "LastGoalTime")
    connect(then_pin(roar), exec_pin(stamp))
    connect(need(now, "ReturnValue", True), need(stamp, "LastGoalTime"))
    store_cats = setter(score, "LastCats")
    connect(BEL.find_else_pin(goal), exec_pin(store_cats))
    connect(then_pin(stamp), exec_pin(store_cats))
    connect(need(sentry, "Cats", True), need(store_cats, "LastCats"))
    store_ducks = setter(score, "LastDucks")
    connect(then_pin(store_cats), exec_pin(store_ducks))
    connect(need(sentry, "Ducks", True), need(store_ducks, "LastDucks"))
    log("HandleScore")

    mood = fn(bp, "HandleMood")
    mood.add_graph_input_parameter("Stand", basic("byte"))
    mood.add_graph_input_parameter("Mood", basic("byte"))
    mentry = entry_of(mood)
    is_cheer = branch(mood, then_pin(mentry), compare_byte(mood, need(mentry, "Mood", True), 1))
    now = call(mood, "/Script/Engine.GameplayStatics.GetTimeSeconds")
    connect_self(mood, now)
    since = call(mood, "/Script/Engine.KismetMathLibrary.Subtract_DoubleDouble")
    connect(need(now, "ReturnValue", True), need(since, "A"))
    connect(need(getter(mood, "LastGoalTime"), "LastGoalTime", True), need(since, "B"))
    quiet = call(mood, "/Script/Engine.KismetMathLibrary.Greater_DoubleDouble")
    connect(need(since, "ReturnValue", True), need(quiet, "A"))
    connect(need(getter(mood, "GoalCheerSuppressSeconds"), "GoalCheerSuppressSeconds", True), need(quiet, "B"))
    allow = branch(mood, then_pin(is_cheer), need(quiet, "ReturnValue", True))
    since_cheer = call(mood, "/Script/Engine.KismetMathLibrary.Subtract_DoubleDouble")
    connect(need(now, "ReturnValue", True), need(since_cheer, "A"))
    connect(need(getter(mood, "LastCheerTime"), "LastCheerTime", True), need(since_cheer, "B"))
    spaced = call(mood, "/Script/Engine.KismetMathLibrary.Greater_DoubleDouble")
    connect(need(since_cheer, "ReturnValue", True), need(spaced, "A"))
    lit_node = call(mood, "/Script/Engine.KismetSystemLibrary.MakeLiteralDouble")
    lit(lit_node, "Value", "0.4")
    connect(need(lit_node, "ReturnValue", True), need(spaced, "B"))
    once = branch(mood, then_pin(allow), need(spaced, "ReturnValue", True))
    cheer = call(mood, "PlayCrowdCheer")
    connect_self(mood, cheer)
    connect(then_pin(once), exec_pin(cheer))
    mark = setter(mood, "LastCheerTime")
    connect(then_pin(cheer), exec_pin(mark))
    connect(need(now, "ReturnValue", True), need(mark, "LastCheerTime"))
    log("HandleMood ignores Boo because Foul and Card already play one boo")


def build_whistles(bp):
    editor = fn(bp, "ResolveShortWhistle")
    entry = entry_of(editor)
    gate = branch(editor, then_pin(entry), need(getter(editor, "bShortWhistlePending"), "bShortWhistlePending", True))
    clear = setter(editor, "bShortWhistlePending")
    connect(then_pin(gate), exec_pin(clear))
    lit(clear, "bShortWhistlePending", "false")
    play = call(editor, "PlayCue")
    connect_self(editor, play)
    connect(then_pin(clear), exec_pin(play))
    connect(need(getter(editor, "WhistleShort"), "WhistleShort", True), need(play, "Sound"))
    lit(play, "bPositional", "false")
    lit(play, "bCrowd", "false")
    connect(need(getter(editor, "DuckShort"), "DuckShort", True), need(play, "DuckMix"))
    note = call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    connect_self(editor, note)
    connect(then_pin(play), exec_pin(note))
    lit(note, "InString", "AudioDirector whistle short")

    long = fn(bp, "PlayWhistleLong")
    lentry = entry_of(long)
    play = call(long, "PlayCue")
    connect_self(long, play)
    connect(then_pin(lentry), exec_pin(play))
    connect(need(getter(long, "WhistleLong"), "WhistleLong", True), need(play, "Sound"))
    lit(play, "bPositional", "false")
    lit(play, "bCrowd", "false")
    connect(need(getter(long, "DuckLong"), "DuckLong", True), need(play, "DuckMix"))
    note = call(long, "/Script/Engine.KismetSystemLibrary.PrintString")
    connect_self(long, note)
    connect(then_pin(play), exec_pin(note))
    lit(note, "InString", "AudioDirector whistle long")
    log("whistles")


def build_simple_2d(bp, function_name, sound_var, crowd, message):
    editor = fn(bp, function_name)
    entry = entry_of(editor)
    play = call(editor, "PlayCue")
    connect_self(editor, play)
    connect(then_pin(entry), exec_pin(play))
    connect(need(getter(editor, sound_var), sound_var, True), need(play, "Sound"))
    lit(play, "bPositional", "false")
    lit(play, "bCrowd", "true" if crowd else "false")
    note = call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    connect_self(editor, note)
    connect(then_pin(play), exec_pin(note))
    lit(note, "InString", message)
    log("function %s" % function_name)


def add_component(bp, name):
    handles = SUB.k2_gather_subobject_data_for_blueprint(bp)
    params = unreal.AddNewSubobjectParams()
    params.set_editor_property("parent_handle", handles[0])
    params.set_editor_property("new_class", unreal.AudioComponent)
    try:
        params.set_editor_property("blueprint_context", bp)
    except Exception:
        pass
    added = SUB.add_new_subobject(params)
    handle = added[0] if isinstance(added, tuple) else added
    try:
        SUB.rename_subobject(handle, unreal.Text(name))
    except Exception as exc:
        log("rename %s: %s" % (name, exc))
    data = SUB.k2_find_subobject_data_from_handle(handle)
    comp = SDL.get_object(data)
    log("component %s object %s" % (name, comp.get_name() if comp else None))
    return comp


def build_begin_end(bp):
    graph = BEL.find_event_graph(bp)
    editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
    begin = editor.find_event_node("ReceiveBeginPlay")
    if begin is None:
        BEL.add_event_override(bp, "ReceiveBeginPlay", unreal.IntPoint(0, 0))
        begin = editor.find_event_node("ReceiveBeginPlay")
    if begin is None:
        fail("could not add BeginPlay")
    state = call(editor, "/Script/Engine.GameplayStatics.GetGameState")
    connect_self(editor, state)
    state_exec = BEL.find_execute_pin(state)
    if pin_ok(state_exec):
        connect(then_pin(begin), state_exec)
        after_state = then_pin(state)
    else:
        after_state = then_pin(begin)
    cast = editor.add_cast_node(unreal.SoccerGameState) if hasattr(editor, "add_cast_node") else None
    if cast is None:
        cast = editor.create_node_from_name("Utilities|Casting|CastToSoccerGameState", unreal.Vector2D(0, 0), [])
    if cast is None:
        fail("could not cast to SoccerGameState")
    log("cast pins in=%s out=%s" % pins_of(cast))
    connect(after_state, exec_pin(cast))
    connect(need(state, "ReturnValue", True), find_pin(cast, ("Object", "Input"), False) or need(cast, "Object"))
    store = setter(editor, "CachedState")
    connect(then_pin(cast), exec_pin(store))
    as_pin = find_pin(cast, ("AsSoccerGameState", "As Soccer Game State"), True)
    if as_pin is None:
        _, outs = pins_of(cast)
        object_outs = [name for name in outs if "As" in name or "Soccer" in name]
        if not object_outs:
            fail("cast outputs %s" % (outs,))
        as_pin = need(cast, object_outs[0], True)
    connect(as_pin, need(store, "CachedState"))
    # Bind three delegates. Nodes are created from the cast output pin context when possible.
    bind_match = editor.create_node_from_name("Soccer|Events|BindEventtoOnMatchEvent", unreal.Vector2D(0, 0), [as_pin])
    if bind_match is None:
        bind_match = editor.create_node_from_name("Soccer|Events|BindEventtoOnMatchEvent", unreal.Vector2D(0, 0), [])
    if bind_match is None:
        fail("could not bind OnMatchEvent")
    log("bind match pins in=%s out=%s" % pins_of(bind_match))
    connect(then_pin(store), exec_pin(bind_match))
    connect(as_pin, self_pin(bind_match))
    event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [need(bind_match, "Delegate")])
    if event is None:
        fail("could not create match event")
    log("match event pins in=%s out=%s" % pins_of(event))
    connect(need(event, "OutputDelegate", True), need(bind_match, "Delegate"))
    handler = call(editor, "HandleMatchEvent")
    connect_self(editor, handler)
    connect(then_pin(event), exec_pin(handler))
    connect(need(event, "Event", True), need(handler, "Event"))
    connect(need(event, "Location", True), need(handler, "Location"))

    bind_phase = editor.create_node_from_name("Soccer|Events|BindEventtoOnMatchPhaseChanged", unreal.Vector2D(0, 0), [as_pin])
    if bind_phase is None:
        fail("could not bind OnMatchPhaseChanged")
    connect(then_pin(bind_match), exec_pin(bind_phase))
    connect(as_pin, self_pin(bind_phase))
    phase_event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [need(bind_phase, "Delegate")])
    if phase_event is None:
        fail("could not create phase event")
    connect(need(phase_event, "OutputDelegate", True), need(bind_phase, "Delegate"))
    phase_handler = call(editor, "HandlePhase")
    connect_self(editor, phase_handler)
    connect(then_pin(phase_event), exec_pin(phase_handler))
    connect(need(phase_event, "Phase", True), need(phase_handler, "Phase"))

    bind_score = editor.create_node_from_name("Soccer|Events|BindEventtoOnScoreChanged", unreal.Vector2D(0, 0), [as_pin])
    if bind_score is None:
        fail("could not bind OnScoreChanged")
    connect(then_pin(bind_phase), exec_pin(bind_score))
    connect(as_pin, self_pin(bind_score))
    score_event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [need(bind_score, "Delegate")])
    if score_event is None:
        fail("could not create score event")
    connect(need(score_event, "OutputDelegate", True), need(bind_score, "Delegate"))
    score_handler = call(editor, "HandleScore")
    connect_self(editor, score_handler)
    connect(then_pin(score_event), exec_pin(score_handler))
    connect(need(score_event, "Cats", True), need(score_handler, "Cats"))
    connect(need(score_event, "Ducks", True), need(score_handler, "Ducks"))

    manager = call(editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    connect_self(editor, manager)
    connect(then_pin(bind_score), exec_pin(manager))
    lit(manager, "ActorClass", "/Script/SoccerGame.SoccerCrowdManager")
    bind_mood = editor.create_node_from_name("Soccer|Events|BindEventtoOnCrowdMood", unreal.Vector2D(0, 0), [])
    if bind_mood is None:
        fail("could not bind OnCrowdMood")
    connect(then_pin(manager), exec_pin(bind_mood))
    connect(need(manager, "ReturnValue", True), self_pin(bind_mood))
    mood_event = editor.create_node_from_name("AddEvent|AddCustomEvent...", unreal.Vector2D(0, 0), [need(bind_mood, "Delegate")])
    if mood_event is None:
        fail("could not create mood event")
    connect(need(mood_event, "OutputDelegate", True), need(bind_mood, "Delegate"))
    mood_handler = call(editor, "HandleMood")
    connect_self(editor, mood_handler)
    connect(then_pin(mood_event), exec_pin(mood_handler))
    connect(need(mood_event, "Stand", True), need(mood_handler, "Stand"))
    connect(need(mood_event, "Mood", True), need(mood_handler, "Mood"))
    bound = setter(editor, "bEventsBound")
    connect(then_pin(bind_mood), exec_pin(bound))
    lit(bound, "bEventsBound", "true")
    note = call(editor, "/Script/Engine.KismetSystemLibrary.PrintString")
    connect_self(editor, note)
    connect(then_pin(bound), exec_pin(note))
    lit(note, "InString", "AudioDirector bound")
    log("BeginPlay bindings")


def set_cdo(bp, values):
    compile_ok(bp, "BP_AudioDirector")
    generated = bp.generated_class()
    cdo = unreal.get_default_object(generated)
    for name, value in values.items():
        cdo.set_editor_property(name, value)
        log("default %s = %s" % (name, value.get_name() if hasattr(value, "get_name") else value))
    save(bp)


def build_director(sounds, mix, concurrency, attenuation, variations):
    delete_asset(ROOT + "/BP_AudioDirector")
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.Actor)
    bp = TOOLS.create_asset("BP_AudioDirector", ROOT, unreal.Blueprint, factory)
    if bp is None:
        fail("could not create BP_AudioDirector")
    graph = unreal.BlueprintGraphEditor.get_graph_editor(BEL.find_event_graph(bp))
    add_var(graph, bp, "SFXVolume", basic("real"), "1.0")
    add_var(graph, bp, "CrowdVolume", basic("real"), "1.0")
    add_var(graph, bp, "MinRetriggerSeconds", basic("real"), "0.08")
    add_var(graph, bp, "GoalCheerSuppressSeconds", basic("real"), "4.0")
    add_var(graph, bp, "LastCats", basic("int"), "-1")
    add_var(graph, bp, "LastDucks", basic("int"), "-1")
    add_var(graph, bp, "LastGoalTime", basic("real"), "-10.0")
    add_var(graph, bp, "LastCheerTime", basic("real"), "-10.0")
    add_var(graph, bp, "LastKickTime", basic("real"), "-10.0")
    add_var(graph, bp, "LastPassTime", basic("real"), "-10.0")
    add_var(graph, bp, "LastBodyTime", basic("real"), "-10.0")
    add_var(graph, bp, "LastFallTime", basic("real"), "-10.0")
    add_var(graph, bp, "bShortWhistlePending", basic("bool"), "false")
    add_var(graph, bp, "bEventsBound", basic("bool"), "false")
    add_var(graph, bp, "NextSlot", basic("int"), "0")
    add_var(graph, bp, "CachedState", object_pin(unreal.SoccerGameState), "None")
    for var in (
        "KickSound", "PassSound", "BodySound", "FallSound", "WhistleShort", "WhistleLong",
        "CheerSound", "BooSound", "RoarSound", "DuckShort", "DuckLong",
        "PlayerAttenuation", "SFXConcurrency", "CrowdConcurrency",
        "KickWave0", "KickWave1", "KickWave2", "BodyWave0", "BodyWave1", "BodyWave2",
    ):
        cls = unreal.SoundBase
        if var.startswith("Duck"):
            cls = unreal.SoundMix
        elif "Attenuation" in var:
            cls = unreal.SoundAttenuation
        elif "Concurrency" in var:
            cls = unreal.SoundConcurrency
        elif var.startswith("KickWave") or var.startswith("BodyWave"):
            cls = unreal.SoundWave
        add_var(graph, bp, var, object_pin(cls), "None")
    bed = add_component(bp, "CrowdBed")
    for index in range(4):
        slot = add_component(bp, "OneShot%d" % index)
        slot.set_editor_property("auto_activate", False)
        slot.set_editor_property("volume_multiplier", 1.0)
    bed.set_editor_property("sound", sounds["bed"])
    bed.set_editor_property("auto_activate", True)
    bed.set_editor_property("volume_multiplier", 0.55)
    try:
        bed.set_editor_property("b_allow_spatialization", False)
    except Exception as exc:
        log("spatialization flag: %s" % exc)
    compile_ok(bp, "BP_AudioDirector shell")
    build_play_cue(bp)
    build_positional_api(bp, "PlayKick", "KickSound", "LastKickTime", ("KickWave0", "KickWave1", "KickWave2"))
    build_positional_api(bp, "PlayPass", "PassSound", "LastPassTime")
    build_positional_api(bp, "PlayBodyHit", "BodySound", "LastBodyTime", ("BodyWave0", "BodyWave1", "BodyWave2"))
    build_positional_api(bp, "PlayFall", "FallSound", "LastFallTime")
    build_simple_2d(bp, "PlayCrowdCheer", "CheerSound", True, "AudioDirector cheer")
    build_simple_2d(bp, "PlayCrowdBoo", "BooSound", True, "AudioDirector boo")
    build_simple_2d(bp, "PlayGoalRoar", "RoarSound", True, "AudioDirector goal roar")
    build_whistles(bp)
    build_event_handlers(bp)
    build_begin_end(bp)
    set_cdo(bp, {
        "KickSound": sounds["kick"],
        "PassSound": sounds["pass"],
        "BodySound": sounds["body"],
        "FallSound": sounds["fall"],
        "WhistleShort": sounds["whistle_short"],
        "WhistleLong": sounds["whistle_long"],
        "CheerSound": sounds["cheer"],
        "BooSound": sounds["boo"],
        "RoarSound": sounds["roar"],
        "DuckShort": mix["short"],
        "DuckLong": mix["long"],
        "PlayerAttenuation": attenuation,
        "SFXConcurrency": concurrency["sfx"],
        "CrowdConcurrency": concurrency["crowd"],
        "KickWave0": variations["kick"][0],
        "KickWave1": variations["kick"][1],
        "KickWave2": variations["kick"][2],
        "BodyWave0": variations["body"][0],
        "BodyWave1": variations["body"][1],
        "BodyWave2": variations["body"][2],
    })
    for volume_name in ("sfx_volume", "s_fx_volume"):
        try:
            cdo = unreal.get_default_object(bp.generated_class())
            cdo.set_editor_property(volume_name, 1.0)
            log("default %s = 1.0" % volume_name)
            break
        except Exception as exc:
            log("volume property %s: %s" % (volume_name, exc))
    save(bp)
    return bp


def build_notify(asset_name, cue_name, function_name):
    delete_asset("%s/%s" % (NOTIFY, asset_name))
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.AnimNotify)
    bp = TOOLS.create_asset(asset_name, NOTIFY, unreal.Blueprint, factory)
    if bp is None:
        fail("could not create " + asset_name)
    override = BEL.add_function_override(bp, unreal.Name("GetNotifyName"))
    if override is None:
        fail(asset_name + " could not override GetNotifyName")
    name_graph = unreal.BlueprintGraphEditor.get_graph_editor(override)
    entry = entry_of(name_graph)
    result = result_of(name_graph)
    literal = call(name_graph, "/Script/Engine.KismetSystemLibrary.MakeLiteralString")
    lit(literal, "Value", cue_name)
    connect(need(literal, "ReturnValue", True), need(result, "ReturnValue"))
    try:
        connect(then_pin(entry), exec_pin(result))
    except Exception:
        log(asset_name + " GetNotifyName has no exec pins")
    received = BEL.add_function_override(bp, unreal.Name("Received_Notify"))
    if received is None:
        fail(asset_name + " could not override Received_Notify")
    event_editor = unreal.BlueprintGraphEditor.get_graph_editor(received)
    event = entry_of(event_editor)
    result = result_of(event_editor)
    log("%s notify pins in=%s out=%s" % (asset_name, *pins_of(event)))
    owner = call(event_editor, "/Script/Engine.ActorComponent.GetOwner")
    mesh_pin = find_pin(event, ("MeshComp", "Mesh Comp"), True)
    connect(mesh_pin, self_pin(owner))
    location = call(event_editor, "/Script/Engine.Actor.K2_GetActorLocation")
    connect(need(owner, "ReturnValue", True), self_pin(location))
    director = call(event_editor, "/Script/Engine.GameplayStatics.GetActorOfClass")
    director_exec = BEL.find_execute_pin(director)
    if pin_ok(director_exec):
        connect(then_pin(event), director_exec)
        after_director = then_pin(director)
    else:
        after_director = then_pin(event)
    director_target = find_target_pin(director)
    if director_target is not None:
        connect(need(owner, "ReturnValue", True), director_target)
    lit(director, "ActorClass", ROOT + "/BP_AudioDirector.BP_AudioDirector_C")
    unreal.load_asset(ROOT + "/BP_AudioDirector")
    play = None
    for candidate in (
        "/Game/Audio/BP_AudioDirector.BP_AudioDirector_C:%s" % function_name,
        "BP_AudioDirector_C:%s" % function_name,
        function_name,
    ):
        play = event_editor.add_call_function_node(candidate)
        if play:
            log("%s calls %s" % (asset_name, candidate))
            break
    if play is None:
        fail(asset_name + " could not call " + function_name)
    connect(need(director, "ReturnValue", True), self_pin(play))
    connect(after_director, exec_pin(play))
    connect(need(location, "ReturnValue", True), need(play, "Location"))
    played = call(event_editor, "/Script/Engine.KismetSystemLibrary.MakeLiteralBool")
    lit(played, "Value", "true")
    connect(need(played, "ReturnValue", True), need(result, "ReturnValue"))
    try:
        connect(then_pin(play), exec_pin(result))
    except Exception:
        log(asset_name + " Received_Notify result has no exec pin")
    compile_ok(bp, asset_name)
    save(bp)
    log("notify %s cue %s -> %s" % (asset_name, cue_name, function_name))


def cap_for(wave, limit):
    dur = duration_of(wave)
    if dur > limit + 0.05:
        log("%s is %.2fs; MetaSound stops at %.2fs" % (wave.get_name(), dur, limit))
        return limit
    log("%s plays its full %.2fs" % (wave.get_name(), dur))
    return None


# This brings the first crowd sounds back into BP_AudioDirector: run Tools/ue_crowd_audio.py after it.
def main():
    ensure_dir(ROOT)
    ensure_dir(WAVES)
    ensure_dir(META)
    ensure_dir(MIX)
    ensure_dir(NOTIFY)
    log("importing sources")
    copy_kenney("impactPunch_heavy_000.ogg", "kenney_punch_000.ogg")
    copy_kenney("impactPunch_heavy_002.ogg", "kenney_punch_002.ogg")
    copy_kenney("impactPunch_heavy_004.ogg", "kenney_punch_004.ogg")
    copy_kenney("impactSoft_heavy_000.ogg", "kenney_fall_000.ogg")
    copy_kenney("impactSoft_medium_001.ogg", "kenney_pass_001.ogg")

    kick_a = import_wave(os.path.join(SOURCE, "freesound", "fs_813402.mp3"), "SW_Kick_01")
    kick_b = import_wave(os.path.join(SOURCE, "freesound", "fs_816823.mp3"), "SW_Kick_02")
    kick_c = import_wave(os.path.join(SOURCE, "freesound", "fs_555042.mp3"), "SW_Kick_03")
    long_kick = import_wave(os.path.join(SOURCE, "freesound", "fs_521825.mp3"), "SW_Kick_LongTake")
    pass_wave = import_wave("kenney_pass_001.ogg", "SW_Pass")
    if 0.15 <= duration_of(long_kick) <= 1.2:
        pass_wave = long_kick
        log("pass uses the short Freesound soccer kick")
    else:
        log("pass uses Kenney soft impact; Freesound SoccerBallKick is %.2fs" % duration_of(long_kick))
    body_a = import_wave("kenney_punch_000.ogg", "SW_Body_01")
    body_b = import_wave("kenney_punch_002.ogg", "SW_Body_02")
    body_c = import_wave("kenney_punch_004.ogg", "SW_Body_03")
    fall = import_wave("kenney_fall_000.ogg", "SW_Fall")
    whistle_short = import_wave(os.path.join(SOURCE, "freesound", "fs_218318.mp3"), "SW_Whistle_Short")
    whistle_long = import_wave(os.path.join(SOURCE, "freesound", "fs_568995.mp3"), "SW_Whistle_Long")
    bed = import_wave("crowd_shouting.ogg", "SW_CrowdBed")
    cheer_file = import_wave("cheers.ogg", "SW_Cheer_Short")
    cheer_loop = import_wave(os.path.join(SOURCE, "freesound", "fs_678545.mp3"), "SW_CrowdCheerLoop")
    cheer = cheer_file if 0.2 <= duration_of(cheer_file) <= 6.0 else cheer_loop
    log("cheer source %s" % cheer.get_name())
    boo = import_wave(os.path.join(SOURCE, "freesound", "fs_324893.mp3"), "SW_CrowdBoo")
    roar = import_wave(os.path.join(SOURCE, "freesound", "fs_189821.mp3"), "SW_CrowdGoal")

    master = make_sound_class("SC_Master", None, 1.0)
    sfx = make_sound_class("SC_SFX", master, 0.82)
    crowd = make_sound_class("SC_Crowd", master, 0.48)
    sfx_cc = make_concurrency("SCC_SFX", 4, 0.05, 0.62)
    crowd_cc = make_concurrency("SCC_Crowd", 2, 0.12, 0.45)
    whistle_cc = make_concurrency("SCC_Whistle", 1, 0.05, 1.0)
    attenuation = make_attenuation()
    mix = {
        "short": make_mix("SM_WhistleDuckShort", crowd, 0.28, 0.05, 1.15, 0.55),
        "long": make_mix("SM_WhistleDuckLong", crowd, 0.22, 0.06, 2.6, 0.75),
    }

    def ms(asset_name, waves, loop, stop, cls, cc, att):
        existing = unreal.load_asset("%s/%s" % (META, asset_name))
        if existing is not None and os.environ.get("AUDIO_REBUILD") != "1":
            log("reusing %s" % existing.get_path_name())
            return existing
        return build_metasound(asset_name, waves, loop, stop, cls, cc, att)

    sounds = {
        "kick": ms("MS_Kick", [kick_a, kick_b, kick_c], False, None, sfx, sfx_cc, attenuation),
        "pass": ms("MS_Pass", [pass_wave], False, cap_for(pass_wave, 0.8), sfx, sfx_cc, attenuation),
        "body": ms("MS_BodyHit", [body_a, body_b, body_c], False, None, sfx, sfx_cc, attenuation),
        "fall": ms("MS_Fall", [fall], False, None, sfx, sfx_cc, attenuation),
        "whistle_short": ms("MS_Whistle_Short", [whistle_short], False, cap_for(whistle_short, 1.3), sfx, whistle_cc, None),
        "whistle_long": ms("MS_Whistle_Long", [whistle_long], False, cap_for(whistle_long, 2.5), sfx, whistle_cc, None),
        "bed": ms("MS_CrowdBed", [bed], True, None, crowd, None, None),
        "cheer": ms("MS_CrowdCheer", [cheer], False, cap_for(cheer, 3.5), crowd, crowd_cc, None),
        "boo": ms("MS_CrowdBoo", [boo], False, cap_for(boo, 2.8), crowd, crowd_cc, None),
        "roar": ms("MS_CrowdGoalRoar", [roar], False, cap_for(roar, 5.0), crowd, crowd_cc, None),
    }
    build_director(
        sounds,
        mix,
        {"sfx": sfx_cc, "crowd": crowd_cc},
        attenuation,
        {"kick": (kick_a, kick_b, kick_c), "body": (body_a, body_b, body_c)},
    )
    build_notify("AN_MS_Kick", "MS_Kick", "PlayKick")
    build_notify("AN_MS_Pass", "MS_Pass", "PlayPass")
    build_notify("AN_MS_Fall", "MS_Fall", "PlayFall")
    required = [
        "MS_Kick", "MS_Pass", "MS_Whistle_Short", "MS_Whistle_Long", "MS_BodyHit", "MS_Fall",
        "MS_CrowdBed", "MS_CrowdCheer", "MS_CrowdBoo", "MS_CrowdGoalRoar",
    ]
    for name in required:
        asset = unreal.load_asset("%s/%s" % (META, name))
        if asset is None:
            fail("missing " + name)
        log("cue ok %s (%s)" % (name, asset.get_class().get_name()))
    director = unreal.load_asset(ROOT + "/BP_AudioDirector")
    compile_ok(director, "BP_AudioDirector final")
    log("done")


if __name__ == "__main__":
    try:
        main()
    except Exception:
        log(traceback.format_exc())
        raise
