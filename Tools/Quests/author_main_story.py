"""Author chapters 3-5 with Unreal Python; keep existing chapter/save IDs intact.

Run with UnrealEditor-Cmd <uproject> -run=pythonscript -script=<this file>
-EnablePlugins=PythonScriptPlugin -unattended -nullrhi -nosound.
Use -QuestStoryValidateOnly to check saved content without authoring.
"""
import json
import os
import sys
import unreal

ROOT = '/Game/ApocalypseSurvival/Quests'
ENEMIES = '/Game/ApocalypseSurvival/Data/Enemy/Definitions'
SOURCE_MAP = '/Game/ApocalypseSurvival/Maps/Test/Map_Quest_Test'
MAP = '/Game/ApocalypseSurvival/Maps/Test/Map_MainQuest_Story_Test'
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
CHAPTERS = [
    dict(number=3, title='끊어진 교신',
         description='선발대가 마지막으로 보낸 교신을 복원하라. 중계소를 조사하고 통신 블랙박스를 회수한 뒤, 같은 출격의 5일차 밤 최종보스를 처치하고 귀환하여 연구원에게 보고하라.',
         offer=[
             '지난번 통신을 갑자기 끊어 미안합니다. 그 실험기록에 제 연구팀의 표기가 있었습니다. 확인할 용기가 필요했어요.',
             '선발대는 실험실을 발견한 뒤 북쪽 중계소로 향했습니다. 일지에는 구조 요청을 보냈다고 적혀 있지만, 기지에는 아무것도 도착하지 않았습니다.',
             '중계소 안쪽을 조사하고 보관함의 통신 블랙박스를 가져와 주세요. 다섯째 밤의 최종보스를 쓰러뜨리고 무사히 귀환하면 함께 기록을 듣겠습니다.'],
         progress=['먼저 중계소 안쪽을 조사한 뒤 보관함에서 통신 블랙박스를 회수해 주세요. 회수만으로는 끝나지 않습니다. 이번 출격의 다섯째 밤을 넘기고 돌아오셔야 합니다.'],
         completion=[
             '[잡음 사이로 선발대의 마지막 교신이 재생된다.] 구조 요청 취소. 봉쇄를 유지하라. 놈들은 다섯째 밤마다 중계 신호를 따라 모인다.',
             '교신은 지워진 것이 아니었군요. 선발대가 감염체의 집결을 막으려고 직접 송신을 중단한 겁니다.',
             '숨기지 않겠습니다. 저는 이 섬의 재생 연구에 참여했습니다. 치료를 위한 연구였지만, 결과를 확인하기도 전에 시설이 봉쇄됐습니다.',
             '기록에는 감염체의 변이를 늦추는 물질이 남아 있다고 합니다. 이제는 제가 시작한 일의 끝을 확인해야겠습니다.']),
    dict(number=4, title='봉쇄구역의 진실',
         description='봉쇄구역에 들어가 독성 변이체를 처치하고 안정화 표본을 확보하라. 같은 출격의 5일차 밤 최종보스를 처치하고 귀환하여 연구원에게 표본을 전달하라.',
         offer=[
             '블랙박스에 남은 좌표는 실험실 옆 봉쇄구역입니다. 연구가 중단된 뒤에도 독성 변이체가 그곳을 지키고 있습니다.',
             '제 가설이 맞다면 그 변이체는 안정화 물질을 체내에 축적했을 겁니다. 구역을 먼저 조사하고 독성 거미를 처치해 표본을 확보해 주세요.',
             '이건 치료제라고 부를 수 없습니다. 아직은 확산을 늦출 가능성뿐이에요. 표본을 지켜 다섯째 밤의 최종보스를 처치하고 귀환해 주십시오.'],
         progress=['봉쇄구역에 먼저 들어간 뒤 독성 거미를 처치하세요. 안정화 표본은 개인 퀘스트 보관함에 회수됩니다. 이번 출격의 최종보스를 처치하고 돌아와 주세요.'],
         completion=[
             '표본이 아직 반응하고 있습니다. 감염 조직이 파괴되지 않고도 증식을 멈추는군요. 선발대가 남긴 계산이 맞았습니다.',
             '실험기록의 마지막 승인 서명도 제 것입니다. 안전하다는 보고를 믿고 다음 단계를 승인했어요. 몰랐다는 말로 책임을 피하지 않겠습니다.',
             '섬 전체를 되돌릴 수는 없어도, 감염이 바깥으로 번지는 것은 막을 수 있습니다. 표본을 분석하는 동안 남은 시제품의 위치를 찾겠습니다.']),
    dict(number=5, title='남아 있는 신호',
         description='실험실 보관함에서 봉인된 억제제 시제품을 회수하고 장갑 거미 2마리를 처치해 현장 관찰기록을 확보하라. 같은 출격의 5일차 밤 최종보스를 처치하고 귀환하여 연구원에게 분석을 의뢰하라.',
         offer=[
             '안정화 표본으로 기존 억제제의 결함을 확인했습니다. 실험실에 남은 봉인 시제품과 대조하면, 어떤 변이까지 억제할 수 있는지 알아낼 수 있을 겁니다.',
             '시제품을 먼저 회수한 뒤 장갑 거미 두 마리를 처치하며 외피와 변이 상태를 기록해 주세요. 서로 다른 개체의 반응을 비교할 자료가 필요합니다.',
             '시제품은 현장에서 개봉하지 마세요. 다섯째 밤의 최종보스를 쓰러뜨리고 자료와 함께 귀환해 주십시오. 다음 조사를 준비하려면 먼저 이 가설부터 검증해야 합니다.'],
         progress=['실험실 보관함의 봉인된 시제품을 회수한 다음 장갑 거미 두 마리의 관찰기록을 확보해 주세요. 마지막으로 이번 출격의 다섯째 밤 최종보스를 처치하고 살아 돌아오십시오.'],
         completion=[
             '시제품과 표본을 대조하니 증식이 잠시 느려집니다. 효과는 있지만 오래 버티지는 못해요. 원인을 제거하기보다 시간을 버는 방법에 가깝습니다.',
             '이 관찰기록을 보세요. 서로 다른 장갑 거미가 같은 간격으로 반응했습니다. 중계소가 침묵한 뒤에도 누군가 계속 신호를 보내고 있다는 뜻일 수 있습니다.',
             '[연구원이 블랙박스의 잡음과 관찰기록을 겹친다. 반복되는 신호 사이에서 지도에 없는 시설 식별 코드가 드러난다.]',
             '제가 알던 실험실의 코드가 아닙니다. 이 연구를 이어 간 다른 시설이 있었다면, 지금까지 찾은 기록은 일부에 불과할지도 모릅니다.',
             '신호의 발신 위치를 추적하겠습니다. 그동안 장비를 정비하고 쉬어 두세요. 다음 출격에서는 이 신호가 어디서 오는지 확인해야 합니다.']),
]


