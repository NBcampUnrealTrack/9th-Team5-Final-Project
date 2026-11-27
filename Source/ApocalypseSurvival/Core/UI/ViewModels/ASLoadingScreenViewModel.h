#pragma once

#include "Core/Loading/ASLoadingMember.h"
#include "MVVMViewModelBase.h"
#include "ASLoadingScreenViewModel.generated.h"

struct FASLoadingStatus;

USTRUCT(BlueprintType)
struct FASLoadingMemberPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) float Progress = 0.0f;
	bool operator==(const FASLoadingMemberPresentation& Other) const;
};

USTRUCT(BlueprintType)
struct FASLoadingScreenPresentation
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Detail;
	UPROPERTY(BlueprintReadOnly) TArray<FASLoadingMemberPresentation> Members;
	UPROPERTY(BlueprintReadOnly) bool bFailed = false;
	UPROPERTY(BlueprintReadOnly) bool bCanCancel = false;
	bool operator==(const FASLoadingScreenPresentation& Other) const;
};

UCLASS()
class UASLoadingScreenViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void SetActions(const FSimpleDelegate& InCancel, const FSimpleDelegate& InReturnToMenu);
	void Update(const FASLoadingStatus& Status, EASLoadingMemberStage LocalStage, TConstArrayView<FASLoadingMember> Party);
	void Cancel();
	void ReturnToMenu();

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category="Loading") FASLoadingScreenPresentation Presentation;

private:
	FSimpleDelegate OnCancel;
	FSimpleDelegate OnReturnToMenu;
};
