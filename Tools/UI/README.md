# UI 디자인과 MVVM

게임 데이터와 명령은 C++ ViewModel이 관리하고, 화면 배치와 기본 스타일은 Widget Blueprint에 저장한다.
실행 시 Designer 트리를 다시 만들거나 폰트·기본 색상을 공통 스타일로 덮어쓰지 않는다.

## 편집할 에셋

| 위치 | 에셋 | 편집 범위 |
| --- | --- | --- |
| `/Game/ApocalypseSurvival/Modules/UI` | `WBP_ModuleMenu` | U 모듈창, 좌우 비율, 목록과 상세 영역, 버튼, 안내 문구 배치 |
| 같은 폴더 | `WBP_ModuleLoadout` | 공용 장착 목록. 모듈창에서는 세로, 인벤토리 탭에서는 가로 |
| 같은 폴더 | `WBP_ModuleLoadoutEntry` | 장착칸의 이미지·선택 테두리·장착 표시 |
| 같은 폴더 | `WBP_ModuleInventoryEntry` | 보유 모듈의 격자 셀·아이콘·장착 표시 |
| `/Game/ApocalypseSurvival/Quests/UI` | `WBP_QuestInventory` | 퀘스트 탭의 제목·목록·빈 목록 안내 |
| 같은 폴더 | `WBP_QuestEntry` | 퀘스트별 제목·상태·설명·목표·물품 |
| 같은 폴더 | `WBP_QuestDialogue` | NPC 대화창과 계속/닫기 버튼 |
| `/Game/ApocalypseSurvival/Items/UI` | `WBP_PlayerMenuTabs` | 공통 메뉴 탭의 버튼·활성 표시 |
| 같은 폴더 | 기존 `WBP_InventoryPanel`, `WBP_Crafting` | 인벤토리와 제작창의 실제 실행 레이아웃 |
| 같은 폴더 | 기존 슬롯·루팅·제작 항목 WBP | 개별 항목의 스타일 |

Designer에서 폰트·색·패딩·크기·정렬을 수정하고 Compile/Save한다. 상태에 따라 변하는 장착/선택/재료 충족 색상은
기존 항목 WBP의 Class Defaults > Appearance 속성에서 설정한다. 모듈의 강조 테두리는 별도 위젯이므로 Designer에서 직접 수정한다.

## 데이터와 바인딩

| 화면/항목 | Manual ViewModel 컨텍스트 |
| --- | --- |
| 모듈 설정창 | `ModuleMenuVM` |
| 모듈 장착 목록 | `ModuleLoadoutVM` |
| 모듈 카드 | `ModuleEntryVM` |
| 모듈창 안의 상세 설명 | `SelectedModuleVM` (`WBP_ModuleMenu`에 직접 배치) |
| 퀘스트 목록 | `QuestInventoryVM` |
| 퀘스트 항목 | `QuestEntryVM` |
| NPC 대화 | `QuestDialogueVM` |

View Bindings에는 표시 데이터만 연결한다. C++이 런타임 모델을 Manual 컨텍스트에 공급한다.
색상이나 폰트가 데이터 바인딩에 포함되지 않은 위젯은 Designer 설정이 그대로 유지된다.
목록은 C++이 실제 데이터 수에 맞춰 항목 WBP를 생성하며, 개별 항목의 내부 트리를 변경하지 않는다.

모듈 목록과 장착칸은 이미지로 표시한다. 클릭하면 모듈창 아래의 상세 영역에 이름·종류·기본 효과·추가 옵션이 표시된다.
인벤토리의 모듈 탭에서도 장착 이미지를 클릭하면 아래 설명이 바뀌며, 출격 후에도 효과 열람은 가능하다.
이미지 원본 7종과 편집 프롬프트는 `Content/Resources/Modules/Source`에 보관하며, Unreal 텍스처는 `/Game/Resources/Modules/Icons`에 있다.
아이콘은 발광과 복잡한 금속 장식을 줄인 무광 카트리지·단순 표식으로 통일했다. 이전 원본은 `Source/Legacy`에 보관한다.
`DT_Modules.Icon`에서 각 모듈의 이미지를 지정한다. 같은 공격력·체력 계열은 이미지를 공유하고 특수 효과는 별도 이미지를 사용한다.
`Tools/UI/import_module_art.py`는 기존 텍스처를 Resources로 옮기고 원본을 다시 가져온 뒤 효과별 Icon을 연결한다. 나머지 모듈 데이터 보존을 검사한다.
이동 후 `ASUIAuthoringCommandlet -FixModuleArtRedirectors`로 참조를 정리한다.
이번 이미지 전용 WBP 이관은 `ASUIAuthoringCommandlet -ModuleArtwork`로 재현한다. 완료된 에셋은 재실행해도 덮어쓰지 않는다.

장착할 슬롯을 먼저 선택하고 보유 모듈을 선택한다. 같은 종류는 기존 서버 중복 제한과 같은 `GetCoreEffectIdentity()`로 판정한다.
`AttackPowerModule`(공격력 모듈)과 `OutputAmplifier`(출력 증폭기)는 `CoreEffectId=AttackPower`를 공유하는 같은 종류다.

