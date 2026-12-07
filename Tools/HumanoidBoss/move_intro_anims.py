"""Move the boss intro montages and their Mechatitan clips under the tracked boss folder (references are fixed by rename)."""
import unreal

LIB = unreal.EditorAssetLibrary
SRC = '/Game/FAB/Mechatitan/BossRetarget/Final/Animations/'
DST = '/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Animations/'
NAMES = ['MT_AM_GiantIntro_Attack', 'MT_Giant170_1H_Attack_10_Seq']
LIB.make_directory(DST.rstrip('/'))
tools = unreal.AssetToolsHelpers.get_asset_tools()
jobs = []
for name in NAMES:
    if LIB.does_asset_exist(DST + name):
        continue
    asset = unreal.load_asset(SRC + name)
    if not asset:
        raise RuntimeError('Missing ' + name)
    jobs.append(unreal.AssetRenameData(asset, DST.rstrip('/'), name))
if jobs and not tools.rename_assets(jobs):
    raise RuntimeError('Cannot move assets')
for name in NAMES:
    asset = unreal.load_asset(DST + name)
    if not asset or not LIB.save_loaded_asset(asset, False):
        raise RuntimeError('Cannot save ' + name)
unreal.log('INTRO_ANIMS_MOVED ' + str(len(NAMES)))
