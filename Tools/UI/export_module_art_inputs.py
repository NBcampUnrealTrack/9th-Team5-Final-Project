"""Read-only export used to audit module artwork coverage."""
import unreal

table = unreal.load_asset('/Game/ApocalypseSurvival/Modules/Balance/DT_Modules')
assert table, 'Module table not found'
target = unreal.Paths.project_saved_dir() + 'ModuleArtInputs.json'
assert unreal.DataTableFunctionLibrary.export_data_table_to_json_file(table, target)
unreal.log('Module artwork input exported to ' + target)
