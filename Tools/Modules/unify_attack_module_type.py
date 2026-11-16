"""Make AttackPowerModule and OutputAmplifier share one duplicate-equip identity."""
import copy
import json
import unreal

table = unreal.load_asset('/Game/ApocalypseSurvival/Modules/Balance/DT_Modules')
assert table, 'Module balance table not found'
before = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))
rows = copy.deepcopy(before)
by_name = {row['Name']: row for row in rows}
attack = by_name['AttackPowerModule']
amplifier = by_name['OutputAmplifier']
assert attack['CoreStat'] == amplifier['CoreStat'] == 'AttackPower'
canonical = amplifier['CoreEffectId']
assert canonical == 'AttackPower', 'Unexpected amplifier identity; review before changing it'
attack['CoreEffectId'] = canonical
assert unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, json.dumps(rows, ensure_ascii=False))
after = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))
expected = copy.deepcopy(before)
next(row for row in expected if row['Name'] == 'AttackPowerModule')['CoreEffectId'] = canonical
assert after == expected, 'Unexpected changes beyond the attack module identity'
assert unreal.EditorAssetLibrary.save_loaded_asset(table)
unreal.log('AttackPowerModule + OutputAmplifier now share CoreEffectId=' + canonical)
