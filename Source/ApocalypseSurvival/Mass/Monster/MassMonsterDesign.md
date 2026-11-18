# Mass 일반 몬스터 설계

## 문서 상태

- 상태: 설계 확정 전 기준 문서
- 대상: Mass 기반 일반 몬스터
- 제외: Actor 기반 보스·엘리트 몬스터의 AI와 GAS 패턴 구현
- 원칙: 서버 게임플레이는 Mass Entity가 소유하고, Actor와 Mesh는 표현만 담당한다.
- 빌드·PIE 검증 상태: 이 문서 작성 시점에는 구현, 빌드, PIE 검증을 진행하지 않았다.

## 목표

일반 몬스터는 대규모 호드 성능을 유지하면서도 가까운 전투에서는 공격 동작과 회피 가능성이 명확해야 한다.

최종 일반 몬스터는 우선 다음 3종만 운용한다.

| 종류 | 핵심 행동 | 공격 |
|---|---|---|
| 근접 공격 거미 | 플레이어에게 접근하고 전투 슬롯을 확보한다. | 방향 고정 후 회피 가능한 근접 Cone 공격 |
| 독액 투사체 거미 | 적정 거리를 유지하며 발사 기회를 기다린다. | 엘리트 독거미에서 분리해 보존한 단발 독액 투사체 |
| 죽음 폭발 거미 | 근접 공격 거미와 동일하게 싸운다. | 생존 중 근접 공격, 외부 피해로 사망하면 주변 폭발 |

기존 `Charge`, `Summon`, `HasteSupport` 구현은 이번 일반 몬스터 로스터에서 제외한다. 즉시 삭제하지 않고 참조자를 조사한 뒤 미사용이 확인된 코드와 에셋만 별도 정리 단계에서 제거한다.

### 외형 역할 확정

| 종류 | 선택 모델 | 선택 이유 |
|---|---|---|
| 근접 공격 거미 | `/Game/FAB/Spiders_LowPoly/Mesh/tarantula` | 세 종류 중 가장 묵직하고 넓은 실루엣이라 직접 달라붙는 근접 압박 역할이 잘 읽힌다. |
| 독액 투사체 거미 | `/Game/FAB/Spiders_LowPoly/Mesh/Argiope` | 긴 다리와 밝은 경고색 계열의 대비가 근접형과 구분되며, 원거리에서 독액을 발사하는 특수 개체로 식별하기 쉽다. |
| 죽음 폭발 거미 | `/Game/FAB/Spiders_LowPoly/Mesh/karakurt` | 검정·적색 계열의 위험 신호와 둥근 복부가 사망 폭발의 축적·점멸 표현에 가장 적합하다. |

세 모델은 각각 전용 Skeleton과 `Idle`, `Idle 2`, `Walk`, `Attack 1`, `Attack 2`, `Dead` Animation Sequence를 보유한다. Skeleton을 공유하지 않으므로 Skeletal Presentation Actor Template과 VAT 생성 데이터도 종류별로 준비한다.

`Attack 1`과 `Attack 2` 중 실제 근접 타격, 독액 발사, 죽음 폭발 거미의 근접 타격에 사용할 동작은 Animation Editor에서 재생해 타격 자세와 프레임을 확인한 뒤 결정한다. 외부 원본 에셋은 수정하지 않고 프로젝트 소유 Montage 또는 Presentation 설정에서 재생 구간과 속도를 지정한다.

나머지 `blue_tarantula`, `haymaking`, `little_spider`, `spider_cross`, `spider_jumper`, `spider_peacock`, `yellow_floral_spider`는 이번 3종 로스터에서 사용하지 않는다. 외부 배포 원본에는 그대로 보존하고 Entity Config나 프로젝트 Data Asset에서는 참조하지 않는다.

## 핵심 소유권

### Mass Entity가 소유하는 것