def tag(name):
    value = unreal.GameplayTag()
    value.import_text('(TagName="%s")' % name)
    assert name in value.export_text(), name
    return value


def asset(path):
    result = unreal.load_asset(path)
    assert result, path
    return result


def duplicate(source, destination):
    if unreal.EditorAssetLibrary.does_asset_exist(destination):
        return asset(destination)
    result = unreal.EditorAssetLibrary.duplicate_asset(source, destination)
    assert result, destination
    return result


def set_props(obj, **props):
    if isinstance(obj, unreal.StructBase):
        enum_names = {
            unreal.ASQuestObjectiveType.ZONE_ENTERED: 'ZoneEntered',
            unreal.ASQuestObjectiveType.ITEM_COLLECTED: 'ItemCollected',
            unreal.ASQuestObjectiveType.ENEMY_KILLED: 'EnemyKilled',
        }
        def text(value):
            if isinstance(value, unreal.StructBase):
                return value.export_text()
            if isinstance(value, unreal.Object):
                return json.dumps(value.get_path_name())
            if isinstance(value, list):
                return '(' + ','.join(text(v) for v in value) + ')'
            if isinstance(value, str):
                return json.dumps(value, ensure_ascii=False)
            # Unreal enum values compare equal to integers. Counts must stay numeric.
            if type(value) is int:
                return str(value)
            if value in enum_names:
                return enum_names[value]
            return str(value)
        obj.import_text('(' + ','.join(''.join(w.title() for w in key.split('_')) + '=' + text(value)
                                      for key, value in props.items()) + ')')
        return
    for name, value in props.items():
        obj.set_editor_property(name, value)


