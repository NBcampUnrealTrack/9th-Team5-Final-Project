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

	UPROPERTY(BlueprintReadOnly)
	bool bEnvironmental = false;

	int32 StackRow = 0;
	uint64 TargetId = 0;
	bool bMassTarget = false;
	double EndTime = 0.0;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASDamageNumberViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void SetMode(EASDamageNumberMode NewMode);
	void AddNumbers(UWorld& World, const TArray<FASDamageNumberEntry>& Batch, float Duration);
	void ExpireNumbers(double Now);
	const TArray<FASDamageNumberPresentation>& GetNumbers() const { return Numbers; }

private:
	struct FTargetStack
	{
		TArray<int32> VacantRows;
		int32 NextRow = 0;
	};

	bool RemoveNumbers(TFunctionRef<bool(const FASDamageNumberPresentation&)> ShouldRemove);
	bool RemoveExpiredNumbers(double Now);

	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	TArray<FASDamageNumberPresentation> Numbers;

	// Actor and Mass IDs are assigned independently, so both parts identify a stack.
	TMap<TPair<uint64, bool>, FTargetStack> TargetStacks;
	double NextExpirationTime = TNumericLimits<double>::Max();
	EASDamageNumberMode Mode = EASDamageNumberMode::OwnOnly;
	int64 NextId = 0;
};
