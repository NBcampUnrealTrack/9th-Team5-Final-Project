"""Bind shared VAT blending, render pose history and hit flash to -MassVATInventory configs."""

import json
from pathlib import Path

import unreal


GRAPH = unreal.MaterialEditingLibrary
BASE_COLOR = unreal.MaterialProperty.MP_BASE_COLOR
OPACITY_MASK = unreal.MaterialProperty.MP_OPACITY_MASK
WPO = unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET
RENDER_HISTORY = {
    "Frame": ("RenderPrevFrame", 5),
    "PreviousFrame": ("RenderPrevBlendFrame", 6),
    "PreviousWeight": ("RenderPrevBlendWeight", 7),
}


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def value(obj, name):
    return obj.get_editor_property(name)


def package(obj):
    return obj.get_path_name().split(".", 1)[0]


def connect(source, target, pin="", output=""):
    require(GRAPH.connect_material_expressions(source, output, target, pin),
            f"Could not connect {source.get_name()} [{output}] to {target.get_name()} [{pin}]")


def expression(owner, expression_type, x, y, **properties):
    create = (GRAPH.create_material_expression_in_function if isinstance(owner, unreal.MaterialFunction)
              else GRAPH.create_material_expression)
    node = require(create(owner, expression_type, x, y), f"Could not create {expression_type.__name__}")
    if properties:
        node.set_editor_properties(properties)
    return node


def expression_inputs(owner, node):
    get_sources = (GRAPH.get_inputs_for_material_function_expression if isinstance(owner, unreal.MaterialFunction)
                   else GRAPH.get_inputs_for_material_expression)
    return dict(zip(GRAPH.get_material_expression_input_names(node), get_sources(owner, node), strict=True))


def custom_inputs(names):
    pins = []
    for name in names:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    return pins


def create_function(path):
    folder, name = path.rsplit("/", 1)
    factory = unreal.MaterialFunctionFactoryNew()
    function = require(unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.MaterialFunction, factory), f"Could not create {path}")
    input_type = unreal.FunctionInputType
    inputs = [
        ("VertexUV", input_type.FUNCTION_INPUT_VECTOR2),
        ("PositionTex", input_type.FUNCTION_INPUT_TEXTURE2D),
        ("RowStride", input_type.FUNCTION_INPUT_SCALAR),
        ("Frame", input_type.FUNCTION_INPUT_SCALAR),
        ("PreviousFrame", input_type.FUNCTION_INPUT_SCALAR),
        ("PreviousWeight", input_type.FUNCTION_INPUT_SCALAR),
        ("BoundsSize", input_type.FUNCTION_INPUT_VECTOR3),
        ("BoundsMin", input_type.FUNCTION_INPUT_VECTOR3),
        ("SurfaceColor", input_type.FUNCTION_INPUT_VECTOR3),
        ("HitFlashColor", input_type.FUNCTION_INPUT_VECTOR3),
        ("HitFlashAmount", input_type.FUNCTION_INPUT_SCALAR),
    ]
    nodes = dict((label, expression(function, unreal.MaterialExpressionFunctionInput, -850, index * 170,
                                    input_name=label, input_type=kind, sort_priority=index))
                 for index, (label, kind) in enumerate(inputs))

    pose_names = tuple(label for label, _ in inputs[:8])
    pose = expression(function, unreal.MaterialExpressionCustom, -280, 430,
                      output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      inputs=custom_inputs(pose_names), code="""
float2 CurrentUV0 = VertexUV + float2(0, floor(Frame) * RowStride);
float2 CurrentUV1 = VertexUV + float2(0, ceil(Frame) * RowStride);
float3 CurrentA = Texture2DSampleLevel(PositionTex, PositionTexSampler, CurrentUV0, 0).rgb;
float3 CurrentB = Texture2DSampleLevel(PositionTex, PositionTexSampler, CurrentUV1, 0).rgb;
float3 Position = lerp(CurrentA, CurrentB, frac(Frame));
if (PreviousWeight > 0.0)
{
    float2 PreviousUV0 = VertexUV + float2(0, floor(PreviousFrame) * RowStride);
    float2 PreviousUV1 = VertexUV + float2(0, ceil(PreviousFrame) * RowStride);
    float3 PreviousA = Texture2DSampleLevel(PositionTex, PositionTexSampler, PreviousUV0, 0).rgb;
    float3 PreviousB = Texture2DSampleLevel(PositionTex, PositionTexSampler, PreviousUV1, 0).rgb;
    float3 PreviousPosition = lerp(PreviousA, PreviousB, frac(PreviousFrame));
    Position = lerp(Position, PreviousPosition, saturate(PreviousWeight));
}
return Position * BoundsSize + BoundsMin;
""".strip())
    for label in pose_names:
        connect(nodes[label], pose, label)
    pose_output = expression(function, unreal.MaterialExpressionFunctionOutput, 240, 430,
                             output_name="LocalOffset", sort_priority=0)
    connect(pose, pose_output)

    flash_weight = expression(function, unreal.MaterialExpressionSaturate, -500, 1520)
    connect(nodes["HitFlashAmount"], flash_weight)
    flash = expression(function, unreal.MaterialExpressionLinearInterpolate, -280, 1520)
    connect(nodes["SurfaceColor"], flash, "A")
    connect(nodes["HitFlashColor"], flash, "B")
    connect(flash_weight, flash, "Alpha")
    flash_output = expression(function, unreal.MaterialExpressionFunctionOutput, 240, 1520,
                              output_name="FlashedColor", sort_priority=1)
    connect(flash, flash_output)
    return function


