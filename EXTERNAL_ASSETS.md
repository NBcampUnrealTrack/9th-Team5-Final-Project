# 외부 에셋 추가 기록

기록일: 2026-11-18

직접 추가한 Asset170의 배치 및 출처 기록입니다.

## Asset170: Essential Great Sword Animation Pack

- 원본 파일: `C:\Users\won23\Downloads\Asset170.zip`
- 카탈로그 식별자: `UE5_Assets.xlsx`의 `Asset170`.
- 상품명: Essential Great Sword Animation Pack
- 제작자: space.bar.anim. 압축 내부 `DefaultGame.ini`의 CompanyName 기준.
- FAB 상품 주소: https://www.fab.com/listings/61b23cd3-5d2e-4493-aa5b-b66af392b523
- 배치 위치: `Content/EssentialGreatSwordAnimationPack/`
- 처리일: 2026-11-18
- 처리 내용: 압축 내부 `Content/EssentialGreatSwordAnimationPack/`의 파일 508개 추가. 원래 에셋 경로를 유지했고 압축 원본과 크기 및 CRC 대조 완료.
- 주요 구성: `Animation/Sequence` 420개 파일, `Animation/BlendSpace` 56개 파일, 데모 메시·재질·블루프린트·맵 등.
- 제외 항목: 원본 프로젝트의 `Config/`, `.uproject`, 프로젝트 미리보기 이미지. 우리 프로젝트 설정에 병합하지 않음.
- 원본 프로젝트 정보: EngineAssociation `4.26`, ProjectVersion `1.01.2`. 현재 FAB 판매본과 같은 버전인지는 확인하지 않음.
- 적용 상태: 원본 애니메이션 420개와 블렌드스페이스 56개 로드 확인. Manny 검토용 변환본은 현재 총 184개이며 `Content/ApocalypseSurvival/Characters/Enemy/HumanoidBoss/Asset170/`에 배치했다. 같은 보스 폴더에 별도 게임플레이 복사본·몽타주·이동 블렌드스페이스를 생성해 체력별 B 자세 전환과 선택한 기본 공격·견제를 연결했다. 원본은 유지했다. 화면에서 재생 품질은 확인 전이며, 실제 연결 상태는 `Tools/HumanoidBoss/PHASE_IMPLEMENTATION.md`에 기록했다.

## 배포 및 출처 표기 시 확인할 항목

- 변환 이력: 최초 양손 중심 91개, 한손 자세 이동 관련 66개, 선택한 한손 공격·전환 피격 5개, 특수 패턴용 22개를 추가해 총 184개다. 특수 패턴 연결 상태는 `Tools/HumanoidBoss/SPECIAL_IMPLEMENTATION.md`에 기록했다. 실제 칼끝 끌기 표현은 화면 확인 전이다.

- `Content/EssentialGreatSwordAnimationPack/`는 확인 당시 Git의 추적되지 않은 변경사항으로 표시됐다. 실제 커밋·PR 포함 여부는 별도 확인해야 한다.
- 이 문서는 추가 이력이다. 라이선스 또는 구매 내역을 증명하지 않는다. 최종 출처 표기 전 정식 상품명·제작자·라이선스·크레딧 표기 요구사항을 확인한다.


## 2026-11-19 미사용 Asset170 정리

- 현재 사용하지 않는 모션 595개(AnimSequence 538개, BlendSpace/BlendSpace1D 56개, AnimBlueprint 1개)와 관련 데모 파일 14개, 총 609개를 `Content/FAB/HumanoidBossUnused/`로 이동했다.
- 원본 팩 미사용 파일은 `EssentialGreatSwordAnimationPack/`, 미사용 Manny 변환 모션은 `RetargetedAnimations/` 하위에 보관한다.
- 실제 보스의 모션·메시·재질 참조와 제작·자동검사에 필요한 파일은 기존 경로에 유지한다. 원본 팩 경로에 17개, Asset170/Animations에 71개가 남는다. 게임플레이용 복사 모션·몽타주는 보스 폴더에서 유지한다.
- `Content/FAB/`는 기존 .gitignore로 제외된다. 이번 이동 파일은 기존 Git 추적 파일이 아니었으며, 일반적인 Git 추가/커밋에 포함되지 않는다. 강제 추가는 하지 않는다.
- 이동 이력과 이동 전 백업은 로컬 `Saved/HumanoidArchiveMoved.json`, `Saved/HumanoidArchiveBackup/`에 보관한다. 이 정리는 사용 중인 Asset170의 출처 표기 필요성을 없애지 않는다.


