"""Prepare review copies for the giant's Manny mesh without changing the boss."""
import hashlib
import json
from pathlib import Path

import unreal

PROJECT = Path(unreal.Paths.project_dir()).resolve()
SOURCE = '/Game/EssentialGreatSwordAnimationPack'
DEST = '/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170'
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
LIBRARY = unreal.EditorAssetLibrary


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def create(name, folder, cls, factory):
    path = folder + '/' + name
    existing = LIBRARY.load_asset(path) if LIBRARY.does_asset_exist(path) else None
    if existing:
        require(isinstance(existing, cls), 'Unexpected asset at ' + path)
        return existing
    return require(TOOLS.create_asset(name, folder, cls, factory), 'Cannot create ' + path)


def snapshot():
    paths = list((PROJECT / 'Content/EssentialGreatSwordAnimationPack').rglob('*'))
    paths += list((PROJECT / 'Content/ApocalypseSurvival/Characters/Enemy/HumanoidBoss').glob('*.uasset'))
    return {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths if p.is_file()}


before = snapshot()
source_mesh = require(unreal.load_asset(SOURCE + '/Demo/Mannequin/Character/Mesh/SK_Mannequin'), 'Missing source mesh')
target_mesh = require(unreal.load_asset('/Game/ContentPack/Characters/Mannequins/Meshes/SKM_Manny_Simple'), 'Missing Manny mesh')
rigs = []
for name, mesh in [('IK_Asset170_UE4', source_mesh), ('IK_Asset170_Manny', target_mesh)]:
    existing = LIBRARY.does_asset_exist(DEST + '/Retarget/' + name)
    rig = create(name, DEST + '/Retarget', unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    if not existing:
        controller = unreal.IKRigController.get_controller(rig)
        require(controller.set_skeletal_mesh(mesh), 'Cannot set rig mesh')
        require(controller.apply_auto_generated_retarget_definition(), 'No recognized retarget template')
        require(controller.apply_auto_fbik(), 'Cannot generate IK setup')
        require(LIBRARY.save_loaded_asset(rig), 'Cannot save IK rig')
    rigs.append(rig)

existing = LIBRARY.does_asset_exist(DEST + '/Retarget/RTG_Asset170_UE4_To_Manny')
retargeter = create('RTG_Asset170_UE4_To_Manny', DEST + '/Retarget', unreal.IKRetargeter, unreal.IKRetargetFactory())
if not existing:
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE, rigs[0])
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, rigs[1])
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.SOURCE, source_mesh)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET, target_mesh)
    controller.add_default_ops()
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE, rigs[0])
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET, rigs[1])
    controller.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    controller.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    require(LIBRARY.save_loaded_asset(retargeter), 'Cannot save retargeter')

groups = {'2H_Attack', '2H_Attack_Charge', '2H_Hurt', '2H-A_Walk', '2H-B_Walk', '2H-A_Jog', '2H-B_Jog'}
shared = {'Idle', 'Run', 'AirAttack', 'PlungeAttack', 'Power', 'Hurt_Die', 'Guard_Idle', 'Guard_Hit-Stun', 'Hurt_Air-Downed'}
one_hand_groups = {stance + '_' + action for stance in ['1H-A', '1H-B'] for action in ['Walk', 'Jog', 'Brake', 'Idle_to_Jog']}
phase_one_selected = {'1H_Attack_%02d_Seq' % i for i in [1, 2, 3, 4, 6, 8, 9, 13, 14]}
phase_one_selected.update({'2H-B_Turn-in-place_L_Seq', '2H-B_Turn-in-place_R_Seq', '1H_Hurt_Light_F_Seq', 'Stun_End_2H-B_Seq', '1H_Attack_Charge_03_Seq', '1H_Attack_Charge_Begin_Seq', '1H_Attack_Charge_Loop_Seq'})
phase_one_selected.update({'1H-B_Dodge_01_' + direction + '_Seq' for direction in ['L', 'R', 'BL', 'BR']})
selected = []
for file in sorted((PROJECT / 'Content/EssentialGreatSwordAnimationPack/Animation/Sequence').rglob('*.uasset')):
    group = file.parent.name
    one_hand = group in one_hand_groups or (group in {'Idle', 'Run', 'TurnInPlace'} and file.stem.startswith('1H')) or (group == 'IdleTransition' and '1H' in file.stem)
    if group in {'Guard_Walk', 'Guard_Jog'} or file.stem in phase_one_selected or one_hand or group in groups or (group in shared and (file.stem.startswith('2H') or file.stem in {'Die_02_Seq', 'Guard_Idle_Seq', 'Guard_Break_Stun_Seq', 'Guard_Hit_01_Seq', 'Guard_Hit_02_Seq', 'Stun_Loop_Seq'})):
        selected.append('/Game/' + file.relative_to(PROJECT / 'Content').with_suffix('').as_posix())
require(selected, 'No selected source animations')

inputs = unreal.IKRetargetBatchOperationInputs()
inputs.source_mesh = source_mesh
inputs.target_mesh = target_mesh
inputs.ik_retarget_asset = retargeter
inputs.target_path = DEST + '/Animations'
inputs.prefix = 'Giant170_'
inputs.include_referenced_assets = False
inputs.overwrite_existing_files = False
pending = [p for p in selected if not LIBRARY.does_asset_exist(inputs.target_path + '/Giant170_' + p.rsplit('/', 1)[-1])]
inputs.assets_to_retarget = [LIBRARY.find_asset_data(p) for p in pending]
if pending:
    created = unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)
    require(len(created) == len(pending), 'Retarget output count mismatch')

target_skeleton = target_mesh.get_editor_property('skeleton')
report = []
for path in selected:
    out_path = inputs.target_path + '/Giant170_' + path.rsplit('/', 1)[-1]
    source = require(unreal.load_asset(path), 'Missing source ' + path)
    output = require(unreal.load_asset(out_path), 'Missing output ' + out_path)
    require(output.get_editor_property('skeleton') == target_skeleton, 'Incorrect target skeleton')
    require(abs(output.get_play_length() - source.get_play_length()) < 0.002, 'Animation duration mismatch')
    require(output.get_editor_property('enable_root_motion') == source.get_editor_property('enable_root_motion'), 'Root motion setting mismatch')
    if path in pending:
        require(LIBRARY.save_loaded_asset(output), 'Cannot save output ' + out_path)
    report.append({'source': path, 'output': out_path, 'length': output.get_play_length(), 'root_motion': bool(output.get_editor_property('enable_root_motion'))})
require(before == snapshot(), 'Original asset changed during preparation')
report_path = PROJECT / 'Saved/Automation/asset170_prepared.json'
report_path.parent.mkdir(parents=True, exist_ok=True)
report_path.write_text(json.dumps({'target_mesh': target_mesh.get_path_name(), 'target_skeleton': target_skeleton.get_path_name(), 'retargeter': retargeter.get_path_name(), 'originals_unchanged': True, 'animations': report}, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('ASSET170_PREPARED_AND_VERIFIED ' + str(len(report)))
