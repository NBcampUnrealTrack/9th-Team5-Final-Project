#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "GameFramework/Actor.h"
#include "MassActorPoolableInterface.h"
#include "Mass/Monster/Data/ASMassMonsterTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "ASMassMonsterSkeletalPresentationActor.generated.h"

class UAnimSequence;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class USceneComponent;
class USkeletalMeshComponent;
struct FASMassMonsterRangedConfigFragment;

/**
 * Mass Entity의 근거리 외형만 담당하는 풀링 Actor.
 * AI, 충돌, 체력, 공격 판정, 복제를 소유하지 않는다.
 */
UCLASS(NotBlueprintable)
class APOCALYPSESURVIVAL_API AASMassMonsterSkeletalPresentationActor final
	: public AActor
	, public IMassActorPoolableInterface
{
	GENERATED_BODY()

public:
	AASMassMonsterSkeletalPresentationActor();

	void ApplyConfiguration(const FASMassMonsterPresentationConfigFragment& Config);
	void UpdatePresentation(
		const FASMassMonsterPresentationConfigFragment& Config,
		EASMassMonsterState BehaviorState,
		EASMassMonsterAttackState AttackState,
		uint8 AttackSequence,
		double AttackStartServerTimeSeconds,
		EASResolvedHitReaction HitReaction,
		uint8 HitReactionSequence,
		float CurrentHealth,
		bool bDead,
		const FVector& EntityLocation,
		double CurrentServerTimeSeconds,
		float DeltaTime,
		const FASMassMonsterVATPlaybackFragment* VATPlayback);

	void PreparePresentationPose();
	bool IsVisualReady() const;
	void SetPresentationVisible(bool bVisible);
	void UpdateRangedCharge(const FASMassMonsterRangedConfigFragment* Config, uint8 AttackSequence,
		float ElapsedSeconds, bool bCharging);
	UNiagaraComponent* TakeRangedCharge(uint8 AttackSequence);

	virtual bool CanBePooled_Implementation() override;
	virtual void PrepareForPooling_Implementation() override;
	virtual void PrepareForGame_Implementation() override;

protected:
	virtual void PostInitializeComponents() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EAnimationState : uint8
	{
		None,
		Idle,
		Walk,
		Attack,
		Dead
	};

	void ApplyVATPlayback(const FASMassMonsterPresentationConfigFragment& Config,
		const FASMassMonsterVATPlaybackFragment& Playback);
	void SetEnrageAmount(float Amount);
	void PlayState(EAnimationState NewState);
	void EvaluatePresentationPose();
	void ResetPresentationState();

	UPROPERTY(VisibleAnywhere, Category = "Presentation")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Presentation")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> IdleAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> WalkAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> AttackAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> DeathAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> RangedCharge;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> MaterialOverride;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> EnrageMaterials;

	EAnimationState CurrentAnimationState = EAnimationState::None;
	FVector PreviousEntityLocation = FVector::ZeroVector;
	float AttackTimeRemaining = 0.0f;
	float HitFlashTimeRemaining = 0.0f;
	float WalkSpeedThreshold = 10.0f;
	float HitFlashDuration = 0.12f;
	FName ColorParameter = TEXT("Color");
	FName EnrageParameter;
	FLinearColor BaseColor = FLinearColor::White;
	FLinearColor HitFlashColor = FLinearColor(1.0f, 0.03f, 0.03f, 1.0f);
	uint8 PreviousAttackSequence = 0;
	uint8 RangedChargeAttackSequence = 0;
	uint8 PreviousHitReactionSequence = 0;
	float PreviousHealth = 0.0f;
	bool bHasPreviousEntityLocation = false;
	bool bHasAttackSequence = false;
	bool bHasHitReactionSequence = false;
	bool bHasPreviousHealth = false;
	bool bVisualConfigured = false;
	bool bHasPreparedPose = false;
};
