"""Build the boss intro montages (airborne, landing, sword draw) from Asset170 clips.

Pipeline (same chain as prepare_asset170.py / prepare_mechatitan_retarget.py):
  UE4 pack sequence -> Manny (Giant170_ prefix, Asset170/Animations) -> Mechatitan (MT_ prefix,
  FAB/Mechatitan/BossRetarget/Final/Animations) -> one-segment DefaultSlot montage (MT_AM_GiantIntro_*).
NOTE: after generation move_intro_anims.py relocates the six assets to HumanoidBoss/Animations (tracked).
Existing assets are reused, so the script can be re-run safely. Run with the editor closed:
UnrealEditor-Cmd.exe <uproject> -ExecutePythonScript=<this file> -unattended -nullrhi -nosound
"""
import json
from pathlib import Path

import unreal

PROJECT = Path(unreal.Paths.project_dir()).resolve()
LIB = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
PACK = '/Game/FAB/Asset170/EssentialGreatSwordAnimationPack/Animation/Sequence/'
BOSS = '/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss'
MANNY_DIR = BOSS + '/Asset170/Animations'
MT_DIR = '/Game/FAB/Mechatitan/BossRetarget/Final/Animations'
MANNY_RTG = BOSS + '/Asset170/Retarget/RTG_Asset170_UE4_To_Manny'
MT_RTG = '/Game/FAB/Mechatitan/BossRetarget/Final/RTG_BossManny_To_Mechatitan'
UE4_MESH = '/Game/EssentialGreatSwordAnimationPack/Demo/Mannequin/Character/Mesh/SK_Mannequin'
MANNY_MESH = '/Game/ContentPack/Characters/Mannequins/Meshes/SKM_Manny_Simple'
MT_MESH = '/Game/FAB/Mechatitan/Character/SK_Mechatitan'
MT_SKELETON = '/Game/FAB/Mechatitan/Character/SKEL_Mechatitan'

# role -> (source path in pack, montage name, loop)
CLIPS = {
    'Flight': ('1H_Jump/1H_Jump_Loop_03_Seq', 'MT_AM_GiantIntro_Flight', True),
    'Landing': ('1H_Jump/1H-B_Jump_Landing_Seq', 'MT_AM_GiantIntro_Landing', False),
    'Sheathe': ('Equip/1H-B_Equip_01_Seq', 'MT_AM_GiantIntro_Sheathe', False),
    'Equip': ('Equip/1H-B_Equip_02_Seq', 'MT_AM_GiantIntro_Equip', False),
    'Attack': ('1H_Attack/1H_Attack_10_Seq', 'MT_AM_GiantIntro_Attack', False),
}
# Clips whose montages already live in the tracked boss folder (see move_intro_anims.py) are skipped.
EXISTING = {'Flight', 'Landing', 'Sheathe', 'Equip'}
CLIPS = {role: value for role, value in CLIPS.items() if role not in EXISTING}


def require(value, message):
    if not value:
        raise RuntimeError(message)
    return value


def retarget(asset_path, source_mesh, target_mesh, retargeter, dest, prefix):
    name = asset_path.rsplit('/', 1)[-1]
    out_path = '%s/%s%s' % (dest, prefix, name)
    if not LIB.does_asset_exist(out_path):
        inputs = unreal.IKRetargetBatchOperationInputs()
        inputs.source_mesh = source_mesh
        inputs.target_mesh = target_mesh
        inputs.ik_retarget_asset = retargeter
        inputs.target_path = dest
        inputs.prefix = prefix
        inputs.include_referenced_assets = False
        inputs.overwrite_existing_files = False
        inputs.assets_to_retarget = [require(LIB.find_asset_data(asset_path), 'Missing ' + asset_path)]
        require(len(unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)) == 1, 'Retarget failed for ' + asset_path)
    out = require(unreal.load_asset(out_path), 'Missing output ' + out_path)
    source = require(unreal.load_asset(asset_path), 'Missing source ' + asset_path)
    require(abs(out.get_play_length() - source.get_play_length()) < 0.002, 'Retarget changed length ' + out_path)
    return out_path


manny_mesh = require(unreal.load_asset(MANNY_MESH), 'Missing Manny mesh')
mt_mesh = require(unreal.load_asset(MT_MESH), 'Missing Mechatitan mesh')
ue4_mesh = require(unreal.load_asset(UE4_MESH), 'Missing UE4 mannequin mesh')
mt_skeleton = require(unreal.load_asset(MT_SKELETON), 'Missing Mechatitan skeleton')
manny_rtg = require(unreal.load_asset(MANNY_RTG), 'Missing UE4->Manny retargeter')


