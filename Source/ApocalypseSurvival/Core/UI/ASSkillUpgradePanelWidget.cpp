#include "Core/UI/ASSkillUpgradePanelWidget.h"

#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Core/UI/ASSkillUpgradeToggleWidget.h"
#include "Core/UI/ASSkillUpgradeUISubsystem.h"
#include "Core/UI/ViewModels/ASSkillUpgradeCardViewModel.h"
#include "Core/UI/ViewModels/ASSkillUpgradeViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Items/UI/ASItemViewBinding.h"

namespace ASSkillUpgradePanelWidgetPrivate
{
	void GetCards(const UASSkillUpgradeViewModel* ViewModel, UASSkillUpgradeCardViewModel* (&OutCards)[UASSkillUpgradePanelWidget::CardCount])
	{
		OutCards[0] = ViewModel ? ViewModel->GetCard0() : nullptr;
		OutCards[1] = ViewModel ? ViewModel->GetCard1() : nullptr;
		OutCards[2] = ViewModel ? ViewModel->GetCard2() : nullptr;
	}
}

void UASSkillUpgradePanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (SkillUpgrade_Button1) SkillUpgrade_Button1->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCard1Clicked);
	if (SkillUpgrade_Button2) SkillUpgrade_Button2->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCard2Clicked);
	if (SkillUpgrade_Button3) SkillUpgrade_Button3->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleCard3Clicked);

	if (!ViewModel)
	{
		const ULocalPlayer* Local = GetOwningLocalPlayer();
		const UASSkillUpgradeUISubsystem* SkillUpgradeUI = Local ? Local->GetSubsystem<UASSkillUpgradeUISubsystem>() : nullptr;
		SetViewModel(SkillUpgradeUI ? SkillUpgradeUI->GetViewModel() : nullptr);
	}
	else
	{
		SetViewModel(ViewModel);
	}
}

void UASSkillUpgradePanelWidget::NativeDestruct()
{
	if (SkillUpgrade_Button1) SkillUpgrade_Button1->OnClicked.RemoveDynamic(this, &ThisClass::HandleCard1Clicked);
	if (SkillUpgrade_Button2) SkillUpgrade_Button2->OnClicked.RemoveDynamic(this, &ThisClass::HandleCard2Clicked);
	if (SkillUpgrade_Button3) SkillUpgrade_Button3->OnClicked.RemoveDynamic(this, &ThisClass::HandleCard3Clicked);

	UnsubscribeViewModel();
	Super::NativeDestruct();
}

void UASSkillUpgradePanelWidget::SetViewModel(UASSkillUpgradeViewModel* InViewModel)
{
	UnsubscribeViewModel();
	ViewModel = InViewModel;
	SubscribeViewModel();

	if (ViewModel)
	{
		//WBP에서 MVVM 바인딩을 쓰는 경우 (예: SkillUpgradeVM.Card0.Icon) 같은 ViewModel을 Manual 컨텍스트로 주입
		ASItemViewBinding::Set(this, UASSkillUpgradeToggleWidget::ViewModelContextName, ViewModel);
	}

	RefreshView();
}

void UASSkillUpgradePanelWidget::SubscribeViewModel()
{
	if (!ViewModel)
	{
		return;
	}

	const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RefreshView(); });

	using FFields = UASSkillUpgradeViewModel::FFieldNotificationClassDescriptor;
	ViewModel->AddFieldValueChangedDelegate(FFields::TitleText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::SlotKeyText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::SkillNameText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::SkillIcon, Changed);

	UASSkillUpgradeCardViewModel* Cards[CardCount];
	ASSkillUpgradePanelWidgetPrivate::GetCards(ViewModel, Cards);
	using FCardFields = UASSkillUpgradeCardViewModel::FFieldNotificationClassDescriptor;
	for (UASSkillUpgradeCardViewModel* Card : Cards)
	{
		if (Card)
		{
			Card->AddFieldValueChangedDelegate(FCardFields::CardVisibility, Changed);
			Card->AddFieldValueChangedDelegate(FCardFields::CardText, Changed);
			Card->AddFieldValueChangedDelegate(FCardFields::NameText, Changed);
			Card->AddFieldValueChangedDelegate(FCardFields::DescText, Changed);
			Card->AddFieldValueChangedDelegate(FCardFields::StatText, Changed);
			Card->AddFieldValueChangedDelegate(FCardFields::Icon, Changed);
		}
	}
}