- 체력과 사망
- 타깃과 위협도
- 이동 목적지와 NavMesh 경로
- 공격 상태와 공격 시각
- 공격 방향과 실제 피해 판정
- 전투 슬롯과 공격 권한
- 보상, 드롭, 퀘스트 처치 알림
- 서버 권위와 네트워크 게임플레이 상태

### 표현 Actor가 소유하는 것

- Skeletal Mesh와 AnimInstance
- Idle, Walk, Attack, Hit, Death 애니메이션
- Bone/Socket 기반 Niagara, 사운드, Trail
- 피격 플래시와 외형 머티리얼
- Mass Entity Transform을 화면에 표현하는 작업

표현 Actor는 AIController, 체력, 타깃 선정, NavMesh 이동, 공격 판정, 독립 복제를 소유하지 않는다. 충돌은 기본적으로 비활성화하고 기존 Mass 타깃·피해 경로를 사용한다.

## 회피 가능한 근접 공격

현재 Mass 근접 공격처럼 타깃 Actor에 직접 피해를 적용하지 않는다. 공격 시작 때 타깃은 방향을 결정하는 데만 사용하고, 타격 시점에는 고정된 공간 범위를 다시 조회한다.

### 상태 흐름

```text
Ready
  -> WindupTracking
  -> WindupLocked
  -> Executing
  -> Recovering
  -> Ready
```

현재 `EASMassMonsterAttackState`의 `Windup`은 내부 시간 구간으로 추적 단계와 방향 고정 단계를 구분할 수 있다. 실제 구현에서 가독성이 떨어지면 상태를 명시적으로 분리한다.

### 공격 순서

1. 공격 권한과 유효한 접근 위치를 확보한다.
2. 공격 사거리 안에 들어오면 이동을 멈추고 `Windup`을 시작한다.
3. 선딜 초반에는 제한된 회전 속도로 타깃 방향을 추적한다.
4. 설정된 시점에 `LockedDirection`을 고정한다.
5. 서버 타격 시각까지 방향을 바꾸지 않는다.
6. `AttackOrigin`, `LockedDirection`, `HitRadius`, `HitAngleDegrees`로 잠근 대상의 현재 위치가 Cone 안인지 다시 검사한다.
7. 타격 순간 잠근 대상이 Cone 안에 있을 때만 피해를 적용한다. 일반 근접 거미는 수백 개체의 반복 범위 조회를 피하기 위해 단일 대상 공격을 기본으로 한다.
8. 빗나가도 `Recovering`을 정상 수행한다.

플레이어는 방향 고정 후 옆이나 뒤로 이동하거나 공격 반경 밖으로 벗어나 공격을 회피할 수 있다.

### 근접 전용 Fragment 구성

근접 설정과 방향 고정 상태는 공용 `FASMassMonsterConfigFragment` 또는 `FASMassMonsterCombatFragment`에 넣지 않는다.

- `FASMassMonsterMeleeConfigFragment`: 선딜, 방향 고정 시간, 회전 속도, Cone 각도, fallback 근접 수치
- `FASMassMonsterMeleeRuntimeFragment`: 공격 원점, 고정 방향, 잠근 대상

기본 Monster Trait는 `Melee` 종류와 근접 fallback을 사용하는 `Summon` 종류에만 두 Fragment를 추가한다. `RangedProjectile` 종류는 두 Fragment를 갖지 않으며 근접 Processor Query에도 포함되지 않는다.

기존 공용 Combat에 있던 돌진·소환 전용 런타임 값도 각각 `FASMassMonsterChargeRuntimeFragment`, `FASMassMonsterSummonRuntimeFragment`로 분리한다. 공용 `FASMassMonsterCombatFragment`에는 공격 상태와 공통 타이머처럼 모든 공격 종류가 실제로 사용하는 값만 둔다.

### 서버 판정과 애니메이션

