# 대검 거인 특수 패턴 구현

2026-11-18. 기존 단계 전환·기본 공격 7개에 특수 패턴 10개를 추가해 `DA_PatternSet_HumanoidBoss`에 총 17개를 등록했다. 모션은 사용자가 지정한 선택을 따른다.

## 연결된 특수 패턴

1. `Charge1H`, `Charge2H`: 13번 준비 후 돌진 → 적중했을 때만 06번 올려베기. 어깨 돌진은 이동 경로에서 타격하고 올려베기 적중 시 수직 속도 600으로 띄운다. 돌진 접촉과 올려베기는 별도 타격이다. 빗나가면 올려베기 모션도 재생하지 않는다.
2. `Approach1H`: 한손 01 → 03. 두 번 전진하며 각각 타격한다.
3. `Slam1H`: 한손 08. 한손 공격적 단계에서는 09로 바뀐다. 두 모션은 같은 피해·범위·총 길이·타격 대기 시간을 사용하며 재생률만 맞춘다.
4. `Spin1H`: 체력 70% 이하에 진입한 한손 단계에서만 선택한다. 04번 준비 후 전진하며 보스 주변 360도 범위를 타격한다.
5. `Kick2H`: 양손 12 → 05. 발차기 적중 시에만 찌르기로 넘어가고, 발차기로 선택된 대상에게 연계한다. 빗나가면 연계를 끝낸다.
6. `Combo2H`: 양손 01 → 02 → 03. 각 타격을 준비할 때 타깃 방향을 새로 정하고 전진한다.
7. `Slam2H`: 양손 08 → 09. 두 번의 내려찍기를 따로 판정한다.
8. `Guard2H`: 가드 시작 → 가드 이동 → 가드 파괴와 그로기 또는 가드 종료 후 추적 점프·착지 내려찍기.
9. `Dodge1H`: 한손 공격적 단계에서만 반응형으로 실행한다. `1H-B_Dodge_01`의 L/R/BL/BR 중 이동 가능한 방향을 고른다. 일반 무작위 공격 선택에는 참여하지 않는다.

공용 돌진 두 페이즈를 별도 패턴으로 세어 위 구성은 총 10개다.

## 초기 수치

조정 전 임시값이며 대부분 `DA_PatternSet_HumanoidBoss → Pattern Entries → Runtime Config`에서 변경한다.

- 공격 타격 대기: 기본적으로 원본 몽타주 길이를 0.8배 재생률로 환산한 총 길이의 45%. 시각적 타격 프레임은 검증 전이다. 특수 공격은 Step의 `Windup`, `Duration`을 조정한다.
- 공용 돌진: 이동 거리 800, 접촉 반경 160, 접촉 기본 피해 15, 올려베기 기본 피해 30, 쿨다운 8초. 올려베기에만 띄우기를 적용했다.
- 2회 접근: 각 이동 180, 각 기본 피해 20, 쿨다운 6초.
- 한손 내려찍기: 반경 600, 전방 100도, 기본 피해 40, 쿨다운 6초.
- 회전 전진: 이동 700, 반경 500, 360도, 기본 피해 35, 쿨다운 11초.
- 발차기·찌르기: 각각 기본 피해 15·35, 쿨다운 7초.
- 양손 3회 전진: 각 이동 160, 각 기본 피해 20, 쿨다운 10초.
- 양손 내려찍기: 각 반경 600, 전방 100도, 각 기본 피해 35, 쿨다운 10초.
- 모든 타격은 위 기본 피해에 보스 공격력을 1배 더한다.

## 가드 분기

- 제한시간 6초, 쿨다운 20초. 방향 제한 없이 피해 감소 0.6을 추가한다. 기존 피해 감소 효과를 덮어쓰지 않고 가드가 끝날 때 해당 효과만 제거한다. 공통 Health AttributeSet의 총 감소율 상한 0.9도 유지한다.
- 가드 파괴 기준: 가드 중 실제 체력 감소량을 누적해 최대 체력의 8% 이상. 회복은 누적치를 되돌리지 않는다.
- 가드 파괴: `Guard_Break_Stun` → `Stun_Loop` 2초 → `Stun_End_2H-B`. 점프 분기는 실행하지 않는다.
- 단일 실제 피해가 최대 체력의 2.5% 이상이면 `Guard_Hit_01`로 짧게 반응한다. 반응 재사용 대기 1초이며, 가드 파괴가 우선한다. 이 기준은 초기 구현에서 사용한 강한 공격의 정의다.
- 기본 가드 이동은 걷기. 이동 속도에 0.45배를 적용한다. 거리가 1000을 넘으면 0.75배 조깅으로 전환하고 750 이하에서 걷기로 복귀한다. 예를 들어 현재 2페이즈 기본 속도 300에서는 135·225다.
- 가드용 방향·속도 2D 블렌드스페이스 `BS_Giant_Guard`에 F/B/L/R/BL/BR 걷기·조깅과 가드 대기를 연결했다.
- 제한시간까지 가드가 유지되면 `2H_Guard_End` 후 `Plunge Begin` → `Loop` → `Landing`.
- 점프 시간 1.6초, 최대 수평 목표 거리 1200. 전반 60% 동안 플레이어를 추적하고 이후 위치를 고정한다. 플레이어 캡슐과 겹치지 않도록 가까운 착지점을 잡는다.
- 점프 높이는 저장된 `Specials/C_GiantJumpArc`의 Z 곡선으로 조정한다. 현재 최고 오프셋은 500이다. 임시 런타임 곡선 대신 패키지 에셋을 사용해 네트워크에서 같은 곡선을 참조하게 했다.
- 착지 반경 750, 기본 피해 60 + 공격력. 실제 착지 위치가 확정된 예고 위치에서 크게 벗어나면 공격을 취소한다. 순간이동으로 강제 착지하지 않는다.

## 반응 회피

- 초기 확률 20%, 재사용 대기 6초, 거리 260, 시간 0.45초.
- 확률은 `BP_HumanoidBoss → HumanoidPhases → Dodge Chance`, 나머지는 Dodge1H의 Runtime Config에서 변경한다.
- 공통 `UASSkillAbility::StartSkill`에서 서버가 확정한 피해 스킬만 알린다. 조준 미리보기·시전 취소 시점에는 알리지 않는다.
- 플레이어가 시전하며 `DamageEffectClass`가 있고, `bCanHitPlayers` 및 `bSnapToActorTarget`이 꺼진 경우에만 알린다. 일반 공격의 별도 Ability 경로에는 추가하지 않았다.
- 스킬의 Indicator Settings에서 원·부채꼴·직선 범위를 읽어 실제 위협 범위 안의 보스만 반응한다. Actor 스냅 타겟팅은 제외한다.
- 공격을 이미 실행 중이거나 전환·양손 단계이면 회피로 끊지 않는다. 방향별 이동 공간과 바닥을 검사하고 이동 가능한 뒤·옆 방향이 없으면 취소한다.
- 공통 Skill Ability를 통하지 않는 별도 스킬 구현은 이 알림 경로에 포함되지 않는다. 해당 스킬 담당자가 공통 알림을 연결해야 한다.

## 피해 예고 및 정리

- 각 타격의 준비 구간마다 공통 `ASMonsterAttackIndicatorActor`로 피해 범위와 방향을 표시한다.
- 이동 베기는 보스 위치를 따라 예고를 옮기고, 타격 시 실제 위치에서 같은 반경과 각도로 판정한다.
- 돌진·회전의 이동 타격은 프레임 사이 경로도 검사해 빠른 이동 중 대상을 통과해 놓치지 않게 했다. 이동 중에는 현재 피해 영역을 표시한다.
- 하나의 타격은 같은 플레이어에게 한 번만 피해를 준다. 다음 베기로 넘어갈 때 이력을 초기화한다.
- 가드·회피 자체에는 즉시 피해가 없으므로 가짜 공격 예고를 만들지 않는다. 가드 후 실제 점프 내려찍기는 위치 고정과 착지 공격에 예고를 표시한다.
- 이동은 서버 CharacterMovement의 RootMotionSource와 충돌을 사용한다. 정면 장애물과 경로 바닥을 검사하며, 이동이 막힌 일반 베기는 제자리 타격으로 이어갈 수 있다.
- 취소·사망·대상 소멸 시 타이머·이동 소스·예고·가드 효과·가드 자세를 정리한다.
- 이 보스에 한해 현재 단계에서 사용할 수 있고 쿨다운이 끝난 패턴의 접근 거리만 계산한다. 아직 쓸 수 없는 양손 가드 거리 때문에 한손 단계가 멀리서 멈추지 않게 했다.

## 파일 및 검증

