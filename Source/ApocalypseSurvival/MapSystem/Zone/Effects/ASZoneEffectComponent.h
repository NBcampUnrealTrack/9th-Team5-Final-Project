#pragma once

#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "Components/ActorComponent.h"
#include "Core/Framework/ASGameTypes.h"
#include "GameplayEffect.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "Math/RandomStream.h"
#include "ASZoneEffectComponent.generated.h"

class AASGameState;
class APawn;
class UAbilitySystemComponent;
class UASMapStateComponent;
class UGameplayEffect;

/** GameMode에 추가하는 서버 전용 구역 효과 컴포넌트. */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASZoneEffectComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASZoneEffectComponent();

	/** BeginPlay에서 맵 정의의 구역 효과 정의를 가져온다. */
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Zone Effects")
	TObjectPtr<UASZoneEffectDefinition> ZoneEffectDefinition;

	/** 이 컴포넌트가 Actor의 ASC에 적용한 위험도. 효과가 없으면 0이다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map|Zone Effects")
	int32 GetAppliedDangerLevel(const AActor* Actor) const;

	/** 활성 구역 추가 효과의 ZoneId. 효과가 없으면 NAME_None이다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map|Zone Effects")
	FName GetAppliedZoneEffectZone(const AActor* Actor) const;

	/** 서버/호스트 콘솔에서 추적 중인 효과를 출력한다. */
	void DumpState() const;

#if !UE_BUILD_SHIPPING
	/** 서버의 현재 일정에서 지정한 구역 이벤트를 시작하거나 교체한다. */
	bool StartDebugZoneEvent(FName EventId, FName ZoneId, float WarningSeconds, TOptional<float> DurationSeconds);
	/** 경고 중이거나 진행 중인 구역 이벤트를 지금 끝낸다. ZoneId가 None이면 모든 구역. 끝낸 수를 돌려주고, 경기 중이 아니면 INDEX_NONE. */
	int32 StopDebugZoneEvents(FName ZoneId);
	void SetDebugRadiation(float Value);
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class FASZoneEventScheduleTest;

	/** 기본 효과는 ZoneId가 NAME_None이다. */
	struct FEffectSlotKey
	{
		FName ZoneId;
		TSubclassOf<UGameplayEffect> Effect;

		bool operator==(const FEffectSlotKey& Other) const
		{
			return ZoneId == Other.ZoneId && Effect == Other.Effect;
		}

		friend uint32 GetTypeHash(const FEffectSlotKey& Key)
		{
			return HashCombineFast(GetTypeHash(Key.ZoneId), GetTypeHash(Key.Effect));
		}
	};

	struct FEffectSlot
	{
		EASZoneEffectTarget Target = EASZoneEffectTarget::All;
		int32 DangerLevel = 0;
		FActiveGameplayEffectHandle Handle;
	};

	struct FEntry
	{
		TWeakObjectPtr<APawn> Pawn;
		TMap<FEffectSlotKey, FEffectSlot> Slots;
	};

	struct FRadiationState
	{
		TWeakObjectPtr<const APawn> Pawn;
		FActiveGameplayEffectHandle DamageHandle;
		float LastDamageMagnitude = 0.0f;
	};

	void UpdateEffects();
	void EnsureRadiationAttributeSet(UAbilitySystemComponent* ASC);
	void UpdateRadiation(UAbilitySystemComponent* ASC, FRadiationState& RadiationState, bool bGaining, float Elapsed);
	static void RemoveRadiationDamage(UAbilitySystemComponent* ASC, FRadiationState& RadiationState);
	static void ResetRadiation(UAbilitySystemComponent* ASC, FRadiationState& RadiationState);
	void BindMapState(UASMapStateComponent* NewMapState);
	void WarnUnknownZoneRows();
	bool CanRunZoneEvents(const AASGameState& GameState) const;
	void UpdateZoneEvents(UASMapStateComponent& State, const AASGameState& GameState, double ServerTime);
	void ResetZoneEvents();
	FActiveGameplayEffectHandle ApplyEffect(UAbilitySystemComponent* ASC,
		const FASZoneEffectGroup& Rows, int32 DangerLevel);
	void SyncSlot(UAbilitySystemComponent* ASC, FEffectSlot& Slot,
		const FASZoneEffectGroup& Rows, int32 DangerLevel);
	void RemoveSlot(UAbilitySystemComponent* ASC, FEffectSlot& Slot);
	void ReleaseEntry(UAbilitySystemComponent* ASC, FEntry& Entry);
	void RemoveEntry(UAbilitySystemComponent* ASC);
	void RemoveAllEffects();

	UFUNCTION()
	void HandleMapStateUpdated();

	UFUNCTION()
	void HandleMatchReset();

	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FEntry> Entries;
	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FRadiationState> RadiationStates;
	TOptional<double> LastRadiationUpdateTime;
	TWeakObjectPtr<UASMapStateComponent> MapState;
	TArray<FASZoneEventState> ZoneEvents;
	FRandomStream ZoneEventRandom;
	int32 ZoneEventMatchId = INDEX_NONE;
	int32 ZoneEventDay = INDEX_NONE;
	EGamePhase ZoneEventPhase = EGamePhase::Ready;
	double ZoneEventPhaseStart = 0.0;
	bool bZoneEventSlotUsed = false;
	FTimerHandle UpdateTimer;
	bool bUsesRadiation = false;
	bool bRunning = false;
	bool bUpdating = false;
	bool bCheckedZoneRows = false;
};
