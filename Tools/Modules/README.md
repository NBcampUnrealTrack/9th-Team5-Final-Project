# 시작 모듈 카탈로그

기존 `DT_Modules`, `DT_ModuleOptions`에 추가된다. 기존 행과 아이콘은 유지한다.
로비 장착 슬롯은 3개이며, 동일 핵심 효과의 중복 장착은 기존 규칙대로 금지된다.

## 장착 화면

- **U**: 모듈창 열기/닫기. **Esc** 또는 닫기 버튼으로도 닫는다.
- 대기 중인 로비: 왼쪽 모듈칸(빈 칸 포함) 클릭 → 오른쪽 보유 모듈 선택 → **F** 또는 상세 설명 아래의 장착 버튼으로 장착. 장착 모듈을 선택하면 같은 버튼과 **F**로 해제한다.
- 왼쪽에는 장착 모듈과 각 효과를 세로로 표시한다. 오른쪽에는 보유 모듈을 8열 격자로 표시하고, 클릭한 인스턴스의 기본 효과와 추가 옵션을 오른쪽 아래에 표시한다. 모듈 선택만으로는 장착이 바뀌지 않는다.
- 아이콘은 `DT_Modules`의 `Icon`을 사용한다. 아이콘 미지정 모듈은 분류와 이름으로 표시하며, 장착 중인 모듈과 현재 선택한 모듈을 구분한다.
- 게임 시작 절차(캐릭터 선택 포함) 이후: 현재 장착 목록만 표시하며 변경할 수 없다.
- 변경은 즉시 개인 저장 파일에 반영된다. 별도 입력 에셋이나 위젯 BP 지정은 필요 없다.
- 서버는 로비에서 받은 장착 정보를 유지하고, 게임 중 화면은 서버에서 복제한 장착 목록을 표시한다.
- 로비의 장착 변경은 프로필 컴포넌트가 저장·요청 번호·서버 확인 응답을 관리한다. 적용 중에는 추가 편집을 잠그고, 서버가 거절하면 확인된 장착 목록으로 복원하고 오류를 표시한다.
- 모듈을 변경하면 준비 상태가 해제된다. 서버 장착 적용이 완료된 후 다시 준비한다. 응답이 8초 동안 오지 않으면 재시도 안내를 표시한다.
- 장착 정보 전달은 기존 프로젝트의 신뢰된 로컬 협동 프로필 방식을 사용한다.
- 입력창에 글자를 입력하는 동안 U는 단축키로 처리하지 않는다.

메뉴 열기/닫기는 `UASModuleMenuSubsystem`이 담당한다.
`UASModuleMenuWidget`은 기존 `UASModuleLoadoutWidget`을 포함하며, 장착 목록 표시는
로비와 게임 안에서 같은 위젯과 ViewModel을 사용한다. 공용 `WBP_ModuleLoadout`의 Layout Orientation을 모듈창에서는 Vertical, 인벤토리 탭에서는 Horizontal로 설정한다.
로비에서는 개인 선택의 미리보기를 표시하고 모듈칸 클릭·보유 목록·해제 기능을 추가한다.
게임 시작 후에는 서버 적용 목록을 표시한다. 기존 메뉴에 사용하는 조회 화면도 그대로 유지된다.

화면 구성과 상태 갱신을 분리했다. 보유 목록이나 로비/게임 모드가 바뀔 때 목록 항목을 갱신하고,
선택 시에는 기존 목록을 유지하며 선택 강조와 상세 설명을 갱신한다. 장착 상태 표시는 현재 장착 목록을 참조한다.
`UASPlayerProfileComponent::CanEquipModule`과 `UASModuleCollectionSubsystem::ValidateEquipModule`이
버튼/F 입력과 실제 장착의 공통 사전 검사를 담당한다. 서버는 수신한 장착 목록을 별도로 검증한다.
`ASModulePresentation::Build`가 왼쪽 목록·상세 설명·툴팁의 효과 문구를 공통 생성한다.
`SetSlotSelectionEnabled`는 강조 슬롯 및 배치와 독립적으로 클릭 허용 여부를 설정한다.

화면 배치와 스타일은 `/Game/ApocalypseSurvival/Modules/UI`의 WBP에서 편집한다.
`UASModuleMenuViewModel`이 선택 상태, 구독, 버튼 사용 가능 여부 및 명령을 관리하며 각 항목은 `ModuleEntryVM`에 바인딩한다.
상세 설명은 별도 WBP 대신 `WBP_ModuleMenu` 내부에 배치하고 `SelectedModuleVM`에 바인딩한다. 모듈 WBP는 전체 창·공용 목록·장착칸·인벤토리 셀의 4개다.
자세한 편집 위치는 [UI 편집 안내](../UI/README.md)를 참고한다.

### 멀티플레이 성능 점검

- 장착 목록과 효과 적용 상태는 소유자에게만 복제되며 모듈 컴포넌트는 Tick을 사용하지 않는다.
- `HandleLocalModulesChanged`는 소유 목록 변경에도 해금 정보 RPC와 로비 장착 제출을 실행한다.
  장착이 바뀌지 않은 보상 지급에서도 서버 검증·확인 응답·장착 변경 알림이 발생한다.
  보상 일괄 지급, 해금/장착 변경 이벤트 구분, 동일 장착 제출 생략을 후속 최적화 후보로 둔다.