실제 타격 시각은 Mass Processor의 서버 시간으로 결정한다. Skeletal 표현 Actor의 Anim Notify는 피해를 발생시키지 않는다. Anim Notify는 VFX, 사운드, 발톱 Trail 같은 표현에만 사용한다.

이 원칙은 다음 상황에서도 같은 게임플레이 결과를 보장한다.

- Dedicated Server에 표현 Actor가 없는 경우
- 클라이언트별 Skeletal 승격 여부가 다른 경우
- 오브젝트 풀이 부족한 경우
- 몬스터가 Static/VAT LOD로 보이는 경우
- 공격 중 Representation LOD가 변하는 경우

## 죽음 폭발 거미

기존 `Suicide`의 `접근 -> 선딜 -> 자폭 -> 자기 사망` 동작은 폐기한다.

새 동작은 다음과 같다.

```text
생존 중: 근접 공격 거미와 동일
외부 피해로 체력 0: 사망 지점에서 1회 폭발
폭발 후: 일반 사망 보상과 제거 흐름 진행
```

- 근접 공격은 공통 회피 가능 근접 Processor를 사용한다.
- 폭발은 최초 사망 감지 시 한 번만 실행한다.
- 폭발 피해, 반경, ImpactPreset, VFX는 별도 데이터로 둔다.
- 사망 폭발은 공격 슬롯을 요구하지 않는다.
- 폭발은 자기 사망을 다시 발생시키거나 보상을 중복 지급하지 않는다.

## 독액 투사체 거미

일반 몬스터용으로 보존된 `DA_PatternSet_SpiderRangedProjectile`의 표현과 수치를 기준으로 Mass 전용 공격을 구성한다.

초기 기준값은 다음과 같다.

- 선딜: `1.1초`
- 회복: `0.65초`
- 탄속: `550cm/s`
- 사거리: `900cm`
- 공격력 배율: `0.85`
- 투사체 VFX: `NS_VenomSpider_PoisonProjectile`
- 적중 상태이상: `GE_SpiderPoison`과 동등한 독 효과

Actor용 `AASMonsterPoisonProjectile`을 Mass Processor에 직접 지정하지 않는다. Mass 피해 경로를 사용하는 전용 독액 투사체 또는 공통 Mass 투사체의 독액 Presentation 확장을 사용한다.

## 하이브리드 Representation

### 결정

하나의 Mass Entity를 유지하면서 거리에 따라 표현만 교체한다.

```text
비전투·원거리
  -> Static Mesh Instance 또는 VAT Static Mesh Instance

전투 준비·근거리
  -> 풀링된 Skeletal Presentation Actor
```

런타임에 Static Mesh를 Skeletal Mesh로 변환하지 않는다. 같은 몬스터 종류가 두 표현 리소스를 가지고 있고 Presentation Manager가 현재 표현을 선택한다.

### 원거리 표현

고정 Static Mesh만 사용하면 걷는 동안 미끄러져 보이고 사망 애니메이션을 재생할 수 없다. 최종 원거리 표현은 가능하면 원본 Skeletal Mesh와 애니메이션에서 생성한 AnimToTexture/VAT를 사용한다.

최소 VAT 상태:

- Idle
- Walk
- Death

Attack과 Hit는 근거리 Skeletal 표현을 우선한다. 풀이 부족하거나 승격되지 못한 개체도 게임플레이 공격은 정상 실행해야 하므로, 필요하면 원거리용 단순 Attack VAT를 추가한다.

### Skeletal 승격 조건

공격 사거리와 동일한 거리에서 승격하지 않는다. 첫 선딜이 갑자기 나타나지 않도록 더 넓은 준비 거리를 사용한다.

- `SkeletalPromotionDistance`: 공격 사거리보다 큰 거리
- `SkeletalDemotionDistance`: 승격 거리보다 큰 거리
- `MaxActiveSkeletalPresentations`: 로컬 클라이언트별 활성 상한

승격과 복귀 거리를 다르게 설정해 경계에서 반복 전환되는 현상을 막는다.