void UASSkillUpgradePanelWidget::UnsubscribeViewModel()
{
	if (!ViewModel)
	{
		return;
	}

	ViewModel->RemoveAllFieldValueChangedDelegates(this);

	UASSkillUpgradeCardViewModel* Cards[CardCount];
	ASSkillUpgradePanelWidgetPrivate::GetCards(ViewModel, Cards);
	for (UASSkillUpgradeCardViewModel* Card : Cards)
	{
		if (Card)
		{
			Card->RemoveAllFieldValueChangedDelegates(this);
		}
	}
}

void UASSkillUpgradePanelWidget::RefreshView()
{
	UASSkillUpgradeCardViewModel* Cards[CardCount];
	ASSkillUpgradePanelWidgetPrivate::GetCards(ViewModel, Cards);

	UButton* const Buttons[CardCount] = { SkillUpgrade_Button1, SkillUpgrade_Button2, SkillUpgrade_Button3 };
	UTextBlock* const Texts[CardCount] = { SkillUpgrade_Text1, SkillUpgrade_Text2, SkillUpgrade_Text3 };
	UWidget* const Boxes[CardCount] = { CardBox1, CardBox2, CardBox3 };
	UImage* const Icons[CardCount] = { CardIcon1, CardIcon2, CardIcon3 };
	UTextBlock* const Names[CardCount] = { CardName1, CardName2, CardName3 };
	UTextBlock* const Descs[CardCount] = { CardDesc1, CardDesc2, CardDesc3 };
	UTextBlock* const Stats[CardCount] = { CardStat1, CardStat2, CardStat3 };

	for (int32 Index = 0; Index < CardCount; ++Index)
	{
		const UASSkillUpgradeCardViewModel* Card = Cards[Index];
		const ESlateVisibility CardVisibility = Card ? Card->GetCardVisibility() : ESlateVisibility::Collapsed;
		const bool bCardVisible = CardVisibility != ESlateVisibility::Collapsed && CardVisibility != ESlateVisibility::Hidden;

		if (Boxes[Index])
		{
			Boxes[Index]->SetVisibility(CardVisibility);
		}

		if (UButton* Button = Buttons[Index])
		{
			Button->SetIsEnabled(bCardVisible);
			//카드 묶음 위젯이 없으면 버튼으로 표시 여부를 대신함 (버튼은 클릭돼야 하므로 Visible)
			if (!Boxes[Index])
			{
				Button->SetVisibility(bCardVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
			}
		}

		if (Texts[Index])
		{
			Texts[Index]->SetText(Card ? Card->GetCardText() : FText::GetEmpty());
		}

		if (Names[Index])
		{
			Names[Index]->SetText(Card ? Card->GetNameText() : FText::GetEmpty());
		}

		if (Descs[Index])
		{
			Descs[Index]->SetText(Card ? Card->GetDescText() : FText::GetEmpty());
		}

		if (UTextBlock* StatText = Stats[Index])
		{
			const FText Text = Card ? Card->GetStatText() : FText::GetEmpty();
			StatText->SetText(Text);
			StatText->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}

		if (UImage* Icon = Icons[Index])
		{
			UTexture2D* Texture = Card ? Card->GetIcon() : nullptr;
			if (Texture)
			{
				Icon->SetBrushFromTexture(Texture);
			}
			Icon->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	if (TitleText)
	{
		TitleText->SetText(ViewModel ? ViewModel->GetTitleText() : FText::GetEmpty());
	}

	if (SlotKeyText)
	{
		SlotKeyText->SetText(ViewModel ? ViewModel->GetSlotKeyText() : FText::GetEmpty());
	}

	if (SkillNameText)
	{
		SkillNameText->SetText(ViewModel ? ViewModel->GetSkillNameText() : FText::GetEmpty());
	}

	if (SkillIcon)
	{
		UTexture2D* Texture = ViewModel ? ViewModel->GetSkillIcon() : nullptr;
		if (Texture)
		{
			SkillIcon->SetBrushFromTexture(Texture);
		}
		SkillIcon->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UASSkillUpgradePanelWidget::HandleCard1Clicked()
{
	ChooseCard(0);
}

void UASSkillUpgradePanelWidget::HandleCard2Clicked()
{
	ChooseCard(1);
}

void UASSkillUpgradePanelWidget::HandleCard3Clicked()
{
	ChooseCard(2);
}

void UASSkillUpgradePanelWidget::ChooseCard(int32 CardIndex)
{
	//서버 검증은 컴포넌트가 함. 남은 선택지가 없어지면 서브시스템이 패널을 닫음
	if (ViewModel)
	{
		ViewModel->ChooseCard(CardIndex);
	}
}
