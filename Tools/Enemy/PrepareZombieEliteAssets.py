"""Copy and retarget Zombie Elite inputs. Run with -ZombieEliteManifest=<json>."""

import json
from pathlib import Path

import unreal


ASSETS = unreal.EditorAssetLibrary


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def load(path):
    return require(unreal.load_asset(path), f"Could not load {path}")


def copy(source, destination):
    if ASSETS.does_asset_exist(destination):
        return load(destination)
    asset = require(ASSETS.duplicate_asset(source, destination), f"Could not copy {source} to {destination}")
    save(asset)
    return asset


def save(asset):
    require(ASSETS.save_loaded_asset(asset, only_if_is_dirty=False), f"Could not save {asset.get_path_name()}")


def author_mechatitan_retargeter(settings, source, target):
    folder = settings["root"] + "/Brute/Retarget"
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    rig_name = "IK_Mechatitan_ZombieElite"
    rig_path = f"{folder}/{rig_name}"
    rig = load(rig_path) if ASSETS.does_asset_exist(rig_path) else require(
        tools.create_asset(rig_name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory()), rig_path)
    controller = unreal.IKRigController.get_controller(rig)
    require(controller.set_skeletal_mesh(source), "Could not set Mechatitan IK preview mesh")
    require(controller.apply_auto_generated_retarget_definition(), "No generated Mechatitan chain definition")
    save(rig)

    retarget_name = "RTG_Mechatitan_To_ZombieElite"
    retarget_path = f"{folder}/{retarget_name}"
    if ASSETS.does_asset_exist(retarget_path):
        return load(retarget_path)
    retargeter = require(tools.create_asset(retarget_name, folder, unreal.IKRetargeter,
                                          unreal.IKRetargetFactory()), retarget_path)
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    source_side = unreal.RetargetSourceOrTarget.SOURCE
    target_side = unreal.RetargetSourceOrTarget.TARGET
    controller.set_ik_rig(source_side, rig)
    controller.set_ik_rig(target_side, load(settings["mainRig"]))
    controller.set_preview_mesh(source_side, source)
    controller.set_preview_mesh(target_side, target)
    controller.add_default_ops()
    controller.assign_ik_rig_to_all_ops(source_side, rig)
    controller.assign_ik_rig_to_all_ops(target_side, load(settings["mainRig"]))
    controller.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    controller.auto_align_all_bones(target_side)
    save(retargeter)
    return retargeter


def retarget(root, spec, source, target, retargeter):
    folder = f"{root}/{spec['folder']}"
    pending = [path for path in spec["paths"] if not ASSETS.does_asset_exist(f"{folder}/{path.rsplit('/', 1)[-1]}")]
    if pending:
        inputs = unreal.IKRetargetBatchOperationInputs()
        inputs.source_mesh = source
        inputs.target_mesh = target
        inputs.ik_retarget_asset = retargeter
        inputs.target_path = folder
        inputs.assets_to_retarget = [ASSETS.find_asset_data(path) for path in pending]
        inputs.include_referenced_assets = True
        inputs.overwrite_existing_files = False
        for item in unreal.IKRetargetBatchOperation.run_batch_retarget(inputs):
            output_path = str(item.package_name)
            require(output_path.startswith(folder + "/"), f"Retarget outside output folder: {output_path}")
            save(load(output_path))
    target_skeleton = target.get_editor_property("skeleton")
    for path in spec["paths"]:
        output = load(f"{folder}/{path.rsplit('/', 1)[-1]}")
        require(output.get_editor_property("skeleton") == target_skeleton,
                f"Wrong target skeleton for {output.get_path_name()}")
        unreal.log(f"ZombieEliteRetarget {path} -> {output.get_path_name()}")


