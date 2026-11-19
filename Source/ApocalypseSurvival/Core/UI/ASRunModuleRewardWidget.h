#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASRunModuleRewardWidget.generated.h"

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASRunModuleRewardWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetReward(const FASModuleInstanceData& Module);
protected:
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> ModuleNameText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> ModuleEffectsText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UImage> ModuleIcon;
};
