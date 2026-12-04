# UI 디자인과 MVVM

게임 데이터와 명령은 C++ ViewModel이 관리하고, 화면 배치와 기본 스타일은 Widget Blueprint에 저장한다.
실행 시 Designer 트리를 다시 만들거나 폰트·기본 색상을 공통 스타일로 덮어쓰지 않는다.

## 편집할 에셋

| 위치 | 에셋 | 편집 범위 |
| --- | --- | --- |
| `/Game/ApocalypseSurvival/Core/UI/FrontEnd` | `WBP_HubMainMenu` | 게임 시작 → 설정 → 게임 종료 버튼. `MenuScreenSwitcher`로 기존 설정창을 전환 표시 |
| `/Game/ApocalypseSurvival/Core/UI/World` | `WBP_NpcNameplate` | NPC 이름·역할과 머리 위 개인 퀘스트 기호. `QuestIndicatorText`는 새 의뢰 `!`, 보고 가능 `?` |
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
| `/Game/ApocalypseSurvival/Core/UI/PrivateLobby` | `WBP_LobbyPartyHUD` | 개인 로비 오른쪽 위 파티 목록, 상태 안내, 준비·시작 버튼. 목록 영역을 클릭하면 매칭창 확대 |
| 같은 폴더 | `WBP_LobbyPartyMember` | 프로필 사진, 이름·방장·본인 표시, 준비 체크 |

Designer에서 폰트·색·패딩·크기·정렬을 수정하고 Compile/Save한다. 상태에 따라 변하는 장착/선택/재료 충족 색상은
기존 항목 WBP의 Class Defaults > Appearance 속성에서 설정한다. 모듈의 강조 테두리는 별도 위젯이므로 Designer에서 직접 수정한다.

퀘스트 진행/완료 탭의 상태 색상은 `WBP_QuestInventory`의 Class Defaults > Quest > Appearance에서,
파티원 이름과 준비 상태의 색상은 `WBP_LobbyPartyMember`의 Class Defaults > Lobby > Appearance에서 수정한다.
글꼴·배치와 준비 완료 음영·체크 표시는 기존 Designer 설정을 사용한다.

## 단축키와 메뉴 연결

Project Settings > Game > Frontend > Input에서 기본 단축키를 설정한다. 게임의 키 바인딩에서는 모듈창,
모듈 장착, 제작창, 퀘스트창, 선택한 아이템 제작을 각각 변경·초기화할 수 있다. 기존 사용자 저장 키는 유지한다.
제작 실행과 모듈 장착은 서로 다른 화면에서 처리되므로 같은 키를 허용한다. 창 열기/닫기 등 서로 겹치는 명령은 중복을 거부한다.

Frontend > Navigation > Player Menu Tabs가 메뉴의 탭 목록·표시 이름·위젯 이름·콘텐츠 연결을 관리한다.
`WBP_PlayerMenuTabs`의 Class Defaults > UI > Navigation > Tab Definitions를 지정하면 해당 BP만 재정의한다.
Button Name, Label Name, Indicator Name은 Designer의 위젯 이름과 연결하며 Content Index는 인벤토리의
`TabContent` WidgetSwitcher 안의 페이지 위치를 뜻한다. 별도 화면인 제작은 -1을 사용한다.
탭의 배치 순서는 Designer에서 편집하고, 페이지를 재배치하면 Content Index를 함께 수정한다. enum의 숫자나 탭 개수에 의존하지 않는다.
새로운 종류의 화면은 해당 화면을 여는 동작과 탭 enum을 구현해야 한다.

Frontend > Widgets 및 Maps에서 공용 UI 클래스와 로비 맵을 지정한다. 개별 BP의 클래스/맵 재정의가 있으면 우선 사용한다.
기본 UI 에셋을 옮길 때는 이 설정도 갱신한다. 목록·제작·퀘스트·파티 위젯을 찾기 위한 `/Game/...` 경로를 런타임 생성자에 넣지 않는다.

## 데이터와 바인딩

메인메뉴의 설정 버튼은 `ASHubMainMenuWidget.SettingsWidgetClass`에 지정한 기존 `WBP_SettingsPanel`을 연다. 뒤로가기 또는 Esc를 누르면 메인메뉴로 복귀한다. `ASLobbyAuthoring -CreateMainMenu` 실행 시 기존 메인메뉴의 배치를 보존하면서 설정 버튼과 화면 전환 위젯을 추가한다.

메인메뉴와 게임 메뉴의 설정 페이지 생성·재사용·뒤로가기·정리는 `ASSettingsPageHost`가 공통으로 처리한다. 메뉴 BP의 기존 함수와 `MenuScreenSwitcher`는 유지한다. 메뉴 진입 전 이동·타기팅·스킬 입력 정리는 `ASPlayerController.ResetGameplayInputForMenu`를 사용한다.

큰 매칭창과 작은 파티 HUD의 준비 가능 여부, 방장 시작 버튼, 모듈 동기화 대기와 상태 문구는 `FASLobbyActionState`의 공통 판정으로 결정한다. 두 ViewModel은 각 화면에 필요한 목록 표현을 담당한다. 준비 완료 상태에서는 모듈 재동기화 중에도 준비 취소가 가능하다.

