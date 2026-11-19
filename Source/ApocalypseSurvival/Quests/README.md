# 개인 퀘스트 루팅과 보관함

퀘스트 아이템은 ASItemDefinition의 ItemType = Quest로 정의한다. 기존 상자·루팅 창·아이템 드롭을 사용하며 일반 가방에는 넣지 않는다. 서버가 수락 상태와 목표 순서를 검사한 뒤 개인 퀘스트 보관함에 기록한다.

## 퀘스트 데이터 편집

모든 퀘스트의 공통 완료 조건은 **개별 목표 달성 → FinalBossDefeated → NPC 보고**다. 개별 목표가 모두 끝나도 진행 중 상태이며, 그 이후 최종보스를 처치해야 보고할 수 있다. 수락 전이나 목표 달성 전에 잡은 최종보스는 나중에 소급하지 않는다.

Objectives에는 챕터별 추가 행동만 넣는다. 최종보스 목표를 퀘스트마다 중복 추가할 필요가 없다. Objectives를 비우면 수락 후 최종보스 처치만 요구하는 퀘스트가 된다. 퀘스트 탭에는 공통 최종보스 목표가 자동으로 표시된다.

- Project Settings → Game → Quests → Catalog에서 전체 퀘스트 카탈로그를 지정한다. 현재는 `/Game/ApocalypseSurvival/Quests/DA_QuestCatalog`를 사용한다. 새 퀘스트를 코드의 목록에 추가하지 않는다.
- 카탈로그의 Quests 배열에 ASQuestDefinition 데이터 에셋을 등록한다. 이 카탈로그가 유일한 등록 경로이며 PlayerState 컴포넌트에는 퀘스트를 따로 등록하지 않는다. 같은 우선순위에서는 배열 순서대로 대화 후보를 선택한다.
- 퀘스트 에셋에서 QuestId, 제목/설명, Objectives, 선행 퀘스트 ID, 순차 진행, 이번 판 목표 초기화 여부, 경험치, 대사를 설정한다.
- OfferNpcId는 수락할 NPC, TurnInNpcId는 완료할 NPC다. OfferNpcId가 비어 있으면 TurnInNpcId를 사용해 기존 데이터를 유지한다. 두 NPC를 다르게 지정할 수 있다.
- 퀘스트 에셋의 Auto Accept는 선행 퀘스트가 없는 최초 시작용 퀘스트에만 적용한다. 다음 챕터는 이전 챕터 보고 후 NPC에게 직접 수락하며, 재접속해도 자동 수락하지 않는다. 선행 퀘스트가 있는 의뢰는 Auto Accept가 켜져 있어도 수동 수락한다. 과거 StartingQuests/QuestCatalogAssets는 숨겨진 직렬화 호환 데이터이며 진행에 사용하지 않는다.
- Dialogue Priority는 숫자가 클수록 먼저 선택한다. 완료 가능한 퀘스트 → 새 의뢰 → 진행 안내 순서 안에서 적용하며, 같은 NPC에 여러 의뢰가 있어도 진행 안내가 새 의뢰를 막지 않는다.
- 퀘스트 전체의 Completion Items는 개별 목표 달성 후 최종보스를 처치했을 때 보관함에 표시되는 제출용 아이템이다. 기존 BossClearItems 필드와 저장 데이터는 그대로 호환된다. 개별 Objectives 안의 CompletionItems는 해당 행동 목표를 달성한 즉시 받는 아이템이며, 이것을 받아도 최종보스를 처치하기 전에는 퀘스트를 완료할 수 없다.
- 카탈로그는 중복 QuestId, 누락된 선행 퀘스트, 순환 선행 관계와 잘못된 목표를 검사한다. 잘못된 카탈로그나 알 수 없는 저장 퀘스트를 만나면 기존 세이브를 덮어쓰지 않고 오류를 알린다.
- 진행 가능한 목표와 완료 여부는 FASQuestProgress의 공통 판정을 사용하며, 아이템 획득 가능 여부와 실제 이벤트 적용도 동일한 조건을 검사한다. 순차 목표는 이벤트 적용 전의 대상만 진행하므로 한 번의 획득으로 다음 목표까지 완료하지 않는다.
- 수락·보고·복원 등 하나의 상태 변경 안에서 발생한 알림은 마지막에 한 번 전달한다. 프로필 저장과 UI 갱신도 최종 상태를 기준으로 실행된다.

