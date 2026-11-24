# 인간형 보스 연결

현재 단계 전환과 기본 공격 연결 상태·임시값·테스트 방법은 `PHASE_IMPLEMENTATION.md`를 참고합니다. 현재 보스는 `ABP_HumanoidGiant_Phases`와 한손/양손 B 자세를 사용합니다.

특수 패턴 10개와 가드·회피의 현재 동작 및 조정값은 `SPECIAL_IMPLEMENTATION.md`를 참고합니다.

## 외형

1. `/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/BP_HumanoidBoss`를 엽니다.
2. `Mesh`의 Skeletal Mesh Asset과 Anim Class를 사용할 인간형 외형·애니메이션 BP로 지정합니다.
3. Mesh 위치·회전과 Capsule 크기를 맞추고 Compile/Save합니다.

## 대검 위치

1. `BP_HumanoidBoss`의 `Greatsword` 컴포넌트를 선택합니다.
2. 위치·회전·크기를 조정해 손잡이를 오른손에 맞춥니다.
3. Compile/Save합니다.

## 기본 공격

1. 같은 폴더의 `GA_HumanoidBoss_BasicMelee` 또는 `GA_GiantGreatsword_Heavy`를 엽니다.
2. Class Defaults의 `Anim Montage`에 공격 몽타주를 지정합니다.
3. 지정한 몽타주의 타격 프레임에 `AS Skill Event` Notify를 배치하고 Event Tag를 `Event.Skill.Hit`로 설정합니다.
4. `DA_PatternSet_HumanoidBoss`를 엽니다.
5. `Pattern Entries`에서 수정할 공격의 `Runtime Config`를 펼치고 `Use Montage Hit Timing`을 켭니다. `Montage Play Rate`로 재생 속도를 조정합니다.
6. `Recovery Time`, `Hit Radius`, `Hit Angle Degrees`, `Base Damage`, `Attack Power Scale`을 설정합니다.
7. 같은 항목의 `Max Range`, `Cooldown`을 설정하고 저장합니다.

## 이름과 스탯

1. 같은 폴더의 `DA_HumanoidBoss`를 엽니다.
2. `Display Name`을 지정합니다.
3. `Initial Attributes`의 Max Health, Move Speed, Attack Power를 설정하고 저장합니다.

## 등장 날짜

1. 사용하는 `BP_GameMode`의 Class Defaults를 엽니다.
2. `Rule → Boss → Boss Days`에 인간형 보스가 등장할 날짜를 추가합니다.
3. `Boss Class Overrides`에 같은 날짜를 Key로 추가합니다.
4. Value에 `BP_HumanoidBoss`를 지정하고 Compile/Save합니다.
5. 해당 날짜의 밤에 등장 연출·보스 이름·체력바·공격을 확인합니다.

## 추가 패턴

현재·추가되는 모든 인간형 보스 공격에는 스파이더와 같은 공격 범위 예고를 적용합니다.

1. `DA_PatternSet_HumanoidBoss`의 `Pattern Entries`에 항목을 추가합니다.
2. 기존 항목과 겹치지 않는 Pattern Id와 `ASHumanoidBossPatternAbility` 기반 GA를 지정합니다.
3. 거리·Cooldown·Selection Weight를 설정합니다.
4. 체력 단계 제한은 `Min Owner Health Percent`, `Max Owner Health Percent`로 지정합니다.
5. 부모/자식 패턴 세트를 사용할 때는 같은 Pattern Id의 항목 전체가 교체되므로 Runtime Config까지 설정하고 저장합니다.

## 새 공격 코드 추가

1. `ASHumanoidBossPatternAbility`를 상속합니다.
2. `GetWindupTelegraph`에서 실제 피해 판정과 같은 위치·방향·형태·크기를 반환합니다.
3. `ExecuteTelegraphedPattern`에 실제 공격을 구현합니다.
4. 선딜은 0초보다 길게 설정합니다. 공통 기반에서 서버가 예고를 생성하고 타격·취소·사망 시 제거합니다.
5. 원형·부채꼴·사각형·고리 형태는 기존 `ASMonsterAttackIndicatorActor`를 사용합니다.


## 공용 코드와의 연결 (보스 종류 분기 없음)

공용 전투·AI 코드(`ASMonsterCombatComponent`, `ASMonsterAIController`, `ASCombatTargetSubsystem`, `ASMonsterCharacter`)는 보스 클래스나 컴포넌트를 직접 찾지 않는다. 보스별 차이는 다음 세 가지로만 전달한다.

- `PatternSet → Behavior` 플래그: 거리 제한 없는 타깃팅, 교전 후 추격 유지, 공격 중 이동을 Ability가 제어, 사거리를 중심 거리로 측정, 준비된 패턴만으로 접근 거리 계산, 이동속도 배율. 인간형은 `UASHumanoidBossPatternSet`, 거미는 `UASBossSpiderPatternSet` 생성자에서 기본값을 정한다.
- `IASMonsterPatternPolicy`: 패턴 허용·가중치·시작 알림·공격 후 대기 시간. `HumanoidPhases` 컴포넌트가 구현하고, 전투 컴포넌트가 한 번 찾아 저장한다.
- `ASCombatTargetSubsystem::OnPlayerDamageContact`: 플레이어 피해 접촉 알림(무적 여부 포함). 인간형 적중 로그는 이 이벤트를 구독한다. 키 큰 보스의 판정 높이 보정은 조회의 `bBroadphaseFromInstigatorFeet`로 지정한다.

새 보스는 위 플래그·인터페이스로 차이를 표현하고, 공용 파일에 보스 이름을 넣지 않는다.

## 에셋 위치

- 보스 Blueprint: Characters/Enemy/HumanoidBoss/BP_HumanoidBoss
- 몬스터 정의: Data/Enemy/Definitions/DA_HumanoidBoss
- 패턴 설정: Data/Enemy/PatternSets/DA_PatternSet_HumanoidBoss
- 공격 GA: GAS/Characters/Enemy/Abilities/HumanoidBoss
- StateTree: Characters/Enemy/StateTree/ST_Combat_HumanoidBoss
- 애니메이션: Characters/Enemy/HumanoidBoss/Animations. 특수 모션은 Specials, 도약 곡선은 Curves 하위에 둔다.
- Asset170 원본과 FAB의 Mechatitan 전용 리타겟 모션은 기존 위치를 유지한다.
- 이전 경로는 DefaultEngine.ini의 정확한 PackageRedirects로 새 위치에 연결한다. 과거 제작 도구·로컬 스크립트도 같은 에셋을 사용한다. 이동 목록은 asset_locations.json이다. organize_assets.py는 이번 이동용이며 재실행하지 않는다.

- 최적화된 FAB/Mechatitan 공유 파일 목록은 mechatitan_runtime_assets.json이다. 현재 153개 에셋이며, 데모·제작용 리그·미사용 복사 모션 및 원본 이미지/FBX는 포함하지 않는다.