def bind_function_render_history(function):
    nodes = GRAPH.get_material_function_expressions(function)
    local_offset, = (node for node in nodes if isinstance(node, unreal.MaterialExpressionFunctionOutput)
                     and str(value(node, "output_name")) == "LocalOffset")
    source, = GRAPH.get_inputs_for_material_function_expression(function, local_offset)
    scalar = unreal.FunctionInputType.FUNCTION_INPUT_SCALAR
    history_names = {name for name, _ in RENDER_HISTORY.values()}
    function_inputs = {str(value(node, "input_name")): node for node in nodes
                       if isinstance(node, unreal.MaterialExpressionFunctionInput)}
    changed = not isinstance(source, unreal.MaterialExpressionPreviousFrameSwitch)
    if changed:
        # Bounds restoration is inside the Custom. Keep the original fully restored pose on the current branch.
        current = require(source if isinstance(source, unreal.MaterialExpressionCustom) else None,
                          "Expected LocalOffset to be fed directly by the VAT position Custom")
        require(not history_names.intersection(function_inputs), "Unexpected partial VAT render history inputs")
        current_inputs = expression_inputs(function, current)
        require(all(current_inputs.get(pin) == function_inputs[pin] for pin in RENDER_HISTORY),
                "Unexpected current VAT pose frame inputs")
        x, y = GRAPH.get_material_expression_node_position(current)
        input_x, _ = GRAPH.get_material_expression_node_position(function_inputs["Frame"])
        next_priority = max(value(node, "sort_priority") for node in function_inputs.values()) + 1
        next_y = max(GRAPH.get_material_expression_node_position(node)[1] for node in function_inputs.values()) + 170
        for i, (name, _) in enumerate(RENDER_HISTORY.values()):
            function_inputs[name] = expression(function, unreal.MaterialExpressionFunctionInput, input_x, next_y + i * 170,
                                               input_name=name, input_type=scalar, sort_priority=next_priority + i)

        previous = require(GRAPH.duplicate_material_expression(None, function, current),
                           "Could not duplicate the VAT position Custom")
        previous.set_editor_property("material_expression_editor_y", y + 420)
        for pin, (name, _) in RENDER_HISTORY.items():
            connect(function_inputs[name], previous, pin)

        output_x, output_y = GRAPH.get_material_expression_node_position(local_offset)
        source = expression(function, unreal.MaterialExpressionPreviousFrameSwitch, output_x, output_y)
        local_offset.set_editor_property("material_expression_editor_x", output_x + 260)
        connect(current, source, "Current Frame")
        connect(previous, source, "Previous Frame")
        connect(source, local_offset)

    branches = expression_inputs(function, source)
    current, previous = branches["Current Frame"], branches["Previous Frame"]
    require(isinstance(current, unreal.MaterialExpressionCustom)
            and isinstance(previous, unreal.MaterialExpressionCustom) and current != previous
            and value(current, "code") == value(previous, "code"), "Unexpected VAT pose Custom branches")
    current_inputs = expression_inputs(function, current)
    expected_previous_inputs = current_inputs.copy()
    for pin, (name, _) in RENDER_HISTORY.items():
        history = function_inputs.get(name)
        require(history and value(history, "input_type") == scalar and current_inputs.get(pin) == function_inputs[pin],
                f"Invalid VAT pose input {pin} or {name}")
        expected_previous_inputs[pin] = history
    require(expression_inputs(function, previous) == expected_previous_inputs,
            "Incorrect connections on the previous VAT pose Custom")
    return changed