### 초기 보스 에셋 추가 정리
- 2026-11-19: 이전 구현의 AnimBP, 이동 BlendSpace, 견제 및 돌진 GA·몽타주 등 미사용 20개를 `Content/FAB/HumanoidBossUnused/LegacyImplementation/`로 추가 이동했다. 기존 609개와 합쳐 629개를 보관한다. 제작·검사에 필요한 원본과 연결 에셋은 유지했다.


## Mechatitan 외형 적용 (2026-11-19)

- 사용자가 구매한 에셋의 원본 위치: `D:/Unreal/UE_project/MyProject/Content/Mechatitan`.
- 로컬 배치: `Content/FAB/Mechatitan/`, 62개 파일. 구매 원본 프로젝트는 변경하지 않았다.
- 사용 메시: `/Game/FAB/Mechatitan/Character/SK_Mechatitan`.
- 최종 적용은 원래 `SKEL_Mechatitan` Skeleton과 전용 리타겟 애니메이션을 사용한다. 뼈 이름이 같아도 손가락 기준 회전·길이가 달라 Manny Skeleton을 직접 공유하면 뒤틀리므로 해당 방식을 교체했다. 공유 Manny Skeleton과 원본 애니메이션 파일은 유지한다.
- Character/Materials/Textures의 참조를 원본 `/Game/Mechatitan/`에서 현재 `/Game/FAB/Mechatitan/` 경로로 해석해 저장했다. 원본 FAB 예제의 AnimBP나 공격 패턴을 보스에 덮어쓰지 않았다.
- BP_HumanoidBoss의 메시를 교체하고 이전 머티리얼 오버라이드를 비웠다. 기존 ABP_HumanoidGiant_Phases, 대검 소켓, 4.4배 메시 스케일, 반지름 140cm·반높이 400cm 캡슐과 패턴 설정은 유지한다.
- FAB 경로는 Git 제외 대상이다. 다른 PC에서도 이번에 정리된 `Content/FAB/Mechatitan` 폴더가 같은 위치에 있어야 한다. 원본 파일만 새 FAB 위치로 단순 복사하면 내부 경로 정리가 적용되지 않으므로, 제공된 폴더를 공유하거나 `ASHumanoidBoss -Mechatitan` 에셋 작업 명령을 실행한다.
- 적용 전 사본: 로컬 `Saved/MechatitanAppearanceBackup/`.
- 상품의 정확한 판매 페이지와 제작자 정보는 추후 출처 표기 시 구매 내역으로 확인한다.


## Post Apocalyptic Weapons - Saw Sword 적용 (2026-11-19)

- 상품명: Post Apocalyptic Weapons - Saw Sword. Fab listing ID: 8015db3e-60bd-44a1-8a91-3916f708f631.
- 원본 다운로드: Epic Games Launcher VaultCache/FabLibrary/Post_Apocalyptic_Weapons_-_Saw_Sword-8015db3e/fbx/sm_sawsword.fbx.
- 추가 파일: additional-files/textures_extracted의 2K/4K PBR 텍스처. 이번 적용에서는 2K BaseColor, Normal, Roughness, Metallic 4장을 사용했다.
- 배치: Content/FAB/Mechatitan/Weapons/SawSword. 모델은 SM_BossSawSword, 재질은 M_SawSword, 텍스처는 Textures/T_SawSword_*이다. 선택한 원본 PNG는 SourceTextures/2K에 보관한다.
- BP_HumanoidBoss의 Greatsword 컴포넌트에 연결했다. 손바닥 소켓 HandGrip_R와 NoCollision을 사용한다. 무기 길이 128.75cm(몸체 스케일 적용 전)를 유지하도록 배율 약 1.60693을 지정했다.
- FBX의 긴 축 +Z를 기존 무기 방향 +X에 맞추고, 모델 좌표 (7, 0, 15)cm의 감긴 손잡이 부분을 소켓 원점으로 맞췄다. 보스 몸체 스케일 4.4가 추가 적용된다.
- 구매 모델은 장식용 Static Mesh로만 교체했다. 공격 모션, 판정과 공격 범위는 변경하지 않았다.
- FAB 폴더는 Git 업로드 제외 대상이므로 팀원도 수정된 해당 폴더가 필요하다.
- 원본 FBX와 다운로드 텍스처는 변경하지 않았다. 보스 Blueprint 적용 전 백업: Saved/SawSwordBackup/BP_HumanoidBoss.uasset.