- 공통 실행부: `ASHumanoidBossComboAbility`.
- 데이터: `FASHumanoidBossComboConfig`, `FASHumanoidBossComboStep`.
- 에셋: 보스 폴더의 `Specials/GA_*`, `Specials/AM_*`, `Specials/C_GiantJumpArc`, `BS_Giant_Guard`.
- Asset170 Manny 검토용 변환본: 총 184개. 원본 팩은 유지하고 실제 게임플레이용 복사본은 별도로 사용한다.
- 몽타주 생성 시 기본 슬롯이 중복되는 오류를 수정했고, 기존 생성 몽타주 37개에서 비어 있는 중복 슬롯만 제거했다.
- Editor Win64 Development 빌드와 인간형 보스 자동 검사 5개를 통과했다. `CombosGuardAndDodge`에서 발차기 적중/빗나감, 이동 공격 중복 타격, 가드 피해 감소·파괴·원래 방어 복구, 점프 취소, 회피 단계 제한·이동·무피해를 검사한다.
- 같은 검사에서 실제 World Tick과 CharacterMovement를 진행해 추적 점프와 착지 공격의 완료 및 피해도 확인했다.
- 로그: `Saved/Logs/HumanoidSpecialBuild.log`, `Saved/Logs/HumanoidSpecialTests.log`.
- 화면상 칼·발 접촉, 모션 간 연결, 전투 밸런스 및 두 클라이언트 실제 플레이는 확인 전이다. 모든 공격 모션의 타격 시점과 이동량은 플레이 검토 후 조정해야 한다.

`ASHumanoidBoss -SpecialPreset`은 최초 에셋 생성용이며 현재 생성된 프로젝트에 재실행하지 않는다. 이후 값은 기존 PatternSet·몽타주·블렌드스페이스에서 조정한다.

## 이동 및 돌진 수정

사용자의 추가 요구에 따라 일반 추격·가드·회피·이동 공격은 플레이어를 바라보도록 변경했다. 이동 경로와 몸이 바라보는 방향을 분리하며, 돌진의 이동 경로는 이동 시작 시 정한 방향을 유지한다.

- 한손·양손 일반 이동을 `BS_Giant_1H_B_Directional`, `BS_Giant_2H_B_Directional`의 방향·속도 2D 블렌드스페이스로 교체했다. 걷기는 F/B/L/R/BL/BR, 빠른 이동은 전방 Run과 나머지 방향 Jog 모션을 사용한다.
- 거인 전용 Phase Component에서 이동 방향 자동 회전을 끄고 타깃을 향한 몸 방향을 관리한다. 이동 중인 회피·공격도 플레이어 방향을 갱신한다. 제자리 단발 공격은 기존 타격 방향 고정을 유지한다.
- 거인이 패턴을 실행 중일 때 공통 AI가 반복해서 이동을 정지시키지 않게 했다. 패턴 활성화 직후 공통 정지 처리도 거인에서는 생략해 능력이 시작한 이동과 충돌하지 않게 했다. 다른 몬스터의 기존 처리는 유지했다.
- 돌진과 회피의 장애물 탐색은 캡슐을 조금 줄이고 위로 띄워 바닥 접촉을 벽으로 오인하지 않게 했다. 바닥 검사는 WorldStatic과 WorldDynamic 지형을 지원하며 Pawn은 제외한다.
- 두 돌진의 후속 올려베기에 이전 타격 적중 조건을 실제 PatternSet에도 적용했다.
- AI 컨트롤러를 붙여 실제 World Tick으로 두 돌진이 300cm 이상 전진하는지, 빗나감 시 후속 모션을 생략하는지, 적중 시 연계하는지 검증했다. 회피도 실제 100cm 이상 이동하면서 움직이는 플레이어를 바라보는지 검증했다.
- 최신 빌드와 자동 검사 5개 통과. 로그: `Saved/Logs/HumanoidMovementBuild.log`, `Saved/Logs/HumanoidMovementTests.log`.

현재 일반·가드 방향별 이동은 6방향 원본을 보간한다. 빠른 측면·후방 이동의 보폭과 발 미끄러짐은 실제 화면에서 조정할 수 있다. 두 클라이언트 플레이 검증은 아직 별도로 수행하지 않았다.


## 거미 돌진 실행부 재사용

한손·양손 어깨 돌진(`Charge1H`, `Charge2H`)은 `UASHumanoidBossChargeAbility`로 교체했다. 이 클래스는 `UASBossSpiderChargeAbility`를 상속하여 직선 이동, 지면 보정, 전용 ChargeBlocker 검사, 몸체 접촉 피해 및 중복 타격 방지, 넉백과 정리를 그대로 사용한다. 회전 전진 공격 `Spin1H`는 별도 패턴이다.

- `DA_BossSpider`가 참조하는 일반 Charge의 이동·충돌 설정을 복사한다. 이동 속도·거리 등 실제 값은 `DA_PatternSet_HumanoidBoss` 각 Charge의 `HumanoidBossChargeConfig`에서 확인한다. 사각형 예고 폭은 거인의 캡슐 크기와 HitPadding으로 계산한다.
- 기존 거인 피해량, 한손·양손 구분, 선택 가중치, 쿨다운 및 선택 거리 조건은 유지한다.
- 13번 모션을 준비 45%와 돌진 55%로 나눈 몽타주를 사용한다. 돌진 중 몸은 플레이어를 바라보지만 이동 경로는 시작할 때 정한 직선이다.
- 접촉한 플레이어가 있을 때만 06번 올려베기를 재생한다. 올려베기는 별도 부채꼴 예고 후 적중한 대상에게 피해와 띄우기를 시도하며, 대상이 범위를 벗어나면 맞지 않는다.
- 거미 원본에는 적중 알림·회복 시간·바라보기의 재정의 지점만 추가했다. 거미는 기존 동작과 회복 시간을 사용한다.
- 돌진 발먼지·정지 GameplayCue도 재정의 지점이다. 거인은 더 이상 거미 Cue(`GameplayCue.BossSpider.Charge.Move/Stop`)를 실행하지 않고, 각 Charge의 `HumanoidBossChargeConfig → Move Cue Tag`, `Stop Cue Tag`를 사용한다. 비어 있으면 재생하지 않는다(2026-11-20 기준 비어 있음). 거인 전용 Cue를 만들거나 기존 거미 Cue를 다시 쓰려면 이 두 값에 지정한다.
- 기존 생성 에셋을 교체하는 명시적 도구: `ASHumanoidBoss -SpiderChargePreset`. 이미 전환된 Charge는 건너뛴다.
- 빌드·에셋 저장·자동 검사 로그: `Saved/Logs/HumanoidSpiderChargeBuild.log`, `HumanoidSpiderChargeAuthor.log`, `HumanoidSpiderChargeTests.log`. 화면상 모션 연결 및 두 클라이언트 플레이는 별도 확인이 필요하다.


## 접촉 즉시 올려치기 전환

거인의 Charge1H/Charge2H는 거미의 직선 이동·지면 보정을 사용하되, 피해 판정은 거인 전용 몸체 접촉 검사로 변경했다. 거미 원본의 범위 피해와 끝까지 돌진하는 동작은 유지한다.

- 매 이동 구간을 거인의 실제 충돌 캡슐 크기로 Sweep하여 플레이어의 충돌 캡슐과 접촉하는지 확인한다. 주변 반경 피해 검색과 HitPadding 확장은 사용하지 않는다. 직선 예고 폭도 거인 몸체 너비를 사용한다.
- 접촉한 플레이어의 체력이 실제 감소하면 접촉 지점에서 돌진 타이머를 끝내고 즉시 올려치기 준비·부채꼴 예고를 시작한다. 원래 돌진 넉백은 생략하여 연계 대상을 멀리 밀어내지 않는다.
- 접촉하지 않거나 피해가 완전히 차단되면 올려치기로 전환하지 않고 남은 돌진을 진행한다. 올려치기 자체는 기존 별도 범위·타이밍과 띄우기를 유지한다.
- 검사: 한손·양손의 접촉 중단과 즉시 연계, 올려치기 중 이동 정지, 빗나감의 끝까지 이동, 몸체 옆 비접촉 플레이어 무피해, 무적으로 피해 차단 시 연계 없음, 취소 정리.
- 최신 로그: `Saved/Logs/HumanoidContactChargeBuild.log`, `Saved/Logs/HumanoidContactChargeTests.log`.


## 돌진 시전 거리와 벽 충돌

- 한손·양손 Charge의 선택 거리를 MinRange 600cm, MaxRange 1500cm로 변경했다. 공통 전투 컴포넌트의 기존 규칙에 따라 시전 거리는 양쪽 캡슐 표면 간격으로 판정한다.
- 실제 이동 길이는 시전 시점의 대상 중심까지의 수평 거리 + 300cm이다. TargetOvershootDistance=300이며 이전 900~1200cm 이동 길이 제한을 제거했다. 준비 중 대상이 움직여도 처음 잡은 직선 경로와 종료 지점은 바꾸지 않는다.
- 돌진 중 WorldStatic/WorldDynamic 중 Pawn을 막는 지형을 캡슐로 검사한다. 일반 벽이 경로를 막으면 접촉 위치에서 종료한다. 같은 이동 구간에 벽과 플레이어가 있으면 벽 뒤의 플레이어는 맞지 않는다.
- 플레이어에게 실제 피해가 발생하면 기존처럼 즉시 올려치기로 전환한다. 벽만 맞거나 빗나가면 올려치기 없이 끝낸다.
- 에셋 갱신 도구는 `ASHumanoidBoss -ChargeRange`. 최신 로그는 `Saved/Logs/HumanoidChargeRangeBuild.log`, `HumanoidChargeRangeAuthor.log`, `HumanoidChargeRangeTests.log`.