승격 우선순위의 초기 기준은 다음과 같다.

1. `Windup`, `Executing`, `Recovering`인 개체
2. 공격 슬롯을 예약한 개체
3. 현재 화면에 보이는 개체
4. 로컬 플레이어와 가까운 개체
5. 최근 피격 반응을 재생해야 하는 개체

풀이 부족하면 우선순위가 낮은 개체는 VAT 표현을 유지한다.

### 오브젝트 풀

풀은 몬스터 종류별 Presentation Actor를 미리 생성한다. 활성 Actor 수는 별도 상한을 둔다. 풀링은 Spawn/Destroy 비용을 줄이지만 활성 Skeletal Mesh의 포즈·스키닝·Draw 비용을 제거하지 않으므로 무제한 활성화를 허용하지 않는다.

대여 시 초기화:

- Entity 또는 Network ID 연결
- Transform과 현재 애니메이션 상태 동기화
- 머티리얼과 몬스터 종류 적용
- 숨김 해제
- 필요한 AnimInstance만 활성화

반환 시 초기화:

- Montage와 Anim Notify 상태 중지
- Niagara, Audio, Trail 정리
- Dynamic Material과 피격 플래시 초기화
- Delegate와 Timer 해제
- Entity 연결 해제
- 충돌, Tick, 표시 비활성화

`AActor::Tick`에서 개별적으로 Entity를 조회하지 않는다. Presentation Processor가 활성 Actor Transform을 배치 단위로 갱신한다.

### 전환 안정성

Static에서 Skeletal로 전환할 때 Skeletal Actor의 위치와 포즈가 준비된 다음 ISM을 숨긴다. Skeletal에서 Static으로 돌아갈 때 ISM Transform과 VAT 재생 시각을 먼저 적용한 다음 Actor를 반환한다.

공격 중에는 원칙적으로 강제 Demotion하지 않는다. 거리 상한이나 풀 우선순위 때문에 반드시 회수해야 한다면 같은 공격 상태와 시간을 VAT에 전달한 뒤 회수한다.

## 군집 배치와 공격 동시성

### 게임 방향

이 게임은 플레이어에게 항상 안전한 탈출 방향을 보장하지 않는다. 플레이어가 잘못 이동해 호드에게 완전히 포위되면 큰 위험을 감수하거나 사망할 수 있다. 시스템이 강제로 Escape Corridor를 만들거나 후방 공격을 금지하지 않는다.

다만 수백 마리의 Mass Entity가 충돌 없이 같은 좌표까지 겹치는 것은 의도된 포위가 아니라 군집 표현 오류다. 몬스터 크기와 접근 공간을 고려해 실제로 플레이어에게 닿는 첫 번째 링과 그 바깥의 대기 호드를 구분한다.

### 낮은 고정 Attack Token을 사용하지 않는 이유

소수의 적과 싸우는 액션 게임에서는 플레이어당 3~4개의 `Attack Token`만 허용하는 방식이 일반적이다. 그러나 수백 마리의 호드가 핵심인 이 게임에 그대로 적용하면 사거리 안의 다수 몬스터가 공격하지 않고 구경하는 것처럼 보일 수 있다.

따라서 근접 몬스터에 `플레이어당 동시 공격 4마리` 같은 낮은 하드 캡을 두지 않는다.

근접 공격 가능 여부는 다음 조건으로 결정한다.

1. 실제로 플레이어에게 닿을 수 있는 내부 Engagement Slot을 점유한다.
2. 현재 공격 사거리와 각도 조건을 만족한다.
3. 앞의 다른 몬스터 때문에 공격 경로가 막히지 않는다.
4. 개체 자신의 쿨다운이 끝났다.

이 조건을 만족하는 첫 번째 링의 몬스터는 모두 공격할 수 있다. 플레이어가 완전히 포위되면 여러 방향에서 실제 공격이 들어오며, 이는 플레이어 위치 선정 실패에 대한 결과다.

