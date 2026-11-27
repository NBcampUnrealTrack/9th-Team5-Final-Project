#include "Core/UI/ViewModels/ASSkillUpgradeCardViewModel.h"

#include "Engine/Texture2D.h"
#include "Skills/Data/ASSkillUpgradeTypes.h"

void UASSkillUpgradeCardViewModel::SetFromRow(const FASSkillUpgradeRow& Row, const FText& InStatText)
{
	SetTexts(Row.DisplayName, Row.Description);
	SetIcon(Row.Icon);
	SetStatText(InStatText);
	SetCardVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UASSkillUpgradeCardViewModel::Clear()
{
	SetCardVisibility(ESlateVisibility::Collapsed);
	SetTexts(FText::GetEmpty(), FText::GetEmpty());
	SetIcon(nullptr);
	SetStatText(FText::GetEmpty());
}

void UASSkillUpgradeCardViewModel::SetCardVisibility(ESlateVisibility NewValue)
{
	if (CardVisibility != NewValue)
	{
		UE_MVVM_SET_PROPERTY_VALUE(CardVisibility, NewValue);
	}
}

void UASSkillUpgradeCardViewModel::SetTexts(const FText& NewName, const FText& NewDesc)
{
	//같은 값이면 알림을 보내지 않음
	if (!NameText.EqualTo(NewName))
	{
		UE_MVVM_SET_PROPERTY_VALUE(NameText, NewName);
	}

	if (!DescText.EqualTo(NewDesc))
	{
		UE_MVVM_SET_PROPERTY_VALUE(DescText, NewDesc);
	}

	const FText NewCardText = NewName.IsEmpty() && NewDesc.IsEmpty()
		? FText::GetEmpty()
		: FText::Format(NSLOCTEXT("ASSkillUpgrade", "CardText", "{0}\n{1}"), NewName, NewDesc);
	if (!CardText.EqualTo(NewCardText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(CardText, NewCardText);
	}
}

void UASSkillUpgradeCardViewModel::SetIcon(UTexture2D* NewIcon)
{
	if (Icon != NewIcon)
	{
		UE_MVVM_SET_PROPERTY_VALUE(Icon, NewIcon);
	}
}

void UASSkillUpgradeCardViewModel::SetStatText(const FText& NewStatText)
{
	if (!StatText.EqualTo(NewStatText))
	{
		UE_MVVM_SET_PROPERTY_VALUE(StatText, NewStatText);
	}
}