### 새 퀘스트 추가 순서

1. 콘텐츠 브라우저에서 Data Asset → ASQuestDefinition으로 생성하거나 기존 챕터를 복제한다. 새 QuestId와 각 ObjectiveId를 지정한다.
2. 각 목표의 Objective Type을 선택하고 표시되는 대상과 RequiredCount를 설정한다. Collect Item은 ItemDefinition, Enter Area와 Interact with NPC는 TargetTag, Defeat Monster는 TargetMonsterDefinition과 KillCredit을 사용한다. EventTag는 종류에서 자동 결정되며 수집 대상 태그는 아이템에서 읽는다. 별도 서버 이벤트가 필요할 때만 Custom Event (Advanced)를 선택한다.
3. NPC ID, 선행 QuestId, 대사와 진행 방식을 설정하고 DA_QuestCatalog의 Quests에 등록한다.
4. 맵의 NPC·트리거·상자에 대상과 아이템을 연결한다. 몬스터 처치 목표는 퀘스트의 TargetMonsterDefinition에서 기존 몬스터 데이터 에셋을 선택하고, 목표의 CompletionItems에 개인 보관함으로 자동 지급할 아이템을 넣는다. 몬스터나 드롭 테이블을 수정하지 않는다.
5. 기존 퀘스트의 QuestId/ObjectiveId는 저장 키이므로 내용이나 순서만 바꿀 때 유지한다. ID를 바꾸거나 등록된 과거 퀘스트를 삭제하려면 별도 저장 마이그레이션이 필요하다.

| 목표 | EventTag | 대상 설정 |
|---|---|---|
| 지역 진입 | Quest.Event.ZoneEntered | ASQuestArea의 TargetTag |
| 퀘스트 아이템 획득 | Quest.Event.ItemCollected | 아이템의 QuestTargetTag 및 목표의 ItemDefinition |
| 기존 몬스터 처치 및 개인 아이템 지급 | Quest.Event.EnemyKilled | 목표의 TargetMonsterDefinition / CompletionItems / KillCredit |
| NPC 상호작용 | Quest.Event.Interacted | ASQuestNpcDefinition의 InteractionTargetTag |
| 최종보스 처치 | Quest.Event.FinalBossDefeated | 모든 퀘스트에 공통 필수 조건으로 자동 적용 |

새 행동 유형은 신뢰할 수 있는 서버 게임플레이 코드/BP에서 ASQuestComponent.HandleQuestEvent를 호출해 연결한다. 새로운 대상이나 기존 행동 조합으로 퀘스트를 만드는 데에는 C++ 수정이 필요 없다.

## 지도 퀘스트 마크

미니맵과 M 전체 지도는 동일한 `ASMapWidget`에서 작은 노란색 마크를 그린다. 별도 마커 액터나 위젯 배치는 필요 없다. 위젯의 `Map|Style → Quest Marker Color / Quest Marker Size`에서 색과 크기를 편집한다(기본 노란색, 6).

서버가 각 플레이어의 현재 활성 목표를 기준으로 위치를 계산하고 해당 소유자에게만 복제한다. 시야 밖·먼 거리의 목표도 안내할 수 있으며 다른 플레이어의 개인 퀘스트 위치는 표시하지 않는다. 지역 목표는 일치하는 `ASQuestArea`, 수집 목표는 개인 획득이 가능한 아이템이 남은 상자, 처치 목표는 실제로 살아 있는 대상 몬스터를 공급하는 퀘스트 스포너 지역을 표시한다. 몬스터가 현재 생성되지 않은 스포너는 표시하지 않는다. 방장의 다른 챕터에서 생성된 몬스터라도 자신의 처치 목표와 일치하면 해당 지역을 안내한다.

목표 액터는 월드 공용 `ASQuestTargetRegistry`에 등록한다. 최초 한 번만 월드를 탐색하며 이후 액터 생성·제거, 서브레벨 추가·제거, 상자 인벤토리 변경과 스포너 생존 수 변경으로 목록 및 개인 마커를 갱신한다. 같은 프레임의 변경 알림은 다음 틱에 한 번으로 합치고, 퀘스트 자체가 변경되면 즉시 다시 계산한다. 마커 위치를 주기적으로 탐색하는 타이머는 사용하지 않는다.