| 선택 슬롯 | 조건 | 동작 |
| --- | --- | --- |
| 비어 있음 | 다른 슬롯에 같은 종류 없음 | 선택한 슬롯에 장착 |
| 비어 있음 | 다른 슬롯에 같은 종류 있음 | 장착 불가 |
| 장착됨 | 선택한 슬롯의 모듈과 같은 종류 | 선택한 슬롯 교체 |
| 장착됨 | 다른 종류이고 빈 슬롯 있음 | 다른 슬롯과 중복되지 않을 때 빈 슬롯에 장착 |
| 장착됨 | 다른 종류이고 빈 슬롯 없음 | 나머지 슬롯과 중복되지 않을 때 선택한 슬롯 교체 |

다른 슬롯에 같은 종류가 있어도 그 슬롯을 자동으로 찾아 교체하지 않는다.
장착 슬롯의 모듈을 클릭하면 기본 동작 버튼이 `[F] 장착 해제`로 바뀌고 F로 해당 슬롯만 해제한다.
보유 목록에서 모듈을 고르면 F는 장착/교체 동작으로 돌아온다. F를 길게 눌렀을 때 반복 실행하지 않는다.
버튼은 실제 목적지와 장착/교체/해제 동작을 표시하며, 모든 변경은 기존 프로필·서버 검증을 거친다.
관련 자동화 테스트 소스와 전용 테스트 저장파일은 사용자 요청으로 정리했다.

`BindWidget`로 연결된 위젯 이름은 기능 연결에 사용된다. 이름을 바꾸려면 C++ 선언도 함께 변경한다.
공용 창 클래스·로스터·표시 순서는 Project Settings > Game > Frontend에서 설정한다.
모듈 열기/닫기와 장착/해제는 키 바인딩 화면에서 변경할 수 있고 안내 문구도 실제 키를 따라 갱신된다.
상위 레이아웃이나 자식 장식 위젯은 자유롭게 변경할 수 있다.
동적 목록에서 사용할 항목 WBP는 Class Defaults의 Entry Widget Class에서 바꿀 수 있다.
모듈 격자 열 수는 `WBP_ModuleMenu`의 Inventory Columns로, 빈 칸을 포함한 최소 표시 수는 Minimum Inventory Cells로 설정한다.

모듈 WBP는 위 표의 4개만 사용한다. 상세 설명은 `WBP_ModuleMenu` 안의 `Detail_` 위젯들에서 편집한다.
장착 목록 방향은 `WBP_ModuleLoadout`의 Layout Orientation으로 설정한다. 모듈창에서는 Designer에서
자식 `LoadoutWidget`을 선택하고 Vertical로 지정하며, 인벤토리 탭은 기본 Horizontal을 사용한다.
공용 목록의 `SlotsPanel`은 방향 변경을 지원하는 Stack Box로 유지한다.

## 최초 마이그레이션 도구

에디터 전용 `ASUIAuthoringCommandlet`이 초기 WBP와 MVVM 바인딩을 생성하고 기존 인벤토리·제작의 실행 레이아웃을
WBP에 저장한다. 마이그레이션 버전이 기록된 에셋은 재실행해도 다시 생성하지 않아 이후 디자인 편집을 보존한다.

```powershell
& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' `
  'C:\Unreal\9th-Team5-Final-Project\ApocalypseSurvival.uproject' `
  '-run=/Script/ApocalypseSurvivalEditor.ASUIAuthoringCommandlet' -unattended -nop4 -nosound
```

이 도구는 Editor 모듈에만 포함된다. 패키징된 게임의 기능과 서버 장착/퀘스트 검증은 Runtime 모듈에서 유지된다.

제작 UI의 초기 이관 과정에서 누락된 열 간격·버튼 정렬·이미지 확대는 `-RepairCrafting`으로 제작 WBP 3개만 복원할 수 있다.
복원 여부는 에셋 메타데이터에 기록하므로 재실행해도 이후 Designer 편집을 덮어쓰지 않는다.
`WBP_Crafting`의 `RecipeColumnWidth`, `MaterialColumnWidth`, `ResultPreviewSize`, `CraftButtonSize`에서 각 영역의 크기를 조정한다.

모듈창에서 안내 문구 변경으로 영역 크기가 변하는 문제는 `-RepairModuleLayout`으로 `WBP_ModuleMenu`만 수정한다.
창은 1480×900 기준으로 화면에 맞춰 축소하고, `EquipActionSize`(64),
`ControlsHintSize`(40)에서 각 안내 영역의 높이를 고정한다. 긴 문구는 영역 안에서 줄바꿈한다.
복구 버전을 에셋에 기록하므로 재실행해도 이후 Designer 편집을 덮어쓰지 않는다.

`-SimplifyModuleFooter`는 왼쪽 아래의 별도 장착 해제 버튼과 서버 동기화 상태 문구 및 빈 영역을 제거한다.
장착 슬롯의 모듈을 선택한 뒤 상세 영역 버튼 또는 F로 해제하는 동작은 유지한다.
