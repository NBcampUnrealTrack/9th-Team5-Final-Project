"""Import final module artwork and assign it by effect without changing balance data."""
import json
from pathlib import Path
import unreal

source = Path(unreal.Paths.project_dir()).resolve() / 'Content' / 'Resources' / 'Modules' / 'Source'
destination = '/Game/Resources/Modules/Icons'
legacy_destination = '/Game/ApocalypseSurvival/Modules/Art'
art_names = ('attack', 'health', 'mana', 'stamina', 'mobility', 'cycle', 'repair')
textures = {}
for name in art_names:
    asset_name = 'T_Module_' + name
    path = destination + '/' + asset_name
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        old_path = legacy_destination + '/' + asset_name
        if unreal.EditorAssetLibrary.does_asset_exist(old_path):
            assert unreal.EditorAssetLibrary.rename_asset(old_path, path), 'Cannot relocate ' + old_path
    task = unreal.AssetImportTask()
    task.filename = str(source / (asset_name + '.png'))
    task.destination_path = destination
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(path)
    assert texture, 'Missing module artwork: ' + name
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    texture.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    texture.set_editor_property('max_texture_size', 512)
    texture.set_editor_property('srgb', True)
    unreal.EditorAssetLibrary.save_loaded_asset(texture)
    textures[name] = texture.get_path_name()

table = unreal.load_asset('/Game/ApocalypseSurvival/Modules/Balance/DT_Modules')
rows = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))
stats = {'AttackPower': 'attack', 'MaxHealth': 'health', 'MaxMana': 'mana',
         'MaxStamina': 'stamina', 'MoveSpeed': 'mobility'}
special = {'CombatCycle': 'cycle', 'EmergencyRepair': 'repair'}
categories = {'Attack': 'attack', 'Skill': 'mana', 'Survival': 'health', 'Utility': 'mobility'}
before = [{k: v for k, v in row.items() if k != 'Icon'} for row in rows]
for row in rows:
    name = special.get(row['CoreEffectId']) or stats.get(row['CoreStat']) or categories[row['Category']]
    row['Icon'] = textures[name]
    unreal.log('Module artwork: ' + row['Name'] + ' -> ' + name)
assert unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, json.dumps(rows, ensure_ascii=False))
after = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))
assert before == [{k: v for k, v in row.items() if k != 'Icon'} for row in after], 'Module data changed beyond Icon'
unreal.EditorAssetLibrary.save_loaded_asset(table)
unreal.log('Assigned all ' + str(len(rows)) + ' module icons; balance and text preserved.')
