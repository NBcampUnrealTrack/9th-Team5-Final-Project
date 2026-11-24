import json
import shutil
from pathlib import Path

import unreal

project = Path(unreal.Paths.project_dir()).resolve()
moves = json.loads((project / 'Tools/HumanoidBoss/asset_locations.json').read_text(encoding='utf-8'))
registry = unreal.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
options = unreal.AssetRegistryDependencyOptions(True, True, True, True, True)
library = unreal.EditorAssetLibrary
referencers = set()
objects = []

for move in moves:
    old, new = move['from'], move['to']
    if not old.startswith('/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/'):
        raise RuntimeError('Unexpected source: ' + old)
    if library.does_asset_exist(new):
        raise RuntimeError('Destination already exists: ' + new)
    referencers.update(str(value) for value in registry.get_referencers(old, options))
    obj = library.load_asset(old)
    if not obj:
        raise RuntimeError('Missing source: ' + old)
    objects.append(obj)

for package in referencers | {move['from'] for move in moves}:
    relative = package.removeprefix('/Game/')
    for suffix in ('.uasset', '.umap'):
        source = project / 'Content' / (relative + suffix)
        if source.is_file():
            backup = project / 'Saved/HumanoidFolderMoveBackup' / (relative + suffix)
            backup.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, backup)

renames = [unreal.AssetRenameData(obj, move['to'].rsplit('/', 1)[0], move['to'].rsplit('/', 1)[1])
           for obj, move in zip(objects, moves)]
if not unreal.AssetToolsHelpers.get_asset_tools().rename_assets(renames):
    raise RuntimeError('Asset rename failed')

mapping = {move['from']: move['to'] for move in moves}
for package in sorted({move['to'] for move in moves} | {mapping.get(ref, ref) for ref in referencers}):
    if not package.startswith('/Game/'):
        continue
    obj = library.load_asset(package)
    if not obj or not library.save_loaded_asset(obj, False):
        raise RuntimeError('Could not resave reference: ' + package)

# DefaultEngine.ini contains exact package redirects for older authoring commands.
(project / 'Saved/HumanoidFolderMoveReport.json').write_text(
    json.dumps({'moves': moves, 'referencers': sorted(referencers)}, indent=2), encoding='utf-8')
unreal.log('HUMANOID_FOLDER_MOVE_SUCCESS count=' + str(len(moves)))
