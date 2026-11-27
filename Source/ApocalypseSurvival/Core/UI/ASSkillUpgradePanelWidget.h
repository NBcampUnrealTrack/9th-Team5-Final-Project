#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASSkillUpgradePanelWidget.generated.h"

class UButton;
class UImage;
class UTextBlock;
class UWidget;
class UASSkillUpgradeCardViewModel;
class UASSkillUpgradeViewModel;

/*
 * 스킬 강화 카드 패널 (WBP_SkillUpgrade의 부모)
 * 카드 내용은 UASSkillUpgradeViewModel의 Card0~2에서 받고, 카드 클릭은 ViewModel::ChooseCard로 넘긴다.
 * 열기/닫기는 UASSkillUpgradeUISubsystem이 UI 매니저 HUD로 처리한다 (선택지가 다 떨어지면 자동으로 닫힘).
 * WBP에 MVVM 뷰가 있으면 Manual 컨텍스트 "SkillUpgradeVM"에 같은 ViewModel을 넣어 준다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASSkillUpgradePanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static constexpr int32 CardCount = 3;

	//기본은 로컬 플레이어의 UASSkillUpgradeUISubsystem ViewModel. 테스트 등에서 직접 넣을 때 사용
	void SetViewModel(UASSkillUpgradeViewModel* InViewModel);

	UFUNCTION(BlueprintPure, Category = "UI|Skill Upgrade")
	UASSkillUpgradeViewModel* GetViewModel() const { return ViewModel; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	//카드 선택 버튼 (ChooseCard 0/1/2)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> SkillUpgrade_Button1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> SkillUpgrade_Button2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UButton> SkillUpgrade_Button3;

	//카드 이름 (Card.NameText) - 이름과 설명을 따로 꾸밀 때
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardName1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardName2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardName3;

	//카드 설명 (Card.DescText)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardDesc1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardDesc2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardDesc3;

	//강화 전후 수치 (Card.StatText). 수치 강화가 없는 카드는 자동으로 숨김
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardStat1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardStat2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CardStat3;

	//카드 이름 + 설명을 한 줄로 (Card.CardText) - 텍스트 하나로 보여 줄 때
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillUpgrade_Text1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillUpgrade_Text2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillUpgrade_Text3;

	//카드 묶음 표시 여부 (Card.CardVisibility). 없으면 버튼을 대신 숨김
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> CardBox1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> CardBox2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> CardBox3;

	//카드 아이콘 (Card.Icon, 비어 있으면 숨김)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> CardIcon1;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> CardIcon2;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> CardIcon3;

	//"Q · 스프레드 오브 강화" (ViewModel.TitleText)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	//헤더를 따로 꾸밀 때: 스킬 아이콘 / "Q" / "스프레드 오브"
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UImage> SkillIcon;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SlotKeyText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillNameText;

private:
	UFUNCTION()
	void HandleCard1Clicked();

	UFUNCTION()
	void HandleCard2Clicked();

	UFUNCTION()
	void HandleCard3Clicked();

	void ChooseCard(int32 CardIndex);

	void SubscribeViewModel();
	void UnsubscribeViewModel();
	void RefreshView();

	UPROPERTY(Transient)
	TObjectPtr<UASSkillUpgradeViewModel> ViewModel = nullptr;
};