## 돌진 2배 속도·이동 전 접촉·모션 유지·공격 로그

- 두 Charge의 MoveSpeed=3600cm/s(36m/s), MovementStartDelay=0으로 저장했다. 시전 범위 600~1500cm와 대상 거리+300cm 이동 규칙은 유지한다.
- 돌진은 다음 위치로 옮기기 전에 이동 구간을 캡슐 Sweep한다. 접촉으로 피해를 주면 몸체를 플레이어와 겹치지 않는 접촉 지점까지만 옮기고 즉시 올려베기로 전환한다. Player 캡슐의 ObjectType이 Pawn 이외여도 접촉 판정하며, 플레이어를 일반 벽으로 분류하지 않는다.
- 거미에는 이동 단계 재정의 지점만 추가했다. 기본 구현은 기존처럼 이동하고 기존 피해 판정을 수행한다. 거인은 해당 이동 단계에서 접촉을 소유하며 기본 범위 피해를 호출하지 않는다.
- 준비 몽타주는 원본 13번의 처음 15%, 행동 몽타주는 15~55%를 사용한다. 두 몽타주의 자동 BlendOut을 끄고 행동 재생 시간에 이동 Tick 2회분을 더해 돌진 종료 전에 Idle로 돌아가지 않게 했다. 실제 모션 구간의 시각적 검토는 필요하다.
- `[HumanoidBossHit]`: 거인의 모든 공격에서 플레이어에게 피해 Effect를 적용할 때 서버 로그에 Pattern, Ability, Boss, Player, 실제 Damage, HP 전후를 남긴다. 공통 적용 지점이므로 근접·견제·각 연타·내려찍기·회전·착지·돌진·올려베기를 포함한다.
- `[HumanoidBossCharge]`: BodyContact(접촉했으나 무적 등으로 피해가 없으면 HP 동일), Contact -> Uppercut(실제 피해), UppercutStarted를 기록한다. BodyContact는 한 돌진에서 대상별 한 번만 남긴다.
- 적용 도구: `ASHumanoidBoss -ChargePlaybackFix`. 로그: `Saved/Logs/HumanoidChargePlaybackBuild.log`, `HumanoidChargePlaybackAuthor.log`, `HumanoidChargePlaybackTests.log`.


## 무적과 적중의 분리 (현재 기준)

테스트 맵의 `ASPlayerInvulnerabilityTestActor`는 플레이어 ASC에 `State.Invulnerable.Debug`를 부여한다. 새 플레이어 감지는 기본 0.25초 주기이며, EndPlay에서는 자신이 부여한 카운트만 제거한다. 부모 태그 `State.Invulnerable` 검사에 의해 공통 효과 적용 함수가 피해를 거절하고 Health AttributeSet에서도 음수 Health 변경을 차단한다. 이 액터는 플레이어 충돌을 끄지 않는다. 실제 게임 로그에도 `[PlayerInvulnerabilityTest] Granted`가 확인됐다.

이전 거인 구현에는 접촉 후 체력 감소를 검사하는 추가 조건이 있었다. 무적이면 이 조건이 실패하여 올려치기가 시작되지 않았다. 이전 적중 로그도 무적 검사 뒤에 있어서 출력되지 않았다. 거미 Charge에는 체력 감소를 직접 검사하는 조건은 없지만, 같은 공통 피해 적용 경로를 사용하므로 무적이면 피해와 적용 결과 기반의 후처리는 거절된다. 거미의 공격 모션이 정상이라는 것만으로 피해까지 들어갔다고 볼 수 없다.

- `[HumanoidBossHit] Hit=1 Pattern=... Ability=... Boss=... Player=... Invulnerable=0/1`로 변경했다. 피해량과 HP는 출력하지 않는다. 무적 검사보다 앞에서 출력하되 사망·다운 대상은 제외한다.
- 돌진은 살아 있는 플레이어 몸체에 닿으면 무적 여부나 체력 감소와 무관하게 멈추고 올려베기로 전환한다. 피해와 피격 반응을 무적에 강제로 적용하지는 않는다.
- 발차기 후 찌르기 등 적중 조건 콤보도 범위 판정을 통과한 접촉으로 연계를 판단한다. 이동 공격의 중복 적중 방지 역시 무적과 독립적으로 처리한다. 띄우기 등 실제 피격 후처리는 기존 피해 적용 결과를 따른다.
- 기존 문서의 "실제 피해가 있어야만 연계", "무적이면 연계 없음", 피해량/HP 로그 설명은 이전 동작이다.
- 최신 빌드·검사: `Saved/Logs/HumanoidInvulnerableHitBuild.log`, `HumanoidInvulnerableHitTests.log`. 디버그 무적 태그를 실제로 부여해 체력이 유지되면서 돌진 올려베기와 발차기 찌르기가 이어지는지 검사한다.


## 시전 방향 고정과 원형 올려치기 (현재 기준)

- 거인 공격은 시전 시작 시 플레이어를 향한 방향을 한 번 저장한다. 이후 돌진·기본공격·견제·연타·가드·회피 등 패턴 실행 중에는 플레이어를 따라 캡슐을 회전하지 않는다. 연타의 다음 단계에서도 같은 방향을 유지한다. 기존의 "모든 이동 중 플레이어 바라보기" 요구는 이 규칙으로 변경됐다.
- Phase Component는 패턴 실행 중 추적 회전을 갱신하지 않는다. Combo TickExecution에서도 매번 FaceTarget하던 처리를 제거했다. Charge는 시작 방향을 상수로 유지하고 접촉 후 올려치기에서도 방향을 새로 계산하지 않는다.
- 기본 단발 공격은 기존에 저장하던 공격 위치·방향을 유지한다. 제자리 연타도 각 단계 예고 위치를 저장하고 실제 타격에서 같은 위치를 사용한다. 전진 공격의 예고는 거인의 이동을 따라가지만 방향은 고정한다.
- 올려치기는 반경 200cm(2m)의 원형이다. 예고는 Circle, 실제 타격은 Radius로 일치시켰으며 접촉했던 한 명에 한정하지 않고 원 안의 살아 있는 플레이어들을 판정한다. 한손·양손 모두 동일하다.
- 기존 점프의 착지 위치 추적은 유지하며 캡슐 방향만 고정한다. 무적 판정과 적중 로그는 이전 절의 동작을 유지한다.
- 에셋 갱신 도구: `ASHumanoidBoss -UppercutCircle`. 최신 로그: `Saved/Logs/HumanoidFixedFacingBuild.log`, `HumanoidFixedFacingAuthor.log`, `HumanoidFixedFacingTests.log`.


## 차지 도약 내려찍기와 프레임 기반 한손 돌진 (현재 기준)

- 양 페이즈의 전방 180도 견제는 `UASHumanoidBossLeapAbility`의 차지 도약 내려찍기로 교체했다. 패턴 ID HeavyMelee/TwoHandSweep, 선택 거리·가중치·쿨다운은 기존 값을 유지한다. 한손은 지정된 `1H_Attack_Charge_Begin/Loop/03_Seq`, 양손은 대응 2H 버전을 사용한다. 원본은 유지하고 한손 애니메이션 3개를 Manny용으로 추가 변환했다.
- Begin(0.5초) → Loop → Attack Charge 03 순서다. 총 차징 시간은 Begin을 포함하며, 시전 시작 체력 비율 H에 대해 `2 + 3*(1-H)`초로 계산한다(2~5초 제한). 기준 반경 300cm에 `총 차징 시간/2`를 곱해 반경 300~750cm로 설정한다. HP 100%: 2초/3m, 50%: 3.5초/5.25m. 피해량 자체는 기존 견제 값을 유지한다.
- 착지 지점·방향·체력 비율·차징 시간·범위는 시전 시작 시 고정한다. 착지 원을 차징 중과 도약 중에 거미 방식의 지면 예고로 표시하고 같은 중심·반경으로 타격한다. 적중 로그와 무적 보호는 공통 처리한다. 시전 중 피해로 HP가 변해도 이번 시전 값은 바뀌지 않는다.
- 도약은 저장된 점프 곡선을 쓰며, Charge 03의 60% 지점에 착지·피해를 맞춘 임시 타이밍이다. 실제 화면의 발·칼 접촉을 보고 ImpactFraction을 조정할 수 있다. 공격 모션은 공중과 착지 구간에 한 번만 재생한다. 취소·사망 시 타이머·예고·RootMotion과 이동 모드를 정리한다.
- 한손 13번 돌진: 준비 때는 첫 프레임을 유지한다. 실제 이동 중에는 정확히 0~40프레임 구간을 이동 시간에 맞춰 재생한다. 빗나가거나 벽에 막히면 40프레임~끝 복귀 모션을 재생하고 종료한다. 살아 있는 플레이어와 접촉하면 즉시 끊고 6번 올려치기로 전환한다.
- 한손 6번 피해 시점은 원본 시퀀스의 `GetTimeAtFrame(25)`를 실제 몽타주 재생 속도로 보정한다. 양손 돌진의 기존 프레임 구간·적중 시점은 변경하지 않았다. 올려치기 반경 2m 원형과 시전 방향 고정 규칙은 유지한다.
- 에셋 도구: `ASHumanoidBoss -ChargedLeap`. 빌드·에셋 저장·검사 로그: `Saved/Logs/HumanoidChargedLeapBuild.log`, `HumanoidChargedLeapAuthor.log`, `HumanoidChargedLeapTests.log`. 추가 변환 로그는 `HumanoidChargedLeapRetarget.log`다.


