"""Bake Mass monster vertex animation from the assets listed in -MassVATManifest.

Run this file through Unreal's Python commandlet. Each manifest entry names
the input meshes, material, optional material instance, ordered clips, and
output folder. The input assets are kept separate from the generated VAT set.
"""

import json
import math
from pathlib import Path

import unreal


BASE_STATES = ("Idle", "Walk", "Attack", "Death")
OPTIONAL_STATES = ("Run", "DownedLoop", "GetUp", "Cast")


def require(condition, message):
    if not condition:
        raise RuntimeError(message)
    return condition


def load_asset(path, asset_type):
    asset = unreal.load_asset(path)
    require(isinstance(asset, asset_type), f"Expected {asset_type.__name__}: {path}")
    return asset


def get(obj, name):
    return obj.get_editor_property(name)


def set_props(obj, **properties):
    for name, value in properties.items():
        obj.set_editor_property(name, value)


def ordered_clips(clip_paths, skeleton):
    unknown = set(clip_paths) - set(BASE_STATES + OPTIONAL_STATES)
    require(not unknown, f"Unknown animation states: {sorted(unknown)}")
    require(all(clip_paths.get(state) for state in BASE_STATES), "Idle, Walk, Attack and Death are required")
    states = [state for state in BASE_STATES + OPTIONAL_STATES if state in clip_paths]
    clips = [load_asset(clip_paths[state], unreal.AnimSequence) for state in states]
    require(all(get(clip, "skeleton") == skeleton for clip in clips), "A clip uses a different Skeleton")
    return list(zip(states, clips))


def source_static_mesh(entry, skeletal_mesh, material, assets):
    path = entry["static_mesh"]
    if not entry.get("create_static_source"):
        return load_asset(path, unreal.StaticMesh)

    require(not assets.does_asset_exist(path), f"Static source already exists: {path}")
    utility = unreal.GeometryScript_AssetUtils
    mesh = unreal.DynamicMesh()
    read = unreal.GeometryScriptMeshReadLOD()
    set_props(read, lod_type=unreal.GeometryScriptLODType.RENDER_DATA, lod_index=entry["skeletal_lod"])
    _, status = utility.copy_mesh_from_skeletal_mesh(
        skeletal_mesh, mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(), read)
    require(status == unreal.GeometryScriptOutcomePins.SUCCESS, f"Could not read {skeletal_mesh.get_name()}")
    created, status = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
        mesh, path, unreal.GeometryScriptCreateNewStaticMeshAssetOptions())
    require(status == unreal.GeometryScriptOutcomePins.SUCCESS and created, f"Could not create {path}")
    options = unreal.GeometryScriptCopyMeshToAssetOptions()
    set_props(options, replace_materials=True, new_materials=[material], new_material_slot_names=[material.get_name()])
    _, status = utility.copy_mesh_to_static_mesh(mesh, created, options, unreal.GeometryScriptMeshWriteLOD(),
                                                use_section_materials=False)
    require(status == unreal.GeometryScriptOutcomePins.SUCCESS, f"Could not set the material on {path}")
    require(created.get_num_triangles(0) == mesh.get_triangle_count(), f"{path} changed the triangle count")
    return created


def sequence_entries(clips, rate, tolerance):
    entries = []
    for clip in clips:
        last_source_frame = get(clip, "number_of_sampled_keys") - 1
        # The engine advances at the bake rate but defaults to the source key count.
        # Limit the sample count so the last sample still reaches the authored endpoint.
        last_sample = math.ceil((clip.get_play_length() - tolerance) * rate)
        require(0 < last_sample <= last_source_frame, f"{clip.get_name()} cannot be sampled at {rate} Hz")
        item = unreal.AnimToTextureAnimSequenceInfo()
        set_props(item, anim_sequence=clip)
        if last_sample != last_source_frame:
            set_props(item, use_custom_range=True, start_frame=0, end_frame=last_sample)
        entries.append(item)
    return entries


