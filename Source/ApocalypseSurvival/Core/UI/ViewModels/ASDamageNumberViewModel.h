#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "MVVMViewModelBase.h"
#include "ASDamageNumberViewModel.generated.h"

class UWorld;

USTRUCT(BlueprintType)
struct FASDamageNumberPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int64 Id = 0;

	UPROPERTY(BlueprintReadOnly)
	FText Text;

	UPROPERTY(BlueprintReadOnly)
	FVector WorldAnchor = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	bool bOwnDamage = false;

	double EndTime = 0.0;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASDamageNumberViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void SetMode(EASDamageNumberMode NewMode);
	void AddNumbers(UWorld& World, const TArray<FASDamageNumberEntry>& Batch, int32 Capacity, float Duration);
	void ExpireNumbers(double Now);
	const TArray<FASDamageNumberPresentation>& GetNumbers() const { return Numbers; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	TArray<FASDamageNumberPresentation> Numbers;

	EASDamageNumberMode Mode = EASDamageNumberMode::OwnOnly;
	int64 NextId = 0;
};