### Mechatitan 손가락 리타겟 보완 (2026-11-19)
- 원래 SKEL_Mechatitan의 손가락 기준 회전과 길이를 유지하도록 메시 Skeleton을 복구했다.
- 기존 Manny 보스 모션을 IK Retargeter로 변환했다. 모션·블렌드스페이스·몽타주 및 전용 AnimBP, 총 169개는 `Content/FAB/Mechatitan/BossRetarget/Final` 아래에 저장한다.
- BP_HumanoidBoss, 패턴 데이터와 기본공격 GA의 애니메이션 참조를 전용 복사본으로 교체했다. 원본 모션, 공유 Manny Skeleton 및 공격 타이밍 값은 유지한다.
- HandGrip_R는 Mechatitan Skeleton에서 손바닥 비율과 기준 축에 맞춰 생성했다. 공유 플레이어 소켓은 변경하지 않았다.
- 팀원은 수정된 FAB/Mechatitan 폴더 전체가 필요하다. FAB는 Git 제외 대상이므로 별도 전달한다.
- 적용 전 백업은 Saved/MechatitanFingerBackup, 최종 리타겟 매핑은 Saved/MechatitanRetargetReport.json에 기록했다. 중간 생성본은 Saved/MechatitanRetargetScratch로 분리했다.

- 2026-11-19 최종 손가락 동작: 기준 자세에 고정했던 처리를 취소하고, 전용 시퀀스 118개의 손가락 키를 고정 전 리타겟 모션 백업에서 복구했다. 손가락은 모션별로 원래 쥐고 펴는 자세를 사용한다. 손목·팔·몸통·다리의 키, 공격 시간과 사용자가 조정한 무기 위치는 유지한다. 다른 PC도 최신 FAB 폴더를 사용해야 한다.


## ImpactExplosionFX_VDB 및 Asset257 추가 (2026-11-19)

- 다운로드 원본: Downloads/ImpactExplosionFX_VDB.zip, Downloads/Asset257.rar. 원본 압축파일은 유지했다.
- ZIP 포함 폴더를 Content/FAB/ImpactExplosionFX_VDB(48개), Content/FAB/Spiders_LowPoly(108개), Content/FAB/Spiders_pack(52개)에 배치했다.
- Asset257의 Decay_Meshingun 폴더는 Content/FAB/Decay_Meshingun(1,548개)에 배치했다.
- 총 1,756개 파일, 22,135,405,990바이트. ZIP CRC 및 전체 추출 파일 경로·용량을 확인했다.
- 원본 /Game 경로 참조를 FAB 위치로 연결하는 PackageRedirects 4개를 DefaultEngine.ini에 추가했다.
- 포함된 VAT 데이터 및 렌더 설정에 필요한 AnimToTexture, MovieRenderPipeline 플러그인을 활성화했다.
- Development Editor Win64 빌드 통과. VDB, Niagara, 메시, 블루프린트, VAT 데이터, 에디터 유틸리티, 렌더 설정 등 대표 에셋 15개 로드 검사를 통과했다(오류·경고 0개). 전체 맵 실행 및 패키징 검사는 수행하지 않았다.
- FAB는 Git 제외 대상이므로 팀원에게 에셋 폴더를 별도 전달해야 한다. 기존 보스 외형·모션 연결은 변경하지 않았다.
- 로컬 검사 기록: Saved/FabIncomingImportReport.json, Saved/FabIncomingLoadReport.json, Saved/Logs/FabIncomingBuild.log, Saved/Logs/FabIncomingLoad.log.


### Decay_Meshingun 원본 교체 준비 (2026-11-19)
- 담당자 최적화본 재배포에 따라 Content/FAB/Decay_Meshingun의 기존 1,548개 파일(21,091,231,768바이트)을 콘텐츠에서 제외했다.
- 복구용 사본은 로컬 Saved/ReplacedExternalAssets/Decay_Meshingun_20261119에 보관한다. 다운로드 Asset257.rar는 변경하지 않았다.
- 최적화 재배포본은 아직 적용하지 않았다. 폭발 FX 및 함께 포함된 두 거미 에셋 폴더는 유지한다.