## 1페이즈 도약 사거리·60% 포화·달리기 강화·보류 사항 적용 (현재 기준)

- 차지 도약 내려찍기는 1페이즈 전용이다. 기존 TwoHandSweep 항목은 비활성화하고 Phase 필터도 2페이즈에서 도약을 거절한다. 1페이즈 선택 거리는 몸체 표면 간격 300~1200cm다. 실제 점프 거리 제한도 1300cm로 늘려 원거리 선택 뒤 짧게만 점프하는 문제를 방지했다.
- 기준 차징 시간은 `2 + 3*Clamp((1-체력비율)/0.4,0,1)`초다. HP 100%는 2초/반경3m, 80%는 3.5초/5.25m, 60% 이하는 5초/7.5m다. 범위는 기준 차징 시간에 따라 계산하며 시전 시작 시 고정한다.
- 1페이즈 달리기 단계(HP 70% 이하, 50% 초과)는 기본 RunSpeed 300cm/s의 두 배인 600cm/s다. 2페이즈 기본 속도와 돌진·도약·회피·접근 공격의 기술 이동량/속도 설정은 유지한다.
- 같은 단계에서 모든 기술의 사용 전 준비시간에 0.8 배율을 적용한다. 기본공격, 각 연타 단계, 돌진, 후속 올려치기의 25프레임 준비, 차지 도약, 반응 회피의 준비를 포함한다. 쿨다운·공통 기술 간 대기·후딜레이·실제 공격 동작은 단축하지 않는다. 공격 몽타주는 준비 구간에서만 빨리 재생하고 타격 시 기존 재생속도로 되돌린다.
- 따라서 HP 60%에서 기준 차징5초/최대반경7.5m이며 달리기 단계 배율 적용 후 실제 차징은4초다. 준비시간 감소가 최대 반경을 줄이지 않는다.
- 보류했던 돌진 준비 모션을 한손/양손 Attack Charge Begin으로 변경했다. 실제 돌진 구간·빗나감 복귀·접촉 즉시 올려치기·25프레임 타격은 유지한다.
- 모든 공격 준비 시작 시 AI 이동과 잔여 속도를 정지한다. 접근 베기를 포함한 지상 기술 이동은 준비가 끝난 뒤 실행한다. 시전 방향 고정·범위 예고·무적 독립 적중 로그도 유지한다.
- 에셋 갱신 도구: `ASHumanoidBoss -PhaseOneTuning`. 로그: `Saved/Logs/HumanoidPhaseOneTuningBuild.log`, `HumanoidPhaseOneTuningAuthor.log`, `HumanoidPhaseOneTuningTests.log`.


## 기본공격 압박·직사각형 내려찍기·인게임 로그 (현재 기준)

- 한손 기본공격 3종과 양손 기본공격 2종의 Cooldown=0, 실제 타격 반경=500cm, RecoveryTime=0.3초로 저장했다. 공격 선택 거리는 기존 몸체 사이 300cm를 유지한다. 기본공격 종료 뒤에는 공통 숨 고르기 0.8초를 추가하지 않는다. 따라서 타격 후 0.3초가 지나면 다음 패턴을 요청할 수 있다.
- 서로 다른 기본공격 모션도 같은 기본공격 묶음으로 연속 횟수를 센다. 실제 기본공격 시전이 2회 이상 연속되면 Approach1H 가중치를 1에서3으로 높인다. 그 외 기술이 실제 시작되면 횟수를 초기화한다. 적용은 고정 3배이며 연속 횟수마다 무제한 증가하지 않는다. 선택기의 두 가중치 경로 모두 같은 배율을 사용하며 다른 보스는 영향받지 않는다.
- 접근 베기가 근접에서도 후보가 되도록 MinRange=0으로 조정했다. MaxRange=650cm와 기존 쿨타임은 유지한다. 가중치 상승은 해당 기술이 쿨타임·거리·페이즈 조건을 만족할 때만 선택 확률에 반영한다.
- Slam1H는 전방 길이500cm/폭300cm의 직사각형이다. HP70% 이하의 1페이즈 달리기 단계에서는 길이650cm/폭400cm, 총 피해(기본 피해+공격력)1.3배다. 예고 Rectangle과 실제 Box의 중심·방향·크기를 일치시켰다. 보스 중심에서 전방으로 길이의 절반만큼 옮긴 위치가 직사각형 중심이다. 시전 후 방향과 예고 위치는 고정한다.
- 이전 적중 로그는 서버의 Output Log와 `Saved/Logs/ApocalypseSurvival.log`에 기록됐다. 이제 사용 `[HumanoidBossUse]`와 적중 `[HumanoidBossHit]`을 Output Log와 인게임 화면에 함께 표시한다. 개발 빌드에서 사용은 청록색, 적중은 주황색으로3초 표시한다. 복제된 거인 Phase Component의 Multicast로 관련 클라이언트에도 전달한다. 화면 문구에는 기술/대상/무적 여부가 있고 피해량은 없다.
- 실제 시전 성공 때만 사용 로그를 남기고, 무적 검사 전에 적중 로그를 남긴다. 멀티플레이 화면 표시의 실제 시각적 확인은 별도 플레이가 필요하다.
- 에셋 도구: `ASHumanoidBoss -MeleePressure`. 빌드·에셋·검사 로그: `Saved/Logs/HumanoidMeleePressureBuild.log`, `HumanoidMeleePressureAuthor.log`, `HumanoidMeleePressureTests.log`. 자동검사7개 통과: 0.3초 재사용 가능, 기본공격0쿨타임/5m, 연속 시전 가중치/초기화, 직사각형 확대와 총 피해1.3배를 포함한다.


## 기본 근접공격 중심 거리 적용 (현재 기준)

이번 적용 범위는 기본 근접공격만이다. 한손3종/양손2종 모두 시전 거리를 보스 중심과 플레이어 중심의 수평 거리0~500cm로 판정하며, 실제 타격은 보스 중심 기준 반경650cm/전방100도다. 타격은 기존처럼 범위에 걸친 대상 캡슐을 포함한다. 쿨타임0, 타격 후0.3초, 연속 기본공격 후 접근 베기 가중치 규칙은 유지한다.

기본공격 시전 거리에서 양쪽 캡슐 반지름을 빼던 처리를 제거했다. 보스 캡슐을 키워도 이5m 경계는 바뀌지 않는다. 자율 추격의 MoveToActor는 캡슐 표면 기준 수용 거리를 사용하므로, 해당 기본공격 후보의 접근 거리에서 캡슐 반지름을 보정해5m 밖에서 멈추는 문제를 막았다. 다른 기술과 다른 몬스터는 기존 거리 판정을 유지한다.

도약50프레임/충전 시간 차감, 공격 후 회전 애니메이션, 내려찍기 추가 확대, 보스 크기2배, 다른 기술의 중심 기준 전환은 이 작업에 포함하지 않는다.

적용 도구: `ASHumanoidBoss -BasicCenterRange`. 로그: `Saved/Logs/HumanoidBasicCenterRangeBuild.log`, `HumanoidBasicCenterRangeAuthor.log`, `HumanoidBasicCenterRangeTests.log`.


## 나머지 보류 변경 적용 (현재 기준)

