#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASBuildingCutaway.generated.h"

class UBoxComponent;
class USceneComponent;
class UPrimitiveComponent;

/**
 * 건물 잘라 보기 영역 (이터널 리턴의 건물 페이드와 같은 역할).
 * 로컬 플레이어의 캐릭터가 이 상자 안(건물 안이나 건물 뒤)에 들어오면
 * 대상 건물에서 CutHeight 보다 위에 있는 부품(위층, 지붕)을 그 플레이어 화면에서만 숨긴다.
 * 표시만 바꾼다. 충돌, 내비게이션, 다른 플레이어의 화면에는 영향을 주지 않는다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASBuildingCutaway : public AActor
{
	GENERATED_BODY()

public:
	AASBuildingCutaway();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "AS|Cutaway")
	bool IsCut() const { return bCut; }

	/** 지금 숨길 대상으로 잡혀 있는 부품 수 (디버그용). */
	UFUNCTION(BlueprintPure, Category = "AS|Cutaway")
	int32 GetUpperPartCount() const { return UpperParts.Num(); }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void GatherUpperParts();
	void ApplyCut(bool bNewCut);
	bool IsLocalPawnInside() const;

	/** 잘라 보일 건물(과 그 건물에 붙은 간판 등). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cutaway", meta = (AllowPrivateAccess = "true"))
	TArray<TObjectPtr<AActor>> TargetActors;

	/** 이 액터의 높이에서 CutHeight(cm) 위로 올라간 부품을 숨긴다. 보통 1층 천장 높이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cutaway", meta = (AllowPrivateAccess = "true", ClampMin = "0.0"))
	float CutHeight = 470.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	/** 캐릭터가 이 안에 있으면 자른다. 높이는 보지 않는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> TriggerArea;

	TArray<TWeakObjectPtr<UPrimitiveComponent>> UpperParts;
	bool bCut = false;
};