def configure_material(material, texture, data, frame_channels, uv_channel):
    graph = unreal.MaterialEditingLibrary

    def node(cls, x, y, **values):
        expr = require(graph.create_material_expression(material, cls, x, y), f"Create {cls.__name__}")
        set_props(expr, **values)
        return expr

    def connect(source, target, pin):
        require(graph.connect_material_expressions(source, "", target, pin), f"Connect {pin}")

    uv = node(unreal.MaterialExpressionTextureCoordinate, -900, 500, coordinate_index=uv_channel)
    tex = node(unreal.MaterialExpressionTextureObject, -900, 680, texture=texture,
               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    rows = get(data, "vertex_rows_per_frame")
    frame_count = get(data, "num_frames")
    height = 1 << max(1, (rows * frame_count - 1).bit_length())
    stride = node(unreal.MaterialExpressionConstant, -900, 840, r=rows / height)
    params = [
        (uv, "VertexUV"), (tex, "PositionTex"), (stride, "RowStride"),
        (node(unreal.MaterialExpressionPerInstanceCustomData, -900, 600, data_index=frame_channels["current"]), "Frame"),
    ]
    if "previous" in frame_channels:
        params.extend([
            (node(unreal.MaterialExpressionPerInstanceCustomData, -900, 1020,
                  data_index=frame_channels["previous"]), "PreviousFrame"),
            (node(unreal.MaterialExpressionPerInstanceCustomData, -900, 1180,
                  data_index=frame_channels["blend"]), "PreviousWeight"),
        ])

    def sample(frame, prefix):
        return f"""
float2 {prefix}UV0 = VertexUV + float2(0, floor({frame}) * RowStride);
float2 {prefix}UV1 = VertexUV + float2(0, ceil({frame}) * RowStride);
float3 {prefix}A = Texture2DSampleLevel(PositionTex, PositionTexSampler, {prefix}UV0, 0).rgb;
float3 {prefix}B = Texture2DSampleLevel(PositionTex, PositionTexSampler, {prefix}UV1, 0).rgb;
float3 {prefix}Value = lerp({prefix}A, {prefix}B, frac({frame}));
"""

    code = sample("Frame", "Current")
    result = "CurrentValue"
    if "previous" in frame_channels:
        code += sample("PreviousFrame", "Previous")
        result = "lerp(CurrentValue, PreviousValue, saturate(PreviousWeight))"
    extent, offset = get(data, "VertexSizeBBox"), get(data, "VertexMinBBox")
    code += (f"return {result} * float3({extent.x}, {extent.y}, {extent.z})"
             f" + float3({offset.x}, {offset.y}, {offset.z});")
    inputs = []
    for _, name in params:
        item = unreal.CustomInput()
        set_props(item, input_name=name)
        inputs.append(item)
    world_offset = node(unreal.MaterialExpressionCustom, -500, 500, inputs=inputs,
                        output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, code=code)
    for source, name in params:
        connect(source, world_offset, name)
    world = node(unreal.MaterialExpressionTransform, -190, 500,
                 transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                 transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    connect(world_offset, world, "")
    require(graph.connect_material_property(world, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET),
            f"Connect VAT World Position Offset for {material.get_name()}")
    graph.set_base_material_usage(material, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES, True)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED,
                                 unreal.PropertyAccessChangeNotifyMode.ALWAYS)
    return height


def bake(entry, options):
    assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    library = unreal.AnimToTextureBPLibrary
    graph = unreal.MaterialEditingLibrary
    skeletal = load_asset(entry["skeletal_mesh"], unreal.SkeletalMesh)
    surface = load_asset(entry["material"], unreal.Material)
    skeleton = get(skeletal, "skeleton")
    clips_by_state = ordered_clips(entry["clips"], skeleton)
    clips = [clip for _, clip in clips_by_state]
    require(get(surface, "blend_mode") == unreal.BlendMode.BLEND_MASKED
            and options["fog_parameter"] in {str(name) for name in graph.get_scalar_parameter_names(surface)},
            f"Material must use the Masked Fog graph: {surface.get_name()}")

    folder, name = entry["output_folder"], entry["name"]
    names = (f"SM_{name}_VAT", f"M_{name}_VAT", f"DA_{name}_VAT", f"T_{name}_Position", f"T_{name}_Normal")
    targets = [f"{folder}/{target}" for target in names]
    if entry.get("material_instance"):
        targets.append(f"{folder}/MI_{name}_VAT")
    require(not any(assets.does_asset_exist(path) for path in targets), f"VAT output already exists in {folder}")
    source = source_static_mesh(entry, skeletal, surface, assets)
    require(len(get(source, "static_materials")) == 1, f"{source.get_name()} must have one material slot")
    mesh = require(assets.duplicate_asset(source.get_path_name(), targets[0]), f"Duplicate {source.get_name()}")
    material = require(assets.duplicate_asset(surface.get_path_name(), targets[1]), f"Duplicate {surface.get_name()}")
    uv_index = options["vat_uv_channel"]
    require(library.set_light_map_index(mesh, 0, uv_index, False), "Reserve the VAT UV channel")
    data = require(tools.create_asset(names[2], folder, unreal.AnimToTextureDataAsset, unreal.DataAssetFactory()), "Create VAT data")
    pos = require(tools.create_asset(names[3], folder, unreal.Texture2D, None), "Create position atlas")
    normal = require(tools.create_asset(names[4], folder, unreal.Texture2D, None), "Create normal atlas")

    driver_lod = entry.get("driver_skeletal_lod", entry["skeletal_lod"])
    set_props(data, skeletal_mesh=skeletal, skeletal_lod_index=driver_lod, static_mesh=mesh,
              uv_channel=uv_index, num_driver_triangles=options["driver_triangles"],
              mode=unreal.AnimToTextureMode.VERTEX, precision=unreal.AnimToTexturePrecision.SIXTEEN_BITS,
              vertex_position_texture=pos, vertex_normal_texture=normal, enforce_power_of_two=True,
              max_width=options["maximum_atlas_size"], max_height=options["maximum_atlas_size"])
    count = [get(clip, "number_of_sampled_keys") for clip in clips]
    tolerance = options["time_tolerance"]
    candidate_rate = min(math.floor((keys - 1) / (clip.get_play_length() - tolerance))
                         for keys, clip in zip(count, clips))
    require(candidate_rate > 0, f"{name}: no valid sample rate")
    baked = False
    for rate in [candidate_rate, *(rate for rate in options["lower_sample_rates"] if rate < candidate_rate)]:
        set_props(data, sample_rate=float(rate), anim_sequences=sequence_entries(clips, rate, tolerance))
        if library.animation_to_texture(data):
            baked = True
            break
    require(baked, f"AnimToTexture failed for {name}")
    ranges = list(get(data, "animations"))
    require(len(ranges) == len(clips), f"{name}: baked and authored clip counts differ")
    for (state, clip), frame_range in zip(clips_by_state, ranges):
        duration = (frame_range.end_frame - frame_range.start_frame) / rate
        require(abs(duration - clip.get_play_length()) <= 1.0 / rate + tolerance,
                f"{name} {state}: animation endpoint length changed")
    height = configure_material(material, pos, data, entry["frame_channels"], uv_index)
    require(height <= options["maximum_atlas_size"], f"{name}: atlas height exceeds the configured maximum")

    output_assets = [mesh, material, data, pos, normal]
    selected_material = material
    if entry.get("material_instance"):
        instance = load_asset(entry["material_instance"], unreal.MaterialInstanceConstant)
        selected_material = require(assets.duplicate_asset(instance.get_path_name(), targets[-1]), "Duplicate the Walker material instance")
        graph.set_material_instance_parent(selected_material, material)
        output_assets.append(selected_material)
    mesh.set_material(0, selected_material)
    if entry.get("create_static_source"):
        output_assets.append(source)
    for asset in output_assets:
        require(assets.save_loaded_asset(asset, only_if_is_dirty=False), f"Save {asset.get_path_name()}")
    return {
        "files": [asset.get_path_name() for asset in output_assets],
        "sample_rate": rate, "atlas": [pos.blueprint_get_size_x(), height], "basis_triangles": mesh.get_num_triangles(0),
        "states": {state: {"source": clip.get_path_name(), "start": frame.start_frame, "end": frame.end_frame}
                   for (state, clip), frame in zip(clips_by_state, ranges)}
    }


def main():
    _, _, args = unreal.SystemLibrary.parse_command_line(unreal.SystemLibrary.get_command_line())
    options = {key.lower(): value for key, value in args.items()}
    manifest = Path(require(options.get("massvatmanifest"), "Supply -MassVATManifest=<json path>"))
    config = json.loads(manifest.read_text(encoding="utf-8-sig"))
    result_path = Path(config["result_path"])
    require(unreal.EditorLoadingAndSavingUtils.new_blank_map(False), "AnimToTexture needs an unsaved editor world")
    report = {}
    for entry in config["monsters"]:
        marker = entry["name"]
        unreal.log(f"MassMonsterVAT start {marker}")
        report[marker] = bake(entry, config)
        result_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        unreal.log(f"MassMonsterVAT verified {marker} {json.dumps(report[marker])}")


if __name__ == "__main__":
    main()
