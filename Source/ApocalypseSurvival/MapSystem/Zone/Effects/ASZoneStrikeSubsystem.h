#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASZoneStrikeSubsystem.generated.h"

class AASZoneStrikeMarker;
class APawn;
class UASMapStateComponent;
class UASZoneEffectDefinition;
struct FASZoneStrikeSettings;

/** 서버에서 플레이어별 낙뢰 예고와 구역별 타격을 처리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneStrikeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void Update(const UASZoneEffectDefinition& Definition, const UASMapStateComponent& State,
		TConstArrayView<FASZoneEventState> Events, double ServerTime);
	void Reset();

private:
	friend class FASZoneStrikeScheduleTest;

	struct FCooldown
	{
		FASZoneEventState Event;
		double NextMarkTime = 0.0;

		bool CanMark(const FASZoneEventState& Current, double ServerTime) const
		{
			return Current.ZoneId != Event.ZoneId || Current.EventId != Event.EventId
				|| Current.StartServerTime != Event.StartServerTime || ServerTime >= NextMarkTime;
		}
	};

	struct FPendingStrike
	{
		TWeakObjectPtr<AASZoneStrikeMarker> Marker;
		FName ZoneId;
		double StrikeTime = 0.0;
	};

	void RefreshPlayers(double ServerTime);
	void OnWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaTime);
	void ProcessDue(double ServerTime);
	void Strike(const FPendingStrike& PendingStrike);
	TArray<FVector_NetQuantize> ApplyStrikeDamage(
		const FVector& Origin, const FASZoneStrikeSettings& Settings, FName ZoneId);
	AASZoneStrikeMarker* PlaceMarker(const APawn& Pawn, const FASZoneStrikeSettings& Settings,
		double StartTime, double StrikeTime);

	TWeakObjectPtr<const UASZoneEffectDefinition> EffectDefinition;
	TWeakObjectPtr<const UASMapStateComponent> MapState;
	TMap<FName, FASZoneEventState> ActiveZones;
	TMap<TWeakObjectPtr<APawn>, FCooldown> Cooldowns;
	TArray<FPendingStrike> Pending;
	TArray<TWeakObjectPtr<AASZoneStrikeMarker>> RetiringMarkers;
	int32 MatchId = INDEX_NONE;
	double NextWakeTime = TNumericLimits<double>::Max();
	bool bResolving = false;
};