def save(obj):
    assert unreal.EditorAssetLibrary.save_loaded_asset(obj, False), obj.get_path_name()


def item(key, title, description):
    result = duplicate(ROOT + '/Items/DA_Quest_ExpeditionDiary', ROOT + '/Items/DA_Quest_' + key)
    set_props(result, item_id='Quest.' + key, display_name=title, description=description,
              item_type=unreal.ASItemType.QUEST, quest_target_tag=tag('Quest.Target.' + key), max_stack_size=1)
    return result


def goal(key, description, kind, required_count=1, **props):
    result = unreal.ASQuestObjectiveDefinition()
    set_props(result, objective_id=key, description=description, objective_type=kind, required_count=required_count, **props)
    return result


def grant(definition):
    result = unreal.ASItemGrant()
    set_props(result, item_definition=definition, quantity=1)
    return result


def blueprint(source, name, **props):
    result = duplicate(source, ROOT + '/World/' + name)
    set_props(unreal.get_default_object(result.generated_class()), **props)
    unreal.BlueprintEditorLibrary.compile_blueprint(result)
    return result


def place(world_class, label, position):
    subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    found = [a for a in subsystem.get_all_level_actors() if a.get_actor_label() == label]
    assert len(found) <= 1, label
    if found:
        return found[0]
    result = subsystem.spawn_actor_from_class(world_class, unreal.Vector(*position))
    assert result, label
    result.set_actor_label(label)
    result.set_folder_path('MainQuest/Chapters03To05')
    return result


