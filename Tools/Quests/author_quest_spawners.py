"""Create reusable host-driven quest-spawner presets, without editing any maps.

Run via Unreal Python commandlet. -QuestSpawnerValidateOnly reads existing presets.
"""
import unreal

ROOT = '/Game/ApocalypseSurvival/Quests'
PRESETS = [
    ('BP_QuestSpawner_Chapter02_ArmoredSpider', 2, 'CollectRecord', 'ArmoredSpider', 1),
    ('BP_QuestSpawner_Chapter04_VenomSpider', 4, 'RecoverStabilizer', 'VenomSpider', 1),
    ('BP_QuestSpawner_Chapter05_ArmoredSpiders', 5, 'ObserveArmoredSpiders', 'ArmoredSpider', 2),
]


def main():
    readonly = '-QuestSpawnerValidateOnly' in unreal.SystemLibrary.get_command_line()
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    assets = []
    for name, chapter, objective, monster, count in PRESETS:
        path = ROOT + '/World/' + name
        bp = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
        if not readonly:
            if not bp:
                factory = unreal.BlueprintFactory()
                factory.set_editor_property('parent_class', unreal.ASQuestMonsterSpawner)
                bp = tools.create_asset(name, ROOT + '/World', unreal.Blueprint, factory)
            assert bp, path
            defaults = unreal.get_default_object(bp.generated_class())
            defaults.set_editor_property('quest_definition', unreal.load_asset(ROOT + '/DA_MainQuest_Chapter%02d' % chapter))
            defaults.set_editor_property('objective_id', objective)
            defaults.set_editor_property('monster_class', unreal.load_class(None, '/Game/ApocalypseSurvival/Characters/Enemy/Spider/BP_' + monster + '.BP_' + monster + '_C'))
            defaults.set_editor_property('spawn_count', count)
            points = [unreal.Transform(location=unreal.Vector(0, 0, 100))] if count == 1 else [
                unreal.Transform(location=unreal.Vector(-150, 0, 100)),
                unreal.Transform(location=unreal.Vector(150, 0, 100)),
            ]
            defaults.set_editor_property('spawn_points', points)
            unreal.BlueprintEditorLibrary.compile_blueprint(bp)
            assert unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
        assert bp, path
        defaults = unreal.get_default_object(bp.generated_class())
        assert str(defaults.get_editor_property('objective_id')) == objective
        assert defaults.get_editor_property('spawn_count') == count
        assert 'DA_MainQuest_Chapter%02d' % chapter in str(defaults.get_editor_property('quest_definition'))
        assert defaults.get_editor_property('monster_class')
        assets.append(unreal.EditorAssetLibrary.find_asset_data(path))
        print('QUEST_SPAWNER_PRESET_OK', path)
    settings = unreal.ValidateAssetsSettings()
    settings.set_editor_property('skip_excluded_directories', False)
    count, results = unreal.get_editor_subsystem(unreal.EditorValidatorSubsystem).validate_assets_with_settings(assets, settings)
    assert count == 0, str(results)
    print('QUEST_SPAWNER_PRESETS_VALID', len(assets))


if __name__ == '__main__':
    main()
