# PSO 캐시

PSO(Pipeline State Object)는 그래픽 카드가 "이 셰이더를 이 설정으로 그린다"를 준비해 둔 것이다.
처음 쓰는 PSO는 그 자리에서 만들어야 해서 화면이 잠깐 멈춘다. 그래픽 드라이버가 한 번 만든 것을 디스크에 저장하므로
**그 PC에서 처음 실행할 때만** 생기는 끊김이다. 패키징 빌드에만 해당하고, 에디터와 PIE에서는 엔진이 이 기능을 꺼 둔다.

## 지금 되어 있는 것

| 단계 | 하는 일 | 설정한 곳 |
| --- | --- | --- |
| 엔진 자동 사전 캐싱 | 맵·캐릭터·이펙트가 로드될 때 쓸 PSO를 미리 만든다 | UE 5.8 기본값 (`r.PSOPrecaching=1`) |
| 로딩 화면 대기 | 대기 중인 PSO가 0이 될 때까지 로딩 화면을 유지한다 | `Core/Loading` (`FShaderPipelineCache::NumPrecompilesRemaining`) |
| 녹화 캐시 | 엔진이 예측하지 못하는 PSO(후처리·그림자·루멘 등 전역 셰이더) 목록을 게임에 넣어, 시작하자마자 뒤에서 만든다 | `Build/Windows/PipelineCaches/*.spc`, `DefaultEngine.ini`의 `NeedsShaderStableKeys=true` |

패키징할 때 따로 할 일은 없다. 쿠킹이 `Build/Windows/PipelineCaches`의 `.spc`를 읽어 패키지에 넣는다.
쿠킹 로그에 `Wrote 797 binary PSOs`처럼 나오면 들어간 것이고, 게임 로그에는
`FShaderPipelineCache starting pipeline cache 'ApocalypseSurvival' and enqueued 797 tasks`가 찍힌다.

## 측정 결과 (2026-11-27, Map_Ruins3, Development 패키지, 1920x1080)

드라이버 캐시가 비어 있는 "처음 실행" 상태에서, 메뉴에 40초 머문 뒤 게임 맵으로 이동했다.

| | 녹화 캐시 없음 | 녹화 캐시 포함 |
| --- | --- | --- |
| 맵 진입 뒤 PSO 생성 끊김 (20ms 초과) | 130회 | 1회 |
| 맵 로딩 직후 가장 긴 프레임 | 2.4초 | 0.56초 |
| 맵 진입 뒤 50ms 넘는 프레임에서 잃은 시간 | 6.8초 | 4.6초 (한 번 실행해 본 PC는 4.0초) |
| 게임을 켠 직후 메뉴 첫 화면 | 0.1~0.25초 프레임 3번 | 같음 |

- 맵 10곳과 밤을 도는 동안 실제로 쓰인 머티리얼 PSO 908개 중 엔진 자동 사전 캐싱이 놓친 것은 1개였다.
  맵 에셋 쪽에서 손볼 것은 없고, 끊김은 전부 전역 셰이더에서 나온다.
- 메뉴 첫 화면은 달라지지 않는다. 켜자마자 필요한 PSO는 미리 만들 시간이 없다.
- 로딩 화면 없이 맵으로 바로 시작하면(테스트용 직접 실행) 효과가 작다(끊김 318회 → 245회). 실제 게임은 메뉴와 로딩 화면을 거친다.

## 목록에 들어 있는 것과 빠진 것

`Ruins3_ApocalypseSurvival_PCD3D_SM6.spc`는 자동 실행으로 녹화했다(PSO 783종).
메뉴·로비·로딩 맵, Map_Ruins3의 10개 구역(낮·밤), 레벨업·아이템 지급·사망이 들어 있다.