def update_locomotion(settings):
    root = settings["root"]
    gait_clips = {variant["walk"] for variant in settings["variants"]}
    for destination, source in settings["copies"].items():
        if destination in gait_clips:
            copy(source, f"{root}/{destination}")
    for spec in settings["retargets"]:
        paths = [path for path in spec["paths"] if f"{spec['folder']}/{path.rsplit('/', 1)[-1]}" in gait_clips]
        if paths:
            require(spec["source"] == "manny", f"Unexpected locomotion retarget source in {spec['folder']}")
            variant = spec["folder"].split("/")[0]
            retarget(root, dict(spec, paths=paths), load(settings["mannyMesh"]),
                     load(f"{root}/{variant}/SK_Zombie{variant}"), load(settings["mannyRetargeter"]))

    # Preserve the generated 1D segment's normalized endpoints and sample order.
    # Above the idle transition, the speed axis extrapolates the full gait pose's cadence.
    blend_speed = settings["locomotionBlendSpeed"]
    for variant in settings["variants"]:
        name = variant["name"]
        gait_path = f"{root}/{variant['walk']}"
        gait = load(gait_path)
        blend = load(f"{root}/{name}/BS_Zombie{name}")
        axes = blend.get_editor_property("blend_parameters")
        axis = axes[0]
        samples = blend.get_editor_property("sample_data")
        require(axis.get_editor_property("min") == 0 and len(samples) == 2,
                f"Unexpected locomotion axis in {blend.get_path_name()}")
        require(samples[0].get_editor_property("sample_value").x == 0
                and samples[1].get_editor_property("sample_value").x == axis.get_editor_property("max"),
                f"Unexpected locomotion samples in {blend.get_path_name()}")
        sample_rate = blend_speed / (variant["gaitGroundSpeed"] * gait.get_editor_property("rate_scale"))
        require(0.01 <= sample_rate <= 64.0, f"Invalid sample rate for {gait_path}")
        gait.set_editor_property("enable_root_motion", False)
        gait.set_editor_property("force_root_lock", True)
        gait.set_editor_property("root_motion_root_lock", unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
        save(gait)

        axis.set_editor_property("max", blend_speed)
        axes[0] = axis
        blend.set_editor_property("blend_parameters", axes)
        moving_sample = samples[1]
        moving_sample.set_editor_property("animation", gait)
        moving_sample.set_editor_property("sample_value", unreal.Vector(blend_speed, 0.0, 0.0))
        moving_sample.set_editor_property("rate_scale", sample_rate)
        samples[1] = moving_sample
        blend.set_editor_property("sample_data", samples)
        blend.set_editor_property("scale_animation", True)
        save(blend)
        unreal.log(f"ZombieEliteStride {name}: {gait_path}, {variant['gaitGroundSpeed']:.2f} cm/s, "
                   f"blend endpoint {blend_speed:.1f} cm/s at {sample_rate:.5f}x")


def main():
    _, switches, args = unreal.SystemLibrary.parse_command_line(unreal.SystemLibrary.get_command_line())
    manifest = Path(require(args.get("ZombieEliteManifest"), "Pass -ZombieEliteManifest=<json>"))
    settings = json.loads(manifest.read_text(encoding="utf-8-sig"))
    root = settings["root"]
    require(root.startswith("/Game/") and not root.endswith("/"), "Invalid output package")
    if "ZombieEliteLocomotionOnly" in switches:
        update_locomotion(settings)
        return
    for destination, source in settings["copies"].items():
        require(not source.startswith(root + "/"), f"Copy uses output as its input: {source}")
        copy(source, f"{root}/{destination}")

    manny = load(settings["mannyMesh"])
    existing_retargeter = load(settings["mannyRetargeter"])
    brute = load(f"{root}/Brute/SK_ZombieBrute")
    for spec in settings["retargets"]:
        target = load(f"{root}/Riot/SK_ZombieRiot") if spec["folder"].startswith("Riot/") else brute
        if spec["source"] == "manny":
            retarget(root, spec, manny, target, existing_retargeter)
        else:
            source = load(settings["mechatitanMesh"])
            retarget(root, spec, source, target, author_mechatitan_retargeter(settings, source, target))
    unreal.log("ZombieElitePrepare complete")


if __name__ == "__main__":
    main()