목표 달성 시 다음 목표로 전환한다. 보스와 NPC의 위치는 지도에 표시하지 않으며, 개별 목표가 끝나 보스 처치·생환을 기다리는 동안에는 목적지 마크를 표시하지 않는다. 랜덤 캠프 상자는 서버에서 선택되어 실제 남아 있는 상자만 표시한다. 마크는 저장 데이터에 기록하지 않는다.

퀘스트 NPC 머리 위의 이름표는 해당 화면을 보는 플레이어의 개인 퀘스트 상태를 사용한다. 받을 수 있는 새 퀘스트가 있으면 `!`, 보고·보상 수령 가능한 퀘스트가 있으면 `?`를 표시하며 `?`가 우선한다. 진행 안내만 남아 있거나 해당 NPC와 관련된 퀘스트가 없으면 기호를 숨긴다. 대화와 같은 `FindQuestForNpc` 판정을 사용하고 개인 퀘스트 변경 이벤트로 갱신한다. `WBP_NpcNameplate`의 `QuestIndicatorText`에서 색·크기·위치를 편집한다.

## 플레이 흐름

- L키로 퀘스트 페이지를 바로 열고, 같은 페이지에서 L키를 다시 누르거나 Esc를 누르면 닫는다. 인벤토리·제작 화면에서 L키를 누르면 퀘스트 페이지로 전환한다. 기존 상단 퀘스트 탭도 유지한다.
- 퀘스트 화면의 `진행 중` / `완료` 탭으로 목록을 구분하며 각 탭에 건수를 표시한다. `보고 가능`과 `생환 대기`는 아직 보고가 끝나지 않았으므로 진행 중에 포함한다. NPC 보고를 끝낸 `RewardClaimed` 의뢰만 완료 탭에 들어간다. 목록이 열린 상태에서도 진행·보고 결과를 반영한다.
- UI 에셋에는 `ASUIAuthoring -QuestJournalTabs`로 두 상태 탭을 추가했다. 기존 제목·목록·MVVM 바인딩을 유지하는 대상 한정 수정이며 다른 UI 에셋은 다시 생성하지 않는다.

- 1챕터: 연구원에게 수락 → 캠프 상자에서 일지 가져오기 → 같은 판의 최종보스 처치 및 ID 카드 자동 회수 → 연구원 보고.
- 2챕터: 1챕터 보고 → 2챕터 수락 → 실험실 가장 안쪽 진입 → 기존 엘리트 처치 및 실험기록 자동 획득 → 같은 판의 최종보스 처치 → 연구원 보고.
- 3챕터: 중계소 조사 → 통신 블랙박스 회수 → 같은 판의 5일차 밤 최종보스 처치·귀환 → 연구원 보고.
- 4챕터: 봉쇄구역 조사 → 독성 거미 처치 및 안정화 표본 확보 → 같은 판의 5일차 밤 최종보스 처치·귀환 → 연구원 보고.
- 5챕터: 억제제 시제품 회수 → 장갑 거미 2마리 처치 및 현장 관찰기록 확보 → 같은 판의 5일차 밤 최종보스 처치·귀환 → 연구원 보고 및 미확인 신호의 단서 발견. 전체 스토리는 이후 챕터로 이어진다.
- 각 챕터는 별도 출격으로 진행한다. 새 챕터의 에셋·대사·테스트 배치와 전체 스토리는 `Tools/Quests/STORY.md`를 참고한다. 새 테스트맵은 `/Game/ApocalypseSurvival/Maps/Test/Map_MainQuest_Story_Test`다.
- 상자를 여는 것만으로는 진행되지 않는다. 기존 루팅 창에서 아이템을 가져와야 한다.
- 상자 아이템은 각 플레이어가 독립적으로 획득한다. 몬스터 처치 보상은 각 플레이어의 수락 상태와 선행 목표를 확인한 뒤 개인 퀘스트 보관함에 자동 기록한다.
- 자신의 목표가 완료되면 자신의 루팅 창에서 해당 퀘스트 아이템이 사라진다. 일반 아이템의 공유 루팅 규칙은 유지한다.
- 일반 가방 용량을 차지하지 않고, 퀵슬롯·장착·제작·버리기·거래의 대상이 아니다.
- 인벤토리 상단 퀘스트 탭에서 아이템 획득 상태와 목표 진행도를 확인한다. UI 안내는 특정 NPC나 지역에 고정하지 않는다.
- 퀘스트 화면은 ASQuestInventoryViewModel의 FieldNotify Presentation을 표시한다. 컴포넌트 구독·상태 문구·목표 및 아이템 수량 계산은 ViewModel에 있고, 위젯은 게임 데이터를 직접 조회하지 않는다.
- `/Game/ApocalypseSurvival/Quests/UI`의 `WBP_QuestInventory`, `WBP_QuestEntry`, `WBP_QuestDialogue`에서 화면을 편집한다. Manual 컨텍스트는 각각 `QuestInventoryVM`, `QuestEntryVM`, `QuestDialogueVM`이다. 자세한 편집 안내는 `Tools/UI/README.md`를 참고한다.
- 인벤토리·퀘스트·모듈·제작은 같은 상단 탭을 사용하며 제작 화면에서도 다른 탭으로 돌아올 수 있다. 모듈 탭에서는 이번 출격에 장착한 모듈을 확인한다. 모듈 교체는 기존 로비 선택 규칙을 따른다.

