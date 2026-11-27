#include "Core/Framework/ASClickMoveGoal.h"

#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "NavigationData.h"
#include "NavigationSystem.h"

DEFINE_LOG_CATEGORY(LogASClickMove);

namespace ASClickMove
{
namespace
{
	// 클릭 지점을 "그 자리"로 인정하는 수평 범위(cm). 내비메시 가장자리를 살짝 벗어난 클릭을 흡수한다.
	constexpr float ExactSnapRadius = 25.0f;

	// 걸을 수 없는 곳을 클릭했을 때 가장 가까운 내비메시 지점을 찾는 수평 범위(cm). 작은 범위부터 넓힌다.
	// 작은 범위부터 보는 이유: 큰 범위 한 번이면 엔진이 일부 폴리곤만 보고 더 먼 지점을 고를 수 있다.
	constexpr float NearestSearchRadii[] = {100.0f, 300.0f, 800.0f, 2000.0f};

	// 층이 하나뿐이라 수직 범위는 바닥의 작은 높낮이(경사, 턱)만 덮으면 된다.
	constexpr float VerticalExtent = 150.0f;

	bool ProjectToNavigation(const ANavigationData& NavData, const FSharedConstNavQueryFilter& Filter,
		const AController& Querier, const FVector& Point, float HorizontalRadius, FNavLocation& OutLocation)
	{
		return NavData.ProjectPoint(Point, OutLocation, FVector(HorizontalRadius, HorizontalRadius, VerticalExtent),
			Filter, &Querier);
	}
}

bool ResolveGoal(const ACharacter& Character, const AController& Querier, const FVector& Click, FGoal& OutGoal)
{
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character.GetWorld());
	if (!NavSys || Click.ContainsNaN())
	{
		return false;
	}

	// 플레이어 캡슐 크기에 맞는 내비 데이터를 고른다(플레이어 전용 에이전트가 설정돼 있으면 그것).
	const FVector Feet = Character.GetNavAgentLocation();
	const ANavigationData* NavData = NavSys->GetNavDataForProps(Character.GetNavAgentPropertiesRef(), Feet);
	if (!NavData)
	{
		return false;
	}
	const FSharedConstNavQueryFilter Filter = NavData->GetDefaultQueryFilter();

	// 1) 클릭 지점 자체가 걸을 수 있는 곳인가
	FNavLocation Target;
	bool bAdjusted = false;
	if (!ProjectToNavigation(*NavData, Filter, Querier, Click, ExactSnapRadius, Target))
	{
		// 2) 아니면 클릭 지점에서 가장 가까운 걸을 수 있는 곳
		bAdjusted = true;
		bool bFound = false;
		for (const float Radius : NearestSearchRadii)
		{
			if (ProjectToNavigation(*NavData, Filter, Querier, Click, Radius, Target))
			{
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			UE_LOG(LogASClickMove, Verbose, TEXT("ResolveGoal: no navigation near click %s"), *Click.ToCompactString());
			return false;
		}
	}

	// 3) 길을 찾는다. 끝까지 못 가면 부분 경로의 끝(갈 수 있는 곳 중 목표에 가장 가까운 곳)이 목적지가 된다.
	FPathFindingQuery Query(&Querier, *NavData, Feet, Target.Location, Filter);
	Query.SetNavAgentProperties(Character.GetNavAgentPropertiesRef());
	Query.SetAllowPartialPaths(true);
	FPathFindingResult Result = NavSys->FindPathSync(Query);
	if (!Result.IsSuccessful() || !Result.Path.IsValid() || Result.Path->GetPathPoints().Num() < 2)
	{
		UE_LOG(LogASClickMove, Verbose, TEXT("ResolveGoal: no path from %s to %s"),
			*Feet.ToCompactString(), *Target.Location.ToCompactString());
		return false;
	}

	// 내비메시 밖에서 시작한 경우, 모서리를 가로지르지 않도록 먼저 투영된 출발점까지 이동한다.
	TArray<FNavPathPoint>& PathPoints = Result.Path->GetPathPoints();
	if (FVector::DistSquared2D(Feet, PathPoints[0].Location) > FMath::Square(2.0))
	{
		PathPoints.Insert(FNavPathPoint(Feet), 0);
	}

	// 지형이 바뀌면(문이 열리고 닫힘 등) 엔진이 경로를 다시 계산하게 한다.
	Result.Path->EnableRecalculationOnInvalidation(true);

	OutGoal.Location = Result.Path->GetEndLocation();
	OutGoal.Path = Result.Path;
	OutGoal.bAdjusted = bAdjusted || Result.Path->IsPartial();
	return true;
}
}