### Engagement Slot의 역할

Engagement Slot은 동시 공격자를 임의로 줄이는 장치가 아니라 Mass Entity가 서로 겹치지 않고 물리적으로 가능한 위치를 점유하도록 하는 가상 공간 예약이다.

슬롯 수는 고정된 난이도 값이 아니라 타깃 반경, 몬스터 반경, 공격 거리와 간격으로 계산한다.

```text
SlotRadius = TargetRadius + MonsterRadius + DesiredAttackGap
ApproximateSlotCount = floor(2 * PI * SlotRadius / RequiredArcLengthPerMonster)
SlotAngle = BaseAngle + 360 / SlotCount * SlotIndex
SlotLocation = TargetLocation + Direction(SlotAngle) * SlotRadius
```

플레이어 Actor에 SceneComponent나 Marker Actor를 배치하지 않는다. 서버 전투 조정 Subsystem이 타깃 Snapshot으로부터 슬롯을 계산하고 NavMesh에 투영한다. 벽, 절벽, 통행 불가 영역에 놓인 슬롯은 비활성화한다.

360도 슬롯을 허용한다. 몬스터가 실제 경로를 따라 플레이어의 뒤까지 도달했다면 후방 슬롯도 점유할 수 있다. 시스템이 몬스터를 순간적으로 반대편으로 이동시키거나 불필요하게 플레이어 주위를 공전시켜 인위적으로 포위를 완성하지는 않는다.

### 내부 링과 외부 호드

```text
내부 링
  - 플레이어에게 실제로 닿는 몬스터
  - 유효한 슬롯 점유
  - 조건을 만족하면 전원 공격 가능

외부 호드
  - 내부 링의 몬스터 뒤에서 압박
  - 빈 슬롯이 생기면 전진
  - Separation과 경로 이동을 계속 수행
  - 공격 사거리 숫자만 만족해도 앞줄을 관통해 근접 공격하지 않음
```

외부 호드는 멀뚱히 정지하지 않는다. 가장 가까운 빈 슬롯이나 전진 가능한 압박 위치를 향해 계속 이동하고, 앞줄 몬스터가 죽거나 경직으로 밀려나면 그 자리를 채운다.

### 공격 시작 시각 분산

공격 가능한 모든 몬스터가 같은 프레임에 `Windup`을 시작하는 것은 방지한다. 이것은 공격 가능한 개체 수를 줄이는 게임플레이 제한이 아니라 프레임 집중과 기계적인 동기화를 피하는 스케줄링이다.

- 사거리 최초 진입 시 작은 `InitialAttackJitter`를 적용한다.
- 공격 쿨다운에 데이터 기반 편차를 둔다.
- 같은 프레임에 과도한 공격 요청이 들어오면 짧은 시간 창에 분산한다.
- 대기 중인 요청은 취소하지 않고 수십~수백 밀리초 범위에서 순차 시작한다.

공격 가능 상태로 오래 서서 기다리는 낮은 고정 Token 방식은 사용하지 않는다.

### 원거리 몬스터

원거리 몬스터에도 `동시 공격 3마리` 같은 낮은 하드 캡을 기본 적용하지 않는다. 사거리, 시야, 개체 쿨다운 조건을 만족한 원거리 몬스터는 모두 발사할 수 있다.

다만 수백 개의 선딜, 투사체, VFX가 한 프레임에 생성되지 않도록 다음을 사용한다.

- `InitialAttackJitter`
- 쿨다운 편차
- 짧은 시간 창의 발사 시작 분산
- 웨이브 구성에서 원거리 몬스터 비율 관리
- 필요할 때만 성능 보호용 `MaxAttackStartsPerWindow`

`MaxAttackStartsPerWindow`는 공격을 장시간 금지하는 Token이 아니다. 한 프레임의 요청을 짧은 시간 창으로 나눠 모두 실행하는 처리량 제한이다.

