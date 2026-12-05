#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Vision/ASVisionTypes.h"
#include "ASFogOfWarManager.generated.h"

class UASVisionDefinition;
class UASFogDisplayComponent;
class UASVisibilityComponent;
class UASVisionSourceComponent;
class UTexture2D;
struct FASFogMaterialState;

/**
 * 팀 시야와 탐색 영역 추적.
 *
 * 서버: 모든 UASVisibilityComponent를 각 팀의 시야 소스에 대해
 * UpdateHz로 평가한다 (원형 반경, 선택적 ASVisionWall 차폐, 수풀,
 * 공격 노출). 결과는 팀 마스크로 복제한다.
 *
 * 로컬 플레이어가 있는 모든 머신: 로컬 팀의 현재 시야를
 * CPU 마스크에 그린다 (활성화 시 부채꼴 광선으로 벽 차폐 반영). 탐색
 * 마스크를 누적하고 둘을 하나의 텍스처에 업로드한다. 탐색 데이터는 지형만
 * 유지한다. 적 위치는 저장하지 않는다.
 *
 * 시야 설정 컴포넌트(UASVisionSetupComponent)가 스폰하거나 (복제, 항상 관련 있음) 레벨에 배치한다.
 * 이 액터는 공유 구역 상태를 변경하지 않는다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASFogOfWarManager : public AActor
{
	GENERATED_BODY()

public:
	AASFogOfWarManager();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 스폰한 쪽에서 지정하거나 레벨에 배치된 매니저에서 설정한다. */
	UPROPERTY(EditAnywhere, Replicated, Category = "Vision")
	TObjectPtr<UASVisionDefinition> VisionDefinition;

	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	UASVisionDefinition* GetVisionDefinition() const { return VisionDefinition; }

	/** 서버 전용. 맵 상태와 독립적으로 시야 설정을 연결한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Vision")
	void ServerSetVisionDefinition(UASVisionDefinition* InVisionDefinition);

	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	bool IsWallOcclusionEnabled() const { return bWallOcclusionEnabled; }

	/** 서버 공유 옵션. 탐색 영역은 유지하고 다음 시야 평가부터 적용한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Vision")
	void SetWallOcclusionEnabled(bool bEnabled);

	bool IsDebugMapRevealed() const { return bDebugMapRevealed; }
	void SetDebugMapRevealed(bool bEnabled);

	/** 서버 전용. 기본 보간 시간으로 전환하며 즉시 적용할 수도 있다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Vision")
	void SetNight(bool bNight, bool bImmediate = false);

	/** 서버 전용. 현재 밤 비율에서 새 목표까지 지정한 시간 동안 전환한다. */
	void SetNight(bool bNight, bool bImmediate, float BlendSeconds);

	/** 복제된 전환 상태로 평가한 현재 밤 비율 (0: 낮, 1: 밤). */
	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	float GetNightAlpha() const;

	/** 서버에서 모든 머신의 탐색 데이터를 초기화한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Vision")
	void ResetExploredForAllPlayers();

	/**
	 * B는 현재 로컬 팀 논리 시야(0/255), A는 페이드된 팀 시야 안개 알파다.
	 * G는 A에 로컬 플레이어 주변의 확장 표시 시야를 더하고,
	 * R은 A에서 로컬 플레이어 주변의 자기 시야를 제외해 팀원 시야만 반영한다.
	 */
	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	UTexture2D* GetFogTexture() const;

	/** FogTexture와 맵 좌표계, 로컬 마스크 준비 상태를 렌더링 시스템에 제공한다. */
	FASFogMaterialState GetFogMaterialState() const;

	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	bool IsLocationExplored(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	bool IsLocationVisibleLocally(const FVector& Location) const;

	/** 적 마커에는 수신자에게 공유된 시야를 적용한다. 서버 팀 가시성은 전투에서 그대로 사용한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Vision")
	bool IsTargetVisibleOnLocalMap(const UASVisibilityComponent* Target) const;

	/** 수풀 안의 위치가 같은 수풀의 모든 로컬 팀 시야 소스 반경 밖이면 은폐된다. */
	bool IsLocationConcealedByBushLocally(const FVector& Location) const;

	/** 현재 로컬 팀 시야 주변의 Mass ISM 유지 Buffer에 위치하는지 반환한다. */
	bool IsLocationInLocalVisionBuffer(const FVector& Location) const;

	/** 스폰 판정용. 디버그 맵 공개와 무관하게 실제 시야 버퍼를 사용한다. */
	bool IsLocationSeenForSpawning(const FVector& Location) const;

	/** 로컬 팀의 현재 시야 마스크가 준비됐는지 반환한다. 로컬 표시 전용 시스템에서 사용한다. */
	bool HasLocalVisionMask() const;

	/** 이 머신의 탐색 데이터를 지운다. */
	UFUNCTION(BlueprintCallable, Category = "AS|Vision")
	void ResetExplored();

	/** 서버 전용. 등록된 모든 대상의 팀별 가시성을 평가해 복제한다. 시야 갱신 타이머가 호출한다. */
	void ServerEvaluateVisibility();

	/** 시야 트레이스 시작 위치(액터 위치 + TraceHeightOffset). 서버 판정과 로컬 안개가 같은 값을 쓴다. */
	FVector GetTraceLocation(const AActor* Actor) const;

	/** 시야 벽 채널로 트레이스한다. 로컬 안개의 부채꼴 광선에 쓴다. */
	bool TraceVisionWall(FHitResult& Hit, const FVector& From, const FVector& To, const AActor* IgnoreActor) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void UpdateVision();
	bool EnsureConfigured(bool bLogMissingDefinition = false);
	int32 AutoAttachVisionComponents(AActor* Actor);
	void MarkFogExemptActor(AActor* Actor);
	bool CanSourceSeeTarget(const UASVisionSourceComponent* Source, const UASVisibilityComponent* Target,
		FName SourceBush, TOptional<FName>& TargetBush, double ServerTime, bool bWallOcclusion, float NightAlpha) const;
	bool IsBlockedByWall(const FVector& From, const FVector& To, const AActor* IgnoreA, const AActor* IgnoreB) const;
	ECollisionChannel GetVisionWallChannel() const;

	UFUNCTION()
	void OnRep_DebugMapRevealed();

	UFUNCTION()
	void OnRep_ExploredResetCount();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASFogDisplayComponent> FogDisplayComponent;

	UPROPERTY(Replicated)
	bool bWallOcclusionEnabled = true;

	UPROPERTY(ReplicatedUsing = OnRep_DebugMapRevealed)
	bool bDebugMapRevealed = false;

	/** 늦게 참여한 클라이언트도 서버 시간으로 현재 전환 위치를 계산한다. */
	UPROPERTY(Replicated)
	FASVisionNightBlend NightBlend;

	UPROPERTY(ReplicatedUsing = OnRep_ExploredResetCount)
	int32 ExploredResetCount = 0;

	struct FLocalTeamVisionSource
	{
		FVector Location;
		float Radius;
		TWeakObjectPtr<const AActor> Owner;
	};

	mutable TArray<FLocalTeamVisionSource> LocalTeamVisionSources;
	mutable uint64 LocalTeamVisionSourcesFrame = MAX_uint64;
	mutable uint64 MapSharedVisionFrame = MAX_uint64;
	mutable bool bHasJammedSharedVisionSource = false;

	struct FLocalTeamBushSource
	{
		FVector2D Location;
		float Radius;
	};

	mutable TMap<FName, TArray<FLocalTeamBushSource>> LocalTeamBushSources;
	mutable uint64 LocalTeamBushSourcesFrame = MAX_uint64;
	TWeakObjectPtr<UASVisionDefinition> LastValidatedVisionDefinition;
	bool bHasAppliedVisionDefinition = false;
	bool bDuplicateManager = false;
	bool bWallOcclusionInitialized = false;
	bool bConfigurationErrorLogged = false;
	bool bAutoAttachInitialized = false;
	FDelegateHandle ActorSpawnedDelegateHandle;
	bool bFogExemptInitialized = false;
	FDelegateHandle FogExemptSpawnedHandle;
	float ActiveInterval = 0.0f;
	FTimerHandle VisionTimerHandle;
};
