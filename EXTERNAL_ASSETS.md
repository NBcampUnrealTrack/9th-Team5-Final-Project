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