활성 적 투사체가 게임 의도보다 화면을 과도하게 덮는지는 플레이테스트로 판단한다. 필요한 경우에만 별도 `ProjectilePressureBudget`을 추가하며, 이 역시 난이도와 웨이브 설계를 훼손하지 않는 값으로 조정한다.

### 예약 흐름

1. 몬스터가 타깃의 Engagement 접근 범위에 들어온다.
2. 전투 조정 Subsystem에 내부 슬롯을 요청한다.
3. Subsystem은 거리, 대기 시간, 접근 방향, NavMesh 유효성을 기준으로 슬롯을 배정한다.
4. 슬롯을 받은 몬스터는 예약 위치로 이동한다.
5. 슬롯 도착 후 사거리, 각도, 경로, 쿨다운 조건을 만족하면 공격 시작 요청을 낸다.
6. 공격 스케줄러가 같은 프레임의 요청만 짧게 분산한다.
7. `Windup -> Executing -> Recovering`을 실행한다.
8. 사망, 장시간 경직, 타깃 변경, Lease 만료 시 슬롯을 반환한다.

### 공정성과 고갈 처리

- 가장 가까운 개체만 계속 슬롯을 차지하지 않도록 대기 시간을 점수에 포함한다.
- 하나의 몬스터는 하나의 타깃에만 슬롯을 예약한다.
- 타깃 변경 시 이전 예약을 즉시 해제한다.
- 슬롯 소유자가 진행하지 못하면 Lease를 만료시킨다.
- 짧은 경직이면 슬롯을 유지하고, 장시간 제어 불능이면 반환한다.
- 죽은 몬스터의 예약은 같은 처리 틱에 해제한다.
- 풀에 Skeletal Actor가 없어도 슬롯과 공격 판정은 정상 작동한다.

### 협동 플레이

슬롯 배열은 `FASTargetHandle`별로 관리한다. 각 플레이어는 자기 주변의 실제 공간에 맞는 내부 링을 가지며, 여러 플레이어가 떨어져 있으면 호드도 자연스럽게 분산된다.

구조물과 Blocking Target도 대상 반경을 기준으로 별도 슬롯 수를 계산할 수 있다.

### 권장 구현 형태

Actor나 UObject를 슬롯마다 만들지 않는다. `UWorldSubsystem` 또는 Mass 전용 Subsystem이 타깃별 소형 배열과 공격 시작 요청 큐를 관리한다.

개념 구조:

```text
TargetHandle
  - EngagementSlots[]
      - ReservedEntity
      - LeaseEndTime
      - SlotIndex
      - RequestAge
  - PendingAttackStarts[]
      - Entity
      - RequestedTime
      - AttackKind
```

Mass Processor는 Chunk 처리 중 Subsystem 컨테이너를 임의로 변경하지 않는다. 요청을 모은 뒤 조정 단계에서 일괄 배정하고 결과를 Entity Fragment에 기록한다.

## 복제와 Presentation 데이터

클라이언트는 AI 결정을 복제받지 않고 표현에 필요한 최소 상태만 받는다.

### 유지할 데이터

- 위치와 Yaw
- 체력 비율 또는 사망 여부
- 전장의 안개와 수풀 은폐를 위한 `bCombatRevealed`
- 공격 상태
- 공격 시작 서버 시간 또는 상태 시작 서버 시간
- 공격 종류
- 고정 공격 방향
- `AttackSequence`
- 피격 반응 종류
- `HitReactionSequence`

`Sequence`는 같은 공격 또는 같은 피격 반응이 연속 발생했을 때 클라이언트가 새 이벤트임을 구분하기 위한 최소 데이터다. 임시 큐브 외형 때문에 존재하는 데이터가 아니므로 제거하지 않는다. 이름과 책임은 새 Presentation 구조에 맞게 명확히 정리한다.

### 제거할 데이터