## 저장과 소유권

개인 프로필의 디스크 입출력은 `Core/Persistence/ASPlayerProfileStorage`가 담당한다. 기존 저장 슬롯과 `UASModuleSaveGame`의 버전 2/3 형식은 유지한다. 동일한 프로필 내용은 다시 기록하지 않는다.
퀘스트의 일반 진행 수치는 최대 0.3초 단위로 모아 최신 스냅샷을 저장한다. 수락·완료·보상 수령 등 상태 전환과 명시적 저장, 게임 단계 전환·맵 이동 시점은 대기 중인 변경을 즉시 반영한다. 출격 중에만 유효한 목표가 내보내는 저장 내용이 같으면 추가 저장 요청을 보내지 않는다.

PlayerState의 ASQuestComponent가 퀘스트 보관함을 소유한다. 아이템 데이터 에셋과 목표 수량이 보관함의 원장이다. 동일한 획득 사실을 두 곳에 중복 저장하지 않으므로 목표와 보관함이 어긋나지 않는다. 기존 개인 프로필 저장·소유자 전용 복제를 재사용한다.

- 진행 중 증거는 이번 판의 임시 보관이다. 패배하거나 생환 전에 종료하면 증거와 미완료 목표를 초기화하며 수락 상태는 유지한다.
- 조건을 갖추어 최종보스를 처치하면 증거가 저장되고 맵 이동/재실행 후에도 연구원에게 전달할 수 있다.
- 저장된 개별 목표 수치가 전부 채워져 있어도 진행 중 상태를 완료 상태로 승격하지 않는다. 실제 생환하여 보고 대기가 된 기록은 유지한다. 이전 데이터의 명시적 최종보스 목표를 제거해도 나머지 목표 ID와 보고 대기/제출 상태는 그대로 복원한다.
- 보고 완료 시 해당 챕터 아이템을 제출 처리하고 다음 챕터를 해금한다. 중복 제출은 거절한다.
- 이전 저장 파일의 목표 진행도는 같은 QuestId/ObjectiveId로 복원한다. 2챕터의 실험기록 목표 ID도 유지하므로 이미 획득한 기록을 다시 지급하지 않으며 세이브를 삭제할 필요가 없다.

## 배치 및 데이터