def author():
    # Fail on missing prerequisites before creating content.
    original = [asset(ROOT + '/DA_MainQuest_Chapter%02d' % n) for n in [1, 2]]
    catalog = asset(ROOT + '/DA_QuestCatalog')
    armored, venom = [asset(ENEMIES + '/DA_' + n) for n in ['ArmoredSpider', 'VenomSpider']]
    blackbox = item('RelayBlackBox', '선발대 통신 블랙박스', '구조 요청을 취소하고 봉쇄 유지를 요청한 선발대의 마지막 교신. 3챕터 귀환 후 연구원에게 전달한다.')
    sample = item('StabilizerSample', '안정화 표본', '독성 변이체에서 확보한 조직 표본. 감염 확산을 늦출 단서를 품고 있다. 4챕터 귀환 후 연구원에게 전달한다.')
    prototype = item('InhibitorPrototype', '봉인된 억제제 시제품', '실험실에 보관된 미개봉 억제제. 현장에서 사용하지 않고 5챕터 귀환 후 연구원에게 전달한다.')
    record = item('FieldTestRecord', '변이체 현장 관찰기록', '시제품 회수 후 장갑 거미 두 마리를 처치하며 확보한 외피와 변이 상태의 비교 기록. 5챕터 귀환 후 제출한다.')
    goals = {
        3: [goal('InvestigateRelay', '북쪽 중계소 안쪽 조사', unreal.ASQuestObjectiveType.ZONE_ENTERED, target_tag=tag('Quest.Target.RelayStation')),
            goal('RecoverBlackBox', '중계소 보관함에서 통신 블랙박스 회수', unreal.ASQuestObjectiveType.ITEM_COLLECTED, item_definition=blackbox)],
        4: [goal('EnterContainment', '실험실 옆 봉쇄구역 조사', unreal.ASQuestObjectiveType.ZONE_ENTERED, target_tag=tag('Quest.Target.ContainmentSite')),
            goal('RecoverStabilizer', '독성 거미를 처치하여 안정화 표본 확보', unreal.ASQuestObjectiveType.ENEMY_KILLED, target_monster_definition=venom, completion_items=[grant(sample)])],
        5: [goal('RecoverPrototype', '실험실 보관함에서 봉인된 억제제 시제품 회수', unreal.ASQuestObjectiveType.ITEM_COLLECTED, item_definition=prototype),
            goal('ObserveArmoredSpiders', '장갑 거미 2마리를 처치하여 현장 관찰기록 확보', unreal.ASQuestObjectiveType.ENEMY_KILLED, required_count=2, target_monster_definition=armored, completion_items=[grant(record)])],
    }
    quests = []
    for chapter in CHAPTERS:
        number = chapter['number']
        quest = duplicate(ROOT + '/DA_MainQuest_Chapter02', ROOT + '/DA_MainQuest_Chapter%02d' % number)
        set_props(quest, quest_id='Main.Chapter%02d' % number, display_name=chapter['title'], description=chapter['description'],
                  objectives=goals[number], prerequisite_quest_ids=['Main.Chapter%02d' % (number - 1)],
                  auto_accept=False, offer_npc_id='Researcher', turn_in_npc_id='Researcher', sequential_objectives=True,
                  run_bound_objectives=True, experience_reward=0, boss_clear_items=[],
                  offer_dialogue=chapter['offer'], progress_dialogue=chapter['progress'], completion_dialogue=chapter['completion'])
        quests.append(quest)
    registered = list(catalog.get_editor_property('quests'))
    for quest in quests:
        if quest not in registered:
            registered.append(quest)
    catalog.set_editor_property('quests', registered)
    chest_source = ROOT + '/World/BP_QuestChest_ExpeditionCamp'
    blackbox_chest = blueprint(chest_source, 'BP_QuestChest_RelayBlackBox', quest_item=blackbox,
                              chest_display_name='중계소 통신 보관함', random_selection_group='None')
    prototype_chest = blueprint(chest_source, 'BP_QuestChest_InhibitorPrototype', quest_item=prototype,
                               chest_display_name='실험실 시제품 보관함', random_selection_group='None')
    area_source = ROOT + '/World/BP_QuestArea_Laboratory'
    relay_area = blueprint(area_source, 'BP_QuestArea_RelayStation', target_tag=tag('Quest.Target.RelayStation'))
    containment_area = blueprint(area_source, 'BP_QuestArea_ContainmentSite', target_tag=tag('Quest.Target.ContainmentSite'))
    for obj in [blackbox, sample, prototype, record, *quests, catalog, blackbox_chest, prototype_chest, relay_area, containment_area]:
        save(obj)
    game_mode = asset('/Game/ApocalypseSurvival/Core/Framework/BP_GameMode')
    boss = asset('/Game/ApocalypseSurvival/Characters/Enemy/Spider/BP_BossSpider')
    set_props(unreal.get_default_object(game_mode.generated_class()), boss_days=[3, 5], boss_class=boss.generated_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(game_mode)
    save(game_mode)
    duplicate(SOURCE_MAP, MAP)
    assert unreal.EditorLoadingAndSavingUtils.load_map(MAP)
    relay = place(relay_area.generated_class(), 'MQ03_RelayStation', (900, 1800, 120))
    containment = place(containment_area.generated_class(), 'MQ04_ContainmentSite', (-900, 1800, 120))
    for area in [relay, containment]:
        area.get_component_by_class(unreal.BoxComponent).set_box_extent(unreal.Vector(350, 350, 200))
    laboratory = place(asset(area_source).generated_class(), 'MQ02_Laboratory', (-900, 1000, 120))
    laboratory.get_component_by_class(unreal.BoxComponent).set_box_extent(unreal.Vector(350, 350, 200))
    place(blackbox_chest.generated_class(), 'MQ03_BlackBoxChest', (900, 1800, 0))
    place(prototype_chest.generated_class(), 'MQ05_PrototypeChest', (-900, 1200, 0))
    assert unreal.EditorLoadingAndSavingUtils.save_current_level()
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from author_quest_spawners import main as author_spawners, install_test_spawners
    author_spawners()
    install_test_spawners()
    assert [str(q.get_editor_property('quest_id')) for q in original] == ['Main.Chapter01', 'Main.Chapter02']
    validate()


def validate():
    catalog = asset(ROOT + '/DA_QuestCatalog')
    quests = list(catalog.get_editor_property('quests'))
    ids = [str(q.get_editor_property('quest_id')) for q in quests]
    assert len(ids) == len(set(ids)), ids
    for n in range(1, 6):
        assert 'Main.Chapter%02d' % n in ids
    for n in range(3, 6):
        q = asset(ROOT + '/DA_MainQuest_Chapter%02d' % n)
        assert [str(i) for i in q.get_editor_property('prerequisite_quest_ids')] == ['Main.Chapter%02d' % (n - 1)]
        assert q.get_editor_property('run_bound_objectives') and q.get_editor_property('sequential_objectives')
        assert not q.get_editor_property('auto_accept')
        assert len(q.get_editor_property('objectives')) == 2
        expected_counts = [1, 2] if n == 5 else [1, 1]
        assert [o.get_editor_property('required_count') for o in q.get_editor_property('objectives')] == expected_counts
        print('QUEST_STORY_OBJECTIVES', n, [o.export_text() for o in q.get_editor_property('objectives')])
        for p in ['offer_dialogue', 'progress_dialogue', 'completion_dialogue']:
            assert len(q.get_editor_property(p)) > 0
        print('QUEST_STORY_VERIFIED', n, q.get_editor_property('display_name'))
    paths = [catalog.get_path_name()] + [q.get_path_name() for q in quests]
    paths += [ROOT + '/Items/DA_Quest_' + k + '.DA_Quest_' + k for k in ['RelayBlackBox', 'StabilizerSample', 'InhibitorPrototype', 'FieldTestRecord']]
    paths += [ROOT + '/World/' + k + '.' + k for k in ['BP_QuestArea_RelayStation', 'BP_QuestArea_ContainmentSite', 'BP_QuestChest_RelayBlackBox', 'BP_QuestChest_InhibitorPrototype']]
    paths.append('/Game/ApocalypseSurvival/Core/Framework/BP_GameMode.BP_GameMode')
    data = [unreal.EditorAssetLibrary.find_asset_data(p) for p in paths]
    assert all(d.is_valid() for d in data)
    settings = unreal.ValidateAssetsSettings()
    settings.set_editor_property('skip_excluded_directories', False)
    count, results = unreal.get_editor_subsystem(unreal.EditorValidatorSubsystem).validate_assets_with_settings(data, settings)
    assert count == 0 and results.get_editor_property('num_checked') == len(data), str(results)
    print('QUEST_STORY_VALIDATION_OK', len(data), 'assets')
    assert unreal.EditorLoadingAndSavingUtils.load_map(MAP)
    actors = {a.get_actor_label(): a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()}
    for label in ['MQ03_RelayStation', 'MQ04_ContainmentSite', 'MQ03_BlackBoxChest', 'MQ05_PrototypeChest', 'MQ02_QuestSpawner', 'MQ04_QuestSpawner', 'MQ05_QuestSpawner']:
        assert label in actors, label
    for label, expected in [('MQ03_RelayStation', 'Quest.Target.RelayStation'), ('MQ04_ContainmentSite', 'Quest.Target.ContainmentSite')]:
        assert expected in actors[label].get_editor_property('target_tag').export_text()
    for label, expected in [('MQ03_BlackBoxChest', 'RelayBlackBox'), ('MQ05_PrototypeChest', 'InhibitorPrototype')]:
        assert expected in str(actors[label].get_editor_property('quest_item'))
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    game_mode = world.get_world_settings().get_editor_property('default_game_mode')
    if game_mode:
        defaults = unreal.get_default_object(game_mode)
        assert list(defaults.get_editor_property('boss_days')) == [3, 5]
        assert defaults.get_editor_property('boss_class') is not None
        print('QUEST_STORY_GAME_MODE', game_mode.get_path_name(), defaults.get_editor_property('boss_days'), defaults.get_editor_property('boss_class'))
    print('QUEST_STORY_MAP_OK', MAP)


if __name__ == '__main__':
    if '-QuestStoryChapter05TextOnly' in unreal.SystemLibrary.get_command_line():
        chapter = next(c for c in CHAPTERS if c['number'] == 5)
        quest = asset(ROOT + '/DA_MainQuest_Chapter05')
        set_props(quest, display_name=chapter['title'], description=chapter['description'],
                  offer_dialogue=chapter['offer'], progress_dialogue=chapter['progress'], completion_dialogue=chapter['completion'])
        save(quest)
        validate()
    elif unreal.SystemLibrary.get_command_line().find('-QuestStoryValidateOnly') >= 0:
        validate()
    else:
        author()
