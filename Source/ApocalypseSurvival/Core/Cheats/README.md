**치트 사용법**

이 폴더의 `UASCheatManager`가 제공하는 테스트용 콘솔 명령이다. 플레이 중 콘솔(`~`)을 열어 입력한다. 명령을 처음 추가하거나 변경한 뒤에는 C++ 빌드 후 에디터를 재시작한다.

플레이 중 **ESC → 환경설정 → 개발자 모드**를 체크하면 ESC 메뉴에 **개발자 모드** 버튼이 나타난다. 이 설정은 체크하는 즉시 로컬에 저장된다. 호스트와 클라이언트 모두 자신의 메뉴에서 명령을 실행할 수 있다.

`Core/UI/Developer/WBP_DeveloperMenu`의 Designer에서 명령 목록, 아이템 선택, 수치 입력 화면을 편집한다. `DeveloperPages`의 Active Widget Index를 바꾸면 각 화면을 볼 수 있다. 구역 이벤트와 위험도 선택 팝업은 같은 위젯의 `ZoneEventPopup`에서 편집한다. 동적으로 추가되는 무기·아이템·구역 이벤트·위험도 행의 디자인은 같은 폴더의 `WBP_DeveloperItemEntry`에서 편집한다. C++ `BindWidget`에 연결된 위젯의 이름과 타입은 기능 연결에 사용된다.

플레이어와 지급 명령은 요청한 플레이어에게 적용된다. 단계 넘기기와 활성 보스 처치는 서버의 공용 게임 진행에 적용된다. 메뉴의 **구역 이벤트·설정**에서 요청한 플레이어가 서 있는 구역의 이벤트를 경고 없이 시작(**이벤트 실행**)하거나 종료(**이벤트 종료**)하고, 위험도를 1~5로 설정(**위험도 설정**)할 수 있다. 구역·경고·지속 시간을 지정하려면 호스트 콘솔의 `DebugZoneEvent`/`DebugZoneEventStop`을 쓴다. 호스트 콘솔의 `DebugZoneDanger <1..5> [ZoneId]`는 지정한 구역의 위험도를 설정하며, 구역을 생략하면 호스트가 서 있는 구역에 적용한다. Shipping 빌드에서는 동작하지 않는다.
모듈 치트는 기존 로컬 협동 프로필 방식에 맞춰 본인의 개인 소유 목록에 저장한다. Shipping 빌드에서는 동작하지 않는다.

| 명령 | 동작 |
|---|---|
| `DebugGod` | 플레이어 피해 무적 ON/OFF 토글 |
| `DebugAddExp <수치>` | 자신에게 양의 정수만큼 경험치 지급. 메뉴에서 1,000 즉시 지급 또는 직접 입력 |
| `DebugKillSelf` | 자신의 체력을 0으로 설정하고 기존 사망 처리 실행 |
| `DebugGiveWeapon <무기 이름>` | 지정한 무기를 인벤토리에 1개 지급 |
| `DebugGiveWeapon` | 사용법과 지원 무기 이름 표시 |
| `DebugGiveItem <아이템 이름> <수량>` | 지정한 일반 아이템을 인벤토리에 지급. 수량 생략 시 1개 |
| `DebugGiveItem` | 사용법과 지원 아이템 이름 표시 |
| `DebugSkipPhase` | 준비·낮·밤을 즉시 종료하고 기존 단계 전환 처리 실행. 보스가 살아 있는 보스 밤에는 기존 패배 조건이 적용됨 |
| `DebugKillBoss` | 활성 보스의 체력을 0으로 설정하고 기존 처치 처리 실행. 활성 보스가 있을 때 적용 |
| `DebugGiveRandomModule [수량]` | 랜덤 모듈을 개인 보유 목록에 지급·저장. 기본 1개, 최대 100개 |
| `DebugSkillUpgradeUnlock [단계]` | 레벨업 없이 자신의 스킬 강화 단계를 연다. 단계 생략 시 아직 안 연 가장 앞 단계 |
| `DebugSkillUpgradeUnlockSlot <Q\|W\|E\|R>` | 지정한 스킬 슬롯의 다음 강화 단계를 연다 |
| `DebugSkillUpgradeUnlockAll` | 아직 안 연 스킬 강화 단계를 전부 연다. 열린 단계는 차례로 고른다 |
| `DebugSkillNoCost` | 자신의 스킬 마나·스태미나 소모 없음 ON/OFF 토글 |
| `DebugSkillNoCooldown` | 자신의 스킬 쿨타임 없음 ON/OFF 토글. 켤 때 돌고 있던 스킬 쿨타임도 지움 |

**랜덤 모듈 지급**

```text
DebugGiveRandomModule
DebugGiveRandomModule 10
```

로비와 게임에서 사용할 수 있다. 현재 테이블에서 보상 생성이 가능한 모듈 종류를 균등하게 뽑고,
부가 옵션 개수·종류·수치는 기존 모듈 보상 생성 규칙을 따른다.
같은 종류도 서로 다른 인스턴스로 지급된다. 미해금 모듈도 지급되며 함께 해금된다.
자동 장착하지 않는다. 로비에서 U를 눌러 보유 목록을 확인하고 장착한다.
게임에서 지급해도 현재 출격의 장착 모듈은 바뀌지 않는다.
수량은 1~100만 허용하며 실패 시 메시지에 지급 여부 또는 이미 지급된 개수가 표시된다.