- 보스 메시를2배(2.2→4.4), 캡슐을 반지름70→140cm/반높이200→400cm로 확대했다. 메시 위치도-200→-400cm로 맞췄다. 무기는 메시 자식이므로 함께 확대된다. 기본 이동속도와 공격의 월드 거리 수치를 크기에 따라 다시 곱하지 않는다. 기존 AnimInstance는 메시 실제 스케일로 보행 속도를 보정한다.
- 거인의 모든 기술은 시전 거리를 보스 중심↔대상 중심의 수평 거리로 판정한다. 기존 숫자는 유지한다. 모든 Pattern의 MaxGuaranteedTargetSurfaceDistance 제한은 해제했다. 자율 추격 MoveToActor의 수용 거리는 기존 표면 기준이므로 해당 후보의 최대 거리에서 양쪽 캡슐 반지름을 빼서 접근을 맞춘다. 다른 몬스터는 표면 기준을 유지한다.
- 커진 보스 중심 높이 때문에 반경2m 같은 좁은 평면 공격이 플레이어 머리 위에서만 후보를 찾지 않도록, 거인 평면 공격의 Broadphase 위치를 보스 발 높이로 보정한다. 최종 반경·부채꼴·직사각형의2D 판정 원점/방향은 기존 보스 중심의XY를 사용한다.
- 도약은 원본 Charge03 시퀀스의50프레임 시간을 FlightDuration으로 저장했다. 재생속도1로 재생하고 도약 시작부터 이 시간이 지나면 착지·피해가 발생한다. 기존 비율 기반 ImpactFraction 설정은 제거했다. 실제 차징 준비시간은 `기존 체력별 차징시간×달리기 준비배율 - FlightDuration`이다. 원형 범위는 차감 전 기준 차징시간으로 계산해 유지한다. 실제 타격 중심은 착지한 보스 위치다.
- 전방 내려찍기 직사각형은 일반 길이10m/폭3.9m, 강화 길이13m/폭5.2m다. 강화 총 피해1.3배는 유지한다. 예고와 실제 Box를 함께 확대했다.
- 공격 종료 후 목표 방향으로 순간 이동하듯 회전하지 않고, 현재 각도에 따라0.15~0.5초 동안 회전하며 한손/양손 B 자세의 Turn-in-place L/R 몽타주를 재생한다. 회전 중 새 기술 선택과 이동을 잠시 막고, 이후 복구한다. 평상시 방향 갱신도 초당360도 제한으로 부드럽게 처리한다.
- 회전 애니메이션은 Manny 변환본의 별도 게임플레이용 클립을 사용한다. 이 복사본에서 root 트랙의 이동/회전을 고정해 수동 캡슐 회전과 중복 적용되지 않게 했다. 원본 팩과 검토용 변환본은 변경하지 않는다. 방향 전환 몽타주 재생은 Multicast로 클라이언트에도 전달한다.
- 도구: `ASHumanoidBoss -PendingChanges`. 로그: `Saved/Logs/HumanoidPendingBuild.log`, `HumanoidPendingAuthor.log`, `HumanoidPendingRetarget.log`, `HumanoidPendingTests.log`. 시각적인 회전 발동·착지 모션·네트워크 체감은 실제 플레이에서 확인한다.


보류 적용 검증: 보스 크기·전체 기술 중심 거리의 정확한 최대값/바깥 경계, 프레임50 도약 및 그 전 무피해, 준비시간 차감, 회전 중간 각도와 방향 전환 모션 설정, 커진 몸체의 돌진 접촉·빗나감·벽 정지, 원형 올려치기를 자동검사에 포함했다. 공격 시전 성공 시 타깃을 캐시하여 AI 타깃 캐시가 비어 있어도 회복 회전 대상을 유지한다. 마지막 타깃 캐시 보완까지 빌드와 7개 보스 자동검사를 모두 통과했다.


## 1페이즈 모션 프레임 정렬 (현재 기준)

- 기본1H01/02/03 타격은 각각 원본50/30/45프레임이다. 실제 게임용 몽타주의 Hit Notify를 원본 시퀀스 GetTimeAtFrame으로 배치한다. 기존 준비20% 단축은 준비 구간 재생속도로 반영하고 타격 후 원래 속도로 복귀한다. 기본공격 후딜0.3초는 유지한다.
- 접근 베기1H01→03은50/45프레임이다. 전방 내려찍기1H08은50프레임, 강화1H09는60프레임이다. 강화 모션은 별도 EnragedWindup/EnragedDuration을 사용해 다른 시퀀스 길이에 맞춘다.
- 돌진 후 올려치기1H06 타격을25→35프레임으로 변경했다. 접촉 즉시 연계, 원형2m, 무적 독립 적중은 유지한다.
- 회전 전진1H04는40/60프레임에 각각 한 번 타격한다. 기존 이동 중 연속 Sweep 피해는 해당 패턴에서 사용하지 않고, 각 시점에 현재 보스 중심의 원형 판정을 수행한다. 대상별 중복 집합은 두 번째 타격 때만 초기화하므로 같은 플레이어가 최대 두 번 맞을 수 있다. 두 타격 사이의 예고는 이동하는 보스를 따라간다. 취소·종료 시 두 번째 타격 타이머도 정리한다.
- 도약 Charge03은 원본0~50프레임을2배속으로 재생한다. FlightDuration은 원본50프레임 시간/2, 즉60fps에서25프레임 분량(약0.4167초)이다. 착지·피해 직후 몽타주를1배속으로 바꾸고50프레임~끝을 재생한다. 후반 회복시간은 전체 시퀀스 길이-원본50프레임 시간이다. 실제 충전시간에서도 바뀐 FlightDuration만큼 차감하여 기존 체력별 시전~타격 총시간은 유지한다.
- 양손2페이즈 모션의 타격 프레임은 이번 변경에 포함하지 않는다.
- 에셋 도구: `ASHumanoidBoss -FrameTiming`. 로그: `Saved/Logs/HumanoidFrameTimingBuild.log`, `HumanoidFrameTimingAuthor.log`, `HumanoidFrameTimingTests.log`.


프레임 정렬 최종 검증 완료: Editor Win64 Development 빌드와 보스 자동검사8개(FrameSchedule 포함)를 모두 통과했다. 도약 후1배속 검사는 몽타주 최종 BlendOut 이전의 실제 회복 재생 구간에서 확인하도록 보완했고, 해당 구간을 실제 검사했는지도 검증한다. 회전 공격은 각 타격당 한 번, 같은 대상에 두 번 피해가 적용되는지 확인했다. 최신 결과는 `Saved/Logs/HumanoidFrameTimingTests.log`다. 실제 화면상의 모션 자연스러움과 두 클라이언트 플레이는 별도 확인이 필요하다.


## 도약5m 초과~15m와 접근 베기 이동 종료 (현재 기준)

- 도약은 중심 거리500cm 초과,1500cm 이하에서 선택한다. 정확히500cm는 기본공격만 허용하고 도약은 거절하여 경계를 분리한다. 다른 기술의 최소거리 포함 규칙은 유지한다. 착지 거리 제한은1500cm로 맞춰 먼 거리 시전이 짧은 점프로 잘리지 않게 했다.
- 접근 베기 총 이동량은180+180=360cm다. 첫 준비시간에는 기존대로 멈추고, 첫 타격 후 첫 번째180cm를 이동한다. 두 번째 모션에서는45프레임 타격이 나올 때까지 두 번째180cm를 이동한다. 타격 순간 RootMotion을 정리하고 이후 복귀 모션 동안에는 이동을 다시 시작하지 않는다. 두 번째 준비 중 정지 규칙은 이번 요청에 따라 해당 이동 베기에 한해 예외 처리한다. 시전 방향 고정과 타격 프레임은 유지한다.
- 장애물/낭떠러지에 의한 이동 제한은 기존 안전 처리를 유지한다. 평평하고 막히지 않은 테스트에서는 두 번째 타격 시점의 총 이동360cm와 그 후 정지를 검사한다.
- 도구: `ASHumanoidBoss -LeapApproach`. 로그: `Saved/Logs/HumanoidLeapApproachBuild.log`, `HumanoidLeapApproachAuthor.log`, `HumanoidLeapApproachTests.log`.


도약/접근 변경 최종 검증: 빌드와 보스 자동검사8개를 모두 통과했다. 접근 베기의 모션 전환/타격 타이머보다 RootMotion이 한 이동 Tick 늦게 처리되어 거리가 짧아지는 것을 방지하도록 두 구간의 이동 시간을 보정했다. 평지 검사에서 두 번째 판정까지 총360cm 이동 및 남은 모션 중 제자리 정지를 확인했다. 도약500cm 제외/1500cm 포함 경계도 확인했다.


## 도약 반경1.4배·일반공격3종 구간 배속 (현재 기준)

