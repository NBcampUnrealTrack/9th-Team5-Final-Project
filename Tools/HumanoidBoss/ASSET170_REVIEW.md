# Asset170 검토

최신 연결 상태: `SPECIAL_IMPLEMENTATION.md` 참고. 현재 Manny 변환본은 184개이며 단계 전환·기본 공격·특수 패턴을 연결했다. 아래는 최초 분석 및 준비 당시 기록이다.

확인일: 2026-11-18. 프로젝트에 배치된 파일을 UE 5.8의 읽기 전용 Python 작업으로 로드해 조사했다. 연결 및 에셋 저장은 실행하지 않았다.

## 실제 포함 내용

- AnimSequence 420개, BlendSpace 56개(1D 42개, 일반 14개).
- AnimBlueprint 1개, 일반 Blueprint 3개, 데모 마네킹 SkeletalMesh 1개, Skeleton 1개, PhysicsAsset 1개, StaticMesh 2개 및 재질·텍스처·데모 맵.
- 애니메이션·블렌드스페이스를 포함한 대상 `.uasset` 507개가 모두 로드됐다. 별도 `.umap`은 이번 검사에서 로드하지 않았다.
- 모든 AnimSequence는 패키지 내부 `Demo/Mannequin/Character/Mesh/UE4_Mannequin_Skeleton`을 참조한다. 이 로컬 사본에는 UE5 Manny용 별도 Skeleton 또는 IK 리타게터가 없다.
- 애니메이션 Rate Scale은 420개 모두 1.0이다. Enable Root Motion은 151개에서 켜져 있고 269개에서 꺼져 있다. 이 설정만으로 실제 이동 거리나 이동 방향을 확정하지 않는다.

## 동작 분류

아래 이름은 실제 폴더와 에셋 이름에서 확인했다. A/B의 시각적 자세 차이와 각 공격의 베기 방향은 재생 화면을 보고 선택해야 한다.

- `1H-A`, `1H-B`, `2H-A`, `2H-B`: 한손/양손 자세별 대기, 걷기, 조깅, 달리기, 정지, 회피, 구르기, 방향 전환과 자세 전환.
- `1H_Attack`: 16개. `2H_Attack`: 18개.
- `1H_Attack_Charge`, `2H_Attack_Charge`: 각각 6개. Begin, Loop, End 및 번호별 동작 3개.
- `AirAttack`: 12개. 한손/양손 공중 공격 각각 2세트의 Begin, Loop, Landing.
- `PlungeAttack`: 6개. 한손/양손 각각 Begin, Loop, Landing.
- `Power`: 한손 3개, 양손 6개. 정확한 용도는 재생 확인 필요.
- `1H_Execution`, `2H_Execution`: 각각 4개. A/B 파일의 역할과 두 캐릭터 동기화 필요 여부는 추가 확인 필요.
- `1H_Hurt`, `2H_Hurt`: 각각 11개. 그 외 공중 피격·다운·기상, 방어·가드 브레이크·스턴 동작 포함.
- `Hurt_Die`: 사망 3개. 장비 꺼내기, 무릎 꿇기, 물건 줍기, 포션 사용 동작도 포함.

## 거인 대검 보스에 먼저 볼 후보

기준 폴더: `/Game/EssentialGreatSwordAnimationPack/Animation/Sequence/`.

1. 기본 자세: `Idle/2H-A_Idle_Seq`, `Idle/2H-B_Idle_Seq`.
2. 이동: `2H-A_Walk`, `2H-B_Walk`, `2H-A_Jog`, `2H-B_Jog`, `Run/2H-A_Run_Seq`, `Run/2H-B_Run_Seq`.
3. 일반 공격: `2H_Attack/2H_Attack_01_Seq`부터 `2H_Attack_18_Seq`까지. 길이는 약 1.667~3.333초. 01~16은 Root Motion 활성, 17~18은 비활성.
4. 차지 공격: `2H_Attack_Charge_Begin_Seq` 0.5초, `Loop` 1.5초, `End` 1초. 번호별 01은 3초, 02는 약 2.667초, 03은 3초. 이것들이 어떤 순서로 연결되는지는 데모 및 재생 확인 필요.
5. 점프 후 내려찍기 후보: `PlungeAttack/2H_Attack_Plunge_01_Begin_Seq` 0.4초, `Loop` 약 0.833초, `Landing` 2초. 이름 기준 후보이며 실제 타격 프레임과 이동은 미확인.
6. 경직: `2H_Hurt`, `Guard_Hit-Stun`, `Hurt_Air-Downed`.
7. 사망: `Hurt_Die/2H-B_Die_01_Seq`, `Hurt_Die/Die_02_Seq`, 각각 2초.

## 적용 전에 해결할 사항

- 현재 보스와 같은 스켈레톤이라고 간주하면 안 된다. UE4 소스 스켈레톤에서 실제 보스 메시의 스켈레톤으로 리타게팅한 결과를 확인해야 한다.
- 대검을 양손으로 잡는 위치, 손목과 어깨 변형, 거대화 후 보폭을 재생 화면에서 확인한다.
- Root Motion 사용 여부는 현재 보스의 이동·피해 판정 방식과 함께 결정한다. 원본 애니메이션을 재생하는 것만으로 공격 이동이나 피해 판정이 연결되지는 않는다.
- 기존 기본/강공격 몽타주를 교체한다면 실제 타격 시점, 공격 범위 예고, 피해 판정, 회복 시간을 새 모션에 맞춘다. 향후 공격도 범위 예고를 유지한다.
- 데모 캐릭터 Blueprint를 로드하면 프로젝트에 없는 기존 방식 입력 매핑(MoveForward, MoveRight, Turn, LookUp, Jump 등) 경고가 발생한다. 데모 플레이어를 그대로 쓰려면 별도 입력 작업이 필요하다. 애니메이션 420개 자체의 로드 실패는 없었다.
- 현재 FAB 판매본 설명과 로컬 사본의 구성은 다를 수 있다. 이번 결과는 배치된 로컬 사본 기준이다.

