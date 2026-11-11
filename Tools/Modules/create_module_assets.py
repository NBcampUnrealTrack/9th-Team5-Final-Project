"""Run with UnrealEditor-Cmd -run=pythonscript -script=<this file>.

Merge the starter catalogue into existing tables; retain unrelated rows and icons.
Does not grant items or change any player saves.
"""
import json
import unreal

ROOT = "/Game/ApocalypseSurvival/Modules"


def recovery_ability(name, native_name, defaults):
    """Give designers an editable Class Defaults asset; retain existing balance overrides."""
    path = f"{ROOT}/Abilities/{name}"
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        parent = unreal.load_class(None, f"/Script/ApocalypseSurvival.{native_name}")
        assert parent, native_name
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent)
        blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, f"{ROOT}/Abilities", unreal.Blueprint, factory)
        assert blueprint, path
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        cdo = unreal.get_default_object(blueprint.generated_class())
        for key, value in defaults.items():
            cdo.set_editor_property(key, value)
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        assert unreal.EditorAssetLibrary.save_loaded_asset(blueprint, False), path
    ability = unreal.EditorAssetLibrary.load_blueprint_class(path)
    assert ability, path
    return ability


def ability_set(name, ability):
    path = f"{ROOT}/AbilitySets/{name}"
    asset = unreal.load_asset(path)
    if not asset:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.ASAbilitySet)
        asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, f"{ROOT}/AbilitySets", unreal.ASAbilitySet, factory)
    assert isinstance(asset, unreal.ASAbilitySet), path
    entry = unreal.ASAbilitySet_GameplayAbility(ability=ability, ability_level=1)
    asset.set_editor_property("granted_gameplay_abilities", [entry])
    assert unreal.EditorAssetLibrary.save_loaded_asset(asset, False), path
    return asset.get_path_name()


def merge_table(path, additions):
    table = unreal.load_asset(path)
    assert table, path
    exported = unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table)
    assert exported is not None, path
    rows = {row["Name"]: row for row in json.loads(exported)}
    for addition in additions:
        row = rows.setdefault(addition["Name"], {})
        row.update(addition)
    payload = json.dumps(list(rows.values()), ensure_ascii=False)
    assert unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, payload), path
    assert unreal.EditorAssetLibrary.save_loaded_asset(table, False), path
    unreal.log(f"[Modules] {path}: {len(rows)} rows ({len(additions)} starter rows)")


cycle_ability = recovery_ability("GA_Module_CombatCycle", "ASModuleCombatCycleAbility",
                                 {"recovery_interval": 1.0})
repair_ability = recovery_ability("GA_Module_EmergencyRepair", "ASModuleEmergencyRepairAbility",
                                  {"trigger_health_ratio": 0.3, "recovery_duration": 5.0,
                                   "recovery_tick_count": 5, "cooldown": 45.0})
cycle = ability_set("DA_Module_CombatCycle", cycle_ability)
repair = ability_set("DA_Module_EmergencyRepair", repair_ability)

modules = []
for module_id, name, category, stat, value, description, special in [
    ("OutputAmplifier", "출력 증폭기", "Attack", "AttackPower", 2.0, "공격력 +2", None),
    ("BioArmor", "생체 강화판", "Survival", "MaxHealth", 25.0, "최대 체력 +25", None),
    ("AetherCapacitor", "에테르 축전지", "Skill", "MaxMana", 20.0, "최대 마나 +20", None),
    ("AuxiliaryPower", "보조 동력원", "Survival", "MaxStamina", 20.0, "최대 스태미나 +20", None),
    ("MobilityAssist", "기동 보조기", "Utility", "MoveSpeed", 30.0, "이동 속도 +30", None),
    ("CombatCycle", "전투 순환기", "Skill", "None", 3.0,
     "직접 적을 처치하면 마나 3 회복. 발동 간격 1초.", cycle),
    ("EmergencyRepair", "긴급 복구 장치", "Survival", "None", 0.15,
     "체력이 30% 이하로 떨어지면 5초 동안 최대 체력의 총 15% 회복. 재사용 대기시간 45초. 치명적인 피해에는 발동하지 않음.", repair),
]:
    modules.append({"Name": module_id, "DisplayName": name, "Description": description,
                    "Category": category, "CoreStat": stat, "CoreValue": value,
                    "CoreEffectId": module_id if special else stat,
                    "OptionPoolId": "StarterCommon", "AbilitySet": special or "None"})

options = []
for stat, name, low, high in [
    ("AttackPower", "공격력", 0.5, 1.0),
    ("MaxHealth", "최대 체력", 5.0, 10.0),
    ("MaxMana", "최대 마나", 5.0, 10.0),
    ("MaxStamina", "최대 스태미나", 5.0, 10.0),
    ("MoveSpeed", "이동 속도", 5.0, 10.0),
]:
    options.append({"Name": f"Starter_{stat}", "DisplayName": name, "PoolId": "StarterCommon",
                    "Stat": stat, "MinValue": low, "MaxValue": high, "Weight": 1.0})

merge_table(f"{ROOT}/Balance/DT_ModuleOptions", options)
merge_table(f"{ROOT}/Balance/DT_Modules", modules)
unreal.log("[Modules] Starter catalogue saved successfully.")