- 복제 Presentation 데이터의 `WorldBehavior`
- `SpawnWorldBehavior`
- 낮/밤 임시 색상 상태
- 임시 Descriptor 교체 상태
- 임시 큐브 피격·사망 색상 상태

서버의 `FASMassMonsterBehaviorFragment::WorldBehavior`는 낮의 영역 방어와 밤의 전역 공격 AI를 구분하므로 유지한다. 제거 대상은 외형 선택을 위한 낮/밤 복제와 로컬 저장뿐이다.

## Deprecated 및 제거 계획

`Deprecated`는 새 코드가 더 이상 사용하지 않고 호환 또는 단계적 이관을 위해 잠시 남겨 둔 상태를 의미한다. 아래 임시 외형 경로는 새 하이브리드 Presentation이 연결되는 즉시 Deprecated로 표시하고, 이관 검증 후 제거한다.

### Deprecated 대상

| 대상 | 이유 | 대체 |
|---|---|---|
| `EASMassMonsterTemporaryVisualState` | 큐브/기본 도형 색상 전용 | VAT 및 Skeletal Presentation 상태 |
| `FASMassMonsterTemporaryVisualFragment` | 임시 Descriptor와 색상 상태 전용 | 새 로컬 Presentation Fragment |
| `UASMassMonsterTemporaryVisualSubsystem` | 임시 머티리얼 Descriptor 생성 전용 | Presentation Pool/Manager |
| `UASMassMonsterTemporaryVisualProcessor` | Day/Night/Hit/Dead 색상 전환 전용 | VAT/Skeletal Presentation Processor |
| `bUseTemporaryStateVisual` | 임시 외형 선택 스위치 | 새 Representation 설정 |
| Visualization Trait의 임시 상태 Descriptor 등록 | 임시 머티리얼 복제 전용 | VAT Descriptor와 Skeletal Template 등록 |
| `SpawnWorldBehavior` | 낮/밤 임시 색상 선택 전용 | 제거 |
| 복제 데이터의 `WorldBehavior` | 클라이언트 임시 외형 선택 전용 | 제거 |
| `AppliedState`, `bHasAppliedState`, `BaseVisualHandle` | 임시 Descriptor 교체 상태 | 제거 |
| 임시 기본 도형용 Body/Accent Material | 큐브·구·원기둥 디버그 외형 | 실제 거미 VAT/Material |

### 제거하지 않고 이관할 기능

| 기능 | 처리 |
|---|---|
| 피격 플래시 | Skeletal/VAT 머티리얼 경로로 이관 |
| 피격 반응 종류 | Skeletal 애니메이션 선택에 사용 |
| 피격 반응 Sequence | 연속 동일 반응 재생을 위해 유지 |
| 전투 노출 `bCombatRevealed` | 전장의 안개·수풀 은폐 규칙 때문에 유지 |
| 서버 `WorldBehavior` | 낮/밤 AI 행동 규칙 때문에 유지 |
| 체력 비율 | 사망 및 피격 표현에 필요한 최소 데이터로 유지 |

### 제거 절차

1. 임시 클래스와 필드에 `Deprecated` 주석 또는 Unreal deprecation metadata를 추가한다.
2. 새 Presentation 경로가 동일 기능을 제공하도록 구현한다.
3. Entity Config에서 임시 Trait 옵션과 기본 도형 참조를 제거한다.
4. 서버, 리슨 서버, 원격 클라이언트에서 새 외형을 검증한다.
5. C++ 참조자와 Asset Registry 참조자가 0인지 확인한다.
6. 임시 Processor, Subsystem, Fragment, Material, 기본 도형 설정을 삭제한다.
7. Deprecated 호환 필드를 제거하고 복제 비교 로직을 정리한다.

Deprecated 표시만 남긴 채 새 코드와 장기간 병행하지 않는다. 이관 검증 직후 제거하는 것을 목표로 한다.

## 구현 단계

### 1단계: 전투 기반 정리

