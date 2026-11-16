#pragma once

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Components/ActorComponent.h"
#include "ASAnimNotifyState_BossSpiderMeleeSlash.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UASAnimNotifyState_BossSpiderMeleeSlash;

/** Samples the final evaluated pose. Each attack instance owns its own world-space paths. */
UCLASS(NotBlueprintable)
class UASBossSpiderMeleeSlashPlayback : public UActorComponent
{
	GENERATED_BODY()

public:
	UASBossSpiderMeleeSlashPlayback();
	bool Start(USkeletalMeshComponent& InMesh, const UASAnimNotifyState_BossSpiderMeleeSlash& InNotify,
		const UAnimSequenceBase& Animation, const FAnimNotifyEventReference& EventReference);
	bool Matches(const USkeletalMeshComponent& InMesh, int32 InNotifyInstanceID) const;
	void SetAnimationTime(float NewTime);
	void Finish(bool bReachedEnd);

private:
	struct FPathSample
	{
		float Time;
		FVector Position;
	};

	struct FFootPath
	{
		FName TipBone;
		TArray<FPathSample, TInlineAllocator<40>> AuthoredSamples;
		TArray<FVector, TInlineAllocator<40>> WorldPoints;
		int32 PeakIndex = INDEX_NONE;
		int32 EndIndex = INDEX_NONE;
		int32 NextIndex = INDEX_NONE;
		FVector Origin = FVector::ZeroVector;
		FVector PreviousPoseOffset = FVector::ZeroVector;
		FTransform PreviousMeshTransform;
		float PreviousSampleTime = 0.0f;
		bool bHasPreviousPose = false;
		TWeakObjectPtr<UDynamicMeshComponent> MeshComponent;
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
	};

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	bool BuildAuthoredPath(FFootPath& Path, const UAnimSequenceBase& Animation, const FAnimNotifyEvent& NotifyEvent);
	void UpdateFoot(FFootPath& Path, const USkeletalMeshComponent& MeshComponent);
	void DrawFoot(FFootPath& Path, TConstArrayView<FVector> Points);

	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY(Transient)
	TObjectPtr<const UASAnimNotifyState_BossSpiderMeleeSlash> Notify;
	FFootPath LeftPath;
	FFootPath RightPath;
	float AnimationTime = 0.0f;
	float LingerTime = 0.0f;
	int32 NotifyInstanceID = INDEX_NONE;
	bool bEnding = false;
	bool bFading = false;
};

UCLASS(meta = (DisplayName = "Boss Spider Melee Slash"))
class APOCALYPSESURVIVAL_API UASAnimNotifyState_BossSpiderMeleeSlash : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UASAnimNotifyState_BossSpiderMeleeSlash();
	virtual FString GetNotifyName_Implementation() const override;
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

private:
	friend class UASBossSpiderMeleeSlashPlayback;

	UPROPERTY(EditAnywhere, Category = "Slash")
	TObjectPtr<UMaterialInterface> SlashMaterial;

	UPROPERTY(EditAnywhere, Category = "Slash")
	FName LeftTipBone = TEXT("galo_left_3");

	UPROPERTY(EditAnywhere, Category = "Slash")
	FName RightTipBone = TEXT("galo_right_3");

	/** Mesh depth along the normal to the motion plane. */
	UPROPERTY(EditAnywhere, Category = "Slash", meta = (ClampMin = "0.1"))
	float DepthScale = 1.6f;
};