사람이 직접 해야 나오는 것은 빠져 있다: 스킬과 무기 공격, 몬스터·보스 전투, 인벤토리·지도·상점 같은 UI 화면.
이 중 스킬·몬스터 이펙트는 로딩 화면에서 따로 준비하므로(`ASSkillPreloadRequest`, `ASMonsterPreloadRequest`) 대부분 문제없지만,
최종 빌드 전에 한 번 플레이 녹화를 더하는 것을 권한다.

## 플레이 녹화를 더하는 법

1. 에디터에서 **Development** 구성으로 Windows 패키징을 한다. (Shipping 패키지는 녹화에 쓰지 않는다.)
2. 패키징한 폴더를 넘겨 게임을 녹화 모드로 실행한다.
   ```powershell
   Tools\PSO\pso.ps1 -Step record -Game "D:\Packages\Windows"
   ```
3. 메뉴부터 전투·보스·UI까지 가능한 한 많이 플레이하고 **정상 종료**한다. 강제 종료하면 녹화가 저장되지 않는다.
   녹화 파일은 `Saved/PSO/rec`로 자동 복사된다.
4. 같은 PC에서, 내용을 바꿔 다시 쿠킹하기 전에 목록 파일을 만든다. 이름은 영문·숫자로 자유롭게 붙인다.
   ```powershell
   Tools\PSO\pso.ps1 -Step build -Name Boss
   ```
5. 생긴 `Build/Windows/PipelineCaches/Boss_ApocalypseSurvival_PCD3D_SM6.spc`를 커밋한다. 이후 모든 쿠킹에 들어간다.

`.spc`는 여러 개가 있어도 쿠킹이 합쳐 주므로, 사람마다 다른 이름으로 올리면 충돌하지 않는다.

## 주의할 점

- 목록은 **녹화한 패키지를 만든 쿠킹**의 셰이더 키(`Saved/Cooked/Windows/ApocalypseSurvival/Metadata/PipelineCaches/*PCD3D_SM6.shk`)로 변환해야 한다.
  그래서 4번은 패키징한 PC에서, 다음 쿠킹 전에 한다.
- DX11용 키(`PCD3D_SM5`)를 섞어 변환하면 다음 쿠킹이 `OutTargetPlatform == ShaderKey->TargetPlatform` 오류로 중단된다.
  `pso.ps1`은 DX12용 키만 쓴다. 손으로 변환할 때는 `*.shk` 전체를 넘기지 않는다.
- 패키지 폴더는 다시 스테이징하면 통째로 지워진다. 그 안의 `Saved/CollectedPSOs`에 녹화를 남겨 두지 않는다.
- 머티리얼이나 셰이더가 바뀌면 그 PSO만 목록에서 조용히 빠진다(쿠킹 로그의 `PSOs rejected`). 오류는 나지 않지만 효과가 줄어드므로,
  큰 변경 뒤와 최종 빌드 전에는 다시 녹화한다.
- 처음 실행 상태를 다시 재현하려면 실행 파일을 다른 이름으로 복사해 실행한다. NVIDIA 드라이버는 프로그램 이름별로 캐시를 둔다.
  이름마다 Windows 방화벽이 한 번씩 묻는다.
- Shipping 빌드는 여기에 더해, 플레이어 PC에서 놓친 PSO를 스스로 기록해 다음 실행에 쓴다(`r.ShaderPipelineCache.SaveUserCache`, 엔진 기본값).

## 확인하는 법

패키징한 게임을 아래 인자로 실행하면 로그(`Saved/Logs`)에 PSO 끊김이 한 줄씩 남는다.

```text
-LogCmds="LogPSOHitching Verbose" -ini:Engine:[SystemSettings]:r.PSOPrecache.Validation=2
```

- `Runtime graphics PSO creation hitch (… msec) … (precache status: Missed)`: 목록에 없어서 그 자리에서 만든 것. 녹화하면 사라진다.
- `(precache status: Too Late)`: 만들고 있었지만 필요한 시점보다 늦은 것. 게임을 켜자마자 생기는 것은 줄일 수 없다.