## 검증 범위

메타데이터 및 에셋 로드 확인만 수행했다. 동작 영상, 무기 접촉, 루트 이동 궤적, 리타게팅 품질, 실제 게임 재생은 확인하지 않았다. 보스 연결이나 프로젝트 설정 변경은 하지 않았다.

검사 결과: `Saved/Automation/asset170_audit.json`.
검사 로그: `Saved/Logs/Asset170Audit.log`.

## 거인용 변환본 준비 결과

2026-11-18, 검토용 Manny 변환본을 생성했다. 원본 에셋과 기존 보스 파일의 SHA-256이 작업 전후 동일함을 확인했다.

- 폴더: `/Game/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170/`.
- `Retarget/IK_Asset170_UE4`: 소스 마네킹용 IK Rig.
- `Retarget/IK_Asset170_Manny`: 현재 보스의 `SKM_Manny_Simple`용 IK Rig.
- `Retarget/RTG_Asset170_UE4_To_Manny`: 체인 매핑 및 자동 자세 정렬을 적용한 IK Retargeter.
- `Animations/Giant170_*`: 양손검 일반 공격 18개, 차지 관련 6개, 걷기·조깅 24개, 대기·달리기 4개, 피격 11개, 공중 공격 6개, 내려찍기 3개, Power 6개, 방어·스턴·다운·사망 관련 13개. 총 91개.
- 변환본의 Root Motion 설정은 원본을 유지했다. 활성 35개, 비활성 56개. 보스에 적용할 이동 방식은 아직 결정하지 않았다.
- 91개 모두 현재 Manny 스켈레톤 참조, 원본과 같은 재생 길이, 원본과 같은 Root Motion 활성 여부를 확인했다.
- 별도 엔진 실행에서 저장된 91개를 다시 로드했고, 일반 공격 18개 모두 시간에 따라 손·팔·골반 중 검사한 본의 자세가 바뀌는 것을 확인했다.
- 원본 애니메이션 커브가 없는 항목과 복제된 FBX 임포트 메타데이터 의존성 경고가 생성 중 기록됐다. 출력 에셋 재로드 검증은 통과했다.

기존 보스 AnimBP, 몽타주, GA, 패턴 데이터, 테스트 맵에는 연결하지 않았다. 자동 변환 결과의 손 위치·발 미끄러짐·무기 접촉은 화면에서 확인해야 한다. 공격 방향과 타격 시점도 아직 선택하지 않았다.

### 다음 확인 순서

1. `Animations`에서 `Giant170_2H_Attack_01_Seq`부터 `18`까지 열어 사용할 기본·강공격을 고른다.
2. `Giant170_2H-A_Idle_Seq`, `Giant170_2H-B_Idle_Seq`와 양손검 걷기 동작을 열어 자세를 고른다.
3. 손·발 자세를 확인한 뒤, 선택한 공격으로 몽타주와 타격 시점을 맞춘다.

생성 도구: `Tools/HumanoidBoss/prepare_asset170.py`.
생성 결과: `Saved/Automation/asset170_prepared.json`.
생성 로그: `Saved/Logs/Asset170Prepare.log`.
재로드 검증 로그: `Saved/Logs/Asset170PreparedVerify.log`.

## 한손 대검 이동 자세 추가

2026-11-18, 한손으로 대검을 드는 A/B 두 자세의 검토용 변환본 66개를 추가했다. 전체 변환본은 157개다. 한손 대기 2개, 걷기 12개, 조깅 12개, 달리기 2개, 출발 12개, 정지 12개, 제자리 방향 전환 4개, 한손을 포함하는 자세 전환 10개다.

- 위치: 같은 `Asset170/Animations` 폴더의 `Giant170_1H-A_*`, `Giant170_1H-B_*`, `Giant170_Idle_*1H*`.
- 먼저 볼 파일: `Giant170_1H-A_Idle_Seq`, `Giant170_1H-A_Walk_F_Seq`, `Giant170_1H-B_Idle_Seq`, `Giant170_1H-B_Walk_F_Seq`.
- 이는 한손 대검 동작 후보다. 실제로 칼끝을 바닥에 끌고 걷는 모습인지는 아직 화면에서 확인하지 않았다. 지면 접촉을 강제하거나 끄는 효과음을 추가한 것은 아니다.
- 기존 보스 및 앞서 생성한 양손검 변환본·리타게팅 설정 102개 파일의 SHA-256이 추가 작업 전후 동일했다.
- 생성 도구는 기존 리타게팅 설정 및 기존 변환본을 덮어쓰지 않고 누락된 동작을 추가하도록 조정했다.
- 게임에는 연결하지 않았다. 선택한 자세의 무기 위치와 칼끝 높이를 미리보기에서 확인한 뒤 적용한다.
