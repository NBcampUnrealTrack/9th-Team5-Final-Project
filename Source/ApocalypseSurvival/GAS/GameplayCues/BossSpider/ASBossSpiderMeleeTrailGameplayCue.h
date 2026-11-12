#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Actor.h"
#include "ASBossSpiderMeleeTrailGameplayCue.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class USkeletalMeshComponent;

/** 패턴별로 지정한 보스 스파이더 공격 부위의 이동 궤적을 그리는 Ribbon Cue다. Gameplay 판정을 소유하지 않는다. */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API AASBossSpiderMeleeTrailGameplayCue : public AGameplayCueNotify_Actor
{
	GENERATED_BODY()

public:
	AASBossSpiderMeleeTrailGameplayCue();
	virtual void Tick(float DeltaSeconds) override;

	virtual bool OnActive_Implementation(AActor* MyTarget,
		const FGameplayCueParameters& Parameters) override;
	virtual bool WhileActive_Implementation(AActor* MyTarget,
		const FGameplayCueParameters& Parameters) override;
	virtual bool OnRemove_Implementation(AActor* MyTarget,
		const FGameplayCueParameters& Parameters) override;
	virtual bool Recycle() override;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail")
	TObjectPtr<UNiagaraSystem> TrailSystem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment")
	FName LeftAttachPoint = TEXT("galo_left_3");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment")
	FName RightAttachPoint = TEXT("galo_right_3");

	/** 한 점의 경로가 아니라 Start-End 구간 전체가 쓸고 간 면을 만든다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span")
	bool bUseAttachmentSpan = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span",
		meta = (EditCondition = "bUseAttachmentSpan"))
	FName LeftSpanStartPoint = TEXT("galo_left_1");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span",
		meta = (EditCondition = "bUseAttachmentSpan"))
	FName LeftSpanEndPoint = TEXT("galo_left_3");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span",
		meta = (EditCondition = "bUseAttachmentSpan"))
	FName RightSpanStartPoint = TEXT("galo_right_1");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span",
		meta = (EditCondition = "bUseAttachmentSpan"))
	FName RightSpanEndPoint = TEXT("galo_right_3");

	/** 실제 Start-End 길이에 곱할 Ribbon 폭 배율이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Attachment Span",
		meta = (EditCondition = "bUseAttachmentSpan", ClampMin = "0.1"))
	float SpanWidthScale = 1.05f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Tuning")
	FLinearColor TrailColor = FLinearColor(3.8f, 0.7f, 0.45f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Tuning",
		meta = (ClampMin = "0.01", Units = "s"))
	float ParticleLifetime = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Tuning",
		meta = (ClampMin = "1.0"))
	float SpawnRate = 70.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Trail|Tuning",
		meta = (ClampMin = "1.0", Units = "cm"))
	float TrailWidth = 22.0f;

private:
	bool StartTrail(AActor* MyTarget);
	void UpdateTrailTransforms();
	void StopTrail();
	void ConfigureTrailComponent(UNiagaraComponent& Component) const;
	bool IsValidAttachment(const USkeletalMeshComponent& Mesh, FName Attachment) const;

	TWeakObjectPtr<USkeletalMeshComponent> ActiveMesh;
	TArray<FName> ActiveSpanStartPoints;
	TArray<FName> ActiveSpanEndPoints;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> ActiveTrailComponents;
};