1. PlayerState는 AASPlayerState 계열을 사용한다. QuestComponent·QuestDialogueComponent·PlayerProfileComponent는 기본 생성되므로 BP에 중복 추가하지 않는다. 퀘스트 상태와 저장은 QuestComponent, 대화 세션·서버 버튼 검증·개인 위젯은 QuestDialogueComponent가 담당한다. 기존 퀘스트 컴포넌트의 대화 호출은 호환용 전달 함수로 남아 있다.
2. Quests/NPC/BP_QuestNpc_Researcher를 배치한다. 연결된 DA_QuestNpc_Researcher에서 NPC ID·표시 이름·일반 대사·상호작용 목표 태그를 편집한다. 새 NPC는 ASQuestNpcDefinition 에셋을 만들고 ASQuestNpc BP의 Definition에 지정한다.
3. 세 캠프에 Quests/World/BP_QuestChest_ExpeditionCamp를 하나씩 배치한다. 이 BP에 일지와 RandomSelectionGroup = ExpeditionCamps가 설정되어 있다. 서버가 판마다 한 곳만 선택한다. 새 상자는 ASQuestLootChest BP에서 QuestItem, QuestItemQuantity, ChestDisplayName과 선택 그룹을 직접 지정한다. 기본 네이티브 클래스에는 특정 일지가 들어 있지 않다.
4. 실험실 가장 안쪽에 Quests/World/BP_QuestArea_Laboratory 트리거를 배치한다. 새 지역은 ASQuestArea BP나 배치 인스턴스의 TargetTag를 목표와 일치시킨다. 기본 클래스는 실험실로 고정되어 있지 않다.
5. 기존 엘리트와 보스를 그대로 사용한다. 퀘스트 목표의 TargetMonsterDefinition에서 대상 몬스터의 기존 ASMonsterDefinition을 선택한다. 2챕터는 DA_EliteMonster를 대상으로 하고 목표 완료 시 실험기록 1개를 자동 지급한다. 몬스터의 BP·컴포넌트·드롭 테이블에 퀘스트 설정을 넣지 않는다.
6. 일반 상자에도 InitialLoot에 Quest 아이템을 넣을 수 있다. 해당 아이템만 개인 보관함으로 라우팅된다.

아이템 에셋 경로: /Game/ApocalypseSurvival/Quests/Items. 일지는 수집 목표의 ItemDefinition과 아이템의 QuestTargetTag로 연결한다. 실험기록은 처치 목표의 CompletionItems에, ID 카드는 1챕터 전체의 Completion Items(BossClearItems)에 설정한다. 대사는 기존 퀘스트 에셋에서 수정한다.

새 퀘스트 상자는 ASQuestLootChest를 사용한다. 아이템 에셋과 퀘스트 목표 연결은 에디터에서 직접 수정할 수 있다.

## 몬스터 처치와 자동 지급

### 방장 기준 퀘스트 몬스터 스폰

`ASQuestMonsterSpawner`는 서버의 로컬 컨트롤러(기존 로비와 같은 방장 판정)의 개인 퀘스트를 확인한다. 방장이 수락한 퀘스트에서 해당 처치 목표가 활성화된 동안만 몬스터를 생성한다. 선행 지역 진입·수집 목표가 남았거나 처치 목표가 끝났거나 출격이 종료되면 생성하지 않고 자신이 만든 살아 있는 몬스터를 정리한다. 지연된 프로필 로드도 0.5초 주기로 확인한다.

- `Quests/World/BP_QuestSpawner_Chapter02_ArmoredSpider`: 2챕터 `CollectRecord`, 장갑 거미 1마리.
- `Quests/World/BP_QuestSpawner_Chapter04_VenomSpider`: 4챕터 `RecoverStabilizer`, 독성 거미 1마리.
- `Quests/World/BP_QuestSpawner_Chapter05_ArmoredSpiders`: 5챕터 `ObserveArmoredSpiders`, 장갑 거미 최대 2마리.
- 실제 맵의 Always Loaded 퀘스트 서브레벨에 스포너 BP를 배치한다. Spawn Points는 스포너 기준 상대 위치이며 기본값은 지면에서 캡슐 중심을 띄운 Z=100이다. 지형과 NavMesh에 맞춰 조정한다.
- Quest Definition, Objective Id, Monster Class, Spawn Count로 후속 챕터에 재사용한다. 생성 실패나 목표 미완료 상태의 몬스터 소실은 Respawn Delay(기본 5초) 후 재시도한다. 현재 지원하는 방장은 리슨 서버/싱글플레이의 로컬 플레이어이며 전용 서버에서는 임의 참가자를 방장으로 선택하지 않는다.
- 퀘스트 스포너가 만든 몬스터는 일반 밤 웨이브 생성 수에 포함되지 않으므로 밤 웨이브 처치 수에서도 제외한다. 개인 처치 기록, 경험치, 드롭과 퀘스트 처치 판정은 기존 경로를 유지한다.
- 방장 기준은 **스폰에만** 적용한다. 다른 유저의 수락·지역 진입·상자 수집·최종보스·보고를 방장 진행도로 제한하거나 세이브를 덮어쓰지 않는다. 처치 보상도 각자의 목표 활성화 여부와 기존 KillCredit으로 판정한다. 다른 챕터라도 수집할 상자가 있으면 자신의 퀘스트를 진행할 수 있다.
- 퀘스트 상자의 아이템은 공유 소모품이 아닌 개인 획득 권리다. 한 명이 가져가도 공유 템플릿 수량은 유지하며 다른 유저의 UI에서 사라지지 않는다. 이미 획득했거나 해당 목표가 활성화되지 않은 유저에게만 숨긴다. 일반 아이템과 유물의 공유 획득 규칙은 유지한다.