def material_plan(record, assets, function_path):
    config = require(assets.load_asset(record["config"]), f"Could not load {record['config']}")
    traits = value(value(config, "config"), "traits")
    trait = require(next((item for item in traits if isinstance(item, unreal.ASMassMonsterVisualizationTrait)), None),
                    f"Missing visualization trait on {config.get_name()}")
    presentation = value(trait, "skeletal_presentation")
    vat = value(presentation, "vertex_animation")
    require(vat and vat.get_path_name() == record["vat"], f"Unexpected VAT binding on {config.get_name()}")
    descriptor = value(trait, "static_mesh_instance_desc")
    meshes = list(value(descriptor, "meshes"))
    require(len(meshes) == 1 and len(value(meshes[0], "material_overrides")) == 1,
            f"Expected one VAT mesh with one material override on {config.get_name()}")
    interface = value(meshes[0], "material_overrides")[0]
    material = interface
    while isinstance(material, unreal.MaterialInstance):
        material = value(material, "parent")
    require(isinstance(material, unreal.Material) and package(material).startswith("/Game/ApocalypseSurvival/"),
            f"VAT base material is not owned by the project on {config.get_name()}")
    require(package(config).startswith("/Game/ApocalypseSurvival/"), "Refusing to modify an external Config")
    require(value(material, "blend_mode") == unreal.BlendMode.BLEND_MASKED
            and "FogMaskReady" in {str(name) for name in GRAPH.get_scalar_parameter_names(material)},
            f"Missing masked Mass fog material on {config.get_name()}")
    transform = GRAPH.get_material_property_input_node(material, WPO)
    require(isinstance(transform, unreal.MaterialExpressionTransform),
            f"Expected the instance-to-world VAT offset on {material.get_name()}")
    old_pose, = GRAPH.get_inputs_for_material_expression(material, transform)
    opacity = GRAPH.get_material_property_input_node(material, OPACITY_MASK)
    require(opacity, f"Missing opacity mask on {material.get_name()}")
    source = GRAPH.get_material_property_input_node(material, BASE_COLOR)
    require(source, f"Missing Base Color input on {material.get_name()}")
    plan = {"config": config, "trait": trait, "presentation": presentation, "vat": vat, "interface": interface,
            "material": material, "transform": transform, "opacity": opacity, "old_pose": old_pose}
    if isinstance(old_pose, unreal.MaterialExpressionMaterialFunctionCall):
        require(package(value(old_pose, "material_function")) == function_path and source == old_pose
                and GRAPH.get_material_property_input_node_output_name(material, BASE_COLOR) == "FlashedColor",
                f"Unexpected material function already connected in {material.get_name()}")
        return plan

    require(isinstance(old_pose, unreal.MaterialExpressionCustom), f"Unexpected VAT expression on {material.get_name()}")
    inputs = expression_inputs(material, old_pose)
    require(value(inputs["PositionTex"], "texture") == value(vat, "vertex_position_texture"),
            f"Unexpected position atlas on {material.get_name()}")
    require(value(inputs["Frame"], "data_index") == 0, f"Unexpected frame channel on {material.get_name()}")
    plan.update(inputs=inputs, surface=source,
                surface_output=GRAPH.get_material_property_input_node_output_name(material, BASE_COLOR))
    return plan


