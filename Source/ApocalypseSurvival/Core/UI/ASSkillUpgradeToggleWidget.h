#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASSkillUpgradeToggleWidget.generated.h"

class UButton;
class UTextBlock;
class UASSkillUpgradeViewModel;

/*
 * 스킬 강화 토글 HUD (WBP_SkillUpgradeToggle의 부모)
 * 표시 값은 UASSkillUpgradeViewModel에서 받고, 클릭은 UASSkillUpgradeUISubsystem::TogglePanel로 넘긴다.
 * WBP에 MVVM 뷰가 있으면 Manual 컨텍스트 "SkillUpgradeVM"에 같은 ViewModel을 넣어 준다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASSkillUpgradeToggleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static const FName ViewModelContextName;

	//기본은 로컬 플레이어의 UASSkillUpgradeUISubsystem ViewModel. 테스트 등에서 직접 넣을 때 사용
	void SetViewModel(UASSkillUpgradeViewModel* InViewModel);

	UFUNCTION(BlueprintPure, Category = "UI|Skill Upgrade")
	UASSkillUpgradeViewModel* GetViewModel() const { return ViewModel; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	//선택지가 있을 때만 보임 (ViewModel.ToggleVisibility)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> Button_Toggle;

	//"강화 가능 (2)" (ViewModel.PendingCountText)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Button_Text;

private:
	UFUNCTION()
	void HandleToggleClicked();

	void RefreshView();

	UPROPERTY(Transient)
	TObjectPtr<UASSkillUpgradeViewModel> ViewModel = nullptr;
};