파티 HUD는 `ASLobbyPartyViewModel`의 Presentation을 읽는 네이티브 뷰 어댑터를 사용한다. 실제 준비·시작은 기존 `ASLobbyPlayerController.SetReady / StartLobbyGame`을 통해 서버가 검증한다. `ASFrontendSettings.PartyHUDWidgetClass`에 HUD BP를 지정하며, 로컬 로비 컨트롤러가 HUD로 한 번 생성한다. 방 생성·참가 후 매칭창을 닫았을 때만 표시한다. 목록 영역(`ExpandPartyButton`)을 클릭하면 기존 매칭창을 열고 HUD를 숨긴다. 준비·시작 버튼은 확대 영역과 분리되어 각각의 동작만 수행한다. 다른 모달이 열려도 숨기며, 방을 나가거나 새 방을 생성·참가하면 최소화 상태를 초기화한다. 플레이어 입퇴장과 준비 상태는 기존 LobbyGameState 스냅샷을 반영하며 게임 이동 때 제거한다. HUD 자체는 입력 모드나 포커스를 바꾸지 않는다.

프로필 사진은 Windows Steam 세션에서 각 플레이어의 복제된 Steam ID로 비동기 요청 후 로컬 캐시에 보관한다. 사진이 로딩 중이거나 없으면 선택 캐릭터의 Icon, 그것도 없으면 이름 첫 글자를 표시한다. 이미지 데이터를 서버 RPC나 세이브에 넣지 않는다. 오프라인/Null 세션에서도 대체 표시로 동작한다.

준비 완료 시 프로필 위의 `ReadyShade`가 검은색 32% 농도로 사진·대체 아이콘을 어둡게 하고, 그 위 중앙에 밝은 노란색 `ReadyCheck`를 표시한다. 준비 취소 시 두 레이어를 숨겨 원래 아이콘으로 복원한다. 농도·체크 크기·색상은 `WBP_LobbyPartyMember`의 Designer에서 수정한다.

`UnrealEditor-Cmd <uproject> -run=ASLobbyAuthoring -CreatePartyHUD -unattended -nullrhi`로 두 파티 위젯 BP를 만들 수 있다. 기존 HUD에 별도 매칭창 버튼이 있다면 목록 클릭 영역으로 한 번 변환하고, 기존 파티원 위젯에는 준비 완료 오버레이를 추가한다. 나머지 Designer 편집을 보존하며 변환된 에셋은 다시 덮어쓰지 않는다.

| 화면/항목 | Manual ViewModel 컨텍스트 |
| --- | --- |
| 모듈 설정창 | `ModuleMenuVM` |
| 모듈 장착 목록 | `ModuleLoadoutVM` |
| 모듈 카드 | `ModuleEntryVM` |
| 모듈창 안의 상세 설명 | `SelectedModuleVM` (`WBP_ModuleMenu`에 직접 배치) |
| 퀘스트 목록 | `QuestInventoryVM` |
| 퀘스트 항목 | `QuestEntryVM` |
| NPC 대화 | `QuestDialogueVM` |
| 머리 위 체력바 | `HealthBarVM` |

`UnrealEditor-Cmd <uproject> -run=ASOverheadHealthBarAuthoring -unattended -nullrhi`로
`/Game/ApocalypseSurvival/Core/UI/World/WBP_OverheadHealthBar`를 생성하거나 갱신한다. 이 WBP는
`UASOverheadHealthBarWidget`을 부모로 사용하며, `HealthProgressBar.Percent`와 `FillColorAndOpacity`를
Manual `HealthBarVM` 컨텍스트의 `DisplayHealthPercent`와 `FillColor`에 바인딩한다.

View Bindings에는 표시 데이터만 연결한다. C++이 런타임 모델을 Manual 컨텍스트에 공급한다.
색상이나 폰트가 데이터 바인딩에 포함되지 않은 위젯은 Designer 설정이 그대로 유지된다.
목록은 C++이 실제 데이터 수에 맞춰 항목 WBP를 생성하며, 개별 항목의 내부 트리를 변경하지 않는다.

모듈 목록과 장착칸은 이미지로 표시한다. 클릭하면 모듈창 아래의 상세 영역에 이름·종류·기본 효과·추가 옵션이 표시된다.
인벤토리의 모듈 탭에서도 장착 이미지를 클릭하면 아래 설명이 바뀌며, 출격 후에도 효과 열람은 가능하다.
게임에서 사용하는 아이콘 7종은 `/Game/Resources/Modules/Icons`의 Unreal 텍스처다.
아이콘은 발광과 복잡한 금속 장식을 줄인 무광 카트리지·단순 표식으로 통일했다.
`DT_Modules.Icon`에서 각 모듈의 이미지를 지정한다. 같은 공격력·체력 계열은 이미지를 공유하고 특수 효과는 별도 이미지를 사용한다.
새 아이콘은 Unreal에서 텍스처로 가져온 뒤 `DT_Modules.Icon`에 지정한다.
이번 이미지 전용 WBP 이관은 `ASUIAuthoringCommandlet -ModuleArtwork`로 재현한다. 완료된 에셋은 재실행해도 덮어쓰지 않는다.

모듈의 수치·발동 조건·설명은 `/Game/ApocalypseSurvival/Modules/Balance/DT_Modules`에서 편집한다.
랜덤 옵션의 종류·범위·가중치는 같은 폴더의 `DT_ModuleOptions`에서 편집한다. 게임은 저장된 두 DataTable을 사용한다.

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
