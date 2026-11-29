#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Characters/Player/ASOverheadActivityComponent.h"
#include "ASOverheadActivityViewModel.generated.h"

class UTexture2D;

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASOverheadActivityViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "HUD|Overhead Activity")
	void SetActivity(EASOverheadActivity NewActivity, UTexture2D* NewIcon, float InFadeTime);

	UFUNCTION(BlueprintCallable, Category = "HUD|Overhead Activity")
	void AdvanceFade(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	UTexture2D* GetIcon() const { return Icon; }

	/** 화면에 표시 중인 활동. 페이드아웃 동안에는 직전 활동을 유지하고, 완전히 사라진 뒤 None이 된다. 위젯 BP에서 활동별 레이어를 고를 때 바인딩한다. */
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	EASOverheadActivity GetDisplayedActivity() const { return DisplayedActivity; }

	/** 인벤토리 레이어를 보일지. View Bindings에서 To Visibility (Boolean)으로 Visibility에 바로 연결한다. */
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	bool GetShowInventory() const { return bShowInventory; }

	/** 제작 레이어를 보일지. */
	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	bool GetShowCrafting() const { return bShowCrafting; }

	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	bool GetIsVisible() const { return bIsVisible; }

	UFUNCTION(BlueprintPure, Category = "HUD|Overhead Activity")
	float GetAlpha() const { return Alpha; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTexture2D> Icon = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true"))
	EASOverheadActivity DisplayedActivity = EASOverheadActivity::None;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true"))
	bool bShowInventory = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true"))
	bool bShowCrafting = false;

	void SetDisplayedActivity(EASOverheadActivity NewActivity);

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true"))
	bool bIsVisible = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Overhead Activity", meta = (AllowPrivateAccess = "true", ClampMin = "0", ClampMax = "1"))
	float Alpha = 0.f;

	EASOverheadActivity Activity = EASOverheadActivity::None;
	float FadeTime = 0.f;
};