`Tools/Quests/author_quest_spawners.py`로 프리셋을 작성하며 `-QuestSpawnerValidateOnly`는 검증만 한다. `-QuestSpawnerUpdateTestMap`은 생성된 스토리 테스트맵의 고정 거미를 위 스포너로 교체한다. 실제 `Map_Ruins`와 사용자가 배치 중인 서브레벨은 수정하지 않는다.

### 개인 처치 목표 판정

- 퀘스트 Objectives에 Objective Type = Defeat Monster를 지정한다. TargetMonsterDefinition은 기존 몬스터 데이터 에셋, RequiredCount는 필요한 처치 수다. 수집용 ItemDefinition과 TargetTag는 숨겨지며 판정에 사용되지 않는다. TargetMonsterDefinition을 비우면 모든 몬스터를 센다.
- 같은 목표의 CompletionItems에 지급할 퀘스트 아이템과 수량을 넣는다. 필요한 처치 수를 모두 채운 순간 개인 보관함에 한 번 기록되며, 월드 아이템이나 일반 인벤토리 슬롯을 만들지 않는다.
- KillCredit = SharedRun은 같은 판에서 해당 목표를 진행 중인 플레이어가 각자 처치를 인정받는다. KillerOnly는 막타를 친 플레이어만 인정한다. 2챕터는 SharedRun으로 설정되어 있다.
- 수락하지 않았거나 선행 목표가 남았거나 이미 처치 목표를 완료/제출했다면 지급하지 않는다. 수락 전에 잡은 몬스터는 나중에 소급하지 않는다. 수집 이벤트나 바닥 아이템으로 처치 목표를 우회할 수 없다.
- Actor 몬스터와 기존 MonsterDefinition을 공유하는 Mass 몬스터가 공통 서버 처치 알림을 사용한다. Mass는 처리 중 콜백으로 Entity 상태를 바꾸지 않도록 다음 틱에 알린다.
- 아이템 보관 여부는 목표 완료 기록으로 복원하므로 목표와 아이템 지급이 어긋나지 않는다. 판 실패, 생환 저장, NPC 제출 규칙도 기존과 같다.
- 일반 몬스터의 드롭 테이블과 확률은 별도 시스템으로 유지된다. 퀘스트를 위해 드롭 테이블을 만들거나 몬스터 데이터를 복제하지 않는다.

플레이 흐름: 상자 클릭 → 일지 루팅 → 인벤토리의 퀘스트 탭에서 일지 1/1과 최종보스 목표 확인 → 생환 → 연구원에게 보고. 로비 연결은 보류 상태다.

## 공통 완료 조건 테스트

1. 수락 후 개별 목표를 달성한다. 퀘스트 탭은 최종보스 처치 대기를 표시해야 하고, NPC 보고는 아직 불가능해야 한다.
2. 마지막 보스 날에 기존 스폰 시스템으로 나온 최종보스를 처치한다. 생환/완료 가능 상태로 바뀌고 퀘스트 전체의 완료 아이템이 지급되어야 한다.
3. 맵 재진입 후 NPC에게 보고한다. 다음 챕터는 새로 수락한 이후의 최종보스 처치를 요구하며, 이전 챕터의 처치를 재사용하지 않는다.
4. 빠르게 검사하려면 테스트용 게임모드 BP에서 BossDays를 [1]로 두고 테스트맵 GameMode Override에 지정한다. 같은 공통 완료 처리를 1일차 밤에 확인할 수 있다.