def bind_material_render_history(material, call, function):
    inputs = expression_inputs(material, call)
    history = dict(RENDER_HISTORY.values())
    missing_pins = history.keys() - inputs.keys()
    if missing_pins:
        require(call.set_material_function(function), f"Could not refresh VAT function pins on {material.get_name()}")
        refreshed = expression_inputs(material, call)
        require(all(refreshed.get(pin) == node for pin, node in inputs.items()),
                f"Existing VAT input links changed on {material.get_name()}")
        inputs = refreshed

    x, y = GRAPH.get_material_expression_node_position(call)
    for i, (pin, channel) in enumerate(history.items()):
        require(pin in inputs, f"Missing {pin} on {material.get_name()}")
        if inputs[pin] is None:
            node = expression(material, unreal.MaterialExpressionPerInstanceCustomData,
                              x - 310, y + 1040 + i * 100, data_index=channel)
            connect(node, call, pin)

    bound = expression_inputs(material, call)
    require(all(isinstance(bound[pin], unreal.MaterialExpressionPerInstanceCustomData)
                and value(bound[pin], "data_index") == channel for pin, channel in history.items()),
            f"Unexpected render history channels on {material.get_name()}")
    require(all(bound[pin] == node for pin, node in inputs.items() if pin not in history),
            f"Existing VAT inputs changed on {material.get_name()}")
    return bool(missing_pins) or any(inputs[pin] is None for pin in history)


def set_presentation(plan, function):
    material = plan["material"]
    old_pose = plan["old_pose"]
    if "inputs" in plan:
        inputs = plan["inputs"]
        vat = plan["vat"]
        for label, channel, offset in (("PreviousFrame", 2, 540), ("PreviousWeight", 3, 720)):
            if label in inputs:
                require(value(inputs[label], "data_index") == channel, f"Incorrect {label} channel in {material.get_name()}")
            else:
                inputs[label] = expression(material, unreal.MaterialExpressionPerInstanceCustomData,
                                           -650, offset, data_index=channel)
        for label, field, offset in (("BoundsSize", "VertexSizeBBox", 895), ("BoundsMin", "VertexMinBBox", 1075)):
            vector = value(vat, field)
            inputs[label] = expression(material, unreal.MaterialExpressionConstant3Vector, -650, offset,
                                       constant=unreal.LinearColor(vector.x, vector.y, vector.z, 1.0))

        flash_vertex = expression(material, unreal.MaterialExpressionPerInstanceCustomData, -650, 1335, data_index=4)
        flash_pixel = expression(material, unreal.MaterialExpressionVertexInterpolator, -390, 1335)
        connect(flash_vertex, flash_pixel)
        color = expression(material, unreal.MaterialExpressionVectorParameter, -650, 1515,
                           parameter_name="HitFlashColor", default_value=value(plan["presentation"], "hit_flash_color"))
        call = expression(material, unreal.MaterialExpressionMaterialFunctionCall, -100, 650)
        require(call.set_material_function(function), f"Could not bind shared VAT function to {material.get_name()}")
        for label, node in inputs.items():
            connect(node, call, label)
        connect(plan["surface"], call, "SurfaceColor", plan["surface_output"])
        connect(color, call, "HitFlashColor")
        connect(flash_pixel, call, "HitFlashAmount")
        connect(call, plan["transform"], output="LocalOffset")
        require(GRAPH.connect_material_property(call, "FlashedColor", BASE_COLOR),
                f"Could not bind hit flash to Base Color on {material.get_name()}")
        if not any(old_pose in GRAPH.get_inputs_for_material_expression(material, node)
                   for node in GRAPH.get_material_expressions(material) if node != old_pose):
            GRAPH.delete_material_expression(material, old_pose)
    else:
        call = old_pose
    history_changed = bind_material_render_history(material, call, function)
    require(GRAPH.get_material_property_input_node(material, OPACITY_MASK) == plan["opacity"],
            f"Fog opacity changed on {material.get_name()}")
    require(GRAPH.get_material_property_input_node(material, BASE_COLOR) == call
            and GRAPH.get_material_property_input_node_output_name(material, BASE_COLOR) == "FlashedColor"
            and list(GRAPH.get_inputs_for_material_expression(material, plan["transform"])) == [call],
            f"Shared VAT function is not connected on {material.get_name()}")

    presentation = plan["presentation"]
    config_changed = not value(presentation, "use_extended_vat_custom_data")
    if config_changed:
        presentation.set_editor_property("use_extended_vat_custom_data", True)
        plan["trait"].set_editor_property("skeletal_presentation", presentation)
    return {"material": "inputs" in plan or history_changed, "config": config_changed}


