#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASOverheadHealthBarWidget.generated.h"

class UASOverheadHealthBarViewModel;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASOverheadHealthBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetHealthBarViewModel(UASOverheadHealthBarViewModel* InViewModel);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UASOverheadHealthBarViewModel> ViewModel;
};
