# 인간형 보스 VFX

## 자동 지정

에디터를 닫고 프로젝트에서 다음 커맨드렛을 실행합니다.

```text
UnrealEditor-Cmd.exe ApocalypseSurvival.uproject -run=ASHumanoidBossVfxAuthoring -unattended -nop4 -nosplash -TrailSystem=/Game/Resources/Skills/SlashTrail_SoftTofu/Niagara/Distortion_Only/NS_SlashTrail_Distortion_Only
```

`-TrailSystem=<에셋 경로>`로 칼 궤적 Niagara를 바꿀 수 있습니다. 커맨드렛은 `/Game/ApocalypseSurvival/GAS/GameplayCues/HumanoidBoss/GCN_HumanoidBoss_SwordTrail`을 생성하거나 갱신하고, 대상 공격 GA의 Class Defaults를 설정합니다. 이미 채워진 `HitCues` 배열과 유효한 `SwingTrailCueTag`는 유지합니다. 처리한 GA와 저장 결과는 로그의 `[HumanoidBossVFX]` 항목에서 확인합니다.

## 자동 지정 대상

| 공격 GA | Class Defaults |
|---|---|
| `GA_Slam1H`, `GA_Slam2H` | `HitCues`: Spider Ceiling Slam Land, Monster Ground Burst Fissure |
| `GA_ChargedLeap_1H`, `GA_ChargedLeap_2H` | 위 두 Cue와 Spider Ceiling Slam Shockwave |
| `GA_SpiderCharge_*` Humanoid Boss Charge 파생 클래스 | `HitCues`: Spider Ceiling Slam Land |
| `GA_Spin1H`, `GA_Giant_1H_Attack_*`, `GA_Giant_2H_Attack_*`, `GA_Combo2H`, `GA_Kick2H` | `SwingTrailCueTag`: `GameplayCue.HumanoidBoss.SwordTrail`, 선행 0.15초, 지속 0.35초 |

## 조정

GA Class Defaults의 `AS|HumanoidBoss|VFX` 카테고리에서 `WindupCues`, `HitCues`, `ActionStartCues`를 편집합니다. 각 항목은 GameplayCue, 보스 회전 기준 로컬 오프셋(cm), Cue RawMagnitude(cm)을 가집니다. Magnitude 0은 공격의 기본 타격 반경을 사용합니다.

`BP_HumanoidBoss`의 `Greatsword` 컴포넌트를 사용해 궤적을 붙입니다. `GCN_HumanoidBoss_SwordTrail`에서 `TrailSystem`, `AttachComponentName`, `TrailLocalOffset`을 조정할 수 있습니다. 기본 부착 이름은 `Greatsword`입니다.

타격 Cue와 칼 궤적은 서버 권한으로 요청되며 GameplayCue 복제로 각 클라이언트에서 재생됩니다. 궤적은 어빌리티 종료나 취소 시 제거됩니다.

에디터에서 공격 위치·크기·궤적 모양을 확인하고 필요하면 Niagara 또는 오프셋을 조정합니다. 2인 멀티플레이에서 클라이언트 표시도 확인합니다. 기본 Niagara가 팀 환경에서 누락된다면 FAB 참조를 공유할지 결정해야 합니다.
