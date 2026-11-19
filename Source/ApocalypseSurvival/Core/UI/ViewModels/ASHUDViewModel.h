#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASHUDViewModel.generated.h"

class UASPlayerStatusViewModel;
class UASSkillBarViewModel;
class AASGameState;
class UWorld;

/** WBP_GameHUD가 바라보는 최상위 HUD MVVM 데이터 모델이다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASHUDViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** 자식 ViewModel을 만들고 QWER 슬롯을 초기화한다. 여러 번 호출해도 안전하다. */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void Initialize();
	UFUNCTION(BlueprintCallable, Category = "HUD|Game Flow", meta = (DefaultToSelf = "WorldContextObject"))
	void InitializeGameFlow(UObject* WorldContextObject);
	UFUNCTION(BlueprintCallable, Category = "HUD|Game Flow")
	void DeinitializeGameFlow();
	void UpdateGameFlow(const AASGameState* State);
	virtual void BeginDestroy() override;
	const FText& GetDayText() const { return DayText; }
	const FText& GetPhaseText() const { return PhaseText; }
	const FText& GetTimeText() const { return TimeText; }

	UFUNCTION(BlueprintPure, Category = "HUD")
	UASPlayerStatusViewModel* GetPlayerStatusViewModel() const { return PlayerStatusViewModel; }

	UFUNCTION(BlueprintPure, Category = "HUD")
	UASSkillBarViewModel* GetSkillBarViewModel() const { return SkillBarViewModel; }

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Game Flow", meta = (AllowPrivateAccess = "true"))
	FText DayText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Game Flow", meta = (AllowPrivateAccess = "true"))
	FText PhaseText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Game Flow", meta = (AllowPrivateAccess = "true"))
	FText TimeText;
	void RefreshGameFlow();
	TWeakObjectPtr<UWorld> GameFlowWorld;
	FTimerHandle GameFlowTimer;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASPlayerStatusViewModel> PlayerStatusViewModel = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASSkillBarViewModel> SkillBarViewModel = nullptr;
};
