#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASSkillUpgradeToggleWidget.generated.h"

class UButton;
class UImage;
class UTextBlock;
class UWidget;
class UASSkillUpgradeViewModel;

/*
 * 스킬 강화 배너 토글 HUD (WBP_SkillUpgradeToggle의 부모)
 * 강화할 스킬 아이콘·이름과 남은 강화 수 뱃지를 보여 주고, 누르면 그 위로 카드 패널(WBP_SkillUpgrade)이 열린다.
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

	//"Q 강화 가능 (2)" (ViewModel.PendingCountText) - 글자만 쓰는 예전 토글용
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Button_Text;

	//배너: "Q · 스프레드 오브 강화" (ViewModel.TitleText)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	//배너를 따로 꾸밀 때: "Q" / "스프레드 오브"
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SlotKeyText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillNameText;

	//배너: 강화할 스킬 아이콘 (ViewModel.SkillIcon, 비어 있으면 숨김)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> SkillIcon;

	//뱃지: 남은 강화 수 숫자 "4" (ViewModel.PendingCount)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PendingCountBadgeText;

	//뱃지 전체 (원 + 숫자). 남은 강화가 없으면 숨김
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PendingCountBadge;

private:
	UFUNCTION()
	void HandleToggleClicked();

	void RefreshView();

	UPROPERTY(Transient)
	TObjectPtr<UASSkillUpgradeViewModel> ViewModel = nullptr;
};