- 1페이즈 도약의 기본 반경을300→420cm로 변경했다. HP별 차징 배율을 유지하므로 최대 반경은750→1050cm다. 시전 거리5m 초과~15m, 50프레임까지2배속/이후1배속, 실제 도약25프레임분 시간은 유지한다.
- 일반공격1H01/02/03은 원본 타격50/30/45프레임을 유지한다. 사용자가 제시한30프레임을21프레임분 시간에 재생하는 예시를 최종 기준으로 하여, 기본 MontagePlayRate=1과 WindupTimeScaleOverride=0.7을 저장했다. 달리기 단계0.8을 추가로 곱하지 않는다. 실제 타격 시간은35/21/31.5프레임분 시간(60fps에서 약0.5833/0.35/0.525초)이다.
- 타격 이후에는 남은 모션 구간 길이를 RecoveryTime=0.4초로 나눈 재생속도로 전환한다. 이0.4초 동안 패턴은 활성 상태를 유지하므로 다음 패턴은 시작할 수 없다. 남은 모션 재생을 끝내고 몽타주를 즉시 정리해 기본 Idle/Locomotion으로 복귀한다. 즉0.4초 내내 별도 Idle 애니메이션을 재생하는 것이 아니라, 요청 예시대로 남은 공격 모션을0.4초에 마친다.
- 기존 원본 프레임 타격/시전중 정지/방향 고정/시전5m·타격6.5m·쿨타임0은 유지한다. 양손2페이즈 기본공격과 다른 기술의 준비0.8 배율은 변경하지 않는다.
- 에셋 도구: `ASHumanoidBoss -BasicTempo`. 로그: `Saved/Logs/HumanoidBasicTempoBuild.log`, `HumanoidBasicTempoAuthor.log`, `HumanoidBasicTempoTests.log`. 새 BasicTempo 검사는3종을 일반/달리기 단계에서 각각 시전해 선딜0.7·잔여모션0.4초 배속·회복중 다음 패턴 차단·종료후 몽타주 정리를 확인한다.


일반공격 템포 최종 검증: Editor 빌드와 보스 자동검사9개를 모두 통과했다. BasicTempo는3종×일반/달리기 단계6회에서 준비1/0.7 재생속도, 실제 가속 타격시간, 남은 모션0.4초 맞춤 속도, 회복중 다음 패턴 차단,0.4초 후 몽타주 종료를 확인했다. 도약420~1050cm 반경 검증도 통과했다. 화면상 모션 연결의 자연스러움은 실제 플레이에서 확인한다.


## 낮은 도약·기준 차징2~3.5초·피해 반경6.5~15m (현재 기준)

- 1페이즈 차지 도약 상승 곡선을 최대100cm로 변경했다. 전용 `Specials/C_GiantChargedLeapArc`에0초/0cm, 정규화0.4/100cm,1/0cm를 저장했다. 2페이즈 가드 점프가 공유하던 기존 `C_GiantJumpArc`는500cm를 유지한다. 상승 높이는 도약 출발 위치 대비 추가 높이이며 보스 캡슐의 중심 높이 자체가 아니다.
- 기준 충전시간은 체력100%에서2초,80%에서2.75초,60% 이하에서3.5초다. 같은 체력 진행도에 대해 피해 반경을 독립적으로650~1500cm로 보간한다.80%는1075cm이며60% 이하에서1500cm로 고정한다. 차징 최대값을 줄여도 범위 최대값은15m로 유지된다.
- 실제 준비시간은 기존처럼 `기준시간×해당 단계 준비배율 - FlightDuration`이다.60%에서는3.5×0.8-약0.4167=약2.3833초다. 첫50프레임2배속/도약 약0.4167초, 착지 후1배속은 유지한다.
- 시전 거리5m 초과~15m 이하와 피해 반경은 별개다. 이번 변경은 착지 피해 반경이며, 점프할 수 있는 시전 거리·타격 프레임·다른 기본공격 템포는 유지한다.
- 저장 도구: `ASHumanoidBoss -LowLeap`. 로그: `Saved/Logs/HumanoidLowLeapBuild.log`, `HumanoidLowLeapAuthor.log`, `HumanoidLowLeapTests.log`. 검사에는HP별 시간/반경,1m 곡선과 실제 최고 상승량, 가드 점프 곡선 유지, 기존 타격·취소·기본공격 템포를 포함한다.


### 거리 표시와 보류 조정 적용 (2026-11-19)
- 로컬 플레이어 화면에 가장 가까운 살아 있는 휴머노이드 보스와의 캡슐 중심 거리를 표시한다. XY는 수평 거리(기술 시전 기준), 3D는 높이를 포함한 실제 거리이며 단위는 m이다. 0.1초마다 갱신하고, 보스/플레이어가 없으면 숨긴다. 입력 모드와 포커스는 변경하지 않는다. Shipping에는 표시하지 않는다.
- 키보드 0 또는 숫자패드 0을 누르면 현재 거리와 대상 이름을 Output Log에 기록하고, 화면에 100초간 별도로 남긴다. 출력 태그는 [BossDistance]이다.
- 한손 기본공격 3종은 선딜 배속을 유지하고, 타격 이후 남은 모션을 1초에 맞춰 재생한다. 이 1초 동안 다음 패턴을 막는다.
- 접근 베기 1타/2타 반경은 모두 중심 기준 650cm, 2타 각도는 200도다. 1타 타격 후 남은 모션과 2타 타격 전 모션을 각각 2배속 처리하므로 연계 구간은 절반 시간이 된다. 전진 총거리 360cm와 2타 타격 이후 정지는 유지한다.
- 도약은 원본 0~50프레임 구간을 35프레임분 시간(60fps 기준 약 0.5833초)에 재생한다. 배속은 50/35다. 명목 충전시간 2~3.5초, 실제 준비시간에서 비행시간 차감, 상승 100cm, 반경 650~1500cm는 유지한다.
- 에셋 설정 명령은 ASHumanoidBoss -DistanceTuning이다. 기존 프리셋을 다시 실행하지 않는다.

검증: HumanoidDistanceBuild.log 빌드 성공, HumanoidDistanceAuthor.log 에셋 저장 성공, HumanoidDistanceTests.log 자동검사 9개 통과. 실제 길이의 접근 베기에서 연계시간 절반과 이동거리 360cm, 2타 이후 정지를 확인했다. 거리 표시의 화면 배치와 실제 키 입력은 플레이 테스트가 필요하다.

### 휴머노이드 접근 정지 여유 (2026-11-19)
현재 사용 가능한 패턴의 최대 시전거리에서 100cm를 뺀 지점까지 접근한다. 예: 최대 15m 기술은 중심간 14m, 최대 5m 기본공격은 4m까지 접근한다. MoveToActor의 캡슐 반경 보정은 유지하며, 공격 시전거리와 피해 범위는 변경하지 않는다. 다른 몬스터에는 적용하지 않는다. 빌드 성공 및 자동검사 9개 통과. 50cm 일찍 이동 완료로 판정해도 5m/15m 기술 시전범위 안인 것을 검사했다. 실제 맵에서의 추적 재현 확인은 별도다. 로그: HumanoidApproachInsetBuild.log, HumanoidApproachInsetTests.log.


### 5일차 보스 및 미사용 모션 정리 (2026-11-19)
- ASGameMode 기본 BossClassOverrides와 실제 BP_GameMode 저장값에 5일차 BP_HumanoidBoss를 지정했다. 3일차는 기존 BP_BossMonster를 유지한다.
- 미사용 Asset170 모션과 데모 609개를 Content/FAB/HumanoidBossUnused로 이동했다. 사용 중인 연결과 제작·검사 모션은 유지했다. 자세한 배치 기록은 EXTERNAL_ASSETS.md를 참고한다.
- 이전 경로 redirector는 참조를 새 경로로 저장하고 잔여 참조가 없는지 검사한 뒤 제거했다.

최종 검증: Editor 빌드 성공, HumanoidDayFiveTests.log 보스 자동검사 9개 통과. 저장된 BP_GameMode의 BossDays에 5일차가 포함되고 해당 날짜에 휴머노이드 보스가 선택되는 것을 확인했다. HumanoidArchiveVerify.log에서 FAB 외부 파일이 이번 미사용 보관 폴더를 참조하는 경우 0개. 실제 보관 수는 모션 595개와 관련 파일 14개, 총 609개이며 복구한 제작·검사용 기본공격 02는 원래 경로에 유지한다.


### 사용하지 않는 초기 구현 에셋 추가 정리 (2026-11-19)
- 실제 보스 참조, 제작 입력 및 자동검사에 필요한 파일을 제외한 초기 구현 에셋 20개를 `Content/FAB/HumanoidBossUnused/LegacyImplementation/`로 이동했다. Git 업로드 대상 신규 에셋은 234개에서 214개로 줄었다.
- 초기 GA_HumanoidBoss_BasicMelee와 연결 몽타주, 제작용 원본 시퀀스·리타깃 입력·테스트 맵은 유지했다. 이전 프리셋을 다시 생성하는 명령은 해당 출력 에셋을 새로 만들 수 있다.
- 이동 목록:
  - ABP_HumanoidGiant
  - AM_Giant_1H_Attack_14
  - AM_Giant_1H_Attack_14_Clip0
  - AM_Giant_2H_Attack_03
  - AM_Giant_2H_Attack_03_Clip0
  - BS_Giant_1H_B
  - BS_Giant_2H_B
  - GA_GiantGreatsword_Heavy
  - GA_Giant_1H_Attack_14
  - GA_Giant_2H_Attack_03
  - Specials/AM_1H_Attack_13_Seq
  - Specials/AM_1H_Attack_13_Seq_Clip0
  - Specials/AM_2H_Attack_13_Seq
  - Specials/AM_Charge1H_Hold
  - Specials/AM_Charge1H_Hold_Clip0
  - Specials/AM_SpiderCharge_1H_Action
  - Specials/AM_SpiderCharge_1H_Windup
  - Specials/AM_SpiderCharge_2H_Windup
  - Specials/GA_Charge1H
  - Specials/GA_Charge2H