- 추가 삭제 요청: Decay_Meshingun 교체용 백업 폴더를 휴지통으로 이동했다. 자동 승인 검토가 영구 삭제 명령을 차단하여 복구 가능한 삭제로 처리했다. Downloads/Asset257.rar 및 다운로드 폴더 내 동명 파일은 확인 시점에 이미 없었다. 디스크 공간 확보는 휴지통을 비운 뒤 이루어진다.


### FAB 맵 최적화 세트 적용 (2026-11-19)
- 다운로드 원본: Downloads/FAB_maps_2026-11-19.zip. 압축 내부 FAB 폴더를 프로젝트 Content에 병합했다. Content/FAB/FAB 중첩 폴더는 만들지 않았다.
- 포함 폴더: Abandoned_City, Decay_Meshingun, JustBStudios, PostApocalypticDesert, PostCity, PostDistrict. 에셋 2,605개와 안내문 1개, 총 16,455,016,681바이트다.
- 신규 1,185개를 추가하고 기존과 CRC·크기가 같은 1,421개는 유지했다. 다른 내용으로 덮어쓴 기존 파일은 없다. 압축 CRC 및 추출 파일 크기를 검사했다.
- Decay_Meshingun은 사용 에셋 585개, 10,429,085,924바이트로 교체됐다. 기존 전체 팩 21,091,231,768바이트보다 약 10.7GB 작다. 이 세트는 맵 사용분만 포함하므로 전체 팩에 있던 다른 에셋은 포함하지 않는다.
- 기존 캐릭터·보스·이펙트 및 이 세트에 없는 기존 맵 에셋은 유지했다. 다운로드 ZIP은 유지했다.
- Development Editor Win64 빌드 및 6개 팩의 대표 에셋 18개 로드 검사를 통과했다. 전체 맵 실행이나 패키징 검사는 하지 않았다.
- 로컬 기록: Saved/FabMapsInstallReport.json, Saved/FabMapsLoadReport.json, Saved/Logs/FabMapsBuild.log, Saved/Logs/FabMapsLoad.log.
- 로드 검사 결과는 오류 0개, 경고 1개다. 기존 PostCity/BP_P_Building의 AddInstanceWorldSpace 구형 노드 경고이며 에셋 로드와 빌드는 통과했다.


### Mechatitan·Saw Sword 미사용 파일 정리 (2026-11-19)
- 현재 보스 BP, 정의 DA, 패턴 DA, StateTree에서 시작한 패키지 의존성 그래프와 다른 프로젝트 에셋의 참조를 확인했다. 기존 GA_HumanoidBoss_BasicMelee가 참조하는 호환 몽타주도 유지했다.
- 데모 맵·샘플 입력·비무장 모션·미사용 리타겟 복사본·제작용 IK/Control Rig 등 미사용 에셋 85개와 원본 FBX·PNG·썸네일·메타데이터 9개, 총 94개를 FAB에서 삭제했다. 삭제 파일은 휴지통으로 이동했다.
- 247개/332,609,156바이트에서 153개/261,449,815바이트로 축소했다. 감소량은 71,159,341바이트(약 21.4%)다. 남은 에셋의 SHA-256이 삭제 전과 모두 같음을 확인했다.
- 유지: 메시·스켈레톤·PhysicsAsset, 본체 재질·텍스처, 현재 연결 모션·AnimBP·BlendSpace, Saw Sword 메시·재질·2K 텍스처 4장. 재질 해상도나 전투 수치는 변경하지 않았다.
- 손가락 검사는 미사용 원본 복사 모션 대신 실제 기본공격에 연결된 MT_AM_Giant_1H_Attack_01_Clip0를 검사하도록 갱신했다.
- 공유할 최종 파일 목록: Tools/HumanoidBoss/mechatitan_runtime_assets.json. 팀원도 이 목록과 같은 최신 FAB/Mechatitan 폴더를 사용한다.
- 검증: Development Editor 빌드 및 거인 보스 자동검사 10개 통과. 로그는 Saved/Logs/MechatitanOptimizationBuild.log, MechatitanOptimizationTests.log. 상세 참조 분석·삭제 목록은 Saved/MechatitanOptimizationAudit.json, MechatitanOptimizationPlan.json, MechatitanOptimizationResult.json에 기록했다.
