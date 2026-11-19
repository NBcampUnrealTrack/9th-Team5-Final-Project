import unreal,json,shutil
from pathlib import Path
project=Path(unreal.Paths.project_dir()).resolve();lib=unreal.EditorAssetLibrary;tools=unreal.AssetToolsHelpers.get_asset_tools()
base='/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss';dest='/Game/FAB/Mechatitan/BossRetarget/Final'
backup=project/'Saved/MechatitanFingerBackup'
for root in [project/'Content/ApocalypseSurvival/Characters/Enemy/HumanoidBoss',project/'Content/FAB/Mechatitan/Character']:
 for p in root.rglob('*.uasset'):
  q=backup/p.relative_to(project);q.parent.mkdir(parents=True,exist_ok=True)
  if not q.exists():shutil.copy2(p,q)
source=unreal.load_asset('/Game/ContentPack/Characters/Mannequins/Meshes/SKM_Manny_Simple');target=unreal.load_asset('/Game/FAB/Mechatitan/Character/SK_Mechatitan');original=unreal.load_asset('/Game/FAB/Mechatitan/Character/SKEL_Mechatitan')
if not source or not target or not original:raise RuntimeError('Missing retarget inputs')
if target.get_editor_property('skeleton')!=original:raise RuntimeError('Run ASHumanoidBoss -MechatitanSkeleton before retargeting')
rigs=[]
for name,mesh in [('IK_BossManny',source),('IK_BossMechatitan',target)]:
 rig=unreal.load_asset(dest+'/'+name) if lib.does_asset_exist(dest+'/'+name) else tools.create_asset(name,dest,unreal.IKRigDefinition,unreal.IKRigDefinitionFactory())
 controller=unreal.IKRigController.get_controller(rig)
 if not controller.set_skeletal_mesh(mesh):raise RuntimeError('Cannot set IK mesh')
 if not controller.apply_auto_generated_retarget_definition():raise RuntimeError('Unknown IK hierarchy')
 controller.apply_auto_fbik()
 if not lib.save_loaded_asset(rig,False):raise RuntimeError('Cannot save IK rig')
 rigs.append(rig)
name='RTG_BossManny_To_Mechatitan';retargeter=unreal.load_asset(dest+'/'+name) if lib.does_asset_exist(dest+'/'+name) else tools.create_asset(name,dest,unreal.IKRetargeter,unreal.IKRetargetFactory())
c=unreal.IKRetargeterController.get_controller(retargeter)
c.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE,rigs[0]);c.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET,rigs[1]);c.set_preview_mesh(unreal.RetargetSourceOrTarget.SOURCE,source);c.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET,target)
c.add_default_ops();c.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE,rigs[0]);c.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET,rigs[1]);c.auto_map_chains(unreal.AutoMapChainType.FUZZY,True);c.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
if not lib.save_loaded_asset(retargeter,False):raise RuntimeError('Cannot save retargeter')
reg=unreal.AssetRegistryHelpers.get_asset_registry();reg.search_all_assets(True)
# Preserve all currently retained authoring/test inputs as well as active boss clips.
assets=[a for a in reg.get_assets_by_path(base,True) if str(a.asset_class_path.asset_name) in ['AnimBlueprint','AnimSequence','AnimMontage','BlendSpace','BlendSpace1D']]
byname={str(a.asset_name):str(a.package_name) for a in assets}
if len(byname)!=len(assets):raise RuntimeError('Duplicate animation names')
inputs=unreal.IKRetargetBatchOperationInputs();inputs.source_mesh=source;inputs.target_mesh=target;inputs.ik_retarget_asset=retargeter;inputs.target_path=dest+'/Animations';inputs.prefix='MT_';inputs.assets_to_retarget=[a for a in assets if str(a.asset_class_path.asset_name)!='AnimBlueprint'];inputs.include_referenced_assets=True;inputs.overwrite_existing_files=False
animation_inputs=[a for a in assets if str(a.asset_class_path.asset_name)!='AnimBlueprint']
existing=[lib.does_asset_exist(inputs.target_path+'/MT_'+str(a.asset_name)) for a in animation_inputs]
if any(existing) and not all(existing):raise RuntimeError('Partial retarget output exists; inspect before recreating')
outputs=[lib.find_asset_data(inputs.target_path+'/MT_'+str(a.asset_name)) for a in animation_inputs] if all(existing) else unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)
mapping=[]
for out in outputs:
 name=str(out.asset_name)
 if not name.startswith('MT_') or name[3:] not in byname:continue
 old=byname[name[3:]];new=str(out.package_name);obj=unreal.load_asset(new)
 if not obj:raise RuntimeError('Missing output '+new)
 if isinstance(obj,unreal.AnimationAsset):
  if obj.get_editor_property('skeleton')!=original:raise RuntimeError('Unexpected target skeleton '+new)
  source_obj=unreal.load_asset(old)
  if isinstance(obj,unreal.AnimSequence):
   if abs(obj.get_play_length()-source_obj.get_play_length())>0.001:raise RuntimeError('Retarget changed clip length '+new)
   obj.set_editor_property('enable_root_motion',source_obj.get_editor_property('enable_root_motion'));obj.set_editor_property('force_root_lock',source_obj.get_editor_property('force_root_lock'))
 if not lib.save_loaded_asset(obj,False):raise RuntimeError('Cannot save output '+new)
 mapping.append((old,new))
for asset in assets:
 if str(asset.asset_class_path.asset_name)!='AnimBlueprint':continue
 old=str(asset.package_name);new=dest+'/Animations/MT_'+str(asset.asset_name)
 if not lib.does_asset_exist(new) and not lib.duplicate_asset(old,new):raise RuntimeError('Cannot copy animation blueprint')
 if not lib.save_asset(new,False):raise RuntimeError('Cannot save copied animation blueprint')
 mapping.append((old,new))
if len(mapping)!=len(assets):raise RuntimeError('Retarget map incomplete: %d of %d'%(len(mapping),len(assets)))
(project/'Saved/MechatitanRetargetMap.txt').write_text('\n'.join(a+'\t'+b for a,b in mapping),encoding='utf-8')
(project/'Saved/MechatitanRetargetReport.json').write_text(json.dumps({'animations':len(mapping),'target_skeleton':original.get_path_name(),'mapping':mapping},indent=2),encoding='utf-8')
unreal.log('MECHATITAN_RETARGET_PREPARED '+str(len(mapping)))