- 로컬 이동 이력과 백업: Saved/HumanoidLegacyMoved.json, Saved/HumanoidLegacyBackup/.
- 검증: HumanoidLegacyVerify.log에서 업로드 대상의 보관 폴더 참조 0개, HumanoidLegacyTests.log에서 자동검사 9개 통과. Git ignore 적용 및 이전 위치에서 20개 제외된 것을 확인했다.


### Mechatitan 외형 (2026-11-19)
- BP_HumanoidBoss의 임시 Manny 외형을 FAB/Mechatitan/Character/SK_Mechatitan으로 교체했다. 호환되는 Manny 애니메이션 Skeleton을 사용하며, 기존 페이즈 애니메이션·무기·크기·충돌·판정은 유지한다.
- 제작 명령은 ASHumanoidBoss -Mechatitan이다. 구매 에셋의 원래 패키지 경로를 현재 FAB 경로로 정리해 메시, 스켈레톤, 재질과 텍스처를 저장한다. 소스 프로젝트를 수정하지 않는다.
- 기존 GiantPresetAndTiming 검사에 새 메시 경로, 애니메이션 Skeleton 일치, 재질 로드 검사를 추가했다. 외형 파일은 Git에서 제외되므로 팀원도 해당 FAB 폴더를 설치해야 한다.
- 검증: MechatitanBuild.log 빌드 성공, MechatitanApply.log 에셋 적용 성공, MechatitanTests.log 자동검사 9개 통과. 임시 경로 리다이렉트 없이 새 프로세스에서 메시·재질과 Skeleton 연결을 확인했다. 화면상 외형·모션 품질은 플레이 확인이 필요하다.


### 톱날 대검 교체 (2026-11-19)
- Mechatitan/Weapons/SawSword/SM_BossSawSword를 보스 Greatsword 컴포넌트에 연결했다. 2K PBR 4장을 M_SawSword의 색상, 노멀, 거칠기, 금속성 입력에 연결했다. 노멀/마스크 텍스처는 sRGB를 끄고 용도에 맞는 압축을 사용한다.
- 무기 소켓과 기존 길이를 유지하며, 긴 축 방향과 FBX 손잡이 피벗 차이를 보정했다. 충돌은 NoCollision으로 유지했다. 공격 모션/범위는 변경하지 않았다.
- 제작 명령: ASHumanoidBoss -SawSword. GiantPresetAndTiming 검사에서 새 무기 경로, 손잡이 기준점의 소켓 일치, 길이 유지와 재질 연결을 확인한다.
- 검증: SawSwordBuild.log 빌드 성공, SawSwordApply.log 장착 및 손잡이 기준점 일치 확인, SawSwordTests.log 보스 자동검사 9개 통과. 실제 손 모양과 재질 표현의 화면상 품질은 플레이에서 확인한다.


### 톱날 대검 손바닥 기준 보정 (2026-11-19)
- 기존 Socket_Weapon_LongSword는 hand_r 기준 (-29.418469, 4, 28.836672)cm의 다른 무기용 오프셋을 포함한다. 보스 4.4배 크기에서는 HandGrip_R와 약 1.6m 차이가 나므로, 그 소켓에 손잡이만 맞추면 손에서 떨어진다.
- Greatsword 부착 소켓을 HandGrip_R로 변경했다. 공유 Skeleton의 소켓, 플레이어 무기 설정은 변경하지 않았다. 무기 길이, 메시 기준 손잡이 (7, 0, 15)cm, 재질 및 공격 판정은 유지한다.
- 검사를 보완했다. 상대 좌표만 확인하지 않고 실제 부착 소켓 이름과 월드 공간의 손잡이/손바닥 일치를 확인한다. 기본공격 3종의 일반/달리기 상태에서 타격 시점에도 손잡이가 손바닥 위치를 따라가는지 확인한다.
- 검증: SawSwordPalmBuild.log 빌드 성공, SawSwordPalmApply.log HandGrip_R 적용 확인, SawSwordPalmTests.log 자동검사 9개 통과. 일반공격 3종과 일반/달리기 단계 6회에서 타격 순간 손바닥과 손잡이의 월드 위치 일치를 검사했다.


### Mechatitan 전용 Skeleton 및 손가락 리타겟 (2026-11-19, 최종 적용)
- Mechatitan은 Manny와 뼈 이름·계층이 호환되지만, 오른손 엄지의 기준 회전은 최대 약 87.5도 차이가 나고 손가락 길이도 다르다. 공유 Skeleton 직접 재생을 원래 SKEL_Mechatitan 및 전용 애니메이션으로 교체했다.
- 순서: ASHumanoidBoss -MechatitanSkeleton → Python prepare_mechatitan_retarget.py → ASHumanoidBoss -MechatitanRetarget. 첫 단계는 원래 Skeleton과 손바닥 소켓을 준비하고, Python은 별도 복사본을 생성하며, 마지막 단계는 보스 Blueprint·패턴·GA의 참조만 바꾼다.
- 최종 에셋은 FAB/Mechatitan/BossRetarget/Final에 위치한다. 기존 공유 Skeleton과 Manny 원본 애니메이션을 수정하지 않는다. 복사 모션 168개와 전용 AnimBP 1개를 연결했으며, Source PlayLength·RootMotion/RootLock 설정을 보존한다.
- AnimBP는 기존 보스의 Native AnimInstance 부모와 이동·페이즈·가드 그래프를 복사하고, TargetSkeleton 및 모션 참조를 전용 에셋으로 바꿔 컴파일했다. 한손·양손 패턴, 타격 노티파이, 도약·돌진 타이밍은 유지한다.
- MechatitanFingers 검사 추가: 원래 Skeleton 사용 여부, 스킨 메시와 Skeleton의 손가락 기준 회전 일치, 한손 대기·한손 공격·양손 대기에서 양손 손가락 30개 이상의 유한 변환과 실제 길이 보존을 검사한다.
- MechatitanRetargetBuild.log 빌드 성공, MechatitanRetargetApply.log 169개 매핑과 관련 에셋 8개 연결 확인, MechatitanRetargetTests.log 전체 보스 자동검사 10개 통과. MechatitanRetargetVerify.log에서 중간 생성본 참조 없음 확인.
- 화면상 손가락 모양과 대검 파지 품질은 실제 플레이에서 최종 확인한다. FAB 폴더 전체는 별도 공유해야 한다.


### 실행·Blueprint의 손가락을 원본 기준 자세로 복원 (2026-11-19)
- 스켈레톤 편집창에서는 정상이나 Blueprint/실행 중 손가락이 꺾인다는 확인에 따라, 최종 리타겟 AnimSequence 118개의 thumb/index/middle/ring/pinky 계열(손등 관절 포함) 키를 Mechatitan 메시의 원본 로컬 기준 자세로 복원했다.
- 원본 메시와 Skeleton의 기준 자세, 손목·팔·몸통·다리 키는 변경하지 않았다. 손가락의 쥐고 펴는 애니메이션은 현재 기준 자세로 고정된다. 무기 소켓과 무기 보정값은 유지한다.
- 명령: ASHumanoidBoss -MechatitanFingerRest. 전용 FAB 복사본만 수정한다. 다시 리타겟해 새 파일을 생성한다면 해당 명령도 다시 실행해야 한다.
- 각 모션 처리 전후에 손가락 외 모든 뼈의 0초/중간 시점 변환과 재생 길이가 유지되는지 검사했다. 적용 로그 MechatitanFingerRestApply.log: Clips=118, NonFingerMotionPreserved=1.
- MechatitanFingers 검사에 실행 모션의 손가락 회전이 원본 메시 기준 회전과 일치하는지 확인하는 검사를 추가했다.
- 적용 전 전용 모션 백업: Saved/MechatitanFingerPoseBackup/.
- 검증: MechatitanFingerRestBuild.log 빌드 성공, MechatitanFingerRestTests.log 자동검사 10개 통과. 별도 조정된 Greatsword 위치·회전은 보존했으며, 무기 검사는 고정된 초기 위치값 대신 현재 설정된 상대 오프셋을 포함해 손 소켓을 추종하는지 확인한다. 손가락의 화면상 모양은 에디터를 다시 열어 확인한다.