def ensure_mt_retargeter():
    """Recreate the Manny -> Mechatitan retargeter exactly as prepare_mechatitan_retarget.py does when it is missing."""
    if LIB.does_asset_exist(MT_RTG):
        return unreal.load_asset(MT_RTG)
    folder = MT_RTG.rsplit('/', 1)[0]
    rigs = []
    for name, mesh in [('IK_BossManny', manny_mesh), ('IK_BossMechatitan', mt_mesh)]:
        path = folder + '/' + name
        rig = unreal.load_asset(path) if LIB.does_asset_exist(path) else TOOLS.create_asset(name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        controller = unreal.IKRigController.get_controller(rig)
        require(controller.set_skeletal_mesh(mesh), 'Cannot set IK mesh')
        require(controller.apply_auto_generated_retarget_definition(), 'Unknown IK hierarchy')
        controller.apply_auto_fbik()
        require(LIB.save_loaded_asset(rig, False), 'Cannot save IK rig')
        rigs.append(rig)
    retargeter = TOOLS.create_asset(MT_RTG.rsplit('/', 1)[1], folder, unreal.IKRetargeter, unreal.IKRetargetFactory())
    c = unreal.IKRetargeterController.get_controller(retargeter)
    src, tgt = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
    c.set_ik_rig(src, rigs[0]); c.set_ik_rig(tgt, rigs[1])
    c.set_preview_mesh(src, manny_mesh); c.set_preview_mesh(tgt, mt_mesh)
    c.add_default_ops(); c.assign_ik_rig_to_all_ops(src, rigs[0]); c.assign_ik_rig_to_all_ops(tgt, rigs[1])
    c.auto_map_chains(unreal.AutoMapChainType.FUZZY, True); c.auto_align_all_bones(tgt)
    require(LIB.save_loaded_asset(retargeter, False), 'Cannot save retargeter')
    return retargeter


mt_rtg = require(ensure_mt_retargeter(), 'Missing Manny->Mechatitan retargeter')

report = {}
for role, (rel, montage_name, loop) in CLIPS.items():
    source_path = PACK + rel
    manny_path = retarget(source_path, ue4_mesh, manny_mesh, manny_rtg, MANNY_DIR, 'Giant170_')
    mt_path = retarget(manny_path, manny_mesh, mt_mesh, mt_rtg, MT_DIR, 'MT_')
    seq = unreal.load_asset(mt_path)
    require(seq.get_editor_property('skeleton') == mt_skeleton, 'Unexpected skeleton ' + mt_path)
    # Stationary presentation: the encounter moves the actor, so the clip must not move the root.
    seq.set_editor_property('enable_root_motion', False)
    seq.set_editor_property('force_root_lock', True)
    require(LIB.save_loaded_asset(seq, False), 'Cannot save ' + mt_path)

    montage_path = '%s/%s' % (MT_DIR, montage_name)
    if not LIB.does_asset_exist(montage_path):
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property('source_animation', seq)
        require(TOOLS.create_asset(montage_name, MT_DIR, unreal.AnimMontage, factory), 'Cannot create ' + montage_path)
    montage = require(unreal.load_asset(montage_path), 'Missing montage ' + montage_path)
    for prop, seconds in (('blend_in', 0.1), ('blend_out', 0.15)):
        blend = montage.get_editor_property(prop)
        blend.set_editor_property('blend_time', seconds)
        montage.set_editor_property(prop, blend)
    looped = False
    if loop:
        try:
            sections = montage.get_editor_property('composite_sections')
            name = sections[0].get_editor_property('section_name')
            unreal.AnimationLibrary.set_montage_next_section(montage, name, name)
            looped = True
        except Exception as error:  # Reported below; the encounter also tolerates a montage that ends early.
            unreal.log_warning('Could not loop %s: %s' % (montage_path, error))
    require(LIB.save_loaded_asset(montage, False), 'Cannot save ' + montage_path)
    report[role] = {'montage': montage_path, 'sequence': mt_path, 'length': montage.get_play_length(), 'looped': looped,
                    'skeleton': montage.get_editor_property('skeleton').get_path_name()}

out = PROJECT / 'Saved/Automation/intro_anims_prepared.json'
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(json.dumps(report, indent=2), encoding='utf-8')
unreal.log('INTRO_ANIMS_PREPARED ' + json.dumps(report))