**플레이어 무적**

```text
DebugGod
```

입력할 때마다 무적이 켜지거나 꺼진다. 결과는 `[DebugGod] Invulnerability ON` 또는 `OFF`로 출력된다.

- 무적 중에도 회복은 적용된다.
- 치트를 꺼도 회피·리스폰 보호 등 다른 출처의 무적은 유지된다.
- 캐릭터가 제거되면 치트 무적은 해제된다. 새 캐릭터에서는 다시 입력한다.
- 체력 회복이나 사망한 캐릭터의 부활은 수행하지 않는다. `DebugKillSelf`처럼 체력을 직접 설정하는 별도 디버그 명령은 피해 무적을 우회한다.

**무기 지급**

```text
DebugGiveWeapon Axe
DebugGiveWeapon SniperRifle
```

| 무기 | 입력 이름 |
|---|---|
| 단검 | `Dagger` |
| 도끼 | `Axe` |
| 장검 | `LongSword` |
| 낫 | `Scythe` |
| 권총 | `Pistol` |
| 산탄총 | `Shotgun` |
| 돌격소총 | `AssaultRifle` |
| 저격소총 | `SniperRifle` |

무기 이름은 대소문자를 구분하지 않는다. 한 번에 1개를 가방에 추가하며 자동 장착하지 않는다. 장착 중인 무기는 가방 슬롯 사용량에 포함하지 않는다.

가방 10칸이 가득 차 있으면 지급하지 않고 기존 아이템과 수량을 유지한다. 잘못된 이름, 준비되지 않은 인벤토리, 자산 로드 실패 시에도 지급하지 않는다.

| 출력 메시지 | 의미 |
|---|---|
| `[DebugGiveWeapon] Granted Axe x1.` | 지급 성공. 무기 이름은 입력한 종류에 따라 달라짐 |
| `[DebugGiveWeapon] Inventory is full. Nothing was granted.` | 가방이 가득 차 지급하지 않음 |
| `[DebugGiveWeapon] Usage: ... Weapons: ...` | 이름 생략 또는 잘못된 이름. 지원 목록 표시 |
| `[DebugGiveWeapon] Inventory is not ready. Nothing was granted.` | 인벤토리를 사용할 수 없어 지급하지 않음 |
| `[DebugGiveWeapon] Could not add the weapon. Nothing was granted.` | 인벤토리 추가 실패 |

**일반 아이템 지급**

```text
DebugGiveItem Medkit 5
DebugGiveItem Grenade 3
DebugGiveItem Ammo 100
```

콘솔에 `DebugGiveItem`을 입력하면 현재 지원 이름이 표시된다. 개발자 모드의 무기와 일반 아이템 목록은 `Items/Definitions`의 인벤토리 지급용 아이템 정의에서 구성된다.

이름은 대소문자를 구분하지 않는다. 바닥에 생성하지 않고 자신의 인벤토리에 지급한다. 수량은 양의 정수만 허용하며, 무기는 기존 `DebugGiveWeapon`을 사용한다.

기존 묶음부터 채운 뒤 빈 슬롯에 추가한다. 공간이 부족하면 들어가는 수량만 지급하고 실제 지급량과 요청량을 출력한다. 잘못된 이름, 수량, 인벤토리 미준비 또는 에셋 로드 실패 시 지급하지 않는다. Shipping에서는 동작하지 않는다.

**스킬 치트**

```text
DebugSkillUpgradeUnlock
DebugSkillUpgradeUnlock 2
DebugSkillUpgradeUnlockSlot R
DebugSkillUpgradeUnlockAll
DebugSkillNoCost
DebugSkillNoCooldown
```

- 클라이언트 창에서 입력해도 서버 RPC로 전달되어 입력한 플레이어에게만 적용된다.
- `DebugSkillUpgradeUnlock`은 기존 콘솔 `AS.SkillUpgrade.Unlock`과 같은 처리다. 성공하면 강화 토글 버튼이 나타난다.
- `DebugSkillNoCost` / `DebugSkillNoCooldown`은 플레이어 ASC에 `Cheat.Skill.NoCost` / `Cheat.Skill.NoCooldown` 태그를 붙이고 `UASSkillAbility`가 그 태그를 보고 소모·쿨타임을 건너뛴다. 기본 공격과 몬스터 스킬에는 영향이 없다.
- ASC가 PlayerState에 있어서 리스폰해도 유지된다. 다시 입력하면 해제된다.
- 소모 없음 상태에서도 스킬바는 마나 부족 표시를 할 수 있다(시전은 됨).

**새 치트 추가 시**

1. [ASCheatManager.h](ASCheatManager.h)에 `UFUNCTION(Exec)` 명령을 선언하고 [ASCheatManager.cpp](ASCheatManager.cpp)에 진입점을 구현한다.
2. 서버 상태를 바꾸는 명령은 [ASPlayerController](../Framework/ASPlayerController.h)의 서버 RPC를 거친다. 서버에서도 인자와 적용 대상을 검증한다.
3. 실제 게임 상태 변경은 기존 캐릭터·인벤토리·GAS 기능을 사용한다. 무기 지급은 `GiveWeaponToPlayer()`에서 허용 목록과 가방 용량을 검증한 뒤 `AddItem()`을 호출한다.
4. 실행 코드에 `!UE_BUILD_SHIPPING` 가드를 유지하고, 이 문서에 명령·인자·실패 조건을 함께 추가한다.