### 손가락 고정 취소 및 모션별 기본 동작 복구 (2026-11-19, 현재 기준)
- 손이 정상적으로 쥐어지는 기본 모션을 사용하기 위해, 열린 기준 자세로 고정했던 손가락 키를 고정 전 MechatitanFingerPoseBackup의 모션별 키로 복구했다. 전용 시퀀스 118개에 적용했다.
- 전체 파일을 과거 버전으로 덮어쓰지 않고 손가락 트랙만 복원했다. 손가락 외 뼈의 0초/중간 시점 변환과 재생 시간이 유지되는지, 복원된 손가락 변환이 백업과 일치하는지 검사했다. 사용자가 저장한 보스 Blueprint·칼 위치는 파일 해시가 유지되는 것을 확인했다.
- 기존 MechatitanFingerRest 명령은 제거했다. 백업 기반 복구 명령은 ASHumanoidBoss -MechatitanFingerAnimation이며, Saved/MechatitanFingerPoseBackup이 필요하다.
- MechatitanFingers 검사는 손가락을 모두 열린 기준 자세로 고정하는 변경이 다시 들어오지 않는지 검사한다. 원래 Mechatitan Skeleton과 전용 리타겟 연결은 유지한다.
- 적용 전 사본: Saved/MechatitanBeforeFingerAnimationRestore. 적용 로그: MechatitanFingerAnimationApply.log, Clips=118, NonFingerMotionPreserved=1.
- 검증: MechatitanFingerAnimationBuild.log 빌드 성공, MechatitanFingerAnimationTests.log 전체 자동검사 10개 통과. 손가락이 열린 기준 자세로 고정되지 않는 것을 확인했다. 수동으로 조정된 칼 크기는 보존하며 검사도 해당 조정을 허용한다. 테스트용 월드는 구성요소의 EndPlay를 먼저 실행한 뒤 해제하도록 정리해 프로필 종료 시 GC 오류를 방지했다. 게임 런타임의 프로필 코드는 변경하지 않았다.


### 일반공격 속도·추적·돌진 확정 연계 조정 (2026-11-19)
- 한손 일반공격 1/2/3은 몽타주 타격 Notify를 유지하고 재생 배율만 조정하여 Approach1H 1타의 준비시간에 맞춘다. 체력 70% 초과는 약 1.0417초, 50% 초과~70% 이하는 약 0.8333초이며 타격 이후 모션은 기존 1초에 맞춘다. 양손 기본공격의 속도는 변경하지 않는다.
- Approach1H 2타 WindupTimeScale을 0.5에서 1로 복원한다. 원본 45프레임 타격 위치와 단계별 준비시간 배율을 유지한다. 1타 후딜의 0.5배 시간, 총 전진거리 360cm 및 2타 타격 이후 정지는 유지한다.
- 한손·양손 기본공격 5종과 접근 베기 1타의 반경을 접근 베기 2타와 같은 650cm로 맞춘다. 기존에도 동일한 값이었으며 공격 각도와 시전 거리는 유지한다.
- 기본 이동속도는 180→360cm/s, 달리기는 변경된 기본속도의 1.8배인 648cm/s다. 기존 달리기 단계에서 RunSpeed에 다시 2를 곱하던 처리를 제거한다. 기술 자체의 돌진·도약·전진 속도는 변경하지 않는다.
- 거인 보스는 유효한 플레이어와 교전한 뒤 낮에도 거리·홈 귀환 조건으로 추적을 해제하지 않는다. 대상 사망·다운 이후에도 기존 야간 지속 추적 경로를 통해 다른 유효한 플레이어를 찾는다. 다른 몬스터의 추적 규칙은 유지한다.
- 돌진 후 베어올리기는 ContactTarget을 직접 타격하며 거리를 재판정하지 않는다. 타격 시 대상이 유효하고 사망·다운 상태가 아니어야 하며 기존 무적 처리는 유지한다. 다른 플레이어에게 범위 피해는 주지 않는다. 기존 예고 표시와 타격 로그는 유지한다.
- 에셋 적용 명령: ASHumanoidBoss -CombatTuning. 적용 전 BP와 패턴 데이터 사본은 Saved/HumanoidCombatTuningBackup에 보관한다.
- 검증: Development Editor 빌드 및 에셋 저장 성공. 기존 자동검사 9개 통과 후 BasicTempo 재검사도 통과하여 전체 10개를 확인했다. 기본공격 3종의 두 단계별 실제 타격·후딜 시간, 접근 베기 연계 간격, 원거리 대상 유지·추적 요청, 범위 밖으로 이동한 돌진 적중 대상의 베어올리기 및 주변 플레이어 제외를 검사했다. 실제 NavMesh 추격 화면과 멀티플레이 실행은 별도 플레이 확인이 필요하다.
- 로그: Saved/Logs/HumanoidCombatTuningBuild.log, HumanoidCombatTuningApply.log, HumanoidCombatTuningTests.log, HumanoidCombatTuningRetest.log.


### 가드 추적 방향 및 시전 거리 변경 (2026-11-19)
- 가드 추격 상태에서는 타깃의 현재 위치를 향해 최대 360도/초로 회전한다. 가드 시작 모션·피격 움찔 중 대기는 유지한다. 가드 해제 이후와 다른 공격 실행 중에는 기존 방향 고정을 유지한다.
- 한손 기본공격 3종 및 양손 기본공격 2종의 시전 거리는 보스·플레이어 중심의 수평 거리 0~600cm다. 타격 반경은 아직 650cm이며 800cm 변경은 보류 상태다.
- 양 페이즈 돌진 시전 거리는 600~2500cm다. 기존 대상 거리+300cm 이동 규칙을 유지하도록 MaxTravelDistance도 2800cm로 확장했다. 몸체 접촉·벽 정지·적중 대상 베어올리기와 돌진 속도는 유지한다.
- 1페이즈 차지 도약 시전 거리는 800~1500cm이며 양 끝 경계를 포함한다. 피해 반경 650~1500cm와 차징·도약 시간은 유지한다. 비활성 양손 도약은 변경하지 않는다.
- 적용 명령: ASHumanoidBoss -CastRanges. 패턴 데이터 적용 전 사본: Saved/HumanoidGuardRangesBackup.
- 검증: Development Editor 빌드 성공. 전체 검사 중 9개 통과 후, 테스트 전용 20m 제한을 새 최대거리에 맞춰 수정하여 SpiderChargeReuse 재검사도 통과했다. 가드 회전·가드 해제 후 방향 고정, 8m/15m 도약 경계, 25m 돌진 및 28m 실제 이동을 확인했다. 실게임 화면과 멀티플레이는 별도 확인이 필요하다.
- 로그: HumanoidGuardRangesBuild.log, HumanoidGuardRangesApply.log, HumanoidGuardRangesTests.log, HumanoidGuardRangesRetest.log.
- 거미 보스 기준 피해량 조정 및 기본공격·접근 베기 타격 반경 8m 변경은 이번 요청에 포함하지 않았으며 보류 상태로 유지한다.


### 거미 보스 양식에 맞춘 에셋 폴더 정리 (2026-11-19)
- 거인 에셋 121개를 이동했다. 정의 DA 1개는 Data/Enemy/Definitions, 패턴 DA 1개는 Data/Enemy/PatternSets, GA 18개는 GAS/Characters/Enemy/Abilities/HumanoidBoss, StateTree 1개는 Characters/Enemy/StateTree에 둔다.
- 모션·AnimBP·BlendSpace·곡선 100개는 Characters/Enemy/HumanoidBoss/Animations에 둔다. 특수 모션은 Specials, 곡선은 Curves 하위에 분리했다. BP_HumanoidBoss, Asset170 원본, FAB 리타겟 폴더는 유지했다.
- 언리얼 AssetTools로 이동하고 참조 에셋을 재저장했다. 이전 경로 호환은 DefaultEngine.ini의 정확한 PackageRedirects 121개로 유지한다. 신규 DA/StateTree의 제작 도구 직접 로드 경로와 자동검사 경로도 갱신했다.
- 이동 목록: Tools/HumanoidBoss/asset_locations.json. 실행 기록: Saved/HumanoidFolderMoveReport.json. 적용 전 에셋과 참조 에셋 사본은 Saved/HumanoidFolderMoveBackup에 보관한다.
- Development Editor 빌드 성공, 121개 모두 새 위치와 이전 호환 경로가 같은 에셋을 로드함을 확인했다. 자동검사 9개 통과 후 FrameSchedule 경로 갱신 재검사도 통과했다. 로그는 HumanoidFolderMoveBuild.log, HumanoidFolderMoveVerify.log, HumanoidFolderMoveTests.log, HumanoidFolderMoveRetest.log다.
- FAB 내부 리타겟 에셋도 필요한 참조를 재저장했으므로 팀원에게는 최신 FAB/Mechatitan을 별도로 공유한다. 전투 수치는 변경하지 않았다.
