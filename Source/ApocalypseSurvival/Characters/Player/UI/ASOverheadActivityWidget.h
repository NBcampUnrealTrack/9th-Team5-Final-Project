#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASOverheadActivityWidget.generated.h"

class UImage;
class UASOverheadActivityViewModel;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASOverheadActivityWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetActivityViewModel(UASOverheadActivityViewModel* InViewModel);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** 정지 아이콘을 쓸 때만 둔다. 활동별 애니메이션 레이어를 쓰면 생략하고 ViewModel의 DisplayedActivity에 바인딩한다. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> Image;

private:
	UPROPERTY(Transient)
	TObjectPtr<UASOverheadActivityViewModel> ViewModel;
};
