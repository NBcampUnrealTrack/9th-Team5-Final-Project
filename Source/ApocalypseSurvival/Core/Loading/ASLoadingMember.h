#pragma once

#include "CoreMinimal.h"
#include "ASLoadingMember.generated.h"

UENUM()
enum class EASLoadingMemberStage : uint8
{
	Entering,
	ReadingMap,
	PreparingAssets,
	PreparingRendering,
	Finishing,
	Boarding,
	Ready,
	Traveling,
	Arrived
};

USTRUCT()
struct FASLoadingMember
{
	GENERATED_BODY()

	static constexpr uint8 ReadyProgress = 90;
	static constexpr uint8 TravelingProgress = 95;
	static constexpr uint8 ArrivedProgress = 100;

	UPROPERTY() int32 PlayerId = INDEX_NONE;
	UPROPERTY() FString PlayerName;
	UPROPERTY() EASLoadingMemberStage Stage = EASLoadingMemberStage::Entering;
	UPROPERTY() uint8 Progress = 0;

	void SetTravelStage(EASLoadingMemberStage NewStage, uint8 NewProgress)
	{
		Stage = NewStage;
		Progress = NewProgress;
	}
};