def main(options=None):
    if options is None:
        _, _, args = unreal.SystemLibrary.parse_command_line(unreal.SystemLibrary.get_command_line())
        options = {key.lower(): value for key, value in args.items()}
    inventory_path = Path(require(options.get("massvatinventory"), "Supply -MassVATInventory=<4.1 inventory JSON>"))
    function_path = require(options.get("massvatfunction"), "Supply -MassVATFunction=<project asset path>")
    result_path = Path(require(options.get("massvatresult"), "Supply -MassVATResult=<JSON path>"))
    require(function_path.startswith("/Game/ApocalypseSurvival/"), "Use a project-owned material function")

    inventory = json.loads(inventory_path.read_text(encoding="utf-8-sig"))
    require(not inventory["errors"], "The Config inventory contains read errors")
    assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    plans = [material_plan(record, assets, function_path) for record in inventory["visualization_configs"] if record["vat"]]
    require(plans, "The Config inventory contains no animated VAT monsters")
    require(len({package(plan["material"]) for plan in plans}) == len(plans),
            "VAT materials shared between Configs require separate planning")
    names = {package(plan[name]) for plan in plans for name in ("material", "config")}
    dirty = {item.get_path_name() for item in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()}
    require(not dirty.intersection(names | {function_path}), "A target asset already has unsaved edits")
    function = assets.load_asset(function_path) if assets.does_asset_exist(function_path) else create_function(function_path)
    require(isinstance(function, unreal.MaterialFunction), f"{function_path} is not a material function")
    referencers = {str(asset.package_name) for asset in GRAPH.get_materials_referencing_function(function)}
    require(referencers <= {package(plan["material"]) for plan in plans},
            "Inventory omits materials that reference the shared VAT function")
    function_changed = bind_function_render_history(function)

    changes = [set_presentation(plan, function) for plan in plans]
    if function_changed:
        GRAPH.update_material_function(function)
    shader_errors = {}
    for plan, change in zip(plans, changes, strict=True):
        if function_changed or change["material"]:
            material = plan["material"]
            shader_errors[package(material)] = list(GRAPH.recompile_material(material))
    require(not any(shader_errors.values()), f"VAT material shader errors: {shader_errors}")
    if function_changed:
        require(assets.save_loaded_asset(function, False), f"Could not save {function_path}")
    result = {}
    for plan, change in zip(plans, changes, strict=True):
        for key in ("material", "config"):
            asset = plan[key]
            if change[key]:
                require(assets.save_loaded_asset(asset, False), f"Could not save {asset.get_path_name()}")
        result[package(plan["config"])] = {
            "material": package(plan["material"]), "material_binding": package(plan["interface"]),
            "shared_function": function_path, "atlas": package(value(plan["vat"], "vertex_position_texture")),
            "extended_vat": True, "kept_opacity_mask": True,
            "render_history_channels": dict(RENDER_HISTORY.values()),
            "saved_function": function_changed, "saved_material": change["material"], "saved_config": change["config"],
            "shader_errors": shader_errors.get(package(plan["material"])),
        }
    result_path.write_text(json.dumps(result, indent=2), encoding="utf-8")
    unreal.log(f"MassMonsterVAT graphs verified for {len(plans)} animated Configs")


if __name__ == "__main__":
    main()