- 일반 몬스터 3종 로스터 확정
- 회피 가능한 공통 근접 상태 머신 구현
- 죽음 폭발을 사망 처리에 연결
- Mass 전용 독액 투사체 구현

### 2단계: 전투 조정

- Target별 물리적 Engagement Slot Subsystem 구현
- 근접 공격의 앞줄 점유와 경로 차단 검사
- 근접·원거리 공격 시작 분산 Scheduler 구현
- NavMesh 슬롯 투영과 Lease 처리
- 협동 플레이 타깃별 슬롯 배열 적용

### 3단계: 표현 기반

- `little_spider` 기반 VAT Idle/Walk/Death 준비
- Skeletal Presentation Actor 작성
- 종류별 오브젝트 풀과 활성 상한 구현
- 승격·복귀 히스테리시스 구현

### 4단계: 복제와 동기화

- 공격 Presentation 최소 데이터 추가
- `AttackSequence`와 서버 시작 시간 동기화
- 피격 반응 Sequence를 새 Presentation에 연결
- 복제 외형용 `WorldBehavior` 제거

### 5단계: 임시 경로 제거

- TemporaryVisual 계열 Deprecated 표시
- Entity Config 이관
- 참조자 검증
- 임시 C++와 기본 도형 Material 제거

## 검증 기준

### 전투

- 방향 고정 후 옆으로 이동하면 근접 공격이 빗나간다.
- 뒤로 이동해 반경을 벗어나면 빗나간다.
- 빗나가도 회복과 쿨다운이 정상 진행된다.
- 내부 링의 유효한 몬스터는 낮은 고정 Token 없이 모두 공격할 수 있다.
- 외부 호드는 앞줄을 관통해 공격하지 않고 계속 전진하거나 빈 슬롯을 채운다.
- 같은 프레임의 대량 공격 시작은 짧은 시간 창에 분산된다.
- 사망, 경직, 타깃 변경 시 슬롯이 즉시 또는 Lease 안에 회수된다.

### 표현

- 승격과 복귀 시 중복 표시, 한 프레임 소실, 위치 점프가 없다.
- 풀이 고갈되어도 공격 판정과 사망 처리가 정상이다.
- 근거리 공격 Montage와 서버 타격 시각이 허용 오차 안에서 일치한다.
- 원거리 VAT 이동과 사망 표현이 미끄러짐 없이 재생된다.

### 네트워크

- Dedicated Server는 표현 Actor 없이 동일한 전투 결과를 낸다.
- 리슨 서버와 원격 클라이언트가 같은 공격 Sequence를 재생한다.
- 연속 동일 피격 반응이 Sequence로 각각 재생된다.
- 클라이언트별 Skeletal 승격 수가 달라도 피해 결과는 동일하다.

### 성능

- 1명 및 협동 플레이에서 50, 100, 200개 Mass 몬스터를 단계적으로 측정한다.
- 활성 Skeletal 수, Anim Tick, Draw Call, Game Thread, Render Thread, 네트워크 대역폭을 기록한다.
- 풀 크기와 승격 거리는 측정 결과로 확정한다.

## 미확정 튜닝 항목

- 종류별 승격·복귀 거리
- 플랫폼별 최대 활성 Skeletal 수
- 몬스터 반경과 슬롯 간격에 따른 내부 링 수용량
- 근접·원거리 `InitialAttackJitter`와 쿨다운 편차
- `MaxAttackStartsPerWindow` 적용 여부와 시간 창
- 원거리 `ProjectilePressureBudget` 적용 여부
- 외부 압박 위치를 단일 링 또는 연속 군집으로 표현할지 여부
- 원거리 상태에서 단순 Attack VAT를 제공할지 여부
- 슬롯 기준 각도를 접근 방향 또는 월드 기준으로 둘지 여부

이 값들은 구조를 바꾸지 않고 데이터로 조정할 수 있어야 한다.
