#pragma once

#include "CoreMinimal.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "Mass/EntityHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASZoneSpawnSubsystem.generated.h"

class AASFogOfWarManager;
class AASMapZone;
class AASMonsterCharacter;
class UASSpawnDefinition;

/** 서버의 낮 필드, 캠프와 밤 웨이브 생성을 관리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneSpawnSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 스폰 정의 검증을 통과해 기존 스폰 경로 대신 구역 스폰이 활성화되었는지 반환한다. */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	bool IsActive() const { return SpawnDefinition != nullptr; }

	/** 첫 호출에서 활성화를 결정한다. GameMode는 비활성 상태에서도 호출한다. */
	void HandleDayStarted(int32 Day);

	void HandleNightStarted(int32 Day);

	void HandleNightEnded();

	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	bool IsNightSpawnFinished() const;

	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	void GetAliveWaveMonsterLocations(TArray<FVector>& Out) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Spawn")
	void StopAll();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Spawn")
	void SettleCampDeaths();

	void GetAliveCampMonsterLocations(TArray<FVector>& Out) const;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	enum class EPackRole : uint8
	{
		Field,
		Camp,
		Wave
	};

	struct FPackMember
	{
		TWeakObjectPtr<AASMonsterCharacter> Actor;
		FMassEntityHandle Entity;
		bool bDeathHandled = false;
	};

	struct FSpawnPack
	{
		TWeakObjectPtr<AASMapZone> Zone;
		int32 PointIndex = INDEX_NONE;
		TArray<FPackMember> Members;
	};

	struct FFieldPack
	{
		FSpawnPack Pack;
		double LastDeathTime = -1.0;
		double OutsideSince = -1.0;
	};

	struct FCamp
	{
		TWeakObjectPtr<AASMapZone> Zone;
		TArray<FTransform> Anchors;
		const FASZoneCampRow* Row = nullptr;
		FSpawnPack Pack;
		int32 PendingGroupIndex = INDEX_NONE;
		double SpawnAt = -1.0;
		bool bScheduled = false;
		bool bDataWarningLogged = false;
	};

	void Activate();
	void GatherCamps();
	void SettleCampDeathsInternal(bool bNight);
	void SpawnDayCycle();
	void UpdateFieldPacks();
	void SpawnDueCamps();
	void SpawnWaveTick();
	void StopWave();
	const FASMonsterSpawnGroupDataRow* FindSpawnGroup(int32 GroupIndex, bool bWarnIfMissing = true) const;
	FSpawnPack SpawnUnits(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units,
		TArrayView<const FTransform> AnchorPoints, const FASZoneSpawnSettings& Settings,
		EPackRole Role, TArray<FVector>* BatchLocations = nullptr);
	bool GetAliveMemberLocation(const FPackMember& Member, FVector& Out) const;
	bool IsMassDeathPending(const FPackMember& Member) const;
	void GetAlivePackLocations(const FSpawnPack& Pack, TArray<FVector>& Out) const;
	bool HasLivingMembers(const FSpawnPack& Pack) const;
	void DestroyPack(FSpawnPack& Pack);
	bool IsDay() const;
	bool IsNight() const;
	bool IsSeen(const FVector& Location) const;
	bool GetZoneDanger(FName ZoneId, int32& OutDanger) const;
	TArray<FVector> GetLivingPlayerLocations() const;

	UPROPERTY(Transient)
	TObjectPtr<UASSpawnDefinition> SpawnDefinition;

	bool bActivationAttempted = false;
	bool bRunning = false;
	FRandomStream Random;
	FTimerHandle DaySpawnTimer;
	FTimerHandle WaveSpawnTimer;
	TArray<FASMonsterSpawnGroupUnitEntry> PendingWaveUnits;
	int32 WaveChunk = 0;
	int32 WaveDue = 0;
	FSpawnPack WavePack;
	mutable TWeakObjectPtr<AASFogOfWarManager> FogOfWarManager;
	TArray<FFieldPack> FieldPacks;
	TMap<int32, FCamp> Camps;
};