- 프로필 저장은 동기식이며 소유 모듈과 퀘스트를 함께 직렬화한다. 소유 목록이 커지거나 짧은 시간에
  여러 보상이 들어오면 로컬 프레임 정지 가능성이 있으며, 리슨 호스트에서는 서버 틱에도 영향을 줄 수 있다.
- 아이콘 최초 로딩은 동기식이고 격자는 전체 항목을 생성한다. 대량 소유 시에는 비동기 사전 로딩과
  가상화 목록을 검토한다. 각 항목의 동일한 데이터 갱신은 생략한다.
- 위 항목은 코드 경로를 점검한 결과이며 실제 다중 클라이언트 부하 측정 결과는 아니다.

테스트용 모듈이 필요하면 콘솔에서 `DebugGiveRandomModule 10`을 입력한다.
로비와 게임 모두에서 본인 보유 목록에 랜덤 모듈을 지급하고 저장하며 자동 장착하지 않는다.

| ModuleId | 이름 | 핵심 효과 |
| --- | --- | --- |
| OutputAmplifier | 출력 증폭기 | 공격력 +2 |
| BioArmor | 생체 강화판 | 최대 체력 +25 |
| AetherCapacitor | 에테르 축전지 | 최대 마나 +20 |
| AuxiliaryPower | 보조 동력원 | 최대 스태미나 +20 |
| MobilityAssist | 기동 보조기 | 이동 속도 +30 cm/s |
| CombatCycle | 전투 순환기 | 직접 처치 시 마나 3 회복, 발동 간격 1초 |
| EmergencyRepair | 긴급 복구 장치 | 살아 있는 상태에서 체력 30% 이하 진입 시 최대 체력의 총 15%를 5초에 걸쳐 회복, 대기시간 45초 |

특수 모듈의 `CoreValue`는 각각 회복 마나량과 총 회복 체력 비율이다.
발동 조건과 시간은 `/Game/ApocalypseSurvival/Modules/Abilities`의
`GA_Module_CombatCycle`, `GA_Module_EmergencyRepair`를 열고
**Class Defaults > Module > Recovery**에서 조정한다.

| 능력 | 속성 | 기본값 |
| --- | --- | --- |
| CombatCycle | RecoveryInterval | 1초 |
| EmergencyRepair | TriggerHealthRatio | 0.3 (30%) |
| EmergencyRepair | RecoveryDuration | 5초 |
| EmergencyRepair | RecoveryTickCount | 5회 |
| EmergencyRepair | Cooldown | 45초 |

회복 간격은 `RecoveryDuration / RecoveryTickCount`로 계산한다.
조건과 시간을 변경하면 `DT_Modules`의 설명 문구도 함께 수정한다.
긴급 복구 장치는 발동 시 최대 체력을 기준으로 1초마다 5회 회복한다.
체력이 계속 30% 이하인 동안은 재발동하지 않는다. 치명타, 쓰러짐, 사망,
게임 종료 후 회복하지 않으며, 능력 취소/해제 시 타이머와 이벤트를 정리한다.
리스폰 시 기존 모듈 초기화 흐름에 따라 다시 활성화되고 발동 대기시간이 초기화된다.

`StarterCommon` 옵션 풀: 공격력 0.5~1, 최대 체력/마나/스태미나 및 이동 속도 5~10.
가중치 생성 시 부가 옵션 0개/1개가 각각 50%이고 2개/3개는 생성되지 않는다.
이 개수 설정은 프로젝트의 공통 모듈 보상 생성 규칙에 적용된다.
설정 검증과 실제 생성은 같은 `ValidateOptionCountWeights`를 사용한다. 네 가중치의 개수·유한성·음수 여부·합계와 각 모듈 옵션 풀의 크기를 미리 검사한다.

## 보상 연결

새 정의가 플레이어의 소유 목록에 자동 지급되지는 않는다.
기존 퀘스트 보상 등의 모듈 ID에 위 ID를 지정할 수 있다.
직접 지급 로직은 `UASModuleSettings::GenerateInstanceFromConfiguredWeights`로 인스턴스를
생성한 다음 기존 `UASModuleCollectionSubsystem::GrantModuleInstance`로 저장한다.
로비에서는 소유 인스턴스 ID로 `EquipModule`을 호출한다.

## 에셋 재생성

에디터를 닫고 빌드한 뒤 다음 스크립트를 실행한다.

```powershell
& '<UE 경로>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' '<프로젝트 경로>/ApocalypseSurvival.uproject' -run=pythonscript '-script=<프로젝트 경로>/Tools/Modules/create_module_assets.py' -unattended -nop4 -NullRHI
```

스크립트는 카탈로그의 핵심 수치와 두 AbilitySet을 위 기본값으로 갱신한다.
두 AbilitySet은 편집 가능한 능력 Blueprint를 참조한다.
능력 Blueprint는 없을 때만 생성하므로 이미 조정한 Class Defaults는 유지한다.
에디터에서 수치를 조정한 뒤에는 의도적으로 초기화할 때만 재실행한다.

## 공통 처치 이벤트

일반/Mass 몬스터는 `ASCombatEvents::ReportEnemyKilled`로 처치 사실을 보고한다.
이 함수는 서버에서 처치자의 ASC에 `GameplayEvent.EnemyKilled` 이벤트를 전달한다.
새 처치 반응 능력은 `Core/Combat/ASCombatEvents.h`의 `ASCombatEvents::EnemyKilled`를 구독한다.
생존 여부, 게임 종료 여부, 쿨타임 등 효과별 조건은 해당 능력에서 판단한다.
