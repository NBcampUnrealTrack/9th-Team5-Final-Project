#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ASMassMonsterGroundHeightProcessor.generated.h"

/**
 * Mass 몬스터의 높이를 몬스터 네비메시의 실제 바닥 높이(디테일 메시)에 맞춘다.
 *
 * 엔진의 UMassNavigationSmoothHeightProcessor는 MoveTarget.Center의 높이를 따라간다. 경로 이동에서 그 점은
 * 네비메시 폴리곤 경계(코리더 포털) 사이를 직선으로 이은 선 위에 있으므로, 볼록한 비탈(강둑 어깨, 언덕 마루)에서는
 * 몸이 땅속으로 들어가고 오목한 곳에서는 뜬다. 막혀서 제자리에 선 몸도 앞쪽 목표점의 높이로 계속 내려간다
 * (2026-12-06 도시2 강둑: 둑 위 거미가 1.48 m 땅속에 묻혔고, Crowd Solver가 그 높이 ±60 cm에서 바닥을 찾지 못해 3분 넘게 갇혔다).
 * Crowd Flow 이동은 MoveTarget.Center를 현재 위치로 두므로 비탈에서도 높이가 그대로 멈춘다.
 * 이 프로세서는 그 뒤에 실행되어, 살아 있는 몬스터(Off LOD 아님)의 높이를 발밑 네비메시 높이로 바꾼다.
 * 공격 동작(Animate) 중도 포함한다: 돌진과 넉백은 몸을 수평으로만 옮겨서 비탈에서 땅속이나 공중으로 갔다.
 * 발밑 30 cm 안에 네비메시가 없으면(돌진이 네비메시 밖으로 데려간 몸) 6 m 안의 가장 가까운 네비메시 위로 되돌린다.
 * 끄기: as.Mass.GroundHeight 0
 * 비용: 지난번 맞춘 뒤 움직이지 않은 몬스터는 건너뛰고 16프레임마다 한 번만 다시 본다(대부분 제자리에 서 있다).
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterGroundHeightProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UASMassMonsterGroundHeightProcessor();

protected:
	// 몬스터는 게임 도중에 생기므로, 시작할 때 대상이 없다고 이 프로세서가 빠지면 안 된다.
	virtual bool ShouldAllowQueryBasedPruning(bool) const override { return false; }
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;

	/** 엔티티 번호별로 마지막에 높이를 맞춘 위치. 그 뒤로 아무도 옮기지 않은 몬스터(제자리에 선 몬스터)는 다시 찾지 않는다. */
	TArray<FVector> LastFixedLocations;
};
